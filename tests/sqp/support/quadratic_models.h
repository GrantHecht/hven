// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// Small problems with quadratic rows, for solves on the active-set kernel.

#include <limits>
#include <string>
#include <utility>
#include <vector>

#include <hven/core/types.h>
#include <hven/detail/model/nlp_model.h>
#include <hven/model/nlp.h>

namespace hven::test_support {

using namespace hven::detail;

constexpr double kInf = std::numeric_limits<double>::infinity();

/// min y^2/2 + g y  s.t.  r - s x - q x^2/2 <= 0, 0 <= x <= W, from (x0, 0), with q such that the
/// row is met at x = W by (f - 1) r. The row is concave: its violation falls faster than its
/// linearization says.
struct FlatStartRow final : NlpModel {
    double r, s, q, g, x0;
    Vec lo, up;
    FlatStartRow(double r_in, double s_in, double width, double f, double g_in, double x0_in)
        : r(r_in), s(s_in), q(2.0 * (f * r_in - s_in * width) / (width * width)), g(g_in),
          x0(x0_in), lo(2), up(2) {
        lo << 0.0, -kInf;
        up << width, kInf;
    }
    Index n() const override { return 2; }
    Index me() const override { return 0; }
    Index mi() const override { return 1; }
    double eval_f(const Vec &x) const override { return 0.5 * x(1) * x(1) + g * x(1); }
    Vec eval_grad(const Vec &x) const override {
        Vec out(2);
        out << 0.0, x(1) + g;
        return out;
    }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &x) const override {
        Vec c(1);
        c << r - s * x(0) - 0.5 * q * x(0) * x(0);
        return c;
    }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 2); }
    SpMatRM eval_jac_i(const Vec &x) const override {
        SpMatRM j(1, 2);
        j.insert(0, 0) = -s - q * x(0);
        j.insert(0, 1) = 0.0;
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_hess(const Vec &, double sigma, const Vec &, const Vec &li) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = -q * li(0);
        h.insert(0, 1) = 0.0;
        h.insert(1, 1) = sigma;
        h.makeCompressed();
        return h;
    }
    const Vec &lower() const override { return lo; }
    const Vec &upper() const override { return up; }
    Vec start_point() const override {
        Vec x(2);
        x << x0, 0.0;
        return x;
    }
};

/// min x'Hx/2 + g'x over rows x'Qx/2 + a'x + b, `me` of them = 0 and the others <= 0, from x0.
struct QuadraticRows final : NlpModel {
    struct Row {
        Mat Q;
        Vec a;
        double b;
    };
    Mat H;
    Vec g, x0;
    std::vector<Row> rows;
    Index m_e;
    Vec lo, up;
    double cubic = 0.0; ///< f has cubic * x1^3 besides

    QuadraticRows(Mat H_in, Vec g_in, Vec x0_in, std::vector<Row> rows_in, Index me_in)
        : H(std::move(H_in)), g(std::move(g_in)), x0(std::move(x0_in)), rows(std::move(rows_in)),
          m_e(me_in), lo(Vec::Constant(x0.size(), -kInf)), up(Vec::Constant(x0.size(), kInf)) {}
    Index n() const override { return x0.size(); }
    Index me() const override { return m_e; }
    Index mi() const override { return static_cast<Index>(rows.size()) - m_e; }
    double eval_f(const Vec &x) const override {
        return 0.5 * x.dot(H * x) + g.dot(x) + cubic * x(0) * x(0) * x(0);
    }
    Vec eval_grad(const Vec &x) const override {
        Vec out = H * x + g;
        out(0) += 3.0 * cubic * x(0) * x(0);
        return out;
    }
    Vec values(Index from, Index count, const Vec &x) const {
        Vec c(count);
        for (Index k = 0; k < count; ++k) {
            const Row &r = rows[static_cast<std::size_t>(from + k)];
            c(k) = 0.5 * x.dot(r.Q * x) + r.a.dot(x) + r.b;
        }
        return c;
    }
    SpMatRM jacobian(Index from, Index count, const Vec &x) const {
        SpMatRM j(count, n());
        for (Index k = 0; k < count; ++k) {
            const Row &r = rows[static_cast<std::size_t>(from + k)];
            const Vec row = r.Q * x + r.a;
            for (Index i = 0; i < n(); ++i) {
                j.insert(k, i) = row(i);
            }
        }
        j.makeCompressed();
        return j;
    }
    Vec eval_ce(const Vec &x) const override { return values(0, me(), x); }
    Vec eval_ci(const Vec &x) const override { return values(me(), mi(), x); }
    SpMatRM eval_jac_e(const Vec &x) const override { return jacobian(0, me(), x); }
    SpMatRM eval_jac_i(const Vec &x) const override { return jacobian(me(), mi(), x); }
    SpMatRM eval_hess(const Vec &x, double sigma, const Vec &le, const Vec &li) const override {
        Mat sum = sigma * H;
        sum(0, 0) += 6.0 * sigma * cubic * x(0);
        for (std::size_t k = 0; k < rows.size(); ++k) {
            const auto i = static_cast<Index>(k);
            sum += (i < m_e ? le(i) : li(i - m_e)) * rows[k].Q;
        }
        SpMatRM h(n(), n());
        for (Index i = 0; i < n(); ++i) {
            for (Index j = i; j < n(); ++j) {
                h.insert(i, j) = sum(i, j);
            }
        }
        h.makeCompressed();
        return h;
    }
    const Vec &lower() const override { return lo; }
    const Vec &upper() const override { return up; }
    Vec start_point() const override { return x0; }
};

/// The row of FlatStartRow(1e-5, 1e-9, 10, 1.01, -5, 0) beside y + w = 3 and twice that row, with
/// w^2/2 + w added to the objective: y = 4.5 and w = -1.5, with the multipliers l1 + 2 l2 = 1/2.
inline QuadraticRows flat_start_beside_a_row_twice() {
    const FlatStartRow flat(1e-5, 1e-9, 10.0, 1.01, -5.0, 0.0);
    Mat h = Mat::Zero(3, 3);
    h(1, 1) = h(2, 2) = 1.0;
    Mat q = Mat::Zero(3, 3);
    q(0, 0) = -flat.q;
    QuadraticRows model(h, Vec{{0.0, -5.0, 1.0}}, Vec::Zero(3),
                        {{Mat::Zero(3, 3), Vec{{0.0, 1.0, 1.0}}, -3.0},
                         {Mat::Zero(3, 3), Vec{{0.0, 2.0, 2.0}}, -6.0},
                         {q, Vec{{-flat.s, 0.0, 0.0}}, flat.r}},
                        2);
    model.lo(0) = 0.0;
    model.up(0) = 10.0;
    return model;
}

/// (x^2 + y^2)/2, or with `saddle` x^4 - x^2/2 + y^2/2, with 0 <= x^2 + 2^-21 <= 1e19: a value of
/// the row that is formed from its distance to the far bound has no digit left.
struct BowlWithADistantBound final : Nlp {
    NlpDimensions dimensions() const override { return {2, 1, 1, 2}; }
    void bounds(VecRef xl, VecRef xu, VecRef gl, VecRef gu) const override {
        xl.setConstant(-kInf);
        xu.setConstant(kInf);
        gl[0] = 0.0;
        gu[0] = 1e19;
    }
    double eval_f(ConstVecRef x) const override {
        const double s = x[0] * x[0];
        return saddle ? s * (s - 0.5) + 0.5 * x[1] * x[1] : 0.5 * x.squaredNorm();
    }
    void eval_grad_f(ConstVecRef x, VecRef out) const override {
        out = x;
        if (saddle) {
            out[0] *= 4.0 * x[0] * x[0] - 1.0;
        }
    }
    void eval_g(ConstVecRef x, VecRef out) const override {
        out[0] = x[0] * x[0] + 0x1p-21;
        last_x = x[0];
    }
    void jacobian_structure(IndexVecRef r, IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_jacobian(ConstVecRef x, VecRef out) const override { out << 2.0 * x[0]; }
    void hessian_structure(IndexVecRef r, IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(ConstVecRef x, double s, ConstVecRef lambda, VecRef out) const override {
        out << s * (saddle ? 12.0 * x[0] * x[0] - 1.0 : 1.0) + 2.0 * lambda[0], s;
        if (only_at_zero && x[0] != 0.0) {
            out.setConstant(std::numeric_limits<double>::quiet_NaN());
        }
    }
    std::string name() const override { return "BowlWithADistantBound"; }
    bool saddle = false;
    bool only_at_zero = false;   // the Hessian is a number
    mutable double last_x = 0.0; // of the last row evaluation
};

} // namespace hven::test_support
