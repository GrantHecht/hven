// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// basis_layer.cpp -- the QP kernel's basis layer (detail/qp/kernel/basis_layer.h): partition,
// guarded transitions, the reactions to a column exchange, repair and the choice of a starting
// basis. Compiled under the target's ordinary flags: it forms one product with A and otherwise
// moves labels.

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>

#include <fmt/format.h>

#include <hven/detail/core/finite_screen.h>
#include <hven/detail/qp/kernel/basis_layer.h>

namespace hven::detail::basis {

namespace {

constexpr int kBarredAt = 2;
// A starting basis is chosen anew when its condition reading exceeds this multiple of the last
// recorded one, which tightens at every start that did not need it.
constexpr double kRebaseGrowth = 10.0;
constexpr double kRebaseTightening = 0.9;

std::size_t at(Index i) { return static_cast<std::size_t>(i); }

// A kernel defect: stops a Debug build; a Release build goes on to report it as a status.
void contract_violation() {
    assert(false && "basis layer: a transition the partition does not allow");
}

void check_box(const LabelBox &box, Index total, const char *where) {
    if (static_cast<Index>(box.lower.size()) != total ||
        static_cast<Index>(box.upper.size()) != total) {
        throw std::invalid_argument(fmt::format("{}: {} lower and {} upper bounds for {} labels",
                                                where, box.lower.size(), box.upper.size(), total));
    }
    for (Index l = 0; l < total; ++l) {
        const double lo = box.lower[at(l)];
        const double up = box.upper[at(l)];
        if (!(lo <= up) || (lo == up && !is_finite(lo))) {
            throw std::invalid_argument(
                fmt::format("{}: label {} has lower {} and upper {}", where, l, lo, up));
        }
    }
}

// The state a label has at the start of a solve: a fixed one is nonbasic, except that the slack of
// an equality row may be basic; there are no temporaries; a label without a finite side is not
// nonbasic.
LabelState fitted(LabelState s, bool slack, double lo, double up) {
    if (lo == up) {
        return slack && s == LabelState::kBasic ? s : LabelState::kNonbasic;
    }
    if (s == LabelState::kTemporary ||
        (s == LabelState::kNonbasic && !is_finite(lo) && !is_finite(up))) {
        return LabelState::kSuperbasic;
    }
    return s;
}

} // namespace

SeedChanges fit_start_labels(const LabelBox &box, const StartLabels &s) {
    const Index n = static_cast<Index>(s.x.size());
    const Index total = n + static_cast<Index>(s.slack_target.size());
    check_box(box, total, "fit_start_labels");
    if (static_cast<Index>(s.state.size()) != total || static_cast<Index>(s.side.size()) != total) {
        throw std::invalid_argument(
            fmt::format("fit_start_labels: {} states and {} sides for {} labels", s.state.size(),
                        s.side.size(), total));
    }
    SeedChanges changes;
    for (Index l = 0; l < total; ++l) {
        const bool slack = l >= n;
        const double lo = box.lower[at(l)];
        const double up = box.upper[at(l)];
        const LabelState before = s.state[at(l)];
        const LabelState now = fitted(before, slack, lo, up);
        s.state[at(l)] = now;
        changes.relabelled += now != before ? 1 : 0;
        if (now == LabelState::kNonbasic) {
            NonbasicSide &side = s.side[at(l)];
            const bool other =
                !is_finite(side == NonbasicSide::kLower ? lo : up); // then the other one is finite
            if (other) {
                side = side == NonbasicSide::kLower ? NonbasicSide::kUpper : NonbasicSide::kLower;
                ++changes.moved;
            }
            const double bound = side == NonbasicSide::kLower ? lo : up;
            if (!slack) {
                s.x[at(l)] = bound;
            } else if (other || now != before) {
                s.slack_target[at(l - n)] = bound;
            }
        } else if (before == LabelState::kNonbasic && !slack && !is_finite(s.x[at(l)])) {
            s.x[at(l)] = 0.0;
        }
    }
    return changes;
}

struct BasisLayer::Impl {
    explicit Impl(const BasisOptions &o) : Impl(o, BasisFactor(o)) {}
    // `f` is new or has been started anew with the same options.
    Impl(const BasisOptions &o, BasisFactor &&f) noexcept
        : factor(std::move(f)), repair_tolerance{o.tol.singularity, 1e-8, 1e-5} {}

    BasisFactor factor;
    std::array<double, 3> repair_tolerance; // rounds 1 to 3
    MatrixView a;
    LabelBox box;
    std::vector<LabelState> state; // by label
    std::vector<std::uint8_t> removals;
    Index n_superbasic = 0;
    std::optional<double> kappa_last; // condition_record()
    bool certifying = false;          // certify_bounds()
    LayerCounters count;
    std::vector<double> rhs;

    // Members only to keep their storage: each is written before it is read.
    struct Work {
        std::vector<double> activity; // form_rhs()
        std::vector<Index> slacks;    // start()
        std::vector<Index> basic;
        std::vector<Index> before; // tracked()
        std::vector<Index> old_position;

        // Where asserts are on, and in the seam tests, a value that was left shows itself.
        void spoil() {
#if defined(HVEN_TESTING) || !defined(NDEBUG)
            std::fill(activity.begin(), activity.end(), std::numeric_limits<double>::quiet_NaN());
            for (std::vector<Index> *v : {&slacks, &basic, &before, &old_position}) {
                std::fill(v->begin(), v->end(), std::numeric_limits<Index>::min() / 16);
            }
#endif
        }
    } tmp;

    // The storage of the vectors of `from`, which is not to be used any more.
    void take_storage(Impl &from) noexcept {
        from.state.clear();
        from.removals.clear();
        from.rhs.clear();
        state.swap(from.state);
        removals.swap(from.removals);
        rhs.swap(from.rhs);
        tmp = std::move(from.tmp);
    }

    [[nodiscard]] Index labels_total() const { return a.rows + a.cols; }
    [[nodiscard]] bool is_slack(Index l) const { return l >= a.cols; }
    [[nodiscard]] bool valid(Index l) const { return l >= 0 && l < labels_total(); }
    [[nodiscard]] bool fixed(Index l) const { return box.lower[at(l)] == box.upper[at(l)]; }
    [[nodiscard]] bool has_side(Index l) const {
        return is_finite(box.lower[at(l)]) || is_finite(box.upper[at(l)]);
    }
    [[nodiscard]] bool barred(Index l) const { return removals[at(l)] >= kBarredAt; }

    // The one place a label changes state.
    void set_state(Index l, LabelState to) {
        n_superbasic += (to == LabelState::kSuperbasic ? 1 : 0) -
                        (state[at(l)] == LabelState::kSuperbasic ? 1 : 0);
        state[at(l)] = to;
    }

    // ---- the recomputation's data ----------------------------------------------------------

    // rhs := -N x_N. A nonbasic slack is its target; any other slack outside the basis is its
    // row's activity at x. False if it is not finite.
    bool form_rhs(const KernelPoint &p) {
        rhs.assign(at(a.rows), 0.0);
        std::vector<double> &activity = tmp.activity;
        activity.assign(at(a.rows), 0.0);
        for (Index j = 0; j < a.cols; ++j) {
            const double xj = p.x[at(j)];
            const bool basic = state[at(j)] == LabelState::kBasic;
            if (xj == 0.0) {
                continue;
            }
            for (Index t = a.col_start[at(j)]; t < a.col_start[at(j) + 1]; ++t) {
                const double v = a.values[at(t)] * xj;
                activity[at(a.row_index[at(t)])] += v;
                if (!basic) {
                    rhs[at(a.row_index[at(t)])] -= v;
                }
            }
        }
        bool ok = true;
        for (Index i = 0; i < a.rows; ++i) {
            switch (state[at(a.cols + i)]) {
            case LabelState::kNonbasic:
                rhs[at(i)] += p.slack_target[at(i)];
                break;
            case LabelState::kSuperbasic:
            case LabelState::kTemporary:
                rhs[at(i)] += activity[at(i)];
                break;
            case LabelState::kBasic:
                break;
            }
            ok = ok && is_finite(rhs[at(i)]);
        }
        return ok;
    }

    [[nodiscard]] Recomputation data(const KernelPoint &p) const { return {rhs, p.cost}; }

    void check_point(const KernelPoint &p) const { check_point(a, p); }
    static void check_point(const MatrixView &a, const KernelPoint &p) {
        if (static_cast<Index>(p.x.size()) != a.cols ||
            static_cast<Index>(p.slack_target.size()) != a.rows ||
            static_cast<Index>(p.cost.size()) != a.rows + a.cols) {
            throw std::invalid_argument(
                fmt::format("BasisLayer: the point has {} structurals, {} slack targets and {} "
                            "costs for a {} x {} matrix",
                            p.x.size(), p.slack_target.size(), p.cost.size(), a.rows, a.cols));
        }
    }

    // ---- events ----------------------------------------------------------------------------

    static void end(LayerOutcome &out, BasisReason reason) {
        out.event = LayerEvent::kStatus;
        out.reason = reason;
    }

    void refuse(LayerOutcome &out) {
        contract_violation();
        end(out, factor.end(BasisReason::kLuContractViolation, true).reason);
    }

    // Forms the right-hand side and runs `read`; a right-hand side that overflows is an overflow
    // of a solve a decision needs.
    template <class F> BasisOutcome with_rhs(const KernelPoint &p, F &&read) {
        if (!form_rhs(p)) {
            return factor.end(BasisReason::kNonfiniteSolve, false);
        }
        return read(data(p));
    }

    // Whether the columns and rows that a repair names can be exchanged: each column is structural
    // and basic, each row's slack is not, and none is named twice.
    [[nodiscard]] bool can_replace(const std::vector<Removal> &removal) const {
        std::vector<char> named(at(labels_total()), 0);
        for (const Removal &r : removal) {
            if (r.label < 0 || r.label >= a.cols || r.row < 0 || r.row >= a.rows) {
                return false;
            }
            const Index slack = a.cols + r.row;
            if (state[at(r.label)] != LabelState::kBasic ||
                state[at(slack)] == LabelState::kBasic || named[at(r.label)] != 0 ||
                named[at(slack)] != 0) {
                return false;
            }
            named[at(r.label)] = named[at(slack)] = 1;
        }
        return true;
    }

    // Replaces each removed label by the slack of its row. The labels go first: they are the only
    // part that can throw, and then nothing has changed.
    void replace(const std::vector<Removal> &removal, LayerOutcome &out) {
        std::vector<Index> next(factor.labels().begin(), factor.labels().end());
        for (const Removal &r : removal) {
            next[at(factor.position(r.label))] = a.cols + r.row;
        }
        out.repaired.reserve(out.repaired.size() + removal.size());
        factor.set_basis(next);
        for (const Removal &r : removal) {
            insert_slack(r.label, r.row, out);
            set_state(r.label, LabelState::kSuperbasic);
            assert(!barred(r.label));
            ++removals[at(r.label)];
            count.repair_recurrence += barred(r.label) ? 1 : 0;
        }
    }

    void insert_slack(Index label, Index row, LayerOutcome &out) {
        const LabelState before = state[at(a.cols + row)];
        count.repair_slack_from_s += before == LabelState::kSuperbasic ? 1 : 0;
        count.repair_slack_from_t += before == LabelState::kTemporary ? 1 : 0;
        out.repaired.push_back({label, row, before});
        set_state(a.cols + row, LabelState::kBasic);
    }

    [[nodiscard]] Index factorizations() const {
        return factor.counters().working_factorizations + factor.counters().rank_factorizations;
    }

    // Ends an event of the factorization: an accepted basis, a status, or a repair, which runs to
    // its end here.
    void settle(BasisOutcome r, const KernelPoint &p, Index limit, LayerOutcome &out) {
        if (r.event == BasisEvent::kAccepted) {
            return;
        }
        if (r.event == BasisEvent::kStatus) {
            end(out, r.reason);
            return;
        }
        ++count.repair_events;
        const Index before = factorizations();
        out.event = LayerEvent::kRepaired;
        bool exhausted = false;
        for (const double theta : repair_tolerance) {
            exhausted = exhausted || r.cause == RepairCause::kLadderExhausted;
            if (!can_replace(r.removal)) { // the basis stays as it is
                contract_violation();
                r = factor.end(BasisReason::kLuContractViolation, false);
                break;
            }
            replace(r.removal, out);
            ++count.repair_readings;
            r = with_rhs(p, [&](const Recomputation &d) { return factor.reading(d, theta); });
            if (r.event != BasisEvent::kRepair) {
                break;
            }
        }
        if (r.event == BasisEvent::kRepair) {
            ++count.repair_all_slack;
            replace(all_structurals(), out);
            r = with_rhs(p, [&](const Recomputation &d) { return factor.accept_slack_basis(d); });
        } else if (r.event == BasisEvent::kAccepted && exhausted) {
            ++count.repair_ladder_exhausted_then_accepted;
        }
        count.repair_factorizations += factorizations() - before;
        if (r.event == BasisEvent::kStatus) {
            end(out, r.reason);
        } else if (n_superbasic > limit) {
            end(out, factor.end(BasisReason::kRepairNsCap, false).reason);
        } else {
            record_condition();
        }
    }

    // Every basic structural, each with a row no basic slack covers.
    [[nodiscard]] std::vector<Removal> all_structurals() const {
        std::vector<Removal> out;
        Index row = 0;
        for (const Index l : factor.labels()) {
            if (is_slack(l)) {
                continue;
            }
            while (state[at(a.cols + row)] == LabelState::kBasic) {
                ++row;
            }
            out.push_back({l, row++});
        }
        return out;
    }

    // The condition reading, if there is a usable one.
    bool reading(double &kappa) const { return factor.factor_condition(kappa) && is_finite(kappa); }

    void record_condition() {
        double kappa = 0.0;
        kappa_last.reset();
        if (reading(kappa)) {
            kappa_last = kappa;
        }
    }

    // ---- the exchange ----------------------------------------------------------------------

    void commit(const Exchange &e, LayerOutcome &out) {
        set_state(e.leaving, LabelState::kNonbasic);
        set_state(e.entering, LabelState::kBasic);
        count.repair_reentry += removals[at(e.entering)] > 0 ? 1 : 0;
        out.committed = true;
    }

    // The step has moved the entering variable off its bound: if the exchange was not made and the
    // label is nonbasic still, it becomes superbasic, so that every nonbasic label stays at a
    // finite side. An exchange that was made has left it basic, or a repair has superbasic.
    void keep_moved(const Exchange &e, LayerOutcome &out) {
        if (e.moved && valid(e.entering) && state[at(e.entering)] == LabelState::kNonbasic &&
            !fixed(e.entering)) {
            set_state(e.entering, LabelState::kSuperbasic);
            ++count.abandoned_to_superbasic;
            out.relabelled = true;
        }
    }

    // The old basis had to be factorized or read before the exchange could be made. True: it was
    // accepted unchanged, and the exchange can be tried again.
    bool old_basis_stands(BasisOutcome r, const Exchange &e, const KernelPoint &p, Index limit,
                          LayerOutcome &out) {
        if (r.event == BasisEvent::kAccepted) {
            return true;
        }
        if (r.event == BasisEvent::kRepair) {
            // Before the repair looks at the partition: it may insert that very slack.
            ++count.exchange_abandoned;
            out.abandoned = true;
            keep_moved(e, out);
        }
        settle(std::move(r), p, limit, out);
        return false;
    }

    // The update left no factors. The new basis is factorized; the labels follow if that gives
    // factors, stable or not, and stay old otherwise.
    void factorize_new_basis(const Exchange &e, const KernelPoint &p, Index limit,
                             LayerOutcome &out) {
        std::vector<Index> next(factor.labels().begin(), factor.labels().end());
        next[at(factor.position(e.leaving))] = e.entering;
        const LabelState entering_before = state[at(e.entering)];
        BasisOutcome r;
        const auto put_back = [&] {
            // The old matrix is unchanged, so what is known about it still holds.
            factor.put_back();
            set_state(e.leaving, LabelState::kBasic);
            set_state(e.entering, entering_before);
        };
        // The right-hand side is the new basis's, so the states move first.
        factor.try_basis(next);
        set_state(e.leaving, LabelState::kNonbasic);
        set_state(e.entering, LabelState::kBasic);
        try {
            r = with_rhs(p, [&](const Recomputation &d) { return factor.factorize(d); });
        } catch (...) {
            put_back();
            throw;
        }
        if (!factor.factored()) {
            put_back();
            end(out, r.reason);
            return;
        }
        commit(e, out);
        settle(std::move(r), p, limit, out);
    }

    bool exchange_allowed(const Exchange &e) const {
        if (!valid(e.leaving) || !valid(e.entering) || !factor.usable() ||
            factor.refactorization_due() || state[at(e.leaving)] != LabelState::kBasic ||
            !has_side(e.leaving)) {
            return false;
        }
        const LabelState s = state[at(e.entering)];
        return (s == LabelState::kNonbasic || s == LabelState::kSuperbasic) && !fixed(e.entering) &&
               !barred(e.entering);
    }

    void exchange(const Exchange &e, const KernelPoint &p, Index limit, LayerOutcome &out) {
        try {
            try_exchange(e, p, limit, out);
        } catch (...) {
            keep_moved(e, out);
            throw;
        }
        if (out.event == LayerEvent::kStatus) {
            keep_moved(e, out);
        }
    }

    void try_exchange(const Exchange &e, const KernelPoint &p, Index limit, LayerOutcome &out) {
        if (!exchange_allowed(e)) {
            refuse(out);
            return;
        }
        if (certifying) {
            factor.follow_exchange(e.leaving, e.entering, e.column, e.row);
        }
        for (;;) {
            const bool fresh = factor.updates() == 0;
            const UpdateReport u = factor.replace(e.leaving, e.entering);
            switch (u.outcome) {
            case UpdateOutcome::kOk:
                commit(e, out);
                if (e.low_pivot) {
                    ++count.depblk_classical_ok;
                    settle(read_basis(p), p, limit, out);
                    count.depblk_classical_ok_repaired += out.repaired.empty() ? 0 : 1;
                }
                return;
            case UpdateOutcome::kUnstable:
            case UpdateOutcome::kNonfiniteDiagonal:
                commit(e, out);
                settle(factorize(p, 1), p, limit, out);
                return;
            case UpdateOutcome::kSingular:
                commit(e, out);
                settle(read_basis(p), p, limit, out);
                return;
            case UpdateOutcome::kNoFactors:
            case UpdateOutcome::kOutOfStorage:
                factorize_new_basis(e, p, limit, out);
                return;
            case UpdateOutcome::kNonfiniteSpike:
            case UpdateOutcome::kRejectedSpike:
                if (!fresh) {
                    if (old_basis_stands(factorize(p, 1), e, p, limit, out)) {
                        continue; // once: the factors are fresh now
                    }
                    return;
                }
                if (u.outcome == UpdateOutcome::kRejectedSpike) {
                    end(out, factor.end(BasisReason::kLuNonfiniteSpike, true).reason);
                    return;
                }
                (void)old_basis_stands(factor.read_after_overflow(), e, p, limit, out);
                return;
            case UpdateOutcome::kInternalError:
                end(out, BasisReason::kLuInternalError); // counted by the factorization
                return;
            case UpdateOutcome::kContractViolation:
                end(out, BasisReason::kLuContractViolation);
                return;
            }
        }
    }

    // The same data for a solve, formed only if it has to refactorize.
    RecomputationSource source(const KernelPoint &p) {
        return [this, &p](Recomputation &out) {
            const bool ok = form_rhs(p);
            out = data(p);
            return ok;
        };
    }

    BasisOutcome factorize(const KernelPoint &p, int entry) {
        return with_rhs(p, [&](const Recomputation &d) { return factor.factorize(d, entry); });
    }
    // One rank-revealing factorization, then an ordinary one unless fresh factors stand.
    BasisOutcome read_basis(const KernelPoint &p) {
        return with_rhs(
            p, [&](const Recomputation &d) { return factor.reading(d, repair_tolerance[0]); });
    }

    // ---- certified bounds -------------------------------------------------------------------

    // A reading, and the repair of every basis it refutes. Ends: each round removes a structural,
    // and the slack basis has a bound without a reading.
    void read_bound(const KernelPoint &p, Index limit, LayerOutcome &out) {
        while (out.event != LayerEvent::kStatus && factor.read_bound() == BoundReading::kRefuted) {
            settle(factor.read_refuted(), p, limit, out);
        }
    }

    // After a call that began with `made` working factorizations.
    void look_for_a_bound(const KernelPoint &p, Index limit, Index made, LayerOutcome &out) {
        if (!certifying || out.event == LayerEvent::kStatus || !factor.usable()) {
            return;
        }
        const bool fresh =
            factor.updates() == 0 && factor.counters().working_factorizations != made;
        if (fresh || (out.committed && factor.bound_reading_due())) {
            read_bound(p, limit, out);
        }
    }

    // ---- the start of a solve --------------------------------------------------------------

    // m basic labels from the seed's, slacks first. False: `out` holds a status.
    bool complete(std::vector<Index> &basic, LayerOutcome &out) {
        if (static_cast<Index>(basic.size()) == a.rows) {
            return true;
        }
        std::vector<Index> free_rows;
        std::vector<PivotSelection::Pivot> deficient;
        if (basic.empty()) {
            for (Index i = 0; i < a.rows; ++i) {
                free_rows.push_back(i);
            }
        } else {
            PivotSelection s = factor.select_pivots(basic);
            if (s.reason != BasisReason::kNone || s.inconclusive) {
                end(out, s.inconclusive ? factor.end(BasisReason::kRepairNoEvidence, false).reason
                                        : s.reason);
                return false;
            }
            free_rows = std::move(s.rows_left);
            deficient = std::move(s.deficient);
        }
        std::vector<Removal> removal;
        for (const PivotSelection::Pivot &d : deficient) {
            removal.push_back({basic[at(d.column)], d.row});
        }
        if (!can_replace(removal) ||
            std::any_of(free_rows.begin(), free_rows.end(),
                        [&](Index row) { return state[at(a.cols + row)] == LabelState::kBasic; })) {
            refuse(out);
            return false;
        }
        for (std::size_t k = 0; k < removal.size(); ++k) {
            const Removal &r = removal[k];
            basic[at(deficient[k].column)] = a.cols + r.row;
            insert_slack(r.label, r.row, out);
            set_state(r.label, LabelState::kSuperbasic);
            ++removals[at(r.label)];
        }
        std::sort(free_rows.begin(), free_rows.end());
        for (const Index row : free_rows) {
            basic.push_back(a.cols + row);
            insert_slack(-1, row, out);
            ++count.seed_completed;
        }
        count.repair_events += deficient.empty() ? 0 : 1;
        out.event = LayerEvent::kRepaired;
        return true;
    }

    // Chooses the basic set anew: the pivot rows of the transposed [basics, superbasics]. Slacks of
    // equality rows stay basic, and their rows and columns stay out of the choice.
    void rebase(const KernelPoint &p, Index limit, LayerOutcome &out) {
        std::vector<Index> kept_row(at(a.rows), -1); // row -> column of the transpose
        std::vector<Index> next;                     // the new basic labels
        std::vector<Index> rows;                     // column of the transpose -> row
        for (Index i = 0; i < a.rows; ++i) {
            const Index slack = a.cols + i;
            if (state[at(slack)] == LabelState::kBasic && fixed(slack)) {
                next.push_back(slack);
            } else {
                kept_row[at(i)] = static_cast<Index>(rows.size());
                rows.push_back(i);
            }
        }
        std::vector<Index> offered; // row of the transpose -> label
        for (const Index l : factor.labels()) {
            if (!is_slack(l) || !fixed(l)) {
                offered.push_back(l);
            }
        }
        for (Index l = 0; l < labels_total(); ++l) {
            if (state[at(l)] == LabelState::kSuperbasic && !barred(l)) {
                offered.push_back(l);
            }
        }
        if (rows.empty()) {
            record_condition();
            return;
        }
        // The transpose, compressed by columns: count, then fill.
        const auto for_entries = [&](auto &&f) {
            for (std::size_t r = 0; r < offered.size(); ++r) {
                const Index l = offered[r];
                if (is_slack(l)) {
                    f(kept_row[at(l - a.cols)], static_cast<Index>(r), -1.0);
                    continue;
                }
                for (Index t = a.col_start[at(l)]; t < a.col_start[at(l) + 1]; ++t) {
                    const Index c = kept_row[at(a.row_index[at(t)])];
                    if (c >= 0) {
                        f(c, static_cast<Index>(r), a.values[at(t)]);
                    }
                }
            }
        };
        std::vector<Index> start(rows.size() + 1, 0);
        for_entries([&](Index c, Index, double) { ++start[at(c) + 1]; });
        for (std::size_t c = 0; c < rows.size(); ++c) {
            start[c + 1] += start[c];
        }
        std::vector<Index> index(at(start.back()));
        std::vector<double> value(at(start.back()));
        std::vector<Index> fill(start.begin(), start.end() - 1);
        for_entries([&](Index c, Index r, double v) {
            const Index t = fill[at(c)]++;
            index[at(t)] = r;
            value[at(t)] = v;
        });
        const PivotSelection s =
            factor.select_pivots(MatrixView{static_cast<Index>(offered.size()),
                                            static_cast<Index>(rows.size()), start, index, value});
        if (s.reason != BasisReason::kNone) {
            end(out, s.reason); // counted by the factorization
            return;
        }
        for (const PivotSelection::Pivot &v : s.pivoted) {
            next.push_back(offered[at(v.row)]);
        }
        bool usable = !s.inconclusive;
        for (const PivotSelection::Pivot &d : s.deficient) {
            const Index slack = a.cols + rows[at(d.column)];
            usable = usable && std::find(next.begin(), next.end(), slack) == next.end();
            next.push_back(slack);
        }
        const bool same = usable && std::all_of(next.begin(), next.end(), [&](Index l) {
                              return state[at(l)] == LabelState::kBasic;
                          });
        if (!usable || same) {
            record_condition(); // the current basis and its fresh factors stand
            return;
        }
        // The columns the new basis leaves out become superbasic, so the number of superbasics
        // rises by one for every slack that was nonbasic.
        const Index rise = std::count_if(next.begin(), next.end(), [&](Index l) {
            return state[at(l)] == LabelState::kNonbasic;
        });
        if (rise > 0 && n_superbasic + rise > limit) {
            ++count.rebases_rejected;
            record_condition();
            return;
        }
        try_rebasis(next, !s.deficient.empty(), p, limit, out);
    }

    // Takes the chosen basis if it is accepted as it is and its estimate has not fallen far below
    // the present basis's; returns to the present one otherwise.
    void try_rebasis(const std::vector<Index> &next, bool completed, const KernelPoint &p,
                     Index limit, LayerOutcome &out) {
        const double replaced = factor.sigma_ind();
        const int entry = factor.ladder_entry();
        const std::vector<LabelState> held_state = state;
        const Index held_superbasic = n_superbasic;
        const auto put_back = [&](bool uncounted) {
            factor.put_back(uncounted);
            state = held_state;
            n_superbasic = held_superbasic;
        };
        record_condition(); // the present basis's reading, for the case that it stays
        const std::vector<Index> old(factor.labels().begin(), factor.labels().end());
        factor.try_basis(next);
        for (const Index l : old) {
            set_state(l, LabelState::kSuperbasic);
        }
        for (const Index l : next) {
            set_state(l, LabelState::kBasic);
        }
        BasisOutcome r;
        try {
            // A completed basis is suspect: its rank is read first.
            r = completed ? read_basis(p) : factorize(p, 1);
        } catch (...) {
            put_back(false);
            throw;
        }
        if (r.event == BasisEvent::kAccepted &&
            factor.sigma_ind() >= kRebasisKeepFraction * replaced) {
            ++count.rebases;
            out.rebased = true;
            record_condition();
            return;
        }
        if (r.reason == BasisReason::kLuInternalError ||
            r.reason == BasisReason::kLuContractViolation) { // defects, not properties of the basis
            put_back(false);
            end(out, r.reason);
            return;
        }
        put_back(true);
        ++count.rebases_rejected;
        settle(factor.remake(entry), p, limit, out);
    }

    void start(const MatrixView &matrix, const LabelBox &bounds, std::span<const LabelState> seed,
               const KernelPoint &p, Index limit, SeedOrigin origin, LayerOutcome &out) {
        // The factorization needs a square basis before it can read a short one.
        std::vector<Index> &slacks = tmp.slacks;
        slacks.resize(at(matrix.rows));
        for (Index i = 0; i < matrix.rows; ++i) {
            slacks[at(i)] = matrix.cols + i;
        }
        factor.reset(matrix, slacks); // rejects a bad matrix before anything has changed
        a = matrix;
        box = bounds;
        removals.assign(at(labels_total()), 0);
        state.assign(seed.begin(), seed.end());
        n_superbasic = std::count(state.begin(), state.end(), LabelState::kSuperbasic);
        std::vector<Index> &basic = tmp.basic;
        basic.clear();
        basic.reserve(at(a.rows));
        for (Index l = a.cols; l < labels_total(); ++l) {
            if (state[at(l)] == LabelState::kBasic) {
                basic.push_back(l);
            }
        }
        for (Index l = 0; l < a.cols; ++l) {
            if (state[at(l)] == LabelState::kBasic) {
                basic.push_back(l);
            }
        }
        const Index events = count.repair_events;
        if (!complete(basic, out)) {
            // The solve is over; the partition is left at the slack basis the factorization holds.
            for (Index l = 0; l < labels_total(); ++l) {
                if (is_slack(l)) {
                    set_state(l, LabelState::kBasic);
                } else if (state[at(l)] == LabelState::kBasic) {
                    set_state(l, LabelState::kSuperbasic);
                }
            }
            return;
        }
        factor.set_basis(basic);
        if (certifying) {
            (void)factor.carry_bound();
        }
        settle(factorize(p, 1), p, limit, out);
        if (out.event == LayerEvent::kStatus) {
            return;
        }
        if (n_superbasic > limit && count.repair_events != events) {
            end(out, factor.end(BasisReason::kRepairNsCap, false).reason);
            return;
        }
        if (count.repair_events != events) {
            record_condition();
            return;
        }
        // The reading is compared before it can be recorded, and recorded only where none is: a
        // reading that replaced the record at every start would hide a slow decline.
        if (!kappa_last) {
            record_condition();
            return;
        }
        if (origin == SeedOrigin::kNew) {
            return; // neither compared with the record nor a reason to tighten it
        }
        // reading() is false for infinity and NaN, for which the comparison alone would ask.
        double kappa = 0.0;
        if (reading(kappa) && !(kappa <= kRebaseGrowth * *kappa_last)) {
            rebase(p, limit, out);
        } else {
            *kappa_last *= kRebaseTightening;
        }
    }

    // ---- bookkeeping of a call -------------------------------------------------------------

    template <class F> LayerOutcome tracked(F &&f, const KernelPoint &p, Index limit) {
        return tracked([&](LayerOutcome &out) {
            const Index made = factor.counters().working_factorizations;
            f(out);
            look_for_a_bound(p, limit, made, out);
        });
    }
    template <class F> LayerOutcome tracked(F &&f) {
        std::vector<Index> &before = tmp.before; // `f` does not come back here
        before.assign(factor.labels().begin(), factor.labels().end());
        const Index made = factor.counters().working_factorizations;
        LayerOutcome out;
        f(out);
        out.refactorized = factor.usable() && factor.counters().working_factorizations != made;
        const std::span<const Index> now = factor.labels();
        if (!std::equal(now.begin(), now.end(), before.begin(), before.end())) {
            std::vector<Index> &old = tmp.old_position;
            old.assign(state.size(), -1);
            out.from_position.reserve(now.size());
            for (std::size_t k = 0; k < before.size(); ++k) {
                if (before[k] < static_cast<Index>(old.size())) {
                    old[at(before[k])] = static_cast<Index>(k);
                }
            }
            for (const Index l : now) {
                out.from_position.push_back(old[at(l)]);
            }
        }
        assert(violation().empty());
        return out;
    }

    [[nodiscard]] std::string violation() const {
        const std::span<const Index> basis = factor.labels();
        Index basic = 0;
        Index superbasic = 0;
        for (Index l = 0; l < static_cast<Index>(state.size()); ++l) {
            const LabelState s = state[at(l)];
            basic += s == LabelState::kBasic ? 1 : 0;
            superbasic += s == LabelState::kSuperbasic ? 1 : 0;
            if ((s == LabelState::kBasic) != (factor.position(l) >= 0)) {
                return fmt::format("label {}: its state and the factorization disagree", l);
            }
            if (fixed(l) && s != LabelState::kNonbasic &&
                !(is_slack(l) && s == LabelState::kBasic)) {
                return fmt::format("label {} is fixed but {}", l,
                                   s == LabelState::kBasic ? "basic" : "superbasic or temporary");
            }
            if (s == LabelState::kNonbasic && !has_side(l)) {
                return fmt::format("label {} is nonbasic without a finite side", l);
            }
            if (removals[at(l)] > kBarredAt || (barred(l) && s == LabelState::kBasic) ||
                (is_slack(l) && removals[at(l)] != 0)) {
                return fmt::format("label {}: {} repair removals", l, removals[at(l)]);
            }
        }
        if (basic != a.rows || static_cast<Index>(basis.size()) != a.rows) {
            return fmt::format("{} basic labels for {} rows", basic, a.rows);
        }
        if (superbasic != n_superbasic) {
            return fmt::format("{} superbasics counted as {}", superbasic, n_superbasic);
        }
        return {};
    }
};

BasisLayer::BasisLayer(const BasisOptions &options) : impl_(std::make_unique<Impl>(options)) {}
BasisLayer::~BasisLayer() = default;
BasisLayer::BasisLayer(BasisLayer &&) noexcept = default;
BasisLayer &BasisLayer::operator=(BasisLayer &&) noexcept = default;

void BasisLayer::restart(const BasisOptions &options) {
    impl_->factor.restart(options);
    Impl fresh(options, std::move(impl_->factor));
    fresh.take_storage(*impl_);
    *impl_ = std::move(fresh);
}

LayerOutcome BasisLayer::start(const MatrixView &a, const LabelBox &box,
                               std::span<const LabelState> seed, const KernelPoint &point,
                               Index superbasic_limit, SeedOrigin origin) {
    Impl &s = *impl_;
    const Index total = a.rows + a.cols;
    if (a.rows < 1 || a.cols < 0 || static_cast<Index>(seed.size()) != total) {
        throw std::invalid_argument(fmt::format("BasisLayer::start: {} states for a {} x {} matrix",
                                                seed.size(), a.rows, a.cols));
    }
    check_box(box, total, "BasisLayer::start");
    Index basic = 0;
    for (Index l = 0; l < total; ++l) {
        const LabelState given = seed[at(l)];
        basic += given == LabelState::kBasic ? 1 : 0;
        if (given != fitted(given, l >= a.cols, box.lower[at(l)], box.upper[at(l)])) {
            throw std::invalid_argument(
                fmt::format("BasisLayer::start: the state of label {} does not fit its box", l));
        }
    }
    if (basic > a.rows) {
        throw std::invalid_argument(
            fmt::format("BasisLayer::start: {} basic labels for {} rows", basic, a.rows));
    }
    Impl::check_point(a, point);
    s.tmp.spoil();
    return s.tracked(
        [&](LayerOutcome &out) { s.start(a, box, seed, point, superbasic_limit, origin, out); },
        point, superbasic_limit);
}

bool BasisLayer::to_superbasic(Index label) {
    Impl &s = *impl_;
    if (!s.valid(label) || s.fixed(label) ||
        (s.state[at(label)] != LabelState::kNonbasic &&
         s.state[at(label)] != LabelState::kTemporary)) {
        contract_violation();
        return false;
    }
    s.set_state(label, LabelState::kSuperbasic);
    return true;
}

bool BasisLayer::to_nonbasic(Index label) {
    Impl &s = *impl_;
    if (!s.valid(label) || s.state[at(label)] != LabelState::kSuperbasic || !s.has_side(label)) {
        contract_violation();
        return false;
    }
    s.set_state(label, LabelState::kNonbasic);
    return true;
}

bool BasisLayer::to_temporary(Index label) {
    Impl &s = *impl_;
    if (!s.valid(label) || s.state[at(label)] != LabelState::kSuperbasic) {
        contract_violation();
        return false;
    }
    s.set_state(label, LabelState::kTemporary);
    return true;
}

LayerOutcome BasisLayer::exchange(const Exchange &e, const KernelPoint &point,
                                  Index superbasic_limit) {
    Impl &s = *impl_;
    s.check_point(point);
    const auto fits = [&](std::span<const double> v) {
        return v.empty() || static_cast<Index>(v.size()) == s.a.rows;
    };
    if (!fits(e.column) || !fits(e.row)) {
        throw std::invalid_argument(
            fmt::format("BasisLayer::exchange: solutions of {} and {} entries for {} rows",
                        e.column.size(), e.row.size(), s.a.rows));
    }
    return s.tracked([&](LayerOutcome &out) { s.exchange(e, point, superbasic_limit, out); }, point,
                     superbasic_limit);
}

LayerOutcome BasisLayer::maintain(const KernelPoint &point, Index superbasic_limit) {
    if (impl_->factor.usable() && !impl_->factor.refactorization_due()) {
        return {};
    }
    return refactorize(point, 1, superbasic_limit);
}

LayerOutcome BasisLayer::refactorize(const KernelPoint &point, int entry, Index superbasic_limit) {
    Impl &s = *impl_;
    s.check_point(point);
    return s.tracked(
        [&](LayerOutcome &out) {
            s.settle(s.factorize(point, entry), point, superbasic_limit, out);
        },
        point, superbasic_limit);
}

LayerOutcome BasisLayer::read_rank(const KernelPoint &point, Index superbasic_limit) {
    Impl &s = *impl_;
    s.check_point(point);
    return s.tracked(
        [&](LayerOutcome &out) { s.settle(s.read_basis(point), point, superbasic_limit, out); },
        point, superbasic_limit);
}

LayerOutcome BasisLayer::remake(int entry, const KernelPoint &point, Index superbasic_limit) {
    Impl &s = *impl_;
    s.check_point(point);
    return s.tracked(
        [&](LayerOutcome &out) { s.settle(s.factor.remake(entry), point, superbasic_limit, out); });
}

LayerOutcome BasisLayer::solve(const KernelPoint &point, std::span<const double> b,
                               std::span<double> x, Index superbasic_limit) {
    Impl &s = *impl_;
    s.check_point(point);
    return s.tracked(
        [&](LayerOutcome &out) {
            s.settle(s.factor.solve(s.source(point), b, x), point, superbasic_limit, out);
        },
        point, superbasic_limit);
}

LayerOutcome BasisLayer::solve_transpose(const KernelPoint &point, std::span<const double> c,
                                         std::span<double> y, Index superbasic_limit) {
    Impl &s = *impl_;
    s.check_point(point);
    return s.tracked(
        [&](LayerOutcome &out) {
            s.settle(s.factor.solve_transpose(s.source(point), c, y), point, superbasic_limit, out);
        },
        point, superbasic_limit);
}

LayerOutcome BasisLayer::repair_refuted(const KernelPoint &point, Index superbasic_limit) {
    Impl &s = *impl_;
    s.check_point(point);
    return s.tracked(
        [&](LayerOutcome &out) { s.settle(s.factor.read_refuted(), point, superbasic_limit, out); },
        point, superbasic_limit);
}

void BasisLayer::credit(Index solves) { impl_->factor.credit(solves); }

void BasisLayer::certify_bounds(bool on) {
    impl_->certifying = on;
    impl_->factor.keep_data(on);
}

LayerOutcome BasisLayer::certify(const KernelPoint &point, Index superbasic_limit) {
    Impl &s = *impl_;
    s.check_point(point);
    return s.tracked([&](LayerOutcome &out) {
        if (!s.factor.usable()) {
            s.refuse(out);
            return;
        }
        s.read_bound(point, superbasic_limit, out);
    });
}

bool BasisLayer::entry_allowed(Index label) const {
    return impl_->valid(label) && !impl_->barred(label);
}
int BasisLayer::repair_removals(Index label) const {
    return impl_->valid(label) ? impl_->removals[at(label)] : 0;
}
LayerOutcome BasisLayer::end_barred() { return end_solve(BasisReason::kRepairBarred); }
LayerOutcome BasisLayer::end_solve(BasisReason reason) {
    if (reason == BasisReason::kNone) {
        throw std::invalid_argument("BasisLayer::end_solve: a solve ends for a reason");
    }
    LayerOutcome out;
    Impl::end(out, impl_->factor.end(reason, true).reason);
    return out;
}

LabelState BasisLayer::state(Index label) const {
    if (!impl_->valid(label)) {
        throw std::invalid_argument(
            fmt::format("BasisLayer::state: label {} is out of range", label));
    }
    return impl_->state[at(label)];
}
std::span<const LabelState> BasisLayer::states() const { return impl_->state; }
std::span<const Index> BasisLayer::labels() const { return impl_->factor.labels(); }
Index BasisLayer::superbasics() const { return impl_->n_superbasic; }
const BasisFactor &BasisLayer::factor() const { return impl_->factor; }
const LayerCounters &BasisLayer::counters() const { return impl_->count; }
std::optional<double> BasisLayer::condition_record() const { return impl_->kappa_last; }
std::string BasisLayer::violation() const { return impl_->violation(); }

} // namespace hven::detail::basis
