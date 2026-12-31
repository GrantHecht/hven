// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// feasibility_kernel_seam.h -- a test seam on the QP kernel's feasibility phases
// (src/qp/kernel/feasibility_kernel.cpp), on the HVEN_TESTING convention of docs/testing.md.
//
// WHAT IT DOES. Per-thread hooks sit at seven places of the solve: after phase 0 and before the end
// point is tested (the hook may move x; the rows and the shifts are then read there), where a label
// is asked to become superbasic (the hook may refuse, as the basis layer does for a contract
// violation), after a release (the hook may hide a violated label), where the return to a saved
// point asks whether a label may enter the basis (the hook may say that repairs have barred it),
// after the solve for the multipliers of phase 1 (the hook may change them; it is told whether the
// factors were updated since they were made), and where the snapped pairs are to be opened (the
// hook may leave that out). Everything that follows is the production code.
//
// WHY. No input is known that begins or ends phase 1 at a chosen point off its working rows (phase
// 0 puts the basic variables of a start back onto them), that makes the layer refuse a label, or
// that has repairs remove one column twice between a release and the return. How far updated
// factors put a multiplier off is a matter of rounding, and a solve that is off by much is caught
// by its check. A failing row that phase 1 does not see after a release cannot come from input
// here: the violation is above the limit, the row counts as violated from half of it on, and the
// rounding of its activity is smaller than the rest. And the solve always tries the opening before
// it moves the row sides; what the move does otherwise cannot be seen from input.
//
// It compiles to nothing without HVEN_TESTING.

#ifdef HVEN_TESTING

#include <functional>
#include <span>

#include <hven/detail/qp/kernel/basis_layer.h>
#include <hven/detail/qp/kernel/release_ledger.h>

namespace hven::detail::testing {

struct FeasibilityKernelSeam {
    // Defined out of line: an inline thread_local with a constructor can lose its first value under
    // Clang 18.1.3 (llvm/llvm-project#91312).
    static thread_local std::function<void(std::span<double>)> after_phase0;
    static thread_local std::function<void(std::span<double>)> on_end_point;
    static thread_local std::function<bool(basis::Index)> refuses_superbasic;
    static thread_local std::function<bool(basis::Index)> hides_after_release;
    static thread_local std::function<bool(basis::Index)> barred_at_return;
    static thread_local std::function<void(std::span<double>, bool)> on_multipliers;
    static thread_local std::function<bool()> skips_opening;
    /// Asked for each label that is to move in phase 1: true refuses it as if it had a line in the
    /// ledger. Its size and its use are those of optimality_phase_seam.h.
    static thread_local std::function<bool(basis::Index)> refuses;
    /// Asked for each label that phase 1 prices: true keeps it out as if repairs had barred it.
    static thread_local std::function<bool(basis::Index)> bars;
    /// Shown the key of the place and the sum of the violations each time phase 1 forms them.
    static thread_local std::function<void(const kernel::PlaceKey &, const cert::ObjectiveRange &)>
        on_place;

    static void reset() {
        after_phase0 = nullptr;
        on_end_point = nullptr;
        refuses_superbasic = nullptr;
        hides_after_release = nullptr;
        barred_at_return = nullptr;
        on_multipliers = nullptr;
        skips_opening = nullptr;
        refuses = nullptr;
        on_place = nullptr;
        bars = nullptr;
    }
};

} // namespace hven::detail::testing

#endif // HVEN_TESTING
