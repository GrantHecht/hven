// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// Fault-injection coverage for backend paths no real fixture can provoke --
// see docs/testing.md for the seam design and why it is shaped this way.
// This file is compiled ONLY into the standalone hven_linear_seam_tests
// executable (tests/linear/CMakeLists.txt), never into hven_linear_tests: it is the one
// place hven/detail/linear/fault_injection.h's injectors are exercised.
//
// Both halves below are guarded by the standard __APPLE__ predefined macro
// so this single source file compiles cleanly into whichever platform's
// standalone target tests/CMakeLists.txt builds -- exactly one half is ever
// active in a given build, mirroring the production backend split.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/core/errors.h>
#include <hven/core/types.h>
#include <hven/detail/linear/fault_injection.h>
#include <hven/detail/linear/non_finite_values.h>
#include <hven/linear/symmetric_factor.h>

// MKL-only: needed for the ordering/weighted_matching don't-write-by-default
// coverage below, which compares against a fresh, independent pardisoinit()
// call (see PardisoinitReference). Not needed by anything Apple-gated in
// this file, so scoped the same way the rest of the MKL half is.
#if !defined(__APPLE__)
#include <hven/detail/linear/pardiso_session.h>
// The call-scoped thread count's own class, constructed DIRECTLY by the
// restore-on-unwind test below. It is an ordinary Apache-2.0 header
// and needs no seam; it is included here rather than in a file of its own so
// the measurement sits beside the two ThreadScope tests it completes.
#include <hven/detail/linear/thread_scope.h>
// MKL's own thread state: the only way to read what a call-scoped thread count
// left behind. Same platform scope as the rest of the MKL half.
#include <mkl_service.h>

#include "linear/support/grid_control_kkt.h"
#include "support/mkl_threading.h"

#if !HVEN_TEST_MKL_SEQUENTIAL
// Of MKL's OpenMP runtime. Declared here because the compiler's omp.h need not be installed.
extern "C" {
int omp_get_active_level(void);
int omp_get_dynamic(void);
int omp_get_max_active_levels(void);
int omp_get_thread_num(void);
void omp_set_dynamic(int);
void omp_set_max_active_levels(int);
}
#endif
#endif

namespace {

using hven::Index;
using hven::Mat;
using hven::SpMatRM;
using hven::Vec;
using hven::linear::Factorization;
using hven::linear::FactorizeOutcome;
using hven::linear::InertiaEvidence;
using hven::linear::SymmetricFactor;

SpMatRM upper_csr(const Mat &values) {
    const Index n = values.rows();
    std::vector<Eigen::Triplet<double>> triplets;
    for (Index i = 0; i < n; ++i) {
        for (Index j = i; j < n; ++j) {
            if (i == j || values(i, j) != 0.0) {
                triplets.emplace_back(static_cast<int>(i), static_cast<int>(j), values(i, j));
            }
        }
    }
    SpMatRM A(n, n);
    A.setFromTriplets(triplets.begin(), triplets.end());
    A.makeCompressed();
    return A;
}

// 3x3 SPD tridiagonal -- an ordinary, healthy fixture. The point of every
// test below is that the INJECTED fault is what makes the backend look like
// it failed; the matrix itself is deliberately unremarkable.
Mat spd3() {
    Mat A(3, 3);
    A << 2, -1, 0, /**/ -1, 2, -1, /**/ 0, -1, 2;
    return A;
}

// See hven/detail/linear/fault_injection.h for the exact scope this is
// faithful within: valid ONLY on a session that has never previously
// factorized successfully. Shared by both platform halves below --
// FactorizeFaultInjector itself is a both-backends injector.
class FactorizeFaultGuard {
  public:
    explicit FactorizeFaultGuard(int code) {
        hven::linear::detail::testing::FactorizeFaultInjector::injected_backend_code = code;
        hven::linear::detail::testing::FactorizeFaultInjector::active = true;
    }
    ~FactorizeFaultGuard() {
        hven::linear::detail::testing::FactorizeFaultInjector::active = false;
    }

    FactorizeFaultGuard(const FactorizeFaultGuard &) = delete;
    FactorizeFaultGuard &operator=(const FactorizeFaultGuard &) = delete;
};

// Every symbolic analysis fails while it lives.
class AnalyzeFaultGuard {
  public:
    AnalyzeFaultGuard() { hven::linear::detail::testing::AnalyzeFaultInjector::active = true; }
    ~AnalyzeFaultGuard() { hven::linear::detail::testing::AnalyzeFaultInjector::active = false; }

    AnalyzeFaultGuard(const AnalyzeFaultGuard &) = delete;
    AnalyzeFaultGuard &operator=(const AnalyzeFaultGuard &) = delete;
};

// =============================================================================
// The failed-factorize evidence pin (ORDERED, gate-blocking --
// docs/notes/retarget-design-sqp.md §7.2): `inertia()` reports non-kObserved after
// a FAILED factorize. The §7.2 reuse gate's usable-numerics conjunct
// (`inertia().state == kObserved`) rests on exactly this contract clause;
// symmetric_factor.h states the not-factorized and stale-adopt cases
// explicitly, and this test is the failed-factorize case's dedicated pin --
// the conjunct may not ship before it exists. No real fixture makes MKL
// refuse a symmetric indefinite factorization (static pivot perturbation
// gets through everything tried), so the pin lives here, on the existing
// FactorizeFaultInjector seam, exactly as §7.2 sanctions -- within that
// injector's faithful scope (a session that has never factorized
// successfully; the deeper succeeded-then-fails scenario stays
// inspection-only, see docs/testing.md). One backend-neutral pin body,
// compiled per-platform like everything else in this file.
// =============================================================================
TEST(FailedFactorizeEvidencePin, InertiaReportsNonObservedAfterAFailedFactorize) {
    SymmetricFactor factor{SymmetricFactor::Options{}};
    const SpMatRM A = upper_csr(spd3());
    factor.analyze(A);

    {
        FactorizeFaultGuard guard(/*code=*/-4);
        const FactorizeOutcome outcome = factor.factorize(A);
        ASSERT_EQ(outcome.status, FactorizeOutcome::Status::kBackendError);
    }

    // The pin itself: after a FAILED factorize, the evidence is
    // non-kObserved -- which is precisely the state the §7.2 reuse gate's
    // usable-numerics conjunct treats as "detach and rebuild".
    EXPECT_NE(factor.inertia().state, InertiaEvidence::State::kObserved)
        << "a failed factorize invalidates the current numerics, so inertia() must not report "
           "kObserved -- the reuse gate's usable-numerics conjunct rests on this";
    EXPECT_EQ(factor.inertia().state, InertiaEvidence::State::kUnavailable)
        << "specifically kUnavailable: there is no factorization to describe, and describing the "
           "previous one would be a fabrication";

    // And the conjunct flips back exactly when a factorization succeeds --
    // the discriminating half that keeps the pin above from passing for a
    // reason unrelated to the failure.
    const FactorizeOutcome ok = factor.factorize(A); // injector disengaged
    ASSERT_EQ(ok.status, FactorizeOutcome::Status::kOk);
    EXPECT_EQ(factor.inertia().state, InertiaEvidence::State::kObserved);
}

// A FAILED SOLVE IS A BackendError (core/errors.h), on every entry. A session reports it as a raw
// std::runtime_error; SolveThrowInjector raises that in the session's place, and the adapter has to
// translate it with the text unchanged. The vector and the matrix right-hand side go through a
// solve body of their own, so each has a test of its own; the shared handle uses the same bodies.
using SolveThrow = hven::linear::detail::testing::SolveThrowInjector;

struct SolveThrowGuard {
    SolveThrowGuard() {
        SolveThrow::reset();
        SolveThrow::active = true;
    }
    ~SolveThrowGuard() { SolveThrow::reset(); }

    SolveThrowGuard(const SolveThrowGuard &) = delete;
    SolveThrowGuard &operator=(const SolveThrowGuard &) = delete;
};

template <class Rhs, class Solver> void expect_backend_error_from(const Solver &solver, Rhs b) {
    Rhs x = b;
    {
        const SolveThrowGuard guard;
        try {
            solver.solve(b, x);
            ADD_FAILURE() << "the injected failure did not leave solve()";
        } catch (const hven::BackendError &e) {
            EXPECT_EQ(std::string(e.what()), SolveThrow::kText);
        } catch (const std::exception &e) {
            ADD_FAILURE() << "not a BackendError: " << e.what();
        }
        EXPECT_EQ(SolveThrow::thrown, 1);
    }
    // The factorization is still there and solves.
    solver.solve(b, x);
    EXPECT_TRUE((Mat(spd3()) * x - b).cwiseAbs().maxCoeff() < 1e-12);
}

struct SolveFailure : ::testing::TestWithParam<hven::linear::DensePolicy> {
    SymmetricFactor factor{[] {
        SymmetricFactor::Options o;
        o.dense_policy = GetParam();
        return o;
    }()};
    void SetUp() override {
        const SpMatRM A = upper_csr(spd3());
        factor.analyze(A);
        ASSERT_EQ(factor.factorize(A).status, FactorizeOutcome::Status::kOk);
    }
};

TEST_P(SolveFailure, OfAVectorIsABackendError) {
    expect_backend_error_from<Vec>(factor, Vec::Ones(3));
    EXPECT_EQ(factor.counters().solve_count, 1) << "the failed solve is not counted";
}

TEST_P(SolveFailure, OfAMatrixIsABackendError) {
    expect_backend_error_from<Mat>(factor, Mat::Identity(3, 2));
    EXPECT_EQ(factor.counters().solve_count, 1) << "the failed solve is not counted";
}

INSTANTIATE_TEST_SUITE_P(BothArms, SolveFailure,
                         ::testing::Values(hven::linear::DensePolicy::kNever,
                                           hven::linear::DensePolicy::kAlways),
                         [](const auto &arm) {
                             return arm.param == hven::linear::DensePolicy::kNever ? "Sparse"
                                                                                   : "Dense";
                         });

TEST(SolveFailureOfASharedHandle, IsABackendError) {
    SymmetricFactor::Options o;
    o.dense_policy = hven::linear::DensePolicy::kNever;
    SymmetricFactor factor{o};
    const SpMatRM A = upper_csr(spd3());
    factor.analyze(A);
    ASSERT_EQ(factor.factorize(A).status, FactorizeOutcome::Status::kOk);
    const auto handle = factor.share();
    expect_backend_error_from<Vec>(*handle, Vec::Ones(3));
    expect_backend_error_from<Mat>(*handle, Mat::Identity(3, 2));
}

// The analysis that a non-finite matrix leaves owed is made on a session of its own, which the
// engine takes only once it is analyzed: after a failure the engine has the session it had, the
// analysis is still owed, and the next call makes it.
TEST(OwedAnalysisFault, AFailureLeavesTheSessionAndTheAnalysisOwed) {
    using hven::linear::detail::testing::AnalyzeFaultInjector;
    SymmetricFactor::Options o;
    o.dense_policy = hven::linear::DensePolicy::kNever;
    SymmetricFactor factor{o};
    const SpMatRM A = upper_csr(spd3());
    SpMatRM bad = A;
    bad.valuePtr()[0] = std::numeric_limits<double>::infinity();
    factor.analyze(bad);
    const std::uint64_t session = factor.session_id();
    AnalyzeFaultInjector::active = true;
    EXPECT_THROW((void)factor.factorize(A), hven::linear::detail::OwedAnalysisFailure);
    AnalyzeFaultInjector::active = false;
    EXPECT_EQ(factor.session_id(), session);
    EXPECT_EQ(factor.counters().analyze_count, 0);
    EXPECT_EQ(factor.counters().factorize_count, 0);
    ASSERT_EQ(factor.factorize(A).status, FactorizeOutcome::Status::kOk);
    EXPECT_NE(factor.session_id(), session);
    EXPECT_EQ(factor.counters().analyze_count, 1);
    EXPECT_EQ(factor.epoch(), 1u);
}

// The dense arm's fallback: a dense-selected engine whose dense attempt finds
// the matrix exactly singular hands it to a fresh platform session; that session's backend
// failure, injected through the same FactorizeFaultInjector on its first factorization (the
// injector's faithful scope), surfaces as kBackendError with arm == kSparse. The dense attempt
// itself is real: the injector is read on the fallback path only.
TEST(DenseArmFallbackFault, AFallbackBackendFailureSurfacesAsTheSparseArmsError) {
    SymmetricFactor::Options o;
    o.dense_policy = hven::linear::DensePolicy::kAlways;
    SymmetricFactor factor{o};
    Mat singular = Mat::Zero(3, 3);
    singular(0, 0) = 1.0;
    singular(0, 1) = singular(1, 0) = 1.0;
    singular(1, 1) = 1.0; // rows 0 and 1 equal, row 2 zero: exactly singular
    const SpMatRM A = upper_csr(singular);
    factor.analyze(A);
    {
        FactorizeFaultGuard guard(/*code=*/-4);
        const FactorizeOutcome outcome = factor.factorize(A);
        EXPECT_EQ(outcome.status, FactorizeOutcome::Status::kBackendError);
        EXPECT_EQ(outcome.backend_code, -4);
        EXPECT_EQ(outcome.arm, hven::linear::FactorArm::kSparse);
        EXPECT_EQ(outcome.inertia.state, InertiaEvidence::State::kUnavailable);
    }
    EXPECT_EQ(factor.counters().dense_fallback_count, 1);
    EXPECT_EQ(factor.counters().dense_factorize_count, 0);
    EXPECT_EQ(factor.inertia().state, InertiaEvidence::State::kUnavailable);
    Vec x(3);
    EXPECT_THROW(factor.solve(Vec::Ones(3), x), std::logic_error);

    // A dense-acceptable matrix on the same pattern is taken by the dense arm again.
    Mat good = singular;
    good(2, 2) = -1.0;
    good(1, 1) = 3.0;
    const FactorizeOutcome ok = factor.factorize(upper_csr(good));
    EXPECT_EQ(ok.status, FactorizeOutcome::Status::kOk);
    EXPECT_EQ(ok.arm, hven::linear::FactorArm::kDense);
}

// The dense arm's fallback fork whose symbolic phase fails reported as
// kBackendError with arm kSparse and backend_code kDenseFallbackAnalyzeFailed, counted as a
// fallback, never thrown. AnalyzeFaultInjector raises in place of the fork's phase 11 before the
// fork is committed, the same faithful scope as on the public analyze().
TEST(DenseArmFallbackFault, AFallbackForkWhoseAnalyzeFailsIsReportedNotThrown) {
    SymmetricFactor::Options o;
    o.dense_policy = hven::linear::DensePolicy::kAlways;
    SymmetricFactor factor{o};
    Mat singular = Mat::Zero(3, 3);
    singular(0, 0) = 1.0;
    singular(0, 1) = singular(1, 0) = 1.0;
    singular(1, 1) = 1.0; // rows 0 and 1 equal, row 2 zero: exactly singular
    const SpMatRM A = upper_csr(singular);
    factor.analyze(A); // the dense arm's analyze() reads no injector
    {
        hven::linear::detail::testing::AnalyzeFaultInjector::active = true;
        FactorizeOutcome outcome;
        EXPECT_NO_THROW(outcome = factor.factorize(A));
        hven::linear::detail::testing::AnalyzeFaultInjector::active = false;
        EXPECT_EQ(outcome.status, FactorizeOutcome::Status::kBackendError);
        EXPECT_EQ(outcome.backend_code, hven::linear::kDenseFallbackAnalyzeFailed);
        EXPECT_EQ(outcome.arm, hven::linear::FactorArm::kSparse);
        EXPECT_EQ(outcome.inertia.state, InertiaEvidence::State::kUnavailable);
    }
    EXPECT_EQ(factor.counters().analyze_count, 1);
    EXPECT_EQ(factor.counters().factorize_count, 1);
    EXPECT_EQ(factor.counters().dense_fallback_count, 1);
    EXPECT_EQ(factor.counters().dense_factorize_count, 0);
    EXPECT_EQ(factor.epoch(), 0U);
    EXPECT_EQ(factor.inertia().state, InertiaEvidence::State::kUnavailable);
    Vec x(3);
    EXPECT_THROW(factor.solve(Vec::Ones(3), x), std::logic_error);

    // Disarmed, the same call forks and the platform session takes it.
    const FactorizeOutcome again = factor.factorize(A);
    EXPECT_EQ(again.arm, hven::linear::FactorArm::kSparse);
    EXPECT_EQ(factor.counters().dense_fallback_count, 2);
    EXPECT_EQ(factor.counters().factorize_count, 2);
    if (again.status == FactorizeOutcome::Status::kOk) {
        EXPECT_EQ(factor.epoch(), 1U);
    }
}

// A retake whose platform fork fails, after a flagged dense factorization under kReport kept its
// numerics: the dense numerics are dropped, so nothing is solvable after the failed call and no
// inertia is read off the flagged factor. AnalyzeFaultInjector fails the fork's phase 11, its
// faithful scope.
TEST(DenseArmFallbackFault, AFailedRetakeAfterAFlaggedFactorLeavesNothingSolvable) {
    SymmetricFactor::Options o;
    o.dense_policy = hven::linear::DensePolicy::kAlways;
    o.dense_singular_policy = hven::linear::DenseSingularPolicy::kReport;
    SymmetricFactor factor{o};
    Mat m(2, 2);
    m << 1.0, std::ldexp(1.0, 20), std::ldexp(1.0, 20), std::ldexp(1.0, 40) + std::ldexp(1.0, -12);
    const SpMatRM A = upper_csr(m);
    factor.analyze(A);
    const FactorizeOutcome flagged = factor.factorize(A);
    ASSERT_EQ(flagged.status, FactorizeOutcome::Status::kOk);
    ASSERT_TRUE(flagged.inertia.numerically_singular);
    Vec x(2);
    factor.solve(Vec::Ones(2), x); // the flagged numerics, kept
    {
        hven::linear::detail::testing::AnalyzeFaultInjector::active = true;
        FactorizeOutcome retake;
        EXPECT_NO_THROW(
            retake = factor.retake_on_platform(A, SymmetricFactor::PatternCheck::kAssumeAnalyzed));
        hven::linear::detail::testing::AnalyzeFaultInjector::active = false;
        EXPECT_EQ(retake.status, FactorizeOutcome::Status::kBackendError);
        EXPECT_EQ(retake.backend_code, hven::linear::kDenseFallbackAnalyzeFailed);
    }
    EXPECT_EQ(factor.counters().dense_retake_count, 1);
    EXPECT_THROW(factor.solve(Vec::Ones(2), x), std::logic_error);
    EXPECT_NE(factor.inertia().state, InertiaEvidence::State::kObserved);
}

#if !defined(__APPLE__)

// MKL_DYNAMIC off and the caller's own thread-local count as given, for one test.
class CallersThreads {
  public:
    explicit CallersThreads(int count)
        : dynamic_(mkl_get_dynamic()), count_(mkl_set_num_threads_local(count)) {
        mkl_set_dynamic(0);
    }
    ~CallersThreads() {
        mkl_set_num_threads_local(count_);
        mkl_set_dynamic(dynamic_);
    }
    CallersThreads(const CallersThreads &) = delete;
    CallersThreads &operator=(const CallersThreads &) = delete;

  private:
    int dynamic_;
    int count_;
};

// The MKL factorize-failure epoch test the factorize-failure disclosure
// carried as an open item: no real fixture makes Pardiso refuse a symmetric
// indefinite factorization (static pivot perturbation gets through
// everything tried), so this is the first executable coverage of
// SymmetricFactor::factorize()'s error branch. Pins exactly the invariants
// FactorSession::factorize's own inspection-only comment names: no epoch
// bump, the engine reports kUnavailable inertia, and solves/share are
// refused until a real factorization succeeds.
TEST(MklFactorizeFaultInjection, FirstFactorizeFailureLeavesNoUsableNumericsAndDoesNotBumpEpoch) {
    SymmetricFactor factor{SymmetricFactor::Options{}};
    const SpMatRM A = upper_csr(spd3());
    factor.analyze(A);
    ASSERT_EQ(factor.epoch(), 0u);

    FactorizeOutcome outcome;
    {
        FactorizeFaultGuard guard(/*code=*/42);
        outcome = factor.factorize(A);
    }

    EXPECT_EQ(outcome.status, FactorizeOutcome::Status::kBackendError);
    EXPECT_EQ(outcome.backend_code, 42);
    EXPECT_EQ(outcome.inertia.state, InertiaEvidence::State::kUnavailable);

    EXPECT_EQ(factor.epoch(), 0u) << "a failed factorize() must not advance the epoch";
    EXPECT_EQ(factor.counters().analyze_count, 1);
    EXPECT_EQ(factor.counters().factorize_count, 1)
        << "the call reached the (injected) backend and returned, so it counts";
    EXPECT_EQ(factor.inertia().state, InertiaEvidence::State::kUnavailable);

    Vec rhs = Vec::Ones(3);
    Vec x(3);
    EXPECT_THROW(factor.solve(rhs, x), std::logic_error);
    EXPECT_THROW(factor.share(), std::logic_error);
}

// Companion sanity check: with the injector disengaged, the exact same
// session factorizes normally -- confirms the guard above is what produced
// the failure, not some other defect in this fixture or target.
TEST(MklFactorizeFaultInjection, TheSameSessionFactorizesNormallyOnceTheInjectorIsDisengaged) {
    SymmetricFactor factor{SymmetricFactor::Options{}};
    const SpMatRM A = upper_csr(spd3());
    factor.analyze(A);

    const auto outcome = factor.factorize(A); // injector inactive by default
    EXPECT_EQ(outcome.status, FactorizeOutcome::Status::kOk);
    EXPECT_EQ(factor.epoch(), 1u);
    EXPECT_EQ(outcome.inertia.state, InertiaEvidence::State::kObserved);
}

// =============================================================================
// Ordering / weighted-matching don't-write-by-default: executable coverage
// (PardisoIparmObserver, fault_injection.h) for the rule that
// SymmetricFactor::Options::ordering and ::weighted_matching are guaranteed
// by inspection alone in the normal (non-HVEN_TESTING) build -- see
// pardiso_session.cpp's two guarded iparm writes and docs/testing.md.
// =============================================================================

// Independent ground truth: calls MKL's OWN pardisoinit for mtype = -2 (the
// only mtype hven's SymmetricFactor ever builds -- config_from,
// symmetric_factor_mkl.cpp), completely bypassing hven's analyze() and its
// guarded writes. hven's own iparm[1]/iparm[12] at DEFAULT Options must
// equal these exactly; comparing against a FRESH call like this one, rather
// than a literal constant, is what keeps that assertion correct across MKL
// versions whose pardisoinit default differs (measured on this toolchain:
// iparm[1]'s pardisoinit default is 2 on MKL 2025.3, 3 on 2026.0/2026.1;
// iparm[12]'s is 0 on all three).
//
// Coverage: because the linked MKL's own ordering default equals
// kParallelNestedDissection's contract value (3), this VALUE-LEVEL
// observation cannot on its own distinguish "left iparm[1] alone" from
// "wrote 3" on THIS MKL. That gap is closed outright, and version-
// independently, by the DID-THE-WRITE-EXECUTE observable recorded at the two
// guarded write sites themselves (PardisoIparmObserver::ordering_was_written
// and its matching twin) — asserted below alongside every value assertion.
// The hook that produces it sits inside the MPL-derived session file rather
// than at the adapter boundary this project prefers to instrument at; that
// is a sanctioned deviation with its reasoning in docs/testing.md, not a rule
// being broken. The matching half (0 vs 1) was already unambiguous at the
// value level on every MKL version; it carries the same flag for symmetry and
// for the same mutation-resistance.
struct PardisoinitReference {
    MKL_INT ordering;
    MKL_INT weighted_matching;
};

PardisoinitReference pardisoinit_reference() {
    std::array<void *, hven::linear::detail::kPardisoSlots> pt{};
    std::array<MKL_INT, hven::linear::detail::kPardisoSlots> iparm{};
    MKL_INT mtype = -2;
    pardisoinit(pt.data(), &mtype, iparm.data());
    return PardisoinitReference{iparm[1], iparm[12]};
}

using hven::linear::detail::testing::PardisoIparmObserver;

// At default Options, hven's analyze() must leave iparm[1]/iparm[12] EXACTLY
// where pardisoinit put them -- the don't-write-by-default rule's core
// claim. Asserted by comparison to a fresh, independent pardisoinit() call
// (never a literal constant), so this test does not silently start failing
// (or, worse, silently stop meaning anything) across an MKL upgrade that
// moves pardisoinit's own default.
TEST(PardisoIparmObservation, DefaultOptionsLeaveOrderingAndMatchingAtThePardisoinitDefault) {
    PardisoIparmObserver::reset();
    SymmetricFactor::Options opts;
    opts.threads = 1; // on more threads iparm[24] is written
    SymmetricFactor factor{opts};
    factor.analyze(upper_csr(spd3()));

    const PardisoinitReference reference = pardisoinit_reference();
    ASSERT_TRUE(PardisoIparmObserver::recorded);
    EXPECT_EQ(PardisoIparmObserver::last_ordering_iparm, reference.ordering);
    EXPECT_EQ(PardisoIparmObserver::last_weighted_matching_iparm, reference.weighted_matching);

    // The claim the value comparison above cannot always make: not merely
    // that the entries still hold pardisoinit's values, but that NEITHER
    // ASSIGNMENT RAN. This one is version-independent -- no backend default
    // can make it vacuous -- and it is what the don't-write-by-default rule
    // actually says. The two non-default tests below assert the same flags
    // TRUE, which is what keeps these two from passing for want of a live
    // observable.
    EXPECT_FALSE(PardisoIparmObserver::ordering_was_written)
        << "default Options must not execute the iparm[1] write at all";
    EXPECT_FALSE(PardisoIparmObserver::weighted_matching_was_written)
        << "default Options must not execute the iparm[12] write at all";

    // The identical claim for the option set's five other guarded writes
    // -- see fault_injection.h's own doc comment on why every new knob
    // carries this flag even where the value-level ambiguity that
    // originally motivated it for ordering does not independently arise
    // for each one. iparm[17] (factor_nonzeros) carries NO flag here: it is
    // written unconditionally, not guarded -- see
    // FactorSession::factor_nonzeros()'s own doc comment.
    EXPECT_FALSE(PardisoIparmObserver::matrix_scaling_was_written)
        << "default Options must not execute the iparm[10] write at all";
    EXPECT_FALSE(PardisoIparmObserver::pivot_strategy_was_written)
        << "default Options must not execute the iparm[20] write at all";
    EXPECT_FALSE(PardisoIparmObserver::factorization_algorithm_was_written)
        << "default Options must not execute the iparm[23] write at all";
    EXPECT_FALSE(PardisoIparmObserver::solve_parallelism_was_written)
        << "default Options must not execute the iparm[24] write at all";
    EXPECT_FALSE(PardisoIparmObserver::cnr_was_written)
        << "default Options must not execute the iparm[33] write at all";
    EXPECT_FALSE(PardisoIparmObserver::factor_mflops_was_written)
        << "default Options must not execute the iparm[18] write at all";
}

// matrix_scaling = true's contract value (iparm[10] = 1) is a fixed part of
// the frozen surface, same shape as weighted_matching's own test above.
// weighted_matching must also be set -- matrix_scaling alone now throws at
// construction (see symmetric_factor_mkl.cpp's constructor and
// test_symmetric_factor_pardiso_only_options.cpp's
// MatrixScalingTrueAloneThrowsOnMkl).
TEST(PardisoIparmObservation, MatrixScalingTrueWritesExactly1) {
    PardisoIparmObserver::reset();
    SymmetricFactor::Options opts;
    opts.matrix_scaling = true;
    opts.weighted_matching = true;
    SymmetricFactor factor{opts};
    factor.analyze(upper_csr(spd3()));

    ASSERT_TRUE(PardisoIparmObserver::recorded);
    EXPECT_TRUE(PardisoIparmObserver::matrix_scaling_was_written);
    EXPECT_EQ(PardisoIparmObserver::matrix_scaling_written_value, 1);
}

// Every named PivotStrategy value writes its own fixed contract code to
// iparm[20] -- EXACTLY Intel's own documented iparm[20] codes (see
// PivotStrategy's own doc comment, symmetric_factor.h), not a
// version-fragile assumption, so the literal codes below are correct to
// assert directly.
TEST(PardisoIparmObservation, PivotStrategyWritesItsOwnContractCode) {
    using PivotStrategy = SymmetricFactor::Options::PivotStrategy;
    const std::vector<std::pair<PivotStrategy, int>> cases = {
        {PivotStrategy::kOneByOne, 0},
        {PivotStrategy::kTwoByTwo, 1},
        {PivotStrategy::kOneByOneNoAutoRefine, 2},
        {PivotStrategy::kTwoByTwoNoAutoRefine, 3},
    };
    for (const auto &[strategy, code] : cases) {
        PardisoIparmObserver::reset();
        SymmetricFactor::Options opts;
        opts.pivot_strategy = strategy;
        SymmetricFactor factor{opts};
        factor.analyze(upper_csr(spd3()));

        ASSERT_TRUE(PardisoIparmObserver::recorded);
        EXPECT_TRUE(PardisoIparmObserver::pivot_strategy_was_written);
        EXPECT_EQ(PardisoIparmObserver::pivot_strategy_written_value, code);
    }
}

// Every named FactorizationAlgorithm value writes its own fixed contract
// code to iparm[23]. Ordering is pinned to kNestedDissection for both
// cases -- kTwoLevel requires it (see symmetric_factor_mkl.cpp's
// constructor); kClassic is indifferent to it, so pinning it for both
// keeps this loop uniform without changing what it tests.
TEST(PardisoIparmObservation, FactorizationAlgorithmWritesItsOwnContractCode) {
    using FactorizationAlgorithm = SymmetricFactor::Options::FactorizationAlgorithm;
    const std::vector<std::pair<FactorizationAlgorithm, int>> cases = {
        {FactorizationAlgorithm::kClassic, 0},
        {FactorizationAlgorithm::kTwoLevel, 1},
    };
    for (const auto &[algorithm, code] : cases) {
        PardisoIparmObserver::reset();
        SymmetricFactor::Options opts;
        opts.factorization_algorithm = algorithm;
        opts.ordering = SymmetricFactor::Options::Ordering::kNestedDissection;
        SymmetricFactor factor{opts};
        factor.analyze(upper_csr(spd3()));

        ASSERT_TRUE(PardisoIparmObserver::recorded);
        EXPECT_TRUE(PardisoIparmObserver::factorization_algorithm_was_written);
        EXPECT_EQ(PardisoIparmObserver::factorization_algorithm_written_value, code);
    }
}

// Every named SolveParallelism value writes its own fixed contract code to
// iparm[24] -- EXACTLY Intel's own documented iparm[24] codes (see
// SolveParallelism's own doc comment, symmetric_factor.h). kAdaptivePartitioning
// writes 0, not the historically-wrong "true writes 1" a bare bool once did
// -- see that enum's own naming-history note.
TEST(PardisoIparmObservation, SolveParallelismWritesItsOwnContractCode) {
    using SolveParallelism = SymmetricFactor::Options::SolveParallelism;
    const std::vector<std::pair<SolveParallelism, int>> cases = {
        {SolveParallelism::kAdaptivePartitioning, 0},
        {SolveParallelism::kSequential, 1},
        {SolveParallelism::kMatrixPartitionParallel, 2},
    };
    for (const auto &[mode, code] : cases) {
        PardisoIparmObserver::reset();
        SymmetricFactor::Options opts;
        opts.solve_parallelism = mode;
        SymmetricFactor factor{opts};
        factor.analyze(upper_csr(spd3()));

        ASSERT_TRUE(PardisoIparmObserver::recorded);
        EXPECT_TRUE(PardisoIparmObserver::solve_parallelism_was_written);
        EXPECT_EQ(PardisoIparmObserver::solve_parallelism_written_value, code);
    }
}

// With nothing chosen, one thread writes nothing and more threads write 1, the serial solve; a
// chosen value is written as it is on any count.
TEST(PardisoIparmObservation, SolveParallelismUnchosenIsSerialOnSeveralThreads) {
    HVEN_SKIP_IF_MKL_SEQUENTIAL();
    const CallersThreads callers(0);
    using SolveParallelism = SymmetricFactor::Options::SolveParallelism;
    const std::vector<std::pair<SolveParallelism, int>> chosen = {
        {SolveParallelism::kAdaptivePartitioning, 0},
        {SolveParallelism::kSequential, 1},
        {SolveParallelism::kMatrixPartitionParallel, 2},
    };
    for (const int threads : {1, 4}) {
        SCOPED_TRACE(threads);
        SymmetricFactor::Options opts;
        opts.threads = threads;
        PardisoIparmObserver::reset();
        SymmetricFactor unchosen{opts};
        unchosen.analyze(upper_csr(spd3()));
        ASSERT_TRUE(PardisoIparmObserver::recorded);
        EXPECT_EQ(PardisoIparmObserver::solve_parallelism_was_written, threads > 1);
        if (threads > 1) {
            EXPECT_EQ(PardisoIparmObserver::solve_parallelism_written_value, 1);
        }
        for (const auto &[mode, code] : chosen) {
            opts.solve_parallelism = mode;
            PardisoIparmObserver::reset();
            SymmetricFactor factor{opts};
            factor.analyze(upper_csr(spd3()));
            ASSERT_TRUE(PardisoIparmObserver::recorded);
            EXPECT_TRUE(PardisoIparmObserver::solve_parallelism_was_written);
            EXPECT_EQ(PardisoIparmObserver::solve_parallelism_written_value, code);
        }
    }
}

// A positive cnr_threads writes the count of the analysis to iparm[33], not its own value: the
// symbolic phase plans for the count it finds there, and every phase runs on the analysis's.
// Ordering is pinned to kNestedDissection -- the only ordering CNR mode is
// documented compatible with (see cnr_threads' own doc comment); without
// it, construction itself would throw before analyze() ever ran.
TEST(PardisoIparmObservation, CnrThreadsWritesTheCountOfTheAnalysis) {
    HVEN_SKIP_IF_MKL_SEQUENTIAL();
    const CallersThreads callers(0);
    constexpr int kLimit = hven::linear::detail::kMaxFactorizationThreads;
    for (const int threads : {1, 3, 2 * kLimit}) {
        SCOPED_TRACE(threads);
        PardisoIparmObserver::reset();
        SymmetricFactor::Options opts;
        opts.threads = threads;
        opts.conditional_reproducibility_threads = 5;
        opts.ordering = SymmetricFactor::Options::Ordering::kNestedDissection;
        SymmetricFactor factor{opts};
        factor.analyze(upper_csr(spd3()));

        EXPECT_TRUE(PardisoIparmObserver::recorded);
        EXPECT_TRUE(PardisoIparmObserver::cnr_was_written);
        EXPECT_EQ(PardisoIparmObserver::cnr_written_value, std::min(threads, kLimit));
    }
}

// collect_factor_mflops = true writes iparm[18] = -1 (the Pardiso request
// code) -- asserted as an exact VALUE, not merely that some write ran.
// iparm[17] (factor_nonzeros) is NOT gated by this option -- it is
// written unconditionally regardless, with no guard and therefore no
// observable of its own -- so this test's only claim is about iparm[18]
// specifically, verifiable on its own dedicated flag/value pair without
// depending on any observation of iparm[17].
TEST(PardisoIparmObservation, CollectFactorMflopsTrueRequestsIparm18) {
    PardisoIparmObserver::reset();
    SymmetricFactor::Options opts;
    opts.collect_factor_mflops = true;
    SymmetricFactor factor{opts};
    factor.analyze(upper_csr(spd3()));

    ASSERT_TRUE(PardisoIparmObserver::recorded);
    EXPECT_TRUE(PardisoIparmObserver::factor_mflops_was_written);
    EXPECT_EQ(PardisoIparmObserver::factor_mflops_written_value, -1);
}

// Functional companion: FactorEvidence's free/costly split, proven through
// the public API rather than just the request bit. Evidence
// lives on FactorizeOutcome, not SolveInfo -- see FactorEvidence's own doc
// comment (symmetric_factor.h) for why.
//
// factor_nonzeros is ALWAYS present after a successful factorization --
// no Options field gates it. factor_mflops is present only when
// collect_factor_mflops requested it. factor_size_bytes never appears on
// MKL.
TEST(PardisoIparmObservation, FactorNonzerosIsAlwaysPresentRegardlessOfCollectFactorMflops) {
    for (const bool collect_mflops : {false, true}) {
        SymmetricFactor::Options opts;
        opts.collect_factor_mflops = collect_mflops;
        SymmetricFactor factor{opts};
        const SpMatRM A = upper_csr(spd3());
        factor.analyze(A);
        const auto outcome = factor.factorize(A);
        ASSERT_EQ(outcome.status, FactorizeOutcome::Status::kOk);

        ASSERT_TRUE(outcome.factor.factor_nonzeros.has_value())
            << "factor_nonzeros must be present regardless of collect_factor_mflops";
        EXPECT_GE(*outcome.factor.factor_nonzeros, 0);
        EXPECT_EQ(outcome.factor.factor_mflops.has_value(), collect_mflops)
            << "factor_mflops must track collect_factor_mflops exactly";
        EXPECT_FALSE(outcome.factor.factor_size_bytes.has_value())
            << "MKL never populates the Accelerate-only byte-size field";
    }
}

// kMinimumDegree's contract value (iparm[1] = 0) is a fixed part of the
// public contract. 0 is also MKL_INT's own
// zero-initialized state, which is exactly why the *_was_written flag below
// -- not the value comparison -- is what actually distinguishes "wrote 0"
// from "never touched the array element pardisoinit itself may have left at
// 0" on some future MKL version; on every MKL currently linked here,
// pardisoinit's own iparm[1] default is 2 or 3 (never 0), so the value
// comparison alone already carries this test today, but the flag assertion
// is what keeps it version-independent.
TEST(PardisoIparmObservation, MinimumDegreeOrderingWritesExactly0) {
    PardisoIparmObserver::reset();
    SymmetricFactor::Options opts;
    opts.ordering = SymmetricFactor::Options::Ordering::kMinimumDegree;
    SymmetricFactor factor{opts};
    factor.analyze(upper_csr(spd3()));

    ASSERT_TRUE(PardisoIparmObserver::recorded);
    EXPECT_EQ(PardisoIparmObserver::last_ordering_iparm, 0);
    EXPECT_TRUE(PardisoIparmObserver::ordering_was_written);
    EXPECT_EQ(PardisoIparmObserver::ordering_written_value, 0);
}

// kNestedDissection's contract value (Options amendment: iparm[1] = 2) is a
// fixed part of the frozen surface regardless of MKL version, so this one
// literal is the spec's own commitment, not a version-fragile assumption.
TEST(PardisoIparmObservation, NestedDissectionOrderingWritesExactly2) {
    PardisoIparmObserver::reset();
    SymmetricFactor::Options opts;
    opts.ordering = SymmetricFactor::Options::Ordering::kNestedDissection;
    SymmetricFactor factor{opts};
    factor.analyze(upper_csr(spd3()));

    ASSERT_TRUE(PardisoIparmObserver::recorded);
    EXPECT_EQ(PardisoIparmObserver::last_ordering_iparm, 2);
    EXPECT_TRUE(PardisoIparmObserver::ordering_was_written);
    EXPECT_EQ(PardisoIparmObserver::ordering_written_value, 2);
}

// kParallelNestedDissection's contract value (iparm[1] = 3) is likewise
// fixed. NOTE: on the MKL version this repository currently links (2026.1),
// 3 is ALSO pardisoinit's own default for mtype = -2, so choosing
// kParallelNestedDissection today is a behavioral no-op on this box -- the value only diverges from
// "leave it alone" on older MKLs (2025.3's default was 2). The point of
// naming the option explicitly is exactly this: it PINS the choice against
// that version drift, rather than leaving it to whatever the linked MKL
// happens to default to.
TEST(PardisoIparmObservation, ParallelNestedDissectionOrderingWritesExactly3) {
    PardisoIparmObserver::reset();
    SymmetricFactor::Options opts;
    opts.ordering = SymmetricFactor::Options::Ordering::kParallelNestedDissection;
    SymmetricFactor factor{opts};
    factor.analyze(upper_csr(spd3()));

    ASSERT_TRUE(PardisoIparmObserver::recorded);
    EXPECT_EQ(PardisoIparmObserver::last_ordering_iparm, 3);
    // On this MKL the value assertion above is satisfied by pardisoinit's own
    // default too, so THIS is the line that actually distinguishes the option
    // from doing nothing.
    EXPECT_TRUE(PardisoIparmObserver::ordering_was_written);
    EXPECT_EQ(PardisoIparmObserver::ordering_written_value, 3);
}

// weighted_matching = true's contract value (iparm[12] = 1) is likewise a
// fixed part of the frozen surface.
TEST(PardisoIparmObservation, WeightedMatchingTrueWritesExactly1) {
    PardisoIparmObserver::reset();
    SymmetricFactor::Options opts;
    opts.weighted_matching = true;
    SymmetricFactor factor{opts};
    factor.analyze(upper_csr(spd3()));

    ASSERT_TRUE(PardisoIparmObserver::recorded);
    EXPECT_EQ(PardisoIparmObserver::last_weighted_matching_iparm, 1);
    EXPECT_TRUE(PardisoIparmObserver::weighted_matching_was_written);
    EXPECT_EQ(PardisoIparmObserver::weighted_matching_written_value, 1);
}

// =============================================================================
// The two NEW don't-write states (pivot_perturb_exp / max_refinement_iters,
// docs/notes/retarget-design-sqp.md §2): act evidence for both states, in the same
// did-the-write-execute shape as every guarded write above. These two are the
// original ordering ambiguity in its strongest form: the entries' pardisoinit
// defaults are exactly what a skipped write leaves behind, so no boundary
// read can ever distinguish "left it alone" from "wrote the same value" --
// only the write-site observable can.
// =============================================================================

// The byte-identity proof for the amendment's defaults: a default-constructed
// Options must still EXECUTE both writes, with the identical values the
// formerly-unconditional statements wrote (iparm[7] = 0, iparm[9] = 8), so
// existing consumers -- the interior-point mapping and every default-built
// engine -- see zero change. Proven as an act, not argued from the diff.
TEST(PardisoIparmObservation, DefaultOptionsStillWriteRefinementCapZeroAndPivotPerturbEight) {
    PardisoIparmObserver::reset();
    SymmetricFactor factor{SymmetricFactor::Options{}};
    factor.analyze(upper_csr(spd3()));

    ASSERT_TRUE(PardisoIparmObserver::recorded);
    EXPECT_TRUE(PardisoIparmObserver::max_refinement_was_written)
        << "the default (0) is a WRITTEN value -- the don't-write state is opt-in, never the "
           "default";
    EXPECT_EQ(PardisoIparmObserver::max_refinement_written_value, 0);
    EXPECT_TRUE(PardisoIparmObserver::pivot_perturb_was_written)
        << "the default (8) is a WRITTEN value -- the don't-write state is opt-in, never the "
           "default";
    EXPECT_EQ(PardisoIparmObserver::pivot_perturb_written_value, 8);
}

// The don't-write act itself: std::nullopt must not execute either write at
// all -- pardisoinit's own iparm[7]/iparm[9] values survive -- and the
// engine still factorizes and solves normally against the inherited entries.
TEST(PardisoIparmObservation, NulloptRefinementCapAndPivotPerturbExecuteNoWriteAtAll) {
    PardisoIparmObserver::reset();
    SymmetricFactor::Options opts;
    opts.pivot_perturbation_exponent = std::nullopt;
    opts.max_refinement_steps = std::nullopt;
    SymmetricFactor factor{opts};
    const SpMatRM A = upper_csr(spd3());
    factor.analyze(A);

    ASSERT_TRUE(PardisoIparmObserver::recorded);
    EXPECT_FALSE(PardisoIparmObserver::max_refinement_was_written)
        << "nullopt must not execute the iparm[7] write at all";
    EXPECT_FALSE(PardisoIparmObserver::pivot_perturb_was_written)
        << "nullopt must not execute the iparm[9] write at all";

    // Plumbing companion: the inherited (pardisoinit-defaulted) entries
    // drive an ordinary factorize/solve -- the don't-write state is a
    // configuration choice, not a degraded engine.
    const FactorizeOutcome outcome = factor.factorize(A);
    ASSERT_EQ(outcome.status, FactorizeOutcome::Status::kOk);
    EXPECT_EQ(outcome.inertia.state, InertiaEvidence::State::kObserved);
    const Vec b = Vec::Ones(3);
    Vec x(3);
    const auto info = factor.solve(b, x);
    EXPECT_TRUE(info.refinement_steps.has_value());
    EXPECT_LT((b - Vec((spd3() * x))).norm(), 1e-10);
}

// A present non-default value in the optional writes verbatim, exactly as
// the plain int always did -- the present-value branch is the old
// unconditional statement, not a reinterpretation.
TEST(PardisoIparmObservation, PresentRefinementCapAndPivotPerturbWriteTheRequestedValues) {
    PardisoIparmObserver::reset();
    SymmetricFactor::Options opts;
    opts.pivot_perturbation_exponent = 10;
    opts.max_refinement_steps = 2;
    SymmetricFactor factor{opts};
    factor.analyze(upper_csr(spd3()));

    ASSERT_TRUE(PardisoIparmObserver::recorded);
    EXPECT_TRUE(PardisoIparmObserver::max_refinement_was_written);
    EXPECT_EQ(PardisoIparmObserver::max_refinement_written_value, 2);
    EXPECT_TRUE(PardisoIparmObserver::pivot_perturb_was_written);
    EXPECT_EQ(PardisoIparmObserver::pivot_perturb_written_value, 10);
}

// =============================================================================
// A backend-default premise a design decision elsewhere relies on
// =============================================================================

// hven's own surface leaves iparm[10] (matrix scaling) and iparm[33] (CNR
// thread count) untouched at their default Options -- that is the whole
// point of don't-write-by-default. A separate decision (the interior-point
// retarget design note) chose to treat "hven doesn't write these" and "the
// migrating engine explicitly writes 0 to these" as having IDENTICAL effect
// on this backend, rather than growing the surface a write-the-default
// semantic to make the acts match. That choice is only sound as long as
// pardisoinit's own defaults for both entries are actually 0 on the linked
// MKL -- if a future MKL version moves either default, the two acts stop
// being effect-equivalent and the decision needs revisiting.
//
// This test pins that premise, reading PardisoIparmObserver's
// post_pardisoinit_* fields -- NOT its ordinary last_*/recorded pair, which
// are read at the adapter boundary after analyze() fully returns. That
// distinction matters here specifically: this session's own phase-11 call
// (which analyze() runs as part of the very call this test makes) was
// found, empirically, to overwrite iparm[33] with its own output before
// analyze() returns, so a boundary-timed read would report phase 11's
// output, not pardisoinit's default, and this test would either assert the
// wrong thing or pass for the wrong reason. See
// FactorSession::analyze's own comment (pardiso_session.cpp) at the capture
// site for the full argument and how it was found.
TEST(BackendDefaultPremise, MklPardisoinitLeavesScalingAndCnrAtZero) {
    PardisoIparmObserver::reset();
    SymmetricFactor factor{SymmetricFactor::Options{}};
    factor.analyze(upper_csr(spd3()));

    ASSERT_TRUE(PardisoIparmObserver::post_pardisoinit_recorded);
    EXPECT_EQ(PardisoIparmObserver::post_pardisoinit_matrix_scaling_iparm, 0)
        << "the retarget design note's effect-parity decision for iparm[10] assumes pardisoinit "
           "leaves it at 0 on the linked MKL -- it no longer does, so that decision needs "
           "revisiting with this evidence in hand";
    EXPECT_EQ(PardisoIparmObserver::post_pardisoinit_cnr_iparm, 0)
        << "the retarget design note's effect-parity decision for iparm[33] assumes pardisoinit "
           "leaves it at 0 on the linked MKL -- it no longer does, so that decision needs "
           "revisiting with this evidence in hand";

    // Durable probe evidence, not a claim this test enforces: iparm[18]'s
    // own pardisoinit default has separately been observed (by hand, once)
    // to diverge from Intel's documented default on this MKL -- see
    // Options::collect_factor_mflops's own doc comment. Recorded here so
    // that observation lives in the test suite and is reproduced on every
    // run, rather than resting on a one-off manual probe. No EXPECT/ASSERT
    // on its value: unlike iparm[10]/iparm[33] above, no decision in this
    // codebase currently depends on which way it goes.
    const int post_pardisoinit_iparm18 =
        PardisoIparmObserver::post_pardisoinit_factor_mflops_request_iparm;
    RecordProperty("post_pardisoinit_iparm18", post_pardisoinit_iparm18);
    std::cout << "[BackendDefaultPremise] post-pardisoinit iparm[18] (Mflop-report request) = "
              << post_pardisoinit_iparm18 << " (recorded, not asserted)\n";
}

// The pardisoinit-defaults canary the two NEW don't-write states rest on
// (docs/notes/retarget-design-sqp.md §2.4) -- load-bearing, not decorative. The
// SQP retarget's parity argument depends on the EFFECTIVE values the
// don't-write states inherit: the audited seam never wrote iparm[7] or
// iparm[9], so its effective refinement cap and pivot-perturbation exponent
// were pardisoinit's own -- observed as 2 and 8 on the audited MKL -- and
// the migrated engine's census byte-identity depends on the same effective
// values surviving. If a future MKL moves either default, this test fails
// loudly instead of the parity silently breaking, exactly the
// iparm[10]/iparm[33] precedent above applied to the two entries this seam's
// parity rests on. Same capture point and same reason as that precedent:
// only the post-pardisoinit record answers "what did pardisoinit default
// this to" (see FactorSession::analyze's own comment at the capture site).
//
// THE PINNED iparm[9] VALUE IS 8, NOT THE 13 THE DESIGN NOTE ORIGINALLY
// PREDICTED -- and this canary's own first run is what caught that. 13 is
// Intel's documented iparm[9] default for NONSYMMETRIC matrices (mtype =
// 11); for symmetric indefinite (mtype = -2, the only class this session
// ever builds) Intel documents 8, a fresh standalone pardisoinit() probe
// outside hven's session code observes 8, and the repo's own prior records
// (docs/notes/retarget-design.md's pivot_perturb_exp row;
// docs/notes/consumed-surface-audit.md:87-90) already said 8. The note is amended
// (docs/notes/retarget-design-sqp.md, the three "13 on the audited build" sites)
// as a declared correction, not a silent one. Note the coincidence this
// exposes: pardisoinit's 8 EQUALS hven's own written default, so on this
// MKL the don't-write state and the written default differ as ACTS but not
// in effective value -- which is exactly why only the was_written flags,
// never a value read, can pin the act.
TEST(BackendDefaultPremise, MklPardisoinitDefaultsTheRefinementCapAndPivotPerturbExponent) {
    PardisoIparmObserver::reset();
    SymmetricFactor factor{SymmetricFactor::Options{}};
    factor.analyze(upper_csr(spd3()));

    ASSERT_TRUE(PardisoIparmObserver::post_pardisoinit_recorded);
    EXPECT_EQ(PardisoIparmObserver::post_pardisoinit_refinement_cap_iparm, 2)
        << "the SQP retarget's refinement-default parity assumes pardisoinit's full-solve "
           "refinement cap (iparm[7]) is 2 on the linked MKL -- it no longer is, so the "
           "don't-write state now inherits a DIFFERENT effective cap and the census pins that "
           "depend on it need re-deriving with this evidence in hand";
    EXPECT_EQ(PardisoIparmObserver::post_pardisoinit_pivot_perturb_iparm, 8)
        << "the SQP retarget's parity assumes pardisoinit's pivot perturbation exponent "
           "(iparm[9]) is 8 on the linked MKL (Intel's documented symmetric-indefinite default; "
           "see this test's own comment for the corrected-from-13 history) -- it no longer is, "
           "so the don't-write state now inherits a DIFFERENT effective exponent and that "
           "decision needs revisiting with this evidence in hand";
}

// The third canary on the same capture point, and the mirror image of the
// second: iparm[17] is the one entry analyze() writes UNCONDITIONALLY --
// `iparm_[17] = -1`, gated by no Options field at all
// (src/linear/pardiso_session.cpp) -- where the dissolved seam never touched
// iparm[17] in any phase. The SQP retarget design's §11 table row 7
// (docs/notes/retarget-design-sqp.md) carries that unconditional write as
// DELTA-FREE rather than merely unobserved, and the entire delta-free
// argument is one premise: pardisoinit's own mtype = -2 initialization
// already leaves this entry at -1, so hven's write changes nothing Pardiso
// computes and only makes the request explicit instead of riding a backend
// default. Until this test, that premise carried no canary -- table row 7
// said so in as many words -- so a future MKL moving the default would have
// turned a delta-free row into a live behavioural difference in silence.
//
// The value is OBSERVED, not assumed: -1 on the linked MKL (2026.0.1, build
// 20260612), from hven's own session via this capture point AND from a
// standalone pardisoinit() probe outside hven's session code, for mtype = -2
// and mtype = 11 alike. That two-source shape is the one the iparm[9]
// correction established at gate B, where a documented-default prediction
// (13) lost to a value observation (8); this canary exists so that class of
// mistake cannot hide behind row 7.
//
// Note what this test does NOT claim. It pins pardisoinit's DEFAULT, not the
// act of hven's own write -- the two are indistinguishable by value here,
// precisely because they agree. The act is not instrumented because nothing
// rests on it: the write is unconditional, so there is no don't-write state
// to tell apart from a write (contrast max_refinement_iters / pivot_perturb_
// exp, whose was_written flags exist for exactly that reason). What could
// change is the backend's side of the agreement, and that is what is pinned.
//
// Same capture point and same reason as the two canaries above: only the
// post-pardisoinit record answers "what did pardisoinit default this to" --
// and here the boundary is doubly unable to, since by the time analyze()
// returns, hven's own unconditional write has overwritten the entry with the
// very value under test, so a boundary read would report hven's write back
// to itself and pass no matter what pardisoinit did.
TEST(BackendDefaultPremise, MklPardisoinitAlreadyRequestsTheFactorNonzeroCount) {
    PardisoIparmObserver::reset();
    SymmetricFactor factor{SymmetricFactor::Options{}};
    factor.analyze(upper_csr(spd3()));

    ASSERT_TRUE(PardisoIparmObserver::post_pardisoinit_recorded);
    EXPECT_EQ(PardisoIparmObserver::post_pardisoinit_factor_nnz_request_iparm, -1)
        << "the SQP retarget's §11 ledger row 7 carries hven's UNCONDITIONAL iparm[17] = -1 "
           "write as delta-free solely because pardisoinit's own mtype = -2 initialization "
           "already leaves iparm[17] at -1 on the linked MKL -- it no longer does, so that "
           "write is now a real behavioural difference against the dissolved seam (which never "
           "touched iparm[17]) and row 7 needs re-deriving with this evidence in hand";
}

// ---------------------------------------------------------------------------
// The live thread-count setter lands in the config the next backend call reads
// ---------------------------------------------------------------------------

using hven::linear::detail::testing::ThreadCountObserver;

// ONE COUNT PER ANALYSIS (session_threads, symmetric_factor_mkl.cpp), read at the boundary: the
// count in the session's configuration -- the field FactorSession::run_phase's thread scope reads
// -- as each phase is issued. It is NOT what MKL ran at, and the tests here would pass unchanged
// if that scope were deleted; the scope has its own,
// SymmetricFactor.APerInstanceThreadCountRestoresTheCallersOwnThreadLocalOverride. What the rule
// is for, right factors on a changed count, is in tests/linear/test_symmetric_factor.cpp.

struct PhaseCounts {
    int analysis, factorize, solve;
    bool operator==(const PhaseCounts &) const = default;
    friend std::ostream &operator<<(std::ostream &os, const PhaseCounts &c) {
        return os << c.analysis << '/' << c.factorize << '/' << c.solve;
    }
};

// What one factorize() and one solve were issued on, and the analysis if there was one (-1).
PhaseCounts phases_of(SymmetricFactor &factor, const SpMatRM &A, const SpMatRM *analyze = nullptr) {
    ThreadCountObserver::reset();
    if (analyze != nullptr) {
        factor.analyze(*analyze);
    }
    EXPECT_EQ(factor.factorize(A).status, FactorizeOutcome::Status::kOk);
    const Vec b = Vec::Ones(A.rows());
    Vec x(A.rows());
    factor.solve(b, x);
    return {ThreadCountObserver::analysis_config_num_threads,
            ThreadCountObserver::factorize_config_num_threads,
            ThreadCountObserver::last_config_num_threads};
}

constexpr int kLimit = hven::linear::detail::kMaxFactorizationThreads;

TEST(ThreadCountObservation, EveryPhaseIsIssuedOnTheCountOfTheAnalysis) {
    HVEN_SKIP_IF_MKL_SEQUENTIAL();
    const CallersThreads callers(0);
    const SpMatRM A = upper_csr(spd3());
    for (const int set : {1, 2, kLimit, kLimit + 1, 2 * kLimit}) {
        SCOPED_TRACE(set);
        const int used = std::min(set, kLimit);
        SymmetricFactor::Options opts;
        opts.threads = set;
        SymmetricFactor factor{opts};
        EXPECT_EQ(phases_of(factor, A, &A), (PhaseCounts{used, used, used}));
        EXPECT_EQ(factor.threads(), set);

        // An analysis that analyze() left owed.
        SpMatRM not_finite = A;
        not_finite.valuePtr()[0] = std::numeric_limits<double>::quiet_NaN();
        EXPECT_EQ(phases_of(factor, A, &not_finite), (PhaseCounts{used, used, used}));
    }
}

TEST(ThreadCountObservation, AnotherCountReachesTheSolvesOnlyThroughANewAnalysis) {
    HVEN_SKIP_IF_MKL_SEQUENTIAL();
    const CallersThreads callers(0);
    const SpMatRM A = upper_csr(spd3());
    SymmetricFactor::Options opts;
    opts.threads = 1;
    SymmetricFactor factor{opts};
    ASSERT_EQ(phases_of(factor, A, &A), (PhaseCounts{1, 1, 1}));
    EXPECT_EQ(phases_of(factor, A), (PhaseCounts{-1, 1, 1}));

    factor.set_threads(2);
    ThreadCountObserver::reset();
    const Vec b = Vec::Ones(A.rows());
    Vec x(A.rows());
    factor.solve(b, x);
    ASSERT_TRUE(ThreadCountObserver::recorded);
    EXPECT_EQ(ThreadCountObserver::last_config_num_threads, 1)
        << "a solve runs on the count of the factorization it solves with";
    EXPECT_EQ(factor.counters().analyze_count, 1);

    EXPECT_EQ(phases_of(factor, A), (PhaseCounts{2, 2, 2}));
    EXPECT_EQ(factor.counters().analyze_count, 2);
    factor.set_threads(1);
    EXPECT_EQ(phases_of(factor, A), (PhaseCounts{1, 1, 1}));
    EXPECT_EQ(factor.counters().analyze_count, 3);
}

// 0 is the calling thread's MKL count at the analysis, and the caller can move it afterwards.
TEST(ThreadCountObservation, ZeroIsTheCallersCountWhenTheAnalysisIsMade) {
    HVEN_SKIP_IF_MKL_SEQUENTIAL();
    const CallersThreads callers(2);
    const SpMatRM A = upper_csr(spd3());
    SymmetricFactor factor{SymmetricFactor::Options{}};
    EXPECT_EQ(phases_of(factor, A, &A), (PhaseCounts{2, 2, 2}));
    EXPECT_EQ(factor.threads(), 0);
    mkl_set_num_threads_local(1);
    EXPECT_EQ(phases_of(factor, A), (PhaseCounts{1, 1, 1}));
    mkl_set_num_threads_local(2 * kLimit);
    EXPECT_EQ(phases_of(factor, A), (PhaseCounts{kLimit, kLimit, kLimit}));
    mkl_set_num_threads_local(kLimit);
    EXPECT_EQ(phases_of(factor, A), (PhaseCounts{-1, kLimit, kLimit})) << "the same number";
    EXPECT_EQ(factor.counters().analyze_count, 3);
}

#if !HVEN_TEST_MKL_SEQUENTIAL
// Where MKL's OpenMP runtime may give a region fewer threads than MKL asks for, the count is one.
// An analysis made outside on several threads does not serve a factorization there (it was seen to
// leave a wrong inertia), and the one made there is not kept for a factorization outside.

// The runtime's settings for one test.
class RuntimeSettings {
  public:
    RuntimeSettings() = default;
    ~RuntimeSettings() { put_back(); }
    RuntimeSettings(const RuntimeSettings &) = delete;
    RuntimeSettings &operator=(const RuntimeSettings &) = delete;
    void put_back() const {
        omp_set_max_active_levels(levels_);
        omp_set_dynamic(dynamic_);
    }

  private:
    int levels_ = omp_get_max_active_levels();
    int dynamic_ = omp_get_dynamic();
};

constexpr Index kGrid = 12;

SymmetricFactor::Options grid_options() {
    SymmetricFactor::Options opts;
    opts.ordering = SymmetricFactor::Options::Ordering::kNestedDissection;
    opts.weighted_matching = true;
    opts.threads = kLimit;
    return opts;
}

// The inertia of grid_control_kkt(kGrid), and a solve with it.
void expect_right_factor(const SymmetricFactor &factor, const SpMatRM &K) {
    EXPECT_EQ(factor.inertia().positive, 2 * kGrid * kGrid);
    EXPECT_EQ(factor.inertia().negative, kGrid * kGrid);
    const Vec b = Vec::LinSpaced(K.rows(), 1.0, 2.0);
    Vec x(K.rows());
    factor.solve(b, x);
    const Vec r = b - K.selfadjointView<Eigen::Upper>() * x;
    EXPECT_LE(r.lpNorm<Eigen::Infinity>(), 1e-9 * (1.0 + x.lpNorm<Eigen::Infinity>()));
}

// K x = b to solver tolerance, for one right-hand side.
void expect_grid_solve_right(const SpMatRM &K, const Vec &b, const Vec &x) {
    const Vec r = b - K.selfadjointView<Eigen::Upper>() * x;
    EXPECT_LE(r.lpNorm<Eigen::Infinity>(), 1e-9 * (1.0 + x.lpNorm<Eigen::Infinity>()));
}

// One factor outside, then twice where `there` calls it, then twice outside again. `there` leaves
// the settings of the runtime as it found them.
template <class There> void expect_one_thread_there(const There &there) {
    const CallersThreads callers(0);
    const SpMatRM K = hven::test::grid_control_kkt(kGrid);
    SymmetricFactor factor{grid_options()};
    const auto expect_right = [&] { expect_right_factor(factor, K); };
    EXPECT_EQ(phases_of(factor, K, &K), (PhaseCounts{kLimit, kLimit, kLimit}));
    expect_right();
    there([&] {
        EXPECT_EQ(phases_of(factor, K), (PhaseCounts{1, 1, 1}));
        expect_right();
        EXPECT_EQ(phases_of(factor, K), (PhaseCounts{-1, 1, 1})) << "one analysis serves there";
        expect_right();
    });
    EXPECT_EQ(phases_of(factor, K), (PhaseCounts{kLimit, kLimit, kLimit}));
    expect_right();
    EXPECT_EQ(phases_of(factor, K), (PhaseCounts{-1, kLimit, kLimit})) << "one serves outside";
    expect_right();
    EXPECT_EQ(factor.counters().analyze_count, 3);
}

TEST(ThreadCountObservation, WhereNoParallelRegionIsAllowedTheCountIsOne) {
    const RuntimeSettings settings;
    expect_one_thread_there([&](const auto &body) {
        omp_set_max_active_levels(0);
        body();
        settings.put_back();
    });
}

TEST(ThreadCountObservation, WhereTheRuntimeAdjustsItsTeamsTheCountIsOne) {
    const RuntimeSettings settings;
    omp_set_dynamic(0);
    expect_one_thread_there([](const auto &body) {
        omp_set_dynamic(1);
        body();
        omp_set_dynamic(0);
    });
}

#ifdef _OPENMP
template <class Body> void inside_a_parallel_region(const Body &body) {
#pragma omp parallel num_threads(2)
    if (omp_get_thread_num() == 0) {
        // No exception may leave the region.
        try {
            EXPECT_EQ(omp_get_active_level(), 1);
            body();
        } catch (const std::exception &e) {
            ADD_FAILURE() << e.what();
        }
    }
}

// The second case allows nested regions, where MKL could get several threads.
TEST(ThreadCountObservation, InsideAParallelRegionTheCountIsOne) {
    const RuntimeSettings settings;
    for (const int levels : {1, 2}) {
        SCOPED_TRACE(levels);
        omp_set_max_active_levels(levels);
        expect_one_thread_there([](const auto &body) { inside_a_parallel_region(body); });
    }
}

// A solve alone inside a region takes no analysis and is right, but spends the analysis: the next
// factorization outside takes a new one, and the factorization after that takes none.
TEST(ThreadCountObservation, ASolveAloneInsideAParallelRegionCostsTheNextFactorizationAnAnalysis) {
    const RuntimeSettings settings;
    const CallersThreads callers(0);
    const SpMatRM K = hven::test::grid_control_kkt(kGrid);
    for (const int levels : {1, 2}) {
        SCOPED_TRACE(levels);
        omp_set_max_active_levels(levels);
        SymmetricFactor factor{grid_options()};
        EXPECT_EQ(phases_of(factor, K, &K), (PhaseCounts{kLimit, kLimit, kLimit}));
        const std::uint64_t epoch = factor.epoch();
        const std::uint64_t session = factor.session_id();
        ThreadCountObserver::reset();
        inside_a_parallel_region([&] {
            SCOPED_TRACE("solve inside the region");
            expect_right_factor(factor, K);
        });
        {
            SCOPED_TRACE("no analysis inside the region");
            EXPECT_EQ(ThreadCountObserver::last_config_num_threads, kLimit);
            EXPECT_EQ(factor.epoch(), epoch);
            EXPECT_EQ(factor.session_id(), session);
        }
        {
            SCOPED_TRACE("solves outside after the region");
            expect_right_factor(factor, K);
            expect_right_factor(factor, K);
            EXPECT_EQ(factor.epoch(), epoch);
            EXPECT_EQ(factor.session_id(), session);
        }
        {
            SCOPED_TRACE("next factorization outside");
            EXPECT_EQ(phases_of(factor, K), (PhaseCounts{kLimit, kLimit, kLimit}));
            expect_right_factor(factor, K);
            EXPECT_NE(factor.session_id(), session);
            EXPECT_EQ(factor.counters().analyze_count, 2);
        }
        {
            SCOPED_TRACE("factorization after that");
            EXPECT_EQ(phases_of(factor, K), (PhaseCounts{-1, kLimit, kLimit}));
            expect_right_factor(factor, K);
            EXPECT_EQ(factor.counters().analyze_count, 2);
        }
    }
}

// A solve of any kind alone inside a region spends the analysis: the next factorization outside
// takes one new analysis, and is right.
TEST(ThreadCountObservation, ASolveAloneInsideAParallelRegionSpendsTheAnalysisForEverySolveKind) {
    const RuntimeSettings settings;
    const CallersThreads callers(0);
    const SpMatRM K = hven::test::grid_control_kkt(kGrid);
    const Vec b = Vec::LinSpaced(K.rows(), 1.0, 2.0);
    Mat B(K.rows(), 2);
    B.col(0) = b;
    B.col(1) = Vec::LinSpaced(K.rows(), 2.0, 3.0);
    omp_set_max_active_levels(1);
    for (const int kind : {0, 1, 2}) {
        SCOPED_TRACE(kind == 0   ? "single right-hand side"
                     : kind == 1 ? "two right-hand sides"
                                 : "solve_partial");
        SymmetricFactor::Options opts = grid_options();
        if (kind == 2) {
            opts.weighted_matching = false;
        }
        SymmetricFactor factor{opts};
        EXPECT_EQ(phases_of(factor, K, &K), (PhaseCounts{kLimit, kLimit, kLimit}));
        if (kind == 2) {
            ASSERT_TRUE(factor.supports_partial_solve());
        }
        const std::uint64_t epoch = factor.epoch();
        const std::uint64_t session = factor.session_id();
        inside_a_parallel_region([&] {
            ThreadCountObserver::reset();
            if (kind == 0) {
                Vec x(K.rows());
                factor.solve(b, x);
                expect_grid_solve_right(K, b, x);
            } else if (kind == 1) {
                Mat X(K.rows(), 2);
                factor.solve(B, X);
                for (int j = 0; j < 2; ++j) {
                    const Vec bj = B.col(j);
                    const Vec xj = X.col(j);
                    expect_grid_solve_right(K, bj, xj);
                }
            } else {
                Vec y(K.rows()), z(K.rows()), x(K.rows());
                factor.solve_partial(SymmetricFactor::SolvePhase::kForward, b, y);
                factor.solve_partial(SymmetricFactor::SolvePhase::kDiagonal, y, z);
                factor.solve_partial(SymmetricFactor::SolvePhase::kBackward, z, x);
                expect_grid_solve_right(K, b, x);
            }
        });
        if (kind < 2) {
            ASSERT_TRUE(ThreadCountObserver::recorded);
            EXPECT_EQ(ThreadCountObserver::last_config_num_threads, kLimit);
            EXPECT_EQ(ThreadCountObserver::last_call_num_threads, 1);
        }
        EXPECT_EQ(ThreadCountObserver::analysis_config_num_threads, -1)
            << "no analysis inside the region";
        EXPECT_EQ(factor.epoch(), epoch);
        EXPECT_EQ(factor.session_id(), session);
        EXPECT_EQ(factor.counters().analyze_count, 1);
        {
            SCOPED_TRACE("next factorization outside");
            EXPECT_EQ(phases_of(factor, K), (PhaseCounts{kLimit, kLimit, kLimit}));
            expect_right_factor(factor, K);
            EXPECT_NE(factor.session_id(), session);
            EXPECT_EQ(factor.counters().analyze_count, 2);
        }
        {
            SCOPED_TRACE("factorization after that");
            EXPECT_EQ(phases_of(factor, K), (PhaseCounts{-1, kLimit, kLimit}));
            EXPECT_EQ(factor.counters().analyze_count, 2);
        }
    }
}

// A solve alone under omp_set_dynamic(1) spends the analysis in the same way.
TEST(ThreadCountObservation, ASolveAloneUnderOmpDynamicCostsTheNextFactorizationAnAnalysis) {
    const RuntimeSettings settings;
    const CallersThreads callers(0);
    omp_set_dynamic(0);
    const SpMatRM K = hven::test::grid_control_kkt(kGrid);
    SymmetricFactor factor{grid_options()};
    EXPECT_EQ(phases_of(factor, K, &K), (PhaseCounts{kLimit, kLimit, kLimit}));
    expect_right_factor(factor, K);
    const std::uint64_t epoch = factor.epoch();
    const std::uint64_t session = factor.session_id();
    const Vec b = Vec::LinSpaced(K.rows(), 1.0, 2.0);
    Vec x(K.rows());
    omp_set_dynamic(1);
    ThreadCountObserver::reset();
    factor.solve(b, x);
    omp_set_dynamic(0);
    EXPECT_EQ(ThreadCountObserver::last_config_num_threads, kLimit);
    EXPECT_EQ(ThreadCountObserver::last_call_num_threads, 1);
    expect_grid_solve_right(K, b, x);
    EXPECT_EQ(factor.epoch(), epoch);
    EXPECT_EQ(factor.session_id(), session);
    EXPECT_EQ(factor.counters().analyze_count, 1);
    EXPECT_EQ(phases_of(factor, K), (PhaseCounts{kLimit, kLimit, kLimit}));
    expect_right_factor(factor, K);
    EXPECT_NE(factor.session_id(), session);
    EXPECT_EQ(factor.counters().analyze_count, 2);
    EXPECT_EQ(phases_of(factor, K), (PhaseCounts{-1, kLimit, kLimit}));
    EXPECT_EQ(factor.counters().analyze_count, 2);
}

// An adopter shares the emitter's session, so its solve inside a region spends the analysis for
// both: each engine's next factorization takes a new analysis of its own and is right.
TEST(ThreadCountObservation, AnAdoptedFactorSolveInsideAParallelRegionSpendsTheSharedAnalysis) {
    const RuntimeSettings settings;
    const CallersThreads callers(0);
    const SpMatRM K = hven::test::grid_control_kkt(kGrid);
    SymmetricFactor emitter{grid_options()};
    EXPECT_EQ(phases_of(emitter, K, &K), (PhaseCounts{kLimit, kLimit, kLimit}));
    expect_right_factor(emitter, K);
    const std::uint64_t session = emitter.session_id();
    const auto handle = emitter.share();
    SymmetricFactor adopter = SymmetricFactor::adopt(handle);
    ASSERT_EQ(adopter.session_id(), session);
    ASSERT_EQ(adopter.threads(), kLimit) << "the count of the session it drives";
    omp_set_max_active_levels(1);
    inside_a_parallel_region([&] {
        SCOPED_TRACE("adopter solve inside the region");
        expect_right_factor(adopter, K);
    });
    EXPECT_EQ(emitter.session_id(), session);
    EXPECT_EQ(adopter.session_id(), session);
    {
        SCOPED_TRACE("the emitter's next factorization");
        EXPECT_EQ(phases_of(emitter, K), (PhaseCounts{kLimit, kLimit, kLimit}));
        expect_right_factor(emitter, K);
        EXPECT_NE(emitter.session_id(), session);
        EXPECT_EQ(emitter.counters().analyze_count, 2);
    }
    {
        SCOPED_TRACE("the adopter's next factorization");
        EXPECT_EQ(phases_of(adopter, K), (PhaseCounts{kLimit, kLimit, kLimit}));
        expect_right_factor(adopter, K);
        EXPECT_NE(adopter.session_id(), session);
        EXPECT_EQ(adopter.counters().analyze_count, 1);
    }
}

// A solve through a shared handle inside a region spends the factor's analysis; the factor's next
// factorization takes a new analysis, and the handle still solves rightly from the old session.
TEST(ThreadCountObservation, AHandleSolveInsideAParallelRegionSpendsTheFactorsAnalysis) {
    const RuntimeSettings settings;
    const CallersThreads callers(0);
    const SpMatRM K = hven::test::grid_control_kkt(kGrid);
    const auto expect_right = [&](const Factorization &handle) {
        const Vec b = Vec::LinSpaced(K.rows(), 1.0, 2.0);
        Vec x(K.rows());
        handle.solve(b, x);
        const Vec r = b - K.selfadjointView<Eigen::Upper>() * x;
        EXPECT_LE(r.lpNorm<Eigen::Infinity>(), 1e-9 * (1.0 + x.lpNorm<Eigen::Infinity>()));
    };
    for (const int levels : {1, 2}) {
        SCOPED_TRACE(levels);
        omp_set_max_active_levels(levels);
        SymmetricFactor factor{grid_options()};
        EXPECT_EQ(phases_of(factor, K, &K), (PhaseCounts{kLimit, kLimit, kLimit}));
        const std::shared_ptr<const Factorization> handle = factor.share();
        const std::uint64_t epoch = factor.epoch();
        const std::uint64_t session = factor.session_id();
        inside_a_parallel_region([&] {
            SCOPED_TRACE("solve through the handle inside the region");
            expect_right(*handle);
        });
        {
            SCOPED_TRACE("the factor's next factorization");
            EXPECT_EQ(factor.epoch(), epoch);
            EXPECT_EQ(factor.session_id(), session);
            EXPECT_EQ(phases_of(factor, K), (PhaseCounts{kLimit, kLimit, kLimit}));
            expect_right_factor(factor, K);
            EXPECT_NE(factor.session_id(), session);
            EXPECT_EQ(factor.counters().analyze_count, 2);
        }
        {
            SCOPED_TRACE("the handle afterwards");
            expect_right(*handle);
            EXPECT_EQ(handle->session_id(), session);
            EXPECT_EQ(handle->epoch(), epoch);
        }
    }
}

// A solve on the full count marks nothing: the next factorization reuses the analysis.
TEST(ThreadCountObservation, ASolveOnTheFullCountSpendsNoAnalysis) {
    const CallersThreads callers(0);
    const SpMatRM K = hven::test::grid_control_kkt(kGrid);
    SymmetricFactor factor{grid_options()};
    EXPECT_EQ(phases_of(factor, K, &K), (PhaseCounts{kLimit, kLimit, kLimit}));
    {
        SCOPED_TRACE("a solve on the full count");
        expect_right_factor(factor, K);
    }
    {
        SCOPED_TRACE("the factorization after it");
        EXPECT_EQ(phases_of(factor, K), (PhaseCounts{-1, kLimit, kLimit}));
        expect_right_factor(factor, K);
    }
    EXPECT_EQ(factor.counters().analyze_count, 1);
}

// A solve alone inside a region spends the analysis of the dense arm's sparse fallback session
// too: the next factorization takes a new session, and the one after that keeps it.
TEST(ThreadCountObservation, TheDenseFallbackSessionSpentByASolveInARegionIsReplaced) {
    const RuntimeSettings settings;
    const CallersThreads callers(0);
    omp_set_dynamic(0);
    omp_set_max_active_levels(1);
    Mat singular = Mat::Zero(3, 3);
    singular(0, 0) = singular(0, 1) = singular(1, 0) = singular(1, 1) = 1.0;
    const SpMatRM S = upper_csr(singular);
    const Vec b = Vec::Zero(3);
    Vec x(3);
    SymmetricFactor::Options opts;
    opts.dense_policy = hven::linear::DensePolicy::kAlways;
    opts.threads = kLimit;
    SymmetricFactor factor{opts};
    factor.analyze(S);
    ASSERT_EQ(factor.factorize(S).arm, hven::linear::FactorArm::kSparse);
    const std::uint64_t session = factor.session_id();
    inside_a_parallel_region([&] {
        ThreadCountObserver::reset();
        factor.solve(b, x);
    });
    ASSERT_TRUE(ThreadCountObserver::recorded);
    EXPECT_EQ(ThreadCountObserver::last_config_num_threads, kLimit);
    EXPECT_EQ(factor.session_id(), session);

    ASSERT_EQ(factor.factorize(S).arm, hven::linear::FactorArm::kSparse);
    const std::uint64_t next = factor.session_id();
    EXPECT_NE(next, session);
    ASSERT_EQ(factor.factorize(S).arm, hven::linear::FactorArm::kSparse);
    EXPECT_EQ(factor.session_id(), next);
}
#endif
#endif

// The dense arm's fallback session: its analysis is not recorded, its solves are.
TEST(ThreadCountObservation, TheDenseFallbackSessionFollowsTheSameRule) {
    HVEN_SKIP_IF_MKL_SEQUENTIAL();
    const CallersThreads callers(0);
    Mat singular = Mat::Zero(3, 3);
    singular(0, 0) = singular(0, 1) = singular(1, 0) = singular(1, 1) = 1.0;
    const SpMatRM S = upper_csr(singular);
    const Vec b = Vec::Zero(3);
    Vec x(3);
    SymmetricFactor::Options opts;
    opts.dense_policy = hven::linear::DensePolicy::kAlways;
    opts.threads = 2 * kLimit;
    SymmetricFactor factor{opts};
    factor.analyze(S);
    std::uint64_t session = 0;
    for (const int set : {2 * kLimit, 1, 2}) {
        SCOPED_TRACE(set);
        factor.set_threads(set);
        ASSERT_EQ(factor.factorize(S).arm, hven::linear::FactorArm::kSparse);
        EXPECT_NE(factor.session_id(), session);
        session = factor.session_id();
        ThreadCountObserver::reset();
        factor.solve(b, x);
        EXPECT_EQ(ThreadCountObserver::last_config_num_threads, std::min(set, kLimit));
    }
    const std::uint64_t epoch = factor.epoch();

    // A failed analysis for a new count leaves no numerics of the old one behind.
    factor.set_threads(1);
    {
        const AnalyzeFaultGuard fault;
        EXPECT_EQ(factor.factorize(S).backend_code, hven::linear::kDenseFallbackAnalyzeFailed);
    }
    EXPECT_THROW(factor.solve(b, x), std::logic_error);
    EXPECT_EQ(factor.epoch(), epoch);
    ASSERT_EQ(factor.factorize(S).status, FactorizeOutcome::Status::kOk);
    EXPECT_EQ(factor.epoch(), epoch + 1);
}

// The same for factorize() on the sparse path: the analysis stays owed, solves throw, and the
// next factorization performs it.
TEST(ThreadCountObservation, AFailedAnalysisForANewCountLeavesNoNumericsBehind) {
    HVEN_SKIP_IF_MKL_SEQUENTIAL();
    const CallersThreads callers(0);
    const SpMatRM A = upper_csr(spd3());
    SymmetricFactor::Options opts;
    opts.threads = 2;
    SymmetricFactor factor{opts};
    ASSERT_EQ(phases_of(factor, A, &A), (PhaseCounts{2, 2, 2}));
    const std::uint64_t epoch = factor.epoch();

    factor.set_threads(1);
    {
        const AnalyzeFaultGuard fault;
        EXPECT_THROW(static_cast<void>(factor.factorize(A)), hven::BackendError);
    }
    const Vec b = Vec::Ones(A.rows());
    Vec x(A.rows());
    EXPECT_THROW(factor.solve(b, x), std::logic_error);
    EXPECT_EQ(factor.epoch(), epoch);

    EXPECT_EQ(phases_of(factor, A), (PhaseCounts{1, 1, 1}));
    EXPECT_EQ(factor.epoch(), epoch + 1);
    EXPECT_EQ(factor.counters().analyze_count, 2);
}

// ---------------------------------------------------------------------------
// The call-scoped thread count: applied for the call, undone after it
// ---------------------------------------------------------------------------
//
// WHAT THE DESIGN ASKED FOR AND WHY IT IS NOT WHAT IS WRITTEN HERE. Design section 2.6 asks for the
// setting observed "before, during and
// after, INCLUDING A THROWING SOLVE". The before/during/after half is pinned
// below. The throwing half is not reachable THROUGH A SOLVE with the seams that
// exist, and pretending otherwise would be a vacuous pass -- so it was ARGUED
// here, in as many words, and a `FactorSession::call` throw seam was REGISTERED
// for later so it could be measured:
//
//   * `MklThreadScope` is a stack local constructed IMMEDIATELY before the one
//     `::pardiso` call in `FactorSession::run_phase`, with no statement
//     between its construction and that call that can throw.
//   * `::pardiso` is a C entry point and cannot throw.
//   * The scope's destructor restores the override it replaced on ANY exit.
//
//   The first two bullets still hold as written: nothing in a SOLVE can throw
//   inside the scope, which is why no test here drives one that does.
//
// THE THIRD BULLET IS MEASURED NOW, AND THE SEAM REGISTRATION IS RETIRED WITH
// THIS AS ITS EVIDENCE. The claim the seam would have
// bought is a property of `MklThreadScope`, not of `FactorSession`: the
// destructor puts back what the constructor took, on an exceptional exit as on
// a normal one. That class lives in the Apache-2.0 header
// `include/hven/detail/linear/thread_scope.h` and is directly constructible, so
// the property can be measured AT THE CLASS -- throw inside a scope, catch
// outside it, read MKL's own thread state before, inside and after -- with no
// seam into the MPL-derived session file at all. That is
// `ThreadScope.TheCallersOverrideIsRestoredWhenAThrowUnwindsTheScope` below.
// It does not claim to be a solve: what it measures is the destructor, which is
// the whole of what the registered seam would have reached. The declined
// deviation and its reasoning are recorded in `docs/testing.md`'s dated note
// under its deviation list.
//
// AND NEITHER INJECTOR CAN REACH INSIDE THE SCOPE. `AnalyzeFaultInjector`
// throws BEFORE `session->analyze(A)` and `FactorizeFaultInjector` substitutes
// a backend code INSTEAD OF calling `session_->factorize(A)` -- in both cases
// `::pardiso` is never reached and the scope is never constructed. The second
// test below arms the injector anyway, because what it pins IS worth pinning:
// the caller's own count survives an injected failure. That is a different
// claim from restoration from inside a backend call, and it is written as the
// different claim it is.
//
// SAVE AND RESTORE, NOT RESTORE-TO-ZERO. The caller's override (3) is distinct
// from both the backend default (0) and the count hven asks for (2), so an
// implementation that restored a hardcoded 0 fails these assertions instead of
// passing them.
TEST(ThreadScope, TheConfiguredCountReachesTheCallAndTheCallersOverrideIsBackAfterIt) {
    HVEN_SKIP_IF_MKL_SEQUENTIAL();
    constexpr int kCallerOverride = 3;
    constexpr int kHvenThreads = 2;

    const int entry = mkl_set_num_threads_local(kCallerOverride);

    // THE "BEFORE", asserted rather than assumed: both readings MKL offers say the caller's own
    // override is what is in force going in, so the "after" readings below are
    // a RESTORATION and not a coincidence.
    ASSERT_EQ(mkl_get_max_threads(), kCallerOverride);
    ASSERT_EQ(mkl_set_num_threads_local(kCallerOverride), kCallerOverride)
        << "the setter returns what it replaced -- reading the same fact the other way";

    SymmetricFactor::Options opts;
    opts.threads = kHvenThreads;
    SymmetricFactor factor{opts};
    const SpMatRM A = upper_csr(spd3());
    factor.analyze(A);

    ASSERT_EQ(factor.factorize(A).status, FactorizeOutcome::Status::kOk);

    // THE "DURING": the count the backend call was issued under, read at the
    // one place a boundary observation can reach it. The observation sits at
    // the SOLVE phases' shared entry (symmetric_factor_mkl.cpp), which is why
    // it is a solve and not the factorize above that is measured -- the thread
    // scope is the same one either way: FactorSession::run_phase constructs it
    // from this same config field for every phase.
    const Vec b = Vec::Ones(A.rows());
    Vec x(A.rows());
    ThreadCountObserver::reset();
    factor.solve(b, x);
    ASSERT_TRUE(ThreadCountObserver::recorded);
    EXPECT_EQ(ThreadCountObserver::last_config_num_threads, kHvenThreads)
        << "the factor's own count is what the backend call was issued under";

    // THE "AFTER", both readings MKL offers.
    EXPECT_EQ(mkl_get_max_threads(), kCallerOverride);
    EXPECT_EQ(mkl_set_num_threads_local(0), kCallerOverride)
        << "the setter returns the override it replaced -- hven put back exactly what it took";

    mkl_set_num_threads_local(entry);
}

// The same AFTER observations with the factorize injector ARMED -- and only the
// AFTER ones. There is no
// "during" reading in this arm and there CANNOT be one: `FactorizeFaultInjector`
// substitutes a backend code INSTEAD OF calling `session_->factorize(A)`, so the
// session call never happens, `ThreadCountObserver` records nothing, and the
// thread scope is never constructed. Read the name literally: the injected
// failure happens OUTSIDE the thread scope, so what this proves is that a
// failing factorize leaves the caller's thread setting alone -- NOT that the
// scope unwinds correctly from inside a backend call, which the block comment
// above argues by construction and which no seam in this tree can currently
// force.
TEST(ThreadScope, TheCallersOverrideSurvivesAnInjectedFactorizationFailureOutsideTheScope) {
    HVEN_SKIP_IF_MKL_SEQUENTIAL();
    constexpr int kCallerOverride = 3;
    constexpr int kHvenThreads = 2;

    const int entry = mkl_set_num_threads_local(kCallerOverride);

    // THE "BEFORE", asserted here too.
    ASSERT_EQ(mkl_get_max_threads(), kCallerOverride);
    ASSERT_EQ(mkl_set_num_threads_local(kCallerOverride), kCallerOverride);

    SymmetricFactor::Options opts;
    opts.threads = kHvenThreads;
    SymmetricFactor factor{opts};
    const SpMatRM A = upper_csr(spd3());
    factor.analyze(A);

    {
        const FactorizeFaultGuard guard(-4); // "zero pivot" -- a real Pardiso code
        const FactorizeOutcome outcome = factor.factorize(A);
        EXPECT_NE(outcome.status, FactorizeOutcome::Status::kOk)
            << "PREMISE: the injected failure actually took the failure path";
    }

    EXPECT_EQ(mkl_get_max_threads(), kCallerOverride);
    EXPECT_EQ(mkl_set_num_threads_local(0), kCallerOverride);

    mkl_set_num_threads_local(entry);
}

// RESTORATION ON AN EXCEPTIONAL EXIT, MEASURED.
// This is the third bullet of the block comment above, turned from an argument
// into a reading -- and the evidence on which the registered
// `FactorSession::call` throw seam is RETIRED rather than built.
//
// WHAT IS MEASURED AND WHAT IS NOT. `MklThreadScope` is constructed HERE, not
// reached through a factorize or a solve, so no session is involved and no
// deviation into the MPL-derived session file is taken. What that costs is
// stated plainly: this does not prove that a throw ORIGINATING INSIDE
// `FactorSession::run_phase` unwinds correctly, because no such throw exists --
// `::pardiso` is a C entry point and nothing sits between the scope's
// construction and the call (the bullets above, still true). What it proves is
// the only part a seam could have added: the DESTRUCTOR puts the caller's
// override back when the stack unwinds through it. The scope's use site in
// `run_phase` is one unconditional construction of this same class, so the
// property measured here is the property that site relies on.
//
// THE THREE READINGS, taken through the two accessors MKL offers -- the same
// pair the two tests above use. `mkl_get_max_threads()` reports the
// thread-local override in force, and `mkl_set_num_threads_local(v)` RETURNS
// the override it replaced. There is no MKL query for "the thread-local
// override" by name; these two readings are what the scope's own setter makes
// observable, and the AFTER pair is taken both ways for that reason.
//
// SAVE AND RESTORE, NOT RESTORE-TO-ZERO, on this path too: the caller's
// override (3) differs from both the backend default (0) and the count the
// scope applies (2), so a destructor that restored a hardcoded 0 would fail the
// AFTER assertions rather than pass them.
TEST(ThreadScope, TheCallersOverrideIsRestoredWhenAThrowUnwindsTheScope) {
    HVEN_SKIP_IF_MKL_SEQUENTIAL();
    constexpr int kCallerOverride = 3;
    constexpr int kScopeThreads = 2;

    const int entry = mkl_set_num_threads_local(kCallerOverride);

    // THE "BEFORE", asserted rather than assumed, both ways.
    ASSERT_EQ(mkl_get_max_threads(), kCallerOverride);
    ASSERT_EQ(mkl_set_num_threads_local(kCallerOverride), kCallerOverride)
        << "the setter returns what it replaced -- reading the same fact the other way";

    // THE "INSIDE": the reading taken at the moment the exception is thrown,
    // captured before the stack unwinds so the destructor cannot have run yet.
    int inside = -1;
    bool caught = false;
    try {
        const hven::linear::detail::MklThreadScope threads(kScopeThreads);
        inside = mkl_get_max_threads();
        throw std::runtime_error("M6 W6 T4: a forced throw INSIDE MklThreadScope");
    } catch (const std::runtime_error &) {
        caught = true;
    }

    ASSERT_TRUE(caught) << "PREMISE: the throw happened and was caught OUTSIDE the scope, so the "
                           "destructor ran during an unwind and not on a normal exit";
    EXPECT_EQ(inside, kScopeThreads)
        << "PREMISE: the scope had actually engaged when the throw was raised -- without this the "
           "AFTER readings below would pass for want of anything to restore";

    // THE "AFTER", both readings MKL offers.
    EXPECT_EQ(mkl_get_max_threads(), kCallerOverride)
        << "the unwind put the caller's own override back";
    EXPECT_EQ(mkl_set_num_threads_local(0), kCallerOverride)
        << "the setter returns the override it replaced -- the scope put back exactly what it took";

    mkl_set_num_threads_local(entry);
}

// The same property with NOTHING to restore: an unengaged scope (count 0 means
// "leave the backend's own default alone") must not write anything on the way
// out either. Without this arm a destructor that unconditionally restored
// `previous_` would still pass the test above, because `previous_` and the
// caller's override coincide there whenever the scope engaged.
TEST(ThreadScope, AnUnengagedScopeWritesNothingWhenAThrowUnwindsIt) {
    HVEN_SKIP_IF_MKL_SEQUENTIAL();
    constexpr int kCallerOverride = 3;

    const int entry = mkl_set_num_threads_local(kCallerOverride);
    ASSERT_EQ(mkl_get_max_threads(), kCallerOverride);

    int inside = -1;
    bool caught = false;
    try {
        const hven::linear::detail::MklThreadScope threads(0);
        inside = mkl_get_max_threads();
        throw std::runtime_error("M6 W6 T4: a forced throw inside an UNENGAGED MklThreadScope");
    } catch (const std::runtime_error &) {
        caught = true;
    }

    ASSERT_TRUE(caught);
    EXPECT_EQ(inside, kCallerOverride) << "an unengaged scope changes nothing on the way IN";
    EXPECT_EQ(mkl_get_max_threads(), kCallerOverride)
        << "and nothing on the way out, an unwind included";
    EXPECT_EQ(mkl_set_num_threads_local(0), kCallerOverride);

    mkl_set_num_threads_local(entry);
}

#endif // !defined(__APPLE__)

#if defined(__APPLE__)

class InertiaQueryFaultGuard {
  public:
    explicit InertiaQueryFaultGuard(int rc) {
        hven::linear::detail::testing::InertiaQueryFaultInjector::injected_rc = rc;
        hven::linear::detail::testing::InertiaQueryFaultInjector::active = true;
    }
    ~InertiaQueryFaultGuard() {
        hven::linear::detail::testing::InertiaQueryFaultInjector::active = false;
    }

    InertiaQueryFaultGuard(const InertiaQueryFaultGuard &) = delete;
    InertiaQueryFaultGuard &operator=(const InertiaQueryFaultGuard &) = delete;
};

// The Accelerate kQueryFailed test the frozen contract's fabrication fix
// exists to cover: a query that ran and failed leaves its counts INVALID and
// never zero-filled, because a zero-filled triple reads exactly like a real
// one. Unlike the MKL
// test above, this injection is faithful in every scenario -- see
// hven/detail/linear/fault_injection.h -- because SparseGetInertia is a
// side-effect-free query against an ALREADY-successful factorization: the
// factorization itself is real, only the query's return code is injected.
TEST(AccelerateInertiaQueryFaultInjection, QueryFailureReportsKQueryFailedWithInvalidCounts) {
    SymmetricFactor factor{SymmetricFactor::Options{}};
    const SpMatRM A = upper_csr(spd3());
    factor.analyze(A);
    const auto outcome = factor.factorize(A);
    ASSERT_EQ(outcome.status, FactorizeOutcome::Status::kOk);
    ASSERT_EQ(outcome.inertia.state, InertiaEvidence::State::kObserved)
        << "the real, uninjected factorize() must succeed first";

    InertiaEvidence evidence;
    {
        InertiaQueryFaultGuard guard(/*rc=*/-1);
        evidence = factor.inertia();
    }

    EXPECT_EQ(evidence.state, InertiaEvidence::State::kQueryFailed);
    EXPECT_EQ(evidence.positive, -1);
    EXPECT_EQ(evidence.negative, -1);
    EXPECT_EQ(evidence.zero, -1);
    EXPECT_FALSE(evidence.perturbed_pivots.has_value())
        << "must stay absent, not zero-filled, alongside the failed query";

    // Distinguishable from a genuine (0, 0, dim) zero-everywhere class by
    // construction: re-querying with the injector off returns a real
    // observation from the same, still-valid factorization.
    const InertiaEvidence real = factor.inertia();
    EXPECT_EQ(real.state, InertiaEvidence::State::kObserved);
}

#endif // defined(__APPLE__)

} // namespace
