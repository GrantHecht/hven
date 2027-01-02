// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The engine-side KKT factorization: lifecycle, and the evidence projection
// the inertia machinery reads. The projection is the interesting half -- it is
// where the linear layer's honest, optional evidence becomes the plain
// integers the engine consumes -- so each row of it is checked against a
// system whose inertia is known by hand.

#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/detail/kkt/kkt_factorization.h>
#include <hven/detail/model/nlp_adapter.h>
#include <hven/detail/model/problem_access.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>

#include "linear/support/grid_control_kkt.h"
#include "support/mkl_threading.h"

namespace {

using hven::SpMatRM;
using hven::detail::KktFactorization;

// Upper triangle of a symmetric matrix, in the row-major CSR convention the
// factor requires: a structural diagonal in every row, nothing below it.
SpMatRM kkt_upper_from_triplets(int n, const std::vector<Eigen::Triplet<double>> &entries) {
    SpMatRM m(n, n);
    m.setFromTriplets(entries.begin(), entries.end());
    m.makeCompressed();
    return m;
}

// diag(2, -3): one positive and one negative eigenvalue, so the inertia the
// backend reports is known without solving anything.
std::vector<Eigen::Triplet<double>> indefinite_2x2() { return {{0, 0, 2.0}, {1, 1, -3.0}}; }

KktFactorization::Options mkl_like_options() {
    KktFactorization::Options opts;
    opts.decomposition = hven::linear::Decomposition::kLdlt;
    opts.threads = 1;
    return opts;
}

// What a factorization that gave no inertia leaves. The evidence is the linear layer's: nothing
// observed, invalid counts. The two projected counts are written per backend: zeros on
// Accelerate, the invalid counts on MKL (record_failed_factorization). Neither pair adds up to
// the dimension, which is how the inertia ladder knows a matrix it has to perturb.
void expect_no_inertia(const KktFactorization &kkt) {
    const hven::linear::InertiaEvidence &evidence = kkt.inertia_evidence();
    EXPECT_EQ(evidence.state, hven::linear::InertiaEvidence::State::kUnavailable);
    EXPECT_EQ(evidence.positive, -1);
    EXPECT_EQ(evidence.negative, -1);
    EXPECT_FALSE(evidence.numerically_singular);
#ifdef USE_ACCELERATE_SPARSE
    EXPECT_EQ(kkt.peigs(), 0);
    EXPECT_EQ(kkt.neigs(), 0);
#else
    EXPECT_EQ(kkt.peigs(), -1);
    EXPECT_EQ(kkt.neigs(), -1);
#endif
    EXPECT_NE(kkt.peigs() + kkt.neigs(), kkt.matrix().rows());
}

TEST(KktFactorizationTest, ComputeReportsTheInertiaTheEngineReads) {
    KktFactorization kkt(mkl_like_options());
    kkt.matrix() = kkt_upper_from_triplets(2, indefinite_2x2());

    kkt.compute();

    EXPECT_EQ(kkt.peigs(), 1);
    EXPECT_EQ(kkt.neigs(), 1);
    EXPECT_EQ(kkt.info(), Eigen::Success);
    // The perturbed-pivot projection is an integer whichever backend produced
    // it: a count where one exists, and 0 -- not an absence the engine has no
    // way to read -- where none does.
    EXPECT_GE(kkt.ppivs(), 0);
    // A factor size is always reported, in whichever unit this backend uses.
    EXPECT_GT(kkt.factor_mem(), 0);
}

// The size and the cost estimate are the linear layer's own evidence: whichever of the two
// size fields the sparse solver fills, and an estimate only where one was asked for.
TEST(KktFactorizationTest, FactorSizeAndCostAreWhatTheSolverReports) {
    // Large enough that the cost is some Mflops: it is reported in whole ones.
    const SpMatRM K = hven::test::grid_control_kkt(64);
    for (const bool ask_for_cost : {false, true}) {
#if defined(__APPLE__)
        if (ask_for_cost) {
            std::cout << "note: the cost is not checked, Accelerate has no estimate and refuses\n";
            continue;
        }
#endif
        SCOPED_TRACE(ask_for_cost);
        KktFactorization::Options opts = mkl_like_options();
        opts.collect_factor_mflops = ask_for_cost;
        hven::linear::SymmetricFactor factor(opts);
        factor.analyze(K);
        const hven::linear::FactorizeOutcome outcome = factor.factorize(K);
        ASSERT_EQ(outcome.status, hven::linear::FactorizeOutcome::Status::kOk);
        ASSERT_NE(outcome.factor.factor_nonzeros.has_value(),
                  outcome.factor.factor_size_bytes.has_value());

        KktFactorization kkt(opts);
        kkt.matrix() = K;
        kkt.compute();

        EXPECT_EQ(kkt.factor_mem(), outcome.factor.factor_nonzeros.has_value()
                                        ? *outcome.factor.factor_nonzeros
                                        : *outcome.factor.factor_size_bytes);
        EXPECT_GT(kkt.factor_mem(), 0);
        ASSERT_EQ(outcome.factor.factor_mflops.has_value(), ask_for_cost);
        if (ask_for_cost) {
            ASSERT_GE(*outcome.factor.factor_mflops, 3) << "the premise: there is a cost to report";
            EXPECT_EQ(kkt.factor_flops(), static_cast<int>(*outcome.factor.factor_mflops));
        } else {
            EXPECT_EQ(kkt.factor_flops(), 0);
        }
    }
}

TEST(KktFactorizationTest, RefactorizeReusesTheSymbolicAndTracksNewValues) {
    KktFactorization kkt(mkl_like_options());
    kkt.matrix() = kkt_upper_from_triplets(2, indefinite_2x2());
    kkt.compute();

    // Same pattern, both diagonal entries now positive: the inertia moves and
    // the numeric factorization alone is enough to see it.
    kkt.matrix().coeffRef(1, 1) = 5.0;
    kkt.refactorize();

    EXPECT_EQ(kkt.peigs(), 2);
    EXPECT_EQ(kkt.neigs(), 0);
    EXPECT_EQ(kkt.info(), Eigen::Success);
}

// The engine's own view of the same skip: compute() never re-walks the buffer
// it just analyzed, and a refactorize told the pattern is the analyzed one
// produces the same inertia as one that checks -- while the guard counter is
// the only thing that separates them.
TEST(KktFactorizationTest, AnAssumedPatternSkipsTheGuardAndReportsTheSameInertia) {
    KktFactorization verified(mkl_like_options());
    KktFactorization assumed(mkl_like_options());
    verified.matrix() = kkt_upper_from_triplets(2, indefinite_2x2());
    assumed.matrix() = kkt_upper_from_triplets(2, indefinite_2x2());

    verified.compute();
    assumed.compute();

    // compute() analyzes the buffer and then factorizes it, and the pattern
    // hash the analysis took a statement earlier is the answer the guard would
    // recompute -- so neither engine walks the buffer twice.
    EXPECT_EQ(verified.counters().pattern_verify_count, 0);
    EXPECT_EQ(assumed.counters().pattern_verify_count, 0);

    verified.matrix().coeffRef(1, 1) = 5.0;
    assumed.matrix().coeffRef(1, 1) = 5.0;

    verified.refactorize();
    assumed.refactorize(KktFactorization::PatternCheck::kAssumeAnalyzed);

    EXPECT_EQ(verified.counters().pattern_verify_count, 1);
    EXPECT_EQ(assumed.counters().pattern_verify_count, 0);

    EXPECT_EQ(assumed.peigs(), verified.peigs());
    EXPECT_EQ(assumed.neigs(), verified.neigs());
    EXPECT_EQ(assumed.info(), verified.info());
    EXPECT_EQ(assumed.counters().factorize_count, verified.counters().factorize_count);
}

TEST(KktFactorizationTest, SolveReturnsTheNewtonDirectionForTheAssembledSystem) {
    KktFactorization kkt(mkl_like_options());
    kkt.matrix() = kkt_upper_from_triplets(2, indefinite_2x2());
    kkt.compute();

    Eigen::VectorXd rhs(2);
    rhs << 4.0, 9.0;
    Eigen::VectorXd x(2);
    kkt.solve(rhs, x);

    EXPECT_NEAR(x[0], 2.0, 1e-12);
    EXPECT_NEAR(x[1], -3.0, 1e-12);
}

TEST(KktFactorizationTest, RefactorizeBeforeAnySymbolicAnalysisThrows) {
    KktFactorization kkt(mkl_like_options());
    kkt.matrix() = kkt_upper_from_triplets(2, indefinite_2x2());

    EXPECT_THROW(kkt.refactorize(), std::logic_error);
}

TEST(KktFactorizationTest, RefactorizeAgainstADifferentPatternThrows) {
    KktFactorization kkt(mkl_like_options());
    kkt.matrix() = kkt_upper_from_triplets(2, indefinite_2x2());
    kkt.compute();

    // A pattern change is what compute() exists for; reaching it through
    // refactorize() would factorize a structure the symbolic never saw.
    kkt.matrix() = kkt_upper_from_triplets(2, {{0, 0, 2.0}, {0, 1, 1.0}, {1, 1, -3.0}});
    EXPECT_THROW(kkt.refactorize(), std::invalid_argument);

    // compute() is the recovery, and it leaves the object usable again.
    EXPECT_NO_THROW(kkt.compute());
    EXPECT_EQ(kkt.info(), Eigen::Success);
}

TEST(KktFactorizationTest, ReleaseDropsTheBufferAndTheFactorization) {
    KktFactorization kkt(mkl_like_options());
    kkt.matrix() = kkt_upper_from_triplets(2, indefinite_2x2());
    kkt.compute();

    kkt.release();

    EXPECT_EQ(kkt.matrix().rows(), 0);
    EXPECT_EQ(kkt.matrix().cols(), 0);
    Eigen::VectorXd rhs = Eigen::VectorXd::Zero(2);
    Eigen::VectorXd x(2);
    EXPECT_THROW(kkt.solve(rhs, x), std::logic_error);
}

TEST(KktFactorizationTest, ReconfigureRebuildsTheFactorAndDropsTheAnalysis) {
    KktFactorization kkt(mkl_like_options());
    kkt.matrix() = kkt_upper_from_triplets(2, indefinite_2x2());
    kkt.compute();

    KktFactorization::Options opts = mkl_like_options();
    opts.pivot_perturbation_exponent = 10;
    kkt.reconfigure(opts);

    // The options are baked into the session the symbolic lives in, so the new
    // configuration starts without one.
    EXPECT_THROW(kkt.refactorize(), std::logic_error);
    EXPECT_NO_THROW(kkt.compute());
    EXPECT_EQ(kkt.peigs(), 1);
    EXPECT_EQ(kkt.neigs(), 1);
}

// A rejected option set leaves the factor that was there, and record() reads that factor by the
// options it was built with: a cost the rejected set asked for is not expected of it.
TEST(KktFactorizationTest, ARejectedReconfigureLeavesTheFactorAndItsOptions) {
    KktFactorization kkt(mkl_like_options());
    kkt.matrix() = kkt_upper_from_triplets(2, indefinite_2x2());
    kkt.compute();

    KktFactorization::Options rejected = mkl_like_options();
    rejected.collect_factor_mflops = true;
    rejected.threads = -1;
    EXPECT_THROW(kkt.reconfigure(rejected), std::invalid_argument);

    EXPECT_NE(kkt.num_threads(), -1);
    EXPECT_NO_THROW(kkt.compute());
    EXPECT_EQ(kkt.info(), Eigen::Success);
    EXPECT_EQ(kkt.factor_flops(), 0);
}

// The solver sets its thread count at every solve entry. The same count again
// costs a store and nothing else: refactorize() throws when there is no analysis
// to factorize into, so one that succeeds ran on an analysis that survived.
TEST(KktFactorizationTest, SettingTheSameThreadCountKeepsTheAnalysis) {
    KktFactorization kkt(mkl_like_options());
    kkt.matrix() = kkt_upper_from_triplets(2, indefinite_2x2());
    kkt.compute();

    const auto analyses = kkt.counters().analyze_count;
    kkt.set_num_threads(kkt.num_threads());
    EXPECT_NO_THROW(kkt.refactorize());
    EXPECT_EQ(kkt.counters().analyze_count - analyses, 0);
    EXPECT_EQ(kkt.peigs(), 1);
}

TEST(KktFactorizationTest, ChangingTheThreadCountNeedsNoComputeByTheCaller) {
    KktFactorization kkt(mkl_like_options());
    kkt.matrix() = kkt_upper_from_triplets(2, indefinite_2x2());
    kkt.compute();

    const auto analyses = kkt.counters().analyze_count;
    kkt.set_num_threads(2);
    EXPECT_EQ(kkt.num_threads(), 2);
    // On MKL refactorize() takes the analysis this count needs by itself.
    EXPECT_NO_THROW(kkt.refactorize());
#ifdef USE_ACCELERATE_SPARSE
    EXPECT_EQ(kkt.counters().analyze_count - analyses, 0);
#else
    // Sequential MKL runs both counts on one thread.
    EXPECT_EQ(kkt.counters().analyze_count - analyses, HVEN_TEST_MKL_SEQUENTIAL ? 0 : 1);
#endif
    EXPECT_EQ(kkt.peigs(), 1);
    EXPECT_EQ(kkt.neigs(), 1);
}

// ---------------------------------------------------------------------------
// The unprojected inertia evidence.
//
// The three cached ints above are a deliberately LOSSY projection of what the
// linear layer reports -- faithful to the shapes the engine had before the
// linear layer existed, which is the point. inertia_evidence() hands back the
// evidence itself, for a consumer that has to tell an observed inertia from an
// unobserved one and a counted zero from an absent count. Every pin below is
// stated against the SAME factorization the cached ints describe, so the two
// cannot silently drift apart.
// ---------------------------------------------------------------------------

TEST(KktFactorizationTest, InertiaEvidenceIsUnavailableBeforeAnyFactorization) {
    KktFactorization kkt(mkl_like_options());
    kkt.matrix() = kkt_upper_from_triplets(2, indefinite_2x2());

    // Not a zeroed evidence block that would read as an OBSERVED empty
    // inertia: nothing has been observed, and the accessor says so.
    const hven::linear::InertiaEvidence &ev = kkt.inertia_evidence();
    EXPECT_EQ(ev.state, hven::linear::InertiaEvidence::State::kUnavailable);
    EXPECT_LT(ev.positive, 0);
    EXPECT_LT(ev.negative, 0);
    EXPECT_LT(ev.zero, 0);
    EXPECT_FALSE(ev.perturbed_pivots.has_value());
}

TEST(KktFactorizationTest, InertiaEvidenceAgreesWithTheCachedIntsAfterASuccessfulFactorization) {
    KktFactorization kkt(mkl_like_options());
    kkt.matrix() = kkt_upper_from_triplets(2, indefinite_2x2());
    kkt.compute();

    const hven::linear::InertiaEvidence &ev = kkt.inertia_evidence();
    ASSERT_EQ(ev.state, hven::linear::InertiaEvidence::State::kObserved);
    EXPECT_EQ(ev.positive, kkt.peigs());
    EXPECT_EQ(ev.negative, kkt.neigs());
    // The three counts partition the dimension, whichever backend produced
    // them -- derived on one, reported natively on the other.
    EXPECT_EQ(ev.positive + ev.negative + ev.zero, kkt.matrix().rows());

#if defined(USE_ACCELERATE_SPARSE)
    // Accelerate reports all three counts natively and keeps no
    // perturbed-pivot counter at all.
    EXPECT_FALSE(ev.zero_is_derived);
    EXPECT_FALSE(ev.perturbed_pivots.has_value());
#else
    // MKL Pardiso reports the positive and negative counts and nothing else,
    // so the zero class is inferred rather than measured -- and it does count
    // perturbed pivots, so the count is present and is exactly what ppivs()
    // projects.
    EXPECT_TRUE(ev.zero_is_derived);
    ASSERT_TRUE(ev.perturbed_pivots.has_value());
    EXPECT_EQ(*ev.perturbed_pivots, kkt.ppivs());
#endif
}

// Non-vacuity for the pin above: the evidence TRACKS the last factorization
// rather than being written once. Same object, same pattern, an inertia moved
// by a value change -- both the projection and the evidence move with it.
TEST(KktFactorizationTest, InertiaEvidenceFollowsTheLastFactorization) {
    KktFactorization kkt(mkl_like_options());
    kkt.matrix() = kkt_upper_from_triplets(2, indefinite_2x2());
    kkt.compute();
    ASSERT_EQ(kkt.inertia_evidence().positive, 1);
    ASSERT_EQ(kkt.inertia_evidence().negative, 1);

    kkt.matrix().coeffRef(1, 1) = 5.0;
    kkt.refactorize();

    EXPECT_EQ(kkt.inertia_evidence().positive, 2);
    EXPECT_EQ(kkt.inertia_evidence().negative, 0);
    EXPECT_EQ(kkt.inertia_evidence().positive, kkt.peigs());
    EXPECT_EQ(kkt.inertia_evidence().negative, kkt.neigs());
}

// A matrix with a NaN or an infinite entry is refused as numbers, not as a
// failed analysis: the engine keeps its analysis and asks again with other values.
TEST(KktFactorizationTest, ANonFiniteMatrixIsANumericalIssueOnEitherArm) {
    for (const auto policy :
         {hven::linear::DensePolicy::kNever, hven::linear::DensePolicy::kAlways}) {
        for (const double bad :
             {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()}) {
            KktFactorization::Options options = mkl_like_options();
            options.dense_policy = policy;
            KktFactorization kkt(options);
            kkt.matrix() = kkt_upper_from_triplets(2, indefinite_2x2());
            const SpMatRM good = kkt.matrix();
            kkt.matrix().coeffRef(1, 1) = bad;

            kkt.compute();
            EXPECT_EQ(kkt.info(), Eigen::NumericalIssue);
            expect_no_inertia(kkt);

            // The first finite matrix after it, on the engine's ordinary path.
            kkt.matrix() = good;
            kkt.refactorize();
            EXPECT_EQ(kkt.info(), Eigen::Success);
            EXPECT_EQ(kkt.peigs(), 1);
            EXPECT_EQ(kkt.neigs(), 1);

            kkt.matrix().coeffRef(0, 0) = bad;
            kkt.refactorize();
            EXPECT_EQ(kkt.info(), Eigen::NumericalIssue);
            expect_no_inertia(kkt);
        }
    }
}

TEST(KktFactorizationTest, ReleaseAndReconfigureClearTheInertiaEvidence) {
    KktFactorization kkt(mkl_like_options());
    kkt.matrix() = kkt_upper_from_triplets(2, indefinite_2x2());
    kkt.compute();
    ASSERT_EQ(kkt.inertia_evidence().state, hven::linear::InertiaEvidence::State::kObserved);

    kkt.release();
    EXPECT_EQ(kkt.inertia_evidence().state, hven::linear::InertiaEvidence::State::kUnavailable);

    kkt.matrix() = kkt_upper_from_triplets(2, indefinite_2x2());
    kkt.compute();
    ASSERT_EQ(kkt.inertia_evidence().state, hven::linear::InertiaEvidence::State::kObserved);

    kkt.reconfigure(mkl_like_options());
    EXPECT_EQ(kkt.inertia_evidence().state, hven::linear::InertiaEvidence::State::kUnavailable);
}

// ---------------------------------------------------------------------------
// Settings the sparse linear surface cannot carry.
//
// Each of these had a real effect through the backend interface the engine
// used to own, and has no route through the surface that replaced it. The
// contract is that they are REJECTED where they are read, not accepted and
// quietly ignored -- a setting that silently stops working is worse than one
// that fails loudly, because the caller goes on believing it holds.
// ---------------------------------------------------------------------------

// A one-variable unconstrained problem, only ever transcribed -- these tests
// reject at configuration time and never reach a solve.
struct KktConfigRejectProblem : hven::Nlp {
    hven::NlpDimensions dimensions() const override {
        return {num_vars(), num_cons(), num_jac_nonzeros(), num_hess_nonzeros()};
    }

    int num_vars() const { return 1; }
    int num_cons() const { return 0; }
    int num_jac_nonzeros() const { return 0; }
    int num_hess_nonzeros() const { return 1; }

    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef, hven::VecRef) const override {
        xl << -std::numeric_limits<double>::infinity();
        xu << std::numeric_limits<double>::infinity();
    }
    double eval_f(hven::ConstVecRef x) const override {
        double f = 0.0;
        f = x[0] * x[0];
        return f;
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override { g[0] = 2.0 * x[0]; }
    void eval_g(hven::ConstVecRef, hven::VecRef) const override {}
    void jacobian_structure(hven::IndexVecRef, hven::IndexVecRef) const override {}
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef) const override {}
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v[0] = obj_factor * 2.0;
    }
    std::string name() const override { return "KktConfigRejectProblem"; }
};

// A thread count changed AFTER transcription must still reach the backend at
// the next solve, whose entry refreshes it. With MKL a sparse factorization on
// another count takes a new analysis first.
TEST(KktFactorizationTest, AThreadCountChangedAfterTranscriptionStillSolves) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<KktConfigRejectProblem>());
    hven::IpmSolver solver;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    Eigen::VectorXd x0(1);
    x0 << 3.0;

    ASSERT_EQ(solver.solve(hven::detail::problem_ref(*program), x0).status,
              hven::SolveStatus::kOptimal);

    {
        auto o = solver.options();
        o.common.threads = solver.options().common.threads + 1;
        solver.set_options(std::move(o));
    }
    EXPECT_EQ(solver.solve(hven::detail::problem_ref(*program), x0).status,
              hven::SolveStatus::kOptimal);
}

#if defined(USE_ACCELERATE_SPARSE)

// Iterative refinement: the surface stores the cap on this backend and
// performs no refinement, where the engine's previous interface ran its own
// loop. A nonzero cap would be inert.
TEST(KktFactorizationTest, AccelerateRejectsANonzeroRefinementCap) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<KktConfigRejectProblem>());
    hven::IpmSolver solver;
    {
        auto o = solver.options();
        o.linear.max_refinement_steps = 2;
        solver.set_options(std::move(o));
    }
    // set_qp_params() runs from the SOLVE that transcribes, not
    // from an attach step, so the refusal surfaces there. The problem has one
    // free variable, so the guess is a 1-vector.
    EXPECT_THROW(solver.solve(hven::detail::problem_ref(*program), Eigen::VectorXd::Zero(1)),
                 std::invalid_argument);
}

#else

// Only the backend's own documented pivoting-strategy codes are expressible;
// the undocumented ones this enum also carries are not passed through as raw
// integers.
TEST(KktFactorizationTest, MklRejectsAnUndocumentedPivotingStrategyCode) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<KktConfigRejectProblem>());
    hven::IpmSolver solver;
    // Refused at validate(), by name, before any solve.
    auto o = solver.options();
    o.linear.pivot_strategy = static_cast<hven::IpmPivotStrategy>(13);
    EXPECT_THROW(solver.set_options(std::move(o)), std::invalid_argument);
    (void)program;
}

#endif

} // namespace
