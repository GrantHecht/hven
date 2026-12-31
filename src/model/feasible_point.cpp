// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// feasible_point.cpp -- detail/model/feasible_point.h.

#include <cmath>
#include <utility>

#include <hven/detail/model/feasible_point.h>

namespace hven::detail {

// It forwards the deprecated members too.
HVEN_SUPPRESS_DEPRECATED_BEGIN

void FeasiblePointJudge::read(ConstVecRef x, ConstVecRef lower, ConstVecRef upper, ConstVecRef ce,
                              ConstVecRef ci) {
    if (held_ || !equalities_hold(ce) || !inequalities_hold(ci)) {
        return;
    }
    rows_hold_at(x, lower, upper);
}

void FeasiblePointJudge::rows_hold_at(ConstVecRef x, ConstVecRef lower, ConstVecRef upper) {
    if (!held_) {
        held_ = bounds_hold(x, lower, upper);
    }
}

// Negation-safe: a NaN fails.
bool FeasiblePointJudge::equality_holds(double c) const noexcept { return std::abs(c) <= tol_; }

// A row that is -Inf says nothing about the point.
bool FeasiblePointJudge::inequality_holds(double c) const noexcept {
    return std::isfinite(c) && c <= tol_;
}

bool FeasiblePointJudge::equalities_hold(ConstVecRef ce) const {
    for (Index i = 0; i < ce.size(); ++i) {
        if (!equality_holds(ce(i))) {
            return false;
        }
    }
    return true;
}

bool FeasiblePointJudge::inequalities_hold(ConstVecRef ci) const {
    for (Index i = 0; i < ci.size(); ++i) {
        if (!inequality_holds(ci(i))) {
            return false;
        }
    }
    return true;
}

bool FeasiblePointJudge::bounds_hold(ConstVecRef x, ConstVecRef lower, ConstVecRef upper) const {
    if (x.size() != lower.size() || x.size() != upper.size()) {
        return false;
    }
    for (Index i = 0; i < x.size(); ++i) {
        // The same absent-bound rule the engines read the bounds under.
        const double lo = normalize_bound(lower(i), infinite_bound_);
        const double hi = normalize_bound(upper(i), infinite_bound_);
        // Negation-safe: a NaN fails.
        if (!(lo - x(i) <= tol_) || !(x(i) - hi <= tol_)) {
            return false;
        }
    }
    return true;
}

FeasiblePointJudge *FeasiblePointWitness::show_rows_to(FeasiblePointJudge *judge) const noexcept {
    e_at_.resize(0);
    i_at_.resize(0);
    return std::exchange(judge_, judge);
}

void FeasiblePointWitness::note_e(const Vec &x, const Vec &c) const {
    if (judge_ == nullptr || judge_->held() || !judge_->equalities_hold(c)) {
        return;
    }
    e_at_ = x;
    if (model_.mi() == 0 || (i_at_.size() == x.size() && (i_at_.array() == x.array()).all())) {
        judge_->rows_hold_at(x, model_.lower(), model_.upper());
    }
}

void FeasiblePointWitness::note_i(const Vec &x, const Vec &c) const {
    if (judge_ == nullptr || judge_->held() || !judge_->inequalities_hold(c)) {
        return;
    }
    i_at_ = x;
    if (model_.me() == 0 || (e_at_.size() == x.size() && (e_at_.array() == x.array()).all())) {
        judge_->rows_hold_at(x, model_.lower(), model_.upper());
    }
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
