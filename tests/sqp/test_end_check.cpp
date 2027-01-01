// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The check at an optimal end (SqpSolverImpl::ask_at_end): with the active-set kernel alone and
// exact second derivatives the subproblem at the point where the first-order test has passed is
// solved once more, and where it falls by negative curvature the solve goes on. The end stays the
// answer until a feasible point with a lower objective is reached.

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <Eigen/Dense>
#include <gtest/gtest.h>

#include <hven/core/errors.h>
#include <hven/core/stop.h>
#include <hven/detail/model/nlp_model.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/detail/warmstart/sqp_warm_access.h>
#include <hven/experimental/options.h>
#include <hven/model/nlp.h>
#include <hven/model/problem.h>
#include <hven/sqp/sqp_solver_types.h>

#include "qp/support/qp_dump.h"
#include "qp/support/two_free_on_a_chain.h"
#include "sqp/support/curve_through_points.h"
#include "sqp/support/quadratic_models.h"
#include "support/build_fp_mode.h"

namespace {

using namespace hven;
using hven::detail::end_clause;
using hven::detail::EndCheckCounts;
using hven::detail::EndWord;
using hven::detail::new_end_is_returned;
using hven::detail::NlpModel;
using hven::detail::problem_ref;
using hven::test_support::curve_through;
using hven::test_support::CurveValue;

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNan = std::numeric_limits<double>::quiet_NaN();

TEST(EndCheck, TheLowerEndIsReturned) {
    EXPECT_TRUE(new_end_is_returned(1.0, false, 0.0, 2.0, 0.0));
    EXPECT_FALSE(new_end_is_returned(2.0, false, 9.0, 1.0, 9.0));
    EXPECT_FALSE(new_end_is_returned(1.0, false, 9.0, 1.0, 9.0));
    EXPECT_FALSE(new_end_is_returned(kNan, true, 9.0, 1.0, 9.0));
}

// An end at which the check has found nothing may be higher by what the feasibility tolerance can
// move the objective, at the end where that is less.
TEST(EndCheck, AnEndWithNothingFoundMayBeALittleHigher) {
    EXPECT_TRUE(new_end_is_returned(1.0, true, 0.0, 1.0, 0.0));
    EXPECT_TRUE(new_end_is_returned(1.5, true, 0.5, 1.0, 9.0));
    EXPECT_TRUE(new_end_is_returned(1.5, true, 9.0, 1.0, 0.5));
    EXPECT_FALSE(new_end_is_returned(1.5, true, 0.25, 1.0, 9.0));
    EXPECT_FALSE(new_end_is_returned(1.5, true, 9.0, 1.0, 0.25));
    // An allowance that is not finite allows nothing.
    const double inf = std::numeric_limits<double>::infinity();
    EXPECT_FALSE(new_end_is_returned(1.5, true, inf, 1.0, inf));
    EXPECT_TRUE(new_end_is_returned(0.5, true, inf, 1.0, inf));
}

TEST(EndCheck, WhatIsNotKnownIsSaid) {
    const auto said = [](EndWord w, bool kept) {
        EndCheckCounts end;
        end.word = w;
        end.kept_end_returned = kept;
        return end_clause(end, SolveStatus::kOptimal);
    };
    for (const EndWord w :
         {EndWord::kNotAsked, EndWord::kQpPassed, EndWord::kDiagonalNotAsked, EndWord::kGoesOn}) {
        EXPECT_EQ(said(w, false), "");
    }
    const std::string plain = said(EndWord::kNotVerified, false);
    EXPECT_EQ(plain, "second order not verified");
    for (const EndWord w : {EndWord::kNotEvaluated, EndWord::kWayDownLeft}) {
        const std::string clause = said(w, false);
        EXPECT_EQ(clause.rfind(plain + ": ", 0), 0u) << clause;
        EXPECT_EQ(said(w, true).rfind(clause + "; ", 0), 0u);
    }
    EndCheckCounts end;
    end.unproved = true;
    for (const EndWord w : {EndWord::kNotAsked, EndWord::kDiagonalNotAsked, EndWord::kGoesOn}) {
        end.word = w;
        EXPECT_EQ(end_clause(end, SolveStatus::kOptimal), "");
    }
    end.word = EndWord::kQpPassed;
    EXPECT_EQ(end_clause(end, SolveStatus::kOptimal),
              "second order passed a test in double precision, not proved");
    EXPECT_EQ(end_clause(end, SolveStatus::kIterationLimit), "");
}

// On any other status the end that was left is named, and only that.
TEST(EndCheck, AnEndThatWasLeftIsSaid) {
    EndCheckCounts end;
    end.word = EndWord::kWayDownLeft;
    end.still_falling = true;
    EXPECT_EQ(end_clause(end, SolveStatus::kIterationLimit), "");
    end.f_left_behind = 40.5;
    const std::string falling = end_clause(end, SolveStatus::kIterationLimit);
    EXPECT_NE(falling.find("an optimal end with the objective 40.5,"), std::string::npos);
    EXPECT_EQ(falling.find("second order"), std::string::npos);
    end.still_falling = false;
    EXPECT_EQ(falling,
              end_clause(end, SolveStatus::kStalled) + "; the objective was still falling");
    EXPECT_EQ(end_clause(end, SolveStatus::kOptimal).find("40.5"), std::string::npos);
}

#if defined(HVEN_HAS_QP_KERNEL)

// min f(x, y) with one equality row or two inequality rows, or none. The derivatives are given.
struct Model final : NlpModel {
    using Pair = std::array<double, 2>;
    std::function<double(double, double)> f;
    std::function<Pair(double, double)> g;
    std::function<std::array<double, 3>(double, double)> h; // xx, xy, yy
    // The rows c(x, y), their gradients, and their second derivatives by x twice.
    std::vector<std::function<double(double, double)>> c;
    std::vector<std::function<Pair(double, double)>> a;
    std::vector<std::function<double(double, double)>> cxx;
    double cyy = 0.0;        // of each row, by y twice
    bool no_entries = false; // the Hessian has none; the others have three, zeros too
    bool equality = false;
    std::function<void(const Vec &)> on_hessian;
    Vec start = Vec::Zero(2), lo = Vec::Constant(2, -kInf), up = Vec::Constant(2, kInf);

    Index rows() const { return static_cast<Index>(c.size()); }
    Index n() const override { return 2; }
    Index me() const override { return equality ? rows() : 0; }
    Index mi() const override { return equality ? 0 : rows(); }
    double eval_f(const Vec &x) const override { return f(x(0), x(1)); }
    Vec eval_grad(const Vec &x) const override {
        const Pair p = g(x(0), x(1));
        return Eigen::Map<const Vec>(p.data(), 2);
    }
    Vec eval_ce(const Vec &x) const override { return values(x, equality); }
    Vec eval_ci(const Vec &x) const override { return values(x, !equality); }
    SpMatRM eval_jac_e(const Vec &x) const override { return jacobian(x, equality); }
    SpMatRM eval_jac_i(const Vec &x) const override { return jacobian(x, !equality); }
    SpMatRM eval_hess(const Vec &x, double s, const Vec &le, const Vec &li) const override {
        if (on_hessian) {
            on_hessian(x);
        }
        const auto p = h(x(0), x(1));
        double xx = s * p[0], yy = s * p[2];
        for (std::size_t r = 0; r < c.size(); ++r) {
            const double price = (equality ? le : li)(static_cast<Index>(r));
            xx += price * cxx[r](x(0), x(1));
            yy += price * cyy;
        }
        SpMatRM out(2, 2);
        if (no_entries) {
            return out;
        }
        out.insert(0, 0) = spoil ? kNan : xx;
        out.insert(0, 1) = s * p[1];
        out.insert(1, 1) = yy;
        out.makeCompressed();
        return out;
    }
    // Without them the Hessian is evaluated once at the start for its pattern.
    bool declared_patterns(SpMatRM &je, SpMatRM &ji, SpMatRM &hess) const override {
        const auto full = [](Index rows, bool upper) {
            SpMatRM out(rows, 2);
            for (Index r = 0; r < rows; ++r) {
                for (Index j = upper ? r : 0; j < 2; ++j) {
                    out.insert(r, j) = 0.0;
                }
            }
            out.makeCompressed();
            return out;
        };
        je = full(me(), false);
        ji = full(mi(), false);
        hess = no_entries ? SpMatRM(2, 2) : full(2, true);
        return true;
    }
    const Vec &lower() const override { return lo; }
    const Vec &upper() const override { return up; }
    Vec start_point() const override { return start; }

    mutable bool spoil = false; // set by on_hessian: this Hessian is not finite

  private:
    Vec values(const Vec &x, bool mine) const {
        Vec v(mine ? rows() : 0);
        for (Index r = 0; r < v.size(); ++r) {
            v(r) = c[static_cast<std::size_t>(r)](x(0), x(1));
        }
        return v;
    }
    SpMatRM jacobian(const Vec &x, bool mine) const {
        SpMatRM out(mine ? rows() : 0, 2);
        for (Index r = 0; r < out.rows(); ++r) {
            const Pair p = a[static_cast<std::size_t>(r)](x(0), x(1));
            out.insert(r, 0) = p[0];
            out.insert(r, 1) = p[1];
        }
        out.makeCompressed();
        return out;
    }
};

// x^2/2 - y^2/2 + y^4/4: a saddle point at 0, and minima of -1/4 at (0, -1) and (0, 1).
Model saddle() {
    Model m;
    m.f = [](double x, double y) { return 0.5 * (x * x - y * y) + 0.25 * y * y * y * y; };
    m.g = [](double x, double y) { return Model::Pair{x, y * y * y - y}; };
    m.h = [](double, double y) { return std::array{1.0, 0.0, 3.0 * y * y - 1.0}; };
    return m;
}

// exp(x) - x + y^2/2 - y + x (y - 1/2) / 4 from (1, 1) with y <= 1/2 and the row x + y <= row:
// convex, and the minimum is at (0, 1/2), where the bound has a price. The Hessian is not diagonal.
Model bowl(double row = 1.25) {
    Model m;
    m.f = [](double x, double y) {
        return std::exp(x) - x + 0.5 * y * y - y + 0.25 * x * (y - 0.5);
    };
    m.g = [](double x, double y) {
        return Model::Pair{std::exp(x) - 1.0 + 0.25 * (y - 0.5), y - 1.0 + 0.25 * x};
    };
    m.h = [](double x, double) { return std::array{std::exp(x), 0.25, 1.0}; };
    m.c = {[row](double x, double y) { return x + y - row; }};
    m.a = {[](double, double) { return Model::Pair{1.0, 1.0}; }};
    m.cxx = {[](double, double) { return 0.0; }};
    m.up << kInf, 0.5;
    m.start = Vec::Ones(2);
    return m;
}

SqpOptions options() {
    SqpOptions o;
    o.common.verbosity = Verbosity::kSilent;
    return o;
}

/// The same with the certificate of the second order asked for, by the experimental key.
SqpOptions certifying() {
    SqpOptions o = options();
    o.experimental.set<hven::experimental::SqpCertifySecondOrder>(true);
    return o;
}

struct Solved : SqpResult {
    EndCheckCounts end;
};
template <class... Args> Solved run(SqpSolver &s, const NlpModel &m, Args &&...args) {
    Solved r{s.solve(problem_ref(m), m.start_point(), std::forward<Args>(args)...), {}};
    r.end = detail::SqpSolverAccess::impl(s).kernel_counts().end;
    return r;
}
SqpSolver solver(const SqpOptions &o, bool kernel = true) {
    SqpSolver s(o);
    detail::SqpSolverAccess::impl(s).use_active_set_kernel(kernel);
    return s;
}
template <class... Args>
Solved solve(const NlpModel &m, const SqpOptions &o = options(), Args &&...args) {
    SqpSolver s = solver(o);
    return run(s, m, std::forward<Args>(args)...);
}

constexpr const char *kPassedNotProved =
    "second order passed a test in double precision, not proved";

bool says(const Solved &r, const std::string &what) {
    return r.message.find(what) != std::string::npos;
}

// What a solve hands to the next one, and what it says of its last major.
void expect_the_same_end(const Solved &a, const Solved &b) {
    EXPECT_EQ(a.status, b.status);
    EXPECT_EQ(a.stop_reason, b.stop_reason);
    EXPECT_EQ(a.x, b.x);
    EXPECT_EQ(a.f, b.f);
    EXPECT_EQ(a.lambda, b.lambda);
    EXPECT_EQ(a.z, b.z);
    EXPECT_EQ(a.warm_start, b.warm_start);
    const detail::SqpWarmState &v = detail::SqpWarmAccess::state(a.sqp_warm_start);
    const detail::SqpWarmState &w = detail::SqpWarmAccess::state(b.sqp_warm_start);
    EXPECT_EQ(v.valid, w.valid);
    EXPECT_EQ(v.x, w.x);
    EXPECT_EQ(v.lambda_e, w.lambda_e);
    EXPECT_EQ(v.lambda_i, w.lambda_i);
    EXPECT_EQ(v.z, w.z);
    EXPECT_EQ(v.ineq_active, w.ineq_active);
    EXPECT_EQ(v.bound_active, w.bound_active);
    EXPECT_EQ(v.qp_working_set.active_ineq(), w.qp_working_set.active_ineq());
    EXPECT_EQ(v.qp_working_set.bound_state(), w.qp_working_set.bound_state());
    EXPECT_EQ(v.structure_hash, w.structure_hash);
    EXPECT_EQ(v.funnel_width, w.funnel_width);
    EXPECT_EQ(v.tr_radius, w.tr_radius);
    EXPECT_EQ(v.primal_delta, w.primal_delta);
    EXPECT_EQ(v.dual_mu, w.dual_mu);
    EXPECT_EQ(v.hot == nullptr, w.hot == nullptr);
}

// The first-order test passes at the start.
TEST(EndCheck, ASaddlePointIsLeft) {
    const Solved r = solve(saddle());
    ASSERT_GE(r.history.size(), 2u);
    EXPECT_EQ(r.history[1].sqp->regularization_dual, 0.0); // the kernel has none
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_NEAR(r.f, -0.25, 1e-10);
    EXPECT_NEAR(std::abs(r.x(1)), 1.0, 1e-6);
    EXPECT_EQ(r.end.left, 1);
    EXPECT_EQ(r.end.convex, 1);
    EXPECT_EQ(r.end.word, EndWord::kDiagonalNotAsked);
    EXPECT_FALSE(r.end.kept_end_returned);
    EXPECT_FALSE(says(r, "second order")) << r.message;
}

// min x + (a x^2 + 2 b x y + c y^2) / 2 over x >= 0 and the row -x + q x^2 / 2 <= 0, from its end
// 0.
Model at_its_end(double a, double b, double c, double q = 0.0) {
    Model m;
    m.f = [=](double x, double y) { return x + 0.5 * (a * x * x + c * y * y) + b * x * y; };
    m.g = [=](double x, double y) { return Model::Pair{1.0 + a * x + b * y, c * y + b * x}; };
    m.h = [=](double, double) { return std::array{a, b, c}; };
    m.c = {[=](double x, double) { return -x + 0.5 * q * x * x; }};
    m.a = {[=](double x, double) { return Model::Pair{-1.0 + q * x, 0.0}; }};
    m.cxx = {[=](double, double) { return q; }};
    m.lo(0) = 0.0;
    return m;
}

// Where the Hessian at the end is diagonal without a negative entry, no subproblem is solved. A
// stored zero off the diagonal is no entry, and a Hessian without entries is such a one too.
TEST(EndCheck, AConvexDiagonalIsNotAsked) {
    Model none = at_its_end(0.0, 0.0, 0.0);
    none.no_entries = true;
    for (const Model &m : {at_its_end(1.0, 0.0, 2.0), at_its_end(0.0, 0.0, 0.0), none}) {
        const Solved r = solve(m);
        EXPECT_EQ(r.status, SolveStatus::kOptimal);
        EXPECT_EQ(r.x, m.start);
        EXPECT_EQ(r.end.convex, 1);
        EXPECT_EQ(r.end.asked, 0);
        EXPECT_EQ(r.end.word, EndWord::kDiagonalNotAsked);
        EXPECT_EQ(r.counters.qp_minor_iters, 0);
        EXPECT_FALSE(says(r, "second order")) << r.message;
    }
    // Asked: an entry off the diagonal, though it is convex, and a negative one on it.
    for (const Model &m : {at_its_end(1.0, 0.25, 2.0), at_its_end(-1.0, 0.0, 2.0)}) {
        const Solved r = solve(m);
        EXPECT_EQ(r.x, m.start);
        EXPECT_EQ(r.end.convex, 0);
        EXPECT_EQ(r.end.asked, 1);
        EXPECT_EQ(r.end.word, EndWord::kQpPassed);
    }
}

// The Hessian belongs to the multipliers of the end. A negative one, here from a warm start and
// within the tolerance, is returned as zero, and the Hessian that belongs to that is not the one at
// hand: the end is asked.
TEST(EndCheck, ANegativeMultiplierIsNoProof) {
    const Model m = at_its_end(1.0, 0.0, 2.0, 2.0);
    SqpSolver s = solver(options());
    const Solved first = run(s, m);
    ASSERT_EQ(first.lambda(0), 0.0);
    for (const double price : {0.0, -1e-8}) {
        SCOPED_TRACE(price);
        SqpWarmStart warm = first.sqp_warm_start;
        detail::SqpWarmAccess::mutable_state(warm).lambda_i(0) = price;
        SqpSolver again = solver(options());
        const Solved r = run(again, m, warm);
        ASSERT_EQ(r.counters.start_level_used, StartLevel::kWarm);
        ASSERT_EQ(r.counters.diagnostics.ssn.ssn_sign_swept, price < 0.0 ? 1 : 0) << "premise";
        EXPECT_EQ(r.status, SolveStatus::kOptimal);
        EXPECT_EQ(r.x, m.start);
        EXPECT_EQ(r.lambda(0), 0.0);
        EXPECT_EQ(r.end.convex, price < 0.0 ? 0 : 1);
        EXPECT_EQ(r.end.asked, price < 0.0 ? 1 : 0);
        EXPECT_EQ(r.end.word, price < 0.0 ? EndWord::kQpPassed : EndWord::kDiagonalNotAsked);
    }
}

// NO REMARK IS NO CLAIM about the nonlinear problem: two ends without one that are no strict local
// minimizers. Who changes the message must not make it say more than the check has done.

// -x^4 alone from 0, its maximum: the Hessian there is diagonal without a negative entry, and the
// term of fourth order is not looked at.
TEST(EndCheck, NoRemarkIsNoClaimAtAMaximumOfFourthOrder) {
    Model m;
    m.f = [](double x, double) { return -x * x * x * x; };
    m.g = [](double x, double) { return Model::Pair{-4.0 * x * x * x, 0.0}; };
    m.h = [](double x, double) { return std::array{-12.0 * x * x, 0.0, 0.0}; };
    const Solved r = solve(m);
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(r.x, m.start);
    EXPECT_EQ(r.end.word, EndWord::kDiagonalNotAsked);
    EXPECT_FALSE(says(r, "second order")) << r.message;
    EXPECT_LT(m.eval_f(Vec{{0x1p-10, 0.0}}), r.f);
}

// min u^2 / 2 - u with the row u v + 10 v^2 <= 3 + 1e-7, from its end (1, 1/2), where the row has a
// slack of 1e-7 and its multiplier would be 0. A warm start gives it as 5e-9, within the tolerance,
// as a solve that comes from elsewhere can compute it. The row's curvature is in the Hessian all
// the same and is the only one along v: the subproblem is certified, and the objective is constant
// from there to (1, 1/4), which is feasible.
TEST(EndCheck, NoRemarkIsNoClaimWhereAMultiplierMakesTheCurvature) {
    using hven::test_support::QuadraticRows;
    const QuadraticRows m(Mat{{1.0, 0.0}, {0.0, 0.0}}, Vec{{-1.0, 0.0}}, Vec{{1.0, 0.5}},
                          {{Mat{{0.0, 1.0}, {1.0, 20.0}}, Vec{{0.0, 0.0}}, -3.0000001}}, 0);
    SqpWarmStart warm = solve(m, certifying()).sqp_warm_start;
    detail::SqpWarmAccess::mutable_state(warm).lambda_i(0) = 5e-9;
    const Solved r = solve(m, certifying(), warm);
    ASSERT_EQ(r.counters.start_level_used, StartLevel::kWarm);
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_NEAR(r.x(0), 1.0, 1e-6);
    EXPECT_NEAR(r.x(1), 0.5, 1e-6);
    EXPECT_GT(r.lambda(0), 0.0);
    EXPECT_LT(r.lambda(0), 1e-8);
    EXPECT_EQ(r.end.word, EndWord::kQpPassed);
    EXPECT_FALSE(says(r, "second order")) << r.message;
    const Vec beside{{1.0, 0.25}};
    EXPECT_EQ(m.eval_f(beside), -0.5);
    EXPECT_GE(r.f, -0.5 - 1e-12);
    EXPECT_LE(m.eval_ci(beside).maxCoeff(), 0.0);
}

// The caller's declaration that the Hessian is convex does not answer the check, nor does it reach
// the check's subproblem: a false one does not keep the solve at the saddle point, and with a true
// one the check does what it does without it. Only the remark that nothing is proved is left out.
TEST(EndCheck, ADeclaredHessianIsCheckedAllTheSame) {
    SqpOptions declared = options();
    declared.qp.hessian_known_convex = true;
    const Solved left = solve(saddle(), declared);
    EXPECT_EQ(left.status, SolveStatus::kOptimal);
    EXPECT_NEAR(left.f, -0.25, 1e-9);
    EXPECT_EQ(left.end.trials, 1);
    EXPECT_EQ(left.end.word, EndWord::kDiagonalNotAsked);
    const Solved with = solve(bowl(), declared);
    const Solved without = solve(bowl());
    EXPECT_EQ(with.status, SolveStatus::kOptimal);
    EXPECT_EQ(with.x, without.x);
    EXPECT_EQ(with.message + "; " + kPassedNotProved, without.message);
    EXPECT_EQ(with.end.word, EndWord::kQpPassed);
    EXPECT_EQ(with.end.asked, 1);
    EXPECT_EQ(without.end.asked, 1);
}

// The message says what the second order of an optimal end rests on. A test in double precision
// that has passed is named; a certificate, a diagonal Hessian and the caller's own word that the
// Hessian is convex are not; and where a curvature cannot be told from rounding, the second order
// is not verified. The status is the same in all of them, and the certificate changes no step.
TEST(EndCheck, TheMessageSaysWhatTheSecondOrderRestsOn) {
    SqpOptions declared = options();
    declared.qp.hessian_known_convex = true;
    const Solved passed = solve(bowl());
    EXPECT_EQ(passed.end.word, EndWord::kQpPassed);
    EXPECT_TRUE(says(passed, kPassedNotProved)) << passed.message;
    const Solved certified = solve(bowl(), certifying());
    EXPECT_EQ(certified.end.word, EndWord::kQpPassed);
    expect_the_same_end(certified, passed);
    EXPECT_EQ(certified.iterations, passed.iterations);
    EXPECT_EQ(certified.end.iterations, passed.end.iterations);
    const Solved diagonal = solve(at_its_end(1.0, 0.0, 2.0));
    EXPECT_EQ(diagonal.end.word, EndWord::kDiagonalNotAsked);
    for (const Solved &r : {certified, diagonal, solve(bowl(), declared)}) {
        EXPECT_EQ(r.status, SolveStatus::kOptimal);
        EXPECT_FALSE(says(r, "second order")) << r.message;
    }
    // Convex, with a curvature of 2^-53 beside one of 2.
    const hven::test_support::QuadraticRows flat(Mat{{1.0, 1.0}, {1.0, 1.0 + 0x1p-52}},
                                                 Vec::Zero(2), Vec::Zero(2), {}, 0);
    const Solved refused = solve(flat);
    EXPECT_EQ(refused.status, SolveStatus::kOptimal);
    EXPECT_EQ(refused.end.passed, 0);
    EXPECT_TRUE(says(refused, "second order not verified")) << refused.message;
    EXPECT_FALSE(says(refused, kPassedNotProved)) << refused.message;
}

// A KNOWN GAP, told to the user: with two free variables the test can pass at a saddle point. The
// status is optimal, and the message says that nothing is proved. Whether it passes hangs on the
// last bits (it does on macOS with Accelerate, and at 11 of 40 copies with every number moved by
// 1e-15); where it does not, the message says that the second order is not verified. With the
// certificate asked for none is found, and the solve and its message are the same.
TEST(EndCheck, ASaddleThatPassesTheTestIsSaidToBeUnproved) {
    using hven::test_support::QuadraticRows;
    const hven::kernel_test::TwoFreeOnAChain chain;
    const auto n = static_cast<Index>(chain.h.size());
    Mat h(n, n);
    for (Index i = 0; i < n; ++i) {
        h.col(i) = Vec::Map(chain.h[static_cast<std::size_t>(i)].data(), n);
    }
    std::vector<QuadraticRows::Row> rows;
    for (const auto &row : chain.a) {
        rows.push_back({Mat::Zero(n, n), Vec::Map(row.data(), n), 0.0});
    }
    QuadraticRows m(h, Vec::Zero(n), Vec::Zero(n), std::move(rows),
                    static_cast<Index>(chain.a.size()));
    m.lo = Vec::Constant(n, -10.0);
    m.up = Vec::Constant(n, 10.0);
    const Solved r = solve(m);
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(r.x, m.start_point());
    EXPECT_TRUE(says(r, r.end.passed > 0 ? kPassedNotProved : "second order not verified"))
        << r.message;
    const Solved asked = solve(m, certifying());
    EXPECT_EQ(asked.end.word, r.end.word);
    EXPECT_EQ(asked.message, r.message);
    expect_the_same_end(asked, r);
    EXPECT_EQ(asked.iterations, r.iterations);
    EXPECT_EQ(asked.end.iterations, r.end.iterations);
}

// Not with the walk, and not with a quasi-Newton Hessian.
TEST(EndCheck, OnlyWithTheKernelAndExactSecondDerivatives) {
    const Model m = saddle();
    SqpSolver s = solver(options(), false);
    const Solved walked = run(s, m);
    EXPECT_EQ(walked.status, SolveStatus::kOptimal);
    EXPECT_EQ(walked.f, 0.0);
    EXPECT_EQ(walked.end.word, EndWord::kNotAsked);
    EXPECT_FALSE(says(walked, "second order")) << walked.message;
    SqpOptions o = options();
    o.hessian_mode = SqpHessianMode::kLbfgsDamped;
    const Solved r = solve(m, o);
    EXPECT_EQ(r.f, 0.0);
    EXPECT_EQ(r.end.word, EndWord::kNotAsked); // its first matrix is diagonal and proves nothing
}

// Where the end stands, nothing but the work differs from a solve without the check. Such a solve
// is one whose limit is reached just there.
TEST(EndCheck, AnEndThatStandsIsTheSameEnd) {
    const Model m = bowl();
    const Solved with = solve(m);
    ASSERT_EQ(with.end.word, EndWord::kQpPassed);
    EXPECT_EQ(with.end.passed, 1);
    ASSERT_GE(with.iterations, 2);
    const Index minors = with.counters.qp_minor_iters - with.end.iterations;
    SolveBudget by_majors, by_minors;
    by_majors.max_iterations = with.iterations;
    by_minors.max_minor_iterations = minors;
    for (const SolveBudget &budget : {by_majors, by_minors}) {
        SCOPED_TRACE(budget.max_iterations.has_value());
        const Solved without = solve(m, options(), budget);
        EXPECT_EQ(without.end.asked, 0);
        EXPECT_EQ(without.status, SolveStatus::kOptimal);
        EXPECT_EQ(without.end.word, EndWord::kNotVerified);
        EXPECT_TRUE(says(without, "second order not verified")) << without.message;
        expect_the_same_end(with, without);
        EXPECT_EQ(with.iterations, without.iterations);
        EXPECT_EQ(minors, without.counters.qp_minor_iters);
        EXPECT_EQ(with.counters.factorizations - with.end.factorizations,
                  without.counters.factorizations);
    }
}

// min y over y >= x^2 and y >= -x^2. The origin is the only minimizer. With all the weight on
// the second row the Hessian is -2 along x, and each step along it violates the first row.
Model parabolas() {
    Model m;
    m.f = [](double, double y) { return y; };
    m.g = [](double, double) { return Model::Pair{0.0, 1.0}; };
    m.h = [](double, double) { return std::array{0.0, 0.0, 0.0}; };
    for (const double q : {1.0, -1.0}) {
        m.c.push_back([q](double x, double y) { return q * x * x - y; });
        m.a.push_back([q](double x, double) { return Model::Pair{2.0 * q * x, -1.0}; });
        m.cxx.push_back([q](double, double) { return 2.0 * q; });
    }
    return m;
}
WarmStart weight_on_the_second_row(const Model &m) {
    Vec lambda(2);
    lambda << 0.0, 1.0;
    return WarmStart::seed(problem_ref(m), m.start, lambda, Vec::Zero(2));
}

// Each radius is at most half the one before, so there are at most 10 from 1 to 1e-3. The steps are
// still worth a trial there: they violate the first row by more than the tolerance.
TEST(EndCheck, WhereEveryTrialFailsTheEndIsReturned) {
    const Model m = parabolas();
    for (const double least : {1.0 / 16.0, 1.0 / 512.0}) {
        SCOPED_TRACE(least);
        SqpOptions o = options();
        o.trust_region_min = least;
        const Solved r = solve(m, o, weight_on_the_second_row(m));
        EXPECT_EQ(r.status, SolveStatus::kOptimal);
        EXPECT_EQ(r.x, m.start);
        EXPECT_EQ(r.f, 0.0);
        EXPECT_GE(r.end.trials, 2);
        EXPECT_LE(r.end.asked, least < 0.01 ? 10 : 5);
        EXPECT_EQ(r.end.convex, 0);
        EXPECT_EQ(r.end.left, 0);
        EXPECT_EQ(r.counters.restoration_entries, 0); // the least radius asks for none here
        EXPECT_EQ(r.end.word, EndWord::kWayDownLeft);
        EXPECT_TRUE(says(r, "found a way down by negative curvature")) << r.message;
        EXPECT_FALSE(says(r, "went on")) << r.message;
    }
}

// After `accepted` steps the next `refusals` get this verdict, and every other one is accepted.
class Refuses final : public detail::GlobalizationStrategy {
  public:
    Refuses(StepVerdict verdict, int refusals, int accepted = 0)
        : verdict_(verdict), left_(refusals), first_(accepted) {}
    void reset(double) override {}
    StepVerdict judge(const detail::StepContext &) override {
        if (first_-- > 0) {
            return StepVerdict::kAcceptObjectiveStep;
        }
        return left_-- > 0 ? verdict_ : StepVerdict::kAcceptObjectiveStep;
    }

  private:
    StepVerdict verdict_;
    int left_, first_;
};

// From an end only an accepted step leads away: a strategy that asks for the restoration gets a
// smaller region, as after a rejection.
TEST(EndCheck, AnEndIsNotLeftForTheRestoration) {
    for (const StepVerdict v : {StepVerdict::kReject, StepVerdict::kRestore}) {
        for (const int refusals : {3, 1000}) {
            SCOPED_TRACE(refusals);
            SqpOptions o = options();
            o.advanced.make_strategy = [=] { return std::make_unique<Refuses>(v, refusals); };
            const Solved r = solve(saddle(), o);
            EXPECT_EQ(r.status, SolveStatus::kOptimal);
            EXPECT_EQ(r.counters.restoration_iters, 0);
            EXPECT_EQ(r.end.left, refusals == 3 ? 1 : 0);
            EXPECT_NEAR(r.f, refusals == 3 ? -0.25 : 0.0, 1e-10);
            EXPECT_EQ(r.end.word,
                      refusals == 3 ? EndWord::kDiagonalNotAsked : EndWord::kWayDownLeft);
        }
    }
}

// x and a function of y with the maximum 0 at 0 and minima at -1 and 1 that are `higher` above it.
// The way down from 0 leads there, and a strategy that accepts every step takes it. x is held at 0
// by a bound or by the row k x >= 0 or k x = 0, with the price 1 / k.
enum class HeldBy { kBound, kInequality, kEquality };
Model hill(double higher, HeldBy by, double k) {
    Model m;
    const double a = 2.0 + 3.0 * higher, b = -2.5 - 2.0 * higher;
    m.f = [=](double x, double y) {
        const double s = y * y;
        return x + s * (-0.5 + s * (a + s * (b + s)));
    };
    m.g = [=](double, double y) {
        const double s = y * y;
        return Model::Pair{1.0, y * (-1.0 + s * (4.0 * a + s * (6.0 * b + s * 8.0)))};
    };
    m.h = [=](double, double y) {
        const double s = y * y;
        return std::array{0.0, 0.0, -1.0 + s * (12.0 * a + s * (30.0 * b + s * 56.0))};
    };
    if (by == HeldBy::kBound) {
        m.lo(0) = 0.0;
        return m;
    }
    m.equality = by == HeldBy::kEquality;
    m.c = {[k](double x, double) { return -k * x; }};
    m.a = {[k](double, double) { return Model::Pair{-k, 0.0}; }};
    m.cxx = {[](double, double) { return 0.0; }};
    return m;
}

// The end at which the check finds nothing is returned though it is higher, up to the feasibility
// tolerance times the prices, in the units of the problem.
TEST(EndCheck, AnEndWithNothingFoundIsPreferredWithinTheTolerance) {
    SqpOptions o = options();
    o.advanced.make_strategy = [] { return std::make_unique<Refuses>(StepVerdict::kReject, 0); };
    for (const bool scaled : {false, true}) {
        o.row_scaling = scaled;
        for (const HeldBy by : {HeldBy::kBound, HeldBy::kInequality, HeldBy::kEquality}) {
            const double k = scaled && by != HeldBy::kBound ? 1024.0 : 1.0;
            const double moves = o.common.feasibility_tol / k;
            for (const double part : {0.5, 2.0}) {
                SCOPED_TRACE(testing::Message() << scaled << static_cast<int>(by) << part);
                const Model m = hill(part * moves, by, k);
                // With the price of the row given, 0 is an end from the start.
                const Solved r =
                    solve(m, o,
                          WarmStart::seed(problem_ref(m), m.start, Vec::Constant(m.rows(), 1.0 / k),
                                          Vec::Unit(2, 0) * (m.rows() == 0 ? 1.0 : 0.0)));
                EXPECT_EQ(r.status, SolveStatus::kOptimal);
                EXPECT_EQ(r.end.left, 1);
                EXPECT_EQ(r.end.kept_end_returned, part > 1.0);
                EXPECT_NEAR(std::abs(r.x(1)), part > 1.0 ? 0.0 : 1.0, 1e-6);
                EXPECT_EQ(r.end.word,
                          part > 1.0 ? EndWord::kWayDownLeft : EndWord::kDiagonalNotAsked);
            }
        }
    }
}

// A scaled solve measures the point that it returns once more. Here the gradient is gone by then at
// the end that the solve went on to, which so loses its word. The first end is then returned with
// its own, unless the later one is a lower point: that one stays, with the status of the failure.
enum class Gone { kNever, kAtTheLaterEnd, kFromThereOn, kWithAnotherException };
Solved gradient_gone(Gone how, double higher, bool columns, int *after = nullptr,
                     HeldBy by = HeldBy::kInequality) {
    SqpOptions o = options();
    o.advanced.make_strategy = [] { return std::make_unique<Refuses>(StepVerdict::kReject, 0); };
    o.column_scaling = columns ? SqpColumnScaling::kAlways : SqpColumnScaling::kOff;
    o.row_scaling = !columns;
    Model m = hill(higher * o.common.feasibility_tol / 1024.0, by, 1024.0);
    // The price of the row is (1 + y / 8) / 1024: another one at each end.
    m.f = [f = m.f](double x, double y) { return f(x, y) + 0.125 * x * y; };
    m.g = [g = m.g](double x, double y) {
        const Model::Pair p = g(x, y);
        return Model::Pair{p[0] + 0.125 * y, p[1] + 0.125 * x};
    };
    m.h = [h = m.h](double x, double y) {
        const auto p = h(x, y);
        return std::array{p[0], p[1] + 0.125, p[2]};
    };
    Vec last = m.start;
    bool gone = false;
    m.on_hessian = [&](const Vec &x) {
        last = x;
        if (after != nullptr) {
            *after = 0;
        }
    };
    m.g = [&, g = m.g](double x, double y) {
        const bool again = !last.isZero(0.0) && x == last(0) && y == last(1);
        if (after != nullptr) {
            ++*after;
        }
        if (how == Gone::kNever || !(again || (gone && how == Gone::kFromThereOn))) {
            return g(x, y);
        }
        gone = true;
        if (how == Gone::kWithAnotherException) {
            throw std::runtime_error("the model is gone");
        }
        return Model::Pair{kNan, kNan};
    };
    SqpSolver s = solver(o);
    try {
        return run(
            s, m,
            WarmStart::seed(problem_ref(m), m.start, Vec::Constant(1, 1.0 / 1024.0), Vec::Zero(2)));
    } catch (const std::runtime_error &) {
        return Solved{s.last_result(), {}};
    }
}
TEST(EndCheck, ALaterEndThatLosesItsWordLeavesTheFirst) {
    for (const bool columns : {false, true}) {
        SCOPED_TRACE(columns);
        int after = 0; // gradients after the last Hessian
        const Solved sound = gradient_gone(Gone::kNever, 0.5, columns, &after);
        ASSERT_EQ(sound.status, SolveStatus::kOptimal);
        ASSERT_EQ(sound.end.word, EndWord::kQpPassed);
        ASSERT_NEAR(std::abs(sound.x(1)), 1.0, 1e-6);
        EXPECT_EQ(after, 1);

        const Solved r = gradient_gone(Gone::kAtTheLaterEnd, 0.5, columns);
        EXPECT_EQ(r.status, SolveStatus::kOptimal);
        EXPECT_EQ(r.stop_reason, StopReason::kNone);
        EXPECT_EQ(r.evaluation_errors.count, 1);
        EXPECT_TRUE(r.x.isZero(0.0));
        EXPECT_EQ(r.f, 0.0);
        EXPECT_EQ(r.stationarity, 0.0);
        EXPECT_EQ(r.lambda, Vec::Constant(1, 1.0 / 1024.0));
        EXPECT_FALSE(r.best_iterate.has_value());
        EXPECT_TRUE(r.end.kept_end_returned);
        EXPECT_TRUE(says(r, "found no better end")) << r.message;
        const Solved equality =
            gradient_gone(Gone::kAtTheLaterEnd, 0.5, columns, nullptr, HeldBy::kEquality);
        EXPECT_EQ(equality.status, SolveStatus::kOptimal);
        EXPECT_TRUE(equality.end.kept_end_returned);
        EXPECT_EQ(equality.lambda, Vec::Constant(1, 1.0 / 1024.0));

        const Solved lower = gradient_gone(Gone::kAtTheLaterEnd, -1e6, columns);
        EXPECT_EQ(lower.status, SolveStatus::kNumericalError);
        EXPECT_NEAR(std::abs(lower.x(1)), 1.0, 1e-6);
        EXPECT_TRUE(says(lower, "had an optimal end with the objective 0,")) << lower.message;

        // The first end loses its word in the same way, and no lower point is spoken of.
        const Solved both = gradient_gone(Gone::kFromThereOn, 0.5, columns);
        EXPECT_EQ(both.status, SolveStatus::kNumericalError);
        EXPECT_TRUE(both.x.isZero(0.0));
        EXPECT_FALSE(says(both, "had an optimal end")) << both.message;
    }
    const Solved thrown = gradient_gone(Gone::kWithAnotherException, 0.5, true);
    EXPECT_EQ(thrown.status, SolveStatus::kInterrupted);
    EXPECT_GE(thrown.history.size(), 2u);
}

// The answer is mapped into the caller's columns once in each solve, also in the second one of the
// same solver.
TEST(EndCheck, ASolverIsUsedTwiceWithScaledColumns) {
    SqpOptions o = options();
    o.column_scaling = SqpColumnScaling::kAlways;
    Model m = bowl();
    const auto wide = [](double y) { return y / 1024.0; }; // y in other units
    m.f = [f = m.f, wide](double x, double y) { return f(x, wide(y)); };
    m.g = [g = m.g, wide](double x, double y) {
        const Model::Pair p = g(x, wide(y));
        return Model::Pair{p[0], wide(p[1])};
    };
    m.h = [h = m.h, wide](double x, double y) {
        const auto p = h(x, wide(y));
        return std::array{p[0], wide(p[1]), wide(wide(p[2]))};
    };
    m.c = {[wide](double x, double y) { return x + wide(y) - 1.25; }};
    m.a = {[wide](double, double) { return Model::Pair{1.0, wide(1.0)}; }};
    m.up(1) = 512.0;
    m.start << 1.0, 1024.0;
    SqpSolver s = solver(o);
    const Solved first = run(s, m), second = run(s, m);
    ASSERT_TRUE(first.scaling.columns_active);
    ASSERT_NE(first.scaling.column_max, 1.0);
    EXPECT_EQ(first.x(1), 512.0);
    expect_the_same_end(second, first);
}

// min x + x^2 + y^2/2 over x >= 0 and the row -x^2/8 <= 0, which always holds. The iterates halve
// x, each with the row active, and below 1e-6 the first-order test passes with a price of 4e6 on
// the row. An answer that starts from the last active set keeps the row and is certified; the way
// down is the way to the minimizer 0.
TEST(EndCheck, TheLastActiveSetIsNotAskedAgain) {
    Model m;
    m.f = [](double x, double y) { return x + x * x + 0.5 * y * y; };
    m.g = [](double x, double y) { return Model::Pair{1.0 + 2.0 * x, y}; };
    m.h = [](double, double) { return std::array{2.0, 0.0, 1.0}; };
    m.c = {[](double x, double) { return -0.125 * x * x; }};
    m.a = {[](double x, double) { return Model::Pair{-0.25 * x, 0.0}; }};
    m.cxx = {[](double, double) { return -0.25; }};
    m.lo(0) = 0.0;
    m.start << 2.5, 0.0;
    const Solved r = solve(m);
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(r.end.left, 1);
    EXPECT_EQ(r.f, 0.0);
}

// Two states x and y on one control u over 40 steps, both ends of both states given:
//   x_(k+1) = x_k + (u_k + u_(k+1)) / 2,  y_(k+1) = y_k + (1 + k / 40) (u_k + u_(k+1)) / 2,
// and |u|^2 / 2 + sum x_k y_k / 1000. No column has a single entry, so the triangular crash of a
// start without a seed reaches none of the 84 equality rows.
hven::test_support::QuadraticRows two_states_on_a_chain(double y_end) {
    constexpr Index kSteps = 40, kN = 3 * (kSteps + 1);
    const auto x = [](Index k) { return 3 * k; };
    const auto y = [](Index k) { return 3 * k + 1; };
    const auto u = [](Index k) { return 3 * k + 2; };
    const Mat none = Mat::Zero(kN, kN);
    Mat h = none;
    std::vector<hven::test_support::QuadraticRows::Row> rows{
        {none, Vec::Unit(kN, x(0)), 0.0},
        {none, Vec::Unit(kN, y(0)), 0.0},
        {none, Vec::Unit(kN, x(kSteps)), -1.0},
        {none, Vec::Unit(kN, y(kSteps)), -y_end}};
    for (Index k = 0; k <= kSteps; ++k) {
        h(u(k), u(k)) = 1.0;
        h(x(k), y(k)) = h(y(k), x(k)) = 0.001;
        if (k == kSteps) {
            break;
        }
        const Vec both = 0.5 * (Vec::Unit(kN, u(k)) + Vec::Unit(kN, u(k + 1)));
        const double rate = 1.0 + static_cast<double>(k) / static_cast<double>(kSteps);
        rows.push_back({none, Vec::Unit(kN, x(k + 1)) - Vec::Unit(kN, x(k)) - both, 0.0});
        rows.push_back({none, Vec::Unit(kN, y(k + 1)) - Vec::Unit(kN, y(k)) - rate * both, 0.0});
    }
    const auto me = static_cast<Index>(rows.size());
    return {h, Vec::Zero(kN), Vec::Zero(kN), std::move(rows), me};
}

// The check holds the equality rows from its start, and does not add them one at a time. So does
// the first subproblem from a warm start that names no side, because none is in force.
TEST(EndCheck, OnAChainTheRowsAreNotAddedOneByOne) {
    constexpr Index kFew = 10;
    const auto chain = two_states_on_a_chain(1.5), moved = two_states_on_a_chain(1.51);
    ASSERT_EQ(chain.me(), 84);
    const Solved cold = solve(chain);
    ASSERT_EQ(cold.status, SolveStatus::kOptimal) << cold.message;
    EXPECT_EQ(cold.end.word, EndWord::kQpPassed);
    EXPECT_LE(cold.end.iterations, kFew);
    const Solved again = solve(chain, options(), cold.warm_start);
    EXPECT_EQ(again.status, SolveStatus::kOptimal) << again.message;
    EXPECT_EQ(again.iterations, 0);
    EXPECT_EQ(again.end.word, EndWord::kQpPassed);
    EXPECT_EQ(again.counters.qp_minor_iters, again.end.iterations);
    EXPECT_LE(again.end.iterations, kFew);
    const Solved warm = solve(moved, options(), cold.warm_start);
    EXPECT_EQ(warm.status, SolveStatus::kOptimal) << warm.message;
    EXPECT_EQ(warm.counters.start_level_used, StartLevel::kSeeded);
    EXPECT_EQ(warm.counters.diagnostics.ip_activity_inferred, 0) << "premise: no side is named";
    EXPECT_GE(warm.iterations, 1);
    EXPECT_EQ(warm.end.word, EndWord::kQpPassed);
    EXPECT_LE(warm.end.iterations, kFew);
    EXPECT_LE(warm.counters.qp_minor_iters - warm.end.iterations, kFew);
}

// The states x_(k+1) = x_k + u_k of a chain from x_0 = 0, |u_k| <= 1, and the objective
// (|u|^2 + |x|^2 - 40 x_20^2) / 2. At 0 no single side is in the way: the way down moves the
// controls together, along the rows. The equality rows, held from the start, do not hide it.
TEST(EndCheck, AWayDownAlongAChainOfRowsIsFound) {
    using hven::test_support::QuadraticRows;
    constexpr Index kSteps = 20, kN = 2 * kSteps + 1; // x_0 .. x_20, then u_0 .. u_19
    Mat h = Mat::Identity(kN, kN);
    h(kSteps, kSteps) = -39.0;
    std::vector<QuadraticRows::Row> rows{{Mat::Zero(kN, kN), Vec::Unit(kN, 0), 0.0}};
    for (Index k = 0; k < kSteps; ++k) {
        rows.push_back({Mat::Zero(kN, kN),
                        Vec::Unit(kN, k + 1) - Vec::Unit(kN, k) - Vec::Unit(kN, kSteps + 1 + k),
                        0.0});
    }
    QuadraticRows m(h, Vec::Zero(kN), Vec::Zero(kN), std::move(rows), kSteps + 1);
    m.lo.tail(kSteps).setConstant(-1.0);
    m.up.tail(kSteps).setConstant(1.0);
    const Solved r = solve(m);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_GE(r.end.left, 1);
    // All controls at one side: x_k = k, so (20 + 2870 - 40 * 400) / 2.
    EXPECT_NEAR(r.f, -6555.0, 1e-6);
}

// 9e-9 x - k x^2 / 2 for x >= 0 and the row x <= 1e-3: the slope counts as 0, and x = 0 is the one
// minimizer all the same. The objective would be lower only beyond the row.
TEST(EndCheck, AMinimizerBesideARowIsNotSaidToBeLeft) {
    using hven::test_support::QuadraticRows;
    for (const double k : {1e-6, 1e-5}) {
        SCOPED_TRACE(k);
        std::vector<QuadraticRows::Row> row{{Mat::Zero(1, 1), Vec::Ones(1), -1e-3}};
        QuadraticRows m(Mat::Constant(1, 1, -k), Vec::Constant(1, 9e-9), Vec::Zero(1),
                        std::move(row), 0);
        m.lo(0) = 0.0;
        const Solved r = solve(m);
        EXPECT_EQ(r.status, SolveStatus::kOptimal);
        EXPECT_EQ(r.x(0), 0.0);
        EXPECT_EQ(r.end.asked, 1);
        EXPECT_EQ(r.end.word, EndWord::kNotVerified);
        EXPECT_FALSE(says(r, "found a way down")) << r.message;
    }
}

/// x'Hx/2 + g'x over the equality rows A x = 0 and the bounds of a dumped subproblem.
struct OnTheRowsOfADump final : NlpModel {
    SpMatRM h, whole, a;
    Vec g, lo, up;
    explicit OnTheRowsOfADump(const detail::QpProblem &qp)
        : h(qp.H), whole(qp.H.selfadjointView<Eigen::Upper>()), a(qp.Ae), g(qp.g), lo(qp.lower),
          up(qp.upper) {}
    Index n() const override { return g.size(); }
    Index me() const override { return a.rows(); }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return 0.5 * x.dot(whole * x) + g.dot(x); }
    Vec eval_grad(const Vec &x) const override { return whole * x + g; }
    Vec eval_ce(const Vec &x) const override { return a * x; }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_jac_e(const Vec &) const override { return a; }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, n()); }
    SpMatRM eval_hess(const Vec &, double sigma, const Vec &, const Vec &) const override {
        return sigma * h;
    }
    const Vec &lower() const override { return lo; }
    const Vec &upper() const override { return up; }
    Vec start_point() const override { return Vec::Zero(n()); }
};

// The check's own subproblem from the polish of a Brachistochrone by direct collocation, its
// gradient without the part along the rows, so that 0 is a strict minimizer. Off some rows that
// have no price the curvature is negative. From starts a little off the rows, or along them, a
// check that added the rows one at a time left some of them out, and in about half of these cases
// it took the way off such a row for a way down.
TEST(EndCheck, BesideAMinimizerOnRowsNoWayDownIsSaid) {
    const auto dump =
        hven::test_support::load_qp_dump(HVEN_SQP_FIXTURES "/brachistochrone_polish.txt");
    OnTheRowsOfADump m(dump.qp);
    const Mat q = Eigen::HouseholderQR<Mat>(Mat(m.a).transpose()).householderQ();
    const Mat along = q.rightCols(m.n() - m.me());
    m.g -= along * (along.transpose() * m.g);
    const Eigen::SelfAdjointEigenSolver<Mat> curvature(along.transpose() * (m.whole * along));
    ASSERT_GT(curvature.eigenvalues()(0), 2e-3) << "premise: a strict minimizer";

    SqpSolver s = solver(options());
    const SqpResult end = s.solve(problem_ref(m), m.start_point());
    ASSERT_EQ(end.status, SolveStatus::kOptimal) << end.message;
    std::mt19937_64 numbers(3);
    const auto random = [&](Index size) {
        Vec v(size);
        for (double &entry : v) {
            entry = static_cast<double>(numbers()) / 0x1p63 - 1.0;
        }
        return v;
    };
    for (const auto &[on_the_rows, length] :
         {std::pair{false, 1e-9}, std::pair{false, 3e-9}, std::pair{false, 1e-8},
          std::pair{true, 1e-8}, std::pair{true, 3e-8}}) {
        for (int k = 0; k < 6; ++k) {
            SCOPED_TRACE(::testing::Message() << (on_the_rows ? "along the rows by " : "off by ")
                                              << length << ", start " << k);
            Vec e = on_the_rows ? Vec(along * random(along.cols())) : random(m.n());
            e *= length / e.lpNorm<Eigen::Infinity>();
            const SqpResult r = s.solve(problem_ref(m), e, end.warm_start);
            EXPECT_EQ(r.status, SolveStatus::kOptimal);
            EXPECT_EQ(r.iterations, 0) << "premise: the start passes the first-order test";
            EXPECT_EQ(detail::SqpSolverAccess::impl(s).kernel_counts().end.word,
                      EndWord::kQpPassed);
            EXPECT_EQ(r.message.find("found a way down"), std::string::npos) << r.message;
        }
    }
}

// x^2/2 + y^2/2 - 2 x y + (x^2 + y^2)^2/4 over x, y >= 0: the way down from 0 needs both variables,
// and along each alone the objective rises. The kernel does not see it and proves nothing.
TEST(EndCheck, AWayDownThatNeedsTwoSidesIsNotSeen) {
    Model m;
    m.f = [](double x, double y) {
        const double s = x * x + y * y;
        return 0.5 * s - 2.0 * x * y + 0.25 * s * s;
    };
    m.g = [](double x, double y) {
        const double s = x * x + y * y;
        return Model::Pair{x - 2.0 * y + s * x, y - 2.0 * x + s * y};
    };
    m.h = [](double x, double y) {
        const double s = x * x + y * y;
        return std::array{1.0 + s + 2.0 * x * x, -2.0 + 2.0 * x * y, 1.0 + s + 2.0 * y * y};
    };
    m.lo = Vec::Zero(2);
    const Solved r = solve(m);
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(r.x, m.start);
    EXPECT_EQ(r.end.asked, 1);
    EXPECT_EQ(r.end.trials, 0);
    EXPECT_EQ(r.end.word, EndWord::kNotVerified);
    EXPECT_TRUE(says(r, "second order not verified")) << r.message;
}

// (x - y)^2/2 is flat along x = y, and its Hessian has negative entries: no strict minimizer, and
// no bound is there that could be weak. The kernel finds no way down and proves nothing.
TEST(EndCheck, AFlatDirectionIsNoProof) {
    Model m;
    m.f = [](double x, double y) { return 0.5 * (x - y) * (x - y); };
    m.g = [](double x, double y) { return Model::Pair{x - y, y - x}; };
    m.h = [](double, double) { return std::array{1.0, -1.0, 1.0}; };
    const Solved r = solve(m);
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(r.x, m.start);
    EXPECT_EQ(r.end.asked, 1);
    EXPECT_EQ(r.end.trials, 0);
    EXPECT_EQ(r.end.word, EndWord::kNotVerified);
}

// min y on y = x^4 - x^2. Along the way down from 0 the objective is constant to the first and the
// second order of the step, and the row is missed: the step passes with its correction only.
TEST(EndCheck, AStepThatNeedsItsCorrection) {
    Model m;
    m.f = [](double, double y) { return y; };
    m.g = [](double, double) { return Model::Pair{0.0, 1.0}; };
    m.h = [](double, double) { return std::array{0.0, 0.0, 0.0}; };
    m.c = {[](double x, double y) { return y + x * x - x * x * x * x; }};
    m.a = {[](double x, double) { return Model::Pair{2.0 * x - 4.0 * x * x * x, 1.0}; }};
    m.cxx = {[](double x, double) { return 2.0 - 12.0 * x * x; }};
    m.equality = true;
    const Solved r = solve(m);
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_NEAR(r.f, -0.25, 1e-8);
    EXPECT_EQ(r.end.left, 1);
    EXPECT_GE(r.counters.diagnostics.soc_applied, 1);
}

constexpr double kLittle = 0x1p-20; // of curvature: with a convex diagonal nothing would be asked

// The price 1 at a distance of 5e-7 from its bound, within the tolerance: the subproblem falls by
// 5e-7 on the way there, and that is no curvature.
TEST(EndCheck, AFallThatThePriceOfABoundExplains) {
    Model m;
    m.f = [](double x, double y) { return x + y - 0.5 * kLittle * x * x; };
    m.g = [](double x, double) { return Model::Pair{1.0 - kLittle * x, 1.0}; };
    m.h = [](double, double) { return std::array{-kLittle, 0.0, 0.0}; };
    m.lo = Vec::Zero(2);
    m.start << 5e-7, 0.0;
    const Solved r = solve(m);
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(r.x, m.start);
    EXPECT_EQ(r.end.trials, 0);
    EXPECT_EQ(r.end.passed_with_step, 1);
    EXPECT_EQ(r.end.word, EndWord::kQpPassed);
}

// A price that is too large to say what it explains, and a short step beside it that no bound
// holds: not a number proves nothing.
TEST(EndCheck, AnExcessThatIsNoNumberProvesNothing) {
    const double price = 1.5e308;
    Model m;
    m.f = [=](double x, double y) { return price * x - 0.5 * kLittle * x * x + 0.5 * y * y; };
    m.g = [=](double x, double y) { return Model::Pair{price - kLittle * x, y}; };
    m.h = [](double, double) { return std::array{-kLittle, 0.0, 1.0}; };
    m.lo(0) = 0.0;
    m.start << 0.0, 5e-7;
    const Solved r = solve(m);
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(r.x, m.start);
    EXPECT_EQ(r.end.asked, 1);
    EXPECT_EQ(r.end.word, EndWord::kNotVerified);
}

TEST(EndCheck, WithoutAHessianAtTheEndTheWordStands) {
    const Solved sound = solve(bowl());
    ASSERT_EQ(sound.end.word, EndWord::kQpPassed);
    for (const bool raises : {false, true}) {
        SCOPED_TRACE(raises);
        Model m = bowl();
        int hits = 0;
        m.on_hessian = [&](const Vec &x) {
            m.spoil = x == sound.x && !raises;
            hits += x == sound.x ? 1 : 0;
            if (x == sound.x && raises) {
                throw EvaluationError("not here");
            }
        };
        const Solved r = solve(m);
        EXPECT_GE(hits, 1);
        expect_the_same_end(r, sound);
        EXPECT_EQ(r.iterations, sound.iterations);
        EXPECT_EQ(r.end.asked, 0);
        EXPECT_EQ(r.end.word, EndWord::kNotEvaluated);
        EXPECT_TRUE(says(r, "second order not verified: the Hessian could not be evaluated at the "
                            "final point"))
            << r.message;
    }
}

// The solve reaches (0, 1/2), where the row is active too, before its prices, and has no Hessian
// there. It finds prices without one and ends; the check has nothing to ask with.
TEST(EndCheck, AnEndThatWasFoundWithoutAHessian) {
    const Vec end = solve(bowl(0.5)).x;
    Model m = bowl(0.5);
    m.on_hessian = [&](const Vec &x) { m.spoil = x == end; };
    const Solved r = solve(m);
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(r.x, end);
    EXPECT_EQ(r.end.asked, 0);
    EXPECT_EQ(r.end.word, EndWord::kNotEvaluated);
    EXPECT_TRUE(says(r, "the Hessian could not be evaluated at the final point")) << r.message;
}

// Any other exception is the caller's, from the Hessian at the end and from a point after it.
TEST(EndCheck, EveryOtherExceptionReachesTheCaller) {
    Model m = bowl();
    const Vec end = solve(m).x;
    m.on_hessian = [&](const Vec &x) {
        if (x == end) {
            throw std::logic_error("the caller's own");
        }
    };
    EXPECT_THROW((void)solve(m), std::logic_error);

    Model s = saddle();
    s.on_hessian = [&](const Vec &x) {
        if (x(1) != 0.0) {
            throw std::logic_error("the caller's own");
        }
    };
    EXPECT_THROW((void)solve(s), std::logic_error);
}

// The Hessian of the check is not the caller's business, at a start that already passes either: an
// EvaluationError ends the check, and the word stands. Without the check no Hessian is asked there.
TEST(EndCheck, AStartThatPassesStandsWithoutAHessian) {
    for (const bool raises : {false, true}) {
        SCOPED_TRACE(raises);
        Model m = saddle();
        m.spoil = !raises;
        m.on_hessian = [&](const Vec &) {
            if (raises) {
                throw EvaluationError("not here");
            }
        };
        const Solved r = solve(m);
        EXPECT_EQ(r.status, SolveStatus::kOptimal);
        EXPECT_EQ(r.x, m.start);
        EXPECT_EQ(r.end.asked, 0);
        EXPECT_EQ(r.end.word, EndWord::kNotEvaluated);
        EXPECT_EQ(r.counters.diagnostics.eval_hess_calls, 1);
        EXPECT_EQ(r.evaluation_errors.count, 0); // no trial was rejected
        EXPECT_TRUE(says(r, "the Hessian could not be evaluated at the final point")) << r.message;
        SqpSolver walk = solver(options(), false);
        EXPECT_EQ(run(walk, m).counters.diagnostics.eval_hess_calls, 0);
        if (raises) { // at a start that is no end it is the caller's
            m.start << 1.0, 0.0;
            EXPECT_THROW((void)solve(m), EvaluationError);
        }
    }
}

// min k y + c on y = -p(x) with x <= 0, unbounded below, from (0, 1). The first step ends at 0, on
// the side of x, with the multiplier -k. Only with that multiplier the Hessian is negative along x,
// and the solve goes on to x = -1, where the row is missed by 1/2. From there each step has the
// length 1 along x: to a lower point on the row at -2, to one that misses it at -3, back onto it
// and higher at -4, and then down along a line, first to a point that is still higher than the one
// at -3. At these points p has the given value and slope and no curvature, so the path does not
// hang on the last bit.
CurveValue ridge_row(double x) {
    return curve_through({{-4.0, 1.375, -0.09375},
                          {-3.0, 1.25, -0.125},
                          {-2.0, 1.0, -0.5},
                          {-1.0, 0.5, -0.5},
                          {0.0, 0.0, 0.0, 2.0}},
                         x);
}
Model ridge(double k = 1.0, double c = 0.0, double factor = 1.0) {
    Model m;
    m.f = [=](double, double y) { return k * y + c; };
    m.g = [=](double, double) { return Model::Pair{0.0, k}; };
    m.h = [](double, double) { return std::array{0.0, 0.0, 0.0}; };
    m.c = {[=](double x, double y) { return factor * (y + ridge_row(x).value); }};
    m.a = {[=](double x, double) { return Model::Pair{factor * ridge_row(x).slope, factor}; }};
    m.cxx = {[=](double x, double) { return factor * ridge_row(x).curvature; }};
    m.equality = true;
    m.up(0) = 0.0;
    m.start << 0.0, 1.0;
    return m;
}

// Every step along x has the length 1 in this region, and each is taken.
SqpOptions near_the_ridge() {
    SqpOptions o = options();
    o.trust_region_max = 1.0;
    o.advanced.make_strategy = [] { return std::make_unique<Refuses>(StepVerdict::kReject, 0); };
    return o;
}

// The iterates of 20 majors on the ridge, and the numbers of two of them: the end that is left, and
// the first point after it that is feasible and lower.
struct Path {
    std::vector<Vec> x;
    std::vector<bool> feasible;
    std::size_t end = 0, lower = 0;
};
Path path_of_the_ridge() {
    const Model m = ridge();
    SqpSolver s = solver(near_the_ridge());
    Path p;
    s.set_iteration_callback([&](const IterationEvent &e) {
        p.x.emplace_back(e.x);
        p.feasible.push_back(e.feasibility <= near_the_ridge().common.feasibility_tol);
        return CallbackAction::kContinue;
    });
    SolveBudget budget;
    budget.max_iterations = 20;
    (void)run(s, m, budget);
    while (p.end < p.x.size() && !p.x[p.end].isZero(1e-12)) {
        ++p.end;
    }
    p.lower = p.end;
    while (p.lower < p.x.size() && !(p.feasible[p.lower] && p.x[p.lower](1) < -1e-6)) {
        ++p.lower;
    }
    return p;
}
Solved with_majors(const Model &m, std::size_t majors, SqpOptions o = near_the_ridge()) {
    SolveBudget budget;
    budget.max_iterations = static_cast<Index>(majors);
    return solve(m, o, budget);
}

// Up to the first lower point the end stands, whatever ends the solve, and is returned whole. From
// there on the status says how the solve ended, and the point is the last iterate.
TEST(EndCheck, TheEndStandsUntilALowerPointIsReached) {
    const Path path = path_of_the_ridge();
    ASSERT_GE(path.end, 1u);
    ASSERT_GE(path.lower, path.end + 2);
    ASSERT_LT(path.lower + 1, path.x.size());
    const Solved first = with_majors(ridge(), path.end);
    ASSERT_EQ(first.status, SolveStatus::kOptimal);
    ASSERT_EQ(first.end.asked, 0);
    enum { kLimit, kStopInTheCallback, kStopInAnEvaluation };
    for (const int how : {kLimit, kStopInTheCallback, kStopInAnEvaluation}) {
        for (std::size_t last = path.end; last <= path.lower + 1; ++last) {
            SCOPED_TRACE(testing::Message() << how << " after " << last << " of " << path.lower);
            Model m = ridge();
            SqpSolver s = solver(near_the_ridge());
            StopSource stop;
            SolveBudget budget;
            budget.max_iterations = static_cast<Index>(how == kLimit ? last : 20);
            budget.stop = stop.token();
            if (how == kStopInAnEvaluation) {
                m.on_hessian = [&](const Vec &x) {
                    if (x == path.x[last]) {
                        stop.request_stop();
                    }
                };
            }
            if (how == kStopInTheCallback) {
                s.set_iteration_callback([&](const IterationEvent &e) {
                    return e.x == path.x[last] ? CallbackAction::kStop : CallbackAction::kContinue;
                });
            }
            const Solved r = run(s, m, budget);
            if (last < path.lower) {
                expect_the_same_end(r, first);
                EXPECT_EQ(r.stop_reason, StopReason::kNone);
                EXPECT_EQ(r.end.kept_end_returned, last > path.end);
                EXPECT_EQ(says(r, "found no better end"), last > path.end) << r.message;
                EXPECT_TRUE(says(r, "second order not verified")) << r.message;
                EXPECT_FALSE(says(r, "had an optimal end")) << r.message;
            } else {
                EXPECT_EQ(r.status,
                          how == kLimit ? SolveStatus::kIterationLimit : SolveStatus::kInterrupted);
                EXPECT_EQ(r.x, path.x[last]);
                EXPECT_TRUE(says(r, "had an optimal end with the objective ")) << r.message;
                EXPECT_FALSE(says(r, "second order")) << r.message;
            }
        }
    }
}

// A lower point stays reached: here the last iterate misses the row. The best one is asked for with
// return_best, as on any other solve.
TEST(EndCheck, AfterALowerPointTheOrdinaryRulesHold) {
    const Path path = path_of_the_ridge();
    ASSERT_FALSE(path.feasible[path.lower + 1]);
    SqpOptions o = near_the_ridge();
    o.common.return_best = ReturnBest::kOnLimit;
    const Solved r = with_majors(ridge(), path.lower + 1, o);
    EXPECT_EQ(r.status, SolveStatus::kIterationLimit);
    EXPECT_EQ(r.x, path.x[path.lower]);
}

// The objective is said to fall only if the last step has made it lower than ever: not after a
// rejected one, and not after one that has raised it.
TEST(EndCheck, StillFallingIsSaidOfTheLastStep) {
    const Model m = ridge();
    const Path path = path_of_the_ridge();
    int falls = 0, rests = 0;
    for (std::size_t k = path.lower; k < 20; ++k) {
        const Solved r = with_majors(m, k);
        ASSERT_EQ(r.status, SolveStatus::kIterationLimit);
        ASSERT_EQ(r.history.size(), k + 1);
        bool fell = true;
        for (std::size_t i = path.end; i < k; ++i) {
            fell = fell && r.history[k].f < r.history[i].f;
        }
        EXPECT_EQ(says(r, "still falling"), fell) << k;
        ++(fell ? falls : rests);
    }
    EXPECT_GT(falls, 0);
    EXPECT_GT(rests, 0);
}

// The radius that a warm start gets is the one of the end, also where the solve went on from there
// in a smaller region.
TEST(EndCheck, TheRadiusIsThatOfTheEnd) {
    SqpOptions o = near_the_ridge();
    o.advanced.make_strategy = [] { return std::make_unique<Refuses>(StepVerdict::kReject, 2, 1); };
    const Solved first = with_majors(ridge(), 1, o);
    ASSERT_EQ(first.end.asked, 0);
    const Solved r = with_majors(ridge(), 3, o);
    expect_the_same_end(r, first);
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(r.end.left, 1);
    EXPECT_TRUE(r.end.kept_end_returned);
    EXPECT_EQ(detail::SqpWarmAccess::state(r.sqp_warm_start).tr_radius, 1.0);
    EXPECT_EQ(r.history.back().sqp->trust_radius, 0.5);
}

// So is the width of the funnel. min y + q(x) with x >= -1, from the start of the ridge, where only
// the multiplier -1 makes the Hessian negative. From the end 0 the first step lowers the objective
// and misses the row by 1; the second raises it and meets the row, and for that the funnel closes.
// There the solve converges, at 1/2 and not below 0.
TEST(EndCheck, TheFunnelIsThatOfTheEnd) {
    Model m = ridge();
    const auto row = [](double x) {
        return curve_through({{-1.0, -1.0, 0.0}, {0.0, 0.0, 0.0, 2.0}}, x);
    };
    const auto q = [](double x) {
        return curve_through({{-1.0, -0.5, 1.0}, {0.0, 0.0, 0.0, 1.0}}, x);
    };
    m.f = [=](double x, double y) { return y + q(x).value; };
    m.g = [=](double x, double) { return Model::Pair{q(x).slope, 1.0}; };
    m.h = [=](double x, double) { return std::array{q(x).curvature, 0.0, 0.0}; };
    m.c = {[=](double x, double y) { return y + row(x).value; }};
    m.a = {[=](double x, double) { return Model::Pair{row(x).slope, 1.0}; }};
    m.cxx = {[=](double x, double) { return row(x).curvature; }};
    m.lo(0) = -1.0;
    SqpOptions o = near_the_ridge();
    o.advanced.make_strategy = nullptr;
    const Solved first = with_majors(m, 1, o);
    ASSERT_EQ(first.end.asked, 0);
    double higher = 0.0;
    SqpSolver s = solver(o);
    s.set_iteration_callback([&](const IterationEvent &e) {
        higher = e.f;
        return CallbackAction::kContinue;
    });
    const Solved r = run(s, m);
    EXPECT_EQ(higher, 0.5) << "the premise";
    EXPECT_EQ(r.end.left, 1);
    EXPECT_TRUE(r.end.kept_end_returned);
    expect_the_same_end(r, first);
    EXPECT_GT(detail::SqpWarmAccess::state(r.sqp_warm_start).funnel_width, 0.0);
}

// The ridge from its end 0, with a y^2 in the objective and b y^2 in the row. The step from there
// to (-1, 0) misses the row by 1/2 and is no lower, and its correction ends at (-1, -1/2), where
// the objective is a / 4 - 1/2 and the row is missed by b / 4.
Model corrected_ridge(double a, double b) {
    Model m = ridge();
    m.f = [=](double, double y) { return y + a * y * y; };
    m.g = [=](double, double y) { return Model::Pair{0.0, 1.0 + 2.0 * a * y}; };
    m.h = [=](double, double) { return std::array{0.0, 0.0, 2.0 * a}; };
    m.c = {[=](double x, double y) { return y + ridge_row(x).value + b * y * y; }};
    m.a = {[=](double x, double y) { return Model::Pair{ridge_row(x).slope, 1.0 + 2.0 * b * y}; }};
    m.cyy = 2.0 * b;
    m.start.setZero();
    return m;
}

// And the end has no factors of a later subproblem, and not its active set. After it was left a
// correction is asked for. One is rejected, because its point is higher; the other is taken, but
// its point misses the row, so no lower point is reached. Only the walk leaves factors, and with
// the kernel alone it is not asked, for a correction either.
TEST(EndCheck, TheEndHasNoFactorsOfALaterStep) {
    SqpOptions o = near_the_ridge();
    o.advanced.make_strategy = nullptr;
    for (const bool taken : {false, true}) {
        SCOPED_TRACE(taken);
        const Model m = taken ? corrected_ridge(0.0, 0.25) : corrected_ridge(4.0, 0.0);
        const Solved first = with_majors(m, 1, o);
        ASSERT_EQ(first.status, SolveStatus::kOptimal);
        ASSERT_EQ(first.end.asked, 0);
        const Solved r = with_majors(m, 2, o);
        ASSERT_EQ(r.counters.soc_steps, 1) << "no correction";
        ASSERT_EQ(r.counters.diagnostics.soc_applied, taken ? 1 : 0);
        ASSERT_EQ(r.counters.diagnostics.soc_rejected, taken ? 0 : 1);
        EXPECT_EQ(r.end.left, taken ? 1 : 0);
        expect_the_same_end(r, first);
        EXPECT_EQ(detail::SqpWarmAccess::state(r.sqp_warm_start).hot, nullptr);
    }
}

// Where the correction reaches a lower point on the row, the end is left behind, as after any other
// step.
TEST(EndCheck, ACorrectionCanReachTheLowerPoint) {
    SqpOptions o = near_the_ridge();
    o.advanced.make_strategy = nullptr;
    const Solved r = with_majors(ridge(), 2, o);
    ASSERT_EQ(r.counters.diagnostics.soc_applied, 1) << "no correction was taken";
    EXPECT_EQ(r.end.left, 1);
    EXPECT_FALSE(r.end.kept_end_returned);
    EXPECT_EQ(r.status, SolveStatus::kIterationLimit);
    EXPECT_NEAR(r.x(0), -1.0, 1e-12);
    EXPECT_NEAR(r.x(1), -0.5, 1e-12);
    EXPECT_TRUE(says(r, "had an optimal end with the objective ")) << r.message;
}

// The objective of the end is named in the units of the problem.
TEST(EndCheck, TheEndIsNamedInTheUnitsOfTheProblem) {
    SqpOptions o = near_the_ridge();
    o.row_scaling = true;
    const Solved r = with_majors(ridge(1024.0, 7.0), 20, o);
    ASSERT_NE(r.scaling.objective, 1.0);
    EXPECT_NE(r.status, SolveStatus::kOptimal);
    EXPECT_TRUE(says(r, "had an optimal end with the objective 7,")) << r.message;
}

// The first lower point has no Hessian, and the step to it is taken back: it was not reached.
TEST(EndCheck, AStepThatIsTakenBackHasReachedNothing) {
    const Path path = path_of_the_ridge();
    Model m = ridge();
    m.on_hessian = [&](const Vec &x) { m.spoil = x == path.x[path.lower]; };
    const Solved r = with_majors(m, path.lower + 1);
    EXPECT_EQ(r.counters.nonfinite_step_rollbacks, 1);
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(r.x, path.x[path.end]);
}

// Lower points without a Hessian far down: the solve ends for that reason, with that status.
TEST(EndCheck, AFailureAfterALowerPointIsSaid) {
    Model m = ridge();
    m.on_hessian = [&](const Vec &x) { m.spoil = x(1) < -5.0; };
    const Solved r = with_majors(m, 200);
    EXPECT_NE(r.status, SolveStatus::kOptimal);
    EXPECT_LT(r.f, -1.0);
    EXPECT_TRUE(says(r, "had an optimal end with the objective ")) << r.message;
}

// Lower by less than the share of the promised fall that a second release asks for is not lower.
TEST(EndCheck, ALittleLowerIsNotALowerPoint) {
    SqpOptions o = options();
    o.advanced.make_strategy = [] { return std::make_unique<Refuses>(StepVerdict::kReject, 0); };
    o.trust_region_initial = 0.875;
    const double s = 0.875 * 0.875, per_unit = s * s * (3.0 - 2.0 * s);
    const double level = hill(0.0, HeldBy::kBound, 1.0).f(0.0, 0.875);
    for (const double f : {-1e-5, -1e-3}) { // the step promises 0.38, and the share is 1e-4
        SCOPED_TRACE(f);
        const Solved r = with_majors(hill((f - level) / per_unit, HeldBy::kBound, 1.0), 1, o);
        EXPECT_EQ(r.end.left, 1);
        EXPECT_EQ(r.status, f > -1e-4 ? SolveStatus::kOptimal : SolveStatus::kIterationLimit);
        EXPECT_NEAR(r.f, f > -1e-4 ? 0.0 : f, 1e-12);
    }
}

// x^2/2 - x^2 y^2 + 2 x^4 - y^2/2 + y^4/4: at 0 only y leads down, to the saddle points (0, -1) and
// (0, 1) with -1/4, and there x does. Each end is kept in its turn: a stop before the second step
// is taken leaves the second end, although it was a lower point after the first.
TEST(EndCheck, EachEndIsKeptInItsTurn) {
    Model m;
    m.f = [](double x, double y) {
        const double s = x * x, t = y * y;
        return 0.5 * s - s * t + 2.0 * s * s - 0.5 * t + 0.25 * t * t;
    };
    m.g = [](double x, double y) {
        return Model::Pair{x * (1.0 - 2.0 * y * y + 8.0 * x * x), y * (y * y - 1.0 - 2.0 * x * x)};
    };
    m.h = [](double x, double y) {
        return std::array{1.0 - 2.0 * y * y + 24.0 * x * x, -4.0 * x * y,
                          3.0 * y * y - 1.0 - 2.0 * x * x};
    };
    int trials_there = 0; // at the second end, and the last of them is accepted
    for (const bool stops : {false, true}) {
        SCOPED_TRACE(stops);
        SqpSolver s = solver(options());
        int here = 0;
        s.set_iteration_callback([&](const IterationEvent &e) {
            here += std::abs(e.f + 0.25) < 1e-9 ? 1 : 0;
            return stops && here == trials_there ? CallbackAction::kStop
                                                 : CallbackAction::kContinue;
        });
        const Solved r = run(s, m);
        EXPECT_EQ(r.status, SolveStatus::kOptimal);
        EXPECT_EQ(r.end.left, stops ? 1 : 2);
        EXPECT_GE(r.end.trials, 2);
        EXPECT_EQ(r.end.word, stops ? EndWord::kWayDownLeft : EndWord::kQpPassed);
        if (stops) {
            EXPECT_NEAR(r.f, -0.25, 1e-9);
        } else {
            EXPECT_NEAR(r.f, -0.3125, 1e-10);
            trials_there = here;
        }
    }
}

// (y^2 - x^2)/2 with the row p(x) = 0, where p has the double root 0 and, at -1 and 1, hollows with
// the value 1: the step from 0 ends in a hollow, and the restoration ends "infeasible" there, or
// finds no objective there; or it is stopped on its way. With -y^2/2 in the row the hollow is none
// along y: the second-order check of the restoration refutes it, and no escape is left. The end
// stands, and nothing of the restoration is left.
TEST(EndCheck, AFailedRestorationLeavesTheEnd) {
    enum { kInfeasible, kStopped, kNoObjective, kRefuted };
    for (const int how : {kInfeasible, kStopped, kNoObjective, kRefuted}) {
        SCOPED_TRACE(how);
        bool restores = false;
        Model m;
        m.f = [&](double x, double y) {
            return (how == kNoObjective || how == kRefuted) && restores ? kNan
                                                                        : 0.5 * (y * y - x * x);
        };
        m.g = [](double x, double y) { return Model::Pair{-x, y}; };
        m.h = [](double, double) { return std::array{-1.0, 0.0, 1.0}; };
        m.cyy = how == kRefuted ? -1.0 : 0.0;
        m.c = {[&](double x, double y) {
            return x * x * (4.0 + x * x * (-5.0 + 2.0 * x * x)) + 0.5 * m.cyy * y * y;
        }};
        m.a = {[&](double x, double y) {
            return Model::Pair{x * (8.0 + x * x * (-20.0 + 12.0 * x * x)), m.cyy * y};
        }};
        m.cxx = {[](double x, double) { return 8.0 + x * x * (-60.0 + 60.0 * x * x); }};
        m.equality = true;
        SqpOptions o = options();
        o.trust_region_initial = how == kStopped ? 0.625 : 1.0; // on the way to the hollow
        o.advanced.max_restoration_escapes = 0;
        o.advanced.make_strategy = [] {
            return std::make_unique<Refuses>(StepVerdict::kRestore, 1000, 1);
        };
        SqpSolver s = solver(o);
        const auto watch = [&](const IterationEvent &e) {
            restores = restores || e.recovering;
            return how == kStopped && restores ? CallbackAction::kStop : CallbackAction::kContinue;
        };
        s.set_iteration_callback(watch, kDefaultIterationPayload,
                                 CallbackScope::kIncludeRestoration);
        const Solved r = run(s, m);
        EXPECT_TRUE(restores);
        EXPECT_EQ(r.counters.diagnostics.restoration_second_order_refuted_stops,
                  how == kRefuted ? 1 : 0);
        EXPECT_EQ(r.end.left, 1);
        EXPECT_EQ(r.status, SolveStatus::kOptimal);
        EXPECT_EQ(r.x, m.start);
        EXPECT_EQ(r.f, 0.0);
        EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kNotRun);
        EXPECT_FALSE(r.returned_pre_restoration_point);
        EXPECT_EQ(r.message.substr(r.message.size() - 13), "another point") << r.message;
    }
}

// The first step ends where there is no gradient, and the least radius forbids a shorter one. The
// end stands, and its measurement with it.
TEST(EndCheck, AnUnmeasurableRestLeavesTheEnd) {
    for (const int kind : {0, 1, 2, 3}) {
        SCOPED_TRACE(kind);
        const bool raises = kind % 2 == 1;
        Model m = saddle();
        const auto g = m.g;
        m.g = [=](double x, double y) {
            if (y != 0.0 && raises) {
                throw EvaluationError("not here");
            }
            return y != 0.0 ? Model::Pair{kNan, kNan} : g(x, y);
        };
        SqpOptions o = options();
        o.trust_region_min = 0.75;
        o.row_scaling = kind >= 2;
        const Solved r = solve(m, o);
        EXPECT_EQ(r.end.left, 1);
        EXPECT_EQ(r.status, SolveStatus::kOptimal);
        EXPECT_EQ(r.x, m.start);
        EXPECT_EQ(r.f, 0.0);
        EXPECT_EQ(r.stationarity, 0.0);
        EXPECT_FALSE(says(r, "measure")) << r.message;
    }
}

// A stop while the check is asked does not take the end back either.
TEST(EndCheck, AStopDuringTheCheckLeavesTheEnd) {
    Model m = bowl();
    const Solved sound = solve(m);
    StopSource stop;
    m.on_hessian = [&](const Vec &x) {
        if (x == sound.x) {
            stop.request_stop();
        }
    };
    SolveBudget budget;
    budget.stop = stop.token();
    const Solved r = solve(m, options(), budget);
    expect_the_same_end(r, sound);
    EXPECT_EQ(r.iterations, sound.iterations);
    EXPECT_EQ(r.history.size(), sound.history.size());
    EXPECT_EQ(r.end.passed, 0);
    EXPECT_EQ(r.end.word, EndWord::kNotVerified);
    EXPECT_TRUE(says(r, "second order not verified")) << r.message;
}

// (x - 3/2)^2/2 + y^2/2 with x <= 1/2 and the rows y = 0 and y + x^2 (x - 1/2) = 0. Their gradients
// are the same at the start and not at the end (1/2, 0), so the build at the end changes the rows
// of the subproblem and drops the seed. A stop in that build returns the end with its own.
TEST(EndCheck, AStopWhereTheRowsChangeLeavesTheEnd) {
    Model m;
    m.f = [](double x, double y) { return 0.5 * ((x - 1.5) * (x - 1.5) + y * y); };
    m.g = [](double x, double y) { return Model::Pair{x - 1.5, y}; };
    m.h = [](double, double) { return std::array{1.0, 0.0, 1.0}; };
    m.c = {[](double, double y) { return y; },
           [](double x, double y) { return y + x * x * (x - 0.5); }};
    m.a = {[](double, double) { return Model::Pair{0.0, 1.0}; },
           [](double x, double) { return Model::Pair{x * (3.0 * x - 1.0), 1.0}; }};
    m.cxx = {[](double, double) { return 0.0; }, [](double x, double) { return 6.0 * x - 1.0; }};
    m.equality = true;
    m.up(0) = 0.5;
    const Solved sound = with_majors(m, 1, options());
    ASSERT_EQ(sound.status, SolveStatus::kOptimal);
    ASSERT_EQ(sound.equality_basis.split_changes, 0);
    StopSource stop;
    m.on_hessian = [&](const Vec &x) {
        if (x == sound.x) {
            stop.request_stop();
        }
    };
    SolveBudget budget;
    budget.stop = stop.token();
    const Solved r = solve(m, options(), budget);
    EXPECT_EQ(r.equality_basis.split_changes, 1);
    EXPECT_EQ(r.end.word, EndWord::kNotVerified);
    expect_the_same_end(r, sound);
}

// The check buys a subproblem. With a limit that is reached, or a stop that is asked for, it is not
// begun, and the end stands.
TEST(EndCheck, NotBeyondALimit) {
    const Model m = saddle();
    StopSource stop;
    stop.request_stop();
    const std::vector<std::function<void(SqpOptions &, SolveBudget &)>> limits{
        [](SqpOptions &o, SolveBudget &) { o.common.max_factorizations = 0; },
        [](SqpOptions &o, SolveBudget &) { o.common.time_limit_seconds = 1e-9; },
        [&](SqpOptions &, SolveBudget &b) { b.stop = stop.token(); },
    };
    for (std::size_t k = 0; k < limits.size(); ++k) {
        SCOPED_TRACE(k);
        SqpOptions o = options();
        SolveBudget budget;
        limits[k](o, budget);
        const Solved r = solve(m, o, budget);
        EXPECT_EQ(r.status, SolveStatus::kOptimal);
        EXPECT_EQ(r.x, m.start);
        EXPECT_EQ(r.end.asked, 0);
        EXPECT_EQ(r.end.word, EndWord::kNotVerified);
    }
}

// x^4/4 - x^2/2 over y >= 0, which nothing moves: at 0 the kernel cannot certify an answer, and it
// has seen the way down along x.
TEST(EndCheck, ACertificateIsNotNeededToLeave) {
    Model m;
    m.f = [](double x, double) { return 0.25 * x * x * x * x - 0.5 * x * x; };
    m.g = [](double x, double) { return Model::Pair{x * x * x - x, 0.0}; };
    m.h = [](double x, double) { return std::array{3.0 * x * x - 1.0, 0.0, 0.0}; };
    m.lo << -kInf, 0.0;
    const Solved r = solve(m);
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_NEAR(r.f, -0.25, 1e-10);
    EXPECT_EQ(r.end.left, 1);
    EXPECT_EQ(r.end.word, EndWord::kDiagonalNotAsked);
}

// min y on y = -p(x) from (0, 1/2), where p has the least value 0 at 0: a maximum along the row.
// The first step ends there. The one along the row, to x = -1 or 1, is accepted, and the row, which
// has the slope that leads back, brings the solve to the same point. It does not leave it again:
// the objective there is not lower than when it was left.
TEST(EndCheck, TheSameEndIsNotLeftTwice) {
    const auto p = [](double x) {
        return curve_through({{-1.0, -0.5, 0.5}, {0.0, 0.0, 0.0, 2.0}, {1.0, -0.5, -0.5}}, x);
    };
    Model m;
    m.f = [](double, double y) { return y; };
    m.g = [](double, double) { return Model::Pair{0.0, 1.0}; };
    m.h = [](double, double) { return std::array{0.0, 0.0, 0.0}; };
    m.c = {[=](double x, double y) { return y + p(x).value; }};
    m.a = {[=](double x, double) { return Model::Pair{p(x).slope, 1.0}; }};
    m.cxx = {[=](double x, double) { return p(x).curvature; }};
    m.equality = true;
    m.start << 0.0, 0.5;
    const Solved r = solve(m, near_the_ridge());
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_TRUE(r.x.isZero(1e-12));
    EXPECT_EQ(r.end.left, 1);
    EXPECT_EQ(r.end.withheld, 1);
    EXPECT_EQ(r.end.word, EndWord::kWayDownLeft);
    EXPECT_TRUE(says(r, "found a way down by negative curvature")) << r.message;
}

// The mode that takes every step unseen, and goes back to its best iterate when the steps do not
// lead anywhere, is over once an end was left: its best iterate would be that end. In small steps
// the way down is long.
TEST(EndCheck, AfterALeftEndAWarmStartIsNoOtherSolve) {
    const Model m = saddle();
    SqpOptions o = options();
    o.trust_region_initial = 1.0 / 1024.0;
    SqpSolver walk = solver(o, false);
    const Solved at = run(walk, m);
    ASSERT_EQ(at.x, m.start);
    o.advanced.warm_full_step = true;
    SqpSolver s = solver(o);
    const Solved r = run(s, m, at.sqp_warm_start);
    ASSERT_EQ(r.counters.start_level_used, StartLevel::kWarm);
    EXPECT_EQ(r.end.left, 1);
    EXPECT_NEAR(r.f, -0.25, 1e-10);
}

// A stop that is asked for before the check buys no Hessian for it.
TEST(EndCheck, AStopBeforeTheCheckBuysNothing) {
    Model m = bowl();
    const Vec end = solve(m).x;
    StopSource stop;
    const auto g = m.g;
    m.g = [&](double x, double y) {
        if (x == end(0) && y == end(1)) {
            stop.request_stop();
        }
        return g(x, y);
    };
    int hessians = 0;
    m.on_hessian = [&](const Vec &x) { hessians += x == end ? 1 : 0; };
    SolveBudget budget;
    budget.stop = stop.token();
    const Solved r = solve(m, options(), budget);
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(r.x, end);
    EXPECT_EQ(hessians, 0);
}

// The guess of the active set for the first subproblem of a cold solve is not made for the check,
// which would not read it.
TEST(EndCheck, NoCrashBasisForTheCheck) {
    SqpOptions o = options();
    o.advanced.crash_basis = true;
    const Solved r = solve(hill(-1.0, HeldBy::kInequality, 1.0), o,
                           WarmStart::seed(problem_ref(hill(-1.0, HeldBy::kInequality, 1.0)),
                                           Vec::Zero(2), Vec::Ones(1), Vec::Zero(2)));
    EXPECT_EQ(r.end.left, 1);
    EXPECT_EQ(r.counters.diagnostics.crash_seeded_rows, 0);
}

// -5e13 y^2 between bounds at 1e-12: the way down is shorter than what counts as a step, although
// its fall of 5e-11 could be seen.
TEST(EndCheck, AZeroStepIsNone) {
    Model m = saddle();
    m.f = [](double x, double y) { return 0.5 * x * x - 5e13 * y * y; };
    m.g = [](double x, double y) { return Model::Pair{x, -1e14 * y}; };
    m.h = [](double, double) { return std::array{1.0, 0.0, -1e14}; };
    m.lo(1) = -1e-12;
    m.up(1) = 1e-12;
    const Solved r = solve(m);
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(r.end.asked, 1);
    EXPECT_EQ(r.end.trials, 0);
}

// A warm start brings the radius of the last solve, and a mode that takes every step unseen. The
// check asks in the region of a new solve, and its steps are judged.
TEST(EndCheck, AWarmStartIsCheckedLikeAnyOther) {
    SqpOptions small = options();
    small.trust_region_initial = 1.0 / 64.0;
    SqpOptions o = options();
    o.advanced.warm_full_step = true;
    o.trust_region_min = 1e-3; // below it a step is not worth a trial, and rounding decides
    for (const bool fails : {false, true}) {
        SCOPED_TRACE(fails);
        const Model m = fails ? parabolas() : saddle();
        SqpSolver walk = solver(small, false);
        const Solved at = fails ? run(walk, m, weight_on_the_second_row(m)) : run(walk, m);
        ASSERT_EQ(at.x, m.start);
        SqpSolver s = solver(o);
        const Solved r = run(s, m, at.sqp_warm_start);
        ASSERT_EQ(r.counters.start_level_used, StartLevel::kWarm);
        EXPECT_EQ(r.status, SolveStatus::kOptimal);
        EXPECT_EQ(r.end.left, fails ? 0 : 1);
        EXPECT_NEAR(r.f, fails ? 0.0 : -0.25, 1e-10);
        ASSERT_FALSE(r.history.empty());
        EXPECT_EQ(r.history.front().sqp->trust_radius, o.trust_region_initial);
    }
}

// ---- the end and what the driver does with its iterates -----------------------------------------

// saddle() with the price 1e3 of x >= 0, from a start beside that bound: x is moved onto it, and
// the point passes there. The end is checked like any other. The message speaks of the move only
// where the point it was made at is returned: no step is accepted, or the solve comes back to it
// from the higher minimum of hill().
TEST(EndCheck, TheNoteOfAMoveBelongsToItsEnd) {
    enum { kLeaves, kStays, kComesBack };
    for (const int how : {kLeaves, kStays, kComesBack}) {
        SCOPED_TRACE(how);
        Model m = how == kComesBack ? hill(0.25, HeldBy::kBound, 1.0) : saddle();
        m.f = [f = m.f](double x, double y) { return f(x, y) + 1e3 * x; };
        m.g = [g = m.g](double x, double y) { return Model::Pair{g(x, y)[0] + 1e3, g(x, y)[1]}; };
        m.lo(0) = 0.0;
        m.start << 4e-7, 0.0;
        SqpOptions o = options();
        if (how != kLeaves) {
            const int refusals = how == kStays ? 1000 : 0;
            o.advanced.make_strategy = [=] {
                return std::make_unique<Refuses>(StepVerdict::kReject, refusals);
            };
        }
        const Solved r = solve(m, o);
        EXPECT_EQ(r.status, SolveStatus::kOptimal);
        EXPECT_EQ(r.x(0), 0.0);
        EXPECT_NEAR(r.f, how == kLeaves ? -0.25 : 0.0, 1e-10);
        EXPECT_EQ(r.end.left, how == kStays ? 0 : 1);
        EXPECT_EQ(r.end.kept_end_returned, how == kComesBack);
        EXPECT_EQ(says(r, "moved onto"), how != kLeaves) << r.message;
    }
}

// hill() in y and 1e3 x w(y) with x >= 0, where w is 0 at y = 0 and 1 at y = -1 and 1. From the
// saddle point (4e-7, 0) the step leads to one of these, and there x has the price 1e3. The
// objective is higher there than at the end by 3e-4; with x moved onto its bound it is lower by
// 1e-4, more than the share of the promised fall that counts. So that is a lower point, and when it
// loses its word in the last measurement the first end is not the answer.
TEST(EndCheck, AMoveCanReachTheLowerPoint) {
    Model m = hill(-1e-4, HeldBy::kBound, 1.0);
    m.f = [f = m.f](double x, double y) { return f(0.0, y) + 1e3 * x * y * y * (2.0 - y * y); };
    m.g = [g = m.g](double x, double y) {
        return Model::Pair{1e3 * y * y * (2.0 - y * y), g(0.0, y)[1] + 4e3 * x * y * (1.0 - y * y)};
    };
    m.h = [h = m.h](double x, double y) {
        return std::array{0.0, 4e3 * y * (1.0 - y * y),
                          h(0.0, y)[2] + 4e3 * x * (1.0 - 3.0 * y * y)};
    };
    m.start << 4e-7, 0.0;
    SqpOptions o = options();
    o.row_scaling = true;
    o.trust_region_initial = 1.0;
    o.advanced.make_strategy = [] { return std::make_unique<Refuses>(StepVerdict::kReject, 0); };
    const Solved sound = solve(m, o);
    ASSERT_EQ(sound.status, SolveStatus::kOptimal);
    ASSERT_EQ(sound.x(0), 0.0);
    ASSERT_EQ(sound.end.left, 1);
    EXPECT_NEAR(sound.f, -1e-4, 1e-12);
    bool gone = false;
    m.on_hessian = [&](const Vec &x) { gone = x == sound.x; };
    m.g = [&, g = m.g](double x, double y) { return gone ? Model::Pair{kNan, kNan} : g(x, y); };
    const Solved r = solve(m, o);
    EXPECT_EQ(r.x, sound.x);
    EXPECT_NE(r.status, SolveStatus::kOptimal);
    EXPECT_TRUE(says(r, "had an optimal end with the objective 0,")) << r.message;
}

// -x^2/2 + y^2/2 with a row that is 0 up to x = 1 and has a hollow of the value 1 at x = 2. The
// first step from the saddle point ends at 1, feasible and lower; the second in the hollow, where
// the restoration finds no way out. That is no proof that the problem has no feasible point.
TEST(EndCheck, AfterALowerPointTheProblemIsNotInfeasible) {
    const auto beyond = [](double x) { return std::max(std::abs(x) - 1.0, 0.0); };
    Model m;
    m.f = [](double x, double y) { return 0.5 * (y * y - x * x); };
    m.g = [](double x, double y) { return Model::Pair{-x, y}; };
    m.h = [](double, double) { return std::array{-1.0, 0.0, 1.0}; };
    m.c = {[=](double x, double) {
        const double s = beyond(x) * beyond(x);
        return s * (4.0 + s * (-5.0 + 2.0 * s));
    }};
    m.a = {[=](double x, double) {
        const double t = beyond(x), s = t * t;
        return Model::Pair{std::copysign(t * (8.0 + s * (-20.0 + 12.0 * s)), x), 0.0};
    }};
    m.cxx = {[=](double x, double) {
        const double s = beyond(x) * beyond(x);
        return s == 0.0 ? 0.0 : 8.0 + s * (-60.0 + 60.0 * s);
    }};
    m.equality = true;
    SqpOptions o = options();
    o.trust_region_initial = 1.0;
    o.trust_region_max = 1.0;
    o.advanced.make_strategy = [] {
        return std::make_unique<Refuses>(StepVerdict::kRestore, 1000, 2);
    };
    const Solved r = solve(m, o);
    EXPECT_EQ(r.end.left, 1);
    EXPECT_GE(r.counters.restoration_entries, 1);
    EXPECT_EQ(r.status, SolveStatus::kStalled) << r.message;
    EXPECT_FALSE(r.infeasibility_certified);
    EXPECT_TRUE(
        says(r, "had an optimal end with the objective 0,") ||
        (hven::test_support::kSaferFast && says(r, "had an optimal end with the objective -0,")))
        << r.message;
}

// After every number of iterations, and with a row that the scaling makes small: the point is the
// end, with the word, or else the best one that was reached, which is feasible in the caller's
// units and lower than the end.
TEST(EndCheck, OnePointIsReturnedInTheUnitsOfTheProblem) {
    int ends = 0, lower = 0;
    for (const double factor : {1.0, 1e4}) {
        const Model m = ridge(1024.0, 7.0, factor);
        for (std::size_t majors = 1; majors <= 20; ++majors) {
            SCOPED_TRACE(testing::Message() << factor << " after " << majors);
            SqpOptions o = near_the_ridge();
            o.row_scaling = true;
            o.common.return_best = ReturnBest::kOnLimit;
            const Solved r = with_majors(m, majors, o);
            if (r.end.asked == 0) {
                continue;
            }
            if (r.status == SolveStatus::kOptimal) {
                EXPECT_TRUE(r.x.isZero(1e-12));
                EXPECT_NEAR(r.f, 7.0, 1e-9);
                EXPECT_FALSE(r.returned_best_iterate);
                ++ends;
                continue;
            }
            EXPECT_EQ(r.status, SolveStatus::kIterationLimit);
            EXPECT_TRUE(r.returned_best_iterate);
            EXPECT_LT(r.f, 7.0);
            EXPECT_LE(r.feasibility, o.common.feasibility_tol);
            EXPECT_TRUE(says(r, "had an optimal end with the objective 7,")) << r.message;
            ++lower;
        }
    }
    EXPECT_GT(ends, 0);
    EXPECT_GT(lower, 0);
}

// x^2/2 - y^2/2 + y^4/4 with 0 <= x + y + 2 <= 1e19.
struct SaddleWithADistantBound final : Nlp {
    NlpDimensions dimensions() const override { return {2, 1, 2, 2}; }
    void bounds(VecRef xl, VecRef xu, VecRef gl, VecRef gu) const override {
        xl.setConstant(-kInf);
        xu.setConstant(kInf);
        gl[0] = 0.0;
        gu[0] = 1e19;
    }
    double eval_f(ConstVecRef x) const override { return saddle().f(x[0], x[1]); }
    void eval_grad_f(ConstVecRef x, VecRef out) const override {
        const Model::Pair g = saddle().g(x[0], x[1]);
        out << g[0], g[1];
    }
    void eval_g(ConstVecRef x, VecRef out) const override { out[0] = x[0] + x[1] + 2.0; }
    void jacobian_structure(IndexVecRef r, IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void eval_jacobian(ConstVecRef, VecRef out) const override { out.setOnes(); }
    void hessian_structure(IndexVecRef r, IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(ConstVecRef x, double s, ConstVecRef, VecRef out) const override {
        out << s, s * (3.0 * x[1] * x[1] - 1.0);
    }
    std::string name() const override { return "SaddleWithADistantBound"; }
};

// The row values of an end are the problem's own although the last evaluation was at a trial point
// (SolveResult::g). Formed again from g(x) - 1e19 the value 2 would be 0.
TEST(EndCheck, AKeptEndHasTheProblemsOwnRowValues) {
    SqpOptions o = options();
    o.advanced.make_strategy = [] { return std::make_unique<Refuses>(StepVerdict::kReject, 1000); };
    SqpSolver s = solver(o);
    Problem problem(std::make_shared<SaddleWithADistantBound>());
    const SqpResult r = s.solve(problem, Vec::Zero(2));
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_GE(detail::SqpSolverAccess::impl(s).kernel_counts().end.trials, 2);
    EXPECT_TRUE(r.x.isZero(0.0));
    ASSERT_EQ(r.g.size(), 1);
    EXPECT_EQ(r.g[0], 2.0);
}

// 2 x^2 + x y - y^2/2 + 9 x + y/2 - 2^-34 y with -2 x <= 3 and -2 <= y <= -1.
struct WeakBoundAtASaddle final : Nlp {
    NlpDimensions dimensions() const override { return {2, 1, 1, 3}; }
    void bounds(VecRef xl, VecRef xu, VecRef gl, VecRef gu) const override {
        xl << -kInf, -2.0;
        xu << kInf, -1.0;
        gl[0] = -kInf;
        gu[0] = 3.0;
    }
    double eval_f(ConstVecRef x) const override {
        return 2.0 * x[0] * x[0] + x[0] * x[1] - 0.5 * x[1] * x[1] + 9.0 * x[0] +
               (0.5 - 0x1p-34) * x[1];
    }
    void eval_grad_f(ConstVecRef x, VecRef out) const override {
        out << 4.0 * x[0] + x[1] + 9.0, x[0] - x[1] + 0.5 - 0x1p-34;
    }
    void eval_g(ConstVecRef x, VecRef out) const override { out[0] = -2.0 * x[0]; }
    void jacobian_structure(IndexVecRef r, IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_jacobian(ConstVecRef, VecRef out) const override { out << -2.0; }
    void hessian_structure(IndexVecRef r, IndexVecRef c) const override {
        r << 0, 1, 1;
        c << 0, 0, 1;
    }
    void eval_hessian(ConstVecRef, double s, ConstVecRef, VecRef out) const override {
        out << 4.0 * s, s, -s;
    }
    std::string name() const override { return "WeakBoundAtASaddle"; }
};

// (-1.5, -1) with the price 1 of the row passes the first-order test. The bound y <= -1 has a price
// there that is no more than rounding could make, and below y = -1 the objective soon falls, by 1/2
// in all. Such a price is within the limit of the kernel, which leaves the bound; the solve ends at
// y = -2.
TEST(EndCheck, ABoundWithAPriceOfRoundingSizeIsLeft) {
    Problem problem(std::make_shared<WeakBoundAtASaddle>());
    SqpSolver s = solver(options());
    const Vec x = Vec{{-1.5, -1.0}};
    const SqpResult r =
        s.solve(problem, x, WarmStart::seed(problem, x, Vec::Constant(1, 1.0), Vec::Zero(2)));
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_NEAR(r.x[0], -1.5, 1e-9);
    EXPECT_EQ(r.x[1], -2.0);
    EXPECT_EQ(r.message.find("second order not verified"), std::string::npos) << r.message;
}

// min y - y^2 / 2 - x^4 over 0 <= y <= 1 and x <= 1 from (0, 0), which is a maximum along x. Slope
// and curvature are 0 there, so x is in no term of the subproblem, and the kernel certifies the
// point without it: that says nothing of x, at its bound 0 or between two bounds. The subproblem of
// a variable that is in no term of the problem looks the same.
TEST(EndCheck, AVariableThatTheSubproblemDoesNotSeeVerifiesNothing) {
    for (const double quartic : {1.0, 0.0}) {
        for (const double lower : {0.0, -1.0}) {
            SCOPED_TRACE(quartic);
            SCOPED_TRACE(lower);
            Model m;
            m.f = [=](double x, double y) { return y - 0.5 * y * y - quartic * x * x * x * x; };
            m.g = [=](double x, double y) {
                return Model::Pair{-4.0 * quartic * x * x * x, 1.0 - y};
            };
            m.h = [=](double x, double) { return std::array{-12.0 * quartic * x * x, 0.0, -1.0}; };
            m.lo = Vec{{lower, 0.0}};
            m.up = Vec::Ones(2);
            const Solved r = solve(m);
            EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
            EXPECT_EQ(r.x, m.start);
            EXPECT_EQ(r.end.asked, 1);
            EXPECT_EQ(r.end.word, EndWord::kNotVerified);
            EXPECT_TRUE(says(r, "second order not verified")) << r.message;
        }
    }
}

// min 100 u v + v^2 / 2 - 1e-7 v over u >= 0 from (0, 0), an end within the tolerance. The step to
// v = 1e-7 gives the bound of u a price, and the subproblem is certified. Its u has an entry of H
// off the diagonal and no other term. The word does not depend on which of the two comes first.
TEST(EndCheck, AVariableWithAnEntryOffTheDiagonalAloneLeavesTheWord) {
    for (const bool first : {true, false}) {
        SCOPED_TRACE(first);
        Model m;
        m.f = [=](double x, double y) {
            const double v = first ? y : x;
            return 100.0 * x * y + 0.5 * v * v - 1e-7 * v;
        };
        m.g = [=](double x, double y) {
            return first ? Model::Pair{100.0 * y, 100.0 * x + y - 1e-7}
                         : Model::Pair{100.0 * y + x - 1e-7, 100.0 * x};
        };
        m.h = [=](double, double) {
            return first ? std::array{0.0, 100.0, 1.0} : std::array{1.0, 100.0, 0.0};
        };
        m.lo(first ? 0 : 1) = 0.0;
        const Solved r = solve(m);
        EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_EQ(r.x, m.start);
        EXPECT_EQ(r.end.asked, 1);
        EXPECT_EQ(r.end.word, EndWord::kQpPassed);
        EXPECT_FALSE(says(r, "second order not verified")) << r.message;
    }
}

// min y - y^2 / 2 from (1/2, 1/2), where x is in the row x <= y, or x = y, and in nothing else: the
// row and the bound x >= 1/2 hold the point, both with the price 1/2. And at y = 0 with x fixed at
// 0: it cannot move, whatever its term is. Both ends are certified.
TEST(EndCheck, AVariableInARowAloneOrFixedLeavesTheWord) {
    for (int where = 0; where < 3; ++where) {
        SCOPED_TRACE(where);
        Model m;
        m.f = [](double, double y) { return y - 0.5 * y * y; };
        m.g = [](double, double y) { return Model::Pair{0.0, 1.0 - y}; };
        m.h = [](double, double) { return std::array{0.0, 0.0, -1.0}; };
        m.lo = Vec::Zero(2);
        m.up = Vec{{where == 2 ? 0.0 : 1.0, 1.0}};
        if (where < 2) {
            m.c = {[](double x, double y) { return x - y; }};
            m.a = {[](double, double) { return Model::Pair{1.0, -1.0}; }};
            m.cxx = {[](double, double) { return 0.0; }};
            m.equality = where == 1;
            m.lo(0) = 0.5;
            m.start = Vec{{0.5, 0.5}};
        }
        const Solved r = solve(m);
        EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_EQ(r.x, m.start);
        EXPECT_EQ(r.end.asked, 1);
        EXPECT_EQ(r.end.word, EndWord::kQpPassed);
        EXPECT_FALSE(says(r, "second order not verified")) << r.message;
    }
}

// The multiplier of the row x <= 1e12 + 5e-10 that the subproblem gives is short by 5e-4, and x
// does not move under its step: the solve estimates the prices again and passes. `cycles`: with a
// second variable that goes between 1 and the double below it, so that this happens only when a
// subproblem comes up again. The Hessian is declared convex, and only the check sees that the last
// variable is at a maximum.
struct FittedPrices final : NlpModel {
    explicit FittedPrices(bool cycles) : cycles_(cycles) {}
    Index n() const override { return 3; }
    Index me() const override { return 0; }
    Index mi() const override { return 1; }
    double eval_f(const Vec &x) const override {
        const double s = x(2) * x(2);
        return -1e-2 * (x(0) - 1e12) - 0.5 * s + 0.25 * s * s;
    }
    Vec eval_grad(const Vec &x) const override {
        const double pull = !cycles_ ? 0.0 : x(1) >= 1.0 ? 0x1p-20 : -0x1p-20;
        return (Vec(3) << -1e-2, pull, x(2) * (x(2) * x(2) - 1.0)).finished();
    }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &x) const override {
        const volatile double offset = x(0) - 1e12;
        return Vec::Constant(1, static_cast<double>(offset) - 5e-10);
    }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 3); }
    SpMatRM eval_jac_i(const Vec &) const override {
        SpMatRM a(1, 3);
        a.insert(0, 0) = 1.0;
        a.makeCompressed();
        return a;
    }
    SpMatRM eval_hess(const Vec &x, double s, const Vec &, const Vec &) const override {
        SpMatRM h(3, 3);
        h.insert(0, 0) = s * 1e6;
        h.insert(1, 1) = s * 0x1p33;
        h.insert(2, 2) = s * (3.0 * x(2) * x(2) - 1.0);
        h.makeCompressed();
        return h;
    }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return (Vec(3) << 1e12, 1.0, 0.0).finished(); }

  private:
    bool cycles_;
    Vec lo_ = Vec::Constant(3, -kInf), up_ = Vec::Constant(3, kInf);
};
TEST(EndCheck, AnEndByFittedPricesIsChecked) {
    for (const bool cycles : {false, true}) {
        SCOPED_TRACE(cycles);
        SqpOptions o = options();
        o.qp.hessian_known_convex = true;
        const Solved r = solve(FittedPrices(cycles), o);
        EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_GE(r.counters.diagnostics.experimental.get("sqp.standing_price_fit_adoptions"), 1);
        EXPECT_GE(r.end.left, 1);
        EXPECT_NEAR(std::abs(r.x(2)), 1.0, 1e-6);
    }
}

// The subproblem of a check is solved before the list of the subproblems that were asked is read,
// and it is not one of them. Here one stands in the list as the check at the fitted end finds a way
// down; no step is accepted, and so no main subproblem comes after it. The list would count the
// check as its second.
TEST(EndCheck, ACheckIsNoAskedSubproblem) {
    SqpOptions o = options();
    o.qp.hessian_known_convex = true;
    o.advanced.make_strategy = [] { return std::make_unique<Refuses>(StepVerdict::kReject, 1000); };
    const Solved r = solve(FittedPrices(false), o);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_EQ(r.x(2), 0.0);
    EXPECT_GE(r.end.trials, 2);
    const auto &counters = r.counters.diagnostics.experimental;
    EXPECT_EQ(counters.get("sqp.standing_price_fit_adoptions"), 1);
    EXPECT_FALSE(counters.written("sqp.unjudged_qp_list_peak"));
}

#endif

} // namespace
