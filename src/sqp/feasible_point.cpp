// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// feasible_point.cpp -- detail/sqp/feasible_point.h.

#include <utility>

#include <hven/detail/sqp/feasible_point.h>

namespace hven::detail {

// It forwards the deprecated members too.
HVEN_SUPPRESS_DEPRECATED_BEGIN

FeasiblePointWitness::FeasiblePointWitness(const NlpModel &model, const Vec &lower,
                                           const Vec &upper, const Vec *column_units, double tol)
    : model_(model), lower_(lower), upper_(upper), column_units_(column_units), tol_(tol) {}

bool FeasiblePointWitness::holds(const Vec &x, Index &evaluations) const {
    const auto same = [&x](const Vec &p) {
        return p.size() == x.size() && (p.array() == x.array()).all();
    };
    if (x.size() != model_.n()) {
        return false;
    }
    if (same(asked_.at)) {
        return asked_.within;
    }
    std::swap(asked_, asked_before_);
    if (same(asked_.at)) {
        return asked_.within;
    }
    asked_ = {x, false};
    for (Index i = 0; i < x.size(); ++i) {
        // Negation-safe: a NaN fails.
        const double unit = column_units_ != nullptr ? (*column_units_)(i) : 1.0;
        if (!(unit * (lower_(i) - x(i)) <= tol_) || !(unit * (x(i) - upper_(i)) <= tol_)) {
            return false;
        }
    }
    bool evaluated = false;
    try {
        Vec c;
        if (model_.mi() > 0 && !same(i_.at)) {
            evaluated = true;
            ++evaluations;
            eval_ci_in_place(x, c);
        }
        if (model_.mi() > 0 && !i_.within) {
            return false;
        }
        if (model_.me() > 0 && !same(e_.at)) {
            evaluations += evaluated ? 0 : 1;
            eval_ce_in_place(x, c);
        }
    } catch (const EvaluationError &) {
        return false;
    }
    asked_.within = model_.me() == 0 || e_.within;
    return asked_.within;
}

void FeasiblePointWitness::note_e(const Vec &x, const Vec &c) const {
    e_ = {x, (c.array().abs() <= tol_).all()};
}

void FeasiblePointWitness::note_i(const Vec &x, const Vec &c) const {
    i_ = {x, (c.array() <= tol_).all()};
}

Index FeasiblePointWitness::n() const { return model_.n(); }
Index FeasiblePointWitness::me() const { return model_.me(); }
Index FeasiblePointWitness::mi() const { return model_.mi(); }
double FeasiblePointWitness::eval_f(const Vec &x) const { return model_.eval_f(x); }
Vec FeasiblePointWitness::eval_grad(const Vec &x) const { return model_.eval_grad(x); }

Vec FeasiblePointWitness::eval_ce(const Vec &x) const {
    Vec c = model_.eval_ce(x);
    note_e(x, c);
    return c;
}

Vec FeasiblePointWitness::eval_ci(const Vec &x) const {
    Vec c = model_.eval_ci(x);
    note_i(x, c);
    return c;
}

SpMatRM FeasiblePointWitness::eval_hess(const Vec &x, double obj_scale, const Vec &lambda_e,
                                        const Vec &lambda_i) const {
    return model_.eval_hess(x, obj_scale, lambda_e, lambda_i);
}

SpMatRM FeasiblePointWitness::eval_jac_e(const Vec &x) const { return model_.eval_jac_e(x); }
SpMatRM FeasiblePointWitness::eval_jac_i(const Vec &x) const { return model_.eval_jac_i(x); }

void FeasiblePointWitness::eval_grad_in_place(const Vec &x, Vec &out) const {
    model_.eval_grad_in_place(x, out);
}

void FeasiblePointWitness::eval_ce_in_place(const Vec &x, Vec &out) const {
    model_.eval_ce_in_place(x, out);
    note_e(x, out);
}

void FeasiblePointWitness::eval_ci_in_place(const Vec &x, Vec &out) const {
    model_.eval_ci_in_place(x, out);
    note_i(x, out);
}

void FeasiblePointWitness::eval_jac_e_in_place(const Vec &x, SpMatRM &out) const {
    model_.eval_jac_e_in_place(x, out);
}

void FeasiblePointWitness::eval_jac_i_in_place(const Vec &x, SpMatRM &out) const {
    model_.eval_jac_i_in_place(x, out);
}

void FeasiblePointWitness::eval_hess_in_place(const Vec &x, double obj_scale, const Vec &lambda_e,
                                              const Vec &lambda_i, SpMatRM &out) const {
    model_.eval_hess_in_place(x, obj_scale, lambda_e, lambda_i, out);
}

void FeasiblePointWitness::eval_values(const Vec &x, double &f, Vec &cE, Vec &cI) const {
    model_.eval_values(x, f, cE, cI);
    note_e(x, cE);
    note_i(x, cI);
}

bool FeasiblePointWitness::has_hessian() const { return model_.has_hessian(); }
bool FeasiblePointWitness::declared_patterns(SpMatRM &jac_e, SpMatRM &jac_i, SpMatRM &hess) const {
    return model_.declared_patterns(jac_e, jac_i, hess);
}
const Vec &FeasiblePointWitness::lower() const { return model_.lower(); }
const Vec &FeasiblePointWitness::upper() const { return model_.upper(); }
Index FeasiblePointWitness::absent_bounds() const { return model_.absent_bounds(); }

std::optional<double> FeasiblePointWitness::source_infinite_bound() const {
    return model_.source_infinite_bound();
}

Vec FeasiblePointWitness::start_point() const { return model_.start_point(); }

HVEN_SUPPRESS_DEPRECATED_END

} // namespace hven::detail
