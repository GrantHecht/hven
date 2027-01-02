// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// Identity and sharing: share(), adopt(), epochs, session ids and stale handles. Asks nothing
// of one sparse solver, so it is built on every platform; test_symmetric_factor.cpp holds what
// needs MKL Pardiso.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <vector>

#include <gtest/gtest.h>

#include <hven/core/pattern_hash.h>
#include <hven/core/types.h>
#include <hven/linear/symmetric_factor.h>

namespace {

using hven::Index;
using hven::Mat;
using hven::SpMatRM;
using hven::Vec;
using hven::linear::Factorization;
using hven::linear::FactorizeOutcome;
using hven::linear::InertiaEvidence;
using hven::linear::SymmetricFactor;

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
    EXPECT_EQ(adopter.session_id(), originator.session_id());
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

    // The factors are shared, not copied: what the adopter factorizes next is what the
    // originator and the handle solve with. Twice the matrix, half the solution.
    factorize_ok(adopter, upper_csr(2.0 * dense, dense));
    Vec halved(3);
    originator.solve(b, halved);
    expect_vec_near(halved, Vec(expected / 2.0));
    handle->solve(b, halved);
    expect_vec_near(halved, Vec(expected / 2.0));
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
