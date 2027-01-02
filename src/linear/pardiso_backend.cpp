// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// What only MKL Pardiso has, behind detail::FactorSession
// (hven/detail/linear/factor_session.h): the option rules and maps, one thread count
// per analysis, the evidence, and the test observers. The contract is in
// symmetric_factor.cpp; the Pardiso calls are in pardiso_session.cpp.

#include <algorithm>
#include <memory>
#include <optional>
#include <stdexcept>

#include <fmt/format.h>

#include <hven/detail/linear/factor_session.h>
#include <hven/detail/linear/fault_injection.h>
#include <hven/detail/linear/pardiso_session.h>
#include <hven/detail/linear/thread_scope.h>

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

namespace hven::linear::detail {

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
    return std::clamp(omp_get_thread_limit(), 1, kMaxFactorizationThreads);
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
bool count_moved(const PardisoSession &session, const SymmetricFactor::Options &opts) {
    return session.analysis_spent() ||
           session.config().num_threads != session_threads(opts.threads);
}

// A solve on fewer threads than the session's count spends its analysis (never taken
// back), so the next factorization takes a new one.
void note_solve_threads(const PardisoSession &session) {
    if (available_threads() < session.config().num_threads) {
        session.spend_analysis();
    }
}

PardisoConfig config_from(const SymmetricFactor::Options &opts) {
    PardisoConfig cfg;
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

// Refuses what Pardiso cannot honour, and what Intel documents as not to be combined.
void validate(const SymmetricFactor::Options &opts) {
    // accelerate_zero_tol is Accelerate's own knob (it overrides
    // Accelerate's zeroTolerance directly); MKL has no zeroTolerance
    // concept for it to override, so a present value here would otherwise be
    // silently ignored on this backend.
    if (opts.accelerate_zero_tol.has_value()) {
        throw std::invalid_argument(fmt::format(
            "SymmetricFactor: Options::accelerate_zero_tol is an Accelerate-only option and "
            "has no MKL equivalent -- requires std::nullopt on this backend, got {}",
            *opts.accelerate_zero_tol));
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
    if (opts.matrix_scaling && !opts.weighted_matching) {
        throw std::invalid_argument(fmt::format(
            "SymmetricFactor: matrix_scaling == true requires weighted_matching == true -- Intel "
            "documents scaling for symmetric indefinite matrices (mtype = -2, this class's own "
            "matrix type) as usable only when symmetric weighted matching is applied (iparm[12] = "
            "1), got matrix_scaling = true, weighted_matching = {}",
            opts.weighted_matching));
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
    if (opts.conditional_reproducibility_threads > 0 &&
        opts.ordering != SymmetricFactor::Options::Ordering::kNestedDissection) {
        throw std::invalid_argument(fmt::format(
            "SymmetricFactor: conditional_reproducibility_threads > 0 (CNR mode) requires ordering "
            "== "
            "Ordering::kNestedDissection -- Intel documents CNR as reproducible only under the "
            "non-parallel nested dissection algorithm (iparm[1] = 2); every other ordering, "
            "including kBackendDefault, is documented-incompatible or unverified, got "
            "conditional_reproducibility_threads "
            "= {} with a non-kNestedDissection ordering",
            opts.conditional_reproducibility_threads));
    }

    // The two-level factorization algorithm requires nested-dissection
    // ordering. Intel (same reference, the iparm[23] entry): "NOTE: If a
    // two-level factorization algorithm is chosen (that is, iparm[23]=1),
    // then only nested dissection algorithms are available (iparm[1]=2 or
    // iparm[1]=3)." kBackendDefault and kMinimumDegree both throw.
    if (opts.factorization_algorithm ==
            SymmetricFactor::Options::FactorizationAlgorithm::kTwoLevel &&
        opts.ordering != SymmetricFactor::Options::Ordering::kNestedDissection &&
        opts.ordering != SymmetricFactor::Options::Ordering::kParallelNestedDissection) {
        throw std::invalid_argument(fmt::format(
            "SymmetricFactor: factorization_algorithm == kTwoLevel requires ordering == "
            "kNestedDissection or kParallelNestedDissection -- Intel documents that the two-level "
            "algorithm only supports nested dissection orderings (iparm[1] = 2 or 3), got ordering "
            "= {} (Options::Ordering enum value)",
            static_cast<int>(opts.ordering)));
    }

    // The two-level factorization algorithm is documented incompatible with
    // scaling and matching. Intel (same reference, the iparm[23] entry):
    // "Disable iparm[10] (scaling) and iparm[12]=1 (matching) when using
    // the two-level factorization algorithm."
    if (opts.factorization_algorithm ==
            SymmetricFactor::Options::FactorizationAlgorithm::kTwoLevel &&
        (opts.matrix_scaling || opts.weighted_matching)) {
        throw std::invalid_argument(fmt::format(
            "SymmetricFactor: factorization_algorithm == kTwoLevel requires matrix_scaling == "
            "false and weighted_matching == false -- Intel documents that scaling and matching "
            "must be disabled when using the two-level factorization algorithm, got matrix_scaling "
            "= {}, weighted_matching = {}",
            opts.matrix_scaling, opts.weighted_matching));
    }
}

// Builds the inertia evidence for a session's current factorization.
//
// The MKL column of the backend semantics table, in code: Pardiso reports the
// positive and negative counts and nothing else, so the zero class is derived
// by subtraction and flagged as derived; the perturbed-pivot counter is
// always present after a successful factorization on this backend, so it is
// reported as a value, never as an absence.
InertiaEvidence evidence_of(const PardisoSession &session) {
    InertiaEvidence evidence;
    evidence.state = InertiaEvidence::State::kObserved;
    evidence.positive = session.num_pos_eigs();
    evidence.negative = session.num_neg_eigs();
    evidence.zero = session.dim() - evidence.positive - evidence.negative;
    evidence.zero_is_derived = true;
    evidence.perturbed_pivots = session.num_perturbed_pivots();
#ifdef HVEN_TESTING
    testing::InertiaEvidenceOverride::apply(evidence, session.dim());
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
FactorEvidence factor_evidence_of(const PardisoSession &session) {
    FactorEvidence evidence;
    evidence.factor_nonzeros = session.factor_nonzeros();
    if (session.has_factor_mflops()) {
        evidence.factor_mflops = session.factor_mflops();
    }
    return evidence;
}

// The contract has refused any value outside the enum.
int pardiso_phase_of(SymmetricFactor::SolvePhase phase) {
    switch (phase) {
    case SymmetricFactor::SolvePhase::kForward:
        return 331;
    case SymmetricFactor::SolvePhase::kDiagonal:
        return 332;
    case SymmetricFactor::SolvePhase::kBackward:
        break;
    }
    return 333;
}

class PardisoFactorSession final : public FactorSession {
  public:
    PardisoFactorSession(const PardisoConfig &cfg, std::uint64_t initial_epoch)
        : session_(cfg, initial_epoch) {}

    const FactorBackend &backend() const noexcept override { return platform_backend(); }

    void analyze(const SpMatRM &A) override { session_.analyze(A); }
    int factorize(const SpMatRM &A) override { return session_.factorize(A); }

    void before_solve() const override {
        note_solve_threads(session_);
#ifdef HVEN_TESTING
        record_config_thread_count();
#endif
    }

    SolveInfo solve(const double *b, double *x, Index nrhs) const override {
        session_.solve(b, x, nrhs);
        return solve_info();
    }

    SolveInfo solve_partial(SymmetricFactor::SolvePhase phase, const double *b,
                            double *x) const override {
        const int backend_phase = pardiso_phase_of(phase);
        note_solve_threads(session_);
        session_.solve_partial(backend_phase, b, x);
        return solve_info();
    }

    bool supports_partial_solve(const SymmetricFactor::Options &opts) const override {
        // Matching-on conjunct: composition under active backend
        // matching/scaling is unexercised at scale, and that caveat applies
        // squarely to Options::weighted_matching, which this
        // option set is the first to make reachable through hven's surface at
        // all. The predicate's design law is conservative-never-fabricated-true
        // (see its doc comment in symmetric_factor.h), so until composition
        // under matching has evidence behind it, matching being on forces this
        // predicate false -- and relaxing it later requires bench/correctness
        // evidence, not a quiet drop.
        return session_.num_perturbed_pivots() == 0 && !opts.weighted_matching;
    }

    InertiaEvidence inertia() const override { return evidence_of(session_); }
    FactorEvidence factor_evidence() const override { return factor_evidence_of(session_); }

    SymmetricFactor::Options options() const override {
        const PardisoConfig &cfg = session_.config();
        SymmetricFactor::Options opts;
        opts.decomposition = Decomposition::kLdlt;
        // The count the session runs on, not the one its emitter asked for (session_threads).
        opts.threads = cfg.num_threads;
        opts.pivot_perturbation_exponent = cfg.pivot_perturb_exp;
        opts.max_refinement_steps = cfg.max_refinement_iters;
        opts.ordering = pardiso_ordering_of(cfg.ordering);
        opts.weighted_matching = cfg.weighted_matching;
        opts.matrix_scaling = cfg.matrix_scaling;
        opts.pivot_strategy = pardiso_pivot_strategy_of(cfg.pivot_strategy);
        opts.factorization_algorithm =
            pardiso_factorization_algorithm_of(cfg.factorization_algorithm);
        opts.solve_parallelism = pardiso_solve_parallelism_of(cfg.solve_parallelism);
        opts.conditional_reproducibility_threads = cfg.cnr_threads;
        opts.collect_factor_mflops = cfg.collect_factor_mflops;
        return opts;
    }

    std::shared_ptr<FactorSession> fresh(std::uint64_t initial_epoch) const override {
        return std::make_shared<PardisoFactorSession>(session_.config(), initial_epoch);
    }

    bool analysis_serves(const SymmetricFactor::Options &opts) const override {
        return !count_moved(session_, opts);
    }
    int analysis_key_threads() const noexcept override { return session_.config().num_threads; }

    bool has_numerics() const noexcept override { return session_.has_numerics(); }
    std::uint64_t epoch() const noexcept override { return session_.epoch(); }
    std::uint64_t session_id() const noexcept override { return session_.session_id(); }
    Index dimension() const noexcept override { return session_.dim(); }

#ifdef HVEN_TESTING
    void observe_analysis_issued() const override {
        testing::ThreadCountObserver::analysis_config_num_threads = session_.config().num_threads;
    }

    void observe_analyzed() const override {
        // Pure observation, not injection -- see PardisoIparmObserver's own doc
        // comment (fault_injection.h) for why this is the ordering/
        // weighted_matching don't-write-by-default rule's only executable
        // coverage. Reads the accessors unconditionally: they are real,
        // non-test-gated PardisoSession API (pardiso_session.h), so this hook's
        // only effect is recording their result into a testing-only struct.
        testing::PardisoIparmObserver::recorded = true;
        testing::PardisoIparmObserver::last_ordering_iparm = session_.ordering_iparm();
        testing::PardisoIparmObserver::last_weighted_matching_iparm =
            session_.weighted_matching_iparm();
    }

    void observe_factorization_issued() const override {
        testing::ThreadCountObserver::factorize_config_num_threads = session_.config().num_threads;
    }
#endif

  private:
    SolveInfo solve_info() const {
        SolveInfo info;
        info.refinement_steps = session_.refinement_iters();
        return info;
    }

#ifdef HVEN_TESTING
    // Records the thread count STORED IN THE SESSION CONFIG as the backend call
    // about to run is issued, and the count PardisoSession::run_phase's own thread
    // scope asks for; not a measurement of what MKL then ran at. See
    // ThreadCountObserver (fault_injection.h) for exactly what that does and
    // does not establish. A boundary read through the session's ordinary
    // config() accessor.
    void record_config_thread_count() const {
        testing::ThreadCountObserver::recorded = true;
        testing::ThreadCountObserver::last_config_num_threads = session_.config().num_threads;
        testing::ThreadCountObserver::last_call_num_threads = session_.call_threads();
    }
#endif

    PardisoSession session_;
};

// Pardiso's -4 / -7 (zero or near-zero pivot) is the ordinary outcome of probing a
// perturbation during inertia correction; every other code is a hard error.
FailureClass failure_class(int code) noexcept {
    return code == -4 || code == -7 ? FailureClass::kNumericalRefusal : FailureClass::kBackendError;
}

// Brings up MKL's threading layer (the OpenMP runtime), the first-call cost a first
// factorization would otherwise carry. Not dsecnd(): its first call calibrates the clock by
// spinning to a wall-second boundary (~1 s, ~4e9 instructions) and warms nothing Pardiso
// uses.
void start_up(int) { (void)mkl_get_max_threads(); }
std::once_flag start_up_once;

std::shared_ptr<FactorSession> make_session(const SymmetricFactor::Options &opts,
                                            std::uint64_t initial_epoch) {
    return std::make_shared<PardisoFactorSession>(config_from(opts), initial_epoch);
}

} // namespace

const FactorBackend &platform_backend() noexcept {
    static constexpr FactorBackend kPardiso{&validate,
                                            &make_session,
                                            /*may_support_partial_solve=*/true,
                                            &failure_class,
                                            /*failed_factorization_reads_zero=*/false,
                                            &start_up,
                                            start_up_once};
    return kPardiso;
}

} // namespace hven::linear::detail
