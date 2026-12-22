// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// solve.h -- private to src/qp/kernel/. One solve of the QP kernel: its state and the declarations
// of its parts, whose definitions are divided among the translation units of this directory. The
// phases share the point, the labels, the shifts, the tolerances and the basis layer.

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <vector>

#include <hven/detail/qp/kernel/derived_sides.h>
#include <hven/detail/qp/kernel/farkas_verifier.h>
#include <hven/detail/qp/kernel/feasibility_kernel.h>
#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/kernel/kernel_arithmetic.h>
#include <hven/detail/qp/kernel/multiplier_bound.h>
#include <hven/detail/qp/kernel/optimality_ratio.h>

#include "build_mode.h"
#include "optimality_state.h"

namespace hven::detail::kernel {

using basis::BasisReason;
using basis::LayerEvent;
using basis::LayerOutcome;

inline constexpr double kInf = std::numeric_limits<double>::infinity();
// Of the optimality tolerance: reduced costs and slopes.
inline constexpr double kSlopeFactor = 10.0;
inline constexpr Index kResetsAtOptimum = 2;

inline std::size_t at(Index i) { return static_cast<std::size_t>(i); }

// Read from the bit pattern, so that no fast-math mode can fold a check away.
inline bool finite(double v) {
    return ((std::bit_cast<std::uint64_t>(v) >> 52U) & 0x7ffU) != 0x7ffU;
}

inline double inside(double v, double lower, double upper) {
    return std::min(std::max(v, lower), upper);
}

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

    // With `optimize` the optimality phase follows a feasible end.
    void run(const KernelStart &start, bool optimize);

  private:
    // kReentry: from the optimality phase back to phase 1.
    enum class Next { kGoOn, kNewIteration, kReentry, kEnd };
    enum class Answer { kStepped, kNewIteration, kEnd, kFeasible, kBarred, kOptimum };
    enum class ResetKind { kSequenceEnd, kOptimum };
    enum class Opening { kNothing, kOpened, kEnd };
    enum class Correction { kKept, kGivenUp, kEnd };
    // Mostly of the optimality phase. kDone: the iteration is over. kAgain: the factors were made
    // anew, so the choice is too. kGoOn: the part asked for is done.
    enum class Work { kGoOn, kDone, kAgain, kTerminal, kUnbounded, kEnd };
    enum class Move { kNothing, kMade, kEnd };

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
        bool sides_moved; // the row sides had been moved before
    };
    // The stored row sides before they were moved, by row.
    struct BeforeMove {
        std::vector<double> lower;
        std::vector<double> upper;
    };
    // The rows of a certificate as the verifier reads them, with their weights.
    struct WeightedRows {
        std::vector<int> outer{0};
        std::vector<int> inner;
        std::vector<double> values;
        std::vector<double> side;
        std::vector<double> weight;
        [[nodiscard]] cert::CsrView view(Index cols) const;
    };
    // A certificate that was refused, with its weighted tolerances, where the second margin does
    // not exist. It was read against the derived sides.
    struct Refused {
        WeightedRows equality;
        WeightedRows inequality;
        double least;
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
    [[nodiscard]] cert::ScaledRows rows_with(std::span<const double> lower,
                                             std::span<const double> upper) const {
        return {p_.row_start, p_.col_index, p_.row_values, lower, upper, p_.exponent};
    }
    // The rows as phase 1 has them, but never at moved sides. A crossed pair is at its value or,
    // once opened, its range.
    [[nodiscard]] cert::ScaledRows rows() const {
        return before_move_ ? rows_with(before_move_->lower, before_move_->upper)
                            : rows_with(std::span<const double>(p_.lower).subspan(at(n_)),
                                        std::span<const double>(p_.upper).subspan(at(n_)));
    }
    [[nodiscard]] cert::ScaledRows caller_rows() const {
        return rows_with(p_.caller_lower, p_.caller_upper);
    }
    // For the test behind every verdict.
    [[nodiscard]] cert::RowTest read_rows(std::span<const double> x,
                                          std::span<std::uint8_t> failed) const {
        return cert::read_rows(p_.crossed_rows_as_two ? caller_rows() : rows(), x,
                               p_.feasibility_tolerance, failed);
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
    // The only way to kFeasible, right after both tests have passed at x; before the optimality
    // phase, once the release has been used, also if only cert::read_end_point has.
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
    void phase1(Index cap);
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
    [[nodiscard]] cert::FarkasInput farkas_input(const WeightedRows &equality,
                                                 const WeightedRows &inequality) const;
    [[nodiscard]] bool limit_absent() const;
    void derive_sides();
    // Gives the snapped pairs their whole ranges, once in a solve.
    Opening open_pairs();

    // ---- the move of the row sides (row_sides.cpp) -------------------------------------------

    // At an optimum that the move would answer. kGoOn: it stands. kAgain: it was read with updated
    // factors, which are now made anew. kDone: that has repaired the basis, and the iteration is
    // over. kEnd: it has failed and has ended the solve.
    Work freshen_optimum();
    // Once in a solve, and only after open_pairs(): anything else is a defect and ends the solve as
    // one. Phase 1 goes on, unless nothing has changed.
    Move move_row_sides();
    void undo_move();
    void limit_tolerances(std::span<double> lower, std::span<double> upper) const;
    void return_to_caller_sides(); // of the labels and shifts of the result
    void count_move();

    // ---- the optimality phase (optimality_phase.cpp) ------------------------------------------

    [[nodiscard]] LabelState state(Index l) const { // the layer needs a row
        return started_ ? layer_.state(l) : out_.labels.state[at(l)];
    }
    [[nodiscard]] Index superbasic_limit() const {
        return two_.on ? options_.superbasic_limit : basis::kNoSuperbasicLimit;
    }
    [[nodiscard]] cert::EndPoint end_point_of_step(std::span<const double> x) const;
    [[nodiscard]] double size_in_callers_units(Index l, double multiplier) const;
    [[nodiscard]] bool beyond_tolerance(Index l, double multiplier) const;

    // kEnd or kReentry.
    Next optimality(Index cap);
    // These return false if the solve has ended.
    bool start_optimality();
    bool read_gradient(); // at x, as cost_, with its error and the tolerance of a multiplier
    bool relabel(Index l, LabelState to);
    bool hold_superbasics();
    Next optimality_iteration();
    Next optimality_reset(ResetKind kind);
    // Releases the label that is to move next, or says that there is none.
    Work release();
    // The solve ends, or the choice is made again: a label released without a step gets its old
    // state back. Not at the end kUnbounded: the label whose direction that is stays superbasic.
    void undo_release();
    // An end is about to be taken. kGoOn: it stands. Otherwise the factors were not fresh, or the
    // direction was not formed with them, and now they are: kAgain, the work of this iteration
    // starts again; kDone, the iteration is over; kEnd, the factorization failed and has ended the
    // solve. Before that a label that was released without a step gets its old state back, unless
    // the end is an answer that is evaluated once more as it is.
    enum class EndOf { kAnswer, kTrial, kCommittedStep };
    Work before_end(KernelReason reason, EndOf what);
    // before_end(), and if the end stands, that end.
    Work take_end(KernelStatus status, KernelReason reason, EndOf what);
    [[nodiscard]] bool factors_are_updated() const;
    [[nodiscard]] bool direction_is_old() const;
    // Tries the labels whose sign is open, the first by price_order.h first, until the column solve
    // certifies one: `chosen`, whose direction then stands.
    Work certify_by_solve(std::vector<cert::WeightedAmount> &open,
                          const cert::MultiplierErrorPass &pass, Index &chosen);
    void report_multipliers();
    Work read_multipliers();
    // The direction in which q moves at `rate` and the basis with it; everything else stands.
    Work read_direction(Index q, double rate);
    // A step along the carried direction and what follows from it.
    Work follow_direction();
    void read_rates();
    void collect_optimality_sides();
    // The column that is to enter for the basic label r.
    Work find_entering(Index r, EnteringChoice &choice);
    // The label of the stop becomes nonbasic at its side, at the present x.
    Work add_side(const Stop &stop, bool moved);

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
    bool optimize_ = false;           // the optimality phase follows
    std::vector<Index> released_;     // slacks of rows with equal sides that a release freed
    std::vector<double> layer_upper_; // by label; see layer_box()
    std::optional<Saved> saved_;
    bool sides_moved_ = false;                  // never cleared
    std::optional<cert::DerivedSides> derived_; // for certificates only
    Index open_variable_ = -1;                  // DerivedSideCounters
    std::optional<Refused> refused_;            // the last one, for limit_absent()
    std::optional<BeforeMove> before_move_;     // while the moved sides are in force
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

    Index phase1_iterations_ = 0; // over all visits
    OptimalityState two_;
};

} // namespace hven::detail::kernel
