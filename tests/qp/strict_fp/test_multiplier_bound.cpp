// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The error bound of a computed multiplier, against exact arithmetic on bases whose inverse is
// known exactly.

#include <algorithm>
#include <array>
#include <bit>
#include <cfenv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/multiplier_bound.h>

#include "qp/support/basis_test_support.h"
#include "qp/support/cert_exact_oracle.h"

#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#elif defined(__aarch64__)
#include "qp/support/fp_control_aarch64.h"
#endif

namespace {

using namespace hven::detail::cert;
using namespace cert_oracle;
using hven::basis_test::Draw;
using Row = std::vector<double>;
using Rows = std::vector<Row>;

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kMax = std::numeric_limits<double>::max();
constexpr double kEta = std::numeric_limits<double>::denorm_min();
constexpr auto kSure = EvidenceClass::kCertified;

std::size_t at(Index i) { return static_cast<std::size_t>(i); }

struct Columns {
    Index m = 0;
    std::vector<Index> start{0};
    std::vector<Index> row;
    std::vector<double> value;
    void add(const std::vector<double> &column) {
        m = static_cast<Index>(column.size());
        for (std::size_t i = 0; i < column.size(); ++i) {
            if (column[i] != 0.0) {
                row.push_back(static_cast<Index>(i));
                value.push_back(column[i]);
            }
        }
        start.push_back(static_cast<Index>(row.size()));
    }
    [[nodiscard]] Index cols() const { return static_cast<Index>(start.size()) - 1; }
    [[nodiscard]] Index entries(Index j) const { return start[at(j) + 1] - start[at(j)]; }
    [[nodiscard]] std::span<const double> column(Index j) const {
        return std::span<const double>(value).subspan(at(start[at(j)]), at(entries(j)));
    }
    [[nodiscard]] SparseColumns view() const { return {m, start, row, value}; }
};

Dyadic norm2(const std::vector<Dyadic> &v) {
    Dyadic s = dy_zero();
    for (const Dyadic &x : v) {
        s = dy_add(s, dy_mul(x, x));
    }
    return s;
}
// bound >= sqrt(square)
// decode() ends the program with abort() if the bound is not finite.
bool covers(double bound, const Dyadic &square) {
    return dy_cmp(dy_mul(decode(bound), decode(bound)), square) >= 0;
}

// A basis of m columns, some of them slacks, with its exact inverse: column operations with small
// integers on a matrix of -1 and 1, then rows and structural columns times powers of two.
struct Basis {
    Rows b;
    Rows inverse;
    std::vector<Index> slack_row; // by position, -1 for a structural
};
Basis random_basis(Draw &draw, Index m) {
    Basis out{Rows(at(m), Row(at(m), 0.0)), Rows(at(m), Row(at(m), 0.0)),
              std::vector<Index>(at(m), -1)};
    for (Index k = 0; k < m; ++k) {
        const bool slack = draw.below(3) == 0;
        out.slack_row[at(k)] = slack ? k : -1;
        out.b[at(k)][at(k)] = out.inverse[at(k)][at(k)] = slack ? -1.0 : 1.0;
    }
    for (Index t = 0; m > 1 && t < 3 * m; ++t) {
        const Index j = draw.below(m);
        const Index step = draw.below(m - 1);
        const Index i = (j + 1 + step) % m;
        const Index c = draw.below(5);
        const auto f = static_cast<double>(c - 2);
        if (out.slack_row[at(j)] >= 0) {
            continue;
        }
        for (Index l = 0; l < m; ++l) { // column j += f column i
            out.b[at(l)][at(j)] += f * out.b[at(l)][at(i)];
            out.inverse[at(i)][at(l)] -= f * out.inverse[at(j)][at(l)];
        }
    }
    for (Index i = 0; i < m; ++i) { // the row of a slack keeps its -1
        const bool fixed =
            std::find(out.slack_row.begin(), out.slack_row.end(), i) != out.slack_row.end();
        const Index e = draw.below(13);
        const double s = fixed ? 1.0 : std::ldexp(1.0, static_cast<int>(e) - 6);
        for (Index l = 0; l < m; ++l) {
            out.b[at(i)][at(l)] *= s;
            out.inverse[at(l)][at(i)] /= s;
        }
    }
    return out;
}

// d_j = g_j - a'B^-T g_B, exactly.
Dyadic exact_multiplier(const Basis &basis, const Row &g_basic, double g, const Row &a) {
    Dyadic d = decode(g);
    for (std::size_t i = 0; i < a.size(); ++i) {
        for (std::size_t k = 0; k < a.size(); ++k) { // (B^-T)_ik = inverse_ki
            d = dy_sub(
                d, dy_mul(decode(a[i]), dy_mul(decode(basis.inverse[k][i]), decode(g_basic[k]))));
        }
    }
    return d;
}

TEST(MultiplierBound, HoldsAgainstExactArithmetic) {
    Draw draw(20261222);
    const auto noise = [&] { // in [-1, 1]
        const Index v = draw.below(Index{1} << 40);
        return std::ldexp(static_cast<double>(v), -39) - 1.0;
    };
    Index certified = 0;
    Index undecided = 0;
    Index sharper = 0;
    for (int trial = 0; trial < 1500; ++trial) {
        SCOPED_TRACE(trial);
        const Index m = 1 + draw.below(5);
        const Basis basis = random_basis(draw, m);
        Columns a;
        std::vector<Index> labels(at(m));
        for (Index k = 0; k < m; ++k) {
            Row column(at(m));
            for (Index i = 0; i < m; ++i) {
                column[at(i)] = basis.b[at(i)][at(k)];
            }
            labels[at(k)] = a.cols();
            if (basis.slack_row[at(k)] < 0) {
                a.add(column);
            }
        }
        std::vector<Row> dense;
        for (int extra = 0; extra < 3; ++extra) {
            Row column(at(m));
            for (double &v : column) {
                const bool zero = draw.below(4) == 0;
                v = zero ? 0.0 : noise();
            }
            dense.push_back(column);
            a.add(column);
        }
        a.m = m;
        const Index n = a.cols();
        for (Index k = 0; k < m; ++k) {
            if (basis.slack_row[at(k)] >= 0) {
                labels[at(k)] = n + basis.slack_row[at(k)];
            }
        }

        // The exact gradient and the stored one, e_g apart at most.
        const bool exact_gradient = draw.below(2) == 0;
        const double size = std::ldexp(1.0, -static_cast<int>(draw.below(50)));
        Row gradient(at(n + m));
        Row stored(at(n + m));
        Row gradient_error(at(n + m));
        for (std::size_t l = 0; l < gradient.size(); ++l) {
            const bool slack = l >= at(n);
            gradient[l] = slack && exact_gradient ? 0.0 : noise();
            stored[l] = exact_gradient ? gradient[l] : gradient[l] + size * noise();
            gradient_error[l] = exact_gradient ? 0.0 : std::fabs(stored[l] - gradient[l]) * 1.001;
        }
        Row g_basic(at(m));
        for (Index k = 0; k < m; ++k) {
            g_basic[at(k)] = gradient[at(labels[at(k)])];
        }
        // pi is off by a relative 2^-52 to 1.
        const double off = std::ldexp(1.0, -static_cast<int>(draw.below(53)));
        Row pi(at(m), 0.0);
        for (Index i = 0; i < m; ++i) {
            for (Index k = 0; k < m; ++k) {
                pi[at(i)] += basis.inverse[at(k)][at(i)] * g_basic[at(k)];
            }
            pi[at(i)] *= 1.0 + off * noise();
        }

        const std::span<const double> errors =
            exact_gradient ? std::span<const double>{} : std::span<const double>(gradient_error);
        const double rho = basis_residual_bound(a.view(), labels, stored, errors, pi);
        std::vector<Dyadic> residual;
        for (Index k = 0; k < m; ++k) {
            Dyadic r = dy_neg(decode(g_basic[at(k)]));
            for (Index i = 0; i < m; ++i) {
                r = dy_add(r, dy_mul(decode(basis.b[at(i)][at(k)]), decode(pi[at(i)])));
            }
            residual.push_back(r);
        }
        ASSERT_TRUE(covers(rho, norm2(residual)));
        Row rho_by_label(at(m));
        basis_residual_bounds(a.view(), labels, stored, errors, pi, rho_by_label);
        for (Index k = 0; k < m; ++k) {
            EXPECT_GE(dy_cmp(decode(rho_by_label[at(k)]), dy_abs(residual[at(k)])), 0);
        }

        // 1 / |B^-1|_F, rounded down.
        double sigma = 0.0;
        {
            const FpEnvGuard guard;
            double sum = 0.0;
            for (const Row &r : basis.inverse) {
                for (const double v : r) {
                    sum = add_up(sum, mul_up(v, v));
                }
            }
            sigma = div_dn(1.0, sqrt_up(sum));
        }
        const MultiplierErrorPass pass =
            multiplier_error_pass(rho, norm_bound(pi), sigma, kSure, m);
        ASSERT_TRUE(pass.valid);
        EXPECT_EQ(pass.cls, kSure);

        Row value(at(n + m));
        multipliers(a.view(), stored, pi, value);
        for (Index label = n - 3; label < n + m; ++label) {
            SCOPED_TRACE(label);
            Row column(at(m), 0.0);
            double e = 0.0;
            if (label < n) {
                column = dense[at(label - (n - 3))];
                e = multiplier_error_bound(pass, a.entries(label), norm_bound(a.column(label)),
                                           stored[at(label)], gradient_error[at(label)]);
            } else {
                column[at(label - n)] = -1.0;
                e = exact_gradient ? multiplier_error_bound_slack(pass)
                                   : multiplier_error_bound(pass, 1, 1.0, stored[at(label)],
                                                            gradient_error[at(label)]);
            }
            ASSERT_TRUE(multiplier_bound_defined(e));
            // The bound with a solution of B w = a that is off as pi is.
            Row w(at(m), 0.0);
            for (Index k = 0; k < m; ++k) {
                for (Index i = 0; i < m; ++i) {
                    w[at(k)] += basis.inverse[at(k)][at(i)] * column[at(i)];
                }
                w[at(k)] *= 1.0 + off * noise();
            }
            const double r_w = column_solve_residual_bound(a.view(), labels, label, w);
            std::vector<Dyadic> left;
            for (Index i = 0; i < m; ++i) {
                Dyadic r = decode(column[at(i)]);
                for (Index k = 0; k < m; ++k) {
                    r = dy_sub(r, dy_mul(decode(basis.b[at(i)][at(k)]), decode(w[at(k)])));
                }
                left.push_back(r);
            }
            ASSERT_TRUE(covers(r_w, norm2(left)));
            const double solved = multiplier_error_bound_solved(
                pass, weighted_size_bound(rho_by_label, w), r_w,
                multiplier_rounding_bound(a.view(), label, stored[at(label)],
                                          gradient_error[at(label)], pi));
            ASSERT_TRUE(multiplier_bound_defined(solved));
            sharper += solved < e ? 1 : 0;
            const Dyadic exact = exact_multiplier(basis, g_basic, gradient[at(label)], column);
            const double d = value[at(label)];
            EXPECT_LE(dy_cmp(dy_abs(dy_sub(decode(d), exact)), decode(e)), 0);
            EXPECT_LE(dy_cmp(dy_abs(dy_sub(decode(d), exact)), decode(solved)), 0);
            for (const double sign : {1.0, -1.0}) {
                if (wrong_signed_beyond(sign * d, e)) {
                    ++certified;
                    EXPECT_EQ(dy_sign(exact), sign > 0 ? 1 : -1);
                }
            }
            undecided += std::fabs(d) <= e ? 1 : 0;
        }
    }
    EXPECT_GE(certified, 2000);
    EXPECT_GE(undecided, 500);
    EXPECT_GE(sharper, 1000);
}

// The basis is 3 beside a block of determinant 2^-31, and the label lies in the block, where pi is
// 0. The bound with norms divides the residual of the first column by the sigma of the block.
TEST(MultiplierBound, ASmallSigmaElsewhereDoesNotCountWithTheColumnSolve) {
    Columns a;
    a.add({3.0, 0.0, 0.0});
    a.add({0.0, 0.5, 0.5});
    a.add({0.0, 0.5, 0.5 + 0x1p-30});
    a.add({0.0, 0.5, 0.5});
    const std::vector<Index> basic{0, 1, 2};
    const Row gradient{1.0, 0.0, 0.0, -0x1p-24, 0.0, 0.0, 0.0};
    const Row pi{1.0 / 3.0, 0.0, 0.0};
    const Row w{0.0, 1.0, 0.0};
    Row value(7);
    multipliers(a.view(), gradient, pi, value);
    ASSERT_EQ(value[3], -0x1p-24);
    const MultiplierErrorPass pass = multiplier_error_pass(
        basis_residual_bound(a.view(), basic, gradient, {}, pi), norm_bound(pi), 0x1p-31, kSure, 2);
    EXPECT_FALSE(wrong_signed_beyond(0x1p-24, multiplier_error_bound(pass, 2, 0.75, -0x1p-24, 0)));
    Row rho(3);
    basis_residual_bounds(a.view(), basic, gradient, {}, pi, rho);
    const double solved = multiplier_error_bound_solved(
        pass, weighted_size_bound(rho, w), column_solve_residual_bound(a.view(), basic, 3, w),
        multiplier_rounding_bound(a.view(), 3, -0x1p-24, 0.0, pi));
    EXPECT_LT(solved, 1e-20);
    EXPECT_TRUE(wrong_signed_beyond(0x1p-24, solved));
}

// Each part of that bound: its value where nothing but the direction of rounding is open, and every
// operation rounded up.
TEST(MultiplierBound, ThePartsOfTheBoundWithTheColumnSolve) {
    const MultiplierErrorPass pass = multiplier_error_pass(0.3, 1.0, 0.7, kSure, 3);
    ASSERT_TRUE(pass.valid);
    EXPECT_EQ(multiplier_error_bound_solved({}, 1.0, 1.0, 1.0), kInf);
    for (const double bad : {-1.0, -kEta, kInf, kNaN}) {
        EXPECT_EQ(multiplier_error_bound_solved(pass, bad, 1.0, 1.0), kInf);
        EXPECT_EQ(multiplier_error_bound_solved(pass, 1.0, bad, 1.0), kInf);
        EXPECT_EQ(multiplier_error_bound_solved(pass, 1.0, 1.0, bad), kInf);
    }
    EXPECT_EQ(multiplier_error_bound_solved(pass, kMax, kMax, 0.0), kInf);
    EXPECT_EQ(weighted_size_bound(Row{1.0, kNaN}, Row{1.0, 0.0}), kInf);
    EXPECT_EQ(weighted_size_bound(Row{kMax}, Row{2.0}), kInf);

    Columns a;
    a.add({0.1, 0.7});
    a.add({-0.3, 1.1});
    const std::vector<Index> basic{0, 3};
    const Row gradient{0.1, 0.2, 0.0, 0.0};
    const Row pi{0.3, 0.9};
    const Row w{0.6, -0.4};
    Row rho(2);
    basis_residual_bounds(a.view(), basic, gradient, Row{0.01, 0.0, 0.0, 0.02}, pi, rho);
    Row value(4);
    multipliers(a.view(), gradient, pi, value);
    const double found = weighted_size_bound(rho, w);
    const double rounding = multiplier_rounding_bound(a.view(), 1, 0.2, 0.05, pi);
    const double solved = multiplier_error_bound_solved(pass, 0.1, 0.2, 0.3);
    {
        const FpEnvGuard guard;
        const auto e = [&](double g, double p, double v, double q, double z) {
            return add_up(mul_up(gamma_up(3), add_up(std::fabs(g), add_up(mul_up(p, v), //
                                                                          mul_up(q, z)))),
                          2 * kEta);
        };
        EXPECT_EQ(rho[0], add_up(add_up(std::fabs(value[0]), e(0.1, 0.1, 0.3, 0.7, 0.9)), 0.01));
        EXPECT_EQ(rho[1],
                  add_up(add_up(value[3], add_up(mul_up(gamma_up(2), value[3]), kEta)), 0.02));
        EXPECT_EQ(found, add_up(mul_up(rho[0], 0.6), mul_up(rho[1], 0.4)));
        EXPECT_EQ(rounding, add_up(e(0.2, 0.3, 0.3, 1.1, 0.9), 0.05));
        EXPECT_EQ(solved, add_up(add_up(0.1, mul_up(pass.rho_over_sigma, 0.2)), 0.3));
    }
    // A slack without a gradient is read off pi and not rounded.
    EXPECT_EQ(multiplier_rounding_bound(a.view(), 2, 0.0, 0.0, pi), 0.0);
    EXPECT_GT(multiplier_rounding_bound(a.view(), 2, 0.5, 0.0, pi), 0.0);
    EXPECT_EQ(multiplier_rounding_bound(a.view(), 2, 0.0, 0.0, Row{kNaN, 0.0}), kInf);
    EXPECT_EQ(multiplier_rounding_bound(a.view(), 1, 0.2, kNaN, pi), kInf);
    EXPECT_EQ(column_solve_residual_bound(a.view(), basic, 1, Row{kInf, 0.0}), kInf);

    using Bad = std::invalid_argument;
    const Row one(1);
    Row three(3);
    EXPECT_THROW(basis_residual_bounds(a.view(), basic, gradient, {}, pi, three), Bad);
    EXPECT_THROW((void)weighted_size_bound(rho, one), Bad);
    EXPECT_THROW((void)column_solve_residual_bound(a.view(), basic, 4, w), Bad);
    EXPECT_THROW((void)column_solve_residual_bound(a.view(), basic, 1, one), Bad);
    EXPECT_THROW((void)multiplier_rounding_bound(a.view(), -1, 0.0, 0.0, pi), Bad);
}

// Each operation of the formula is rounded up. All terms of a case are of one size, so that a
// single one rounded to nearest is seen.
TEST(MultiplierBound, EveryOperationIsRoundedUp) {
    Draw draw(7);
    const auto number = [&] {
        const Index v = draw.below(Index{1} << 52);
        return 1.0 + std::ldexp(static_cast<double>(v), -52);
    };
    for (int trial = 0; trial < 2000; ++trial) {
        SCOPED_TRACE(trial);
        const Index r_max = 1 + draw.below(100);
        const double rho = number() * 0x1p-50;
        const double pi = number();
        const double sigma = number();
        const MultiplierErrorPass pass = multiplier_error_pass(rho, pi, sigma, kSure, r_max);
        ASSERT_TRUE(pass.valid);
        const Dyadic s = decode(sigma);
        // Gamma (1 - k u) >= k u
        const Dyadic ku = dy_mul(decode(static_cast<double>(r_max + 1)), decode(kUnitRoundoff));
        EXPECT_GE(dy_cmp(dy_mul(decode(pass.gamma), dy_sub(decode(1.0), ku)), ku), 0);
        EXPECT_GE(dy_cmp(dy_mul(decode(pass.rho_over_sigma), s), decode(rho)), 0);
        const Dyadic gamma_pi = dy_mul(decode(pass.gamma), decode(pi));
        EXPECT_GE(dy_cmp(dy_mul(decode(pass.c), s), dy_add(decode(rho), dy_mul(gamma_pi, s))), 0);
        const double nu = number();
        const double g = -number();
        const double e_g = number() * 0x1p-48;
        const double e = multiplier_error_bound(pass, r_max, nu, g, e_g);
        {
            // The written sequence, bit for bit: what follows a rounded product can hide that it
            // was not rounded up.
            const FpEnvGuard guard;
            EXPECT_EQ(pass.c, add_up(div_up(rho, sigma), mul_up(pass.gamma, pi)));
            EXPECT_EQ(e, add_up(add_up(mul_up(nu, pass.c),
                                       add_up(mul_up(pass.gamma, -g), eta_times(r_max))),
                                e_g));
        }
        const Dyadic rounding = dy_mul(decode(pass.gamma), decode(-g));
        const Dyadic exact =
            dy_add(dy_add(dy_mul(decode(nu), decode(pass.c)), rounding), decode(e_g));
        EXPECT_GE(dy_cmp(decode(e), exact), 0);
        EXPECT_LE(dy_cmp(decode(e), dy_mul(exact, decode(1.0 + 0x1p-48))), 0);

        const std::vector<double> v{number(), -number(), number()};
        const double norm = norm_bound(v);
        const Dyadic square = sum_squares_exact(v);
        EXPECT_TRUE(covers(norm, square));
        EXPECT_FALSE(covers(norm * (1.0 - 0x1p-46), square));
    }
}

// The same for the bound with a column solve.
TEST(MultiplierBound, EveryOperationOfTheSolvedBoundIsRoundedUp) {
    Draw draw(8);
    const auto number = [&] {
        const Index v = draw.below(Index{1} << 52);
        return 1.0 + std::ldexp(static_cast<double>(v), -52);
    };
    for (int trial = 0; trial < 200; ++trial) {
        SCOPED_TRACE(trial);
        const MultiplierErrorPass pass =
            multiplier_error_pass(number(), number(), number(), kSure, 3);
        ASSERT_TRUE(pass.valid);
        const double rho_w = number();
        const double r_w = number();
        const double rounding = number();
        const double e = multiplier_error_bound_solved(pass, rho_w, r_w, rounding);
        const FpEnvGuard guard;
        EXPECT_EQ(e, add_up(add_up(rho_w, mul_up(pass.rho_over_sigma, r_w)), rounding));
    }
}

// The numbers of a pass that is not valid are not read, also if they are finite.
TEST(MultiplierBound, AWithdrawnPassBoundsNoSolvedColumn) {
    MultiplierErrorPass pass = multiplier_error_pass(1.0, 1.0, 1.0, kSure, 3);
    ASSERT_TRUE(std::isfinite(multiplier_error_bound_solved(pass, 1.0, 1.0, 1.0)));
    pass.valid = false;
    EXPECT_EQ(multiplier_error_bound_solved(pass, 1.0, 1.0, 1.0), kInf);
}

// Row 0 is -1 - 2^-53 - ... - 2^-53. Each difference is a tie that goes back to -1: the errors all
// have one sign, and their sum is the number of products times half a unit.
TEST(MultiplierBound, EveryProductOfAColumnSolveCounts) {
    constexpr Index m = 64;
    Columns a;
    std::vector<Index> basic;
    for (Index k = 0; k < m; ++k) {
        std::vector<double> column(at(m), 0.0);
        column[0] = 1.0;
        a.add(column);
        basic.push_back(k);
    }
    std::vector<double> last(at(m), 0.0);
    last[0] = -1.0;
    a.add(last);
    const double exact = 1.0 + static_cast<double>(m) * 0x1p-53;
    const double bound = column_solve_residual_bound(a.view(), basic, m, Row(at(m), 0x1p-53));
    EXPECT_GE(bound, exact);
    EXPECT_LE(bound, exact + 0x1p-44);
}

TEST(MultiplierBound, TheResidualsDoNotDependOnTheCallersRounding) {
    Columns a;
    a.add({0.7, 0.1});
    a.add({-0.3, 1.1});
    const Row gradient{0.1, 0.2, 0.0, 0.3};
    const Row error{0.01, 0.02, 0.0, 0.03};
    const Row pi{0.3, 0.9};
    const std::vector<Index> basic{0, 3};
    Row expected(2);
    basis_residual_bounds(a.view(), basic, gradient, error, pi, expected);
    const int before = std::fegetround();
    for (const int mode : {FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO}) {
        SCOPED_TRACE(mode);
        Row found(2);
        std::fesetround(mode);
        basis_residual_bounds(a.view(), basic, gradient, error, pi, found);
        std::fesetround(before);
        EXPECT_EQ(found, expected);
    }
}

// Each product of a subnormal multiplier can be off by half the smallest subnormal number, which no
// relative term covers. B = I, rho = 0, 100 products of 0.51 eta and 50 of -1.49 eta.
TEST(MultiplierBound, TheRoundingOfSubnormalProductsCounts) {
    Columns a;
    Row column(150, 0.51);
    std::fill(column.begin() + 100, column.end(), -1.49);
    a.add(column);
    const Row pi(150, kEta);
    Row value(151);
    multipliers(a.view(), Row(151, 0.0), pi, value);
    EXPECT_EQ(value[0], -50 * kEta);
    Dyadic exact = dy_zero();
    for (const double v : column) {
        exact = dy_sub(exact, dy_mul(decode(v), decode(kEta)));
    }
    ASSERT_EQ(dy_sign(exact), 1);
    // 13 eta >= |pi| = sqrt(150) eta.
    const MultiplierErrorPass pass = multiplier_error_pass(0.0, 13 * kEta, 1.0, kSure, 150);
    const double e = multiplier_error_bound(pass, 150, norm_bound(column), 0.0, 0.0);
    ASSERT_TRUE(multiplier_bound_defined(e));
    EXPECT_LE(dy_cmp(dy_abs(dy_sub(decode(value[0]), exact)), decode(e)), 0);
    EXPECT_FALSE(wrong_signed_beyond(-value[0], e));
}

// Not a failure: with an estimate above sigma_min(B) in place of a lower bound, a false sign is
// possible. With a lower bound nothing is certified here.
TEST(MultiplierBound, AnEstimateOfSigmaCanCertifyAFalseSign) {
    const double t = 0x1p-33;
    Columns a;
    a.add({0.5, 0.0});
    a.add({-0.5, 0.5});
    a.add({0.25, 0.5 - 0x1p-36});
    const Row gradient{0.0, 1.0, 1.0, 0.0, 0.0};
    const std::vector<Index> basic{0, 1};
    const Row pi{6 * t, 2 + 10 * t};
    const Basis basis{{{0.5, -0.5}, {0.0, 0.5}}, {{2.0, 2.0}, {0.0, 2.0}}, {-1, -1}};
    EXPECT_EQ(dy_sign(exact_multiplier(basis, {0.0, 1.0}, 1.0, {0.25, 0.5 - 0x1p-36})), 1);
    Row value(5);
    multipliers(a.view(), gradient, pi, value);
    const double rho = basis_residual_bound(a.view(), basic, gradient, {}, pi);
    const auto certified = [&](double sigma, EvidenceClass cls) {
        const MultiplierErrorPass pass = multiplier_error_pass(rho, norm_bound(pi), sigma, cls, 2);
        EXPECT_EQ(pass.cls, cls);
        const double e = multiplier_error_bound(pass, 2, norm_bound(a.column(2)), 1.0, 0.0);
        EXPECT_TRUE(multiplier_bound_defined(e));
        return wrong_signed_beyond(-value[2], e);
    };
    EXPECT_TRUE(certified(0.5 / std::sqrt(2.0), EvidenceClass::kIndicated));
    EXPECT_FALSE(certified(0.309, kSure));
}

TEST(MultiplierBound, UndefinedIsInfiniteAndCertifiesNothing) {
    const auto undefined = [](const MultiplierErrorPass &pass) {
        EXPECT_FALSE(pass.valid);
        EXPECT_EQ(multiplier_error_bound(pass, 1, 1.0, 1.0, 0.0), kInf);
        EXPECT_EQ(multiplier_error_bound_slack(pass), kInf);
    };
    const Index most = (Index{1} << 26) - 1;
    undefined({});
    MultiplierErrorPass withdrawn = multiplier_error_pass(1.0, 1.0, 1.0, kSure, 3);
    withdrawn.valid = false;
    undefined(withdrawn);
    for (const double sigma : {0.0, -0.0, -1.0, kInf, kNaN, -kInf}) {
        undefined(multiplier_error_pass(1.0, 1.0, sigma, kSure, 3));
    }
    for (const double bad : {-1.0, -kEta, kInf, kNaN}) {
        undefined(multiplier_error_pass(bad, 1.0, 1.0, kSure, 3));
        undefined(multiplier_error_pass(1.0, bad, 1.0, kSure, 3));
    }
    undefined(multiplier_error_pass(1.0, 1.0, 1.0, kSure, -1));
    undefined(multiplier_error_pass(1.0, 1.0, 1.0, kSure, most + 1));
    undefined(multiplier_error_pass(1.0, 1.0, 1.0, kSure, std::numeric_limits<Index>::max()));
    undefined(multiplier_error_pass(kMax, 1.0, 0.5, kSure, 3)); // overflows
    EXPECT_TRUE(multiplier_error_pass(1.0, 1.0, 1.0, kSure, most).valid);

    const MultiplierErrorPass pass = multiplier_error_pass(1.0, 1.0, 1.0, kSure, 3);
    ASSERT_TRUE(pass.valid);
    EXPECT_LT(multiplier_error_bound(pass, 0, 0.0, 0.0, 0.0), 0x1p-1000); // an empty column
    EXPECT_TRUE(multiplier_bound_defined(multiplier_error_bound(pass, 3, 1.0, 1.0, 1.0)));
    EXPECT_EQ(multiplier_error_bound(pass, -1, 1.0, 1.0, 1.0), kInf);
    EXPECT_EQ(multiplier_error_bound(pass, 4, 1.0, 1.0, 1.0), kInf);
    for (const double bad : {-1.0, -kEta, kInf, kNaN}) {
        EXPECT_EQ(multiplier_error_bound(pass, 3, bad, 1.0, 1.0), kInf);
        EXPECT_EQ(multiplier_error_bound(pass, 3, 1.0, 1.0, bad), kInf);
    }
    EXPECT_EQ(multiplier_error_bound(pass, 3, 1.0, kNaN, 1.0), kInf);
    EXPECT_EQ(multiplier_error_bound(pass, 3, 1.0, -kInf, 1.0), kInf);
    EXPECT_EQ(multiplier_error_bound(pass, 3, kMax, 1.0, 1.0), kInf); // overflows

    EXPECT_FALSE(multiplier_bound_defined(kInf));
    EXPECT_FALSE(multiplier_bound_defined(kNaN));
    EXPECT_FALSE(wrong_signed_beyond(1.0, kInf));
    EXPECT_FALSE(wrong_signed_beyond(kInf, 1.0));
    EXPECT_FALSE(wrong_signed_beyond(kNaN, 1.0));
    EXPECT_FALSE(wrong_signed_beyond(1.0, kNaN));
    EXPECT_FALSE(wrong_signed_beyond(1.0, 1.0));
    EXPECT_TRUE(wrong_signed_beyond(1.0 + 0x1p-52, 1.0));

    EXPECT_EQ(norm_bound(Row{1.0, kNaN}), kInf);
    EXPECT_EQ(norm_bound(Row{kInf}), kInf);
    EXPECT_EQ(norm_bound(Row{kMax, kMax}), kInf); // the norm itself overflows
}

// So have the norms that are summed inside the loop over the basic columns and over the rows.
TEST(MultiplierBound, TheResidualsHaveTheRangeOfTheirEntries) {
    // B = I, one more column; the first basic label is that column.
    const std::vector<Index> start{0, 2};
    const std::vector<Index> row{0, 1};
    for (const double unit : {0x1p1000, 0x1p-900}) {
        const Row value{1.0, 0.0};
        const SparseColumns a{2, start, row, value};
        const std::vector<Index> basic{0, 2};
        const Row none(2, 0.0);
        const Row gradient{3 * unit, 0.0, 4 * unit};
        const double residual = basis_residual_bound(a, basic, gradient, {}, none);
        EXPECT_GE(residual, 5 * unit);
        EXPECT_LE(residual, 5 * unit * (1.0 + 0x1p-48));
        // The errors of the gradient alone.
        const double error = basis_residual_bound(a, basic, Row(3, 0.0), gradient, none);
        EXPECT_GE(error, 5 * unit);
        EXPECT_LE(error, 5 * unit * (1.0 + 0x1p-48));
        // a_l = unit (3, 4), and w = 0 solves nothing.
        const Row large{3 * unit, 4 * unit};
        const std::vector<Index> slacks{1, 2};
        const double solve = column_solve_residual_bound({2, start, row, large}, slacks, 0, none);
        EXPECT_GE(solve, 5 * unit);
        EXPECT_LE(solve, 5 * unit * (1.0 + 0x1p-48));
    }
}

TEST(MultiplierBound, AProblemWithoutRows) {
    const std::vector<Index> start{0, 0, 0};
    const SparseColumns none{0, start, {}, {}};
    const Row gradient{-1.0, 2.0};
    Row value(2);
    multipliers(none, gradient, {}, value);
    EXPECT_EQ(value, gradient);
    EXPECT_EQ(basis_residual_bound(none, {}, gradient, {}, {}), 0.0);
    EXPECT_EQ(norm_bound({}), 0.0);
    const MultiplierErrorPass pass = multiplier_error_pass_without_rows();
    EXPECT_TRUE(pass.valid);
    EXPECT_EQ(pass.c, 0.0);
    const double e = multiplier_error_bound(pass, 0, 0.0, -1.0, 0x1p-20);
    EXPECT_GE(e, 0x1p-20);
    EXPECT_LE(e, 0x1p-20 * (1.0 + 0x1p-40));
    EXPECT_TRUE(wrong_signed_beyond(1.0, e));
}

TEST(MultiplierBound, RefusesInconsistentSizes) {
    Columns a;
    a.add({1.0, 2.0});
    a.add({3.0, 4.0});
    const Row four(4, 1.0);
    const Row three(3, 1.0);
    const Row two(2, 1.0);
    Row value(4);
    Row wrong(3);
    using Bad = std::invalid_argument;
    EXPECT_THROW(multipliers(a.view(), three, two, value), Bad);
    EXPECT_THROW(multipliers(a.view(), four, three, value), Bad);
    EXPECT_THROW(multipliers(a.view(), four, two, wrong), Bad);
    EXPECT_THROW(multipliers(SparseColumns{2, {}, {}, {}}, four, two, value), Bad);
    const std::vector<Index> basic{0, 3};
    EXPECT_GT(basis_residual_bound(a.view(), basic, four, four, two), 0.0);
    const std::vector<Index> outside{0, 4};
    const std::vector<Index> one{0};
    EXPECT_THROW((void)basis_residual_bound(a.view(), outside, four, {}, two), Bad);
    EXPECT_THROW((void)basis_residual_bound(a.view(), one, four, {}, two), Bad);
    EXPECT_THROW((void)basis_residual_bound(a.view(), basic, four, three, two), Bad);
    // An error of the gradient that is no bound leaves the residual without one.
    EXPECT_EQ(basis_residual_bound(a.view(), basic, four, Row{-1.0, 0.0, 0.0, 0.0}, two), kInf);
    EXPECT_EQ(basis_residual_bound(a.view(), basic, four, Row{0.0, 0.0, 0.0, kNaN}, two), kInf);
}

// The norms of columns given by their entries; the rows are of no interest.
Row norms(const std::vector<Row> &columns) {
    std::vector<Index> start{0};
    std::vector<Index> row;
    Row value;
    std::size_t rows = 0;
    for (const Row &c : columns) {
        for (std::size_t i = 0; i < c.size(); ++i) {
            row.push_back(static_cast<Index>(i));
            value.push_back(c[i]);
        }
        rows = std::max(rows, c.size());
        start.push_back(static_cast<Index>(row.size()));
    }
    Row out(columns.size());
    column_norm_bounds({static_cast<Index>(rows), start, row, value}, out);
    return out;
}
double norm(const Row &column) { return norms({column})[0]; }

bool covers(double bound, const Row &column) { return covers(bound, sum_squares_exact(column)); }

// Neither a square nor the sum of the squares has to be a double, whatever the order.
TEST(MultiplierBound, ANormHasTheRangeOfItsEntries) {
    for (const int k : {1000, 0, -500, -1070}) {
        const double unit = std::ldexp(1.0, k);
        for (const Row &v : {Row{3 * unit, 4 * unit}, Row{-4 * unit, 3 * unit}}) {
            const double found = norm_bound(v);
            EXPECT_GE(found, 5 * unit);
            EXPECT_LE(found, k == -1070 ? 5 * unit + 3 * kEta : 5 * unit * (1.0 + 0x1p-49));
            EXPECT_TRUE(covers(found, v));
        }
    }
    {
        // Bit for bit, the smaller one first and last: what follows can hide a rounding to nearest.
        const FpEnvGuard guard;
        for (int a = 0; a < 16; ++a) {
            for (int b = 0; b < 16; ++b) {
                const double x = 1.05 + a / 17.0;
                const double y = 1.03 + b / 17.0; // the larger entry is 2 y
                const double w = succ(x);
                const double z = succ(x / 2);
                const double v = succ(y);
                EXPECT_EQ(
                    norm_bound(Row{x, 2 * y}),
                    succ(2 * sqrt_up(add_up(succ(add_up(0.0, mul_up(w, w)) / 4), mul_up(v, v)))));
                EXPECT_EQ(norm_bound(Row{2 * y, x}),
                          succ(2 * sqrt_up(add_up(add_up(0.0, mul_up(v, v)), mul_up(z, z)))));
            }
        }
    }
    Row many(1001, 0x1p-27);
    many[0] = 1.0;
    EXPECT_TRUE(covers(norm_bound(many), many));
    EXPECT_GT(norm_bound(Row{0x1p1000, kEta}), 0x1p1000);
    EXPECT_GT(norm_bound(Row{kEta, 0x1p1000}), 0x1p1000);
    EXPECT_EQ(norm_bound(Row{}), 0.0);
    EXPECT_EQ(norm_bound(Row{0.0, -0.0}), 0.0);

    Draw draw(8);
    for (int trial = 0; trial < 2000; ++trial) {
        SCOPED_TRACE(trial);
        Row v;
        for (Index i = 1 + draw.below(6); i > 0; --i) {
            const double mantissa = static_cast<double>(draw.below(Index{1} << 52));
            v.push_back(std::ldexp(1.0 + std::ldexp(mantissa, -52),
                                   static_cast<int>(draw.below(801)) - 400) *
                        (draw.below(2) == 0 ? 1.0 : -1.0));
        }
        const double found = norm_bound(v);
        EXPECT_TRUE(covers(found, v));
        EXPECT_FALSE(covers(found * (1.0 - 0x1p-48), v));
    }
}

TEST(ColumnNormBound, ANormIsAnUpperBoundAtEverySize) {
    Draw draw(5);
    for (int trial = 0; trial < 2000; ++trial) {
        SCOPED_TRACE(trial);
        const Index n = 1 + draw.below(6);
        const Index shift = draw.below(1900);
        Row column;
        for (Index i = 0; i < n; ++i) {
            const Index mantissa = draw.below(Index{1} << 52);
            const Index spread = draw.below(40);
            const Index negative = draw.below(2);
            const double v = std::ldexp(1.0 + std::ldexp(static_cast<double>(mantissa), -52),
                                        static_cast<int>(shift - spread) - 950);
            column.push_back(negative == 1 ? -v : v);
        }
        const double found = norm(column);
        EXPECT_TRUE(covers(found, column));
        if (shift >= 100) { // no subnormal entry: a few units in the last place for each entry
            EXPECT_FALSE(covers(found * (1.0 - 0x1p-48), column));
        }
        // A common power of two comes out exactly.
        Row scaled = column;
        for (double &v : scaled) {
            v = std::ldexp(v, 7);
        }
        if (shift >= 100) {
            EXPECT_EQ(norm(scaled), std::ldexp(found, 7));
        }
    }
}

// Bit for bit, on the magnitudes. What follows a rounded operation can hide that it was not
// rounded up.
TEST(ColumnNormBound, EveryOperationOfANormIsRoundedUp) {
    const FpEnvGuard guard;
    for (const double x : {1.1, 1.3, 1.7}) {
        for (const double y : {0.3, 0.7, 0.9}) {
            const double w = succ(x);
            const double z = succ(y);
            const double expected = succ(sqrt_up(add_up(add_up(0.0, mul_up(w, w)), mul_up(z, z))));
            EXPECT_EQ(norm({x, y}), expected);
            EXPECT_EQ(norm({-x, y}), expected);
            EXPECT_EQ(norm({x, -y}), expected);
        }
    }
    // Rounded to nearest, a thousand squares would not change the sum.
    Row many(1001, 0x1p-27);
    many[0] = 1.0;
    EXPECT_TRUE(covers(norm(many), many));
    EXPECT_TRUE(covers(norm({kEta, kEta}), {kEta, kEta}));
}

TEST(ColumnNormBound, NormsAtTheEndsOfTheRange) {
    // The squares, and the power of two that would scale the column, leave the range.
    for (const Row &column :
         {Row{3 * 0x1p-1070, 4 * 0x1p-1070}, Row{kEta}, Row{0x1p-540, 0x1p-560},
          Row{3 * 0x1p1000, 4 * 0x1p1000}, Row{1.0, kEta}, Row{kMax / 4, kEta}}) {
        const double found = norm(column);
        EXPECT_TRUE(std::isfinite(found));
        EXPECT_GT(found, 0.0);
        EXPECT_TRUE(covers(found, column));
    }
    EXPECT_LE(norm({3 * 0x1p-1070, 4 * 0x1p-1070}), 5 * 0x1p-1070 + 2 * kEta);
    EXPECT_EQ(norm({}), 0.0);
    EXPECT_EQ(norm({0.0, -0.0}), 0.0);
    EXPECT_EQ(norm({kMax}), kInf); // it overflows as it is rounded up
    EXPECT_EQ(norm({kInf}), kInf);
    EXPECT_EQ(norm({1.0, std::numeric_limits<double>::quiet_NaN()}), kInf);
}

TEST(ColumnNormBound, RefusesInconsistentSizes) {
    const std::vector<Index> start{0, 1};
    const std::vector<Index> row{0};
    const Row value{1.0};
    Row two(2);
    Row one(1);
    using Bad = std::invalid_argument;
    EXPECT_THROW(column_norm_bounds({1, start, row, value}, two), Bad);
    EXPECT_THROW(column_norm_bounds({1, {}, row, value}, one), Bad);
    EXPECT_THROW(column_norm_bounds({1, start, row, {}}, one), Bad);
}

// The multiplier of a slack without a gradient is read off pi. Its only error is that of the
// gradient, and without a bound of that there is none for the multiplier.
TEST(MultiplierBound, ASlackWhoseGradientHasNoErrorBoundHasNone) {
    Columns a;
    a.add({1.0, 2.0});
    const Row pi{0.3, 0.7};
    EXPECT_EQ(multiplier_rounding_bound(a.view(), 1, 0.0, 0.25, pi), 0.25);
    for (const double error : {kNaN, kInf, -0.25}) {
        EXPECT_EQ(multiplier_rounding_bound(a.view(), 1, 0.0, error, pi), kInf);
    }
}

#if defined(__x86_64__) || defined(_M_X64) || defined(__aarch64__)
// The same bits for a caller that flushes subnormals or rounds upward.
TEST(MultiplierBound, DoesNotDependOnTheCallersMode) {
    Columns a;
    a.add({0.7, 0x1p-1060});
    a.add({-0.3, 1.1});
    const Row gradient{0.1, 0x1.8p-1070, 0.0, 0.0};
    const Row pi{0.3, 0x1.234p-1040};
    const std::vector<Index> basic{0, 3};
    // Constants: a product formed in run() may be formed in the caller's mode, which flushes it.
    constexpr double kTwoEta = 2 * kEta;
    constexpr double kThreeEta = 3 * kEta;
    constexpr double kLeg3 = 3 * 0x1p-1070;
    constexpr double kLeg4 = 4 * 0x1p-1070;
    const auto run = [&] {
        Row out(4);
        multipliers(a.view(), gradient, pi, out);
        const double rho = basis_residual_bound(a.view(), basic, gradient, gradient, pi);
        Row by_label(2);
        basis_residual_bounds(a.view(), basic, gradient, gradient, pi, by_label);
        out.insert(out.end(), by_label.begin(), by_label.end());
        const double norm = norm_bound(pi);
        out.push_back(norms({{kLeg3, kLeg4}})[0]);
        const MultiplierErrorPass pass = multiplier_error_pass(rho, norm, 0.7, kSure, 2);
        out.insert(out.end(), {rho, norm, pass.c, pass.gamma,
                               multiplier_error_bound(pass, 2, 1.3, 0.1, kThreeEta),
                               multiplier_error_bound(pass, 2, 0.0, 0.0, kThreeEta),
                               weighted_size_bound(Row{0x1.8p-1070, 1.0}, Row{0.7, 0x1.8p-1070}),
                               column_solve_residual_bound(a.view(), basic, 1, pi),
                               multiplier_rounding_bound(a.view(), 1, 0x1.8p-1070, 0.0, pi),
                               multiplier_error_bound_solved(pass, kThreeEta, 0.1, kThreeEta),
                               wrong_signed_beyond(kTwoEta, kEta) ? 1.0 : 0.0});
        std::vector<std::uint64_t> bits;
        for (const double v : out) {
            bits.push_back(std::bit_cast<std::uint64_t>(v));
        }
        return bits;
    };
    const auto expected = run();
    EXPECT_EQ(std::bit_cast<double>(expected.back()), 1.0);
    const unsigned before = _mm_getcsr();
    for (const unsigned mode : {0x8040U, 0x4000U}) { // flush both ways; round upward
        _mm_setcsr(before | mode);
        const auto found = run();
        _mm_setcsr(before);
        EXPECT_EQ(found, expected);
    }
}

// A strict function called directly, not within a solve: a caller that traps exceptions gets the
// same values and no signal, and keeps its traps. The calls are inexact, overflow, underflow and
// compare a NaN.
TEST(MultiplierBound, ACallerThatTrapsGetsNoSignal) {
    constexpr unsigned flags = 0x003FU;
    constexpr unsigned masks = 0x1F80U;
    Columns a;
    a.add({1.0, 2.0});
    const Row third{0.1, 0.2};
    const Row huge{kMax, kMax};
    const Row tiny{kEta, 0x1.8p-1070};
    const Row pi{0.3, 0.7};
    std::array<double, 4> expected{};
    std::array<double, 4> found{};
    const auto run = [&](std::array<double, 4> &out) {
        out[0] = weighted_size_bound(third, pi);
        out[1] = weighted_size_bound(huge, huge);
        out[2] = weighted_size_bound(tiny, pi);
        out[3] = multiplier_rounding_bound(a.view(), 1, 0.0, kNaN, pi);
    };
    run(expected);
    EXPECT_GT(expected[0], 0.0);
    EXPECT_EQ(expected[1], kInf);
    EXPECT_GT(expected[2], 0.0);
    EXPECT_EQ(expected[3], kInf);
    const unsigned before = _mm_getcsr();
    // Invalid, overflow, underflow, inexact, and all of them with the other two.
    for (const unsigned enabled : {0x0080U, 0x0400U, 0x0800U, 0x1000U, masks}) {
        const unsigned trapping = before & ~enabled & ~flags;
        found = {};
        _mm_setcsr(trapping);
        run(found);
        const unsigned after = _mm_getcsr();
        _mm_setcsr(before);
        EXPECT_EQ(after & ~flags, trapping);
        EXPECT_EQ(found, expected);
    }
}
#endif

} // namespace
