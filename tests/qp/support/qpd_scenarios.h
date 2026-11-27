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

/// The engine-level closing re-pick. n = 3; x1 and x2 are unbounded; the equality x0 + 1e-5 x1 = 0
/// is the working row of x0's column; x2 is in no row (g2 = -1 keeps the face after the pin from
/// being a vertex). The first pass steps along p = (-1e-5, 1, 1) / (1 + 1e-10) in (x0, x1) and 1 in
/// x2; row 0 (a = (-1, -1e-6, 0), pivot ~9e-6) is the first pass's blocker at alpha_min = 0.5 (1 +
/// 1e-10), and the lower bound of x0 -- 1e-13 deeper, pivot |p0| ~ 1e-5 -- is the band's (delta_0 =
/// kappa_H * ftol * colcap_0 = 1.58e-13 >= 1e-13). The pin displaces x0 by 1e-13 and leaves the
/// equality's residual -1e-13. Hand-derived: pass 1 re-picks and flags (the equality is tracked;
/// one budget unit), and its own moving step is the first closing pass; pass 2 is the first flagged
/// pass (one budget unit), its EQP closes the residual (x1 moves 1e-8) while x2 moves 0.5 to its
/// minimiser, no row blocks (row 0's rate is -1e-14), so it completes with alpha = 1 (the second
/// closing pass) and the full step clears the flag; pass 3 is the KKT point (zero motion; the pin's
/// multiplier ~5e4 > 0). Budget 2(n + mi) = 8: consumed 2.
///
/// The third variable is load-bearing. With x2 absent, the pin and the equality make pass 2's face
/// a vertex: its free block is empty, hence stationary, and the 1e-13 residual is not structural (a
/// band re-pick's residual is at most kappa_H * ftol * scale, I-1a.3, far inside row_tolerance), so
/// the walk's KKT-point test (its stationary-on-working-set disjunct) accepts the point without a
/// step: no closing pass runs and the flag is never cleared by an event.
inline hven::detail::QpProblem qpd_closing_scenario() {
    hven::detail::QpProblem qp;
    qp.H = qpd_upper_from(Eigen::MatrixXd::Identity(3, 3));
    qp.g = Vec(3);
    qp.g << 0.0, -1.0, -1.0;
    Eigen::MatrixXd E(1, 3);
    E << 1.0, 1e-5, 0.0;
    qp.Ae = E.sparseView();
    qp.be = Vec::Zero(1);
    Eigen::MatrixXd A(1, 3);
    A << -1.0, -1e-6, 0.0;
    qp.Ai = A.sparseView();
    qp.bi = Vec::Constant(1, 4.5e-6);
    qp.lower = Vec(3);
    qp.lower << -(5e-6 + 1e-13), -1e30, -1e30;
    qp.upper = Vec(3);
    qp.upper << 1.0, 1e30, 1e30;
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
