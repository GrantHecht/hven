// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// SymmetricFactor / Factorization, once for every platform: input checks, pattern-hash
// discipline, values that are not finite, the owed analysis, counters, tallies, epochs,
// the entitlement rules around shared sessions, and the dense arm with its fallback.
// What only one sparse solver has is behind detail::FactorSession
// (hven/detail/linear/factor_session.h), in that solver's backend file:
// pardiso_backend.cpp or accelerate_backend.cpp.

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
#include <hven/detail/linear/factor_session.h>
#include <hven/detail/linear/fault_injection.h>
#include <hven/detail/linear/non_finite_values.h>
#include <hven/linear/symmetric_factor.h>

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
    session.observe_analysis_issued();
#endif
    backend_call([&] { session.analyze(A); });

#ifdef HVEN_TESTING
    session.observe_analyzed();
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
    return session.dimension() == 0 && A.rows() > 0;
}

// Whether the last factorization was refused for its values, read from the engine's
// numerics_refused_ and refused_epoch_ (a refused handle's epoch is never 0).
bool refused_for_values(bool numerics_refused, std::uint64_t refused_epoch) {
    return numerics_refused && refused_epoch == 0;
}

} // namespace

namespace hven::linear {

namespace {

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

// Validates the whole input convention in one pass: compressed, square,
// non-empty, upper triangle only, and a structurally present diagonal in
// every row.
//
// The last two are not decoration. A sparse solver reads the upper triangle and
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

// Shared solve bodies: SymmetricFactor and Factorization differ in who may
// call them, not in what they do.
SolveInfo run_solve(const detail::FactorSession &session, ConstMatRef RHS, MatRef X,
                    const char *what) {
    if (RHS.rows() != session.dimension()) {
        throw std::invalid_argument(
            fmt::format("SymmetricFactor::{}: right-hand side has {} rows, the factorization's "
                        "dimension is {}",
                        what, RHS.rows(), session.dimension()));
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

    // A sparse solver needs contiguous column-major buffers and does not solve
    // in place, so the right-hand side is always copied. The solution buffer is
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

    SolveInfo info;
    session.before_solve();
    backend_call([&] {
#ifdef HVEN_TESTING
        detail::testing::SolveThrowInjector::visit_session();
#endif
        info = session.solve(rhs_buffer.data(), target, static_cast<Index>(X.cols()));
    });
    detail::SolveTally::record(static_cast<Index>(X.cols()), info.refinement_steps.value_or(0));

    if (!x_contiguous) {
        X = scratch;
    }
    return info;
}

SolveInfo run_solve(const detail::FactorSession &session, ConstVecRef rhs, VecRef x,
                    const char *what) {
    if (rhs.size() != session.dimension()) {
        throw std::invalid_argument(
            fmt::format("SymmetricFactor::{}: right-hand side has {} entries, the factorization's "
                        "dimension is {}",
                        what, rhs.size(), session.dimension()));
    }
    if (x.size() != rhs.size()) {
        throw std::invalid_argument(
            fmt::format("SymmetricFactor::{}: solution has {} entries but the right-hand side has "
                        "{} -- sizes must match",
                        what, x.size(), rhs.size()));
    }

    Vec rhs_buffer = rhs;
    SolveInfo info;
    session.before_solve();
    backend_call([&] {
#ifdef HVEN_TESTING
        detail::testing::SolveThrowInjector::visit_session();
#endif
        info = session.solve(rhs_buffer.data(), x.data(), 1);
    });
    detail::SolveTally::record(1, info.refinement_steps.value_or(0));
    return info;
}

// A value outside the enum is refused before the backend sees it.
void validate_solve_phase(SymmetricFactor::SolvePhase phase) {
    switch (phase) {
    case SymmetricFactor::SolvePhase::kForward:
    case SymmetricFactor::SolvePhase::kDiagonal:
    case SymmetricFactor::SolvePhase::kBackward:
        return;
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

    // The solver's own refusals.
    detail::platform_backend().validate(opts_);

    detail::validate_dense_options(opts_);
}

SymmetricFactor::~SymmetricFactor() = default;

// THE ONE PLACE THAT SAYS WHAT A MOVED-FROM ENGINE IS: one without an analysis. Both sessions
// leave with the move, and so does every flag that speaks of them, so no member has to ask
// whether the engine was moved from. The options and the counters stay. A new member that
// describes a session belongs in both functions.
SymmetricFactor::SymmetricFactor(SymmetricFactor &&other) noexcept
    : opts_(other.opts_), session_(std::move(other.session_)), dense_(std::move(other.dense_)),
      dense_active_(std::exchange(other.dense_active_, false)),
      pattern_hash_(std::exchange(other.pattern_hash_, 0)),
      has_pattern_(std::exchange(other.has_pattern_, false)),
      numerics_refused_(std::exchange(other.numerics_refused_, false)),
      refused_epoch_(std::exchange(other.refused_epoch_, 0)), counters_(other.counters_) {}

SymmetricFactor &SymmetricFactor::operator=(SymmetricFactor &&other) noexcept {
    if (this != &other) {
        opts_ = other.opts_;
        session_ = std::move(other.session_);
        dense_ = std::move(other.dense_);
        dense_active_ = std::exchange(other.dense_active_, false);
        pattern_hash_ = std::exchange(other.pattern_hash_, 0);
        has_pattern_ = std::exchange(other.has_pattern_, false);
        numerics_refused_ = std::exchange(other.numerics_refused_, false);
        refused_epoch_ = std::exchange(other.refused_epoch_, 0);
        counters_ = other.counters_;
    }
    return *this;
}

void SymmetricFactor::set_threads(int num_threads) {
    // Validated before anything moves, so a rejected count leaves this engine
    // exactly as it was -- the same shape analyze() keeps on a failed
    // symbolic phase.
    validate_num_threads(num_threads, "SymmetricFactor::set_threads");

    // A solver whose analysis fixed its count leaves the session alone: the numerics
    // it holds are solved with on that count, and the next factorize() finds that the
    // two differ and analyzes again (analysis_serves). One that only stores the count
    // stores it in the session too.
    opts_.threads = num_threads;
    if (session_) {
        session_->set_threads(num_threads);
    }
    if (dense_) {
        dense_->set_num_threads(num_threads);
    }
}

int SymmetricFactor::threads() const noexcept {
    // The dense session's count is live, and a co-owner's set_threads() moves it; so
    // does a session's where the count belongs to the session. Otherwise it is the
    // count as it was set.
    if (dense_) {
        return dense_->num_threads();
    }
    if (session_) {
        if (const std::optional<int> shared = session_->shared_thread_count()) {
            return *shared;
        }
    }
    return opts_.threads;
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
    auto session = detail::platform_backend().make_session(opts_, epoch());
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
            detail::analysis_key(pattern_hash_, A, opts_, session_->analysis_key_threads()));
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
    if (!session_->analysis_serves(opts_)) {
        // The analysis is owed again, on the new count. Handles keep the old session.
        session_ = detail::platform_backend().make_session(opts_, epoch());
    }
    if (analysis_owed(*session_, A)) {
        // On a session of its own, taken only once it is analyzed: after a failure the
        // analysis is still owed.
        auto session = session_->fresh(epoch());
        try {
            analyze_session(*session, A);
        } catch (const hven::BackendError &e) {
            throw detail::OwedAnalysisFailure(e.what());
        }
        session_ = std::move(session);
        ++counters_.analyze_count;
        detail::AnalysisTally::record(
            detail::analysis_key(pattern_hash_, A, opts_, session_->analysis_key_threads()));
    }

    int backend_code;
#ifdef HVEN_TESTING
    if (detail::testing::FactorizeFaultInjector::active) {
        // See hven/detail/linear/fault_injection.h for the exact scope this
        // is faithful within: valid ONLY when `session_` has never
        // previously factorized successfully. The real backend call is
        // skipped entirely rather than its result overridden, so the
        // session's own numerics and epoch (in the MPL-derived session, never
        // touched by this hook) are left exactly as they were.
        backend_code = detail::testing::FactorizeFaultInjector::injected_backend_code;
    } else
#endif
    {
#ifdef HVEN_TESTING
        session_->observe_factorization_issued();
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
        outcome.inertia = session_->inertia();
        outcome.factor = session_->factor_evidence();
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
        // No test reaches this branch with a real refusal. MKL Pardiso does not
        // refuse a symmetric indefinite factorization, it perturbs its way
        // through one; Accelerate is documented to refuse some singular input,
        // and no contract test pins such a matrix (docs/testing.md).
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
    // A moved count leaves the analysis owed (analysis_serves): an unanalyzed session takes
    // the old one's place first, so a failure leaves no numerics behind here either.
    //
    // Kept apart from the platform path of factorize(): a fallback analysis is not tallied
    // (AnalysisTally), the backend's test observers do not see it, and its failure is
    // reported rather than thrown.
    FactorizeOutcome outcome;
    if (session_ && !session_->analysis_serves(dense_->options())) {
        session_ = detail::platform_backend().make_session(dense_->options(), epoch());
    }
    if (!session_ || dense_active_ || analysis_owed(*session_, A)) {
        auto session = detail::platform_backend().make_session(dense_->options(), epoch());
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
        outcome.inertia = session_->inertia();
        outcome.factor = session_->factor_evidence();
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

    validate_solve_phase(phase);

    if (rhs.size() != session_->dimension()) {
        throw std::invalid_argument(fmt::format(
            "SymmetricFactor::solve_partial: right-hand side has {} entries, the factorization's "
            "dimension is {}",
            rhs.size(), session_->dimension()));
    }
    if (x.size() != rhs.size()) {
        throw std::invalid_argument(
            fmt::format("SymmetricFactor::solve_partial: solution has {} entries but the "
                        "right-hand side has {} -- sizes must match",
                        x.size(), rhs.size()));
    }

    Vec rhs_buffer = rhs;
    SolveInfo info;
    backend_call([&] { info = session_->solve_partial(phase, rhs_buffer.data(), x.data()); });
    ++counters_.partial_solve_count;
    detail::SolveTally::record(1, 0);
    return info;
}

bool SymmetricFactor::supports_partial_solve() const {
    // dense_active_ before anything that reads a session: the dense arm has no partial
    // solves, whatever the platform session holds.
    return detail::platform_backend().may_support_partial_solve && !dense_active_ &&
           has_usable_numerics() && session_->supports_partial_solve(opts_);
}

InertiaEvidence SymmetricFactor::inertia() const {
    if (!has_usable_numerics()) {
        return InertiaEvidence{};
    }
    return dense_active_ ? detail::dense_evidence_of(*dense_) : session_->inertia();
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
    // The adopting engine drives the emitter's session, so it inherits the
    // configuration that session was built with rather than imposing a new
    // one on a factorization that has already been computed.
    Options opts = session->options();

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
    return session_->inertia();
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
