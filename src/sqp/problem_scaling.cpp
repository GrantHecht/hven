// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// problem_scaling.cpp -- the factor computation declared in
// detail/model/problem_scaling.h.
// This is the automatic scaling of the problem (objective and rows). Also here is the variables'
// scaling, compute_column_scaling and ColumnScaledModel, declared in detail/sqp/column_scaling.h;
// the solve in scaled variables is sqp/driver/sqp_scaled_solve.cpp.
//
// CLAUDE.md section 5 homes orchestration and options-shaped code in .cpp
// translation units regardless of how hot the surrounding loop is. This code
// runs ONCE PER SOLVE, over the start point's derivatives, and nothing in it
// depends on inlining through a template parameter -- the per-major and
// per-minor arithmetic that DOES is the applying, which stays where the values
// are (sqp/assembly_eval_seam.cpp).
//
// THE `!(x > 0.0)` IDIOM APPEARS HERE FOR THE SAME REASON IT APPEARS IN
// sqp/sqp_options.cpp, and that file's banner carries the full argument:
// in every HVEN_FP_MODE (none has finite-math-only) the negated form is the one
// that REJECTS NaN, because NaN compares false against everything. A row norm
// that came back NaN must take the "no usable data" branch and yield 1.0; it
// must never reach the clamp, where it would propagate into every value the
// row carries.

#include <algorithm>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

#include <fmt/format.h>

#include <hven/core/errors.h>
#include <hven/detail/model/problem_scaling.h>
#include <hven/detail/sqp/column_scaling.h>

namespace hven::detail {
namespace {

// The nearest power of two to v > 0, its exponent confined to
// [-floor(log2 limit), floor(log2 limit)] so the clamp keeps the factor a power of
// two inside [1/limit, limit].
double power_of_two_factor(double v, double limit) {
    const int cap = static_cast<int>(std::floor(std::log2(limit)));
    const int e = std::clamp(static_cast<int>(std::lround(std::log2(v))), -cap, cap);
    return std::ldexp(1.0, e);
}

// The rule of section 1.3, for one norm. Factored out because the objective and
// every constraint row take it identically -- that sameness is the design, not
// an accident of implementation, and a reader should not have to diff three
// copies to confirm it.
double factor_for(double norm, const ScalingRule &rule, bool two_sided) {
    // NaN and +-inf take this branch, as does an exactly-zero norm: none of the
    // three carries a usable scale, and the identity is the honest answer. See
    // the banner on why the predicate is written negated.
    if (!(norm > 0.0) || !std::isfinite(norm)) {
        return 1.0;
    }
    const double raw = rule.max_gradient / norm;
    // THE ONE-SIDED ARM, and it is the ROW arm: a factor above 1 AMPLIFIES, and a
    // row is never amplified. problem_scaling.h's compute_problem_scaling
    // carries the asymmetry and its reasoning; this is its enforcement.
    if (!two_sided && raw > 1.0) {
        return 1.0;
    }
    return std::clamp(raw, 1.0 / rule.factor_limit, rule.factor_limit);
}

// Inf-norm of each row of a ROW-MAJOR sparse matrix, in one pass over the
// stored entries. Structurally empty rows come back 0.0 and are handed to
// factor_for, which maps them to the identity.
Vec row_inf_norms(const SpMatRM &m) {
    Vec norms = Vec::Zero(m.rows());
    for (Index r = 0; r < m.rows(); ++r) {
        double best = 0.0;
        for (SpMatRM::InnerIterator it(m, r); it; ++it) {
            best = std::max(best, std::abs(it.value()));
        }
        norms(r) = best;
    }
    return norms;
}

double extreme_row_factor(const ProblemScaling &s, bool want_max) {
    bool seen = false;
    double best = 1.0;
    const auto fold = [&](const Vec &block) {
        for (Index i = 0; i < block.size(); ++i) {
            const double v = block(i);
            if (!seen) {
                best = v;
                seen = true;
            } else {
                best = want_max ? std::max(best, v) : std::min(best, v);
            }
        }
    };
    fold(s.eq_rows);
    fold(s.ineq_rows);
    // No rows at all -- a bound-constrained problem -- reports the identity
    // rather than an empty-range sentinel, so a reader never has to special-case
    // the report of a problem that simply has nothing to equilibrate.
    return best;
}

} // namespace

double ProblemScaling::row_max() const noexcept { return extreme_row_factor(*this, true); }

double ProblemScaling::row_min() const noexcept { return extreme_row_factor(*this, false); }

void ProblemScaling::to_caller_multipliers(Vec &lambda_e, Vec &lambda_i) const {
    if (lambda_e.size() == eq_rows.size()) {
        lambda_e = (lambda_e.array() * eq_rows.array() / obj).matrix();
    }
    if (lambda_i.size() == ineq_rows.size()) {
        lambda_i = (lambda_i.array() * ineq_rows.array() / obj).matrix();
    }
}

ProblemScaling compute_problem_scaling_from_norms(double grad_norm, const Vec &eq_row_norms,
                                                  const Vec &iq_row_norms,
                                                  const ScalingRule &rule) {
    ProblemScaling s;
    s.active = true;
    // THE OBJECTIVE IS TWO-SIDED only when rule.amplify_objective; the rows never are. The
    // header's declaration of compute_problem_scaling carries why.
    s.obj = factor_for(grad_norm, rule, /*two_sided=*/rule.amplify_objective);
    const auto rows = [&rule](const Vec &norms, Vec &out) {
        out.resize(norms.size());
        for (Index i = 0; i < norms.size(); ++i) {
            out(i) = factor_for(norms(i), rule, /*two_sided=*/false);
        }
    };
    rows(eq_row_norms, s.eq_rows);
    rows(iq_row_norms, s.ineq_rows);
    return s;
}

ProblemScaling compute_problem_scaling(const Vec &grad, const SpMatRM &Je, const SpMatRM &Ji,
                                       const ScalingRule &rule) {
    // An empty gradient folds to 0.0, which factor_for maps to the identity -- the right answer
    // for a model with no variables to speak of.
    return compute_problem_scaling_from_norms(grad.size() > 0 ? grad.cwiseAbs().maxCoeff() : 0.0,
                                              row_inf_norms(Je), row_inf_norms(Ji), rule);
}

// ===========================================================================
// THE COLUMN LAYER, declared in detail/sqp/column_scaling.h. In
// this TU rather than one of its own for the reason the row layer is here: it
// runs once per solve over the start point's derivatives, and ColumnScaledModel's
// per-evaluation arithmetic is one multiply per stored entry beside the model call
// it wraps, which no inlining across this boundary would buy back.
// ===========================================================================

namespace {

// The largest finite |entry| of each row of a ROW-MAJOR sparse matrix; 0.0 for a row
// with none. Non-finite entries are skipped here as everywhere in the rule.
Vec finite_row_maxima(const SpMatRM &m) {
    Vec out = Vec::Zero(m.rows());
    for (Index r = 0; r < m.rows(); ++r) {
        for (SpMatRM::InnerIterator it(m, r); it; ++it) {
            if (std::isfinite(it.value())) {
                out(r) = std::max(out(r), std::abs(it.value()));
            }
        }
    }
    return out;
}

// A Jacobian entry carries scale information only when it is finite, nonzero and
// above the no-data floor of its row (column_scaling.h, THE NO-DATA FLOOR). Written
// with `>` against floor * row_max, so a stored zero fails it at any floor (0 > 0
// is false), and so does every entry of a row whose maximum is 0.
bool usable(double v, double row_max, double floor) {
    return std::isfinite(v) && std::abs(v) > floor * row_max;
}

} // namespace

std::optional<Vec> column_probe_point(const Vec &x, const Vec &lo, const Vec &up, double radius) {
    if (lo.size() != x.size() || up.size() != x.size()) {
        throw std::invalid_argument(
            fmt::format("column_probe_point: x has size {}, the box {} / {}; all three must agree",
                        x.size(), lo.size(), up.size()));
    }
    if (!x.allFinite()) {
        throw std::invalid_argument("column_probe_point: x has a non-finite coordinate");
    }
    Vec out(x.size());
    for (Index j = 0; j < x.size(); ++j) {
        const double step = radius * std::max(1.0, std::abs(x(j)));
        // Up unless that overflows or leaves the box; then down. A direction whose end point
        // is not finite is no direction: when neither is, there is no probe.
        double v = x(j) + step;
        if (!std::isfinite(v) || v > up(j)) {
            v = x(j) - step;
        }
        if (!std::isfinite(v)) {
            return std::nullopt;
        }
        // A coordinate the caller left outside its box (project_start_point = false) is
        // read where it is, so its probe is not pulled into the box either.
        const bool inside = x(j) >= lo(j) && x(j) <= up(j);
        out(j) = inside ? std::min(std::max(v, lo(j)), up(j)) : v;
    }
    return out;
}

SpMatRM abs_max_merge(const SpMatRM &a, const SpMatRM &b) {
    if (a.rows() != b.rows() || a.cols() != b.cols()) {
        throw std::invalid_argument(fmt::format("abs_max_merge: shapes {}x{} and {}x{} differ",
                                                a.rows(), a.cols(), b.rows(), b.cols()));
    }
    std::vector<Eigen::Triplet<double>> t;
    t.reserve(static_cast<std::size_t>(a.nonZeros() + b.nonZeros()));
    for (const SpMatRM *m : {&a, &b}) {
        for (Index i = 0; i < m->outerSize(); ++i) {
            for (SpMatRM::InnerIterator it(*m, i); it; ++it) {
                t.emplace_back(i, it.col(), std::abs(it.value()));
            }
        }
    }
    SpMatRM out(a.rows(), a.cols());
    out.setFromTriplets(t.begin(), t.end(), [](double u, double w) {
        if (!std::isfinite(u)) {
            return w;
        }
        if (!std::isfinite(w)) {
            return u;
        }
        return std::max(u, w);
    });
    return out;
}

ColumnScaling compute_column_scaling(Index n, const SpMatRM &Je, const SpMatRM &Ji,
                                     const ColumnScalingRule &rule) {
    if (Je.cols() != n || Ji.cols() != n) {
        throw std::invalid_argument(fmt::format(
            "compute_column_scaling: the Jacobians have {} and {} columns, expected n = {}",
            Je.cols(), Ji.cols(), n));
    }
    // Negated so a NaN floor is refused too (the banner's note).
    if (!(rule.no_data_floor >= 0.0 && rule.no_data_floor < 1.0)) {
        throw std::invalid_argument(
            fmt::format("compute_column_scaling: no_data_floor is {}; it must be in [0, 1)",
                        rule.no_data_floor));
    }
    const SpMatRM *blocks[2] = {&Je, &Ji};
    // THE FLOOR READS THE CALLER'S ROWS, once, before any sweep: whether an entry is
    // distinguishable from its row's evaluation noise is a property of the row as the
    // model evaluated it, not of the partly scaled matrix, and reading it once keeps
    // the data set fixed across sweeps.
    const Vec row_max[2] = {finite_row_maxima(Je), finite_row_maxima(Ji)};
    Vec c = Vec::Ones(n);
    Vec r[2] = {Vec::Ones(Je.rows()), Vec::Ones(Ji.rows())};
    std::vector<char> has_data(static_cast<std::size_t>(n), 0);
    for (int b = 0; b < 2; ++b) {
        const SpMatRM &J = *blocks[b];
        for (Index i = 0; i < J.outerSize(); ++i) {
            for (SpMatRM::InnerIterator it(J, i); it; ++it) {
                if (usable(it.value(), row_max[b](i), rule.no_data_floor)) {
                    has_data[static_cast<std::size_t>(it.col())] = 1;
                }
            }
        }
    }
    // RUIZ'S SWEEP: both norms are read off the SAME scaled matrix, then both sides
    // are divided by the square root -- the published simultaneous form. Rows and
    // columns with no data entry keep their factor (their norm is 0).
    Vec row_norm[2];
    Vec col_norm(n);
    for (Index sweep = 0; sweep < rule.sweeps; ++sweep) {
        col_norm.setZero();
        bool equilibrated = true;
        for (int b = 0; b < 2; ++b) {
            const SpMatRM &J = *blocks[b];
            row_norm[b] = Vec::Zero(J.rows());
            for (Index i = 0; i < J.outerSize(); ++i) {
                for (SpMatRM::InnerIterator it(J, i); it; ++it) {
                    if (!usable(it.value(), row_max[b](i), rule.no_data_floor)) {
                        continue;
                    }
                    const double a = std::abs(r[b](i) * it.value() * c(it.col()));
                    row_norm[b](i) = std::max(row_norm[b](i), a);
                    col_norm(it.col()) = std::max(col_norm(it.col()), a);
                }
            }
            for (Index i = 0; i < J.rows(); ++i) {
                if (row_norm[b](i) > 0.0 && std::abs(row_norm[b](i) - 1.0) > rule.tolerance) {
                    equilibrated = false;
                }
            }
        }
        for (Index j = 0; j < n; ++j) {
            if (col_norm(j) > 0.0 && std::abs(col_norm(j) - 1.0) > rule.tolerance) {
                equilibrated = false;
            }
        }
        if (equilibrated) {
            break;
        }
        for (int b = 0; b < 2; ++b) {
            for (Index i = 0; i < r[b].size(); ++i) {
                if (row_norm[b](i) > 0.0 && std::isfinite(row_norm[b](i))) {
                    r[b](i) /= std::sqrt(row_norm[b](i));
                }
            }
        }
        for (Index j = 0; j < n; ++j) {
            if (col_norm(j) > 0.0 && std::isfinite(col_norm(j))) {
                c(j) /= std::sqrt(col_norm(j));
            }
        }
    }

    ColumnScaling out;
    Vec d = Vec::Ones(n);
    bool seen = false;
    bool moved = false;
    for (Index j = 0; j < n; ++j) {
        if (!has_data[static_cast<std::size_t>(j)] || !(c(j) > 0.0) || !std::isfinite(c(j))) {
            continue;
        }
        d(j) = power_of_two_factor(c(j), rule.factor_limit);
        moved = moved || d(j) != 1.0;
        out.col_min = seen ? std::min(out.col_min, d(j)) : d(j);
        out.col_max = seen ? std::max(out.col_max, d(j)) : d(j);
        seen = true;
    }
    out.spread = out.col_max / out.col_min;
    if (moved && out.spread >= rule.threshold) {
        out.active = true;
        out.cols = std::move(d);
    }
    return out;
}

bool map_columns(Vec &v, const Vec &d, ColumnMap map) {
    if (v.size() != d.size()) {
        throw std::invalid_argument(
            fmt::format("map_columns: {} components for {} factors", v.size(), d.size()));
    }
    if (map == ColumnMap::kTimes) {
        v.array() *= d.array();
    } else {
        v.array() /= d.array();
    }
    return v.allFinite();
}

bool image_is_finite(Vec v, const Vec *d, ColumnMap map) {
    return d == nullptr ? v.allFinite() : map_columns(v, *d, map);
}

ColumnScaledModel::ColumnScaledModel(const NlpModel &model, Vec d, double infinite_bound)
    : model_(model), d_(std::move(d)) {
    if (d_.size() != model_.n()) {
        throw std::invalid_argument(fmt::format(
            "ColumnScaledModel: {} factors for a model of {} variables", d_.size(), model_.n()));
    }
    for (Index j = 0; j < d_.size(); ++j) {
        if (!(d_(j) > 0.0) || !std::isfinite(d_(j))) {
            throw std::invalid_argument(fmt::format(
                "ColumnScaledModel: factor {} is {}; every factor must be finite and > 0", j,
                d_(j)));
        }
    }
    // inf / d is inf, so an absent bound stays absent. A finite bound whose quotient
    // overflows becomes infinite; the driver installs a factor set only where that drops a
    // bound (the banner's OVERFLOW note).
    lower_ = model_.lower();
    upper_ = model_.upper();
    normalize_bounds(lower_, infinite_bound);
    normalize_bounds(upper_, infinite_bound);
    lower_ = lower_.cwiseQuotient(d_);
    upper_ = upper_.cwiseQuotient(d_);
}

Vec ColumnScaledModel::to_caller(const Vec &x_scaled) const {
    Vec x = x_scaled;
    if (!map_columns(x, d_, ColumnMap::kTimes)) {
        throw EvaluationError("the point is not finite in your variables (column scaling)");
    }
    return x;
}

Vec ColumnScaledModel::to_scaled(const Vec &x) const { return x.cwiseQuotient(d_); }

void ColumnScaledModel::scale_columns(SpMatRM &jac) const {
    for (Index i = 0; i < jac.outerSize(); ++i) {
        for (SpMatRM::InnerIterator it(jac, i); it; ++it) {
            it.valueRef() *= d_(it.col());
        }
    }
}

void ColumnScaledModel::scale_symmetric(SpMatRM &hess) const {
    for (Index i = 0; i < hess.outerSize(); ++i) {
        for (SpMatRM::InnerIterator it(hess, i); it; ++it) {
            it.valueRef() *= d_(it.row()) * d_(it.col());
        }
    }
}

double ColumnScaledModel::eval_f(const Vec &x) const { return model_.eval_f(to_caller(x)); }

HVEN_SUPPRESS_DEPRECATED_BEGIN
Vec ColumnScaledModel::eval_grad(const Vec &x) const {
    Vec g;
    eval_grad_in_place(x, g);
    return g;
}

Vec ColumnScaledModel::eval_ce(const Vec &x) const {
    Vec c;
    eval_ce_in_place(x, c);
    return c;
}

Vec ColumnScaledModel::eval_ci(const Vec &x) const {
    Vec c;
    eval_ci_in_place(x, c);
    return c;
}

SpMatRM ColumnScaledModel::eval_hess(const Vec &x, double obj_scale, const Vec &lambda_e,
                                     const Vec &lambda_i) const {
    SpMatRM h;
    eval_hess_in_place(x, obj_scale, lambda_e, lambda_i, h);
    return h;
}

SpMatRM ColumnScaledModel::eval_jac_e(const Vec &x) const {
    SpMatRM j;
    eval_jac_e_in_place(x, j);
    return j;
}

SpMatRM ColumnScaledModel::eval_jac_i(const Vec &x) const {
    SpMatRM j;
    eval_jac_i_in_place(x, j);
    return j;
}
HVEN_SUPPRESS_DEPRECATED_END

void ColumnScaledModel::eval_grad_in_place(const Vec &x, Vec &out) const {
    model_.eval_grad_in_place(to_caller(x), out);
    out.array() *= d_.array();
}

void ColumnScaledModel::eval_ce_in_place(const Vec &x, Vec &out) const {
    model_.eval_ce_in_place(to_caller(x), out);
}

void ColumnScaledModel::eval_ci_in_place(const Vec &x, Vec &out) const {
    model_.eval_ci_in_place(to_caller(x), out);
}

void ColumnScaledModel::eval_jac_e_in_place(const Vec &x, SpMatRM &out) const {
    model_.eval_jac_e_in_place(to_caller(x), out);
    scale_columns(out);
}

void ColumnScaledModel::eval_jac_i_in_place(const Vec &x, SpMatRM &out) const {
    model_.eval_jac_i_in_place(to_caller(x), out);
    scale_columns(out);
}

void ColumnScaledModel::eval_hess_in_place(const Vec &x, double obj_scale, const Vec &lambda_e,
                                           const Vec &lambda_i, SpMatRM &out) const {
    model_.eval_hess_in_place(to_caller(x), obj_scale, lambda_e, lambda_i, out);
    scale_symmetric(out);
}

Vec ColumnScaledModel::start_point() const { return to_scaled(model_.start_point()); }

void ColumnScaledModel::eval_values(const Vec &x, double &f, Vec &cE, Vec &cI) const {
    model_.eval_values(to_caller(x), f, cE, cI);
}

} // namespace hven::detail
