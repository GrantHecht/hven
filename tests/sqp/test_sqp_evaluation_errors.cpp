// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// A model that cannot be evaluated somewhere (core/errors.h), on the SQP engine, through the
// public handle: past the start point and the reading of the sparsity pattern, an EvaluationError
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
#include <stdexcept>
#include <string>
#include <vector>

#include <Eigen/Core>
#include <Eigen/SparseCore>
#include <gtest/gtest.h>

#include <hven/core/errors.h>
#include <hven/detail/model/nlp_model.h>
#include <hven/detail/model/nlp_problem_model.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/model/nlp.h>
#include <hven/model/problem.h>
#include <hven/sqp/sqp_solver.h>
#include <hven/sqp/sqp_solver_types.h>

namespace {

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
};

Outcome run(const std::shared_ptr<RecordingNlp> &nlp, const SqpOptions &o) {
    Outcome out;
    Problem problem(nlp);
    SqpSolver solver(o);
    try {
        out.r = solver.solve(problem, nlp->d.x0);
    } catch (const EvaluationError &) {
        out.threw_evaluation = true;
    } catch (const std::runtime_error &) {
        out.threw_foreign = true;
    }
    out.last = solver.last_result();
    return out;
}

std::shared_ptr<RecordingNlp> make(const Def &d, Mode mode = Mode::kThrow) {
    auto nlp = std::make_shared<RecordingNlp>(d);
    nlp->mode = mode;
    return nlp;
}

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
        EXPECT_NEAR(r.f, f, 1e-10 * std::max(1.0, std::abs(f)));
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
    // An honest verdict: neither claim the problem rules out.
    if (d.feasible) {
        EXPECT_NE(r.status, SolveStatus::kInfeasible) << r.message;
    } else {
        EXPECT_NE(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_NE(r.status, SolveStatus::kAcceptable) << r.message;
    }
    if (r.status == SolveStatus::kOptimal) {
        EXPECT_FALSE(std::isnan(r.stationarity)) << r.message;
        EXPECT_FALSE(std::isnan(r.feasibility)) << r.message;
    }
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

// A model that throws around the point restoration starts from. The sparsity probe of the phase
// is the first call that meets it; the solve must end as it does when the model returns NaN there.
TEST_P(PhaseStart, AModelThatThrowsThereEndsTheSolveAsANaNThereDoes) {
    const Def d = circle_and_line();
    const std::optional<VectorXd> start = restoration_start(d, SqpOptions{});
    ASSERT_TRUE(start.has_value()) << "premise: the clean solve enters restoration";
    ASSERT_GT((*start - d.x0).norm(), 1e-2) << "premise: away from the caller's start point";
    ASSERT_GT(start->norm(), 1e-2) << "premise: away from the origin, where the pattern is read";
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

// Under the quasi-Newton mode the phase reads the Hessian for its pattern only, so a Hessian that
// throws there changes nothing.
TEST(SqpEvaluationErrors, AHessianReadOnlyForItsPatternCannotFailThePhase) {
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
    ASSERT_GT(nlp->failed(), 0);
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

// --- Reading the sparsity pattern ----------------------------------------------------------------

// Documented at model/nlp.h: before the first iteration both derivatives are evaluated at the
// origin projected onto the bounds, and an EvaluationError there propagates.
TEST(SqpEvaluationErrors, AThrowWhereThePatternIsReadPropagates) {
    for (const Kind kind : {Kind::kJac, Kind::kHess}) {
        SCOPED_TRACE(name(kind));
        auto nlp = make(circle_and_line());
        nlp->fault = [&](Kind k, const VectorXd &x, std::size_t) {
            return k == kind && x.norm() <= 1e-4;
        };
        const Outcome t = run(nlp, SqpOptions{});
        EXPECT_TRUE(t.threw_evaluation);
        EXPECT_EQ(nlp->log.size(), kind == Kind::kHess ? 1u : 2u) << "the first calls of the solve";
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
        EXPECT_TRUE(std::isnan(t.r.stationarity));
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

void expect_unmeasured(const SqpResult &r) {
    EXPECT_TRUE(std::isnan(r.stationarity));
    EXPECT_TRUE(std::isnan(r.feasibility));
    EXPECT_TRUE(std::isnan(r.complementarity));
    EXPECT_TRUE(std::isnan(r.convergence.kkt_residual));
}

// The answer of `r` is the sound one, in the caller's units.
void expect_same_answer(const SqpResult &r, const SqpResult &sound) {
    EXPECT_EQ(r.x, sound.x);
    EXPECT_EQ(r.f, sound.f);
    EXPECT_EQ(r.lambda, sound.lambda);
    ASSERT_EQ(r.z.size(), sound.z.size());
    for (Index i = 0; i < r.z.size(); ++i) {
        EXPECT_NEAR(r.z(i), sound.z(i), 1e-9 * std::abs(sound.z(i)) + 1e-10);
    }
    EXPECT_EQ(r.iterations, sound.iterations);
    EXPECT_EQ(r.counters.factorizations, sound.counters.factorizations);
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
                        expect_unmeasured(t.r);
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
    for (FinalCase &c : final_cases()) {
        SCOPED_TRACE(c.label);
        c.options.common.max_iterations = 1;
        auto clean_nlp = make(c.def);
        const Outcome clean = run(clean_nlp, c.options);
        ASSERT_EQ(clean.r.status, SolveStatus::kIterationLimit) << clean.r.message;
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
            expect_unmeasured(t.r);
        }
    }
}

// So does a stop the user asked for.
TEST(SqpEvaluationErrors, AFailedFinalMeasurementLeavesAStopAStop) {
    for (const FinalCase &c : final_cases()) {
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
        expect_unmeasured(r);
    }
}

// A failure exit inside the acceptable tolerances is labelled kAcceptable, which on a scaled solve
// takes one read of the point more. Where that read fails there is no label and the exit keeps its
// status; where the measurement after it fails, the label does not outlive it.
TEST(SqpEvaluationErrors, AFailureAroundTheAcceptableLabelNeverLeavesTheLabel) {
    std::vector<FinalCase> cases = final_cases();
    for (FinalCase &c : cases) {
        const bool columns = c.label != "rows";
        c.def = rejected_at_the_floor(columns ? 1e-9 : 1.0, 1e4);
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
            EXPECT_FALSE(clean.r.best_iterate.has_value()) << "a success reports none";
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
                if (columns) {
                    expect_unmeasured(t.r);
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
                EXPECT_EQ(u.r.stop_reason, StopReason::kNonFiniteIterate) << u.r.message;
                EXPECT_EQ(u.r.evaluation_errors.count, 1);
                EXPECT_EQ(u.r.best_iterate.has_value(), best != hven::ReturnBest::kNever);
                expect_same_answer(u.r, clean.r);
                expect_unmeasured(u.r);
            }
        }
    }
}

// a^2 + u^2 + 1 == 0 with a = x0 and u = s x1; the objective is weight * (a + u).
Def badly_scaled_infeasible(double s, double weight) {
    Def d = shifted_circle();
    d.label = "badly_scaled_infeasible";
    d.x0 = vec2(1.0, 0.5 / s);
    d.f = [s, weight](const VectorXd &x) { return weight * (x(0) + s * x(1)); };
    d.grad = [s, weight](const VectorXd &) { return vec2(weight, weight * s); };
    d.g = [s](const VectorXd &x) {
        return VectorXd::Constant(1, x(0) * x(0) + s * x(1) * (s * x(1)) + 1.0);
    };
    d.jac = [s](const VectorXd &x) {
        return MatrixXd(vec2(2.0 * x(0), 2.0 * s * (s * x(1))).transpose());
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

SqpResult run_native(const std::shared_ptr<RecordingNlp> &nlp, const SqpOptions &o) {
    hven::detail::SqpSolverImpl solver(o);
    return solver.solve(NativeModel(nlp), nlp->d.x0);
}

// The calls that the last `measurements` measurements of the point made.
std::vector<std::size_t> final_calls(const RecordingNlp &nlp, Kind kind, std::size_t measurements) {
    const std::vector<std::size_t> at = nlp.indices(kind);
    return {at.end() - static_cast<std::ptrdiff_t>(measurements), at.end()};
}

// An infeasible verdict is about the constraints. It is withdrawn where they could not be measured.
TEST(SqpEvaluationErrors, AnInfeasibleVerdictDoesNotOutliveItsConstraints) {
    for (const FinalCase &c : infeasible_final_cases()) {
        auto clean_nlp = make(c.def);
        const SqpResult clean = run_native(clean_nlp, c.options);
        SCOPED_TRACE(c.label);
        ASSERT_EQ(clean.status, SolveStatus::kInfeasible);
        ASSERT_TRUE(clean.infeasibility_certified);
        ASSERT_EQ(clean.scaling.columns_active, c.label != "rows") << "premise";
        // A measurement reads the values and the Jacobian, then the objective, with which the
        // values are read again and not used.
        std::vector<std::size_t> reads = final_calls(*clean_nlp, Kind::kJac, c.measurements);
        const std::vector<std::size_t> g = final_calls(*clean_nlp, Kind::kG, 2 * c.measurements);
        for (std::size_t i = 0; i < g.size(); i += 2) {
            reads.push_back(g[i]);
        }
        const std::size_t first = std::min(reads.front(), g.front());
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
                expect_unmeasured(r);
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
                    EXPECT_TRUE(std::isnan(t.r.f));
                    EXPECT_TRUE(std::isnan(t.r.stationarity));
                    EXPECT_NEAR(t.r.feasibility, clean.r.feasibility, 1e-12);
                    EXPECT_NEAR(t.r.convergence.feasibility, clean.r.convergence.feasibility,
                                1e-12);
                    EXPECT_NEAR(t.r.complementarity, clean.r.complementarity, 1e-12);
                    for (std::size_t i = index + 1; i < nlp->log.size(); ++i) {
                        EXPECT_NE(nlp->log[i].kind, Kind::kF)
                            << "the point that had just failed was evaluated again";
                    }
                }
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
            expect_same_answer(again, clean.r);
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
    }
    return out;
}

// The calls whose EvaluationError may propagate: those that read the pattern, at the origin
// projected onto the bounds before the first objective call, and those at the caller's start point
// up to the end of its first full evaluation and, with exact second derivatives, its Hessian.
std::vector<bool> may_propagate(const RecordingNlp &clean, bool exact) {
    const std::vector<Call> &log = clean.log;
    const VectorXd &x0 = clean.d.x0;
    const VectorXd probe =
        VectorXd::Zero(x0.size()).cwiseMax(clean.d.xl).cwiseMin(clean.d.xu).eval();
    std::vector<bool> out(log.size(), false);
    std::size_t first_f = 0;
    while (first_f < log.size() && log[first_f].kind != Kind::kF) {
        out[first_f] = log[first_f].x == probe || log[first_f].x == x0;
        ++first_f;
    }
    if (exact) {
        std::size_t hess = first_f;
        while (hess < log.size() && !(log[hess].kind == Kind::kHess && log[hess].x == x0)) {
            ++hess;
        }
        for (std::size_t i = first_f; i <= hess && i < log.size(); ++i) {
            out[i] = log[i].x == x0;
        }
        return out;
    }
    std::vector<Kind> seen;
    for (std::size_t i = first_f; i < log.size() && log[i].x == x0; ++i) {
        if (std::find(seen.begin(), seen.end(), log[i].kind) != seen.end()) {
            break;
        }
        seen.push_back(log[i].kind);
        out[i] = true;
    }
    return out;
}

TEST(SqpEvaluationErrors, OneFailingCallAnywhereNeverEscapesAndNeverGivesAFalseAnswer) {
    for (const Def &d : {circle_and_line(), boxed_circle_and_line(), shifted_circle(),
                         resuming_ellipse(), badly_scaled()}) {
        for (const Config &c : configs()) {
            SCOPED_TRACE(d.label + ", " + c.label);
            auto clean_nlp = make(d);
            const Outcome clean = run(clean_nlp, c.options);
            ASSERT_FALSE(clean.threw_evaluation);
            expect_consistent(d, clean.r);
            if (d.label != "badly_scaled") {
                EXPECT_GT(clean.r.counters.restoration_entries, 0) << "premise";
            }
            const std::vector<bool> allowed =
                may_propagate(*clean_nlp, c.options.hessian_mode == hven::SqpHessianMode::kExact);
            const std::size_t calls = clean_nlp->log.size();
            for (std::size_t index = 0; index < calls; ++index) {
                const Kind kind = clean_nlp->log[index].kind;
                {
                    // Any other exception leaves the solve, whichever call it comes from.
                    SCOPED_TRACE("call " + std::to_string(index) + " of " + std::to_string(calls) +
                                 " (" + name(kind) + "), foreign");
                    auto nlp = make(d, Mode::kForeign);
                    nlp->fault = [&](Kind, const VectorXd &, std::size_t i) { return i == index; };
                    const Outcome t = run(nlp, c.options);
                    EXPECT_TRUE(t.threw_foreign);
                    EXPECT_EQ(t.last.status, SolveStatus::kInterrupted);
                    EXPECT_EQ(t.last.stop_reason, StopReason::kException);
                    EXPECT_EQ(nlp->log.size(), index + 1) << "the model was called on";
                }
                std::optional<SqpResult> thrown;
                for (const Mode mode : {Mode::kThrow, Mode::kNaN}) {
                    SCOPED_TRACE("call " + std::to_string(index) + " of " + std::to_string(calls) +
                                 " (" + name(kind) + "), " +
                                 (mode == Mode::kThrow ? "throw" : "nan"));
                    auto nlp = make(d, mode);
                    nlp->fault = [&](Kind, const VectorXd &, std::size_t i) { return i == index; };
                    const Outcome t = run(nlp, c.options);
                    ASSERT_EQ(nlp->failed(), 1);
                    if (t.threw_evaluation) {
                        EXPECT_TRUE(mode == Mode::kThrow && allowed[index])
                            << "an EvaluationError past the start point left solve()";
                        continue;
                    }
                    EXPECT_NE(t.r.status, SolveStatus::kInterrupted) << t.r.message;
                    expect_consistent(d, t.r);
                    if (!d.feasible && d.label != "shifted_circle") {
                        EXPECT_GT(t.r.x.norm(), 1e-2) << "the origin is no point of this solve";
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
                    }
                }
            }
        }
    }
}

// --- The multipliers of a restoration that ended where the model is not finite
// --------------------

// The exit returns the point restoration was asked for at, with its multipliers cleared: the bound
// prices too, which belong to the row multipliers that were discarded.
TEST(SqpEvaluationErrors, ANonFiniteRestorationClearsTheBoundPricesWithTheRowOnes) {
    Def d = shifted_circle();
    d.xl = vec2(1.0, -kInf); // the violation is least at (1, 0), on the bound
    for (const int scaling : {0, 1, 2}) {
        SCOPED_TRACE(scaling);
        SqpOptions o;
        o.row_scaling = scaling == 1;
        o.column_scaling =
            scaling == 2 ? hven::SqpColumnScaling::kAlways : hven::SqpColumnScaling::kOff;
        auto nlp = make(d, Mode::kNaN);
        nlp->fault = [](Kind k, const VectorXd &x, std::size_t) {
            return k == Kind::kF && near(x, vec2(1.0, 0.0), 0.05);
        };
        const Outcome t = run(nlp, o);
        ASSERT_EQ(t.r.stop_reason, StopReason::kRestorationNonFinite) << t.r.message;
        ASSERT_LE(t.r.x(0), 1.0 + 1e-9) << "premise: the bound is active";
        ASSERT_EQ(t.r.z.size(), 2);
        EXPECT_TRUE((t.r.lambda.array() == 0.0).all());
        EXPECT_TRUE((t.r.z.array() == 0.0).all()) << t.r.z.transpose();
        EXPECT_TRUE(std::isnan(t.r.stationarity)) << "no prices, no stationarity";
        EXPECT_TRUE(std::isnan(t.r.complementarity));
        EXPECT_TRUE(std::isfinite(t.r.feasibility)) << "the point itself was measured";
    }
}

// --- What evaluation_errors counts
// ----------------------------------------------------------------

// The point a restoration ends at is read once by the solve; a failure there is one count, thrown
// or not finite, however many of its quantities are not.
TEST(SqpEvaluationErrors, AFailureAtTheRestoredPointIsCountedOnce) {
    const Def d = shifted_circle();
    const auto solve = [&](Mode mode, std::vector<Kind> kinds, Index &failed) {
        auto nlp = make(d, mode);
        nlp->fault = [&, kinds](Kind k, const VectorXd &x, std::size_t) {
            return x.norm() < 0.05 && x.norm() > 0.0 &&
                   std::find(kinds.begin(), kinds.end(), k) != kinds.end();
        };
        const Outcome t = run(nlp, SqpOptions{});
        EXPECT_FALSE(t.threw_evaluation);
        failed = std::count_if(nlp->log.begin(), nlp->log.end(),
                               [&](const Call &c) { return c.failed && c.kind == kinds.front(); });
        EXPECT_GT(failed, 0);
        EXPECT_EQ(t.r.stop_reason, StopReason::kRestorationNonFinite) << t.r.message;
        return t.r;
    };
    Index failed = 0;
    const SqpResult nan_f = solve(Mode::kNaN, {Kind::kF}, failed);
    EXPECT_EQ(nan_f.evaluation_errors.count, failed);
    EXPECT_EQ(nan_f.evaluation_errors.last_message,
              "non-finite objective value at the restored point");
    const SqpResult thrown = solve(Mode::kThrow, {Kind::kF}, failed);
    EXPECT_EQ(thrown.evaluation_errors.count, failed);
    EXPECT_EQ(thrown.evaluation_errors.last_message, kModelWords);
    const SqpResult both = solve(Mode::kNaN, {Kind::kF, Kind::kGrad}, failed);
    EXPECT_EQ(both.evaluation_errors.count, failed);
    EXPECT_EQ(both.evaluation_errors.count, nan_f.evaluation_errors.count);
    const SqpResult gradient = solve(Mode::kNaN, {Kind::kGrad}, failed);
    EXPECT_EQ(gradient.evaluation_errors.count, failed);
    EXPECT_EQ(gradient.evaluation_errors.last_message,
              "non-finite objective gradient at the restored point");
}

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
