// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// row_sides.cpp -- the move of the row sides, a part of a solve of the QP kernel (solve.h). A
// working row stands at its side, so phase 1 never uses the tolerance of that row, although the
// tests of an end allow it. Where phase 1 would end without a verdict, every row side is moved
// outwards by most of the tolerance, once, and phase 1 goes on.

#include <algorithm>
#include <cstddef>
#include <limits>
#include <span>
#include <utility>
#include <vector>

#include <hven/detail/qp/kernel/kernel_arithmetic.h>

#include "build_mode.h"
#include "solve.h"

namespace hven::detail::kernel {

// The move takes every working row out of its place, for the rest of the solve, so it is not made
// on multipliers of updated factors: they can hide a step. Neither x nor a label changes here
// unless the factorization repairs the basis.
Solve::Work Solve::freshen_optimum() {
    if (!options_.move_row_sides || sides_moved_ || !options_.refactor_before_end ||
        !factors_are_updated()) {
        return Work::kGoOn;
    }
    ++out_.row_sides.refactorized;
    trace(TraceKind::kFreshFactors, -1, static_cast<double>(KernelReason::kInfeasibleUncertified));
    const LayerOutcome o = layer_.refactorize(point());
    if (!absorb(o)) {
        return Work::kEnd;
    }
    return o.event == LayerEvent::kRepaired ? Work::kDone : Work::kAgain;
}

// Everything that reads the caller's problem goes on reading the sides before the move: the
// verifier, both tests of an end, the limit for the point put back into its bounds and the report.
// The moved ones are the sides of phase 1, up to the end of the solve.
Solve::Move Solve::move_row_sides() {
    if (sides_moved_) {
        return Move::kNothing;
    }
    // The sides kept here are those that the tests of an end read from now on. An opening after the
    // move would change the sides of phase 1 and not these.
    if (!opening_tried_) {
        raise(BasisReason::kLuContractViolation);
        return Move::kEnd;
    }
    BeforeMove before;
    const auto slacks = [this](std::vector<double> &v) { return std::span(v).subspan(at(n_)); };
    const std::span<double> lower = slacks(p_.lower);
    const std::span<double> upper = slacks(p_.upper);
    before.lower.assign(lower.begin(), lower.end());
    before.upper.assign(upper.begin(), upper.end());
    const cert::ScaledRows caller = caller_rows();
    if (cert::move_row_sides(caller, p_.feasibility_tolerance, lower, upper) == 0) {
        return Move::kNothing; // phase 1 would end in the same way again
    }
    sides_moved_ = true;
    ++out_.row_sides.moved;
    cert::lower_tolerances_at_move(caller, x_, p_.feasibility_tolerance, p_.delta_lower,
                                   p_.delta_upper);
    delta_min_ = p_.smallest_tolerance();
    before_move_ = std::move(before);

    // The working rows leave their sides. A row with two equal sides that rounding has not let move
    // is treated as if a release had freed it.
    Index freed = 0;
    for (Index i = 0; i < m_; ++i) {
        const Index l = n_ + i;
        const bool leaves = working(i);
        const bool free = leaves || layer_.state(l) == LabelState::kSuperbasic;
        layer_upper_[at(l)] = p_.fixed(l) && free ? kInf : p_.upper[at(l)];
        if (!leaves) {
            continue;
        }
        if (p_.fixed(l)) {
            released_.push_back(l);
        }
        if (!make_superbasic(l)) {
            return Move::kEnd;
        }
        shift_[at(i)] = 0.0;
        ++freed;
    }
    std::erase_if(released_, [this](Index l) { return !p_.fixed(l); });
    k_ = 0;
    trace(TraceKind::kSidesMoved, -1, static_cast<double>(freed));
    return Move::kMade;
}

// For the return to a point that was saved before the move. The solve makes no second one.
void Solve::undo_move() {
    std::copy(before_move_->lower.begin(), before_move_->lower.end(), p_.lower.begin() + n_);
    std::copy(before_move_->upper.begin(), before_move_->upper.end(), p_.upper.begin() + n_);
    before_move_.reset();
    ++out_.row_sides.undone;
}

// Lowers the tolerances of the rows to what the test of an end leaves of them at x, counted from
// the sides that phase 1 has.
void Solve::limit_tolerances(std::span<double> lower, std::span<double> upper) const {
    if (before_move_ || p_.crossed_rows_as_two) {
        cert::lower_moved_tolerances(
            caller_rows(), std::span<const double>(p_.lower).subspan(at(n_)),
            std::span<const double>(p_.upper).subspan(at(n_)), x_, p_.feasibility_tolerance,
            before_move_.has_value(), lower, upper);
    } else {
        cert::lower_tolerances(rows(), x_, p_.feasibility_tolerance, lower, upper);
    }
}

// The caller knows nothing of the move: a working row stands at the caller's side, and one with two
// equal sides at its lower one.
void Solve::return_to_caller_sides() {
    for (Index i = 0; before_move_ && i < m_; ++i) {
        if (!started_ || out_.labels.state[at(n_ + i)] != LabelState::kNonbasic) {
            continue;
        }
        NonbasicSide &side = side_[at(n_ + i)];
        const double lower = before_move_->lower[at(i)];
        const double upper = before_move_->upper[at(i)];
        side = lower == upper ? NonbasicSide::kLower : side;
        shift_[at(i)] = activity_[at(i)] - (side == NonbasicSide::kLower ? lower : upper);
    }
}

// By what phase 1 came to after the move. Where the optimality phase went on from its point, that
// phase has ended the solve, for reasons of its own. After a lost mode nothing is known.
void Solve::count_move() {
    if (!sides_moved_) {
        return;
    }
    const bool handed_over = two_.on && out_.reason != KernelReason::kFpEnvironmentUnsupported;
    const bool feasible = out_.status == KernelStatus::kFeasible || handed_over;
    const bool certified = out_.status == KernelStatus::kInfeasible;
    RowSideCounters &c = out_.row_sides;
    ++(feasible ? c.moved_feasible : certified ? c.moved_certified : c.moved_undecided);
}

} // namespace hven::detail::kernel
