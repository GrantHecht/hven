// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// farkas_verifier.cpp -- the exact Farkas verifier (detail/qp/kernel/farkas_verifier.h).
//
// No floating-point operation decides anything here. Every classification (NaN, infinity, sign,
// zero) and every comparison (|l_j| < infinite_bound, l_j > u_j) is made on the IEEE-754 bit
// patterns as integers, and the sums are formed by detail::ExactAccumulator, which decodes its
// factors from their bits and adds them in integer arithmetic. The TU is therefore immune to the
// project's fast-math flags (including a finite-math-only mode, under which std::isnan and
// comparisons with NaN may be folded away) and to the caller's floating-point environment; it is
// compiled under the target's ordinary flags. The one rounded output, the reported gap, is rounded
// by ExactAccumulator::value() in its own strict TU, under FpEnvGuard (round to nearest, no
// flush-to-zero) so that it, too, is independent of the caller's environment.

#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <type_traits>
#include <vector>

#include <fmt/format.h>

#include <hven/detail/qp/kernel/farkas_verifier.h>
#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/walk/exact_sum.h>

namespace hven::detail::cert {

namespace {

// ---- bit-level classification of binary64 values (no floating-point operation) -------------
//
// Every value is LOADED AS AN INTEGER (std::memcpy from its storage into a std::uint64_t), never
// as a double that is then reinterpreted. That matters: given a double value, the optimizer may
// legally rewrite a test on its bit pattern ("magnitude bits == 0", "magnitude < that of B") as a
// floating-point comparison, which a flush-to-zero / denormals-are-zero environment then answers
// differently for subnormals (observed with clang under the project's fast-math flags: a
// subnormal multiplier read as zero changed a verdict). An integer loaded from memory carries no
// floating-point type for such a rewrite to apply to.

constexpr std::uint64_t kSignBit = std::uint64_t{1} << 63;
constexpr std::uint64_t kMagMask = ~kSignBit;
constexpr std::uint64_t kExpMask = std::uint64_t{0x7FF} << 52;

std::uint64_t load_bits(const double *p) {
    std::uint64_t b = 0;
    std::memcpy(&b, p, sizeof b);
    return b;
}
std::uint64_t magnitude(std::uint64_t b) { return b & kMagMask; }
bool is_nan(std::uint64_t b) { return magnitude(b) > kExpMask; }
bool is_inf(std::uint64_t b) { return magnitude(b) == kExpMask; }
bool is_non_finite(std::uint64_t b) { return magnitude(b) >= kExpMask; }
bool is_zero(std::uint64_t b) { return magnitude(b) == 0; }
bool sign_set(std::uint64_t b) { return (b & kSignBit) != 0; }
/// v > 0 (v not NaN).
bool is_positive(std::uint64_t b) { return !sign_set(b) && !is_zero(b); }
/// v < 0 (v not NaN; -0.0 is not negative).
bool is_negative(std::uint64_t b) { return sign_set(b) && !is_zero(b); }
/// |v| < |w| for v, w not NaN: magnitude bit patterns of non-negative doubles are ordered as the
/// values they encode (infinity included).
bool abs_less(std::uint64_t v, std::uint64_t w) { return magnitude(v) < magnitude(w); }
/// A key whose unsigned order is the numeric order of non-NaN doubles, with -0.0 == +0.0.
std::uint64_t order_key(std::uint64_t b) {
    if ((b & kMagMask) == 0) {
        return kSignBit; // both zeros
    }
    return (b & kSignBit) != 0 ? ~b : (b | kSignBit);
}
/// a > b for a, b not NaN.
bool greater(std::uint64_t a, std::uint64_t b) { return order_key(a) > order_key(b); }

// ---- structural validation (throws) ---------------------------------------------------------

std::size_t row_count(const CsrView &m, Index r) {
    const auto rs = static_cast<std::size_t>(r);
    const long long cnt = m.inner_nnz != nullptr ? static_cast<long long>(m.inner_nnz[rs])
                                                 : static_cast<long long>(m.outer[rs + 1]) -
                                                       static_cast<long long>(m.outer[rs]);
    return static_cast<std::size_t>(cnt);
}

void validate_view(const CsrView &m, const char *name, Index n) {
    if (m.rows < 0 || m.cols < 0 || m.rows > INT_MAX || m.cols > INT_MAX) {
        throw std::invalid_argument(
            fmt::format("verify_farkas_exact: {} has dimensions {} x {} (each must be in [0, {}])",
                        name, m.rows, m.cols, INT_MAX));
    }
    if (m.cols != n) {
        throw std::invalid_argument(fmt::format(
            "verify_farkas_exact: {} has {} columns but the box has {} entries", name, m.cols, n));
    }
    if (m.rows == 0) {
        return;
    }
    if (m.outer == nullptr) {
        throw std::invalid_argument(fmt::format(
            "verify_farkas_exact: {} has {} rows and a null outer index", name, m.rows));
    }
    for (Index r = 0; r < m.rows; ++r) {
        const auto rs = static_cast<std::size_t>(r);
        const long long start = m.outer[rs];
        const long long next = m.outer[rs + 1];
        const long long cnt =
            m.inner_nnz != nullptr ? static_cast<long long>(m.inner_nnz[rs]) : next - start;
        if (start < 0 || cnt < 0 || next < start || start + cnt > next) {
            throw std::invalid_argument(fmt::format(
                "verify_farkas_exact: {} row {} is malformed (outer[{}] = {}, outer[{}] = {}, "
                "count {})",
                name, r, r, start, r + 1, next, cnt));
        }
        if (cnt > 0 && (m.inner == nullptr || m.values == nullptr)) {
            throw std::invalid_argument(fmt::format(
                "verify_farkas_exact: {} row {} holds {} entries but inner or values is null", name,
                r, cnt));
        }
        for (long long k = start; k < start + cnt; ++k) {
            const int c = m.inner[static_cast<std::size_t>(k)];
            if (c < 0 || c >= m.cols) {
                throw std::invalid_argument(
                    fmt::format("verify_farkas_exact: {} row {} holds column index {} (n = {})",
                                name, r, c, m.cols));
            }
        }
    }
}

void validate_size(std::size_t got, Index want, const char *what, const char *of) {
    if (got != static_cast<std::size_t>(want)) {
        throw std::invalid_argument(fmt::format(
            "verify_farkas_exact: {} has {} entries but {} has {} rows", what, got, of, want));
    }
}

// ---- value validation (a verdict, not an exception) -----------------------------------

bool view_values_finite(const CsrView &m) {
    for (Index r = 0; r < m.rows; ++r) {
        const auto start = static_cast<std::size_t>(m.outer[static_cast<std::size_t>(r)]);
        const std::size_t cnt = row_count(m, r);
        for (std::size_t k = start; k < start + cnt; ++k) {
            if (is_non_finite(load_bits(m.values + k))) {
                return false;
            }
        }
    }
    return true;
}

bool span_finite(std::span<const double> v) {
    for (const double &x : v) {
        if (is_non_finite(load_bits(&x))) {
            return false;
        }
    }
    return true;
}

FarkasReading refused(FarkasRefusal why, Index column = -1) {
    FarkasReading r;
    r.verdict = FarkasVerdict::kInvalidInput;
    r.refusal = why;
    r.column = column;
    return r;
}

} // namespace

CsrView csr_view(const SpMatRM &a) {
    static_assert(std::is_same_v<SpMatRM::StorageIndex, int>,
                  "CsrView reads Eigen's int storage indices");
    CsrView v;
    v.rows = a.rows();
    v.cols = a.cols();
    v.outer = a.outerIndexPtr();
    v.inner = a.innerIndexPtr();
    v.values = a.valuePtr();
    v.inner_nnz = a.isCompressed() ? nullptr : a.innerNonZeroPtr();
    return v;
}

FarkasReading verify_farkas_exact(const FarkasInput &in) {
    // Structure first: sizes and the two views (programming errors, thrown).
    const auto n = static_cast<Index>(in.lower.size());
    if (in.upper.size() != in.lower.size()) {
        throw std::invalid_argument(
            fmt::format("verify_farkas_exact: the box has {} lower and {} upper entries",
                        in.lower.size(), in.upper.size()));
    }
    validate_view(in.ae, "A_E", n);
    validate_view(in.ai, "A_I", n);
    validate_size(in.be.size(), in.ae.rows, "b_E", "A_E");
    validate_size(in.y_e.size(), in.ae.rows, "y_E", "A_E");
    validate_size(in.bi.size(), in.ai.rows, "b_I", "A_I");
    validate_size(in.y_i.size(), in.ai.rows, "y_I", "A_I");

    // Validity of the values.
    const std::uint64_t big = load_bits(&in.infinite_bound);
    const std::uint64_t margin = load_bits(&in.margin);
    if (is_nan(big) || !is_positive(big)) {
        return refused(FarkasRefusal::kInvalidInfiniteBound);
    }
    if (is_non_finite(margin) || is_negative(margin)) {
        return refused(FarkasRefusal::kInvalidMargin);
    }
    if (!view_values_finite(in.ae) || !view_values_finite(in.ai) || !span_finite(in.be) ||
        !span_finite(in.bi) || !span_finite(in.y_e) || !span_finite(in.y_i)) {
        return refused(FarkasRefusal::kNonFiniteData);
    }
    for (Index j = 0; j < n; ++j) {
        const std::uint64_t l = load_bits(&in.lower[static_cast<std::size_t>(j)]);
        const std::uint64_t u = load_bits(&in.upper[static_cast<std::size_t>(j)]);
        if (is_nan(l) || is_nan(u) || (is_inf(l) && !sign_set(l)) || (is_inf(u) && sign_set(u))) {
            return refused(FarkasRefusal::kNonFiniteBox, j);
        }
        // The crossed-sides rule: both processed sides finite and l > u.
        if (abs_less(l, big) && abs_less(u, big) && greater(l, u)) {
            return refused(FarkasRefusal::kCrossedSides, j);
        }
    }

    // The columns of [A_E; A_I] restricted to the entries whose multiplier is nonzero after the
    // clip (a zero multiplier contributes an exact zero to w_j and to S): a counting sort of the
    // (a_ij, y_i) pairs by column.
    std::vector<std::size_t> start(static_cast<std::size_t>(n) + 1, 0);
    const auto for_each_entry = [&](const auto &f) {
        const auto rows = [&](const CsrView &m, std::span<const double> y, bool clip) {
            for (Index r = 0; r < m.rows; ++r) {
                const std::uint64_t yb = load_bits(&y[static_cast<std::size_t>(r)]);
                if (is_zero(yb) || (clip && sign_set(yb))) {
                    continue;
                }
                const double yr = y[static_cast<std::size_t>(r)];
                const auto s0 = static_cast<std::size_t>(m.outer[static_cast<std::size_t>(r)]);
                const std::size_t cnt = row_count(m, r);
                for (std::size_t k = s0; k < s0 + cnt; ++k) {
                    f(static_cast<std::size_t>(m.inner[k]), m.values[k], yr);
                }
            }
        };
        rows(in.ae, in.y_e, /*clip=*/false);
        rows(in.ai, in.y_i, /*clip=*/true);
    };
    for_each_entry([&](std::size_t j, double, double) { ++start[j + 1]; });
    for (std::size_t j = 0; j < static_cast<std::size_t>(n); ++j) {
        start[j + 1] += start[j];
    }
    std::vector<double> a_col(start.back());
    std::vector<double> y_col(start.back());
    {
        std::vector<std::size_t> fill(start.begin(), start.end() - 1);
        for_each_entry([&](std::size_t j, double a, double y) {
            a_col[fill[j]] = a;
            y_col[fill[j]] = y;
            ++fill[j];
        });
    }

    // Steps 4 and 5: per column the exact sign of w_j picks the side; S accumulates the triple
    // products a_ij y_i c_j, then minus y'b, minus T.
    ExactAccumulator col;
    ExactAccumulator total;
    for (std::size_t j = 0; j < static_cast<std::size_t>(n); ++j) {
        if (start[j] == start[j + 1]) {
            continue;
        }
        col.clear();
        for (std::size_t k = start[j]; k < start[j + 1]; ++k) {
            col.add_product({a_col[k], y_col[k]});
        }
        const ExactSign s = col.sign();
        if (s == ExactSign::kRefused) {
            return refused(
                FarkasRefusal::kNonFiniteData); // unreachable once the values are validated
        }
        if (s == ExactSign::kZero) {
            continue;
        }
        const double &c = s == ExactSign::kPositive ? in.lower[j] : in.upper[j];
        if (!abs_less(load_bits(&c), big)) {
            FarkasReading r;
            r.verdict = FarkasVerdict::kNotCertified;
            r.refusal = FarkasRefusal::kAbsentSide;
            r.column = static_cast<Index>(j);
            return r; // the minimum over the box is -inf
        }
        for (std::size_t k = start[j]; k < start[j + 1]; ++k) {
            total.add_product({a_col[k], y_col[k], c});
        }
    }
    for (std::size_t i = 0; i < in.be.size(); ++i) {
        total.add_product({in.y_e[i], in.be[i]}, /*negate=*/true);
    }
    for (std::size_t i = 0; i < in.bi.size(); ++i) {
        if (is_positive(load_bits(&in.y_i[i]))) {
            total.add_product({in.y_i[i], in.bi[i]}, /*negate=*/true);
        }
    }
    total.add_product({in.margin}, /*negate=*/true);
    const ExactSign gs = total.sign();
    if (gs == ExactSign::kRefused) {
        return refused(FarkasRefusal::kNonFiniteData); // unreachable once the values are validated
    }
    FarkasReading r;
    r.verdict =
        gs == ExactSign::kPositive ? FarkasVerdict::kCertified : FarkasVerdict::kNotCertified;
    {
        // The rounding of the reported gap (to nearest; a gap past the double range reads +-inf)
        // is made in the IEEE default environment: under a directed rounding mode an overflowing
        // result would read +-DBL_MAX, and under flush-to-zero a subnormal one would read 0.
        const FpEnvGuard env;
        r.gap = total.value();
    }
    return r;
}

} // namespace hven::detail::cert
