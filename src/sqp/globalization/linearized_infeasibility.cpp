// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// linearized_infeasibility.cpp -- the exact check of
// detail/sqp/globalization/linearized_infeasibility.h.
//
// Every decision is the exact verifier's. What is computed here in ordinary doubles (the margin,
// the rounding of the weights, a distance before its check) can cost a proof but cannot make one.

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <limits>
#include <span>
#include <stdexcept>
#include <vector>

#include <fmt/format.h>

#include <hven/detail/qp/kernel/farkas_verifier.h>
#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/sqp/globalization/linearized_infeasibility.h>

namespace hven::detail {

namespace {

using RowMatrix = Eigen::SparseMatrix<double, Eigen::RowMajor>;

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kMax = std::numeric_limits<double>::max();
// 1024 unit roundoffs: rows of about 1000 terms (the header's MARGIN).
constexpr double kMarginFactor = 0x1p-43;

bool absent(double side) { return std::isinf(side); }

// The same number, read off the bits: a comparison of doubles in a flush-to-zero environment can
// call a subnormal number equal to 0. The shift drops the sign; what is above infinity is a NaN.
bool same_number(double a, double b) {
    constexpr std::uint64_t kInfShifted = std::uint64_t{0x7FF0'0000'0000'0000} << 1;
    const auto p = std::bit_cast<std::uint64_t>(a);
    const auto q = std::bit_cast<std::uint64_t>(b);
    return p == q ? (p << 1) <= kInfShifted : ((p | q) << 1) == 0;
}

bool same_point(const Vec &a, const Vec &b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (Eigen::Index j = 0; j < a.size(); ++j) {
        if (!same_number(a(j), b(j))) {
            return false;
        }
    }
    return true;
}

// [J, -J, J] in compressed rows.
struct TripledRows {
    std::vector<int> outer{0};
    std::vector<int> inner;
    std::vector<double> values;

    explicit TripledRows(const RowMatrix &a) {
        const auto n = static_cast<int>(a.cols());
        for (Eigen::Index r = 0; r < a.outerSize(); ++r) {
            for (int block = 0; block < 3; ++block) {
                for (RowMatrix::InnerIterator it(a, r); it; ++it) {
                    inner.push_back(static_cast<int>(it.col()) + block * n);
                    values.push_back(block == 1 ? -it.value() : it.value());
                }
            }
            outer.push_back(static_cast<int>(inner.size()));
        }
    }

    [[nodiscard]] cert::CsrView view(Eigen::Index n) const {
        cert::CsrView v;
        v.rows = static_cast<cert::Index>(outer.size()) - 1;
        v.cols = 3 * n;
        v.outer = outer.data();
        v.inner = inner.data();
        v.values = values.data();
        return v;
    }
};

std::span<const double> view(const Vec &v) {
    return {v.data(), static_cast<std::size_t>(v.size())};
}

// The right-hand sides of one block: moved from -c to the weak side, by the sign of the weight (its
// sign BIT: a subnormal weight has one too). Lowering c weakens a row of positive weight, raising
// it one of negative weight.
Vec weak_right_side(const Vec &c, const Vec &y) {
    // A flush of a subnormal number can have moved c by almost 2^-1022, or by almost 2^-1021 if
    // both numbers were flushed (then c is 0). Below 2^-969 the neighbours of c are not always as
    // far as that; from there on they are. So succ and pred see only normal numbers here, of which
    // they change the bit pattern in every environment.
    constexpr double kSmall = 0x1p-969;
    Vec b(c.size());
    for (Eigen::Index i = 0; i < c.size(); ++i) {
        const bool negative = std::signbit(y(i));
        if (std::abs(c(i)) < kSmall) {
            b(i) = negative ? -2.0 * kSmall : 2.0 * kSmall;
        } else {
            b(i) = negative ? cert::pred(-c(i)) : cert::succ(-c(i));
        }
    }
    return b;
}

void check_sizes(const LinearizedRows &rows, const Vec &lower, const Vec &upper) {
    const Eigen::Index n = rows.x.size();
    if (lower.size() != n || upper.size() != n || rows.Je.cols() != n || rows.Ji.cols() != n ||
        rows.Je.rows() != rows.ce.size() || rows.Ji.rows() != rows.ci.size()) {
        throw std::invalid_argument(fmt::format(
            "linearized rows: x has {} entries, the bounds {} and {}; the Jacobians are {} x {} "
            "and {} x {} for {} and {} values",
            n, lower.size(), upper.size(), rows.Je.rows(), rows.Je.cols(), rows.Ji.rows(),
            rows.Ji.cols(), rows.ce.size(), rows.ci.size()));
    }
    // The verifier's view has int offsets and column indices.
    constexpr std::int64_t kIntMax = std::numeric_limits<int>::max();
    if (3 * static_cast<std::int64_t>(n) > kIntMax ||
        3 * static_cast<std::int64_t>(std::max(rows.Je.nonZeros(), rows.Ji.nonZeros())) > kIntMax) {
        throw std::length_error("linearized rows: the Jacobian is too large for the verifier");
    }
}

class LinearizedSystem {
  public:
    // The sizes are checked (check_sizes).
    LinearizedSystem(const LinearizedRows &rows, const Vec &lower, const Vec &upper)
        : rows_(rows), lower_(lower), upper_(upper), n_(rows.x.size()), je_(rows.Je), ji_(rows.Ji),
          lo_(3 * n_), up_(3 * n_) {
        lo_.segment(n_, n_) = rows.x;
        up_.segment(n_, n_) = rows.x;
    }

    // The gap over the box cut off at `distance` on the absent sides.
    [[nodiscard]] cert::FarkasReading gap(const Vec &y_e, const Vec &y_i, double distance,
                                          double margin) {
        for (Eigen::Index j = 0; j < n_; ++j) {
            const bool no_lower = absent(lower_(j));
            const bool no_upper = absent(upper_(j));
            // The clamp keeps the sides in order where x stands outside its one bound.
            lo_(j) = !no_lower  ? lower_(j)
                     : no_upper ? rows_.x(j)
                                : std::min(rows_.x(j), upper_(j));
            up_(j) = !no_upper  ? upper_(j)
                     : no_lower ? rows_.x(j)
                                : std::max(rows_.x(j), lower_(j));
            lo_(2 * n_ + j) = no_lower ? -distance : 0.0;
            up_(2 * n_ + j) = no_upper ? distance : 0.0;
        }
        return read(weak_right_side(rows_.ce, y_e), weak_right_side(rows_.ci, y_i), y_e, y_i,
                    margin);
    }

    // Minus the sum of the slopes that meet an absent side: the gap of the rows without their
    // constants, for a move of at most 1 in the directions without a bound and none elsewhere.
    [[nodiscard]] cert::FarkasReading open_slopes(const Vec &y_e, const Vec &y_i) {
        for (Eigen::Index j = 0; j < n_; ++j) {
            lo_(j) = up_(j) = rows_.x(j);
            lo_(2 * n_ + j) = absent(lower_(j)) ? -1.0 : 0.0;
            up_(2 * n_ + j) = absent(upper_(j)) ? 1.0 : 0.0;
        }
        return read(Vec::Zero(y_e.size()), Vec::Zero(y_i.size()), y_e, y_i, 0.0);
    }

    // True when rounded sums already show a slope that is not 0 towards an absent side: the gap is
    // then -inf and there is no proof. Only a saving: false says nothing.
    [[nodiscard]] bool open_slope_seen(const Vec &y_e, const Vec &y_i) const {
        Vec slope = Vec::Zero(n_);
        Vec size = Vec::Zero(n_);
        Vec terms = Vec::Zero(n_);
        const auto add = [&](const RowMatrix &jac, const Vec &y, bool clip) {
            for (Eigen::Index i = 0; i < jac.outerSize(); ++i) {
                if (clip && !(y(i) > 0.0)) {
                    continue;
                }
                for (RowMatrix::InnerIterator it(jac, i); it; ++it) {
                    const double term = it.value() * y(i);
                    slope(it.col()) += term;
                    size(it.col()) += std::abs(term);
                    terms(it.col()) += 1.0;
                }
            }
        };
        add(rows_.Je, y_e, false);
        add(rows_.Ji, y_i, true);
        for (Eigen::Index j = 0; j < n_; ++j) {
            // k products and k additions, twice their rounding errors, flushes included.
            const double error = (terms(j) + 2.0) * 0x1p-52 * size(j) + terms(j) * 0x1p-1021;
            if ((slope(j) > error && absent(lower_(j))) ||
                (slope(j) < -error && absent(upper_(j)))) {
                return true;
            }
        }
        return false;
    }

  private:
    [[nodiscard]] cert::FarkasReading read(const Vec &b_e, const Vec &b_i, const Vec &y_e,
                                           const Vec &y_i, double margin) const {
        cert::FarkasInput in;
        in.ae = je_.view(n_);
        in.ai = ji_.view(n_);
        in.be = view(b_e);
        in.bi = view(b_i);
        in.lower = view(lo_);
        in.upper = view(up_);
        in.y_e = view(y_e);
        in.y_i = view(y_i);
        in.margin = margin;
        return cert::verify_farkas_exact(in);
    }

    const LinearizedRows &rows_;
    const Vec &lower_;
    const Vec &upper_;
    Eigen::Index n_;
    TripledRows je_, ji_;
    Vec lo_, up_;
};

bool proves(const cert::FarkasReading &r) { return r.verdict == cert::FarkasVerdict::kCertified; }

Vec rounded_to(const Vec &y, double unit) {
    return y.unaryExpr([unit](double v) { return std::round(v / unit) * unit; });
}

struct Decimal {
    std::string text;   // "9.99e+05"
    double above = 0.0; // a double that is not below the number `text` spells
};

// `v` (positive, normal) cut to three digits, never upwards.
Decimal three_digits_down(double v) {
    // The nearest three-digit number as integers: "9.99e+05" is 999 and 5.
    const std::string nearest = fmt::format("{:.2e}", v);
    int digits = (nearest[0] - '0') * 100 + (nearest[2] - '0') * 10 + (nearest[3] - '0');
    int exponent = std::atoi(nearest.c_str() + 5);
    // Spelled without a decimal point, so that the locale plays no part.
    const auto value = [&] {
        return std::strtod(fmt::format("{}e{}", digits, exponent - 2).c_str(), nullptr);
    };
    if (value() > v && --digits < 100) {
        digits = 999;
        --exponent;
    }
    return {fmt::format("{}.{:02}e{:+03}", digits / 100, digits % 100, exponent),
            cert::succ(value())};
}

} // namespace

LinearizedRows linearized_rows(const Vec &x, const NlpEval &ev) {
    return {x, ev.ce, ev.ci, ev.Je, ev.Ji};
}

double linearized_rounding_margin(const LinearizedRows &rows, const Vec &lower, const Vec &upper,
                                  const Vec &y_e, const Vec &y_i) {
    const auto block = [&](const RowMatrix &jac, const Vec &c, const Vec &y, bool clip) {
        double sum = 0.0;
        for (Eigen::Index i = 0; i < jac.outerSize(); ++i) {
            if (clip && !(y(i) > 0.0)) {
                continue;
            }
            double row = std::abs(c(i));
            for (RowMatrix::InnerIterator it(jac, i); it; ++it) {
                const double lo = lower(it.col());
                const double up = upper(it.col());
                const double bound =
                    std::max(absent(lo) ? 0.0 : std::abs(lo), absent(up) ? 0.0 : std::abs(up));
                row += std::abs(it.value()) * (2.0 * std::abs(rows.x(it.col())) + bound);
            }
            sum += std::abs(y(i)) * row;
        }
        return sum;
    };
    return kMarginFactor *
           (block(rows.Je, rows.ce, y_e, false) + block(rows.Ji, rows.ci, y_i, true));
}

bool linearized_rows_excluded(const LinearizedRows &rows, const Vec &lower, const Vec &upper,
                              const Vec &y_e, const Vec &y_i, double distance, double margin) {
    check_sizes(rows, lower, upper);
    if (y_e.size() != rows.ce.size() || y_i.size() != rows.ci.size()) {
        throw std::invalid_argument(
            fmt::format("linearized rows: {} and {} weights for {} and {} rows", y_e.size(),
                        y_i.size(), rows.ce.size(), rows.ci.size()));
    }
    return proves(LinearizedSystem(rows, lower, upper).gap(y_e, y_i, distance, margin));
}

LinearizedInfeasibility prove_linearized_infeasible(const Vec &returned_x,
                                                    const LinearizedRows &rows, const Vec &lower,
                                                    const Vec &upper, const Vec &y_e,
                                                    const Vec &y_i, double infinite_bound) {
    LinearizedInfeasibility out;
    if (!same_point(rows.x, returned_x)) {
        return out;
    }
    if (y_e.size() != rows.ce.size() || y_i.size() != rows.ci.size()) {
        return out;
    }
    try {
        check_sizes(rows, lower, upper);
        LinearizedSystem system(rows, lower, upper);
        struct Weights {
            Vec e, i;
            double margin = 0.0;
        };
        std::array<Weights, 3> tried{Weights{y_e, y_i},
                                     Weights{rounded_to(y_e, 0x1p-20), rounded_to(y_i, 0x1p-20)},
                                     Weights{rounded_to(y_e, 0x1p-10), rounded_to(y_i, 0x1p-10)}};
        for (Weights &y : tried) {
            y.margin = linearized_rounding_margin(rows, lower, upper, y.e, y.i);
            if (!system.open_slope_seen(y.e, y.i) && proves(system.gap(y.e, y.i, kInf, y.margin))) {
                out.proved = true;
                return out;
            }
        }
        if (rows.Je.nonZeros() + rows.Ji.nonZeros() > kDistanceNonzeros) {
            return out;
        }
        const double cap = 0.5 * std::min(infinite_bound, kMax);
        double best = 0.0;
        for (const Weights &y : tried) {
            const cert::FarkasReading at_x = system.gap(y.e, y.i, 0.0, y.margin);
            if (!proves(at_x)) {
                continue;
            }
            const cert::FarkasReading slopes = system.open_slopes(y.e, y.i);
            if (slopes.refusal != cert::FarkasRefusal::kNone || !(slopes.gap < 0.0)) {
                continue;
            }
            // Below the exact quotient: the two gaps and the quotient are rounded once each.
            const double distance = std::min(at_x.gap / -slopes.gap * (1.0 - 0x1p-50), cap);
            if (!(distance > best) || distance < std::numeric_limits<double>::min()) {
                continue;
            }
            const Decimal d = three_digits_down(distance);
            if (proves(system.gap(y.e, y.i, d.above, y.margin))) {
                best = distance;
                out.distance = d.text;
            }
        }
    } catch (const std::exception &) {
        // A size beyond the verifier's index type, a structure it refuses, no memory: no proof.
        return {};
    }
    return out;
}

} // namespace hven::detail
