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
    two_.no_bound_at.reset();
    std::fill(two_.refused.begin(), two_.refused.end(), Refusal{});
    reduced_has_changed();
}

void Solve::reduced_has_changed() {
    two_.newton_steps = 0;
    two_.stationary = false;
    two_.aside = false;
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
#ifdef HVEN_TESTING
        if (testing::OptimalityPhaseSeam::holds_back) {
            std::erase_if(offered, testing::OptimalityPhaseSeam::holds_back);
        }
#endif
        if (offered.empty()) {
            break;
        }
        LayerSolver solver(layer_, point(), superbasic_limit());
        const ReducedStart start = start_reduced_factor(columns(), p_.hessian(), offered, solver,
                                                        two_.reduced, &two_.reuse);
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
        c.columns_formed += start.formed;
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

namespace {

// Takes over what a run has found for the labels of `factor`, in their order. The matrix belongs to
// the labels and not to the factors of the basis, so it is of use also if a solve has made these
// anew; a factor that stands stays, unless it was updated. Without a bound an older one stays: it
// speaks of the same matrix. Returns whether the run has brought one.
bool install(ReducedInUnits &&found, cert::ReducedFactor &factor, cert::KeptBound &kept) {
    if (!found.matrix.empty() && (!factor.stands() || factor.updated())) {
        factor.make(stored_matrix(found));
    }
    if (!found.lambda.defined) {
        return false;
    }
    kept = {found.lambda, std::move(found.unit)};
    return true;
}

} // namespace

void Solve::count_columns(const ReducedRun &run) {
    ReducedCounters &c = out_.reduced;
    c.columns_formed += run.formed;
    c.columns_kept += run.kept;
    c.unit_columns += run.units.columns;
    c.unit_slacks += run.units.slacks;
    c.unit_refused += run.units.refused;
    c.unit_exponent_max = std::max(c.unit_exponent_max, run.units.exponent_max);
}

bool Solve::renew_reduced() {
    if (!two_.reduced.updated()) {
        return false;
    }
    two_.reduced.lose();
    reduced_has_changed();
    return true;
}

Solve::Work Solve::form_reduced(bool bound) {
    if (two_.reduced.size() == 0 ||
        (two_.reduced.stands() &&
         (two_.curvature.lambda.defined || !bound || two_.no_bound_at == join_place()))) {
        return Work::kGoOn;
    }
    const std::vector<Index> labels(two_.reduced.labels().begin(), two_.reduced.labels().end());
    LayerSolver solver(layer_, point(), superbasic_limit());
    ReducedRun run = run_reduced_hessian(columns(), p_.hessian(), labels, solver, &two_.reuse);
    const bool was_updated = two_.reduced.updated();
#ifdef HVEN_TESTING
    if (testing::OptimalityPhaseSeam::without_matrix &&
        testing::OptimalityPhaseSeam::without_matrix()) {
        run.in_units = {};
    }
    if (testing::OptimalityPhaseSeam::without_bound &&
        testing::OptimalityPhaseSeam::without_bound()) {
        run.in_units.lambda = {};
    }
#endif
    ReducedCounters &c = out_.reduced;
    c.runs += run.runs;
    c.run_columns += run.columns;
    count_columns(run);
    c.runs_for_factor += two_.curvature.lambda.defined ? run.runs : 0;
    const Work work = settle(solver);
    if (work == Work::kEnd || work == Work::kDone) {
        return work;
    }
    if (install(std::move(run.in_units), two_.reduced, two_.curvature)) {
        two_.joined = Joined::kNone;
    } else if (!two_.curvature.lambda.defined && work == Work::kGoOn) {
        two_.no_bound_at = join_place(); // the whole run was made with the present factors
    }
    if (was_updated && !two_.reduced.updated()) {
        reduced_has_changed(); // what the steps with the updated factor have shown is asked anew
    }
    return work;
}

Solve::Work Solve::run_trial(Index l, JoinTrial &found) {
    found = {};
#ifdef HVEN_TESTING
    check_gradient();
#endif
    std::vector<Index> labels(two_.reduced.labels().begin(), two_.reduced.labels().end());
    labels.push_back(l);
    LayerSolver solver(layer_, point(), superbasic_limit());
    ReducedRun run = try_last_label(columns(), p_.hessian(), labels, solver, &two_.reuse);
#ifdef HVEN_TESTING
    if (testing::OptimalityPhaseSeam::on_trial) {
        testing::OptimalityPhaseSeam::on_trial(run, l);
    }
#endif
    return finish_trial(std::move(run), labels, solver, found);
}

Solve::Work Solve::finish_trial(ReducedRun &&run, std::span<const Index> labels,
                                LayerSolver &solver, JoinTrial &found) {
    out_.reduced.trials += run.runs;
    out_.reduced.trial_columns += run.columns;
    count_columns(run);
    const LayerOutcome &o = solver.outcome();
    if (o.event == LayerEvent::kStatus && solve_failed(o.reason) && o.repaired.empty() &&
        layer_.factor().usable()) {
        ++out_.reduced.trials_failed;
        found.failed = true;
        return solver.refactorized() ? Work::kAgain : Work::kGoOn;
    }
    const Work work = settle(solver);
    if (work != Work::kGoOn) {
        return work; // nothing is said of the label
    }
    found.factor = cert::ReducedFactor(two_.reduced.capacity());
    for (const Index k : labels) {
        found.factor.join(k);
    }
    found.passed = install(std::move(run.in_units), found.factor, found.kept);
    found.passed = found.passed && found.factor.stands();
    found.cause = run.own_column ? Refusal::Cause::kOwnColumn : Refusal::Cause::kWithTheOthers;
    return work;
}

void Solve::join_with(JoinTrial &&found) {
    two_.reduced = std::move(found.factor);
    two_.curvature = std::move(found.kept);
    two_.joined = Joined::kNone;
    ++two_.labels_joined;
    reduced_has_changed();
}

Solve::Work Solve::try_to_join(Index l) {
    JoinTrial found;
    const Work work = run_trial(l, found);
    if (found.failed) {
        refuse_to_join(l, found.cause);
        return work;
    }
    if (work != Work::kGoOn) {
        return work;
    }
    if (!found.passed) {
        ++out_.reduced.thaw_refused_bound;
        out_.reduced.thaw_refused_own += found.cause == Refusal::Cause::kOwnColumn ? 1 : 0;
        refuse_to_join(l, found.cause);
        return Work::kGoOn;
    }
    if (!relabel(l, LabelState::kSuperbasic)) {
        return Work::kEnd;
    }
    join_with(std::move(found));
    ++out_.reduced.thawed;
    out_.reduced.thaw_last_joined += two_.last_question ? 1 : 0;
    return Work::kDone;
}

Solve::Work Solve::need_bound() {
    const Work work = form_reduced(true);
    if (work != Work::kGoOn || two_.reduced.size() == 0) {
        return work;
    }
    if (!two_.reduced.stands()) {
        return stop_undecided(&ReducedCounters::stops_no_factor);
    }
    return two_.curvature.lambda.defined ? Work::kGoOn
                                         : stop_undecided(&ReducedCounters::stops_no_bound);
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
            out_.reduced.stops_after_together += two_.joined == Joined::kTogether ? 1 : 0;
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
    const Work formed = form_reduced(two_.newton_steps >= kFullNewtonSteps);
    if (formed != Work::kGoOn) {
        return formed;
    }
    const bool many = two_.newton_steps >= kFullNewtonSteps; // with the factor that stands now
    const bool unknown = many && !two_.curvature.lambda.defined;
    if (two_.asked && (!two_.reduced.stands() || unknown)) {
        return Work::kGoOn; // the choice goes on without the step
    }
    if (!two_.reduced.stands()) {
        return stop_undecided(&ReducedCounters::stops_no_factor);
    }
    if (unknown) {
        // The others are not asked first: the release of each needs the same bound.
        return stop_undecided(&ReducedCounters::stops_newton);
    }
    // By column an infinite quotient has no size that could be halved.
    const double size = many ? largest_reduced_multiplier() : 0.0;
    const bool counts = options_.dual_rule == cert::DualRule::kOneScale ||
                        (is_finite(size) && is_finite(two_.newton_size));
    if (many && !(counts && size <= kNewtonGain * two_.newton_size)) {
        if (renew_reduced()) {
            return Work::kAgain;
        }
        ++out_.reduced.newton_not_halved; // the other labels have their turn, then the tests
        return Work::kGoOn;
    }
    LayerSolver solver(layer_, point(), superbasic_limit());
    const DirectionReason why =
        newton_direction({columns(), p_.hessian(), two_.reduced, solver, &two_.direction_work},
                         two_.multiplier, two_.direction);
    const Work work = settle(solver);
    if (work != Work::kGoOn) {
        return work;
    }
    if (why != DirectionReason::kNone) {
        if (renew_reduced()) {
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
        {columns(), p_.hessian(), two_.reduced, solver, &two_.direction_work}, q, two_.direction);
    const Work work = settle(solver);
    if ((work == Work::kGoOn || work == Work::kAgain) && why != DirectionReason::kNone) {
        if (renew_reduced()) {
            two_.renew = two_.carried >= 0;
            return Work::kAgain;
        }
        raise(BasisReason::kNonfiniteSolve); // an overflow: each solve had an answer
        return Work::kEnd;
    }
    return work; // also with kAgain the direction is conjugate now
}

bool Solve::may_ask_to_join(Index l) const {
    return state(l) == LabelState::kTemporary &&
           !beyond_tolerance(l, two_.multiplier[at(l)], Reach::kKept);
}

JoinPlace Solve::join_place() const {
    return {layer_.factor().counters().working_factorizations, two_.exchanges, two_.labels_left,
            two_.labels_joined};
}

void Solve::refuse_to_join(Index l, Refusal::Cause cause) {
    const JoinPlace here = join_place();
    two_.refused[at(l)] = {cause, here, here};
}

bool Solve::refusal_stands(Index l) const {
    const Refusal &r = two_.refused[at(l)];
    const JoinPlace here = join_place();
    if (r.cause == Refusal::Cause::kNone || r.at.factorization != here.factorization) {
        return false; // on other factors the errors are others
    }
    const bool own = r.cause == Refusal::Cause::kOwnColumn;
#ifdef HVEN_TESTING
    if (testing::OptimalityPhaseSeam::own_column_ends_with_the_basis &&
        r.at.exchanges != here.exchanges) {
        return false;
    }
#endif
    // In another basis the matrix is another one, and so is the column of the label. That its own
    // error is still too large there is an expectation and no proof. The exchange has updated the
    // factors: they are made anew before the end, which ends the refusal. With
    // KernelOptions::refactor_before_end off the question before the end does.
    return own || (r.at.exchanges == here.exchanges && r.at.left == here.left);
}

bool Solve::ask_a_last_time() {
    if (two_.last_question) {
        return false;
    }
    two_.last_question = true;
    const JoinPlace here = join_place();
    Index asked = 0;
    for (Index l = 0; l < total(); ++l) {
        if (may_ask_to_join(l) && refusal_stands(l) && two_.refused[at(l)].at != here) {
            two_.refused[at(l)] = {};
            ++asked;
        }
    }
    out_.reduced.thaw_last_asked += asked;
    return asked > 0;
}

Solve::Work Solve::thaw() {
    if (two_.largest_entry == 0.0) {
        return Work::kGoOn;
    }
    const std::size_t n = at(n_);
    DirectionLine line;
    bool asked = false; // for the bound: within one call the matrix is the same
    for (Index l = 0; l < total(); ++l) {
        if (!may_ask_to_join(l)) {
            continue;
        }
        if (refusal_stands(l)) {
            Refusal &old = two_.refused[at(l)];
            if (const JoinPlace here = join_place(); old.counted != here) {
                ++out_.reduced.thaw_from_memory;
                old.counted = here;
            }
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
        if (two_.reduced.size() > 0 && !(two_.reduced.stands() && two_.curvature.lambda.defined)) {
            // None can join. Whether that ends the phase is asked where a label is to be released.
            ++out_.reduced.thaw_without_bound;
            return Work::kGoOn;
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
        const bool curved = valid && line.model.kappa_lo > 0.0;
        const bool accepted =
            curved && two_.reduced.accepts(line.model.kappa_lo, two_.curvature, diagonal);
        if (!accepted && renew_reduced()) {
            return Work::kAgain; // a refusal rests on a factor that was formed for its basis
        }
        if (!curved) {
            refuse_to_join(l,
                           valid ? Refusal::Cause::kNoCurvature : Refusal::Cause::kWithTheOthers);
            continue;
        }
        if (!accepted) {
            ++out_.reduced.thaw_refused_pivot;
            refuse_to_join(l, Refusal::Cause::kWithTheOthers);
            continue;
        }
        work = try_to_join(l);
        if (work != Work::kGoOn) {
            return work;
        }
    }
    return Work::kGoOn;
}

void Solve::pass_over(Index l) {
    out_.reduced.limit_passed += (two_.no_room[at(l)] & kPassedOver) == 0 ? 1 : 0;
    two_.no_room[at(l)] |= kPassedOver;
}

Solve::Work Solve::join_carried() {
    // Where no bound would follow, room is not what is missing: the label is held, also if there is
    // none.
    if (!two_.reduced.full() || may_not_join(two_.carried)) {
        return try_carried();
    }
    const bool back = goes_back_to_held();
    const Index q = two_.let_go();
    two_.released = -1; // it stays where it is, also if it has not moved
    if ((two_.no_room[at(q)] & kRefusedOnce) != 0) {
        // The minimizer over both needs both columns. Alternating steps only come nearer.
        end(KernelStatus::kSizeLimit, KernelReason::kSuperbasicLimit);
        return Work::kEnd;
    }
    pass_over(q);
    two_.no_room[at(q)] |= kRefusedOnce;
    if (back) {
        set_aside(q); // released here again it would end the solve before the others had their turn
    }
    return relabel(q, LabelState::kTemporary) ? Work::kDone : Work::kEnd;
}

bool Solve::may_not_join(Index l) const {
    return refusal_stands(l) && two_.refused[at(l)].cause != Refusal::Cause::kNoCurvature;
}

Solve::Work Solve::join_together(Index l) {
    std::vector<Index> labels(two_.reduced.labels().begin(), two_.reduced.labels().end());
    const std::size_t others = labels.size();
    const std::size_t room = at(two_.reduced.capacity());
    if (others >= room) {
        return Work::kGoOn;
    }
    labels.push_back(l);
    for (Index k = 0; k < total() && labels.size() < room; ++k) {
        if (k != l && state(k) == LabelState::kTemporary && two_.had_its_turn[at(k)] == two_.turn) {
            labels.push_back(k);
        }
    }
#ifdef HVEN_TESTING
    check_gradient();
#endif
    // The whole run: the trial of a last label ends early where that label alone forbids a bound.
    LayerSolver solver(layer_, point(), superbasic_limit());
    ReducedRun run = run_reduced_hessian(columns(), p_.hessian(), labels, solver, &two_.reuse);
#ifdef HVEN_TESTING
    if (testing::OptimalityPhaseSeam::on_trial) {
        testing::OptimalityPhaseSeam::on_trial(run, l);
    }
#endif
    JoinTrial found;
    const Work work = finish_trial(std::move(run), labels, solver, found);
    // A trial that was not finished has an empty factor, and that one stands. With factors made
    // anew the choice begins again, as after its other solves: no refusal is left on them.
    if (work != Work::kGoOn || found.failed || !found.factor.stands()) {
        return work;
    }
    const bool bound = found.passed;
    for (std::size_t k = others; k < labels.size(); ++k) {
        if (!relabel(labels[k], LabelState::kSuperbasic)) {
            return Work::kEnd;
        }
        ++out_.reduced.joined_together;
    }
    join_with(std::move(found));
    if (!bound) {
        two_.joined = Joined::kTogether;
        two_.no_bound_at = join_place(); // the same run would be made again
    }
    return Work::kDone;
}

Solve::Work Solve::try_carried() {
    const Index q = two_.carried;
#ifdef HVEN_TESTING
    check_bound();
#endif
    // x has moved, and factors that are made anew in the trial read the gradient.
    if (!read_gradient()) {
        return Work::kEnd;
    }
    // A refusal by the pivot or by a trial that still stands has the answer. Without curvature
    // there was no trial, and here the exact line has one.
    if (!may_not_join(q)) {
        JoinTrial found;
        Work work = run_trial(q, found);
        if (work == Work::kAgain && !found.failed) {
            work = run_trial(q, found);
        }
        if (work == Work::kEnd || work == Work::kDone) {
            return work;
        }
        if (work == Work::kGoOn && found.passed) {
            (void)two_.let_go();
            two_.released = -1; // it stays where it is, also if it has not moved
            ++out_.reduced.joined;
            join_with(std::move(found));
            return Work::kDone;
        }
        refuse_to_join(q, found.cause);
    }
    if (options_.dual_rule != cert::DualRule::kOneScale && two_.released == q && !two_.moved) {
        return drop_step(); // within its limit, and nothing is gained by it: back to where it was
    }
    two_.no_room[at(q)] |= kHeld;
    ++out_.reduced.joins_held;
    if (goes_back_to_held()) {
        set_aside(q);
    }
    return hold_carried() ? Work::kDone : Work::kEnd;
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
        direction_past_side({columns(), p_.hessian(), two_.reduced, solver, &two_.direction_work},
                            two_.carried, l, row, two_.direction, &cancelled);
    const Work work = settle(solver);
    if (work == Work::kEnd || work == Work::kDone) {
        return work;
    }
    stays = why == DirectionReason::kNone;
    out_.reduced.directions_cancelled += stays && cancelled ? 1 : 0;
    two_.undecided_steps = 0;
    return Work::kGoOn; // fresh factors of the same basis change nothing here
}

bool Solve::goes_back_to_held() const {
    return two_.carried >= 0 && two_.released == two_.carried && !two_.moved &&
           two_.released_from == LabelState::kTemporary;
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
