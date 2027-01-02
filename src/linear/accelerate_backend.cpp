// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// What only Apple Accelerate has, behind detail::FactorSession
// (hven/detail/linear/factor_session.h): the option rules and the ordering map, the
// stored thread count, and the evidence. The contract is in symmetric_factor.cpp; the
// Accelerate calls are in accelerate_session.cpp, EXCEPT the inertia query:
// evidence_of() below calls SparseGetInertia directly against
// session.native_factorization() rather than reading a value cached at factorize()
// time. That placement is deliberate, not a leak -- it is what lets the test-seam
// convention (docs/testing.md) inject SparseGetInertia's failure without adding a hook
// to the MPL-derived accelerate_session.h/.cpp.
//
// This file compiles and runs against the real Accelerate framework on every
// macOS CI run. The minimal local-stub pass on Linux
// (scripts/check_accelerate_syntax_linux.sh) remains a narrower structural
// check; docs/testing.md states exactly what that pass does and does not prove.

#include <cmath>
#include <memory>
#include <optional>
#include <stdexcept>

#include <fmt/format.h>

#include <hven/detail/linear/accelerate_session.h>
#include <hven/detail/linear/accelerate_startup.h>
#include <hven/detail/linear/factor_session.h>
#include <hven/detail/linear/fault_injection.h>
#include <hven/detail/linear/non_finite_values.h>

namespace hven::linear::detail {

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
static_assert(SparseStatusOK == 0, "computation_info_of reads 0 as success");
static_assert(!is_accelerate_status(kDenseSingular),
              "kDenseSingular collides with an Accelerate SparseStatus_t value");
static_assert(!is_accelerate_status(kDenseFallbackAnalyzeFailed),
              "kDenseFallbackAnalyzeFailed collides with an Accelerate SparseStatus_t value");
static_assert(!is_accelerate_status(kNonFiniteValues),
              "kNonFiniteValues collides with an Accelerate SparseStatus_t value");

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

AccelerateConfig config_from(const SymmetricFactor::Options &opts) {
    AccelerateConfig cfg;
    // Only kLdlt reaches here -- the constructor rejects the kinds whose
    // backend paths have not landed. SparseFactorizationLDLTTPP is what
    // AccelerateSession::analyze() actually asks Accelerate for.
    cfg.num_threads = opts.threads;
    cfg.pivot_perturb_exp = opts.pivot_perturbation_exponent;
    cfg.max_refinement_iters = opts.max_refinement_steps;
    cfg.ordering = accelerate_ordering_code(opts.ordering);
    // matrix_scaling, pivot_strategy, factorization_algorithm,
    // solve_parallelism, cnr_threads and collect_factor_mflops are all
    // Pardiso-only -- validate() below throws before construction
    // succeeds on any non-default value, so AccelerateConfig carries no
    // fields for them at all, matching weighted_matching's existing
    // precedent. factor_size_bytes similarly needs no config field at all:
    // it is always collected (see AccelerateSession::factor_size_bytes()'s own
    // doc comment), with nothing to gate.
    cfg.zero_tolerance_override = opts.accelerate_zero_tol;
    return cfg;
}

// Refuses the options only Pardiso has, and a zero tolerance that is not one.
void validate(const SymmetricFactor::Options &opts) {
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
    if (opts.weighted_matching) {
        throw std::invalid_argument(fmt::format(
            "SymmetricFactor: Options::weighted_matching is a Pardiso-only option and has no {} "
            "equivalent -- requires false on this backend, got true",
            kBackendName));
    }

    // matrix_scaling: same judgment as weighted_matching, and for the same
    // reason (see Options::matrix_scaling's own doc comment) -- iparm[10]'s
    // MPS scaling is computed FROM the weighted-matching permutation, so a
    // backend with no matching has no scaling to pair it with either.
    if (opts.matrix_scaling) {
        throw std::invalid_argument(fmt::format(
            "SymmetricFactor: Options::matrix_scaling is a Pardiso-only option and has no {} "
            "equivalent -- requires false on this backend, got true",
            kBackendName));
    }
    // pivot_strategy: Pardiso-only -- Accelerate's LDLTTPP factorization has
    // a fixed pivoting scheme with no per-call selector.
    if (opts.pivot_strategy != SymmetricFactor::Options::PivotStrategy::kBackendDefault) {
        throw std::invalid_argument(
            fmt::format("SymmetricFactor: Options::pivot_strategy is a Pardiso-only option and has "
                        "no {} equivalent -- requires kBackendDefault on this backend",
                        kBackendName));
    }
    // factorization_algorithm: Pardiso-only -- Accelerate has no two-level
    // factorization concept.
    if (opts.factorization_algorithm !=
        SymmetricFactor::Options::FactorizationAlgorithm::kBackendDefault) {
        throw std::invalid_argument(fmt::format(
            "SymmetricFactor: Options::factorization_algorithm is a Pardiso-only option and has no "
            "{} equivalent -- requires kBackendDefault on this backend",
            kBackendName));
    }
    // solve_parallelism: Pardiso-only -- Accelerate has no per-instance
    // thread control for this to parallelize a solve with.
    if (opts.solve_parallelism != SymmetricFactor::Options::SolveParallelism::kBackendDefault) {
        throw std::invalid_argument(fmt::format(
            "SymmetricFactor: Options::solve_parallelism is a Pardiso-only option and has no {} "
            "equivalent -- requires kBackendDefault on this backend",
            kBackendName));
    }
    // cnr_threads: Pardiso-only -- Accelerate has no CNR reproducibility
    // concept, and this is a guarantee a silent no-op would misrepresent
    // (see the option's own doc comment).
    if (opts.conditional_reproducibility_threads > 0) {
        throw std::invalid_argument(
            fmt::format("SymmetricFactor: Options::conditional_reproducibility_threads is a "
                        "Pardiso-only option and has no {} "
                        "equivalent -- requires 0 on this backend, got {}",
                        kBackendName, opts.conditional_reproducibility_threads));
    }
    // collect_factor_mflops: Pardiso-only -- Accelerate reports no
    // factorization-cost estimate under any configuration (see
    // FactorEvidence::factor_mflops's own doc comment), so `true` would
    // otherwise be silently ignored -- the same situation the other
    // Pardiso-only throws above exist to prevent. factor_nonzeros'
    // Accelerate counterpart, factor_size_bytes, needs no such throw: it is
    // always collected on this backend, with no option to silently ignore.
    if (opts.collect_factor_mflops) {
        throw std::invalid_argument(
            fmt::format("SymmetricFactor: Options::collect_factor_mflops is a Pardiso-only option "
                        "and has no {} "
                        "equivalent -- requires false on this backend, got true",
                        kBackendName));
    }

    // accelerate_zero_tol is this backend's own knob (checked for
    // validity here, symmetrically with how MKL's own throw for it lives in
    // pardiso_backend.cpp).
    if (opts.accelerate_zero_tol.has_value()) {
        const double value = *opts.accelerate_zero_tol;
        if (!(value > 0.0) || !std::isfinite(value)) {
            throw std::invalid_argument(fmt::format(
                "SymmetricFactor: accelerate_zero_tol must be finite and > 0, got {}", value));
        }
    }
}

// Builds the inertia evidence for a session's current factorization.
//
// The Accelerate column of the backend semantics table, in code: unlike
// Pardiso's cheap iparm readback, SparseGetInertia is a genuine,
// independently-fallible API call against the numeric factorization --
// called HERE, in the adapter, rather than cached inside AccelerateSession at
// factorize() time, precisely so the test-seam convention (docs/testing.md)
// can inject its failure without touching the MPL-derived session file. A
// query failure is reported as kQueryFailed with the counts left at their
// invalid sentinel (-1), NEVER zero-filled. perturbed_pivots is
// unconditionally absent: Accelerate has no perturbed-pivot counter, and
// absence is the honest state -- a reading on this backend may be LESS
// INFORMATIVE than the reference one, never DIFFERENTLY VALUED.
InertiaEvidence evidence_of(const AccelerateSession &session) {
    InertiaEvidence evidence;
    if (!session.has_numerics()) {
        return evidence; // kUnavailable
    }

    int n_pos = 0;
    int n_zero = 0;
    int n_neg = 0;
    int rc;
#ifdef HVEN_TESTING
    if (testing::InertiaQueryFaultInjector::active) {
        // Side-effect-free query, so overriding its return code is faithful
        // in every scenario -- see hven/detail/linear/fault_injection.h.
        rc = testing::InertiaQueryFaultInjector::injected_rc;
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
    testing::InertiaEvidenceOverride::apply(evidence, n_pos + n_zero + n_neg);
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
// gate to check (see AccelerateSession::factor_size_bytes()'s own doc
// comment); factor_nonzeros/factor_mflops stay std::nullopt
// unconditionally on this backend, which reports a byte size instead,
// never an entry count, and reports no cost estimate at all.
FactorEvidence factor_evidence_of(const AccelerateSession &session) {
    FactorEvidence evidence;
    evidence.factor_size_bytes = static_cast<Index>(session.factor_size_bytes());
    return evidence;
}

// Maps the frozen SolvePhase enum onto the SubfactorPhase AccelerateSession's
// solve_partial expects. Written as an explicit switch (not a bare
// static_cast) even though the two enums' declared orders already agree, so
// a future reordering of either one fails to compile here instead of
// silently swapping which subfactor a phase solves against. The contract has refused
// any value outside the enum.
SubfactorPhase accelerate_phase_of(SymmetricFactor::SolvePhase phase) {
    switch (phase) {
    case SymmetricFactor::SolvePhase::kForward:
        return SubfactorPhase::kForward;
    case SymmetricFactor::SolvePhase::kDiagonal:
        return SubfactorPhase::kDiagonal;
    case SymmetricFactor::SolvePhase::kBackward:
        break;
    }
    return SubfactorPhase::kBackward;
}

class AccelerateFactorSession final : public FactorSession {
  public:
    AccelerateFactorSession(const AccelerateConfig &cfg, std::uint64_t initial_epoch)
        : session_(cfg, initial_epoch) {}

    const FactorBackend &backend() const noexcept override { return platform_backend(); }

    void analyze(const SpMatRM &A) override { session_.analyze(A); }
    int factorize(const SpMatRM &A) override { return session_.factorize(A); }

    // Accelerate reports no iterative-refinement count this session can
    // honestly surface (see AccelerateConfig's doc comment) -- absent,
    // never a fabricated value.
    SolveInfo solve(const double *b, double *x, Index nrhs) const override {
        session_.solve(b, x, nrhs);
        return SolveInfo{};
    }

    SolveInfo solve_partial(SymmetricFactor::SolvePhase phase, const double *b,
                            double *x) const override {
        session_.solve_partial(accelerate_phase_of(phase), b, x);
        return SolveInfo{};
    }

    InertiaEvidence inertia() const override { return evidence_of(session_); }
    FactorEvidence factor_evidence() const override { return factor_evidence_of(session_); }

    SymmetricFactor::Options options() const override {
        const AccelerateConfig &cfg = session_.config();
        SymmetricFactor::Options opts;
        opts.decomposition = Decomposition::kLdlt;
        opts.threads = cfg.num_threads;
        opts.pivot_perturbation_exponent = cfg.pivot_perturb_exp;
        opts.max_refinement_steps = cfg.max_refinement_iters;
        opts.ordering = accelerate_ordering_of(cfg.ordering);
        opts.accelerate_zero_tol = cfg.zero_tolerance_override;
        return opts;
    }

    std::shared_ptr<FactorSession> fresh(std::uint64_t initial_epoch) const override {
        return std::make_shared<AccelerateFactorSession>(session_.config(), initial_epoch);
    }

    // Accelerate applies the count to nothing, so no analysis depends on it; the session
    // stores it, so that every co-owner reads the count in force and adopt() returns it.
    void set_threads(int num_threads) noexcept override { session_.set_num_threads(num_threads); }
    std::optional<int> shared_thread_count() const noexcept override {
        return session_.config().num_threads;
    }

    bool has_numerics() const noexcept override { return session_.has_numerics(); }
    std::uint64_t epoch() const noexcept override { return session_.epoch(); }
    std::uint64_t session_id() const noexcept override { return session_.session_id(); }
    Index dimension() const noexcept override { return session_.dim(); }

  private:
    AccelerateSession session_;
};

// By the status enumerators' names: Accelerate's codes overlap Pardiso's numerically and
// mean other things.
FailureClass failure_class(int code) noexcept {
    switch (static_cast<SparseStatus_t>(code)) {
    case SparseFactorizationFailed:
    case SparseMatrixIsSingular:
        return FailureClass::kNumericalRefusal;
    case SparseStatusOK:
    case SparseInternalError:
    case SparseParameterError:
    case SparseStatusReleased:
    default:
        return FailureClass::kBackendError;
    }
}

std::shared_ptr<FactorSession> make_session(const SymmetricFactor::Options &opts,
                                            std::uint64_t initial_epoch) {
    return std::make_shared<AccelerateFactorSession>(config_from(opts), initial_epoch);
}

std::once_flag start_up_once;

} // namespace

const FactorBackend &platform_backend() noexcept {
    // supports_partial_solve() is unconditionally false on Accelerate: perturbation
    // evidence is entirely absent on this backend (evidence_of() never populates
    // perturbed_pivots), so composability of the partial-solve stages is unverifiable by
    // construction, not merely uninvestigated. This is the frozen contract's conservative
    // rung -- never a fabricated true.
    static constexpr FactorBackend kAccelerate{&validate,
                                               &make_session,
                                               /*may_support_partial_solve=*/false,
                                               &failure_class,
                                               /*failed_factorization_reads_zero=*/true,
                                               &ensure_accelerate_initialized,
                                               start_up_once};
    return kAccelerate;
}

} // namespace hven::linear::detail
