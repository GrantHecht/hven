// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The Apple Accelerate backend for SymmetricFactor / Factorization. Compiled
// on the platforms whose sparse backend is Accelerate (see
// src/CMakeLists.txt); MKL Pardiso implements the same header in its own TU
// (symmetric_factor_mkl.cpp). The two adapters are intentionally NOT shared:
// MKL's phase-driven session and Accelerate's symbolic/numeric factorization
// objects have nothing in common below the public header, so each backend
// gets its own TU and only the platform's own is ever compiled.
//
// Everything Accelerate-shaped lives one layer down, in FactorSession (the
// concrete definition this TU gives to hven/linear/symmetric_factor.h's
// backend-neutral forward declaration -- see
// hven/detail/linear/accelerate_session.h): this TU owns the contract --
// validation, pattern-hash discipline, counters, epochs, the entitlement
// rules around shared sessions -- and none of the backend's vocabulary
// EXCEPT the inertia query: evidence_of() below calls SparseGetInertia
// directly against session.native_factorization() rather than reading a
// value FactorSession cached at factorize() time. That placement is
// deliberate, not a leak -- it is what lets the test-seam convention
// (docs/testing.md) inject SparseGetInertia's failure without adding a hook
// to the MPL-derived accelerate_session.h/.cpp.
//
// This file compiles and runs against the real Accelerate framework on every
// macOS CI run. The minimal local-stub pass on Linux
// (scripts/check_accelerate_syntax_linux.sh) remains a narrower structural
// check; docs/testing.md states exactly what that pass does and does not prove.

#include <cmath>
#include <stdexcept>
#include <utility>

#include <fmt/format.h>

#include <hven/core/errors.h>
#include <hven/core/pattern_hash.h>
#include <hven/detail/core/finite_screen.h>
#include <hven/detail/linear/accelerate_session.h>
#include <hven/detail/linear/analysis_key.h>
#include <hven/detail/linear/analysis_tally.h>
#include <hven/detail/linear/dense_session.h>
#include <hven/detail/linear/fault_injection.h>
#include <hven/detail/linear/non_finite_values.h>
#include <hven/linear/symmetric_factor.h>

namespace {

// hven's own FactorizeOutcome::backend_code sentinels must never read as one of
// Accelerate's statuses: SparseStatusReleased is -INT_MAX (INT_MIN + 1), which
// kDenseSingular once was, and computation_info_of (kkt_factorization.cpp)
// then mapped a released-factorization hard error to a numeric outcome.
constexpr bool is_accelerate_status(int code) {
    return code == SparseStatusOK || code == SparseFactorizationFailed ||
           code == SparseMatrixIsSingular || code == SparseInternalError ||
           code == SparseParameterError || code == SparseStatusReleased;
}
static_assert(!is_accelerate_status(hven::linear::kDenseSingular),
              "kDenseSingular collides with an Accelerate SparseStatus_t value");
static_assert(!is_accelerate_status(hven::linear::kDenseFallbackAnalyzeFailed),
              "kDenseFallbackAnalyzeFailed collides with an Accelerate SparseStatus_t value");
static_assert(!is_accelerate_status(hven::linear::detail::kNonFiniteValues),
              "kNonFiniteValues collides with an Accelerate SparseStatus_t value");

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
#endif
    backend_call([&] { session.analyze(A); });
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

// MT-METIS (multi-threaded METIS) is only declared starting in the macOS 26
// SDK. This is an SDK-version macro -- it says the enum constant
// SparseOrderMTMetis EXISTS at compile time, not that the RUNNING host
// implements it. `defined(__APPLE__)` guards the SDK-version macro check
// itself, which is otherwise meaningless off Apple platforms.
#if defined(__APPLE__) && defined(__MAC_OS_X_VERSION_MAX_ALLOWED) &&                               \
    __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
#define HVEN_HAS_MTMETIS 1
#endif

#ifdef HVEN_HAS_MTMETIS
// Downgrades SparseOrderMTMetis to SparseOrderMetis at RUNTIME on a host
// that lacks it (macOS < 26): passing SparseOrderMTMetis unconditionally
// there raises SparseParameterError and a dead solver. Every other order
// passes through unchanged.
SparseOrder_t accelerate_supported_order(SparseOrder_t order) {
    if (order != SparseOrderMTMetis) {
        return order;
    }
    if (__builtin_available(macOS 26.0, *)) {
        return order;
    }
    return SparseOrderMetis;
}
#endif

// Maps SymmetricFactor::Options::Ordering onto Accelerate's own SparseOrder_t
// vocabulary -- the Accelerate half of the backend-neutral ordering mapping
// documented in symmetric_factor.h: kBackendDefault -> SparseOrderDefault
// (Apple documents this as AMD for symmetric matrices), kMinimumDegree -> SparseOrderAMD,
// kNestedDissection -> SparseOrderMetis, kParallelNestedDissection ->
// SparseOrderMTMetis with the OS-availability downgrade above. Written as an
// explicit switch, not a bare cast, so a future Ordering value fails loudly
// here rather than silently picking an unintended order method.
SparseOrder_t accelerate_ordering_code(SymmetricFactor::Options::Ordering ordering) {
    switch (ordering) {
    case SymmetricFactor::Options::Ordering::kBackendDefault:
        return SparseOrderDefault;
    case SymmetricFactor::Options::Ordering::kMinimumDegree:
        return SparseOrderAMD;
    case SymmetricFactor::Options::Ordering::kNestedDissection:
        return SparseOrderMetis;
    case SymmetricFactor::Options::Ordering::kParallelNestedDissection:
#ifdef HVEN_HAS_MTMETIS
        return accelerate_supported_order(SparseOrderMTMetis);
#else
        // This SDK does not declare SparseOrderMTMetis at all -- the same
        // state a host older than macOS 26 downgrades to at runtime above,
        // reached here at compile time instead.
        return SparseOrderMetis;
#endif
    }
    throw std::invalid_argument(fmt::format("SymmetricFactor: unknown Options::Ordering value ({})",
                                            static_cast<int>(ordering)));
}

// The inverse of accelerate_ordering_code, for adopt() round-tripping a
// session's stored AccelerateConfig back into an Options value. A session
// downgraded from SparseOrderMTMetis to SparseOrderMetis at analyze() time
// round-trips as kNestedDissection here -- an accurate report, not a lossy
// one: SparseOrderMetis is genuinely the order method that session is
// running.
SymmetricFactor::Options::Ordering accelerate_ordering_of(SparseOrder_t code) {
    if (code == SparseOrderDefault) {
        return SymmetricFactor::Options::Ordering::kBackendDefault;
    }
    if (code == SparseOrderAMD) {
        return SymmetricFactor::Options::Ordering::kMinimumDegree;
    }
    if (code == SparseOrderMetis) {
        return SymmetricFactor::Options::Ordering::kNestedDissection;
    }
#ifdef HVEN_HAS_MTMETIS
    if (code == SparseOrderMTMetis) {
        return SymmetricFactor::Options::Ordering::kParallelNestedDissection;
    }
#endif
    throw std::invalid_argument(
        fmt::format("SymmetricFactor::adopt: unrecognized stored Accelerate ordering code ({})",
                    static_cast<int>(code)));
}

// The thread-count rule, applied by the constructor to Options::threads
// and again by the live setter -- one function so the two cannot drift into
// accepting different values. `where` is the entry point the message names,
// which is the only thing that differs between the two callers. The rule is
// validated here even though this backend applies the count to nothing: an
// argument that is invalid on the surface is invalid on every backend, and
// silently accepting a negative one here would make the two backends
// disagree about what the API takes.
void validate_num_threads(int num_threads, const char *where) {
    if (num_threads < 0) {
        throw std::invalid_argument(
            fmt::format("{}: num_threads must be >= 0 (0 means the backend default), got {}", where,
                        num_threads));
    }
}

// The MKL adapter's question, asked by the shared dispatch below. Here the count is applied to
// nothing, so no analysis depends on it.
bool count_moved(const detail::FactorSession &, const SymmetricFactor::Options &) { return false; }

detail::AccelerateConfig config_from(const SymmetricFactor::Options &opts) {
    detail::AccelerateConfig cfg;
    // Only kLdlt reaches here -- the constructor rejects the kinds whose
    // backend paths have not landed. SparseFactorizationLDLTTPP is what
    // detail::FactorSession::analyze() actually asks Accelerate for.
    cfg.num_threads = opts.threads;
    cfg.pivot_perturb_exp = opts.pivot_perturbation_exponent;
    cfg.max_refinement_iters = opts.max_refinement_steps;
    cfg.ordering = accelerate_ordering_code(opts.ordering);
    // matrix_scaling, pivot_strategy, factorization_algorithm,
    // solve_parallelism, cnr_threads and collect_factor_mflops are all
    // Pardiso-only -- the constructor below throws before construction
    // succeeds on any non-default value, so AccelerateConfig carries no
    // fields for them at all, matching weighted_matching's existing
    // precedent. factor_size_bytes similarly needs no config field at all:
    // it is always collected (see FactorSession::factor_size_bytes()'s own
    // doc comment), with nothing to gate.
    cfg.zero_tolerance_override = opts.accelerate_zero_tol;
    return cfg;
}

// Validates the whole input convention in one pass: compressed, square,
// non-empty, upper triangle only, and a structurally present diagonal in
// every row. Deliberately duplicated from symmetric_factor_mkl.cpp's own
// validate_upper_csr, not shared (see src/CMakeLists.txt on why the two
// backend adapters do not share a TU). The rule itself is hven's own
// upper-CSR convention, and Accelerate enforces it for the same reason
// Pardiso does: fed a matrix that violates either, it does not report a
// clean error, it computes something else.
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
// The Accelerate column of the backend semantics table, in code: unlike
// Pardiso's cheap iparm readback, SparseGetInertia is a genuine,
// independently-fallible API call against the numeric factorization --
// called HERE, in the adapter, rather than cached inside FactorSession at
// factorize() time, precisely so the test-seam convention (docs/testing.md)
// can inject its failure without touching the MPL-derived session file. A
// query failure is reported as kQueryFailed with the counts left at their
// invalid sentinel (-1), NEVER zero-filled. perturbed_pivots is
// unconditionally absent: Accelerate has no perturbed-pivot counter, and
// absence is the honest state -- a reading on this backend may be LESS
// INFORMATIVE than the reference one, never DIFFERENTLY VALUED.
InertiaEvidence evidence_of(const detail::FactorSession &session) {
    InertiaEvidence evidence;
    if (!session.has_numerics()) {
        return evidence; // kUnavailable
    }

    int n_pos = 0;
    int n_zero = 0;
    int n_neg = 0;
    int rc;
#ifdef HVEN_TESTING
    if (detail::testing::InertiaQueryFaultInjector::active) {
        // Side-effect-free query, so overriding its return code is faithful
        // in every scenario -- see hven/detail/linear/fault_injection.h.
        rc = detail::testing::InertiaQueryFaultInjector::injected_rc;
    } else
#endif
    {
        rc = SparseGetInertia(session.native_factorization(), &n_pos, &n_zero, &n_neg);
    }

    if (rc != 0) {
        evidence.state = InertiaEvidence::State::kQueryFailed;
        return evidence; // counts stay at their -1 sentinel; never zero-filled
    }

    evidence.state = InertiaEvidence::State::kObserved;
    evidence.positive = n_pos;
    evidence.negative = n_neg;
    evidence.zero = n_zero;
    evidence.zero_is_derived = false; // native 3-way report, not derived by subtraction
    evidence.perturbed_pivots = std::nullopt;
#ifdef HVEN_TESTING
    detail::testing::InertiaEvidenceOverride::apply(evidence, n_pos + n_zero + n_neg);
#endif
    return evidence;
}

// Builds the factor-size evidence for a session's current factorization.
// Called only from factorize()'s success branch -- see FactorEvidence's own
// doc comment (symmetric_factor.h) for why this evidence lives on
// FactorizeOutcome rather than being recomputed per solve.
//
// The Accelerate column of the FactorEvidence semantics table, in code:
// factor_size_bytes is UNCONDITIONAL -- Accelerate computes it as part of
// the symbolic factorization regardless of any hven option, so there is no
// gate to check (see FactorSession::factor_size_bytes()'s own doc
// comment); factor_nonzeros/factor_mflops stay std::nullopt
// unconditionally on this backend, which reports a byte size instead,
// never an entry count, and reports no cost estimate at all.
FactorEvidence factor_evidence_of(const detail::FactorSession &session) {
    FactorEvidence evidence;
    evidence.factor_size_bytes = static_cast<Index>(session.factor_size_bytes());
    return evidence;
}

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

    // Accelerate's DenseVector_Double solve (see FactorSession::solve) needs
    // contiguous column-major buffers and cannot solve in place, so the
    // right-hand side is always copied. The solution buffer is only copied
    // when X is a strided view into a larger matrix.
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

    backend_call([&] {
#ifdef HVEN_TESTING
        detail::testing::SolveThrowInjector::visit_session();
#endif
        session.solve(rhs_buffer.data(), target, static_cast<Index>(X.cols()));
    });
    detail::SolveTally::record(static_cast<Index>(X.cols()), 0);

    if (!x_contiguous) {
        X = scratch;
    }

    // Accelerate reports no iterative-refinement count this session can
    // honestly surface (see AccelerateConfig's doc comment) -- absent,
    // never a fabricated value.
    return SolveInfo{};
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
    backend_call([&] {
#ifdef HVEN_TESTING
        detail::testing::SolveThrowInjector::visit_session();
#endif
        session.solve(rhs_buffer.data(), x.data(), 1);
    });
    detail::SolveTally::record(1, 0);

    return SolveInfo{};
}

// Maps the frozen SolvePhase enum onto the SubfactorPhase FactorSession's
// solve_partial expects. Written as an explicit switch (not a bare
// static_cast) even though the two enums' declared orders already agree, so
// a future reordering of either one fails to compile here instead of
// silently swapping which subfactor a phase solves against.
detail::SubfactorPhase accelerate_phase_of(SymmetricFactor::SolvePhase phase) {
    switch (phase) {
    case SymmetricFactor::SolvePhase::kForward:
        return detail::SubfactorPhase::kForward;
    case SymmetricFactor::SolvePhase::kDiagonal:
        return detail::SubfactorPhase::kDiagonal;
    case SymmetricFactor::SolvePhase::kBackward:
        return detail::SubfactorPhase::kBackward;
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
    // (on this backend: Apple's own documented defaults -- see the two
    // options' doc comments) and needs no range check.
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

    // weighted_matching is a Pardiso-only concept (it configures iparm[12],
    // which has no Accelerate analogue). Accelerate never silently ignores
    // it: a non-default value throws here, at construction, naming the option
    // and the backend, rather than being dropped on the floor.
    //
    // ordering, unlike weighted_matching, is NOT Pardiso-only: every
    // Options::Ordering value maps onto an Accelerate order method (see
    // accelerate_ordering_code() above), so it is accepted unconditionally
    // here -- the mapping is resolved once, in config_from(), at the point
    // analyze() actually needs it.
    static constexpr const char *kBackendName = "Accelerate";
    if (opts_.weighted_matching) {
        throw std::invalid_argument(fmt::format(
            "SymmetricFactor: Options::weighted_matching is a Pardiso-only option and has no {} "
            "equivalent -- requires false on this backend, got true",
            kBackendName));
    }

    // matrix_scaling: same judgment as weighted_matching, and for the same
    // reason (see Options::matrix_scaling's own doc comment) -- iparm[10]'s
    // MPS scaling is computed FROM the weighted-matching permutation, so a
    // backend with no matching has no scaling to pair it with either.
    if (opts_.matrix_scaling) {
        throw std::invalid_argument(fmt::format(
            "SymmetricFactor: Options::matrix_scaling is a Pardiso-only option and has no {} "
            "equivalent -- requires false on this backend, got true",
            kBackendName));
    }
    // pivot_strategy: Pardiso-only -- Accelerate's LDLTTPP factorization has
    // a fixed pivoting scheme with no per-call selector.
    if (opts_.pivot_strategy != Options::PivotStrategy::kBackendDefault) {
        throw std::invalid_argument(
            fmt::format("SymmetricFactor: Options::pivot_strategy is a Pardiso-only option and has "
                        "no {} equivalent -- requires kBackendDefault on this backend",
                        kBackendName));
    }
    // factorization_algorithm: Pardiso-only -- Accelerate has no two-level
    // factorization concept.
    if (opts_.factorization_algorithm != Options::FactorizationAlgorithm::kBackendDefault) {
        throw std::invalid_argument(fmt::format(
            "SymmetricFactor: Options::factorization_algorithm is a Pardiso-only option and has no "
            "{} equivalent -- requires kBackendDefault on this backend",
            kBackendName));
    }
    // solve_parallelism: Pardiso-only -- Accelerate has no per-instance
    // thread control for this to parallelize a solve with.
    if (opts_.solve_parallelism != Options::SolveParallelism::kBackendDefault) {
        throw std::invalid_argument(fmt::format(
            "SymmetricFactor: Options::solve_parallelism is a Pardiso-only option and has no {} "
            "equivalent -- requires kBackendDefault on this backend",
            kBackendName));
    }
    // cnr_threads: Pardiso-only -- Accelerate has no CNR reproducibility
    // concept, and this is a guarantee a silent no-op would misrepresent
    // (see the option's own doc comment).
    if (opts_.conditional_reproducibility_threads > 0) {
        throw std::invalid_argument(
            fmt::format("SymmetricFactor: Options::conditional_reproducibility_threads is a "
                        "Pardiso-only option and has no {} "
                        "equivalent -- requires 0 on this backend, got {}",
                        kBackendName, opts_.conditional_reproducibility_threads));
    }
    // collect_factor_mflops: Pardiso-only -- Accelerate reports no
    // factorization-cost estimate under any configuration (see
    // FactorEvidence::factor_mflops's own doc comment), so `true` would
    // otherwise be silently ignored -- the same situation the other
    // Pardiso-only throws above exist to prevent. factor_nonzeros'
    // Accelerate counterpart, factor_size_bytes, needs no such throw: it is
    // always collected on this backend, with no option to silently ignore.
    if (opts_.collect_factor_mflops) {
        throw std::invalid_argument(
            fmt::format("SymmetricFactor: Options::collect_factor_mflops is a Pardiso-only option "
                        "and has no {} "
                        "equivalent -- requires false on this backend, got true",
                        kBackendName));
    }

    // accelerate_zero_tol is this backend's own knob (checked for
    // validity here, symmetrically with how MKL's own throw for it lives in
    // its own adapter file's constructor).
    if (opts_.accelerate_zero_tol.has_value()) {
        const double value = *opts_.accelerate_zero_tol;
        if (!(value > 0.0) || !std::isfinite(value)) {
            throw std::invalid_argument(fmt::format(
                "SymmetricFactor: accelerate_zero_tol must be finite and > 0, got {}", value));
        }
    }

    detail::validate_dense_options(opts_);
}

SymmetricFactor::~SymmetricFactor() = default;
SymmetricFactor::SymmetricFactor(SymmetricFactor &&) noexcept = default;
SymmetricFactor &SymmetricFactor::operator=(SymmetricFactor &&) noexcept = default;

void SymmetricFactor::set_threads(int num_threads) {
    // Validated before anything moves, so a rejected count leaves this engine
    // exactly as it was.
    validate_num_threads(num_threads, "SymmetricFactor::set_threads");

    // BEST-EFFORT-ABSENT, per Options::threads' own contract: this
    // backend has no per-instance thread control, so the count is stored and
    // applied to nothing. Storing it in BOTH places is what keeps the stored
    // value honest -- `opts_` is what a later analyze() builds a session
    // from, the session's copy is what adopt() round-trips back into Options
    // -- and the two must not disagree about a value a caller has set.
    opts_.threads = num_threads;
    if (session_) {
        session_->set_num_threads(num_threads);
    }
    if (dense_) {
        dense_->set_num_threads(num_threads);
    }
}

int SymmetricFactor::threads() const noexcept {
    // Read THROUGH to the session rather than reporting `opts_`: `opts_` is
    // only THIS engine's copy, and a co-owner's set_num_threads() moves the
    // session's without touching it.
    //
    // What the count GOVERNS here is nothing: Accelerate exposes no
    // per-instance thread control, so the value is stored and applied to no
    // backend call (Options::threads' own BEST-EFFORT-ABSENT contract).
    // Reading it back faithfully is the whole of this backend's obligation to
    // it, and is exactly what this preserves.
    if (dense_) {
        return dense_->num_threads();
    }
    return session_ ? session_->config().num_threads : opts_.threads;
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

    // A fresh session per analysis: a previously shared factorization is
    // never disturbed by a re-analysis here, and committing the new session
    // only after the backend succeeds means a failed analysis leaves this
    // engine exactly as it was.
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
        detail::AnalysisTally::record(detail::analysis_key(pattern_hash_, A, opts_));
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
        detail::AnalysisTally::record(detail::analysis_key(pattern_hash_, A, opts_));
    }

    int backend_code;
#ifdef HVEN_TESTING
    if (detail::testing::FactorizeFaultInjector::active) {
        // See hven/detail/linear/fault_injection.h for the exact scope this
        // is faithful within: valid ONLY when `session_` has never
        // previously factorized successfully. The real backend call is
        // SKIPPED rather than its result overridden, so the session's own
        // state is left exactly as it was.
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
        // describe. The session has already invalidated its numerics
        // (FactorSession::factorize calls release_numeric() up front) and
        // left the epoch where it was, so solves through this engine and
        // through any shared handle throw until a factorization succeeds.
        //
        // UNLIKE MKL, this branch is not known to be unreachable by ordinary
        // fixtures: Accelerate is documented to genuinely refuse a numeric
        // factorization on some singular/indefinite input rather than
        // perturbing through it. Native macOS CI runs this backend, but no
        // contract test pins a particular fixture to this nonzero-status
        // branch. See docs/testing.md.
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

    const detail::SubfactorPhase backend_phase = accelerate_phase_of(phase);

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
    backend_call([&] { session_->solve_partial(backend_phase, rhs_buffer.data(), x.data()); });
    ++counters_.partial_solve_count;
    detail::SolveTally::record(1, 0);

    return SolveInfo{}; // no refinement count to report on this backend
}

// Unconditionally false on Accelerate: perturbation evidence is entirely
// absent on this backend (evidence_of() never populates perturbed_pivots),
// so composability of the partial-solve stages is unverifiable by
// construction, not merely uninvestigated. This is the frozen contract's
// conservative rung -- never a fabricated true, and NOT gated on
// has_usable_numerics() the way the MKL twin's predicate is, because there
// is no numerics-dependent case where this backend could honestly answer
// true.
bool SymmetricFactor::supports_partial_solve() const { return false; }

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
    const detail::AccelerateConfig &cfg = session->config();

    // The adopting engine drives the emitter's session, so it inherits the
    // configuration that session was built with rather than imposing a new
    // one on a factorization that has already been computed.
    Options opts;
    opts.decomposition = Decomposition::kLdlt;
    opts.threads = cfg.num_threads;
    opts.pivot_perturbation_exponent = cfg.pivot_perturb_exp;
    opts.max_refinement_steps = cfg.max_refinement_iters;
    opts.ordering = accelerate_ordering_of(cfg.ordering);
    opts.accelerate_zero_tol = cfg.zero_tolerance_override;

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
