// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// optimality_phase_seam.h -- the test seam of the QP kernel's optimality phase.
//
// WHAT. on_multipliers may change the solution for the multipliers after its check, and
// on_direction the direction that is about to be followed; both are told whether the factors were
// updated since they were made. on_rates may change the rates of a direction, by label, before the
// ratio test reads them, and on_entering a column that may replace the basic label that ends a
// step: its entry in that label's row, and whether repairs have barred it. refuses_step says of a
// direction that it cannot be followed, as if its new point were not finite, and refuses_end_point
// that the point after a reset fails its test. on_change may alter the exact change of the
// objective between the two stored points of a step of the search for a way down, and is told the
// label that stops the step. on_finished_point may move a finished point before its tests, on_caps
// may alter the tests, and on_reading the answer of the basis layer to the reading of the basis for
// a certificate. stops ends the loop at a chosen place as if a sign were open,
// on_factor sees the factor of the reduced Hessian, holds_back keeps labels out of its first one
// and leaves_out out of one that is formed anew, and on_joining may alter the column with which a
// label asks to join it. loses gives it up before a Newton step, and is_late says that enough full
// ones were made to judge this one. repeats makes a part of an iteration do nothing but ask for
// another one. ledger, refuses, ledger_lines and free_releases change the ledger of releases.
// Everything that follows is the production code.
//
// WHY. How far updated factors put a multiplier or a direction off is a matter of rounding, and a
// solve that is off by much is caught by its check. The rates that decide these cases are rounding
// noise or differ by eleven orders of magnitude, and no input is known whose step cannot be made
// at a chosen place or that has repairs remove one column twice before it is to enter.
// A point that is no end, or a multiplier of the wrong sign at one, would be a defect of the loop.
//
// It compiles to nothing without HVEN_TESTING.

#ifdef HVEN_TESTING

#include <cstddef>
#include <functional>
#include <limits>
#include <span>
#include <vector>

#include <hven/detail/qp/kernel/basis_layer.h>
#include <hven/detail/qp/kernel/descent_certificate.h>
#include <hven/detail/qp/kernel/optimality_ratio.h>
#include <hven/detail/qp/kernel/reduced_factor.h>
#include <hven/detail/qp/kernel/reduced_start.h>
#include <hven/detail/qp/kernel/release_ledger.h>
#include <hven/detail/qp/kernel/terminal_caps.h>

namespace hven::detail::testing {

struct OptimalityPhaseSeam {
    /// The ledger of releases: as it is; everything but that a refused label is passed over, so
    /// that a solve with the rule and one without it do the same work beside it; or not at all.
    enum class Ledger { kOn, kNoRefusal, kOff };
    static inline thread_local Ledger ledger = Ledger::kOn;
    /// Asked for each label that could be released, where the release is read: true refuses it as
    /// if it had a line.
    static inline thread_local std::function<bool(cert::Index)> refuses{};
    /// Its size in lines, read when a solve begins.
    static inline thread_local std::size_t ledger_lines = kernel::ReleaseLedger::kMostLines;
    /// The releases after a milestone that are not read, of both phases, read when a solve begins.
    static inline thread_local std::int64_t free_releases = kernel::ReleaseLedger::kFreeReleases;

    static inline thread_local std::function<void(std::span<double>, bool)> on_multipliers{};
    /// May alter the multipliers of the second solve before they are compared with the first ones.
    static inline thread_local std::function<void(std::span<double>)> on_refinement{};
    /// May alter the outcome of that solve, so that it has failed.
    static inline thread_local std::function<void(basis::LayerOutcome &)> on_second_solve{};
    static inline thread_local std::function<void(std::span<double>, bool)> on_direction{};
    static inline thread_local std::function<void(std::span<double>)> on_rates{};
    static inline thread_local std::function<void(kernel::EnteringColumn &)> on_entering{};
    /// Asked for each direction that could be followed: true, and it cannot, as if its new point
    /// were not finite.
    static inline thread_local std::function<bool()> refuses_step{};
    static inline thread_local std::function<bool()> refuses_end_point{};
    /// May alter the exact change of the objective by a step of the search for a way down; the
    /// second argument is the label that stops the step.
    static inline thread_local std::function<void(cert::ObjectiveChange &, cert::Index)>
        on_change{};
    /// Asked where the report on a ray without a side has been formed: true says that it does not
    /// stand.
    static inline thread_local std::function<bool()> refuses_ray{};
    /// May move the point at which nothing is left to release, before it is tested.
    static inline thread_local std::function<void(std::span<double>)> on_finished_point{};
    static inline thread_local std::function<void(cert::TerminalCaps &)> on_caps{};
    static inline thread_local std::function<void(basis::LayerOutcome &)> on_reading{};
    /// May alter the list of superbasic labels that the certificate reads from the states.
    static inline thread_local std::function<void(std::vector<cert::Index> &)> on_free{};
    /// Asked before each part of an iteration, with the iteration and the released label or -1:
    /// true ends the solve as if the sign of a multiplier were open.
    static inline thread_local std::function<bool(cert::Index, cert::Index)> stops{};
    /// Asked in the same places: a held label that is from now on the released one, as if it had
    /// moved here, or -1.
    static inline thread_local std::function<cert::Index()> carries{};
    /// Told before each part of an iteration: the factor, and the labels of the basis.
    static inline thread_local std::function<void(const cert::ReducedFactor &,
                                                  std::span<const cert::Index>)>
        on_factor{};
    /// Asked for each label that the first choice could take: true holds it, so that it has to join
    /// by itself.
    static inline thread_local std::function<bool(cert::Index)> holds_back{};
    /// Asked for each label of a factor that is formed anew: true leaves it out, as if its pivot
    /// had failed.
    static inline thread_local std::function<bool(cert::Index)> leaves_out{};
    /// May alter the column with which this label asks to join the factor.
    static inline thread_local std::function<void(kernel::ReducedEntries &, cert::Index)>
        on_joining{};
    /// Asked before the labels of the factor make a Newton step, with whether a label that was put
    /// back has asked for it: true loses the factor.
    static inline thread_local std::function<bool(bool)> loses{};
    /// Asked in the same place: true, and the count of full steps is set to kFullNewtonSteps,
    /// with `late_size` as the largest multiplier before the last of them.
    static inline thread_local std::function<bool()> is_late{};
    /// The largest multiplier, in units of its limit, before that last full step.
    static inline thread_local double late_size = std::numeric_limits<double>::infinity();

    /// Asked before each part of an iteration: true makes this one do nothing but ask for another.
    static inline thread_local std::function<bool()> repeats{};

    static void reset() {
        ledger = Ledger::kOn;
        refuses = nullptr;
        ledger_lines = kernel::ReleaseLedger::kMostLines;
        free_releases = kernel::ReleaseLedger::kFreeReleases;
        on_multipliers = nullptr;
        on_refinement = nullptr;
        on_second_solve = nullptr;
        on_direction = nullptr;
        on_rates = nullptr;
        on_entering = nullptr;
        refuses_step = nullptr;
        refuses_end_point = nullptr;
        on_change = nullptr;
        refuses_ray = nullptr;
        on_finished_point = nullptr;
        on_caps = nullptr;
        on_reading = nullptr;
        on_free = nullptr;
        stops = nullptr;
        carries = nullptr;
        on_factor = nullptr;
        holds_back = nullptr;
        leaves_out = nullptr;
        on_joining = nullptr;
        loses = nullptr;
        is_late = nullptr;
        late_size = std::numeric_limits<double>::infinity();
        repeats = nullptr;
    }
};

} // namespace hven::detail::testing

#endif // HVEN_TESTING
