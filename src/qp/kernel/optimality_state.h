// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// optimality_state.h -- private to src/qp/kernel/. What the optimality phase keeps between and
// within its iterations, beside the state it shares with the feasibility phases (solve.h).

#include <cstdint>
#include <optional>
#include <tuple>
#include <utility>
#include <vector>

#include <hven/detail/qp/kernel/basis_layer.h>
#include <hven/detail/qp/kernel/dual_limits.h>
#include <hven/detail/qp/kernel/optimality_phase_seam.h>
#include <hven/detail/qp/kernel/optimality_ratio.h>
#include <hven/detail/qp/kernel/price_order.h>
#include <hven/detail/qp/kernel/ray_certificate.h>
#include <hven/detail/qp/kernel/reduced_factor.h>
#include <hven/detail/qp/kernel/reduced_hessian.h>
#include <hven/detail/qp/kernel/reduced_reuse.h>
#include <hven/detail/qp/kernel/release_ledger.h>
#include <hven/detail/qp/kernel/search_direction.h>

namespace hven::detail::kernel {

// Where a label was refused: the factors of the basis, and the counts of OptimalityState.
struct JoinPlace {
    basis::Index factorization = 0;
    basis::Index exchanges = 0;
    basis::Index left = 0;
    basis::Index joined = 0;
    friend bool operator==(const JoinPlace &, const JoinPlace &) = default;
};

// Why a superbasic label may not join the factor without a move. Neither the matrix nor its errors
// contain x, so a refusal outlives every step. A label that joins the others does not end it
// either: the old matrix is a part of the new one, and no error bound gets smaller.
struct Refusal {
    enum class Cause : std::uint8_t {
        kNone,
        kNoCurvature,   // none is certified along its direction beside the others
        kWithTheOthers, // the test of its pivot, or the trial
        kOwnColumn      // the error of its own column, whatever other labels there are
    };
    Cause cause = Cause::kNone;
    JoinPlace at;
    JoinPlace counted; // the last place at which it was counted as an older one
};

// What the run over the labels of the factor and one more has found.
struct JoinTrial {
    bool passed = false; // a bound and a factor: they are those of the enlarged one
    bool failed = false; // it was not finished, because a solve has failed
    Refusal::Cause cause = Refusal::Cause::kWithTheOthers; // if not
    cert::ReducedFactor factor{0};
    cert::KeptBound kept;
};

// How the last label came into the factor whose matrix has had no bound since.
enum class Joined : std::uint8_t {
    kNone,     // there is a bound, or no label
    kTested,   // in the first choice, through a test of its pivot
    kTogether, // with others that each bring no bound
};
// Bits of OptimalityState::no_room.
inline constexpr std::uint8_t kPassedOver = 1;  // it found the factor full
inline constexpr std::uint8_t kRefusedOnce = 2; // the same at the minimizer along its line
// There it brought no bound, and was held in place of taking away that of the others. So it is each
// time. Between two of its releases with the same held labels and sides the objective has fallen
// for certain, or the ledger refuses the second one, but for what the ledger lets pass: one
// repetition, all that comes after the second chance has cleared it, and all while it is full.
inline constexpr std::uint8_t kHeld = 4;

// In exact arithmetic one full Newton step ends at the minimizer over the labels of the factor; the
// other two are room for rounding. A factor of rounding noise lets every step fall a little,
// without end, so that another one needs the bound that shows the matrix to be positive definite.
inline constexpr int kFullNewtonSteps = 3;

// In exact arithmetic the multipliers of these labels are 0 after one full step. If after several
// the largest is not even down to this part of what it was at the last one, only rounding is left,
// however good the bound of the curvature: at an x of 1e31 every step has a certified descent and
// changes nothing.
inline constexpr double kNewtonGain = 0.5;

struct OptimalityState {
    bool on = false; // the phase is running, or has ended the solve

    // Every superbasic label is in the factor or is the carried one; all others are held as
    // temporaries. `curvature` is a lower bound of the smallest eigenvalue of the matrix M that
    // belongs to the present basis and the labels of the factor, with a unit for each of them, not
    // of the factor itself, which can be lost while the bound stands. Not defined: nothing is
    // known, and then no label may be released and none may join. Where a label from elsewhere
    // enters the basis, the bound is kept if the computed rates are all 0, which rounding can give
    // for a matrix that has changed: then it can be wrong. No certificate reads it.
    cert::ReducedFactor reduced{0};
    cert::KeptBound curvature;
    // Of the runs over M. It must not outlive this solve: the numbers by which it knows the factors
    // do not tell two problems apart.
    ReducedReuse reuse;
    Joined joined = Joined::kNone;
    bool start_reduced = false; // the first factor is to be chosen
    int newton_steps = 0;       // full ones since the labels of the factor, the basis or, by a
                                // reset, x changed
    double newton_size = 0.0;   // largest multiplier of these labels before the last of them
    // A label just released was put back because its direction led uphill off its side. The next
    // iteration makes the Newton step, however small the multipliers of these labels are; `asked`
    // is set in that iteration.
    bool ask_newton = false;
    bool asked = false;
    // Of the Newton step: the answer "stationary" was given at this x, for these labels and
    // factors. A release ends it, new labels of the factor, a reset, a step that is made, new
    // factors of the basis and, by column, the second chance.
    bool stationary = false;
    basis::Index stationary_factorization = 0;
    basis::Index stationary_updates = 0;
    // By label: may not join without a move, as long as Solve::refusal_stands().
    std::vector<Refusal> refused;
    // How often the labels of the factor and the basis have changed, for `refused`.
    basis::Index labels_joined = 0;
    basis::Index labels_left = 0;
    basis::Index exchanges = 0;
    // Where the last run over the labels of the factor had no bound: there another one has none
    // either.
    std::optional<JoinPlace> no_bound_at;
    // In this iteration the older refusals were dropped before its answer was taken.
    bool last_question = false;
    // By label: it has gone back without a step, or its step cannot be made here. Whether an end
    // needs it is asked at the choice. The mark holds like `stationary` for one x, one set of
    // labels of the factor and one factorization, but a release does not clear it: the other labels
    // have their turn.
    std::vector<std::uint8_t> set_aside;
    bool aside = false; // some are, and it holds
    // For the report: how often x has changed, by label the count at which it went back so last.
    basis::Index moves_of_x = 0;
    std::vector<basis::Index> went_back_at;
    basis::Index aside_factorization = 0;
    basis::Index aside_updates = 0;
    bool only_aside = false; // of the last choice: they alone, and no refused label, forbid an end
    std::vector<std::uint8_t> no_room; // by label, never cleared
    // A turn lasts until something else happens than the release of a label that was held: another
    // one is released, a side is added, the second chance is taken. By label the turn in which it
    // was released last as one of these, and the turn in which no factor was found over those that
    // had theirs.
    basis::Index turn = 0;
    std::vector<basis::Index> had_its_turn;
    basis::Index no_factor_in = -1;

    // The superbasic label that has been released, or -1. `direction` is by label, 0 at every
    // label that does not move: that of the carried label, whose own rate is +1 or -1, conjugate to
    // the labels of the factor; or, if `newton` is set, the Newton direction on these. The first
    // stays until a side is added or a repair changes the basis, the second for one step.
    basis::Index carried = -1;
    bool newton = false;
    std::vector<double> direction;
    int undecided_steps = 0; // in a row, along this direction
    // The label that the search for a way down has asked last, and its solves so far.
    basis::Index asked_last = -1;
    basis::Index search_solves = 0;
    // The labels that stopped a step whose rounding cost more than it gained, since the last reset.
    std::vector<basis::Index> booked;
    // What that label was before, for an end that finds no step of positive length: x has not moved
    // then, and the label is put back.
    basis::Index released = -1;
    basis::LabelState released_from = basis::LabelState::kNonbasic;
    bool moved = false;
    bool released_last = false; // there was no other to release, but perhaps the second chance
    basis::Index last_of_iteration = -1; // the label of which this was so in this iteration
    TurnedRun turned_run;
    // The releases of the whole solve, but for the second chance. `place` and `value` are those of
    // the present choice: the working sides and the held labels, and the objective.
#ifdef HVEN_TESTING
    ReleaseLedger ledger{testing::OptimalityPhaseSeam::ledger_lines,
                         testing::OptimalityPhaseSeam::free_releases};
#else
    ReleaseLedger ledger;
#endif
    // The second chance, one in a solve, of the phase that needs it first: an empty ledger, and
    // until the next real step the smallest label is released and the smallest one stops a step.
    bool second_chance_used = false;
    bool smallest_label = false;
    PlaceKey place;
    cert::ObjectiveRange value{};
    // The factors the direction was formed with, and whether that of the carried label is to be
    // formed anew. INVARIANT: `renew` only with carried >= 0. So the carried label is given up in
    // one way alone, by let_go().
    basis::Index factorization = 0;
    basis::Index updates = 0;
    bool renew = false;
    // There is no carried label any more. Returns what it was, or -1.
    basis::Index let_go() {
        renew = false;
        return std::exchange(carried, -1);
    }

    // Sides that the ratio test had passed over and that belong to the direction: they count for
    // the rest of the iteration, as long as the direction stays.
    std::vector<cert::RealSide> far;
    // Upper bounds of the slope and of the curvature along the direction that no side stopped.
    double slope_hi = 0.0;
    double curvature_hi = 0.0;

    std::vector<double> gradient_error; // by label, of cost_; 0 for a slack
    double tolerance = 0.0;             // of a multiplier in the caller's units, at the present x
    double largest_entry = 0.0;         // of H
    // By column, in place of `tolerance`. By structural, of the last evaluation of the multipliers:
    // the limits, and of the rows that the tests of the end would give the multiplier 0, sum |a_ij
    // y_i| and their number.
    std::vector<cert::ColumnLimit> limit;
    std::vector<double> dropped_sum;
    std::vector<basis::Index> dropped_count;
    // The same sum with |d_j|, unless that has the right sign for the side of a nonbasic column.
    std::vector<double> left_over;
    std::vector<double> column_norm; // by structural, of the stored columns, rounded up
    basis::Index longest_column = 0;
    std::vector<double> weight; // by label (price_rule.h)

    // The multipliers of the last evaluation, stored units, 0 where no side is held; empty if there
    // was none since the phase last began.
    std::vector<double> evaluated;

    // Work space.
    std::vector<std::uint8_t> side_counts; // by hard side of the ratio test: whatever its rate
    std::vector<cert::RayLabel> role;      // by label
    std::vector<double> whole_direction;   // by label
    std::vector<double> correction;        // of it, by label: the sum of those made
    std::vector<double> correction_low;    // its second part (cert::TwoPartVector)
    std::vector<double> next_correction;
    std::vector<double> price; // the multipliers of the corrected direction, by row
    std::vector<double> price_low;
    std::vector<double> next_price;
    std::vector<double> no_price;        // 0 by row
    std::vector<double> omega_basic;     // residuals by basic position
    std::vector<double> omega_reduced;   // by label of the factor
    std::vector<double> omega;           // both by label
    std::vector<EnteringColumn> columns; // that can take the place of a basic label
    std::vector<double> factor_entries;  // of these, the entries of the labels of the factor
    std::vector<double> product;         // H d
    std::vector<double> product_error;
    std::vector<double> multiplier; // by label
    std::vector<double> residual;   // of the multipliers' equations, by basic position
    // Labels whose multiplier is beyond the tolerance: temporaries and nonbasic ones, each with a
    // certified sign or with an open one.
    std::vector<cert::WeightedAmount> held;
    std::vector<cert::WeightedAmount> held_open;
    std::vector<cert::WeightedAmount> sides;
    std::vector<cert::WeightedAmount> sides_open;
    // Temporaries that may not join, for the time when no other label is left: those that have not
    // been held at a minimizer, and those that have.
    std::vector<cert::WeightedAmount> last;
    std::vector<cert::WeightedAmount> last_open;
    std::vector<cert::WeightedAmount> held_again;
    std::vector<cert::WeightedAmount> held_again_open;
    std::vector<cert::WeightedAmount> had_turn; // of these, those that had their turn
    std::vector<cert::WeightedAmount> had_turn_open;

    DirectionWork direction_work;

    // All vectors. One that is missing is allocated anew in each solve, and nothing else.
    [[nodiscard]] auto all() {
        return std::tuple_cat(
            direction_work.all(),
            std::tie(refused, set_aside, went_back_at, no_room, had_its_turn, direction, booked,
                     far, gradient_error, limit, dropped_sum, dropped_count, left_over, column_norm,
                     weight, evaluated, side_counts, role, whole_direction, correction,
                     correction_low, next_correction, price, price_low, next_price, no_price,
                     omega_basic, omega_reduced, omega, columns, product, product_error, multiplier,
                     residual, held, held_open, sides, sides_open, last, last_open, held_again,
                     held_again_open, had_turn, had_turn_open));
    }
};

} // namespace hven::detail::kernel
