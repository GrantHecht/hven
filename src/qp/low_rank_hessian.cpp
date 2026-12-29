// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// low_rank_hessian.cpp -- the checks and dense products of detail/qp/low_rank_hessian.h.

#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>

#include <fmt/format.h>

#include <hven/detail/qp/low_rank_hessian.h>

namespace hven::detail {

namespace {

[[noreturn]] void bad(const std::string &why) {
    throw std::invalid_argument(fmt::format("LowRankHessian: {}", why));
}

} // namespace

void check_low_rank_hessian(const LowRankHessian &h) {
    if (h.u == nullptr || h.theta == nullptr || h.v == nullptr) {
        bad("a low-rank Hessian needs u, theta and v");
    }
    const Eigen::MatrixXd &u = *h.u;
    const Eigen::VectorXd &theta = *h.theta;
    const Eigen::MatrixXd &v = *h.v;
    const Index n_struct = h.vars;
    if (n_struct < 0) {
        bad(fmt::format("vars = {} must be >= 0", n_struct));
    }
    const Index p = u.cols();
    const Index q = v.cols();
    if (theta.size() != p) {
        bad(fmt::format("theta has size {}, u has {} columns", theta.size(), p));
    }
    for (Index k = 0; k < theta.size(); ++k) {
        if (!std::isfinite(theta(k)) || !(theta(k) > 0.0)) {
            bad(fmt::format("theta({}) = {} must be finite and > 0", k, theta(k)));
        }
    }
    if (p > 0 && u.rows() != n_struct) {
        bad(fmt::format("u has {} rows, expected vars = {}", u.rows(), n_struct));
    }
    if (q > 0 && v.rows() != n_struct) {
        bad(fmt::format("v has {} rows, expected vars = {}", v.rows(), n_struct));
    }
    if (n_struct == 0 && (p > 0 || q > 0)) {
        bad("auxiliary columns with vars = 0");
    }
    if ((p > 0 && !u.allFinite()) || (q > 0 && !v.allFinite())) {
        bad("u or v has a non-finite entry");
    }
}

void add_low_rank_product(const LowRankHessian &h, const Vec &x, Vec &hx) {
    const Index nv = h.vars;
    const Mat &u = *h.u;
    const Mat &v = *h.v;
    const Vec &theta = *h.theta;
    const auto xv = x.head(nv);
    if (u.cols() > 0) {
        const Vec ux = u.transpose() * xv;
        const Vec w = theta.cwiseProduct(ux);
        hx.head(nv).noalias() += u * w;
    }
    if (v.cols() > 0) {
        const Vec vx = v.transpose() * xv;
        hx.head(nv).noalias() -= v * vx;
    }
}

void add_low_rank_magnitudes(const LowRankHessian &h, const Vec &x, Vec &m) {
    const Index nv = h.vars;
    const Vec xabs = x.head(nv).cwiseAbs();
    if (h.u->cols() > 0) {
        const Mat u_abs = h.u->cwiseAbs();
        const Vec u_abs_x = u_abs.transpose() * xabs;
        const Vec w_abs = h.theta->cwiseProduct(u_abs_x);
        m.head(nv) += u_abs * w_abs;
    }
    if (h.v->cols() > 0) {
        const Mat v_abs = h.v->cwiseAbs();
        const Vec v_abs_x = v_abs.transpose() * xabs;
        m.head(nv) += v_abs * v_abs_x;
    }
}

} // namespace hven::detail
