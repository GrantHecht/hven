// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// second_order_release.cpp -- the end of a solve whose point passes the four tests while the second
// order is not verified: the search for a label along which the objective falls by its curvature,
// the step along it, and the end that is kept meanwhile (solve.h, detail/qp/kernel/
// finished_point.h, DescentSearch).
//
// A label is released here only with its step: that the curvature is negative, that the first side
// in the way is at a positive length and can be added, that the fall is above the tolerance and
// that the stored end point is lower are all read before anything changes. So a release never has
// to be taken back. It writes its line in the ledger like every other one, and with it the solve
// ends as it does without this search. As a rule a side is added too, and then a released temporary
// lowers the number of labels at no side or leaves it and lowers the objective; where the exchange
// is repaired, the line of the ledger is what pays. A column that is barred only after the step
// ends the solve.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include <hven/detail/core/finite_screen.h>
#include <hven/detail/qp/kernel/descent_certificate.h>
#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/kernel/kernel_arithmetic.h>
#include <hven/detail/qp/kernel/optimality_phase_seam.h> // nothing without HVEN_TESTING

#include "build_mode.h"
#include "solve.h"

namespace hven::detail::kernel {

namespace {

// The solves of all searches together: a part of the others, and an allowance for short solves. A
// choice, not derived.
constexpr double kSearchShare = 0.25;
constexpr double kSearchAllowance = 200.0;

// The last end of the solve is returned although an earlier one was kept: an answer, a proof that
// the objective has no lower limit, or a defect, which is never hidden.
bool stands_beside_a_kept_end(const KernelResult &r) {
    switch (r.reason) {
    case KernelReason::kUnbounded:
        return r.optimality.ray_exact == 1;
    case KernelReason::kFpEnvironmentUnsupported:
    case KernelReason::kBoxContractViolation:
        return true;
    case KernelReason::kBasis:
        return r.basis_reason == BasisReason::kLuContractViolation ||
               r.basis_reason == BasisReason::kLuInternalError;
    default:
        return r.status == KernelStatus::kOptimal;
    }
}

} // namespace

// First the temporaries, whose release takes no side away, then the weak sides. In each class from
// the label after the one that was asked last.
std::vector<Index> Solve::labels_to_ask(bool &skipped) const {
    std::vector<Index> held;
    std::vector<Index> sides;
    for (Index k = 1; k <= total(); ++k) {
        const Index l = (two_.asked_last + k) % total();
        const LabelState s = state(l);
        const bool temporary = s == LabelState::kTemporary;
        // Along an empty column no way leads down.
        if (p_.fixed(l) || is_empty_column(l) ||
            (!temporary && (s != LabelState::kNonbasic || !is_weak_side(l)))) {
            continue;
        }
        if (is_set_aside(l)) {
            skipped = true;
            continue;
        }
        (temporary ? held : sides).push_back(l);
    }
    held.insert(held.end(), sides.begin(), sides.end());
    return held;
}

// The multiplier of a side is 0 within its limit, or of the wrong sign and tolerated. The size
// alone is not asked for the right sign: beyond_tolerance() reads what the columns have DROPPED,
// and such a multiplier is not among it.
bool Solve::is_weak_side(Index l) const {
    const double d = two_.multiplier[at(l)];
    const bool wrong = side_[at(l)] == NonbasicSide::kLower ? d < 0.0 : d > 0.0;
    return std::abs(d) <= stored_limit(l, Share::kWhole) ||
           (wrong && !beyond_tolerance(l, d, Reach::kKept));
}

double Solve::stored_limit(Index l, Share share) const {
    if (options_.dual_rule == cert::DualRule::kOneScale) {
        return is_slack(l) ? std::ldexp(two_.tolerance, -p_.exponent[at(l - n_)]) : two_.tolerance;
    }
    return limit_of(l, Reach::kKept, share);
}

bool Solve::own_way(Index l, double &way, double &rate) const {
    const bool up = two_.direction[at(l)] > 0.0;
    if (!is_slack(l)) {
        rate = 1.0; // the entry is +1 or -1
        way = up ? cert::sub_up(p_.upper[at(l)], x_[at(l)])
                 : cert::sub_up(x_[at(l)], p_.lower[at(l)]);
        way = std::max(way, 0.0);
        return is_finite(way);
    }
    // The stored direction has another rate than the slack's entry, by rounding.
    const std::size_t i = at(l - n_);
    const cert::ScaledRows r = rows();
    std::vector<std::uint8_t> wanted(at(m_), 0);
    wanted[i] = 1;
    std::vector<double> target(at(m_), 0.0);
    std::vector<double> distance(at(m_));
    cert::exact_distances(r, d_, target, wanted, distance);
    rate = cert::pred(up ? -distance[i] : distance[i]);
    const double side = up ? r.upper[i] : r.lower[i];
    if (is_finite(side)) {
        target[i] = side;
        cert::exact_distances(r, x_, target, wanted, distance);
        way = cert::succ(up ? distance[i] : -distance[i]);
    } else { // to the end of its activity over the box
        way = 0.0;
        for (Index t = p_.row_start[i]; t < p_.row_start[i + 1]; ++t) {
            const std::size_t j = at(p_.col_index[at(t)]);
            const double a = p_.row_values[at(t)];
            if (a != 0.0) {
                const double room = (a > 0.0) == up ? cert::sub_up(p_.upper[j], x_[j])
                                                    : cert::sub_up(x_[j], p_.lower[j]);
                way = cert::add_up(way, cert::mul_up(std::abs(a), room));
            }
        }
    }
    if (!(rate > 0.0)) {
        return false;
    }
    way = cert::div_up(std::max(way, 0.0), rate);
    return is_finite(way);
}

Solve::Work Solve::leave_point(const FinishedEnd &e) {
    if (!options_.leave_points) {
        return Work::kTerminal;
    }
    bool skipped = false;
    const std::vector<Index> labels = labels_to_ask(skipped);
    if (labels.empty() && !skipped) {
        return Work::kTerminal;
    }
    DescentSearch &word = e.finished.search;
    word = DescentSearch::kStopped;
    DescentSearchCounters &c = out_.search;
    ++c.searches;
    if (two_.carried >= 0 || iterations_ >= out_.iteration_cap || two_.reduced.full()) {
        return Work::kTerminal;
    }
    // The labels of the factor follow the direction, and the released one can have to join them.
    if (const Work work = form_reduced(true); work != Work::kGoOn) {
        return work;
    }
    if (two_.reduced.size() > 0 && !(two_.reduced.stands() && two_.curvature.lambda.defined)) {
        return Work::kTerminal;
    }
    const auto solves = [this] { return layer_.factor().counters().solves; };
    const double others = static_cast<double>(solves() - solves_before_ - two_.search_solves);
    const double budget = kSearchShare * others + kSearchAllowance;
    const bool known = read_place();
    AskedLabels found;
    found.complete = !skipped;
    for (const Index l : labels) {
        if (static_cast<double>(two_.search_solves) >= budget) {
            found.complete = false;
            break;
        }
        two_.asked_last = l;
        ++c.labels;
        const Index before = solves();
        const Work work = ask_label(l, known, e, found);
        two_.search_solves += solves() - before;
        c.solves += solves() - before;
        if (work != Work::kTerminal) {
            return work;
        }
    }
    c.searches_blocked += found.blocked > 0 ? 1 : 0;
    c.searches_blocked_others += found.blocked > 0 && found.ways > found.blocked ? 1 : 0;
    word = found.seen          ? DescentSearch::kSeenNotMade
           : !found.complete   ? DescentSearch::kStopped
           : found.blocked > 0 ? DescentSearch::kBlockedAtZero
                               : DescentSearch::kNoneFound;
    return Work::kTerminal;
}

// Inward from a side. From a temporary downhill first and then the other way, because its slope is
// 0 only within a tolerance.
Solve::Work Solve::ask_label(Index l, bool known, const FinishedEnd &e, AskedLabels &found) {
    const bool held = state(l) == LabelState::kTemporary;
    const double rate = held ? (two_.multiplier[at(l)] > 0.0 ? -1.0 : 1.0)
                             : (side_[at(l)] == NonbasicSide::kLower ? 1.0 : -1.0);
    Work work = read_direction(l, rate);
    if (work == Work::kGoOn) {
        work = conjugate(l);
    }
    if (work != Work::kGoOn) {
        return work;
    }
    const cert::SymCsrView h = p_.hessian();
    double kappa_lo = 0.0;
    double longest = 0.0; // of the label's own ways and the steps to the first side
    double least_rate = 1.0;
    bool measured = true;   // every way of its own is known
    bool undecided = false; // the sign of the curvature stays open
    Index ways = 0;
    Index blocked = 0;
    for (int turn = 0; turn < (held ? 2 : 1); ++turn) {
        if (turn > 0) {
            for (double &v : two_.direction) {
                v = -v;
            }
        }
        std::copy_n(two_.direction.begin(), n_, d_.begin());
        cert::LineModel model{};
        if (cert::hessian_product_with_bound(h, d_, two_.product, two_.product_error)) {
            model =
                cert::bound_line_model(h, std::span<const double>(cost_).first(at(n_)),
                                       std::span<const double>(two_.gradient_error).first(at(n_)),
                                       d_, two_.product, two_.product_error);
            if (!(model.valid && (model.kappa_lo >= 0.0 || model.kappa_hi < 0.0))) {
                ++out_.optimality.exact_line_models;
                model = cert::exact_line_model(h, p_.cost, x_, d_);
            }
        }
        if (!model.valid) {
            found.complete = false;
            return Work::kTerminal;
        }
        kappa_lo = model.kappa_lo;
        if (kappa_lo >= 0.0) {
            return Work::kTerminal;
        }
        double way = kInf;
        double own_rate = 0.0;
        if (own_way(l, way, own_rate)) {
            least_rate = std::min(least_rate, own_rate);
        } else {
            measured = false;
        }
        longest = std::max(longest, way);
        if (model.kappa_hi >= 0.0) { // only the size can decide
            undecided = true;
            continue;
        }
        WayDown down;
        work = step_down(l, known, model, e, down);
        if (work != Work::kTerminal) {
            return work;
        }
        ++ways;
        blocked += down.blocked ? 1 : 0;
        longest = std::max(longest, down.length);
    }
    // THE WORD ASKS MORE THAN THE STEP: the lower end of the curvature, over the whole way that the
    // label has and not only up to the first side, against the smaller limit.
    const double most = cert::mul_up(cert::mul_up(0.5, -kappa_lo), longest);
    if (measured && most <= cert::mul_dn(stored_limit(l, Share::kAmongDropped), least_rate)) {
        return Work::kTerminal;
    }
    found.ways += ways;
    found.blocked += blocked;
    found.seen = found.seen || ways > blocked;
    found.complete = found.complete && measured && !undecided;
    return Work::kTerminal;
}

// All of it is read before anything changes. kTerminal: the step is not made.
Solve::Work Solve::step_down(Index q, bool known, cert::LineModel model, const FinishedEnd &e,
                             WayDown &way) {
    DescentSearchCounters &c = out_.search;
    read_rates();
    const DirectionNorm norm = direction_norm(std::span<const double>(rate_).first(at(n_)),
                                              std::span<const double>(rate_).subspan(at(n_)));
    if (!norm.finite) {
        ++c.no_descent;
        return Work::kTerminal;
    }
    OptimalityRatio ratio;
    for (bool again = false;; again = true) {
        two_.carried = q; // its own sides count too
        collect_optimality_sides();
        (void)two_.let_go();
        ratio = optimality_ratio(sides_, norm.value, two_.side_counts,
                                 two_.smallest_label ? SideOrder::kSmallestLabel
                                                     : SideOrder::kLargestRate);
        if (ratio.stopped) {
            break;
        }
        way.length = kInf;
        const Work work = go_without_side(q, model);
        if (work != Work::kAgain || two_.far.empty() || again) {
            return work;
        }
        // One of the sides passed over belongs to the direction, and counts from now on.
    }
    way.length = ratio.limit;
    const Index first = ratio.blocker >= 0 ? ratio.blocker : ratio.binding;
    if (first < 0) { // every quotient has overflowed
        ++c.no_descent;
        return Work::kTerminal;
    }
    const HardSide &side = sides_[at(first)];
    const Stop stop{side.label, sides_at_[at(first)]};
    const double alpha = ratio.blocker >= 0 ? ratio.step : optimality_step_to(side, ratio.limit);
    way.length = std::max(way.length, alpha);
    if (!(alpha > 0.0) || step_may_be_zero(side)) {
        way.blocked = true;
        ++c.blocked_at_zero;
        return Work::kTerminal;
    }
    if (!(cert::mul_dn(cert::mul_dn(0.5, -model.kappa_hi), alpha) >
          stored_limit(q, Share::kWhole))) {
        ++c.too_small;
        return Work::kTerminal;
    }
    std::array<cert::Snap, 1> snap{};
    std::size_t snaps = 0;
    if (!side.row) {
        snap[0] = {static_cast<cert::Index>(stop.label), bound(stop.label, stop.side)};
        snaps = 1;
    }
    std::copy_n(p_.lower.begin(), n_, box_lower_.begin());
    std::copy_n(p_.upper.begin(), n_, box_upper_.begin());
    const cert::SymCsrView h = p_.hessian();
    bool certified = false;
    bool falls_exactly = false;
    cert::StepChoice step{};
    for (const bool exact : {false, true}) {
        if (exact) {
            ++out_.optimality.exact_line_models;
            model = cert::exact_line_model(h, p_.cost, x_, d_);
        }
        step = cert::choose_step(model, alpha);
        if (step.kind != cert::StepKind::kToBlocker || !(step.alpha > 0.0) ||
            !form_step(step.alpha, std::span<const cert::Snap>(snap.data(), snaps))) {
            continue;
        }
        certified =
            cert::certify_descent(step.alpha, model, std::span<const double>(cost_).first(at(n_)),
                                  std::span<const double>(two_.gradient_error).first(at(n_)),
                                  two_.product, two_.product_error, deviation_, two_.largest_entry)
                .certified;
#ifdef HVEN_TESTING
        using Seam = testing::OptimalityPhaseSeam;
        certified = certified && !(Seam::refuses_descent && Seam::refuses_descent(exact));
#endif
        if (!certified && exact) {
            cert::ObjectiveChange change = cert::exact_change(h, p_.cost, x_, x_new_);
#ifdef HVEN_TESTING
            if (Seam::on_change) {
                Seam::on_change(change, stop.label);
            }
#endif
            certified = falls_exactly = change.valid && change.falls;
        }
        if (certified) {
            break;
        }
    }
    if (!certified || !end_point_of_step(x_new_).passed) {
        ++c.no_descent;
        return Work::kTerminal;
    }
    // Only so is a side added.
    if (stop.label != q && two_.reduced.position(stop.label) < 0) {
        two_.carried = q;
        EnteringChoice choice;
        const Work work = find_entering(stop.label, choice);
        (void)two_.let_go();
        if (work != Work::kGoOn) {
            return work;
        }
        if (choice.index < 0 || (ratio.blocker < 0 && !choice.sound)) {
            ++c.no_column;
            return Work::kTerminal;
        }
    }
    if (known && ledger_refuses(q)) {
        ++c.ledger_refused;
        return Work::kTerminal;
    }

    keep_end(e);
    trace(TraceKind::kEnter, q, two_.multiplier[at(q)]);
    const LabelState from = state(q);
    two_.newton = false;
    two_.undecided_steps = 0;
    two_.released = q;
    two_.released_from = from;
    two_.released_last = true; // no other label was left
    two_.last_of_iteration = q;
    ++two_.turn;
    two_.turned_run.released(q);
    write_release(q);
    if (!relabel(q, LabelState::kSuperbasic)) {
        return Work::kEnd;
    }
    two_.carried = q;
    ++out_.optimality.released;
    ++(from == LabelState::kNonbasic ? out_.optimality.released_sides
                                     : out_.optimality.released_held);
    ++(from == LabelState::kNonbasic ? c.released_sides : c.released_held);
    two_.moved = true;
    two_.aside = false;
    take_step();
    zero_run_ = 0;
    two_.ledger.count_step();
    two_.ledger.note_real_step();
    two_.smallest_label = false;
    ++out_.optimality.steps;
    out_.optimality.steps_exact_descent += falls_exactly ? 1 : 0;
    trace(TraceKind::kStep, stop.label, step.alpha);
    return add_side(stop, true);
}

// No side stops the direction. kEnd with kUnbounded: that is proved. kAgain: `two_.far` has sides
// that it does meet, or the factors are others. kTerminal: neither.
Solve::Work Solve::go_without_side(Index q, const cert::LineModel &model) {
    two_.newton = false;
    two_.slope_hi = model.gamma_hi;
    two_.curvature_hi = model.kappa_hi;
    const Work work = read_far_sides();
    const bool open = work == Work::kEnd && out_.reason == KernelReason::kSideOutOfReach;
    if (work != Work::kGoOn && !open) {
        return work;
    }
    if (!open) {
        const Index withheld = out_.optimality.unbounded_withheld;
        if (report_unbounded()) {
            if (relabel(q, LabelState::kSuperbasic)) { // the label whose direction it is
                end(KernelStatus::kNumericalError, KernelReason::kUnbounded);
            }
            return Work::kEnd;
        }
        out_.optimality.unbounded_withheld = withheld; // no end is withheld
    }
    ++out_.search.not_unbounded;
    return Work::kTerminal;
}

// ---- the kept end ----------------------------------------------------------------------------

// Only the objective is asked. A lower end with x'Hx < 0 is one that the caller may refuse, while
// it would have taken the kept one; but it is refused with its point, and to give the kept one back
// would undo a descent that is made.
bool Solve::replaces_the_kept_end() const {
    const cert::ObjectiveChange change = cert::exact_change(p_.hessian(), p_.cost, kept_->x, x_);
    return change.valid && change.falls;
}

void Solve::keep_end(const FinishedEnd &e) {
    if (kept_ && !replaces_the_kept_end()) {
        return;
    }
    ++(kept_ ? out_.search.kept_replaced : out_.search.kept);
    const std::span<const LabelState> labels = states();
    kept_ = KeptEnd{x_,
                    {labels.begin(), labels.end()},
                    side_,
                    shift_,
                    p_.lower,
                    p_.upper,
                    p_.delta_lower,
                    p_.delta_upper,
                    p_.snapped,
                    before_move_,
                    e.row_multipliers,
                    e.bound_multipliers,
                    e.finished,
                    e.unread};
}

void Solve::give_kept_end() {
    if (!kept_ || !guard_.holds()) {
        return;
    }
    const cert::ObjectiveChange since = cert::exact_change(p_.hessian(), p_.cost, kept_->x, x_);
    const auto stays_left = [&] {
        out_.fall_since_left = since.valid && since.falls ? -since.hi : 0.0;
        out_.left_end = KernelResult::LeftEnd{std::move(kept_->x),
                                              {std::move(kept_->state), std::move(kept_->side)},
                                              std::move(kept_->row_multipliers),
                                              std::move(kept_->bound_multipliers)};
        kept_.reset();
    };
    if (stands_beside_a_kept_end(out_)) {
        if (out_.status == KernelStatus::kOptimal) {
            const cert::ObjectiveChange change =
                cert::exact_change(p_.hessian(), p_.cost, x_, kept_->x);
            out_.search.optimal_above_kept = change.valid && change.falls ? 1 : 0;
        }
        stays_left();
        return;
    }
    if (out_.reason == KernelReason::kSecondOrderUnverified && out_.finished &&
        replaces_the_kept_end()) {
        ++out_.search.kept_replaced;
        stays_left();
        return;
    }
    out_.replaced = ReplacedEnd{out_.status, out_.reason, out_.basis_reason};
    x_ = std::move(kept_->x);
    side_ = std::move(kept_->side);
    shift_ = std::move(kept_->shift);
    p_.lower = std::move(kept_->lower);
    p_.upper = std::move(kept_->upper);
    p_.delta_lower = std::move(kept_->delta_lower);
    p_.delta_upper = std::move(kept_->delta_upper);
    p_.snapped = std::move(kept_->snapped);
    before_move_ = std::move(kept_->before_move);
    out_.labels.state = std::move(kept_->state);
    given_back_ = true;
    refresh_activity();
    out_.multipliers.clear(); // of a proof that is not returned
    out_.row_multipliers = std::move(kept_->row_multipliers);
    out_.bound_multipliers = std::move(kept_->bound_multipliers);
    out_.multiplier_state = MultiplierState::kTested;
    out_.finished = std::move(kept_->finished);
    out_.finished->search = DescentSearch::kGivenBack;
    end(KernelStatus::kInexact, KernelReason::kSecondOrderUnverified);
    out_.basis_reason = kept_->basis_reason;
}

} // namespace hven::detail::kernel
