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
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <utility>

#include <fmt/format.h>

#include <hven/detail/qp/kernel/descent_certificate.h>
#include <hven/detail/qp/kernel/farkas_verifier.h>
#include <hven/detail/qp/kernel/feasibility_kernel.h>
#include <hven/detail/qp/kernel/feasibility_kernel_seam.h> // nothing without HVEN_TESTING
#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/kernel/kernel_arithmetic.h>

#include "build_mode.h"

#if defined(__GNUC__) || defined(__clang__)
#define HVEN_KERNEL_NOINLINE __attribute__((noinline))
#elif defined(_MSC_VER)
#define HVEN_KERNEL_NOINLINE __declspec(noinline)
#else
#define HVEN_KERNEL_NOINLINE
#endif

namespace hven::detail::kernel {

namespace {

using basis::BasisReason;
using basis::LayerEvent;
using basis::LayerOutcome;

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kInfeasibilityMargin = 10.0;
constexpr double kWeakRate = 0x1p-20; // relative to the direction: phase1_weak_stop
constexpr double kSlopeFactor = 10.0; // of the optimality tolerance: reduced costs and slopes
constexpr Index kResetsAtOptimum = 2;
constexpr int kFinalCorrections = 2; // attempts where an end point fails its tests
constexpr Index kIterationFloor = 500;
constexpr Index kIterationsPerLabel = 5;

std::size_t at(Index i) { return static_cast<std::size_t>(i); }

// Read from the bit pattern, so that no fast-math mode can fold a check away.
bool finite(double v) { return ((std::bit_cast<std::uint64_t>(v) >> 52U) & 0x7ffU) != 0x7ffU; }

double inside(double v, double lower, double upper) { return std::min(std::max(v, lower), upper); }

// The floating-point mode of the solve is gone: nothing computed since the last test counts.
struct ModeLost {};
// A row's activity, or the way to one of its sides, overflowed at a point that is finite. The point
// stands.
struct NonfiniteRow {};

class Solve {
  public:
    // The problem's box changes if snapped pairs are opened.
    Solve(KernelProblem &problem, const KernelOptions &options, KernelResult &result,
          basis::BasisLayer &layer, cert::SolveFpGuard &guard)
        : p_(problem), options_(options), out_(result), count_(result.counters), layer_(layer),
          guard_(guard), n_(problem.cols), m_(problem.rows),
          threshold_(kSlopeFactor * problem.optimality_tolerance),
          delta_min_(problem.smallest_tolerance()),
          nonfinite_removed_(layer.factor().counters().repair_nonfinite_removed),
          layer_upper_(problem.upper) {}

    void run(const KernelStart &start);

  private:
    enum class Next { kGoOn, kNewIteration, kEnd };
    enum class Answer { kStepped, kNewIteration, kEnd, kFeasible, kBarred, kOptimum };
    enum class ResetKind { kSequenceEnd, kOptimum };
    enum class Opening { kNothing, kOpened, kEnd };
    enum class Correction { kKept, kGivenUp, kEnd };

    struct Violation {
        Index label;
        NonbasicSide side;
        double residual;
    };
    // The point a release was made at, with its labels and tolerances.
    struct Saved {
        std::vector<double> x;
        std::vector<LabelState> state;
        std::vector<NonbasicSide> side;
        std::vector<double> shift;
        std::vector<double> delta_lower;
        std::vector<double> delta_upper;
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
    [[nodiscard]] cert::ScaledRows rows() const {
        return {p_.row_start,
                p_.col_index,
                p_.row_values,
                std::span<const double>(p_.lower).subspan(at(n_)),
                std::span<const double>(p_.upper).subspan(at(n_)),
                p_.exponent};
    }
    [[nodiscard]] cert::EndPoint end_point_at(std::span<const double> x) const {
        return cert::read_end_point(rows(), x, std::span<const double>(p_.lower).first(at(n_)),
                                    std::span<const double>(p_.upper).first(at(n_)),
                                    p_.feasibility_tolerance);
    }
    // The box as the layer reads it: a released slack is not fixed while it is superbasic, although
    // its row has equal sides. (The layer asks no more of a box than which labels are fixed and
    // which have a side.)
    [[nodiscard]] basis::LabelBox layer_box() const { return {p_.lower, layer_upper_}; }
    [[nodiscard]] bool improves(Index l, double d, double threshold) const;
    [[nodiscard]] bool nontrivial_shift() const;

    // ---- ends --------------------------------------------------------------------------------

    void trace(TraceKind kind, Index label, double v) {
        if (!options_.trace) {
            return;
        }
        const TraceEvent e{kind, iterations_, k_, label, v};
        if (holding_) {
            held_.push_back(e);
        } else {
            emit(e);
        }
    }
    void emit(const TraceEvent &e);
    void check_mode() {
        if (!guard_.holds()) {
            throw ModeLost{};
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
    // The same for a reason found here: the layer counts it.
    void raise(BasisReason reason) { end(layer_.end_solve(reason).reason); }
    // Phase 1 has no violated side left.
    Next hand_over();
    // The only way to kFeasible, right after both tests have passed at x.
    void end_feasible();
    // Both tests of an end point.
    void read_tests(std::span<const double> x);
    [[nodiscard]] bool tests_passed() const { return end_point_.passed && row_test_.passed; }
    // False: the solve has ended.
    bool correct_rows();
    Correction correct_once();
    bool release_rows();
    void fix_released_slacks();
    [[nodiscard]] bool return_due() const;
    void put_back();
    void report_rows();
    // Whether x, put back into its bounds, is a feasible end; if so, it is x now.
    bool clamped_point_is_feasible();
    void end_without_verdict();
    bool fit_labels();
    void write_result();

    // ---- state changes -----------------------------------------------------------------------

    void refresh_activity();
    void read_shift(Index row);
    void read_shifts(); // of all working rows
#ifdef HVEN_TESTING
    void move_by(const std::function<void(std::span<double>)> &hook);
#endif
    // With `entering` as a basic label in place of `leaving`, if they are given.
    void find_violations(Index entering = -1, Index leaving = -1);
    // False: the solve has ended.
    bool make_superbasic(Index l);
    void refix_released();
    // Books what a call of the layer did to the labels. False: the solve has ended.
    bool absorb(const LayerOutcome &o);
    void set_step_box();
    // Writes x_new_; false if certified_axpy refuses the step.
    bool form_step(double alpha, std::span<const cert::Snap> snaps);
    // Makes x_new_ the point and reads the rows there.
    void take_step();

    // ---- the phases --------------------------------------------------------------------------

    void solve(const KernelStart &start, Index cap);
    bool set_start(const KernelStart &start);
    bool phase0();
    Next iterate();
    Next reset(ResetKind kind);
    Answer price();
    // The candidates of a pricing pass as a heap, the best one first. True: a barred label would
    // have been one.
    bool collect_candidates(std::vector<Candidate> &candidates);
    // Takes the step along the direction in by_position_, or returns false: q is not eligible.
    bool try_step(Index q, double direction, Answer &answer);
    void collect_sides(Index q, double direction);
    void reread_clamped_shifts(Index q, Index clamped);
    Answer commit_step(Index q, const Stop &stop, double alpha);
    Answer make_step(Index q, const Stop &stop, double alpha);
    bool certify_infeasible();
    // Gives the snapped pairs their whole ranges, once in a solve.
    Opening open_pairs();

    KernelProblem &p_;
    const KernelOptions &options_;
    KernelResult &out_;
    KernelCounters &count_;
    basis::BasisLayer &layer_;
    cert::SolveFpGuard &guard_;
    Index n_;
    Index m_;
    double threshold_;
    double delta_min_;
    Index nonfinite_removed_; // the layer's count before this solve
    bool started_ = false;    // the layer holds this solve's labels
    bool opening_tried_ = false;

    bool release_used_ = false;       // never cleared
    std::vector<Index> released_;     // slacks of rows with equal sides that a release freed
    std::vector<double> layer_upper_; // by label; see layer_box()
    std::optional<Saved> saved_;
    cert::EndPoint end_point_;
    cert::RowTest row_test_;
    std::vector<std::uint8_t> failed_; // by row: it failed row_test_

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

    bool holding_ = false; // events wait until the step they belong to is complete
    std::vector<TraceEvent> held_;
    bool finishing_ = false;
    // The entering label while x has moved it and the exchange it needs is not made.
    Index moved_entering_ = -1;

    // Work space.
    std::vector<double> rhs_;
    std::vector<double> row_side_;
    std::vector<std::uint8_t> row_mark_;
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
    std::vector<double> change_; // the terms of the slope, by label
    double slope_ = 0.0;
    double norm_ = 0.0;
    struct Ignored {
        Index bound = 0;
        Index row = 0;
        Index member = 0;
        Index overflow = 0;
    };
    Ignored ignored_; // by the last ratio test
    Candidate within_{0, -1,
                      0};      // the largest reduced cost of the pass that is within the threshold
    bool passed_over_ = false; // the pass tried a label
};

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

void Solve::refresh_activity() {
    bool all_finite = true;
    for (Index i = 0; i < m_; ++i) {
        double sum = 0.0;
        for (Index t = p_.row_start[at(i)]; t < p_.row_start[at(i) + 1]; ++t) {
            sum += p_.row_values[at(t)] * x_[at(p_.col_index[at(t)])];
        }
        activity_[at(i)] = sum;
        all_finite = all_finite && finite(sum);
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
    if (!finite(shift_[at(row)]) && !finishing_) {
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
            if (!finite(bound(l, side))) {
                continue;
            }
            const double r = residual(l, side); // -infinity is inside
            if (r == kInf) {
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
    const std::vector<double> given = start.x.empty() ? std::vector<double>(at(n_), 0.0) : start.x;
    x_ = given;
    for (Index j = 0; j < n_; ++j) {
        if (!finite(x_[at(j)])) {
            x_[at(j)] = 0.0;
            ++count_.seed_nonfinite;
        }
        x_[at(j)] = inside(x_[at(j)], p_.lower[at(j)], p_.upper[at(j)]);
    }
    StartingLabels labels =
        start.kind == StartKind::kCold ? cold_crash(p_.matrix(), p_.box(), x_) : start.labels;
    BasisReason failure = BasisReason::kNone;
    if (start.kind == StartKind::kSeeded) {
        // A side that does not exist, or that the trust region cut off, is not held.
        for (Index j = 0; j < n_; ++j) {
            const double held = labels.side[at(j)] == NonbasicSide::kLower ? p_.bound_lower[at(j)]
                                                                           : p_.bound_upper[at(j)];
            if (!finite(held) || held < p_.lower[at(j)] || held > p_.upper[at(j)]) {
                labels.state[at(j)] = LabelState::kSuperbasic;
            }
        }
        for (Index l = n_; l < total(); ++l) {
            if (!finite(bound(l, labels.side[at(l)]))) {
                labels.state[at(l)] = LabelState::kBasic;
            }
        }
        SeededCrash crash = seeded_crash(p_.matrix(), p_.box(), x_, labels, options_.basis);
        count_.seed_crash_failed += crash.failed ? 1 : 0;
        failure = crash.reason;
        labels = std::move(crash.labels);
    }
    const std::vector<LabelState> chosen = labels.state;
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
    row_side_.assign(at(m_), 0.0);
    row_mark_.assign(at(m_), 0);
    failed_.assign(at(m_), 0);
    pi_.assign(at(m_), 0.0);
    by_position_.assign(at(m_), 0.0);
    rate_.assign(at(total()), 0.0);
    d_.assign(at(n_), 0.0);
    x_new_.assign(at(n_), 0.0);
    deviation_.assign(at(n_), 0.0);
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
        if (labels.state[at(l)] != chosen[at(l)]) {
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
                d -= p_.values[at(t)] * pi_[at(p_.row_index[at(t)])];
            }
        }
        if (!layer_.entry_allowed(l)) {
            barred = barred || improves(l, d, threshold_);
        } else if (improves(l, d, threshold_)) {
            candidates.push_back({std::abs(d), l, d > 0.0 ? -1.0 : 1.0});
        } else if (improves(l, d, 0.0) &&
                   (within_.label < 0 ||
                    enters_before(std::abs(d), l, within_.size, within_.label))) {
            within_ = {std::abs(d), l, d > 0.0 ? -1.0 : 1.0};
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

        const bool barred = collect_candidates(candidates);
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
        passed_over_ = solves > 0;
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
        if (r == 0.0 || moving_away || !finite(bound(l, s))) {
            return;
        }
        const bool row = is_slack(l);
        if (!rate_counts(r, norm_, l == q)) {
            ++(row ? ignored_.row : ignored_.bound);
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
        if (!finite(step)) {
            ++ignored_.overflow;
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
    count_.phase1_rt_ignored_row += ignored_.row;
    count_.phase1_rt_ignored_member += ignored_.member;
    count_.phase1_rt_ignored_overflow += ignored_.overflow;
    const auto weak = [&](Index l) { // only basic labels move besides q
        return l != q && std::abs(rate_[at(l)]) < kWeakRate * norm_;
    };
    // The side that gave the limit limits this step only if a side ends it.
    const bool limited = side_stops && weak(sides_[at(hard.binding)].label);
    count_.phase1_weak_stop += weak(stop.label) || limited ? 1 : 0;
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
    assert(finite(bound(stop.label, stop.side)));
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
    std::vector<double> weighted_side;
    for (Index i = 0; i < m_; ++i) {
        const double lower = p_.verifier_row_lower[at(i)];
        const double upper = p_.verifier_row_upper[at(i)];
        const bool equal = lower == upper;
        const bool negated = !equal && y[at(i)] < 0.0; // the lower side, as -a'x <= -lower
        const double side = negated ? lower : upper;
        if (!finite(side)) {
            y[at(i)] = 0.0; // the sides that exist may prove it without this one
        }
        if (y[at(i)] == 0.0) {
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
        weighted_side.push_back(side);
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
    // Infinite if it overflows: then the verifier refuses.
    in.margin = cert::weighted_margin(weight, weighted_side, p_.feasibility_tolerance,
                                      kInfeasibilityMargin);
    const bool certified = cert::verify_farkas_exact(in).verdict == cert::FarkasVerdict::kCertified;
    trace(TraceKind::kVerifier, -1, certified ? 1.0 : 0.0);
    if (certified) {
        out_.multipliers = std::move(y);
    }
    return certified;
}

Solve::Opening Solve::open_pairs() {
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
    row_test_ = cert::read_rows(rows(), x, p_.feasibility_tolerance, failed_);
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
    if (!std::all_of(rhs_.begin(), rhs_.end(), finite)) {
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
    const cert::RowTest rows_there =
        cert::read_rows(rows(), x_new_, p_.feasibility_tolerance, row_mark_);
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
        Saved s{x_, {}, side_, shift_, p_.delta_lower, p_.delta_upper};
        s.state.reserve(at(total()));
        for (Index l = 0; l < total(); ++l) {
            s.state.push_back(layer_.state(l));
        }
        saved_ = std::move(s);
    }
    cert::lower_tolerances(rows(), x_, p_.feasibility_tolerance, p_.delta_lower, p_.delta_upper);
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
    released_.clear();
    layer_upper_ = p_.upper;
    refresh_activity();
    for (Index i = 0; i < m_; ++i) {
        const double b = bound(n_ + i, side_[at(n_ + i)]);
        target_[at(i)] = finite(b) ? b + shift_[at(i)] : 0.0;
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
    // The limit is on the rows, not on the variables: x may not be carried to a feasible point.
    if (!form_step(1.0, snaps) ||
        !cert::read_change(rows(), x_, x_new_, p_.feasibility_tolerance).allowed) {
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
    for (;;) { // a reset at a phase-1 optimum is followed by a fresh evaluation, with k = 0
        switch (price()) {
        case Answer::kStepped:
        case Answer::kNewIteration:
            return Next::kNewIteration;
        case Answer::kEnd:
            return Next::kEnd;
        case Answer::kFeasible:
            return hand_over();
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
        const Opening opening = open_pairs();
        if (opening != Opening::kNothing) {
            return opening == Opening::kOpened ? Next::kNewIteration : Next::kEnd;
        }
        if (count_.resets_b == kResetsAtOptimum || !nontrivial_shift()) {
            if (clamped_point_is_feasible()) {
                end_feasible();
            } else {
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

void Solve::solve(const KernelStart &start, Index cap) {
    const Index phase1_budget = std::max<Index>(1, cap / 2);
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
        if (iterations_ == cap) {
            end(KernelStatus::kIterationLimit, KernelReason::kIterationCap);
            return;
        }
        if (iterations_ == phase1_budget) {
            end(KernelStatus::kIterationLimit, KernelReason::kPhase1Budget);
            return;
        }
        ++iterations_;
        ++k_;
        if (iterate() == Next::kEnd) {
            return;
        }
    }
}

void Solve::run(const KernelStart &start) {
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
            end(KernelStatus::kNumericalError, KernelReason::kFpEnvironmentUnsupported);
        } catch (const NonfiniteRow &) {
            raise(fit_labels() ? BasisReason::kNonfiniteSolve : BasisReason::kLuContractViolation);
        }
    };
    run_to_end([&] { solve(start, out_.iteration_cap); });
    if (options_.return_to_saved && return_due()) {
        run_to_end([&] {
            check_mode();
            put_back();
        });
    }
    write_result();
}

// The rows at the returned x, against the caller's own sides, crossed or not.
void Solve::report_rows() {
    std::vector<double> lower = p_.verifier_row_lower;
    std::vector<double> upper = p_.verifier_row_upper;
    for (const SnappedPair &s : p_.snapped) {
        if (is_slack(s.label)) {
            std::swap(lower[at(s.label - n_)], upper[at(s.label - n_)]);
        }
    }
    const cert::RowViolation v = cert::largest_violation(rows(), out_.x, lower, upper);
    out_.row_violation_abs = v.size;
    out_.row_violation_row = v.row;
    out_.rows_beyond_tol =
        cert::read_rows(rows(), out_.x, p_.feasibility_tolerance, failed_).failed;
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
        if (started_) {
            out_.labels.state[at(l)] = layer_.state(l);
        }
        out_.superbasics += out_.labels.state[at(l)] == LabelState::kSuperbasic ? 1 : 0;
    }
    for (Index i = 0; i < m_; ++i) {
        if (!started_ || !working(i)) {
            shift_[at(i)] = 0.0;
        } else if (moved) {
            read_shift(i);
        }
    }
    for (SnappedPair &s : p_.snapped) {
        if (s.opened) {
            const bool row = is_slack(s.label);
            const Index i = s.label - n_;
            s.value = row ? std::ldexp(activity_[at(i)], -p_.exponent[at(i)]) : x_[at(s.label)];
            s.above_upper = s.value - (row ? p_.verifier_row_lower[at(i)] //
                                           : p_.verifier_lower[at(s.label)]);
            s.below_lower = (row ? p_.verifier_row_upper[at(i)] //
                                 : p_.verifier_upper[at(s.label)]) -
                            s.value;
        }
    }
    out_.snapped = p_.snapped;
    out_.x = std::move(x_);
    out_.labels.side = std::move(side_);
    out_.shift = std::move(shift_);
    out_.tolerance_lower = p_.delta_lower;
    out_.tolerance_upper = p_.delta_upper;
    if (out_.multipliers.empty()) {
        out_.multipliers.assign(at(m_), 0.0);
    }
    out_.layer = layer_.counters();
    out_.factor = layer_.factor().counters();
    // Everything a verdict rests on lies between two tests of the mode; this is the last one, after
    // the last event of the trace.
    if (!guard_.holds() && out_.status != KernelStatus::kNumericalError) {
        end(KernelStatus::kNumericalError, KernelReason::kFpEnvironmentUnsupported);
        out_.multipliers.assign(at(m_), 0.0);
    }
    if (guard_.holds()) {
        report_rows();
    }
}

// All of it runs in the mode `guard` has set, and is kept out of line for that.
HVEN_KERNEL_NOINLINE KernelResult solve_guarded(const KernelInput &in, const KernelStart &start,
                                                const KernelOptions &options,
                                                basis::BasisLayer &layer,
                                                cert::SolveFpGuard &guard) {
    if (options.max_iterations < 0) {
        throw std::invalid_argument(
            fmt::format("QP kernel: the iteration limit is {}", options.max_iterations));
    }
    ProblemReading reading = read_problem(in);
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
    out.x = start.x.empty() ? std::vector<double>(at(n), 0.0) : start.x;
    out.multipliers.assign(at(m), 0.0);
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
            const double v = finite(out.x[at(j)]) ? out.x[at(j)] : 0.0;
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
    Solve(p, options, out, layer, guard).run(start);
    return out;
}

HVEN_KERNEL_NOINLINE KernelResult solve_with_own_layer(const KernelInput &in,
                                                       const KernelStart &start,
                                                       const KernelOptions &options,
                                                       cert::SolveFpGuard &guard) {
    basis::BasisLayer layer(options.basis);
    return solve_guarded(in, start, options, layer, guard);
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
    case KernelReason::kFeasibilityUncertified:
        return "feasibility_uncertified";
    case KernelReason::kFpEnvironmentUnsupported:
        return "fp_environment_unsupported";
    case KernelReason::kBoxContractViolation:
        return "box_contract_violation";
    case KernelReason::kBasis:
        return "basis";
    }
    return "none";
}

KernelResult find_feasible_point(const KernelInput &in, const KernelStart &start,
                                 const KernelOptions &options) {
    cert::SolveFpGuard guard; // first, and no arithmetic here
    return solve_with_own_layer(in, start, options, guard);
}

KernelResult find_feasible_point(const KernelInput &in, const KernelStart &start,
                                 const KernelOptions &options, basis::BasisLayer &layer) {
    cert::SolveFpGuard guard;
    return solve_guarded(in, start, options, layer, guard);
}

} // namespace hven::detail::kernel
