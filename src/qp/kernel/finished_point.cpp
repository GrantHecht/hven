// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// finished_point.cpp -- detail/qp/kernel/finished_point.h: the end of a solve that has nothing left
// to release, and what its result says about the point besides (solve.h).

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <span>
#include <utility>
#include <vector>

#include <hven/detail/qp/kernel/optimality_phase_seam.h> // nothing without HVEN_TESTING
#include <hven/detail/qp/kernel/reduced_hessian_run.h>
#include <hven/detail/qp/kernel/reduced_start.h>

#include "build_mode.h"
#include "solve.h"

namespace hven::detail::kernel {

namespace {

cert::Standing standing_of(LabelState state, NonbasicSide side) {
    switch (state) {
    case LabelState::kBasic:
        return cert::Standing::kBasic;
    case LabelState::kSuperbasic:
        return cert::Standing::kSuperbasic;
    case LabelState::kNonbasic:
        return side == NonbasicSide::kLower ? cert::Standing::kAtLower : cert::Standing::kAtUpper;
    default:
        return cert::Standing::kTemporary;
    }
}

KernelReason reason_of(cert::Cap cap) {
    switch (cap) {
    case cert::Cap::kRows:
        return KernelReason::kRowFeasibility;
    case cert::Cap::kSign:
        return KernelReason::kMultiplierSign;
    case cert::Cap::kStationarity:
        return KernelReason::kStationarity;
    default:
        return KernelReason::kComplementarity;
    }
}

// The statuses that no answer survives.
bool ends_every_solve(BasisReason reason) {
    return reason == BasisReason::kLuContractViolation || reason == BasisReason::kLuOutOfStorage ||
           reason == BasisReason::kLuInternalError;
}

} // namespace

void Solve::read_standing(std::vector<cert::Standing> &out) const {
    out.resize(at(total()));
    for (Index l = 0; l < total(); ++l) {
        out[at(l)] = standing_of(state(l), side_[at(l)]);
    }
}

// The tests come first, and then only what can still change what is said of the second order: a
// reading of the basis can repair it, and a finished answer is not risked for nothing.
Solve::Work Solve::judge_finished_point() {
#ifdef HVEN_TESTING
    move_by(testing::OptimalityPhaseSeam::on_finished_point);
#endif
    const std::size_t n = at(n_);
    read_standing(before_);
    const std::span<const cert::Standing> before = before_;
    // Neither may be the sides that phase 1 has moved, which p_.lower and p_.upper then are: the
    // rows are tested at the caller's, and the multipliers belong to those before the move.
    const cert::ScaledRows sides = rows();

    cert::TerminalPoint point;
    point.hessian = p_.hessian();
    point.cost = p_.cost;
    point.rows = caller_rows();
    point.columns = {p_.rows, p_.col_start, p_.row_index, p_.values};
    point.side_lower = sides.lower;
    point.side_upper = sides.upper;
    point.lower = std::span<const double>(p_.lower).first(n);
    point.upper = std::span<const double>(p_.upper).first(n);
    point.x = x_;
    point.standing = before;
    point.price = pi_;
    point.feasibility_tolerance = p_.feasibility_tolerance;
    point.dual_tolerance = dual_tolerance_;
    point.dual_rule = options_.dual_rule;
    point.optimality_tolerance = p_.optimality_tolerance;
    std::vector<double> &y = tested_y_;
    std::vector<double> &z = tested_z_;
    y.assign(at(m_), 0.0);
    z.assign(n, 0.0);
    FinishedPoint &f = out_.finished.emplace();
    f.caps = cert::read_terminal_caps(point, y, z, memory_.caps);
    rows_met_ = f.caps.rows.holds;
    rows_met_at_ = x_;
#ifdef HVEN_TESTING
    if (testing::OptimalityPhaseSeam::on_caps) {
        testing::OptimalityPhaseSeam::on_caps(f.caps);
    }
#endif

    switch (f.caps.outcome) {
    case cert::CapsOutcome::kUnsupported:
        end(KernelStatus::kNumericalError, KernelReason::kFpEnvironmentUnsupported);
        return Work::kEnd;
    case cert::CapsOutcome::kNotAnEnd: // a defect
        end(KernelStatus::kNumericalError, KernelReason::kBoxContractViolation);
        return Work::kEnd;
    case cert::CapsOutcome::kNonfiniteMultiplier:
        raise(BasisReason::kNonfiniteSolve);
        return Work::kEnd;
    case cert::CapsOutcome::kFailed:
        if (f.caps.failed.first() == cert::Cap::kRows && !end_point_of_step(x_).passed) {
            end(KernelStatus::kNumericalError, KernelReason::kFeasibilityUncertified);
            return Work::kEnd;
        }
        break;
    case cert::CapsOutcome::kPassed:
        break;
    }

    cert::weakly_held(point, y, z, memory_.caps, f.weakly_held);
    BasisReason unread = BasisReason::kNone;
    const Work read = factorize_jointly(before, unread);
    if (read != Work::kGoOn) {
        out_.finished.reset(); // these tests were of other labels
        return read;
    }
    if (f.caps.outcome == cert::CapsOutcome::kFailed) {
        if (f.caps.rows.holds && f.caps.by_column.only_beyond_exact_limit()) {
            ++out_.optimality.ends_beyond_exact_limit;
        }
        end(KernelStatus::kInexact, reason_of(f.caps.failed.first()));
    } else if (f.report != cert::SecondOrder::kUnverified) {
        end(KernelStatus::kOptimal, KernelReason::kNone);
    } else {
        const BasisReason before_search = out_.basis_reason;
        const bool searches = !started_ || layer_.factor().usable();
        const Work found = searches ? leave_point({f, y, z, unread}) : Work::kTerminal;
        if (found != Work::kTerminal) {
            out_.finished.reset();
            return found;
        }
        out_.basis_reason = before_search;
        end(KernelStatus::kInexact, KernelReason::kSecondOrderUnverified);
    }
    out_.basis_reason = unread;
    out_.row_multipliers.swap(y);
    out_.bound_multipliers.swap(z);
    out_.multiplier_state = MultiplierState::kTested;
    return Work::kEnd;
}

// Everything that can move without a loss of first order is taken together. In a factor of its own:
// where a pivot fails, the search goes on with that of the loop.
Solve::Work Solve::factorize_jointly(std::span<const cert::Standing> before, BasisReason &unread) {
    FinishedPoint &f = *out_.finished;
    cert::SecondOrderEvidence &e = f.evidence;
    e.convex = cert::convex_by_entries(p_.hessian());
    e.declared = p_.convex_declared;
    e.temporary_left = std::any_of(f.weakly_held.begin(), f.weakly_held.end(), [&](Index l) {
        return before[at(l)] == cert::Standing::kTemporary;
    });
    std::vector<Index> &labels = free_;
    labels = f.weakly_held;
    for (Index l = 0; l < total(); ++l) {
        const cert::Standing s = before[at(l)];
        if (s == cert::Standing::kSuperbasic) {
            labels.push_back(l);
        }
        e.columns_aside += s != cert::Standing::kBasic && s != cert::Standing::kSuperbasic &&
                                   !p_.fixed(l) && is_empty_column(l)
                               ? 1
                               : 0;
    }
    std::sort(labels.begin(), labels.end());
    const auto count = static_cast<Index>(labels.size());
    // Without the refactorization before an end the factors can be updated ones.
    if (!e.convex && !e.declared && count <= options_.superbasic_limit && !factors_are_updated()) {
        cert::ReducedFactor factor(count);
        LayerSolver solver(layer_, point(), superbasic_limit());
        const ReducedStart made =
            start_reduced_factor(columns(), p_.hessian(), labels, solver, factor, &two_.reuse,
                                 m_ > 0 ? estimated_condition(layer_.factor()) : 1.0);
        ++out_.reduced.judged_runs;
        out_.reduced.judged_columns += made.columns;
        out_.reduced.columns_formed += made.formed;
        const LayerOutcome &o = solver.outcome();
        if (o.event == LayerEvent::kStatus && o.repaired.empty() && !ends_every_solve(o.reason)) {
            unread = o.reason; // the tests have passed or failed without it
        } else if (const Work work = settle(solver); work == Work::kDone || work == Work::kEnd) {
            return work;
        }
        if (made.reason == ReducedReason::kNone) {
            e.joint_labels = count;
            e.joint_pivots = factor.size();
        }
    }
    f.report = cert::second_order(e);
    return Work::kGoOn;
}

bool Solve::is_empty_column(Index l) const {
    return !is_slack(l) && cert::empty_column(p_.hessian(), p_.cost,
                                              {p_.rows, p_.col_start, p_.row_index, p_.values}, l);
}

bool Solve::sides_hold(const cert::MultiplierErrorPass &pass) const {
    for (Index l = 0; l < total(); ++l) {
        if (state(l) != LabelState::kNonbasic || p_.fixed(l) || is_empty_column(l)) {
            continue;
        }
        double value = two_.multiplier[at(l)];
        if (!is_slack(l)) {
            value = tested_z_[at(l)];
        } else if (tested_y_[at(l - n_)] == 0.0) {
            return false;
        }
        const double size = side_[at(l)] == NonbasicSide::kLower ? value : -value;
        const double limit = std::max(0.0, stored_limit(l, Share::kWhole));
        if (!(cert::sub_dn(size, multiplier_error(pass, l)) > limit)) {
            return false;
        }
    }
    return true;
}

// kGoOn: the point can be judged. Otherwise the labels have changed, or the solve has ended.
Solve::Work Solve::read_second_order(std::span<const cert::Standing> before, BasisReason &unread) {
    FinishedPoint &f = *out_.finished;
    cert::SecondOrderEvidence e;
    e.convex = cert::convex_by_entries(p_.hessian());
    e.declared = p_.convex_declared;
    // First as if the solve with the basis had been exact: where the sides do not hold even then,
    // the basis is not read, which could repair it and send the solve on.
    e.weakly_active = !sides_hold(cert::multiplier_error_pass(
        0.0, 0.0, 1.0, cert::EvidenceClass::kIndicated, two_.longest_column));
    for (Index l = 0; l < total(); ++l) {
        const cert::Standing s = before[at(l)];
        if (s == cert::Standing::kBasic || s == cert::Standing::kSuperbasic || p_.fixed(l)) {
            continue;
        }
        const bool empty = is_empty_column(l);
        e.columns_aside += empty ? 1 : 0;
        e.temporary_left = e.temporary_left || (s == cert::Standing::kTemporary && !empty);
    }
    // What a call of the layer, or a series of solves, has left. kGoOn: the basis has the labels of
    // the point; without a solution `unread` says why.
    const auto look = [&](const LayerOutcome &o) {
        read_standing(now_);
        const bool same = std::equal(before.begin(), before.end(), now_.begin(), now_.end());
        if (o.event == LayerEvent::kStatus && same && !ends_every_solve(o.reason)) {
            unread = o.reason;
            return Work::kGoOn;
        }
        if (!absorb(o)) {
            return Work::kEnd;
        }
        return same && o.event != LayerEvent::kRepaired ? Work::kGoOn : Work::kDone;
    };
    // Every superbasic label, read from the states: also one that was released and has no place in
    // the factor of the loop.
    std::vector<Index> &free = free_;
    free.clear();
    for (Index l = 0; l < total(); ++l) {
        if (before[at(l)] == cert::Standing::kSuperbasic) {
            free.push_back(l);
        }
    }
#ifdef HVEN_TESTING
    if (testing::OptimalityPhaseSeam::on_free) {
        testing::OptimalityPhaseSeam::on_free(free);
    }
#endif
    const bool asked = !e.convex && !e.declared && !e.temporary_left;
    if (asked && !e.weakly_active && m_ > 0) {
        LayerOutcome o = layer_.certify(point(), superbasic_limit());
#ifdef HVEN_TESTING
        if (testing::OptimalityPhaseSeam::on_reading) {
            testing::OptimalityPhaseSeam::on_reading(o);
        }
#endif
        const Work work = look(o);
        if (work != Work::kGoOn) {
            return work;
        }
        e.weakly_active = !sides_hold(error_pass());
    }
    BasisSigma sigma{cert::EvidenceClass::kCertified, kInf};
    if (m_ > 0) {
        sigma = basis_sigma(layer_.factor());
        e.sigma_indicated = estimated_sigma(layer_.factor());
    } else {
        e.sigma_indicated = kInf;
    }
    e.basis = sigma.evidence;
    e.sigma_certified = sigma.evidence == cert::EvidenceClass::kCertified ? sigma.value : 0.0;
    // Without a superbasic label no direction keeps the working sides. With one the reduced Hessian
    // is formed here, for this point alone; nothing of the loop's matrix, factor or bound is read.
    // The class of the sigma behind it stays "indicated" until one of the two raises it.
    if (free.empty()) {
        e.reduced_positive_definite = unread == BasisReason::kNone;
        e.reduced_sigma_class = sigma.evidence;
        e.reduced_sigma = sigma.value;
    } else if (asked && unread == BasisReason::kNone) {
        // Without rows the layer is not started, and one that the caller keeps would answer for
        // the solve before.
        if (m_ > 0 && layer_.superbasics() != static_cast<Index>(free.size())) {
            raise(BasisReason::kLuContractViolation);
            return Work::kEnd;
        }
        LayerSolver solver(layer_, point(), superbasic_limit());
        const ReducedRun run =
            run_reduced_hessian(columns(), p_.hessian(), free, solver, &two_.reuse);
        out_.reduced.judged_runs += run.runs;
        out_.reduced.judged_columns += run.columns;
        count_columns(run);
        const Work work = look(solver.outcome());
        if (work != Work::kGoOn) {
            return work;
        }
        e.reduced_positive_definite = run.positive_definite && unread == BasisReason::kNone;
        e.reduced_sigma_class = run.sigma.evidence;
        e.reduced_sigma = run.sigma.value;
    }
    f.evidence = e;
    f.report = cert::second_order(e);
    return Work::kGoOn;
}

// After the multipliers and their state.
void Solve::report_holders() {
    out_.held_by.assign(at(n_), HeldBy::kNothing);
    std::vector<double> &lower = report_lower_;
    std::vector<double> &upper = report_upper_;
    lower = p_.bound_lower;
    upper = p_.bound_upper;
    for (const SnappedPair &s : p_.snapped) {
        if (!is_slack(s.label) && s.opened) {
            lower[at(s.label)] = p_.verifier_lower[at(s.label)];
            upper[at(s.label)] = p_.verifier_upper[at(s.label)];
        }
    }
    const bool signs = out_.multiplier_state == MultiplierState::kTested ||
                       out_.multiplier_state == MultiplierState::kUntested;
    for (Index j = 0; j < n_; ++j) {
        if (out_.labels.state[at(j)] != LabelState::kNonbasic) {
            continue;
        }
        const bool callers_lower = p_.lower[at(j)] == lower[at(j)];
        const bool callers_upper = p_.upper[at(j)] == upper[at(j)];
        bool at_lower = out_.labels.side[at(j)] == NonbasicSide::kLower;
        if (p_.fixed(j)) {
            const double z = signs ? out_.bound_multipliers[at(j)] : 0.0;
            at_lower = z != 0.0 ? z > 0.0 : callers_lower || !callers_upper;
        }
        out_.held_by[at(j)] = at_lower
                                  ? (callers_lower ? HeldBy::kLowerBound : HeldBy::kWindowLower)
                                  : (callers_upper ? HeldBy::kUpperBound : HeldBy::kWindowUpper);
    }
}

} // namespace hven::detail::kernel
