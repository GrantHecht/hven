// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// same_members.h -- two structs member by member, doubles by their bits. The members are named by a
// structured binding, so a new one stops the build until it is named here.

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/core/types.h>
#include <hven/detail/qp/kernel/feasibility_kernel.h>

namespace hven::test_support {

template <class T> decltype(auto) compared(const T &v) {
    if constexpr (std::is_same_v<T, double>) {
        return std::bit_cast<std::uint64_t>(v);
    } else if constexpr (std::is_same_v<T, Vec> || std::is_same_v<T, std::vector<double>>) {
        std::vector<std::uint64_t> out;
        for (decltype(v.size()) i = 0; i < v.size(); ++i) {
            out.push_back(std::bit_cast<std::uint64_t>(v[i]));
        }
        return out;
    } else {
        return (v);
    }
}

// The members of two std::tie's; a failure names the struct and the member's number, from 0.
template <class Tie> void expect_same_members(const Tie &a, const Tie &b, const char *what) {
    [&]<std::size_t... I>(std::index_sequence<I...>) {
        (
            [&] {
                EXPECT_TRUE(compared(std::get<I>(a)) == compared(std::get<I>(b)))
                    << what << ", member " << I;
            }(),
            ...);
    }(std::make_index_sequence<std::tuple_size_v<Tie>>{});
}

// A struct of counts and nothing else: all of it, without a list of its members.
template <class T> void expect_same_counts(const T &a, const T &b, const char *what) {
    static_assert(std::has_unique_object_representations_v<T> &&
                  sizeof(T) % sizeof(std::int64_t) == 0);
    using Counts = std::array<std::int64_t, sizeof(T) / sizeof(std::int64_t)>;
    EXPECT_EQ(std::bit_cast<Counts>(a), std::bit_cast<Counts>(b)) << what;
}

inline auto members(const detail::kernel::OptimalityCounters &o) {
    const auto &[starts, iterations, held, released, released_held, released_sides, releases_undone,
                 price_weight_reset, steps, capped_steps, exact_line_models, curvature_exact_zero,
                 barred_candidate_skipped, unsound_exchanges, repaired_columns, exit_refactorized,
                 exit_refactorized_withdrawn, exit_refactorized_status, exit_refactorized_end,
                 directions_renewed, undecided_column_solves, undecided_resolved_by_solve,
                 reentries, steps_exact_descent, steps_booked, step_ascent_hi, ascent_unbounded,
                 releases_turned, turned_run_max, releases_again, releases_refused,
                 releases_repeated, releases_refused_after_return, releases_unpaid, second_ledgers,
                 releases_unrecorded, ledger_lines, ledger_stretches, ledger_steps,
                 ledger_comparisons, ledger_other_places, ledger_milestones, ledger_switched_on,
                 ledger_on_at, releases_unread, ends_beyond_exact_limit, multiplier_refinements,
                 refinements_kept, refinements_failed, releases_put_back, far_corrections,
                 far_sides, far_undecided, far_small_pivots, far_pivot_min, far_pivot_max,
                 unbounded_withheld, ray_exact, ray_length, ray_fall] = o;
    return std::tie(
        starts, iterations, held, released, released_held, released_sides, releases_undone,
        price_weight_reset, steps, capped_steps, exact_line_models, curvature_exact_zero,
        barred_candidate_skipped, unsound_exchanges, repaired_columns, exit_refactorized,
        exit_refactorized_withdrawn, exit_refactorized_status, exit_refactorized_end,
        directions_renewed, undecided_column_solves, undecided_resolved_by_solve, reentries,
        steps_exact_descent, steps_booked, step_ascent_hi, ascent_unbounded, releases_turned,
        turned_run_max, releases_again, releases_refused, releases_repeated,
        releases_refused_after_return, releases_unpaid, second_ledgers, releases_unrecorded,
        ledger_lines, ledger_stretches, ledger_steps, ledger_comparisons, ledger_other_places,
        ledger_milestones, ledger_switched_on, ledger_on_at, releases_unread,
        ends_beyond_exact_limit, multiplier_refinements, refinements_kept, refinements_failed,
        releases_put_back, far_corrections, far_sides, far_undecided, far_small_pivots,
        far_pivot_min, far_pivot_max, unbounded_withheld, ray_exact, ray_length, ray_fall);
}

} // namespace hven::test_support
