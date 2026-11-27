// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// QPD test scenarios shared by the ordinary suite (test_degeneracy_bands.cpp) and the seam suite
// (seam/test_qpd_walk_seam.cpp): one QP, built in one place, so both read the same solve.

#include <Eigen/Dense>

#include <hven/detail/qp/qp_problem.h>
#include <hven/qp/qp_types.h>

namespace hven::test_support {

inline SpMatRM qpd_upper_from(const Eigen::MatrixXd &full) {
    return Eigen::MatrixXd(full.triangularView<Eigen::Upper>()).sparseView();
}

/// The engine-level closing re-pick. n = 2; x1 is unbounded; the equality x0 + 1e-5 x1 = 0 is the
/// working row of x0's column. The first pass steps along p = (-1e-5, 1); row 0 (a = (-1, -1e-6),
/// pivot 9e-6) is the first pass's blocker at alpha = 0.5, and the lower bound of x0 -- 1e-13
/// deeper, pivot |p0| = 1e-5 -- is the band's. The pin displaces x0 by 1e-13, the equality's
/// residual is closed by x1 moving 1e-8 (past step_tol) on the next pass, which completes with
/// alpha = 1. Hand-derived: pass 1 re-picks and flags (the equality is tracked), pass 2 is the
/// first flagged pass (one budget unit), moves, and its full step clears the flag; pass 3 is the
/// KKT point. Budget 2(n + mi) = 6: consumed 2.
inline hven::detail::QpProblem qpd_closing_scenario() {
    hven::detail::QpProblem qp;
    qp.H = qpd_upper_from(Eigen::MatrixXd::Identity(2, 2));
    qp.g = Vec(2);
    qp.g << 0.0, -1.0;
    Eigen::MatrixXd E(1, 2);
    E << 1.0, 1e-5;
    qp.Ae = E.sparseView();
    qp.be = Vec::Zero(1);
    Eigen::MatrixXd A(1, 2);
    A << -1.0, -1e-6;
    qp.Ai = A.sparseView();
    qp.bi = Vec::Constant(1, 4.5e-6);
    qp.lower = Vec(2);
    qp.lower << -(5e-6 + 1e-13), -1e30;
    qp.upper = Vec(2);
    qp.upper << 1.0, 1e30;
    return qp;
}

inline QpOptions qpd_closing_options(bool band) {
    QpOptions o;
    o.primal_regularization = 0.0;
    o.dual_regularization = 0.0;
    o.degeneracy_ratio_band = band;
    return o;
}

} // namespace hven::test_support
