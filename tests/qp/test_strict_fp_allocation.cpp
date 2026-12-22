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
#include <hven/detail/qp/kernel/farkas_margin.h>
#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/kernel/kernel_arithmetic.h>
#include <hven/detail/qp/kernel/multiplier_bound.h>
#include <hven/detail/qp/kernel/price_order.h>
#include <hven/detail/qp/kernel/rank_certificate.h>

namespace {
constexpr unsigned kFlushToZero = 0x8000U;
bool armed = false;
int calls = 0;   // of new and delete while armed
int guarded = 0; // those that found flushing off

void count() {
    if (armed) {
        ++calls;
        guarded += (_mm_getcsr() & kFlushToZero) == 0 ? 1 : 0;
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
        (void)read_change(a, low, high, 1e-9);
        (void)rows_improve(rows, rows);
        lower_tolerances(a, low, 1e-9, one, other);
        (void)move_row_sides(a, 1e-9, one, other);
        lower_tolerances_at_move(a, low, 1e-9, one, other);
        lower_moved_tolerances(a, below, above, low, 1e-9, true, one, other);
        (void)crossed_row_tolerance(2, 1.0, 0.5, 1e-9);
        (void)largest_violation(a, low, below, above);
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

TEST_F(StrictAllocation, TheDescentCertificate) {
    const std::array<double, 2> x{0.5, 0.5};
    const std::array<double, 2> d{1.0, -1.0};
    const std::array<double, 2> low{0.0, 0.0};
    const std::array<double, 2> high{1.0, 1.0};
    const std::array<Snap, 1> snaps{Snap{0, 1.0}};
    std::array<double, 2> plus{};
    std::array<double, 2> delta{};
    bool ok = false;
    const Count n = run([&] { ok = certified_axpy(x, 0.5, d, low, high, snaps, plus, delta); });
    EXPECT_TRUE(ok);
    EXPECT_GE(n.calls, 2);
    EXPECT_EQ(n.guarded, 0);
}

TEST_F(StrictAllocation, TheLineModelsAndTheToleranceAtAPoint) {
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
    double tolerance = 0.0;
    LineModel rounded{};
    LineModel exact{};
    StepChoice step{};
    const Count n = run([&] {
        (void)scaled_tolerance(h, c, x, 1e-8, tolerance);
        (void)gradient_with_bound(h, c, x, g, eps_g);
        (void)hessian_product_with_bound(h, d, h_d, eps_h);
        rounded = bound_line_model(h, g, eps_g, d, h_d, eps_h);
        exact = exact_line_model(h, c, x, d);
        step = choose_step(exact, 1.0);
        (void)slope_within(-1.0, tolerance, 1.0, 3);
        (void)certify_descent(step.alpha, rounded, g, eps_g, h_d, eps_h, eps_h, 2.0);
    });
    EXPECT_GT(tolerance, 0.0);
    EXPECT_TRUE(rounded.valid);
    EXPECT_EQ(exact.kappa_hat, 2.0);
    EXPECT_EQ(n.guarded, 0);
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

TEST_F(StrictAllocation, ThePriceOrder) {
    const std::array<WeightedAmount, 2> candidates{WeightedAmount{1.0, 1.0, 0},
                                                   WeightedAmount{-3.0, 2.0, 1}};
    std::int64_t first = -1;
    const Count n = run([&] { first = first_in_price_order(candidates); });
    EXPECT_EQ(first, 1);
    EXPECT_EQ(n.guarded, 0);
}

} // namespace

#endif
