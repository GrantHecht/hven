// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// optimality_phase.cpp -- the optimality phase of the QP kernel
// (detail/qp/kernel/optimality_phase.h; the state is in solve.h). Compiled under the target's
// ordinary flags: it chooses labels and directions. That the objective falls, that a point is
// feasible and how large the error of a multiplier can be are decided in strict-FP units.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

#include <hven/detail/core/finite_screen.h>
#include <hven/detail/qp/kernel/basis_certificate.h>
#include <hven/detail/qp/kernel/descent_certificate.h>
#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/kernel/kernel_arithmetic.h>
#include <hven/detail/qp/kernel/multiplier_bound.h>
#include <hven/detail/qp/kernel/optimality_phase.h>
#include <hven/detail/qp/kernel/optimality_phase_seam.h> // nothing without HVEN_TESTING
#include <hven/detail/qp/kernel/optimality_ratio.h>
#include <hven/detail/qp/kernel/price_order.h>
#include <hven/detail/qp/kernel/price_rule.h>
#include <hven/detail/qp/kernel/ray_certificate.h>
#include <hven/detail/qp/kernel/search_direction.h>

#include "build_mode.h"
#include "solve.h"

namespace hven::detail::kernel {

namespace {

// Steps in a row along one direction whose curvature has no certified sign.
constexpr int kUndecidedSteps = 3;

} // namespace

bool solve_failed(basis::BasisReason reason) {
    switch (reason) {
    case basis::BasisReason::kLuLadderExhausted:
    case basis::BasisReason::kLuNonfiniteFactors:
    case basis::BasisReason::kNonfiniteSolve:
    case basis::BasisReason::kLuNonfiniteSpike:
    case basis::BasisReason::kSolveResidual:
        return true;
    default:
        return false;
    }
}

// ---- readings --------------------------------------------------------------------------------

cert::EndPoint Solve::end_point_of_step(std::span<const double> x) const {
    cert::EndPoint e = end_point_at(x);
#ifdef HVEN_TESTING
    using Seam = testing::OptimalityPhaseSeam;
    e.passed = e.passed && !(Seam::refuses_end_point && Seam::refuses_end_point());
#endif
    return e;
}

// A row's multiplier belongs to the scaled row. Infinite if it leaves the range.
double Solve::size_in_callers_units(Index l, double multiplier) const {
    const double size = std::abs(multiplier);
    return is_slack(l) ? std::ldexp(size, p_.exponent[at(l - n_)]) : size;
}

double Solve::limit_of_column(Index j, Reach reach) const {
    const cert::ColumnLimit &c = two_.limit[at(j)];
    switch (reach) {
    case Reach::kWork:
        return cert::work_limit(c);
    case Reach::kNewton:
        return cert::newton_limit(c);
    case Reach::kPassing:
        return cert::passing_limit(c);
    case Reach::kKept:
        break;
    }
    return cert::kept_limit(c);
}

// The entries and the multiplier are those of the scaled row: the power of two cancels.
double Solve::limit_of(Index l, Reach reach, Share share) const {
    if (!is_slack(l)) {
        return limit_of_column(l, reach);
    }
    double least = kInf;
    for (Index t = p_.row_start[at(l - n_)]; t < p_.row_start[at(l - n_) + 1]; ++t) {
        const Index j = p_.col_index[at(t)];
        const double entry = std::abs(p_.row_values[at(t)]);
        if (entry != 0.0 && !p_.fixed(j)) {
            const Index rows =
                share == Share::kWhole ? 1 : std::max<Index>(1, two_.dropped_count[at(j)]);
            least =
                std::min(least, limit_of_column(j, reach) / (static_cast<double>(rows) * entry));
        }
    }
    return least;
}

bool Solve::beyond_tolerance(Index l, double multiplier, Reach reach) const {
    if (options_.dual_rule == cert::DualRule::kOneScale) {
        const double size = size_in_callers_units(l, multiplier);
        return !is_finite(size) || size > two_.tolerance;
    }
    // A column without its numbers has a limit below 0 and is beyond it.
    const double size = std::abs(multiplier);
    if (!is_slack(l)) {
        return !(size <= limit_of(l, reach, Share::kWhole));
    }
    for (Index t = p_.row_start[at(l - n_)]; t < p_.row_start[at(l - n_) + 1]; ++t) {
        const Index j = p_.col_index[at(t)];
        const double entry = std::abs(p_.row_values[at(t)]);
        if (entry == 0.0 || p_.fixed(j)) {
            continue;
        }
        const double limit = limit_of_column(j, reach);
        const double rows = static_cast<double>(std::max<Index>(1, two_.dropped_count[at(j)]));
        if (!(two_.dropped_sum[at(j)] <= limit) && !(entry * size <= limit / rows)) {
            return true;
        }
    }
    return false;
}

bool Solve::counts_against_the_end(Index l, double multiplier, Reach reach) const {
    if (options_.dual_rule == cert::DualRule::kOneScale) {
        return beyond_tolerance(l, multiplier, reach);
    }
    const auto beyond = [this, reach](Index j) {
        return !(two_.left_over[at(j)] <= limit_of_column(j, reach));
    };
    if (!is_slack(l)) {
        return beyond(l);
    }
    for (Index t = p_.row_start[at(l - n_)]; t < p_.row_start[at(l - n_) + 1]; ++t) {
        const Index j = p_.col_index[at(t)];
        const double entry = std::abs(p_.row_values[at(t)]);
        if (entry == 0.0 || p_.fixed(j)) {
            continue;
        }
        const double rows = static_cast<double>(std::max<Index>(1, two_.dropped_count[at(j)]));
        if (beyond(j) &&
            !(entry * std::abs(multiplier) <= limit_of_column(j, Reach::kWork) / rows)) {
            return true;
        }
    }
    return false;
}

Solve::Turn Solve::turn_of(Index l, double multiplier) const {
    if (state(l) != LabelState::kTemporary || !may_not_join(l)) {
        return Turn::kNow;
    }
    // With one scale there is one limit, and a label that asks here is beyond it.
    if (!counts_against_the_end(l, multiplier, Reach::kPassing)) {
        return Turn::kNever;
    }
    if ((two_.no_room[at(l)] & kHeld) != 0) {
        return Turn::kLastHeld;
    }
    return counts_against_the_end(l, multiplier) ? Turn::kNow : Turn::kLast;
}

void Solve::renew_limits(Index l) {
    const auto renew = [this](Index j) {
        two_.limit[at(j)] = cert::column_limit(
            columns(), j, cost_[at(j)], two_.gradient_error[at(j)], pi_, p_.optimality_tolerance);
    };
    if (!is_slack(l)) {
        renew(l);
        return;
    }
    for (Index t = p_.row_start[at(l - n_)]; t < p_.row_start[at(l - n_) + 1]; ++t) {
        renew(p_.col_index[at(t)]);
    }
}

void Solve::read_limits() {
    two_.limit.resize(at(n_));
    for (Index j = 0; j < n_; ++j) {
        renew_limits(j);
    }
    two_.dropped_sum.assign(at(n_), 0.0);
    two_.dropped_count.assign(at(n_), 0);
    for (Index i = 0; i < m_; ++i) {
        const Index l = n_ + i;
        const LabelState s = state(l);
        const double y = pi_[at(i)];
        if (s == LabelState::kBasic || y == 0.0) {
            continue;
        }
        const bool wrong =
            !p_.fixed(l) && (s != LabelState::kNonbasic ||
                             (side_[at(l)] == NonbasicSide::kLower ? y < 0.0 : y > 0.0));
        // In double, and from the side the solve has, which can have been moved. The test of the
        // end reads the distance exactly, from the caller's side. A row between the two is taken
        // for dropped by one of them alone: that can cost a release or an answer, no more.
        const bool off =
            s == LabelState::kNonbasic &&
            !(std::abs(std::ldexp(shift_[at(i)], -p_.exponent[at(i)])) <= p_.feasibility_tolerance);
        if (!wrong && !off) {
            continue;
        }
        for (Index t = p_.row_start[at(i)]; t < p_.row_start[at(i) + 1]; ++t) {
            const std::size_t j = at(p_.col_index[at(t)]);
            if (p_.row_values[at(t)] != 0.0) {
                two_.dropped_sum[j] += std::abs(p_.row_values[at(t)] * y);
                ++two_.dropped_count[j];
            }
        }
    }
    // Of a basic, superbasic or temporary column the end reads the whole residual.
    two_.left_over = two_.dropped_sum;
    for (Index j = 0; j < n_; ++j) {
        const double d = two_.multiplier[at(j)];
        const bool right = state(j) == LabelState::kNonbasic &&
                           (side_[at(j)] == NonbasicSide::kLower ? d >= 0.0 : d <= 0.0);
        two_.left_over[at(j)] += right ? 0.0 : std::abs(d);
    }
}

// ---- the loop --------------------------------------------------------------------------------

Solve::Next Solve::optimality(Index cap) {
    if (!start_optimality()) {
        return Next::kEnd;
    }
    for (;;) {
        count_round();
        check_mode();
        if (!read_gradient()) { // the costs that a factorization reads
            return Next::kEnd;
        }
        if (started_) {
            const LayerOutcome o = layer_.maintain(point(), superbasic_limit());
            if (!absorb(o)) {
                return Next::kEnd;
            }
            if (o.event == LayerEvent::kRepaired) {
                continue; // costs no iteration
            }
        }
        if (k_ == length_) {
            const Next next = optimality_reset(ResetKind::kSequenceEnd);
            if (next != Next::kGoOn) {
                return next;
            }
        }
        // After a repair the superbasic labels are others.
        if (!hold_superbasics()) {
            return Next::kEnd;
        }
        if (stopped()) {
            return Next::kEnd;
        }
        if (iterations_ == cap) {
            end(KernelStatus::kIterationLimit, KernelReason::kIterationCap);
            return Next::kEnd;
        }
        ++iterations_;
        ++out_.optimality.iterations;
        ++k_;
        const Next next = optimality_iteration();
        if (next != Next::kNewIteration) {
            return next;
        }
    }
}

bool Solve::start_optimality() {
    two_.on = true;
    (void)two_.let_go();
    two_.released = -1;
    two_.start_reduced = true;
    two_.ask_newton = false;
    two_.ledger.begin_stretch();
    two_.evaluated.clear();
    two_.booked.clear();
    // The phase goes on from the present point. It has passed cert::read_end_point like the saved
    // one, and cert::read_rows too unless the release has been used up.
    saved_.reset();
    if (out_.optimality.starts++ == 0) {
        two_.direction.assign(at(total()), 0.0);
        two_.reduced.restart(std::min(options_.superbasic_limit, total()));
        two_.refused.assign(at(total()), {});
        two_.set_aside.assign(at(total()), 0);
        two_.went_back_at.assign(at(total()), -1);
        two_.no_room.assign(at(total()), 0);
        two_.had_its_turn.assign(at(total()), -1);
        two_.product.assign(at(n_), 0.0);
        two_.product_error.assign(at(n_), 0.0);
        prepare_multipliers();
        two_.weight.assign(at(total()), 1.0);
        two_.role.reserve(at(total()));
        two_.whole_direction.assign(at(total()), 0.0);
        two_.correction.assign(at(total()), 0.0);
        two_.correction_low.assign(at(total()), 0.0);
        two_.next_correction.assign(at(total()), 0.0);
        two_.far.reserve(at(m_));
        out_.optimality.price_weight_reset =
            price_weights(options_.price_rule, two_.column_norm, two_.weight);
        if (!cert::hessian_entry_bound(p_.hessian(), two_.largest_entry)) {
            raise(BasisReason::kLuContractViolation); // read_problem has checked it
            return false;
        }
    }
    const Index before = out_.optimality.held;
    if (!read_gradient() || !hold_superbasics()) { // a factorization reads the costs
        return false;
    }
    trace(TraceKind::kOptimalityPhase, -1, static_cast<double>(out_.optimality.held - before));
    return true;
}

void Solve::prepare_multipliers() {
    two_.gradient_error.assign(at(total()), 0.0);
    two_.multiplier.assign(at(total()), 0.0);
    two_.column_norm.assign(at(n_), 0.0);
    cert::column_norm_bounds(columns(), two_.column_norm);
    for (Index j = 0; j < n_; ++j) {
        two_.longest_column =
            std::max(two_.longest_column, p_.col_start[at(j) + 1] - p_.col_start[at(j)]);
    }
}

bool Solve::read_gradient() {
    std::fill(cost_.begin() + n_, cost_.end(), 0.0);
    const std::size_t n = at(n_);
    if (!cert::gradient_with_bound(p_.hessian(), p_.cost, x_, std::span<double>(cost_).first(n),
                                   std::span<double>(two_.gradient_error).first(n)) ||
        !cert::scaled_tolerance(p_.hessian(), p_.cost, x_, dual_tolerance_, two_.tolerance)) {
        raise(BasisReason::kNonfiniteSolve);
        return false;
    }
    return true;
}

#ifdef HVEN_TESTING
void Solve::check_gradient() const {
    const std::size_t n = at(n_);
    std::vector<double> now(n);
    std::vector<double> error(n);
    if (!cert::gradient_with_bound(p_.hessian(), p_.cost, x_, now, error) ||
        !std::equal(now.begin(), now.end(), cost_.begin())) {
        throw std::logic_error("QP kernel: the gradient is not that of the present point");
    }
}

void Solve::check_bound() const {
    if (testing::OptimalityPhaseSeam::carries) { // it carries a label that was not released
        return;
    }
    if (two_.reduced.size() > 0 && !two_.curvature.lambda.defined) {
        throw std::logic_error("QP kernel: a label is carried beside a factor without a bound");
    }
}
#endif

bool Solve::relabel(Index l, LabelState to) {
    bool done = true;
    if (!started_) {
        out_.labels.state[at(l)] = to;
    } else if (to == LabelState::kSuperbasic) {
        done = layer_.to_superbasic(l);
    } else if (to == LabelState::kTemporary) {
        done = layer_.to_temporary(l);
    } else {
        done = to == LabelState::kNonbasic && layer_.to_nonbasic(l);
    }
    two_.stationary = false;
    if (!done) {
        raise(BasisReason::kLuContractViolation);
        return false;
    }
    trace(TraceKind::kRelabel, l, static_cast<double>(to));
    return true;
}

namespace {

// The most rounds that one iteration of the phase can take, L the entries of the ladder and R the
// resets at an optimum. The iteration limit does not end a circle in here, so beyond this number
// the solve ends. It does not depend on the size of the problem, because an exchange and a repair
// end the iteration: in between the labels of the basis stay the same.
//   S          times the choice is made again with an empty ledger: the second chance, one in a
//              solve.
//   Q          times it is made again without the older refusals to let a label join: once.
//   F <= L     times the factors are made anew: updated ones once, at the first entry, and fresh
//              ones only at a later entry than theirs.
//   F + 1      times an end with fresh factors asks for a direction that was read on others: that
//              which the iteration began with, and one for each time of F. Read anew it is not old.
//   R          resets.
//   U          times an updated factor of the reduced Hessian is formed anew: once, because only an
//              exchange updates it.
// Each of these C = 2 L + 1 + R + S + Q + U makes a round, and at most one more follows for the
// choice of a direction, as at the start: 2 (C + 1) rounds and C + 1 directions. On each of these
// the answer "unbounded" is refuted by a real side at most once, because the ratio test has that
// side from then on: C + 1 more.
constexpr int rounds_of_an_iteration() {
    constexpr int kSecondChances = 1;
    constexpr int kLastQuestions = 1;
    constexpr int kRenewals = 1;
    constexpr int kRepeats = 2 * basis::kLadderEntries + 1 + static_cast<int>(kResetsAtOptimum) +
                             kSecondChances + kLastQuestions + kRenewals;
    return 3 * (kRepeats + 1);
}

} // namespace

Solve::Next Solve::optimality_iteration() {
    trace(TraceKind::kIteration, -1, 0.0);
    two_.released = -1; // a direction that is still carried has moved x
    two_.newton = false;
    two_.asked = std::exchange(two_.ask_newton, false);
    two_.far.clear();
    two_.last_question = false;
    two_.last_of_iteration = -1;
    bool asked_again = false;
    for (int round = 1;; ++round) {
        count_round();
#ifdef HVEN_TESTING
        if (two_.curvature.lambda.defined &&
            two_.curvature.unit.size() != at(two_.reduced.size())) {
            throw std::logic_error("QP kernel: the labels of the factor and those of the bound of "
                                   "its curvature are not the same");
        }
        if (testing::OptimalityPhaseSeam::on_bound) {
            testing::OptimalityPhaseSeam::on_bound(two_.reduced, two_.curvature, layer_.labels());
        }
#endif
        if (round > rounds_of_an_iteration()) {
            raise(BasisReason::kLuContractViolation); // a defect: the count above is wrong
            undo_release();
            return Next::kEnd;
        }
        if (round > 1 && stopped()) {
            undo_release();
            return Next::kEnd;
        }
        Work work = Work::kGoOn;
#ifdef HVEN_TESTING
        if (testing::OptimalityPhaseSeam::repeats && testing::OptimalityPhaseSeam::repeats()) {
            continue;
        }
        if (testing::OptimalityPhaseSeam::carries && two_.carried < 0) {
            const Index q = testing::OptimalityPhaseSeam::carries();
            if (q >= 0 && state(q) == LabelState::kTemporary) {
                (void)relabel(q, LabelState::kSuperbasic);
                two_.carried = q;
                two_.moved = true;
            }
        }
        if (testing::OptimalityPhaseSeam::stops &&
            testing::OptimalityPhaseSeam::stops(iterations_, two_.carried)) {
            work = stop_undecided(&ReducedCounters::stops_no_bound);
        } else
#endif
        {
            work = two_.carried >= 0 || two_.newton ? follow_direction() : choose();
        }
        if (asked_again && (work == Work::kGoOn || work == Work::kDone)) {
            ++out_.optimality.exit_refactorized_withdrawn;
            asked_again = false;
        }
        switch (work) {
        case Work::kGoOn: // a direction was chosen; the step along it is of the same iteration
        case Work::kAgain:
            continue;
        case Work::kDone:
            return Next::kNewIteration;
        case Work::kEnd:
            undo_release();
            return Next::kEnd;
        case Work::kTerminal:
        case Work::kAllRefused:
        case Work::kUnbounded:
            break;
        }
        const Index made = out_.optimality.exit_refactorized;
        switch (before_end(work == Work::kUnbounded ? KernelReason::kUnbounded
                                                    : KernelReason::kTerminalUntested,
                           EndOf::kAnswer)) {
        case Work::kAgain:
            asked_again = out_.optimality.exit_refactorized > made;
            continue;
        case Work::kDone:
            ++count_.exit_answer_discarded;
            return Next::kNewIteration;
        case Work::kEnd:
            undo_release();
            return Next::kEnd;
        default:
            asked_again = false; // it stands
            break;
        }
        if (work != Work::kUnbounded && ask_a_last_time()) {
            continue;
        }
        if (work == Work::kAllRefused && take_second_chance(two_.ledger)) {
            continue;
        }
        // The answer is not taken while the working rows are off their sides.
        if (count_.resets_b < kResetsAtOptimum && m_ > 0 && nontrivial_shift()) {
            const Next next = optimality_reset(ResetKind::kOptimum);
            if (next != Next::kGoOn) {
                count_.exit_answer_discarded += next == Next::kNewIteration ? 1 : 0;
                return next;
            }
            ++count_.exit_tests_reevaluated;
            continue;
        }
        if (work == Work::kAllRefused) { // the point is judged, and can still be an answer
            switch (stop_undecided(two_.only_aside ? &ReducedCounters::stops_set_aside
                                                   : &ReducedCounters::stops_passed_over)) {
            case Work::kAgain:
                continue;
            case Work::kDone:
                return Next::kNewIteration;
            default:
                return Next::kEnd;
            }
        }
        if (work == Work::kUnbounded) {
            switch (read_far_sides()) {
            case Work::kAgain:
                continue;
            case Work::kDone:
                ++count_.exit_answer_discarded;
                return Next::kNewIteration;
            case Work::kEnd:
                undo_release();
                return Next::kEnd;
            default:
                break;
            }
            if (!report_unbounded()) {
                if (two_.carried >= 0 && step_may_be_dropped()) {
                    ++count_.exit_answer_discarded;
                    return drop_step() == Work::kDone ? Next::kNewIteration : Next::kEnd;
                }
                out_.reduced.ends_in_newton_step += two_.newton ? 1 : 0;
                end(KernelStatus::kNumericalError, KernelReason::kDescentUncertified);
                undo_release();
                return Next::kEnd;
            }
            end(KernelStatus::kNumericalError, KernelReason::kUnbounded);
        } else {
            const bool missing = newton_step_is_missing();
            const Work judged = judge_finished_point();
            if (judged == Work::kDone || judged == Work::kAgain) {
                ++count_.exit_answer_discarded;
                if (judged == Work::kAgain) {
                    continue;
                }
                return Next::kNewIteration;
            }
            if (missing && out_.status == KernelStatus::kInexact) {
                ++out_.reduced.stops_no_descent;
            }
        }
        return Next::kEnd;
    }
}

// The point after a reset stands, whether or not it passes the test. If it does not, phase 1 goes
// on from it. Without rows the solve ends.
Solve::Next Solve::optimality_reset(ResetKind kind) {
    const Next next = reset(kind);
    if (next != Next::kGoOn) {
        return next;
    }
    if (end_point_of_step(x_).passed) {
        two_.booked.clear();
        two_.stationary = false; // x can have moved, and the multipliers with it
        two_.aside = false;
        two_.newton_steps = 0;
        return read_gradient() ? Next::kGoOn : Next::kEnd;
    }
    if (m_ == 0) { // phase 1 moves x only for the sake of the rows
        end(KernelStatus::kNumericalError, KernelReason::kFeasibilityUncertified);
        return Next::kEnd;
    }
    ++out_.optimality.reentries;
    one_.ledger.note_return(iterations_);
    (void)two_.let_go();
    clear_reduced();
    for (Index l = 0; l < total(); ++l) {
        if (state(l) == LabelState::kTemporary && !relabel(l, LabelState::kSuperbasic)) {
            return Next::kEnd;
        }
    }
    two_.on = false;
    return Next::kReentry;
}

// ---- ends ------------------------------------------------------------------------------------

// Or there are none that can be used.
bool Solve::factors_are_updated() const {
    const basis::BasisFactor &f = layer_.factor();
    return started_ && !(f.usable() && f.updates() == 0);
}

bool Solve::direction_is_old() const {
    const basis::BasisFactor &f = layer_.factor();
    return two_.carried >= 0 && (two_.updates != f.updates() ||
                                 two_.factorization != f.counters().working_factorizations);
}

Solve::Work Solve::before_end(KernelReason reason, EndOf what) {
    if (!started_) {
        return Work::kGoOn;
    }
    // THE REFACTORIZATION ON REQUEST, in this one place: fresh factors are left alone and counted
    // nowhere, updated ones are made anew from the first ladder entry.
    // If `renew` still stands, the old direction was to be read anew and could not be.
    const bool on_request = options_.refactor_before_end;
    const bool fresh = !on_request || !factors_are_updated();
    const bool renewed = renew_reduced(); // the factor of the reduced Hessian likewise
    if (fresh && !renewed && (!on_request || two_.renew || !direction_is_old())) {
        return Work::kGoOn;
    }
    if (what == EndOf::kTrial) {
        undo_release();
    } else if (what == EndOf::kCommittedStep && !read_gradient()) { // the costs at the new point
        return Work::kEnd;
    }
    if (!fresh) {
        ++out_.optimality.exit_refactorized;
        trace(TraceKind::kFreshFactors, -1, static_cast<double>(reason));
        const LayerOutcome o = layer_.refactorize(point(), 1, superbasic_limit());
        if (!absorb(o)) {
            ++out_.optimality.exit_refactorized_status;
            out_.optimality.exit_refactorized_end = reason;
            return Work::kEnd;
        }
        if (o.event == LayerEvent::kRepaired) {
            return Work::kDone;
        }
    }
    two_.renew = two_.carried >= 0;
    two_.newton = false; // it is chosen again
    if (what == EndOf::kCommittedStep) {
        two_.undecided_steps = 0;
        return Work::kDone;
    }
    return Work::kAgain;
}

void Solve::report_multipliers() {
    if (out_.multiplier_state == MultiplierState::kTested) {
        return;
    }
    out_.row_multipliers.assign(at(m_), 0.0);
    out_.bound_multipliers.assign(at(n_), 0.0);
    if (!two_.on || out_.status != KernelStatus::kIterationLimit || two_.evaluated.empty()) {
        return;
    }
    std::copy_n(two_.evaluated.begin(), n_, out_.bound_multipliers.begin());
    for (Index i = 0; i < m_; ++i) {
        out_.row_multipliers[at(i)] = std::ldexp(two_.evaluated[at(n_ + i)], p_.exponent[at(i)]);
    }
    if (!all_finite(out_.row_multipliers) || !all_finite(out_.bound_multipliers)) {
        out_.row_multipliers.assign(at(m_), 0.0); // the limit is still what ended the solve
        out_.bound_multipliers.assign(at(n_), 0.0);
        return;
    }
    out_.multiplier_state = MultiplierState::kUntested;
}

// ---- the choice of a direction ---------------------------------------------------------------

Solve::Work Solve::read_multipliers() {
    if (m_ > 0) {
        const std::span<const Index> labels = layer_.labels();
        for (std::size_t c = 0; c < labels.size(); ++c) {
            by_position_[c] = cost_[at(labels[c])];
        }
        const LayerOutcome o =
            layer_.solve_transpose(point(), by_position_, pi_, superbasic_limit());
        if (!absorb(o)) {
            return Work::kEnd;
        }
        if (o.event == LayerEvent::kRepaired) {
            return Work::kDone;
        }
#ifdef HVEN_TESTING
        if (testing::OptimalityPhaseSeam::on_multipliers) {
            testing::OptimalityPhaseSeam::on_multipliers(pi_, factors_are_updated());
        }
#endif
        if (options_.dual_rule != cert::DualRule::kOneScale) {
            drop_basic_slacks();
        }
    }
    cert::multipliers(columns(), cost_, pi_, two_.multiplier);
    if (!all_finite(two_.multiplier)) {
        raise(BasisReason::kNonfiniteSolve);
        return Work::kEnd;
    }
    if (options_.dual_rule != cert::DualRule::kOneScale) {
        read_limits();
        const Work work = refine_multipliers();
        if (work != Work::kGoOn) {
            return work;
        }
    }
    two_.evaluated = two_.multiplier;
    for (Index l = 0; l < total(); ++l) {
        const LabelState s = state(l);
        if (s != LabelState::kNonbasic && !(is_slack(l) && s == LabelState::kTemporary)) {
            two_.evaluated[at(l)] = 0.0;
        }
    }
    return Work::kGoOn;
}

void Solve::drop_basic_slacks() {
    for (const Index l : layer_.labels()) {
        if (is_slack(l)) {
            pi_[at(l - n_)] = 0.0;
        }
    }
}

double Solve::largest_basic_miss() const {
    // The y of a basic slack is 0. No column with equal sides is basic.
    double largest = 0.0;
    for (const Index l : layer_.labels()) {
        if (!is_slack(l)) {
            const double limit = limit_of_column(l, Reach::kNewton);
            const double miss = std::abs(two_.multiplier[at(l)]);
            largest = std::max(largest, limit > 0.0 ? miss / limit : kInf);
        }
    }
    return largest;
}

Solve::Work Solve::refine_multipliers() {
    if (m_ == 0) {
        return Work::kGoOn;
    }
    const double before = largest_basic_miss();
    if (!(before > 1.0) || !is_finite(before)) {
        return Work::kGoOn;
    }
    ++out_.optimality.multiplier_refinements;
    const std::span<const Index> labels = layer_.labels();
    for (std::size_t c = 0; c < labels.size(); ++c) {
        by_position_[c] = two_.multiplier[at(labels[c])];
    }
    const std::vector<double> first = pi_;
    LayerOutcome o = layer_.solve_transpose(point(), by_position_, rhs_, superbasic_limit());
#ifdef HVEN_TESTING
    if (testing::OptimalityPhaseSeam::on_second_solve) {
        testing::OptimalityPhaseSeam::on_second_solve(o);
    }
#endif
    if (o.event == LayerEvent::kStatus && solve_failed(o.reason) && o.repaired.empty() &&
        layer_.factor().usable()) {
        // An overflow: the other failures leave no usable factors. pi_, its multipliers and their
        // limits are still the first ones. absorb() would end the solve and clear the factor of the
        // labels that move together.
        ++out_.optimality.refinements_failed;
        return Work::kGoOn;
    }
    if (!absorb(o)) {
        return Work::kEnd;
    }
    if (o.event == LayerEvent::kRepaired) {
        return Work::kDone;
    }
    for (std::size_t i = 0; i < pi_.size(); ++i) {
        pi_[i] += rhs_[i];
    }
#ifdef HVEN_TESTING
    if (testing::OptimalityPhaseSeam::on_refinement) {
        testing::OptimalityPhaseSeam::on_refinement(pi_);
    }
#endif
    drop_basic_slacks();
    cert::multipliers(columns(), cost_, pi_, two_.multiplier);
    if (all_finite(two_.multiplier)) {
        read_limits();
        if (largest_basic_miss() < before) {
            ++out_.optimality.refinements_kept;
            return Work::kGoOn;
        }
    }
    pi_ = first;
    cert::multipliers(columns(), cost_, pi_, two_.multiplier);
    read_limits();
    return Work::kGoOn;
}

Solve::Work Solve::certify_by_solve(std::vector<cert::WeightedAmount> &open,
                                    const cert::MultiplierErrorPass &pass, Index &chosen) {
    if (open.empty() || m_ == 0) { // without a row there is nothing to solve
        return Work::kGoOn;
    }
    two_.residual.resize(at(m_));
    cert::basis_residual_bounds(columns(), layer_.labels(), cost_, two_.gradient_error, pi_,
                                two_.residual);
    while (!open.empty()) {
        const std::int64_t first = first_to_release(open);
        const auto l = static_cast<Index>(open[at(first)].key);
        open[at(first)] = open.back();
        open.pop_back();
        // By column, where F_j is above m_j, d could be summed exactly here, as the test of the end
        // does it: only the error of the solve for pi_ would be left in e.
        const double d = two_.multiplier[at(l)];
        const double rate = d > 0.0 ? -1.0 : 1.0;
        const Work work = read_direction(l, rate);
        if (work != Work::kGoOn) {
            return work;
        }
        ++out_.optimality.undecided_column_solves;
        for (double &v : by_position_) { // B w = a_l from B p = -rate a_l
            v *= -rate;
        }
        const double e = cert::multiplier_error_bound_solved(
            pass, cert::weighted_size_bound(two_.residual, by_position_),
            cert::column_solve_residual_bound(columns(), layer_.labels(), l, by_position_),
            cert::multiplier_rounding_bound(columns(), l, cost_[at(l)], two_.gradient_error[at(l)],
                                            pi_));
        if (cert::wrong_signed_beyond(std::abs(d), e)) {
            ++out_.optimality.undecided_resolved_by_solve;
            chosen = l;
            break;
        }
    }
    return Work::kGoOn;
}

Solve::Work Solve::choose() {
    Work work = read_multipliers();
    if (work == Work::kGoOn) {
        work = move_reduced();
    }
    if (work == Work::kGoOn && !two_.newton) {
        work = thaw();
        if (work == Work::kGoOn) {
            work = release();
        }
    }
    return work;
}

// The key is formed anew for every choice. A label or a side changes in many places, in exchanges,
// repairs and the first choice of the factor too, and one that was forgotten there would refuse
// labels in places that are new, without a sign of it. This is one pass over the labels, after a
// product with every column.
bool Solve::read_place() {
#ifdef HVEN_TESTING
    using Seam = testing::OptimalityPhaseSeam;
    if (Seam::ledger == Seam::Ledger::kOff) {
        return false;
    }
#endif
    if (!two_.ledger.reads()) {
        return false;
    }
    two_.place = {};
    const std::span<const LabelState> labels = states();
    for (Index l = 0; l < total(); ++l) {
        const LabelState s = labels[at(l)];
        if (s == LabelState::kTemporary) {
            two_.place.add(l, PlaceKey::Role::kHeld);
        } else if (s == LabelState::kNonbasic) {
            two_.place.add(l, side_role(l));
        }
    }
    const std::size_t n = at(n_);
    two_.value = cert::objective_bounds(p_.cost, std::span<const double>(cost_).first(n),
                                        std::span<const double>(two_.gradient_error).first(n), x_);
    two_.ledger.look(two_.value);
#ifdef HVEN_TESTING
    if (Seam::refuses) {
        return true;
    }
#endif
    return two_.ledger.knows(two_.place);
}

bool Solve::ledger_refuses(Index l) {
    bool refused = two_.ledger.refuses(two_.place, l, two_.value, iterations_);
#ifdef HVEN_TESTING
    using Seam = testing::OptimalityPhaseSeam;
    refused = refused || (Seam::refuses && Seam::refuses(l));
#endif
    out_.optimality.releases_refused += refused ? 1 : 0;
#ifdef HVEN_TESTING
    refused = refused && Seam::ledger != Seam::Ledger::kNoRefusal;
#endif
    return refused;
}

void Solve::write_release(Index l) {
#ifdef HVEN_TESTING
    using Seam = testing::OptimalityPhaseSeam;
    if (Seam::ledger == Seam::Ledger::kOff) {
        return;
    }
#endif
    if (!two_.ledger.reads()) {
        two_.ledger.pass();
        return;
    }
    if (!two_.ledger.write(two_.place, l, two_.value, iterations_)) {
        ++out_.optimality.releases_unrecorded;
    }
#ifdef HVEN_TESTING
    if (Seam::ledger != Seam::Ledger::kNoRefusal && two_.ledger.counters().unpaid > 0) {
        throw std::logic_error("QP kernel: a label was released that the ledger refuses");
    }
#endif
}

bool Solve::take_second_chance(ReleaseLedger &ledger) {
    if (two_.second_chance_used) {
        return false;
    }
    two_.second_chance_used = true;
    two_.smallest_label = true;
    ++two_.turn;
    two_.aside = false; // another side can stop them now, and the Newton step
    if (options_.dual_rule != cert::DualRule::kOneScale) {
        two_.stationary = false;
    }
    ledger.clear();
    ++out_.optimality.second_ledgers;
    return true;
}

std::int64_t Solve::first_to_release(std::span<const cert::WeightedAmount> list) const {
    if (!two_.smallest_label) {
        return cert::first_in_price_order(list);
    }
    const auto by_label = [](const auto &a, const auto &b) { return a.key < b.key; };
    return std::min_element(list.begin(), list.end(), by_label) - list.begin();
}

void Solve::report_ledger() {
    const LedgerCounters &one = one_.ledger.counters();
    out_.phase1_ledger.repeated = one.repeats;
    out_.phase1_ledger.unpaid = one.unpaid;
    out_.optimality.releases_refused_after_return = one.refused_after_return;
    out_.phase1_ledger.lines = one.lines_max;
    out_.phase1_ledger.comparisons = one.comparisons;
    out_.phase1_ledger.other_places = one.other_places;
    out_.phase1_ledger.milestones = one.milestones;
    out_.phase1_ledger.switched_on = one.switched_on;
    out_.phase1_ledger.on_at = one.on_at;
    out_.phase1_ledger.unread = one.unread;
    const LedgerCounters &c = two_.ledger.counters();
    out_.optimality.releases_repeated = c.repeats;
    out_.optimality.releases_unpaid = c.unpaid;
    out_.optimality.ledger_lines = c.lines_max;
    out_.optimality.ledger_stretches = c.stretches;
    out_.optimality.ledger_steps = c.steps;
    out_.optimality.ledger_comparisons = c.comparisons;
    out_.optimality.ledger_other_places = c.other_places;
    out_.optimality.ledger_milestones = c.milestones;
    out_.optimality.ledger_switched_on = c.switched_on;
    out_.optimality.ledger_on_at = c.on_at;
    out_.optimality.releases_unread = c.unread;
}

cert::MultiplierErrorPass Solve::error_pass() const {
    if (m_ == 0) {
        return cert::multiplier_error_pass_without_rows();
    }
    const basis::BasisFactor &f = layer_.factor();
    const bool certified = f.evidence() == basis::RankEvidence::kCertified;
    // The estimate is one of the inverse's 1-norm.
    const double sigma =
        certified ? f.certified_bound().sigma_lo
                  : cert::mul_dn(f.sigma_ind(),
                                 cert::div_dn(1.0, cert::sqrt_up(static_cast<double>(m_))));
    return cert::multiplier_error_pass(
        cert::basis_residual_bound(columns(), layer_.labels(), cost_, two_.gradient_error, pi_),
        cert::norm_bound(pi_), sigma,
        certified ? cert::EvidenceClass::kCertified : cert::EvidenceClass::kIndicated,
        two_.longest_column);
}

double Solve::multiplier_error(const cert::MultiplierErrorPass &pass, Index l) const {
    return is_slack(l)
               ? cert::multiplier_error_bound_slack(pass)
               : cert::multiplier_error_bound(pass, p_.col_start[at(l) + 1] - p_.col_start[at(l)],
                                              two_.column_norm[at(l)], cost_[at(l)],
                                              two_.gradient_error[at(l)]);
}

Solve::Work Solve::release() {
    const cert::MultiplierErrorPass pass = error_pass();
    // By column a label can be worth a step although the end would pass with it. If such a one is
    // refused or its sign stays open, that is no reason against an end, unless its column is beyond
    // the limit together with the rows that lose their multiplier.
    bool undecided = false;
    bool aside = false;
    bool refused = false;
    const bool known = read_place();
    for (auto *list :
         {&two_.held, &two_.held_open, &two_.sides, &two_.sides_open, &two_.last, &two_.last_open,
          &two_.held_again, &two_.held_again_open, &two_.had_turn, &two_.had_turn_open}) {
        list->clear();
    }
    for (Index l = 0; l < total(); ++l) {
        const LabelState s = state(l);
        const double d = two_.multiplier[at(l)];
        const bool wrong_side = s == LabelState::kNonbasic && !p_.fixed(l) &&
                                (side_[at(l)] == NonbasicSide::kLower ? d < 0.0 : d > 0.0);
        if ((s != LabelState::kTemporary && !wrong_side) || !beyond_tolerance(l, d, Reach::kWork)) {
            continue;
        }
        if (is_set_aside(l)) {
            aside = aside || counts_against_the_end(l, d);
            continue;
        }
        const Turn turn = turn_of(l, d);
        if (turn == Turn::kNever) {
            ++out_.reduced.held_by_refusal;
            continue;
        }
        // Released again it would find no place in the factor, and that ends the solve. Beyond the
        // limit it does: a larger factor helps then.
        if (options_.dual_rule != cert::DualRule::kOneScale && two_.reduced.full() &&
            (two_.no_room[at(l)] & kRefusedOnce) != 0 && !beyond_tolerance(l, d, Reach::kKept) &&
            !counts_against_the_end(l, d)) {
            continue;
        }
        if (known && ledger_refuses(l)) { // before the sign: that can cost a solve
            refused = refused || counts_against_the_end(l, d);
            continue;
        }
        const double e = multiplier_error(pass, l);
        const bool certified = cert::wrong_signed_beyond(std::abs(d), e);
        undecided = undecided || (!certified && counts_against_the_end(l, d));
        if (!certified && !cert::multiplier_bound_defined(e)) {
            continue;
        }
        // Also a barred label: it may move, and only not enter the basis. A temporary counts with
        // the size of its multiplier in the caller's units. By the label alone both are one kind.
        if (turn == Turn::kLast || turn == Turn::kLastHeld) {
            const bool had = turn == Turn::kLastHeld && two_.had_its_turn[at(l)] == two_.turn;
            auto &list = turn == Turn::kLast ? (certified ? two_.last : two_.last_open)
                         : had               ? (certified ? two_.had_turn : two_.had_turn_open)
                                             : (certified ? two_.held_again : two_.held_again_open);
            list.push_back({size_in_callers_units(l, d), 1.0, l});
        } else if (wrong_side || two_.smallest_label) {
            (certified ? two_.sides : two_.sides_open).push_back({d, two_.weight[at(l)], l});
        } else {
            (certified ? two_.held : two_.held_open)
                .push_back({size_in_callers_units(l, d), 1.0, l});
        }
    }
    // The temporaries first. A column solve is made only where no label of the kind has a
    // certified sign without one.
    Index best = -1;
    bool direction_stands = false;
    using List = std::vector<cert::WeightedAmount>;
    const auto choose = [&](std::initializer_list<std::pair<List *, List *>> kinds) {
        for (auto [certified, open] : kinds) {
            if (!certified->empty()) {
                best = static_cast<Index>((*certified)[at(first_to_release(*certified))].key);
            } else if (const Work work = certify_by_solve(*open, pass, best); work != Work::kGoOn) {
                return work;
            } else {
                direction_stands = best >= 0;
            }
            if (best >= 0) {
                break;
            }
        }
        return Work::kGoOn;
    };
    Work chosen = choose({{&two_.held, &two_.held_open}, {&two_.sides, &two_.sides_open}});
    const bool none = chosen == Work::kGoOn && best < 0;
    if (none) {
        // Before the second chance, which there is only once: if one of these makes the objective
        // fall, the ledger may take the others again by itself. First those that have not been held
        // at a minimizer, then those that have not had their turn: only when each has had it do
        // they join together, because one that is left out would need the bound that they cost.
        chosen = choose({{&two_.last, &two_.last_open},
                         {&two_.held_again, &two_.held_again_open},
                         {&two_.had_turn, &two_.had_turn_open}});
    }
    const bool again = none && best >= 0 && (two_.no_room[at(best)] & kHeld) != 0;
    if (chosen == Work::kGoOn && again && two_.had_its_turn[at(best)] == two_.turn) {
        if ((refused || aside) && !two_.second_chance_used) {
            two_.only_aside = !refused; // joined together these could end the phase
            return Work::kAllRefused;
        }
        if (two_.no_factor_in != two_.turn) {
            if (const Work work = join_together(best); work != Work::kGoOn) {
                return work;
            }
            two_.no_factor_in = two_.turn;
        }
    }
    if (chosen != Work::kGoOn) {
        return chosen;
    }
    if (best >= 0) {
        const double d = two_.multiplier[at(best)];
        Work work = need_bound();
        if (work == Work::kGoOn && !direction_stands) {
            work = read_direction(best, d > 0.0 ? -1.0 : 1.0);
        }
        if (work == Work::kGoOn) {
            work = conjugate(best);
        }
        if (work != Work::kGoOn) {
            return work;
        }
        trace(TraceKind::kEnter, best, d);
        two_.undecided_steps = 0;
        two_.released = best;
        two_.released_from = state(best);
        two_.moved = false;
        // Released again in this iteration, on factors made anew, it is still the last one, though
        // its refusal has gone with the old ones.
        two_.released_last = none || two_.last_of_iteration == best;
        two_.last_of_iteration = two_.released_last ? best : -1;
        two_.turn += again ? 0 : 1;
        if (again) {
            two_.had_its_turn[at(best)] = two_.turn;
        }
        out_.reduced.released_last += none ? 1 : 0;
        two_.turned_run.released(best);
        write_release(best);
        if (!relabel(best, LabelState::kSuperbasic)) {
            return Work::kEnd;
        }
        two_.carried = best;
        ++out_.optimality.released;
        out_.optimality.releases_again += two_.went_back_at[at(best)] == two_.moves_of_x ? 1 : 0;
        ++(two_.released_from == LabelState::kNonbasic ? out_.optimality.released_sides
                                                       : out_.optimality.released_held);
        return Work::kGoOn;
    }
    // Open signs are left beside refused labels: the second chance comes before that end too.
    // So it does with labels that were put back and count. The reset can move x, and then they have
    // another try.
    two_.only_aside = aside && !refused;
    if ((refused || aside) && (!undecided || !two_.second_chance_used)) {
        return Work::kAllRefused;
    }
    // The point is tested with x, the gradient and pi_ as this choice has read them, if the answer
    // is kTerminal. stop_undecided() reads them again. KEEP IT SO: the reduced gradient of a column
    // in which no row loses its multiplier is then the number read here, to the last bit but for
    // underflow, and one that is within m_j here passes there, if F_j is at most 8 m_j and the
    // tolerance at most 1/80: the test there measures with |g_j| less its error. It adds nothing to
    // 10 m_j: a label that is left between that and 10 m_j + F_j is refused (ColumnTests).
    if (!undecided) {
        return Work::kTerminal;
    }
    return stop_undecided(&ReducedCounters::stops_no_sign);
}

Solve::Work Solve::take_end(KernelStatus status, KernelReason reason, EndOf what) {
    const Work work = before_end(reason, what);
    if (work != Work::kGoOn) {
        return work;
    }
    end(status, reason);
    return Work::kEnd;
}

void Solve::undo_release() {
    const Index q = std::exchange(two_.released, -1);
    if (q < 0 || two_.moved || state(q) != LabelState::kSuperbasic) {
        return; // it entered the basis or became nonbasic at another side
    }
    ++out_.optimality.releases_undone;
    (void)two_.let_go();
    // Its side and shift are what they were: a reset in between has left its row where it was, but
    // for rounding.
    (void)relabel(q, two_.released_from);
}

Solve::Work Solve::read_direction(Index q, double rate) {
    two_.far.clear();
    std::fill(two_.direction.begin(), two_.direction.end(), 0.0);
    two_.direction[at(q)] = rate; // before the solve: a renewal that is repeated reads it here
    if (m_ > 0) {
        std::fill(rhs_.begin(), rhs_.end(), 0.0);
        if (is_slack(q)) {
            rhs_[at(q - n_)] = rate;
        } else {
            for (Index t = p_.col_start[at(q)]; t < p_.col_start[at(q) + 1]; ++t) {
                rhs_[at(p_.row_index[at(t)])] = -rate * p_.values[at(t)];
            }
        }
        const LayerOutcome o = layer_.solve(point(), rhs_, by_position_, superbasic_limit());
        if (!absorb(o)) {
            return Work::kEnd;
        }
        if (o.event == LayerEvent::kRepaired) {
            return Work::kDone;
        }
        if (o.refactorized) { // the choice was made with other factors
            return Work::kAgain;
        }
        const std::span<const Index> labels = layer_.labels();
        for (std::size_t c = 0; c < labels.size(); ++c) {
            two_.direction[at(labels[c])] = by_position_[c];
        }
    }
    two_.renew = false;
    two_.updates = layer_.factor().updates();
    two_.factorization = layer_.factor().counters().working_factorizations;
    return Work::kGoOn;
}

// ---- the step --------------------------------------------------------------------------------

// By label: those of the slacks are the rows times the direction, whatever the state of the label.
void Solve::read_rates() {
    std::copy(d_.begin(), d_.end(), rate_.begin());
    for (Index i = 0; i < m_; ++i) {
        double sum = 0.0;
        for (Index t = p_.row_start[at(i)]; t < p_.row_start[at(i) + 1]; ++t) {
            sum = std::fma(p_.row_values[at(t)], d_[at(p_.col_index[at(t)])], sum);
        }
        rate_[at(n_ + i)] = sum;
    }
#ifdef HVEN_TESTING
    if (testing::OptimalityPhaseSeam::on_rates) {
        testing::OptimalityPhaseSeam::on_rates(rate_);
    }
#endif
}

// The sides that the basic labels, those of the factor and the carried one move towards. Those of
// the carried one count whatever its rate: that is given and not computed. For a slack it is the
// entry of the slack; the sum over its row has the rounding of all others.
void Solve::collect_optimality_sides() {
    sides_.clear();
    sides_at_.clear();
    two_.side_counts.clear();
    const auto add = [&](Index l) {
        double r = l == two_.carried && is_slack(l) ? two_.direction[at(l)] : rate_[at(l)];
        const auto real = std::find_if(two_.far.begin(), two_.far.end(),
                                       [l](const cert::RealSide &c) { return c.label == l; });
        if (real != two_.far.end()) {
            r = real->upper ? real->rate : -real->rate;
        }
        const NonbasicSide s = r > 0.0 ? NonbasicSide::kUpper : NonbasicSide::kLower;
        if (r == 0.0 || !is_finite(bound(l, s))) {
            return;
        }
        HardSide h{l, residual(l, s), std::abs(r), 0.0, 0.0, is_slack(l)};
        if (h.row) {
            const double full = delta(l - n_, s);
            h.tolerance = std::max(expanded_tolerance(full, k_, length_), h.residual);
            h.expansion = expansion(full, length_);
        }
        sides_.push_back(h);
        sides_at_.push_back(s);
        two_.side_counts.push_back(l == two_.carried || real != two_.far.end() ? 1 : 0);
    };
    if (m_ > 0) {
        for (const Index l : layer_.labels()) {
            add(l);
        }
    }
    for (const Index l : two_.reduced.labels()) {
        add(l);
    }
    if (two_.carried >= 0) {
        add(two_.carried);
    }
}

// The two parts of dy are in two_.price and two_.price_low, the last correction in two_.next_price.
Solve::Work Solve::correct_reduced_direction(const cert::RaySystem &s,
                                             const cert::TwoPartVector &made,
                                             std::vector<double> &correction, int &why) {
    two_.omega_basic.assign(s.basic.size(), 0.0);
    two_.omega_reduced.assign(s.reduced.size(), 0.0);
    std::fill(correction.begin(), correction.end(), 0.0);
    std::fill(two_.next_price.begin(), two_.next_price.end(), 0.0);
    const cert::RayResidual found = cert::ray_residuals(
        s, two_.whole_direction, made, two_.no_price, {two_.price, two_.price_low},
        {std::span<double>(rhs_).first(at(m_)), two_.omega_basic, two_.omega_reduced});
    if (found == cert::RayResidual::kZero) {
        return Work::kGoOn;
    }
    if (found == cert::RayResidual::kInvalid) {
        why = 3;
        return Work::kGoOn;
    }
    // By label, before a solve can change the order of the basis.
    two_.omega.assign(at(total()), 0.0);
    for (std::size_t c = 0; c < s.basic.size(); ++c) {
        two_.omega[at(s.basic[c])] = two_.omega_basic[c];
    }
    for (std::size_t c = 0; c < s.reduced.size(); ++c) {
        two_.omega[at(s.reduced[c])] = two_.omega_reduced[c];
    }
    LayerSolver solver(layer_, point(), superbasic_limit());
    const DirectionReason reason = ray_correction(
        {columns(), p_.hessian(), two_.reduced, solver, &two_.direction_work},
        std::span<const double>(rhs_).first(at(m_)), two_.omega, correction, two_.next_price);
    const Work work = settle(solver);
    if (work == Work::kEnd && solve_failed(out_.basis_reason)) {
        why = 3;
        return Work::kGoOn;
    }
    if (work == Work::kGoOn && reason != DirectionReason::kNone) {
        why = 3;
    }
    return work;
}

Solve::Work Solve::correct_direction(const cert::RaySystem &s, const cert::TwoPartVector &made,
                                     std::vector<double> &correction, int &why) {
    if (!s.reduced.empty()) {
        return correct_reduced_direction(s, made, correction, why);
    }
    std::fill(correction.begin(), correction.end(), 0.0);
    const cert::RayResidual found =
        cert::ray_residuals(s, two_.whole_direction, made, {}, {}, {rhs_, {}, {}});
    if (found == cert::RayResidual::kZero) {
        return Work::kGoOn;
    }
    if (found == cert::RayResidual::kInvalid) {
        why = 3;
        return Work::kGoOn;
    }
    for (double &v : rhs_) {
        v = -v;
    }
    const LayerOutcome o = layer_.solve(point(), rhs_, by_position_, superbasic_limit());
    if (!absorb(o)) {
        if (!solve_failed(o.reason)) {
            return Work::kEnd;
        }
        why = 3;
        return Work::kGoOn;
    }
    if (o.event == LayerEvent::kRepaired) {
        return Work::kDone;
    }
    if (o.refactorized) { // the direction is one of other factors
        two_.newton = false;
        return Work::kAgain;
    }
    if (!all_finite(by_position_)) {
        why = 3;
        return Work::kGoOn;
    }
    const std::span<const Index> labels = layer_.labels();
    for (std::size_t c = 0; c < labels.size(); ++c) {
        correction[at(labels[c])] = by_position_[c];
    }
    return Work::kGoOn;
}

Solve::Work Solve::read_far_sides() {
    two_.far.clear();
    const Work formed = form_reduced(false); // the corrections need the factor
    if (formed != Work::kGoOn) {
        return formed;
    }
    two_.whole_direction = two_.direction;
    const std::span<const Index> basic = m_ > 0 ? layer_.labels() : std::span<const Index>{};
    two_.role.assign(at(total()), cert::RayLabel::kGiven);
    for (const Index l : basic) {
        two_.role[at(l)] = cert::RayLabel::kBasic;
    }
    const std::span<const Index> reduced = two_.reduced.labels();
    for (const Index l : reduced) {
        two_.role[at(l)] = cert::RayLabel::kReduced;
    }
    const cert::RaySystem s{rows(),
                            std::span<const double>(p_.lower).first(at(n_)),
                            std::span<const double>(p_.upper).first(at(n_)),
                            columns(),
                            p_.hessian(),
                            two_.role,
                            basic,
                            reduced};
    if (cert::approached_sides(s, two_.whole_direction) == 0) {
        return Work::kGoOn;
    }
    std::fill(two_.correction.begin(), two_.correction.end(), 0.0);
    std::fill(two_.correction_low.begin(), two_.correction_low.end(), 0.0);
    const cert::TwoPartVector made{two_.correction, two_.correction_low};
    two_.no_price.assign(at(m_), 0.0);
    two_.price.assign(at(m_), 0.0);
    two_.price_low.assign(at(m_), 0.0);
    two_.next_price.assign(at(m_), 0.0);
    int why = 0;
    double size = 0.0;
    for (Index k = 1;; ++k) {
        const Work work = correct_direction(s, made, two_.next_correction, why);
        if (work != Work::kGoOn) {
            return work;
        }
        if (why != 0) {
            break;
        }
        out_.optimality.far_corrections = std::max(out_.optimality.far_corrections, k);
        const cert::CorrectionJudgement j =
            cert::judge_correction(two_.whole_direction, two_.next_correction, size, k, n_);
        size = j.size;
        if (j.verdict == cert::CorrectionVerdict::kMore) {
            cert::add_correction(two_.correction, two_.correction_low, two_.next_correction);
            cert::add_correction(two_.price, two_.price_low, two_.next_price);
            continue;
        }
        if (j.verdict == cert::CorrectionVerdict::kStop) { // the last one is not added
            two_.far.resize(basic.size() + reduced.size());
            const cert::SideReading r =
                cert::read_sides(s, two_.whole_direction, made, two_.next_correction, two_.far);
            two_.far.resize(at(r.real));
            why = !r.valid ? 3 : r.not_met > 0 ? 1 : r.undecided > 0 ? 2 : 0;
        } else {
            why = j.verdict == cert::CorrectionVerdict::kUndecided ? 2 : 3;
        }
        break;
    }
    if (why != 0) {
        two_.far.clear();
        if (two_.carried >= 0 && step_may_be_dropped()) {
            return drop_step();
        }
        out_.optimality.far_undecided = why;
        out_.reduced.ends_in_newton_step += two_.newton ? 1 : 0;
        end(KernelStatus::kNumericalError, KernelReason::kSideOutOfReach);
        return Work::kEnd;
    }
    if (two_.far.empty()) {
        return Work::kGoOn;
    }
    ++out_.optimality.far_sides;
    return Work::kAgain;
}

bool Solve::report_unbounded() {
    std::vector<double> lower;
    std::vector<double> upper;
    callers_row_sides(lower, upper);
    cert::RayReport r =
        cert::report_ray(rows(), lower, upper, std::span<const double>(p_.lower).first(at(n_)),
                         std::span<const double>(p_.upper).first(at(n_)), p_.hessian(), x_,
                         std::span<const double>(two_.direction).first(at(n_)), two_.slope_hi,
                         two_.curvature_hi, p_.feasibility_tolerance);
#ifdef HVEN_TESTING
    using Seam = testing::OptimalityPhaseSeam;
    r.stands = r.stands && !(Seam::refuses_ray && Seam::refuses_ray());
#endif
    if (!r.stands) {
        ++out_.optimality.unbounded_withheld;
        return false;
    }
    out_.optimality.ray_exact = r.exact ? 1 : 0;
    out_.optimality.ray_length = r.length;
    out_.optimality.ray_fall = r.fall;
    return true;
}

Solve::Work Solve::zero_step(const Stop &stop) {
    trace(TraceKind::kStep, stop.label, 0.0);
    ++count_.zero_steps;
    count_.zero_step_run_max = std::max(count_.zero_step_run_max, ++zero_run_);
    return add_side(stop, false);
}

bool Solve::leaves_the_second_chance() const {
    return two_.carried >= 0 && two_.released == two_.carried && !two_.moved &&
           two_.released_last && !two_.second_chance_used;
}

bool Solve::step_may_be_dropped() {
    if (step_was_asked() || leaves_the_second_chance()) {
        return true;
    }
    if (options_.dual_rule == cert::DualRule::kOneScale) {
        return false;
    }
    if (two_.carried < 0) {
        return true;
    }
    double slope = 0.0;
    for (std::size_t j = 0; j < at(n_); ++j) {
        slope = std::fma(cost_[j], two_.direction[j], slope);
    }
    return slope_is_within(slope);
}

bool Solve::newton_step_is_missing() const {
    const std::span<const Index> labels = two_.reduced.labels();
    return options_.dual_rule != cert::DualRule::kOneScale && is_stationary() &&
           std::any_of(labels.begin(), labels.end(), [this](Index l) {
               const double d = two_.multiplier[at(l)];
               return beyond_tolerance(l, d, Reach::kWork) && counts_against_the_end(l, d);
           });
}

bool Solve::slope_is_within(double slope) {
    const Index q = two_.carried;
    if (options_.dual_rule == cert::DualRule::kOneScale) {
        return cert::slope_within(slope, two_.tolerance, two_.direction[at(q)],
                                  is_slack(q) ? p_.exponent[at(q - n_)] : 0);
    }
    renew_limits(q); // x can have moved since the multipliers were read
    return cert::slope_within(slope, limit_of(q, Reach::kKept, Share::kAmongDropped),
                              two_.direction[at(q)], 0); // of the stored units
}

Solve::Work Solve::give_up_step() {
    if (renew_reduced()) {
        two_.newton = false; // it is chosen again
        return Work::kAgain;
    }
    keep_stationary();
    ++out_.reduced.stationary_kept;
    return Work::kDone;
}

bool Solve::is_set_aside(Index l) const {
    const basis::BasisFactor &f = layer_.factor();
    return two_.aside && two_.set_aside[at(l)] != 0 && two_.aside_updates == f.updates() &&
           two_.aside_factorization == f.counters().working_factorizations;
}

Solve::Work Solve::drop_step() {
    const Index q = two_.carried;
    if (q < 0) {
        return give_up_step();
    }
    ++out_.optimality.releases_put_back;
    if (two_.released == q && !two_.moved) {
        undo_release();
    } else if (!hold_carried()) {
        return Work::kEnd;
    }
    set_aside(q);
    return Work::kDone;
}

void Solve::set_aside(Index l) {
    const basis::BasisFactor &f = layer_.factor();
    if (!two_.aside || two_.aside_updates != f.updates() ||
        two_.aside_factorization != f.counters().working_factorizations) {
        std::fill(two_.set_aside.begin(), two_.set_aside.end(), std::uint8_t{0});
        two_.aside = true;
        two_.aside_updates = f.updates();
        two_.aside_factorization = f.counters().working_factorizations;
    }
    two_.set_aside[at(l)] = 1;
    two_.went_back_at[at(l)] = two_.moves_of_x;
}

Solve::Work Solve::follow_direction() {
#ifdef HVEN_TESTING
    if (testing::OptimalityPhaseSeam::on_direction) {
        testing::OptimalityPhaseSeam::on_direction(two_.direction, factors_are_updated());
    }
#endif
    if (two_.renew) {           // in exact arithmetic the same direction
        if (two_.carried < 0) { // excluded by let_go(); without a label there is nothing to read
            raise(BasisReason::kLuContractViolation);
            return Work::kEnd;
        }
        Work work = form_reduced(false);
        if (work != Work::kGoOn) {
            return work;
        }
        if (!two_.reduced.stands()) {
            return stop_undecided(&ReducedCounters::stops_no_factor);
        }
        work = read_direction(two_.carried, two_.direction[at(two_.carried)]);
        if (work == Work::kGoOn) {
            work = conjugate(two_.carried);
            out_.optimality.directions_renewed +=
                work == Work::kGoOn || work == Work::kAgain ? 1 : 0;
        }
        if (work != Work::kGoOn) {
            return work;
        }
    }
    const cert::SymCsrView h = p_.hessian();
    const std::span<const double> gradient = std::span<const double>(cost_).first(at(n_));
    const std::span<const double> error =
        std::span<const double>(two_.gradient_error).first(at(n_));
    std::copy_n(two_.direction.begin(), n_, d_.begin());

    // The model of the objective along the line, oriented downhill.
    cert::LineModel model{};
    bool turned = false;
    for (int turn = 0; turn < 2; ++turn) {
        if (!cert::hessian_product_with_bound(h, d_, two_.product, two_.product_error)) {
            raise(BasisReason::kNonfiniteSolve);
            return Work::kEnd;
        }
        model = cert::bound_line_model(h, gradient, error, d_, two_.product, two_.product_error);
        if (!(model.valid && model.gamma_hat > 0.0)) {
            break;
        }
        for (double &v : two_.direction) {
            v = -v;
        }
        std::copy_n(two_.direction.begin(), n_, d_.begin());
        turned = true;
    }
    if (turned && two_.carried >= 0 && two_.released == two_.carried && !two_.moved &&
        two_.released_from == LabelState::kNonbasic) {
        OptimalityCounters &c = out_.optimality;
        ++c.releases_turned;
        c.turned_run_max = std::max(c.turned_run_max, two_.turned_run.turned(two_.carried));
        // A label may be released only at the minimizer over the labels of the factor, and here
        // that shows: at the minimizer its multiplier has the other sign. A label that was held has
        // no side to go back to. If the Newton step is not made, the label would be turned again:
        // the ledger does not see that where the release is not read.
        const Index q = two_.carried;
        undo_release();
        set_aside(q);
        two_.ask_newton = true;
        return Work::kDone;
    }
    // Only if no entry of H meets the direction twice: a rounded curvature has an error bound.
    out_.optimality.curvature_exact_zero += model.kappa_lo == 0.0 && model.kappa_hi == 0.0 ? 1 : 0;

    // The first side that stops the line.
    read_rates();
    const DirectionNorm norm = direction_norm(std::span<const double>(rate_).first(at(n_)),
                                              std::span<const double>(rate_).subspan(at(n_)));
    if (!norm.finite) {
        raise(BasisReason::kNonfiniteSolve);
        return Work::kEnd;
    }
    collect_optimality_sides();
    const OptimalityRatio ratio =
        optimality_ratio(sides_, norm.value, two_.side_counts,
                         two_.smallest_label ? SideOrder::kSmallestLabel : SideOrder::kLargestRate);
    Index blocker = ratio.blocker;
    // Without a limit only if the ratio test met no side that counts. If every quotient overflows,
    // it has met one, and this is not "unbounded".
    double limit = !ratio.stopped      ? kInf
                   : ratio.binding < 0 ? std::numeric_limits<double>::max()
                                       : ratio.step;
    if (ratio.binding >= 0 && blocker < 0) {
        // Its pivot is small for the direction. It can still be added if its label is not basic or
        // a column can replace it.
        const HardSide &binding = sides_[at(ratio.binding)];
        bool can_be_added =
            binding.label == two_.carried || two_.reduced.position(binding.label) >= 0;
        if (!can_be_added) {
            EnteringChoice choice;
            const Work work = find_entering(binding.label, choice);
            if (work != Work::kGoOn) {
                return work;
            }
            can_be_added = choice.sound;
            if (!choice.sound && choice.index >= 0 &&
                std::any_of(two_.far.begin(), two_.far.end(),
                            [&](const cert::RealSide &c) { return c.label == binding.label; })) {
                OptimalityCounters &c = out_.optimality;
                const double size = std::abs(choice.entry);
                c.far_pivot_min = c.far_small_pivots == 0 ? size : std::min(c.far_pivot_min, size);
                c.far_pivot_max = std::max(c.far_pivot_max, size);
                ++c.far_small_pivots;
            }
        }
        if (can_be_added) {
            blocker = ratio.binding;
            limit = optimality_step_to(binding, ratio.limit);
        } else if (ratio.limit == 0.0) {
            if (step_may_be_dropped()) {
                return drop_step();
            }
            return take_end(KernelStatus::kNumericalError, KernelReason::kRankUndecided,
                            EndOf::kTrial);
        } else {
            limit = ratio.limit;
        }
    }
    if (ratio.stopped) { // a quotient that is formed again can round to infinity
        limit = std::min(limit, std::numeric_limits<double>::max());
    }
    if (blocker >= 0 && two_.carried >= 0 && sides_[at(blocker)].label != two_.carried) {
        // To go past the side the direction needs the factor, with the present basis and labels.
        // Without one the label is held after the step.
        const Work work = form_reduced(false);
        if (work != Work::kGoOn) {
            return work;
        }
    }
    const auto stop = [&] { return Stop{sides_[at(blocker)].label, sides_at_[at(blocker)]}; };

    std::copy_n(p_.lower.begin(), n_, box_lower_.begin());
    std::copy_n(p_.upper.begin(), n_, box_upper_.begin());
    for (const bool exact : {false, true}) {
        if (exact) {
            // What rounding left open. The direction, its orientation and the first side stay.
            ++out_.optimality.exact_line_models;
            model = cert::exact_line_model(h, p_.cost, x_, d_);
        }
        const cert::StepChoice step = cert::choose_step(model, limit);
        if (step.kind == cert::StepKind::kUnbounded) {
            two_.slope_hi = model.gamma_hi;
            two_.curvature_hi = model.kappa_hi;
            return Work::kUnbounded;
        }
        const bool to_side = step.kind == cert::StepKind::kToBlocker;
        if (step.kind != cert::StepKind::kNoCertifiedStep && step.alpha > 0.0) {
            std::array<cert::Snap, 1> snap{};
            std::size_t snaps = 0;
            if (to_side && blocker >= 0 && !sides_[at(blocker)].row) {
                const Stop s = stop();
                snap[0] = {static_cast<cert::Index>(s.label), bound(s.label, s.side)};
                snaps = 1;
            }
            const bool formed =
                form_step(step.alpha, std::span<const cert::Snap>(snap.data(), snaps));
            bool certified =
                formed && cert::certify_descent(step.alpha, model, gradient, error, two_.product,
                                                two_.product_error, deviation_, two_.largest_entry)
                              .certified;
#ifdef HVEN_TESTING
            using Seam = testing::OptimalityPhaseSeam;
            certified = certified && !(Seam::refuses_descent && Seam::refuses_descent(exact));
#endif
            bool falls_exactly = false;
            bool booked = false;
            cert::ObjectiveChange change{};
            if (formed && !certified && exact) {
                // The step can be as short as the rounding of the new point. Then the objective is
                // compared at the two stored points themselves.
                const Index by = to_side && blocker >= 0 ? stop().label : Index{-1};
                if (by >= 0 && x_new_ == x_) {
                    return zero_step(stop()); // to a row: a variable would stand at its bound
                }
                change = cert::exact_change(h, p_.cost, x_, x_new_);
#ifdef HVEN_TESTING
                if (Seam::on_change) {
                    Seam::on_change(change, by);
                }
#endif
                falls_exactly = certified = change.valid && change.falls;
                // Rounding has cost more than the step gains. It is made all the same, once for
                // each label that stops it, and what it costs is reported.
                booked = !certified && change.valid && by >= 0 &&
                         std::find(two_.booked.begin(), two_.booked.end(), by) == two_.booked.end();
            }
            if (certified || booked) {
                const cert::EndPoint there = end_point_of_step(x_new_);
                if (!there.passed) {
                    if (step_may_be_dropped()) { // so far only x_new_ is another point
                        return drop_step();
                    }
                    const Work work =
                        take_end(KernelStatus::kNumericalError,
                                 KernelReason::kFeasibilityUncertified, EndOf::kTrial);
                    if (out_.reason == KernelReason::kFeasibilityUncertified) {
                        out_.end_row = there.row;
                        out_.end_residual = there.residual;
                        out_.end_tolerance = there.tolerance;
                    }
                    return work;
                }
                two_.moved = true;
                two_.stationary = false;
                two_.aside = false;
                take_step();
                if (booked) {
                    two_.booked.push_back(stop().label);
                    two_.ledger.begin_stretch(); // the objective can be higher now
                    ++out_.optimality.steps_booked;
                    const double sum = cert::add_up(out_.optimality.step_ascent_hi, change.hi);
                    if (is_finite(sum)) {
                        out_.optimality.step_ascent_hi = sum;
                    } else {
                        out_.optimality.ascent_unbounded = true;
                    }
                } else {
                    zero_run_ = 0; // a booked step has gained nothing
                    // A step that the expanding tolerance of a row alone can have made lowers the
                    // objective too. It is not counted, so that it cannot carry a circle on.
                    if (!to_side || blocker < 0 || !step_may_be_zero(sides_[at(blocker)])) {
                        two_.ledger.count_step();
                        two_.ledger.note_real_step();
                        two_.smallest_label = false;
                    }
                }
                ++out_.optimality.steps;
                out_.optimality.steps_exact_descent += falls_exactly ? 1 : 0;
                trace(TraceKind::kStep, to_side && blocker >= 0 ? stop().label : -1, step.alpha);
                two_.undecided_steps =
                    step.kind == cert::StepKind::kSafeUndecided ? two_.undecided_steps + 1 : 0;
                if (to_side) {
                    if (blocker >= 0) {
                        return add_side(stop(), true);
                    }
                    ++out_.optimality.capped_steps; // the direction stays
                    return Work::kDone;
                }
                if (step.kind == cert::StepKind::kLineMinimizer) {
                    if (two_.carried >= 0) {
                        return join_carried();
                    }
                    ++two_.newton_steps;
                    two_.newton_size = largest_reduced_multiplier(); // still that of the old x
                    return Work::kDone;
                }
                if (two_.undecided_steps == kUndecidedSteps) {
                    if (options_.dual_rule != cert::DualRule::kOneScale && two_.carried >= 0) {
                        if (!read_gradient()) {
                            return Work::kEnd;
                        }
                        if (step_may_be_dropped()) {
                            return drop_step();
                        }
                    }
                    return stop_undecided(&ReducedCounters::stops_no_curvature,
                                          EndOf::kCommittedStep);
                }
                return Work::kDone;
            }
        }
        if (blocker >= 0 && step_may_be_zero(sides_[at(blocker)])) {
            return zero_step(stop());
        }
    }

    const Index q = two_.carried;
    const bool one_scale = options_.dual_rule == cert::DualRule::kOneScale;
    if (q < 0) {
        // With one scale the slope decides, which is twice what the step promises, in units of the
        // objective.
        if (step_may_be_dropped() ||
            (one_scale && cert::slope_within(model.gamma_hat, two_.tolerance, 1.0, 0))) {
            return give_up_step();
        }
        // Nothing was released: the point is judged, and its multipliers and readings are of use to
        // the caller whatever the answer. It can pass: of a slack the tests read the products of
        // its multiplier with the entries of the row, and here the multiplier itself is read.
        return stop_undecided(&ReducedCounters::stops_no_descent);
    }
    if (!slope_is_within(model.gamma_hat)) {
        // A label just released goes back, however large its multiplier is: x has not moved, the
        // others have their turn, and if it counts, the end is refused for it. (Only one that has
        // not moved is still `released` here.) On updated factors the choice is made once more
        // first, on new ones and in this iteration, and as a rule it falls on the same label: in a
        // later one the ledger can refuse it. With one scale all that is so only of one that had
        // been held at its minimizer, whose step is small so that what is left can be rounding.
        // At a label that has moved or has passed a side the solve ends.
        if (two_.released == q && (!one_scale || (two_.no_room[at(q)] & kHeld) != 0)) {
            const Work ask = before_end(KernelReason::kDescentUncertified, EndOf::kTrial);
            return ask == Work::kGoOn ? drop_step() : ask;
        }
        return take_end(KernelStatus::kNumericalError, KernelReason::kDescentUncertified,
                        EndOf::kTrial);
    }
    if (model.kappa_lo > 0.0) {
        return join_carried();
    }
    // With one scale a label is released beyond the tolerance, and its slope is within it only by
    // rounding. All the same the last one does not end the phase before the second chance.
    return one_scale && !leaves_the_second_chance()
               ? stop_undecided(&ReducedCounters::stops_no_curvature)
               : drop_step();
}

// ---- a new side ------------------------------------------------------------------------------

Solve::Work Solve::find_entering(Index r, EnteringChoice &choice) {
    std::fill(by_position_.begin(), by_position_.end(), 0.0);
    by_position_[at(layer_.factor().position(r))] = 1.0;
    const LayerOutcome o = layer_.solve_transpose(point(), by_position_, rhs_, superbasic_limit());
    if (!absorb(o)) {
        return Work::kEnd;
    }
    if (o.event == LayerEvent::kRepaired) {
        return Work::kDone;
    }
    two_.columns.clear();
    const auto offer = [&](Index q) {
        double entry = 0.0;
        if (is_slack(q)) {
            entry = -rhs_[at(q - n_)];
        } else {
            for (Index t = p_.col_start[at(q)]; t < p_.col_start[at(q) + 1]; ++t) {
                entry = std::fma(p_.values[at(t)], rhs_[at(p_.row_index[at(t)])], entry);
            }
        }
        two_.columns.push_back({q, entry, q == two_.carried, layer_.entry_allowed(q)});
#ifdef HVEN_TESTING
        if (testing::OptimalityPhaseSeam::on_entering) {
            testing::OptimalityPhaseSeam::on_entering(two_.columns.back());
        }
#endif
    };
    for (const Index l : two_.reduced.labels()) {
        offer(l);
    }
    if (two_.carried >= 0) {
        offer(two_.carried);
    }
    if (!std::all_of(two_.columns.begin(), two_.columns.end(),
                     [](const EnteringColumn &c) { return is_finite(c.entry); })) {
        raise(BasisReason::kNonfiniteSolve);
        return Work::kEnd;
    }
    choice = entering_column(two_.columns);
    return Work::kGoOn;
}

// The step has been committed. A side whose label does not get out of the basis stays as it is: the
// label is basic on it, and the next iteration may meet it again.
Solve::Work Solve::add_side(const Stop &stop, bool moved) {
    ++two_.turn;
    const Index l = stop.label;
    if (l == two_.carried) {
        (void)two_.let_go();
        side_[at(l)] = stop.side;
        if (is_slack(l)) {
            read_shift(l - n_);
        }
        return relabel(l, LabelState::kNonbasic) ? Work::kDone : Work::kEnd;
    }
    if (!read_gradient()) { // the costs of the new basis, at the new point
        return Work::kEnd;
    }
    if (const Index k = two_.reduced.position(l); k >= 0) {
        bool stays = true;
        if (two_.carried >= 0) {
            const Work work = turn_carried(l, {}, stays);
            if (work != Work::kGoOn) {
                return work;
            }
        }
        cert::remove_label(two_.reduced, two_.curvature, k);
        ++two_.labels_left;
        reduced_has_changed();
        side_[at(l)] = stop.side;
        if (is_slack(l)) {
            read_shift(l - n_);
        }
        return relabel(l, LabelState::kNonbasic) && (stays || hold_carried()) ? Work::kDone
                                                                              : Work::kEnd;
    }
    EnteringChoice choice;
    const Work work = find_entering(l, choice);
    if (work != Work::kGoOn) {
        return work;
    }
    if (choice.index < 0) {
        if ((two_.carried >= 0 || !moved) && step_may_be_dropped()) {
            return drop_step();
        }
        const Work ask =
            before_end(KernelReason::kBasis, moved ? EndOf::kCommittedStep : EndOf::kTrial);
        if (ask == Work::kGoOn) {
            end(layer_.end_barred().reason);
            return Work::kEnd;
        }
        return ask;
    }
    out_.optimality.barred_candidate_skipped += choice.passed ? 1 : 0;
    out_.optimality.unsound_exchanges += choice.sound ? 0 : 1;
    const Index q = two_.columns[at(choice.index)].label;
    const bool consumed = q == two_.carried;
    bool stays = consumed || two_.carried < 0;
    if (!stays) {
        const Work turned = turn_carried(l, std::span<const double>(rhs_).first(at(m_)), stays);
        if (turned != Work::kGoOn) {
            return turned;
        }
    }
    if (consumed) {
        (void)two_.let_go();
    }
    side_[at(l)] = stop.side;
    if (is_slack(l)) {
        read_shift(l - n_);
    }
    trace(TraceKind::kExchange, l, std::abs(rate_[at(l)]));
    const LayerOutcome o =
        layer_.exchange({l, q, !choice.sound, moved}, point(), superbasic_limit());
    if (!absorb(o)) {
        return Work::kEnd;
    }
    if (o.event == LayerEvent::kRepaired) {
        return Work::kDone;
    }
    // The directions of the factor are others now, and it follows them where it can.
    if (two_.reduced.size() > 0) {
        ++(consumed ? out_.reduced.exchanges_carried : out_.reduced.exchanges_reduced);
        two_.factor_entries.clear();
        for (const EnteringColumn &c : two_.columns) {
            if (!c.carried) {
                two_.factor_entries.push_back(c.entry);
            }
        }
        cert::exchange_label(two_.reduced, two_.curvature, two_.reduced.position(q),
                             two_.factor_entries);
    }
    ++two_.exchanges;
    reduced_has_changed();
    return stays || hold_carried() ? Work::kDone : Work::kEnd;
}

} // namespace hven::detail::kernel
