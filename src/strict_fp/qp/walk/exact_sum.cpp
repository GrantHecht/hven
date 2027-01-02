// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>

#include <hven/detail/qp/walk/exact_sum.h>

// Error-free transformations are destroyed by reassociation and by contraction. The build compiles
// this TU strict (src/CMakeLists.txt) and the pragmas below hold it strict in every target that
// carries it; tests/qp/test_exact_sum.cpp proves the result (1e16 + 1 - 1e16 and random exactness).
#if defined(__clang__)
// File-scope strictness that holds in every target that compiles this TU (the production library
// and the HVEN_TESTING object library alike), whatever the target's own FP flags are.
#pragma float_control(precise, on)
#pragma clang fp contract(off)
#pragma clang fp reassociate(off)
#endif

namespace hven::detail {

void ExactSum::clear() {
    comp_.clear();
    refused_ = false;
}

void ExactSum::add(double v) {
    if (refused_) {
        return;
    }
    if (!std::isfinite(v)) {
        refused_ = true;
        return;
    }
    if (v == 0.0) {
        return;
    }
    // Shewchuk's Grow-Expansion with zero elimination; TwoSum is Knuth's six-operation form.
    std::size_t kept = 0;
    double q = v;
    for (std::size_t i = 0; i < comp_.size(); ++i) {
        const double e = comp_[i];
        const double s = q + e;
        const double bb = s - q;
        const double err = (q - (s - bb)) + (e - bb);
        if (!std::isfinite(s)) {
            refused_ = true;
            return;
        }
        q = s;
        if (err != 0.0) {
            comp_[kept++] = err;
        }
    }
    comp_.resize(kept);
    if (q != 0.0) {
        comp_.push_back(q);
    }
}

void ExactSum::add_product(double a, double y) {
    if (refused_) {
        return;
    }
    if (a == 0.0 || y == 0.0) {
        return;
    }
    const double p = a * y;
    if (!std::isfinite(p) || std::abs(p) < kMinProduct) {
        refused_ = true; // overflow, or underflow where the TwoProduct error term is inexact
        return;
    }
    const double err = std::fma(a, y, -p);
    add(p);
    add(err);
}

ExactSign ExactSum::sign() const noexcept {
    if (refused_) {
        return ExactSign::kRefused;
    }
    if (comp_.empty()) {
        return ExactSign::kZero;
    }
    return comp_.back() > 0.0 ? ExactSign::kPositive : ExactSign::kNegative;
}

// ---- ExactAccumulator (integer arithmetic only) -------------------------------------------------

namespace {
struct Decoded {
    bool neg = false;
    std::uint64_t m = 0; // < 2^53
    int e = 0;           // value = (neg ? -1 : 1) * m * 2^e
};
// A finite double's exact integer form, read from its bits (no floating-point operation, so no
// FP mode -- flush-to-zero, denormals-are-zero, contraction -- can change it).
bool decode(double v, Decoded &d) {
    const auto bits = std::bit_cast<std::uint64_t>(v);
    const auto biased = static_cast<int>((bits >> 52) & 0x7FFu);
    const std::uint64_t frac = bits & ((std::uint64_t{1} << 52) - 1);
    if (biased == 0x7FF) {
        return false; // inf or NaN
    }
    d.neg = (bits >> 63) != 0;
    if (biased == 0) {
        d.m = frac;
        d.e = -1074;
    } else {
        d.m = frac | (std::uint64_t{1} << 52);
        d.e = biased - 1075;
    }
    return true;
}
// p (n32 base-2^32 digits, little-endian) *= m (< 2^53): n32 grows by at most 2.
void mul_digits(std::uint32_t *p, int &n32, std::uint64_t m) {
    const std::uint64_t lo = m & 0xFFFFFFFFu;
    const std::uint64_t hi = m >> 32;
    std::uint32_t out[8] = {};
    for (int i = 0; i < n32; ++i) {
        // out[i..] += p[i] * lo + (p[i] * hi) << 32, with explicit carries.
        std::uint64_t c = static_cast<std::uint64_t>(p[i]) * lo;
        for (int k = i; c != 0; ++k) {
            const std::uint64_t s = static_cast<std::uint64_t>(out[k]) + (c & 0xFFFFFFFFu);
            out[k] = static_cast<std::uint32_t>(s);
            c = (c >> 32) + (s >> 32);
        }
        c = static_cast<std::uint64_t>(p[i]) * hi;
        for (int k = i + 1; c != 0; ++k) {
            const std::uint64_t s = static_cast<std::uint64_t>(out[k]) + (c & 0xFFFFFFFFu);
            out[k] = static_cast<std::uint32_t>(s);
            c = (c >> 32) + (s >> 32);
        }
    }
    n32 += 2;
    for (int i = 0; i < n32; ++i) {
        p[i] = out[i];
    }
}
} // namespace

void ExactAccumulator::clear() {
    for (int k = lo_; k <= hi_; ++k) {
        d_[static_cast<std::size_t>(k)] = 0;
    }
    lo_ = kDigits;
    hi_ = -1;
    pending_ = 0;
    refused_ = false;
}

void ExactAccumulator::add_product(std::initializer_list<double> factors, bool negate) {
    if (refused_) {
        return;
    }
    if (factors.size() == 0 || factors.size() > 3) {
        refused_ = true; // the digit buffers below hold a product of at most three factors
        return;
    }
    std::uint32_t p[8] = {1, 0, 0, 0, 0, 0, 0, 0};
    int n32 = 1;
    int e = 0;
    bool neg = negate;
    bool zero = false;
    for (const double v : factors) {
        Decoded d;
        if (!decode(v, d)) {
            refused_ = true; // a non-finite factor (0 * inf included): no exact value
            return;
        }
        if (d.m == 0) {
            zero = true;
            continue;
        }
        neg = neg != d.neg;
        e += d.e;
        mul_digits(p, n32, d.m);
    }
    if (zero) {
        return; // an exact zero product
    }
    // value = p * 2^e; place it at digit q, bit r: 2^e = 2^(32 q + r) * 2^kMinExp.
    const int s = e - kMinExp;
    const int q = s / 32;
    const int r = s % 32;
    std::uint32_t sh[9] = {};
    for (int i = 0; i < n32; ++i) {
        const std::uint64_t v = static_cast<std::uint64_t>(p[i]) << r;
        sh[i] |= static_cast<std::uint32_t>(v);
        sh[i + 1] |= static_cast<std::uint32_t>(v >> 32);
    }
    for (int i = 0; i <= n32; ++i) {
        if (sh[i] == 0) {
            continue;
        }
        const int k = q + i;
        const auto dv = static_cast<std::int64_t>(sh[i]);
        d_[static_cast<std::size_t>(k)] += neg ? -dv : dv;
        lo_ = std::min(lo_, k);
        hi_ = std::max(hi_, k);
    }
    if (++pending_ >= kNormalizeEvery) {
        normalize();
    }
}

void ExactAccumulator::normalize() {
    pending_ = 0;
    if (hi_ < 0) {
        return;
    }
    constexpr std::int64_t kBase = std::int64_t{1} << 32;
    const auto step = [&](int k) {
        const std::int64_t v = d_[static_cast<std::size_t>(k)];
        const std::int64_t c = v >> 32;                  // C++20: arithmetic, floor(v / 2^32)
        d_[static_cast<std::size_t>(k)] = v - c * kBase; // in [0, 2^32)
        d_[static_cast<std::size_t>(k) + 1] += c;
    };
    for (int k = lo_; k < hi_; ++k) {
        step(k);
    }
    // The top digit keeps the sign; carry it upward until it is small.
    while (hi_ < kDigits - 1 && (d_[static_cast<std::size_t>(hi_)] >= (kBase >> 1) ||
                                 d_[static_cast<std::size_t>(hi_)] < -(kBase >> 1))) {
        step(hi_);
        ++hi_;
    }
}

ExactSign ExactAccumulator::sign() {
    if (refused_) {
        return ExactSign::kRefused;
    }
    normalize();
    // Every digit below hi_ is in [0, 2^32); the value's sign is the top digit's, or, with a zero
    // top digit, positive iff any lower digit is nonzero.
    for (int k = hi_; k >= lo_; --k) {
        const std::int64_t v = d_[static_cast<std::size_t>(k)];
        if (v != 0) {
            return v > 0 ? ExactSign::kPositive : ExactSign::kNegative;
        }
    }
    return ExactSign::kZero;
}

double ExactAccumulator::value(int shift) {
    const ExactSign sg = sign(); // normalizes: every digit below hi_ is in [0, 2^32)
    if (sg == ExactSign::kRefused) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    if (sg == ExactSign::kZero) {
        return 0.0;
    }
    // Sign-magnitude: |sum| in base-2^32 digits all in [0, 2^32), read from a copy (negating a
    // two's-complement-like digit string: complement every digit against the borrow chain).
    constexpr std::int64_t kBase = std::int64_t{1} << 32;
    const bool neg = sg == ExactSign::kNegative;
    std::array<std::int64_t, kDigits + 1> mag{};
    for (int k = lo_; k <= hi_; ++k) {
        mag[static_cast<std::size_t>(k)] =
            neg ? -d_[static_cast<std::size_t>(k)] : d_[static_cast<std::size_t>(k)];
    }
    int top = lo_;
    for (int k = lo_; k <= hi_; ++k) { // carry so every digit is in [0, 2^32)
        const std::int64_t v = mag[static_cast<std::size_t>(k)];
        const std::int64_t c = v >> 32;
        mag[static_cast<std::size_t>(k)] = v - c * kBase;
        mag[static_cast<std::size_t>(k) + 1] += c;
        if (mag[static_cast<std::size_t>(k)] != 0) {
            top = k;
        }
    }
    if (mag[static_cast<std::size_t>(hi_) + 1] != 0) {
        top = hi_ + 1; // cannot happen for a normalized positive sum; kept for safety
    }
    // Round |sum| ONCE, to nearest, ties to even, from the integer digits: the value is
    // mag * 2^kMinExp with mag in base 2^32. Its leading bit is at position msb; the result keeps
    // 53 bits from msb down, or fewer when that would reach below the subnormal quantum 2^-1074
    // (the quantum is then fixed at 2^-1074). The bit under the kept ones is the round bit, every
    // bit under that is the sticky bit. A carry out of the 53 bits (m = 2^53) is exact in the
    // ldexp, and a result past the largest double becomes infinity there. A shift moves the
    // quantum; a sum below half of it rounds to 0.
    const auto bit_at = [&](int pos) -> std::uint64_t {
        if (pos < 0) {
            return 0;
        }
        return (static_cast<std::uint64_t>(mag[static_cast<std::size_t>(pos / 32)]) >> (pos % 32)) &
               1u;
    };
    const auto any_below = [&](int pos) { // any set bit at a position < pos
        for (int k = 0; k < pos / 32 && k <= top; ++k) {
            if (mag[static_cast<std::size_t>(k)] != 0) {
                return true;
            }
        }
        if (pos / 32 <= top) {
            const std::uint64_t low =
                static_cast<std::uint64_t>(mag[static_cast<std::size_t>(pos / 32)]) &
                ((std::uint64_t{1} << (pos % 32)) - 1);
            return low != 0;
        }
        return false;
    };
    const int msb = 32 * top +
                    std::bit_width(static_cast<std::uint64_t>(mag[static_cast<std::size_t>(top)])) -
                    1;
    const int quantum_bit = -1074 - kMinExp - shift; // bit position of 2^-1074
    if (quantum_bit > msb + 1) {
        return neg ? -0.0 : 0.0;
    }
    const int qb = std::max(msb - 52, quantum_bit);
    std::uint64_t m = 0;
    for (int pos = msb; pos >= qb; --pos) {
        m = (m << 1) | bit_at(pos);
    }
    const bool round_bit = bit_at(qb - 1) != 0;
    const bool sticky = any_below(qb - 1);
    if (round_bit && (sticky || (m & 1u) != 0)) {
        ++m;
    }
    const double v = std::ldexp(static_cast<double>(m), qb + kMinExp + shift);
    return neg ? -v : v;
}

ExactPartsResult exact_parts(ExactAccumulator &sum, std::vector<double> &parts) {
    parts.clear();
    for (;;) {
        const ExactSign sign = sum.sign();
        if (sign == ExactSign::kRefused) {
            return ExactPartsResult::kRefused;
        }
        if (sign == ExactSign::kZero) {
            return ExactPartsResult::kExact;
        }
        const double v = sum.value();
        if (!std::isfinite(v)) {
            return ExactPartsResult::kRefused;
        }
        if (v == 0.0) {
            return ExactPartsResult::kShort;
        }
        parts.push_back(v);
        sum.add_product({v}, /*negate=*/true);
    }
}

} // namespace hven::detail
