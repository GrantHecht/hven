// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// DOUBLE-DOUBLE ARITHMETIC FOR TEST REFERENCES (unit roundoff ~2^-104 on every platform). The
// references the QP tests compare the solver against must be genuinely more precise than double;
// `long double` is not (it IS double on arm64 macOS and on MSVC). Error-free transformations
// (TwoSum, TwoProd by fma) need IEEE semantics, which the uniform flag regime's -ffast-math
// (reassociation, reciprocal division, contraction) would silently break -- so this header turns
// fast-math off for its own code with float_control(precise) (clang; MSVC spells it the same),
// and dd_self_check() proves at run time that the arithmetic still carries ~2^-104: every test
// using a dd reference asserts it first.

#pragma once

#include <cmath>
#include <cstddef>
#include <limits>
#include <utility>
#include <vector>

#include <hven/core/types.h>

#pragma float_control(precise, on, push)

namespace hven::test_support {

struct DD {
    double hi = 0.0;
    double lo = 0.0;
    DD() = default;
    DD(double h) : hi(h) {} // NOLINT(google-explicit-constructor): exact
    DD(double h, double l) : hi(h), lo(l) {}
    double to_double() const { return hi + lo; }
};

inline DD dd_two_sum(double a, double b) {
    const double s = a + b;
    const double bb = s - a;
    const double e = (a - (s - bb)) + (b - bb);
    return {s, e};
}
inline DD dd_quick_two_sum(double a, double b) {
    const double s = a + b;
    return {s, b - (s - a)};
}
inline DD dd_two_prod(double a, double b) {
    const double p = a * b;
    return {p, std::fma(a, b, -p)};
}
// The accurate (IEEE-style) sum: relative error <= 3u^2 (Joldes, Muller, Popescu 2017, Alg. 6).
inline DD operator+(const DD &a, const DD &b) {
    DD s = dd_two_sum(a.hi, b.hi);
    const DD t = dd_two_sum(a.lo, b.lo);
    s.lo += t.hi;
    s = dd_quick_two_sum(s.hi, s.lo);
    s.lo += t.lo;
    return dd_quick_two_sum(s.hi, s.lo);
}
inline DD operator-(const DD &a) { return {-a.hi, -a.lo}; }
inline DD operator-(const DD &a, const DD &b) { return a + (-b); }
// Relative error <= 5u^2 (ibid., Alg. 12 family).
inline DD operator*(const DD &a, const DD &b) {
    DD p = dd_two_prod(a.hi, b.hi);
    p.lo += a.hi * b.lo + a.lo * b.hi;
    return dd_quick_two_sum(p.hi, p.lo);
}
// One Newton correction on the double quotient: relative error O(u^2).
inline DD operator/(const DD &a, const DD &b) {
    const double q1 = a.hi / b.hi;
    const DD r = a - b * DD(q1);
    const double q2 = r.hi / b.hi;
    const DD r2 = r - b * DD(q2);
    const double q3 = r2.hi / b.hi;
    return dd_quick_two_sum(q1, q2) + DD(q3);
}
inline DD &operator+=(DD &a, const DD &b) { return a = a + b; }
inline DD &operator-=(DD &a, const DD &b) { return a = a - b; }
inline double dd_abs(const DD &a) { return std::fabs(a.hi + a.lo); }

/// Run-time proof that this build's dd arithmetic carries ~2^-104: (1 + 2^-80) - 1 kept exactly,
/// (1/3) * 3 - 1 below 1e-30, and the TwoProd error term of (1 + 2^-30)^2 exact. Under a broken
/// (reassociated) TwoSum each of these collapses to 0 or ~1e-16.
inline bool dd_self_check() {
    const DD a = DD(1.0) + DD(std::ldexp(1.0, -80));
    const bool keeps = (a - DD(1.0)).to_double() == std::ldexp(1.0, -80);
    const DD third = DD(1.0) / DD(3.0);
    const bool div =
        std::fabs((third * DD(3.0) - DD(1.0)).to_double()) < 1e-30 && std::fabs(third.lo) > 1e-18;
    const double x = 1.0 + std::ldexp(1.0, -30);
    const DD p = dd_two_prod(x, x);
    const bool prod = p.lo == std::ldexp(1.0, -60);
    return keeps && div && prod;
}

/// Solve the dense square system K y = b in double-double: K row-major n x n in dd (so data such
/// as H_ii + delta stays exact), partial-pivot LU in dd, then `refine` refinement steps with the
/// residual of K itself in dd. Returns false on an exactly zero pivot.
inline bool dd_solve(const std::vector<DD> &K, Index n, const std::vector<DD> &b,
                     std::vector<DD> &y, int refine = 2) {
    const auto un = static_cast<std::size_t>(n);
    std::vector<DD> lu = K;
    const auto at = [un, &lu](Index i, Index j) -> DD & {
        return lu[static_cast<std::size_t>(i) * un + static_cast<std::size_t>(j)];
    };
    std::vector<Index> piv(un);
    for (Index k = 0; k < n; ++k) {
        Index p = k;
        for (Index i = k + 1; i < n; ++i) {
            if (dd_abs(at(i, k)) > dd_abs(at(p, k))) {
                p = i;
            }
        }
        piv[static_cast<std::size_t>(k)] = p;
        if (at(p, k).hi == 0.0) {
            return false;
        }
        if (p != k) {
            for (Index j = 0; j < n; ++j) {
                std::swap(at(k, j), at(p, j));
            }
        }
        for (Index i = k + 1; i < n; ++i) {
            const DD l = at(i, k) / at(k, k);
            at(i, k) = l;
            if (l.hi == 0.0) {
                continue;
            }
            for (Index j = k + 1; j < n; ++j) {
                at(i, j) -= l * at(k, j);
            }
        }
    }
    const auto lu_solve = [&](std::vector<DD> r) {
        for (Index k = 0; k < n; ++k) {
            std::swap(r[static_cast<std::size_t>(k)],
                      r[static_cast<std::size_t>(piv[static_cast<std::size_t>(k)])]);
        }
        for (Index i = 0; i < n; ++i) {
            for (Index j = 0; j < i; ++j) {
                r[static_cast<std::size_t>(i)] -= at(i, j) * r[static_cast<std::size_t>(j)];
            }
        }
        for (Index i = n - 1; i >= 0; --i) {
            for (Index j = i + 1; j < n; ++j) {
                r[static_cast<std::size_t>(i)] -= at(i, j) * r[static_cast<std::size_t>(j)];
            }
            r[static_cast<std::size_t>(i)] = r[static_cast<std::size_t>(i)] / at(i, i);
        }
        return r;
    };
    y = lu_solve(b);
    std::vector<DD> r(un);
    for (int it = 0; it < refine; ++it) {
        for (Index i = 0; i < n; ++i) {
            DD s = b[static_cast<std::size_t>(i)];
            for (Index j = 0; j < n; ++j) {
                s -= K[static_cast<std::size_t>(i) * un + static_cast<std::size_t>(j)] *
                     y[static_cast<std::size_t>(j)];
            }
            r[static_cast<std::size_t>(i)] = s;
        }
        const std::vector<DD> d = lu_solve(r);
        for (Index i = 0; i < n; ++i) {
            y[static_cast<std::size_t>(i)] += d[static_cast<std::size_t>(i)];
        }
    }
    return true;
}

/// A RIGOROUS upper bound on the exact ||a - A'c||_2 for double data at (n_F x m), a and a dd
/// coefficient vector c (a double c converts exactly). Each row's residual is accumulated in dd;
/// what the accumulation can miss is bounded by 2 (m + 2) 8u^2 (|a| + |A'| |c|), u = 2^-53 (every
/// dd op above is within 5u^2 relative, plus slack for the |.| sum's own rounding). The norm then
/// gets (1 + 4 (n_F + 2) eps). Non-finite -> +inf (no bound: a check reading it fails closed).
inline double dd_residual_upper_bound(const Mat &at, const Vec &a, const std::vector<DD> &c) {
    const double u = std::ldexp(1.0, -53);
    const Index nf = at.rows();
    const Index m = at.cols();
    const double g = 2.0 * static_cast<double>(m + 2) * 8.0 * u * u;
    double sq = 0.0;
    for (Index i = 0; i < nf; ++i) {
        DD r(a(i));
        double s = std::fabs(a(i));
        for (Index j = 0; j < m; ++j) {
            const DD p = DD(at(i, j)) * c[static_cast<std::size_t>(j)];
            r -= p;
            s += std::fabs(p.hi) * (1.0 + 4.0 * u);
        }
        const double e = (dd_abs(r) + g * s) * (1.0 + 4.0 * u);
        sq += e * e;
    }
    const double out = std::sqrt(sq) * (1.0 + 4.0 * static_cast<double>(nf + 2) * u);
    return std::isfinite(out) ? out : std::numeric_limits<double>::infinity();
}

} // namespace hven::test_support

#pragma float_control(pop)
