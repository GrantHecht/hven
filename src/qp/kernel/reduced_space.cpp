// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// reduced_space.cpp -- the part of the optimality phase that moves more than one superbasic label
// (detail/qp/kernel/optimality_phase.h; the state is in optimality_state.h): which labels the
// factor of the reduced Hessian holds, when it is formed anew, and the directions made with it.
// Compiled under the target's ordinary flags: nothing here is a proof that a result rests on.

#include <algorithm>
#include <cstddef>
#include <span>
#include <utility>
#include <vector>

#include <hven/detail/qp/kernel/optimality_phase_seam.h> // nothing without HVEN_TESTING
#include <hven/detail/qp/kernel/reduced_start.h>
#include <hven/detail/qp/kernel/search_direction.h>

#include "build_mode.h"
#include "solve.h"

namespace hven::detail::kernel {

// ---- the labels of the factor ----------------------------------------------------------------

cert::SparseColumns Solve::columns() const {
    return {p_.rows, p_.col_start, p_.row_index, p_.values};
}

Solve::Work Solve::settle(const LayerSolver &solver) {
    const LayerOutcome &o = solver.outcome();
    if (!absorb(o)) {
        return Work::kEnd;
    }
    if (o.event == LayerEvent::kRepaired) {
        return Work::kDone;
    }
    if (solver.refactorized()) {
        two_.newton = false;
        return Work::kAgain;
    }
    return Work::kGoOn;
}

void Solve::clear_reduced() {
    two_.reduced.clear();
    two_.newton = false;
    labels_have_changed();
}

void Solve::labels_have_changed() {
    ++two_.changes;
    reduced_has_changed();
}

void Solve::reduced_has_changed() {
    two_.newton_steps = 0;
    two_.newton_size = 0.0;
    two_.stationary = false;
    two_.aside = false;
}

Solve::Work Solve::start_factor(std::span<const Index> labels, Index &count) {
    LayerSolver solver(layer_, point(), superbasic_limit());
    const ReducedStart start =
        start_reduced_factor(columns(), hessian_, labels, solver, two_.reduced, &two_.reuse,
                             std::nullopt, !two_.whole_refused, options_.threads);
    if (start.whole_refused) {
        two_.whole_refused = true;
    }
    const Work work = settle(solver);
    if (work == Work::kEnd || work == Work::kDone) {
        return work;
    }
    count += start.columns;
    out_.reduced.columns_formed += start.formed;
    out_.reduced.starts_whole += start.whole ? 1 : 0;
    out_.reduced.starts_whole_refused += start.whole_refused ? 1 : 0;
    if (start.stop == cert::PartialCholesky::Stop::kLimit) {
        for (const Index l : labels) {
            if (two_.reduced.position(l) < 0) {
                ++out_.reduced.start_no_room;
                two_.no_room[at(l)] |= kPassedOver;
            }
        }
    }
    return work;
}

bool Solve::hold_others() {
    for (Index l = 0; l < total(); ++l) {
        if (state(l) == LabelState::kSuperbasic && l != two_.carried &&
            two_.reduced.position(l) < 0) {
            ++out_.optimality.held;
            if (!relabel(l, LabelState::kTemporary)) {
                return false;
            }
        }
    }
    return true;
}

bool Solve::hold_superbasics() {
    // At the start of the phase and after a repair the first factor is chosen. Without curvature
    // there is nothing to choose.
    while (two_.start_reduced) {
        count_round();
        two_.start_reduced = false;
        clear_reduced();
        std::vector<Index> offered;
        for (Index l = 0; l < total() && two_.largest_entry > 0.0; ++l) {
            // A label that stays held is held again by hold_others() below.
            if (state(l) == LabelState::kSuperbasic && two_.stays_held[at(l)] == 0) {
                offered.push_back(l);
            }
        }
#ifdef HVEN_TESTING
        if (testing::OptimalityPhaseSeam::holds_back) {
            std::erase_if(offered, testing::OptimalityPhaseSeam::holds_back);
        }
#endif
        if (offered.empty()) {
            break;
        }
        const Work work = start_factor(offered, out_.reduced.start_columns);
        if (work == Work::kEnd) {
            return false;
        }
        if (work != Work::kDone) {
            ++out_.reduced.starts;
            out_.reduced.start_taken += two_.reduced.size();
        }
    }
    return hold_others();
}

// ---- the factor ------------------------------------------------------------------------------

bool Solve::renew_reduced() {
    if (!two_.reduced.updated()) {
        return false;
    }
    two_.reduced.lose();
    reduced_has_changed();
    return true;
}

bool Solve::restart_reduced() {
    if (!renew_reduced()) {
        if (two_.restarted) {
            return false;
        }
        two_.restarted = true;
        two_.whole_refused = true; // the choice by pivots can leave a label out
        two_.reduced.lose();
        reduced_has_changed();
    }
    two_.renew = two_.carried >= 0;
    return true;
}

Solve::Work Solve::form_reduced() {
    if (two_.reduced.size() == 0 || two_.reduced.stands()) {
        return Work::kGoOn;
    }
    std::vector<Index> labels(two_.reduced.labels().begin(), two_.reduced.labels().end());
    const std::size_t before = labels.size();
    std::sort(labels.begin(), labels.end());
#ifdef HVEN_TESTING
    if (testing::OptimalityPhaseSeam::leaves_out) {
        std::erase_if(labels, testing::OptimalityPhaseSeam::leaves_out);
    }
#endif
    ++out_.reduced.runs;
    const Work work = start_factor(labels, out_.reduced.run_columns);
    if (work == Work::kEnd || work == Work::kDone || at(two_.reduced.size()) == before) {
        return work;
    }
    if (!hold_others()) {
        return Work::kEnd;
    }
    labels_have_changed();
    two_.newton = false;
    two_.renew = two_.carried >= 0; // its direction moves the labels that were left out
    return Work::kAgain;
}

Solve::Work Solve::stop_undecided(Index ReducedCounters::*cause) {
    // On fresh factors only: with others the choice is made again, and the matrix with it.
    const Work ask = before_end(KernelReason::kSecondOrderUnverified, EndOf::kTrial);
    if (ask != Work::kGoOn) {
        return ask;
    }
    undo_release();
    // Gradient and multipliers can be those of an earlier point.
    if (!read_gradient()) {
        return Work::kEnd;
    }
    const Work read = read_multipliers();
    if (read != Work::kGoOn) {
        return read;
    }
    const Work judged = judge_finished_point();
    if (judged == Work::kEnd) {
        ++(out_.reduced.*cause);
    } else {
        ++count_.exit_answer_discarded; // a repair: the solve goes on
    }
    return judged;
}

// ---- the directions --------------------------------------------------------------------------

bool Solve::is_stationary() const {
    const basis::BasisFactor &f = layer_.factor();
    return two_.stationary && two_.stationary_updates == f.updates() &&
           two_.stationary_factorization == f.counters().working_factorizations;
}

void Solve::keep_stationary() {
    const basis::BasisFactor &f = layer_.factor();
    two_.stationary = true;
    two_.stationary_updates = f.updates();
    two_.stationary_factorization = f.counters().working_factorizations;
}

// The number of rows that share a limit can change between two readings, so that it has no part in
// the comparison of the two.
double Solve::largest_reduced_multiplier() const {
    double largest = 0.0;
    for (const Index l : two_.reduced.labels()) {
        const double d = two_.multiplier[at(l)];
        const double limit = limit_of(l, Reach::kNewton, Share::kWhole);
        largest = std::max(largest, limit > 0.0 ? std::abs(d) / limit : kInf);
    }
    return largest;
}

Solve::Work Solve::move_reduced() {
    const std::span<const Index> labels = two_.reduced.labels();
    if (is_stationary() || std::none_of(labels.begin(), labels.end(), [&](Index l) {
            const double d = two_.multiplier[at(l)];
            return two_.asked ? d != 0.0 : beyond_tolerance(l, d, Reach::kNewton);
        })) {
        return Work::kGoOn;
    }
#ifdef HVEN_TESTING
    if (testing::OptimalityPhaseSeam::loses && testing::OptimalityPhaseSeam::loses(two_.asked)) {
        two_.reduced.lose();
    }
    if (testing::OptimalityPhaseSeam::is_late && testing::OptimalityPhaseSeam::is_late()) {
        two_.newton_steps = kFullNewtonSteps;
        two_.newton_size = testing::OptimalityPhaseSeam::late_size;
    }
#endif
    const Work formed = form_reduced();
    if (formed != Work::kGoOn) {
        return formed;
    }
    // A size of 0 or one that is not finite cannot be halved.
    if (two_.newton_steps >= kFullNewtonSteps &&
        !(is_finite(two_.newton_size) &&
          largest_reduced_multiplier() < kNewtonGain * two_.newton_size)) {
        if (two_.reduced.turned() && renew_reduced()) {
            return Work::kAgain;
        }
        ++out_.reduced.newton_not_halved; // the other labels have their turn, then the tests
        return Work::kGoOn;
    }
    LayerSolver solver(layer_, point(), superbasic_limit());
    const DirectionReason why =
        newton_direction({columns(), hessian_, two_.reduced, solver, &two_.direction_work},
                         two_.multiplier, two_.direction);
    const Work work = settle(solver);
    if (work != Work::kGoOn) {
        return work;
    }
    if (why != DirectionReason::kNone) {
        if (restart_reduced()) {
            return Work::kAgain;
        }
        raise(BasisReason::kNonfiniteSolve);
        return Work::kEnd;
    }
    ++out_.reduced.newton_directions;
    two_.far.clear();
    two_.newton = true;
    return Work::kGoOn;
}

Solve::Work Solve::conjugate(Index q) {
    if (two_.reduced.size() == 0) {
        return Work::kGoOn;
    }
    LayerSolver solver(layer_, point(), superbasic_limit());
    const DirectionReason why = make_conjugate(
        {columns(), hessian_, two_.reduced, solver, &two_.direction_work}, q, two_.direction);
    const Work work = settle(solver);
    if ((work == Work::kGoOn || work == Work::kAgain) && why != DirectionReason::kNone) {
        if (restart_reduced()) {
            return Work::kAgain;
        }
        raise(BasisReason::kNonfiniteSolve); // an overflow: each solve had an answer
        return Work::kEnd;
    }
    return work; // also with kAgain the direction is conjugate now
}

void Solve::pass_over(Index l) {
    out_.reduced.limit_passed += (two_.no_room[at(l)] & kPassedOver) == 0 ? 1 : 0;
    two_.no_room[at(l)] |= kPassedOver;
}

Solve::Work Solve::join_carried() {
    const Index q = two_.carried;
    const bool refused = two_.refused_at[at(q)] == two_.changes;
    if (refused || !two_.reduced.full()) {
        return try_carried(refused);
    }
    if ((two_.no_room[at(q)] & kRefusedOnce) != 0) {
        // The minimizer over both needs both columns. Alternating steps only come nearer.
        (void)two_.let_go();
        two_.released = -1; // it stays where it is, also if it has not moved
        end(KernelStatus::kSizeLimit, KernelReason::kSuperbasicLimit);
        return Work::kEnd;
    }
    pass_over(q);
    two_.no_room[at(q)] |= kRefusedOnce;
    return hold_at_minimizer();
}

// Released here again it would do the same, before the others had their turn: so it is set aside
// where nothing has been gained by it.
Solve::Work Solve::hold_at_minimizer() {
    if (two_.released == two_.carried && !two_.moved) {
        return drop_step(); // back to where it was
    }
    return hold_carried() ? Work::kDone : Work::kEnd;
}

Solve::Work Solve::ask_to_join(Index q, bool &joins) {
    joins = false;
    for (;;) {
        // Where a label is left out of a new factor, or the basis is factorized anew, the question
        // stays the same: x is at the minimizer already.
        if (const Work formed = form_reduced(); formed == Work::kEnd || formed == Work::kDone) {
            return formed;
        }
        std::vector<Index> labels(two_.reduced.labels().begin(), two_.reduced.labels().end());
        labels.push_back(q);
        LayerSolver solver(layer_, point(), superbasic_limit());
        ReducedEntries column = reduced_entries(columns(), hessian_, labels, solver, &two_.reuse);
        ++out_.reduced.trials;
        ++out_.reduced.trial_columns;
        out_.reduced.columns_formed += column.formed ? 1 : 0;
#ifdef HVEN_TESTING
        if (testing::OptimalityPhaseSeam::on_joining) {
            testing::OptimalityPhaseSeam::on_joining(column, q);
        }
#endif
        const LayerOutcome &o = solver.outcome();
        if (o.event == LayerEvent::kStatus && solve_failed(o.reason) && o.repaired.empty() &&
            layer_.factor().usable()) {
            ++out_.reduced.trials_failed; // of this label alone: the others go on
            return Work::kGoOn;
        }
        const Work work = settle(solver);
        if (work == Work::kEnd || work == Work::kDone) {
            return work;
        }
        joins = column.reason == ReducedReason::kNone && two_.reduced.append(q, column.entry);
        if (joins || !renew_reduced()) {
            return Work::kGoOn;
        }
    }
}

Solve::Work Solve::append_carried(Index q, bool &kept) {
    kept = false;
    if (!two_.reduced.stands() || two_.reduced.size() < 2 || two_.reduced.full()) {
        return Work::kGoOn;
    }
    if (std::none_of(two_.columns.begin(), two_.columns.end(),
                     [](const EnteringColumn &c) { return !c.carried && c.entry != 0.0; })) {
        return Work::kGoOn;
    }
    std::vector<Index> labels(two_.reduced.labels().begin(), two_.reduced.labels().end());
    labels.push_back(q);
    LayerSolver solver(layer_, point(), superbasic_limit());
    ReducedEntries column = reduced_entries(columns(), hessian_, labels, solver, &two_.reuse);
    out_.reduced.columns_formed += column.formed ? 1 : 0;
    const LayerOutcome &o = solver.outcome();
    if (o.event == LayerEvent::kStatus && solve_failed(o.reason) && o.repaired.empty() &&
        layer_.factor().usable()) {
        return Work::kGoOn; // as ask_to_join(): the column of this label alone failed
    }
    const Work work = settle(solver);
    if (work == Work::kEnd || work == Work::kDone) {
        return work;
    }
    if (work == Work::kAgain || column.reason != ReducedReason::kNone) {
        return Work::kGoOn; // B was factorized anew, or the column cannot be used
    }
    kept = two_.reduced.append(q, column.entry);
    return Work::kGoOn;
}

Solve::Work Solve::try_carried(bool refused) {
    const Index q = two_.carried;
    // x has moved, and factors that are made anew on the way read the gradient.
    if (!read_gradient()) {
        return Work::kEnd;
    }
    bool joins = false;
    if (!refused) {
        if (const Work work = ask_to_join(q, joins); work != Work::kGoOn) {
            return work;
        }
    }
    if (joins) {
        (void)two_.let_go();
        two_.released = -1; // it stays where it is, also if it has not moved
        ++out_.reduced.joined;
        labels_have_changed();
        return Work::kDone;
    }
    two_.refused_at[at(q)] = two_.changes;
    ++out_.reduced.joins_held;
    return hold_at_minimizer();
}

// ---- a new side ------------------------------------------------------------------------------

Solve::Work Solve::turn_carried(Index l, std::span<const double> row, bool &stays) {
    stays = false;
    if (two_.reduced.size() == 0 || !two_.reduced.stands()) {
        return Work::kGoOn;
    }
    LayerSolver solver(layer_, point(), superbasic_limit());
    bool cancelled = false;
    const DirectionReason why =
        direction_past_side({columns(), hessian_, two_.reduced, solver, &two_.direction_work},
                            two_.carried, l, row, two_.direction, &cancelled);
    const Work work = settle(solver);
    if (work == Work::kEnd || work == Work::kDone) {
        return work;
    }
    stays = why == DirectionReason::kNone;
    out_.reduced.directions_cancelled += stays && cancelled ? 1 : 0;
    return Work::kGoOn; // fresh factors of the same basis change nothing here
}

bool Solve::hold_carried() {
    const Index q = two_.let_go();
    two_.released = -1;
    ++out_.reduced.carried_to_temporary;
    return relabel(q, LabelState::kTemporary);
}

void Solve::report_reduced() {
    for (Index l = 0; two_.on && l < total(); ++l) {
        out_.reduced.limit_held += state(l) == LabelState::kTemporary &&
                                           (two_.no_room[at(l)] & (kPassedOver | kRefusedOnce)) != 0
                                       ? 1
                                       : 0;
    }
}

} // namespace hven::detail::kernel
