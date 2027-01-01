// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// finished_point.cpp -- detail/qp/kernel/finished_point.h: the end of a solve that has nothing left
// to release, what its result says about the point besides (solve.h), and the point 0 in its place.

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

// What the tests read. The rows are tested at the caller's sides. The multipliers belong to
// `row_lower` and `row_upper`, which are sides that phase 1 has not moved.
cert::TerminalPoint terminal_point(const KernelProblem &p, std::span<const double> row_lower,
                                   std::span<const double> row_upper, std::span<const double> x,
                                   std::span<const cert::Standing> standing,
                                   std::span<const double> price) {
    cert::TerminalPoint point;
    point.hessian = p.hessian();
    point.cost = p.cost;
    point.rows = {p.row_start,    p.col_index,    p.row_values,
                  p.caller_lower, p.caller_upper, p.exponent};
    point.columns = {p.rows, p.col_start, p.row_index, p.values};
    point.side_lower = row_lower;
    point.side_upper = row_upper;
    point.lower = std::span<const double>(p.lower).first(x.size());
    point.upper = std::span<const double>(p.upper).first(x.size());
    point.x = x;
    point.standing = standing;
    point.price = price;
    point.feasibility_tolerance = p.feasibility_tolerance;
    point.optimality_tolerance = p.optimality_tolerance;
    point.price_cap = p.price_cap;
    return point;
}

// What holds a nonbasic variable: `lower` and `upper` are its bounds without the window, and z is
// its multiplier, 0 without one that can be read.
HeldBy holder(const KernelProblem &p, Index j, NonbasicSide side, double lower, double upper,
              double z) {
    const bool callers_lower = p.lower[at(j)] == lower;
    const bool callers_upper = p.upper[at(j)] == upper;
    bool at_lower = side == NonbasicSide::kLower;
    if (p.fixed(j)) {
        at_lower = z != 0.0 ? z > 0.0 : callers_lower || !callers_upper;
    }
    return at_lower ? (callers_lower ? HeldBy::kLowerBound : HeldBy::kWindowLower)
                    : (callers_upper ? HeldBy::kUpperBound : HeldBy::kWindowUpper);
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
    // Not those of p_.lower and p_.upper, which phase 1 may have moved.
    const cert::ScaledRows sides = rows();
    cert::TerminalPoint point = terminal_point(p_, sides.lower, sides.upper, x_, before, pi_);
    point.form_model = options_.certify_second_order;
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
        if (f.caps.failed.first() == cert::Cap::kRows && !end_point_here().passed) {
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
    if (judging_cut_) {
        end(KernelStatus::kInexact, *judging_cut_);
    } else if (f.caps.outcome == cert::CapsOutcome::kFailed) {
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

// The superbasic labels and the weakly held ones are taken together. In a factor of its own: where
// a pivot fails, the search goes on with that of the loop.
Solve::Work Solve::factorize_jointly(std::span<const cert::Standing> before, BasisReason &unread) {
    FinishedPoint &f = *out_.finished;
    cert::SecondOrderEvidence &e = f.evidence;
    e.convex = cert::convex_by_entries(p_.hessian());
    e.declared = p_.convex_declared;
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
    judging_cut_.reset();
    // Without the refactorization before an end the factors can be updated ones.
    if (!e.convex && !e.declared && count <= options_.superbasic_limit && !factors_are_updated()) {
        LayerSolver solver(layer_, point(), superbasic_limit());
        const double condition = m_ > 0 ? estimated_condition(layer_.factor()) : 1.0;
        ++out_.reduced.judged_runs;
        ReducedDefinite whole;
        if (count > 0 && !(judging_cut_ = stop_cause())) {
            whole = reduced_definite_at_once(columns(), hessian_, labels, solver, &two_.reuse,
                                             condition, options_.threads);
        }
        out_.reduced.judged_columns += whole.columns;
        out_.reduced.columns_formed += whole.formed;
        ReducedReason reason = whole.reason;
        Index pivots = count;
        if (!judging_cut_ && reason == ReducedReason::kNone && !whole.definite) {
            if (count > 0) {
                judging_cut_ = stop_cause();
            }
            if (!judging_cut_) {
                cert::ReducedFactor factor(count);
                const ReducedStart made = start_reduced_factor(columns(), hessian_, labels, solver,
                                                               factor, &two_.reuse, condition);
                out_.reduced.judged_columns += made.columns;
                out_.reduced.columns_formed += made.formed;
                reason = made.reason;
                pivots = factor.size();
            }
        }
        const LayerOutcome &o = solver.outcome();
        if (o.event == LayerEvent::kStatus && o.repaired.empty() && !ends_every_solve(o.reason)) {
            unread = o.reason; // the tests have passed or failed without it
        } else if (const Work work = settle(solver); work == Work::kDone || work == Work::kEnd) {
            return work;
        }
        if (!judging_cut_ && reason == ReducedReason::kNone) {
            e.joint_labels = count;
            e.joint_pivots = pivots;
        }
    }
    f.report = judging_cut_ ? cert::SecondOrder::kUnverified : cert::second_order(e);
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
    }
    e.basis = sigma.evidence;
    e.sigma_certified = sigma.evidence == cert::EvidenceClass::kCertified ? sigma.value : 0.0;
    // Without a superbasic label no direction keeps the working sides. With one the reduced Hessian
    // is formed here, for this point alone; nothing of the loop's factor is read.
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
        if (stop_cause()) { // only the certificate reads here: its word stays
            return Work::kEnd;
        }
        LayerSolver solver(layer_, point(), superbasic_limit());
        const ReducedRun run = run_reduced_hessian(columns(), hessian_, free, solver, &two_.reuse);
        ReducedCounters &c = out_.reduced;
        c.judged_runs += run.runs;
        c.judged_columns += run.columns;
        c.columns_formed += run.formed;
        c.unit_columns += run.units.columns;
        c.unit_exponent_max = std::max(c.unit_exponent_max, run.units.exponent_max);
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
        const double z = signs ? out_.bound_multipliers[at(j)] : 0.0;
        out_.held_by[at(j)] = holder(p_, j, out_.labels.side[at(j)], lower[at(j)], upper[at(j)], z);
    }
}

// The point is moved, not solved for: what the solve has found of the reduced Hessian speaks of H
// and of the labels, and is used at 0 as far as the labels to ask are the same.
bool move_end_to_zero(const KernelInput &in, KernelResult &r) {
    if (r.status != KernelStatus::kOptimal || !r.finished || r.fall_since_left) {
        return false;
    }
    const ProblemReading reading = read_problem(in);
    const KernelProblem &p = reading.problem;
    if (reading.crossed >= 0 || !p.snapped.empty()) {
        return false;
    }
    std::vector<cert::Standing> standing;
    for (std::size_t l = 0; l < p.lower.size(); ++l) {
        const LabelState state = r.labels.state[l];
        const NonbasicSide side = r.labels.side[l];
        if (state == LabelState::kNonbasic &&
            (side == NonbasicSide::kLower ? p.lower : p.upper)[l] != 0.0) {
            return false;
        }
        standing.push_back(standing_of(state, side));
    }
    std::vector<double> x(at(p.cols), 0.0);
    std::vector<double> price = r.row_multipliers;
    for (std::size_t i = 0; i < price.size(); ++i) {
        price[i] = std::ldexp(price[i], -p.exponent[i]);
    }
    const std::span<const double> lower = p.lower;
    const std::span<const double> upper = p.upper;
    cert::TerminalPoint point =
        terminal_point(p, lower.subspan(x.size()), upper.subspan(x.size()), x, standing, price);
    point.form_model = r.finished->caps.objective.formed();
    FinishedPoint f = *r.finished;
    std::vector<double> y(price.size());
    std::vector<double> z(x.size());
    cert::CapsWork work;
    f.caps = cert::read_terminal_caps(point, y, z, work);
    if (!f.caps.passed()) {
        return false;
    }
    cert::weakly_held(point, y, z, work, f.weakly_held);
    // THE WEAK SIDES ARE READ AGAIN. The price of a held bound contains its part of H x, which is
    // gone at 0, and the limit of a price, also of one of a row, moves with the gradient. So a side
    // can be strong at the end of the solve and weak at 0. The factorization behind the word on the
    // second order was made over the weak labels of that end, without this one, and says nothing of
    // a direction that leaves it. Then 0 is refused, and the caller goes on as before: it solves
    // the problem a second time, from 0. A label that is weak no more does no harm: the matrix
    // without it is a part of the one that was found definite. A certificate was for the prices of
    // that end, and is none here.
    if (f.report == cert::SecondOrder::kIndicated || f.report == cert::SecondOrder::kCertified) {
        const std::vector<Index> &asked = r.finished->weakly_held;
        if (!std::includes(asked.begin(), asked.end(), f.weakly_held.begin(),
                           f.weakly_held.end())) {
            return false;
        }
        f.report = cert::SecondOrder::kIndicated;
    }
    for (Index j = 0; j < p.cols; ++j) {
        if (r.labels.state[at(j)] == LabelState::kNonbasic) {
            r.held_by[at(j)] = holder(p, j, r.labels.side[at(j)], p.bound_lower[at(j)],
                                      p.bound_upper[at(j)], z[at(j)]);
        }
    }
    const bool missed = f.caps.rows.violation_absolute > 0.0; // within the tolerance
    r.row_violation_abs = missed ? f.caps.rows.violation_absolute : 0.0;
    r.row_violation_row = missed ? static_cast<Index>(f.caps.rows.row) : -1;
    r.endpoint_passed = 1; // all rows are met within the tolerance, exactly
    r.shift.assign(r.shift.size(), 0.0);
    r.finished = std::move(f);
    r.x = std::move(x);
    r.row_multipliers = std::move(y);
    r.bound_multipliers = std::move(z);
    return true;
}

} // namespace hven::detail::kernel
