// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_qp_walk_degen.cpp -- walk-degen (docs/notes/2026-12-walk-degenerate-faces.md): the two
// experimental keys, `qp.converged_refinement` (exact face steps) and `qp.strict_row_certificate`,
// both default OFF, and the mechanisms that serve the exact-step path. Each mechanism has one
// fixture taken from the QP oracle harness's corpora (tests/qp/oracle_harness/README.md), and
// the expectation is the ORACLE's verdict on that QP (IPOPT / Clarabel / HiGHS, or the harness's
// independent KKT recomputation where no oracle answered) -- never the walk's own earlier answer.
// The fixtures (tests/qp/fixtures/walk-degen/README.md has each one's corpus id and truth):
//   Aq_HS91_m11_main       infeasible (LPs: HiGHS + Clarabel)      a verdict round 2 lost
//   Ad_FLETCHER_m1_main    infeasible (LPs: HiGHS + Clarabel)      THE DEAD-END ROW CERTIFICATE
//   Aq_CRESC100_m12_soc    infeasible (LPs: HiGHS + Clarabel)      ONE WALK UNDER ONE CAP
//   Ad_MESH_m10_main       local optimum -0.0128 (IPOPT, KKT)      THE VERIFIED PROBE
//   Ad_BRITGAS_d1_m7_main  no oracle answer; KKT point             THE ASCENT SADDLE RIDE
//   Ad_BRITGAS_m4_main     no oracle answer; KKT point             THE ASCENT REFUSAL + fallback
//   Ad_LEWISPOL_m0_rung3   optimal 7.618682952675449 (all three)   THE STRICT ROW CERTIFICATE
//   MM_QFFFFF80            optimal 873147.46 (Clarabel + IPOPT)    THE ROUNDING CHECK (contract
//                                                                 only)
//   MM_QSCFXM2             optimal 27776161.58 (all three)         THE ROUNDING CHECK (Release;
//                                                                 contract only, route recorded)
//   Tj_BRITGAS_m47_main    feasible, local -9.436e-5 (IPOPT)       THE ROUNDING CHECK, default path
//   Tj_BRITGAS_m47_rung0   the same QP's elastic rung              THE ROUNDING CHECK, default path
// Off the reference build (support/route_reference.h) the route -- which mechanism fired, and
// whether the walk reached a verdict at all -- is recorded, and only the portable contract is
// asserted: no answer contradicts the oracle.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <random>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <hven/core/ledger.h>
#include <hven/detail/qp/qp_dump_writer.h>
#include <hven/detail/qp/walk/walk_engine.h>
#include <hven/experimental/counters.h>

#include "qp/support/qp_dump.h"
#include "qp/support/qp_engine_test_access.h"
#include "support/route_reference.h"

using namespace hven;
using namespace hven::detail;
using hven::test_support::QpDump;

namespace fs = std::filesystem;

namespace {

QpDump fixture(const char *name) {
    return hven::test_support::load_qp_dump(std::string(HVEN_QP_WALK_DEGEN_FIXTURES) + "/" + name);
}

// The dump's options (an external Maros-Meszaros dump carries none: default-constructed, as the
// harness replay runs it).
QpOptions options_of(const QpDump &d) {
    return d.result.find("src=external") != std::string::npos ? QpOptions{} : d.opts;
}

// The dump's experimental configuration (none for an external dump) with walk-degen's two keys,
// qp.converged_refinement and qp.strict_row_certificate, set as asked.
hven::detail::QpExperimental experimental_of(const QpDump &d, bool cr, bool src) {
    hven::detail::QpExperimental x = d.result.find("src=external") != std::string::npos
                                         ? hven::detail::QpExperimental{}
                                         : d.experimental;
    x.converged_refinement = cr;
    x.strict_row_certificate = src;
    return x;
}

std::string route(const QpSolution &s) {
    const QpCounters &c = s.counters;
    return "status=" + std::to_string(static_cast<int>(s.status)) +
           " minors=" + std::to_string(c.minor_iters) + " dead_end_cert=" +
           std::to_string(
               c.diagnostics.experimental.get<hven::experimental::QpDeadEndFarkasCertificates>()) +
           " probe_restores=" +
           std::to_string(
               c.diagnostics.experimental.get<hven::experimental::QpProbeUnverifiedRestores>()) +
           " ascent_rides=" +
           std::to_string(
               c.diagnostics.experimental.get<hven::experimental::QpAscentSaddleRides>()) +
           " ascent_refusals=" +
           std::to_string(c.diagnostics.experimental.get<hven::experimental::QpAscentRefusals>()) +
           " rounding_refusals=" + std::to_string(c.diagnostics.farkas_rounding_refusals);
}

// A kOptimal answer must be a KKT point of the QP at the harness's tolerance (1e-6), recomputed
// here from the QP, not read from the engine.
void expect_kkt_point(const QpDump &d, const QpSolution &s) {
    const hven::test_support::QpDumpKkt k = hven::test_support::qp_dump_kkt(d, s);
    const double xs = std::max(1.0, s.x.lpNorm<Eigen::Infinity>());
    EXPECT_LE(std::max({k.eq, k.ineq, k.box}) / xs, 1e-6);
    EXPECT_LE(k.stationarity_beyond_rounding, 1e-6);
    EXPECT_LE(k.sign, 1e-6 * k.scale);
}

} // namespace

// ---------------------------------------------------------------------------------------------
// The switches: default off, folded into the hot-handle fingerprint and the QP dump only when set.
// ---------------------------------------------------------------------------------------------

TEST(QpWalkDegen, BothSwitchesAreOffByDefaultAndMoveTheFingerprintOnlyWhenSet) {
    const QpOptions base;
    const hven::detail::QpExperimental none;
    EXPECT_FALSE(none.converged_refinement);
    EXPECT_FALSE(none.strict_row_certificate);
    const std::uint64_t h0 = options_fingerprint(base, none, 0);
    hven::detail::QpExperimental cr = none;
    cr.converged_refinement = true;
    hven::detail::QpExperimental src = none;
    src.strict_row_certificate = true;
    hven::detail::QpExperimental both = cr;
    both.strict_row_certificate = true;
    EXPECT_NE(options_fingerprint(base, cr, 0), h0);
    EXPECT_NE(options_fingerprint(base, src, 0), h0);
    EXPECT_NE(options_fingerprint(base, cr, 0), options_fingerprint(base, src, 0));
    EXPECT_NE(options_fingerprint(base, both, 0), options_fingerprint(base, cr, 0));
    EXPECT_NE(options_fingerprint(base, both, 0), options_fingerprint(base, src, 0));
}

TEST(QpWalkDegen, TheTwoSwitchesRoundTripThroughTheQpDumpAndAreAbsentWhenOff) {
    const fs::path dir = fs::temp_directory_path() /
                         ("hven_walk_degen_dump_rt_" + std::to_string(std::random_device{}()));
    fs::remove_all(dir);
    const QpProblem qp = fixture("Aq_HS91_m11_main.txt").qp;
    const QpSolveOverrides ov;
    const QpCounters counters;
    const Vec x = Vec::Zero(qp.n());
    detail::QpDumpConfig cfg;
    cfg.dir = dir.string();
    cfg.policy = QpDumpPolicy::kAll;
    cfg.solver_id = 4343;
    const detail::QpDumpTag tag;
    for (int mask = 0; mask < 4; ++mask) {
        const QpOptions o;
        hven::detail::QpExperimental xo;
        xo.converged_refinement = (mask & 1) != 0;
        xo.strict_row_certificate = (mask & 2) != 0;
        detail::QpDumpSolve ds;
        ds.qp = &qp;
        ds.opts = &o;
        ds.experimental = &xo;
        ds.overrides = &ov;
        ds.counters = &counters;
        ds.x_final = &x;
        const std::string path = detail::write_qp_dump(cfg, tag, ds);
        const QpDump d = hven::test_support::load_qp_dump(path);
        EXPECT_EQ(d.experimental.converged_refinement, xo.converged_refinement) << mask;
        EXPECT_EQ(d.experimental.strict_row_certificate, xo.strict_row_certificate) << mask;
        // Version 2: the two keys are on the `experimental` line, never switch tokens
        // on the result line.
        EXPECT_EQ(d.version, 2);
        EXPECT_EQ(d.result.find("cr="), std::string::npos) << d.result;
        EXPECT_EQ(d.result.find("src="), std::string::npos) << d.result;
    }
    fs::remove_all(dir);
}

// ---------------------------------------------------------------------------------------------
// The mechanisms, option on, against the oracle.
// ---------------------------------------------------------------------------------------------

// A LOST INFEASIBILITY VERDICT. HS91 sqp-qn major 11 (corpus A, n = 5, one inequality row, all
// bounds): INFEASIBLE (both LPs, HiGHS and Clarabel). Round 2's converged-refinement arm alone lost
// this verdict (the exact step on the inconsistent face leaves the box and its blocker is
// dependent; the note, section 10). Both the landed option-on walk and the default walk keep it.
TEST(QpWalkDegen, Hs91sInfeasibilityVerdictIsKeptWithTheOptionsOnAndOff) {
    const QpDump d = fixture("Aq_HS91_m11_main.txt");
    const QpSolution on =
        test_support::solve_qp_dump(d, options_of(d), experimental_of(d, true, true));
    const QpSolution off =
        test_support::solve_qp_dump(d, options_of(d), experimental_of(d, false, false));
    EXPECT_NE(on.status, QpStatus::kOptimal) << "the oracle: no feasible point";
    EXPECT_NE(off.status, QpStatus::kOptimal) << "the oracle: no feasible point";
#if HVEN_TEST_ROUTE_REFERENCE
    EXPECT_EQ(on.status, QpStatus::kInfeasible) << route(on);
    EXPECT_EQ(off.status, QpStatus::kInfeasible) << route(off);
#else
    test_support::record_off_reference_route("QpWalkDegen.HS91", route(on));
#endif
}

// THE DEAD-END ROW CERTIFICATE. FLETCHER default major 1 (corpus A, n = 4, one equality and three
// inequality rows): INFEASIBLE (both LPs). The walk dead-ends at the add site on an iterate whose
// rows carry a structural violation; under converged_refinement the terminal classification's own
// row-half certificate is read there and verifies. Off the option the dead end is m8's
// (kNumericalError): the certificate is not armed on the default path.
TEST(QpWalkDegen, TheDeadEndRowCertificateProvesFletchersInfeasibility) {
    const QpDump d = fixture("Ad_FLETCHER_m1_main.txt");
    const QpSolution on =
        test_support::solve_qp_dump(d, options_of(d), experimental_of(d, true, true));
    const QpSolution off =
        test_support::solve_qp_dump(d, options_of(d), experimental_of(d, false, false));
    EXPECT_NE(on.status, QpStatus::kOptimal) << "the oracle: no feasible point";
    EXPECT_NE(off.status, QpStatus::kOptimal) << "the oracle: no feasible point";
    EXPECT_EQ(off.counters.diagnostics.experimental
                  .get<hven::experimental::QpDeadEndFarkasCertificates>(),
              0)
        << "inert off the exact-step path";
    EXPECT_EQ(off.counters.diagnostics.experimental
                  .get<hven::experimental::QpDeadEndUncertifiedViolations>(),
              0)
        << "inert off the exact-step path";
#if HVEN_TEST_ROUTE_REFERENCE
    EXPECT_EQ(on.status, QpStatus::kInfeasible) << route(on);
    EXPECT_GE(
        on.counters.diagnostics.experimental.get<hven::experimental::QpDeadEndFarkasCertificates>(),
        1)
        << route(on);
    EXPECT_EQ(off.status, QpStatus::kNumericalError) << route(off);
#else
    test_support::record_off_reference_route("QpWalkDegen.FLETCHER", route(on));
#endif
}

// ONE WALK UNDER ONE CAP. CRESC100 sqp-qn major 12, the SOC subproblem (corpus A): INFEASIBLE (both
// LPs). The exact walk crawls to a vertex off its rows where no certificate verifies. The one-step
// fallback that used to redo it on the other walk and adopt that walk's verdict was removed
// (docs/notes/2026-12-qp-fallback-removal.md): the answer is the exact walk's own, an honest
// failure, never a false optimum.
TEST(QpWalkDegen, Cresc100sExactWalkEndsHonestWithoutAFallback) {
    const QpDump d = fixture("Aq_CRESC100_m12_soc.txt");
    const QpSolution on =
        test_support::solve_qp_dump(d, options_of(d), experimental_of(d, true, true));
    EXPECT_NE(on.status, QpStatus::kOptimal) << "the oracle: no feasible point";
#if HVEN_TEST_ROUTE_REFERENCE
    EXPECT_EQ(on.status, QpStatus::kNumericalError) << route(on);
#else
    test_support::record_off_reference_route("QpWalkDegen.CRESC100", route(on));
#endif
}

// THE VERIFIED PROBE. MESH default major 10 (corpus A, nonconvex): IPOPT's KKT-verified local
// optimum, objective -0.012799999981061145. Under exact steps a zero-multiplier probe's kWrong
// with no usable direction of negative curvature is restored, not kept (the base walk's dead end
// at the saddle exit, the note, section 11).
TEST(QpWalkDegen, TheVerifiedProbeReachesMeshsLocalOptimum) {
    const QpDump d = fixture("Ad_MESH_m10_main.txt");
    const QpSolution on =
        test_support::solve_qp_dump(d, options_of(d), experimental_of(d, true, true));
    const QpSolution off =
        test_support::solve_qp_dump(d, options_of(d), experimental_of(d, false, false));
    EXPECT_EQ(
        off.counters.diagnostics.experimental.get<hven::experimental::QpProbeUnverifiedRestores>(),
        0)
        << "inert off the exact-step path";
    if (on.status == QpStatus::kOptimal) {
        expect_kkt_point(d, on);
    }
    // The route is Release's: a Debug build rounds this face differently, the probe never reads a
    // kWrong, and the walk ends kNumericalError with the fallback finding no verdict either
    // (measured at landing: 22 minors, one fallback). Pinned on the Release reference build only.
#if HVEN_TEST_ROUTE_REFERENCE && HVEN_TEST_RELEASE_BUILD
    ASSERT_EQ(on.status, QpStatus::kOptimal) << route(on);
    EXPECT_NEAR(test_support::qp_dump_objective(d, on.x), -0.012799999981061145, 1e-6 * 0.0128);
    EXPECT_GE(
        on.counters.diagnostics.experimental.get<hven::experimental::QpProbeUnverifiedRestores>(),
        1)
        << route(on);
#else
    test_support::record_off_reference_route("QpWalkDegen.MESH", route(on));
#endif
}

// THE ASCENT SADDLE RIDE. BRITGAS default major 7, a restoration-depth subproblem (corpus A,
// nonconvex, n = 450): no oracle reached an answer; the harness's independent KKT reading judges
// m8's kOptimal answer (objective -16.3347) correct. Without the ride the exact walk repeats a
// 7-pass ascent cycle to its minor cap (the note, section 11); with it the walk must end at a KKT
// point no worse than m8's.
TEST(QpWalkDegen, TheAscentSaddleRideBreaksBritgassAscentCycle) {
    const QpDump d = fixture("Ad_BRITGAS_d1_m7_main.txt");
    const QpSolution on =
        test_support::solve_qp_dump(d, options_of(d), experimental_of(d, true, true));
    const QpSolution off =
        test_support::solve_qp_dump(d, options_of(d), experimental_of(d, false, false));
    EXPECT_EQ(off.counters.diagnostics.experimental.get<hven::experimental::QpAscentSaddleRides>(),
              0)
        << "inert off the exact-step path";
    EXPECT_EQ(off.counters.diagnostics.experimental.get<hven::experimental::QpAscentRefusals>(), 0)
        << "inert off the exact-step path";
    if (on.status == QpStatus::kOptimal) {
        expect_kkt_point(d, on);
    }
#if HVEN_TEST_ROUTE_REFERENCE
    ASSERT_EQ(on.status, QpStatus::kOptimal) << route(on);
    EXPECT_LE(test_support::qp_dump_objective(d, on.x), -16.334712674496927 + 1e-6 * 16.33);
    EXPECT_GE(on.counters.diagnostics.experimental.get<hven::experimental::QpAscentSaddleRides>(),
              1)
        << route(on);
#else
    test_support::record_off_reference_route("QpWalkDegen.BRITGAS_m7", route(on));
#endif
}

// THE ASCENT REFUSAL. BRITGAS default major 4 (corpus A, nonconvex): no oracle reached an answer;
// the harness's independent KKT reading judges m8's kOptimal answer (objective
// -1.394354726514926) correct. The exact walk meets a verified ascent with no direction to ride and
// refuses it: kNumericalError, an honest failure (the removed one-step fallback used to adopt the
// default walk's answer here; docs/notes/2026-12-qp-fallback-removal.md).
TEST(QpWalkDegen, TheAscentRefusalEndsBritgasHonestly) {
    const QpDump d = fixture("Ad_BRITGAS_m4_main.txt");
    const QpSolution on =
        test_support::solve_qp_dump(d, options_of(d), experimental_of(d, true, true));
    if (on.status == QpStatus::kOptimal) {
        expect_kkt_point(d, on);
    }
#if HVEN_TEST_ROUTE_REFERENCE
    EXPECT_EQ(on.status, QpStatus::kNumericalError) << route(on);
    EXPECT_GE(on.counters.diagnostics.experimental.get<hven::experimental::QpAscentRefusals>(), 1)
        << route(on);
#else
    test_support::record_off_reference_route("QpWalkDegen.BRITGAS_m4", route(on));
#endif
}

// THE STRICT ROW CERTIFICATE. LEWISPOL default major 0, elastic rung 3 (corpus A, convex, n = 12,
// six equality rows): OPTIMAL, objective 7.618682952675449 (Clarabel, HiGHS and IPOPT agree). The
// default walk certifies a point 7.7e-6 off a working row (objective 7.4075: a FALSE optimum in the
// harness's judgement); the strict row certificate alone withholds that certificate (kInexact,
// reason row_gray, for the caller's acceptance rule -- qp-fallback-removal; it was kNumericalError
// before), and with both options on the walk returns kInexact (row_gray) too.
TEST(QpWalkDegen, TheStrictRowCertificateRefusesLewispolsFalseOptimum) {
    const QpDump d = fixture("Ad_LEWISPOL_m0_rung3.txt");
    constexpr double kOracle = 7.618682952675449;
    const QpSolution src =
        test_support::solve_qp_dump(d, options_of(d), experimental_of(d, false, true));
    const QpSolution on =
        test_support::solve_qp_dump(d, options_of(d), experimental_of(d, true, true));
    for (const QpSolution *s : {&src, &on}) {
        if (s->status == QpStatus::kOptimal) {
            expect_kkt_point(d, *s);
            // A convex QP: no KKT point (to the judge's primal tolerance) is worse than the
            // optimum.
            EXPECT_LE(test_support::qp_dump_objective(d, s->x), kOracle * (1.0 + 1e-6));
        }
    }
#if HVEN_TEST_ROUTE_REFERENCE
    EXPECT_EQ(src.status, QpStatus::kInexact) << route(src);
    EXPECT_TRUE(src.certificate.fails(detail::QpCertificateRefusal::kRowGray)) << route(src);
    // DECLARED RE-PIN OF A WRONG ANSWER, qp-cert-contract (docs/notes/2026-12-qp-certificate-
    // driver-contract.md section 3.4; CHANGELOG): this pin held kOptimal on a point whose working
    // row is off by 5.8e-7 relative (58x tau_P) -- the stage-A note's LEWISPOL false optimum,
    // which the terminal certificate's repairs do not remove. It is never kOptimal: the walk's
    // own answer comes back kInexact (row_gray), the reading attached, for the caller to judge.
    EXPECT_EQ(on.status, QpStatus::kInexact) << route(on);
    EXPECT_EQ(on.certificate.reason, detail::QpCertificateRefusal::kRowGray) << route(on);
#else
    test_support::record_off_reference_route("QpWalkDegen.LEWISPOL", route(on));
#endif
}

// THE ROUNDING CHECK, reached by construction on the exact-step path. min 1/2 ||x||^2 s.t.
// a x0 = a, x0 <= 1 - gap (as the variable's bound, or as an inequality row), a = 1e-3. The
// equality row carries the walk to x0 = 1, the limit blocks it on the way, and the limit is
// dependent on the row alone, so the add site has no member to exchange and builds the certificate
// y = 1/a = 1000, which says x0 = 1. The site's own inequality compares the gap with the blocker's
// tolerance (1e-8 here); a proof has to beat what the rows it combines are allowed to miss,
// 10 |y| feasibility_tol = 1e-5. Between the two, at gap = 5e-7, the point (1 - gap, 0) meets every
// row and bound within feasibility_tol, so kInfeasible would be a false verdict: the check refuses
// it and the walk ends kNumericalError. At gap = 1e-3 the same certificate is a proof and the same
// walk says kInfeasible. Every quantity is a factor of 20 or more away from the line it is compared
// with, on every build.
//
// The border algebra refuses twice: no answer may end a walk on the border path before the pass is
// redone on the eliminated path (THE BORDER RETREAT, once per solve), where the same certificate is
// built and refused again.
//
// The ordinary step does not come this way at gap = 5e-7: its dual regularization (1e-8 against
// a^2 = 1e-6) stops the first step at x0 = 0.99, short of the limit, and no gap lies between the
// two tolerances and beyond that shortfall whatever a is. The refusal on that path is pinned by the
// two BRITGAS m47 dumps below.
TEST(QpWalkDegen, TheRoundingCheckRefusesACertificateTheRowTolerancesAbsorb) {
    constexpr double kScale = 1e-3;
    const auto problem = [&](double gap, bool as_row) {
        QpProblem qp;
        qp.H = Eigen::MatrixXd::Identity(2, 2).sparseView();
        qp.g = Vec::Zero(2);
        Eigen::MatrixXd ae(1, 2);
        ae << kScale, 0.0;
        qp.Ae = ae.sparseView();
        qp.be = Vec::Constant(1, kScale);
        qp.lower = Vec::Constant(2, -10.0);
        qp.upper = Vec::Constant(2, 10.0);
        Eigen::MatrixXd ai(as_row ? 1 : 0, 2);
        if (as_row) {
            ai << 1.0, 0.0;
        } else {
            qp.upper(0) = 1.0 - gap;
        }
        qp.Ai = ai.sparseView();
        qp.bi = Vec::Constant(as_row ? 1 : 0, 1.0 - gap);
        return qp;
    };
    for (const bool as_row : {false, true}) {
        for (const auto alg :
             {QpWorkingSetAlgebra::kSchurBorder, QpWorkingSetAlgebra::kRefactorize}) {
            const Index retreats = alg == QpWorkingSetAlgebra::kSchurBorder ? 1 : 0;
            SCOPED_TRACE(std::string(as_row ? "row" : "bound") +
                         (retreats == 1 ? " border" : " refactorize"));
            QpOptions o;
            o.working_set_algebra = alg;
            hven::detail::QpExperimental exact_steps;
            exact_steps.converged_refinement = true;
            exact_steps.strict_row_certificate = true;
            const QpEngine engine(o, 0, hven::linear::DensePolicy::kNever, exact_steps);

            constexpr double kAbsorbed = 5e-7;
            Vec inside(2);
            inside << 1.0 - kAbsorbed, 0.0;
            const QpProblem feasible = problem(kAbsorbed, as_row);
            ASSERT_LE((feasible.Ae * inside - feasible.be).lpNorm<Eigen::Infinity>(),
                      o.feasibility_tol)
                << "the premise: feasible within the tolerance";
            const QpSolution refused = engine.solve(feasible);
            EXPECT_NE(refused.status, QpStatus::kInfeasible) << route(refused);
            EXPECT_EQ(refused.status, QpStatus::kNumericalError) << route(refused);
            EXPECT_EQ(refused.counters.diagnostics.dep_border_retreats, retreats) << route(refused);
            EXPECT_EQ(refused.counters.diagnostics.farkas_rounding_refusals, 1 + retreats)
                << route(refused);

            const QpSolution proved = engine.solve(problem(1e-3, as_row));
            EXPECT_EQ(proved.status, QpStatus::kInfeasible) << route(proved);
            EXPECT_EQ(proved.counters.diagnostics.dep_infeasible_certificates, 1) << route(proved);
            EXPECT_EQ(proved.counters.diagnostics.farkas_rounding_refusals, 0) << route(proved);
        }
    }
}

// THE ROUNDING CHECK, exact-step path. Maros-Meszaros QFFFFF80 (corpus B): OPTIMAL, objective
// 873147.4605185632 (Clarabel and IPOPT agree). Before the check the converged walk returned
// kInfeasible from an add-site certificate whose implied bound sat inside its own rounding. The
// walk ends kNumericalError after about 500 minors, and whether such a certificate is formed on the
// way depends on the arithmetic of the build (it was with fast-math, it is not without), so the
// refusal is not asked for here: the test above reaches it by construction.
TEST(QpWalkDegen, TheExactStepWalkNeverCallsQfffff80Infeasible) {
    const QpDump d = fixture("MM_QFFFFF80.txt");
    const QpSolution on =
        test_support::solve_qp_dump(d, options_of(d), experimental_of(d, true, true));
    EXPECT_NE(on.status, QpStatus::kInfeasible) << "the oracle: optimal " << route(on);
    if (on.status == QpStatus::kOptimal) {
        EXPECT_NEAR(test_support::qp_dump_objective(d, on.x), 873147.4605185632, 1e-6 * 873147.46);
    }
#if !HVEN_TEST_ROUTE_REFERENCE
    test_support::record_off_reference_route("QpWalkDegen.QFFFFF80", route(on));
#endif
}

// The second Maros-Meszaros QP the converged walk answered kInfeasible before the rounding check:
// QSCFXM2 (corpus B), OPTIMAL, objective 27776161.578610715 (Clarabel, HiGHS and IPOPT agree). The
// option-on solve takes ~140 s in Release (one core), so it runs on Release builds only.
TEST(QpWalkDegen, TheRoundingCheckRefusesQscfxm2sUnsoundCertificate) {
#if !HVEN_TEST_RELEASE_BUILD
    GTEST_SKIP() << "~140 s in Release; a Debug build would spend tens of minutes";
#else
    const QpDump d = fixture("MM_QSCFXM2.txt");
    const QpSolution on =
        test_support::solve_qp_dump(d, options_of(d), experimental_of(d, true, true));
    EXPECT_NE(on.status, QpStatus::kInfeasible) << "the oracle: optimal " << route(on);
    if (on.status == QpStatus::kOptimal) {
        EXPECT_NEAR(test_support::qp_dump_objective(d, on.x), 27776161.578610715,
                    1e-6 * 27776161.58);
    }
    // The route is recorded, never pinned, on every build: a ~5000-minor trajectory that two
    // reference-dispatch CI runs of the same commit split (run 47633824020: the check fired;
    // run 47640307827: kNumericalError after 4740 minors with no refusal and an unadopted
    // fallback). The refusal itself is pinned by the constructed fixture above.
    test_support::record_off_reference_route("QpWalkDegen.QSCFXM2", route(on));
#endif
}

// THE ROUNDING CHECK, default path (it is not option-gated). BRITGAS default major 47 and its
// first elastic rung, from a TRAIN trajectory (the walk-degen round-2 attribution, corpus
// runs/walk-degen-r2-train-j): FEASIBLE (the LPs), IPOPT's local optimum -9.43597483371397e-5.
// The m8 walk returned kInfeasible on both -- an add-site certificate verify_farkas accepted, but
// that fails as a row-half certificate once its rounding floor is counted. No false kInfeasible.
TEST(QpWalkDegen, TheRoundingCheckRefusesBritgasM47sUnsoundCertificateOnTheDefaultPath) {
    for (const char *name : {"Tj_BRITGAS_m47_main.txt", "Tj_BRITGAS_m47_rung0.txt"}) {
        SCOPED_TRACE(name);
        const QpDump d = fixture(name);
        const QpSolution s =
            test_support::solve_qp_dump(d, options_of(d), experimental_of(d, false, false));
        EXPECT_NE(s.status, QpStatus::kInfeasible) << "the oracle: feasible " << route(s);
#if HVEN_TEST_ROUTE_REFERENCE
#if HVEN_TEST_RELEASE_BUILD
        EXPECT_EQ(s.status, QpStatus::kNumericalError) << route(s); // measured: both dumps
#endif
        EXPECT_GE(s.counters.diagnostics.farkas_rounding_refusals, 1) << route(s);
#else
        // Off the reference build this default-path walk takes another route (macOS/Accelerate,
        // CI run 47633824020: kOptimal at a point whose stationarity beyond rounding is 1.0e-4; no
        // walk-degen mechanism but the rounding check is armed with the options off, and whether
        // it fired there is UNOBSERVED). Recorded; the portable contract here is the rounding
        // check's own: no false kInfeasible.
        const hven::test_support::QpDumpKkt k = hven::test_support::qp_dump_kkt(d, s);
        test_support::record_off_reference_route(
            std::string("QpWalkDegen.") + name, route(s) + " stationarity_beyond_rounding=" +
                                                    std::to_string(k.stationarity_beyond_rounding));
#endif
    }
}

// ---------------------------------------------------------------------------------------------
// ONE WALK, ONE CAP, ONE RECORD (qp-fallback-removal; docs/notes/2026-12-qp-fallback-removal.md).
// The exact-step path's one-step fallback ran a second complete walk under a fresh minor cap and
// returned its verdict while the ledger record and the QP dump described the first walk (external
// review findings B3 and B5, reproduced on these three fixtures before the removal: max_iterations
// = 5 returned 10 minors on CRESC100 and ACOPR57, and the ledger and dump read kNumericalError
// where ACOPR57 / SPANHYD returned kOptimal and CRESC100 kInfeasible). With the options on, a
// public solve now honours QpOptions::max_iterations, and its ledger record and dump are the
// answer it returns. Contract only: no status is pinned, so it holds on every backend.
// ---------------------------------------------------------------------------------------------

namespace {

std::vector<QpDump> one_walk_fixtures() {
    return {fixture("Aq_CRESC100_m12_soc.txt"),
            hven::test_support::load_qp_dump(std::string(HVEN_QP_E2D4_FIXTURES) +
                                             "/ACOPR57_def-qp4.txt"),
            hven::test_support::load_qp_dump(std::string(HVEN_QP_DEGEN_FIXTURES) +
                                             "/Ad_SPANHYD_m43_main.txt")};
}

QpSolution solve_with(const QpEngine &engine, const QpDump &d) {
    return d.has_seed ? engine.solve(d.qp, d.seed, d.overrides) : engine.solve(d.qp, d.overrides);
}

} // namespace

TEST(QpWalkDegen, ACappedSolveWithTheOptionsOnHonoursMaxIterations) {
    for (const QpDump &d : one_walk_fixtures()) {
        const QpSolution free_run =
            test_support::solve_qp_dump(d, options_of(d), experimental_of(d, true, true));
        for (const Index cap : {Index{5}, std::max<Index>(1, free_run.counters.minor_iters - 1)}) {
            QpOptions o = options_of(d);
            o.max_iterations = cap;
            const QpEngine engine(o, d.threads, hven::linear::DensePolicy::kNever,
                                  experimental_of(d, true, true));
            const QpSolution s = solve_with(engine, d);
            EXPECT_LE(s.counters.minor_iters, cap) << "cap " << cap << " " << route(s);
        }
    }
}

TEST(QpWalkDegen, TheLedgerRecordAndTheQpDumpAreThePublicAnswer) {
    const fs::path root = fs::temp_directory_path() /
                          ("hven_walk_degen_one_record_" + std::to_string(std::random_device{}()));
    fs::remove_all(root);
    Index k = 0;
    for (const QpDump &d : one_walk_fixtures()) {
        QpEngine engine(options_of(d), d.threads, hven::linear::DensePolicy::kNever,
                        experimental_of(d, true, true));
        Ledger ledger;
        engine.attach_ledger(&ledger, "one_record");
        const fs::path dir = root / std::to_string(k++);
        detail::QpDumpConfig cfg;
        cfg.dir = dir.string();
        cfg.policy = QpDumpPolicy::kAll;
        engine.set_dump(cfg);
        const QpSolution s = solve_with(engine, d);
        ASSERT_EQ(ledger.records().size(), 1u);
        const SolveRecord &rec = ledger.records().front();
        EXPECT_EQ(rec.status, s.status) << route(s);
        EXPECT_EQ(rec.counters.minor_iters, s.counters.minor_iters);
        EXPECT_EQ(rec.counters.factorizations, s.counters.factorizations);
        std::vector<fs::path> files;
        for (const auto &e : fs::directory_iterator(dir)) {
            files.push_back(e.path());
        }
        ASSERT_EQ(files.size(), 1u);
        const QpDump w = hven::test_support::load_qp_dump(files.front().string());
        EXPECT_NE(w.result.find("status=" + std::to_string(static_cast<int>(s.status)) +
                                " minors=" + std::to_string(s.counters.minor_iters) + " "),
                  std::string::npos)
            << w.result << " | " << route(s);
        ASSERT_EQ(w.x_final.size(), s.x.size());
        for (Index i = 0; i < s.x.size(); ++i) {
            EXPECT_EQ(w.x_final(i), s.x(i)) << i;
        }
    }
    fs::remove_all(root);
}
