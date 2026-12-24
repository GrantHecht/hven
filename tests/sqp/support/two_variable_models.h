// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// two_variable_models.h -- two-variable models with one equality row for the inner-boundary tests,
// each with a hook that every evaluation calls first. The row can be declared twice, the second
// time at twice the scale: the equality basis then sets one of the two aside.

#include <cmath>
#include <functional>
#include <limits>

#include <hven/core/types.h>
#include <hven/detail/model/nlp_model.h>

namespace hven::test_support {

enum class Evaluation { kValue, kGradient, kEqualities, kInequalities, kHessian, kJacobian };

/// min f(x) s.t. c(x) = 0, x in R^2, both given by their derivatives at x.
class TwoVariableModel : public hven::detail::NlpModel {
  public:
    std::function<void(Evaluation)> on_evaluation;
    bool row_twice = false;

    Index n() const override { return 2; }
    Index me() const override { return row_twice ? 2 : 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override {
        see(Evaluation::kValue);
        return f(x(0), x(1));
    }
    Vec eval_grad(const Vec &x) const override {
        see(Evaluation::kGradient);
        return g(x(0), x(1));
    }
    Vec eval_ce(const Vec &x) const override {
        see(Evaluation::kEqualities);
        return Vec::LinSpaced(me(), 1.0, me()) * c(x(0), x(1));
    }
    Vec eval_ci(const Vec &) const override {
        see(Evaluation::kInequalities);
        return Vec(0);
    }
    SpMatRM eval_hess(const Vec &x, double s, const Vec &le, const Vec &) const override {
        see(Evaluation::kHessian);
        const Vec h = curvature(x(0), x(1), s, row_twice ? le(0) + 2.0 * le(1) : le(0));
        SpMatRM out(2, 2);
        out.insert(0, 0) = h(0);
        out.insert(1, 1) = h(1);
        out.makeCompressed();
        return out;
    }
    SpMatRM eval_jac_e(const Vec &x) const override {
        see(Evaluation::kJacobian);
        const Vec a = row(x(0), x(1));
        SpMatRM out(me(), 2);
        for (Index r = 0; r < me(); ++r) {
            const double times = static_cast<double>(r + 1);
            out.insert(r, 0) = times * a(0);
            out.insert(r, 1) = times * a(1);
        }
        out.makeCompressed();
        return out;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    const Vec &lower() const override { return lower_; }
    const Vec &upper() const override { return upper_; }
    Vec start_point() const override { return start_; }

  protected:
    TwoVariableModel(double x0, double x1, double bound)
        : TwoVariableModel(x0, x1, -bound, bound) {}
    TwoVariableModel(double x0, double x1, double lower, double upper)
        : start_(pair(x0, x1)), lower_(Vec::Constant(2, lower)), upper_(Vec::Constant(2, upper)) {}
    static Vec pair(double a, double b) {
        Vec v(2);
        v << a, b;
        return v;
    }
    virtual double f(double a, double b) const = 0;
    virtual Vec g(double a, double b) const = 0;
    virtual double c(double a, double b) const = 0;
    virtual Vec row(double a, double b) const = 0;
    /// The diagonal of s Hf + l Hc.
    virtual Vec curvature(double a, double b, double s, double l) const = 0;

  private:
    void see(Evaluation e) const {
        if (on_evaluation) {
            on_evaluation(e);
        }
    }
    Vec start_, lower_, upper_;
};

/// min 1/2 |x|^2 - x0  s.t.  x0 + x1 = 2,  |x| <= 10. Solution (1.5, 0.5).
struct LineProblem final : TwoVariableModel {
    LineProblem(double x0, double x1) : TwoVariableModel(x0, x1, 10.0) {}
    double f(double a, double b) const override { return 0.5 * (a * a + b * b) - a; }
    Vec g(double a, double b) const override { return pair(a - 1.0, b); }
    double c(double a, double b) const override { return a + b - 2.0; }
    Vec row(double, double) const override { return pair(1.0, 1.0); }
    Vec curvature(double, double, double s, double) const override { return pair(s, s); }
};

/// The line problem on 0 <= x <= 10, from a point that is outside by a rounding error, where the
/// second derivative does not exist. The solver moves the point onto its bound.
struct EdgeProblem final : TwoVariableModel {
    EdgeProblem() : TwoVariableModel(-1e-17, 2.0, 0.0, 10.0) {}
    double f(double a, double b) const override { return 0.5 * (a * a + b * b) - a; }
    Vec g(double a, double b) const override { return pair(a - 1.0, b); }
    double c(double a, double b) const override { return a + b - 2.0; }
    Vec row(double, double) const override { return pair(1.0, 1.0); }
    Vec curvature(double a, double, double s, double) const override {
        return pair(a < 0.0 ? std::numeric_limits<double>::infinity() : s, s);
    }
};

/// N. Maratos's example: min 2 (|x|^2 - 1) - x0  s.t.  |x|^2 = 1. Solution (1, 0); a full step from
/// a feasible point raises both the objective and the violation, so a correction is solved.
struct CircleProblem final : TwoVariableModel {
    CircleProblem() : TwoVariableModel(std::cos(0.1), std::sin(0.1), 1e20) {}
    double f(double a, double b) const override { return 2.0 * (a * a + b * b - 1.0) - a; }
    Vec g(double a, double b) const override { return pair(4.0 * a - 1.0, 4.0 * b); }
    double c(double a, double b) const override { return a * a + b * b - 1.0; }
    Vec row(double a, double b) const override { return pair(2.0 * a, 2.0 * b); }
    Vec curvature(double, double, double s, double l) const override {
        return pair(4.0 * s + 2.0 * l, 4.0 * s + 2.0 * l);
    }
};

/// min ln(1 + x0^2) - x1  s.t.  (1 + x0^2)^2 + x1^2 = 4, from (2, 2). Solution (0, sqrt(3)). The
/// Lagrangian's Hessian is indefinite on the way, so the semismooth engine shifts it.
struct LogProblem final : TwoVariableModel {
    LogProblem() : TwoVariableModel(2.0, 2.0, 1e20) {}
    double f(double a, double b) const override { return std::log(1.0 + a * a) - b; }
    Vec g(double a, double) const override { return pair(2.0 * a / (1.0 + a * a), -1.0); }
    double c(double a, double b) const override {
        return (1.0 + a * a) * (1.0 + a * a) + b * b - 4.0;
    }
    Vec row(double a, double b) const override { return pair(4.0 * a * (1.0 + a * a), 2.0 * b); }
    Vec curvature(double a, double, double s, double l) const override {
        const double p = 1.0 + a * a;
        return pair(s * (2.0 - 2.0 * a * a) / (p * p) + l * (4.0 + 12.0 * a * a), 2.0 * l);
    }
};

/// A steep curved valley, x1 = -1000 x0^2, that long steps leave: from a radius of 8 the
/// feasibility restoration runs. With a steepness of 5 the solve then goes on to the solution
/// (5e-7, -2.5e-10); without it the objective is nearly linear along x1, the restoration sub-solve
/// is long, rejects steps, and fails.
struct ValleyProblem final : TwoVariableModel {
    static constexpr double kOptimum = -2.5e-9;
    explicit ValleyProblem(double steepness = 5.0)
        : TwoVariableModel(0.0, 0.5, 1e20), k(steepness) {}
    double f(double a, double b) const override {
        return -10.0 * b + k * b * b - 0.01 * a + 0.0005 * a * a;
    }
    Vec g(double a, double b) const override { return pair(0.001 * a - 0.01, 2.0 * k * b - 10.0); }
    double c(double a, double b) const override { return b + 1000.0 * a * a; }
    Vec row(double a, double) const override { return pair(2000.0 * a, 1.0); }
    Vec curvature(double, double, double s, double l) const override {
        return pair(0.001 * s + 2000.0 * l, 2.0 * k * s);
    }
    double k;
};

} // namespace hven::test_support
