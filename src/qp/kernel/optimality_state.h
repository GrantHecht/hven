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
    // What that label was before, for an end that finds no step of positive length: x has not moved
    // then, and the label is put back.
    basis::Index released = -1;
    basis::LabelState released_from = basis::LabelState::kNonbasic;
    bool moved = false;

    std::vector<double> gradient_error; // by label, of cost_; 0 for a slack
    double tolerance = 0.0;             // of a multiplier in the caller's units, at the present x
    double largest_entry = 0.0;         // of H
    std::vector<double> column_norm;    // by structural, of the stored columns, rounded up
    basis::Index longest_column = 0;
    std::vector<double> weight; // by label (price_rule.h)

    // Work space.
    std::vector<double> product; // H d
    std::vector<double> product_error;
    std::vector<double> multiplier; // by label
    std::vector<cert::WeightedAmount> sides;
};

} // namespace hven::detail::kernel
