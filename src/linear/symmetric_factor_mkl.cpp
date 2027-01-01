// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The MKL Pardiso backend for SymmetricFactor / Factorization. Compiled on
// the platforms whose sparse backend is MKL (see src/CMakeLists.txt); the
// Apple Accelerate backend implements the same header in its own TU.
//
// Everything Pardiso-shaped lives one layer down, in FactorSession (the
// concrete definition this TU gives to hven/linear/symmetric_factor.h's
// backend-neutral forward declaration -- see
// hven/detail/linear/pardiso_session.h): this TU owns the contract --
// validation, pattern-hash discipline, counters, epochs, the entitlement
// rules around shared sessions -- and none of the backend's vocabulary.

#include <algorithm>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <utility>

#include <fmt/format.h>

#include <hven/core/errors.h>
#include <hven/core/pattern_hash.h>
#include <hven/detail/core/finite_screen.h>
#include <hven/detail/linear/analysis_key.h>
#include <hven/detail/linear/analysis_tally.h>
#include <hven/detail/linear/dense_session.h>
#include <hven/detail/linear/fault_injection.h>
#include <hven/detail/linear/non_finite_values.h>
#include <hven/detail/linear/pardiso_session.h>
#include <hven/detail/linear/thread_scope.h>
#include <hven/linear/symmetric_factor.h>

#ifndef HVEN_MKL_NO_OPENMP
// Questions to the OpenMP runtime that MKL opens its parallel regions with, which hven links with
// MKL. Declared here because an MKL installation need not have the header.
extern "C" {
int omp_get_active_level(void);
int omp_get_dynamic(void);
int omp_get_max_active_levels(void);
int omp_get_thread_limit(void);
}
#endif

namespace {

// THE VALUE SCREEN. No backend is given a NaN or an infinite entry: what a
// sparse backend does with one is not defined. Reads bits, so no floating-point
// mode folds it away.
bool values_finite(const hven::SpMatRM &A) {
    return hven::detail::all_finite(A.valuePtr(), static_cast<std::size_t>(A.nonZeros()));
}

// THE BACKEND'S OWN FAILURE, AS BackendError (M8 B5). The session layer
// reports a failed symbolic analysis or solve -- the backend's error code in
// the message -- as std::runtime_error; this adapter is where hven's contract
// (core/errors.h) names it, so a caller catches every runtime failure hven
// raises in one hven::Error clause. The message is the session's,
// unchanged. Zero cost unless the backend fails.
template <class Call> void backend_call(Call &&call) {
    try {
        call();
    } catch (const hven::BackendError &) {
        throw;
    } catch (const std::runtime_error &e) {
        throw hven::BackendError(e.what());
    }
}

// The symbolic phase on `session`; throws hven::BackendError when it fails.
void analyze_session(hven::linear::detail::FactorSession &session, const hven::SpMatRM &A) {
#ifdef HVEN_TESTING
    // See AnalyzeFaultInjector's own doc comment (fault_injection.h) for why
    // the symbolic phase needs an injector at all. Raised INSTEAD of the
    // backend call and before anything is committed, so the engine is left
    // exactly as it was -- the same guarantee a real symbolic failure carries.
    if (hven::linear::detail::testing::AnalyzeFaultInjector::active) {
        const int code = hven::linear::detail::testing::AnalyzeFaultInjector::injected_backend_code;
        throw hven::BackendError(fmt::format(
            "SymmetricFactor::analyze: symbolic analysis failed, backend error {}", code));
    }
    hven::linear::detail::testing::ThreadCountObserver::analysis_config_num_threads =
        session.config().num_threads;
#endif
    backend_call([&] { session.analyze(A); });

#ifdef HVEN_TESTING
    // Pure observation, not injection -- see PardisoIparmObserver's own doc
    // comment (fault_injection.h) for why this is the ordering/
    // weighted_matching don't-write-by-default rule's only executable
    // coverage. Reads the accessors unconditionally: they are real,
    // non-test-gated FactorSession API (pardiso_session.h), so this branch's
    // only effect is recording their result into a testing-only struct.
    hven::linear::detail::testing::PardisoIparmObserver::recorded = true;
    hven::linear::detail::testing::PardisoIparmObserver::last_ordering_iparm =
        session.ordering_iparm();
    hven::linear::detail::testing::PardisoIparmObserver::last_weighted_matching_iparm =
        session.weighted_matching_iparm();
#endif
}

// The refusal of a matrix with a NaN or an infinite entry.
hven::linear::FactorizeOutcome refused_values(hven::linear::FactorArm arm) {
    hven::linear::FactorizeOutcome outcome;
    outcome.status = hven::linear::FactorizeOutcome::Status::kBackendError;
    outcome.backend_code = hven::linear::detail::kNonFiniteValues;
    outcome.arm = arm;
    return outcome;
}

// analyze() was given non-finite values and left the symbolic phase to factorize():
// the session exists and has no dimension yet.
bool analysis_owed(const hven::linear::detail::FactorSession &session, const hven::SpMatRM &A) {
    return session.dim() == 0 && A.rows() > 0;
}

// Whether the last factorization was refused for its values, read from the engine's
// numerics_refused_ and refused_epoch_ (a refused handle's epoch is never 0).
bool refused_for_values(bool numerics_refused, std::uint64_t refused_epoch) {
    return numerics_refused && refused_epoch == 0;
}

} // namespace

namespace hven::linear {

namespace {

// Maps SymmetricFactor::Options::Ordering onto the raw iparm[1] override
// PardisoConfig carries (std::nullopt = don't write, matching
// Ordering::kBackendDefault exactly). Written as an explicit switch, not a
// bare cast, so a future Ordering value fails loudly here rather than
// writing an unintended iparm entry.
//
// pardisoinit's own iparm[1] default has CHANGED across MKL versions
// (2 on 2025.3; 3 on 2026.0/2026.1), so kBackendDefault floats with the
// linked MKL, and kParallelNestedDissection coincides with the current
// default — a behavioral no-op on this MKL. Naming a non-default value
// is therefore how a caller PINS the ordering against version drift;
// that is the option's purpose, not an oversight.
std::optional<int> pardiso_ordering_code(SymmetricFactor::Options::Ordering ordering) {
    switch (ordering) {
    case SymmetricFactor::Options::Ordering::kBackendDefault:
        return std::nullopt;
    case SymmetricFactor::Options::Ordering::kMinimumDegree:
        return 0;
    case SymmetricFactor::Options::Ordering::kNestedDissection:
        return 2;
    case SymmetricFactor::Options::Ordering::kParallelNestedDissection:
        return 3;
    }
    throw std::invalid_argument(fmt::format("SymmetricFactor: unknown Options::Ordering value ({})",
                                            static_cast<int>(ordering)));
}

// The inverse of pardiso_ordering_code, for adopt() round-tripping a
// session's stored PardisoConfig back into an Options value.
SymmetricFactor::Options::Ordering pardiso_ordering_of(std::optional<int> code) {
    if (!code.has_value()) {
        return SymmetricFactor::Options::Ordering::kBackendDefault;
    }
    switch (*code) {
    case 0:
        return SymmetricFactor::Options::Ordering::kMinimumDegree;
    case 2:
        return SymmetricFactor::Options::Ordering::kNestedDissection;
    case 3:
        return SymmetricFactor::Options::Ordering::kParallelNestedDissection;
    default:
        throw std::invalid_argument(
            fmt::format("SymmetricFactor::adopt: unrecognized stored ordering code ({})", *code));
    }
}

// Maps SymmetricFactor::Options::PivotStrategy onto the raw iparm[20]
// override PardisoConfig carries (std::nullopt = nothing chosen, see
// kBackendDefault exactly). Explicit switch, not a bare cast, for the same
// reason pardiso_ordering_code is one. The four non-default codes are
// EXACTLY Intel's own documented iparm[20] values -- see PivotStrategy's
// own doc comment in symmetric_factor.h for the citation.
std::optional<int> pardiso_pivot_strategy_code(SymmetricFactor::Options::PivotStrategy strategy) {
    using PivotStrategy = SymmetricFactor::Options::PivotStrategy;
    switch (strategy) {
    case PivotStrategy::kBackendDefault:
        return std::nullopt;
    case PivotStrategy::kOneByOne:
        return 0;
    case PivotStrategy::kTwoByTwo:
        return 1;
    case PivotStrategy::kOneByOneNoAutoRefine:
        return 2;
    case PivotStrategy::kTwoByTwoNoAutoRefine:
        return 3;
    }
    throw std::invalid_argument(fmt::format(
        "SymmetricFactor: unknown Options::PivotStrategy value ({})", static_cast<int>(strategy)));
}

// The inverse of pardiso_pivot_strategy_code, for adopt() round-tripping.
SymmetricFactor::Options::PivotStrategy pardiso_pivot_strategy_of(std::optional<int> code) {
    using PivotStrategy = SymmetricFactor::Options::PivotStrategy;
    if (!code.has_value()) {
        return PivotStrategy::kBackendDefault;
    }
    switch (*code) {
    case 0:
        return PivotStrategy::kOneByOne;
    case 1:
        return PivotStrategy::kTwoByTwo;
    case 2:
        return PivotStrategy::kOneByOneNoAutoRefine;
    case 3:
        return PivotStrategy::kTwoByTwoNoAutoRefine;
    default:
        throw std::invalid_argument(fmt::format(
            "SymmetricFactor::adopt: unrecognized stored pivot strategy code ({})", *code));
    }
}

// Maps SymmetricFactor::Options::SolveParallelism onto the raw iparm[24]
// override PardisoConfig carries (std::nullopt = nothing chosen, see
// config_from for what is written then). The three non-default codes are EXACTLY
// Intel's own documented iparm[24] values -- see SolveParallelism's own
// doc comment in symmetric_factor.h for the citation and for why this is
// an enum rather than a bool.
std::optional<int> pardiso_solve_parallelism_code(SymmetricFactor::Options::SolveParallelism mode) {
    using SolveParallelism = SymmetricFactor::Options::SolveParallelism;
    switch (mode) {
    case SolveParallelism::kBackendDefault:
        return std::nullopt;
    case SolveParallelism::kAdaptivePartitioning:
        return 0;
    case SolveParallelism::kSequential:
        return 1;
    case SolveParallelism::kMatrixPartitionParallel:
        return 2;
    }
    throw std::invalid_argument(fmt::format(
        "SymmetricFactor: unknown Options::SolveParallelism value ({})", static_cast<int>(mode)));
}

// The inverse of pardiso_solve_parallelism_code, for adopt() round-tripping.
SymmetricFactor::Options::SolveParallelism pardiso_solve_parallelism_of(std::optional<int> code) {
    using SolveParallelism = SymmetricFactor::Options::SolveParallelism;
    if (!code.has_value()) {
        return SolveParallelism::kBackendDefault;
    }
    switch (*code) {
    case 0:
        return SolveParallelism::kAdaptivePartitioning;
    case 1:
        return SolveParallelism::kSequential;
    case 2:
        return SolveParallelism::kMatrixPartitionParallel;
    default:
        throw std::invalid_argument(fmt::format(
            "SymmetricFactor::adopt: unrecognized stored solve parallelism code ({})", *code));
    }
}

// Maps SymmetricFactor::Options::FactorizationAlgorithm onto the raw
// iparm[23] override PardisoConfig carries (std::nullopt = don't write,
// matching kBackendDefault exactly).
std::optional<int>
pardiso_factorization_algorithm_code(SymmetricFactor::Options::FactorizationAlgorithm algorithm) {
    using FactorizationAlgorithm = SymmetricFactor::Options::FactorizationAlgorithm;
    switch (algorithm) {
    case FactorizationAlgorithm::kBackendDefault:
        return std::nullopt;
    case FactorizationAlgorithm::kClassic:
        return 0;
    case FactorizationAlgorithm::kTwoLevel:
        return 1;
    }
    throw std::invalid_argument(
        fmt::format("SymmetricFactor: unknown Options::FactorizationAlgorithm value ({})",
                    static_cast<int>(algorithm)));
}

// The inverse of pardiso_factorization_algorithm_code, for adopt()
// round-tripping.
SymmetricFactor::Options::FactorizationAlgorithm
pardiso_factorization_algorithm_of(std::optional<int> code) {
    using FactorizationAlgorithm = SymmetricFactor::Options::FactorizationAlgorithm;
    if (!code.has_value()) {
        return FactorizationAlgorithm::kBackendDefault;
    }
    switch (*code) {
    case 0:
        return FactorizationAlgorithm::kClassic;
    case 1:
        return FactorizationAlgorithm::kTwoLevel;
    default:
        throw std::invalid_argument(fmt::format(
            "SymmetricFactor::adopt: unrecognized stored factorization algorithm code ({})",
            *code));
    }
}

// The thread-count rule, applied by the constructor to Options::threads
// and again by the live setter -- one function so the two cannot drift into
// accepting different values. `where` is the entry point the message names,
// which is the only thing that differs between the two callers.
void validate_num_threads(int num_threads, const char *where) {
    if (num_threads < 0) {
        throw std::invalid_argument(
            fmt::format("{}: num_threads must be >= 0 (0 means the backend default), got {}", where,
                        num_threads));
    }
}

// The threads an MKL call issued HERE can count on, at most kMaxFactorizationThreads. One wherever
// MKL's OpenMP runtime may give a parallel region fewer threads than it asks for, or not the same
// number each time: inside an active region, where regions share one limit if they may nest at all;
// where no region is allowed; and where the runtime adjusts the number itself (OMP_DYNAMIC). MKL
// does not say so: mkl_get_max_threads() names the count it was given. A region of another OpenMP
// runtime is not seen here, nor by MKL, which then opens its own.
int available_threads() {
#ifdef HVEN_MKL_NO_OPENMP
    return 1;
#else
    if (omp_get_active_level() > 0 || omp_get_max_active_levels() < 1 || omp_get_dynamic() != 0) {
        return 1;
    }
    return std::clamp(omp_get_thread_limit(), 1, detail::kMaxFactorizationThreads);
#endif
}

// ONE COUNT PER ANALYSIS. A session is built on the count this names and keeps it for
// every phase: with MKL 2026.2 a factorization on fewer threads than its analysis had run
// on was observed to be wrong, to crash or not to end, and after an analysis on one thread
// one on several took as long as on one. Another count takes another analysis (count_moved),
// on a session of its own and BEFORE the factorization: after one factorization on fewer
// threads the later ones of that session, on the old count again, were wrong as well. A solve
// on fewer threads than the session's count spends the analysis too, so the next factorization
// after it takes a new one.
// 0 is the calling thread's MKL count NOW; no count is above what a call can count on here.
int session_threads(int requested) {
    return std::clamp(requested > 0 ? requested : mkl_get_max_threads(), 1, available_threads());
}

// Whether a factorization under `opts` would now run on another count than the one
// `session` was analyzed on, or on an analysis a solve has spent.
bool count_moved(const detail::FactorSession &session, const SymmetricFactor::Options &opts) {
    return session.analysis_spent() ||
           session.config().num_threads != session_threads(opts.threads);
}

// A solve on fewer threads than the session's count spends its analysis (never taken
// back), so the next factorization takes a new one.
void note_solve_threads(const detail::FactorSession &session) {
    if (available_threads() < session.config().num_threads) {
        session.spend_analysis();
    }
}

detail::PardisoConfig config_from(const SymmetricFactor::Options &opts) {
    detail::PardisoConfig cfg;
    // Real symmetric indefinite. Only kLdlt reaches here -- the constructor
    // rejects the kinds whose backend paths have not landed.
    cfg.mtype = -2;
    cfg.num_threads = session_threads(opts.threads);
    cfg.pivot_perturb_exp = opts.pivot_perturbation_exponent;
    cfg.max_refinement_iters = opts.max_refinement_steps;
    cfg.ordering = pardiso_ordering_code(opts.ordering);
    cfg.weighted_matching = opts.weighted_matching;
    cfg.matrix_scaling = opts.matrix_scaling;
    cfg.pivot_strategy = pardiso_pivot_strategy_code(opts.pivot_strategy);
    cfg.factorization_algorithm =
        pardiso_factorization_algorithm_code(opts.factorization_algorithm);
    cfg.solve_parallelism = pardiso_solve_parallelism_code(opts.solve_parallelism);
    // Where the caller chose nothing and the session has several threads, the forward and backward
    // solve is serial: with weighted matching, a parallel solve with one right-hand side was
    // observed to be wrong from 4 threads up on a few matrices whose factorization was right, with
    // no error code (MKL 2025.3 to 2026.3). One thread writes nothing.
    if (!cfg.solve_parallelism.has_value() && cfg.num_threads > 1) {
        cfg.solve_parallelism =
            pardiso_solve_parallelism_code(SymmetricFactor::Options::SolveParallelism::kSequential);
    }
    // The session's count and no other: the symbolic phase plans for it, and a count of 8 was
    // observed to be wrong on fewer threads too.
    cfg.cnr_threads = opts.conditional_reproducibility_threads > 0 ? cfg.num_threads : 0;
    cfg.collect_factor_mflops = opts.collect_factor_mflops;
    return cfg;
}

// Validates the whole input convention in one pass: compressed, square,
// non-empty, upper triangle only, and a structurally present diagonal in
// every row.
//
// The last two are not decoration. Pardiso reads an upper-triangle CSR and
// requires every diagonal entry to exist in the pattern even where its value
// is zero; handed a matrix that violates either, it does not report a clean
// error, it computes something else. Checking costs one pass over the stored
// entries, once per symbolic analysis.
void validate_upper_csr(const SpMatRM &A) {
    if (!A.isCompressed()) {
        throw std::invalid_argument(
            fmt::format("SymmetricFactor::analyze: matrix must be compressed (call "
                        "A.makeCompressed() first) -- got a {}x{} matrix with {} stored entries",
                        A.rows(), A.cols(), A.nonZeros()));
    }
    if (A.rows() != A.cols()) {
        throw std::invalid_argument(fmt::format(
            "SymmetricFactor::analyze: matrix must be square, got {}x{}", A.rows(), A.cols()));
    }
    if (A.rows() == 0) {
        throw std::invalid_argument(
            "SymmetricFactor::analyze: matrix must be non-empty, got a 0x0 matrix");
    }

    const auto *outer = A.outerIndexPtr();
    const auto *inner = A.innerIndexPtr();
    const Index rows = static_cast<Index>(A.rows());

    for (Index i = 0; i < rows; ++i) {
        bool has_diagonal = false;
        for (Index k = static_cast<Index>(outer[i]); k < static_cast<Index>(outer[i + 1]); ++k) {
            const Index j = static_cast<Index>(inner[k]);
            if (j < i) {
                throw std::invalid_argument(fmt::format(
                    "SymmetricFactor::analyze: matrix stores an entry at ({}, {}), below the "
                    "diagonal -- this surface takes the UPPER TRIANGLE of a symmetric matrix only",
                    i, j));
            }
            if (j == i) {
                has_diagonal = true;
            }
        }
        if (!has_diagonal) {
            throw std::invalid_argument(fmt::format(
                "SymmetricFactor::analyze: row {} has no diagonal entry in its sparsity pattern -- "
                "the backend requires a structural diagonal in every row, even where the value is "
                "zero (insert an explicit zero)",
                i));
        }
    }
}

// Builds the inertia evidence for a session's current factorization.
//
// The MKL column of the backend semantics table, in code: Pardiso reports the
// positive and negative counts and nothing else, so the zero class is derived
// by subtraction and flagged as derived; the perturbed-pivot counter is
// always present after a successful factorization on this backend, so it is
// reported as a value, never as an absence.
InertiaEvidence evidence_of(const detail::FactorSession &session) {
    InertiaEvidence evidence;
    evidence.state = InertiaEvidence::State::kObserved;
    evidence.positive = session.num_pos_eigs();
    evidence.negative = session.num_neg_eigs();
    evidence.zero = session.dim() - evidence.positive - evidence.negative;
    evidence.zero_is_derived = true;
    evidence.perturbed_pivots = session.num_perturbed_pivots();
#ifdef HVEN_TESTING
    detail::testing::InertiaEvidenceOverride::apply(evidence, session.dim());
#endif
    return evidence;
}

// Builds the factor-size evidence for a session's current factorization.
// Called only from factorize()'s success branch -- see FactorEvidence's own
// doc comment (symmetric_factor.h) for why this evidence lives on
// FactorizeOutcome rather than being recomputed per solve.
//
// The MKL column of the FactorEvidence semantics table, in code:
// factor_nonzeros is UNCONDITIONAL (session.factor_nonzeros() is always
// meaningful once has_numerics() is true -- see that accessor's own doc
// comment); factor_mflops is present only when
// Options::collect_factor_mflops requested it (session.has_factor_mflops());
// factor_size_bytes stays std::nullopt unconditionally on this backend,
// which reports an entry count and (opt-in) a cost estimate instead, never
// a byte size.
FactorEvidence factor_evidence_of(const detail::FactorSession &session) {
    FactorEvidence evidence;
    evidence.factor_nonzeros = session.factor_nonzeros();
    if (session.has_factor_mflops()) {
        evidence.factor_mflops = session.factor_mflops();
    }
    return evidence;
}

#ifdef HVEN_TESTING
// Records the thread count STORED IN THE SESSION CONFIG as the backend call
// about to run is issued, and the count FactorSession::run_phase's own thread
// scope asks for; not a measurement of what MKL then ran at. See
// ThreadCountObserver (fault_injection.h) for exactly what that does and
// does not establish. A boundary read through FactorSession's ordinary
// config() accessor; compiles to nothing outside the fault-injection test
// target.
void record_config_thread_count(const detail::FactorSession &session) {
    detail::testing::ThreadCountObserver::recorded = true;
    detail::testing::ThreadCountObserver::last_config_num_threads = session.config().num_threads;
    detail::testing::ThreadCountObserver::last_call_num_threads = session.call_threads();
}
#endif

// Shared solve bodies: SymmetricFactor and Factorization differ in who may
// call them, not in what they do.
SolveInfo run_solve(const detail::FactorSession &session, ConstMatRef RHS, MatRef X,
                    const char *what) {
    if (RHS.rows() != session.dim()) {
        throw std::invalid_argument(
            fmt::format("SymmetricFactor::{}: right-hand side has {} rows, the factorization's "
                        "dimension is {}",
                        what, RHS.rows(), session.dim()));
    }
    if (X.rows() != RHS.rows() || X.cols() != RHS.cols()) {
        throw std::invalid_argument(fmt::format(
            "SymmetricFactor::{}: solution is {}x{} but the right-hand side is {}x{} -- "
            "shapes must match",
            what, X.rows(), X.cols(), RHS.rows(), RHS.cols()));
    }
    if (X.cols() == 0) {
        return SolveInfo{}; // nothing to solve; never reaches the backend
    }

    // Pardiso needs contiguous column-major buffers and cannot solve in
    // place, so the right-hand side is always copied. The solution buffer is
    // only copied when X is a strided view into a larger matrix.
    Mat rhs_buffer = RHS;
    const bool x_contiguous = X.cols() == 1 || X.outerStride() == X.rows();
    Mat scratch;
    double *target = nullptr;
    if (x_contiguous) {
        target = X.data();
    } else {
        scratch.resize(X.rows(), X.cols());
        target = scratch.data();
    }

    note_solve_threads(session);
#ifdef HVEN_TESTING
    record_config_thread_count(session);
#endif
    backend_call([&] {
#ifdef HVEN_TESTING
        detail::testing::SolveThrowInjector::visit_session();
#endif
        session.solve(rhs_buffer.data(), target, static_cast<Index>(X.cols()));
    });
    const Index refined = static_cast<Index>(session.refinement_iters());
    detail::SolveTally::record(static_cast<Index>(X.cols()), refined);

    if (!x_contiguous) {
        X = scratch;
    }

    SolveInfo info;
    info.refinement_steps = session.refinement_iters();
    return info;
}

SolveInfo run_solve(const detail::FactorSession &session, ConstVecRef rhs, VecRef x,
                    const char *what) {
    if (rhs.size() != session.dim()) {
        throw std::invalid_argument(
            fmt::format("SymmetricFactor::{}: right-hand side has {} entries, the factorization's "
                        "dimension is {}",
                        what, rhs.size(), session.dim()));
    }
    if (x.size() != rhs.size()) {
        throw std::invalid_argument(
            fmt::format("SymmetricFactor::{}: solution has {} entries but the right-hand side has "
                        "{} -- sizes must match",
                        what, x.size(), rhs.size()));
    }

    Vec rhs_buffer = rhs;
    note_solve_threads(session);
#ifdef HVEN_TESTING
    record_config_thread_count(session);
#endif
    backend_call([&] {
#ifdef HVEN_TESTING
        detail::testing::SolveThrowInjector::visit_session();
#endif
        session.solve(rhs_buffer.data(), x.data(), 1);
    });
    detail::SolveTally::record(1, static_cast<Index>(session.refinement_iters()));

    SolveInfo info;
    info.refinement_steps = session.refinement_iters();
    return info;
}

int pardiso_phase_of(SymmetricFactor::SolvePhase phase) {
    switch (phase) {
    case SymmetricFactor::SolvePhase::kForward:
        return 331;
    case SymmetricFactor::SolvePhase::kDiagonal:
        return 332;
    case SymmetricFactor::SolvePhase::kBackward:
        return 333;
    }
    throw std::invalid_argument(fmt::format(
        "SymmetricFactor::solve_partial: unknown solve phase ({})", static_cast<int>(phase)));
}

#ifdef HVEN_TESTING
// DenseSolveFaultInjector's wound (fault_injection.h) on one dense solve's
// answer, keyed on the numerics the solve ran on. Compiles to nothing outside
// the HVEN_TESTING targets.
template <typename Out> void wound_dense_solve(const detail::DenseSession &dense, Out &&X) {
    const double f =
        detail::testing::DenseSolveFaultInjector::factor_for(dense.session_id(), dense.epoch());
    if (f != 1.0) {
        X *= f;
    }
}
#endif

} // namespace

// SymmetricFactor

SymmetricFactor::SymmetricFactor(Options opts) : opts_(opts) {
    if (opts_.decomposition != Decomposition::kLdlt) {
        throw std::logic_error(fmt::format(
            "SymmetricFactor: decomposition {} is not a Decomposition value (kLdlt is the one)",
            static_cast<int>(opts_.decomposition)));
    }
    validate_num_threads(opts_.threads, "SymmetricFactor");
    // A present value is validated; std::nullopt is the don't-write state
    // (leave the backend's own default in force) and needs no range check.
    if (opts_.pivot_perturbation_exponent.has_value() && *opts_.pivot_perturbation_exponent < 0) {
        throw std::invalid_argument(fmt::format(
            "SymmetricFactor: pivot_perturbation_exponent must be >= 0 (or std::nullopt to "
            "leave the backend's own default in force), got {}",
            *opts_.pivot_perturbation_exponent));
    }
    if (opts_.max_refinement_steps.has_value() && *opts_.max_refinement_steps < 0) {
        throw std::invalid_argument(
            fmt::format("SymmetricFactor: max_refinement_steps must be >= 0 (or std::nullopt to "
                        "leave the backend's own default in force), got {}",
                        *opts_.max_refinement_steps));
    }
    if (opts_.conditional_reproducibility_threads < 0) {
        throw std::invalid_argument(
            fmt::format("SymmetricFactor: conditional_reproducibility_threads must be >= 0 (0 "
                        "means CNR mode is off), got {}",
                        opts_.conditional_reproducibility_threads));
    }

    // accelerate_zero_tol is Accelerate's own knob (it overrides
    // Accelerate's zeroTolerance directly); MKL has no zeroTolerance
    // concept for it to override, so a present value here would otherwise be
    // silently ignored on this backend.
    if (opts_.accelerate_zero_tol.has_value()) {
        throw std::invalid_argument(fmt::format(
            "SymmetricFactor: Options::accelerate_zero_tol is an Accelerate-only option and "
            "has no MKL equivalent -- requires std::nullopt on this backend, got {}",
            *opts_.accelerate_zero_tol));
    }

    // --- documented MKL option interactions, validated rather than left
    // for Pardiso to silently ignore ---
    //
    // Matrix scaling requires weighted matching on this backend's matrix
    // type. Intel (oneMKL Developer Reference, "pardiso iparm Parameter",
    // the iparm[10] entry) states a CAPABILITY condition for symmetric
    // indefinite matrices -- distinct from the separate advisory
    // recommendation two sentences later: "The scaling can also be used
    // for symmetric indefinite matrices (mtype = -2, mtype = -4, mtype =
    // 6) when the symmetric weighted matchings are applied (iparm[12] =
    // 1)." This class (mtype = -2) is the ONLY one this session ever
    // builds (see config_from() above), so the capability condition
    // applies unconditionally here.
    if (opts_.matrix_scaling && !opts_.weighted_matching) {
        throw std::invalid_argument(fmt::format(
            "SymmetricFactor: matrix_scaling == true requires weighted_matching == true -- Intel "
            "documents scaling for symmetric indefinite matrices (mtype = -2, this class's own "
            "matrix type) as usable only when symmetric weighted matching is applied (iparm[12] = "
            "1), got matrix_scaling = true, weighted_matching = {}",
            opts_.weighted_matching));
    }

    // CNR mode requires nested-dissection ordering. Intel (oneMKL Developer
    // Reference, "pardiso iparm Parameter", the iparm[33] entry): "CNR is
    // only available for the in-core version of Intel oneMKL PARDISO and
    // the non-parallel version of the nested dissection algorithm... not
    // set iparm[1] to 3 in order to not use the parallel version of the
    // nested dissection algorithm. Otherwise Intel oneMKL PARDISO does not
    // produce numerically repeatable results even if CNR is enabled." Read
    // literally, the positive requirement names nested dissection
    // specifically (iparm[1] = 2) -- not minimum degree -- so the
    // compatible set is exactly {kNestedDissection}; every other Ordering
    // value, INCLUDING kBackendDefault, throws.
    if (opts_.conditional_reproducibility_threads > 0 &&
        opts_.ordering != Options::Ordering::kNestedDissection) {
        throw std::invalid_argument(fmt::format(
            "SymmetricFactor: conditional_reproducibility_threads > 0 (CNR mode) requires ordering "
            "== "
            "Ordering::kNestedDissection -- Intel documents CNR as reproducible only under the "
            "non-parallel nested dissection algorithm (iparm[1] = 2); every other ordering, "
            "including kBackendDefault, is documented-incompatible or unverified, got "
            "conditional_reproducibility_threads "
            "= {} with a non-kNestedDissection ordering",
            opts_.conditional_reproducibility_threads));
    }

    // The two-level factorization algorithm requires nested-dissection
    // ordering. Intel (same reference, the iparm[23] entry): "NOTE: If a
    // two-level factorization algorithm is chosen (that is, iparm[23]=1),
    // then only nested dissection algorithms are available (iparm[1]=2 or
    // iparm[1]=3)." kBackendDefault and kMinimumDegree both throw.
    if (opts_.factorization_algorithm == Options::FactorizationAlgorithm::kTwoLevel &&
        opts_.ordering != Options::Ordering::kNestedDissection &&
        opts_.ordering != Options::Ordering::kParallelNestedDissection) {
        throw std::invalid_argument(fmt::format(
            "SymmetricFactor: factorization_algorithm == kTwoLevel requires ordering == "
            "kNestedDissection or kParallelNestedDissection -- Intel documents that the two-level "
            "algorithm only supports nested dissection orderings (iparm[1] = 2 or 3), got ordering "
            "= {} (Options::Ordering enum value)",
            static_cast<int>(opts_.ordering)));
    }

    // The two-level factorization algorithm is documented incompatible with
    // scaling and matching. Intel (same reference, the iparm[23] entry):
    // "Disable iparm[10] (scaling) and iparm[12]=1 (matching) when using
    // the two-level factorization algorithm."
    if (opts_.factorization_algorithm == Options::FactorizationAlgorithm::kTwoLevel &&
        (opts_.matrix_scaling || opts_.weighted_matching)) {
        throw std::invalid_argument(fmt::format(
            "SymmetricFactor: factorization_algorithm == kTwoLevel requires matrix_scaling == "
            "false and weighted_matching == false -- Intel documents that scaling and matching "
            "must be disabled when using the two-level factorization algorithm, got matrix_scaling "
            "= {}, weighted_matching = {}",
            opts_.matrix_scaling, opts_.weighted_matching));
    }

    detail::validate_dense_options(opts_);
}

SymmetricFactor::~SymmetricFactor() = default;
SymmetricFactor::SymmetricFactor(SymmetricFactor &&) noexcept = default;
SymmetricFactor &SymmetricFactor::operator=(SymmetricFactor &&) noexcept = default;

void SymmetricFactor::set_threads(int num_threads) {
    // Validated before anything moves, so a rejected count leaves this engine
    // exactly as it was -- the same shape analyze() keeps on a failed
    // symbolic phase.
    validate_num_threads(num_threads, "SymmetricFactor::set_threads");

    // The platform session is left alone: its analysis fixed its count, and the
    // numerics it holds are solved with on that count. The next factorize() finds
    // that the two differ and analyzes again (count_moved).
    opts_.threads = num_threads;
    if (dense_) {
        dense_->set_num_threads(num_threads);
    }
}

int SymmetricFactor::threads() const noexcept {
    // The count as it was set, not the session's: that one is resolved, capped and
    // fixed (session_threads), and a co-owner cannot move it. The dense session's
    // count is live, and a co-owner's set_threads() moves it.
    return dense_ ? dense_->num_threads() : opts_.threads;
}

void SymmetricFactor::analyze(const SpMatRM &A) {
    validate_upper_csr(A);

    // The dense arm is chosen per analyzed pattern. Its session is fresh, like
    // the platform's (outstanding handles keep the old one), and continues the
    // engine's epoch; the fallback session of the old pattern is dropped.
    if (detail::dense_selected(opts_, static_cast<Index>(A.rows()))) {
        auto dense = std::make_shared<detail::DenseSession>(opts_, epoch());
        dense->analyze(A);
        dense_ = std::move(dense);
        dense_active_ = true;
        session_.reset();
        pattern_hash_ = hven::pattern_hash(A);
        has_pattern_ = true;
        numerics_refused_ = false;
        refused_epoch_ = 0;
        ++counters_.analyze_count;
        return;
    }

    // A fresh session per analysis. The alternative -- re-running the
    // symbolic phase in the existing session -- would silently destroy the
    // factorization any outstanding handle is co-owning. Committing the new
    // session only after the backend succeeds also means a failed analysis
    // leaves this engine exactly as it was.
    auto session = std::make_shared<detail::FactorSession>(config_from(opts_), epoch());
    // Values that are not finite never reach the backend: the pattern is taken and
    // the analysis is owed (factorize() performs it).
    const bool finite = values_finite(A);
    if (finite) {
        analyze_session(*session, A);
    }

    session_ = std::move(session);
    dense_.reset();
    dense_active_ = false;
    pattern_hash_ = hven::pattern_hash(A);
    has_pattern_ = true;
    numerics_refused_ = false;
    refused_epoch_ = 0;
    if (finite) {
        ++counters_.analyze_count;
        detail::AnalysisTally::record(
            detail::analysis_key(pattern_hash_, A, opts_, session_->config().num_threads));
    }
}

void SymmetricFactor::check_factorize_input(const SpMatRM &A, PatternCheck check,
                                            const char *what) {
    if (!has_pattern_ || (!session_ && !dense_)) {
        throw std::logic_error(
            fmt::format("SymmetricFactor::{}: called before analyze() (or before adopting a "
                        "factorization that carries a symbolic analysis)",
                        what));
    }
    if (!A.isCompressed()) {
        throw std::invalid_argument(
            fmt::format("SymmetricFactor::{}: matrix must be compressed (call "
                        "A.makeCompressed() first) -- got a {}x{} matrix with {} stored entries",
                        what, A.rows(), A.cols(), A.nonZeros()));
    }

    // The compressed-storage check above runs whatever `check` says: it is a
    // property of the ARGUMENT this call is about to hand the backend, not a
    // re-derivation of something the caller could have tracked. Only the
    // O(nnz) pattern walk below is skippable, and skipping it is counted.
    if (check == PatternCheck::kVerify) {
        ++counters_.pattern_verify_count;
        const std::uint64_t hash = hven::pattern_hash(A);
        if (hash != pattern_hash_) {
            throw std::invalid_argument(fmt::format(
                "SymmetricFactor::{}: the matrix's sparsity pattern (hash {:#018x}) is not "
                "the analyzed one (hash {:#018x}) -- factorize() never re-analyzes another "
                "pattern; call analyze() for a new pattern",
                what, hash, pattern_hash_));
        }
    }

    // THE DENSE-ARM DISPATCH (here, factorize_dense(), factorize_on_platform(),
    // factorize_equilibrated(), retake_on_platform() and the dense
    // branches of share()/adopt()/Factorization) is byte-identical in
    // symmetric_factor_mkl.cpp and symmetric_factor_accelerate.cpp: mirror
    // every edit in both until the registered shared dispatch TU lands.
    //
    // An engine adopted from a platform-session handle of a dense-selected
    // pattern (the emitter's fallback) carries the policy but no dense
    // session: it builds one here, once, so it attempts the dense arm as the
    // emitter would. Seeded with this engine's epoch; not an analyze().
    if (!dense_ && detail::dense_selected(opts_, static_cast<Index>(A.rows()))) {
        validate_upper_csr(A);
        auto dense = std::make_shared<detail::DenseSession>(opts_, epoch());
        dense->analyze(A);
        dense_ = std::move(dense);
    }
}

FactorizeOutcome SymmetricFactor::factorize(const SpMatRM &A, PatternCheck check) {
    check_factorize_input(A, check, "factorize");
    if (dense_) {
        return factorize_dense(A, nullptr);
    }
    if (!values_finite(A)) {
        numerics_refused_ = true;
        refused_epoch_ = 0;
        return refused_values(FactorArm::kSparse);
    }
    if (count_moved(*session_, opts_)) {
        // The analysis is owed again, on the new count. Handles keep the old session.
        session_ = std::make_shared<detail::FactorSession>(config_from(opts_), epoch());
    }
    if (analysis_owed(*session_, A)) {
        // On a session of its own, taken only once it is analyzed: after a failure the
        // analysis is still owed.
        auto session = std::make_shared<detail::FactorSession>(session_->config(), epoch());
        try {
            analyze_session(*session, A);
        } catch (const hven::BackendError &e) {
            throw detail::OwedAnalysisFailure(e.what());
        }
        session_ = std::move(session);
        ++counters_.analyze_count;
        detail::AnalysisTally::record(
            detail::analysis_key(pattern_hash_, A, opts_, session_->config().num_threads));
    }

    int backend_code;
#ifdef HVEN_TESTING
    if (detail::testing::FactorizeFaultInjector::active) {
        // See hven/detail/linear/fault_injection.h for the exact scope this
        // is faithful within: valid ONLY when `session_` has never
        // previously factorized successfully. The real backend call is
        // skipped entirely rather than its result overridden, so
        // `session_`'s own has_numerics_/epoch_ (owned by the MPL-derived
        // FactorSession, never touched by this hook) are left exactly as
        // they were.
        backend_code = detail::testing::FactorizeFaultInjector::injected_backend_code;
    } else
#endif
    {
#ifdef HVEN_TESTING
        detail::testing::ThreadCountObserver::factorize_config_num_threads =
            session_->config().num_threads;
#endif
        backend_code = session_->factorize(A);
    }
    if (refused_for_values(numerics_refused_, refused_epoch_)) {
        numerics_refused_ = false; // over: a backend was reached again
    }
    ++counters_.factorize_count;

    FactorizeOutcome outcome;
    outcome.backend_code = backend_code;
    if (backend_code == 0) {
        outcome.status = FactorizeOutcome::Status::kOk;
        outcome.inertia = evidence_of(*session_);
        outcome.factor = factor_evidence_of(*session_);
        // This engine has now produced numerics of its own, which retires
        // any staleness inherited from an adopted handle.
        numerics_refused_ = false;
        refused_epoch_ = 0;
    } else {
        outcome.status = FactorizeOutcome::Status::kBackendError;
        // The inertia stays kUnavailable: there is no factorization to
        // describe, and reporting the previous one's counts here would be a
        // fabrication. The session has already invalidated its numerics and
        // left the epoch where it was, so solves through this engine and
        // through any shared handle throw until a factorization succeeds.
        //
        // No test reaches this branch: this backend does not refuse a
        // symmetric indefinite factorization, it perturbs its way through one
        // (see the note in FactorSession::factorize). Correctness here rests
        // on inspection, which is why the failure handling is a single
        // unconditional statement.
    }
    return outcome;
}

FactorizeOutcome SymmetricFactor::factorize_dense(const SpMatRM &A,
                                                  const detail::DenseShift *shift) {
    FactorizeOutcome outcome;
    const Index estimates_before = dense_->condition_estimates();
    const Index equilibrated_before = dense_->equilibrated_estimates();
    detail::DenseFactorizeResult dense_result;
#ifdef HVEN_TESTING
    // See hven/detail/linear/fault_injection.h: the attempt is skipped and read
    // as exactly singular once `pass` attempts have run.
    if (detail::testing::DenseFactorizeFaultInjector::active &&
        detail::testing::DenseFactorizeFaultInjector::pass-- <= 0) {
        dense_->drop_numerics(); // a real exactly singular attempt leaves none
        if (detail::testing::DenseFactorizeFaultInjector::illegal_argument) {
            throw hven::BackendError("SymmetricFactor::factorize: dense dsytrf failed, info=-1 "
                                     "(illegal argument)");
        }
        dense_result = detail::DenseFactorizeResult::kSingular;
    } else
#endif
    {
        dense_result = dense_->factorize(A, epoch() + 1, shift);
    }
    if (dense_result == detail::DenseFactorizeResult::kNonFinite) {
        numerics_refused_ = true;
        refused_epoch_ = 0;
        return refused_values(FactorArm::kDense);
    }
    if (refused_for_values(numerics_refused_, refused_epoch_)) {
        numerics_refused_ = false; // over: a backend was reached again
    }
    counters_.dense_condition_estimate_count += dense_->condition_estimates() - estimates_before;
    counters_.dense_equilibrated_estimate_count +=
        dense_->equilibrated_estimates() - equilibrated_before;
    if (dense_result != detail::DenseFactorizeResult::kSingular) {
        ++counters_.factorize_count;
        ++counters_.dense_factorize_count;
        if (dense_result == detail::DenseFactorizeResult::kNumericallySingular &&
            shift == nullptr) {
            ++counters_.dense_flagged_count;
        }
        dense_active_ = true;
        outcome.status = FactorizeOutcome::Status::kOk;
        outcome.inertia = detail::dense_evidence_of(*dense_);
        outcome.factor = detail::dense_factor_evidence_of(*dense_);
        outcome.arm = FactorArm::kDense;
        numerics_refused_ = false;
        refused_epoch_ = 0;
        return outcome;
    }
    if (opts_.dense_singular_policy == DenseSingularPolicy::kReport) {
        // Reported, not retaken: the dense session holds no numerics, so the
        // engine has none (dense_active_ with no numerics), and the epoch stays.
        ++counters_.factorize_count;
        ++counters_.dense_singular_count;
        dense_active_ = true;
        outcome.status = FactorizeOutcome::Status::kBackendError;
        outcome.backend_code = kDenseSingular;
        outcome.arm = FactorArm::kDense;
        outcome.inertia.numerically_singular = true;
        return outcome;
    }
    return factorize_on_platform(A);
}

FactorizeOutcome SymmetricFactor::factorize_equilibrated(const SpMatRM &A, Index n_primal,
                                                         const double *scale, double sigma,
                                                         PatternCheck check) {
    if (!std::isfinite(sigma) || sigma < 0.0 || n_primal < 0 ||
        n_primal > static_cast<Index>(A.rows()) || scale == nullptr) {
        throw std::invalid_argument(fmt::format(
            "SymmetricFactor::factorize_equilibrated: needs a finite sigma >= 0, a scale and 0 <= "
            "n_primal <= {}, got sigma = {}, n_primal = {}",
            A.rows(), sigma, n_primal));
    }
    for (Index i = 0; i < static_cast<Index>(A.rows()); ++i) {
        if (!(scale[i] > 0.0) || !std::isfinite(scale[i])) {
            throw std::invalid_argument(fmt::format(
                "SymmetricFactor::factorize_equilibrated: scale[{}] = {} is not positive finite", i,
                scale[i]));
        }
    }
    check_factorize_input(A, check, "factorize_equilibrated");
    if (!dense_ || opts_.dense_singular_policy != DenseSingularPolicy::kReport) {
        throw std::logic_error("SymmetricFactor::factorize_equilibrated: needs a dense-selected "
                               "pattern under DenseSingularPolicy::kReport");
    }
    const detail::DenseShift shift{n_primal, scale, sigma};
    FactorizeOutcome outcome = factorize_dense(A, &shift);
    if (outcome.backend_code == detail::kNonFiniteValues) {
        return outcome; // nothing was factorized
    }
    ++counters_.dense_shift_refactor_count;
    return outcome;
}

FactorizeOutcome SymmetricFactor::retake_on_platform(const SpMatRM &A, PatternCheck check) {
    check_factorize_input(A, check, "retake_on_platform");
    if (!dense_) {
        throw std::logic_error(
            "SymmetricFactor::retake_on_platform: needs a dense-selected pattern");
    }
    if (!values_finite(A)) {
        numerics_refused_ = true;
        refused_epoch_ = 0;
        return refused_values(FactorArm::kSparse);
    }
    ++counters_.dense_retake_count;
    return factorize_on_platform(A);
}

FactorizeOutcome SymmetricFactor::factorize_on_platform(const SpMatRM &A) {
    // The platform session takes this factorization. It is
    // reused iff it took the engine's previous factorization (its epoch is
    // then the engine's); otherwise a fresh one is analyzed on this pattern,
    // seeded with the engine's epoch, so the epoch never runs backwards.
    //
    // A fork whose symbolic phase fails is reported, not thrown (the
    // factorize() contract): kBackendError, arm kSparse, backend_code
    // kDenseFallbackAnalyzeFailed, counted as a fallback. session_ and
    // dense_active_ stay as they were and the dense session's numerics are
    // dropped (a retake_on_platform() after a flagged factorization would
    // otherwise leave them solvable), so solves throw and the epoch does not
    // advance, as on any failed factorize().
    //
    // A moved count leaves the analysis owed (count_moved): an unanalyzed session takes
    // the old one's place first, so a failure leaves no numerics behind here either.
    FactorizeOutcome outcome;
    if (session_ && count_moved(*session_, dense_->options())) {
        session_ = std::make_shared<detail::FactorSession>(config_from(dense_->options()), epoch());
    }
    if (!session_ || dense_active_ || analysis_owed(*session_, A)) {
        auto session =
            std::make_shared<detail::FactorSession>(config_from(dense_->options()), epoch());
        try {
#ifdef HVEN_TESTING
            // The same analyze() injector as the public path: raised instead
            // of the fork's symbolic phase, before session_ is replaced.
            if (detail::testing::AnalyzeFaultInjector::active) {
                const int code = detail::testing::AnalyzeFaultInjector::injected_backend_code;
                throw hven::BackendError(fmt::format(
                    "SymmetricFactor::analyze: symbolic analysis failed, backend error {}", code));
            }
#endif
            backend_call([&] { session->analyze(A); });
        } catch (const hven::BackendError &) {
            dense_->drop_numerics();
            ++counters_.factorize_count;
            ++counters_.dense_fallback_count;
            outcome.status = FactorizeOutcome::Status::kBackendError;
            outcome.backend_code = kDenseFallbackAnalyzeFailed;
            return outcome;
        }
        session_ = std::move(session);
    }
    dense_active_ = false;

    int backend_code;
#ifdef HVEN_TESTING
    // The same injector as the platform path above, on the fallback session's
    // first factorization (a fresh fork, which is the scope it is faithful in).
    if (detail::testing::FactorizeFaultInjector::active) {
        backend_code = detail::testing::FactorizeFaultInjector::injected_backend_code;
    } else
#endif
    {
        backend_code = session_->factorize(A);
    }
    if (refused_for_values(numerics_refused_, refused_epoch_)) {
        numerics_refused_ = false; // over: a backend was reached again
    }
    ++counters_.factorize_count;
    ++counters_.dense_fallback_count;

    outcome.backend_code = backend_code;
    if (backend_code == 0) {
        outcome.status = FactorizeOutcome::Status::kOk;
        outcome.inertia = evidence_of(*session_);
        outcome.factor = factor_evidence_of(*session_);
        numerics_refused_ = false;
        refused_epoch_ = 0;
    } else {
        outcome.status = FactorizeOutcome::Status::kBackendError;
    }
    return outcome;
}

SolveInfo SymmetricFactor::solve(ConstMatRef RHS, MatRef X) const {
    require_solvable("solve");
#ifdef HVEN_TESTING
    if (dense_active_) {
        detail::testing::SolveThrowInjector::visit_dense();
    }
#endif
    const SolveInfo info = dense_active_ ? detail::run_dense_solve(*dense_, RHS, X, "solve")
                                         : run_solve(*session_, RHS, X, "solve");
#ifdef HVEN_TESTING
    if (dense_active_) {
        wound_dense_solve(*dense_, X); // DenseSolveFaultInjector (fault_injection.h)
    } else if (const double f = detail::testing::SparseSolveFaultInjector::factor_for(
                   counters_.analyze_count, counters_.factorize_count);
               f != 1.0) {
        X *= f; // SparseSolveFaultInjector (fault_injection.h)
    }
#endif
    if (X.cols() > 0) {
        ++counters_.solve_count;
    }
    return info;
}

SolveInfo SymmetricFactor::solve_single(ConstVecRef rhs, VecRef x) const {
    require_solvable("solve");
#ifdef HVEN_TESTING
    if (dense_active_) {
        detail::testing::SolveThrowInjector::visit_dense();
    }
#endif
    const SolveInfo info = dense_active_ ? detail::run_dense_solve(*dense_, rhs, x, "solve")
                                         : run_solve(*session_, rhs, x, "solve");
#ifdef HVEN_TESTING
    if (dense_active_) {
        wound_dense_solve(*dense_, x); // DenseSolveFaultInjector (fault_injection.h)
    } else if (const double f = detail::testing::SparseSolveFaultInjector::factor_for(
                   counters_.analyze_count, counters_.factorize_count);
               f != 1.0) {
        x *= f; // SparseSolveFaultInjector (fault_injection.h)
    }
#endif
    ++counters_.solve_count;
    return info;
}

SolveInfo SymmetricFactor::solve_partial(SolvePhase phase, ConstVecRef rhs, VecRef x) const {
    require_solvable("solve_partial");
    if (dense_active_) {
        throw std::logic_error("SymmetricFactor::solve_partial: the current factorization is the "
                               "dense arm's, which has no partial solves (check "
                               "supports_partial_solve() first)");
    }

    const int backend_phase = pardiso_phase_of(phase);

    if (rhs.size() != session_->dim()) {
        throw std::invalid_argument(fmt::format(
            "SymmetricFactor::solve_partial: right-hand side has {} entries, the factorization's "
            "dimension is {}",
            rhs.size(), session_->dim()));
    }
    if (x.size() != rhs.size()) {
        throw std::invalid_argument(
            fmt::format("SymmetricFactor::solve_partial: solution has {} entries but the "
                        "right-hand side has {} -- sizes must match",
                        x.size(), rhs.size()));
    }

    Vec rhs_buffer = rhs;
    note_solve_threads(*session_);
    backend_call([&] { session_->solve_partial(backend_phase, rhs_buffer.data(), x.data()); });
    ++counters_.partial_solve_count;
    detail::SolveTally::record(1, 0);

    SolveInfo info;
    info.refinement_steps = session_->refinement_iters();
    return info;
}

bool SymmetricFactor::supports_partial_solve() const {
    // Matching-on conjunct: composition under active backend
    // matching/scaling is unexercised at scale, and that caveat applies
    // squarely to Options::weighted_matching, which this
    // option set is the first to make reachable through hven's surface at
    // all. The predicate's design law is conservative-never-fabricated-true
    // (see its doc comment in symmetric_factor.h), so until composition
    // under matching has evidence behind it, matching being on forces this
    // predicate false -- and relaxing it later requires bench/correctness
    // evidence, not a quiet drop.
    return has_usable_numerics() && !dense_active_ && session_->num_perturbed_pivots() == 0 &&
           !opts_.weighted_matching;
}

InertiaEvidence SymmetricFactor::inertia() const {
    if (!has_usable_numerics()) {
        return InertiaEvidence{};
    }
    return dense_active_ ? detail::dense_evidence_of(*dense_) : evidence_of(*session_);
}

const SymmetricFactor::Counters &SymmetricFactor::counters() const { return counters_; }

std::shared_ptr<const Factorization> SymmetricFactor::share() {
    require_solvable("share");
    if (dense_active_) {
        return std::make_shared<const Factorization>(Factorization::PrivateTag{}, dense_,
                                                     pattern_hash_, dense_->epoch());
    }
    return std::make_shared<const Factorization>(
        Factorization::PrivateTag{}, session_, pattern_hash_, session_->epoch(), opts_.dense_policy,
        opts_.max_dense_dimension, opts_.dense_singular_policy);
}

// The session that took the most recent successful factorization (or, before
// one, the session the last analyze() or adopt() created or took).
std::uint64_t SymmetricFactor::epoch() const {
    if (dense_active_) {
        return dense_->epoch();
    }
    return session_ ? session_->epoch() : 0;
}

std::uint64_t SymmetricFactor::session_id() const {
    if (dense_active_) {
        return dense_->session_id();
    }
    return session_ ? session_->session_id() : 0;
}

SymmetricFactor SymmetricFactor::adopt(std::shared_ptr<const Factorization> handle) {
    if (!handle) {
        throw std::invalid_argument("SymmetricFactor::adopt: handle must not be null");
    }

    if (handle->dense_) {
        // The dense session stores the Options it was analyzed under (threads
        // as moved since), so the adopter is configured exactly like it.
        const std::shared_ptr<detail::DenseSession> &dense = handle->dense_;
        SymmetricFactor adopted(dense->options());
        adopted.dense_ = dense;
        adopted.dense_active_ = true;
        adopted.pattern_hash_ = handle->pattern_hash_;
        adopted.has_pattern_ = true;
        if (handle->session_id() != dense->session_id() || handle->epoch() != dense->epoch()) {
            adopted.numerics_refused_ = true;
            adopted.refused_epoch_ = handle->epoch();
        }
        return adopted;
    }

    const std::shared_ptr<detail::FactorSession> &session = handle->session_;
    const detail::PardisoConfig &cfg = session->config();

    // The adopting engine drives the emitter's session, so it inherits the
    // configuration that session was built with rather than imposing a new
    // one on a factorization that has already been computed.
    Options opts;
    opts.decomposition = Decomposition::kLdlt;
    // The count the session runs on, not the one its emitter asked for (session_threads).
    opts.threads = cfg.num_threads;
    opts.pivot_perturbation_exponent = cfg.pivot_perturb_exp;
    opts.max_refinement_steps = cfg.max_refinement_iters;
    opts.ordering = pardiso_ordering_of(cfg.ordering);
    opts.weighted_matching = cfg.weighted_matching;
    opts.matrix_scaling = cfg.matrix_scaling;
    opts.pivot_strategy = pardiso_pivot_strategy_of(cfg.pivot_strategy);
    opts.factorization_algorithm = pardiso_factorization_algorithm_of(cfg.factorization_algorithm);
    opts.solve_parallelism = pardiso_solve_parallelism_of(cfg.solve_parallelism);
    opts.conditional_reproducibility_threads = cfg.cnr_threads;
    opts.collect_factor_mflops = cfg.collect_factor_mflops;

    // Not in the session's configuration: carried on the handle (a
    // dense-selected pattern's fallback session, or a sparse-selected one).
    opts.dense_policy = handle->dense_factorization_;
    opts.max_dense_dimension = handle->max_dense_dimension_;
    opts.dense_singular_policy = handle->dense_singular_policy_;

    SymmetricFactor adopted(opts);
    adopted.session_ = session;
    adopted.pattern_hash_ = handle->pattern_hash_;
    adopted.has_pattern_ = true;

    // The identity triple is validated before any reuse: the session and the
    // epoch here, the pattern hash at the first factorize(). An epoch
    // mismatch means a co-owner has refactorized since this handle was
    // emitted, so the symbolic is still reusable but the numerics are not
    // this handle's any more -- refuse them rather than solving against
    // numbers the adopter never agreed to.
    //
    // The session conjunct is written out although it cannot fail from here:
    // `session` IS `handle->session_`, so the two ids are the same id today.
    // It is the identity rule, not a redundancy.
    if (handle->session_id() != session->session_id() || handle->epoch() != session->epoch()) {
        adopted.numerics_refused_ = true;
        adopted.refused_epoch_ = handle->epoch();
    }

    return adopted;
}

bool SymmetricFactor::has_usable_numerics() const {
    if (dense_active_) {
        return dense_->has_numerics() && !numerics_refused_;
    }
    return session_ && session_->has_numerics() && !numerics_refused_;
}

void SymmetricFactor::require_solvable(const char *what) const {
    if (refused_for_values(numerics_refused_, refused_epoch_)) {
        throw std::logic_error(
            fmt::format("SymmetricFactor::{}: the last factorize() was refused, its matrix has a "
                        "NaN or an infinite entry",
                        what));
    }
    const bool has_numerics =
        dense_active_ ? dense_->has_numerics() : (session_ && session_->has_numerics());
    if (!has_numerics) {
        throw std::logic_error(
            fmt::format("SymmetricFactor::{}: called before a successful factorize()", what));
    }
    if (numerics_refused_) {
        throw std::logic_error(fmt::format(
            "SymmetricFactor::{}: this engine adopted a factorization emitted at epoch {}, but the "
            "shared session has since been refactorized (it is at epoch {}) -- those numerics are "
            "stale and numeric reuse is refused; call factorize() to produce this engine's own",
            what, refused_epoch_, epoch()));
    }
}

// Factorization

Factorization::Factorization(PrivateTag, std::shared_ptr<detail::FactorSession> session,
                             std::uint64_t pattern_hash, std::uint64_t epoch,
                             DensePolicy dense_policy, std::optional<Index> max_dense_dimension,
                             DenseSingularPolicy dense_singular_policy)
    : session_(std::move(session)), pattern_hash_(pattern_hash), epoch_(epoch),
      dense_factorization_(dense_policy), max_dense_dimension_(max_dense_dimension),
      dense_singular_policy_(dense_singular_policy) {}

Factorization::Factorization(PrivateTag, std::shared_ptr<detail::DenseSession> dense,
                             std::uint64_t pattern_hash, std::uint64_t epoch)
    : dense_(std::move(dense)), pattern_hash_(pattern_hash), epoch_(epoch) {}

Factorization::~Factorization() = default;

// A dense session a co-owner's exactly singular attempt overwrote has no
// numerics until the next dense success: refused like a failed factorize().
namespace {
void require_dense_numerics(const detail::DenseSession &dense) {
    if (!dense.has_numerics()) {
        throw hven::BackendError("Factorization::solve: the shared dense session no longer holds "
                                 "a usable factorization (a co-owner's factorize() found the "
                                 "matrix exactly singular, or failed)");
    }
}
} // namespace

SolveInfo Factorization::solve(ConstMatRef RHS, MatRef X) const {
    if (dense_) {
        require_dense_numerics(*dense_);
        return detail::run_dense_solve(*dense_, RHS, X, "solve");
    }
    if (!session_->has_numerics()) {
        throw hven::BackendError("Factorization::solve: the shared session no longer holds a "
                                 "usable factorization (a co-owner's factorize() failed)");
    }
    return run_solve(*session_, RHS, X, "solve");
}

SolveInfo Factorization::solve_single(ConstVecRef rhs, VecRef x) const {
    if (dense_) {
        require_dense_numerics(*dense_);
        return detail::run_dense_solve(*dense_, rhs, x, "solve");
    }
    if (!session_->has_numerics()) {
        throw hven::BackendError("Factorization::solve: the shared session no longer holds a "
                                 "usable factorization (a co-owner's factorize() failed)");
    }
    return run_solve(*session_, rhs, x, "solve");
}

InertiaEvidence Factorization::inertia() const {
    if (dense_) {
        return dense_->has_numerics() ? detail::dense_evidence_of(*dense_) : InertiaEvidence{};
    }
    if (!session_->has_numerics()) {
        return InertiaEvidence{};
    }
    return evidence_of(*session_);
}

std::uint64_t Factorization::pattern_hash() const { return pattern_hash_; }

// Read from the co-owned session rather than stored at emission: the handle
// never rebinds and a session's id never changes, so there is nothing here
// that could go out of step with the session, and no second copy to keep in
// step. Contrast epoch_, which is a SNAPSHOT of a value that does move.
std::uint64_t Factorization::session_id() const {
    return dense_ ? dense_->session_id() : session_->session_id();
}

std::uint64_t Factorization::epoch() const { return epoch_; }

} // namespace hven::linear
