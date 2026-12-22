// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_sqp_box_trials.cpp -- THE TRIAL'S BOX (v0.2.2). Every point the SQP driver evaluates,
// commits and returns lies inside the variable bounds exactly, in every QP mode.
//
// Until 0.2.2 the driver formed the trial x + p from the subproblem's step unprojected, and the
// QP engines return a step off its box by their own tolerances; a variable moving a long way to a
// bound could land just outside it, be evaluated there and be returned there with status optimal.
// The driver now projects the step onto the box around x (detail::project_step_onto_box) and
// forms the trial from the projected step.
//
//   - BoxProjection.*: the helper's contract (clamp, rounding at huge scale, infinite bounds,
//     fixed variables, bit-identity when nothing is clamped).
//   - SqpBoxTrials.*: two NLPs under the default, quasi-Newton, SSN and interior-point QP modes,
//     behind an evaluation guard that records every point the model is asked to evaluate. The
//     first (the regression: 30 variables moving about 6e8 to bounds at 0, half of them ending
//     on the bound with a zero multiplier) returned x_27 = -5.87e-8 with status optimal at
//     0.2.1. The second adds sqrt(x_i)^5 on the variables that end on their bound, so its model
//     is NaN outside the box. Whether an engine's step crosses a bound here is its rounding's
//     doing (at 0.2.1 on Linux/MKL Release, Regression/Default, /Ssn, /Ipqp and Root/Ssn
//     evaluated outside the box; other builds and platforms differ), so these assert only the
//     guarantees: nothing evaluated outside the box, the returned point inside it, and the
//     status.
//   - SqpBoxTrialsSeam.* (tests/sqp/seam/test_sqp_ladder_seams.cpp): the projection, its
//     counters and the projected-zero-step rules on a step constructed to cross a bound.
//   - SqpBoxTrialsWarm.*: a warm start's x outside the box is projected like x0.

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/hven.h>

using namespace hven;

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();

// ---------------------------------------------------------------------------------------------
// The helper.
// ---------------------------------------------------------------------------------------------

TEST(BoxProjection, ClampsTheStepAndSetsTheClampedCoordinateToItsBound) {
    Vec x(3), lo(3), up(3), p(3), xt;
    x << 0.5, 2.0, -1.0;
    lo << 0.0, 0.0, -2.0;
    up << 1.0, 3.0, 0.0;
    p << -0.75, 0.25, 1.5; // coordinate 0 below its box, 2 above, 1 inside
    const detail::BoxProjectedStep b = detail::project_step_onto_box(x, lo, up, p, xt);
    EXPECT_TRUE(b.step_changed);
    EXPECT_TRUE(b.point_changed);
    EXPECT_EQ(p(0), -0.5);
    EXPECT_EQ(p(1), 0.25);
    EXPECT_EQ(p(2), 1.0);
    EXPECT_EQ(xt(0), 0.0);
    EXPECT_EQ(xt(1), 2.25);
    EXPECT_EQ(xt(2), 0.0);
    // ||p - p'|| = max(0.25, 0.5) over ||p|| = 1.5.
    EXPECT_DOUBLE_EQ(b.relative_change, 0.5 / 1.5);
}

TEST(BoxProjection, NothingClampedIsBitIdenticalToTheSum) {
    Vec x(4), lo(4), up(4), p(4), xt;
    x << 0.1, 1.0e8, -3.3, 7.0;
    lo << 0.0, -kInf, -4.0, 7.0;
    up << kInf, kInf, -3.3, 9.0;
    p << 0.3, -2.0e7, 0.0, 1.0e-17;
    const Vec p0 = p;
    const Vec sum = x + p;
    const detail::BoxProjectedStep b = detail::project_step_onto_box(x, lo, up, p, xt);
    EXPECT_FALSE(b.step_changed);
    EXPECT_FALSE(b.point_changed);
    EXPECT_EQ(b.relative_change, 0.0);
    for (Index i = 0; i < 4; ++i) {
        EXPECT_EQ(std::bit_cast<std::uint64_t>(p(i)), std::bit_cast<std::uint64_t>(p0(i)));
        EXPECT_EQ(std::bit_cast<std::uint64_t>(xt(i)), std::bit_cast<std::uint64_t>(sum(i)));
    }
}

TEST(BoxProjection, InfiniteBoundsClampNothing) {
    Vec x(2), lo(2), up(2), p(2), xt;
    x << -1.0e300, 1.0e300;
    lo << -kInf, -kInf;
    up << kInf, kInf;
    p << -1.0e300, 1.0e300;
    const detail::BoxProjectedStep b = detail::project_step_onto_box(x, lo, up, p, xt);
    EXPECT_FALSE(b.step_changed);
    EXPECT_FALSE(b.point_changed);
    EXPECT_EQ(xt(0), -2.0e300);
    EXPECT_EQ(xt(1), 2.0e300);
}

TEST(BoxProjection, AFixedVariableStaysOnItsValue) {
    Vec x(1), lo(1), up(1), p(1), xt;
    x << 3.7;
    lo << 3.7;
    up << 3.7;
    p << 1.0e-9;
    const detail::BoxProjectedStep b = detail::project_step_onto_box(x, lo, up, p, xt);
    EXPECT_TRUE(b.step_changed);
    EXPECT_EQ(p(0), 0.0);
    EXPECT_EQ(xt(0), 3.7);
    EXPECT_EQ(b.relative_change, 1.0);
}

// At huge scale l - x rounds, so x + (l - x) need not be l: the trial is set to the bound
// whenever the clamp fired, and a coordinate that is not clamped but whose sum rounds outside is
// set to the bound it crossed. Both are checked over many magnitudes, exactly.
TEST(BoxProjection, RoundingAtHugeScaleNeverLeavesTheBox) {
    unsigned long long z = 0x9E3779B97F4A7C15ull;
    auto rnd = [&]() {
        z ^= z << 13;
        z ^= z >> 7;
        z ^= z << 17;
        return static_cast<double>(z % 1000003) / 1000003.0;
    };
    int clamped = 0;
    int rounding_only = 0;
    for (int trial = 0; trial < 20000; ++trial) {
        // A bound and a box width of independent magnitudes, so x - lo is often far from lo in
        // magnitude and lo - x rounds.
        const double scale = std::pow(10.0, -3.0 + 25.0 * rnd());
        Vec x(1), lo(1), up(1), p(1), xt;
        lo << (rnd() - 0.5) * scale * std::pow(10.0, -8.0 * rnd());
        up << lo(0) + rnd() * scale * std::pow(10.0, -8.0 * rnd());
        x << lo(0) + rnd() * (up(0) - lo(0));
        // The step aims at a bound and misses it by a few ulps either way, as a QP step does.
        const double target = rnd() < 0.5 ? lo(0) : up(0);
        const double ulps = std::round((rnd() - 0.5) * 16.0);
        p << (target - x(0)) * (1.0 + ulps * std::numeric_limits<double>::epsilon());
        const Vec p0 = p;
        const detail::BoxProjectedStep b = detail::project_step_onto_box(x, lo, up, p, xt);
        ASSERT_GE(xt(0), lo(0)) << "trial " << trial;
        ASSERT_LE(xt(0), up(0)) << "trial " << trial;
        if (b.step_changed) {
            ++clamped;
            ASSERT_TRUE(xt(0) == lo(0) || xt(0) == up(0));
            ASSERT_LE(std::abs(p(0)), std::abs(p0(0))) << "the clamp never lengthens a step";
        } else if (b.point_changed) {
            ++rounding_only;
            ASSERT_EQ(p(0), p0(0));
        }
    }
    EXPECT_GT(clamped, 0) << "non-vacuous";
    EXPECT_GT(rounding_only, 0) << "non-vacuous: a sum that rounds outside without a clamp";
}

TEST(BoxProjection, RefusesMismatchedSizes) {
    Vec x(2), lo(2), up(3), p(2), xt;
    x.setZero();
    lo.setZero();
    up.setZero();
    p.setZero();
    EXPECT_THROW(detail::project_step_onto_box(x, lo, up, p, xt), std::invalid_argument);
}

// ---------------------------------------------------------------------------------------------
// The driver.
// ---------------------------------------------------------------------------------------------

// min 0.5 sum_i w_i (x_i - t_i)^2  s.t.  A x = A t (n / 3 dense rows),  x >= 0, from x0 = 2 S:
// t_i = S (0.5 + u_i) for even i and 0 for odd i, so the solution is x = t with the odd half on
// their bound with zero multipliers. With `root`, sqrt(x_i)^5 is added for odd i: zero, with a
// zero gradient, at the solution, and NaN anywhere outside the box. THE GUARD records the largest
// bound violation of every point any evaluation entry is called at.
class BoxRegressionNlp final : public Nlp {
  public:
    BoxRegressionNlp(int n, double s, bool root) : n_(n), m_(n / 3), root_(root) {
        unsigned long long z = 88172645463325252ull;
        auto rnd = [&]() {
            z ^= z << 13;
            z ^= z >> 7;
            z ^= z << 17;
            return static_cast<double>(z % 1000003) / 1000003.0;
        };
        a_.resize(static_cast<std::size_t>(m_) * n_);
        for (double &a : a_) {
            a = 2.0 * rnd() - 1.0;
        }
        t_.resize(n_);
        w_.resize(n_);
        for (int i = 0; i < n_; ++i) {
            t_[i] = i % 2 == 0 ? s * (0.5 + rnd()) : 0.0;
            w_[i] = 1.0 + 10.0 * rnd();
        }
    }
    NlpDimensions dimensions() const override {
        return {.n = n_, .m = m_, .jacobian_nonzeros = n_ * m_, .hessian_nonzeros = n_};
    }
    void bounds(VecRef xl, VecRef xu, VecRef gl, VecRef gu) const override {
        xl.setZero();
        xu.setConstant(kInfinity);
        for (int j = 0; j < m_; ++j) {
            double b = 0.0;
            for (int i = 0; i < n_; ++i) {
                b += a_[j * n_ + i] * t_[i];
            }
            gl[j] = b;
            gu[j] = b;
        }
    }
    double eval_f(ConstVecRef x) const override {
        guard(x);
        double f = 0.0;
        for (int i = 0; i < n_; ++i) {
            f += 0.5 * w_[i] * (x[i] - t_[i]) * (x[i] - t_[i]);
            if (rooted(i)) {
                const double r = std::sqrt(x[i]);
                f += r * r * r * r * r;
            }
        }
        return f;
    }
    void eval_grad_f(ConstVecRef x, VecRef g) const override {
        guard(x);
        for (int i = 0; i < n_; ++i) {
            g[i] = w_[i] * (x[i] - t_[i]);
            if (rooted(i)) {
                const double r = std::sqrt(x[i]);
                g[i] += 2.5 * r * r * r;
            }
        }
    }
    void eval_g(ConstVecRef x, VecRef g) const override {
        guard(x);
        for (int j = 0; j < m_; ++j) {
            double s = 0.0;
            for (int i = 0; i < n_; ++i) {
                s += a_[j * n_ + i] * x[i];
            }
            g[j] = s;
        }
    }
    void jacobian_structure(IndexVecRef r, IndexVecRef c) const override {
        int k = 0;
        for (int j = 0; j < m_; ++j) {
            for (int i = 0; i < n_; ++i) {
                r[k] = j;
                c[k] = i;
                ++k;
            }
        }
    }
    void eval_jacobian(ConstVecRef x, VecRef v) const override {
        guard(x);
        for (int k = 0; k < n_ * m_; ++k) {
            v[k] = a_[k];
        }
    }
    void hessian_structure(IndexVecRef r, IndexVecRef c) const override {
        for (int i = 0; i < n_; ++i) {
            r[i] = i;
            c[i] = i;
        }
    }
    void eval_hessian(ConstVecRef x, double of, ConstVecRef, VecRef v) const override {
        guard(x);
        for (int i = 0; i < n_; ++i) {
            v[i] = of * w_[i];
            if (rooted(i)) {
                v[i] += of * 3.75 * std::sqrt(x[i]);
            }
        }
    }

    long evaluations() const { return evaluations_; }
    long outside() const { return outside_; }
    double worst() const { return worst_; }
    Vec solution() const { return Eigen::Map<const Vec>(t_.data(), n_); }

  private:
    bool rooted(int i) const { return root_ && i % 2 == 1; }
    void guard(ConstVecRef x) const {
        ++evaluations_;
        double v = 0.0;
        for (int i = 0; i < n_; ++i) {
            v = std::max(v, -x[i]); // lower bound 0, no upper bound
        }
        if (v > 0.0 || !x.allFinite()) {
            ++outside_;
        }
        worst_ = std::max(worst_, v);
    }

    int n_;
    int m_;
    bool root_;
    std::vector<double> a_;
    std::vector<double> t_;
    std::vector<double> w_;
    mutable long evaluations_ = 0;
    mutable long outside_ = 0;
    mutable double worst_ = 0.0;
};

enum class Mode { kDefault, kQuasiNewton, kSsn, kIpqp };

SqpOptions options_for(Mode mode) {
    SqpOptions o;
    o.common.max_iterations = 300;
    switch (mode) {
    case Mode::kDefault:
        break;
    case Mode::kQuasiNewton:
        o.hessian_mode = SqpHessianMode::kLbfgsDamped;
        break;
    case Mode::kSsn:
        o.qp_mode = QpMode::kSsn;
        break;
    case Mode::kIpqp:
        o.qp_mode = QpMode::kIpqp;
        break;
    }
    return o;
}

struct BoxRun {
    SqpResult result;
    std::shared_ptr<BoxRegressionNlp> nlp;
};

BoxRun run_box_problem(int n, double scale, bool root, Mode mode) {
    BoxRun run{SqpResult{}, std::make_shared<BoxRegressionNlp>(n, scale, root)};
    Problem problem(run.nlp);
    SqpSolver solver(options_for(mode));
    run.result = solver.solve(problem, Vec::Constant(n, 2.0 * scale));
    return run;
}

void expect_inside_the_box(const BoxRun &run) {
    EXPECT_GT(run.nlp->evaluations(), 0);
    EXPECT_EQ(run.nlp->outside(), 0) << "worst violation " << run.nlp->worst();
    EXPECT_EQ(run.nlp->worst(), 0.0);
    ASSERT_TRUE(run.result.x.allFinite());
    EXPECT_GE(run.result.x.minCoeff(), 0.0) << "the returned point is inside its box exactly";
}

// THE STATUS. The exact-Hessian modes reach kOptimal on both fixtures (Linux/MKL and
// macOS/Accelerate, Release and Debug), with one exception. The quasi-Newton mode does not converge
// on them in its 300 majors (Linux/MKL Release: kIterationLimit, or kNumericalError on the rooted
// 18-variable size), and which it ends with is its path's doing, so its instances assert what holds
// whatever the path: no false claim -- not kInfeasible, and a success status only at the fixture's
// solution. THE EXCEPTION is the interior-point mode on the rooted 30-variable size: its path there
// turns on the last bit of the fixture's own sums (macOS/Accelerate Release: starts moved by 1e-15
// relative end kStalled in 15 of 60 solves and kOptimal in the rest), so it asserts the same.
void expect_no_false_claim(const BoxRun &run) {
    EXPECT_NE(run.result.status, SolveStatus::kInfeasible);
    if (run.result.status == SolveStatus::kOptimal ||
        run.result.status == SolveStatus::kAcceptable) {
        EXPECT_LE((run.result.x - run.nlp->solution()).lpNorm<Eigen::Infinity>(),
                  1e-6 * std::max(1.0, run.nlp->solution().lpNorm<Eigen::Infinity>()));
    }
}

void expect_status(const BoxRun &run, Mode mode) {
    if (mode == Mode::kQuasiNewton) {
        expect_no_false_claim(run);
        return;
    }
    EXPECT_EQ(run.result.status, SolveStatus::kOptimal);
}

class SqpBoxTrials : public ::testing::TestWithParam<Mode> {};

TEST_P(SqpBoxTrials, TheRegressionStaysInsideItsBox) {
    const BoxRun run = run_box_problem(30, 3.0e8, false, GetParam());
    expect_inside_the_box(run);
    const auto &xc = run.result.counters.diagnostics.experimental;
    EXPECT_TRUE(xc.written("sqp.box_projected_steps"));
    EXPECT_TRUE(xc.written("sqp.box_projection_peak_change_eps"));
    EXPECT_TRUE(xc.written("sqp.box_projection_refused_steps"));
    expect_status(run, GetParam());
}

TEST_P(SqpBoxTrials, ARootAtTheBoundIsNeverEvaluatedOutsideIt) {
    for (const auto &[n, scale] : {std::pair{18, 1.0e7}, std::pair{30, 3.0e8}}) {
        const BoxRun run = run_box_problem(n, scale, true, GetParam());
        SCOPED_TRACE(::testing::Message() << "n = " << n << ", scale = " << scale);
        expect_inside_the_box(run);
        EXPECT_EQ(run.result.evaluation_errors.count, 0)
            << run.result.evaluation_errors.last_message;
        if (GetParam() == Mode::kIpqp && n == 30) {
            expect_no_false_claim(run); // THE STATUS's exception
        } else {
            expect_status(run, GetParam());
        }
    }
}

INSTANTIATE_TEST_SUITE_P(Modes, SqpBoxTrials,
                         ::testing::Values(Mode::kDefault, Mode::kQuasiNewton, Mode::kSsn,
                                           Mode::kIpqp),
                         [](const ::testing::TestParamInfo<Mode> &info) {
                             switch (info.param) {
                             case Mode::kDefault:
                                 return std::string("Default");
                             case Mode::kQuasiNewton:
                                 return std::string("QuasiNewton");
                             case Mode::kSsn:
                                 return std::string("Ssn");
                             case Mode::kIpqp:
                                 return std::string("Ipqp");
                             }
                             return std::string("Unknown");
                         });

// An SQP solve that never clamps writes both counters as 0 (the bit-identity witness).
TEST(SqpBoxTrialsCounters, AnInteriorSolveWritesZero) {
    class Interior final : public Nlp {
      public:
        NlpDimensions dimensions() const override {
            return {.n = 2, .m = 0, .jacobian_nonzeros = 0, .hessian_nonzeros = 2};
        }
        void bounds(VecRef xl, VecRef xu, VecRef, VecRef) const override {
            xl << -10.0, -10.0;
            xu << 10.0, 10.0;
        }
        double eval_f(ConstVecRef x) const override {
            return (x[0] - 1.0) * (x[0] - 1.0) + 2.0 * (x[1] + 0.5) * (x[1] + 0.5);
        }
        void eval_grad_f(ConstVecRef x, VecRef g) const override {
            g << 2.0 * (x[0] - 1.0), 4.0 * (x[1] + 0.5);
        }
        void hessian_structure(IndexVecRef r, IndexVecRef c) const override {
            r << 0, 1;
            c << 0, 1;
        }
        void eval_hessian(ConstVecRef, double of, ConstVecRef, VecRef v) const override {
            v << 2.0 * of, 4.0 * of;
        }
    };
    Problem problem(std::make_shared<Interior>());
    SqpSolver solver{SqpOptions{}};
    const SqpResult r = solver.solve(problem, Vec::Zero(2));
    ASSERT_EQ(r.status, SolveStatus::kOptimal);
    const auto &xc = r.counters.diagnostics.experimental;
    EXPECT_TRUE(xc.written("sqp.box_projected_steps"));
    EXPECT_EQ(xc.get("sqp.box_projected_steps"), 0);
    EXPECT_EQ(xc.get("sqp.box_projection_peak_change_eps"), 0);
    EXPECT_TRUE(xc.written("sqp.box_projection_refused_steps"));
    EXPECT_EQ(xc.get("sqp.box_projection_refused_steps"), 0);
    EXPECT_TRUE(xc.written("sqp.box_projection_converged_steps"));
    EXPECT_EQ(xc.get("sqp.box_projection_converged_steps"), 0);
}

// A WARM START'S x OUTSIDE THE BOX (0.2.2): under project_start_point (the default) a seeded
// warm x is projected onto the box as x0 is, before the first evaluation, and the column-scaling
// rule reads the projected point; at false it is evaluated where it stands (the one documented
// exception). min (x0 - 1)^2 + (x1 - 2)^2 on [0, 10]^2, warm x = (-3, 15).
class GuardedBoxQuadratic final : public Nlp {
  public:
    NlpDimensions dimensions() const override {
        return {.n = 2, .m = 0, .jacobian_nonzeros = 0, .hessian_nonzeros = 2};
    }
    void bounds(VecRef xl, VecRef xu, VecRef, VecRef) const override {
        xl << 0.0, 0.0;
        xu << 10.0, 10.0;
    }
    double eval_f(ConstVecRef x) const override {
        guard(x);
        return (x[0] - 1.0) * (x[0] - 1.0) + (x[1] - 2.0) * (x[1] - 2.0);
    }
    void eval_grad_f(ConstVecRef x, VecRef g) const override {
        guard(x);
        g << 2.0 * (x[0] - 1.0), 2.0 * (x[1] - 2.0);
    }
    void hessian_structure(IndexVecRef r, IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(ConstVecRef x, double of, ConstVecRef, VecRef v) const override {
        guard(x);
        v << 2.0 * of, 2.0 * of;
    }
    long evaluations() const { return evaluations_; }
    long outside() const { return outside_; }

  private:
    void guard(ConstVecRef x) const {
        ++evaluations_;
        if (x[0] < 0.0 || x[1] < 0.0 || x[0] > 10.0 || x[1] > 10.0) {
            ++outside_;
        }
    }
    mutable long evaluations_ = 0;
    mutable long outside_ = 0;
};

TEST(SqpBoxTrialsWarm, ASeededWarmPointOutsideTheBoxIsProjected) {
    for (const bool project : {true, false}) {
        SCOPED_TRACE(::testing::Message() << "project_start_point = " << project);
        auto nlp = std::make_shared<GuardedBoxQuadratic>();
        Problem problem(nlp);
        SqpOptions o;
        o.project_start_point = project;
        Vec xs(2);
        xs << -3.0, 15.0;
        const WarmStart w = WarmStart::seed(problem, xs, Vec(0), Vec::Zero(2));
        Vec x0(2);
        x0 << 0.5, 0.5;
        const SqpResult r = SqpSolver(o).solve(problem, x0, w);
        ASSERT_NE(r.counters.start_level_used, StartLevel::kCold) << "the warm x is taken";
        EXPECT_GT(nlp->evaluations(), 0);
        if (project) {
            EXPECT_EQ(nlp->outside(), 0);
            EXPECT_EQ(r.status, SolveStatus::kOptimal);
            EXPECT_EQ(r.counters.diagnostics.start_point_clamps, 0) << "x0 was inside its box";
        } else {
            EXPECT_GT(nlp->outside(), 0) << "evaluated where the caller put it";
        }
    }
}

} // namespace
