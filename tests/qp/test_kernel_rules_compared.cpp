// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The four rules for the row sides (KernelOptions: crossed_rows_as_two, row_limit_margin,
// derive_sides, move_row_sides) are for solves that have no answer without them. Here every problem
// is solved without them and with them, phase 1 alone and both phases:
//   - no row whose sides cross, and phase 1 has an answer without them: the same end, the same
//     iterations and the same x, bit for bit. Two exceptions, both counted: a proof by one of the
//     rules may come at an earlier optimum, and the optimality phase may go on differently where it
//     returned to phase 1 and that found no answer without the rules;
//   - a row whose sides cross is read otherwise by the first rule: as two rows, where it had one
//   side
//     in the middle, or was refused if the sides cross by more than the tolerance. So every answer
//     can change, and a changed one is judged by exact arithmetic on the caller's own sides: a
//     feasible point is lost only if it missed one of them by more than the tolerance, a new one
//     meets both, a new "no point exists" has a proof, and only a refusal of crossed sides gives
//     way;
//   - of the solves without an answer some get one.

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <string>
#include <vector>

#include <fmt/format.h>
#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/feasibility_kernel.h>
#include <hven/detail/qp/kernel/optimality_phase.h>

#include "qp/support/basis_test_support.h"
#include "qp/support/exact_data.h"
#include "qp/support/kernel_random_problems.h"
#include "qp/support/kernel_test_support.h"
#include "qp/support/known_answers.h"

namespace {

using namespace hven::detail::kernel;
namespace known = hven::known_answers;
using hven::kernel_test::Qp;

KernelOptions without_the_rules() {
    KernelOptions o;
    o.crossed_rows_as_two = false;
    o.row_limit_margin = false;
    o.derive_sides = false;
    o.move_row_sides = false;
    return o;
}

bool has_a_crossed_row(const KernelInput &in) {
    for (std::size_t i = 0; i < in.row_lower.size(); ++i) {
        if (in.row_lower[i] > in.row_upper[i]) {
            return true;
        }
    }
    return false;
}

bool same_end(const KernelResult &a, const KernelResult &b) {
    return a.status == b.status && a.reason == b.reason;
}
bool same_bits(const std::vector<double> &a, const std::vector<double> &b) {
    return a.size() == b.size() &&
           (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(double)) == 0);
}
bool same_solve(const KernelResult &a, const KernelResult &b) {
    return same_end(a, b) && a.iterations == b.iterations && same_bits(a.x, b.x);
}
// By a rule, and before the solve without the rules came to its own proof.
bool proved_earlier(const KernelResult &before, const KernelResult &after) {
    return before.status == KernelStatus::kInfeasible && same_end(before, after) &&
           after.iterations < before.iterations &&
           after.proofs.limit_margin + after.derived_sides.certified > 0;
}

struct Tally {
    int answered = 0;
    int crossed = 0;
    int unanswered = 0;
    int now_feasible = 0;
    int now_infeasible = 0;
    int earlier = 0;
    int second_visits = 0;     ///< both phases: phase 1 had no answer when it was entered again
    int asked_again = 0;       ///< both phases: other iterations to the same end
    int crossed_lost = 0;      ///< feasible, and now without an answer
    int crossed_refuted = 0;   ///< feasible, and now infeasible
    int crossed_found = 0;     ///< refused for its sides, and now feasible
    int crossed_proved = 0;    ///< the same, and now infeasible with a proof
    int crossed_undecided = 0; ///< the same, and now without an answer

    // `box` is the problem in the box that a proof is read against.
    void solve(const KernelInput &in, const KernelStart &start, const Qp &box) {
        const KernelResult before = find_feasible_point(in, start, without_the_rules());
        Qp derived = box;
        KernelOptions o;
        o.trace = [&derived](const TraceEvent &e) {
            if (e.kind == TraceKind::kDerivedLower) {
                derived.lower[static_cast<std::size_t>(e.label)] = e.value;
            } else if (e.kind == TraceKind::kDerivedUpper) {
                derived.upper[static_cast<std::size_t>(e.label)] = e.value;
            }
        };
        const KernelResult after = find_feasible_point(in, start, o);
        const auto name = [](const KernelResult &r) {
            return fmt::format("{} after {}", to_string(r.reason), r.iterations);
        };
        SCOPED_TRACE(name(before) + ", with the rules " + name(after));
        const bool feasible = before.status == KernelStatus::kFeasible;
        if (!feasible && before.status != KernelStatus::kInfeasible) {
            ++unanswered;
            now_feasible += after.status == KernelStatus::kFeasible ? 1 : 0;
            now_infeasible += after.status == KernelStatus::kInfeasible ? 1 : 0;
            return;
        }
        if (has_a_crossed_row(in)) {
            ++crossed;
            if (same_end(before, after)) {
                return;
            }
            if (feasible) {
                EXPECT_GT(before.row_violation_abs, in.feasibility_tolerance);
            } else {
                EXPECT_EQ(before.reason, KernelReason::kCrossedBounds);
            }
            if (after.status == KernelStatus::kFeasible) {
                ++crossed_found;
                EXPECT_TRUE(hven::kernel_test::accepts(in, after.x, after.snapped, true));
            } else if (after.status == KernelStatus::kInfeasible) {
                ++(feasible ? crossed_refuted : crossed_proved);
                const Qp &read = after.derived_sides.certified == 1 ? derived : box;
                EXPECT_TRUE(read.proves_infeasible(after.multipliers, in.feasibility_tolerance));
            } else {
                ++(feasible ? crossed_lost : crossed_undecided);
            }
            return;
        }
        ++answered;
        if (proved_earlier(before, after)) {
            ++earlier;
            return;
        }
        EXPECT_TRUE(same_solve(before, after));
        const KernelResult both_before = minimize(in, start, without_the_rules());
        const KernelResult both_after = minimize(in, start);
        SCOPED_TRACE("both phases: " + name(both_before) + ", with the rules " + name(both_after));
        if (both_before.reason == KernelReason::kInfeasibleUncertified) {
            ++second_visits;
            return;
        }
        // The factors can be fresh with the rules and updated without them; a label that cannot
        // go on is then asked once more.
        EXPECT_TRUE(same_end(both_before, both_after) && same_bits(both_before.x, both_after.x));
        asked_again += both_before.iterations != both_after.iterations ? 1 : 0;
        EXPECT_TRUE(same_bits(both_before.row_multipliers, both_after.row_multipliers));
        EXPECT_TRUE(same_bits(both_before.bound_multipliers, both_after.bound_multipliers));
    }

    void record() const {
        testing::Test::RecordProperty("answered", answered);
        testing::Test::RecordProperty("crossed", crossed);
        testing::Test::RecordProperty("unanswered", unanswered);
        testing::Test::RecordProperty("now_feasible", now_feasible);
        testing::Test::RecordProperty("now_infeasible", now_infeasible);
        testing::Test::RecordProperty("proved_earlier", earlier);
        testing::Test::RecordProperty("second_visits", second_visits);
        testing::Test::RecordProperty("asked_again", asked_again);
        testing::Test::RecordProperty("crossed_lost", crossed_lost);
        testing::Test::RecordProperty("crossed_refuted", crossed_refuted);
        testing::Test::RecordProperty("crossed_found", crossed_found);
        testing::Test::RecordProperty("crossed_proved", crossed_proved);
        testing::Test::RecordProperty("crossed_undecided", crossed_undecided);
    }
};

// The problems of FeasibilityKernel.RandomProblemsNearTheLimit, each with a small integer cost.
TEST(KernelRulesCompared, NearTheLimitAnAnswerStays) {
    hven::basis_test::Draw draw(hven::kernel_test::kLimitSeed);
    hven::basis_test::Draw costs(7);
    Tally tally;
    for (int c = 0; c < hven::kernel_test::kLimitProblems; ++c) {
        SCOPED_TRACE(fmt::format("problem {}", c));
        hven::kernel_test::LimitProblem p = hven::kernel_test::next_limit_problem(draw, c);
        for (double &v : p.q.cost) {
            v = static_cast<double>(costs.below(9) - 4);
        }
        tally.solve(p.input(), p.start, p.q.within(p.trust_radius));
    }
    tally.record();
    // Most problems have an answer; few that do come back to phase 1 without one.
    EXPECT_GT(tally.answered, hven::kernel_test::kLimitProblems / 2);
    EXPECT_LT(tally.second_visits, tally.answered / 100);
    EXPECT_LT(tally.asked_again, tally.answered / 1000);
    EXPECT_GT(tally.crossed, 0);
    // These sides cross by less than the tolerance, and hardly an answer changes.
    EXPECT_LT(tally.crossed_lost, tally.crossed / 100);
    EXPECT_GT(tally.now_feasible, 0);
    EXPECT_GT(tally.now_infeasible, 0);
}

// The same problems, with every crossed row crossed by one to two tolerances: without the first
// rule none of them has a point, with it many do.
TEST(KernelRulesCompared, RowsCrossedByMoreThanTheToleranceAreReadAsTwo) {
    hven::basis_test::Draw draw(hven::kernel_test::kLimitSeed);
    hven::basis_test::Draw widths(8);
    Tally tally;
    for (int c = 0; c < hven::kernel_test::kLimitProblems; ++c) {
        SCOPED_TRACE(fmt::format("problem {}", c));
        hven::kernel_test::LimitProblem p = hven::kernel_test::next_limit_problem(draw, c);
        if (!has_a_crossed_row(p.input())) {
            continue;
        }
        for (std::size_t i = 0; i < p.q.row_lower.size(); ++i) {
            const Index width = widths.below(9);
            if (p.q.row_lower[i] > p.q.row_upper[i]) {
                p.q.row_lower[i] =
                    hven::exact_data::Sum()
                        .add(p.q.row_upper[i])
                        .add(p.feasibility_tolerance, static_cast<double>(10 + width), 0.1)
                        .nearest();
            }
        }
        tally.solve(p.input(), p.start, p.q.within(p.trust_radius));
    }
    tally.record();
    EXPECT_GT(tally.crossed, 0);
    EXPECT_GT(tally.crossed_found, 0);
    EXPECT_GT(tally.crossed_proved, 0);
}

// Linear and quadratic problems whose answer is known.
TEST(KernelRulesCompared, OnKnownProblemsAnAnswerStays) {
    constexpr int kEach = 100;
    Tally tally;
    int problems = 0;
    for (const known::Family family : known::kFamilies) {
        for (const known::Truth truth : known::kTruths) {
            for (int k = 0; k < kEach; ++k) {
                SCOPED_TRACE(
                    fmt::format("{} {} {}", known::name_of(family), known::name_of(truth), k));
                const known::Problem p = known::make_problem(family, truth, k);
                const known::Stored stored(p);
                tally.solve(stored.input(), KernelStart{}, Qp(p.a, p.sides, p.box));
                ++problems;
            }
        }
    }
    tally.record();
    EXPECT_GT(tally.answered, problems / 2);
    EXPECT_LT(tally.second_visits, tally.answered / 100);
    EXPECT_GT(tally.now_infeasible, 0);
}

} // namespace
