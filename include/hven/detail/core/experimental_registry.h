// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief The experimental options' registry (library-internal): one metadata table per layer,
///        keyed by id, plus the tombstones of removed, graduated and retyped keys.
///
/// Identity (id, name, type) lives in <hven/experimental/option_list.h> and nowhere else;
/// everything else about a key lives here and nowhere else. The library expands both into
/// constexpr arrays in src/solver/experimental_options.cpp, which also holds the consistency
/// checks. No file under src/ or include/hven/ outside include/hven/experimental/ includes the
/// tag-generating <hven/experimental/options.h>: the library defines no tag type.
///
/// Metadata row: `X(id, member, default, absent, range, "since", "doc")`
///   - default: the value an unset key takes in THIS library (may change in any release);
///   - absent: the value that reproduces the solver's behaviour from before the key existed
///     (immutable; read only by a QP dump that predates the key), or `kNoAbsent` when no value
///     does, and such a dump then refuses;
///   - doc: the complete user contract; the reference and nothing else prints it.
/// Scope follows from the table: QP, IPQP, SSN and SQP keys apply to `SqpOptions`, IPM keys to
/// `IpmOptions`. The QP-layer keys (`qp.`, `ipqp.`, `ssn.`) are the ones the QP dump records.
///
/// Tombstone row: `X(id, Tag, "name", kind, "in", "replacement or remaining behaviour")`, kind one
/// of kRemoved, kGraduated, kRetyped; Tag is the retired C++ tag name. Never deleted before 1.0.

#include <cstdint>

#include <hven/core/types.h>
#include <hven/detail/core/options_registry.h>
#include <hven/experimental/option_list.h>

// clang-format off
#define HVEN_EXPERIMENTAL_QP_OPTIONS(X)                                                            \
    X(1, stationarity_witness_reading, false, false, r_any(), "0.2.0",                            \
      "Read the stationarity witness at the walk's kOptimal exit and count the outcome in the "   \
      "26 qp.witness_* experimental counters, which this key owns. Non-enforcing: status, "       \
      "point, multipliers and every other counter are unchanged. Off (the default) reads "        \
      "nothing, costs nothing and writes no witness counter. Only the walk reads; the SSN and "   \
      "IPQP tiers take no reading. The reading is detail::stationarity_witness_reading "          \
      "(detail/qp/walk/stationarity_witness.h).")                                             \
    X(2, converged_refinement, false, false, r_any(), "0.2.0",                                    \
      "Exact face steps (walk-degen): every walk EQP solve converges its mu-free refinement "     \
      "(the proximal target with dual_regularization backed out, primal_regularization kept, "    \
      "no extra factorization) instead of taking one step, so the step meets its own working "    \
      "rows to the refinement floor rather than to dual_regularization * |lambda|. Off (the "     \
      "default) is the one-step refinement, converged only from a release re-admission on: the "  \
      "production walk. Inert when dual_regularization is 0. Set, the walk also arms the "        \
      "dead-end row certificate, the verified probe, the ascent saddle ride / refusal, the rate " \
      "rule and the row-accuracy cap (walk_engine.h, Degeneracy), and writes the six counters "   \
      "it owns (qp.dead_end_farkas_certificates, qp.dead_end_uncertified_violations, "            \
      "qp.probe_unverified_restores, qp.ascent_saddle_rides, qp.ascent_refusals, "                \
      "qp.row_accuracy_polish_opens). MEASURED (docs/notes/2026-12-walk-degenerate-faces.md): "   \
      "together with qp.strict_row_certificate, more correct QP optima and fewer false ones "     \
      "against independent oracles, but three TRAIN NLP cells the default solves are lost and "   \
      "large QPs cost about 1.5-2x; hence off.")                                                   \
    X(3, strict_row_certificate, false, false, r_any(), "0.2.0",                                  \
      "The strict row certificate (walk-degen): kOptimal's row contract reads a working "         \
      "inequality row on BOTH sides when its multiplier carries stationarity (lambda_j * "        \
      "max|a_j| above optimality_tol times the stationarity scale, so that zeroing it would "     \
      "break the KKT-point test), because a priced row the point is not on is a "                 \
      "complementarity error the one-sided reading cannot see; and a contract still past 1x "     \
      "once the gray returns are spent is not certified: the terminal certificate is still "      \
      "read and the answer returns kInexact with reason row_gray, so the caller's acceptance "    \
      "rule decides. The diagnostics counter optimal_row_gray_exits counts that exit either "     \
      "way. Off (the default) is the one-sided reading and the gray certificate: the "           \
      "production walk. Owns no counter.")                                                         \
    X(26, restore_face_before_pricing, false, false, r_any(), "0.2.1",                             \
      "The face restored before pricing (v0.2.1): at a KKT point of the working set whose "       \
      "working rows miss feasibility_tol x their row scale (the dual-regularization bias "        \
      "mu*lambda), the walk re-solves the face mu-free (adopted only if every row and bound "     \
      "holds) before it prices a release, so a release is never decided off the face and the "    \
      "next direction is not dominated by the correction of that residual. Off (the default): "   \
      "the walk prices at the regularized point. Owns no counter (the re-solves count in "        \
      "terminal_mu_refines / terminal_mu_refine_rescues).")
#define HVEN_EXPERIMENTAL_SQP_OPTIONS(X)                                                           \
    X(4, restoration_slack_reset, false, false, r_any(), "0.2.0",                                 \
      "EXPERIMENTAL — the ruling on the data in docs/notes/2026-12-restoration-speed.md "          \
      "section 5 is pending. "                                                                     \
      "Judge a restoration trial refused by the phase funnel's ceiling again with its slacks at " \
      "their closed form. The restoration phase's slack reset (2026-12 restoration speed). "      \
      "True: a trial of the restoration sub-solve that the phase funnel refuses for its "         \
      "ceiling (Eq. (8): the wrapper's own rows left violated by the linearization error of the " \
      "rows the step moved) is judged once more with its slack block set to the closed form "     \
      "for its x (`RestorationModel::reset_slacks`), where those rows hold and the phase "        \
      "objective is the parent's l1 violation; it is taken only if that violation falls. The "    \
      "ceiling is an absolute width, so without the reset a phase restoring a violation of "      \
      "1e4..1e6 is held to steps whose curved rows move under ~100 units. One more values "       \
      "evaluation per such trial. False (the default, pending a ruling on the data in "           \
      "docs/notes/2026-12-restoration-speed.md section 5): the refusal stands.")                  \
    X(5, restoration_proximity, 0.0, 0.0, r_ge(0.0), "0.2.0",                                     \
      "EXPERIMENTAL — no calibrated value with a win. "                                            \
      "Restoration proximity weight zeta on 1/2 zeta ||D (x - x_k)||^2. 0 is off. The "           \
      "coefficient on the `1/2 zeta ||D (x - x_k)||^2` term in the restoration phase's "          \
      "feasibility wrapper objective, `D = diag(d_i)`, `d_i = min(1, 1/|x_{k,i}|)`, `x_k` the "   \
      "requesting iterate. It prices distance from the point that asked for the phase, which "    \
      "the violation-only objective does not. Default 0 = off. At 0 the term is branched out "    \
      "of `eval_f`, `eval_grad` and `eval_hess` (not added as zeros), so the objective, the "     \
      "gradient and the Hessian's sparsity pattern are the violation-only ones. At `zeta > 0` "   \
      "the phase can no longer certify infeasibility for free: "                                 \
      "`SqpResult::infeasibility_certified` is set only when the explicitly computed "            \
      "`||J^T lambda - z_sub||_inf <= common.optimality_tol`, so a phase that moved does not "    \
      "certify. Uncalibrated: no value is recommended. `set` refuses a negative, NaN or "         \
      "non-finite value; `validate()` refuses a value > 0 with `hessian_mode == kLbfgsDamped` "   \
      "(the exact zeta D^2 term has no quasi-Newton split). Not a curvature source "              \
      "(docs/counters.md): the `zeta D^2` block is the term's own exact second derivative.")     \
    X(6, row_scaling_power_of_two, false, false, r_any(), "0.2.0",                                \
      "Round each row factor to the nearest power of two after the clamp. Read when the row "     \
      "layer runs.")                                                                               \
    X(19, trust_region_reset, false, false, r_any(), "0.2.1",                                      \
      "EXPERIMENTAL -- the default is pending a ruling on the evidence. True: every major "        \
      "iteration starts with a trust-region radius of at least Delta0 = max(trust_region_min, "    \
      "0.1 * trust_region_initial) (+inf read as trust_region_max), the radius a restoration "     \
      "already resumes at: after an accepted step the radius is max(Delta, Delta0), the growth "   \
      "rule applied first, and a warm-started radius is raised to Delta0 too. This is the "        \
      "start-of-iteration reset of Fletcher-Leyffer-Toint 2002 (Fig. 2, 'initialize rho >= "       \
      "rho0') and of Kiessling-Leyffer-Vanaret (Algorithm 3), on which their convergence proofs "  \
      "rely (FLT02 Theorem 7). Rejections still shrink the radius within an iteration (below the "  \
      "rejected step's norm under sqp.trust_region_shrink_to_step), and the "    \
      "floor still requests restoration. The restoration sub-solve runs under the key too, its "    \
      "Delta0 read off its own initial radius (the larger of the radius at entry and Delta0). False " \
      "(the default): an accepted step carries its radius on, however small.")                   \
    X(22, trust_region_shrink_to_step, false, false, r_any(), "0.2.1",                             \
      "EXPERIMENTAL -- the default is pending a ruling on the evidence. True: a rejected trial "   \
      "shrinks the trust-region radius to half of min(Delta, ||d||inf), d the subproblem step "    \
      "the trial was built from (the original step when a second-order correction was tried), "    \
      "and the non-finite step rollback shrinks the radius of the step it undoes the same way; "   \
      "the radius floor is tested on that value. This is the rejection rule of "                   \
      "Kiessling-Leyffer-Vanaret (Sec. 2.3.1, 'a value smaller than min(Delta, ||d||)'): a "       \
      "radius that did not bind the rejected step is cut below the step, so the next subproblem "  \
      "differs from the rejected one. The QP-failure retry's shrink rung is unchanged (a failed "  \
      "answer is no step). False (the default): a rejection halves Delta whether or not the step " \
      "was bound by it.")
#define HVEN_EXPERIMENTAL_IPM_OPTIONS(X) /* empty at v0.2.0 */
#define HVEN_EXPERIMENTAL_REMOVED_OPTIONS(X) /* empty at v0.2.0 */

#if defined(HVEN_TESTING)
// TEST-ONLY ROWS (docs/testing.md, "the registry probe"): compiled only into the HVEN_TESTING
// recompile of the library, never into a production object. `test.probe` proves an addition
// moves nothing stable; the other rows describe a LATER release (a flipped default, a retype, a
// removal) so the refusal paths and the old-object rule are reachable before any key exists.
#define HVEN_DETAIL_EXPERIMENTAL_TEST_KEYS(X)                                                      \
    X(TestProbe,      4294967295u, "test.probe",          bool)                                    \
    X(ProbeDefault,   4294967280u, "test.probe_default",  bool)                                    \
    X(ProbeRetypedV2, 4294967282u, "test.probe_retyped",  double)                                  \
    X(ProbeInteger,   4294967284u, "test.probe_integer",  Index)                                   \
    X(QpProbe,        4294967286u, "qp.test_probe",       bool)                                    \
    X(QpProbeCounting, 4294967288u, "qp.test_probe_counting", bool)
// The QP-layer probe: a QP-dump-recorded key whose default (true) differs from its absent value
// (false), so a dump that predates it is seen to read `absent`, not the default.
// `qp.test_probe_counting` (default false) owns the QP-layer probe counter, so no default solve
// of the testing build writes a test-only counter row.
#define HVEN_DETAIL_EXPERIMENTAL_TEST_QP_OPTIONS(X)                                                \
    X(4294967286u, test_probe, true, false, r_any(), "0.2.1",                                      \
      "A QP-layer key whose default a later release flipped to true (tests only).")                \
    X(4294967288u, test_probe_counting, false, false, r_any(), "0.2.1",                            \
      "A QP-layer key that switches the QP probe counter on (tests only).")
#define HVEN_DETAIL_EXPERIMENTAL_TEST_OPTIONS(X)                                                   \
    X(4294967295u, probe, false, false, r_any(), "0.2.0", "The registry probe (tests only).")      \
    X(4294967280u, probe_default, true, false, r_any(), "0.2.1",                                   \
      "A key whose default a later release flipped to true (tests only).")                         \
    X(4294967282u, probe_retyped, 0.0, kNoAbsent, r_ge(0.0), "0.2.1",                              \
      "The double successor of a retyped bool key (tests only).")                                  \
    X(4294967284u, probe_integer, 1, 1, r_ge(1.0), "0.2.1", "An integer key (tests only).")
#define HVEN_DETAIL_EXPERIMENTAL_TEST_REMOVED(X)                                                   \
    X(4294967281u, ProbeRetyped, "test.probe_retyped", kRetyped, "0.2.1", "double (id 4294967282)") \
    X(4294967283u, ProbeRemoved, "test.probe_removed", kRemoved, "0.2.1",                          \
      "removed; the solver always does this")                                                      \
    X(4294967287u, QpProbeRemoved, "qp.test_probe_removed", kRemoved, "0.2.1",                     \
      "removed; the walk always does this")
#else
#define HVEN_DETAIL_EXPERIMENTAL_TEST_KEYS(X)
#define HVEN_DETAIL_EXPERIMENTAL_TEST_OPTIONS(X)
#define HVEN_DETAIL_EXPERIMENTAL_TEST_QP_OPTIONS(X)
#define HVEN_DETAIL_EXPERIMENTAL_TEST_REMOVED(X)
#endif
// clang-format on

namespace hven::detail {

/// The `absent` column's "no value reproduces the old behaviour" token.
struct NoAbsent {};
inline constexpr NoAbsent kNoAbsent{};

/// A tombstone's kind.
enum class ExperimentalTombstoneKind : std::uint8_t { kRemoved, kGraduated, kRetyped };

/// The C++ value type of the live key with id `Id`, read off the key list.
template <std::uint32_t Id> struct ExperimentalKeyValueType;
#define HVEN_DETAIL_EXPERIMENTAL_VALUE_TYPE(T, i, n, Ty)                                           \
    template <> struct ExperimentalKeyValueType<i> {                                               \
        using type = Ty;                                                                           \
    };
HVEN_EXPERIMENTAL_OPTION_KEYS(HVEN_DETAIL_EXPERIMENTAL_VALUE_TYPE)
HVEN_DETAIL_EXPERIMENTAL_TEST_KEYS(HVEN_DETAIL_EXPERIMENTAL_VALUE_TYPE)
#undef HVEN_DETAIL_EXPERIMENTAL_VALUE_TYPE

/// One resolved member per metadata row, default-initialized to the row's default.
#define HVEN_DETAIL_EXPERIMENTAL_MEMBER(i, m, def, absent, range, since, doc)                      \
    typename ExperimentalKeyValueType<i>::type m = def;

} // namespace hven::detail
