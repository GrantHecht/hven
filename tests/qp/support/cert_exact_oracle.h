// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// The exact oracle of the certificate-module tests signed big
// integers and the dyadic rationals every finite double is, with the exact linear algebra the
// rank-certificate statements need -- positive-semidefiniteness of a symmetric integer matrix,
// the exact squared distance of a vector to a column span, and the exact squared norm of the
// least-squares coefficients. Integer arithmetic only: no floating-point operation decides
// anything here (a double enters only through its bit pattern), so the test TU's own FP flags
// and the run-time FP environment cannot touch a verdict. Shares no code with the module.

#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstdlib>
#include <utility>
#include <vector>

namespace cert_oracle {

/// Sign-magnitude integer, base 2^32 limbs, little-endian, no leading zero limbs; zero is
/// non-negative with no limbs.
class BigInt {
  public:
    BigInt() = default;
    explicit BigInt(std::int64_t v) {
        neg_ = v < 0;
        std::uint64_t m =
            neg_ ? (~static_cast<std::uint64_t>(v) + 1) : static_cast<std::uint64_t>(v);
        while (m != 0) {
            mag_.push_back(static_cast<std::uint32_t>(m));
            m >>= 32;
        }
    }
    static BigInt from_u64(std::uint64_t m, bool neg) {
        BigInt r;
        while (m != 0) {
            r.mag_.push_back(static_cast<std::uint32_t>(m));
            m >>= 32;
        }
        r.neg_ = neg && !r.mag_.empty();
        return r;
    }

    [[nodiscard]] bool is_zero() const { return mag_.empty(); }
    [[nodiscard]] int sign() const { return mag_.empty() ? 0 : (neg_ ? -1 : 1); }
    [[nodiscard]] std::int64_t bit_length() const {
        if (mag_.empty()) {
            return 0;
        }
        return static_cast<std::int64_t>(32 * (mag_.size() - 1)) +
               (32 - std::countl_zero(mag_.back()));
    }
    [[nodiscard]] BigInt abs() const {
        BigInt r = *this;
        r.neg_ = false;
        return r;
    }
    BigInt operator-() const {
        BigInt r = *this;
        r.neg_ = !r.neg_ && !r.mag_.empty();
        return r;
    }

    [[nodiscard]] BigInt shl(std::int64_t k) const {
        if (mag_.empty() || k == 0) {
            return *this;
        }
        if (k < 0) {
            std::abort(); // the oracle never shifts right
        }
        const auto limbs = static_cast<std::size_t>(k / 32);
        const int bits = static_cast<int>(k % 32);
        BigInt r;
        r.neg_ = neg_;
        r.mag_.assign(limbs, 0);
        std::uint32_t carry = 0;
        for (std::uint32_t w : mag_) {
            if (bits == 0) {
                r.mag_.push_back(w);
            } else {
                r.mag_.push_back((w << bits) | carry);
                carry = w >> (32 - bits);
            }
        }
        if (carry != 0) {
            r.mag_.push_back(carry);
        }
        return r;
    }

    friend int cmp(const BigInt &a, const BigInt &b) {
        if (a.sign() != b.sign()) {
            return a.sign() < b.sign() ? -1 : 1;
        }
        const int c = cmp_mag(a.mag_, b.mag_);
        return a.neg_ ? -c : c;
    }
    friend bool operator<(const BigInt &a, const BigInt &b) { return cmp(a, b) < 0; }
    friend bool operator<=(const BigInt &a, const BigInt &b) { return cmp(a, b) <= 0; }
    friend bool operator==(const BigInt &a, const BigInt &b) { return cmp(a, b) == 0; }

    friend BigInt operator+(const BigInt &a, const BigInt &b) {
        BigInt r;
        if (a.neg_ == b.neg_) {
            r.mag_ = add_mag(a.mag_, b.mag_);
            r.neg_ = a.neg_;
        } else if (cmp_mag(a.mag_, b.mag_) >= 0) {
            r.mag_ = sub_mag(a.mag_, b.mag_);
            r.neg_ = a.neg_;
        } else {
            r.mag_ = sub_mag(b.mag_, a.mag_);
            r.neg_ = b.neg_;
        }
        if (r.mag_.empty()) {
            r.neg_ = false;
        }
        return r;
    }
    friend BigInt operator-(const BigInt &a, const BigInt &b) { return a + (-b); }
    friend BigInt operator*(const BigInt &a, const BigInt &b) {
        BigInt r;
        if (a.mag_.empty() || b.mag_.empty()) {
            return r;
        }
        r.mag_.assign(a.mag_.size() + b.mag_.size(), 0);
        for (std::size_t i = 0; i < a.mag_.size(); ++i) {
            std::uint64_t carry = 0;
            const std::uint64_t ai = a.mag_[i];
            for (std::size_t j = 0; j < b.mag_.size(); ++j) {
                const std::uint64_t t = ai * b.mag_[j] + r.mag_[i + j] + carry;
                r.mag_[i + j] = static_cast<std::uint32_t>(t);
                carry = t >> 32;
            }
            std::size_t k = i + b.mag_.size();
            while (carry != 0) {
                const std::uint64_t t = static_cast<std::uint64_t>(r.mag_[k]) + carry;
                r.mag_[k] = static_cast<std::uint32_t>(t);
                carry = t >> 32;
                ++k;
            }
        }
        trim(r.mag_);
        r.neg_ = a.neg_ != b.neg_;
        return r;
    }

    /// a / b for b != 0 when b divides a exactly; aborts otherwise (an oracle defect, never a
    /// verdict).
    static BigInt div_exact(const BigInt &a, const BigInt &b) {
        if (b.mag_.empty()) {
            std::abort();
        }
        BigInt q;
        std::vector<std::uint32_t> rem;
        divmod_mag(a.mag_, b.mag_, q.mag_, rem);
        if (!rem.empty()) {
            std::abort();
        }
        q.neg_ = (a.neg_ != b.neg_) && !q.mag_.empty();
        return q;
    }

  private:
    std::vector<std::uint32_t> mag_;
    bool neg_ = false;

    static void trim(std::vector<std::uint32_t> &v) {
        while (!v.empty() && v.back() == 0) {
            v.pop_back();
        }
    }
    static int cmp_mag(const std::vector<std::uint32_t> &a, const std::vector<std::uint32_t> &b) {
        if (a.size() != b.size()) {
            return a.size() < b.size() ? -1 : 1;
        }
        for (std::size_t i = a.size(); i-- > 0;) {
            if (a[i] != b[i]) {
                return a[i] < b[i] ? -1 : 1;
            }
        }
        return 0;
    }
    static std::vector<std::uint32_t> add_mag(const std::vector<std::uint32_t> &a,
                                              const std::vector<std::uint32_t> &b) {
        const auto &x = a.size() >= b.size() ? a : b;
        const auto &y = a.size() >= b.size() ? b : a;
        std::vector<std::uint32_t> r(x.size() + 1, 0);
        std::uint64_t carry = 0;
        for (std::size_t i = 0; i < x.size(); ++i) {
            const std::uint64_t t =
                static_cast<std::uint64_t>(x[i]) + (i < y.size() ? y[i] : 0) + carry;
            r[i] = static_cast<std::uint32_t>(t);
            carry = t >> 32;
        }
        r[x.size()] = static_cast<std::uint32_t>(carry);
        trim(r);
        return r;
    }
    // |a| >= |b|
    static std::vector<std::uint32_t> sub_mag(const std::vector<std::uint32_t> &a,
                                              const std::vector<std::uint32_t> &b) {
        std::vector<std::uint32_t> r(a.size(), 0);
        std::int64_t borrow = 0;
        for (std::size_t i = 0; i < a.size(); ++i) {
            std::int64_t t = static_cast<std::int64_t>(a[i]) - (i < b.size() ? b[i] : 0) - borrow;
            borrow = t < 0 ? 1 : 0;
            if (t < 0) {
                t += std::int64_t{1} << 32;
            }
            r[i] = static_cast<std::uint32_t>(t);
        }
        trim(r);
        return r;
    }
    // Knuth, TAOCP vol. 2, 4.3.1 Algorithm D (in the form of Warren, Hacker's Delight, divmnu).
    static void divmod_mag(const std::vector<std::uint32_t> &u, const std::vector<std::uint32_t> &v,
                           std::vector<std::uint32_t> &q, std::vector<std::uint32_t> &r) {
        q.clear();
        r.clear();
        if (cmp_mag(u, v) < 0) {
            r = u;
            return;
        }
        const std::size_t n = v.size();
        const std::size_t m = u.size();
        if (n == 1) {
            q.assign(m, 0);
            std::uint64_t rem = 0;
            for (std::size_t j = m; j-- > 0;) {
                const std::uint64_t cur = (rem << 32) | u[j];
                q[j] = static_cast<std::uint32_t>(cur / v[0]);
                rem = cur % v[0];
            }
            trim(q);
            if (rem != 0) {
                r.push_back(static_cast<std::uint32_t>(rem));
            }
            return;
        }
        const int s = std::countl_zero(v[n - 1]);
        std::vector<std::uint32_t> vn(n), un(m + 1);
        for (std::size_t i = n - 1; i > 0; --i) {
            vn[i] = s == 0 ? v[i] : (v[i] << s) | (v[i - 1] >> (32 - s));
        }
        vn[0] = v[0] << s;
        un[m] = s == 0 ? 0 : u[m - 1] >> (32 - s);
        for (std::size_t i = m - 1; i > 0; --i) {
            un[i] = s == 0 ? u[i] : (u[i] << s) | (u[i - 1] >> (32 - s));
        }
        un[0] = u[0] << s;
        q.assign(m - n + 1, 0);
        constexpr std::uint64_t kB = std::uint64_t{1} << 32;
        for (std::size_t jj = m - n + 1; jj-- > 0;) {
            const std::size_t j = jj;
            const std::uint64_t num = (static_cast<std::uint64_t>(un[j + n]) << 32) | un[j + n - 1];
            std::uint64_t qhat = num / vn[n - 1];
            std::uint64_t rhat = num % vn[n - 1];
            while (qhat >= kB || qhat * vn[n - 2] > ((rhat << 32) | un[j + n - 2])) {
                --qhat;
                rhat += vn[n - 1];
                if (rhat >= kB) {
                    break;
                }
            }
            std::int64_t k = 0;
            std::int64_t t = 0;
            for (std::size_t i = 0; i < n; ++i) {
                const std::uint64_t p = qhat * vn[i];
                t = static_cast<std::int64_t>(un[i + j]) - k -
                    static_cast<std::int64_t>(p & 0xFFFFFFFFu);
                un[i + j] = static_cast<std::uint32_t>(t);
                k = static_cast<std::int64_t>(p >> 32) - (t >> 32);
            }
            t = static_cast<std::int64_t>(un[j + n]) - k;
            un[j + n] = static_cast<std::uint32_t>(t);
            q[j] = static_cast<std::uint32_t>(qhat);
            if (t < 0) {
                q[j] -= 1;
                std::uint64_t c = 0;
                for (std::size_t i = 0; i < n; ++i) {
                    const std::uint64_t tt = static_cast<std::uint64_t>(un[i + j]) + vn[i] + c;
                    un[i + j] = static_cast<std::uint32_t>(tt);
                    c = tt >> 32;
                }
                un[j + n] = static_cast<std::uint32_t>(static_cast<std::uint64_t>(un[j + n]) + c);
            }
        }
        trim(q);
        r.assign(n, 0);
        for (std::size_t i = 0; i < n; ++i) {
            r[i] =
                s == 0 ? un[i] : (un[i] >> s) | (i + 1 < un.size() ? (un[i + 1] << (32 - s)) : 0);
        }
        trim(r);
    }
};

/// A dyadic rational mant * 2^exp (every finite double is one).
struct Dyadic {
    BigInt mant;
    std::int64_t exp = 0;
};

/// Decodes a finite double from its bit pattern (the oracle's own decoder). Non-finite inputs
/// abort: the oracle is only asked about finite data.
inline Dyadic decode(double v) {
    const auto bits = std::bit_cast<std::uint64_t>(v);
    const bool neg = (bits >> 63) != 0;
    const auto biased = static_cast<std::int64_t>((bits >> 52) & 0x7FF);
    std::uint64_t frac = bits & ((std::uint64_t{1} << 52) - 1);
    if (biased == 0x7FF) {
        std::abort();
    }
    std::int64_t e = -1074;
    if (biased != 0) {
        frac |= std::uint64_t{1} << 52;
        e = biased - 1075;
    }
    return {BigInt::from_u64(frac, neg), e};
}

/// x 2^ex vs y 2^ey, exactly.
inline int cmp_scaled(const BigInt &x, std::int64_t ex, const BigInt &y, std::int64_t ey) {
    const std::int64_t e = std::min(ex, ey);
    return cmp(x.shl(ex - e), y.shl(ey - e));
}

/// A set of doubles brought to one integer scale: value_i = ints[i] * 2^e0.
struct Scaled {
    std::vector<BigInt> ints;
    std::int64_t e0 = 0;
};
inline Scaled to_common_scale(const std::vector<double> &v) {
    std::vector<Dyadic> d;
    d.reserve(v.size());
    std::int64_t e0 = 0;
    bool any = false;
    for (double x : v) {
        d.push_back(decode(x));
        if (!d.back().mant.is_zero()) {
            e0 = any ? std::min(e0, d.back().exp) : d.back().exp;
            any = true;
        }
    }
    Scaled s;
    s.e0 = e0;
    for (const auto &x : d) {
        s.ints.push_back(x.mant.is_zero() ? BigInt() : x.mant.shl(x.exp - e0));
    }
    return s;
}

using IntMatrix = std::vector<std::vector<BigInt>>;

/// M (symmetric, integer) is positive semidefinite, exactly: fraction-free symmetric elimination
/// (Bareiss) with diagonal pivoting. Each eliminated entry is a positive multiple of the Schur
/// complement's, so a negative diagonal refutes, and a remaining block with zero diagonal is PSD
/// iff it is zero.
inline bool is_psd(IntMatrix m) {
    const std::size_t n = m.size();
    std::vector<std::size_t> rest(n);
    for (std::size_t i = 0; i < n; ++i) {
        rest[i] = i;
    }
    BigInt prev(1);
    while (!rest.empty()) {
        std::size_t pick = rest.size();
        for (std::size_t t = 0; t < rest.size(); ++t) {
            const int sg = m[rest[t]][rest[t]].sign();
            if (sg < 0) {
                return false;
            }
            if (sg > 0 && pick == rest.size()) {
                pick = t;
            }
        }
        if (pick == rest.size()) {
            for (std::size_t i : rest) {
                for (std::size_t j : rest) {
                    if (!m[i][j].is_zero()) {
                        return false;
                    }
                }
            }
            return true;
        }
        const std::size_t p = rest[pick];
        rest.erase(rest.begin() + static_cast<std::ptrdiff_t>(pick));
        const BigInt piv = m[p][p];
        for (std::size_t a = 0; a < rest.size(); ++a) {
            for (std::size_t b = a; b < rest.size(); ++b) {
                const std::size_t i = rest[a];
                const std::size_t j = rest[b];
                m[i][j] = BigInt::div_exact(piv * m[i][j] - m[i][p] * m[p][j], prev);
                m[j][i] = m[i][j];
            }
        }
        prev = piv;
    }
    return true;
}

/// The exact least-squares facts for A (n x m, column-major doubles) and a candidate a:
/// rank, d*^2 = dist(a, range A)^2 as num / den * 2^(2 e0) (den > 0), and, when A has full column
/// rank, ||c*||^2 = cnum / cden (c* = A^+ a; scale-free).
struct Projection {
    std::size_t rank = 0;
    bool full_rank = false;
    BigInt d2_num, d2_den; // d*^2 = d2_num / d2_den * 2^(2 e0)
    std::int64_t e0 = 0;
    BigInt c2_num, c2_den; // ||c*||^2 = c2_num / c2_den   (full rank only)
};

inline Projection project(const std::vector<double> &a_colmajor, std::size_t n, std::size_t m,
                          const std::vector<double> &cand) {
    std::vector<double> all = a_colmajor;
    all.insert(all.end(), cand.begin(), cand.end());
    const Scaled s = to_common_scale(all);
    auto ai = [&](std::size_t i, std::size_t k) -> const BigInt & { return s.ints[k * n + i]; };
    auto ci = [&](std::size_t i) -> const BigInt & { return s.ints[m * n + i]; };
    // Bordered Gram matrix [[A^T A, A^T a], [a^T A, a^T a]], integer at scale 2^(2 e0).
    IntMatrix g(m + 1, std::vector<BigInt>(m + 2));
    for (std::size_t k = 0; k <= m; ++k) {
        for (std::size_t l = k; l <= m; ++l) {
            BigInt acc;
            for (std::size_t i = 0; i < n; ++i) {
                const BigInt &x = k < m ? ai(i, k) : ci(i);
                const BigInt &y = l < m ? ai(i, l) : ci(i);
                if (!x.is_zero() && !y.is_zero()) {
                    acc = acc + x * y;
                }
            }
            g[k][l] = acc;
            g[l][k] = acc;
        }
    }
    Projection pr;
    pr.e0 = s.e0;
    // Symmetric Bareiss over the first m indices with zero-pivot skipping (A^T A is PSD: a zero
    // Schur diagonal means a zero Schur row, i.e. a dependent column), the border carried along.
    IntMatrix w = g;
    std::vector<std::size_t> rest;
    for (std::size_t i = 0; i <= m; ++i) {
        rest.push_back(i);
    }
    BigInt prev(1);
    std::vector<std::size_t> order;
    bool progress = true;
    while (progress) {
        progress = false;
        for (std::size_t t = 0; t < rest.size(); ++t) {
            const std::size_t p = rest[t];
            if (p == m || w[p][p].is_zero()) {
                continue;
            }
            rest.erase(rest.begin() + static_cast<std::ptrdiff_t>(t));
            const BigInt piv = w[p][p];
            for (std::size_t a = 0; a < rest.size(); ++a) {
                for (std::size_t b = a; b < rest.size(); ++b) {
                    const std::size_t i = rest[a];
                    const std::size_t j = rest[b];
                    w[i][j] = BigInt::div_exact(piv * w[i][j] - w[i][p] * w[p][j], prev);
                    w[j][i] = w[i][j];
                }
            }
            prev = piv;
            order.push_back(p);
            progress = true;
            break;
        }
    }
    pr.rank = order.size();
    pr.full_rank = pr.rank == m;
    pr.d2_num = w[m][m];
    pr.d2_den = prev;
    if (!pr.full_rank) {
        return pr;
    }
    // Full rank: one-sided Bareiss on [A^T A | A^T a] in natural order (all leading minors are
    // positive), then fraction-free back substitution y_i = det * c*_i (integers, by Cramer).
    IntMatrix u(m, std::vector<BigInt>(m + 1));
    for (std::size_t i = 0; i < m; ++i) {
        for (std::size_t j = 0; j < m; ++j) {
            u[i][j] = g[i][j];
        }
        u[i][m] = g[i][m];
    }
    BigInt pv(1);
    for (std::size_t k = 0; k < m; ++k) {
        for (std::size_t i = k + 1; i < m; ++i) {
            for (std::size_t j = k + 1; j <= m; ++j) {
                u[i][j] = BigInt::div_exact(u[k][k] * u[i][j] - u[i][k] * u[k][j], pv);
            }
            u[i][k] = BigInt();
        }
        pv = u[k][k];
    }
    const BigInt det = m == 0 ? BigInt(1) : u[m - 1][m - 1];
    std::vector<BigInt> y(m);
    for (std::size_t ii = m; ii-- > 0;) {
        BigInt acc = det * u[ii][m];
        for (std::size_t j = ii + 1; j < m; ++j) {
            acc = acc - u[ii][j] * y[j];
        }
        y[ii] = BigInt::div_exact(acc, u[ii][ii]);
    }
    BigInt c2;
    for (const auto &yi : y) {
        c2 = c2 + yi * yi;
    }
    pr.c2_num = c2;
    pr.c2_den = det * det;
    return pr;
}

/// q >= 0 double:  q^2 <= num/den * 2^(2 e0)  (den > 0, num >= 0).
inline bool sq_le_ratio(double q, const BigInt &num, const BigInt &den, std::int64_t e0) {
    const Dyadic d = decode(q);
    return cmp_scaled(d.mant * d.mant * den, 2 * d.exp, num, 2 * e0) <= 0;
}
/// q >= 0 double:  q^2 >= num/den * 2^(2 e0).
inline bool sq_ge_ratio(double q, const BigInt &num, const BigInt &den, std::int64_t e0) {
    const Dyadic d = decode(q);
    return cmp_scaled(d.mant * d.mant * den, 2 * d.exp, num, 2 * e0) >= 0;
}
/// sigma > 0 double: A^T A - sigma^2 I is PSD (A n x m, column-major).
inline bool gram_minus_sigma2_psd(const std::vector<double> &a_colmajor, std::size_t n,
                                  std::size_t m, double sigma) {
    const Scaled s = to_common_scale(a_colmajor);
    const Dyadic ds = decode(sigma);
    const std::int64_t ea = 2 * s.e0;
    const std::int64_t es = 2 * ds.exp;
    const std::int64_t e = std::min(ea, es);
    const BigInt s2 = (ds.mant * ds.mant).shl(es - e);
    IntMatrix g(m, std::vector<BigInt>(m));
    for (std::size_t k = 0; k < m; ++k) {
        for (std::size_t l = k; l < m; ++l) {
            BigInt acc;
            for (std::size_t i = 0; i < n; ++i) {
                const BigInt &x = s.ints[k * n + i];
                const BigInt &y = s.ints[l * n + i];
                if (!x.is_zero() && !y.is_zero()) {
                    acc = acc + x * y;
                }
            }
            acc = acc.shl(ea - e);
            if (k == l) {
                acc = acc - s2;
            }
            g[k][l] = acc;
            g[l][k] = acc;
        }
    }
    return is_psd(std::move(g));
}

/// Exact sum of squares of doubles, as mant * 2^exp.
inline Dyadic sum_squares_exact(const std::vector<double> &v) {
    const Scaled s = to_common_scale(v);
    BigInt acc;
    for (const auto &x : s.ints) {
        acc = acc + x * x;
    }
    return {acc, 2 * s.e0};
}

/// Exact real value of an elementary operation's result vs a double:  returns sign(z - (a o b))
/// for o in {+,-,*}, and for '/' sign(z*b - a) * sign(b).
inline int cmp_double_vs_op(double z, double a, double b, char op) {
    const Dyadic dz = decode(z), da = decode(a), db = decode(b);
    switch (op) {
    case '+':
    case '-': {
        const BigInt bm = op == '+' ? db.mant : -db.mant;
        const std::int64_t e = std::min({dz.exp, da.exp, db.exp});
        const BigInt lhs = dz.mant.shl(dz.exp - e);
        const BigInt rhs = da.mant.shl(da.exp - e) + bm.shl(db.exp - e);
        return cmp(lhs, rhs);
    }
    case '*':
        return cmp_scaled(dz.mant, dz.exp, da.mant * db.mant, da.exp + db.exp);
    case '/': {
        const int c = cmp_scaled(dz.mant * db.mant, dz.exp + db.exp, da.mant, da.exp);
        return db.mant.sign() < 0 ? -c : c;
    }
    default:
        std::abort();
    }
}

// ---- exact dyadic arithmetic (the descent-certificate statements) -----------------------------
// Every quantity those statements compare -- the model q(x) = g^T x + 1/2 x^T H x at stored
// doubles, slopes, curvatures, step deviations -- is a sum of products of doubles, hence a dyadic
// rational; these four operations and the comparison decide them exactly.

inline Dyadic dy_zero() { return {BigInt(), 0}; }
inline Dyadic dy_add(const Dyadic &a, const Dyadic &b) {
    if (a.mant.is_zero()) {
        return b;
    }
    if (b.mant.is_zero()) {
        return a;
    }
    const std::int64_t e = std::min(a.exp, b.exp);
    return {a.mant.shl(a.exp - e) + b.mant.shl(b.exp - e), e};
}
inline Dyadic dy_neg(const Dyadic &a) { return {-a.mant, a.exp}; }
inline Dyadic dy_sub(const Dyadic &a, const Dyadic &b) { return dy_add(a, dy_neg(b)); }
inline Dyadic dy_mul(const Dyadic &a, const Dyadic &b) { return {a.mant * b.mant, a.exp + b.exp}; }
inline Dyadic dy_abs(const Dyadic &a) { return {a.mant.abs(), a.exp}; }
inline int dy_sign(const Dyadic &a) { return a.mant.sign(); }
/// sign(a - b), exactly.
inline int dy_cmp(const Dyadic &a, const Dyadic &b) { return dy_sign(dy_sub(a, b)); }
/// floor(log2 |a|) for a != 0.
inline std::int64_t dy_log2_floor(const Dyadic &a) { return a.mant.bit_length() - 1 + a.exp; }

} // namespace cert_oracle
