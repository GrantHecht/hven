// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

// This file compiles on MKL platforms only (tests/CMakeLists.txt gates it on
// NOT APPLE), which is what lets a test here read MKL's own thread state
// directly to check hven's call-scoped thread handling.
#include <mkl_service.h>

#include <hven/core/pattern_hash.h>
#include <hven/core/types.h>
#include <hven/detail/linear/analysis_tally.h>
#include <hven/detail/linear/thread_scope.h>
#include <hven/linear/symmetric_factor.h>

#include "linear/support/grid_control_kkt.h"
#include "support/mkl_threading.h"

namespace {

using hven::Index;
using hven::Mat;
using hven::SpMatRM;
using hven::Vec;
using hven::linear::Factorization;
using hven::linear::FactorizeOutcome;
using hven::linear::InertiaEvidence;
using hven::linear::SymmetricFactor;

// Every fixture below is a small matrix with an exactly representable
// solution (integer entries, integer right-hand sides), so the round trip
// through the factorization is only a few ULPs wide and a 1e-14 relative
// bound holds without slack.
constexpr double kTightRelTol = 1e-14;

// |actual - expected| <= rel_tol * max(1, |expected|): a relative bound above
// 1 that degrades to an absolute 1e-14 for small entries, matching the
// convention the dense factor's suite already uses.
void expect_vec_near(const Vec &actual, const Vec &expected, double rel_tol = kTightRelTol) {
    ASSERT_EQ(actual.size(), expected.size());
    for (Index i = 0; i < actual.size(); ++i) {
        const double e = expected(i);
        EXPECT_NEAR(actual(i), e, rel_tol * std::max(1.0, std::abs(e))) << "at entry " << i;
    }
}

// Bit-for-bit equality, entry by entry: used where the contract says two
// solves ran against the identical factorization with nothing interleaved,
// so anything short of identical would be a real finding.
void expect_vec_identical(const Vec &actual, const Vec &expected) {
    ASSERT_EQ(actual.size(), expected.size());
    for (Index i = 0; i < actual.size(); ++i) {
        EXPECT_EQ(actual(i), expected(i)) << "at entry " << i;
    }
}

// Builds the upper-triangle CSR form the surface takes: entry (i, j >= i) is
// stored when it is on the diagonal (always, even at value zero -- the
// backend needs the structural diagonal) or when `pattern(i, j)` is nonzero.
// Passing `pattern` separately is what lets a test vary VALUES while holding
// the sparsity pattern fixed, which is the whole point of the analyze-once
// lifecycle.
SpMatRM upper_csr(const Mat &values, const Mat &pattern) {
    const Index n = values.rows();
    std::vector<Eigen::Triplet<double>> triplets;
    for (Index i = 0; i < n; ++i) {
        for (Index j = i; j < n; ++j) {
            if (i == j || pattern(i, j) != 0.0) {
                triplets.emplace_back(static_cast<int>(i), static_cast<int>(j), values(i, j));
            }
        }
    }
    SpMatRM A(n, n);
    A.setFromTriplets(triplets.begin(), triplets.end());
    A.makeCompressed();
    return A;
}

SpMatRM upper_csr(const Mat &values) { return upper_csr(values, values); }

// 4x4 discrete Laplacian tridiag(-1, 2, -1): symmetric positive definite,
// inertia (4, 0, 0).
Mat spd4() {
    Mat A(4, 4);
    A << 2, -1, 0, 0, /**/ -1, 2, -1, 0, /**/ 0, -1, 2, -1, /**/ 0, 0, -1, 2;
    return A;
}

// 3x3 saddle point: a 2x2 positive definite Hessian block bordered by one
// full-rank constraint row. Analytic inertia (2 positive, 1 negative, 0
// zero) -- the canonical shape the KKT oracle sees.
Mat saddle3() {
    Mat K(3, 3);
    K << 2, 0, 1, /**/ 0, 3, 1, /**/ 1, 1, 0;
    return K;
}

// 3x3 exactly singular: in the reordering {0,2},{1} it is block diagonal,
// with the {0,2} block contributing one positive and one negative eigenvalue
// and the {1} block contributing an exactly zero one. Analytic inertia
// (1, 1, 1).
Mat singular3() {
    Mat K(3, 3);
    K << 1, 0, 1, /**/ 0, 0, 0, /**/ 1, 0, 0;
    return K;
}

SymmetricFactor::Options default_options() { return SymmetricFactor::Options{}; }

// Factorizes and asserts the backend was happy, so the tests below can read
// like the lifecycle they are exercising rather than like error handling.
void factorize_ok(SymmetricFactor &factor, const SpMatRM &A) {
    const FactorizeOutcome outcome = factor.factorize(A);
    ASSERT_EQ(outcome.status, FactorizeOutcome::Status::kOk)
        << "backend error " << outcome.backend_code;
}

} // namespace

// =============================================================================
// Lifecycle
// =============================================================================

// The load-bearing property of the whole surface: three numeric
// factorizations on one sparsity pattern cost exactly one symbolic analysis,
// and every solve in between is correct.
TEST(SymmetricFactor, AnalyzeOnceFactorizeManyOnAFixedPattern) {
    const Mat dense = spd4();
    const Vec x_exact = (Vec(4) << 1.0, 2.0, 3.0, 4.0).finished();
    const Vec b = dense * x_exact;

    SymmetricFactor factor(default_options());
    factor.analyze(upper_csr(dense));
    EXPECT_EQ(factor.counters().analyze_count, 1);
    EXPECT_EQ(factor.epoch(), 0u);

    // Scaling the matrix scales the solution by the reciprocal; the scale
    // factors are powers of two, so the expected values stay exact.
    const double scales[] = {1.0, 2.0, 4.0};
    for (int round = 0; round < 3; ++round) {
        const Mat scaled = scales[round] * dense;
        factorize_ok(factor, upper_csr(scaled, dense));

        Vec x(4);
        factor.solve(b, x);
        expect_vec_near(x, Vec(x_exact / scales[round]));

        EXPECT_EQ(factor.counters().analyze_count, 1) << "factorize() must never re-analyze";
        EXPECT_EQ(factor.counters().factorize_count, round + 1);
        EXPECT_EQ(factor.counters().solve_count, round + 1);
        EXPECT_EQ(factor.epoch(), static_cast<std::uint64_t>(round + 1));
    }
}

TEST(SymmetricFactor, FactorizeRejectsAForeignPattern) {
    SymmetricFactor factor(default_options());
    factor.analyze(upper_csr(spd4()));

    // Same size, different sparsity pattern: an entry the analysis never saw.
    Mat other = spd4();
    other(0, 3) = 1.0;
    other(3, 0) = 1.0;

    EXPECT_THROW(factor.factorize(upper_csr(other)), std::invalid_argument);
    EXPECT_EQ(factor.counters().factorize_count, 0);
    EXPECT_EQ(factor.counters().analyze_count, 1) << "a rejected factorize must not re-analyze";
}

// The pattern guard is skippable BY DECLARATION, and the declaration changes
// nothing but whether the guard ran: same numerics, same solve, same backend
// counters -- only the guard counter separates the two calls.
TEST(SymmetricFactor, AnAssumedPatternSkipsTheGuardAndNothingElse) {
    const Mat dense = spd4();
    const Vec x_exact = (Vec(4) << 1.0, 2.0, 3.0, 4.0).finished();
    const Vec b = dense * x_exact;
    const SpMatRM A = upper_csr(dense);

    SymmetricFactor verified(default_options());
    SymmetricFactor assumed(default_options());
    verified.analyze(A);
    assumed.analyze(A);

    // analyze() takes a pattern hash of its own; neither engine has run the
    // FACTORIZE guard yet.
    EXPECT_EQ(verified.counters().pattern_verify_count, 0);
    EXPECT_EQ(assumed.counters().pattern_verify_count, 0);

    const FactorizeOutcome verified_out = verified.factorize(A);
    const FactorizeOutcome assumed_out =
        assumed.factorize(A, SymmetricFactor::PatternCheck::kAssumeAnalyzed);

    ASSERT_EQ(verified_out.status, FactorizeOutcome::Status::kOk);
    ASSERT_EQ(assumed_out.status, FactorizeOutcome::Status::kOk);
    EXPECT_EQ(assumed_out.backend_code, verified_out.backend_code);
    EXPECT_EQ(assumed_out.inertia.positive, verified_out.inertia.positive);
    EXPECT_EQ(assumed_out.inertia.negative, verified_out.inertia.negative);

    EXPECT_EQ(verified.counters().pattern_verify_count, 1);
    EXPECT_EQ(assumed.counters().pattern_verify_count, 0)
        << "a declared pattern is the whole point: no O(nnz) walk";

    // Every other counter moves identically, so the skip is visible in exactly
    // one place and nowhere else.
    EXPECT_EQ(assumed.counters().factorize_count, verified.counters().factorize_count);
    EXPECT_EQ(assumed.counters().analyze_count, verified.counters().analyze_count);
    EXPECT_EQ(assumed.epoch(), verified.epoch());

    // And the numbers the two engines produce are the same numbers, bit for
    // bit -- the guard reads the matrix and decides whether to throw; it feeds
    // nothing into the factorization.
    Vec x_verified(4);
    Vec x_assumed(4);
    verified.solve(b, x_verified);
    assumed.solve(b, x_assumed);
    for (int i = 0; i < 4; ++i) {
        EXPECT_EQ(x_assumed[i], x_verified[i]);
    }
}

// The guard is not weakened for callers that do not opt out: the default
// argument is the verifying one, so every existing call site is unchanged and
// a foreign pattern is still refused.
TEST(SymmetricFactor, TheGuardCounterCountsRejectedCallsToo) {
    SymmetricFactor factor(default_options());
    factor.analyze(upper_csr(spd4()));

    Mat other = spd4();
    other(0, 3) = 1.0;
    other(3, 0) = 1.0;

    EXPECT_THROW(factor.factorize(upper_csr(other)), std::invalid_argument);
    EXPECT_EQ(factor.counters().pattern_verify_count, 1)
        << "the guard ran -- that is why the call was rejected";
    EXPECT_EQ(factor.counters().factorize_count, 0)
        << "and the rejected call never reached the backend";
}

TEST(SymmetricFactor, MisuseOrderingThrows) {
    SymmetricFactor factor(default_options());
    const SpMatRM A = upper_csr(spd4());

    // factorize before analyze
    EXPECT_THROW(factor.factorize(A), std::logic_error);

    Vec b = Vec::Ones(4);
    Vec x(4);

    // solve before factorize, with and without a symbolic analysis in hand
    EXPECT_THROW(factor.solve(b, x), std::logic_error);
    EXPECT_THROW(factor.share(), std::logic_error);
    factor.analyze(A);
    EXPECT_THROW(factor.solve(b, x), std::logic_error);
    EXPECT_THROW(factor.solve_partial(SymmetricFactor::SolvePhase::kForward, b, x),
                 std::logic_error);
    EXPECT_THROW(factor.share(), std::logic_error);

    // ... and none of that counted as work.
    EXPECT_EQ(factor.counters().factorize_count, 0);
    EXPECT_EQ(factor.counters().solve_count, 0);
    EXPECT_EQ(factor.counters().partial_solve_count, 0);
}

TEST(SymmetricFactor, AnalyzeRejectsMalformedInput) {
    SymmetricFactor factor(default_options());

    // Not compressed.
    SpMatRM uncompressed(3, 3);
    uncompressed.insert(0, 0) = 1.0;
    uncompressed.insert(1, 1) = 1.0;
    uncompressed.insert(2, 2) = 1.0;
    EXPECT_THROW(factor.analyze(uncompressed), std::invalid_argument);

    // Not square.
    SpMatRM rectangular(2, 3);
    rectangular.insert(0, 0) = 1.0;
    rectangular.makeCompressed();
    EXPECT_THROW(factor.analyze(rectangular), std::invalid_argument);

    // Empty.
    SpMatRM empty(0, 0);
    empty.makeCompressed();
    EXPECT_THROW(factor.analyze(empty), std::invalid_argument);

    // Stores the lower triangle too -- the surface takes the upper triangle.
    SpMatRM both_triangles(2, 2);
    both_triangles.insert(0, 0) = 2.0;
    both_triangles.insert(0, 1) = 1.0;
    both_triangles.insert(1, 0) = 1.0;
    both_triangles.insert(1, 1) = 2.0;
    both_triangles.makeCompressed();
    EXPECT_THROW(factor.analyze(both_triangles), std::invalid_argument);

    // A row with no structural diagonal.
    SpMatRM no_diagonal(2, 2);
    no_diagonal.insert(0, 0) = 2.0;
    no_diagonal.insert(0, 1) = 1.0;
    no_diagonal.makeCompressed();
    EXPECT_THROW(factor.analyze(no_diagonal), std::invalid_argument);

    EXPECT_EQ(factor.counters().analyze_count, 0);
}

TEST(SymmetricFactor, SolveRejectsSizeMismatch) {
    SymmetricFactor factor(default_options());
    const SpMatRM A = upper_csr(spd4());
    factor.analyze(A);
    factorize_ok(factor, A);

    Vec short_rhs = Vec::Ones(3);
    Vec x4(4);
    EXPECT_THROW(factor.solve(short_rhs, x4), std::invalid_argument);

    Vec b4 = Vec::Ones(4);
    Vec short_x(3);
    EXPECT_THROW(factor.solve(b4, short_x), std::invalid_argument);

    Mat RHS = Mat::Ones(4, 2);
    Mat X_wrong(4, 3);
    EXPECT_THROW(factor.solve(RHS, X_wrong), std::invalid_argument);

    EXPECT_EQ(factor.counters().solve_count, 0);
}

TEST(SymmetricFactor, ADecompositionOutsideTheEnumerationThrows) {
    SymmetricFactor::Options bad = default_options();
    bad.decomposition = static_cast<hven::linear::Decomposition>(1);
    EXPECT_THROW(SymmetricFactor{bad}, std::logic_error);
}

// =============================================================================
// Inertia evidence
// =============================================================================

TEST(SymmetricFactor, InertiaOfAnSpdMatrixIsAllPositive) {
    const SpMatRM A = upper_csr(spd4());
    SymmetricFactor factor(default_options());
    factor.analyze(A);
    const FactorizeOutcome outcome = factor.factorize(A);
    ASSERT_EQ(outcome.status, FactorizeOutcome::Status::kOk);

    const InertiaEvidence &evidence = outcome.inertia;
    EXPECT_EQ(evidence.state, InertiaEvidence::State::kObserved);
    EXPECT_EQ(evidence.positive, 4);
    EXPECT_EQ(evidence.negative, 0);
    EXPECT_EQ(evidence.zero, 0);
    EXPECT_TRUE(evidence.zero_is_derived) << "MKL derives the zero class rather than reporting it";
    ASSERT_TRUE(evidence.perturbed_pivots.has_value())
        << "the perturbed-pivot counter is always present on this backend";
    EXPECT_GE(*evidence.perturbed_pivots, 0);

    // inertia() reports the same evidence as the outcome did.
    const InertiaEvidence queried = factor.inertia();
    EXPECT_EQ(queried.state, evidence.state);
    EXPECT_EQ(queried.positive, evidence.positive);
    EXPECT_EQ(queried.negative, evidence.negative);
    EXPECT_EQ(queried.zero, evidence.zero);
}

TEST(SymmetricFactor, InertiaOfASaddlePointIsObserved) {
    const SpMatRM K = upper_csr(saddle3());
    SymmetricFactor factor(default_options());
    factor.analyze(K);
    const FactorizeOutcome outcome = factor.factorize(K);
    ASSERT_EQ(outcome.status, FactorizeOutcome::Status::kOk);

    EXPECT_EQ(outcome.inertia.state, InertiaEvidence::State::kObserved);
    EXPECT_EQ(outcome.inertia.positive, 2);
    EXPECT_EQ(outcome.inertia.negative, 1);
    EXPECT_EQ(outcome.inertia.zero, 0);
    ASSERT_TRUE(outcome.inertia.perturbed_pivots.has_value());
    EXPECT_EQ(*outcome.inertia.perturbed_pivots, 0)
        << "a well-conditioned saddle point needs no pivot perturbation";
}

// An exactly singular matrix, whose analytic inertia is (1, 1, 1).
//
// PINNED OBSERVED BEHAVIOR, not the analytic answer: this backend does not
// report the zero class. It perturbs the zero pivot into a signed one, counts
// that in the perturbed-pivot counter, and returns positive/negative counts
// that sum to the dimension -- so the DERIVED zero count reads 0 and the only
// signal that a sign was fabricated rather than measured is
// perturbed_pivots > 0. That is exactly the reason perturbed_pivots is part
// of the evidence and why a driver must consult it before trusting an
// inertia. The invariants asserted first (state, derivation flag, the
// subtraction itself) hold regardless; the counts after them are what this
// backend was observed to produce.
TEST(SymmetricFactor, InertiaOfASingularMatrixDerivesItsZeroClass) {
    const SpMatRM K = upper_csr(singular3());
    SymmetricFactor factor(default_options());
    factor.analyze(K);
    const FactorizeOutcome outcome = factor.factorize(K);
    ASSERT_EQ(outcome.status, FactorizeOutcome::Status::kOk)
        << "this backend perturbs its way through a singular matrix rather than failing";

    const InertiaEvidence &evidence = outcome.inertia;
    EXPECT_EQ(evidence.state, InertiaEvidence::State::kObserved);
    EXPECT_TRUE(evidence.zero_is_derived);
    EXPECT_EQ(evidence.zero, 3 - evidence.positive - evidence.negative)
        << "the zero class is the derived remainder, by construction";

    ASSERT_TRUE(evidence.perturbed_pivots.has_value());
    EXPECT_GT(*evidence.perturbed_pivots, 0)
        << "the perturbed-pivot counter is the only tell that this factorization is not exact";
    EXPECT_EQ(evidence.positive, 2);
    EXPECT_EQ(evidence.negative, 1);
    EXPECT_EQ(evidence.zero, 0);
}

// =============================================================================
// Partial solves
// =============================================================================

TEST(SymmetricFactor, PartialSolvesComposeToTheFullSolve) {
    const Mat dense = saddle3();
    const SpMatRM K = upper_csr(dense);
    const Vec x_exact = (Vec(3) << 1.0, 2.0, -3.0).finished();
    const Vec b = dense * x_exact;

    SymmetricFactor factor(default_options());
    factor.analyze(K);
    factorize_ok(factor, K);

    ASSERT_TRUE(factor.supports_partial_solve());

    Vec x_full(3);
    factor.solve(b, x_full);
    expect_vec_near(x_full, x_exact);

    Vec y(3);
    Vec z(3);
    Vec x_composed(3);
    factor.solve_partial(SymmetricFactor::SolvePhase::kForward, b, y);
    factor.solve_partial(SymmetricFactor::SolvePhase::kDiagonal, y, z);
    factor.solve_partial(SymmetricFactor::SolvePhase::kBackward, z, x_composed);

    expect_vec_near(x_composed, x_full);
    EXPECT_EQ(factor.counters().solve_count, 1);
    EXPECT_EQ(factor.counters().partial_solve_count, 3)
        << "partial solves are counted separately; three of them are not one solve";
}

// Refinement is a full-solve setting. The backend requires it off during a
// phase-split solve and produces a silently wrong answer otherwise, so the
// implementation forces it off around every partial solve regardless of
// configuration. The check: with refinement configured ON, the composed
// partials still reproduce a full solve computed with refinement OFF.
TEST(SymmetricFactor, ConfiguredRefinementDoesNotLeakIntoPartialSolves) {
    const Mat dense = saddle3();
    const SpMatRM K = upper_csr(dense);
    const Vec x_exact = (Vec(3) << 1.0, 2.0, -3.0).finished();
    const Vec b = dense * x_exact;

    SymmetricFactor unrefined(default_options());
    unrefined.analyze(K);
    factorize_ok(unrefined, K);
    Vec reference(3);
    const hven::linear::SolveInfo unrefined_info = unrefined.solve(b, reference);
    ASSERT_TRUE(unrefined_info.refinement_steps.has_value());
    EXPECT_EQ(*unrefined_info.refinement_steps, 0) << "refinement was configured off";

    SymmetricFactor::Options refined = default_options();
    refined.max_refinement_steps = 2;
    SymmetricFactor factor(refined);
    factor.analyze(K);
    factorize_ok(factor, K);
    ASSERT_TRUE(factor.supports_partial_solve());

    // The configured refinement is real and reported, not merely accepted.
    Vec x_refined(3);
    const hven::linear::SolveInfo refined_info = factor.solve(b, x_refined);
    ASSERT_TRUE(refined_info.refinement_steps.has_value());
    EXPECT_EQ(*refined_info.refinement_steps, 2);
    expect_vec_near(x_refined, x_exact);

    Vec y(3);
    Vec z(3);
    Vec x_composed(3);
    const hven::linear::SolveInfo forward =
        factor.solve_partial(SymmetricFactor::SolvePhase::kForward, b, y);
    const hven::linear::SolveInfo diagonal =
        factor.solve_partial(SymmetricFactor::SolvePhase::kDiagonal, y, z);
    const hven::linear::SolveInfo backward =
        factor.solve_partial(SymmetricFactor::SolvePhase::kBackward, z, x_composed);

    // Partial solves ran with refinement off, whatever the engine was
    // configured with.
    EXPECT_EQ(forward.refinement_steps.value_or(-1), 0);
    EXPECT_EQ(diagonal.refinement_steps.value_or(-1), 0);
    EXPECT_EQ(backward.refinement_steps.value_or(-1), 0);

    // The composition still reproduces a full solve computed with refinement
    // off -- the refinement setting did not leak into it.
    expect_vec_near(x_composed, reference);

    // ... and the setting was RESTORED afterward: the next full solve gets
    // its refinement back. Drop the restore and this reads 0.
    Vec x_after(3);
    const hven::linear::SolveInfo after = factor.solve(b, x_after);
    EXPECT_EQ(after.refinement_steps.value_or(-1), 2)
        << "the refinement cap must survive a partial solve";
    expect_vec_near(x_after, x_exact);
}

// Why supports_partial_solve() exists at all. On a factorization with a
// perturbed pivot, the composed partials do not merely lose a few digits --
// they return a different answer, by eight orders of magnitude, with no error
// raised anywhere. A caller that composes partials without consulting the
// predicate gets that silently.
TEST(SymmetricFactor, ComposedPartialsDivergeWhenTheGateIsClosed) {
    const Mat dense = singular3();
    const SpMatRM K = upper_csr(dense);
    const Vec b = (Vec(3) << 1.0, 2.0, 3.0).finished();

    SymmetricFactor factor(default_options());
    factor.analyze(K);
    const FactorizeOutcome outcome = factor.factorize(K);
    ASSERT_EQ(outcome.status, FactorizeOutcome::Status::kOk);
    ASSERT_FALSE(factor.supports_partial_solve());

    Vec x_full(3);
    factor.solve(b, x_full);

    Vec y(3);
    Vec z(3);
    Vec x_composed(3);
    factor.solve_partial(SymmetricFactor::SolvePhase::kForward, b, y);
    factor.solve_partial(SymmetricFactor::SolvePhase::kDiagonal, y, z);
    factor.solve_partial(SymmetricFactor::SolvePhase::kBackward, z, x_composed);

    EXPECT_GT((x_composed - x_full).norm(), 1.0)
        << "the gate is closed on this factorization precisely because these disagree";
}

TEST(SymmetricFactor, SupportsPartialSolveIsFalseBeforeAFactorization) {
    SymmetricFactor factor(default_options());
    EXPECT_FALSE(factor.supports_partial_solve()) << "nothing composable exists yet";

    factor.analyze(upper_csr(spd4()));
    EXPECT_FALSE(factor.supports_partial_solve()) << "a symbolic analysis is not a factorization";
}

// The predicate is exactly "this factorization perturbed no pivots", and the
// singular fixture is a case where the backend really does perturb one.
TEST(SymmetricFactor, SupportsPartialSolveTracksPerturbedPivots) {
    const SpMatRM K = upper_csr(singular3());
    SymmetricFactor factor(default_options());
    factor.analyze(K);
    const FactorizeOutcome outcome = factor.factorize(K);
    ASSERT_EQ(outcome.status, FactorizeOutcome::Status::kOk);

    ASSERT_TRUE(outcome.inertia.perturbed_pivots.has_value());
    EXPECT_EQ(factor.supports_partial_solve(), *outcome.inertia.perturbed_pivots == 0);
    EXPECT_FALSE(factor.supports_partial_solve())
        << "this fixture is here because it does perturb a pivot";
}

// =============================================================================
// Multi-RHS and threading
// =============================================================================

TEST(SymmetricFactor, MultiRhsSolveMatchesPerColumnSolves) {
    const Mat dense = spd4();
    const SpMatRM A = upper_csr(dense);
    SymmetricFactor factor(default_options());
    factor.analyze(A);
    factorize_ok(factor, A);

    Mat X_exact(4, 2);
    X_exact.col(0) << 1.0, 2.0, 3.0, 4.0;
    X_exact.col(1) << -1.0, 0.5, 2.0, -3.0;
    const Mat RHS = dense * X_exact;

    Mat X(4, 2);
    factor.solve(RHS, X);
    expect_vec_near(Vec(X.col(0)), Vec(X_exact.col(0)));
    expect_vec_near(Vec(X.col(1)), Vec(X_exact.col(1)));
    EXPECT_EQ(factor.counters().solve_count, 1) << "one call is one solve, whatever its width";

    // The same answers through a strided destination (a block of a taller
    // matrix), which takes the copy-back path rather than solving into the
    // caller's buffer directly.
    Mat tall = Mat::Zero(5, 2);
    factor.solve(RHS, tall.topRows(4));
    expect_vec_near(Vec(tall.topRows(4).col(0)), Vec(X_exact.col(0)));
    expect_vec_near(Vec(tall.topRows(4).col(1)), Vec(X_exact.col(1)));
    EXPECT_EQ(tall.row(4).cwiseAbs().sum(), 0.0)
        << "the solve stayed inside the block it was given";
}

TEST(SymmetricFactor, ZeroColumnSolveIsANoOpAndCountsAsNoWork) {
    const SpMatRM A = upper_csr(spd4());
    SymmetricFactor factor(default_options());
    factor.analyze(A);
    factorize_ok(factor, A);

    Mat RHS(4, 0);
    Mat X(4, 0);
    factor.solve(RHS, X);
    EXPECT_EQ(factor.counters().solve_count, 0) << "nothing reached the backend";
}

TEST(SymmetricFactor, ExplicitThreadCountChangesNeitherCountersNorSolutions) {
    const Mat dense = spd4();
    const SpMatRM A = upper_csr(dense);
    const Vec x_exact = (Vec(4) << 1.0, 2.0, 3.0, 4.0).finished();
    const Vec b = dense * x_exact;

    SymmetricFactor::Options single = default_options();
    single.threads = 1;

    SymmetricFactor threaded(single);
    threaded.analyze(A);
    factorize_ok(threaded, A);
    Vec x_threaded(4);
    threaded.solve(b, x_threaded);

    SymmetricFactor defaulted(default_options());
    defaulted.analyze(A);
    factorize_ok(defaulted, A);
    Vec x_default(4);
    defaulted.solve(b, x_default);

    // Counters are exact across thread settings; values are compared at
    // tolerance, never bitwise -- a different thread count is allowed to
    // reassociate the arithmetic.
    EXPECT_EQ(threaded.counters().analyze_count, defaulted.counters().analyze_count);
    EXPECT_EQ(threaded.counters().factorize_count, defaulted.counters().factorize_count);
    EXPECT_EQ(threaded.counters().solve_count, defaulted.counters().solve_count);
    expect_vec_near(x_threaded, x_exact);
    expect_vec_near(x_default, x_exact);
}

// The other half of the call-scoped promise: hven undoes exactly what it did,
// so a caller who had a thread-local MKL override of their own still has it
// afterwards. Restoring a hardcoded zero would pass every assertion in the
// test above -- nothing there looks at what the thread was set to before --
// while quietly resetting every other MKL user on this thread to the global
// default.
//
// The value is read back the only way MKL exposes it: the setter returns the
// override it replaced, so setting 0 both reports the value in force and
// hands control back to the global setting, which is where this test wants
// the thread left anyway.
TEST(SymmetricFactor, APerInstanceThreadCountRestoresTheCallersOwnThreadLocalOverride) {
    HVEN_SKIP_IF_MKL_SEQUENTIAL();
    constexpr int kCallerOverride = 3;
    constexpr int kHvenThreads = 1;

    const Mat dense = spd4();
    const SpMatRM A = upper_csr(dense);
    const Vec x_exact = (Vec(4) << 1.0, 2.0, 3.0, 4.0).finished();
    const Vec b = dense * x_exact;

    SymmetricFactor::Options opts = default_options();
    opts.threads = kHvenThreads;

    mkl_set_num_threads_local(kCallerOverride);

    SymmetricFactor factor(opts);
    factor.analyze(A);
    factorize_ok(factor, A);
    Vec x(4);
    factor.solve(b, x);
    expect_vec_near(x, x_exact);

    const int in_force_after = mkl_set_num_threads_local(0);
    EXPECT_EQ(in_force_after, kCallerOverride)
        << "hven's call-scoped thread count must restore the caller's own thread-local "
           "override, not reset the thread to MKL's global setting";
}

// MKL may use fewer threads than it is given on a machine with few cores; off for one test.
class MklDynamicOff {
  public:
    MklDynamicOff() : before_(mkl_get_dynamic()) { mkl_set_dynamic(0); }
    ~MklDynamicOff() { mkl_set_dynamic(before_); }
    MklDynamicOff(const MklDynamicOff &) = delete;
    MklDynamicOff &operator=(const MklDynamicOff &) = delete;

  private:
    int before_;
};

// The setter moves nothing that was computed: the session, the epoch and the
// numerics stand, and a solve works. One analysis has one count, so the next
// factorize() takes an analysis of its own, on a session of its own, whose
// epochs go on from the old one's.
TEST(SymmetricFactor, ANewThreadCountKeepsTheNumericsAndTheNextFactorizationAnalyzesAgain) {
    HVEN_SKIP_IF_MKL_SEQUENTIAL();
    const MklDynamicOff dynamic_off;
    const Mat dense = spd4();
    const SpMatRM A = upper_csr(dense);
    const Vec x_exact = (Vec(4) << 1.0, 2.0, 3.0, 4.0).finished();
    const Vec b = dense * x_exact;

    SymmetricFactor::Options opts = default_options();
    opts.threads = 1;

    SymmetricFactor factor(opts);
    factor.analyze(A);
    factorize_ok(factor, A);
    Vec x(4);
    factor.solve(b, x);
    expect_vec_near(x, x_exact);

    const std::uint64_t session_before = factor.session_id();
    const std::uint64_t epoch_before = factor.epoch();

    factor.set_threads(2);

    EXPECT_EQ(factor.threads(), 2);
    EXPECT_EQ(factor.session_id(), session_before);
    EXPECT_EQ(factor.epoch(), epoch_before);
    EXPECT_EQ(factor.counters().analyze_count, 1);

    Vec x_after(4);
    factor.solve(b, x_after);
    expect_vec_near(x_after, x_exact);
    EXPECT_EQ(factor.counters().analyze_count, 1);
    factorize_ok(factor, A);
    EXPECT_EQ(factor.counters().analyze_count, 2);
    EXPECT_NE(factor.session_id(), session_before);
    EXPECT_EQ(factor.epoch(), epoch_before + 1) << "the second factorization committed normally";

    Vec x_refactorized(4);
    factor.solve(b, x_refactorized);
    expect_vec_near(x_refactorized, x_exact);
}

// Before there is a session, the setter still has somewhere to put the count:
// the next analyze() builds its session from it. Observable here only as "the
// engine works normally afterwards" -- what the count reaches once a session
// exists is pinned at the adapter boundary instead (tests/linear/
// test_fault_injection.cpp's ThreadCountObservation).
TEST(SymmetricFactor, AThreadCountSetBeforeAnalyzeIsCarriedIntoTheSession) {
    const Mat dense = spd4();
    const SpMatRM A = upper_csr(dense);
    const Vec x_exact = (Vec(4) << 1.0, 2.0, 3.0, 4.0).finished();
    const Vec b = dense * x_exact;

    SymmetricFactor factor(default_options());
    factor.set_threads(1);

    factor.analyze(A);
    factorize_ok(factor, A);
    Vec x(4);
    factor.solve(b, x);
    expect_vec_near(x, x_exact);
    EXPECT_EQ(factor.counters().analyze_count, 1);
}

// The setter takes the same argument rule the constructor does, and takes it
// BEFORE it moves anything: a rejected count leaves a working engine working.
TEST(SymmetricFactor, ANegativeThreadCountIsRejectedAndChangesNothing) {
    const Mat dense = spd4();
    const SpMatRM A = upper_csr(dense);
    const Vec x_exact = (Vec(4) << 1.0, 2.0, 3.0, 4.0).finished();
    const Vec b = dense * x_exact;

    SymmetricFactor::Options opts = default_options();
    opts.threads = 1;

    SymmetricFactor factor(opts);
    factor.analyze(A);
    factorize_ok(factor, A);

    EXPECT_THROW(factor.set_threads(-1), std::invalid_argument);

    EXPECT_EQ(factor.counters().analyze_count, 1);
    Vec x(4);
    factor.solve(b, x);
    expect_vec_near(x, x_exact);
}

// Lowered from 4 to 1 on one analysis, the factorization of this matrix returned no error, a wrong
// inertia and a wrong answer (MKL 2026.2); larger matrices crashed there, and lower counts above 1
// could hang. Raised on one analysis, it was right but no faster, as if on the analysis's threads.
TEST(SymmetricFactor, AFactorizationOnAnotherCountThanTheOneBeforeIsRight) {
    HVEN_SKIP_IF_MKL_SEQUENTIAL();
    const MklDynamicOff dynamic_off;
    const Index m = 12;
    const SpMatRM K = hven::test::grid_control_kkt(m);
    const Vec b = Vec::LinSpaced(K.rows(), 1.0, 2.0);

    SymmetricFactor::Options opts = default_options();
    opts.ordering = SymmetricFactor::Options::Ordering::kNestedDissection;
    opts.weighted_matching = true; // as the interior-point engine has it, where it came out wrong
    constexpr int kMost = hven::linear::detail::kMaxFactorizationThreads;
    opts.threads = kMost;
    SymmetricFactor factor(opts);
    const hven::linear::detail::AnalysisTally tally;
    factor.analyze(K);
    Index analyses = 1;
    for (const int threads : {kMost, 1, kMost, 1}) {
        SCOPED_TRACE(threads);
        analyses += factor.threads() == threads ? 0 : 1;
        factor.set_threads(threads);
        const FactorizeOutcome outcome = factor.factorize(K);
        EXPECT_EQ(outcome.status, FactorizeOutcome::Status::kOk);
        EXPECT_EQ(factor.counters().analyze_count, analyses);
        EXPECT_EQ(outcome.inertia.positive, 2 * m * m);
        EXPECT_EQ(outcome.inertia.negative, m * m);
        Vec x(K.rows());
        factor.solve(b, x);
        const Vec r = b - K.selfadjointView<Eigen::Upper>() * x;
        EXPECT_LE(r.lpNorm<Eigen::Infinity>(), 1e-9 * (1.0 + x.lpNorm<Eigen::Infinity>()));
    }
    // An analysis on another count cannot be reused, one on the same count could be.
    EXPECT_EQ(tally.analyses(), 4);
    EXPECT_EQ(tally.repeats(), 2);
}

// Two counts that the limit brings to the same number are one count.
TEST(SymmetricFactor, CountsAboveTheLimitShareOneAnalysis) {
    const MklDynamicOff dynamic_off;
    const SpMatRM K = hven::test::grid_control_kkt(12);
    SymmetricFactor::Options opts = default_options();
    opts.threads = hven::linear::detail::kMaxFactorizationThreads;
    SymmetricFactor factor(opts);
    factor.analyze(K);
    factorize_ok(factor, K);
    factor.set_threads(opts.threads + 4);
    factorize_ok(factor, K);
    EXPECT_EQ(factor.threads(), opts.threads + 4);
    EXPECT_EQ(factor.counters().analyze_count, 1);
}

// The new analysis has a session of its own: a handle goes on with the old factorization, on the
// count it was made on.
TEST(SymmetricFactor, AHandleOutlivesItsEmittersNewThreadCount) {
    HVEN_SKIP_IF_MKL_SEQUENTIAL();
    const MklDynamicOff dynamic_off;
    const SpMatRM K = hven::test::grid_control_kkt(12);
    SpMatRM twice = K;
    twice.coeffs() *= 2.0;
    const Vec b = Vec::LinSpaced(K.rows(), 1.0, 2.0);
    SymmetricFactor::Options opts = default_options();
    opts.threads = hven::linear::detail::kMaxFactorizationThreads;
    SymmetricFactor factor(opts);
    factor.analyze(K);
    factorize_ok(factor, K);
    Vec before(K.rows());
    factor.solve(b, before);
    const auto handle = factor.share();

    factor.set_threads(1);
    factorize_ok(factor, twice);
    Vec half(K.rows());
    factor.solve(b, half);
    Vec after(K.rows());
    handle->solve(b, after);
    const double scale = before.lpNorm<Eigen::Infinity>();
    EXPECT_LE((after - before).lpNorm<Eigen::Infinity>(), 1e-9 * scale);
    EXPECT_LE((2.0 * half - before).lpNorm<Eigen::Infinity>(), 1e-9 * scale);

    SymmetricFactor adopted = SymmetricFactor::adopt(handle);
    EXPECT_EQ(adopted.threads(), opts.threads) << "the count of the session it drives";
    factorize_ok(adopted, K);
    EXPECT_EQ(adopted.counters().analyze_count, 0);
}

// The thread that made the analysis is gone when another one factorizes: a count is given per call,
// to the thread that calls.
TEST(SymmetricFactor, AnAnalysisOutlivesTheThreadThatMadeIt) {
    HVEN_SKIP_IF_MKL_SEQUENTIAL();
    const MklDynamicOff dynamic_off;
    const Index m = 12;
    const SpMatRM K = hven::test::grid_control_kkt(m);
    const Vec b = Vec::LinSpaced(K.rows(), 1.0, 2.0);
    for (const int second : {hven::linear::detail::kMaxFactorizationThreads, 1}) {
        SCOPED_TRACE(second);
        SymmetricFactor::Options opts = default_options();
        opts.ordering = SymmetricFactor::Options::Ordering::kNestedDissection;
        opts.weighted_matching = true;
        opts.threads = hven::linear::detail::kMaxFactorizationThreads;
        SymmetricFactor factor(opts);
        std::thread([&] { factor.analyze(K); }).join();
        Vec x = Vec::Zero(K.rows());
        std::thread([&] {
            factor.set_threads(second);
            EXPECT_EQ(factor.factorize(K).status, FactorizeOutcome::Status::kOk);
            factor.solve(b, x);
        }).join();
        EXPECT_EQ(factor.counters().analyze_count, second == opts.threads ? 1 : 2);
        EXPECT_EQ(factor.inertia().positive, 2 * m * m);
        EXPECT_EQ(factor.inertia().negative, m * m);
        const Vec r = b - K.selfadjointView<Eigen::Upper>() * x;
        EXPECT_LE(r.lpNorm<Eigen::Infinity>(), 1e-9 * (1.0 + x.lpNorm<Eigen::Infinity>()));
    }
}

// =============================================================================
// Ordering and weighted matching (Options::ordering, Options::
// weighted_matching -- don't-write-by-default on this backend; weighted_matching
// is Pardiso-only, ordering is not -- see symmetric_factor.h's own doc
// comment on Options::ordering for the locked cross-backend mapping)
// =============================================================================

// The defaults-write-nothing rule itself has executable coverage in
// tests/linear/seam/test_fault_injection.cpp's PardisoIparmObservation suite
// (hven_fault_injection_tests), which compares hven's actual iparm[1]/
// iparm[12] against a fresh, independent pardisoinit() call -- see
// docs/testing.md. This suite (hven_linear_tests) is not where that observability
// lives (see PardisoIparmObserver's own doc comment for why: only the
// standalone fault-injection target recompiles the adapter TU with the
// hook that records it), so it is not duplicated here.

TEST(SymmetricFactor, MinimumDegreeOrderingFactorizesAndSolvesCorrectly) {
    SymmetricFactor::Options opts = default_options();
    opts.ordering = SymmetricFactor::Options::Ordering::kMinimumDegree;

    const Mat dense = spd4();
    const SpMatRM A = upper_csr(dense);
    const Vec x_exact = (Vec(4) << 1.0, 2.0, 3.0, 4.0).finished();
    const Vec b = dense * x_exact;

    SymmetricFactor factor(opts);
    factor.analyze(A);
    factorize_ok(factor, A);

    Vec x(4);
    factor.solve(b, x);
    expect_vec_near(x, x_exact);

    EXPECT_EQ(factor.counters().analyze_count, 1);
    EXPECT_EQ(factor.counters().factorize_count, 1);
    EXPECT_EQ(factor.counters().solve_count, 1);
    // Orderings change internals, never results: the counters and the
    // inertia read the same as the default-ordering baseline above.
    ASSERT_EQ(factor.inertia().state, InertiaEvidence::State::kObserved);
    EXPECT_EQ(factor.inertia().positive, 4);
    EXPECT_EQ(factor.inertia().negative, 0);
    EXPECT_EQ(factor.inertia().zero, 0);
}

TEST(SymmetricFactor, NestedDissectionOrderingFactorizesAndSolvesCorrectly) {
    SymmetricFactor::Options opts = default_options();
    opts.ordering = SymmetricFactor::Options::Ordering::kNestedDissection;

    const Mat dense = spd4();
    const SpMatRM A = upper_csr(dense);
    const Vec x_exact = (Vec(4) << 1.0, 2.0, 3.0, 4.0).finished();
    const Vec b = dense * x_exact;

    SymmetricFactor factor(opts);
    factor.analyze(A);
    factorize_ok(factor, A);

    Vec x(4);
    factor.solve(b, x);
    expect_vec_near(x, x_exact);

    EXPECT_EQ(factor.counters().analyze_count, 1);
    EXPECT_EQ(factor.counters().factorize_count, 1);
    EXPECT_EQ(factor.counters().solve_count, 1);
    // Orderings change internals, never results: the counters and the
    // inertia read the same as the default-ordering baseline above.
    ASSERT_EQ(factor.inertia().state, InertiaEvidence::State::kObserved);
    EXPECT_EQ(factor.inertia().positive, 4);
    EXPECT_EQ(factor.inertia().negative, 0);
    EXPECT_EQ(factor.inertia().zero, 0);
}

TEST(SymmetricFactor, ParallelNestedDissectionOrderingFactorizesAndSolvesCorrectly) {
    SymmetricFactor::Options opts = default_options();
    opts.ordering = SymmetricFactor::Options::Ordering::kParallelNestedDissection;

    const Mat dense = spd4();
    const SpMatRM A = upper_csr(dense);
    const Vec x_exact = (Vec(4) << 1.0, 2.0, 3.0, 4.0).finished();
    const Vec b = dense * x_exact;

    SymmetricFactor factor(opts);
    factor.analyze(A);
    factorize_ok(factor, A);

    Vec x(4);
    factor.solve(b, x);
    expect_vec_near(x, x_exact);

    EXPECT_EQ(factor.counters().analyze_count, 1);
    EXPECT_EQ(factor.counters().factorize_count, 1);
    EXPECT_EQ(factor.counters().solve_count, 1);
    ASSERT_EQ(factor.inertia().state, InertiaEvidence::State::kObserved);
    EXPECT_EQ(factor.inertia().positive, 4);
    EXPECT_EQ(factor.inertia().negative, 0);
    EXPECT_EQ(factor.inertia().zero, 0);
}

TEST(SymmetricFactor, WeightedMatchingFactorizesAndSolvesCorrectly) {
    SymmetricFactor::Options opts = default_options();
    opts.weighted_matching = true;

    const Mat dense = spd4();
    const SpMatRM A = upper_csr(dense);
    const Vec x_exact = (Vec(4) << 1.0, 2.0, 3.0, 4.0).finished();
    const Vec b = dense * x_exact;

    SymmetricFactor factor(opts);
    factor.analyze(A);
    factorize_ok(factor, A);

    Vec x(4);
    factor.solve(b, x);
    expect_vec_near(x, x_exact);

    EXPECT_EQ(factor.counters().analyze_count, 1);
    EXPECT_EQ(factor.counters().factorize_count, 1);
    EXPECT_EQ(factor.counters().solve_count, 1);
    ASSERT_EQ(factor.inertia().state, InertiaEvidence::State::kObserved);
    EXPECT_EQ(factor.inertia().positive, 4);
    EXPECT_EQ(factor.inertia().negative, 0);
    EXPECT_EQ(factor.inertia().zero, 0);
}

// Composition under active matching is
// unexercised at scale, and
// supports_partial_solve()'s design law is conservative-never-fabricated-
// true, so weighted_matching = true must force the predicate false even
// though the factorization itself has usable numerics and no perturbed
// pivots -- an SPD 4x4 would otherwise report true here, exactly like the
// plumbing test above.
TEST(SymmetricFactor, WeightedMatchingForcesSupportsPartialSolveFalse) {
    SymmetricFactor::Options opts = default_options();
    opts.weighted_matching = true;

    const Mat dense = spd4();
    const SpMatRM A = upper_csr(dense);

    SymmetricFactor factor(opts);
    factor.analyze(A);
    factorize_ok(factor, A);

    ASSERT_EQ(factor.inertia().state, InertiaEvidence::State::kObserved);
    EXPECT_EQ(factor.counters().factorize_count, 1);
    EXPECT_FALSE(factor.supports_partial_solve())
        << "weighted_matching must force this predicate false regardless of "
           "perturbed-pivot evidence -- see supports_partial_solve()'s doc comment";
}

// The inverse of the Accelerate construction-time guard in
// test_symmetric_factor_pardiso_only_options.cpp: on the MKL platform
// weighted_matching = true actually configures Pardiso's iparm[12], so the
// same value that throws on Accelerate must NOT throw here (ordering never
// throws on either backend now -- see that file's own updated header
// comment). (Deliberately not duplicated here beyond one representative
// check -- test_symmetric_factor_pardiso_only_options.cpp's
// NonDefaultOrderingDoesNotThrowOnMkl / WeightedMatchingTrueDoesNotThrowOnMkl
// already cover every value; see the guard consolidation noted in the test
// file header.)

// =============================================================================
// Epochs and shared handles
// =============================================================================

TEST(SymmetricFactor, SharedHandleOutlivesItsOriginator) {
    const Mat dense = saddle3();
    const SpMatRM K = upper_csr(dense);
    const Vec x_exact = (Vec(3) << 1.0, 2.0, -3.0).finished();
    const Vec b = dense * x_exact;

    Vec before_share(3);
    Vec through_handle(3);
    std::shared_ptr<const Factorization> handle;
    {
        SymmetricFactor factor(default_options());
        factor.analyze(K);
        factorize_ok(factor, K);
        factor.solve(b, before_share);

        handle = factor.share();
        EXPECT_EQ(handle->pattern_hash(), hven::pattern_hash(K));
        EXPECT_EQ(handle->epoch(), factor.epoch());

        // Sharing does not empty the originator: it keeps solving.
        Vec after_share(3);
        factor.solve(b, after_share);
        expect_vec_identical(after_share, before_share);
    }

    // The originator is gone; the handle still owns the session.
    handle->solve(b, through_handle);
    // Nothing was interleaved between the two solves, so this is not merely
    // close -- it is the same factorization answering the same question.
    expect_vec_identical(through_handle, before_share);

    const InertiaEvidence evidence = handle->inertia();
    EXPECT_EQ(evidence.state, InertiaEvidence::State::kObserved);
    EXPECT_EQ(evidence.positive, 2);
    EXPECT_EQ(evidence.negative, 1);
}

TEST(SymmetricFactor, AdoptingACurrentHandleReusesItsNumerics) {
    const Mat dense = saddle3();
    const SpMatRM K = upper_csr(dense);
    const Vec b = (Vec(3) << 1.0, 2.0, 3.0).finished();

    SymmetricFactor originator(default_options());
    originator.analyze(K);
    factorize_ok(originator, K);
    Vec expected(3);
    originator.solve(b, expected);

    std::shared_ptr<const Factorization> handle = originator.share();
    SymmetricFactor adopter = SymmetricFactor::adopt(handle);

    EXPECT_EQ(adopter.epoch(), originator.epoch());
    EXPECT_EQ(adopter.counters().analyze_count, 0)
        << "adopting performs no analysis, so it counts none";

    Vec adopted_solution(3);
    adopter.solve(b, adopted_solution);
    expect_vec_identical(adopted_solution, expected);

    // The adopted symbolic is reusable: a factorize through the adopter does
    // not analyze anything.
    factorize_ok(adopter, K);
    EXPECT_EQ(adopter.counters().analyze_count, 0);
    EXPECT_EQ(adopter.counters().factorize_count, 1);
    EXPECT_EQ(originator.epoch(), adopter.epoch())
        << "one session, one epoch: co-owners see the same numerics";
}

// The staleness contract: a handle's epoch is fixed at emission while the
// engine's is live, so a refactorization by the originator is detectable
// after the fact -- and adopting the now-stale handle refuses its numerics
// while still reusing its symbolic.
TEST(SymmetricFactor, AdoptingAStaleHandleRefusesNumericsButKeepsTheSymbolic) {
    const Mat dense = saddle3();
    const SpMatRM K = upper_csr(dense);
    const Vec b = (Vec(3) << 1.0, 2.0, 3.0).finished();

    SymmetricFactor originator(default_options());
    originator.analyze(K);
    factorize_ok(originator, K);

    std::shared_ptr<const Factorization> handle = originator.share();
    const std::uint64_t emitted_epoch = handle->epoch();
    EXPECT_EQ(emitted_epoch, 1u);

    Vec at_emission(3);
    handle->solve(b, at_emission);

    // New values on the same pattern.
    const Mat updated = 2.0 * dense;
    factorize_ok(originator, upper_csr(updated, dense));

    EXPECT_EQ(handle->epoch(), emitted_epoch) << "the handle's epoch is fixed at emission";
    EXPECT_EQ(originator.epoch(), emitted_epoch + 1) << "the engine's epoch is live";

    // The handle holds no snapshot it could serve: solving through it now
    // answers with the session's CURRENT numerics, not the ones it was
    // emitted for. That is the documented hazard the epoch exists to make
    // detectable -- and doubling the matrix halves the solution, so the two
    // are plainly different answers rather than the same one twice.
    Vec through_handle_now(3);
    handle->solve(b, through_handle_now);
    Vec originator_now(3);
    originator.solve(b, originator_now);
    expect_vec_identical(through_handle_now, originator_now);
    expect_vec_near(through_handle_now, Vec(at_emission / 2.0));

    SymmetricFactor adopter = SymmetricFactor::adopt(handle);
    Vec x(3);
    EXPECT_THROW(adopter.solve(b, x), std::logic_error);
    EXPECT_THROW(adopter.share(), std::logic_error);
    EXPECT_FALSE(adopter.supports_partial_solve());
    EXPECT_EQ(adopter.inertia().state, InertiaEvidence::State::kUnavailable)
        << "an engine refused the numerics does not report their evidence as its own";

    // The symbolic survived: the first factorize reuses it and clears the
    // refusal.
    factorize_ok(adopter, K);
    EXPECT_EQ(adopter.counters().analyze_count, 0) << "no re-analysis on the adopted symbolic";
    adopter.solve(b, x);

    Vec expected(3);
    originator.solve(b, expected);
    // Both engines drive the same session, so they see the same numerics.
    expect_vec_identical(x, expected);
}

TEST(SymmetricFactor, AdoptingAHandleForAnotherPatternRequiresAFreshAnalysis) {
    const SpMatRM K = upper_csr(saddle3());
    SymmetricFactor originator(default_options());
    originator.analyze(K);
    factorize_ok(originator, K);
    std::shared_ptr<const Factorization> handle = originator.share();

    SymmetricFactor adopter = SymmetricFactor::adopt(handle);

    // A different pattern is a contract violation against the adopted
    // structural key, not a numeric outcome.
    const SpMatRM other = upper_csr(spd4());
    EXPECT_THROW(adopter.factorize(other), std::invalid_argument);
    EXPECT_EQ(adopter.counters().analyze_count, 0);

    // The recovery is an explicit analysis, from which point the handle
    // contributes nothing.
    adopter.analyze(other);
    EXPECT_EQ(adopter.counters().analyze_count, 1);
    factorize_ok(adopter, other);

    // The originator's own session is untouched by the adopter's
    // re-analysis: its factorization still solves.
    Vec b = Vec::Ones(3);
    Vec x(3);
    originator.solve(b, x);
    EXPECT_EQ(originator.counters().analyze_count, 1);

    // Epochs never run backwards across a re-analysis.
    EXPECT_GT(adopter.epoch(), handle->epoch());
}

TEST(SymmetricFactor, AdoptRejectsANullHandle) {
    EXPECT_THROW(SymmetricFactor::adopt(nullptr), std::invalid_argument);
}

// THE FORK THE IDENTITY TRIPLE EXISTS FOR. Re-analyzing an engine starts a
// FRESH backend session while an outstanding handle keeps the old one alive
// and solvable, and the fresh session's epoch sequence CONTINUES the old
// one's rather than restarting it. Both branches can therefore go on
// committing different numerics on the same sparsity pattern and land on the
// same epoch: (pattern_hash, epoch) names both at once, and a consumer keyed
// on that pair would accept whichever it met first. The session id is the
// conjunct that separates them.
//
// This test drives exactly that scenario -- the one the existing epoch tests
// above do not reach, because they each stay on a single branch.
TEST(SymmetricFactor, ReanalysisForksTheSessionAndTheSessionIdSeparatesTheBranches) {
    const Mat dense = saddle3();
    const SpMatRM K = upper_csr(dense);
    const Vec x_exact = (Vec(3) << 1.0, 2.0, 3.0).finished();
    const Vec b = dense * x_exact;

    SymmetricFactor engine(default_options());
    EXPECT_EQ(engine.session_id(), 0u) << "no session exists before analyze()";

    engine.analyze(K);
    factorize_ok(engine, K);

    std::shared_ptr<const Factorization> old_handle = engine.share();
    const std::uint64_t branch_a = old_handle->session_id();
    EXPECT_NE(branch_a, 0u) << "0 is reserved for 'no session'";
    EXPECT_EQ(branch_a, engine.session_id());
    EXPECT_EQ(old_handle->epoch(), 1u);

    // The fork. The engine moves onto a new session; the handle keeps the old
    // one, which is what makes the two branches concurrently live.
    engine.analyze(K);
    const std::uint64_t branch_b = engine.session_id();
    EXPECT_NE(branch_b, branch_a) << "a re-analysis is a new session, not a continuation of one";
    EXPECT_EQ(engine.epoch(), 1u) << "the epoch sequence is seeded from the old session's";

    // Branch B commits its own numerics: same pattern, values scaled by two
    // (a power of two, so the expected solution stays exact).
    factorize_ok(engine, upper_csr(2.0 * dense, dense));

    // Branch A commits different numerics again, through the old handle --
    // whose numerics were still current, so this is a FULL reuse, not a
    // refused one.
    SymmetricFactor adopter = SymmetricFactor::adopt(old_handle);
    EXPECT_EQ(adopter.session_id(), branch_a);
    factorize_ok(adopter, upper_csr(4.0 * dense, dense));
    EXPECT_EQ(adopter.counters().analyze_count, 0) << "the adopted symbolic was reusable";

    // The collision itself, stated as an assertion rather than a comment:
    // one pattern, one epoch, two different sets of numbers.
    std::shared_ptr<const Factorization> from_a = adopter.share();
    std::shared_ptr<const Factorization> from_b = engine.share();
    EXPECT_EQ(from_a->pattern_hash(), from_b->pattern_hash());
    EXPECT_EQ(from_a->epoch(), from_b->epoch());

    Vec x_a(3);
    Vec x_b(3);
    adopter.solve(b, x_a);
    engine.solve(b, x_b);
    expect_vec_near(x_a, Vec(x_exact / 4.0));
    expect_vec_near(x_b, Vec(x_exact / 2.0));

    // ... and the third conjunct is what tells them apart.
    EXPECT_NE(from_a->session_id(), from_b->session_id());
    EXPECT_EQ(from_a->session_id(), branch_a);
    EXPECT_EQ(from_b->session_id(), branch_b);
}
