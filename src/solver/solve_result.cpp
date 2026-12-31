// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// SolveBudget validation and the shared declared diagnostics, defined once.
//
// The diagnostics are reporting arithmetic taken once per solve, at the exit
// seam, not a per-element hot path, so they live in a .cpp. They EVALUATE
// NOTHING: every model quantity arrives as an argument, from the evaluation the
// engine already holds at the point it is about to return (see
// detail/solver/declared_diagnostics.h).

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <stdexcept>

#include <fmt/format.h>

#include <hven/detail/solver/declared_diagnostics.h>
#include <hven/detail/solver/result_access.h>
#include <hven/solver/solve_result.h>

namespace hven {

namespace {

/// The block sizes this function's arithmetic assumes, checked at the boundary
/// rather than left to Eigen's asserts -- which are compiled out under NDEBUG
/// (CLAUDE.md §4).
void check_core_shapes(const Vec &x, const Vec &lambda_i, const Vec &z, const Vec &grad_lag,
                       const Vec &ci, const Vec &lower, const Vec &upper) {
    const Index n = x.size();
    if (z.size() != n || grad_lag.size() != n || lower.size() != n || upper.size() != n) {
        throw std::invalid_argument(fmt::format(
            "compute_declared_diagnostics: x has {} entries, so z, the Lagrangian gradient, lower "
            "and upper must too; got ({}, {}, {}, {})",
            n, z.size(), grad_lag.size(), lower.size(), upper.size()));
    }
    if (lambda_i.size() != ci.size()) {
        throw std::invalid_argument(
            fmt::format("compute_declared_diagnostics: lambda_i has {} entries and ci has {}; the "
                        "declared inequality block is one width",
                        lambda_i.size(), ci.size()));
    }
}

} // namespace

void validate(const SolveBudget &budget) {
    if (budget.max_iterations &&
        (*budget.max_iterations < 1 || *budget.max_iterations > std::numeric_limits<int>::max())) {
        throw std::invalid_argument(
            fmt::format("SolveBudget::max_iterations must be empty or in [1, {}], got {}",
                        std::numeric_limits<int>::max(), *budget.max_iterations));
    }
    if (budget.max_minor_iterations && *budget.max_minor_iterations < 1) {
        throw std::invalid_argument(
            fmt::format("SolveBudget::minor_budget must be empty or >= 1, got {}",
                        *budget.max_minor_iterations));
    }
}

namespace detail {

DeclaredDiagnostics compute_declared_diagnostics(const Vec &x, const Vec &lambda_e,
                                                 const Vec &lambda_i, const Vec &z, const Vec &grad,
                                                 const SpMatRM &Je, const SpMatRM &Ji,
                                                 const Vec &ce, const Vec &ci, const Vec &lower,
                                                 const Vec &upper,
                                                 const std::vector<Index> &excluded_coordinates,
                                                 std::optional<double> bound_activity_tol) {
    // The block shapes this overload alone can check -- the ones that vanish
    // once the pieces are folded into one vector.
    const Index n = x.size();
    if (grad.size() != n) {
        throw std::invalid_argument(fmt::format(
            "compute_declared_diagnostics: x has {} entries and grad has {}", n, grad.size()));
    }
    if (lambda_e.size() != ce.size()) {
        throw std::invalid_argument(
            fmt::format("compute_declared_diagnostics: lambda_e has {} entries and ce has {}; the "
                        "declared equality block is one width",
                        lambda_e.size(), ce.size()));
    }
    if (lambda_i.size() != ci.size()) {
        throw std::invalid_argument(
            fmt::format("compute_declared_diagnostics: lambda_i has {} entries and ci has {}; the "
                        "declared inequality block is one width",
                        lambda_i.size(), ci.size()));
    }
    if (ce.size() > 0 && (Je.rows() != ce.size() || Je.cols() != n)) {
        throw std::invalid_argument(
            fmt::format("compute_declared_diagnostics: Je is {}x{}, expected {}x{}", Je.rows(),
                        Je.cols(), ce.size(), n));
    }
    if (ci.size() > 0 && (Ji.rows() != ci.size() || Ji.cols() != n)) {
        throw std::invalid_argument(
            fmt::format("compute_declared_diagnostics: Ji is {}x{}, expected {}x{}", Ji.rows(),
                        Ji.cols(), ci.size(), n));
    }

    // grad L = grad f + Je^T lambda_e + Ji^T lambda_i, WITHOUT the bound term.
    // The bound term is subtracted per coordinate downstream, where the
    // exclusion set is applied.
    Vec grad_lag = grad;
    if (ce.size() > 0) {
        grad_lag += Je.transpose() * lambda_e;
    }
    if (ci.size() > 0) {
        grad_lag += Ji.transpose() * lambda_i;
    }
    return compute_declared_diagnostics_from_grad_lag(
        x, lambda_i, z, grad_lag, ce, ci, lower, upper, excluded_coordinates, bound_activity_tol);
}

DeclaredDiagnostics compute_declared_diagnostics_from_grad_lag(
    const Vec &x, const Vec &lambda_i, const Vec &z, const Vec &grad_lag, const Vec &ce,
    const Vec &ci, const Vec &lower, const Vec &upper,
    const std::vector<Index> &excluded_coordinates, std::optional<double> bound_activity_tol) {
    check_core_shapes(x, lambda_i, z, grad_lag, ci, lower, upper);
    if (bound_activity_tol && !(*bound_activity_tol >= 0.0 && std::isfinite(*bound_activity_tol))) {
        throw std::invalid_argument(fmt::format(
            "compute_declared_diagnostics: bound_activity_tol must be finite and >= 0, got {}",
            *bound_activity_tol));
    }

    const Index n = x.size();
    const Index me = ce.size();
    const Index mi = ci.size();

    // DEFAULT-CONSTRUCTED IS ALL-NaN, and every early return below leans on
    // that: an unmeasurable point reports UNMEASURED, never a zero residual.
    DeclaredDiagnostics d;

    // THE FINITENESS GATE, and the reason it is here rather than left to the
    // caller: std::max propagates a NaN unpredictably (max(NaN, 3.0) is 3.0 on
    // this platform's libc++), so a single non-finite entry could otherwise
    // produce a finite-looking inf-norm that measured nothing. Every engine
    // already refuses to build a stash at an unevaluable point; this makes the
    // promise structural rather than by convention.
    if (!x.allFinite() || !z.allFinite() || !grad_lag.allFinite() || !ce.allFinite() ||
        !ci.allFinite() || !lambda_i.allFinite()) {
        return d;
    }

    // The excluded set, as a dense mask: the sets are tiny (one entry per
    // bound-fixed variable) but the loop below is O(n), so a per-coordinate
    // linear search over the set would be the only quadratic term here.
    std::vector<bool> excluded(static_cast<std::size_t>(n), false);
    for (const Index idx : excluded_coordinates) {
        if (idx >= 0 && idx < n) {
            excluded[static_cast<std::size_t>(idx)] = true;
        }
    }

    // --- the two CONSTRAINT-BLOCK passes ----------------------------------
    // The equality block's inf-norm; 0 on a problem with no declared equality
    // rows, which is the inf-norm of an empty vector and matches both engines'
    // own econ measures.
    d.feasibility_e = me > 0 ? ce.lpNorm<Eigen::Infinity>() : 0.0;

    // The POSITIVE PART of the inequality rows (the feasible set is ci <= 0)
    // and the inequality complementarity products, over the one block they
    // both read. MAGNITUDES for the products, like the violation beside them:
    // at a feasible point every product is already non-negative, and at an
    // infeasible one a signed product would silently drop out of the inf-norm.
    double fi = 0.0;
    double cp = 0.0;
    for (Index j = 0; j < mi; ++j) {
        fi = std::max(fi, std::max(0.0, ci(j)));
        cp = std::max(cp, std::abs(lambda_i(j) * ci(j)));
    }

    // --- THE ONE COORDINATE PASS ------------------------------------------
    // ONE loop over the declared coordinates, as intended (an earlier
    // implementation ran three).
    // The three quantities it accumulates are independent maxima over the same
    // index set, so folding them changes no value -- std::max over a set of
    // finite doubles does not depend on the order it is taken in, and the
    // finiteness gate above has already refused the only inputs that could
    // make that false.
    //
    // STATIONARITY is grad L - z over the coordinates that were MEASURED. An
    // excluded coordinate is one the producing engine has no row for at all
    // (an interior-point MakeParameter elimination): its reduced gradient
    // reports 0 there, and a 0 that means "no row" must not enter an inf-norm
    // beside 0s that mean "stationary". The other two quantities read the box,
    // which the declaration carries for every coordinate, excluded or not.
    //
    // THE BOUND VIOLATION is part of feasibility because the box is part of
    // the declared problem: a point outside it is infeasible whether or not
    // any row says so.
    //
    // THE BOUND PRICES use the CANONICAL SPLIT -- max(z,0) * (x - l) and
    // max(-z,0) * (u - x) -- because a signed z = zL - zU cannot recover two
    // separate prices at a two-sided bound where both are positive. Where an
    // engine holds the two prices separately -- the interior-point barrier
    // does -- its own two-price measure stays on its own result
    // (IpmResult::barr_inf). An infinite bound contributes NOTHING to either
    // term: there is no price to pay at a bound that does not exist, and
    // 0 * inf is not a measurement.
    //
    // ACTIVITY ATTRIBUTION (bound_activity_tol set; the SQP passes it). A signed
    // z cannot say which bound it prices, and the sign alone is the wrong
    // witness where an active-set engine reports z = grad L at an ACTIVE bound:
    // a rounding-level wrong-signed price at an active lower bound would be read
    // as an upper-bound price and multiplied by the distance to that upper bound
    // (up to 1e9 on a declared box), a complementarity no KKT reading supports.
    // So where EXACTLY ONE finite bound is active within the tolerance, z is
    // that bound's price: its product is |z| times the distance to THAT bound,
    // and a wrong-signed z there is a DUAL-SIGN violation, charged at |z| to
    // `stationarity` -- the dual residual of the sign-constrained KKT system,
    // in the units of grad L, as the SQP's own termination test reads it. A
    // price on a bound that does not exist (z > 0 with no finite lower bound,
    // z < 0 with no finite upper one) is charged the same way. With both bounds
    // active (a fixed or near-fixed variable) or neither, the sign is the only
    // witness and the canonical split stands: it is the unique sign-feasible
    // split of z and the one with the smallest products -- except a FIXED
    // variable (l == u), an equality with a sign-free price and no
    // complementarity condition, which is charged nothing. Whenever z has the
    // right sign at its active bound -- or no tolerance is given at all (the
    // interior-point engine, whose z = zL - zU is a difference of two positive
    // prices) -- every value below equals the canonical-split value exactly.
    double st = 0.0;
    bool measured_any = false;
    for (Index i = 0; i < n; ++i) {
        const bool fin_l = std::isfinite(lower(i));
        const bool fin_u = std::isfinite(upper(i));
        double sign_violation = 0.0;
        bool attributed = false;
        if (fin_l) {
            fi = std::max(fi, std::max(0.0, lower(i) - x(i)));
        }
        if (fin_u) {
            fi = std::max(fi, std::max(0.0, x(i) - upper(i)));
        }
        if (bound_activity_tol) {
            const double tol = *bound_activity_tol;
            const bool at_l = fin_l && (x(i) - lower(i)) <= tol;
            const bool at_u = fin_u && (upper(i) - x(i)) <= tol;
            if (fin_l && fin_u && lower(i) == upper(i)) {
                // A FIXED variable: the two bounds are one equality, x = l,
                // whose price is free in sign and carries no complementarity
                // condition at all. Its violation |x - l| is already in
                // `feasibility_i`; multiplying it by a free (often large)
                // price would report primal infeasibility a second time, in
                // the wrong units. Nothing is charged here.
                attributed = true;
            } else if (at_l != at_u) {
                attributed = true;
                if (at_l) {
                    cp = std::max(cp, std::abs(z(i) * (x(i) - lower(i))));
                    sign_violation = std::max(-z(i), 0.0);
                } else {
                    cp = std::max(cp, std::abs(z(i) * (upper(i) - x(i))));
                    sign_violation = std::max(z(i), 0.0);
                }
            } else if (!at_l) {
                // Neither bound active: a price on an ABSENT bound.
                if (!fin_l && z(i) > 0.0) {
                    sign_violation = z(i);
                } else if (!fin_u && z(i) < 0.0) {
                    sign_violation = -z(i);
                }
            }
        }
        if (!attributed) {
            if (fin_l) {
                cp = std::max(cp, std::abs(std::max(z(i), 0.0) * (x(i) - lower(i))));
            }
            if (fin_u) {
                cp = std::max(cp, std::abs(std::max(-z(i), 0.0) * (upper(i) - x(i))));
            }
        }
        if (!excluded[static_cast<std::size_t>(i)]) {
            st = std::max(st, std::max(std::abs(grad_lag(i) - z(i)), sign_violation));
            measured_any = true;
        }
    }
    if (measured_any) {
        d.stationarity = st;
    }
    // else: every coordinate excluded -- nothing was measured, so the NaN the
    // default carries stands.
    d.feasibility_i = fi;
    d.complementarity = cp;

    return d;
}

// ONE VALUE FOR ONE POINT (M8 API round): see result_access.h. A pure copy -- no arithmetic --
// of `g` where x is equal, and of the diagnostics under exact equality on every vector the four
// diagnostics are a function of, so it never carries a number across two different multiplier
// vectors (a rescaled re-measurement, a differently swept price, a non-finite point all fail the
// test and keep their own).
void carry_returned_point_diagnostics(SolveResult &result) {
    if (!result.best_iterate.has_value()) {
        return;
    }
    IterationSnapshot &best = *result.best_iterate;
    const auto same = [](const Vec &a, const Vec &b) {
        return a.size() == b.size() && (a.array() == b.array()).all();
    };
    if (result.x.size() == 0 || !same(result.x, best.x)) {
        return;
    }
    // One x, one g: the two are formed at different times, and an evaluation between them (the
    // re-measurement of a scaled SQP solve) can have the problem's own values at x for one only.
    // A row the result has no value for keeps the one measured.
    if (best.g.size() == result.g.size()) {
        for (Index i = 0; i < best.g.size(); ++i) {
            if (!std::isnan(result.g[i])) {
                best.g[i] = result.g[i];
            }
        }
    }
    if (!same(result.lambda, best.lambda) || !same(result.z, best.z) || !same(result.g, best.g)) {
        return;
    }
    best.stationarity = result.stationarity;
    best.feasibility = result.feasibility;
    best.complementarity = result.complementarity;
}

} // namespace detail

IterationSnapshot snapshot(const IterationEvent &event) {
    IterationSnapshot out;
    out.iteration = event.iteration;
    out.event_index = event.event_index;
    out.recovering = event.recovering;
    out.f = event.f;
    out.stationarity = event.stationarity;
    out.feasibility = event.feasibility;
    out.complementarity = event.complementarity;
    out.step_norm = event.step_norm;
    out.elapsed_seconds = event.elapsed_seconds;
    out.x = event.x;
    out.lambda = event.lambda;
    out.z = event.z;
    out.g = event.g;
    out.row_violation = event.row_violation;
    out.z_lower = event.z_lower;
    out.z_upper = event.z_upper;
    out.ipm = event.ipm;
    out.sqp = event.sqp;
    return out;
}

} // namespace hven
