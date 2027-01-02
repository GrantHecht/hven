// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// A model that cannot be evaluated somewhere (core/errors.h), on the SQP engine, through the
// public handle: past the start point, an EvaluationError
// never leaves solve(), whatever part of the solve met it -- the feasibility restoration and the
// measurements a scaled solve takes after it has ended included -- and does what a non-finite
// value at the same call does.
//
// The models are pure functions; every call is recorded. A fault is placed by point (a rule on x)
// or by call index taken from a clean run of the same solve.

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <Eigen/Core>
#include <Eigen/SparseCore>
#include <fmt/format.h>
#include <gtest/gtest.h>

#include <hven/core/errors.h>
#include <hven/core/stop.h>
#include <hven/detail/model/nlp_model.h>
#include <hven/detail/model/nlp_problem_model.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/solver/result_access.h>
#include <hven/detail/sqp/column_scaling.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/detail/warmstart/sqp_warm_access.h>
#include <hven/model/nlp.h>
#include <hven/model/problem.h>
#include <hven/sqp/sqp_solver.h>
#include <hven/sqp/sqp_solver_types.h>
#include <hven/trace/trace.h>

#include "support/sqp_walk.h"

namespace {

using hven::test_support::with_sqp_walk;

using Eigen::MatrixXd;
using Eigen::VectorXd;
using Sparse = Eigen::SparseMatrix<double, Eigen::RowMajor>;
using hven::EvaluationError;
using hven::Index;
using hven::Problem;
using hven::SolveStatus;
using hven::SqpOptions;
using hven::SqpResult;
using hven::SqpSolver;
using hven::StopReason;

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();

enum class Kind { kF, kGrad, kG, kJac, kHess };
enum class Mode { kThrow, kNaN, kForeign };

const char *name(Kind k) {
    switch (k) {
    case Kind::kF:
        return "f";
    case Kind::kGrad:
        return "grad";
    case Kind::kG:
        return "g";
    case Kind::kJac:
        return "jac";
    case Kind::kHess:
        return "hess";
    }
    return "?";
}

// A small problem with dense derivatives.
struct Def {
    std::string label;
    bool feasible = true;
    VectorXd x0, xl, xu, gl, gu;
    std::function<double(const VectorXd &)> f;
    std::function<VectorXd(const VectorXd &)> grad;
    std::function<VectorXd(const VectorXd &)> g;
    std::function<MatrixXd(const VectorXd &)> jac;
    std::function<MatrixXd(const VectorXd &, double, const VectorXd &)> hess;
};

VectorXd vec2(double a, double b) {
    VectorXd v(2);
    v << a, b;
    return v;
}

struct Call {
    Kind kind;
    VectorXd x;
    bool failed;
};

constexpr const char *kModelWords = "the model cannot be evaluated here";

class RecordingNlp : public hven::Nlp {
  public:
    explicit RecordingNlp(Def def) : d(std::move(def)) {}

    Def d;
    Mode mode = Mode::kThrow;
    // True where the call with this kind, point and index fails.
    std::function<bool(Kind, const VectorXd &, std::size_t)> fault;
    // Changes the entries of a gradient or a constraint Jacobian after they were formed.
    std::function<void(Kind, const VectorXd &, hven::VecRef)> alter;
    mutable std::vector<Call> log;

    Index calls(Kind k) const {
        return std::count_if(log.begin(), log.end(), [k](const Call &c) { return c.kind == k; });
    }
    Index failed() const {
        return std::count_if(log.begin(), log.end(), [](const Call &c) { return c.failed; });
    }
    std::vector<std::size_t> indices(Kind k) const {
        std::vector<std::size_t> out;
        for (std::size_t i = 0; i < log.size(); ++i) {
            if (log[i].kind == k) {
                out.push_back(i);
            }
        }
        return out;
    }

    hven::NlpDimensions dimensions() const override {
        const int n = static_cast<int>(d.x0.size());
        const int m = static_cast<int>(d.gl.size());
        return {n, m, m * n, n * (n + 1) / 2};
    }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl = d.xl;
        xu = d.xu;
        gl = d.gl;
        gu = d.gu;
    }
    double eval_f(hven::ConstVecRef x) const override { return fails(Kind::kF, x) ? kNaN : d.f(x); }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef out) const override {
        const bool bad = fails(Kind::kGrad, x);
        out = d.grad(x);
        if (bad) {
            out(0) = kNaN;
        }
        if (alter) {
            alter(Kind::kGrad, x, out);
        }
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef out) const override {
        const bool bad = fails(Kind::kG, x);
        out = d.g(x);
        if (bad) {
            out(0) = kNaN;
        }
    }
    void jacobian_structure(hven::IndexVecRef rows, hven::IndexVecRef cols) const override {
        Index k = 0;
        for (Index r = 0; r < d.gl.size(); ++r) {
            for (Index c = 0; c < d.x0.size(); ++c, ++k) {
                rows(k) = static_cast<int>(r);
                cols(k) = static_cast<int>(c);
            }
        }
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef out) const override {
        const bool bad = fails(Kind::kJac, x);
        const MatrixXd J = d.jac(x);
        Index k = 0;
        for (Index r = 0; r < J.rows(); ++r) {
            for (Index c = 0; c < J.cols(); ++c) {
                out(k++) = J(r, c);
            }
        }
        if (bad) {
            out(0) = kNaN;
        }
        if (alter) {
            alter(Kind::kJac, x, out);
        }
    }
    void hessian_structure(hven::IndexVecRef rows, hven::IndexVecRef cols) const override {
        Index k = 0;
        for (Index r = 0; r < d.x0.size(); ++r) {
            for (Index c = 0; c <= r; ++c, ++k) {
                rows(k) = static_cast<int>(r);
                cols(k) = static_cast<int>(c);
            }
        }
    }
    void eval_hessian(hven::ConstVecRef x, double of, hven::ConstVecRef lambda,
                      hven::VecRef out) const override {
        const bool bad = fails(Kind::kHess, x);
        const MatrixXd H = d.hess(x, of, lambda);
        Index k = 0;
        for (Index r = 0; r < H.rows(); ++r) {
            for (Index c = 0; c <= r; ++c) {
                out(k++) = H(r, c);
            }
        }
        if (bad) {
            out(0) = kNaN;
        }
    }

  private:
    bool fails(Kind k, hven::ConstVecRef x) const {
        const VectorXd at = x;
        const bool bad = fault && fault(k, at, log.size());
        log.push_back({k, at, bad});
        if (bad && mode == Mode::kThrow) {
            throw EvaluationError(kModelWords);
        }
        if (bad && mode == Mode::kForeign) {
            throw std::runtime_error("not an evaluation error");
        }
        return bad;
    }
};

// min x + y on the unit circle and the line x + y = 4: infeasible, and the violation has its
// minimizer near (1, 1) / sqrt(2).
Def circle_and_line() {
    Def d;
    d.label = "circle_and_line";
    d.feasible = false;
    d.x0 = vec2(2.0, 2.0);
    d.xl = vec2(-kInf, -kInf);
    d.xu = vec2(kInf, kInf);
    d.gl = vec2(1.0, 4.0);
    d.gu = d.gl;
    d.f = [](const VectorXd &x) { return x(0) + x(1); };
    d.grad = [](const VectorXd &) { return vec2(1.0, 1.0); };
    d.g = [](const VectorXd &x) { return vec2(x.squaredNorm(), x(0) + x(1)); };
    d.jac = [](const VectorXd &x) {
        MatrixXd J(2, 2);
        J << 2.0 * x(0), 2.0 * x(1), 1.0, 1.0;
        return J;
    };
    d.hess = [](const VectorXd &, double, const VectorXd &l) {
        return MatrixXd(2.0 * l(0) * MatrixXd::Identity(2, 2));
    };
    return d;
}

// The same, inside a box the start point is outside of.
Def boxed_circle_and_line() {
    Def d = circle_and_line();
    d.label = "boxed_circle_and_line";
    d.xl = vec2(0.0, 0.0);
    d.xu = vec2(1.2, 1.2);
    return d;
}

// x^2 + y^2 + 1 == 0: no solution, the violation least at the origin.
Def shifted_circle() {
    Def d = circle_and_line();
    d.label = "shifted_circle";
    d.x0 = vec2(1.0, 0.5);
    d.gl = VectorXd::Zero(1);
    d.gu = d.gl;
    d.g = [](const VectorXd &x) { return VectorXd::Constant(1, x.squaredNorm() + 1.0); };
    d.jac = [](const VectorXd &x) { return MatrixXd(2.0 * x.transpose()); };
    return d;
}

// Feasible, and the linearization at the start point is not: restoration is entered there and the
// solve resumes from it.
Def resuming_ellipse() {
    Def d;
    d.label = "resuming_ellipse";
    d.x0 = vec2(0.0, -0.5);
    d.xl = vec2(-kInf, -10.0);
    d.xu = vec2(kInf, 0.0);
    d.gl = VectorXd::Constant(1, 2.0);
    d.gu = d.gl;
    d.f = [](const VectorXd &x) { return 0.1 * x(0) * x(0) + (x(1) + 0.5) * (x(1) + 0.5); };
    d.grad = [](const VectorXd &x) { return vec2(0.2 * x(0), 2.0 * (x(1) + 0.5)); };
    d.g = [](const VectorXd &x) {
        return VectorXd::Constant(1, x(0) * x(0) + 4.0 * (x(1) + 0.5) * (x(1) + 0.5));
    };
    d.jac = [](const VectorXd &x) {
        return MatrixXd(vec2(2.0 * x(0), 8.0 * (x(1) + 0.5)).transpose());
    };
    d.hess = [](const VectorXd &, double of, const VectorXd &l) {
        MatrixXd H = MatrixXd::Zero(2, 2);
        H(0, 0) = 0.2 * of + 2.0 * l(0);
        H(1, 1) = 2.0 * of + 8.0 * l(0);
        return H;
    };
    return d;
}

// Badly scaled in its second variable, so the automatic column scaling runs. In a = x0 and
// u = x1 / 1e9: min (a - 3)^2 + u^2 + 0.1 a u^2 with a + u = 2, from a feasible point.
Def badly_scaled() {
    constexpr double s = 1e-9;
    Def d;
    d.label = "badly_scaled";
    d.x0 = vec2(1.5, 5e8);
    d.xl = vec2(-kInf, -kInf);
    d.xu = vec2(kInf, kInf);
    d.gl = VectorXd::Constant(1, 2.0);
    d.gu = d.gl;
    d.f = [](const VectorXd &x) {
        const double a = x(0), u = s * x(1);
        return (a - 3.0) * (a - 3.0) + u * u + 0.1 * a * u * u;
    };
    d.grad = [](const VectorXd &x) {
        const double a = x(0), u = s * x(1);
        return vec2(2.0 * (a - 3.0) + 0.1 * u * u, s * (2.0 * u + 0.2 * a * u));
    };
    d.g = [](const VectorXd &x) { return VectorXd::Constant(1, x(0) + s * x(1)); };
    d.jac = [](const VectorXd &) { return MatrixXd(vec2(1.0, s).transpose()); };
    d.hess = [](const VectorXd &x, double of, const VectorXd &) {
        const double a = x(0), u = s * x(1);
        MatrixXd H(2, 2);
        H << 2.0, 0.2 * u * s, 0.2 * u * s, (2.0 + 0.2 * a) * s * s;
        return MatrixXd(of * H);
    };
    return d;
}

// Under a quasi-Newton model of unit curvature relative to the gradient and a radius that starts at
// its floor: the first step goes to (1, 0), the row s y == 0 falls from 0.1 to 0, the objective
// weight * (100 x^2 - x) rises from 0 to 99 weight, the step is rejected, and restoration is asked
// for with that trial as its offered start.
Def rejected_at_the_floor(double s, double weight) {
    Def d;
    d.label = "rejected_at_the_floor";
    d.x0 = vec2(0.0, 0.1 / s);
    d.xl = vec2(-kInf, -kInf);
    d.xu = vec2(kInf, kInf);
    d.gl = VectorXd::Zero(1);
    d.gu = d.gl;
    d.f = [weight](const VectorXd &x) { return weight * (100.0 * x(0) * x(0) - x(0)); };
    d.grad = [weight](const VectorXd &x) { return vec2(weight * (200.0 * x(0) - 1.0), 0.0); };
    d.g = [s](const VectorXd &x) { return VectorXd::Constant(1, s * x(1)); };
    d.jac = [s](const VectorXd &) { return MatrixXd(vec2(0.0, s).transpose()); };
    d.hess = [weight](const VectorXd &, double of, const VectorXd &) {
        MatrixXd H = MatrixXd::Zero(2, 2);
        H(0, 0) = 200.0 * weight * of;
        return H;
    };
    return d;
}

struct Outcome {
    SqpResult r;
    SqpResult last;
    bool threw_evaluation = false;
    bool threw_foreign = false;
    VectorXd warm_lambda; // of r.warm_start, in the problem's rows
    SqpResult again;      // the same solver on the sound problem afterwards, where asked for
};

Outcome run(const std::shared_ptr<RecordingNlp> &nlp, const SqpOptions &o,
            hven::TraceSink *sink = nullptr, bool again = false) {
    Outcome out;
    Problem problem(nlp);
    SqpSolver solver(o);
    solver.attach_trace(sink);
    try {
        out.r = solver.solve(problem, nlp->d.x0);
        if (!out.r.warm_start.empty()) {
            out.warm_lambda = out.r.warm_start.lambda(problem);
        }
    } catch (const EvaluationError &) {
        out.threw_evaluation = true;
    } catch (const std::runtime_error &) {
        out.threw_foreign = true;
    }
    out.last = solver.last_result();
    if (again) {
        Problem sound(std::make_shared<RecordingNlp>(nlp->d));
        out.again = solver.solve(sound, nlp->d.x0);
    }
    return out;
}

std::shared_ptr<RecordingNlp> make(const Def &d, Mode mode = Mode::kThrow) {
    auto nlp = std::make_shared<RecordingNlp>(d);
    nlp->mode = mode;
    return nlp;
}

// The same problem (equality rows only) as a native model, which asks for the constraints each time
// they are read: the adapter of an Nlp has them kept from the point's own evaluation.
class NativeModel : public hven::detail::NlpModel {
  public:
    explicit NativeModel(std::shared_ptr<RecordingNlp> nlp) : nlp_(std::move(nlp)) {}
    Index n() const override { return nlp_->d.x0.size(); }
    Index me() const override { return nlp_->d.gl.size(); }
    Index mi() const override { return 0; }
    const VectorXd &lower() const override { return nlp_->d.xl; }
    const VectorXd &upper() const override { return nlp_->d.xu; }
    VectorXd start_point() const override { return nlp_->d.x0; }
    double eval_f(const VectorXd &x) const override { return nlp_->eval_f(x); }
    VectorXd eval_grad(const VectorXd &x) const override {
        VectorXd out(n());
        nlp_->eval_grad_f(x, out);
        return out;
    }
    VectorXd eval_ce(const VectorXd &x) const override {
        VectorXd out(me());
        nlp_->eval_g(x, out);
        return out - nlp_->d.gl;
    }
    VectorXd eval_ci(const VectorXd &) const override { return VectorXd(0); }
    Sparse eval_jac_e(const VectorXd &x) const override {
        VectorXd values(me() * n());
        nlp_->eval_jacobian(x, values);
        std::vector<Eigen::Triplet<double>> entries;
        for (Index r = 0, k = 0; r < me(); ++r) {
            for (Index c = 0; c < n(); ++c, ++k) {
                entries.emplace_back(r, c, values(k));
            }
        }
        return sparse(me(), entries);
    }
    Sparse eval_jac_i(const VectorXd &) const override { return Sparse(0, n()); }
    Sparse eval_hess(const VectorXd &x, double of, const VectorXd &lambda_e,
                     const VectorXd &) const override {
        VectorXd values(n() * (n() + 1) / 2);
        nlp_->eval_hessian(x, of, lambda_e, values);
        std::vector<Eigen::Triplet<double>> entries; // the upper triangle
        for (Index r = 0, k = 0; r < n(); ++r) {
            for (Index c = 0; c <= r; ++c, ++k) {
                entries.emplace_back(c, r, values(k));
            }
        }
        return sparse(n(), entries);
    }

  private:
    Sparse sparse(Index rows, const std::vector<Eigen::Triplet<double>> &entries) const {
        Sparse out(rows, n());
        out.setFromTriplets(entries.begin(), entries.end());
        out.makeCompressed();
        return out;
    }
    std::shared_ptr<RecordingNlp> nlp_;
};

SqpResult run_native(const std::shared_ptr<RecordingNlp> &nlp, const SqpOptions &o,
                     hven::TraceSink *sink = nullptr,
                     const std::function<void(const hven::IterationEvent &)> &observe = {}) {
    hven::detail::SqpSolverImpl solver(o);
    solver.attach_trace(sink);
    if (observe) {
        solver.set_iteration_callback([&](const hven::IterationEvent &e) {
            observe(e);
            return hven::CallbackAction::kContinue;
        });
    }
    SqpResult r = solver.solve(NativeModel(nlp), nlp->d.x0);
    r.stop_reason = solver.last_stop_reason(); // the public handle's to fill in
    return r;
}

// Counts the restoration sub-solves that have ended, and keeps what the solve said about its
// restorations. `on_phase_end` runs between a sub-solve and the solve's reading of its point.
class PhaseSink : public hven::TraceSink {
  public:
    int phases = 0;
    std::function<void(int)> on_phase_end;
    std::function<void(int)> on_begin; // 1: the caller's solve, 2: a restoration sub-solve
    struct Exit {
        std::string how;
        std::optional<double> violation;
    };
    std::vector<Exit> exits;
    bool in_phase() const { return open_ == 2; }

    void on_solve_begin(const hven::SolveBeginTraceEvent &) override {
        ++open_;
        if (on_begin) {
            on_begin(open_);
        }
    }
    void on_solve_end(const hven::SolveEndTraceEvent &) override {
        if (open_-- == 2) {
            ++phases;
            if (on_phase_end) {
                on_phase_end(phases);
            }
        }
    }
    void on_message(const hven::MessageTraceEvent &m) override {
        if (m.kind == hven::MessageKind::kRestorationExited) {
            exits.push_back({std::string(m.s.value_or("")), m.a});
        }
    }

  private:
    int open_ = 0;
};

bool near(const VectorXd &a, const VectorXd &b, double radius) {
    return (a - b).lpNorm<Eigen::Infinity>() <= radius;
}

// Where the first restoration phase of a clean solve starts, in the problem's variables.
std::optional<VectorXd> restoration_start(const Def &d, const SqpOptions &o) {
    auto nlp = make(d);
    Problem problem(nlp);
    SqpSolver solver(o);
    std::optional<VectorXd> start;
    solver.set_iteration_callback(
        [&](const hven::IterationEvent &e) {
            if (e.recovering && !start && e.x.size() >= d.x0.size()) {
                start = VectorXd(e.x.head(d.x0.size()));
            }
            return hven::CallbackAction::kContinue;
        },
        hven::kDefaultIterationPayload, hven::CallbackScope::kIncludeRestoration);
    (void)solver.solve(problem, d.x0);
    return start;
}

double row_and_box_violation(const Def &d, const VectorXd &x) {
    const VectorXd g = d.g(x);
    double v = 0.0;
    for (Index i = 0; i < g.size(); ++i) {
        v = std::max({v, d.gl(i) - g(i), g(i) - d.gu(i)});
    }
    for (Index i = 0; i < x.size(); ++i) {
        v = std::max({v, d.xl(i) - x(i), x(i) - d.xu(i)});
    }
    return v;
}

// Every reported field is what the model gives at the returned x, or unmeasured (NaN, empty).
void expect_consistent(const Def &d, const SqpResult &r) {
    ASSERT_EQ(r.x.size(), d.x0.size());
    ASSERT_TRUE(r.x.allFinite());
    const double f = d.f(r.x);
    if (!std::isnan(r.f)) {
        EXPECT_DOUBLE_EQ(r.f, f);
    }
    const VectorXd g = d.g(r.x);
    if (r.g.size() > 0) {
        ASSERT_EQ(r.g.size(), g.size());
        for (Index i = 0; i < g.size(); ++i) {
            if (!std::isnan(r.g(i))) {
                EXPECT_NEAR(r.g(i), g(i), 1e-10 * std::max(1.0, std::abs(g(i))));
            }
        }
    }
    if (!std::isnan(r.feasibility)) {
        const double v = row_and_box_violation(d, r.x);
        EXPECT_NEAR(r.feasibility, v, 1e-10 * std::max(1.0, v));
    }
    if (!std::isnan(r.stationarity) && r.lambda.size() == g.size() && r.z.size() == r.x.size()) {
        const VectorXd res = d.grad(r.x) + d.jac(r.x).transpose() * r.lambda - r.z;
        const double norm = res.lpNorm<Eigen::Infinity>();
        // A bound price of the wrong sign is charged on top, never subtracted.
        const double slack = 1e-9 * std::max(1.0, r.lambda.lpNorm<Eigen::Infinity>());
        EXPECT_GE(r.stationarity, norm - slack);
        EXPECT_LE(r.stationarity, norm + r.z.lpNorm<Eigen::Infinity>() + slack);
    }
    // AN HONEST VERDICT. An infeasible one is a local statement -- least violation near x -- so on
    // a feasible problem it is false where x is feasible, and a certificate needs a violation past
    // twice the tolerance.
    const double tol = SqpOptions{}.common.feasibility_tol;
    if (r.status == SolveStatus::kInfeasible) {
        EXPECT_GT(row_and_box_violation(d, r.x), tol) << r.message;
        EXPECT_FALSE(std::isnan(r.feasibility)) << r.message;
    }
    EXPECT_FALSE(r.infeasibility_certified && r.status != SolveStatus::kInfeasible);
    if (r.infeasibility_certified) {
        EXPECT_GT(row_and_box_violation(d, r.x), 2.0 * tol) << r.message;
        EXPECT_NE(r.infeasibility_second_order, hven::SecondOrderCheckState::kNotRun);
    }
    if (std::isnan(r.f) && r.stop_reason != StopReason::kNonFiniteStart &&
        r.stop_reason != StopReason::kNonFiniteIterate) {
        EXPECT_GT(r.evaluation_errors.count, 0) << "a value is missing and nothing says why";
    }
    if (!d.feasible) {
        EXPECT_NE(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_NE(r.status, SolveStatus::kAcceptable) << r.message;
    }
    if (r.status == SolveStatus::kOptimal) {
        EXPECT_FALSE(std::isnan(r.stationarity)) << r.message;
        EXPECT_FALSE(std::isnan(r.feasibility)) << r.message;
        EXPECT_FALSE(std::isnan(r.complementarity)) << r.message;
        EXPECT_FALSE(std::isnan(r.f)) << r.message;
        EXPECT_LE(row_and_box_violation(d, r.x), 1.01 * tol) << r.message;
        ASSERT_EQ(r.lambda.size(), g.size());
        ASSERT_EQ(r.z.size(), r.x.size());
        const VectorXd grad = d.grad(r.x);
        const MatrixXd J = d.jac(r.x);
        for (Index j = 0; j < r.x.size(); ++j) {
            double terms = std::abs(grad(j));
            double sum = grad(j) - r.z(j);
            for (Index i = 0; i < g.size(); ++i) {
                terms += std::abs(J(i, j) * r.lambda(i));
                sum += J(i, j) * r.lambda(i);
            }
            EXPECT_LE(std::abs(sum),
                      10.0 * SqpOptions{}.common.optimality_tol * std::max(1.0, terms))
                << "component " << j << ": " << r.message;
            EXPECT_LE(std::max(r.z(j), 0.0) * std::min(r.x(j) - d.xl(j), 1e300),
                      10.0 * SqpOptions{}.common.optimality_tol);
            EXPECT_LE(std::max(-r.z(j), 0.0) * std::min(d.xu(j) - r.x(j), 1e300),
                      10.0 * SqpOptions{}.common.optimality_tol);
        }
    }
    if (std::isnan(r.feasibility) && r.stop_reason != StopReason::kNonFiniteStart &&
        r.stop_reason != StopReason::kNonFiniteIterate) {
        EXPECT_GT(r.evaluation_errors.count, 0) << "a value is missing and nothing says why";
    }
    EXPECT_EQ(r.evaluation_errors.last_message.empty(), r.evaluation_errors.count == 0);
    if (r.returned_best_iterate) {
        ASSERT_TRUE(r.best_iterate.has_value());
        EXPECT_EQ(r.x, r.best_iterate->x);
    }
    EXPECT_TRUE(!r.returned_pre_restoration_point || r.status == SolveStatus::kInterrupted);
}

void expect_unmeasured(const SqpResult &r) {
    EXPECT_TRUE(std::isnan(r.stationarity));
    EXPECT_TRUE(std::isnan(r.feasibility));
    EXPECT_TRUE(std::isnan(r.complementarity));
    EXPECT_TRUE(std::isnan(r.convergence.stationarity));
    EXPECT_TRUE(std::isnan(r.convergence.feasibility));
    EXPECT_TRUE(std::isnan(r.convergence.complementarity));
    EXPECT_TRUE(std::isnan(r.convergence.kkt_residual));
}

// Without the objective's gradient there is no stationarity, wherever it is reported.
void expect_no_stationarity(const SqpResult &r) {
    EXPECT_TRUE(std::isnan(r.stationarity)) << r.stationarity;
    EXPECT_TRUE(std::isnan(r.convergence.stationarity)) << r.convergence.stationarity;
    EXPECT_TRUE(std::isnan(r.convergence.kkt_residual)) << r.convergence.kkt_residual;
}

// The work of two runs, phase included: one that is folded twice shows here.
void expect_same_work(const SqpResult &a, const SqpResult &b) {
    EXPECT_EQ(a.counters.major_iters, b.counters.major_iters);
    EXPECT_EQ(a.counters.restoration_entries, b.counters.restoration_entries);
    EXPECT_EQ(a.counters.restoration_iters, b.counters.restoration_iters);
    EXPECT_EQ(a.counters.evals_full, b.counters.evals_full);
    EXPECT_EQ(a.counters.factorizations, b.counters.factorizations);
}

// --- The feasibility restoration -----------------------------------------------------------------

class PhaseStart : public ::testing::TestWithParam<Kind> {};

// A model that throws around the point restoration starts from: the solve must end as it does when
// the model returns NaN there.
TEST_P(PhaseStart, AModelThatThrowsThereEndsTheSolveAsANaNThereDoes) {
    const Def d = circle_and_line();
    const std::optional<VectorXd> start = restoration_start(d, SqpOptions{});
    ASSERT_TRUE(start.has_value()) << "premise: the clean solve enters restoration";
    ASSERT_GT((*start - d.x0).norm(), 1e-2) << "premise: away from the caller's start point";
    ASSERT_GT(start->norm(), 1e-2) << "premise: away from the origin";
    const auto at_start = [&](Kind k, const VectorXd &x, std::size_t) {
        return k == GetParam() && near(x, *start, 1e-4);
    };
    auto throwing = make(d, Mode::kThrow);
    throwing->fault = at_start;
    auto nan = make(d, Mode::kNaN);
    nan->fault = at_start;

    const Outcome t = run(throwing, SqpOptions{});
    ASSERT_FALSE(t.threw_evaluation) << "an EvaluationError past the start point left solve()";
    const Outcome n = run(nan, SqpOptions{});
    ASSERT_GT(throwing->failed(), 0);
    ASSERT_GT(nan->failed(), 0);

    EXPECT_EQ(t.r.status, n.r.status) << t.r.message << " / " << n.r.message;
    EXPECT_EQ(t.r.stop_reason, n.r.stop_reason) << t.r.message << " / " << n.r.message;
    EXPECT_NE(t.r.status, SolveStatus::kInterrupted) << "nobody asked for a stop";
    EXPECT_EQ(t.r.x, n.r.x);
    EXPECT_GT(t.r.x.norm(), 1e-2) << "the origin is no point of this solve";
    expect_same_work(t.r, n.r);
    expect_consistent(d, t.r);
    expect_consistent(d, n.r);
}
INSTANTIATE_TEST_SUITE_P(SqpEvaluationErrors, PhaseStart,
                         ::testing::Values(Kind::kG, Kind::kJac, Kind::kHess),
                         [](const auto &p) { return std::string(name(p.param)); });

TEST(SqpEvaluationErrors, AThrowingHessianAtThePhaseStartIsNamedInTheMessage) {
    const Def d = circle_and_line();
    const std::optional<VectorXd> start = restoration_start(d, SqpOptions{});
    ASSERT_TRUE(start.has_value());
    auto nlp = make(d);
    nlp->fault = [&](Kind k, const VectorXd &x, std::size_t) {
        return k == Kind::kHess && near(x, *start, 1e-4);
    };
    const Outcome t = run(nlp, SqpOptions{});
    ASSERT_FALSE(t.threw_evaluation);
    EXPECT_EQ(t.r.status, SolveStatus::kNumericalError) << t.r.message;
    EXPECT_NE(t.r.message.find(kModelWords), std::string::npos) << t.r.message;
}

// A phase reads the Hessian at each of its iterates. Whichever of these reads throws, once, the
// solve returns.
TEST(SqpEvaluationErrors, NoHessianReadInsideAPhaseLeavesTheSolve) {
    const Def d = resuming_ellipse();
    PhaseSink clean_sink;
    auto clean_nlp = make(d);
    std::vector<std::size_t> reads;
    clean_nlp->fault = [&](Kind k, const VectorXd &, std::size_t i) {
        if (clean_sink.in_phase() && k == Kind::kHess) {
            reads.push_back(i);
        }
        return false;
    };
    const Outcome clean = run(clean_nlp, SqpOptions{}, &clean_sink);
    ASSERT_EQ(clean.r.status, SolveStatus::kOptimal) << clean.r.message;
    ASSERT_FALSE(reads.empty());
    for (const std::size_t index : reads) {
        SCOPED_TRACE(index);
        auto nlp = make(d);
        nlp->fault = [&](Kind, const VectorXd &, std::size_t i) { return i == index; };
        const Outcome t = run(nlp, SqpOptions{});
        EXPECT_FALSE(t.threw_evaluation);
        ASSERT_EQ(nlp->failed(), 1);
        expect_consistent(d, t.r);
    }
}

// A solve that is stopped before it builds its next subproblem takes the structure its warm start
// records from the declaration: no Hessian is called after the stop, in the caller's solve or in a
// restoration phase and the solve around it, so a Hessian that would throw there changes nothing.
TEST(SqpEvaluationErrors, AnEndingSolveReadsItsStructureWithoutAHessianCall) {
    const Def d = circle_and_line();
    struct Run {
        SqpResult r;
        bool escaped = false;
        std::vector<Kind> after_the_stop; // every call once the stop was requested
        Index failed = 0;
    };
    const auto stopped = [&](bool in_phase, bool faulty) {
        Run out;
        hven::StopSource source;
        PhaseSink sink;
        bool armed = false;
        sink.on_begin = [&](int depth) {
            if (depth == (in_phase ? 2 : 1)) {
                armed = true;
                source.request_stop();
            }
        };
        auto nlp = make(d);
        nlp->fault = [&](Kind k, const VectorXd &, std::size_t) {
            if (armed) {
                out.after_the_stop.push_back(k);
            }
            return faulty && armed && k == Kind::kHess;
        };
        Problem problem(nlp);
        SqpSolver solver(SqpOptions{});
        solver.attach_trace(&sink);
        try {
            out.r = solver.solve(problem, d.x0, hven::SolveBudget{.stop = source.token()});
        } catch (const EvaluationError &) {
            out.escaped = true;
        }
        EXPECT_TRUE(armed) << "premise: the stop was requested";
        out.failed = nlp->failed();
        return out;
    };
    for (const bool in_phase : {true, false}) {
        SCOPED_TRACE(in_phase ? "phase" : "caller's own solve");
        const Run clean = stopped(in_phase, false);
        ASSERT_EQ(clean.r.status, SolveStatus::kInterrupted) << clean.r.message;
        ASSERT_EQ(clean.r.stop_reason, StopReason::kStopRequested);
        const Run t = stopped(in_phase, true);
        EXPECT_EQ(std::count(t.after_the_stop.begin(), t.after_the_stop.end(), Kind::kHess), 0);
        EXPECT_EQ(t.failed, 0);
        ASSERT_FALSE(t.escaped);
        EXPECT_EQ(t.r.status, SolveStatus::kInterrupted) << t.r.message;
        EXPECT_EQ(t.r.stop_reason, StopReason::kStopRequested);
        EXPECT_EQ(t.r.returned_pre_restoration_point, in_phase);
        EXPECT_EQ(t.r.x, clean.r.x);
        EXPECT_EQ(t.r.lambda, clean.r.lambda);
        EXPECT_EQ(t.r.z, clean.r.z);
        EXPECT_EQ(t.r.f, clean.r.f);
        expect_same_work(t.r, clean.r);
        expect_consistent(d, t.r);
    }
}

// A warm solve does not read x0, so a model that cannot be evaluated there is solved from a warm
// start: the structure check of the warm start calls nothing at x0. min x + y, 1/x + 1/y = 1,
// which cannot be evaluated where a variable is zero.
TEST(SqpEvaluationErrors, AWarmSolveIsNotEvaluatedAtTheStartArgumentItIgnores) {
    Def d;
    d.label = "reciprocals";
    d.x0 = vec2(3.0, 1.5);
    d.xl = vec2(-kInf, -kInf);
    d.xu = vec2(kInf, kInf);
    d.gl = VectorXd::Constant(1, 1.0);
    d.gu = d.gl;
    d.f = [](const VectorXd &x) { return x(0) + x(1); };
    d.grad = [](const VectorXd &) { return vec2(1.0, 1.0); };
    d.g = [](const VectorXd &x) { return VectorXd::Constant(1, 1.0 / x(0) + 1.0 / x(1)); };
    d.jac = [](const VectorXd &x) {
        return MatrixXd(vec2(-1.0 / (x(0) * x(0)), -1.0 / (x(1) * x(1))).transpose());
    };
    d.hess = [](const VectorXd &x, double, const VectorXd &l) {
        MatrixXd H = MatrixXd::Zero(2, 2);
        H(0, 0) = 2.0 * l(0) / (x(0) * x(0) * x(0));
        H(1, 1) = 2.0 * l(0) / (x(1) * x(1) * x(1));
        return H;
    };
    auto nlp = make(d);
    nlp->fault = [](Kind, const VectorXd &x, std::size_t) { return x(0) == 0.0 || x(1) == 0.0; };
    Problem problem(nlp);
    SqpSolver solver(SqpOptions{});
    const SqpResult cold = solver.solve(problem, d.x0);
    ASSERT_EQ(cold.status, SolveStatus::kOptimal) << cold.message;
    ASSERT_EQ(nlp->failed(), 0) << "premise: the cold solve stays where the model is defined";

    SqpResult warm;
    ASSERT_NO_THROW(warm = solver.solve(problem, VectorXd::Zero(2), cold.sqp_warm_start));
    EXPECT_EQ(warm.status, SolveStatus::kOptimal) << warm.message;
    EXPECT_EQ(warm.counters.start_level_used, hven::StartLevel::kWarm);
    EXPECT_EQ(nlp->failed(), 0);
}

// The row and objective factors of a warm solve are read at the point it starts from. Before, they
// were read at x0, which a warm solve ignores, and a model that cannot be evaluated there threw out
// of solve(). The same model as above with x, y >= 1, not evaluable for x > 50; the second case has
// the column layer engage the row layer. The bounds keep the cold solve on the branch that has the
// minimum: x + y has no lower bound on the one through x < 0, and the column-scaled trust region,
// wider in x by its factor, reaches that branch from x0 in the first step.
TEST(SqpEvaluationErrors, AWarmSolveReadsItsRowFactorsWhereItStarts) {
    Def d;
    d.label = "reciprocals";
    d.x0 = vec2(3.0, 1.5);
    d.xl = vec2(1.0, 1.0);
    d.xu = vec2(kInf, kInf);
    d.gl = VectorXd::Constant(1, 1.0);
    d.gu = d.gl;
    d.f = [](const VectorXd &x) { return x(0) + x(1); };
    d.grad = [](const VectorXd &) { return vec2(1.0, 1.0); };
    d.g = [](const VectorXd &x) { return VectorXd::Constant(1, 1.0 / x(0) + 1.0 / x(1)); };
    d.jac = [](const VectorXd &x) {
        return MatrixXd(vec2(-1.0 / (x(0) * x(0)), -1.0 / (x(1) * x(1))).transpose());
    };
    d.hess = [](const VectorXd &x, double, const VectorXd &l) {
        MatrixXd H = MatrixXd::Zero(2, 2);
        H(0, 0) = 2.0 * l(0) / (x(0) * x(0) * x(0));
        H(1, 1) = 2.0 * l(0) / (x(1) * x(1) * x(1));
        return H;
    };
    SqpOptions rows;
    rows.row_scaling = true;
    SqpOptions engaged;
    engaged.column_scaling = hven::SqpColumnScaling::kAuto;
    engaged.column_scaling_threshold = 1.0;
    for (const SqpOptions &o : {rows, engaged}) {
        SCOPED_TRACE(o.row_scaling ? "row_scaling" : "engaged by the column layer");
        auto nlp = make(d);
        nlp->fault = [](Kind, const VectorXd &x, std::size_t) { return x(0) > 50.0; };
        Problem problem(nlp);
        SqpSolver solver(o);
        const SqpResult cold = solver.solve(problem, d.x0);
        ASSERT_EQ(cold.status, SolveStatus::kOptimal) << cold.message;
        ASSERT_TRUE(cold.scaling.active) << "premise: row factors are computed";
        ASSERT_EQ(nlp->failed(), 0) << "premise: the cold solve stays where the model is defined";

        SqpResult warm;
        ASSERT_NO_THROW(warm = solver.solve(problem, vec2(100.0, 100.0), cold.sqp_warm_start));
        EXPECT_EQ(warm.status, SolveStatus::kOptimal) << warm.message;
        EXPECT_NE(warm.counters.start_level_used, hven::StartLevel::kCold);
        EXPECT_TRUE(warm.scaling.active);
        EXPECT_EQ(nlp->failed(), 0);
    }
}

// A warm object that the sign test of its prices refuses leaves a cold solve of x0, with the row
// and objective factors of x0: min 500 ((x0 - 3)^2 + x1^2), x0 <= 1, the gradient differs at the
// two points.
TEST(SqpEvaluationErrors, ARefusedWarmObjectLeavesTheFactorsOfTheStartPoint) {
    Def d;
    d.label = "one bound row";
    d.x0 = vec2(0.0, 0.0);
    d.xl = vec2(-kInf, -kInf);
    d.xu = vec2(kInf, kInf);
    d.gl = VectorXd::Constant(1, -kInf);
    d.gu = VectorXd::Constant(1, 1.0);
    d.f = [](const VectorXd &x) { return 500.0 * ((x(0) - 3.0) * (x(0) - 3.0) + x(1) * x(1)); };
    d.grad = [](const VectorXd &x) { return vec2(1000.0 * (x(0) - 3.0), 1000.0 * x(1)); };
    d.g = [](const VectorXd &x) { return VectorXd::Constant(1, x(0)); };
    d.jac = [](const VectorXd &) { return MatrixXd(vec2(1.0, 0.0).transpose()); };
    d.hess = [](const VectorXd &, double s, const VectorXd &) {
        return MatrixXd(1000.0 * s * MatrixXd::Identity(2, 2));
    };
    SqpOptions o;
    o.row_scaling = true;
    Problem problem(make(d));
    SqpSolver solver(o);
    const SqpResult cold = solver.solve(problem, d.x0);
    ASSERT_EQ(cold.status, SolveStatus::kOptimal) << cold.message;
    ASSERT_EQ(cold.scaling.objective, 100.0 / 3000.0) << "premise: the factor of x0";

    hven::detail::SqpWarmState w = hven::detail::SqpWarmAccess::state(cold.sqp_warm_start);
    w.x = vec2(1.0, 0.0); // the row is active, and the factor here is 100 / 2000
    w.lambda_i = VectorXd::Constant(1, -1.0);
    w.structure_hash = 0;
    w.column_factors.resize(0);
    w.hot.reset();
    SqpSolver again(o);
    const SqpResult warm = again.solve(problem, d.x0, hven::detail::SqpWarmAccess::wrap(w));
    ASSERT_EQ(warm.counters.start_level_used, hven::StartLevel::kCold) << "premise: refused";
    EXPECT_EQ(warm.scaling.objective, cold.scaling.objective);
    EXPECT_EQ(warm.status, cold.status) << warm.message;
    EXPECT_EQ(warm.x, cold.x);
    EXPECT_EQ(warm.counters.major_iters, cold.counters.major_iters);
}

// Under the quasi-Newton mode the phase needs the Hessian for its pattern only, and takes that from
// the declared structure: a Hessian that throws there is not called and changes nothing.
TEST(SqpEvaluationErrors, AHessianNeededOnlyForItsPatternIsNotCalledInThePhase) {
    const Def d = circle_and_line();
    SqpOptions o;
    o.hessian_mode = hven::SqpHessianMode::kLbfgsDamped;
    const std::optional<VectorXd> start = restoration_start(d, o);
    ASSERT_TRUE(start.has_value()) << "premise: the clean solve enters restoration";
    const Outcome clean = run(make(d), o);
    auto nlp = make(d);
    nlp->fault = [&](Kind k, const VectorXd &x, std::size_t) {
        return k == Kind::kHess && near(x, *start, 1e-4);
    };
    const Outcome t = run(nlp, o);
    ASSERT_FALSE(t.threw_evaluation);
    EXPECT_EQ(nlp->failed(), 0);
    EXPECT_EQ(t.r.status, clean.r.status) << t.r.message;
    EXPECT_EQ(t.r.x, clean.r.x);
    EXPECT_EQ(t.r.evaluation_errors.count, clean.r.evaluation_errors.count);
    expect_same_work(t.r, clean.r);
}

// Only the model's own signal is contained.
TEST(SqpEvaluationErrors, AnyOtherExceptionFromThePhaseStillLeavesTheSolve) {
    const Def d = circle_and_line();
    const std::optional<VectorXd> start = restoration_start(d, SqpOptions{});
    ASSERT_TRUE(start.has_value());
    for (const Kind kind : {Kind::kG, Kind::kJac, Kind::kHess}) {
        SCOPED_TRACE(name(kind));
        auto nlp = make(d, Mode::kForeign);
        nlp->fault = [&](Kind k, const VectorXd &x, std::size_t) {
            return k == kind && near(x, *start, 1e-4);
        };
        const Outcome t = run(nlp, SqpOptions{});
        EXPECT_TRUE(t.threw_foreign);
        EXPECT_FALSE(t.threw_evaluation);
        EXPECT_EQ(t.last.status, SolveStatus::kInterrupted);
        EXPECT_EQ(t.last.stop_reason, StopReason::kException);
        EXPECT_NE(t.last.message.find("not an evaluation error"), std::string::npos)
            << t.last.message;
    }
}

// A restoration entered from outside the box starts at the entry clamped into it. Rows that cannot
// be evaluated there leave the start at the entry, thrown or NaN.
TEST(SqpEvaluationErrors, RowsThatThrowAtTheClampedPhaseStartKeepTheEntry) {
    const Def d = boxed_circle_and_line();
    const VectorXd corner = vec2(1.2, 1.2);
    for (const Mode mode : {Mode::kThrow, Mode::kNaN}) {
        auto nlp = make(d, mode);
        const hven::detail::NlpProblemModel model(nlp);
        const hven::detail::NlpEval ev = hven::detail::eval_nlp(model, d.x0);
        nlp->fault = [&](Kind k, const VectorXd &x, std::size_t) {
            return k == Kind::kG && near(x, corner, 1e-12);
        };
        std::optional<hven::detail::RestorationModel> wrapper;
        ASSERT_NO_THROW(wrapper.emplace(model, d.x0, ev));
        EXPECT_EQ(nlp->failed(), 1);
        EXPECT_EQ(wrapper->start_clamps(), 0);
        EXPECT_EQ(wrapper->original_x(wrapper->start_point()), d.x0);
    }
}

// --- The first point a model is asked about ------------------------------------------------------

// Documented at model/nlp.h: the sparsity patterns come from the declared structures, so nothing is
// evaluated before the start point is, and derivatives that are not defined at the origin projected
// onto the bounds, where no caller put the solve, cannot end it.
TEST(SqpEvaluationErrors, NothingIsEvaluatedBeforeTheStartPoint) {
    const Def d = circle_and_line();
    ASSERT_GT(d.x0.norm(), 1e-2) << "premise: the start is not the origin";
    const auto clean_nlp = make(d);
    const Outcome clean = run(clean_nlp, SqpOptions{});
    ASSERT_FALSE(clean_nlp->log.empty());
    EXPECT_EQ(clean_nlp->log.front().x, d.x0);
    for (const Kind kind : {Kind::kJac, Kind::kHess}) {
        SCOPED_TRACE(name(kind));
        auto nlp = make(d);
        nlp->fault = [&](Kind k, const VectorXd &x, std::size_t) {
            return k == kind && x.norm() <= 1e-4;
        };
        const Outcome t = run(nlp, SqpOptions{});
        EXPECT_FALSE(t.threw_evaluation);
        EXPECT_EQ(nlp->failed(), 0);
        EXPECT_EQ(t.r.status, clean.r.status) << t.r.message;
        EXPECT_EQ(t.r.x, clean.r.x);
    }
}

// --- The final measurement of a scaled solve
// ------------------------------------------------------

// The gradient cannot be evaluated past the start point's x0, so every step fails and the solve
// ends at a point whose gradient has just thrown. That point is not measured a second time.
TEST(SqpEvaluationErrors, AScaledSolveEndingWhereTheModelFailedDoesNotAskAgain) {
    for (const Mode mode : {Mode::kThrow, Mode::kNaN}) {
        SCOPED_TRACE(mode == Mode::kThrow ? "throw" : "nan");
        const Def d = badly_scaled();
        auto nlp = make(d, mode);
        nlp->fault = [](Kind k, const VectorXd &x, std::size_t) {
            return k == Kind::kGrad && x(0) > 1.5 + 1e-9;
        };
        const Outcome t = run(nlp, SqpOptions{});
        ASSERT_FALSE(t.threw_evaluation);
        ASSERT_TRUE(t.r.scaling.columns_active) << "premise: the column scaling ran";
        ASSERT_GT(nlp->failed(), 0);
        EXPECT_EQ(t.r.status, SolveStatus::kNumericalError) << t.r.message;
        EXPECT_EQ(t.r.stop_reason, StopReason::kNonFiniteIterate) << t.r.message;
        EXPECT_TRUE((t.r.lambda.array() == 0.0).all()) << "the point never had an evaluation";
        expect_unmeasured(t.r);
        EXPECT_EQ(t.r.f, d.f(t.r.x)) << "read at this point before its gradient failed";
        EXPECT_EQ(t.r.g.size(), 0);
        expect_consistent(d, t.r);
        const Index at_x = std::count_if(nlp->log.begin(), nlp->log.end(), [&](const Call &c) {
            return c.kind == Kind::kGrad && c.x == t.r.x;
        });
        EXPECT_EQ(at_x, 1);

        // Where the best iterate replaces the failed one, the returned point did not fail and is
        // measured.
        SqpOptions o;
        o.common.return_best = hven::ReturnBest::kOnAnyNonOptimal;
        auto again = make(d, mode);
        again->fault = nlp->fault;
        const Outcome best = run(again, o);
        ASSERT_FALSE(best.threw_evaluation);
        ASSERT_TRUE(best.r.returned_best_iterate) << "premise: " << best.r.message;
        EXPECT_EQ(best.r.stop_reason, StopReason::kNonFiniteIterate) << best.r.message;
        EXPECT_TRUE(std::isfinite(best.r.feasibility));
        EXPECT_TRUE(std::isfinite(best.r.stationarity));
        EXPECT_TRUE(std::isfinite(best.r.complementarity));
        EXPECT_EQ(best.r.evaluation_errors.count, t.r.evaluation_errors.count);
        expect_consistent(d, best.r);
    }
}

// A scaled solve measures its answer once more for each scaling it undoes. With a model that is a
// pure function that cannot fail, the point having been evaluated with success; the models below
// are deliberately not: they fail at one call, chosen by its index.
struct FinalCase {
    std::string label;
    Def def;
    SqpOptions options;
    std::size_t measurements; // each one gradient call, the last ones of the solve
};

// The bound on the badly scaled variable is active, so its price tells the units apart.
Def badly_scaled_at_a_bound() {
    Def d = badly_scaled();
    d.label = "badly_scaled_at_a_bound";
    d.xl(1) = -2e8;
    return d;
}

// Its objective is steep enough for the row and objective scaling to have a factor.
Def steep() {
    Def d;
    d.label = "steep";
    d.x0 = vec2(1.5, 0.5);
    d.xl = vec2(-kInf, -0.2);
    d.xu = vec2(kInf, kInf);
    d.gl = VectorXd::Constant(1, 2.0);
    d.gu = d.gl;
    d.f = [](const VectorXd &x) { return 1e4 * ((x(0) - 3.0) * (x(0) - 3.0) + x(1) * x(1)); };
    d.grad = [](const VectorXd &x) { return vec2(2e4 * (x(0) - 3.0), 2e4 * x(1)); };
    d.g = [](const VectorXd &x) { return VectorXd::Constant(1, x.sum()); };
    d.jac = [](const VectorXd &) { return MatrixXd(MatrixXd::Ones(1, 2)); };
    d.hess = [](const VectorXd &, double of, const VectorXd &) {
        return MatrixXd(2e4 * of * MatrixXd::Identity(2, 2));
    };
    return d;
}

// Quartic in a = x0 with u = s x1, on the line a + u = 2: several iterations from the start point.
Def several_iterations(double s, double weight) {
    Def d;
    d.label = "several_iterations";
    d.x0 = vec2(-2.0, 0.5 / s);
    d.xl = vec2(-kInf, -kInf);
    d.xu = vec2(kInf, kInf);
    d.gl = VectorXd::Constant(1, 2.0);
    d.gu = d.gl;
    d.f = [s, weight](const VectorXd &x) {
        const double t = x(0) - 3.0, u = s * x(1);
        return weight * (t * t * t * t + t * t + u * u);
    };
    d.grad = [s, weight](const VectorXd &x) {
        const double t = x(0) - 3.0, u = s * x(1);
        return vec2(weight * (4.0 * t * t * t + 2.0 * t), weight * 2.0 * u * s);
    };
    d.g = [s](const VectorXd &x) { return VectorXd::Constant(1, x(0) + s * x(1)); };
    d.jac = [s](const VectorXd &) { return MatrixXd(vec2(1.0, s).transpose()); };
    d.hess = [s, weight](const VectorXd &x, double of, const VectorXd &) {
        const double t = x(0) - 3.0;
        MatrixXd H = MatrixXd::Zero(2, 2);
        H(0, 0) = weight * of * (12.0 * t * t + 2.0);
        H(1, 1) = weight * of * 2.0 * s * s;
        return H;
    };
    return d;
}

std::vector<FinalCase> final_cases() {
    std::vector<FinalCase> out(3);
    out[0] = {"rows", steep(), SqpOptions{}, 1};
    out[0].options.row_scaling = true;
    out[0].options.column_scaling = hven::SqpColumnScaling::kOff;
    out[1] = {"columns", badly_scaled_at_a_bound(), SqpOptions{}, 1};
    out[1].options.row_scaling = false;
    out[1].options.column_scaling = hven::SqpColumnScaling::kAlways;
    out[2] = {"both", badly_scaled_at_a_bound(), SqpOptions{}, 2};
    out[2].options.row_scaling = true;
    out[2].options.column_scaling = hven::SqpColumnScaling::kAlways;
    return out;
}

// The cases of final_cases() on a problem that takes several iterations: something is left to cut
// short.
std::vector<FinalCase> interrupted_cases() {
    std::vector<FinalCase> out = final_cases();
    out[0].def = several_iterations(1.0, 1e3);
    out[1].def = several_iterations(1e-9, 1.0);
    out[2].def = several_iterations(1e-9, 1e3);
    return out;
}

// Nothing in between: a value of `r` is the sound solve's or NaN. A value in the units the solve
// ran in is neither.
void expect_sound_or_unmeasured(const Def &d, const SqpResult &r, const SqpResult &sound) {
    if (!std::isnan(r.f)) {
        EXPECT_EQ(r.f, d.f(r.x));
    }
    const auto check = [](double got, double want, const char *what) {
        if (!std::isnan(got)) {
            // Relative: near a solution every one of them is close to 0 in any units.
            EXPECT_NEAR(got, want, 1e-8 * std::abs(want) + 1e-13) << what;
        }
    };
    check(r.stationarity, sound.stationarity, "stationarity");
    check(r.feasibility, sound.feasibility, "feasibility");
    check(r.complementarity, sound.complementarity, "complementarity");
    check(r.convergence.stationarity, sound.convergence.stationarity, "convergence.stationarity");
    check(r.convergence.feasibility, sound.convergence.feasibility, "convergence.feasibility");
    check(r.convergence.complementarity, sound.convergence.complementarity,
          "convergence.complementarity");
    check(r.convergence.kkt_residual, sound.convergence.kkt_residual, "convergence.kkt_residual");
}

// The point and the prices of `r` are the sound ones, in the caller's units. A solver that has been
// used may hold a factorization it can use again, and then does fewer; nothing else differs.
void expect_same_answer(const SqpResult &r, const SqpResult &sound,
                        bool solver_used_before = false) {
    EXPECT_EQ(r.x, sound.x);
    EXPECT_EQ(r.lambda, sound.lambda);
    ASSERT_EQ(r.z.size(), sound.z.size());
    for (Index i = 0; i < r.z.size(); ++i) {
        EXPECT_NEAR(r.z(i), sound.z(i), 1e-9 * std::abs(sound.z(i)) + 1e-10);
    }
    EXPECT_EQ(r.iterations, sound.iterations);
    if (!solver_used_before) {
        EXPECT_EQ(r.counters.factorizations, sound.counters.factorizations);
    }
}

TEST(SqpEvaluationErrors, AFailedFinalMeasurementKeepsTheAnswerAndIsNoSuccess) {
    for (const FinalCase &c : final_cases()) {
        for (const hven::ReturnBest best :
             {hven::ReturnBest::kNever, hven::ReturnBest::kOnAnyNonOptimal}) {
            SqpOptions o = c.options;
            o.common.return_best = best;
            auto clean_nlp = make(c.def);
            const Outcome clean = run(clean_nlp, o);
            SCOPED_TRACE(c.label + (best == hven::ReturnBest::kNever ? "" : ", return best"));
            ASSERT_EQ(clean.r.status, SolveStatus::kOptimal) << clean.r.message;
            EXPECT_FALSE(clean.r.best_iterate.has_value()) << "a success reports none";
            ASSERT_EQ(clean.r.scaling.columns_active, c.label != "rows") << "premise";
            if (c.label == "rows") {
                ASSERT_NE(clean.r.scaling.objective, 1.0) << "premise: the units differ";
            }
            ASSERT_GT(std::abs(clean.r.z(1)), c.label == "rows" ? 1.0 : 5e-10)
                << "premise: a price";
            for (const Kind kind : {Kind::kF, Kind::kGrad}) {
                const std::vector<std::size_t> at = clean_nlp->indices(kind);
                ASSERT_GT(at.size(), c.measurements);
                for (std::size_t from_end = 1; from_end <= c.measurements; ++from_end) {
                    const std::size_t index = at[at.size() - from_end];
                    ASSERT_EQ(clean_nlp->log[index].x, clean.r.x) << "premise: a final measurement";
                    for (const Mode mode : {Mode::kThrow, Mode::kNaN}) {
                        SCOPED_TRACE(std::string(name(kind)) + " call " + std::to_string(from_end) +
                                     " from the end, " + (mode == Mode::kThrow ? "throw" : "nan"));
                        auto nlp = make(c.def, mode);
                        nlp->fault = [&](Kind, const VectorXd &, std::size_t i) {
                            return i == index;
                        };
                        const Outcome t = run(nlp, o);
                        ASSERT_FALSE(t.threw_evaluation);
                        ASSERT_EQ(nlp->failed(), 1);
                        EXPECT_EQ(t.r.status, SolveStatus::kNumericalError) << t.r.message;
                        EXPECT_EQ(t.r.stop_reason, StopReason::kNonFiniteIterate) << t.r.message;
                        EXPECT_NE(t.r.message.find("final measurement"), std::string::npos)
                            << t.r.message;
                        EXPECT_EQ(t.r.evaluation_errors.count, 1);
                        EXPECT_NE(t.r.evaluation_errors.last_message.find("final measurement"),
                                  std::string::npos)
                            << t.r.evaluation_errors.last_message;
                        expect_same_answer(t.r, clean.r);
                        expect_sound_or_unmeasured(c.def, t.r, clean.r);
                        EXPECT_TRUE(std::isnan(t.r.f) || kind != Kind::kF);
                        if (mode == Mode::kThrow) {
                            expect_unmeasured(t.r); // one call: the throw hides the rest
                        } else {
                            if (kind == Kind::kGrad) {
                                expect_no_stationarity(t.r);
                            }
                        }
                        EXPECT_FALSE(t.r.returned_best_iterate);
                        EXPECT_EQ(t.r.best_iterate.has_value(), best != hven::ReturnBest::kNever);
                        expect_consistent(c.def, t.r);
                        for (std::size_t i = index + 1; i < nlp->log.size(); ++i) {
                            // A bundle that returns NaN is still completed; none is started.
                            EXPECT_FALSE(nlp->log[i].kind == Kind::kF)
                                << "the point that had just failed was evaluated again";
                        }
                    }
                }
            }
        }
    }
}

// A limit says why the iteration ended, and stays true; the message adds what is unmeasured.
TEST(SqpEvaluationErrors, AFailedFinalMeasurementLeavesALimitALimit) {
    for (FinalCase &c : interrupted_cases()) {
        SCOPED_TRACE(c.label);
        c.options.common.max_iterations = 1;
        auto clean_nlp = make(c.def);
        const Outcome clean = run(clean_nlp, c.options);
        ASSERT_EQ(clean.r.status, SolveStatus::kIterationLimit) << clean.r.message;
        ASSERT_TRUE(clean.r.scaling.active || clean.r.scaling.columns_active) << "premise";
        const std::vector<std::size_t> at = clean_nlp->indices(Kind::kGrad);
        for (const Mode mode : {Mode::kThrow, Mode::kNaN}) {
            auto nlp = make(c.def, mode);
            nlp->fault = [&](Kind, const VectorXd &, std::size_t i) { return i == at.back(); };
            const Outcome t = run(nlp, c.options);
            ASSERT_FALSE(t.threw_evaluation);
            EXPECT_EQ(t.r.status, SolveStatus::kIterationLimit) << t.r.message;
            EXPECT_EQ(t.r.stop_reason, clean.r.stop_reason);
            EXPECT_EQ(t.r.message.find(clean.r.message), 0u) << t.r.message;
            EXPECT_NE(t.r.message.find("final measurement"), std::string::npos) << t.r.message;
            EXPECT_EQ(t.r.evaluation_errors.count, 1);
            expect_same_answer(t.r, clean.r);
            expect_sound_or_unmeasured(c.def, t.r, clean.r);
            expect_no_stationarity(t.r);
            if (mode == Mode::kThrow) {
                expect_unmeasured(t.r);
            }
        }
    }
}

// The same for each quantity by itself, with a best iterate in the current one's place and without:
// what is asked for has failed once, is counted once, and is not asked for again.
TEST(SqpEvaluationErrors, ALimitStaysWhicheverQuantityIsMissing) {
    for (const FinalCase &c : interrupted_cases()) {
        for (const hven::ReturnBest best : {hven::ReturnBest::kNever, hven::ReturnBest::kOnLimit}) {
            SqpOptions o = c.options;
            o.common.max_iterations = 2;
            o.common.return_best = best;
            auto clean_nlp = make(c.def);
            const SqpResult clean = run_native(clean_nlp, o);
            ASSERT_EQ(clean.status, SolveStatus::kIterationLimit);
            ASSERT_EQ(clean.returned_best_iterate, best == hven::ReturnBest::kOnLimit) << "premise";
            for (const Kind kind : {Kind::kF, Kind::kGrad, Kind::kG, Kind::kJac}) {
                std::vector<std::size_t> at = clean_nlp->indices(kind);
                ASSERT_GE(at.size(), c.measurements);
                at.erase(at.begin(), at.end() - static_cast<std::ptrdiff_t>(c.measurements));
                for (const std::size_t index : at) {
                    ASSERT_EQ(clean_nlp->log[index].x, clean.x) << "premise: a final measurement";
                    for (const Mode mode : {Mode::kThrow, Mode::kNaN}) {
                        SCOPED_TRACE(fmt::format("{}, best {}, {} {} call {}", c.label,
                                                 best == hven::ReturnBest::kOnLimit, name(kind),
                                                 mode == Mode::kThrow ? "throw" : "nan", index));
                        auto nlp = make(c.def, mode);
                        nlp->fault = [&](Kind, const VectorXd &, std::size_t i) {
                            return i == index;
                        };
                        const SqpResult r = run_native(nlp, o);
                        ASSERT_EQ(nlp->failed(), 1);
                        EXPECT_EQ(r.status, SolveStatus::kIterationLimit);
                        EXPECT_EQ(r.stop_reason, StopReason::kNone);
                        EXPECT_EQ(r.evaluation_errors.count, 1);
                        expect_same_answer(r, clean);
                        EXPECT_EQ(hven::detail::engine_rows(r).lambda_e,
                                  hven::detail::engine_rows(clean).lambda_e);
                        expect_sound_or_unmeasured(c.def, r, clean);
                        EXPECT_TRUE(std::isnan(r.f) || (kind != Kind::kF && mode == Mode::kNaN));
                        EXPECT_TRUE(std::isnan(r.feasibility) ||
                                    (kind != Kind::kG && mode == Mode::kNaN));
                        if (kind != Kind::kF || mode == Mode::kThrow) {
                            expect_no_stationarity(r);
                        }
                        EXPECT_EQ(r.returned_best_iterate, clean.returned_best_iterate);
                        ASSERT_EQ(r.best_iterate.has_value(), clean.best_iterate.has_value());
                        if (r.best_iterate) {
                            EXPECT_EQ(r.best_iterate->f, clean.best_iterate->f)
                                << "recorded in the iteration";
                        }
                        // An attempted measurement is one, and one that is not made is none.
                        EXPECT_EQ(r.counters.evals_full,
                                  clean.counters.evals_full - (index == at.back() ? 0 : 1));
                        for (std::size_t i = index + 1; i < nlp->log.size(); ++i) {
                            EXPECT_NE(nlp->log[i].kind, Kind::kF) << "asked again";
                        }
                        const hven::detail::SqpWarmState &w =
                            hven::detail::SqpWarmAccess::state(r.sqp_warm_start);
                        EXPECT_EQ(w.x, r.x);
                        EXPECT_EQ(w.z, r.z);
                    }
                }
            }
        }
    }
}

// So does a stop the user asked for.
TEST(SqpEvaluationErrors, AFailedFinalMeasurementLeavesAStopAStop) {
    for (const FinalCase &c : interrupted_cases()) {
        SCOPED_TRACE(c.label);
        const auto stopped = [&](const std::shared_ptr<RecordingNlp> &nlp) {
            Problem problem(nlp);
            SqpSolver solver(c.options);
            solver.set_iteration_callback([](const hven::IterationEvent &e) {
                return e.iteration >= 1 ? hven::CallbackAction::kStop
                                        : hven::CallbackAction::kContinue;
            });
            return solver.solve(problem, c.def.x0);
        };
        auto clean_nlp = make(c.def);
        const SqpResult clean = stopped(clean_nlp);
        ASSERT_EQ(clean.stop_reason, StopReason::kCallbackStop) << clean.message;
        const std::vector<std::size_t> at = clean_nlp->indices(Kind::kGrad);
        auto nlp = make(c.def);
        nlp->fault = [&](Kind, const VectorXd &, std::size_t i) { return i == at.back(); };
        const SqpResult r = stopped(nlp);
        EXPECT_EQ(r.status, SolveStatus::kInterrupted) << r.message;
        EXPECT_EQ(r.stop_reason, StopReason::kCallbackStop);
        EXPECT_EQ(r.message.find(clean.message), 0u) << r.message;
        EXPECT_NE(r.message.find("final measurement"), std::string::npos) << r.message;
        EXPECT_EQ(r.evaluation_errors.count, 1);
        expect_same_answer(r, clean);
        expect_sound_or_unmeasured(c.def, r, clean);
        expect_unmeasured(r);
    }
}

// The objective of a scaled solve is what the model returned. Multiplied by the scale of this one,
// 100 / 300, and divided by it again, 7 is 6.999999999999999.
TEST(SqpEvaluationErrors, TheObjectiveOfAScaledSolveIsTheModelsOwn) {
    Def d;
    d.label = "line";
    d.x0 = VectorXd::Constant(1, 1.0);
    d.xl = VectorXd::Zero(1);
    d.xu = VectorXd::Constant(1, kInf);
    d.gl = VectorXd(0);
    d.gu = VectorXd(0);
    d.f = [](const VectorXd &x) { return 7.0 + 300.0 * x(0); };
    d.grad = [](const VectorXd &) { return VectorXd::Constant(1, 300.0); };
    d.g = [](const VectorXd &) { return VectorXd(0); };
    d.jac = [](const VectorXd &) { return MatrixXd(0, 1); };
    d.hess = [](const VectorXd &, double, const VectorXd &) {
        return MatrixXd(MatrixXd::Zero(1, 1));
    };
    SqpOptions o;
    o.row_scaling = true;
    const Outcome t = run(make(d), o);
    ASSERT_EQ(t.r.status, SolveStatus::kOptimal) << t.r.message;
    ASSERT_EQ(t.r.scaling.objective, 100.0 / 300.0) << "premise";
    ASSERT_EQ(t.r.x(0), 0.0) << "premise";
    EXPECT_EQ(t.r.f, 7.0);
}

// A failure exit inside the acceptable tolerances is labelled kAcceptable, which on a scaled solve
// takes one read of the point more. Where that read fails there is no label and the exit keeps its
// status; where the measurement after it fails, the label is taken back and the exit it was put on
// is reported, with its best iterate.
TEST(SqpEvaluationErrors, AFailureAroundTheAcceptableLabelNeverLeavesTheLabel) {
    std::vector<FinalCase> cases = final_cases();
    for (FinalCase &c : cases) {
        const bool columns = c.label != "rows";
        c.def = rejected_at_the_floor(columns ? 1e-9 : 1.0, 1e4);
        SqpResult last_iterate; // of the solve without return best
        for (const hven::ReturnBest best :
             {hven::ReturnBest::kNever, hven::ReturnBest::kOnAnyNonOptimal}) {
            SCOPED_TRACE(c.label + (best == hven::ReturnBest::kNever ? "" : ", return best"));
            SqpOptions o = c.options;
            o.common.return_best = best;
            o.hessian_mode = hven::SqpHessianMode::kLbfgsDamped;
            o.trust_region_min = o.trust_region_initial;
            o.advanced.second_order_correction = false;
            o.advanced.max_restoration_entries = 0; // the request is refused, and the solve ends
            o.termination.acceptable_stationarity_tol = 1e10;
            o.termination.acceptable_equality_tol = 1e10;
            o.termination.acceptable_inequality_tol = 1e10;
            o.termination.acceptable_complementarity_tol = 1e10;
            auto clean_nlp = make(c.def);
            const Outcome clean = run(clean_nlp, o);
            ASSERT_EQ(clean.r.status, SolveStatus::kAcceptable) << clean.r.message;
            // A success reports a best iterate only where that is the returned point: here under
            // return best. The violation is above the tolerance at every iterate and smallest at
            // the last one, so the point is the same without it.
            const bool returns_best = best != hven::ReturnBest::kNever;
            EXPECT_EQ(clean.r.returned_best_iterate, returns_best);
            ASSERT_EQ(clean.r.best_iterate.has_value(), returns_best);
            if (returns_best) {
                EXPECT_EQ(clean.r.best_iterate->x, clean.r.x);
                EXPECT_EQ(clean.r.best_iterate->f, clean.r.f);
                EXPECT_EQ(clean.r.best_iterate->feasibility, clean.r.feasibility);
                expect_same_answer(clean.r, last_iterate);
            }
            last_iterate = clean.r;
            const std::vector<std::size_t> at = clean_nlp->indices(Kind::kGrad);
            ASSERT_EQ(clean.r.scaling.columns_active, columns) << "premise";
            const std::size_t label_read = at[at.size() - (columns ? 2 : 1)];
            ASSERT_EQ(clean_nlp->log[label_read].x, clean.r.x) << "premise: the label's read";
            for (const Mode mode : {Mode::kThrow, Mode::kNaN}) {
                SCOPED_TRACE(mode == Mode::kThrow ? "throw" : "nan");
                auto nlp = make(c.def, mode);
                nlp->fault = [&](Kind, const VectorXd &, std::size_t i) { return i == label_read; };
                const Outcome t = run(nlp, o);
                ASSERT_FALSE(t.threw_evaluation);
                EXPECT_EQ(t.r.status, SolveStatus::kNumericalError) << t.r.message;
                EXPECT_EQ(t.r.stop_reason, StopReason::kRestorationRefused) << t.r.message;
                EXPECT_EQ(t.r.evaluation_errors.count, 1);
                expect_same_answer(t.r, clean.r);
                EXPECT_EQ(t.r.message.find("final measurement") != std::string::npos, columns)
                    << t.r.message;
                expect_sound_or_unmeasured(c.def, t.r, clean.r);
                if (columns) {
                    EXPECT_TRUE(std::isnan(t.r.stationarity));
                    EXPECT_EQ(std::isnan(t.r.f), mode == Mode::kThrow)
                        << "f is missing where the whole read threw";
                    for (std::size_t i = label_read + 1; i < nlp->log.size(); ++i) {
                        EXPECT_NE(nlp->log[i].kind, Kind::kF)
                            << "the point that had just failed was evaluated again";
                    }
                } else {
                    EXPECT_EQ(t.r.stationarity, clean.r.stationarity) << "measured before";
                }
                if (!columns) {
                    continue;
                }
                auto last = make(c.def, mode);
                last->fault = [&](Kind, const VectorXd &, std::size_t i) { return i == at.back(); };
                const Outcome u = run(last, o);
                ASSERT_FALSE(u.threw_evaluation);
                EXPECT_EQ(u.r.status, SolveStatus::kNumericalError) << u.r.message;
                EXPECT_EQ(u.r.stop_reason, StopReason::kRestorationRefused) << u.r.message;
                EXPECT_EQ(u.r.message.substr(0, u.r.message.find(';')),
                          t.r.message.substr(0, t.r.message.find(';')))
                    << "the exit's own words";
                EXPECT_EQ(u.r.evaluation_errors.count, 1);
                EXPECT_EQ(u.r.best_iterate.has_value(), best != hven::ReturnBest::kNever);
                expect_same_answer(u.r, clean.r);
                expect_sound_or_unmeasured(c.def, u.r, clean.r);
                EXPECT_TRUE(std::isnan(u.r.stationarity));
            }
        }
    }
}

// a^2 + (u - 0.45)^2 + 1 == 0 with a = x0 and u = s x1; the objective is weight * (a + u), from
// u = 0.45, where the violation is least in u: far from 0 in x1 for a small s. From another u
// restoration would have a long way to go in x1, against a slope below the tolerance. The bounds
// make the verdict a certified one.
Def badly_scaled_infeasible(double s, double weight) {
    Def d = shifted_circle();
    d.label = "badly_scaled_infeasible";
    d.x0 = vec2(1.0, 0.45 / s);
    d.xl = vec2(-10.0, -0.6 / s);
    d.xu = vec2(10.0, 0.6 / s);
    d.f = [s, weight](const VectorXd &x) { return weight * (x(0) + s * x(1)); };
    d.grad = [s, weight](const VectorXd &) { return vec2(weight, weight * s); };
    d.g = [s](const VectorXd &x) {
        const double u = s * x(1) - 0.45;
        return VectorXd::Constant(1, x(0) * x(0) + u * u + 1.0);
    };
    d.jac = [s](const VectorXd &x) {
        return MatrixXd(vec2(2.0 * x(0), 2.0 * s * (s * x(1) - 0.45)).transpose());
    };
    d.hess = [s](const VectorXd &, double, const VectorXd &l) {
        MatrixXd H = MatrixXd::Zero(2, 2);
        H(0, 0) = 2.0 * l(0);
        H(1, 1) = 2.0 * l(0) * s * s;
        return H;
    };
    return d;
}

// The cases of final_cases(), each ending with a certified infeasible verdict.
std::vector<FinalCase> infeasible_final_cases() {
    std::vector<FinalCase> out = final_cases();
    out[0].def = badly_scaled_infeasible(1.0, 1e4);
    out[1].def = badly_scaled_infeasible(1e-9, 1.0);
    out[2].def = badly_scaled_infeasible(1e-9, 1e4);
    return out;
}

// Each of them without and with the best iterate asked for at a failure.
std::vector<FinalCase> infeasible_final_cases_twice() {
    std::vector<FinalCase> out = infeasible_final_cases();
    for (const FinalCase &c : infeasible_final_cases()) {
        out.push_back(c);
        out.back().options.common.return_best = hven::ReturnBest::kOnAnyNonOptimal;
    }
    return out;
}

// The calls that the last `measurements` measurements of the point made.
std::vector<std::size_t> final_calls(const RecordingNlp &nlp, Kind kind, std::size_t measurements) {
    const std::vector<std::size_t> at = nlp.indices(kind);
    return {at.end() - static_cast<std::ptrdiff_t>(measurements), at.end()};
}

// An infeasible verdict is about the constraints. It is withdrawn where they could not be measured.
TEST(SqpEvaluationErrors, AnInfeasibleVerdictDoesNotOutliveItsConstraints) {
    for (const FinalCase &c : infeasible_final_cases_twice()) {
        const bool best = c.options.common.return_best != hven::ReturnBest::kNever;
        auto clean_nlp = make(c.def);
        const SqpResult clean = run_native(clean_nlp, c.options);
        SCOPED_TRACE(c.label + (best ? ", return best" : ""));
        ASSERT_EQ(clean.status, SolveStatus::kInfeasible);
        ASSERT_TRUE(clean.infeasibility_certified);
        ASSERT_EQ(clean.scaling.columns_active, c.label != "rows") << "premise";
        // A measurement reads the values and the Jacobian, then the objective, with whose gradient
        // the Jacobian is read again and not used.
        std::vector<std::size_t> reads = final_calls(*clean_nlp, Kind::kG, c.measurements);
        const std::vector<std::size_t> jac =
            final_calls(*clean_nlp, Kind::kJac, 2 * c.measurements);
        for (std::size_t i = 0; i < jac.size(); i += 2) {
            reads.push_back(jac[i]);
        }
        const std::size_t first = std::min(reads.front(), jac.front());
        for (std::size_t i = first; i < clean_nlp->log.size(); ++i) {
            ASSERT_TRUE(near(clean_nlp->log[i].x, clean.x, 0.0)) << "premise: call " << i;
        }
        for (const std::size_t index : reads) {
            for (const Mode mode : {Mode::kThrow, Mode::kNaN}) {
                SCOPED_TRACE(fmt::format("{} {} call {}", name(clean_nlp->log[index].kind),
                                         mode == Mode::kThrow ? "throw" : "nan", index));
                auto nlp = make(c.def, mode);
                nlp->fault = [&](Kind, const VectorXd &, std::size_t i) { return i == index; };
                const SqpResult r = run_native(nlp, c.options);
                EXPECT_EQ(r.status, SolveStatus::kNumericalError);
                EXPECT_EQ(r.stop_reason, StopReason::kNonFiniteIterate);
                EXPECT_FALSE(r.infeasibility_certified);
                EXPECT_EQ(r.infeasibility_second_order, hven::SecondOrderCheckState::kNotRun);
                EXPECT_EQ(r.evaluation_errors.count, 1);
                expect_same_answer(r, clean);
                EXPECT_FALSE(r.returned_best_iterate) << "the point the verdict was reached at";
                EXPECT_EQ(r.best_iterate.has_value(), best);
                EXPECT_TRUE(std::isnan(r.f)) << "not asked for once the constraints failed";
                expect_sound_or_unmeasured(c.def, r, clean);
                EXPECT_TRUE(std::isnan(r.stationarity));
                for (std::size_t i = index + 1; i < nlp->log.size(); ++i) {
                    EXPECT_NE(nlp->log[i].kind, Kind::kF);
                    EXPECT_NE(nlp->log[i].kind, Kind::kGrad);
                }
            }
        }
    }
}

// It stays where the objective alone failed, and what the constraints say is reported.
TEST(SqpEvaluationErrors, AnInfeasibleVerdictOutlivesItsObjective) {
    for (const FinalCase &c : infeasible_final_cases()) {
        auto clean_nlp = make(c.def);
        const Outcome clean = run(clean_nlp, c.options);
        SCOPED_TRACE(c.label);
        ASSERT_EQ(clean.r.status, SolveStatus::kInfeasible) << clean.r.message;
        ASSERT_TRUE(clean.r.infeasibility_certified) << clean.r.message;
        ASSERT_TRUE(std::isfinite(clean.r.f));
        for (const Kind kind : {Kind::kF, Kind::kGrad}) {
            for (const std::size_t index : final_calls(*clean_nlp, kind, c.measurements)) {
                ASSERT_TRUE(near(clean_nlp->log[index].x, clean.r.x, 1e-6)) << "premise";
                for (const Mode mode : {Mode::kThrow, Mode::kNaN}) {
                    SCOPED_TRACE(fmt::format("{} {} call {}", name(kind),
                                             mode == Mode::kThrow ? "throw" : "nan", index));
                    auto nlp = make(c.def, mode);
                    nlp->fault = [&](Kind, const VectorXd &, std::size_t i) { return i == index; };
                    const Outcome t = run(nlp, c.options);
                    ASSERT_FALSE(t.threw_evaluation);
                    EXPECT_EQ(t.r.status, SolveStatus::kInfeasible) << t.r.message;
                    EXPECT_EQ(t.r.stop_reason, clean.r.stop_reason);
                    EXPECT_TRUE(t.r.infeasibility_certified);
                    EXPECT_EQ(t.r.infeasibility_second_order, clean.r.infeasibility_second_order);
                    EXPECT_NE(t.r.message.find("final measurement"), std::string::npos)
                        << t.r.message;
                    EXPECT_EQ(t.r.evaluation_errors.count, 1);
                    EXPECT_EQ(t.r.x, clean.r.x);
                    EXPECT_EQ(t.r.lambda, clean.r.lambda);
                    expect_same_answer(t.r, clean.r);
                    expect_sound_or_unmeasured(c.def, t.r, clean.r);
                    EXPECT_EQ(std::isnan(t.r.f), kind == Kind::kF);
                    EXPECT_EQ(std::isnan(t.r.stationarity), kind == Kind::kGrad);
                    EXPECT_EQ(std::isnan(t.r.convergence.stationarity), kind == Kind::kGrad);
                    EXPECT_EQ(std::isnan(t.r.convergence.kkt_residual), kind == Kind::kGrad);
                    EXPECT_FALSE(std::isnan(t.r.feasibility));
                    EXPECT_FALSE(std::isnan(t.r.complementarity));
                    EXPECT_FALSE(std::isnan(t.r.convergence.feasibility));
                    EXPECT_FALSE(std::isnan(t.r.convergence.complementarity));
                    EXPECT_EQ(t.r.counters.evals_full, clean.r.counters.evals_full);
                    EXPECT_EQ(t.r.g, clean.r.g);
                    for (std::size_t i = index + 1; i < nlp->log.size(); ++i) {
                        EXPECT_NE(nlp->log[i].kind, kind) << "asked again for what had just failed";
                    }
                }
            }
        }
    }
}

// The rows 1 + t / 2 - v^2 + 0.004 u^2 <= 0 and 1 - t <= 0 and the bound b >= 0, from u = 1 and
// zeros, with b = s x2 (its row b <= 10 gives the variable a scale). The first step, onto both
// linearizations, goes far past u = 0, where the first row is above the funnel's first width of
// 100, and is rejected; restoration goes to t = 1 and near u = 0, where the summed violation is
// least for v = 0. The largest one is 1.5 there, worse than the 1.004 it started from; the
// second-order check refutes that point (v^2 lowers the violation) and the solve reports the start
// point, whose bound on b is active and has a price.
Def refuted_and_no_better(double s, double weight) {
    Def d;
    d.label = "refuted_and_no_better";
    d.x0 = VectorXd::Zero(4);
    d.x0(3) = 1.0;
    d.xl = VectorXd::Constant(4, -kInf);
    d.xl(2) = 0.0;
    d.xu = VectorXd::Constant(4, kInf);
    d.gl = VectorXd::Constant(3, -kInf);
    d.gu = VectorXd::Zero(3);
    d.gu(2) = 10.0;
    d.f = [s, weight](const VectorXd &x) { return 7.0 + weight * 3.0 * s * x(2); };
    d.grad = [s, weight](const VectorXd &) {
        VectorXd out = VectorXd::Zero(4);
        out(2) = weight * 3.0 * s;
        return out;
    };
    d.g = [s](const VectorXd &x) {
        VectorXd out(3);
        out << 1.0 + 0.5 * x(0) - x(1) * x(1) + 0.004 * x(3) * x(3), 1.0 - x(0), s * x(2);
        return out;
    };
    d.jac = [s](const VectorXd &x) {
        MatrixXd J = MatrixXd::Zero(3, 4);
        J(2, 2) = s;
        J(0, 0) = 0.5;
        J(0, 1) = -2.0 * x(1);
        J(0, 3) = 0.008 * x(3);
        J(1, 0) = -1.0;
        return J;
    };
    d.hess = [](const VectorXd &, double, const VectorXd &l) {
        MatrixXd H = MatrixXd::Zero(4, 4);
        H(1, 1) = -2.0 * l(0);
        H(3, 3) = 0.008 * l(0);
        return H;
    };
    return d;
}

// A refuted infeasible verdict reported at a point of the solve itself, whose bound price contains
// the gradient of the objective: where the final measurement has no gradient, the price is the one
// the solve formed with a sound gradient at this point, in the caller's units.
TEST(SqpEvaluationErrors, TheBoundPriceOutlivesAGradientMissingInTheFinalMeasurement) {
    std::vector<FinalCase> cases = final_cases();
    cases[0].def = refuted_and_no_better(1.0, 1e4);
    cases[1].def = refuted_and_no_better(1e-9, 1.0);
    cases[2].def = refuted_and_no_better(1e-9, 1e4);
    for (FinalCase &c : cases) {
        SCOPED_TRACE(c.label);
        c.options = with_sqp_walk(c.options);
        c.options.advanced.max_restoration_escapes = 0;
        // No negative curvature reaches the subproblems, so the phase keeps v = 0.
        c.options.hessian_mode = hven::SqpHessianMode::kLbfgsDamped;
        // The first rejected step asks for restoration.
        c.options.trust_region_initial = c.options.trust_region_min = 1000.0;
        c.options.advanced.second_order_correction = false;
        auto clean_nlp = make(c.def);
        const Outcome clean = run(clean_nlp, c.options);
        ASSERT_EQ(clean.r.status, SolveStatus::kNumericalError) << clean.r.message;
        ASSERT_EQ(clean.r.stop_reason, StopReason::kRestorationSecondOrderRefuted);
        ASSERT_EQ(clean.r.x, c.def.x0) << "premise";
        ASSERT_EQ(clean.r.scaling.active, c.options.row_scaling) << "premise";
        ASSERT_EQ(clean.r.scaling.columns_active,
                  c.options.column_scaling == hven::SqpColumnScaling::kAlways)
            << "premise";
        ASSERT_NE(clean.r.z(2), 0.0) << "premise: a price";
        ASSERT_NEAR(clean.r.z(2), c.def.grad(clean.r.x)(2), 1e-9 * std::abs(clean.r.z(2)));
        for (const std::size_t index : final_calls(*clean_nlp, Kind::kGrad, c.measurements)) {
            for (const Mode mode : {Mode::kThrow, Mode::kNaN}) {
                SCOPED_TRACE(
                    fmt::format("{} call {}", mode == Mode::kThrow ? "throw" : "nan", index));
                auto nlp = make(c.def, mode);
                nlp->fault = [&](Kind, const VectorXd &, std::size_t i) { return i == index; };
                const Outcome t = run(nlp, c.options);
                ASSERT_FALSE(t.threw_evaluation);
                EXPECT_EQ(t.r.status, SolveStatus::kNumericalError) << t.r.message;
                EXPECT_EQ(t.r.stop_reason, clean.r.stop_reason);
                EXPECT_EQ(t.r.evaluation_errors.count, 1);
                EXPECT_EQ(t.r.x, clean.r.x);
                EXPECT_EQ(t.r.lambda, clean.r.lambda);
                EXPECT_NEAR(t.r.z(2), clean.r.z(2), 1e-9 * std::abs(clean.r.z(2)));
                expect_sound_or_unmeasured(c.def, t.r, clean.r);
                EXPECT_EQ(t.r.f, clean.r.f);
                expect_no_stationarity(t.r);
                EXPECT_FALSE(std::isnan(t.r.complementarity));
                EXPECT_FALSE(std::isnan(t.r.feasibility));
                // Both warm starts can be used.
                Problem sound(make(c.def));
                SqpSolver solver(c.options);
                EXPECT_NO_THROW((void)solver.solve(sound, c.def.x0, t.r.warm_start));
                EXPECT_NO_THROW((void)solver.solve(sound, c.def.x0, t.r.sqp_warm_start));
            }
        }
    }
}

TEST(SqpEvaluationErrors, AForeignExceptionFromTheFinalMeasurementKeepsWhatWasReached) {
    for (const FinalCase &c : final_cases()) {
        auto clean_nlp = make(c.def);
        const Outcome clean = run(clean_nlp, c.options);
        ASSERT_EQ(clean.r.status, SolveStatus::kOptimal) << clean.r.message;
        const std::vector<std::size_t> at = clean_nlp->indices(Kind::kGrad);
        for (std::size_t from_end = 1; from_end <= c.measurements; ++from_end) {
            SCOPED_TRACE(c.label + ", call " + std::to_string(from_end) + " from the end");
            const std::size_t index = at[at.size() - from_end];
            auto nlp = make(c.def, Mode::kForeign);
            nlp->fault = [&](Kind, const VectorXd &, std::size_t i) { return i == index; };
            const Outcome t = run(nlp, c.options);
            ASSERT_TRUE(t.threw_foreign);
            EXPECT_EQ(t.last.status, SolveStatus::kInterrupted);
            EXPECT_EQ(t.last.stop_reason, StopReason::kException);
            EXPECT_EQ(t.last.iterations, clean.r.iterations);
            EXPECT_EQ(t.last.x, clean.r.x);
            ASSERT_EQ(t.last.lambda.size(), clean.r.lambda.size());
            EXPECT_TRUE(near(t.last.lambda, clean.r.lambda,
                             1e-9 * std::max(1.0, clean.r.lambda.lpNorm<Eigen::Infinity>())));
            EXPECT_TRUE(std::isnan(t.last.stationarity));
            EXPECT_TRUE(std::isnan(t.last.f));
            EXPECT_FALSE(t.last.sqp_warm_start.valid());
        }
    }
}

// Nothing of the failure is left in the solver: neither the scaling it had taken off nor its marks.
TEST(SqpEvaluationErrors, ASolverSolvesOnAfterAFailedFinalMeasurement) {
    for (const FinalCase &c : final_cases()) {
        auto clean_nlp = make(c.def);
        const Outcome clean = run(clean_nlp, c.options);
        const std::vector<std::size_t> at = clean_nlp->indices(Kind::kGrad);
        for (const Mode mode : {Mode::kThrow, Mode::kForeign}) {
            SCOPED_TRACE(c.label + (mode == Mode::kThrow ? ", throw" : ", foreign"));
            auto nlp = make(c.def, mode);
            const std::size_t index = at[at.size() - c.measurements];
            nlp->fault = [&](Kind, const VectorXd &, std::size_t i) { return i == index; };
            Problem faulty(nlp);
            SqpSolver solver(c.options);
            if (mode == Mode::kForeign) {
                EXPECT_THROW((void)solver.solve(faulty, c.def.x0), std::runtime_error);
            } else {
                EXPECT_EQ(solver.solve(faulty, c.def.x0).status, SolveStatus::kNumericalError);
            }
            Problem sound(make(c.def));
            const SqpResult again = solver.solve(sound, c.def.x0);
            EXPECT_EQ(again.status, clean.r.status) << again.message;
            EXPECT_EQ(again.message, clean.r.message);
            EXPECT_EQ(again.evaluation_errors.count, 0);
            expect_same_answer(again, clean.r, true);
            EXPECT_EQ(again.stationarity, clean.r.stationarity);
            EXPECT_EQ(again.feasibility, clean.r.feasibility);
        }
    }
}

// --- One failing call, each in turn --------------------------------------------------------------

struct Config {
    std::string label;
    SqpOptions options;
};

std::vector<Config> configs() {
    std::vector<Config> out(3);
    out[0].label = "default";
    out[1].label = "scaled";
    out[1].options.column_scaling = hven::SqpColumnScaling::kAlways;
    out[2].label = "lbfgs";
    out[2].options.hessian_mode = hven::SqpHessianMode::kLbfgsDamped;
    for (Config &c : out) {
        // The boxed problem's start stays outside its box, so its restoration clamps.
        c.options.project_start_point = false;
        c.options.common.return_best = hven::ReturnBest::kOnLimit;
        // The sweep solves once more per model call, so its cost grows with the square of the
        // calls: the limit stays below the library's default.
        c.options.common.max_iterations = 100;
    }
    return out;
}

// The calls whose EvaluationError may propagate: those made at the caller's start point before the
// solve has gone anywhere else. The column scaling confirms its factors by one Jacobian next to the
// start point; that read is contained, and the solve is still at its start after it.
std::vector<bool> may_propagate(const RecordingNlp &clean) {
    const std::vector<Call> &log = clean.log;
    const Def &d = clean.d;
    const std::optional<VectorXd> beside = hven::detail::column_probe_point(d.x0, d.xl, d.xu);
    std::vector<bool> out(log.size(), false);
    for (std::size_t i = 0; i < log.size(); ++i) {
        const bool confirms = log[i].kind == Kind::kJac && beside && log[i].x == *beside;
        if (!confirms && log[i].x != d.x0) {
            break;
        }
        out[i] = !confirms;
    }
    return out;
}

// What else a caller reads: in the problem's own units, finite, and one answer throughout.
void expect_whole_answer(const Def &d, const Outcome &t) {
    const SqpResult &r = t.r;
    ASSERT_EQ(r.lambda.size(), d.gl.size());
    ASSERT_EQ(r.z.size(), d.x0.size());
    EXPECT_TRUE(r.lambda.allFinite());
    const double v = row_and_box_violation(d, r.x);
    if (!std::isnan(r.convergence.feasibility)) {
        EXPECT_NEAR(r.convergence.feasibility, v, 1e-8 * std::max(1.0, v));
    }
    const VectorXd rows = d.jac(r.x).transpose() * r.lambda;
    const VectorXd grad_lag = d.grad(r.x) + rows;
    double full = 0.0;    // no bound takes a price
    double reduced = 0.0; // every bound within reach takes what its sign allows
    for (Index j = 0; j < r.x.size(); ++j) {
        const double scale = std::max(1.0, std::abs(d.grad(r.x)(j)) + std::abs(rows(j)));
        const double reach = 1e-6 * std::max(1.0, std::abs(r.x(j)));
        const bool at_lower = r.x(j) - d.xl(j) <= reach;
        const bool at_upper = d.xu(j) - r.x(j) <= reach;
        const bool priced = (at_lower && grad_lag(j) > 0.0) || (at_upper && grad_lag(j) < 0.0);
        full = std::max(full, std::abs(grad_lag(j)));
        reduced = std::max(reduced, priced ? 0.0 : std::abs(grad_lag(j)));
        const bool on_bound = r.x(j) == d.xl(j) || r.x(j) == d.xu(j);
        const bool cleared = (r.lambda.array() == 0.0).all() && (r.z.array() == 0.0).all();
        EXPECT_FALSE(std::isnan(r.z(j))) << "no point was moved onto its bounds here";
        if (r.z(j) != 0.0 || (on_bound && !cleared)) {
            // grad L's own, or the price of the violation alone where the verdict is about that.
            EXPECT_TRUE(at_lower || at_upper) << "a price off its bound: " << r.z(j);
            EXPECT_LE(std::min(std::abs(r.z(j) - grad_lag(j)), std::abs(r.z(j) - rows(j))),
                      1e-8 * scale)
                << r.z(j) << " against " << grad_lag(j) << " and " << rows(j);
        }
    }
    if (!std::isnan(r.convergence.stationarity)) {
        EXPECT_GE(r.convergence.stationarity, reduced * (1.0 - 1e-8) - 1e-9);
        EXPECT_LE(r.convergence.stationarity, full * (1.0 + 1e-8) + 1e-9);
    }
    // The warm starts are the answer, with 0 for a price that was not measured.
    const VectorXd z = r.z.unaryExpr([](double p) { return std::isnan(p) ? 0.0 : p; });
    if (!r.warm_start.empty()) {
        EXPECT_EQ(r.warm_start.x(), r.x);
        EXPECT_EQ(r.warm_start.z(), z);
        EXPECT_EQ(t.warm_lambda, r.lambda);
    }
    const hven::detail::SqpWarmState &w = hven::detail::SqpWarmAccess::state(r.sqp_warm_start);
    if (w.valid || w.x.size() > 0) {
        EXPECT_EQ(w.x, r.x);
        EXPECT_EQ(w.z, z);
        EXPECT_EQ(w.lambda_e, hven::detail::engine_rows(r).lambda_e);
        EXPECT_EQ(w.lambda_i, hven::detail::engine_rows(r).lambda_i);
    }
    if (r.best_iterate) {
        const hven::IterationSnapshot &b = *r.best_iterate;
        ASSERT_EQ(b.x.size(), d.x0.size());
        ASSERT_TRUE(b.x.allFinite());
        const double f = d.f(b.x);
        EXPECT_NEAR(b.f, f, 1e-10 * std::max(1.0, std::abs(f)));
        const double at_best = row_and_box_violation(d, b.x);
        if (!std::isnan(b.feasibility) ||
            !std::isnan(r.feasibility)) { // NaN where it is the result
            EXPECT_NEAR(b.feasibility, at_best, 1e-8 * std::max(1.0, at_best));
        }
        if (!std::isnan(b.stationarity) && b.lambda.size() == r.lambda.size() &&
            b.z.size() == b.x.size()) {
            const double norm =
                (d.grad(b.x) + d.jac(b.x).transpose() * b.lambda - b.z).lpNorm<Eigen::Infinity>();
            const double slack = 1e-9 * std::max(1.0, b.lambda.lpNorm<Eigen::Infinity>());
            EXPECT_GE(b.stationarity, norm - slack);
            EXPECT_LE(b.stationarity, norm + b.z.lpNorm<Eigen::Infinity>() + slack);
        }
    }
}

// Every call of the model in turn, one problem and one configuration to a test, in kSlices parts.
constexpr int kSlices = 4;

std::vector<Def> swept_problems() {
    return {circle_and_line(), boxed_circle_and_line(), shifted_circle(), resuming_ellipse(),
            badly_scaled()};
}

class SqpEvaluationErrorsSweep : public ::testing::TestWithParam<std::tuple<int, int, int>> {};

TEST_P(SqpEvaluationErrorsSweep, OneFailingCallNeverEscapesAndNeverGivesAFalseAnswer) {
    const Def d = swept_problems()[static_cast<std::size_t>(std::get<0>(GetParam()))];
    const Config c = configs()[static_cast<std::size_t>(std::get<1>(GetParam()))];
    SCOPED_TRACE(d.label + ", " + c.label);
    auto clean_nlp = make(d);
    const Outcome clean = run(clean_nlp, c.options);
    ASSERT_FALSE(clean.threw_evaluation);
    expect_consistent(d, clean.r);
    expect_whole_answer(d, clean);
    if (d.label != "badly_scaled") {
        EXPECT_GT(clean.r.counters.restoration_entries, 0) << "premise";
    }
    const std::vector<bool> allowed = may_propagate(*clean_nlp);
    const std::size_t calls = clean_nlp->log.size();
    for (std::size_t index = static_cast<std::size_t>(std::get<2>(GetParam())); index < calls;
         index += kSlices) {
        const Kind kind = clean_nlp->log[index].kind;
        {
            // Any other exception leaves the solve, whichever call it comes from.
            SCOPED_TRACE("call " + std::to_string(index) + " of " + std::to_string(calls) + " (" +
                         name(kind) + "), foreign");
            auto nlp = make(d, Mode::kForeign);
            nlp->fault = [&](Kind, const VectorXd &, std::size_t i) { return i == index; };
            const Outcome t = run(nlp, c.options);
            EXPECT_TRUE(t.threw_foreign);
            EXPECT_EQ(t.last.status, SolveStatus::kInterrupted);
            EXPECT_EQ(t.last.stop_reason, StopReason::kException);
            EXPECT_EQ(nlp->log.size(), index + 1) << "the model was called on";
        }
        std::optional<SqpResult> thrown;
        const bool again = (index / kSlices) % 3 == 0;
        for (const Mode mode : {Mode::kThrow, Mode::kNaN}) {
            SCOPED_TRACE("call " + std::to_string(index) + " of " + std::to_string(calls) + " (" +
                         name(kind) + "), " + (mode == Mode::kThrow ? "throw" : "nan"));
            auto nlp = make(d, mode);
            nlp->fault = [&](Kind, const VectorXd &, std::size_t i) { return i == index; };
            const Outcome t = run(nlp, c.options, nullptr, again);
            ASSERT_EQ(nlp->failed(), 1);
            if (t.threw_evaluation) {
                EXPECT_TRUE(mode == Mode::kThrow && allowed[index])
                    << "an EvaluationError past the start point left solve()";
                continue;
            }
            EXPECT_NE(t.r.status, SolveStatus::kInterrupted) << t.r.message;
            expect_consistent(d, t.r);
            expect_whole_answer(d, t);
            if (d.label == "badly_scaled") {
                EXPECT_FALSE(t.r.infeasibility_certified) << "a line has feasible points";
            }
            if (again) { // the solver is as good as a new one
                ASSERT_EQ(t.again.status, clean.r.status) << t.again.message;
                EXPECT_EQ(t.again.stop_reason, clean.r.stop_reason);
                EXPECT_EQ(t.again.evaluation_errors.count, 0);
                EXPECT_EQ(t.again.f, clean.r.f);
                expect_same_answer(t.again, clean.r, true);
            }
            // One failing call is one count at most, and the same whether it threw or
            // returned NaN. Not asked of the rows and the Jacobian: the engine keeps those
            // for the last point, and a kept NaN can reject several trials.
            if (kind == Kind::kG || kind == Kind::kJac) {
                continue;
            }
            EXPECT_LE(t.r.evaluation_errors.count, 1);
            if (mode == Mode::kThrow) {
                thrown = t.r;
            } else if (thrown) {
                EXPECT_EQ(t.r.evaluation_errors.count, thrown->evaluation_errors.count)
                    << t.r.evaluation_errors.last_message << " / "
                    << thrown->evaluation_errors.last_message;
                if (kind != Kind::kHess) {
                    EXPECT_EQ(t.r.status, thrown->status)
                        << t.r.message << " / " << thrown->message;
                    EXPECT_EQ(t.r.x, thrown->x);
                }
            }
        }
    }
}

std::string sweep_name(const ::testing::TestParamInfo<std::tuple<int, int, int>> &info) {
    const auto [problem, config, slice] = info.param;
    return swept_problems()[static_cast<std::size_t>(problem)].label + "_" +
           configs()[static_cast<std::size_t>(config)].label + "_" + std::to_string(slice);
}

INSTANTIATE_TEST_SUITE_P(EveryCall, SqpEvaluationErrorsSweep,
                         ::testing::Combine(::testing::Range(0, 5), ::testing::Range(0, 3),
                                            ::testing::Range(0, kSlices)),
                         sweep_name);

// --- The point a restoration hands back ----------------------------------------------------------

// The scalings a restored point is read under. The restoration itself runs unscaled.
std::vector<FinalCase> restored_cases() {
    std::vector<FinalCase> out = infeasible_final_cases();
    FinalCase plain{"unscaled", badly_scaled_infeasible(1.0, 1.0), SqpOptions{}, 0};
    plain.options.row_scaling = false;
    plain.options.column_scaling = hven::SqpColumnScaling::kOff;
    out.push_back(plain);
    return out;
}

// The restoration has found the problem infeasible, which is a statement about the constraints. It
// stays where the objective or its gradient does not exist, at the point it was made for.
TEST(SqpEvaluationErrors,
     AnInfeasibleVerdictStaysWhereOnlyTheObjectiveIsMissingAtTheRestoredPoint) {
    for (const FinalCase &c : restored_cases()) {
        for (const hven::ReturnBest best :
             {hven::ReturnBest::kNever, hven::ReturnBest::kOnAnyNonOptimal}) {
            SqpOptions o = c.options;
            o.common.return_best = best;
            PhaseSink clean_sink;
            const Outcome clean = run(make(c.def), o, &clean_sink);
            ASSERT_EQ(clean.r.status, SolveStatus::kInfeasible) << clean.r.message;
            ASSERT_TRUE(clean.r.infeasibility_certified) << clean.r.message;
            for (const Kind kind : {Kind::kF, Kind::kGrad}) {
                for (const Mode mode : {Mode::kThrow, Mode::kNaN}) {
                    SCOPED_TRACE(fmt::format("{}, {} {}, return best {}", c.label, name(kind),
                                             mode == Mode::kThrow ? "throw" : "nan",
                                             best != hven::ReturnBest::kNever));
                    auto nlp = make(c.def, mode);
                    bool armed = false; // from the end of the phase to the end of the solve
                    nlp->fault = [&](Kind k, const VectorXd &, std::size_t) {
                        return armed && k == kind;
                    };
                    PhaseSink sink;
                    sink.on_phase_end = [&](int phase) { armed = phase == clean_sink.phases; };
                    const Outcome t = run(nlp, o, &sink);
                    ASSERT_FALSE(t.threw_evaluation);
                    ASSERT_EQ(nlp->failed(), 1) << "asked once for what does not exist";
                    EXPECT_EQ(t.r.evaluation_errors.count, 1);
                    if (mode == Mode::kThrow) {
                        EXPECT_EQ(t.r.evaluation_errors.last_message, kModelWords);
                    } else {
                        EXPECT_EQ(t.r.evaluation_errors.last_message,
                                  kind == Kind::kF
                                      ? "non-finite objective value at the restored point"
                                      : "non-finite objective gradient at the restored point");
                    }
                    EXPECT_NE(t.r.message.find("at the restored point"), std::string::npos)
                        << t.r.message;
                    EXPECT_EQ(t.r.status, SolveStatus::kInfeasible) << t.r.message;
                    EXPECT_EQ(t.r.stop_reason, clean.r.stop_reason);
                    EXPECT_TRUE(t.r.infeasibility_certified);
                    EXPECT_EQ(t.r.infeasibility_second_order, clean.r.infeasibility_second_order);
                    EXPECT_FALSE(t.r.returned_best_iterate);
                    expect_same_answer(t.r, clean.r);
                    expect_sound_or_unmeasured(c.def, t.r, clean.r);
                    EXPECT_EQ(std::isnan(t.r.f), kind == Kind::kF);
                    EXPECT_EQ(std::isnan(t.r.stationarity), kind == Kind::kGrad);
                    EXPECT_EQ(std::isnan(t.r.convergence.stationarity), kind == Kind::kGrad);
                    EXPECT_EQ(std::isnan(t.r.convergence.kkt_residual), kind == Kind::kGrad);
                    EXPECT_FALSE(std::isnan(t.r.feasibility));
                    EXPECT_FALSE(std::isnan(t.r.complementarity));
                    EXPECT_FALSE(std::isnan(t.r.convergence.feasibility));
                    EXPECT_EQ(t.r.g, clean.r.g);
                    EXPECT_EQ(t.r.counters.evals_full, clean.r.counters.evals_full);
                    // The entry is counted: it has a measured outcome.
                    EXPECT_EQ(t.r.counters.restoration_entries, 1);
                    EXPECT_EQ(std::isnan(t.r.counters.diagnostics.restoration_f_out),
                              kind == Kind::kF);
                    ASSERT_EQ(sink.exits.size(), 1u);
                    EXPECT_EQ(sink.exits[0].how, "locally_infeasible");
                    EXPECT_TRUE(sink.exits[0].violation.has_value());
                }
            }
        }
    }
}

// Going on from the restored point needs the objective. Without it the solve ends at the point
// restoration was asked for at.
TEST(SqpEvaluationErrors, ASolveDoesNotResumeWhereTheObjectiveIsMissing) {
    const Def d = resuming_ellipse();
    PhaseSink clean_sink;
    const Outcome clean = run(make(d), SqpOptions{}, &clean_sink);
    ASSERT_EQ(clean.r.status, SolveStatus::kOptimal) << clean.r.message;
    ASSERT_EQ(clean_sink.exits.size(), 1u);
    ASSERT_EQ(clean_sink.exits[0].how, "resumed") << "premise";
    for (const Kind kind : {Kind::kF, Kind::kGrad}) {
        for (const Mode mode : {Mode::kThrow, Mode::kNaN}) {
            SCOPED_TRACE(fmt::format("{} {}", name(kind), mode == Mode::kThrow ? "throw" : "nan"));
            auto nlp = make(d, mode);
            bool armed = false;
            nlp->fault = [&](Kind k, const VectorXd &, std::size_t) {
                return armed && k == kind && std::exchange(armed, false);
            };
            PhaseSink sink;
            sink.on_phase_end = [&](int phase) { armed = phase == clean_sink.phases; };
            const Outcome t = run(nlp, SqpOptions{}, &sink);
            ASSERT_FALSE(t.threw_evaluation);
            ASSERT_EQ(nlp->failed(), 1);
            EXPECT_EQ(t.r.status, SolveStatus::kNumericalError) << t.r.message;
            EXPECT_EQ(t.r.stop_reason, StopReason::kRestorationNonFinite) << t.r.message;
            EXPECT_EQ(t.r.x, d.x0) << "the point restoration was asked for at";
            EXPECT_EQ(t.r.f, d.f(d.x0));
            EXPECT_TRUE((t.r.lambda.array() == 0.0).all());
            EXPECT_TRUE((t.r.z.array() == 0.0).all());
            EXPECT_TRUE(std::isnan(t.r.stationarity));
            EXPECT_EQ(t.r.evaluation_errors.count, 1);
            EXPECT_EQ(t.r.counters.restoration_entries, 0);
            ASSERT_EQ(sink.exits.size(), 1u);
            EXPECT_EQ(sink.exits[0].how, "non_finite");
            EXPECT_FALSE(sink.exits[0].violation.has_value());
        }
    }
}

// Where the constraints themselves cannot be measured nothing was found out. The exit returns the
// point restoration was asked for at, with its multipliers cleared: the bound prices too, which
// belong to the row multipliers that were discarded.
TEST(SqpEvaluationErrors, ARestorationEndingWhereTheConstraintsAreNotFiniteIsReportedAsSuch) {
    for (const FinalCase &c : final_cases()) {
        const double s = c.options.column_scaling == hven::SqpColumnScaling::kAlways ? 1e-9 : 1.0;
        Def d = badly_scaled_infeasible(s, 1.0);
        d.x0 = vec2(1.0, 0.95 / s);
        d.xl = vec2(1.0, -kInf); // the violation is least at (1, 0.45), on the bound
        d.xu = vec2(kInf, kInf);
        for (const bool scaled : {false, true}) {
            SqpOptions o;
            o.row_scaling = scaled && c.options.row_scaling;
            o.column_scaling = scaled ? c.options.column_scaling : hven::SqpColumnScaling::kOff;
            PhaseSink clean_sink;
            (void)run_native(make(d), o, &clean_sink);
            ASSERT_GT(clean_sink.phases, 0) << "premise";
            for (const Kind kind : {Kind::kG, Kind::kJac}) {
                for (const Mode mode : {Mode::kThrow, Mode::kNaN}) {
                    SCOPED_TRACE(fmt::format("{} {} {} {}", c.label, scaled, name(kind),
                                             mode == Mode::kThrow ? "throw" : "nan"));
                    auto nlp = make(d, mode);
                    bool armed = false;
                    nlp->fault = [&](Kind k, const VectorXd &, std::size_t) {
                        return armed && k == kind && std::exchange(armed, false);
                    };
                    PhaseSink sink;
                    sink.on_phase_end = [&](int phase) { armed = phase == clean_sink.phases; };
                    const SqpResult r = run_native(nlp, o, &sink);
                    ASSERT_EQ(nlp->failed(), 1) << "premise: a read after the sub-solve";
                    EXPECT_EQ(r.status, SolveStatus::kNumericalError);
                    EXPECT_EQ(r.stop_reason, StopReason::kRestorationNonFinite);
                    EXPECT_FALSE(r.infeasibility_certified);
                    EXPECT_EQ(r.evaluation_errors.count, 1);
                    ASSERT_EQ(r.x.size(), 2);
                    EXPECT_NEAR(r.x(0), 1.0, 1e-9) << "premise: the bound is active";
                    EXPECT_GT(std::abs(s * r.x(1) - 0.45), 1e-3)
                        << "the requesting point, not the restored";
                    ASSERT_EQ(r.z.size(), 2);
                    EXPECT_TRUE((r.z.array() == 0.0).all()) << r.z.transpose();
                    EXPECT_EQ(r.f, d.f(r.x));
                    EXPECT_TRUE(std::isnan(r.stationarity)) << "no prices, no stationarity";
                    EXPECT_TRUE(std::isnan(r.complementarity));
                    ASSERT_EQ(r.scaling.active, o.row_scaling) << "premise";
                    ASSERT_EQ(r.scaling.columns_active,
                              o.column_scaling == hven::SqpColumnScaling::kAlways)
                        << "premise";
                    EXPECT_NEAR(r.feasibility, row_and_box_violation(d, r.x), 1e-12)
                        << "the point itself was measured";
                    EXPECT_EQ(r.counters.restoration_entries, 0);
                    ASSERT_EQ(sink.exits.size(), 1u);
                    EXPECT_EQ(sink.exits[0].how, "non_finite");
                    EXPECT_FALSE(sink.exits[0].violation.has_value());
                }
            }
        }
    }
}

// A phase cut short by a limit hands its point back as a finished one does. Where that point cannot
// be evaluated there is nothing to report at it, and the limit does not hide it. The best point
// that the phase measured before it is returned, and the entry point if that end was the best.
TEST(SqpEvaluationErrors, ALimitInsideARestorationDoesNotHideAPointThatCannotBeEvaluated) {
    int entry_returned = 0, best_returned = 0;
    for (const FinalCase &c : restored_cases()) {
        // The limit that the first phase meets after it has moved away from its start: among the
        // first ones after the iteration that asks for it, counted on a solve without a limit.
        SqpOptions o = with_sqp_walk(c.options);
        int asked = 0;
        {
            hven::detail::SqpSolverImpl solver(o);
            bool in_phase = false;
            solver.set_iteration_callback(
                [&](const hven::IterationEvent &e) {
                    in_phase = in_phase || e.recovering;
                    if (!in_phase) {
                        asked = static_cast<int>(e.iteration);
                    }
                    return hven::CallbackAction::kContinue;
                },
                hven::kDefaultIterationPayload, hven::CallbackScope::kIncludeRestoration);
            (void)solver.solve(NativeModel(make(c.def)), c.def.x0);
            ASSERT_TRUE(in_phase) << "premise: " << c.label;
        }
        std::optional<VectorXd> entry;
        VectorXd best; // what the same limit returns where every point can be evaluated
        for (int limit = asked + 1; limit <= asked + 12 && !entry; ++limit) {
            o.common.max_iterations = limit;
            PhaseSink sink;
            VectorXd asked_at;
            const SqpResult clean = run_native(make(c.def), o, &sink, [&](const auto &e) {
                if (!e.recovering) {
                    asked_at = e.x;
                }
            });
            if (clean.status == SolveStatus::kIterationLimit && sink.phases == 1 &&
                sink.exits.size() == 1 && !near(clean.x, asked_at, 1e-3)) {
                entry = asked_at;
                best = clean.x;
            }
        }
        ASSERT_TRUE(entry.has_value()) << "premise: " << c.label;
        for (const Kind kind : {Kind::kF, Kind::kGrad, Kind::kG, Kind::kJac}) {
            for (const Mode mode : {Mode::kThrow, Mode::kNaN}) {
                SCOPED_TRACE(fmt::format("{} {} {}", c.label, name(kind),
                                         mode == Mode::kThrow ? "throw" : "nan"));
                auto nlp = make(c.def, mode);
                bool armed = false;
                nlp->fault = [&](Kind k, const VectorXd &, std::size_t) {
                    return armed && k == kind && std::exchange(armed, false);
                };
                PhaseSink sink;
                sink.on_phase_end = [&](int) { armed = true; };
                const SqpResult r = run_native(nlp, o, &sink);
                ASSERT_EQ(nlp->failed(), 1);
                EXPECT_EQ(r.status, SolveStatus::kNumericalError);
                EXPECT_EQ(r.stop_reason, StopReason::kRestorationNonFinite);
                EXPECT_EQ(r.evaluation_errors.count, 1);
                EXPECT_EQ(r.f, c.def.f(r.x));
                if (near(r.x, *entry, 1e-12 * entry->lpNorm<Eigen::Infinity>())) {
                    ++entry_returned;
                    EXPECT_TRUE((hven::detail::engine_rows(r).lambda_e.array() == 0.0).all());
                    EXPECT_TRUE((r.z.array() == 0.0).all());
                    EXPECT_TRUE(std::isnan(r.stationarity));
                    EXPECT_TRUE(std::isnan(r.complementarity));
                } else {
                    ++best_returned;
                    EXPECT_TRUE(near(r.x, best, 1e-12 * best.lpNorm<Eigen::Infinity>()));
                    EXPECT_LT(r.feasibility, row_and_box_violation(c.def, *entry));
                    EXPECT_FALSE(std::isnan(r.stationarity));
                    EXPECT_FALSE(std::isnan(r.complementarity));
                }
                EXPECT_NEAR(r.feasibility, row_and_box_violation(c.def, r.x), 1e-12);
                EXPECT_EQ(r.counters.restoration_entries, 0);
            }
        }
    }
    EXPECT_GT(entry_returned, 0) << "premise";
    EXPECT_GT(best_returned, 0) << "premise";
}

// A stop inside a restoration returns the point restoration was asked for at, with that point's own
// multipliers, whatever becomes of the phase's: where the phase's point cannot be evaluated, and
// where the final measurement of the returned one fails.
TEST(SqpEvaluationErrors, AStopInsideARestorationStaysAStop) {
    for (const FinalCase &c : restored_cases()) {
        const auto stopped = [&](const std::shared_ptr<RecordingNlp> &nlp, PhaseSink &sink) {
            hven::detail::SqpSolverImpl solver(with_sqp_walk(c.options));
            solver.attach_trace(&sink);
            solver.set_iteration_callback(
                [](const hven::IterationEvent &e) {
                    return e.recovering && e.iteration >= 1 ? hven::CallbackAction::kStop
                                                            : hven::CallbackAction::kContinue;
                },
                hven::kDefaultIterationPayload, hven::CallbackScope::kIncludeRestoration);
            SqpResult r = solver.solve(NativeModel(nlp), nlp->d.x0);
            r.stop_reason = solver.last_stop_reason();
            return r;
        };
        PhaseSink clean_sink;
        std::size_t at_exit = 0; // the first call after the phase
        auto clean_nlp = make(c.def);
        clean_sink.on_phase_end = [&](int) { at_exit = clean_nlp->log.size(); };
        const SqpResult clean = stopped(clean_nlp, clean_sink);
        ASSERT_EQ(clean.status, SolveStatus::kInterrupted) << c.label;
        ASSERT_TRUE(clean.returned_pre_restoration_point) << c.label;
        ASSERT_EQ(clean_sink.phases, 1);
        for (const Kind kind : {Kind::kF, Kind::kGrad, Kind::kG, Kind::kJac}) {
            // The read of the phase's point, and the last read of the returned one.
            const std::vector<std::size_t> at = clean_nlp->indices(kind);
            std::vector<std::size_t> reads = {*std::lower_bound(at.begin(), at.end(), at_exit)};
            ASSERT_NE(clean_nlp->log[reads[0]].x, clean.x) << "premise";
            if (c.measurements > 0) {
                reads.push_back(at.back());
                ASSERT_EQ(clean_nlp->log[at.back()].x, clean.x) << "premise";
            }
            for (const std::size_t index : reads) {
                for (const Mode mode : {Mode::kThrow, Mode::kNaN}) {
                    const bool restored = index == reads[0];
                    SCOPED_TRACE(fmt::format("{} {} {}, {}", c.label, name(kind),
                                             mode == Mode::kThrow ? "throw" : "nan",
                                             restored ? "restored point" : "final measurement"));
                    auto nlp = make(c.def, mode);
                    nlp->fault = [&](Kind, const VectorXd &, std::size_t i) { return i == index; };
                    PhaseSink sink;
                    const SqpResult r = stopped(nlp, sink);
                    ASSERT_EQ(nlp->failed(), 1);
                    EXPECT_EQ(r.status, SolveStatus::kInterrupted);
                    EXPECT_EQ(r.stop_reason, StopReason::kCallbackStop);
                    EXPECT_TRUE(r.returned_pre_restoration_point);
                    EXPECT_EQ(r.evaluation_errors.count, 1);
                    expect_same_answer(r, clean);
                    EXPECT_EQ(hven::detail::engine_rows(r).lambda_e,
                              hven::detail::engine_rows(clean).lambda_e);
                    expect_sound_or_unmeasured(c.def, r, clean);
                    if (restored) {
                        EXPECT_EQ(r.f, clean.f);
                        EXPECT_EQ(r.stationarity, clean.stationarity);
                        EXPECT_EQ(r.feasibility, clean.feasibility);
                    } else {
                        EXPECT_TRUE(std::isnan(r.f) || (kind != Kind::kF && mode == Mode::kNaN));
                    }
                }
            }
        }
    }
}

// The best iterate asked for at a failure takes the place of the point restoration was asked for
// at, with its own multipliers and values.
TEST(SqpEvaluationErrors, ARestoredPointThatCannotBeEvaluatedGivesWayToTheBestIterate) {
    for (const FinalCase &c : restored_cases()) {
        SqpOptions o = c.options;
        o.common.return_best = hven::ReturnBest::kOnAnyNonOptimal;
        PhaseSink clean_sink;
        (void)run_native(make(c.def), o, &clean_sink);
        ASSERT_GT(clean_sink.phases, 0) << "premise";
        for (const Kind kind : {Kind::kG, Kind::kJac}) {
            for (const Mode mode : {Mode::kThrow, Mode::kNaN}) {
                SCOPED_TRACE(fmt::format("{} {} {}", c.label, name(kind),
                                         mode == Mode::kThrow ? "throw" : "nan"));
                auto nlp = make(c.def, mode);
                bool armed = false;
                nlp->fault = [&](Kind k, const VectorXd &, std::size_t) {
                    return armed && k == kind && std::exchange(armed, false);
                };
                PhaseSink sink;
                sink.on_phase_end = [&](int phase) { armed = phase == clean_sink.phases; };
                const SqpResult r = run_native(nlp, o, &sink);
                ASSERT_EQ(nlp->failed(), 1);
                EXPECT_EQ(r.status, SolveStatus::kNumericalError);
                EXPECT_EQ(r.stop_reason, StopReason::kRestorationNonFinite);
                EXPECT_EQ(r.evaluation_errors.count, 1);
                ASSERT_TRUE(r.returned_best_iterate);
                ASSERT_TRUE(r.best_iterate.has_value());
                EXPECT_EQ(r.x, r.best_iterate->x);
                EXPECT_EQ(r.f, c.def.f(r.x));
                EXPECT_NEAR(r.feasibility, row_and_box_violation(c.def, r.x), 1e-12);
                EXPECT_FALSE(std::isnan(r.stationarity)) << "its own multipliers";
            }
        }
    }
}

// Parts that are finite and whose sum is not: the Lagrangian gradient does not exist, though the
// constraints, the objective and its gradient do. That is no missing objective.
TEST(SqpEvaluationErrors, AnOverflowingLagrangianGradientIsNoMissingObjective) {
    constexpr double kHuge = 1.2e308;
    for (const bool both : {false, true}) {
        SCOPED_TRACE(both);
        auto nlp = make(shifted_circle());
        bool armed = false;
        nlp->alter = [&](Kind k, const VectorXd &, hven::VecRef values) {
            if (armed && (k == Kind::kGrad || both)) {
                values(0) = kHuge; // the phase's multiplier is 1
            }
        };
        PhaseSink sink;
        sink.on_phase_end = [&](int) { armed = true; };
        const SqpResult r = run_native(nlp, SqpOptions{}, &sink);
        EXPECT_EQ(r.evaluation_errors.count, 0) << "every value was finite";
        if (both) {
            EXPECT_EQ(r.status, SolveStatus::kNumericalError);
            EXPECT_EQ(r.stop_reason, StopReason::kRestorationNonFinite);
            EXPECT_EQ(r.counters.restoration_entries, 0);
        } else {
            EXPECT_EQ(r.status, SolveStatus::kInfeasible) << "the sum is finite";
            EXPECT_EQ(r.counters.restoration_entries, 1);
        }
    }
}

// The same sum in the final measurement of a scaled solve.
TEST(SqpEvaluationErrors, AnOverflowInTheFinalMeasurementWithdrawsAnInfeasibleVerdict) {
    const FinalCase c = infeasible_final_cases()[0];
    auto clean_nlp = make(c.def);
    const SqpResult clean = run_native(clean_nlp, c.options);
    ASSERT_EQ(clean.status, SolveStatus::kInfeasible);
    ASSERT_GT(hven::detail::engine_rows(clean).lambda_e(0), 0.9) << "premise: the phase's selector";
    const std::size_t from = final_calls(*clean_nlp, Kind::kG, 1).front();
    auto nlp = make(c.def);
    nlp->alter = [&](Kind, const VectorXd &, hven::VecRef values) {
        if (nlp->log.size() > from) {
            values(0) = 1.2e308;
        }
    };
    const SqpResult r = run_native(nlp, c.options);
    EXPECT_EQ(r.status, SolveStatus::kNumericalError);
    EXPECT_EQ(r.stop_reason, StopReason::kNonFiniteIterate);
    EXPECT_FALSE(r.infeasibility_certified);
}

// The same overflow at a point where the objective is missing as well: the constraints' part of the
// sum is not finite by itself, so nothing at that point carries a verdict.
TEST(SqpEvaluationErrors, AnOverflowIsNotTakenForTheMissingObjectiveBesideIt) {
    for (const Mode mode : {Mode::kThrow, Mode::kNaN}) {
        for (const bool overflow : {false, true}) {
            SCOPED_TRACE(fmt::format("{}, {}", mode == Mode::kThrow ? "throw" : "nan",
                                     overflow ? "overflow" : "finite"));
            const Def d = shifted_circle();
            auto nlp = make(d, mode);
            bool armed = false;
            nlp->fault = [&](Kind k, const VectorXd &, std::size_t) {
                return armed && k == Kind::kF;
            };
            nlp->alter = [&](Kind, const VectorXd &, hven::VecRef values) {
                if (armed && overflow) {
                    values(0) = 1.2e308; // the gradient's and the Jacobian's; the multiplier is 1
                }
            };
            PhaseSink sink;
            sink.on_phase_end = [&](int) { armed = true; };
            const SqpResult r = run_native(nlp, with_sqp_walk(), &sink);
            // At the phase's last point, and where that one carries no verdict also at its best.
            EXPECT_EQ(r.evaluation_errors.count, overflow ? 2 : 1);
            if (overflow) {
                EXPECT_EQ(r.status, SolveStatus::kNumericalError);
                EXPECT_EQ(r.stop_reason, StopReason::kRestorationNonFinite);
                EXPECT_FALSE(r.infeasibility_certified);
                EXPECT_TRUE(std::isnan(r.stationarity)) << r.stationarity;
                EXPECT_DOUBLE_EQ(r.f, d.f(r.x)) << "the point restoration was asked for at";
            } else {
                EXPECT_EQ(r.status, SolveStatus::kInfeasible);
                EXPECT_FALSE(std::isnan(r.stationarity));
            }
        }
    }
}

// An objective that is infinite at the restored point is as missing as one that is NaN there: the
// verdict stays and f reads NaN under every scaling, never the infinity.
TEST(SqpEvaluationErrors, AnInfiniteObjectiveAtTheRestoredPointIsReportedAsMissing) {
    for (const FinalCase &c : restored_cases()) {
        for (const double value : {kInf, -kInf}) {
            SCOPED_TRACE(fmt::format("{} {}", c.label, value));
            PhaseSink clean_sink;
            const Outcome clean = run(make(c.def), c.options, &clean_sink);
            ASSERT_EQ(clean.r.status, SolveStatus::kInfeasible) << clean.r.message;
            bool armed = false; // from the end of the phase to the end of the solve
            Def d = c.def;
            d.f = [&armed, value, f = c.def.f](const VectorXd &x) { return armed ? value : f(x); };
            auto nlp = make(d);
            PhaseSink sink;
            sink.on_phase_end = [&](int phase) { armed = phase == clean_sink.phases; };
            const Outcome t = run(nlp, c.options, &sink);
            EXPECT_EQ(t.r.status, SolveStatus::kInfeasible) << t.r.message;
            EXPECT_EQ(t.r.stop_reason, clean.r.stop_reason);
            EXPECT_EQ(t.r.evaluation_errors.count, 1);
            EXPECT_EQ(t.r.evaluation_errors.last_message,
                      "non-finite objective value at the restored point");
            EXPECT_TRUE(std::isnan(t.r.f)) << t.r.f;
            EXPECT_TRUE(std::isnan(t.r.counters.diagnostics.restoration_f_out))
                << t.r.counters.diagnostics.restoration_f_out;
            expect_same_answer(t.r, clean.r);
        }
    }
}

// And at a start point that column scaling hands back in the caller's variables.
TEST(SqpEvaluationErrors, AnInfiniteObjectiveAtTheStartOfAColumnScaledSolveIsReportedAsMissing) {
    for (const FinalCase &c : restored_cases()) {
        if (c.options.column_scaling != hven::SqpColumnScaling::kAlways) {
            continue;
        }
        for (const double value : {kInf, -kInf}) {
            SCOPED_TRACE(fmt::format("{} {}", c.label, value));
            Def d = c.def;
            d.f = [value](const VectorXd &) { return value; };
            const Outcome t = run(make(d), c.options);
            EXPECT_EQ(t.r.status, SolveStatus::kNumericalError) << t.r.message;
            EXPECT_EQ(t.r.stop_reason, StopReason::kNonFiniteStart) << t.r.message;
            ASSERT_TRUE(t.r.scaling.columns_active) << "premise";
            EXPECT_EQ(t.r.x, d.x0);
            EXPECT_TRUE(std::isnan(t.r.f)) << t.r.f;
            expect_unmeasured(t.r);
        }
    }
}

// Whatever the scaling, and with none, an infinite objective at the start was not evaluated.
TEST(SqpEvaluationErrors, AnInfiniteObjectiveAtTheStartIsReportedAsMissingUnderEveryScaling) {
    for (const FinalCase &c : restored_cases()) {
        for (const double value : {kInf, -kInf}) {
            SCOPED_TRACE(fmt::format("{} {}", c.label, value));
            Def d = c.def;
            d.f = [value](const VectorXd &) { return value; };
            const Outcome t = run(make(d), c.options);
            EXPECT_EQ(t.r.status, SolveStatus::kNumericalError) << t.r.message;
            EXPECT_EQ(t.r.stop_reason, StopReason::kNonFiniteStart) << t.r.message;
            EXPECT_NE(t.r.message.find("objective value"), std::string::npos) << t.r.message;
            EXPECT_EQ(t.r.x, d.x0);
            EXPECT_TRUE(std::isnan(t.r.f)) << t.r.f;
            expect_unmeasured(t.r);
        }
    }
}

// min v^2 + w^2 / 2 with v^2 >= 1, from v = 0: there the violation has a maximum, which first
// derivatives take for a minimum. Restoration stops at once, its second-order check finds the
// violation lower to both sides, and the solve goes on from a point the check has found.
Def leaves_a_maximum_of_the_violation() {
    Def d;
    d.label = "leaves_a_maximum_of_the_violation";
    d.x0 = vec2(0.0, 1.0);
    d.xl = vec2(-kInf, -kInf);
    d.xu = vec2(kInf, kInf);
    d.gl = VectorXd::Constant(1, 1.0);
    d.gu = VectorXd::Constant(1, kInf);
    d.f = [](const VectorXd &x) { return x(0) * x(0) + 0.5 * x(1) * x(1); };
    d.grad = [](const VectorXd &x) { return vec2(2.0 * x(0), x(1)); };
    d.g = [](const VectorXd &x) { return VectorXd::Constant(1, x(0) * x(0)); };
    d.jac = [](const VectorXd &x) { return MatrixXd(vec2(2.0 * x(0), 0.0).transpose()); };
    d.hess = [](const VectorXd &, double of, const VectorXd &l) {
        MatrixXd H = MatrixXd::Zero(2, 2);
        H(0, 0) = 2.0 * of + 2.0 * l(0);
        H(1, 1) = of;
        return H;
    };
    return d;
}

// The check looks for its point by longer and longer steps. One to where the constraints cannot be
// evaluated ends that search and not the check: the lower points found before it stand. Taking it
// for a check that could not be made would certify a feasible problem as infeasible.
TEST(SqpEvaluationErrors, AFailureFarFromTheRestoredPointDoesNotEndItsSecondOrderCheck) {
    const Def d = leaves_a_maximum_of_the_violation();
    std::optional<SqpResult> as_nan;
    for (const Mode mode : {Mode::kNaN, Mode::kThrow}) {
        SCOPED_TRACE(mode == Mode::kThrow ? "throw" : "nan");
        auto nlp = make(d, mode);
        bool in_check = false; // between the first phase and the second
        nlp->fault = [&](Kind k, const VectorXd &x, std::size_t) {
            return in_check && k == Kind::kG && std::abs(x(0)) > 0.75;
        };
        PhaseSink sink;
        sink.on_phase_end = [&](int phase) { in_check = phase == 1; };
        sink.on_begin = [&](int) { in_check = false; };
        const Outcome t = run(nlp, SqpOptions{}, &sink);
        ASSERT_FALSE(t.threw_evaluation);
        ASSERT_EQ(nlp->failed(), 1) << "premise: one step of the search went too far";
        EXPECT_EQ(t.r.status, SolveStatus::kOptimal) << t.r.message;
        EXPECT_FALSE(t.r.infeasibility_certified);
        EXPECT_EQ(t.r.counters.diagnostics.restoration_second_order_escapes, 1);
        EXPECT_NEAR(std::abs(t.r.x(0)), 1.0, 1e-6);
        expect_consistent(d, t.r);
        if (as_nan) {
            EXPECT_EQ(t.r.x, as_nan->x);
            expect_same_work(t.r, *as_nan);
        }
        as_nan = t.r;
    }
}

// Another exception out of that check leaves solve(), and last_result() has the work the check had
// done by then.
TEST(SqpEvaluationErrors, AForeignExceptionFromTheSecondOrderCheckKeepsTheWorkSpent) {
    const Def d = leaves_a_maximum_of_the_violation();
    auto nlp = make(d, Mode::kForeign);
    bool in_check = false;
    std::size_t from = 0;
    Index probes = 0;
    nlp->fault = [&](Kind k, const VectorXd &, std::size_t) {
        return in_check && k == Kind::kG && ++probes == 3;
    };
    PhaseSink sink;
    sink.on_phase_end = [&](int phase) {
        in_check = phase == 1;
        from = nlp->log.size();
    };
    sink.on_begin = [&](int) { in_check = false; };
    const Outcome t = run(nlp, SqpOptions{}, &sink);
    ASSERT_TRUE(t.threw_foreign);
    ASSERT_EQ(nlp->failed(), 1);
    const Index hessians =
        std::count_if(nlp->log.begin() + static_cast<std::ptrdiff_t>(from), nlp->log.end(),
                      [](const Call &c) { return c.kind == Kind::kHess; });
    ASSERT_GT(hessians, 0) << "premise: thrown by the check, past its curvature";
    const auto &c = t.last.counters;
    EXPECT_EQ(t.last.status, SolveStatus::kInterrupted);
    EXPECT_EQ(t.last.stop_reason, StopReason::kException);
    // The call that threw is one of them, and so is the Jacobian read for the column factors.
    EXPECT_EQ(c.diagnostics.evals_values, probes + 1);
    EXPECT_GT(c.diagnostics.restoration_second_order_factorizations, 0);
    EXPECT_GE(c.factorizations, c.diagnostics.restoration_second_order_factorizations);
    EXPECT_EQ(c.diagnostics.restoration_second_order_checks, 0) << "it had no outcome";
}

// What the warm starts carry of prices that were not measured.
TEST(SqpEvaluationErrors, AWarmStartCarriesNoPriceThatWasNotMeasured) {
    VectorXd z(5);
    z << -0.1, kNaN, 3.0, kInf, -kInf;
    VectorXd want(5);
    want << -0.1, 0.0, 3.0, 0.0, 0.0;
    EXPECT_EQ(hven::detail::warm_start_prices(z), want);
}

// The gradient of the Lagrangian without the objective's is no stationarity: not at the multipliers
// of the measurement, and not at the ones with a negative inequality price taken out.
TEST(SqpEvaluationErrors, NoStationarityIsHeldWhereTheGradientIsMissing) {
    hven::detail::NlpEval ev;
    ev.ce = VectorXd(0);
    ev.ci = VectorXd::Zero(1);
    ev.Je = Sparse(0, 1);
    ev.Ji = Sparse(1, 1);
    ev.Ji.insert(0, 0) = 2.0;
    ev.Ji.makeCompressed();
    const VectorXd x = VectorXd::Zero(1), lo = VectorXd::Constant(1, -kInf), up = -lo;
    const VectorXd lambda_i = VectorXd::Constant(1, -1e-10);
    for (const bool missing : {false, true}) {
        ev.grad = VectorXd::Constant(1, missing ? kNaN : 3.0);
        hven::detail::NlpEval parts =
            ev; // as the restored point is measured: 0 for what is missing
        parts.grad = VectorXd::Constant(1, missing ? 0.0 : 3.0);
        const hven::detail::SqpKkt kkt =
            hven::detail::evaluate_kkt_over(1, 0, 1, lo, up, parts, x, VectorXd(0), lambda_i, 1e-8);
        ASSERT_TRUE(kkt.finite);
        const auto stash =
            hven::detail::stash_declared_diagnostics(ev, kkt, x, lambda_i, lo, up, true, 1e-8);
        ASSERT_TRUE(stash.measured && stash.swept_measured) << "premise";
        EXPECT_EQ(std::isnan(stash.d.stationarity), missing);
        EXPECT_EQ(std::isnan(stash.stationarity_swept), missing);
        EXPECT_FALSE(std::isnan(stash.d.complementarity));
        EXPECT_FALSE(std::isnan(stash.complementarity_swept));
    }
}

// min weight (5 a - 3 u + (w - 3)^4) with a + u = 2 and u <= 1, u = s x1: u stays on its bound,
// whose price is not zero for a zero row price, and w needs several iterations. A step to a point
// whose Hessian is not finite is taken back, so either end is at the start point.
Def priced_bound(double s, double weight) {
    Def d;
    d.label = "priced_bound";
    d.x0 = VectorXd::Zero(3);
    d.x0(0) = 1.0;
    d.x0(1) = 1.0 / s;
    d.xl = VectorXd::Constant(3, -kInf);
    d.xu = VectorXd::Constant(3, kInf);
    d.xu(1) = 1.0 / s;
    d.gl = VectorXd::Constant(1, 2.0);
    d.gu = d.gl;
    d.f = [s, weight](const VectorXd &x) {
        return weight * (5.0 * x(0) - 3.0 * s * x(1) + std::pow(x(2) - 3.0, 4));
    };
    d.grad = [s, weight](const VectorXd &x) {
        VectorXd out(3);
        out << 5.0, -3.0 * s, 4.0 * std::pow(x(2) - 3.0, 3);
        return VectorXd(weight * out);
    };
    d.g = [s](const VectorXd &x) { return VectorXd::Constant(1, x(0) + s * x(1)); };
    d.jac = [s](const VectorXd &) {
        MatrixXd J = MatrixXd::Zero(1, 3);
        J(0, 0) = 1.0;
        J(0, 1) = s;
        return J;
    };
    d.hess = [weight](const VectorXd &x, double of, const VectorXd &) {
        MatrixXd H = MatrixXd::Zero(3, 3);
        H(2, 2) = weight * of * 12.0 * (x(2) - 3.0) * (x(2) - 3.0);
        return H;
    };
    return d;
}

// A point whose Hessian is not finite ends the solve with its multipliers cleared: all of them, in
// the caller's variables and in both warm starts as well, though the point is measured once more
// there and its bound is active.
TEST(SqpEvaluationErrors, AnExitThatClearsItsMultipliersClearsThemInTheCallersVariablesToo) {
    std::vector<FinalCase> cases = restored_cases();
    for (const FinalCase &c : cases) {
        const double s = c.options.column_scaling == hven::SqpColumnScaling::kAlways ? 1e-9 : 1.0;
        const double weight = c.options.row_scaling ? 1e4 : 1.0;
        for (const bool at_start : {true, false}) {
            SCOPED_TRACE(fmt::format("{}, {}", c.label, at_start ? "start" : "iterate"));
            const Def d = priced_bound(s, weight);
            auto nlp = make(d, Mode::kNaN);
            nlp->fault = [&](Kind k, const VectorXd &x, std::size_t) {
                return k == Kind::kHess && (x == d.x0) == at_start;
            };
            const Outcome t = run(nlp, c.options);
            ASSERT_FALSE(t.threw_evaluation);
            ASSERT_EQ(t.r.status, SolveStatus::kNumericalError) << t.r.message;
            ASSERT_EQ(t.r.stop_reason,
                      at_start ? StopReason::kNonFiniteStart : StopReason::kNonFiniteIterate);
            ASSERT_EQ(t.r.scaling.columns_active, s != 1.0) << "premise";
            ASSERT_EQ(t.r.scaling.active, c.options.row_scaling) << "premise";
            ASSERT_NEAR(s * t.r.x(1), 1.0, 1e-9) << "premise: the bound is active";
            EXPECT_TRUE((t.r.lambda.array() == 0.0).all());
            EXPECT_TRUE((t.r.z.array() == 0.0).all()) << t.r.z.transpose();
            EXPECT_TRUE((t.r.warm_start.z().array() == 0.0).all());
            EXPECT_TRUE(
                (hven::detail::SqpWarmAccess::state(t.r.sqp_warm_start).z.array() == 0.0).all());
            EXPECT_NEAR(t.r.f, d.f(t.r.x), 1e-12 * std::abs(d.f(t.r.x)));
            EXPECT_NEAR(t.r.feasibility, row_and_box_violation(d, t.r.x), 1e-12);
        }
    }
}

// Feasible, from a start point one rounding below its bound, where the Hessian is not finite: the
// solve moves the point onto the bound and evaluates the model there anew. `s` is the unit of the
// second variable, a power of two: the column factors are then exact and x is met bit for bit.
Def start_below_a_bound(double weight, double s = 1.0) {
    Def d;
    d.label = "start_below_a_bound";
    d.x0 = vec2(-1e-16, 0.5 / s);
    d.xl = vec2(0.0, -kInf);
    d.xu = vec2(kInf, kInf);
    d.gl = VectorXd::Constant(1, 2.0);
    d.gu = d.gl;
    d.f = [weight, s](const VectorXd &x) {
        return weight * (3.0 * x(0) + 0.5 * vec2(x(0), s * x(1)).squaredNorm());
    };
    d.grad = [weight, s](const VectorXd &x) {
        return VectorXd(weight * vec2(x(0) + 3.0, s * (s * x(1))));
    };
    d.g = [s](const VectorXd &x) { return VectorXd::Constant(1, x(0) + s * x(1)); };
    d.jac = [s](const VectorXd &) { return MatrixXd(vec2(1.0, s).transpose()); };
    d.hess = [weight, s](const VectorXd &x, double of, const VectorXd &) {
        MatrixXd H = weight * of * MatrixXd(vec2(1.0, s * s).asDiagonal());
        if (x(0) < 0.0) {
            H(0, 0) = kInf;
        }
        return H;
    };
    return d;
}

// Where the model fails at the point moved onto the bound, no subproblem is solved with what the
// failed evaluation left, and nothing of the point before is reported.
TEST(SqpEvaluationErrors, AFailureAtAPointMovedOntoItsBoundsEndsTheSolveThere) {
    struct Scaling {
        const char *label;
        bool rows, columns;
    };
    for (const Scaling &scaling : {Scaling{"unscaled", false, false}, Scaling{"rows", true, false},
                                   Scaling{"columns", false, true}, Scaling{"both", true, true}}) {
        SCOPED_TRACE(scaling.label);
        const double unit = scaling.columns ? 0x1p-8 : 1.0;
        const Def d = start_below_a_bound(scaling.rows ? 1e3 : 1.0, unit);
        SqpOptions o;
        o.project_start_point = false;
        o.row_scaling = scaling.rows;
        o.column_scaling =
            scaling.columns ? hven::SqpColumnScaling::kAlways : hven::SqpColumnScaling::kOff;
        const Outcome clean = run(make(d), o);
        ASSERT_EQ(clean.r.status, SolveStatus::kOptimal) << clean.r.message;
        ASSERT_EQ(clean.r.scaling.columns_active, scaling.columns) << "premise";
        ASSERT_EQ(clean.r.counters.diagnostics.nonfinite_box_projections, 1) << "premise";
        const VectorXd moved = vec2(0.0, 0.5 / unit);
        for (const Kind kind : {Kind::kF, Kind::kGrad, Kind::kG, Kind::kJac}) {
            for (const Mode mode : {Mode::kThrow, Mode::kNaN}) {
                SCOPED_TRACE(
                    fmt::format("{} {}", name(kind), mode == Mode::kThrow ? "throw" : "nan"));
                auto nlp = make(d, mode);
                nlp->fault = [&](Kind k, const VectorXd &x, std::size_t) {
                    return k == kind && x == moved;
                };
                const Outcome t = run(nlp, o);
                ASSERT_FALSE(t.threw_evaluation);
                EXPECT_EQ(nlp->failed(), 1) << "not asked again";
                // The start (twice with row factors), and the moved point as far as it was asked
                // for: its derivatives only where its values were read. The column rule adds its
                // two Jacobians.
                const bool values_failed = kind == Kind::kF || kind == Kind::kG;
                EXPECT_EQ(t.r.counters.evals_full,
                          (scaling.rows ? 2 : 1) + (values_failed ? 0 : 1));
                EXPECT_EQ(t.r.counters.diagnostics.evals_values,
                          (values_failed ? 1 : 0) + (scaling.columns ? 2 : 0));
                EXPECT_EQ(t.r.status, SolveStatus::kNumericalError) << t.r.message;
                EXPECT_EQ(t.r.stop_reason, StopReason::kNonFiniteStart) << t.r.message;
                EXPECT_EQ(t.r.counters.qp_minor_iters, 0);
                EXPECT_EQ(t.r.counters.restoration_entries, 0);
                EXPECT_EQ(t.r.x, moved);
                EXPECT_TRUE((t.r.lambda.array() == 0.0).all());
                EXPECT_TRUE((t.r.z.array() == 0.0).all());
                expect_unmeasured(t.r);
                // The values are read before the derivatives, the constraints failing takes f with
                // them. An objective that was read is reported whatever the scaling.
                if (kind == Kind::kGrad || kind == Kind::kJac) {
                    EXPECT_DOUBLE_EQ(t.r.f, d.f(moved));
                } else {
                    EXPECT_TRUE(std::isnan(t.r.f)) << t.r.f;
                }
                EXPECT_EQ(t.r.evaluation_errors.count, 1);
                expect_consistent(d, t.r);
            }
        }
    }
}

// A start one rounding below the bound x0 >= 0, where the model differs from its values on the
// bound by an amount of order one and has no finite Hessian: the solve moves the point onto the
// bound before the first subproblem. What it then reports, and what it decides, is of that point.

// The callback stops the solve on the row of the iteration that moved the point.
TEST(SqpEvaluationErrors, AStopAfterAMoveOntoTheBoundsReportsTheMovedPoint) {
    for (const bool scaled : {false, true}) {
        SCOPED_TRACE(scaled ? "rows" : "unscaled");
        const double weight = scaled ? 1e3 : 1.0;
        Def d = start_below_a_bound(weight);
        d.f = [weight](const VectorXd &x) {
            return weight * (3.0 * x(0) + 0.5e10 * x(0) * x(0) + 0.5 * x(1) * x(1));
        };
        d.grad = [weight](const VectorXd &x) {
            return VectorXd(weight * vec2(3.0 + 1e10 * x(0), x(1)));
        };
        d.hess = [weight](const VectorXd &x, double of, const VectorXd &) {
            MatrixXd H = weight * of * MatrixXd::Identity(2, 2);
            H(0, 0) = x(0) < 0.0 ? kInf : weight * of * 1e10;
            return H;
        };
        Problem problem(make(d));
        SqpOptions o;
        o.project_start_point = false;
        o.row_scaling = scaled;
        SqpSolver solver(o);
        std::vector<VectorXd> event_x;
        std::vector<double> event_f;
        solver.set_iteration_callback(
            [&](const hven::IterationEvent &e) {
                event_x.push_back(e.x);
                event_f.push_back(e.f);
                return hven::CallbackAction::kStop;
            },
            hven::kDefaultIterationPayload);
        const SqpResult r = solver.solve(problem, d.x0);
        ASSERT_EQ(r.status, SolveStatus::kInterrupted) << r.message;
        ASSERT_EQ(r.counters.diagnostics.nonfinite_box_projections, 1) << "premise";
        ASSERT_EQ(r.x, vec2(0.0, 0.5)) << "premise: the moved point";
        const VectorXd grad_lag = d.grad(r.x) + d.jac(r.x).transpose() * r.lambda;
        EXPECT_NEAR(r.z(0), grad_lag(0), 1e-12 * weight) << "z of another point";
        EXPECT_NEAR(r.warm_start.z()(0), grad_lag(0), 1e-12 * weight);
        EXPECT_NEAR(hven::detail::SqpWarmAccess::state(r.sqp_warm_start).z(0), grad_lag(0),
                    1e-12 * weight);
        EXPECT_EQ(r.f, d.f(r.x)) << "f of another point";
        ASSERT_EQ(event_x.size(), 1u);
        EXPECT_EQ(event_x[0], r.x);
        EXPECT_DOUBLE_EQ(event_f[0], r.f);
        expect_consistent(d, r);
    }
}

// The same where a stop is asked for while the subproblem at the moved point is built: the row that
// is written then, and the result, are the moved point's.
TEST(SqpEvaluationErrors, AStopDuringTheSubproblemAtAMovedPointReportsTheMovedPoint) {
    Def d = start_below_a_bound(1.0);
    d.f = [](const VectorXd &x) { return 3.0 * x(0) + std::min(0.0, 1e16 * x(0)) + 0.5 * x(1); };
    d.grad = [](const VectorXd &) { return vec2(3.0, 0.5); };
    ASSERT_LT(d.f(d.x0), -0.7) << "premise: the values differ by an amount of order one";
    hven::StopSource source;
    auto nlp = make(d);
    nlp->fault = [&](Kind k, const VectorXd &x, std::size_t) {
        if (k == Kind::kHess && x == vec2(0.0, 0.5)) {
            source.request_stop();
        }
        return false;
    };
    Problem problem(nlp);
    SqpOptions o;
    o.project_start_point = false;
    o.column_scaling = hven::SqpColumnScaling::kOff;
    o.common.return_best = hven::ReturnBest::kNever; // the point before the move has the lower f
    const SqpResult r =
        SqpSolver(o).solve(problem, d.x0, hven::SolveBudget{.stop = source.token()});
    ASSERT_EQ(r.status, SolveStatus::kInterrupted) << r.message;
    ASSERT_EQ(r.stop_reason, StopReason::kStopRequested);
    ASSERT_EQ(r.x, vec2(0.0, 0.5)) << "premise: the moved point";
    EXPECT_EQ(r.counters.qp_minor_iters, 0) << "premise: no subproblem was solved";
    EXPECT_EQ(r.f, d.f(r.x));
    ASSERT_FALSE(r.history.empty());
    ASSERT_TRUE(r.history.back().f.has_value());
    EXPECT_EQ(*r.history.back().f, d.f(r.x));
    expect_consistent(d, r);
}

// The row 0.9 + min(0, 9e15 x0) <= 0 holds before the move and is violated by 0.9 after it. The
// Hessian is finite nowhere, so the first-order test at least-squares multipliers is asked, and
// they make the moved point stationary.
TEST(SqpEvaluationErrors, AMoveOntoTheBoundsIsNotJudgedByTheFeasibilityBeforeIt) {
    for (const bool scaled : {false, true}) {
        SCOPED_TRACE(scaled ? "rows" : "unscaled");
        const double weight = scaled ? 1e3 : 1.0;
        Def d;
        d.label = "violated_on_the_bound";
        d.x0 = vec2(-1e-16, 0.0);
        d.xl = vec2(0.0, -kInf);
        d.xu = vec2(kInf, kInf);
        d.gl = vec2(-kInf, 0.0);
        d.gu = vec2(0.0, 0.0);
        d.f = [weight](const VectorXd &x) { return weight * (3.0 * x(0) + x(1)); };
        d.grad = [weight](const VectorXd &) { return vec2(3.0 * weight, weight); };
        d.g = [](const VectorXd &x) { return vec2(0.9 + std::min(0.0, 9e15 * x(0)), x(1)); };
        d.jac = [](const VectorXd &) {
            MatrixXd J = MatrixXd::Zero(2, 2);
            J(1, 1) = 1.0;
            return J;
        };
        d.hess = [](const VectorXd &, double, const VectorXd &) {
            return MatrixXd(MatrixXd::Constant(2, 2, kInf));
        };
        ASSERT_NEAR(d.g(d.x0)(0), 0.0, 1e-12) << "premise: feasible before the move";
        SqpOptions o;
        o.project_start_point = false;
        o.row_scaling = scaled;
        const Outcome t = run(make(d), o);
        ASSERT_FALSE(t.threw_evaluation);
        ASSERT_EQ(t.r.counters.diagnostics.nonfinite_box_projections, 1) << "premise";
        ASSERT_EQ(t.r.x, vec2(0.0, 0.0)) << "premise: the moved point";
        EXPECT_EQ(t.r.status, SolveStatus::kNumericalError) << t.r.message;
        EXPECT_NEAR(t.r.feasibility, 0.9, 1e-12);
        expect_consistent(d, t.r);
        // With the row out of the way the same multipliers do end the solve.
        Def sound = d;
        sound.gu = vec2(1.0, 0.0);
        const Outcome s = run(make(sound), o);
        EXPECT_EQ(s.r.status, SolveStatus::kOptimal) << s.r.message;
        EXPECT_EQ(s.r.counters.diagnostics.hessian_free_certifications, 1) << "premise";
    }
}

// The gradient's second entry is 1e-5 before the move and 1 after it. The subproblem at the moved
// point meets its iteration cap with a step as long as the radius, which cannot shrink: the solve
// ends in that same iteration.
TEST(SqpEvaluationErrors, AMoveOntoTheBoundsIsNotLabelledByTheStationarityBeforeIt) {
    Def d;
    d.label = "not_stationary_on_the_bound";
    d.x0 = VectorXd::Zero(4);
    d.x0(0) = -1e-16;
    d.x0(1) = 1.0;
    d.xl = VectorXd::Constant(4, -kInf);
    d.xl(0) = 0.0;
    d.xu = VectorXd::Constant(4, kInf);
    d.xu(2) = d.xu(3) = 1e-3;
    d.gl = VectorXd::Constant(1, -kInf);
    d.gu = VectorXd::Constant(1, 100.0);
    const auto step = [](const VectorXd &x) { return std::max(-1.0 + 1e-5, 1e16 * x(0)); };
    const auto cut = [step](const VectorXd &x) { return x(0) < 0.0 ? step(x) : 0.0; };
    d.f = [cut](const VectorXd &x) {
        return 3.0 * x(0) + 0.5 * x(1) * x(1) + cut(x) * x(1) - 1e-5 * (x(2) + x(3));
    };
    d.grad = [cut](const VectorXd &x) {
        VectorXd out(4);
        out << 3.0, x(1) + cut(x), -1e-5, -1e-5;
        return out;
    };
    d.g = [](const VectorXd &x) { return VectorXd::Constant(1, x.sum()); };
    d.jac = [](const VectorXd &) { return MatrixXd(MatrixXd::Ones(1, 4)); };
    d.hess = [](const VectorXd &x, double of, const VectorXd &) {
        MatrixXd H = MatrixXd::Zero(4, 4);
        H(0, 0) = x(0) < 0.0 ? kInf : of;
        H(1, 1) = of;
        H(2, 2) = H(3, 3) = 1e-6 * of;
        return H;
    };
    SqpOptions o;
    o.project_start_point = false;
    o.column_scaling = hven::SqpColumnScaling::kOff;
    o.qp.max_iterations = 3;
    o.advanced.qp_failure_step = false; // the failed subproblem's step is not tried
    o.trust_region_initial = o.trust_region_min = 1e-3;
    // PREMISE: the point before the move is acceptable and not optimal.
    ASSERT_NEAR(d.grad(d.x0)(1), 1e-5, 1e-12);
    ASSERT_GT(o.termination.acceptable_stationarity_tol, 1e-5);
    const Outcome t = run(make(d), o);
    ASSERT_EQ(t.r.counters.diagnostics.nonfinite_box_projections, 1) << "premise";
    ASSERT_EQ(t.r.x(0), 0.0) << "premise: the moved point";
    ASSERT_EQ(t.r.x(1), 1.0) << "premise: no step was taken";
    ASSERT_EQ(t.r.counters.major_iters, 1) << "premise: the iteration that moved the point";
    EXPECT_EQ(t.r.status, SolveStatus::kStalled) << t.r.message;
    EXPECT_EQ(t.r.stop_reason, StopReason::kSubproblemIterationLimit) << t.r.message;
    EXPECT_NEAR(t.r.stationarity, 1.0, 1e-9);
    expect_consistent(d, t.r);
}

// Every value is finite at the moved point and the Lagrangian gradient's sum is not.
TEST(SqpEvaluationErrors, AnOverflowAtAPointMovedOntoItsBoundsIsNoPriceOfZero) {
    Def d = start_below_a_bound(1.0);
    d.grad = [](const VectorXd &x) { return x(0) < 0.0 ? vec2(3.0, 0.5) : vec2(1.2e308, 0.5); };
    d.jac = [](const VectorXd &x) {
        return MatrixXd(vec2(x(0) < 0.0 ? 1.0 : 1.2e308, 1.0).transpose());
    };
    SqpOptions o;
    o.project_start_point = false;
    o.column_scaling = hven::SqpColumnScaling::kOff;
    Problem problem(make(d));
    SqpSolver solver(o);
    hven::WarmStart seed =
        hven::WarmStart::seed(problem, d.x0, VectorXd::Ones(1), VectorXd::Zero(2));
    const SqpResult r = solver.solve(problem, d.x0, seed);
    ASSERT_EQ(r.counters.diagnostics.nonfinite_box_projections, 1) << r.message;
    ASSERT_EQ(r.x, vec2(0.0, 0.5)) << "premise: the moved point";
    EXPECT_EQ(r.status, SolveStatus::kNumericalError) << r.message;
    EXPECT_NE(r.message.find("Lagrangian gradient"), std::string::npos) << r.message;
    EXPECT_EQ(r.counters.qp_minor_iters, 0) << "no subproblem was solved there";
    EXPECT_TRUE((r.lambda.array() == 0.0).all()) << "cleared with z";
    EXPECT_TRUE((r.z.array() == 0.0).all());
    expect_unmeasured(r);
}

// --- What evaluation_errors counts ---------------------------------------------------------------

// Rejections are counted, not calls: a radius that does not cut the step leads back to the same
// point, whose one failed Jacobian is kept and rejects it again.
TEST(SqpEvaluationErrors, AKeptFailureCountsOncePerRejection) {
    Def d;
    d.label = "quadratic";
    const VectorXd c = vec2(0.03, 0.02);
    d.x0 = vec2(0.0, 0.0);
    d.xl = vec2(-kInf, -kInf);
    d.xu = vec2(kInf, kInf);
    d.gl = VectorXd::Constant(1, -kInf);
    d.gu = VectorXd::Constant(1, 10.0);
    d.f = [c](const VectorXd &x) { return 0.5 * (x - c).squaredNorm(); };
    d.grad = [c](const VectorXd &x) { return VectorXd(x - c); };
    d.g = [](const VectorXd &x) { return VectorXd::Constant(1, x.sum()); };
    d.jac = [](const VectorXd &) { return MatrixXd(MatrixXd::Ones(1, 2)); };
    d.hess = [](const VectorXd &, double of, const VectorXd &) {
        return MatrixXd(of * MatrixXd::Identity(2, 2));
    };
    SqpOptions o;
    o.hessian_mode = hven::SqpHessianMode::kLbfgsDamped;
    auto nlp = make(d, Mode::kNaN);
    bool fired = false;
    nlp->fault = [&](Kind k, const VectorXd &x, std::size_t) {
        const bool fire = !fired && k == Kind::kJac && x != d.x0;
        fired = fired || fire;
        return fire;
    };
    const Outcome t = run(nlp, o);
    EXPECT_EQ(t.r.status, SolveStatus::kOptimal) << t.r.message;
    EXPECT_EQ(nlp->failed(), 1);
    EXPECT_GT(t.r.evaluation_errors.count, 1);
    EXPECT_EQ(t.r.evaluation_errors.count, t.r.counters.nonfinite_step_rollbacks);
}

// A rejected trial is one rejection, however often its derivatives are read: under
// advanced.lbfgs_update_on_reject they are read for the quasi-Newton pair, and once more where the
// same trial is then offered to restoration as its start.
TEST(SqpEvaluationErrors, ARejectedTrialWhoseDerivativesAreReadTwiceIsCountedOnce) {
    const Def d = rejected_at_the_floor(1.0, 1.0);
    SqpOptions o;
    o.hessian_mode = hven::SqpHessianMode::kLbfgsDamped;
    o.trust_region_min = o.trust_region_initial;
    o.advanced.second_order_correction = false;
    o.advanced.lbfgs_update_on_reject = true;
    const auto at_trial = [](const VectorXd &x) { return near(x, vec2(1.0, 0.0), 1e-2); };
    for (const Mode mode : {Mode::kThrow, Mode::kNaN}) {
        for (const std::vector<Index> &reads :
             {std::vector<Index>{1}, std::vector<Index>{2}, std::vector<Index>{1, 2}}) {
            SCOPED_TRACE(std::string(mode == Mode::kThrow ? "throw" : "nan") + ", first read " +
                         std::to_string(reads.front()) + " of " + std::to_string(reads.size()));
            auto nlp = make(d, mode);
            Index read = 0;
            nlp->fault = [&](Kind k, const VectorXd &x, std::size_t) {
                return k == Kind::kGrad && at_trial(x) &&
                       std::find(reads.begin(), reads.end(), ++read) != reads.end();
            };
            const Outcome t = run(nlp, o);
            ASSERT_FALSE(t.threw_evaluation);
            ASSERT_EQ(nlp->failed(), static_cast<Index>(reads.size()));
            // PREMISE: the two reads belong to one rejection -- no trial value between them.
            std::vector<std::size_t> at;
            for (const std::size_t i : nlp->indices(Kind::kGrad)) {
                if (at_trial(nlp->log[i].x)) {
                    at.push_back(i);
                }
            }
            ASSERT_GE(at.size(), 2u);
            ASSERT_EQ(nlp->log[at[0]].x, nlp->log[at[1]].x);
            for (std::size_t i = at[0]; i < at[1]; ++i) {
                ASSERT_NE(nlp->log[i].kind, Kind::kF) << "premise: read twice in one rejection";
            }
            EXPECT_EQ(t.r.evaluation_errors.count, 1) << t.r.evaluation_errors.last_message;
        }
    }
}

} // namespace

// evals_full + evals_values against the model's own count of the points it was asked at.
namespace counted {

// min Rosenbrock  s.t.  x0^2 + x1^2 = 2. With `maratos` instead
// min 2 (x0^2 + x1^2 - 1) - x0  s.t.  x0^2 + x1^2 = 1, whose steps need corrections.
struct Circle : hven::detail::NlpModel {
    mutable Index points = 0; // constraint values asked for
    mutable Index grads = 0;  // gradients asked for
    mutable Index jacs = 0;   // Jacobians asked for
    // Where they were asked for, in order.
    mutable std::vector<hven::Vec> point_at, jac_at;
    // What was returned: the objective with its point, and the constraint at each of point_at.
    mutable std::vector<std::pair<hven::Vec, double>> f_out;
    mutable std::vector<double> ce_out;
    Index throw_at_point = -1;
    Index throw_at_jac = -1;
    bool maratos = false;
    hven::Vec lo = hven::Vec::Constant(2, -10.0), up = hven::Vec::Constant(2, 10.0);
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const hven::Vec &x) const override {
        const double a = x(1) - x(0) * x(0);
        f_out.emplace_back(x, maratos ? 2.0 * (x.squaredNorm() - 1.0) - x(0)
                                      : 100.0 * a * a + (1.0 - x(0)) * (1.0 - x(0)));
        return f_out.back().second;
    }
    hven::Vec eval_grad(const hven::Vec &x) const override {
        ++grads;
        if (maratos) {
            return hven::Vec{{4.0 * x(0) - 1.0, 4.0 * x(1)}};
        }
        const double a = x(1) - x(0) * x(0);
        return hven::Vec{{-400.0 * a * x(0) - 2.0 * (1.0 - x(0)), 200.0 * a}};
    }
    hven::Vec eval_ce(const hven::Vec &x) const override {
        point_at.push_back(x);
        if (points++ == throw_at_point) {
            throw std::runtime_error("model");
        }
        ce_out.push_back(x.squaredNorm() - (maratos ? 1.0 : 2.0));
        return hven::Vec::Constant(1, ce_out.back());
    }
    hven::Vec eval_ci(const hven::Vec &) const override { return hven::Vec(0); }
    hven::SpMatRM eval_hess(const hven::Vec &x, double s, const hven::Vec &le,
                            const hven::Vec &) const override {
        hven::SpMatRM h(2, 2);
        if (maratos) {
            h.insert(0, 0) = 4.0 * s + 2.0 * le(0);
            h.insert(1, 1) = 4.0 * s + 2.0 * le(0);
            h.makeCompressed();
            return h;
        }
        h.insert(0, 0) = s * (1200.0 * x(0) * x(0) - 400.0 * x(1) + 2.0) + 2.0 * le(0);
        h.insert(0, 1) = s * -400.0 * x(0);
        h.insert(1, 1) = s * 200.0 + 2.0 * le(0);
        h.makeCompressed();
        return h;
    }
    hven::SpMatRM eval_jac_e(const hven::Vec &x) const override {
        jac_at.push_back(x);
        if (jacs++ == throw_at_jac) {
            throw std::runtime_error("model");
        }
        hven::SpMatRM j(1, 2);
        j.insert(0, 0) = 2.0 * x(0);
        j.insert(0, 1) = 2.0 * x(1);
        j.makeCompressed();
        return j;
    }
    hven::SpMatRM eval_jac_i(const hven::Vec &) const override { return hven::SpMatRM(0, 2); }
    const hven::Vec &lower() const override { return lo; }
    const hven::Vec &upper() const override { return up; }
    hven::Vec start_point() const override {
        return maratos ? hven::Vec{{std::cos(0.1), std::sin(0.1)}} : hven::Vec{{0.1, 0.0}};
    }
};

// x0 = 1 and x0 = 1.001: the start is the stationary point of the problem with one row left out.
struct TwoRows : Circle {
    Index me() const override { return 2; }
    double eval_f(const hven::Vec &x) const override { return x.squaredNorm() - 2.001 * x(0); }
    hven::Vec eval_grad(const hven::Vec &x) const override {
        return hven::Vec{{2.0 * x(0) - 2.001, 2.0 * x(1)}};
    }
    hven::Vec eval_ce(const hven::Vec &x) const override {
        ++points;
        return hven::Vec{{x(0) - 1.0, x(0) - 1.001}};
    }
    hven::SpMatRM eval_hess(const hven::Vec &, double s, const hven::Vec &,
                            const hven::Vec &) const override {
        hven::SpMatRM h(2, 2);
        h.insert(0, 0) = 2.0 * s;
        h.insert(1, 1) = 2.0 * s;
        h.makeCompressed();
        return h;
    }
    hven::SpMatRM eval_jac_e(const hven::Vec &) const override {
        hven::SpMatRM j(2, 2);
        j.insert(0, 0) = 1.0;
        j.insert(1, 0) = 1.0;
        j.makeCompressed();
        return j;
    }
    hven::Vec start_point() const override { return hven::Vec{{1.0005, 0.0}}; }
};

struct ThrowingSink : hven::TraceSink {
    Index at = 0;
    Index seen = 0;
    void on_iter(const hven::IterTraceEvent &) override {
        if (seen++ == at) {
            throw std::runtime_error("sink");
        }
    }
};

Index counted_points(const hven::SqpCounters &c) {
    return c.evals_full + c.diagnostics.evals_values;
}

// A query with a gradient is a full one, every other is one of values, and so is each Jacobian of
// the column rule. The solver also reads the Jacobian once for its pattern, on the scaled model
// too.
void expect_counted(const hven::SqpCounters &c, const Circle &model, Index beside_values = 0) {
    EXPECT_EQ(c.evals_full, model.grads);
    EXPECT_EQ(c.diagnostics.evals_values, model.points - model.grads + beside_values);
}

// The queries that a clean run makes at the corrected trial points that it accepts, by their
// number: of values, and of derivatives. Such a point is an iterate, the one with the objective and
// violation that a row records for its correction; the queries are those at exactly that x.
struct CorrectedQueries {
    std::set<Index> values, derivatives;
};

CorrectedQueries corrected_queries(const SqpOptions &opts, bool maratos) {
    Circle model;
    model.maratos = maratos;
    SqpSolver s(opts);
    std::vector<hven::Vec> iterates;
    s.set_iteration_callback([&](const hven::IterationEvent &e) {
        iterates.emplace_back(e.x);
        return hven::CallbackAction::kContinue;
    });
    const auto r = s.solve(hven::detail::problem_ref(model), model.start_point());
    CorrectedQueries out;
    for (const auto &row : r.history) {
        const auto &sqp = row.diagnostics.sqp;
        if (!sqp || !sqp->soc_f || !sqp->soc_h) {
            continue;
        }
        for (const hven::Vec &x : iterates) {
            // By what the model returned to the solver: a second evaluation may round otherwise.
            bool f_is = false;
            bool h_is = false;
            for (const auto &[at, f] : model.f_out) {
                f_is = f_is || (at == x && f == *sqp->soc_f);
            }
            for (std::size_t k = 0; k < model.ce_out.size(); ++k) {
                h_is = h_is || (model.point_at[k] == x && std::abs(model.ce_out[k]) == *sqp->soc_h);
            }
            if (!f_is || !h_is) {
                continue;
            }
            for (std::size_t k = 0; k < model.point_at.size(); ++k) {
                if (model.point_at[k] == x) {
                    out.values.insert(static_cast<Index>(k));
                }
            }
            for (std::size_t k = 0; k < model.jac_at.size(); ++k) {
                if (model.jac_at[k] == x) {
                    out.derivatives.insert(static_cast<Index>(k));
                }
            }
        }
    }
    return out;
}

} // namespace counted

TEST(SqpEvaluationCounts, AStopAtTheRowOfAnAcceptedStepCountsItsTrial) {
    using hven::CallbackAction;
    using hven::StepVerdict;
    enum class End { kStop, kCallbackThrows, kSinkThrows };
    for (const auto columns : {hven::SqpColumnScaling::kOff, hven::SqpColumnScaling::kAlways}) {
        SCOPED_TRACE(static_cast<int>(columns));
        SqpOptions opts;
        opts.column_scaling = columns;
        opts.common.max_iterations = 100;
        opts.row_scaling = false; // it reads Jacobians alone and counts them as full
        for (const End end : {End::kStop, End::kCallbackThrows, End::kSinkThrows}) {
            SCOPED_TRACE(static_cast<int>(end));
            int ends = 0;
            int at_accepted_steps = 0;
            for (Index row = 0; row < 40; ++row) {
                SCOPED_TRACE(row);
                const counted::Circle model;
                counted::ThrowingSink sink;
                sink.at = row;
                bool fired = false;
                SqpSolver s(opts);
                if (end == End::kSinkThrows) {
                    s.attach_trace(&sink);
                } else {
                    s.set_iteration_callback([&](const hven::IterationEvent &e) {
                        if (e.iteration < row) {
                            return CallbackAction::kContinue;
                        }
                        const auto verdict = e.sqp ? e.sqp->verdict : std::nullopt;
                        at_accepted_steps += !fired && verdict &&
                                             (*verdict == StepVerdict::kAcceptObjectiveStep ||
                                              *verdict == StepVerdict::kAcceptFeasibilityStep);
                        fired = true;
                        if (end == End::kCallbackThrows) {
                            throw std::runtime_error("callback");
                        }
                        return CallbackAction::kStop;
                    });
                }
                hven::SqpCounters c;
                bool threw = false;
                try {
                    const auto r = s.solve(hven::detail::problem_ref(model), model.start_point());
                    c = r.counters;
                    // On the row of a converged point the verdict outranks the stop.
                    if (fired && r.status != SolveStatus::kOptimal) {
                        EXPECT_EQ(r.status, SolveStatus::kInterrupted) << r.message;
                    }
                } catch (const std::runtime_error &) {
                    threw = true;
                    c = s.last_result().counters;
                }
                if (end == End::kSinkThrows) {
                    fired = sink.seen > sink.at;
                }
                EXPECT_EQ(threw, fired && end != End::kStop);
                ends += fired;
                const bool scaled = columns != hven::SqpColumnScaling::kOff;
                ASSERT_EQ(model.jacs - model.grads, scaled ? 4 : 1)
                    << "premise: two patterns and two Jacobians of the column rule, or one pattern";
                counted::expect_counted(c, model, scaled ? 2 : 0);
            }
            EXPECT_GT(ends, 0) << "premise";
            if (end != End::kSinkThrows) {
                EXPECT_GT(at_accepted_steps, 0) << "premise";
            }
        }
    }
}

// The model throws out of one query after the first: of its values, or of its derivatives at a
// point whose values were taken. The query was asked, so it is counted.
TEST(SqpEvaluationCounts, AnExceptionOutOfTheModelAtATrialCountsTheQuery) {
    SqpOptions plain;
    plain.column_scaling = hven::SqpColumnScaling::kOff;
    plain.row_scaling = false;
    plain.common.max_iterations = 100;
    SqpOptions pairs = plain; // derivatives are read at rejected trials too
    pairs.hessian_mode = hven::SqpHessianMode::kLbfgsDamped;
    pairs.advanced.lbfgs_update_on_reject = true;
    Index corrections = 0;
    Index rejections = 0;
    // Exceptions thrown at a corrected trial point: out of its values, and out of its derivatives.
    Index in_correction[2] = {0, 0};
    for (const auto &[opts, maratos] :
         {std::pair{plain, false}, std::pair{pairs, false}, std::pair{plain, true}}) {
        SCOPED_TRACE(static_cast<int>(opts.hessian_mode) + 10 * maratos);
        const counted::CorrectedQueries corrected = counted::corrected_queries(opts, maratos);
        for (const bool derivatives : {false, true}) {
            SCOPED_TRACE(derivatives);
            int ends = 0;
            // After the start's own: its values, and the Jacobians of the pattern and of the start.
            for (Index k = derivatives ? 2 : 1; k < 200; ++k) {
                SCOPED_TRACE(k);
                counted::Circle model;
                model.maratos = maratos;
                (derivatives ? model.throw_at_jac : model.throw_at_point) = k;
                SqpSolver s(opts);
                try {
                    const auto r = s.solve(hven::detail::problem_ref(model), model.start_point());
                    corrections += r.counters.soc_steps;
                    rejections += r.counters.rejected_steps;
                    break;
                } catch (const std::runtime_error &) {
                    ++ends;
                    in_correction[derivatives] +=
                        (derivatives ? corrected.derivatives : corrected.values).count(k);
                    const hven::SqpCounters c = s.last_result().counters;
                    // Derivatives read at a rejected trial ask for no values of their own.
                    const Index pairs = opts.advanced.lbfgs_update_on_reject ? c.rejected_steps : 0;
                    counted::expect_counted(c, model, pairs);
                }
            }
            EXPECT_GT(ends, 0) << "premise";
        }
    }
    EXPECT_GT(corrections, 0) << "premise";
    EXPECT_GT(in_correction[0], 0) << "premise";
    EXPECT_GT(in_correction[1], 0) << "premise";
    EXPECT_GT(rejections, 0) << "premise";
}

TEST(SqpEvaluationCounts, AZeroStepThatHandsRowsBackCountsItsTrial) {
    SqpOptions opts;
    opts.column_scaling = hven::SqpColumnScaling::kOff;
    opts.qp.feasibility_tol = 1e-7; // the start is stationary only to rounding of the numbers
    for (const Index cap : {Index{1}, Index{100}}) {
        SCOPED_TRACE(cap);
        opts.common.max_iterations = cap;
        const counted::TwoRows model;
        SqpSolver s(opts);
        const auto r = s.solve(hven::detail::problem_ref(model), model.start_point());
        ASSERT_TRUE(r.equality_basis.handed_off) << "premise";
        EXPECT_EQ(counted::counted_points(r.counters), model.points) << r.message;
    }
}
