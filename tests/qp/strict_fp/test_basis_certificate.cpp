// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The certified bounds of a sparse basis (read, followed over an exchange, carried to new data):
// every bound is compared with exact arithmetic, for good approximate solutions and for bad ones.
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
//   - a finite matrix. In a reading every stored entry enters every row's error bound (infinity
//     times a zero of z is NaN), so the first row is refused. In an exchange every stored entry
//     enters the error of B x - a, which makes the lower bound of the pivot -infinity. In carrying,
//     a non-finite entry of the old matrix is refused where it is scaled, and one of the new matrix
//     differs from the finite scaled entry, so t is not finite and t < 1 is false;
//   - the finiteness of the parts of an exchange's bound: their sum is then not finite;
//   - t < 1 and 1 - t > 0 in carrying a bound: each refuses what the other would let through.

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
        Row p{add_up(add_up(0.0, mul_up(2.0, std::fabs(w[0]))), mul_up(4.0, std::fabs(w[1]))),
              add_up(add_up(0.0, mul_up(3.0, std::fabs(w[0]))), mul_up(5.0, std::fabs(w[1])))};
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

// ---- one column replaced ------------------------------------------------------------------------

std::vector<double> times(const Rows &b, const Row &x) {
    Row out(b.size(), 0.0);
    for (std::size_t i = 0; i < b.size(); ++i) {
        for (std::size_t j = 0; j < b.size(); ++j) {
            out[i] += b[i][j] * x[j];
        }
    }
    return out;
}
Rows transposed(const Rows &b) {
    Rows out(b.size(), Row(b.size()));
    for (std::size_t i = 0; i < b.size(); ++i) {
        for (std::size_t j = 0; j < b.size(); ++j) {
            out[i][j] = b[j][i];
        }
    }
    return out;
}

struct Replacement {
    Index position = 0;
    Row a;      // dense
    Row column; // B x = a
    Row row;    // B' z = e_position
    Row second; // B u = z
};
ExchangedBound call(const Rows &rows, double phi, double estimate, const Replacement &r) {
    const Sparse b(rows);
    std::vector<Index> a_row;
    std::vector<double> a_value;
    for (Index i = 0; i < b.k; ++i) {
        if (r.a[at(i)] != 0.0) {
            a_row.push_back(i);
            a_value.push_back(r.a[at(i)]);
        }
    }
    return exchanged_bound(b.view(), phi, estimate,
                           {r.position, a_row, a_value, r.column, r.row, r.second});
}

// |M x - g| as it is written down: the rows of M one after the other, over its nonzeros.
double written_residual(const Rows &matrix, const Row &x, const Row &g) {
    Row r;
    Row e;
    for (std::size_t i = 0; i < g.size(); ++i) {
        double sum = g[i];
        double size = std::fabs(g[i]);
        Index terms = 1;
        for (std::size_t j = 0; j < g.size(); ++j) {
            if (matrix[i][j] != 0.0) {
                const double product = matrix[i][j] * x[j];
                sum = sum - product;
                size = add_up(size, mul_up(std::fabs(matrix[i][j]), std::fabs(x[j])));
                ++terms;
            }
        }
        r.push_back(sum);
        e.push_back(e_dot(terms, size));
    }
    const auto k = static_cast<Index>(g.size());
    return add_up(nrm2_hi(r.data(), k, 1), nrm2_hi(e.data(), k, 1));
}

// The step as it is written down; negative where it refuses.
double written_exchange(const Rows &b, double phi, const Replacement &c) {
    const auto k = static_cast<Index>(b.size());
    Row unit(b.size(), 0.0);
    unit[at(c.position)] = 1.0;
    const double beta = sqrt_up(phi);
    const double ea = mul_up(beta, written_residual(b, c.column, c.a));
    const double ez = mul_up(beta, written_residual(transposed(b), c.row, unit));
    const double eu = mul_up(beta, add_up(written_residual(b, c.second, c.row), ez));
    Row x = c.column;
    Row u = c.second;
    const double pivot = x[at(c.position)];
    x.erase(x.begin() + c.position);
    u.erase(u.begin() + c.position);
    const double low = std::fmax(0.0, sub_dn(nrm2_lo(c.row.data(), k, 1), ez));
    const double high = add_up(nrm2_hi(c.row.data(), k, 1), ez);
    const double a_lo = sub_dn(std::fabs(pivot), ea);
    const double a_hi = add_up(std::fabs(pivot), ea);
    if (!(a_lo > 0.0)) {
        return -1.0;
    }
    const double na = nrm2_hi(x.data(), k - 1, 1);
    const double nu = nrm2_hi(u.data(), k - 1, 1);
    double y = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double product = x[i] * u[i];
        y += product;
    }
    const double sum = pivot < 0.0 ? -y : y;
    const double y_lo = sub_dn(sub_dn(sum, e_dot(k - 1, mul_up(na, nu))),
                               add_up(add_up(mul_up(na, eu), mul_up(nu, ea)), mul_up(ea, eu)));
    const double size = mul_up(add_up(na, ea), add_up(na, ea));
    const double t1 = sub_up(phi, mul_dn(low, low));
    const double t2 = div_up(div_up(mul_up(add_up(1.0, size), mul_up(high, high)), a_lo), a_lo);
    const double t3 = y_lo >= 0.0 ? -div_dn(2.0 * y_lo, a_hi) : div_up(-2.0 * y_lo, a_lo);
    return add_up(add_up(t1, t2), t3);
}

// Both sides of an exact update: B gets the column B w in place of column j, w_j = 1 or -1.
Replacement replace_exactly(Draw &draw, Unimodular &m) {
    const auto k = static_cast<Index>(m.b.size());
    Replacement r;
    r.position = draw.below(k);
    r.column.assign(at(k), 0.0);
    for (double &v : r.column) {
        const Index entry = draw.below(5);
        v = entry < 3 ? static_cast<double>(entry - 1) : 0.0;
    }
    const Index sign = draw.below(2);
    r.column[at(r.position)] = sign == 0 ? 1.0 : -1.0;
    r.a = times(m.b, r.column);
    r.row = m.inverse[at(r.position)];
    r.second = times(m.inverse, r.row);
    for (std::size_t i = 0; i < m.b.size(); ++i) {
        m.b[i][at(r.position)] = r.a[i];
    }
    Row pivot_row = r.row;
    for (double &v : pivot_row) {
        v *= r.column[at(r.position)]; // divided by +1 or -1
    }
    for (std::size_t i = 0; i < m.b.size(); ++i) {
        for (std::size_t l = 0; l < m.b.size(); ++l) {
            m.inverse[i][l] = static_cast<Index>(i) == r.position
                                  ? pivot_row[l]
                                  : m.inverse[i][l] - r.column[i] * pivot_row[l];
        }
    }
    return r;
}

TEST(BasisCertificate, TheBoundFollowsChainsOfExchanges) {
    Draw draw(1968);
    Index followed = 0;
    Index tight = 0;
    Index refused = 0;
    Index negative_cross = 0;
    for (int trial = 0; trial < 300; ++trial) {
        const Index k = 1 + draw.below(6);
        Unimodular m = unimodular(draw, k, k);
        double phi = add_up(sum_of_squares(m.inverse), 0.0);
        double estimate = phi;
        // Every second chain uses solutions whose entries are off by up to 2^-1.
        const Index bits = trial % 2 == 0 ? 60 : 2 + draw.below(30);
        for (int step = 0; step < 10; ++step) {
            SCOPED_TRACE(testing::Message() << "trial " << trial << " step " << step);
            const Rows before = m.b;
            Replacement r = replace_exactly(draw, m);
            for (Row *v : {&r.column, &r.row, &r.second}) {
                for (double &w : *v) {
                    const Index roll = draw.below(5);
                    w += bits == 60
                             ? 0.0
                             : std::ldexp(static_cast<double>(roll - 2), -static_cast<int>(bits));
                }
            }
            const ExchangedBound next = call(before, phi, estimate, r);
            const double written = written_exchange(before, phi, r);
            const double exact = sum_of_squares(m.inverse); // integers
            if (!next.bound.defined) {
                EXPECT_FALSE(written > 0.0 && std::isfinite(written));
                ++refused;
                break;
            }
            ++followed;
            EXPECT_EQ(next.bound.phi_hi, written);
            EXPECT_EQ(next.bound.sigma_lo, div_dn(1.0, sqrt_up(written)));
            EXPECT_GE(next.bound.phi_hi, exact);
            EXPECT_TRUE(sigma_min_at_least(column_major(m.b), k, next.bound.sigma_lo));
            if (bits == 60) {
                ++tight;
                EXPECT_LE(next.bound.phi_hi, exact * (1.0 + 1e-6));
                EXPECT_NEAR(next.estimate, exact, 1e-9 * exact);
            }
            double cross = 0.0;
            for (Index i = 0; i < k; ++i) {
                cross += i == r.position ? 0.0 : r.column[at(i)] * r.second[at(i)];
            }
            negative_cross += cross * r.column[at(r.position)] < 0.0 ? 1 : 0;
            phi = next.bound.phi_hi;
            estimate = next.estimate;
        }
    }
    // Not taken from this code: the same draws put through the recurrence in 60-digit arithmetic. A
    // chain ends where beta |a - B x| reaches the pivot, and no case is closer to that than 6%, so
    // rounding cannot change the counts.
    EXPECT_EQ(followed, 2751);
    EXPECT_EQ(tight, 1500);
    EXPECT_EQ(refused, 32);
    EXPECT_GE(negative_cross, 200);
}

TEST(BasisCertificate, AnExchangeIsRefusedWhereNothingCanBeShown) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const Rows one{{1.0, 0.0}, {0.0, 1.0}};
    const Replacement good{0, {2.0, 1.0}, {2.0, 1.0}, {1.0, 0.0}, {1.0, 0.0}};
    ASSERT_TRUE(call(one, 2.0, 2.0, good).bound.defined);
    // The estimate only passes through.
    EXPECT_EQ(call(one, 2.0, 7.0, good).bound.phi_hi, call(one, 2.0, 2.0, good).bound.phi_hi);
    EXPECT_EQ(call(one, 2.0, 7.0, good).estimate, call(one, 2.0, 2.0, good).estimate + 5.0);
    for (const double bad : {0.0, -1.0, nan, kInf}) {
        EXPECT_FALSE(call(one, bad, 2.0, good).bound.defined);
    }
    // The new column is the one that stays: the matrix is singular, whatever the vector claims.
    EXPECT_FALSE(
        call(one, 2.0, 2.0, {0, {0.0, 1.0}, {0.0, 1.0}, {1.0, 0.0}, {1.0, 0.0}}).bound.defined);
    EXPECT_FALSE(
        call(one, 2.0, 2.0, {0, {0.0, 1.0}, {0.5, 1.0}, {1.0, 0.0}, {1.0, 0.0}}).bound.defined);
    for (const double bad : {nan, kInf, 1e200}) { // the last overflows its square
        for (Row Replacement::*v :
             {&Replacement::a, &Replacement::column, &Replacement::row, &Replacement::second}) {
            Replacement r = good;
            (r.*v)[1] = bad;
            EXPECT_FALSE(call(one, 2.0, 2.0, r).bound.defined);
        }
    }
    // Nothing is known about z: its length counts as zero from below, not as the error's.
    const Replacement blind{0, {2.0, 1.0}, {2.0, 1.0}, {0.0, 0.0}, {0.0, 0.0}};
    ASSERT_TRUE(call(one, 2.0, 2.0, blind).bound.defined);
    EXPECT_EQ(call(one, 2.0, 2.0, blind).bound.phi_hi, written_exchange(one, 2.0, blind));
    EXPECT_GE(call(one, 2.0, 2.0, blind).bound.phi_hi, 2.0);
    Sparse infinite(one);
    infinite.value[0] = kInf;
    const std::vector<Index> a_row{0, 1};
    const ColumnExchange exchange{0, a_row, good.a, good.column, good.row, good.second};
    EXPECT_FALSE(exchanged_bound(infinite.view(), 2.0, 2.0, exchange).bound.defined);

    // The square of the pivot underflows; the bound does not need it.
    const ExchangedBound small =
        call({{0x1p30}}, 0x1p-59, 0x1p-60, {0, {0x1p-510}, {0x1p-540}, {0x1p-30}, {0x1p-60}});
    ASSERT_TRUE(small.bound.defined);
    EXPECT_GE(small.bound.phi_hi, 0x1p1020);
    EXPECT_LE(small.bound.phi_hi, 0x1p1020 * 1.001);
    // Here the bound itself would overflow.
    EXPECT_FALSE(
        call({{0x1p30}}, 0x1p-59, 0x1p-60, {0, {0x1p-520}, {0x1p-550}, {0x1p-30}, {0x1p-60}})
            .bound.defined);

    const Sparse b(one);
    const auto with = [&](auto change) {
        ColumnExchange e = exchange;
        change(e);
        return e;
    };
    const Row three(3, 1.0);
    const std::vector<Index> bad_row{0, 2};
    for (const ColumnExchange &e : {with([](ColumnExchange &c) { c.position = 2; }),
                                    with([](ColumnExchange &c) { c.position = -1; }),
                                    with([&](ColumnExchange &c) { c.column = three; }),
                                    with([&](ColumnExchange &c) { c.row = three; }),
                                    with([&](ColumnExchange &c) { c.second = three; }),
                                    with([&](ColumnExchange &c) { c.a_value = three; }),
                                    with([&](ColumnExchange &c) { c.a_row = bad_row; })}) {
        EXPECT_THROW((void)exchanged_bound(b.view(), 2.0, 2.0, e), std::invalid_argument);
    }
    EXPECT_THROW((void)exchanged_bound({3, b.start, b.row, b.value}, 2.0, 2.0, exchange),
                 std::invalid_argument);
}

// ---- changed data -------------------------------------------------------------------------------

InverseBound carry(const InverseBound &bound, const Rows &from, const Rows &to,
                   const std::vector<int> &row, const std::vector<int> &column) {
    const Sparse f(from);
    const Sparse t(to);
    return carried_bound(bound, f.view(), t.view(), row, column);
}

TEST(BasisCertificate, TheBoundIsCarriedToChangedData) {
    Draw draw(1912);
    Index carried = 0;
    Index refused = 0;
    for (int trial = 0; trial < 400; ++trial) {
        SCOPED_TRACE(trial);
        const Index k = 1 + draw.below(6);
        const Unimodular u = unimodular(draw, k, k);
        const double phi = add_up(sum_of_squares(u.inverse), 0.0);
        const InverseBound bound{true, div_dn(1.0, sqrt_up(phi)), phi};
        std::vector<int> row(at(k));
        std::vector<int> column(at(k));
        for (std::size_t i = 0; i < at(k); ++i) {
            const Index r = draw.below(9);
            const Index c = draw.below(5);
            row[i] = static_cast<int>(r - 4);
            column[i] = static_cast<int>(c - 2);
        }
        Rows to = u.b;
        const Index bits = draw.below(40);
        const bool change = trial % 4 != 0;
        for (std::size_t i = 0; i < at(k); ++i) {
            for (std::size_t j = 0; j < at(k); ++j) {
                to[i][j] = std::ldexp(to[i][j], row[i] + column[j]);
                const Index roll = draw.below(6);
                if (change && roll < 3) { // may make an entry, or remove one
                    to[i][j] += std::ldexp(static_cast<double>(roll - 1), -static_cast<int>(bits));
                }
            }
        }
        const InverseBound next = carry(bound, u.b, to, row, column);
        if (!next.defined) {
            EXPECT_TRUE(change);
            ++refused;
            continue;
        }
        ++carried;
        EXPECT_TRUE(sigma_min_at_least(column_major(to), k, next.sigma_lo));
        if (!change) {
            double exact = 0.0;
            for (std::size_t i = 0; i < at(k); ++i) {
                for (std::size_t j = 0; j < at(k); ++j) {
                    const double v = std::ldexp(u.inverse[i][j], -column[i] - row[j]);
                    exact += v * v; // exact: few bits
                }
            }
            EXPECT_GE(next.phi_hi, exact);
        }
        // Other exponents are only worse, never wrong.
        ++row[0];
        const InverseBound other = carry(bound, u.b, to, row, column);
        EXPECT_TRUE(!other.defined || sigma_min_at_least(column_major(to), k, other.sigma_lo));
    }
    // As for the chains of exchanges: refused where |S^-1| |E| >= 1, S the scaled matrix, and no
    // case is closer to that than 1.5%.
    EXPECT_EQ(carried, 360);
    EXPECT_EQ(refused, 40);
}

TEST(BasisCertificate, CarryingIsTheWrittenSequence) {
    const Rows from{{1.0, 0.25, 0.0}, {0.0, 2.0, 0.0}, {0.0, 0.0, 1.0}};
    const InverseBound bound{true, 0.25, 9.0};
    const std::vector<int> none(3, 0);
    // The same data: the bound as it is.
    const InverseBound same = carry(bound, from, from, none, none);
    ASSERT_TRUE(same.defined);
    EXPECT_EQ(same.sigma_lo, 0.25);
    EXPECT_EQ(same.phi_hi, 9.0);
    // Two entries change and one comes; row 0 is doubled and column 2 halved.
    const std::vector<int> row{1, 0, 0};
    const std::vector<int> column{0, 0, -1};
    const Rows near{{2.0, 0.5 + 0x1p-7, 0.0}, {0.0, 2.0 + 0x1p-9, 0.0}, {0x1p-8, 0.0, 0.5}};
    const auto written = [&](const Row &differences) {
        const double least = 0.5; // 2^(0 - 1)
        const double phi = div_up(div_up(9.0, least), least);
        Row up;
        for (const double v : differences) {
            up.push_back(succ(v));
        }
        const double t = mul_up(sqrt_up(phi), nrm2_hi(up.data(), static_cast<Index>(up.size()), 1));
        const double d = sub_dn(1.0, t);
        return div_up(div_up(phi, d), d);
    };
    const InverseBound carried = carry(bound, from, near, row, column);
    ASSERT_TRUE(carried.defined);
    EXPECT_EQ(carried.phi_hi, written({0x1p-8, 0x1p-7, 0x1p-9}));
    EXPECT_EQ(carried.sigma_lo, div_dn(1.0, sqrt_up(carried.phi_hi)));
    // An entry goes.
    Rows gone = from;
    gone[0][1] = 0.0;
    gone[0][0] = 2.0;
    gone[2][2] = 0.5;
    Rows small = from;
    small[0][1] = 0x1p-7;
    const InverseBound lost = carry(bound, small, gone, row, column);
    ASSERT_TRUE(lost.defined);
    EXPECT_EQ(lost.phi_hi, written({0x1p-6}));
}

TEST(BasisCertificate, ADifferenceIsRoundedUpBeforeItIsUsed) {
    // [1] becomes [1/4 - 2^-55]. The difference 3/4 + 2^-55 lies between two doubles 2^-53 apart
    // and rounds to 3/4, which is TOO SMALL, so the next double has to be used. With w = 2^-52:
    //   difference              3/4 + w/2
    //   its norm, rounded up    3/4 + 2w         (from 3/4 itself it would be 3/4 + 3w/2)
    //   root of phi             1 + 2w           (phi = 1 divided twice by 1, rounded up: 1 + 2w)
    //   t                       3/4 + 4w         (3/4 + 7w/2)
    //   1 - t, rounded down     1/4 - 33w/8      (1/4 - 29w/8)
    //   phi_hi                  16 (1 + 38w)     (16 (1 + 34w))
    //   sigma_lo                1/4 - 41w/8      (1/4 - 37w/8)
    // Worked out by hand, and again in exact rational arithmetic with the roundings written out.
    // The number in parentheses is still a bound of 16 / (1 - 2^-53)^2, the exact value: the
    // roundings of the norm are wide enough. The proof does not count on that.
    const double w = 0x1p-52;
    const InverseBound next = carry({true, 1.0, 1.0}, {{1.0}}, {{0.25 - 0x1p-55}}, {0}, {0});
    ASSERT_TRUE(next.defined);
    EXPECT_EQ(next.phi_hi, 16.0 * (1.0 + 38.0 * w));
    EXPECT_EQ(next.sigma_lo, 0.25 - 5.125 * w);
}

TEST(BasisCertificate, CarryingIsRefusedWhereNothingCanBeShown) {
    const Rows one{{1.0, 0.0}, {0.0, 1.0}};
    const InverseBound bound{true, 0.5, 2.0};
    const std::vector<int> none(2, 0);
    ASSERT_TRUE(carry(bound, one, one, none, none).defined);
    EXPECT_FALSE(carry({}, one, one, none, none).defined);
    EXPECT_FALSE(carry({false, 0.5, 2.0}, one, one, none, none).defined);
    // Numbers that are not marked as a bound prove nothing, whatever they are: with the mark the
    // same call gives phi_hi = 2 / (1/2)^2 = 8.
    const std::vector<int> halved{-1, 0};
    ASSERT_TRUE(carry(bound, one, {{0.5, 0.0}, {0.0, 1.0}}, halved, none).defined);
    EXPECT_FALSE(carry({false, 0.5, 2.0}, one, {{0.5, 0.0}, {0.0, 1.0}}, halved, none).defined);
    // The difference is as large as the bound allows, and the new matrix is singular.
    EXPECT_FALSE(carry(bound, one, {{1.0, 0.0}, {0.0, 0.0}}, none, none).defined);
    EXPECT_FALSE(carry({true, 1.0, 1.0}, one, {{1.0, 1.0}, {0.0, 1.0}}, none, none).defined);
    // The scaling has to be exact and representable.
    const Rows low{{0x1.8p-1000, 0.0}, {0.0, 1.0}};
    EXPECT_FALSE(
        carry({true, 0x1p-1000, 1.0}, low, {{0x1p-1074, 0.0}, {0.0, 1.0}}, {-74, 0}, none).defined);
    // Exactly 2^-1022 (1 - 2^-53), which rounds to the smallest normal number.
    const Rows edge{{0x1.fffffffffffffp-1000, 0.0}, {0.0, 1.0}};
    EXPECT_FALSE(carry({true, 0x1p-1000, 1.0}, edge, {{0x1p-1022, 0.0}, {0.0, 1.0}}, {-23, 0}, none)
                     .defined);
    const Rows high{{0x1p1000, 0.0}, {0.0, 1.0}};
    EXPECT_FALSE(carry(bound, high, high, {100, 0}, none).defined);
    EXPECT_TRUE(carry(bound, one, {{0x1p400, 0.0}, {0.0, 1.0}}, {400, 0}, none).defined);
    for (const int far : {401, -401}) {
        const Rows scaled{{std::ldexp(1.0, far), 0.0}, {0.0, 1.0}};
        EXPECT_FALSE(carry(bound, one, scaled, {far, 0}, none).defined);
        EXPECT_FALSE(carry(bound, one, scaled, none, {far, 0}).defined);
    }
    // Scaling alone changes the bound: the new inverse has the squared norm 5.
    const Rows half{{0.5, 0.0}, {0.0, 1.0}};
    EXPECT_GE(carry(bound, one, half, {-1, 0}, none).phi_hi, 5.0);
    EXPECT_GE(carry(bound, one, half, none, {-1, 0}).phi_hi, 5.0);
    Sparse infinite(one);
    infinite.value[0] = kInf;
    const Sparse b(one);
    EXPECT_FALSE(carried_bound(bound, infinite.view(), b.view(), none, none).defined);
    EXPECT_FALSE(carried_bound(bound, b.view(), infinite.view(), none, none).defined);

    const Sparse other({{1.0}});
    const Sparse empty(Rows{});
    const std::vector<int> three(3, 0);
    EXPECT_THROW((void)carried_bound(bound, b.view(), other.view(), none, none),
                 std::invalid_argument);
    EXPECT_THROW((void)carried_bound(bound, empty.view(), empty.view(), {}, {}),
                 std::invalid_argument);
    EXPECT_THROW((void)carried_bound(bound, b.view(), b.view(), three, none),
                 std::invalid_argument);
    EXPECT_THROW((void)carried_bound(bound, b.view(), b.view(), none, three),
                 std::invalid_argument);
    EXPECT_THROW((void)carried_bound(bound, {3, b.start, b.row, b.value}, b.view(), none, none),
                 std::invalid_argument);
    EXPECT_THROW((void)carried_bound(bound, b.view(), {3, b.start, b.row, b.value}, none, none),
                 std::invalid_argument);
}

#if defined(__x86_64__) || defined(_M_X64) || defined(__aarch64__)
TEST(BasisCertificate, TheCallersRoundingAndFlushModesDoNotMatter) {
    // Entries that are tiny or huge, and quotients that round.
    const Sparse b({{0x1p-500, 0.0}, {0.0, 0x1.8p0}});
    const Rows z{{0x1p500, 0.0}, {0x1p-540, 0x1.5555555555555p-1}};
    const Rows from{{1.1, 0.3}, {0.2, 0.7}};
    const Rows to{{1.1, 0.3 + 1e-3}, {0.2, 0.7}};
    const Replacement change{0, {0.9, 0.1}, {0.845, -0.0986}, {0.986, -0.4225}, {1.1506, -0.9324}};
    const auto read = [&] {
        InverseRows reading(b.view());
        for (const Row &r : z) {
            (void)reading.add_row(r);
        }
        const InverseBound bound = reading.finish();
        return std::vector<InverseBound>{
            basis_bound(bound, 2, std::vector<double>{0.1, 0.3}, 1),
            call(from, 4.0, 4.0, change).bound,
            carry({true, 0.5, 4.0}, from, to, {0, 0}, {0, 0}),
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
