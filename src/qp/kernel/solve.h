// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// solve.h -- private to src/qp/kernel/. One solve of the QP kernel: its state and the declarations
// of its parts, whose definitions are divided among the translation units of this directory. The
// phases share the point, the labels, the shifts, the tolerances and the basis layer.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

#include <hven/detail/core/stop_poll.h>
#include <hven/detail/qp/dual_factors.h>
#include <hven/detail/qp/kernel/derived_sides.h>
#include <hven/detail/qp/kernel/farkas_verifier.h>
#include <hven/detail/qp/kernel/feasibility_kernel.h>
#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/kernel/kernel_arithmetic.h>
#include <hven/detail/qp/kernel/kernel_problem.h>
#include <hven/detail/qp/kernel/kernel_workspace.h>
#include <hven/detail/qp/kernel/multiplier_bound.h>
#include <hven/detail/qp/kernel/optimality_ratio.h>
#include <hven/detail/qp/kernel/ray_certificate.h>
#include <hven/detail/qp/kernel/reduced_hessian_run.h>

#include "build_mode.h"
#include "optimality_state.h"

namespace hven::detail::kernel {

using basis::BasisReason;
using basis::LayerEvent;
using basis::LayerOutcome;

inline constexpr double kInf = std::numeric_limits<double>::infinity();
// Of the optimality tolerance: reduced costs and slopes of phase 1.
inline constexpr double kSlopeFactor = 10.0;
inline constexpr Index kResetsAtOptimum = 2; // rounds_of_an_iteration() counts with it

inline std::size_t at(Index i) { return static_cast<std::size_t>(i); }

inline double inside(double v, double lower, double upper) {
    return std::min(std::max(v, lower), upper);
}

// The floating-point mode of the solve is gone: nothing computed since the last test counts.
struct ModeLost {};
// A row's activity, or the way to one of its sides, overflowed at a point that is finite. The point
// stands.
struct NonfiniteRow {};

// A solve that did not pass its check, or numbers that are not finite. Every other reason of the
// basis layer is a defect or a limit.
[[nodiscard]] bool solve_failed(basis::BasisReason reason);

// The vectors of a solve that are as long as the problem. A workspace keeps their storage.
struct SolveVectors {
    struct Violation {
        Index label;
        NonbasicSide side;
        double residual;
    };
    struct Candidate {
        double size; // of the reduced cost
        Index label;
        double direction;
    };

    std::vector<Index> released_;      // slacks of rows with equal sides that a release freed
    std::vector<double> layer_upper_;  // by label; see layer_box()
    std::vector<std::uint8_t> failed_; // by row: it failed row_test_
    std::vector<double> rows_met_at_;  // x where rows_met_ was read
    std::vector<double> x_;
    std::vector<NonbasicSide> side_;  // by label, read where nonbasic
    std::vector<double> shift_;       // by row, read where working: its activity minus its side
    std::vector<double> target_;      // side + shift
    std::vector<double> activity_;    // A x, always that of x_: see refresh_activity()
    std::vector<double> cost_;        // of the sum of infeasibilities, by label
    std::vector<Violation> violated_; // by increasing label
    std::vector<signed char> beyond_; // by label: -1 below its lower side, +1 above its upper one
    std::vector<TraceEvent> held_;    // see holding_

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
    std::vector<Candidate> candidates_;
    // Of the start and the end of a solve.
    std::vector<double> given_;
    std::vector<LabelState> chosen_;
    StartingLabels labels_; // the start's
    std::vector<double> report_lower_;
    std::vector<double> report_upper_;
    std::vector<cert::Standing> before_;
    std::vector<cert::Standing> now_;
    std::vector<double> tested_y_;
    std::vector<double> tested_z_;
    std::vector<Index> free_;

    // All of them. One that is missing is allocated anew in each solve, and nothing else.
    [[nodiscard]] auto all() {
        return std::tie(released_, layer_upper_, failed_, rows_met_at_, x_, side_, shift_, target_,
                        activity_, cost_, violated_, beyond_, held_, rhs_, row_side_, row_mark_,
                        pi_, by_position_, rate_, d_, x_new_, deviation_, box_lower_, box_upper_,
                        clamped_, sides_, sides_at_, breakpoints_, change_, candidates_, given_,
                        chosen_, labels_.state, labels_.side, report_lower_, report_upper_, before_,
                        now_, tested_y_, tested_z_, free_);
    }
};

struct KernelWorkspace::Impl {
    ProblemReading reading;
    ProblemBuffers buffers;
    SolveVectors vectors;
    OptimalityState optimality; // its vectors, and the storage of its ledger and its factor
    ReleaseLedger phase1;       // the storage of that of phase 1
    KernelResult result;        // the same
    CrashWork crash;            // the storage of the choice of the start
    cert::CapsWork caps;        // that of the tests of the finished point
};

class Solve : private SolveVectors {
  public:
    // The problem's box changes if snapped pairs are opened.
    Solve(KernelProblem &problem, const KernelOptions &options, KernelResult &result,
          basis::BasisLayer &layer, cert::SolveFpGuard &guard, KernelWorkspace::Impl &kept)
        : p_(problem), options_(options), out_(result), count_(result.counters), layer_(layer),
          guard_(guard), n_(problem.cols), m_(problem.rows),
          threshold_(kSlopeFactor * problem.optimality_tolerance),
          dual_tolerance_(kCertificateStationarityFactor * problem.optimality_tolerance),
          delta_min_(problem.smallest_tolerance()),
          nonfinite_removed_(layer.factor().counters().repair_nonfinite_removed),
          solves_before_(layer.factor().counters().solves), memory_(kept) {
        exchange_vectors();
        layer_upper_ = problem.upper;
    }
    ~Solve() { exchange_vectors(); }
    Solve(const Solve &) = delete;
    Solve &operator=(const Solve &) = delete;

    // With `optimize` the optimality phase follows a feasible end.
    void run(const KernelStart &start, bool optimize);
    // Instead of a run: whether the answer that `other` returns is certified, read by itself.
    bool certifies(const Solve &other);

  private:
    // kReentry: from the optimality phase back to phase 1.
    enum class Next { kGoOn, kNewIteration, kReentry, kEnd };
    enum class Answer { kStepped, kNewIteration, kEnd, kFeasible, kBarred, kOptimum };
    enum class ResetKind { kSequenceEnd, kOptimum };
    enum class Opening { kNothing, kOpened, kEnd };
    enum class Correction { kKept, kGivenUp, kEnd };
    // Mostly of the optimality phase. kDone: the iteration is over. kAgain: the factors were made
    // anew, so the choice is too. kGoOn: the part asked for is done.
    // kAllRefused: as kTerminal, but there are labels to release, and the ledger refuses each of
    // them, or their step could not be made and an end cannot do without it.
    enum class Work { kGoOn, kDone, kAgain, kTerminal, kAllRefused, kUnbounded, kEnd };
    enum class Move { kNothing, kMade, kEnd };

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
    // An end that has passed the four tests, with the sides that they have read. Whatever is
    // written after it leaves it as it is.
    struct KeptEnd {
        std::vector<double> x;
        std::vector<LabelState> state;
        std::vector<NonbasicSide> side;
        std::vector<double> shift;
        std::vector<double> lower; // by label, as the solve had them
        std::vector<double> upper;
        std::vector<double> delta_lower;
        std::vector<double> delta_upper;
        std::vector<SnappedPair> snapped;
        std::optional<BeforeMove> before_move;
        std::vector<double> row_multipliers;
        std::vector<double> bound_multipliers;
        FinishedPoint finished;
        BasisReason basis_reason;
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

    // At the begin the vectors, empty until then, get the storage that is kept, and give it back at
    // the end. No element goes along.
    void exchange_vectors() noexcept;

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
    // What phase 1 works to. No verdict rests on it.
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
    // True: the caller has asked for the end, and the solve has ended.
    bool stopped() {
        if (!stop_flag_set(options_.stop)) {
            return false;
        }
        end(KernelStatus::kIterationLimit, KernelReason::kStopRequested);
        return true;
    }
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
    void callers_row_sides(std::vector<double> &lower, std::vector<double> &upper) const;
    void report_rows();
    void judge_rows(bool met);
    void report_holders();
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
    // As read_place(), ledger_refuses() and write_release(), for a label that moves in phase 1.
    bool read_phase1_place();
    bool phase1_refuses(Index l);
    void write_phase1_release(Index l);
    // The candidates of a pricing pass, by label. True: a barred label would have been one.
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
    [[nodiscard]] std::span<const LabelState> states() const { // of every label, in the same way
        return started_ ? layer_.states() : std::span<const LabelState>(out_.labels.state);
    }
    [[nodiscard]] Index superbasic_limit() const {
        return two_.on ? options_.superbasic_limit : basis::kNoSuperbasicLimit;
    }
    [[nodiscard]] cert::EndPoint end_point_of_step(std::span<const double> x) const;
    [[nodiscard]] double size_in_callers_units(Index l, double multiplier) const;
    // How far a multiplier may be off, by the place that asks (dual_limits.h): m_j, m_j + F_j,
    // 10 m_j + F_j or 10 m_j - 3 F_j. With one scale all four are the same number.
    enum class Reach { kWork, kNewton, kKept, kPassing };
    [[nodiscard]] double limit_of_column(Index j, Reach reach) const;
    // Of a label, for its multiplier in stored units. A slack has the smallest one over the columns
    // of its row that are tested: the limit of each, shared among the rows that lose their
    // multiplier there and divided by the entry. +inf without such a column.
    enum class Share { kAmongDropped, kWhole };
    [[nodiscard]] double limit_of(Index l, Reach reach, Share share) const;
    // Not for a slack whose row is needed in no column: the rows that lose their multiplier have
    // to be beyond the limit of a column together, and this one beyond its share of that.
    [[nodiscard]] bool beyond_tolerance(Index l, double multiplier, Reach reach) const;
    // Whether a label with this multiplier, beyond kWork, speaks against an end if it is left as it
    // is. By column its multiplier and the rows that lose theirs are taken together against
    // `reach`: two labels that are each within it can be beyond it in one column. Of the rows one
    // counts that has more than its share of m_j, so that nothing falls between two of them.
    // kKept: beyond it an answer is not expected. The sizes are added here, and in the exact
    // residual they can cancel. kPassing: within it the end is expected to take the label; what is
    // shown of that stands at cert::passing_limit(). Both decide work only.
    [[nodiscard]] bool counts_against_the_end(Index l, double multiplier,
                                              Reach reach = Reach::kKept) const;
    // When a temporary beyond kWork may be released. One that is refused by the factor brings no
    // bound while the refusal stands: it is held at its minimizer, and the step of each other label
    // moves that. So once held it has its turn when no other label is left. By column it is left as
    // it is if the end takes it, and has its turn last too if it is within the limit of an end. One
    // without curvature is no such label: its step ends at a side as a rule. A slack that has at
    // most its share of m_j in a column is not counted there, as at every end.
    enum class Turn { kNow, kNever, kLast, kLastHeld };
    [[nodiscard]] Turn turn_of(Index l, double multiplier) const;
    // Once: pi_ plus the solution for what the basic columns miss, if one misses by more than its
    // limit. Of the two the one stays whose largest miss, by its limit, is smaller.
    // If the second solve overflows, the first ones stay. After its other failures the factors are
    // not usable, and the solve ends as after the first one.
    Work refine_multipliers();
    // The multiplier of a basic slack is 0, and a solve can leave its rounding there. The tests of
    // the end set it to 0, and what it had then shows in the columns of its row. So here.
    void drop_basic_slacks();
    [[nodiscard]] double largest_basic_miss() const;
    // The limits of the columns and the rows that lose their multiplier, after pi_ was read.
    void read_limits();
    // Those of the columns that belong to a label, at the present gradient and the last pi_.
    void renew_limits(Index l);

    // kEnd or kReentry.
    Next optimality(Index cap);
    // These return false if the solve has ended.
    bool start_optimality();
    void prepare_multipliers(); // what the readings of the gradient and the multipliers need
    bool read_gradient();       // at x, as cost_, with its error and the tolerance of a multiplier
    bool relabel(Index l, LabelState to);
    Next optimality_iteration();
    Next optimality_reset(ResetKind kind);
    // What is to move next: the labels of the reduced factor, or one that is released. Or nothing.
    Work choose();
    // Releases the label that is to move next, or says that there is none. After
    // read_multipliers().
    Work release();
    // Writes two_.place and two_.value. True: labels have been released in this place before.
    bool read_place();
    // Of that place and value; counted.
    bool ledger_refuses(Index l);
    void write_release(Index l);
    // False: it has been taken.
    bool take_second_chance(ReleaseLedger &ledger);
    // Of a label at a side. The two sides of a fixed label are one.
    [[nodiscard]] PlaceKey::Role side_role(Index l) const;
    // The position of the next label to be released in this list.
    [[nodiscard]] std::int64_t first_to_release(std::span<const cert::WeightedAmount> list) const;
    void report_ledger();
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
#ifdef HVEN_TESTING
    void count_round();
#else
    void count_round() {}
#endif
    [[nodiscard]] bool direction_is_old() const;
    // Tries the labels whose sign is open, the first by price_order.h first, until the column solve
    // certifies one: `chosen`, whose direction then stands.
    Work certify_by_solve(std::vector<cert::WeightedAmount> &open,
                          const cert::MultiplierErrorPass &pass, Index &chosen);
    void report_multipliers();
    Work read_multipliers();
    // The direction in which q moves at `rate` and the basis with it; everything else stands. It is
    // not yet conjugate to the labels of the reduced factor.
    Work read_direction(Index q, double rate);
    // A step along the present direction and what follows from it.
    Work follow_direction();
    void read_rates();
    void collect_optimality_sides();
    // The direction meets no side that counted. Are those that the ratio test has passed over real?
    // kGoOn: the answer stands. kAgain: the ratio test is made once more, with two_.far, or the
    // factors were made anew. kDone, kEnd: as elsewhere.
    Work read_far_sides();
    // The next correction, at the direction plus those made. `why` is set
    // (OptimalityCounters::far_undecided) if there is none.
    Work correct_direction(const cert::RaySystem &s, const cert::TwoPartVector &made,
                           std::vector<double> &correction, int &why);
    // False: the answer rests on rows that x misses, and the word may not be said.
    bool report_unbounded();
    // Nothing is left to release (finished_point.cpp). kEnd: the solve has ended, with an answer or
    // without one. kDone: the basis was repaired, and the iteration is over.
    Work judge_finished_point();

    // ---- a way down at the end (second_order_release.cpp) -------------------------------------

    // The point as judge_finished_point() has read it.
    struct FinishedEnd {
        FinishedPoint &finished;
        const std::vector<double> &row_multipliers;
        const std::vector<double> &bound_multipliers;
        BasisReason unread;
    };
    // What the labels asked so far have shown: ways down by curvature, those of length 0 among
    // them, whether another one was not used, and whether every sign and size was decided.
    struct AskedLabels {
        Index ways = 0;
        Index blocked = 0;
        bool seen = false;
        bool complete = true;
    };
    struct WayDown {
        bool blocked = false;
        double length = 0.0; // to the first side
    };
    // At a finished point whose second order is not verified. kTerminal: the point stands, and
    // `finished.search` says what was found. Otherwise a label has been released with its step, or
    // the factors or the labels are others, or the solve has ended.
    Work leave_point(const FinishedEnd &e);
    // Of the weakly held labels those to be asked, in their order.
    [[nodiscard]] std::vector<Index> labels_to_ask(std::span<const Index> weak,
                                                   bool &skipped) const;
    Work ask_label(Index l, bool known, const FinishedEnd &e, AskedLabels &found);
    // Along two_.direction, that of label q, whose curvature is negative: the step to the first
    // side, if every test allows it.
    Work step_down(Index q, bool known, cert::LineModel model, const FinishedEnd &e, WayDown &way);
    Work go_without_side(Index q, const cert::LineModel &model);
    // A variable along which the objective and the rows are constant (cert::empty_column).
    [[nodiscard]] bool is_empty_column(Index l) const;
    // The limit of the multiplier of l in stored units.
    [[nodiscard]] double stored_limit(Index l, Share share) const;
    // An upper bound of how far the label can go along two_.direction before it meets its own other
    // side, in the length of the direction, and a lower bound of its rate. False: unknown.
    bool own_way(Index l, double &way, double &rate) const;
    // Keeps it, unless an earlier one that is kept is no higher.
    void keep_end(const FinishedEnd &e);
    [[nodiscard]] bool replaces_the_kept_end() const;
    // Before the result is written: the kept end, where the last one is no better.
    void give_kept_end();
    // What the finished point says of the second order (FinishedPoint::report), from the labels as
    // `before` has them. kGoOn: the point can be judged; without a solution `unread` says why.
    // kDone: a repair. kEnd: the solve has ended.
    Work factorize_jointly(std::span<const cert::Standing> before, BasisReason &unread);
    // Whether kIndicated becomes kCertified (second_order_certificate.cpp). After give_kept_end().
    void certify_answer() noexcept;
    // The same with an error bound for everything, over the superbasic labels alone. For the
    // certificate (second_order_certificate.cpp).
    Work read_second_order(std::span<const cert::Standing> before, BasisReason &unread);
    // Whether every side at which a label stands holds the finished point: its multiplier, less the
    // error of this pass, is above the limit within which it would count as 0. For a bound it is
    // the one that is returned, for a row that of the solve in the units of the solve; a row whose
    // returned one is 0, dropped by the tests or by rounding, holds nothing. Equal sides and empty
    // columns are not asked.
    [[nodiscard]] bool sides_hold(const cert::MultiplierErrorPass &pass) const;
    // The bound of the error of the multiplier of l, and what all labels share of it.
    [[nodiscard]] cert::MultiplierErrorPass error_pass() const;
    [[nodiscard]] double multiplier_error(const cert::MultiplierErrorPass &pass, Index l) const;
    void read_standing(std::vector<cert::Standing> &out) const;
    // The same if the reduced factor has labels.
    Work correct_reduced_direction(const cert::RaySystem &s, const cert::TwoPartVector &made,
                                   std::vector<double> &correction, int &why);
    // The column that is to enter for the basic label r, of those in two_.columns.
    Work find_entering(Index r, EnteringChoice &choice);
    // The stop is added where x stands.
    Work zero_step(const Stop &stop);
    // The Newton step that a label put back has asked for is not made. It was a question, and may
    // not end the solve: x and everything else is what it was before, and is kept as stationary.
    [[nodiscard]] bool step_was_asked() const { return two_.newton && two_.asked; }
    // The step along the present direction has not been made, and the solve can go on without it:
    // that question, or, by column, a label within its limit, or any Newton step. Its labels stay
    // as they are, the others have their turn, and where none is left the tests of the end read
    // them all. cost_ belongs to the present x. Whether x has moved is not asked: a Newton step can
    // be given up only where it has not, and the caller has to know that. Two places do not ask at
    // all, and the solve still ends there in a Newton step: a side out of reach, and a ray whose
    // report does not stand (ReducedCounters::ends_in_newton_step).
    [[nodiscard]] bool step_may_be_dropped();
    // The carried label had its turn last and has not moved, and the second chance is not taken. It
    // may not end the phase before that: it goes back.
    // Not asked of one that has moved or has passed a side at the length 0: such a one ends the
    // phase as every other label does. No recorded QP is known where that costs the chance.
    [[nodiscard]] bool leaves_the_second_chance() const;
    // The same of the carried label, by its slope along the direction.
    [[nodiscard]] bool slope_is_within(double slope);
    // A Newton step was given up here, and the end needs it: a label of it counts against the end.
    [[nodiscard]] bool newton_step_is_missing() const;
    Work give_up_step();
    // Gives up the step, or puts the carried label back, or holds it if it has moved or has passed
    // a side, and the others have their turn.
    Work drop_step();
    // The label has gone back to what it was without a step: with this x, factor and basis it would
    // do so again. The others have their turn. Not for a label that is held because a side was
    // added: it has not been tried.
    void set_aside(Index l);
    // The carried label was held before its release and has not moved since.
    [[nodiscard]] bool goes_back_to_held() const;
    // Whether a label was put back so at this x, with this factor and basis.
    [[nodiscard]] bool is_set_aside(Index l) const;
    // The label of the stop becomes nonbasic at its side, at the present x.
    Work add_side(const Stop &stop, bool moved);

    // ---- the labels of the reduced factor (reduced_space.cpp) ----------------------------------

    [[nodiscard]] cert::SparseColumns columns() const;
    // After the solves of a series. kGoOn: the basis is what it was. kAgain: so are its labels, but
    // the factors were made anew. kDone: a repair. kEnd: the solve has ended.
    Work settle(const LayerSolver &solver);
    void clear_reduced();
    // The matrix, or a label's place in it, is another one: what was found with it is void.
    void reduced_has_changed();
    // Chooses the first factor if that is due and holds every other superbasic label but the
    // carried one. False: the solve has ended.
    bool hold_superbasics();
    void count_columns(const ReducedRun &run);
    // Forms the matrix if the factor has labels and is lost, or, with `bound`, if the matrix has no
    // bound. kGoOn does not say that there is one now. Otherwise as settle().
    Work form_reduced(bool bound);
    // A factor that an exchange has updated is off by the errors of the updates, for which there is
    // no bound. Ask this before an answer that says no or ends a search. True: the factor was
    // updated and is given up, and the question is to be asked again. Not every such answer asks:
    // optimality_phase.h names those that can rest on an updated factor.
    bool renew_reduced();
    // The same, and the solve ends if there is no factor or no bound: no label may be released.
    Work need_bound();
    // Something that the next step rests on is not known. On fresh factors the point is judged as
    // it stands: what its result says rests on its own tests and on no part of the loop. `what` as
    // in before_end().
    Work stop_undecided(Index ReducedCounters::*cause, EndOf what = EndOf::kTrial);
    [[nodiscard]] bool is_stationary() const;
    void keep_stationary();
    // In the caller's units; by column divided by its limit, +inf without one.
    [[nodiscard]] double largest_reduced_multiplier() const;
    // kGoOn: two_.newton says whether there is a direction, or nothing to do. With two_.asked the
    // step is made for every multiplier but 0, and where it cannot be formed there is nothing to
    // do.
    Work move_reduced();
    // Makes two_.direction, that of q, conjugate to the labels of the factor.
    Work conjugate(Index q);
    // Lets one temporary join whose multiplier is within the tolerance: kDone.
    Work thaw();
    [[nodiscard]] bool may_ask_to_join(Index l) const; // a temporary within the tolerance
    [[nodiscard]] JoinPlace join_place() const;
    void refuse_to_join(Index l, Refusal::Cause cause);
    // Whether the last refusal of l still holds. The one place that says how long one does.
    [[nodiscard]] bool refusal_stands(Index l) const;
    // The same, and it was the answer of a pivot or of a trial. Without curvature there was none.
    [[nodiscard]] bool may_not_join(Index l) const;
    // Before an answer that leaves temporaries is taken, once in an iteration and on the factors
    // that it was read on: drops each refusal that is of other labels of the factor or of another
    // basis than the present ones. True: there was one, and the choice is to be made again. A label
    // that could join and is held costs a proof at the end, and nothing else.
    bool ask_a_last_time();
    // Forms the matrix over the labels of the factor and l. As settle(); only with kGoOn something
    // is said of l. A solve that fails, on factors that still stand, is the end of the trial and
    // not of the solve: found.failed, with kGoOn or kAgain. A wrong solution that no factorization
    // mends leaves no usable factors, so that it ends the solve as elsewhere.
    Work run_trial(Index l, JoinTrial &found);
    // What run_trial() makes of the run over these labels, the last ones of them new.
    Work finish_trial(ReducedRun &&run, std::span<const Index> labels, LayerSolver &solver,
                      JoinTrial &found);
    void join_with(JoinTrial &&found); // after a trial with a factor
    // The last test of such a label: it joins only if the trial has a bound and a factor. So no
    // label that joins here takes the bound away. kDone: it has joined. kGoOn: refused, and
    // everything is as it was. Otherwise as settle(), and nothing is said of it.
    Work try_to_join(Index l);
    // Of the labels that were held, bring no bound and have no other beside them that could be
    // released: two with a common term come nearer to their minimizer in alternating steps, by the
    // same factor in each round. Those that had their turn, l first, join together if there is a
    // factor over them, also without a bound. That is given up here alone, where each label with
    // work has had its turn, or is refused or put back after the second chance. After the step
    // another one can have work again, and then the bound is missing. A held label that asks for no
    // step stays. In the two longest rows of the recorded QPs there was no factor with those, and
    // one without them. As try_to_join(); kGoOn: no factor, or no room.
    Work join_together(Index l);
    void pass_over(Index l); // because the factor is full
    // The carried label has reached the minimizer along its line. It joins after the same trial if
    // there is room, or is held if it brings no bound. A label is released only where the factor
    // has a bound or no label, and only the carried label takes the bound away, when it enters the
    // basis. So the bound stands here too. The test build checks it here, and not at each step.
    Work join_carried();
    Work try_carried();
#ifdef HVEN_TESTING
    void check_gradient() const; // cost_ is that of the present x, to the bit
    void check_bound() const;    // there is one, or the factor has no label
#endif
    // The carried direction with the side of l added; `row` as direction_past_side() has it.
    // `stays`: there is one. Before the label or the basis changes.
    Work turn_carried(Index l, std::span<const double> row, bool &stays);
    bool hold_carried();
    void report_reduced();

    KernelProblem &p_;
    const KernelOptions &options_;
    KernelResult &out_;
    KernelCounters &count_;
    basis::BasisLayer &layer_;
    cert::SolveFpGuard &guard_;
    Index n_;
    Index m_;
    double threshold_;      // of a reduced cost and of the slope of phase 1
    double dual_tolerance_; // of a multiplier of the optimality phase at scale 1
    double delta_min_;
    Index nonfinite_removed_; // the layer's count before this solve
    Index solves_before_;     // likewise
    bool started_ = false;    // the layer holds this solve's labels
    std::optional<KeptEnd> kept_;
    bool given_back_ = false; // the result is that end, and its labels are in the result
    bool opening_tried_ = false;

    bool release_used_ = false; // never cleared
    bool optimize_ = false;     // the optimality phase follows
    // The releases of phase 1, over all its visits. Place, value and iteration are those at which a
    // label was chosen; the line is written with them when the step is made. The value is the sum
    // of the violations at x. No descent of it is certified, so no step is counted and only the
    // values are compared.
    struct Phase1Releases {
#ifdef HVEN_TESTING
        ReleaseLedger ledger{testing::OptimalityPhaseSeam::ledger_lines,
                             testing::OptimalityPhaseSeam::free_releases};
#else
        ReleaseLedger ledger;
#endif
        PlaceKey place;
        cert::ObjectiveRange value{};
        std::vector<double> weight; // of activity_error_weights; empty: not formed yet
        Index iteration = 0;
        std::array<bool, 3> events{}; // that had changed the value when it was last asked for
        bool refused = false; // in the last pricing pass a label was passed over for its line
    };
    Phase1Releases one_;
    std::optional<Saved> saved_;
    bool sides_moved_ = false;                  // never cleared
    std::optional<cert::DerivedSides> derived_; // for certificates only
    Index open_variable_ = -1;                  // DerivedSideCounters
    std::optional<Refused> refused_;            // the last one, for limit_absent()
    std::optional<BeforeMove> before_move_;     // while the moved sides are in force
    cert::EndPoint end_point_;
    cert::RowTest row_test_;
    // cert::rows_within_tolerance() has passed the caller's rows at this x, in the tests of a
    // finished point. The caller's rows and the tolerance do not change in a solve.
    bool rows_met_ = false;

    Index iterations_ = 0;
#ifdef HVEN_TESTING
    Index rounds_ = 0; // of either phase, an iteration has at least one
#endif
    Index k_ = 0;
    Index length_ = kExpandLength;
    Index zero_run_ = 0;

    bool holding_ = false; // events wait until the step they belong to is complete
    bool finishing_ = false;
    // The entering label while x has moved it and the exchange it needs is not made.
    Index moved_entering_ = -1;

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
    bool passed_over_ = false; // the pass tried a label, or the ledger refused one

    Index phase1_iterations_ = 0; // over all visits
    OptimalityState two_;

    KernelWorkspace::Impl &memory_;
};

} // namespace hven::detail::kernel
