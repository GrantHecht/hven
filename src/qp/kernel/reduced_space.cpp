// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// reduced_space.cpp -- the part of the optimality phase that moves more than one superbasic label
// (detail/qp/kernel/optimality_phase.h; the state is in optimality_state.h): which labels the
// factor of the reduced Hessian holds, when the matrix is formed, and the directions made with it.
// Compiled under the target's ordinary flags: nothing here is a proof that a result rests on.

#include <algorithm>
#include <cstddef>
#include <span>
#include <utility>
#include <vector>

#include <hven/detail/qp/kernel/optimality_phase_seam.h> // nothing without HVEN_TESTING
#include <hven/detail/qp/kernel/reduced_hessian_run.h>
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
    two_.curvature = {};
    two_.joined = Joined::kNone;
    two_.newton = false;
    reduced_has_changed();
}

void Solve::reduced_has_changed() {
    std::fill(two_.refused.begin(), two_.refused.end(), std::uint8_t{0});
    two_.newton_steps = 0;
    two_.stationary = false;
    two_.aside = false;
}

void Solve::join(Index l, Joined how) {
    two_.reduced.join(l);
    two_.curvature = {};
    two_.joined = how;
    reduced_has_changed();
}

bool Solve::hold_superbasics() {
    // At the start of the phase and after a repair the first factor is chosen, by the size of the
    // pivots. Without curvature there is nothing to choose.
    while (two_.start_reduced) {
        count_round();
        two_.start_reduced = false;
        clear_reduced();
        std::vector<Index> offered;
        for (Index l = 0; l < total() && two_.largest_entry > 0.0; ++l) {
            if (state(l) == LabelState::kSuperbasic) {
                offered.push_back(l);
            }
        }
        if (offered.empty()) {
            break;
        }
        LayerSolver solver(layer_, point(), superbasic_limit());
        const ReducedStart start =
            start_reduced_factor(columns(), p_.hessian(), offered, solver, two_.reduced);
        const Work work = settle(solver);
        if (work == Work::kEnd) {
            return false;
        }
        if (work == Work::kDone) {
            continue;
        }
        ReducedCounters &c = out_.reduced;
        ++c.starts;
        c.start_columns += start.columns;
        c.start_taken += two_.reduced.size();
        two_.joined = two_.reduced.size() > 0 ? Joined::kTested : Joined::kNone;
        if (start.stop == cert::PartialCholesky::Stop::kLimit) {
            for (const Index l : offered) {
                if (two_.reduced.position(l) < 0) {
                    ++c.start_no_room;
                    two_.no_room[at(l)] |= kPassedOver;
                }
            }
        }
    }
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

// ---- the matrix ------------------------------------------------------------------------------

Solve::Work Solve::form_reduced(bool bound) {
    if (two_.reduced.size() == 0 || (two_.reduced.stands() && (two_.curvature.defined || !bound))) {
        return Work::kGoOn;
    }
    const std::vector<Index> labels(two_.reduced.labels().begin(), two_.reduced.labels().end());
    LayerSolver solver(layer_, point(), superbasic_limit());
    ReducedRun run = run_reduced_hessian(columns(), p_.hessian(), labels, solver);
#ifdef HVEN_TESTING
    if (testing::OptimalityPhaseSeam::without_matrix &&
        testing::OptimalityPhaseSeam::without_matrix()) {
        run.matrix = {};
        run.lambda = {};
    }
#endif
    ReducedCounters &c = out_.reduced;
    c.runs += run.runs;
    c.run_columns += run.columns;
    c.runs_for_factor += two_.curvature.defined ? run.runs : 0;
    const Work work = settle(solver);
    if (work == Work::kEnd || work == Work::kDone) {
        return work;
    }
    // The matrix belongs to the labels and not to the factors of the basis, so it stands also if a
    // solve has made these anew.
    if (!run.matrix.empty() && !two_.reduced.stands()) {
        two_.reduced.make(run.matrix);
    }
    if (run.lambda.defined) { // otherwise an older bound stays: it speaks of the same matrix
        two_.curvature = run.lambda;
        two_.joined = Joined::kNone;
    }
    return work;
}

Solve::Work Solve::need_bound() {
    const Work work = form_reduced(true);
    if (work != Work::kGoOn || two_.reduced.size() == 0) {
        return work;
    }
    if (!two_.reduced.stands()) {
        return stop_undecided(&ReducedCounters::stops_no_factor);
    }
    return two_.curvature.defined ? Work::kGoOn : stop_undecided(&ReducedCounters::stops_no_bound);
}

Solve::Work Solve::stop_undecided(Index ReducedCounters::*cause, EndOf what) {
    // On fresh factors only: with others the choice is made again, and the matrix with it.
    const Work ask = before_end(KernelReason::kSecondOrderUnverified, what);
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
        if (cause == &ReducedCounters::stops_no_bound ||
            cause == &ReducedCounters::stops_no_factor || cause == &ReducedCounters::stops_newton) {
            out_.reduced.stops_after_test += two_.joined == Joined::kTested ? 1 : 0;
            out_.reduced.stops_after_minimizer += two_.joined == Joined::kMinimizer ? 1 : 0;
        }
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
        if (options_.dual_rule == cert::DualRule::kOneScale) {
            largest = std::max(largest, size_in_callers_units(l, d));
        } else {
            const double limit = limit_of(l, Reach::kNewton, Share::kWhole);
            largest = std::max(largest, limit > 0.0 ? std::abs(d) / limit : kInf);
        }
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
        two_.curvature = {};
    }
    if (testing::OptimalityPhaseSeam::is_late && testing::OptimalityPhaseSeam::is_late()) {
        two_.newton_steps = kFullNewtonSteps;
        two_.newton_size = testing::OptimalityPhaseSeam::late_size;
        two_.curvature = {};
    }
#endif
    const bool many = two_.newton_steps >= kFullNewtonSteps;
    const Work formed = form_reduced(many);
    if (formed != Work::kGoOn) {
        return formed;
    }
    const bool unknown = many && !two_.curvature.defined;
    if (two_.asked && (!two_.reduced.stands() || unknown)) {
        return Work::kGoOn; // the choice goes on without the step
    }
    if (!two_.reduced.stands()) {
        return stop_undecided(&ReducedCounters::stops_no_factor);
    }
    if (unknown) {
        return stop_undecided(&ReducedCounters::stops_newton);
    }
    // Under the rules by column an infinite quotient has no size that could be halved.
    const double size = many ? largest_reduced_multiplier() : 0.0;
    const bool counts = options_.dual_rule == cert::DualRule::kOneScale ||
                        (is_finite(size) && is_finite(two_.newton_size));
    if (many && !(counts && size <= kNewtonGain * two_.newton_size)) {
        ++out_.reduced.newton_not_halved; // the other labels have their turn, then the tests
        return Work::kGoOn;
    }
    LayerSolver solver(layer_, point(), superbasic_limit());
    const DirectionReason why = newton_direction({columns(), p_.hessian(), two_.reduced, solver},
                                                 two_.multiplier, two_.direction);
    const Work work = settle(solver);
    if (work != Work::kGoOn) {
        return work;
    }
    if (why != DirectionReason::kNone) {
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
    const DirectionReason why =
        make_conjugate({columns(), p_.hessian(), two_.reduced, solver}, q, two_.direction);
    const Work work = settle(solver);
    if ((work == Work::kGoOn || work == Work::kAgain) && why != DirectionReason::kNone) {
        raise(BasisReason::kNonfiniteSolve); // an overflow: each solve had an answer
        return Work::kEnd;
    }
    return work; // also with kAgain the direction is conjugate now
}

Solve::Work Solve::thaw() {
    if (two_.largest_entry == 0.0) {
        return Work::kGoOn;
    }
    const std::size_t n = at(n_);
    DirectionLine line;
    bool asked = false; // for the bound: within one call the matrix is the same
    for (Index l = 0; l < total(); ++l) {
        if (state(l) != LabelState::kTemporary ||
            beyond_tolerance(l, two_.multiplier[at(l)], Reach::kKept) || two_.refused[at(l)] != 0) {
            continue;
        }
        if (two_.reduced.full()) {
            pass_over(l);
            continue;
        }
        Work work = form_reduced(!asked);
        asked = true;
        if (work != Work::kGoOn) {
            return work;
        }
        if (!two_.reduced.stands()) {
            return stop_undecided(&ReducedCounters::stops_no_factor);
        }
        work = read_direction(l, 1.0);
        if (work != Work::kGoOn) {
            return work;
        }
        const auto read = [&] {
            read_line(p_.hessian(), std::span<const double>(cost_).first(n),
                      std::span<const double>(two_.gradient_error).first(n), two_.direction, line);
            return line.model.valid;
        };
        bool valid = read();
        const double diagonal = line.model.kappa_hat;
        if (valid && two_.reduced.size() > 0) {
            work = conjugate(l);
            if (work != Work::kGoOn) {
                return work;
            }
            valid = read();
        }
        if (!valid || !(line.model.kappa_lo > 0.0)) {
            two_.refused[at(l)] = 1;
            continue;
        }
        if (two_.reduced.size() > 0 && !two_.curvature.defined) {
            return stop_undecided(&ReducedCounters::stops_no_bound);
        }
        if (!two_.reduced.accepts(line.model.kappa_lo, two_.curvature.value, diagonal)) {
            ++out_.reduced.thaw_refused_pivot;
            two_.refused[at(l)] = 1;
            continue;
        }
        if (!relabel(l, LabelState::kSuperbasic)) {
            return Work::kEnd;
        }
        join(l, Joined::kTested);
        ++out_.reduced.thawed;
        return Work::kDone;
    }
    return Work::kGoOn;
}

void Solve::pass_over(Index l) {
    out_.reduced.limit_passed += (two_.no_room[at(l)] & kPassedOver) == 0 ? 1 : 0;
    two_.no_room[at(l)] |= kPassedOver;
}

Solve::Work Solve::join_carried() {
    const Index q = two_.let_go();
    two_.released = -1; // it stays where it is, also if it has not moved
    if (!two_.reduced.full()) {
        join(q, Joined::kMinimizer);
        ++out_.reduced.joined;
        return Work::kDone;
    }
    if ((two_.no_room[at(q)] & kRefusedOnce) != 0) {
        // The minimizer over both needs both columns. Alternating steps only come nearer.
        end(KernelStatus::kSizeLimit, KernelReason::kSuperbasicLimit);
        return Work::kEnd;
    }
    pass_over(q);
    two_.no_room[at(q)] |= kRefusedOnce;
    return relabel(q, LabelState::kTemporary) ? Work::kDone : Work::kEnd;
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
        direction_past_side({columns(), p_.hessian(), two_.reduced, solver}, two_.carried, l, row,
                            two_.direction, &cancelled);
    const Work work = settle(solver);
    if (work == Work::kEnd || work == Work::kDone) {
        return work;
    }
    stays = why == DirectionReason::kNone;
    out_.reduced.directions_cancelled += stays && cancelled ? 1 : 0;
    two_.undecided_steps = 0;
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
        out_.reduced.limit_held +=
            state(l) == LabelState::kTemporary && two_.no_room[at(l)] != 0 ? 1 : 0;
    }
}

} // namespace hven::detail::kernel
