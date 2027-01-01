// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// feasibility_kernel.cpp -- phase 0 and phase 1 of the QP kernel
// (detail/qp/kernel/feasibility_kernel.h). Compiled under the target's ordinary flags: it chooses
// labels and step lengths. Whatever a verdict or an exact comparison rests on is a function of a
// strict-FP unit (kernel_arithmetic.h, descent_certificate.h) or of the exact verifier.

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <span>
#include <stdexcept>
#include <utility>

#include <fmt/format.h>

#include <hven/detail/core/finite_screen.h>
#include <hven/detail/qp/kernel/descent_certificate.h>
#include <hven/detail/qp/kernel/farkas_margin.h>
#include <hven/detail/qp/kernel/farkas_verifier.h>
#include <hven/detail/qp/kernel/feasibility_kernel.h>
#include <hven/detail/qp/kernel/feasibility_kernel_seam.h> // nothing without HVEN_TESTING
#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/kernel/kernel_arithmetic.h>
#include <hven/detail/qp/kernel/optimality_phase.h>

#include "build_mode.h"
#include "solve.h"

#if defined(__GNUC__) || defined(__clang__)
#define HVEN_KERNEL_NOINLINE __attribute__((noinline))
#elif defined(_MSC_VER)
#define HVEN_KERNEL_NOINLINE __declspec(noinline)
#else
#define HVEN_KERNEL_NOINLINE
#endif

namespace hven::detail::kernel {

namespace {

constexpr double kInfeasibilityMargin = 10.0;
constexpr int kFinalCorrections = 2; // attempts where an end point fails its tests
constexpr Index kIterationFloor = 500;
constexpr Index kIterationsPerLabel = 5;

} // namespace

void Solve::emit(const TraceEvent &e) {
    {
        const cert::SolveFpGuard::Suspended callers_mode(guard_);
        options_.trace(e);
    }
    // Lost by the call, or before it: the guard remembers. The end of a solve tests once more.
    if (!finishing_) {
        check_mode();
    }
}

// ---- state changes ---------------------------------------------------------------------------

// Forms A x anew from the present x, each entry added up from the products of its row, rounded to
// nearest, in any order. cert::violation_bounds counts on that: its bound has one rounding for each
// entry of a row. Every change of x comes here. Activities that were carried along from step to
// step would gather the errors of all steps, and that bound would not hold for them.
void Solve::refresh_activity() {
    bool all_finite = true;
    for (Index i = 0; i < m_; ++i) {
        double sum = 0.0;
        for (Index t = p_.row_start[at(i)]; t < p_.row_start[at(i) + 1]; ++t) {
            sum = std::fma(p_.row_values[at(t)], x_[at(p_.col_index[at(t)])], sum);
        }
        activity_[at(i)] = sum;
        all_finite = all_finite && is_finite(sum);
    }
    // As NaN it would pass for a row that holds.
    if (!all_finite && !finishing_) {
        throw NonfiniteRow{};
    }
}

// The row works at its present activity.
void Solve::read_shift(Index row) {
    const double b = bound(n_ + row, side_[at(n_ + row)]);
    shift_[at(row)] = activity_[at(row)] - b;
    target_[at(row)] = b + shift_[at(row)];
    if (!is_finite(shift_[at(row)]) && !finishing_) {
        throw NonfiniteRow{};
    }
}

void Solve::read_shifts() {
    for (Index i = 0; i < m_; ++i) {
        if (started_ && working(i)) {
            read_shift(i);
        }
    }
}

#ifdef HVEN_TESTING
void Solve::move_by(const std::function<void(std::span<double>)> &hook) {
    if (hook) {
        hook(x_);
        refresh_activity();
        read_shifts();
    }
}
#endif

void Solve::find_violations(Index entering, Index leaving) {
    violated_.clear();
    std::fill(cost_.begin(), cost_.end(), 0.0);
    std::fill(beyond_.begin(), beyond_.end(), static_cast<signed char>(0));
    for (Index l = 0; l < total(); ++l) {
        const LabelState s = layer_.state(l);
        if (l != entering &&
            (l == leaving || (s != LabelState::kBasic && s != LabelState::kSuperbasic))) {
            continue;
        }
        for (const NonbasicSide side : {NonbasicSide::kLower, NonbasicSide::kUpper}) {
            if (!is_finite(bound(l, side))) {
                continue;
            }
            const double r = residual(l, side); // -infinity is inside
            if (!is_finite(r) && r > 0.0) {
                throw NonfiniteRow{};
            }
            const double tolerance =
                is_slack(l) ? expanded_tolerance(delta(l - n_, side), k_, length_) : 0.0;
            if (!(r <= tolerance)) {
                const bool below = side == NonbasicSide::kLower;
                violated_.push_back({l, side, r});
                beyond_[at(l)] = below ? -1 : 1;
                cost_[at(l)] = below ? -1.0 : 1.0;
                break;
            }
        }
    }
}

bool Solve::make_superbasic(Index l) {
#ifdef HVEN_TESTING
    using Seam = testing::FeasibilityKernelSeam;
    if (Seam::refuses_superbasic && Seam::refuses_superbasic(l)) {
        raise(BasisReason::kLuContractViolation);
        return false;
    }
#endif
    if (!layer_.to_superbasic(l)) {
        raise(BasisReason::kLuContractViolation);
        return false;
    }
    return true;
}

// A released slack that is not superbasic any more is an ordinary one: with equal sides it is
// fixed.
void Solve::refix_released() {
    std::erase_if(released_, [this](Index l) {
        const bool ordinary = layer_.state(l) != LabelState::kSuperbasic;
        if (ordinary) {
            layer_upper_[at(l)] = p_.upper[at(l)];
        }
        return ordinary;
    });
}

bool Solve::absorb(const LayerOutcome &o) {
    for (const basis::Repaired &r : o.repaired) {
        trace(TraceKind::kRepair, r.label, static_cast<double>(r.row));
    }
    const auto repaired = static_cast<Index>(o.repaired.size());
    if (two_.on) {
        out_.optimality.repaired_columns += repaired;
    } else {
        count_.repair_in_phase1 += iterations_ > 0 ? repaired : 0;
    }
    if (o.event != LayerEvent::kDone) {
        (void)two_.let_go(); // its direction is one of the old basis
        if (two_.on) {
            clear_reduced(); // and so is the matrix
            two_.start_reduced = true;
        }
    }
    if (repaired > 0) {
        two_.released = -1; // the labels are those of the repair
    }
    if (o.event == LayerEvent::kStatus) {
        end(o.reason);
        if (two_.on && o.reason == BasisReason::kRepairNsCap) {
            out_.status = KernelStatus::kSizeLimit;
        }
        return false;
    }
    return true;
}

// A satisfied side holds; a violated one does not limit the step.
void Solve::set_step_box() {
    for (Index j = 0; j < n_; ++j) {
        box_lower_[at(j)] = x_[at(j)] >= p_.lower[at(j)] ? p_.lower[at(j)] : -kInf;
        box_upper_[at(j)] = x_[at(j)] <= p_.upper[at(j)] ? p_.upper[at(j)] : kInf;
    }
}

bool Solve::form_step(double alpha, std::span<const cert::Snap> snaps) {
    return cert::rounded_step(x_, alpha, d_, box_lower_, box_upper_, snaps, x_new_);
}

void Solve::take_step() {
    two_.moves_of_x += x_ != x_new_ ? 1 : 0;
    x_.swap(x_new_);
    refresh_activity();
}

void Solve::exchange_vectors() noexcept {
    const auto exchange = [](auto mine, auto kept) {
        [&]<std::size_t... K>(std::index_sequence<K...>) {
            (recycle(std::get<K>(kept), std::get<K>(mine)), ...);
        }(std::make_index_sequence<std::tuple_size_v<decltype(mine)>>{});
    };
    exchange(all(), memory_.vectors.all());
    exchange(two_.all(), memory_.optimality.all());
    one_.ledger.exchange_storage(memory_.phase1);
    two_.ledger.exchange_storage(memory_.optimality.ledger);
    std::swap(two_.reduced, memory_.optimality.reduced);
    memory_.optimality.reduced.restart(0);
}

// ---- the start -------------------------------------------------------------------------------

bool Solve::set_start(const KernelStart &start) {
    std::vector<double> &given = given_;
    if (start.x.empty()) {
        given.assign(at(n_), 0.0);
    } else {
        given = start.x;
    }
    x_ = given;
    for (Index j = 0; j < n_; ++j) {
        if (!is_finite(x_[at(j)])) {
            x_[at(j)] = 0.0;
            ++count_.seed_nonfinite;
        }
        x_[at(j)] = inside(x_[at(j)], p_.lower[at(j)], p_.upper[at(j)]);
    }
    StartingLabels &labels = labels_;
    if (start.kind == StartKind::kCold) {
        cold_crash(p_.matrix(), p_.box(), x_, memory_.crash, labels);
    } else {
        labels = start.labels;
    }
    BasisReason failure = BasisReason::kNone;
    if (start.kind == StartKind::kSeeded) {
        // A side that does not exist, or that the trust region cut off, is not held.
        for (Index j = 0; j < n_; ++j) {
            const double held = labels.side[at(j)] == NonbasicSide::kLower ? p_.bound_lower[at(j)]
                                                                           : p_.bound_upper[at(j)];
            if (!is_finite(held) || held < p_.lower[at(j)] || held > p_.upper[at(j)]) {
                labels.state[at(j)] = LabelState::kSuperbasic;
            }
        }
        for (Index l = n_; l < total(); ++l) {
            if (!is_finite(bound(l, labels.side[at(l)]))) {
                labels.state[at(l)] = LabelState::kBasic;
            }
        }
        SeededCrash crash =
            seeded_crash(p_.matrix(), p_.box(), x_, labels, options_.basis, memory_.crash);
        count_.seed_crash_failed += crash.failed ? 1 : 0;
        failure = crash.reason;
        std::swap(labels, crash.labels);
        memory_.crash.labels = std::move(crash.labels);
    }
    chosen_ = labels.state;
    side_ = labels.side;
    target_.assign(at(m_), 0.0);
    (void)basis::fit_start_labels(p_.box(), {labels.state, side_, x_, target_});

    // Every row that works at the start works at its side itself.
    shift_.assign(at(m_), 0.0);
    for (Index i = 0; i < m_; ++i) {
        const double b = bound(n_ + i, side_[at(n_ + i)]);
        target_[at(i)] = is_finite(b) ? b : 0.0; // not finite: the slack is not nonbasic
    }
    activity_.assign(at(m_), 0.0);
    cost_.assign(at(total()), 0.0);
    beyond_.assign(at(total()), 0);
    rhs_.assign(at(m_), 0.0);
    row_side_.assign(at(m_), 0.0);
    row_mark_.assign(at(m_), 0);
    failed_.assign(at(m_), 0);
    pi_.assign(at(m_), 0.0);
    by_position_.assign(at(m_), 0.0);
    rate_.assign(at(total()), 0.0);
    d_.assign(at(n_), 0.0);
    x_new_.assign(at(n_), 0.0);
    box_lower_.assign(at(n_), 0.0);
    box_upper_.assign(at(n_), 0.0);
    clamped_.assign(at(n_), 0);
    out_.labels.state = labels.state;
    refresh_activity();
    for (Index j = 0; j < n_; ++j) {
        if (!(x_[at(j)] == given[at(j)])) {
            trace(TraceKind::kStartValue, j, x_[at(j)]);
        }
    }
    for (Index l = 0; l < total(); ++l) {
        if (labels.state[at(l)] != chosen_[at(l)]) {
            trace(TraceKind::kRelabel, l, static_cast<double>(labels.state[at(l)]));
        }
    }
    if (failure != BasisReason::kNone) {
        raise(failure);
        return false;
    }
    if (m_ == 0) { // the basis layer needs a row
        return true;
    }
    if (stopped()) {
        return false;
    }
    started_ = true;
    // The labels of an earlier solve only are compared with the layer's condition record.
    const basis::SeedOrigin origin =
        start.kind == StartKind::kWarm ? basis::SeedOrigin::kEarlierSolve : basis::SeedOrigin::kNew;
    return absorb(layer_.start(p_.matrix(), layer_box(), labels.state, point(),
                               basis::kNoSuperbasicLimit, origin));
}

// Puts the working rows on their targets: B d = target - A x, with one refinement. The step is
// taken in full, whatever the bounds of the basic variables.
bool Solve::phase0() {
    for (;;) {
        bool nothing = true;
        for (Index i = 0; i < m_; ++i) {
            rhs_[at(i)] = working(i) ? target_[at(i)] - activity_[at(i)] : 0.0;
            nothing = nothing && rhs_[at(i)] == 0.0;
        }
        if (nothing) {
            return true;
        }
        if (stopped()) {
            return false;
        }
        std::fill(d_.begin(), d_.end(), 0.0);
        bool repaired = false;
        for (int pass = 0; pass < 2 && !repaired; ++pass) {
            const LayerOutcome o = layer_.solve(point(), rhs_, by_position_);
            if (!absorb(o)) {
                return false;
            }
            repaired = o.event == LayerEvent::kRepaired;
            if (repaired) {
                continue;
            }
            // Read at once, by label: the next solve may reorder the positions. The right-hand
            // side becomes the residual.
            const std::span<const Index> labels = layer_.labels();
            for (std::size_t c = 0; c < labels.size(); ++c) {
                const Index l = labels[c];
                const double v = by_position_[c];
                if (is_slack(l)) {
                    rhs_[at(l - n_)] += v;
                    continue;
                }
                d_[at(l)] += v;
                for (Index t = p_.col_start[at(l)]; t < p_.col_start[at(l) + 1]; ++t) {
                    double &r = rhs_[at(p_.row_index[at(t)])];
                    r = std::fma(-p_.values[at(t)], v, r);
                }
            }
        }
        if (repaired) {
            continue; // another basis, and other working rows
        }
        for (Index j = 0; j < n_; ++j) {
            const bool basic = layer_.state(j) == LabelState::kBasic;
            box_lower_[at(j)] = basic ? -kInf : p_.lower[at(j)];
            box_upper_[at(j)] = basic ? kInf : p_.upper[at(j)];
        }
        if (!form_step(1.0, {})) {
            raise(BasisReason::kNonfiniteSolve);
            return false;
        }
        take_step();
        for (Index j = 0; j < n_; ++j) {
            const bool in_box = p_.lower[at(j)] <= x_[at(j)] && x_[at(j)] <= p_.upper[at(j)];
            count_.phase0_outside_box += in_box ? 0 : 1;
        }
        trace(TraceKind::kPhase0, -1, 1.0);
        return true;
    }
}

// ---- the resets ------------------------------------------------------------------------------

bool Solve::nontrivial_shift() const {
    const double t = p_.feasibility_tolerance;
    for (Index i = 0; i < m_; ++i) {
        if (!working(i)) {
            continue;
        }
        const double above = t < kTightTolerance
                                 ? std::min(kNontrivialShift, std::ldexp(t, p_.exponent[at(i)]))
                                 : kNontrivialShift;
        if (std::abs(shift_[at(i)]) > above) {
            return true;
        }
    }
    return false;
}

// Moves the working rows from their shifted sides back to the sides themselves, as far as the
// satisfied bounds of the basic variables allow, and starts a new sequence.
Solve::Next Solve::reset(ResetKind kind) {
    const bool sequence_end = kind == ResetKind::kSequenceEnd;
    ++(sequence_end ? count_.resets_a : count_.resets_b);
    trace(TraceKind::kReset, -1, sequence_end ? 0.0 : 1.0);
    while (nontrivial_shift()) {
        for (Index i = 0; i < m_; ++i) {
            rhs_[at(i)] = working(i) ? bound(n_ + i, side_[at(n_ + i)]) - activity_[at(i)] : 0.0;
        }
        const LayerOutcome o = layer_.solve(point(), rhs_, by_position_, superbasic_limit());
        if (!absorb(o)) {
            return Next::kEnd;
        }
        if (o.event == LayerEvent::kRepaired) {
            if (sequence_end) {
                continue; // the same move on the repaired basis
            }
            return Next::kNewIteration;
        }
        std::fill(d_.begin(), d_.end(), 0.0);
        const std::span<const Index> labels = layer_.labels();
        double theta = 1.0;
        for (std::size_t c = 0; c < labels.size(); ++c) {
            const Index j = labels[c];
            if (is_slack(j)) {
                continue;
            }
            const double v = by_position_[c];
            const double x = x_[at(j)];
            d_[at(j)] = v;
            if (v > 0.0 && x <= p_.upper[at(j)]) {
                theta = limit_correction(theta, p_.upper[at(j)] - x, v, delta_min_);
            } else if (v < 0.0 && x >= p_.lower[at(j)]) {
                theta = limit_correction(theta, x - p_.lower[at(j)], -v, delta_min_);
            }
        }
        if (theta < 1.0) {
            ++(theta > 0.0 ? count_.expand_reset_partial_cut : count_.expand_reset_partial_zero);
        }
        if (theta > 0.0) {
            set_step_box();
            if (!form_step(theta, {})) {
                raise(BasisReason::kNonfiniteSolve);
                return Next::kEnd;
            }
            take_step();
            if (x_ != x_new_) { // x_new_: the point before; equal only if every entry is
                one_.ledger.count_reset();
                two_.ledger.count_reset();
            }
            read_shifts();
            trace(TraceKind::kResetMove, -1, theta);
        }
        break;
    }
    k_ = 0;
    length_ += sequence_end ? kExpandLengthIncrement : 0;
    return Next::kGoOn;
}

// ---- pricing ---------------------------------------------------------------------------------

// Moving the label off its side, or a superbasic either way, lowers the sum of infeasibilities at a
// rate above the threshold.
bool Solve::improves(Index l, double d, double threshold) const {
    if (layer_.state(l) == LabelState::kSuperbasic) {
        return std::abs(d) > threshold;
    }
    return side_[at(l)] == NonbasicSide::kLower ? d < -threshold : d > threshold;
}

namespace {
// THE PRICING RULE, in this one place: whether label a is to enter before label b, given the sizes
// of their reduced costs. The largest first, ties to the smallest label. It must be a strict total
// order of the labels: that phase 1 ends when steps have length 0 rests on it.
constexpr bool enters_before(double size_a, Index a, double size_b, Index b) {
    return size_a > size_b || (size_a == size_b && a < b);
}
// The same as a heap order, the first to enter on top.
constexpr auto kWorse = [](const auto &a, const auto &b) {
    return enters_before(b.size, b.label, a.size, a.label);
};
} // namespace

bool Solve::collect_candidates(std::vector<Candidate> &candidates) {
    candidates.clear();
    within_ = {0.0, -1, 0.0};
    bool barred = false;
    for (Index l = 0; l < total(); ++l) {
        // Only a release makes a fixed label superbasic. Then it has a price.
        if (layer_.state(l) == LabelState::kBasic ||
            (p_.fixed(l) && layer_.state(l) != LabelState::kSuperbasic)) {
            continue;
        }
        double d = cost_[at(l)];
        if (is_slack(l)) {
            d += pi_[at(l - n_)];
        } else {
            for (Index t = p_.col_start[at(l)]; t < p_.col_start[at(l) + 1]; ++t) {
                d = std::fma(-p_.values[at(t)], pi_[at(p_.row_index[at(t)])], d);
            }
        }
        bool allowed = layer_.entry_allowed(l);
#ifdef HVEN_TESTING
        using Seam = testing::FeasibilityKernelSeam;
        allowed = allowed && !(Seam::bars && Seam::bars(l));
#endif
        if (!allowed) {
            barred = barred || improves(l, d, threshold_);
        } else if (improves(l, d, threshold_)) {
            candidates.push_back({std::abs(d), l, d > 0.0 ? -1.0 : 1.0});
        } else if (improves(l, d, 0.0) &&
                   (within_.label < 0 ||
                    enters_before(std::abs(d), l, within_.size, within_.label))) {
            within_ = {std::abs(d), l, d > 0.0 ? -1.0 : 1.0};
        }
    }
    return barred;
}

PlaceKey::Role Solve::side_role(Index l) const {
    return side_[at(l)] == NonbasicSide::kLower || p_.fixed(l) ? PlaceKey::Role::kAtLower
                                                               : PlaceKey::Role::kAtUpper;
}

// Formed anew each time, for the reason given at read_place(). The same working sides can stand
// with other superbasic labels, after a repair or an opening. What changes the costs of the phase
// or the sides that the value counts from belongs to the place too; each happens once at most. The
// value is that of another function after it, which is not compared with the milestone.
bool Solve::read_phase1_place() {
#ifdef HVEN_TESTING
    using Rule = testing::OptimalityPhaseSeam;
    if (Rule::ledger == Rule::Ledger::kOff) {
        return false;
    }
#endif
    const std::array<bool, 3> events{release_used_, count_.bounds_opened > 0, sides_moved_};
    if (one_.events != events) {
        one_.events = events;
        one_.ledger.drop_milestone();
    }
    if (!one_.ledger.reads()) {
        return false;
    }
    one_.place = {};
    const std::span<const LabelState> labels = states();
    for (Index l = 0; l < total(); ++l) {
        const LabelState s = labels[at(l)];
        if (s != LabelState::kBasic) {
            one_.place.add(l, s == LabelState::kNonbasic ? side_role(l) : PlaceKey::Role::kFree);
        }
    }
    for (std::size_t e = 0; e < events.size(); ++e) {
        if (events[e]) {
            one_.place.add(static_cast<std::int64_t>(e), PlaceKey::Role::kCount);
        }
    }
    one_.iteration = iterations_;
    const std::span<const double> lower = p_.lower;
    const std::span<const double> upper = p_.upper;
    const cert::ScaledRows present = rows_with(lower.subspan(at(n_)), upper.subspan(at(n_)));
    if (one_.weight.empty()) {
        one_.weight.resize(at(n_));
        cert::activity_error_weights(present, one_.weight);
    }
    one_.value = cert::violation_bounds(present, activity_, x_, lower.first(at(n_)),
                                        upper.first(at(n_)), one_.weight);
    one_.ledger.look(one_.value);
#ifdef HVEN_TESTING
    if (testing::FeasibilityKernelSeam::on_place) {
        testing::FeasibilityKernelSeam::on_place(one_.place, one_.value);
    }
    if (testing::FeasibilityKernelSeam::refuses) {
        return true;
    }
#endif
    return one_.ledger.knows(one_.place);
}

bool Solve::phase1_refuses(Index l) {
    bool refused = one_.ledger.refuses(one_.place, l, one_.value, one_.iteration);
#ifdef HVEN_TESTING
    using Seam = testing::FeasibilityKernelSeam;
    refused = refused || (Seam::refuses && Seam::refuses(l));
#endif
    out_.phase1_ledger.refused += refused ? 1 : 0;
#ifdef HVEN_TESTING
    using Rule = testing::OptimalityPhaseSeam;
    refused = refused && Rule::ledger != Rule::Ledger::kNoRefusal;
#endif
    return refused;
}

void Solve::write_phase1_release(Index l) {
#ifdef HVEN_TESTING
    using Rule = testing::OptimalityPhaseSeam;
    if (Rule::ledger == Rule::Ledger::kOff) {
        return;
    }
#endif
    if (!one_.ledger.reads()) {
        one_.ledger.pass();
        return;
    }
    if (!one_.ledger.write(one_.place, l, one_.value, one_.iteration)) {
        ++out_.phase1_ledger.unrecorded;
    }
#ifdef HVEN_TESTING
    if (Rule::ledger != Rule::Ledger::kNoRefusal && one_.ledger.counters().unpaid > 0) {
        throw std::logic_error("QP kernel: a label moved in phase 1 that the ledger refuses");
    }
#endif
}

Solve::Answer Solve::price() {
    if (violated_.empty()) {
        return Answer::kFeasible;
    }
    std::vector<Candidate> &candidates = candidates_;
    const bool been_here = read_phase1_place();
    const auto worse = [this](const Candidate &a, const Candidate &b) {
        return two_.smallest_label ? b.label < a.label : kWorse(a, b);
    };
    // The pass begins again whenever a solve refactorizes: the multipliers and all directions of a
    // pass come from one set of factors.
    for (;; ++count_.phase1_pricing_restarts, trace(TraceKind::kPricingRestart, -1, 0.0)) {
        const std::span<const Index> labels = layer_.labels();
        for (std::size_t c = 0; c < labels.size(); ++c) {
            by_position_[c] = cost_[at(labels[c])];
        }
        const LayerOutcome dual = layer_.solve_transpose(point(), by_position_, pi_);
        if (!absorb(dual)) {
            return Answer::kEnd;
        }
        if (dual.event == LayerEvent::kRepaired) {
            return Answer::kNewIteration;
        }
        if (dual.refactorized) {
            continue;
        }
#ifdef HVEN_TESTING
        if (testing::FeasibilityKernelSeam::on_multipliers) {
            testing::FeasibilityKernelSeam::on_multipliers(pi_, factors_are_updated());
        }
#endif

        const bool barred = collect_candidates(candidates);
        std::make_heap(candidates.begin(), candidates.end(), worse);
        one_.refused = false;
        Index solves = 0;
        bool restart = false;
        while (!candidates.empty() && !restart) {
            const Candidate q = candidates.front();
            std::pop_heap(candidates.begin(), candidates.end(), worse);
            candidates.pop_back();
            if (been_here && phase1_refuses(q.label)) {
                one_.refused = true;
                continue;
            }
            trace(TraceKind::kEnter, q.label, -q.direction * q.size);

            std::fill(rhs_.begin(), rhs_.end(), 0.0);
            if (is_slack(q.label)) {
                rhs_[at(q.label - n_)] = q.direction;
            } else {
                for (Index t = p_.col_start[at(q.label)]; t < p_.col_start[at(q.label) + 1]; ++t) {
                    rhs_[at(p_.row_index[at(t)])] = -q.direction * p_.values[at(t)];
                }
            }
            const LayerOutcome o = layer_.solve(point(), rhs_, by_position_);
            ++solves;
            ++count_.phase1_pricing_solves;
            count_.phase1_pricing_solves_max = std::max(count_.phase1_pricing_solves_max, solves);
            if (!absorb(o)) {
                return Answer::kEnd;
            }
            if (o.event == LayerEvent::kRepaired) {
                return Answer::kNewIteration;
            }
            Answer answer = Answer::kStepped;
            restart = o.refactorized;
            if (!restart && try_step(q.label, q.direction, answer)) {
                return answer;
            }
        }
        if (restart) {
            continue;
        }
        // Beside a refused label the barred one need not be the cause: the second chance comes
        // first.
        if (barred && !(one_.refused && !two_.second_chance_used)) {
            return Answer::kBarred;
        }
        // Every candidate was passed over, or there was none.
        passed_over_ = solves > 0 || one_.refused;
        count_.phase1_optimum_ineligible += passed_over_ ? 1 : 0;
        count_.phase1_optimum_subtol += !passed_over_ && within_.label >= 0 ? 1 : 0;
        return Answer::kOptimum;
    }
}

// The hard sides, the breakpoints and the slope along the direction in by_position_.
void Solve::collect_sides(Index q, double direction) {
    std::fill(rate_.begin(), rate_.end(), 0.0);
    std::fill(d_.begin(), d_.end(), 0.0);
    sides_.clear();
    sides_at_.clear();
    breakpoints_.clear();
    change_.clear();
    ignored_ = {};
    const std::span<const Index> labels = layer_.labels();
    norm_ = 1.0; // the entering variable moves at rate 1
    for (std::size_t c = 0; c < labels.size(); ++c) {
        const double r = by_position_[c];
        rate_[at(labels[c])] = r;
        norm_ = std::max(norm_, std::abs(r));
        if (!is_slack(labels[c])) {
            d_[at(labels[c])] = r;
        }
    }
    rate_[at(q)] = direction;
    if (!is_slack(q)) {
        d_[at(q)] = direction;
    }

    const auto add_side = [&](Index l) {
        const double r = rate_[at(l)];
        const NonbasicSide s = r > 0.0 ? NonbasicSide::kUpper : NonbasicSide::kLower;
        const bool moving_away = beyond_[at(l)] == (r > 0.0 ? 1 : -1);
        if (r == 0.0 || moving_away || !is_finite(bound(l, s))) {
            return;
        }
        const bool row = is_slack(l);
        if (!rate_counts(r, norm_, l == q)) {
            if (!row) {
                ++ignored_.bound;
            }
            return;
        }
        HardSide h{l, residual(l, s), std::abs(r), 0.0, 0.0, row};
        if (row) {
            const double full = delta(l - n_, s);
            h.tolerance = std::max(expanded_tolerance(full, k_, length_), h.residual);
            h.expansion = expansion(full, length_);
        }
        sides_.push_back(h);
        sides_at_.push_back(s);
    };
    for (const Index l : labels) {
        add_side(l);
    }
    add_side(q);

    for (const Violation &v : violated_) { // by increasing label
        const double r = rate_[at(v.label)];
        const double speed = std::abs(r);
        if (r == 0.0) {
            continue;
        }
        if (!rate_counts(r, norm_, false)) {
            ++ignored_.member; // whichever way it moves
            continue;
        }
        if ((r > 0.0) != (v.side == NonbasicSide::kLower)) {
            change_.push_back(speed); // away from the violated side
            continue;
        }
        const double step = v.residual / speed;
        if (!is_finite(step)) {
            continue;
        }
        breakpoints_.push_back({v.label, step, speed});
        change_.push_back(-speed);
    }
    slope_ = cert::phase1_slope(change_);
}

bool Solve::try_step(Index q, double direction, Answer &answer) {
    collect_sides(q, direction);
    const auto pass_over = [&](Index &counter) {
        ++counter;
        trace(TraceKind::kIneligible, q, slope_);
        return false;
    };
    if (!is_finite(slope_)) {
        return pass_over(count_.phase1_ineligible_nonfinite);
    }
    if (!(slope_ < -threshold_)) {
        return pass_over(count_.phase1_ineligible_slope);
    }
    const RatioTest hard = ratio_test(sides_, two_.smallest_label ? SideOrder::kSmallestLabel
                                                                  : SideOrder::kLargestRate);
    const BreakpointSearch sum = breakpoint_search(breakpoints_, slope_);
    Stop stop{};
    double alpha = 0.0;
    const bool side_stops = side_stops_first(hard, sum);
    if (side_stops) {
        stop = {sides_[at(hard.blocker)].label, sides_at_[at(hard.blocker)]};
        alpha = hard.step;
    } else if (sum.index >= 0) {
        const Index l = breakpoints_[at(sum.index)].label;
        stop = {l, beyond_[at(l)] < 0 ? NonbasicSide::kLower : NonbasicSide::kUpper};
        alpha = sum.step;
    } else {
        return pass_over(count_.phase1_ineligible_nonfinite);
    }

    set_step_box();
    std::array<cert::Snap, 1> snap{};
    std::size_t snaps = 0;
    if (!is_slack(stop.label)) {
        const double b = bound(stop.label, stop.side);
        (stop.side == NonbasicSide::kLower ? box_lower_ : box_upper_)[at(stop.label)] = b;
        snap[0] = {static_cast<cert::Index>(stop.label), b};
        snaps = 1;
    }
    if (!form_step(alpha, std::span<const cert::Snap>(snap.data(), snaps))) {
        return pass_over(count_.phase1_ineligible_refused);
    }
    count_.phase1_rt_ignored_bound += ignored_.bound;
    count_.phase1_rt_ignored_member += ignored_.member;
    const auto weak = [&](Index l) { // only basic labels move besides q
        return l != q && std::abs(rate_[at(l)]) < kWeakRate * norm_;
    };
    // The side that gave the limit limits this step only if a side ends it.
    const bool limited = side_stops && weak(sides_[at(hard.binding)].label);
    count_.phase1_weak_stop += weak(stop.label) || limited ? 1 : 0;
    // Here and not where it is tried: several labels can be tried in one iteration.
    write_phase1_release(q);
    if (side_stops ? !step_may_be_zero(sides_[at(hard.blocker)]) : alpha > 0.0) {
        one_.ledger.note_real_step();
        two_.smallest_label = false;
    }
    answer = commit_step(q, stop, alpha);
    return true;
}

// A clamp moved a coordinate off the line: the working rows it appears in take their present
// activity as their target, so that the next correction does not push against the bound.
void Solve::reread_clamped_shifts(Index q, Index clamped) {
    if (clamped == 0) {
        return;
    }
    std::vector<char> touched(at(m_), 0);
    for (Index j = 0; j < n_; ++j) {
        if (clamped_[at(j)] == 0) {
            continue;
        }
        ++(rate_counts(d_[at(j)], norm_, j == q) ? count_.phase1_rt_clamped_overshoot
                                                 : count_.phase1_rt_clamped_ignored);
        for (Index t = p_.col_start[at(j)]; t < p_.col_start[at(j) + 1]; ++t) {
            touched[at(p_.row_index[at(t)])] = 1;
        }
    }
    bool changed = false;
    for (Index i = 0; i < m_; ++i) {
        if (touched[at(i)] == 0 || !working(i) || n_ + i == q) {
            continue; // the row of an entering slack is leaving its side
        }
        read_shift(i);
        changed = true;
        trace(TraceKind::kShiftReread, n_ + i, shift_[at(i)]);
        count_.phase1_clamp_shift_over +=
            std::abs(shift_[at(i)]) > 0.99 * delta(i, side_[at(n_ + i)]) ? 1 : 0;
    }
    count_.phase1_clamp_rereads += changed ? 1 : 0;
}

Solve::Answer Solve::commit_step(Index q, const Stop &stop, double alpha) {
    // The caller's trace can end the solve, so it is called when point and labels agree again.
    holding_ = true;
    const Answer answer = make_step(q, stop, alpha);
    holding_ = false;
    const std::vector<TraceEvent> events = std::exchange(held_, {});
    for (const TraceEvent &e : events) {
        emit(e);
    }
    return answer;
}

// The point first, then the shifts a clamp changed, then the labels. The rows are read, and tested,
// at the new point before the exchange: if one overflows, the solve ends at that point, and only
// here is it known which labels fit it.
Solve::Answer Solve::make_step(Index q, const Stop &stop, double alpha) {
    assert(is_finite(bound(stop.label, stop.side)));
    Index clamped = cert::mark_clamped(x_, alpha, d_, x_new_, clamped_);
    if (!is_slack(stop.label) && clamped_[at(stop.label)] != 0) {
        clamped_[at(stop.label)] = 0; // it was snapped
        --clamped;
    }
    const bool was_superbasic = layer_.state(q) == LabelState::kSuperbasic;
    if (stop.label != q) {
        moved_entering_ = alpha > 0.0 ? q : -1;
    } else {
        side_[at(q)] = stop.side;
        if (was_superbasic && !layer_.to_nonbasic(q)) {
            raise(BasisReason::kLuContractViolation);
            return Answer::kEnd;
        }
    }
    take_step();
    trace(TraceKind::kStep, stop.label, alpha);
    zero_run_ = alpha == 0.0 ? zero_run_ + 1 : 0;
    count_.zero_steps += alpha == 0.0 ? 1 : 0;
    count_.zero_step_run_max = std::max(count_.zero_step_run_max, zero_run_);
    count_.phase1_superbasic_moves += was_superbasic ? 1 : 0;

    reread_clamped_shifts(q, clamped);
    side_[at(stop.label)] = stop.side;
    if (is_slack(stop.label)) {
        read_shift(stop.label - n_);
    }
    if (stop.label == q) {
        trace(TraceKind::kNonbasic, q, bound(q, stop.side));
        count_.phase1_superbasic_to_nonbasic += was_superbasic ? 1 : 0;
        return Answer::kStepped;
    }

    // The pivot of the exchange is the rate the ratio test read. Below this product the new basis
    // is read by a rank-revealing factorization.
    const double pivot = std::abs(rate_[at(stop.label)]);
    const bool band = pivot < kPivotTolerance * norm_;
    trace(TraceKind::kExchange, stop.label, pivot);
    find_violations(q, stop.label); // the layer reads the costs of the new basis at the new point
    moved_entering_ = -1;           // from here on the layer sees to it
    const LayerOutcome o = layer_.exchange({stop.label, q, band, alpha > 0.0}, point());
    count_.phase1_band_pivots += band ? 1 : 0;
    count_.phase1_band_pivots_repaired += band && !o.repaired.empty() ? 1 : 0;
    if (o.relabelled) {
        trace(TraceKind::kRelabel, q, static_cast<double>(layer_.state(q)));
    }
    if (!absorb(o)) {
        return Answer::kEnd;
    }
    return o.event == LayerEvent::kRepaired ? Answer::kNewIteration : Answer::kStepped;
}

// ---- the verdict -----------------------------------------------------------------------------

cert::CsrView Solve::WeightedRows::view(Index cols) const {
    cert::CsrView v;
    v.rows = static_cast<decltype(v.rows)>(weight.size());
    v.cols = static_cast<decltype(v.cols)>(cols);
    v.outer = outer.data();
    v.inner = inner.data();
    v.values = values.data();
    return v;
}

// Without a box and a margin. Refers to the rows given.
cert::FarkasInput Solve::farkas_input(const WeightedRows &equality,
                                      const WeightedRows &inequality) const {
    cert::FarkasInput in;
    in.ae = equality.view(n_);
    in.be = equality.side;
    in.y_e = equality.weight;
    in.ai = inequality.view(n_);
    in.bi = inequality.side;
    in.y_i = inequality.weight;
    in.infinite_bound = p_.infinite_bound; // a window can end beyond it, and has no side there
    return in;
}

// Whether the last certificate has a gap beyond the weighted tolerances and only lacked the second
// margin. For the report of an end without a verdict, so one reading in a solve.
bool Solve::limit_absent() const {
    if (!refused_) {
        return false;
    }
    cert::FarkasInput in = farkas_input(refused_->equality, refused_->inequality);
    in.lower = derived_->lower;
    in.upper = derived_->upper;
    in.margin = refused_->least;
    return cert::verify_farkas_exact(in).verdict == cert::FarkasVerdict::kCertified;
}

// Reads -pi, on the unscaled rows, as a proof that the rows cannot hold inside the box.
bool Solve::certify_infeasible() {
    refused_.reset(); // whatever this one ends with
    std::vector<double> y(at(m_));
    for (Index i = 0; i < m_; ++i) {
        y[at(i)] = std::ldexp(-pi_[at(i)], p_.exponent[at(i)]);
        if (!is_finite(y[at(i)])) {
            return false;
        }
    }
    constexpr Index kLargest = std::numeric_limits<int>::max();
    if (n_ > kLargest || m_ >= kLargest || static_cast<Index>(p_.values.size()) > kLargest) {
        return false; // the verifier's views hold ints
    }
    WeightedRows equality;
    WeightedRows inequality;
    std::vector<double> weighted_side(at(m_), 0.0);
    for (Index i = 0; i < m_; ++i) {
        const double lower = p_.verifier_row_lower[at(i)];
        const double upper = p_.verifier_row_upper[at(i)];
        const bool equal = lower == upper;
        const bool negated = !equal && y[at(i)] < 0.0; // the lower side, as -a'x <= -lower
        const double side = negated ? lower : upper;
        if (!is_finite(side)) {
            y[at(i)] = 0.0; // the sides that exist may prove it without this one
        }
        if (y[at(i)] == 0.0) {
            continue;
        }
        WeightedRows &to = equal ? equality : inequality;
        const std::size_t first = at(p_.row_start[at(i)]);
        const std::size_t count = at(p_.row_start[at(i) + 1]) - first;
        const std::size_t before = to.values.size();
        to.values.resize(before + count);
        const std::span<double> row(to.values.data() + before, count);
        cert::scale_by_power({p_.row_values.data() + first, count}, -p_.exponent[at(i)], row);
        for (std::size_t t = 0; t < count; ++t) {
            to.inner.push_back(static_cast<int>(p_.col_index[first + t]));
            row[t] = negated ? -row[t] : row[t];
        }
        to.outer.push_back(static_cast<int>(to.values.size()));
        to.side.push_back(negated ? -side : side);
        to.weight.push_back(negated ? -y[at(i)] : y[at(i)]);
        weighted_side[at(i)] = side;
    }
    cert::FarkasInput in = farkas_input(equality, inequality);
    in.lower = p_.verifier_lower;
    in.upper = p_.verifier_upper;
    // Infinite margins: then the verifier refuses.
    const auto margin_over_box = [&] {
        return cert::farkas_margin(rows(), y, weighted_side, in.lower, in.upper, in.infinite_bound,
                                   p_.feasibility_tolerance, kInfeasibilityMargin);
    };
    const auto read = [&](const cert::FarkasMargin &margin) {
        in.margin = options_.row_limit_margin ? margin.value() : margin.tolerance;
        const cert::FarkasReading r = cert::verify_farkas_exact(in);
        trace(TraceKind::kVerifier, -1, r.verdict == cert::FarkasVerdict::kCertified ? 1.0 : 0.0);
        return r;
    };
    cert::FarkasMargin margin = margin_over_box();
    cert::FarkasReading reading = read(margin);
    bool certified = reading.verdict == cert::FarkasVerdict::kCertified;
    if (!certified && options_.derive_sides &&
        reading.verdict == cert::FarkasVerdict::kNotCertified) {
        DerivedSideCounters &count = out_.derived_sides;
        const bool side_missing = reading.refusal == cert::FarkasRefusal::kAbsentSide;
        const bool limit_missing = !side_missing && options_.row_limit_margin && margin.open;
        count.side_missing += side_missing ? 1 : 0;
        count.limit_missing += limit_missing ? 1 : 0;
        if (side_missing || limit_missing) {
            check_mode(); // both functions on the derived sides compare numbers in it
            derive_sides();
            in.lower = derived_->lower;
            in.upper = derived_->upper;
            margin = margin_over_box();
            // Where no needed side was missing the gap is the same, and so is the first margin.
            if (side_missing || margin.is_limit()) {
                ++count.second_calls;
                reading = read(margin);
                certified = reading.verdict == cert::FarkasVerdict::kCertified;
                count.certified = certified ? 1 : 0;
                if (side_missing) {
                    check_mode();
                    open_variable_ = reading.refusal == cert::FarkasRefusal::kAbsentSide
                                         ? static_cast<Index>(reading.column)
                                         : cert::largest_derived_term(rows(), y, p_.verifier_lower,
                                                                      p_.verifier_upper, *derived_);
                }
            }
            if (!certified && margin.open && reading.refusal == cert::FarkasRefusal::kNone) {
                refused_ = Refused{std::move(equality), std::move(inequality), margin.least};
            }
        }
    }
    if (certified) {
        out_.multipliers = std::move(y);
        out_.proofs.limit_margin = options_.row_limit_margin && margin.is_limit() ? 1 : 0;
    }
    return certified;
}

// Once in a solve: neither the caller's rows nor the box of the certificates change in it.
void Solve::derive_sides() {
    if (derived_) {
        return;
    }
    derived_ =
        cert::derive_sides(rows(), p_.verifier_row_lower, p_.verifier_row_upper, p_.verifier_lower,
                           p_.verifier_upper, p_.infinite_bound, p_.feasibility_tolerance);
    out_.derived_sides.derived = 1;
    out_.derived_sides.sides = derived_->sides;
    out_.derived_sides.entries = derived_->entries_read;
    out_.derived_sides.blocks_used = derived_->blocks_used;
    out_.derived_sides.blocks_singular = derived_->blocks_singular;
    out_.derived_sides.blocks_skipped = derived_->blocks_skipped;
    out_.derived_sides.search_entries = derived_->search_entries;
    out_.derived_sides.search_stopped = derived_->search_stopped ? 1 : 0;
    for (Index j = 0; j < n_; ++j) {
        if (derived_->lower[at(j)] != p_.verifier_lower[at(j)]) {
            trace(TraceKind::kDerivedLower, j, derived_->lower[at(j)]);
        }
        if (derived_->upper[at(j)] != p_.verifier_upper[at(j)]) {
            trace(TraceKind::kDerivedUpper, j, derived_->upper[at(j)]);
        }
    }
}

Solve::Opening Solve::open_pairs() {
#ifdef HVEN_TESTING
    if (testing::FeasibilityKernelSeam::skips_opening &&
        testing::FeasibilityKernelSeam::skips_opening()) {
        return Opening::kNothing;
    }
#endif
    if (opening_tried_) {
        return Opening::kNothing;
    }
    opening_tried_ = true; // the ranges do not change later: what cannot be opened now never can
    const std::vector<double> delta_lower = p_.delta_lower;
    const std::vector<double> delta_upper = p_.delta_upper;
    const std::vector<Index> opened = open_snapped(p_);
    if (opened.empty()) {
        return Opening::kNothing;
    }
    if (p_.crossed_rows_as_two) {
        // A range ends at the side of the other direction, so what the test of an end leaves of the
        // tolerance counts from there. Only the opened rows change.
        std::vector<double> lower = p_.delta_lower;
        std::vector<double> upper = p_.delta_upper;
        limit_tolerances(lower, upper);
        for (const Index l : opened) {
            if (is_slack(l)) {
                p_.delta_lower[at(l - n_)] = lower[at(l - n_)];
                p_.delta_upper[at(l - n_)] = upper[at(l - n_)];
            }
        }
    }
    for (const Index l : opened) {
        layer_upper_[at(l)] = p_.upper[at(l)];
        // The saved labels are opened too, with the tolerances of the new sides.
        if (saved_ && saved_->state[at(l)] == LabelState::kNonbasic) {
            saved_->state[at(l)] = LabelState::kSuperbasic;
        }
        if (is_slack(l)) {
            const std::size_t i = at(l - n_);
            if (saved_) {
                saved_->delta_lower[i] = p_.delta_lower[i];
                saved_->delta_upper[i] = p_.delta_upper[i];
            }
            if (release_used_) { // what a release has lowered stays lowered
                p_.delta_lower[i] = std::min(p_.delta_lower[i], delta_lower[i]);
                p_.delta_upper[i] = std::min(p_.delta_upper[i], delta_upper[i]);
            }
        }
        if (layer_.state(l) == LabelState::kNonbasic) {
            if (!make_superbasic(l)) {
                return Opening::kEnd;
            }
            if (is_slack(l)) {
                shift_[at(l - n_)] = 0.0;
            }
        }
    }
    delta_min_ = p_.smallest_tolerance();
    count_.bounds_opened = static_cast<Index>(opened.size());
    for (const Index l : opened) {
        trace(TraceKind::kOpened, l, static_cast<double>(layer_.state(l)));
    }
    return Opening::kOpened;
}

// ---- the ends --------------------------------------------------------------------------------

// Rows and bounds against tolerances that grow with x, and the caller's rows against the absolute
// one.
void Solve::read_tests(std::span<const double> x) {
    end_point_ = end_point_at(x);
    row_test_ = read_rows(x, failed_);
    out_.end_row = end_point_.row;
    out_.end_residual = end_point_.residual;
    out_.end_tolerance = end_point_.tolerance;
    trace(TraceKind::kEndPoint, end_point_.row < 0 ? -1 : n_ + end_point_.row, end_point_.residual);
    trace(TraceKind::kRowTest, row_test_.row < 0 ? -1 : n_ + row_test_.row, row_test_.violation);
}

// No basic or superbasic label is violated. That says nothing about the working rows, whose shifts
// can be of any size after a clamp, and little about the others, whose tolerance grows with their
// sides: all rows and bounds are tested against the sides themselves. If that fails, x is
// corrected, and if that is not enough, phase 1 goes on once with tighter tolerances.
Solve::Next Solve::hand_over() {
    for (;;) {
#ifdef HVEN_TESTING
        move_by(testing::FeasibilityKernelSeam::on_end_point);
#endif
        read_tests(x_);
        if (m_ > 0 && !correct_rows()) {
            return Next::kEnd;
        }
        if (tests_passed()) {
            end_feasible();
            return Next::kEnd;
        }
        if (optimize_ && release_used_ && end_point_.passed) {
            end_feasible(); // good enough for the optimality phase, which does not call it feasible
            return Next::kEnd;
        }
        if (m_ == 0 || release_used_) {
            end(KernelStatus::kNumericalError, KernelReason::kFeasibilityUncertified);
            return Next::kEnd;
        }
        if (!release_rows()) {
            return Next::kEnd;
        }
        if (!violated_.empty()) {
            return Next::kNewIteration;
        }
        // Phase 1 has nothing to do at the new tolerances either: no iteration is spent on that.
    }
}

void Solve::end_feasible() {
    fix_released_slacks();
    end(KernelStatus::kFeasible, KernelReason::kNone);
}

// Up to two attempts for each time the tests fail; one that is not kept would only be repeated.
bool Solve::correct_rows() {
    for (int attempt = 0; attempt < kFinalCorrections && !tests_passed(); ++attempt) {
        ++count_.final_corrections;
        const Index worst = row_test_.row < 0 ? -1 : n_ + row_test_.row;
        const Correction done = correct_once();
        if (done == Correction::kEnd) {
            return false;
        }
        const bool kept = done == Correction::kKept;
        const bool repaired = kept && tests_passed();
        count_.final_corrections_repaired += repaired ? 1 : 0;
        trace(TraceKind::kCorrection, worst, repaired ? 2.0 : kept ? 1.0 : 0.0);
        if (!kept) {
            break;
        }
    }
    return true;
}

// Moves the basic variables so that the working rows are at their sides, not at their shifted ones:
// B d = side - A x on the stored rows. The step is made in full and put back into the box, and it
// is kept only if it brings the caller's rows closer to their limits and loses nothing else.
Solve::Correction Solve::correct_once() {
    for (Index i = 0; i < m_; ++i) {
        row_mark_[at(i)] = working(i) ? 1 : 0;
        row_side_[at(i)] = working(i) ? bound(n_ + i, side_[at(n_ + i)]) : 0.0;
    }
    cert::exact_distances(rows(), x_, row_side_, row_mark_, rhs_);
    if (!all_finite(rhs_)) {
        return Correction::kGivenUp;
    }
    // NOT YET AS IT SHOULD BE. A correction is to be given up where its solve fails the check: one
    // solve with the standing factors, at most one refinement, no refactorization, no repair and
    // no status. The layer has no such call, and does not say beforehand that it is going to react.
    // So a failed check still makes it refactorize here, and may end in a repair: the labels are
    // then others, x is what it was, and the correction is given up.
    const LayerOutcome o = layer_.solve(point(), rhs_, by_position_);
    if (!absorb(o)) {
        return Correction::kEnd;
    }
    if (o.event == LayerEvent::kRepaired) {
        return Correction::kGivenUp;
    }
    std::fill(d_.begin(), d_.end(), 0.0);
    const std::span<const Index> labels = layer_.labels();
    for (std::size_t c = 0; c < labels.size(); ++c) {
        if (!is_slack(labels[c])) {
            d_[at(labels[c])] = by_position_[c];
        }
    }
    std::copy_n(p_.lower.begin(), n_, box_lower_.begin());
    std::copy_n(p_.upper.begin(), n_, box_upper_.begin());
    if (!form_step(1.0, {})) {
        return Correction::kGivenUp;
    }
    const cert::RowTest rows_there = read_rows(x_new_, row_mark_);
    if (!cert::rows_improve(row_test_, rows_there) ||
        (end_point_.passed && !end_point_at(x_new_).passed)) {
        return Correction::kGivenUp;
    }
    take_step();
    read_shifts();
    read_tests(x_);
    return Correction::kKept;
}

// Tightens the tolerance of every row, not only of those that fail (another could fail next time),
// and lets the working rows that fail leave their sides. Phase 1 begins again from here: x, the
// basis and the other labels stay, and so do the length of the expanding sequence, the resets made
// and the iterations.
bool Solve::release_rows() {
    release_used_ = true;
    ++count_.rows_released;
    if (end_point_.passed) {
        Saved s{x_, {}, side_, shift_, p_.delta_lower, p_.delta_upper, before_move_.has_value()};
        s.state.reserve(at(total()));
        for (Index l = 0; l < total(); ++l) {
            s.state.push_back(layer_.state(l));
        }
        saved_ = std::move(s);
    }
    limit_tolerances(p_.delta_lower, p_.delta_upper);
    delta_min_ = p_.smallest_tolerance();
    Index freed = 0;
    for (Index i = 0; i < m_; ++i) {
        const Index l = n_ + i;
        if (failed_[at(i)] == 0 || !working(i)) {
            continue;
        }
        if (p_.fixed(l)) {
            layer_upper_[at(l)] = kInf;
            released_.push_back(l);
        }
        if (!make_superbasic(l)) {
            return false;
        }
        shift_[at(i)] = 0.0;
        ++freed;
    }
    k_ = 0;
    find_violations();
#ifdef HVEN_TESTING
    if (testing::FeasibilityKernelSeam::hides_after_release) {
        std::erase_if(violated_, [this](const Violation &v) {
            const bool hidden = testing::FeasibilityKernelSeam::hides_after_release(v.label);
            beyond_[at(v.label)] = hidden ? 0 : beyond_[at(v.label)];
            return hidden;
        });
    }
#endif
    for (Index i = 0; i < m_; ++i) {
        count_.released_rows_unseen += failed_[at(i)] != 0 && beyond_[at(n_ + i)] == 0 ? 1 : 0;
    }
    trace(TraceKind::kRelease, -1, static_cast<double>(freed));
    return true;
}

// Labels that are handed on hold no fixed superbasic: the slack goes to its side with its residual
// as the shift. Neither x nor the basis changes.
void Solve::fix_released_slacks() {
    if (!started_) {
        return;
    }
    refix_released();
    for (const Index l : released_) {
        if (!p_.fixed(l) || !layer_.to_nonbasic(l)) {
            continue; // opened since, so not fixed
        }
        side_[at(l)] = NonbasicSide::kLower;
        read_shift(l - n_);
        ++count_.released_slacks_fixed;
    }
    refix_released();
}

// Whether the solve ended, after a release, in a way that says no more than the saved point does.
bool Solve::return_due() const {
    if (!saved_) {
        return false;
    }
    switch (out_.reason) {
    case KernelReason::kPhase1Budget:
    case KernelReason::kInfeasibleUncertified:
        return true;
    case KernelReason::kFeasibilityUncertified:
        return !end_point_.passed; // otherwise the present point is as good
    case KernelReason::kBasis:
        return out_.basis_reason != BasisReason::kLuContractViolation &&
               out_.basis_reason != BasisReason::kLuInternalError &&
               out_.basis_reason != BasisReason::kLuOutOfStorage;
    default:
        return false;
    }
}

// Back to the saved point with its labels, shifts and tolerances. Status and reason stay, and so do
// all counts of the solve. An opening since then has been applied to what was saved.
void Solve::put_back() {
    ++count_.rows_unmet_kept;
    const auto barred = [this](Index l) {
#ifdef HVEN_TESTING
        using Seam = testing::FeasibilityKernelSeam;
        if (Seam::barred_at_return && Seam::barred_at_return(l)) {
            return true;
        }
#endif
        return !layer_.entry_allowed(l);
    };
    for (Index l = 0; l < total(); ++l) {
        if (saved_->state[at(l)] == LabelState::kBasic && barred(l)) {
            ++count_.rows_unmet_kept_barred;
            trace(TraceKind::kReturn, l, 0.0);
            return;
        }
    }
    const cert::EndPoint there = end_point_at(saved_->x);
    if (!there.passed) { // the sides can only have moved apart since
        ++count_.rows_unmet_kept_refused;
        trace(TraceKind::kReturn, -1, 0.0);
        return;
    }
    x_ = std::move(saved_->x);
    side_ = std::move(saved_->side);
    shift_ = std::move(saved_->shift);
    p_.delta_lower = std::move(saved_->delta_lower);
    p_.delta_upper = std::move(saved_->delta_upper);
    delta_min_ = p_.smallest_tolerance();
    moved_entering_ = -1;
    if (before_move_ && !saved_->sides_moved) {
        undo_move();
    }
    released_.clear();
    layer_upper_ = p_.upper;
    if (saved_->sides_moved) { // it can have freed the slack of a row with equal sides
        for (Index l = n_; l < total(); ++l) {
            if (p_.fixed(l) && saved_->state[at(l)] == LabelState::kSuperbasic) {
                layer_upper_[at(l)] = kInf;
                released_.push_back(l);
            }
        }
    }
    refresh_activity();
    for (Index i = 0; i < m_; ++i) {
        const double b = bound(n_ + i, side_[at(n_ + i)]);
        target_[at(i)] = is_finite(b) ? b + shift_[at(i)] : 0.0;
    }
    std::fill(cost_.begin(), cost_.end(), 0.0);
    ++count_.rows_unmet_kept_returned;
    trace(TraceKind::kReturn, -1, 1.0);
    const LayerOutcome o = layer_.start(p_.matrix(), layer_box(), saved_->state, point(),
                                        basis::kNoSuperbasicLimit, basis::SeedOrigin::kNew);
    if (!absorb(o)) {
        return;
    }
    read_tests(x_);
}

// Phase 1 is at its end, no proof was found, and nothing is left to open or to reset. A basic
// variable that is a rounding error outside its bound stays there: every step that would bring it
// back is blocked. So the point inside the bounds is tested as an end point like any other, once.
// Also if no variable is outside: a row can exceed the tolerance of phase 1 and still pass. There
// is neither a correction nor a release here, and if the answer is no, nothing has changed.
bool Solve::clamped_point_is_feasible() {
    ++count_.clamped_points;
    std::vector<cert::Snap> snaps;
    Index furthest = -1;
    double largest = 0.0;
    for (Index j = 0; j < n_; ++j) {
        const double v = inside(x_[at(j)], p_.lower[at(j)], p_.upper[at(j)]);
        if (v != x_[at(j)]) {
            snaps.push_back({static_cast<cert::Index>(j), v});
            const double move = std::abs(v - x_[at(j)]);
            if (furthest < 0 || move > largest) {
                furthest = j;
                largest = move;
            }
        }
    }
    trace(TraceKind::kClampedPoint, furthest, largest);
    std::fill(d_.begin(), d_.end(), 0.0);
    std::copy_n(p_.lower.begin(), n_, box_lower_.begin());
    std::copy_n(p_.upper.begin(), n_, box_upper_.begin());
    // The limit is on the rows, not on the variables: x may not be carried to a feasible point as
    // long as phase 1 can still look for one at the moved sides. Afterwards it is all that is left.
    // The answer rests on the tests and not on the limit.
    if (!form_step(1.0, snaps) ||
        (!sides_moved_ &&
         !cert::read_change(rows(), x_, x_new_, p_.feasibility_tolerance).allowed)) {
        ++count_.clamped_points_too_far;
        return false;
    }
    read_tests(x_new_);
    if (!tests_passed()) {
        ++(end_point_.passed ? count_.clamped_points_rows : count_.clamped_points_end_point);
        return false;
    }
    ++count_.clamped_points_feasible;
    count_.clamped_variables += static_cast<Index>(snaps.size());
    // No label changes: a basic variable that was moved is basic on its bound. The working rows
    // take their present activities as their targets.
    take_step();
    read_shifts();
    return true;
}

void Solve::end_without_verdict() {
    if (!passed_over_ && within_.label >= 0) {
        trace(TraceKind::kSubtolerance, within_.label, -within_.direction * within_.size);
    }
    // A column was taken out because the basic values overflowed: that may be all that went wrong.
    if (layer_.factor().counters().repair_nonfinite_removed > nonfinite_removed_) {
        raise(BasisReason::kNonfiniteSolve);
    } else {
        if (options_.derive_sides) {
            out_.derived_sides.refused_end = 1;
            out_.derived_sides.limit_absent = limit_absent() ? 1 : 0;
            out_.derived_sides.open_variable = open_variable_;
        }
        end(KernelStatus::kNumericalError, KernelReason::kInfeasibleUncertified);
    }
}

// After a step whose rows overflowed. The point is the new one, and the labels must fit it: while
// the exchange is not made they are the old ones, but an entering label has left its side.
bool Solve::fit_labels() {
    const Index q = std::exchange(moved_entering_, -1);
    return q < 0 || layer_.state(q) != LabelState::kNonbasic || layer_.to_superbasic(q);
}

// ---- the iteration ---------------------------------------------------------------------------

Solve::Next Solve::iterate() {
    find_violations(); // at the new k
    trace(TraceKind::kIteration, -1, static_cast<double>(violated_.size()));
    bool asked_again = false; // the factors were made anew, and nothing else has changed
    for (;;) { // a reset at a phase-1 optimum is followed by a fresh evaluation, with k = 0
        count_round();
        const Answer answer = price();
        out_.row_sides.withdrawn += asked_again && answer == Answer::kStepped ? 1 : 0;
        asked_again = false;
        switch (answer) {
        case Answer::kStepped:
        case Answer::kNewIteration:
            return Next::kNewIteration;
        case Answer::kEnd:
            return Next::kEnd;
        case Answer::kFeasible:
            return hand_over();
        case Answer::kBarred:
        case Answer::kOptimum:
            break;
        }
        // Also with a barred label: the proof does not need an optimum.
        if (certify_infeasible()) {
            end(KernelStatus::kInfeasible, KernelReason::kFarkasCertificate);
            return Next::kEnd;
        }
        if (answer == Answer::kBarred) {
            end(layer_.end_barred().reason);
            return Next::kEnd;
        }
        // Before the opening: with a label passed over this need not be an optimum.
        if (one_.refused && take_second_chance(one_.ledger)) {
            continue;
        }
        const Opening opening = open_pairs();
        if (opening != Opening::kNothing) {
            return opening == Opening::kOpened ? Next::kNewIteration : Next::kEnd;
        }
        if (count_.resets_b == kResetsAtOptimum || !nontrivial_shift()) {
            const Work fresh = freshen_optimum();
            if (fresh == Work::kAgain) {
                asked_again = true;
                continue;
            }
            if (fresh != Work::kGoOn) {
                count_.exit_answer_discarded += fresh == Work::kDone ? 1 : 0;
                return fresh == Work::kDone ? Next::kNewIteration : Next::kEnd;
            }
            if (clamped_point_is_feasible()) {
                end_feasible();
                return Next::kEnd;
            }
            const Move move = options_.move_row_sides ? move_row_sides() : Move::kNothing;
            if (move == Move::kMade) { // the same iteration, as after a reset
                find_violations();
                continue;
            }
            if (move == Move::kNothing) {
                end_without_verdict();
            }
            return Next::kEnd;
        }
        const Next next = reset(ResetKind::kOptimum);
        if (next != Next::kGoOn) {
            count_.exit_answer_discarded += next == Next::kNewIteration ? 1 : 0;
            return next;
        }
        ++count_.exit_tests_reevaluated;
        find_violations();
    }
}

// Not every round is an iteration, so the iteration limit does not end every circle. A test must
// not hang where one is not bounded by itself.
#ifdef HVEN_TESTING
void Solve::count_round() {
    if (++rounds_ > 4 * (iterations_ + total()) + 100) {
        throw std::logic_error(
            fmt::format("QP kernel: {} rounds in {} iterations", rounds_, iterations_));
    }
}
#endif

void Solve::solve(const KernelStart &start, Index cap) {
    if (!set_start(start)) {
        return;
    }
    if (m_ == 0) { // the box is all there is
        iterations_ = 1;
        (void)hand_over();
        return;
    }
    if (!phase0()) {
        return;
    }
#ifdef HVEN_TESTING
    move_by(testing::FeasibilityKernelSeam::after_phase0);
#endif
    phase1(cap);
}

void Solve::phase1(Index cap) {
    const Index budget = std::max<Index>(1, cap / 2);
    for (;;) {
        check_mode();
        refix_released();
        find_violations(); // the costs of the present labels at the present point
        // Before anything is solved with the factors. A repair costs no iteration: a reset that is
        // due then runs on the repaired basis.
        const LayerOutcome o = layer_.maintain(point());
        if (!absorb(o)) {
            return;
        }
        if (o.event == LayerEvent::kRepaired) {
            continue;
        }
        if (k_ == length_ && reset(ResetKind::kSequenceEnd) == Next::kEnd) {
            return;
        }
        if (stopped()) {
            return;
        }
        if (iterations_ == cap) {
            end(KernelStatus::kIterationLimit, KernelReason::kIterationCap);
            return;
        }
        if (phase1_iterations_ == budget) {
            end(KernelStatus::kIterationLimit, KernelReason::kPhase1Budget);
            return;
        }
        ++iterations_;
        ++phase1_iterations_;
        ++k_;
        if (iterate() == Next::kEnd) {
            return;
        }
    }
}

void Solve::run(const KernelStart &start, bool optimize) {
    optimize_ = optimize;
    Index inequalities = 0;
    for (Index i = 0; i < m_; ++i) {
        inequalities += p_.fixed(n_ + i) ? 0 : 1;
    }
    const Index derived =
        std::max(kIterationFloor, kIterationsPerLabel * (n_ + inequalities + p_.bounds));
    out_.iteration_cap = options_.max_iterations > 0 ? options_.max_iterations : derived;
    const auto run_to_end = [this](auto &&part) {
        try {
            part();
        } catch (const ModeLost &) {
            out_.finished.reset(); // a repair can have changed the labels it speaks of
            end(KernelStatus::kNumericalError, KernelReason::kFpEnvironmentUnsupported);
        } catch (const NonfiniteRow &) {
            raise(fit_labels() ? BasisReason::kNonfiniteSolve : BasisReason::kLuContractViolation);
        }
    };
    run_to_end([&] {
        solve(start, out_.iteration_cap);
        while (optimize_ && out_.status == KernelStatus::kFeasible &&
               optimality(out_.iteration_cap) == Next::kReentry) {
            phase1(out_.iteration_cap);
        }
    });
    if (options_.return_to_saved && return_due()) {
        run_to_end([&] {
            check_mode();
            put_back();
        });
    }
    give_kept_end();
    if (options_.certify_second_order) {
        certify_answer();
    }
    write_result();
}

// Of the caller, unscaled, crossed or not. No move of the row sides changes the stored ones; a pair
// that crosses is swapped in them unless it is read as two rows.
void Solve::callers_row_sides(std::vector<double> &lower, std::vector<double> &upper) const {
    lower = p_.verifier_row_lower;
    upper = p_.verifier_row_upper;
    for (const SnappedPair &s : p_.snapped) {
        if (is_slack(s.label) && !p_.crossed_rows_as_two) {
            std::swap(lower[at(s.label - n_)], upper[at(s.label - n_)]);
        }
    }
}

// The rows at the returned x. An end of the optimality phase that rests on its tests is read with
// the caller's sides, as they were read there. For every other end rows_beyond_tol is read as phase
// 1 reads its own: a pair that crosses has its middle on both sides then, unless it is read as two
// rows.
//
// Where the tests of the finished point have passed the caller's rows at this very x, they are not
// read again: the reading would be the same call. And cert::read_rows has no limit below the
// tolerance, so that no row fails it either.
void Solve::report_rows() {
    callers_row_sides(report_lower_, report_upper_);
    const cert::RowViolation v =
        cert::largest_violation(rows(), out_.x, report_lower_, report_upper_);
    out_.row_violation_abs = v.size;
    out_.row_violation_row = v.row;
    const bool callers = out_.finished || p_.crossed_rows_as_two;
    const bool met = rows_met_ && rows_met_at_ == out_.x;
    out_.rows_beyond_tol = met && callers
                               ? 0
                               : cert::read_rows(callers ? caller_rows() : rows(), out_.x,
                                                 p_.feasibility_tolerance, failed_)
                                     .failed;
    out_.endpoint_passed = end_point_at(out_.x).passed ? 1 : 0;
    judge_rows(met);
}

// The last look at the rows, always at the caller's sides, crossed or not: the x that is returned
// can be another one than was tested, and phase 1 has read the rows with a limit that grows with x.
// No word survives a side that is missed by more than the tolerance. `met`: that look has been
// taken at this x, and all rows were met.
void Solve::judge_rows(bool met) {
    cert::RowsMet found;
    found.test.passed = met;
    if (!met) {
        found = cert::rows_within_tolerance(caller_rows(), out_.x, p_.feasibility_tolerance);
    }
    if (!found.test.passed && out_.status == KernelStatus::kFeasible) {
        end(KernelStatus::kNumericalError, KernelReason::kFeasibilityUncertified);
    } else if (!found.test.passed && out_.status == KernelStatus::kOptimal) {
        end(KernelStatus::kInexact, KernelReason::kRowFeasibility);
    }
    const bool phase_1_alone = !optimize_ && out_.reason == KernelReason::kFeasibilityUncertified;
    if (out_.status != KernelStatus::kFeasible && out_.status != KernelStatus::kOptimal &&
        out_.status != KernelStatus::kInexact && !phase_1_alone) {
        return;
    }
    if (found.test.passed) {
        const bool off_side = out_.reason == KernelReason::kComplementarity &&
                              out_.finished->caps.by_column.off_side_by_rounding;
        out_.within_rounding_only = off_side ? 1 : 0;
    } else {
        out_.within_rounding_only = found.beyond_rounding == 0 ? 1 : -1;
    }
}

void Solve::write_result() {
    finishing_ = true;
    holding_ = false; // a step that did not get to its end
    for (const TraceEvent &e : std::exchange(held_, {})) {
        emit(e);
    }
    out_.iterations = iterations_;
    out_.expand_step = k_;
    out_.expand_length = length_;
    bool moved = false;
    for (Index j = 0; j < n_; ++j) {
        const double v = inside(x_[at(j)], p_.lower[at(j)], p_.upper[at(j)]);
        if (v != x_[at(j)]) {
            x_[at(j)] = v;
            moved = true;
            trace(TraceKind::kFinalClamp, j, v);
        }
    }
    if (moved) {
        refresh_activity();
    }
    for (Index l = 0; l < total(); ++l) {
        if (started_ && !given_back_) {
            out_.labels.state[at(l)] = layer_.state(l);
        }
        out_.superbasics += out_.labels.state[at(l)] == LabelState::kSuperbasic ? 1 : 0;
    }
    for (Index i = 0; i < m_; ++i) {
        if (!started_ || out_.labels.state[at(n_ + i)] != LabelState::kNonbasic) {
            shift_[at(i)] = 0.0;
        } else if (moved) {
            read_shift(i);
        }
    }
    return_to_caller_sides();
    for (SnappedPair &s : p_.snapped) {
        if (s.opened) {
            const bool row = is_slack(s.label);
            const Index i = s.label - n_;
            s.value = row ? std::ldexp(activity_[at(i)], -p_.exponent[at(i)]) : x_[at(s.label)];
            // The caller's sides, crossed.
            const double a = row ? p_.verifier_row_lower[at(i)] : p_.verifier_lower[at(s.label)];
            const double b = row ? p_.verifier_row_upper[at(i)] : p_.verifier_upper[at(s.label)];
            s.above_upper = s.value - std::min(a, b);
            s.below_lower = std::max(a, b) - s.value;
        }
    }
    out_.snapped = p_.snapped;
    out_.x.swap(x_);
    out_.labels.side.swap(side_);
    out_.shift.swap(shift_);
    out_.tolerance_lower = p_.delta_lower;
    out_.tolerance_upper = p_.delta_upper;
    if (out_.multipliers.empty()) {
        out_.multipliers.assign(at(m_), 0.0);
    }
    report_reduced();
    report_ledger();
    report_multipliers();
    if (out_.reason == KernelReason::kFarkasCertificate) {
        out_.multiplier_state = MultiplierState::kProof;
    }
    report_holders();
    out_.layer = layer_.counters();
    out_.factor = layer_.factor().counters();
    // Everything a verdict rests on lies between two tests of the mode. This is the one after the
    // last event of the trace; the look at the rows below can still take a verdict back, under a
    // guard of its own.
    if (!guard_.holds() && out_.status != KernelStatus::kNumericalError) {
        end(KernelStatus::kNumericalError, KernelReason::kFpEnvironmentUnsupported);
        out_.multipliers.assign(at(m_), 0.0);
        out_.row_multipliers.assign(at(m_), 0.0);
        out_.bound_multipliers.assign(at(n_), 0.0);
        out_.multiplier_state = MultiplierState::kZeroed;
        out_.finished.reset();
        report_holders();
    }
    count_move();
    if (guard_.holds()) {
        report_rows();
    }
}

namespace {

void recycle_vectors(KernelResult &to, KernelResult &from) noexcept {
    const auto keep = [&](auto... member) { (recycle(to.*member, from.*member), ...); };
    using R = KernelResult;
    keep(&R::x, &R::shift, &R::tolerance_lower, &R::tolerance_upper, &R::multipliers,
         &R::row_multipliers, &R::bound_multipliers, &R::held_by, &R::snapped,
         &R::trust_region_pins);
    recycle(to.labels.state, from.labels.state);
    recycle(to.labels.side, from.labels.side);
}

// All of it runs in the mode `guard` has set, and is kept out of line for that.
HVEN_KERNEL_NOINLINE KernelResult solve_guarded(const KernelInput &in, const KernelStart &start,
                                                const KernelOptions &options,
                                                basis::BasisLayer &layer,
                                                KernelWorkspace::Impl &work,
                                                cert::SolveFpGuard &guard, bool optimize) {
    if (options.max_iterations < 0) {
        throw std::invalid_argument(
            fmt::format("QP kernel: the iteration limit is {}", options.max_iterations));
    }
    if (options.superbasic_limit < 0) {
        throw std::invalid_argument(
            fmt::format("QP kernel: the limit of superbasics is {}", options.superbasic_limit));
    }
    ProblemReading &reading = work.reading;
    read_problem(in, options.crossed_rows_as_two, reading, work.buffers);
    KernelProblem &p = reading.problem;
    const Index n = in.a.cols;
    const Index m = in.a.rows;
    if ((!start.x.empty() && start.x.size() != at(n)) ||
        (start.kind != StartKind::kCold &&
         (start.labels.state.size() != at(n + m) || start.labels.side.size() != at(n + m)))) {
        throw std::invalid_argument(fmt::format("QP kernel: a start with {} values, {} states and "
                                                "{} sides for {} variables and {} rows",
                                                start.x.size(), start.labels.state.size(),
                                                start.labels.side.size(), n, m));
    }
    if (start.kind == StartKind::kWarm) {
        const auto basic = static_cast<Index>(
            std::count(start.labels.state.begin(), start.labels.state.end(), LabelState::kBasic));
        if (basic > m) {
            throw std::invalid_argument(
                fmt::format("QP kernel: a warm start with {} basic labels for {} rows", basic, m));
        }
    }

    // The input is valid. The caller's start is the point of an end before the solve begins.
    KernelResult out;
    recycle_vectors(out, work.result);
    if (start.x.empty()) {
        out.x.assign(at(n), 0.0);
    } else {
        out.x = start.x;
    }
    out.multipliers.assign(at(m), 0.0);
    out.row_multipliers.assign(at(m), 0.0);
    out.bound_multipliers.assign(at(n), 0.0);
    out.held_by.assign(at(n), HeldBy::kNothing);
    if (!guard.holds()) { // whatever the reading said about crossed bounds
        out.reason = KernelReason::kFpEnvironmentUnsupported;
        return out;
    }
    out.snapped = p.snapped;
    out.counters.bounds_snapped = static_cast<Index>(p.snapped.size());
    if (reading.crossed >= 0) {
        out.status = KernelStatus::kInfeasible;
        out.reason = KernelReason::kCrossedBounds;
        out.label = reading.crossed;
        return out;
    }
    out.trust_region_pins = p.trust_region_pins;
    out.counters.rows_scale_clamped = p.rows_off_scale;
    if (!reading.box_ordered || !reading.scaling_exact) { // defects
        for (Index j = 0; j < n; ++j) {
            const double v = is_finite(out.x[at(j)]) ? out.x[at(j)] : 0.0;
            out.x[at(j)] = inside(v, p.lower[at(j)], p.upper[at(j)]);
        }
        if (!reading.box_ordered) {
            out.reason = KernelReason::kBoxContractViolation;
        } else {
            out.reason = KernelReason::kBasis;
            out.basis_reason = layer.end_solve(BasisReason::kLuContractViolation).reason;
            out.factor = layer.factor().counters();
        }
        return out;
    }
    out.multipliers.clear();
    Solve(p, options, out, layer, guard, work).run(start, optimize);
    return out;
}

HVEN_KERNEL_NOINLINE KernelResult solve_with_own_layer(const KernelInput &in,
                                                       const KernelStart &start,
                                                       const KernelOptions &options,
                                                       cert::SolveFpGuard &guard, bool optimize) {
    basis::BasisLayer layer(options.basis);
    KernelWorkspace work;
    return solve_guarded(in, start, options, layer, work.impl(), guard, optimize);
}

} // namespace

KernelWorkspace::KernelWorkspace() : impl_(std::make_unique<Impl>()) {}
KernelWorkspace::~KernelWorkspace() = default;
KernelWorkspace::KernelWorkspace(KernelWorkspace &&) noexcept = default;
KernelWorkspace &KernelWorkspace::operator=(KernelWorkspace &&) noexcept = default;
void KernelWorkspace::take_back(KernelResult &&result) noexcept {
    recycle_vectors(impl_->result, result);
}

std::string_view to_string(KernelReason reason) {
    switch (reason) {
    case KernelReason::kNone:
        return "none";
    case KernelReason::kCrossedBounds:
        return "crossed_bounds";
    case KernelReason::kFarkasCertificate:
        return "farkas_certificate";
    case KernelReason::kIterationCap:
        return "iteration_cap";
    case KernelReason::kPhase1Budget:
        return "phase1_budget";
    case KernelReason::kStopRequested:
        return "stop_requested";
    case KernelReason::kInfeasibleUncertified:
        return "infeasible_uncertified";
    case KernelReason::kFeasibilityUncertified:
        return "feasibility_uncertified";
    case KernelReason::kFpEnvironmentUnsupported:
        return "fp_environment_unsupported";
    case KernelReason::kBoxContractViolation:
        return "box_contract_violation";
    case KernelReason::kBasis:
        return "basis";
    case KernelReason::kUnbounded:
        return "unbounded";
    case KernelReason::kSuperbasicLimit:
        return "superbasic_limit";
    case KernelReason::kRowFeasibility:
        return "row_feasibility";
    case KernelReason::kMultiplierSign:
        return "multiplier_sign";
    case KernelReason::kStationarity:
        return "stationarity";
    case KernelReason::kComplementarity:
        return "complementarity";
    case KernelReason::kSecondOrderUnverified:
        return "second_order_unverified";
    case KernelReason::kTerminalUntested:
        return "terminal_untested";
    case KernelReason::kTimeLimit:
        return "time_limit";
    case KernelReason::kUnboundedUncertified:
        return "unbounded_uncertified";
    }
    return "none";
}

KernelResult find_feasible_point(const KernelInput &in, const KernelStart &start,
                                 const KernelOptions &options) {
    cert::SolveFpGuard guard; // first, and no arithmetic here
    return solve_with_own_layer(in, start, options, guard, false);
}

KernelResult find_feasible_point(const KernelInput &in, const KernelStart &start,
                                 const KernelOptions &options, basis::BasisLayer &layer) {
    cert::SolveFpGuard guard;
    KernelWorkspace work;
    return solve_guarded(in, start, options, layer, work.impl(), guard, false);
}

KernelResult minimize(const KernelInput &in, const KernelStart &start,
                      const KernelOptions &options) {
    cert::SolveFpGuard guard; // first, and no arithmetic here
    return solve_with_own_layer(in, start, options, guard, true);
}

KernelResult minimize(const KernelInput &in, const KernelStart &start, const KernelOptions &options,
                      basis::BasisLayer &layer) {
    cert::SolveFpGuard guard;
    KernelWorkspace work;
    return solve_guarded(in, start, options, layer, work.impl(), guard, true);
}

KernelResult minimize(const KernelInput &in, const KernelStart &start, const KernelOptions &options,
                      basis::BasisLayer &layer, KernelWorkspace &workspace) {
    cert::SolveFpGuard guard;
    return solve_guarded(in, start, options, layer, workspace.impl(), guard, true);
}

} // namespace hven::detail::kernel

#ifdef HVEN_TESTING
namespace hven::detail::testing {
thread_local decltype(FeasibilityKernelSeam::after_phase0) FeasibilityKernelSeam::after_phase0{};
thread_local decltype(FeasibilityKernelSeam::on_end_point) FeasibilityKernelSeam::on_end_point{};
thread_local decltype(FeasibilityKernelSeam::refuses_superbasic)
    FeasibilityKernelSeam::refuses_superbasic{};
thread_local decltype(FeasibilityKernelSeam::hides_after_release)
    FeasibilityKernelSeam::hides_after_release{};
thread_local decltype(FeasibilityKernelSeam::barred_at_return)
    FeasibilityKernelSeam::barred_at_return{};
thread_local decltype(FeasibilityKernelSeam::on_multipliers)
    FeasibilityKernelSeam::on_multipliers{};
thread_local decltype(FeasibilityKernelSeam::skips_opening) FeasibilityKernelSeam::skips_opening{};
thread_local decltype(FeasibilityKernelSeam::refuses) FeasibilityKernelSeam::refuses{};
thread_local decltype(FeasibilityKernelSeam::bars) FeasibilityKernelSeam::bars{};
thread_local decltype(FeasibilityKernelSeam::on_place) FeasibilityKernelSeam::on_place{};
} // namespace hven::detail::testing
#endif
