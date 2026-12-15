// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief The stationarity-witness READING (M8 QPC-S): a non-enforcing read of the walk's exported
///        kOptimal point, counted in the `qp.witness_*` experimental counters and nothing else.
///
/// WHAT IT ASKS. At an exported point (x, lambda_e, lambda_i, z), at every kOptimal exit of the
/// walk (m8 enforces no data half), is there a multiplier vector under which EVERY free column's
/// stationarity equation holds at tau times its own scale, beyond the evaluation rounding of the
/// multipliers it is evaluated with? It never changes a verdict, a point or a counter other than
/// the `qp.witness_*` experimental counters (owned by the key `qp.stationarity_witness_reading`).
///
/// THE EXIT DATA-HALF READING (AMENDMENT-QPCS-M8 section 3). Every reading that does not end in
/// a contract error, whatever its tier, also reads the certificate's data half
/// (certificate_reading / certificate_data_half_holds, under the reading's feasibility_tol and
/// optimality_tol) on the EXPORTED point and multipliers: `exit_data_half_refusal`, counted in
/// `witness_exit_data_half_refusals`. It is distinct from `data_half_refusal`, which reads the data
/// half on the WITNESS's (lambda*, z*) in the exact and floor tiers. It is not a tier and not a
/// term of `clean`; identity: witness_exit_data_half_refusals <= witness_reads -
/// witness_contract_errors.
///
/// THE READING R(lambda), on any multiplier pair, for free column i:
///   r = Hx + g + Ae'le + Ai'li;   m_i = (|H||x|)_i + |g_i| + mA_i, mA = |Ae|'|le| + |Ai|'|li|;
///   c_i = the nonzero count certificate_reading uses;   t_i = max(|g_i|, |(Hx)_i|, |atl_i|);
///   e_i = max(0, |r_i| - c_i u m_i);   rho_i = e_i / (tau t_i), 0/0 = 0, e > 0 over t = 0 = +inf.
/// tau = kCertificateGateStationarityFactor * optimality_tol (10 otol); rho = max_i rho_i.
///
/// THE CLAIM A PASS MAKES (settler C601 A2; "floor-free" is NOT the name). An exact pass exhibits
/// a representable lambda* whose from-scratch residual meets every free column at tau t*_i BEYOND
/// THE EVALUATION ROUNDING c_i u m*_i OF THE WITNESS'S OWN MULTIPLIERS; the floor pass adds the
/// column-local allowance kappa_w u mA*_i (kappa_w = 100). It is a stationarity statement only.
/// `rounding_excused` and `magnitude_dependent` separate the passes that hold only through that
/// allowance from residual-dominated ones.
///
/// EVERY CANDIDATE IS CHECKED FROM SCRATCH on (x, lambda*): t*, m*, r* are the candidate's own,
/// never r + B dlambda and never t(lambda^) (the stale-scale door, mutation M13/M13b). The check
/// runs over the COMPONENT C, not over the originally failing columns F (A3): a free column
/// outside C touches no row of U and passed the column-local test at lambda^, so C is the whole
/// check.
///
/// THE SEARCH. The candidates, in fixed order, stopping at the first exact one: lambda^;
/// snap(lambda^) (only when the snap zeroes a row); null (lambda*_U = 0); the stage-1 iterates
/// k = 0, 1, 2; the stage-2 iterates k = 0, 1, 2. Every least-squares iterate is READ THROUGH the
/// snap: the candidate is snap(iterate). Each stage is one dense quasi-definite factorization
/// through `hven::linear::DenseSymmetricFactor` pinned to one thread, and two refinement steps
/// toward the unregularized weighted least squares on the same factor. Soundness never depends on
/// solve accuracy or on the snap: a candidate only ever generates a verdict by the from-scratch
/// check of the vector it IS (the snapped one).
///
/// THE ROW SNAP (settler C621, replacing A5's drop). The REMOVABLE rows of U read as exactly 0.0,
/// so the tier never rests on whether a least-squares cancellation happened to round to 0.0 (it
/// does not under FMA contraction). The removable set S is the set reached by: S_0 = {u in U :
/// lambda_u != 0}; repeat S <- {u in S : for every stored nonzero a_uk with T_k(S) > 0,
/// |a_uk lambda_u| <= kappa_z u T_k(S)} until it stops changing, where T_k(S) = max(|g_k|,
/// |(Hx)_k|, max over rows v NOT in S of |a_vk lambda_v|) and kappa_z =
/// kCertificateGateRoundingZeroFactor (100, the gate's own rounding-zero factor). What the rule
/// guarantees, and no more: at every column a row of S touches with T_k(S) > 0, its term is at
/// most kappa_z u T_k(S). A column with T_k(S) = 0 (every term on it is in S) imposes no test, so
/// rows that only balance EACH OTHER on such columns are removable whatever their size, O(1)
/// included; they are not "noise", and zeroing them together leaves those columns at exactly 0.
/// Each pass removes every violator at once, so S does not depend on row order; it is NOT the
/// largest set with the property (a different start could keep more rows). T only grows as S
/// shrinks, so it ends within |U| + 1 passes. Since T_k(S) <= m*_k, zeroing S moves column k's
/// residual by at most deg_S(k) kappa_z u T_k(S) (deg_S(k) the rows of S on k), and a column every
/// term of which is in S is left at exactly 0. That move can exceed the column's own evaluation
/// allowance c_k u m*_k when several rows of S share it, so reading an iterate THROUGH the snap can
/// discard an unsnapped iterate that would itself have passed (a completeness cost, registered: a
/// summed-share rule sum over S of |a_uk lambda_u| <= kappa_z u T_k is the follow-up candidate).
/// A snapped candidate is checked from scratch like any other, so a multiplier no passing vector
/// can do without is never zeroed into a pass.
///
/// THE BOUND SIGN FLIP reads each side's z with the share of removable rows removed: on a
/// touched pinned column, wrong = sign * z_k - c_k u m_k - nu_k, nu_k = sum over rows u of S at
/// that side's multipliers of |a_uk lambda_u|, against otol t_k. A sign that only removable rows
/// put on z is not counted on either side.
///
/// THE TIER PARTITION (exactly one per read verdict): column_local, exact, floor, component_only
/// (k4/k8/k16/kinf), rowless refusal, refusal, size skip, numerical skip, plus contract error.
/// A skip is never a pass. Exact vs floor is a rounding-level sub-classification of PASS (whether
/// the winning residual sits within c u m* or within c u m* + kappa_w u mA*): on a self-relative
/// column it can differ between builds and platforms, so only their sum is asserted across them.
///
/// THE U = EMPTY FLOOR PASS IS UNREACHABLE FROM THE ENGINE. With no working row in the component
/// the only candidate is lambda^ itself, which failed by construction, and the local allowance
/// kappa_w u mA* is 0 (mA* = 0), so a floor pass over an empty U cannot occur: such a read is a
/// rowless refusal. (The code path is exercised by direct fixtures only.)
///
/// TOLERANCE. A non-finite or non-positive optimality_tol is a contract error
/// (std::invalid_argument), never a verdict; failing tests are written !(ratio <= 1) so a NaN
/// cannot read as a pass. Exceptions other than a backend failure (hven::BackendError, a numerical
/// skip) are contract errors.

#include <cstdint>

#include <hven/core/experimental_counters.h>
#include <hven/core/solver_counters.h>
#include <hven/core/types.h>
#include <hven/detail/core/experimental_counter_registry.h>
#include <hven/detail/qp/qp_problem.h>
#include <hven/detail/qp/working_set.h>
#include <hven/qp/qp_types.h>

namespace hven::detail {

/// The constants frozen by the v3 delta (section 5) before any bar-corpus read.
inline constexpr double kWitnessFloorFactor = 100.0; ///< kappa_w: the local-floor allowance
inline constexpr double kWitnessDelta = 1e-8;        ///< the quasi-definite regularization
inline constexpr int kWitnessRefinementSteps = 2;    ///< steps after the first solve, per stage
inline constexpr Index kWitnessMaxDimension = 1500;  ///< max N = |C| + |U|
inline constexpr double kWitnessZeroMagnitudeWeight = 9007199254740992.0; ///< 2^53
/// kappa_z: the row snap's rounding-zero factor (the gate's kCertificateGateRoundingZeroFactor).
inline constexpr double kWitnessSnapFactor = 100.0;

/// Which tier a read verdict landed in.
enum class WitnessTier {
    kColumnLocal,   ///< rho(lambda^) <= 1: the exported multipliers already pass; no search
    kExact,         ///< a candidate has rho <= 1
    kFloor,         ///< best candidate has rho_loc <= 1 (local allowance)
    kComponentOnly, ///< some candidate has rho_comp <= 1: diagnostic, never a pass
    kRowless,       ///< refusal, a failing column of the best candidate touches no row of U
    kRefusal,       ///< every other refusal
    kSizeSkip,      ///< |C| + |U| > kWitnessMaxDimension
    kNumericalSkip, ///< non-finite input/iterate, or a failed factorization or solve
    kContractError, ///< std::invalid_argument / std::logic_error inside the reading
};

/// @brief The outcome of one reading. Pure data; every field is the reading's own.
struct StationarityWitnessReading {
    WitnessTier tier = WitnessTier::kNumericalSkip;
    /// The component-only bucket: 0 (1e2,1e4], 1 (1e4,1e8], 2 (1e8,1e16], 3 above or unbounded;
    /// -1 outside the component-only tier.
    int bucket = -1;

    // --- witness readings (exact and floor tiers only) ---
    bool sign_refusal = false;      ///< dual_signs_hold fails on (lambda*_i, z*)
    bool bound_sign_flip = false;   ///< a touched pinned column wrong-signed under z*, not under z^
    bool data_half_refusal = false; ///< the data half fails on (x, lambda*, z*)
    bool rounding_excused = false;  ///< some column of C has |r*_i| > tau t*_i
    bool magnitude_dependent = false; ///< the pass fails with min(m*, m^) in the allowance
    bool clean = false;               ///< pass tier, and all three readings clean

    // --- the exit data-half reading (AMENDMENT-QPCS-M8 section 3; every tier but kContractError)
    /// The certificate's data half fails on the EXPORTED (x, lambda_e, lambda_i, z) -- not on the
    /// witness's (lambda*, z*), which `data_half_refusal` reads -- under the reading's own
    /// feasibility_tol and optimality_tol. Non-enforcing (m8 enforces no data half). NOT a tier
    /// and NOT a term of `clean`: a reading can be clean and carry it. A non-finite exported
    /// vector reads as a refusal.
    bool exit_data_half_refusal = false;

    // --- scale-floor readings (every certified exit the reading got to) ---
    bool scale_floor_binds = false;
    bool scale_relative_stationarity_refusal = false;
    bool scale_relative_sign_refusal = false;
    bool scale_relative_witnessed = false;

    // --- cost ---
    Index factorizations = 0;
    Index factorization_work = 0; ///< sum of ceil(N^3 / 3)

    // --- evidence a fixture or the offline replay compares ---
    double rho_hat = 0.0; ///< max over free columns at the exported multipliers
    double rho = 0.0;     ///< over C at the winning (or best) candidate; = rho_hat for column-local
    Index failing_columns = 0;   ///< |F|
    Index component_columns = 0; ///< |C|
    Index component_rows = 0;    ///< |U|
    /// 0 lambda^, 1 snap(lambda^), 2 null, 3..5 stage 1, 6..8 stage 2 (each read through the
    /// snap); -1 none.
    int winning_candidate = -1;
    /// Rows of U the snap zeroed in the winning (or best) candidate. NOT build-invariant: a row an
    /// exact cancellation leaves at 0.0 in one arithmetic and at ~1e-37 under FMA contraction is
    /// zeroed (and counted) only in the second, with the same candidate vector; it differed between
    /// the production build and the offline reference on 20 of 1,116 corpus dumps. Reported, never
    /// asserted across builds.
    Index snapped_rows = 0;
    int factor_threads = 0; ///< threads() of the DenseSymmetricFactor the search used

    /// lambda* and z* of the winning (or best) candidate; the exported ones for tiers with no
    /// search. Empty when the reading ended before it had any.
    Vec lambda_e, lambda_i, z;
};

/// @brief Reads the exported point. Never modifies its inputs; allocates freely; throws nothing
///        derived from std::exception (it is caught inside and counted as a skip or a contract
///        error).
/// @param qp,ws,x,lambda_e,lambda_i,z The walk's exported point and working set.
/// @param opts The effective options the certificate ran under (optimality_tol,
///             feasibility_tol).
StationarityWitnessReading stationarity_witness_reading(const QpProblem &qp, const WorkingSet &ws,
                                                        const Vec &x, const Vec &lambda_e,
                                                        const Vec &lambda_i, const Vec &z,
                                                        const QpOptions &opts);

/// @brief Folds one reading into the `qp.witness_*` experimental counters of @p s (everything
///        except `qp.witness_reads`, which the call site increments independently of the tiers).
///        The caller has activated @p s with `qp.stationarity_witness_reading` on.
void fold_witness_reading(ExperimentalCounters &s, const StationarityWitnessReading &r);

/// @brief S_rel = max(||Hx||inf, ||g||inf, ||Ae'le||inf, ||Ai'li||inf): no 1 in it, NaN-sticky
///        (the scale-floor readings' relative-only scale; the enforcing round's S4 reads the
///        same quantity).
double stationarity_relative_scale(const QpProblem &qp, const Vec &x, const Vec &lambda_e,
                                   const Vec &lambda_i);

} // namespace hven::detail
