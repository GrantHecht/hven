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

bool is_proof(cert::SecondOrder report) {
    return report == cert::SecondOrder::kConvex || report == cert::SecondOrder::kCertifiedStrict;
}

// The statuses that no answer survives.
bool ends_every_solve(BasisReason reason) {
    return reason == BasisReason::kLuContractViolation || reason == BasisReason::kLuOutOfStorage ||
           reason == BasisReason::kLuInternalError;
}

} // namespace

std::vector<cert::Standing> Solve::standing() const {
    std::vector<cert::Standing> out(at(total()));
    for (Index l = 0; l < total(); ++l) {
        out[at(l)] = standing_of(state(l), side_[at(l)]);
    }
    return out;
}

// The caller's row sides, times the row's factor. Of the two for which they can differ from the
// kernel's, a pair that crosses, the kernel has found that the products are exact. Relies on the
// stored sides being the caller's, a crossed pair swapped.
void Solve::callers_scaled_sides(std::vector<double> &lower, std::vector<double> &upper) const {
    lower.assign(p_.lower.begin() + n_, p_.lower.end());
    upper.assign(p_.upper.begin() + n_, p_.upper.end());
    for (const SnappedPair &s : p_.snapped) {
        if (is_slack(s.label)) {
            const std::size_t i = at(s.label - n_);
            lower[i] = std::ldexp(p_.verifier_row_upper[i], p_.exponent[i]);
            upper[i] = std::ldexp(p_.verifier_row_lower[i], p_.exponent[i]);
        }
    }
}

// The four tests come first, and then only what can still change what is said of the second order:
// a reading of the basis can repair it, and a finished answer is not risked for nothing.
Solve::Work Solve::judge_finished_point() {
    const std::size_t n = at(n_);
    const std::vector<cert::Standing> before = standing();
    // This and the use of p_.lower and p_.upper below rely on the stored sides being the caller's,
    // a crossed pair swapped.
    std::vector<double> row_lower;
    std::vector<double> row_upper;
    callers_scaled_sides(row_lower, row_upper);

    cert::TerminalPoint point;
    point.hessian = p_.hessian();
    point.cost = p_.cost;
    point.rows = rows();
    point.rows.lower = row_lower;
    point.rows.upper = row_upper;
    point.columns = {p_.rows, p_.col_start, p_.row_index, p_.values};
    point.side_lower = std::span<const double>(p_.lower).subspan(n);
    point.side_upper = std::span<const double>(p_.upper).subspan(n);
    point.lower = std::span<const double>(p_.lower).first(n);
    point.upper = std::span<const double>(p_.upper).first(n);
    point.x = x_;
    point.standing = before;
    point.price = pi_;
    point.feasibility_tolerance = p_.feasibility_tolerance;
    point.dual_tolerance = threshold_;
    std::vector<double> y(at(m_));
    std::vector<double> z(n);
    FinishedPoint &f = out_.finished.emplace();
    f.caps = cert::read_terminal_caps(point, y, z);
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

    BasisReason unread = BasisReason::kNone;
    const Work read = read_second_order(before, unread);
    if (read != Work::kGoOn) {
        out_.finished.reset(); // these tests were of other labels
        return read;
    }
    if (f.caps.outcome == cert::CapsOutcome::kFailed) {
        end(KernelStatus::kInexact, reason_of(f.caps.failed.first()));
    } else if (is_proof(f.report) || f.report == cert::SecondOrder::kDeclared) {
        end(KernelStatus::kOptimal, KernelReason::kNone);
    } else {
        end(KernelStatus::kInexact, KernelReason::kSecondOrderUnverified);
    }
    out_.basis_reason = unread;
    out_.row_multipliers = std::move(y);
    out_.bound_multipliers = std::move(z);
    out_.multiplier_state = MultiplierState::kTested;
    return Work::kEnd;
}

// kGoOn: the point can be judged. Otherwise the labels have changed, or the solve has ended.
Solve::Work Solve::read_second_order(std::span<const cert::Standing> before, BasisReason &unread) {
    FinishedPoint &f = *out_.finished;
    cert::SecondOrderEvidence e;
    e.convex = cert::convex_by_entries(p_.hessian());
    e.declared = p_.convex_declared;
    e.weakly_active = f.caps.weakly_active;
    e.temporary_left = std::count(before.begin(), before.end(), cert::Standing::kTemporary) > 0;
    // What a call of the layer, or a series of solves, has left. kGoOn: the basis has the labels of
    // the point; without a solution `unread` says why.
    const auto look = [&](const LayerOutcome &o) {
        const std::vector<cert::Standing> now = standing();
        const bool same = std::equal(before.begin(), before.end(), now.begin(), now.end());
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
    std::vector<Index> free;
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
        const ReducedRun run = run_reduced_hessian(columns(), p_.hessian(), free, solver);
        out_.reduced.judged_runs += run.runs;
        out_.reduced.judged_columns += run.columns;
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
    std::vector<double> lower = p_.bound_lower;
    std::vector<double> upper = p_.bound_upper;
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
