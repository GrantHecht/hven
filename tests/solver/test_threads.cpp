// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// `common.threads` REACHES EVERY SQP FACTOR
// PATH, AND EVERY BACKEND CALL RESTORES THE CALLER'S SETTING (M6 W5 T8.8).
//
// `CommonOptions::threads` is shared surface, so it is pinned here rather than
// in either engine's suite. Its SQP default is 0 -- "leave the backend's own
// default alone" -- which is why the U0 replay at 0 is an identity BY
// CONSTRUCTION rather than a measurement: no thread scope is engaged anywhere,
// and the process-wide MKL_NUM_THREADS pin stays the reproducibility mechanism.
//
// WHAT A BOUNDARY CAN READ, AND WHAT IT CANNOT.
//
//   READ HERE, AT THE DRIVER, AFTER A SOLVE. The driver's own K0 factor,
//   through the hot handle a walk solve emits; and the two LAZY tiers' live
//   factors, through `detail::SqpSolverAccess::ssn_tier_threads()` /
//   `ipqp_tier_threads()` (added by M6 W5 T8.8 fix1 for exactly this,
//   astra I2 (a)). Those two read the engine THIS DRIVER built at first use, so
//   deleting either driver-to-tier hand-off -- the `opts_.common.threads`
//   argument at `SqpSolver::ssn_engine()` / `ipqp_engine()` -- fails the pins
//   below rather than passing them. And MKL's thread-local state before and
//   after a whole solve.
//
//   READ HERE, AT THE ENGINES, AS CONSTRUCTION PLUMBING. `QpEngine::
//   num_threads()` (the LIVE K0 factor, not the carried int),
//   `SsnEngine::num_threads()` and `IpqpEngine::num_threads()` on engines this
//   file builds directly. Those reads prove the parameter reaches the factor;
//   they say nothing about the driver, which is why the driver-level reads
//   above exist beside them (the lane's M4).
//
//   NOT READ HERE. The walk's per-solve, EQP-refine and verdict-refine
//   TEMPORARIES. They are constructed and destroyed inside one call, and a
//   callback running during the solve sees the CALLER's count because the
//   scope is per BACKEND CALL and is undone before any callback fires. They
//   are covered by CONSTRUCTION RULE instead: `detail::KktFactor`'s
//   constructor is the single point every walk/SSN-tier factor is built
//   through (pinned in tests/kkt/test_kkt_factor.cpp), and no library site
//   default-constructs one. An `HVEN_TESTING` construction observer in
//   `walk_engine.cpp` is REGISTERED for W6 if they are ever to be OBSERVED.
//   Where a counter exists, this file asserts that the temporary's PATH RAN as
//   a premise rather than hoping it did.
//
//   NOT READ ANYWHERE, AND COVERED BY INSPECTION INSTEAD. The restoration
//   sub-driver's own engines: the sub-driver is a local, constructed inside
//   `SqpSolver::solve` from a private tag, and nothing about it escapes -- no
//   accessor, no ledger field and no callback carries its factors' counts out.
//   What covers the COUNT it runs at is the construction argument, read in the
//   source: `SqpOptions ropts = opts_` copies `common` whole and the seven
//   overrides that follow name no `common` field, so the sub-driver's engines
//   are built through the same hand-offs the pins above observe on the parent.
//   What is PINNED end to end is that a solve which RAN a restoration phase
//   (asserted on `counters.restoration_iters`) leaves the caller's
//   thread-local override exactly as it found it -- which covers every backend
//   call that phase made, at every tier, without claiming to read its factors.
//   The registered W6 construction observer is what would OBSERVE them.
//
// ACCELERATE IS UNOBSERVED. `SymmetricFactor::set_threads` on Accelerate
// STORES the count and applies it to nothing, so the accessor pins below hold
// there and the MKL state pins do not compile there. The SQP deliberately does
// NOT mirror the interior-point solver's driver-level
// `accelerate_set_num_threads()`, which is a process-wide call that is never
// restored -- see CommonOptions::threads. The Apple application is REGISTERED
// with the Mac increment. No Apple value is estimated here.
//
// TWO PINS THAT LIVE ELSEWHERE AND ARE CITED, NOT REWRITTEN:
//   * a changed thread count refuses a hot handle --
//     tests/warmstart/test_warm_start.cpp, `SqpWarmState.AChangedThreadCountRefusesAHotHandle`
//     (the options fingerprint folds `threads`; T8.3 built it, T8.8 gives the
//     number teeth). Adoption also takes the SESSION's live count
//     (SymmetricFactor::adopt), so an adopted handle at a matching fingerprint
//     carries the right count by construction.
//   * a negative `common.threads` is refused on the SqpOptions value itself --
//     tests/solver/test_options.cpp's
//     `Options.SqpValidateRefusesTheCommonFieldsAndWhatItAlwaysRefused`, which
//     calls `validate()` directly. That the DRIVER's construction path refuses
//     it the same way, and with the same message, is this file's own
//     `Threads.ANegativeThreadCountIsRefusedByTheDriverConstructor` (M6 W5
//     T8.8 fix1): at T8.8 as first written the engine was built first and the
//     factor's own validator threw instead.

#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include <Eigen/Core>
#include <Eigen/SparseCore>
#include <gtest/gtest.h>

// MKL's own thread state is the only way to check that a call-scoped count was
// undone. Guarded rather than gated in CMake so the backend-neutral half of
// this file (the accessors, the plumbing, the 0-vs-1 neutrality) still runs on
// Apple, where the MKL half has no meaning and no substitute.
#ifndef HVEN_USE_ACCELERATE_LAPACK
#include <mkl_service.h>
#endif

#include <hven/detail/kkt/kkt_factor.h>
#include <hven/detail/model/nlp_model.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/qp/ipqp/ipqp_engine.h>
#include <hven/detail/qp/ssn/ssn_engine.h>
#include <hven/detail/qp/walk/walk_engine.h>
#include <hven/detail/solver/result_access.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/detail/warmstart/sqp_warm_access.h>
#include <hven/qp/qp_types.h>
#include <hven/sqp/sqp_solver_types.h>

#include "model/support/hs_problems.h"
#include "qp/support/witness_view.h"
#include "solver/support/iteration_record_eq.h"
#include "support/mkl_threading.h"

namespace {
using hven::detail::SqpWarmAccess;
} // namespace

namespace {

using hven::BoundState;
using hven::Index;
using hven::IpqpCounters;
using hven::IterationRecord;
using hven::QpMode;
using hven::QpOptions;
using hven::QpStatus;
using hven::SolveStatus;
using hven::SpMatRM;
using hven::SqpCounters;
using hven::SqpOptions;
using hven::SqpResult;
using hven::SqpSolver;
using hven::SsnCounters;
using hven::StartLevel;
using hven::Vec;
using hven::detail::IpqpEngine;
using hven::detail::NlpModel;
using hven::detail::QpEngine;
using hven::detail::QpProblem;
using hven::detail::QpSolution;
using hven::detail::QpSolveOverrides;
using hven::detail::SsnEngine;
using hven::test::WitnessView;

constexpr double kInfBound = std::numeric_limits<double>::infinity();

// The count this file asks for wherever it asks for a non-default one. TWO,
// not one: `MKL_NUM_THREADS=1` is the suite's environment pin, so a count of 1
// would be indistinguishable from the ambient setting at the MKL boundary.
constexpr int kAskedFor = 2;

// The caller's own thread-local override, distinct from both 0 and kAskedFor,
// so "restored" cannot be confused with "reset to the global default" -- the
// distinction MklThreadScope exists to keep (see thread_scope.h / the scope's
// own doc comment) and the one a restore-to-zero implementation would fail.
constexpr int kCallerOverride = 3;

// ---------------------------------------------------------------------------
// MKL thread-state helpers, no-ops on Accelerate.
// ---------------------------------------------------------------------------

// Sets a caller-side thread-local override and returns what was in force
// before it. On Accelerate: returns 0 and sets nothing (UNOBSERVED).
int set_caller_local(int n) {
#ifndef HVEN_USE_ACCELERATE_LAPACK
    return mkl_set_num_threads_local(n);
#else
    (void)n;
    return 0;
#endif
}

// Reads the thread-local override in force WITHOUT changing it. Zero on
// Accelerate.
int caller_local_in_force() {
#ifndef HVEN_USE_ACCELERATE_LAPACK
    // The setter returns the override it replaced, so setting the value back
    // immediately both reads it and leaves the thread where it was.
    const int in_force = mkl_set_num_threads_local(0);
    mkl_set_num_threads_local(in_force);
    return in_force;
#else
    return 0;
#endif
}

int max_threads_now() {
#ifndef HVEN_USE_ACCELERATE_LAPACK
    return mkl_get_max_threads();
#else
    return 0;
#endif
}

// ---------------------------------------------------------------------------
// FIXTURES
// ---------------------------------------------------------------------------

// A two-row inconsistent system whose linearization at (2, 2) is degenerate:
// the equality Jacobian rows are parallel while the two rows demand different
// right-hand sides, so the funnel cannot make progress and the RESTORATION
// PHASE runs. Transcribed from tests/sqp/test_sqp_restoration.cpp's
// InfeasibleCircleLineModel (that suite's fixture 1); this file needs a
// restoring solve and this directory links no engine fixtures.
//
//   min x0 + x1   s.t.  x0^2 + x1^2 = 1,  x0 + x1 = 2
class InfeasibleCircleLineModel : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 2; }
    Index mi() const override { return 0; }

    double eval_f(const Vec &x) const override { return x(0) + x(1); }
    Vec eval_grad(const Vec &) const override { return Vec::Ones(2); }
    Vec eval_ce(const Vec &x) const override {
        Vec c(2);
        c << x(0) * x(0) + x(1) * x(1) - 1.0, x(0) + x(1) - 2.0;
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double, const Vec &lambda_e, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = 2.0 * lambda_e(0);
        h.insert(1, 1) = 2.0 * lambda_e(0);
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &x) const override {
        SpMatRM j(2, 2);
        j.insert(0, 0) = 2.0 * x(0);
        j.insert(0, 1) = 2.0 * x(1);
        j.insert(1, 0) = 1.0;
        j.insert(1, 1) = 1.0;
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(2, -kInfBound);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(2, kInfBound);
        return u;
    }
    Vec start_point() const override {
        Vec x(2);
        x << 2.0, 2.0;
        return x;
    }
};

// min 1/2(x0^2 + x1^2) - x0 - 2 x1  s.t. x0 + x1 <= 1, 0 <= x <= 10.
// tests/qp/test_walk_engine.cpp's `simple_box_qp`, verbatim: the face
// {row 0 working, both variables free} is the fixture that reaches
// `QpEngine::refine_on_face`, whose one temporary factor this file asserts the
// PATH of.
QpProblem simple_box_qp() {
    QpProblem qp;
    const Eigen::MatrixXd Hd = Eigen::MatrixXd::Identity(2, 2);
    qp.H = Hd.triangularView<Eigen::Upper>().toDenseMatrix().sparseView();
    qp.g = Vec(2);
    qp.g << -1, -2;
    qp.Ae.resize(0, 2);
    qp.be = Vec(0);
    Eigen::MatrixXd Aid(1, 2);
    Aid << 1, 1;
    qp.Ai = Aid.sparseView();
    qp.bi = Vec::Constant(1, 1.0);
    qp.lower = Vec::Zero(2);
    qp.upper = Vec::Constant(2, 10.0);
    return qp;
}

QpSolution face_of(const Vec &x, std::vector<BoundState> bounds, std::vector<bool> rows) {
    QpSolution s;
    s.status = QpStatus::kOptimal;
    s.x = x;
    s.lambda_e = Vec(0);
    s.lambda_i = Vec::Zero(static_cast<Index>(rows.size()));
    s.z = Vec::Zero(x.size());
    s.bound_state = std::move(bounds);
    s.ineq_active = std::move(rows);
    s.tr_active.assign(static_cast<std::size_t>(x.size()), false);
    return s;
}

SqpOptions base_options(QpMode mode, int threads) {
    SqpOptions o;
    o.qp_mode = mode;
    o.common.threads = threads;
    // A hot handle is what carries the DRIVER's own K0 factor out to a reader,
    // and it is the only route by which a boundary can see the factor the
    // driver actually solved through.
    o.common.start_level = StartLevel::kHot;
    return o;
}

// The driver's OWN K0 factor's live thread count, read through the hot handle
// its solve emitted. `HotState::border` is the very `BorderState` the engine
// solved through -- walk_engine.h defines the type the opaque handle names.
int driver_k0_num_threads(const SqpResult &sol) {
    EXPECT_NE(SqpWarmAccess::state(sol.sqp_warm_start).hot, nullptr)
        << "the driver emitted no hot handle to read";
    if (SqpWarmAccess::state(sol.sqp_warm_start).hot == nullptr) {
        return -1;
    }
    return SqpWarmAccess::state(sol.sqp_warm_start).hot->border->kkt.factor.threads();
}

// ---------------------------------------------------------------------------
// REPRESENTATION EQUALITY, FIELD BY FIELD (M6 W5 T8.8 fix1, astra I3 / the
// lane's I3)
// ---------------------------------------------------------------------------
//
// The first version of the 0-vs-1 pin compared 18 of `IterationRecord`'s 29 fields
// and 6 of `SqpCounters`' 40, with `EXPECT_EQ` on the doubles -- and `EXPECT_EQ`
// on a double is VALUE equality, which accepts `-0.0 == 0.0`. The claim the pin
// makes ("bit for bit") is now the claim it checks: EVERY field of both
// structs, the nested counter blocks included, and every double through its
// bit pattern.
//
// THE FIELD LISTS BELOW ARE HAND-WRITTEN, so each is guarded by a sizeof
// assertion that fails when its struct grows: a field added without a line here
// would drop silently out of the comparison. The same discipline as
// tests/sqp/test_ipqp_dispatch.cpp's `every_ipqp_counter_is_at_its_default`.
bool bits_equal(double a, double b) {
    return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b);
}

// REPRESENTATION equality, not value equality: -0.0 and 0.0 differ here, and
// two identical NaN payloads compare EQUAL rather than unequal. Both are what
// "bit for bit" means, and neither is what `EXPECT_EQ` on a double does.
#define HVEN_EXPECT_BITS(a, b, field)                                                              \
    EXPECT_TRUE(bits_equal((a).field, (b).field))                                                  \
        << #field << ": " << ::testing::PrintToString((a).field) << " vs "                         \
        << ::testing::PrintToString((b).field)
#define HVEN_EXPECT_SAME(a, b, field) EXPECT_EQ((a).field, (b).field) << #field

void expect_vectors_identical(const Vec &a, const Vec &b, const char *name) {
    ASSERT_EQ(a.size(), b.size()) << name;
    for (Index i = 0; i < a.size(); ++i) {
        EXPECT_TRUE(bits_equal(a(i), b(i))) << name << "(" << i << "): " << a(i) << " vs " << b(i);
    }
}

// EVERY member of one history record (bit-exact; `same_record` covers the core and the engine
// block).
void expect_rows_identical(const IterationRecord &a, const IterationRecord &b, int i) {
    EXPECT_TRUE(hven::test::same_record(a, b)) << "history row " << i;
}

// EVERY field of the stationarity-witness nested counters (M8 QPC-S), through its own X-macro
// table (a field without a table entry cannot reach the trace either).
void expect_witness_counters_identical(const hven::test::WitnessView &a,
                                       const hven::test::WitnessView &b) {
    static_assert(sizeof(hven::test::WitnessView) == hven::test::kWitnessCounterCount * 8,
                  "hven::test::WitnessView changed size: give the new counter a view entry.");
#define HVEN_EXPECT_WITNESS(f, absent, doc) HVEN_EXPECT_SAME(a, b, f);
    HVEN_TEST_WITNESS_VIEW(HVEN_EXPECT_WITNESS)
#undef HVEN_EXPECT_WITNESS
}

// EVERY field of the terminal certificate nested counters (qp-cert-contract), through its own
// X-macro table.
void expect_terminal_certificate_counters_identical(const hven::TerminalCertificateCounters &a,
                                                    const hven::TerminalCertificateCounters &b) {
    static_assert(sizeof(hven::TerminalCertificateCounters) ==
                      hven::kTerminalCertificateCountersFieldCount * 8,
                  "TerminalCertificateCounters changed size: give the new field a table entry.");
#define HVEN_EXPECT_TERMINAL_CERT(f, absent, doc) HVEN_EXPECT_SAME(a, b, f);
    HVEN_TERMINAL_CERTIFICATE_COUNTERS_FIELDS(HVEN_EXPECT_TERMINAL_CERT)
#undef HVEN_EXPECT_TERMINAL_CERT
}

// EVERY field of the SSN tier's nested counters -- all 18.
void expect_ssn_counters_identical(const SsnCounters &a, const SsnCounters &b) {
    static_assert(sizeof(SsnCounters) == 18 * 8,
                  "SsnCounters changed size: add the new field to expect_ssn_counters_identical "
                  "and update this assertion.");
    HVEN_EXPECT_SAME(a, b, ssn_iters);
    HVEN_EXPECT_SAME(a, b, ssn_bulk_flips);
    HVEN_EXPECT_SAME(a, b, ssn_backtracks);
    HVEN_EXPECT_SAME(a, b, ssn_prox_updates);
    HVEN_EXPECT_SAME(a, b, ssn_escapes);
    HVEN_EXPECT_SAME(a, b, ssn_uncertain_peak);
    HVEN_EXPECT_SAME(a, b, ssn_refinements);
    HVEN_EXPECT_SAME(a, b, ssn_refine_refused);
    HVEN_EXPECT_SAME(a, b, ssn_refine_factorizations);
    HVEN_EXPECT_SAME(a, b, ssn_refine_neg_duals);
    HVEN_EXPECT_SAME(a, b, ssn_sign_swept);
    HVEN_EXPECT_BITS(a, b, ssn_sign_sweep_max);
    HVEN_EXPECT_SAME(a, b, ssn_escape_budget);
    HVEN_EXPECT_SAME(a, b, ssn_escape_singular);
    HVEN_EXPECT_SAME(a, b, ssn_escape_no_contraction);
    HVEN_EXPECT_SAME(a, b, ssn_escape_infeasible_suspect);
    HVEN_EXPECT_SAME(a, b, ssn_escape_indefinite);
    HVEN_EXPECT_SAME(a, b, ssn_escape_gate_refused);
}

// EVERY field of the IPQP tier's nested counters -- all 43 (42 until M7 W2 A3, 39 until A2).
void expect_ipqp_counters_identical(const IpqpCounters &a, const IpqpCounters &b) {
    static_assert(sizeof(IpqpCounters) == 43 * 8,
                  "IpqpCounters changed size: add the new field to expect_ipqp_counters_identical "
                  "and update this assertion.");
    HVEN_EXPECT_SAME(a, b, ipqp_iters);
    HVEN_EXPECT_SAME(a, b, ipqp_factorizations);
    HVEN_EXPECT_SAME(a, b, ipqp_symbolic_analyses);
    HVEN_EXPECT_SAME(a, b, ipqp_solves);
    HVEN_EXPECT_SAME(a, b, ipqp_pattern_verifies);
    HVEN_EXPECT_BITS(a, b, ipqp_rho_demanded_max);
    HVEN_EXPECT_BITS(a, b, ipqp_rho_demanded_last);
    HVEN_EXPECT_SAME(a, b, ipqp_inertia_retries);
    HVEN_EXPECT_SAME(a, b, ipqp_iters_at_elevated_rho);
    HVEN_EXPECT_SAME(a, b, ipqp_ladder_reclimbs);
    HVEN_EXPECT_SAME(a, b, ipqp_pivot_reroute_primal);
    HVEN_EXPECT_SAME(a, b, ipqp_pivot_reroute_dual_fallback);
    HVEN_EXPECT_SAME(a, b, ipqp_iters_ladder_armed_no_advance);
    HVEN_EXPECT_SAME(a, b, ipqp_final_inertia_read);
    HVEN_EXPECT_SAME(a, b, ipqp_reg_decreases);
    HVEN_EXPECT_SAME(a, b, ipqp_reg_increases);
    HVEN_EXPECT_SAME(a, b, ipqp_prox_center_updates);
    HVEN_EXPECT_SAME(a, b, ipqp_restart_repairs);
    HVEN_EXPECT_BITS(a, b, ipqp_restart_shift_max);
    HVEN_EXPECT_SAME(a, b, ipqp_mu_adopted);
    HVEN_EXPECT_SAME(a, b, ipqp_warm_restart_abandoned);
    HVEN_EXPECT_SAME(a, b, ipqp_declined_pinned);
    HVEN_EXPECT_SAME(a, b, ipqp_tier_retired_after);
    HVEN_EXPECT_SAME(a, b, ipqp_face_uncertain);
    HVEN_EXPECT_SAME(a, b, ipqp_refine_accepted);
    HVEN_EXPECT_SAME(a, b, ipqp_refine_refused);
    HVEN_EXPECT_SAME(a, b, ipqp_to_refine);
    HVEN_EXPECT_SAME(a, b, ipqp_to_ssn);
    HVEN_EXPECT_SAME(a, b, ipqp_to_walk);
    HVEN_EXPECT_SAME(a, b, ipqp_escapes);
    HVEN_EXPECT_SAME(a, b, ipqp_escape_budget);
    HVEN_EXPECT_SAME(a, b, ipqp_escape_stall);
    HVEN_EXPECT_SAME(a, b, ipqp_escape_indefinite);
    HVEN_EXPECT_SAME(a, b, ipqp_escape_numerical);
    HVEN_EXPECT_SAME(a, b, ipqp_escape_infeasible_suspect);
    HVEN_EXPECT_BITS(a, b, ipqp_alpha_p_min);
    HVEN_EXPECT_BITS(a, b, ipqp_alpha_d_min);
    HVEN_EXPECT_SAME(a, b, ipqp_read_kept_tight_sides);
    HVEN_EXPECT_SAME(a, b, ipqp_read_barrier_noise_sides);
    HVEN_EXPECT_SAME(a, b, ipqp_mu0_derived);
    HVEN_EXPECT_SAME(a, b, ipqp_mu0_fallbacks);
    HVEN_EXPECT_SAME(a, b, ipqp_mu_floor_binds);
    HVEN_EXPECT_SAME(a, b, ipqp_ladder_zero_trial_skips);
}

// EVERY field of SqpCounters -- all 62, the two nested blocks through the
// helpers above. (40 and 38 direct until M7 W2 M4 appended
// `start_point_clamps`; 41 and 39 until M7 W2 M1 appended the five-field
// subproblem-exit group; 46 and 44 until M7 W2 M2 appended the five-field
// restoration excursion record, whose four doubles are 8 bytes apiece like
// every Index before them, so the arithmetic below is unchanged in form; 51 and
// 49 until M7 W2 M3a appended `restoration_sub_status`, a 4-byte enum last in
// the struct that its 8-byte alignment pads to a full slot (`SolveStatus` then,
// `RestorationSubStatus` and the same width since M3a fix1), so unchanged; 57
// and 55 until M7 W2 E4 fix round 1 appended the QP engine's six-field E4 group,
// six `Index` whose first lands in that enum's padding; 63 and 61 until fix
// round 2 made that group SEVEN with `eqp_row_drift_refusals`; 66 and 64 until M7 W2
// R2 appended `qp_failure_steps_judged`, `qp_failure_steps_accepted` and
// `nonfinite_subproblems`; 67 and 65 until M7 W2 W1 appended `nonfinite_box_projections`;
// 68 and 66 until M7 W2 P1E appended `elastic_last_rung_fallbacks` and
// `restoration_reduction_resumes`; 70 and 68 until M7 QN stage 3 appended
// `eval_hess_calls` and the thirteen-field quasi-Newton group; 77 and 75 until the QN
// stages 1-3 review appended `qn_nonpd_seen`; 78 and 76 until the QN-quality riders
// appended `qn_dimension`; 79 and 77 until M7 W2 R2-1 appended `nonfinite_step_rollbacks`;
// 80 and 78 until M7 W2 SNR appended `restoration_feas_out`; 81 and 79 until M7 W2 SCL
// appended `scaled_convergence_refusals`; 82 and 80 until M7 W2 RST appended
// `restoration_curvature_switches`; 83 until M8 DN-1 appended `inertia_suspect_verdicts` and
// `inertia_wrong_verdicts`; 85 until M8 DN-1c appended `dense_platform_retakes`; 86 until
// M8 DN-1d appended `dense_flagged_factorizations` and `dense_singular_refactors`, then
// `dense_shifted_solve_refusals`, then `dense_shifted_k0_fallbacks`, then
// `dense_shifted_terminations`; 92 until M8 DN-3a appended `dense_solve_residual_refusals`; 93
// until M8 DN-3 appended `dense_factorizations`; 94 until M8 kopt-1x appended
// `optimal_row_gray_exits`; 95 until M8 AP-5 G7 appended `payload_ignored`; 107 until M8 GL-0
// appended seven `Index` and a five-`Index` array; 110 after M8 sparse-equil-v4 appended
// `sparse_scaled_retakes`, `sparse_matched_retakes` and `sparse_retake_refusals`; 112 since M8
// PF-4 appended `backend_symbolic_analyses` and `backend_symbolic_repeats`; 124 since M8
// PF-2b appended the twelve `backend_solve*` tally counters; 125 since M8 PF-5 appended
// `symbolic_analysis_reuses`; 133 since M8 RF-1 appended its eight after it; 135 since M8 QPC
// appended `converged_refinement_arms` and `certificate_gate_refusals`; 143 since ainf-fix
// appended the eight `restoration_second_order_*`; 145 since stat-guard appended
// `stationarity_polishes` and `stationarity_polish_adoptions`; plus the nested `QpdCounters` since
// M8 QPD, the nested `hven::test::WitnessView` since M8 QPC-S and the nested
// `TerminalCertificateCounters` since qp-cert-contract; 156 since qp-cert-contract appended the
// eleven `qp_inexact_*` after it; 158 since qp-degen D2 appended `hessian_free_kkt_tests` and
// `hessian_free_certifications`; 137 diagnostics words since M8 step 9c removed
// `certificate_gate_refusals`; 142 direct words and no nested `QpdCounters` since M8 step 9b,
// which removed the QPD arms' eleven counters and made the surviving six direct fields; 146 since
// M8 S0 appended the four `qp_second_order_*`.)
void expect_counters_identical(const SqpCounters &a, const SqpCounters &b) {
    static_assert(sizeof(SqpCounters) == 21 * 8 + sizeof(hven::SqpDiagnosticCounters),
                  "SqpCounters changed size: add the new field to expect_counters_identical "
                  "and update this assertion.");
    static_assert(sizeof(hven::SqpDiagnosticCounters) ==
                      146 * 8 + sizeof(SsnCounters) + sizeof(IpqpCounters) +
                          sizeof(hven::TerminalCertificateCounters) +
                          sizeof(hven::ExperimentalCounters),
                  "SqpCounters changed size: add the new field to expect_counters_identical "
                  "and update this assertion.");
    HVEN_EXPECT_SAME(a, b, major_iters);
    HVEN_EXPECT_SAME(a, b, qp_minor_iters);
    HVEN_EXPECT_SAME(a, b, factorizations);
    HVEN_EXPECT_SAME(a, b, steps_accepted);
    HVEN_EXPECT_SAME(a, b, rejected_steps);
    HVEN_EXPECT_SAME(a, b, soc_steps);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, soc_applied);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, soc_qp_infeasible);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, soc_rejected);
    HVEN_EXPECT_SAME(a, b, elastic_activations);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, elastic_escalations);
    HVEN_EXPECT_SAME(a, b, restoration_iters);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, elastic_from_ipqp_escape);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, ipqp_suspicion_disproved);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, ipqp_fallback_rung_b);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, elastic_rho0_ceiling_hits);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, elastic_floor_retries);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, eqp_refine_steps);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, border_refine_steps);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, verdict_refine_steps);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, suspect_escalations);
    HVEN_EXPECT_SAME(a, b, symbolic_analyses);
    HVEN_EXPECT_SAME(a, b, start_level_used);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, full_step_majors);
    HVEN_EXPECT_SAME(a, b, watchdog_restores);
    HVEN_EXPECT_SAME(a, b, evals_full);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, evals_values);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, probe_budget_stops);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, crash_seeded_rows);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, crash_seeded_bounds);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, n_seeded);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, seeded_clamped);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, ip_activity_inferred);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, active_set_delta_total);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, active_set_delta_peak);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, weak_active_peak);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, near_active_peak);
    HVEN_EXPECT_SAME(a, b, polish_ignored);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, start_point_clamps);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qp_maxiter_exits);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qp_numerical_exits);
    HVEN_EXPECT_SAME(a, b, qp_failures_routed);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qp_failures_in_a_row_peak);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qp_cap_retries);
    HVEN_EXPECT_SAME(a, b, restoration_entries);
    HVEN_EXPECT_BITS(a.diagnostics, b.diagnostics, restoration_h_in);
    HVEN_EXPECT_BITS(a.diagnostics, b.diagnostics, restoration_h_out);
    HVEN_EXPECT_BITS(a.diagnostics, b.diagnostics, restoration_f_in);
    HVEN_EXPECT_BITS(a.diagnostics, b.diagnostics, restoration_f_out);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, restoration_sub_status);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, eqp_refine_iters);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, eqp_residual_refusals);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, eqp_row_drift_refusals);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, eqp_polish_steps);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, terminal_polish_solves);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, terminal_polish_rejected);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, terminal_polish_adopted);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qp_failure_steps_judged);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qp_failure_steps_accepted);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, nonfinite_subproblems);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, nonfinite_box_projections);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, elastic_last_rung_fallbacks);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, restoration_reduction_resumes);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, eval_hess_calls);
    HVEN_EXPECT_SAME(a, b, qn_updates);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qn_damped);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qn_skipped_nonfinite);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qn_skipped_zero_step);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qn_skipped_curvature);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qn_skipped_conditioning);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qn_rank_dropped);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qn_resets_consecutive_skips);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qn_resets_radius_floor);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qn_resets_restoration_resume);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qn_pairs_peak);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qn_lift_rank_peak);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qn_kwrong_seen);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qn_nonpd_seen);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qn_dimension);
    HVEN_EXPECT_SAME(a, b, nonfinite_step_rollbacks);
    HVEN_EXPECT_BITS(a.diagnostics, b.diagnostics, restoration_feas_out);
    HVEN_EXPECT_SAME(a, b, scaled_convergence_refusals);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, restoration_curvature_switches);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, inertia_suspect_verdicts);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, inertia_wrong_verdicts);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, dense_platform_retakes);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, dense_flagged_factorizations);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, dense_singular_refactors);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, dense_shifted_solve_refusals);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, dense_shifted_k0_fallbacks);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, dense_shifted_terminations);
    HVEN_EXPECT_SAME(a, b, dense_solve_residual_refusals);
    HVEN_EXPECT_SAME(a, b, dense_factorizations);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, optimal_row_gray_exits);
    HVEN_EXPECT_SAME(a, b, payload_ignored);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, reject_funnel_ceiling);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, reject_f_armijo);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, reject_h_funnel);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, reject_qp_failed);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, reject_other);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, accepted_f_type);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, accepted_h_type);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, rejection_run_histogram);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, sparse_scaled_retakes);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, sparse_matched_retakes);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, sparse_retake_refusals);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, backend_symbolic_analyses);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, backend_symbolic_repeats);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, backend_solves_ordinary);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, backend_solves_detector);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, backend_solves_polish);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, backend_solves_border_refine);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, backend_solve_rhs_ordinary);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, backend_solve_rhs_detector);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, backend_solve_rhs_polish);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, backend_solve_rhs_border_refine);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, backend_solve_refine_ordinary);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, backend_solve_refine_detector);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, backend_solve_refine_polish);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, backend_solve_refine_border_refine);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, symbolic_analysis_reuses);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qp_retry_rung_shrink);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qp_retry_rung_cold);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qp_retry_rung_algebra);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qp_retry_rung_regularization);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qp_retry_replays);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qp_failure_box_projections);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, trust_region_floor_exits);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, soc_qp_iteration_limits);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, converged_refinement_arms);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, restoration_second_order_checks);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, restoration_second_order_passed);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, restoration_second_order_limited);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, restoration_second_order_escapes);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, restoration_second_order_refuted_stops);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, restoration_second_order_limit_stops);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, restoration_second_order_factorizations);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, restoration_second_order_jacobian_evals);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, stationarity_polishes);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, stationarity_polish_adoptions);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qp_inexact_accepted_row_feasibility);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qp_inexact_accepted_stationarity);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qp_inexact_accepted_complementarity);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qp_inexact_accepted_second_order_unverified);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qp_inexact_accepted_main);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qp_inexact_accepted_soc);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qp_inexact_accepted_elastic);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qp_inexact_accepted_face);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qp_inexact_refused_multiplier_sign);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qp_inexact_refused_residual);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qp_inexact_refused_curvature);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, hessian_free_kkt_tests);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, hessian_free_certifications);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, perturb_activations);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, perturb_resets);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, perturb_resumes);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, cycle_events);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, cycle_stops);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, point_memory_holds);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qp_second_order_certified);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qp_second_order_convex);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qp_second_order_indicated);
    HVEN_EXPECT_SAME(a.diagnostics, b.diagnostics, qp_second_order_unverified);
    expect_ssn_counters_identical(a.diagnostics.ssn, b.diagnostics.ssn);
    expect_ipqp_counters_identical(a.diagnostics.ipqp, b.diagnostics.ipqp);
    expect_witness_counters_identical(hven::test::witness_view(a.diagnostics.experimental),
                                      hven::test::witness_view(b.diagnostics.experimental));
    expect_terminal_certificate_counters_identical(a.diagnostics.terminal_certificate,
                                                   b.diagnostics.terminal_certificate);
    EXPECT_EQ(a.diagnostics.experimental, b.diagnostics.experimental) << "experimental";
}

// The deterministic half of the result object itself. The two TIMING fields
// (`wall_seconds`, `timing.engine_seconds`) are deliberately NOT compared: CLAUDE.md
// section 7 makes wall clock informational, and comparing it here would make
// this pin a clock test. `export_snapshot_` is the ingest payload, compared
// through nothing here because the histories and counters above already carry
// the solve's whole deterministic record.
void expect_results_identical(const SqpResult &a, const SqpResult &b) {
    ASSERT_EQ(a.status, b.status);
    HVEN_EXPECT_SAME(a, b, iterations);
    HVEN_EXPECT_BITS(a, b, f);
    HVEN_EXPECT_BITS(a, b, stationarity);
    HVEN_EXPECT_BITS(a, b, feasibility);
    HVEN_EXPECT_BITS(a, b, complementarity);
    HVEN_EXPECT_BITS(a, b, convergence.stationarity);
    HVEN_EXPECT_BITS(a, b, convergence.feasibility);
    HVEN_EXPECT_BITS(a, b, convergence.complementarity);
    HVEN_EXPECT_BITS(a, b, convergence.kkt_residual);
    HVEN_EXPECT_SAME(a, b, infeasibility_certified);
    expect_vectors_identical(a.x, b.x, "x");
    expect_vectors_identical(hven::detail::engine_rows(a).lambda_e,
                             hven::detail::engine_rows(b).lambda_e, "lambda_e");
    expect_vectors_identical(hven::detail::engine_rows(a).lambda_i,
                             hven::detail::engine_rows(b).lambda_i, "lambda_i");
    expect_vectors_identical(a.z, b.z, "z");
    expect_vectors_identical(hven::detail::engine_rows(a).ce, hven::detail::engine_rows(b).ce,
                             "ce");
    expect_vectors_identical(hven::detail::engine_rows(a).ci, hven::detail::engine_rows(b).ci,
                             "ci");
    ASSERT_EQ(a.history.size(), b.history.size());
    for (std::size_t i = 0; i < a.history.size(); ++i) {
        expect_rows_identical(a.history[i], b.history[i], static_cast<int>(i));
    }
    expect_counters_identical(a.counters, b.counters);
}

} // namespace

// ===========================================================================
// (1) ZERO -- TODAY'S BEHAVIOUR, BIT FOR BIT
// ===========================================================================

// The SQP default is 0 on every tier and every construction site, which is what
// makes the U0 replay at 0 an identity BY CONSTRUCTION: no scope is engaged
// anywhere, so there is nothing for a thread count to change.
TEST(Threads, ZeroLeavesEveryFactorAtTheBackendDefault) {
    EXPECT_EQ(SqpOptions{}.common.threads, 0) << "the SQP's shipped default";

    // ENGINE-LEVEL READS (the lane's M4): three engines built here, not by a
    // driver, so what these lines pin is the CONSTRUCTION PLUMBING -- the
    // default 0 reaches each engine's own factor. The driver-level reads are
    // inside the solve loop below.
    const QpOptions qopts;
    const QpEngine walk(qopts, 0, hven::linear::DensePolicy::kNever,
                        hven::detail::QpExperimental{});
    const SsnEngine ssn(qopts, 0, hven::linear::DensePolicy::kNever);
    const IpqpEngine ipqp(qopts);
    EXPECT_EQ(walk.num_threads(), 0) << "the walk tier's K0 factor";
    EXPECT_EQ(walk.carried_num_threads(), 0);
    EXPECT_EQ(ssn.num_threads(), 0) << "the SSN tier's one persistent factor";
    EXPECT_EQ(ipqp.num_threads(), 0) << "the IPQP tier's KKT factorization";

    const hven::detail::KktFactor defaulted(0, hven::linear::DensePolicy::kNever);
    EXPECT_EQ(defaulted.factor.threads(), 0);

    // THE HOT HANDLE IS A WALK-TIER OBJECT. It carries the `BorderState` the
    // walk engine solved through, so it exists only on a solve that ran the
    // walk; a kSsn or kIpqp solve emits none. The other two tiers are read
    // through the driver's own tier accessors instead (M6 W5 T8.8 fix1), which
    // is a reading of the engine this driver built at first use. What every
    // mode CAN be held to is that the solve left MKL's thread state exactly as
    // it found it.
    const int before = max_threads_now();
    for (const QpMode mode : {QpMode::kWalk, QpMode::kSsn, QpMode::kIpqp}) {
        SCOPED_TRACE(::testing::Message() << "qp_mode " << static_cast<int>(mode));
        hven::test_support::Hs76Model model;
        SqpSolver driver(base_options(mode, 0));
        // PREMISE: neither lazy tier exists before the solve, so a reading of 0
        // after it is the engine THIS SOLVE built and not a default.
        ASSERT_EQ(hven::detail::SqpSolverAccess::ssn_tier_threads(driver), -1);
        ASSERT_EQ(hven::detail::SqpSolverAccess::ipqp_tier_threads(driver), -1);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
        ASSERT_EQ(sol.status, SolveStatus::kOptimal);
        if (mode == QpMode::kWalk) {
            EXPECT_EQ(driver_k0_num_threads(sol), 0) << "the driver's own K0 factor";
        }
        if (mode == QpMode::kSsn) {
            ASSERT_NE(hven::detail::SqpSolverAccess::ssn_tier_threads(driver), -1)
                << "PREMISE: the kSsn solve built the SSN tier";
            EXPECT_EQ(hven::detail::SqpSolverAccess::ssn_tier_threads(driver), 0)
                << "the driver's own SSN tier factor";
        }
        if (mode == QpMode::kIpqp) {
            ASSERT_NE(hven::detail::SqpSolverAccess::ipqp_tier_threads(driver), -1)
                << "PREMISE: the kIpm solve built the IPQP tier";
            EXPECT_EQ(hven::detail::SqpSolverAccess::ipqp_tier_threads(driver), 0)
                << "the driver's own IPQP tier factor";
        }
        EXPECT_EQ(max_threads_now(), before) << "nothing was left behind";
    }

    // ... and through a restoration. What is read here is the PARENT driver's
    // own K0 handle: the sub-driver's engines are unreachable (see the file
    // banner), so its count is covered by the construction argument -- `ropts =
    // opts_` copies `common` whole -- and what this asserts is that a solve
    // which ran the phase left MKL's state where it found it.
    InfeasibleCircleLineModel restoring;
    SqpOptions ropts = base_options(QpMode::kWalk, 0);
    // M7 W2 E2: on this knife-edge model the entry repair's trajectory ends
    // with no hot handle in Debug; the premise is the pre-E2 walk's.
    ropts.qp.independent_working_set = false;
    SqpSolver driver(ropts);
    const SqpResult sol =
        driver.solve(hven::detail::problem_ref(restoring), restoring.start_point());
    ASSERT_GE(sol.counters.restoration_iters, 1) << "fixture premise: the phase RAN";
#ifdef HVEN_USE_ACCELERATE_LAPACK
    // M7 WX B1 (design section 2.3, class D): UNOBSERVED on Accelerate. The count is stored and
    // applied to nothing there, and this knife-edge model's route ends with no hot handle on the
    // macOS lane (hot == nullptr, helper read -1; run 40905599627), as it does on MKL Debug (the
    // comment above). So the K0 read of the restoration leg is recorded, not asserted.
    RecordProperty("threads_restoration_k0_read",
                   "UNOBSERVED on Accelerate: no hot handle on this knife-edge route");
#else
    EXPECT_EQ(driver_k0_num_threads(sol), 0);
#endif
    EXPECT_EQ(max_threads_now(), before);
}

// ===========================================================================
// (2) NON-ZERO -- IT REACHES EVERY TIER
// ===========================================================================

// Behaviour change (4) of design section 2.7: a non-zero SQP thread count is
// applied where before it was only carried.
TEST(Threads, NonZeroReachesEveryFactorTier) {
    const QpOptions qopts;

    // --- ENGINE LEVEL: the parameter reaches each engine's own factor -------
    // Three engines built HERE, not by a driver (the lane's M4): what these
    // lines pin is the constructor plumbing. The driver-level readings that
    // pin the HAND-OFF follow further down.
    const QpEngine walk(qopts, kAskedFor, hven::linear::DensePolicy::kNever,
                        hven::detail::QpExperimental{});
    const SsnEngine ssn(qopts, kAskedFor, hven::linear::DensePolicy::kNever);
    const IpqpEngine ipqp(qopts, kAskedFor);
    EXPECT_EQ(walk.num_threads(), kAskedFor) << "the LIVE K0 factor, not the carried int";
    EXPECT_EQ(walk.carried_num_threads(), kAskedFor)
        << "and the two agree -- the engine applies what it carries";
    EXPECT_EQ(ssn.num_threads(), kAskedFor);
    EXPECT_EQ(ipqp.num_threads(), kAskedFor);

    // --- the temporaries: construction rule, plus the PATH as a premise -----
    //
    // The EQP-refine temporary (QpEngine::refine_on_face). `factorizations`
    // counts exactly the temporary this call builds, so a count of 1 IS the
    // statement that the site ran; what count that temporary was built at is
    // covered by KktFactor's constructor (tests/kkt/test_kkt_factor.cpp) and by
    // the report's grep, because the object dies before this line runs.
    const QpProblem qp = simple_box_qp();
    Vec off(2);
    off << 0.10, 0.85;
    const QpSolution face =
        face_of(off, {BoundState::kFree, BoundState::kFree}, std::vector<bool>{true});
    QpSolution refined;
    ASSERT_EQ(walk.refine_on_face(qp, face, QpSolveOverrides{}, refined), QpStatus::kOptimal);
    EXPECT_EQ(refined.counters.factorizations, 1)
        << "PREMISE: the EQP-refine temporary was actually constructed on this path";
    EXPECT_EQ(walk.num_threads(), kAskedFor)
        << "and the persistent K0 is untouched by a temporary's life";

    // --- the driver's own K0, end to end -----------------------------------
    const int before = max_threads_now();
    hven::test_support::Hs76Model model;
    SqpSolver driver(base_options(QpMode::kWalk, kAskedFor));
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    EXPECT_GE(sol.counters.factorizations, 1)
        << "PREMISE: the walk's per-solve temporary factor path ran";
    EXPECT_EQ(driver_k0_num_threads(sol), kAskedFor)
        << "SqpOptions::common.threads reached the driver's own K0 factor";
    EXPECT_EQ(max_threads_now(), before) << "and the scope undid itself";

    // --- DRIVER LEVEL: the two lazy tiers, read off THIS driver -------------
    //
    // The hand-off itself (`SqpSolver::ssn_engine()` / `ipqp_engine()` passing
    // `opts_.common.threads`) is what these two blocks observe: the engine read
    // is the one the driver built at first use, so dropping either argument
    // leaves a tier at 0 and fails here (astra I2 (a)).
    for (const QpMode mode : {QpMode::kSsn, QpMode::kIpqp}) {
        SCOPED_TRACE(::testing::Message() << "lazy tier, qp_mode " << static_cast<int>(mode));
        hven::test_support::Hs76Model tier_model;
        SqpSolver tier_driver(base_options(mode, kAskedFor));
        ASSERT_EQ(hven::detail::SqpSolverAccess::ssn_tier_threads(tier_driver), -1)
            << "PREMISE: lazy, not yet built";
        ASSERT_EQ(hven::detail::SqpSolverAccess::ipqp_tier_threads(tier_driver), -1)
            << "PREMISE: lazy, not yet built";
        const SqpResult tier_sol =
            tier_driver.solve(hven::detail::problem_ref(tier_model), (tier_model).start_point());
        ASSERT_EQ(tier_sol.status, SolveStatus::kOptimal);
        const int tier_threads =
            mode == QpMode::kSsn ? hven::detail::SqpSolverAccess::ssn_tier_threads(tier_driver)
                                 : hven::detail::SqpSolverAccess::ipqp_tier_threads(tier_driver);
        ASSERT_NE(tier_threads, -1) << "PREMISE: this solve built the tier it names";
        EXPECT_EQ(tier_threads, kAskedFor)
            << "SqpOptions::common.threads reached the tier engine the DRIVER built";
        EXPECT_EQ(max_threads_now(), before) << "and the scope undid itself";
    }

    // The restoration sub-driver's engines are NOT read here or anywhere: they
    // are locals inside `SqpSolver::solve` and nothing carries their counts
    // out. Their count is covered by the construction argument (`SqpOptions
    // ropts = opts_` copies `common` whole), and the caller-override pin below
    // holds the restoration end to end.
    //
    // The verdict-refine fallback (`fresh`, walk_engine.cpp) is CONSTRUCTED on
    // every verdict-refine call, at `threads_` -- the construction rule covers
    // it on every path -- but no counter distinguishes its FACTORIZATION from
    // the reused factor at that site, so that branch is NOT asserted here:
    // stated rather than hoped. The registered W6 construction observer is what
    // would measure both.
}

// THE EIGHTH FACTOR PATH, and the only DENSE one: the Schur border's
// `DenseSymmetricFactor` over LAPACK dsytrf/dsytrs. Before the second commit of
// M6 W5 T8.8 it sat inside NO thread scope at all and ran at whatever MKL's
// process default was, which made "reaches EVERY factor path" false as written.
//
// It is observable at the boundary through the same hot handle the K0 factor
// is: `BorderState::schur` is the complement the walk solved through.
//
// BOTH DENSE PINS RUN IN kWalk ONLY, and deliberately (the lane's M5): the
// border is the walk tier's object -- the SSN and IPQP tiers build none -- so
// "every tier" is not a claim either of them makes.
//
// AND BOTH STATE THEIR PREMISE (M6 W5 T8.8 fix1, astra I2 (d) / the lane's
// I2(d)): `schur.has_value()` alone would establish CONSTRUCTION only, since
// `rebuild_schur()` returns at dimension zero and would leave a border that was
// never factorized. `dim() > 0` is the premise that makes the reading below a
// statement about a dense factorization that actually ran. On this fixture the
// border is dim 3 today; a fixture change that made it empty fails here instead
// of passing vacuously.
TEST(Threads, NonZeroReachesTheDenseBorderFactor) {
    const int before = max_threads_now();

    hven::test_support::Hs76Model model;
    SqpSolver driver(base_options(QpMode::kWalk, kAskedFor));
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    ASSERT_NE(SqpWarmAccess::state(sol.sqp_warm_start).hot, nullptr);
    ASSERT_TRUE(SqpWarmAccess::state(sol.sqp_warm_start).hot->border->schur.has_value())
        << "PREMISE: this solve built a live Schur border";
    ASSERT_GT(SqpWarmAccess::state(sol.sqp_warm_start).hot->border->schur->dim(), 0)
        << "PREMISE: the border is NONEMPTY, so the dense factor really factorized";

    EXPECT_EQ(SqpWarmAccess::state(sol.sqp_warm_start).hot->border->schur->num_threads(), kAskedFor)
        << "the DENSE border factor's own count, read through to the factor";
    EXPECT_EQ(max_threads_now(), before) << "and its LAPACK calls undid the scope";
}

// The same at the default, which is the identity claim: the dense factor is at
// 0 and no scope engages, so the second commit changes no number either.
TEST(Threads, ZeroLeavesTheDenseBorderFactorAtTheBackendDefault) {
    hven::test_support::Hs76Model model;
    SqpSolver driver(base_options(QpMode::kWalk, 0));
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    ASSERT_NE(SqpWarmAccess::state(sol.sqp_warm_start).hot, nullptr);
    ASSERT_TRUE(SqpWarmAccess::state(sol.sqp_warm_start).hot->border->schur.has_value());
    ASSERT_GT(SqpWarmAccess::state(sol.sqp_warm_start).hot->border->schur->dim(), 0)
        << "PREMISE: the border is NONEMPTY, as in the pin above";
    EXPECT_EQ(SqpWarmAccess::state(sol.sqp_warm_start).hot->border->schur->num_threads(), 0);
}

// ===========================================================================
// (3) RESTORED ON EVERY EXIT -- INCLUDING THE RESTORATION SUB-DRIVER'S CALLS
// ===========================================================================

// The other half of the call-scoped promise, at the DRIVER level: hven undoes
// exactly what it did, so a caller who had a thread-local override of their own
// still has it after a whole solve -- every tier, and the nested restoration
// sub-solve's calls too. Restoring a hardcoded 0 would pass every assertion in
// the test above while quietly resetting every other MKL user on this thread.
//
// On Accelerate this degenerates to a no-op comparison of two zeros, which is
// why the assertions are guarded rather than merely tolerant: an Apple value is
// UNOBSERVED, not zero.
TEST(Threads, TheCallersThreadSettingSurvivesEveryTierAndTheRestoration) {
    HVEN_SKIP_IF_MKL_SEQUENTIAL();
#ifdef HVEN_USE_ACCELERATE_LAPACK
    GTEST_SKIP() << "Accelerate stores the count and applies it to nothing -- UNOBSERVED";
#else
    const int entry = caller_local_in_force();
    set_caller_local(kCallerOverride);
    ASSERT_EQ(mkl_get_max_threads(), kCallerOverride) << "the caller's own override is in force";

    for (const QpMode mode : {QpMode::kWalk, QpMode::kSsn, QpMode::kIpqp}) {
        SCOPED_TRACE(::testing::Message() << "qp_mode " << static_cast<int>(mode));
        hven::test_support::Hs76Model model;
        SqpSolver driver(base_options(mode, kAskedFor));
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
        ASSERT_EQ(sol.status, SolveStatus::kOptimal);
        EXPECT_EQ(mkl_get_max_threads(), kCallerOverride);
    }

    // THE RESTORATION, AND EXACTLY WHAT THIS OBSERVES (M6 W5 T8.8 fix1, astra
    // I2 (b)). The sub-driver's engines are unreachable from outside the
    // driver, and the `driver_k0_num_threads(sol)` reading below is the PARENT
    // driver's own K0 handle -- not the sub-driver's factor, which no boundary
    // reaches. What this pins is therefore two things and not a third:
    //   * the solve RAN a restoration phase (asserted on restoration_iters),
    //     and the caller's own thread-local override is still in force after
    //     it -- which covers every backend call that phase made, at every tier;
    //   * the parent's K0 is still at the count it was built with.
    // That the sub-driver's engines are BUILT at that count is inspection
    // coverage, read in the source rather than observed here: `SqpOptions ropts
    // = opts_` copies `common` whole, and the seven overrides that follow
    // (row_scaling, make_strategy, return_best_on_max_iterations, qp_mode, trust_region_initial,
    // trust_region_max, max_iter) name no `common` field.
    InfeasibleCircleLineModel restoring;
    SqpOptions ropts = base_options(QpMode::kWalk, kAskedFor);
    // M7 W2 E2: on this knife-edge model the entry repair's trajectory ends
    // with no hot handle in Debug; the premise is the pre-E2 walk's.
    ropts.qp.independent_working_set = false;
    SqpSolver driver(ropts);
    const SqpResult sol =
        driver.solve(hven::detail::problem_ref(restoring), restoring.start_point());
    ASSERT_GE(sol.counters.restoration_iters, 1) << "fixture premise: the phase RAN";
    EXPECT_EQ(driver_k0_num_threads(sol), kAskedFor);

    EXPECT_EQ(mkl_get_max_threads(), kCallerOverride)
        << "hven's call-scoped thread count must restore the caller's own thread-local "
           "override, not reset the thread to MKL's global setting";
    EXPECT_EQ(mkl_set_num_threads_local(0), kCallerOverride)
        << "read the other way MKL exposes it: the setter returns what it replaced";

    // Leave the thread as this test found it.
    set_caller_local(entry);
#endif
}

// ===========================================================================
// (4) THE PLUMBING IS NEUTRAL -- 0 vs 1, EXACTLY
// ===========================================================================

// THE REPLAY THIS FILE STANDS IN FOR. The SQP corpus has no in-process thread
// lever (`MKL_NUM_THREADS=1` in the environment IS its pin), and this task does
// not add one -- so the threads = 1 arm the brief asks about is pinned HERE, at
// the driver, instead of in the harness.
//
// WHAT IT PROVES AND WHAT IT DOES NOT. Under the suite's `MKL_NUM_THREADS=1`
// environment, 0 and 1 are the same computation on the backend, so this is a
// PLUMBING neutrality proof: threading the count through six construction sites
// changes no number. It is NOT a claim about numerics at counts above 1 --
// MKL's kernels are not reproducible across thread counts without CNR, which
// stays IPM-only (design section 2.6), and no such claim is made anywhere in
// this task.
TEST(Threads, ZeroAndOneProduceIdenticalHistoriesAndCounters) {
    hven::test_support::Hs6Model hs6;
    hven::test_support::Hs7Model hs7;
    hven::test_support::Hs76Model hs76;
    NlpModel *models[] = {&hs6, &hs7, &hs76};
    const char *names[] = {"HS6", "HS7", "HS76"};

    // ALL THREE qp_modes (M6 W5 T8.8 fix1): the count is threaded through each
    // tier's own construction site, so each tier's plumbing is its own claim.
    // The status is COMPARED rather than required to be optimal -- identity is
    // the claim, and a mode that stops on a budget must stop identically.
    for (const QpMode mode : {QpMode::kWalk, QpMode::kSsn, QpMode::kIpqp}) {
        for (int m = 0; m < 3; ++m) {
            SCOPED_TRACE(::testing::Message()
                         << names[m] << ", qp_mode " << static_cast<int>(mode));
            SqpSolver zero(base_options(mode, 0));
            SqpSolver one(base_options(mode, 1));
            const SqpResult a =
                zero.solve(hven::detail::problem_ref(*models[m]), (*models[m]).start_point());
            const SqpResult b =
                one.solve(hven::detail::problem_ref(*models[m]), (*models[m]).start_point());
            expect_results_identical(a, b);
        }
    }
}

// ===========================================================================
// (5) THE DRIVER REFUSES A NEGATIVE COUNT BEFORE IT BUILDS ANYTHING
// ===========================================================================

// M6 W5 T8.8 fix1 (astra I1 / the lane's I1). A10 asks that the constructor
// path not bypass `validate`, and at T8.8 as first written it did:
// both constructors built their `QpEngine` in the mem-initializer list and
// called `validate` in the BODY, so the count reached
// `SymmetricFactor`'s own validator first and the caller saw
// "SymmetricFactor: num_threads must be >= 0 ..." instead of the message that
// names the option they set. Routing `opts_` through `SqpSolver::validated()`
// -- and `opts_` is declared before `engine_` -- makes the mem-initializer
// ORDER the guarantee.
//
// THE SUB-DRIVER CONSTRUCTOR takes the same route (`opts_(validated(opts))`),
// which is inspection coverage rather than a second pin: its tag type is
// private, so no test can name it, and the restoration phase is its only caller
// and hands it options this driver already validated.
TEST(Threads, ANegativeThreadCountIsRefusedByTheDriverConstructor) {
    SqpOptions o;
    o.common.threads = -1;
    try {
        SqpSolver driver(o);
        FAIL() << "a negative common.threads must be refused by the constructor";
    } catch (const std::invalid_argument &e) {
        const std::string what = e.what();
        EXPECT_NE(what.find("common.threads"), std::string::npos)
            << "the refusal must name the option the caller set, not the factor it reached: "
            << what;
        EXPECT_EQ(what.find("SymmetricFactor"), std::string::npos)
            << "a factor-level message here means an engine was built before validation: " << what;
    }

    // The same value through the other two doors, unchanged by this round.
    EXPECT_THROW(hven::validate(o), std::invalid_argument);
    SqpSolver good{SqpOptions{}};
    EXPECT_THROW(good.set_options(o), std::invalid_argument);
}
