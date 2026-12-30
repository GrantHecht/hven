// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The strict functions of the QP kernel neither obtain nor release memory while their guard of the
// floating-point mode stands: a replaced operator new is foreign code, and it must run in the mode
// of the caller. The caller here flushes subnormals, which no guarded code does, so an allocation
// under a guard finds flushing off. An executable of its own, because it replaces operator new.

#if defined(__x86_64__) || defined(_M_X64) || defined(__aarch64__)

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <limits>
#include <new>
#include <span>
#include <vector>

#include <gtest/gtest.h>
#if defined(__aarch64__)
#include "qp/support/fp_control_aarch64.h"
#else
#include <immintrin.h>
#endif

#include <hven/detail/qp/kernel/derived_sides.h>
#include <hven/detail/qp/kernel/descent_certificate.h>
#include <hven/detail/qp/kernel/dual_limits.h>
#include <hven/detail/qp/kernel/farkas_margin.h>
#include <hven/detail/qp/kernel/feasibility_kernel.h>
#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/kernel/kernel_arithmetic.h>
#include <hven/detail/qp/kernel/multiplier_bound.h>
#include <hven/detail/qp/kernel/price_order.h>
#include <hven/detail/qp/kernel/rank_certificate.h>
#include <hven/detail/qp/kernel/ray_certificate.h>
#include <hven/detail/qp/kernel/reduced_factor.h>
#include <hven/detail/qp/kernel/reduced_hessian.h>
#include <hven/detail/qp/kernel/release_ledger.h>
#include <hven/detail/qp/kernel/terminal_caps.h>

#include "qp/support/kernel_test_support.h"

namespace {
constexpr unsigned kFlushToZero = 0x8000U;
bool armed = false;
int calls = 0;   // of new and delete while armed
int guarded = 0; // those that found flushing off
int change = 0;  // the call that switches flushing on, or 0

void count() {
    if (armed) {
        ++calls;
        guarded += (_mm_getcsr() & kFlushToZero) == 0 ? 1 : 0;
        if (calls == change) {
            _mm_setcsr(_mm_getcsr() | 0x8040U);
        }
    }
}
} // namespace

// The array and nothrow forms not replaced here call these.
void *operator new(std::size_t size) {
    count();
    if (void *p = std::malloc(size == 0 ? 1 : size)) {
        return p;
    }
    throw std::bad_alloc();
}
void *operator new(std::size_t size, const std::nothrow_t &) noexcept {
    count();
    return std::malloc(size == 0 ? 1 : size);
}
void operator delete(void *p) noexcept {
    count();
    std::free(p);
}
void operator delete(void *p, std::size_t) noexcept {
    count();
    std::free(p);
}

namespace {

using namespace hven::detail::cert;

struct Count {
    int calls;
    int guarded;
};
template <class F> Count run(F &&f) {
    const unsigned before = _mm_getcsr();
    calls = guarded = 0;
    _mm_setcsr(before | kFlushToZero);
    armed = true;
    f();
    armed = false;
    _mm_setcsr(before);
    return {calls, guarded};
}

class StrictAllocation : public ::testing::Test {
  protected:
    void SetUp() override {
        if (!FpEnvGuard::supported()) {
            GTEST_SKIP() << "no guard for this environment";
        }
    }
};

// The count is not blind: memory obtained and released under a guard is seen.
TEST_F(StrictAllocation, AnAllocationUnderAGuardIsSeen) {
    const auto allocate = [] { ::operator delete(::operator new(8)); };
    Count n = run(allocate);
    EXPECT_EQ(n.calls, 2);
    EXPECT_EQ(n.guarded, 0);
    n = run([&] {
        const FpEnvGuard guard;
        allocate();
    });
    EXPECT_EQ(n.calls, 2);
    EXPECT_EQ(n.guarded, 2);
}

TEST_F(StrictAllocation, TheRankCertificateKeepsItsWorkOutsideTheGuard) {
    // Two orthonormal columns of length 3, and the third unit vector.
    const std::array<double, 6> a{1.0, 0.0, 0.0, 0.0, 1.0, 0.0};
    const std::array<double, 4> x{1.0, 0.0, 0.0, 1.0};
    const std::array<double, 3> cand{0.0, 0.0, 1.0};
    const std::array<double, 2> c{};
    const ColsView view{a.data(), 3, 2, 3};
    std::array<double, 2> nu{};
    ColumnNorms norms{nu, 0.0, 0.0};
    SigmaCertificate sigma{};
    RankReading rank{};
    bool ok = false;
    const Count n = run([&] {
        ok = column_norms(view, nu, norms.kappa_a, norms.alpha_f);
        sigma = certify_sigma_min(view, norms, ColsView{x.data(), 2, 2, 2});
        rank = certify_rank(view, norms, cand, c, sigma.sigma_lo, 1e-8);
        (void)grow_sigma(sigma, rank.d_lo, rank.c_hi);
        (void)certify_pivot_distance(view, norms, cand, cand, sigma.sigma_lo);
    });
    EXPECT_TRUE(ok);
    EXPECT_TRUE(sigma.defined); // the work was done
    EXPECT_TRUE(rank.valid);
    EXPECT_GE(n.calls, 4);
    EXPECT_EQ(n.guarded, 0);
}

TEST_F(StrictAllocation, TheArithmeticOfTheFeasibilityPhases) {
    const std::array<double, 2> two{1.0, 2.0};
    const std::array<double, 2> low{-1.0, -1.0};
    const std::array<double, 2> high{3.0, 3.0};
    const std::array<double, 2> none{-std::numeric_limits<double>::infinity(), 0.0};
    const std::array<std::int64_t, 2> start{0, 2};
    const std::array<std::int64_t, 2> column{0, 1};
    const std::array<double, 1> below{-4.0};
    const std::array<double, 1> above{4.0};
    const std::array<int, 1> exponent{0};
    std::array<double, 2> out{};
    std::array<std::uint8_t, 2> marks{};
    const std::array<std::uint8_t, 1> wanted{1};
    std::array<std::uint8_t, 1> failed{};
    std::array<double, 1> one{};
    std::array<double, 1> other{};
    EndPoint end;
    RowTest rows;
    const Count n = run([&] {
        (void)read_pair(1.0, 1.0, 1e-9);
        (void)snap_value(1.0, 1.0);
        (void)window_around_origin(-1.0, 1.0, 1.0);
        (void)window_around(0.0, -1.0, 1.0, 1.0);
        (void)row_scale(two, low);
        scale_by_power(two, 3, out);
        (void)phase1_slope(two);
        (void)mark_clamped(low, 1.0, two, two, marks);
        (void)end_point_tolerance(1e-9, 1.0, 1.0, 1.0, 0);
        const ScaledRows a{start, column, two, below, above, exponent};
        (void)farkas_margin(a, above, above, low, high, 1e20, 1e-9, 10.0);
        (void)derive_sides(a, below, above, none, high, 1e20, 1e-9);
        end = read_end_point(a, low, low, high, 1e-9);
        rows = read_rows(a, low, 1e-9, failed);
        (void)rows_within_tolerance(a, low, 1e-9);
        (void)read_change(a, low, high, 1e-9);
        (void)rows_improve(rows, rows);
        lower_tolerances(a, low, 1e-9, one, other);
        (void)move_row_sides(a, 1e-9, one, other);
        lower_tolerances_at_move(a, low, 1e-9, one, other);
        lower_moved_tolerances(a, below, above, low, 1e-9, true, one, other);
        (void)crossed_row_tolerance(2, 1.0, 0.5, 1e-9);
        (void)largest_violation(a, low, below, above);
        activity_error_weights(a, out);
        (void)violation_bounds(a, one, low, low, high, out);
        exact_distances(a, low, above, wanted, one);
    });
    EXPECT_EQ(end.row, 0);
    EXPECT_EQ(rows.row, 0);
    EXPECT_EQ(n.guarded, 0);
}

// Two rows determine two variables without sides, so the sides come from the block of both.
TEST_F(StrictAllocation, TheSidesDerivedFromABlock) {
    constexpr double kInfinity = std::numeric_limits<double>::infinity();
    const std::array<std::int64_t, 3> start{0, 3, 6};
    const std::array<std::int64_t, 6> column{0, 1, 2, 0, 1, 2};
    const std::array<double, 6> value{-0.1, 1.0, -0.1, -0.3, 0.1, 1.0};
    const std::array<double, 2> side{0.0, 0.0};
    const std::array<int, 2> exponent{0, 0};
    const std::array<double, 3> lower{0.0, -kInfinity, -kInfinity};
    const std::array<double, 3> upper{1.0, kInfinity, kInfinity};
    DerivedSides out;
    const Count n = run([&] {
        out = derive_sides({start, column, value, side, side, exponent}, side, side, lower, upper,
                           1e20, 1e-9);
    });
    EXPECT_EQ(out.blocks_used, 1);
    EXPECT_EQ(out.sides, 4);
    EXPECT_GT(n.calls, 0);
    EXPECT_EQ(n.guarded, 0);
}

// The kernel looks for the variable that lacks a side only in its own mode. operator new switches
// flushing on, at each of its calls in turn. The solve derives sides once, needs them, and ends
// right after its only proof has failed. So where a lost mode is reported and the sides had been
// derived, it was lost between the two, and seen before the search.
TEST_F(StrictAllocation, AModeLostWhileSidesAreDerivedIsSeen) {
    using namespace hven::detail::kernel;
    const hven::kernel_test::Qp q(
        {{-0.1, 1.0, 0.0, 0.0}, {0.0, -0.1, 1.0, 0.0}, {0.0, 0.0, -0.1, 1.0}, {0.0, 0.0, 0.0, 1.0}},
        {{0.0, 0.0},
         {0.0, 0.0},
         {0.0, 0.0},
         {1e-3 + 1.5e-9, std::numeric_limits<double>::infinity()}},
        {{0.0, 1.0},
         {-hven::kernel_test::kInf, hven::kernel_test::kInf},
         {-hven::kernel_test::kInf, hven::kernel_test::kInf},
         {-hven::kernel_test::kInf, hven::kernel_test::kInf}});
    KernelOptions options;
    options.move_row_sides = false;
    KernelResult r;
    const auto solve_changing_at = [&](int call) {
        change = call;
        const unsigned before = _mm_getcsr();
        calls = 0;
        armed = true;
        r = find_feasible_point(q.input(), {}, options);
        armed = false;
        _mm_setcsr(before);
        change = 0;
        return calls;
    };
    const int all = solve_changing_at(0);
    ASSERT_EQ(r.reason, KernelReason::kInfeasibleUncertified);
    ASSERT_EQ(r.derived_sides.side_missing, 1);
    ASSERT_EQ(r.derived_sides.derived, 1);
    ASSERT_GE(r.derived_sides.open_variable, 0);
    int seen = 0;
    for (int call = 1; call <= all; ++call) {
        (void)solve_changing_at(call);
        if (r.reason == KernelReason::kFpEnvironmentUnsupported && r.derived_sides.derived == 1) {
            ++seen;
            EXPECT_EQ(r.derived_sides.refused_end, 0);
        }
    }
    EXPECT_GT(seen, 0);
}

TEST_F(StrictAllocation, TheRoundedStep) {
    const std::array<double, 2> x{0.5, 0.5};
    const std::array<double, 2> d{1.0, -1.0};
    const std::array<double, 2> low{0.0, 0.0};
    const std::array<double, 2> high{1.0, 1.0};
    const std::array<Snap, 1> snaps{Snap{0, 1.0}};
    std::array<double, 2> plus{};
    bool ok = false;
    const Count n = run([&] { ok = rounded_step(x, 0.5, d, low, high, snaps, plus); });
    EXPECT_TRUE(ok);
    EXPECT_GE(n.calls, 2);
    EXPECT_EQ(n.guarded, 0);
}

TEST_F(StrictAllocation, TheLineModelAtAPoint) {
    const std::array<Index, 3> outer{0, 2, 4};
    const std::array<Index, 4> inner{0, 1, 0, 1};
    const std::array<double, 4> values{2.0, 1.0, 1.0, 2.0};
    const SymCsrView h{2, outer.data(), inner.data(), values.data()};
    const std::array<double, 2> c{-1.0, 0.0};
    const std::array<double, 2> x{0.5, 0.5};
    const std::array<double, 2> d{1.0, 0.0};
    std::array<double, 2> g{};
    std::array<double, 2> eps_g{};
    std::array<double, 2> h_d{};
    std::array<double, 2> eps_h{};
    LineModel exact{};
    ObjectiveChange change{};
    ObjectiveRange range{};
    const Count n = run([&] {
        const CheckedHessian checked(h);
        (void)gradient_with_bound(checked, c, x, g, eps_g);
        (void)hessian_product_with_bound(checked, d, h_d, eps_h);
        range = objective_bounds(c, g, eps_g, x);
        exact = exact_line_model(checked, c, x, d);
        change = exact_change(checked, c, x, d);
    });
    EXPECT_EQ(exact.kappa_hat, 2.0);
    EXPECT_EQ(change.hi, -0.25);
    EXPECT_LT(range.lo, range.hi);
    EXPECT_EQ(n.guarded, 0);
}

// Not strict, and tested here because this program counts: a table that has its last size obtains
// no more memory.
TEST_F(StrictAllocation, TheLedgerOfReleases) {
    using hven::detail::kernel::PlaceKey;
    using hven::detail::kernel::ReleaseLedger;
    constexpr std::int64_t kLines = 100;
    ReleaseLedger ledger(kLines);
    const auto lap = [&](std::int64_t iteration) {
        for (std::int64_t l = 0; l < kLines + 1; ++l) {
            PlaceKey place;
            place.add(l, PlaceKey::Role::kAtLower);
            (void)ledger.knows(place);
            (void)ledger.refuses(place, l, {0.0, 0.0}, iteration);
            (void)ledger.write(place, l, {0.0, 0.0}, iteration);
        }
    };
    EXPECT_GE(run([&] { lap(1); }).calls, 1);
    EXPECT_TRUE(ledger.full());
    EXPECT_EQ(run([&] { lap(2); }).calls, 0);
}

TEST_F(StrictAllocation, TheMultiplierBound) {
    const std::array<Index, 3> start{0, 2, 3};
    const std::array<Index, 3> row{0, 1, 1};
    const std::array<double, 3> value{1.0, 2.0, 1.0};
    const std::array<double, 4> gradient{1.0, -1.0, 0.0, 0.0};
    const std::array<double, 2> pi{0.5, 0.25};
    const std::array<Index, 2> basic{0, 3};
    std::array<double, 4> price{};
    std::array<double, 2> norm{};
    double e = 0.0;
    double solved = 0.0;
    const Count n = run([&] {
        const SparseColumns a{2, start, row, value};
        multipliers(a, gradient, pi, price);
        const double rho = basis_residual_bound(a, basic, gradient, gradient, pi);
        const MultiplierErrorPass pass =
            multiplier_error_pass(rho, norm_bound(pi), 0.5, EvidenceClass::kCertified, 2);
        column_norm_bounds(a, norm);
        e = multiplier_error_bound(pass, 2, norm[0], 1.0, 0.0);
        (void)wrong_signed_beyond(1.0, e);
        std::array<double, 2> by_label{};
        basis_residual_bounds(a, basic, gradient, gradient, pi, by_label);
        solved = multiplier_error_bound_solved(pass, weighted_size_bound(by_label, pi),
                                               column_solve_residual_bound(a, basic, 1, pi),
                                               multiplier_rounding_bound(a, 1, -1.0, 0.0, pi));
    });
    EXPECT_GT(solved, 0.0);
    EXPECT_GE(n.calls, 2); // the work was done
    EXPECT_GT(e, 0.0);
    EXPECT_EQ(n.guarded, 0);
}

TEST_F(StrictAllocation, TheLimitsOfAColumn) {
    const std::array<Index, 2> start{0, 1};
    const std::array<Index, 1> index{0};
    const std::array<double, 1> one{1.0};
    double sum = 0.0;
    const Count n = run([&] {
        const SparseColumns a{1, start, index, one};
        const ColumnLimit l = column_limit(a, 0, 1.0, 0.0, one, 1e-9);
        const ColumnLimit end = column_limit_at_end(a, 0, 1.0, 0.0, one, 1e-9);
        sum = work_limit(l) + newton_limit(l) + kept_limit(l) + end_limit(end);
    });
    EXPECT_GT(sum, 0.0); // the work was done
    EXPECT_EQ(n.guarded, 0);
}

// x0^2 / 2 + x1^2 / 2 - x0 + x1 with the row x0 = 1 given twice, with large multipliers that
// cancel: the one column is summed exactly, the other one in double.
TEST_F(StrictAllocation, TheTestsOfAnEnd) {
    const std::array<std::int64_t, 3> row_start{0, 1, 2};
    const std::array<std::int64_t, 2> column{0, 0};
    const std::array<Index, 3> start{0, 2, 2};
    const std::array<Index, 2> row{0, 1};
    const std::array<double, 2> one{1.0, 1.0};
    const std::array<int, 2> exponent{0, 0};
    const std::array<Index, 3> outer{0, 1, 2};
    const std::array<Index, 2> inner{0, 1};
    const std::array<double, 2> low{0.0, 0.0};
    const std::array<double, 2> high{2.0, 2.0};
    const std::array<double, 2> x{1.0, 0.0};
    const std::array<double, 2> cost{-1.0, 1.0};
    const std::array<double, 2> price{0x1p50, -0x1p50};
    const std::array<Standing, 4> standing{Standing::kBasic, Standing::kAtLower, Standing::kAtLower,
                                           Standing::kAtLower};
    TerminalPoint in;
    in.hessian = {2, outer.data(), inner.data(), one.data()};
    in.cost = cost;
    in.rows = {row_start, column, one, one, one, exponent};
    in.columns = {2, start, row, one};
    in.side_lower = in.side_upper = one;
    in.lower = low;
    in.upper = high;
    in.x = x;
    in.standing = standing;
    in.price = price;
    in.feasibility_tolerance = 1e-9;
    in.optimality_tolerance = 1e-9;
    std::array<double, 2> y{};
    std::array<double, 2> z{};
    TerminalCaps caps;
    SecondOrder order = SecondOrder::kUnverified;
    const Count n = run([&] {
        caps = read_terminal_caps(in, y, z);
        SecondOrderEvidence evidence;
        evidence.convex = convex_by_entries(in.hessian);
        order = second_order(evidence);
    });
    EXPECT_TRUE(caps.passed()); // the work was done
    EXPECT_EQ(caps.exact_columns, 1);
    EXPECT_EQ(order, SecondOrder::kConvex);
    EXPECT_GE(n.calls, 8);
    EXPECT_EQ(n.guarded, 0);
}

// M = (4, 2; 2, 5).
TEST_F(StrictAllocation, TheReducedFactor) {
    const std::array<double, 2> diagonal{4.0, 5.0};
    const std::array<double, 2> first{2.0, 5.0};
    const std::array<double, 2> second{4.0, 2.0};
    const std::array<Index, 2> label{7, 8};
    const std::array<double, 1> only{4.0};
    const std::array<double, 2> refused{2.0, 1.0};
    const std::array<double, 2> none{0.0, 0.0};
    std::array<double, 2> b{6.0, 7.0};
    bool stands = false;
    const Count n = run([&] {
        PartialCholesky p(diagonal, 2);
        (void)p.take(first);
        (void)p.take(second);
        ReducedFactor f(2);
        f.start(p, label);
        stands = f.remove(0) && f.remove(0) && f.append(7, only) && !f.append(8, refused);
        stands = stands && f.append(8, first);
        f.solve(b);
        stands = stands && f.enter_from_outside(none) && f.enter_basis(0, first) && f.updated();
    });
    EXPECT_TRUE(stands); // the work was done
    EXPECT_NEAR(b[0], 1.0, 1e-14);
    EXPECT_NEAR(b[1], 1.0, 1e-14);
    EXPECT_GE(n.calls, 4);
    EXPECT_EQ(n.guarded, 0);
}

TEST_F(StrictAllocation, ThePriceOrder) {
    const std::array<WeightedAmount, 2> candidates{WeightedAmount{1.0, 1.0, 0},
                                                   WeightedAmount{-3.0, 2.0, 1}};
    std::int64_t first = -1;
    const Count n = run([&] { first = first_in_price_order(candidates); });
    EXPECT_EQ(first, 1);
    EXPECT_EQ(n.guarded, 0);
}

// One row x0 + x1 + x2 with x0 basic and the identity as H: M = (2, 1; 1, 2).
TEST_F(StrictAllocation, TheReducedHessian) {
    const std::array<Index, 4> start{0, 1, 2, 3};
    const std::array<Index, 3> row{0, 0, 0};
    const std::array<double, 3> value{1.0, 1.0, 1.0};
    const std::array<Index, 4> outer{0, 1, 2, 3};
    const std::array<Index, 3> inner{0, 1, 2};
    const SymCsrView h{3, outer.data(), inner.data(), value.data()};
    const std::array<Index, 1> basic{0};
    const std::array<std::uint8_t, 3> marks{1, 0, 0};
    const std::array<Index, 1> reduced{1};
    const std::array<double, 4> z{-1.0, 1.0, 0.0, 0.0};
    const std::array<double, 3> no_error{};
    const std::array<double, 1> y{-1.0};
    const std::array<double, 4> matrix{2.0, 1.0, 1.0, 2.0};
    std::array<double, 6> work{};
    std::array<double, 1> column{};
    std::array<double, 4> z_in_units{-4.0, 1.0, 0.0, 0.0};
    std::array<double, 3> h_z_in_units{-4.0, 1.0, 0.0};
    std::array<double, 3> error_in_units{0x1p-50, 0x1p-50, 0.0};
    std::array<double, 1> y_in_units{-7.0};
    ColumnUnit unit;
    EigenvalueBound eigenvalue;
    const Count n = run([&] {
        const ReducedBasis b{{1, start, row, value}, basic, marks, reduced, {}};
        const double h_bb = basic_negative_curvature(b, h);
        const ReducedDirection d{z, std::span(z).first(3), no_error, y};
        DirectionResiduals r;
        ReducedColumnSums sums;
        sums.reset(1);
        direction_residuals(b, d, r);
        column[0] = reduced_column_bound(b, d, r, 1.0, h_bb, sums);
        eigenvalue = bound_smallest_eigenvalue(matrix, 2, reduced_error_bound(column), work);
        unit = put_in_units(b.a, 1, z_in_units, h_z_in_units, error_in_units, y_in_units);
        (void)reduced_unit(8.0);
    });
    EXPECT_TRUE(eigenvalue.bound.defined); // the work was done
    EXPECT_EQ(unit.unit, 0.25);
    EXPECT_GE(n.calls, 8);
    EXPECT_EQ(n.guarded, 0);
}

// One row x0 + x1 <= 1 with x0 basic, x1 superbasic and the identity as H.
TEST_F(StrictAllocation, TheRayCertificate) {
    constexpr double kInf = std::numeric_limits<double>::infinity();
    const std::array<std::int64_t, 2> row_start{0, 2};
    const std::array<std::int64_t, 2> row_column{0, 1};
    const std::array<double, 2> ones{1.0, 1.0};
    const std::array<double, 1> row_lower{-kInf};
    const std::array<double, 1> row_upper{1.0};
    const std::array<int, 1> exponent{0};
    const std::array<double, 2> lower{-kInf, -kInf};
    const std::array<double, 2> upper{4.0, kInf};
    const std::array<Index, 3> start{0, 1, 2};
    const std::array<Index, 2> row{0, 0};
    const std::array<Index, 3> outer{0, 1, 2};
    const std::array<Index, 2> inner{0, 1};
    const std::array<RayLabel, 3> role{RayLabel::kBasic, RayLabel::kReduced, RayLabel::kGiven};
    const std::array<Index, 1> basic{0};
    const std::array<Index, 1> reduced{1};
    const std::array<double, 3> d{1.0, 1.0, 0.0};
    const std::array<double, 3> none{};
    const std::array<double, 1> y{1.0};
    std::array<double, 1> rho{};
    std::array<double, 1> omega_b{};
    std::array<double, 1> omega_r{};
    std::array<RealSide, 2> list{};
    std::array<double, 3> sum{};
    std::array<double, 3> sum_low{};
    Index approached = -1;
    RayResidual found = RayResidual::kInvalid;
    CorrectionJudgement judgement;
    SideReading reading;
    RayReport report;
    const Count n = run([&] {
        const SymCsrView h{2, outer.data(), inner.data(), ones.data()};
        const ScaledRows rows{row_start, row_column, ones, row_lower, row_upper, exponent};
        const RaySystem s{rows, lower, upper, {1, start, row, ones}, h, role, basic, reduced};
        approached = approached_sides(s, d);
        add_correction(sum, sum_low, none);
        const TwoPartVector e{sum, sum_low};
        found = ray_residuals(s, d, e, y, {}, {rho, omega_b, omega_r});
        judgement = judge_correction(d, none, 1.0, 2, 2);
        reading = read_sides(s, d, e, none, list);
        report = report_ray(rows, row_lower, row_upper, lower, upper, h, std::span(none).first(2),
                            std::span(d).first(2), -1.0, 0.0, 1e-9);
    });
    EXPECT_EQ(approached, 2); // the work was done
    EXPECT_EQ(found, RayResidual::kNonzero);
    EXPECT_EQ(judgement.verdict, CorrectionVerdict::kStop);
    EXPECT_EQ(reading.real, 1);
    EXPECT_GT(report.fall, 0.0);
    EXPECT_EQ(n.guarded, 0);
}

TEST_F(StrictAllocation, TheLowRankPartOfTheHessian) {
    const std::array<Index, 3> outer{0, 1, 2};
    const std::array<Index, 2> inner{0, 1};
    const std::array<double, 2> values{1.0, 1.0};
    const std::array<double, 4> u{0.5, 0.25, -0.5, 0.75};
    const std::array<double, 2> theta{1.0, 2.0};
    const std::array<double, 4> v{0.25, -0.5, 0.75, 0.25};
    const std::array<double, 2> g{-1.0, 0.5};
    const std::array<double, 2> x{0.5, -0.25};
    const std::array<double, 2> d{1.0, 0.5};
    const std::array<std::int64_t, 1> no_rows{0};
    const std::array<std::int64_t, 0> no_columns{};
    const std::array<double, 0> no_values{};
    const std::array<double, 0> no_bounds{};
    const std::array<int, 0> no_exponent{};
    const std::array<double, 2> lower{-1.0, -1.0};
    const std::array<double, 2> upper{1.0, 1.0};
    const std::array<Index, 3> a_start{0, 0, 0};
    const std::array<Index, 0> a_row{};
    const std::array<double, 0> a_value{};
    const std::array<RayLabel, 2> role{RayLabel::kReduced, RayLabel::kReduced};
    const std::array<Index, 0> basic{};
    const std::array<Index, 2> reduced{0, 1};
    const std::array<double, 2> ray_d{1.0, 0.5};
    const std::array<double, 2> ray_hi{0.25, 0.0};
    const std::array<double, 2> ray_lo{0.125, 0.0};
    std::array<double, 2> omega{};
    std::array<double, 2> g_hat{};
    std::array<double, 2> eps_g{};
    std::array<double, 2> h_d{};
    std::array<double, 2> eps_h{};
    double h_max = 0.0;
    LineModel line{};
    ObjectiveChange change{};
    ObjectiveRange range{};
    RayResidual found = RayResidual::kInvalid;
    bool ok = false;
    const Count n = run([&] {
        const SymCsrView h{2,
                           outer.data(),
                           inner.data(),
                           values.data(),
                           {2, 2, 2, u.data(), theta.data(), v.data()}};
        const CheckedHessian checked(h);
        const ScaledRows rows{no_rows, no_columns, no_values, no_bounds, no_bounds, no_exponent};
        const RaySystem s{rows, lower, upper, {0, a_start, a_row, a_value},
                          h,    role,  basic, reduced};
        found = ray_residuals(s, ray_d, {ray_hi, ray_lo}, {}, {},
                              {std::span<double>(), std::span<double>(), omega});
        ok = gradient_with_bound(checked, g, x, g_hat, eps_g) &&
             hessian_product_with_bound(checked, d, h_d, eps_h) &&
             hessian_entry_bound(checked, h_max);
        range = objective_bounds(g, g_hat, eps_g, x);
        line = exact_line_model(checked, g, x, d);
        change = exact_change(checked, g, x, d);
    });
    EXPECT_EQ(found, RayResidual::kNonzero);
    EXPECT_TRUE(ok);
    EXPECT_TRUE(line.valid);
    EXPECT_TRUE(change.valid);
    EXPECT_LT(range.lo, range.hi);
    EXPECT_GE(n.calls, 2);
    EXPECT_EQ(n.guarded, 0);
}

} // namespace

#endif
