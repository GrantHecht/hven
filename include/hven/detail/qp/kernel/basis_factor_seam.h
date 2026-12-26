// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// basis_factor_seam.h -- a test seam on the basis factorization's calls into the LU library
// (src/qp/kernel/basis_factor.cpp), on the HVEN_TESTING convention of docs/testing.md.
//
// WHAT IT DOES. Per-thread hooks sit where the wrapper receives an answer from the library: after a
// factorization or a pivot selection is asked for (the hook may answer in the library's place),
// after a solve (the hook may alter the output) and after an update (the hook may alter the
// result). Two more may alter the condition reading that factor_condition() returns, and answer a
// certified reading that is about to be made as one that refutes the basis. One gets the library's
// object right before each factorization on it, to spoil the storage that the object keeps from
// earlier ones, which no result may depend on. The reactions
// that follow are the production code. An injected factorization answer leaves the library's object
// untouched and is treated as leaving no usable factors.
//
// WHY. An unstable factorization at a chosen ladder entry, an overflow on a chosen object and the
// library's misuse statuses are not reachable, or not at a chosen place, from finite input. A
// reading bounds its own error, so no altered solve makes it refute a sound basis.
//
// It compiles to nothing without HVEN_TESTING.

#ifdef HVEN_TESTING

#include <functional>
#include <optional>
#include <span>
#include <vector>

#include <hven/detail/qp/kernel/basis_factor.h>

namespace lusol {
class Factorization;
}

namespace hven::detail::testing {

struct BasisFactorSeam {
    enum class Object { kWorking, kRank };
    enum class Status { kSingular, kNonFinite, kOutOfStorage, kNonFiniteInput, kNoDiagonalPivot };
    struct FactorAnswer {
        Status status;
        std::vector<basis::Removal> flags; ///< for kSingular: what the factorization flagged
    };
    enum class Solve { kForward, kTranspose, kSpike };
    struct Update {
        basis::UpdateOutcome outcome;
        double diagonal;
        double norm;
    };

    /// The positions that the library gives for its last factorization: of position k the row and
    /// the column, the positions it flags, and the column of the smallest diagonal, -1 if none.
    struct Positions {
        Object object = Object::kRank; ///< a rectangular pivot selection is of kRank too
        std::vector<basis::Index> row;
        std::vector<basis::Index> column;
        std::vector<basis::Index> flagged;
        basis::Index smallest = -1;
    };

    /// What the library is asked for; `entry` is the ladder entry, 0 on kRank.
    struct Request {
        Object object;
        int entry;
        int pivoting; ///< 0 partial, 1 rook, 2 complete
        double factor_tolerance;
        double singularity_tolerance;
        bool keep_factors;
    };
    static inline thread_local std::function<std::optional<FactorAnswer>(const Request &)>
        on_factorize{};
    /// Before the library factorizes on this object. It must leave the options as they are.
    static inline thread_local std::function<void(lusol::Factorization &)> before_factorization{};
    static inline thread_local std::function<void(Solve, std::span<double>)> on_solve{};
    static inline thread_local std::function<void(Update &)> on_update{};
    /// Answers a rectangular pivot selection in the library's place: kNonFinite or kOutOfStorage.
    static inline thread_local std::function<std::optional<Status>()> on_select{};
    /// May alter the positions before they are checked. The library's own arrays stay as they are.
    static inline thread_local std::function<void(Positions &)> on_positions{};
    /// May alter a defined condition reading on its way to the caller.
    static inline thread_local std::function<void(double &)> on_condition{};
    /// Asked before a certified reading is made: true refutes the basis.
    static inline thread_local std::function<bool()> refutes{};

    static void reset() {
        on_factorize = nullptr;
        before_factorization = nullptr;
        on_solve = nullptr;
        on_update = nullptr;
        on_select = nullptr;
        on_positions = nullptr;
        on_condition = nullptr;
        refutes = nullptr;
    }
};

} // namespace hven::detail::testing

#endif // HVEN_TESTING
