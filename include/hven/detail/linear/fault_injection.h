// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// The hven test-seam convention -- see docs/testing.md for the full design
// rationale. Summary:
//
// Both sparse backends have at least one fault path that a real backend
// cannot be made to take from this repository's own fixtures (MKL: a
// symmetric-indefinite factorize() that genuinely fails -- static pivot
// perturbation gets through everything tried; Accelerate: an inertia query
// that fails independently of a successful factorization -- no known input
// provokes it).
//
// WHERE INSTRUMENTATION GOES: the ADAPTER BOUNDARY by preference --
// symmetric_factor_mkl.cpp and symmetric_factor_accelerate.cpp own the
// contract logic around each backend session, and an observation taken there
// is one a consumer could in principle have made too. The two session
// implementations (pardiso_session.h/.cpp, accelerate_session.h/.cpp) are
// MPL-derived, so reaching into them is a deviation that has to earn itself.
// It is a preference with an escape, not a prohibition: where the fact being
// observed leaves no trace outside the function that produces it, the hook
// goes where the fact is, with the reason written down. Two such deviations
// exist today (PardisoIparmObserver's did-the-write-execute fields, and its
// post_pardisoinit_* fields, recorded at a different line in the same
// function for a different reason); both are argued in full in
// docs/testing.md.
//
// This header is the ONE place all of it is declared -- both adapters' fault
// injectors plus the read-only OBSERVERS that ride the identical seam for a
// different reason -- so the convention is documented once rather than
// invented per-case. It compiles to NOTHING unless HVEN_TESTING is defined,
// so #include-ing it from a normal (non-test) build of any TU is provably
// inert: the production `hven` library target's compiled objects are
// byte-for-byte what they would be if this header did not exist.
// HVEN_TESTING is defined ONLY target-wide on the standalone
// hven_linear_seam_tests executable (tests/linear/CMakeLists.txt), which
// recompiles the platform's session and adapter sources a second time (their
// own objects, never reused from libhven.a) alongside its own test sources
// and does NOT link hven::hven -- so no ordinary test executable ever
// sees HVEN_TESTING either, and its pre-existing assertions are exercised
// against the exact same object code as a release build.

#ifdef HVEN_TESTING

#include <cstdint>
#include <stdexcept>

#include <hven/core/errors.h>

namespace hven::linear::detail::testing {

// Fault injection for SymmetricFactor::factorize()'s call into the backend
// session (BOTH backends; use sites in symmetric_factor_mkl.cpp and
// symmetric_factor_accelerate.cpp). When active, the real
// detail::FactorSession::factorize() call is SKIPPED entirely and
// `injected_backend_code` is used in its place -- the session's own internal
// state is therefore left completely untouched by this injector, which is
// what keeps the injected scenario faithful: it is valid ONLY when engaged on
// a session that has never previously factorized successfully. Testing the
// deeper "successful factorize, then a later one fails" scenario would
// require touching the MPL session file or a fully virtual session interface,
// both rejected in docs/testing.md; that deeper scenario stays
// inspection-only.
struct FactorizeFaultInjector {
    static inline bool active = false;
    static inline int injected_backend_code = -99;
};

// Fault injection for SymmetricFactor::analyze()'s call into the backend
// session's symbolic phase (BOTH backends). When active, the real session's
// analyze() is SKIPPED and a failure is raised in its place: the freshly
// built session is discarded before it is committed, so this engine keeps
// whatever state it had -- the same guarantee analyze()'s own contract makes
// on a real failure, and therefore faithful in every scenario.
//
// It exists because no matrix reaching this surface makes either backend's
// symbolic phase fail: the adapters validate the input convention themselves
// and reject a violation as a caller error before the backend sees it. The
// consumer of this seam is the interior-point engine's
// record-the-status-and-continue behavior on a symbolic failure, which is
// otherwise unreachable.
struct AnalyzeFaultInjector {
    static inline bool active = false;
    static inline int injected_backend_code = -3;
};

// Fault injection for the dense arm's attempt in SymmetricFactor::factorize()
// and factorize_equilibrated() (BOTH backends; the shared dense dispatch). When
// active, once `pass` dense attempts have run since it was armed, every later
// attempt is SKIPPED, its session's numerics dropped, and read as exactly
// singular: the outcome a real exactly singular attempt has under either
// policy (kSparseFallback: the platform session takes the factorization, where
// FactorizeFaultInjector can fail it; kReport: kDenseSingular, no numerics).
// With `illegal_argument` the skipped attempt throws the hven::BackendError of a
// LAPACK call that reports an illegal argument instead, the numerics dropped too.
// Consumers: the IPM dense guard's failed re-run; the SQP response's platform
// retake (both equilibrated attempts read as failed); the IPQP's exactly
// singular read. docs/testing.md records each.
struct DenseFactorizeFaultInjector {
    static inline bool active = false;
    static inline int pass = 0;
    static inline bool illegal_argument = false;
};

// A WOUNDED DENSE FACTOR (BOTH backends; use sites in SymmetricFactor::solve()
// and solve_single(), symmetric_factor_mkl.cpp and symmetric_factor_accelerate.cpp).
// When active, the dense solve that comes after `skip` untouched dense solves
// wounds the numerics it ran on -- the dense session's (session_id, epoch),
// which names one set of numerics -- and EVERY solve through those numerics,
// that one and each later one (a consumer's refinement solves included), has its
// answer multiplied by `scale`: the answer a factor of K / scale would give, a
// broken factor no detector flagged. Numerics committed later are healthy unless
// the wound has numerics left (`max_numerics` distinct sets; -1 = no limit), in
// which case the next dense solve on new numerics wounds them too.
//
// THE WOUND MUST NOT CONTRACT. Keep-while-falling refinement against K maps an
// answer's error e to (1 - scale) e, so a wound 0 < scale < 2 is healed by
// refinement and tests nothing; `scale` <= 0 or >= 2 (default -1, a sign flip)
// leaves every refinement step no better than the last, which is what a broken
// factor looks like to a gate.
//
// FAITHFUL FOR every consumer's solve gate and its response (they read only the
// answers and K). NOT FAITHFUL FOR the factorization's own evidence: inertia,
// the detector's flag and the shift marker are the real K's, which a real broken
// factor need not report. Platform-session solves are never touched.
struct DenseSolveFaultInjector {
    static inline bool active = false;
    static inline int skip = 0;
    static inline double scale = -1.0;
    static inline int max_numerics = 1;
    // Read-outs: numerics wounded so far, and solves whose answer was scaled.
    static inline int numerics_wounded = 0;
    static inline int solves_wounded = 0;
    static inline bool engaged = false;
    static inline std::uint64_t wounded_session = 0;
    static inline std::uint64_t wounded_epoch = 0;

    static void reset() {
        active = false;
        skip = 0;
        scale = -1.0;
        max_numerics = 1;
        numerics_wounded = 0;
        solves_wounded = 0;
        engaged = false;
        wounded_session = 0;
        wounded_epoch = 0;
    }

    // The factor for one dense solve on the numerics (session_id, epoch): `scale`
    // on wounded numerics, else 1.
    static double factor_for(std::uint64_t session_id, std::uint64_t epoch) {
        if (!active) {
            return 1.0;
        }
        if (engaged && session_id == wounded_session && epoch == wounded_epoch) {
            ++solves_wounded;
            return scale;
        }
        if (skip > 0) {
            --skip;
            return 1.0;
        }
        if (max_numerics >= 0 && numerics_wounded >= max_numerics) {
            return 1.0;
        }
        engaged = true;
        wounded_session = session_id;
        wounded_epoch = epoch;
        ++numerics_wounded;
        ++solves_wounded;
        return scale;
    }
};

// A WOUNDED SPARSE FACTOR THAT A FRESH ANALYSIS HEALS (BOTH backends; use sites in
// SymmetricFactor::solve() and solve_single(), symmetric_factor_mkl.cpp and
// symmetric_factor_accelerate.cpp). When active, the first platform-session solve run on numerics
// from a numeric factorization whose ordinal (Counters::factorize_count) is at least
// `from_factorization` wounds the symbolic analysis those numerics live in, and EVERY later
// sparse solve under that analysis (refinement solves and later refactorizations included) has
// its answer multiplied by `scale`. The next analysis heals it for good. It stands for the
// measured failure of the experimental ipm.step_residual_test (YORKNET, v0.2.1): MKL Pardiso,
// refactorizing values far from those its ordering and weighted matching were computed on,
// perturbed pivots, reported the expected inertia and returned a solve with residual ratio 1,
// which refinement against K could not repair and a fresh analysis did.
//
// FAITHFUL FOR a consumer's residual test and its response (it reads only the answers, K and
// the analysis count). NOT FAITHFUL FOR the factorization's own evidence (inertia, perturbed
// pivots), which are the real K's. `scale` must not contract (see DenseSolveFaultInjector):
// the default -1 leaves every refinement step no better than the last. Dense-arm solves are
// never touched.
struct SparseSolveFaultInjector {
    static inline bool active = false;
    static inline long long from_factorization = 1;
    static inline double scale = -1.0;
    // Read-outs.
    static inline bool engaged = false;
    static inline long long wounded_analysis = -1;
    static inline int solves_wounded = 0;

    static void reset() {
        active = false;
        from_factorization = 1;
        scale = -1.0;
        engaged = false;
        wounded_analysis = -1;
        solves_wounded = 0;
    }

    // The factor for one sparse solve under analysis `analyze_count` after `factorize_count`
    // numeric factorizations.
    static double factor_for(long long analyze_count, long long factorize_count) {
        if (!active)
            return 1.0;
        if (engaged) {
            if (analyze_count != wounded_analysis)
                return 1.0;
            ++solves_wounded;
            return scale;
        }
        if (factorize_count < from_factorization)
            return 1.0;
        engaged = true;
        wounded_analysis = analyze_count;
        ++solves_wounded;
        return scale;
    }
};

// A THROWING SOLVE (BOTH backends; use sites in symmetric_factor_mkl.cpp and
// symmetric_factor_accelerate.cpp). When active, the first `pass` solves run untouched, and every
// later one throws INSTEAD of running. The throw happens where a real one would, with the type a
// real one has there:
//   * sparse arm (visit_session): in place of the session's solve, the raw std::runtime_error the
//     session raises. The adapter's backend_call is around it and makes it hven::BackendError, so
//     a caller sees what a real failure shows, and a test sees whether the adapter does that. A
//     solve through a shared Factorization handle passes here as well;
//   * dense arm (visit_dense): at the top of SymmetricFactor::solve() and solve_single(), the
//     hven::BackendError the dense session raises itself.
// It exists because no input this repository can build makes a solve through a healthy factor
// throw. Nothing of the backend is touched before the throw, so the factor's own state is exactly
// what a real throwing solve leaves -- faithful for any consumer that only asks whether, and with
// what type, the call ended.
struct SolveThrowInjector {
    static inline bool active = false;
    static inline int pass = 0;
    // Read-out: solves that threw.
    static inline int thrown = 0;
    static constexpr const char *kText = "injected solve failure (SolveThrowInjector)";

    static void visit_session() {
        if (fires()) {
            throw std::runtime_error(kText);
        }
    }
    static void visit_dense() {
        if (fires()) {
            throw hven::BackendError(kText);
        }
    }

    static void reset() {
        active = false;
        pass = 0;
        thrown = 0;
    }

  private:
    static bool fires() {
        if (!active || pass-- > 0) {
            return false;
        }
        ++thrown;
        return true;
    }
};

// Fault injection for SymmetricFactor::inertia()'s SparseGetInertia call
// (Accelerate only). SparseGetInertia is a side-effect-free query against an
// already-successful factorization, so unlike the injector above, this one is
// faithful in every scenario: overriding its return code changes nothing
// about the session's own state, only what the query is reported to have
// found.
struct InertiaQueryFaultInjector {
    static inline bool active = false;
    static inline int injected_rc = -1;
};

// Rewrites the inertia evidence of a successful sparse factorization (BOTH backends; read at
// the end of each adapter's evidence builder, after the real report): the counts the backend is
// said to have reported, and its perturbed-pivot count. The factorization, its solves and its
// numerics are untouched. Built for the experimental `ipm.perturbed_pivot_curvature_test`
// (tests/ipm/seam/test_ipm_curvature_test_seams.cpp): MKL Pardiso, after static pivot
// perturbation, reports the inertia of the PERTURBED matrix with a positive perturbed-pivot
// count -- the expected inertia although the true matrix has an extra negative eigenvalue
// (measured on CUTEst STEENBRC/STEENBRE, where the refined solve of the true matrix gave an
// uphill direction). Faithful for a consumer that reads only the evidence and the solve,
// which is all the interior-point inertia test and the curvature test read; NOT faithful for a
// claim about how Pardiso's own refinement behaves on a perturbed factor (the solve here is the
// unperturbed matrix's). `perturbed`: 0 keeps the backend's count, 1 reports
// `perturbed_value`, 2 reports no count (Accelerate's shape).
struct InertiaEvidenceOverride {
    static inline bool active = false;
    static inline std::int64_t report_negative = -1; // >= 0: negative count reported (positive =
                                                     // dim - it, zero = 0); < 0 keeps the counts
    static inline int perturbed = 0;
    static inline std::int64_t perturbed_value = 0;
    static inline int applied = 0; // evidence reports rewritten

    static void reset() {
        active = false;
        report_negative = -1;
        perturbed = 0;
        perturbed_value = 0;
        applied = 0;
    }

    template <class Evidence> static void apply(Evidence &evidence, std::int64_t dim) {
        if (!active)
            return;
        ++applied;
        if (report_negative >= 0) {
            evidence.negative = static_cast<decltype(evidence.negative)>(report_negative);
            evidence.positive = static_cast<decltype(evidence.positive)>(dim - report_negative);
            evidence.zero = 0;
        }
        if (perturbed == 1)
            evidence.perturbed_pivots = static_cast<decltype(evidence.negative)>(perturbed_value);
        else if (perturbed == 2)
            evidence.perturbed_pivots.reset();
    }
};

// NOT a fault injector -- a pure OBSERVER (MKL only), riding the same
// target-wide HVEN_TESTING seam. It never changes behavior --
// SymmetricFactor::analyze() (MKL) records what iparm[1] / iparm[12]
// actually held right after a real, unmodified analyze() call, via
// FactorSession's own unconditional, non-test-gated
// ordering_iparm()/weighted_matching_iparm() accessors (pardiso_session.h).
// `int`, not MKL_INT, keeps this header (shared by both backends' adapter
// TUs) free of any MKL type dependency. Exists solely so a test can assert
// the ordering/weighted_matching don't-write-by-default rule EXECUTES,
// rather than trusting the guarded `if` in FactorSession::analyze by
// inspection alone.
//
// The post_pardisoinit_* fields below serve a related but DISTINCT purpose:
// they pin the linked MKL's pardisoinit defaults for iparm[10]/iparm[33]/
// iparm[18], for iparm[7]/iparm[9], and for iparm[17], as canaries for
// design decisions elsewhere (the BackendDefaultPremise.* tests in
// test_fault_injection.cpp). They cannot be adapter-boundary reads the way
// last_ordering_iparm/last_weighted_matching_iparm are: this session's own
// phase-11 backend call was observed to overwrite iparm[33] and iparm[18]
// with its own output before FactorSession::analyze returns, so a read taken
// after that call answers "what phase 11 left there," not "what pardisoinit
// defaulted this to." Recorded instead at the one line inside the session
// file where the fact is still true -- see docs/testing.md and that file's
// own comment at the capture site.
struct PardisoIparmObserver {
    // reset() before arming an observation keeps a later test whose
    // expected value happens to be 0 from silently passing on stale
    // state left by an earlier analyze().
    static void reset() {
        last_ordering_iparm = 0;
        last_weighted_matching_iparm = 0;
        post_pardisoinit_recorded = false;
        post_pardisoinit_matrix_scaling_iparm = 0;
        post_pardisoinit_cnr_iparm = 0;
        post_pardisoinit_factor_mflops_request_iparm = 0;
        post_pardisoinit_refinement_cap_iparm = 0;
        post_pardisoinit_pivot_perturb_iparm = 0;
        post_pardisoinit_factor_nnz_request_iparm = 0;
        recorded = false;
        ordering_was_written = false;
        ordering_written_value = 0;
        weighted_matching_was_written = false;
        weighted_matching_written_value = 0;
        matrix_scaling_was_written = false;
        matrix_scaling_written_value = 0;
        pivot_strategy_was_written = false;
        pivot_strategy_written_value = 0;
        factorization_algorithm_was_written = false;
        factorization_algorithm_written_value = 0;
        solve_parallelism_was_written = false;
        solve_parallelism_written_value = 0;
        cnr_was_written = false;
        cnr_written_value = 0;
        factor_mflops_was_written = false;
        factor_mflops_written_value = 0;
        max_refinement_was_written = false;
        max_refinement_written_value = 0;
        pivot_perturb_was_written = false;
        pivot_perturb_written_value = 0;
    }
    static inline bool recorded = false;
    static inline int last_ordering_iparm = 0;
    static inline int last_weighted_matching_iparm = 0;

    // The raw array values for iparm[10] (matrix scaling), iparm[33] (CNR
    // thread count), iparm[18] (Mflop-report request code), iparm[7]
    // (full-solve refinement cap), iparm[9] (pivot perturbation exponent),
    // and iparm[17] (factor-nonzero-count request) EXACTLY as pardisoinit
    // left them -- captured inside FactorSession::analyze before that
    // function's own phase-11 call runs. iparm[7]/iparm[9] extend the same
    // deviation because they are the entries the max_refinement_iters /
    // pivot_perturb_exp don't-write states inherit; iparm[17] extends it
    // once more because that entry is written UNCONDITIONALLY by analyze()
    // a few lines later, and the argument that the write is delta-free
    // rests on pardisoinit having already put the same value (-1)
    // there -- a premise only a read taken before the write can check.
    // `post_pardisoinit_recorded` is a separate flag from `recorded` above:
    // the two are set at different lines, so a test using only one of the
    // two pairs still gets an honest "did this actually run" signal for the
    // half it uses.
    static inline bool post_pardisoinit_recorded = false;
    static inline int post_pardisoinit_matrix_scaling_iparm = 0;
    static inline int post_pardisoinit_cnr_iparm = 0;
    static inline int post_pardisoinit_factor_mflops_request_iparm = 0;
    static inline int post_pardisoinit_refinement_cap_iparm = 0;
    static inline int post_pardisoinit_pivot_perturb_iparm = 0;
    static inline int post_pardisoinit_factor_nnz_request_iparm = 0;

    // The DID-THE-WRITE-EXECUTE observable.
    //
    // The value-level fields above cannot always settle the
    // don't-write-by-default claim: on some MKL versions pardisoinit's own
    // iparm[1] default equals one of the three non-default values Ordering
    // can request, so "left it alone" and "wrote exactly that value"
    // produce identical arrays and no after-the-fact read can tell them
    // apart. These four fields close it outright and version-independently.
    // They are set at the two guarded write sites inside
    // FactorSession::analyze and nowhere else, so the DEFAULT case can
    // assert `ordering_was_written == false`: a claim about whether an
    // assignment executed, which no backend default can make vacuous. The
    // non-default cases assert `true` plus the value written.
    //
    // These are the ONE place this project instruments INSIDE an MPL-derived
    // file rather than at the adapter boundary beside it -- a sanctioned
    // deviation, because the fact being observed is the execution of a
    // statement that leaves no trace anywhere outside the function
    // containing it. See docs/testing.md for the reasoning.
    static inline bool ordering_was_written = false;
    static inline int ordering_written_value = 0;
    static inline bool weighted_matching_was_written = false;
    static inline int weighted_matching_written_value = 0;

    // The same did-the-write-execute pair for the option set's five other
    // guarded iparm writes -- matrix_scaling (iparm[10]), pivot_strategy
    // (iparm[20]), factorization_algorithm (iparm[23]), solve_parallelism
    // (iparm[24]), cnr_threads (iparm[33]) -- plus the Mflop-evidence
    // request (iparm[18], gated on Options::collect_factor_mflops; the
    // sibling iparm[17] write is UNCONDITIONAL, so it carries no flag
    // here). Carried for every knob for symmetry and the same
    // mutation-resistance, not because every one is independently known to
    // be ambiguous at the value level on the MKL currently linked. Each
    // entry gets its OWN flag pair -- none shares with any other,
    // including the iparm[17]/iparm[18] pair an earlier amendment bundled
    // under one flag before the split into an unconditional write (iparm[17])
    // and this remaining guarded write (iparm[18]).
    static inline bool matrix_scaling_was_written = false;
    static inline int matrix_scaling_written_value = 0;
    static inline bool pivot_strategy_was_written = false;
    static inline int pivot_strategy_written_value = 0;
    static inline bool factorization_algorithm_was_written = false;
    static inline int factorization_algorithm_written_value = 0;
    static inline bool solve_parallelism_was_written = false;
    static inline int solve_parallelism_written_value = 0;
    static inline bool cnr_was_written = false;
    static inline int cnr_written_value = 0;
    // The written VALUE, not just whether the write ran -- the same pair
    // shape as every knob above, so "iparm[18] was written to the exact
    // contract constant Pardiso expects (-1)" is asserted directly rather
    // than inferred from the flag alone.
    static inline bool factor_mflops_was_written = false;
    static inline int factor_mflops_written_value = 0;

    // The same did-the-write-execute pair for the two writes the
    // don't-write-state amendment turned conditional: max_refinement_iters
    // (iparm[7]) and pivot_perturb_exp (iparm[9]). Unlike every knob above,
    // these two default to WRITTEN (0 / 8), so the default-Options act pins
    // asserts the flags TRUE with those values -- byte-identity of a
    // default-constructed Options' writes -- and the nullopt case asserts
    // them FALSE, the don't-write act no boundary read can pin (pardisoinit's
    // own values for both entries are exactly what a no-op write would also
    // leave there).
    static inline bool max_refinement_was_written = false;
    static inline int max_refinement_written_value = 0;
    static inline bool pivot_perturb_was_written = false;
    static inline int pivot_perturb_written_value = 0;
};

// NOT a fault injector either -- a second pure OBSERVER (MKL only), taken at
// the ADAPTER BOUNDARY this project prefers, in symmetric_factor_mkl.cpp,
// immediately before a solve hands the session's own solve() the buffers; it
// reads the count through FactorSession's ordinary, non-test-gated config()
// accessor (pardiso_session.h).
//
// READ THE NAME LITERALLY. What is recorded is the count STORED IN THE
// SESSION CONFIG at the moment of a backend call -- not a measurement of
// what MKL then ran at. This observer would report the same values if the
// thread scope inside the session were deleted outright; it is not, and
// cannot be, evidence that the scope engages.
//
// It exists for the rule that one analysis has one count (session_threads,
// symmetric_factor_mkl.cpp): the analysis, factorize() and the solves of a session
// are all issued on it, set_threads() reaches it only through a new analysis, and no
// count is above the cap. None of that has a public observable. The rest of
// the claim is carried by traced data flow (every phase reaches the backend
// through the one run_phase call site, which constructs its thread scope
// from this same field) and by behavioural coverage of the scope itself in
// tests/linear/test_symmetric_factor.cpp -- so closing the seam from inside
// the session file would be a deviation bought for one already-covered
// line, and is not taken.
struct ThreadCountObserver {
    static void reset() {
        recorded = false;
        last_config_num_threads = -1;
        last_call_num_threads = -1;
        analysis_config_num_threads = -1;
        factorize_config_num_threads = -1;
    }

    // -1 rather than 0 as the unset value: 0 is a REAL count here (it means
    // "leave the backend's own default alone"), so a zero-initialized field
    // would be indistinguishable from an observation of it.
    static inline bool recorded = false;

    // The session config's num_threads as it stood when the last observed
    // backend solve was issued. Named for what it is -- see the literal-name
    // paragraph above.
    static inline int last_config_num_threads = -1;

    // The count that same solve asked MKL for: one where the analysis is spent.
    static inline int last_call_num_threads = -1;

    // The same field as the last symbolic phase and the last factorize() on the platform
    // session were issued; -1 until one was. The dense arm's fallback is not seen here,
    // its solves are.
    static inline int analysis_config_num_threads = -1;
    static inline int factorize_config_num_threads = -1;
};

// NOT a fault injector either -- a read-only OBSERVER (both backends), taken at
// the helper's own boundary in dense_cholesky.cpp, immediately before the
// LAPACK call; it records the count dense_cholesky() was handed.
//
// READ THE NAME LITERALLY. What is recorded is the `threads` argument passed to
// dense_cholesky(), not a measurement of what LAPACK then ran at. This observer
// would report the same values if the scope inside dense_cholesky were deleted
// outright; it is not, and cannot be, evidence that the scope engages.
//
// It exists so a test can ask that a configured thread count reaches the dense
// Cholesky call.
struct DenseCholeskyObserver {
    static void reset() {
        recorded = false;
        last_threads = -1;
    }

    // -1 rather than 0 as the unset value: 0 is a REAL count here (it means
    // "leave the backend's own default alone"), so a zero-initialized field
    // would be indistinguishable from an observation of it.
    static inline bool recorded = false;

    static inline int last_threads = -1;
};

} // namespace hven::linear::detail::testing

#endif // HVEN_TESTING
