// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// THE WARM MATRIX (M6 W5 T8.5).
//
// One protocol, two identities (design 2.4). This file pins the PROTOCOL
// itself, across BOTH engines and both routes, which is why it lives in the
// shared solver/ suite rather than in either engine's:
//
//   THE PAYLOAD ROUTE -- `solve(model, x0, const WarmStart &, budget)` on
//   the interior-point solver and on the SQP driver. `WarmStart` is the
//   declared-space currency: it carries a `DeclarationKey` stamp, it crosses
//   between engines, and it is the value `SolveResult::export_warm_start()`
//   hands back. Its rule is
//
//       IDENTITY MISMATCH REFUSES -- block lengths, then the stamp, both
//       `std::invalid_argument`, on both engines, and on the SQP in EVERY
//       `qp_mode` including kIpqp (M5 ruling 4's mode-local cold grade retired).
//       PATTERN MISMATCH DEGRADES -- a payload never saw a model, so it carries
//       structure hash 0 and caps at kSeeded by construction. (That cap is the
//       SQP's; the interior-point engine applies a WHOLE payload at a kWarm
//       ceiling -- see the four-rung ladder at the bottom of this file.)
//       VALUE DEFECTS DEGRADE -- the SQP's seeded clamp band, the IPM's
//       floor/cap, counted as they always were. ONE EXCEPTION, and it is a
//       refusal rather than a degrade: a NON-FINITE entry in a payload's CORE
//       blocks is refused at the hand-over on both engines. Only the NATIVE
//       route degrades a non-finite value (to kCold).
//
//   THE NATIVE ROUTE -- `solve(bridge, x0, const SqpWarmState &, budget)`, the
//   LABELLED SQP-ONLY entry. It carries no stamp, so nothing on it is ever
//   refused for identity; every defect DEGRADES, exactly as before T8.5.
//
// AND THE MULTIPLIERS-ONLY SEED, the payload form whose `primal_` is EMPTY:
// `x0` is the start, the multipliers travel, a polish extension is IGNORED and
// COUNTED, and an empty `primal_` beside a populated `bound_lmults_` is refused
// at the hand-over.
//
// The engine-specific halves of the currency -- the export's declared-space
// mapping, the polish extension's own codec, the IPM's bound-dual seeding --
// stay in tests/ipm/test_ipm_warm_start.cpp and
// tests/warmstart/test_sqp_warm_currency.cpp. What is here is only what has to be
// true of BOTH.

#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/core/ledger.h>
#include <hven/core/start_level.h>
#include <hven/detail/model/nlp_adapter.h>
#include <hven/detail/model/nlp_model_assembly.h>
#include <hven/detail/model/nlp_problem_model.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/solver/result_access.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/detail/warmstart/crossover.h>
#include <hven/detail/warmstart/sqp_warm_access.h>
#include <hven/detail/warmstart/warm_start_access.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/ipm/ipm_solver_types.h>
#include <hven/sqp/sqp_solver_types.h>
#include <hven/trace/json_lines_trace_sink.h>
#include <hven/warmstart/ipm_polish_extension.h>
#include <hven/warmstart/seeding.h>
#include <hven/warmstart/sqp_warm_start.h>
#include <hven/warmstart/warm_start.h>

#include "model/support/hs071_problem.h"

namespace {
using hven::detail::SqpWarmAccess;
} // namespace

namespace {
using hven::detail::WarmStartAccess;
} // namespace

namespace {

using hven::declaration_key;
using hven::kIpmPolishTag;
using hven::SolveStatus;
using hven::SqpOptions;
using hven::SqpResult;
using hven::SqpSolver;
using hven::StartLevel;
using hven::WarmStart;
using hven::detail::NlpModelAssembly;
using hven::detail::NlpProblemModel;
using hven::detail::SqpWarmState;
using Vec = Eigen::VectorXd;

// A SECOND declared problem, deliberately UNLIKE HS071 in its declared
// dimensions: three variables, one equality row, no inequality rows. Handing
// HS071's payload to this one is the identity mismatch every REFUSES pin below
// is built on -- and it is a mismatch in the block lengths AND in the stamp, so
// the two checks are exercised in the order the engines run them.
struct ThreeVarProblem final : hven::Nlp {
    hven::NlpDimensions dimensions() const override {
        return {num_vars(), num_cons(), num_jac_nonzeros(), num_hess_nonzeros()};
    }

    int num_vars() const { return 3; }
    int num_cons() const { return 1; }
    int num_jac_nonzeros() const { return 3; }
    int num_hess_nonzeros() const { return 3; }

    void bounds(Eigen::Ref<Vec> xl, Eigen::Ref<Vec> xu, Eigen::Ref<Vec> gl,
                Eigen::Ref<Vec> gu) const override {
        xl << -10.0, -10.0, -10.0;
        xu << 10.0, 10.0, 10.0;
        gl << 3.0;
        gu << 3.0;
    }
    double eval_f(hven::ConstVecRef x) const override { return 0.5 * x.squaredNorm(); }
    void eval_grad_f(hven::detail::ConstEigenRef<Vec> x, Eigen::Ref<Vec> g) const override {
        g = x;
    }
    void eval_g(hven::detail::ConstEigenRef<Vec> x, Eigen::Ref<Vec> g) const override {
        g[0] = x.sum();
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0, 0;
        c << 0, 1, 2;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1, 2;
        c << 0, 1, 2;
    }
    void eval_jacobian(hven::detail::ConstEigenRef<Vec>, Eigen::Ref<Vec> v) const override {
        v.setOnes();
    }
    void eval_hessian(hven::detail::ConstEigenRef<Vec>, double obj_factor,
                      hven::detail::ConstEigenRef<Vec>, Eigen::Ref<Vec> v) const override {
        v.setConstant(obj_factor);
    }
    std::string name() const override { return "WarmProtocolThreeVar"; }
};

Vec hs071_start() {
    Vec x0(4);
    x0 << 1.0, 5.0, 5.0, 1.0;
    return x0;
}

SqpOptions quiet_sqp(hven::QpMode mode = hven::QpMode::kWalk) {
    SqpOptions o;
    o.common.verbosity = hven::Verbosity::kSilent;
    o.qp_mode = mode;
    return o;
}

hven::IpmOptions quiet_ipm(const hven::IpmSolver &solver) {
    hven::IpmOptions o = solver.options();
    o.common.verbosity = hven::Verbosity::kSilent;
    return o;
}

// One converged interior-point solve of HS071, and the payload it exports.
// Every pin below that needs "a real, well-formed payload for HS071" takes it
// from here, so no test hand-builds a value the engines would never have
// produced.
struct Hs071Export {
    std::shared_ptr<hven::Nlp> problem;
    std::shared_ptr<hven::detail::NonLinearProgram> program;
    hven::IpmSolver ipm;
    WarmStart payload;

    Hs071Export()
        : problem(std::make_shared<hven_model_tests::Hs071Problem>()),
          program(hven::detail::make_nlp_program(problem)) {
        ipm.set_options(quiet_ipm(ipm));
        const hven::IpmResult r = ipm.solve(hven::detail::problem_ref(*program), hs071_start());
        EXPECT_EQ(r.status, SolveStatus::kOptimal);
        const WarmStart snapshot = r.warm_start;
        EXPECT_TRUE(!snapshot.empty());
        payload = snapshot;
    }
};

// The multipliers-only form of a payload: the two row blocks and the stamp
// kept, the point and the bound prices dropped.
WarmStart seed_form(const WarmStart &full) {
    WarmStart seed;
    WarmStartAccess::eq(seed) = WarmStartAccess::eq(full);
    WarmStartAccess::iq(seed) = WarmStartAccess::iq(full);
    WarmStartAccess::key(seed) = WarmStartAccess::key(full);
    return seed;
}

// ---------------------------------------------------------------------------
// BITWISE COMPARISON OF TWO IpmResults (M6 W5 T8.5 fix round 1)
//
// The claim two pins below make is "the same solve, bit for bit in every
// reported number". `EXPECT_EQ` on a double does not establish it: it is `==`,
// which reports +0.0 and -0.0 EQUAL and every NaN UNEQUAL -- so a diagnostic
// that is NaN on both sides (the honest report when a quantity was not
// measured) fails it, and a sign flip through zero passes it. Both of those
// are exactly the cases a warm-start ceiling could plausibly disturb.
//
// So the comparison below is over REPRESENTATIONS -- `std::bit_cast` to
// `uint64_t` -- and over an EXPLICITLY ENUMERATED list of fields rather than
// the four the first version happened to check.
//
// WHAT IS COMPARED: `status`, `iterations`; the six declared-space blocks `x`,
// `lambda_e`, `lambda_i`, `z`, `ce`, `ci` (widths and every entry); the
// treatment's own two rows `internal_fixed_ce`/`internal_fixed_lambda_e`; `f`;
// the four DECLARED diagnostics `stationarity`, `feasibility_e`,
// `feasibility_i`, `complementarity` (NaN-aware, by bit pattern -- NaN on both
// sides is AGREEMENT here); the engine's own four terminal residuals
// `kkt_inf`, `barr_inf`, `econ_inf`, `icon_inf`; `fixed_variable_treatment`;
// the work counters `kkt_analyses_this_call`, `kkt_analyses_total` and all
// five of `kkt_factor_counters`; `soc_steps_taken`, `watchdog_activations`,
// `recovery_depth_histogram`; the nine last-phase globalization diagnostics;
// `evaluation_errors`, `counters`, the phase reports; and the `phases`
// vector's NON-TIMING fields (`phase`, `status`, `iterations`, `ran`).
//
// WHAT IS EXCLUDED, and why -- three groups, and nothing else:
//
//   1. EVERY TIMING FIELD: `total_time`, `pre_time`, `func_time`, `kkt_time`,
//      `print_time`, `solver_init_time`, the base's `wall_seconds`, and each
//      phase's `phase_seconds`. Wall-clock is informational in this project
//      and never asserted (CLAUDE.md section 7); two runs of one solve differ
//      in them by construction.
//   2. `payload_ignored`: THE ONE DECLARED DIFFERENCE the cold-ceiling pin
//      exists to show (1 against 0). It is asserted directly, beside the call
//      to this helper, rather than swept into it.
//   3. `factor_mem` and `factor_flops`: reported BY THE BACKEND out of its own
//      last factorization rather than computed here, so they measure MKL's
//      bookkeeping, not this engine's arithmetic. And `export_snapshot_`,
//      which is a VALUE rather than a reported number; its contents are pinned
//      by RoundTripIpmToSqpToIpmStillWorks below.
// ---------------------------------------------------------------------------

// Bit-for-bit equality of two doubles: NaN equals NaN, +0.0 does NOT equal
// -0.0. `EXPECT_EQ` gets both of those backwards for this purpose.
bool same_bits(double a, double b) {
    return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b);
}

::testing::AssertionResult bits_equal(const char *field, double a, double b) {
    if (same_bits(a, b)) {
        return ::testing::AssertionSuccess();
    }
    return ::testing::AssertionFailure()
           << field << " differs: " << a << " (0x" << std::hex << std::bit_cast<std::uint64_t>(a)
           << std::dec << ") vs " << b << " (0x" << std::hex << std::bit_cast<std::uint64_t>(b)
           << std::dec << ")";
}

void expect_blocks_bitwise_equal(const char *name, const Vec &a, const Vec &b) {
    ASSERT_EQ(a.size(), b.size()) << name << ": declared width";
    for (Eigen::Index i = 0; i < a.size(); i++) {
        EXPECT_TRUE(bits_equal(name, a[i], b[i])) << " at entry " << i;
    }
}

// The whole enumerated comparison. `label` names what the two results are, so a
// failure says which pin it belongs to.
void expect_same_reported_numbers(const hven::IpmResult &a, const hven::IpmResult &b,
                                  const char *label) {
    SCOPED_TRACE(label);

    EXPECT_EQ(a.status, b.status);
    EXPECT_EQ(a.iterations, b.iterations);
    EXPECT_EQ(a.fixed_variable_treatment, b.fixed_variable_treatment);

    expect_blocks_bitwise_equal("x", a.x, b.x);
    expect_blocks_bitwise_equal("lambda_e", hven::detail::engine_rows(a).lambda_e,
                                hven::detail::engine_rows(b).lambda_e);
    expect_blocks_bitwise_equal("lambda_i", hven::detail::engine_rows(a).lambda_i,
                                hven::detail::engine_rows(b).lambda_i);
    expect_blocks_bitwise_equal("z", a.z, b.z);
    expect_blocks_bitwise_equal("ce", hven::detail::engine_rows(a).ce,
                                hven::detail::engine_rows(b).ce);
    expect_blocks_bitwise_equal("ci", hven::detail::engine_rows(a).ci,
                                hven::detail::engine_rows(b).ci);
    expect_blocks_bitwise_equal("internal_fixed_ce", a.internal_fixed_ce, b.internal_fixed_ce);
    expect_blocks_bitwise_equal("internal_fixed_lambda_e", a.internal_fixed_lambda_e,
                                b.internal_fixed_lambda_e);

    EXPECT_TRUE(bits_equal("f", a.f, b.f));
    // The four DECLARED diagnostics, NaN-aware: NaN on both sides is agreement,
    // which is the whole reason this is a bit comparison and not `==`.
    EXPECT_TRUE(bits_equal("stationarity", a.stationarity, b.stationarity));
    EXPECT_TRUE(bits_equal("feasibility", a.feasibility, b.feasibility));
    EXPECT_TRUE(bits_equal("complementarity", a.complementarity, b.complementarity));
    // The engine's own four.
    EXPECT_TRUE(bits_equal("kkt_inf", a.convergence.stationarity, b.convergence.stationarity));
    EXPECT_TRUE(
        bits_equal("barr_inf", a.convergence.complementarity, b.convergence.complementarity));
    EXPECT_TRUE(bits_equal("econ_inf", a.convergence.equality, b.convergence.equality));
    EXPECT_TRUE(bits_equal("icon_inf", a.convergence.inequality, b.convergence.inequality));

    EXPECT_EQ(a.counters.soc_steps, b.counters.soc_steps);
    EXPECT_EQ(a.counters.watchdog_activations, b.counters.watchdog_activations);
    EXPECT_EQ(a.counters.recovery_depth_histogram, b.counters.recovery_depth_histogram);

    EXPECT_EQ(last_ran_phase(a)->funnel_width, last_ran_phase(b)->funnel_width);
    EXPECT_EQ(last_ran_phase(a)->filter_size, last_ran_phase(b)->filter_size);
    EXPECT_EQ(last_ran_phase(a)->filter_resets, last_ran_phase(b)->filter_resets);
    EXPECT_EQ(last_ran_phase(a)->monotone_switches, last_ran_phase(b)->monotone_switches);
    EXPECT_EQ(last_ran_phase(a)->monotone_iterations, last_ran_phase(b)->monotone_iterations);
    EXPECT_EQ(last_ran_phase(a)->restoration_entries, last_ran_phase(b)->restoration_entries);
    EXPECT_EQ(last_ran_phase(a)->restoration_iters, last_ran_phase(b)->restoration_iters);
    EXPECT_EQ(last_ran_phase(a)->proximal_regularization_primal,
              last_ran_phase(b)->proximal_regularization_primal);
    EXPECT_EQ(last_ran_phase(a)->proximal_regularization_dual,
              last_ran_phase(b)->proximal_regularization_dual);
    EXPECT_EQ(a.evaluation_errors.last_message, b.evaluation_errors.last_message);
    EXPECT_EQ(last_ran_phase(a)->kkt_factor_status, last_ran_phase(b)->kkt_factor_status);

    EXPECT_EQ(a.counters.symbolic_analyses, b.counters.symbolic_analyses);
    EXPECT_EQ(a.kkt_analyses_total, b.kkt_analyses_total);
    EXPECT_EQ(a.kkt_factor_counters.analyze_count, b.kkt_factor_counters.analyze_count);
    EXPECT_EQ(a.kkt_factor_counters.factorize_count, b.kkt_factor_counters.factorize_count);
    EXPECT_EQ(a.kkt_factor_counters.solve_count, b.kkt_factor_counters.solve_count);
    EXPECT_EQ(a.kkt_factor_counters.partial_solve_count, b.kkt_factor_counters.partial_solve_count);
    EXPECT_EQ(a.kkt_factor_counters.pattern_verify_count,
              b.kkt_factor_counters.pattern_verify_count);

    EXPECT_EQ(a.counters.polish_ignored, b.counters.polish_ignored);

    // The per-phase account, non-timing fields only.
    ASSERT_EQ(a.phases.size(), b.phases.size());
    for (std::size_t k = 0; k < a.phases.size(); k++) {
        SCOPED_TRACE("phase " + std::to_string(k));
        EXPECT_EQ(a.phases[k].phase, b.phases[k].phase);
        EXPECT_EQ(a.phases[k].status, b.phases[k].status);
        EXPECT_EQ(a.phases[k].iterations, b.phases[k].iterations);
        EXPECT_EQ(a.phases[k].ran, b.phases[k].ran);
    }
}

// A SQP-side view of one Nlp, kept alive with its bridge.
struct SqpView {
    std::shared_ptr<NlpProblemModel> model;
    std::shared_ptr<NlpModelAssembly> bridge;

    explicit SqpView(std::shared_ptr<hven::Nlp> problem)
        : model(std::make_shared<NlpProblemModel>(std::move(problem))),
          bridge(std::make_shared<NlpModelAssembly>(model)) {}
};

} // namespace

// ===========================================================================
// IDENTITY REFUSES -- on both engines, and on the SQP in every qp_mode
// ===========================================================================

TEST(WarmProtocol, PayloadStampMismatchRefusesOnBothEngines) {
    const Hs071Export exported;
    ASSERT_EQ(WarmStartAccess::primal(exported.payload).size(), 4);

    // --- The interior-point engine ---
    const auto three = std::make_shared<ThreeVarProblem>();
    const auto ipm_program = hven::detail::make_nlp_program(three);
    hven::IpmSolver ipm;
    ipm.set_options(quiet_ipm(ipm));
    EXPECT_THROW(
        (void)ipm.solve(hven::detail::problem_ref(*ipm_program), Vec::Zero(3), exported.payload),
        std::invalid_argument);

    // --- The SQP engine, in EVERY mode ---
    //
    // THE POINT OF THE LOOP (M6 W5 T8.5, owner ruling). Before this task kIpqp
    // COLD-GRADED exactly this case where kWalk and kSsn threw, so the answer to
    // "is this payload this problem's?" depended on which QP kernel the driver
    // was configured for. It does not any more.
    SqpView view(three);
    for (const hven::QpMode mode : {hven::QpMode::kWalk, hven::QpMode::kSsn, hven::QpMode::kIpqp}) {
        SqpSolver driver{quiet_sqp(mode)};
        EXPECT_THROW((void)driver.solve(hven::detail::problem_ref(*view.bridge),
                                        view.model->start_point(), exported.payload),
                     std::invalid_argument)
            << "qp_mode ordinal " << static_cast<int>(mode);
    }
}

// The SAME refusal, not merely the same exception type: one identity check, one
// message, whatever the kernel. Stated separately from the pin above because
// "all three throw" would be satisfied by three different diagnostics, and the
// ruling is that there is now ONE.
TEST(WarmProtocol, KIpmModeNoLongerColdGradesAMismatch) {
    const Hs071Export exported;
    const auto three = std::make_shared<ThreeVarProblem>();
    SqpView view(three);

    const auto message_for = [&](hven::QpMode mode) {
        SqpSolver driver{quiet_sqp(mode)};
        try {
            (void)driver.solve(hven::detail::problem_ref(*view.bridge), view.model->start_point(),
                               exported.payload);
        } catch (const std::invalid_argument &error) {
            return std::string(error.what());
        }
        return std::string{};
    };

    const std::string walk = message_for(hven::QpMode::kWalk);
    const std::string ssn = message_for(hven::QpMode::kSsn);
    const std::string ipm = message_for(hven::QpMode::kIpqp);

    ASSERT_FALSE(walk.empty()) << "the kWalk refusal is the reference, and it must fire";
    EXPECT_EQ(walk, ssn);
    EXPECT_EQ(walk, ipm) << "M5 ruling 4's mode-local cold grade is RETIRED: kIpm refuses an "
                            "identity mismatch exactly as kWalk does";
    EXPECT_NE(walk.find("SqpSolver::solve"), std::string::npos) << walk;
}

// ===========================================================================
// THE MULTIPLIERS-ONLY SEED
// ===========================================================================

TEST(WarmProtocol, MultipliersOnlySeedResolvesSeededOnSqp) {
    const Hs071Export exported;
    const WarmStart seed = seed_form(exported.payload);
    ASSERT_EQ(WarmStartAccess::primal(seed).size(), 0);
    ASSERT_EQ(WarmStartAccess::bound(seed).size(), 0);
    ASSERT_EQ(WarmStartAccess::eq(seed).size(), 1);
    ASSERT_EQ(WarmStartAccess::iq(seed).size(), 1);

    const Vec x0 = hs071_start();

    // ACROSS ALL THREE QP MODES (M6 W5 T8.5 fix round 1). The empty-primal form
    // takes a MODE-SPECIFIC bypass on the way in -- under kIpqp `consume_payload`
    // additionally skips `build_ipqp_staged_seed`, leaving that tier's staged
    // seed empty -- so pinning the seed under kWalk alone left the bypass this
    // task added undefended in two of the three modes.
    for (const hven::QpMode mode : {hven::QpMode::kWalk, hven::QpMode::kSsn, hven::QpMode::kIpqp}) {
        SCOPED_TRACE("qp_mode ordinal " + std::to_string(static_cast<int>(mode)));

        SqpView view(exported.problem);
        SqpSolver driver{quiet_sqp(mode)};
        const SqpResult out = driver.solve(hven::detail::problem_ref(*view.bridge), x0, seed);

        // THE BEHAVIOUR CHANGE (design 2.7 item (5)): before T8.5 an empty
        // `primal_` failed prepare_solve's plausibility gate, the object
        // resolved kCold and the multipliers were DROPPED. It resolves kSeeded
        // now, in every mode.
        EXPECT_EQ(out.status, SolveStatus::kOptimal);
        EXPECT_EQ(out.counters.start_level_used, StartLevel::kSeeded);
        EXPECT_EQ(out.counters.diagnostics.n_seeded, 1);

        // AND THE WHOLE INITIAL POINT IS x0, not merely its objective.
        //
        // The history row carries no `x`, so the point is pinned through
        // everything about the first row that is a function of the PRIMAL
        // point alone, against a genuine COLD solve from the same x0: the
        // objective, the constraint violation measure and the feasibility
        // residual. A seed that started anywhere else would move all three.
        //
        // Bitwise (`same_bits`), not `DOUBLE_EQ`: these are the same
        // arithmetic on the same point, so anything but identical bits is a
        // different point.
        //
        // THE DUAL-DEPENDENT COLUMNS OF THAT ROW ARE DELIBERATELY NOT
        // COMPARED -- `stationarity` and `complementarity` read the
        // multipliers, which is exactly what the seed supplied and what makes
        // this solve different from the cold one.
        SqpView cold_view(exported.problem);
        SqpSolver cold_driver{quiet_sqp(mode)};
        const SqpResult cold = cold_driver.solve(hven::detail::problem_ref(*cold_view.bridge), x0);
        ASSERT_FALSE(out.history.empty());
        ASSERT_FALSE(cold.history.empty());
        EXPECT_TRUE(bits_equal("history[0].f.value()", out.history.front().f.value(),
                               cold.history.front().f.value()));
        EXPECT_TRUE(bits_equal("history[0].feasibility", out.history.front().feasibility_caller,
                               cold.history.front().feasibility_caller));
        EXPECT_TRUE(bits_equal("history[0].sqp->violation_l1",
                               out.history.front().sqp->violation_l1,
                               cold.history.front().sqp->violation_l1));
        // And that objective really is f(x0), stated independently of the cold
        // solve so the three comparisons above cannot agree on a wrong point.
        EXPECT_DOUBLE_EQ(out.history.front().f.value(), view.model->eval_f(x0))
            << "the seed form starts at x0, not at the exporter's point";
        // The cold solve is a real contrast, not a copy: it saw no seed.
        EXPECT_EQ(cold.counters.start_level_used, StartLevel::kCold);
        EXPECT_EQ(cold.counters.diagnostics.n_seeded, 0);
    }
}

TEST(WarmProtocol, MultipliersOnlySeedIgnoresAPolishExtension) {
    const Hs071Export exported;
    // HS071 declares a box on every variable, so the interior-point export
    // really does carry the polish extension -- without which this pin would
    // pass vacuously.
    ASSERT_NE(hven::find_ipm_polish(exported.payload), nullptr);

    WarmStart seed = seed_form(exported.payload);
    WarmStartAccess::extensions(seed) = WarmStartAccess::extensions(exported.payload);
    ASSERT_EQ(WarmStartAccess::extensions(seed).size(), 1u);
    ASSERT_EQ(WarmStartAccess::extensions(seed)[0].tag, std::string(kIpmPolishTag));

    // --- The SQP: the extension is dropped and COUNTED ---
    //
    // Its bound duals and inequality values are stated at the EXPORTER's point,
    // and this solve stands at x0; feeding them to the crossover's activity rule
    // would attribute activity nothing measured here.
    {
        SqpView view(exported.problem);
        SqpSolver driver{quiet_sqp()};
        const SqpResult out =
            driver.solve(hven::detail::problem_ref(*view.bridge), hs071_start(), seed);
        EXPECT_EQ(out.status, SolveStatus::kOptimal);
        EXPECT_EQ(out.counters.start_level_used, StartLevel::kSeeded);
        EXPECT_EQ(out.counters.polish_ignored, 1);
    }

    // NON-VACUITY: the same seed WITHOUT the extension counts zero, so the 1
    // above is about the extension and not about the seed form.
    {
        SqpView view(exported.problem);
        SqpSolver driver{quiet_sqp()};
        const SqpResult out = driver.solve(hven::detail::problem_ref(*view.bridge), hs071_start(),
                                           seed_form(exported.payload));
        EXPECT_EQ(out.counters.polish_ignored, 0);
    }

    // And a FULL payload's extension IS consumed -- the counter marks the drop,
    // not the presence.
    {
        SqpView view(exported.problem);
        SqpSolver driver{quiet_sqp()};
        const SqpResult out =
            driver.solve(hven::detail::problem_ref(*view.bridge), hs071_start(), exported.payload);
        EXPECT_EQ(out.counters.polish_ignored, 0);
    }

    // --- The interior-point engine: the same drop, its own counter ---
    //
    // The seed's multipliers go through the floor/cap install site, and NO `z`
    // is installed: the core's signed bound block does not invert into the
    // (z_lower, z_upper) pair the barrier holds, and the pair that would have
    // travelled in the extension describes the exporter's point.
    {
        const auto ipm_program = hven::detail::make_nlp_program(exported.problem);
        hven::IpmSolver ipm;
        ipm.set_options(quiet_ipm(ipm));
        const hven::IpmResult r =
            ipm.solve(hven::detail::problem_ref(*ipm_program), hs071_start(), seed);
        EXPECT_EQ(r.status, SolveStatus::kOptimal);
        EXPECT_EQ(r.counters.polish_ignored, 1);
        EXPECT_EQ(r.counters.payload_ignored, 0) << "the seed was applied, not ignored";
    }
    {
        const auto ipm_program = hven::detail::make_nlp_program(exported.problem);
        hven::IpmSolver ipm;
        ipm.set_options(quiet_ipm(ipm));
        const hven::IpmResult r =
            ipm.solve(hven::detail::problem_ref(*ipm_program), hs071_start(), exported.payload);
        EXPECT_EQ(r.counters.polish_ignored, 0) << "a full payload's extension IS consumed";
    }
}

TEST(WarmProtocol, EmptyPrimalWithNonEmptyBoundDualsIsRefusedAtHandOver) {
    const Hs071Export exported;

    WarmStart half_empty = exported.payload;
    WarmStartAccess::primal(half_empty).resize(0);
    WarmStartAccess::extensions(half_empty).clear();
    ASSERT_EQ(WarmStartAccess::bound(half_empty).size(), 4);

    // NEITHER FORM. `primal_` and `bound_lmults_` are two readings of ONE space,
    // so they are either both empty (the seed) or one length (a point and its
    // prices); an empty point beside populated bound prices claims prices
    // somewhere the payload does not name. Refused where the caller is still
    // standing, on both engines, before either runs anything.
    {
        SqpView view(exported.problem);
        SqpSolver driver{quiet_sqp()};
        try {
            (void)driver.solve(hven::detail::problem_ref(*view.bridge), hs071_start(), half_empty);
            FAIL() << "an empty primal_ beside populated bound prices must refuse";
        } catch (const std::invalid_argument &error) {
            const std::string message = error.what();
            EXPECT_NE(message.find("primal_"), std::string::npos) << message;
            EXPECT_NE(message.find("bound_lmults_"), std::string::npos) << message;
            EXPECT_NE(message.find("BOTH EMPTY"), std::string::npos) << message;
        }
    }
    {
        const auto ipm_program = hven::detail::make_nlp_program(exported.problem);
        hven::IpmSolver ipm;
        ipm.set_options(quiet_ipm(ipm));
        try {
            (void)ipm.solve(hven::detail::problem_ref(*ipm_program), hs071_start(), half_empty);
            FAIL() << "an empty primal_ beside populated bound prices must refuse";
        } catch (const std::invalid_argument &error) {
            const std::string message = error.what();
            EXPECT_NE(message.find("primal_"), std::string::npos) << message;
            EXPECT_NE(message.find("BOTH EMPTY"), std::string::npos) << message;
        }
    }

    // AND THE REVERSE HALF, for completeness: a point with no prices beside it
    // is refused by the same rule, in the same place.
    WarmStart no_prices = exported.payload;
    WarmStartAccess::bound(no_prices).resize(0);
    WarmStartAccess::extensions(no_prices).clear();
    SqpView view(exported.problem);
    SqpSolver driver{quiet_sqp()};
    EXPECT_THROW(
        (void)driver.solve(hven::detail::problem_ref(*view.bridge), hs071_start(), no_prices),
        std::invalid_argument);
}

// ===========================================================================
// THE NATIVE ROUTE: everything DEGRADES, nothing is refused for identity
// ===========================================================================

TEST(WarmProtocol, NativePatternMismatchStillDegradesToSeeded) {
    const auto problem = std::make_shared<hven_model_tests::Hs071Problem>();
    SqpView view(problem);

    SqpSolver producer{quiet_sqp()};
    const SqpResult first = producer.solve(hven::detail::problem_ref(*view.bridge), hs071_start());
    ASSERT_EQ(first.status, SolveStatus::kOptimal);
    ASSERT_NE(SqpWarmAccess::state(first.sqp_warm_start).structure_hash, 0u)
        << "a native object from a real solve carries a real hash, or this pin measures nothing";

    // A DELIBERATELY WRONG HASH on an otherwise perfect object, against the very
    // problem it came from: the values are usable, the provenance claim is not.
    // The native route has no stamp to refuse against, so the ladder does the
    // work -- kSeeded, never a throw.
    hven::detail::SqpWarmState stale = SqpWarmAccess::state(first.sqp_warm_start);
    stale.structure_hash = 0x1;
    stale.hot.reset();

    SqpSolver consumer{quiet_sqp()};
    SqpResult out;
    ASSERT_NO_THROW(out = consumer.solve(hven::detail::problem_ref(*view.bridge), hs071_start(),
                                         SqpWarmAccess::wrap(stale)));
    EXPECT_EQ(out.status, SolveStatus::kOptimal);
    EXPECT_EQ(out.counters.start_level_used, StartLevel::kSeeded);

    // AND THE MATCHING OBJECT REACHES kWarm, so "kSeeded" above is the
    // degradation and not the ceiling this route always hits.
    hven::detail::SqpWarmState matching = SqpWarmAccess::state(first.sqp_warm_start);
    matching.hot.reset();
    SqpSolver warm_consumer{quiet_sqp()};
    const SqpResult warm = warm_consumer.solve(hven::detail::problem_ref(*view.bridge),
                                               hs071_start(), SqpWarmAccess::wrap(matching));
    EXPECT_EQ(warm.counters.start_level_used, StartLevel::kWarm);
}

TEST(WarmProtocol, NativeNonFiniteResolvesCold) {
    const auto problem = std::make_shared<hven_model_tests::Hs071Problem>();
    SqpView view(problem);

    SqpSolver producer{quiet_sqp()};
    const SqpResult first = producer.solve(hven::detail::problem_ref(*view.bridge), hs071_start());
    ASSERT_EQ(first.status, SolveStatus::kOptimal);

    hven::detail::SqpWarmState poisoned = SqpWarmAccess::state(first.sqp_warm_start);
    poisoned.hot.reset();
    poisoned.x(0) = std::numeric_limits<double>::quiet_NaN();

    // NOT A THROW. The native route's contract is that a defect resolves kCold,
    // and it does so with the hash still MATCHING -- which is what makes the
    // finiteness gate, and not the pattern gate, the thing being read.
    SqpSolver consumer{quiet_sqp()};
    SqpResult out;
    ASSERT_NO_THROW(out = consumer.solve(hven::detail::problem_ref(*view.bridge), hs071_start(),
                                         SqpWarmAccess::wrap(poisoned)));
    EXPECT_EQ(out.status, SolveStatus::kOptimal);
    EXPECT_EQ(out.counters.start_level_used, StartLevel::kCold);
    EXPECT_EQ(out.counters.diagnostics.n_seeded, 0);
}

// THE VALUE-DEFECT RUNG, straddling the band. Inside it the price is a rounding
// artefact and is clamped and counted; outside it the object is malformed and
// the whole ingest is unwound to a genuine cold solve. Neither is a refusal.
TEST(WarmProtocol, SeededClampBandStillDegradesNotRefuses) {
    const auto problem = std::make_shared<hven_model_tests::Hs071Problem>();
    SqpView view(problem);

    SqpSolver producer{quiet_sqp()};
    const SqpResult first = producer.solve(hven::detail::problem_ref(*view.bridge), hs071_start());
    ASSERT_EQ(first.status, SolveStatus::kOptimal);
    ASSERT_GT(SqpWarmAccess::state(first.sqp_warm_start).lambda_i.size(), 0);

    const auto run_with_price = [&](double price) {
        hven::detail::SqpWarmState w = SqpWarmAccess::state(first.sqp_warm_start);
        w.hot.reset();
        // Hash 0: the seeded ladder is where the clamp lives, so the object has
        // to resolve kSeeded before the band can be read at all.
        w.structure_hash = 0;
        w.lambda_i(0) = price;
        SqpSolver driver{quiet_sqp()};
        return driver.solve(hven::detail::problem_ref(*view.bridge), hs071_start(),
                            SqpWarmAccess::wrap(w));
    };

    // JUST OUTSIDE the band: degraded to cold, and the clamp counter reads 0 --
    // the degradation unwinds the ingest completely, counters included.
    const SqpResult outside = run_with_price(-2.0 * hven::kSeededDualClampTol);
    EXPECT_EQ(outside.status, SolveStatus::kOptimal);
    EXPECT_EQ(outside.counters.start_level_used, StartLevel::kCold);
    EXPECT_EQ(outside.counters.diagnostics.seeded_clamped, 0);

    // JUST INSIDE: clamped to zero, counted, and the object stays kSeeded.
    const SqpResult inside = run_with_price(-0.5 * hven::kSeededDualClampTol);
    EXPECT_EQ(inside.status, SolveStatus::kOptimal);
    EXPECT_EQ(inside.counters.start_level_used, StartLevel::kSeeded);
    EXPECT_EQ(inside.counters.diagnostics.seeded_clamped, 1);
}

// ===========================================================================
// THE CEILING: common.start_level on the interior-point payload route
// ===========================================================================

// kCold IGNORES THE PAYLOAD AND COUNTS IT. The call is then the solve it would
// have been with no payload at all -- asserted here as bitwise equality of every
// reported number against a genuine no-payload solve, with `payload_ignored` as
// the ONE declared difference between the two results.
//
// The lengths and the stamp are still checked at this rung: a ceiling says what
// of a payload to APPLY, never that a payload describing a different problem is
// acceptable. That half is the second block below.
TEST(WarmProtocol, ColdCeilingIgnoresAndCountsThePayload) {
    const Hs071Export exported;

    const auto solve_at = [&](StartLevel ceiling, const WarmStart *payload) {
        const auto ipm_program = hven::detail::make_nlp_program(exported.problem);
        hven::IpmSolver ipm;
        hven::IpmOptions o = quiet_ipm(ipm);
        o.common.start_level = ceiling;
        ipm.set_options(std::move(o));
        return payload != nullptr
                   ? ipm.solve(hven::detail::problem_ref(*ipm_program), hs071_start(), *payload)
                   : ipm.solve(hven::detail::problem_ref(*ipm_program), hs071_start());
    };

    const hven::IpmResult no_payload = solve_at(StartLevel::kCold, nullptr);
    const hven::IpmResult ignored = solve_at(StartLevel::kCold, &exported.payload);

    ASSERT_EQ(no_payload.status, SolveStatus::kOptimal);
    ASSERT_EQ(ignored.status, SolveStatus::kOptimal);

    // THE COUNT, which is the whole point of not ignoring it silently.
    EXPECT_EQ(ignored.counters.payload_ignored, 1);
    EXPECT_EQ(no_payload.counters.payload_ignored, 0);
    // Nothing applied, so the level is kCold on both (M8 AP-5 G7).
    EXPECT_EQ(ignored.counters.start_level_used, StartLevel::kCold);
    EXPECT_EQ(no_payload.counters.start_level_used, StartLevel::kCold);
    // Not `polish_ignored`: nothing of the payload was READ at this rung, and
    // payload_ignored is this call's answer.
    EXPECT_EQ(ignored.counters.polish_ignored, 0);

    // AND THE SOLVE IS THE SAME SOLVE, bit for bit in every reported number.
    // The enumerated list, and the three groups it excludes, are at
    // expect_same_reported_numbers above; `payload_ignored` -- asserted just
    // above as 1 against 0 -- is the ONE declared difference between the two
    // results, and is the only counter the helper leaves out.
    expect_same_reported_numbers(ignored, no_payload, "kCold ceiling vs no payload at all");

    // IDENTITY IS STILL CHECKED AT THIS RUNG. A foreign payload under a kCold
    // ceiling is refused, not quietly discarded.
    const auto three = std::make_shared<ThreeVarProblem>();
    const auto other_program = hven::detail::make_nlp_program(three);
    hven::IpmSolver other;
    hven::IpmOptions o = quiet_ipm(other);
    o.common.start_level = StartLevel::kCold;
    other.set_options(std::move(o));
    EXPECT_THROW((void)other.solve(hven::detail::problem_ref(*other_program), Vec::Zero(3),
                                   exported.payload),
                 std::invalid_argument);
}

// THE SQP ENGINE COUNTS AN IGNORED WARM START TOO (M8 AP-5 G7, R7): a non-empty
// payload or native object under a kCold ceiling reads payload_ignored 1, and a
// ceiling that admits it reads 0, as on the interior-point engine.
TEST(WarmProtocol, SqpColdCeilingCountsTheIgnoredWarmStart) {
    const Hs071Export exported;
    const Vec x0 = hs071_start();
    const auto solve_payload = [&](StartLevel ceiling, const WarmStart &warm) {
        SqpView view(exported.problem);
        SqpOptions o = quiet_sqp();
        o.common.start_level = ceiling;
        SqpSolver driver{o};
        return driver.solve(hven::detail::problem_ref(*view.bridge), x0, warm);
    };
    const SqpResult ignored = solve_payload(StartLevel::kCold, exported.payload);
    EXPECT_EQ(ignored.status, SolveStatus::kOptimal);
    EXPECT_EQ(ignored.counters.payload_ignored, 1);
    EXPECT_EQ(ignored.counters.start_level_used, StartLevel::kCold);
    const SqpResult taken = solve_payload(StartLevel::kWarm, exported.payload);
    EXPECT_EQ(taken.counters.payload_ignored, 0);
    EXPECT_NE(taken.counters.start_level_used, StartLevel::kCold);
    const SqpResult none = solve_payload(StartLevel::kCold, WarmStart{});
    EXPECT_EQ(none.counters.payload_ignored, 0) << "an empty warm start is no payload";

    // The native route, from a converged SQP solve's own export.
    SqpView view(exported.problem);
    SqpSolver producer{quiet_sqp()};
    const SqpResult produced = producer.solve(hven::detail::problem_ref(*view.bridge), x0);
    ASSERT_EQ(produced.status, SolveStatus::kOptimal);
    for (const StartLevel ceiling : {StartLevel::kCold, StartLevel::kWarm}) {
        SqpOptions o = quiet_sqp();
        o.common.start_level = ceiling;
        SqpSolver driver{o};
        const SqpResult r =
            driver.solve(hven::detail::problem_ref(*view.bridge), x0, produced.sqp_warm_start);
        EXPECT_EQ(r.counters.payload_ignored, ceiling == StartLevel::kCold ? 1 : 0)
            << "ceiling ordinal " << static_cast<int>(ceiling);
    }
}

// THE STAMP CHECK AT A kCold CEILING, PINNED ON ITS OWN (M6 W5 T8.5 fix1).
//
// The foreign-payload half of the pin above hands HS071's payload to a
// three-variable problem, so it is refused for its BLOCK LENGTHS -- the check
// that runs first -- and the STAMP check never has to fire for that test to
// pass. This one hands the payload back to the problem it came from with every
// block at exactly the right width and ONE BIT of the declaration stamp
// flipped, so the length check passes and the only thing left to refuse it is
// the stamp.
//
// At a kCold ceiling, deliberately: a ceiling of kCold is the rung at which
// nothing of the payload is applied, and it is precisely there that "we were
// going to ignore it anyway" would be the tempting shortcut. Identity is not a
// warm-start decision.
TEST(WarmProtocol, ColdCeilingStillRefusesAWrongStampAtTheRightDimensions) {
    const Hs071Export exported;

    WarmStart wrong_stamp = exported.payload;
    // Every block is the exporter's own, so nothing is mis-sized.
    ASSERT_EQ(WarmStartAccess::primal(wrong_stamp).size(),
              WarmStartAccess::primal(exported.payload).size());
    ASSERT_EQ(WarmStartAccess::eq(wrong_stamp).size(),
              WarmStartAccess::eq(exported.payload).size());
    ASSERT_EQ(WarmStartAccess::iq(wrong_stamp).size(),
              WarmStartAccess::iq(exported.payload).size());
    ASSERT_EQ(WarmStartAccess::bound(wrong_stamp).size(),
              WarmStartAccess::bound(exported.payload).size());
    // ONE BIT of the bound conjunct, so the key is a different key and nothing
    // else about the value moved.
    WarmStartAccess::key(wrong_stamp).bound_digest ^= 1u;
    ASSERT_FALSE(WarmStartAccess::key(wrong_stamp) == WarmStartAccess::key(exported.payload));

    for (const StartLevel ceiling :
         {StartLevel::kCold, StartLevel::kSeeded, StartLevel::kWarm, StartLevel::kHot}) {
        const auto ipm_program = hven::detail::make_nlp_program(exported.problem);
        hven::IpmSolver ipm;
        hven::IpmOptions o = quiet_ipm(ipm);
        o.common.start_level = ceiling;
        ipm.set_options(std::move(o));
        EXPECT_THROW(
            (void)ipm.solve(hven::detail::problem_ref(*ipm_program), hs071_start(), wrong_stamp),
            std::invalid_argument)
            << "ceiling ordinal " << static_cast<int>(ceiling);
    }

    // And the SAME payload with its stamp untouched is accepted, so the throws
    // above are about the stamp and not about anything else this test built.
    {
        const auto ipm_program = hven::detail::make_nlp_program(exported.problem);
        hven::IpmSolver ipm;
        hven::IpmOptions o = quiet_ipm(ipm);
        o.common.start_level = StartLevel::kCold;
        ipm.set_options(std::move(o));
        const hven::IpmResult ok =
            ipm.solve(hven::detail::problem_ref(*ipm_program), hs071_start(), exported.payload);
        EXPECT_EQ(ok.status, SolveStatus::kOptimal);
        EXPECT_EQ(ok.counters.payload_ignored, 1);
    }
}

// The rungs ABOVE kCold, which the pin above needs as its contrast: at kSeeded
// only the multipliers are applied and the polish is dropped and counted; at
// kWarm the whole payload applies; kHot is documented as identical to kWarm,
// this engine having no hot handle to adopt.
TEST(WarmProtocol, TheIpmCeilingHasFourRungs) {
    const Hs071Export exported;
    ASSERT_NE(hven::find_ipm_polish(exported.payload), nullptr);

    const auto solve_at = [&](StartLevel ceiling) {
        const auto ipm_program = hven::detail::make_nlp_program(exported.problem);
        hven::IpmSolver ipm;
        hven::IpmOptions o = quiet_ipm(ipm);
        o.common.start_level = ceiling;
        ipm.set_options(std::move(o));
        return ipm.solve(hven::detail::problem_ref(*ipm_program), hs071_start(), exported.payload);
    };

    const hven::IpmResult seeded = solve_at(StartLevel::kSeeded);
    EXPECT_EQ(seeded.status, SolveStatus::kOptimal);
    EXPECT_EQ(seeded.counters.payload_ignored, 0);
    EXPECT_EQ(seeded.counters.polish_ignored, 1)
        << "at kSeeded the point and the polish are dropped";
    EXPECT_EQ(seeded.counters.start_level_used, StartLevel::kSeeded) << "the multipliers applied";

    const hven::IpmResult warm = solve_at(StartLevel::kWarm);
    EXPECT_EQ(warm.status, SolveStatus::kOptimal);
    EXPECT_EQ(warm.counters.payload_ignored, 0);
    EXPECT_EQ(warm.counters.polish_ignored, 0) << "at kWarm the whole payload applies";
    EXPECT_EQ(warm.counters.start_level_used, StartLevel::kWarm);

    const hven::IpmResult hot = solve_at(StartLevel::kHot);
    EXPECT_EQ(hot.status, SolveStatus::kOptimal);
    EXPECT_EQ(hot.counters.payload_ignored, 0);
    EXPECT_EQ(hot.counters.polish_ignored, 0);
    EXPECT_EQ(hot.counters.start_level_used, StartLevel::kWarm) << "no hot handle to adopt";

    // kHot IS kWarm on this engine, asserted rather than merely documented:
    // there is no hot handle to adopt, so the two rungs must agree in every
    // reported number -- bitwise, over the same enumerated list the cold pin
    // uses. Here there is NO declared difference at all: `payload_ignored` and
    // `polish_ignored` both read 0 at both rungs, asserted above.
    expect_same_reported_numbers(hot, warm, "kHot ceiling vs kWarm ceiling");

    // AND THE WHOLE PAYLOAD IS WORTH SOMETHING: kWarm restarts the converged
    // point, so it cannot take more iterations than the rung that throws the
    // point away.
    EXPECT_LE(warm.iterations, seeded.iterations);
}

// ===========================================================================
// ONE NUMBER, THREE CONSUMERS: the trace, the result and the ledger
// ===========================================================================

// THE DEFECT THIS PINS (M6 W5 T8.5 fix round 1, astra I3).
//
// `polish_ignored` is produced by `consume_payload`, which runs one frame ABOVE
// `solve_impl`. It reached the returned result through `record_solve` -- which
// runs one frame above `solve_impl` too -- while the `sqp.solve.end` trace event
// is emitted INSIDE `solve_impl` and carries the whole counters object by
// reference. So on exactly the solves the counter exists for, a multipliers-only
// payload carrying a polish extension, the JSON line said `"polish_ignored":0`
// and the returned result and the ledger record both said 1.
//
// The serializer's own goldens could not catch it: they hand a hand-built
// counters value straight to the sink, so they pin the SERIALIZATION and never
// see which value the driver put in. This is a REAL SOLVE with a REAL PAYLOAD,
// with all three consumers attached at once, and it reads the JSON text rather
// than the event struct -- what a consumer sees is a line of a file.
TEST(WarmProtocol, ThePolishIgnoredCountAgreesAcrossTraceResultAndLedger) {
    const Hs071Export exported;
    WarmStart seed = seed_form(exported.payload);
    WarmStartAccess::extensions(seed) = WarmStartAccess::extensions(exported.payload);
    ASSERT_NE(hven::find_ipm_polish(seed), nullptr)
        << "without the extension there is nothing to ignore and the pin is vacuous";

    SqpView view(exported.problem);
    SqpSolver driver{quiet_sqp()};

    std::ostringstream stream;
    hven::JsonLinesTraceSink sink{stream};
    driver.attach_trace(&sink);

    hven::Ledger ledger;
    driver.attach_ledger(&ledger, "polish");

    const SqpResult out =
        driver.solve(hven::detail::problem_ref(*view.bridge), hs071_start(), seed);
    ASSERT_EQ(out.status, SolveStatus::kOptimal);
    EXPECT_FALSE(sink.failed());

    // (1) THE RESULT.
    EXPECT_EQ(out.counters.polish_ignored, 1);

    // (2) THE LEDGER RECORD.
    ASSERT_EQ(ledger.sqp_records().size(), 1u);
    EXPECT_EQ(ledger.sqp_records().front().counters.polish_ignored, 1);

    // (3) THE TRACE LINE'S JSON, read as text.
    const std::string text = stream.str();
    std::string solve_end;
    {
        std::istringstream lines(text);
        std::string line;
        while (std::getline(lines, line)) {
            if (line.find("\"solve.end\"") != std::string::npos) {
                ASSERT_TRUE(solve_end.empty()) << "one top-level solve, one sqp.solve.end line";
                solve_end = line;
            }
        }
    }
    ASSERT_FALSE(solve_end.empty()) << "no sqp.solve.end line in:\n" << text;
    EXPECT_NE(solve_end.find("\"polish_ignored\":1"), std::string::npos)
        << "the trace must carry the SAME 1 the result and the ledger carry:\n"
        << solve_end;
    EXPECT_EQ(solve_end.find("\"polish_ignored\":0"), std::string::npos) << solve_end;

    // NON-VACUITY, both directions: the same solve WITHOUT the extension writes
    // 0 in all three places, so the 1s above are about the dropped extension.
    {
        SqpView plain_view(exported.problem);
        SqpSolver plain{quiet_sqp()};
        std::ostringstream plain_stream;
        hven::JsonLinesTraceSink plain_sink{plain_stream};
        plain.attach_trace(&plain_sink);
        hven::Ledger plain_ledger;
        plain.attach_ledger(&plain_ledger, "plain");

        const SqpResult plain_out = plain.solve(hven::detail::problem_ref(*plain_view.bridge),
                                                hs071_start(), seed_form(exported.payload));
        EXPECT_EQ(plain_out.counters.polish_ignored, 0);
        ASSERT_EQ(plain_ledger.sqp_records().size(), 1u);
        EXPECT_EQ(plain_ledger.sqp_records().front().counters.polish_ignored, 0);
        EXPECT_NE(plain_stream.str().find("\"polish_ignored\":0"), std::string::npos);
        EXPECT_EQ(plain_stream.str().find("\"polish_ignored\":1"), std::string::npos);
    }
}

// ===========================================================================
// THE SOLVE FAMILY KEEPS ALL FOUR OF ITS SPELLINGS
// ===========================================================================

// T8.5 gave the retired wrapper's `run_nlp_solver` a third argument -- the
// optional multipliers-only seed -- with no default and no compatibility
// overload, so every existing two-argument caller stopped compiling; the fix
// round restored the two-argument entry and pinned it (astra I2). M6 W5 T8.9
// retires the wrapper, and the property moves to its named replacement: the
// engine's own solve family, whose TWO overloads carry FOUR spellings --
//
//     solve(program, x0)                        the cold one, budget defaulted
//     solve(program, x0, budget)                the SAME overload, budget given
//     solve(program, x0, payload)               the PAYLOAD one, budget defaulted
//     solve(program, x0, payload, budget)       the PAYLOAD one, budget given
//
// -- and the old two-argument caller is the first of them.
//
// M6 W5 T8.9 FIX ROUND 1 (astra I1). The first version of this test compared
// `solve(program, x0)` against `solve(program, x0, SolveBudget{})` and called
// that the payload pin. It is not: BOTH of those spellings resolve to the COLD
// overload, the second merely supplying its default argument, so the payload
// overload -- the half of the family that actually replaced the wrapper's seed
// argument -- was never called at all. The comparison is kept below, correctly
// labelled as what it is (a pin on the cold overload's default argument), and
// the PAYLOAD overload is now exercised at BOTH of ITS arities, under the
// documented rungs of the ladder at the bottom of this file, with
// `payload_ignored` / `polish_ignored` asserted per rung.
//
// THE PIN IS THE CALL ITSELF: all four spellings must COMPILE, each pair must
// run the same solve, and the payload pair must be shown to have gone somewhere
// the cold pair cannot -- `polish_ignored == 1` is a number no cold call can
// report, because a cold call has no payload whose extension it could drop.
TEST(WarmProtocol, TheSolveFamilyKeepsItsSeedlessAndItsPayloadEntries) {
    const Hs071Export exported;
    const auto &problem = exported.problem;

    // --- (1) THE SEEDLESS CALL. If this file compiles, the entry exists. ---
    const auto program = hven::detail::make_nlp_program(problem);
    hven::IpmSolver ipm;
    ipm.set_options(quiet_ipm(ipm));
    const hven::IpmResult out = ipm.solve(hven::detail::problem_ref(*program), hs071_start());

    EXPECT_EQ(out.status, SolveStatus::kOptimal);
    EXPECT_EQ(out.x.size(), 4);
    EXPECT_EQ(hven::detail::engine_rows(out).lambda_e.size(), 1);
    EXPECT_EQ(hven::detail::engine_rows(out).lambda_i.size(), 1);
    EXPECT_NEAR(out.f, 17.0140173, 1e-5);
    // It is the COLD solve: no payload was handed over, so neither counter moved.
    EXPECT_EQ(out.counters.payload_ignored, 0);
    EXPECT_EQ(out.counters.polish_ignored, 0);

    // --- (2) THE COLD OVERLOAD'S OWN DEFAULT ARGUMENT ---
    //
    // `solve(program, x0, SolveBudget{})` is THE SAME OVERLOAD as (1) with its
    // default supplied explicitly, and this comparison pins exactly that and
    // nothing more: supplying the default changes no number. It is NOT evidence
    // about the payload overload; (3) and (4) below are.
    const auto other_program = hven::detail::make_nlp_program(problem);
    hven::IpmSolver other;
    other.set_options(quiet_ipm(other));
    const hven::IpmResult explicit_default = other.solve(hven::detail::problem_ref(*other_program),
                                                         hs071_start(), {}, hven::SolveBudget{});
    EXPECT_EQ(explicit_default.status, out.status);
    expect_same_reported_numbers(explicit_default, out,
                                 "solve(program, x0) vs solve(program, x0, SolveBudget{})");

    // A tiny helper so each arm below is one line and the two arities of the
    // payload overload differ ONLY in whether the budget is spelled.
    const auto solve_with_payload = [&](const WarmStart &w, bool spell_the_budget) {
        const auto p = hven::detail::make_nlp_program(problem);
        hven::IpmSolver s;
        s.set_options(quiet_ipm(s));
        return spell_the_budget
                   ? s.solve(hven::detail::problem_ref(*p), hs071_start(), w, hven::SolveBudget{})
                   : s.solve(hven::detail::problem_ref(*p), hs071_start(), w);
    };

    // --- (3) THE PAYLOAD OVERLOAD ON THE MULTIPLIERS-ONLY SEED ---
    //
    // This is the wrapper's retired `run_nlp_solver(mode, x0, seed)`, spelled on
    // the engine. The seed carries the exporter's polish extension, so the rung
    // is not vacuous: at this file's default ceiling (`IpmOptions` ships
    // `start_level = kWarm`) a seed's MULTIPLIERS are applied -- `payload_ignored
    // == 0` -- while its extension states bound duals at a point this call is
    // not standing on, so it is IGNORED AND COUNTED: `polish_ignored == 1`.
    //
    // That 1 is the discriminator. No spelling of the COLD overload can produce
    // it, so this arm provably reached the payload overload.
    ASSERT_NE(hven::find_ipm_polish(exported.payload), nullptr)
        << "the export must carry the extension, or the polish_ignored pin is vacuous";
    WarmStart seed = seed_form(exported.payload);
    WarmStartAccess::extensions(seed) = WarmStartAccess::extensions(exported.payload);
    ASSERT_EQ(WarmStartAccess::primal(seed).size(), 0);
    ASSERT_EQ(WarmStartAccess::extensions(seed).size(), 1u);

    const hven::IpmResult seeded_default_budget = solve_with_payload(seed, false);
    const hven::IpmResult seeded_spelled_budget = solve_with_payload(seed, true);

    EXPECT_EQ(seeded_default_budget.status, SolveStatus::kOptimal);
    EXPECT_EQ(seeded_default_budget.counters.payload_ignored, 0)
        << "the seed was applied, not ignored";
    EXPECT_EQ(seeded_default_budget.counters.polish_ignored, 1)
        << "a seed's polish extension is dropped and counted";
    expect_same_reported_numbers(seeded_spelled_budget, seeded_default_budget,
                                 "solve(program, x0, seed) vs solve(program, x0, seed, "
                                 "SolveBudget{})");
    EXPECT_EQ(seeded_spelled_budget.counters.payload_ignored,
              seeded_default_budget.counters.payload_ignored);
    EXPECT_EQ(seeded_spelled_budget.counters.polish_ignored,
              seeded_default_budget.counters.polish_ignored);

    // --- (4) THE PAYLOAD OVERLOAD ON A WHOLE PAYLOAD, the kWarm rung ---
    //
    // The whole payload applies at this ceiling: the point, the multipliers and
    // the extension. Nothing is dropped, so BOTH counters read 0 -- which is why
    // (3) and not this arm carries the discriminating 1.
    const hven::IpmResult warm_default_budget = solve_with_payload(exported.payload, false);
    const hven::IpmResult warm_spelled_budget = solve_with_payload(exported.payload, true);

    EXPECT_EQ(warm_default_budget.status, SolveStatus::kOptimal);
    EXPECT_EQ(warm_default_budget.counters.payload_ignored, 0);
    EXPECT_EQ(warm_default_budget.counters.polish_ignored, 0)
        << "a full payload's extension IS consumed";
    expect_same_reported_numbers(warm_spelled_budget, warm_default_budget,
                                 "solve(program, x0, payload) vs solve(program, x0, payload, "
                                 "SolveBudget{})");

    // --- (5) AND THE PAYLOAD ARMS AGAINST THE TWO-ARGUMENT FORM'S OUTCOME ---
    //
    // The same problem and the same optimum, reached from a different start:
    // status and objective agree with (1), and neither payload arm is the cold
    // solve -- (3) reports a counter (1) cannot, and (4), standing on the
    // exporter's converged point, needs NO MORE iterations than the cold solve
    // from x0. The bound is one-sided on purpose: it is a statement about a warm
    // start not being worse, not a pinned iteration count.
    EXPECT_EQ(seeded_default_budget.status, out.status);
    EXPECT_EQ(warm_default_budget.status, out.status);
    EXPECT_NEAR(seeded_default_budget.f, out.f, 1e-5);
    EXPECT_NEAR(warm_default_budget.f, out.f, 1e-5);
    EXPECT_LE(warm_default_budget.iterations, out.iterations)
        << "the whole payload starts at the exporter's converged point";
}

// ===========================================================================
// THE ROUND TRIP: interior-point -> SQP -> interior-point, through arguments
// ===========================================================================

TEST(WarmProtocol, RoundTripIpmToSqpToIpmStillWorks) {
    const Hs071Export exported;

    // --- IPM -> SQP, the crossover the bench's leg (d) runs ---
    SqpView view(exported.problem);
    SqpSolver sqp{quiet_sqp()};
    const SqpResult crossed =
        sqp.solve(hven::detail::problem_ref(*view.bridge), hs071_start(), exported.payload);
    EXPECT_EQ(crossed.status, SolveStatus::kOptimal);
    // kSeeded, and it cannot be more: a payload carries structure hash 0 by
    // construction, which is the ladder's own ceiling for this route.
    EXPECT_EQ(crossed.counters.start_level_used, StartLevel::kSeeded);

    // --- SQP -> IPM, back the other way through the same currency ---
    const WarmStart back = crossed.warm_start;
    ASSERT_TRUE(!back.empty());
    EXPECT_TRUE(WarmStartAccess::key(back) == declaration_key(view.bridge->declaration()))
        << "one declared problem keys the same on both engines";
    // The SQP produces no extensions, so this is the core-only shape.
    EXPECT_TRUE(WarmStartAccess::extensions(back).empty());

    const auto ipm_program = hven::detail::make_nlp_program(exported.problem);
    hven::IpmSolver ipm;
    ipm.set_options(quiet_ipm(ipm));
    const hven::IpmResult returned =
        ipm.solve(hven::detail::problem_ref(*ipm_program), hs071_start(), back);
    EXPECT_EQ(returned.status, SolveStatus::kOptimal);
    EXPECT_EQ(returned.counters.payload_ignored, 0);
    // No extension came back, so there was none to drop.
    EXPECT_EQ(returned.counters.polish_ignored, 0);

    // And the chain really did go somewhere: all three legs agree on the
    // objective, to the loosest of the tolerances involved.
    EXPECT_NEAR(returned.f, 17.0140173, 1e-5);
    EXPECT_NEAR(crossed.f, 17.0140173, 1e-5);
}
