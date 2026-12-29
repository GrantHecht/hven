// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The certified bounds of a sparse basis: every bound is compared with exact arithmetic, for good
// approximate solutions and for bad ones.
//
// Some guards cannot be tested alone, because another one refuses the same input:
//   - numerator > 0: a numerator <= 0 over a positive divisor gives sigma_lo <= 0, which is refused
//     below;
//   - a finite sigma_lo > 0: past the guard above the numerator is at least pred(2^-53) and at most
//     1, and the divisor, the root of a positive finite number, is between 2^-537 and 2^513, so the
//     quotient is positive and finite. From phi the quotient is 1 / sqrt_up(phi): the same for a
//     finite phi > 0, and any other phi is refused on its own. Without BOTH guards a residual of 1
//     or more would pass, because the square of a negative sigma_lo is positive;
//   - a finite row z: a non-finite entry makes the bound of |z|^2 non-finite, which refuses the row
//     before the sums have changed;
//   - a finite matrix: every stored entry enters every row's error bound (infinity times a zero of
//     z is NaN), so the first row is refused.

#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/basis_certificate.h>
#include <hven/detail/qp/kernel/fp_outward.h>

#include "qp/support/basis_test_support.h"

#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#elif defined(__aarch64__)
#include "qp/support/fp_control_aarch64.h"
#endif

namespace {

using namespace hven::detail::cert;
using hven::basis_test::Draw;
using hven::basis_test::sigma_min_at_least;

constexpr double kInf = std::numeric_limits<double>::infinity();
using Row = std::vector<double>;
using Rows = std::vector<Row>;

std::size_t at(Index i) { return static_cast<std::size_t>(i); }

struct Sparse {
    Index k = 0;
    std::vector<Index> start{0};
    std::vector<Index> row;
    std::vector<double> value;
    explicit Sparse(const Rows &rows) : k(static_cast<Index>(rows.size())) {
        for (Index j = 0; j < k; ++j) {
            for (Index i = 0; i < k; ++i) {
                if (rows[at(i)][at(j)] != 0.0) {
                    row.push_back(i);
                    value.push_back(rows[at(i)][at(j)]);
                }
            }
            start.push_back(static_cast<Index>(row.size()));
        }
    }
    [[nodiscard]] SparseColumns view() const { return {k, start, row, value}; }
};

std::vector<double> column_major(const Rows &rows) {
    std::vector<double> out;
    for (std::size_t j = 0; j < rows.size(); ++j) {
        for (const Row &r : rows) {
            out.push_back(r[j]);
        }
    }
    return out;
}

// An integer matrix with an integer inverse: row operations on the identity.
struct Unimodular {
    Rows b;
    Rows inverse;
};
Unimodular unimodular(Draw &draw, Index k, Index operations) {
    Unimodular u{Rows(at(k), Row(at(k), 0.0)), Rows(at(k), Row(at(k), 0.0))};
    for (Index i = 0; i < k; ++i) {
        u.b[at(i)][at(i)] = 1.0;
        u.inverse[at(i)][at(i)] = 1.0;
    }
    for (Index t = 0; k > 1 && t < operations; ++t) {
        const Index i = draw.below(k);
        const Index step = draw.below(k - 1);
        const Index j = (i + 1 + step) % k;
        const Index c = draw.below(5);
        const auto f = static_cast<double>(c - 2);
        for (Index l = 0; l < k; ++l) {
            u.b[at(i)][at(l)] += f * u.b[at(j)][at(l)];
            u.inverse[at(l)][at(j)] -= f * u.inverse[at(l)][at(i)];
        }
    }
    return u;
}

double sum_of_squares(const Rows &rows) {
    double s = 0.0;
    for (const Row &r : rows) {
        for (const double v : r) {
            s += v * v;
        }
    }
    return s;
}

TEST(BasisCertificate, BoundsHoldForAnyRowsAndAreTightForGoodOnes) {
    Draw draw(4711);
    Index defined = 0;
    Index refused = 0;
    InverseRows restarted; // for all trials: each reading is that of a new object
    for (int trial = 0; trial < 400; ++trial) {
        SCOPED_TRACE(trial);
        const Index k = 1 + draw.below(8);
        const Index operations = draw.below(3 * k + 1);
        const Unimodular u = unimodular(draw, k, operations);
        const Sparse b(u.b);
        // The rows are off by a relative 2^-50 up to about 2^2.
        const Index bits = draw.below(53);
        double size = 0x1p2;
        for (Index t = 0; t < bits; ++t) {
            size *= 0.5;
        }
        InverseRows reading(b.view());
        restarted.restart(b.view());
        EXPECT_EQ(reading.sigma_up(), kInf);
        EXPECT_EQ(restarted.sigma_up(), kInf);
        EXPECT_FALSE(restarted.finish().defined);
        Rows z = u.inverse;
        for (Row &r : z) {
            for (double &v : r) {
                const Index roll = draw.below(5);
                v += size * static_cast<double>(roll - 2) * (v == 0.0 ? 1.0 : v);
            }
            ASSERT_TRUE(reading.add_row(r));
            ASSERT_TRUE(restarted.add_row(r));
            ASSERT_EQ(reading.sigma_up(), restarted.sigma_up());
        }
        const std::vector<double> dense = column_major(u.b);
        const InverseBound bound = reading.finish();
        const InverseBound same = restarted.finish();
        EXPECT_EQ(bound.defined, same.defined);
        EXPECT_EQ(bound.sigma_lo, same.sigma_lo);
        EXPECT_EQ(bound.phi_hi, same.phi_hi);
        // sigma_min <= sigma_up, whatever the rows were.
        EXPECT_FALSE(sigma_min_at_least(dense, k, reading.sigma_up() * (1.0 + 0x1p-50)));
        if (!bound.defined) {
            ++refused;
            continue;
        }
        ++defined;
        EXPECT_GT(bound.sigma_lo, 0.0);
        EXPECT_TRUE(sigma_min_at_least(dense, k, bound.sigma_lo));
        const double inverse2 = sum_of_squares(u.inverse); // exact: integers
        EXPECT_GE(bound.phi_hi, inverse2);
        if (bits >= 30) {
            EXPECT_GE(bound.sigma_lo * std::sqrt(inverse2), 0.999);
            EXPECT_LE(bound.phi_hi, 1.01 * inverse2);
        }
    }
    EXPECT_GE(defined, 150);
    EXPECT_GE(refused, 20);
}

TEST(BasisCertificate, TheBasisBoundCoversTheSlackRows) {
    Draw draw(99);
    for (int trial = 0; trial < 200; ++trial) {
        SCOPED_TRACE(trial);
        const Index k = 1 + draw.below(5);
        const Index s = 1 + draw.below(4);
        const Unimodular u = unimodular(draw, k, 2 * k);
        const Sparse b(u.b);
        InverseRows rows(b.view());
        for (const Row &r : u.inverse) {
            ASSERT_TRUE(rows.add_row(r));
        }
        const InverseBound nucleus = rows.finish();
        ASSERT_TRUE(nucleus.defined);
        // The basis [[B11, 0], [B21, -I]] and its inverse [[X, 0], [B21 X, -I]].
        Rows all(at(k + s), Row(at(k + s), 0.0));
        std::vector<double> coupling;
        for (Index i = 0; i < k; ++i) {
            for (Index j = 0; j < k; ++j) {
                all[at(i)][at(j)] = u.b[at(i)][at(j)];
            }
        }
        double inverse2 = sum_of_squares(u.inverse) + static_cast<double>(s);
        for (Index i = 0; i < s; ++i) {
            all[at(k + i)][at(k + i)] = -1.0;
            for (Index j = 0; j < k; ++j) {
                const Index entry = draw.below(9);
                all[at(k + i)][at(j)] = static_cast<double>(4 * (entry - 4));
                coupling.push_back(all[at(k + i)][at(j)]);
            }
            for (Index j = 0; j < k; ++j) {
                double v = 0.0;
                for (Index l = 0; l < k; ++l) {
                    v += all[at(k + i)][at(l)] * u.inverse[at(l)][at(j)];
                }
                inverse2 += v * v;
            }
        }
        const InverseBound bound = basis_bound(nucleus, k, coupling, s);
        ASSERT_TRUE(bound.defined);
        EXPECT_GE(bound.phi_hi, inverse2);
        EXPECT_TRUE(sigma_min_at_least(column_major(all), k + s, bound.sigma_lo));
    }
    // Hand checks: |B21| = 3, so (1 + 9) * 1 + 2; no slack: the nucleus's; no nucleus: -I.
    const InverseBound one{true, 1.0, 1.0};
    const InverseBound twelve = basis_bound(one, 1, std::vector<double>{3.0, 0.0}, 2);
    EXPECT_GE(twelve.phi_hi, 12.0);
    EXPECT_LE(twelve.phi_hi, 12.0 + 1e-12);
    EXPECT_EQ(twelve.sigma_lo, div_dn(1.0, sqrt_up(twelve.phi_hi)));
    EXPECT_EQ(basis_bound({true, 0.5, 7.0}, 3, {}, 0).phi_hi, 7.0);
    EXPECT_EQ(basis_bound({}, 0, {}, 4).sigma_lo, 1.0);
    EXPECT_EQ(basis_bound({}, 0, {}, 4).phi_hi, 4.0);
}

TEST(BasisCertificate, TheReadingIsTheWrittenSequence) {
    // B = [[2, -3], [4, 5]]; the rows are its inverse's up to a few units in the last place.
    const Sparse b({{2.0, -3.0}, {4.0, 5.0}});
    const Rows z{{5.0 / 22.0, 3.0 / 22.0 + 0x1p-40}, {-4.0 / 22.0, 2.0 / 22.0}};
    InverseRows reading(b.view());
    double residual = 0.0;
    double inverse = 0.0;
    double upper = kInf;
    for (std::size_t j = 0; j < 2; ++j) {
        const Row &w = z[j];
        ASSERT_TRUE(reading.add_row(w));
        const double first = b.value[0] * w[0]; // named: one rounding each
        const double second = b.value[1] * w[1];
        const double third = b.value[2] * w[0];
        const double fourth = b.value[3] * w[1];
        Row r{first + second, third + fourth};
        Row p{2.0 * std::fabs(w[0]) + 4.0 * std::fabs(w[1]),
              3.0 * std::fabs(w[0]) + 5.0 * std::fabs(w[1])}; // plain sum, in stored order
        p[0] = sum_hi(p[0], 2);
        p[1] = sum_hi(p[1], 2);
        r[j] = r[j] - 1.0;
        p[j] = add_up(p[j], 1.0);
        const Row e{e_dot(j == 0 ? 3 : 2, p[0]), e_dot(j == 1 ? 3 : 2, p[1])};
        const double rho = add_up(nrm2_hi(r.data(), 2, 1), nrm2_hi(e.data(), 2, 1));
        const double x = nrm2_hi(w.data(), 2, 1);
        residual = add_up(residual, mul_up(rho, rho));
        inverse = add_up(inverse, mul_up(x, x));
        upper = std::fmin(upper, div_up(add_up(1.0, rho), nrm2_lo(w.data(), 2, 1)));
        EXPECT_EQ(reading.sigma_up(), upper);
    }
    const double sigma = div_dn(sub_dn(1.0, sqrt_up(residual)), sqrt_up(inverse));
    const InverseBound bound = reading.finish();
    ASSERT_TRUE(bound.defined);
    EXPECT_EQ(bound.sigma_lo, sigma);
    EXPECT_EQ(bound.phi_hi, div_up(div_up(1.0, sigma), sigma));
}

TEST(BasisCertificate, ReadingsRefuseWhatTheyCannotBound) {
    const Sparse b({{2.0, 0.0}, {0.0, 4.0}});
    const Rows good{{0.5, 0.0}, {0.0, 0.25}};
    const double nan = std::numeric_limits<double>::quiet_NaN();
    for (const double bad : {nan, kInf, 1e200}) { // the last overflows its square
        InverseRows reading(b.view());
        EXPECT_FALSE(reading.add_row(Row{bad, 0.0}));
        EXPECT_FALSE(reading.add_row(good[1])); // for good
        EXPECT_FALSE(reading.finish().defined);
        EXPECT_EQ(reading.sigma_up(), kInf);
    }
    InverseRows partial(b.view());
    EXPECT_FALSE(partial.finish().defined);
    ASSERT_TRUE(partial.add_row(good[0]));
    EXPECT_FALSE(partial.finish().defined);
    EXPECT_NEAR(partial.sigma_up(), 2.0, 1e-12);
    ASSERT_TRUE(partial.add_row(good[1]));
    EXPECT_TRUE(partial.finish().defined);
    EXPECT_THROW((void)partial.add_row(good[1]), std::invalid_argument);

    // Rows in the wrong order are rows of nothing: a residual of 1 or more gives no bound.
    InverseRows swapped(b.view());
    ASSERT_TRUE(swapped.add_row(good[1]));
    ASSERT_TRUE(swapped.add_row(good[0]));
    EXPECT_FALSE(swapped.finish().defined);
    InverseRows zero(b.view());
    ASSERT_TRUE(zero.add_row(Row{0.0, 0.0}));
    ASSERT_TRUE(zero.add_row(Row{0.0, 0.0}));
    EXPECT_FALSE(zero.finish().defined);
    EXPECT_EQ(zero.sigma_up(), kInf);

    // A singular matrix has no bound, and good left null directions show its size.
    const Sparse singular({{1.0, 1.0}, {1.0, 1.0}});
    InverseRows reading(singular.view());
    ASSERT_TRUE(reading.add_row(Row{0x1p40, -0x1p40}));
    ASSERT_TRUE(reading.add_row(Row{-0x1p40, 0x1p40}));
    EXPECT_FALSE(reading.finish().defined);
    EXPECT_LT(reading.sigma_up(), 1e-11);

    Sparse infinite({{1.0}});
    infinite.value[0] = kInf;
    InverseRows of_infinite(infinite.view());
    EXPECT_FALSE(of_infinite.add_row(Row{0.0}));
    const Sparse empty(Rows{});
    EXPECT_FALSE(InverseRows(empty.view()).finish().defined);

    // sigma_lo is about 1e-155 and representable; the inverse of its square is not.
    const Sparse tiny({{1e-155}});
    InverseRows of_tiny(tiny.view());
    ASSERT_TRUE(of_tiny.add_row(Row{1e154}));
    EXPECT_FALSE(of_tiny.finish().defined);

    EXPECT_FALSE(basis_bound({}, 1, {}, 1).defined);
    EXPECT_FALSE(basis_bound({false, 1.0, 1.0}, 1, {}, 1).defined);
    EXPECT_FALSE(basis_bound({true, 1.0, 1.0}, 1, std::vector<double>{nan}, 1).defined);
    EXPECT_FALSE(basis_bound({true, 1.0, 1.0}, 1, std::vector<double>{1e200}, 1).defined);
    EXPECT_THROW((void)basis_bound({}, 0, {}, 0), std::invalid_argument);
    EXPECT_THROW((void)basis_bound({}, 0, std::vector<double>{1.0}, 1), std::invalid_argument);

    const std::vector<Index> bad_row{0, 2};
    EXPECT_THROW(InverseRows({2, b.start, bad_row, b.value}), std::invalid_argument);
    EXPECT_THROW(InverseRows({3, b.start, b.row, b.value}), std::invalid_argument);
    EXPECT_THROW((void)InverseRows(b.view()).add_row(Row{1.0}), std::invalid_argument);
}

#if defined(__x86_64__) || defined(_M_X64) || defined(__aarch64__)
TEST(BasisCertificate, TheCallersRoundingAndFlushModesDoNotMatter) {
    // Entries that are tiny or huge, and quotients that round.
    const Sparse b({{0x1p-500, 0.0}, {0.0, 0x1.8p0}});
    const Rows z{{0x1p500, 0.0}, {0x1p-540, 0x1.5555555555555p-1}};
    const auto read = [&] {
        InverseRows reading(b.view());
        for (const Row &r : z) {
            (void)reading.add_row(r);
        }
        const InverseBound bound = reading.finish();
        return std::vector<InverseBound>{
            basis_bound(bound, 2, std::vector<double>{0.1, 0.3}, 1),
        };
    };
    const std::vector<InverseBound> want = read();
    for (const InverseBound &w : want) {
        ASSERT_TRUE(w.defined);
    }
    const unsigned saved = _mm_getcsr();
    for (const unsigned mode : {0x8040u, 0x2000u, 0x4000u, 0x6000u, 0xE040u}) {
        _mm_setcsr(saved | mode);
        const std::vector<InverseBound> got = read();
        const unsigned after = _mm_getcsr();
        _mm_setcsr(saved);
        EXPECT_EQ(after & 0xE040u, mode & 0xE040u);
        for (std::size_t t = 0; t < want.size(); ++t) {
            EXPECT_EQ(got[t].defined, want[t].defined) << t;
            EXPECT_EQ(got[t].sigma_lo, want[t].sigma_lo) << t;
            EXPECT_EQ(got[t].phi_hi, want[t].phi_hi) << t;
        }
    }
}
#endif

} // namespace
