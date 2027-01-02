// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// What SymmetricFactor asks of a sparse solver. The contract lives in
// src/linear/symmetric_factor.cpp; each solver's own part is one backend file
// (pardiso_backend.cpp, accelerate_backend.cpp), and a build holds the platform's one.
//
// A FactorSession is one analysis and the numerics computed against it. It is the unit
// of sharing: an engine and the handles emitted from it co-own one. Not internally
// synchronized -- see the thread-safety note on the public class.
//
// Lifecycle. A new session (make_session, fresh) is not analyzed: dimension() is 0 and
// it has no numerics. analyze() is called at most once on a session; one whose analyze()
// threw is discarded, never used again. After a successful analyze(), dimension() is the
// matrix's row count and stays it. The contract reads dimension() 0 as "not analyzed".

#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>

#include <hven/core/types.h>
#include <hven/linear/symmetric_factor.h>

namespace hven::linear::detail {

struct FactorBackend;

class FactorSession {
  public:
    virtual ~FactorSession() = default;

    FactorSession(const FactorSession &) = delete;
    FactorSession &operator=(const FactorSession &) = delete;

    /// @brief The symbolic phase. May set dimension() even when it then throws.
    /// @throws std::runtime_error Carrying the solver's error code on failure.
    virtual void analyze(const SpMatRM &A) = 0;

    // The numeric factorization against the analysis. Returns the solver's status, 0 on
    // success. A failure leaves no usable numerics and does not advance the epoch.
    virtual int factorize(const SpMatRM &A) = 0;

    // The sparse solver this session is one of.
    virtual const FactorBackend &backend() const noexcept = 0;

    // A full solve is two calls: before_solve(), then solve(). The first does what must be
    // done even for a solve that then throws (MKL: note a solve the analysis cannot serve
    // on its thread count). The test builds' throw injector stands between the two, in
    // place of solve(), which is why solve() does not do this itself.
    virtual void before_solve() const {}

    // Full solve. `b` and `x` are contiguous column-major buffers of dimension() * nrhs
    // doubles and must not alias. Throws std::runtime_error on a solver error.
    virtual SolveInfo solve(const double *b, double *x, Index nrhs) const = 0;

    // One stage of a solve, one right-hand side. Throws as solve() does.
    virtual SolveInfo solve_partial(SymmetricFactor::SolvePhase phase, const double *b,
                                    double *x) const = 0;

    // Whether the three stages of solve_partial() compose to a solve on these numerics,
    // under the engine's options. Never true where that is not known. Asked only of a
    // solver whose FactorBackend::may_support_partial_solve is set.
    virtual bool supports_partial_solve(const SymmetricFactor::Options &) const { return false; }

    // The evidence of the current factorization.
    virtual InertiaEvidence inertia() const = 0;
    virtual FactorEvidence factor_evidence() const = 0;

    // The Options that describe this session, for adopt(). The dense-arm fields are not
    // the session's and stay at their defaults.
    virtual SymmetricFactor::Options options() const = 0;

    // A new session, not yet analyzed, on this session's configuration.
    virtual std::shared_ptr<FactorSession> fresh(std::uint64_t initial_epoch) const = 0;

    // A live thread-count change. The count a session carries where it belongs to the
    // session and a co-owner's change is seen; std::nullopt where each engine's count is
    // its own.
    virtual void set_threads(int) noexcept {}
    virtual std::optional<int> shared_thread_count() const noexcept { return std::nullopt; }

    // False when a factorization under `opts` needs a new analysis. It speaks about the
    // options only: a session not yet analyzed may answer true.
    virtual bool analysis_serves(const SymmetricFactor::Options &) const { return true; }

    // The thread count the AnalysisTally key carries; 0 where no analysis depends on it.
    virtual int analysis_key_threads() const noexcept { return 0; }

    virtual bool has_numerics() const noexcept = 0;
    virtual std::uint64_t epoch() const noexcept = 0;
    virtual std::uint64_t session_id() const noexcept = 0;
    virtual Index dimension() const noexcept = 0;

#ifdef HVEN_TESTING
    // Where a backend records what a test observes (fault_injection.h): before and after
    // the symbolic phase, and before the numeric one.
    virtual void observe_analysis_issued() const {}
    virtual void observe_analyzed() const {}
    virtual void observe_factorization_issued() const {}
#endif

  protected:
    FactorSession() = default;
};

// What a solver's failed factorization was: the matrix refused for its NUMBERS (a zero
// pivot, a singular block), or a failure of the solver itself.
enum class FailureClass { kNumericalRefusal, kBackendError };

// A sparse solver, as the contract and the KKT layer reach it.
struct FactorBackend {
    // Refuses, with std::invalid_argument, the Options this solver cannot honour. Runs
    // after the checks every solver shares.
    void (*validate)(const SymmetricFactor::Options &opts);

    // A new session, not yet analyzed, configured from `opts`. `initial_epoch` continues
    // the engine's epoch sequence.
    std::shared_ptr<FactorSession> (*make_session)(const SymmetricFactor::Options &opts,
                                                   std::uint64_t initial_epoch);

    // False where no session of this solver ever answers supports_partial_solve() true.
    // The contract then answers without reading the session, which a co-owner may be
    // refactorizing.
    bool may_support_partial_solve;

    // Of a non-zero status that factorize() returned, or of a code the solver does not
    // know. The same number means different things to different solvers, and in a solve it
    // can mean that memory was refused. hven's own sentinels are not asked about here
    // (computation_info_of, kkt_factorization.h).
    FailureClass (*failure_class)(int code) noexcept;

    // Whether the KKT layer reads zero inertia counts, factor size and cost after a failed
    // factorization of this solver, or the invalid counts as reported and the metrics of
    // the last success (KktFactorization::record_failed_factorization).
    bool failed_factorization_reads_zero;

    // The solver's one-time work for the process, ahead of the first factorization, so that
    // no factorization carries its cost. Called once, under start_up_once
    // (detail::ensure_solver_initialized).
    // `default_threads` is the interior-point engine's default count, for a solver that
    // reads a count once for the whole process.
    void (*start_up)(int default_threads);

    // This solver's own flag for start_up(), so that each solver of a process gets its call.
    std::once_flag &start_up_once;
};

// The sparse solver of this build, defined by its backend file.
const FactorBackend &platform_backend() noexcept;

// The door from a factor to what it holds.
struct FactorAccess {
    // The sparse solver whose codes and rules speak for `factor`: its session's, and the build's
    // where it holds no sparse session.
    static const FactorBackend &backend(const SymmetricFactor &factor) noexcept {
        return factor.session_ ? factor.session_->backend() : platform_backend();
    }

    // The sparse session itself. A test puts a double of a solver's in it.
    static std::shared_ptr<FactorSession> &session(SymmetricFactor &factor) noexcept {
        return factor.session_;
    }

    // The dense arm's session. A test sees through it that a factor released it.
    static std::shared_ptr<DenseSession> &dense(SymmetricFactor &factor) noexcept {
        return factor.dense_;
    }
};

} // namespace hven::linear::detail
