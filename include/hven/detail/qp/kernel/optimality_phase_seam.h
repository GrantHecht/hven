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
// a certificate. stops ends the loop at a chosen place as if the curvature had no bound, and
// without_matrix lets the loop's run over the labels of the factor fail; on_bound sees what is kept
// of it and the factor; on_trial alters the run before one joins. loses and is_late take away what
// the Newton step of these labels rests on. repeats makes a part of an iteration do nothing but ask
// for another one. ledger, refuses, ledger_lines and free_releases change the ledger of releases.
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
#include <hven/detail/qp/kernel/reduced_hessian_run.h>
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
    /// true ends the solve as if the curvature had no bound.
    static inline thread_local std::function<bool(cert::Index, cert::Index)> stops{};
    /// Asked in the same places: a held label that is from now on the released one, as if it had
    /// moved here, or -1.
    static inline thread_local std::function<cert::Index()> carries{};
    /// Asked after each run over the labels of the factor: true takes away its matrix and its
    /// bound, as if the reduced Hessian were not positive definite.
    static inline thread_local std::function<bool()> without_matrix{};
    /// The same for the bound alone: the matrix stays.
    static inline thread_local std::function<bool()> without_bound{};
    /// Told before each part of an iteration: the factor, the bound that is kept beside it, and the
    /// labels of the basis.
    static inline thread_local std::function<void(
        const cert::ReducedFactor &, const cert::KeptBound &, std::span<const cert::Index>)>
        on_bound{};
    /// Asked for each label that the first choice could take: true holds it, so that it has to join
    /// by itself.
    static inline thread_local std::function<bool(cert::Index)> holds_back{};
    /// A label refused for the error of its own column is asked again after an exchange, as every
    /// other refused label is.
    static inline thread_local bool own_column_ends_with_the_basis = false;
    /// May alter what the trial finds before the label joins the factor without a move;
    /// without_matrix and without_bound are not asked there.
    static inline thread_local std::function<void(kernel::ReducedRun &, cert::Index)> on_trial{};
    /// Asked before the labels of the factor make a Newton step, with whether a label that was put
    /// back has asked for it: true loses the factor and the bound of its curvature.
    static inline thread_local std::function<bool(bool)> loses{};
    /// Asked in the same place: true makes this step the first one that needs the bound, and loses
    /// that.
    static inline thread_local std::function<bool()> is_late{};
    /// The largest multiplier that the step before this one is said to have had.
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
        without_matrix = nullptr;
        without_bound = nullptr;
        on_bound = nullptr;
        holds_back = nullptr;
        own_column_ends_with_the_basis = false;
        on_trial = nullptr;
        loses = nullptr;
        is_late = nullptr;
        late_size = std::numeric_limits<double>::infinity();
        repeats = nullptr;
    }
};

} // namespace hven::detail::testing

#endif // HVEN_TESTING
