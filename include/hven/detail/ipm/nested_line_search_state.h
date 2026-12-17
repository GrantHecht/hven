// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <Eigen/Core>

namespace hven::detail {

/// The line-search state of an active nested l1 restoration phase, owned by the solver and
/// written only while one is active (Waechter & Biegler 2006 Sec. 3.3; Ipopt's restoration
/// problem). The phase's line search tests the restoration subproblem's barrier function along
/// the WHOLE condensed direction -- primal, slack and the eliminated elastic pairs at one step
/// length -- so every trial and the commit take the elastic steps at the same fraction the primal
/// block carries.
struct NestedLineSearchState {
    /// The fraction-to-boundary factors applied to the direction's primal (x, s) and inequality-
    /// multiplier blocks by the last max_primal_dual_step on the direction under test (times a
    /// rollback cap): the elastic pairs (n, p) move by alpha * primal_fraction * (dn, dp) and their
    /// multipliers by alpha * dual_fraction * (dz_n, dz_p), at every trial and at the commit.
    double primal_fraction = 1.0;
    double dual_fraction = 1.0;
    /// The current iterate's elastic constraint residual c + n - p (equality rows, then
    /// inequality rows completed by the trial evaluator's slack reset), so the current
    /// infeasibility the ladder compares against is the trial's measure at alpha = 0 -- not the
    /// condensed right-hand side r~ the KKT rows carry.
    Eigen::VectorXd current_cons;
};

} // namespace hven::detail
