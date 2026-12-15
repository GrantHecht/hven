// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_qp_row_accuracy.cpp -- THE ROW-ACCURACY CAP (walk_engine.h, Degeneracy;
// QpSolveOverrides::row_accuracy_cap; docs/notes/2026-12-row-accuracy.md): the walk's terminal
// polish opens when the mandatory rows' l1 residual exceeds the caller's cap, under
// qp.converged_refinement only. The fixture (tests/qp/fixtures/row-accuracy/README.md) is
// ALLINITC's major-20 QP, where the converged answer certifies a row residual four times the
// NLP's own infeasibility h_k; the expectation is the oracle's (the exact face point).

#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <random>
#include <string>

#include <gtest/gtest.h>

#include <hven/detail/qp/qp_dump_writer.h>
#include <hven/detail/qp/walk/walk_engine.h>
#include <hven/experimental/counters.h>

#include "qp/support/portable_status.h"
#include "qp/support/qp_dump.h"

using namespace hven;
using namespace hven::detail;
using hven::test_support::QpDump;

namespace fs = std::filesystem;

namespace {

constexpr double kKappa = 0.1;                 // the SQP's kRowAccuracyKappa (sqp_solver_impl.h)
constexpr double kHk = 8.2100992671030326e-13; // |be|: ALLINITC's infeasibility at major 20
constexpr double kOracleObj = 1.474953060794213e-05;  // Clarabel, KKT-verified
const double kExactX0 = kHk / 1.8122295792593355e-06; // the face's row solved exactly

QpDump allinitc() {
    return hven::test_support::load_qp_dump(std::string(HVEN_QP_ROW_ACCURACY_FIXTURES) +
                                            "/Td_ALLINITC_m20_main.txt");
}

// One arm: the engine's options and its experimental configuration.
struct Arm {
    QpOptions o;
    hven::detail::QpExperimental x;
};

// The dump's options with the experimental keys qp.converged_refinement and
// qp.strict_row_certificate set.
Arm on_options(const QpDump &d) {
    Arm a{d.opts, {}};
    a.x.converged_refinement = true;
    a.x.strict_row_certificate = true;
    return a;
}

QpSolution solve(const QpDump &d, const Arm &arm, const QpSolveOverrides &ov) {
    const QpEngine engine(arm.o, d.threads, hven::linear::DensePolicy::kNever, arm.x);
    return d.has_seed ? engine.solve(d.qp, d.seed, ov) : engine.solve(d.qp, ov);
}

double row_residual(const QpDump &d, const QpSolution &s) {
    return (d.qp.Ae * s.x - d.qp.be).lpNorm<1>();
}

double objective(const QpDump &d, const Vec &x) {
    return 0.5 * x.dot(d.qp.H.selfadjointView<Eigen::Upper>() * x) + d.qp.g.dot(x);
}

QpSolveOverrides capped(const QpDump &d, double cap) {
    QpSolveOverrides ov = d.overrides;
    ov.row_accuracy_cap = cap;
    ov.row_accuracy_eq_rows = d.qp.me();
    return ov;
}

} // namespace

TEST(QpRowAccuracy, TheDefaultOverridesCarryNoCap) {
    const QpSolveOverrides ov;
    EXPECT_TRUE(std::isinf(ov.row_accuracy_cap));
    EXPECT_GT(ov.row_accuracy_cap, 0.0);
    EXPECT_EQ(ov.row_accuracy_eq_rows, -1);
}

TEST(QpRowAccuracy, ACapOfNanNegativeOrTooManyRowsIsRefusedAtTheBoundary) {
    const QpDump d = allinitc();
    const Arm o = on_options(d);
    QpSolveOverrides nan_cap = d.overrides;
    nan_cap.row_accuracy_cap = std::numeric_limits<double>::quiet_NaN();
    EXPECT_THROW((void)solve(d, o, nan_cap), std::invalid_argument);
    QpSolveOverrides neg_cap = d.overrides;
    neg_cap.row_accuracy_cap = -1.0;
    EXPECT_THROW((void)solve(d, o, neg_cap), std::invalid_argument);
    QpSolveOverrides rows = capped(d, 1.0);
    rows.row_accuracy_eq_rows = d.qp.me() + 1;
    EXPECT_THROW((void)solve(d, o, rows), std::invalid_argument);
    rows.row_accuracy_eq_rows = -2;
    EXPECT_THROW((void)solve(d, o, rows), std::invalid_argument);
}

// The fields are inert with the option off (qp_types.h: unread unless armed), so an option-off
// solve never refuses them -- and answers exactly as with the defaults.
TEST(QpRowAccuracy, TheInertFieldsAreNotValidatedWithTheOptionOff) {
    const QpDump d = allinitc();
    const Arm off{d.opts, {}};
    const QpSolution ref = solve(d, off, d.overrides);
    QpSolveOverrides bad = d.overrides;
    bad.row_accuracy_cap = std::numeric_limits<double>::quiet_NaN();
    bad.row_accuracy_eq_rows = d.qp.me() + 7;
    const QpSolution s = solve(d, off, bad);
    EXPECT_EQ(s.status, ref.status);
    EXPECT_EQ(s.x, ref.x);
    bad.row_accuracy_cap = -1.0;
    bad.row_accuracy_eq_rows = -2;
    EXPECT_NO_THROW((void)solve(d, off, bad));
}

// The defect the cap answers, pinned as measured: with the options on and no cap the walk
// certifies kOptimal with the row violated by MORE than h_k (the regularized step ignores a row
// whose stiffness a0^2 / H00 = 1.6e-19 is eleven decades below dual_mu, and the converged
// refinement cannot take the footprint back out).
TEST(QpRowAccuracy, AllinitcMajor20WithoutTheCapCertifiesARowPastTheNlpsInfeasibility) {
    const QpDump d = allinitc();
    ASSERT_EQ(d.qp.me(), 1);
    ASSERT_EQ(d.qp.mi(), 0);
    ASSERT_DOUBLE_EQ(std::abs(d.qp.be(0)), kHk);
    EXPECT_TRUE(std::isinf(d.overrides.row_accuracy_cap)) << "an m8 dump loads with no cap";
    const QpSolution s = solve(d, on_options(d), d.overrides);
#if HVEN_TEST_ROUTE_REFERENCE
    ASSERT_EQ(s.status, QpStatus::kOptimal);
    EXPECT_EQ(
        s.counters.diagnostics.experimental.get<hven::experimental::QpRowAccuracyPolishOpens>(), 0);
    EXPECT_GT(row_residual(d, s), kHk) << "the measured defect: 3.3e-12 against h_k 8.2e-13";
#else
    // The defect is a round-off-scale reading (3.3e-12 against 8.2e-13, a row whose stiffness is
    // eleven decades under dual_mu), so whether the uncapped walk certifies, and where its row
    // lands, is the reference build's route. Portable: certified kOptimal or an honest exit; with
    // no cap the polish never opens.
    hven::test_support::expect_portable_feasible_status(s, "allinitc_m20_uncapped");
    EXPECT_EQ(
        s.counters.diagnostics.experimental.get<hven::experimental::QpRowAccuracyPolishOpens>(), 0);
    hven::test_support::record_off_reference_route(
        "allinitc_m20_uncapped_row", "row_residual=" + std::to_string(row_residual(d, s)));
#endif
}

// With the SQP's cap (kappa * h_k) the polish opens, re-solves the face with dual_mu = 0 and the
// answer is the oracle's: the exact face point, its row within the cap, the oracle's objective.
TEST(QpRowAccuracy, AllinitcMajor20UnderTheCapReturnsTheOraclesExactFacePoint) {
    const QpDump d = allinitc();
    const QpSolution s = solve(d, on_options(d), capped(d, kKappa * kHk));
#if HVEN_TEST_ROUTE_REFERENCE
    ASSERT_EQ(s.status, QpStatus::kOptimal);
    EXPECT_GE(
        s.counters.diagnostics.experimental.get<hven::experimental::QpRowAccuracyPolishOpens>(), 1);
    EXPECT_GE(s.counters.diagnostics.terminal_polish_adopted, 1);
#else
    // Portable contract of the cap: a kOptimal answer meets it (the whole point of the option);
    // anything else is an honest exit. Whether the polish opens is the reference route.
    if (!hven::test_support::expect_portable_feasible_status(s, "allinitc_m20_capped")) {
        return;
    }
#endif
    EXPECT_LE(row_residual(d, s), kKappa * kHk);
    EXPECT_NEAR(s.x(0), kExactX0, 1e-6 * kExactX0);
    EXPECT_NEAR(s.x(1), 0.0, 1e-15);
    EXPECT_NEAR(objective(d, s.x), kOracleObj, 1e-6 * kOracleObj);
    const hven::test_support::QpDumpKkt k = hven::test_support::qp_dump_kkt(d, s);
    EXPECT_LE(k.stationarity_beyond_rounding, 1e-6);
    EXPECT_LE(k.sign, 1e-6 * k.scale);
}

// A cap the answer already meets moves nothing: the walk's answer is bit-identical to the
// uncapped one (the reading is the only work done).
TEST(QpRowAccuracy, ACapTheAnswerAlreadyMeetsChangesNothing) {
    const QpDump d = allinitc();
    const Arm o = on_options(d);
    const QpSolution a = solve(d, o, d.overrides);
    const QpSolution b = solve(d, o, capped(d, 1.0));
    EXPECT_EQ(
        b.counters.diagnostics.experimental.get<hven::experimental::QpRowAccuracyPolishOpens>(), 0);
    EXPECT_EQ(a.status, b.status);
    EXPECT_EQ(a.x, b.x);
    EXPECT_EQ(a.lambda_e, b.lambda_e);
    EXPECT_EQ(a.z, b.z);
    EXPECT_EQ(a.counters, b.counters);
}

// INERT WHEN OFF: with converged_refinement off (the default walk) any cap is unread -- the same
// status, point, multipliers and every counter as with no cap at all.
TEST(QpRowAccuracy, TheCapIsInertWithConvergedRefinementOff) {
    const QpDump d = allinitc();
    for (const bool src : {false, true}) {
        Arm o{d.opts, {}};
        o.x.strict_row_certificate = src;
        const QpSolution a = solve(d, o, d.overrides);
        for (const double cap : {0.0, kKappa * kHk, 1.0}) {
            const QpSolution b = solve(d, o, capped(d, cap));
            EXPECT_EQ(b.counters.diagnostics.experimental
                          .get<hven::experimental::QpRowAccuracyPolishOpens>(),
                      0)
                << cap;
            EXPECT_EQ(a.status, b.status) << cap;
            EXPECT_EQ(a.x, b.x) << cap;
            EXPECT_EQ(a.lambda_e, b.lambda_e) << cap;
            EXPECT_EQ(a.lambda_i, b.lambda_i) << cap;
            EXPECT_EQ(a.z, b.z) << cap;
            EXPECT_EQ(a.counters, b.counters) << cap;
        }
    }
}

// The reading itself: l1 over the leading eq_rows equality rows and the working inequality rows'
// positive parts, no row scale, and its rounding floor.
TEST(QpRowAccuracy, TheReadingSumsTheMandatoryRowsAndCarriesItsRoundingFloor) {
    QpProblem qp;
    qp.H = SpMatRM(2, 2);
    qp.g = Vec::Zero(2);
    std::vector<Eigen::Triplet<double>> te{{0, 0, 1.0}, {1, 1, 2.0}};
    qp.Ae = SpMatRM(2, 2);
    qp.Ae.setFromTriplets(te.begin(), te.end());
    qp.be = Vec(2);
    qp.be << 1.0, 1.0;
    std::vector<Eigen::Triplet<double>> ti{{0, 0, 1.0}, {1, 1, 1.0}};
    qp.Ai = SpMatRM(2, 2);
    qp.Ai.setFromTriplets(ti.begin(), ti.end());
    qp.bi = Vec(2);
    qp.bi << 0.5, 0.0;
    qp.lower = Vec::Constant(2, -10.0);
    qp.upper = Vec::Constant(2, 10.0);
    Vec x(2);
    x << 1.25, 0.25; // eq residuals 0.25, -0.5; ineq residuals 0.75 (row 0), 0.25 (row 1)
    WorkingSet ws(2, 2);
    ws.add_ineq(1);
    const RowAccuracyReading all = row_accuracy_reading(qp, ws, x, 2);
    EXPECT_DOUBLE_EQ(all.residual, 0.25 + 0.5 + 0.25); // row 0 of Ai is not working
    const RowAccuracyReading first = row_accuracy_reading(qp, ws, x, 1);
    EXPECT_DOUBLE_EQ(first.residual, 0.25 + 0.25);
    const double u = 0.5 * std::numeric_limits<double>::epsilon();
    EXPECT_DOUBLE_EQ(first.floor, 2.0 * u * (1.25 + 1.0) + 2.0 * u * (0.25 + 0.0));
    EXPECT_TRUE(first.exceeds(0.4));
    EXPECT_FALSE(first.exceeds(0.5));
    // Below the floor a cap reads as the floor; a NaN residual always exceeds.
    x << 1.0, 0.5; // both equality rows met exactly
    WorkingSet none(2, 2);
    const RowAccuracyReading clean = row_accuracy_reading(qp, none, x, 2);
    EXPECT_EQ(clean.residual, 0.0);
    EXPECT_FALSE(clean.exceeds(0.0));
    x(0) = std::numeric_limits<double>::quiet_NaN();
    EXPECT_TRUE(row_accuracy_reading(qp, none, x, 2).exceeds(1e300));
}

// THE DUMP RECORDS THE CAP (so the oracle harness replays a capped solve faithfully), only when it
// is set: an uncapped dump's overrides line is byte-identical to the format before the field, and
// such a dump (every dump written before it) loads with no cap.
TEST(QpRowAccuracy, TheCapRoundTripsThroughTheQpDumpAndIsAbsentWhenUnset) {
    const fs::path dir = fs::temp_directory_path() /
                         ("hven_row_accuracy_dump_rt_" + std::to_string(std::random_device{}()));
    fs::remove_all(dir);
    const QpDump src = allinitc();
    const QpCounters counters;
    const Vec x = Vec::Zero(src.qp.n());
    detail::QpDumpConfig cfg;
    cfg.dir = dir.string();
    cfg.policy = QpDumpPolicy::kAll;
    cfg.solver_id = 5151;
    const detail::QpDumpTag tag;
    const detail::QpExperimental xo; // required since version 2 (the default configuration)
    const auto write = [&](const QpSolveOverrides &ov) {
        detail::QpDumpSolve ds;
        ds.qp = &src.qp;
        ds.opts = &src.opts;
        ds.overrides = &ov;
        ds.counters = &counters;
        ds.x_final = &x;
        ds.experimental = &xo;
        return detail::write_qp_dump(cfg, tag, ds);
    };
    const auto overrides_line = [](const std::string &path) {
        std::ifstream f(path);
        std::string line;
        while (std::getline(f, line)) {
            if (line.rfind("overrides ", 0) == 0) {
                return line;
            }
        }
        return std::string();
    };
    QpSolveOverrides plain;
    plain.trust_region_radius = 1.0;
    plain.dual_regularization = 1e-8;
    const std::string p0 = write(plain);
    EXPECT_EQ(overrides_line(p0), "overrides 1 -1 1e-08");
    const QpDump d0 = hven::test_support::load_qp_dump(p0);
    EXPECT_TRUE(std::isinf(d0.overrides.row_accuracy_cap));
    EXPECT_EQ(d0.overrides.row_accuracy_eq_rows, -1);

    QpSolveOverrides cap = plain;
    cap.row_accuracy_cap = kKappa * kHk;
    cap.row_accuracy_eq_rows = 1;
    const QpDump d1 = hven::test_support::load_qp_dump(write(cap));
    EXPECT_EQ(d1.overrides.row_accuracy_cap, kKappa * kHk); // %.17g round-trips bit-exactly
    EXPECT_EQ(d1.overrides.row_accuracy_eq_rows, 1);
    EXPECT_EQ(d1.overrides.trust_region_radius, 1.0);
    EXPECT_EQ(d1.overrides.dual_regularization, 1e-8);
    // The fixture itself is an old-format dump.
    EXPECT_TRUE(std::isinf(src.overrides.row_accuracy_cap));
    fs::remove_all(dir);
}
