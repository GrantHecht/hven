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

#include <cstdint>
#include <memory>
#include <optional>

#include <hven/core/types.h>
#include <hven/linear/symmetric_factor.h>

namespace hven::linear::detail {

class FactorSession {
  public:
    virtual ~FactorSession() = default;

    FactorSession(const FactorSession &) = delete;
    FactorSession &operator=(const FactorSession &) = delete;

    /// @brief The symbolic phase.
    /// @throws std::runtime_error Carrying the solver's error code on failure.
    virtual void analyze(const SpMatRM &A) = 0;

    // The numeric factorization against the analysis. Returns the solver's status, 0 on
    // success. A failure leaves no usable numerics and does not advance the epoch.
    virtual int factorize(const SpMatRM &A) = 0;

    // Called before each full solve, ahead of the call that may throw.
    virtual void before_solve() const {}

    // Full solve. `b` and `x` are contiguous column-major buffers of dimension() * nrhs
    // doubles and must not alias. Throws std::runtime_error on a solver error.
    virtual SolveInfo solve(const double *b, double *x, Index nrhs) const = 0;

    // One stage of a solve, one right-hand side. Throws as solve() does.
    virtual SolveInfo solve_partial(SymmetricFactor::SolvePhase phase, const double *b,
                                    double *x) const = 0;

    // Whether the three stages of solve_partial() compose to a solve on these numerics,
    // under the engine's options. Never true where that is not known.
    virtual bool supports_partial_solve(const SymmetricFactor::Options &opts) const = 0;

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

    // False when a factorization under `opts` needs a new analysis.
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

// A sparse solver, as the contract reaches it.
struct FactorBackend {
    // Refuses, with std::invalid_argument, the Options this solver cannot honour. Runs
    // after the checks every solver shares.
    void (*validate)(const SymmetricFactor::Options &opts);

    // A new session, not yet analyzed, configured from `opts`. `initial_epoch` continues
    // the engine's epoch sequence.
    std::shared_ptr<FactorSession> (*make_session)(const SymmetricFactor::Options &opts,
                                                   std::uint64_t initial_epoch);
};

// The sparse solver of this build, defined by its backend file.
const FactorBackend &platform_backend() noexcept;

} // namespace hven::linear::detail
