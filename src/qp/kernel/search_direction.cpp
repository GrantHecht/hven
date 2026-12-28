// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// search_direction.cpp -- detail/qp/kernel/search_direction.h. Ordinary flags: no bound depends on
// what is formed here; the products with H and the line model come from the strict library.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>

#include <fmt/format.h>

#include <hven/detail/core/finite_screen.h>
#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/kernel/optimality_ratio.h>
#include <hven/detail/qp/kernel/search_direction.h>

#include "build_mode.h"

namespace hven::detail::kernel {

namespace {

std::size_t at(Index i) { return static_cast<std::size_t>(i); }

// The sizes, the labels, and the solves with their answers.
class Solves {
  public:
    // `moved`: a label that moves and is not in the factor, or -1.
    Solves(const DirectionSystem &s, std::span<const double> d, Index moved)
        : s_(s), n_(at(s.a.cols())), m_(at(s.a.rows)), work_(s.work != nullptr ? *s.work : own_),
          next_(work_.next) {
        const std::span<const Index> reduced = s.factor.labels();
        if (at(s.h.n) != n_ || d.size() != n_ + m_) {
            throw std::invalid_argument(
                fmt::format("search direction: {} entries and an H of {} rows for {} labels",
                            d.size(), s.h.n, n_ + m_));
        }
        const auto exists = [&](Index l) { return l >= 0 && at(l) < n_ + m_; };
        if (!std::all_of(reduced.begin(), reduced.end(), exists)) {
            throw std::invalid_argument("search direction: a label of the factor does not exist");
        }
        began_ = basic_labels(s.a, reduced, s.solver);
        if (moved != -1 && (!exists(moved) || is_basic(moved) || s.factor.position(moved) >= 0)) {
            throw std::invalid_argument(fmt::format(
                "search direction: label {} does not exist, is basic or is in the factor", moved));
        }
        next_.assign(n_ + m_, 0.0);
    }

    [[nodiscard]] bool is_basic(Index l) const { return began_.marks[at(l)] != 0; }

    // a_l'y
    [[nodiscard]] double times_column(Index l, std::span<const double> y) const {
        if (at(l) >= n_) {
            return -y[at(l) - n_];
        }
        double sum = 0.0;
        for (Index t = s_.a.start[at(l)]; t < s_.a.start[at(l) + 1]; ++t) {
            sum = std::fma(s_.a.value[at(t)], y[at(s_.a.row[at(t)])], sum);
        }
        return sum;
    }

    // The direction with u at the labels of the factor and `entry` at the label `moved`, if there
    // is one; its rows are to be `rows`, 0 if that is empty.
    DirectionReason whole(std::span<const double> u, Index moved, double entry,
                          std::span<const double> rows = {}) {
        std::fill(next_.begin(), next_.end(), 0.0);
        std::vector<double> &rhs = work_.rhs;
        rhs.assign(rows.begin(), rows.end());
        rhs.resize(m_, 0.0);
        const auto put = [&](Index l, double v) {
            next_[at(l)] = v;
            if (at(l) >= n_) {
                rhs[at(l) - n_] += v;
                return;
            }
            for (Index t = s_.a.start[at(l)]; t < s_.a.start[at(l) + 1]; ++t) {
                double &r = rhs[at(s_.a.row[at(t)])];
                r = std::fma(-v, s_.a.value[at(t)], r);
            }
        };
        for (std::size_t k = 0; k < u.size(); ++k) {
            put(s_.factor.labels()[k], u[k]);
        }
        if (moved >= 0) {
            put(moved, entry);
        }
        if (m_ > 0) {
            if (finite(rhs) != DirectionReason::kNone) {
                return DirectionReason::kNotFinite;
            }
            const DirectionReason why = reason_of(s_.solver.solve(rhs, next_));
            if (why != DirectionReason::kNone) {
                return why;
            }
        }
        return finite(next_);
    }

    // c is read at the basic labels.
    DirectionReason transposed(std::span<const double> c, std::vector<double> &y) {
        y.assign(m_, 0.0);
        if (!std::all_of(began_.labels.begin(), began_.labels.end(),
                         [&](Index l) { return is_finite(c[at(l)]); })) {
            return DirectionReason::kNotFinite;
        }
        return m_ > 0 ? reason_of(s_.solver.solve_transpose(c, y)) : DirectionReason::kNone;
    }

    // H v by label; that of a slack is 0. False: not finite.
    [[nodiscard]] bool product(std::span<const double> v, std::vector<double> &out) const {
        out.assign(n_ + m_, 0.0);
        std::vector<double> &error = work_.error;
        error.assign(n_, 0.0);
        return cert::hessian_product_with_bound(s_.h, v.first(n_), std::span(out).first(n_), error);
    }

    [[nodiscard]] static DirectionReason finite(std::span<const double> v) {
        return all_finite(v) ? DirectionReason::kNone : DirectionReason::kNotFinite;
    }

    [[nodiscard]] std::vector<double> &direction() { return next_; }
    [[nodiscard]] DirectionWork &work() { return work_; }
    [[nodiscard]] std::size_t structurals() const { return n_; }
    [[nodiscard]] std::size_t rows() const { return m_; }

  private:
    [[nodiscard]] DirectionReason reason_of(BasisSolver::Answer answer) const {
        if (answer == BasisSolver::Answer::kBasisChanged || !began_.same(s_.solver.labels())) {
            return DirectionReason::kBasisChanged;
        }
        return answer == BasisSolver::Answer::kSolved ? DirectionReason::kNone
                                                      : DirectionReason::kSolveFailed;
    }

    const DirectionSystem &s_;
    std::size_t n_;
    std::size_t m_;
    BasicLabels began_;
    DirectionWork own_;
    DirectionWork &work_;
    std::vector<double> &next_; // by label
};

// The result goes to the caller only if there is one.
DirectionReason give(DirectionReason why, const std::vector<double> &made, std::span<double> d) {
    if (why == DirectionReason::kNone) {
        std::copy(made.begin(), made.end(), d.begin());
    }
    return why;
}

} // namespace

const char *to_string(DirectionReason reason) {
    switch (reason) {
    case DirectionReason::kNone:
        return "none";
    case DirectionReason::kNoFactor:
        return "no_factor";
    case DirectionReason::kSolveFailed:
        return "solve_failed";
    case DirectionReason::kBasisChanged:
        return "basis_changed";
    case DirectionReason::kNotFinite:
        return "not_finite";
    case DirectionReason::kVanishes:
        return "vanishes";
    }
    return "?";
}

DirectionReason newton_direction(const DirectionSystem &s, std::span<const double> multiplier,
                                 std::span<double> d) {
    Solves solves(s, d, -1);
    if (multiplier.size() != d.size() || s.factor.size() == 0) {
        throw std::invalid_argument(
            fmt::format("Newton direction: {} multipliers for {} labels, {} of them in the factor",
                        multiplier.size(), d.size(), s.factor.size()));
    }
    if (!s.factor.stands()) {
        return DirectionReason::kNoFactor;
    }
    std::vector<double> &u = solves.work().reduced;
    u.clear();
    for (const Index l : s.factor.labels()) {
        u.push_back(-multiplier[at(l)]);
    }
    s.factor.solve(u);
    return give(solves.whole(u, -1, 0.0), solves.direction(), d);
}

DirectionReason released_direction(const DirectionSystem &s, Index q, double entry,
                                   std::span<double> d) {
    if (q < 0 || !is_finite(entry) || entry == 0.0) {
        throw std::invalid_argument(
            fmt::format("released direction: entry {} at label {}", entry, q));
    }
    Solves solves(s, d, q);
    return give(solves.whole({}, q, entry), solves.direction(), d);
}

DirectionReason make_conjugate(const DirectionSystem &s, Index q, std::span<double> d) {
    if (q < 0) {
        throw std::invalid_argument("conjugate direction: no label");
    }
    Solves solves(s, d, q);
    if (s.factor.size() == 0) {
        return DirectionReason::kNone;
    }
    if (!s.factor.stands()) {
        return DirectionReason::kNoFactor;
    }
    std::vector<double> &product = solves.work().product;
    if (!solves.product(d, product)) {
        return DirectionReason::kNotFinite;
    }
    std::vector<double> &y = solves.work().price;
    if (const DirectionReason why = solves.transposed(product, y); why != DirectionReason::kNone) {
        return why;
    }
    std::vector<double> &w = solves.work().reduced; // -Z_R'H p
    w.clear();
    for (const Index l : s.factor.labels()) {
        w.push_back(solves.times_column(l, y) - product[at(l)]);
    }
    s.factor.solve(w);
    return give(solves.whole(w, q, d[at(q)]), solves.direction(), d);
}

DirectionReason direction_past_side(const DirectionSystem &s, Index q, Index l,
                                    std::span<const double> row, std::span<double> d,
                                    bool *cancelled) {
    if (q < 0) {
        throw std::invalid_argument("direction past a side: no label");
    }
    Solves solves(s, d, q);
    const Index k = s.factor.position(l);
    const bool basic = l >= 0 && at(l) < d.size() && solves.is_basic(l);
    if ((k < 0 && !basic) || s.factor.size() == 0 || row.size() != (basic ? solves.rows() : 0)) {
        throw std::invalid_argument(fmt::format(
            "direction past a side: label {} is neither basic nor in the factor, the factor is "
            "empty, or its row has {} entries",
            l, row.size()));
    }
    if (!s.factor.stands()) {
        return DirectionReason::kNoFactor;
    }
    std::vector<double> &rate = solves.work().reduced; // of l along the columns of Z_R
    rate.clear();
    for (const Index j : s.factor.labels()) {
        rate.push_back(basic ? -solves.times_column(j, row) : j == l ? 1.0 : 0.0);
    }
    s.factor.solve(rate);
    if (const DirectionReason why = solves.whole(rate, -1, 0.0); why != DirectionReason::kNone) {
        return why;
    }
    std::vector<double> &r = solves.direction();
    const std::size_t n = solves.structurals();
    const double norm =
        direction_norm(std::span<const double>(r).first(n), std::span<const double>(r).subspan(n))
            .value;
    if (!rate_beyond_noise(r[at(l)], norm)) {
        return DirectionReason::kVanishes;
    }
    const double t = d[at(l)] / r[at(l)];
    if (!is_finite(t)) { // asked here: the loop may form t r_j as d_l (r_j / r_l), a finite number
        return DirectionReason::kNotFinite;
    }
    double taken_off = 0.0;
    double left = 0.0;
    for (std::size_t j = 0; j < r.size(); ++j) {
        const double term = t * r[j]; // 0 at q
        r[j] = at(l) == j ? 0.0 : d[j] - term;
        taken_off = std::max(taken_off, std::abs(term));
        left = std::max(left, std::abs(r[j]));
    }
    const DirectionReason why = Solves::finite(r);
    if (cancelled != nullptr && why == DirectionReason::kNone) {
        *cancelled = taken_off > 0x1p20 * left;
    }
    return give(why, r, d);
}

DirectionReason ray_correction(const DirectionSystem &s, std::span<const double> rho,
                               std::span<const double> omega, std::span<double> e,
                               std::span<double> dy) {
    Solves solves(s, e, -1);
    if (rho.size() != solves.rows() || omega.size() != e.size() || dy.size() != rho.size()) {
        throw std::invalid_argument(
            fmt::format("correction of a direction: {} and {} residuals, {} multipliers for {} "
                        "labels and {} rows",
                        rho.size(), omega.size(), dy.size(), e.size(), solves.rows()));
    }
    std::vector<double> rows(rho.begin(), rho.end());
    for (double &v : rows) {
        v = -v;
    }
    if (s.factor.size() == 0) {
        const DirectionReason why = solves.whole({}, -1, 0.0, rows);
        give(why, std::vector<double>(dy.size(), 0.0), dy);
        return give(why, solves.direction(), e);
    }
    if (!s.factor.stands()) {
        return DirectionReason::kNoFactor;
    }
    // omega + H v for the present direction v, and y from B'y = its part in the basis.
    std::vector<double> &slope = solves.work().product;
    std::vector<double> &y = solves.work().price;
    const auto price = [&] {
        if (!solves.product(solves.direction(), slope)) {
            return DirectionReason::kNotFinite;
        }
        for (std::size_t l = 0; l < slope.size(); ++l) {
            slope[l] += omega[l];
        }
        return solves.transposed(slope, y);
    };
    DirectionReason why = solves.whole({}, -1, 0.0, rows);
    if (why == DirectionReason::kNone) {
        why = price();
    }
    if (why != DirectionReason::kNone) {
        return why;
    }
    std::vector<double> &u = solves.work().reduced;
    u.clear();
    for (const Index l : s.factor.labels()) {
        u.push_back(solves.times_column(l, y) - slope[at(l)]);
    }
    s.factor.solve(u);
    why = solves.whole(u, -1, 0.0, rows);
    if (why == DirectionReason::kNone) {
        why = price();
    }
    if (why == DirectionReason::kNone) {
        why = Solves::finite(y);
    }
    give(why, y, dy);
    return give(why, solves.direction(), e);
}

LineRates line_rates(cert::SymCsrView h, std::span<const double> gradient,
                     std::span<const double> d) {
    if (d.size() != at(h.n) || gradient.size() != at(h.n)) {
        throw std::invalid_argument(
            fmt::format("search direction: {} entries and a gradient of {} for an H of {} rows",
                        d.size(), gradient.size(), h.n));
    }
    LineRates line;
    // The curvature is a sum of terms d_j h_jk d_k. Each fma rounds once, so a term is rounded at
    // most once for each entry of its row and once for each row from its own on.
    double size = 0.0;    // the sum of |d_j h_jk d_k|
    double entries = 0.0; // the sum of |h_jk| with d_j and d_k both not 0
    double largest = 0.0; // |d_j|
    Index rows = 0;
    Index longest = 0;
    for (std::size_t j = 0; j < d.size(); ++j) {
        if (d[j] == 0.0) {
            continue;
        }
        double product = 0.0; // of row j of H with d
        double magnitude = 0.0;
        for (Index t = h.outer[j]; t < h.outer[j + 1]; ++t) {
            const double entry = d[at(h.inner[t])];
            product = std::fma(h.values[t], entry, product);
            magnitude = std::fma(std::fabs(h.values[t]), std::fabs(entry), magnitude);
            entries += entry != 0.0 ? std::fabs(h.values[t]) : 0.0;
        }
        line.slope = std::fma(gradient[j], d[j], line.slope);
        line.curvature = std::fma(d[j], product, line.curvature);
        size = std::fma(std::fabs(d[j]), magnitude, size);
        largest = std::max(largest, std::fabs(d[j]));
        ++rows;
        longest = std::max(longest, h.outer[j + 1] - h.outer[j]);
    }
    // An entry of d is off by rounding too, and one that should be 0 is only near it. How far off
    // is an ESTIMATE, the same number of roundings of the largest entry, and not a bound: d comes
    // from solves with the factors of the basis, and the condition of the basis, with which their
    // error grows, is not known here. An entry that is 0 is taken for exact.
    const double share = static_cast<double>(longest + rows) * cert::kUnitRoundoff;
    const double error = share * largest;
    const double rounding = share * size + error * error * entries;
    if (std::fabs(line.curvature) < rounding) { // not where both are infinite
        line.curvature = 0.0;
    }
    return line;
}

double way_to_minimizer(const LineRates &line) {
    constexpr double kNone = std::numeric_limits<double>::infinity();
    const double way = line.curvature > 0.0 ? -line.slope / line.curvature : kNone;
    return is_finite(way) ? way : kNone;
}

void read_line(cert::SymCsrView h, std::span<const double> gradient,
               std::span<const double> gradient_error, std::span<double> d, DirectionLine &line) {
    const std::size_t n = at(h.n);
    if (gradient.size() != n || gradient_error.size() != n || d.size() < n) {
        throw std::invalid_argument(
            fmt::format("line of a direction: {} and {} entries of the gradient and {} of the "
                        "direction for {} structurals",
                        gradient.size(), gradient_error.size(), d.size(), n));
    }
    line.product.assign(n, 0.0);
    line.product_error.assign(n, 0.0);
    const std::span<const double> x = std::span<const double>(d).first(n);
    const auto read = [&] {
        line.model = cert::hessian_product_with_bound(h, x, line.product, line.product_error)
                         ? cert::bound_line_model(h, gradient, gradient_error, x, line.product,
                                                  line.product_error)
                         : cert::LineModel{};
    };
    read();
    line.turned = line.model.valid && line.model.gamma_hat > 0.0;
    if (line.turned) {
        for (double &v : d) {
            v = -v;
        }
        read();
    }
}

} // namespace hven::detail::kernel
