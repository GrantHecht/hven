// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// unproved_infeasibility.h -- the kInfeasible exit of a fixture without bounds whose linearized
// rows contradict each other only when the slopes cancel exactly, which doubles do not give (the
// circle and the line: x / |x| against (1, 1) at |x_i| = 1 / sqrt(2)).

#pragma once

#include <gtest/gtest.h>

#include <hven/sqp/sqp_solver_types.h>

namespace hven::test_support {

/// @brief kInfeasible at a point that passed restoration's first-order test (the second-order
///        check ran and did not refute it), with SolveResult::infeasibility_certified false: the
///        linearized constraints are not proved to have no solution.
inline ::testing::AssertionResult stationary_and_unproved(const SqpResult &r) {
    if (r.status == SolveStatus::kInfeasible && r.stop_reason == StopReason::kNone &&
        !r.infeasibility_certified &&
        (r.infeasibility_second_order == SecondOrderCheckState::kPassed ||
         r.infeasibility_second_order == SecondOrderCheckState::kLimited)) {
        return ::testing::AssertionSuccess();
    }
    return ::testing::AssertionFailure()
           << "status " << static_cast<int>(r.status) << ", certified " << r.infeasibility_certified
           << ", second-order state " << static_cast<int>(r.infeasibility_second_order) << ": "
           << r.message;
}

} // namespace hven::test_support
