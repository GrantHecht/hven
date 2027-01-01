// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// Sparse symmetric-indefinite factor/solve: the analyze / factorize / solve
// lifecycle over a backend factorization session (MKL Pardiso on Linux and
// Windows; Apple Accelerate on macOS, landing separately). This is the
// workhorse of hven's linear-algebra layer -- the KKT oracle every engine
// above it drives -- and its semantics are set by the frozen interface
// contract, not by what any one backend finds convenient.
//
// Three properties shape everything below.
//
// 1. EVIDENCE, NOT VERDICTS. A factorization reports what the backend
//    actually observed (inertia counts, whether the zero class was derived
//    rather than measured, how many pivots were perturbed, how many
//    refinement steps ran). It never decides "singular" or "wrong inertia"
//    -- the drivers own those verdicts. Absent evidence is reported absent
//    (std::optional), never zero-filled into a plausible-looking number.
//
// 2. MISUSE THROWS, NUMERICS RETURN. Calling out of order, handing in a
//    matrix whose sparsity pattern is not the analyzed one, or a size
//    mismatch is a caller bug and throws with a formatted message. A
//    backend that factorizes and reports trouble is a numeric outcome and
//    comes back in FactorizeOutcome.
//
// 3. THE SYMBOLIC IS PRECIOUS. analyze() is the expensive step; factorize()
//    never re-runs it, and the counters make that observable rather than
//    merely claimed.
//
// The matrix convention throughout is the UPPER TRIANGLE of a symmetric
// matrix in compressed row-major CSR (hven::SpMatRM), with every diagonal
// entry present in the sparsity pattern even where its value is zero.
// analyze() validates all of that at the boundary.

#include <array>
#include <concepts>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <type_traits>

#include <hven/core/types.h>
#include <hven/linear/dense_policy.h>

namespace hven::linear {

namespace detail {

// The backend factorization session (Pardiso's phase-driven handle on MKL
// platforms; Accelerate's symbolic/numeric factorization pair on Apple).
// Deliberately incomplete here: no backend type reaches this header, so
// consumers never need MKL's or Accelerate's headers on their include path.
// The name is backend-NEUTRAL on purpose: exactly one concrete definition of
// this type is ever compiled into a given build (src/linear/ picks the
// platform's implementation the same way DenseSymmetricFactor's backend split
// does), so both backends' session headers define a class with this exact
// name rather than a backend-qualified one that would leak here.
class FactorSession;

// The dense arm's session (detail/linear/dense_session.h): a column-major
// LAPACK Bunch-Kaufman factorization of the densified matrix. Incomplete here
// for the same reason as FactorSession.
class DenseSession;
struct DenseShift;

// Eigen binds a vector to a matrix Ref and a matrix to a vector Ref, so a
// pair of solve(vector) / solve(matrix) overloads spelled purely in terms of
// Ref parameters is ambiguous for BOTH call shapes. This concept splits them
// by compile-time column count instead: the single-RHS entry point is a
// template constrained on it (an exact match, so it wins for vector-shaped
// arguments), and the multi-RHS entry point stays a plain overload.
//
// Spelled over MatrixBase rather than DenseBase so the concept means what
// its name says: a matrix expression with one column. An array expression
// (Eigen::ArrayXd and friends) is excluded by this constraint but is NOT
// rejected by the class -- it binds the multi-RHS overload via Ref
// conversion and solves as a one-column right-hand side, which is benign
// (a solve has no array-vs-matrix semantic ambiguity, and mis-shaped
// inputs still hit this class's own size validation).
template <class T>
concept VectorShaped =
    std::derived_from<std::remove_cvref_t<T>, Eigen::MatrixBase<std::remove_cvref_t<T>>> &&
    (std::remove_cvref_t<T>::ColsAtCompileTime == 1);

} // namespace detail

// Which decomposition the engine asks the backend for: kLdlt, the symmetric
// indefinite LDL^T, is the one both backends implement. A value outside the
// enumeration throws std::logic_error at construction.
enum class Decomposition { kLdlt };

// What a factorization observed about the matrix's inertia, and how much of
// that observation is real.
//
// The counts are only meaningful when `state == kObserved`. The zero class is
// backend-dependent: MKL Pardiso reports the positive and negative counts and
// nothing else, so the zero count is DERIVED as dim - positive - negative and
// flagged with `zero_is_derived = true`; Accelerate reports all three
// natively. A backend whose inertia query ran and failed reports
// `kQueryFailed` with the counts left invalid -- distinguishable by
// construction from "there is genuinely a zero class", which is the
// distinction the drivers' regularization policy turns on.
struct InertiaEvidence {
    enum class State {
        kObserved,    // the counts below are valid
        kQueryFailed, // the query ran and failed -- counts are INVALID
        kUnavailable  // this backend / factor kind cannot report inertia
    };

    State state = State::kUnavailable;
    Index positive = -1;
    Index negative = -1;
    Index zero = -1;

    // True when zero was computed as dim - positive - negative rather than
    // reported by the backend (MKL Pardiso), so a consumer can tell a
    // measured zero class from an inferred one.
    bool zero_is_derived = false;

    // How many pivots the backend perturbed to get through the
    // factorization. Backend-qualified and OPTIONAL: present with Pardiso's
    // semantics on MKL, absent on Accelerate, which has no such counter.
    // Absence is the honest state and is never filled with a zero -- a zero
    // here means "the backend counted, and the answer was none".
    std::optional<Index> perturbed_pivots;

    // DenseSingularPolicy::kReport only: the dense arm's detector found this
    // factorization singular to working precision, or (on a kBackendError
    // outcome with backend_code kDenseSingular) exactly singular. False
    // everywhere else.
    bool numerically_singular = false;
};

// What a factorization reports about its own size and cost. Per-backend
// semantics are STRUCTURALLY different, not merely differently named or
// scaled -- MKL Pardiso reports an entry COUNT and (opt-in) a cost
// estimate; Accelerate reports a BYTE size and no cost estimate at all --
// so no field here is ever populated with more than one backend's meaning,
// and a backend with no real observable for a field leaves it
// std::nullopt. Same evidence-honesty discipline InertiaEvidence follows:
// absent is never zero-filled into a plausible-looking number.
//
// Lives on FactorizeOutcome, alongside InertiaEvidence, because both are
// read at the SAME point in the lifecycle -- right after a successful
// numeric factorization -- and neither exists yet on a path where no
// backend factorize() has run. A solve does not refresh this evidence: it
// describes the factorization solves run against, not the solve itself.
struct FactorEvidence {
    // MKL Pardiso only: the number of nonzero entries in the LDLT factor
    // (iparm[17]). ALWAYS collected after a successful MKL factorization --
    // no Options field gates this one, because Intel documents no cost for
    // requesting it and pardisoinit's own default already requests it (see
    // this field's fuller treatment in pardiso_session.cpp). std::nullopt
    // on Accelerate, which reports a byte size instead (below), never an
    // entry count.
    std::optional<Index> factor_nonzeros;

    // MKL Pardiso only: the estimated factorization cost in Mflops
    // (iparm[18]), REPORTED only when Options::collect_factor_mflops
    // requested the report -- see that option's own doc comment for the
    // reporting-only distinction (the option controls whether hven asks
    // for and returns this value, not whether the backend performs the
    // underlying counting work). std::nullopt on Accelerate (no
    // equivalent estimate exists) and std::nullopt on MKL too when the
    // option is off.
    std::optional<Index> factor_mflops;

    // Accelerate only: the symbolic factorization's own reported factor
    // size, in BYTES. ALWAYS collected after a successful Accelerate
    // factorization -- Accelerate computes this value as part of the
    // symbolic factorization regardless of any hven option, so there is
    // nothing to gate. A structurally different quantity from
    // factor_nonzeros above -- a byte size, not an entry count -- so it is
    // never folded into that field under a shared name. std::nullopt on
    // MKL. Accelerate reports no factorization-cost estimate at all, so
    // there is no Accelerate counterpart to factor_mflops, not even an
    // absent one -- the frozen contract's ABSENT-never-zero rule applies to
    // a field that could exist and currently does not report, not to a
    // field the backend has no concept of whatsoever.
    std::optional<Index> factor_size_bytes;

    // Dense arm only: n(n+1)/2, the number of entries of L and D the dense
    // session stores. Computed from the dimension, not reported by a backend.
    // std::nullopt on every factorization the platform session took.
    std::optional<Index> dense_factor_entries;
};

// Which session produced a FactorizeOutcome's numerics, evidence and status:
// kSparse for the platform session (Pardiso or Accelerate), including every
// dense-arm fallback; kDense for a factorization the dense arm took.
enum class FactorArm { kSparse, kDense };

// FactorizeOutcome::backend_code when a dense-arm fallback could not analyze
// the fresh platform session it forks (its symbolic phase failed): the
// platform's own code survives only in the message hven discards there.
// INT_MIN, a value neither backend returns as a status.
inline constexpr int kDenseFallbackAnalyzeFailed = std::numeric_limits<int>::min();

// FactorizeOutcome::backend_code under DenseSingularPolicy::kReport when the
// dense arm found the matrix exactly singular: no numerics, arm kDense,
// InertiaEvidence::numerically_singular set. INT_MIN + 2, a value neither
// backend returns as a status: NOT INT_MIN + 1, which is Accelerate's
// SparseStatusReleased (-INT_MAX), a hard error (symmetric_factor_accelerate.cpp
// static_asserts the separation).
inline constexpr int kDenseSingular = std::numeric_limits<int>::min() + 2;

// INT_MIN + 3 is the backend_code of a matrix refused because it has a NaN or an
// infinite entry: no backend was called, no numerics (kNonFiniteValues,
// detail/linear/non_finite_values.h).
//
// These two codes are refusals of the NUMBERS, not failures of a backend: another
// matrix on the same pattern may well be factorized.

// The result of one numeric factorization. A backend error is reported here,
// not thrown: the caller decides whether a failed factorization is fatal or
// just means "regularize and try again".
struct FactorizeOutcome {
    // kBackendError: no usable factorization. backend_code says why; with
    // kDenseSingular and INT_MIN + 3 it is the numbers that were refused.
    enum class Status { kOk, kBackendError };

    Status status = Status::kBackendError;

    // The raw backend error code, 0 when status is kOk. Raw on purpose: it is
    // the only thing that survives a bug report intact.
    int backend_code = 0;

    // Evidence from this factorization. kQueryFailed here is NOT by itself a
    // factorize failure -- status carries that.
    InertiaEvidence inertia;

    // Factor-size and factor-cost evidence from this SAME factorization --
    // see FactorEvidence's own doc comment for why it lives here rather
    // than on SolveInfo. Default-constructed (every field absent) on a
    // kBackendError outcome, exactly like inertia.
    FactorEvidence factor;

    // The session that produced this outcome. See FactorArm.
    FactorArm arm = FactorArm::kSparse;
};

// What a solve reports about itself. Populated where the backend reports it;
// absent otherwise.
struct SolveInfo {
    // Iterative-refinement steps the backend actually performed.
    std::optional<Index> refinement_steps;
};

class Factorization;

// The sparse symmetric factor/solve engine.
//
// LIFECYCLE. analyze(A) runs the symbolic analysis and captures A's pattern
// hash as this instance's structural key. factorize(A) runs the numeric
// factorization into that existing symbolic -- it verifies the pattern hash,
// never analyzes a new pattern, and performs an analysis only when one is
// owed (after analyze() of a non-finite matrix, or on MKL after another thread
// count or a solve on fewer threads), so a value update on a fixed pattern
// normally costs one numeric factorization. The dense arm's sparse fallback
// also analyzes inside factorize() where it has no analysis to reuse.
// solve()/solve_partial() run
// against the current factorization, unlimited times, freely interleaved with
// other instances' work.
//
// SHARING. share() hands out a co-owning, read-only handle on the CURRENT
// factorization. It does not empty this engine and does not copy anything:
// the handle and this engine drive the same backend session. Staleness is
// detected rather than prevented, via the session id and the epoch -- see
// session_id(), epoch(), share(), and adopt() below.
//
// IDENTITY. One set of numerics is named by the TRIPLE (pattern_hash,
// session_id, epoch), and it takes all three. The pattern hash says which
// structure was factorized; the session id says which backend session
// produced the numbers; the epoch says which of that session's successive
// factorizations they came from. Two of the three are not enough: analyze()
// FORKS -- it starts a fresh session while any outstanding handle keeps the
// old one alive and solvable, and the fresh session's epoch sequence
// CONTINUES the old one's rather than restarting it -- so both branches can
// go on committing numerics and reach the same epoch on the same pattern.
// The session ids differ, which is what keeps the two branches
// distinguishable. A consumer keying a cache or a warm start on a
// factorization must key it on the triple.
//
// THREAD SAFETY. Solves are not internally synchronized. An engine and any
// handles sharing its session are one backend session between them;
// concurrent solves across co-owners must be serialized by the caller.
class SymmetricFactor {
  public:
    // Every knob the engines actually consume. There is deliberately no raw
    // backend-parameter escape hatch: a need to reach an unlisted backend
    // parameter is a change to this surface, reviewed as such.
    struct Options {
        // Which decomposition to run.
        Decomposition decomposition = Decomposition::kLdlt;

        // Threads for this instance's backend calls. 0 leaves the backend's
        // own default alone (with MKL, the calling thread's MKL count, at most
        // the limit below). A positive value is applied at call scope and
        // undone afterward -- never by touching a process-global or
        // environment setting, which would leak into every other solver in
        // the process. Best-effort-absent on backends with no thread
        // control.
        //
        // Any count >= 0 is accepted. MKL's sparse factorization uses at most 6
        // threads, whatever the count, and the dense arm one there
        // (docs/concurrency.md, "How many threads a factorization uses").
        //
        // One analysis has one count: analyze() fixes it (for 0 from the MKL count of the
        // calling thread at that moment), and every factorization and solve on
        // that analysis is given it. A factorization on fewer threads than its
        // analysis was observed to be wrong, to crash or not to end. The count is
        // 1 where MKL's OpenMP runtime may give it fewer threads than it asks
        // for: inside a parallel region, nested regions allowed or not, and with
        // OMP_DYNAMIC on. Entering or leaving a region is another count, and the
        // next factorize() analyzes again. A solve on fewer threads than the
        // analysis spends it, so the next factorize() analyzes again too.
        //
        // The ONE option on this struct that is not frozen at construction:
        // set_threads() can move it mid-life. Every other field here is fixed
        // for the engine's lifetime and changes only by building a new
        // engine.
        int threads = 0;

        // Static pivot perturbation exponent k (Pardiso iparm[9] on MKL;
        // the zeroTolerance formula on Accelerate): a pivot too small to
        // use is replaced by one of magnitude ~10^-k relative to the
        // matrix, and counted in InertiaEvidence::perturbed_pivots.
        //
        // OPTIONAL, WITH A WRITTEN DEFAULT: std::nullopt is the DON'T-WRITE
        // state -- the optional-means-don't-write mechanic
        // accelerate_zero_tol already established on this surface --
        // while the default stays the WRITTEN value 8, so a
        // default-constructed Options produces exactly the backend writes
        // it produced before the state existed.
        //
        // Per-backend semantics:
        //   present k     MKL: writes iparm[9] = k.
        //                 Accelerate: zeroTolerance = 10^-k * eps (see
        //                 accelerate_zero_tol below for the override
        //                 that bypasses this formula entirely).
        //   std::nullopt  MKL: iparm[9] is never touched -- pardisoinit's
        //                 own value survives exactly (8 on the MKL this
        //                 was verified against; the fault-injection suite's
        //                 BackendDefaultPremise canary pins that value, so an
        //                 MKL default move fails a test rather than silently
        //                 moving behavior).
        //                 Accelerate: zeroTolerance = 1e-4 * eps, Apple's
        //                 OWN documented default (the formula above at
        //                 k = 4). That backend is configured by a struct
        //                 and has no untouched-entry mechanism -- SOME
        //                 value is always passed -- so "don't write" there
        //                 MEANS "pass the backend's documented default
        //                 value": the closest expressible act, and a value
        //                 citable from Apple's documentation rather than an
        //                 observation.
        std::optional<int> pivot_perturbation_exponent = 8;

        // Maximum iterative-refinement steps for a full solve (Pardiso
        // iparm[7] on MKL; Accelerate has no refinement mechanism at all).
        // Partial solves always run with refinement off -- see
        // solve_partial().
        //
        // OPTIONAL, WITH A WRITTEN DEFAULT, the same mechanic as
        // pivot_perturbation_exponent above: std::nullopt = don't write; the default
        // stays the WRITTEN value 0.
        //
        // Per-backend semantics:
        //   present n     MKL: writes iparm[7] = n.
        //                 Accelerate: stored only (adopt() round-trips
        //                 it); no backend act exists, and
        //                 SolveInfo::refinement_steps stays absent -- the
        //                 same store-only treatment threads already
        //                 has on that backend.
        //   std::nullopt  MKL: iparm[7] is never touched -- pardisoinit's
        //                 own cap survives (2 on the MKL this was verified
        //                 against; canary-pinned alongside iparm[9]'s
        //                 default above). Partial solves still force the
        //                 entry to 0 for the call and restore it
        //                 afterward, exactly as for a written value -- the
        //                 restore target is simply whatever the entry
        //                 held, written or inherited.
        //                 Accelerate: as the present-value row -- no
        //                 mechanism, no act.
        std::optional<int> max_refinement_steps = 0;

        // Fill-in reordering for the symbolic analysis (Pardiso iparm[1] on
        // MKL; Accelerate's own ordering-method control on the other
        // backend). DON'T-WRITE-BY-DEFAULT ON MKL: at kBackendDefault, hven
        // does not touch iparm[1] at all, so pardisoinit's own value
        // survives exactly.
        //
        // Backend-neutral mapping -- both backends support every value;
        // there is no Pardiso-only throw for this option:
        //   kBackendDefault            MKL: don't write iparm[1]
        //                              Accelerate: SparseOrderDefault
        //                              (documented by Apple as AMD for
        //                              symmetric matrices)
        //   kMinimumDegree             MKL: iparm[1] = 0
        //                              Accelerate: SparseOrderAMD
        //   kNestedDissection          MKL: iparm[1] = 2 (METIS)
        //                              Accelerate: SparseOrderMetis
        //   kParallelNestedDissection  MKL: iparm[1] = 3 (its OpenMP-
        //                              parallel variant, on the analysis's
        //                              count of threads: see threads)
        //                              Accelerate: SparseOrderMTMetis,
        //                              downgraded to SparseOrderMetis at
        //                              runtime on a host that lacks it
        //                              (macOS < 26 -- passing the
        //                              unsupported value unconditionally
        //                              raises a backend parameter error)
        //
        // MIGRATION HAZARD: a caller migrating from a seam whose Accelerate
        // default was METIS must request kNestedDissection explicitly --
        // Accelerate's OWN default is AMD, so leaving this at
        // kBackendDefault silently changes which ordering method runs, not
        // merely its cost.
        enum class Ordering {
            kBackendDefault,
            kMinimumDegree,
            kNestedDissection,
            kParallelNestedDissection
        };
        Ordering ordering = Ordering::kBackendDefault;

        // Maximum weighted matching (Pardiso iparm[12]). DON'T-WRITE-BY-
        // DEFAULT: `false` does NOT write iparm[12] = 0, it leaves the entry
        // untouched; only `true` writes iparm[12] = 1. Pardiso-only: `true`
        // THROWS std::invalid_argument at construction on the Accelerate
        // backend, which has no equivalent concept. On MKL, setting this
        // true also forces supports_partial_solve() to false for the
        // lifetime of this engine's factorizations -- see that method's own
        // doc comment: composition under active matching is unexercised at
        // scale, and the predicate's design law is conservative, never a
        // fabricated true.
        bool weighted_matching = false;

        // Matrix scaling for the numeric factorization (Pardiso iparm[10]).
        // DON'T-WRITE-BY-DEFAULT: `false` does NOT write iparm[10] = 0, it
        // leaves the entry untouched; only `true` writes iparm[10] = 1.
        //
        // REQUIRES weighted_matching == true, validated at construction.
        // This is not a recommendation -- Intel (oneMKL Developer
        // Reference, "pardiso iparm Parameter", the iparm[10] entry) states
        // a CAPABILITY condition for symmetric indefinite matrices (mtype =
        // -2, the only class this session ever builds): "The scaling can
        // also be used for symmetric indefinite matrices... when the
        // symmetric weighted matchings are applied (iparm[12] = 1)." A
        // `true` here without `weighted_matching == true` THROWS
        // std::invalid_argument naming the missing dependency, rather than
        // being silently accepted to do something Intel does not document
        // as working on this matrix type.
        //
        // Pardiso-only: `true` ALSO THROWS std::invalid_argument at
        // construction on Accelerate, independent of weighted_matching's
        // own value -- iparm[10]'s scaling is computed FROM the maximum-
        // weighted-matching permutation weighted_matching switches on, so a
        // backend with no matching concept has no scaling concept to pair
        // it with either. Accelerate's own numeric-factorization scaling
        // (inf-norm equilibration, on unconditionally, no off switch) is a
        // different mechanism entirely, not a lower-fidelity version of
        // this one.
        bool matrix_scaling = false;

        // Pivoting strategy for symmetric indefinite matrices (Pardiso
        // iparm[20]). DON'T-WRITE-BY-DEFAULT: kBackendDefault leaves
        // iparm[20] untouched -- pardisoinit's own value survives -- the
        // same shape as `ordering` above and for the identical reason: on
        // the MKL version this was written against, pardisoinit's own
        // default for this entry already equals kTwoByTwo's value, so
        // naming kTwoByTwo explicitly is how a caller PINS the choice
        // against version drift rather than a behavioral no-op.
        //
        // The four named values are EXACTLY Pardiso's own documented
        // iparm[20] codes (Intel's oneMKL Developer Reference, "pardiso
        // iparm Parameter", the iparm[20] entry) -- no others are
        // documented, so no others are exposed here:
        //   kOneByOne              iparm[20] = 0  "Apply 1x1 diagonal
        //                          pivoting during the factorization
        //                          process."
        //   kTwoByTwo              iparm[20] = 1  "Apply 1x1 and 2x2
        //                          Bunch-Kaufman pivoting during the
        //                          factorization process." (Pardiso's own
        //                          documented default.)
        //   kOneByOneNoAutoRefine  iparm[20] = 2  Same as kOneByOne,
        //                          "except that the solve step does not
        //                          automatically make iterative
        //                          refinements when perturbed pivots are
        //                          obtained."
        //   kTwoByTwoNoAutoRefine  iparm[20] = 3  Same as kTwoByTwo, with
        //                          the identical no-auto-refine exception.
        //
        // Pardiso-only: any non-default value THROWS std::invalid_argument
        // at construction on Accelerate, which exposes no equivalent
        // pivoting-strategy selector -- its LDLT factorization's pivoting
        // scheme is fixed by the TPP factorization kind this class always
        // requests, with no per-call override.
        enum class PivotStrategy {
            kBackendDefault,
            kOneByOne,
            kTwoByTwo,
            kOneByOneNoAutoRefine,
            kTwoByTwoNoAutoRefine,
        };
        PivotStrategy pivot_strategy = PivotStrategy::kBackendDefault;

        // The two-level factorization algorithm (Pardiso iparm[23]).
        // DON'T-WRITE-BY-DEFAULT: kBackendDefault leaves iparm[23]
        // untouched. kClassic writes iparm[23] = 0 (Pardiso's own classic
        // algorithm, which coincides with pardisoinit's own default on
        // every MKL version observed -- naming it explicitly still PINS the
        // choice, the same rationale as `ordering` and `pivot_strategy`
        // above); kTwoLevel writes iparm[23] = 1. Pardiso-only: any
        // non-default value THROWS std::invalid_argument at construction on
        // Accelerate, which has no two-level factorization concept at all.
        //
        // kTwoLevel carries two REQUIRED interactions with other options,
        // both documented by Intel (oneMKL Developer Reference, "pardiso
        // iparm Parameter", the iparm[23] entry) and both VALIDATED at
        // construction (throwing std::invalid_argument naming the
        // conflict) rather than left for Pardiso to silently ignore:
        //   - "If a two-level factorization algorithm is chosen (that is,
        //     iparm[23]=1), then only nested dissection algorithms are
        //     available (iparm[1]=2 or iparm[1]=3)." -- `ordering` must be
        //     kNestedDissection or kParallelNestedDissection; kBackendDefault
        //     and kMinimumDegree both throw.
        //   - "Disable iparm[10] (scaling) and iparm[12]=1 (matching) when
        //     using the two-level factorization algorithm." -- both
        //     `matrix_scaling` and `weighted_matching` must be false.
        enum class FactorizationAlgorithm { kBackendDefault, kClassic, kTwoLevel };
        FactorizationAlgorithm factorization_algorithm = FactorizationAlgorithm::kBackendDefault;

        // Parallel forward/backward solve control (Pardiso iparm[24]).
        // kBackendDefault on MKL: where the factorization runs on one thread,
        // iparm[24] is left untouched; where it runs on more, 1 is written, the
        // serial forward and backward solve. Every other value WRITES
        // iparm[24] explicitly and is used as it is -- including
        // kAdaptivePartitioning, which pins Pardiso's own default strategy
        // against version drift the same way `ordering`'s non-default values
        // do.
        //
        // With weighted matching, a parallel solve with a single right-hand side
        // was observed to return wrong solutions from 4 threads up on a few
        // matrices, although the factorization was right, with every MKL version
        // we tried, 2025.3 to 2026.3. That is the
        // solve kAdaptivePartitioning and kMatrixPartitionParallel ask for. The
        // serial solve costs time on large systems. The default is serial for
        // every solve; the evidence is about single right-hand sides.
        //
        // The three non-default values are EXACTLY Pardiso's own documented
        // iparm[24] codes (Intel's oneMKL Developer Reference, "pardiso
        // iparm Parameter", the iparm[24] entry):
        //   kAdaptivePartitioning       iparm[24] = 0  "In the case of the
        //                               one right-hand side, the
        //                               parallelization will be performed
        //                               by partitioning the matrix.
        //                               Otherwise, the parallelization
        //                               will be over the right-hand
        //                               sides." (Pardiso's own documented
        //                               default.)
        //   kSequential                 iparm[24] = 1  "Intel oneMKL
        //                               PARDISO uses the sequential
        //                               forward and backward solve."
        //   kMatrixPartitionParallel    iparm[24] = 2  "Independent from
        //                               the number of the right-hand
        //                               sides, Intel oneMKL PARDISO uses
        //                               the parallel algorithm based on
        //                               the matrix partitioning."
        //
        // An enum rather than a bool so the value names say what they do:
        // a naive true-means-parallel spelling would point at the wrong
        // code, since 1 is the SEQUENTIAL value and 0 is Pardiso's parallel
        // strategy.
        //
        // Pardiso-only: any non-default value THROWS std::invalid_argument
        // at construction on Accelerate, which has no per-instance thread
        // control of any kind for this option to parallelize a solve with
        // (see threads' own doc comment on that backend's
        // best-effort-absent treatment) -- a silently-inert non-default
        // value would defeat the point of naming the option at all, exactly
        // the situation weighted_matching's throw exists to prevent.
        enum class SolveParallelism {
            kBackendDefault,
            kAdaptivePartitioning,
            kSequential,
            kMatrixPartitionParallel,
        };
        SolveParallelism solve_parallelism = SolveParallelism::kBackendDefault;

        // Thread count for conditional numerical reproducibility (CNR)
        // mode (Pardiso iparm[33]). 0 (default) leaves iparm[33] untouched
        // -- CNR mode off, matching Pardiso's own default; a positive value
        // turns CNR mode on, trading some performance for a
        // bitwise-reproducible reduction order across runs on one count of
        // threads. The count WRITTEN to iparm[33] is the one the analysis runs
        // on (see `threads`), whatever positive value is given here: the
        // symbolic phase plans for the written count, and no phase may run on
        // another. Results are therefore not the same across thread counts.
        //
        // REQUIRED interaction with `ordering`, documented by Intel
        // (oneMKL Developer Reference, "pardiso iparm Parameter", the
        // iparm[33] entry) and VALIDATED at construction rather than left
        // for Pardiso to silently fail to reproduce: "CNR is only
        // available for the in-core version of Intel oneMKL PARDISO and
        // the non-parallel version of the nested dissection algorithm...
        // not set iparm[1] to 3 in order to not use the parallel version
        // of the nested dissection algorithm. Otherwise Intel oneMKL
        // PARDISO does not produce numerically repeatable results even if
        // CNR is enabled." Read literally -- CNR's positive requirement
        // names nested dissection specifically, not minimum degree -- a
        // positive `conditional_reproducibility_threads` REQUIRES `ordering ==
        // Ordering::kNestedDissection` exactly; every other Ordering value,
        // INCLUDING kBackendDefault (whose value floats with the linked
        // MKL -- see `ordering`'s own doc comment -- and is 3, the
        // documented-incompatible one, on the MKL this was verified
        // against) and kMinimumDegree (not named by the positive
        // requirement clause), THROWS std::invalid_argument naming the
        // conflict.
        //
        // Pardiso-only: a positive value THROWS std::invalid_argument at
        // construction on Accelerate, which has no CNR concept. Unlike
        // threads, this is not a plain thread count Accelerate could
        // best-effort-ignore: CNR is a reproducibility GUARANTEE, and
        // silently dropping it would let a caller believe it still held.
        int conditional_reproducibility_threads = 0;

        // Whether hven REPORTS the factorization's Mflop-cost estimate
        // (Pardiso iparm[18]) as FactorizeOutcome::factor.factor_mflops.
        // REPORTING-ONLY: this option controls whether hven requests the
        // report and returns it through the public API -- it does NOT
        // control, and cannot guarantee, whether the backend itself
        // performs (or avoids) the underlying Mflop-counting work.
        // DON'T-WRITE-BY-DEFAULT: `false` leaves iparm[18] untouched, so
        // whatever count-or-don't-count state pardisoinit's own sample
        // initialization already established for this entry is what
        // stays in force -- hven neither disables backend counting nor
        // guarantees cost avoidance at `false`. `true` writes iparm[18] =
        // -1, Pardiso's own request code, and always causes
        // FactorizeOutcome::factor.factor_mflops to be populated.
        //
        // Intel documents a real cost for the underlying counting work
        // itself: "Enable report if iparm[18] < 0 on entry. This increases
        // the reordering time." (oneMKL Developer Reference, "pardiso
        // iparm Parameter", the iparm[18] entry). Contrast
        // FactorizeOutcome::factor.factor_nonzeros (iparm[17]), which
        // carries NO such cost warning and is always collected AND always
        // reported -- see that field's own doc comment for why it needs no
        // option at all.
        //
        // OBSERVED, NOT ASSUMED: on the MKL this was verified against
        // (oneAPI MKL 2026.1), pardisoinit's OWN sample initialization
        // already sets iparm[18] = -1 for mtype = -2 -- the identical value
        // this option would write for `true` -- even though Intel's own
        // iparm[18] table marks ">= 0" (disabled) as the documented
        // default; the same pardisoinit-vs-documented-default divergence
        // `ordering` and `factorization_algorithm` document for their own
        // entries. hven does NOT force-write a canceling value at `false`:
        // that would be an ACTIVE default write, contrary to this option's
        // don't-write-by-default shape and every sibling option in this
        // struct. `false` is honestly "hven does not ask for or report
        // this," not "the backend is guaranteed not to compute it."
        bool collect_factor_mflops = false;

        // An explicit override for Accelerate's zero-pivot threshold
        // (SparseNumericFactorOptions::zeroTolerance), bypassing the
        // pivot_perturbation_exponent-derived formula documented on that field
        // entirely. std::nullopt (default) uses that formula; a present
        // value is passed to Accelerate verbatim and must be > 0.
        // Accelerate-only: a present value THROWS std::invalid_argument at
        // construction on MKL, which has no zeroTolerance concept of its
        // own -- pivot_perturbation_exponent's MKL meaning (a perturbation EXPONENT
        // feeding iparm[9]'s relative formula) is not the same knob as this
        // one (an absolute THRESHOLD), so a value set here cannot silently
        // fold into pivot_perturbation_exponent's MKL behavior instead.
        std::optional<double> accelerate_zero_tol;

        // Which session factorizes an analyzed pattern, decided per pattern
        // at analyze():
        //   kNever   the platform session, always (default).
        //   kAlways  the dense arm: LAPACK Bunch-Kaufman (dsytrf/dsytrs) on
        //            the densified matrix. It allocates 8*n^2 bytes for each
        //            analyzed pattern, and again for each session an
        //            outstanding handle keeps alive (n = 2,000: 32 MB;
        //            10,000: 800 MB; 40,000: 12.8 GB). analyze() throws
        //            std::invalid_argument when n exceeds LAPACK's integer
        //            or 8*n^2 overflows; std::bad_alloc surfaces unchanged.
        //   kAuto    the dense arm iff n <= max_dense_dimension.
        // A dense attempt that finds the matrix exactly singular (a zero
        // pivot, a 2x2 block with determinant exactly 0.0, or a non-finite
        // value in D) is retaken by the platform session within the same
        // factorize() call; FactorizeOutcome::arm reports which took it.
        // Every Pardiso- or Accelerate-only option above configures that
        // fallback session only. conditional_reproducibility_threads > 0
        // requires kNever.
        DensePolicy dense_policy = DensePolicy::kNever;

        // kAuto's threshold on n; required (>= 1) under kAuto and refused
        // under the other two policies.
        std::optional<Index> max_dense_dimension;

        // What the dense arm does with a singular factorization.
        //   kSparseFallback  Bunch-Kaufman; an exactly singular matrix is
        //                    retaken by the platform session (above).
        //   kReport          rook pivoting (dsytrf_rook) and a detector: a
        //                    factorization whose rook D-ratio
        //                    min|lambda(D)|/max|lambda(D)| is below 1e-15 gets a
        //                    dsycon_rook estimate; rcond below 2^-53 (LAPACK
        //                    xSYSVX's "singular to working precision") or NaN,
        //                    confirmed on the Ruiz-equilibrated matrix (row and
        //                    column scaling alone never flag), FLAGS it:
        //                    numerics kept, kOk,
        //                    InertiaEvidence::numerically_singular. An exactly
        //                    singular one is kBackendError with backend_code
        //                    kDenseSingular and no numerics. Nothing is
        //                    retaken; the caller responds
        //                    (factorize_equilibrated(), retake_on_platform()).
        // Refused (kReport) under kNever. The flag band is far below the
        // platform session's own suspect band (Pardiso perturbs pivots below
        // about 1e-8 relative), so a dense factorization the detector passes
        // can be one Pardiso would have perturbed.
        DenseSingularPolicy dense_singular_policy = DenseSingularPolicy::kSparseFallback;
    };

    // The three factors of a symmetric factorization, solved against
    // separately. Composing backward(diagonal(forward(rhs))) reproduces the
    // full solve -- but only when supports_partial_solve() is true.
    enum class SolvePhase { kForward, kDiagonal, kBackward };

    /// @brief What factorize() does about the pattern guard on one call.
    ///
    /// The guard recomputes `hven::pattern_hash(A)` and compares it against
    /// the key analyze() captured. That walk is O(nnz) and runs per numeric
    /// factorization, so on an engine driven at one factorization per
    /// iteration it is a standing per-iteration cost proportional to the
    /// matrix, paid to re-establish a fact the caller may already know from
    /// its own structural bookkeeping.
    ///
    /// kAssumeAnalyzed lets such a caller say so. It is a DECLARATION, not a
    /// hint: the caller takes on the obligation the guard otherwise
    /// discharges, and a caller that declares it wrongly gets a numeric
    /// factorization over a symbolic that does not describe the matrix --
    /// undefined behavior inside the backend, not a refusal. Only a caller
    /// that can name the mechanism keeping the pattern fixed (a structure
    /// epoch, a layout generation, an assembly buffer it alone writes values
    /// into) may pass it.
    ///
    /// Everything else about the call is unchanged: the same backend work,
    /// the same outcome, the same counters -- except pattern_verify_count,
    /// which is what makes a skipped guard observable.
    enum class PatternCheck {
        kVerify,        ///< recompute A's pattern hash and compare (default).
        kAssumeAnalyzed ///< the caller declares A carries the analyzed pattern.
    };

    // Exact call counts, the currency tests and benchmarks assert on.
    //
    // Every counter below counts calls made THROUGH THIS ENGINE INSTANCE:
    // adopting a shared factorization starts a fresh set at zero, because
    // this instance did not do that work. The four BACKEND-CALL counters --
    // analyze_count, factorize_count, solve_count, partial_solve_count --
    // count calls that reached the backend AND RETURNED: a call rejected by
    // validation (wrong pattern, bad size, wrong order) never happened as
    // far as they are concerned, and neither did one that failed inside the
    // backend and threw. pattern_verify_count is the one counter that counts
    // something other than a backend call, and says so in its own entry.
    struct Counters {
        // +1 per completed symbolic analysis, when it is performed.
        // factorize() increments it only for an analysis that is owed (by
        // analyze() of a non-finite matrix, or on MKL by another thread count
        // or a solve on fewer threads), which is what makes "the symbolic is
        // reused" checkable rather than merely claimed. Adopting a shared
        // factorization does not increment it either: no analysis was performed.
        Index analyze_count = 0;

        // +1 per factorize() call that reached the backend, whether the
        // numeric factorization succeeded or reported an error -- it counts
        // work done, not work that worked.
        Index factorize_count = 0;

        // +1 per solve() call that reached the backend, single- or
        // multi-RHS, regardless of the number of right-hand sides in it. A
        // multi-RHS solve with zero columns does no backend work and does
        // not increment.
        Index solve_count = 0;

        // +1 per solve_partial() call that reached the backend. Partial
        // solves are counted separately from full solves: they are a
        // different operation with a different cost, and composing three of
        // them is not one solve.
        Index partial_solve_count = 0;

        // +1 per factorize() call that actually RAN the pattern guard --
        // recomputed A's pattern hash and compared it against the analyzed
        // key. Not a backend-call counter: it counts a validation step, and
        // it counts one that ran even when the comparison then rejected the
        // call (the rejection throws, and factorize_count does not move).
        //
        // It exists so that "the guard was skipped" is checkable rather than
        // merely claimed, the same way analyze_count makes "the symbolic was
        // reused" checkable. A run of factorizations under
        // PatternCheck::kAssumeAnalyzed advances factorize_count and leaves
        // this one standing; under kVerify the two move together.
        Index pattern_verify_count = 0;

        // +1 per factorize() the dense arm took (FactorArm::kDense).
        Index dense_factorize_count = 0;

        // +1 per factorize() the dense arm attempted, found exactly singular
        // and handed to the platform session (kSparseFallback), and per
        // retake_on_platform(). factorize_count is dense_factorize_count +
        // dense_fallback_count + dense_singular_count + the factorizations of
        // sparse-selected patterns.
        Index dense_fallback_count = 0;

        // DenseSingularPolicy::kReport, over factorize() and
        // factorize_equilibrated() alike unless stated:
        //   dense_singular_count       exactly singular (kDenseSingular);
        //   dense_flagged_count        taken and flagged (numerically_singular),
        //                              unshifted factorizations only;
        //   dense_condition_estimate_count  dsycon_rook calls (screened ones) in
        //                              calls that returned an outcome;
        //   dense_equilibrated_estimate_count  equilibrated re-estimates (an
        //                              unshifted factorization whose raw
        //                              estimate was below 2^-53) in calls
        //                              that returned an outcome;
        //   dense_shift_refactor_count factorize_equilibrated() calls that
        //                              returned an outcome;
        //   dense_retake_count         retake_on_platform() calls (each also in
        //                              dense_fallback_count).
        Index dense_singular_count = 0;
        Index dense_flagged_count = 0;
        Index dense_condition_estimate_count = 0;
        Index dense_equilibrated_estimate_count = 0;
        Index dense_shift_refactor_count = 0;
        Index dense_retake_count = 0;
    };

    explicit SymmetricFactor(Options opts);
    ~SymmetricFactor();

    // Move-only. Copying would silently produce a second driver of one
    // backend session, which is what share()/adopt() do explicitly and with
    // staleness detection.
    SymmetricFactor(const SymmetricFactor &) = delete;
    SymmetricFactor &operator=(const SymmetricFactor &) = delete;
    SymmetricFactor(SymmetricFactor &&) noexcept;
    SymmetricFactor &operator=(SymmetricFactor &&) noexcept;

    // --- configuration ---

    // Set this engine's thread count. The current numerics survive, and no
    // pattern has to be analyzed by hand afterwards.
    //
    // MKL, sparse: a solve after this call still runs on the count of the
    // factorization it solves with; another count takes effect at the next
    // factorize(), which then analyzes again, on a new session. That shows in
    // analyze_count and session_id(), and handles keep the old session. A count
    // that the limits of Options::threads bring to the same number changes
    // nothing. The dense arm: from the next backend call on.
    //
    // Throws std::invalid_argument for a negative count, and leaves the engine
    // untouched when it throws.
    //
    // On MKL the count of a sparse engine is its own: a co-owner of the session,
    // by share() or adopt(), goes on with the session as it was. On the dense arm
    // and on Accelerate the count belongs to the session, and a change here
    // governs every co-owner's subsequent calls on it. Before the first analyze()
    // there is no session, and the value set here is what analyze() goes by.
    //
    // Not internally synchronized, exactly like a solve: a caller must serialize
    // it against any call in flight on that session, including one issued by a
    // different co-owner on another thread.
    //
    // Best-effort-absent on Accelerate, exactly as Options::threads is: the
    // value is stored, keeping the Options round trip honest, and applied to
    // nothing.
    void set_threads(int threads);

    // This engine's thread count, as the constructor was given it or
    // set_threads() moved it; 0 stays 0, and the limit of Options::threads is not
    // applied to it.
    //
    // On the dense arm and on Accelerate, once there is a session, it is the
    // session's current count, read through on every query: a set_threads() on
    // any one co-owner moves it for all of them, and a later analyze() puts this
    // engine back on its own Options' count.
    int threads() const noexcept;

    // --- lifecycle ---

    // Symbolic analysis. Captures A's pattern hash as this instance's
    // structural key, and starts a fresh backend session, so a previously
    // shared factorization is never disturbed by a re-analysis here.
    //
    // Throws std::invalid_argument unless A is compressed, square,
    // non-empty, stores only its upper triangle, and has every diagonal
    // entry present in its pattern (the backend requires the structural
    // diagonal even where the value is zero). Throws
    // hven::BackendError if the backend's symbolic phase itself fails; this instance keeps
    // whatever state it had.
    //
    // A NaN or an infinite value in A never reaches the backend. On a
    // sparse-selected pattern analyze() then takes the pattern only and the
    // symbolic phase is OWED: the first factorize() of a finite matrix performs
    // it, with those values, and Counters::analyze_count moves there. Until then
    // solves throw and factorize() of a non-finite matrix is refused. The dense
    // arm's analyze() reads no values.
    void analyze(const SpMatRM &A);

    // Numeric factorization into the EXISTING symbolic -- analyzes a pattern
    // only when an analysis is owed: still, from analyze(), or again, on MKL,
    // because the thread count is another one (see set_threads()) or a solve on
    // fewer threads spent the analysis.
    //
    // Throws std::logic_error if no symbolic analysis is available (call
    // analyze() first, or adopt() a handle that carries one), and
    // std::invalid_argument if A's pattern hash differs from the analyzed
    // key: a different pattern is a contract violation, not a numeric
    // outcome, and the fix is an explicit analyze().
    //
    // A backend failure comes back in the returned outcome. It also
    // invalidates the current numerics: solves throw until a factorization
    // succeeds, and the epoch does not advance.
    //
    // A matrix with a NaN or an infinite entry is refused before any backend
    // call, here and in the two responses below: kBackendError, backend_code
    // INT_MIN + 3. On the dense arm the test is made on the matrix LAPACK
    // would get, after the scale and the shift. This engine then has no
    // factorization to solve with or to read an inertia from, the epoch does not
    // advance, and no factorization is counted. A platform session is not
    // touched: a handle share()d from it EARLIER keeps answering with the
    // factorization it was emitted for. A DENSE attempt that is refused drops the
    // dense session's numerics, so a handle on them throws; retake_on_platform()
    // makes no dense attempt and leaves them. The right-hand sides of a solve are
    // not looked at: a NaN or an infinity in one reaches the backend.
    //
    // Throws hven::BackendError if it performs an owed analysis and the backend's
    // symbolic phase fails; the analysis stays owed, and solves throw. When it
    // succeeds, session_id() is that of the newly analyzed session.
    //
    // On a dense-selected pattern, a dense attempt that finds the matrix
    // exactly singular is retaken by the platform session in this same call
    // (FactorizeOutcome::arm == kSparse). When that needs a fresh platform
    // session and its symbolic phase fails, the failure is reported, not
    // thrown: kBackendError, arm kSparse, backend_code
    // kDenseFallbackAnalyzeFailed, with factorize_count and
    // dense_fallback_count each advanced by one, like any other fallback.
    //
    // `check` decides whether the pattern guard runs at all; see
    // PatternCheck for what passing kAssumeAnalyzed takes on. The default is
    // kVerify, so an unqualified factorize(A) is exactly what it always was.
    //
    // ONE CASE DESERVES NAMING BECAUSE THE GUARD IS THE ONLY CHECK THERE IS:
    // an engine built by adopt() carries the emitting handle's structural key
    // and has never seen the matrix, so its FIRST factorize() is where a
    // pattern mismatch is detected. Passing kAssumeAnalyzed on that call
    // declares the adopted symbolic describes A, with nothing left to catch a
    // wrong handle.
    FactorizeOutcome factorize(const SpMatRM &A, PatternCheck check = PatternCheck::kVerify);

    // DenseSingularPolicy::kReport's two responses, for a caller that saw a
    // flagged or exactly singular outcome. Each is one factorization of A with
    // factorize()'s pattern guard, counters and outcome contract.
    //
    // factorize_equilibrated(): the dense arm factorizes D A D + sigma S,
    // D = diag(scale) (dim positive finite entries, read during the call and
    // copied), S = +1 on the first n_primal diagonals and -1 on the rest, and
    // runs the detector on that matrix; solves until the next factorization
    // answer A-space systems (b <- D (D A D + sigma S)^-1 D b). A taken outcome
    // reports perturbed_pivots = dim, so an inertia read of it is suspect.
    // Throws std::logic_error unless the analyzed pattern is dense-selected
    // under kReport, std::invalid_argument for a negative or non-finite sigma,
    // a null or non-positive/non-finite scale, or n_primal outside [0, dim].
    //
    // retake_on_platform(): the platform session factorizes A (the
    // kSparseFallback path, arm kSparse). Throws std::logic_error unless the
    // analyzed pattern is dense-selected.
    FactorizeOutcome factorize_equilibrated(const SpMatRM &A, Index n_primal, const double *scale,
                                            double sigma,
                                            PatternCheck check = PatternCheck::kVerify);
    FactorizeOutcome retake_on_platform(const SpMatRM &A,
                                        PatternCheck check = PatternCheck::kVerify);

    // --- solves ---

    // Multi-RHS solve: X's column j is the solution for RHS's column j. X
    // must already be sized to match RHS. A zero-column RHS is accepted and
    // is a no-op.
    SolveInfo solve(ConstMatRef RHS, MatRef X) const;

    // Single-RHS solve. A constrained template rather than a plain overload
    // -- see detail::VectorShaped above for why the obvious spelling cannot
    // be written in C++.
    //
    // Both overloads throw std::logic_error when no usable factorization
    // exists (never factorized, the last factorization failed, or this
    // engine adopted a handle whose numerics are stale),
    // std::invalid_argument on a size mismatch, and hven::BackendError when
    // the backend's own solve fails; X is then not to be read.
    template <class RhsT, class XT>
        requires detail::VectorShaped<RhsT> && detail::VectorShaped<XT>
    SolveInfo solve(const RhsT &rhs, XT &&x) const {
        // `x` is named, hence an lvalue here whatever XT deduced to, which
        // is what Eigen's writable Ref binds to.
        return solve_single(rhs, x);
    }

    // Solve against ONE factor of the factorization. The composition
    // backward(diagonal(forward(rhs))) equals the full solve only when
    // supports_partial_solve() is true -- when it is false the composition
    // can differ from the full solve by orders of magnitude with no error
    // raised anywhere, so a caller that skips the check gets a wrong answer
    // silently. This method does not check the predicate for you: the
    // predicate is the contract, and a caller that cannot use partial solves
    // is expected to fall back to a full solve, not to catch an exception.
    //
    // Refinement is forced off for the duration of every partial solve
    // regardless of Options::max_refinement_steps: the backend requires it,
    // and a refinement setting that leaked in here would corrupt the result.
    SolveInfo solve_partial(SolvePhase phase, ConstVecRef rhs, VecRef x) const;

    // True iff the CURRENT factorization's partial solves can be trusted to
    // compose to the full solve.
    //
    // False before the first successful factorization -- nothing composable
    // exists yet -- and false whenever this engine has no usable numerics.
    // On MKL it additionally requires that no pivot was perturbed: under
    // perturbation the composed partials diverge from the full solve
    // silently. On Accelerate there is no perturbation evidence at all, so
    // composability is unverifiable and the answer is a conservative false.
    //
    // False whenever the current numerics are the dense arm's: LAPACK
    // dsytrs has no phase-split entry point, and solve_partial() on them
    // throws std::logic_error.
    //
    // On MKL it ALSO requires Options::weighted_matching == false: composition
    // under active matching has not been exercised at scale (the caveat this
    // rule was originally carried under, now enforced rather than merely
    // documented, since weighted_matching is the option that first makes
    // matching reachable through this surface). This predicate's design law
    // is conservative-never-fabricated-true -- a future tuning program may
    // relax the conjunct, but only with evidence backing that decision.
    bool supports_partial_solve() const;

    // Evidence from the LAST factorization, as this engine is entitled to
    // see it: an engine that has not factorized -- including one that
    // adopted a handle whose numerics are stale -- reports kUnavailable
    // rather than describing a factorization that is not its to report.
    InertiaEvidence inertia() const;

    const Counters &counters() const;

    // --- shared handles ---

    // Package the CURRENT factorization as a co-owning, read-only handle.
    //
    // This engine is NOT emptied and keeps working: the handle and this
    // engine drive the same backend session, and the handle keeps that
    // session alive after this engine is destroyed. Nothing is copied.
    //
    // The consequence to design around: a handle's solve() reflects the
    // session's CURRENT numeric state, not a snapshot taken at emission. If
    // any co-owner refactorizes, the handle solves against the NEW numerics.
    // The handle's session id and epoch are fixed at emission, so a consumer
    // that needs emission-time numerics compares handle->session_id() and
    // handle->epoch() against the live session_id() and epoch() first and
    // treats any difference as stale. Same for Factorization::inertia(),
    // which likewise reports the session's current evidence.
    //
    // Throws std::logic_error if there is no usable factorization to
    // share.
    std::shared_ptr<const Factorization> share();

    // The live committed epoch: 0 before the first successful factorization,
    // and incremented by every successful factorize() on this session --
    // including one driven by a co-owner. A FAILED factorize does not
    // advance it, so an epoch always names numerics that actually committed.
    // Re-analyzing carries the count forward rather than restarting it, so
    // an epoch never runs backwards.
    //
    // AN EPOCH IS NOT AN IDENTITY ON ITS OWN. It is unique within one
    // session; re-analysis forks (see the IDENTITY note on this class), and
    // two branches of a fork can commit different numerics at the same epoch
    // on the same pattern. Pair it with session_id().
    std::uint64_t epoch() const;

    // The process-unique id of the backend session this engine currently
    // drives; 0 before the first analyze() and before adopting a handle.
    // Fixed for the life of the session: analyze() moves this engine onto a
    // NEW session (and a new id), and so does a factorize() that has to analyze
    // again because the thread count has changed (set_threads(), a parallel
    // region); adopt() moves it onto the emitter's. Nothing else changes it.
    // This is the conjunct that makes an epoch an identity rather than a
    // per-branch counter.
    //
    // Not stable across processes -- it names a session that exists, so it
    // is never written down and read back. The pattern hash is the part of
    // the triple that survives a process boundary.
    std::uint64_t session_id() const;

    // Build an engine on top of an existing shared factorization, validating
    // both structural and numeric currency and degrading rather than lying.
    // Numeric reuse takes the whole identity triple -- same session AND same
    // epoch AND, at the first factorize(), the same pattern:
    //
    //   - session and epoch both match: full reuse. Solves work immediately
    //     against the shared session, and a later factorize() reuses the
    //     symbolic unless its analysis is owed again (see factorize()).
    //   - session or epoch MISMATCH (a co-owner has refactorized since the
    //     handle was emitted): symbolic-only reuse. The handle's numerics are
    //     stale, so solves through this engine are REFUSED with a
    //     std::logic_error explaining the staleness -- but the symbolic is
    //     still good, so the first factorize() reuses it unless its analysis
    //     is owed again (see factorize()), and clears the refusal.
    //   - pattern mismatch: the structural key travels with the handle and
    //     is checked at the first factorize(), which throws
    //     std::invalid_argument for a different pattern. The recovery is an
    //     explicit analyze(), from which point the handle contributes
    //     nothing.
    //
    // A session whose analysis a solve on fewer threads has spent is adopted as
    // it is; the first factorize() of the adopter, like the emitter's, takes a
    // new analysis.
    //
    // The adopting engine takes its Options from the SESSION, not from the
    // emitting engine: it is driving that session, and the session's
    // configuration is already baked into the factorization it is adopting.
    // For every option but one those are the same thing, since the rest are
    // frozen when the session is built. The exception is threads: an adopter
    // receives the count the session runs on, which on MKL is the one it was
    // analyzed on (never 0, at most the limit of Options::threads), and on the
    // dense arm and on Accelerate the count in force NOW, which a co-owner may
    // have set after this factorization was computed.
    //
    // The dense-arm policy (dense_policy, max_dense_dimension) is the
    // emitter's on either kind of handle: a dense session stores its Options,
    // and a handle on the platform session carries the emitter's policy. An
    // engine adopted from a platform-session handle whose pattern its policy
    // selects for the dense arm (the emitter's fallback session) builds its
    // own dense session at its first factorize() -- not counted as an
    // analyze(), like a fallback fork -- and attempts the dense arm there
    // exactly as the emitter would.
    //
    // Throws std::invalid_argument if the handle is null.
    static SymmetricFactor adopt(std::shared_ptr<const Factorization> handle);

  private:
    SolveInfo solve_single(ConstVecRef rhs, VecRef x) const;

    // Throws unless this engine may solve against the session right now,
    // distinguishing "nothing factorized" from "adopted numerics are stale".
    void require_solvable(const char *what) const;

    // True iff this engine is entitled to the session's current numerics.
    bool has_usable_numerics() const;

    // factorize()'s and the responses' shared preamble: the analyzed-state,
    // compressed-storage and pattern checks, and the adopted-handle dense build.
    void check_factorize_input(const SpMatRM &A, PatternCheck check, const char *what);

    // The dense arm's factorize(): the dense attempt (shifted when `shift` is
    // non-null), then, under kSparseFallback, the platform fallback on exact
    // singularity.
    FactorizeOutcome factorize_dense(const SpMatRM &A, const detail::DenseShift *shift);

    // The platform session takes A (a dense pattern's fallback or retake).
    FactorizeOutcome factorize_on_platform(const SpMatRM &A);

    Options opts_;
    // An analyzed session has the matrix's dimension. One of dimension 0 on a
    // larger pattern has its symbolic phase still OWED: analyze() was given
    // non-finite values, and factorize() performs it.
    std::shared_ptr<detail::FactorSession> session_;
    // Non-null iff the analyzed pattern is dense-selected. session_ is then
    // the fallback session (null until the first fallback).
    std::shared_ptr<detail::DenseSession> dense_;
    // True iff the current numerics and identity are dense_'s.
    bool dense_active_ = false;
    std::uint64_t pattern_hash_ = 0;
    bool has_pattern_ = false;

    // True: this engine does not use the numerics its session holds, for one of
    // two reasons, told apart by refused_epoch_.
    // refused_epoch_ > 0: adopt() found another epoch than the handle's (the value
    // kept here); the symbolic is reusable but the numerics belong to a
    // factorization this engine never saw. A handle's epoch is at least 1.
    // refused_epoch_ == 0: the last factorization was refused for a NaN or an
    // infinite entry.
    // Cleared by this engine's first successful factorize(); the second reason also
    // by one that reached the backend and failed, which leaves no numerics.
    bool numerics_refused_ = false;
    std::uint64_t refused_epoch_ = 0;

    mutable Counters counters_;
};

// A shared, read-only view of a factorization, co-owning the backend session
// it was emitted from.
//
// It stays valid after the emitting engine is destroyed or idle; the session
// is released when the last co-owner goes away. Its solves reflect the
// session's CURRENT numeric state (see SymmetricFactor::share()), while its
// pattern_hash(), session_id() and epoch() -- the identity triple -- are
// fixed at emission. That pairing is what makes staleness detectable.
//
// Thread-safety: solves on one Factorization are not internally
// synchronized; concurrent use requires external serialization.
class Factorization {
  private:
    // Construction is SymmetricFactor::share()'s privilege; the tag makes
    // the constructor unreachable elsewhere while staying usable with
    // std::make_shared.
    struct PrivateTag {
        explicit PrivateTag() = default;
    };
    friend class SymmetricFactor;

  public:
    // A handle on the platform session's numerics. `dense_policy` and
    // `max_dense_dimension` are the emitter's dense-arm policy, which adopt()
    // gives the adopter (the platform session's configuration does not hold
    // them).
    Factorization(PrivateTag, std::shared_ptr<detail::FactorSession> session,
                  std::uint64_t pattern_hash, std::uint64_t epoch, DensePolicy dense_policy,
                  std::optional<Index> max_dense_dimension,
                  DenseSingularPolicy dense_singular_policy);
    // A handle on dense numerics (the dense session stores its Options whole).
    Factorization(PrivateTag, std::shared_ptr<detail::DenseSession> dense,
                  std::uint64_t pattern_hash, std::uint64_t epoch);
    ~Factorization();

    Factorization(const Factorization &) = delete;
    Factorization &operator=(const Factorization &) = delete;

    // Multi-RHS and single-RHS solves, with the same shapes, errors, and
    // ambiguity workaround as SymmetricFactor's own -- except that a session a
    // co-owner's failed factorize() left without numerics is refused with
    // hven::BackendError: the holder of a handle saw no outcome to
    // check, so the refusal is the backend's failure, not the holder's bug.
    SolveInfo solve(ConstMatRef RHS, MatRef X) const;

    template <class RhsT, class XT>
        requires detail::VectorShaped<RhsT> && detail::VectorShaped<XT>
    SolveInfo solve(const RhsT &rhs, XT &&x) const {
        // `x` is named, hence an lvalue here whatever XT deduced to, which
        // is what Eigen's writable Ref binds to.
        return solve_single(rhs, x);
    }

    // Evidence for the session's CURRENT factorization -- live, matching
    // what solve() would use, not a snapshot taken at emission.
    InertiaEvidence inertia() const;

    // The structural key this factorization was built under, fixed at
    // emission.
    std::uint64_t pattern_hash() const;

    // The id of the session this handle co-owns. Fixed by construction
    // rather than merely recorded: a handle co-owns exactly the session it
    // was emitted from and never rebinds, and a session's id never changes,
    // so the live value and the emission-time value are the same value.
    // Together with pattern_hash() and epoch() it is the identity triple --
    // see the IDENTITY note on SymmetricFactor.
    std::uint64_t session_id() const;

    // The emitting engine's committed epoch at emission, fixed. Meaningful
    // as an identity only alongside session_id(): a co-owner's re-analysis
    // forks the session, and the fork's epochs continue this one's.
    std::uint64_t epoch() const;

  private:
    SolveInfo solve_single(ConstVecRef rhs, VecRef x) const;

    // Exactly one of the two is non-null, fixed at emission.
    std::shared_ptr<detail::FactorSession> session_;
    std::shared_ptr<detail::DenseSession> dense_;
    std::uint64_t pattern_hash_ = 0;
    std::uint64_t epoch_ = 0;
    // The emitter's dense-arm policy, on a platform-session handle only.
    DensePolicy dense_factorization_ = DensePolicy::kNever;
    std::optional<Index> max_dense_dimension_;
    DenseSingularPolicy dense_singular_policy_ = DenseSingularPolicy::kSparseFallback;
};

} // namespace hven::linear
