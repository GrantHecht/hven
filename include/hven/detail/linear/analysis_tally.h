// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// The backend-boundary tallies (moved out of the public hven/linear/symmetric_factor.h at the M8
// API round: they are thread-local instrumentation scopes, opened only by library internals; only
// the SqpCounters fields they feed are output).

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

#include <hven/core/types.h>

namespace hven::linear::detail {

// THE ANALYSIS TALLY: a count, taken at this boundary, of the
// symbolic analyses the PLATFORM (sparse) backend completes on the calling
// thread while a tally is open -- every SymmetricFactor instance, including the
// short-lived ones an engine builds and drops inside one call, which no
// per-instance Counters can be summed over from outside -- and of the REPEATS
// among them: analyses whose key an earlier analysis in the same tally already
// carried. The key is the analyzed matrix's pattern hash (hven::pattern_hash,
// the structural key factorize()'s own pattern guard uses), its order and
// stored-entry count, and every Options field that reaches the symbolic phase
// (decomposition, ordering, weighted matching, matrix scaling, pivot strategy,
// factorization algorithm, pivot perturbation; on MKL also the count of threads
// the analysis ran on): an analysis a repeat names
// could have been skipped by reusing the earlier one's symbolic, except one that
// a solve on fewer threads had spent, so the repeat count bounds what symbolic
// reuse could save.
//
// The dense arm's analyze() runs no symbolic phase and is not counted; nor is
// the analysis of its sparse fallback, or a failed analysis
// (Counters::analyze_count's rule). Tallies nest per thread, and every open
// tally sees every counted analysis -- a nested one counts a sub-extent
// of the enclosing one's. Observation only: opening a tally changes no result.
// Not shared across threads: an analysis is seen by the tallies open on the
// thread that ran it.
class AnalysisTally {
  public:
    AnalysisTally();
    ~AnalysisTally();
    AnalysisTally(const AnalysisTally &) = delete;
    AnalysisTally &operator=(const AnalysisTally &) = delete;

    // Platform-backend symbolic analyses completed while this tally was open.
    Index analyses() const noexcept { return analyses_; }
    // Of those, the ones whose key an earlier one in this tally carried.
    Index repeats() const noexcept { return repeats_; }

    // Called by the backend adapters after each completed platform analysis.
    static void record(std::uint64_t key) noexcept;

  private:
    struct Seen;
    AnalysisTally *outer_ = nullptr;
    Index analyses_ = 0;
    Index repeats_ = 0;
    std::unique_ptr<Seen> seen_;
};

// THE SOLVE TALLY: an exact count, taken at this boundary, of the
// backend solves -- sparse Pardiso/Accelerate and the dense arm alike, full
// solves and partial solves, through a SymmetricFactor or a Factorization
// handle -- completed on the calling thread while a tally is open, split by
// the SolveContext open at the time the solve ran. Three quantities per
// context: solves (one per backend call, whatever its column count), right-hand
// side columns (a batched solve is one solve of many columns), and the iterative-
// refinement steps the backend reports having performed inside those solves
// (Pardiso's own refinement sweeps; the dense arm and Accelerate report none).
//
// The context is a thread-local label a caller opens around a region
// (SolveContextScope); it nests (the innermost wins, the enclosing one is
// restored on exit) and is read only here. kOrdinary is the label of every
// solve no scope covers. Observation only: neither the tally nor a scope
// changes any result; with no tally open record() does nothing.
enum class SolveContext : std::uint8_t {
    kOrdinary = 0, // no scope open: the EQP, SSN, IPQP and every other solve
    kDetector,     // the independent working set's dependency tests (ws_independence)
    kPolish,       // the unregularized polish loops (eqp_solve.h, bordered_eqp.h)
    kBorderRefine, // the bordered answer's refinement sweeps
    kCount
};
inline constexpr std::size_t kSolveContextCount = static_cast<std::size_t>(SolveContext::kCount);

class SolveContextScope {
  public:
    explicit SolveContextScope(SolveContext ctx) noexcept;
    ~SolveContextScope();
    SolveContextScope(const SolveContextScope &) = delete;
    SolveContextScope &operator=(const SolveContextScope &) = delete;

  private:
    SolveContext prev_;
};

class SolveTally {
  public:
    SolveTally();
    ~SolveTally();
    SolveTally(const SolveTally &) = delete;
    SolveTally &operator=(const SolveTally &) = delete;

    Index solves(SolveContext c) const noexcept { return solves_[static_cast<std::size_t>(c)]; }
    Index rhs_columns(SolveContext c) const noexcept {
        return rhs_columns_[static_cast<std::size_t>(c)];
    }
    Index refinement_steps(SolveContext c) const noexcept {
        return refinement_steps_[static_cast<std::size_t>(c)];
    }

    // Called by the backend adapters after each completed solve.
    static void record(Index rhs_columns, Index refinement_steps) noexcept;

  private:
    SolveTally *outer_ = nullptr;
    std::array<Index, kSolveContextCount> solves_{};
    std::array<Index, kSolveContextCount> rhs_columns_{};
    std::array<Index, kSolveContextCount> refinement_steps_{};
};

} // namespace hven::linear::detail
