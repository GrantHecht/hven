// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_non_finite_values.cpp — no factorization is given a NaN or an infinite entry: every door
// of SymmetricFactor (sparse, dense, retake, equilibrated) and of DenseSymmetricFactor refuses
// one by status, and what the refusal leaves behind: no solve, no inertia, the epoch, the counters
// and handles shared earlier. Then the analysis that analyze() of such a matrix leaves owed.

#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <hven/core/errors.h>
#include <hven/detail/linear/non_finite_values.h>
#include <hven/linear/dense_symmetric_factor.h>
#include <hven/linear/symmetric_factor.h>

namespace hven::linear {
namespace {

using Options = SymmetricFactor::Options;
using Status = FactorizeOutcome::Status;
using State = InertiaEvidence::State;

constexpr double kInf = std::numeric_limits<double>::infinity();
const double kBad[] = {std::numeric_limits<double>::quiet_NaN(), kInf, -kInf};

constexpr Index kOrder = 4;

// Upper triangle of a tridiagonal positive definite matrix, every entry of the band stored.
SpMatRM matrix(double diagonal = 2.0) {
    std::vector<Eigen::Triplet<double>> t;
    for (int i = 0; i < kOrder; ++i) {
        t.emplace_back(i, i, diagonal);
        if (i + 1 < kOrder) {
            t.emplace_back(i, i + 1, -1.0);
        }
    }
    SpMatRM A(kOrder, kOrder);
    A.setFromTriplets(t.begin(), t.end());
    A.makeCompressed();
    return A;
}

// Stored values: (0,0) (0,1) (1,1) (1,2) (2,2) (2,3) (3,3). Diagonal first, last; off it: 1, 5.
constexpr Index kPositions[] = {0, 6, 1, 5};

SpMatRM with(Index position, double value) {
    SpMatRM A = matrix();
    A.valuePtr()[position] = value;
    return A;
}

enum class Arm { kSparse, kDenseFallback, kDenseReport };

Options options(Arm arm) {
    Options o;
    if (arm != Arm::kSparse) {
        o.dense_policy = DensePolicy::kAlways;
        o.dense_singular_policy = arm == Arm::kDenseReport ? DenseSingularPolicy::kReport
                                                           : DenseSingularPolicy::kSparseFallback;
    }
    return o;
}

const char *name(Arm arm) {
    return arm == Arm::kSparse ? "sparse" : arm == Arm::kDenseReport ? "report" : "fallback";
}

Vec solution(const SymmetricFactor &f) {
    const Vec b = Vec::LinSpaced(kOrder, 1.0, 4.0);
    Vec x(kOrder);
    f.solve(b, x);
    return x;
}

bool same_bits(const Vec &a, const Vec &b) {
    return a.size() == b.size() &&
           std::memcmp(a.data(), b.data(), static_cast<std::size_t>(a.size()) * sizeof(double)) ==
               0;
}

void expect_refused(const FactorizeOutcome &o, FactorArm arm) {
    EXPECT_EQ(o.status, Status::kBackendError);
    EXPECT_EQ(o.backend_code, detail::kNonFiniteValues);
    EXPECT_EQ(o.arm, arm);
    EXPECT_EQ(o.inertia.state, State::kUnavailable);
    EXPECT_FALSE(o.inertia.numerically_singular);
}

// Nothing of the engine answers.
void expect_no_answer(SymmetricFactor &f) {
    const Vec b = Vec::Ones(kOrder);
    Vec x(kOrder);
    EXPECT_THROW(f.solve(b, x), std::logic_error);
    for (const auto phase :
         {SymmetricFactor::SolvePhase::kForward, SymmetricFactor::SolvePhase::kDiagonal,
          SymmetricFactor::SolvePhase::kBackward}) {
        EXPECT_THROW(f.solve_partial(phase, b, x), std::logic_error);
    }
    EXPECT_FALSE(f.supports_partial_solve());
    EXPECT_EQ(f.inertia().state, State::kUnavailable);
    EXPECT_THROW(f.share(), std::logic_error);
}

TEST(NonFiniteValues, FactorizeRefusesEachValueAtEachPlaceOnEachArm) {
    for (const Arm arm : {Arm::kSparse, Arm::kDenseFallback, Arm::kDenseReport}) {
        for (const double bad : kBad) {
            for (const Index position : kPositions) {
                SCOPED_TRACE(std::string(name(arm)) + ", value " + std::to_string(bad) +
                             ", position " + std::to_string(position));
                SymmetricFactor f(options(arm));
                f.analyze(matrix());
                ASSERT_EQ(f.factorize(matrix()).status, Status::kOk);
                const Vec before = solution(f);
                const std::uint64_t epoch = f.epoch();
                const std::uint64_t session = f.session_id();
                const SymmetricFactor::Counters counts = f.counters();

                expect_refused(f.factorize(with(position, bad)),
                               arm == Arm::kSparse ? FactorArm::kSparse : FactorArm::kDense);
                expect_no_answer(f);
                EXPECT_EQ(f.epoch(), epoch);
                EXPECT_EQ(f.session_id(), session);
                EXPECT_EQ(f.counters().analyze_count, counts.analyze_count);
                EXPECT_EQ(f.counters().factorize_count, counts.factorize_count);
                EXPECT_EQ(f.counters().dense_fallback_count, counts.dense_fallback_count);
                EXPECT_EQ(f.counters().dense_singular_count, counts.dense_singular_count);

                // Not remembered: the next finite matrix is factorized, and as before.
                ASSERT_EQ(f.factorize(matrix()).status, Status::kOk);
                EXPECT_EQ(f.epoch(), epoch + 1);
                EXPECT_TRUE(same_bits(solution(f), before));
            }
        }
    }
}

TEST(NonFiniteValues, TheRetakeOnThePlatformRefuses) {
    for (const double bad : kBad) {
        for (const Index position : kPositions) {
            SymmetricFactor f(options(Arm::kDenseReport));
            f.analyze(matrix());
            ASSERT_EQ(f.factorize(matrix()).status, Status::kOk);
            expect_refused(f.retake_on_platform(with(position, bad)), FactorArm::kSparse);
            expect_no_answer(f);
            EXPECT_EQ(f.counters().dense_retake_count, 0);
            EXPECT_EQ(f.counters().dense_fallback_count, 0);
            ASSERT_EQ(f.retake_on_platform(matrix()).status, Status::kOk);
            EXPECT_TRUE(solution(f).allFinite());
        }
    }
}

// A finite matrix and a finite scale whose product is not finite: only a test made after the
// scaling sees it. The entry that overflows is the first, the last, or off the diagonal.
TEST(NonFiniteValues, AnOverflowMadeByTheScaleIsRefused) {
    const double big = std::ldexp(1.0, 600);
    for (const auto &[i, j] : {std::pair<Index, Index>{0, 0}, {3, 3}, {0, 1}, {2, 3}}) {
        SCOPED_TRACE(std::to_string(i) + ", " + std::to_string(j));
        SymmetricFactor f(options(Arm::kDenseReport));
        f.analyze(matrix());
        ASSERT_EQ(f.factorize(matrix()).status, Status::kOk);
        Vec d = Vec::Ones(kOrder);
        d(i) = big;
        d(j) = i == j ? big : std::ldexp(1.0, 500);
        SpMatRM A = matrix();
        if (i != j) {
            // The diagonal products stay finite, so the entry (i, j) is the only one.
            A.coeffRef(i, i) = std::ldexp(1.0, -300);
            A.coeffRef(j, j) = std::ldexp(1.0, -300);
        }
        expect_refused(f.factorize_equilibrated(A, kOrder, d.data(), 1e-8), FactorArm::kDense);
        expect_no_answer(f);
        EXPECT_EQ(f.counters().dense_shift_refactor_count, 0);
        // A matrix whose own entry is not finite is refused on this path too.
        const Vec one = Vec::Ones(kOrder);
        expect_refused(f.factorize_equilibrated(with(6, kInf), kOrder, one.data(), 1e-8),
                       FactorArm::kDense);
        EXPECT_EQ(f.factorize_equilibrated(matrix(), kOrder, one.data(), 1e-8).status, Status::kOk);
        EXPECT_EQ(f.counters().dense_shift_refactor_count, 1);
    }
}

TEST(NonFiniteValues, AHandleSharedEarlierKeepsItsOwnFactorizationOnTheSparseArm) {
    SymmetricFactor f(options(Arm::kSparse));
    f.analyze(matrix());
    ASSERT_EQ(f.factorize(matrix()).status, Status::kOk);
    const Vec before = solution(f);
    const auto handle = f.share();
    expect_refused(f.factorize(with(1, kInf)), FactorArm::kSparse);
    expect_no_answer(f);

    const Vec b = Vec::LinSpaced(kOrder, 1.0, 4.0);
    Vec x(kOrder);
    handle->solve(b, x);
    EXPECT_TRUE(same_bits(x, before));
    // What the handle is current with is the factorization it was emitted for.
    EXPECT_EQ(handle->epoch(), f.epoch());
    const SymmetricFactor adopted = SymmetricFactor::adopt(handle);
    EXPECT_TRUE(same_bits(solution(adopted), before));

    // The next factorization is another one, and the handle's epoch says so.
    ASSERT_EQ(f.factorize(matrix(3.0)).status, Status::kOk);
    EXPECT_NE(handle->epoch(), f.epoch());
}

TEST(NonFiniteValues, AHandleOnADenseSessionThrowsAfterARefusal) {
    SymmetricFactor f(options(Arm::kDenseReport));
    f.analyze(matrix());
    ASSERT_EQ(f.factorize(matrix()).status, Status::kOk);
    const auto handle = f.share();
    expect_refused(f.factorize(with(1, kInf)), FactorArm::kDense);
    const Vec b = Vec::Ones(kOrder);
    Vec x(kOrder);
    EXPECT_THROW(handle->solve(b, x), hven::BackendError);
    EXPECT_EQ(handle->inertia().state, State::kUnavailable);
}

std::string solve_refusal(const SymmetricFactor &f) {
    try {
        (void)solution(f);
    } catch (const std::logic_error &e) {
        return e.what();
    }
    return "";
}

// Two reasons share one state of the engine: another epoch than the handle's, and a refused matrix.
// Each is named as itself, also when the other came before it.
TEST(NonFiniteValues, ARefusedMatrixAndAnotherEpochAreToldApart) {
    const char *const kValues = "NaN or an infinite entry";
    SymmetricFactor f(options(Arm::kSparse));
    f.analyze(matrix());
    ASSERT_EQ(f.factorize(matrix()).status, Status::kOk);
    const auto handle = f.share();
    ASSERT_EQ(f.factorize(matrix(3.0)).status, Status::kOk);

    SymmetricFactor adopted = SymmetricFactor::adopt(handle);
    const std::string epoch = solve_refusal(adopted);
    ASSERT_NE(epoch, "");
    EXPECT_EQ(epoch.find(kValues), std::string::npos) << epoch;

    expect_refused(adopted.factorize(with(1, kInf)), FactorArm::kSparse);
    const std::string values = solve_refusal(adopted);
    EXPECT_NE(values.find(kValues), std::string::npos) << values;

    ASSERT_EQ(adopted.factorize(matrix()).status, Status::kOk);
    EXPECT_EQ(solve_refusal(adopted), "");
}

// analyze() of a non-finite matrix takes the pattern; the first finite factorize() analyzes with
// its own values and is, bit for bit, what a fresh engine computes.
TEST(NonFiniteValues, AnAnalysisIsOwedUntilAFiniteMatrixArrives) {
    for (const double bad : kBad) {
        SymmetricFactor fresh(options(Arm::kSparse));
        fresh.analyze(matrix());
        const FactorizeOutcome expected = fresh.factorize(matrix());
        ASSERT_EQ(expected.status, Status::kOk);

        SymmetricFactor f(options(Arm::kSparse));
        f.analyze(with(1, bad));
        EXPECT_EQ(f.counters().analyze_count, 0);
        expect_no_answer(f);
        expect_refused(f.factorize(with(1, bad)), FactorArm::kSparse);
        expect_no_answer(f);
        // Asked again: still owed.
        f.analyze(with(6, bad));
        EXPECT_EQ(f.counters().analyze_count, 0);
        expect_no_answer(f);
        expect_refused(f.factorize(with(6, bad)), FactorArm::kSparse);
        EXPECT_EQ(f.counters().analyze_count, 0);
        EXPECT_EQ(f.counters().factorize_count, 0);
        EXPECT_EQ(f.epoch(), 0u);

        // The pattern was taken: another one is refused as ever.
        SpMatRM diagonal(kOrder, kOrder);
        diagonal.setIdentity();
        diagonal.makeCompressed();
        EXPECT_THROW(f.factorize(diagonal), std::invalid_argument);

        const FactorizeOutcome out = f.factorize(matrix());
        ASSERT_EQ(out.status, Status::kOk);
        EXPECT_EQ(f.counters().analyze_count, 1);
        EXPECT_EQ(f.counters().factorize_count, 1);
        EXPECT_EQ(f.epoch(), 1u);
        EXPECT_EQ(out.inertia.state, expected.inertia.state);
        EXPECT_EQ(out.inertia.positive, expected.inertia.positive);
        EXPECT_EQ(out.inertia.negative, expected.inertia.negative);
        EXPECT_TRUE(same_bits(solution(f), solution(fresh)));

        // Paid once.
        ASSERT_EQ(f.factorize(matrix(3.0)).status, Status::kOk);
        EXPECT_EQ(f.counters().analyze_count, 1);
    }
}

// On an engine with a history the epoch runs on, the older handle keeps its session.
TEST(NonFiniteValues, AnOwedAnalysisLeavesTheOlderSessionAlone) {
    SymmetricFactor f(options(Arm::kSparse));
    f.analyze(matrix());
    ASSERT_EQ(f.factorize(matrix()).status, Status::kOk);
    const Vec before = solution(f);
    const auto handle = f.share();
    f.analyze(with(0, kInf));
    expect_no_answer(f);
    EXPECT_NE(f.session_id(), handle->session_id());
    EXPECT_EQ(f.epoch(), 1u);
    ASSERT_EQ(f.factorize(matrix(3.0)).status, Status::kOk);
    EXPECT_NE(f.session_id(), handle->session_id());
    EXPECT_EQ(f.epoch(), 2u);
    const Vec b = Vec::LinSpaced(kOrder, 1.0, 4.0);
    Vec x(kOrder);
    handle->solve(b, x);
    EXPECT_TRUE(same_bits(x, before));
}

// An analysis is owed only after analyze() of a non-finite matrix: neither a refused factorize()
// nor an adopted handle leaves one.
TEST(NonFiniteValues, NothingElseIsTakenForAnOwedAnalysis) {
    SymmetricFactor f(options(Arm::kSparse));
    f.analyze(matrix());
    expect_refused(f.factorize(with(1, kInf)), FactorArm::kSparse);
    ASSERT_EQ(f.factorize(matrix()).status, Status::kOk);
    EXPECT_EQ(f.counters().analyze_count, 1);

    const auto handle = f.share();
    ASSERT_EQ(f.factorize(matrix(3.0)).status, Status::kOk);
    SymmetricFactor adopted = SymmetricFactor::adopt(handle);
    ASSERT_EQ(adopted.factorize(matrix()).status, Status::kOk);
    EXPECT_EQ(adopted.counters().analyze_count, 0);
}

// The dense arm's analysis reads no values: nothing is owed.
TEST(NonFiniteValues, TheDenseAnalysisIsDoneAtOnce) {
    SymmetricFactor f(options(Arm::kDenseReport));
    f.analyze(with(1, kInf));
    EXPECT_EQ(f.counters().analyze_count, 1);
    expect_no_answer(f);
    ASSERT_EQ(f.factorize(matrix()).status, Status::kOk);
    EXPECT_EQ(f.counters().analyze_count, 1);
}

TEST(NonFiniteValues, TheDenseFactorReportsThemAsSingular) {
    const Mat upper(matrix());
    const Mat good = upper.selfadjointView<Eigen::Upper>();
    for (const Triangle triangle : {Triangle::kUpper, Triangle::kLower}) {
        for (const double bad : kBad) {
            for (const auto &[i, j] :
                 {std::pair<Index, Index>{0, 0}, {3, 3}, {1, 0}, {3, 2}, {3, 0}}) {
                DenseSymmetricFactor f;
                f.factorize(good, triangle);
                ASSERT_TRUE(f.factorized());
                Mat A = good;
                (triangle == Triangle::kLower ? A(i, j) : A(j, i)) = bad;
                EXPECT_EQ(f.try_factorize(A, triangle), DenseFactorizeOutcome::kExactlySingular);
                EXPECT_FALSE(f.factorized());
                EXPECT_FALSE(f.block_evidence().has_value());
                Vec x(kOrder);
                EXPECT_THROW(f.solve(Vec::Ones(kOrder), x), std::logic_error);
                try {
                    f.factorize(A, triangle);
                    ADD_FAILURE() << "expected an exception";
                } catch (const hven::BackendError &e) {
                    EXPECT_NE(std::string(e.what()).find("NaN or an infinite entry"),
                              std::string::npos)
                        << e.what();
                }
                // The other triangle is not read.
                if (i != j) {
                    Mat other = good;
                    (triangle == Triangle::kLower ? other(j, i) : other(i, j)) = bad;
                    EXPECT_EQ(f.try_factorize(other, triangle), DenseFactorizeOutcome::kOk);
                }
            }
        }
    }
}

} // namespace
} // namespace hven::linear
