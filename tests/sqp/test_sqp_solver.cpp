// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The SQP driver: the full-step skeleton and the trust-region major loop
// built on it.
//
// Seven batteries:
//
//   SqpSolverContract.*     -- the pieces the later tasks build on, pinned
//                              directly: build_subproblem's linearization,
//                              evaluate_kkt's reduced stationarity measure
//                              (including its NON-FINITE handling and the
//                              activity tolerance), the trust region's
//                              CENTER, the per-major model-evaluation
//                              budget, option/start-point validation, the
//                              two history shapes, and the zero-subproblem
//                              path.
//   SqpSolverEquality.*     -- (a) quadratic convergence. HS7 from inside its
//                              region of attraction converges in 7 majors
//                              with the last-three KKT residuals contracting
//                              quadratically; HS6/HS7 from their PUBLISHED
//                              start points converge too, less tidily.
//   SqpSolverBounds.*       -- (b) HS1/HS3/HS5 to their cited f*, each with
//                              an in-test KKT self-check against the MODEL's
//                              gradients at the returned point (the NLP
//                              analogue of test_scale_smoke.cpp's
//                              self_check_kkt, which does the same for a QP).
//   SqpSolverWarmStart.*    -- (c) warm QP seeding: late majors cost <= 2
//                              minor iterations, and the SAME subproblems
//                              solved cold cost strictly more.
//   SqpSolverGlobalization.* -- WAS "what full-step SQP does not do" (the
//                              evidence that motivated the funnel). The
//                              trust-region loop turned each of those
//                              measurements into its successor: the
//                              funnel's actual guarantees on the same
//                              fixtures, the HS5 cycle now converging, and
//                              the kInfeasible propagation branch re-pinned
//                              on a genuinely inconsistent NLP.
//   SqpSolverTrustRegion.*  -- the trust-region loop proper: the
//                              predicted-decrease formula, rejection +
//                              hot-started retry, radius growth and its
//                              ceiling, the rejection count the funnel's
//                              restoration gate reads, and strategy
//                              pluggability.
//   SqpSolverQpFailure.*    -- a subproblem that FAILED but returned a
//                              usable iterate is a rejected step, not an
//                              abort -- the retryability predicate itself,
//                              the shrink-retry on kNumericalError and on
//                              kIterationLimit, the one-shot bound that still
//                              propagates a repeated failure, and the mix of
//                              routed vs judged evidence the funnel's
//                              restoration gate ends up reading.
//   SqpSolverSoc.*          -- the second-order correction. The
//                              classic Maratos fixture defeated (fewer majors
//                              WITH the correction than without, on the exact
//                              same problem -- the delta IS the test), the
//                              gate that keeps it from firing when h did not
//                              increase, and the routed-QP-failure path that
//                              never reaches it at all.
//   SqpSolverElastic.*      -- the elastic tier. The augmented
//                              subproblem's construction unit-tested away
//                              from any engine (which rows are relaxed, both
//                              slack signs, the zero H block, the folded
//                              window), the exact-penalty recovery of a
//                              FEASIBLE QP's own solution (the structural
//                              coverage of the false-kInfeasible
//                              carry-forward), a constructed feasible NLP
//                              with an inconsistent linearization at its
//                              start point converging anyway, the tier's
//                              idleness on every clean fixture, and the
//                              bounded rho ladder ending in the restoration
//                              signal.
//   SqpSolverAdaptiveMu.*   -- the KKT-residual-driven dual_mu schedule.
//                              A badly-scaled equality row (ported from
//                              test_eqp_solve.cpp's refinement fixture)
//                              recovering 1e-9-relative accuracy where a
//                              fixed engine-default mu plateaus at a much
//                              looser one; the recorded schedule's own
//                              monotonicity/quantization plus the
//                              hot-start reuse the quantization is FOR
//                              (a run of cross-major reuses at one held
//                              decade); and the lever's idleness when
//                              disabled, byte-compared against the schedule
//                              never having existed.
//   SqpSolverDiagnostics.*  -- the formalized per-major history contract
//                              (the length invariant, and every field the
//                              contract names -- KKT residual, h, f,
//                              Delta, verdict, QP counters -- populated on
//                              every row), the fmt-based iteration printer,
//                              and the Ledger's SqpSolveRecord (one aggregate
//                              record per driver solve, with the QP-level
//                              SolveRecord entries from that same driver's
//                              internal engine still landing in the same
//                              Ledger when both are attached).
//
// EVERY ITERATION COUNT IN THIS FILE IS AN OBSERVATION ON THIS MACHINE, and
// the assertions are deliberately looser than the observation (the observed
// value is stated in a comment and/or RecordProperty). The trajectories here
// are unglobalized Newton sequences and some of them are genuinely erratic;
// asserting an exact major count would be pinning floating-point luck. Where
// a fixture IS sensitive to the trust-region radius, the sensitivity is
// measured and stated rather than hidden behind a lucky default.

#include <algorithm>
#include <array>
#include <bit>
#include <cfenv>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include <Eigen/SparseCore>
#include <fmt/format.h>
#include <gtest/gtest.h>

#include <hven/core/compiler.h>
#include <hven/core/ledger.h>
#include <hven/detail/core/aggregate_arity.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/qp/walk/walk_engine.h>
#include <hven/detail/solver/declared_diagnostics.h>
#include <hven/detail/solver/result_access.h>
#include <hven/detail/sqp/sqp_major_row.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/detail/warmstart/sqp_warm_access.h>
#include <hven/sqp/sqp_solver_types.h>

#include "model/support/hs_problems.h"
#include "model/support/hs_sweeps.h"
#include "qp/support/ipqp_test_support.h"
#include "qp/support/witness_view.h"
#include "sqp/support/nlp_kkt_check.h"
#include "sqp/support/unproved_infeasibility.h"
#include "support/console_capture.h"
#include "support/route_reference.h"
#include "support/sqp_walk.h"

using hven::test_support::with_sqp_walk;

using hven::detail::QpSolveOverrides;

namespace {
using hven::detail::SqpWarmAccess;
} // namespace

// by-value oracle of the in-place hot path; migration is a separate task
HVEN_SUPPRESS_DEPRECATED_BEGIN

using namespace hven;
using hven::Index;
using hven::SpMatRM;
using hven::Vec;
using hven::test_support::HsProblem;
using hven::test_support::make_hs;
// THESE TWO LIVE in tests/sqp/support/nlp_kkt_check.h so that the
// Hock-Schittkowski battery can run the same check on 27 problems rather than
// keep a second copy of it. The definitions are unchanged; only their home is.
using hven::test_support::NlpKktResidual;
using hven::test_support::self_check_kkt;
// THESE THREE LIVE in tests/qp/support/ipqp_test_support.h: the trace
// suite replicated them, and the acceptance record holds an archived copy.
using hven::test_support::w2_antiparallel_eq_qp;
using hven::test_support::w2_box_blocked_qp;
using hven::test_support::w2_escaped;

namespace {

// Records a solve's per-major residual/cost table onto the gtest XML, so a
// failing run on another machine reports the trajectory that produced it
// rather than only the assertion that tripped.
void record_history(const SqpResult &sol, const std::string &tag) {
    for (std::size_t k = 0; k < sol.history.size(); ++k) {
        const IterationRecord &h = sol.history[k];
        const char *verdict = "-";
        if (h.sqp->qp_solved.value_or(false) &&
            h.sqp->qp_status.value_or(hven::QpStatus::kOptimal) == QpStatus::kOptimal) {
            switch (h.sqp->verdict.value_or(hven::StepVerdict::kReject)) {
            case StepVerdict::kAcceptObjectiveStep:
                verdict = "acceptF";
                break;
            case StepVerdict::kAcceptFeasibilityStep:
                verdict = "acceptH";
                break;
            case StepVerdict::kReject:
                verdict = "reject";
                break;
            case StepVerdict::kRestore:
                verdict = "restore";
                break;
            }
        }
        ::testing::Test::RecordProperty(
            fmt::format("{}_it{}", tag, k),
            fmt::format("f={:.10g} stat={:.6g} feas={:.6g} kkt={:.6g} h={:.6g} step={:.6g} "
                        "delta={:.6g} minor={} fact={} tr={} verdict={}",
                        h.f.value(), h.stationarity_caller, h.feasibility_caller,
                        std::max(h.stationarity_caller, h.feasibility_caller), h.sqp->violation_l1,
                        h.step_norm.value_or(0.0), h.sqp->trust_radius,
                        h.sqp->qp_minor_iterations.value_or(0),
                        h.diagnostics.sqp->qp_factorizations.value_or(0),
                        h.sqp->trust_region_binding.value_or(false) ? 1 : 0, verdict));
    }
}

// Replays a driver solve's major sequence, solving EVERY subproblem twice --
// once on a fresh engine with no seed, once on a persistent engine warm-
// seeded exactly as SqpSolver seeds it (active set only, x zeroed). Reports
// the cold and warm minor-iteration counts per major, plus the displacement
// the warm path actually applied (which is what IterationRecord::step_norm is
// checked against). The warm path is what drives the iterates forward, so
// the replay follows the driver's own trajectory.
//
// THE RADII COME FROM THE DRIVER'S OWN HISTORY (`radii`), because the
// radius is no longer constant across a solve. The replay still takes every
// step it computes, so it reproduces a driver trajectory only on a fixture
// where NOTHING WAS REJECTED -- callers must assert
// counters.rejected_steps == 0 before comparing, and the tests below do.
struct ColdWarmMinors {
    std::vector<Index> cold, warm;
    std::vector<double> warm_step_norm; // ||x_{k+1} - x_k||inf actually applied
};

std::vector<double> radii_of(const SqpResult &sol) {
    std::vector<double> radii;
    for (const IterationRecord &h : sol.history) {
        radii.push_back(h.sqp->trust_radius);
    }
    return radii;
}

ColdWarmMinors replay_cold_vs_warm(const NlpModel &model, const SqpOptions &opts, Index majors,
                                   const std::vector<double> &radii) {
    ColdWarmMinors out;
    QpEngine cold_engine(opts.qp, 0, hven::linear::DensePolicy::kNever,
                         hven::detail::QpExperimental{});
    QpEngine warm_engine(opts.qp, 0, hven::linear::DensePolicy::kNever,
                         hven::detail::QpExperimental{});
    QpSolveOverrides overrides; // tr_radius is set per major, from `radii`, below

    Vec x = model.start_point();
    Vec le = Vec::Zero(model.me());
    Vec li = Vec::Zero(model.mi());
    QpSolution seed;
    bool have_seed = false;

    for (Index k = 0; k < majors; ++k) {
        overrides.trust_region_radius = k < static_cast<Index>(radii.size())
                                            ? radii[static_cast<std::size_t>(k)]
                                            : opts.trust_region_initial;
        const QpProblem qp = build_subproblem(model, x, le, li, 1.0);
        const QpSolution c = cold_engine.solve(qp, overrides);
        QpSolution w =
            have_seed ? warm_engine.solve(qp, seed, overrides) : warm_engine.solve(qp, overrides);
        out.cold.push_back(c.counters.minor_iters);
        out.warm.push_back(w.counters.minor_iters);
        if (w.status != QpStatus::kOptimal) {
            out.warm_step_norm.push_back(0.0);
            break;
        }
        const Vec x_before = x;
        x += w.x;
        out.warm_step_norm.push_back((x - x_before).lpNorm<Eigen::Infinity>());
        le = w.lambda_e;
        li = w.lambda_i;
        seed = std::move(w);
        seed.x.setZero(); // exactly SqpSolver's seeding policy
        have_seed = true;
    }
    return out;
}

constexpr double kInfBound = 1e20;

// Counts every virtual model call, forwarding to a real HS model. Used to
// pin the per-major evaluation budget (see CallCountPerMajorIsBounded).
class CountingModel : public NlpModel {
  public:
    explicit CountingModel(std::unique_ptr<NlpModel> inner) : inner_(std::move(inner)) {}

    mutable Index n_f = 0, n_grad = 0, n_ce = 0, n_ci = 0, n_hess = 0, n_jac_e = 0, n_jac_i = 0;

    Index n() const override { return inner_->n(); }
    Index me() const override { return inner_->me(); }
    Index mi() const override { return inner_->mi(); }

    double eval_f(const Vec &x) const override {
        ++n_f;
        return inner_->eval_f(x);
    }
    Vec eval_grad(const Vec &x) const override {
        ++n_grad;
        return inner_->eval_grad(x);
    }
    Vec eval_ce(const Vec &x) const override {
        ++n_ce;
        return inner_->eval_ce(x);
    }
    Vec eval_ci(const Vec &x) const override {
        ++n_ci;
        return inner_->eval_ci(x);
    }
    SpMatRM eval_hess(const Vec &x, double s, const Vec &le, const Vec &li) const override {
        ++n_hess;
        return inner_->eval_hess(x, s, le, li);
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &x) const override {
        ++n_jac_e;
        return inner_->eval_jac_e(x);
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &x) const override {
        ++n_jac_i;
        return inner_->eval_jac_i(x);
    }
    const Vec &lower() const override { return inner_->lower(); }
    const Vec &upper() const override { return inner_->upper(); }
    Vec start_point() const override { return inner_->start_point(); }

  private:
    std::unique_ptr<NlpModel> inner_;
};

// A decorator that forwards everything to a real model
// except ONE callback, whose return it deliberately mis-SIZES -- the shape a
// consumer-written model produces by getting me()/mi()/n() wrong in one place
// and right everywhere else. Every arm is a size error and nothing else: the
// values are the base model's own, so what the eval boundary is being asked to
// notice is the dimension and not a NaN or a wild number.
//
// EMPTY IS THE INTERESTING CASE, and it is why `kCi` returns a 0-sized vector
// rather than a merely-short one: the finiteness screen these bundles carry is
// allFinite(), which is VACUOUSLY TRUE on an empty vector, so an empty cI on a
// model with mi() == 1 passes every check that existed before S-1 and is then
// indexed at ev.ci(0) by evaluate_kkt.
class MisSizingModel : public NlpModel {
  public:
    // kNone is the control arm: the decorator forwards everything untouched,
    // which is what makes "the other arms throw" a statement about the arms
    // rather than about the decorator.
    enum class Which { kNone, kGrad, kCe, kJacE, kCi, kJacI, kLower, kUpper, kValuesCe, kValuesCi };

    MisSizingModel(std::unique_ptr<NlpModel> inner, Which which)
        : inner_(std::move(inner)), which_(which) {
        short_box_ = Vec::Zero(inner_->n() > 0 ? inner_->n() - 1 : 0);
    }

    Index n() const override { return inner_->n(); }
    Index me() const override { return inner_->me(); }
    Index mi() const override { return inner_->mi(); }

    double eval_f(const Vec &x) const override { return inner_->eval_f(x); }
    Vec eval_grad(const Vec &x) const override {
        const Vec g = inner_->eval_grad(x);
        return which_ == Which::kGrad ? Vec(g.head(g.size() - 1)) : g;
    }
    Vec eval_ce(const Vec &x) const override {
        const Vec c = inner_->eval_ce(x);
        return which_ == Which::kCe ? Vec(0) : c;
    }
    Vec eval_ci(const Vec &x) const override {
        const Vec c = inner_->eval_ci(x);
        return which_ == Which::kCi ? Vec(0) : c;
    }
    SpMatRM eval_hess(const Vec &x, double s, const Vec &le, const Vec &li) const override {
        return inner_->eval_hess(x, s, le, li);
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &x) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> J = inner_->eval_jac_e(x);
        if (which_ == Which::kJacE) {
            J.conservativeResize(J.rows() + 1, J.cols()); // one row too many
        }
        return J;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &x) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> J = inner_->eval_jac_i(x);
        if (which_ == Which::kJacI) {
            J.conservativeResize(J.rows(), J.cols() + 1); // one column too many
        }
        return J;
    }
    void eval_values(const Vec &x, double &f, Vec &cE, Vec &cI) const override {
        inner_->eval_values(x, f, cE, cI);
        if (which_ == Which::kValuesCe) {
            cE = Vec::Zero(inner_->me() + 1);
        }
        if (which_ == Which::kValuesCi) {
            cI = Vec::Zero(inner_->mi() + 1);
        }
    }
    const Vec &lower() const override {
        return which_ == Which::kLower ? short_box_ : inner_->lower();
    }
    const Vec &upper() const override {
        return which_ == Which::kUpper ? short_box_ : inner_->upper();
    }
    Vec start_point() const override { return inner_->start_point(); }

  private:
    std::unique_ptr<NlpModel> inner_;
    Which which_;
    Vec short_box_;
};

// Runs `fn` and returns the message of the std::invalid_argument it must
// throw, so a caller can assert on the TEXT and not merely on the type -- S-1's
// whole point is that the diagnostic names which callback misbehaved.
std::string message_of_throw(const std::function<void()> &fn) {
    try {
        fn();
    } catch (const std::invalid_argument &e) {
        return e.what();
    } catch (...) {
        return "<a non-invalid_argument exception>";
    }
    return "<no exception was thrown>";
}

} // namespace

// =========================================================================
// SqpSolverContract -- the reusable pieces, pinned directly.
// =========================================================================

// build_subproblem is what Tasks 5-9 rebuild their own steps from, so its
// block-by-block correspondence to nlp_model.h is a contract, not an
// implementation detail. HS76 is the fixture because it is the only shipped
// problem with general inequalities AND finite bounds, so every block is
// non-trivial at once.
TEST(SqpSolverContract, BuildSubproblemLinearizesTheModel) {
    const HsProblem p = make_hs(76);
    const NlpModel &m = *p.model;
    const Vec x = m.start_point(); // (0.5, 0.5, 0.5, 0.5)
    const Vec le = Vec::Zero(m.me());
    const Vec li = Vec::Zero(m.mi());

    const QpProblem qp = build_subproblem(m, x, le, li, 1.0);
    ASSERT_NO_THROW(qp.validate());

    EXPECT_EQ(qp.n(), 4);
    EXPECT_EQ(qp.me(), 0);
    EXPECT_EQ(qp.mi(), 3);

    // g == grad f(x).
    EXPECT_LT((qp.g - m.eval_grad(x)).lpNorm<Eigen::Infinity>(), 1e-15);

    // bi == -cI(x), Ai == Ji(x).
    EXPECT_LT((qp.bi + m.eval_ci(x)).lpNorm<Eigen::Infinity>(), 1e-15);
    EXPECT_LT((Eigen::MatrixXd(qp.Ai) - Eigen::MatrixXd(m.eval_jac_i(x))).lpNorm<Eigen::Infinity>(),
              1e-15);

    // Bounds are the box RELATIVE to x: l - x .. u - x. No trust region is
    // baked in -- the radius is a per-solve engine override.
    //
    // Compared ENTRYWISE FOR EXACT EQUALITY, not as a norm of a nested
    // difference (U0, unified flags). `u - x` is one subtraction on both
    // sides, so the doubles agree exactly -- but the old form
    // `(qp.upper - (m.upper() - x))` is a difference of differences, which
    // -ffast-math licenses clang to reassociate into `(qp.upper - m.upper())
    // + x`; on HS76's INFINITE upper bounds that rewrite computes the true
    // 0.5 instead of the rounded 0 (1e20 - 0.5 == 1e20 in binary64) and
    // failed the norm bound. Equality comparisons carry no arithmetic to
    // reassociate.
    for (Index i = 0; i < qp.n(); ++i) {
        // The box as the absent-bound rule reads it at the default threshold:
        // HS76's +1e20 upper bounds are absent, i.e. +inf.
        using hven::detail::kDefaultInfiniteBound;
        using hven::detail::normalize_bound;
        EXPECT_EQ(qp.lower(i), normalize_bound(m.lower()(i), kDefaultInfiniteBound) - x(i))
            << "lower, entry " << i;
        EXPECT_EQ(qp.upper(i), normalize_bound(m.upper()(i), kDefaultInfiniteBound) - x(i))
            << "upper, entry " << i;
    }
    for (Index i = 0; i < qp.n(); ++i) {
        EXPECT_DOUBLE_EQ(qp.lower(i), -0.5); // l = 0, x = 0.5
        EXPECT_GT(qp.upper(i), 0.5 * kInfBound);
    }

    // H == the exact Lagrangian Hessian at (x, 1, le, li), upper triangle.
    const Eigen::MatrixXd h_built(qp.H);
    const Eigen::MatrixXd h_model(m.eval_hess(x, 1.0, le, li));
    EXPECT_LT((h_built - h_model).lpNorm<Eigen::Infinity>(), 1e-15);

    // Equality blocks are correctly shaped even when empty (me == 0): a
    // 0 x n Ae, not a default-constructed 0 x 0 one, or validate() would
    // reject it.
    EXPECT_EQ(qp.Ae.rows(), 0);
    EXPECT_EQ(qp.Ae.cols(), 4);
    EXPECT_EQ(qp.be.size(), 0);
}

// Cross-check the equality-block half on HS6, whose Je is x-dependent.
TEST(SqpSolverContract, BuildSubproblemLinearizesEqualityConstraints) {
    const HsProblem p = make_hs(6);
    const NlpModel &m = *p.model;
    const Vec x = m.start_point(); // (-1.2, 1)
    Vec le(1);
    le << 0.25; // a nonzero multiplier so the constraint Hessian term is live
    const Vec li = Vec::Zero(0);

    const QpProblem qp = build_subproblem(m, x, le, li, 1.0);
    ASSERT_NO_THROW(qp.validate());
    EXPECT_EQ(qp.me(), 1);

    // be == -cE(x): cE(-1.2, 1) = 10*(1 - 1.44) = -4.4, so be == 4.4.
    EXPECT_NEAR(qp.be(0), 4.4, 1e-13);
    // Je(x) = (-20 x1, 10) = (24, 10).
    const Eigen::MatrixXd je(qp.Ae);
    EXPECT_NEAR(je(0, 0), 24.0, 1e-13);
    EXPECT_NEAR(je(0, 1), 10.0, 1e-13);

    // H picks up lambda_e * hess(cE) = 0.25 * (-20) on the (0,0) entry.
    const Eigen::MatrixXd h(qp.H);
    EXPECT_NEAR(h(0, 0), 2.0 + 0.25 * -20.0, 1e-13);
}

// The stationarity measure documented in sqp_solver.h's CONVERGENCE TEST
// note. Three regimes, one per branch of the per-variable rule.
TEST(SqpSolverContract, KktMeasureUsesTheReducedGradientAtActiveBounds) {
    constexpr double kBoundTol = 1e-6;

    // (1) Every variable at a LOWER bound with the WRONG-signed multiplier.
    // HS76 at the origin: all four x >= 0 bounds active, grad f = (-1,-3,1,-1)
    // with zero multipliers, so z = grad f must be >= 0 and is not: the
    // measure is max(1, 3, 0, 1) = 3, NOT ||grad f||inf = 3 by coincidence of
    // the largest entry -- note the +1 entry (index 2) contributes 0, which
    // is the part a naive ||grad L||inf would get wrong.
    {
        const HsProblem p = make_hs(76);
        const Vec x = Vec::Zero(4);
        const SqpKkt k = evaluate_kkt(*p.model, x, Vec::Zero(0), Vec::Zero(3), kBoundTol);
        EXPECT_NEAR(k.stationarity, 3.0, 1e-12);
        EXPECT_NEAR(k.z(2), 1.0, 1e-12); // priced, sign-consistent, contributes 0
        EXPECT_NEAR(k.grad_lag(2), 1.0, 1e-12);
        // cI(0) = (-5, -4, 1.5): the third row is VIOLATED at the origin.
        EXPECT_NEAR(k.feasibility, 1.5, 1e-12);
    }

    // (2) Every variable at a LOWER bound with the RIGHT-signed multiplier:
    // HS3's solution (0, 0). grad f = (0, 1); x2 sits on its lower bound 0
    // and z2 = 1 >= 0, x1 is free with grad 0. Stationary, measure 0.
    {
        const HsProblem p = make_hs(3);
        const Vec x = Vec::Zero(2);
        const SqpKkt k = evaluate_kkt(*p.model, x, Vec::Zero(0), Vec::Zero(0), kBoundTol);
        EXPECT_LT(k.stationarity, 1e-14);
        EXPECT_NEAR(k.z(1), 1.0, 1e-12);
        EXPECT_NEAR(k.z(0), 0.0, 1e-14); // x1 is free (lower = -1e20)
        EXPECT_LT(k.feasibility, 1e-14);
    }

    // (3) At an UPPER bound the sign flips: HS5's box corner (4, 3), where
    // grad f = (cos 7 + 0.5, cos 7 + 0.5) = (1.2539.., 1.2539..). At an upper
    // bound z must be <= 0, so both entries are violations of the same size.
    {
        const HsProblem p = make_hs(5);
        Vec x(2);
        x << 4.0, 3.0;
        const SqpKkt k = evaluate_kkt(*p.model, x, Vec::Zero(0), Vec::Zero(0), kBoundTol);
        const double expected = std::cos(7.0) + 0.5;
        EXPECT_NEAR(k.stationarity, expected, 1e-12);
        EXPECT_NEAR(k.z(0), expected, 1e-12);
        EXPECT_NEAR(k.z(1), expected, 1e-12);
    }

    // (3b) THE ACTIVITY TOLERANCE IS LOAD-BEARING, and this is what pins the
    // choice of feas_tol for it. HS3 at (0, 1e-8) sits 1e-8 off its lower
    // bound -- inside feas_tol, so the variable is ACTIVE and its correctly
    // signed multiplier z2 = 1 > 0 certifies it: the measure is ~2e-13, i.e.
    // converged. With a naive ZERO tolerance the same point reads as a FREE
    // variable carrying |grad L| = 1, and the driver would keep stepping
    // forever at a point that is a solution to every tolerance it claims to
    // work to. (This is also why the activity tolerance must not be TIGHTER
    // than feas_tol: a point can be feasible-to-tolerance at a bound while
    // being nowhere near it in exact arithmetic.)
    {
        const HsProblem p = make_hs(3);
        Vec x(2);
        x << 0.0, 1e-8;
        const SqpKkt active =
            evaluate_kkt(*p.model, x, Vec::Zero(0), Vec::Zero(0), /*bound_tol=*/1e-6);
        const SqpKkt naive =
            evaluate_kkt(*p.model, x, Vec::Zero(0), Vec::Zero(0), /*bound_tol=*/0.0);
        EXPECT_LT(active.stationarity, 1e-9); // observed 2e-13
        EXPECT_NEAR(naive.stationarity, 1.0, 1e-6);
        EXPECT_GT(naive.stationarity, 1e6 * active.stationarity)
            << "the two tolerances must give qualitatively different verdicts, "
               "or this fixture is not pinning anything";
    }

    // (5) COMPLEMENTARITY is computed from the supplied lambda_i and cI, and
    // is pinned HERE rather than on a driver trajectory. On the only shipped
    // problem with general inequalities (HS76) every constraint is exactly
    // LINEAR, so the linearization reproduces cI exactly and the subproblem's
    // own complementarity lambda_i(j) * (Ji p + cI_j) == 0 lands as
    // lambda_i(j) * cI_j(x + p) == 0 at the very next iterate: the driver's
    // recorded complementarity is 0 or machine epsilon on EVERY reachable
    // HS76 trajectory (measured at trust_region_initial = 0.1, 0.2, 0.25, 0.3, 0.5, 0.75,
    // 1, 1.5 and from three different start points -- max 7.1e-16 across all
    // of them). So there is no non-vacuous integration-level assertion to
    // make, and asserting "> 0" there would be pinning noise. A model with
    // genuinely NONLINEAR inequalities would show it; none is shipped yet.
    {
        const HsProblem p = make_hs(76);
        const Vec x = p.model->start_point();
        Vec li(3);
        li << 1.0, 0.0, 0.0; // a price on a row that is SLACK here
        const SqpKkt k = evaluate_kkt(*p.model, x, Vec::Zero(0), li, kBoundTol);
        // cI(x0) = (-2.5, -1.5, -1.0), so |lambda_i(0) * cI_0| = 2.5.
        EXPECT_NEAR(k.complementarity, 2.5, 1e-12);
    }

    // (4) FREE variable: the plain |grad L|. HS5 at its start point (0, 0),
    // interior to [-1.5,4] x [-3,3]: grad f = (-0.5, 3.5), measure 3.5.
    {
        const HsProblem p = make_hs(5);
        const Vec x = Vec::Zero(2);
        const SqpKkt k = evaluate_kkt(*p.model, x, Vec::Zero(0), Vec::Zero(0), kBoundTol);
        EXPECT_NEAR(k.stationarity, 3.5, 1e-12);
        EXPECT_LT(k.z.lpNorm<Eigen::Infinity>(), 1e-14);
    }
}

// The convergence test runs BEFORE any subproblem is built, so a solve
// started at a solution costs zero QPs.
TEST(SqpSolverContract, ConvergedStartSolvesNoSubproblems) {
    const HsProblem p = make_hs(5);
    Vec x_star(2);
    x_star << -0.5471975511965977, -1.547197551196598;

    SqpSolver driver{with_sqp_walk()};
    const SqpResult sol = driver.solve(hven::detail::problem_ref(*p.model), x_star);

    EXPECT_EQ(sol.status, SolveStatus::kOptimal);
    EXPECT_EQ(sol.counters.major_iters, 0);
    EXPECT_EQ(sol.counters.qp_minor_iters, 0);
    EXPECT_EQ(sol.counters.factorizations, 0);
    ASSERT_EQ(sol.history.size(), 1u);
    EXPECT_FALSE(sol.history[0].sqp->qp_solved.value_or(false));
    EXPECT_NEAR(sol.f, p.f_star, 1e-12);
}

namespace {

// A 1-D model whose objective, gradient and Hessian all go NaN once the
// iterate leaves |x| <= kFiniteRadius. Nothing about it is exotic: any model
// with a log, a sqrt or a division that the iteration can walk out of the
// domain of behaves this way, and full-step SQP with no globalization is
// exactly the setting in which that walk happens.
//
// The curvature is deliberately small against the slope, so the very first
// Newton step (-grad/hess = 1/0.01 = 100) overshoots kFiniteRadius by an
// order of magnitude: one legitimate major, then a NaN iterate. Both
// constants are also kept well inside walk_engine.h's unbounded-artifact scale
// (~1e7 at the default primal_delta) -- overshooting THAT instead makes the
// subproblem itself report kNumericalError, which exits through the
// QP-failure path and never exercises the non-finite-iterate branch this
// test is about.
class NanPastRadiusModel : public NlpModel {
  public:
    static constexpr double kFiniteRadius = 10.0;
    static constexpr double kCurvature = 0.01;

    Index n() const override { return 1; }
    Index me() const override { return 0; }
    Index mi() const override { return 0; }

    bool in_domain(const Vec &x) const { return std::abs(x(0)) <= kFiniteRadius; }

    double eval_f(const Vec &x) const override {
        if (!in_domain(x)) {
            return std::numeric_limits<double>::quiet_NaN();
        }
        return 0.5 * kCurvature * x(0) * x(0) - x(0);
    }
    Vec eval_grad(const Vec &x) const override {
        Vec g(1);
        g(0) = in_domain(x) ? kCurvature * x(0) - 1.0 : std::numeric_limits<double>::quiet_NaN();
        return g;
    }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }

    SpMatRM eval_hess(const Vec &x, double obj_scale, const Vec &, const Vec &) const override {
        SpMatRM h(1, 1);
        h.insert(0, 0) =
            in_domain(x) ? obj_scale * kCurvature : std::numeric_limits<double>::quiet_NaN();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 1);
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 1);
    }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(1, -kInfBound);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(1, kInfBound);
        return u;
    }
    Vec start_point() const override { return Vec::Zero(1); }
};

} // namespace

// A NaN ITERATE MUST NEVER BE CERTIFIED kOptimal, and before this test it
// was. Both residual measures are built by folding per-entry terms into a
// running maximum, and std::max(a, NaN) returns a -- so a NaN gradient or
// constraint value is SWALLOWED, both measures read 0.0, and the convergence
// gate fires on a point where nothing was actually measured. The driver
// returned kOptimal with f = nan after a single major.
//
// TRUST-REGION LOOP UPDATE, and it is a strict improvement rather than a relaxation.
// Under the original full-step loop the driver MOVED onto the NaN point and then
// had nothing to do but report kNumericalError. With globalization the trial
// point is evaluated BEFORE it is adopted, and funnel.h rejects a
// non-finite trial outright ("nothing has been measured, so nothing can be
// accepted"), so the driver shrinks the radius and stays where it is. The
// property this test exists for -- a NaN point is never certified, and never
// silently becomes the answer -- is therefore asserted in its stronger form:
// the iteration never adopts one at all. NanPastRadiusModel has no minimizer
// inside its domain (the true minimum of 0.005 x^2 - x is at x = 100, outside
// |x| <= 10), so the honest outcome is running out of iterations while pinned
// against the domain edge.
//
// The stopped-AT-a-non-finite-iterate BRANCH stays reachable and is still
// covered below, by the one route the iteration cannot rescue: a START POINT
// the model cannot be evaluated at.
TEST(SqpSolverContract, NanIterateIsNeverAdoptedOrCertified) {
    NanPastRadiusModel model;
    SqpOptions opts;
    opts.trust_region_initial = 1e3; // large enough that the first Newton step (100) is taken whole
    opts.common.max_iterations = 10;
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
    record_history(sol, "nan_model");

    EXPECT_NE(sol.status, SolveStatus::kOptimal)
        << "a point the model cannot be evaluated at must never be certified";
    EXPECT_EQ(sol.status, SolveStatus::kIterationLimit); // observed: pinned against the domain edge
    EXPECT_GE(sol.counters.rejected_steps, 1) << "the NaN trials must be REJECTED, not adopted";

    // No iterate the driver ever stood on was non-finite: every recorded row
    // carries a real objective and a real residual.
    ASSERT_FALSE(sol.history.empty());
    for (const IterationRecord &h : sol.history) {
        EXPECT_TRUE(std::isfinite(h.f.value())) << "trial " << h.iteration;
        EXPECT_TRUE(std::isfinite(std::max(h.stationarity_caller, h.feasibility_caller)))
            << "trial " << h.iteration;
    }
    EXPECT_LT(std::abs(sol.x(0)), NanPastRadiusModel::kFiniteRadius)
        << "the returned point is inside the model's domain";
    EXPECT_TRUE(std::isfinite(sol.f));

    // The non-finite-ITERATE exit, still reachable: a start point inside the
    // model's NaN region. x0 itself is finite (a NaN x0 is a throw, not a
    // status -- see NonFiniteStartPointIsRejected), so this is the driver's
    // measurement of the MODEL failing, decided before any subproblem exists.
    Vec x0_outside(1);
    x0_outside << 50.0;
    const SqpResult bad = driver.solve(hven::detail::problem_ref(model), x0_outside);
    EXPECT_EQ(bad.status, SolveStatus::kNumericalError);
    EXPECT_EQ(bad.counters.major_iters, 0);
    ASSERT_EQ(bad.history.size(), 1u);
    EXPECT_FALSE(bad.history[0].sqp->qp_solved.value_or(false))
        << "the solve stopped AT the bad iterate";
    EXPECT_TRUE(
        std::isnan(std::max(bad.history[0].stationarity_caller, bad.history[0].feasibility_caller)))
        << "kkt_residual read "
        << std::max(bad.history[0].stationarity_caller, bad.history[0].feasibility_caller)
        << " on a NaN iterate";
    // Multipliers are cleared: nothing priced at a NaN iterate is meaningful.
    EXPECT_LT(bad.z.lpNorm<Eigen::Infinity>(), 1e-300);

    // And the direct measurement, independent of the driver loop.
    Vec point(1);
    point << 100.0;
    const SqpKkt k = evaluate_kkt(model, point, Vec::Zero(0), Vec::Zero(0), 1e-6);
    EXPECT_FALSE(k.finite);
    EXPECT_FALSE(k.stationarity <= 1e-6) << "a non-finite measure must not satisfy the gate";
}

// THE RETRY. What a caller DOES after the
// exit above is retry from a corrected x0, and the hand-off that exit emits
// must not sabotage that. It very nearly did: the first cut of the retry probe probed the
// model's structure on EVERY exit that built no subproblem, this one
// included, so its SqpWarmState came back `valid` with a matching hash. Fed
// back, it resolved kWarm -- and the 3-arg solve() takes its x FROM the warm
// object on a kWarm resolution, so the corrected x0 was DISCARDED and the
// retry re-ran at the very point the model could not evaluate, failing
// identically. A recovery turned into a repeat.
//
// So that one exit now emits a COLD object (valid = false, hash 0) and is not
// probed at all -- sqp_solver.h's make_warm_start, THE UNEVALUABLE EXIT.
// Pinned in the strongest available form: the retry is BIT-IDENTICAL to the
// 2-arg cold solve from the same corrected x0, which is what "the caller's
// own x0 was honoured" actually means. (The zero-major repair itself is
// untouched by this -- it is about solves that CONVERGED at a good point;
// tests/warmstart/test_warm_start.cpp pins that half.)
TEST(SqpSolverContract, UnevaluableStartPointEmitsAColdHandOffSoARetryIsHonoured) {
    NanPastRadiusModel model;
    SqpOptions opts;
    opts.trust_region_initial = 1e3;
    opts.common.max_iterations = 10;
    SqpSolver driver(opts);

    Vec x0_outside(1);
    x0_outside << 50.0;
    const SqpResult bad = driver.solve(hven::detail::problem_ref(model), x0_outside);
    ASSERT_EQ(bad.status, SolveStatus::kNumericalError);
    ASSERT_EQ(bad.counters.major_iters, 0) << "no subproblem was ever built";

    // THE HAND-OFF IS COLD, both halves. `valid` is the operative one -- the
    // ingest reads it first -- and the 0 hash is the same statement one level
    // down: nothing here was learned from a model evaluation that worked.
    EXPECT_FALSE(SqpWarmAccess::state(bad.sqp_warm_start).valid)
        << "an unevaluable point is not evidence a later solve may be fed";
    EXPECT_EQ(SqpWarmAccess::state(bad.sqp_warm_start).structure_hash, 0u);
    // The point itself is still REPORTED, for a caller inspecting the failure.
    ASSERT_EQ(SqpWarmAccess::state(bad.sqp_warm_start).x.size(), 1);
    EXPECT_DOUBLE_EQ(SqpWarmAccess::state(bad.sqp_warm_start).x(0), 50.0);

    // THE RETRY, from a corrected x0 well inside the model's domain.
    Vec x0_good(1);
    x0_good << 1.0;
    SqpSolver retry_driver(opts);
    const SqpResult retry =
        retry_driver.solve(hven::detail::problem_ref(model), x0_good, bad.sqp_warm_start);
    SqpSolver cold_driver(opts);
    const SqpResult cold = cold_driver.solve(hven::detail::problem_ref(model), x0_good);

    EXPECT_EQ(retry.counters.start_level_used, StartLevel::kCold)
        << "THE PIN: the failed solve's hand-off must not be ingested";
    EXPECT_NE(retry.status, SolveStatus::kNumericalError)
        << "the retry ran at the caller's x0, where the model IS evaluable";
    ASSERT_FALSE(retry.history.empty());
    EXPECT_TRUE(std::isfinite(std::max(retry.history.front().stationarity_caller,
                                       retry.history.front().feasibility_caller)))
        << "the FIRST iterate measured was the corrected one, not the discarded 50";
    EXPECT_LT(std::abs(retry.x(0)), NanPastRadiusModel::kFiniteRadius);

    // BIT-FOR-BIT the same run as the 2-arg cold solve -- the same standard
    // SqpWarmState.StaleWarmIsSafe holds a foreign object to, and asserted at
    // that strength rather than described at it (the first cut
    // of this test claimed bit-identity while comparing `f` at 4 ULP and one
    // counter). `f` is EXPECT_EQ, not EXPECT_DOUBLE_EQ: these are two runs of
    // the SAME deterministic code path over the same inputs, so anything
    // short of exact equality would mean the ingest changed the arithmetic,
    // which is precisely what this test denies. Every counter that records
    // WORK is compared -- a run that reached the same point by a different
    // amount of it would not be the same run.
    EXPECT_EQ(retry.status, cold.status);
    EXPECT_EQ(retry.x, cold.x);
    EXPECT_EQ(retry.f, cold.f);
    EXPECT_EQ(hven::detail::engine_rows(retry).lambda_e, hven::detail::engine_rows(cold).lambda_e);
    EXPECT_EQ(hven::detail::engine_rows(retry).lambda_i, hven::detail::engine_rows(cold).lambda_i);
    EXPECT_EQ(retry.z, cold.z);
    EXPECT_EQ(retry.counters.major_iters, cold.counters.major_iters);
    EXPECT_EQ(retry.counters.qp_minor_iters, cold.counters.qp_minor_iters);
    EXPECT_EQ(retry.counters.factorizations, cold.counters.factorizations);
    EXPECT_EQ(retry.counters.steps_accepted, cold.counters.steps_accepted);
    EXPECT_EQ(retry.counters.rejected_steps, cold.counters.rejected_steps);
    EXPECT_EQ(retry.counters.start_level_used, cold.counters.start_level_used);
    ASSERT_EQ(retry.history.size(), cold.history.size());
    for (std::size_t i = 0; i < retry.history.size(); ++i) {
        EXPECT_EQ(retry.history[i].f.value(), cold.history[i].f.value()) << "history row " << i;
        EXPECT_EQ(retry.history[i].sqp->trust_radius, cold.history[i].sqp->trust_radius)
            << "history row " << i;
    }
}

// The same hole reachable without any iteration at all: a caller-supplied
// non-finite x0 was measured as stationary-and-feasible and certified
// kOptimal in zero majors. x0 is caller input, so this is a rejection (like
// the constructor's NaN trust_region_initial), not a status.
TEST(SqpSolverContract, NonFiniteStartPointIsRejected) {
    NanPastRadiusModel model;
    SqpSolver driver{SqpOptions{}};

    Vec nan_x0(1);
    nan_x0 << std::numeric_limits<double>::quiet_NaN();
    EXPECT_THROW(driver.solve(hven::detail::problem_ref(model), nan_x0), std::invalid_argument);

    Vec inf_x0(1);
    inf_x0 << std::numeric_limits<double>::infinity();
    EXPECT_THROW(driver.solve(hven::detail::problem_ref(model), inf_x0), std::invalid_argument);

    // The delegating overload routes through the same check, so a model whose
    // start_point() is non-finite is rejected too.
    const HsProblem p = make_hs(5);
    Vec good = p.model->start_point();
    EXPECT_NO_THROW(driver.solve(hven::detail::problem_ref(*p.model), good));
}

// REGRESSION, and the reason SqpSolver zeroes seed.x. walk_engine.h section 6
// centers the trust region on the SOLVE'S OWN start point, which on a warm
// solve is clamp(seed.x, ...). Handing the previous STEP through as the seed
// re-centers the box on p_prev, and the driver then takes steps of up to
// |p_prev| + Delta while believing the radius is Delta. Measured before the
// fix, HS6 from its published start at trust_region_initial = 1.0: major 1's step had
// inf-norm 1.6 at a radius of 1.0, and the run ended kInfeasible two majors
// later. Every step must respect the radius.
//
// TRUST-REGION LOOP UPDATE. The radius is no longer constant, so the bound is now the
// PER-ROW radius (IterationRecord::tr_radius, the value actually handed to that
// subproblem) rather than trust_region_initial -- against trust_region_initial the test would now
// fail for the right reason (the radius legitimately GREW) and would go on failing for the wrong
// one. The centering claim itself is unchanged and is if anything better exercised: the REJECTION
// RETRY re-solves at the same iterate with a smaller radius and a seed taken from the rejected
// solve, so a driver that let seed.x carry the rejected step would re-center the shrunken box on
// exactly the step it just rejected. HS1 and HS5-at-2.0 both take that path here.
//
// HS5 AT trust_region_initial = 10 IS THE CASE THIS TEST WAS MISSING,
// and it failed. There the accepted/rejected steps run into the SUBPROBLEM'S
// OWN REAL bounds (the box corner of HS5's [-1.5,4] x [-3,3]), so the seed
// carries an honest kAtUpper/kAtLower hint at a bound FAR from p = 0 -- and
// the engine used to materialize that hint onto x BEFORE computing the
// trust-region window about x, re-centering the radius on the bound. Measured
// before the fix: every one of 60 trials returned the same step of inf-norm 6
// (bit-identical) while the radius was halved all the way down to 1.7e-17,
// and the solve ended kIterationLimit at the wrong point. Zeroing seed.x cannot
// prevent this -- the zero is overwritten by the pin -- so the fix is
// engine-side (walk_engine.h's WINDOW-CONSISTENCY RULE) and this fixture is the
// driver-level guard on it.
TEST(SqpSolverContract, TrustRegionIsCenteredOnTheCurrentIterate) {
    struct Case {
        int number;
        double tr_init;
    };
    // HS5 appears twice on purpose: 2.0 is its rejecting radius, and 10.0 is
    // the C1 case (steps land on the subproblem's real bounds).
    for (const Case c : {Case{6, 1.0}, Case{3, 1.0}, Case{1, 1.0}, Case{5, 2.0}, Case{5, 10.0}}) {
        const HsProblem p = make_hs(c.number);
        SqpOptions opts;
        opts.trust_region_initial = c.tr_init;
        opts.common.max_iterations = 60;
        SqpSolver driver(with_sqp_walk(opts));
        const SqpResult sol =
            driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
        record_history(sol, fmt::format("hs{}_tr{:g}", c.number, c.tr_init));

        ASSERT_FALSE(sol.history.empty());
        for (const IterationRecord &h : sol.history) {
            // The radius is an l-infinity box about p = 0; a step may reach
            // the radius but never exceed it (rounding aside).
            EXPECT_LE(h.step_norm.value_or(0.0), h.sqp->trust_radius * (1.0 + 1e-9))
                << "HS" << c.number << " @ " << c.tr_init << " major " << h.iteration;
            EXPECT_LE(h.sqp->trust_radius, opts.trust_region_max);
        }
        // A radius the steps do not respect is not merely untidy: it stalls
        // the solve, because shrinking it changes nothing. Every fixture here
        // must still SOLVE.
        EXPECT_EQ(sol.status, SolveStatus::kOptimal) << "HS" << c.number << " @ " << c.tr_init;
        EXPECT_NEAR(sol.f, p.f_star, 1e-6) << "HS" << c.number << " @ " << c.tr_init;
    }

    // THE SWEEP, which is how C1 was quantified: every shipped problem at
    // every radius from 0.25 to 30. The radius invariant is asserted and
    // NOTHING ELSE -- some of these configurations legitimately end kIterationLimit
    // or kInfeasible, and this test is not the place to pin which. Measured
    // on THIS grid before the engine's window-consistency fix: 4 of these 48
    // configurations returned a step larger than the radius it was solved at
    // (the review's own sweep, over a different radius grid, counted 6 -- the
    // exact number is grid-dependent and the point is that it is not zero).
    // Now none does, and this loop is what keeps it that way.
    Index violations = 0;
    for (const int number : {1, 3, 5, 6, 7, 76}) {
        const HsProblem p = make_hs(number);
        for (const double tr : {0.25, 0.5, 1.0, 2.0, 3.0, 5.0, 10.0, 30.0}) {
            SqpOptions opts;
            opts.trust_region_initial = tr;
            opts.common.max_iterations = 60;
            SqpSolver driver(with_sqp_walk(opts));
            const SqpResult sol =
                driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
            for (const IterationRecord &h : sol.history) {
                if (h.step_norm.value_or(0.0) > h.sqp->trust_radius * (1.0 + 1e-9)) {
                    ++violations;
                    ADD_FAILURE() << "HS" << number << " @ tr_init " << tr << " trial "
                                  << h.iteration << ": step " << h.step_norm.value_or(0.0)
                                  << " at radius " << h.sqp->trust_radius;
                    break;
                }
            }
        }
    }
    EXPECT_EQ(violations, 0);
}

TEST(SqpSolverContract, RejectsUnusableOptionsAndStartPoints) {
    {
        SqpOptions o;
        o.common.optimality_tol = 0.0;
        EXPECT_THROW(SqpSolver{o}, std::invalid_argument);
    }
    {
        SqpOptions o;
        o.common.feasibility_tol = -1.0;
        EXPECT_THROW(SqpSolver{o}, std::invalid_argument);
    }
    {
        SqpOptions o;
        o.common.max_iterations = -1;
        EXPECT_THROW(SqpSolver{o}, std::invalid_argument);
    }
    {
        SqpOptions o;
        o.trust_region_initial = -1.0;
        EXPECT_THROW(SqpSolver{o}, std::invalid_argument);
    }
    {
        // trust_region_initial == 0 pins every subproblem box to p = 0, so no iterate ever
        // moves and the solve burns max_iter majors to report kIterationLimit.
        // Rejected rather than left as a silent stall.
        SqpOptions o;
        o.trust_region_initial = 0.0;
        EXPECT_THROW(SqpSolver{o}, std::invalid_argument);
    }
    {
        SqpOptions o;
        o.trust_region_initial = std::numeric_limits<double>::quiet_NaN();
        EXPECT_THROW(SqpSolver{o}, std::invalid_argument);
    }
    {
        // +inf stays legal: it is QpSolveOverrides' sentinel for "no radius".
        // It is also EXEMPT from the trust_region_max >= trust_region_initial check below -- see
        // the constructor's note on why an infinite radius is not the driver's to manage and so has
        // nothing to cap.
        SqpOptions o;
        o.trust_region_initial = std::numeric_limits<double>::infinity();
        EXPECT_NO_THROW(SqpSolver{o});
    }
    {
        // trust_region_max IS READ by the trust-region loop (it caps the growth rule), so a
        // ceiling below the starting radius is a contradiction rather than an
        // ignored field.
        SqpOptions o;
        o.trust_region_initial = 2.0;
        o.trust_region_max = 1.0;
        EXPECT_THROW(SqpSolver{o}, std::invalid_argument);
    }
    {
        SqpOptions o;
        o.trust_region_max = std::numeric_limits<double>::quiet_NaN();
        EXPECT_THROW(SqpSolver{o}, std::invalid_argument);
    }
    {
        // Equality is legal: it just means "never grow".
        SqpOptions o;
        o.trust_region_initial = 2.0;
        o.trust_region_max = 2.0;
        EXPECT_NO_THROW(SqpSolver{o});
    }
    {
        const HsProblem p = make_hs(5);
        SqpSolver driver{SqpOptions{}};
        EXPECT_THROW(driver.solve(hven::detail::problem_ref(*p.model), Vec::Zero(3)),
                     std::invalid_argument);
    }
}

// THE EVAL BOUNDARY CHECKS WHAT THE MODEL
// RETURNS, not just what the caller passed in. Before this, eval_nlp
// size-checked `x` -- the one quantity it did not obtain from the model -- and
// took all five callback returns on trust. A consumer model that mis-sizes one
// of them therefore reached an out-of-bounds read in Release rather than a
// diagnostic: the case reproduced by the kCi arm below (an EMPTY cI on a model
// declaring mi() == 1) slipped past allFinite(), which is vacuously true on an
// empty vector, and was then indexed by evaluate_kkt's `for j < model.mi()`.
//
// EVERY ARM ASSERTS THE MESSAGE, not just the throw. "size 0, expected 1" is
// not actionable on a model with six sized returns unless it says WHICH one,
// so the name of the offending callback is part of the contract.
//
// WHICH BOUNDARY EACH ARM PINS, RESTATED HERE, because "the eval boundary" is
// no longer one place. The driver's solve path evaluates through the Level 2
// aggregate and does not call the free functions at all any more:
//   (a) and (b) pin the FREE FUNCTIONS -- eval_nlp and eval_nlp_values, which
//       remain in sqp/sqp_solver.h as a supported direct-use surface for
//       tests and for callers measuring a single point. They are called
//       directly here, never through solve(), so they pin exactly that
//       retained surface and nothing about the loop.
//   (c) is THE LIVE-PATH ARM. It goes through driver.solve(), and the box is
//       the one mis-sized return that still reaches a driver-owned check
//       there: require_declared_box, at the model-taking entries in
//       src/sqp/driver/sqp_solver.cpp, which runs before the model is wrapped in
//       a bridge so that this two-block message is the one that fires.
//   (d) is the control for all of the above.
// The solve path's rejection of the OTHER mis-sized returns has moved to the
// bridge's own entries (src/model/nlp_model_assembly.cpp), which name each
// offending callback in their own messages -- the same contract as here, in a
// different voice, and covered by that file's own suite rather than restated
// through a solve() here.
TEST(SqpSolverContract, MisSizedCallbackReturnsAreRejectedByName) {
    using Which = MisSizingModel::Which;
    const Vec x7 = make_hs(7).model->start_point();
    const Vec x10 = make_hs(10).model->start_point();

    // (a) eval_nlp's five derivative returns. HS7 (n=2, me=1, mi=0) carries the
    // equality arms and HS10 (n=2, me=0, mi=1) the inequality ones, because
    // eval_nlp only CALLS the block callbacks whose dimension is nonzero.
    struct Arm {
        int hs;
        Which which;
        const char *names;
    };
    for (const Arm &arm : {Arm{7, Which::kGrad, "eval_grad"}, Arm{7, Which::kCe, "eval_ce"},
                           Arm{7, Which::kJacE, "eval_jac_e"}, Arm{10, Which::kCi, "eval_ci"},
                           Arm{10, Which::kJacI, "eval_jac_i"}}) {
        SCOPED_TRACE(arm.names);
        const MisSizingModel model(make_hs(arm.hs).model, arm.which);
        const Vec &x = arm.hs == 7 ? x7 : x10;
        const std::string msg = message_of_throw([&] { (void)eval_nlp(model, x); });
        EXPECT_NE(msg.find(arm.names), std::string::npos)
            << "the throw must name the callback that misbehaved; got: " << msg;
        EXPECT_NE(msg.find("eval_nlp"), std::string::npos) << msg;
    }

    // (b) eval_nlp_values' two out-parameters. One call produces both, so both
    // are checked unconditionally -- including on a block whose declared
    // dimension is zero, which is what the HS10 cE arm exercises.
    for (const Arm &arm : {Arm{10, Which::kValuesCe, "cE"}, Arm{10, Which::kValuesCi, "cI"}}) {
        SCOPED_TRACE(arm.names);
        const MisSizingModel model(make_hs(arm.hs).model, arm.which);
        const std::string msg = message_of_throw([&] { (void)eval_nlp_values(model, x10); });
        EXPECT_NE(msg.find("eval_values"), std::string::npos)
            << "the throw must name eval_values; got: " << msg;
        EXPECT_NE(msg.find(arm.names), std::string::npos) << "and which block: " << msg;
    }

    // (c) THE BOX, checked once at solve entry rather than at each of the
    // several sites that index it coordinate-wise.
    for (const Which which : {Which::kLower, Which::kUpper}) {
        SCOPED_TRACE(which == Which::kLower ? "lower" : "upper");
        const MisSizingModel model(make_hs(5).model, which);
        SqpSolver driver{with_sqp_walk()};
        const std::string msg = message_of_throw(
            [&] { (void)driver.solve(hven::detail::problem_ref(model), model.start_point()); });
        EXPECT_NE(msg.find("model.lower()"), std::string::npos) << msg;
        EXPECT_NE(msg.find("model.upper()"), std::string::npos) << msg;
    }

    // (d) THE CONTROL. The same decorator with no arm selected mis-sizes
    // nothing, so every path above is clean -- without this the assertions
    // could all be passing on a decorator that is simply broken.
    const MisSizingModel honest(make_hs(76).model, Which::kNone);
    EXPECT_NO_THROW((void)eval_nlp(honest, honest.start_point()));
    EXPECT_NO_THROW((void)eval_nlp_values(honest, honest.start_point()));
    SqpSolver clean{with_sqp_walk()};
    EXPECT_NO_THROW((void)clean.solve(hven::detail::problem_ref(honest), honest.start_point()));
}

// THE THIRD DOOR INTO THE SAME BUNDLE.
// upgrade_to_full is the eval boundary the check above did not close: it takes
// eval_grad/eval_jac_e/eval_jac_i exactly as eval_nlp does, and it is the one
// an ACCEPTED trial comes through -- a values-only or SOC-corrected point the
// funnel decided to keep is upgraded here, and the NlpEval that results is
// what the NEXT major linearizes from. So a mis-sized return here is not a
// diagnostic gap on a rare path; it is the same Release out-of-bounds read
// S-1 closed, one function along.
//
// EXERCISED DIRECTLY, not through a solve. upgrade_to_full is a free inline
// function with a documented precondition (its NlpEval must be
// eval_nlp_values' output at THIS x), which this test can satisfy exactly --
// and doing so pins the boundary itself rather than whichever solve happens to
// route through it today.
TEST(SqpSolverContract, MisSizedUpgradeReturnsAreRejectedByName) {
    using Which = MisSizingModel::Which;

    // HS7 (n=2, me=1, mi=0) for the gradient and equality-Jacobian arms, HS10
    // (n=2, me=0, mi=1) for the inequality-Jacobian arm -- upgrade_to_full,
    // like eval_nlp, only calls the block callbacks whose dimension is nonzero.
    struct Arm {
        int hs;
        Which which;
        const char *names;
    };
    for (const Arm &arm : {Arm{7, Which::kGrad, "eval_grad"}, Arm{7, Which::kJacE, "eval_jac_e"},
                           Arm{10, Which::kJacI, "eval_jac_i"}}) {
        SCOPED_TRACE(arm.names);
        const MisSizingModel model(make_hs(arm.hs).model, arm.which);
        const Vec x = model.start_point();

        // The documented precondition: a values-only bundle at this same x.
        // The decorator's eval_values is untouched on these arms, so this call
        // succeeds and the throw below can only come from the upgrade.
        NlpEval ev;
        ASSERT_NO_THROW(ev = eval_nlp_values(model, x));

        const std::string msg = message_of_throw([&] { upgrade_to_full(model, x, ev); });
        EXPECT_NE(msg.find(arm.names), std::string::npos)
            << "the throw must name the callback that misbehaved; got: " << msg;
        EXPECT_NE(msg.find("upgrade_to_full"), std::string::npos)
            << "and the boundary it was caught at; got: " << msg;
    }

    // THE CONTROL: an honest model upgrades cleanly, and the upgraded bundle is
    // the one upgrade_to_full's contract promises -- byte-identical to a fresh
    // eval_nlp at the same x. Without this the arms above could be passing on a
    // boundary that rejects everything.
    const MisSizingModel honest(make_hs(76).model, Which::kNone);
    const Vec x = honest.start_point();
    NlpEval upgraded = eval_nlp_values(honest, x);
    EXPECT_NO_THROW(upgrade_to_full(honest, x, upgraded));

    const NlpEval fresh = eval_nlp(honest, x);
    EXPECT_EQ(upgraded.grad, fresh.grad);
    EXPECT_EQ(upgraded.all_finite, fresh.all_finite);
    EXPECT_EQ(Eigen::MatrixXd(upgraded.Ji), Eigen::MatrixXd(fresh.Ji));
}

// MODEL EVALUATION IS THE COST THAT MATTERS on trajectory-optimization
// workloads, so the per-major budget is a pinned contract and not an implementation
// detail. The convergence test and the subproblem read the SAME five
// derivative quantities at the same x; before NlpEval existed they each
// evaluated them independently, costing ~12 virtual calls per major where 7
// suffice. Every one of Tasks 5-9 calls build_subproblem, so a regression
// here would multiply across all of them.
//
// THE BUDGET: per HISTORY ROW exactly one eval_f, one eval_grad, one eval_ce
// + one eval_jac_e if me > 0, one eval_ci + one eval_jac_i if mi > 0. Per
// ACCEPTED major exactly one eval_hess -- the Hessian is the expensive one
// and the convergence test never needs it, so it is deliberately NOT in the
// bundle and is never evaluated at the final iterate. Equalities are exact: a
// "<=" here would pass on a double evaluation.
//
// THE TRUST-REGION LOOP RESTATES THE UNIT, NOT THE BUDGET. Globalization has to
// evaluate the TRIAL point before adopting it, so the count is now one evaluation per
// TRIAL (plus the start point) rather than per accepted iterate -- which is
// the same number, because there is exactly one history row per trial plus
// one for the point the solve stopped at. What DOES change is eval_hess: the
// subproblem is rebuilt only when the iterate moves, so a rejected trial pays
// no Hessian, and the count is majors MINUS rejected_steps. Written that way
// rather than as `== majors` so the assertion stays true (and stays
// meaningful) on a fixture that does reject; the three fixtures here happen
// to reject nothing, which is itself asserted.
//
// THERE IS ONE CASE THIS FIXTURE CANNOT SEE, named so the identity below is
// not read as more universal than it is: a solve that ends on a rejected or
// failed trial has paid one eval_hess more than it accepted steps
// (solver_counters.h's note on the eval_hess calls). All three fixtures here
// converge at an accepted iterate, so none of them reaches it and no count
// below moves.
//
// THE DRIVER'S BRIDGE LAY ADDS ONE EXTRA CLAIM PASS, WHICH IS WHY THE THREE
// DERIVATIVE IDENTITIES CARRY AN EXPLICIT `+ 1` BELOW AND THE THREE VALUE ONES
// DO NOT. The driver's solve path consumes the Level 2 aggregate
// (detail/sqp/assembly_eval_seam.h), and a model-taking solve() builds
// one bridge over the caller's model for the duration of the call. Building
// it is a CLAIM PASS: it walks eval_hess,
// eval_jac_e and eval_jac_i once each at the model's start point, because the
// claims must exist before any evaluation can scatter into them. That is a
// per-SOLVE constant, not a per-major one, and it is the whole of the change
// to this test -- the DRIVER's own economy (one evaluation per trial, one
// Hessian per accepted major) is exactly what it was, and every right-hand
// side below is still the same driver counter it always was. A caller who
// does not want to pay it per solve holds an NlpModelAssembly and uses
// SqpSolver's aggregate-taking entry, which builds no bridge of its own.
TEST(SqpSolverContract, CallCountPerMajorIsBounded) {
    for (const int number : {6, 76, 5}) {
        CountingModel model(make_hs(number).model);
        SqpOptions opts;
        opts.common.max_iterations = 40;
        SqpSolver driver(with_sqp_walk(opts));
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
        ASSERT_EQ(sol.status, SolveStatus::kOptimal) << "HS" << number;

        const Index rows = static_cast<Index>(sol.history.size());
        const Index majors = sol.counters.major_iters;
        const Index accepted = sol.counters.steps_accepted;
        const std::string tag = fmt::format("HS{}", number);

        // THE BRIDGE LAY IS THE `lay` TERM BELOW, and it is a per-BRIDGE cost
        // rather than a per-major one: constructing an NlpModelAssembly walks
        // the model's three derivative patterns ONCE, at the model's own start
        // point -- one eval_hess unconditionally, one eval_jac_e iff me() > 0,
        // one eval_jac_i iff mi() > 0 (the claim pass, stated in the
        // constructor's own doc at include/hven/detail/model/nlp_model_assembly.h).
        // Each fixture here makes exactly ONE solve(model, ...) call and enters
        // no restoration, so exactly ONE bridge is built over it and the term
        // is counted once. The VALUE half of the economy is untouched, which is
        // why n_f/n_grad/n_ce/n_ci below carry no such term: a lay reads no
        // value callback at all.
        const Index lay = 1 + (model.me() > 0 ? 1 : 0) + (model.mi() > 0 ? 1 : 0);
        // THE COLUMN RULE'S PROBE (SqpOptions::column_scaling, default kAuto)
        // is the other per-SOLVE term: one Jacobian read per row kind at the start
        // point, no value callback. None of these fixtures fires the gate.
        const Index probe = opts.column_scaling != SqpColumnScaling::kOff ? 1 : 0;
        ASSERT_FALSE(sol.scaling.columns_active) << tag;

        EXPECT_EQ(model.n_f, rows) << tag;
        EXPECT_EQ(model.n_grad, rows) << tag;
        // + 1 is the lay's own eval_hess; see `lay` above.
        EXPECT_EQ(model.n_hess, accepted + 1) << tag;
        EXPECT_EQ(model.n_ce, model.me() > 0 ? rows : 0) << tag;
        // + 1 is the lay's own eval_jac_e, paid because this model has rows.
        EXPECT_EQ(model.n_jac_e, model.me() > 0 ? rows + 1 + probe : 0) << tag;
        EXPECT_EQ(model.n_ci, model.mi() > 0 ? rows : 0) << tag;
        // + 1 is the lay's own eval_jac_i, paid because this model has rows.
        EXPECT_EQ(model.n_jac_i, model.mi() > 0 ? rows + 1 + probe : 0) << tag;

        // Stated as a total too, because that is the number a future reader
        // will actually compare against: 2 + 2*[me>0] + 2*[mi>0] per row, plus
        // one Hessian per ACCEPTED major, plus the one bridge lay.
        const Index per_row = 2 + (model.me() > 0 ? 2 : 0) + (model.mi() > 0 ? 2 : 0);
        const Index total = model.n_f + model.n_grad + model.n_ce + model.n_ci + model.n_jac_e +
                            model.n_jac_i + model.n_hess;
        EXPECT_EQ(total, per_row * rows + accepted + lay +
                             probe * ((model.me() > 0 ? 1 : 0) + (model.mi() > 0 ? 1 : 0)))
            << tag;
        ::testing::Test::RecordProperty(fmt::format("hs{}_model_calls", number),
                                        fmt::format("{} over {} rows / {} majors ({} rejected)",
                                                    total, rows, majors,
                                                    sol.counters.rejected_steps));
    }

    // The three fixtures above take every step they are offered, so `accepted`
    // and `majors` coincide there -- which is why the rejected-trial half of
    // the budget is pinned separately, on a fixture that does reject, by
    // SqpSolverTrustRegion.RejectedTrialsPayNoHessian.
}

// THE CEILING SHORT-CIRCUIT. A `warm`
// object that is `valid`, carries a nonzero structure_hash, and is
// dimensionally plausible against `model` would normally make solve_impl
// build a probe subproblem to test that hash -- UNLESS opts_.common.start_level is
// StartLevel::kCold, in which case resolved_level is capped back to kCold a
// few lines later NO MATTER WHAT the probe finds. Before this task the probe
// ran anyway (docs/notes/2026-07-30-phase-4-close-carries.md: "one wasted
// eval per warm-looking call"); this test pins that it no longer does, by
// comparing a start_level == kCold, 3-arg solve carrying a perfectly valid
// `warm` against a PLAIN 2-arg (always-cold) solve of a fresh copy of the
// same model from the same start point -- the two solves are FORCED to the
// same resolved_level (kCold) by construction, so their trajectories are
// bit-identical, and any difference in model call counts can only be the
// probe.
TEST(SqpSolverContract, ColdCeilingSkipsTheWarmResolutionProbeEntirely) {
    const HsProblem seed_problem = make_hs(6);
    SqpSolver seed_driver{SqpOptions{}};
    const SqpResult seeded = seed_driver.solve(hven::detail::problem_ref(*seed_problem.model),
                                               (*seed_problem.model).start_point());
    ASSERT_EQ(seeded.status, SolveStatus::kOptimal);
    ASSERT_TRUE(SqpWarmAccess::state(seeded.sqp_warm_start).valid);
    ASSERT_NE(SqpWarmAccess::state(seeded.sqp_warm_start).structure_hash, 0u);

    CountingModel ceiling_model(make_hs(6).model);
    SqpOptions ceiling_opts;
    ceiling_opts.common.start_level = StartLevel::kCold;
    SqpSolver ceiling_driver(ceiling_opts);
    const SqpResult ceiling_sol =
        ceiling_driver.solve(hven::detail::problem_ref(ceiling_model), ceiling_model.start_point(),
                             seeded.sqp_warm_start);

    CountingModel plain_model(make_hs(6).model);
    SqpSolver plain_driver{SqpOptions{}};
    const SqpResult plain_sol =
        plain_driver.solve(hven::detail::problem_ref(plain_model), (plain_model).start_point());

    ASSERT_EQ(ceiling_sol.status, SolveStatus::kOptimal);
    ASSERT_EQ(ceiling_sol.counters.start_level_used, StartLevel::kCold);
    ASSERT_EQ(plain_sol.status, SolveStatus::kOptimal);

    // THE PROBE NEVER RAN: every model call count and evals_values match the
    // plain cold solve exactly -- no extra eval_hess/eval_jac_e/eval_values
    // for a probe whose resolved_level the ceiling was always going to
    // discard.
    EXPECT_EQ(ceiling_model.n_hess, plain_model.n_hess);
    EXPECT_EQ(ceiling_model.n_jac_e, plain_model.n_jac_e);
    EXPECT_EQ(ceiling_model.n_jac_i, plain_model.n_jac_i);
    EXPECT_EQ(ceiling_model.n_f, plain_model.n_f);
    EXPECT_EQ(ceiling_model.n_grad, plain_model.n_grad);
    EXPECT_EQ(ceiling_sol.counters.diagnostics.evals_values,
              plain_sol.counters.diagnostics.evals_values);
    EXPECT_EQ(ceiling_sol.counters.evals_full, plain_sol.counters.evals_full);
}

// THE WARM-RESOLUTION PROBE ITSELF, where the declared structure does not match
// and there are equality rows to split, IS VALUES-ONLY plus explicit
// Je/Ji -- never a gradient and never a Hessian. Isolated the same way as the ceiling test just
// above (two solves forced to the SAME resolved_level, hence the same
// trajectory, so any call-count difference is the probe alone), except this
// `warm` is dimensionally plausible with a DELIBERATELY WRONG
// structure_hash: the dimension check still passes (opts_.common.start_level
// defaults to kWarm, above kCold), so the probe still runs and pays its cost,
// but the hash mismatch does not raise the level -- giving a bit-identical
// trajectory to the CONTROL arm to compare against, with the probe's own
// extra calls isolated on top.
//
// THE CONTROL ARM HAS CHANGED, NOT THE CLAIM. The claim is still
// "the probe costs exactly one eval_jac_e + one eval_values
// and never an eval_grad or an eval_hess", and it is still isolated by forcing two solves to
// the same resolved level. What moved is WHICH level that is: a hash mismatch
// on a dimensionally-compatible, finite object used to resolve kCold, so a
// plain 2-arg cold solve was the right control; it now resolves kSeeded
// (start_level.h's StartLevel note), whose trajectory is NOT a cold one -- the
// object's x, duals and activity hint are all ingested. The control is
// therefore a second solve fed THE SAME OBJECT with the ceiling clamped to
// kSeeded, which by sqp_solver.h's generalized ceiling short-circuit skips the
// probe entirely while resolving to the identical level. Same ingest, same
// trajectory, one probe of difference -- a STRICTLY BETTER isolation than the
// old one, because the two arms now share the warm object as well as the
// level.
TEST(SqpSolverContract, WarmResolutionProbeIsValuesOnlyNeverFetchesAGradient) {
    const HsProblem seed_problem = make_hs(6);
    SqpSolver seed_driver{SqpOptions{}};
    const SqpResult seeded = seed_driver.solve(hven::detail::problem_ref(*seed_problem.model),
                                               (*seed_problem.model).start_point());
    ASSERT_TRUE(SqpWarmAccess::state(seeded.sqp_warm_start).valid);

    hven::detail::SqpWarmState mismatched = SqpWarmAccess::state(seeded.sqp_warm_start);
    mismatched.structure_hash ^= 0xdeadbeefULL; // dimensionally fine, hash wrong

    CountingModel probed_model(make_hs(6).model);
    SqpSolver probed_driver{SqpOptions{}}; // default start_level == kWarm
    const SqpResult probed_sol =
        probed_driver.solve(hven::detail::problem_ref(probed_model), probed_model.start_point(),
                            SqpWarmAccess::wrap(mismatched));

    // THE CONTROL: same object, same resulting level, ceiling clamped so the
    // probe is never built.
    CountingModel plain_model(make_hs(6).model);
    SqpOptions plain_opts;
    plain_opts.common.start_level = StartLevel::kSeeded;
    SqpSolver plain_driver(plain_opts);
    const SqpResult plain_sol =
        plain_driver.solve(hven::detail::problem_ref(plain_model), plain_model.start_point(),
                           SqpWarmAccess::wrap(mismatched));

    ASSERT_EQ(probed_sol.status, SolveStatus::kOptimal);
    ASSERT_EQ(probed_sol.counters.start_level_used, StartLevel::kSeeded)
        << "the corrupted hash must actually mismatch (kWarm would mean it collided), and a "
           "dimensionally-compatible finite object must still be seeded";
    ASSERT_EQ(plain_sol.status, SolveStatus::kOptimal);
    ASSERT_EQ(plain_sol.counters.start_level_used, StartLevel::kSeeded)
        << "the control must reach the SAME level, or the trajectories are not comparable";
    ASSERT_EQ(probed_sol.counters.major_iters, plain_sol.counters.major_iters)
        << "and the same trajectory, so every call-count difference below is the probe alone";

    // Exactly one extra eval_jac_e (the values the equality split reads)
    // beyond the control's -- and NEVER an extra eval_grad, NEVER an
    // extra full-eval count: the probe's f/cE/cI come through eval_values,
    // counted as evals_values, not evals_full.
    EXPECT_EQ(probed_model.n_hess, plain_model.n_hess);
    EXPECT_EQ(probed_model.n_jac_e, plain_model.n_jac_e + 1);
    EXPECT_EQ(probed_model.n_grad, plain_model.n_grad)
        << "the probe must never fetch a gradient -- only Je/Ji";
    EXPECT_EQ(probed_sol.counters.diagnostics.evals_values,
              plain_sol.counters.diagnostics.evals_values + 1);
    EXPECT_EQ(probed_sol.counters.evals_full, plain_sol.counters.evals_full);
}

// THE CEILING SHORT-CIRCUIT'S NEW SETTING, pinned as its own
// statement rather than inferred from the test above: a driver capped at
// StartLevel::kSeeded pays NO resolution probe even when the object it is fed
// carries a PERFECTLY MATCHING hash -- the probe's only possible product is a
// level the ceiling is about to discard, which is the identical argument the
// kCold ceiling's short-circuit rests on (the ceiling note in sqp_solver.h).
// Isolated against a kSeeded-capped solve fed a hash-BROKEN copy of the same
// object: both resolve kSeeded and run the same trajectory, so an equal call
// count is the probe having been skipped in both.
TEST(SqpSolverContract, SeededCeilingSkipsTheWarmResolutionProbeEntirely) {
    const HsProblem seed_problem = make_hs(6);
    SqpSolver seed_driver{SqpOptions{}};
    const SqpResult seeded = seed_driver.solve(hven::detail::problem_ref(*seed_problem.model),
                                               (*seed_problem.model).start_point());
    ASSERT_TRUE(SqpWarmAccess::state(seeded.sqp_warm_start).valid);
    ASSERT_NE(SqpWarmAccess::state(seeded.sqp_warm_start).structure_hash, 0u);

    SqpOptions capped;
    capped.common.start_level = StartLevel::kSeeded;

    CountingModel matching_model(make_hs(6).model);
    SqpSolver matching_driver(capped);
    const SqpResult matching_sol =
        matching_driver.solve(hven::detail::problem_ref(matching_model),
                              matching_model.start_point(), seeded.sqp_warm_start);

    hven::detail::SqpWarmState broken = SqpWarmAccess::state(seeded.sqp_warm_start);
    broken.structure_hash ^= 0xdeadbeefULL;
    CountingModel broken_model(make_hs(6).model);
    SqpSolver broken_driver(capped);
    const SqpResult broken_sol =
        broken_driver.solve(hven::detail::problem_ref(broken_model), broken_model.start_point(),
                            SqpWarmAccess::wrap(broken));

    ASSERT_EQ(matching_sol.counters.start_level_used, StartLevel::kSeeded)
        << "the ceiling caps a would-be kWarm object at kSeeded";
    ASSERT_EQ(broken_sol.counters.start_level_used, StartLevel::kSeeded);

    EXPECT_EQ(matching_model.n_hess, broken_model.n_hess);
    EXPECT_EQ(matching_model.n_jac_e, broken_model.n_jac_e);
    EXPECT_EQ(matching_model.n_grad, broken_model.n_grad);
    EXPECT_EQ(matching_sol.counters.diagnostics.evals_values,
              broken_sol.counters.diagnostics.evals_values)
        << "THE PIN: a matching hash costs no probe under a kSeeded ceiling";
    EXPECT_EQ(matching_sol.counters.evals_full, broken_sol.counters.evals_full);
    EXPECT_EQ(matching_sol.counters.major_iters, broken_sol.counters.major_iters);
}

// =========================================================================
// SqpSolverEquality -- (a) quadratic convergence.
// =========================================================================

// THE BRIEF'S TEST (a). HS7 (min ln(1+x1^2) - x2 s.t. (1+x1^2)^2 + x2^2 = 4),
// started at (0.5, 1.5) -- inside the region of attraction of
// x* = (0, sqrt 3) -- converges in 7 majors, and the last three KKT
// residuals contract QUADRATICALLY.
//
// WHY (0.5, 1.5) RATHER THAN HS7'S PUBLISHED (2, 2). Not because the
// published start fails -- it converges too, and
// PublishedStartsAlsoConverge below pins that -- but because it is
// RADIUS-SENSITIVE in a way that would make a quadratic-convergence claim
// rest on a lucky default. Measured, trust_region_initial sweep from the published start
// at kkt_tol = 1e-8:
//     3 -> 9 majors, 4 -> 10, 5 -> 11, 6 -> 12, 8 -> 10, 10 -> 8, 12 -> 8,
//     15 -> 8, 20 -> 15, 30 -> 16, 50 -> kInfeasible, 100 -> 23,
//     200 -> kInfeasible.
// Only trust_region_initial in [10, 15] fits the brief's "<= 8 majors" at all, and both
// neighbours of that window behave qualitatively differently. From (0.5, 1.5)
// the same sweep is FLAT -- 7 majors at every one of trust_region_initial = 2, 3, 5, 10,
// 30, 100, 1e3, 1e5 -- and no iterate's step ever reaches the radius
// (asserted below), so what is being measured really is unrestricted
// full-step Newton on the KKT system and not a trust-region artifact. That
// is the property the quadratic claim needs.
TEST(SqpSolverEquality, QuadraticConvergenceOnHs7) {
    const HsProblem p = make_hs(7);
    Vec x0(2);
    x0 << 0.5, 1.5;

    SqpOptions opts;
    opts.trust_region_initial = 10.0; // provably inactive here; see the assertion below
    opts.common.optimality_tol = 1e-8;
    opts.common.feasibility_tol = 1e-8;
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(*p.model), x0);
    record_history(sol, "hs7");

    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    EXPECT_LE(sol.counters.major_iters, 8); // observed: 7
    EXPECT_EQ(sol.history.size(), static_cast<std::size_t>(sol.counters.major_iters) + 1u);
    // 12b-2: the first record is stepless; the converged record carries the attempt that reached
    // x* (no subproblem is built AT it, so no record follows it).
    EXPECT_FALSE(sol.history.front().sqp->qp_solved.has_value());
    EXPECT_TRUE(sol.history.back().sqp->qp_solved.value_or(false));

    // Landed on x* = (0, sqrt 3), f* = -sqrt 3.
    EXPECT_NEAR(sol.f, p.f_star, 1e-9);
    EXPECT_NEAR(sol.x(0), 0.0, 1e-6);
    EXPECT_NEAR(sol.x(1), std::sqrt(3.0), 1e-6);

    // FULL-STEP NEWTON, NOT A TRUST-REGION WALK: no major's step reached the
    // radius. Without this the contraction below could be an artifact of the
    // box rather than a property of the Newton iteration.
    for (const IterationRecord &h : sol.history) {
        EXPECT_FALSE(h.sqp->trust_region_binding.value_or(false)) << "trial " << h.iteration;
    }

    // --- the contraction test, on the last three recorded residuals -------
    //
    // Observed sequence (kkt_residual = max(stationarity, feasibility)):
    //   1, 10.85, 3.112, 1.337, 0.10316, 8.5769e-4, 1.1459e-7, 1.1102e-15.
    // Last three: 8.5769e-4 -> 1.1459e-7 -> 1.1102e-15.
    //   ratios       1.336e-4, 9.688e-9      (each far below 1, and shrinking
    //                                         by five orders -> SUPERLINEAR)
    //   r_{k+1}/r_k^2  0.156,    0.0846      (bounded -> QUADRATIC)
    ASSERT_GE(sol.history.size(), 3u);
    const std::size_t m = sol.history.size();
    const double r0 =
        std::max(sol.history[m - 3].stationarity_caller, sol.history[m - 3].feasibility_caller);
    const double r1 =
        std::max(sol.history[m - 2].stationarity_caller, sol.history[m - 2].feasibility_caller);
    const double r2 =
        std::max(sol.history[m - 1].stationarity_caller, sol.history[m - 1].feasibility_caller);
    ASSERT_GT(r0, 0.0);
    ASSERT_GT(r1, 0.0);

    // Contraction.
    EXPECT_LT(r1, r0);
    EXPECT_LT(r2, r1);

    // Superlinear: the contraction FACTOR itself goes to zero.
    const double ratio_1 = r1 / r0;
    const double ratio_2 = r2 / r1;
    EXPECT_LT(ratio_1, 1.0);
    EXPECT_LT(ratio_2, ratio_1);

    // Quadratic: r_{k+1} <= C r_k^2. C = 1 against an observed max of 0.156
    // is ~6x of margin. kResidualFloor admits the last step landing at the
    // numerical floor (~1e-15 here), where the ratio is measuring rounding
    // rather than the iteration.
    constexpr double kQuadraticConstant = 1.0;
    constexpr double kResidualFloor = 1e-14;
    EXPECT_LE(r1, kQuadraticConstant * r0 * r0 + kResidualFloor);
    EXPECT_LE(r2, kQuadraticConstant * r1 * r1 + kResidualFloor);

    const NlpKktResidual chk = self_check_kkt(*p.model, sol, opts.common.feasibility_tol);
    EXPECT_LT(chk.stationarity, 1e-7);
    EXPECT_LT(chk.primal, 1e-7);
    EXPECT_LT(chk.dual_sign, 1e-9);
}

// The published start points DO converge; they are just not where a clean
// quadratic-convergence claim should be pinned (see the note above). HS6
// converges at the DEFAULT radius; HS7 needs a larger one -- at trust_region_initial = 1.0
// it ends kInfeasible, which GlobalizationEvidence below measures.
TEST(SqpSolverEquality, PublishedStartsAlsoConverge) {
    { // HS6 from (-1.2, 1) at the default radius. Observed with the trust-region
      // loop: 8 majors, 0 rejections, the radius growing 1 -> 2 on the
      // first step and holding there. The full-step loop measured 6 at a fixed radius.
        const HsProblem p = make_hs(6);
        SqpOptions opts = with_sqp_walk();
        SqpSolver driver(opts);
        const SqpResult sol =
            driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
        record_history(sol, "hs6_pub");

        EXPECT_EQ(sol.status, SolveStatus::kOptimal);
        EXPECT_LE(sol.counters.major_iters, 15);
        EXPECT_NEAR(sol.f, p.f_star, 1e-10);
        EXPECT_NEAR(sol.x(0), 1.0, 1e-7);
        EXPECT_NEAR(sol.x(1), 1.0, 1e-7);
        // RE-MEASURED WITH THE SECOND-ORDER CORRECTION: HS6 has ZERO rejected
        // trials here (radius only grows), so SOC's gate (which is only
        // reached from a kReject) is never even consulted. soc_steps == 0,
        // unchanged from before the correction existed.
        EXPECT_EQ(sol.counters.soc_steps, 0);
    }
    { // HS7 from (2, 2). Observed: 12 majors at
      // trust_region_initial = 10 -- against the full-step loop's 8 at the same FIXED
      // radius. The radius runs 10, 5, 10, 5, 2.5, ... : one early trial is rejected, the
      // next is strong enough to win the radius back, and the sequence
      // settles at 2.5. Slower here, but this is the same rule that makes
      // trust_region_initial = 1.0 converge at all (the full-step loop: kInfeasible).
        const HsProblem p = make_hs(7);
        SqpOptions opts = with_sqp_walk();
        opts.trust_region_initial = 10.0;
        opts.common.optimality_tol = 1e-8;
        opts.common.feasibility_tol = 1e-8;
        SqpSolver driver(opts);
        const SqpResult sol =
            driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
        record_history(sol, "hs7_pub");

        EXPECT_EQ(sol.status, SolveStatus::kOptimal);
        EXPECT_LE(sol.counters.major_iters, 20);
        EXPECT_NEAR(sol.f, p.f_star, 1e-7);
        // RE-MEASURED WITH THE SECOND-ORDER CORRECTION: this fixture DOES hit
        // the SOC gate 3 times, but NOT identically (an earlier version of
        // this comment implied all 3 reached a corrected point); measured (all values from this
        // exact 12-major run), only ONE does:
        //   trial with h_old = 25, raw h_new = 141: the SOC re-solve
        //     reaches kOptimal, but its OWN corrected point is WORSE
        //     (h = 260.34, not smaller) -- a violation far too large for a
        //     linearized-Jacobian correction to fix -- so judge() rejects
        //     it and the ORIGINAL kReject stands.
        //   two trials with h_old = 48.1174, raw h_new = 7160.33 and
        //     353.856: the SOC re-solve ITSELF returns kInfeasible -- no
        //     corrected point is ever computed, no eval_nlp is paid for
        //     either (sqp_solver.h's A FAILED SOC RE-SOLVE note).
        // All 3 attempts therefore fail to rescue anything, and the
        // trajectory is BIT-IDENTICAL to the one without SOC: same 12 majors, same
        // rejected_steps. soc_steps == 3 is the honest count of attempts
        // (mostly cheap failures, one full-but-wasted re-solve), not a
        // claim that SOC helped here -- it does not have to, on every
        // fixture, to be worth its cost (see sqp_solver.h's cost-regime
        // paragraph: this is the LARGE-residual regime, not the design one).
        EXPECT_EQ(sol.counters.soc_steps, 3);
    }
}

// =========================================================================
// SqpSolverBounds -- (b) HS1/HS3/HS5 to their cited f*.
// =========================================================================

namespace {

// One bound-constrained fixture: solve at the given options, check the
// objective against the CITED f*, the point against the cited x*, and run the
// in-test KKT self-check on the returned quadruple.
void expect_solves_to(int number, const Vec &x_star, double x_tol, double f_tol,
                      const SqpOptions &opts, Index major_budget, const std::string &tag) {
    const HsProblem p = make_hs(number);
    SqpSolver driver(opts);
    const SqpResult sol =
        driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
    record_history(sol, tag);
    ::testing::Test::RecordProperty(fmt::format("{}_majors", tag),
                                    static_cast<int>(sol.counters.major_iters));

    ASSERT_EQ(sol.status, SolveStatus::kOptimal) << "HS" << number;
    EXPECT_LE(sol.counters.major_iters, major_budget) << "HS" << number;
    EXPECT_NEAR(sol.f, p.f_star, f_tol) << "HS" << number << " (source: " << p.source << ")";
    EXPECT_LT((sol.x - x_star).lpNorm<Eigen::Infinity>(), x_tol) << "HS" << number;

    // Counters are aggregates over the subproblems actually solved.
    EXPECT_EQ(sol.history.size(), static_cast<std::size_t>(sol.counters.major_iters) + 1u);
    Index minor_sum = 0, fact_sum = 0;
    for (const IterationRecord &h : sol.history) {
        minor_sum += h.sqp->qp_minor_iterations.value_or(0);
        fact_sum += h.diagnostics.sqp->qp_factorizations.value_or(0);
    }
    EXPECT_EQ(sol.counters.qp_minor_iters, minor_sum);
    EXPECT_EQ(sol.counters.factorizations, fact_sum);
    EXPECT_EQ(sol.counters.soc_steps, 0);         // the SOC tests own these
    EXPECT_EQ(sol.counters.restoration_iters, 0); // the restoration tests own these

    const NlpKktResidual chk = self_check_kkt(*p.model, sol, opts.common.feasibility_tol);
    EXPECT_LT(chk.stationarity, 1e-6) << "HS" << number;
    EXPECT_LT(chk.primal, 1e-6) << "HS" << number;
    EXPECT_LT(chk.dual_sign, 1e-9) << "HS" << number;
    EXPECT_LT(chk.complementarity, 1e-6) << "HS" << number;
}

} // namespace

// HS1 IS A ROSENBROCK VARIANT AND THE BRIEF FLAGS IT AS THE RISK CASE, so
// state what was actually measured. Full-step SQP from the published (-2, 1)
// DID reach x* = (1, 1) -- at every trust-region radius probed
// (trust_region_initial = 0.25, 0.5, 0.75, 1, 1.5, 2, 3, 5 -> 23, 16, 16, 12, 13, 10, 9, 9
// majors), so the outcome was not balanced on a knife edge. What it did NOT
// do was descend: the Task-4 objective at the default radius ran
//   909, 52.3, 6.84, 6.12, 4.79, 6.41, 2.91, 26.3, 0.968, 86.9, 3.4e-4,
//   1.1e-5, 5.1e-18
// -- three increases, one of them by a factor of 90, before the final
// quadratic collapse.
//
// RE-MEASURED WITH THE TRUST REGION: 29 majors (5 of them rejected trials) and ZERO
// objective increases -- the funnel's f-type branch is the whole of HS1's
// acceptance test, because h == 0 here. The count went UP, which is what
// buying monotone descent on Rosenbrock costs: the lucky 90x excursion the
// unglobalized run took was also a shortcut. FunnelIsMonotoneInFOnHs1 asserts
// the descent half; this test keeps asserting the outcome. The budget stays
// deliberately loose (40 against an observed 29): the claim worth pinning is
// "reaches the solution", not an exact count.
TEST(SqpSolverBounds, Hs1RosenbrockReachesTheSolution) {
    Vec x_star(2);
    x_star << 1.0, 1.0;
    SqpOptions opts = with_sqp_walk();
    opts.common.max_iterations = 60;
    expect_solves_to(1, x_star, 1e-5, 1e-8, opts, /*major_budget=*/40, "hs1");
}

// HS3: f = x2 + 1e-5 (x2 - x1)^2 with x2 >= 0. x* = (0, 0), f* = 0, and the
// bound at x2 is ACTIVE there carrying z2 = 1 -- so this is the fixture that
// exercises the reduced stationarity measure's active-bound branch end to
// end. The full-step loop observed 10 majors at the default radius, the count
// tracking 1/trust_region_initial exactly (40 at 0.25, 20 at 0.5, 10 at 1, 5 at 2, 2 at 5),
// because
// the Newton step wants p1 ~ -10 and a FIXED radius truncated it to trust_region_initial
// every major.
//
// RE-MEASURED WITH THE TRUST REGION: 4 majors. The radius is no longer fixed -- HS3's
// objective is exactly quadratic, so every step is "very successful" by the
// growth rule's ratio test and the radius runs 1, 2, 4, 8 until the step is
// interior. SqpSolverTrustRegion.RadiusGrowsOnStrongSteps pins that sequence
// itself; here it is only the reason the count moved.
TEST(SqpSolverBounds, Hs3ReachesItsBoundConstrainedSolution) {
    Vec x_star(2);
    x_star << 0.0, 0.0;
    SqpOptions opts = with_sqp_walk();
    opts.common.max_iterations = 60;
    expect_solves_to(3, x_star, 1e-4, 1e-8, opts, /*major_budget=*/40, "hs3");

    // the record's sqp->trust_region_binding.value_or(false) must actually be OBSERVED TRUE
    // somewhere in the suite, or the field is untested and hard-coding it to false would pass
    // everything. HS3 is where it is unmissable: the Newton step wants
    // p1 ~ -10 against a radius of 1, so the radius binds on 9 of this
    // solve's 11 rows (measured) and releases only as the iterate closes on
    // x*. TrustRegionIsCenteredOnTheCurrentIterate checks the complementary
    // half -- that a binding radius is never EXCEEDED.
    const HsProblem p = make_hs(3);
    SqpSolver driver(opts);
    const SqpResult sol =
        driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
    const Index binding =
        std::count_if(sol.history.begin(), sol.history.end(), [](const IterationRecord &h) {
            return h.sqp->trust_region_binding.value_or(false);
        });
    EXPECT_GT(binding, 0)
        << "trust_region_binding was never set on a fixture whose radius provably binds";
    EXPECT_LT(binding, static_cast<Index>(sol.history.size()))
        << "the radius must also RELEASE as the iterate converges";
    ::testing::Test::RecordProperty("hs3_tr_binding_rows",
                                    fmt::format("{}/{}", binding, sol.history.size()));
}

// HS5: an INTERIOR optimum inside the box [-1.5,4] x [-3,3]. Observed:
// 4 majors at the default radius, f* matched to 12 digits.
//
// THE RADIUS SENSITIVITY THAT USED TO BE HERE IS GONE, and the prose that
// described it was false in all three of its claims once the trust-region loop landed, so
// it is replaced rather than annotated. The full-step loop measured: kOptimal at
// trust_region_initial = 0.25 .. 1.5; a permanent 2-CYCLE ending kIterationLimit at
// trust_region_initial = 2 and 3; and
// convergence to a DIFFERENT stationary point (f = 1.228) at trust_region_initial = 5.
// RE-MEASURED with globalization and radius management:
//     trust_region_initial =  1 -> kOptimal, 4 majors, 0 rejected, radius held at 1
//     trust_region_initial =  2 -> kOptimal, 6 majors, 1 rejected, radius down to 1
//     trust_region_initial =  3 -> kOptimal, 6 majors, 1 rejected, radius down to 1.5
//     trust_region_initial =  5 -> kOptimal, 7 majors, 2 rejected, radius down to 1.25
//     trust_region_initial = 10 -> kOptimal, 8 majors, 3 rejected, radius down to 1.25
// every one of them at the TRUE f* = -1.913222954981. The wrong-stationary-
// point outcome at trust_region_initial = 5 is gone too: the funnel rejects the step that
// used to walk there. So the fixture is no longer radius-sensitive in any of
// the ways that motivated the note -- the sensitivity was the FIXED radius,
// and the surviving pins for that are Hs5ConvergesFromATooLargeRadiusAfter-
// Shrinking (trust_region_initial = 2) and TrustRegionIsCenteredOnTheCurrentIterate
// (trust_region_initial = 10).
//
// SUCCESSOR NOTE, DISCHARGED: the budget below is still calibrated
// against a measurement -- 4 majors, 0 rejections, radius held at 1.0. Note
// the radius is held by the RATIO conjunct here, not the tr_binding one: the
// first step does reach the radius but is not strong enough to earn a bigger
// one (RadiusHoldsWhenEitherGrowthConjunctFails pins the two conjuncts on
// fixtures where each is decisive on its own).
TEST(SqpSolverBounds, Hs5ReachesItsInteriorSolution) {
    Vec x_star(2);
    x_star << -0.5471975511965977, -1.547197551196598;
    SqpOptions opts = with_sqp_walk();
    expect_solves_to(5, x_star, 1e-6, 1e-9, opts, /*major_budget=*/12, "hs5");
}

// Not in the brief's (b), but the only shipped problem with general
// inequalities: it pins that lambda_i, the ineq_active warm-start channel and
// the complementarity self-check all work. Observed: 2 majors, f* exact.
TEST(SqpSolverBounds, Hs76ReachesItsInequalityConstrainedSolution) {
    Vec x_star(4);
    x_star << 0.2727272727272727, 2.090909090909091, 0.0, 0.5454545454545454;
    SqpOptions opts = with_sqp_walk();
    expect_solves_to(76, x_star, 1e-6, 1e-12, opts, /*major_budget=*/10, "hs76");
}

// =========================================================================
// SqpSolverWarmStart -- (c) warm QP seeding.
// =========================================================================

// THE BRIEF'S TEST (c): late majors cost <= 2 minor iterations. Asserted on
// the recorded history, and then corroborated by re-solving the SAME
// subproblems COLD -- because "2 minor iterations" is only evidence of warm
// seeding if the cold solve costs more, which is exactly what
// replay_cold_vs_warm measures.
//
// Observed on HS3 (10 majors at the default radius): every major after the
// first costs 2 warm against 3 cold. On HS76: 6 cold / 6 warm on major 0
// (the first solve IS cold), 6 cold / 3 warm on major 1.
//
// THE RADIUS IS DELIBERATELY PINNED (trust_region_max == trust_region_initial) so that
// this fixture stays COUNTER-IDENTICAL to the full-step loop's measurement -- the numbers
// above are still the numbers, and what is being tested is warm SEEDING, not
// radius management. Left free, HS3's radius doubles every major (its
// objective is exactly quadratic, so every step is "very successful") and the
// solve finishes in 4 majors with barely a late major to speak of; that is
// SqpSolverTrustRegion.RadiusGrowsOnStrongSteps's subject, and it is asserted
// there. The one Task-6 property this test must still confirm is that the
// replay is comparable at all: replay_cold_vs_warm takes every step it
// computes, so it reproduces the driver's trajectory only if the driver
// rejected nothing.
TEST(SqpSolverWarmStart, WarmSeedingKeepsLateSubproblemsCheap) {
    const HsProblem p = make_hs(3);
    SqpOptions opts = with_sqp_walk();
    opts.common.max_iterations = 60;
    opts.trust_region_max =
        opts.trust_region_initial; // no growth: the full-step loop's fixed-radius trajectory
    SqpSolver driver(opts);
    const SqpResult sol =
        driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
    record_history(sol, "hs3_warm");

    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    ASSERT_EQ(sol.counters.rejected_steps, 0) << "the replay below cannot follow a rejected step";
    ASSERT_GE(sol.counters.major_iters, 4) << "fixture must have 'late' majors to speak of";

    // Every major AFTER the first (i.e. every warm-seeded one) is cheap.
    for (const IterationRecord &h : sol.history) {
        if (!h.sqp->qp_solved.value_or(false) || h.iteration == 0) {
            continue;
        }
        // Declared pin move: 2 -> 3. The TERMINAL POLISH
        // (walk_engine.h section 5) re-solves each certified subproblem's point mu-free
        // on its final face, and trial 9's warm-seeded subproblem spends one more
        // pass reaching the better point. The claim -- that a warm-seeded major is
        // CHEAP, and cheaper than the same subproblem cold -- is the bound here and
        // the cold/warm comparison below, both of which hold at 3.
        EXPECT_LE(h.sqp->qp_minor_iterations.value_or(0), 3) << "trial " << h.iteration;
    }

    // ... and cheaper than the identical subproblem solved cold.
    const ColdWarmMinors cw =
        replay_cold_vs_warm(*p.model, opts, sol.counters.major_iters, radii_of(sol));
    ASSERT_EQ(cw.cold.size(), cw.warm.size());
    ASSERT_GE(cw.warm.size(), 2u);
    // The replay must reproduce the driver's own warm costs -- if it does
    // not, the driver is seeding differently from what this test claims.
    // 12b-2: major k's subproblem is on record k + 1 (the record of the point it reached).
    ASSERT_GT(sol.history.size(), cw.warm.size());
    for (std::size_t k = 0; k < cw.warm.size(); ++k) {
        EXPECT_EQ(cw.warm[k], sol.history[k + 1].sqp->qp_minor_iterations.value_or(-1))
            << "major " << k;
    }
    // IterationRecord::step_norm must be the displacement ACTUALLY APPLIED to the
    // iterate, not merely some norm the driver happened to record: the replay
    // measures ||x_{k+1} - x_k||inf from its own iterates and they must agree
    // row for row. The funnel's acceptance test reads this field to decide
    // whether a step was worth taking, so a drift between "recorded" and
    // "applied" would be silent and load-bearing.
    ASSERT_EQ(cw.warm_step_norm.size(), cw.warm.size());
    for (std::size_t k = 0; k < cw.warm_step_norm.size(); ++k) {
        ASSERT_TRUE(sol.history[k + 1].step_norm.has_value()) << "major " << k;
        EXPECT_NEAR(*sol.history[k + 1].step_norm, cw.warm_step_norm[k],
                    1e-12 * (1.0 + cw.warm_step_norm[k]))
            << "major " << k;
    }

    Index strictly_cheaper = 0;
    for (std::size_t k = 1; k < cw.warm.size(); ++k) {
        EXPECT_LE(cw.warm[k], cw.cold[k]) << "major " << k;
        if (cw.warm[k] < cw.cold[k]) {
            ++strictly_cheaper;
        }
    }
    EXPECT_GT(strictly_cheaper, 0)
        << "warm seeding never beat a cold solve -- the seed is not being used";
    ::testing::Test::RecordProperty("hs3_strictly_cheaper_majors",
                                    static_cast<int>(strictly_cheaper));
}

// The same comparison where the active set is genuinely non-trivial: HS76
// has three general inequality rows and four bounds, so the warm seed
// carries an ineq_active labeling and not just bound states.
TEST(SqpSolverWarmStart, WarmSeedingCarriesTheGeneralRowActiveSet) {
    const HsProblem p = make_hs(76);
    SqpOptions opts;
    SqpSolver driver(with_sqp_walk(opts));
    const SqpResult sol =
        driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    ASSERT_GE(sol.counters.major_iters, 2);
    ASSERT_EQ(sol.counters.rejected_steps, 0) << "the replay below cannot follow a rejected step";

    const ColdWarmMinors cw =
        replay_cold_vs_warm(*p.model, opts, sol.counters.major_iters, radii_of(sol));
    ASSERT_GE(cw.warm.size(), 2u);
    EXPECT_EQ(cw.cold[0], cw.warm[0]) << "the first solve is cold either way";
    EXPECT_LT(cw.warm[1], cw.cold[1]) << "observed: 3 warm against 6 cold";
    ::testing::Test::RecordProperty("hs76_major1",
                                    fmt::format("cold={} warm={}", cw.cold[1], cw.warm[1]));
}

// =========================================================================
// SqpSolverGlobalization -- what the funnel guarantees, on the exact
// fixtures where full-step SQP was measured to guarantee nothing.
// =========================================================================

// THE SUCCESSOR TO FullStepIsNotMonotoneOnHs1, executed per that test's own
// instruction ("DELETE the two 'increases > 0' assertions and replace them
// with the funnel's actual monotonicity contract ... Keep the recorded trajectory
// properties either way").
//
// FULL-STEP SQP MEASURED, at the default radius: the objective ran 909, 52.3, 6.84,
// 6.12, 4.79, 6.41, 2.91, 26.3, 0.968, 86.9, 3.4e-4, ... -- three increases,
// one of them by a factor of 90. That is now 0 increases; the trajectory
// properties below record the replacement.
//
// WHAT THE FUNNEL ACTUALLY GUARANTEES, and it is NOT "f is monotone" in
// general -- getting this wrong would be asserting something the algorithm
// does not promise. KLV Algorithm 2 has two acceptance branches:
//   * f-TYPE (Eq. (10) holds, Eq. (11) tested): f_new <= f_old - sigma*pred_df
//     with pred_df >= delta*h^2 >= 0, so f is non-increasing on such a step;
//   * h-TYPE (Eq. (10) fails, Eq. (12) tested): the trial is judged on h
//     ALONE and f MAY RISE. All that is promised there is h_new <= beta*tau,
//     i.e. the trial stays strictly inside a funnel width that then TIGHTENS
//     (Eq. (13)) and never re-widens.
// So the honest contract has two halves, and they are asserted separately:
// f-decrease on f-type steps, and h bounded by the funnel width throughout.
//
// HS1 IS THE f-TYPE HALF IN PURE FORM. Its only constraint is a bound, and
// bounds are excluded from h by construction (funnel.h's h note), so
// h == 0 on every iterate, Eq. (10) reads pred_df >= 0, and EVERY accepted
// step is f-type. Hence f monotone, unconditionally.
TEST(SqpSolverGlobalization, FunnelIsMonotoneInFOnHs1) {
    const HsProblem p = make_hs(1);
    SqpOptions opts;
    opts.common.max_iterations = 60;
    SqpSolver driver(with_sqp_walk(opts));
    const SqpResult sol =
        driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
    record_history(sol, "hs1_monotone");

    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    EXPECT_GT(sol.counters.rejected_steps, 0)
        << "the fixture must actually exercise rejection, or the monotonicity below is free";

    Index f_increases = 0;
    Index kkt_increases = 0;
    Index h_type = 0;
    double worst_f_jump = 1.0;
    for (std::size_t k = 0; k < sol.history.size(); ++k) {
        const IterationRecord &h = sol.history[k];
        EXPECT_DOUBLE_EQ(h.sqp->violation_l1, 0.0) << "HS1 has no general constraints";
        if (h.sqp->qp_solved.value_or(false) &&
            h.sqp->qp_status.value_or(hven::QpStatus::kOptimal) == QpStatus::kOptimal &&
            h.sqp->verdict.value_or(hven::StepVerdict::kReject) ==
                StepVerdict::kAcceptFeasibilityStep) {
            ++h_type;
        }
        if (k == 0) {
            continue;
        }
        if (sol.history[k].f.value() > sol.history[k - 1].f.value()) {
            ++f_increases;
            worst_f_jump =
                std::max(worst_f_jump, sol.history[k].f.value() / sol.history[k - 1].f.value());
        }
        if (std::max(sol.history[k].stationarity_caller, sol.history[k].feasibility_caller) >
            std::max(sol.history[k - 1].stationarity_caller,
                     sol.history[k - 1].feasibility_caller)) {
            ++kkt_increases;
        }
    }

    // THE REPLACEMENT CONTRACT. Every row -- rejected trials included, since
    // a rejected trial leaves the iterate and therefore f exactly where they
    // were -- is <= its predecessor.
    EXPECT_EQ(f_increases, 0) << "the funnel accepts an f-type step only under KLV Eq. (11), "
                                 "which cannot admit an objective increase at h = 0";
    EXPECT_EQ(h_type, 0) << "at h == 0 the switching condition cannot fail, so no step here is "
                            "h-type -- if this fires, the pred_df SIGN is wrong (see carry 1)";
    // The KKT RESIDUAL is deliberately NOT asserted monotone: nothing in KLV
    // claims it, and it is not what the acceptance test reads. Recorded.
    ::testing::Test::RecordProperty("hs1_f_increases", static_cast<int>(f_increases));
    ::testing::Test::RecordProperty("hs1_kkt_increases", static_cast<int>(kkt_increases));
    ::testing::Test::RecordProperty("hs1_worst_f_jump", fmt::format("{:.4g}", worst_f_jump));
    ::testing::Test::RecordProperty("hs1_rejected", static_cast<int>(sol.counters.rejected_steps));
    ::testing::Test::RecordProperty("hs1_majors", static_cast<int>(sol.counters.major_iters));
}

// THE OTHER HALF OF THE CONTRACT, on the fixtures that HAVE an h to speak of:
// the constraint violation never leaves the funnel, and f falls on every
// f-type step. Asserted against the width the funnel was SEEDED with,
// tau_0 = max(tau_bar, kappa_bar * h_0) (KLV Eq. (9)), which bounds every
// later width because the update Eq. (13) is monotonically non-increasing --
// so `h <= tau_0` on every accepted iterate is implied by Eq. (8) alone and
// needs nothing exposed from inside the strategy.
TEST(SqpSolverGlobalization, FunnelKeepsIteratesInsideItsWidth) {
    for (const int number : {6, 7, 76}) {
        const HsProblem p = make_hs(number);
        SqpOptions opts;
        opts.common.max_iterations = 60;
        SqpSolver driver(with_sqp_walk(opts));
        const SqpResult sol =
            driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
        record_history(sol, fmt::format("hs{}_funnel", number));
        ASSERT_EQ(sol.status, SolveStatus::kOptimal) << "HS" << number;

        ASSERT_FALSE(sol.history.empty());
        const double tau0 =
            std::max(kFunnelTauBar, kFunnelKappaBar * sol.history[0].sqp->violation_l1);
        Index f_type = 0, h_type = 0, f_rises_on_h_type = 0;
        for (std::size_t k = 0; k < sol.history.size(); ++k) {
            const IterationRecord &h = sol.history[k];
            EXPECT_LE(h.sqp->violation_l1, tau0) << "HS" << number << " trial " << h.iteration;
            if (!h.sqp->qp_solved.value_or(false) ||
                h.sqp->qp_status.value_or(hven::QpStatus::kOptimal) != QpStatus::kOptimal ||
                k + 1 >= sol.history.size()) {
                continue;
            }
            const double f_next = sol.history[k + 1].f.value();
            if (h.sqp->verdict.value_or(hven::StepVerdict::kReject) ==
                StepVerdict::kAcceptObjectiveStep) {
                ++f_type;
                // KLV Eq. (11) with sigma > 0 and pred_df >= delta*h^2 >= 0.
                EXPECT_LE(f_next, h.f.value() + 1e-12 * (1.0 + std::abs(h.f.value())))
                    << "HS" << number << " trial " << h.iteration << ": an f-type step must not "
                    << "increase the objective";
            } else if (h.sqp->verdict.value_or(hven::StepVerdict::kReject) ==
                       StepVerdict::kAcceptFeasibilityStep) {
                ++h_type;
                if (f_next > h.f) {
                    ++f_rises_on_h_type;
                }
            }
        }
        ::testing::Test::RecordProperty(fmt::format("hs{}_step_types", number),
                                        fmt::format("f={} h={} f_rose_on_h_type={} tau0={:g}",
                                                    f_type, h_type, f_rises_on_h_type, tau0));
    }
}

// With no radius management, a radius that is merely somewhat too large turns
// a 4-major solve into a permanent 2-CYCLE. HS5 at trust_region_initial = 2.0 (against a
// default of 1.0) alternates between two corners of its box forever: the
// recorded residuals repeat with period 2 to the last bit. This is the
// trust-region-update argument for the funnel and its radius rule, and it is why
// Hs5ReachesItsInteriorSolution above states its radius window explicitly.
//
// SUCCESSOR INSTRUCTION, written before the funnel existed. A radius update rule
// is exactly what breaks this cycle: the first rejected step shrinks the
// radius into HS5's good window and the solve converges. So this test is
// EXPECTED to fail with kOptimal once the funnel lands. When it does: rewrite it
// as the positive statement -- HS5 from trust_region_initial = 2.0 now CONVERGES to
// f* = -1.913222954981, in some bounded number of majors, having shrunk the
// radius at least once (assert on whatever radius-history field the funnel or the
// diagnostics history exposes). Do not simply raise trust_region_initial to keep the cycle alive;
// the cycle is not worth preserving once the mechanism that prevents it exists.
// THE SUCCESSOR, executed exactly as instructed: the positive statement,
// with the radius shrink asserted on IterationRecord::tr_radius (the field the
// instruction anticipated). trust_region_initial is deliberately left at the cycling value
// of 2.0 rather than raised.
//
// FULL-STEP SQP MEASURED: kIterationLimit after 20 majors, the residual sequence repeating
// with period 2 to the last bit, f nowhere near f*. The mechanism that breaks
// it is one rejection: the first trial from the box corner fails KLV Eq. (11),
// the radius halves to 1.0 -- HS5's good window, where full-step SQP already
// converged in 4 majors -- and the solve proceeds.
TEST(SqpSolverGlobalization, Hs5ConvergesFromATooLargeRadiusAfterShrinking) {
    const HsProblem p = make_hs(5);
    SqpOptions opts;
    opts.trust_region_initial = 2.0;
    opts.common.max_iterations = 20;
    SqpSolver driver(opts);
    const SqpResult sol =
        driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
    record_history(sol, "hs5_cycle");

    EXPECT_EQ(sol.status, SolveStatus::kOptimal);
    EXPECT_LT(sol.counters.major_iters, opts.common.max_iterations)
        << "it stopped early, not on the budget";
    EXPECT_LE(sol.counters.major_iters, 10); // observed: 6
    EXPECT_NEAR(sol.f, p.f_star, 1e-9);
    EXPECT_NEAR(sol.x(0), -0.5471975511965977, 1e-6);
    EXPECT_NEAR(sol.x(1), -1.547197551196598, 1e-6);

    // THE MECHANISM, not just the outcome: at least one trial was rejected
    // and the radius actually came down below where it started.
    EXPECT_GE(sol.counters.rejected_steps, 1);
    double min_radius = std::numeric_limits<double>::infinity();
    for (const IterationRecord &h : sol.history) {
        min_radius = std::min(min_radius, h.sqp->trust_radius);
    }
    EXPECT_LT(min_radius, opts.trust_region_initial)
        << "the radius never shrank, so this is not the fix";
    ::testing::Test::RecordProperty("hs5_min_radius", fmt::format("{:g}", min_radius));
    ::testing::Test::RecordProperty("hs5_rejected", static_cast<int>(sol.counters.rejected_steps));

    // The period-2 cycle is GONE: no two rows two apart repeat to the bit.
    Index repeats = 0;
    for (std::size_t k = 0; k + 2 < sol.history.size(); ++k) {
        if (std::max(sol.history[k].stationarity_caller, sol.history[k].feasibility_caller) ==
            std::max(sol.history[k + 2].stationarity_caller,
                     sol.history[k + 2].feasibility_caller)) {
            ++repeats;
        }
    }
    EXPECT_EQ(repeats, 0);
}

// SUBPROBLEM FAILURE ROUTING, and the INTERIM caveat on it. A locally infeasible
// linearization ends the solve today; Tasks 6b/8/9 are what will instead
// shrink the radius, go elastic, or restore. HS7 from its published (2, 2) at
// the DEFAULT radius is a live instance: the radius is too small for the
// linearized equality to be satisfiable from major 2's iterate, the engine
// reports kInfeasible, and the driver propagates it verbatim. The same
// problem at trust_region_initial = 10 converges (PublishedStartsAlsoConverge), which is
// precisely the point -- the failure is the fixed radius, not the problem.
//
// SUCCESSOR INSTRUCTION, written before the shrink-retry and the elastic tier
// existed. Neither of the two mechanisms that will handle this exists yet: the
// shrink-retry (re-solve the SAME linearization at a smaller radius before giving
// up) and elastic mode (relax the linearized constraints with a penalty when no radius makes
// them consistent). Once EITHER lands this test must change, and the change
// differs by which:
//   - The shrink-retry alone: the expected status becomes kOptimal for this fixture
//     (a smaller radius is exactly what makes HS7's linearization
//     satisfiable here -- trust_region_initial = 1.0 fails while the SAME problem at
//     trust_region_initial = 10 already converges today), and the assertion to keep is
//     that the retry was RECORDED, not that the driver silently succeeded.
//   - The elastic tier alone: the status becomes kOptimal via an elastic major;
//     counters.restoration_iters -- asserted == 0 everywhere today -- becomes
//     the thing to assert nonzero.
// Either way, keep a fixture that still reaches the propagation branch (a
// genuinely inconsistent NLP, not merely a badly sized radius), because the
// branch itself must stay reachable and tested.
//
// ============================ TRUST-REGION LOOP UPDATE =============================
//
// EXECUTED, and by an unanticipated route: neither the shrink-retry nor the elastic
// tier, but the trust-region loop's RADIUS GROWTH. HS7 from (2, 2) at
// trust_region_initial = 1.0 now converges
// (kOptimal in 10 majors, observed) because the radius no longer stays at 1.0
// -- the early steps are strong, it doubles past the value at which major 2's
// linearization was unsatisfiable, and the run turns into the trust_region_initial = 10
// run PublishedStartsAlsoConverge already recorded. The failure really was
// "the FIXED radius, not the problem", exactly as this test said; it just
// took the growth half of the radius rule rather than the shrink half.
//
// This is a DEVIATION FROM THE ORIGINAL EXPECTATION, which carried HS7
// -at-the-default-radius forward as a known-kInfeasible fixture for the elastic tier.
// It is recorded rather than reverted: nothing here special-cases HS7, and
// suppressing legitimate radius growth to preserve a failing fixture would be
// exactly the "do not simply raise trust_region_initial to keep the cycle alive" mistake
// the sibling test warns about. The elastic tier needs a fixture reaching restoration,
// and SqpSolverTrustRegion.RejectionCountReachesTheRestorationGate is a
// better one -- it is engineered to be radius-proof.
//
// THE PROPAGATION BRANCH ITSELF stays tested, per the instruction's closing
// requirement, on a GENUINELY inconsistent NLP: no radius makes
// InconsistentBoundedModel's linearization satisfiable, because the
// constraint asks for x0 = 5 inside a box that ends at 1.
TEST(SqpSolverGlobalization, Hs7AtTheDefaultRadiusNowConvergesByGrowingIt) {
    const HsProblem p = make_hs(7);
    SqpOptions opts; // trust_region_initial = 1.0: full-step SQP could not survive it here
    opts.common.optimality_tol = 1e-8;
    opts.common.feasibility_tol = 1e-8;
    SqpSolver driver(opts);
    const SqpResult sol =
        driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
    record_history(sol, "hs7_default_radius");

    EXPECT_EQ(sol.status, SolveStatus::kOptimal);
    EXPECT_LE(sol.counters.major_iters, 20); // observed: 10
    EXPECT_NEAR(sol.f, p.f_star, 1e-7);

    double max_radius = 0.0;
    for (const IterationRecord &h : sol.history) {
        max_radius = std::max(max_radius, h.sqp->trust_radius);
    }
    EXPECT_GT(max_radius, opts.trust_region_initial)
        << "the radius growth is the mechanism; without it this "
           "fixture is the kInfeasible propagation case";
    ::testing::Test::RecordProperty("hs7_max_radius", fmt::format("{:g}", max_radius));
}

namespace {

// A GENUINELY INCONSISTENT NLP, and inconsistent at every radius:
//
//     min 1/2 (x0^2 + x1^2)   s.t.  cE(x) = x0 - 5 = 0,   0 <= x <= 1.
//
// The linearized equality asks for p0 = 5 - x0 >= 4 while the subproblem's own
// box is 0 - x0 .. 1 - x0, i.e. |p0| <= 1 -- so no trust region, of any size,
// makes the QP feasible, and the engine's kInfeasible verdict is a fact about
// the model rather than about the radius. That is exactly the distinction the
// test it serves has to keep alive: shrinking, growing, restoring or going
// elastic will all still end here.
//
// THE ELASTIC TIER CONFIRMED THE PREDICTION and made it precise. Going elastic DOES
// still end here -- but no longer at the first subproblem, and no longer with
// a raw QP status: the tier relaxes the row, takes one h-reducing step to
// x = (1, 0), finds that from THERE nothing helps at all, and exits through
// the funnel's kRestore route. SqpSolverElastic.RhoEscalationIsBoundedAnd-
// Signals has the whole hand-derived trajectory; the test below keeps its own
// job, which is the two HISTORY SHAPES.
class InconsistentBoundedModel : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }

    double eval_f(const Vec &x) const override { return 0.5 * x.squaredNorm(); }
    Vec eval_grad(const Vec &x) const override { return x; }
    Vec eval_ce(const Vec &x) const override {
        Vec c(1);
        c << x(0) - 5.0;
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = obj_scale;
        h.insert(1, 1) = obj_scale;
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(1, 2);
        j.insert(0, 0) = 1.0;
        j.makeCompressed();
        return j;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
    }
    const Vec &lower() const override {
        static const Vec l = Vec::Zero(2);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Ones(2);
        return u;
    }
    Vec start_point() const override { return Vec::Constant(2, 0.5); }
};

} // namespace

// RE-MEASURED AND RENAMED WITH THE ELASTIC TIER (was SubproblemInfeasibilityPropagates). A
// kInfeasible subproblem no longer propagates -- the elastic tier owns it --
// so the old name described behaviour that is gone. What SURVIVES, and is
// what this test was really guarding, is (i) that this model still ends the
// solve rather than being rescued by the new tier, and (ii) the two history
// SHAPES, which the shrink-retry consumes on exactly this path.
//
// The two row-level assertions that flipped are stated with their old values
// in the comments below, since the flip IS the task's evidence:
//   qp_status was kInfeasible (the failing solve's own status), and is now
//     kOptimal -- the row reports the FINAL ELASTIC solve, which succeeded;
//     the kInfeasible that triggered the tier is recorded by elastic_applied.
//   verdict was kReject (the no-step default), and is now kRestore -- the
//     elastic tier's exhaustion signal, deliberately routed through the SAME
//     interim exit the funnel's own kRestore uses (sqp_solver.h).
// The sentence the old assertion carried -- "must NOT be confused with the
// funnel's kRestore route, where qp_status is kOptimal" -- is therefore no
// longer a distinction the history can draw with these two fields alone, and
// elastic_applied is what draws it now.
TEST(SqpSolverGlobalization, SubproblemInfeasibilityEndsTheSolveThroughTheElasticTier) {
    InconsistentBoundedModel model;
    SqpOptions opts; // trust_region_initial = 1.0
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
    record_history(sol, "inconsistent");

    EXPECT_EQ(sol.status, SolveStatus::kInfeasible);
    ASSERT_FALSE(sol.history.empty());
    const IterationRecord &last = sol.history.back();
    EXPECT_TRUE(last.sqp->qp_solved.value_or(false))
        << "the terminating row must record the subproblem the solve stopped on -- which is now "
           "the ELASTIC re-solve, not a failing one";
    EXPECT_TRUE(last.sqp->elastic.value_or(false))
        << "this is where the kInfeasible is recorded now";
    // The row keeps the MAIN QP's status; the final elastic rung's rides in `ladder`.
    ASSERT_TRUE(last.diagnostics.sqp->ladder.has_value());
    EXPECT_TRUE(last.diagnostics.sqp->ladder->exhausted);
    EXPECT_EQ(last.sqp->qp_status.value_or(hven::QpStatus::kOptimal),
              last.diagnostics.sqp->ladder->main_status);
    EXPECT_EQ(last.diagnostics.sqp->ladder->main_status, QpStatus::kInfeasible);
    EXPECT_EQ(last.diagnostics.sqp->ladder->entry, SqpElasticEntry::kVerifiedInfeasible)
        << "a main QP verified infeasible enters by that route";
    EXPECT_EQ(last.diagnostics.sqp->ladder->rung_status, QpStatus::kOptimal)
        << "the FINAL ELASTIC solve's status";
    EXPECT_EQ(last.sqp->verdict.value_or(hven::StepVerdict::kReject), StepVerdict::kRestore)
        << "the elastic tier was exhausted; that is the authoritative Algorithm-5 trigger and "
           "it exits through the same interim route as the funnel's own kRestore";
    EXPECT_GE(sol.counters.elastic_activations, 1);
    EXPECT_LT(sol.counters.major_iters, opts.common.max_iterations)
        << "it stopped early, not on the budget";
    // x is the final iterate reached, not a cleared vector.
    EXPECT_EQ(sol.x.size(), model.n());
    EXPECT_TRUE(std::isfinite(sol.f));

    // THE HISTORY HAS A DIFFERENT SHAPE ON THIS PATH, and the shrink-retry consumes
    // the history on exactly this path, so the shape is pinned here rather
    // than left to be rediscovered. 12b-2: a solve that stops ON a subproblem has a record per
    // major plus the TERMINAL record carrying that subproblem (at the same point), so
    // history.size() == major_iters + 1; every record but the stepless first carries a solved QP.
    EXPECT_EQ(sol.history.size(), static_cast<std::size_t>(sol.counters.major_iters) + 1u);
    EXPECT_FALSE(sol.history.front().sqp->qp_solved.has_value());
    for (std::size_t k = 1; k < sol.history.size(); ++k) {
        EXPECT_TRUE(sol.history[k].sqp->qp_solved.value_or(false)) << "record " << k;
    }

    // The complementary shape, for contrast: a solve that stops AT an iterate (converged) has
    // no terminal record, and its one record without a subproblem is the stepless first.
    const HsProblem q = make_hs(5);
    SqpSolver ok_driver{SqpOptions{}};
    const SqpResult ok =
        ok_driver.solve(hven::detail::problem_ref(*q.model), (*q.model).start_point());
    ASSERT_EQ(ok.status, SolveStatus::kOptimal);
    EXPECT_EQ(ok.history.size(), static_cast<std::size_t>(ok.counters.major_iters) + 1u);
    EXPECT_EQ(
        std::count_if(ok.history.begin(), ok.history.end(),
                      [](const IterationRecord &h) { return !h.sqp->qp_solved.value_or(false); }),
        1);
    EXPECT_FALSE(ok.history.front().sqp->qp_solved.has_value());
}

// =========================================================================
// SqpSolverTrustRegion -- the trust-region major loop.
//
// The full-step loop took every step the subproblem returned at a FIXED radius.
// The trust-region loop wires the funnel in between: the trial point is evaluated, the
// strategy judges it, and the radius moves -- x2 up to trust_region_max on a strong
// accepted step whose radius was binding, /2 on a rejection, with the
// rejected trial RE-SOLVED at the same iterate from the same H/g (hot-started
// through QpSolveOverrides, which exists for exactly this re-solve).
//
// Every constant in these tests is hand-derived from the fixture below and
// stated in the comment that uses it; the iteration counts are observations.
// =========================================================================

namespace {

// THE REJECTION FIXTURE, hand-derivable end to end:
//
//     f(x) = x0^4/4 - x0 + 1/2 x1^2,   no constraints, no finite bounds,
//     x_start = (0.5, 0).
//
// x1 starts AT its own minimizer, so its step is 0 on every trial and the
// arithmetic below is exactly the 1-D arithmetic in x0. (The second variable
// is not decoration: it makes H a genuine 2x2 and makes the QP's box, the
// engine's bound_state and its tr_active vectors non-degenerate.)
//
// WHY THE FIRST FULL STEP IS REJECTED. At x0 = 0.5: g0 = x0^3 - 1 = -0.875,
// W00 = 3 x0^2 = 0.75, so the QP's unconstrained step is p0 = 0.875/0.75 =
// 7/6, INTERIOR to trust_region_initial = 2 (this matters twice: the model is not
// truncated, and the solve exits with no pin at all, which is what lets the
// retry reuse the factorization). The model promises
//     pred_df = -(g^T p + 1/2 p^T W p) = 0.875*(7/6) - 0.375*(7/6)^2
//             = 1.0208333 - 0.5104167 = 0.5104167 > 0,
// but the quartic's true value at x0 + p = 5/3 is 1.929012 - 1.666667 =
// +0.262346 against f(0.5) = -0.484375: the objective RISES by 0.746721. h is
// identically 0 here, so KLV Eq. (10) makes every trial f-type
// (pred_df >= 0.999*0^2), and Eq. (11) then wants
// f_old - f_new >= 1e-4 * pred_df = 5.1e-5. It is -0.746721. REJECT.
//
// The shrink sequence, all four numbers hand-computed:
//   Delta = 2   -> p0 = 7/6 (interior), f_new = +0.262346, REJECT
//   Delta = 1   -> p0 = 1 (TR-pinned), pred_df = 0.5,     f_new = -0.234375,
//                  actual = -0.25,                         REJECT
//   Delta = 0.5 -> p0 = 0.5 (TR-pinned), pred_df = 0.34375, f_new = -0.75,
//                  actual = +0.265625 >= 1e-4*0.34375,      ACCEPT (f-type)
// and x0 + 0.5 = 1 is the EXACT minimizer of x0^4/4 - x0 (g = 1 - 1 = 0), so
// the next major converges with no step at all. The accepted trial's ratio
// actual/pred = 0.265625/0.34375 = 0.7727 clears kTrGrowThreshold = 0.75 and
// its radius was binding, so the radius doubles on the way out -- visible in
// the history even though the solve ends before spending it.
class FlatQuarticModel : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 0; }
    Index mi() const override { return 0; }

    double eval_f(const Vec &x) const override {
        return 0.25 * std::pow(x(0), 4) - x(0) + 0.5 * x(1) * x(1);
    }
    Vec eval_grad(const Vec &x) const override {
        Vec g(2);
        g << x(0) * x(0) * x(0) - 1.0, x(1);
        return g;
    }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &x, double obj_scale, const Vec &, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = obj_scale * 3.0 * x(0) * x(0);
        h.insert(1, 1) = obj_scale * 1.0;
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
    }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(2, -kInfBound);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(2, kInfBound);
        return u;
    }
    Vec start_point() const override {
        Vec x(2);
        x << 0.5, 0.0;
        return x;
    }
};

// THE RESTORATION-SIGNATURE FIXTURE. Engineered so that FunnelStrategy's five
// conjuncts all hold on the FOURTH consecutive trial at the start point --
// i.e. so that the driver's `rejections_at_iterate` wiring is what decides the
// verdict, and a driver that forgot to supply it would silently get kReject
// forever (the documented fail-safe).
//
//     f(x) = -10 x1 - 0.01 x0 + 0.0005 (x0^2 + x1^2)
//     cE(x) = x1 + 1000 x0^2 = 0,     x_start = (0, 0.5)
//
// h_old = |cE| = 0.5, so tau_0 = max(100, 1.25*0.5) = 100 (Eq. (9)).
// Je = (2000 x0, 1) = (0, 1) at the start, so the LINEARIZED equality forces
// p1 = -0.5 exactly, on every trial, at every radius >= 0.5 -- and the true
// violation of the trial point is then
//     cE(x + p) = (0.5 + p1) + 1000 (0 + p0)^2 = 1000 p0^2,
// i.e. pure second-order error, invisible to the QP. The objective's -0.01 x0
// term with the tiny 0.001 curvature drives p0 to the radius (its
// unconstrained minimizer is p0 = 10), so h_new = 1000*Delta^2:
//     Delta = 4   -> h_new = 16000 > 100   REJECT (rejections_at_iterate = 0)
//     Delta = 2   -> h_new =  4000 > 100   REJECT (1)
//     Delta = 1   -> h_new =  1000 > 100   REJECT (2)
//     Delta = 0.5 -> h_new =   250 > 100   conjunct (e) now holds: RESTORE (3)
// and every trial has pred_df < 0 (conjunct (c)): the model pays
// -(-10)*(-0.5) = -5 for the constraint-forced move in x1 and recovers only
// 0.01*Delta from x0. h_new >= h_old is conjunct (d), trivially. Note the
// radius CANNOT be shrunk once more without the linearization going
// infeasible (p1 = -0.5 needs Delta >= 0.5) -- which is exactly KLV Lemma 5
// case 1, the paper's own account of what this signature is detecting.
class SecondOrderInfeasibleModel : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }

    double eval_f(const Vec &x) const override {
        return -10.0 * x(1) - 0.01 * x(0) + 0.0005 * (x(0) * x(0) + x(1) * x(1));
    }
    Vec eval_grad(const Vec &x) const override {
        Vec g(2);
        g << 0.001 * x(0) - 0.01, 0.001 * x(1) - 10.0;
        return g;
    }
    Vec eval_ce(const Vec &x) const override {
        Vec c(1);
        c << x(1) + 1000.0 * x(0) * x(0);
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &le, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = obj_scale * 0.001 + le(0) * 2000.0;
        h.insert(1, 1) = obj_scale * 0.001;
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &x) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(1, 2);
        j.insert(0, 0) = 2000.0 * x(0);
        j.insert(0, 1) = 1.0;
        j.makeCompressed();
        return j;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
    }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(2, -kInfBound);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(2, kInfBound);
        return u;
    }
    Vec start_point() const override {
        Vec x(2);
        x << 0.0, 0.5;
        return x;
    }
};

// Wraps the real FunnelStrategy and records every StepContext the driver
// hands it, plus the verdict it returned. This is how the tests below observe
// the fields that have no other externally visible trace -- pred_df and
// rejections_at_iterate -- without the driver having to publish them.
struct StepLog {
    double h0 = -1.0;
    Index resets = 0;
    Index resumes = 0; // resume_from_restoration calls
    std::vector<StepContext> ctx;
    std::vector<StepVerdict> verdict;
};

class RecordingStrategy final : public GlobalizationStrategy {
  public:
    explicit RecordingStrategy(StepLog *log) : log_(log) {}

    void reset(double h0) override {
        inner_.reset(h0);
        log_->h0 = h0;
        ++log_->resets;
    }
    // A DECORATOR MUST FORWARD THIS EXPLICITLY. The base class's
    // default is written in terms of reset(), so a wrapper that forwards only
    // reset() would have its INNER funnel re-initialized (Eq. (9), width back
    // to tau_bar) where the driver asked for a re-basing (Eq. (13)) -- and
    // would report a second reset() that the driver never made. That is what
    // this recorder did before the override existed, observed as h0 changing
    // to the restored point's h.
    void resume_from_restoration(double h) override {
        inner_.resume_from_restoration(h);
        ++log_->resumes;
    }
    StepVerdict judge(const StepContext &ctx) override {
        const StepVerdict v = inner_.judge(ctx);
        log_->ctx.push_back(ctx);
        log_->verdict.push_back(v);
        return v;
    }
    // GL-0: a decorator forwards the cause, or its rejections count as `reject_other`.
    RejectCause last_reject_cause() const override { return inner_.last_reject_cause(); }

  private:
    FunnelStrategy inner_;
    StepLog *log_;
};

// Installs a RecordingStrategy factory on `opts`, logging into `log`.
void record_steps_into(SqpOptions &opts, StepLog *log) {
    opts.advanced.make_strategy = [log]() -> std::unique_ptr<GlobalizationStrategy> {
        return std::make_unique<RecordingStrategy>(log);
    };
}

} // namespace

// CARRY 1 (ledger, Task-5 review): pred_df MUST be the QP MODEL decrease
//     delta_m_f(p) = -(g^T p + 1/2 p^T W p)
// computed from the SUBPROBLEM'S OWN g/H at the CURRENT iterate -- never an
// actual objective difference f(x) - f(x+p), and never the negation of the
// above. Both mistakes are silent: the negation makes pred_df <= 0 on every
// healthy step, so KLV Eq. (10) (pred_df >= delta*h^2) fails everywhere and
// EVERY step becomes h-type, judged only against the funnel width and never
// against the Armijo condition the convergence proof's case 2 rests on.
//
// Pinned twice: once as pure arithmetic on a hand-computed 2-variable QP, and
// once end-to-end on the FlatQuarticModel trajectory (where the model decrease
// and the actual objective difference have OPPOSITE SIGNS, so no
// implementation that confuses the two can pass both).
TEST(SqpSolverTrustRegion, PredictedDecreaseIsTheQpModelDecrease) {
    // H = [[2, 1], [1, 4]] (stored upper-triangular), g = (-1, 3), p = (2, -1).
    //   g^T p     = -2 - 3 = -5
    //   H p       = (2*2 + 1*(-1), 1*2 + 4*(-1)) = (3, -2)
    //   p^T H p   = 2*3 + (-1)*(-2) = 8
    //   pred_df   = -(-5 + 0.5*8) = -(-1) = +1
    QpProblem qp;
    qp.H = SpMatRM(2, 2);
    qp.H.insert(0, 0) = 2.0;
    qp.H.insert(0, 1) = 1.0; // upper triangle only; the (1,0) mirror is implied
    qp.H.insert(1, 1) = 4.0;
    qp.H.makeCompressed();
    qp.g = Vec(2);
    qp.g << -1.0, 3.0;
    qp.Ae = Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
    qp.Ai = Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
    qp.be = Vec(0);
    qp.bi = Vec(0);
    qp.lower = Vec::Constant(2, -kInfBound);
    qp.upper = Vec::Constant(2, kInfBound);
    ASSERT_NO_THROW(qp.validate());

    Vec p(2);
    p << 2.0, -1.0;
    EXPECT_DOUBLE_EQ(predicted_decrease(qp, p), 1.0);

    // The OFF-DIAGONAL IS READ SYMMETRICALLY, and this is what pins it.
    // Reading H as the stored upper triangle alone -- [[2,1],[0,4]], the
    // mirror dropped -- gives
    //     H_upper p = (2*2 + 1*(-1), 0*2 + 4*(-1)) = (3, -4),
    //     p^T H_upper p = 2*3 + (-1)*(-4) = 10,
    //     pred_df = -(-5 + 5) = -0,
    // i.e. EXACTLY ZERO, not 8 and 1. The fixture is chosen so the two
    // readings differ, and the assertion is against 0 rather than against
    // some other nonzero value -- a pred_df of 0 is also the single worst
    // value to get wrong, since KLV Eq. (10) turns on its sign.
    EXPECT_NE(predicted_decrease(qp, p), 0.0);

    // A ZERO STEP predicts exactly zero decrease, on any model.
    EXPECT_DOUBLE_EQ(predicted_decrease(qp, Vec::Zero(2)), 0.0);

    // The sign convention, stated as its own assertion: a step ALONG the
    // gradient of a convex model predicts a decrease of the wrong sign.
    Vec uphill(2);
    uphill << -2.0, 1.0; // -p
    // g^T(-p) = +5, (-p)^T H (-p) = 8 -> pred_df = -(5 + 4) = -9 < 0.
    EXPECT_DOUBLE_EQ(predicted_decrease(qp, uphill), -9.0);
}

// THE BRIEF'S TEST (a). The first full step is rejected, the radius halves,
// and the SAME subproblem is re-solved at the same iterate -- hot-started, so
// the retry does not pay for a fresh factorization.
TEST(SqpSolverTrustRegion, RejectionShrinksAndRetriesHotly) {
    FlatQuarticModel model;
    SqpOptions opts = with_sqp_walk();
    opts.trust_region_initial = 2.0; // the first step (7/6) is INTERIOR to it, by design
    opts.common.max_iterations = 20;
    StepLog log;
    record_steps_into(opts, &log);

    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
    record_history(sol, "quartic");

    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    EXPECT_GE(sol.counters.rejected_steps, 1);
    EXPECT_EQ(sol.counters.rejected_steps, 2); // hand-derived: Delta = 2 and 1
    EXPECT_EQ(sol.counters.major_iters, 3);    // two rejected trials + one accepted
    ASSERT_EQ(sol.history.size(), 4u);         // + the converged terminal row

    // The funnel is started exactly once per solve, at h(x0) = 0.
    EXPECT_EQ(log.resets, 1);
    EXPECT_DOUBLE_EQ(log.h0, 0.0);

    // --- the hand-derived trajectory, row by row -------------------------
    ASSERT_EQ(log.ctx.size(), 3u);
    EXPECT_EQ(log.verdict[0], StepVerdict::kReject);
    EXPECT_EQ(log.verdict[1], StepVerdict::kReject);
    EXPECT_EQ(log.verdict[2], StepVerdict::kAcceptObjectiveStep);

    // Trial 1 at Delta = 2: the model promises 0.5104167 and the objective
    // RISES to +0.262346. pred_df is the MODEL decrease, so it is positive
    // here while the actual difference is negative -- carry 1's whole point.
    EXPECT_NEAR(log.ctx[0].pred_df, 0.5104166666666667, 1e-12);
    EXPECT_NEAR(log.ctx[0].f_old, -0.484375, 1e-12);
    EXPECT_NEAR(log.ctx[0].f_new, 0.2623456790123457, 1e-12);
    EXPECT_LT(log.ctx[0].f_old - log.ctx[0].f_new, 0.0);
    EXPECT_GT(log.ctx[0].pred_df, 0.0);
    EXPECT_FALSE(log.ctx[0].tr_active); // 7/6 < 2

    // Trial 2 at Delta = 1: TR-pinned, pred_df = 0.875 - 0.375 = 0.5.
    EXPECT_NEAR(log.ctx[1].pred_df, 0.5, 1e-12);
    EXPECT_NEAR(log.ctx[1].f_new, -0.234375, 1e-12);
    EXPECT_TRUE(log.ctx[1].tr_active);

    // Trial 3 at Delta = 0.5: pred_df = 0.4375 - 0.09375 = 0.34375, and the
    // objective finally falls, to the EXACT minimizer x0 = 1 (f = -0.75).
    EXPECT_NEAR(log.ctx[2].pred_df, 0.34375, 1e-12);
    EXPECT_NEAR(log.ctx[2].f_new, -0.75, 1e-12);

    // The radius history, recorded per trial: 2 -> 1 -> 0.5, then doubled on
    // the way out because the accepted step's radius was binding and its
    // ratio actual/pred = 0.7727 cleared kTrGrowThreshold.
    EXPECT_DOUBLE_EQ(sol.history[0].sqp->trust_radius, 2.0);
    EXPECT_DOUBLE_EQ(sol.history[1].sqp->trust_radius, 1.0);
    EXPECT_DOUBLE_EQ(sol.history[2].sqp->trust_radius, 0.5);
    EXPECT_DOUBLE_EQ(sol.history[3].sqp->trust_radius, 1.0);

    // The rejected trials describe the SAME iterate: same f, same residual,
    // and no iterate row in between. This is what "re-solve the same iterate"
    // means, and it is also the TR-CENTERING discipline (the retry re-centers
    // nothing -- seed.x stays zero).
    EXPECT_DOUBLE_EQ(sol.history[0].f.value(), sol.history[1].f.value());
    EXPECT_DOUBLE_EQ(sol.history[1].f.value(), sol.history[2].f.value());
    EXPECT_DOUBLE_EQ(
        std::max(sol.history[0].stationarity_caller, sol.history[0].feasibility_caller),
        std::max(sol.history[2].stationarity_caller, sol.history[2].feasibility_caller));
    for (const IterationRecord &h : sol.history) {
        EXPECT_LE(h.step_norm.value_or(0.0), h.sqp->trust_radius * (1.0 + 1e-9))
            << "trial " << h.iteration;
    }

    // Landed on the exact minimizer.
    EXPECT_NEAR(sol.x(0), 1.0, 1e-12);
    EXPECT_NEAR(sol.x(1), 0.0, 1e-12);
    EXPECT_NEAR(sol.f, -0.75, 1e-12);

    // --- THE HOT-START OBSERVATION (the whole point of QpSolveOverrides) ---------
    //
    // The retry re-solves the SAME QpProblem object (same H/g values, so the
    // values/structural hashes are unchanged) on the SAME engine with only
    // QpSolveOverrides::trust_region_radius different, seeded with the rejected solve's
    // own working set and x zeroed.
    //
    // ASSERTED AS THE OBSERVED VALUE, NOT AS == 0 UNCONDITIONALLY, per
    // walk_engine.h's HOT-START REUSE note: the four reuse conditions are
    // NECESSARY, not sufficient, and border_candidate's own checks (perturbed
    // pivots, schur_cap) can still force a rebuild. Here all three of the
    // conditions that ARE in this test's control hold on trial 2 -- (i) the
    // subproblem's H/g/Ae/Ai bytes are identical (it is literally the same
    // object, rebuilt only when the iterate moves), (ii) the effective
    // (primal_delta, dual_mu) pair is unchanged (no override is set for
    // either), and (iii) the previous solve exited with NO pin of any kind
    // (7/6 interior to Delta = 2, all bounds infinite), so the fresh seed's
    // all-kFree working set matches that exit exactly. Trial 3 is different
    // on (iii) ALONE and is recorded here rather than asserted at 0: its
    // predecessor exited TR-pinned at x0, and rule (a) reports a TR-pinned
    // index as kFree in bound_state, so the chained seed cannot reproduce
    // that pin and reuse-eligibility condition (b) fails by construction --
    // the same effect test_walk_engine_tr.cpp's ShrinkRadiusRetryReusesHotStart
    // documents at length.
    // 12b-2: trial k's subproblem is on record k + 1.
    EXPECT_EQ(sol.history[1].diagnostics.sqp->qp_factorizations.value_or(-1),
              1); // cold: K0 built once
    EXPECT_EQ(sol.history[2].diagnostics.sqp->qp_factorizations.value_or(-1),
              0); // hot: K0 reused outright
    ::testing::Test::RecordProperty(
        "quartic_factorizations",
        fmt::format("{} {} {}", sol.history[0].diagnostics.sqp->qp_factorizations.value_or(0),
                    sol.history[1].diagnostics.sqp->qp_factorizations.value_or(0),
                    sol.history[2].diagnostics.sqp->qp_factorizations.value_or(0)));
}

// THE BRIEF'S TEST (b). Delta grows on an easy problem, and stops at trust_region_max.
//
// HS3 (f = x2 + 1e-5 (x2 - x1)^2 from (10, 1)) is the fixture because its
// objective is EXACTLY QUADRATIC: the QP model is not an approximation at
// all, so actual == predicted to the last bit and the ratio is 1 on every
// step -- an unambiguous "strong step". Its Newton step wants x1 to move by
// -10 against trust_region_initial = 1, so the radius binds and the growth rule fires.
//
// Full-step SQP measured 10 majors here at a FIXED radius of 1 (the count tracked
// 1/trust_region_initial exactly). With doubling the radius runs 1, 2, 4, 8 and the fourth
// step lands on x* interior to its own radius.
TEST(SqpSolverTrustRegion, RadiusGrowsOnStrongSteps) {
    const HsProblem p = make_hs(3);
    {
        SqpOptions opts;
        opts.trust_region_initial = 1.0;
        opts.common.max_iterations = 60;
        SqpSolver driver(opts);
        const SqpResult sol =
            driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
        record_history(sol, "hs3_grow");

        ASSERT_EQ(sol.status, SolveStatus::kOptimal);
        EXPECT_EQ(sol.counters.rejected_steps, 0) << "no trial is rejected on an exact model";
        EXPECT_LE(sol.counters.major_iters, 6)
            << "observed 4, against Task 4's 10 at a fixed radius";

        double max_radius = 0.0;
        for (const IterationRecord &h : sol.history) {
            max_radius = std::max(max_radius, h.sqp->trust_radius);
            EXPECT_LE(h.step_norm.value_or(0.0), h.sqp->trust_radius * (1.0 + 1e-9))
                << "trial " << h.iteration;
        }
        EXPECT_GT(max_radius, opts.trust_region_initial) << "the radius never grew";
        EXPECT_DOUBLE_EQ(sol.history[0].sqp->trust_radius, 1.0);
        EXPECT_DOUBLE_EQ(sol.history[1].sqp->trust_radius, 2.0);
        EXPECT_DOUBLE_EQ(sol.history[2].sqp->trust_radius, 4.0);
        ::testing::Test::RecordProperty("hs3_max_radius", fmt::format("{:g}", max_radius));
    }
    { // trust_region_max is a CEILING, not a suggestion.
        SqpOptions opts;
        opts.trust_region_initial = 1.0;
        opts.trust_region_max = 2.0;
        opts.common.max_iterations = 60;
        SqpSolver driver(opts);
        const SqpResult sol =
            driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
        ASSERT_EQ(sol.status, SolveStatus::kOptimal);
        for (const IterationRecord &h : sol.history) {
            EXPECT_LE(h.sqp->trust_radius, opts.trust_region_max) << "trial " << h.iteration;
        }
        EXPECT_GT(sol.counters.major_iters, 4) << "a tighter ceiling must cost majors";
    }
}

// CARRY 2 (ledger, Task-5 review): the driver MUST supply
// StepContext::rejections_at_iterate -- the count of CONSECUTIVE rejections
// already burned at the CURRENT iterate, reset to 0 whenever the iterate
// moves. FunnelStrategy's restoration signature (conjunct (e)) is gated on
// it, and a driver that leaves it at its default 0 gets no kRestore verdict
// ever: fail-safe, but the signature would be dead code.
//
// Asserted on both sides: the COUNT SEQUENCE the strategy actually sees, and
// the kRestore verdict that count unlocks on the fifth trial.
//
// ============================ RESTORATION-PHASE UPDATE =============================
//
// THE COUPLING NOTE THIS TEST CARRIED HAS BEEN EXERCISED. kRestoreMinRejections
// was re-derived from the shrink factor and MOVED, 3 -> 4 (funnel.h has
// the derivation), so the trial at which conjunct (e) can first hold moved with
// it. THE FIXTURE'S RADIUS SCHEDULE IS RE-DERIVED ACCORDINGLY, trust_region_initial 4 -> 8:
// at the old start the fifth trial would have run at Delta = 0.25, where
// h_new = 1000*0.25^2 = 62.5 is INSIDE the funnel (tau = 100) and the trial is
// accepted rather than restored -- i.e. keeping trust_region_initial = 4 would have turned
// this into a test of a different thing. Starting one doubling higher keeps
// every trial's h_new above tau, so the schedule below is the old one with an
// extra row on the front, and each h_new is still 1000*Delta^2 exactly.
//
// The counts asserted here are written against the CONSTANT, not against the
// literal 4, so a future re-derivation fails on the fixture's arithmetic
// (which is hand-checked above) rather than silently passing.
TEST(SqpSolverTrustRegion, RejectionCountReachesTheRestorationGate) {
    SecondOrderInfeasibleModel model;
    SqpOptions opts;
    opts.trust_region_initial = 8.0;
    opts.common.max_iterations = 20;
    StepLog log;
    record_steps_into(opts, &log);

    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
    record_history(sol, "restore");

    // tau_0 = max(100, 1.25 * 0.5) = 100, from h(x_start) = 0.5.
    EXPECT_DOUBLE_EQ(log.h0, 0.5);

    // THE WIRING: 0, 1, 2, ... -- one per consecutive rejection at this
    // iterate, up to and including the trial that reaches the gate.
    ASSERT_GE(log.ctx.size(), static_cast<std::size_t>(kRestoreMinRejections) + 1u);
    for (std::size_t k = 0; k <= static_cast<std::size_t>(kRestoreMinRejections); ++k) {
        EXPECT_EQ(log.ctx[k].rejections_at_iterate, static_cast<Index>(k)) << "trial " << k;
        EXPECT_GT(log.ctx[k].h_old, kFunnelFeasEps);   // conjunct (b)
        EXPECT_LE(log.ctx[k].pred_df, 0.0);            // conjunct (c)
        EXPECT_GE(log.ctx[k].h_new, log.ctx[k].h_old); // conjunct (d)
        // Hand-derived violation: 1000 * Delta^2 at Delta = 8, 4, 2, 1, 0.5.
        EXPECT_NEAR(log.ctx[k].h_new, 1000.0 * std::pow(8.0 / std::pow(2.0, k), 2.0), 1e-6)
            << "trial " << k;
        const StepVerdict want = k < static_cast<std::size_t>(kRestoreMinRejections)
                                     ? StepVerdict::kReject
                                     : StepVerdict::kRestore;
        EXPECT_EQ(log.verdict[k], want)
            << "trial " << k
            << ": conjunct (e) needs rejections_at_iterate >= " << kRestoreMinRejections
            << "; a driver that never supplies it can only ever reject";
    }

    // RESTORATION ROUTING: the verdict is recorded on the history row and the driver
    // now ACTS on it -- the restoration phase runs (this fixture's own recovery
    // and its second, capped request are tested in test_sqp_restoration.cpp;
    // what is pinned here is only that the gate handed the request over).
    // 12b-2: the gate attempt (trial kRestoreMinRejections) is on the record after it.
    ASSERT_GE(sol.history.size(), static_cast<std::size_t>(kRestoreMinRejections) + 2u);
    const IterationRecord &gate_row =
        sol.history[static_cast<std::size_t>(kRestoreMinRejections) + 1u];
    EXPECT_EQ(gate_row.sqp->verdict.value_or(hven::StepVerdict::kReject), StepVerdict::kRestore);
    EXPECT_TRUE(gate_row.sqp->qp_solved.value_or(false));
    EXPECT_EQ(gate_row.sqp->qp_status.value_or(hven::QpStatus::kOptimal), QpStatus::kOptimal)
        << "the SUBPROBLEM was fine; it is the NLP step that had nowhere to go";
    EXPECT_GE(sol.counters.restoration_iters, 1) << "the phase must have run";
}

// The rejection counter RESETS when the iterate moves. Same fixture as (a),
// whose accepted third trial is followed by a converged major -- so the reset
// is observed by the count never exceeding 1 after an acceptance, and by the
// counter being 0 on the first trial of every new iterate.
TEST(SqpSolverTrustRegion, RejectionCountResetsWhenTheIterateMoves) {
    const HsProblem p = make_hs(1); // Rosenbrock: several rejection runs
    SqpOptions opts;
    opts.common.max_iterations = 100;
    StepLog log;
    record_steps_into(opts, &log);

    SqpSolver driver(with_sqp_walk(opts));
    const SqpResult sol =
        driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    ASSERT_FALSE(log.ctx.empty());

    Index expected = 0;
    Index runs = 0;
    for (std::size_t k = 0; k < log.ctx.size(); ++k) {
        EXPECT_EQ(log.ctx[k].rejections_at_iterate, expected) << "trial " << k;
        if (log.verdict[k] == StepVerdict::kReject) {
            if (expected == 0) {
                ++runs;
            }
            ++expected;
        } else {
            expected = 0; // the iterate moved
        }
    }
    EXPECT_GT(runs, 0) << "HS1 must actually reject something, or this pins nothing";
    ::testing::Test::RecordProperty("hs1_rejection_runs", static_cast<int>(runs));
}

// The strategy is PLUGGABLE (SqpOptions::make_strategy). Pinned with a
// strategy that accepts everything: the driver then reproduces the original
// full-step behaviour exactly, including HS5's 2-cycle at trust_region_initial = 2.0 --
// which is the cleanest available proof that the globalization, and not some
// incidental change to the loop, is what fixed that fixture.
TEST(SqpSolverTrustRegion, StrategyIsPluggable) {
    class AcceptEverything final : public GlobalizationStrategy {
      public:
        void reset(double) override {}
        StepVerdict judge(const StepContext &) override {
            return StepVerdict::kAcceptObjectiveStep;
        }
    };

    const HsProblem p = make_hs(5);
    SqpOptions opts;
    opts.trust_region_initial = 2.0;
    opts.common.max_iterations = 20;
    opts.advanced.make_strategy = []() -> std::unique_ptr<GlobalizationStrategy> {
        return std::make_unique<AcceptEverything>();
    };
    SqpSolver driver(opts);
    const SqpResult sol =
        driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());

    EXPECT_EQ(sol.status, SolveStatus::kIterationLimit)
        << "Task 4's cycle, reproduced by an accept-all "
           "strategy";
    EXPECT_EQ(sol.counters.rejected_steps, 0);
    for (const IterationRecord &h : sol.history) {
        EXPECT_DOUBLE_EQ(h.sqp->trust_radius, opts.trust_region_initial)
            << "nothing is ever rejected, so nothing shrinks";
    }

    // A factory that returns nullptr is a caller error, not a silent default.
    SqpOptions bad = opts;
    bad.advanced.make_strategy = []() -> std::unique_ptr<GlobalizationStrategy> { return nullptr; };
    SqpSolver bad_driver(bad);
    EXPECT_THROW(bad_driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point()),
                 std::invalid_argument);
}

// THE REJECTED-TRIAL HALF of SqpSolverContract.CallCountPerMajorIsBounded's
// budget, which that test cannot pin because none of its fixtures rejects
// anything. A rejected trial re-solves the SAME subproblem, so it costs:
//   * ONE eval_nlp at the trial point (the price of looking before leaping --
//     wasted, gradients and all, and documented as such in sqp_solver.h's
//     MODEL EVALUATION note), and
//   * NO eval_hess at all.
// The second is the load-bearing one: rebuilding the subproblem on a
// rejection would re-evaluate the most expensive thing a model computes AND
// change H/g, which would in turn destroy the hot-start reuse the retry
// depends on (the values hash would move).
TEST(SqpSolverTrustRegion, RejectedTrialsPayNoHessian) {
    CountingModel model(std::make_unique<FlatQuarticModel>());
    SqpOptions opts = with_sqp_walk();
    opts.trust_region_initial = 2.0;
    opts.common.max_iterations = 20;
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    ASSERT_EQ(sol.counters.rejected_steps, 2);
    ASSERT_EQ(sol.counters.major_iters, 3);

    // One evaluation per history row: 3 trials + the converged iterate.
    // f/cE/cI are read at every one of them regardless of verdict (the values-only
    // NlpModel::eval_values, on this default-impl model, calls eval_f itself
    // exactly once per row -- same count eval_nlp always paid).
    EXPECT_EQ(model.n_f, static_cast<Index>(sol.history.size()));
    EXPECT_EQ(model.n_f, 4);
    // n_grad is NOT 4 any more. funnel.h's judge() (this
    // fixture's own two rejections) reads f/h only, so a rejected trial's
    // gradient is never fetched -- only the loop-top evaluation and the ONE
    // accepted trial pay for it (sqp_solver.h's UPGRADE TO FULL sites), i.e.
    // 1 + steps_accepted, not one per row.
    EXPECT_EQ(model.n_grad, 1 + sol.counters.steps_accepted);
    EXPECT_EQ(model.n_grad, 2);
    // ONE Hessian for three subproblem solves: the two retries re-solved it.
    // The + 1 is the bridge's claim pass, not a fourth subproblem: this
    // fixture makes ONE solve(model, ...) call, which builds ONE
    // NlpModelAssembly over it, and laying one walks eval_hess once at the
    // start point (include/hven/detail/model/nlp_model_assembly.h's constructor
    // doc). FlatQuarticModel declares no rows of either kind, so no Jacobian
    // callback joins it. THE LOAD-BEARING HALF IS UNCHANGED: a rejection still
    // pays no Hessian, which is what `steps_accepted` on the right measures --
    // a subproblem rebuilt on rejection would make this read 3 + 1, not 1 + 1.
    EXPECT_EQ(model.n_hess, sol.counters.steps_accepted + 1);
    EXPECT_EQ(model.n_hess, 2);
    // The counter identity, on a shape where it DOES hold (stopped at an
    // iterate). SqpCounters documents why it is not general.
    EXPECT_EQ(sol.counters.steps_accepted, sol.counters.major_iters - sol.counters.rejected_steps);
}

// THE GROWTH RULE HAS TWO CONJUNCTS AND BOTH ARE PINNED
// HERE. Before this test, deleting either `row.tr_binding` or
// `actual_df >= kTrGrowThreshold * ctx.pred_df` from the radius update left
// the whole suite green -- the rule was asserted only where it FIRES
// (RadiusGrowsOnStrongSteps), never where it must NOT.
TEST(SqpSolverTrustRegion, RadiusHoldsWhenEitherGrowthConjunctFails) {
    { // (a) THE RADIUS WAS NOT BINDING. FlatQuarticModel from (1, 0.5),
      // which is hand-derivable to the last bit: x0 = 1 is ALREADY the
      // minimizer of the quartic coordinate (g0 = 1 - 1 = 0, so p0 = 0), and
      // the x1 coordinate is exactly 1/2 x1^2, so the QP model of the step
      // p1 = -0.5 is EXACT:
      //     pred_df = -(0.5*(-0.5) + 0.5*1*0.25) = 0.25 - 0.125 = 0.125,
      //     f(1, 0.5) = -0.625, f(1, 0) = -0.75, actual = 0.125,
      //     rho = 1 exactly.
      // The step is interior to trust_region_initial = 2 (0.5 < 2), so however perfect the
      // model was, nothing was learned about whether a LARGER radius would
      // have been usable -- and the radius must not move.
        FlatQuarticModel model;
        Vec x0(2);
        x0 << 1.0, 0.5;
        SqpOptions opts;
        opts.trust_region_initial = 2.0;
        opts.common.max_iterations = 20;
        StepLog log;
        record_steps_into(opts, &log);
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), x0);
        record_history(sol, "quartic_interior");

        ASSERT_EQ(sol.status, SolveStatus::kOptimal);
        ASSERT_EQ(log.ctx.size(), 1u);
        EXPECT_EQ(log.verdict[0], StepVerdict::kAcceptObjectiveStep);
        EXPECT_FALSE(log.ctx[0].tr_active) << "the fixture must NOT bind the radius";
        EXPECT_DOUBLE_EQ(log.ctx[0].pred_df, 0.125);
        EXPECT_DOUBLE_EQ(log.ctx[0].f_old - log.ctx[0].f_new, 0.125);
        // rho == 1 clears the ratio threshold outright, so the ONLY thing
        // holding the radius here is the tr_binding conjunct.
        const double rho = (log.ctx[0].f_old - log.ctx[0].f_new) / log.ctx[0].pred_df;
        EXPECT_DOUBLE_EQ(rho, 1.0);
        EXPECT_GE(rho, kTrGrowThreshold);

        ASSERT_EQ(sol.history.size(), 2u);
        EXPECT_DOUBLE_EQ(sol.history[0].sqp->trust_radius, 2.0);
        EXPECT_DOUBLE_EQ(sol.history[1].sqp->trust_radius, 2.0)
            << "the radius grew on a step that never reached it";
    }
    { // (b) THE STEP WAS WEAK. FlatQuarticModel at trust_region_initial = 0.75, hand-derived:
      //   p0 = 0.75 (the unconstrained model step is 7/6, so the radius BINDS),
      //   pred_df = 0.875*0.75 - 0.375*0.5625 = 0.65625 - 0.2109375 = 0.4453125,
      //   f(1.25) = 0.6103515625 - 1.25 = -0.6396484375,
      //   actual  = -0.484375 + 0.6396484375 = 0.1552734375,
      //   rho     = 0.1552734375 / 0.4453125 = 53/152 = 0.348684...
      // Eq. (11) accepts it (0.155 >= 1e-4 * 0.445), but rho is well inside
      // (0, 0.75): the model overpromised by a factor of three, so the radius
      // must be left exactly where it is.
        FlatQuarticModel model;
        SqpOptions opts;
        opts.trust_region_initial = 0.75;
        opts.common.max_iterations = 20;
        StepLog log;
        record_steps_into(opts, &log);
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
        record_history(sol, "quartic_weak");

        ASSERT_EQ(sol.status, SolveStatus::kOptimal);
        ASSERT_GE(log.ctx.size(), 1u);
        EXPECT_EQ(log.verdict[0], StepVerdict::kAcceptObjectiveStep);
        EXPECT_TRUE(log.ctx[0].tr_active) << "the fixture must BIND the radius, or (a) is retested";
        EXPECT_NEAR(log.ctx[0].pred_df, 0.4453125, 1e-12);
        const double rho = (log.ctx[0].f_old - log.ctx[0].f_new) / log.ctx[0].pred_df;
        // 159/1024 divided by 456/1024 = 53/152, exactly.
        EXPECT_NEAR(rho, 53.0 / 152.0, 1e-15);
        EXPECT_GT(rho, 0.0);
        EXPECT_LT(rho, kTrGrowThreshold);

        ASSERT_GE(sol.history.size(), 2u);
        EXPECT_DOUBLE_EQ(sol.history[0].sqp->trust_radius, 0.75);
        EXPECT_DOUBLE_EQ(sol.history[1].sqp->trust_radius, 0.75)
            << "a weak step must not earn a larger radius even with the radius binding";
    }
}

// THE REJECTED SUBPROBLEM'S MULTIPLIERS ARE DISCARDED.
// Leaking them (assigning lambda_e/lambda_i on the kReject path) left every
// test green, so the discard was asserted nowhere.
//
// WHY THE eval_hess RECORDER CANNOT SEE THIS. A rejection does not rebuild
// the subproblem -- that is the point of the hot-started retry, and
// RejectedTrialsPayNoHessian pins it -- so no eval_hess call happens during a
// rejection run at all, and the next one, after an acceptance, is handed the
// ACCEPTED step's multipliers either way. The leak is observable in exactly
// two places, and both are asserted below:
//   (1) the KKT MEASUREMENT of the unmoved iterate. Every history row of one
//       iterate reports grad_lag = grad f + Je^T lambda_e + Ji^T lambda_i at
//       the SAME x, so a leaked lambda changes the reported stationarity of a
//       point that did not move. On this fixture the QP prices its equality
//       row at lambda_e ~ 10, which very nearly annihilates grad f's second
//       entry: the leak would drop the recorded stationarity from 9.9995 to
//       ~0.01 between rows, a thousand-fold (999.95x) "improvement" at a
//       point where nothing happened.
//   (2) the RETURNED multipliers on an exit that never accepted a step, which
//       must still be the zeros the solve started with.
//
// THE BUDGET IS WHAT KEEPS THE SOLVE AT ONE ITERATE. Before the
// restoration phase existed, the kRestore verdict ENDED this solve and every
// row was therefore at the start point. It no longer does, so max_iter is set
// to exactly the number of trials the gate needs (kRestoreMinRejections + 1):
// the request is raised with no budget left to service it, the driver reports
// kIterationLimit, and the multipliers are still the zeros this test is about. That
// also covers the no-budget arm of the phase, which no other test reaches.
// trust_region_initial moves 4 -> 8 for the reason given at
// RejectionCountReachesTheRestorationGate.
TEST(SqpSolverTrustRegion, RejectedMultipliersAreDiscarded) {
    SecondOrderInfeasibleModel model;
    SqpOptions opts;
    opts.trust_region_initial = 8.0;
    opts.common.max_iterations = kRestoreMinRejections + 1;
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    // Five trials at ONE iterate (4 rejections, then the restoration signature).
    EXPECT_EQ(sol.status, SolveStatus::kIterationLimit);
    EXPECT_EQ(sol.counters.restoration_iters, 0) << "there was no budget to restore with";
    // 12b-2: + the terminal record of the refused restoration request (same point).
    ASSERT_EQ(sol.history.size(), static_cast<std::size_t>(kRestoreMinRejections) + 2u);
    ASSERT_EQ(sol.counters.rejected_steps, kRestoreMinRejections);

    // (1) BIT-IDENTICAL measurement rows: the iterate never moved, and neither
    // did the multipliers it is measured against.
    for (std::size_t k = 1; k < sol.history.size(); ++k) {
        EXPECT_DOUBLE_EQ(sol.history[k].stationarity_caller, sol.history[0].stationarity_caller)
            << "row " << k;
        EXPECT_DOUBLE_EQ(
            std::max(sol.history[k].stationarity_caller, sol.history[k].feasibility_caller),
            std::max(sol.history[0].stationarity_caller, sol.history[0].feasibility_caller))
            << "row " << k;
        EXPECT_DOUBLE_EQ(sol.history[k].f.value(), sol.history[0].f.value()) << "row " << k;
        EXPECT_DOUBLE_EQ(sol.history[k].sqp->violation_l1, sol.history[0].sqp->violation_l1)
            << "row " << k;
    }
    // The measurement is only load-bearing if the discarded multipliers would
    // have CHANGED it: |grad f| at the start point is ~10 and the QP's own
    // equality price is ~10 with Je = (0, 1), so a leak collapses it.
    EXPECT_NEAR(sol.history[0].stationarity_caller, 9.9995, 1e-9);

    // (2) Nothing was ever accepted, so the reported prices are still zero.
    ASSERT_EQ(hven::detail::engine_rows(sol).lambda_e.size(), 1);
    EXPECT_DOUBLE_EQ(hven::detail::engine_rows(sol).lambda_e(0), 0.0)
        << "a rejected subproblem's multipliers must never reach the caller";
}

// =========================================================================
// SqpSolverQpFailure -- the shrink-retry: a failed subproblem that still handed back
// a USABLE iterate is a REJECTED STEP, not an abort.
//
// The trust-region loop first shipped with a single rule for a non-kOptimal QpStatus:
// stop, and map the status out. That is right for
// kInfeasible -- there is no step and no radius at which one appears from a
// linearization that has no feasible point at all -- and wrong for the two
// statuses that come back WITH an iterate: kNumericalError (the engine
// refused to certify what it reached) and kIterationLimit (the engine ran out of
// minor iterations). Both are properties OF THE SUBPROBLEM AT THIS RADIUS,
// and the driver already owns the instrument that changes the subproblem
// without moving the iterate: shrink Delta and re-solve.
//
// The fixture below is the Task-1 saddle geometry, REPLICATED, because the
// engine's own recovery (walk_engine.h section 4b's POST-PROBE RESTART) is
// one-shot per solve: k independent copies of the geometry need k restarts
// and get one, so every k >= 2 leaves the engine at a saddle it will not
// certify -- a kNumericalError with a finite, bound-feasible iterate,
// reproducibly, in both ws_algebra modes and both with and without that
// engine feature. See the fixture comment for the hand algebra.
//
// THE PREMISE'S WALK. These fixtures need a subproblem that FAILS
// at the larger radius. With independent_working_set on (the default), the
// engine's SADDLE EXIT (walk_engine.h 4c) now leaves every copy's saddle and the
// subproblem no longer fails. The failure is therefore taken from the walk
// that keeps the trusted-kWrong dead end, the option-OFF walk
// (twin_saddle_premise below), where it is still a genuine kNumericalError.
// MEASURED before NC3: the ON and OFF walks gave identical driver trajectories
// on all four fixtures, both algebras, so every pinned value is unchanged.
// =========================================================================

namespace {

// The premise of every TwinSaddleModel fixture: the walk with no saddle exit,
// and no failed-subproblem step -- these fixtures pin the ROUTING of a
// failure, and the saddle step halves h from the start point, so the R2 default
// would judge and take it (SqpSolverQpFailure.TheFailedSaddleStepIsTakenAsAnHStep).
void twin_saddle_premise(SqpOptions &opts) {
    opts.qp.independent_working_set = false;
    opts.advanced.qp_failure_step = false;
}

// k INDEPENDENT COPIES of test_walk_engine_indefinite.cpp's weakly-active-bound
// fixture, wrapped as an NLP. Per block b (variables 3b, 3b+1, 3b+2):
//
//     min  x0 x1 + 1/2 x2^2 - x2
//     s.t. x0 + x2 = 0.5,   x0 + x1 <= -2,   x in [-2, 2]^3
//
// The model is exactly quadratic with linear constraints, so at the start
// point x = 0 the SUBPROBLEM in the step variable p is, block by block,
//
//     H = [[0,1,0],[1,0,0],[0,0,1]],  g = grad f(0) = (0, 0, -1),
//     Ae p = -cE(0) = 0.5,  Ai p <= -cI(0) = -2,  -2 <= p <= 2,
//
// i.e. LITERALLY that QP -- provided the trust region does not clip the box,
// which needs Delta >= 2. That is the whole trick of this fixture: at
// Delta >= 2 the subproblem is the pinned engine fixture and fails; at
// Delta < 2 the window clips p2 away from the saddle's p2 = 2 and the same
// subproblem solves. So the shrink-retry is not merely "try again" here, it
// is the thing that changes the answer.
//
// The saddle, per block, is (-1.5, -0.5, 2) at objective 0.75 and the sole
// local minimizer is (0, -2, 0.5) at -0.375; the blocks are independent, so
// the k-block NLP's minimizer is that point repeated, at f* = -0.375 k.
class TwinSaddleModel : public NlpModel {
  public:
    explicit TwinSaddleModel(Index blocks)
        : blocks_(blocks), lo_(Vec::Constant(3 * blocks, -2.0)),
          up_(Vec::Constant(3 * blocks, 2.0)) {}

    Index n() const override { return 3 * blocks_; }
    Index me() const override { return blocks_; }
    Index mi() const override { return blocks_; }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return Vec::Zero(3 * blocks_); }

    // The sole local minimizer and its objective.
    Vec minimizer() const {
        Vec x(3 * blocks_);
        for (Index b = 0; b < blocks_; ++b) {
            x.segment(3 * b, 3) = Vec(Eigen::Vector3d(0.0, -2.0, 0.5));
        }
        return x;
    }
    double f_star() const { return -0.375 * static_cast<double>(blocks_); }

    double eval_f(const Vec &x) const override {
        double f = 0.0;
        for (Index b = 0; b < blocks_; ++b) {
            const Index o = 3 * b;
            f += x(o) * x(o + 1) + 0.5 * x(o + 2) * x(o + 2) - x(o + 2);
        }
        return f;
    }
    Vec eval_grad(const Vec &x) const override {
        Vec g(3 * blocks_);
        for (Index b = 0; b < blocks_; ++b) {
            const Index o = 3 * b;
            g(o) = x(o + 1);
            g(o + 1) = x(o);
            g(o + 2) = x(o + 2) - 1.0;
        }
        return g;
    }
    Vec eval_ce(const Vec &x) const override {
        Vec c(blocks_);
        for (Index b = 0; b < blocks_; ++b) {
            c(b) = x(3 * b) + x(3 * b + 2) - 0.5;
        }
        return c;
    }
    Vec eval_ci(const Vec &x) const override {
        Vec c(blocks_);
        for (Index b = 0; b < blocks_; ++b) {
            c(b) = x(3 * b) + x(3 * b + 1) + 2.0;
        }
        return c;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &) const override {
        Eigen::MatrixXd J = Eigen::MatrixXd::Zero(blocks_, 3 * blocks_);
        for (Index b = 0; b < blocks_; ++b) {
            J(b, 3 * b) = 1.0;
            J(b, 3 * b + 2) = 1.0;
        }
        return J.sparseView();
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        Eigen::MatrixXd J = Eigen::MatrixXd::Zero(blocks_, 3 * blocks_);
        for (Index b = 0; b < blocks_; ++b) {
            J(b, 3 * b) = 1.0;
            J(b, 3 * b + 1) = 1.0;
        }
        return J.sparseView();
    }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &, const Vec &) const override {
        Eigen::MatrixXd H = Eigen::MatrixXd::Zero(3 * blocks_, 3 * blocks_);
        for (Index b = 0; b < blocks_; ++b) {
            H(3 * b, 3 * b + 1) = obj_scale;
            H(3 * b + 2, 3 * b + 2) = obj_scale;
        }
        return H.sparseView(); // upper triangle already
    }

  private:
    Index blocks_;
    Vec lo_, up_;
};

// THE DRIVER-LEVEL ARM OF THE SUSPECT-STALL FIXTURE.
// A QUADRATIC NLP whose first subproblem IS
// test_walk_engine_indefinite.cpp's suspect_stall_qp(delta, 1e12), so the
// engine's escalation ladder is reached through the driver rather than
// through QpEngine::solve directly:
//
//     min  1/2 (x0^2 - delta*x1^2 + x2^2) - (x0 + x1 + x2)
//     s.t. x0 = 0,   x0, x2 in [-1, 1],   x1 in [-1e12, 1e12]
//
// The objective is quadratic and the constraint linear, so build_subproblem's
// linearization at the start point x = 0 reproduces the QP EXACTLY: H =
// diag(1, -delta, 1), g = (-1, -1, -1), Ae = (1, 0, 0), be = 0. Solved with
// QpOptions::primal_regularization == delta, K0's (1, 1) entry is exactly zero and the
// seed factorization is suspect on either backend.
//
// trust_region_initial must exceed x1's bound, or the trust region clips the singular
// direction and the ratio test rescues the solve exactly as the narrow box
// does at the QP level (SuspectLoopStillCertifiesAStationaryPoint) -- which
// is a correct outcome, but not the one this fixture is for.
class SuspectStallModel : public NlpModel {
  public:
    explicit SuspectStallModel(double delta, double x1_bound)
        : delta_(delta), lo_(Vec(3)), up_(Vec(3)) {
        lo_ << -1.0, -x1_bound, -1.0;
        up_ << 1.0, x1_bound, 1.0;
    }

    Index n() const override { return 3; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }

    double eval_f(const Vec &x) const override {
        return 0.5 * (x(0) * x(0) - delta_ * x(1) * x(1) + x(2) * x(2)) - x.sum();
    }
    Vec eval_grad(const Vec &x) const override {
        Vec g(3);
        g << x(0) - 1.0, -delta_ * x(1) - 1.0, x(2) - 1.0;
        return g;
    }
    Vec eval_ce(const Vec &x) const override { return Vec::Constant(1, x(0)); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }

    SpMatRM eval_hess(const Vec &, double s, const Vec &, const Vec &) const override {
        // cE is linear, so the Lagrangian Hessian is s * hess(f) alone.
        Eigen::MatrixXd hd = Eigen::MatrixXd::Zero(3, 3);
        hd(0, 0) = s;
        hd(1, 1) = -s * delta_;
        hd(2, 2) = s;
        return SpMatRM(hd.triangularView<Eigen::Upper>().toDenseMatrix().sparseView());
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &) const override {
        Eigen::MatrixXd jd(1, 3);
        jd << 1, 0, 0;
        return jd.sparseView();
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 3);
    }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return Vec::Zero(3); }

  private:
    double delta_;
    Vec lo_, up_;
};

} // namespace

// THE PREDICATE, unit-tested away from any engine. It is the whole of the
// routing decision, and every one of its arms is a different failure mode:
//
//   * kOptimal is not a failure at all and kInfeasible is not RETRYABLE --
//     the linearization has no feasible point, and shrinking the radius only
//     removes candidate points, so a smaller Delta cannot make one appear.
//     (That branch stays exactly what the trust-region loop first shipped: propagate.)
//   * a NON-FINITE iterate means the linear algebra produced nothing to seed
//     from; the returned working set describes a point that does not exist.
//   * a BOUND-INFEASIBLE iterate is the same thing said geometrically: the
//     engine holds every iterate inside the box by construction, so one
//     outside it is evidence the answer is not the engine's own arithmetic.
//
// The two positive arms are the ones the loop uses: kNumericalError and
// kIterationLimit with a finite iterate inside the box.
TEST(SqpSolverQpFailure, RetryabilityIsFinitenessAndTheBox) {
    QpProblem qp;
    qp.H =
        Eigen::MatrixXd::Identity(2, 2).triangularView<Eigen::Upper>().toDenseMatrix().sparseView();
    qp.g = Vec::Zero(2);
    qp.Ae.resize(0, 2);
    qp.be = Vec(0);
    qp.Ai.resize(0, 2);
    qp.bi = Vec(0);
    qp.lower = Vec::Constant(2, -1.0);
    qp.upper = Vec::Constant(2, 1.0);

    auto make = [](QpStatus st, double x0, double x1) {
        QpSolution qs;
        qs.status = st;
        qs.x = Vec(2);
        qs.x << x0, x1;
        return qs;
    };

    const double tol = 1e-8;
    // Positive arms.
    EXPECT_TRUE(qp_failure_is_retryable(qp, make(QpStatus::kNumericalError, 0.5, -0.5), tol));
    EXPECT_TRUE(qp_failure_is_retryable(qp, make(QpStatus::kIterationLimit, 1.0, -1.0), tol));
    // Exactly ON a bound, and inside the tolerance band just past it.
    EXPECT_TRUE(
        qp_failure_is_retryable(qp, make(QpStatus::kIterationLimit, 1.0 + 0.5 * tol, 0.0), tol));

    // Not a failure / not fixable by shrinking.
    EXPECT_FALSE(qp_failure_is_retryable(qp, make(QpStatus::kOptimal, 0.0, 0.0), tol));
    EXPECT_FALSE(qp_failure_is_retryable(qp, make(QpStatus::kInfeasible, 0.0, 0.0), tol));

    // Nothing usable came back.
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    EXPECT_FALSE(qp_failure_is_retryable(qp, make(QpStatus::kNumericalError, nan, 0.0), tol));
    EXPECT_FALSE(qp_failure_is_retryable(qp, make(QpStatus::kNumericalError, inf, 0.0), tol));
    EXPECT_FALSE(qp_failure_is_retryable(qp, make(QpStatus::kNumericalError, 1.1, 0.0), tol));
    EXPECT_FALSE(qp_failure_is_retryable(qp, make(QpStatus::kNumericalError, 0.0, -1.1), tol));

    // A size mismatch is not a usable iterate either.
    QpSolution empty;
    empty.status = QpStatus::kNumericalError;
    empty.x = Vec(0);
    EXPECT_FALSE(qp_failure_is_retryable(qp, empty, tol));
}

// THE ROUTING, end to end. The first trust-region loop returned SolveStatus::kNumericalError here
// in one major without ever moving; the loop now shrinks and re-solves.
//
// HAND-DERIVED TRAJECTORY (2 blocks, trust_region_initial = 3, both algebra modes):
//
//   trial 0, Delta = 3: the window max(-2, -3) .. min(2, 3) IS the box, so
//     the subproblem is two copies of the pinned engine fixture. The engine's
//     zero-multiplier probe refuses to certify the twin saddle and its
//     one-shot post-probe restart can only repair one of the two blocks, so
//     it returns kNumericalError at |p|inf = 2. Routed as a REJECTION:
//     Delta <- 1.5, rejections_at_iterate <- 1, nothing else moves.
//   trial 1, Delta = 1.5: the window now clips p2 at 1.5 < 2, the saddle is
//     outside it, and the subproblem solves. |p|inf = 1.5, accepted.
//   trial 2, Delta = 1.5: |p|inf = 0.5, accepted, landing exactly on the
//     minimizer.
//   trial 3: converged, no subproblem built.
//
// So: 3 subproblems, 1 rejected step, 2 accepted, f = -0.75 = 2 * (-0.375).
// Measured IDENTICAL with and without the engine's post-probe restart -- the
// restart changes which saddle the engine stops at, not that it stops.
TEST(SqpSolverQpFailure, QpNumericalErrorShrinksInsteadOfAborting) {
    TwinSaddleModel model(2);
    for (const auto algebra :
         {QpWorkingSetAlgebra::kSchurBorder, QpWorkingSetAlgebra::kRefactorize}) {
        SCOPED_TRACE(algebra == QpWorkingSetAlgebra::kSchurBorder ? "border" : "refactorize");
        SqpOptions opts;
        opts.trust_region_initial = 3.0;
        opts.trust_region_max = 100.0;
        opts.common.max_iterations = 40;
        opts.qp.working_set_algebra = algebra;
        twin_saddle_premise(opts);
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

        // THE FIX: the solve recovers rather than aborting.
        EXPECT_EQ(sol.status, SolveStatus::kOptimal);
        EXPECT_NEAR(sol.f, model.f_star(), 1e-9);
        EXPECT_LT((sol.x - model.minimizer()).lpNorm<Eigen::Infinity>(), 1e-8);

        // THE ROUTE, pinned so a solve that reached the answer some other way
        // would not pass silently.
        // 12b-2: the attempt at point 0 is on record 1, the one at point 1 on record 2.
        ASSERT_EQ(sol.history.size(), 4u);
        EXPECT_TRUE(sol.history[1].sqp->qp_solved.value_or(false));
        EXPECT_EQ(sol.history[1].sqp->qp_status,
                  std::optional<QpStatus>(QpStatus::kNumericalError));
        EXPECT_EQ(sol.history[1].sqp->verdict, std::optional<StepVerdict>(StepVerdict::kReject))
            << "a routed QP failure is recorded as the rejection it is";
        EXPECT_DOUBLE_EQ(sol.history[0].sqp->trust_radius, 3.0);
        // The routed attempt reached no new point: its record is at the unchanged point with
        // step 0 (the failed attempt's |p|inf, 2.0 -- the twin saddle -- is on no record).
        EXPECT_EQ(sol.history[1].step_norm, std::optional<double>(0.0));

        // The radius halved and the iterate did NOT move: rows 0 and 1
        // measure the same point, bit for bit.
        EXPECT_DOUBLE_EQ(sol.history[1].sqp->trust_radius, 1.5);
        EXPECT_EQ(sol.history[2].sqp->qp_status, std::optional<QpStatus>(QpStatus::kOptimal));
        EXPECT_DOUBLE_EQ(sol.history[1].f.value(), sol.history[0].f.value());
        EXPECT_DOUBLE_EQ(sol.history[1].stationarity_caller, sol.history[0].stationarity_caller);

        EXPECT_EQ(sol.counters.major_iters, 3);
        EXPECT_EQ(sol.counters.rejected_steps, 1);
        EXPECT_EQ(sol.counters.steps_accepted, 2);
    }
}

// THE SAME MODEL ON THE DEFAULT WALK: the saddle exit leaves every
// copy's saddle inside the first subproblem, so no subproblem fails and the
// first step lands on the minimizer -- for two copies and for three (three is
// the copy count whose border walk once returned to a probed saddle vertex
// through a zero-length ride; the exit's sign rule is what keeps it off it).
TEST(SqpSolverQpFailure, TheSaddleExitLeavesTheTwinSaddleWithoutAFailure) {
    for (const Index blocks : {2, 3}) {
        TwinSaddleModel model(blocks);
        for (const auto algebra :
             {QpWorkingSetAlgebra::kSchurBorder, QpWorkingSetAlgebra::kRefactorize}) {
            SCOPED_TRACE(
                ::testing::Message()
                << blocks << " copies, "
                << (algebra == QpWorkingSetAlgebra::kSchurBorder ? "border" : "refactorize"));
            SqpOptions opts = with_sqp_walk();
            opts.trust_region_initial = blocks == 2 ? 3.0 : 4.0;
            opts.trust_region_max = 100.0;
            opts.common.max_iterations = 40;
            opts.qp.working_set_algebra = algebra;
            ASSERT_TRUE(opts.qp.independent_working_set) << "the default walk";
            SqpSolver driver(opts);
            const SqpResult sol =
                driver.solve(hven::detail::problem_ref(model), (model).start_point());

            EXPECT_EQ(sol.status, SolveStatus::kOptimal);
            EXPECT_NEAR(sol.f, model.f_star(), 1e-9);
            EXPECT_LT((sol.x - model.minimizer()).lpNorm<Eigen::Infinity>(), 1e-8);
            ASSERT_FALSE(sol.history.empty());
            EXPECT_EQ(sol.history[0].sqp->qp_status.value_or(hven::QpStatus::kOptimal),
                      QpStatus::kOptimal);
            EXPECT_EQ(sol.counters.diagnostics.qp_numerical_exits, 0);
            EXPECT_EQ(sol.counters.rejected_steps, 0);
        }
    }
}

// AGGREGATION OF THE ENGINE'S SUSPECT-STALL LADDER.
//
// QpCounters::diagnostics.suspect_escalations is the exhaustion diagnostic for the QP
// engine's suspect-stall gate: nonzero means a would-be-kOptimal subproblem
// exit off a SUSPECT factorization failed the free-block stationarity check
// and the engine escalated primal_delta rather than certifying a non-KKT
// point. A driver whose subproblem was refused for that reason has no other
// way to tell its caller why, so the counter must ROLL UP -- exactly like the
// two refinement counters beside it -- rather than dying at the QP boundary.
// It is also readable off SqpSolveRecord, which embeds SqpCounters wholesale.
//
// The model's first subproblem IS the engine-level stall fixture (see
// SuspectStallModel), so this pins the whole path: engine spends a rung,
// engine refuses, driver routes the failure as a rejected step, and the rung
// arrives in SqpResult::counters.
TEST(SqpSolverQpFailure, SuspectEscalationsAggregateToTheDriver) {
    constexpr double kDelta = 1e-10;
    SuspectStallModel model(kDelta, /*x1_bound=*/1e12);
    for (const auto algebra :
         {QpWorkingSetAlgebra::kSchurBorder, QpWorkingSetAlgebra::kRefactorize}) {
        SCOPED_TRACE(algebra == QpWorkingSetAlgebra::kSchurBorder ? "border" : "refactorize");
        SqpOptions opts;
        // The control below reads the platform backend's ratio-test rescue (MKL)
        // or its subspace-clean solves (Accelerate), so the sparse arm on purpose: kNever
        // explicitly. Under kAuto the MKL control spends 10 rungs, as Accelerate's does.
        opts.linear.dense_policy = hven::linear::DensePolicy::kNever;
        opts.trust_region_initial = 1e13; // must exceed x1's bound -- see the model's note
        opts.trust_region_max = 1e13;
        opts.common.max_iterations = 10;
        opts.qp.working_set_algebra = algebra;
        opts.qp.primal_regularization = kDelta;
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

        // The engine refused the first subproblem, and it refused it through
        // the gate rather than through some other exit.
        ASSERT_GE(sol.history.size(), 2u);
        EXPECT_EQ(sol.history[1].sqp->qp_status, std::optional<QpStatus>(QpStatus::kNumericalError))
            << "12b-2: the first subproblem is on record 1";

        // THE ASSERTION THIS TEST EXISTS FOR: the rung is visible at driver
        // level. Without the aggregation this reads 0 while the QP-level
        // counter reads >= 1.
        EXPECT_GE(sol.counters.diagnostics.suspect_escalations, 1)
            << "the engine's exhaustion diagnostic never reached SqpCounters";

        // A control on the SAME model with the trust region tight enough to
        // clip the singular direction: the ratio test rescues the solve, the
        // gate passes, no rung is spent, and the aggregate stays 0. This is
        // what keeps the assertion above from passing on a counter that is
        // merely always nonzero.
        SqpOptions tight = opts;
        tight.trust_region_initial = 1.0;
        tight.trust_region_max = 1.0;
        SqpSolver tight_driver(tight);
        const SqpResult tight_sol =
            tight_driver.solve(hven::detail::problem_ref(model), (model).start_point());
#ifdef USE_ACCELERATE_SPARSE
        // OBSERVED ON ACCELERATE (D9 re-measurement, merge bdf64da): 10
        // rungs, not 0 -- exactly one per subproblem solve (max_iter == 10).
        // The clipped trust region reproduces the narrow-box shape of
        // QpEngineIndefinite.SuspectLoopStillCertifiesAStationaryPoint at
        // EVERY major: the quadratic model re-derives the same
        // exactly-singular K0 at each linearization point, and Accelerate's
        // subspace-clean solves reach the gate instead of the MKL ratio-test
        // rescue, so each subproblem spends the one de-singularizing rung
        // before certifying kOptimal. Observed here (both modes, Release and
        // Debug): kIterationLimit at x1 == 10 with every per-major qp_status
        // kOptimal -- the ratio-clipped +1-per-major trajectory the fixture
        // describes, with only the rung counter diverging from the MKL
        // expectation below. The exact one-rung-per-solve pin keeps
        // this control's discriminating power: a counter that were merely
        // always nonzero could not land on precisely 10.
        EXPECT_EQ(tight_sol.counters.diagnostics.suspect_escalations, 10)
            << "expected exactly one de-singularizing rung per subproblem solve";
#else
        EXPECT_EQ(tight_sol.counters.diagnostics.suspect_escalations, 0)
            << "a solve whose subproblems all certified cleanly must report no rungs";
#endif
    }
}

// THE RETRY-LADDER RUNGS RESCUE THE TWINSADDLE AT A BUDGET OF ONE (declared pin move).
// Before the QP-failure retry ladder existed, this fixture pinned the other half of the
// one-shot retry contract: at Delta = 4 and Delta = 2 the window equals the box [-2, 2] and the
// shrink hands back the same unrepairable saddle, so the second consecutive failure at x = 0
// propagated (kNumericalError, kSubproblemFailure, two rows). That statement -- a failure that no
// retry changes still propagates -- now lives on a fixture that still fails,
// Rf1RetryLadderSeam.ARepeatedSubproblemFailureStillPropagates (the seam executable). HERE the
// ladder's first rung is R3, the other working-set algebra (R1 is skipped: the shrink would not
// cut the failed walk; R2 is skipped: the solve was cold), its retry fails too, the budget is then
// spent at h = 7.5 > feas_tol, and the after-rungs route takes the violated linearization to the
// elastic tier, whose step is accepted on h and lands on the sole local minimizer
// (0, -2, 0.5) per block, f = -1.125. A rescue, pinned as one.
TEST(SqpSolverQpFailure, TheRungsRescueTheTwinSaddleAtABudgetOfOne) {
    TwinSaddleModel model(3);
    for (const auto algebra :
         {QpWorkingSetAlgebra::kSchurBorder, QpWorkingSetAlgebra::kRefactorize}) {
        SCOPED_TRACE(algebra == QpWorkingSetAlgebra::kSchurBorder ? "border" : "refactorize");
        SqpOptions opts;
        opts.trust_region_initial = 4.0;
        opts.trust_region_max = 100.0;
        opts.common.max_iterations = 40;
        opts.qp.working_set_algebra = algebra;
        twin_saddle_premise(opts);
        opts.advanced.max_consecutive_qp_failures = 1;
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

        EXPECT_EQ(sol.status, SolveStatus::kOptimal) << sol.message;
        ASSERT_EQ(sol.history.size(), 3u);
        // 12b-2: attempt k is on record k + 1; the radii are state at the points.
        EXPECT_EQ(sol.history[1].sqp->qp_status,
                  std::optional<QpStatus>(QpStatus::kNumericalError));
        EXPECT_DOUBLE_EQ(sol.history[0].sqp->trust_radius, 4.0);
        EXPECT_DOUBLE_EQ(sol.history[1].sqp->trust_radius, 4.0) << "R3 does not shrink";
        EXPECT_EQ(sol.history[2].sqp->verdict,
                  std::optional<StepVerdict>(StepVerdict::kAcceptFeasibilityStep))
            << "the elastic step, accepted on h";
        EXPECT_EQ(sol.counters.qp_failures_routed, 1);
        EXPECT_EQ(sol.counters.diagnostics.qp_retry_rung_algebra, 1);
        EXPECT_EQ(sol.counters.diagnostics.qp_retry_rung_shrink, 0);
        EXPECT_EQ(sol.counters.diagnostics.qp_retry_rung_cold, 0);
        EXPECT_EQ(sol.counters.diagnostics.qp_retry_rung_regularization, 0);
        EXPECT_EQ(sol.counters.diagnostics.qp_retry_replays, 0);
        EXPECT_EQ(sol.counters.elastic_activations, 1);
        EXPECT_EQ(sol.counters.restoration_entries, 0);
        EXPECT_EQ(sol.counters.steps_accepted, 1);
        EXPECT_NEAR(sol.f, -1.125, 1e-12);
        for (Index b = 0; b < 3; ++b) {
            EXPECT_NEAR(sol.x(3 * b), 0.0, 1e-12);
            EXPECT_NEAR(sol.x(3 * b + 1), -2.0, 1e-12);
            EXPECT_NEAR(sol.x(3 * b + 2), 0.5, 1e-12);
        }
    }
}

// THE SHIPPED BUDGET'S OWN ROW, AND WHAT THE TWO EXTRA RETRIES BUY
// ON THIS VERY FIXTURE. The test above writes `max_consecutive_qp_failures = 1` out
// because it pins the ONE-retry mechanism: two failures in a row at one iterate
// and the solve ends. This one leaves the field DEFAULTED, so it is the
// statement of what the engine does out of the box after the CUTEst TRAIN
// reading raised the default to 3 (docs/notes/data/2026-09-m7-w2-m1-qp-cap/) --
// and on the SAME model the answer is not "the same exit three rows later": the
// solve REACHES `kOptimal`. The failures are a property of the subproblem at
// its radius, and TwinSaddle's third shrink is small enough to pose a
// subproblem the kernel can answer, which is the whole argument for a budget
// above 1, observed at unit scale.
TEST(SqpSolverQpFailure, TheShippedBudgetRoutesMoreAndThisFixtureThenSolves) {
    TwinSaddleModel model(3);
    SqpOptions opts;
    opts.trust_region_initial = 4.0;
    opts.trust_region_max = 100.0;
    opts.common.max_iterations = 40;
    twin_saddle_premise(opts);
    ASSERT_EQ(opts.advanced.max_consecutive_qp_failures, 3)
        << "the shipped default this test exists to pin";
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    EXPECT_EQ(sol.status, SolveStatus::kOptimal);
    // Declared pin move, 5 -> 6 rows: the routed failures now take the retry-ladder rungs --
    // R2 (cold) then R3 (algebra), neither shrinking -- and the third failure at x = 0 requests
    // restoration, which resumes; the solve then converges at the minimizer. Was: three shrinks,
    // the third small enough to pose a subproblem the kernel answers.
    ASSERT_EQ(sol.history.size(), 6u);
    EXPECT_EQ(sol.counters.diagnostics.qp_retry_rung_cold, 1);
    EXPECT_EQ(sol.counters.diagnostics.qp_retry_rung_algebra, 1);
    EXPECT_EQ(sol.counters.restoration_entries, 1);
    EXPECT_NEAR(sol.f, -1.125, 1e-12);
    // The routing half of the consecutive-failure counter group reads the budget directly: the
    // consecutive run this solve reached is what the raised budget admitted, and
    // it is above the 1 the old gate allowed -- which is the non-vacuous part.
    EXPECT_GT(sol.counters.diagnostics.qp_failures_in_a_row_peak, 1);
    EXPECT_LE(sol.counters.diagnostics.qp_failures_in_a_row_peak,
              opts.advanced.max_consecutive_qp_failures);
    EXPECT_EQ(sol.counters.qp_failures_routed, sol.counters.diagnostics.qp_failures_in_a_row_peak);
    EXPECT_EQ(sol.counters.diagnostics.qp_numerical_exits, sol.counters.qp_failures_routed)
        << "every failure here is a kNumericalError, and at kOptimal none of them ended "
           "the solve, so the exits and the routings are the same set";
    EXPECT_EQ(sol.counters.diagnostics.qp_maxiter_exits, 0);
    EXPECT_EQ(sol.counters.diagnostics.qp_cap_retries, 0) << "the cap retry ships OFF";
    // Every routed failure is also a rejection, exactly as at a budget of 1.
    EXPECT_GE(sol.counters.rejected_steps, sol.counters.qp_failures_routed);
    EXPECT_GT(sol.counters.steps_accepted, 0) << "the solve moved, which is the point";
}

// THE kIterationLimit REVISIT. The first trust-region loop mapped a QP kIterationLimit
// straight to SolveStatus::kNumericalError on the grounds that "an unconverged
// subproblem's x is not a certified step, and this driver has no mechanism to
// take a partial one safely". The first clause is still true and the second
// is no longer: the shrink-retry does not TAKE the partial step, it discards
// it and asks a smaller subproblem. So kIterationLimit now takes the same route, and
// the interim mapping survives only for the repeated case -- which is the
// pathological one it was written for.
//
// FIXTURE: HS6 with the ENGINE's minor-iteration budget capped at 3. Its
// second subproblem (at Delta = 2, after the first step grew the radius)
// needs a fourth minor iteration and comes back kIterationLimit; retried at
// Delta = 1 it converges in 3, and the solve reaches f* = 0 exactly.
// Uncapped, HS6 converges in 8 majors with 0 rejections (measured with the
// trust-region loop); capped it takes 7 majors with 1 rejection -- the retry is
// visible in the counters, not hidden by them.
TEST(SqpSolverQpFailure, QpMaxIterTakesTheSameShrinkRetryPath) {
    for (const auto algebra :
         {QpWorkingSetAlgebra::kSchurBorder, QpWorkingSetAlgebra::kRefactorize}) {
        SCOPED_TRACE(algebra == QpWorkingSetAlgebra::kSchurBorder ? "border" : "refactorize");
        const HsProblem hs = make_hs(6);
        SqpOptions opts = with_sqp_walk();
        opts.common.max_iterations = 60;
        opts.qp.max_iterations = 3;
        opts.qp.working_set_algebra = algebra;
        // THE ROUTING, WRITTEN OUT: this fixture pins what the driver
        // does with a capped subproblem it does NOT take a step from, so the R2
        // failed-subproblem step is off here; its own row is
        // TheCappedSubproblemsOwnStepIsTakenAndKeepsTheMultipliers below.
        opts.advanced.qp_failure_step = false;
        SqpSolver driver(opts);
        const SqpResult sol =
            driver.solve(hven::detail::problem_ref(*hs.model), (*hs.model).start_point());

        EXPECT_EQ(sol.status, SolveStatus::kOptimal);
        EXPECT_NEAR(sol.f, hs.f_star, 1e-9);

        // Exactly one subproblem hit the cap, and it was ROUTED, not fatal.
        int capped_rows = 0;
        // 12b-2: the capped attempt from point k - 1 is on record k, at the unchanged point and
        // the halved radius (both state at k).
        for (std::size_t k = 1; k < sol.history.size(); ++k) {
            if (!sol.history[k].sqp->qp_solved.value_or(false) ||
                sol.history[k].sqp->qp_status.value_or(hven::QpStatus::kOptimal) !=
                    QpStatus::kIterationLimit) {
                continue;
            }
            ++capped_rows;
            EXPECT_DOUBLE_EQ(sol.history[k].sqp->trust_radius,
                             0.5 * sol.history[k - 1].sqp->trust_radius);
            EXPECT_DOUBLE_EQ(sol.history[k].f.value(), sol.history[k - 1].f.value())
                << "the iterate must not move";
        }
        EXPECT_EQ(capped_rows, 1);
        EXPECT_EQ(sol.counters.rejected_steps, 1);
    }
}

// THE FAILED SUBPROBLEM'S OWN STEP, on the fixture above with the
// shipped default. The capped walk stands on a point of its box; the strategy
// judges it like any trial and the driver takes it, KEEPING the multipliers (the
// capped solve's are not trusted) and NOT growing the radius. The solve reaches the
// same answer the routing reached. The multipliers are read off the iteration
// events: the major after a taken step starts with exactly the prices it ended on.
TEST(SqpSolverQpFailure, TheCappedSubproblemsOwnStepIsTakenAndKeepsTheMultipliers) {
    for (const auto algebra :
         {QpWorkingSetAlgebra::kSchurBorder, QpWorkingSetAlgebra::kRefactorize}) {
        SCOPED_TRACE(algebra == QpWorkingSetAlgebra::kSchurBorder ? "border" : "refactorize");
        const HsProblem hs = make_hs(6);
        SqpOptions opts = with_sqp_walk();
        opts.common.max_iterations = 60;
        opts.qp.max_iterations = 3;
        opts.qp.working_set_algebra = algebra;
        ASSERT_TRUE(opts.advanced.qp_failure_step) << "the shipped default this test exists to pin";
        SqpSolver driver(opts);
        std::vector<Vec> lambda_e_at;
        driver.set_iteration_callback([&lambda_e_at](const IterationEvent &e) {
            if ((e.sqp ? e.sqp->depth : Index{0}) == 0) {
                lambda_e_at.emplace_back(e.lambda);
            }
            return CallbackAction::kContinue;
        });
        const SqpResult sol =
            driver.solve(hven::detail::problem_ref(*hs.model), (*hs.model).start_point());

        EXPECT_EQ(sol.status, SolveStatus::kOptimal);
        EXPECT_NEAR(sol.f, hs.f_star, 1e-9);
        ASSERT_EQ(lambda_e_at.size(), sol.history.size());

        EXPECT_GE(sol.counters.diagnostics.qp_failure_steps_judged, 1);
        EXPECT_GE(sol.counters.diagnostics.qp_failure_steps_accepted, 1);
        EXPECT_LE(sol.counters.diagnostics.qp_failure_steps_accepted,
                  sol.counters.diagnostics.qp_failure_steps_judged);
        EXPECT_EQ(sol.counters.diagnostics.nonfinite_subproblems, 0);
        // Every capped exit was either TAKEN as a step or ROUTED; none ended the solve.
        EXPECT_EQ(sol.counters.diagnostics.qp_maxiter_exits,
                  sol.counters.diagnostics.qp_failure_steps_accepted +
                      sol.counters.qp_failures_routed);
        // An accepted step is an accepted step, never a routed failure.
        EXPECT_GE(sol.counters.steps_accepted, sol.counters.diagnostics.qp_failure_steps_accepted);

        int taken = 0;
        // 12b-2: record k carries the attempt from point k - 1 that reached point k.
        for (std::size_t k = 1; k < sol.history.size(); ++k) {
            const IterationRecord &row = sol.history[k];
            if (row.sqp->qp_status.value_or(hven::QpStatus::kOptimal) !=
                    QpStatus::kIterationLimit ||
                (row.sqp->verdict.value_or(hven::StepVerdict::kReject) !=
                     StepVerdict::kAcceptObjectiveStep &&
                 row.sqp->verdict.value_or(hven::StepVerdict::kReject) !=
                     StepVerdict::kAcceptFeasibilityStep)) {
                continue;
            }
            ++taken;
            SCOPED_TRACE("taken row " + std::to_string(k));
            EXPECT_DOUBLE_EQ(row.sqp->trust_radius, sol.history[k - 1].sqp->trust_radius)
                << "no growth";
            EXPECT_NE(row.f, sol.history[k - 1].f.value()) << "the iterate moved";
            // THE MULTIPLIERS ARE KEPT: a nonzero price carried across, not zeroed.
            EXPECT_GT(lambda_e_at[k - 1].lpNorm<Eigen::Infinity>(), 0.0);
            EXPECT_EQ(lambda_e_at[k], lambda_e_at[k - 1]) << "kept, not re-priced";
        }
        EXPECT_EQ(taken, sol.counters.diagnostics.qp_failure_steps_accepted);
    }
}

// THE TWIN SADDLE WITH THE R2 DEFAULT (the walk with no saddle exit, as in the
// fixtures above): the failed subproblem's point is the saddle, an ASCENT in the
// model (pred < 0) that zeroes the violation of the start point. The violation arm
// of the gate admits it, the funnel takes it as an h-type step, and the solve
// still reaches the minimizer -- with no budget-charged failure run at all.
TEST(SqpSolverQpFailure, TheFailedSaddleStepIsTakenAsAnHStep) {
    TwinSaddleModel model(2);
    for (const auto algebra :
         {QpWorkingSetAlgebra::kSchurBorder, QpWorkingSetAlgebra::kRefactorize}) {
        SCOPED_TRACE(algebra == QpWorkingSetAlgebra::kSchurBorder ? "border" : "refactorize");
        SqpOptions opts;
        opts.trust_region_initial = 3.0;
        opts.trust_region_max = 100.0;
        opts.common.max_iterations = 40;
        opts.qp.working_set_algebra = algebra;
        opts.qp.independent_working_set = false;
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

        EXPECT_EQ(sol.status, SolveStatus::kOptimal);
        EXPECT_NEAR(sol.f, model.f_star(), 1e-9);
        ASSERT_GE(sol.history.size(), 2u);
        // 12b-2: the first subproblem and its verdict are on record 1.
        EXPECT_EQ(sol.history[1].sqp->qp_status,
                  std::optional<QpStatus>(QpStatus::kNumericalError));
        EXPECT_EQ(sol.history[1].sqp->verdict,
                  std::optional<StepVerdict>(StepVerdict::kAcceptFeasibilityStep));
        EXPECT_EQ(sol.counters.diagnostics.qp_failure_steps_judged, 1);
        EXPECT_EQ(sol.counters.diagnostics.qp_failure_steps_accepted, 1);
        EXPECT_EQ(sol.counters.qp_failures_routed, 0);
        ASSERT_GE(sol.history.size(), 2u);
        EXPECT_DOUBLE_EQ(sol.history[1].sqp->trust_radius, sol.history[0].sqp->trust_radius)
            << "no growth";
    }
}

// A NON-FINITE SUBPROBLEM. f = |x0|^1.5 + (x1 - 1)^2 is finite with a
// finite gradient at x0 = 0, and its Hessian entry 0.75 |x0|^-0.5 is +inf there.
// No kernel sees that subproblem: the solve ends kNumericalError at the start
// point, counted, without a throw.
namespace {
class InfiniteCurvatureModel : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 0; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override {
        return std::pow(std::abs(x(0)), 1.5) + (x(1) - 1.0) * (x(1) - 1.0);
    }
    Vec eval_grad(const Vec &x) const override {
        Vec g(2);
        g << 1.5 * std::sqrt(std::abs(x(0))) * (x(0) < 0.0 ? -1.0 : 1.0), 2.0 * (x(1) - 1.0);
        return g;
    }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &x, double s, const Vec &, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = s * 0.75 / std::sqrt(std::abs(x(0))); // +inf at x0 = 0
        h.insert(1, 1) = s * 2.0;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 2); }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return Vec::Zero(2); }

  private:
    Vec lo_ = Vec::Constant(2, -10.0);
    Vec up_ = Vec::Constant(2, 10.0);
};
} // namespace

namespace {
// min 0.5 (x0 - 3)^2  s.t.  0 <= x0 <= 10, with a Hessian that is NaN for x0 <= 0.
class NoHessianOnTheBound : public InfiniteCurvatureModel {
  public:
    explicit NoHessianOnTheBound(double x0) : x0_(x0) {}
    Index n() const override { return 1; }
    double eval_f(const Vec &x) const override { return 0.5 * (x(0) - 3.0) * (x(0) - 3.0); }
    Vec eval_grad(const Vec &x) const override { return Vec::Constant(1, x(0) - 3.0); }
    SpMatRM eval_hess(const Vec &x, double s, const Vec &, const Vec &) const override {
        SpMatRM h(1, 1);
        h.insert(0, 0) = x(0) <= 0.0 ? std::numeric_limits<double>::quiet_NaN() : s;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 1); }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 1); }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return Vec::Constant(1, x0_); }

  private:
    double x0_;
    Vec lo_ = Vec::Zero(1);
    Vec up_ = Vec::Constant(1, 10.0);
};
} // namespace

TEST(SqpSolverQpFailure, TheMessageSaysThatTheStartWasMovedOntoItsBounds) {
    for (const double x0 : {-1e-17, 0.0}) {
        SCOPED_TRACE(x0);
        const NoHessianOnTheBound model(x0);
        SqpOptions opts;
        opts.project_start_point = false;
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), model.start_point());
        EXPECT_EQ(sol.stop_reason, StopReason::kNonFiniteStart) << sol.message;
        EXPECT_EQ(sol.x(0), 0.0);
        EXPECT_EQ(sol.message,
                  std::string("numerical error: non-finite Lagrangian Hessian entry at the start "
                              "point") +
                      (x0 < 0.0 ? ", moved onto its bounds" : ""));
    }
}

TEST(SqpSolverQpFailure, ANonFiniteSubproblemEndsTheSolveWithoutAKernelCall) {
    InfiniteCurvatureModel model;
    SqpOptions opts;
    opts.row_scaling = false;
    SqpSolver driver(opts);
    SqpResult sol;
    ASSERT_NO_THROW(sol = driver.solve(hven::detail::problem_ref(model), (model).start_point()));
    EXPECT_EQ(sol.status, SolveStatus::kNumericalError);
    // The start point's own Hessian is infinite (named, at the start).
    EXPECT_EQ(sol.stop_reason, StopReason::kNonFiniteStart);
    EXPECT_EQ(sol.message,
              "numerical error: non-finite Lagrangian Hessian entry at the start point");
    EXPECT_EQ(sol.counters.diagnostics.nonfinite_subproblems, 1);
    EXPECT_EQ(sol.counters.qp_minor_iters, 0);
    EXPECT_EQ(sol.counters.factorizations, 0);
    // 12b-2: the start record (stepless) and the TERMINAL record of the refused attempt, at the
    // same point, with no subproblem solved and step 0.
    ASSERT_EQ(sol.history.size(), 2u);
    EXPECT_FALSE(sol.history[0].sqp->qp_solved.has_value());
    EXPECT_EQ(sol.history[1].sqp->qp_solved, std::optional<bool>(false));
    EXPECT_EQ(sol.history[1].step_norm, std::optional<double>(0.0));
    EXPECT_EQ(sol.x.lpNorm<Eigen::Infinity>(), 0.0) << "the point it reached: the start";
    // x0 = 0 is INSIDE [-10, 10]: an interior |t|^p point, not a box rounding.
    EXPECT_EQ(sol.counters.diagnostics.nonfinite_box_projections, 0);
    // The first-order test ran there without second derivatives (no row to price, so nothing
    // factorized) and refused: x1 = 0 is not stationary.
    EXPECT_EQ(sol.counters.diagnostics.hessian_free_kkt_tests, 1);
    EXPECT_EQ(sol.counters.diagnostics.hessian_free_certifications, 0);
}

// THE FIRST-ORDER TEST NEEDS NO SECOND DERIVATIVES. f = x0 + |x0|^1.5 + (x1 - 3)^2
// on x0 >= 0 with c(x) = x1 - 1 <= 0 (and, in the second variant, the redundant 1 - x1 <= 0): the
// solution is (0, 1) with price 4 on the first row (and 0 on the second) and bound price 1 on x0.
// With both rows the minimum-norm least squares splits the price (3, -1): the negative row is
// dropped and the second pass prices (4, 0).
// The Hessian entry 0.75 |x0|^-0.5 is +inf there. Started AT the solution with zero prices, the
// iterate passes the convergence test only with prices the subproblem would have supplied; the
// subproblem cannot be built. Least-squares prices without second derivatives certify it.
namespace {
class InfiniteCurvatureAtSolutionModel : public NlpModel {
  public:
    explicit InfiniteCurvatureAtSolutionModel(bool redundant_row) : redundant_(redundant_row) {}
    Index n() const override { return 2; }
    Index me() const override { return 0; }
    Index mi() const override { return redundant_ ? 2 : 1; }
    double eval_f(const Vec &x) const override {
        return x(0) + std::pow(std::abs(x(0)), 1.5) + (x(1) - 3.0) * (x(1) - 3.0);
    }
    Vec eval_grad(const Vec &x) const override {
        Vec g(2);
        g << 1.0 + 1.5 * std::sqrt(std::abs(x(0))) * (x(0) < 0.0 ? -1.0 : 1.0), 2.0 * (x(1) - 3.0);
        return g;
    }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &x) const override {
        Vec c(mi());
        c(0) = x(1) - 1.0;
        if (redundant_) {
            c(1) = 1.0 - x(1);
        }
        return c;
    }
    SpMatRM eval_hess(const Vec &x, double s, const Vec &, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = s * 0.75 / std::sqrt(std::abs(x(0))); // +inf at x0 = 0
        h.insert(1, 1) = s * 2.0;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 2); }
    SpMatRM eval_jac_i(const Vec &) const override {
        SpMatRM j(mi(), 2);
        j.insert(0, 1) = 1.0;
        if (redundant_) {
            j.insert(1, 1) = -1.0;
        }
        j.makeCompressed();
        return j;
    }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return Vec{{0.0, 1.0}}; }

  private:
    bool redundant_;
    Vec lo_ = Vec{{0.0, -10.0}};
    Vec up_ = Vec::Constant(2, 10.0);
};
} // namespace

TEST(SqpSolverQpFailure, AKktPointWithANonFiniteHessianIsCertifiedWithoutSecondDerivatives) {
    for (const bool redundant : {false, true}) {
        SCOPED_TRACE(redundant ? "with the redundant row (a negative price dropped)" : "one row");
        InfiniteCurvatureAtSolutionModel model(redundant);
        SqpOptions opts;
        opts.row_scaling = false;
        SqpSolver driver(opts);
        SqpResult sol;
        ASSERT_NO_THROW(sol = driver.solve(hven::detail::problem_ref(model), model.start_point()));
        EXPECT_EQ(sol.status, SolveStatus::kOptimal) << sol.message;
        EXPECT_EQ(sol.counters.diagnostics.hessian_free_kkt_tests, 1);
        EXPECT_EQ(sol.counters.diagnostics.hessian_free_certifications, 1);
        EXPECT_EQ(sol.counters.diagnostics.nonfinite_subproblems, 0);
        EXPECT_EQ(sol.counters.qp_minor_iters, 0) << "no subproblem was solved";
        EXPECT_EQ(sol.x(0), 0.0);
        EXPECT_EQ(sol.x(1), 1.0);
        ASSERT_EQ(hven::detail::engine_rows(sol).lambda_i.size(), model.mi());
        EXPECT_NEAR(hven::detail::engine_rows(sol).lambda_i(0), 4.0, 1e-9);
        if (redundant) {
            EXPECT_EQ(hven::detail::engine_rows(sol).lambda_i(1), 0.0);
        }
        EXPECT_LE(sol.stationarity, opts.common.optimality_tol);
        EXPECT_LE(sol.complementarity, opts.common.optimality_tol);
    }
}

// THE BOX-ROUNDING PROJECTION. f = |x0|^1.5 + (x1 - 1)^4 with x0 >= 1e-16, from
// (3, 0). The first subproblem pins x0's step at its bound, lo - x = 1e-16 - 3, which ROUNDS to
// -3, so x + p is x0 = 0 -- one rounding below lo, where the Hessian entry 0.75 |x0|^-0.5 is
// +inf. Up to 0.2.1 that point was accepted and then projected onto lo and re-evaluated by the
// non-finite guard. RE-DERIVED at 0.2.2 (declared): the trial itself is formed on the box (its
// x0 is lo exactly), so x0 = 0 is never evaluated, the guard's projection is never needed
// (nonfinite_box_projections 1 -> 0) and sqp.box_projected_steps counts the snapped trial.
namespace {
class BoundRoundingModel : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 0; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override {
        return std::pow(std::abs(x(0)), 1.5) + std::pow(x(1) - 1.0, 4);
    }
    Vec eval_grad(const Vec &x) const override {
        Vec g(2);
        g << 1.5 * std::sqrt(std::abs(x(0))) * (x(0) < 0.0 ? -1.0 : 1.0),
            4.0 * std::pow(x(1) - 1.0, 3);
        return g;
    }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &x, double s, const Vec &, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = s * 0.75 / std::sqrt(std::abs(x(0))); // +inf at x0 = 0
        h.insert(1, 1) = s * 12.0 * (x(1) - 1.0) * (x(1) - 1.0);
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 2); }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override {
        Vec x0(2);
        x0 << 3.0, 0.0;
        return x0;
    }

  private:
    Vec lo_ = (Vec(2) << 1e-16, -10.0).finished();
    Vec up_ = Vec::Constant(2, 10.0);
};
} // namespace

TEST(SqpSolverQpFailure, AnIterateOutsideItsBoxByRoundingIsProjectedNotEnded) {
    BoundRoundingModel model;
    // The premise, in floating point: the step onto the bound lands below it.
    ASSERT_EQ(3.0 + (1e-16 - 3.0), 0.0);
    SqpOptions opts;
    opts.row_scaling = false;
    opts.trust_region_initial = 10.0;
    opts.trust_region_max = 100.0;
    opts.common.max_iterations = 100;
    SqpSolver driver(opts);
    SqpResult sol;
    ASSERT_NO_THROW(sol = driver.solve(hven::detail::problem_ref(model), (model).start_point()));
    std::printf("[ w1 ] bound rounding status=%d majors=%zu x0=%.3g x1=%.12g projections=%ld "
                "nonfinite=%ld\n",
                static_cast<int>(sol.status), sol.history.size(), sol.x(0), sol.x(1),
                static_cast<long>(sol.counters.diagnostics.nonfinite_box_projections),
                static_cast<long>(sol.counters.diagnostics.nonfinite_subproblems));
    EXPECT_EQ(sol.counters.diagnostics.nonfinite_box_projections, 0);
    EXPECT_GE(sol.counters.diagnostics.experimental.get("sqp.box_projected_steps"), 1);
    EXPECT_EQ(sol.counters.diagnostics.nonfinite_subproblems, 0);
    EXPECT_EQ(sol.status, SolveStatus::kOptimal);
    EXPECT_EQ(sol.x(0), 1e-16) << "on its bound, not below it";
    EXPECT_NEAR(sol.x(1), 1.0, 1e-2);
}

// THE NON-FINITE STEP ROLLBACK. f = x0^1.5 - 1.5 x0 + c x0^0.75 + (x1 - 1)^2
// on x0 in [0, 10], from (9, 0). At x0 = 9 the model's curvature 0.75/sqrt(x0) is
// small, so the Newton step overshoots the bound and the first subproblem pins x0 at 0
// -- exactly 0, since 9 + (0 - 9) rounds to nothing. f(0) < f(9), so the funnel
// ACCEPTS that step on values alone, and only the next major finds the committed
// point's Hessian entry +inf (c = 0) or its gradient +inf as well (c > 0). Before
// R2-1 the solve ended numerical_error at x0 = 0, which is no KKT point (c = 0: the
// gradient -1.5 points into the box). The rollback rejects the step after the fact,
// restores x0 = 9 at half the radius, and the radius the next accepted step is taken
// under keeps it off 0: the solve reaches the interior minimizer
// 1.5 sqrt(x0) + 0.75 c x0^-0.25 = 1.5.
namespace {
class NonfiniteAtTheBoundModel : public NlpModel {
  public:
    // `eq_scale` > 0 adds ONE equality, eq_scale * (x1 - 1) = 0, which the start point
    // violates by eq_scale: an h-type first step (the funnel width moves) for a large
    // enough scale (the switching test is pred_df >= 0.999 h^2).
    explicit NonfiniteAtTheBoundModel(double c, double eq_scale = 0.0)
        : c_(c), eq_scale_(eq_scale) {}
    Index n() const override { return 2; }
    Index me() const override { return eq_scale_ > 0.0 ? 1 : 0; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override {
        const double t = std::abs(x(0));
        return std::pow(t, 1.5) - 1.5 * x(0) + c_ * std::pow(t, 0.75) + (x(1) - 1.0) * (x(1) - 1.0);
    }
    Vec eval_grad(const Vec &x) const override {
        const double t = std::abs(x(0));
        Vec g(2);
        // c x0^0.75's derivative 0.75 c x0^-0.25 is +inf at 0 for c > 0; 0 * inf is
        // kept out of the c = 0 model.
        g << 1.5 * std::sqrt(t) - 1.5 + (c_ > 0.0 ? 0.75 * c_ / std::pow(t, 0.25) : 0.0),
            2.0 * (x(1) - 1.0);
        return g;
    }
    Vec eval_ce(const Vec &x) const override {
        Vec c(me());
        if (me() == 1) {
            c(0) = eq_scale_ * (x(1) - 1.0);
        }
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &x, double s, const Vec &, const Vec &) const override {
        const double t = std::abs(x(0));
        SpMatRM h(2, 2);
        double h00 = 0.75 / std::sqrt(t); // +inf at x0 = 0
        if (c_ > 0.0) {
            h00 -= 0.1875 * c_ / std::pow(t, 1.25);
        }
        h.insert(0, 0) = s * h00;
        h.insert(1, 1) = s * 2.0;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override {
        SpMatRM j(me(), 2);
        if (me() == 1) {
            j.insert(0, 1) = eq_scale_;
        }
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override {
        Vec x0(2);
        x0 << 9.0, 0.0;
        return x0;
    }

  private:
    double c_;
    double eq_scale_;
    Vec lo_ = (Vec(2) << 0.0, -10.0).finished();
    Vec up_ = Vec::Constant(2, 10.0);
};

SqpOptions nonfinite_rollback_options() {
    SqpOptions opts;
    opts.row_scaling = false;
    opts.trust_region_initial = 100.0;
    opts.trust_region_max = 100.0;
    opts.common.max_iterations = 100;
    return opts;
}
} // namespace

TEST(SqpSolverNonfiniteRollback, AnAcceptedStepOntoAnInfiniteHessianIsRolledBack) {
    // The premise, in floating point: the pinned step lands on 0 exactly.
    ASSERT_EQ(9.0 + (0.0 - 9.0), 0.0);
    NonfiniteAtTheBoundModel model(0.0);
    SqpSolver driver(nonfinite_rollback_options());
    SqpResult sol;
    ASSERT_NO_THROW(sol = driver.solve(hven::detail::problem_ref(model), (model).start_point()));
    std::printf("[ r2-1 ] hessian status=%d majors=%zu x0=%.12g rollbacks=%ld nonfinite=%ld\n",
                static_cast<int>(sol.status), sol.history.size(), sol.x(0),
                static_cast<long>(sol.counters.nonfinite_step_rollbacks),
                static_cast<long>(sol.counters.diagnostics.nonfinite_subproblems));
    EXPECT_EQ(sol.status, SolveStatus::kOptimal);
    EXPECT_NEAR(sol.x(0), 1.0, 1e-6);
    EXPECT_NEAR(sol.x(1), 1.0, 1e-6);
    EXPECT_NEAR(sol.f, -0.5, 1e-9);
    EXPECT_GE(sol.counters.nonfinite_step_rollbacks, 1);
    EXPECT_EQ(sol.counters.diagnostics.nonfinite_subproblems, 0);
    EXPECT_EQ(sol.counters.diagnostics.nonfinite_box_projections, 0) << "x0 = 0 is in the box";
    // THE FIRST ROLLBACK, row by row: major 0 solves at x0 = 9 and is accepted onto x0 = 0;
    // major 1 stands on x0 = 0, solves nothing and is rolled back; major 2 is x0 = 9 again,
    // at half the radius.
    // 12b-2: record 1 (the abandoned point) carries major 0's accepted attempt; record 2 (the
    // restored point) carries major 1's -- nothing solved, rolled back -- and the flag.
    ASSERT_GE(sol.history.size(), 3u);
    EXPECT_TRUE(sol.history[1].sqp->qp_solved.value_or(false));
    EXPECT_TRUE(sol.history[1].sqp->verdict == StepVerdict::kAcceptObjectiveStep ||
                sol.history[1].sqp->verdict == StepVerdict::kAcceptFeasibilityStep);
    EXPECT_EQ(sol.history[2].sqp->qp_solved, std::optional<bool>(false));
    EXPECT_TRUE(sol.history[2].rolled_back);
    EXPECT_FALSE(sol.history[1].rolled_back);
    EXPECT_EQ(sol.history[1].f.value(), 0.0) << "the abandoned point x0 = 0";
    EXPECT_EQ(sol.history[2].f.value(), sol.history[0].f.value()) << "the restored iterate";
    EXPECT_EQ(sol.history[2].sqp->trust_radius, 0.5 * sol.history[0].sqp->trust_radius);
    // NO ROW AFTER THE LAST ROLLBACK STANDS ON A NON-FINITE POINT: every later row is
    // measured, and the returned point is interior.
    EXPECT_GT(sol.x(0), 0.0);
}

// sqp.trust_region_shrink_to_step (experimental key 22): the rollback rejects the step after the
// fact, so it shrinks from min(Delta, ||d||inf) like any rejection. Major 0's step from x0 = 9 to
// the bound 0 has ||d||inf = 9 under Delta = 100: off the restored radius is 50, on it is 4.5.
TEST(SqpSolverNonfiniteRollback, UnderShrinkToStepTheRollbackRadiusIsBelowTheUndoneStep) {
    NonfiniteAtTheBoundModel model(0.0);
    for (const bool on : {false, true}) {
        SqpOptions o = nonfinite_rollback_options();
        o.experimental.set("sqp.trust_region_shrink_to_step", on ? "true" : "false");
        SqpResult sol;
        ASSERT_NO_THROW(
            sol = SqpSolver(o).solve(hven::detail::problem_ref(model), model.start_point()));
        EXPECT_EQ(sol.status, SolveStatus::kOptimal) << on;
        EXPECT_NEAR(sol.f, -0.5, 1e-9) << on;
        ASSERT_GE(sol.history.size(), 3u);
        ASSERT_TRUE(sol.history[2].rolled_back) << on;
        EXPECT_EQ(sol.history[0].sqp->trust_radius, 100.0);
        EXPECT_EQ(sol.history[1].f.value(), 0.0) << "the abandoned point x0 = 0";
        EXPECT_EQ(sol.history[2].sqp->trust_radius, on ? 4.5 : 50.0) << on;
    }
}

TEST(SqpSolverNonfiniteRollback, AnAcceptedStepOntoAnInfiniteGradientIsRolledBack) {
    NonfiniteAtTheBoundModel model(0.01);
    SqpSolver driver(nonfinite_rollback_options());
    SqpResult sol;
    ASSERT_NO_THROW(sol = driver.solve(hven::detail::problem_ref(model), (model).start_point()));
    std::printf("[ r2-1 ] gradient status=%d majors=%zu x0=%.12g rollbacks=%ld\n",
                static_cast<int>(sol.status), sol.history.size(), sol.x(0),
                static_cast<long>(sol.counters.nonfinite_step_rollbacks));
    EXPECT_EQ(sol.status, SolveStatus::kOptimal);
    EXPECT_GT(sol.x(0), 0.5);
    EXPECT_NEAR(1.5 * std::sqrt(sol.x(0)) + 0.0075 / std::pow(sol.x(0), 0.25), 1.5, 1e-6)
        << "stationary in x0";
    EXPECT_GE(sol.counters.nonfinite_step_rollbacks, 1);
    EXPECT_EQ(sol.counters.diagnostics.nonfinite_subproblems, 0);
    // 12b-2: the abandoned point's major (nothing solved) is on the restored point's record.
    ASSERT_GE(sol.history.size(), 3u);
    EXPECT_EQ(sol.history[2].sqp->qp_solved, std::optional<bool>(false));
    EXPECT_TRUE(std::isnan(sol.history[1].stationarity_caller)) << "the abandoned point's gradient";
}

// BOUNDED: no rollback is taken where the shrink would cross the radius floor -- there
// the guard's exit stands, at the point the commit reached, exactly as before R2-1.
TEST(SqpSolverNonfiniteRollback, NoRollbackIsTakenAcrossTheRadiusFloor) {
    NonfiniteAtTheBoundModel model(0.0);
    SqpOptions opts = nonfinite_rollback_options();
    opts.trust_region_min = 60.0; // 100 * 0.5 < 60: the first shrink crosses the floor
    SqpSolver driver(opts);
    SqpResult sol;
    ASSERT_NO_THROW(sol = driver.solve(hven::detail::problem_ref(model), (model).start_point()));
    EXPECT_EQ(sol.status, SolveStatus::kNumericalError);
    // An iterate a step reached, no rollback possible.
    EXPECT_EQ(sol.stop_reason, StopReason::kNonFiniteIterate);
    EXPECT_NE(sol.message.find("non-finite"), std::string::npos) << sol.message;
    EXPECT_NE(sol.message.find("at major 1"), std::string::npos) << sol.message;
    EXPECT_EQ(sol.counters.nonfinite_step_rollbacks, 0);
    EXPECT_EQ(sol.counters.diagnostics.nonfinite_subproblems, 1);
    EXPECT_EQ(sol.x(0), 0.0);
    // 12b-2: + the terminal record of the refused (non-finite) subproblem, same point.
    ASSERT_EQ(sol.history.size(), 3u);
    EXPECT_EQ(sol.history[2].sqp->qp_solved, std::optional<bool>(false));
}

// THE FUNNEL IS PUT BACK (R2-1 rider R4). With one equality violated by 100 at the start
// the first step is h-TYPE (pred_df < 0.999 h^2): the funnel width goes 125 -> 62.5 when it
// is accepted onto x0 = 0, and the rollback must restore 125 -- a rejected step never moves
// the funnel. max_iter = 2 ends the solve on the first pass after the rollback, so the width
// the solve hands back (SqpWarmState::funnel_width) is the width at the restored iterate.
TEST(SqpSolverNonfiniteRollback, TheFunnelWidthIsPutBackAfterAnHTypeRollback) {
    NonfiniteAtTheBoundModel model(0.0, 100.0);
    SqpOptions opts = nonfinite_rollback_options();
    opts.common.max_iterations = 2;
    SqpSolver driver(opts);
    SqpResult sol;
    ASSERT_NO_THROW(sol = driver.solve(hven::detail::problem_ref(model), (model).start_point()));
    ASSERT_GE(sol.counters.nonfinite_step_rollbacks, 1);
    ASSERT_GE(sol.history.size(), 3u);
    EXPECT_EQ(sol.history[1].sqp->verdict,
              std::optional<StepVerdict>(StepVerdict::kAcceptFeasibilityStep))
        << "the premise: an h-type step (12b-2: on the record of the point it reached)";
    EXPECT_TRUE(sol.history[2].rolled_back) << "12b-2: on the record AT the restored point";
    EXPECT_EQ(sol.status, SolveStatus::kIterationLimit);
    EXPECT_EQ(sol.f, sol.history[0].f.value()) << "the solve stopped at the restored iterate";
    EXPECT_DOUBLE_EQ(SqpWarmAccess::state(sol.sqp_warm_start).funnel_width, 125.0)
        << "the pre-commit width: max(100, 1.25 * 100); the tightened one was 62.5";
    // And the whole solve still reaches the minimizer from there.
    NonfiniteAtTheBoundModel model2(0.0, 100.0);
    SqpSolver full(nonfinite_rollback_options());
    const SqpResult done = full.solve(hven::detail::problem_ref(model2), (model2).start_point());
    EXPECT_EQ(done.status, SolveStatus::kOptimal);
    EXPECT_NEAR(done.x(0), 1.0, 1e-6);
    EXPECT_GE(done.counters.nonfinite_step_rollbacks, 1);
}

// ROW FLAGS (R2-1 rider R3): a rollback row is flagged, and only a rollback row.
TEST(SqpSolverNonfiniteRollback, RollbackRowsCarryTheFlagAndNoOtherRowDoes) {
    NonfiniteAtTheBoundModel model(0.0);
    SqpSolver driver(nonfinite_rollback_options());
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    Index flagged = 0;
    for (const IterationRecord &row : sol.history) {
        if (row.rolled_back) {
            ++flagged;
            EXPECT_FALSE(row.sqp->qp_solved.value_or(false));
        }
    }
    EXPECT_EQ(flagged, sol.counters.nonfinite_step_rollbacks);
    EXPECT_FALSE(sol.history.front().rolled_back);
}

// THE BUDGET-BEST NEVER HOLDS A ROLLED-BACK POINT (R2-1 rider R1). The budget block runs
// before the subproblem guard, so the pass that measures the committed x0 = 0 records it as
// the best (h = 0 for both, f(0) = 0 < f(9)) and only then is the step rolled back. The
// best that stood before is put back: a budget exit on the pass after hands back (9, 0),
// the iterate the solve really stood on, not the point whose subproblem was refused.
TEST(SqpSolverNonfiniteRollback, TheBudgetBestIsNotARolledBackPoint) {
    NonfiniteAtTheBoundModel model(0.0);
    SqpOptions opts = nonfinite_rollback_options();
    opts.common.return_best = hven::ReturnBest::kOnLimit;
    opts.common.max_iterations = 2;
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
    ASSERT_GE(sol.counters.nonfinite_step_rollbacks, 1);
    EXPECT_EQ(sol.status, SolveStatus::kIterationLimit);
    EXPECT_TRUE(sol.returned_best_iterate);
    EXPECT_NE(sol.message.find("returned the best iterate"), std::string::npos) << sol.message;
    EXPECT_EQ(sol.x(0), 9.0) << "the rolled-back point x0 = 0 is not the best";
    EXPECT_GT(sol.f, 0.0);
}

// THE FULL-STEP MODE IS OFF-LIMITS (R2-1 rider R4): a warm solve begins in the full-step
// mode, which accepts every step and has no funnel move to undo, and the rollback is not
// taken there -- the old exit stands, at the point the commit reached.
TEST(SqpSolverNonfiniteRollback, NoRollbackIsTakenInTheFullStepMode) {
    NonfiniteAtTheBoundModel seed_model(0.0);
    SqpSolver seed_driver(nonfinite_rollback_options());
    const SqpResult seed =
        seed_driver.solve(hven::detail::problem_ref(seed_model), (seed_model).start_point());
    ASSERT_EQ(seed.status, SolveStatus::kOptimal);
    ASSERT_TRUE(SqpWarmAccess::state(seed.sqp_warm_start).valid);

    NonfiniteAtTheBoundModel model(0.0);
    hven::detail::SqpWarmState warm = SqpWarmAccess::state(seed.sqp_warm_start);
    warm.x = model.start_point(); // the warm object's point IS the start: back at (9, 0)
    SqpSolver driver(nonfinite_rollback_options());
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), model.start_point(),
                                       SqpWarmAccess::wrap(warm));
    EXPECT_EQ(sol.counters.start_level_used, StartLevel::kWarm);
    EXPECT_GE(sol.counters.diagnostics.full_step_majors, 1) << "the premise: the mode ran";
    EXPECT_EQ(sol.counters.nonfinite_step_rollbacks, 0);
    EXPECT_EQ(sol.status, SolveStatus::kNumericalError) << "the old exit stands";
    EXPECT_EQ(sol.counters.diagnostics.nonfinite_subproblems, 1);
    EXPECT_EQ(sol.x(0), 0.0);
}

// THE WATCHDOG'S RESTORE IS NOT A COMMIT (R2-1 rider R4). Newton on f' = atan(x) diverges
// from x = 2 (|f'| grows 1.107, 1.295, 1.499 along 2, -3.53, 13.9), so the full-step mode's
// watchdog restores the warm point on the pass that measures x = 13.9 -- the point whose
// Hessian this model makes +inf (|x| > 10). The restore moved the iterate by other means
// than a commit, so the commit's snapshot is invalid: no rollback is counted for it, and
// the solve carries on from the restored point, never stepping from the infinite Hessian.
namespace {
class AtanDivergenceModel : public NlpModel {
  public:
    Index n() const override { return 1; }
    Index me() const override { return 0; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override {
        return x(0) * std::atan(x(0)) - 0.5 * std::log1p(x(0) * x(0));
    }
    Vec eval_grad(const Vec &x) const override {
        Vec g(1);
        g << std::atan(x(0));
        return g;
    }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &x, double s, const Vec &, const Vec &) const override {
        SpMatRM h(1, 1);
        h.insert(0, 0) = std::abs(x(0)) > 10.0 ? std::numeric_limits<double>::infinity()
                                               : s / (1.0 + x(0) * x(0));
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 1); }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 1); }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return Vec::Constant(1, 2.0); }

  private:
    Vec lo_ = Vec::Constant(1, -1e3);
    Vec up_ = Vec::Constant(1, 1e3);
};
} // namespace

TEST(SqpSolverNonfiniteRollback, AWatchdogRestoreInvalidatesTheSnapshot) {
    SqpOptions opts = nonfinite_rollback_options();
    opts.trust_region_initial = 1e3;
    opts.trust_region_max = 1e3;
    AtanDivergenceModel seed_model;
    // A warm object for this model: one solve, then its export.
    SqpSolver seed_driver(opts);
    const SqpResult seed =
        seed_driver.solve(hven::detail::problem_ref(seed_model), (seed_model).start_point());
    ASSERT_TRUE(SqpWarmAccess::state(seed.sqp_warm_start).valid);

    AtanDivergenceModel model;
    hven::detail::SqpWarmState warm = SqpWarmAccess::state(seed.sqp_warm_start);
    warm.x = model.start_point(); // the warm object's point IS the start: x = 2
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), model.start_point(),
                                       SqpWarmAccess::wrap(warm));
    EXPECT_EQ(sol.counters.start_level_used, StartLevel::kWarm);
    EXPECT_EQ(sol.counters.watchdog_restores, 1) << "the premise: the watchdog fired";
    EXPECT_EQ(sol.counters.nonfinite_step_rollbacks, 0);
    EXPECT_EQ(sol.counters.diagnostics.nonfinite_subproblems, 0);
    EXPECT_EQ(sol.status, SolveStatus::kOptimal);
    EXPECT_NEAR(sol.x(0), 0.0, 1e-6);
}

// ... AND kIterationLimit STILL PROPAGATES WHEN THE RETRY FAILS TOO. HS76 is a
// convex QP whose FIRST subproblem needs more than 3 minor iterations at
// every radius the loop tries, so the retry hits the same cap and the interim
// kIterationLimit -> kNumericalError mapping fires exactly where it was meant to.
TEST(SqpSolverQpFailure, RepeatedQpMaxIterStillPropagates) {
    const HsProblem hs = make_hs(76);
    SqpOptions opts;
    opts.common.max_iterations = 60;
    opts.qp.max_iterations = 3;
    // The "needs more than 3 minors at every radius" premise is a
    // property of the walk without the independent working set (Debug's walk
    // finishes a retry inside the cap with the independent working set on).
    opts.qp.independent_working_set = false;
    // THE OLD GATE, WRITTEN OUT. This fixture pins the
    // mechanism the ONE-retry gate has: the second consecutive failure at an
    // iterate ends the solve. The SHIPPED default is now
    // `max_consecutive_qp_failures = 3` (the CUTEst TRAIN reading,
    // docs/notes/data/2026-09-m7-w2-m1-qp-cap/), which routes two more, so
    // the budget is written out here rather than defaulted -- the pins below
    // are unchanged and are still the statement about the mechanism.
    opts.advanced.max_consecutive_qp_failures = 1;
    // ... and the routing written out likewise: no failed-subproblem step.
    opts.advanced.qp_failure_step = false;
    SqpSolver driver(with_sqp_walk(opts));
    const SqpResult sol =
        driver.solve(hven::detail::problem_ref(*hs.model), (*hs.model).start_point());

// OBSERVED (results note D5): on Accelerate, HS76's subproblem at the halved
// radius finishes INSIDE the 3-minor-iteration cap, so the first retry
// succeeds (row 1, kOptimal at Delta = 0.5, step accepted -- f moves from
// -1.25 to -3.05859375 on row 2) and, per the reset rules the next test
// documents, a FRESH failure chain starts; the second chain (rows 2-3)
// repeats kIterationLimit and the interim kIterationLimit -> kNumericalError mapping fires
// there. Same terminal contract, longer chain: the fixture's "needs more than
// 3 minors at every radius" premise is Pardiso-specific.
#ifdef USE_ACCELERATE_SPARSE
    // Declared pin move: a minor-cap exit is kStalled, was kNumericalError.
    EXPECT_EQ(sol.status, SolveStatus::kStalled);
    ASSERT_EQ(sol.history.size(), 5u); // 12b-2: + the terminal record of the failing subproblem
    EXPECT_EQ(sol.history[1].sqp->qp_status.value_or(hven::QpStatus::kOptimal),
              QpStatus::kIterationLimit);
    EXPECT_EQ(sol.history[2].sqp->qp_status.value_or(hven::QpStatus::kOptimal), QpStatus::kOptimal);
    EXPECT_EQ(sol.history[3].sqp->qp_status.value_or(hven::QpStatus::kOptimal),
              QpStatus::kIterationLimit);
    EXPECT_EQ(sol.history[4].sqp->qp_status.value_or(hven::QpStatus::kOptimal),
              QpStatus::kIterationLimit);
    EXPECT_DOUBLE_EQ(sol.history[1].sqp->trust_radius, 0.5 * sol.history[0].sqp->trust_radius);
    EXPECT_DOUBLE_EQ(sol.history[3].sqp->trust_radius, 0.5 * sol.history[2].sqp->trust_radius);
    EXPECT_EQ(sol.counters.rejected_steps, 2);
#elif defined(NDEBUG)
    // U0 (unified flags, 2026-08-16, declared): under -ffast-math
    // -march=native the MKL Release chain takes the SAME longer shape the
    // Accelerate arm above documents -- the subproblem at the halved radius
    // finishes inside the 3-minor cap, so the first retry succeeds and a
    // fresh failure chain starts. The D5 observation's own diagnosis said it:
    // the fixture's "needs more than 3 minors at every radius" premise is a
    // codegen-level property, not a Pardiso guarantee, and the unified flags
    // moved MKL Release onto the other side of it. The terminal contract --
    // kIterationLimit repeats exhaust the retry and map to kNumericalError -- is
    // UNCHANGED (the status pin did not move). Debug, whose arithmetic the
    // unification did not touch, still walks the original two-row chain (the
    // #else arm). Two fresh reproductions agreed.
    // Declared pin move: a minor-cap exit is kStalled, was kNumericalError.
    EXPECT_EQ(sol.status, SolveStatus::kStalled);
    ASSERT_EQ(sol.history.size(), 5u); // 12b-2: + the terminal record of the failing subproblem
    EXPECT_EQ(sol.history[1].sqp->qp_status.value_or(hven::QpStatus::kOptimal),
              QpStatus::kIterationLimit);
    EXPECT_EQ(sol.history[2].sqp->qp_status.value_or(hven::QpStatus::kOptimal), QpStatus::kOptimal);
    EXPECT_EQ(sol.history[3].sqp->qp_status.value_or(hven::QpStatus::kOptimal),
              QpStatus::kIterationLimit);
    EXPECT_EQ(sol.history[4].sqp->qp_status.value_or(hven::QpStatus::kOptimal),
              QpStatus::kIterationLimit);
    EXPECT_DOUBLE_EQ(sol.history[1].sqp->trust_radius, 0.5 * sol.history[0].sqp->trust_radius);
    EXPECT_DOUBLE_EQ(sol.history[3].sqp->trust_radius, 0.5 * sol.history[2].sqp->trust_radius);
    EXPECT_EQ(sol.counters.rejected_steps, 2);
#else
    // Declared pin move: Debug now walks the SAME four-row chain Release
    // does, so the two arms of this split carry the same read-out. MEASURED:
    // `history.size()` 2 -> 4 in Debug, with the same alternation of kIterationLimit and
    // kOptimal and the same two halvings. The terminal polish's QP answers get the middle
    // subproblem through, which is the row that was missing. The split is KEPT rather than
    // collapsed because the chain's length is build-arithmetic-dependent by the note
    // above and a future divergence needs somewhere to land.
    // Declared pin move: a minor-cap exit is kStalled, was kNumericalError.
    EXPECT_EQ(sol.status, SolveStatus::kStalled);
    ASSERT_EQ(sol.history.size(), 5u); // 12b-2: + the terminal record of the failing subproblem
    EXPECT_EQ(sol.history[1].sqp->qp_status.value_or(hven::QpStatus::kOptimal),
              QpStatus::kIterationLimit);
    EXPECT_EQ(sol.history[2].sqp->qp_status.value_or(hven::QpStatus::kOptimal), QpStatus::kOptimal);
    EXPECT_EQ(sol.history[3].sqp->qp_status.value_or(hven::QpStatus::kOptimal),
              QpStatus::kIterationLimit);
    EXPECT_EQ(sol.history[4].sqp->qp_status.value_or(hven::QpStatus::kOptimal),
              QpStatus::kIterationLimit);
    EXPECT_DOUBLE_EQ(sol.history[1].sqp->trust_radius, 0.5 * sol.history[0].sqp->trust_radius);
    EXPECT_DOUBLE_EQ(sol.history[3].sqp->trust_radius, 0.5 * sol.history[2].sqp->trust_radius);
    EXPECT_EQ(sol.counters.rejected_steps, 2);
#endif
}

// THE ROUTED ROW IS EVIDENCE THE RESTORATION GATE READS, AND THE "ONE-SHOT"
// BOUND DOES NOT LIMIT HOW MUCH. This test exists because the header used to
// claim it did -- "at most one of the three can come from a QP failure, since
// the retry is one-shot" -- which is false, and falsified by the driver's own
// two reset rules:
//
//     qp_failures_in_a_row   resets on ANY subproblem that reaches kOptimal
//     rejections_at_iterate  resets only when a step is ACCEPTED
//
// so the one-shot bound is per FAILURE CHAIN, and a successful solve in
// between starts a fresh chain while the rejection count keeps climbing.
//
// FIXTURE: HS1 (Rosenbrock, box-constrained) from its published start at
// trust_region_initial = 12 with the ENGINE's minor-iteration budget capped at 2. The
// observed trial sequence, identical in both algebra modes:
//
//   trial 0, Delta = 12   kOptimal, ACCEPTED  -> iterate moves; counts reset
//   trial 1, Delta = 12   kIterationLimit, ROUTED    -> rejections_at_iterate = 1
//   trial 2, Delta =  6   kOptimal, kReject   -> rejections_at_iterate = 2,
//                                                and the failure CHAIN resets
//   trial 3, Delta =  3   kIterationLimit, ROUTED    -> rejections_at_iterate = 3
//   trial 4, Delta =  1.5 kIterationLimit            -> chain is 1, so it PROPAGATES
//
// At trial 3 the count reaches kRestoreMinRejections with TWO of its three
// entries contributed by routed QP failures that no strategy ever judged. Had
// trial 4's subproblem succeeded, judge() would have been called with
// ctx.rejections_at_iterate == 3 and conjunct (e) would have been satisfied on
// majority-QP-failure evidence.
//
// THAT IS DEFENSIBLE, AND THE POINT IS THAT IT IS DELIBERATE: conjunct (e)
// says "the radius has already been shrunk this many times at this iterate
// without the trial escaping the funnel", and a routed row satisfies that
// description exactly -- the radius was shrunk, the iterate did not move,
// nothing escaped. Nothing in KLV Lemma 5's hypothesis requires the shrink to
// have been caused by a JUDGED trial. What is not defensible is claiming the
// mix is bounded when it is not, so the mix is measured here instead.
// RE-MEASURED WITH THE ELASTIC TIER, AND IT DID NOT MOVE -- reported rather than
// assumed, because the elastic tier changed what a kInfeasible subproblem
// causes and this test is about the RESTORATION GATE. Every failing solve in
// the trajectory below returns kIterationLimit (the opts.qp.max_iterations = 2 cap), never
// kInfeasible, so the tier never activates: all five rows, both algebra
// modes, are bit-identical to the measurement taken before the tier existed.
//
// ============================ RESTORATION-PHASE UPDATE =============================
//
// THE TRAJECTORY IS UNCHANGED AGAIN (re-measured: the same five rows, both
// modes) AND ITS CONCLUSION IS NOT. This test used to be called
// RoutedFailuresCanFillTheRestorationGate, and at kRestoreMinRejections = 3 it
// was: the count above reaches exactly 3 with two of its three entries routed.
// The re-derivation of that constant for the restoration phase took it to 4 with THIS
// MEASUREMENT AS ONE OF ITS TWO ARGUMENTS (funnel.h, argument (II)): because the
// shrink-retry is one-shot per chain, routed rows cannot be ADJACENT, so at
// most ceil(r/2) of r consecutive rejections can be routed -- a MAJORITY only
// at odd r, and 4 is the smallest count that rules it out. So this fixture now
// stops ONE SHORT of the gate, and that is the derivation working as intended
// rather than coverage lost: what the test pins is unchanged (routed failures
// DO count toward the gate, and the mix is what it is), plus the new fact that
// the re-derived gate is not reachable from a 2-of-3 routed mix.
TEST(SqpSolverQpFailure, RoutedFailuresCountTowardTheRestorationGate) {
    for (const auto algebra :
         {QpWorkingSetAlgebra::kSchurBorder, QpWorkingSetAlgebra::kRefactorize}) {
        SCOPED_TRACE(algebra == QpWorkingSetAlgebra::kSchurBorder ? "border" : "refactorize");
        const HsProblem hs = make_hs(1);
        SqpOptions opts;
        opts.trust_region_initial = 12.0;
        opts.trust_region_max = 100.0;
        opts.common.max_iterations = 60;
        opts.qp.max_iterations = 2;
        opts.qp.working_set_algebra = algebra;
        // THE OLD GATE, WRITTEN OUT. This fixture pins the
        // mechanism the ONE-retry gate has: the second consecutive failure at an
        // iterate ends the solve. The SHIPPED default is now
        // `max_consecutive_qp_failures = 3` (the CUTEst TRAIN reading,
        // docs/notes/data/2026-09-m7-w2-m1-qp-cap/), which routes two more, so
        // the budget is written out here rather than defaulted -- the pins below
        // are unchanged and are still the statement about the mechanism.
        opts.advanced.max_consecutive_qp_failures = 1;
        // ... and the routing written out likewise: no failed-subproblem
        // step, so trials 1 and 3 stay UNJUDGED routed failures, which is what the
        // gate's arithmetic below is about.
        opts.advanced.qp_failure_step = false;
        SqpSolver driver(with_sqp_walk(opts));
        const SqpResult sol =
            driver.solve(hven::detail::problem_ref(*hs.model), (*hs.model).start_point());

        // RE-DERIVED (declared pin move). The routed failures now take the retry-ladder rungs,
        // and R3 (the other algebra) does not shrink, so the trajectory is one row longer:
        //
        //   trial 0, Delta = 12   kOptimal, accepted
        //   trial 1, Delta = 12   kIterationLimit, ROUTED via R3 (radius kept) -> rejections 1
        //   trial 2, Delta = 12   kOptimal, kReject                            -> rejections 2
        //   trial 3, Delta =  6   kOptimal, kReject                            -> rejections 3
        //   trial 4, Delta =  3   kIterationLimit, ROUTED via R1 (shrink)      -> rejections 4
        //   trial 5, Delta =  1.5 kIterationLimit -> budget spent, kStalled
        //
        // The count now REACHES kRestoreMinRejections = 4, with two of its four entries routed:
        // half, never a majority -- funnel.h's argument (II) is exactly that bound (routed rows
        // cannot be adjacent, so at most ceil(r/2) of r), now met with equality at r = 4. The
        // gate is not opened here because trial 5's subproblem fails and is never judged.
        ASSERT_EQ(sol.history.size(), 7u); // 12b-2: + the terminal record (trial 5, same point)
        // Trial 0 moved the iterate, so the rejection count restarts from it.
        EXPECT_EQ(sol.history[1].sqp->qp_status.value_or(hven::QpStatus::kOptimal),
                  QpStatus::kOptimal);
        EXPECT_NE(sol.history[1].sqp->verdict.value_or(hven::StepVerdict::kReject),
                  StepVerdict::kReject);
        const double radius[] = {12.0, 12.0, 12.0, 6.0, 3.0, 1.5};
        const QpStatus qp[] = {QpStatus::kOptimal,        QpStatus::kIterationLimit,
                               QpStatus::kOptimal,        QpStatus::kOptimal,
                               QpStatus::kIterationLimit, QpStatus::kIterationLimit};
        for (std::size_t k = 0; k < 6; ++k) {
            SCOPED_TRACE("trial " + std::to_string(k));
            EXPECT_DOUBLE_EQ(sol.history[k].sqp->trust_radius, radius[k]);
            EXPECT_EQ(sol.history[k + 1].sqp->qp_status.value_or(hven::QpStatus::kOptimal), qp[k]);
            if (k >= 1) {
                EXPECT_TRUE(sol.history[k + 1].sqp->qp_solved.value_or(false));
                EXPECT_DOUBLE_EQ(sol.history[k].f.value(), sol.history[1].f.value())
                    << "the iterate must not move";
                EXPECT_EQ(sol.history[k + 1].sqp->verdict.value_or(hven::StepVerdict::kReject),
                          StepVerdict::kReject);
            }
        }
        EXPECT_EQ(sol.counters.diagnostics.qp_retry_rung_algebra, 1);
        EXPECT_EQ(sol.counters.diagnostics.qp_retry_rung_shrink, 1);
        EXPECT_EQ(sol.counters.qp_failures_routed, 2);
        EXPECT_EQ(sol.counters.rejected_steps, 4);
        EXPECT_EQ(sol.counters.rejected_steps, kRestoreMinRejections)
            << "conjunct (e) reads exactly this count, and it is reached";
        EXPECT_LE(2 * sol.counters.qp_failures_routed, sol.counters.rejected_steps)
            << "routed entries are at most half of the count, never a majority";
        EXPECT_EQ(sol.counters.restoration_entries, 0);
        // THE NON-ADJACENCY THE DERIVATION RESTS ON, pinned directly: no two
        // consecutive rows are both routed failures, because the second
        // failure of one chain propagates instead of shrinking.
        // (The last row is excluded: it is the SECOND failure of one chain,
        // which is adjacent to its predecessor by definition and is what ENDS
        // the solve rather than adding to the count. 12b-2: trial k is on record k + 1, so the
        // pairs start at record 2 and the terminal record carries the excluded trial.)
        for (std::size_t k = 2; k + 2 < sol.history.size(); ++k) {
            const bool routed_here = sol.history[k].sqp->qp_status.value_or(
                                         hven::QpStatus::kOptimal) != QpStatus::kOptimal;
            const bool routed_next = sol.history[k + 1].sqp->qp_status.value_or(
                                         hven::QpStatus::kOptimal) != QpStatus::kOptimal;
            EXPECT_FALSE(routed_here && routed_next)
                << "rows " << k << "," << k + 1 << " are adjacent routed failures, which the "
                << "one-shot chain must make impossible except on the terminating pair";
        }
        // Declared pin move: a minor-cap exit is kStalled, was kNumericalError.
        EXPECT_EQ(sol.status, SolveStatus::kStalled);
        EXPECT_EQ(sol.stop_reason, StopReason::kSubproblemIterationLimit);

        // AND THE ELASTIC TIER NEVER ACTIVATED: every failure
        // above is kIterationLimit, so this trajectory is bit-identical to the one measured
        // before the tier existed.
        // Pinned rather than asserted in prose, so that a future change which
        // routes some other status into the tier cannot silently rewrite what
        // this test is measuring.
        EXPECT_EQ(sol.counters.elastic_activations, 0);
    }
}

// =========================================================================
// SqpSolverSoc -- the second-order correction.
// =========================================================================

// build_soc_subproblem UNIT-TESTED DIRECTLY, away from any
// engine or NLP model -- exactly the reason qp_failure_is_retryable is a
// free function (the shrink-retry's own precedent). Before this test the inequality
// branch (sqp_solver.h:1270-1279 as of commit 13bb229) was exercised by
// ZERO tests: every SOC-firing fixture in this file has mi() == 0. Two
// mutations survived as a result -- flipping bi_soc's sign, and deleting the
// "only on ACTIVE rows" guard -- because nothing ever read soc_qp.bi. This
// test reads it directly, on a MIXED equality+inequality QP with one ACTIVE
// and one INACTIVE inequality row, and is exact (EXPECT_DOUBLE_EQ) rather
// than approximate specifically so a sign error or a dropped guard cannot
// pass by coincidence.
//
// HAND-DERIVED. n = 2, me = 1, mi = 2. Ae = [1 0], Ai = [[1 0], [0 1]] (so
// Ae*p and Ai*p read off p's own components directly). p = (0.3, 0.7).
// ev.ce = 0.5, ev.ci = (0.2, -5.0) (the CURRENT iterate); ev_trial.ce = 1.2,
// ev_trial.ci = (0.9, -4.5) (the REJECTED trial point x + p). Row 0 is
// ACTIVE, row 1 is NOT.
//
//   EQUALITY:   r_e  = ev_trial.ce - ev.ce - Ae.p = 1.2 - 0.5 - 0.3 = 0.4
//               be_soc = -ev.ce - r_e = -0.5 - 0.4 = -0.9
//   INEQUALITY, row 0 (active):
//               r_i0 = ev_trial.ci(0) - ev.ci(0) - Ai.p(0) = 0.9-0.2-0.3=0.4
//               bi_soc(0) = -ev.ci(0) - r_i0 = -0.2 - 0.4 = -0.6
//   INEQUALITY, row 1 (INACTIVE): bi_soc(1) MUST equal the ORIGINAL qp.bi(1)
//               = 7.5 exactly, UNCHANGED -- not recomputed. The formula
//               applied anyway (what the deleted-guard mutation does) would
//               give r_i1 = -4.5-(-5.0)-0.7 = -0.2, bi_soc(1) = 5.0+0.2=5.2,
//               a DIFFERENT number, which is exactly what makes this row a
//               mutation-killing assertion rather than a vacuous one.
TEST(SqpSolverSoc, BuildSocSubproblemShiftsRhsOnActiveRowsOnly) {
    QpProblem qp;
    qp.H = SpMatRM(2, 2);
    qp.H.insert(0, 0) = 1.0;
    qp.H.insert(1, 1) = 1.0;
    qp.H.makeCompressed();
    qp.g = Vec(2);
    qp.g << -1.0, -1.0;

    qp.Ae = Eigen::SparseMatrix<double, Eigen::RowMajor>(1, 2);
    qp.Ae.insert(0, 0) = 1.0;
    qp.Ae.makeCompressed();
    qp.be = Vec(1);
    qp.be << -0.5; // the ORIGINAL rhs the rejected solve used; irrelevant to the shift

    qp.Ai = Eigen::SparseMatrix<double, Eigen::RowMajor>(2, 2);
    qp.Ai.insert(0, 0) = 1.0;
    qp.Ai.insert(1, 1) = 1.0;
    qp.Ai.makeCompressed();
    qp.bi = Vec(2);
    qp.bi << 1.0, 7.5; // row 1's value is the one that must SURVIVE unchanged

    qp.lower = Vec::Constant(2, -kInfBound);
    qp.upper = Vec::Constant(2, kInfBound);
    ASSERT_NO_THROW(qp.validate());

    NlpEval ev;
    ev.ce = Vec(1);
    ev.ce << 0.5;
    ev.ci = Vec(2);
    ev.ci << 0.2, -5.0;

    NlpEval ev_trial;
    ev_trial.ce = Vec(1);
    ev_trial.ce << 1.2;
    ev_trial.ci = Vec(2);
    ev_trial.ci << 0.9, -4.5;

    Vec p(2);
    p << 0.3, 0.7;
    std::vector<bool> ineq_active = {true, false};

    const QpProblem soc_qp = build_soc_subproblem(qp, ev, ev_trial, p, ineq_active);

    ASSERT_EQ(soc_qp.be.size(), 1);
    EXPECT_DOUBLE_EQ(soc_qp.be(0), -0.9);

    ASSERT_EQ(soc_qp.bi.size(), 2);
    EXPECT_DOUBLE_EQ(soc_qp.bi(0), -0.6);     // ACTIVE: shifted
    EXPECT_DOUBLE_EQ(soc_qp.bi(1), qp.bi(1)); // INACTIVE: UNCHANGED
    EXPECT_DOUBLE_EQ(soc_qp.bi(1), 7.5);      // ... and specifically not 5.2

    // ONLY be/bi are touched: H, g, Ae, Ai, lower, upper are the SAME
    // bytes -- this is what lets the re-solve reuse walk_engine.h's hot-start
    // K0 (see sqp_solver.h's WARM START paragraph).
    EXPECT_EQ(soc_qp.H.nonZeros(), qp.H.nonZeros());
    for (Index i = 0; i < 2; ++i) {
        EXPECT_DOUBLE_EQ(soc_qp.H.coeff(i, i), qp.H.coeff(i, i));
    }
    EXPECT_DOUBLE_EQ(soc_qp.g(0), qp.g(0));
    EXPECT_DOUBLE_EQ(soc_qp.g(1), qp.g(1));
    EXPECT_DOUBLE_EQ(soc_qp.lower(0), qp.lower(0));
    EXPECT_DOUBLE_EQ(soc_qp.upper(0), qp.upper(0));
}

// A pure-equality QP (mi == 0): the inequality branch must not be entered
// at all (it is guarded by qp.mi() > 0), and be_soc is the same formula in
// isolation.
TEST(SqpSolverSoc, BuildSocSubproblemHandlesEqualityOnlyQp) {
    QpProblem qp;
    qp.H = SpMatRM(1, 1);
    qp.H.insert(0, 0) = 2.0;
    qp.H.makeCompressed();
    qp.g = Vec(1);
    qp.g << 1.0;
    qp.Ae = Eigen::SparseMatrix<double, Eigen::RowMajor>(1, 1);
    qp.Ae.insert(0, 0) = 2.0;
    qp.Ae.makeCompressed();
    qp.be = Vec(1);
    qp.be << 3.0;
    qp.Ai = Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 1);
    qp.bi = Vec(0);
    qp.lower = Vec::Constant(1, -kInfBound);
    qp.upper = Vec::Constant(1, kInfBound);
    ASSERT_NO_THROW(qp.validate());

    NlpEval ev;
    ev.ce = Vec(1);
    ev.ce << -1.5;
    NlpEval ev_trial;
    ev_trial.ce = Vec(1);
    ev_trial.ce << 4.0;

    Vec p(1);
    p << 2.0; // Ae*p = 4.0
    const QpProblem soc_qp = build_soc_subproblem(qp, ev, ev_trial, p, {});

    // r_e = 4.0 - (-1.5) - 4.0 = 1.5; be_soc = -(-1.5) - 1.5 = 0.0.
    EXPECT_DOUBLE_EQ(soc_qp.be(0), 0.0);
    EXPECT_EQ(soc_qp.bi.size(), 0);
}

namespace {

// THE CLASSIC MARATOS FIXTURE (e.g. Nocedal & Wright, "Numerical
// Optimization", the discussion of the Maratos effect):
//
//     min   2(x0^2 + x1^2 - 1) - x0     s.t.  x0^2 + x1^2 = 1
//
// The true minimizer is x* = (1, 0), f* = -1 (on the circle the first term
// is identically 0, so the problem reduces to minimizing -x0 on the unit
// circle). The classic illustration starts at x0 = (cos theta, sin theta)
// for small theta > 0, i.e. EXACTLY ON the constraint, close to x*.
class MaratosModel : public NlpModel {
  public:
    explicit MaratosModel(double theta) : theta_(theta) {}
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }

    double eval_f(const Vec &x) const override {
        return 2.0 * (x(0) * x(0) + x(1) * x(1) - 1.0) - x(0);
    }
    Vec eval_grad(const Vec &x) const override {
        Vec g(2);
        g << 4.0 * x(0) - 1.0, 4.0 * x(1);
        return g;
    }
    Vec eval_ce(const Vec &x) const override {
        Vec c(1);
        c << x(0) * x(0) + x(1) * x(1) - 1.0;
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &le, const Vec &) const override {
        // Hess f = 4*I; Hess cE = 2*I (cE is itself a quadratic form).
        SpMatRM h(2, 2);
        h.insert(0, 0) = obj_scale * 4.0 + le(0) * 2.0;
        h.insert(1, 1) = obj_scale * 4.0 + le(0) * 2.0;
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &x) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(1, 2);
        j.insert(0, 0) = 2.0 * x(0);
        j.insert(0, 1) = 2.0 * x(1);
        j.makeCompressed();
        return j;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
    }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(2, -kInfBound);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(2, kInfBound);
        return u;
    }
    Vec start_point() const override {
        Vec x(2);
        x << std::cos(theta_), std::sin(theta_);
        return x;
    }

  private:
    double theta_;
};

} // namespace

// THE BRIEF'S TEST (a). theta = 0.1, x0 = (cos theta, sin theta), EXACTLY on
// the circle, so h(x0) = 0 exactly.
//
// TRIAL 0 IS EXACT CLOSED-FORM ALGEBRA, because lambda_e starts at 0 (the
// driver's own convention), so the FIRST subproblem's Hessian is 4*I -- the
// pure objective Hessian, no cE contribution -- and f is itself EXACTLY
// quadratic, so a QP model built from f's own exact gradient/Hessian
// reproduces f's true value along ANY step: pred_df == actual_df identically
// on this one trial, for every theta. Writing p = t*(-sin theta, cos theta)
// (the tangent direction; Je.p = 0 needs exactly this form) and minimizing
// the model along it gives t* = -sin(theta)/4, i.e.
//     p0 = (sin^2(theta)/4, -sin(theta)cos(theta)/4),   pred_df0 = sin^2(theta)/8.
// Since pred_df == actual_df here, Eq. (11)'s Armijo test
// (actual_df >= sigma*pred_df, sigma = 1e-4) holds for ANY positive
// pred_df, so trial 0 is ALWAYS accepted -- an algebraic fact, not luck.
// Landing point x1 = x0 + p0 has, again exactly,
//     cE(x1) = sin^2(theta)/16   and   lambda_e (returned) = (cos(theta) - 4)/2,
// both verified against this fixture at theta = 0.1: cE(x1) = 6.229194e-4,
// lambda_e = -1.50250 (both machine-exact against the driver's own trial-0
// output; see the assertions below).
//
// TRIAL 1 IS WHERE MARATOS HAPPENS. lambda_e = -1.5025 makes the Hessian of
// the LAGRANGIAN (not of f alone) H1 = diag(4 + 2*lambda_e) = diag(0.99500),
// i.e. NEARLY THE IDENTITY -- the textbook second-order-sufficient
// configuration in which the reduced Hessian along the tangent direction is
// positive and the QP step is a genuinely good, superlinear DIRECTION. Yet
// because the constraint is curved, the actual step overshoots it: at
// EXACTLY H = I on the circle (the theoretical limit theta -> 0 this trial
// approaches), the identical tangent-direction algebra gives, in closed
// form, p = (sin^2 theta, -sin(theta)cos(theta)), for which
//     cE(x + p) = sin^2(theta)   (h RISES, from ~0 to O(theta^2))
//     f(x + p) - f(x) = sin^2(theta)   (f RISES too -- BOTH signatures at once).
// Trial 1's actual H1 (0.99500, not exactly 1) and actual x1 (not exactly on
// the circle) make the numbers below MEASURED rather than closed-form, but
// the mechanism -- and its sign -- is exactly this one: h_new > h_old AND
// f_new > f_old on a step whose own model promised descent.
TEST(SqpSolverSoc, SocDefeatsMaratos) {
    constexpr double kTheta = 0.1;
    MaratosModel model(kTheta);

    // --- WITH SOC (the default) -------------------------------------------
    SqpOptions opts_soc = with_sqp_walk();
    opts_soc.common.optimality_tol = 1e-8;
    opts_soc.common.feasibility_tol = 1e-8;
    opts_soc.advanced.second_order_correction = true; // the default; stated for the reader
    StepLog log;
    record_steps_into(opts_soc, &log);
    SqpSolver driver_soc(opts_soc);
    const SqpResult sol_soc =
        driver_soc.solve(hven::detail::problem_ref(model), (model).start_point());
    record_history(sol_soc, "maratos_soc_on");

    // Trial 0: closed-form exact values, asserted to the derivation above.
    // Tolerance 1e-14, not 1e-15: these compare a value computed by the
    // real driver (accumulated through several floating-point operations
    // in a different order) against a value computed here from closed-form
    // sin/cos calls, and 1e-15 is tight enough to be platform/libm-
    // sensitive (a different but equally valid rounding of sin/cos, or a
    // differently-ordered summation, can legitimately land one ULP further
    // out at this magnitude).
    ASSERT_GE(log.ctx.size(), 2u);
    EXPECT_EQ(log.verdict[0], StepVerdict::kAcceptObjectiveStep);
    EXPECT_NEAR(log.ctx[0].pred_df, std::sin(kTheta) * std::sin(kTheta) / 8.0, 1e-14);
    EXPECT_NEAR(log.ctx[0].f_old - log.ctx[0].f_new, log.ctx[0].pred_df, 1e-14)
        << "trial 0's QP model is EXACT for this quadratic f: actual == predicted";
    EXPECT_NEAR(log.ctx[0].h_new, std::sin(kTheta) * std::sin(kTheta) / 16.0, 1e-14);

    // Trial 1: THE MARATOS SIGNATURE, verified against the real driver
    // (measured, per the derivation above): both f and h get WORSE on the
    // raw QP step, yet SOC rescues it.
    EXPECT_EQ(log.verdict[1], StepVerdict::kReject);
    EXPECT_GT(log.ctx[1].h_new, log.ctx[1].h_old)
        << "the Maratos signature: constraint violation must INCREASE";
    EXPECT_GT(log.ctx[1].f_new, log.ctx[1].f_old)
        << "the Maratos signature: the objective must ALSO increase";
    // Same portability note as trial 0's block above: 1e-14, not 1e-15.
    EXPECT_NEAR(log.ctx[1].h_old, 0.0006229194424611991, 1e-14);
    EXPECT_NEAR(log.ctx[1].h_new, 0.005678149281314715, 1e-9);
    EXPECT_NEAR(log.ctx[1].f_new, -0.9914787438395734, 1e-9);
    ::testing::Test::RecordProperty("maratos_trial1_h_old",
                                    fmt::format("{:.10g}", log.ctx[1].h_old));
    ::testing::Test::RecordProperty("maratos_trial1_h_new",
                                    fmt::format("{:.10g}", log.ctx[1].h_new));

    // The RESCUE: a second judge() call, on the corrected point, reads
    // ACCEPT with h collapsed by ~600x and f BETTER than the pre-Maratos
    // iterate (not merely better than the raw step).
    ASSERT_GE(log.ctx.size(), 3u);
    EXPECT_TRUE(log.verdict[2] == StepVerdict::kAcceptObjectiveStep ||
                log.verdict[2] == StepVerdict::kAcceptFeasibilityStep);
    EXPECT_LT(log.ctx[2].h_new, log.ctx[1].h_old)
        << "the corrected point beats even the PRE-Maratos iterate's violation";
    EXPECT_NEAR(log.ctx[2].h_new, 9.822740831166854e-06, 1e-12);
    EXPECT_NEAR(log.ctx[2].f_new, -0.9999851947563363, 1e-9);

    // pred_df is NOT recomputed from the SOC step -- it is
    // the ORIGINAL, REJECTED QP's pred_df, reused UNCHANGED (sqp_solver.h's
    // SECOND-ORDER CORRECTION note). Pinned as an EXACT equality between the
    // two judge() calls' own StepContext, not merely inferred from the
    // outcome: recomputing it from qs_soc.x would give a DIFFERENT number
    // (a different step, generally against a different pred_df), so this
    // assertion is what actually distinguishes the two implementations.
    EXPECT_DOUBLE_EQ(log.ctx[2].pred_df, log.ctx[1].pred_df)
        << "pred_df must be the ORIGINAL QP's, not recomputed from the SOC step";

    ASSERT_EQ(sol_soc.status, SolveStatus::kOptimal);
    EXPECT_LE(sol_soc.counters.major_iters, 6); // observed: 4
    EXPECT_EQ(sol_soc.counters.rejected_steps, 0)
        << "every trial ends accepted -- the SOC rescue on trial 1 is what makes this true";
    EXPECT_EQ(sol_soc.counters.soc_steps, 1);
    EXPECT_NEAR(sol_soc.f, -1.0, 1e-8);
    EXPECT_NEAR(sol_soc.x(0), 1.0, 1e-6);
    EXPECT_NEAR(sol_soc.x(1), 0.0, 1e-6);

    // THE HOT-START OBSERVATION (mirrors
    // SqpSolverTrustRegion.RejectionShrinksAndRetriesHotly's own pin, for the
    // SAME three conditions -- see sqp_solver.h's WARM START paragraph): the
    // SOC re-solve's OWN factorization cost is recoverable as the difference
    // between the aggregate and the per-row sum (sqp_solver_types.h's own note on
    // why those can now differ), and it is asserted as the OBSERVED value
    // (0), not merely claimed in a comment.
    Index row_factorizations = 0;
    for (const IterationRecord &h : sol_soc.history) {
        row_factorizations += h.diagnostics.sqp->qp_factorizations.value_or(0);
    }
    const Index soc_own_factorizations = sol_soc.counters.factorizations - row_factorizations;
    EXPECT_EQ(soc_own_factorizations, 0)
        << "the SOC re-solve's own K0 should be reused: H/Ae/Ai unchanged, "
           "(primal_delta, dual_mu) unchanged, seed == the rejected solve's own exit working set";

    // "UNIT STEPS ACCEPTED": the radius never had to move -- neither shrunk
    // (no un-rescued reject) nor grown (no step ever bound the radius).
    for (const IterationRecord &h : sol_soc.history) {
        EXPECT_DOUBLE_EQ(h.sqp->trust_radius, opts_soc.trust_region_initial)
            << "trial " << h.iteration;
    }

    // The accepted row that recorded the correction.
    bool soc_row_found = false;
    for (const IterationRecord &h : sol_soc.history) {
        if (h.soc.value_or(false)) {
            soc_row_found = true;
            EXPECT_NE(h.sqp->verdict.value_or(hven::StepVerdict::kReject), StepVerdict::kReject);
        }
    }
    EXPECT_TRUE(soc_row_found);

    // --- WITHOUT SOC: strictly more majors. THE DELTA IS THE TEST. --------
    SqpOptions opts_off = opts_soc;
    opts_off.advanced.second_order_correction = false;
    opts_off.advanced.make_strategy = nullptr; // fresh, unlogged strategy for this solve
    SqpSolver driver_off(opts_off);
    const SqpResult sol_off =
        driver_off.solve(hven::detail::problem_ref(model), (model).start_point());
    record_history(sol_off, "maratos_soc_off");

    ASSERT_EQ(sol_off.status, SolveStatus::kOptimal);
    EXPECT_EQ(sol_off.counters.soc_steps, 0);
    EXPECT_GT(sol_off.counters.rejected_steps, 0)
        << "with SOC off, trial 1's Maratos reject is never rescued";
    EXPECT_NEAR(sol_off.f, -1.0, 1e-8);
    EXPECT_GT(sol_off.counters.major_iters, sol_soc.counters.major_iters)
        << "observed: " << sol_off.counters.major_iters << " (off) vs "
        << sol_soc.counters.major_iters << " (on)";
    ::testing::Test::RecordProperty("maratos_majors_soc_on",
                                    static_cast<int>(sol_soc.counters.major_iters));
    ::testing::Test::RecordProperty("maratos_majors_soc_off",
                                    static_cast<int>(sol_off.counters.major_iters));
}

namespace {

// A REJECTED TRIAL WHOSE VIOLATION DECREASES. Reuses FlatQuarticModel's own
// x0-dynamics UNCHANGED (see that class and
// SqpSolverTrustRegion.RejectionShrinksAndRetriesHotly for the hand-derived
// trajectory: Delta = 2 -> 1 -> 0.5, the first two REJECTED on Eq. (11), the
// third ACCEPTED) and adds ONE LINEAR equality purely in x1, decoupled from
// x0 (the added Hessian block is IDENTICALLY ZERO: cE is affine, so
// eval_hess is untouched and x0's algebra is bit-for-bit what
// RejectionShrinksAndRetriesHotly already pins).
//
// BECAUSE cE IS LINEAR, THE LINEARIZATION IS EXACT: Je is a CONSTANT row, so
// cE(x + p) = cE(x) + Je.p identically, with no second-order term at all.
// The equality row is solved EXACTLY by the engine on every trial (an
// equality is a hard constraint), so h_new = 0 EXACTLY whenever the box
// admits |p1| = |x1_start - 2|, which it does at every radius used here
// (0.5, 1, 2) for x1_start = 1.7 (|p1| = 0.3 <= 0.5, the smallest radius
// tried). So h_new = 0 < h_old = 0.3 on EVERY trial at this iterate,
// including the two REJECTED ones -- SOC's gate (h_new > h_old) must stay
// closed on both, regardless of why they were rejected.
class QuarticWithLinearEqualityModel : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }

    // x1's OWN objective term is centered at the constraint's OWN target
    // (2.0), not at 0: 0.5*(x1 - 2)^2, so moving x1 toward the target the
    // equality wants COSTS the model NOTHING extra (its own unconstrained
    // minimizer already sits there) -- x1's contribution to pred_df is then
    // POSITIVE, keeping trial 0's overall classification f-type (see the
    // derivation above the test) rather than accidentally flipping it
    // h-type through an unrelated, uncontrolled x1 cost.
    double eval_f(const Vec &x) const override {
        return 0.25 * std::pow(x(0), 4) - x(0) + 0.5 * (x(1) - 2.0) * (x(1) - 2.0);
    }
    Vec eval_grad(const Vec &x) const override {
        Vec g(2);
        g << x(0) * x(0) * x(0) - 1.0, x(1) - 2.0;
        return g;
    }
    Vec eval_ce(const Vec &x) const override {
        Vec c(1);
        c << x(1) - 2.0;
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &x, double obj_scale, const Vec &, const Vec &) const override {
        // cE(x) = x1 - 2 is AFFINE: its Hessian contribution is exactly
        // zero, so H is UNCHANGED from FlatQuarticModel's regardless of
        // lambda_e.
        SpMatRM h(2, 2);
        h.insert(0, 0) = obj_scale * 3.0 * x(0) * x(0);
        h.insert(1, 1) = obj_scale * 1.0;
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(1, 2);
        j.insert(0, 1) = 1.0;
        j.makeCompressed();
        return j;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
    }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(2, -kInfBound);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(2, kInfBound);
        return u;
    }
    Vec start_point() const override {
        Vec x(2);
        x << 0.5, 1.7; // h0 = |1.7 - 2| = 0.3
        return x;
    }
};

} // namespace

// THE BRIEF'S TEST (b).
TEST(SqpSolverSoc, SocIsNotAttemptedWhenViolationDecreased) {
    QuarticWithLinearEqualityModel model;
    SqpOptions opts;
    opts.trust_region_initial = 2.0; // matches RejectionShrinksAndRetriesHotly's x0 dynamics
    opts.common.max_iterations = 20;
    opts.advanced.second_order_correction =
        true; // explicit: the point is that it still does not fire
    StepLog log;
    record_steps_into(opts, &log);
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
    record_history(sol, "quartic_linear_eq");

    ASSERT_GE(log.ctx.size(), 2u);
    // Trials 0 and 1 (Delta = 2, then 1) are REJECTED -- x0's Armijo failure,
    // unchanged from RejectionShrinksAndRetriesHotly -- but h DECREASES TO
    // EXACTLY 0 on both, per the derivation above.
    EXPECT_EQ(log.verdict[0], StepVerdict::kReject);
    EXPECT_DOUBLE_EQ(log.ctx[0].h_old, 0.3);
    EXPECT_DOUBLE_EQ(log.ctx[0].h_new, 0.0);
    EXPECT_LE(log.ctx[0].h_new, log.ctx[0].h_old);

    EXPECT_EQ(log.verdict[1], StepVerdict::kReject);
    EXPECT_DOUBLE_EQ(log.ctx[1].h_old, 0.3);
    EXPECT_DOUBLE_EQ(log.ctx[1].h_new, 0.0);
    EXPECT_LE(log.ctx[1].h_new, log.ctx[1].h_old);

    EXPECT_GE(sol.counters.rejected_steps, 2);
    EXPECT_EQ(sol.counters.soc_steps, 0)
        << "h_new <= h_old on every reject here -- SOC's gate (h_new > h_old) "
           "must stay closed regardless of why the trial was rejected";

    // The rest of the trajectory is unaffected: it still converges (x0's own
    // quartic story is untouched, and x1 is pinned to 2 from trial 0 on).
    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    EXPECT_NEAR(sol.x(0), 1.0, 1e-9);
    EXPECT_NEAR(sol.x(1), 2.0, 1e-12);
}

// THE ROUTED-FAILURE CASE. A routed QP failure (the shrink-retry's SUBPROBLEM FAILURE
// ROUTING) never even reaches the code that could attempt SOC: that branch
// returns/continues before `verdict` is ever assigned from judge(), so the
// gate `verdict == StepVerdict::kReject` is structurally unreachable there,
// not merely false. Both routed statuses are exercised, reusing the shrink-retry's
// own fixtures verbatim with opts.enable_soc left ON (the default) to prove
// the skip is not an artifact of the option being off.
TEST(SqpSolverSoc, SocIsSkippedOnRoutedFailures) {
    { // kNumericalError, routed (TwinSaddleModel, exactly
      // QpNumericalErrorShrinksInsteadOfAborting's setup).
        TwinSaddleModel model(2);
        SqpOptions opts;
        opts.trust_region_initial = 3.0;
        opts.trust_region_max = 100.0;
        opts.common.max_iterations = 40;
        opts.advanced.second_order_correction = true;
        twin_saddle_premise(opts);
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

        ASSERT_EQ(sol.status, SolveStatus::kOptimal);
        ASSERT_EQ(sol.history.size(), 4u);
        EXPECT_EQ(sol.history[1].sqp->qp_status.value_or(hven::QpStatus::kOptimal),
                  QpStatus::kNumericalError);
        EXPECT_EQ(sol.history[1].sqp->verdict.value_or(hven::StepVerdict::kReject),
                  StepVerdict::kReject);
        EXPECT_FALSE(sol.history[1].soc.value_or(false));
        EXPECT_EQ(sol.counters.rejected_steps, 1);
        EXPECT_EQ(sol.counters.soc_steps, 0)
            << "a routed kNumericalError row never reaches judge(), so SOC's "
               "gate is unreachable, not merely closed";
    }
    { // kIterationLimit, routed (HS6 with a tight QP iteration cap, exactly
      // QpMaxIterTakesTheSameShrinkRetryPath's setup).
        const HsProblem hs = make_hs(6);
        SqpOptions opts = with_sqp_walk();
        opts.common.max_iterations = 60;
        opts.qp.max_iterations = 3;
        opts.advanced.second_order_correction = true;
        opts.advanced.qp_failure_step = false; // that setup's premise, as there
        SqpSolver driver(opts);
        const SqpResult sol =
            driver.solve(hven::detail::problem_ref(*hs.model), (*hs.model).start_point());

        ASSERT_EQ(sol.status, SolveStatus::kOptimal);
        int capped_rows = 0;
        for (const IterationRecord &h : sol.history) {
            if (h.sqp->qp_solved.value_or(false) &&
                h.sqp->qp_status.value_or(hven::QpStatus::kOptimal) == QpStatus::kIterationLimit) {
                ++capped_rows;
                EXPECT_EQ(h.sqp->verdict.value_or(hven::StepVerdict::kReject),
                          StepVerdict::kReject);
                EXPECT_FALSE(h.soc.value_or(false));
            }
        }
        EXPECT_EQ(capped_rows, 1);
        EXPECT_EQ(sol.counters.soc_steps, 0)
            << "a routed kMaxIter row never reaches judge() either";
    }
}

namespace {

// build_soc_subproblem's INTEGRATION HALF: a real NLP, run through the real
// driver, in which SOC's INEQUALITY branch fires on a genuinely CURVED,
// ACTIVE row -- complementing BuildSocSubproblemShiftsRhsOnActiveRowsOnly's
// isolated formula test with an end-to-end demonstration.
//
// x0 REUSES FlatQuarticModel's OWN dynamics verbatim (0.25 x0^4 - x0,
// decoupled Hessian block, no coupling into any constraint row) -- the
// KNOWN, hand-derived trajectory from RejectionShrinksAndRetriesHotly:
// Delta = 2 -> p0 = 7/6 (interior), f RISES by 0.746721, REJECTED on
// Eq. (11); the QUARTIC's own nonlinearity does this, with no constraint
// or multiplier evolution involved.
//
// x1 IS THE CURVED, ACTIVE INEQUALITY: cI0(x) = x1^2 - 4 <= 0 (must stay in
// [-2, 2]), engaged from the INTERIOR (x1_start = 1.8) by a small linear
// objective pull (-0.1 x1, wanting x1 as large as possible) plus a tiny
// quadratic regularizer (0.0005 x1^2, keeping H well-posed at
// lambda_i = 0). cI1(x) = x0 - 10 <= 0 is pure decoration: x0 stays near
// 0.5-1.7 throughout, nowhere near 10.
//
// THE 1-D "LINEARIZATION OVERSHOOTS A CONVEX CURVE" MECHANISM (no 2-D
// tangent freedom needed, unlike the circle): starting STRICTLY INSIDE
// (x1_start = 1.8, cI0(x1_start) = -0.76 < 0) with an objective that wants
// x1 to increase, the QP pushes p1 out to EXACTLY where the LINEARIZED row
// binds, x1_lin = (x1_start^2 + 4) / (2 x1_start). Substituting shows the
// TRUE value there is cI0(x1_lin) = (x1_start^2 - 4)^2 / (4 x1_start^2) >= 0
// ALWAYS (a perfect square) -- the linearization overshoots the true curve
// by an amount that is a SECOND-ORDER, curvature-driven, ALWAYS-POSITIVE
// quantity, exactly SOC's target. At x1_start = 1.8: h_new (from cI0 alone)
// = (3.24-4)^2/(4*3.24) = 0.5776/12.96 = 0.044567901... -- HAND-VERIFIED
// against the driver's own StepContext below.
//
// h_old = 0 (x1_start is FEASIBLE, x0 has no constraint of its own), so
// this row alone contributes the WHOLE Maratos signature (h_new > h_old)
// on the SAME trial x0's quartic already rejects on Eq. (11) grounds --
// two INDEPENDENT defects landing on one trial, by construction.
//
// WHY THE OVERALL VERDICT STAYS REJECTED EVEN AFTER SOC: x0 and x1 are
// decoupled (neither's Jacobian/Hessian touches the other), so the SOC
// re-solve corrects x1's row EXACTLY (h collapses to 0 -- see the
// assertion) while leaving x0's OWN step untouched (no row of either
// active constraint has a nonzero x0 entry). x0's quartic overshoot is an
// OBJECTIVE nonlinearity, not a CONSTRAINT one, and SOC only ever repairs
// the latter (see sqp_solver.h's SECOND-ORDER CORRECTION note) -- so the
// corrected point's f is STILL worse than f_old by (approximately) the
// same amount x0 alone would cost, and Armijo still fails. This is the
// HONEST, EXPECTED outcome, not a defect: SOC's job here is to demonstrate
// it repairs EXACTLY the curvature it targets, not to rescue every
// rejection regardless of cause.
class CurvedActiveInequalityModel : public NlpModel {
  public:
    static constexpr double kPull = 0.1;
    static constexpr double kReg = 0.0005;
    static constexpr double kBound = 4.0; // x1 in [-2, 2]

    Index n() const override { return 2; }
    Index me() const override { return 0; }
    Index mi() const override { return 2; }
    double eval_f(const Vec &x) const override {
        return 0.25 * std::pow(x(0), 4) - x(0) - kPull * x(1) + 0.5 * kReg * x(1) * x(1);
    }
    Vec eval_grad(const Vec &x) const override {
        Vec g(2);
        g << x(0) * x(0) * x(0) - 1.0, -kPull + kReg * x(1);
        return g;
    }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &x) const override {
        Vec c(2);
        c << x(1) * x(1) - kBound, x(0) - 10.0;
        return c;
    }
    SpMatRM eval_hess(const Vec &x, double obj_scale, const Vec &, const Vec &li) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = obj_scale * 3.0 * x(0) * x(0);
        h.insert(1, 1) = obj_scale * kReg + li(0) * 2.0;
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &x) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(2, 2);
        j.insert(0, 1) = 2.0 * x(1);
        j.insert(1, 0) = 1.0;
        j.makeCompressed();
        return j;
    }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(2, -kInfBound);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(2, kInfBound);
        return u;
    }
    Vec start_point() const override {
        Vec x(2);
        x << 0.5, 1.8;
        return x;
    }
};

} // namespace

TEST(SqpSolverSoc, SocFiresOnACurvedActiveInequalityAndImprovesH) {
    CurvedActiveInequalityModel model;
    SqpOptions opts;
    opts.trust_region_initial = 2.0; // x0's own known trajectory needs this radius
    opts.common.max_iterations = 20;
    opts.advanced.second_order_correction = true;
    StepLog log;
    record_steps_into(opts, &log);
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
    record_history(sol, "curved_ineq_soc");

    // Trial 0's RAW step: the Maratos signature, from x1's curved row alone
    // (h_old = 0, since x0 contributes nothing and x1 starts feasible).
    ASSERT_GE(log.ctx.size(), 2u);
    EXPECT_EQ(log.verdict[0], StepVerdict::kReject);
    EXPECT_DOUBLE_EQ(log.ctx[0].h_old, 0.0);
    EXPECT_NEAR(log.ctx[0].h_new, 0.044567901234567664, 1e-12);

    // SOC's rescue attempt: the very next judge() call is the CORRECTED
    // point, and its h has collapsed to (numerically) EXACTLY 0 -- cI0 is a
    // pure quadratic, so the frozen-Jacobian correction is EXACT for it,
    // just as build_subproblem's model is exact for a quadratic OBJECTIVE
    // (carry 1's own point, applied here to a constraint instead).
    EXPECT_LT(log.ctx[1].h_new, log.ctx[0].h_new)
        << "SOC's corrected point must be LESS infeasible than the raw rejected one";
    EXPECT_NEAR(log.ctx[1].h_new, 0.0, 1e-9);

    // THE HONEST LIMIT: the overall trial stays REJECTED. SOC repaired
    // EXACTLY the constraint curvature it targets (x1's row) and nothing
    // else; x0's own quartic overshoot is a SEPARATE, objective-side defect
    // that no constraint correction can fix. Documented, not a bug -- see
    // the class comment.
    EXPECT_EQ(log.verdict[1], StepVerdict::kReject);

    EXPECT_GE(sol.counters.soc_steps, 1);
    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    EXPECT_NEAR(sol.x(0), 1.0, 1e-6);
    EXPECT_NEAR(sol.x(1), 2.0, 1e-6);
}

// The multipliers a SOC ACCEPTANCE carries out are the
// RE-SOLVE'S OWN (qs_soc.lambda_e/lambda_i), not the ORIGINAL (rejected)
// solve's -- sqp_solver.h's ACCEPT vs REJECT paragraph says so; this pins
// it against a concrete number rather than leaving it asserted only by
// construction.
//
// kkt_tol/feas_tol are loosened to 5e-4 (looser than trial 2's own
// kkt_residual of 0.0003771519593, measured) so the solve CONVERGES at the
// very next major's convergence check, immediately after the SOC rescue,
// with NO further subproblem solved -- i.e. `sol.lambda_e` is EXACTLY what
// the SOC re-solve returned, untouched by any later major. Observed:
// majors == 2 (trial 0 accept, trial 1 SOC-rescued accept, trial 2 is the
// converged terminal row -- no subproblem built there), lambda_e =
// -1.4999961431933102, matching the hand-derived lambda_e ~= -1.5 this
// file's own SocDefeatsMaratos comment predicts H1 needs to reshape to
// ~= I (4 + 2*(-1.5) = 1).
TEST(SqpSolverSoc, SocAcceptedMultipliersComeFromTheReSolve) {
    constexpr double kTheta = 0.1;
    MaratosModel model(kTheta);
    SqpOptions opts;
    opts.common.optimality_tol = 5e-4;
    opts.common.feasibility_tol = 5e-4;
    opts.advanced.second_order_correction = true;
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    ASSERT_EQ(sol.counters.major_iters, 2);
    ASSERT_EQ(sol.history.size(), 3u);
    // 12b-2: trial 1's SOC rescue is on record 2, the converged point it reached (no subproblem
    // is built AT it, so no record follows).
    EXPECT_TRUE(sol.history[2].soc.value_or(false));
    EXPECT_FALSE(sol.history[1].soc.value_or(true));

    ASSERT_EQ(hven::detail::engine_rows(sol).lambda_e.size(), 1);
    EXPECT_NEAR(hven::detail::engine_rows(sol).lambda_e(0), -1.4999961431933102, 1e-9);
    EXPECT_NEAR(sol.f, -0.999985194756336, 1e-9);
}

// Extends SqpSolverContract.CallCountPerMajorIsBounded's
// own n_hess == accepted identity to a SOC-FIRING fixture. That identity
// would MISS a mutation that made the SOC path quietly rebuild the
// subproblem (an extra eval_hess), because none of that test's own three
// fixtures ever fires SOC. This one does (soc_steps == 1, verified), and
// n_hess == accepted holds here too: build_soc_subproblem never calls
// eval_hess (sqp_solver.h's SECOND-ORDER CORRECTION note). n_f/n_ce gain
// exactly ONE extra call beyond `rows` -- the ONE SOC re-solve that reached
// kOptimal paid one extra values-only fetch at the corrected point (MODEL
// EVALUATION's SOC paragraph) -- so the original
// CallCountPerMajorIsBounded identity `total == per_row*rows + accepted`
// does NOT hold unmodified here; this test states the SOC-aware version
// instead of silently reusing the old one.
//
// THE VALUES/DERIVATIVES SPLIT CHANGES n_grad/n_jac_e's OWN IDENTITY,
// and this is the fixture that catches it: n_grad/n_jac_e are NOT rows + 1
// any more, because funnel.h's judge() reads f/h only, so a REJECTED
// trial's gradient/Jacobian is never fetched, whether or not SOC was
// attempted from it -- only the loop-top evaluation and each ACCEPTED trial
// (direct, or SOC-promoted, exactly this fixture's rescue) pay for one, via
// sqp_solver.h's UPGRADE TO FULL sites. The SOC re-solve's "+1" values-only
// fetch above IS one such trial here (the rescue's whole point is that it
// gets PROMOTED), so it is already counted inside `accepted`, not on top of
// it -- unlike n_f/n_ce, whose "+1" is unconditional (every values-only
// fetch reads f/cE regardless of verdict).
TEST(SqpSolverSoc, SocRescuePaysNoExtraHessian) {
    CountingModel model(std::make_unique<MaratosModel>(0.1));
    SqpOptions opts = with_sqp_walk();
    opts.common.optimality_tol = 1e-8;
    opts.common.feasibility_tol = 1e-8;
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    ASSERT_EQ(sol.counters.soc_steps, 1);
    ASSERT_EQ(sol.counters.diagnostics.soc_applied, 1)
        << "this fixture's rescue must actually be promoted, "
           "or the n_grad/n_jac_e identity below proves nothing";

    const Index rows = static_cast<Index>(sol.history.size());
    const Index accepted = sol.counters.steps_accepted;

    // THE + 1 ON THE TWO DERIVATIVE COUNTS IS THE BRIDGE'S CLAIM PASS, and it
    // is emphatically NOT the thing this test guards. One solve(model, ...)
    // call builds one NlpModelAssembly, and laying one walks eval_hess and --
    // because MaratosModel declares equality rows -- eval_jac_e once each at
    // the start point (include/hven/detail/model/nlp_model_assembly.h's constructor
    // doc). What is still being asserted is that SOC adds NOTHING on top: a
    // SOC path that rebuilt the subproblem would read accepted + 2 here.
    EXPECT_EQ(model.n_hess, accepted + 1) << "SOC must add NO extra Hessian evaluation";
    EXPECT_EQ(model.n_f, rows + 1) << "the one successful SOC re-solve pays one extra values fetch";
    EXPECT_EQ(model.n_ce, rows + 1);
    EXPECT_EQ(model.n_grad, 1 + accepted);
    // + 1 more under the default column_scaling (kAuto): the rule's one
    // Jacobian probe at the start point; MaratosModel does not fire the gate.
    const Index probe = opts.column_scaling != SqpColumnScaling::kOff ? 1 : 0;
    ASSERT_FALSE(sol.scaling.columns_active);
    EXPECT_EQ(model.n_jac_e, 1 + accepted + 1 + probe);
    // NO LAY TERM ON THE INEQUALITY SIDE, and that is the claim pass's own
    // row-gating showing through rather than an omission: a model with mi() ==
    // 0 has its eval_jac_i skipped by the lay exactly as the solve skips it.
    EXPECT_EQ(model.n_ci, 0) << "MaratosModel has no inequalities";
    EXPECT_EQ(model.n_jac_i, 0);
}

// WHY seed_soc.x.setZero() IS NOT OPTIONAL, isolated at the
// ENGINE level exactly the way qp_engine_tr.cpp's
// QpEngineTr.SeededOppositeBoundPinDoesNotRecenterTheWindow isolates the
// IDENTICAL bug pattern for the plain rejection-retry path (that test's own
// `seed.x.setZero(); // the SQP driver's TR-centering discipline` comment is
// this test's whole point, applied to the SOC re-solve instead).
//
// H = I, g = (-100, -100) (same shape as that test): the unconstrained
// direction is (100, 100), so a SMALL radius box is what actually decides
// the step -- exactly the regime a POST-rejection SOC re-solve is in (a
// small correction against a box the ORIGINAL, larger step already
// explored). Solved once with NO radius override to reach the real bound
// (6, 6) -- this stands in for "the rejected solve's own step, qs.x" -- then
// re-solved WARM at radius 1.0 two ways:
//   CORRECT (seed.x zeroed, i.e. what build_soc_subproblem's caller does):
//     the window is [-1, 1] about p = 0, so the step is the radius itself,
//     (1, 1).
//   MUTANT (seed.x = the far solve's own x, i.e. deleting
//     `seed_soc.x.setZero()`): the window RE-CENTERS on (6, 6), so the
//     warm solve reports (6, 6) again, bit-identical to the far solve, AT
//     EVERY RADIUS -- the SOC re-solve would silently ignore its own radius
//     override entirely, exactly the corruption already eliminated for the plain
//     retry path.
TEST(SqpSolverSoc, SocSeedMustBeZeroedNotToRecenterTheWindow) {
    QpProblem qp;
    qp.H =
        Eigen::MatrixXd::Identity(2, 2).triangularView<Eigen::Upper>().toDenseMatrix().sparseView();
    qp.g = Vec(2);
    qp.g << -100.0, -100.0;
    qp.Ae = Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
    qp.be = Vec(0);
    qp.Ai = Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
    qp.bi = Vec(0);
    qp.lower = Vec::Zero(2);
    qp.upper = Vec::Constant(2, 6.0);
    ASSERT_NO_THROW(qp.validate());

    QpEngine engine{QpOptions{}, 0, hven::linear::DensePolicy::kNever,
                    hven::detail::QpExperimental{}};
    const QpSolution far = engine.solve(qp); // stands in for the rejected solve's qs
    ASSERT_EQ(far.status, QpStatus::kOptimal);
    EXPECT_NEAR(far.x(0), 6.0, 1e-9);
    EXPECT_NEAR(far.x(1), 6.0, 1e-9);

    QpSolveOverrides overrides;
    overrides.trust_region_radius = 1.0;

    // CORRECT: mirrors sqp_solver.h's `seed_soc = qs; seed_soc.x.setZero();`.
    QpSolution seed_correct = far;
    seed_correct.x.setZero();
    const QpSolution correct = engine.solve(qp, seed_correct, overrides);
    ASSERT_EQ(correct.status, QpStatus::kOptimal);
    EXPECT_NEAR(correct.x(0), 1.0, 1e-8);
    EXPECT_NEAR(correct.x(1), 1.0, 1e-8);

    // MUTANT: seed_soc.x left as the "rejected step" (far.x) -- the bug
    // `seed_soc.x.setZero()` exists to prevent.
    QpSolution seed_mutant = far; // seed_mutant.x == far.x, NOT zeroed
    const QpSolution mutant = engine.solve(qp, seed_mutant, overrides);
    ASSERT_EQ(mutant.status, QpStatus::kOptimal);
    EXPECT_NEAR(mutant.x(0), 6.0, 1e-8) << "the window silently re-centered on the unzeroed seed";
    EXPECT_NEAR(mutant.x(1), 6.0, 1e-8);

    // The two behave IDENTICALLY only because the mutant ignores the radius
    // override entirely -- the defining symptom.
    EXPECT_GT(std::abs(mutant.x(0) - correct.x(0)), 1.0);
}

// THE SOC OUTCOME BREAKDOWN. The HS battery's kappa_soc
// adjudication (docs/notes/2026-07-29-hs-battery-results.md, item 2) measured
// SOC attempted exactly twice across all 27 HS problems -- both on HS77,
// neither applied -- but could not say WHY the two attempts were not applied
// (a failed re-solve vs. a corrected point the funnel still rejected),
// because soc_steps counts attempts only. soc_applied/soc_qp_infeasible/
// soc_rejected (sqp_solver_types.h's SqpCounters) close that gap; this test pins the
// battery's own HS77 observation (2 attempts, 0 applied) through the new
// fields and checks the identity that must hold on every solve.
TEST(SqpSolverSoc, SocOutcomeCountersPartitionAttemptsOnHs77) {
    const HsProblem p = make_hs(77);
    SqpOptions opts;
    opts.common.max_iterations = 60; // matches the HS battery's border_table() entry for HS77
    SqpSolver driver(opts);
    const SqpResult sol =
        driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());

    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    EXPECT_EQ(sol.counters.soc_steps, 2) << "the battery's own pinned attempt count";
    EXPECT_EQ(sol.counters.diagnostics.soc_applied, 0) << "the battery's own pinned applied count";

    // THE IDENTITY: every attempt lands in exactly one of the three buckets.
    EXPECT_EQ(sol.counters.soc_steps, sol.counters.diagnostics.soc_applied +
                                          sol.counters.diagnostics.soc_qp_infeasible +
                                          sol.counters.diagnostics.soc_rejected);

    // AND THE FULL BREAKDOWN, not just the sum -- the WHY the battery's own
    // adjudication note said was unrecoverable. Recorded on the gtest XML so a
    // future re-run's numbers are visible without re-deriving them by hand.
    ::testing::Test::RecordProperty(
        "soc_hs77_breakdown",
        fmt::format("attempts={} applied={} qp_infeasible={} rejected={}", sol.counters.soc_steps,
                    sol.counters.diagnostics.soc_applied,
                    sol.counters.diagnostics.soc_qp_infeasible,
                    sol.counters.diagnostics.soc_rejected));
}

// =========================================================================
// SqpSolverElastic -- the elastic tier.
//
// A QP that returns kInfeasible no longer ends the solve. The SAME
// subproblem is reformulated with penalized slacks on its violated
// linearized rows and re-solved (sqp_solver.h's ELASTIC TIER note); the
// resulting step goes through the ordinary funnel judgment, and only an
// EXHAUSTED elastic tier -- rho at its ceiling with the relaxation still
// materially open and nothing to offer -- ends the solve, now through the
// funnel's own kRestore route rather than a raw QP status.
// =========================================================================

namespace {

// THE INCONSISTENT-LINEARIZATION FIXTURE (the elastic tier's test (a)), with the whole
// algebra in this comment. HS7 from the published start is NOT this
// fixture -- it converges by growing the radius (Hs7AtTheDefaultRadiusNow-
// ConvergesByGrowingIt) and never produces an inconsistent linearization at
// all -- so the pressure has to be constructed.
//
//     min  f(x) = (x0 - 2)^2 + x1^2
//     s.t. c1(x) =     x1 - x0^2 <= 0        (x1 <= x0^2)
//          c2(x) = 1 - x1 - x0^2 <= 0        (x1 >= 1 - x0^2)
//          -5 <= x <= 5,      x_start = (0, 0.5)
//
// (1) THE NLP IS FEASIBLE, and its solution is INTERIOR to both constraints.
//     Feasible set: 1 - x0^2 <= x1 <= x0^2, which is nonempty exactly when
//     x0^2 >= 1/2. EXHIBITED FEASIBLE POINT: x = (2, 0) -- c1 = 0 - 4 = -4 <= 0,
//     c2 = 1 - 0 - 4 = -3 <= 0, both STRICTLY satisfied -- and it is the
//     unconstrained minimizer of f, so it is the global solution with
//     f* = 0, lambda_i = (0, 0) and strict complementarity (no degeneracy,
//     no weakly active row).
//
// (2) THE LINEARIZATION AT x_start IS INCONSISTENT, by direct contradiction.
//     grad c1 = (-2 x0, 1) = (0, 1) and grad c2 = (-2 x0, -1) = (0, -1) at
//     x0 = 0 -- exactly ANTIPARALLEL, which is what Gordan/Farkas says is
//     needed for two linear inequalities in R^2 to conflict at all (two rows
//     with independent normals are always jointly satisfiable). With
//     c1 = 0.5 - 0 = 0.5 and c2 = 1 - 0.5 - 0 = 0.5, the subproblem's rows
//     (Ai p <= -cI) read
//              p1 <= -0.5      and     -p1 <= -0.5,   i.e.  p1 >= 0.5.
//     No p satisfies both, at ANY radius and inside ANY box.
//     FARKAS CERTIFICATE: y = (1, 1) >= 0 has y^T Ai = (0, 0) and
//     y^T bi = -1 < 0, so {p : Ai p <= bi} = {} -- the standard certificate
//     of an infeasible linear system.
//
// (3) WHAT THE ELASTIC TIER DOES WITH IT. Both rows are violated at p = 0,
//     so both get a slack: p1 - s1 <= -0.5, -p1 - s2 <= -0.5, s >= 0, and
//     ADDING the two shows s1 + s2 >= 1 IDENTICALLY -- no p in any box
//     reduces the LINEARIZED violation below 1, at any rho. That is exactly
//     why this fixture is the interesting one: the model's first-order view
//     is a dead end, and the elastic step is nevertheless the right thing to
//     take, because the TRUE constraint curvature (the x0^2 terms the
//     linearization drops) opens the feasible band as soon as x0 moves.
//     Hand-derived elastic solution at x_start with Delta = 1 (H = 2I since
//     lambda = 0, g = grad f = (-4, 1)):
//       p1: for p1 in [-0.5, 0.5] the penalty term is the CONSTANT rho*1, so
//           the objective is p1 + p1^2, minimized at p1 = -0.5 (and outside
//           that interval the (1 - rho) p1 slope points back into it), giving
//           s1 = 0, s2 = 1;
//       p0: -4 p0 + p0^2 is decreasing on [-1, 1], so p0 = 1, at the radius.
//     Step p = (1, -0.5) -> x_trial = (1, 0), where c1 = -1 and c2 = 0:
//     TRUE h drops from 1 to 0 in one step. pred_df = -(-4.5 + 1.25) = 3.25,
//     so Eq. (10) (3.25 >= 0.999 * h_old^2 = 0.999) classifies it f-TYPE and
//     Eq. (11) accepts it (actual_df = 4.25 - 1 = 3.25).
//     From (1, 0) the linearization is consistent (p = 0 satisfies both rows)
//     and the plain Newton step p = (1, 0) lands exactly on x* = (2, 0).
//
// THE CONSTRAINT SCALE IS A PARAMETER. Multiplying both cI rows
// by S changes neither the feasible set nor the solution -- it multiplies the
// multipliers by 1/S and the linearized RESIDUALS, hence the SLACKS the
// elastic tier needs, by S. That is the one axis along which the tier's own
// arithmetic has a ceiling, so the fixture carries the knob rather than a
// second near-copy of the model. See
// SqpSolverElastic.ElasticSurvivesALargeConstraintScale.
//
// REPRODUCED FROM tests/sqp/test_sqp_restoration.cpp (for
// SqpSolverElastic.EarlyExitOnADegenerateRelaxationStillCertifiesCorrectly),
// rather than shared, to keep this file's own fixture set self-contained --
// same model, same constants, byte-for-byte. min x0 + x1 s.t.
// x0^2 + x1^2 - 1 = 0, x0 + x1 - 2 = 0 (provably infeasible: the circle's
// farthest point toward the line is still short of it). At (2, 2) -- and at
// (1, 1), which a step from (1, 0) reaches -- grad cE1 = (2x0, 2x0) is
// PARALLEL to grad cE2 = (1, 1), so the linearization is inconsistent there
// and the elastic tier is the first mechanism to fire; f and cE2 are linear,
// so the whole Lagrangian Hessian is 2*lambda_e(0)*I, which is IDENTICALLY
// ZERO whenever the elastic relaxation leaves lambda_e cleared (see
// sqp_solver.h's MULTIPLIERS ARE NOT CARRIED OUT OF AN OPEN RELAXATION) --
// the degenerate-LP mechanism docs/notes/2026-07-31-schur-cap-policy.md
// section 4 derives and this task's STALL EARLY-EXIT note relies on.
constexpr double kCircleLineInfBound = 1e20;
class InfeasibleCircleLineModel : public NlpModel {
  public:
    explicit InfeasibleCircleLineModel(double s0 = 2.0, double s1 = 2.0) : s0_(s0), s1_(s1) {}

    Index n() const override { return 2; }
    Index me() const override { return 2; }
    Index mi() const override { return 0; }

    double eval_f(const Vec &x) const override { return x(0) + x(1); }
    Vec eval_grad(const Vec &) const override { return Vec::Ones(2); }
    Vec eval_ce(const Vec &x) const override {
        Vec c(2);
        c << x(0) * x(0) + x(1) * x(1) - 1.0, x(0) + x(1) - 2.0;
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double, const Vec &lambda_e, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = 2.0 * lambda_e(0);
        h.insert(1, 1) = 2.0 * lambda_e(0);
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &x) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(2, 2);
        j.insert(0, 0) = 2.0 * x(0);
        j.insert(0, 1) = 2.0 * x(1);
        j.insert(1, 0) = 1.0;
        j.insert(1, 1) = 1.0;
        j.makeCompressed();
        return j;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
    }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(2, -kCircleLineInfBound);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(2, kCircleLineInfBound);
        return u;
    }
    Vec start_point() const override {
        Vec x(2);
        x << s0_, s1_;
        return x;
    }

  private:
    double s0_, s1_;
};

class InconsistentLinearizationModel : public NlpModel {
  public:
    explicit InconsistentLinearizationModel(double scale = 1.0) : scale_(scale) {}

    Index n() const override { return 2; }
    Index me() const override { return 0; }
    Index mi() const override { return 2; }

    double eval_f(const Vec &x) const override {
        const double a = x(0) - 2.0;
        return a * a + x(1) * x(1);
    }
    Vec eval_grad(const Vec &x) const override {
        Vec g(2);
        g << 2.0 * (x(0) - 2.0), 2.0 * x(1);
        return g;
    }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &x) const override {
        Vec c(2);
        c << scale_ * (x(1) - x(0) * x(0)), scale_ * (1.0 - x(1) - x(0) * x(0));
        return c;
    }
    // grad^2 f = diag(2, 2); grad^2 c1 = grad^2 c2 = S * diag(-2, 0).
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &, const Vec &li) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = 2.0 * obj_scale - 2.0 * scale_ * (li(0) + li(1));
        h.insert(1, 1) = 2.0 * obj_scale;
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &x) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(2, 2);
        j.insert(0, 0) = -2.0 * scale_ * x(0);
        j.insert(0, 1) = scale_;
        j.insert(1, 0) = -2.0 * scale_ * x(0);
        j.insert(1, 1) = -scale_;
        j.makeCompressed();
        return j;
    }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(2, -5.0);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(2, 5.0);
        return u;
    }
    Vec start_point() const override {
        Vec x(2);
        x << 0.0, 0.5;
        return x;
    }

  private:
    double scale_;
};

} // namespace

// THE CONSTRUCTION ITSELF, unit-tested away from any engine and any NLP --
// the same reason qp_failure_is_retryable and build_soc_subproblem are free
// functions. Every number below is hand-derived from the QP in the comment.
//
//   n = 2, me = 2, mi = 2, H = diag(2, 4), g = (1, -1),
//   Ae = [[1 0], [0 1]], be = (3, -2);  Ai = [[1 0], [0 1]], bi = (-0.5, 2);
//   box [-1, 1]^2, radius 0.5.
//
// At p_ref = clamp(0, lower, upper) = 0:
//   equality row 0: residual be - Ae*0 = +3  -> RELAXED, coefficient sign +1
//   equality row 1: residual be - Ae*0 = -2  -> RELAXED, coefficient sign -1
//   inequality row 0: residual Ai*0 - bi = +0.5 > 0  -> RELAXED (violated)
//   inequality row 1: residual Ai*0 - bi = -2 <= 0   -> NOT relaxed
// so ns = 3, the slack columns are 2, 3 (the equalities) and 4 (inequality
// row 0), and violation_l1 = 3 + 2 + 0.5 = 5.5 -- which is exactly the
// VIOLATION vector of the FEASIBLE-BY-CONSTRUCTION point.
//
// THE COLUMNS ARE RESIDUAL-SCALED: sigma_j = max(1, |r_j|) =
// (3, 2, 1) here, the coefficient is +/-sigma_j rather than +/-1, the penalty
// entry is rho*sigma_j, and the slack VARIABLE is the row's violation in
// units of sigma_j -- so the witness sits at s = (1, 1, 0.5) and its
// violations are (3, 2, 0.5) again. sigma_j = max(1, .) never scales a column
// UP: a residual below 1 would shrink the column entry and inflate the
// variable, trading the ceiling this fixes for the opposite conditioning
// problem. See SqpSolverElastic.ElasticSurvivesALargeConstraintScale for the
// ceiling itself.
//
// THE TWO EQUALITY ROWS CARRY OPPOSITE-SIGNED RESIDUALS ON PURPOSE. A signed
// slack has to point at the side the row is ALREADY violated on, and with a
// single positive-residual row (which is all the driver-level fixtures in
// this file happen to produce) a hard-coded coefficient sign is
// observationally identical to sign(residual). Row 1 is what makes the sign
// load-bearing.
TEST(SqpSolverElastic, ElasticConstructionRelaxesOnlyViolatedRows) {
    QpProblem qp;
    qp.H = SpMatRM(2, 2);
    qp.H.insert(0, 0) = 2.0;
    qp.H.insert(1, 1) = 4.0;
    qp.H.makeCompressed();
    qp.g = Vec(2);
    qp.g << 1.0, -1.0;
    qp.Ae = Eigen::SparseMatrix<double, Eigen::RowMajor>(2, 2);
    qp.Ae.insert(0, 0) = 1.0;
    qp.Ae.insert(1, 1) = 1.0;
    qp.Ae.makeCompressed();
    qp.be = Vec(2);
    qp.be << 3.0, -2.0;
    qp.Ai = Eigen::SparseMatrix<double, Eigen::RowMajor>(2, 2);
    qp.Ai.insert(0, 0) = 1.0;
    qp.Ai.insert(1, 1) = 1.0;
    qp.Ai.makeCompressed();
    qp.bi = Vec(2);
    qp.bi << -0.5, 2.0;
    qp.lower = Vec::Constant(2, -1.0);
    qp.upper = Vec::Constant(2, 1.0);

    ElasticQp e = build_elastic_subproblem(qp, /*tr_radius=*/0.5, /*rho=*/1e2, 1e-9);

    EXPECT_EQ(e.n_orig, 2);
    EXPECT_EQ(e.ns, 3);
    EXPECT_EQ(e.qp.n(), 5);
    EXPECT_EQ(e.qp.me(), 2) << "slacks add COLUMNS, never rows";
    EXPECT_EQ(e.qp.mi(), 2);
    EXPECT_EQ(e.eq_slack[0], 2);
    EXPECT_EQ(e.eq_slack[1], 3);
    EXPECT_EQ(e.ineq_slack[0], 4);
    EXPECT_EQ(e.ineq_slack[1], kNoSlack) << "row 1 is satisfied at p_ref and must stay hard";
    EXPECT_DOUBLE_EQ(e.violation_l1, 5.5);
    ASSERT_EQ(e.slack_scale.size(), 3);
    EXPECT_DOUBLE_EQ(e.slack_scale(0), 3.0);
    EXPECT_DOUBLE_EQ(e.slack_scale(1), 2.0);
    EXPECT_DOUBLE_EQ(e.slack_scale(2), 1.0) << "max(1, 0.5): columns are never scaled UP";

    // The augmented problem must pass the engine's own validator, INCLUDING
    // its upper-triangle rule: the slack block contributes no H entry at all
    // (the penalty is purely linear), so H is the original's entries in a
    // 5x5 frame and no lower-triangle entry can appear.
    EXPECT_NO_THROW(e.qp.validate());
    EXPECT_EQ(e.qp.H.rows(), 5);
    EXPECT_EQ(e.qp.H.cols(), 5);
    EXPECT_EQ(e.qp.H.nonZeros(), 2);
    const Eigen::MatrixXd Hd = Eigen::MatrixXd(e.qp.H);
    EXPECT_DOUBLE_EQ(Hd(0, 0), 2.0);
    EXPECT_DOUBLE_EQ(Hd(1, 1), 4.0);
    for (Index i = 2; i < 5; ++i) {
        for (Index j = 0; j < 5; ++j) {
            EXPECT_DOUBLE_EQ(Hd(i, j), 0.0) << "slack row " << i << ", col " << j;
            EXPECT_DOUBLE_EQ(Hd(j, i), 0.0) << "slack col " << i << ", row " << j;
        }
    }

    // g: the original gradient, then rho*sigma_j per slack -- which is what
    // makes the objective term rho * (the ACTUAL violation) at any scale.
    EXPECT_DOUBLE_EQ(e.qp.g(0), 1.0);
    EXPECT_DOUBLE_EQ(e.qp.g(1), -1.0);
    EXPECT_DOUBLE_EQ(e.qp.g(2), 1e2 * 3.0);
    EXPECT_DOUBLE_EQ(e.qp.g(3), 1e2 * 2.0);
    EXPECT_DOUBLE_EQ(e.qp.g(4), 1e2 * 1.0);
    set_elastic_penalty(e, 1e3);
    EXPECT_DOUBLE_EQ(e.qp.g(0), 1.0) << "escalation must touch the SLACK block only";
    EXPECT_DOUBLE_EQ(e.qp.g(1), -1.0);
    EXPECT_DOUBLE_EQ(e.qp.g(2), 1e3 * 3.0);
    EXPECT_DOUBLE_EQ(e.qp.g(3), 1e3 * 2.0);
    EXPECT_DOUBLE_EQ(e.qp.g(4), 1e3 * 1.0);

    // Coefficients: +sign(residual)*sigma on an equality's slack (so that
    // s = |r|/sigma absorbs the violation at p = 0), -sigma on an
    // inequality's.
    const Eigen::MatrixXd Ae_d = Eigen::MatrixXd(e.qp.Ae);
    EXPECT_DOUBLE_EQ(Ae_d(0, 0), 1.0);
    EXPECT_DOUBLE_EQ(Ae_d(0, 2), 3.0) << "residual +3: the slack must ADD, scaled by sigma";
    EXPECT_DOUBLE_EQ(Ae_d(0, 3), 0.0);
    EXPECT_DOUBLE_EQ(Ae_d(0, 4), 0.0);
    EXPECT_DOUBLE_EQ(Ae_d(1, 1), 1.0);
    EXPECT_DOUBLE_EQ(Ae_d(1, 3), -2.0) << "residual -2: the slack must SUBTRACT";
    EXPECT_DOUBLE_EQ(Ae_d(1, 2), 0.0);
    const Eigen::MatrixXd Ai_d = Eigen::MatrixXd(e.qp.Ai);
    EXPECT_DOUBLE_EQ(Ai_d(0, 0), 1.0);
    EXPECT_DOUBLE_EQ(Ai_d(0, 4), -1.0);
    EXPECT_DOUBLE_EQ(Ai_d(0, 2), 0.0);
    EXPECT_DOUBLE_EQ(Ai_d(1, 1), 1.0);
    EXPECT_DOUBLE_EQ(Ai_d(1, 2), 0.0) << "an unrelaxed row gets NO slack column";
    EXPECT_DOUBLE_EQ(Ai_d(1, 3), 0.0);
    EXPECT_DOUBLE_EQ(Ai_d(1, 4), 0.0);

    // The box: the trust-region window folded onto the ORIGINAL variables
    // (max(-1, 0 - 0.5) .. min(1, 0 + 0.5)) -- which is the whole reason the
    // radius is folded in by hand instead of passed as
    // QpSolveOverrides::trust_region_radius (which would cap the slacks at Delta too, see
    // sqp_solver.h's ELASTIC TIER note) -- and [0, violation_l1/sigma_j] on
    // the slacks, i.e. an ACTUAL violation of at most violation_l1 each.
    EXPECT_DOUBLE_EQ(e.qp.lower(0), -0.5);
    EXPECT_DOUBLE_EQ(e.qp.upper(0), 0.5);
    EXPECT_DOUBLE_EQ(e.qp.lower(1), -0.5);
    EXPECT_DOUBLE_EQ(e.qp.upper(1), 0.5);
    for (Index k = 2; k < 5; ++k) {
        EXPECT_DOUBLE_EQ(e.qp.lower(k), 0.0);
        EXPECT_DOUBLE_EQ(e.qp.upper(k), 5.5 / e.slack_scale(k - 2));
    }

    // FEASIBLE BY CONSTRUCTION, exhibited: (p, s) = (0, (1, 1, 0.5)) -- the
    // witness in the SCALED variables, whose violations are (3, 2, 0.5) --
    // satisfies every augmented row exactly. This is the property the whole
    // tier rests on: it is why a FALSE kInfeasible (Phase 2's ride-landing
    // class) is retried successfully rather than aborting.
    Vec witness(5);
    witness << 0.0, 0.0, 1.0, 1.0, 0.5;
    EXPECT_DOUBLE_EQ((e.qp.Ae * witness - e.qp.be).lpNorm<Eigen::Infinity>(), 0.0);
    EXPECT_LE((e.qp.Ai * witness - e.qp.bi).maxCoeff(), 0.0);
    for (Index i = 0; i < 5; ++i) {
        EXPECT_GE(witness(i), e.qp.lower(i));
        EXPECT_LE(witness(i), e.qp.upper(i));
    }
    EXPECT_LE(witness.tail(3).maxCoeff(), 1.0)
        << "the scaled witness is O(1) at ANY constraint scale -- the whole "
           "point of the residual scaling";
    EXPECT_DOUBLE_EQ(e.slack_violations(witness).lpNorm<1>(), e.violation_l1)
        << "violation_l1 IS the witness's slack vector, which is what the "
           "driver's usability test compares an elastic solution against";
}

// TEST (d), THE FALSE-kInfeasible CARRY-FORWARD, made executable at the level where the
// class is reachable. The rare FALSE kInfeasible from the QP engine (the
// ride-landing class Phase 2's ledger promised a second detection layer for)
// lands in this tier, and the tier's answer is a second solve of a problem
// that is FEASIBLE BY CONSTRUCTION -- so the retry cannot repeat the false
// verdict. What has to be shown is the second half: that the retry does not
// merely succeed but recovers the ORIGINAL subproblem's own solution.
//
// It does, by the EXACT-PENALTY property, and the fixture pins both sides of
// the threshold. QP: min 1/2 |p|^2 s.t. p0 + p1 = 1, -5 <= p <= 5.
//   Solution p* = (0.5, 0.5), lambda_e* = -0.5 (from p* + lambda_e*(1,1) = 0).
//   The equality's residual at p = 0 is +1, so it IS relaxed and the test is
//   not vacuous.
//   rho = 0.1 < |lambda_e*|: the relaxation is CHEAPER than the constraint,
//     and the elastic solution slides. With t = p0 + p1 = 1 - s, the objective
//     is t^2/4 + 0.1(1 - t), minimized at t = 0.2: p = (0.1, 0.1), s = 0.8.
//   rho = 100 > |lambda_e*|: paying the penalty is strictly worse than
//     satisfying the row, so s = 0 and p = p* EXACTLY.
// That threshold IS the rho escalation's justification: the ladder from 1e2
// to 1e8 is a search for a rho above the subproblem's own multipliers.
TEST(SqpSolverElastic, ElasticReformulationRecoversAFeasibleQpsSolution) {
    QpProblem qp;
    qp.H = SpMatRM(2, 2);
    qp.H.insert(0, 0) = 1.0;
    qp.H.insert(1, 1) = 1.0;
    qp.H.makeCompressed();
    qp.g = Vec::Zero(2);
    qp.Ae = Eigen::SparseMatrix<double, Eigen::RowMajor>(1, 2);
    qp.Ae.insert(0, 0) = 1.0;
    qp.Ae.insert(0, 1) = 1.0;
    qp.Ae.makeCompressed();
    qp.be = Vec(1);
    qp.be << 1.0;
    qp.Ai = Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
    qp.bi = Vec(0);
    qp.lower = Vec::Constant(2, -5.0);
    qp.upper = Vec::Constant(2, 5.0);

    for (const auto algebra :
         {QpWorkingSetAlgebra::kSchurBorder, QpWorkingSetAlgebra::kRefactorize}) {
        SCOPED_TRACE(algebra == QpWorkingSetAlgebra::kSchurBorder ? "border" : "refactorize");
        QpOptions qopts;
        qopts.working_set_algebra = algebra;
        QpEngine engine(qopts, 0, hven::linear::DensePolicy::kNever,
                        hven::detail::QpExperimental{});

        // What the ORIGINAL subproblem would have returned had it not lied.
        const QpSolution truth = engine.solve(qp);
        ASSERT_EQ(truth.status, QpStatus::kOptimal);
        ASSERT_NEAR(truth.x(0), 0.5, 1e-9);
        ASSERT_NEAR(truth.x(1), 0.5, 1e-9);

        ElasticQp e = build_elastic_subproblem(qp, std::numeric_limits<double>::infinity(),
                                               /*rho=*/0.1, 1e-9);
        ASSERT_EQ(e.ns, 1);
        const QpSolution cheap = engine.solve(e.qp);
        ASSERT_EQ(cheap.status, QpStatus::kOptimal);
        EXPECT_NEAR(cheap.x(0), 0.1, 1e-7);
        EXPECT_NEAR(cheap.x(1), 0.1, 1e-7);
        EXPECT_NEAR(cheap.x(2), 0.8, 1e-7) << "below the multiplier, the penalty is worth paying";

        set_elastic_penalty(e, 1e2);
        const QpSolution dear = engine.solve(e.qp);
        ASSERT_EQ(dear.status, QpStatus::kOptimal);
        EXPECT_NEAR(dear.x(2), 0.0, 1e-9) << "above the multiplier, the relaxation closes";
        EXPECT_NEAR(dear.x(0), truth.x(0), 1e-8);
        EXPECT_NEAR(dear.x(1), truth.x(1), 1e-8);

        // And the projection hands the driver back exactly the original
        // subproblem's own answer, in the original variables.
        const QpSolution proj = elastic_project(e, qp, dear, /*carry_multipliers=*/true);
        EXPECT_EQ(proj.x.size(), 2);
        EXPECT_EQ(static_cast<Index>(proj.bound_state.size()), 2);
        EXPECT_EQ(static_cast<Index>(proj.tr_active.size()), 2);
        EXPECT_NEAR(proj.x(0), 0.5, 1e-8);
        EXPECT_NEAR(proj.lambda_e(0), truth.lambda_e(0), 1e-7);
    }
}

// TEST (a). The constructed fixture above, end to end, at the DEFAULT radius.
//
// HAND-DERIVED TRAJECTORY (all three rows; see the fixture comment for the
// algebra):
//   trial 0, Delta = 1, x = (0, 0.5): the QP is INFEASIBLE (Farkas y = (1,1)).
//     Elastic: both rows relaxed, s1 + s2 >= 1 identically, so every rho in
//     the ladder leaves the relaxation open and all 6 escalations are spent.
//     The step p = (1, -0.5) is taken anyway -- it is what the tier is FOR --
//     and lands on x = (1, 0), where the TRUE violation is 0.
//   trial 1, x = (1, 0): the linearization is now consistent; the plain
//     Newton step p = (1, 0) lands on x* = (2, 0).
//   trial 2: KKT residual 0, kOptimal, no subproblem solved.
TEST(SqpSolverElastic, InconsistentLinearizationRecovers) {
    for (const auto algebra :
         {QpWorkingSetAlgebra::kSchurBorder, QpWorkingSetAlgebra::kRefactorize}) {
        SCOPED_TRACE(algebra == QpWorkingSetAlgebra::kSchurBorder ? "border" : "refactorize");
        InconsistentLinearizationModel model;
        SqpOptions opts = with_sqp_walk(); // trust_region_initial = 1.0
        opts.qp.working_set_algebra = algebra;
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
        record_history(sol, "inconsistent_linearization");

        EXPECT_EQ(sol.status, SolveStatus::kOptimal);
        EXPECT_NEAR(sol.x(0), 2.0, 1e-9);
        EXPECT_NEAR(sol.x(1), 0.0, 1e-9);
        EXPECT_NEAR(sol.f, 0.0, 1e-12);

        // THE PIN THE BRIEF ASKS FOR: this solve went through the elastic
        // tier. Without it, trial 0's kInfeasible ends the solve (that is
        // exactly the shrink-retry's behaviour) and none of the above is reached.
        EXPECT_GE(sol.counters.elastic_activations, 1);
        EXPECT_EQ(sol.counters.elastic_activations, 1);
        EXPECT_EQ(sol.counters.diagnostics.elastic_escalations, 6)
            << "1e2 -> 1e8 is six x10 steps, and this fixture's relaxation "
               "never closes, so the whole ladder is spent";
        EXPECT_EQ(sol.counters.major_iters, 2);
        EXPECT_EQ(sol.counters.steps_accepted, 2);
        EXPECT_EQ(sol.counters.rejected_steps, 0);

        ASSERT_EQ(sol.history.size(), 3u);
        EXPECT_TRUE(sol.history[1].sqp->elastic.value_or(false));
        EXPECT_EQ(sol.history[1].sqp->qp_status.value_or(hven::QpStatus::kOptimal),
                  QpStatus::kOptimal)
            << "the row's qp_status is the FINAL ELASTIC solve's, not the "
               "kInfeasible that triggered the tier";
        EXPECT_EQ(sol.history[1].sqp->verdict.value_or(hven::StepVerdict::kReject),
                  StepVerdict::kAcceptObjectiveStep);
        EXPECT_DOUBLE_EQ(sol.history[1].step_norm.value_or(0.0), 1.0)
            << "|(1, -0.5)|inf, the original block only";
        EXPECT_DOUBLE_EQ(sol.history[0].sqp->violation_l1, 1.0);

        // THE RADIUS BIT IS RE-DERIVED, not lost. The elastic solve gets the
        // window as REAL bounds, so the engine reports tr_active all-false and
        // elastic_project has to reconstruct it (sqp_solver.h). p0 = 1 sits on
        // the TR-truncated bound min(5, 0 + 1) = 1, strictly inside the real
        // bound 5, so this row's radius WAS binding -- and because the step is
        // also strong (actual/pred = 3.25/3.25 = 1 >= 0.75), the growth rule
        // fires and the next trial is solved at 2. Both halves would silently
        // disappear if tr_active came back all-false.
        EXPECT_TRUE(sol.history[1].sqp->trust_region_binding.value_or(false));
        EXPECT_DOUBLE_EQ(sol.history[0].sqp->trust_radius, 1.0);
        EXPECT_DOUBLE_EQ(sol.history[1].sqp->trust_radius, 2.0);

        // COST ACCOUNTING, the SOC convention ported: the ROW carries the
        // FINAL elastic solve's counts, while the AGGREGATE carries every
        // solve this trial paid for -- the kInfeasible original plus all seven
        // rungs of the ladder. Observed: 3 minor iterations on row 0 against
        // 29 for the whole solve.
        Index row_minors = 0;
        for (const IterationRecord &h : sol.history) {
            row_minors += h.sqp->qp_minor_iterations.value_or(0);
        }
        EXPECT_EQ(sol.history[1].sqp->qp_minor_iterations.value_or(0), 2);
        EXPECT_GT(sol.counters.qp_minor_iters, row_minors)
            << "the escalation re-solves' cost is folded into the aggregate only";

        // THE LADDER KEEPS THE HOT START. Only
        // g's slack block changes between rungs, so walk_engine.h's HOT-START
        // REUSE conditions (a)/(c) (H/Ae/Ai values and structure) and (d)
        // (the effective regularization pair) hold across the whole ladder by
        // construction; condition (b) -- the seed working set equals the
        // IMMEDIATELY PRECEDING solve's exit working set -- is the one the
        // driver has to earn, and it does so by CHAINING the seed rung to
        // rung. Re-seeding every rung from the original kInfeasible solve
        // instead fails (b) from rung 2 on and pays a K0 rebuild each time.
        // MEASURED on this fixture in border mode: 9 factorizations before
        // the chain, 3 after -- i.e. the ladder's own share went 7 -> 1 (the
        // remaining 2 are the original solve's and trial 1's). The reuse is
        // NOT asserted unconditionally, per that header's warning that its
        // conditions are necessary and not sufficient; this is the observed
        // count with the mechanism spelled out.
        if (algebra == QpWorkingSetAlgebra::kSchurBorder) {
            EXPECT_EQ(sol.counters.factorizations, 3)
                << "the seven-rung rho ladder must not rebuild K0 per rung";
        }
        ::testing::Test::RecordProperty(
            "inconsistent_lin_factorizations",
            fmt::format("{}:{}",
                        algebra == QpWorkingSetAlgebra::kSchurBorder ? "border" : "refactorize",
                        sol.counters.factorizations));
        EXPECT_FALSE(sol.history[2].sqp->elastic.value_or(false));
        // RE-DERIVED (a declared ROUNDING pin move): the border
        // arm lands at 2.2204460492503131e-16 -- one ulp of 1 -- instead of exactly
        // 0. The claim is that the elastic step lands ON the feasible set, and at one
        // ulp it does; an exact-zero pin on a computed l1 violation is a pin on the
        // order the sum happens to be accumulated in.
        EXPECT_LE(sol.history[1].sqp->violation_l1, 4.0 * std::numeric_limits<double>::epsilon())
            << "the elastic step landed on the feasible set";
        EXPECT_FALSE(sol.history[0].sqp->qp_solved.has_value())
            << "12b-2: the first record is stepless";

        // The returned quadruple is a genuine KKT certificate of the NLP.
        const NlpKktResidual r = self_check_kkt(model, sol, opts.common.feasibility_tol);
        EXPECT_LT(r.stationarity, 1e-8);
        EXPECT_LT(r.primal, 1e-9);
        EXPECT_LT(r.dual_sign, 1e-12);
        EXPECT_LT(r.complementarity, 1e-9);
    }
}

// THE TIER'S ONE
// ARITHMETIC CEILING, and the COLUMN SCALING that keeps it above every scale
// the engine itself can serve.
//
// THE FAILURE MODE. walk_engine.h's is_runaway guard reports kNumericalError
// when a FREE variable exceeds detail::unbounded_artifact_scale (0.1 /
// primal_delta = 1e7 at the defaults) toward a bound that could not have
// restrained it -- "the answer is the regularization talking rather than an
// optimum". A raw slack is exactly such a variable: its natural size is the
// linearized VIOLATION, which scales with the constraint scale and has no
// relation to the regularization. With the +inf slack bounds this task first
// shipped, a subproblem whose violation exceeds ~1e7 therefore came back
// kNumericalError from the ELASTIC solve -- so the tier reported "exhausted"
// on a problem it had not even been allowed to try.
//
// MEASURED, on this fixture's own NLP with the two cI rows multiplied by S
// (which changes neither the feasible set nor the solution x* = (2, 0)):
//
//     S      before this fix                       after
//     1e6    kOptimal, 1 activation, 6 escalations  same
//     1e7    kOptimal, 1 activation, 6 escalations  same
//     1e8    kInfeasible, 1 activation, 0 escal.,   kOptimal, 1 activation,
//            elastic solve = kNumericalError        6 escalations
//     1e9    kInfeasible, as above                  kOptimal, as above
//
// THE FIX IS THE RESIDUAL SCALING of the slack columns (sqp_solver.h's
// FINITE, SCALED SLACKS note, and the THE COLUMNS ARE RESIDUAL-SCALED
// paragraph on the construction test above): the column and its penalty entry
// are multiplied by sigma_j = max(1, |r_j|), so the slack VARIABLE is the
// row's violation in units of sigma_j and the witness sits at s_j <= 1 at ANY
// constraint scale, while rho*sigma_j*s_j is still rho times the actual
// violation -- the exact-penalty threshold is unmoved.
//
// AND THE REASON IT WORKS IS CONDITIONING, which is worth stating because it
// says when this class recurs. On this fixture the two rows satisfy
// s1 + s2 = S identically, and on that face the penalty term is the constant
// rho*S, so the objective reduces to p1 + p1^2 and the optimum is the ENDPOINT
// p1 = -0.5, s = (0, S), at every scale. The unscaled row is (S, -1): its
// magnitudes differ by S, while the objective differential that decides where
// on the face to stop is O(1) (exactly 0.25). Past S ~ 1e3 that tie-break is
// lost in the linear solve and the returned point DRIFTS continuously off the
// endpoint toward the face's midpoint -- (1250, 8750) at 1e4, (49015, 50985)
// at 1e5, (5e7, 5e7) at 1e8 -- where the slacks are FREE and above the runaway
// limit. Scaling makes the row (S, -S/2), and the same sweep then returns the
// endpoint exactly at every S from 1e1 to 1e8.
//
// A FINITE CEILING ALONE DOES NOT FIX IT, and an earlier version of this
// comment said it did, on the strength of "the optimum is AT the bound so the
// slack is pinned". The optimum is indeed at the bound -- but the SOLVE does
// not return it at large S, which is the whole problem, so a bound-only
// construction still exits kNumericalError at S = 1e8 with both slacks free
// at 5e7 INSIDE a ceiling of 1e8. The ceiling is kept (it forbids increasing
// the total violation, and it pins a saturating slack out of the guard's
// reach) but it is not what makes this test pass.
TEST(SqpSolverElastic, ElasticSurvivesALargeConstraintScale) {
    for (const auto algebra :
         {QpWorkingSetAlgebra::kSchurBorder, QpWorkingSetAlgebra::kRefactorize}) {
        SCOPED_TRACE(algebra == QpWorkingSetAlgebra::kSchurBorder ? "border" : "refactorize");
        InconsistentLinearizationModel model(1e8);
        SqpOptions opts =
            with_sqp_walk(); // trust_region_initial = 1.0, primal_delta = 1e-8 -> runaway limit 1e7
        opts.qp.working_set_algebra = algebra;
        // The default (dense) arm since the dense default. At x0 the working rows are a
        // dependent opposite pair at scale 1e8: singular to working precision whatever the
        // scaling (equilibrated rcond 5e-17), so the detector flags it and the shift answers.
        // Those answers miss the rhs by ~100% (rho = 1.0, which the backward-error gate once
        // refused every time: kNumericalError, no elastic activation, so the dense-default
        // flip pinned this test to kNever) but their normwise backward error is ~4e-11, inside the
        // gate.
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
        record_history(sol, "scaled_1e8");

        EXPECT_EQ(sol.status, SolveStatus::kOptimal)
            << "the elastic solve must not be mistaken for an unbounded artifact";
        EXPECT_NEAR(sol.x(0), 2.0, 1e-7);
        EXPECT_NEAR(sol.x(1), 0.0, 1e-7);
        EXPECT_GE(sol.counters.elastic_activations, 1);
        ASSERT_GE(sol.history.size(), 2u);
        EXPECT_TRUE(sol.history[1].sqp->elastic.value_or(false));
        EXPECT_EQ(sol.history[1].sqp->qp_status.value_or(hven::QpStatus::kOptimal),
                  QpStatus::kOptimal)
            << "before the finite slack bound this read kNumericalError";
        // The ladder was actually walked, which is what says the elastic solve
        // produced a usable answer at every rung rather than dying on rung 1.
        EXPECT_EQ(sol.counters.diagnostics.elastic_escalations, 6);
    }
}

// TEST (b). The tier must be INERT on every problem that does not need it --
// it is reached from a kInfeasible subproblem and from nothing else, so a
// clean solve must not pay a single elastic solve. Loops the Task-4 fixture
// set at the options each of those tests ships with.
TEST(SqpSolverElastic, ElasticIsIdleOnCleanProblems) {
    struct Case {
        int number;
        SqpOptions opts;
    };
    std::vector<Case> cases;
    {
        SqpOptions o;
        o.common.max_iterations = 60;
        cases.push_back({1, o});
        cases.push_back({3, o});
    }
    {
        SqpOptions o;
        cases.push_back({5, o});
        cases.push_back({6, o});
        cases.push_back({76, o});
    }
    {
        SqpOptions o;
        o.trust_region_initial = 10.0;
        o.common.optimality_tol = 1e-8;
        o.common.feasibility_tol = 1e-8;
        cases.push_back({7, o});
    }

    for (const Case &c : cases) {
        SCOPED_TRACE(fmt::format("HS{}", c.number));
        const HsProblem p = make_hs(c.number);
        SqpSolver driver(with_sqp_walk(c.opts));
        const SqpResult sol =
            driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
        EXPECT_EQ(sol.status, SolveStatus::kOptimal);
        EXPECT_EQ(sol.counters.elastic_activations, 0);
        EXPECT_EQ(sol.counters.diagnostics.elastic_escalations, 0);
        EXPECT_EQ(
            std::count_if(sol.history.begin(), sol.history.end(),
                          [](const IterationRecord &h) { return h.sqp->elastic.value_or(false); }),
            0);
    }
}

// TEST (c). A GENUINELY inconsistent NLP -- InconsistentBoundedModel, whose
// linearization is infeasible at every radius AND whose NLP is infeasible
// too (x0 = 5 is outside its own box) -- so no amount of elasticity can
// close it. What the tier must do is spend its bounded budget and then
// SIGNAL, rather than either giving up at once or looping forever.
//
// HAND-DERIVED (f = 1/2|x|^2, cE = x0 - 5, box [0,1]^2, x_start = (0.5, 0.5),
// Delta = 1; g = x and H = I on every major):
//   trial 0: box p in [-0.5, 0.5]^2, the row needs p0 = 4.5 -> kInfeasible.
//     Elastic (one signed slack, sigma = +1): p0 + s = 4.5. The objective in
//     p0 is (0.5 - rho) p0 + p0^2/2, so p0 runs to its upper bound 0.5 for
//     every rho >= 1: p = (0.5, -0.5), s = 4.0. Nonzero at rho_max -> all 6
//     escalations spent -- but the LINEARIZED violation DID fall, 4.5 -> 4.0,
//     so the tier has something to offer and the step is judged: h 4.5 -> 4.0
//     inside a funnel of width 100, h-type, ACCEPTED.
//   trial 1, x = (1, 0): the box is now p in [-1, 0] x [0, 1] and the row
//     needs p0 = 4 -> kInfeasible again. Elastic: p0 is pinned at its upper
//     bound 0 by the box, so p = 0 and s = 4.0 = the violation at p = 0.
//     NOTHING was gained: the relaxation is still open at rho_max, no step
//     reduces the linearized violation, and the model promises no objective
//     decrease either (pred_df = 0). That is the elastic tier EXHAUSTED --
//     the authoritative Algorithm-5 trigger -- and it exits through the
//     kRestore interim route.
TEST(SqpSolverElastic, RhoEscalationIsBoundedAndSignals) {
    for (const auto algebra :
         {QpWorkingSetAlgebra::kSchurBorder, QpWorkingSetAlgebra::kRefactorize}) {
        SCOPED_TRACE(algebra == QpWorkingSetAlgebra::kSchurBorder ? "border" : "refactorize");
        InconsistentBoundedModel model;
        SqpOptions opts = with_sqp_walk(); // trust_region_initial = 1.0
        opts.qp.working_set_algebra = algebra;
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
        record_history(sol, "rho_escalation");

        EXPECT_EQ(sol.status, SolveStatus::kInfeasible);
        EXPECT_EQ(sol.counters.elastic_activations, 2);
        EXPECT_EQ(sol.counters.diagnostics.elastic_escalations, 12)
            << "6 per activation, the whole ladder";
        EXPECT_EQ(sol.counters.major_iters, 2);
        EXPECT_EQ(sol.counters.steps_accepted, 1);

        ASSERT_EQ(sol.history.size(),
                  3u); // 12b-2: + the terminal record (the exhausted ladder that ended it)
        EXPECT_TRUE(sol.history[1].sqp->elastic.value_or(false));
        EXPECT_EQ(sol.history[1].sqp->verdict.value_or(hven::StepVerdict::kReject),
                  StepVerdict::kAcceptFeasibilityStep);
        EXPECT_DOUBLE_EQ(sol.history[0].sqp->violation_l1, 4.5);
        EXPECT_DOUBLE_EQ(sol.history[1].sqp->violation_l1, 4.0) << "the elastic step reduced h";

        // The terminating row: the elastic tier's own exhaustion signal,
        // routed through the SAME interim path the trust-region loop established for the
        // funnel's kRestore. The restoration phase consumes exactly this.
        const IterationRecord &last = sol.history.back();
        EXPECT_TRUE(last.sqp->qp_solved.value_or(false));
        EXPECT_TRUE(last.sqp->elastic.value_or(false));
        EXPECT_EQ(last.sqp->verdict.value_or(hven::StepVerdict::kReject), StepVerdict::kRestore);
        // The signal is now SERVICED rather than exited on. The tier's
        // own behaviour above is unchanged (same activations, same escalations,
        // same two rows); what follows the signal is the restoration phase,
        // which certifies this NLP infeasible at x = (1, 0) --
        // SqpSolverRestoration.ExhaustedElasticTierEntersRestoration is that
        // half of the claim, including the subgradient certificate.
        EXPECT_GE(sol.counters.restoration_iters, 1) << "the signal must now be serviced";
    }
}

// =========================================================================
// SqpOptions::elastic_ladder_early_exit, an OPT-IN lever
// (default false -- every test above runs unmodified and still spends the
// full six-rung ladder). See sqp_solver_types.h's own note on the option, and
// sqp_solver.h's ELASTIC TIER note (THE STALL EARLY-EXIT paragraph), for why
// this defaults off rather than on: it is SAFE (escalation count drops,
// certified outcome unchanged to noise) on a fixture whose relaxed slacks
// are pinned at a REAL bound for the whole rho range, and NOT SAFE in
// general -- on a fixture whose elastic relaxation's augmented objective is
// EXACTLY CONSTANT on its whole feasible set (H === 0), every rung is
// equally optimal and a LATER one can still return a DIFFERENT arbitrary
// point of that set (an O(1) tie-break lost against rho's growing scale, not
// a later rung finding real progress an earlier one missed). The two tests below pin the SAFE case;
// the third pins that the UNSAFE case still reaches a correct final answer despite its reshaped
// trajectory.
// =========================================================================

// THE SAFE CASE, PART 1: InconsistentLinearizationRecovers's own fixture
// (synced to the corrected, tolerance-based reading --
// see sqp_solver.h's STALL EARLY-EXIT note's WHAT THE EXIT ACTUALLY TESTS
// paragraph). Its hand-derivation (this file's own comment on that test)
// says the two antiparallel slack columns sit at the SAME corner "at every
// scale", but the ENGINE's returned point is not exactly there and drifts a
// little every rung (measured: |dx|inf 3.6e-13 at rho 1e2->1e3, growing to
// 3.6e-8 by rho 1e7->1e8, working set changing at rung 2). The lever is
// SAFE here not because rungs repeat exactly, but because the first
// escalation's drift already falls under kElasticStallScale's 1e-12
// tolerance and the whole ladder's accumulated drift stays four orders
// below feas_tol/kkt_tol regardless -- so turning the lever on cuts the
// escalation count with the certified outcome unchanged to that same noise
// floor, not "unchanged because nothing moved".
TEST(SqpSolverElastic, EarlyExitCutsTheLadderOnABoundPinnedFixture) {
    for (const auto algebra :
         {QpWorkingSetAlgebra::kSchurBorder, QpWorkingSetAlgebra::kRefactorize}) {
        SCOPED_TRACE(algebra == QpWorkingSetAlgebra::kSchurBorder ? "border" : "refactorize");
        InconsistentLinearizationModel model;
        SqpOptions opts = with_sqp_walk(); // trust_region_initial = 1.0
        opts.qp.working_set_algebra = algebra;
        opts.advanced.elastic_ladder_early_exit = true;
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

        // THE MUTATION-KILL PIN: 1, not the off-lever reading of 6 -- rung 2
        // (rho = 1e3) reproduces rung 1 (rho = 1e2) and the ladder stops
        // there. Deleting the early-exit check in sqp_solver.h's loop, or
        // wiring this option to be ignored, makes this read 6 and fail here.
        EXPECT_EQ(sol.counters.elastic_activations, 1);
        EXPECT_EQ(sol.counters.diagnostics.elastic_escalations, 1)
            << "rung 2 already reproduces rung 1 on this bound-pinned fixture";

        // THE CERTIFIED OUTCOME, unchanged from the lever-off reading
        // (InconsistentLinearizationRecovers, same fixture, same asserts).
        EXPECT_EQ(sol.status, SolveStatus::kOptimal);
        EXPECT_NEAR(sol.x(0), 2.0, 1e-9);
        EXPECT_NEAR(sol.x(1), 0.0, 1e-9);
        EXPECT_NEAR(sol.f, 0.0, 1e-12);
        ASSERT_EQ(sol.history.size(), 3u);
        EXPECT_EQ(sol.history[1].sqp->verdict.value_or(hven::StepVerdict::kReject),
                  StepVerdict::kAcceptObjectiveStep);
        // THE ONE THING THAT DOES MOVE (see sqp_solver_types.h's own note): an
        // informational violation_l1 reading, by ~1e-13 -- MEASURED
        // 4.0012437807490642e-13 (border) / 2.0006218903745321e-13
        // (refactorize), because kElasticStallScale accepts rung 2 as "the
        // same" as rung 1 at 1e-12 relative rather than bit-for-bit, and
        // rho = 1e8's re-solve (the lever-off ladder's last rung) happens to
        // land a few ULPs nearer the exact corner than rho = 1e3's does.
        // Four to five orders below feas_tol/kkt_tol's default 1e-6 --
        // "the elastic step landed on the feasible set" either way.
        EXPECT_NEAR(sol.history[1].sqp->violation_l1, 0.0, 1e-9);

        const NlpKktResidual r = self_check_kkt(model, sol, opts.common.feasibility_tol);
        EXPECT_LT(r.stationarity, 1e-8);
        EXPECT_LT(r.primal, 1e-9);
        EXPECT_LT(r.dual_sign, 1e-12);
        EXPECT_LT(r.complementarity, 1e-9);
    }
}

// THE SAFE CASE, PART 2: RhoEscalationIsBoundedAndSignals's fixture, whose
// own hand-derivation says p0 runs to its upper bound "for every rho >= 1"
// on BOTH activations -- again a bound-pinned corner, stable from rung 1.
TEST(SqpSolverElastic, EarlyExitCutsBothActivationsOnASecondBoundPinnedFixture) {
    for (const auto algebra :
         {QpWorkingSetAlgebra::kSchurBorder, QpWorkingSetAlgebra::kRefactorize}) {
        SCOPED_TRACE(algebra == QpWorkingSetAlgebra::kSchurBorder ? "border" : "refactorize");
        InconsistentBoundedModel model;
        SqpOptions opts = with_sqp_walk(); // trust_region_initial = 1.0
        opts.qp.working_set_algebra = algebra;
        opts.advanced.elastic_ladder_early_exit = true;
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

        EXPECT_EQ(sol.status, SolveStatus::kInfeasible);
        EXPECT_EQ(sol.counters.elastic_activations, 2);
        EXPECT_EQ(sol.counters.diagnostics.elastic_escalations, 2)
            << "1 per activation (the off-lever reading is 12, 6 per activation)";
        EXPECT_EQ(sol.counters.major_iters, 2);
        ASSERT_EQ(sol.history.size(),
                  3u); // 12b-2: + the terminal record (the exhausted ladder that ended it)
        EXPECT_EQ(sol.history[1].sqp->verdict.value_or(hven::StepVerdict::kReject),
                  StepVerdict::kAcceptFeasibilityStep);
        EXPECT_DOUBLE_EQ(sol.history[0].sqp->violation_l1, 4.5);
        EXPECT_DOUBLE_EQ(sol.history[1].sqp->violation_l1, 4.0);
        EXPECT_EQ(sol.history.back().sqp->verdict.value_or(hven::StepVerdict::kReject),
                  StepVerdict::kRestore);
        EXPECT_GE(sol.counters.restoration_iters, 1);
    }
}

// THE UNSAFE CASE, DOCUMENTED RATHER THAN HIDDEN: InfeasibleCircleLineModel
// (tests/sqp/test_sqp_restoration.cpp; reproduced here rather than shared, to
// keep this file's own TDD self-contained) has an elastic relaxation whose
// Lagrangian Hessian is IDENTICALLY ZERO (docs/notes/
// 2026-07-31-schur-cap-policy.md section 4), so its subproblem is a genuine
// LP over a FACE of alternative optima -- exactly the class
// sqp_solver.h's STALL EARLY-EXIT note says the lever is not safe for. This
// test is the evidence for that note's "still reaches a correct final
// answer" claim: turning the lever on reshapes the TRAJECTORY (fewer majors
// here, MEASURED, because the ladder's early stop hands the funnel a
// different point than the full ladder would have, which changes which
// mechanism -- the elastic tier's own signature vs. the funnel's radius
// grind -- eventually raises the restoration request) but the CERTIFIED
// outcome is the SAME infeasibility certificate either way.
TEST(SqpSolverElastic, EarlyExitOnADegenerateRelaxationStillCertifiesCorrectly) {
    InfeasibleCircleLineModel model(1.0, 0.0);
    SqpOptions opts_off;
    opts_off.trust_region_min = 1e-10;
    // The fewer-majors premise belongs to the walk without the independent working set
    // (Release reads 48 vs 44 with it on; status and certificate hold either way).
    opts_off.qp.independent_working_set = false;
    SqpOptions opts_on = opts_off;
    opts_on.advanced.elastic_ladder_early_exit = true;

    const SqpResult off =
        SqpSolver(opts_off).solve(hven::detail::problem_ref(model), (model).start_point());
    const SqpResult on =
        SqpSolver(opts_on).solve(hven::detail::problem_ref(model), (model).start_point());

    EXPECT_EQ(off.status, SolveStatus::kInfeasible);
    EXPECT_EQ(on.status, SolveStatus::kInfeasible);
    EXPECT_TRUE(hven::test_support::stationary_and_unproved(off));
    EXPECT_TRUE(hven::test_support::stationary_and_unproved(on));
    // THE SAME CERTIFICATE, to a tolerance set by opts.kkt_tol's default
    // (1e-6) -- both reach the circle's nearest point to the line,
    // independent of which mechanism (elastic exhaustion vs. the radius
    // floor) raised the restoration request. MEASURED: `on` lands on
    // sqrt(0.5) to ~1e-13 (a clean restoration-phase convergence); `off`
    // is off by ~5.3e-7 (it certifies via the radius floor at a looser
    // point) -- both correct to the driver's own tolerances, neither exact.
    EXPECT_NEAR(on.x(0), off.x(0), 1e-6);
    EXPECT_NEAR(on.x(1), off.x(1), 1e-6);
    EXPECT_NEAR(on.x(0), std::sqrt(0.5), 1e-6);
    EXPECT_NEAR(on.x(1), std::sqrt(0.5), 1e-6);

    // THE RESHAPED TRAJECTORY, MEASURED rather than merely claimed: the
    // early-exit run reaches restoration in far fewer majors, because it
    // stops trusting a rung the full ladder would still have escalated past.
    // This is the counter-example that keeps the lever off by default; see
    // this test's own banner and sqp_solver_types.h's note for the reading on
    // tests/model/support/hs_sweeps.h's HS15, which shows the same effect on an
    // unrelated published problem.
    // RE-DERIVED (a declared pin move): `<` -> `<=`, measured
    // 2 majors on BOTH arms. The lever's counter-example was that the early-exit run
    // reaches restoration in FAR fewer majors than the full ladder; the terminal polish's QP
    // answers get the full ladder there in two majors as well, so on THIS fixture the lever
    // buys nothing rather than buying a shortened trajectory. Kept as `<=` so a
    // LONGER early-exit trajectory -- which would invert the lever's whole reading --
    // still fails here, and the effect's own evidence on an unrelated published
    // problem (hs_sweeps.h's HS15, cited in this test's banner) is unmoved.
    EXPECT_LE(on.counters.major_iters, off.counters.major_iters);
    ::testing::Test::RecordProperty(
        "degenerate_relaxation_majors",
        fmt::format("early_exit=off: {} majors; early_exit=on: {} majors", off.counters.major_iters,
                    on.counters.major_iters));
}

// =========================================================================
// SqpSolverAdaptiveMu -- the KKT-residual-driven dual_mu schedule.
// See sqp_solver.h's ADAPTIVE DUAL REGULARIZATION note for the mechanism;
// these tests pin the caller-visible contract.
// =========================================================================

namespace {

// PORTED from tests/qp/test_eqp_solve.cpp's
// FixedVariableWithEqualityRefinementImprovesAccuracy (the QP-level
// refinement fixture), as an NlpModel:
//
//     min 1/2||x||^2  s.t.  a*x0 + a*x1 = 2a  (i.e. x0+x1=2, scaled by a),
//     x0 >= lo,   x1 free.
//
// It is itself a QP (H = I always, the constraint Jacobian is the constant
// row (a, a) regardless of x) -- so build_subproblem's linearization is
// EXACT, not an approximation, at every iterate: every major solves the
// SAME underlying problem the engine would if handed it directly. That is
// what makes it useful here twice over: (i) it isolates the ENGINE's own
// regularization footprint (walk_engine.h's row_tolerance note) from any
// nonlinear-model effect, and (ii) since H/Ae are BYTE-IDENTICAL on every
// major (only g and the rhs shift change, and values_hash -- walk_engine.h's
// detail::values_hash -- does not read either), a run of ACCEPTED majors
// with an unchanged (primal_delta, dual_mu) pair is eligible for cross-major
// hot-start reuse, not merely same-iterate retry reuse -- see
// MuScheduleIsQuantizedAndMonotone.
//
// The small-a row is EXACTLY test_eqp_solve.cpp's amplification mechanism:
// scaling the row by a divides the equality multiplier's magnitude by a (the
// free variable's stationarity is x1 + a*lambda_e = 0), so the engine's
// dual_mu*|lambda_e| regularization footprint on that row is amplified by
// 1/a. Test_eqp_solve.cpp used a = 0.05 (amplification 20x); this file uses
// a = 1e-3 (amplification 1000x) because the DRIVER's accuracy floor is
// measured in x, one iterative-refinement step further removed from the raw
// footprint than that file's direct solve_eqp() call -- see
// AdaptiveMuRecoversTailAccuracy for the measured numbers at both mu
// policies.
class ScaledRowModel : public NlpModel {
  public:
    ScaledRowModel(double a, double lo, Vec x0) : a_(a), lo_(lo), x0_(x0) {}
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }

    double eval_f(const Vec &x) const override { return 0.5 * x.squaredNorm(); }
    Vec eval_grad(const Vec &x) const override { return x; }
    Vec eval_ce(const Vec &x) const override {
        Vec c(1);
        c << a_ * x(0) + a_ * x(1) - 2.0 * a_;
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = obj_scale;
        h.insert(1, 1) = obj_scale;
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(1, 2);
        j.insert(0, 0) = a_;
        j.insert(0, 1) = a_;
        j.makeCompressed();
        return j;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
    }
    const Vec &lower() const override {
        lower_ = Vec::Constant(2, -kInfBound);
        lower_(0) = lo_;
        return lower_;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(2, kInfBound);
        return u;
    }
    Vec start_point() const override { return x0_; }

  private:
    double a_, lo_;
    Vec x0_;
    mutable Vec lower_;
};

// Is `mu` an exact power of ten (the schedule's quantization contract)?
// Compared via round-trip through log10/pow rather than a table, so it
// checks the ACTUAL formula rather than a copy of it.
bool is_exact_decade(double mu) {
    if (!(mu > 0.0)) {
        return false;
    }
    const double decade = std::pow(10.0, std::round(std::log10(mu)));
    return std::abs(mu - decade) <= 1e-9 * decade;
}

} // namespace

// THE BRIEF'S TEST. a = 1e-3, lo = 1.5, x0 = (0, 0): the equality-only
// optimum (1, 1) violates x0 >= 1.5, so x0 pins there and x1 = 0.5 (the
// SAME active-set shape as test_eqp_solve.cpp's fixture). x_star = (1.5,
// 0.5) exactly (unregularized).
//
// kkt_tol/feas_tol are tightened to 1e-10 (rather than left at the 1e-6
// default) so the loop keeps refining PAST the point a fixed engine-default
// mu can certify -- at the default 1e-6 both policies would converge on the
// very first major and never diverge, which is not evidence of anything.
//
// MEASURED (this machine): with the schedule disabled, dual_mu stays at the
// engine default (1e-8) forever and the solve never satisfies 1e-10 -- it
// reaches kIterationLimit with the iterate PLATEAUED (kkt_residual bit-identical,
// 4.901e-08, from major 1 onward) at a relative x error of 3.100e-05. With
// the schedule enabled, mu drops from 1e-8 (major 0, forced -- see the
// header note's FIRST MAJOR paragraph) to the quantized decade 1e-11 (major
// 1, from clamp(1 * (4.901e-8)^1.5, 1e-12, 1e-8) = 3.43e-11, rounds to
// 1e-11), and the solve certifies kOptimal with relative x error 3.162e-11
// -- more than three orders inside the brief's 1e-9 bar, and 1e6x tighter
// than the fixed-mu plateau.
TEST(SqpSolverAdaptiveMu, AdaptiveMuRecoversTailAccuracy) {
    const double a = 1e-3;
    const double lo = 1.5;
    Vec x0 = Vec::Zero(2);
    Vec x_star(2);
    x_star << lo, 2.0 - lo;

    SqpOptions opts = with_sqp_walk();
    opts.common.optimality_tol = 1e-10;
    opts.common.feasibility_tol = 1e-10;

    // --- (1) the schedule DISABLED: pins the fixed-mu ceiling -------------
    {
        ScaledRowModel model(a, lo, x0);
        SqpOptions fixed_opts = opts;
        fixed_opts.advanced.adaptive_dual_regularization = false;
        SqpSolver driver(fixed_opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), x0);

        // RE-PREMISED, AND THE CEILING IS GONE -- which is the
        // whole finding, not a fixture inconvenience. The ceiling this arm pinned was
        // the DUAL REGULARIZATION'S FOOTPRINT at the engine's fixed default mu: the
        // subproblem answers carry an O(dual_mu * |lambda|) error that the schedule
        // existed to shrink by shrinking mu. The terminal UNREGULARIZED POLISH
        // backs that footprint out of every EQP answer instead, so the FIXED-mu
        // run now reaches the optimum: kIterationLimit -> kOptimal and the relative error
        // 3.100e-05 -> 0 (exactly, `sol.x == x_star` to the last bit on this model).
        //
        // WHAT THAT COSTS THIS TEST: the CONTRAST between the two arms. Arm (2) below
        // keeps every claim that is about the schedule's own shape -- the recorded mu
        // values are exact decades, and the answer clears the brief's 1e-9 bar -- and
        // loses only "and the fixed-mu arm cannot". The schedule is not retired by
        // this: what is measured here is that it is not NEEDED on THIS fixture, and
        // its option, quantization and monotonicity are unchanged code.
        EXPECT_EQ(sol.status, SolveStatus::kOptimal)
            << "the fixed-mu ceiling is back on this fixture: the polish has stopped removing "
               "the dual regularization's footprint, and the contrast above can be reinstated";
        const double err = (sol.x - x_star).norm() / x_star.norm();
        EXPECT_LE(err, 1e-9) << "the fixed-mu arm now meets the adaptive arm's own bar";

        ASSERT_FALSE(sol.history.empty());
        for (const IterationRecord &h : sol.history) {
            if (h.sqp->qp_solved.value_or(false)) {
                EXPECT_DOUBLE_EQ(h.sqp->regularization_dual.value_or(0.0),
                                 fixed_opts.qp.dual_regularization)
                    << "disabled: dual_mu never leaves the engine default -- trial " << h.iteration;
            }
        }
    }

    // --- (2) the schedule ENABLED: recovers accuracy the brief asks for ---
    {
        ScaledRowModel model(a, lo, x0);
        SqpSolver driver(opts); // adaptive_mu defaults true
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), x0);

        ASSERT_EQ(sol.status, SolveStatus::kOptimal);
        const double err = (sol.x - x_star).norm() / x_star.norm();
        EXPECT_LT(err, 1e-9) << "the brief's own bar; observed 3.162e-11";

        // "factorizations shows decade-quantized refactorizations only":
        // every recorded mu is an exact power of ten, and the schedule
        // genuinely moved (more than one distinct value) -- neither stuck at
        // mu_max nor drifting off the decade grid.
        std::vector<double> distinct_mu;
        for (const IterationRecord &h : sol.history) {
            if (!h.sqp->qp_solved.value_or(false)) {
                continue;
            }
            EXPECT_TRUE(is_exact_decade(h.sqp->regularization_dual.value_or(0.0)))
                << "trial " << h.iteration << " mu = " << h.sqp->regularization_dual.value_or(0.0);
            if (std::find(distinct_mu.begin(), distinct_mu.end(),
                          h.sqp->regularization_dual.value_or(0.0)) == distinct_mu.end()) {
                distinct_mu.push_back(h.sqp->regularization_dual.value_or(0.0));
            }
        }
        // RE-PREMISED with arm (1) above: the schedule has nothing to shrink mu FOR any
        // more, so it stays at one decade the whole run. MEASURED: one distinct value.
        // The QUANTIZATION claim -- every recorded mu is an exact power of ten -- is
        // asserted in the loop above and is what this half is named for; the "it moved"
        // half is re-derived as its absence so a returning move fails here.
        // The count of distinct mu values is a route counter (an off-reference AVX-512 MKL
        // runner saw 2): reference-only. The decade quantization in the loop above and the accuracy
        // bar (err < 1e-9) are the portable claims; off the reference the count is recorded
        // below (RecordProperty) with a bound that every schedule value sits on the grid.
#if HVEN_TEST_ROUTE_REFERENCE
        EXPECT_EQ(distinct_mu.size(), 1u)
            << "the schedule moved mu again: the footprint it shrinks is back";
#else
        EXPECT_GE(distinct_mu.size(), 1u);
#endif
        ::testing::Test::RecordProperty("adaptive_mu_scaled_row",
                                        fmt::format("majors={} err={:.3e} distinct_mu={}",
                                                    sol.counters.major_iters, err,
                                                    distinct_mu.size()));
    }
}

// THE BRIEF'S TEST (b), reshaped around what the underlying mechanism can
// actually show. HS7 (the brief's named fixture) is a poor vehicle for the
// SECOND half of this test -- its Hessian is x-DEPENDENT (Rosenbrock-shaped
// curvature), so walk_engine.h's detail::values_hash changes on every accepted
// major regardless of mu, and cross-major hot-start reuse is structurally
// impossible there. What IS demonstrable on HS7, and is checked first below,
// is the schedule's own monotonicity and quantization.
//
// For "late-iteration reuse still fires" (the reason mu is quantized: so late
// iterations reuse), this test uses ScaledRowModel again -- its H/Ae are
// iterate-INDEPENDENT, which is exactly the shape the carry is worried
// about: WITHOUT quantization, a continuously-varying mu would force a
// refactorization on every accepted major even when nothing about the
// active set changed, because walk_engine.h's reuse key compares dual_mu by
// exact ==. Fixture: a = 1e-3, lo = 1.5, x0 = (-5, -5), trust_region_initial = 0.01 (small
// on purpose, so the trust region grows across several majors before the
// unconstrained-in-the-box solution is reached, which is what stretches the
// mu-held-constant run long enough to observe).
static void run_mu_schedule_is_quantized_and_monotone(hven::linear::DensePolicy policy) {
    // --- (1) monotonicity + quantization, on HS7 --------------------------
    {
        const HsProblem p = make_hs(7);
        Vec x0(2);
        x0 << 0.5, 1.5;
        SqpOptions opts = with_sqp_walk();
        opts.trust_region_initial = 10.0;
        opts.common.optimality_tol = 1e-8;
        opts.common.feasibility_tol = 1e-8;
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(*p.model), x0);
        ASSERT_EQ(sol.status, SolveStatus::kOptimal);

        // NON-INCREASING (which subsumes "non-increasing after the first
        // change" -- mu starts at mu_max, so it has nowhere to go but down):
        // once the KKT residual driving it has contracted (it does,
        // quadratically, per QuadraticConvergenceOnHs7's own residual
        // sequence), mu must never grow back.
        double last_mu = -1.0;
        bool changed = false;
        for (const IterationRecord &h : sol.history) {
            if (!h.sqp->qp_solved.value_or(false)) {
                continue;
            }
            EXPECT_TRUE(is_exact_decade(h.sqp->regularization_dual.value_or(0.0)))
                << "trial " << h.iteration << " mu = " << h.sqp->regularization_dual.value_or(0.0);
            if (last_mu > 0.0) {
                EXPECT_LE(h.sqp->regularization_dual.value_or(0.0), last_mu)
                    << "trial " << h.iteration;
                changed = changed || h.sqp->regularization_dual.value_or(0.0) != last_mu;
            }
            last_mu = h.sqp->regularization_dual.value_or(0.0);
        }
        EXPECT_TRUE(changed) << "the schedule must have moved at least once on HS7's own "
                                "quadratic tail (observed: 1e-8 -> 1e-10, see "
                                "QuadraticConvergenceOnHs7's residual sequence)";
    }

    // --- (2) late-iteration reuse still fires -----------------------------
    {
        const double a = 1e-3;
        const double lo = 1.5;
        Vec x0(2);
        x0 << -5.0, -5.0;
        ScaledRowModel model(a, lo, x0);
        SqpOptions opts = with_sqp_walk();
        // This block's premise was measured on the sparse arm (the default
        // before the flip); kNever explicitly. Under kAuto Debug sees a decade drop.
        opts.linear.dense_policy = policy;
        opts.trust_region_initial = 0.01;
        opts.common.optimality_tol = 1e-10;
        opts.common.feasibility_tol = 1e-10;
        opts.common.max_iterations = 40;
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), x0);
        ASSERT_EQ(sol.status, SolveStatus::kOptimal);

        // MEASURED (this machine): trials 0-9 all hold dual_mu at the
        // engine-default decade (1e-8) while the trust region grows
        // 0.01 -> 2.56 across eight ACCEPTED majors (radius growth is the
        // mechanism, exactly RadiusGrowsOnStrongSteps' fixture shape) --
        // and trials 0-7 all report qp_factorizations == 0, i.e. K0 built
        // once (trial 0) and reused outright across seven subsequent
        // DIFFERENT iterates. Trial 10 is where the residual finally
        // clears the schedule's threshold and mu quantizes down to 1e-11 --
        // a genuine (primal_delta, dual_mu)-pair change, which correctly
        // costs a refactorization (qp_factorizations == 1 there).
#if !HVEN_TEST_ROUTE_REFERENCE
        if (policy == hven::linear::DensePolicy::kAuto) {
            // The dense arm's mu/refactorization route is UNOBSERVED off the reference build.
            hven::test_support::record_off_reference_route(
                "adaptive_mu_dense", fmt::format("history_rows={}", sol.history.size()));
            return;
        }
#endif
        ASSERT_GE(sol.history.size(), 11u);
        for (const IterationRecord &h : sol.history) {
            if (h.sqp->qp_solved.value_or(false)) {
                EXPECT_TRUE(is_exact_decade(h.sqp->regularization_dual.value_or(0.0)))
                    << "trial " << h.iteration;
            }
        }

        // ASSERTED AS THE OBSERVED VALUE, NOT AS == 0 UNCONDITIONALLY, per
        // walk_engine.h's HOT-START REUSE note and this file's own precedent
        // (RadiusGrowsOnStrongSteps' comment on
        // ShrinkRadiusRetryReusesHotStart): the reuse conditions this test
        // controls are (i) H/Ae are byte-identical every major (constant by
        // construction -- see ScaledRowModel's own doc comment), (ii) the
        // effective (primal_delta, dual_mu) pair is unchanged across trials
        // 0-7 (mu stays quantized at 1e-8 the whole run), and (iii) each
        // accepted major's growing radius does not introduce a bound pin
        // that the fresh seed's working set fails to match (x1 is free
        // throughout this stretch; x0 does not reach its lower bound until
        // later). All three hold on trials 1-7, so K0 built at trial 0 is
        // reused outright.
        for (Index t = 1; t <= 7; ++t) {
            EXPECT_EQ(sol.history[static_cast<std::size_t>(t)]
                          .diagnostics.sqp->qp_factorizations.value_or(0),
                      0)
                << "trial " << t << " -- see the three-condition comment above";
        }

        // The decade CHANGE (mu: 1e-8 -> 1e-11) is a real pair change and is
        // expected to cost a refactorization -- this is the reuse key's "safe
        // direction" (refactorize more, never less) working as intended,
        // not a regression of the reuse this test just measured.
        bool saw_decade_drop = false;
        for (std::size_t t = 1; t < sol.history.size(); ++t) {
            const IterationRecord &prev = sol.history[t - 1];
            const IterationRecord &cur = sol.history[t];
            if (prev.sqp->qp_solved.value_or(false) && cur.sqp->qp_solved.value_or(false) &&
                cur.sqp->regularization_dual.value_or(0.0) !=
                    prev.sqp->regularization_dual.value_or(0.0)) {
                saw_decade_drop = true;
                EXPECT_GE(cur.diagnostics.sqp->qp_factorizations.value_or(0), 1)
                    << "a genuine mu-decade change must force a refactorization, trial " << t;
            }
        }
        // RE-PREMISED (the same finding as
        // `AdaptiveMuRecoversTailAccuracy`'s: the polish removes the footprint the
        // schedule shrinks mu to remove, so mu does not move on this fixture). The
        // conditional assertion INSIDE the loop is the real claim -- a genuine decade
        // change must force a refactorization -- and it is kept exactly as it was, so
        // it fires the moment a change happens again. What is re-derived is the
        // existential premise, as its absence.
        if (policy == hven::linear::DensePolicy::kNever) {
            EXPECT_FALSE(saw_decade_drop) << "mu moved again: the decade-change refactorization "
                                             "claim above is live once more "
                                             "and this premise can be restored";
        } else {
            // Dense arm: mu holds (no drop) on both builds. RE-PREMISED at qp-cert-contract
            // (declared; docs/notes/2026-12-qp-certificate-driver-contract.md section 3.4): Debug
            // used to see ONE decade drop, reacting to a 4.9e-8 gray row (the dual_mu footprint)
            // on major 9's QP; the terminal certificate's face re-solve now repairs that row to
            // an exact one, so the footprint the schedule reacts to is gone in Debug too, as it
            // already was in Release.
            EXPECT_FALSE(saw_decade_drop) << "mu moved on the dense arm";
        }
    }
}

TEST(SqpSolverAdaptiveMu, MuScheduleIsQuantizedAndMonotone) {
    run_mu_schedule_is_quantized_and_monotone(hven::linear::DensePolicy::kNever);
}

// DENSE-ARM TWIN of SqpSolverAdaptiveMu.MuScheduleIsQuantizedAndMonotone. The kNever test
// above is kept as it was; this one runs the same fixture on the default (kAuto, the dense arm):
// Release holds mu as the sparse arm does; Debug sees a decade drop. Exact readings are pinned on
// the reference build only (Linux/MKL, per Release/Debug); elsewhere (macOS/Accelerate: UNOBSERVED)
// the route is recorded and only contracts are asserted.
TEST(SqpSolverAdaptiveMu, MuScheduleIsQuantizedAndMonotoneDenseArm) {
    run_mu_schedule_is_quantized_and_monotone(hven::linear::DensePolicy::kAuto);
}

// THE BRIEF'S TEST (c). adaptive_mu = false must reproduce the pre-Task-10
// engine behaviour byte for byte: QpSolveOverrides::dual_regularization is never touched,
// so every row's mu is the engine's own QpOptions::dual_regularization default, and the
// counters are whatever the driver would have produced before this task
// existed (there is no other lever left for this task to have moved).
TEST(SqpSolverAdaptiveMu, ScheduleIsIdleWhenDisabled) {
    const HsProblem p = make_hs(7);
    Vec x0(2);
    x0 << 0.5, 1.5;
    SqpOptions opts;
    opts.trust_region_initial = 10.0;
    opts.common.optimality_tol = 1e-8;
    opts.common.feasibility_tol = 1e-8;
    opts.advanced.adaptive_dual_regularization = false;
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(*p.model), x0);

    // Byte-identical to QuadraticConvergenceOnHs7 (adaptive_mu defaults true
    // there but this fixture never needs mu to move at the default
    // kkt_tol/feas_tol of THAT test; here the tighter 1e-8 is what the restoration phase's
    // own HS7 test already used, so this is the same trajectory that test pins,
    // unmodified).
    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    EXPECT_LE(sol.counters.major_iters, 8); // observed: 7, same as pre-Task-10

    ASSERT_FALSE(sol.history.empty());
    std::size_t solved_rows = 0;
    for (const IterationRecord &h : sol.history) {
        if (h.sqp->qp_solved.value_or(false)) {
            ++solved_rows;
            EXPECT_EQ(h.sqp->regularization_dual.value_or(0.0), opts.qp.dual_regularization)
                << "trial " << h.iteration
                << " -- disabled means dual_mu NEVER leaves the engine "
                   "default, byte for byte";
        }
    }
    EXPECT_GT(solved_rows, 0u);
}

// --- Driver diagnostics ----------------------------------------------------------------
//
// The shared fixture below is deliberately IDENTICAL to
// SqpSolverEquality.QuadraticConvergenceOnHs7's (same start point, same
// options): that test already established it is small, clean, full-step
// Newton (no rejections, no SOC, no elastic activations, no restoration), so
// reusing it here means these three tests are about the SHAPE of the
// diagnostics -- the history contract, the printer, the ledger -- rather
// than about a new convergence claim.

namespace {
SqpResult solve_hs7_diagnostics_fixture(SqpSolver &driver) {
    const HsProblem p = make_hs(7);
    Vec x0(2);
    x0 << 0.5, 1.5;
    return driver.solve(hven::detail::problem_ref(*p.model), x0);
}

SqpOptions hs7_diagnostics_opts() {
    SqpOptions opts;
    opts.trust_region_initial = 10.0;
    opts.common.optimality_tol = 1e-8;
    opts.common.feasibility_tol = 1e-8;
    return opts;
}
} // namespace

TEST(SqpSolverDiagnostics, HistoryRecordsTheFormalizedPerMajorContract) {
    SqpSolver driver(hs7_diagnostics_opts());
    const SqpResult sol = solve_hs7_diagnostics_fixture(driver);
    ASSERT_EQ(sol.status, SolveStatus::kOptimal);

    // THE LENGTH INVARIANT (sqp_solver_types.h's SqpCounters note, now formalized by
    // this task): stopped AT an iterate, so history.size() == major_iters + 1. 12b-2: the
    // record that has no solved subproblem is the FIRST (stepless; no attempt reached it).
    EXPECT_EQ(sol.history.size(), static_cast<std::size_t>(sol.counters.major_iters) + 1u);
    ASSERT_FALSE(sol.history.empty());
    EXPECT_FALSE(sol.history.front().sqp->qp_solved.has_value());

    // Every field the brief names -- KKT residual, h (violation_l1), f, Delta
    // (tr_radius), verdict, QP counters -- is populated with a sane value on
    // every row, and every row but the first has a solved subproblem behind it (12b-2).
    for (std::size_t i = 0; i < sol.history.size(); ++i) {
        const IterationRecord &row = sol.history[i];
        EXPECT_TRUE(std::isfinite(row.f.value())) << "row " << i;
        EXPECT_TRUE(std::isfinite(std::max(row.stationarity_caller, row.feasibility_caller)))
            << "row " << i;
        EXPECT_GE(std::max(row.stationarity_caller, row.feasibility_caller), 0.0) << "row " << i;
        EXPECT_TRUE(std::isfinite(row.sqp->violation_l1)) << "row " << i;
        EXPECT_GE(row.sqp->violation_l1, 0.0) << "row " << i;
        EXPECT_GT(row.sqp->trust_radius, 0.0) << "row " << i;
        if (i > 0) {
            EXPECT_TRUE(row.sqp->qp_solved.value_or(false)) << "row " << i;
            EXPECT_GE(row.sqp->qp_minor_iterations.value_or(-1), 0) << "row " << i;
            EXPECT_GE(row.diagnostics.sqp->qp_factorizations.value_or(-1), 0) << "row " << i;
        }
    }
}

TEST(SqpSolverDiagnostics, ConsoleContainsPerIterationRowsAndFinalStatus) {
    SqpOptions opts = hs7_diagnostics_opts();
    opts.common.verbosity = Verbosity::kIterations;
    SqpSolver driver(opts);
    std::string table;
    SqpResult sol;
    {
        hven::testing::StdoutCapture capture;
        sol = solve_hs7_diagnostics_fixture(driver);
        table = capture.text();
    }
    ASSERT_EQ(sol.status, SolveStatus::kOptimal);

    // One data row per history entry: the lines that start with a row index and a tier letter.
    std::size_t data_rows = 0;
    std::istringstream lines(table);
    for (std::string line; std::getline(lines, line);) {
        if (line.size() > 7 && line[5] == ' ' &&
            std::isdigit(static_cast<unsigned char>(line[4])) &&
            std::string("IBSWERK").find(line[6]) != std::string::npos) {
            ++data_rows;
        }
    }
    EXPECT_EQ(data_rows, sol.history.size()) << table;
    EXPECT_NE(table.find(" iter t "), std::string::npos) << table;
    EXPECT_EQ(table.find("legend"), std::string::npos) << table;
    EXPECT_NE(table.find("exit        Optimal (none)"), std::string::npos) << table;
    // A plain 2-arg solve starts cold and runs unscaled.
    EXPECT_NE(table.find("start level cold"), std::string::npos) << table;
    EXPECT_NE(table.find("scaling off"), std::string::npos) << table;
}

TEST(SqpSolverDiagnostics, LedgerRecordsOneSqpSolveRecordPerDriverSolveAndQpRecordsStillWork) {
    SqpSolver driver(with_sqp_walk(hs7_diagnostics_opts()));

    Ledger ledger;
    driver.attach_ledger(&ledger, "hs7");

    const SqpResult sol1 = solve_hs7_diagnostics_fixture(driver);
    ASSERT_EQ(sol1.status, SolveStatus::kOptimal);

    // Exactly one SqpSolveRecord for this one driver solve.
    ASSERT_EQ(ledger.sqp_records().size(), 1u);
    EXPECT_EQ(ledger.sqp_records()[0].label, "hs7_0");
    EXPECT_EQ(ledger.sqp_records()[0].status, sol1.status);
    EXPECT_EQ(ledger.sqp_records()[0].counters.major_iters, sol1.counters.major_iters);
    EXPECT_EQ(ledger.sqp_records()[0].counters.qp_minor_iters, sol1.counters.qp_minor_iters);
    EXPECT_EQ(ledger.sqp_records()[0].counters.factorizations, sol1.counters.factorizations);

    // QP-LEVEL RECORDS STILL WORK when both are attached: attach_ledger
    // forwards the same Ledger to this driver's own internal QpEngine, so it
    // also holds one SolveRecord per subproblem this solve built (this
    // fixture is full-step Newton -- see the shared-fixture note above -- so
    // that is exactly major_iters records, one per accepted major, no SOC/
    // elastic re-solves to inflate the count).
    ASSERT_FALSE(ledger.records().empty());
    EXPECT_EQ(ledger.records().size(), static_cast<std::size_t>(sol1.counters.major_iters));
    for (const auto &rec : ledger.records()) {
        EXPECT_NE(rec.label.find("hs7_qp_"), std::string::npos) << rec.label;
    }

    // A second solve() call on the SAME driver instance adds a SECOND
    // SqpSolveRecord -- "one per driver solve", not one total.
    const SqpResult sol2 = solve_hs7_diagnostics_fixture(driver);
    ASSERT_EQ(sol2.status, SolveStatus::kOptimal);
    ASSERT_EQ(ledger.sqp_records().size(), 2u);
    EXPECT_EQ(ledger.sqp_records()[1].label, "hs7_1");
}

// =========================================================================
// SqpSolverEvalEconomics -- the values/derivatives split, measured.
// =========================================================================
//
// THE FIXTURE: HS40 re-posed by tests/model/support/hs_sweeps.h's HsSweep (the
// same tilt/shift hs_sweep_spec(40) uses for the Phase-5 Task-7 corpus,
// spec.number/tilt/ce_shift/ci_shift), POISONED by posing it at p = 2 --
// well outside the corpus's own [p0, p1] = [0, 1] sweep range -- while
// solved COLD from the PUBLISHED HS40 start point, i.e. the point tuned for
// p = 0, with a bounded trust_region_initial = 5 (the default trust region is
// unconstrained Newton, which this equality-only problem's Newton step
// satisfies in one shot with nothing to reject). HS40's own corpus note
// (hs_sweeps.h's THE SIX PROBLEMS) names it "the tightest equality fixture
// in the battery, where a linearization is misleading in exactly the way
// the Maratos effect needs" -- posing it this far from the point its start
// was tuned for, under a radius small enough to matter, is what turns that
// property into repeated funnel rejections (and, on several of them, an
// engaged second-order correction) before the solve finds x*(2).
TEST(SqpSolverEvalEconomics, RejectionHeavyHs40PoisonedFixtureCutsFullEvals) {
    using hven::test_support::hs_sweep_spec;
    using hven::test_support::HsSweep;

    const auto &spec = hs_sweep_spec(40);
    CountingModel model(std::make_unique<HsSweep>(spec.number, spec.tilt, spec.ce_shift,
                                                  spec.ci_shift, /*p_init=*/2.0));
    SqpOptions opts = with_sqp_walk();
    opts.common.max_iterations = 80;
    opts.trust_region_initial = 5.0;
    // The subject is the rejected-trial split, pinned against exact query counts; the
    // column rule's start-point Jacobian probe (default kAuto) is one
    // more `evals_values` with no value read, pinned in test_column_scaling.cpp.
    opts.column_scaling = SqpColumnScaling::kOff;
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    // THE FIXTURE MUST ACTUALLY REJECT, or this whole battery measures
    // nothing -- this is the "rejection-heavy" precondition, pinned rather
    // than assumed. It also engages the SECOND-ORDER CORRECTION,
    // so this one fixture exercises BOTH of THE REJECTED-TRIAL FUNNEL
    // EVALUATION's values-only paths (the plain trial and the SOC-corrected
    // one).
    ASSERT_GT(sol.counters.rejected_steps, 0);
    ASSERT_GT(sol.counters.soc_steps, 0);

    // BEFORE (no values/derivatives split): every one of these queries -- the
    // rejected ones included -- was a full eval_nlp, so the pre-split
    // full-eval count is exactly what evals_full + evals_values reads today
    // (SqpCounters::evals_full's own note states this reading). AFTER: only
    // evals_full of them still are.
    const Index before_full = sol.counters.evals_full + sol.counters.diagnostics.evals_values;
    const Index after_full = sol.counters.evals_full;

    // THE PIN. Observed on this fixture (clang++, Release and Debug both --
    // see this task's report for the byte-exact confirmation): 5 rejected
    // trials and 5 SOC attempts (1 promoted) over 22 history rows, cutting
    // the full-eval count from 23 (every query, including the ONE promoted
    // SOC re-solve's extra point) to 17 (the loop-top evaluation plus one
    // per ACCEPTED trial, direct or SOC-promoted).
    EXPECT_EQ(sol.counters.rejected_steps, 5);
    EXPECT_EQ(sol.counters.soc_steps, 5);
    EXPECT_EQ(sol.counters.steps_accepted, 16);
    EXPECT_EQ(static_cast<Index>(sol.history.size()), 22);
    EXPECT_EQ(before_full, 23);
    EXPECT_EQ(after_full, 17);
    EXPECT_EQ(sol.counters.diagnostics.evals_values, 6);

    // THE REDUCTION, stated as an inequality too, so the property being
    // demonstrated (fewer full evals than the pre-Task-8 baseline) survives
    // even if the exact trajectory above ever needs re-pinning for an
    // unrelated reason.
    EXPECT_LT(after_full, before_full);

    // CROSS-CHECK AGAINST THE MODEL'S OWN CALL COUNTS (CountingModel, not
    // just the driver's self-reported counters): eval_grad/eval_jac_e are
    // called strictly fewer times than eval_f/eval_ce (which eval_nlp alone
    // could never produce -- the two always match there), and both match
    // evals_full exactly (the loop-top evaluation plus one per
    // upgrade-to-full site, whether direct or SOC-promoted).
    //
    // THE ONE `+ 1` IS THE BRIDGE'S CLAIM PASS AND IT DOES NOT BLUNT THIS
    // GUARD. One solve(model, ...) call builds one NlpModelAssembly, whose lay
    // walks eval_jac_e once at the start point because HS40 declares equality
    // rows (include/hven/detail/model/nlp_model_assembly.h's constructor doc); it
    // walks no VALUE callback, which is why n_grad, n_f and n_ce carry no such
    // term and why the split's saving is still read off the same numbers. The
    // margin the strict inequality below measures narrows from 6 to 5 and stays
    // live in the direction that matters: under this file's own named mutation
    // -- routing the rejected-trial evaluation back through the full eval_nlp
    // -- every one of the 23 queries would fetch a Jacobian, so n_jac_e would
    // read 23 + 1 = 24 against an n_ce of 23 and `EXPECT_LT` would FAIL, as
    // would after_full (17 -> 23), evals_values (6 -> 0) and the equality just
    // below. The lay term makes that mutant MORE visible, not less.
    EXPECT_LT(model.n_grad, model.n_f);
    EXPECT_LT(model.n_jac_e, model.n_ce);
    EXPECT_EQ(model.n_grad, after_full);
    EXPECT_EQ(model.n_jac_e, after_full + 1);
    EXPECT_EQ(model.n_f, model.n_ce) << "HS40 has no inequalities; f/cE are read together always";
}

// STEP 3 OF THE BRIEF, IN COMMENT FORM (the mutation itself was run by hand,
// not left in the tree as dead code, then reverted): temporarily routing
// solve_impl's rejected-trial evaluation (sqp_solver.h's `NlpEval ev_trial =
// eval_nlp_values(model, x_trial);`) back through the full `eval_nlp` --
// i.e. reverting the ONE call to what it was pre-Task-8, with every
// surrounding counter/upgrade statement left alone.
//
// CORRECTION: the first pass of this note reported the kill
// list as scoped to THIS test's own four assertions, from a `--gtest_filter`
// run. That was wrong, and the project's own standing rule is exactly why:
// mutation runs are FULL-SUITE, never filtered to the test expected to move
// -- this single line touches EVERY trial evaluation the driver makes, not
// just this fixture's. A full, unfiltered `ctest` under the mutation kills
// FOUR TESTS, not four assertions in one:
//   SqpSolverContract.CallCountPerMajorIsBounded (HS6/HS76/HS5: n_grad/
//     n_jac_e/n_jac_i no longer equal `rows`, and the `total == per_row*rows
//     + accepted` identity breaks -- these fixtures never reject, so this is
//     the mutation's effect on the ACCEPT path alone, see below)
//   SqpSolverTrustRegion.RejectedTrialsPayNoHessian (n_grad reads 5, not 2)
//   SqpSolverSoc.SocRescuePaysNoExtraHessian (n_grad/n_jac_e read 9, not
//     1 + accepted = 5)
//   SqpSolverEvalEconomics.RejectionHeavyHs40PoisonedFixtureCutsFullEvals
//     (this test: n_grad/n_jac_e read 38, not 17 -- see below)
// 435/439 tests still pass (2 disabled, unaffected).
//
// WHY EVEN THE NON-REJECTING FIXTURES (CallCountPerMajorIsBounded) MOVE:
// `upgrade_to_full` was left in place at every accept site, so an ACCEPTED
// trial now pays for its gradient/Jacobian TWICE -- once from the
// (mutated, now-always-full) `eval_nlp_values(model, x_trial)` call, once
// again from the still-present `upgrade_to_full(model, x_trial, ev_trial)`
// right after it -- roughly doubling `n_grad`/`n_jac_e`/`n_jac_i` on every
// solve that accepts anything at all, rejecting or not. NOTE WHAT DOES NOT
// MOVE ON ANY OF THE FOUR: `sol.counters.evals_full/evals_values` (hence
// `before_full`/`after_full` below) are UNCHANGED by this mutation, because
// they are set from the control-flow OUTCOME (was this trial's fate an
// upgrade or not), not from which model method actually ran -- a caller who
// trusted only `SqpCounters` here would see NOTHING move, on any of the four
// killed tests, while the actual model-call pattern regressed everywhere.
// This is exactly why every assertion this file makes against
// `evals_full`/`evals_values` is paired with an independent
// `CountingModel`-based cross-check (`n_grad`/`n_jac_e`/`n_f`/`n_ce`), rather
// than trusting the driver's self-reported counters alone -- see
// `SqpCounters::evals_full`'s own doc (sqp_solver_types.h) for the general
// statement of this caveat, added with this correction.
// What dies is specifically the CLAIM this task exists to make -- that a
// rejected trial no longer pays for a gradient it never uses -- confirmed
// now by a genuine full-suite kill list rather than a filtered one.
TEST(SqpSolverEvalEconomics, HsSweepPoisonedHs40MatchesTheBaseProblemAtPZero) {
    // Sanity precondition of the fixture above: p = 0 IS the published HS40
    // (hs_sweeps.h's THE CONSTRUCTION note), so a p = 0 solve should still
    // find the same optimum the unposed problem does -- if it did not,
    // "poisoned at p = 2" would be testing a broken re-posing rather than a
    // genuinely harder start.
    using hven::test_support::hs_sweep_spec;
    using hven::test_support::HsSweep;
    const auto &spec = hs_sweep_spec(40);
    HsSweep at_zero(spec.number, spec.tilt, spec.ce_shift, spec.ci_shift, /*p_init=*/0.0);
    SqpSolver driver{SqpOptions{}};
    const SqpResult sol = driver.solve(hven::detail::problem_ref(at_zero), (at_zero).start_point());
    const HsProblem published = make_hs(40);
    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    EXPECT_NEAR(sol.f, published.f_star, 1e-6);
}

// =============================================================================
// THE PROBE BUDGET, the driver seam continuation.h's retry
// economics is built on (this file's counterpart to sqp_solver.h's own PROBE
// BUDGET note on the 4-argument solve()). Three properties, one test each,
// because each one is separately load-bearing for the caller above:
// inertness at 0, the stop itself, and convergence winning over the budget.
// =============================================================================

// (1) INERTNESS. A budget of 0 -- what every 2-/3-argument call passes by
// omission -- must leave the solve BIT-IDENTICAL. Asserted against the
// 3-argument overload on the same problem from the same start, field by
// field, because "the default path did not change" is the entire basis on
// which this task claims byte-identity everywhere it did not arm a budget.
TEST(SqpSolverProbeBudget, ZeroBudgetIsBitIdenticalToNoBudget) {
    const HsProblem p = make_hs(1); // Rosenbrock: many majors, many trials
    Vec x0(2);
    x0 << -2.0, 1.0;
    SqpOptions opts;
    opts.common.max_iterations = 60;

    SqpSolver plain(with_sqp_walk(opts));
    const SqpResult a = plain.solve(hven::detail::problem_ref(*p.model), x0,
                                    SqpWarmAccess::wrap(hven::detail::SqpWarmState{}));
    SqpSolver budgeted(with_sqp_walk(opts));
    const SqpResult b =
        budgeted.solve(hven::detail::problem_ref(*p.model), x0,
                       SqpWarmAccess::wrap(hven::detail::SqpWarmState{}), SolveBudget{});

    ASSERT_EQ(a.status, b.status);
    EXPECT_EQ(a.counters.major_iters, b.counters.major_iters);
    EXPECT_EQ(a.counters.qp_minor_iters, b.counters.qp_minor_iters);
    EXPECT_EQ(a.counters.factorizations, b.counters.factorizations);
    EXPECT_EQ(a.counters.steps_accepted, b.counters.steps_accepted);
    EXPECT_EQ(a.counters.rejected_steps, b.counters.rejected_steps);
    EXPECT_EQ(a.counters.evals_full, b.counters.evals_full);
    EXPECT_EQ(a.counters.diagnostics.probe_budget_stops, 0);
    EXPECT_EQ(b.counters.diagnostics.probe_budget_stops, 0);
    EXPECT_EQ(a.history.size(), b.history.size());
    EXPECT_EQ(a.x, b.x); // bit-for-bit
    EXPECT_EQ(a.f, b.f);
}

// (2) THE STOP. A budget of ONE minor on a problem that needs dozens ends the
// solve at the top of the second major -- kWorkLimit (kIterationLimit before the walk-cap fix's
// declared relabel), probe_budget_stops == 1,
// and (the property the controller pays for) far fewer majors than the
// unbudgeted solve of the same problem.
TEST(SqpSolverProbeBudget, ExhaustedBudgetStopsAtAnIterateAndSaysSo) {
    const HsProblem p = make_hs(1);
    Vec x0(2);
    x0 << -2.0, 1.0;
    SqpOptions opts;
    opts.common.max_iterations = 60;

    SqpSolver plain(with_sqp_walk(opts));
    const SqpResult full = plain.solve(hven::detail::problem_ref(*p.model), x0);
    ASSERT_EQ(full.status, SolveStatus::kOptimal);
    ASSERT_GT(full.counters.major_iters, 3);

    SqpSolver budgeted(with_sqp_walk(opts));
    const SqpResult cut = budgeted.solve(hven::detail::problem_ref(*p.model), x0,
                                         SqpWarmAccess::wrap(hven::detail::SqpWarmState{}),
                                         SolveBudget{.max_minor_iterations = 1});
    EXPECT_EQ(cut.status, SolveStatus::kWorkLimit)
        << "a probe-budget stop is a work-limit stop AT an iterate";
    EXPECT_EQ(cut.counters.diagnostics.probe_budget_stops, 1);
    EXPECT_LT(cut.counters.major_iters, full.counters.major_iters);
    // THE BUDGET IS NOT A HARD MINOR BOUND -- it is checked BETWEEN majors, so
    // the solve spends at least the budget and at most the budget plus the
    // minors of the ONE major that crossed it. **BOTH HALVES ARE NOW
    // ASSERTED; an earlier version asserted only the lower one, while
    // this comment claimed both** -- and a reader of the counter would
    // otherwise be entitled to expect <= 1.
    EXPECT_GE(cut.counters.qp_minor_iters, 1);
    // The upper half, read off the history rather than pinned as an observed
    // number: IterationRecord::qp_minor_iters (sqp_solver_types.h) is the PER-MAJOR cost,
    // so the crossing major is the last row that solved a subproblem, and
    // every major before it summed to strictly less than the budget (that is
    // what "the budget had not yet been crossed" means).
    Index crossing_major_minors = 0;
    for (const IterationRecord &row : cut.history) {
        if (row.sqp->qp_solved.value_or(false)) {
            crossing_major_minors = row.sqp->qp_minor_iterations.value_or(0);
        }
    }
    ASSERT_GT(crossing_major_minors, 0) << "premise: some major did solve a subproblem";
    EXPECT_LE(cut.counters.qp_minor_iters, 1 + crossing_major_minors)
        << "the overshoot may never exceed the single major that crossed the budget";
    // The returned object is still a legal hand-off (sqp_warm_state.h), like
    // every other stopped-at-an-iterate exit's.
    EXPECT_TRUE(SqpWarmAccess::state(cut.sqp_warm_start).valid);
    EXPECT_TRUE(cut.x.allFinite());
}

// (3) CONVERGENCE WINS, and this fixture makes the ordering VISIBLE rather
// than vacuous: HS7 started at its own solution still solves ONE subproblem
// (the multipliers are not handed in, so the first measured iterate is not yet
// stationary), spends minors doing it, and therefore arrives at the next
// major's budget test already over a budget of 1 -- and is nevertheless
// reported kOptimal, with no abandonment counted. Abandonment may only ever
// cost work about to be spent, never an answer already found.
TEST(SqpSolverProbeBudget, ConvergenceBeatsAnExhaustedBudget) {
    const HsProblem p = make_hs(7);
    Vec x_star(2);
    x_star << 0.0, std::sqrt(3.0);
    SqpOptions opts;
    opts.common.optimality_tol = 1e-6;
    opts.common.feasibility_tol = 1e-6;

    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(*p.model), x_star,
                                       SqpWarmAccess::wrap(hven::detail::SqpWarmState{}),
                                       SolveBudget{.max_minor_iterations = 1});
    EXPECT_EQ(sol.status, SolveStatus::kOptimal);
    EXPECT_EQ(sol.counters.diagnostics.probe_budget_stops, 0);
    EXPECT_NEAR(sol.f, p.f_star, 1e-9);
    // The budget WAS exhausted by the time the converged exit was taken --
    // without this the test would pass on a solve that simply never reached
    // the test at all.
    EXPECT_GE(sol.counters.qp_minor_iters, 1);
    EXPECT_EQ(sol.counters.major_iters, 1); // observed
}

// =====================================================================
// THE CRASH BASIS (SqpOptions::crash_basis).
//
// The lever seeds a COLD solve's FIRST subproblem's working set from the
// activity geometry at x0. Its value therefore depends entirely on TWO
// properties of the start point, and this battery measures both directions
// rather than only the flattering one:
//
//   (i)  does x0 actually SIT on constraints? (if not, the seed is empty and
//        the lever is inert -- which is what both of this project's cold
//        corpora turn out to look like; see
//        docs/notes/2026-08-03-crash-basis.md);
//   (ii) are the constraints it sits on the ones active at x*? (if not, the
//        seed costs strictly MORE than no seed, because walk_engine.h's Dantzig
//        drop rule skips SHIFTED rows but not CRASH-SEEDED ones --
//        docs/notes/2026-08-03-identification-stall-study.md Sec. 7.8(a)).
//
// BoundaryStartModel below exists to make both measurable on one geometry,
// with the answer known in closed form:
//
//     min  1/2 ||x||^2 + c^T x     s.t.  -x_j <= 0  (j = 0..n-1)
//
// with c_j = +1 for the first (n - n_wrong) coordinates and c_j = -1 for the
// last n_wrong. Then x*_j = 0 with row j ACTIVE (lambda_j = 1) on the first
// block, and x*_j = +1 with row j strictly SLACK on the second. The start
// point is x0 = 0, which sits EXACTLY on every one of the n rows -- so the
// crash basis seeds all n of them, of which exactly (n - n_wrong) are right.
//
// A NOTE ON WHAT THIS GEOMETRY IS. At x0 every row has zero slack, so the
// unseeded walk's ratio tests all tie at ratio 0 and it admits rows one per
// minor at zero step length: this fixture's cold arm is DEGENERATE in
// walk_engine.h's own sense (QpCounters::diagnostics.degenerate_steps is nonzero on it).
// That is the geometry, not a defect, and it is the honest place to
// demonstrate a crash basis -- "the start point is on the boundary" is
// exactly the situation the mechanism is for. It is NOT representative of
// F7's or the Hock-Schittkowski corpus's cold starts, which is the whole
// finding of the accompanying note.
namespace {

class BoundaryStartModel : public NlpModel {
  public:
    BoundaryStartModel(Index n, Index n_wrong) : n_(n), n_wrong_(n_wrong) {}

    Index n() const override { return n_; }
    Index me() const override { return 0; }
    Index mi() const override { return n_; }

    double c(Index j) const { return j < n_ - n_wrong_ ? 1.0 : -1.0; }

    double eval_f(const Vec &x) const override {
        double acc = 0.5 * x.squaredNorm();
        for (Index j = 0; j < n_; ++j) {
            acc += c(j) * x(j);
        }
        return acc;
    }
    Vec eval_grad(const Vec &x) const override {
        Vec g = x;
        for (Index j = 0; j < n_; ++j) {
            g(j) += c(j);
        }
        return g;
    }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &x) const override { return -x; }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &, const Vec &) const override {
        SpMatRM h(n_, n_);
        for (Index i = 0; i < n_; ++i) {
            h.insert(i, i) = obj_scale;
        }
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, n_);
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(n_, n_);
        for (Index i = 0; i < n_; ++i) {
            j.insert(i, i) = -1.0;
        }
        j.makeCompressed();
        return j;
    }
    const Vec &lower() const override {
        lower_ = Vec::Constant(n_, -kInfBound);
        return lower_;
    }
    const Vec &upper() const override {
        upper_ = Vec::Constant(n_, kInfBound);
        return upper_;
    }
    Vec start_point() const override { return Vec::Zero(n_); }

    // The closed-form optimum: 0 on the first block, +1 on the second.
    Vec x_star() const {
        Vec x = Vec::Zero(n_);
        for (Index j = n_ - n_wrong_; j < n_; ++j) {
            x(j) = 1.0;
        }
        return x;
    }

  private:
    Index n_, n_wrong_;
    mutable Vec lower_, upper_;
};

} // namespace

// STEP 1's TEST. n = 64, every row active at x*: the crash basis identifies
// 64 of the 64 rows of the analytic active set in the first subproblem's
// seed -- the FULL fraction, which is what this geometry supports -- and the
// solve's minor count collapses accordingly.
//
// THE MUTATION TARGET. This is the test that fails if crash seeding is
// disabled (crash_seeded_rows drops to 0 and the minor count reverts to the
// cold walk's), which is the full-suite mutation the task's brief requires.
TEST(SqpSolverCrashBasis, SeedsTheWholeAnalyticActiveSetAtABoundaryStart) {
    constexpr Index kN = 64;
    BoundaryStartModel model(kN, /*n_wrong=*/0);

    SqpOptions cold = with_sqp_walk();
    cold.common.max_iterations = 30;
    SqpSolver plain(cold);
    const SqpResult off = plain.solve(hven::detail::problem_ref(model), (model).start_point());

    SqpOptions crash = cold;
    crash.advanced.crash_basis = true;
    SqpSolver seeded(crash);
    const SqpResult on = seeded.solve(hven::detail::problem_ref(model), (model).start_point());

    ASSERT_EQ(off.status, SolveStatus::kOptimal);
    ASSERT_EQ(on.status, SolveStatus::kOptimal);
    // Same answer, to the solver's own tolerance -- the lever must not move
    // WHERE the solve lands, only how much it costs to get there.
    EXPECT_LT((off.x - model.x_star()).lpNorm<Eigen::Infinity>(), 1e-8);
    EXPECT_LT((on.x - model.x_star()).lpNorm<Eigen::Infinity>(), 1e-8);

    // THE FRACTION THE BRIEF ASKS FOR: 64 of 64 analytic active rows seeded.
    EXPECT_EQ(off.counters.diagnostics.crash_seeded_rows, 0);
    EXPECT_EQ(off.counters.diagnostics.crash_seeded_bounds, 0);
    EXPECT_EQ(on.counters.diagnostics.crash_seeded_rows, kN);
    EXPECT_EQ(on.counters.diagnostics.crash_seeded_bounds, 0)
        << "this fixture has no finite bounds";

    // AND THE POINT OF SEEDING THEM: the walk does not have to find them one
    // ratio test at a time. OBSERVED (MKL Pardiso, clang++, this machine, and
    // the value the RecordProperty below actually carries): 65 minors off,
    // 1 on -- a 65x cut. (An earlier version of this comment said "66 off, 2 on", which
    // was an estimate written before the fixture was run and never corrected
    // against the recorded property.)
    EXPECT_LT(on.counters.qp_minor_iters, off.counters.qp_minor_iters / 4)
        << "off=" << off.counters.qp_minor_iters << " on=" << on.counters.qp_minor_iters;
    RecordProperty("crash_boundary_minors", fmt::format("off={} on={}", off.counters.qp_minor_iters,
                                                        on.counters.qp_minor_iters));
}

// THE OTHER DIRECTION, MEASURED RATHER THAN ASSUMED. Half the rows the start
// point sits on are STRICTLY SLACK at x*, so half the seed is wrong. Task
// 3-P5's Sec. 7.8(a) predicts this costs strictly more than no seed at all
// (a wrongly seeded row can only leave through the drop rule), and it does.
// The row is reported, not excluded -- the task's own honest-outcome rule.
TEST(SqpSolverCrashBasis, AnOverGenerousSeedCostsMoreThanNoSeed) {
    constexpr Index kN = 64;
    BoundaryStartModel model(kN, /*n_wrong=*/kN / 2);

    SqpOptions cold = with_sqp_walk();
    cold.common.max_iterations = 30;
    SqpSolver plain(cold);
    const SqpResult off = plain.solve(hven::detail::problem_ref(model), (model).start_point());

    SqpOptions crash = cold;
    crash.advanced.crash_basis = true;
    SqpSolver seeded(crash);
    const SqpResult on = seeded.solve(hven::detail::problem_ref(model), (model).start_point());

    ASSERT_EQ(off.status, SolveStatus::kOptimal);
    ASSERT_EQ(on.status, SolveStatus::kOptimal);
    EXPECT_LT((off.x - model.x_star()).lpNorm<Eigen::Infinity>(), 1e-8);
    EXPECT_LT((on.x - model.x_star()).lpNorm<Eigen::Infinity>(), 1e-8);

    // All 64 rows are seeded; only 32 of them belong in the final set.
    EXPECT_EQ(on.counters.diagnostics.crash_seeded_rows, kN);
    // THE COST, ASSERTED IN THE DIRECTION THE MECHANISM PREDICTS. The seed
    // must be pruned back, and pruning is not free.
    EXPECT_GT(on.counters.qp_minor_iters, off.counters.qp_minor_iters)
        << "off=" << off.counters.qp_minor_iters << " on=" << on.counters.qp_minor_iters;
    RecordProperty(
        "crash_overgenerous_minors",
        fmt::format("off={} on={}", off.counters.qp_minor_iters, on.counters.qp_minor_iters));
}

// INGEST NON-INTERFERENCE. The seed is cold-only BY CONSTRUCTION (it is armed
// on `!warm_ingest`), so a WARM solve must be bit-identical with the lever on
// and off -- nothing about the warm-ingest working-set clear, the kWarm working-set
// ingest or the zero-major hand-off may move. Asserted on a real warm chain
// (solve, hand the warm object back, re-solve) rather than on a synthetic one.
TEST(SqpSolverCrashBasis, IsInertOnAWarmIngest) {
    const HsProblem p = make_hs(33); // one of the four HS starts that DO seed
    SqpOptions base = with_sqp_walk();
    base.common.max_iterations = 60;

    SqpSolver first(base);
    const SqpResult seedrun =
        first.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
    ASSERT_TRUE(SqpWarmAccess::state(seedrun.sqp_warm_start).valid);

    SqpSolver warm_off(base);
    const SqpResult off = warm_off.solve(hven::detail::problem_ref(*p.model),
                                         p.model->start_point(), seedrun.sqp_warm_start);

    SqpOptions crash = base;
    crash.advanced.crash_basis = true;
    SqpSolver warm_on(crash);
    const SqpResult on = warm_on.solve(hven::detail::problem_ref(*p.model), p.model->start_point(),
                                       seedrun.sqp_warm_start);

    ASSERT_NE(off.counters.start_level_used, StartLevel::kCold)
        << "the fixture must actually warm-resolve, or this asserts nothing";
    EXPECT_EQ(on.counters.start_level_used, off.counters.start_level_used);
    EXPECT_EQ(on.counters.diagnostics.crash_seeded_rows, 0);
    EXPECT_EQ(on.counters.diagnostics.crash_seeded_bounds, 0);
    EXPECT_EQ(on.counters.major_iters, off.counters.major_iters);
    EXPECT_EQ(on.counters.qp_minor_iters, off.counters.qp_minor_iters);
    EXPECT_EQ(on.counters.factorizations, off.counters.factorizations);
    EXPECT_EQ(on.x, off.x); // bit-for-bit
    EXPECT_EQ(on.f, off.f);
}

// THE SEED BUILDER ITSELF, away from any engine: the three predicates are the
// driver's own geometric-activity tests read off the SUBPROBLEM, and an
// infinite bound is never seeded (it falls out of the comparisons rather than
// needing a separate test -- crash_basis_seed's own note).
TEST(SqpSolverCrashBasis, SeedBuilderReadsTheSubproblemsOwnGeometry) {
    QpProblem qp;
    qp.H = SpMatRM(3, 3);
    qp.g = Vec::Zero(3);
    qp.Ae = Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 3);
    qp.be = Vec(0);
    qp.Ai = Eigen::SparseMatrix<double, Eigen::RowMajor>(3, 3);
    qp.bi = Vec(3);
    //           on the boundary   strictly slack   violated
    qp.bi << 0.0, 1.0, -0.5;
    qp.lower = Vec(3);
    qp.upper = Vec(3);
    //            at lower   free (both sides infinite)   at upper
    qp.lower << 0.0, -kInfBound, -2.0;
    qp.upper << 3.0, kInfBound, 0.0;

    QpSolution seed;
    Index rows = -1, bounds = -1;
    const bool any = crash_basis_seed(qp, /*feas_tol=*/1e-6, seed, rows, bounds);

    EXPECT_TRUE(any);
    EXPECT_EQ(rows, 2) << "the boundary row and the VIOLATED row, not the slack one";
    EXPECT_EQ(bounds, 2);
    EXPECT_TRUE(seed.ineq_active[0]);
    EXPECT_FALSE(seed.ineq_active[1]);
    EXPECT_TRUE(seed.ineq_active[2]);
    EXPECT_EQ(seed.bound_state[0], BoundState::kAtLower);
    EXPECT_EQ(seed.bound_state[1], BoundState::kFree);
    EXPECT_EQ(seed.bound_state[2], BoundState::kAtUpper);
    EXPECT_EQ(seed.x, Vec::Zero(3)) << "the seed is a claim about the working SET, never a point";

    // AND THE EMPTY CASE, which the driver relies on to keep the cold path's
    // call literally unchanged: nothing near anything seeds nothing.
    qp.bi << 1.0, 1.0, 1.0;
    qp.lower << -1.0, -kInfBound, -2.0;
    qp.upper << 3.0, kInfBound, 4.0;
    EXPECT_FALSE(crash_basis_seed(qp, 1e-6, seed, rows, bounds));
    EXPECT_EQ(rows, 0);
    EXPECT_EQ(bounds, 0);
}

// =========================================================================
// THE CRASH BASIS'S INTERACTION WITH THE kSeeded
// INGEST LEVEL -- the rule sqp_solver.h records at its seed-building block.
//
// THE QUESTION. Through Phase 5 the crash basis was armed on `!warm_ingest`,
// i.e. "cold only", and that was unambiguous because every ingest built a
// working-set seed. kSeeded breaks the equivalence: a seeded object is an
// INGEST, but it may carry NO ACTIVITY HINT AT ALL -- sqp_warm_state.h states that
// an all-zero ineq_active/bound_active means "no activity was attributed", NOT
// "nothing is active", and the two producers kSeeded exists for
// (mesh_transfer.h, from_interior_point) can both emit exactly that (a transfer
// of a zero-major solve's hand-off; a crossover whose every row was ambiguous).
//
// THE RULING: AT kSeeded AN EMPTY HINT IS NO HINT. The first subproblem is left
// unseeded and SqpOptions::crash_basis, if enabled, may seed it -- a guess
// derived from the real first linearization being strictly better information
// than an empty working set asserted as fact. A seeded object that DOES carry a
// hint suppresses the crash basis exactly as a kWarm one does; the two seeds
// are mutually exclusive by construction and neither can displace the other.
// kCold/kWarm/kHot behaviour is byte-identical with the crash basis on or off.
//
// THE FIXTURE is the crash-basis tests' own BoundaryStartModel at n = 64, whose every row is
// active at x* and whose start point sits ON all 64 of them -- the geometry
// that makes the crash basis's contribution unmistakable (64 seeded rows, a
// 65x minor cut) rather than a one-or-two-row nudge.
// =========================================================================
TEST(SqpSolverCrashBasis, SeededIngestWithNoActivityHintStillArmsTheCrashBasis) {
    constexpr Index kN = 64;
    BoundaryStartModel model(kN, /*n_wrong=*/0);

    SqpOptions crash = with_sqp_walk();
    crash.common.max_iterations = 30;
    crash.advanced.crash_basis = true;

    // A hash-less, dimensionally compatible object at the same start point,
    // carrying duals but an ALL-FREE working set: an ingest with nothing to say
    // about activity.
    hven::detail::SqpWarmState hintless;
    hintless.x = model.start_point();
    hintless.lambda_e = Vec(0);
    hintless.lambda_i = Vec::Zero(kN);
    hintless.z = Vec::Zero(kN);
    hintless.ineq_active.assign(static_cast<std::size_t>(kN), 0);
    hintless.bound_active.assign(static_cast<std::size_t>(kN), 0);
    hintless.qp_working_set = WorkingSet(kN, kN);
    hintless.structure_hash = 0;
    hintless.valid = true;

    SqpSolver seeded_driver(crash);
    const SqpResult seeded = seeded_driver.solve(
        hven::detail::problem_ref(model), model.start_point(), SqpWarmAccess::wrap(hintless));
    ASSERT_EQ(seeded.counters.start_level_used, StartLevel::kSeeded);
    ASSERT_EQ(seeded.status, SolveStatus::kOptimal);
    EXPECT_EQ(seeded.counters.diagnostics.crash_seeded_rows, kN)
        << "THE RULING, PINNED: an all-free working set is NO HINT, so the crash basis is the "
           "only activity guess available and it fires -- all 64 rows, exactly as on a cold solve";
    EXPECT_EQ(seeded.counters.diagnostics.crash_seeded_bounds, 0)
        << "this fixture has no finite bounds";

    // AND THE OTHER HALF: a seeded object that DOES pin rows suppresses it.
    // Same model, same lever; only the hint differs.
    hven::detail::SqpWarmState hinted = hintless;
    for (Index j = 0; j < kN; ++j) {
        hinted.ineq_active[static_cast<std::size_t>(j)] = 1;
        hinted.qp_working_set.add_ineq(j);
    }
    SqpSolver hinted_driver(crash);
    const SqpResult with_hint = hinted_driver.solve(
        hven::detail::problem_ref(model), model.start_point(), SqpWarmAccess::wrap(hinted));
    ASSERT_EQ(with_hint.counters.start_level_used, StartLevel::kSeeded);
    ASSERT_EQ(with_hint.status, SolveStatus::kOptimal);
    EXPECT_EQ(with_hint.counters.diagnostics.crash_seeded_rows, 0);
    EXPECT_EQ(with_hint.counters.diagnostics.crash_seeded_bounds, 0)
        << "THE PIN: a seeded object carrying a hint suppresses the crash basis, exactly as a "
           "kWarm one does";

    // Both land on the same answer, and both land there cheaply -- the ingested
    // hint and the crashed one describe the same active set here, which is why
    // this fixture can compare them at all.
    EXPECT_LT((seeded.x - model.x_star()).lpNorm<Eigen::Infinity>(), 1e-8);
    EXPECT_LT((with_hint.x - model.x_star()).lpNorm<Eigen::Infinity>(), 1e-8);
    EXPECT_EQ(seeded.counters.qp_minor_iters, with_hint.counters.qp_minor_iters)
        << "the crashed seed and the ingested hint agree on this geometry, so they cost the same";
}

// =====================================================================
// THE SEMISMOOTH-NEWTON QP MODE
// =====================================================================
//
// SqpOptions::qp_mode selects which kernel solves each subproblem. Everything
// below is about kSsn; the SHIPPED DEFAULT is kWalk and is untouched, which the
// whole rest of this file (and every other suite) asserts by continuing to
// pass byte-identically.
//
// WHAT THESE ARMS PIN, IN ORDER OF AUTHORITY:
//
//   1. THE CERTIFICATES MUST MATCH. A problem the walk certifies must be
//      certified under kSsn at the same tolerance and at the same answer.
//      Trajectories MAY differ; certificates may not.
//   2. THE ROUTING. Every SSN escape hands the subproblem to the walk, once,
//      and the walk finishes it -- including through the elastic tier.
//   3. THE ACCOUNTING. SSN work is reported in SqpCounters::diagnostics.ssn and in
//      `factorizations`; it is NEVER folded into qp_minor_iters, which is the
//      currency every published figure in this repository is quoted in.
//
// ============ MKL-OBSERVED (clang++, Release). NOT YET RE-VERIFIED ON APPLE
// ACCELERATE. ============ Every count below is an observed value on this
// project's authoritative configuration. The counts are properties of a Newton
// trajectory and of an active-set walk, so a backend that rounds a
// factorization differently could land elsewhere near a tolerance boundary;
// the STATUS and ANSWER assertions are backend-independent, the COUNT
// assertions are the ones a Mac pass must re-derive. Flagged on
// docs/notes/2026-07-28-accelerate-audit-checklist.md.

namespace {

// An NLP whose subproblem is EXACTLY the SSN kernel tests' `indefinite_qp` fixture
// (tests/qp/support/ssn_fixtures.h), lifted to the driver:
//
//     min  1/2 x0^2 - x1^2 - c x0 + 1/4 x1     on [-1, 1]^2
//
// WHY THIS ONE AND NOT ANOTHER. It is the sharpest escape fixture the SSN kernel
// tests found, and its sharpness is a THEOREM rather than an observation: `F`
// vanishes at BOTH (c, -1) -- the solution, objective -1.375 at c = 0.5,
// reached by riding negative curvature to the bound -- and at the interior
// stationary point (c, 1/8), objective -0.109, which is a SADDLE of the same
// KKT system. No residual-based test can separate them, so the SSN kernel's
// inertia gate refuses to certify and escapes instead
// (docs/notes/2026-08-07-ssn-safeguards.md section 3). That makes it the one
// fixture where "the escape routes to the walk and the walk gets the RIGHT
// answer" is a claim with teeth: a driver that consumed the escaped iterate
// would land on the saddle and report -0.109.
//
// `c` parameterizes it into a family so a continuation chain can be built
// (the proximal-carry arms below); c = 0.5 is the kernel tests' own instance.
class IndefiniteBoxModel : public NlpModel {
  public:
    explicit IndefiniteBoxModel(double c = 0.5) : c_(c) {}

    Index n() const override { return 2; }
    Index me() const override { return 0; }
    Index mi() const override { return 0; }

    double eval_f(const Vec &x) const override {
        return 0.5 * x(0) * x(0) - x(1) * x(1) - c_ * x(0) + 0.25 * x(1);
    }
    Vec eval_grad(const Vec &x) const override {
        Vec g(2);
        g << x(0) - c_, -2.0 * x(1) + 0.25;
        return g;
    }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
    }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = obj_scale;
        h.insert(1, 1) = -2.0 * obj_scale;
        h.makeCompressed();
        return h;
    }
    const Vec &lower() const override { return lower_; }
    const Vec &upper() const override { return upper_; }
    Vec start_point() const override { return Vec::Zero(2); }

    // The analytic answer: ride the negative curvature in x1 to its bound.
    Vec x_star() const {
        Vec x(2);
        x << c_, -1.0;
        return x;
    }
    double f_star() const { return 0.5 * c_ * c_ - 1.0 - c_ * c_ - 0.25; }
    // The SADDLE the residual cannot tell from the solution -- what a driver
    // that consumed an escaped iterate would report instead.
    double f_saddle() const { return 0.5 * c_ * c_ - 1.0 / 64.0 - c_ * c_ + 0.25 / 8.0; }

  private:
    double c_ = 0.5;
    Vec lower_ = Vec::Constant(2, -1.0);
    Vec upper_ = Vec::Constant(2, 1.0);
};

SqpOptions ssn_mode_options(Index max_iter = 60) {
    SqpOptions opts;
    opts.common.max_iterations = max_iter;
    opts.qp_mode = QpMode::kSsn;
    return opts;
}

} // namespace

// =====================================================================
// (a) THE CORPUS ARM. Every Hock-Schittkowski problem the walk certifies is
// certified under kSsn, at the same status and the same point.
//
// THE OBSERVED RESULT IS STRONGER THAN THE BRIEF ASKS FOR, and the test
// asserts the strong form because it is what happens and because a weakening
// would hide a regression: the two modes agree on the MAJOR COUNT of all 27
// problems, exactly. That is not luck. A convex QP has a unique solution, so
// on every subproblem both kernels return the SAME step -- the walk by walking
// to it, the SSN by Newton -- and the driver's trajectory (which reads only
// the step) is therefore identical. Where the SSN escapes, the walk re-solves
// and supplies its own answer, so the trajectory is identical there too. The
// modes differ in COST, not in path, and that is exactly the claim Phase 7
// wants to be able to make.
// =====================================================================
TEST(SqpSolverSsnMode, EveryHsProblemTheWalkCertifiesIsCertifiedUnderKSsn) {
    using hven::test_support::hs_numbers;
    using hven::test_support::make_hs;

    Index problems_with_an_escape = 0;
    Index problems_with_a_prox_climb = 0;
    Index problems_with_a_refinement = 0;
    Index problems_with_a_refusal = 0;
    for (int number : hs_numbers()) {
        SCOPED_TRACE(fmt::format("HS{}", number));

        auto walk_problem = make_hs(number);
        SqpOptions walk_opts;
        walk_opts.common.max_iterations = 60;
        SqpSolver walk_driver(with_sqp_walk(walk_opts));
        const SqpResult walk = walk_driver.solve(hven::detail::problem_ref(*walk_problem.model),
                                                 (*walk_problem.model).start_point());
        ASSERT_EQ(walk.status, SolveStatus::kOptimal) << "battery premise";

        auto ssn_problem = make_hs(number);
        SqpSolver ssn_driver(with_sqp_walk(ssn_mode_options()));
        const SqpResult ssn = ssn_driver.solve(hven::detail::problem_ref(*ssn_problem.model),
                                               (*ssn_problem.model).start_point());

        // 1. THE CERTIFICATE.
        EXPECT_EQ(ssn.status, SolveStatus::kOptimal)
            << "a problem the walk certifies must certify under kSsn too";
        // 2. THE CERTIFICATE IS REAL, verified against the MODEL rather than
        // against the driver's own residual -- the battery's own primary
        // guard (tests/sqp/test_hs_battery.cpp), applied at its own bars. This is
        // the assertion that actually carries the brief's "certifies at the
        // same tolerance"; a mode that certified at a non-KKT point would fail
        // here even if its status and objective matched.
        const test_support::NlpKktResidual r = self_check_kkt(*ssn_problem.model, ssn, 1e-6);
        EXPECT_LT(r.stationarity, 1e-6);
        EXPECT_LT(r.primal, 1e-6);
        EXPECT_LT(r.dual_sign, 1e-9);
        EXPECT_LT(r.complementarity, 1e-6);
        // 3. THE ANSWER, compared on the OBJECTIVE rather than on x. Both arms
        // are kOptimal at kkt_tol = 1e-6, and on a flat problem two points
        // that far apart in x can be that close in f: HS3 (f = x2 + 1e-5
        // (x2 - x1)^2, whose x1 is almost free near the optimum) separates the
        // two arms by 1.5e-03 in x while agreeing to 2.2e-11 in f. So x is not
        // the right comparand here; f and the self-check above are.
        EXPECT_LT(std::abs(ssn.f - walk.f), 1e-6 * std::max(1.0, std::abs(walk.f)));
        // 4. THE TRAJECTORY IDENTITY -- see this test's banner for why it
        // holds rather than merely happening to.
        EXPECT_EQ(ssn.counters.major_iters, walk.counters.major_iters)
            << "both kernels solve the same convex subproblem to the same unique step, so the "
               "driver's path cannot differ";

        // 4b. THE ESCAPE-REASON CENSUS
        // PARTITIONS THE ESCAPE COUNT, asserted on all 27 problems rather than
        // on one fixture. This is the assertion that catches a NEW hand-off
        // route added without a census bucket, and specifically the one that
        // would catch the driver's own `ssn_escape_gate_refused` write going
        // missing on any problem that reaches it -- see this task's report for
        // why no shipped fixture reaches it today.
        EXPECT_EQ(ssn.counters.diagnostics.ssn.ssn_escape_budget +
                      ssn.counters.diagnostics.ssn.ssn_escape_singular +
                      ssn.counters.diagnostics.ssn.ssn_escape_no_contraction +
                      ssn.counters.diagnostics.ssn.ssn_escape_infeasible_suspect +
                      ssn.counters.diagnostics.ssn.ssn_escape_indefinite +
                      ssn.counters.diagnostics.ssn.ssn_escape_gate_refused,
                  ssn.counters.diagnostics.ssn.ssn_escapes)
            << "the six census buckets must partition the hand-off count";

        // 5. THE ACCOUNTING RULE, asserted per problem: a subproblem the SSN
        // certified costs ZERO walk minors, so qp_minor_iters under kSsn can
        // only ever be the WALK's share -- never more than the pure-walk arm.
        EXPECT_LE(ssn.counters.qp_minor_iters, walk.counters.qp_minor_iters)
            << "SSN steps are never folded into the walk's currency";
        // THE FOUR WAYS THE WALK CAN RUN UNDER kSsn, and there are exactly
        // four: a hand-off, a second-order-correction re-solve, an elastic
        // rung, or the RESTORATION phase's own sub-solve. The last three are
        // walk-only BY DESIGN (sqp_solver.h's WHAT IS NOT ROUTED THROUGH SSN),
        // which is why they belong in this disjunction -- HS77 is the corpus
        // row that needs the SOC one: 0 escapes, and still 4 walk minors, every
        // one of them an SOC re-solve.
        //
        // ADDED RESTORATION, which the original enumeration missed
        // (found in review). It happens to fire on no corpus row, so the branch
        // below passed anyway -- but as a general rule it was UNSOUND, and this
        // assertion is exactly the one a reader will port to the scale
        // corpus, where restoration does fire.
        const bool the_walk_could_have_run =
            ssn.counters.diagnostics.ssn.ssn_escapes > 0 || ssn.counters.soc_steps > 0 ||
            ssn.counters.elastic_activations > 0 || ssn.counters.restoration_iters > 0;
        if (!the_walk_could_have_run) {
            EXPECT_EQ(ssn.counters.qp_minor_iters, 0)
                << "no hand-off, no SOC, no elastic rung and no restoration means the walk never "
                   "ran at all";
        }
        // 6. THE TIER-3 STABLE-FACE REFINEMENT. Every CERTIFYING
        // SSN exit is offered an exact solve on the face it identified, so the
        // two outcomes must account for every such exit; a solve that certified
        // nothing (HS25 converges in zero majors) offers none.
        if (ssn.counters.diagnostics.ssn.ssn_refinements > 0) {
            ++problems_with_a_refinement;
        }
        if (ssn.counters.diagnostics.ssn.ssn_refine_refused > 0) {
            ++problems_with_a_refusal;
        }
        EXPECT_LE(ssn.counters.diagnostics.ssn.ssn_refinements +
                      ssn.counters.diagnostics.ssn.ssn_refine_refused,
                  ssn.counters.factorizations)
            << "each refinement attempt costs one factorization, folded like every other";
        if (ssn.counters.diagnostics.ssn.ssn_escapes > 0) {
            EXPECT_GT(ssn.counters.qp_minor_iters, 0)
                << "a hand-off means the walk ran and the minors it spent are counted";
            ++problems_with_an_escape;
        }
        if (ssn.counters.diagnostics.ssn.ssn_prox_updates > 0) {
            ++problems_with_a_prox_climb;
        }
        // 5. THE SSN COUNTERS ARE LIVE at all, on a solve that solved anything.
        if (walk.counters.major_iters > 0) {
            EXPECT_GT(ssn.counters.diagnostics.ssn.ssn_iters +
                          ssn.counters.diagnostics.ssn.ssn_escapes,
                      0);
        }
    }

    // THE CORPUS IS A REAL EXERCISE OF BOTH PATHS, pinned so that a change
    // which quietly stopped escaping (or quietly stopped certifying) is caught
    // even though every per-problem assertion above still passes. OBSERVED:
    // 15 of 27 problems escape at least once, 15 climb the proximal ladder.
    EXPECT_GE(problems_with_an_escape, 10)
        << "the escape route must be exercised by the corpus, not merely reachable";
    EXPECT_LE(problems_with_an_escape, 20);
    EXPECT_GE(problems_with_a_prox_climb, 10);
    // THE REFINEMENT TIER IS EXERCISED IN BOTH POLARITIES BY THE CORPUS, which
    // is what keeps the gate in QpEngine::refine_on_face from being a branch
    // only the hand-built engine fixtures ever drive. OBSERVED: 24 of 27
    // problems take at least one refinement, 12 of 27 have at least one refused
    // (a refusal is not an error -- the caller keeps the certificate the SSN
    // tier already gave it; see SsnCounters).
    EXPECT_GE(problems_with_a_refinement, 18)
        << "the refinement must be exercised by the corpus, not merely reachable";
    EXPECT_GE(problems_with_a_refusal, 5)
        << "and so must its refusal -- a corpus that never refuses cannot detect a gate that "
           "stopped refusing";
}

// =====================================================================
// (a2) THE SECOND-ORDER CORRECTION IS REACHABLE UNDER kSsn, AND IS SEEDED
// FROM THE SSN's OWN SOLUTION -- the coverage assertion the original
// deviation D5 asserted the OPPOSITE of (opus review I-1). D5 said each
// walk-only rescue path "is hot-started off the immediately preceding WALK
// solve"; for the SOC that is factually wrong, because `seed_soc = qs` and
// `qs` may be the SSN's exported QpSolution. The BEHAVIOUR is sound -- the
// walk's seed ingest consumes exactly bound_state/ineq_active/duals, all of
// which the SSN exports under the shared conventions -- and this is GOOD news
// for the SSN-vs-walk comparison's fairness, because it means there is no capability gap to
// disclose: SOC is available in both modes. It is asserted here rather than
// left to the corpus arm's disjunction, which only says the walk COULD have
// run.
// =====================================================================
TEST(SqpSolverSsnMode, TheSecondOrderCorrectionIsReachableUnderKSsnFromAnSsnSeed) {
    using hven::test_support::make_hs;

    auto walk_problem = make_hs(77);
    SqpOptions walk_opts = with_sqp_walk();
    walk_opts.common.max_iterations = 60;
    SqpSolver walk_driver(walk_opts);
    const SqpResult walk = walk_driver.solve(hven::detail::problem_ref(*walk_problem.model),
                                             (*walk_problem.model).start_point());
    ASSERT_EQ(walk.status, SolveStatus::kOptimal);
    ASSERT_GT(walk.counters.soc_steps, 0) << "fixture premise: HS77 takes SOC re-solves";

    auto ssn_problem = make_hs(77);
    SqpSolver ssn_driver(ssn_mode_options());
    const SqpResult ssn = ssn_driver.solve(hven::detail::problem_ref(*ssn_problem.model),
                                           (*ssn_problem.model).start_point());
    ASSERT_EQ(ssn.status, SolveStatus::kOptimal);

    EXPECT_EQ(2, ssn.counters.soc_steps)
        << "OBSERVED. MKL, clang++, Release. SOC is REACHED under kSsn -- a mode in which the "
           "correction were unreachable would report 0 here";
    EXPECT_EQ(0, ssn.counters.diagnostics.ssn.ssn_escapes)
        << "AND THE SEED IS THE SSN's OWN: with no hand-off on this problem, every subproblem "
           "`qs` an SOC re-solve is seeded from came from ssn_result_to_qp_solution";
    EXPECT_GT(ssn.counters.qp_minor_iters, 0)
        << "the SOC re-solves are walk solves and their minors are counted as such";
}

// =====================================================================
// (d) THE ESCAPE ROUTING, on the fixture where getting it wrong is a WRONG
// ANSWER rather than a slow one. See IndefiniteBoxModel's banner.
// =====================================================================
TEST(SqpSolverSsnMode, AnEscapedSubproblemLandsInTheWalkAndStillCertifies) {
    IndefiniteBoxModel model;
    // THE FIXTURE'S OWN PREMISE, asserted rather than assumed: the walk finds
    // the solution by riding negative curvature, and the saddle is a
    // materially different objective -- so "which of the two did we land on"
    // is a question this test can actually answer.
    ASSERT_NEAR(model.f_star(), -1.375, 1e-12);
    ASSERT_NEAR(model.f_saddle(), -0.109375, 1e-12);

    SqpOptions walk_opts = with_sqp_walk();
    SqpSolver walk_driver(walk_opts);
    const SqpResult walk =
        walk_driver.solve(hven::detail::problem_ref(model), (model).start_point());
    ASSERT_EQ(walk.status, SolveStatus::kOptimal);
    ASSERT_NEAR(walk.f, model.f_star(), 1e-12);

    SqpSolver ssn_driver(with_sqp_walk(ssn_mode_options()));
    const SqpResult ssn = ssn_driver.solve(hven::detail::problem_ref(model), (model).start_point());

    // THE ESCAPE HAPPENED. Without it the kernel would have to certify at one
    // of the two roots of F, and the inertia gate is what stops it certifying
    // the wrong one.
    EXPECT_EQ(ssn.counters.diagnostics.ssn.ssn_escapes, 1);
    EXPECT_GT(ssn.counters.diagnostics.ssn.ssn_iters, 0) << "it did real work before giving up";
    EXPECT_EQ(ssn.counters.diagnostics.ssn.ssn_prox_updates, 7)
        << "the full proximal ladder, 1e-6 -> 1e6 in seven rungs, climbed and exhausted";

    // THE WALK TOOK OVER AND FINISHED THE JOB -- and finished it at the SAME
    // cost as the pure-walk arm, which is what "one hand-off, then the walk
    // owns it" means in counters.
    EXPECT_EQ(ssn.counters.qp_minor_iters, walk.counters.qp_minor_iters);
    EXPECT_EQ(ssn.counters.major_iters, walk.counters.major_iters);
    EXPECT_EQ(ssn.status, SolveStatus::kOptimal);
    EXPECT_NEAR(ssn.f, model.f_star(), 1e-12);
    EXPECT_LT((ssn.x - model.x_star()).lpNorm<Eigen::Infinity>(), 1e-12);
    // AND THE NEGATIVE: it is NOT the saddle. This is the assertion the whole
    // fixture exists for -- an implementation that handed the funnel the
    // escaped iterate would land here.
    EXPECT_GT(std::abs(ssn.f - model.f_saddle()), 1.0);
}

// =====================================================================
// (e) AN INFEASIBLE LINEARIZATION UNDER kSsn REACHES THE ELASTIC LADDER.
//
// THE POINT OF THIS ARM IS THE MECHANISM, not just the destination. The SSN
// kernel cannot certify infeasibility -- `SsnEscape::kInfeasibleSuspect` is a
// diagnosis from behaviour and, since the kernel's suspicion test was tuned to trade
// recall for precision, an infeasible subproblem escapes `kNoContraction`/`kBudget` more
// often than it escapes `kInfeasibleSuspect` at all. So the driver does NOT
// route a suspicion to the elastic tier. It routes the ESCAPE to the walk; the
// walk returns its own `QpStatus::kInfeasible` CERTIFICATE; and the elastic
// tier fires on that, exactly as it always has. Same destination, better
// authority -- see sqp_solver.h's THE ROUTING RULE, justification (3).
// =====================================================================
TEST(SqpSolverElastic, InconsistentLinearizationRecoversUnderKSsn) {
    InconsistentLinearizationModel model;
    SqpOptions walk_opts = with_sqp_walk();
    SqpSolver walk_driver(walk_opts);
    const SqpResult walk =
        walk_driver.solve(hven::detail::problem_ref(model), (model).start_point());
    ASSERT_EQ(walk.status, SolveStatus::kOptimal) << "fixture premise (the kWalk arm above)";

    SqpSolver ssn_driver(with_sqp_walk(ssn_mode_options()));
    const SqpResult ssn = ssn_driver.solve(hven::detail::problem_ref(model), (model).start_point());

    // THE SSN TIER ESCAPED on the infeasible subproblem and handed it over.
    EXPECT_EQ(ssn.counters.diagnostics.ssn.ssn_escapes, 1);
    // AND THE LADDER RAN, with the same shape the kWalk arm pins: one
    // activation, and the relaxation never closes, so all six escalations of
    // 1e2 -> 1e8 are spent.
    EXPECT_EQ(ssn.counters.elastic_activations, 1);
    EXPECT_EQ(ssn.counters.diagnostics.elastic_escalations, 6);
    EXPECT_EQ(ssn.counters.elastic_activations, walk.counters.elastic_activations);
    EXPECT_EQ(ssn.counters.diagnostics.elastic_escalations,
              walk.counters.diagnostics.elastic_escalations);

    EXPECT_EQ(ssn.status, SolveStatus::kOptimal);
    EXPECT_EQ(ssn.counters.major_iters, 2);
    EXPECT_NEAR(ssn.x(0), 2.0, 1e-7);
    EXPECT_NEAR(ssn.x(1), 0.0, 1e-7);
    EXPECT_NEAR(ssn.f, 0.0, 1e-12);
}

// =====================================================================
// THE USABILITY GATE, driven directly in both polarities on a hand-built
// SsnResult.
//
// WHY DIRECTLY. Two of the three conjuncts of `ssn_exit_is_a_usable_step` are
// reachable from an NLP fixture (the arms above drive them); the THIRD -- the
// trust-region bound -- provably is not, because ssn_engine.h's own derivation
// says a certifying exit's `tr_violation` is bounded by
// `kSsnComplementarityFactor * fb_tol`. A gate no fixture can drive is either
// dead code or an untested guard; making it a free predicate is what turns it
// into neither. See sqp_solver.h's kSsnTrViolationFactor note.
// =====================================================================
TEST(SqpSolverSsnMode, TheUsabilityGateRefusesEveryEscapeAndAnOutOfRegionCertificate) {
    const double fb_tol = 1e-6;
    SsnResult certifying;
    certifying.status = QpStatus::kOptimal;
    certifying.escape_reason = SsnEscape::kNone;
    certifying.x = Vec::Zero(2);
    certifying.tr_violation = 0.0;
    EXPECT_TRUE(ssn_exit_is_a_usable_step(certifying, fb_tol))
        << "the only exit whose x may be used as a step";

    // ALL FIVE ESCAPES, ENUMERATED. The list is written out rather than
    // looped over a range so that a SIXTH escape added to ssn_engine.h fails
    // to compile this test's switch-free enumeration only by being absent from
    // it -- which is the reminder a future task wants.
    for (const SsnEscape escape :
         {SsnEscape::kBudget, SsnEscape::kSingular, SsnEscape::kNoContraction,
          SsnEscape::kInfeasibleSuspect, SsnEscape::kIndefinite}) {
        SsnResult escaped = certifying;
        escaped.escape_reason = escape;
        EXPECT_FALSE(ssn_exit_is_a_usable_step(escaped, fb_tol))
            << "escape reason " << static_cast<int>(escape)
            << " must route to the walk, like every other";
    }

    // THE STATUS CONJUNCT, on its own: an exit that forgot to set an escape
    // but did not reach kOptimal is still refused.
    SsnResult no_escape_but_not_optimal = certifying;
    no_escape_but_not_optimal.status = QpStatus::kIterationLimit;
    EXPECT_FALSE(ssn_exit_is_a_usable_step(no_escape_but_not_optimal, fb_tol));

    // THE TRUST-REGION CONJUNCT, both sides of its threshold. The bound is
    // 2 * kSsnComplementarityFactor = 3.414... times fb_tol.
    SsnResult inside = certifying;
    inside.tr_violation = kSsnTrViolationFactor * fb_tol * 0.999;
    EXPECT_TRUE(ssn_exit_is_a_usable_step(inside, fb_tol));
    SsnResult outside = certifying;
    outside.tr_violation = kSsnTrViolationFactor * fb_tol * 1.001;
    EXPECT_FALSE(ssn_exit_is_a_usable_step(outside, fb_tol))
        << "a step further outside the region than a certificate permits is not a step; "
           "ssn_engine.h measured an ESCAPED x at 133x-160x the radius";
    // AND THE SCALE-FREENESS OF THE BOUND: it is stated in units of fb_tol,
    // so the same violation that passes at a loose tolerance fails at a tight
    // one. This is what makes the 1e-10 finish safe.
    EXPECT_FALSE(ssn_exit_is_a_usable_step(inside, 1e-10));

    SsnResult non_finite = certifying;
    non_finite.x = Vec::Constant(2, std::numeric_limits<double>::quiet_NaN());
    EXPECT_FALSE(ssn_exit_is_a_usable_step(non_finite, fb_tol));
}

// =====================================================================
// THE 1e-10 FINISH IS REACHABLE FROM A kSsn-CERTIFIED SUBPROBLEM EXACTLY AS
// FROM A WALK-SOLVED ONE -- the phase's global constraint, asserted.
//
// THE MECHANISM, so the assertion is not a coincidence: SqpSolver::ssn_options
// derives the kernel's own `fb_tol` from `SqpOptions::kkt_tol` through
// ssn_engine.h's `ssn_fb_tol_from_kkt_tol`, so tightening the driver's
// tolerance tightens the subproblem kernel with it. A wiring that hard-coded
// `fb_tol` at its 1e-6 default would leave the SSN certifying subproblems four
// orders looser than the driver's own test demands, and the solve would stall
// (or, worse, certify) at the wrong residual.
// =====================================================================
TEST(SqpSolverSsnMode, TheTightFinishIsReachedUnderKSsnExactlyAsUnderTheWalk) {
    using hven::test_support::make_hs;
    using hven::test_support::self_check_kkt;

    for (int number : {7, 76, 40, 79}) {
        SCOPED_TRACE(fmt::format("HS{}", number));
        for (const auto mode : {QpMode::kWalk, QpMode::kSsn}) {
            SCOPED_TRACE(mode == QpMode::kWalk ? "walk" : "ssn");
            auto problem = make_hs(number);
            SqpOptions opts;
            opts.common.optimality_tol = 1e-10;
            opts.common.feasibility_tol = 1e-10;
            opts.common.max_iterations = 60;
            opts.qp_mode = mode;
            SqpSolver driver(with_sqp_walk(opts));
            const SqpResult sol = driver.solve(hven::detail::problem_ref(*problem.model),
                                               (*problem.model).start_point());

            ASSERT_EQ(sol.status, SolveStatus::kOptimal)
                << "the 1e-10 finish must be REACHABLE, not merely requested";
            // Verified against the MODEL, not against the driver's own
            // residual -- the battery's standing rule.
            const test_support::NlpKktResidual r = self_check_kkt(*problem.model, sol, 1e-10);
            EXPECT_LT(r.stationarity, 1e-8);
            EXPECT_LT(r.primal, 1e-9);
            EXPECT_LT(r.complementarity, 1e-8);
            EXPECT_NEAR(sol.f, problem.f_star, 1e-9 * std::max(1.0, std::abs(problem.f_star)));
        }
    }
}

// =====================================================================
// THE ADAPTIVE-mu SCHEDULE IS OFF UNDER kSsn, and ON under kWalk.
//
// Both halves are asserted on the SAME model with the SAME options object, so
// the only difference between the two rows is the mode. `IterationRecord::mu` is
// the schedule's own diagnostic (sqp_solver_types.h) and reports the EFFECTIVE
// dual_mu each trial was solved at, which is exactly the quantity the rule
// is about. See sqp_solver.h's WHY THE ADAPTIVE-mu SCHEDULE IS OFF UNDER kSsn.
// =====================================================================
TEST(SqpSolverSsnMode, TheAdaptiveMuScheduleIsDisabledUnderKSsn) {
    using hven::test_support::make_hs;

    // HS26 IS THE FIXTURE BECAUSE THE SCHEDULE ACTUALLY MOVES ON IT. Measured
    // over the whole corpus with the lever on, `IterationRecord::mu` leaves its
    // 1e-8 default on exactly three problems -- HS26, HS30 and HS77 -- because
    // kAdaptiveMuMax IS QpOptions::dual_regularization's own default, so the schedule is
    // only VISIBLE once a major's residual is small enough to quantize below
    // it. A fixture where mu never moves would assert nothing in either arm.
    auto walk_problem = make_hs(26);
    SqpOptions opts = with_sqp_walk();
    opts.common.max_iterations = 60;
    opts.advanced.adaptive_dual_regularization = true;
    SqpSolver walk_driver(opts);
    const SqpResult walk = walk_driver.solve(hven::detail::problem_ref(*walk_problem.model),
                                             (*walk_problem.model).start_point());
    ASSERT_GT(walk.history.size(), 1u);
    bool walk_mu_ever_differs = false;
    for (const IterationRecord &row : walk.history) {
        if (row.sqp->qp_solved.value_or(false) &&
            row.sqp->regularization_dual.value_or(0.0) != opts.qp.dual_regularization) {
            walk_mu_ever_differs = true;
        }
    }
    EXPECT_TRUE(walk_mu_ever_differs)
        << "fixture premise: with the lever on, the WALK's schedule really does move mu";

    auto ssn_problem = make_hs(26);
    SqpOptions ssn_opts = opts;
    ssn_opts.qp_mode = QpMode::kSsn;
    SqpSolver ssn_driver(ssn_opts);
    const SqpResult ssn = ssn_driver.solve(hven::detail::problem_ref(*ssn_problem.model),
                                           (*ssn_problem.model).start_point());
    ASSERT_EQ(ssn.status, SolveStatus::kOptimal);
    for (const IterationRecord &row : ssn.history) {
        if (row.sqp->qp_solved.value_or(false)) {
            EXPECT_DOUBLE_EQ(row.sqp->regularization_dual.value_or(0.0),
                             ssn_opts.qp.dual_regularization)
                << "THE RULING, PINNED: under kSsn every trial is solved at the caller's own "
                   "dual_mu, walk fall-backs included, and IterationRecord::mu says so";
        }
    }
}

// =====================================================================
// (c) THE PROXIMAL CARRY. Round-trip, gate, and the honest measurement.
//
// **THE LEVER SHIPS OFF, AND THIS TEST IS WHY.** SqpOptions::ssn_prox_carry
// carries a solve's proximal level into the FIRST SSN subproblem of the next
// one. The mechanism works and this test proves it moves the counter it is
// named for. The SWEEP behind the default (sqp_solver_types.h's own note carries the
// full table) says it should not be on: `ssn_prox_updates` falls on 2 of 13
// measured rows, RISES on 1, and is unchanged on 10, while `ssn_escapes` rises
// on 8 of 13 -- i.e. its dominant measured effect is to damp the Newton step
// hard enough that the SSN tier gives up and the WALK does the work. That buys
// factorizations by disabling the kernel Phase 7 exists to use, so it is not a
// default. Recorded here in the same shape as the SSN safeguards' own null result
// (docs/notes/2026-08-07-ssn-safeguards.md section 5): measured, reported, not
// papered over.
// =====================================================================
TEST(SqpSolverSsnMode, TheProximalCarryRoundTripsAndIsGatedOffByDefault) {
    // ONE SOLVE that exhausts the ladder, so there is something to carry.
    IndefiniteBoxModel first;
    SqpSolver first_driver(ssn_mode_options());
    const SqpResult exporter =
        first_driver.solve(hven::detail::problem_ref(first), (first).start_point());
    ASSERT_EQ(exporter.status, SolveStatus::kOptimal);

    // THE EXPORT SIDE IS UNCONDITIONAL -- it does not need the lever, so a
    // caller can measure the carry before deciding to use it.
    EXPECT_TRUE(SqpWarmAccess::state(exporter.sqp_warm_start).has_prox_center);
    EXPECT_DOUBLE_EQ(SqpWarmAccess::state(exporter.sqp_warm_start).prox_sigma, 1e6)
        << "detail::kSsnProxMax -- this subproblem climbed the whole ladder";
    // THE CENTRE IS EMPTY HERE, AND THAT IS THE REPAIR. This
    // fixture's only ladder climb ends in an ESCAPE, and an escaped iterate
    // certifies nothing (ssn_engine.h measures them at 133x-160x the trust
    // region). Before the repair the centre WAS that iterate, sized 2 and
    // shipped under a field documented as "the point it was reached at". The
    // LEVEL still carries -- it is provenance-free -- so nothing the carry is
    // read for is lost. TheCarriedProximalCentreIsNeverAnEscapedIterate has the
    // full statement and the certifying counterpart.
    EXPECT_EQ(SqpWarmAccess::state(exporter.sqp_warm_start).prox_center_x.size(), 0)
        << "the max-sigma subproblem escaped, so there is no certified point to carry";
    EXPECT_EQ(SqpWarmAccess::state(exporter.sqp_warm_start).prox_center_lambda.size(), 0);

    // AND IT IS GATED THE OTHER WAY at the shipped default: a kWalk solve
    // exports nothing at all, so no existing hand-off in this project grows a
    // byte.
    IndefiniteBoxModel walk_model;
    SqpOptions walk_opts = with_sqp_walk();
    SqpSolver walk_driver(walk_opts);
    const SqpResult walk =
        walk_driver.solve(hven::detail::problem_ref(walk_model), (walk_model).start_point());
    EXPECT_FALSE(SqpWarmAccess::state(walk.sqp_warm_start).has_prox_center);
    EXPECT_DOUBLE_EQ(SqpWarmAccess::state(walk.sqp_warm_start).prox_sigma, 0.0);
    EXPECT_EQ(SqpWarmAccess::state(walk.sqp_warm_start).prox_center_x.size(), 0);
}

TEST(SqpSolverSsnMode, TheProximalCarryLeverMovesTheLadderAndIsOffByDefault) {
    using hven::test_support::make_hs;

    // HS27 IS THE CELL THE LEVER MOVES, and it is chosen because it moves the
    // counter it is NAMED for -- `ssn_prox_updates`, 7 -> 0 -- with the
    // trajectory's own shape held fixed (escapes 1 -> 1). That is what makes it
    // a lever test rather than a trajectory comparison.
    //
    // CORRECTED WHAT THIS TEST USED TO CLAIM, and the correction is
    // worth reading before the numbers below. It used to assert that
    // FACTORIZATIONS did not move either (26 -> 26), and offered that as the
    // isolation entitling the prox_updates reading to be attributed to the
    // carry. That equality was an ARTEFACT of a counter defect: an ESCAPED SSN
    // subproblem's factorizations reached no accumulation site at all, so the
    // dominant cost of the carry-OFF arm was invisible. Charged honestly, the
    // lever moves factorizations 56 -> 33 -- and that fall is NOT a win, it is
    // the mechanism this lever ships OFF for, now visible in the counter
    // instead of hidden by it: starting at a large sigma damps the Newton step,
    // the SSN tier stops contracting and hands the subproblem to the WALK, so
    // the carry buys factorizations by doing less of the work Phase 7 exists to
    // move onto that tier.
    auto exporter_problem = make_hs(27);
    SqpSolver exporter_driver(ssn_mode_options());
    const SqpResult exporter =
        exporter_driver.solve(hven::detail::problem_ref(*exporter_problem.model),
                              (*exporter_problem.model).start_point());
    ASSERT_EQ(exporter.status, SolveStatus::kOptimal);
    ASSERT_TRUE(SqpWarmAccess::state(exporter.sqp_warm_start).has_prox_center);
    ASSERT_DOUBLE_EQ(SqpWarmAccess::state(exporter.sqp_warm_start).prox_sigma, 1e6);

    // THE RECEIVING SOLVE. Its warm object is the exporter's, with `x` reset
    // to the published start point so the second solve does REAL WORK rather
    // than converging at the point it was handed (a converged hand-off builds
    // no subproblem, so no ladder can arm and no lever can move).
    auto receiver_problem = make_hs(27);
    hven::detail::SqpWarmState handoff = SqpWarmAccess::state(exporter.sqp_warm_start);
    handoff.x = receiver_problem.model->start_point();

    Index prox_updates[2];
    Index escapes[2];
    Index factorizations[2];
    for (int lever = 0; lever < 2; ++lever) {
        SCOPED_TRACE(lever == 0 ? "carry off (the shipped default)" : "carry on");
        SqpOptions opts = ssn_mode_options();
        opts.advanced.ssn_proximal_carry = lever == 1;
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(*receiver_problem.model),
                                           receiver_problem.model->start_point(),
                                           SqpWarmAccess::wrap(handoff), SolveBudget{});
        ASSERT_EQ(sol.counters.start_level_used, StartLevel::kWarm)
            << "the carry is hash-gated: it is only read at kWarm and above";
        ASSERT_EQ(sol.status, SolveStatus::kOptimal) << "the lever must not cost the certificate";
        prox_updates[lever] = sol.counters.diagnostics.ssn.ssn_prox_updates;
        escapes[lever] = sol.counters.diagnostics.ssn.ssn_escapes;
        factorizations[lever] = sol.counters.factorizations;
    }

    // THE LEVER MOVES, AND IN THE DIRECTION IT IS NAMED FOR.
    EXPECT_EQ(prox_updates[0], 7) << "carry OFF: the ladder is re-climbed from scratch";
    EXPECT_EQ(prox_updates[1], 0)
        << "carry ON: the first subproblem starts at the level the exporting solve reached, so "
           "there is no ladder left to climb";
    EXPECT_LT(prox_updates[1], prox_updates[0]);
    // THE TRAJECTORY'S SHAPE IS HELD FIXED, which is what entitles the reading
    // above to be attributed to the carry rather than to a different path.
    EXPECT_EQ(escapes[0], escapes[1]);
    // AND THE COST MOVES, in the direction the default rests on. See this
    // test's banner for why a fall here is evidence AGAINST the lever.
    EXPECT_EQ(56, factorizations[0]) << "OBSERVED. MKL, clang++, Release. Carry OFF.";
    EXPECT_EQ(33, factorizations[1])
        << "OBSERVED. MKL, clang++, Release. Carry ON -- cheaper, by declining to use the "
           "kernel.";

    // THE DEFAULT IS OFF, asserted as a value rather than left to the header:
    // a solve that never touches the flag reproduces the carry-OFF row.
    SqpOptions shipped = ssn_mode_options();
    EXPECT_FALSE(shipped.advanced.ssn_proximal_carry);
    SqpSolver shipped_driver(shipped);
    const SqpResult shipped_sol = shipped_driver.solve(
        hven::detail::problem_ref(*receiver_problem.model), receiver_problem.model->start_point(),
        SqpWarmAccess::wrap(handoff), SolveBudget{});
    EXPECT_EQ(shipped_sol.counters.diagnostics.ssn.ssn_prox_updates, prox_updates[0]);
}

// THE COUNTER-EXAMPLE, COMMITTED. The lever is not merely unproven, it is
// measurably WRONG on at least one row -- HS15, where turning it on nearly
// doubles the ladder climbs it was supposed to remove. This is the evidence
// the default rests on, so it is a test rather than a sentence in a note.
TEST(SqpSolverSsnMode, TheProximalCarryHasACommittedCounterExample) {
    using hven::test_support::make_hs;

    auto exporter_problem = make_hs(15);
    SqpSolver exporter_driver(ssn_mode_options());
    const SqpResult exporter =
        exporter_driver.solve(hven::detail::problem_ref(*exporter_problem.model),
                              (*exporter_problem.model).start_point());
    ASSERT_TRUE(SqpWarmAccess::state(exporter.sqp_warm_start).has_prox_center);

    auto receiver_problem = make_hs(15);
    hven::detail::SqpWarmState handoff = SqpWarmAccess::state(exporter.sqp_warm_start);
    handoff.x = receiver_problem.model->start_point();

    Index prox_updates[2];
    for (int lever = 0; lever < 2; ++lever) {
        SqpOptions opts = ssn_mode_options();
        opts.advanced.ssn_proximal_carry = lever == 1;
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(*receiver_problem.model),
                                           receiver_problem.model->start_point(),
                                           SqpWarmAccess::wrap(handoff), SolveBudget{});
        ASSERT_EQ(sol.status, SolveStatus::kOptimal);
        prox_updates[lever] = sol.counters.diagnostics.ssn.ssn_prox_updates;
    }
    EXPECT_EQ(prox_updates[0], 7);
    EXPECT_EQ(prox_updates[1], 13);
    EXPECT_GT(prox_updates[1], prox_updates[0])
        << "THE COUNTER-EXAMPLE THE DEFAULT RESTS ON: on this row the carry COSTS ladder "
           "climbs rather than saving them, which is why ssn_proximal_carry ships off";
}

// =====================================================================
// THE LEDGER'S SSN COLUMNS.
// =====================================================================
TEST(SqpSolverSsnMode, TheLedgerCarriesTheSsnColumnsAndTheyAgreeWithTheCounters) {
    Ledger ledger;
    IndefiniteBoxModel model;

    SqpSolver walk_driver{with_sqp_walk()};
    walk_driver.attach_ledger(&ledger, "walk");
    const SqpResult walk =
        walk_driver.solve(hven::detail::problem_ref(model), (model).start_point());

    SqpSolver ssn_driver(ssn_mode_options());
    ssn_driver.attach_ledger(&ledger, "ssn");
    const SqpResult ssn = ssn_driver.solve(hven::detail::problem_ref(model), (model).start_point());

    ASSERT_EQ(ledger.sqp_records().size(), 2u);
    const SqpSolveRecord &walk_rec = ledger.sqp_records()[0];
    const SqpSolveRecord &ssn_rec = ledger.sqp_records()[1];

    // A kWalk ROW READS ZERO IN ALL THREE, which is what makes these columns
    // additive rather than a change to any existing ledger row.
    EXPECT_EQ(walk_rec.ssn_iters, 0);
    EXPECT_EQ(walk_rec.ssn_bulk_flips, 0);
    EXPECT_EQ(walk_rec.ssn_escapes, 0);
    EXPECT_EQ(walk_rec.counters.diagnostics.ssn.ssn_iters, 0);

    // A kSsn ROW CARRIES THE WORK, and the flat columns are exactly the nested
    // ones -- they are copied in the same statement list, so a drift between
    // them is a code change, not a measurement.
    EXPECT_EQ(ssn_rec.ssn_iters, ssn.counters.diagnostics.ssn.ssn_iters);
    EXPECT_EQ(ssn_rec.ssn_bulk_flips, ssn.counters.diagnostics.ssn.ssn_bulk_flips);
    EXPECT_EQ(ssn_rec.ssn_escapes, ssn.counters.diagnostics.ssn.ssn_escapes);
    EXPECT_EQ(ssn_rec.ssn_iters, ssn_rec.counters.diagnostics.ssn.ssn_iters);
    EXPECT_GT(ssn_rec.ssn_iters, 0);
    EXPECT_EQ(ssn_rec.ssn_escapes, 1);
    (void)walk;
}

// =====================================================================
// THE PEAK AGGREGATES BY MAX, THE OTHER FIVE BY SUM.
//
// Driven directly on the aggregation helper, because no NLP fixture can
// distinguish "max" from "sum" without also being a claim about which
// subproblem held the peak -- and that would pin a trajectory to test an
// accumulator.
// =====================================================================
TEST(SqpSolverSsnMode, CounterAggregationSumsFiveFieldsAndPeaksTheSixth) {
    SsnCounters total;
    SsnCounters a;
    a.ssn_iters = 3;
    a.ssn_bulk_flips = 2;
    a.ssn_backtracks = 5;
    a.ssn_prox_updates = 1;
    a.ssn_escapes = 1;
    a.ssn_uncertain_peak = 7;
    SsnCounters b;
    b.ssn_iters = 4;
    b.ssn_bulk_flips = 1;
    b.ssn_backtracks = 6;
    b.ssn_prox_updates = 2;
    b.ssn_escapes = 0;
    b.ssn_uncertain_peak = 4;

    accumulate_ssn_counters(total, a);
    accumulate_ssn_counters(total, b);

    EXPECT_EQ(total.ssn_iters, 7);
    EXPECT_EQ(total.ssn_bulk_flips, 3);
    EXPECT_EQ(total.ssn_backtracks, 11);
    EXPECT_EQ(total.ssn_prox_updates, 3);
    EXPECT_EQ(total.ssn_escapes, 1);
    EXPECT_EQ(total.ssn_uncertain_peak, 7)
        << "a PEAK aggregates by max: the sum of two peaks is not the peak of the union, and is "
           "not a total of anything either";
}

// =====================================================================
// THE ESCAPE-REASON CENSUS PARTITIONS THE
// ESCAPE COUNT.
//
// The census is only worth having if it is EXHAUSTIVE and DISJOINT: six
// buckets that sum to `ssn_escapes`, on every solve, at every scale. That is
// the property `bench/bench_corpus.cpp`'s reader enforces on every artifact
// row it scores, and the property that makes a mislabel visible rather than
// inferred (the two G4 watch items -- the 0.55% false-`kInfeasible` rate and
// the kNoContraction/kBudget mislabel of genuine infeasibles).
//
// Asserted on a REAL escaping solve, not a synthetic counter struct, because
// the failure this guards against is a WRITE SITE that forgot to update the
// census -- which no accumulator test can see.
// =====================================================================
TEST(SqpSolverSsnMode, TheEscapeReasonCensusPartitionsTheEscapeCount) {
    const auto census_sum = [](const SsnCounters &c) {
        return c.ssn_escape_budget + c.ssn_escape_singular + c.ssn_escape_no_contraction +
               c.ssn_escape_infeasible_suspect + c.ssn_escape_indefinite +
               c.ssn_escape_gate_refused;
    };

    // (1) THE ESCAPING FIXTURE. IndefiniteBoxModel exhausts the proximal
    // ladder and hands off; the escape is real and is asserted by
    // AnEscapedSubproblemLandsInTheWalkAndStillCertifies above.
    {
        IndefiniteBoxModel model;
        SqpSolver driver(with_sqp_walk(ssn_mode_options()));
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
        ASSERT_EQ(sol.status, SolveStatus::kOptimal);
        ASSERT_EQ(sol.counters.diagnostics.ssn.ssn_escapes, 1) << "the fixture's own premise";
        EXPECT_EQ(census_sum(sol.counters.diagnostics.ssn),
                  sol.counters.diagnostics.ssn.ssn_escapes)
            << "the six buckets must partition the total";
        // AND IT IS THE RIGHT BUCKET. The ladder ran 1e-6 -> 1e6 and
        // exhausted, which ssn_engine.h reports as kNoContraction -- so this
        // also pins that the census records the MECHANISM, not just a count.
        EXPECT_EQ(sol.counters.diagnostics.ssn.ssn_escape_no_contraction, 1);
        EXPECT_EQ(sol.counters.diagnostics.ssn.ssn_escape_gate_refused, 0)
            << "the kernel escaped on its own; the driver's usability gate was not the refuser";
    }

    // (2) A NON-ESCAPING SOLVE: every bucket is zero, and so is the total.
    // Guards the opposite error -- a census that counts something on a clean
    // run would make every corpus row look like a hand-off.
    {
        const HsProblem hs = make_hs(1);
        SqpSolver driver(with_sqp_walk(ssn_mode_options()));
        const SqpResult sol =
            driver.solve(hven::detail::problem_ref(*hs.model), (*hs.model).start_point());
        ASSERT_EQ(sol.status, SolveStatus::kOptimal);
        ASSERT_EQ(sol.counters.diagnostics.ssn.ssn_escapes, 0) << "the fixture's own premise";
        EXPECT_EQ(census_sum(sol.counters.diagnostics.ssn), 0);
    }

    // (3) THE SIXTH BUCKET HAS NO SsnEscape VALUE BEHIND IT, and is therefore
    // the one the engine cannot write. Driven on the aggregation helper, which
    // is the only driver-scale surface that folds it.
    {
        SsnCounters total;
        SsnCounters one;
        one.ssn_escapes = 1;
        one.ssn_escape_gate_refused = 1;
        accumulate_ssn_counters(total, one);
        accumulate_ssn_counters(total, one);
        EXPECT_EQ(total.ssn_escapes, 2);
        EXPECT_EQ(census_sum(total), 2);
        EXPECT_EQ(total.ssn_escape_gate_refused, 2);
    }
}

// =====================================================================
// THE SSN START IS BUILT FROM THE WALK'S OWN SEED, and drops exactly one
// thing: the primal.
// =====================================================================
// A boxed subproblem of n variables (every side present) for the seeding tests; the
// seeding function reads only n() and the bounds.
QpProblem seeding_box_qp(Index n) {
    QpProblem qp;
    qp.H.resize(n, n);
    qp.g = Vec::Zero(n);
    qp.Ae.resize(0, n);
    qp.be = Vec(0);
    qp.Ai.resize(0, n);
    qp.bi = Vec(0);
    qp.lower = Vec::Constant(n, -1.0);
    qp.upper = Vec::Constant(n, 1.0);
    return qp;
}

TEST(SqpSolverSsnMode, TheSsnStartMirrorsTheWalkSeedButNeverItsPrimal) {
    QpSolution seed;
    seed.x = Vec::Constant(3, 9.0); // the remembered STEP -- must not be read
    seed.lambda_e = Vec::Constant(1, 2.5);
    seed.lambda_i = Vec::Constant(2, 0.75);
    // Every price here is one the start contract carries (a lower price at kAtLower, an
    // upper one at kFixed, none at kFree), so the mirror is exact.
    seed.z = Vec(3);
    seed.z << 1.5, 0.0, -1.5;
    seed.bound_state = {BoundState::kAtLower, BoundState::kFree, BoundState::kFixed};
    seed.ineq_active = {true, false};

    const SsnStart start = ssn_start_from_qp_seed(&seed, seeding_box_qp(3));
    EXPECT_EQ(start.x.size(), 0)
        << "THE RULE: the subproblem is in STEP variables and the trust region centres on p = 0, "
           "so a remembered step is never read -- the same reason every walk seeding site zeroes "
           "seed.x";
    EXPECT_EQ(start.lambda_e, seed.lambda_e);
    EXPECT_EQ(start.lambda_i, seed.lambda_i);
    EXPECT_EQ(start.z, seed.z);
    EXPECT_EQ(start.activity_hint.ineq, seed.ineq_active);
    EXPECT_EQ(start.activity_hint.bounds, seed.bound_state);
    EXPECT_EQ(start.prox_center_x.size(), 0);

    // A NULL SEED IS THE COLD START, which ssn_engine.h reads as "zero of the
    // right size" in every block.
    const SsnStart cold = ssn_start_from_qp_seed(nullptr, seeding_box_qp(3));
    EXPECT_TRUE(cold.activity_hint.empty());
    EXPECT_EQ(cold.x.size(), 0);
    EXPECT_EQ(cold.lambda_i.size(), 0);
}

// A SEED BLOCK WITH A NON-FINITE ENTRY STARTS COLD: the seed can be a failed answer, and the SSN
// engine refuses a non-finite start block by throwing. Each block is judged on its own; the
// activity hints are carried as they are.
TEST(SqpSolverSsnMode, ANonFiniteSeedBlockStartsCold) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    QpSolution seed;
    seed.lambda_e = Vec::Constant(1, nan);
    seed.lambda_i = Vec::Constant(2, 0.75);
    seed.z = Vec(3);
    seed.z << std::numeric_limits<double>::infinity(), 0.0, 0.0;
    seed.bound_state = {BoundState::kAtLower, BoundState::kFree, BoundState::kFree};
    seed.ineq_active = {true, false};

    const SsnStart start = ssn_start_from_qp_seed(&seed, seeding_box_qp(3));
    EXPECT_EQ(start.lambda_e.size(), 0) << "the NaN block is cold";
    EXPECT_EQ(start.z.size(), 0) << "the infinite block is cold";
    EXPECT_EQ(start.lambda_i, seed.lambda_i) << "a finite block is carried";
    EXPECT_EQ(start.activity_hint.ineq, seed.ineq_active);
    EXPECT_EQ(start.activity_hint.bounds, seed.bound_state);
}

// =====================================================================
// THE BOUND-PRICE PROJECTION (docs/notes/2026-12-ssn-start-price.md).
// A seeded price is read under the seed's own working set: wrong-signed for the
// side bound_state names -> 0; on a side the QP does not have -> 0; else kept.
// ONE rule (project_seeded_bound_prices) serves both consumers of a walk's z:
// the SSN start and the IPQP disproval seed. The tables below run the FULL
// Cartesian product bound_state x sign{-,0,+} x lower present x upper present.
// =====================================================================
struct PriceCase {
    BoundState bs;
    double z;
    bool has_lower;
    bool has_upper;
    double want;
};

// The oracle, written as the rule reads, independent of the implementation's shape.
double expected_projected_price(BoundState bs, double z, bool has_lower, bool has_upper) {
    if (z > 0.0) { // prices the LOWER side
        const bool wrong_signed = bs == BoundState::kAtUpper;
        return (has_lower && !wrong_signed) ? z : 0.0;
    }
    if (z < 0.0) { // prices the UPPER side
        const bool wrong_signed = bs == BoundState::kAtLower;
        return (has_upper && !wrong_signed) ? z : 0.0;
    }
    return 0.0;
}

std::vector<PriceCase> full_price_product() {
    std::vector<PriceCase> cases;
    for (const BoundState bs :
         {BoundState::kFree, BoundState::kAtLower, BoundState::kAtUpper, BoundState::kFixed}) {
        for (const double z : {-2.5, 0.0, 2.5}) {
            for (const bool hl : {false, true}) {
                for (const bool hu : {false, true}) {
                    cases.push_back({bs, z, hl, hu, expected_projected_price(bs, z, hl, hu)});
                }
            }
        }
    }
    return cases;
}

// One variable per case; a genuine l == u variable (kFixed) is the extra pair at the
// end, so the fixed-bound state is exercised on a real fixed variable and not only on
// the l = -1 < u = 1 box the other rows use.
struct PriceTable {
    QpProblem qp;
    QpSolution seed;
    std::vector<double> want;
};

PriceTable make_price_table() {
    const double inf = std::numeric_limits<double>::infinity();
    std::vector<PriceCase> cases = full_price_product();
    cases.push_back({BoundState::kFixed, 2.0, true, true, 2.0});
    cases.push_back({BoundState::kFixed, -2.0, true, true, -2.0});
    PriceTable t;
    const Index n = static_cast<Index>(cases.size());
    t.qp = seeding_box_qp(n);
    t.seed.z = Vec(n);
    t.seed.bound_state.resize(cases.size());
    for (Index j = 0; j < n; ++j) {
        const PriceCase &c = cases[static_cast<std::size_t>(j)];
        t.qp.lower(j) = c.has_lower ? -1.0 : -inf;
        t.qp.upper(j) = c.has_upper ? 1.0 : inf;
        t.seed.z(j) = c.z;
        t.seed.bound_state[static_cast<std::size_t>(j)] = c.bs;
        t.want.push_back(c.want);
    }
    // The genuine fixed variables are the last two.
    for (Index j = n - 2; j < n; ++j) {
        t.qp.lower(j) = 0.5;
        t.qp.upper(j) = 0.5;
    }
    return t;
}

TEST(SqpSolverSsnMode, TheSsnStartProjectsEveryPriceTheStartContractCannotCarry) {
    const PriceTable t = make_price_table();
    ASSERT_EQ(t.seed.z.size(), 4 * 3 * 2 * 2 + 2);
    const Index n = t.seed.z.size();
    const SsnStart start = ssn_start_from_qp_seed(&t.seed, t.qp);
    ASSERT_EQ(start.z.size(), n);
    for (Index j = 0; j < n; ++j) {
        EXPECT_EQ(start.z(j), t.want[static_cast<std::size_t>(j)]) << "case " << j;
    }
    // The hint itself is carried verbatim: the projection edits prices, never activity.
    EXPECT_EQ(start.activity_hint.bounds, t.seed.bound_state);

    // WITHOUT A HINT the sign alone names the side, and only presence decides.
    QpSolution unhinted = t.seed;
    unhinted.bound_state.clear();
    const SsnStart bare = ssn_start_from_qp_seed(&unhinted, t.qp);
    for (Index j = 0; j < n; ++j) {
        const double z = t.seed.z(j);
        const bool present = z > 0.0 ? t.qp.has_lower(j) : t.qp.has_upper(j);
        EXPECT_EQ(bare.z(j), present ? z : 0.0) << "unhinted case " << j;
    }

    // A z of the wrong size is passed through untouched for the engine's own size check,
    // even where a right-sized one would have been projected (variable 0 has no upper side).
    QpProblem one_qp = seeding_box_qp(1);
    one_qp.upper(0) = std::numeric_limits<double>::infinity();
    QpSolution mis;
    mis.z = Vec::Constant(2, -1.0);
    mis.bound_state = {BoundState::kFree};
    EXPECT_EQ(ssn_start_from_qp_seed(&mis, one_qp).z, mis.z);
}

// The QP's own absent-bound threshold decides presence, not the raw value, and BOTH
// sides read it: a finite bound at or beyond infinite_bound is absent, the next double
// inside it is present. Each exact boundary is probed through the shared projection.
TEST(SqpSolverSsnMode, ThePresenceThresholdIsTheQpsInfiniteBoundOnBothSides) {
    const double big = 1e20;
    const double inside = std::nextafter(big, 0.0);
    QpProblem qp = seeding_box_qp(4);
    qp.infinite_bound = big;
    // v0: upper exactly at the threshold (absent); v1: just inside it (present);
    // v2: lower exactly at -threshold (absent); v3: just inside it (present).
    qp.upper(0) = big;
    qp.upper(1) = inside;
    qp.lower(2) = -big;
    qp.lower(3) = -inside;
    QpSolution seed;
    seed.z = Vec(4);
    seed.z << -1.0, -1.0, 1.0, 1.0;
    seed.bound_state = {BoundState::kFree, BoundState::kFree, BoundState::kFree, BoundState::kFree};
    ASSERT_FALSE(qp.has_upper(0));
    ASSERT_TRUE(qp.has_upper(1));
    ASSERT_FALSE(qp.has_lower(2));
    ASSERT_TRUE(qp.has_lower(3));
    const SsnStart start = ssn_start_from_qp_seed(&seed, qp);
    EXPECT_EQ(start.z(0), 0.0);
    EXPECT_EQ(start.z(1), -1.0);
    EXPECT_EQ(start.z(2), 0.0);
    EXPECT_EQ(start.z(3), 1.0);

    QpSolution cert = seed;
    cert.lambda_e = Vec(0);
    cert.lambda_i = Vec(0);
    const IpqpSeed d = build_ipqp_disproval_seed(cert, qp);
    EXPECT_EQ(d.zu(0), 0.0);
    EXPECT_EQ(d.zu(1), 1.0);
    EXPECT_EQ(d.zl(2), 0.0);
    EXPECT_EQ(d.zl(3), 1.0);
}

// THE IPQP DISPROVAL SEED reads the SAME rule: a walk's certified z is split into
// (zl, zu), and a price the projection drops must reach NEITHER block -- in particular a
// negative price at a kAtLower variable (kept by the walk when within optimality_tol)
// must not become an upper-bound multiplier.
TEST(SqpSolverSsnMode, TheIpqpDisprovalSeedSplitsOnlyPricesTheProjectionKeeps) {
    PriceTable t = make_price_table();
    const Index n = t.seed.z.size();
    t.seed.lambda_e = Vec(0);
    t.seed.lambda_i = Vec(0);
    const IpqpSeed d = build_ipqp_disproval_seed(t.seed, t.qp);
    ASSERT_EQ(d.zl.size(), n);
    ASSERT_EQ(d.zu.size(), n);
    for (Index j = 0; j < n; ++j) {
        const double w = t.want[static_cast<std::size_t>(j)];
        EXPECT_EQ(d.zl(j), std::max(w, 0.0)) << "case " << j;
        EXPECT_EQ(d.zu(j), std::max(-w, 0.0)) << "case " << j;
    }
    EXPECT_EQ(d.grade, IpqpRestartGrade::kBaseWarm);
    EXPECT_EQ(d.mu, 0.0);
    EXPECT_EQ(d.x, Vec::Zero(n));

    // Unhinted: sign + presence only.
    QpSolution unhinted = t.seed;
    unhinted.bound_state.clear();
    const IpqpSeed u = build_ipqp_disproval_seed(unhinted, t.qp);
    for (Index j = 0; j < n; ++j) {
        const double z = t.seed.z(j);
        const bool present = z > 0.0 ? t.qp.has_lower(j) : t.qp.has_upper(j);
        EXPECT_EQ(u.zl(j), (z > 0.0 && present) ? z : 0.0) << "unhinted case " << j;
        EXPECT_EQ(u.zu(j), (z < 0.0 && present) ? -z : 0.0) << "unhinted case " << j;
    }

    // A z of the wrong size has no price to carry: zeros, as before.
    QpSolution mis = t.seed;
    mis.z = Vec::Constant(2, -1.0);
    const IpqpSeed m = build_ipqp_disproval_seed(mis, t.qp);
    EXPECT_EQ(m.zl, Vec::Zero(n));
    EXPECT_EQ(m.zu, Vec::Zero(n));
}

// THE TWO NAMED REGRESSIONS (review finding 1): the within-tolerance wrong-signed price
// a walk keeps on a one-sided variable. Lower-only: kAtLower with z = -1e-7 used to
// become zu = 1e-7 on a variable with NO upper bound; upper-only is the mirror.
TEST(SqpSolverSsnMode, TheIpqpDisprovalSeedNeverPricesAnAbsentSideFromAWrongSignedPrice) {
    const double inf = std::numeric_limits<double>::infinity();
    QpProblem qp = seeding_box_qp(2);
    qp.lower(0) = 0.0;
    qp.upper(0) = inf; // lower-only
    qp.lower(1) = -inf;
    qp.upper(1) = 0.0; // upper-only
    QpSolution cert;
    cert.lambda_e = Vec(0);
    cert.lambda_i = Vec(0);
    cert.z = Vec(2);
    cert.z << -1e-7, 1e-7;
    cert.bound_state = {BoundState::kAtLower, BoundState::kAtUpper};
    const IpqpSeed d = build_ipqp_disproval_seed(cert, qp);
    EXPECT_EQ(d.zu(0), 0.0) << "lower-only variable: a wrong-signed price must not price the "
                               "absent upper bound";
    EXPECT_EQ(d.zl(0), 0.0);
    EXPECT_EQ(d.zl(1), 0.0) << "upper-only variable: a wrong-signed price must not price the "
                               "absent lower bound";
    EXPECT_EQ(d.zu(1), 0.0);
}

// REVIEW FINDING 3: THE IPQP -> SSN CALL SITE NEVER NEEDS THE PROJECTION. The IPQP tier
// exports sign-consistent prices (ipqp_engine.cpp: z = zl at kAtLower, -zu at kAtUpper,
// both only on a side the QP has, and 0 at kFree), so the start built from an IPQP result
// equals the result's own z. If the projection ever fired there it would be masking an
// IPQP export regression. Pinned on result fixtures that put variables on each side, on
// an absent side and inside a trust region.
TEST(SqpSolverSsnMode, AnIpqpResultsPricesAreSignConsistentSoTheSsnStartLeavesThemUntouched) {
    const double inf = std::numeric_limits<double>::infinity();
    QpProblem qp;
    const Index n = 5;
    qp.H = Eigen::MatrixXd::Identity(n, n).sparseView();
    qp.g = Vec(n);
    qp.g << 1.0, -1.0, -5.0, 5.0, 0.3;
    qp.Ae.resize(0, n);
    qp.be = Vec(0);
    qp.Ai.resize(0, n);
    qp.bi = Vec(0);
    qp.lower = Vec(n);
    qp.lower << 0.0, -inf, 0.0, -1.0, -inf;
    qp.upper = Vec(n);
    qp.upper << inf, 0.0, 1.0, 1.0, inf;
    // A second QP with a coupling inequality (x0 + x2 <= 0.5) so an inequality price exists.
    QpProblem coupled = qp;
    coupled.Ai.resize(1, n);
    coupled.Ai.insert(0, 0) = 1.0;
    coupled.Ai.insert(0, 2) = 1.0;
    coupled.bi = Vec::Constant(1, 0.5);

    int fixtures_with_prices = 0;
    for (const QpProblem *p : {&qp, &coupled}) {
        for (const double radius : {inf, 0.2}) {
            QpSolveOverrides ov;
            if (std::isfinite(radius)) {
                ov.trust_region_radius = radius;
            }
            IpqpEngine tier(QpOptions{});
            const IpqpResult r = tier.solve(*p, nullptr, IpqpOptions{}, ov);
            ASSERT_EQ(r.status, QpStatus::kOptimal) << "fixture premise, radius " << radius;
            ASSERT_EQ(r.z.size(), n);
            ASSERT_EQ(r.bound_state.size(), static_cast<std::size_t>(n));
            for (Index j = 0; j < n; ++j) {
                const BoundState bs = r.bound_state[static_cast<std::size_t>(j)];
                if (bs == BoundState::kAtLower) {
                    EXPECT_GE(r.z(j), 0.0) << "j=" << j << " radius " << radius;
                } else if (bs == BoundState::kAtUpper) {
                    EXPECT_LE(r.z(j), 0.0) << "j=" << j << " radius " << radius;
                } else if (bs == BoundState::kFree) {
                    EXPECT_EQ(r.z(j), 0.0) << "j=" << j << " radius " << radius;
                }
                if (r.z(j) > 0.0) {
                    EXPECT_TRUE(p->has_lower(j));
                }
                if (r.z(j) < 0.0) {
                    EXPECT_TRUE(p->has_upper(j));
                }
            }
            const QpSolution grade = ipqp_result_to_qp_solution(r, hven::detail::QpExperimental{});
            const SsnStart start = ssn_start_from_qp_seed(&grade, *p);
            EXPECT_EQ(start.z, r.z) << "the projection fired on an IPQP export, radius " << radius;
            if (r.z.cwiseAbs().maxCoeff() > 0.0) {
                ++fixtures_with_prices;
            }
        }
    }
    EXPECT_GE(fixtures_with_prices, 2) << "fixture premise: the exports carry real bound prices";
}

// THE DEFECT, END TO END AT THE ENGINE BOUNDARY: a walk capped mid-solve keeps a
// wrong-signed price on a bound still in its working set (test_walk_engine.cpp's
// QpEngineExportInvariant pins that this price is kept), the variable has no upper
// bound, and the SSN start built from that seed used to be refused with
// "start.z(1) = ... prices variable 1's UPPER bound, but that bound is absent". The
// same seed through ssn_start_from_qp_seed now starts the SSN and solves the QP; the
// raw z handed to the engine directly is still a caller error.
TEST(SqpSolverSsnMode, ACappedWalksWrongSignedPriceOnALowerOnlyVariableStartsTheSsn) {
    const double inf = std::numeric_limits<double>::infinity();
    QpProblem qp;
    qp.H = Eigen::MatrixXd::Identity(2, 2).sparseView();
    qp.g = Vec::Constant(2, -0.5);
    qp.Ae.resize(0, 2);
    qp.be = Vec(0);
    qp.Ai.resize(0, 2);
    qp.bi = Vec(0);
    qp.lower = Vec::Zero(2);
    qp.upper = Vec::Constant(2, inf);

    QpSolution pinned;
    pinned.status = QpStatus::kOptimal;
    pinned.x = Vec::Zero(2);
    pinned.lambda_e = Vec(0);
    pinned.lambda_i = Vec(0);
    pinned.z = Vec::Zero(2);
    pinned.bound_state = {BoundState::kAtLower, BoundState::kAtLower};
    pinned.tr_active = {false, false};
    pinned.ineq_active = {};
    QpOptions wopts;
    wopts.max_iterations = 1;
    const QpSolution seed =
        QpEngine(wopts, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{})
            .solve(qp, pinned);
    ASSERT_EQ(seed.status, QpStatus::kIterationLimit) << "the fixture must reach the capped exit";
    ASSERT_EQ(seed.bound_state[1], BoundState::kAtLower);
    ASSERT_LT(seed.z(1), -0.4) << "the walk keeps the still-pinned variable's wrong-signed price";

    SsnEngine engine(QpOptions{}, 0, hven::linear::DensePolicy::kNever);
    SsnResult res;
    SsnStart raw;
    raw.z = seed.z;
    raw.activity_hint.bounds = seed.bound_state;
    EXPECT_THROW(engine.solve(qp, raw, SsnOptions{}, &res), std::invalid_argument)
        << "a caller-supplied z pricing an absent side stays refused at the engine boundary";

    const SsnStart start = ssn_start_from_qp_seed(&seed, qp);
    EXPECT_EQ(start.z(1), 0.0);
    ASSERT_NO_THROW(engine.solve(qp, start, SsnOptions{}, &res));
    EXPECT_EQ(res.status, QpStatus::kOptimal);
    EXPECT_NEAR(res.x(0), 0.5, 1e-8);
    EXPECT_NEAR(res.x(1), 0.5, 1e-8);
}

// =====================================================================
// THE COUNTER ACCOUNTING RULE, on a fixture where the SSN certifies EVERY
// subproblem: SSN work goes to SqpCounters::diagnostics.ssn and to `factorizations`, and
// NEVER to qp_minor_iters. See ssn_result_to_qp_solution's own note for why
// folding them would corrupt every published figure in this repository.
// =====================================================================
TEST(SqpSolverSsnMode, SsnWorkIsNeverFoldedIntoTheWalksMinorCurrency) {
    using hven::test_support::make_hs;

    // HS14 certifies every subproblem under kSsn with no escape at all
    // (observed: 9 SSN iterations, 0 escapes, 0 backtracks).
    auto problem = make_hs(14);
    SqpSolver driver(ssn_mode_options());
    const SqpResult sol =
        driver.solve(hven::detail::problem_ref(*problem.model), (*problem.model).start_point());

    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    ASSERT_EQ(sol.counters.diagnostics.ssn.ssn_escapes, 0)
        << "fixture premise: the walk never runs here";
    EXPECT_EQ(sol.counters.diagnostics.ssn.ssn_iters, 9);
    EXPECT_EQ(sol.counters.qp_minor_iters, 0)
        << "THE ACCOUNTING RULE: an SSN Newton step is not a walk minor and is never counted as "
           "one -- qp_minor_iters is the currency every published figure in this repository is "
           "quoted in";
    EXPECT_GT(sol.counters.factorizations, 0)
        << "a factorization IS the same physical quantity in both kernels and does carry across";
    for (const IterationRecord &row : sol.history) {
        if (row.sqp->qp_solved.value_or(false)) {
            EXPECT_EQ(row.sqp->qp_minor_iterations.value_or(0), 0);
            EXPECT_GT(row.diagnostics.sqp->qp_factorizations.value_or(0), 0)
                << "the per-major row carries the real cost too";
        }
    }
}

// =====================================================================
// THE PROXIMAL EXPORT ACCUMULATOR IS PER-SOLVE, NOT PER-DRIVER.
//
// It is a MEMBER (make_warm_start is static and solve_impl has a dozen exits,
// so the stamp happens once, in record_solve), which makes "cleared at the top
// of every solve_impl" a real obligation rather than a free property. One
// driver, two solves, and the second must not inherit the first's ladder.
//
// THIS IS THE MUTATION M24 FIXTURE. Without the reset the second solve below
// emits `has_prox_center = true` at sigma 1e6 — a proximal level belonging to a
// DIFFERENT MODEL — and a continuation caller chaining hand-offs off one driver
// would damp a subproblem on evidence from a problem it never solved.
// =====================================================================
TEST(SqpSolverSsnMode, TheProximalExportDoesNotLeakFromOneSolveToTheNext) {
    using hven::test_support::make_hs;

    SqpSolver driver(ssn_mode_options());

    // SOLVE 1: exhausts the ladder, so there is something to leak.
    IndefiniteBoxModel armed;
    const SqpResult first = driver.solve(hven::detail::problem_ref(armed), (armed).start_point());
    ASSERT_EQ(first.status, SolveStatus::kOptimal);
    ASSERT_TRUE(SqpWarmAccess::state(first.sqp_warm_start).has_prox_center) << "fixture premise";
    ASSERT_DOUBLE_EQ(SqpWarmAccess::state(first.sqp_warm_start).prox_sigma, 1e6);

    // SOLVE 2, SAME DRIVER: HS14 certifies every subproblem under kSsn with no
    // escape and no ladder at all, so a proximal level on ITS hand-off can only
    // have come from solve 1.
    auto benign = make_hs(14);
    const SqpResult second =
        driver.solve(hven::detail::problem_ref(*benign.model), (*benign.model).start_point());
    ASSERT_EQ(second.status, SolveStatus::kOptimal);
    ASSERT_EQ(second.counters.diagnostics.ssn.ssn_prox_updates, 0)
        << "fixture premise: HS14 arms nothing";

    EXPECT_FALSE(SqpWarmAccess::state(second.sqp_warm_start).has_prox_center)
        << "THE PIN: the accumulator is cleared per solve, so a second solve on the same driver "
           "cannot emit the first solve's proximal level";
    EXPECT_DOUBLE_EQ(SqpWarmAccess::state(second.sqp_warm_start).prox_sigma, 0.0);
    EXPECT_EQ(SqpWarmAccess::state(second.sqp_warm_start).prox_center_x.size(), 0);
    EXPECT_EQ(SqpWarmAccess::state(second.sqp_warm_start).prox_center_lambda.size(), 0);
}

// =====================================================================
// THE SSN's BOUND ACTIVITY REACHES THE HAND-OFF.
//
// `ssn_result_to_qp_solution` copies `bound_state` across, and that export is
// what `seed` (the next major's hint, for BOTH kernels) and
// `make_warm_start`'s `bound_active` are built from. HS30 is the fixture
// because it satisfies three things at once: its optimum x* = (1, 0, 0) sits ON
// its own lower bound in x1, its solve certifies EVERY subproblem under kSsn
// (0 escapes, so the activity can only have come from the SSN kernel), and its
// walk arm is available as the reference the export must reproduce.
//
// THIS IS THE MUTATION M33 FIXTURE. With the export dropped the emitted
// hand-off reports every variable free, and a warm chain off it would re-derive
// an active set it had already paid to identify.
// =====================================================================
TEST(SqpSolverSsnMode, TheSsnBoundActivityReachesTheHandOff) {
    using hven::test_support::make_hs;

    auto walk_problem = make_hs(30);
    SqpOptions walk_opts = with_sqp_walk();
    walk_opts.common.max_iterations = 60;
    SqpSolver walk_driver(walk_opts);
    const SqpResult walk = walk_driver.solve(hven::detail::problem_ref(*walk_problem.model),
                                             (*walk_problem.model).start_point());
    ASSERT_EQ(walk.status, SolveStatus::kOptimal);

    auto ssn_problem = make_hs(30);
    SqpSolver ssn_driver(ssn_mode_options());
    const SqpResult ssn = ssn_driver.solve(hven::detail::problem_ref(*ssn_problem.model),
                                           (*ssn_problem.model).start_point());
    ASSERT_EQ(ssn.status, SolveStatus::kOptimal);
    ASSERT_EQ(ssn.counters.diagnostics.ssn.ssn_escapes, 0)
        << "fixture premise: every subproblem is SSN-certified, so the activity below can only "
           "have come from the SSN export";

    // x1 IS ON ITS LOWER BOUND at the solution -- the fixture's whole premise,
    // asserted from the model rather than assumed.
    ASSERT_EQ(ssn_problem.model->lower()(0), 1.0);
    EXPECT_NEAR(ssn.x(0), 1.0, 1e-8);

    ASSERT_EQ(SqpWarmAccess::state(ssn.sqp_warm_start).bound_active.size(), 3u);
    EXPECT_EQ(SqpWarmAccess::state(ssn.sqp_warm_start).bound_active[0], -1)
        << "THE PIN: the SSN's bound_state export reaches make_warm_start, so the hand-off says "
           "x1 sits at its LOWER bound";
    // AND IT AGREES WITH THE WALK, variable for variable -- the export is the
    // same activity the other kernel identifies, not a second opinion.
    EXPECT_EQ(SqpWarmAccess::state(ssn.sqp_warm_start).bound_active,
              SqpWarmAccess::state(walk.sqp_warm_start).bound_active);
    // THE HAND-OFF IS ALSO USABLE: fed back, it ingests at kWarm and certifies.
    SqpSolver chained(ssn_mode_options());
    const SqpResult again = chained.solve(hven::detail::problem_ref(*ssn_problem.model), ssn.x,
                                          ssn.sqp_warm_start, SolveBudget{});
    EXPECT_EQ(again.counters.start_level_used, StartLevel::kWarm);
    EXPECT_EQ(again.status, SolveStatus::kOptimal);
}

// =====================================================================
// THE RESTORATION SUB-SOLVE STAYS ON THE WALK UNDER kSsn.
//
// THE DEFECT THIS PINS THE REPAIR OF. `SqpOptions ropts = opts_;` copied the
// caller's `qp_mode` into the restoration sub-driver along with everything
// else, so a kSsn solve that entered restoration ran the semismooth kernel
// through the whole phase -- on a wrapper model in (original + slack)
// variables with a subgradient-selector objective that no fixture in this
// repository has ever run that kernel against -- while `sqp_solver.h`'s own
// WHAT IS NOT ROUTED THROUGH SSN note said, and still says, that the phase
// stays on the walk UNCONDITIONALLY. Doc-versus-code, plus a telemetry hole:
// `rs.counters.factorizations` was folded and `rs.counters.ssn` was not, so
// restoration-phase SSN work appeared as cost with no work behind it.
//
// WHY THE COUNTERS ARE PINNED RATHER THAN THE MODE. There is no getter for a
// nested driver's options, so the reset is measured through what it CHANGES.
// With the reset (shipped): 131 SSN iterations, 128 factorizations. Without it
// (the mutant): 140 and 141. Both pinned exactly, so deleting the reset fails
// this test rather than passing quietly.
//
// (The factorization pin also covers a SECOND fix-round repair found while
// writing it: an ESCAPED SSN subproblem's own factorizations reached no
// accumulation site at all, so `SqpCounters::factorizations` under-reported and
// sqp_solver_types.h's documented `ssn_iters <= factorizations` failed outright on
// this very fixture -- 131 against 128. They are charged now; see the
// hand-off's own note.)
// =====================================================================
TEST(SqpSolverSsnMode, RestorationStaysOnTheWalkUnderKSsn) {
    SecondOrderInfeasibleModel model;
    SqpOptions opts = ssn_mode_options(20);
    opts.trust_region_initial = 8.0;
    // The restoration levers at their earlier (non-shipped) values, so the figures below keep
    // measuring the kernel reset alone (at the shipped levers `factorizations` reads 219,
    // observed).
    opts.advanced.restoration_curvature = SqpRestorationCurvature::kModel;
    opts.advanced.max_restoration_entries = 1;
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    // FIXTURE PREMISE, asserted rather than assumed: the phase really runs.
    ASSERT_GE(sol.counters.restoration_iters, 1)
        << "fixture premise: this model reaches the restoration gate";
    ASSERT_GT(sol.counters.diagnostics.ssn.ssn_iters, 0)
        << "and the MAIN loop really runs the SSN kernel";

    EXPECT_EQ(131, sol.counters.diagnostics.ssn.ssn_iters)
        << "OBSERVED. MKL, clang++, Release. THE PIN: this is the MAIN loop's SSN work and "
           "nothing else. A restoration sub-solve left on kSsn adds its own, reading 140.";
    // Declared pin move: 234 -> 218. The walk-side QPs of
    // this solve run fewer passes under the add-site exchange and the
    // zero-motion re-entry rule; ssn_iters (131, the pin this test exists
    // for) does not move. The leaked-mode mutant's 247 was read before the independent
    // working set and was not re-measured.
    EXPECT_EQ(218, sol.counters.factorizations)
        << "OBSERVED. MKL, clang++. The other side of the same reset: the sub-solve's "
           "factorizations ARE folded, so a kernel change inside it moves this too (247 with "
           "the mode leaked in, pre-E2).";
    EXPECT_EQ(5, sol.counters.diagnostics.ssn.ssn_escapes) << "OBSERVED. MKL, clang++, Release.";
    EXPECT_EQ(5, sol.counters.diagnostics.ssn.ssn_refinements)
        << "OBSERVED. MKL, clang++, Release. Reads 6 with the mode leaked into restoration.";
    EXPECT_EQ(8, sol.counters.diagnostics.ssn.ssn_refine_refused)
        << "OBSERVED. MKL, clang++, Release.";
    EXPECT_LE(sol.counters.diagnostics.ssn.ssn_iters, sol.counters.factorizations)
        << "sqp_solver_types.h's own invariant, which the unfolded nested counters used to break";
}

// THE SAME FIXTURE AT THE SHIPPED RESTORATION LEVERS, no seam:
// kModelThenRegularized and max_restoration_entries = 10. The phase's walk subproblems all
// solve on the exact model, so the curvature switch never fires; the entry rule services a
// second request after the resumed loop's accepted steps, and the solve then ends at the
// budget. The figures below pin what the defaults do on this fixture.
TEST(SqpSolverSsnMode, AtTheShippedRestorationLeversThePhaseReEntersWithoutASwitch) {
    SecondOrderInfeasibleModel model;
    SqpOptions opts = ssn_mode_options(20);
    opts.trust_region_initial = 8.0;
    ASSERT_EQ(opts.advanced.restoration_curvature, SqpRestorationCurvature::kModelThenRegularized);
    ASSERT_EQ(opts.advanced.max_restoration_entries, 10);
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
    EXPECT_EQ(0, sol.counters.diagnostics.restoration_curvature_switches)
        << "OBSERVED. MKL, clang++, Release.";
    EXPECT_EQ(2, sol.counters.restoration_entries) << "OBSERVED. MKL, clang++, Release.";
    EXPECT_EQ(2, sol.counters.restoration_iters) << "OBSERVED. MKL, clang++, Release.";
    EXPECT_EQ(131, sol.counters.diagnostics.ssn.ssn_iters)
        << "the MAIN loop's SSN work, as at the pre-RST levers: the phase stays on the walk";
    EXPECT_EQ(219, sol.counters.factorizations) << "OBSERVED. MKL, clang++, Release.";
    EXPECT_EQ(SolveStatus::kIterationLimit, sol.status) << "OBSERVED. MKL, clang++, Release.";
    EXPECT_FALSE(sol.infeasibility_certified);
}

// =====================================================================
// THE PROBE BUDGET SEES SSN WORK.
//
// THE DEFECT THIS PINS THE REPAIR OF. The budget trips on `qp_minor_iters`,
// and an SSN-solved subproblem contributes ZERO to it by design -- so under
// kSsn a budgeted probe could never stop: the probe budget's failed-proposal
// detector, the mechanism Phase 6 named its own priority #1, was silently void
// in the one mode Phase 7 exists to measure. HS1 is the sharpest witness
// available: under kSsn it spends 129 factorizations and exactly ZERO walk
// minors on its way to an answer, so the old currency reads 0 forever.
//
// THE ASSERTION THAT MAKES THIS NON-VACUOUS is `qp_minor_iters == 0` beside
// the stop: the budget was met by work the walk currency cannot see, which is
// precisely the claim.
// =====================================================================
TEST(SqpSolverSsnMode, TheProbeBudgetChargesSsnWorkThatTheWalkCurrencyCannotSee) {
    using hven::test_support::make_hs;

    // (1) FIXTURE PREMISE: unbudgeted, HS1 under kSsn converges and spends no
    // walk minors at all.
    auto premise_problem = make_hs(1);
    SqpSolver premise_driver(with_sqp_walk(ssn_mode_options()));
    const SqpResult premise = premise_driver.solve(
        hven::detail::problem_ref(*premise_problem.model), (*premise_problem.model).start_point());
    ASSERT_EQ(SolveStatus::kOptimal, premise.status);
    ASSERT_EQ(0, premise.counters.qp_minor_iters)
        << "fixture premise: every subproblem is SSN-certified, so the walk never runs";
    ASSERT_GT(premise.counters.factorizations, 20)
        << "and it is not cheap -- there is real work for a budget to see";

    // (2) THE BUDGET NOW STOPS IT. Before the repair this arm reported
    // kOptimal with probe_budget_stops == 0, because the test quantity never
    // left 0.
    auto problem = make_hs(1);
    SqpSolver driver(with_sqp_walk(ssn_mode_options()));
    const SqpResult sol = driver.solve(
        hven::detail::problem_ref(*problem.model), problem.model->start_point(),
        SqpWarmAccess::wrap(hven::detail::SqpWarmState{}), SolveBudget{.max_minor_iterations = 20});

    EXPECT_EQ(SolveStatus::kWorkLimit, sol.status)
        << "THE PROBE BUDGET note's clause 4: a probe stop reports kWorkLimit (kMaxIter "
           "before M8 AP-2 B3's declared relabel), not a best-iterate max-iter exit";
    EXPECT_EQ(1, sol.counters.diagnostics.probe_budget_stops)
        << "and says so in the one field that tells "
           "this exit from an ordinary max_iter one";
    EXPECT_EQ(0, sol.counters.qp_minor_iters)
        << "THE POINT: the walk currency is still 0. The budget was met entirely by SSN "
           "factorizations -- so a budget denominated in minors alone could not have stopped "
           "this solve at all.";
    EXPECT_EQ(27, sol.counters.factorizations)
        << "OBSERVED. MKL, clang++, Release. The budget is checked BETWEEN majors, so the "
           "crossing major's own work is bought (clause 2).";
    EXPECT_EQ(4, sol.counters.major_iters) << "OBSERVED. MKL, clang++, Release.";

    // (2b) A TIGHTER BUDGET STOPS EARLIER, AND THE REFINEMENT'S OWN
    // FACTORIZATION IS PART OF WHAT IT IS SPENDING. At max_minor_iterations = 10 the
    // solve stops one major sooner than it would if only the SSN KERNEL's
    // factorizations were charged and the tier-3 refinement's were not (which
    // reads 3 majors / 19 factorizations).
    auto tight_problem = make_hs(1);
    SqpSolver tight_driver(with_sqp_walk(ssn_mode_options()));
    const SqpResult tight = tight_driver.solve(
        hven::detail::problem_ref(*tight_problem.model), tight_problem.model->start_point(),
        SqpWarmAccess::wrap(hven::detail::SqpWarmState{}), SolveBudget{.max_minor_iterations = 10});
    EXPECT_EQ(1, tight.counters.diagnostics.probe_budget_stops);
    EXPECT_EQ(2, tight.counters.major_iters)
        << "OBSERVED. MKL, clang++, Release. Reads 3 if the refinement's factorization is not "
           "charged.";
    EXPECT_EQ(11, tight.counters.factorizations)
        << "OBSERVED. MKL, clang++, Release. Reads 19 in that case.";
    EXPECT_EQ(2, tight.counters.diagnostics.ssn.ssn_refinements);

    // (3) AND THE WALK SIDE IS UNMOVED. The same budget on the same problem at
    // the shipped default is the pre-existing behaviour, byte for byte -- the
    // charge is written only inside the kSsn branch.
    auto walk_problem = make_hs(1);
    SqpOptions walk_opts;
    walk_opts.common.max_iterations = 60;
    SqpSolver walk_driver(with_sqp_walk(walk_opts));
    const SqpResult walk = walk_driver.solve(
        hven::detail::problem_ref(*walk_problem.model), walk_problem.model->start_point(),
        SqpWarmAccess::wrap(hven::detail::SqpWarmState{}), SolveBudget{.max_minor_iterations = 20});
    EXPECT_EQ(1, walk.counters.diagnostics.probe_budget_stops);
    EXPECT_EQ(21, walk.counters.qp_minor_iters)
        << "OBSERVED. MKL, clang++, Release. kWalk still spends its budget in minors and "
           "crosses it by one.";
}

// =====================================================================
// THE CARRIED PROXIMAL CENTRE IS NEVER AN ESCAPED ITERATE.
//
// THE DEFECT THIS PINS THE REPAIR OF (the stale-state
// class). The centre was stamped in the same statement as the sigma, BEFORE
// the usability gate -- and the subproblem that sets the max sigma is typically
// an EXHAUSTED LADDER, i.e. an ESCAPED solve, whose x ssn_engine.h measures at
// 133x-160x the trust region and whose export certifies nothing. So the
// SqpWarmState interface shipped, on every armed kSsn solve, a centre that was a
// diverged point by construction, under a field documented as "the point it was
// reached at". The centres are unread today (Task-4 deviation D5), which is
// exactly why this had to be repaired before a reader starts trusting them.
//
// BOTH POLARITIES ARE PINNED, because "always empty" would be a repair that
// broke the feature: (a) IndefiniteBoxModel, whose only ladder climb ends in an
// escape, carries the LEVEL and no centre; (b) HS7, whose ladder climbs on a
// subproblem that then CERTIFIES, carries both.
// =====================================================================
TEST(SqpSolverSsnMode, TheCarriedProximalCentreIsNeverAnEscapedIterate) {
    using hven::test_support::make_hs;

    // (a) THE ESCAPED CLIMB. The level carries; the centre does not.
    IndefiniteBoxModel escaped;
    SqpSolver escaped_driver(ssn_mode_options());
    const SqpResult esc =
        escaped_driver.solve(hven::detail::problem_ref(escaped), (escaped).start_point());
    ASSERT_EQ(SolveStatus::kOptimal, esc.status);
    ASSERT_EQ(1, esc.counters.diagnostics.ssn.ssn_escapes)
        << "fixture premise: the ladder is exhausted";
    EXPECT_DOUBLE_EQ(1e6, SqpWarmAccess::state(esc.sqp_warm_start).prox_sigma)
        << "THE LEVEL IS PROVENANCE-FREE and still carries -- an exhausted ladder is exactly "
           "the evidence the carry exists to transmit";
    EXPECT_EQ(0, SqpWarmAccess::state(esc.sqp_warm_start).prox_center_x.size())
        << "THE PIN: pre-repair this was the ESCAPED iterate, sized 2. A centre may only come "
           "from a subproblem the usability gate accepted.";
    EXPECT_EQ(0, SqpWarmAccess::state(esc.sqp_warm_start).prox_center_lambda.size());

    // (b) THE CERTIFYING CLIMB. Both carry, and the centre is a point the
    // trust region could actually have contained.
    auto p = make_hs(7);
    SqpSolver driver(ssn_mode_options());
    const SqpResult sol =
        driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
    ASSERT_EQ(SolveStatus::kOptimal, sol.status);
    ASSERT_TRUE(SqpWarmAccess::state(sol.sqp_warm_start).has_prox_center)
        << "fixture premise: HS7's ladder arms";
    EXPECT_EQ(p.model->n(), SqpWarmAccess::state(sol.sqp_warm_start).prox_center_x.size())
        << "a certifying subproblem DID set the high-water mark, so the centre is real";
    EXPECT_EQ(p.model->me() + p.model->mi(),
              SqpWarmAccess::state(sol.sqp_warm_start).prox_center_lambda.size());
    EXPECT_TRUE(SqpWarmAccess::state(sol.sqp_warm_start).prox_center_x.allFinite());
    // AND IT IS A STEP-SIZED QUANTITY, not a diverged one: the subproblem is in
    // STEP variables under a trust region, so a usable exit's x is bounded by
    // the radius to within the certifying bound. An escaped one is not, which
    // is the whole mechanism.
    EXPECT_LT(SqpWarmAccess::state(sol.sqp_warm_start).prox_center_x.lpNorm<Eigen::Infinity>(), 1.0)
        << "OBSERVED. MKL, clang++, Release. ssn_engine.h measures an ESCAPED iterate at "
           "133x-160x the radius; this is a certifying one.";

    // (c) THE TWO HIGH-WATER MARKS ARE GENUINELY SEPARATE, which is the part a
    // single-mark implementation would get wrong in the OTHER direction. HS33
    // is the row that distinguishes them: its solve-wide max sigma is set by a
    // subproblem the gate refused, and a LATER, LOWER-sigma subproblem
    // certifies. Keying the centre off the solve-wide mark (rather than off its
    // own) would refuse that centre and ship nothing at all here.
    auto split = make_hs(33);
    SqpSolver split_driver(ssn_mode_options());
    const SqpResult split_sol =
        split_driver.solve(hven::detail::problem_ref(*split.model), (*split.model).start_point());
    ASSERT_EQ(SolveStatus::kOptimal, split_sol.status);
    EXPECT_DOUBLE_EQ(1e6, SqpWarmAccess::state(split_sol.sqp_warm_start).prox_sigma)
        << "the LEVEL comes from the ladder";
    EXPECT_EQ(split.model->n(), SqpWarmAccess::state(split_sol.sqp_warm_start).prox_center_x.size())
        << "OBSERVED. MKL, clang++, Release. THE PIN: reads 0 if the centre is keyed off the "
           "solve-wide sigma mark instead of its own.";
}

// THE CENTRE'S HIGH-WATER MARK IS PER SOLVE, like the level's.
//
// A per-driver accumulator that is not cleared between solves leaks: the SECOND
// solve on the same driver would have to BEAT the first solve's centre to stamp
// one at all, and would otherwise export a real level with an empty centre --
// silently, and only on the second and later solves of a reused driver, which
// is exactly the shape continuation drives. Two identical solves on ONE driver
// is the whole test; the second must be indistinguishable from the first.
TEST(SqpSolverSsnMode, TheCentresHighWaterMarkIsClearedBetweenSolves) {
    using hven::test_support::make_hs;

    auto first_problem = make_hs(7);
    auto second_problem = make_hs(7);
    SqpSolver driver(ssn_mode_options()); // ONE driver, two solves

    const SqpResult first = driver.solve(hven::detail::problem_ref(*first_problem.model),
                                         (*first_problem.model).start_point());
    ASSERT_EQ(SolveStatus::kOptimal, first.status);
    ASSERT_EQ(first_problem.model->n(),
              SqpWarmAccess::state(first.sqp_warm_start).prox_center_x.size())
        << "fixture premise: HS7's ladder arms on a subproblem that certifies";

    const SqpResult second = driver.solve(hven::detail::problem_ref(*second_problem.model),
                                          (*second_problem.model).start_point());
    ASSERT_EQ(SolveStatus::kOptimal, second.status);
    EXPECT_DOUBLE_EQ(SqpWarmAccess::state(first.sqp_warm_start).prox_sigma,
                     SqpWarmAccess::state(second.sqp_warm_start).prox_sigma);
    EXPECT_EQ(SqpWarmAccess::state(first.sqp_warm_start).prox_center_x.size(),
              SqpWarmAccess::state(second.sqp_warm_start).prox_center_x.size())
        << "THE PIN: reads 0 on the second solve if the centre's mark is not cleared per "
           "solve, because that solve cannot beat the first's";
    EXPECT_EQ(SqpWarmAccess::state(first.sqp_warm_start).prox_center_x,
              SqpWarmAccess::state(second.sqp_warm_start).prox_center_x)
        << "and it is the SAME point, not merely a nonempty one";
}

// AN ESCAPED SUBPROBLEM'S COST IS CHARGED IN BOTH FIELDS.
//
// On a HAND-OFF the driver's `qs` becomes the WALK's solution, so the escaped
// SSN attempt's own cost reaches no other accumulation path -- it was simply
// LOST, which broke sqp_solver_types.h's documented
// `ssn_iters <= factorizations` outright (131 against 128 on
// RestorationStaysOnTheWalkUnderKSsn). The rule is stated once, in a free
// function, so BOTH fields are assertable rather than only the one the
// driver-scale fixtures happen to exercise sharply.
TEST(SqpSolverSsnMode, TheEscapedSubproblemsCostIsChargedInBothFields) {
    SsnResult res;
    res.factorizations = 7;
    res.symbolic_analyses = 3;

    SqpCounters total;
    total.factorizations = 100;
    total.symbolic_analyses = 40;
    total.qp_minor_iters = 5;

    charge_ssn_subproblem_cost(total, res);

    EXPECT_EQ(107, total.factorizations);
    EXPECT_EQ(43, total.symbolic_analyses)
        << "THE FIELD THE DRIVER-SCALE FIXTURES DO NOT PIN SHARPLY: an SSN solve pays a "
           "phase-11 analysis whenever its KKT pattern changes, and an escaped one pays it "
           "just the same";
    EXPECT_EQ(5, total.qp_minor_iters)
        << "AND MINORS ARE NOT CHARGED, in either direction -- the two kernels do not share a "
           "minor (ssn_result_to_qp_solution's counter-mapping note)";
}

// =====================================================================
// fb_tol TRACKS THE TIGHTER OF THE DRIVER'S
// TWO TOLERANCES.
//
// THE DEFECT THIS PINS THE REPAIR OF. `ssn_options`
// derived the kernel's FB threshold from `kkt_tol` alone. `feas_tol` and
// `kkt_tol` are independent SqpOptions fields, so a caller may set
// feas_tol < kkt_tol -- and then the SSN kept certifying subproblems whose own
// slack could be negative by ~1.71 * kkt_tol, i.e. outside the very feasibility
// bar the driver's convergence test applied to the resulting iterate. Not a
// wrong answer (the model-level gate holds) but a DNF/stall asymmetry against
// kWalk, whose engine reads feas_tol directly.
//
// Driven through the free function, which is where the rule lives, so this is
// a test of the RULE rather than of one driver configuration.
// =====================================================================
TEST(SqpSolverSsnMode, TheSsnFbToleranceTracksTheTighterOfTheDriversTwoTolerances) {
    // (1) THE DEFECT'S OWN CONFIGURATION: feas_tol tighter than kkt_tol.
    EXPECT_DOUBLE_EQ(ssn_fb_tol_from_kkt_tol(1e-10), ssn_fb_tol_for(1e-6, 1e-10))
        << "THE PIN: the tighter of the two wins. Reading kkt_tol alone returns the 1e-6 value "
           "here, which is the defect.";
    EXPECT_LT(ssn_fb_tol_for(1e-6, 1e-10), ssn_fb_tol_for(1e-6, 1e-6))
        << "and it is a MOVE, not a relabelling";

    // (2) THE OTHER DIRECTION IS UNCHANGED, which is what keeps every shipped
    // configuration byte-identical: at the defaults the two are equal, and a
    // LOOSER feas_tol may not loosen the stationarity bar.
    EXPECT_DOUBLE_EQ(ssn_fb_tol_from_kkt_tol(1e-6), ssn_fb_tol_for(1e-6, 1e-6));
    EXPECT_DOUBLE_EQ(ssn_fb_tol_from_kkt_tol(1e-6), ssn_fb_tol_for(1e-6, 1e-3));

    // (3) AND THE DRIVER REACHES 1e-10 THROUGH IT, on the same fixture the
    // tight-finish arm uses -- so the derivation change did not cost the
    // property that arm exists to protect.
    using hven::test_support::make_hs;
    auto p = make_hs(7);
    SqpOptions opts = ssn_mode_options();
    opts.common.optimality_tol = 1e-10;
    opts.common.feasibility_tol = 1e-10;
    SqpSolver driver(opts);
    const SqpResult sol =
        driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
    EXPECT_EQ(SolveStatus::kOptimal, sol.status);
    const test_support::NlpKktResidual r = self_check_kkt(*p.model, sol, 1e-10);
    EXPECT_LT(r.stationarity, 1e-9);
    EXPECT_LT(r.primal, 1e-9);
}

// =====================================================================
// THE FACE-CERTIFICATION LEVER'S DECIDING MEASUREMENT, AS A PIN
// =====================================================================
//
// The research pass (docs/notes/research/
// fable_fb_ssn_globalization_second_pass_claude.md, R5) names its own
// deciding measurement: "HS battery + certified-exit cells: identical
// certificate outcomes at -1 factorization; confirm no residue-set growth."
// This is that measurement, run over all 27 Hock-Schittkowski problems and
// asserted as an IDENTITY rather than as an inequality, because the saving is
// predictable to the unit:
//
//     factorizations(lever on) == factorizations(lever off) - ssn_refinements
//
// -- one per ACCEPTED tier-3 refinement and nothing else. Everything the
// certificate is about is asserted unchanged beside it: status, objective,
// majors, the refinement/refusal split (the "residue set"), the escape count
// and the whole escape-reason census.
//
// **WHY THE IDENTITY AND NOT A BOUND.** A bound would pass for a lever that
// saved a factorization by skipping a refinement, which is the one way this
// change could be cheap and wrong. Pinning the exact arithmetic makes the
// saving attributable: it is the deferred verification, once per accepted
// face solve, and nothing else moved to pay for it.
// ============ MKL-OBSERVED, NOT RE-VERIFIED ON ACCELERATE. ============
TEST(SqpSolverSsnMode, CertifyFromFaceCostsExactlyOneFactorizationPerAcceptedRefinement) {
    using hven::test_support::hs_numbers;
    using hven::test_support::make_hs;

    Index total_saved = 0;
    Index problems_that_saved = 0;
    for (int number : hs_numbers()) {
        SCOPED_TRACE(fmt::format("HS{}", number));

        auto base_problem = make_hs(number);
        SqpSolver base_driver(with_sqp_walk(ssn_mode_options()));
        const SqpResult base = base_driver.solve(hven::detail::problem_ref(*base_problem.model),
                                                 (*base_problem.model).start_point());

        SqpOptions lever_opts = ssn_mode_options();
        lever_opts.advanced.ssn_certify_from_face = true;
        auto lever_problem = make_hs(number);
        SqpSolver lever_driver(with_sqp_walk(lever_opts));
        const SqpResult lever = lever_driver.solve(hven::detail::problem_ref(*lever_problem.model),
                                                   (*lever_problem.model).start_point());

        // 1. THE CERTIFICATE OUTCOME IS IDENTICAL.
        EXPECT_EQ(lever.status, base.status);
        EXPECT_DOUBLE_EQ(lever.f, base.f);
        EXPECT_EQ(lever.counters.major_iters, base.counters.major_iters);
        EXPECT_EQ(lever.counters.qp_minor_iters, base.counters.qp_minor_iters);
        EXPECT_EQ(lever.counters.diagnostics.ssn.ssn_iters,
                  base.counters.diagnostics.ssn.ssn_iters);

        // 2. THE REFUSAL SET DOES NOT GROW -- and in fact does not move.
        EXPECT_EQ(lever.counters.diagnostics.ssn.ssn_refinements,
                  base.counters.diagnostics.ssn.ssn_refinements);
        EXPECT_EQ(lever.counters.diagnostics.ssn.ssn_refine_refused,
                  base.counters.diagnostics.ssn.ssn_refine_refused);
        EXPECT_EQ(lever.counters.diagnostics.ssn.ssn_refine_factorizations,
                  base.counters.diagnostics.ssn.ssn_refine_factorizations);
        EXPECT_EQ(lever.counters.diagnostics.ssn.ssn_refine_neg_duals,
                  base.counters.diagnostics.ssn.ssn_refine_neg_duals);

        // 3. NO ESCAPE IS CREATED OR DESTROYED, census included -- so no
        // certificate was traded for a hand-off.
        EXPECT_EQ(lever.counters.diagnostics.ssn.ssn_escapes,
                  base.counters.diagnostics.ssn.ssn_escapes);
        EXPECT_EQ(lever.counters.diagnostics.ssn.ssn_escape_budget,
                  base.counters.diagnostics.ssn.ssn_escape_budget);
        EXPECT_EQ(lever.counters.diagnostics.ssn.ssn_escape_singular,
                  base.counters.diagnostics.ssn.ssn_escape_singular);
        EXPECT_EQ(lever.counters.diagnostics.ssn.ssn_escape_no_contraction,
                  base.counters.diagnostics.ssn.ssn_escape_no_contraction);
        EXPECT_EQ(lever.counters.diagnostics.ssn.ssn_escape_infeasible_suspect,
                  base.counters.diagnostics.ssn.ssn_escape_infeasible_suspect);
        EXPECT_EQ(lever.counters.diagnostics.ssn.ssn_escape_indefinite,
                  base.counters.diagnostics.ssn.ssn_escape_indefinite);
        EXPECT_EQ(lever.counters.diagnostics.ssn.ssn_escape_gate_refused,
                  base.counters.diagnostics.ssn.ssn_escape_gate_refused);

        // 4. THE SAVING, TO THE UNIT.
        EXPECT_EQ(lever.counters.factorizations,
                  base.counters.factorizations - base.counters.diagnostics.ssn.ssn_refinements)
            << "one factorization per accepted refinement, and nothing else";
        total_saved += base.counters.diagnostics.ssn.ssn_refinements;
        problems_that_saved += base.counters.diagnostics.ssn.ssn_refinements > 0 ? 1 : 0;
    }
    // The battery is a real population for this lever rather than a formality.
    EXPECT_GT(problems_that_saved, 20);
    EXPECT_GT(total_saved, 40);
}

// The lever is INERT AT kWalk in both directions -- there is no SSN subproblem
// for a certificate to be deferred on, so setting it changes nothing at all.
// This is the cheap detector the byte-identity discipline is enforced through.
// ============ MKL-OBSERVED, NOT RE-VERIFIED ON ACCELERATE. ============
TEST(SqpSolverSsnMode, CertifyFromFaceIsInertAtTheWalkDefault) {
    using hven::test_support::make_hs;
    for (int number : {7, 15, 33, 76}) {
        SCOPED_TRACE(fmt::format("HS{}", number));
        auto a_problem = make_hs(number);
        SqpOptions a_opts;
        a_opts.common.max_iterations = 60;
        SqpSolver a_driver(with_sqp_walk(a_opts));
        const SqpResult a = a_driver.solve(hven::detail::problem_ref(*a_problem.model),
                                           (*a_problem.model).start_point());

        auto b_problem = make_hs(number);
        SqpOptions b_opts = a_opts;
        b_opts.advanced.ssn_certify_from_face = true;
        SqpSolver b_driver(with_sqp_walk(b_opts));
        const SqpResult b = b_driver.solve(hven::detail::problem_ref(*b_problem.model),
                                           (*b_problem.model).start_point());

        EXPECT_EQ(b.status, a.status);
        EXPECT_DOUBLE_EQ(b.f, a.f);
        EXPECT_EQ(b.counters.major_iters, a.counters.major_iters);
        EXPECT_EQ(b.counters.qp_minor_iters, a.counters.qp_minor_iters);
        EXPECT_EQ(b.counters.factorizations, a.counters.factorizations);
        EXPECT_EQ(b.counters.diagnostics.ssn.ssn_escapes, a.counters.diagnostics.ssn.ssn_escapes);
    }
}

// =====================================================================
// THE FACE-CERTIFICATION REFUSED-AND-WITHDRAWN PATH PAYS A
// FACTORIZATION AND MUST BE SEEN TO PAY IT
//
// THE DEFECT. With `ssn_certify_from_face` on, the tier-3 face solve is
// hoisted ahead of the driver's usability gate. If it REFUSES and the deferred
// verification it falls back to then WITHDRAWS the certificate, `sres` becomes
// an escape, the gate turns false, and the hand-off branch runs -- where the
// hoisted face solve's own factorization used to reach no counter at all:
// not SqpCounters::factorizations, not `ssn_refine_factorizations`, not
// `ssn_refine_refused`, and not the probe budget. One sparse factorization,
// genuinely paid, invisible. It is the same vanishing-work class already
// closed at the hand-off itself (see sqp_solver.h's note there), and the
// review found it unexercised: zero withdrawals over the 27-problem HS battery
// and all 57 corpus cells, and none anywhere in this suite.
//
// THE FIXTURE, AND WHY IT IS BUILT THE WAY IT IS. Reaching the pair needs a
// subproblem on which (a) the SSN reaches a CERTIFYING exit -- so the
// certificate is deferred rather than escaped in-loop -- at a point whose full
// augmented block is NOT positive definite, so the deferred verdict withdraws,
// and (b) the face solve refuses there too. An INTERIOR SADDLE of an
// indefinite QP satisfies both at once (no row is active, so the face reduced
// Hessian IS the indefinite block the full verification reads), but the
// prox-damped iteration DIVERGES from a saddle along negative curvature, so
// the kernel can only be found sitting at one -- which is why
// SsnEngineLocal.DeferredCertificationWithdrawsTheSaddleCertificate must seed
// the engine there by hand and cannot be reached from a driver.
//
// The gap this fixture drives through is that the driver's convergence test
// and the kernel's FB test are the SAME quantity at a cold iterate but at
// DIFFERENT bars: the driver needs `stationarity <= kkt_tol` while the kernel
// certifies at `||F||inf <= fb_tol == kkt_tol` after taking a step. Placing the
// start point a hair OUTSIDE the driver's bar in the CONVEX coordinate only
// (`eps = kkt_tol * (1 + 1e-6)`, with the concave coordinate exactly
// stationary) gives a major iteration the driver must take, on a QP whose
// damped Newton step lands inside the kernel's bar immediately -- at the
// saddle, where both gates then refuse. Nothing here is a special mode: the
// model is an ordinary NlpModel and the only option set is the lever.
//
// WHAT IS PINNED. The whole cost of the lever on this path is ONE
// factorization, and it is pinned as an identity against the lever-off arm
// with every other column asserted unmoved -- so the test fails if the charge
// is dropped (the defect), if it is double-counted, or if it moves the answer.
// ============ MKL-OBSERVED, NOT RE-VERIFIED ON ACCELERATE. ============
namespace {

// An NLP whose FIRST subproblem is an indefinite QP with an interior saddle a
// single damped Newton step away, and whose start point misses the driver's
// own KKT bar by one part in 1e6 -- see the banner above for why both halves
// are needed. `eps` is the miss.
//
//     min  1/2 x0^2 - x1^2 + eps * x0   on [-1, 1]^2,   x_start = (0, 0)
//
// hess = diag(1, -2) everywhere, so the subproblem is indefinite at every
// iterate and independent of the multipliers (there are no constraints to
// carry any). The ANSWER is unambiguous and is asserted: ride the negative
// curvature to |x1| = 1 for f = -1 - O(eps), never the saddle's f = O(eps^2).
class NearSaddleIndefiniteModel : public NlpModel {
  public:
    explicit NearSaddleIndefiniteModel(double eps) : eps_(eps) {}

    Index n() const override { return 2; }
    Index me() const override { return 0; }
    Index mi() const override { return 0; }

    double eval_f(const Vec &x) const override {
        return 0.5 * x(0) * x(0) - x(1) * x(1) + eps_ * x(0);
    }
    Vec eval_grad(const Vec &x) const override {
        Vec g(2);
        g << x(0) + eps_, -2.0 * x(1);
        return g;
    }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
    }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = obj_scale;
        h.insert(1, 1) = -2.0 * obj_scale;
        h.makeCompressed();
        return h;
    }
    const Vec &lower() const override { return lower_; }
    const Vec &upper() const override { return upper_; }
    Vec start_point() const override { return Vec::Zero(2); }

  private:
    double eps_;
    Vec lower_ = Vec::Constant(2, -1.0);
    Vec upper_ = Vec::Constant(2, 1.0);
};

} // namespace

TEST(SqpSolverSsnMode, ARefusedFaceRefinementIsChargedEvenWhenTheCertificateIsWithdrawn) {
    const SqpOptions base_opts = ssn_mode_options();
    NearSaddleIndefiniteModel model(base_opts.common.optimality_tol * (1.0 + 1e-6));

    SqpSolver base_driver(base_opts);
    const SqpResult base =
        base_driver.solve(hven::detail::problem_ref(model), (model).start_point());

    // THE FIXTURE'S OWN PREMISE, asserted rather than assumed. Without the
    // INDEFINITE escape there is no withdrawal to reach, and this test would
    // silently degrade into a second inertness pin.
    ASSERT_EQ(base.status, SolveStatus::kOptimal);
    ASSERT_EQ(base.counters.diagnostics.ssn.ssn_escape_indefinite, 1)
        << "the SSN must reach a CERTIFYING exit and be refused THERE -- an in-loop escape for "
           "any other reason never defers a certificate";
    ASSERT_EQ(base.counters.diagnostics.ssn.ssn_escapes, 1);
    ASSERT_EQ(base.counters.diagnostics.ssn.ssn_refine_refused, 0)
        << "the shipped arm never reaches tier 3 on this subproblem: the exit is an escape";
    ASSERT_EQ(base.counters.diagnostics.ssn.ssn_refinements, 0);
    // AND THE ANSWER IS THE MINIMIZER, NOT THE SADDLE -- the escape routed to
    // the walk and the walk rode the negative curvature.
    ASSERT_LT(base.f, -0.9) << "f(saddle) is O(eps^2); f(x*) is -1 - O(eps)";

    SqpOptions lever_opts = base_opts;
    lever_opts.advanced.ssn_certify_from_face = true;
    SqpSolver lever_driver(lever_opts);
    const SqpResult lever =
        lever_driver.solve(hven::detail::problem_ref(model), (model).start_point());

    // 1. THE TRAJECTORY IS THE SAME TRAJECTORY. The withdrawal reproduces the
    // shipped verdict, so the subproblem hands off exactly as it did.
    EXPECT_EQ(lever.status, base.status);
    EXPECT_DOUBLE_EQ(lever.f, base.f);
    EXPECT_EQ(lever.counters.major_iters, base.counters.major_iters);
    EXPECT_EQ(lever.counters.qp_minor_iters, base.counters.qp_minor_iters);
    EXPECT_EQ(lever.counters.diagnostics.ssn.ssn_iters, base.counters.diagnostics.ssn.ssn_iters);
    EXPECT_EQ(lever.counters.diagnostics.ssn.ssn_escapes,
              base.counters.diagnostics.ssn.ssn_escapes);
    EXPECT_EQ(lever.counters.diagnostics.ssn.ssn_escape_indefinite,
              base.counters.diagnostics.ssn.ssn_escape_indefinite);
    EXPECT_EQ(lever.counters.diagnostics.ssn.ssn_escape_budget,
              base.counters.diagnostics.ssn.ssn_escape_budget);
    EXPECT_EQ(lever.counters.diagnostics.ssn.ssn_escape_singular,
              base.counters.diagnostics.ssn.ssn_escape_singular);
    EXPECT_EQ(lever.counters.diagnostics.ssn.ssn_escape_gate_refused,
              base.counters.diagnostics.ssn.ssn_escape_gate_refused);
    EXPECT_EQ(lever.counters.diagnostics.ssn.ssn_refinements, 0)
        << "nothing was refined -- it was refused";

    // 2. THE PIN. The lever's whole cost on this path is the hoisted face
    // solve's ONE factorization (QpEngine::refine_on_face pays at most one and
    // reports only its own), and it is VISIBLE. Before the fix all four of
    // these read the base value: the work was paid and then vanished.
    EXPECT_EQ(lever.counters.factorizations, base.counters.factorizations + 1)
        << "THE DEFECT: a refused refinement followed by a withdrawn certificate charged nothing";
    EXPECT_EQ(lever.counters.diagnostics.ssn.ssn_refine_refused,
              base.counters.diagnostics.ssn.ssn_refine_refused + 1)
        << "the refusal happened and must be counted as one";
    EXPECT_EQ(lever.counters.diagnostics.ssn.ssn_refine_factorizations,
              base.counters.diagnostics.ssn.ssn_refine_factorizations + 1)
        << "the instrument's numerator must agree with the total it is read against";
    EXPECT_EQ(lever.counters.diagnostics.ssn.ssn_refine_factorizations,
              lever.counters.factorizations - base.counters.factorizations)
        << "and the two must agree with each other, which is what makes the charge attributable";
}

// The RULE the fix is written as, pinned directly -- so a field the rare
// dynamic above cannot move (eqp_refine_steps is identically 0 out of
// refine_on_face today, see eqp_solve.h) is still falsifiable, and so the
// probe-budget charge -- which no SqpResult column exposes -- is asserted at
// all.
TEST(SqpSolverSsnMode, TheRefusedFaceRefinementChargeIsFiveFieldsAndNoMore) {
    QpSolution refined;
    refined.counters.factorizations = 3;
    refined.counters.diagnostics.eqp_refine_steps = 2;
    refined.counters.minor_iters = 7;       // NOT a walk minor -- must not travel
    refined.counters.symbolic_analyses = 5; // refine_on_face never reports one

    SqpCounters total;
    Index budget_charge = 10;
    charge_refused_face_refinement(total, refined, budget_charge);

    EXPECT_EQ(total.factorizations, 3);
    EXPECT_EQ(total.diagnostics.eqp_refine_steps, 2);
    EXPECT_EQ(total.diagnostics.ssn.ssn_refine_factorizations, 3);
    EXPECT_EQ(total.diagnostics.ssn.ssn_refine_refused, 1)
        << "one refusal, not one per factorization";
    EXPECT_EQ(budget_charge, 13) << "the probe budget sees the work the driver paid";

    // The three that must NOT move. `minor_iters` is the one that would
    // corrupt every published figure in this repository (see
    // ssn_result_to_qp_solution's counter-mapping note); `ssn_refinements` is
    // the field that would turn a refusal into an acceptance.
    EXPECT_EQ(total.qp_minor_iters, 0);
    EXPECT_EQ(total.symbolic_analyses, 0);
    EXPECT_EQ(total.diagnostics.ssn.ssn_refinements, 0);
}

// EVERY COUNTER, EVERY LIST. Each counter gets a number of its own and goes through the lists that
// carry counters from one record to another: a walk solve's work (accumulate_qp_counters), the
// refused face refinement's cost, and the copy of an SSN and of an interior-point answer. Every
// field of the result is compared, so a line that is dropped, added or crossed shows. Sets of
// solved problems cannot do this for a counter that is 0 in all of them.
namespace {

class DistinctNumbers {
  public:
    template <class T> void put(T &field) {
        if constexpr (std::is_arithmetic_v<T> && !std::is_same_v<T, bool>) {
            field = static_cast<T>(next_ += 7919);
        }
    }

  private:
    Index next_ = 1000;
};

#define HVEN_PLANT(f, absent, doc) numbers.put(part.f);
void plant(QpCounters &c, DistinctNumbers &numbers) {
    {
        QpCounters &part = c;
        HVEN_QP_COUNTERS_FIELDS(HVEN_PLANT)
    }
    {
        QpDiagnosticCounters &part = c.diagnostics;
        HVEN_QP_DIAGNOSTIC_COUNTERS_FIELDS(HVEN_PLANT)
    }
    TerminalCertificateCounters &part = c.diagnostics.terminal_certificate;
    HVEN_TERMINAL_CERTIFICATE_COUNTERS_FIELDS(HVEN_PLANT)
}
void plant(SqpCounters &c, DistinctNumbers &numbers) {
    {
        SqpCounters &part = c;
        HVEN_SQP_COUNTERS_FIELDS(HVEN_PLANT)
    }
    {
        SqpDiagnosticCounters &part = c.diagnostics;
        HVEN_SQP_DIAGNOSTIC_COUNTERS_FIELDS(HVEN_PLANT)
    }
    {
        SsnCounters &part = c.diagnostics.ssn;
        HVEN_SSN_COUNTERS_FIELDS(HVEN_PLANT)
    }
    {
        IpqpCounters &part = c.diagnostics.ipqp;
        HVEN_IPQP_COUNTERS_FIELDS(HVEN_PLANT)
    }
    TerminalCertificateCounters &part = c.diagnostics.terminal_certificate;
    HVEN_TERMINAL_CERTIFICATE_COUNTERS_FIELDS(HVEN_PLANT)
}
#undef HVEN_PLANT

#define HVEN_SAME(f, absent, doc) EXPECT_EQ(got_part.f, want_part.f) << #f;
#define HVEN_SAME_PART(TABLE, member)                                                              \
    {                                                                                              \
        const auto &got_part = got member;                                                         \
        const auto &want_part = want member;                                                       \
        TABLE(HVEN_SAME)                                                                           \
    }
void expect_same(const QpCounters &got, const QpCounters &want) {
    HVEN_SAME_PART(HVEN_QP_COUNTERS_FIELDS, )
    HVEN_SAME_PART(HVEN_QP_DIAGNOSTIC_COUNTERS_FIELDS, .diagnostics)
    HVEN_SAME_PART(HVEN_TERMINAL_CERTIFICATE_COUNTERS_FIELDS, .diagnostics.terminal_certificate)
}
void expect_same(const SqpCounters &got, const SqpCounters &want) {
    HVEN_SAME_PART(HVEN_SQP_COUNTERS_FIELDS, )
    HVEN_SAME_PART(HVEN_SQP_DIAGNOSTIC_COUNTERS_FIELDS, .diagnostics)
    HVEN_SAME_PART(HVEN_SSN_COUNTERS_FIELDS, .diagnostics.ssn)
    HVEN_SAME_PART(HVEN_IPQP_COUNTERS_FIELDS, .diagnostics.ipqp)
    HVEN_SAME_PART(HVEN_TERMINAL_CERTIFICATE_COUNTERS_FIELDS, .diagnostics.terminal_certificate)
}
#undef HVEN_SAME_PART
#undef HVEN_SAME

// What one refine_on_face call can spend, added by name; written out here on purpose, apart from
// the library's own list.
void add_face_refinement_cost(SqpCounters &total, const QpCounters &paid) {
    total.factorizations += paid.factorizations;
    total.dense_factorizations += paid.dense_factorizations;
#define HVEN_ADD(to, f) (to).diagnostics.f += paid.diagnostics.f
    HVEN_ADD(total, eqp_refine_steps);
    HVEN_ADD(total, eqp_refine_iters);
    HVEN_ADD(total, eqp_residual_refusals);
    HVEN_ADD(total, eqp_row_drift_refusals);
    HVEN_ADD(total, optimal_row_gray_exits);
    HVEN_ADD(total, sparse_scaled_retakes);
    HVEN_ADD(total, sparse_matched_retakes);
    HVEN_ADD(total, sparse_retake_refusals);
    HVEN_ADD(total, eqp_polish_steps);
    HVEN_ADD(total, dense_platform_retakes);
    HVEN_ADD(total, dense_flagged_factorizations);
    HVEN_ADD(total, dense_singular_refactors);
    HVEN_ADD(total, dense_shifted_solve_refusals);
#define HVEN_CERTIFICATE(f, absent, doc) HVEN_ADD(total, terminal_certificate.f);
    HVEN_TERMINAL_CERTIFICATE_COUNTERS_FIELDS(HVEN_CERTIFICATE)
#undef HVEN_CERTIFICATE
}

// The fields that the SSN and the interior-point answer report under the same names.
template <class Result> void plant_answer(Result &res, DistinctNumbers &numbers) {
    numbers.put(res.dense_platform_retakes);
    numbers.put(res.dense_flagged_factorizations);
    numbers.put(res.dense_factorizations);
    numbers.put(res.dense_singular_refactors);
    numbers.put(res.dense_solve_residual_refusals);
}
template <class Result> QpCounters shared_answer_counters(const Result &res) {
    QpCounters want;
    want.diagnostics.dense_platform_retakes = res.dense_platform_retakes;
    want.diagnostics.dense_flagged_factorizations = res.dense_flagged_factorizations;
    want.dense_factorizations = res.dense_factorizations;
    want.diagnostics.dense_singular_refactors = res.dense_singular_refactors;
    want.diagnostics.dense_solve_residual_refusals = res.dense_solve_residual_refusals;
    return want;
}

} // namespace

TEST(SqpCounterLists, AWalkSolvesWorkIsAddedCounterByCounter) {
    DistinctNumbers numbers;
    QpCounters paid;
    plant(paid, numbers);
    SqpCounters total;
    plant(total, numbers);

    SqpCounters want = total;
    add_face_refinement_cost(want, paid);
    want.qp_minor_iters += paid.minor_iters;
    want.symbolic_analyses += paid.symbolic_analyses;
    want.dense_solve_residual_refusals += paid.diagnostics.dense_solve_residual_refusals;
    HVEN_ADD(want, border_refine_steps);
    HVEN_ADD(want, converged_refinement_arms);
    HVEN_ADD(want, dense_shifted_k0_fallbacks);
    HVEN_ADD(want, dense_shifted_terminations);
    HVEN_ADD(want, terminal_polish_solves);
    HVEN_ADD(want, terminal_polish_rejected);
    HVEN_ADD(want, terminal_polish_adopted);
    HVEN_ADD(want, verdict_refine_steps);
    HVEN_ADD(want, suspect_escalations);
    HVEN_ADD(want, inertia_suspect_verdicts);
    HVEN_ADD(want, inertia_wrong_verdicts);
    HVEN_ADD(want, perturb_activations);
    HVEN_ADD(want, perturb_resets);
    HVEN_ADD(want, perturb_resumes);
    HVEN_ADD(want, cycle_events);
    HVEN_ADD(want, cycle_stops);
    HVEN_ADD(want, point_memory_holds);

    hven::detail::accumulate_qp_counters(total, paid);
    expect_same(total, want);
}

TEST(SqpCounterLists, ARefusedFaceRefinementIsChargedCounterByCounter) {
    DistinctNumbers numbers;
    QpSolution refined;
    plant(refined.counters, numbers);
    const QpCounters &paid = refined.counters;
    SqpCounters total;
    plant(total, numbers);
    Index budget_charge = 17;

    SqpCounters want = total;
    add_face_refinement_cost(want, paid);
    want.diagnostics.ssn.ssn_refine_factorizations += paid.factorizations;
    want.diagnostics.ssn.ssn_refine_refused += 1;

    charge_refused_face_refinement(total, refined, budget_charge);
    expect_same(total, want);
    EXPECT_EQ(budget_charge, 17 + paid.factorizations);
}
#undef HVEN_ADD

TEST(SqpCounterLists, AKernelAnswerCarriesEveryCounterOfItsEngine) {
    DistinctNumbers numbers;
    {
        SsnResult res;
        plant_answer(res, numbers);
        numbers.put(res.factorizations);
        numbers.put(res.symbolic_analyses);
        numbers.put(res.symbolic_analysis_reuses);
        numbers.put(res.dense_shifted_solve_refusals);
        QpCounters want = shared_answer_counters(res);
        want.factorizations = res.factorizations;
        want.symbolic_analyses = res.symbolic_analyses;
        want.diagnostics.symbolic_analysis_reuses = res.symbolic_analysis_reuses;
        want.diagnostics.dense_shifted_solve_refusals = res.dense_shifted_solve_refusals;
        SCOPED_TRACE("the SSN answer");
        expect_same(
            hven::detail::ssn_result_to_qp_solution(res, hven::detail::QpExperimental{}).counters,
            want);
    }
    {
        IpqpResult res;
        plant_answer(res, numbers);
        numbers.put(res.counters.ipqp_factorizations);
        numbers.put(res.counters.ipqp_symbolic_analyses);
        QpCounters want = shared_answer_counters(res);
        want.factorizations = res.counters.ipqp_factorizations;
        want.symbolic_analyses = res.counters.ipqp_symbolic_analyses;
        SCOPED_TRACE("the interior-point answer");
        expect_same(
            hven::detail::ipqp_result_to_qp_solution(res, hven::detail::QpExperimental{}).counters,
            want);
    }
}

// =====================================================================
// THE SIGN SWEEP ON EXPORTED FACE PRICES.
//
// The defect (pre-migration SQP record, accepted-with-disclosure as D2): a certifying
// SSN exit's inequality prices are not sign-constrained where they are
// produced, so a NEGATIVE price reaches SqpResult::lambda_i and
// SqpWarmState::lambda_i -- and through the currency's `iq_lmults_` an
// interior-point inequality seed, where the barrier's own floor absorbs it as
// though it were near-zero noise. sweep_negative_face_prices clamps it at
// SqpSolver::finish, this driver's single export boundary.
//
// THE SEMANTICS ARE PINNED HERE, ON HAND-BUILT VECTORS, and the end-to-end
// reproduction lives in tests/sqp/test_scale_smoke.cpp (the family that
// actually produces the prices runs at N in the hundreds, above this file's
// weight class). Splitting them that way keeps the EXACT assertions -- no
// tolerance, NaN untouched, the peak fold -- on a fixture that cannot wobble.
// =====================================================================

TEST(SqpSolverSignSweep, EveryStrictlyNegativePriceIsClampedAndNothingElseMoves) {
    Vec lambda_i(6);
    // Deliberately spanning the historic disclosure's own scale (max 3.5e-6)
    // and three orders below it: the sweep has NO magnitude threshold, so a
    // price at 1e-14 is swept exactly as one at 3.5e-6 is.
    lambda_i << 2.5, 0.0, -3.5e-6, 1.0e-14 * -1.0, -0.75, 4.0e-9;
    SsnCounters counters;

    sweep_negative_face_prices(lambda_i, counters);

    EXPECT_EQ(counters.ssn_sign_swept, 3);
    EXPECT_DOUBLE_EQ(counters.ssn_sign_sweep_max, 0.75) << "the PEAK magnitude clamped";
    EXPECT_DOUBLE_EQ(lambda_i(0), 2.5) << "a positive price is untouched";
    EXPECT_DOUBLE_EQ(lambda_i(1), 0.0);
    EXPECT_DOUBLE_EQ(lambda_i(2), 0.0);
    EXPECT_DOUBLE_EQ(lambda_i(3), 0.0);
    EXPECT_DOUBLE_EQ(lambda_i(4), 0.0);
    EXPECT_DOUBLE_EQ(lambda_i(5), 4.0e-9) << "a tiny POSITIVE price is not swept";
    EXPECT_GE(lambda_i.minCoeff(), 0.0);
}

TEST(SqpSolverSignSweep, ExactZeroIsNotNegativeAndAnEmptyVectorIsNotAnError) {
    // The test is `< 0.0`, not `<= 0.0`. Most rows of a solved subproblem are
    // priced at EXACTLY zero (they are off the identified face), so a
    // counter testing `<=` would report dozens on every solve -- the same
    // strictness `ssn_refine_neg_duals` states, pinned the same way.
    Vec zeros = Vec::Zero(64);
    SsnCounters counters;
    sweep_negative_face_prices(zeros, counters);
    EXPECT_EQ(counters.ssn_sign_swept, 0);
    EXPECT_DOUBLE_EQ(counters.ssn_sign_sweep_max, 0.0);

    // NEGATIVE ZERO IS NOT A NEGATIVE PRICE. `-0.0 < 0.0` is false in IEEE-754,
    // so the sweep leaves it alone and does not count it -- which is the right
    // answer twice over: it is numerically zero (already dual feasible, nothing
    // to repair) and counting it would inflate `ssn_sign_swept` with rows that
    // were never wrong. Pinned because it is the one input where "is it
    // negative" and "does it carry a minus sign" disagree.
    Vec negative_zero(2);
    negative_zero << -0.0, 0.0;
    SsnCounters nz_counters;
    sweep_negative_face_prices(negative_zero, nz_counters);
    EXPECT_EQ(nz_counters.ssn_sign_swept, 0) << "-0.0 is not a negative price";
    EXPECT_DOUBLE_EQ(nz_counters.ssn_sign_sweep_max, 0.0);
    EXPECT_DOUBLE_EQ(negative_zero(0), 0.0) << "and it compares equal to zero either way";

    Vec empty;
    sweep_negative_face_prices(empty, counters);
    EXPECT_EQ(counters.ssn_sign_swept, 0) << "a problem with no inequality rows sweeps nothing";
}

TEST(SqpSolverSignSweep, ANonFinitePriceIsLeftForTheNonFiniteExitRatherThanQuietlyRepaired) {
    // `NaN < 0.0` is false, so a NaN is NOT swept -- the same discipline the
    // B-1 ingest clear states, and for the same reason: a NaN belongs to the
    // driver's non-finite exit, which reports it, not to a repair that would
    // silently turn it into a plausible zero. -inf IS negative and IS swept,
    // which is what keeps the rule "the sign test decides" rather than "finite
    // values only".
    Vec lambda_i(3);
    lambda_i << std::numeric_limits<double>::quiet_NaN(), -std::numeric_limits<double>::infinity(),
        1.0;
    SsnCounters counters;

    sweep_negative_face_prices(lambda_i, counters);

    EXPECT_TRUE(std::isnan(lambda_i(0))) << "the NaN survives to the non-finite exit";
    EXPECT_DOUBLE_EQ(lambda_i(1), 0.0);
    EXPECT_EQ(counters.ssn_sign_swept, 1);
    EXPECT_TRUE(std::isinf(counters.ssn_sign_sweep_max));
}

// THE STASH MEASURES THE SWEPT PRICES TOO (2026-12, false-opt (c)). finish() sweeps a
// negative inequality price to zero AFTER the stash; the stash then also holds the dual
// half at the swept vector, so the shared base reports a measurement at the prices it
// returns instead of NaN. Here the swept measurement equals the full-door one at the
// swept prices, and an unswept stash records nothing extra.
TEST(SqpSolverSignSweep, TheStashMeasuresTheDualHalfAtTheSweptPrices) {
    hven::detail::NlpEval ev;
    ev.grad = (Vec(2) << 1.0, -2.0).finished();
    ev.ce = Vec(0);
    ev.ci = (Vec(2) << 0.0, -0.5).finished();
    ev.Je = SpMatRM(0, 2);
    ev.Ji = SpMatRM(2, 2);
    ev.Ji.insert(0, 0) = -1.0;
    ev.Ji.insert(0, 1) = 3.0;
    ev.Ji.insert(1, 1) = 2.0;
    ev.Ji.makeCompressed();
    const Vec x = (Vec(2) << 0.25, 0.5).finished();
    const Vec lo = Vec::Constant(2, -10.0), up = Vec::Constant(2, 10.0);
    const Vec lambda_i = (Vec(2) << 1.0, -1e-9).finished(); // row 1: a negative face price
    hven::detail::SqpKkt kkt;
    kkt.grad_lag = ev.grad + ev.Ji.transpose() * lambda_i;
    kkt.z = Vec::Zero(2);
    kkt.finite = true;

    const hven::detail::DeclaredDiagnosticsStash st =
        hven::detail::stash_declared_diagnostics(ev, kkt, x, lambda_i, lo, up);
    ASSERT_TRUE(st.measured);
    ASSERT_TRUE(st.duals_measured);
    ASSERT_TRUE(st.swept_measured);
    const Vec swept = (Vec(2) << 1.0, 0.0).finished();
    EXPECT_TRUE(st.lambda_i_swept_at.isApprox(swept, 0.0));
    const hven::detail::DeclaredDiagnostics full = hven::detail::compute_declared_diagnostics(
        x, Vec(0), swept, kkt.z, ev.grad, ev.Je, ev.Ji, ev.ce, ev.ci, lo, up, {});
    EXPECT_NEAR(full.stationarity, st.stationarity_swept, 1e-15);
    EXPECT_NEAR(full.complementarity, st.complementarity_swept, 1e-15);
    EXPECT_FALSE(std::isnan(st.stationarity_swept));
    EXPECT_NE(st.d.stationarity, st.stationarity_swept) << "the sweep moved grad L by 2e-9";

    const Vec clean = (Vec(2) << 1.0, 0.0).finished();
    hven::detail::SqpKkt kc = kkt;
    kc.grad_lag = ev.grad + ev.Ji.transpose() * clean;
    const hven::detail::DeclaredDiagnosticsStash none =
        hven::detail::stash_declared_diagnostics(ev, kc, x, clean, lo, up);
    EXPECT_FALSE(none.swept_measured) << "nothing to sweep, nothing extra measured";
    EXPECT_EQ(0, none.lambda_i_swept_at.size());
}

TEST(SqpSolverSignSweep, TheCountersAreCumulativeAcrossCallsAndThePeakIsAPeak) {
    // finish() calls this once per solve, and accumulate_ssn_counters folds
    // the pair the same way: the COUNT sums, the MAGNITUDE peaks. A sum of two
    // peaks would not be the peak of the union, and would not be a total of
    // anything either -- the argument ssn_uncertain_peak already carries.
    SsnCounters counters;
    Vec first(2);
    first << -1.0e-3, 0.5;
    sweep_negative_face_prices(first, counters);
    Vec second(2);
    second << -1.0e-7, -2.0e-4;
    sweep_negative_face_prices(second, counters);

    EXPECT_EQ(counters.ssn_sign_swept, 3);
    EXPECT_DOUBLE_EQ(counters.ssn_sign_sweep_max, 1.0e-3) << "the largest over BOTH calls";

    SsnCounters total;
    SsnCounters a;
    a.ssn_sign_swept = 4;
    a.ssn_sign_sweep_max = 2.0e-6;
    SsnCounters b;
    b.ssn_sign_swept = 3;
    b.ssn_sign_sweep_max = 9.0e-7;
    accumulate_ssn_counters(total, a);
    accumulate_ssn_counters(total, b);
    EXPECT_EQ(total.ssn_sign_swept, 7);
    EXPECT_DOUBLE_EQ(total.ssn_sign_sweep_max, 2.0e-6);
}

// THE CLEAN-SOLVE PIN (no false sweeping). The Hock-Schittkowski battery under
// kSsn is the population this project already certifies at 1e-9 dual sign
// (test 2 of EveryHsProblemTheWalkCertifiesIsCertifiedUnderKSsn above), so
// every one of its solves prices correctly and NOTHING may be swept. Without
// this, a sweep that clamped `<= 0.0`, or one placed where it saw a
// mid-iteration vector, would still pass every assertion in the sweep's own
// unit tests.
//
// THREE KERNELS SINCE THE IPQP DISPATCH, and the extension IS the sign sweep's
// executable half for that kernel: the interior-point tier
// is the THIRD producer of exported inequality face prices, so the guard that
// says "this driver has ONE export boundary and every producer passes through
// it" has to be measured on three modes rather than two. The kIpqp arm reaches
// the same sweep, at the same place, and sweeps the same nothing.
TEST(SqpSolverSignSweep, ACorrectlySignedSolveSweepsNothingUnderEveryKernel) {
    using hven::test_support::hs_numbers;
    using hven::test_support::make_hs;

    for (int number : hs_numbers()) {
        SCOPED_TRACE(fmt::format("HS{}", number));

        auto ssn_problem = make_hs(number);
        SqpSolver ssn_driver(with_sqp_walk(ssn_mode_options()));
        const SqpResult ssn = ssn_driver.solve(hven::detail::problem_ref(*ssn_problem.model),
                                               (*ssn_problem.model).start_point());
        EXPECT_EQ(ssn.counters.diagnostics.ssn.ssn_sign_swept, 0)
            << "nothing on this battery prices negative, so nothing may be repaired";
        EXPECT_DOUBLE_EQ(ssn.counters.diagnostics.ssn.ssn_sign_sweep_max, 0.0);
        if (hven::detail::engine_rows(ssn).lambda_i.size() > 0) {
            EXPECT_GE(hven::detail::engine_rows(ssn).lambda_i.minCoeff(), 0.0);
        }

        auto walk_problem = make_hs(number);
        SqpOptions walk_opts;
        walk_opts.common.max_iterations = 60;
        SqpSolver walk_driver(with_sqp_walk(walk_opts));
        const SqpResult walk = walk_driver.solve(hven::detail::problem_ref(*walk_problem.model),
                                                 (*walk_problem.model).start_point());
        EXPECT_EQ(walk.counters.diagnostics.ssn.ssn_sign_swept, 0)
            << "the sweep is unconditional in qp_mode but structurally inert on the walk arm: an "
               "active-set price is non-negative by the drop rule";
        EXPECT_DOUBLE_EQ(walk.counters.diagnostics.ssn.ssn_sign_sweep_max, 0.0);

        auto ipm_problem = make_hs(number);
        SqpOptions ipm_opts;
        ipm_opts.common.max_iterations = 60;
        ipm_opts.qp_mode = QpMode::kIpqp;
        SqpSolver ipm_driver(with_sqp_walk(ipm_opts));
        const SqpResult ipm = ipm_driver.solve(hven::detail::problem_ref(*ipm_problem.model),
                                               (*ipm_problem.model).start_point());
        EXPECT_EQ(ipm.counters.diagnostics.ssn.ssn_sign_swept, 0)
            << "THE THIRD PRODUCER (R6, Amendment E): a kIpm solve's prices come from the tier's "
               "own face -- through refine_on_face's pricing, or verbatim on a refusal -- and "
               "reach the SAME single export boundary, where this battery gives them nothing to "
               "repair";
        EXPECT_DOUBLE_EQ(ipm.counters.diagnostics.ssn.ssn_sign_sweep_max, 0.0);
        if (hven::detail::engine_rows(ipm).lambda_i.size() > 0) {
            EXPECT_GE(hven::detail::engine_rows(ipm).lambda_i.minCoeff(), 0.0);
        }
    }
}

// --- The outcome values a consumer's per-solve record needs ---
//
// Two additions to SqpResult: the terminal KKT measurement (the four scalar
// columns taken at the point the solve returns) and the solve's wall time.
// Their contract is on the fields in sqp_solver_types.h.
//
// The wall-time pins assert only that the field was written -- finite,
// non-negative, and nonzero after a solve that ran majors. No value is
// asserted and no two durations are compared.
TEST(SqpSolverContract, TheSolutionCarriesTheTerminalKktMeasurementAndAWallTime) {
    const HsProblem p = make_hs(6);
    SqpOptions opts;
    SqpSolver driver(opts);
    const SqpResult sol =
        driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());

    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    ASSERT_GE(sol.counters.major_iters, 1);

    // The scalar is the pair's own maximum -- SqpKkt::residual(), carried
    // across unchanged. Bitwise, because no arithmetic happens in between.
    EXPECT_EQ(sol.convergence.kkt_residual,
              std::max(sol.convergence.stationarity, sol.convergence.feasibility));

    // The pair is the converged measurement: it satisfies both gates the
    // convergence test applied, at this solve's tolerances.
    EXPECT_LE(sol.convergence.stationarity, opts.common.optimality_tol);
    EXPECT_LE(sol.convergence.feasibility, opts.common.feasibility_tol);
    EXPECT_TRUE(std::isfinite(sol.convergence.complementarity));

    // On this exit the returned point is the last iterate measured, so the two
    // readings agree bit for bit. Not a general rule -- see SqpResult's field
    // note in sqp_solver_types.h.
    ASSERT_FALSE(sol.history.empty());
    const IterationRecord &last = sol.history.back();
    EXPECT_EQ(sol.convergence.stationarity, last.stationarity_caller);
    EXPECT_EQ(sol.convergence.feasibility, last.feasibility_caller);
    EXPECT_EQ(sol.convergence.complementarity, last.complementarity_caller);
    EXPECT_EQ(sol.convergence.kkt_residual,
              std::max(last.stationarity_caller, last.feasibility_caller));

    // The `> 0` is a liveness pin: a solve that ran majors took measurable
    // time, so a zero here means the field was never written.
    EXPECT_TRUE(std::isfinite(sol.timing.engine_seconds));
    EXPECT_GE(sol.timing.engine_seconds, 0.0);
    EXPECT_GT(sol.timing.engine_seconds, 0.0) << "the field was not populated";
}

// The non-finite-iterate exit: nothing was measured at the returned point, so
// all four residuals are NaN rather than the 0.0 a running maximum over NaN
// entries would otherwise leave.
TEST(SqpSolverContract, TheTerminalKktMeasurementIsNaNAtAnUnevaluablePoint) {
    NanPastRadiusModel model;
    SqpOptions opts;
    opts.trust_region_initial = 1e3;
    opts.common.max_iterations = 10;
    SqpSolver driver(opts);

    Vec x0_outside(1);
    x0_outside << 50.0;
    const SqpResult bad = driver.solve(hven::detail::problem_ref(model), x0_outside);

    ASSERT_EQ(bad.status, SolveStatus::kNumericalError);
    EXPECT_TRUE(std::isnan(bad.convergence.stationarity))
        << "read " << bad.convergence.stationarity;
    EXPECT_TRUE(std::isnan(bad.convergence.feasibility)) << "read " << bad.convergence.feasibility;
    EXPECT_TRUE(std::isnan(bad.convergence.complementarity))
        << "read " << bad.convergence.complementarity;
    EXPECT_TRUE(std::isnan(bad.convergence.kkt_residual))
        << "read " << bad.convergence.kkt_residual;

    // The wall time is still populated: the solve ran, it just could not
    // measure the model.
    EXPECT_TRUE(std::isfinite(bad.timing.engine_seconds));
    EXPECT_GE(bad.timing.engine_seconds, 0.0);
}

// The certified-infeasible exit: the four residuals measure the NLP's own KKT
// conditions at the returned point, which is infeasible -- so `feasibility` is
// large by construction. They are not the subgradient certificate's residual;
// SqpSolverRestoration.InfeasibleNlpCertifies re-derives that from the model.
TEST(SqpSolverContract, TheTerminalKktMeasurementOnACertifiedInfeasibleExitMeasuresTheNlp) {
    InfeasibleCircleLineModel model;
    SqpOptions opts;
    opts.common.max_iterations = 200;
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    ASSERT_EQ(sol.status, SolveStatus::kInfeasible);
    ASSERT_TRUE(hven::test_support::stationary_and_unproved(sol));

    EXPECT_GT(sol.convergence.feasibility, opts.common.feasibility_tol)
        << "the returned point is infeasible; a small feasibility measure here would mean "
           "these columns describe the restoration problem instead of the NLP";
    EXPECT_EQ(sol.convergence.kkt_residual,
              std::max(sol.convergence.stationarity, sol.convergence.feasibility));
    EXPECT_TRUE(std::isfinite(sol.convergence.stationarity));
    EXPECT_TRUE(std::isfinite(sol.convergence.complementarity));
    EXPECT_GE(sol.timing.engine_seconds, 0.0);
}

// ===========================================================================
// The ladder's evidence-informed rho_0 and its WORKING-SET seed.
// ===========================================================================

namespace {

/// Two rows that contradict each other outright: `x0 + x1 <= -2` against `-x0 - x1 <= -2`.
QpProblem w2_inconsistent_rows_qp() {
    QpProblem qp;
    qp.H = SpMatRM(2, 2);
    qp.H.insert(0, 0) = 2.0;
    qp.H.insert(1, 1) = 2.0;
    qp.H.makeCompressed();
    qp.g = Vec(2);
    qp.g << -2.0, -4.0;
    qp.Ae = SpMatRM(1, 2);
    qp.Ae.insert(0, 0) = 1.0;
    qp.Ae.insert(0, 1) = -1.0;
    qp.Ae.makeCompressed();
    qp.be = Vec(1);
    qp.be << 0.5;
    qp.Ai = SpMatRM(2, 2);
    qp.Ai.insert(0, 0) = 1.0;
    qp.Ai.insert(0, 1) = 1.0;
    qp.Ai.insert(1, 0) = -1.0;
    qp.Ai.insert(1, 1) = -1.0;
    qp.Ai.makeCompressed();
    qp.bi = Vec(2);
    qp.bi << -2.0, -2.0;
    qp.lower = Vec::Constant(2, -10.0);
    qp.upper = Vec::Constant(2, 10.0);
    return qp;
}

/// The scalar analogue: `x <= -5` against `-x <= -5`.
QpProblem w2_inconsistent_scalar_qp() {
    QpProblem qp;
    qp.H = SpMatRM(1, 1);
    qp.H.insert(0, 0) = 1.0;
    qp.H.makeCompressed();
    qp.g = Vec::Zero(1);
    qp.Ae = SpMatRM(0, 1);
    qp.be = Vec(0);
    qp.Ai = SpMatRM(2, 1);
    qp.Ai.insert(0, 0) = 1.0;
    qp.Ai.insert(1, 0) = -1.0;
    qp.Ai.makeCompressed();
    qp.bi = Vec(2);
    qp.bi << -5.0, -5.0;
    qp.lower = Vec::Constant(1, -10.0);
    qp.upper = Vec::Constant(1, 10.0);
    return qp;
}

/// `w2_box_blocked_qp`'s WINDOW twin: the same unreachable equality on variables with NO bounds
/// at all, so the only thing holding the least-infeasible iterate is the trust-region face -- a
/// bound the original problem does not have and whose multiplier the evidence carries anyway.
QpProblem w2_window_blocked_qp() {
    QpProblem qp = w2_box_blocked_qp(1.0);
    qp.lower = Vec::Constant(2, -std::numeric_limits<double>::infinity());
    qp.upper = Vec::Constant(2, std::numeric_limits<double>::infinity());
    return qp;
}

/// The same unreachable equality blocked by ROWS instead of bounds: `x0 <= 1` and `x1 <= 1`
/// against `x0 + x1 = 5`. Both rows are VIOLATED at the least-infeasible point, so geometry
/// alone -- the true residual against feas_tol -- already names the elastic solution's whole set.
QpProblem w2_row_blocked_qp() {
    QpProblem qp = w2_box_blocked_qp(10.0);
    qp.Ai = SpMatRM(2, 2);
    qp.Ai.insert(0, 0) = 1.0;
    qp.Ai.insert(1, 1) = 1.0;
    qp.Ai.makeCompressed();
    qp.bi = Vec(2);
    qp.bi << 1.0, 1.0;
    return qp;
}

/// One ladder run through the evidence arm (or, with `evidence == nullptr`, through no arm at
/// all), reported with the counters it charged.
struct W2LadderRun {
    ElasticLadderReport report;
    SqpCounters counters;
};

W2LadderRun w2_run_ladder(const QpProblem &qp, const IpqpInfeasibilityEvidence *evidence,
                          double window = std::numeric_limits<double>::infinity(),
                          double dual_mu = SqpOptions{}.qp.dual_regularization,
                          Index headroom_rungs = 1) {
    SqpOptions opts;
    opts.advanced.elastic_rho_initial_headroom_rungs = headroom_rungs;
    // THE PLACEMENT BOUND'S SECOND CAP reads `dual_mu`, so a pin that must say WHICH cap bound
    // needs to move it; the engine is built from the same options object the ladder reads.
    opts.qp.dual_regularization = dual_mu;
    QpEngine engine(opts.qp, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{});
    W2LadderRun run;
    const ElasticSeedSource source{nullptr, evidence};
    run.report = run_elastic_ladder(engine, qp, source, window, opts, run.counters);
    return run;
}

/// The penalty the ladder's LAST rung ran at, given where it started and how far it climbed.
double w2_final_rho(double rho_0, Index escalations) {
    double rho = rho_0;
    for (Index k = 0; k < escalations; ++k) {
        rho = std::min(rho * kElasticRhoFactor, kElasticRhoMax);
    }
    return rho;
}

} // namespace

// The report names the penalty of the rung the ladder stopped on.
TEST(SqpSolverW2Fixtures, TheLadderReportCarriesTheFinalRungsRho) {
    for (const QpProblem &qp : {w2_box_blocked_qp(0.5), w2_row_blocked_qp()}) {
        const W2LadderRun run = w2_run_ladder(qp, nullptr);
        ASSERT_GE(run.report.rungs_climbed, 1) << "premise: the ladder climbed";
        EXPECT_EQ(run.report.rho_final, w2_final_rho(run.report.rho_0, run.report.rungs_climbed));
        EXPECT_GT(run.report.rho_final, run.report.rho_0);
    }
}

// ONE ENGINE INVOCATION PER `w2_escaped` CALL. The observable is the engine's
// `ipqp.restart` event (one per NON-DECLINED solve, cold included), NOT `IpqpCounters`:
// `ipqp_solves` counts backend triangular solves and the result's counters are a per-call delta.
// The qualifier is load-bearing: a pinned-domain decline returns at `ipqp_engine.cpp:~806`,
// BEFORE the sole restart emission at ~:2597, and so emits nothing. These `w2_escaped` calls
// are cold and not declined.
TEST(SqpSolverW2Fixtures, TheEscapeHelperInvokesTheTierExactlyOncePerCall) {
    class RestartCountingSink : public TraceSink {
      public:
        Index restarts_ = 0;
        void on_ipqp_iter(const IpqpIterTraceEvent &) override {}
        void on_ipqp_reg(const IpqpRegTraceEvent &) override {}
        void on_ipqp_restart(const IpqpRestartTraceEvent &) override { ++restarts_; }
        void on_ipqp_route(const IpqpRouteTraceEvent &) override {}
        void on_ipqp_certify(const IpqpCertifyTraceEvent &) override {}
        void on_ipqp_escape(const IpqpEscapeTraceEvent &) override {}
        void on_qp_mode(const QpModeTraceEvent &) override {}
        void on_fallback_verdict(const SqpFallbackVerdictTraceEvent &) override {}
    };
    const QpProblem blocked = w2_box_blocked_qp(0.5);

    RestartCountingSink whole;
    const IpqpResult ires = w2_escaped(blocked, std::numeric_limits<double>::infinity(), &whole);
    EXPECT_EQ(whole.restarts_, 1) << "a helper that grew a second solve() would read 2";
    ASSERT_EQ(ires.escape_reason, IpqpEscape::kInfeasibleSuspect) << "or the pin is vacuous";

    // The BY-VALUE EVIDENCE IDIOM the trace suite now uses is the same one call.
    RestartCountingSink idiom;
    const IpqpInfeasibilityEvidence ev =
        w2_escaped(blocked, std::numeric_limits<double>::infinity(), &idiom).infeasibility_evidence;
    EXPECT_EQ(idiom.restarts_, 1);

    // ... and it carries what the deleted `w2_escaped_evidence` carried, FIELD FOR FIELD -- same
    // engine, same options, same +inf window, so `EXPECT_EQ` on the doubles is right and a
    // tolerance would hide a real divergence. The arity guard keeps that claim honest.
    static_assert(::hven::detail::kAggregateArity<IpqpInfeasibilityEvidence> == 20,
                  "IpqpInfeasibilityEvidence gained or lost a field. This pin claims to compare "
                  "EVERY field of the two evidence blocks, so add the new one to the comparison "
                  "below -- a Vec by SIZE AND VALUES -- and then update this count.");

    const IpqpInfeasibilityEvidence &whole_ev = ires.infeasibility_evidence;
    ASSERT_TRUE(ev.fired) << "or the comparison below is over two default blocks";
    EXPECT_EQ(ev.fired, whole_ev.fired);
    EXPECT_EQ(ev.exhaustion_route, whole_ev.exhaustion_route);
    EXPECT_EQ(ev.window, whole_ev.window);
    EXPECT_EQ(ev.primal_start, whole_ev.primal_start);
    EXPECT_EQ(ev.primal_end, whole_ev.primal_end);
    EXPECT_EQ(ev.primal_improvement, whole_ev.primal_improvement);
    EXPECT_EQ(ev.dual_norm_start, whole_ev.dual_norm_start);
    EXPECT_EQ(ev.dual_norm_end, whole_ev.dual_norm_end);
    EXPECT_EQ(ev.dual_growth, whole_ev.dual_growth);
    EXPECT_EQ(ev.dual_step_growth, whole_ev.dual_step_growth);
    EXPECT_EQ(ev.farkas_corroborated, whole_ev.farkas_corroborated);
    EXPECT_EQ(ev.farkas_residual, whole_ev.farkas_residual);
    EXPECT_EQ(ev.farkas_gap, whole_ev.farkas_gap);
    EXPECT_EQ(ev.least_infeasible_primal, whole_ev.least_infeasible_primal);
    EXPECT_EQ(ev.least_infeasible_mu, whole_ev.least_infeasible_mu);

    // Sizes here: x/zl/zu are 2, s and lambda_i are 0 -- the fixture is BOX-blocked (mi == 0),
    // so those two are compared as empty, which is still a real claim about the two blocks.
    const auto same_vec = [](const char *name, const Vec &lhs, const Vec &rhs) {
        ASSERT_EQ(lhs.size(), rhs.size()) << name;
        EXPECT_EQ((lhs - rhs).squaredNorm(), 0.0)
            << name << ": the same point, not merely the same shape";
    };
    ASSERT_GT(ev.least_infeasible_x.size(), 0) << "or the point comparison is vacuous";
    same_vec("least_infeasible_x", ev.least_infeasible_x, whole_ev.least_infeasible_x);
    same_vec("least_infeasible_s", ev.least_infeasible_s, whole_ev.least_infeasible_s);
    same_vec("least_infeasible_lambda_i", ev.least_infeasible_lambda_i,
             whole_ev.least_infeasible_lambda_i);
    same_vec("least_infeasible_zl", ev.least_infeasible_zl, whole_ev.least_infeasible_zl);
    same_vec("least_infeasible_zu", ev.least_infeasible_zu, whole_ev.least_infeasible_zu);
}

TEST(SqpSolverElasticSeed, TheFirstRungsPenaltyIsFlooredAtTodaysStartAndPlacedByTheEvidence) {
    // THE FLOOR AT c = 1. `rho_0 = max(kElasticRhoInit, dual_norm_start)`, moving BOTH
    // hard-wired sites -- the construction's slack-block penalty AND the ladder's escalating
    // `rho` -- because a ladder that started at one and escalated from the other is not a ladder.
    const QpProblem qp = w2_box_blocked_qp(0.5);
    const IpqpResult ires = w2_escaped(qp);
    ASSERT_EQ(ires.escape_reason, IpqpEscape::kInfeasibleSuspect);
    const IpqpInfeasibilityEvidence &ev = ires.infeasibility_evidence;
    ASSERT_TRUE(ev.fired);
    ASSERT_GT(ev.dual_norm_start, kElasticRhoInit)
        << "the fixture must actually exercise the max(), or the pin is vacuous";

    const W2LadderRun placed = w2_run_ladder(qp, &ev);
    ASSERT_EQ(placed.report.elastic.ns, 1);
    const double rho_0 = std::max(kElasticRhoInit, ev.dual_norm_start);
    EXPECT_DOUBLE_EQ(placed.report.elastic.qp.g(placed.report.elastic.n_orig),
                     w2_final_rho(rho_0, placed.counters.diagnostics.elastic_escalations) *
                         placed.report.elastic.slack_scale(0));

    // THE FLOOR, FROM THE OTHER SIDE: with no evidence arm the ladder is entered at exactly the
    // unseeded ladder's penalty, which is what keeps every unseeded call site's replay where it
    // was.
    const W2LadderRun w1 = w2_run_ladder(qp, nullptr);
    EXPECT_DOUBLE_EQ(w1.report.elastic.qp.g(w1.report.elastic.n_orig),
                     w2_final_rho(kElasticRhoInit, w1.counters.diagnostics.elastic_escalations) *
                         w1.report.elastic.slack_scale(0));
    EXPECT_GT(rho_0, kElasticRhoInit) << "and the two starts really are different here";
}

TEST(SqpSolverElasticSeed, TheWorkingSetSeedIsSolutionIdenticalAndEarnsItsMinorIterations) {
    // AMENDMENT B's OWN BAR. The seed is a WORKING SET, so it may change what the solve COSTS and
    // must not change what it FINDS. Both arms run at the SAME rho_0 -- the unseeded partner is
    // the same evidence block with its POINT removed -- so the seed is the only thing that moves.
    struct Row {
        const char *name;
        QpProblem qp;
    };
    const std::vector<Row> rows{{"box_1", w2_box_blocked_qp(1.0)},
                                {"box_0p5", w2_box_blocked_qp(0.5)},
                                {"rows", w2_inconsistent_rows_qp()},
                                {"scalar", w2_inconsistent_scalar_qp()}};
    Index improved = 0;
    for (const Row &row : rows) {
        SCOPED_TRACE(row.name);
        const IpqpResult ires = w2_escaped(row.qp);
        ASSERT_EQ(ires.escape_reason, IpqpEscape::kInfeasibleSuspect);
        const IpqpInfeasibilityEvidence &seeded_ev = ires.infeasibility_evidence;
        ASSERT_EQ(seeded_ev.least_infeasible_x.size(), row.qp.n());
        IpqpInfeasibilityEvidence bare_ev = seeded_ev;
        bare_ev.least_infeasible_x = Vec();

        const W2LadderRun seeded = w2_run_ladder(row.qp, &seeded_ev);
        const W2LadderRun bare = w2_run_ladder(row.qp, &bare_ev);
        ASSERT_EQ(seeded.report.qp_status, QpStatus::kOptimal);
        ASSERT_EQ(bare.report.qp_status, QpStatus::kOptimal);

        // SOLUTION-IDENTICAL TO THE QP TOLERANCE, in the original variables, in the l1 of the
        // relaxation, and in every one of the four verdict flags the driver acts on.
        const SqpOptions opts;
        EXPECT_LT((seeded.report.p_elastic - bare.report.p_elastic).lpNorm<Eigen::Infinity>(),
                  opts.qp.optimality_tol);
        EXPECT_NEAR(seeded.report.slack_l1, bare.report.slack_l1, opts.qp.optimality_tol);
        EXPECT_EQ(seeded.report.closed, bare.report.closed);
        EXPECT_EQ(seeded.report.reduced, bare.report.reduced);
        EXPECT_EQ(seeded.report.promises_f, bare.report.promises_f);
        EXPECT_EQ(seeded.report.usable, bare.report.usable);
        EXPECT_EQ(seeded.counters.diagnostics.elastic_escalations,
                  bare.counters.diagnostics.elastic_escalations);

        // AND IT EARNS SOMETHING, or it is complexity with no counter behind it.
        EXPECT_LE(seeded.counters.qp_minor_iters, bare.counters.qp_minor_iters);
        improved += seeded.counters.qp_minor_iters < bare.counters.qp_minor_iters ? 1 : 0;
        RecordProperty(std::string("w2t2_minor_seeded_") + row.name,
                       std::to_string(seeded.counters.qp_minor_iters));
        RecordProperty(std::string("w2t2_minor_unseeded_") + row.name,
                       std::to_string(bare.counters.qp_minor_iters));
    }
    EXPECT_GE(improved, 1) << "the seed must be strictly cheaper on at least one fixture";
}

TEST(SqpSolverElasticSeed, TheDegradedPathIsSAFEOnFixturesWhereGeometryNamesNothing) {
    // WHAT THIS PIN ACTUALLY ESTABLISHES (C-F5): on these two fixtures the degraded arm names no
    // activity the ratio arm does not, and reaches the same answer with the same verdicts. That
    // the geometric arm EARNS something is a separate fixture's job, in the test below this one.
    for (const QpProblem &qp : {w2_box_blocked_qp(1.0), w2_inconsistent_rows_qp()}) {
        const IpqpResult ires = w2_escaped(qp);
        ASSERT_EQ(ires.escape_reason, IpqpEscape::kInfeasibleSuspect);
        IpqpInfeasibilityEvidence geometric = ires.infeasibility_evidence;
        geometric.least_infeasible_s = Vec();
        geometric.least_infeasible_lambda_i = Vec();
        geometric.least_infeasible_zl = Vec();
        geometric.least_infeasible_zu = Vec();

        const W2LadderRun ratio = w2_run_ladder(qp, &ires.infeasibility_evidence);
        const W2LadderRun geom = w2_run_ladder(qp, &geometric);
        ASSERT_EQ(geom.report.qp_status, QpStatus::kOptimal);

        const SqpOptions opts;
        EXPECT_LT((ratio.report.p_elastic - geom.report.p_elastic).lpNorm<Eigen::Infinity>(),
                  opts.qp.optimality_tol);
        EXPECT_EQ(ratio.report.usable, geom.report.usable);
        EXPECT_EQ(ratio.counters.diagnostics.elastic_escalations,
                  geom.counters.diagnostics.elastic_escalations);
        RecordProperty("w2t2_minor_ratio_" + std::to_string(qp.mi()),
                       std::to_string(ratio.counters.qp_minor_iters));
        RecordProperty("w2t2_minor_geometric_" + std::to_string(qp.mi()),
                       std::to_string(geom.counters.qp_minor_iters));
    }
}

TEST(SqpSolverElasticSeed, GeometricActivityEARNSItsMinorIterationsWhereTheGeometryIsThere) {
    // C-F5 = X-3, the earning half. A barrier iterate stands strictly off every BOUND, so the
    // degraded arm's only reachable activity is on ROWS -- and there the distance is the true
    // residual, negative on a violated row. Row-blocked, that IS the elastic working set.
    const QpProblem qp = w2_row_blocked_qp();
    const IpqpResult ires = w2_escaped(qp);
    ASSERT_EQ(ires.escape_reason, IpqpEscape::kInfeasibleSuspect);
    const IpqpInfeasibilityEvidence &ev = ires.infeasibility_evidence;
    ASSERT_TRUE(ev.fired);

    IpqpInfeasibilityEvidence geometric = ev;
    geometric.least_infeasible_s = Vec();
    geometric.least_infeasible_lambda_i = Vec();
    geometric.least_infeasible_zl = Vec();
    geometric.least_infeasible_zu = Vec();
    // THE UNSEEDED PARTNER carries the SAME evidence with only the POINT removed, so both arms
    // run at one rho_0 and the working set is the only thing that moves.
    IpqpInfeasibilityEvidence pointless = ev;
    pointless.least_infeasible_x = Vec();
    // THE mu GATE (T-F1): a barrier level of exactly 0 is never a genuine record, so a block with
    // its mu cleared must take the same geometric arm as one whose dual vectors are gone.
    IpqpInfeasibilityEvidence mu_cleared = ev;
    mu_cleared.least_infeasible_mu = 0.0;

    const W2LadderRun geom = w2_run_ladder(qp, &geometric);
    const W2LadderRun none = w2_run_ladder(qp, &pointless);
    const W2LadderRun mu0 = w2_run_ladder(qp, &mu_cleared);
    ASSERT_EQ(geom.report.qp_status, QpStatus::kOptimal);
    ASSERT_EQ(none.report.qp_status, QpStatus::kOptimal);
    ASSERT_EQ(mu0.report.qp_status, QpStatus::kOptimal);

    const SqpOptions opts;
    EXPECT_LT((geom.report.p_elastic - none.report.p_elastic).lpNorm<Eigen::Infinity>(),
              opts.qp.optimality_tol);
    EXPECT_NEAR(geom.report.slack_l1, none.report.slack_l1, opts.qp.optimality_tol);
    EXPECT_EQ(geom.report.usable, none.report.usable);
    EXPECT_EQ(geom.counters.diagnostics.elastic_escalations,
              none.counters.diagnostics.elastic_escalations);
    EXPECT_LT(geom.counters.qp_minor_iters, none.counters.qp_minor_iters);

    EXPECT_EQ(mu0.counters.qp_minor_iters, geom.counters.qp_minor_iters);
    EXPECT_EQ(mu0.counters.factorizations, geom.counters.factorizations);
    RecordProperty("w2t2f5_minor_geometric", std::to_string(geom.counters.qp_minor_iters));
    RecordProperty("w2t2f5_minor_unseeded", std::to_string(none.counters.qp_minor_iters));
}

TEST(SqpSolverElasticSeed, TheWorkingSetIsClassifiedAgainstTheWINDOWCLAMPEDBounds) {
    // C-F1 = X-1 = T-F4. zl/zu belong to the bounds the escaped solve ACTUALLY carried --
    // `max(lower, c - Delta)` / `min(upper, c + Delta)`, which is `e.qp`'s own original block --
    // so the original bounds skip exactly the window faces an unbounded variable is held by.
    const double window = 1.0;
    const QpProblem qp = w2_window_blocked_qp();
    ASSERT_FALSE(std::isfinite(qp.lower(0)));
    ASSERT_FALSE(std::isfinite(qp.upper(0)));
    const IpqpResult ires = w2_escaped(qp, window);
    ASSERT_EQ(ires.escape_reason, IpqpEscape::kInfeasibleSuspect);
    const IpqpInfeasibilityEvidence &ev = ires.infeasibility_evidence;
    ASSERT_TRUE(ev.fired);

    IpqpInfeasibilityEvidence pointless = ev;
    pointless.least_infeasible_x = Vec();
    const W2LadderRun seeded = w2_run_ladder(qp, &ev, window);
    const W2LadderRun none = w2_run_ladder(qp, &pointless, window);
    ASSERT_EQ(seeded.report.qp_status, QpStatus::kOptimal);
    ASSERT_EQ(none.report.qp_status, QpStatus::kOptimal);

    const SqpOptions opts;
    EXPECT_LT((seeded.report.p_elastic - none.report.p_elastic).lpNorm<Eigen::Infinity>(),
              opts.qp.optimality_tol);
    EXPECT_NEAR(seeded.report.slack_l1, none.report.slack_l1, opts.qp.optimality_tol);
    EXPECT_EQ(seeded.report.usable, none.report.usable);
    EXPECT_EQ(seeded.counters.diagnostics.elastic_escalations,
              none.counters.diagnostics.elastic_escalations);
    // AND IT EARNS: classified against the ORIGINAL bounds nothing here is classifiable at all,
    // so this strict inequality is precisely the window faces the effective box restores.
    EXPECT_LT(seeded.counters.qp_minor_iters, none.counters.qp_minor_iters);
    RecordProperty("w2t2f1_minor_seeded", std::to_string(seeded.counters.qp_minor_iters));
    RecordProperty("w2t2f1_minor_unseeded", std::to_string(none.counters.qp_minor_iters));
}

TEST(SqpSolverElasticSeed, AnEvidenceNormAboveTheLaddersCeilingIsCAPPEDAtIt) {
    // The cap, settled as a CAP -- DECLARED BREAK (placement bound): the cap is now the TIGHTER of
    // the escalation headroom (1e7) and the dual_mu safety margin (1e6), so this norm places at 1e6
    // with two rungs above it where amendment H placed it at 1e8 with none.
    const QpProblem qp = w2_box_blocked_qp(0.5);
    const IpqpResult ires = w2_escaped(qp);
    ASSERT_EQ(ires.escape_reason, IpqpEscape::kInfeasibleSuspect);
    IpqpInfeasibilityEvidence above = ires.infeasibility_evidence;
    above.dual_norm_start = 1.0e12;

    const W2LadderRun capped = w2_run_ladder(qp, &above);
    EXPECT_EQ(capped.report.qp_status, QpStatus::kOptimal);
    EXPECT_TRUE(capped.report.rho0_ceiling_hit);
    EXPECT_EQ(capped.counters.diagnostics.elastic_rho0_ceiling_hits, 1);
    EXPECT_DOUBLE_EQ(capped.report.rho_0,
                     kElasticRhoDualMuSafety / SqpOptions{}.qp.dual_regularization);
    EXPECT_EQ(capped.counters.diagnostics.elastic_escalations, 2);
    ASSERT_EQ(capped.report.elastic.ns, 1);
    EXPECT_DOUBLE_EQ(capped.report.elastic.qp.g(capped.report.elastic.n_orig),
                     kElasticRhoMax * capped.report.elastic.slack_scale(0));

    // THE OTHER CAP, on the same norm: at dual_mu = 1e-12 the safety margin allows 1e10, so the
    // ESCALATION HEADROOM binds instead and the placement is one rung under kElasticRhoMax.
    const W2LadderRun headroom =
        w2_run_ladder(qp, &above, std::numeric_limits<double>::infinity(), 1.0e-12);
    EXPECT_TRUE(headroom.report.rho0_ceiling_hit);
    EXPECT_DOUBLE_EQ(headroom.report.rho_0, kElasticRhoMax / kElasticRhoFactor);

    // WHERE THE FLOOR OUTRANKS THE CAP, A FLOOR-PRICED BLOCK IS NOT A CLAMP: at
    // dual_mu = 1e-3 the margin allows 1e1, under kElasticRhoInit, so this block's own price and
    // its placement are BOTH the floor -- `priced > cap` read TRUE on it, with nothing clamped.
    IpqpInfeasibilityEvidence cheap = ires.infeasibility_evidence;
    cheap.dual_norm_start = 3.0;
    const W2LadderRun unclamped =
        w2_run_ladder(qp, &cheap, std::numeric_limits<double>::infinity(), 1.0e-3);
    EXPECT_DOUBLE_EQ(unclamped.report.rho_0, kElasticRhoInit);
    EXPECT_FALSE(unclamped.report.rho0_ceiling_hit);
    EXPECT_EQ(unclamped.counters.diagnostics.elastic_rho0_ceiling_hits, 0);
    // AND ITS FALSE SIBLING IN THE SAME BAND: the 1e12 block IS placed below what it priced, so
    // the flag reads TRUE even though the FLOOR, not a cap, is what the placement equals.
    const W2LadderRun floored =
        w2_run_ladder(qp, &above, std::numeric_limits<double>::infinity(), 1.0e-3);
    EXPECT_DOUBLE_EQ(floored.report.rho_0, kElasticRhoInit);
    EXPECT_TRUE(floored.report.rho0_ceiling_hit);

    // AND THE ORDINARY ARM DOES NOT TRIP EITHER -- this fixture's own norm is under both caps.
    const W2LadderRun ordinary = w2_run_ladder(qp, &ires.infeasibility_evidence);
    EXPECT_LT(ires.infeasibility_evidence.dual_norm_start,
              kElasticRhoDualMuSafety / SqpOptions{}.qp.dual_regularization);
    EXPECT_FALSE(ordinary.report.rho0_ceiling_hit);
    EXPECT_EQ(ordinary.counters.diagnostics.elastic_rho0_ceiling_hits, 0);
    EXPECT_DOUBLE_EQ(ordinary.report.rho_0, ires.infeasibility_evidence.dual_norm_start);
}

TEST(SqpSolverElasticSeed, TheEscalationHeadroomIsTheOptionsNumberOfRungsBelowTheCeiling) {
    // TU-0: the headroom cap is kElasticRhoMax divided by kElasticRhoFactor
    // `elastic_rho_initial_headroom_rungs` times; 1 is the shipped one-rung headroom. dual_mu =
    // 1e-12 keeps the safety margin (1e10) out of the way, so the headroom is the binding cap, and
    // the floor outranks it where it reaches kElasticRhoInit (six rungs: 1e8 / 1e6 = 1e2).
    const QpProblem qp = w2_box_blocked_qp(0.5);
    const IpqpResult ires = w2_escaped(qp);
    ASSERT_EQ(ires.escape_reason, IpqpEscape::kInfeasibleSuspect);
    IpqpInfeasibilityEvidence above = ires.infeasibility_evidence;
    above.dual_norm_start = 1.0e12;
    ASSERT_EQ(SqpOptions{}.advanced.elastic_rho_initial_headroom_rungs, 1);
    double expected = kElasticRhoMax;
    for (Index k = 1; k <= 6; ++k) {
        SCOPED_TRACE(k);
        expected /= kElasticRhoFactor;
        const W2LadderRun run =
            w2_run_ladder(qp, &above, std::numeric_limits<double>::infinity(), 1.0e-12, k);
        EXPECT_DOUBLE_EQ(run.report.rho_0, std::max(kElasticRhoInit, expected));
        EXPECT_TRUE(run.report.rho0_ceiling_hit);
    }
    // More headroom leaves more rungs to climb: one rung of headroom places at 1e7 (one
    // escalation to the ceiling), three at 1e5 (three).
    const W2LadderRun one =
        w2_run_ladder(qp, &above, std::numeric_limits<double>::infinity(), 1.0e-12, 1);
    const W2LadderRun three =
        w2_run_ladder(qp, &above, std::numeric_limits<double>::infinity(), 1.0e-12, 3);
    EXPECT_DOUBLE_EQ(one.report.rho_0, kElasticRhoMax / kElasticRhoFactor);
    EXPECT_DOUBLE_EQ(three.report.rho_0,
                     kElasticRhoMax / (kElasticRhoFactor * kElasticRhoFactor * kElasticRhoFactor));
}

TEST(SqpSolverElasticSeed, ABlockThatNeverFIREDIsW1sLadderWhateverItsFieldsSay) {
    // C-F6 = X-2 = T-F1. Size validity is not evidence validity: a reused or hand-shaped block
    // can carry a full-sized point, full-sized duals, a positive mu and a huge start norm and
    // still never have fired. `fired` gates BOTH the placement and the seed, not the producer.
    const QpProblem qp = w2_inconsistent_rows_qp();
    const IpqpResult ires = w2_escaped(qp);
    ASSERT_EQ(ires.escape_reason, IpqpEscape::kInfeasibleSuspect);
    IpqpInfeasibilityEvidence unfired = ires.infeasibility_evidence;
    ASSERT_TRUE(unfired.fired);
    ASSERT_EQ(unfired.least_infeasible_x.size(), qp.n());
    ASSERT_EQ(unfired.least_infeasible_s.size(), qp.mi());
    ASSERT_EQ(unfired.least_infeasible_lambda_i.size(), qp.mi());
    ASSERT_EQ(unfired.least_infeasible_zl.size(), qp.n());
    ASSERT_EQ(unfired.least_infeasible_zu.size(), qp.n());
    ASSERT_GT(unfired.least_infeasible_mu, 0.0);
    unfired.fired = false;
    unfired.dual_norm_start = 1.0e6;

    const W2LadderRun w1 = w2_run_ladder(qp, nullptr);
    const W2LadderRun degraded = w2_run_ladder(qp, &unfired);
    EXPECT_FALSE(degraded.report.rho0_ceiling_hit);
    // THE FLOOR, NOT THE 1e6: the ladder is entered at exactly the unseeded ladder's penalty.
    EXPECT_DOUBLE_EQ(
        degraded.report.elastic.qp.g(degraded.report.elastic.n_orig),
        w2_final_rho(kElasticRhoInit, degraded.counters.diagnostics.elastic_escalations) *
            degraded.report.elastic.slack_scale(0));
    EXPECT_EQ(w1.report.qp_status, degraded.report.qp_status);
    EXPECT_EQ(w1.report.closed, degraded.report.closed);
    EXPECT_EQ(w1.report.reduced, degraded.report.reduced);
    EXPECT_EQ(w1.report.promises_f, degraded.report.promises_f);
    EXPECT_EQ(w1.report.usable, degraded.report.usable);
    EXPECT_DOUBLE_EQ(w1.report.slack_l1, degraded.report.slack_l1);
    EXPECT_EQ(w1.counters.qp_minor_iters, degraded.counters.qp_minor_iters);
    EXPECT_EQ(w1.counters.factorizations, degraded.counters.factorizations);
    EXPECT_EQ(w1.counters.diagnostics.elastic_escalations,
              degraded.counters.diagnostics.elastic_escalations);
}

TEST(SqpSolverElasticSeed, ADefaultConstructedEvidenceBlockIsW1sLadderExactly) {
    // P5's shape: a caller with nothing to say gets the unseeded ladder's behaviour -- the same
    // penalty, the same (absent) seed, the same verdict, the same counters. An evidence arm that
    // never fired can only be the unseeded ladder, or the fallback would have changed the tier it
    // replaced.
    const QpProblem qp = w2_inconsistent_rows_qp();
    const IpqpInfeasibilityEvidence empty;
    const W2LadderRun w1 = w2_run_ladder(qp, nullptr);
    const W2LadderRun degraded = w2_run_ladder(qp, &empty);

    EXPECT_EQ(w1.report.qp_status, degraded.report.qp_status);
    EXPECT_EQ(w1.report.usable, degraded.report.usable);
    EXPECT_DOUBLE_EQ(w1.report.slack_l1, degraded.report.slack_l1);
    EXPECT_EQ(w1.counters.qp_minor_iters, degraded.counters.qp_minor_iters);
    EXPECT_EQ(w1.counters.factorizations, degraded.counters.factorizations);
    EXPECT_EQ(w1.counters.diagnostics.elastic_escalations,
              degraded.counters.diagnostics.elastic_escalations);
    EXPECT_DOUBLE_EQ(w1.report.elastic.qp.g(w1.report.elastic.n_orig),
                     degraded.report.elastic.qp.g(degraded.report.elastic.n_orig));
}

// ===========================================================================
// THE CERTIFIED FALLBACK'S CONTRACT: pins P1-P7, on hand-built inputs.
// ===========================================================================

namespace {

/// One direct call to the fallback, with everything it can write back.
struct W2FallbackRun {
    QpSolution qs;
    std::optional<ElasticLadderReport> report;
    SqpCounters counters;
    SqpMajorRow row;
    SqpFallbackVerdictTraceEvent verdict;
};

/// `engine_tr` is the ENGINE's own radius: finite, it caps the elastic slacks too and is how a
/// rung A the engine DECLINES is provoked (sqp_solver.h's ELASTIC TIER note, "one configuration
/// is not covered"). `window` is the driver's own `min(delta, tr_radius)`.
W2FallbackRun w2_run_fallback(const QpProblem &qp, const IpqpInfeasibilityEvidence &evidence,
                              double window = std::numeric_limits<double>::infinity(),
                              double engine_tr = std::numeric_limits<double>::infinity(),
                              const SqpMajorRow &row_in = SqpMajorRow{}, bool prime = false,
                              double dual_mu = SqpOptions{}.qp.dual_regularization) {
    SqpOptions opts;
    opts.qp.trust_region_radius = engine_tr;
    // THE SECOND CAP'S OWN LEVER: the placement bound reads `dual_mu`, so a pin on that cap
    // must be able to move it -- the engine below is built from the same options object.
    opts.qp.dual_regularization = dual_mu;
    QpEngine engine(opts.qp, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{});
    const NlpEval ev;
    const QpSolveOverrides overrides;
    // PRIMED: the engine has already solved THIS qp once, which is the state the driver's own
    // engine is in when it reaches the fallback (X-5). The analysed pattern is then retained.
    if (prime) {
        (void)engine.solve(qp, overrides);
    }
    W2FallbackRun run;
    run.row = row_in;
    run.qs = certified_feasibility_fallback(engine, qp, ev, nullptr, evidence, overrides, opts,
                                            window, run.counters, run.row, run.report, run.verdict);
    return run;
}

/// The unseeded ladder's BODY, on its own engine: `engine.solve(qp, overrides)` and nothing else.
/// P4 compares against this rather than against pinned literals.
QpSolution w2_cold_walk(const QpProblem &qp,
                        double engine_tr = std::numeric_limits<double>::infinity(),
                        bool prime = false) {
    SqpOptions opts;
    opts.qp.trust_region_radius = engine_tr;
    QpEngine engine(opts.qp, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{});
    if (prime) {
        (void)engine.solve(qp, QpSolveOverrides{});
    }
    return engine.solve(qp, QpSolveOverrides{});
}

/// A FEASIBLE subproblem carrying a hand-built FIRED block: the false-suspicion case.
/// The point is a real interior one, the norm an ordinary mid-ladder value.
IpqpInfeasibilityEvidence w2_hand_built_evidence() {
    IpqpInfeasibilityEvidence ev;
    ev.fired = true;
    ev.least_infeasible_x = (Vec(2) << 2.0, 2.0).finished();
    ev.least_infeasible_primal = 1.0;
    ev.farkas_corroborated = true;
    ev.dual_norm_start = 3.0;
    return ev;
}

/// THE ROW'S IDENTITY SET: every SqpMajorRow field EXCEPT the two telemetry scalars the
/// fallback copies from the evidence, which are asserted separately as pass-throughs.
auto w2_row_identity(const SqpMajorRow &r) {
    return std::tie(r.trial, r.f, r.stationarity, r.feasibility, r.complementarity, r.kkt_residual,
                    r.violation_l1, r.tr_radius, r.mu, r.step_norm, r.qp_solved, r.qp_status,
                    r.qp_minor_iters, r.qp_factorizations, r.region_limited, r.verdict,
                    r.soc_applied, r.elastic_applied, r.elastic_rho0_ceiling_hit,
                    r.watchdog_restored);
}

/// FIELD-COMPLETE IDENTITY: every member of the output objects, and a
/// handful-of-fields comparator would let an evidence-conditioned write to any other field
/// through.
///
/// GENERATED FROM THE X-MACRO TABLES, not hand-listed
/// in declaration order: four counter folds fell outside the hand list, and a
/// generated comparator cannot fall behind the struct at all. Order is still the table's,
/// which is still the declaration's (`solver_counters.h`'s `offsetof` assert).
void w2_expect_same_ssn_counters(const SsnCounters &a, const SsnCounters &b,
                                 const std::string &tag) {
#define HVEN_TEST_SAME(f, absent, doc) EXPECT_EQ(a.f, b.f) << tag << " " #f;
    HVEN_SSN_COUNTERS_FIELDS(HVEN_TEST_SAME)
#undef HVEN_TEST_SAME
}

void w2_expect_same_ipqp_counters(const IpqpCounters &a, const IpqpCounters &b,
                                  const std::string &tag) {
#define HVEN_TEST_SAME(f, absent, doc) EXPECT_EQ(a.f, b.f) << tag << " " #f;
    HVEN_IPQP_COUNTERS_FIELDS(HVEN_TEST_SAME)
#undef HVEN_TEST_SAME
}

void w2_expect_same_witness_counters(const hven::test::WitnessView &a,
                                     const hven::test::WitnessView &b, const std::string &tag) {
#define HVEN_TEST_SAME(f, absent, doc) EXPECT_EQ(a.f, b.f) << tag << " " #f;
    HVEN_TEST_WITNESS_VIEW(HVEN_TEST_SAME)
#undef HVEN_TEST_SAME
}

void w2_expect_same_sqp_counters(const SqpCounters &a, const SqpCounters &b,
                                 const std::string &tag) {
#define HVEN_TEST_SAME(f, absent, doc) EXPECT_EQ(a.f, b.f) << tag << " " #f;
    HVEN_SQP_COUNTERS_FIELDS(HVEN_TEST_SAME)
#undef HVEN_TEST_SAME
#define HVEN_TEST_SAME(f, absent, doc) EXPECT_EQ(a.diagnostics.f, b.diagnostics.f) << tag << " " #f;
    HVEN_SQP_DIAGNOSTIC_COUNTERS_FIELDS(HVEN_TEST_SAME)
#undef HVEN_TEST_SAME
    w2_expect_same_ssn_counters(a.diagnostics.ssn, b.diagnostics.ssn, tag);
    w2_expect_same_ipqp_counters(a.diagnostics.ipqp, b.diagnostics.ipqp, tag);
    w2_expect_same_witness_counters(hven::test::witness_view(a.diagnostics.experimental),
                                    hven::test::witness_view(b.diagnostics.experimental), tag);
#define HVEN_TEST_SAME(f, absent, doc)                                                             \
    EXPECT_EQ(a.diagnostics.terminal_certificate.f, b.diagnostics.terminal_certificate.f)          \
        << tag << " " #f;
    HVEN_TERMINAL_CERTIFICATE_COUNTERS_FIELDS(HVEN_TEST_SAME)
#undef HVEN_TEST_SAME
}

// `skip_symbolic`: the P4-primed-engine arm's OWN cost claim (rung A displaces the analysed
// pattern) makes symbolic_analyses differ by construction -- skip just that field there.
void w2_expect_same_qp_counters(const QpCounters &a, const QpCounters &b, const std::string &tag,
                                bool skip_symbolic = false) {
    EXPECT_EQ(a.factorizations, b.factorizations) << tag << " factorizations";
    EXPECT_EQ(a.diagnostics.schur_updates, b.diagnostics.schur_updates) << tag << " schur_updates";
    EXPECT_EQ(a.minor_iters, b.minor_iters) << tag << " minor_iters";
    EXPECT_EQ(a.diagnostics.eqp_refine_steps, b.diagnostics.eqp_refine_steps)
        << tag << " eqp_refine_steps";
    EXPECT_EQ(a.diagnostics.border_refine_steps, b.diagnostics.border_refine_steps)
        << tag << " border_refine_steps";
    EXPECT_EQ(a.diagnostics.suspect_escalations, b.diagnostics.suspect_escalations)
        << tag << " suspect_escalations";
    EXPECT_EQ(a.diagnostics.k0_reused, b.diagnostics.k0_reused) << tag << " k0_reused";
    if (!skip_symbolic) {
        EXPECT_EQ(a.symbolic_analyses, b.symbolic_analyses) << tag << " symbolic_analyses";
    }
    EXPECT_EQ(a.diagnostics.ws_adds, b.diagnostics.ws_adds) << tag << " ws_adds";
    EXPECT_EQ(a.diagnostics.ws_drops, b.diagnostics.ws_drops) << tag << " ws_drops";
    EXPECT_EQ(a.diagnostics.shift_adds, b.diagnostics.shift_adds) << tag << " shift_adds";
    EXPECT_EQ(a.diagnostics.degenerate_steps, b.diagnostics.degenerate_steps)
        << tag << " degenerate_steps";
    EXPECT_EQ(a.diagnostics.degenerate_run_max, b.diagnostics.degenerate_run_max)
        << tag << " degenerate_run_max";
    EXPECT_EQ(a.diagnostics.ws_adds_bound, b.diagnostics.ws_adds_bound) << tag << " ws_adds_bound";
    EXPECT_EQ(a.diagnostics.ws_drops_bound, b.diagnostics.ws_drops_bound)
        << tag << " ws_drops_bound";
    EXPECT_EQ(a.diagnostics.distinct_ineq_added, b.diagnostics.distinct_ineq_added)
        << tag << " distinct_ineq_added";
    EXPECT_EQ(a.diagnostics.distinct_bound_added, b.diagnostics.distinct_bound_added)
        << tag << " distinct_bound_added";
    EXPECT_EQ(a.diagnostics.drop_ties, b.diagnostics.drop_ties) << tag << " drop_ties";
    EXPECT_EQ(a.diagnostics.ratio_ties, b.diagnostics.ratio_ties) << tag << " ratio_ties";
}

void w2_expect_same_solution(const QpSolution &a, const QpSolution &b, const std::string &tag) {
    EXPECT_EQ(a.status, b.status) << tag;
    EXPECT_EQ(a.x, b.x) << tag;
    EXPECT_EQ(a.lambda_e, b.lambda_e) << tag;
    EXPECT_EQ(a.lambda_i, b.lambda_i) << tag;
    EXPECT_EQ(a.z, b.z) << tag;
    EXPECT_EQ(a.bound_state, b.bound_state) << tag;
    EXPECT_EQ(a.ineq_active, b.ineq_active) << tag;
    w2_expect_same_qp_counters(a.counters, b.counters, tag + " counters");
    EXPECT_EQ(a.tr_active, b.tr_active) << tag;
}

void w2_expect_same_sparse(const SpMatRM &a, const SpMatRM &b, const std::string &tag) {
    ASSERT_EQ(a.rows(), b.rows()) << tag;
    ASSERT_EQ(a.cols(), b.cols()) << tag;
    EXPECT_EQ(a.nonZeros(), b.nonZeros()) << tag;
    // GUARDED: Eigen's sum() asserts on a 0-row/0-col matrix in Debug, and these fixtures carry
    // empty Ai blocks -- an empty pair is already settled by the two dimension asserts.
    if (a.rows() > 0 && a.cols() > 0) {
        EXPECT_EQ((a - b).norm(), 0.0) << tag;
    }
}

void w2_expect_same_qp(const QpProblem &a, const QpProblem &b, const std::string &tag) {
    w2_expect_same_sparse(a.H, b.H, tag + " H");
    EXPECT_EQ(a.g, b.g) << tag << " g";
    w2_expect_same_sparse(a.Ae, b.Ae, tag + " Ae");
    w2_expect_same_sparse(a.Ai, b.Ai, tag + " Ai");
    EXPECT_EQ(a.be, b.be) << tag << " be";
    EXPECT_EQ(a.bi, b.bi) << tag << " bi";
    EXPECT_EQ(a.lower, b.lower) << tag << " lower";
    EXPECT_EQ(a.upper, b.upper) << tag << " upper";
}

void w2_expect_same_elastic(const ElasticQp &a, const ElasticQp &b, const std::string &tag) {
    w2_expect_same_qp(a.qp, b.qp, tag + " qp");
    EXPECT_EQ(a.n_orig, b.n_orig) << tag << " n_orig";
    EXPECT_EQ(a.ns, b.ns) << tag << " ns";
    EXPECT_EQ(a.eq_slack, b.eq_slack) << tag << " eq_slack";
    EXPECT_EQ(a.ineq_slack, b.ineq_slack) << tag << " ineq_slack";
    EXPECT_EQ(a.violation_l1, b.violation_l1) << tag << " violation_l1";
    EXPECT_EQ(a.p_ref, b.p_ref) << tag << " p_ref";
    EXPECT_EQ(a.slack_scale, b.slack_scale) << tag << " slack_scale";
}

void w2_expect_same_report(const ElasticLadderReport &a, const ElasticLadderReport &b,
                           const std::string &tag) {
    w2_expect_same_elastic(a.elastic, b.elastic, tag + " elastic");
    w2_expect_same_solution(a.qs_e, b.qs_e, tag + " qs_e");
    EXPECT_EQ(a.p_elastic, b.p_elastic) << tag << " p_elastic";
    EXPECT_EQ(a.slack_l1, b.slack_l1) << tag << " slack_l1";
    EXPECT_EQ(a.closed, b.closed) << tag << " closed";
    EXPECT_EQ(a.reduced, b.reduced) << tag << " reduced";
    EXPECT_EQ(a.promises_f, b.promises_f) << tag << " promises_f";
    EXPECT_EQ(a.usable, b.usable) << tag << " usable";
    EXPECT_EQ(a.qp_status, b.qp_status) << tag << " qp_status";
    EXPECT_EQ(a.qp_minor_iters, b.qp_minor_iters) << tag << " qp_minor_iters";
    EXPECT_EQ(a.qp_factorizations, b.qp_factorizations) << tag << " qp_factorizations";
    EXPECT_EQ(a.step_norm, b.step_norm) << tag << " step_norm";
    EXPECT_EQ(a.rho_0, b.rho_0) << tag << " rho_0";
    EXPECT_EQ(a.rho0_ceiling_hit, b.rho0_ceiling_hit) << tag << " rho0_ceiling_hit";
}

/// The penalty a report's ladder ran its LAST rung at. It is the FIRST rung's only where the
/// ladder did not escalate -- the ceiling CLAMPS, so a climbed ladder is not invertible.
double w2_last_rung_rho(const ElasticLadderReport &r) {
    return r.elastic.qp.g(r.elastic.n_orig) / r.elastic.slack_scale(0);
}

} // namespace

TEST(SqpSolverCertifiedFallback, P1TheEvidencePlacesRungAsFirstRungBetweenTheFloorAndTheCeiling) {
    // P1 AT BOTH ENDS, the placement rule: rho_0 = max(kElasticRhoInit, min(dual_norm_start, 1e7,
    // kElasticRhoDualMuSafety / dual_mu)). The FLOOR keeps the fallback's ladder from being
    // entered cheaper than the unseeded ladder; the two caps are pinned by the clamped arm below.
    const QpProblem feasible = w2_box_blocked_qp(10.0);
    IpqpInfeasibilityEvidence below = w2_hand_built_evidence();
    below.dual_norm_start = 1.0;
    IpqpInfeasibilityEvidence between = below;
    between.dual_norm_start = 1.0e5;

    const W2FallbackRun floored = w2_run_fallback(feasible, below);
    const W2FallbackRun placed = w2_run_fallback(feasible, between);
    ASSERT_TRUE(floored.report.has_value());
    ASSERT_TRUE(placed.report.has_value());
    // THIS FIXTURE'S LADDER SHUTS ON ITS FIRST RUNG, which is what makes the penalty carried on
    // the report the FIRST rung's and rho_0 readable exactly rather than up to the clamp.
    ASSERT_EQ(floored.counters.diagnostics.elastic_escalations, 0);
    ASSERT_EQ(placed.counters.diagnostics.elastic_escalations, 0);

    EXPECT_DOUBLE_EQ(w2_last_rung_rho(*floored.report), kElasticRhoInit);
    EXPECT_DOUBLE_EQ(w2_last_rung_rho(*placed.report), between.dual_norm_start);
    EXPECT_FALSE(floored.report->rho0_ceiling_hit);
    EXPECT_FALSE(placed.report->rho0_ceiling_hit);

    // THE CLAMPED ARM ON THE INFEASIBLE FIXTURE (a declared break): the cap is the dual_mu
    // safety margin, not kElasticRhoMax, so the ladder now STARTS at 1e6 and still has two rungs
    // above it -- where amendment H's ceiling placed it at 1e8 with no escalation possible.
    const QpProblem blocked = w2_box_blocked_qp(0.5);
    IpqpInfeasibilityEvidence above = w2_escaped(blocked).infeasibility_evidence;
    above.dual_norm_start = 1.0e12;
    const W2FallbackRun capped = w2_run_fallback(blocked, above);
    ASSERT_TRUE(capped.report.has_value());
    EXPECT_DOUBLE_EQ(capped.report->rho_0,
                     kElasticRhoDualMuSafety / SqpOptions{}.qp.dual_regularization);
    EXPECT_EQ(capped.counters.diagnostics.elastic_escalations, 2);
    EXPECT_DOUBLE_EQ(w2_last_rung_rho(*capped.report), kElasticRhoMax);
    EXPECT_TRUE(capped.report->rho0_ceiling_hit);
    EXPECT_EQ(capped.counters.diagnostics.elastic_rho0_ceiling_hits, 1);

    // THE MEASURED BLOCK, ON THE SAME FIXTURE, through the forward map: a ladder that climbs
    // saturates, so its start is pinned by where it ENDS given the rungs it spent.
    const IpqpResult ires = w2_escaped(blocked);
    ASSERT_EQ(ires.escape_reason, IpqpEscape::kInfeasibleSuspect);
    const IpqpInfeasibilityEvidence &measured = ires.infeasibility_evidence;
    ASSERT_GT(measured.dual_norm_start, kElasticRhoInit);
    ASSERT_LT(measured.dual_norm_start, kElasticRhoMax) << "the measured arm must be a middle";
    const W2FallbackRun climbed = w2_run_fallback(blocked, measured);
    ASSERT_TRUE(climbed.report.has_value());
    const Index rungs = climbed.counters.diagnostics.elastic_escalations;
    EXPECT_DOUBLE_EQ(w2_last_rung_rho(*climbed.report),
                     w2_final_rho(measured.dual_norm_start, rungs));
    EXPECT_NE(w2_final_rho(measured.dual_norm_start, rungs), w2_final_rho(kElasticRhoInit, rungs))
        << "at these rungs the evidence's placement must still be distinguishable from W1's";
}

TEST(SqpSolverCertifiedFallback, P2ClosedSlacksDisproveTheSuspicionAndCarryTheMultipliers) {
    // P2 is the FALSE suspicion, and it needs no driver and no provoked
    // escape: a demonstrably FEASIBLE subproblem with a hand-built fired block. Rung A shuts the
    // relaxation, so the answer IS the unrelaxed subproblem's -- the l1 exact-penalty property.
    const QpProblem qp = w2_box_blocked_qp(10.0);
    const W2FallbackRun run = w2_run_fallback(qp, w2_hand_built_evidence());
    ASSERT_TRUE(run.report.has_value());
    EXPECT_EQ(run.qs.status, QpStatus::kOptimal);
    EXPECT_TRUE(run.report->closed);
    EXPECT_EQ(run.counters.elastic_activations, 1);

    const SqpOptions opts;
    const Vec slacks = run.report->elastic.slack_violations(run.report->qs_e.x);
    ASSERT_EQ(run.report->elastic.ns, 1) << "the row IS relaxed at p_ref, or nothing is pinned";
    EXPECT_LE(slacks.lpNorm<Eigen::Infinity>(), opts.common.feasibility_tol);
    EXPECT_LE(run.report->slack_l1, opts.common.feasibility_tol);

    const QpSolution walk = w2_cold_walk(qp);
    ASSERT_EQ(walk.status, QpStatus::kOptimal);
    EXPECT_LT((run.qs.x - walk.x).lpNorm<Eigen::Infinity>(), opts.qp.optimality_tol);
    // THE MULTIPLIERS ARE CARRIED, not zeroed: `closed` is exactly the condition under which they
    // are the unrelaxed subproblem's own prices rather than penalty parameters.
    ASSERT_EQ(run.qs.lambda_e.size(), 1);
    EXPECT_LT((run.qs.lambda_e - walk.lambda_e).lpNorm<Eigen::Infinity>(), opts.qp.optimality_tol);
    EXPECT_GT(std::abs(walk.lambda_e(0)), 1.0) << "a zeroed carry must be visible here";
}

TEST(SqpSolverCertifiedFallback, P2bOpenButReducedSlacksReturnKOptimalWithMultipliersZEROED) {
    // PLAN SECTION 2's CONTRACT ROW 2, the one P2 does not reach: the relaxation is USABLE but
    // still OPEN, so the step is judged normally and the prices are penalty parameters rather
    // than the subproblem's own -- `elastic_project` zeroes them, and that is the pin.
    const QpProblem qp = w2_box_blocked_qp(0.5);
    const IpqpResult ires = w2_escaped(qp);
    ASSERT_EQ(ires.escape_reason, IpqpEscape::kInfeasibleSuspect);
    const W2FallbackRun run = w2_run_fallback(qp, ires.infeasibility_evidence);

    ASSERT_TRUE(run.report.has_value());
    EXPECT_TRUE(run.report->usable);
    EXPECT_FALSE(run.report->closed) << "row 2 is the OPEN one, or this is P2 again";
    EXPECT_TRUE(run.report->reduced);
    EXPECT_GT(run.report->slack_l1, SqpOptions{}.common.feasibility_tol);
    EXPECT_EQ(run.qs.status, QpStatus::kOptimal);
    // ZEROED, NOT CARRIED: `carry_multipliers` is `prices_verified` (closed and not taken), and
    // a body that used `usable` here would feed lambda_e forced to rho by stationarity in s_j
    // straight into eval_hess.
    ASSERT_GT(run.qs.lambda_e.size(), 0);
    EXPECT_TRUE(run.qs.lambda_e.isZero(0.0)) << run.qs.lambda_e.transpose();
    EXPECT_TRUE(run.qs.z.isZero(0.0)) << run.qs.z.transpose();
    EXPECT_EQ(run.counters.elastic_activations, 1);
}

TEST(SqpSolverCertifiedFallback, P3AnExhaustedLadderCertifiesInfeasibleWithItsReportAttached) {
    // P3 ON THE ANTIPARALLEL-EQUALITY SHAPE: the relaxation is still
    // materially open at the ladder's ceiling, so the fallback returns the elastic tier's OWN
    // certificate class -- never the barrier kernel's signature promoted to one.
    const QpProblem qp = w2_antiparallel_eq_qp();
    const IpqpResult ires = w2_escaped(qp);
    ASSERT_EQ(ires.escape_reason, IpqpEscape::kInfeasibleSuspect);
    const W2FallbackRun run = w2_run_fallback(qp, ires.infeasibility_evidence);

    ASSERT_TRUE(run.report.has_value());
    EXPECT_EQ(run.qs.status, QpStatus::kInfeasible);
    EXPECT_EQ(run.report->qp_status, QpStatus::kOptimal) << "exhausted, not declined";
    EXPECT_FALSE(run.report->usable);
    EXPECT_FALSE(run.report->closed);
    EXPECT_FALSE(run.report->reduced);
    EXPECT_GT(run.report->slack_l1, SqpOptions{}.common.feasibility_tol);
    EXPECT_EQ(run.counters.elastic_activations, 1);
    EXPECT_GT(run.counters.diagnostics.elastic_escalations, 0);
    // THE RETURNED SOLUTION CARRIES NO COUNTERS: every rung is already in `counters`, and the
    // driver adds whatever it is handed to the same totals.
    EXPECT_EQ(run.qs.counters.minor_iters, 0);
    EXPECT_EQ(run.qs.counters.factorizations, 0);
    EXPECT_GT(run.counters.qp_minor_iters, 0);
}

TEST(SqpSolverCertifiedFallback, P3TheEscapeBranchCONSUMESTheAttachedLadderRatherThanRerunningIt) {
    // WHAT THIS PINS: the ONE-ACTIVATION COST DIFFERENCE between consuming the attached
    // report and re-running the ladder, on the FREE FUNCTION (`++elastic_activations`
    // lives inside run_elastic_ladder) -- not the driver's own ternary.
    const QpProblem qp = w2_antiparallel_eq_qp();
    const IpqpResult ires = w2_escaped(qp);
    W2FallbackRun run = w2_run_fallback(qp, ires.infeasibility_evidence);
    ASSERT_TRUE(run.report.has_value());
    ASSERT_EQ(run.counters.elastic_activations, 1);

    // THE DRIVER'S TERNARY ITSELF is verified by reading, not exercised here: no fixture
    // drives SqpSolver's escape branch onto an ATTACHED report (measured -- the ternary is
    // reached only with an empty optional). Its driver-level pin is
    // T7TheEscapeBranchTernaryCONSUMESAnAttachedReport, further below.
    SqpOptions opts;
    QpEngine engine(opts.qp, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{});
    const ElasticSeedSource failed_arm{&run.qs, nullptr};
    const ElasticLadderReport rerun = run_elastic_ladder(
        engine, qp, failed_arm, std::numeric_limits<double>::infinity(), opts, run.counters);
    EXPECT_EQ(run.counters.elastic_activations, 2) << "a second run is what the ternary avoids";
    EXPECT_FALSE(rerun.usable);
}

TEST(SqpSolverCertifiedFallback, P4ARefusedRungAReturnsTheColdWalkCounterForCounter) {
    // P4 is COUNTERS-identical rather than byte-identical.
    // A finite ENGINE radius caps the elastic slacks too, so rung A comes back non-kOptimal on a
    // problem the walk itself can still judge -- the uncovered class sqp_solver.h names.
    const double engine_tr = 1.0e-3;
    const QpProblem qp = w2_box_blocked_qp(0.5);
    const IpqpResult ires = w2_escaped(qp);
    ASSERT_EQ(ires.escape_reason, IpqpEscape::kInfeasibleSuspect);
    // AT THE FLOOR, so the floor retry has nothing to retry and the identity is the fallback's
    // original one: one activation, one decline, rung B. The retry arm is the second half of this
    // test.
    //
    // THE DECLINE IS THE ENGINE'S OWN: the finite radius caps the SLACKS too, so the
    // elastic copy is genuinely infeasible inside the window and kInfeasible is the right
    // answer -- this refusal pin never rested on the misfire the verdict-site face refinement
    // covers.
    IpqpInfeasibilityEvidence floored = ires.infeasibility_evidence;
    floored.dual_norm_start = kElasticRhoInit;
    const W2FallbackRun run =
        w2_run_fallback(qp, floored, std::numeric_limits<double>::infinity(), engine_tr);
    const QpSolution walk = w2_cold_walk(qp, engine_tr);

    EXPECT_FALSE(run.report.has_value()) << "the refusal path attaches NOTHING";
    EXPECT_EQ(run.qs.status, walk.status);
    w2_expect_same_qp_counters(run.qs.counters, walk.counters, "P4");
    ASSERT_EQ(run.qs.x.size(), walk.x.size());
    EXPECT_LT((run.qs.x - walk.x).lpNorm<Eigen::Infinity>(), SqpOptions{}.qp.optimality_tol);
    // NON-VACUOUS AT BOTH ENDS: rung A really ran and was really declined, and rung B really
    // solved something -- a zero-cost walk would make the three counter pins meaningless.
    EXPECT_EQ(run.counters.elastic_activations, 1);
    EXPECT_EQ(run.counters.diagnostics.elastic_floor_retries, 0) << "already at the floor";
    EXPECT_EQ(run.counters.diagnostics.ipqp_fallback_rung_b, 1);
    // The escape counter counts the ACTIVATIONS this route raised, so a declined
    // rung A is charged here as well -- the ENTRY it classifies is `ipqp_fallback_rung_b`'s.
    EXPECT_EQ(run.counters.diagnostics.elastic_from_ipqp_escape, 1);
    EXPECT_GT(walk.counters.minor_iters, 0);
    EXPECT_GT(walk.counters.factorizations, 0);

    // THE RETRY ARM, on the SAME fixture with its own MEASURED placement (5.6e5, above the
    // floor): one more activation, and the walk the caller gets back is unchanged by it.
    const W2FallbackRun retried = w2_run_fallback(
        qp, ires.infeasibility_evidence, std::numeric_limits<double>::infinity(), engine_tr);
    ASSERT_GT(ires.infeasibility_evidence.dual_norm_start, kElasticRhoInit);
    EXPECT_EQ(retried.counters.elastic_activations, 2);
    EXPECT_EQ(retried.counters.diagnostics.elastic_floor_retries, 1);
    EXPECT_EQ(retried.counters.diagnostics.ipqp_fallback_rung_b, 1);
    EXPECT_EQ(retried.counters.diagnostics.elastic_from_ipqp_escape, 2)
        << "the attempt and its retry";
    EXPECT_FALSE(retried.report.has_value());
    w2_expect_same_qp_counters(retried.qs.counters, walk.counters, "P4 retried");
}

TEST(SqpSolverCertifiedFallback, P4bTheCeilingDeclineIsGONEUnderThePlacementBound) {
    // DECLARED BREAK (placement bound), AND THE LAW'S OWN PIN. P4b once entered rung A at
    // kElasticRhoMax on a FEASIBLE fixture and the walk returned a FALSE kInfeasible on the elastic
    // copy (the measured `dual_mu * rho` law). The bound caps that product, so rung A now SUCCEEDS.
    const QpProblem qp = w2_box_blocked_qp(10.0);
    IpqpInfeasibilityEvidence at_ceiling = w2_hand_built_evidence();
    at_ceiling.dual_norm_start = kElasticRhoMax;
    const W2FallbackRun run = w2_run_fallback(qp, at_ceiling);
    const QpSolution walk = w2_cold_walk(qp);

    ASSERT_TRUE(run.report.has_value()) << "rung A owns this answer now";
    EXPECT_DOUBLE_EQ(run.report->rho_0,
                     kElasticRhoDualMuSafety / SqpOptions{}.qp.dual_regularization);
    EXPECT_TRUE(run.report->rho0_ceiling_hit);
    EXPECT_TRUE(run.report->closed);
    EXPECT_EQ(run.counters.diagnostics.ipqp_suspicion_disproved, 1);
    EXPECT_EQ(run.counters.diagnostics.ipqp_fallback_rung_b, 0);
    EXPECT_EQ(run.counters.elastic_activations, 1);
    EXPECT_EQ(run.counters.diagnostics.elastic_floor_retries, 0) << "nothing was declined";
    // AND THE ANSWER IS THE WALK'S TO THE PENALTY'S OWN ACCURACY, not to opt_tol: agreement
    // degrades with rho_0 -- 1e-9 at the floor (P2's placement), measured 3.2e-8 here at 1e6.
    // MECHANISM NOT ESTABLISHED, the footprint attribution RETRACTED; the census below measures
    // the grid.
    ASSERT_EQ(walk.status, QpStatus::kOptimal);
    EXPECT_EQ(run.qs.status, QpStatus::kOptimal);
    ASSERT_EQ(run.qs.x.size(), walk.x.size());
    EXPECT_LT((run.qs.x - walk.x).lpNorm<Eigen::Infinity>(), 1.0e-7);

    // THE LAW ITSELF, from the other side: at dual_mu = 1e-8 the misfire needs rho >= 1e7, which
    // the bound forbids -- but a dual_mu of 1e-12 makes 1e7 SAFE (product 1e-5) and the headroom
    // cap places it there, so rung A succeeds at a rho that declined at the shipped dual_mu.
    const W2FallbackRun small_mu =
        w2_run_fallback(qp, at_ceiling, std::numeric_limits<double>::infinity(),
                        std::numeric_limits<double>::infinity(), SqpMajorRow{}, false, 1.0e-12);
    ASSERT_TRUE(small_mu.report.has_value());
    EXPECT_DOUBLE_EQ(small_mu.report->rho_0, kElasticRhoMax / kElasticRhoFactor);
    EXPECT_TRUE(small_mu.report->closed);

    // WHERE THE MISFIRE WAS. This FEASIBLE fixture at rho_0 = 1e7 and the shipped dual_mu = 1e-8
    // read a FALSE kInfeasible off a copy it can solve, unreachable through the evidence under
    // the placement bound but reachable through an override.
    //
    // DECLARED BREAK: EXPECT_NE(kOptimal) -> EXPECT_EQ(kOptimal), and the
    // ladder now CLOSES. The verdict-site face refinement removes border mode's own residue at
    // the classified point (row residual 6.5e-7 -> 1.7e-13, one refinement step).
    SqpOptions opts;
    QpEngine engine(opts.qp, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{});
    SqpCounters counters;
    const ElasticSeedSource evidence_arm{nullptr, &at_ceiling};
    const ElasticLadderReport misfire =
        run_elastic_ladder(engine, qp, evidence_arm, std::numeric_limits<double>::infinity(), opts,
                           counters, /*rho_0_override=*/1.0e7);
    EXPECT_EQ(misfire.qp_status, QpStatus::kOptimal) << "the copy IS feasible";
    EXPECT_TRUE(misfire.closed) << "and the relaxation shuts, so the answer is the original's";
    EXPECT_FALSE(misfire.rho0_ceiling_hit) << "an override is the caller's own, never a clamp";
    EXPECT_EQ(counters.diagnostics.elastic_rho0_ceiling_hits, 0);
}

TEST(SqpSolverCertifiedFallback, AnOverriddenPlacementIsVALIDATEDAndClampedIntoTheLaddersRange) {
    // THE OVERRIDE'S OWN BOUNDARY: it is CLAMPED rather than
    // read, so an unvalidated NaN would resolve to the floor and look like an ordinary placement
    // -- the same failure mode `window` two lines above is validated against.
    const QpProblem qp = w2_box_blocked_qp(10.0);
    const IpqpInfeasibilityEvidence evidence = w2_hand_built_evidence();
    const ElasticSeedSource arm{nullptr, &evidence};
    const double inf = std::numeric_limits<double>::infinity();
    SqpOptions opts;
    QpEngine engine(opts.qp, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{});
    SqpCounters counters;
    EXPECT_THROW(run_elastic_ladder(engine, qp, arm, inf, opts, counters,
                                    std::numeric_limits<double>::quiet_NaN()),
                 std::invalid_argument);
    EXPECT_THROW(run_elastic_ladder(engine, qp, arm, inf, opts, counters, 0.0),
                 std::invalid_argument);
    EXPECT_THROW(run_elastic_ladder(engine, qp, arm, inf, opts, counters, -1.0),
                 std::invalid_argument);
    EXPECT_EQ(counters.elastic_activations, 0) << "a throw at the boundary charges nothing";

    // AND THE CLAMP ITSELF, both arms -- dead code until this pin: an override below the floor
    // enters at the floor, one above the ceiling at kElasticRhoMax, and NEITHER is a ceiling hit
    // (no cap refused anything; the caller named the rung).
    const ElasticLadderReport low = run_elastic_ladder(engine, qp, arm, inf, opts, counters, 1.0);
    EXPECT_DOUBLE_EQ(low.rho_0, kElasticRhoInit);
    const ElasticLadderReport high =
        run_elastic_ladder(engine, qp, arm, inf, opts, counters, 1.0e30);
    EXPECT_DOUBLE_EQ(high.rho_0, kElasticRhoMax);
    EXPECT_FALSE(low.rho0_ceiling_hit);
    EXPECT_FALSE(high.rho0_ceiling_hit);
    EXPECT_EQ(counters.diagnostics.elastic_rho0_ceiling_hits, 0);
    EXPECT_EQ(counters.elastic_activations, 2) << "the two clamped runs, and neither throw";
}

TEST(SqpSolverCertifiedFallback, P4OnAPrimedEngineCostsTheAnalysisRungADisplaces) {
    // Rung B runs on the engine rung A JUST MUTATED, while P4's unseeded-ladder arm is a FRESH
    // engine. On a PRIMED engine -- the state the driver's own is in -- the unseeded ladder
    // re-solves the retained pattern
    // at zero analyses while rung B must re-analyse the original after rung A's augmented one.
    const double engine_tr = 1.0e-3;
    const QpProblem qp = w2_box_blocked_qp(0.5);
    const IpqpResult ires = w2_escaped(qp);
    const W2FallbackRun run =
        w2_run_fallback(qp, ires.infeasibility_evidence, std::numeric_limits<double>::infinity(),
                        engine_tr, SqpMajorRow{}, /*prime=*/true);
    const QpSolution walk = w2_cold_walk(qp, engine_tr, /*prime=*/true);

    ASSERT_FALSE(run.report.has_value());
    EXPECT_EQ(run.qs.status, walk.status);
    w2_expect_same_qp_counters(run.qs.counters, walk.counters, "P4 primed", /*skip_symbolic=*/true);
    EXPECT_LT((run.qs.x - walk.x).lpNorm<Eigen::Infinity>(), SqpOptions{}.qp.optimality_tol);
    // THE ONE COUNTER THAT DOES NOT MATCH, DECLARED rather than hidden: it is the contract's own
    // cost -- rung A displaces the analysed pattern, so rung B pays one analysis the unseeded
    // ladder does not.
    EXPECT_EQ(run.qs.counters.symbolic_analyses, 1);
    EXPECT_EQ(walk.counters.symbolic_analyses, 0);
    // THE MEASURED PLACEMENT IS ABOVE THE FLOOR HERE, so the floor retry runs before rung B -- and
    // the analysis claim above is unmoved by it (the retry re-installs the same elastic pattern).
    EXPECT_EQ(run.counters.diagnostics.elastic_floor_retries, 1);
}

TEST(SqpSolverCertifiedFallback, T3ARefusalWhoseWalkCertifiesInfeasibleCostsTwoActivations) {
    // THE REFUSAL ROUTE, ACCEPTED WITH DISCLOSURE. The refusal attaches no report, so a rung B that
    // itself certifies kInfeasible leaves the driver's escape branch with an empty optional and it
    // runs the unseeded ladder -- differently seeded, at the FLOOR rho. Two activations, one
    // subproblem.
    const double engine_tr = 1.0e-3;
    const QpProblem qp = w2_box_blocked_qp(0.5);
    const IpqpResult ires = w2_escaped(qp);
    // PLACED AT THE FLOOR, so the count this pin is named for is still two: the floor retry adds a
    // third activation on the measured placement, which the arm at the end of this test pins.
    IpqpInfeasibilityEvidence floored = ires.infeasibility_evidence;
    floored.dual_norm_start = kElasticRhoInit;
    W2FallbackRun run =
        w2_run_fallback(qp, floored, std::numeric_limits<double>::infinity(), engine_tr);
    ASSERT_FALSE(run.report.has_value());
    ASSERT_EQ(run.qs.status, QpStatus::kInfeasible);
    ASSERT_EQ(run.counters.elastic_activations, 1);

    SqpOptions opts;
    QpEngine engine(opts.qp, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{});
    const ElasticSeedSource failed_arm{&run.qs, nullptr};
    const ElasticLadderReport second = run_elastic_ladder(
        engine, qp, failed_arm, std::numeric_limits<double>::infinity(), opts, run.counters);
    EXPECT_EQ(run.counters.elastic_activations, 2);
    EXPECT_DOUBLE_EQ(second.elastic.qp.g(second.elastic.n_orig) / second.elastic.slack_scale(0),
                     w2_final_rho(kElasticRhoInit, run.counters.diagnostics.elastic_escalations));

    // AND WHAT THE FLOOR RETRY COSTS ON THIS PATH: the MEASURED placement is above the floor, so
    // the refusal spends a retry as well and the same disclosure becomes THREE activations.
    W2FallbackRun measured = w2_run_fallback(qp, ires.infeasibility_evidence,
                                             std::numeric_limits<double>::infinity(), engine_tr);
    ASSERT_EQ(measured.qs.status, QpStatus::kInfeasible);
    ASSERT_EQ(measured.counters.elastic_activations, 2);
    EXPECT_EQ(measured.counters.diagnostics.elastic_floor_retries, 1);
    QpEngine measured_engine(opts.qp, 0, hven::linear::DensePolicy::kNever,
                             hven::detail::QpExperimental{});
    const ElasticSeedSource measured_arm{&measured.qs, nullptr};
    (void)run_elastic_ladder(measured_engine, qp, measured_arm,
                             std::numeric_limits<double>::infinity(), opts, measured.counters);
    EXPECT_EQ(measured.counters.elastic_activations, 3);
}

TEST(SqpSolverCertifiedFallback, P5AnUnfiredEvidenceBlockNeverEntersRungAAtAll) {
    // P5 IS STRONGER THAN THE LADDER'S OWN FIRED GATE: not "rung A at the floor with no seed",
    // but rung A NOT ENTERED -- no activation charged, no report, the unseeded ladder's single cold
    // walk.
    const QpProblem qp = w2_antiparallel_eq_qp();
    const IpqpInfeasibilityEvidence unfired;
    ASSERT_FALSE(unfired.fired);
    const W2FallbackRun run = w2_run_fallback(qp, unfired);
    const QpSolution walk = w2_cold_walk(qp);

    EXPECT_EQ(run.counters.elastic_activations, 0);
    EXPECT_EQ(run.counters.diagnostics.elastic_escalations, 0);
    EXPECT_FALSE(run.report.has_value());
    EXPECT_EQ(run.qs.status, walk.status);
    EXPECT_EQ(run.qs.counters.minor_iters, walk.counters.minor_iters);
    EXPECT_EQ(run.qs.counters.factorizations, walk.counters.factorizations);
    EXPECT_EQ(run.qs.x, walk.x);

    // THE FIRED PARTNER, or the pin would pass on a fallback that never ran a ladder at all.
    IpqpInfeasibilityEvidence fired = w2_escaped(qp).infeasibility_evidence;
    ASSERT_TRUE(fired.fired);
    EXPECT_EQ(w2_run_fallback(qp, fired).counters.elastic_activations, 1);
}

TEST(SqpSolverCertifiedFallback, P6NoEvidenceContentMakesTheFallbackThrow) {
    // P6. The block is a PRECONDITION-FREE input: every arm degrades to "no hint" on a size or a
    // value it cannot use (the sibling free seams' convention), so no content is a throw.
    const QpProblem infeasible = w2_antiparallel_eq_qp();
    const QpProblem feasible = w2_box_blocked_qp(10.0);
    const IpqpInfeasibilityEvidence measured = w2_escaped(infeasible).infeasibility_evidence;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();

    std::vector<std::pair<const char *, IpqpInfeasibilityEvidence>> blocks;
    blocks.emplace_back("default", IpqpInfeasibilityEvidence{});
    blocks.emplace_back("measured", measured);
    IpqpInfeasibilityEvidence fired_empty;
    fired_empty.fired = true;
    blocks.emplace_back("fired but empty", fired_empty);
    IpqpInfeasibilityEvidence wrong_size = measured;
    wrong_size.least_infeasible_x = Vec::Zero(7);
    wrong_size.least_infeasible_s = Vec::Zero(3);
    blocks.emplace_back("wrong-sized point and duals", wrong_size);
    IpqpInfeasibilityEvidence nan_norm = measured;
    nan_norm.dual_norm_start = nan;
    nan_norm.least_infeasible_mu = nan;
    blocks.emplace_back("NaN norm and mu", nan_norm);
    IpqpInfeasibilityEvidence inf_norm = measured;
    inf_norm.dual_norm_start = inf;
    blocks.emplace_back("infinite norm", inf_norm);
    IpqpInfeasibilityEvidence nan_point = measured;
    nan_point.least_infeasible_x = Vec::Constant(infeasible.n(), nan);
    blocks.emplace_back("NaN point", nan_point);
    IpqpInfeasibilityEvidence negative = measured;
    negative.dual_norm_start = -1.0e9;
    negative.least_infeasible_mu = -1.0;
    blocks.emplace_back("negative norm and mu", negative);

    Index reached_rung_a = 0;
    for (const auto &[name, block] : blocks) {
        for (const QpProblem *qp : {&infeasible, &feasible}) {
            W2FallbackRun run;
            EXPECT_NO_THROW(run = w2_run_fallback(*qp, block)) << name;
            reached_rung_a += run.counters.elastic_activations;
        }
    }
    EXPECT_GT(reached_rung_a, 0) << "a loop that never entered rung A pins nothing about it";
}

TEST(SqpSolverCertifiedFallback, P7TheVerdictReadsNothingFromTheEvidenceBeyondItsThreeInputs) {
    // P7 BY MUTATION (amendment E), and it is what keeps section 6.3's signature from becoming a
    // certificate by the back door: `fired` selects the rung, the point seeds it, dual_norm_start
    // places rho_0 -- every OTHER field is inert on the QpSolution, the report and the counters.
    struct Fixture {
        const char *name;
        QpProblem qp;
    };
    const std::vector<Fixture> fixtures{{"exhausts", w2_antiparallel_eq_qp()},
                                        {"relaxes", w2_box_blocked_qp(0.5)}};
    for (const Fixture &f : fixtures) {
        const IpqpInfeasibilityEvidence base_block = w2_escaped(f.qp).infeasibility_evidence;
        ASSERT_TRUE(base_block.fired) << f.name;
        SqpMajorRow row_in;
        row_in.trial = 3;
        row_in.f = -1.5;
        row_in.verdict = StepVerdict::kAcceptObjectiveStep;
        row_in.elastic_applied = true;
        const W2FallbackRun base = w2_run_fallback(f.qp, base_block, 1.0, 1.0e6, row_in);
        ASSERT_TRUE(base.report.has_value()) << f.name;

        std::vector<std::pair<const char *, IpqpInfeasibilityEvidence>> mutated;
        auto add = [&](const char *what, auto &&edit) {
            IpqpInfeasibilityEvidence m = base_block;
            edit(m);
            mutated.emplace_back(what, m);
        };
        add("farkas_corroborated", [](auto &m) { m.farkas_corroborated = !m.farkas_corroborated; });
        add("exhaustion_route", [](auto &m) { m.exhaustion_route = !m.exhaustion_route; });
        add("primal_start", [](auto &m) { m.primal_start = 123.0; });
        add("primal_end", [](auto &m) { m.primal_end = 456.0; });
        add("primal_improvement", [](auto &m) { m.primal_improvement = 0.75; });
        add("dual_growth", [](auto &m) { m.dual_growth = 99.0; });
        add("dual_norm_end", [](auto &m) { m.dual_norm_end = 1.0e7; });
        add("dual_step_growth", [](auto &m) { m.dual_step_growth = 5.0; });
        add("window", [](auto &m) { m.window = 41; });
        add("least_infeasible_primal", [](auto &m) { m.least_infeasible_primal = 8.25; });
        add("farkas_residual", [](auto &m) { m.farkas_residual = 0.5; });
        add("farkas_gap", [](auto &m) { m.farkas_gap = 0.25; });

        for (const auto &[what, block] : mutated) {
            const std::string tag = std::string(f.name) + " / " + what;
            const W2FallbackRun run = w2_run_fallback(f.qp, block, 1.0, 1.0e6, row_in);
            w2_expect_same_solution(base.qs, run.qs, tag);
            ASSERT_TRUE(run.report.has_value()) << tag;
            w2_expect_same_report(*base.report, *run.report, tag);
            w2_expect_same_sqp_counters(base.counters, run.counters, tag);
            EXPECT_TRUE(w2_row_identity(base.row) == w2_row_identity(run.row)) << tag;
            // THE TWO TELEMETRY FIELDS ARE THE EXCEPTION, and they are PASS-THROUGHS: recorded
            // from the mutated block itself, never judged.
            EXPECT_DOUBLE_EQ(run.row.ipqp_least_infeasible_primal, block.least_infeasible_primal)
                << tag;
            EXPECT_EQ(run.row.ipqp_farkas_corroborated, block.farkas_corroborated) << tag;
        }
        // AND THE ONE FIELD THAT IS NOT INERT, so the loop above is a statement about the others:
        // moving dual_norm_start moves rho_0, and with it the ladder the report describes.
        IpqpInfeasibilityEvidence moved = base_block;
        moved.dual_norm_start = kElasticRhoMax * 10.0;
        const W2FallbackRun capped = w2_run_fallback(f.qp, moved, 1.0, 1.0e6, row_in);
        ASSERT_TRUE(capped.report.has_value()) << f.name;
        EXPECT_TRUE(capped.report->rho0_ceiling_hit) << f.name;
        EXPECT_FALSE(base.report->rho0_ceiling_hit) << f.name;
        EXPECT_NE(capped.counters.diagnostics.elastic_escalations,
                  base.counters.diagnostics.elastic_escalations)
            << f.name;
    }
}

TEST(SqpSolverCertifiedFallback, ANegativeOrNaNWindowIsREFUSEDAtBothPublicEntryPoints) {
    // CLAUDE.md section 4 at the two public free seams: an unvalidated window crosses the elastic
    // box silently (`lo = max(lower, p_ref - w)`, `up = min(upper, p_ref + w)`). P6's "no evidence
    // CONTENT throws" is untouched -- this is the WINDOW, not the block.
    const QpProblem qp = w2_antiparallel_eq_qp();
    const IpqpInfeasibilityEvidence fired = w2_escaped(qp).infeasibility_evidence;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    for (const double bad : {-1.0, nan}) {
        EXPECT_THROW(w2_run_fallback(qp, fired, bad), std::invalid_argument);
        SqpOptions opts;
        QpEngine engine(opts.qp, 0, hven::linear::DensePolicy::kNever,
                        hven::detail::QpExperimental{});
        SqpCounters out;
        const ElasticSeedSource no_hint;
        EXPECT_THROW((void)run_elastic_ladder(engine, qp, no_hint, bad, opts, out),
                     std::invalid_argument);
        EXPECT_EQ(out.elastic_activations, 0) << "a refused window charges nothing";
    }
    // +inf STAYS LEGAL, or the guard would have banned the unbounded-radius call the pins use.
    EXPECT_NO_THROW(w2_run_fallback(qp, fired, std::numeric_limits<double>::infinity()));
}

// ===========================================================================
// THE PARTITION, THE PLACEMENT BOUND AND THE RETRY: the fallback's counters.
// ===========================================================================

TEST(SqpSolverCertifiedFallback, ThePartitionOverFallbackEntriesIsCOMPLETEAndSumsToTheFiredOnes) {
    // AMENDMENT G's SUM DISCIPLINE, the escape census's own (solver_counters.h): every FIRED
    // entry lands in exactly one of disproved / relaxed / exhausted / rung_b, an UNFIRED one in
    // none, and the two unnamed arms are read off the returned status.
    const QpProblem feasible = w2_box_blocked_qp(10.0);
    const QpProblem blocked = w2_box_blocked_qp(0.5);
    const QpProblem antiparallel = w2_antiparallel_eq_qp();
    const IpqpInfeasibilityEvidence blocked_ev = w2_escaped(blocked).infeasibility_evidence;
    const IpqpInfeasibilityEvidence antiparallel_ev =
        w2_escaped(antiparallel).infeasibility_evidence;
    IpqpInfeasibilityEvidence floored = blocked_ev;
    floored.dual_norm_start = kElasticRhoInit;

    // ONE ENTRY OF EACH CLASS, on ONE counters object, so the identity is over a whole solve.
    SqpCounters out;
    const double inf = std::numeric_limits<double>::infinity();
    const NlpEval nlp_ev;
    const QpSolveOverrides overrides;
    struct Entry {
        const char *name;
        const QpProblem *qp;
        const IpqpInfeasibilityEvidence *evidence;
        double engine_tr;
        SqpTraceFallbackVerdict expect;
    };
    const IpqpInfeasibilityEvidence unfired;
    const std::vector<Entry> entries{
        {"disproved", &feasible, &blocked_ev, inf, SqpTraceFallbackVerdict::kDisproved},
        {"relaxed", &blocked, &blocked_ev, inf, SqpTraceFallbackVerdict::kRelaxed},
        {"exhausted", &antiparallel, &antiparallel_ev, inf, SqpTraceFallbackVerdict::kExhausted},
        {"rung_b", &blocked, &floored, 1.0e-3, SqpTraceFallbackVerdict::kRungB},
        {"unfired", &blocked, &unfired, inf, SqpTraceFallbackVerdict::kUnfired}};
    Index fired = 0;
    Index relaxed = 0;
    Index exhausted = 0;
    for (const Entry &e : entries) {
        SqpOptions opts;
        opts.qp.trust_region_radius = e.engine_tr;
        QpEngine engine(opts.qp, 0, hven::linear::DensePolicy::kNever,
                        hven::detail::QpExperimental{});
        SqpMajorRow row;
        std::optional<ElasticLadderReport> report;
        SqpFallbackVerdictTraceEvent verdict;
        const QpSolution qs =
            certified_feasibility_fallback(engine, *e.qp, nlp_ev, nullptr, *e.evidence, overrides,
                                           opts, inf, out, row, report, verdict);
        ASSERT_EQ(verdict.verdict, e.expect) << e.name;
        ASSERT_EQ(verdict.entered_rung_a, e.evidence->fired) << e.name;
        fired += e.evidence->fired ? 1 : 0;
        relaxed += verdict.verdict == SqpTraceFallbackVerdict::kRelaxed ? 1 : 0;
        exhausted += verdict.verdict == SqpTraceFallbackVerdict::kExhausted ? 1 : 0;
        // THE TWO UNNAMED ARMS ARE THE RETURNED STATUS: exhausted is the synthesized kInfeasible
        // on an ATTACHED report, relaxed the kOptimal on one.
        if (verdict.verdict == SqpTraceFallbackVerdict::kExhausted) {
            EXPECT_EQ(qs.status, QpStatus::kInfeasible) << e.name;
            EXPECT_TRUE(report.has_value()) << e.name;
        }
        if (verdict.verdict == SqpTraceFallbackVerdict::kRelaxed) {
            EXPECT_EQ(qs.status, QpStatus::kOptimal) << e.name;
            ASSERT_TRUE(report.has_value()) << e.name;
            EXPECT_FALSE(report->closed) << e.name;
        }
    }

    EXPECT_EQ(fired, 4) << "one entry of each class, plus the unfired one outside the partition";
    EXPECT_EQ(out.diagnostics.ipqp_suspicion_disproved, 1);
    EXPECT_EQ(out.diagnostics.ipqp_fallback_rung_b, 1);
    EXPECT_EQ(relaxed, 1);
    EXPECT_EQ(exhausted, 1);
    // THE ENTRY PARTITION: the four arms sum to the FIRED entries, which is the
    // activations this route raised MINUS the retries -- one activation per entry, plus a retry.
    EXPECT_EQ(out.diagnostics.ipqp_suspicion_disproved + relaxed + exhausted +
                  out.diagnostics.ipqp_fallback_rung_b,
              fired);
    EXPECT_EQ(out.diagnostics.elastic_from_ipqp_escape - out.diagnostics.elastic_floor_retries,
              fired);
    // AND THE ACTIVATION IDENTITY, in its two terms, with no walk-route ladder in this test:
    // every activation here is one the fallback itself raised.
    EXPECT_EQ(out.elastic_activations, out.diagnostics.elastic_from_ipqp_escape);
    EXPECT_EQ(out.diagnostics.elastic_floor_retries, 0)
        << "every declined entry here was placed at the floor";
}

TEST(SqpSolverCertifiedFallback, ADeclinedRungAAboveTheFloorIsRETRIEDThereExactlyOnce) {
    // The evidence PRICED the rung; a price the engine declined is a failed
    // hint, not a verdict on the reformulation, so the unseeded ladder's own penalty gets one
    // attempt before rung B. Same fixture as P4, whose floor arm is the no-retry partner of this
    // pin.
    const double engine_tr = 1.0e-3;
    const QpProblem qp = w2_box_blocked_qp(0.5);
    const IpqpInfeasibilityEvidence measured = w2_escaped(qp).infeasibility_evidence;
    ASSERT_GT(measured.dual_norm_start, kElasticRhoInit) << "or there is nothing to retry";
    const W2FallbackRun run =
        w2_run_fallback(qp, measured, std::numeric_limits<double>::infinity(), engine_tr);

    EXPECT_EQ(run.counters.diagnostics.elastic_floor_retries, 1);
    EXPECT_EQ(run.counters.elastic_activations, 2) << "the retry IS an activation";
    // THE RETRY'S OWN OUTCOME IS WHAT THE PARTITION COUNTS -- once, never both attempts.
    EXPECT_EQ(run.counters.diagnostics.ipqp_fallback_rung_b, 1);
    EXPECT_EQ(run.counters.diagnostics.elastic_from_ipqp_escape, 2)
        << "both ladders are activations";
    // AND THE EVENT DESCRIBES THE RETRY'S LADDER: the floor placement, flagged as a retry.
    EXPECT_TRUE(run.verdict.floor_retry);
    ASSERT_TRUE(run.verdict.rho_0.has_value());
    EXPECT_DOUBLE_EQ(*run.verdict.rho_0, kElasticRhoInit);
    EXPECT_EQ(run.verdict.verdict, SqpTraceFallbackVerdict::kRungB);
    EXPECT_FALSE(run.verdict.rho0_ceiling_hit) << "this fixture's own norm is under both caps";

    // THE CLAMPED-AND-RETRIED ENTRY: the retry runs at an OVERRIDE placement, whose
    // own flag is always false -- so a flag read off the surviving ladder would drop the clamp on
    // exactly the entry the telemetry exists to find. It is THE ENTRY's clamp that is reported.
    // Pinned here for the EVENT and the COUNTER only: the ROW half needs a retry that SUCCEEDS at
    // the floor (this fixture ends at rung B, where no row exists), which the bound forbids without
    // the verdict-site face refinement.
    IpqpInfeasibilityEvidence clamped = measured;
    clamped.dual_norm_start = 1.0e12;
    const W2FallbackRun clamped_retry =
        w2_run_fallback(qp, clamped, std::numeric_limits<double>::infinity(), engine_tr);
    EXPECT_EQ(clamped_retry.counters.diagnostics.elastic_floor_retries, 1);
    EXPECT_EQ(clamped_retry.counters.diagnostics.elastic_rho0_ceiling_hits, 1)
        << "the first attempt only";
    EXPECT_TRUE(clamped_retry.verdict.rho0_ceiling_hit);
    EXPECT_TRUE(clamped_retry.verdict.floor_retry);
    ASSERT_TRUE(clamped_retry.verdict.rho_0.has_value());
    EXPECT_DOUBLE_EQ(*clamped_retry.verdict.rho_0, kElasticRhoInit) << "the retry's placement";

    // BOUNDED BY ONE: a decline already AT the floor retries nothing, which is what keeps the
    // rule from becoming a second ladder.
    IpqpInfeasibilityEvidence floored = measured;
    floored.dual_norm_start = kElasticRhoInit;
    const W2FallbackRun no_retry =
        w2_run_fallback(qp, floored, std::numeric_limits<double>::infinity(), engine_tr);
    EXPECT_EQ(no_retry.counters.diagnostics.elastic_floor_retries, 0);
    EXPECT_EQ(no_retry.counters.elastic_activations, 1);
    EXPECT_FALSE(no_retry.verdict.floor_retry);
}

TEST(SqpSolverCertifiedFallback, TheFallbackVerdictEventDescribesEVERYEntryIncludingTheUnfiredOne) {
    // THE TRACE EVENT (spec section 7's schema, the certified fallback's one addition). It is
    // written on every entry, fired or not, and its `rho_0` is ABSENT rather than zero-filled where
    // no rung A ran.
    const QpProblem feasible = w2_box_blocked_qp(10.0);
    IpqpInfeasibilityEvidence placed = w2_hand_built_evidence();
    placed.dual_norm_start = 1.0e5;
    const W2FallbackRun fired = w2_run_fallback(feasible, placed);
    EXPECT_TRUE(fired.verdict.entered_rung_a);
    EXPECT_EQ(fired.verdict.verdict, SqpTraceFallbackVerdict::kDisproved);
    ASSERT_TRUE(fired.verdict.rho_0.has_value());
    EXPECT_DOUBLE_EQ(*fired.verdict.rho_0, 1.0e5);
    EXPECT_FALSE(fired.verdict.rho0_ceiling_hit);
    EXPECT_FALSE(fired.verdict.floor_retry);
    ASSERT_TRUE(fired.report.has_value());
    EXPECT_EQ(fired.verdict.qp_minor_iters, fired.report->qp_minor_iters);
    EXPECT_EQ(fired.verdict.qp_factorizations, fired.report->qp_factorizations);

    const IpqpInfeasibilityEvidence unfired;
    const W2FallbackRun cold = w2_run_fallback(feasible, unfired);
    EXPECT_FALSE(cold.verdict.entered_rung_a);
    EXPECT_EQ(cold.verdict.verdict, SqpTraceFallbackVerdict::kUnfired) << "outside the partition";
    EXPECT_FALSE(cold.verdict.rho_0.has_value()) << "no rung A ran, so there is no placement";
    EXPECT_EQ(cold.verdict.qp_minor_iters, 0);
}

TEST(SqpSolverCertifiedFallback, ARungAOwnedMajorIsAnElasticRowOnTheDriversOwnHistory) {
    // THE ROW CONTRACT AT THE DRIVER (C-F1 / X-1). HS11 at kIpqp escapes twice and rung A owns
    // both answers. `elastic_applied` is a BRANCH INPUT -- SOC is gated on `!elastic_applied` --
    // so a row reporting false here would send a relaxed step to a correction that forbids it.
    SqpOptions opts;
    opts.qp_mode = QpMode::kIpqp;
    opts.common.max_iterations = 60;
    const HsProblem p = make_hs(11);
    SqpSolver driver(opts);
    const SqpResult sol =
        driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());

    ASSERT_EQ(sol.counters.diagnostics.ipqp.ipqp_to_walk, 2)
        << "the fixture must reach the fallback at all";
    EXPECT_EQ(sol.counters.elastic_activations, 2) << "one ladder per escape";
    Index elastic_rows = 0;
    Index clamped_rows = 0;
    for (const IterationRecord &h : sol.history) {
        if (!h.sqp->elastic.value_or(false)) {
            EXPECT_FALSE(h.diagnostics.sqp->elastic_clamped.value_or(false))
                << "trial " << h.iteration;
            continue;
        }
        ++elastic_rows;
        clamped_rows += h.diagnostics.sqp->elastic_clamped.value_or(false) ? 1 : 0;
        EXPECT_EQ(h.sqp->qp_status.value_or(hven::QpStatus::kOptimal), QpStatus::kOptimal)
            << "trial " << h.iteration;
        // THE LADDER'S OWN COUNTS: the fallback clears the returned solution's counters to keep
        // the totals exact, so a row fed from them would read 0 on exactly these majors.
        EXPECT_EQ(h.sqp->qp_minor_iterations.value_or(0), 2) << "trial " << h.iteration;
        EXPECT_FALSE(h.soc.value_or(false))
            << "trial " << h.iteration << ": SOC is gated on !elastic_applied";
        // The usable rung A's ladder rides on the row, beside the interior-point
        // tier's own escape status.
        ASSERT_TRUE(h.diagnostics.sqp->ladder.has_value()) << "trial " << h.iteration;
        EXPECT_EQ(h.diagnostics.sqp->ladder->entry, SqpElasticEntry::kIpqpFallback);
        EXPECT_FALSE(h.diagnostics.sqp->ladder->exhausted);
        EXPECT_EQ(h.diagnostics.sqp->ladder->rung_status, QpStatus::kOptimal);
#if HVEN_TEST_ROUTE_REFERENCE
        EXPECT_EQ(h.diagnostics.sqp->ladder->main_status, QpStatus::kNumericalError)
            << "the tier's own status at the escape";
#endif
    }
    EXPECT_EQ(elastic_rows, 2) << "both rung-A-owned majors are marked as elastic rows";
    // DECLARED BREAK (placement bound), MEASURED AT THE DRIVER: this fixture's two escapes price
    // 1.784e7 and 5.754e4, so the first row's placement is clamped to 1e6 and the second is not.
    // The earlier "0/5 unclamped" reading was over the w2_* UNIT fixtures, whose largest placement
    // is 5.556e5.
    EXPECT_EQ(clamped_rows, 1);
    EXPECT_EQ(sol.counters.diagnostics.elastic_rho0_ceiling_hits, 1);
    // THE PARTITION AT THE DRIVER (the antiparallel-shape expectation, on a real escape): two
    // rung-A-owned rows, both RELAXED -- neither closed the slacks, neither fell through.
    EXPECT_EQ(sol.counters.diagnostics.elastic_from_ipqp_escape, 2);
    EXPECT_EQ(sol.counters.diagnostics.ipqp_suspicion_disproved, 0);
    EXPECT_EQ(sol.counters.diagnostics.ipqp_fallback_rung_b, 0);
    EXPECT_EQ(sol.counters.diagnostics.elastic_floor_retries, 0);
    EXPECT_EQ(sol.counters.elastic_activations, sol.counters.diagnostics.elastic_from_ipqp_escape)
        << "no walk-route activation on this fixture";
    const Index entries = sol.counters.diagnostics.ipqp_suspicion_disproved + elastic_rows +
                          sol.counters.diagnostics.ipqp_fallback_rung_b;
    EXPECT_EQ(sol.counters.diagnostics.elastic_from_ipqp_escape -
                  sol.counters.diagnostics.elastic_floor_retries,
              entries)
        << "the ENTRY partition, whose two relaxed entries are this solve's elastic rows";
}

TEST(SqpSolverCertifiedFallback, TheDriverEmitsOneFallbackVerdictPerEscapeAndHS38sNeverFIRED) {
    // THE EVENT AT THE DRIVER, through the sink every other schema event uses, plus the UNFIRED
    // entry's driver-level shape: HS38 reaches the fallback once with a block that never fired,
    // so it charges nothing in the partition and runs the unseeded ladder's cold walk (P5 at the
    // driver).
    class Sink : public TraceSink {
      public:
        std::vector<SqpFallbackVerdictTraceEvent> fallbacks;
        void on_ipqp_iter(const IpqpIterTraceEvent &) override {}
        void on_ipqp_reg(const IpqpRegTraceEvent &) override {}
        void on_ipqp_restart(const IpqpRestartTraceEvent &) override {}
        void on_ipqp_route(const IpqpRouteTraceEvent &) override {}
        void on_ipqp_certify(const IpqpCertifyTraceEvent &) override {}
        void on_ipqp_escape(const IpqpEscapeTraceEvent &) override {}
        void on_qp_mode(const QpModeTraceEvent &) override {}
        void on_fallback_verdict(const SqpFallbackVerdictTraceEvent &e) override {
            fallbacks.push_back(e);
        }
    };
    SqpOptions opts;
    opts.qp_mode = QpMode::kIpqp;
    opts.common.max_iterations = 60;
    {
        const HsProblem p = make_hs(11);
        SqpSolver driver(with_sqp_walk(opts));
        Sink sink;
        driver.attach_trace(&sink);
        const SqpResult sol =
            driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
        ASSERT_EQ(sink.fallbacks.size(), 2u) << "one event per fallback entry";
        Index clamped = 0;
        for (const SqpFallbackVerdictTraceEvent &e : sink.fallbacks) {
            EXPECT_TRUE(e.entered_rung_a);
            EXPECT_EQ(e.verdict, SqpTraceFallbackVerdict::kRelaxed);
            EXPECT_FALSE(e.floor_retry);
            ASSERT_TRUE(e.rho_0.has_value());
            EXPECT_GE(*e.rho_0, kElasticRhoInit);
            EXPECT_LE(*e.rho_0, kElasticRhoDualMuSafety / opts.qp.dual_regularization);
            clamped += e.rho0_ceiling_hit ? 1 : 0;
        }
        EXPECT_EQ(clamped, sol.counters.diagnostics.elastic_rho0_ceiling_hits);
    }
    {
        const HsProblem p = make_hs(38);
        SqpSolver driver(with_sqp_walk(opts));
        Sink sink;
        driver.attach_trace(&sink);
        const SqpResult sol =
            driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
        ASSERT_EQ(sol.counters.diagnostics.ipqp.ipqp_to_walk, 1);
        ASSERT_EQ(sink.fallbacks.size(), 1u);
        EXPECT_FALSE(sink.fallbacks[0].entered_rung_a);
        // kUnfired, NEVER kRungB: summing the stream by `verdict` reproduces the
        // partition counters, so an unfired entry may not share the rung-B arm's value.
        EXPECT_EQ(sink.fallbacks[0].verdict, SqpTraceFallbackVerdict::kUnfired);
        EXPECT_FALSE(sink.fallbacks[0].rho_0.has_value());
        EXPECT_EQ(sol.counters.elastic_activations, 0) << "no rung A was entered";
        EXPECT_EQ(sol.counters.diagnostics.elastic_from_ipqp_escape, 0);
        EXPECT_EQ(sol.counters.diagnostics.ipqp_fallback_rung_b, 0)
            << "an unfired entry is outside it";
    }
}

// ===========================================================================
// The VERDICT-SITE FACE REFINEMENT, mode-paired.
//
// Every pin below asserts the SAME verdict under both `ws_algebra` values.
// That invariant is the finding: the misfire this task removes existed only
// in kSchurBorder, and kRefactorize was the oracle that said so.
// ===========================================================================

namespace {

/// `w2_box_blocked_qp`'s INEQUALITY sibling: `-x0 - x1 <= -5` on the same box. The row is
/// VIOLATED at the elastic builder's reference point, so it is the inequality branch of
/// `worst_structural_violation` that judges the slack it closes against.
QpProblem w2_box_blocked_ineq_qp(double b) {
    QpProblem qp = w2_box_blocked_qp(b);
    qp.Ae = SpMatRM(0, 2);
    qp.be = Vec(0);
    qp.Ai = SpMatRM(1, 2);
    qp.Ai.insert(0, 0) = -1.0;
    qp.Ai.insert(0, 1) = -1.0;
    qp.Ai.makeCompressed();
    qp.bi = Vec(1);
    qp.bi << -5.0;
    return qp;
}

/// `w2_box_blocked_qp(10)` under curvature `c`: still CONSISTENT, but its row multiplier is
/// -5c, so the exact penalty cannot shut the relaxation until rho*slack_scale passes it and the
/// ladder has to climb. c = 4e5 puts |lambda*| at 2e6 and the closing rung at 1e7.
QpProblem w2_stiff_consistent_qp(double c) {
    QpProblem qp = w2_box_blocked_qp(10.0);
    qp.H.coeffRef(0, 0) = 2.0 * c;
    qp.H.coeffRef(1, 1) = 2.0 * c;
    return qp;
}

/// THE UNCONTAINED ROUTE'S fixture: an inconsistent pair on x2 that NO penalty closes (so the
/// ladder climbs to the ceiling) beside the consistent `x0 + x1 = 5` that closes there. The walk
/// certifies the subproblem kInfeasible, which is what puts the unseeded IN-BRANCH ladder on it.
QpProblem w2_mixed_blocked_consistent_qp() {
    QpProblem qp;
    qp.H = SpMatRM(3, 3);
    qp.H.insert(0, 0) = 2.0;
    qp.H.insert(1, 1) = 2.0;
    qp.H.insert(2, 2) = 2.0;
    qp.H.makeCompressed();
    qp.g = Vec::Zero(3);
    qp.Ae = SpMatRM(3, 3);
    qp.Ae.insert(0, 0) = 1.0;
    qp.Ae.insert(0, 1) = 1.0;
    qp.Ae.insert(1, 2) = 1.0;
    qp.Ae.insert(2, 2) = -1.0;
    qp.Ae.makeCompressed();
    qp.be = Vec(3);
    qp.be << 5.0, 1.0, 1.0;
    qp.Ai = SpMatRM(0, 3);
    qp.bi = Vec(0);
    qp.lower = Vec::Constant(3, -10.0);
    qp.upper = Vec::Constant(3, 10.0);
    return qp;
}

/// GUARD FIXTURE 1 (co-review F2): the antiparallel contradiction with ONE unrelated variable
/// pinned at [1,1] carrying curvature `h22`. A global stationarity norm reads `h22` here while
/// nothing in the data prices the contradicted rows, so any absorbency built on that norm
/// certifies a violation of 1.0 on a unit row kOptimal once `h22` is large enough.
QpProblem w2_antiparallel_with_pin_qp(double h22) {
    QpProblem qp;
    Eigen::MatrixXd Hd = Eigen::MatrixXd::Zero(3, 3);
    Hd(0, 0) = 2.0;
    Hd(1, 1) = 2.0;
    Hd(2, 2) = h22;
    qp.H = Hd.triangularView<Eigen::Upper>().toDenseMatrix().sparseView();
    qp.g = Vec::Zero(3);
    Eigen::MatrixXd Aed(2, 3);
    Aed << 1.0, 1.0, 0.0, -1.0, -1.0, 0.0;
    qp.Ae = Aed.sparseView();
    qp.be = Vec::Constant(2, 1.0);
    qp.Ai = SpMatRM(0, 3);
    qp.bi = Vec(0);
    qp.lower = Vec(3);
    qp.lower << -10.0, -10.0, 1.0;
    qp.upper = Vec(3);
    qp.upper << 10.0, 10.0, 1.0;
    return qp;
}

/// GUARD FIXTURE 2 (co-review F1): a FLAT contradiction of size `gap` on two unit rows in x0,
/// plus one unrelated variable pinned at [1,1] carrying curvature `h11`. Ordinary SQP scales --
/// a 1e-4 contradiction against a Hessian entry of 1e8 -- and the violation is 5e-5 on a row of
/// scale 1, which no accuracy argument may absorb.
QpProblem w2_pinned_contradiction_qp(double gap, double h11) {
    QpProblem qp;
    Eigen::MatrixXd Hd = Eigen::MatrixXd::Zero(3, 3);
    Hd(0, 0) = 1.0;
    Hd(1, 1) = 1.0;
    Hd(2, 2) = h11;
    qp.H = Hd.triangularView<Eigen::Upper>().toDenseMatrix().sparseView();
    qp.g = Vec::Zero(3);
    Eigen::MatrixXd Aed(2, 3);
    Aed << 1.0, 0.0, 0.0, 1.0, 0.0, 0.0;
    qp.Ae = Aed.sparseView();
    qp.be = Vec(2);
    qp.be << 0.0, gap;
    qp.Ai = SpMatRM(0, 3);
    qp.bi = Vec(0);
    qp.lower = Vec(3);
    qp.lower << -10.0, -10.0, 1.0;
    qp.upper = Vec(3);
    qp.upper << 10.0, 10.0, 1.0;
    return qp;
}

/// One FRESH cold walk of `qp`'s elastic copy at penalty `rho`, regularization `dual_mu` and
/// working-set algebra `alg` -- entry form (ii) of the defect report, the walk alone with no
/// ladder around it.
struct W2ElasticWalk {
    QpStatus status = QpStatus::kOptimal;
    double worst_resid = 0.0;       ///< max violation over the relaxed rows, original units.
    double signed_ineq_resid = 0.0; ///< SIGNED max of Ai x - bi: negative means satisfied.
    double slack_l1 = 0.0;
    Index verdict_refine_steps = 0;
    Index border_refine_steps = 0;
    Index unlocks = 0;           ///< dep_unlocks (the locked-vertex unlock)
    Index implied_passovers = 0; ///< dep_implied_passovers
    Vec x_orig;
};

W2ElasticWalk w2_walk_elastic(const QpProblem &qp, double rho, double dual_mu,
                              QpWorkingSetAlgebra alg) {
    SqpOptions opts;
    opts.qp.dual_regularization = dual_mu;
    opts.qp.working_set_algebra = alg;
    const ElasticQp e = build_elastic_subproblem(qp, std::numeric_limits<double>::infinity(), rho,
                                                 opts.common.feasibility_tol);
    const QpSolution s =
        QpEngine(opts.qp, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{})
            .solve(e.qp, QpSolveOverrides{});
    W2ElasticWalk out;
    out.status = s.status;
    out.slack_l1 = e.ns > 0 ? e.slack_violations(s.x).lpNorm<1>() : 0.0;
    out.verdict_refine_steps = s.counters.diagnostics.verdict_refine_steps;
    out.border_refine_steps = s.counters.diagnostics.border_refine_steps;
    out.unlocks = s.counters.diagnostics.dep_unlocks;
    out.implied_passovers = s.counters.diagnostics.dep_implied_passovers;
    out.x_orig = s.x.head(e.n_orig);
    if (e.qp.me() > 0) {
        out.worst_resid =
            std::max(out.worst_resid, (e.qp.Ae * s.x - e.qp.be).lpNorm<Eigen::Infinity>());
    }
    if (e.qp.mi() > 0) {
        out.signed_ineq_resid = (e.qp.Ai * s.x - e.qp.bi).maxCoeff();
        out.worst_resid = std::max(out.worst_resid, out.signed_ineq_resid);
    }
    return out;
}

QpStatus w2_plain_verdict(const QpProblem &qp, double dual_mu, QpWorkingSetAlgebra alg) {
    QpOptions opts;
    opts.dual_regularization = dual_mu;
    opts.working_set_algebra = alg;
    return QpEngine(opts, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{})
        .solve(qp, QpSolveOverrides{})
        .status;
}

/// BOTH working-set algebras, in the order every mode-paired pin below reports them.
const std::vector<QpWorkingSetAlgebra> &w2_t6b_algebras() {
    static const std::vector<QpWorkingSetAlgebra> v{QpWorkingSetAlgebra::kSchurBorder,
                                                    QpWorkingSetAlgebra::kRefactorize};
    return v;
}

/// The census's regularization set, extended UP from the verdict-site refinement's own set on a
/// review finding: the driver's own schedule stops at 1e-8 but `QpOptions::dual_regularization` is
/// a caller setting, and 1e-3/1e-4 is where an unbounded absorbency would first bite.
const std::vector<double> &w2_t6b_dual_mus() {
    static const std::vector<double> v{1.0e-3, 1.0e-4, 1.0e-5, 1.0e-6, 1.0e-8};
    return v;
}

const std::vector<double> &w2_t6b_rhos() {
    static const std::vector<double> v{1.0e6, 1.0e7, 1.0e8};
    return v;
}

const char *w2_t6b_mode_name(QpWorkingSetAlgebra alg) {
    return alg == QpWorkingSetAlgebra::kSchurBorder ? "kSchurBorder" : "kRefactorize";
}

} // namespace

TEST(QpEngineStructuralViolation, T6bTrueInfeasibilityStillReadsKInfeasibleInBothAlgebras) {
    // PIN 2, AND IT COMES FIRST: the population the fix must not touch is the
    // one whose multipliers the data does NOT price. Every fixture here is genuinely infeasible
    // at every point of its box, and every cell reads kInfeasible under BOTH algebras.
    struct Fixture {
        const char *name;
        QpProblem qp;
    };
    const std::vector<Fixture> fixtures{{"antiparallel equalities", w2_antiparallel_eq_qp()},
                                        {"inconsistent rows", w2_inconsistent_rows_qp()},
                                        {"inconsistent scalar", w2_inconsistent_scalar_qp()},
                                        {"box-blocked equality", w2_box_blocked_qp(0.5)},
                                        {"box-blocked inequality", w2_box_blocked_ineq_qp(0.5)}};
    for (const Fixture &f : fixtures) {
        for (const double mu : w2_t6b_dual_mus()) {
            for (const QpWorkingSetAlgebra alg : w2_t6b_algebras()) {
                SCOPED_TRACE(std::string(f.name) + " dual_mu " + std::to_string(mu) + " " +
                             w2_t6b_mode_name(alg));
                EXPECT_EQ(w2_plain_verdict(f.qp, mu, alg), QpStatus::kInfeasible);
            }
        }
    }
}

TEST(QpEngineStructuralViolation, T6bTheGuardContradictionsAreNotAbsorbedInEitherAlgebra) {
    // THE TWO ADVERSARIAL SHAPES the withdrawn absorbency failed on, kept as standing guards:
    // a contradiction whose rows nothing prices beside a hugely-curved unrelated pin, and an
    // ordinary badly-scaled SQP subproblem whose contradiction is small.
    struct Fixture {
        const char *name;
        QpProblem qp;
    };
    const std::vector<Fixture> fixtures{
        {"antiparallel + pin H22 = 1e13", w2_antiparallel_with_pin_qp(1.0e13)},
        {"antiparallel + pin H22 = 1e14", w2_antiparallel_with_pin_qp(1.0e14)},
        {"gap 1e-2, H11 = 1e10", w2_pinned_contradiction_qp(1.0e-2, 1.0e10)},
        {"gap 1e-4, H11 = 1e8", w2_pinned_contradiction_qp(1.0e-4, 1.0e8)},
        {"gap 1e-4, H11 = 1e10", w2_pinned_contradiction_qp(1.0e-4, 1.0e10)}};
    for (const Fixture &f : fixtures) {
        for (const double mu : w2_t6b_dual_mus()) {
            for (const QpWorkingSetAlgebra alg : w2_t6b_algebras()) {
                SCOPED_TRACE(std::string(f.name) + " dual_mu " + std::to_string(mu) + " " +
                             w2_t6b_mode_name(alg));
                EXPECT_EQ(w2_plain_verdict(f.qp, mu, alg), QpStatus::kInfeasible);
            }
        }
    }
}

TEST(QpEngineStructuralViolation, T6bAFeasibleElasticCopyIsNoLongerCertifiedInfeasible) {
    // PIN 1, THE DEFECT ITSELF, and the mode-pairing that identifies it. At BASE the walk read
    // kInfeasible on 8 of the header's 30 border-mode cells and on NONE of the 30 refactorize
    // ones; after the verdict-site refinement the two algebras agree on all 30. This test runs
    // the 9-cell mu x rho core of that grid plus the two certified-fallback cells.
    const QpProblem qp = w2_box_blocked_qp(10.0);
    const QpSolution walk = w2_cold_walk(qp);
    ASSERT_EQ(walk.status, QpStatus::kOptimal);
    for (const double mu : {1.0e-5, 1.0e-6, 1.0e-8}) {
        for (const double rho : w2_t6b_rhos()) {
            for (const QpWorkingSetAlgebra alg : w2_t6b_algebras()) {
                SCOPED_TRACE("dual_mu " + std::to_string(mu) + " rho " + std::to_string(rho) + " " +
                             w2_t6b_mode_name(alg));
                const W2ElasticWalk run = w2_walk_elastic(qp, rho, mu, alg);
                EXPECT_EQ(run.status, QpStatus::kOptimal);
                EXPECT_LE(run.slack_l1, SqpOptions{}.common.feasibility_tol)
                    << "the row must CLOSE";
                EXPECT_LE(run.worst_resid, 1.0e-3);
                EXPECT_LT((run.x_orig - walk.x).lpNorm<Eigen::Infinity>(), 1.0e-3);
            }
        }
    }
    // THE CERTIFIED-FALLBACK CELLS, two-sided at the shipped dual_mu -- the exact pair the
    // fallback's review measured as 6.5e-7 and 6.5e-6 kInfeasible. Border mode now lands within a
    // factor 20 of refactorize's own residual instead of nine decades above it.
    for (const double rho : {1.0e7, 1.0e8}) {
        SCOPED_TRACE("T3 cell rho " + std::to_string(rho));
        const W2ElasticWalk bordered =
            w2_walk_elastic(qp, rho, 1.0e-8, QpWorkingSetAlgebra::kSchurBorder);
        EXPECT_EQ(bordered.status, QpStatus::kOptimal);
        EXPECT_LT(bordered.worst_resid, 1.0e-10);
        // RE-PREMISED (a declared event). The claim this
        // fixture makes -- the bordered elastic copy is NOT certified infeasible and
        // its row residual is below 1e-10 -- is asserted above and is unchanged. What
        // is gone is the attribution "and the refinement is what bought it": the
        // VERDICT-SITE face refinement is not reached any more, because the terminal
        // UNREGULARIZED POLISH already refines every bordered
        // answer against the face's own exact system inside the solve, so the residue
        // the verdict site used to remove is not there when the classifier looks.
        // MEASURED: `verdict_refine_steps` 0 on both rho cells, with the residual
        // still under 1e-10. The refinement is now redundant here rather than absent
        // from the engine, and the eliminated path's `== 0` pin below is unchanged.
        EXPECT_EQ(bordered.verdict_refine_steps, 0)
            << "the verdict-site refinement fired: the bordering residue the polish removes is "
               "back";
    }
    // AND THE ELIMINATED PATH PAYS NOTHING: it never had the residue, so it never enters.
    EXPECT_EQ(
        w2_walk_elastic(qp, 1.0e8, 1.0e-8, QpWorkingSetAlgebra::kRefactorize).verdict_refine_steps,
        0);
}

TEST(QpEngineStructuralViolation, T6bTheStiffFamilyClosesInBothAlgebras) {
    // ADDENDUM 2's ESCALATION SIDE, NOW MET. The residue's constant is the HESSIAN's scale, so
    // no bound read off `g + H x` could ever cover this family -- but the refinement fixes the
    // POINT, and the whole c x rho grid closes with the two algebras agreeing on every cell.
    for (const double c : {1.0, 10.0, 30.0, 1.0e2, 1.0e3, 1.0e4, 4.0e5}) {
        const QpProblem qp = w2_stiff_consistent_qp(c);
        for (const double rho : w2_t6b_rhos()) {
            for (const QpWorkingSetAlgebra alg : w2_t6b_algebras()) {
                SCOPED_TRACE("c " + std::to_string(c) + " rho " + std::to_string(rho) + " " +
                             w2_t6b_mode_name(alg));
                const W2ElasticWalk run =
                    w2_walk_elastic(qp, rho, SqpOptions{}.qp.dual_regularization, alg);
                EXPECT_EQ(run.status, QpStatus::kOptimal);
                EXPECT_LE(run.worst_resid, 1.0e-3);
            }
        }
    }
    // THE CELL ADDENDUM 2 NAMED, |lambda*| = 2e6 with its closing rung at 1e7: kInfeasible at
    // BASE with residual 1.7e-1, and the ladder's own top rung 2.1e0. Both close now.
    const QpProblem stiff = w2_stiff_consistent_qp(4.0e5);
    ASSERT_GT(std::abs(w2_cold_walk(stiff).lambda_e(0)), 1.0e6);
    for (double rho = kElasticRhoInit; rho <= kElasticRhoMax; rho *= kElasticRhoFactor) {
        SCOPED_TRACE("climbing rung rho " + std::to_string(rho));
        EXPECT_EQ(w2_walk_elastic(stiff, rho, SqpOptions{}.qp.dual_regularization,
                                  QpWorkingSetAlgebra::kSchurBorder)
                      .status,
                  QpStatus::kOptimal);
    }
}

TEST(QpEngineStructuralViolation, T6bTheInequalityBranchClosesWithItsResidueOnTheSafeSide) {
    // THE ADDENDUM'S SIBLING, AND WHAT MEASURING IT SETTLED. A working-set inequality's residue
    // lands on the SATISFIED side, so `worst_structural_violation`'s `v > 0` guard short-circuits
    // and the elastic route cannot drive that branch at all. Pinned by its SIGN, not narrated.
    const QpProblem qp = w2_box_blocked_ineq_qp(10.0);
    const QpSolution walk = w2_cold_walk(qp);
    ASSERT_EQ(walk.status, QpStatus::kOptimal);
    // THE SIGN ITSELF, strictly, where it was measured: the border route at the shipped dual_mu.
    for (const double rho : w2_t6b_rhos()) {
        SCOPED_TRACE("signed residue at rho " + std::to_string(rho));
        const W2ElasticWalk bordered = w2_walk_elastic(qp, rho, SqpOptions{}.qp.dual_regularization,
                                                       QpWorkingSetAlgebra::kSchurBorder);
        // RE-DERIVED (a declared pin move, and a ROUNDING one):
        // the residue lands at +8.8817841970012523e-16 instead of exactly 0 or below.
        // The CLAIM is that the elastic route cannot drive
        // `worst_structural_violation`'s `v > 0` branch, and it needs the residue to
        // be on the satisfied side OF ITS OWN TOLERANCE rather than of exact zero: a
        // residue of 8.9e-16 on a row whose scale is O(10) is four ulps, and
        // `violation_is_structural` absorbs it at any dual_mu in this sweep. Pinned at
        // the rounding floor, which is also why this test read differently in Debug
        // and Release before (the two configurations put the same expression
        // on different sides of exact zero).
        EXPECT_LE(bordered.signed_ineq_resid, 1.0e-15);
        EXPECT_LE(bordered.worst_resid, 1.0e-15) << "so `v > 0` cannot reach the branch";
    }
    for (const double mu : {1.0e-5, 1.0e-6, 1.0e-8}) {
        for (const double rho : w2_t6b_rhos()) {
            for (const QpWorkingSetAlgebra alg : w2_t6b_algebras()) {
                SCOPED_TRACE("dual_mu " + std::to_string(mu) + " rho " + std::to_string(rho) + " " +
                             w2_t6b_mode_name(alg));
                const W2ElasticWalk run = w2_walk_elastic(qp, rho, mu, alg);
                EXPECT_EQ(run.status, QpStatus::kOptimal);
                EXPECT_LE(run.slack_l1, SqpOptions{}.common.feasibility_tol);
                EXPECT_LE(run.signed_ineq_resid, SqpOptions{}.common.feasibility_tol)
                    << "the residue is on the SATISFIED side, up to the eliminated path's 5e-12";
                EXPECT_LT((run.x_orig - walk.x).lpNorm<Eigen::Infinity>(), 1.0e4 * mu * mu * rho);
            }
        }
    }
}

TEST(QpEngineStructuralViolation, T6bTheGENUINELYBlockedSiblingStaysKOptimalAndOPEN) {
    // PIN 3. `w2_box_blocked_qp(0.5)` is infeasible, so its elastic copy's slack stays OPEN at
    // every rho -- the row is priced BY THE PENALTY and the residual stays at the solve's own
    // noise. Nothing here moved, in either algebra, and the pin says so at both ends.
    const QpProblem qp = w2_box_blocked_qp(0.5);
    for (const double rho : w2_t6b_rhos()) {
        for (const QpWorkingSetAlgebra alg : w2_t6b_algebras()) {
            SCOPED_TRACE("rho " + std::to_string(rho) + " " + w2_t6b_mode_name(alg));
            const W2ElasticWalk run =
                w2_walk_elastic(qp, rho, SqpOptions{}.qp.dual_regularization, alg);
            EXPECT_EQ(run.status, QpStatus::kOptimal);
            EXPECT_GT(run.slack_l1, SqpOptions{}.common.feasibility_tol)
                << "open, or this is the wrong sibling";
            EXPECT_EQ(run.verdict_refine_steps, 0) << "a kOptimal dead end never enters it";
        }
    }
}

TEST(QpEngineStructuralViolation, T6bTheMisfireCensusOverBothPopulationsAndBothAlgebras) {
    // PIN 5, BOTH POPULATIONS, BOTH ALGEBRAS. One sweep, two counts: a FEASIBLE subproblem whose
    // elastic copy is certified kInfeasible, and an INCONSISTENT subproblem the walk lets through
    // as kOptimal. The second is the direction a widened tolerance would have regressed.
    //
    // THE BASE COLUMN IS ASSERTED, not a tautology: the same sweep against the 23e884a binary
    // reads 12 and 0, all 12 of them in kSchurBorder (5 on the boxed equality, 5 on its c = 1e2
    // stiffening, 2 on c = 4e5). That is what makes this guard able to fail.
    Index feasible_certified_infeasible = 0;
    Index inconsistent_certified_optimal = 0;
    Index cells = 0;
    const std::vector<QpProblem> feasible{w2_box_blocked_qp(10.0), w2_box_blocked_ineq_qp(10.0),
                                          w2_stiff_consistent_qp(1.0e2)};
    const std::vector<QpProblem> inconsistent{w2_antiparallel_eq_qp(),
                                              w2_inconsistent_rows_qp(),
                                              w2_inconsistent_scalar_qp(),
                                              w2_box_blocked_qp(0.5),
                                              w2_box_blocked_ineq_qp(0.5),
                                              w2_antiparallel_with_pin_qp(1.0e13),
                                              w2_pinned_contradiction_qp(1.0e-4, 1.0e8),
                                              w2_pinned_contradiction_qp(1.0e-2, 1.0e10)};
    for (const QpWorkingSetAlgebra alg : w2_t6b_algebras()) {
        for (const double rho : w2_t6b_rhos()) {
            for (const double mu : {1.0e-6, 1.0e-8}) {
                for (const QpProblem &qp : feasible) {
                    ++cells;
                    feasible_certified_infeasible +=
                        w2_walk_elastic(qp, rho, mu, alg).status == QpStatus::kInfeasible ? 1 : 0;
                }
            }
            // c = 4e5 at the SHIPPED dual_mu only: above it this fixture leaves the class this
            // census is about and enters the pre-existing one the disclosure pin below carries.
            ++cells;
            feasible_certified_infeasible +=
                w2_walk_elastic(w2_stiff_consistent_qp(4.0e5), rho, 1.0e-8, alg).status ==
                        QpStatus::kInfeasible
                    ? 1
                    : 0;
        }
    }
    for (const double mu : w2_t6b_dual_mus()) {
        for (const QpWorkingSetAlgebra alg : w2_t6b_algebras()) {
            for (const QpProblem &qp : inconsistent) {
                ++cells;
                inconsistent_certified_optimal +=
                    w2_plain_verdict(qp, mu, alg) == QpStatus::kOptimal ? 1 : 0;
            }
        }
    }
    EXPECT_EQ(feasible_certified_infeasible, 0);
    EXPECT_EQ(inconsistent_certified_optimal, 0);
    EXPECT_EQ(cells, 122) << "the census population itself is the pin's other half";
}

TEST(QpEngineStructuralViolation, T6bTheStiffBorderWalkAboveTheShippedDualMuReachesTheOptimum) {
    // THE RESIDUE THE VERDICT-SITE REFINEMENT DID NOT TOUCH, disclosed so the census's population
    // reads honestly. Above
    // the shipped dual_mu a stiff elastic copy sent the BORDER walk to a box corner: the row was
    // off by 15 with the slack SHUT, and kInfeasible was read off a point, not off a tolerance
    // (byte-stable against 23e884a; kRefactorize walks elsewhere and says kOptimal).
    const QpProblem qp = w2_stiff_consistent_qp(1.0e3);
    //
    // Declared pin move: the independent working set stopped reading kInfeasible off
    // that corner of a CONSISTENT problem; no member was admissible there and the walk ended at
    // kNumericalError (after the border retreat).
    //
    // Declared pin move (an IMPROVEMENT): at that vertex the members that block are
    // locked only by having entered at the point; the locked-vertex unlock (ExchangePick)
    // releases one under the min-ratio rule and the walk reaches the optimum of the consistent
    // problem, x = (2.5, 2.5) with the slack shut -- the answer the refactorize twin returns.
    // The row residual left is the dual_mu-regularized point's own (dual_mu * |lambda|,
    // lambda* = -5e3), below the terminal refinement's entry.
    const W2ElasticWalk bordered =
        w2_walk_elastic(qp, 1.0e6, 1.0e-5, QpWorkingSetAlgebra::kSchurBorder);
    const W2ElasticWalk refac =
        w2_walk_elastic(qp, 1.0e6, 1.0e-5, QpWorkingSetAlgebra::kRefactorize);
    EXPECT_EQ(bordered.status, QpStatus::kOptimal);
    EXPECT_LE(bordered.slack_l1, SqpOptions{}.common.feasibility_tol);
    EXPECT_LT(bordered.worst_resid, 1.0e-3);
    EXPECT_GE(bordered.unlocks, 1);
    EXPECT_NEAR(bordered.x_orig(0), 2.5, 1.0e-3);
    EXPECT_NEAR(bordered.x_orig(1), 2.5, 1.0e-3);
    EXPECT_EQ(refac.status, QpStatus::kOptimal);
    EXPECT_NEAR(bordered.x_orig(0), refac.x_orig(0), 1.0e-9);
    EXPECT_NEAR(bordered.x_orig(1), refac.x_orig(1), 1.0e-9);
}

TEST(SqpSolverElasticSeed, T6bAClimbingConsistentLadderClosesAtEveryRung) {
    // ADDENDUM 2's ESCALATION SIDE at the LADDER, not at the walk. A ladder climbs only while
    // the relaxation is OPEN, so a stiff consistent row FORCES the climb -- and a top cap on rho
    // would turn it into a false EXHAUSTION into restoration.
    const QpProblem qp = w2_stiff_consistent_qp(1.0e4);
    const QpSolution walk = w2_cold_walk(qp);
    ASSERT_EQ(walk.status, QpStatus::kOptimal);
    ASSERT_GT(std::abs(walk.lambda_e(0)), 1.0e4) << "the fixture must be stiff, or it never climbs";
    const W2LadderRun climbed = w2_run_ladder(qp, nullptr);
    EXPECT_EQ(climbed.report.qp_status, QpStatus::kOptimal);
    EXPECT_TRUE(climbed.report.closed) << "the exact penalty closes a consistent row";
    EXPECT_TRUE(climbed.report.usable);
    EXPECT_EQ(climbed.counters.diagnostics.elastic_escalations, 3)
        << "floor 1e2 -> 1e5, and it really climbed";
}

TEST(SqpSolverElasticSeed, T6bTheLadderAboveLambda1e6ClosesToo) {
    // ADDENDUM 2's ITEM AS WRITTEN: |lambda*| >= 1e6, whose closing rung sits at 1e7 -- inside
    // the band the verdict-site refinement could not cover and recorded as an unfixable residue. It
    // is covered now, because the refinement moves the POINT rather than widening a tolerance.
    const QpProblem qp = w2_stiff_consistent_qp(4.0e5);
    ASSERT_GT(std::abs(w2_cold_walk(qp).lambda_e(0)), 1.0e6);
    const W2LadderRun climbed = w2_run_ladder(qp, nullptr);
    EXPECT_EQ(climbed.report.qp_status, QpStatus::kOptimal);
    EXPECT_TRUE(climbed.report.closed);
    EXPECT_TRUE(climbed.report.usable);
    EXPECT_EQ(climbed.counters.diagnostics.elastic_escalations, 5)
        << "floor 1e2 -> 1e7, the closing rung";
}

TEST(SqpSolverElasticSeed, T6bTheUncontainedInBranchRouteNoLongerDeclines) {
    // ADDENDUM 2's UNCONTAINED ROUTE. In the certified fallback a misfire is contained (decline
    // -> floor retry -> rung B); on the unseeded IN-BRANCH route it is not -- walk kInfeasible ->
    // ladder -> false DECLINE -> !usable -> restoration off a false signal.
    //
    // BEFORE, MEASURED against the 23e884a binary rather than inferred: this ladder reported
    // qp_status kInfeasible and usable == false. The fields the driver actually branches on are
    // `usable` and `closed`, so both are pinned here.
    const QpProblem qp = w2_mixed_blocked_consistent_qp();
    const QpSolution failed = w2_cold_walk(qp);
    ASSERT_EQ(failed.status, QpStatus::kInfeasible) << "or W1's in-branch route is never entered";

    SqpOptions opts;
    QpEngine engine(opts.qp, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{});
    SqpCounters counters;
    const ElasticSeedSource failed_arm{&failed, nullptr};
    const ElasticLadderReport report = run_elastic_ladder(
        engine, qp, failed_arm, std::numeric_limits<double>::infinity(), opts, counters);
    EXPECT_EQ(report.qp_status, QpStatus::kOptimal) << "EXHAUSTED is a verdict; DECLINED was a bug";
    EXPECT_TRUE(report.usable) << "the field the driver branches on, not the status";
    EXPECT_FALSE(report.closed) << "the inconsistent pair on x2 can never shut";
    EXPECT_GT(counters.diagnostics.elastic_escalations, 0)
        << "the ladder must reach the band it misfired in";
    EXPECT_DOUBLE_EQ(w2_last_rung_rho(report), kElasticRhoMax);
}

TEST(SqpSolverElasticSeed, T6bCoversTheBandWhereThePlacementMarginIsUnachievable) {
    // ADDENDUM 2's LAST RESIDUE, NAMED HONESTLY. The placement bound is
    // `kElasticRhoDualMuSafety / dual_mu` SUBJECT TO the kElasticRhoInit floor, so at
    // dual_mu >= 1e-4 the floor wins and the product is >= 1e-2 at the cheapest placement.
    //
    // What the verdict-site refinement delivers there is the FIRST RUNG, measured: the ladder
    // closes at the floor with a
    // row residual of 1.6e-6 (border) against 6.1e-4 at BASE. It does NOT make every rung of
    // that band usable -- see the disclosure pin below.
    const double mu = 1.0e-4;
    ASSERT_LE(kElasticRhoDualMuSafety / mu, kElasticRhoInit) << "the margin must be unachievable";
    const QpProblem qp = w2_box_blocked_qp(10.0);
    for (const QpWorkingSetAlgebra alg : w2_t6b_algebras()) {
        SCOPED_TRACE(w2_t6b_mode_name(alg));
        const W2ElasticWalk floor_rung = w2_walk_elastic(qp, kElasticRhoInit, mu, alg);
        EXPECT_EQ(floor_rung.status, QpStatus::kOptimal);
        EXPECT_LE(floor_rung.slack_l1, SqpOptions{}.common.feasibility_tol);
        EXPECT_LT(floor_rung.worst_resid, 1.0e-5);
    }
    const W2LadderRun run = w2_run_ladder(qp, nullptr, std::numeric_limits<double>::infinity(), mu);
    EXPECT_EQ(run.report.qp_status, QpStatus::kOptimal);
    EXPECT_TRUE(run.report.closed);
    EXPECT_DOUBLE_EQ(w2_last_rung_rho(run.report), kElasticRhoInit);
}

TEST(SqpSolverElasticSeed, T6bTheBandsHIGHRungsReachTheOptimum) {
    // THE DISCLOSURE the band pin must not swallow. At dual_mu >= 1e-4 and rho >= 1e7 the walk
    // took a different working set entirely and reported kOptimal on a point whose row was off
    // by 15 with the slack SHUT -- condition (b)'s blind spot, not the misfire the verdict-site
    // refinement covers (the
    // same cell read the same way at 23e884a).
    //
    // Declared pin move: with the independent working set the walk stopped reporting
    // the false kOptimal; it stood at a vertex whose two slack pins entered at the point, no
    // member was admissible, and it ended at kNumericalError (after the border retreat).
    //
    // Declared pin move (an IMPROVEMENT): the locked-vertex unlock
    // (ExchangePick) releases a pin locked only by having entered at that vertex under the
    // min-ratio rule, and the walk reaches the optimum of the consistent problem, x = (2.5, 2.5)
    // with the slack shut and the row satisfied. The residue is gone, not relabelled.
    // Declared pin move, and it went the OTHER WAY: with the terminal polish the walk reached this
    // cell's locked vertex by a different route and the unlock did NOT fire, so the walk stood
    // at the box-blocked point x_orig = (10, 10) and reported kOptimal there with the slack shut
    // and the elastic row off by 15 -- CONDITION (b)'s BLIND SPOT: with rho = 1e+08 in the
    // objective the working multipliers are O(1e+08), and `violation_is_structural`'s former
    // footprint condition, `v >= 0.1 * dual_mu * |lambda|`, uncapped, read 15 against
    // 1e-04 * 1e+08 = 1e+04 and called the violation noise.
    //
    // That disclosure argued production was protected because "the driver never places a rung
    // here". That was wrong: the placement bound places only the FIRST rung; the ladder then
    // escalates by
    // kElasticRhoFactor to kElasticRhoMax = 1e+08, so a climbing ladder reaches every rho of this
    // cell at any dual_mu. At the shipped dual_mu = 1e-08 the same blind spot opens past rho ~
    // 5e+05 for a 5e-04 gap, and it did: a false kOptimal at s = 0 on F9's inconsistent pair
    // (test_equality_basis_driver.cpp, the dense arm) that the driver then committed as a zero step
    // to kIterationLimit.
    //
    // Declared pin move, the repair this fixture called for: the footprint condition
    // is capped like row_tolerance's own (kInfeasibilityAbsorbTol * row_scale), which makes it
    // implied by the margin -- a residual of 15 is structural. The walk no longer stops at the
    // box-blocked vertex: the locked-vertex unlock fires (dep_unlocks 1) and the walk reaches the
    // optimum of the consistent problem, x = (2.5, 2.5), the slack shut and the row met to
    // 8.9e-16 -- the reading before the terminal polish, restored.
    const QpProblem qp = w2_box_blocked_qp(10.0);
    const W2ElasticWalk high =
        w2_walk_elastic(qp, 1.0e8, 1.0e-4, QpWorkingSetAlgebra::kSchurBorder);
    EXPECT_EQ(high.status, QpStatus::kOptimal);
    EXPECT_LE(high.slack_l1, SqpOptions{}.common.feasibility_tol) << "the slack is shut";
    EXPECT_GE(high.unlocks, 1) << "R-B's unlock (E2 fix5) releases the locked vertex";
    EXPECT_LE(high.worst_resid, 1.0e-12) << "the row is met: the blind spot is closed";
    EXPECT_NEAR(high.x_orig(0), 2.5, 1.0e-9);
    EXPECT_NEAR(high.x_orig(1), 2.5, 1.0e-9);
    // The implied blocker, pinned: the rule does NOT act
    // on this cell (measured 0 in both configs, before and after the walk cap).
    EXPECT_EQ(high.implied_passovers, 0) << "the implied blocker passes over on this cell again";
}

// ===========================================================================
// THE REGISTERED PINS: the certified fallback's open items, measured at the driver.
// ===========================================================================

namespace {

/// THE DRIVER-LEVEL EXHAUSTION FIXTURE (the certified fallback's acknowledged gap).
/// Antiparallel-in-VALUE equality rows scaled by `s`: both rows carry the gradient `(s, s)` while
/// demanding `x0 + x1 = 2` and `x0 + x1 = -2`, so no step of any length satisfies both and no
/// penalty closes the relaxation. At `s = 1e8` on the unit box from `(2.5, 2.5)` the IPQP tier
/// escapes `kInfeasibleSuspect` and the certified fallback's rung A EXHAUSTS -- the one shape
/// measured (2484 driver cells swept) that puts an ATTACHED
/// report into the escape branch's ternary.
class W2T7ScaledInconsistentEqualitiesModel : public NlpModel {
  public:
    W2T7ScaledInconsistentEqualitiesModel(double s, double b, double a) : s_(s), b_(b), a_(a) {}

    Index n() const override { return 2; }
    Index me() const override { return 2; }
    Index mi() const override { return 0; }

    double eval_f(const Vec &x) const override { return 0.5 * x.squaredNorm(); }
    Vec eval_grad(const Vec &x) const override { return x; }
    Vec eval_ce(const Vec &x) const override {
        Vec c(2);
        c << s_ * (x(0) + x(1) - 2.0), s_ * (x(0) + x(1) + 2.0);
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = obj_scale;
        h.insert(1, 1) = obj_scale;
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(2, 2);
        j.insert(0, 0) = s_;
        j.insert(0, 1) = s_;
        j.insert(1, 0) = s_;
        j.insert(1, 1) = s_;
        j.makeCompressed();
        return j;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
    }
    const Vec &lower() const override {
        lo_ = Vec::Constant(2, -b_);
        return lo_;
    }
    const Vec &upper() const override {
        up_ = Vec::Constant(2, b_);
        return up_;
    }
    Vec start_point() const override { return Vec::Constant(2, a_); }

  private:
    double s_, b_, a_;
    mutable Vec lo_, up_;
};

/// THE REFUSAL ROUTE'S DRIVER FIXTURE: `s*(x0 - r) = 0` on the unit box, which the box forbids
/// at any radius. At `s = 1e8`, `r = 5` from `(0.25, 0.25)` the fallback REFUSES on major 1 (rung A
/// declined, rung B's walk certifies kInfeasible, so the escape branch runs the unseeded ladder as
/// a second ladder) and EXHAUSTS on major 2. Byte-identical in both configs.
class W2T7BoxBlockedRowModel : public NlpModel {
  public:
    W2T7BoxBlockedRowModel(double s, double r, double a) : s_(s), r_(r), a_(a) {}

    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }

    double eval_f(const Vec &x) const override { return 0.5 * x.squaredNorm(); }
    Vec eval_grad(const Vec &x) const override { return x; }
    Vec eval_ce(const Vec &x) const override {
        Vec c(1);
        c << s_ * (x(0) - r_);
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = obj_scale;
        h.insert(1, 1) = obj_scale;
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(1, 2);
        j.insert(0, 0) = s_;
        j.makeCompressed();
        return j;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
    }
    const Vec &lower() const override {
        static const Vec l = Vec::Zero(2);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Ones(2);
        return u;
    }
    Vec start_point() const override { return Vec::Constant(2, a_); }

  private:
    double s_, r_, a_;
};

/// Collects `fallback.verdict` through the ordinary sink, as the placement-bound driver pins do.
class W2T7FallbackSink : public TraceSink {
  public:
    std::vector<SqpFallbackVerdictTraceEvent> fallbacks;
    void on_ipqp_iter(const IpqpIterTraceEvent &) override {}
    void on_ipqp_reg(const IpqpRegTraceEvent &) override {}
    void on_ipqp_restart(const IpqpRestartTraceEvent &) override {}
    void on_ipqp_route(const IpqpRouteTraceEvent &) override {}
    void on_ipqp_certify(const IpqpCertifyTraceEvent &) override {}
    void on_ipqp_escape(const IpqpEscapeTraceEvent &) override {}
    void on_qp_mode(const QpModeTraceEvent &) override {}
    void on_fallback_verdict(const SqpFallbackVerdictTraceEvent &e) override {
        fallbacks.push_back(e);
    }
};

Index w2t7_count(const std::vector<SqpFallbackVerdictTraceEvent> &fb, SqpTraceFallbackVerdict v) {
    Index k = 0;
    for (const SqpFallbackVerdictTraceEvent &e : fb) {
        k += e.verdict == v ? 1 : 0;
    }
    return k;
}

} // namespace

TEST(SqpSolverCertifiedFallback, T7TheEscapeBranchTernaryCONSUMESAnAttachedReportAtTheDriver) {
    // THE CERTIFIED FALLBACK'S REGISTERED GAP, CLOSED. When the fallback landed, no fixture and no
    // corpus cell drove SqpSolver's escape-branch ternary onto an ATTACHED report: instrumented
    // over the 27 HS models at kIpqp plus the two inconsistent ones, it was reached nine times,
    // always with an EMPTY optional.
    //
    // `elastic_activations` IS the discriminator, because `++elastic_activations` lives inside
    // run_elastic_ladder: the two ENTERED rung As charge two, and a ternary that re-ran the
    // ladder instead of consuming the report would charge three.
    SqpOptions opts;
    // The fixture's inconsistency is a dependent row pair; the equality basis removes it.
    opts.advanced.equality_basis = false;
    opts.qp_mode = QpMode::kIpqp;
    opts.common.max_iterations = 60;
    // The swept shape starts at (2.5, 2.5), OUTSIDE its unit box, by design; projection
    // (default ON) would change the fixture.
    opts.project_start_point = false;
    W2T7ScaledInconsistentEqualitiesModel model(1.0e8, 1.0, 2.5);
    SqpSolver driver(opts);
    W2T7FallbackSink sink;
    driver.attach_trace(&sink);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

#if HVEN_TEST_ROUTE_REFERENCE
    ASSERT_EQ(sink.fallbacks.size(), 3u) << "three fallback entries, the last one exhausted";
    EXPECT_EQ(w2t7_count(sink.fallbacks, SqpTraceFallbackVerdict::kExhausted), 1);
    EXPECT_EQ(w2t7_count(sink.fallbacks, SqpTraceFallbackVerdict::kRelaxed), 1);
    EXPECT_EQ(w2t7_count(sink.fallbacks, SqpTraceFallbackVerdict::kUnfired), 1);
    EXPECT_EQ(sink.fallbacks.back().verdict, SqpTraceFallbackVerdict::kExhausted);

    EXPECT_EQ(sol.counters.diagnostics.elastic_from_ipqp_escape, 2)
        << "two entries fired, one did not";
    EXPECT_EQ(sol.counters.elastic_activations, 2)
        << "exactly the entered rung As -- a re-run inside the ternary would read 3";
    EXPECT_EQ(sol.counters.diagnostics.ipqp_fallback_rung_b, 0);
    EXPECT_EQ(sol.counters.diagnostics.elastic_floor_retries, 0);
    EXPECT_EQ(sol.counters.diagnostics.ipqp_suspicion_disproved, 0);
    EXPECT_EQ(sol.counters.major_iters, 3);

    // AND WHAT THE CONSUMED REPORT DROVE: the exhaustion row is an elastic row carrying the
    // ladder's own kOptimal, and it routes through the funnel's kRestore exit into restoration.
    ASSERT_FALSE(sol.history.empty());
    const IterationRecord &last = sol.history.back();
    EXPECT_TRUE(last.sqp->elastic.value_or(false));
    // The row keeps the main QP's status, the consumed ladder's final rung is in `ladder`.
    ASSERT_TRUE(last.diagnostics.sqp->ladder.has_value());
    EXPECT_TRUE(last.diagnostics.sqp->ladder->exhausted);
    EXPECT_EQ(last.diagnostics.sqp->ladder->entry, SqpElasticEntry::kIpqpFallback);
    EXPECT_EQ(last.diagnostics.sqp->ladder->rung_status, QpStatus::kOptimal)
        << "exhausted, not declined";
    EXPECT_EQ(last.diagnostics.sqp->ladder->main_status, QpStatus::kNumericalError)
        << "the tier's own status at the escape, never the synthesized kInfeasible";
    EXPECT_EQ(last.sqp->verdict.value_or(hven::StepVerdict::kReject), StepVerdict::kRestore);
    EXPECT_EQ(sol.status, SolveStatus::kInfeasible);
    EXPECT_TRUE(sol.infeasibility_certified);
    EXPECT_EQ(sol.counters.restoration_iters, 1);
#else
    // Off the reference build the number of fallback entries, their verdicts, the escape count
    // and the trajectory (3 entries / 3 majors) are a route: recorded, not pinned. macOS read 2
    // entries, BOTH kUnfired, with 2 activations.
    //
    // ACTIVATIONS == FIRED ENTRIES IS THE REFERENCE ROUTE'S, NOT A PORTABLE IDENTITY: an UNFIRED
    // entry runs one cold walk (certified_feasibility_fallback), and when that walk returns
    // kInfeasible the driver's elastic branch -- with no report attached -- runs the unseeded
    // ladder and charges a WALK-ROUTE activation, as SqpCounters documents (elastic_activations ==
    // <walk-route> + elastic_from_ipqp_escape). Reproduced on MKL: this fixture at s = 3e7 reads
    // the macOS shape exactly (2 unfired entries, 2 activations, 0 escapes). The consumption
    // claim is therefore pinned on the reference arm, where the walk route raises none.
    std::string verdicts;
    for (const SqpFallbackVerdictTraceEvent &e : sink.fallbacks) {
        verdicts += fmt::format("{}{}", verdicts.empty() ? "" : ",", static_cast<int>(e.verdict));
    }
    hven::test_support::record_off_reference_route(
        "escape_ternary",
        fmt::format("fallbacks={} verdicts=[{}] fired={} escapes={} activations={} rung_b={} "
                    "floor_retries={} majors={} restoration_iters={} status={}",
                    sink.fallbacks.size(), verdicts,
                    static_cast<Index>(sink.fallbacks.size()) -
                        w2t7_count(sink.fallbacks, SqpTraceFallbackVerdict::kUnfired),
                    sol.counters.diagnostics.elastic_from_ipqp_escape,
                    sol.counters.elastic_activations, sol.counters.diagnostics.ipqp_fallback_rung_b,
                    sol.counters.diagnostics.elastic_floor_retries, sol.counters.major_iters,
                    sol.counters.restoration_iters, static_cast<int>(sol.status)));
    ASSERT_GE(sink.fallbacks.size(), 1u);
    EXPECT_EQ(sol.counters.diagnostics.ipqp_suspicion_disproved, 0);
    EXPECT_NE(sol.status, SolveStatus::kOptimal) << "the fixture is infeasible";
    if (sol.status == SolveStatus::kInfeasible) {
        EXPECT_TRUE(sol.infeasibility_certified);
    }
#endif

    // PORTABLE, BOTH ARMS: the fallback's own bookkeeping against its own trace events, route-free
    // because certified_feasibility_fallback is the only writer of each side (restoration runs at
    // kWalk and folds zeros). Every FIRED entry charges one escape activation plus its floor
    // retry; the sink's arms match their counters; and the escape route is a SUBSET of all
    // activations -- the walk route makes up the rest.
    Index floor_retry_events = 0;
    for (const SqpFallbackVerdictTraceEvent &e : sink.fallbacks) {
        floor_retry_events += e.floor_retry ? 1 : 0;
    }
    EXPECT_EQ(sol.counters.diagnostics.elastic_from_ipqp_escape -
                  sol.counters.diagnostics.elastic_floor_retries,
              static_cast<Index>(sink.fallbacks.size()) -
                  w2t7_count(sink.fallbacks, SqpTraceFallbackVerdict::kUnfired))
        << "one escape activation per FIRED entry, plus its floor retry";
    EXPECT_EQ(sol.counters.diagnostics.elastic_floor_retries, floor_retry_events);
    EXPECT_EQ(sol.counters.diagnostics.ipqp_suspicion_disproved,
              w2t7_count(sink.fallbacks, SqpTraceFallbackVerdict::kDisproved));
    EXPECT_EQ(sol.counters.diagnostics.ipqp_fallback_rung_b,
              w2t7_count(sink.fallbacks, SqpTraceFallbackVerdict::kRungB));
    EXPECT_GE(sol.counters.elastic_activations, sol.counters.diagnostics.elastic_from_ipqp_escape);
}

TEST(SqpSolverCertifiedFallback, T7TheCeilingFlagsTRUEArmOnADriverRowIsThePricedOne) {
    // REGISTERED, THE PLACEMENT BOUND MADE REACHABLE: HS11's FIRST escape prices 1.784456e7
    // above the placement bound's dual_mu-aware cap, so the flag's TRUE arm means what it says --
    // the evidence priced the violation ABOVE what the placement rule allows.
    SqpOptions opts;
    opts.qp_mode = QpMode::kIpqp;
    opts.common.max_iterations = 60;
    const HsProblem p = make_hs(11);
    SqpSolver driver(opts);
    W2T7FallbackSink sink;
    driver.attach_trace(&sink);
    const SqpResult sol =
        driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());

    const double cap = kElasticRhoDualMuSafety / opts.qp.dual_regularization;
    ASSERT_EQ(sink.fallbacks.size(), 2u);
    ASSERT_TRUE(sink.fallbacks[0].rho_0.has_value());
    ASSERT_TRUE(sink.fallbacks[1].rho_0.has_value());
    EXPECT_TRUE(sink.fallbacks[0].rho0_ceiling_hit) << "priced 1.784456e7, clamped to the cap";
    EXPECT_FALSE(sink.fallbacks[1].rho0_ceiling_hit) << "priced 5.753543e4, below the cap";
    EXPECT_DOUBLE_EQ(*sink.fallbacks[0].rho_0, cap) << "the clamped placement IS the cap";
    EXPECT_LT(*sink.fallbacks[1].rho_0, cap);

    // AND THE PRODUCTION CONSUMER, row by row: exactly one elastic row reads the flag true, and
    // it is the first -- no non-elastic row carries it, and the counter agrees with the rows.
    Index elastic_rows = 0;
    Index clamped_rows = 0;
    bool first_elastic_clamped = false;
    for (const IterationRecord &h : sol.history) {
        if (!h.sqp->elastic.value_or(false)) {
            EXPECT_FALSE(h.diagnostics.sqp->elastic_clamped.value_or(false))
                << "trial " << h.iteration;
            continue;
        }
        if (elastic_rows == 0) {
            first_elastic_clamped = h.diagnostics.sqp->elastic_clamped.value_or(false);
        }
        ++elastic_rows;
        clamped_rows += h.diagnostics.sqp->elastic_clamped.value_or(false) ? 1 : 0;
    }
    EXPECT_EQ(elastic_rows, 2);
    EXPECT_EQ(clamped_rows, 1);
    EXPECT_TRUE(first_elastic_clamped);
    EXPECT_EQ(sol.counters.diagnostics.elastic_rho0_ceiling_hits, clamped_rows);
}

TEST(SqpSolverCertifiedFallback, T7TheDisprovedSuspicionCalibrationOverTheHsCorpusIsZERO) {
    // REGISTERED, MEASURED END TO END: over all 27 HS models at kIpqp the fallback is entered
    // nine times, six with a FIRED block, and not one closes its slacks -- every fired entry is
    // RELAXED.
    //
    // READ IT AS AN OBSERVATION, NOT AS A SPECIFICITY ESTIMATE: six fired entries on three
    // problems is "no false fire OBSERVED on HS". The detector does not fire at all on the F7
    // corpus (Part 1), so its false-fire rate AT SCALE is UNMEASURED, not zero.
    SqpOptions opts;
    opts.qp_mode = QpMode::kIpqp;
    opts.common.max_iterations = 60;
    Index entries = 0;
    Index fired = 0;
    Index disproved = 0;
    Index relaxed = 0;
    Index exhausted = 0;
    Index rung_b = 0;
    for (const int number : hven::test_support::hs_numbers()) {
        const HsProblem p = make_hs(number);
        SqpSolver driver(with_sqp_walk(opts));
        W2T7FallbackSink sink;
        driver.attach_trace(&sink);
        const SqpResult sol =
            driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
        entries += static_cast<Index>(sink.fallbacks.size());
        for (const SqpFallbackVerdictTraceEvent &e : sink.fallbacks) {
            fired += e.entered_rung_a ? 1 : 0;
        }
        disproved += w2t7_count(sink.fallbacks, SqpTraceFallbackVerdict::kDisproved);
        relaxed += w2t7_count(sink.fallbacks, SqpTraceFallbackVerdict::kRelaxed);
        exhausted += w2t7_count(sink.fallbacks, SqpTraceFallbackVerdict::kExhausted);
        rung_b += w2t7_count(sink.fallbacks, SqpTraceFallbackVerdict::kRungB);
        EXPECT_EQ(sol.counters.diagnostics.ipqp_suspicion_disproved, 0) << "hs" << number;
    }
    // RE-DERIVED (a declared population move): 9 -> 8
    // fallback entries over the HS corpus, because one cell's subproblem no longer
    // reaches the certified-fallback route at all -- the terminal polish's QP answers solve it. The
    // CALIBRATION this test exists for is the ZERO on `disproved`, and it is
    // unchanged and is asserted per cell inside the loop as well as in the total.
    // `fired` and `relaxed` move with the population, one for one.
    // RE-DERIVED (a declared population move): 9 -> 8 fallback
    // entries over the HS corpus. MEASURED: `fired` and `relaxed` both hold at 6, so
    // the entry that went away is one that did NOT enter rung A and did not relax --
    // i.e. the population lost an entry the calibration never counted. The CALIBRATION
    // this test exists for is the ZERO on `disproved`, asserted per cell inside the
    // loop and in the total, and it is unchanged.
    EXPECT_EQ(entries, 8) << "the population itself is half the calibration";
    EXPECT_EQ(fired, 6);
    EXPECT_EQ(disproved, 0) << "NO HS cell disproves its own suspicion at kIpm";
    EXPECT_EQ(relaxed, 6);
    EXPECT_EQ(exhausted, 0) << "and none exhausts either -- T7's own fixture is the exhaustion";
    EXPECT_EQ(rung_b, 0);
}

TEST(SqpSolverCertifiedFallback, T7TheDisplacedPatternCostsONEAnalysisOnTheFollowingMajor) {
    // REGISTERED, MEASURED AT THE DRIVER: an elastic major leaves the AUGMENTED pattern
    // installed, so the next original-pattern solve pays one analysis. IterationRecord has no such
    // field, so the per-major reading is PREFIX TRUNCATION.
    SqpOptions opts;
    opts.qp_mode = QpMode::kIpqp;
    std::vector<Index> per_major;
    Index previous = 0;
    for (Index k = 1; k <= 14; ++k) {
        SqpOptions truncated = opts;
        truncated.common.max_iterations = k;
        const HsProblem p = make_hs(10);
        SqpSolver driver(truncated);
        const SqpResult sol =
            driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
        ASSERT_EQ(sol.counters.major_iters, k) << "the prefix must be a prefix";
        per_major.push_back(sol.counters.symbolic_analyses - previous);
        previous = sol.counters.symbolic_analyses;
    }
    ASSERT_EQ(per_major.size(), 14u);

    // THE MEASURED PROFILE: majors 1-3 are the escapes (the tier owns the original solve, so
    // only the elastic pattern is analysed), 4-8 the retired tier alternating both patterns at 2
    // apiece, MAJOR 9 the registered number, 10-14 the retained pattern.
    const std::vector<Index> expected{2, 0, 0, 2, 2, 2, 2, 2, 1, 0, 0, 0, 0, 0};
    EXPECT_EQ(per_major, expected);
    EXPECT_EQ(previous, 13) << "and they sum to the whole solve's own counter";

    const HsProblem p = make_hs(10);
    SqpOptions full = opts;
    full.common.max_iterations = 60;
    SqpSolver driver(full);
    const SqpResult sol =
        driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
    EXPECT_EQ(sol.counters.symbolic_analyses, 13);
    EXPECT_EQ(sol.counters.diagnostics.ipqp.ipqp_to_walk, 3)
        << "the three escapes the T3 review named";
}

TEST(SqpSolverCertifiedFallback, T7AnInfiniteOverridePlacesTheLadderAtItsCeiling) {
    // The `+inf` clause of `rho_0_override`'s boundary was pinned only through 1e30, so
    // a validation rewritten as `std::isfinite(*rho_0_override)` would have passed. A literal
    // infinity is LEGAL and clamps to kElasticRhoMax, exactly as the finite 1e30 arm does.
    const QpProblem qp = w2_box_blocked_qp(10.0);
    const IpqpInfeasibilityEvidence evidence = w2_hand_built_evidence();
    const ElasticSeedSource arm{nullptr, &evidence};
    const double inf = std::numeric_limits<double>::infinity();
    SqpOptions opts;
    QpEngine engine(opts.qp, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{});
    SqpCounters counters;
    const ElasticLadderReport infinite =
        run_elastic_ladder(engine, qp, arm, inf, opts, counters, inf);
    EXPECT_DOUBLE_EQ(infinite.rho_0, kElasticRhoMax);
    EXPECT_FALSE(infinite.rho0_ceiling_hit) << "the caller named the rung; no cap refused it";
    EXPECT_EQ(counters.diagnostics.elastic_rho0_ceiling_hits, 0);
    EXPECT_EQ(counters.elastic_activations, 1);
}

namespace {

/// test_walk_engine.cpp's `objective_inflated_lambda_qp`, transcribed for the verdict-site
/// refinement's owed pin:
/// `a(x0+x1) = 1` against `a(x0+x1) <= 1 - gap`, infeasible by `gap` in row units while the
/// multiplier is inflated by the OBJECTIVE as 1/(2a^2).
QpProblem w2t7_objective_inflated_qp(double a, double gap) {
    QpProblem qp;
    qp.H =
        Eigen::MatrixXd::Identity(2, 2).triangularView<Eigen::Upper>().toDenseMatrix().sparseView();
    qp.g = Vec::Zero(2);
    Eigen::MatrixXd Aed(1, 2);
    Aed << a, a;
    qp.Ae = Aed.sparseView();
    qp.be = Vec::Constant(1, 1.0);
    Eigen::MatrixXd Aid(1, 2);
    Aid << a, a;
    qp.Ai = Aid.sparseView();
    qp.bi = Vec::Constant(1, 1.0 - gap);
    qp.lower = Vec::Constant(2, -1e20);
    qp.upper = Vec::Constant(2, 1e20);
    return qp;
}

/// The ILL-SCALED FEASIBLE family (`1/2||x||^2` s.t. `a(x0+x1) <= -1`, exact `x0 = -1/(2a)`)
/// PADDED with `npin` genuinely fixed variables. Past `schur_cap` those pins make border mode
/// LATCH, so the iteration is served by the elimination path -- the route a first cut of the
/// verdict-site refinement left refining neither way.
QpProblem w2t7_padded_ill_scaled_qp(double a, Index npin) {
    const Index n = 2 + npin;
    QpProblem qp;
    qp.H = Eigen::MatrixXd(Eigen::MatrixXd::Identity(n, n))
               .triangularView<Eigen::Upper>()
               .toDenseMatrix()
               .sparseView();
    qp.g = Vec::Zero(n);
    qp.Ae.resize(0, n);
    qp.be = Vec(0);
    Eigen::MatrixXd Aid(1, n);
    Aid.setZero();
    Aid(0, 0) = a;
    Aid(0, 1) = a;
    qp.Ai = Aid.sparseView();
    qp.bi = Vec::Constant(1, -1.0);
    qp.lower = Vec::Constant(n, -1e20);
    qp.upper = Vec::Constant(n, 1e20);
    for (Index i = 2; i < n; ++i) {
        qp.lower(i) = 0.0;
        qp.upper(i) = 0.0;
    }
    return qp;
}

/// The plain (non-elastic) walk, reporting the RETURNED point's own worst row residual -- which
/// is what a caller reading a kInfeasible exit's `x` actually gets.
struct W2T7PlainWalk {
    QpStatus status = QpStatus::kOptimal;
    double worst_resid = 0.0;
    double x0 = 0.0;
    Index verdict_refine_steps = 0;
    Index factorizations = 0;
    Index terminal_farkas_certificates = 0;
    Index dep_test_solves = 0;
};

W2T7PlainWalk w2t7_plain_walk(const QpProblem &qp, double dual_mu, QpWorkingSetAlgebra alg,
                              Index schur_cap = QpOptions{}.max_schur_border_dimension) {
    QpOptions opts;
    opts.dual_regularization = dual_mu;
    opts.working_set_algebra = alg;
    opts.max_schur_border_dimension = schur_cap;
    const QpSolution s =
        QpEngine(opts, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{})
            .solve(qp, QpSolveOverrides{});
    W2T7PlainWalk out;
    out.status = s.status;
    out.x0 = s.x(0);
    out.verdict_refine_steps = s.counters.diagnostics.verdict_refine_steps;
    out.factorizations = s.counters.factorizations;
    out.terminal_farkas_certificates = s.counters.diagnostics.terminal_farkas_certificates;
    out.dep_test_solves = s.counters.diagnostics.dep_test_solves;
    if (qp.me() > 0) {
        out.worst_resid =
            std::max(out.worst_resid, (qp.Ae * s.x - qp.be).lpNorm<Eigen::Infinity>());
    }
    if (qp.mi() > 0) {
        out.worst_resid = std::max(out.worst_resid, (qp.Ai * s.x - qp.bi).maxCoeff());
    }
    return out;
}

} // namespace

TEST(QpEngineStructuralViolation,
     T7AUncertifiableInfeasibleExitRETURNSTheRefinedPointInBothAlgebras) {
    // OWED AND NOW PINNED, and the DECLARED BREAK it carries: until this change only
    // kSchurBorder refined, so the ELIMINATED oracle came back at 1.111111e-1 while border came
    // back at 2.943550e-4 -- the disclosed case of border out-refining its oracle.
    //
    // BOTH ALGEBRAS NOW REFINE at the verdict site, so the point a caller receives is the same
    // point cell for cell -- the verdict is unchanged in both, which is what makes this an
    // ACCURACY change and not a classification one.
    const QpProblem qp = w2t7_objective_inflated_qp(1.0e-2, 3.0e-4);
    const W2T7PlainWalk bordered = w2t7_plain_walk(qp, 1.0e-4, QpWorkingSetAlgebra::kSchurBorder);
    const W2T7PlainWalk eliminated = w2t7_plain_walk(qp, 1.0e-4, QpWorkingSetAlgebra::kRefactorize);

    // FARKAS-UNBOUNDED (docs/notes/2026-12-farkas-unbounded.md): this QP IS infeasible, but both
    // columns are FREE, and the certificate the null-direction search reaches (y_e = -y_i to about
    // 1e-17) is a Farkas proof only if A'y cancels EXACTLY on them: an exact nonzero coefficient
    // on a free column makes min w'x = -inf. a = 1e-2 is not a power of two, so whether the
    // refinement lands on y_e + y_i = 0 exactly is a last-bit matter and differs between builds:
    // Release x86-64 ends with an exact A'y of -1.11e-18 on each column (kNumericalError, no
    // certificate); Debug lands on the cancellation (kInfeasible, one certificate). The pin is the
    // invariant: the verdict is mode-paired, is one of those two (never kOptimal), and is
    // kInfeasible exactly when a verified certificate was counted. The refined point is what
    // comes back either way (the assertions below), which is what this test is about.
    EXPECT_EQ(bordered.status, eliminated.status) << "the VERDICT is still mode-paired";
    EXPECT_TRUE(bordered.status == QpStatus::kInfeasible ||
                bordered.status == QpStatus::kNumericalError)
        << static_cast<int>(bordered.status);
    EXPECT_EQ(bordered.terminal_farkas_certificates, bordered.status == QpStatus::kInfeasible);
    EXPECT_EQ(eliminated.terminal_farkas_certificates, eliminated.status == QpStatus::kInfeasible);
    EXPECT_GT(bordered.dep_test_solves, 0);
    EXPECT_GT(eliminated.dep_test_solves, 0);
    EXPECT_EQ(bordered.verdict_refine_steps, 9) << "the loop ran and adopted";
    EXPECT_EQ(eliminated.verdict_refine_steps, 9) << "and so did its twin -- T7 item 11";
    EXPECT_NEAR(bordered.worst_resid, 2.943550e-4, 1.0e-9) << "the REFINED point came back";
    EXPECT_NEAR(eliminated.worst_resid, 2.943550e-4, 1.0e-9);
    // A TOLERANCE, NOT BIT-EQUALITY: 1e-10 is five orders below the UNREFINED
    // 1.111111e-1 this pin excludes, and bit-agreement across two linear-algebra paths is not a
    // contract -- CLAUDE.md section 7's own caveat is that MKL's kernels are address-sensitive.
    EXPECT_NEAR(bordered.worst_resid, eliminated.worst_resid, 1.0e-10)
        << "neither path can out-refine the other at a dead end any more";

    // AND THE FALLEN-BACK ROUTE IS MODE-PAIRED TOO: 130 pins past
    // the SHIPPED schur_cap = 128 latch border mode onto the elimination path, where a first
    // cut refined NEITHER way and left the DEFAULT mode certifying a FEASIBLE problem infeasible.
    const QpProblem padded = w2t7_padded_ill_scaled_qp(1.0e-4, 130);
    const W2T7PlainWalk latched_border =
        w2t7_plain_walk(padded, 1.0e-8, QpWorkingSetAlgebra::kSchurBorder);
    const W2T7PlainWalk latched_elim =
        w2t7_plain_walk(padded, 1.0e-8, QpWorkingSetAlgebra::kRefactorize);
    EXPECT_EQ(latched_border.status, QpStatus::kOptimal) << "DECLARED BREAK: kInfeasible before";
    EXPECT_EQ(latched_elim.status, QpStatus::kOptimal);
    EXPECT_EQ(latched_border.verdict_refine_steps, 9) << "the twin ran on the LATCHED route";
    EXPECT_EQ(latched_elim.verdict_refine_steps, 9);
    EXPECT_NEAR(latched_border.x0, -4.999972e3, 1.0e-1) << "the exact optimum is -1/(2a) = -5000";
    EXPECT_NEAR(latched_border.x0, latched_elim.x0, 1.0e-10) << "and the same point in both";
    // THE REUSE RULE, PINNED AS A COST: the twin solves through the incumbent
    // factorization, so a latched dead end costs the SAME factorizations it cost before the
    // refinement was extended to this route. A regression to a fresh factor per entry reads 4.
    // Declared pin move: 3 -> 4. One extra eliminated
    // factorization on the latched route, from the mu-free inertia re-read the
    // polished terminal point now reaches; every other assertion in this test
    // (verdict_refine_steps == 9 on both twins, the two x0/residual pins, the
    // structural claim itself) is unchanged.
    EXPECT_EQ(latched_border.factorizations, 4) << "the twin bought no factorization of its own";

    // THE REVERSE, which is what identifies the LATCH rather than the fixture as the mechanism:
    // a schur_cap above the pin count keeps border mode on its own path, and the BORDER twin
    // refines the same cell to the same point.
    const W2T7PlainWalk uncapped =
        w2t7_plain_walk(padded, 1.0e-8, QpWorkingSetAlgebra::kSchurBorder, 1000);
    EXPECT_EQ(uncapped.status, QpStatus::kOptimal);
    // Declared pin move: 9 -> 0. The border twin's own pass now refines its answer to
    // a decided step (bordered_eqp.h, the bordered answer's certificate), so the walk reaches
    // the optimum without the dead end the verdict-site refinement used to close; the point,
    // the status and the single factorization below are unchanged.
    EXPECT_EQ(uncapped.verdict_refine_steps, 0);
    EXPECT_NEAR(uncapped.x0, latched_border.x0, 1.0e-10);
    EXPECT_EQ(uncapped.factorizations, 1) << "one K0, no fallback: the border twin's own route";
}

TEST(QpEngineStructuralViolation, T7TheFeasibleCensusHalfOverTheFULLDualMuSet) {
    // OWED. The in-suite census runs its FEASIBLE half at dual_mu in {1e-6, 1e-8}, a
    // DECLARED narrowing; this runs it over the full set and says what is up there rather than
    // widening the census's own zero.
    //
    // THE DISCRIMINATOR IS THE SLACK, not the verdict: a kInfeasible whose relaxation is still
    // OPEN is the misfire the verdict-site refinement removed, while a SHUT slack is the disclosed
    // corner-point residue -- a point, not a tolerance. Extending the refinement to the eliminated
    // twin closed two of the thirteen it used to hold.
    struct Fixture {
        const char *name;
        QpProblem qp;
    };
    const std::vector<Fixture> feasible{{"box_blocked(10)", w2_box_blocked_qp(10.0)},
                                        {"box_blocked_ineq(10)", w2_box_blocked_ineq_qp(10.0)},
                                        {"stiff(1e2)", w2_stiff_consistent_qp(1.0e2)},
                                        {"stiff(4e5)", w2_stiff_consistent_qp(4.0e5)}};
    Index cells = 0;
    Index open_relaxation_certified_infeasible = 0;
    Index shut_slack_residue = 0;
    for (const Fixture &f : feasible) {
        for (const double rho : w2_t6b_rhos()) {
            for (const double mu : w2_t6b_dual_mus()) {
                for (const QpWorkingSetAlgebra alg : w2_t6b_algebras()) {
                    ++cells;
                    const W2ElasticWalk w = w2_walk_elastic(f.qp, rho, mu, alg);
                    if (w.status != QpStatus::kInfeasible) {
                        continue;
                    }
                    SCOPED_TRACE(fmt::format("{} rho={:g} mu={:g} {}", f.name, rho, mu,
                                             w2_t6b_mode_name(alg)));
                    if (w.slack_l1 > SqpOptions{}.common.feasibility_tol) {
                        ++open_relaxation_certified_infeasible;
                    } else {
                        ++shut_slack_residue;
                        EXPECT_GT(w.worst_resid, 1.0e-2) << "a residue is a POINT, not a tolerance";
                        EXPECT_EQ(w.verdict_refine_steps, 0) << "nothing was adopted there";
                    }
                }
            }
        }
    }
    EXPECT_EQ(cells, 120);
    EXPECT_EQ(open_relaxation_certified_infeasible, 0)
        << "the census's own claim, and it holds at every dual_mu";
    // ASSERTED AS RESIDUE, NOT AS CLOSED. DECLARED BREAK:
    // 13 before the eliminated twin landed, 11 after -- the two that left are stiff(4e5)'s
    // kRefactorize cells at dual_mu = 1e-6, FEASIBLE problems the oracle used to certify.
    // Declared pin move: 11 -> 6 -- five cells that read kInfeasible on these FEASIBLE
    // problems no longer do under the independent working set.
    // Declared pin move: 6 -> 0 -- the six were stiff(4e5)'s kRefactorize cells at
    // rho 1e7/1e8, dual_mu 1e-3/1e-4/1e-5: the terminal check read the dual_mu-regularized
    // stationary point (row residual dual_mu * lambda, lambda ~ 2e6) as structural; refined
    // mu-free they are the optimum (2.5, 2.5, 0). No residue remains on the census.
    // The locked-vertex unlock: unchanged at 0 -- the six kSchurBorder
    // twins the unlock now walks on to the same mu-point are rescued by the same refinement
    // (before the terminal refinement existed, the unlock sent them to kInfeasible there:
    // 6 -> 12).
    EXPECT_EQ(shut_slack_residue, 0);
}

namespace {

/// The terminal-refinement pins' KKT read-back: the stationarity residual
/// ||H x + g + Ae^T lambda_e + Ai^T lambda_i - z||_inf recomputed from the returned
/// (x, multipliers), relative to max(1, ||g||_inf), and the equality residual ||Ae x - be||_inf.
struct W2Fix4Kkt {
    double stat_rel = 0.0;
    double eq = 0.0;
};

W2Fix4Kkt w2_fix4_kkt(const QpProblem &qp, const QpSolution &s) {
    Vec r = qp.H.selfadjointView<Eigen::Upper>() * s.x + qp.g - s.z;
    if (qp.me() > 0) {
        r += qp.Ae.transpose() * s.lambda_e;
    }
    if (qp.mi() > 0) {
        r += qp.Ai.transpose() * s.lambda_i;
    }
    W2Fix4Kkt k;
    k.stat_rel = r.lpNorm<Eigen::Infinity>() / std::max(1.0, qp.g.lpNorm<Eigen::Infinity>());
    k.eq = qp.me() > 0 ? (qp.Ae * s.x - qp.be).lpNorm<Eigen::Infinity>() : 0.0;
    return k;
}

QpSolution w2_fix4_solve(const QpProblem &qp, double dual_mu, QpWorkingSetAlgebra alg) {
    QpOptions opts;
    opts.dual_regularization = dual_mu;
    opts.working_set_algebra = alg;
    return QpEngine(opts, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{})
        .solve(qp, QpSolveOverrides{});
}

} // namespace

TEST(QpEngineStructuralViolation, E2Fix4TheTerminalMuPointIsRefinedBeforeAnInfeasibleVerdict) {
    // THE DEFECT. The walk's
    // terminal check read the dual_mu-REGULARIZED stationary point of a face as a structural
    // violation: its equality residual is dual_mu * lambda with lambda ~ 2e6, i.e. O(1). The
    // QP is FEASIBLE (x0 + x1 + 5 s = 5 in a [-10, 10]^2 box: HiGHS phase-1 minimum violation 0)
    // with optimum (2.5, 2.5, 0), lambda* = -2e6.
    const double feas_tol = SqpOptions{}.common.feasibility_tol;
    const ElasticQp e = build_elastic_subproblem(
        w2_stiff_consistent_qp(4.0e5), std::numeric_limits<double>::infinity(), 1.0e7, feas_tol);
    ASSERT_EQ(e.qp.n(), 3);

    // THE CENSUS CELL (stiff(4e5), rho 1e7, dual_mu 1e-5), kRefactorize. At ef3b5225 it read
    // kInfeasible at (0.9, 0.9, 0), worst 3.2, slack shut -- 15 units from the answer.
    const QpSolution refac = w2_fix4_solve(e.qp, 1.0e-5, QpWorkingSetAlgebra::kRefactorize);
    EXPECT_EQ(refac.status, QpStatus::kOptimal);
    EXPECT_NEAR(refac.x(0), 2.5, 1.0e-9);
    EXPECT_NEAR(refac.x(1), 2.5, 1.0e-9);
    EXPECT_EQ(refac.x(2), 0.0) << "the slack stays shut";
    EXPECT_EQ(refac.counters.diagnostics.terminal_mu_refines, 1);
    EXPECT_EQ(refac.counters.diagnostics.terminal_mu_refine_rescues, 1);
    const W2Fix4Kkt k = w2_fix4_kkt(e.qp, refac);
    EXPECT_LE(k.eq, feas_tol * 5.0) << "the refined point satisfies the row";
    EXPECT_LE(k.stat_rel, 1.0e-9) << "the refined multipliers make it stationary";
    EXPECT_NEAR(refac.lambda_e(0), -2.0e6, 1.0e-3);
    EXPECT_GT(refac.z(2), 0.0) << "the shut slack's bound multiplier has the right sign";

    // kSchurBorder reached that point only through the locked-vertex unlock: before it, it ended at
    // its zero-motion vertex (10, 10, 0), N3, with the terminal refinement never entered. The
    // unlock releases the vertex, the walk reaches the same mu-point, and the refinement rescues
    // it.
    const QpSolution border = w2_fix4_solve(e.qp, 1.0e-5, QpWorkingSetAlgebra::kSchurBorder);
    EXPECT_EQ(border.status, QpStatus::kOptimal);
    EXPECT_NEAR(border.x(0), 2.5, 1.0e-9);
    EXPECT_NEAR(border.x(1), 2.5, 1.0e-9);
    EXPECT_EQ(border.x(2), 0.0) << "the slack stays shut";
    EXPECT_GE(border.counters.diagnostics.dep_unlocks, 1);
    EXPECT_EQ(border.counters.diagnostics.dep_blocker_terminations, 0);
    EXPECT_EQ(border.counters.diagnostics.terminal_mu_refines, 1);
    EXPECT_EQ(border.counters.diagnostics.terminal_mu_refine_rescues, 1);
    EXPECT_LE(w2_fix4_kkt(e.qp, border).eq, feas_tol * 5.0);
    EXPECT_LE(w2_fix4_kkt(e.qp, border).stat_rel, 1.0e-9);

    // THE SAME MISREADING ON BOTH ALGEBRAS: the plain stiff(4e5) QP (no slack) reaches the
    // mu-point in one step on either path at dual_mu >= 1e-5; at ef3b5225 each cell read
    // kInfeasible there. Refined, each is the optimum with one mu-free factorization.
    const QpProblem plain = w2_stiff_consistent_qp(4.0e5);
    for (const QpWorkingSetAlgebra alg : w2_t6b_algebras()) {
        for (const double mu : {1.0e-2, 1.0e-3, 1.0e-4, 1.0e-5}) {
            SCOPED_TRACE(fmt::format("{} mu={:g}", w2_t6b_mode_name(alg), mu));
            const QpSolution s = w2_fix4_solve(plain, mu, alg);
            EXPECT_EQ(s.status, QpStatus::kOptimal);
            EXPECT_NEAR(s.x(0), 2.5, 1.0e-9);
            EXPECT_NEAR(s.x(1), 2.5, 1.0e-9);
            EXPECT_EQ(s.counters.diagnostics.terminal_mu_refines, 1);
            EXPECT_EQ(s.counters.diagnostics.terminal_mu_refine_rescues, 1);
            EXPECT_LE(w2_fix4_kkt(plain, s).stat_rel, 1.0e-9);
        }
        // Where the terminal point already satisfies the row the refinement is never entered.
        for (const double mu : {1.0e-6, 1.0e-8}) {
            SCOPED_TRACE(fmt::format("{} mu={:g} (no-op)", w2_t6b_mode_name(alg), mu));
            const QpSolution s = w2_fix4_solve(plain, mu, alg);
            EXPECT_EQ(s.status, QpStatus::kOptimal);
            EXPECT_EQ(s.counters.diagnostics.terminal_mu_refines, 0);
        }
    }
}

TEST(QpEngineStructuralViolation, E2Fix4ARealTerminalViolationStillEndsInfeasible) {
    // THE CONTROL: the same stiff row in a [-2, 2]^2 box is INFEASIBLE (x0 + x1 <= 4 < 5). The
    // exact Farkas certificate, checked here in exact arithmetic: y = 1 on the row gives
    // max over the box of y * (x0 + x1) = 4 < y * be = 5.
    QpProblem qp = w2_stiff_consistent_qp(4.0e5);
    qp.lower = Vec::Constant(2, -2.0);
    qp.upper = Vec::Constant(2, 2.0);
    ASSERT_LT(qp.upper(0) + qp.upper(1), qp.be(0));
    for (const QpWorkingSetAlgebra alg : w2_t6b_algebras()) {
        SCOPED_TRACE(w2_t6b_mode_name(alg));
        // At dual_mu = 1e-5 the terminal point is the same mu-point (0.9, 0.9); the mu-free
        // re-solve lands at (2.5, 2.5), outside the box, and is NOT adopted: the verdict stays
        // kInfeasible (the terminal classification's own exit, which carries no certificate).
        const QpSolution s = w2_fix4_solve(qp, 1.0e-5, alg);
        EXPECT_EQ(s.status, QpStatus::kInfeasible);
        EXPECT_EQ(s.counters.diagnostics.terminal_mu_refines, 1);
        EXPECT_EQ(s.counters.diagnostics.terminal_mu_refine_rescues, 0);
        EXPECT_GT(std::abs(qp.Ae.row(0).dot(s.x) - qp.be(0)), 1.0) << "a real violation";
        // At the shipped dual_mu the walk reaches the box corner and its own verified EXACT
        // certificate; the terminal refinement is not on that path at all.
        const QpSolution c = w2_fix4_solve(qp, 1.0e-8, alg);
        EXPECT_EQ(c.status, QpStatus::kInfeasible);
        ASSERT_TRUE(c.farkas.present);
        EXPECT_LE(c.farkas.residual, c.farkas.exact_tol);
        EXPECT_EQ(c.counters.diagnostics.terminal_mu_refines, 0);
    }
}

static void run_t7_verdict_refine_cost(hven::linear::DensePolicy policy) {
    // REGISTERED: the verdict loop's cost AT SCALE. THE DISTRIBUTION, measured: 0 on
    // all 27 HS models at kIpm, 0 on the inconsistent-linearization and exhaustion fixtures, and
    // 15 on the refusal-route fixture in all three modes and both configs.
    //
    // WHY THAT ONE: its elastic copies are the only driver-reachable subproblems here whose
    // BORDERED dead end classifies structural. 15 steps over two majors is under two full
    // budgets (`kMaxVerdictRefineSteps` is 10 PER ENTRY), so the loop CLOSES rather than runs out.
    //
    // 15 IS A CEILING ON THIS FIXTURE SET AND NOTHING WIDER. The reading AT SCALE is 0 -- 1200
    // corpus sweep cells and 81 replay cells never enter the loop at all -- so what transfers is
    // the PER-ENTRY bound (`kMaxVerdictRefineSteps`), not this total.
    SqpOptions opts = hven::test_support::with_sqp_walk();
    // This fixture's route was pinned on the sparse arm (the default before the
    // flip); kNever explicitly. Under kAuto the ladder route moves (registered with the flip).
    opts.linear.dense_policy = policy;
    opts.qp_mode = QpMode::kIpqp;
    opts.common.max_iterations = 60;
    Index worst = 0;
    // Whether the dense arm pays its one step follows the rounding: it does in the Release column
    // and does not in the Debug one, and a run that reproduces neither is held to the ceiling
    // (route_reference.h).
    const auto column = hven::test_support::rounding_column();
    const bool dense_release = column == hven::test_support::RoundingColumn::kRelease &&
                               policy == hven::linear::DensePolicy::kAuto;
    // The sparse arm reads no step on either column; the dense arm's reading needs a column.
    const bool exact = column != hven::test_support::RoundingColumn::kNone ||
                       (HVEN_TEST_ROUTE_REFERENCE && policy == hven::linear::DensePolicy::kNever);
    // The verdict-refine step count is a route counter: 0 on the reference build, and 1 on an
    // off-reference AVX-512 MKL runner -- whether the classifier's refinement loop is entered at
    // all follows the factorization's rounding. Reference: pinned to 0 per fixture. Off it:
    // recorded, with the portable bound this test is named for (the 15-step ceiling).
    auto expect_refine_cost = [&](const SqpResult &sol, const std::string &what, const char *msg) {
        if (exact) {
            // Dense arm, Release: the box-blocked fixture's bordered dead end pays ONE refinement
            // step in every mode (every other fixture 0, and Debug reads 0 throughout).
            const Index want =
                (dense_release && what.rfind("boxblocked_", 0) == 0) ? Index{1} : Index{0};
            EXPECT_EQ(sol.counters.diagnostics.verdict_refine_steps, want) << msg;
        } else {
            hven::test_support::record_off_reference_route(
                "verdict_refine_cost_" + what,
                "verdict_refine_steps=" +
                    std::to_string(sol.counters.diagnostics.verdict_refine_steps));
            EXPECT_LE(sol.counters.diagnostics.verdict_refine_steps, 15) << what;
        }
        worst = std::max(worst, sol.counters.diagnostics.verdict_refine_steps);
    };
    for (const int number : hven::test_support::hs_numbers()) {
        const HsProblem p = make_hs(number);
        SqpSolver driver(opts);
        const SqpResult sol =
            driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
        expect_refine_cost(sol, "hs" + std::to_string(number),
                           ("hs" + std::to_string(number)).c_str());
    }
    {
        W2T7ScaledInconsistentEqualitiesModel model(1.0e8, 1.0, 2.5);
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
        expect_refine_cost(sol, "exhaustion", "the exhaustion fixture pays nothing");
    }
    // THE RESTORATION-HEAVY HALF, mode by mode: the counter folds through the restoration
    // sub-solve, so this reading includes the phase's own subproblems.
    for (const QpMode mode : {QpMode::kWalk, QpMode::kSsn, QpMode::kIpqp}) {
        const char *const mode_name =
            mode == QpMode::kWalk ? "walk" : (mode == QpMode::kSsn ? "ssn" : "ipm");
        SCOPED_TRACE(mode_name);
        SqpOptions m = opts;
        m.qp_mode = mode;
        m.common.max_iterations = 200;
        {
            W2T7BoxBlockedRowModel model(1.0e8, 5.0, 0.25);
            SqpSolver driver(m);
            const SqpResult sol =
                driver.solve(hven::detail::problem_ref(model), (model).start_point());
            // RE-DERIVED (a declared counter move): 15 -> 0,
            // mode-independently, and for the same reason as
            // `T6bAFeasibleElasticCopyIsNoLongerCertifiedInfeasible`'s -- the terminal
            // UNREGULARIZED POLISH refines every bordered answer against the face's own
            // exact system inside the solve, so the residue the VERDICT-SITE refinement
            // was built to remove is not there when the classifier looks. The cost this
            // test bounds is therefore zero on its worst fixture, which is the direction
            // a cost ceiling may move in; the refinement is redundant here, not gone
            // from the engine (`refine_*_for_verdict` is unchanged code, and
            // `E2Fix4TheTerminalMuFreeRefinement*` still exercises its terminal twin).
            expect_refine_cost(sol, std::string("boxblocked_") + mode_name,
                               "mode-independent, config-stable");
            EXPECT_EQ(sol.counters.restoration_iters, 1);
        }
        {
            InconsistentLinearizationModel model;
            SqpSolver driver(m);
            const SqpResult sol =
                driver.solve(hven::detail::problem_ref(model), (model).start_point());
            expect_refine_cost(sol, std::string("inconsistent_") + mode_name, "");
        }
    }
    if (exact) {
        EXPECT_EQ(worst, dense_release ? Index{1} : Index{0}) << "the ceiling on the fixture set";
    } else {
        EXPECT_LE(worst, 15) << "the ceiling on the fixture set";
    }
}

TEST(SqpSolverCertifiedFallback, T7TheVerdictRefineCostAtScaleIsFIFTEENStepsOnItsWorstFixture) {
    run_t7_verdict_refine_cost(hven::linear::DensePolicy::kNever);
}

// DENSE-ARM TWIN of
// SqpSolverCertifiedFallback.T7TheVerdictRefineCostAtScaleIsFIFTEENStepsOnItsWorstFixture. The
// kNever test above is kept as it was; this one runs the same fixture on the default (kAuto, the
// dense arm): in Release the box-blocked fixture pays one verdict-refinement step in every mode
// (worst 1, was 0); Debug reads 0. Exact readings are pinned on the reference build only
// (Linux/MKL, per Release/Debug); elsewhere (macOS/Accelerate: UNOBSERVED) the route is recorded
// and only contracts are asserted.
TEST(SqpSolverCertifiedFallback,
     T7TheVerdictRefineCostAtScaleIsFIFTEENStepsOnItsWorstFixtureDenseArm) {
    run_t7_verdict_refine_cost(hven::linear::DensePolicy::kAuto);
}

TEST(SqpSolverCertifiedFallback, T7TheT3ARouteIsREACHABLEAtTheDriverAndCostsOneExtraLadder) {
    // THE REFUSAL ROUTE, ACCEPTED WITH DISCLOSURE, REACHED AT THE DRIVER HERE, AND THE REMEDY
    // REGISTERED FOR IT REFUTED: the fixture and the rule travel together.
    // A refusal attaches no
    // report, so a rung B that itself certifies kInfeasible leaves the ternary an EMPTY optional
    // and the unseeded ladder runs -- one activation beyond the entered rung As.
    //
    // AND WHY THE REGISTERED REMEDY WAS MEASURED THEN STOPPED: the second ladder
    // SUCCEEDS here -- major 1 takes a relaxed step, h falls 4.75e8 -> 4.0e8 -- so routing to
    // restoration on the refused report would replace it.
    SqpOptions opts;
    opts.qp_mode = QpMode::kIpqp;
    opts.common.max_iterations = 60;
    // The route's premise (rung B's walk certifies kInfeasible on the
    // box-blocked relaxation) belongs to the walk without the independent working set.
    opts.qp.independent_working_set = false;
    W2T7BoxBlockedRowModel model(1.0e8, 5.0, 0.25);
    SqpSolver driver(opts);
    W2T7FallbackSink sink;
    driver.attach_trace(&sink);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    ASSERT_EQ(sink.fallbacks.size(), 2u);
    EXPECT_EQ(sink.fallbacks[0].verdict, SqpTraceFallbackVerdict::kRungB) << "major 1 REFUSED";
    EXPECT_EQ(sink.fallbacks[1].verdict, SqpTraceFallbackVerdict::kExhausted);
    EXPECT_EQ(sol.counters.diagnostics.ipqp_fallback_rung_b, 1);
    EXPECT_EQ(sol.counters.diagnostics.elastic_from_ipqp_escape, 2) << "one rung A per entry";
    EXPECT_EQ(sol.counters.elastic_activations, 3)
        << "the two rung As plus the SECOND ladder the empty optional forced";

    ASSERT_EQ(sol.history.size(), 3u); // 12b-2: + the terminal record of the restoration request
    EXPECT_TRUE(sol.history[1].sqp->elastic.value_or(false))
        << "the second ladder's own relaxed step";
    EXPECT_EQ(sol.history[1].sqp->verdict.value_or(hven::StepVerdict::kReject),
              StepVerdict::kAcceptFeasibilityStep);
    EXPECT_TRUE(sol.history[2].sqp->elastic.value_or(false));
    EXPECT_EQ(sol.history[2].sqp->verdict.value_or(hven::StepVerdict::kReject),
              StepVerdict::kRestore);
    EXPECT_GT(sol.history[0].sqp->violation_l1, sol.history[1].sqp->violation_l1)
        << "the step the remedy would have skipped";
    EXPECT_EQ(sol.status, SolveStatus::kInfeasible);
    EXPECT_TRUE(sol.infeasibility_certified);
}

TEST(SqpSolverCertifiedFallback, T7TheAttachedReportsRestorationOfferIsATROUNDINGNotAMargin) {
    // MEASURED AND REPORTED RATHER THAN PINNED AS A TAKE: the elastic-site restoration offer
    // asked for a fixture seeding restoration from the ATTACHED report's point, and the sweep
    // found no take that is config-stable. The structural reason is below.
    //
    // A ladder EXHAUSTS only with the relaxation open at the ceiling, which here leaves the
    // iterate pressed against its bound: `p_elastic` is exactly ZERO (the zero-step pin's case)
    // or, as here, at ROUNDING -- so the elastic-site offer has no wide-margin fixture.
    //
    // ALL THREE TAKE-CELLS ARE NOW MEASURED IN BOTH CONFIGS: every Release
    // take REFUSES the seed in Debug, so "no config-stable take" is 3 of 3, and the offers differ
    // between configs at the last bits (1.006140e-16 against 4.510281e-17) -- the mechanism.
    SqpOptions opts;
    // The fixture's inconsistency is a dependent row pair; the equality basis removes it.
    opts.advanced.equality_basis = false;
    opts.qp_mode = QpMode::kIpqp;
    opts.common.max_iterations = 60;
    // The swept shape starts at (2.5, 2.5), OUTSIDE its unit box, by design; projection
    // (default ON) would change the fixture.
    opts.project_start_point = false;
    W2T7ScaledInconsistentEqualitiesModel model(1.0e8, 1.0, 2.5);
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    ASSERT_FALSE(sol.history.empty());
    const IterationRecord &requesting = sol.history.back();
    ASSERT_EQ(requesting.sqp->verdict.value_or(hven::StepVerdict::kReject), StepVerdict::kRestore)
        << "the exhausted row raised the request";
    // RE-DERIVED (a declared pin move). The claim is that the
    // exhausted rung's offer is A ROUNDING, not a margin -- a step whose norm is at
    // rounding against a violation of 4e8, which is why no take of it is stable. The terminal
    // polish's answers make it EXACTLY ZERO on this fixture (measured 0.0 in Release), which is
    // the same statement at its limit and a strictly cleaner one: the offer is the
    // requesting iterate itself. The upper bound is unchanged and the lower one is
    // re-derived to `>= 0`, so a step that becomes a real MARGIN -- which is the
    // reading this test is guarding against -- still fails the 1e-12 bound below.
    EXPECT_GE(requesting.step_norm.value_or(0.0), 0.0);
    EXPECT_LT(requesting.step_norm.value_or(0.0), 1.0e-12)
        << "and it is at rounding against a violation of 4e8, which is why no take is stable";
    EXPECT_EQ(sol.counters.restoration_iters, 1) << "the phase runs from one start or the other";
    EXPECT_EQ(sol.status, SolveStatus::kInfeasible);
}

static void run_t7f1_inconsistent_three_modes(hven::linear::DensePolicy policy) {
    // THE ANTIPARALLEL-EQUALITY CASE, AS ONE TEST ON ONE FIXTURE. The certified fallback and its
    // placement bound landed this case's shape at the QP level and its partition at the driver, but
    // nothing asserted the THREE-MODE expectation together, and nothing asserted its counter
    // comparison at all.
    //
    // THE ROUTES: kWalk certifies the subproblem kInfeasible and enters the tier; kSsn escapes
    // kInfeasibleSuspect to the walk, which does the same; kIpqp escapes to the certified
    // fallback, whose rung A IS the ladder -- so the walk never sees the original QP.
    struct Arm {
        QpMode mode;
        const char *name;
        SqpCounters counters;
        SolveStatus status = SolveStatus::kOptimal;
    };
    std::vector<Arm> arms{
        {QpMode::kWalk, "walk", {}}, {QpMode::kSsn, "ssn", {}}, {QpMode::kIpqp, "ipm", {}}};
    for (Arm &arm : arms) {
        SqpOptions opts = with_sqp_walk();
        // This fixture's route was pinned on the sparse arm (the default before the
        // flip); kNever explicitly. Under kAuto the ladder route moves (registered with the flip).
        opts.linear.dense_policy = policy;
        // The fixture's inconsistency is a dependent row pair; the equality basis removes it.
        opts.advanced.equality_basis = false;
        opts.qp_mode = arm.mode;
        opts.common.max_iterations = 60;
        W2T7ScaledInconsistentEqualitiesModel model(1.0e2, 2.0, 0.5);
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
        arm.counters = sol.counters;
        arm.status = sol.status;
        SCOPED_TRACE(arm.name);
        // RE-PINNED (declared). Release certifies (kInfeasible). In
        // Debug the restoration sub-solve sticks (34 majors) and its nested request is
        // refused: an UNCERTIFIED kInfeasible at c1f1e704, kNumericalError now (observed).
        EXPECT_EQ(sol.status, sol.infeasibility_certified ? SolveStatus::kInfeasible
                                                          : SolveStatus::kNumericalError);
        // Declared pin move: the CONFIG SPLIT IS RETIRED. Debug's
        // restoration sub-solve no longer sticks -- the terminal polish's QP answers get it
        // through -- so
        // the nested request is serviced, the certificate is synthesized, and all three
        // modes read a CERTIFIED kInfeasible in BOTH configurations. MEASURED: status 3
        // (kInfeasible) with `infeasibility_certified` true on walk, ssn and ipm in
        // Debug as well as Release. The conjunction above, which ties the status to the
        // certificate, is unchanged and is the claim the re-pin actually makes.
        EXPECT_EQ(sol.status, SolveStatus::kInfeasible) << "the same answer in every mode";
        EXPECT_TRUE(sol.infeasibility_certified) << "in both configurations since E4 fix round 2";
#if HVEN_TEST_ROUTE_REFERENCE
        EXPECT_EQ(sol.counters.elastic_activations, sol.counters.major_iters)
            << "one ladder per major, whichever route reached it";
#else
        // A per-major count is a route (macOS: 3 vs 4): recorded, not pinned.
        hven::test_support::record_off_reference_route(
            std::string("f1_") + arm.name,
            fmt::format("majors={} activations={} escapes={} symbolic_analyses={}",
                        sol.counters.major_iters, sol.counters.elastic_activations,
                        sol.counters.diagnostics.elastic_from_ipqp_escape,
                        sol.counters.symbolic_analyses));
#endif
    }
#if HVEN_TEST_ROUTE_REFERENCE
    const SqpCounters &walk = arms[0].counters;
    const SqpCounters &ssn = arms[1].counters;
    const SqpCounters &ipm = arms[2].counters;
    const Index majors = walk.major_iters;

    // THE ESCAPE CENSUS, one mode at a time: each route is reached through its OWN kernel's
    // kInfeasibleSuspect signal and no other's.
    EXPECT_EQ(walk.diagnostics.ssn.ssn_escape_infeasible_suspect, 0);
    EXPECT_EQ(walk.diagnostics.elastic_from_ipqp_escape, 0);
    EXPECT_EQ(ssn.diagnostics.ssn.ssn_escape_infeasible_suspect, majors)
        << "kSsn escapes every major";
    EXPECT_EQ(ssn.diagnostics.elastic_from_ipqp_escape, 0);
    EXPECT_EQ(ipm.diagnostics.ssn.ssn_escape_infeasible_suspect, 0);
    EXPECT_EQ(ipm.diagnostics.elastic_from_ipqp_escape, majors) << "and kIpm on every major";
    EXPECT_EQ(ipm.diagnostics.ipqp.ipqp_to_walk, majors);
    EXPECT_EQ(ipm.diagnostics.ipqp_fallback_rung_b, 0) << "rung A owned every one of them";
    EXPECT_EQ(ipm.diagnostics.ipqp_suspicion_disproved, 0);

    // AND THE TRAJECTORY IS THE SAME TRAJECTORY: the three modes agree on the major count and on
    // the restoration the exhaustion then asks for, so the counter comparison below is a
    // comparison of ROUTES rather than of two different solves.
    EXPECT_EQ(ssn.major_iters, majors);
    EXPECT_EQ(ipm.major_iters, majors);
    EXPECT_EQ(ssn.restoration_iters, walk.restoration_iters);
    EXPECT_EQ(ipm.restoration_iters, walk.restoration_iters);

    // THE COUNTER COMPARISON, "one fewer walk solve than kWalk's path". There is NO walk-solve
    // counter: `symbolic_analyses` (the walk factor's PATTERN INSTALLS) is the PROXY, exact in the
    // two relations below and only an INEQUALITY across modes.
    EXPECT_EQ(walk.symbolic_analyses, 2 * majors + 1)
        << "original and elastic, strictly alternating";
    EXPECT_EQ(ssn.symbolic_analyses, walk.symbolic_analyses + 1) << "plus the escaped subproblem";
    EXPECT_LT(ipm.symbolic_analyses, walk.symbolic_analyses);
    EXPECT_GE(walk.symbolic_analyses - ipm.symbolic_analyses, majors)
        << "at least one original-pattern walk solve saved per major -- F-1's expectation";
#endif
}

TEST(SqpSolverCertifiedFallback, T7F1TheSameInconsistentLinearizationInAllThreeModes) {
    run_t7f1_inconsistent_three_modes(hven::linear::DensePolicy::kNever);
}

// DENSE-ARM TWIN of
// SqpSolverCertifiedFallback.T7F1TheSameInconsistentLinearizationInAllThreeModes. The kNever test
// above is kept as it was; this one runs the same fixture on the default (kAuto, the dense arm):
// both arms reach the same certified kInfeasible and the same route counters; no pin differs, so
// the twin only runs the arm the sparse test pins elsewhere (neither arm loses coverage). The
// certified kInfeasible verdict is pinned on EVERY build (the driver's zero-step test agrees with
// the walk's no-motion tolerance). Exact route readings are pinned on the reference build only
// (Linux/MKL, per Release/Debug); elsewhere (macOS/Accelerate: UNOBSERVED) the route is recorded
// and only contracts are asserted.
TEST(SqpSolverCertifiedFallback, T7F1TheSameInconsistentLinearizationInAllThreeModesDenseArm) {
    run_t7f1_inconsistent_three_modes(hven::linear::DensePolicy::kAuto);
}

// =====================================================================
// THE SAME INCONSISTENT LINEARIZATION WITH THE RUNG ON THE TIER.
//
// The fixture above, unchanged, run again with `elastic_rung_engine = kTier`:
// the elastic ladder's rungs go to the interior-point kernel instead of the
// walk. THE VERDICT CLASS MUST NOT MOVE -- which engine solves a rung is a COST
// decision, and the certificate is synthesized by the DRIVER from the ladder's
// slack l1 either way (the tier never produces kInfeasible; spec section 6.3).
//
// WHAT IT ALSO RECORDS, and this is a FINDING rather than a pin: on this
// two-variable fixture the tier DECLINES its rungs and rung B -- the cold walk,
// the unseeded ladder's own refusal path -- answers instead. Measured on this fixture:
// every one of those declines is the tier's section 6.3 infeasible-suspect
// escape firing on an elastic QP that is FEASIBLE BY CONSTRUCTION, i.e. a false
// positive of exactly the kind the design page's section (iii) predicted. The
// four-arm entry partition absorbs it and the answer survives; what does not
// survive here is the INFEASIBILITY CERTIFICATE, and that asymmetry is recorded
// below rather than asserted away.
// =====================================================================
static void run_t3_tier_rung_same_verdict(hven::linear::DensePolicy policy) {
    auto run = [policy](SqpElasticRungEngine rung) {
        SqpOptions opts;
        // This fixture's route was pinned on the sparse arm (the default before the
        // flip); kNever explicitly. Under kAuto the ladder route moves (registered with the flip).
        opts.linear.dense_policy = policy;
        // The fixture's inconsistency is a dependent row pair; the equality basis removes it.
        opts.advanced.equality_basis = false;
        opts.qp_mode = QpMode::kIpqp;
        opts.advanced.elastic_rung_engine = rung;
        opts.common.max_iterations = 60;
        W2T7ScaledInconsistentEqualitiesModel model(1.0e2, 2.0, 0.5);
        SqpSolver driver(opts);
        return driver.solve(hven::detail::problem_ref(model), (model).start_point());
    };
    const SqpResult walk_rung = run(SqpElasticRungEngine::kWalk);
    const SqpResult tier_rung = run(SqpElasticRungEngine::kTier);
    const SqpCounters &w = walk_rung.counters;
    const SqpCounters &e = tier_rung.counters;

    // -- THE VERDICT CLASS, WHICH IS THE POINT --
    // RE-PINNED (declared): the tier arm's kInfeasible was the
    // UNCERTIFIED spelling of a restoration request it could not service
    // (`tier_certified` 0 at c1f1e704, the finding below); that spelling is
    // kNumericalError now. The walk arm's CERTIFIED kInfeasible is unchanged, so the
    // asymmetry this test records as a finding is now visible in the status too.
    // DEBUG DIFFERS, AND DID BEFORE THE RE-PIN: there the walk arm's restoration sub-solve
    // also sticks (34 majors, its nested request refused), so it too was an uncertified
    // kInfeasible at c1f1e704 and is kNumericalError now (observed, scratch probe).
    for (const SqpResult *arm : {&walk_rung, &tier_rung}) {
        EXPECT_EQ(arm->status, arm->infeasibility_certified ? SolveStatus::kInfeasible
                                                            : SolveStatus::kNumericalError)
            << "kInfeasible is the certified arm's alone (L1)";
    }
    // Declared pin move: the CONFIG SPLIT IS RETIRED here too, and for
    // the same reason as the fixture above -- Debug's restoration sub-solve no longer
    // sticks, so the walk arm certifies in both configurations. MEASURED: status 3
    // (kInfeasible), `infeasibility_certified` true, in Debug as well as Release.
    EXPECT_EQ(walk_rung.status, SolveStatus::kInfeasible);
    EXPECT_TRUE(walk_rung.infeasibility_certified);
    // RE-DERIVED (a declared event, and an IMPROVEMENT). The
    // re-pin's claim was that the TIER never produces a certificate, so a tier-solved
    // rung could only reach kNumericalError where the walk-solved one reaches a
    // certified kInfeasible. That is still true of the TIER -- it synthesizes no
    // Farkas certificate -- but it is no longer what decides this solve: with the terminal
    // polish's QP answers the DRIVER's own ladder reaches the slack-l1 evidence the certificate is
    // synthesized from (spec section 6.3), so the tier arm lands on the SAME verdict
    // CLASS as the walk arm, which is what this test is named for. MEASURED:
    // kInfeasible with `infeasibility_certified` true on both arms.
    EXPECT_EQ(tier_rung.status, SolveStatus::kInfeasible)
        << "the tier arm's verdict class moved away from the walk arm's again";
    EXPECT_TRUE(tier_rung.infeasibility_certified)
        << "the driver's own ladder synthesizes it from the slack l1 (spec 6.3)";

    // -- THE ROUTE STILL REACHES THE FALLBACK, on its own arm's terms. NOT compared field for
    //    field against the walk arm: a different rung solution is a different step, so the two
    //    arms take different trajectories and their absolute counts are not each other's.
    // The mechanism premises (a counter >= 1: the route fired) are the reference build's.
#if HVEN_TEST_ROUTE_REFERENCE
    EXPECT_GE(e.diagnostics.elastic_from_ipqp_escape, 1)
        << "kIpm still escapes into the certified fallback";
    EXPECT_GE(e.elastic_activations, 1) << "and a ladder still answers";
#else
    hven::test_support::record_off_reference_route(
        "t3_tier_rung",
        fmt::format("escapes={} activations={} majors={} ipqp_analyses={} ipqp_verifies={} "
                    "walk_majors={} walk_ipqp_analyses={} walk_ipqp_verifies={}",
                    e.diagnostics.elastic_from_ipqp_escape, e.elastic_activations, e.major_iters,
                    e.diagnostics.ipqp.ipqp_symbolic_analyses,
                    e.diagnostics.ipqp.ipqp_pattern_verifies, w.major_iters,
                    w.diagnostics.ipqp.ipqp_symbolic_analyses,
                    w.diagnostics.ipqp.ipqp_pattern_verifies));
#endif
    EXPECT_EQ(e.diagnostics.ipqp_suspicion_disproved, 0)
        << "P7's territory, unmoved: no relaxation SHUT here, on either engine";
    EXPECT_EQ(w.diagnostics.ipqp_suspicion_disproved, 0);

    // -- A9 IS PRESERVED, NOT RE-STATED, and this is the assertion that says so. The pin holds
    //    PER ARM: the elastic pattern never reaches the PRIMARY tier's engine, so that engine's
    //    layout is never relaid and no second analysis is charged to its census.
#if HVEN_TEST_ROUTE_REFERENCE
    EXPECT_EQ(w.diagnostics.ipqp.ipqp_symbolic_analyses + w.diagnostics.ipqp.ipqp_pattern_verifies,
              w.major_iters)
        << "exactly one of {analyze, verify} per primary tier entry -- A9, on the walk arm";
    EXPECT_EQ(e.diagnostics.ipqp.ipqp_symbolic_analyses + e.diagnostics.ipqp.ipqp_pattern_verifies,
              e.major_iters)
        << "AND THE SAME ON THE TIER ARM, which is what the DEDICATED IpqpEngine instance buys: "
           "a shared instance would relay the layout on entry to a rung and relay it back on the "
           "next major, charging two analyses per activation to this very census";
    EXPECT_EQ(e.diagnostics.ipqp.ipqp_symbolic_analyses, 1)
        << "one analysis for the whole solve, still";
#endif

    // -- AND THE ELASTIC ENGINE'S OWN COST IS CHARGED SOMEWHERE HONEST --
    EXPECT_GT(e.symbolic_analyses, 0)
        << "the elastic engine's analyses land in the ENGINE-AGNOSTIC total, where every "
           "kernel's are counted, rather than in the primary tier's census";
    EXPECT_GT(e.factorizations, 0);
    EXPECT_GT(e.qp_minor_iters, 0)
        << "THE PROBE BUDGET STILL READS SOMETHING: a tier rung credits `qp_minor_iters` with "
           "its interior-point iteration count, so a budget that trips on minors is not blinded "
           "by the toggle (the defect the kSsn arm's fix round F-D closed for that kernel)";

    // -- THE FINDING, RECORDED. Not an assertion on the certificate: it is what this fixture
    //    happens to produce, and the artifact is where the claim about it is made.
    ::testing::Test::RecordProperty("walk_certified", walk_rung.infeasibility_certified ? 1 : 0);
    ::testing::Test::RecordProperty("tier_certified", tier_rung.infeasibility_certified ? 1 : 0);
    ::testing::Test::RecordProperty("tier_rung_b_entries",
                                    static_cast<int>(e.diagnostics.ipqp_fallback_rung_b));
    ::testing::Test::RecordProperty("walk_rung_b_entries",
                                    static_cast<int>(w.diagnostics.ipqp_fallback_rung_b));
    ::testing::Test::RecordProperty("walk_factorizations", static_cast<int>(w.factorizations));
    ::testing::Test::RecordProperty("tier_factorizations", static_cast<int>(e.factorizations));
}

TEST(SqpSolverCertifiedFallback, T3TheTierSolvedRungReachesTheSameVerdictOnTheSameLinearization) {
    run_t3_tier_rung_same_verdict(hven::linear::DensePolicy::kNever);
}

// DENSE-ARM TWIN of
// SqpSolverCertifiedFallback.T3TheTierSolvedRungReachesTheSameVerdictOnTheSameLinearization. The
// kNever test above is kept as it was; this one runs the same fixture on the default (kAuto, the
// dense arm): both arms reach the same certified kInfeasible and the same route counters; no pin
// differs, so the twin only runs the arm the sparse test pins elsewhere (neither arm loses
// coverage). The certified kInfeasible verdict is pinned on EVERY build (the driver's zero-step
// test agrees with the walk's no-motion tolerance). Exact route readings are pinned on the
// reference build only (Linux/MKL, per Release/Debug); elsewhere (macOS/Accelerate: UNOBSERVED) the
// route is recorded and only contracts are asserted.
TEST(SqpSolverCertifiedFallback,
     T3TheTierSolvedRungReachesTheSameVerdictOnTheSameLinearizationDenseArm) {
    run_t3_tier_rung_same_verdict(hven::linear::DensePolicy::kAuto);
}
// THE BASIS PATH on the movers' premise: the tests above turn the equality
// basis OFF because their inconsistency is a dependent row pair. With it ON the
// pair is split at x0, the dropped row's combination gap (4 s) is read at two distinct iterates
// with identical Jacobian values -- in every QP mode.
//
// RE-DERIVED: that evidence no longer ends the solve. It was the
// basis's own kInfeasible exit with no elastic activation; now the evidence is reported and
// every row handed back, the QP on both rows is inconsistent, the elastic ladder and the
// restoration run, and the verdict is the restoration's certified kInfeasible (the
// violation of an affine pair is convex, so its first-order certificate is the right one).
TEST(SqpSolverCertifiedFallback, E1TheDependentInconsistentPairIsCertifiedByTheEqualityBasis) {
    for (QpMode mode : {QpMode::kWalk, QpMode::kSsn, QpMode::kIpqp}) {
        SCOPED_TRACE(static_cast<int>(mode));
        SqpOptions opts = with_sqp_walk();
        opts.qp_mode = mode;
        opts.common.max_iterations = 60;
        opts.advanced.equality_basis = true;
        W2T7ScaledInconsistentEqualitiesModel model(1.0e2, 2.0, 0.5);
        const SqpResult sol =
            SqpSolver(opts).solve(hven::detail::problem_ref(model), (model).start_point());
        EXPECT_EQ(sol.status, SolveStatus::kInfeasible);
        EXPECT_TRUE(sol.infeasibility_certified);
        const SqpEqualityBasisReport &rep = sol.equality_basis;
        EXPECT_TRUE(rep.computed);
        EXPECT_TRUE(rep.handed_off);
        EXPECT_TRUE(rep.dropped_rows.empty());
        ASSERT_EQ(rep.split_dropped_rows.size(), 1u);
        EXPECT_EQ(rep.inconsistent_row, rep.split_dropped_rows[0]);
        EXPECT_EQ(rep.negligible_row, -1);
        EXPECT_NEAR(std::abs(rep.inconsistent_gap), 4.0e2, 1e-9);
        EXPECT_EQ(rep.inconsistent_support.size(), 1u);
        EXPECT_GE(rep.evidence_major_first, 0);
        EXPECT_GT(rep.evidence_major_second, rep.evidence_major_first);
        EXPECT_GE(sol.counters.elastic_activations, 1) << "the rows reach the QPs again";
    }
}

// =============================================================================
// SqpGl0: where globalization spends work without progress. The cause split of
// rejected steps, the f/h split of accepted steps, the run-length histogram and the
// per-major switching ratio, each pinned on a fixture whose trajectory is derived above.
// =============================================================================

namespace {

// min 0 s.t. x^2 - 1 = 0 from x0 = (1 + s^2)/(2 s)-inverse such that the Newton step lands at
// h_new = 99.5: (1 - x0^2)/(2 x0) = 9.975 gives x_new^2 - 1 = 9.975^2 = 99.5006. With f == 0 the
// model predicts nothing (pred_df = 0 < delta h^2), so the trial is h-type; tau_0 = 100, so it
// clears Eq. (8) (99.5006 <= 100) and fails Eq. (12) (> 0.99 * 100 = 99).
class HTypeRejectModel : public NlpModel {
  public:
    static double x0() { return -9.975 + std::sqrt(9.975 * 9.975 + 1.0); }
    Index n() const override { return 1; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &) const override { return 0.0; }
    Vec eval_grad(const Vec &) const override { return Vec::Zero(1); }
    Vec eval_ce(const Vec &x) const override {
        Vec c(1);
        c << x(0) * x(0) - 1.0;
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double, const Vec &le, const Vec &) const override {
        SpMatRM h(1, 1);
        h.insert(0, 0) = 2.0 * le(0);
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &x) const override {
        SpMatRM j(1, 1);
        j.insert(0, 0) = 2.0 * x(0);
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 1); }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(1, -kInfBound);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(1, kInfBound);
        return u;
    }
    Vec start_point() const override {
        Vec x(1);
        x << x0();
        return x;
    }
};

// The two identities every solve satisfies, whatever the strategy.
void expect_gl0_identities(const SqpCounters &c) {
    EXPECT_EQ(c.rejected_steps, c.diagnostics.reject_funnel_ceiling +
                                    c.diagnostics.reject_f_armijo + c.diagnostics.reject_h_funnel +
                                    c.diagnostics.reject_qp_failed + c.diagnostics.reject_other);
    EXPECT_EQ(c.steps_accepted, c.diagnostics.accepted_f_type + c.diagnostics.accepted_h_type);
    Index run_sum = 0;
    for (const Index b : c.diagnostics.rejection_run_histogram) {
        run_sum += b;
    }
    EXPECT_EQ(run_sum, c.rejected_steps);
    // bucket k-1 is the k-th consecutive counted rejection, so a run reaching position k also
    // passed position k-1: the histogram never rises. The last bucket is the saturating "5 or
    // more" one (a run of six puts two rejections in it), so the check stops before it.
    for (std::size_t k = 1; k + 1 < c.diagnostics.rejection_run_histogram.size(); ++k) {
        EXPECT_LE(c.diagnostics.rejection_run_histogram[k],
                  c.diagnostics.rejection_run_histogram[k - 1])
            << k;
    }
}

} // namespace

// FlatQuarticModel at radius 2: the first trial is an f-type step (h == 0) whose objective RISES
// (RejectionShrinksAndRetriesHotly), so the one rejection is an Armijo failure, a run of length
// one; the second trial is accepted, f-type.
TEST(SqpGl0, AnArmijoFailureIsCountedAsOne) {
    FlatQuarticModel model;
    SqpOptions opts;
    opts.trust_region_initial = 2.0;
    opts.common.max_iterations = 20;
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    const SqpCounters &c = sol.counters;
    expect_gl0_identities(c);
    EXPECT_EQ(c.rejected_steps, 2);
    EXPECT_EQ(c.diagnostics.reject_f_armijo, 2);
    EXPECT_EQ(c.diagnostics.reject_funnel_ceiling, 0);
    EXPECT_EQ(c.diagnostics.reject_h_funnel, 0);
    EXPECT_EQ(c.diagnostics.reject_qp_failed, 0);
    EXPECT_EQ(c.diagnostics.reject_other, 0);
    EXPECT_EQ(c.diagnostics.accepted_h_type, 0)
        << "h == 0 throughout: the switching condition always holds";
    EXPECT_EQ(c.diagnostics.accepted_f_type, c.steps_accepted);
    EXPECT_EQ(c.diagnostics.rejection_run_histogram, (std::array<Index, 5>{1, 1, 0, 0, 0}));
}

// The restoration-signature fixture (SecondOrderInfeasibleModel): trials at radius 4, 2, 1 each
// overshoot the funnel (h_new = 1000 Delta^2 > tau = 100). Stopped after three majors, the solve
// holds exactly three consecutive Eq. (8) rejections at the start point: one run, reaching position
// three.
TEST(SqpGl0, FunnelCeilingRejectionsFormOneRunOfThree) {
    SecondOrderInfeasibleModel model;
    SqpOptions opts;
    opts.trust_region_initial = 4.0;
    opts.common.max_iterations = 3;
    StepLog log;
    record_steps_into(opts, &log);
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), model.start_point());
    const SqpCounters &c = sol.counters;
    expect_gl0_identities(c);
    ASSERT_EQ(log.verdict.size(), 3u);
    for (int k = 0; k < 3; ++k) {
        EXPECT_EQ(log.verdict[k], StepVerdict::kReject) << k;
        EXPECT_GT(log.ctx[k].h_new, kFunnelTauBar) << k;
    }
    EXPECT_EQ(c.rejected_steps, 3);
    EXPECT_EQ(c.diagnostics.reject_funnel_ceiling, 3);
    EXPECT_EQ(c.diagnostics.reject_f_armijo + c.diagnostics.reject_h_funnel +
                  c.diagnostics.reject_qp_failed + c.diagnostics.reject_other,
              0);
    EXPECT_EQ(c.diagnostics.rejection_run_histogram, (std::array<Index, 5>{1, 1, 1, 0, 0}));
    EXPECT_EQ(c.steps_accepted, 0);
}

// An h-type trial inside the funnel that fails Eq. (12): see HTypeRejectModel.
TEST(SqpGl0, AnHTypeFunnelDecreaseFailureIsCountedAsOne) {
    HTypeRejectModel model;
    SqpOptions opts;
    opts.trust_region_initial = 20.0;
    opts.common.max_iterations = 30;
    StepLog log;
    record_steps_into(opts, &log);
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), model.start_point());
    const SqpCounters &c = sol.counters;
    expect_gl0_identities(c);
    ASSERT_GE(log.ctx.size(), 1u);
    EXPECT_EQ(log.verdict[0], StepVerdict::kReject);
    EXPECT_NEAR(log.ctx[0].h_new, 99.5006, 1e-3);
    EXPECT_GT(log.ctx[0].h_new, kFunnelBeta * kFunnelTauBar);
    EXPECT_LE(log.ctx[0].h_new, kFunnelTauBar);
    EXPECT_GE(c.diagnostics.reject_h_funnel, 1);
    EXPECT_EQ(c.diagnostics.reject_h_funnel, 2);
    EXPECT_EQ(c.diagnostics.reject_funnel_ceiling, 0);
    EXPECT_EQ(c.diagnostics.reject_f_armijo, 0);
}

// A routed QP failure is a rejection with no judged trial: the TwinSaddle fixture's first
// subproblem fails and the radius shrinks (QpNumericalErrorShrinksInsteadOfAborting).
TEST(SqpGl0, ARoutedQpFailureIsItsOwnCause) {
    TwinSaddleModel model(2);
    SqpOptions opts;
    opts.trust_region_initial = 3.0;
    opts.trust_region_max = 100.0;
    opts.common.max_iterations = 40;
    twin_saddle_premise(opts);
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    const SqpCounters &c = sol.counters;
    expect_gl0_identities(c);
    EXPECT_EQ(c.rejected_steps, 1);
    EXPECT_EQ(c.diagnostics.reject_qp_failed, 1);
    EXPECT_EQ(c.diagnostics.reject_funnel_ceiling + c.diagnostics.reject_f_armijo +
                  c.diagnostics.reject_h_funnel + c.diagnostics.reject_other,
              0);
    EXPECT_EQ(c.qp_failures_routed, 1);
    EXPECT_EQ(c.diagnostics.rejection_run_histogram, (std::array<Index, 5>{1, 0, 0, 0, 0}));
    EXPECT_EQ(c.steps_accepted, 2);
}

// An h-type acceptance is counted as one: HS-style start with h > 0 and an objective that
// predicts little (HTypeRejectModel at a start whose Newton step lands inside beta*tau).
TEST(SqpGl0, AnHTypeAcceptanceIsCountedAsHType) {
    HTypeRejectModel model;
    SqpOptions opts;
    opts.trust_region_initial = 1.0e3;
    opts.trust_region_max = 1.0e4;
    opts.common.max_iterations = 40;
    SqpSolver driver(opts);
    Vec x0(1);
    x0 << 30.0; // h0 = 899, tau = 1123.75; the Newton step to ~15 lowers h
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), x0);
    const SqpCounters &c = sol.counters;
    expect_gl0_identities(c);
    EXPECT_GE(c.diagnostics.accepted_h_type, 1);
}

// A strategy that reports no cause is counted in reject_other, never dropped; six refusals in a row
// at one iterate fill the histogram through its last bucket.
TEST(SqpGl0, ACallersStrategyWithoutACauseCountsAsOther) {
    struct RejectTwice final : GlobalizationStrategy {
        FunnelStrategy inner;
        Index rejects = 0;
        StepVerdict judge(const StepContext &c) override {
            return rejects++ < 6 ? StepVerdict::kReject : inner.judge(c);
        }
        void reset(double h0) override { inner.reset(h0); }
        void resume_from_restoration(double h) override { inner.resume_from_restoration(h); }
    };
    FlatQuarticModel model;
    SqpOptions opts;
    opts.trust_region_initial = 2.0;
    opts.common.max_iterations = 40;
    opts.advanced.make_strategy = []() -> std::unique_ptr<GlobalizationStrategy> {
        return std::make_unique<RejectTwice>();
    };
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), model.start_point());
    const SqpCounters &c = sol.counters;
    expect_gl0_identities(c);
    EXPECT_EQ(c.diagnostics.reject_other, 6);
    EXPECT_EQ(c.diagnostics.reject_f_armijo + c.diagnostics.reject_funnel_ceiling +
                  c.diagnostics.reject_h_funnel,
              0);
    // One run of six: positions 1..6, the last two sharing the "5 or more" bucket.
    EXPECT_EQ(c.diagnostics.rejection_run_histogram, (std::array<Index, 5>{1, 1, 1, 1, 2}));
}

// R_k on SecondOrderInfeasibleModel at the start point: h = 0.5, g = (-0.01, -9.9995), the
// first trial's step p = (4, -0.5) (radius-pinned in x0, forced in x1) with H = diag(0.001, 0.001):
//   pred_df = -(g.p + 0.5 p.H.p) = -(-0.04 + 4.99975 + 0.5 * 0.001 * 16.25) = -4.967875
//   R_0     = pred_df / (0.999 * 0.25) = -19.890...
TEST(SqpGl0, TheSwitchingRatioIsPredOverDeltaHSquared) {
    SecondOrderInfeasibleModel model;
    SqpOptions opts;
    opts.trust_region_initial = 4.0;
    opts.common.max_iterations = 40;
    StepLog log;
    record_steps_into(opts, &log);
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_GE(sol.history.size(), 2u); // 12b-2: the first attempt is on record 1
    ASSERT_TRUE(sol.history[1].diagnostics.sqp->switching_ratio.has_value());
    const double r0 = *sol.history[1].diagnostics.sqp->switching_ratio;
    EXPECT_NEAR(r0, -4.967875 / (0.999 * 0.25), 1e-9);
    // And it is the formula applied to the first judged context, bit for bit.
    ASSERT_FALSE(log.ctx.empty());
    EXPECT_EQ(std::bit_cast<std::uint64_t>(r0),
              std::bit_cast<std::uint64_t>(log.ctx[0].pred_df /
                                           (kFunnelDelta * log.ctx[0].h_old * log.ctx[0].h_old)));
    // R < 1 is the switching condition violated: the trial is h-type, as the log's own reading of
    // the same context shows.
    EXPECT_LT(r0, 1.0);
}

// At h == 0 the ratio is +inf (the model predicts a decrease), the f-type regime; a row whose
// QP did not solve to a step carries none.
TEST(SqpGl0, TheSwitchingRatioIsInfiniteAtZeroViolationAndAbsentWithoutAStep) {
    FlatQuarticModel model;
    SqpOptions opts;
    opts.trust_region_initial = 2.0;
    opts.common.max_iterations = 20;
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_GE(sol.history.size(), 2u);
    for (const IterationRecord &r : sol.history) {
        if (r.sqp->qp_solved.value_or(false)) {
            ASSERT_TRUE(r.diagnostics.sqp->switching_ratio.has_value());
            EXPECT_EQ(r.sqp->violation_l1, 0.0);
            EXPECT_EQ(*r.diagnostics.sqp->switching_ratio, std::numeric_limits<double>::infinity());
        } else {
            EXPECT_FALSE(r.diagnostics.sqp->switching_ratio.has_value());
        }
    }
    EXPECT_FALSE(sol.history.front().sqp->qp_solved.has_value())
        << "12b-2: the first record is stepless (no attempt reached it)";
}

// The ratio is built without a division at a zero denominator: no FE_DIVBYZERO / FE_INVALID,
// so a measure-only quantity neither dirties the FP flags nor trips an FP trap.
TEST(SqpGl0, TheSwitchingRatioRaisesNoFloatingPointFlagAtZeroViolation) {
    volatile double pos = 3.5;
    volatile double neg = -3.5;
    volatile double zero = 0.0;
    volatile double h = 0.0;
    // Each result goes through a volatile store before the flags are read: the optimizer (the
    // build has no FENV_ACCESS) may not move a floating-point operation across a
    // volatile access, so the flags read are those of the helper's own operations.
    volatile double out = 0.0;
    int raised = 0;
    const auto take = [&](double pred_df, double denominator) {
        std::feclearexcept(FE_ALL_EXCEPT);
        out = hven::detail::switching_ratio_value(pred_df, denominator);
        raised |= std::fetestexcept(FE_DIVBYZERO | FE_INVALID);
        return out;
    };
    const double a = take(pos, kFunnelDelta * h * h);
    const double b = take(neg, kFunnelDelta * h * h);
    const double c = take(zero, kFunnelDelta * h * h);
    const double d = take(zero, 0.0);
    EXPECT_EQ(raised, 0);
    EXPECT_EQ(a, std::numeric_limits<double>::infinity());
    EXPECT_EQ(b, -std::numeric_limits<double>::infinity());
    EXPECT_TRUE(std::isnan(c));
    EXPECT_TRUE(std::isnan(d));
    // A nonzero denominator divides exactly as written.
    volatile double h1 = 0.5;
    EXPECT_EQ(take(pos, kFunnelDelta * h1 * h1), pos / (kFunnelDelta * h1 * h1));
    std::feclearexcept(FE_ALL_EXCEPT);
}

// And end to end: FlatQuarticModel has h == 0 on every solved row (the ratio is +inf there), so a
// solve over it reaches the zero-denominator branch; the ratio's site must leave the division flags
// clear. Cleared right before the solve; the solve is otherwise ordinary.
TEST(SqpGl0, ASolveThroughZeroViolationRowsRaisesNoDivisionFlag) {
    FlatQuarticModel model;
    SqpOptions opts;
    opts.trust_region_initial = 2.0;
    opts.common.max_iterations = 20;
    SqpSolver driver(opts);
    const Vec x0 = model.start_point();
    std::feclearexcept(FE_ALL_EXCEPT);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), x0);
    const int raised = std::fetestexcept(FE_DIVBYZERO | FE_INVALID);
    std::feclearexcept(FE_ALL_EXCEPT);
    bool reached_zero_h_row = false;
    for (const IterationRecord &r : sol.history) {
        reached_zero_h_row =
            reached_zero_h_row ||
            (r.diagnostics.sqp->switching_ratio.has_value() && r.sqp->violation_l1 == 0.0);
    }
    ASSERT_TRUE(reached_zero_h_row) << "premise: an h == 0 row with a ratio";
    EXPECT_EQ(raised, 0);
}

// A non-finite rollback is not a counted rejection, so it must not advance the histogram's run: a
// rejection after it is the FIRST of its run (bucket 0), never a bucket-1 entry with bucket 0
// empty. The strategy accepts the first trial (onto the non-finite point, rolled back), refuses
// the next one, then defers to the funnel.
TEST(SqpGl0, ARejectionAfterANonFiniteRollbackIsTheFirstOfItsRun) {
    struct RejectSecond final : GlobalizationStrategy {
        FunnelStrategy inner;
        Index calls = 0;
        StepVerdict judge(const StepContext &c) override {
            const StepVerdict v = inner.judge(c);
            return calls++ == 1 ? StepVerdict::kReject : v;
        }
        void reset(double h0) override { inner.reset(h0); }
        void resume_from_restoration(double h) override { inner.resume_from_restoration(h); }
    };
    ASSERT_EQ(9.0 + (0.0 - 9.0), 0.0);
    NonfiniteAtTheBoundModel model(0.0);
    SqpOptions opts = nonfinite_rollback_options();
    opts.advanced.make_strategy = []() -> std::unique_ptr<GlobalizationStrategy> {
        return std::make_unique<RejectSecond>();
    };
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), model.start_point());
    const SqpCounters &c = sol.counters;
    ASSERT_GE(c.nonfinite_step_rollbacks, 1) << "premise: a rollback happened";
    ASSERT_EQ(c.rejected_steps, 1) << "premise: exactly the one refusal after it";
    expect_gl0_identities(c);
    EXPECT_EQ(c.diagnostics.reject_other, 1);
    EXPECT_EQ(c.diagnostics.rejection_run_histogram, (std::array<Index, 5>{1, 0, 0, 0, 0}));
}

// The identities over the HS battery's models at the default options: they hold on every solve,
// accepted-only and rejection-heavy alike.
TEST(SqpGl0, TheIdentitiesHoldAcrossTheHsBattery) {
    Index total_rejections = 0;
    Index solves = 0;
    const auto run = [&](const NlpModel &m, double tr) {
        SqpOptions opts;
        opts.trust_region_initial = tr;
        opts.trust_region_max = 1.0e4;
        opts.common.max_iterations = 120;
        const SqpResult sol =
            SqpSolver(with_sqp_walk(opts)).solve(hven::detail::problem_ref(m), m.start_point());
        expect_gl0_identities(sol.counters);
        total_rejections += sol.counters.rejected_steps;
        ++solves;
    };
    for (const double tr : {1.0, 10.0, 1000.0}) {
        run(hven::test_support::Hs1Model(), tr);
        run(hven::test_support::Hs3Model(), tr);
        run(hven::test_support::Hs5Model(), tr);
        run(hven::test_support::Hs6Model(), tr);
        run(hven::test_support::Hs7Model(), tr);
        run(hven::test_support::Hs76Model(), tr);
        run(hven::test_support::Hs10Model(), tr);
        run(hven::test_support::Hs11Model(), tr);
        run(hven::test_support::Hs12Model(), tr);
        run(hven::test_support::Hs14Model(), tr);
    }
    EXPECT_EQ(solves, 30);
    EXPECT_GT(total_rejections, 0) << "premise: the battery rejects somewhere";
}

// ---------------------------------------------------------------------------
// The failure exits' acceptable label -- its two predicates, at their boundaries.
// ---------------------------------------------------------------------------

TEST(Rf1AcceptableLabel, OnlyTheFailureExitsAreLabelable) {
    using hven::detail::sqp_exit_is_labelable;
    const SolveStatus statuses[] = {SolveStatus::kOptimal,        SolveStatus::kAcceptable,
                                    SolveStatus::kIterationLimit, SolveStatus::kInfeasible,
                                    SolveStatus::kStalled,        SolveStatus::kDiverging,
                                    SolveStatus::kNumericalError, SolveStatus::kInterrupted,
                                    SolveStatus::kWorkLimit,      SolveStatus::kTimeLimit};
    int labelable = 0;
    for (const SolveStatus s : statuses) {
        for (int r = 0; r <= static_cast<int>(StopReason::kCallerStationarityStalled); ++r) {
            const auto reason = static_cast<StopReason>(r);
            const bool expect =
                (s == SolveStatus::kNumericalError &&
                 (reason == StopReason::kSubproblemFailure ||
                  reason == StopReason::kRestorationRefused ||
                  reason == StopReason::kRestorationFailed ||
                  reason == StopReason::kRestorationNoClaim)) ||
                (s == SolveStatus::kStalled && (reason == StopReason::kSubproblemIterationLimit ||
                                                reason == StopReason::kTrustRegionFloor ||
                                                reason == StopReason::kRestorationStalled ||
                                                reason == StopReason::kCallerStationarityStalled));
            EXPECT_EQ(sqp_exit_is_labelable(s, reason), expect)
                << to_string(s) << " / " << to_string(reason);
            labelable += expect ? 1 : 0;
        }
    }
    EXPECT_EQ(labelable, 8);
}

// The QP-failure retry ladder: each rung's skip rule, and the order.
TEST(Rf1RetryLadder, EachRungIsTakenOnlyWhenItChangesTheQp) {
    using hven::detail::choose_retry_rung;
    using hven::detail::RetryRung;
    using hven::detail::RetryRungInputs;
    const auto bit = [](RetryRung r) { return static_cast<std::uint8_t>(r); };
    RetryRungInputs in;
    in.shrunk_radius = 1.0;
    in.primal_regularization = 1e-8;
    // R1: taken when the window was active, or when the failed reach exceeds the shrunk radius.
    in.window_active = true;
    EXPECT_EQ(choose_retry_rung(in), RetryRung::kShrink);
    in.window_active = false;
    in.step_inf = 1.5;
    EXPECT_EQ(choose_retry_rung(in), RetryRung::kShrink);
    in.step_inf = 1.0; // at the shrunk radius: the shrink cuts nothing
    EXPECT_EQ(choose_retry_rung(in), RetryRung::kAlgebra);
    // R2: only after a warm start from a non-empty working set.
    in.warm_nonempty = true;
    EXPECT_EQ(choose_retry_rung(in), RetryRung::kCold);
    in.used = bit(RetryRung::kCold);
    EXPECT_EQ(choose_retry_rung(in), RetryRung::kAlgebra);
    // R3: always, once, on a walk failure.
    in.used |= bit(RetryRung::kAlgebra);
    EXPECT_EQ(choose_retry_rung(in), RetryRung::kNone) << "R4 needs a dependent/zero-motion exit";
    // R4: after a dependent-blocker or zero-motion termination, when the raise changes the value.
    in.dependent_or_zero_motion = true;
    EXPECT_EQ(choose_retry_rung(in), RetryRung::kRegularization);
    in.primal_regularization = 1e-4; // already at the cap
    EXPECT_EQ(choose_retry_rung(in), RetryRung::kNone);
    in.primal_regularization = 1e-8;
    in.used |= bit(RetryRung::kRegularization);
    EXPECT_EQ(choose_retry_rung(in), RetryRung::kNone);
    // A tier failure takes neither R3 nor R4.
    RetryRungInputs tier;
    tier.walk_owned = false;
    tier.dependent_or_zero_motion = true;
    tier.primal_regularization = 1e-8;
    tier.shrunk_radius = 1.0;
    EXPECT_EQ(choose_retry_rung(tier), RetryRung::kNone);
    // A used R1 is skipped even when it would cut.
    RetryRungInputs used;
    used.window_active = true;
    used.used = bit(RetryRung::kShrink);
    EXPECT_EQ(choose_retry_rung(used), RetryRung::kAlgebra);
    EXPECT_DOUBLE_EQ(hven::detail::retry_regularization(1e-8), 1e-6);
    EXPECT_DOUBLE_EQ(hven::detail::retry_regularization(1e-3), 1e-4);
}

// The restoration phase's stall window. A flat best h is cut at the window
// AND only once the reference sample is kRestorationStallMinPasses passes back; a best h falling
// by 10% per window never is; the comparison is inclusive at the 10% mark.
TEST(Rf1RestorationStall, AFlatBestIsCutAtTheWindowAndTheFloorAndAFallingOneIsNot) {
    using hven::detail::RestorationStallWindow;
    // Flat (BRITGAS's grind at h ~ 1e-5): alive until the window has elapsed AND five passes
    // lie behind the reference, then cut. Six passes cover 5000 factorizations here.
    RestorationStallWindow flat(5000);
    EXPECT_FALSE(flat.observe(0, 1e-5));
    EXPECT_FALSE(flat.observe(1000, 0.99e-5));
    EXPECT_FALSE(flat.observe(2000, 0.98e-5));
    EXPECT_FALSE(flat.observe(3000, 0.975e-5));
    EXPECT_FALSE(flat.observe(4000, 0.973e-5));
    EXPECT_TRUE(flat.observe(5000, 0.97e-5));
    // The window still binds when passes are plentiful: ten passes inside 100 factorizations
    // of a 5000 window are not a stall.
    RestorationStallWindow dense(5000);
    for (Index f = 0; f < 100; f += 10) {
        EXPECT_FALSE(dense.observe(f, 1e-5)) << "f = " << f;
    }
    EXPECT_FALSE(dense.observe(4999, 1e-5));
    EXPECT_TRUE(dense.observe(5000, 1e-5));
    // Falling 10% per 4000 factorizations (CRESC100's phase, 1.67e5 -> 7e4): never cut, long
    // past the window.
    RestorationStallWindow falling(5000);
    double h = 1.67e5;
    for (Index f = 0; f <= 40000; f += 1000) {
        EXPECT_FALSE(falling.observe(f, h)) << "f = " << f;
        if (f % 4000 == 3000) {
            h *= 0.85;
        }
    }
    // The 10% mark is inclusive: a best exactly 0.9 of the windowed best stays alive. The
    // reference is the sample five passes back, so these passes sit one per factorization.
    for (const auto &[best, stalled] : {std::pair{0.9, false}, std::pair{0.9000001, true}}) {
        RestorationStallWindow mark(1);
        for (Index f = 0; f <= 4; ++f) {
            EXPECT_FALSE(mark.observe(f, 1.0));
        }
        EXPECT_EQ(mark.observe(5, best), stalled) << "best = " << best;
    }
}

// One pass costing more than the window must not fire it -- the case the minimum-passes floor
// exists for. The NET3 and BRITGAS passes cost thousands of factorizations each; before the floor,
// the second observation of a flat best was already a stall.
TEST(Rf1RestorationStall, OnePassCostingMoreThanTheWindowIsNotAStall) {
    using hven::detail::kRestorationStallMinPasses;
    using hven::detail::RestorationStallWindow;
    RestorationStallWindow w(5000);
    EXPECT_FALSE(w.observe(0, 1.0));
    EXPECT_FALSE(w.observe(6000, 1.0)) << "one 6000-factorization pass spans the window";
    Index f = 6000;
    for (std::size_t pass = 2; pass < kRestorationStallMinPasses; ++pass) {
        f += 6000;
        EXPECT_FALSE(w.observe(f, 1.0)) << "pass " << pass;
    }
    f += 6000;
    EXPECT_TRUE(w.observe(f, 1.0)) << "the floor reached on a flat best";
}

// A new run keeps the running best but forgets the samples, so the restart's passes are
// measured against the restart's own history.
TEST(Rf1RestorationStall, ANewRunKeepsTheBestAndForgetsTheSamples) {
    using hven::detail::RestorationStallWindow;
    RestorationStallWindow w(10);
    for (Index f = 0; f <= 50; f += 10) {
        w.observe(f, 1.0);
    }
    EXPECT_TRUE(w.observe(60, 1.0)) << "the first run is flat";
    w.new_run();
    // The restart's incumbent is higher; the running best (1.0) stays.
    EXPECT_FALSE(w.observe(60, 5.0));
    for (Index f = 70; f <= 100; f += 10) {
        EXPECT_FALSE(w.observe(f, 5.0)) << "f = " << f;
    }
    EXPECT_TRUE(w.observe(110, 5.0)) << "five passes of its own, still no 10% fall from the best";
    // A restart that does fall is not cut: the reference sample carries the old best (1.0 at
    // the restart's start), so a new best of 0.5 falls more than 10% against it.
    RestorationStallWindow p(10);
    p.observe(0, 1.0);
    p.new_run();
    for (Index f = 0; f <= 40; f += 10) {
        EXPECT_FALSE(p.observe(f, 4.0));
    }
    EXPECT_FALSE(p.observe(50, 0.5));
    EXPECT_FALSE(p.observe(60, 0.4));
    // The kept best is what cuts a restart that never gets below it. A best of 1.0, a new run,
    // then six passes (each costing 100, ten times the window) falling 5.0 -> 2.0: every sample
    // carries the kept best 1.0, and 1.0 is no 10% fall against itself, so the sixth pass is cut.
    // Were the best forgotten, the restart's own fall (5.0 -> 2.0) would keep it alive.
    const auto restart = [](bool forget_best) {
        RestorationStallWindow r(10);
        r.observe(0, 1.0);
        r.new_run();
        // The counterfactual: a window that never saw the 1.0 (what a new_run that also reset the
        // best would leave).
        if (forget_best) {
            r = RestorationStallWindow(10);
        }
        const double falling[] = {5.0, 4.0, 3.5, 3.0, 2.5, 2.0};
        std::vector<bool> cut;
        Index f = 100;
        for (const double h : falling) {
            cut.push_back(r.observe(f, h));
            f += 100;
        }
        return cut;
    };
    const std::vector<bool> kept = restart(false);
    const std::vector<bool> forgotten = restart(true);
    for (std::size_t i = 0; i + 1 < kept.size(); ++i) {
        EXPECT_FALSE(kept[i]) << "pass " << i << ": under the floor";
        EXPECT_FALSE(forgotten[i]) << "pass " << i << ": under the floor";
    }
    EXPECT_TRUE(kept.back()) << "the best kept at 1.0: the restart never falls below it";
    EXPECT_FALSE(forgotten.back()) << "the best forgotten: 5.0 -> 2.0 is a fall";
}

TEST(Rf1RestorationStall, TheBestIsARunningMinimumAndTheWindowSlides) {
    using hven::detail::RestorationStallWindow;
    // A restart whose incumbent starts higher does not undo progress.
    RestorationStallWindow w(1000);
    EXPECT_FALSE(w.observe(0, 1.0));
    EXPECT_FALSE(w.observe(500, 0.5));
    EXPECT_FALSE(w.observe(900, 2.0)) << "a higher observation leaves the best at 0.5";
    EXPECT_FALSE(w.observe(1500, 0.46));
    EXPECT_FALSE(w.observe(1600, 3.0));
    EXPECT_FALSE(w.observe(2500, 3.0)) << "reference = best at 0 (1.0), a 54% fall";
    // At 2600 the reference is the best at the latest observation at or before 1600 that keeps
    // five passes behind it (0.5, at 500): 0.46 falls less than 10% against it.
    EXPECT_TRUE(w.observe(2600, 3.0));
    // A NaN never improves the best.
    RestorationStallWindow n(10);
    EXPECT_FALSE(n.observe(0, 1.0));
    for (Index f = 10; f <= 40; f += 10) {
        EXPECT_FALSE(n.observe(f, std::numeric_limits<double>::quiet_NaN()));
    }
    EXPECT_TRUE(n.observe(50, std::numeric_limits<double>::quiet_NaN()));
    // A zero window cuts once the floor's passes lie behind the reference (no fall over no work).
    RestorationStallWindow zero(0);
    for (Index f = 0; f < 5; ++f) {
        EXPECT_FALSE(zero.observe(f, 1.0));
    }
    EXPECT_TRUE(zero.observe(5, 1.0));
    // Sliding: progress made early in the window does not keep the phase alive forever.
    RestorationStallWindow slide(1000);
    for (Index f = 0; f <= 400; f += 100) {
        EXPECT_FALSE(slide.observe(f, f == 0 ? 1.0 : 0.5));
    }
    EXPECT_FALSE(slide.observe(1000, 0.5)) << "reference = best at 0 (1.0)";
    EXPECT_TRUE(slide.observe(1100, 0.5)) << "reference = best at 100 (0.5)";
}

// The trust-region-floor exit: both conjuncts, inclusive, NaN-safe.
TEST(Rf1TrustRegionFloor, TheExitNeedsAFeasiblePointAndANoiseLevelPromise) {
    using hven::detail::trust_region_floor_exit_applies;
    const double eps = std::numeric_limits<double>::epsilon();
    const double f = -7.1e6;
    const double noise = 100.0 * eps * std::abs(f);
    using hven::detail::FeasibilityGates;
    const double tol = 1e-6;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const auto feasible = [&](const FeasibilityGates &g) { return g.within(tol); };
    EXPECT_TRUE(trust_region_floor_exit_applies(feasible({1e-9, nan, false}), f, noise));
    EXPECT_TRUE(trust_region_floor_exit_applies(feasible({1e-6, nan, false}), f, -1.0));
    EXPECT_FALSE(trust_region_floor_exit_applies(feasible({1e-6, nan, false}), f, 2.0 * noise));
    EXPECT_FALSE(trust_region_floor_exit_applies(feasible({2e-6, nan, false}), f, 0.0));
    EXPECT_TRUE(trust_region_floor_exit_applies(feasible({0.0, nan, false}), 0.5, 100.0 * eps));
    EXPECT_FALSE(trust_region_floor_exit_applies(feasible({0.0, nan, false}), 0.5, 101.0 * eps));
    EXPECT_FALSE(trust_region_floor_exit_applies(feasible({nan, nan, false}), f, 0.0));
    EXPECT_FALSE(trust_region_floor_exit_applies(feasible({0.0, nan, false}), f, nan));
    // The caller-unit gate of a scaled solve is read too (see the feasibility-gates test below):
    // engine inside, caller outside refuses; both inside accepts; an unscaled solve ignores
    // `caller`.
    EXPECT_FALSE(trust_region_floor_exit_applies(feasible({5e-7, 5e-5, true}), f, 0.0));
    EXPECT_TRUE(trust_region_floor_exit_applies(feasible({5e-7, 5e-7, true}), f, 0.0));
    EXPECT_FALSE(trust_region_floor_exit_applies(feasible({5e-7, nan, true}), f, 0.0));
    EXPECT_TRUE(trust_region_floor_exit_applies(feasible({5e-7, 5e-5, false}), f, 0.0));
}

// No restoration from a feasible point: a solver failure (kNumericalError / kIterationLimit) at a
// point the convergence test calls feasible, and never an answer (kOptimal, kInfeasible).
TEST(RestoMonoG2, NoRestorationForASolverFailureAtAFeasiblePoint) {
    using hven::detail::subproblem_failure_at_feasible_point_applies;
    EXPECT_TRUE(subproblem_failure_at_feasible_point_applies(QpStatus::kNumericalError, true));
    EXPECT_TRUE(subproblem_failure_at_feasible_point_applies(QpStatus::kIterationLimit, true));
    EXPECT_FALSE(subproblem_failure_at_feasible_point_applies(QpStatus::kNumericalError, false));
    EXPECT_FALSE(subproblem_failure_at_feasible_point_applies(QpStatus::kInfeasible, true));
    EXPECT_FALSE(subproblem_failure_at_feasible_point_applies(QpStatus::kOptimal, true));
}

// The convergence test's feasibility gates: one spelling for the no-worse
// exit, the retained-rows retry and the no-restoration rule. Inclusive,
// NaN-safe, and every active unit system is read: the engine inf-norm alone on an unscaled
// solve, the engine AND the caller-unit measure on a scaled one (rows or columns).
TEST(RestoMonoB2, FeasibilityGatesReadEveryActiveUnitSystem) {
    using hven::detail::FeasibilityGates;
    const double tol = 1e-6;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    // Unscaled: the caller field is not read, whatever it holds.
    EXPECT_TRUE((FeasibilityGates{1e-6, 99.0, false}).within(tol));
    EXPECT_FALSE((FeasibilityGates{2e-6, 0.0, false}).within(tol));
    // Scaled: engine inside, caller outside -- the point the convergence test refuses.
    EXPECT_TRUE((FeasibilityGates{5e-7, 5e-5, true}).engine_within(tol));
    EXPECT_FALSE((FeasibilityGates{5e-7, 5e-5, true}).within(tol));
    EXPECT_TRUE((FeasibilityGates{5e-7, 1e-6, true}).within(tol));
    EXPECT_FALSE((FeasibilityGates{nan, 0.0, true}).within(tol));
    EXPECT_FALSE((FeasibilityGates{0.0, nan, true}).within(tol));
    // No worse than the entry in the feasibility that is reported: the caller's units.
    const FeasibilityGates entry{10.0, 1000.0, true};
    EXPECT_TRUE((FeasibilityGates{10.0, 1000.0, true}).no_worse_than(entry));
    EXPECT_TRUE((FeasibilityGates{3.0, 5.0, true}).no_worse_than(entry));
    EXPECT_FALSE((FeasibilityGates{3.0, 1000.5, true}).no_worse_than(entry)) << "caller worse";
    EXPECT_TRUE((FeasibilityGates{10.5, 5.0, true}).no_worse_than(entry)) << "engine worse";
    EXPECT_TRUE(
        (FeasibilityGates{3.0, 1e9, false}).no_worse_than(FeasibilityGates{10.0, 0.0, false}))
        << "an unscaled solve reads the engine alone";
    EXPECT_FALSE((FeasibilityGates{nan, 5.0, false}).no_worse_than(entry));
    EXPECT_FALSE((FeasibilityGates{3.0, nan, true}).no_worse_than(entry));
    // Improves on: each active gate strictly lower or already within tol.
    EXPECT_TRUE((FeasibilityGates{3.0, 5.0, true}).improves_on(entry, tol));
    EXPECT_FALSE((FeasibilityGates{3.0, 1000.0, true}).improves_on(entry, tol));
    EXPECT_FALSE((FeasibilityGates{10.0, 5.0, true}).improves_on(entry, tol));
    EXPECT_TRUE(
        (FeasibilityGates{3.0, 5e-7, true}).improves_on(FeasibilityGates{10.0, 1e-7, true}, tol));
}

// The retry ladder's projection onto the box, window included where it meets it.
TEST(Rf1BoxProjection, TheIterateLandsInsideTheWindowedBox) {
    QpProblem qp;
    qp.lower = Vec::Constant(3, -10.0);
    qp.upper = Vec::Constant(3, 10.0);
    qp.lower(2) = 5.0; // the window [-1, 1] around clamp(0) = 5 is [4, 6] -> [5, 6]
    qp.H = SpMatRM(3, 3);
    qp.g = Vec::Zero(3);
    Vec x(3);
    x << 0.5, -3.0, 7.0;
    EXPECT_TRUE(hven::detail::project_onto_subproblem_box(qp, 1.0, x));
    EXPECT_DOUBLE_EQ(x(0), 0.5);
    EXPECT_DOUBLE_EQ(x(1), -1.0);
    EXPECT_DOUBLE_EQ(x(2), 6.0);
    EXPECT_FALSE(hven::detail::project_onto_subproblem_box(qp, 1.0, x));
}

TEST(Rf1AcceptableLabel, EachTierIsReadInclusivelyAndANanFails) {
    using hven::detail::sqp_point_acceptable;
    SqpTerminationOptions t;
    t.acceptable_stationarity_tol = 1e-2;
    t.acceptable_equality_tol = 2e-3;
    t.acceptable_inequality_tol = 3e-3;
    t.acceptable_complementarity_tol = 4e-3;
    SqpKkt k;
    k.stationarity = t.acceptable_stationarity_tol;
    k.complementarity = t.acceptable_complementarity_tol;
    const double fe = t.acceptable_equality_tol;
    const double fi = t.acceptable_inequality_tol;
    EXPECT_TRUE(sqp_point_acceptable(k, fe, fi, t)) << "every reading exactly at its tolerance";
    const double inf = std::numeric_limits<double>::infinity();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    SqpKkt s = k;
    s.stationarity = std::nextafter(k.stationarity, inf);
    EXPECT_FALSE(sqp_point_acceptable(s, fe, fi, t)) << "stationarity";
    SqpKkt c = k;
    c.complementarity = std::nextafter(k.complementarity, inf);
    EXPECT_FALSE(sqp_point_acceptable(c, fe, fi, t)) << "complementarity";
    EXPECT_FALSE(sqp_point_acceptable(k, std::nextafter(fe, inf), fi, t)) << "equality";
    EXPECT_FALSE(sqp_point_acceptable(k, fe, std::nextafter(fi, inf), t)) << "inequality";
    EXPECT_FALSE(sqp_point_acceptable(k, nan, fi, t)) << "an unmeasured equality half";
    EXPECT_FALSE(sqp_point_acceptable(k, fe, nan, t)) << "an unmeasured inequality half";
    SqpKkt ns = k;
    ns.stationarity = nan;
    EXPECT_FALSE(sqp_point_acceptable(ns, fe, fi, t)) << "a NaN stationarity";
    SqpKkt nf = k;
    nf.finite = false;
    EXPECT_FALSE(sqp_point_acceptable(nf, fe, fi, t)) << "a non-finite measurement";
}

// v0.2.2: the tier is validated finite and > 0 only. One below its convergence tolerance is legal
// and is read at the convergence tolerance: each tolerance in effect is the larger of the two,
// paired stationarity and complementarity with optimality_tol, equality and inequality with
// feasibility_tol.
TEST(Rf1AcceptableLabel, TheTierIsReadNoTighterThanConvergence) {
    const auto refuses = [](auto edit) {
        SqpOptions o;
        edit(o);
        EXPECT_THROW(validate(o), std::invalid_argument);
    };
    refuses([](SqpOptions &o) {
        o.termination.acceptable_stationarity_tol = std::numeric_limits<double>::infinity();
    });
    refuses([](SqpOptions &o) {
        o.termination.acceptable_equality_tol = std::numeric_limits<double>::quiet_NaN();
    });
    refuses([](SqpOptions &o) { o.termination.acceptable_inequality_tol = 0.0; });
    SqpOptions below;
    below.common.optimality_tol = 1e-3;
    below.common.feasibility_tol = 2e-3;
    below.termination.acceptable_stationarity_tol = 1e-7;
    below.termination.acceptable_equality_tol = 1e-7;
    below.termination.acceptable_inequality_tol = 5e-3;
    below.termination.acceptable_complementarity_tol = 1e-7;
    EXPECT_NO_THROW(validate(below));
    const SqpTerminationOptions t = hven::detail::effective_acceptable_tolerances(below);
    EXPECT_EQ(t.acceptable_stationarity_tol, 1e-3);
    EXPECT_EQ(t.acceptable_equality_tol, 2e-3);
    EXPECT_EQ(t.acceptable_inequality_tol, 5e-3) << "above its convergence tolerance: unchanged";
    EXPECT_EQ(t.acceptable_complementarity_tol, 1e-3);
    // A failure exit's point that meets the convergence tolerances is labelled at the effective
    // tier, which the caller's 1e-7 tier alone would refuse.
    SqpKkt k;
    k.stationarity = 5e-4;
    k.complementarity = 5e-4;
    EXPECT_FALSE(hven::detail::sqp_point_acceptable(k, 1e-3, 1e-3, below.termination));
    EXPECT_TRUE(hven::detail::sqp_point_acceptable(k, 1e-3, 1e-3, t));
    const SqpTerminationOptions d = hven::detail::effective_acceptable_tolerances(SqpOptions{});
    EXPECT_EQ(d.acceptable_stationarity_tol, SqpTerminationOptions{}.acceptable_stationarity_tol)
        << "the defaults are their own effective values";
    EXPECT_EQ(d.acceptable_equality_tol, SqpTerminationOptions{}.acceptable_equality_tol);
    EXPECT_EQ(d.acceptable_inequality_tol, SqpTerminationOptions{}.acceptable_inequality_tol);
    EXPECT_EQ(d.acceptable_complementarity_tol,
              SqpTerminationOptions{}.acceptable_complementarity_tol);
}

// The subproblem-failure exit under a wide tier (was here on the TwinSaddle fixture, which the
// retry-ladder rungs now rescue): moved with its still-failing fixture to the seam executable,
// Rf1RetryLadderSeam.ASubproblemFailureAtAnAcceptablePointIsLabelledAndNothingElseMoves.

HVEN_SUPPRESS_DEPRECATED_END
