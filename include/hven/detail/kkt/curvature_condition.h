// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).
#pragma once

#include <algorithm>
#include <cmath>

#include <Eigen/Core>
#include <Eigen/SparseCore>

#include <hven/core/types.h>

namespace hven::detail {

/// The inertia-free curvature test (Chiang & Zavala 2016, Comput. Optim. Appl. 64(2), Eq. (28)) on
/// the raw solution @p x of K x = rhs, the direction being -x. K is the factored KKT matrix
/// (upper triangle stored) in the Lagrangian convention f + lambda'c:
///   [W + Sigma + delta_w I   J'       ] [d      ]     [grad phi + J'lambda]
///   [J                       -delta_c I] [dlambda] = - [c                 ].
/// With d the primal and slack part of the direction, J d read from K's constraint rows, and
/// lambda+ = lambda + dlambda (@p xsl's multiplier block plus the direction's),
///   d'(W + Sigma + delta_w I) d + max((lambda+)'(J d), 0) >= kappa d'd.
///
/// DEPARTURE FROM THE PUBLISHED FORM, on purpose. The paper writes the constraint term as
/// max(-(lambda+)'c, 0), using c = -J d -- which holds in their system (4), where no dual
/// regularization block appears. Here the test runs exactly when the ladder may have applied
/// delta_c > 0, and then J d - delta_c dlambda = -c: c is not -J d, and the published reading can
/// pass an ascent direction even at c = 0 (H = J = delta_c = 1, lambda = 10, grad phi = -1:
/// grad phi'd = +9/2 with the test passing). Reading J d keeps the guarantee the test exists for,
/// from the stationarity row alone (so solve error in the feasibility row drops out too):
///   grad phi'd <= -kappa d'd + max(-(lambda+)'(J d), 0) + e1'd,   e1 the stationarity residual.
/// With delta_c = 0 and an exact solve it equals the published form.
///
/// @p w and @p kw are scratch (the direction with its multiplier block zeroed, and K w). A
/// non-finite left side returns true: a non-finite direction is screened where the solver negates
/// it (IpmSolverImpl: `GoodStep` requires a finite DXSL), which runs no line search on it.
template <class Matrix>
bool curvature_condition_holds(const Matrix &kkt_upper, const Eigen::VectorXd &x,
                               const Eigen::VectorXd &xsl, Index nps, Index ncons, double kappa,
                               Eigen::VectorXd &w, Eigen::VectorXd &kw) {
    w = x; // the sign of d does not enter the quadratic form; J d = -(J x) is handled below
    w.tail(ncons).setZero();
    kw.noalias() = kkt_upper.template selfadjointView<Eigen::Upper>() * w;
    const double dwd = w.head(nps).dot(kw.head(nps));
    const double dd = w.head(nps).squaredNorm();
    // kw's constraint block is J x (w's multiplier block is zero, so delta_c does not enter), and
    // d = -x: (lambda+)'(J d) = -(lambda - x_lambda)'(J x).
    const double lambda_plus_jd = -(xsl.tail(ncons) - x.tail(ncons)).dot(kw.tail(ncons));
    const double lhs = dwd + std::max(lambda_plus_jd, 0.0);
    if (!std::isfinite(lhs) || !std::isfinite(dd))
        return true;
    return lhs >= kappa * dd;
}

} // namespace hven::detail
