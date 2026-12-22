// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// optimality_state.h -- private to src/qp/kernel/. What the optimality phase keeps between and
// within its iterations, beside the state it shares with the feasibility phases (solve.h).

#include <vector>

#include <hven/detail/qp/kernel/basis_layer.h>
#include <hven/detail/qp/kernel/price_order.h>

namespace hven::detail::kernel {

struct OptimalityState {
    bool on = false; // the phase is running, or has ended the solve

    // The superbasic label that has been released, or -1, and the direction it moves in: `entry` is
    // its own rate, +1 or -1, `direction` that of every structural. They stay until a side is added
    // or a repair changes the basis.
    basis::Index carried = -1;
    double entry = 0.0;
    std::vector<double> direction;
    int undecided_steps = 0; // in a row, along this direction
    // The labels that stopped a step whose rounding cost more than it gained, since the last reset.
    std::vector<basis::Index> booked;
    // What that label was before, for an end that finds no step of positive length: x has not moved
    // then, and the label is put back.
    basis::Index released = -1;
    basis::LabelState released_from = basis::LabelState::kNonbasic;
    bool moved = false;
    // The factors the direction was formed with, and whether it is to be formed anew.
    basis::Index factorization = 0;
    basis::Index updates = 0;
    bool renew = false;

    std::vector<double> gradient_error; // by label, of cost_; 0 for a slack
    double tolerance = 0.0;             // of a multiplier in the caller's units, at the present x
    double largest_entry = 0.0;         // of H
    std::vector<double> column_norm;    // by structural, of the stored columns, rounded up
    basis::Index longest_column = 0;
    std::vector<double> weight; // by label (price_rule.h)

    // The multipliers of the last evaluation, stored units, 0 where no side is held; empty if there
    // was none since the phase last began.
    std::vector<double> evaluated;

    // Work space.
    std::vector<double> product; // H d
    std::vector<double> product_error;
    std::vector<double> multiplier; // by label
    std::vector<double> residual;   // of the multipliers' equations, by basic position
    // Labels whose multiplier is beyond the tolerance: temporaries and nonbasic ones, each with a
    // certified sign or with an open one.
    std::vector<cert::WeightedAmount> held;
    std::vector<cert::WeightedAmount> held_open;
    std::vector<cert::WeightedAmount> sides;
    std::vector<cert::WeightedAmount> sides_open;
};

} // namespace hven::detail::kernel
