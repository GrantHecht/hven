// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// What the runs over the reduced Hessian keep for each other (hven/detail/qp/kernel/
// reduced_reuse.h). A solver whose factors give other last bits after each change stands for the
// basis here; whole solves follow, with the comparison of ReducedReuseSeam on and against solves
// that keep nothing.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <initializer_list>
#include <limits>
#include <new>
#include <optional>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/basis_factor_seam.h>
#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/kernel/optimality_phase_seam.h>
#include <hven/detail/qp/kernel/reduced_reuse.h>
#include <hven/detail/qp/kernel/reduced_reuse_seam.h>
#include <hven/detail/qp/kernel/reduced_start.h>
#include <hven/detail/sqp/kernel_qp_adapter.h>
#include <hven/detail/sqp/kernel_qp_adapter_seam.h>

#include "qp/support/reduced_run_test_support.h"

namespace {

using namespace hven::reduced_run_test;
namespace cert = hven::detail::cert;
using cert::EvidenceClass;
using hven::QpOptions;
using hven::SpMatRM;
using hven::Vec;
using hven::detail::KernelQpAdapter;
using hven::detail::QpProblem;
using Lu = hven::detail::testing::BasisFactorSeam;
using Phase = hven::detail::testing::OptimalityPhaseSeam;
using Results = hven::detail::testing::KernelQpAdapterSeam;
using Seam = hven::detail::testing::ReducedReuseSeam;
using Labels = std::vector<Index>;

// B = 1. Every change of the factors changes the last bits of the solutions.
class Changing final : public BasisSolver {
  public:
    FactorState state{1, 0};
    BasisSigma given{EvidenceClass::kCertified, 0.5};
    bool tells = true; // its factors apart
    Index made = 0;
    Index credited = 0;
    Index each = 1; // solves in a call
    std::function<void()> on_call;

    std::span<const Index> labels() const override { return basic_; }
    BasisSigma sigma() const override { return given; }
    Answer solve(std::span<const double> rhs, std::span<double> x) override {
        x[0] = answer(rhs[0]);
        return Answer::kSolved;
    }
    Answer solve_transpose(std::span<const double> c, std::span<double> y) override {
        y[0] = answer(c[0]);
        return Answer::kSolved;
    }
    std::optional<FactorState> factors() const override {
        return tells ? std::optional(state) : std::nullopt;
    }
    Index solves_made() const override { return made; }
    void credit(Index solves) override { credited += solves; }

  private:
    double answer(double v) {
        made += each;
        if (on_call) {
            on_call();
        }
        return v * (1.0 + 0x1p-40 * static_cast<double>(8 * state.factorization + state.updates));
    }
    std::vector<Index> basic_{0};
};

class ReducedReuseSeams : public ::testing::Test {
  protected:
    void SetUp() override {
        if (!cert::FpEnvGuard::supported()) {
            GTEST_SKIP() << "no guard for this environment";
        }
        reset();
    }
    void TearDown() override { reset(); }
    static void reset() {
        Seam::reset();
        Lu::reset();
        Phase::reset();
        Results::reset();
    }

    ReducedRun run(const Labels &labels, ReducedReuse *reuse) {
        const cert::SparseColumns a{p.m, p.start, p.row, p.value};
        const cert::CheckedHessian checked(stored.view());
        return run_reduced_hessian(a, checked, labels, solver, reuse);
    }
    // A run with what is kept, and one from nothing by the same solver as it stands. Of the first:
    // how many columns were formed.
    void expect_run(const Labels &labels, Index formed) {
        Seam::compares = false; // the comparison is made here
        const Index before = solver.made + solver.credited;
        const ReducedRun got = run(labels, &kept);
        EXPECT_EQ(solver.made + solver.credited - before, 2 * solver.each * got.columns);
        const Index made = solver.made;
        const ReducedRun want = run(labels, nullptr);
        solver.made = made;
        EXPECT_EQ(got.reason, want.reason);
        EXPECT_EQ(got.in_units.matrix, want.in_units.matrix);
        EXPECT_EQ(got.in_units.unit, want.in_units.unit);
        EXPECT_EQ(got.in_units.error, want.in_units.error);
        EXPECT_EQ(got.in_units.lambda.value, want.in_units.lambda.value);
        EXPECT_EQ(got.positive_definite, want.positive_definite);
        EXPECT_EQ(got.sigma.evidence, want.sigma.evidence);
        EXPECT_EQ(got.columns, want.columns);
        EXPECT_EQ(got.units.columns, want.units.columns);
        EXPECT_EQ(got.units.slacks, want.units.slacks);
        EXPECT_EQ(got.units.exponent_max, want.units.exponent_max);
        EXPECT_EQ(got.formed, formed);
    }

    // x0 basic, x1 to x6, and the slack x7. The diagonal of H runs over some units.
    Problem p = Problem::from_rows({{1.0, 0.3, -0.7, 1.1, 0.0, 0.9, -0.2}});
    Hessian stored = [] {
        Dense h(7, Values(7, 0.1));
        for (std::size_t j = 0; j < 7; ++j) {
            h[j][j] = std::ldexp(3.0, static_cast<int>(j) - 2);
        }
        h[2][5] = h[5][2] = 0.0;
        return Hessian(h);
    }();
    Changing solver;
    ReducedReuse kept;
};

// ---- the runs ----------------------------------------------------------------------------------

TEST_F(ReducedReuseSeams, EachColumnIsSolvedForOnce) {
    expect_run({1, 2, 3, 4}, 4);
    expect_run({1, 2, 3, 4}, 0);
    expect_run({1, 2, 3, 4, 5}, 1);
    expect_run({4, 3, 7, 1}, 1); // whatever their order, and which others there are
    expect_run({5, 7, 6}, 1);
}

TEST_F(ReducedReuseSeams, EachPartOfTheKeyCounts) {
    const Labels four{1, 2, 3, 4};
    expect_run(four, 4);
    solver.state = {1, 1}; // an update
    expect_run(four, 4);
    solver.state = {2, 1}; // another factorization with as many updates
    expect_run(four, 4);
    // The bound rests on sigma, the solutions do not.
    solver.given.value = 0.25;
    expect_run(four, 0);
    solver.given.evidence = EvidenceClass::kIndicated;
    expect_run(four, 0);
    expect_run(four, 0);
}

TEST_F(ReducedReuseSeams, ASolverThatDoesNotTellItsFactorsKeepsNothing) {
    solver.tells = false;
    expect_run({1, 2, 3, 4}, 4);
    expect_run({1, 2, 3, 4}, 4);
    solver.tells = true;
    expect_run({1, 2, 3, 4}, 4);
    solver.tells = false;
    expect_run({1, 2, 3, 4}, 4);
    solver.tells = true; // they can have changed
    expect_run({1, 2, 3, 4}, 4);
}

// The factors change within the call numbered `when` of a run over four labels, and its own answer
// is already that of the new ones. Nothing from before it is kept, nor a column that has one
// solution from each side, and no run.
TEST_F(ReducedReuseSeams, FactorsThatChangeWithinARun) {
    for (int when = 0; when < 8; ++when) {
        SCOPED_TRACE(when);
        kept = {};
        solver.state = {1, 0};
        solver.on_call = [&, k = 0]() mutable {
            if (k++ == when) {
                solver.state.factorization = 2;
            }
        };
        Seam::compares = false;
        (void)run({1, 2, 3, 4}, &kept);
        solver.on_call = nullptr;
        expect_run({1, 2, 3, 4}, when / 2 + 1);
    }
}

TEST_F(ReducedReuseSeams, WhatIsSavedIsCreditedInTheNumberThatWasMade) {
    solver.each = 2; // each solve refined
    expect_run({1, 2, 3, 4}, 4);
    solver.each = 1;
    const Index before = solver.credited;
    Seam::compares = false;
    (void)run({4, 3, 2, 1}, &kept);
    EXPECT_EQ(solver.credited - before, 16);
    (void)run({4, 3, 2, 1, 5}, &kept);
    EXPECT_EQ(solver.credited - before, 32);
}

// An exception leaves the columns that were complete, and no run.
TEST_F(ReducedReuseSeams, AnExceptionWithinARun) {
    for (int when = 0; when < 4; ++when) {
        SCOPED_TRACE(when);
        kept = {};
        expect_run({1, 2, 3, 4}, 4);
        solver.on_call = [&, k = 0]() mutable {
            if (k++ == when) {
                throw std::bad_alloc();
            }
        };
        Seam::compares = false;
        EXPECT_THROW((void)run({1, 2, 3, 4, 5, 6}, &kept), std::bad_alloc);
        solver.on_call = nullptr;
        // 5 has its first solution or both, 6 none or the first.
        expect_run({1, 2, 3, 4, 5, 6}, when < 2 ? 2 : 1);
    }
}

// 1025 variables are 3077 numbers for a label, and there is room for 85.
TEST_F(ReducedReuseSeams, TheRoomIsLimited) {
    constexpr Index n = 1025;
    p = Problem::from_rows({Values(static_cast<std::size_t>(n), 1.0)});
    stored = Hessian(Dense());
    for (Index j = 0; j < n; ++j) {
        stored.inner.push_back(j);
        stored.values.push_back(1.0);
        stored.outer.push_back(j + 1);
    }
    Labels labels;
    for (Index j = 1; j <= 90; ++j) {
        labels.push_back(j);
    }
    const auto room = static_cast<Index>(ReducedReuse::kMostNumbers / 3077);
    ASSERT_EQ(room, 85);
    expect_run(labels, 90);
    expect_run(labels, 90 - room);
}

// ---- the first choice --------------------------------------------------------------------------

TEST_F(ReducedReuseSeams, TheFirstChoiceSolvesOnceForEachLabel) {
    const cert::SparseColumns a{p.m, p.start, p.row, p.value};
    const Labels candidates{1, 2, 3, 4, 5, 6, 7};
    cert::ReducedFactor without(4);
    const cert::CheckedHessian checked(stored.view());
    const ReducedStart want = start_reduced_factor(a, checked, candidates, solver, without);
    EXPECT_EQ(want.formed, want.columns);
    const Index made = std::exchange(solver.made, 0);
    cert::ReducedFactor with(4);
    const ReducedStart got = start_reduced_factor(a, checked, candidates, solver, with, &kept);
    EXPECT_EQ(Seam::compared, 4);
    EXPECT_EQ(solver.made + solver.credited, made);
    EXPECT_EQ(got.columns, 11);
    EXPECT_EQ(got.formed, 7);
    EXPECT_EQ(got.stop, want.stop);
    ASSERT_TRUE(std::ranges::equal(with.labels(), without.labels()));
    for (Index j = 0; j < 4; ++j) {
        for (Index i = 0; i <= j; ++i) {
            EXPECT_EQ(with.entry(i, j), without.entry(i, j));
        }
    }
    // Both solutions of the four are there for the run, and of the others the first.
    Labels labels(with.labels().begin(), with.labels().end());
    expect_run(labels, 0);
    labels.push_back(
        *std::ranges::find_if(candidates, [&](Index l) { return with.position(l) < 0; }));
    const Index calls = solver.made;
    Seam::compares = false;
    (void)run(labels, &kept);
    EXPECT_EQ(solver.made - calls, 1);
}

// With 24 entries for eight candidates a new factor takes 3. A factor that had 8 labels and was
// lost keeps all 8 when it is started again.
TEST_F(ReducedReuseSeams, AReformedFactorTakesAllItsLabels) {
    const Problem eight = Problem::from_rows({{1.0, 0.3, -0.7, 1.1, 0.0, 0.9, -0.2, 0.4}});
    Dense h(8, Values(8, 0.1));
    for (std::size_t j = 0; j < 8; ++j) {
        h[j][j] = std::ldexp(3.0, static_cast<int>(j) - 2);
    }
    h[2][5] = h[5][2] = 0.0;
    const Hessian dense(h);
    const cert::SparseColumns a{eight.m, eight.start, eight.row, eight.value};
    const cert::CheckedHessian checked(dense.view());
    const Labels candidates{1, 2, 3, 4, 5, 6, 7, 8};

    Seam::start_entries = 24;
    cert::ReducedFactor fresh(8);
    const ReducedStart cut = start_reduced_factor(a, checked, candidates, solver, fresh);
    EXPECT_EQ(cut.reason, ReducedReason::kNone);
    EXPECT_EQ(fresh.size(), 3);

    Seam::start_entries = 0;
    cert::ReducedFactor lost(8);
    const ReducedStart whole = start_reduced_factor(a, checked, candidates, solver, lost);
    EXPECT_EQ(whole.reason, ReducedReason::kNone);
    EXPECT_EQ(lost.size(), 8);
    lost.lose();

    Seam::start_entries = 24;
    const ReducedStart again = start_reduced_factor(a, checked, candidates, solver, lost);
    EXPECT_EQ(again.reason, ReducedReason::kNone);
    EXPECT_EQ(lost.size(), 8);
}

// The comparison that the other seam tests rest on finds a number that belongs to other factors.
TEST_F(ReducedReuseSeams, TheComparisonFindsAnotherNumber) {
    (void)run({1, 2, 3, 4}, &kept);
    EXPECT_EQ(Seam::compared, 0);
    (void)run({4, 3, 2, 1}, &kept);
    EXPECT_EQ(Seam::compared, 1);
    solver.on_call = [&] { solver.state.updates = 1; }; // at the first solve of the second time
    EXPECT_THROW((void)run({4, 3, 1, 2}, &kept), std::logic_error);
}

// ---- whole solves ------------------------------------------------------------------------------

struct Shape {
    int n;
    int m;
    double shift; // of the diagonal of H: without it H is indefinite as a rule
    double size;  // of H: another QP of the same shape
};
QpProblem random_qp(unsigned seed, const Shape &f) {
    std::mt19937_64 g(seed);
    const auto draw = [&] { return static_cast<double>(g() % 9) * 0.25 - 1.0; };
    QpProblem q;
    q.H = SpMatRM(f.n, f.n);
    q.g = Vec(f.n);
    for (int i = 0; i < f.n; ++i) {
        q.g(i) = draw();
        for (int j = 0; j < i; ++j) {
            const double v = f.size * 0.3 * draw();
            if (g() % 2 == 0) {
                q.H.coeffRef(j, i) = v;
            }
        }
        q.H.coeffRef(i, i) = f.size * (1.0 + f.shift + draw());
    }
    q.Ae = SpMatRM(0, f.n);
    q.be = Vec(0);
    q.Ai = SpMatRM(f.m, f.n);
    q.bi = Vec(f.m);
    for (int i = 0; i < f.m; ++i) {
        for (int j = 0; j < f.n; ++j) {
            if (g() % 3 != 0) {
                q.Ai.coeffRef(i, j) = draw();
            }
        }
        q.bi(i) = 0.5 + std::abs(draw());
    }
    q.H.makeCompressed();
    q.Ai.makeCompressed();
    q.lower = Vec::Constant(f.n, -2.0);
    q.upper = Vec::Constant(f.n, 2.0);
    return q;
}

// The results of one QP, and the exception that ended it.
struct Told {
    std::vector<KernelResult> results;
    std::string thrown;
};
// In every number that does not say what was formed.
void expect_equal(const Told &a, const Told &b) {
    EXPECT_EQ(a.thrown, b.thrown);
    ASSERT_EQ(a.results.size(), b.results.size());
    for (std::size_t k = 0; k < a.results.size(); ++k) {
        const KernelResult &r = a.results[k];
        const KernelResult &s = b.results[k];
        EXPECT_EQ(r.status, s.status);
        EXPECT_EQ(r.reason, s.reason);
        EXPECT_EQ(r.iterations, s.iterations);
        EXPECT_EQ(r.x, s.x);
        EXPECT_EQ(r.row_multipliers, s.row_multipliers);
        EXPECT_EQ(r.bound_multipliers, s.bound_multipliers);
        EXPECT_EQ(r.reduced.runs, s.reduced.runs);
        EXPECT_EQ(r.reduced.start_columns, s.reduced.start_columns);
        EXPECT_EQ(r.reduced.start_taken, s.reduced.start_taken);
        EXPECT_EQ(r.reduced.run_columns, s.reduced.run_columns);
        EXPECT_EQ(r.reduced.trials, s.reduced.trials);
        EXPECT_EQ(r.reduced.trial_columns, s.reduced.trial_columns);
        EXPECT_EQ(r.reduced.judged_columns, s.reduced.judged_columns);
        EXPECT_EQ(r.reduced.unit_columns, s.reduced.unit_columns);
        EXPECT_EQ(r.reduced.unit_exponent_max, s.reduced.unit_exponent_max);
        EXPECT_EQ(r.reduced.joined, s.reduced.joined);
        EXPECT_EQ(r.reduced.joins_held, s.reduced.joins_held);
        EXPECT_EQ(r.reduced.newton_directions, s.reduced.newton_directions);
        EXPECT_EQ(r.factor.working_factorizations, s.factor.working_factorizations);
        EXPECT_EQ(r.factor.certified_readings, s.factor.certified_readings);
        EXPECT_EQ(r.factor.reading_solves, s.factor.reading_solves);
        EXPECT_EQ(r.factor.readings_unaffordable, s.factor.readings_unaffordable);
        EXPECT_EQ(r.factor.solves + r.factor.solves_saved, s.factor.solves + s.factor.solves_saved);
    }
}
Told solve(KernelQpAdapter &adapter, const QpProblem &q,
           const hven::detail::kernel::KernelStart *start = nullptr) {
    Told out;
    Results::on_result = [&](int, KernelResult &r) { out.results.push_back(r); };
    try {
        (void)adapter.solve({.qp = q, .start = start});
    } catch (const std::exception &e) {
        out.thrown = e.what();
    }
    Results::on_result = nullptr;
    return out;
}

// With 24 entries for its rows a start among 8 labels takes 3. The others are held, and each joins
// where only the triangle grows: the end is that of a start with all 8. A factor formed at once is
// refused, so the start chooses label by label.
TEST_F(ReducedReuseSeams, LabelsThatAStartLeavesOutJoinLater) {
    constexpr int n = 8;
    QpProblem q;
    q.H = SpMatRM(n, n);
    for (int i = 0; i < n; ++i) {
        q.H.coeffRef(i, i) = 2.0;
        if (i + 1 < n) {
            q.H.coeffRef(i, i + 1) = -0.5;
        }
    }
    q.H.makeCompressed();
    q.g = Vec(n);
    for (int i = 0; i < n; ++i) {
        q.g(i) = i == 0 || i == n - 1 ? -1.5 : -1.0;
    }
    q.Ae = SpMatRM(0, n);
    q.be = Vec(0);
    q.Ai = SpMatRM(0, n);
    q.bi = Vec(0);
    const double inf = std::numeric_limits<double>::infinity();
    q.lower = Vec::Constant(n, -inf);
    q.upper = Vec::Constant(n, inf);

    Seam::start_entries = 24;
    Seam::refuse_whole = true;
    KernelQpAdapter limited{QpOptions{}};
    const Told a = solve(limited, q);
    ASSERT_EQ(a.thrown, "");
    ASSERT_EQ(a.results.size(), 1u);
    const KernelResult &r = a.results[0];
    EXPECT_EQ(r.status, KernelStatus::kOptimal);
    ASSERT_EQ(r.x.size(), static_cast<std::size_t>(n));
    for (int j = 0; j < n; ++j) {
        EXPECT_NEAR(r.x[static_cast<std::size_t>(j)], 1.0, 1e-9);
    }
    EXPECT_EQ(r.reduced.start_taken, 3);
    EXPECT_EQ(r.reduced.start_no_room, 5);
    EXPECT_EQ(r.reduced.joined, 5);
    EXPECT_EQ(r.reduced.limit_held, 0);

    Seam::start_entries = 0;
    Seam::refuse_whole = true;
    KernelQpAdapter all{QpOptions{}};
    const Told b = solve(all, q);
    ASSERT_EQ(b.thrown, "");
    ASSERT_EQ(b.results.size(), 1u);
    const KernelResult &s = b.results[0];
    EXPECT_EQ(s.status, KernelStatus::kOptimal);
    ASSERT_EQ(s.x.size(), static_cast<std::size_t>(n));
    for (int j = 0; j < n; ++j) {
        EXPECT_NEAR(s.x[static_cast<std::size_t>(j)], 1.0, 1e-9);
        EXPECT_NEAR(s.x[static_cast<std::size_t>(j)], r.x[static_cast<std::size_t>(j)], 1e-9);
    }
    EXPECT_EQ(s.reduced.start_taken, 8);
    EXPECT_EQ(s.reduced.start_no_room, 0);
    EXPECT_EQ(s.reduced.limit_held, 0);
}

// H is 4 on 0 to 5 and (1, 2; 2, 1) on 6 and 7, with no cost: the curvature along (1, -1) is -2.
// With 24 entries and 8 candidates the start takes 3, the largest pivots, and leaves out 6 and 7.
TEST_F(ReducedReuseSeams, ACutStartHidesNoNegativeCurvature) {
    constexpr int n = 8;
    QpProblem q;
    q.H = SpMatRM(n, n);
    for (int i = 0; i < 6; ++i) {
        q.H.coeffRef(i, i) = 4.0;
    }
    q.H.coeffRef(6, 6) = 1.0;
    q.H.coeffRef(6, 7) = 2.0;
    q.H.coeffRef(7, 7) = 1.0;
    q.H.makeCompressed();
    q.g = Vec::Zero(n);
    q.Ae = SpMatRM(0, n);
    q.be = Vec(0);
    q.Ai = SpMatRM(0, n);
    q.bi = Vec(0);
    const double inf = std::numeric_limits<double>::infinity();
    q.lower = Vec::Constant(n, -inf);
    q.upper = Vec::Constant(n, inf);

    Seam::start_entries = 24;
    KernelQpAdapter limited{QpOptions{}};
    const Told cut = solve(limited, q);
    ASSERT_EQ(cut.thrown, "");
    ASSERT_EQ(cut.results.size(), 1u);
    const KernelResult &r = cut.results[0];
    EXPECT_NE(r.status, KernelStatus::kOptimal);
    EXPECT_EQ(r.reduced.start_taken, 3);
    EXPECT_EQ(r.reduced.start_no_room, 5);

    q.lower = Vec::Constant(n, -1.0);
    q.upper = Vec::Constant(n, 1.0);
    hven::detail::kernel::KernelStart start;
    start.kind = hven::detail::kernel::StartKind::kWarm;
    start.x.assign(n, 0.0);
    start.labels.state.assign(n, hven::detail::kernel::LabelState::kSuperbasic);
    start.labels.side.assign(n, hven::detail::kernel::NonbasicSide::kLower);
    KernelQpAdapter bounded{QpOptions{}};
    const Told warm = solve(bounded, q, &start);
    ASSERT_EQ(warm.thrown, "");
    ASSERT_FALSE(warm.results.empty());
    for (const KernelResult &w : warm.results) {
        if (w.status == KernelStatus::kOptimal) {
            ASSERT_EQ(w.x.size(), static_cast<std::size_t>(n));
            EXPECT_NE(w.x[6], 0.0);
            EXPECT_NE(w.x[7], 0.0);
        }
    }
}

// With and without what is kept, QP after QP through one adapter each, the first choice of labels
// on and off: every number of the way is the same, and columns are saved.
TEST_F(ReducedReuseSeams, NoSolveGoesAnotherWay) {
    Index formed = 0;
    Index needed = 0;
    for (const bool chosen : {true, false}) {
        if (!chosen) {
            Phase::holds_back = [](cert::Index) { return true; };
        }
        KernelQpAdapter with{QpOptions{}};
        KernelQpAdapter without{QpOptions{}};
        for (unsigned seed = 0; seed < 120; ++seed) {
            SCOPED_TRACE(seed);
            const QpProblem q =
                random_qp(seed, {4 + static_cast<int>(seed % 9), static_cast<int>(seed % 4),
                                 seed % 3 == 0 ? 0.0 : 2.0, 1.0});
            Seam::off = true;
            const Told b = solve(without, q);
            Seam::off = false;
            const Told a = solve(with, q);
            expect_equal(a, b);
            for (const KernelResult &r : a.results) {
                formed += r.reduced.columns_formed;
                needed += r.reduced.start_columns + r.reduced.run_columns +
                          r.reduced.trial_columns + r.reduced.judged_columns;
            }
        }
    }
    EXPECT_GT(Seam::compared, 400);
    EXPECT_LT(2 * formed, needed);
}

// The last subproblem of HS79, to six digits: three equations, two superbasic labels. For a label
// the whole matrix takes one solve with B and one with its transpose, and the proof at the end
// takes them over. No result shows whether it does: only the number of solves.
TEST_F(ReducedReuseSeams, TheSolvesOfALastSubproblem) {
    const auto sparse = [](std::initializer_list<std::initializer_list<double>> rows) {
        SpMatRM m(static_cast<int>(rows.size()), 5);
        int i = 0;
        for (const auto &row : rows) {
            int j = 0;
            for (const double v : row) {
                if (v != 0.0) {
                    m.insert(i, j) = v;
                }
                ++j;
            }
            ++i;
        }
        m.makeCompressed();
        return m;
    };
    QpProblem q;
    q.H = sparse({{4.0, -2.0, 0.0, 0.0, -0.000261},
                  {0.0, 3.92235, -2.0, 0.0, 0.0},
                  {0.0, 0.0, 2.00592, -0.315551, 0.0},
                  {0.0, 0.0, 0.0, 0.338832, -0.0232807},
                  {0.0, 0.0, 0.0, 0.0, 0.0232807}});
    q.g = Vec{{0.0392648, 0.122569, 0.203384, 0.0167148, 0.000341808}};
    q.Ae = sparse({{1.0, 2.72528, 6.50796, 0.0, 0.0},
                   {0.0, 1.0, -2.94572, 1.0, 0.0},
                   {1.67907, 0.0, 0.0, 0.0, 1.19114}});
    q.be = Vec{{-3.98e-4, 8.52e-5, 2.2e-7}};
    q.Ai = SpMatRM(0, 5);
    q.bi = Vec(0);
    q.lower = Vec::Constant(5, -std::numeric_limits<double>::infinity());
    q.upper = -q.lower;
    Seam::compares = false; // it would solve again
    for (const bool off : {false, true}) {
        SCOPED_TRACE(off);
        Seam::off = off;
        std::vector<KernelResult> results;
        Results::on_result = [&](int, KernelResult &r) { results.push_back(r); };
        KernelQpAdapter adapter{QpOptions{}};
        EXPECT_TRUE(adapter.solve({.qp = q, .radius = 1.0}).usable());
        ASSERT_EQ(results.size(), 1u);
        const KernelResult &r = results[0];
        EXPECT_EQ(r.reduced.start_columns, 2);
        EXPECT_EQ(r.reduced.judged_columns, 2);
        EXPECT_EQ(r.reduced.columns_formed, off ? 4 : 2);
        EXPECT_EQ(r.factor.solves, off ? 19 : 15);
        EXPECT_EQ(r.factor.solves + r.factor.solves_saved, 19);
    }
}

// A, then B, then A, through one adapter, and A through a new one. Whatever becomes of B, nothing
// of it is read later.
class OneAfterAnother : public ReducedReuseSeams {
  protected:
    static void expect_nothing_left(const std::function<void(KernelQpAdapter &)> &b,
                                    const QpProblem &a) {
        KernelQpAdapter one{QpOptions{}};
        KernelQpAdapter plain{QpOptions{}};
        const Told first = solve(one, a);
        (void)solve(plain, a);
        ASSERT_EQ(first.thrown, "");
        ASSERT_FALSE(first.results.empty());
        const ReducedCounters &c = first.results[0].reduced;
        ASSERT_LT(c.columns_formed, c.start_columns + c.judged_columns); // something is kept
        b(one);
        b(plain);
        Seam::off = true;
        const Told want = solve(plain, a);
        Seam::off = false;
        expect_equal(solve(one, a), want);
        KernelQpAdapter fresh{QpOptions{}};
        expect_equal(solve(fresh, a), first);
    }
    QpProblem a = random_qp(1, {8, 2, 2.0, 1.0});
    QpProblem no_rows = random_qp(1, {8, 0, 2.0, 1.0});
};

TEST_F(OneAfterAnother, AnotherShape) {
    const QpProblem b = random_qp(5, {11, 3, 2.0, 1.0});
    expect_nothing_left([&](KernelQpAdapter &k) { (void)solve(k, b); }, a);
    expect_nothing_left([&](KernelQpAdapter &k) { (void)solve(k, a); }, no_rows);
}

TEST_F(OneAfterAnother, TheSameShapeWithOtherValues) {
    const QpProblem b = random_qp(1, {8, 2, 2.0, 3.0});
    expect_nothing_left([&](KernelQpAdapter &k) { (void)solve(k, b); }, a);
    const QpProblem c = random_qp(1, {8, 0, 2.0, 3.0});
    expect_nothing_left([&](KernelQpAdapter &k) { (void)solve(k, c); }, no_rows);
}

// No solve of B from the one numbered `when` on has a finite result.
TEST_F(OneAfterAnother, ASolveThatEndsInAnError) {
    const QpProblem b = random_qp(1, {8, 2, 2.0, 3.0});
    int errors = 0;
    for (int when = 0; when < 30; when += 3) {
        SCOPED_TRACE(when);
        const auto spoiled = [&](KernelQpAdapter &k) {
            Lu::on_solve = [when, n = 0](Lu::Solve, std::span<double> out) mutable {
                if (n++ >= when) {
                    out[0] = std::numeric_limits<double>::quiet_NaN();
                }
            };
            for (const KernelResult &r : solve(k, b).results) {
                errors += r.status == KernelStatus::kNumericalError ? 1 : 0;
            }
            Lu::on_solve = nullptr;
        };
        expect_nothing_left(spoiled, a);
    }
    EXPECT_GT(errors, 4);
}

TEST_F(OneAfterAnother, AnExceptionInASolve) {
    const QpProblem b = random_qp(1, {8, 2, 2.0, 3.0});
    int thrown = 0;
    for (int when = 0; when < 30; when += 3) {
        SCOPED_TRACE(when);
        const auto broken = [&](KernelQpAdapter &k) {
            Lu::on_solve = [when, n = 0](Lu::Solve, std::span<double>) mutable {
                if (n++ == when) {
                    throw std::runtime_error("at a solve");
                }
            };
            thrown += solve(k, b).thrown == "at a solve" ? 1 : 0;
            Lu::on_solve = nullptr;
        };
        expect_nothing_left(broken, a);
    }
    EXPECT_GT(thrown, 4);
}

// Of the exceptions at a factorization only std::bad_alloc leaves the kernel; the others are an
// answer of the basis (BasisFactor).
TEST_F(OneAfterAnother, AnExceptionAtAFactorization) {
    const QpProblem b = random_qp(1, {8, 2, 2.0, 3.0});
    int thrown = 0;
    for (int when = 0; when < 3; ++when) {
        SCOPED_TRACE(when);
        const auto broken = [&](KernelQpAdapter &k) {
            Lu::on_factorize =
                [when, n = 0](const Lu::Request &) mutable -> std::optional<Lu::FactorAnswer> {
                if (n++ == when) {
                    throw std::bad_alloc();
                }
                return std::nullopt;
            };
            thrown += solve(k, b).thrown == std::bad_alloc().what() ? 1 : 0;
            Lu::on_factorize = nullptr;
        };
        expect_nothing_left(broken, a);
    }
    EXPECT_GT(thrown, 0);
}

} // namespace
