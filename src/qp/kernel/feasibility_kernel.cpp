// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// feasibility_kernel.cpp -- phase 0 and phase 1 of the QP kernel
// (detail/qp/kernel/feasibility_kernel.h). Compiled under the target's ordinary flags: it chooses
// labels and step lengths. Whatever a verdict or an exact comparison rests on is a function of a
// strict-FP unit (kernel_arithmetic.h, descent_certificate.h) or of the exact verifier.

#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <limits>
#include <span>
#include <stdexcept>
#include <utility>

#include <fmt/format.h>

#include <hven/detail/qp/kernel/descent_certificate.h>
#include <hven/detail/qp/kernel/farkas_verifier.h>
#include <hven/detail/qp/kernel/feasibility_kernel.h>
#include <hven/detail/qp/kernel/kernel_arithmetic.h>

namespace hven::detail::kernel {

namespace {

using basis::BasisReason;
using basis::LayerEvent;
using basis::LayerOutcome;

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kInfeasibilityMargin = 10.0;
constexpr double kSlopeFactor = 10.0; // of the optimality tolerance: reduced costs and slopes
constexpr Index kResetsAtOptimum = 2;
constexpr Index kIterationFloor = 500;
constexpr Index kIterationsPerLabel = 5;

std::size_t at(Index i) { return static_cast<std::size_t>(i); }

// Read from the bit pattern, so that no fast-math mode can fold a check away.
bool finite(double v) { return ((std::bit_cast<std::uint64_t>(v) >> 52U) & 0x7ffU) != 0x7ffU; }

class Solve {
  public:
    Solve(const KernelProblem &problem, const KernelOptions &options, KernelResult &result)
        : p_(problem), options_(options), out_(result), count_(result.counters),
          layer_(options.basis), n_(problem.cols), m_(problem.rows),
          threshold_(kSlopeFactor * problem.optimality_tolerance) {}

    void run(const KernelStart &start);

  private:
    enum class Next { kGoOn, kNewIteration, kEnd };
    enum class Answer { kStepped, kNewIteration, kEnd, kFeasible, kBarred, kOptimum };
    enum class ResetKind { kSequenceEnd, kOptimum };

    struct Violation {
        Index label;
        NonbasicSide side;
        double residual;
    };
    // Where a step ends.
    struct Stop {
        Index label;
        NonbasicSide side;
    };
    struct Candidate {
        double size; // of the reduced cost
        Index label;
        double direction;
    };

    // ---- readings ----------------------------------------------------------------------------

    [[nodiscard]] Index total() const { return n_ + m_; }
    [[nodiscard]] bool is_slack(Index l) const { return l >= n_; }
    [[nodiscard]] double value(Index l) const {
        return is_slack(l) ? activity_[at(l - n_)] : x_[at(l)];
    }
    [[nodiscard]] double bound(Index l, NonbasicSide s) const {
        return s == NonbasicSide::kLower ? p_.lower[at(l)] : p_.upper[at(l)];
    }
    [[nodiscard]] double delta(Index row, NonbasicSide s) const {
        return s == NonbasicSide::kLower ? p_.delta_lower[at(row)] : p_.delta_upper[at(row)];
    }
    // Positive beyond the side.
    [[nodiscard]] double residual(Index l, NonbasicSide s) const {
        return s == NonbasicSide::kLower ? p_.lower[at(l)] - value(l) : value(l) - p_.upper[at(l)];
    }
    [[nodiscard]] bool working(Index row) const {
        return layer_.state(n_ + row) == LabelState::kNonbasic;
    }
    [[nodiscard]] basis::KernelPoint point() const { return {x_, target_, cost_}; }
    [[nodiscard]] bool improves(Index l, double d, double threshold) const;
    [[nodiscard]] bool nontrivial_shift() const;

    // ---- ends --------------------------------------------------------------------------------

    void trace(TraceKind kind, Index label, double v) const {
        if (options_.trace != nullptr) {
            options_.trace->push_back({kind, iterations_, k_, label, v});
        }
    }
    void end(KernelStatus status, KernelReason reason) {
        out_.status = status;
        out_.reason = reason;
    }
    void end(BasisReason reason) {
        end(KernelStatus::kNumericalError, KernelReason::kBasis);
        out_.basis_reason = reason;
    }
    void write_result();

    // ---- state changes -----------------------------------------------------------------------

    void refresh_activity();
    void read_shift(Index row);
    void find_violations();
    // Books what a call of the layer did to the labels. False: the solve has ended.
    bool absorb(const LayerOutcome &o);
    void set_step_box();
    // Writes x_new_; false if certified_axpy refuses the step.
    bool form_step(double alpha, std::span<const cert::Snap> snaps);
    // Makes x_new_ the point.
    void take_step();

    // ---- the phases --------------------------------------------------------------------------

    bool set_start(const KernelStart &start);
    bool phase0();
    Next iterate();
    Next reset(ResetKind kind);
    Answer price();
    // The candidates of a pricing pass as a heap, the best one first. True: a barred label would
    // have been one.
    bool collect_candidates(std::vector<Candidate> &candidates, bool &below_threshold) const;
    // Takes the step along the direction in by_position_, or returns false: q is not eligible.
    bool try_step(Index q, double direction, Answer &answer);
    void collect_sides(Index q, double direction);
    void reread_clamped_shifts(Index q, Index clamped);
    Answer commit_step(Index q, const Stop &stop, double alpha);
    bool certify_infeasible();

    const KernelProblem &p_;
    const KernelOptions &options_;
    KernelResult &out_;
    KernelCounters &count_;
    basis::BasisLayer layer_;
    Index n_;
    Index m_;
    double threshold_;

    std::vector<double> x_;
    std::vector<NonbasicSide> side_;  // by label, read where nonbasic
    std::vector<double> shift_;       // by row, read where working: its activity minus its side
    std::vector<double> target_;      // side + shift
    std::vector<double> activity_;    // A x, always that of x_
    std::vector<double> cost_;        // of the sum of infeasibilities, by label
    std::vector<Violation> violated_; // by increasing label
    std::vector<signed char> beyond_; // by label: -1 below its lower side, +1 above its upper one

    Index iterations_ = 0;
    Index k_ = 0;
    Index length_ = kExpandLength;
    Index zero_run_ = 0;

    // Work space.
    std::vector<double> rhs_;
    std::vector<double> pi_;
    std::vector<double> by_position_;
    std::vector<double> rate_; // by label
    std::vector<double> d_;    // by structural
    std::vector<double> x_new_;
    std::vector<double> deviation_;
    std::vector<double> box_lower_;
    std::vector<double> box_upper_;
    std::vector<std::uint8_t> clamped_;
    std::vector<HardSide> sides_;
    std::vector<NonbasicSide> sides_at_; // which side of its label each hard side is
    std::vector<Breakpoint> breakpoints_;
    double slope_ = 0.0;
    double norm_ = 0.0;
};

// ---- state changes ---------------------------------------------------------------------------

void Solve::refresh_activity() {
    for (Index i = 0; i < m_; ++i) {
        double sum = 0.0;
        for (Index t = p_.row_start[at(i)]; t < p_.row_start[at(i) + 1]; ++t) {
            sum += p_.row_values[at(t)] * x_[at(p_.col_index[at(t)])];
        }
        activity_[at(i)] = sum;
    }
}

// The row works at its present activity.
void Solve::read_shift(Index row) {
    const double b = bound(n_ + row, side_[at(n_ + row)]);
    shift_[at(row)] = activity_[at(row)] - b;
    target_[at(row)] = b + shift_[at(row)];
}

void Solve::find_violations() {
    violated_.clear();
    std::fill(cost_.begin(), cost_.end(), 0.0);
    std::fill(beyond_.begin(), beyond_.end(), static_cast<signed char>(0));
    for (Index l = 0; l < total(); ++l) {
        const LabelState s = layer_.state(l);
        if (s != LabelState::kBasic && s != LabelState::kSuperbasic) {
            continue;
        }
        for (const NonbasicSide side : {NonbasicSide::kLower, NonbasicSide::kUpper}) {
            if (!finite(bound(l, side))) {
                continue;
            }
            const double r = residual(l, side);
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

bool Solve::absorb(const LayerOutcome &o) {
    for (const basis::Repaired &r : o.repaired) {
        trace(TraceKind::kRepair, r.label, static_cast<double>(r.row));
    }
    count_.repair_in_phase1 += iterations_ > 0 ? static_cast<Index>(o.repaired.size()) : 0;
    if (o.event == LayerEvent::kStatus) {
        end(o.reason);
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
    return cert::certified_axpy(x_, alpha, d_, box_lower_, box_upper_, snaps, x_new_, deviation_);
}

void Solve::take_step() {
    x_.swap(x_new_);
    refresh_activity();
}

// ---- the start -------------------------------------------------------------------------------

bool Solve::set_start(const KernelStart &start) {
    x_ = start.x.empty() ? std::vector<double>(at(n_), 0.0) : start.x;
    for (Index j = 0; j < n_; ++j) {
        if (!finite(x_[at(j)])) {
            x_[at(j)] = 0.0;
            ++count_.seed_nonfinite;
        }
        x_[at(j)] = std::min(std::max(x_[at(j)], p_.lower[at(j)]), p_.upper[at(j)]);
    }
    StartingLabels labels =
        start.kind == StartKind::kCold ? cold_crash(p_.matrix(), p_.box(), x_) : start.labels;
    if (start.kind == StartKind::kSeeded) {
        for (Index j = 0; j < n_; ++j) {
            const double held = labels.side[at(j)] == NonbasicSide::kLower ? p_.bound_lower[at(j)]
                                                                           : p_.bound_upper[at(j)];
            if (!finite(held) || held < p_.lower[at(j)] || held > p_.upper[at(j)]) {
                labels.state[at(j)] = LabelState::kSuperbasic; // not held by the guess
            }
        }
        SeededCrash crash = seeded_crash(p_.matrix(), p_.box(), x_, labels, options_.basis);
        if (crash.reason != BasisReason::kNone) {
            out_.labels = std::move(crash.labels);
            end(crash.reason);
            return false;
        }
        labels = std::move(crash.labels);
    }
    side_ = std::move(labels.side);
    target_.assign(at(m_), 0.0);
    (void)basis::fit_start_labels(p_.box(), {labels.state, side_, x_, target_});

    // Every row that works at the start works at its side itself.
    shift_.assign(at(m_), 0.0);
    for (Index i = 0; i < m_; ++i) {
        const double b = bound(n_ + i, side_[at(n_ + i)]);
        target_[at(i)] = finite(b) ? b : 0.0; // not finite: the slack is not nonbasic
    }
    activity_.assign(at(m_), 0.0);
    cost_.assign(at(total()), 0.0);
    beyond_.assign(at(total()), 0);
    rhs_.assign(at(m_), 0.0);
    pi_.assign(at(m_), 0.0);
    by_position_.assign(at(m_), 0.0);
    rate_.assign(at(total()), 0.0);
    d_.assign(at(n_), 0.0);
    x_new_.assign(at(n_), 0.0);
    deviation_.assign(at(n_), 0.0);
    box_lower_.assign(at(n_), 0.0);
    box_upper_.assign(at(n_), 0.0);
    clamped_.assign(at(n_), 0);
    refresh_activity();
    out_.labels.state = labels.state;
    if (m_ == 0) { // the basis layer needs a row
        return true;
    }
    return absorb(layer_.start(p_.matrix(), p_.box(), labels.state, point()));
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
                    rhs_[at(p_.row_index[at(t)])] -= p_.values[at(t)] * v;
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
            end(BasisReason::kNonfiniteSolve);
            return false;
        }
        take_step();
        trace(TraceKind::kPhase0, -1, 1.0);
        for (Index j = 0; j < n_; ++j) {
            const bool inside = p_.lower[at(j)] <= x_[at(j)] && x_[at(j)] <= p_.upper[at(j)];
            count_.phase0_outside_box += inside ? 0 : 1;
        }
        return true;
    }
}

// ---- the resets ------------------------------------------------------------------------------

bool Solve::nontrivial_shift() const {
    for (Index i = 0; i < m_; ++i) {
        if (working(i) && std::abs(shift_[at(i)]) > kNontrivialShift) {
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
        const LayerOutcome o = layer_.solve(point(), rhs_, by_position_);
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
        double norm = 0.0;
        for (std::size_t c = 0; c < labels.size(); ++c) {
            norm = std::max(norm, std::abs(by_position_[c]));
        }
        for (std::size_t c = 0; c < labels.size(); ++c) {
            const Index j = labels[c];
            if (is_slack(j)) {
                continue;
            }
            const double v = by_position_[c];
            const double x = x_[at(j)];
            d_[at(j)] = v;
            if (v > 0.0 && x <= p_.upper[at(j)]) {
                theta = limit_correction(theta, p_.upper[at(j)] - x, v, norm);
            } else if (v < 0.0 && x >= p_.lower[at(j)]) {
                theta = limit_correction(theta, x - p_.lower[at(j)], -v, norm);
            }
        }
        count_.expand_reset_partial += theta < 1.0 ? 1 : 0;
        if (theta > 0.0) {
            set_step_box();
            if (!form_step(theta, {})) {
                end(BasisReason::kNonfiniteSolve);
                return Next::kEnd;
            }
            take_step();
            trace(TraceKind::kResetMove, -1, theta);
            for (Index i = 0; i < m_; ++i) {
                if (working(i)) {
                    read_shift(i);
                }
            }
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
// Heap order: the largest reduced cost first, ties to the smallest label.
constexpr auto kWorse = [](const auto &a, const auto &b) {
    return a.size < b.size || (a.size == b.size && a.label > b.label);
};
} // namespace

bool Solve::collect_candidates(std::vector<Candidate> &candidates, bool &below_threshold) const {
    candidates.clear();
    below_threshold = false;
    bool barred = false;
    for (Index l = 0; l < total(); ++l) {
        if (p_.fixed(l) || layer_.state(l) == LabelState::kBasic) {
            continue;
        }
        double d = cost_[at(l)];
        if (is_slack(l)) {
            d += pi_[at(l - n_)];
        } else {
            for (Index t = p_.col_start[at(l)]; t < p_.col_start[at(l) + 1]; ++t) {
                d -= p_.values[at(t)] * pi_[at(p_.row_index[at(t)])];
            }
        }
        if (!layer_.entry_allowed(l)) {
            barred = barred || improves(l, d, threshold_);
        } else if (improves(l, d, threshold_)) {
            candidates.push_back({std::abs(d), l, d > 0.0 ? -1.0 : 1.0});
        } else {
            below_threshold = below_threshold || improves(l, d, 0.0);
        }
    }
    std::make_heap(candidates.begin(), candidates.end(), kWorse);
    return barred;
}

Solve::Answer Solve::price() {
    if (violated_.empty()) {
        return Answer::kFeasible;
    }
    std::vector<Candidate> candidates;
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

        bool below_threshold = false;
        const bool barred = collect_candidates(candidates, below_threshold);
        Index solves = 0;
        bool restart = false;
        while (!candidates.empty() && !restart) {
            const Candidate q = candidates.front();
            std::pop_heap(candidates.begin(), candidates.end(), kWorse);
            candidates.pop_back();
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
        if (barred) {
            return Answer::kBarred;
        }
        // Every candidate was passed over, or there was none.
        count_.phase1_optimum_ineligible += solves > 0 ? 1 : 0;
        count_.phase1_optimum_subtol += solves == 0 && below_threshold ? 1 : 0;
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
        if (r == 0.0 || moving_away || !finite(bound(l, s))) {
            return;
        }
        const bool row = is_slack(l);
        if (!rate_counts(r, norm_, l == q)) {
            ++(row ? count_.phase1_rt_ignored_row : count_.phase1_rt_ignored_bound);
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

    slope_ = 0.0;
    for (const Violation &v : violated_) { // by increasing label
        const double r = rate_[at(v.label)];
        const double speed = std::abs(r);
        if (r == 0.0) {
            continue;
        }
        if (!rate_counts(r, norm_, false)) {
            ++count_.phase1_rt_ignored_member;
            continue;
        }
        if ((r > 0.0) != (v.side == NonbasicSide::kLower)) {
            slope_ += speed; // away from the violated side
            continue;
        }
        const double step = v.residual / speed;
        if (!finite(step)) {
            ++count_.phase1_rt_ignored_overflow;
            continue;
        }
        breakpoints_.push_back({v.label, step, speed});
        slope_ -= speed;
    }
}

bool Solve::try_step(Index q, double direction, Answer &answer) {
    collect_sides(q, direction);
    const auto pass_over = [&](Index &counter) {
        ++counter;
        trace(TraceKind::kIneligible, q, slope_);
        return false;
    };
    if (!finite(slope_)) {
        return pass_over(count_.phase1_ineligible_nonfinite);
    }
    if (!(slope_ < -threshold_)) {
        return pass_over(count_.phase1_ineligible_slope);
    }
    const RatioTest hard = ratio_test(sides_);
    const BreakpointSearch sum = breakpoint_search(breakpoints_, slope_);
    Stop stop{};
    double alpha = 0.0;
    if (hard.blocker >= 0 && hard.step <= sum.step) {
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
    answer = commit_step(q, stop, alpha);
    return true;
}

// A clamp moved a coordinate off the line: the working rows it appears in take their present
// activity as their target, so that the next correction does not push against the bound.
void Solve::reread_clamped_shifts(Index q, Index clamped) {
    count_.phase1_rt_clamped += clamped;
    if (clamped == 0) {
        return;
    }
    std::vector<char> touched(at(m_), 0);
    for (Index j = 0; j < n_; ++j) {
        if (clamped_[at(j)] == 0) {
            continue;
        }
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

// The point first, then the shifts a clamp changed, then the labels.
Solve::Answer Solve::commit_step(Index q, const Stop &stop, double alpha) {
    assert(finite(bound(stop.label, stop.side)));
    Index clamped = cert::mark_clamped(x_, alpha, d_, x_new_, clamped_);
    if (!is_slack(stop.label) && clamped_[at(stop.label)] != 0) {
        clamped_[at(stop.label)] = 0; // it was snapped
        --clamped;
    }
    take_step();
    trace(TraceKind::kStep, stop.label, alpha);
    zero_run_ = alpha == 0.0 ? zero_run_ + 1 : 0;
    count_.zero_steps += alpha == 0.0 ? 1 : 0;
    count_.zero_step_run_max = std::max(count_.zero_step_run_max, zero_run_);
    const bool was_superbasic = layer_.state(q) == LabelState::kSuperbasic;
    count_.phase1_superbasic_moves += was_superbasic ? 1 : 0;

    reread_clamped_shifts(q, clamped);
    side_[at(stop.label)] = stop.side;
    if (is_slack(stop.label)) {
        read_shift(stop.label - n_);
    }
    if (stop.label == q) {
        trace(TraceKind::kNonbasic, q, bound(q, stop.side));
        if (was_superbasic) {
            ++count_.phase1_superbasic_to_nonbasic;
            if (!layer_.to_nonbasic(q)) {
                end(BasisReason::kLuContractViolation);
                return Answer::kEnd;
            }
        }
        return Answer::kStepped;
    }

    // The pivot of the exchange is the rate the ratio test read. Below this product the new basis
    // is read by a rank-revealing factorization.
    const double pivot = std::abs(rate_[at(stop.label)]);
    const bool band = pivot < kPivotTolerance * norm_;
    trace(TraceKind::kExchange, stop.label, pivot);
    find_violations(); // the layer reads the costs of the new point
    const LayerOutcome o = layer_.exchange({stop.label, q, band, alpha > 0.0}, point());
    count_.phase1_band_pivots += band ? 1 : 0;
    count_.phase1_band_pivots_repaired += band && !o.repaired.empty() ? 1 : 0;
    if (!absorb(o)) {
        return Answer::kEnd;
    }
    return o.event == LayerEvent::kRepaired ? Answer::kNewIteration : Answer::kStepped;
}

// ---- the verdict -----------------------------------------------------------------------------

// Reads -pi, on the unscaled rows, as a proof that the rows cannot hold inside the box.
bool Solve::certify_infeasible() {
    std::vector<double> y(at(m_));
    for (Index i = 0; i < m_; ++i) {
        y[at(i)] = std::ldexp(-pi_[at(i)], p_.exponent[at(i)]);
        if (!finite(y[at(i)])) {
            return false;
        }
    }
    constexpr Index kLargest = std::numeric_limits<int>::max();
    if (n_ > kLargest || m_ >= kLargest || static_cast<Index>(p_.values.size()) > kLargest) {
        return false; // the verifier's views hold ints
    }
    struct Rows {
        std::vector<int> outer{0};
        std::vector<int> inner;
        std::vector<double> values;
        std::vector<double> side;
        std::vector<double> weight;
        [[nodiscard]] cert::CsrView view(Index cols) const {
            cert::CsrView v;
            v.rows = static_cast<decltype(v.rows)>(weight.size());
            v.cols = static_cast<decltype(v.cols)>(cols);
            v.outer = outer.data();
            v.inner = inner.data();
            v.values = values.data();
            return v;
        }
    };
    Rows equality;
    Rows inequality;
    std::vector<double> weight;
    std::vector<double> tolerance;
    for (Index i = 0; i < m_; ++i) {
        const double lower = p_.verifier_row_lower[at(i)];
        const double upper = p_.verifier_row_upper[at(i)];
        const bool equal = lower == upper;
        const bool negated = !equal && y[at(i)] < 0.0; // the lower side, as -a'x <= -lower
        const double side = negated ? lower : upper;
        if (y[at(i)] == 0.0 || !finite(side)) {
            continue;
        }
        Rows &to = equal ? equality : inequality;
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
        weight.push_back(y[at(i)]);
        tolerance.push_back(p_.feasibility_tolerance * std::max(1.0, std::abs(side)));
    }
    cert::FarkasInput in;
    in.ae = equality.view(n_);
    in.be = equality.side;
    in.y_e = equality.weight;
    in.ai = inequality.view(n_);
    in.bi = inequality.side;
    in.y_i = inequality.weight;
    in.lower = p_.verifier_lower;
    in.upper = p_.verifier_upper;
    in.margin = cert::weighted_margin(weight, tolerance, kInfeasibilityMargin);
    const bool certified = cert::verify_farkas_exact(in).verdict == cert::FarkasVerdict::kCertified;
    trace(TraceKind::kVerifier, -1, certified ? 1.0 : 0.0);
    if (certified) {
        out_.multipliers = std::move(y);
    }
    return certified;
}

// ---- the iteration ---------------------------------------------------------------------------

Solve::Next Solve::iterate() {
    find_violations();
    trace(TraceKind::kIteration, -1, static_cast<double>(violated_.size()));
    const LayerOutcome o = layer_.maintain(point());
    if (!absorb(o)) {
        return Next::kEnd;
    }
    if (o.event == LayerEvent::kRepaired) {
        return Next::kNewIteration;
    }
    for (;;) { // a reset at a phase-1 optimum is followed by a fresh evaluation, with k = 0
        switch (price()) {
        case Answer::kStepped:
        case Answer::kNewIteration:
            return Next::kNewIteration;
        case Answer::kEnd:
            return Next::kEnd;
        case Answer::kFeasible:
            end(KernelStatus::kFeasible, KernelReason::kNone);
            return Next::kEnd;
        case Answer::kBarred:
            end(layer_.end_barred().reason);
            return Next::kEnd;
        case Answer::kOptimum:
            break;
        }
        if (certify_infeasible()) {
            end(KernelStatus::kInfeasible, KernelReason::kFarkasCertificate);
            return Next::kEnd;
        }
        if (count_.resets_b == kResetsAtOptimum || !nontrivial_shift()) {
            end(KernelStatus::kNumericalError, KernelReason::kInfeasibleUncertified);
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

void Solve::run(const KernelStart &start) {
    Index inequalities = 0;
    for (Index i = 0; i < m_; ++i) {
        inequalities += p_.fixed(n_ + i) ? 0 : 1;
    }
    const Index derived =
        std::max(kIterationFloor, kIterationsPerLabel * (n_ + inequalities + p_.bounds));
    const Index cap = options_.max_iterations > 0 ? options_.max_iterations : derived;
    const Index phase1_budget = std::max<Index>(1, cap / 2);
    out_.iteration_cap = cap;

    const bool started = set_start(start);
    if (started && m_ == 0) { // the box is all there is, and x is in it
        iterations_ = 1;
        end(KernelStatus::kFeasible, KernelReason::kNone);
    } else if (started && phase0()) {
        for (;;) {
            if (k_ == length_ && reset(ResetKind::kSequenceEnd) == Next::kEnd) {
                break;
            }
            if (iterations_ == cap) {
                end(KernelStatus::kIterationLimit, KernelReason::kIterationCap);
                break;
            }
            if (iterations_ == phase1_budget) {
                end(KernelStatus::kIterationLimit, KernelReason::kPhase1Budget);
                break;
            }
            ++iterations_;
            ++k_;
            if (iterate() == Next::kEnd) {
                break;
            }
        }
    }
    write_result();
}

void Solve::write_result() {
    out_.iterations = iterations_;
    out_.expand_step = k_;
    out_.expand_length = length_;
    for (Index j = 0; j < n_; ++j) {
        x_[at(j)] = std::min(std::max(x_[at(j)], p_.lower[at(j)]), p_.upper[at(j)]);
    }
    out_.x = std::move(x_);
    // side_ is empty if the crash ended the solve; the result has the labels already then.
    if (!side_.empty()) {
        out_.labels.side = std::move(side_);
        out_.shift = std::move(shift_);
    }
    if (m_ > 0 && !out_.shift.empty()) {
        for (Index l = 0; l < total(); ++l) {
            out_.labels.state[at(l)] = layer_.state(l);
            if (is_slack(l) && layer_.state(l) != LabelState::kNonbasic) {
                out_.shift[at(l - n_)] = 0.0;
            }
        }
        out_.superbasics = layer_.superbasics();
    }
    out_.layer = layer_.counters();
    out_.factor = layer_.factor().counters();
}

} // namespace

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
    case KernelReason::kInfeasibleUncertified:
        return "infeasible_uncertified";
    case KernelReason::kBoxContractViolation:
        return "box_contract_violation";
    case KernelReason::kBasis:
        return "basis";
    }
    return "none";
}

KernelResult find_feasible_point(const KernelInput &in, const KernelStart &start,
                                 const KernelOptions &options) {
    // Violations and steps can be subnormal: nothing is flushed to zero while the kernel runs.
    const cert::FpEnvGuard guard;
    if (options.max_iterations < 0) {
        throw std::invalid_argument(
            fmt::format("QP kernel: the iteration limit is {}", options.max_iterations));
    }
    const ProblemReading reading = read_problem(in);
    const KernelProblem &p = reading.problem;
    const auto labels = static_cast<std::size_t>(p.rows + p.cols);
    if ((!start.x.empty() && start.x.size() != static_cast<std::size_t>(p.cols)) ||
        (start.kind != StartKind::kCold &&
         (start.labels.state.size() != labels || start.labels.side.size() != labels))) {
        throw std::invalid_argument(fmt::format("QP kernel: a start with {} values, {} states and "
                                                "{} sides for {} variables and {} rows",
                                                start.x.size(), start.labels.state.size(),
                                                start.labels.side.size(), p.cols, p.rows));
    }
    KernelResult out;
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
    if (!reading.box_ordered) {
        out.reason = KernelReason::kBoxContractViolation;
        return out;
    }
    if (!reading.scaling_exact || !cert::FpEnvGuard::supported()) {
        out.reason = KernelReason::kBasis;
        out.basis_reason = BasisReason::kLuContractViolation;
        return out;
    }
    Solve(p, options, out).run(start);
    return out;
}

} // namespace hven::detail::kernel
