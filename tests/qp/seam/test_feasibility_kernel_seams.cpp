// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The feasibility phases of the QP kernel while the basis solves fail, scripted through
// BasisFactorSeam.

#include <algorithm>
#include <array>
#include <cstddef>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/basis_factor_seam.h>
#include <hven/detail/qp/kernel/feasibility_kernel.h>
#include <hven/detail/qp/kernel/feasibility_kernel_seam.h>
#include <hven/detail/qp/kernel/optimality_phase.h>

#include "qp/support/kernel_test_support.h"

#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#elif defined(__aarch64__)
#include "qp/support/fp_control_aarch64.h"
#endif

namespace {

using namespace hven::detail::kernel;
using hven::detail::basis::BasisReason;
using S = LabelState;
using Side = NonbasicSide;
using hven::kernel_test::end_defect;
using hven::kernel_test::events;
using hven::kernel_test::kInf;
using hven::kernel_test::Qp;
using Seam = hven::detail::testing::BasisFactorSeam;
using KernelSeam = hven::detail::testing::FeasibilityKernelSeam;

constexpr double kNan = std::numeric_limits<double>::quiet_NaN();

class FeasibilityKernelSeams : public ::testing::Test {
  protected:
    void SetUp() override { reset(); }
    void TearDown() override { reset(); }
    static void reset() {
        Seam::reset();
        KernelSeam::reset();
    }

    KernelResult solve(const KernelStart &start = {}) { return solve(q.input(), start); }
    KernelResult solve(const KernelInput &in, const KernelStart &start) {
        KernelOptions o;
        o.max_iterations = limit;
        o.return_to_saved = return_to_saved;
        o.move_row_sides = move_row_sides;
        o.row_limit_margin = row_limit_margin;
        o.refactor_before_end = refactor_before_end;
        if (traced) {
            o.trace = [this](const TraceEvent &e) {
                trace.push_back(e);
                if (on_event) {
                    on_event(e);
                }
            };
        }
        o.basis.max_updates = max_updates;
        KernelResult r = find_feasible_point(in, start, o);
        EXPECT_EQ(end_defect(in, r), "");
        return r;
    }
    // Moves x by `by` before the first test of the end point only.
    static void shift_end_point(std::vector<double> by) {
        KernelSeam::on_end_point = [by, done = false](std::span<double> x) mutable {
            for (std::size_t j = 0; j < x.size() && !done; ++j) {
                x[j] += by[j];
            }
            done = true;
        };
    }

    // x0 >= 5, x1 >= 3: two exchanges, then feasible.
    Qp q{{{1.0, 0.0}, {0.0, 1.0}}, {{5.0, kInf}, {3.0, kInf}}, {{-10.0, 10.0}, {-10.0, 10.0}}};
    std::vector<TraceEvent> trace;
    std::function<void(const TraceEvent &)> on_event;
    Index max_updates = 50;
    Index limit = 0;
    bool return_to_saved = false;
    bool move_row_sides = false;
    bool refactor_before_end = true;
    bool row_limit_margin = false; // it would end some of these solves before their event
    bool traced = true;
};

TEST_F(FeasibilityKernelSeams, WithoutAFault) {
    const KernelResult r = solve();
    ASSERT_EQ(r.status, KernelStatus::kFeasible);
    EXPECT_EQ(r.x, (std::vector<double>{5.0, 3.0}));
    EXPECT_EQ(r.iterations, 3);
    EXPECT_EQ(r.counters.phase1_pricing_restarts, 0);
}

// The direction of the second iteration is spoiled on updated factors. The layer refactorizes, and
// the pass begins again from the multipliers.
TEST_F(FeasibilityKernelSeams, ARefactorizationRestartsThePricingPass) {
    bool updated = false;
    bool spoiled = false;
    Seam::on_update = [&](Seam::Update &) { updated = true; };
    Seam::on_solve = [&](Seam::Solve kind, std::span<double> out) {
        if (kind == Seam::Solve::kForward && updated && !spoiled) {
            spoiled = true;
            out[0] = kNan;
        }
    };
    const KernelResult r = solve();
    ASSERT_TRUE(spoiled);
    ASSERT_EQ(r.status, KernelStatus::kFeasible);
    EXPECT_EQ(r.x, (std::vector<double>{5.0, 3.0}));
    EXPECT_EQ(r.iterations, 3);
    EXPECT_EQ(r.counters.phase1_pricing_restarts, 1);
    EXPECT_EQ(r.counters.phase1_pricing_solves, 3);
    EXPECT_EQ(r.counters.phase1_pricing_solves_max, 1);
    // The same label is tried again after the restart.
    const auto tried = events(trace, TraceKind::kEnter);
    ASSERT_EQ(tried.size(), 3U);
    EXPECT_EQ(tried[1].label, tried[2].label);
    EXPECT_EQ(tried[1].iteration, tried[2].iteration);
}

// A direction that is never finite is a failure of the solve, not of the entering label.
TEST_F(FeasibilityKernelSeams, ADirectionThatIsNotFiniteEndsTheSolve) {
    bool begun = false; // the solves of the start are left alone
    on_event = [&](const TraceEvent &e) { begun = begun || e.kind == TraceKind::kIteration; };
    Seam::on_solve = [&](Seam::Solve kind, std::span<double> out) {
        if (begun && kind == Seam::Solve::kForward) {
            out[0] = kNan;
        }
    };
    const KernelResult r = solve();
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kBasis);
    EXPECT_EQ(r.basis_reason, BasisReason::kNonfiniteSolve);
    EXPECT_EQ(r.iterations, 1);
    EXPECT_EQ(r.counters.phase1_ineligible_nonfinite, 0);
    EXPECT_EQ(r.x, (std::vector<double>{0.0, 0.0}));
}

// Seven rows x_i >= 1, one exchange in each iteration. The factorization that five updates make due
// finds the first column dependent, where the expanding sequence ends too: the repair costs no
// iteration, the reset comes next, and then the iteration is counted once.
TEST_F(FeasibilityKernelSeams, ARepairBeforeAnIterationIsNotCounted) {
    constexpr std::size_t kRows = 7;
    std::vector<std::vector<double>> rows(kRows, std::vector<double>(kRows, 0.0));
    for (std::size_t i = 0; i < kRows; ++i) {
        rows[i][i] = 1.0;
    }
    q = Qp(rows, std::vector<Qp::Sides>(kRows, {1.0, kInf}),
           std::vector<Qp::Sides>(kRows, {-10.0, 10.0}));
    max_updates = 5;
    int updates = 0;
    bool answered = false;
    Seam::on_update = [&](Seam::Update &) { ++updates; };
    Seam::on_factorize = [&](const Seam::Request &r) -> std::optional<Seam::FactorAnswer> {
        if (updates != 5 || answered || r.object != Seam::Object::kWorking) {
            return std::nullopt;
        }
        answered = true;
        return Seam::FactorAnswer{Seam::Status::kSingular, {{0, 0}}};
    };
    const KernelResult r = solve();
    ASSERT_TRUE(answered);
    ASSERT_EQ(r.status, KernelStatus::kFeasible);
    EXPECT_EQ(r.iterations, 8);
    EXPECT_EQ(r.counters.resets_a, 1);
    std::vector<TraceEvent> there;
    for (const TraceEvent &e : trace) {
        if (e.kind == TraceKind::kRepair || e.kind == TraceKind::kReset ||
            (e.kind == TraceKind::kIteration && e.iteration == 6)) {
            there.push_back(e);
        }
    }
    ASSERT_EQ(there.size(), 3U);
    EXPECT_EQ(there[0].kind, TraceKind::kRepair);
    EXPECT_EQ(there[0].iteration, 5);
    EXPECT_EQ(there[0].step, 5);
    EXPECT_EQ(there[1].kind, TraceKind::kReset);
    EXPECT_EQ(there[1].iteration, 5);
    EXPECT_EQ(there[2].kind, TraceKind::kIteration);
    EXPECT_EQ(there[2].step, 1);
}

// The seeded factorization fails: every row gets its slack, and what is held stays held.
TEST_F(FeasibilityKernelSeams, ASeedWithoutAFactorizationStartsWithTheSlacks) {
    KernelStart start;
    start.kind = StartKind::kSeeded;
    start.labels = {{S::kSuperbasic, S::kNonbasic, S::kNonbasic, S::kSuperbasic},
                    {Side::kLower, Side::kUpper, Side::kLower, Side::kLower}};
    for (const Seam::Status status : {Seam::Status::kNonFinite, Seam::Status::kOutOfStorage}) {
        trace.clear();
        Seam::on_select = [status] { return std::optional(status); };
        const KernelResult r = solve(start);
        ASSERT_EQ(r.status, KernelStatus::kFeasible);
        EXPECT_EQ(r.counters.seed_crash_failed, 1);
        EXPECT_EQ(r.x, (std::vector<double>{5.0, 10.0}));
        // The first row did not work at the start: it is reached by a step.
        EXPECT_EQ(events(trace, TraceKind::kStep).size(), 1U);
        EXPECT_EQ(r.labels.state[1], S::kNonbasic);
    }
    Seam::reset();
    trace.clear();
    const KernelResult r = solve(start);
    EXPECT_EQ(r.counters.seed_crash_failed, 0);
    EXPECT_TRUE(events(trace, TraceKind::kStep).empty());
}

// The library names a row or a column of the seeded factorization that does not exist, or one
// twice.
TEST_F(FeasibilityKernelSeams, ASeedWithAWrongPositionEndsWithTheReasonOfTheBasis) {
    KernelStart start;
    start.kind = StartKind::kSeeded;
    start.labels = {{S::kSuperbasic, S::kNonbasic, S::kNonbasic, S::kSuperbasic},
                    {Side::kLower, Side::kUpper, Side::kLower, Side::kLower}};
    const auto wrong = std::to_array<std::function<void(Seam::Positions &)>>({
        [](Seam::Positions &at) { at.row.front() = 1 << 20; },
        [](Seam::Positions &at) { at.column.front() = 1 << 20; },
        [](Seam::Positions &at) { at.row.front() = -(1 << 20); },
        [](Seam::Positions &at) { at.column.front() = -(1 << 20); },
    });
    for (const auto &make : wrong) {
        bool first = true;
        Seam::on_positions = [&](Seam::Positions &at) {
            if (std::exchange(first, false)) {
                make(at);
            }
        };
#ifdef NDEBUG
        const KernelResult r = solve(start);
        EXPECT_FALSE(first);
        EXPECT_EQ(r.status, KernelStatus::kNumericalError);
        EXPECT_EQ(r.reason, KernelReason::kBasis);
        EXPECT_EQ(r.basis_reason, BasisReason::kLuContractViolation);
        EXPECT_EQ(r.counters.seed_crash_failed, 0);
#else
        EXPECT_DEATH((void)solve(start), "contract");
#endif
    }
}

// Once the start is made, the second multiplier gets an error that the test of a solve lets pass
// and that points at a side that does not exist, also in the last solve, whose multipliers are the
// ones returned. That entry is 0 there, and the rest is a proof by itself.
TEST_F(FeasibilityKernelSeams, AWeightOnASideThatDoesNotExistIsRemoved) {
    q = Qp({{1.0, 0.0}, {0.0, 1.0}}, {{5.0, kInf}, {-5.0, kInf}}, {{0.0, 1.0}, {-1.0, 1.0}});
    bool begun = false;
    bool spoiled = false; // the last one
    on_event = [&](const TraceEvent &e) { begun = begun || e.kind == TraceKind::kIteration; };
    Seam::on_solve = [&](Seam::Solve kind, std::span<double> out) {
        if (kind == Seam::Solve::kTranspose) {
            spoiled = begun && out[1] == 0.0;
            out[1] = spoiled ? -1e-10 : out[1];
        }
    };
    const KernelResult r = solve();
    EXPECT_TRUE(spoiled);
    ASSERT_EQ(r.reason, KernelReason::kFarkasCertificate);
    EXPECT_NE(r.multipliers[0], 0.0);
    EXPECT_EQ(r.multipliers[1], 0.0);
    EXPECT_TRUE(q.proves_infeasible(r.multipliers));
}

// Two rows in two free variables, 2.01 tolerances apart: the certificate fails for want of the
// second margin, before the move and after it. If the multipliers after the move are not finite,
// there is no last certificate, and the one before does not speak for it.
TEST_F(FeasibilityKernelSeams, OnlyTheLastCertificateIsReported) {
    q = Qp({{1.0, 1.0}, {1.0, 1.0}}, {{-kInf, 0.0}, {2.01e-9, kInf}},
           {{-kInf, kInf}, {-kInf, kInf}});
    move_row_sides = true;
    row_limit_margin = true;
    for (const bool spoil : {false, true}) {
        SCOPED_TRACE(spoil);
        bool moved = false;
        on_event = [&](const TraceEvent &e) { moved = moved || e.kind == TraceKind::kSidesMoved; };
        KernelSeam::on_multipliers = [&](std::span<double> pi, bool) {
            if (spoil && moved) {
                std::fill(pi.begin(), pi.end(), kNan);
            }
        };
        const KernelResult r = solve();
        ASSERT_TRUE(moved);
        EXPECT_EQ(r.reason, KernelReason::kInfeasibleUncertified);
        EXPECT_EQ(r.derived_sides.refused_end, 1);
        EXPECT_EQ(r.derived_sides.limit_absent, spoil ? 0 : 1);
    }
}

// ---- the correction of an end point ----------------------------------------------------------

// The model of these numbers is exact fractions. x0 is at 0; x1 and the slack of the second row are
// basic; 5 x1 = 52895107. x1 is moved up by 2^-26 (rows of the caller times 1) or 2^-20 (the first
// row times 2^-10): the violation is 76 tolerances where 36 are allowed, or 4.7 of 1.03, and the
// relative test passes. The correction restores x1 bitwise. That is as near as a double comes,
// 2^-29 from the row of the caller times 1: phase 1 has done its work, and the point is no feasible
// one. The stored rows are the caller's times 2^-3, and 2^7 for the small one: with the caller's
// row in place of the stored one, or both in the caller's units, the step would be wrong.
TEST_F(FeasibilityKernelSeams, ACorrectionReturnsAWorkingRowToItsSide) {
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.labels = {{S::kNonbasic, S::kBasic, S::kNonbasic, S::kBasic},
                    std::vector<Side>(4, Side::kLower)};
    for (const bool small : {false, true}) {
        reset();
        trace.clear();
        const double unit = small ? 0x1p-10 : 1.0;
        const double by = small ? 0x1p-20 : 0x1p-26;
        q = Qp({{unit, 5.0 * unit}, {5.0, -1.0}},
               {{52895107.0 * unit, 52895107.0 * unit}, {-kInf, 8698455.0 + 3.0 * 0x1p-9}},
               {{0.0, 0x1p25}, {0.0, 0x1p25}});
        const double x1 = 10579021.4;
        start.x = {0.0, x1};
        shift_end_point({0.0, by});
        const KernelResult r = solve(start);
        ASSERT_EQ(r.status, small ? KernelStatus::kFeasible : KernelStatus::kNumericalError);
        EXPECT_EQ(r.reason, small ? KernelReason::kNone : KernelReason::kFeasibilityUncertified);
        EXPECT_EQ(r.within_rounding_only, small ? 0 : 1);
        EXPECT_EQ(r.x, (std::vector<double>{0.0, x1}));
        EXPECT_EQ(r.iterations, 1);
        EXPECT_EQ(r.counters.final_corrections, 1);
        EXPECT_EQ(r.counters.final_corrections_repaired, 1);
        EXPECT_EQ(r.counters.rows_released, 0);
        const auto tests = events(trace, TraceKind::kRowTest);
        ASSERT_EQ(tests.size(), 2U);
        EXPECT_EQ(tests[0].label, 2);
        EXPECT_NEAR(tests[0].value, small ? 4.658431862480938e-9 : 76.36845111846924e-9, 1e-20);
        EXPECT_NEAR(tests[1].value, small ? 1.8189894e-12 : 1.8626451e-9, 1e-16);
        const auto done = events(trace, TraceKind::kCorrection);
        ASSERT_EQ(done.size(), 1U);
        EXPECT_EQ(done[0].value, 2.0);
        EXPECT_LT(std::abs(r.shift[0]), 1e-9);
    }
}

// Two working rows whose scales have opposite signs and whose entries are no powers of two; the
// solution is (1, 2). Both rows and both columns take part in the correction.
TEST_F(FeasibilityKernelSeams, ACorrectionSolvesWithTheStoredRows) {
    const std::vector<std::vector<double>> a{{3e3, 5e3}, {7e-4, -3e-4}};
    q = Qp(a, {{13e3, 13e3}, {7e-4 - 6e-4, 7e-4 - 6e-4}}, {{-10.0, 10.0}, {-10.0, 10.0}});
    const std::vector<int> exponent = read_problem(q.input()).problem.exponent;
    ASSERT_LT(exponent[0], 0);
    ASSERT_GT(exponent[1], 0);
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.labels = {{S::kBasic, S::kBasic, S::kNonbasic, S::kNonbasic},
                    std::vector<Side>(4, Side::kLower)};
    shift_end_point({1e-2, -3e-2});
    const KernelResult r = solve(start);
    ASSERT_EQ(r.status, KernelStatus::kFeasible);
    EXPECT_NEAR(r.x[0], 1.0, 1e-14);
    EXPECT_NEAR(r.x[1], 2.0, 1e-14);
    // The first row can keep a rounding error of 13e3 that its limit just allows for.
    EXPECT_GE(r.counters.final_corrections, 1);
    EXPECT_LE(r.counters.final_corrections, 2);
    EXPECT_EQ(r.counters.final_corrections_repaired, 1);
    EXPECT_EQ(r.counters.rows_released, 0);
}

// z - y + 2^-10 w = 0 and -2^-13 w <= 0, y = 1e5. z is moved to 1e5 + 2^-14, and w = -2^-4 would
// make up for it: the largest quotient falls from 5.6e4 to 7.6e3, but the second row, which held,
// fails the relative test. The step is not kept, and x stays bitwise.
TEST_F(FeasibilityKernelSeams, ACorrectionThatLosesTheRelativeTestIsNotKept) {
    q = Qp({{1.0, -1.0, 0x1p-10}, {0.0, 0.0, -0x1p-13}}, {{0.0, 0.0}, {-kInf, 0.0}},
           {{-kInf, kInf}, {1e5, 1e5}, {-kInf, kInf}});
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.x = {1e5, 1e5, 0.0};
    start.labels = {{S::kSuperbasic, S::kNonbasic, S::kBasic, S::kNonbasic, S::kBasic},
                    std::vector<Side>(5, Side::kLower)};
    shift_end_point({0x1p-14, 0.0, 0.0});
    limit = 2; // the solve ends right after the release
    const KernelResult r = solve(start);
    EXPECT_EQ(r.reason, KernelReason::kPhase1Budget);
    EXPECT_EQ(r.x, (std::vector<double>{1e5 + 0x1p-14, 1e5, 0.0}));
    EXPECT_EQ(r.counters.final_corrections, 1);
    EXPECT_EQ(r.counters.final_corrections_repaired, 0);
    EXPECT_EQ(r.counters.rows_released, 1);
    ASSERT_EQ(events(trace, TraceKind::kEndPoint).size(), 1U);
    EXPECT_EQ(events(trace, TraceKind::kCorrection)[0].value, 0.0);
    EXPECT_NEAR(r.row_violation_abs, 0x1p-14, 1e-15);
}

// Every solution is short by 2^-31 of itself, which the check of a solve lets pass. From 1 + 2^-2
// the first attempt leaves 2^-33, which still fails, and the second 2^-64, which is 0 at 1. From
// 1 + 2^40 they leave 2^9 and 2^-22: a third would do, but there is none.
TEST_F(FeasibilityKernelSeams, ACorrectionIsTriedTwiceAtMost) {
    q = Qp({{1.0}}, {{1.0, 1.0}}, {{-0x1p50, 0x1p50}});
    KernelInput in = q.input();
    in.feasibility_tolerance = 0x1p-40;
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.x = {1.0};
    start.labels = {{S::kBasic, S::kNonbasic}, std::vector<Side>(2, Side::kLower)};
    limit = 2; // the solve ends right after a release
    for (const bool far : {false, true}) {
        reset();
        trace.clear();
        KernelSeam::on_end_point = [far](std::span<double> x) {
            x[0] = 1.0 + (far ? 0x1p40 : 0x1p-2);
            Seam::on_solve = [](Seam::Solve kind, std::span<double> out) {
                out[0] *= kind == Seam::Solve::kForward ? 1.0 - 0x1p-31 : 1.0;
            };
        };
        const KernelResult r = solve(in, start);
        const auto done = events(trace, TraceKind::kCorrection);
        ASSERT_EQ(done.size(), 2U);
        EXPECT_EQ(done[0].value, 1.0);
        EXPECT_EQ(done[1].value, far ? 1.0 : 2.0);
        EXPECT_EQ(r.x, (std::vector<double>{far ? 1.0 + 0x1p-22 : 1.0}));
        EXPECT_EQ(r.counters.final_corrections, 2);
        EXPECT_EQ(r.counters.final_corrections_repaired, far ? 0 : 1);
        EXPECT_EQ(r.counters.rows_released, far ? 1 : 0);
        EXPECT_EQ(r.reason, far ? KernelReason::kPhase1Budget : KernelReason::kNone);
    }
}

// Four states that tell one reading of the rule from another. In each the first test of the rows
// fails, the relative one passes, and one correction repairs the point.
KernelStart warm(std::vector<double> x, std::vector<S> state, std::vector<Side> side) {
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.x = std::move(x);
    start.labels = {std::move(state), std::move(side)};
    return start;
}
void place(std::vector<double> at) {
    KernelSeam::after_phase0 = [at](std::span<double> x) {
        std::copy(at.begin(), at.end(), x.begin());
    };
}
void expect_repaired(const KernelResult &r, const std::vector<double> &x, bool met = true) {
    ASSERT_EQ(r.status, met ? KernelStatus::kFeasible : KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, met ? KernelReason::kNone : KernelReason::kFeasibilityUncertified);
    EXPECT_EQ(r.x, x);
    EXPECT_EQ(r.counters.final_corrections, 1);
    EXPECT_EQ(r.counters.final_corrections_repaired, 1);
    EXPECT_EQ(r.counters.rows_released, 0);
}

// x0 <= 1024 and x1 <= 1024 both work, and only the first fails its test. Both are brought to their
// sides, to the sides themselves and not to a point within their limits.
TEST_F(FeasibilityKernelSeams, ACorrectionBringsEveryWorkingRowToItsSide) {
    q = Qp({{1.0, 0.0}, {0.0, 1.0}}, {{-kInf, 1024.0}, {-kInf, 1024.0}},
           {{0.0, 4096.0}, {0.0, 4096.0}});
    const std::vector<Side> upper(4, Side::kUpper);
    place({1024.0 + 0x1p-21, 1024.0 + 0x1p-31});
    expect_repaired(
        solve(warm({1024.0, 1024.0}, {S::kBasic, S::kBasic, S::kNonbasic, S::kNonbasic}, upper)),
        {1024.0, 1024.0});
}

// x0 + x1 = 1024 and x1 <= 1024 + 2^-31. The step leads to x0 = -2^-31. It is made in full and x0
// is put back to 0: a step that ended at the bound would leave x1 where it is.
TEST_F(FeasibilityKernelSeams, ACorrectionIsNotCutAtABound) {
    q = Qp({{1.0, 1.0}, {0.0, 1.0}}, {{1024.0, 1024.0}, {-kInf, 1024.0 + 0x1p-31}},
           {{0.0, 4096.0}, {0.0, 4096.0}});
    place({0.0, 1024.0 + 0x1p-21});
    expect_repaired(solve(warm({0.0, 1024.0}, {S::kBasic, S::kBasic, S::kNonbasic, S::kNonbasic},
                               {Side::kLower, Side::kLower, Side::kLower, Side::kUpper})),
                    {0.0, 1024.0 + 0x1p-31});
}

// x0 <= 1024 works and is off by 2^-21. At its side the other row, which is of size 1e12, is
// violated by 4.9e-4. That is a thousand times as much, but it is 0.7 of that row's limit, where
// the first row was at 477 times its own. These limits are for work; the point is no feasible one.
TEST_F(FeasibilityKernelSeams, ACorrectionIsJudgedByTheLimitsOfTheRows) {
    const double off = 1024.0 + 0x1p-21;
    q = Qp({{1.0, 0.0}, {-1024.0, 1.0}}, {{-kInf, 1024.0}, {-kInf, 0x1p40 - 1024.0 * off}},
           {{0.0, 4096.0}, {0x1p40, 0x1p40}});
    place({off, 0x1p40});
    const KernelResult r =
        solve(warm({1024.0, 0x1p40}, {S::kBasic, S::kNonbasic, S::kNonbasic, S::kBasic},
                   {Side::kLower, Side::kLower, Side::kUpper, Side::kUpper}));
    expect_repaired(r, {1024.0, 0x1p40}, false);
    EXPECT_EQ(r.within_rounding_only, -1); // 2^-53 2^40 is less
    EXPECT_EQ(r.row_violation_abs, 0x1p-11);
    EXPECT_EQ(r.row_violation_row, 1);
}

// x0 + x1 - x2 <= 2^-10 with x1 = x2 = 2^30: summed in double, the row would lose the last bits of
// x0.
TEST_F(FeasibilityKernelSeams, ACorrectionReadsTheRowsExactly) {
    q = Qp({{1.0, 1.0, -1.0}}, {{-kInf, 0x1p-10}},
           {{0.0, 1.0}, {0x1p30, 0x1p30}, {0x1p30, 0x1p30}});
    place({0x1p-10 + 0x1p-19 + 0x1p-30, 0x1p30, 0x1p30});
    expect_repaired(
        solve(warm({0.0, 0x1p30, 0x1p30}, {S::kBasic, S::kNonbasic, S::kNonbasic, S::kNonbasic},
                   {Side::kLower, Side::kLower, Side::kLower, Side::kUpper})),
        {0x1p-10, 0x1p30, 0x1p30});
}

// The first of these states, but every solution from the end point on is far off. The correction is
// to be given up then: one refinement, no factorization, the labels as they were, and a release
// next. THIS IS NOT WHAT HAPPENS TODAY: the layer reacts as in any other solve, and the solve ends.
// The test states today's behaviour, so that it fails as soon as the layer can solve without a
// reaction and the kernel asks for that.
TEST_F(FeasibilityKernelSeams, ACorrectionStillLetsTheLayerReact) {
    q = Qp({{1.0, 0.0}, {0.0, 1.0}}, {{-kInf, 1024.0}, {-kInf, 1024.0}},
           {{0.0, 4096.0}, {0.0, 4096.0}});
    const std::vector<double> at{1024.0 + 0x1p-21, 1024.0 + 0x1p-31};
    KernelSeam::on_end_point = [&](std::span<double> x) {
        std::copy(at.begin(), at.end(), x.begin());
        Seam::on_solve = [](Seam::Solve kind, std::span<double> out) {
            if (kind == Seam::Solve::kForward) {
                out[0] = 1e3;
            }
        };
    };
    const KernelResult r =
        solve(warm({1024.0, 1024.0}, {S::kBasic, S::kBasic, S::kNonbasic, S::kNonbasic},
                   std::vector<Side>(4, Side::kUpper)));
    EXPECT_EQ(r.x, at);
    EXPECT_EQ(r.counters.final_corrections, 1);
    EXPECT_EQ(r.counters.final_corrections_repaired, 0);
    EXPECT_EQ(r.counters.rows_released, 0);    // to be 1
    EXPECT_EQ(r.reason, KernelReason::kBasis); // to be kNone
    EXPECT_EQ(r.basis_reason, BasisReason::kSolveResidual);
    EXPECT_GT(r.factor.ladder_steps, 0); // to be 0
}

// ---- the point put back into its bounds ------------------------------------------------------

// 2 x0 + 4 x3 = -6 holds x3 at its bound 1 while x0 is at its own. x3 is moved one unit below it:
// no step brings it back, because x0 would have to go below its bound. Put back it passes. It stays
// basic, and the row works at its side: the shift it had there is gone.
TEST_F(FeasibilityKernelSeams, ABasicVariableJustOutsideItsBoundIsPutBack) {
    q = Qp({{2.0, 0.0, 0.0, 4.0}, {0.0, 2.0, 1.0, -3.0}}, {{-6.0, -6.0}, {-kInf, 9.0}},
           {{-5.0, 0.0}, {-3.0, 3.0}, {-3.0, 3.0}, {1.0, 2.0}});
    const std::vector<S> labels{S::kNonbasic, S::kNonbasic, S::kNonbasic,
                                S::kBasic,    S::kNonbasic, S::kBasic};
    place({-5.0, -3.0, -3.0, 1.0 - 0x1p-52});
    const KernelResult r =
        solve(warm({-5.0, -3.0, -3.0, 1.0}, labels, std::vector<Side>(6, Side::kLower)));
    ASSERT_EQ(r.status, KernelStatus::kFeasible);
    EXPECT_EQ(r.x, (std::vector<double>{-5.0, -3.0, -3.0, 1.0}));
    EXPECT_EQ(r.labels.state, labels);
    EXPECT_EQ(r.shift, (std::vector<double>{0.0, 0.0}));
    EXPECT_EQ(r.iterations, 1);
    EXPECT_EQ(r.counters.clamped_points, 1);
    EXPECT_EQ(r.counters.clamped_variables, 1);
    EXPECT_EQ(r.counters.final_corrections, 0);
    EXPECT_EQ(r.counters.resets_b, 0);
    const auto asked = events(trace, TraceKind::kClampedPoint);
    ASSERT_EQ(asked.size(), 1U);
    EXPECT_EQ(asked[0].label, 3);
    EXPECT_EQ(asked[0].value, 0x1p-52);
    EXPECT_TRUE(events(trace, TraceKind::kFinalClamp).empty());
}

// The same at a bound of 0, whose unit says nothing about the size of a rounding error.
TEST_F(FeasibilityKernelSeams, ABasicVariableJustOutsideABoundOfZeroIsPutBack) {
    q = Qp({{3.0, 2.0}}, {{0.0, 0.0}}, {{0.0, 2.0}, {0.0, 1.0}});
    place({0.0, -0x1p-54});
    const KernelResult r = solve(warm({0.0, 0.0}, {S::kNonbasic, S::kBasic, S::kNonbasic},
                                      std::vector<Side>(3, Side::kLower)));
    ASSERT_EQ(r.status, KernelStatus::kFeasible);
    EXPECT_EQ(r.x, (std::vector<double>{0.0, 0.0}));
    EXPECT_EQ(r.labels.state[1], S::kBasic);
    EXPECT_EQ(r.counters.clamped_variables, 1);
}

// 64 x = 0 with x <= 0.4 of the tolerance of the row, or 64 x <= 0 with x >= -0.4 of it; the row
// works at a shift of 0.9, too small a one to reset. Both have a point, x = 0, and the bound itself
// would pass the tests. But to put x there changes the row 128 times as much as its drift may be,
// and that is refused. This is the price of the limit: a change of the limit has to change this
// test.
TEST_F(FeasibilityKernelSeams, AFeasibleProblemCanEndUndecidedAtTheLimitOfThePointPutBack) {
    const double unit = 1e-9 / 64.0;
    for (const bool equality : {true, false}) {
        reset();
        trace.clear();
        const double sign = equality ? 1.0 : -1.0;
        const double end = sign * 0.4 * unit;
        q = Qp({{64.0}}, {{equality ? 0.0 : -kInf, 0.0}},
               {equality ? Qp::Sides{-1.0, end} : Qp::Sides{end, 1.0}});
        EXPECT_TRUE(q.accepts({0.0}, 1e-9));
        EXPECT_TRUE(q.accepts({end}, 1e-9));
        place({sign * 0.9 * unit});
        const KernelResult r =
            solve(warm({0.0}, {S::kBasic, S::kNonbasic}, {Side::kLower, Side::kUpper}));
        EXPECT_EQ(r.reason, KernelReason::kInfeasibleUncertified);
        EXPECT_EQ(r.counters.resets_b, 0);
        EXPECT_EQ(events(trace, TraceKind::kVerifier).size(), 1U);
        EXPECT_EQ(r.counters.clamped_points_too_far, 1);
        ASSERT_EQ(events(trace, TraceKind::kClampedPoint).size(), 1U);
        EXPECT_NEAR(events(trace, TraceKind::kClampedPoint)[0].value, 0.5 * unit, 1e-20);
        EXPECT_EQ(events(trace, TraceKind::kFinalClamp).size(), 1U);
    }
}

// The same two problems with the move of the row sides, which reaches the bound itself.
TEST_F(FeasibilityKernelSeams, TheMoveReachesWhatThePointPutBackMayNot) {
    const double unit = 1e-9 / 64.0;
    move_row_sides = true;
    for (const bool equality : {true, false}) {
        reset();
        trace.clear();
        const double sign = equality ? 1.0 : -1.0;
        const double end = sign * 0.4 * unit;
        q = Qp({{64.0}}, {{equality ? 0.0 : -kInf, 0.0}},
               {equality ? Qp::Sides{-1.0, end} : Qp::Sides{end, 1.0}});
        place({sign * 0.9 * unit});
        const KernelResult r =
            solve(warm({0.0}, {S::kBasic, S::kNonbasic}, {Side::kLower, Side::kUpper}));
        ASSERT_EQ(r.status, KernelStatus::kFeasible);
        EXPECT_EQ(r.x, (std::vector<double>{end}));
        EXPECT_EQ(r.labels.state, (std::vector<S>{S::kNonbasic, S::kBasic}));
        EXPECT_EQ(r.counters.resets_b, 0);
        EXPECT_EQ(r.counters.clamped_points, 1);
        EXPECT_EQ(r.counters.clamped_points_too_far, 1);
        EXPECT_EQ(r.row_sides.moved, 1);
        EXPECT_NEAR(r.row_violation_abs, equality ? 0.4e-9 : 0.0, 1e-15);
        EXPECT_TRUE(events(trace, TraceKind::kFinalClamp).empty());
    }
}

// ---- the release and the return --------------------------------------------------------------

// A failing row that phase 1 does not see after the release: the next test follows without an
// iteration, and there is no second release.
TEST_F(FeasibilityKernelSeams, AReleasedRowThatIsNotSeenIsTestedAgainAtOnce) {
    q = Qp({{1.0, 3e-11}, {0.0, 1.0}}, {{0.0, 0.0}, {1e5, kInf}}, {{0.0, 1.0}, {0.0, 1e6}});
    KernelSeam::hides_after_release = [](Index l) { return l == 2; };
    return_to_saved = true; // but the end is as good as the point of the release
    const KernelResult r = solve();
    EXPECT_EQ(r.reason, KernelReason::kFeasibilityUncertified);
    EXPECT_EQ(r.iterations, 2);
    EXPECT_EQ(events(trace, TraceKind::kRowTest).size(), 2U);
    EXPECT_EQ(r.counters.final_corrections, 2);
    EXPECT_EQ(r.counters.rows_released, 1);
    EXPECT_EQ(r.counters.released_rows_unseen, 1);
    EXPECT_EQ(r.counters.released_slacks_fixed, 0);
    EXPECT_EQ(r.counters.rows_unmet_kept, 0);
    EXPECT_EQ(r.labels.state[2], S::kSuperbasic);
}

// x0 + x1 = 3 is off by 1/4 at the first test, and x1 is at its bound, so that the correction
// changes nothing. At the second one, x0 is back. The labels of a feasible end have no slack with
// equal sides off its side; x is not touched.
TEST_F(FeasibilityKernelSeams, AReleasedSlackIsFixedAtAFeasibleEnd) {
    q = Qp({{1.0, 1.0}}, {{3.0, 3.0}}, {{0.0, 5.0}, {2.25, 10.0}});
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.x = {0.75, 2.25};
    start.labels = {{S::kSuperbasic, S::kBasic, S::kNonbasic}, std::vector<Side>(3, Side::kLower)};
    KernelSeam::hides_after_release = [](Index l) { return l == 2; };
    int tests = 0;
    KernelSeam::on_end_point = [&](std::span<double> x) { x[0] = ++tests == 1 ? 1.0 : 0.75; };
    const KernelResult r = solve(start);
    ASSERT_EQ(r.status, KernelStatus::kFeasible);
    EXPECT_EQ(tests, 2);
    EXPECT_EQ(r.iterations, 1);
    EXPECT_EQ(r.x, (std::vector<double>{0.75, 2.25}));
    EXPECT_EQ(r.counters.final_corrections, 1);
    EXPECT_EQ(r.counters.rows_released, 1);
    EXPECT_EQ(r.counters.released_slacks_fixed, 1);
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kBasic, S::kNonbasic}));
    EXPECT_EQ(r.shift, (std::vector<double>{0.0}));
}

// x2 cannot make up for what is missing in the first row (FeasibilityKernel,
// ASolveReturnsToThePointOfItsRelease). x0 is basic at the point of the release: if repairs have
// barred it since, the end stays where it is. x2 is not basic there.
TEST_F(FeasibilityKernelSeams, ABarredLabelForbidsTheReturn) {
    q = Qp({{1.0, 3e-11, -5e-7}, {0.0, 1.0, 0.0}}, {{0.0, 0.0}, {1e5, kInf}},
           {{0.0, 1.0}, {0.0, 1e6}, {0.0, 1.0}});
    KernelInput in = q.input();
    in.feasibility_tolerance = 1e-6;
    return_to_saved = true;
    for (const Index label : {Index{0}, Index{2}}) {
        trace.clear();
        KernelSeam::barred_at_return = [label](Index l) { return l == label; };
        const KernelResult r = solve(in, {});
        const bool returned = label == 2;
        EXPECT_EQ(r.status, KernelStatus::kNumericalError);
        EXPECT_EQ(r.reason, KernelReason::kInfeasibleUncertified);
        EXPECT_EQ(r.x, (std::vector<double>{0.0, 1e5, returned ? 0.0 : 1.0}));
        EXPECT_EQ(r.multipliers, (std::vector<double>{0.0, 0.0}));
        EXPECT_EQ(r.counters.rows_released, 1);
        EXPECT_EQ(r.counters.rows_unmet_kept, 1);
        EXPECT_EQ(r.counters.rows_unmet_kept_barred, returned ? 0 : 1);
        EXPECT_EQ(r.counters.rows_unmet_kept_returned, returned ? 1 : 0);
        const auto back = events(trace, TraceKind::kReturn);
        ASSERT_EQ(back.size(), 1U);
        EXPECT_EQ(back[0].label, returned ? -1 : 0);
        EXPECT_EQ(back[0].value, returned ? 1.0 : 0.0);
    }
}

// The row sides are moved before the release. At 2^24 rounding keeps the two sides of the first row
// equal, so its slack is superbasic at the saved point although the row is fixed. The hook puts x2,
// which stays nonbasic, where the last row fails and phase 1 can do nothing about it. The return
// brings back the saved labels, that slack included, and the moved sides stay.
TEST_F(FeasibilityKernelSeams, AReturnToAPointAfterTheMoveKeepsTheFreedSlack) {
    q = Qp({{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}},
           {{0x1p24, 0x1p24}, {-kInf, 0.0}, {1.8e-9, kInf}, {-kInf, 1e-9}},
           {{0.0, 0x1p25}, {-1.0, 1.0}, {0.0, 1.0}});
    shift_end_point({0.0, 0.0, 5e-9});
    move_row_sides = true;
    return_to_saved = true;
    const KernelResult r = solve();
    EXPECT_EQ(r.reason, KernelReason::kInfeasibleUncertified);
    EXPECT_EQ(r.row_sides.moved, 1);
    EXPECT_EQ(r.row_sides.undone, 0);
    EXPECT_EQ(r.counters.rows_released, 1);
    EXPECT_EQ(r.counters.rows_unmet_kept_returned, 1);
    EXPECT_EQ(r.x[0], 0x1p24);
    EXPECT_NEAR(r.x[1], 0.8625e-9, 1e-15);
    EXPECT_EQ(r.x[2], 5e-9);
    EXPECT_EQ(r.labels.state[3], S::kSuperbasic);
}

// The last row is x3 >= 0 at x3 = 2^30, where the rounding of the row is far more than the
// tolerance, so the move leaves its tolerance alone. The hook takes x3 to 0 and lets the third row
// fail. The limit of the release is then 1/16 of the tolerance, counted from the moved side.
TEST_F(FeasibilityKernelSeams, AReleaseCountsFromTheMovedSide) {
    q = Qp({{1.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}},
           {{-kInf, 0.0}, {1.8e-9, kInf}, {-kInf, 1e-9}, {0.0, kInf}},
           {{-1.0, 1.0}, {0.0, 1.0}, {0x1p30, 0x1p30}});
    shift_end_point({0.0, 5e-9, -0x1p30});
    move_row_sides = true;
    const KernelResult r = solve();
    EXPECT_EQ(r.row_sides.moved, 1);
    EXPECT_EQ(r.counters.rows_released, 1);
    EXPECT_NEAR(r.tolerance_lower[3], 1e-9 / 32.0, 1e-15); // the stored row is the caller's halved
}

// x <= 0 and x >= 1.8 tolerances. The end point of phase 1 is a little off the moved side of the
// second row. The reset before the end of the optimality phase brings x back to that side: at the
// caller's side the first row would be violated, and phase 1 would have to go on. The other reset
// is that of phase 1 before the move: its only step starts on a side and has the least length, a
// tenth of the tolerance.
TEST_F(FeasibilityKernelSeams, AResetAfterTheMoveGoesToTheMovedSide) {
    q = Qp({{1.0}, {1.0}}, {{-kInf, 0.0}, {1.8e-6, kInf}}, {{-1.0, 1.0}});
    q.cost = {1.0};
    KernelInput in = q.input();
    in.feasibility_tolerance = 1e-6;
    shift_end_point({1e-8});
    std::vector<TraceKind> order;
    KernelOptions options;
    options.trace = [&](const TraceEvent &e) {
        if (e.kind == TraceKind::kReset || e.kind == TraceKind::kSidesMoved ||
            e.kind == TraceKind::kOptimalityPhase) {
            order.push_back(e.kind);
        }
    };
    const KernelResult r = minimize(in, {}, options);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.row_sides.moved, 1);
    EXPECT_EQ(r.row_sides.moved_feasible, 1);
    EXPECT_EQ(r.counters.resets_b, 2);
    EXPECT_EQ(order, (std::vector<TraceKind>{TraceKind::kReset, TraceKind::kSidesMoved,
                                             TraceKind::kOptimalityPhase, TraceKind::kReset}));
    EXPECT_EQ(r.optimality.starts, 1);
    EXPECT_EQ(r.optimality.reentries, 0);
    EXPECT_NEAR(r.x[0], 0.8625e-6, 1e-15);
}

// The first two rows and x0 to x2 as above. The sides of the last row cross by 2^-21, it is met in
// their middle, and x3 is moved by 2^-30, which is left as a shift. The pair is opened after the
// release, and then the row holds nothing: the return gives it no shift.
TEST_F(FeasibilityKernelSeams, AnOpenedRowIsPutBackWithoutItsShift) {
    q = Qp({{1.0, 3e-11, -5e-7, 0.0}, {0.0, 1.0, 0.0, 0.0}, {0.0, 0.0, 0.0, 1.0}},
           {{0.0, 0.0}, {1e5, kInf}, {100.0 + 0x1p-21, 100.0}},
           {{0.0, 1.0}, {0.0, 1e6}, {0.0, 1.0}, {0.0, 200.0}});
    KernelInput in = q.input();
    in.feasibility_tolerance = 1e-6;
    return_to_saved = true;
    shift_end_point({0.0, 0.0, 0.0, 0x1p-30});
    const KernelResult r = solve(in, {});
    EXPECT_EQ(r.reason, KernelReason::kInfeasibleUncertified);
    EXPECT_EQ(r.counters.bounds_opened, 1);
    EXPECT_EQ(r.counters.rows_unmet_kept_returned, 1);
    EXPECT_EQ(r.x, (std::vector<double>{0.0, 1e5, 0.0, 100.0 + 0x1p-22 + 0x1p-30}));
    EXPECT_EQ(r.labels.state[6], S::kSuperbasic);
    EXPECT_EQ(r.shift[2], 0.0);
}

// A label the layer refuses is a defect. It ends the solve where it happens, and is not taken for
// an optimum without anything to open, nor followed by a return.
TEST_F(FeasibilityKernelSeams, ALabelThatTheLayerRefusesEndsTheSolve) {
    KernelInput in;
    const auto expect_refused = [&](Index label) {
        trace.clear();
        KernelSeam::refuses_superbasic = [label](Index l) { return l == label; };
        const KernelResult r = solve(in, {});
        EXPECT_EQ(r.status, KernelStatus::kNumericalError);
        EXPECT_EQ(r.reason, KernelReason::kBasis);
        EXPECT_EQ(r.basis_reason, BasisReason::kLuContractViolation);
        EXPECT_EQ(r.counters.rows_unmet_kept, 0);
        EXPECT_EQ(r.counters.resets_b, 0);
        EXPECT_EQ(events(trace, TraceKind::kRelease).size(), 0U);
        EXPECT_EQ(events(trace, TraceKind::kOpened).size(), 0U);
    };
    return_to_saved = true;
    // At the release: the first row works beyond its side.
    q = Qp({{1.0, 3e-11}, {0.0, 1.0}}, {{0.0, 0.0}, {1e5, kInf}}, {{0.0, 1.0}, {0.0, 1e6}});
    in = q.input();
    expect_refused(2);
    // At an opening: 1 <= x1 misses its row by three tolerances, too little for a proof, and x0
    // has crossed bounds.
    q = Qp({{0.0, 1.0}}, {{1.0 + 3e-6, kInf}}, {{1.0 + 0x1p-21, 1.0}, {0.0, 1.0}});
    in = q.input();
    in.feasibility_tolerance = 1e-6;
    expect_refused(0);
    EXPECT_EQ(events(trace, TraceKind::kVerifier).size(), 1U);
}

// The move keeps the sides that the tests of an end read from then on. A later opening would not
// reach them, so a move without an earlier try to open is a defect.
TEST_F(FeasibilityKernelSeams, TheRowSidesAreMovedOnlyAfterTheOpeningWasTried) {
    q = Qp({{1.0}, {1.0}}, {{-kInf, 0.0}, {1.8e-9, kInf}}, {{-1.0, 1.0}});
    KernelResult r = find_feasible_point(q.input(), {}, KernelOptions{});
    EXPECT_EQ(r.status, KernelStatus::kFeasible);
    EXPECT_EQ(r.row_sides.moved, 1);

    KernelSeam::skips_opening = [] { return true; };
    r = find_feasible_point(q.input(), {}, KernelOptions{});
    EXPECT_EQ(r.reason, KernelReason::kBasis);
    EXPECT_EQ(r.basis_reason, BasisReason::kLuContractViolation);
    EXPECT_EQ(r.row_sides.moved, 0);
}

// ---- the last optimum before a move of the row sides ------------------------------------------

// x0 goes to the second row and replaces its slack. The multipliers of the stored rows, which are
// the caller's halved, are 1 and -1 then, and x1 can enter. With 2 less for the first one, on
// updated factors, no label seems to be left.
class OptimumBeforeAMove : public FeasibilityKernelSeams {
  protected:
    OptimumBeforeAMove() {
        q = with_at_least(2.0);
        move_row_sides = true;
    }
    static Qp with_at_least(double sum) {
        return Qp({{1.0, 1.0}, {1.0, -1.0}}, {{sum, kInf}, {-kInf, 0.5}}, {{0.0, 2.0}, {0.0, 2.0}});
    }
    void spoil_updated_multipliers() {
        KernelSeam::on_multipliers = [this](std::span<double> pi, bool updated) {
            pi[0] -= updated ? 2.0 : 0.0;
            seen_updated = seen_updated || updated;
        };
    }
    bool seen_updated = false;
};

TEST_F(OptimumBeforeAMove, IsOneOfFreshFactors) {
    spoil_updated_multipliers();
    const KernelResult r = solve();
    ASSERT_TRUE(seen_updated);
    EXPECT_EQ(r.status, KernelStatus::kFeasible);
    EXPECT_EQ(r.x, (std::vector<double>{1.25, 0.75}));
    EXPECT_EQ(r.row_sides.moved, 0);
    EXPECT_EQ(r.row_sides.refactorized, 1);
    EXPECT_EQ(r.row_sides.withdrawn, 1);
    EXPECT_EQ(r.counters.clamped_points, 0); // nor is anything else asked before
    // The choice is made again in the same iteration.
    const auto asked = events(trace, TraceKind::kFreshFactors);
    ASSERT_EQ(asked.size(), 1U);
    EXPECT_EQ(asked[0].iteration, 2);
    EXPECT_EQ(r.iterations, 3);

    refactor_before_end = false;
    const KernelResult without = solve();
    EXPECT_EQ(without.reason, KernelReason::kInfeasibleUncertified);
    EXPECT_EQ(without.row_sides.moved, 1);
    EXPECT_EQ(without.row_sides.refactorized, 0);
}

// The sum of x0 and x1 is at most 4: a proof that needs the multipliers of fresh factors.
TEST_F(OptimumBeforeAMove, CanBeAProof) {
    q = with_at_least(5.0);
    spoil_updated_multipliers();
    const KernelResult r = solve();
    EXPECT_EQ(r.status, KernelStatus::kInfeasible);
    EXPECT_TRUE(q.proves_infeasible(r.multipliers));
    EXPECT_EQ(r.row_sides.moved, 0);
    EXPECT_EQ(r.row_sides.refactorized, 2);
    EXPECT_EQ(r.row_sides.withdrawn, 1);
}

TEST_F(OptimumBeforeAMove, WithoutTheMoveNothingIsFactorizedForIt) {
    spoil_updated_multipliers();
    move_row_sides = false;
    const KernelResult r = solve();
    ASSERT_TRUE(seen_updated);
    EXPECT_EQ(r.reason, KernelReason::kInfeasibleUncertified);
    EXPECT_EQ(r.row_sides.refactorized, 0);
    EXPECT_TRUE(events(trace, TraceKind::kFreshFactors).empty());
}

// The answers of that factorization: a repair, after which a new iteration begins, and a failure,
// which ends the solve at the point of before.
TEST_F(OptimumBeforeAMove, WhatTheFactorizationCanAnswer) {
    spoil_updated_multipliers();
    bool answered = false;
    Seam::on_factorize = [&](const Seam::Request &f) -> std::optional<Seam::FactorAnswer> {
        if (!seen_updated || answered || f.object != Seam::Object::kWorking) {
            return std::nullopt;
        }
        answered = true;
        // x0 goes, and the slack of the second row, which it had replaced, comes back.
        return Seam::FactorAnswer{Seam::Status::kSingular, {{0, 1}}};
    };
    KernelResult r = solve();
    ASSERT_TRUE(answered);
    EXPECT_EQ(r.status, KernelStatus::kFeasible);
    EXPECT_EQ(r.counters.exit_answer_discarded, 1);
    EXPECT_EQ(r.counters.repair_in_phase1, 1);
    EXPECT_EQ(r.row_sides.moved, 0);

    seen_updated = false;
    Seam::on_factorize = [&](const Seam::Request &f) -> std::optional<Seam::FactorAnswer> {
        if (!seen_updated || f.object != Seam::Object::kWorking) {
            return std::nullopt;
        }
        return Seam::FactorAnswer{Seam::Status::kOutOfStorage, {}};
    };
    r = solve();
    EXPECT_EQ(r.reason, KernelReason::kBasis);
    EXPECT_EQ(r.basis_reason, BasisReason::kLuOutOfStorage);
    EXPECT_EQ(r.x, (std::vector<double>{0.5, 0.0}));
    EXPECT_EQ(r.row_sides.moved, 0);
    EXPECT_EQ(r.row_sides.refactorized, 1);
}

#if defined(__x86_64__) || defined(_M_X64) || defined(__aarch64__)
// Code called in the solve's own mode switches flushing on, or unmasks an exception, in any one of
// the basis solves. The solve ends at its next test of the mode, at an event of the trace or before
// an iteration; that event is still delivered. The caller's mode comes back.
TEST_F(FeasibilityKernelSeams, AModeChangedInsideTheSolveIsSeen) {
    const unsigned before = _mm_getcsr();
    for (const bool flush : {true, false}) {
        for (const bool with_trace : {true, false}) {
            traced = with_trace;
            int delivered = 0;
            int number = 1;
            for (;; ++number) {
                trace.clear();
                int solves = 0;
                std::size_t events_before = 0;
                Seam::on_solve = [&](Seam::Solve, std::span<double>) {
                    if (++solves == number) {
                        events_before = trace.size();
                        _mm_setcsr(flush ? _mm_getcsr() | 0x8000U : _mm_getcsr() & ~0x0200U);
                    }
                };
                const KernelResult r = solve();
                const unsigned after = _mm_getcsr();
                _mm_setcsr(before);
                if (solves < number) { // the whole solve, undisturbed
                    EXPECT_EQ(r.status, KernelStatus::kFeasible);
                    break;
                }
                EXPECT_EQ(r.status, KernelStatus::kNumericalError) << number;
                EXPECT_EQ(r.reason, KernelReason::kFpEnvironmentUnsupported) << number;
                EXPECT_EQ(after, before);
                if (number == 1) { // in the start: no iteration begins
                    EXPECT_EQ(r.iterations, 0);
                }
                EXPECT_LE(trace.size(), events_before + 1) << number;
                delivered += trace.size() > events_before ? 1 : 0;
            }
            EXPECT_GT(number, 5);
            EXPECT_EQ(delivered > 0, with_trace);
        }
    }
}

// x_k = x_{k-1} / 10 for three free variables, x_0 in [0, 1] and x_3 >= 1: the proof needs sides
// derived from the rows. Flushing is switched on in the last basis solve before it. There is no
// trace, whose events would test the mode. No side is derived in that mode.
TEST_F(FeasibilityKernelSeams, NoSideIsDerivedInALostMode) {
    q = Qp(
        {{-0.1, 1.0, 0.0, 0.0}, {0.0, -0.1, 1.0, 0.0}, {0.0, 0.0, -0.1, 1.0}, {0.0, 0.0, 0.0, 1.0}},
        {{0.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}, {1.0, kInf}},
        {{0.0, 1.0}, {-kInf, kInf}, {-kInf, kInf}, {-kInf, kInf}});
    traced = false;
    row_limit_margin = true;
    int last = 0;
    Seam::on_solve = [&](Seam::Solve, std::span<double>) { ++last; };
    KernelResult r = solve();
    ASSERT_EQ(r.reason, KernelReason::kFarkasCertificate);
    ASSERT_EQ(r.derived_sides.derived, 1);
    ASSERT_EQ(r.derived_sides.side_missing, 1);

    int solves = 0;
    Seam::on_solve = [&](Seam::Solve, std::span<double>) {
        if (++solves == last) {
            _mm_setcsr(_mm_getcsr() | 0x8040U);
        }
    };
    const unsigned before = _mm_getcsr();
    r = solve();
    const unsigned after = _mm_getcsr();
    _mm_setcsr(before);
    EXPECT_EQ(solves, last);
    EXPECT_EQ(after, before);
    EXPECT_EQ(r.reason, KernelReason::kFpEnvironmentUnsupported);
    EXPECT_EQ(r.derived_sides.side_missing, 1);
    EXPECT_EQ(r.derived_sides.derived, 0);
}
#endif

} // namespace
