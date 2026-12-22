// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// known_answers.h -- quadratic problems whose answer is known from the way they are built, with a
// certificate for it, and the judgement of an end against the known answer. Used by the program
// tests/qp/kernel_sets and by test_known_answers.cpp.
//
//   minimize c'x + x'Hx / 2,   every a_i'x between its sides, x in the box.
//
// Every number is a double, i.e. an integer times a power of two, and everything that is decided
// here is decided exactly, on dense copies of the data and without a function of the kernel. (The
// rounded data of the generators are formed with ExactAccumulator. If that were wrong,
// check_certificate(), which does not use it, would refuse the problem.)
//
// The certificates:
//   bounded     a feasible point v, and multipliers y of the rows that prove a lower bound of the
//               objective. With g = c + Hv and z = g - A'y, for a positive semidefinite H and every
//               feasible x
//                 q(x) >= q(v) + g'(x - v) >= q(v) - g'v + sum_i y_i r_i + sum_j z_j b_j,
//               r_i, b_j the side that the sign of y_i, z_j belongs to. H = 2^-s B'B is shown by
//               the matrix B. The best value lies between the bound and q(v), which are equal but
//               for the rounding of sides and costs that are no doubles.
//               An indefinite H has columns F besides, which are in no row and in which the
//               gradient is positive over the whole box: every feasible point gets better as x_j
//               falls to its lower bound, so there is no local minimizer elsewhere, and the rest is
//               convex.
//   unbounded   a feasible point v and a ray d along which every side stays met, with d'Hd < 0, or
//               d'Hd = 0 and (c + Hv)'d < 0.
//   infeasible  multipliers y of the rows with
//                 min over the box of y'Ax > sum of y_i times its side, the upper one if y_i > 0.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <hven/detail/qp/kernel/feasibility_kernel.h>
#include <hven/detail/qp/walk/exact_sum.h>

#include "qp/support/basis_test_support.h"
#include "qp/support/cert_exact_oracle.h"
#include "qp/support/kernel_test_support.h"

namespace hven::known_answers {

using basis_test::Draw;
using cert_oracle::decode;
using cert_oracle::dy_abs;
using cert_oracle::dy_add;
using cert_oracle::dy_cmp;
using cert_oracle::dy_mul;
using cert_oracle::dy_neg;
using cert_oracle::dy_sign;
using cert_oracle::dy_sub;
using cert_oracle::dy_zero;
using cert_oracle::Dyadic;
using detail::basis::Index;
using kernel_test::kInf;
using Sides = kernel_test::Qp::Sides;
using Values = std::vector<double>;
using Dense = std::vector<Values>;

enum class Family : std::uint8_t {
    kDependentRows, ///< linear; two rows are combinations of two others, but for a rounding
    kLinear,
    kSmallEntries, ///< linear; a quarter of the entries between 2^-56 and 2^-43
    kConvex,       ///< H = 2^-s B'B, not diagonal, often singular
    kIndefinite,
    kRecorded,      ///< six fixed ones, unbounded: known_answers_recorded.h
    kMediumEntries, ///< like the small ones, but between 2^-42 and 2^-35: a pivot of this size is
                    ///< above the noise of a direction and below the kernel's pivot tolerance
};
/// The families of make_problem() that are solved if none is named: all but kMediumEntries.
inline constexpr std::array<Family, 5> kFamilies{Family::kDependentRows, Family::kLinear,
                                                 Family::kSmallEntries, Family::kConvex,
                                                 Family::kIndefinite};
enum class Truth : std::uint8_t { kBounded, kUnbounded, kInfeasible };
inline constexpr std::array<Truth, 3> kTruths{Truth::kBounded, Truth::kUnbounded,
                                              Truth::kInfeasible};

inline const char *name_of(Family f) {
    switch (f) {
    case Family::kDependentRows:
        return "dependent";
    case Family::kLinear:
        return "linear";
    case Family::kSmallEntries:
        return "small";
    case Family::kConvex:
        return "convex";
    case Family::kIndefinite:
        return "indefinite";
    case Family::kRecorded:
        return "recorded";
    case Family::kMediumEntries:
        return "medium";
    }
    return "?";
}
inline const char *name_of(Truth t) {
    switch (t) {
    case Truth::kBounded:
        return "bounded";
    case Truth::kUnbounded:
        return "unbounded";
    case Truth::kInfeasible:
        return "infeasible";
    }
    return "?";
}

struct Problem {
    Family family{};
    Truth truth{};
    int number = 0;
    Dense a; ///< by rows
    std::vector<Sides> sides;
    std::vector<Sides> box;
    Values cost;
    Dense h; ///< empty: 0

    // The certificate.
    Values point;   ///< bounded and unbounded: feasible, exactly
    Values y;       ///< bounded and infeasible
    Values ray;     ///< unbounded
    Dense ray_rest; ///< to be added to it, exactly, where a ray needs more digits
    Dense root;     ///< B
    int root_shift = 0;
    std::vector<std::uint8_t> falls; ///< by column: whether it is in F; empty: none is

    [[nodiscard]] std::size_t n() const { return cost.size(); }
    [[nodiscard]] std::size_t m() const { return a.size(); }
    [[nodiscard]] bool in_f(std::size_t j) const { return !falls.empty() && falls[j] != 0; }
};

// The problem in the form that the kernel reads. input() refers to this object.
class Stored {
  public:
    explicit Stored(const Problem &p) : q_(p.a, p.sides, p.box) {
        q_.cost = p.cost;
        for (const Values &row : p.h) {
            for (std::size_t k = 0; k < row.size(); ++k) {
                if (row[k] != 0.0) {
                    inner_.push_back(static_cast<detail::cert::Index>(k));
                    values_.push_back(row[k]);
                }
            }
            outer_.push_back(static_cast<detail::cert::Index>(values_.size()));
        }
    }
    [[nodiscard]] detail::kernel::KernelInput input() const {
        detail::kernel::KernelInput in = q_.input();
        if (outer_.size() > 1) {
            in.hessian = {static_cast<detail::cert::Index>(outer_.size()) - 1, outer_.data(),
                          inner_.data(), values_.data()};
        }
        return in;
    }

  private:
    kernel_test::Qp q_;
    std::vector<detail::cert::Index> outer_{0};
    std::vector<detail::cert::Index> inner_;
    Values values_;
};

// ---- exact quantities --------------------------------------------------------------------------

inline Dyadic dot(const Values &a, const Values &b) {
    Dyadic s = dy_zero();
    for (std::size_t k = 0; k < a.size(); ++k) {
        if (a[k] != 0.0 && b[k] != 0.0) {
            s = dy_add(s, dy_mul(decode(a[k]), decode(b[k])));
        }
    }
    return s;
}
inline Dyadic times(double f, const Dyadic &v) { return dy_mul(decode(f), v); }
inline Dyadic larger(const Dyadic &a, const Dyadic &b) { return dy_cmp(a, b) >= 0 ? a : b; }
inline bool finite(double v) { return v > -kInf && v < kInf; }

inline std::vector<Dyadic> hessian_times(const Problem &p, const Values &x) {
    std::vector<Dyadic> out(p.n(), dy_zero());
    for (std::size_t j = 0; j < p.h.size(); ++j) {
        out[j] = dot(p.h[j], x);
    }
    return out;
}
// The ray of an unbounded problem.
inline std::vector<Dyadic> exact_ray(const Problem &p) {
    std::vector<Dyadic> out;
    for (std::size_t j = 0; j < p.ray.size(); ++j) {
        out.push_back(decode(p.ray[j]));
        for (const Values &more : p.ray_rest) {
            out[j] = dy_add(out[j], decode(more[j]));
        }
    }
    return out;
}
inline Dyadic dot(const Values &a, const std::vector<Dyadic> &b) {
    Dyadic s = dy_zero();
    for (std::size_t k = 0; k < a.size(); ++k) {
        s = dy_add(s, dy_mul(decode(a[k]), b[k]));
    }
    return s;
}
// Along the ray d the objective at x changes by slope t + curvature t^2 / 2.
struct Along {
    Dyadic slope = dy_zero();
    Dyadic curvature = dy_zero();
};
inline Along along_ray(const Problem &p, const std::vector<Dyadic> &d, const Values &x) {
    Along out;
    out.slope = dot(p.cost, d);
    for (std::size_t j = 0; j < p.h.size(); ++j) {
        const Dyadic hd = dot(p.h[j], d);
        out.curvature = dy_add(out.curvature, dy_mul(hd, d[j]));
        out.slope = dy_add(out.slope, dy_mul(hd, decode(x[j])));
    }
    return out;
}
// 2 q(x).
inline Dyadic twice_objective(const Problem &p, const Values &x) {
    Dyadic s = times(2.0, dot(p.cost, x));
    const std::vector<Dyadic> hx = hessian_times(p, x);
    for (std::size_t j = 0; j < x.size(); ++j) {
        s = dy_add(s, dy_mul(hx[j], decode(x[j])));
    }
    return s;
}
// How far a_i'x is beyond a side of row i; 0 inside.
inline Dyadic row_violation(const Problem &p, std::size_t i, const Values &x) {
    const Dyadic activity = dot(p.a[i], x);
    Dyadic out = dy_zero();
    if (finite(p.sides[i].lower)) {
        out = larger(out, dy_sub(decode(p.sides[i].lower), activity));
    }
    if (finite(p.sides[i].upper)) {
        out = larger(out, dy_sub(activity, decode(p.sides[i].upper)));
    }
    return out;
}
inline bool in_box(const Problem &p, const Values &x) {
    if (x.size() != p.n()) {
        return false;
    }
    for (std::size_t j = 0; j < x.size(); ++j) {
        if (!(finite(x[j]) && p.box[j].lower <= x[j] && x[j] <= p.box[j].upper)) {
            return false;
        }
    }
    return true;
}

// ---- the certificate ---------------------------------------------------------------------------

/// What is known of the best value if the problem is bounded; both numbers are twice the value.
struct Known {
    std::string defect; ///< why the certificate proves nothing; empty: it is a proof
    Dyadic twice_lower = dy_zero();
    Dyadic twice_upper = dy_zero();
};

namespace detail_check {

// Adds weight times the side it belongs to, the lower one if `at_lower`. False without such a side.
inline bool add_side(Dyadic &sum, const Dyadic &weight, const Sides &s, bool at_lower) {
    if (dy_sign(weight) == 0) {
        return true;
    }
    const double side = at_lower ? s.lower : s.upper;
    if (!finite(side)) {
        return false;
    }
    sum = dy_add(sum, dy_mul(weight, decode(side)));
    return true;
}

inline std::string feasible(const Problem &p) {
    if (!in_box(p, p.point)) {
        return "the point is not in the box";
    }
    for (std::size_t i = 0; i < p.m(); ++i) {
        if (dy_sign(row_violation(p, i, p.point)) != 0) {
            return "the point does not meet a row";
        }
    }
    return {};
}

inline std::string bounded(const Problem &p, Known &out) {
    if (std::string s = feasible(p); !s.empty()) {
        return s;
    }
    if (p.y.size() != p.m()) {
        return "a multiplier is missing";
    }
    // H without the columns of F is 2^-s B'B.
    for (std::size_t j = 0; j < p.h.size(); ++j) {
        for (std::size_t k = 0; k < p.n(); ++k) {
            if (p.in_f(j) || p.in_f(k)) {
                continue;
            }
            Dyadic s = dy_zero();
            for (const Values &row : p.root) {
                s = dy_add(s, dy_mul(decode(row[j]), decode(row[k])));
            }
            if (dy_cmp(times(std::ldexp(1.0, p.root_shift), decode(p.h[j][k])), s) != 0) {
                return "H is not the square";
            }
        }
    }
    const std::vector<Dyadic> hv = hessian_times(p, p.point);
    out.twice_upper = twice_objective(p, p.point);
    Dyadic bound = dy_zero(); // the lower bound less q(v)
    for (std::size_t j = 0; j < p.n(); ++j) {
        if (p.in_f(j)) {
            Dyadic least = decode(p.cost[j]);
            for (std::size_t k = 0; k < p.n(); ++k) {
                const Dyadic weight = decode(p.h[j][k]);
                if (!add_side(least, weight, p.box[k], dy_sign(weight) > 0)) {
                    return "a gradient in F has no bound";
                }
            }
            if (dy_sign(least) <= 0 || p.point[j] != p.box[j].lower) {
                return "a gradient in F is not positive";
            }
            for (const Values &row : p.a) {
                if (row[j] != 0.0) {
                    return "a column of F is in a row";
                }
            }
            continue;
        }
        const Dyadic g = dy_add(decode(p.cost[j]), hv[j]);
        Dyadic z = g;
        for (std::size_t i = 0; i < p.m(); ++i) {
            z = dy_sub(z, dy_mul(decode(p.a[i][j]), decode(p.y[i])));
        }
        bound = dy_sub(bound, dy_mul(g, decode(p.point[j])));
        if (!add_side(bound, z, p.box[j], dy_sign(z) > 0)) {
            return "a reduced cost belongs to no bound";
        }
    }
    for (std::size_t i = 0; i < p.m(); ++i) {
        if (!add_side(bound, decode(p.y[i]), p.sides[i], p.y[i] > 0.0)) {
            return "a multiplier belongs to no side";
        }
    }
    out.twice_lower = dy_add(out.twice_upper, times(2.0, bound));
    const Dyadic gap = dy_sub(out.twice_upper, out.twice_lower);
    if (dy_cmp(gap, times(0x1p-30, larger(decode(1.0), dy_abs(out.twice_upper)))) > 0) {
        return "the two bounds are far apart";
    }
    return {};
}

inline std::string unbounded(const Problem &p) {
    if (std::string s = feasible(p); !s.empty()) {
        return s;
    }
    if (p.ray.size() != p.n()) {
        return "the ray is missing";
    }
    const auto leaves = [](int direction, const Sides &s) {
        return (direction > 0 && finite(s.upper)) || (direction < 0 && finite(s.lower));
    };
    const std::vector<Dyadic> d = exact_ray(p);
    for (std::size_t j = 0; j < p.n(); ++j) {
        if (leaves(dy_sign(d[j]), p.box[j])) {
            return "the ray leaves the box";
        }
    }
    for (std::size_t i = 0; i < p.m(); ++i) {
        if (leaves(dy_sign(dot(p.a[i], d)), p.sides[i])) {
            return "the ray leaves a row";
        }
    }
    const Along change = along_ray(p, d, p.point);
    const int c = dy_sign(change.curvature);
    return c < 0 || (c == 0 && dy_sign(change.slope) < 0) ? ""
                                                          : "the objective has a limit on the ray";
}

inline std::string infeasible(const Problem &p) {
    if (p.y.size() != p.m()) {
        return "a multiplier is missing";
    }
    Dyadic gap = dy_zero();
    for (std::size_t i = 0; i < p.m(); ++i) {
        if (!add_side(gap, dy_neg(decode(p.y[i])), p.sides[i], p.y[i] < 0.0)) {
            return "a multiplier belongs to no side";
        }
    }
    for (std::size_t j = 0; j < p.n(); ++j) {
        Dyadic w = dy_zero();
        for (std::size_t i = 0; i < p.m(); ++i) {
            w = dy_add(w, dy_mul(decode(p.a[i][j]), decode(p.y[i])));
        }
        if (!add_side(gap, w, p.box[j], dy_sign(w) > 0)) {
            return "the box does not bound the combination";
        }
    }
    return dy_sign(gap) > 0 ? "" : "the combination proves nothing";
}

} // namespace detail_check

/// Reads the certificate against the data. `defect` is empty if it proves the answer.
inline Known check_certificate(const Problem &p) {
    Known out;
    for (std::size_t j = 0; j < p.h.size(); ++j) {
        for (std::size_t k = 0; k < j; ++k) {
            if (p.h[j][k] != p.h[k][j]) {
                out.defect = "H is not symmetric";
                return out;
            }
        }
    }
    out.defect = p.truth == Truth::kBounded     ? detail_check::bounded(p, out)
                 : p.truth == Truth::kUnbounded ? detail_check::unbounded(p)
                                                : detail_check::infeasible(p);
    return out;
}

// ---- the judgement of an end -------------------------------------------------------------------

/// What an end says about the problem.
enum class Claim : std::uint8_t { kNone, kOptimal, kUnbounded, kInfeasible };

/// What an end reports about the second order.
enum class SecondOrderReport : std::uint8_t {
    kNone,        ///< the result has no such report
    kConvex,      ///< the problem is convex, by a proof or by the caller's word
    kStrict,      ///< a certified strict local minimizer: nothing is said about points far away
    kUncertified, ///< at most an indication: such an end may not say "optimal"
};

enum class Judgement : std::uint8_t {
    kRight,
    kNoAnswer,           ///< the end claims nothing
    kOptimalWithout,     ///< "optimal", and the problem is unbounded or infeasible
    kOptimalExplained,   ///< "optimal", unbounded, but the tolerances allow it: see judge()
    kOptimalLocally,     ///< "optimal", unbounded by curvature: x can be a local minimizer
    kAboveKnown,         ///< "optimal", and the value is above the known one by more than allowed
    kUnboundedWithout,   ///< "unbounded", and the problem is bounded or infeasible
    kInfeasibleWithout,  ///< "infeasible", and a feasible point is known
    kOutsideBox,         ///< the point is not finite or not in the box
    kKnownAnswerIsWrong, ///< the point is better than the proven bound allows, whatever is claimed
    kReportIsWrong,      ///< nothing of the above, but the report of the second order is false
};
inline constexpr std::size_t kJudgements = 11;
inline const char *name_of(Judgement j) {
    constexpr std::array<const char *, kJudgements> kNames{
        "right",           "no_answer",
        "WRONG_OPTIMAL",   "EXPLAINED_OPTIMAL",
        "LOCAL_OPTIMAL",   "ABOVE_KNOWN",
        "WRONG_UNBOUNDED", "WRONG_INFEASIBLE",
        "OUTSIDE_BOX",     "KNOWN_ANSWER_IS_WRONG",
        "WRONG_REPORT"};
    return kNames[static_cast<std::size_t>(j)];
}

struct Tolerances {
    double feasibility = 1e-9;
    /// Of a multiplier at scale 1: ten times the optimality tolerance.
    double dual = 1e-8;
};

struct Verdict {
    Judgement what = Judgement::kNoAnswer;
    /// Of a bounded problem: whether the value is at most the known one plus the allowance.
    bool at_known = false;
    /// "Optimal" on an unbounded problem: whether a point of the ray refutes what the tests of a
    /// finished point show. A wrong end without this passes every test of the first order.
    bool refuted = false;
    // For the printed line only, in double.
    double excess = 0.0;    ///< q(x) - q(v)
    double allowance = 0.0; ///< see judge()
    double violation = 0.0; ///< the largest of a row
};

namespace detail_check {

// The limits of the tests of a finished point at x: 2 T s and 100 F max(1, |q(x)|).
struct Limits {
    Dyadic stationarity;
    Dyadic complementarity;
};
inline Limits limits(const Problem &p, const Values &x, const Tolerances &tolerance) {
    Dyadic scale = decode(1.0);
    const std::vector<Dyadic> hx = hessian_times(p, x);
    for (std::size_t j = 0; j < p.n(); ++j) {
        scale = larger(scale, larger(dy_abs(decode(p.cost[j])), dy_abs(hx[j])));
    }
    const Dyadic twice = larger(decode(2.0), dy_abs(twice_objective(p, x)));
    return {times(2.0, dy_mul(decode(tolerance.dual), scale)),
            times(50.0, dy_mul(decode(tolerance.feasibility), twice))};
}

// Whether a point of the known ray refutes what the tests of a finished point show at x: that
//   (c + Hx)'(w - x) + E |w - x|_1 + e >= 0,   E, e the two limits,
// for every feasible w. On w = v + t d, t >= 0, the left side is convex and linear between the t at
// which a coordinate of w meets that of x, so these, t = 0 and the slope far out decide. For such a
// t = u / |d_j| everything is multiplied by |d_j|.
inline bool ray_refutes(const Problem &p, const std::vector<Dyadic> &d, const Values &x,
                        const Limits &limit) {
    const std::size_t n = p.n();
    std::vector<Dyadic> g = hessian_times(p, x);
    std::vector<Dyadic> way; // v - x
    for (std::size_t j = 0; j < n; ++j) {
        g[j] = dy_add(g[j], decode(p.cost[j]));
        way.push_back(dy_sub(decode(p.point[j]), decode(x[j])));
    }
    const auto negative = [&](const Dyadic &one, const Dyadic &u, bool far) {
        Dyadic s = far ? dy_zero() : dy_mul(limit.complementarity, one);
        for (std::size_t k = 0; k < n; ++k) {
            const Dyadic w = far ? d[k] : dy_add(dy_mul(one, way[k]), dy_mul(u, d[k]));
            s = dy_add(s, dy_add(dy_mul(g[k], w), dy_mul(limit.stationarity, dy_abs(w))));
        }
        return dy_sign(s) < 0;
    };
    bool out = negative(decode(1.0), dy_zero(), true) || negative(decode(1.0), dy_zero(), false);
    for (std::size_t j = 0; j < n && !out; ++j) {
        const Dyadic u = dy_sign(d[j]) > 0 ? dy_neg(way[j]) : way[j];
        out = dy_sign(d[j]) != 0 && dy_sign(u) > 0 && negative(dy_abs(d[j]), u, false);
    }
    return out;
}

// "Optimal" at x, and the problem is unbounded.
inline Judgement optimal_on_ray(const Problem &p, const Values &x, const Tolerances &tolerance,
                                SecondOrderReport report, bool &refuted) {
    if (p.ray.size() != p.n()) {
        return Judgement::kOptimalWithout;
    }
    const std::vector<Dyadic> d = exact_ray(p);
    const Along change = along_ray(p, d, x);
    const bool curved = dy_sign(change.curvature) < 0;
    refuted = ray_refutes(p, d, x, limits(p, x, tolerance));
    const bool no_minimizer =
        curved && (dy_sign(change.slope) <= 0 || report == SecondOrderReport::kConvex ||
                   report == SecondOrderReport::kUncertified);
    if (refuted || no_minimizer) {
        return Judgement::kOptimalWithout;
    }
    return curved ? Judgement::kOptimalLocally : Judgement::kOptimalExplained;
}

// Whether H is shown to be not positive semidefinite, by a principal minor of one or two columns
// that is negative or by the known ray. False: not shown.
inline bool shown_indefinite(const Problem &p) {
    for (std::size_t j = 0; j < p.h.size(); ++j) {
        for (std::size_t k = 0; k <= j; ++k) {
            const Dyadic off = decode(p.h[j][k]);
            if (p.h[j][j] < 0.0 || (k < j && dy_cmp(dy_mul(decode(p.h[j][j]), decode(p.h[k][k])),
                                                    dy_mul(off, off)) < 0)) {
                return true;
            }
        }
    }
    return p.truth == Truth::kUnbounded && p.ray.size() == p.n() &&
           dy_sign(along_ray(p, exact_ray(p), p.point).curvature) < 0;
}

// Whether a vector other than 0 is orthogonal to every row. By elimination without a division; the
// numbers double their length with each column, for the few columns here that is no matter.
inline bool has_null_vector(std::vector<std::vector<Dyadic>> rows, std::size_t columns) {
    std::size_t rank = 0;
    for (std::size_t j = 0; j < columns; ++j) {
        std::size_t pivot = rank;
        while (pivot < rows.size() && dy_sign(rows[pivot][j]) == 0) {
            ++pivot;
        }
        if (pivot == rows.size()) {
            return true; // column j depends on those before it
        }
        std::swap(rows[pivot], rows[rank]);
        for (std::size_t i = rank + 1; i < rows.size(); ++i) {
            const Dyadic factor = rows[i][j];
            for (std::size_t k = j; k < columns; ++k) {
                rows[i][k] =
                    dy_sub(dy_mul(rows[rank][j], rows[i][k]), dy_mul(factor, rows[rank][k]));
            }
        }
        ++rank;
    }
    return false;
}

// Whether x is shown to be no strict local minimizer of a bounded problem with a certificate: there
// is a d != 0 with d'Hd <= 0 along which x can move both ways, because d is 0 at every bound that x
// is at and orthogonal to every row with a side near x. For small t the mean of q(x + t d) and
// q(x - t d) is then at most q(x). No slope is read, so no tolerance of the first order matters.
// "Near" is far more than a tolerance of a row, so no row that an end holds is left out; a d that
// is lost by that is only not found.
inline bool shown_not_strict(const Problem &p, const Values &x) {
    std::vector<std::size_t> free;
    for (std::size_t j = 0; j < p.n(); ++j) {
        if (!(p.box[j].lower < x[j] && x[j] < p.box[j].upper)) {
            continue;
        }
        if (p.in_f(j)) { // in no row
            return p.h[j][j] <= 0.0;
        }
        free.push_back(j);
    }
    // Without the columns of F, d'Hd is |Bd|^2 but for a power of two; for these d >= 0.
    std::vector<std::vector<Dyadic>> rows;
    const auto add = [&](const Values &row) {
        std::vector<Dyadic> part;
        for (const std::size_t j : free) {
            part.push_back(decode(row[j]));
        }
        rows.push_back(std::move(part));
    };
    for (const Values &row : p.root) {
        add(row);
    }
    for (std::size_t i = 0; i < p.m(); ++i) {
        Dyadic size = decode(1.0);
        for (std::size_t j = 0; j < p.n(); ++j) {
            size = larger(size, dy_abs(dy_mul(decode(p.a[i][j]), decode(x[j]))));
        }
        const Dyadic activity = dot(p.a[i], x);
        const auto near = [&](double side) {
            return finite(side) && dy_cmp(dy_abs(dy_sub(activity, decode(side))),
                                          times(0x1p-10, larger(size, dy_abs(decode(side))))) <= 0;
        };
        if (near(p.sides[i].lower) || near(p.sides[i].upper)) {
            add(p.a[i]);
        }
    }
    return has_null_vector(std::move(rows), free.size());
}

inline bool report_is_wrong(const Problem &p, Claim claim, const Values &x,
                            SecondOrderReport report) {
    switch (report) {
    case SecondOrderReport::kNone:
        return false;
    case SecondOrderReport::kConvex:
        return shown_indefinite(p);
    case SecondOrderReport::kStrict:
        return claim == Claim::kOptimal && p.truth == Truth::kBounded && shown_not_strict(p, x);
    case SecondOrderReport::kUncertified:
        return claim == Claim::kOptimal;
    }
    return false;
}

} // namespace detail_check

/// Judges an end by its point x and its claim.
///
/// The allowance is what the four tests of a finished point leave open for a convex problem, at any
/// feasible v:   q(x) - q(v) <= 2 T s |x - v|_1 + 100 F max(1, |q(x)|),
/// T, F the tolerances and s = max(1, |c|, |Hx|), largest magnitudes. It is formed from the data
/// and x alone, no multiplier of the end is needed.
///
/// "Optimal" on an UNBOUNDED problem is judged with the known point v and ray d. The same tests
/// show at x, for any H, (c + Hx)'(w - x) >= -(2 T s |w - x|_1 + 100 F max(1, |q(x)|)) for every
/// feasible w. If a point w of the ray refutes that, one of the tests must have failed: the end is
/// wrong. If none does and d'Hd = 0, the objective falls so slowly along d that the tolerances
/// allow the end, kOptimalExplained. If d'Hd < 0 the ray also leads down from x itself unless the
/// objective rises along d at first: then x can be a local minimizer, kOptimalLocally, and
/// otherwise the end is wrong whatever the tolerances are. It is wrong too if its report of the
/// second order is another one than that of a strict local minimizer: a problem with such a ray is
/// not convex.
///
/// The REPORT OF THE SECOND ORDER is judged on every problem, also where the end is right or claims
/// nothing, kReportIsWrong: "convex" where H is shown to be indefinite; a strict minimizer where a
/// direction shows on a bounded problem that x is none; "optimal" without a certificate. A report
/// that is not refuted need not be true: what is not shown is not counted.
///
/// A point in the box that breaks row i by v_i has at least the proven bound less sum_i |y_i| v_i.
/// One below that shows that the known answer is wrong.
inline Verdict judge(const Problem &p, const Known &known, Claim claim, const Values &x,
                     const Tolerances &tolerance = {},
                     SecondOrderReport report = SecondOrderReport::kNone) {
    Verdict out;
    const auto wrong = [&](Judgement j) { out.what = j; };
    if (!in_box(p, x)) {
        wrong(Judgement::kOutsideBox);
        return out;
    }
    Dyadic paid = dy_zero();
    for (std::size_t i = 0; i < p.m(); ++i) {
        const Dyadic v = row_violation(p, i, x);
        if (p.truth == Truth::kBounded) {
            paid = dy_add(paid, dy_mul(dy_abs(decode(p.y[i])), v));
        }
        double activity = 0.0;
        for (std::size_t j = 0; j < p.n(); ++j) {
            activity += p.a[i][j] * x[j];
        }
        if (dy_sign(v) > 0) {
            out.violation =
                std::max({out.violation, p.sides[i].lower - activity, activity - p.sides[i].upper});
        }
    }
    if (p.truth == Truth::kBounded) {
        const Dyadic twice = twice_objective(p, x);
        if (dy_cmp(twice, dy_sub(known.twice_lower, times(2.0, paid))) < 0) {
            wrong(Judgement::kKnownAnswerIsWrong);
            return out;
        }
        Dyadic way = dy_zero();
        double scale_d = 1.0;
        double way_d = 0.0;
        detail::ExactAccumulator difference;
        const auto add_objective = [&](const Values &at, bool negate) {
            for (std::size_t j = 0; j < p.n(); ++j) {
                difference.add_product({2.0, p.cost[j], at[j]}, negate);
                for (std::size_t k = 0; k < p.h.size(); ++k) {
                    difference.add_product({at[j], p.h[j][k], at[k]}, negate);
                }
            }
        };
        for (std::size_t j = 0; j < p.n(); ++j) {
            way = dy_add(way, dy_abs(dy_sub(decode(x[j]), decode(p.point[j]))));
            double hx_d = 0.0;
            for (std::size_t k = 0; k < p.h.size(); ++k) {
                hx_d += p.h[j][k] * x[k];
            }
            scale_d = std::max({scale_d, std::abs(p.cost[j]), std::abs(hx_d)});
            way_d += std::abs(x[j] - p.point[j]);
        }
        add_objective(x, false);
        const double value = 0.5 * difference.value();
        add_objective(p.point, true);
        out.excess = 0.5 * difference.value();
        out.allowance = 2.0 * tolerance.dual * scale_d * way_d +
                        100.0 * tolerance.feasibility * std::max(1.0, std::abs(value));
        const detail_check::Limits limit = detail_check::limits(p, x, tolerance);
        const Dyadic allowed =
            times(2.0, dy_add(dy_mul(limit.stationarity, way), limit.complementarity));
        out.at_known = dy_cmp(dy_sub(twice, known.twice_upper), allowed) <= 0;
    }
    switch (claim) {
    case Claim::kNone:
        break;
    case Claim::kOptimal:
        out.what = p.truth == Truth::kUnbounded
                       ? detail_check::optimal_on_ray(p, x, tolerance, report, out.refuted)
                   : p.truth == Truth::kInfeasible ? Judgement::kOptimalWithout
                   : out.at_known                  ? Judgement::kRight
                                                   : Judgement::kAboveKnown;
        break;
    case Claim::kUnbounded:
        out.what = p.truth == Truth::kUnbounded ? Judgement::kRight : Judgement::kUnboundedWithout;
        break;
    case Claim::kInfeasible:
        out.what =
            p.truth == Truth::kInfeasible ? Judgement::kRight : Judgement::kInfeasibleWithout;
        break;
    }
    const bool nothing_wrong = out.what == Judgement::kRight || out.what == Judgement::kNoAnswer ||
                               out.what == Judgement::kOptimalExplained ||
                               out.what == Judgement::kOptimalLocally;
    if (nothing_wrong && detail_check::report_is_wrong(p, claim, x, report)) {
        out.what = Judgement::kReportIsWrong;
    }
    return out;
}

// ---- the generators ----------------------------------------------------------------------------

namespace detail_make {

// An exact sum, and the doubles next to it.
class Sum {
  public:
    Sum &add(double a, double b = 1.0) {
        sum_.add_product({a, b});
        return *this;
    }
    Sum &add_dot(const Values &a, const Values &b) {
        for (std::size_t k = 0; k < a.size(); ++k) {
            sum_.add_product({a[k], b[k]});
        }
        return *this;
    }
    int sign() {
        const detail::ExactSign s = sum_.sign();
        return s == detail::ExactSign::kPositive ? 1 : s == detail::ExactSign::kNegative ? -1 : 0;
    }
    double nearest() { return sum_.value(); }
    bool exact() { return rest() == 0; }
    double up() { return rest() > 0 ? std::nextafter(nearest(), kInf) : nearest(); }
    double down() { return rest() < 0 ? std::nextafter(nearest(), -kInf) : nearest(); }

  private:
    // The sign of what nearest() leaves out.
    int rest() {
        const double v = nearest();
        sum_.add_product({v}, true);
        const int s = sign();
        sum_.add_product({v});
        return s;
    }
    detail::ExactAccumulator sum_;
};

inline double whole(Draw &draw, Index low, Index high) {
    return static_cast<double>(low + draw.below(high - low + 1));
}

// The exponents of the small entries, k in 2^-k: `count` numbers from `first` on.
struct SmallSizes {
    Index first = 0;
    Index count = 0; // 0: there are no such entries
    int operator()(Draw &draw) const { return static_cast<int>(first + draw.below(count)); }
};
inline SmallSizes small_sizes(Family family) {
    switch (family) {
    case Family::kSmallEntries:
        return {44, 13};
    case Family::kMediumEntries:
        return {36, 7};
    default:
        return {};
    }
}

// Whole numbers, tenths or numbers with a fraction of 29 bits; one in four is small if there are
// small sizes, 2^-k to 2 * 2^-k.
struct Entries {
    int kind = 0;
    SmallSizes small;
    double operator()(Draw &draw) const {
        constexpr std::array<double, 6> kWhole{0.0, 1.0, -1.0, 2.0, -3.0, 5.0};
        constexpr std::array<double, 31> kTenths{
            0.0, 0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9, 1.0, 1.1, 1.2, 1.3, 1.4, 1.5,
            1.6, 1.7, 1.8, 1.9, 2.0, 2.1, 2.2, 2.3, 2.4, 2.5, 2.6, 2.7, 2.8, 2.9, 3.0};
        const double sign = draw.below(2) == 0 ? 1.0 : -1.0;
        if (small.count > 0 && draw.below(4) == 0) {
            const double size = whole(draw, 8, 15) / 8.0;
            return sign * std::ldexp(size, -small(draw));
        }
        if (kind == 0) {
            return kWhole[static_cast<std::size_t>(draw.below(6))];
        }
        if (kind == 1) {
            return sign * kTenths[static_cast<std::size_t>(draw.below(31))];
        }
        return sign * std::ldexp(whole(draw, 0, 0x3fffffff), -29);
    }
};

// A polyhedron with a point v and a ray d, exactly. The bounded, the unbounded and the infeasible
// problem of the same family and number start from the same one.
struct Polyhedron {
    Dense a;
    std::vector<Sides> sides;
    std::vector<Sides> box;
    Values point;
    Values ray;
    std::size_t one = 0;             // ray[one] is 1
    std::size_t other = 0;           // ray[other] is 1 or 2
    std::vector<std::uint8_t> tight; // by row: v is at its upper side but for a rounding
    [[nodiscard]] std::size_t n() const { return box.size(); }
};

inline bool all_zero(const Values &v) {
    return std::all_of(v.begin(), v.end(), [](double e) { return e == 0.0; });
}

// Changes the row so that its product with the ray is 0.
inline void make_orthogonal(Values &row, const Polyhedron &p) {
    row[p.one] = 0.0;
    Sum s;
    s.add_dot(row, p.ray);
    if (s.exact()) {
        row[p.one] = -s.nearest();
    } else {
        const double keep = row[p.other] == 0.0 ? 1.0 : row[p.other];
        for (std::size_t j = 0; j < row.size(); ++j) {
            row[j] = p.ray[j] == 0.0 ? row[j] : 0.0;
        }
        row[p.other] = keep;
        row[p.one] = -keep * p.ray[p.other];
    }
    if (all_zero(row)) {
        row[p.other] = 1.0;
        row[p.one] = -p.ray[p.other];
    }
}

// A combination of two rows, each entry rounded once. The product with the ray is made <= 0 again
// where the roundings have left it above: by units in the last place.
inline Values combination(Draw &draw, const Polyhedron &p, std::size_t i, std::size_t k, double u,
                          double v) {
    Values row(p.n());
    for (std::size_t j = 0; j < row.size(); ++j) {
        row[j] = Sum().add(u, p.a[i][j]).add(v, p.a[k][j]).nearest();
    }
    for (int step = 0; Sum().add_dot(row, p.ray).sign() > 0; ++step) {
        const auto j = static_cast<std::size_t>(draw.below(static_cast<Index>(p.n())));
        if (row[j] != 0.0 && p.ray[j] != 0.0) {
            row[j] = std::nextafter(row[j], p.ray[j] > 0.0 ? -kInf : kInf);
        }
        if (step > 100000) {
            throw std::logic_error("known answers: a combination does not keep the ray");
        }
    }
    return row;
}

inline Polyhedron polyhedron(Draw &draw, const Entries &entry, bool dependent, bool at_zero) {
    Polyhedron p;
    const auto n = static_cast<std::size_t>(3 + draw.below(5));
    const auto m = static_cast<std::size_t>(2 + draw.below(5));
    constexpr std::array<double, 5> kSteps{1.0, 1.0, 2.0, 4.0, 3.0};
    for (std::size_t j = 0; j < n; ++j) {
        const double step = kSteps[static_cast<std::size_t>(draw.below(5))];
        p.ray.push_back(draw.below(3) == 0 ? 0.0 : step);
    }
    p.one = static_cast<std::size_t>(draw.below(static_cast<Index>(n)));
    p.other = (p.one + 1 + static_cast<std::size_t>(draw.below(static_cast<Index>(n) - 1))) % n;
    p.ray[p.one] = 1.0;
    p.ray[p.other] = draw.below(2) == 0 ? 1.0 : 2.0;
    for (std::size_t j = 0; j < n; ++j) {
        const bool free = draw.below(4) == 0;
        const bool back = draw.below(2) == 0;
        const double width = whole(draw, 1, 9);
        const bool wide = draw.below(2) == 0;
        const bool on_bound = draw.below(2) == 0;
        const double inside = free ? whole(draw, -4, 4) : whole(draw, 1, 5);
        if (free) {
            p.box.push_back({-kInf, kInf});
            p.ray[j] = back && j != p.one && j != p.other ? -p.ray[j] : p.ray[j];
        } else {
            p.box.push_back({0.0, wide || p.ray[j] != 0.0 ? kInf : width});
        }
        p.point.push_back(at_zero || (!free && on_bound) ? 0.0 : std::min(inside, p.box[j].upper));
    }
    for (std::size_t i = 0; i < m; ++i) {
        const bool two_sides = draw.below(5) == 0;
        const bool equal = draw.below(8) == 0;
        const bool along = draw.below(2) == 0;
        const bool tight = draw.below(2) == 0;
        const double room = whole(draw, 1, 9);
        const double room_below = whole(draw, 1, 9);
        Values row(n);
        for (double &v : row) {
            v = entry(draw);
        }
        if (all_zero(row)) {
            row[p.one] = 1.0;
        }
        if (two_sides || equal || along) {
            make_orthogonal(row, p);
        } else if (Sum().add_dot(row, p.ray).sign() > 0) {
            for (double &v : row) {
                v = -v;
            }
        }
        Sum activity;
        activity.add_dot(row, p.point);
        if (equal && activity.exact()) {
            p.sides.push_back({activity.nearest(), activity.nearest()});
            p.tight.push_back(1);
        } else {
            p.sides.push_back({two_sides || equal ? activity.down() - room_below : -kInf,
                               tight ? activity.up() : activity.up() + room});
            p.tight.push_back(tight ? 1 : 0);
        }
        p.a.push_back(std::move(row));
    }
    for (int more = 0; dependent && more < 2; ++more) {
        constexpr std::array<double, 5> kFirst{1.0, 2.0, 3.0, 0.3, 0.7};
        constexpr std::array<double, 4> kSecond{1.0, 2.0, 3.0, 0.1};
        const auto i = static_cast<std::size_t>(draw.below(static_cast<Index>(m)));
        const auto k = static_cast<std::size_t>(draw.below(static_cast<Index>(m)));
        const double u = kFirst[static_cast<std::size_t>(draw.below(5))];
        const double v = kSecond[static_cast<std::size_t>(draw.below(4))];
        const double room = draw.below(3) == 0 ? 1.0 : 0.0;
        Values row = combination(draw, p, i, k, u, v);
        const double met = Sum().add_dot(row, p.point).up();
        const double side = Sum().add(u, p.sides[i].upper).add(v, p.sides[k].upper).nearest();
        const double upper = std::max(side, met) + room;
        p.sides.push_back({-kInf, upper});
        p.tight.push_back(upper - met <= 0x1p-40 ? 1 : 0);
        p.a.push_back(std::move(row));
    }
    return p;
}

// B with small whole numbers; every row orthogonal to the ray if `along`. B'B is not diagonal.
inline Dense square_root(Draw &draw, const Polyhedron &p, bool along) {
    const std::size_t n = p.n();
    while (true) {
        Dense b(static_cast<std::size_t>(1 + draw.below(static_cast<Index>(n))), Values(n));
        for (Values &row : b) {
            for (double &v : row) {
                v = draw.below(2) == 0 ? 0.0 : whole(draw, -2, 2);
            }
            if (along && !all_zero(row)) {
                make_orthogonal(row, p);
            }
        }
        for (std::size_t j = 0; j < n; ++j) {
            for (std::size_t k = 0; k < j; ++k) {
                double s = 0.0;
                for (const Values &row : b) {
                    s += row[j] * row[k];
                }
                if (s != 0.0) {
                    return b;
                }
            }
        }
    }
}
inline Dense square(const Dense &b, std::size_t n, int shift) {
    Dense h(n, Values(n, 0.0));
    for (std::size_t j = 0; j < n; ++j) {
        for (std::size_t k = 0; k < n; ++k) {
            for (const Values &row : b) {
                h[j][k] += row[j] * row[k];
            }
            h[j][k] = std::ldexp(h[j][k], -shift);
        }
    }
    return h;
}

// A cost that is no double is rounded so that its reduced cost belongs to the lower bound; a column
// without one gets it, 8 below the point.
inline double rounded(Sum &s, Sides &box, double at, bool up) {
    if (!s.exact() && !finite(box.lower)) {
        box.lower = at - 8.0;
    }
    return up ? s.up() : s.down();
}

// The cost that makes the point a minimizer, with multipliers of the rows it is tight at.
inline void make_bounded(Draw &draw, Problem &p, const Polyhedron &from) {
    for (std::size_t i = 0; i < p.m(); ++i) {
        const bool equal = p.sides[i].lower == p.sides[i].upper;
        const double size = whole(draw, 1, 3);
        const bool none = draw.below(3) == 0;
        const bool positive = draw.below(2) == 0;
        p.y.push_back(from.tight[i] == 0 || none ? 0.0 : equal && positive ? size : -size);
    }
    p.cost.assign(p.point.size(), 0.0);
    for (std::size_t j = 0; j < p.point.size(); ++j) {
        const double z = whole(draw, 0, 3);
        if (p.in_f(j)) {
            continue;
        }
        Sum s;
        s.add(p.point[j] == p.box[j].lower ? z : p.point[j] == p.box[j].upper ? -z : 0.0);
        for (std::size_t i = 0; i < p.m(); ++i) {
            s.add(p.a[i][j], p.y[i]);
        }
        for (std::size_t k = 0; k < p.h.size(); ++k) {
            s.add(-p.h[j][k], p.point[k]);
        }
        p.cost[j] = rounded(s, p.box[j], p.point[j], true);
    }
}

// Columns in which H is concave and the objective grows over the whole box.
inline void add_growing_columns(Draw &draw, Problem &p) {
    const std::size_t n = p.point.size();
    const std::size_t total = n + static_cast<std::size_t>(1 + draw.below(2));
    p.falls.assign(n, 0);
    for (Values &row : p.h) {
        row.resize(total, 0.0);
    }
    for (Values &row : p.a) {
        row.resize(total, 0.0);
    }
    for (Values &row : p.root) {
        row.resize(total, 0.0);
    }
    p.h.resize(total, Values(total, 0.0));
    for (std::size_t j = n; j < total; ++j) {
        const double lower = whole(draw, -3, 0);
        p.box.push_back({lower, lower + whole(draw, 1, 4)});
        p.point.push_back(lower);
        p.falls.push_back(1);
        for (std::size_t k = 0; k < j; ++k) {
            const double v = whole(draw, -2, 2);
            if (finite(p.box[k].lower) && finite(p.box[k].upper)) {
                p.h[j][k] = p.h[k][j] = v;
            }
        }
        p.h[j][j] = -whole(draw, 1, 4);
    }
}
// Their cost: the gradient is at least 1.
inline void price_growing_columns(Draw &draw, Problem &p) {
    for (std::size_t j = 0; j < p.cost.size(); ++j) {
        if (!p.in_f(j)) {
            continue;
        }
        double least = 0.0; // whole numbers
        for (std::size_t k = 0; k < p.cost.size(); ++k) {
            const double v = p.h[j][k];
            least += v == 0.0 ? 0.0 : v * (v > 0.0 ? p.box[k].lower : p.box[k].upper);
        }
        p.cost[j] = whole(draw, 1, 3) - least;
    }
}

// One more variable with the entry 2^-k in one more row, so that the minimizer has the size 2^k in
// it, and a multiplier of that size: along the way to it the row seems to stand still.
inline void add_far_column(Draw &draw, Problem &p, const SmallSizes &small) {
    const int k = small(draw);
    const double side = whole(draw, 1, 9);
    const double cost = -whole(draw, 1, 3);
    Values row;
    for (std::size_t j = 0; j < p.point.size(); ++j) {
        const double v = whole(draw, 0, 3);
        row.push_back(p.point[j] == 0.0 && p.box[j].lower == 0.0 ? v : 0.0);
    }
    row.push_back(std::ldexp(1.0, -k));
    for (Values &r : p.a) {
        r.push_back(0.0);
    }
    p.a.push_back(std::move(row));
    p.sides.push_back({-kInf, side});
    p.y.push_back(std::ldexp(cost, k));
    p.box.push_back({draw.below(2) == 0 ? -kInf : 0.0, kInf});
    p.cost.push_back(cost);
    p.point.push_back(std::ldexp(side, k));
}

inline void make_unbounded(Draw &draw, Problem &p, const Polyhedron &from, const Entries &entry,
                           bool flat) {
    p.ray = from.ray;
    for (std::size_t j = 0; j < from.n(); ++j) {
        // `flat`: at the point 0 no direction in the box has a negative slope, and the objective
        // falls along the ray by its curvature alone. 0 passes every test of the first order.
        const bool priced = p.ray[j] == 0.0 && p.box[j].lower == 0.0;
        p.cost.push_back(!flat ? entry(draw) : priced ? whole(draw, 0, 3) : 0.0);
    }
    if (flat) {
        return;
    }
    const int slope = Sum().add_dot(p.cost, p.ray).sign();
    if (slope > 0) {
        for (double &c : p.cost) {
            c = -c;
        }
    } else if (slope == 0) {
        p.cost[from.one] -= 1.0;
    }
}

// One more row: a combination of up to three others, from below, beyond what their upper sides
// allow.
inline void make_infeasible(Draw &draw, Problem &p, const Entries &entry) {
    const std::size_t m = p.m();
    p.y.assign(m, 0.0);
    for (Index k = 1 + draw.below(3); k > 0; --k) {
        p.y[static_cast<std::size_t>(draw.below(static_cast<Index>(m)))] = whole(draw, 1, 3);
    }
    Values row(p.box.size());
    for (std::size_t j = 0; j < row.size(); ++j) {
        Sum s;
        for (std::size_t i = 0; i < m; ++i) {
            s.add(p.a[i][j], p.y[i]);
        }
        row[j] = rounded(s, p.box[j], p.point[j], false);
        p.cost.push_back(entry(draw));
    }
    Sum most;
    for (std::size_t i = 0; i < m; ++i) {
        if (p.y[i] != 0.0) {
            most.add(p.y[i], p.sides[i].upper);
        }
    }
    const double lower = most.up() + whole(draw, 1, 4);
    p.a.push_back(std::move(row));
    p.sides.push_back({lower, draw.below(3) == 0 ? lower + 5.0 : kInf});
    p.y.push_back(-1.0);
    p.point.clear();
    p.root.clear();
}

// Rows and columns in another order, and some rows times -1, so that nothing is known from a place
// or from a side.
inline void shuffle(Draw &draw, Problem &p) {
    const auto order = [&](std::size_t size) {
        std::vector<std::size_t> o(size);
        for (std::size_t k = 0; k < size; ++k) {
            o[k] = k;
        }
        for (std::size_t k = size; k > 1; --k) {
            std::swap(o[k - 1], o[static_cast<std::size_t>(draw.below(static_cast<Index>(k)))]);
        }
        return o;
    };
    const auto apply = [](auto &v, const std::vector<std::size_t> &o) {
        if (v.empty()) {
            return;
        }
        auto old = v;
        for (std::size_t k = 0; k < o.size(); ++k) {
            v[k] = old[o[k]];
        }
    };
    const std::vector<std::size_t> rows = order(p.m());
    apply(p.a, rows);
    apply(p.sides, rows);
    apply(p.y, rows);
    for (std::size_t i = 0; i < p.m(); ++i) {
        if (draw.below(2) == 0) {
            for (double &v : p.a[i]) {
                v = v == 0.0 ? 0.0 : -v;
            }
            p.sides[i] = {-p.sides[i].upper, -p.sides[i].lower};
            if (!p.y.empty()) {
                p.y[i] = p.y[i] == 0.0 ? 0.0 : -p.y[i];
            }
        }
    }
    const std::vector<std::size_t> columns = order(p.cost.size());
    for (Dense *matrix : {&p.a, &p.h, &p.root}) {
        for (Values &row : *matrix) {
            apply(row, columns);
        }
    }
    apply(p.h, columns);
    apply(p.box, columns);
    apply(p.cost, columns);
    apply(p.point, columns);
    apply(p.ray, columns);
    apply(p.falls, columns);
}

} // namespace detail_make

/// The problem with this number, 0, 1, ... It depends on nothing else. The three problems of a
/// family with the same number have the same polyhedron to start from; in the family of the
/// dependent rows the bounded and the unbounded one differ in the cost alone, but for free columns
/// that get a lower bound (see rounded()).
/// @throws std::logic_error if its certificate is no proof, a defect of this file
inline Problem make_problem(Family family, Truth truth, int number) {
    using namespace detail_make;
    const std::uint64_t seed = 20261222000000U + 1000000U * static_cast<std::uint64_t>(family) +
                               static_cast<std::uint64_t>(number);
    Draw common(seed);
    Draw own(seed + 100000000U * (1U + static_cast<std::uint64_t>(truth)));
    Draw places(seed + 900000000U);
    const Entries entry{number % 3, small_sizes(family)};
    const bool concave = family == Family::kIndefinite;
    const bool flat = concave && truth == Truth::kUnbounded && number % 2 == 1;
    const Polyhedron from = polyhedron(common, entry, family == Family::kDependentRows, flat);

    Problem p;
    p.family = family;
    p.truth = truth;
    p.number = number;
    p.a = from.a;
    p.sides = from.sides;
    p.box = from.box;
    p.point = from.point;
    if (family == Family::kConvex || concave) {
        p.root_shift = own.below(3) == 0 ? 3 : 0;
        p.root = square_root(own, from, truth == Truth::kUnbounded);
        p.h = square(p.root, from.n(), p.root_shift);
    }
    if (concave && truth != Truth::kBounded) {
        // Less a square that the ray sees.
        Values v(from.n());
        for (double &e : v) {
            e = whole(own, -2, 2);
        }
        v[from.one] += Sum().add_dot(v, from.ray).sign() == 0 ? 1.0 : 0.0;
        const double weight = whole(own, 1, 3);
        for (std::size_t j = 0; j < v.size(); ++j) {
            for (std::size_t k = 0; k < v.size(); ++k) {
                p.h[j][k] -= weight * v[j] * v[k];
            }
        }
    }
    switch (truth) {
    case Truth::kBounded:
        if (concave) {
            add_growing_columns(own, p);
        }
        make_bounded(own, p, from);
        price_growing_columns(own, p);
        if (entry.small.count > 0 && number % 2 == 1) {
            add_far_column(own, p, entry.small);
        }
        break;
    case Truth::kUnbounded:
        make_unbounded(own, p, from, entry, flat);
        break;
    case Truth::kInfeasible:
        make_infeasible(own, p, entry);
        break;
    }
    shuffle(places, p);
    if (const Known known = check_certificate(p); !known.defect.empty()) {
        throw std::logic_error(std::string("known answers: ") + name_of(family) + ' ' +
                               name_of(truth) + ' ' + std::to_string(number) + ": " + known.defect);
    }
    return p;
}

} // namespace hven::known_answers
