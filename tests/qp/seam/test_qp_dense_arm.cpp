// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// THE WALK UNDER THE DENSE ARM. Two behavioural facts the dense arm
// changes, pinned so they are tested rather than merely argued:
//
//   1. A K0 Pardiso perturbs (the walk reads kSuspect) is read kOk by the dense arm, which has
//      no perturbation mechanism; QpCounters::diagnostics.inertia_suspect_verdicts moves
//      accordingly.
//   2. The mu = 0 re-read of a kWrong verdict (QpEngine::reread_wrong_inertia). On Pardiso a
//      near-singular mu-free face reads kSuspect and R-C' asks for a confirming read at the
//      pass's mu; the dense arm reads a trusted verdict directly (or, on an exactly singular
//      face, falls back to Pardiso and reads exactly what it reads today). Both arms' outcome
//      and dep_inertia_reread_flips are pinned.
//
// NO FIRING FIXTURE for the dense R-C' flip itself: a dense-taken kOk at mu = 0 that flips a
// kWrong WITHOUT the confirming read at the pass's mu (design section 5.3) is not reached by either
// fixture below -- the saddle's kWrong stands and the singular PSD face's re-reads behave as
// pinned. That path is argued, not tested here; its first observation is the per-cell
// dep_inertia_reread_flips census (kNever vs kAlways).
//
// In hven_qp_walk_seam_tests for the D4QP dump fixtures; the wound-seam fixtures at the end arm the
// dense-solve wound seam (DenseSolveFaultInjector).

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <random>
#include <string>
#include <vector>

#include <Eigen/Eigenvalues>
#include <gtest/gtest.h>

#include <hven/detail/kkt/kkt_assembly.h>
#include <hven/detail/kkt/kkt_factor.h>
#include <hven/detail/linear/dense_session.h>
#include <hven/detail/linear/fault_injection.h>
#include <hven/detail/qp/ssn/ssn_engine.h>
#include <hven/detail/qp/walk/bordered_eqp.h>
#include <hven/detail/qp/walk/eqp_solve.h>
#include <hven/detail/qp/walk/walk_engine.h>

#include "qp/support/portable_status.h"
#include "qp/support/qp_dump.h"
#include "qp/support/qp_engine_test_access.h"
#include "support/route_reference.h"

namespace {

using namespace hven;
using namespace hven::detail;
using hven::linear::DensePolicy;
using hven::linear::FactorArm;
using hven::linear::InertiaEvidence;

double objective(const QpProblem &qp, const Vec &x) {
    return 0.5 * x.dot(qp.H.selfadjointView<Eigen::Upper>() * x) + qp.g.dot(x);
}

// H = [[1, 1, 0], [1, h, 0], [0, 0, 1]], g = -1, x2 = 0, box [-1, 1]^3, with
// h = 1e-10 - delta + 1/(1 + delta) for the default primal regularization delta = 1e-8: K0's
// leading block [[1 + delta, 1], [1, h + delta]] has a second pivot of 1e-10 after the first is
// eliminated. MEASURED: Pardiso perturbs it (perturbed_pivots 1, counts 3/1) at 1e-9 . 1e-14,
// and leaves an isolated diagonal pivot down to 1e-24 unperturbed; Bunch-Kaufman takes it with
// the same counts. 1e-10 is six orders above roundoff, so the dense read is decidable.
QpProblem tiny_pivot_qp() {
    QpProblem qp;
    const double delta = 1e-8;
    Eigen::MatrixXd Hd = Eigen::MatrixXd::Zero(3, 3);
    Hd(0, 0) = 1.0;
    Hd(0, 1) = 1.0;
    Hd(1, 1) = 1e-10 - delta + 1.0 / (1.0 + delta);
    Hd(2, 2) = 1.0;
    qp.H = Hd.triangularView<Eigen::Upper>().toDenseMatrix().sparseView();
    qp.g = Vec::Constant(3, -1.0);
    Eigen::MatrixXd Aed(1, 3);
    Aed << 0, 0, 1;
    qp.Ae = Aed.sparseView();
    qp.be = Vec::Constant(1, 0.0);
    qp.Ai.resize(0, 3);
    qp.bi = Vec(0);
    qp.lower = Vec::Constant(3, -1.0);
    qp.upper = Vec::Constant(3, 1.0);
    return qp;
}

// Every SQP factor built by sqp_kkt_options reports under a dense policy, and only
// there (the factor layer refuses kReport under kNever).
TEST(QpDenseArm, SqpKktOptionsReportUnderADensePolicyOnly) {
    using hven::linear::DenseSingularPolicy;
    EXPECT_EQ(sqp_kkt_options(0, DensePolicy::kNever).dense_singular_policy,
              DenseSingularPolicy::kSparseFallback);
    EXPECT_EQ(sqp_kkt_options(0, DensePolicy::kAlways).dense_singular_policy,
              DenseSingularPolicy::kReport);
    EXPECT_EQ(sqp_kkt_options(0, DensePolicy::kAuto).dense_singular_policy,
              DenseSingularPolicy::kReport);
}

SpMatRM upper_of(const Eigen::MatrixXd &m) {
    SpMatRM A = m.triangularView<Eigen::Upper>().toDenseMatrix().sparseView();
    for (Index i = 0; i < m.rows(); ++i) {
        A.coeffRef(i, i) += 0.0; // every diagonal stored
    }
    A.makeCompressed();
    return A;
}

// THE HS90 ROW (HS90 factorization 5, eqp site, mu = 0): a working row 1.5e-17 x e_2
// against an rhs of -0.13. Raw, it reads singular to working precision; equilibrated, the row is
// a unit row and the matrix is well conditioned -- singular by SCALE only, so the detector (the
// dense gate) does not flag it: the raw factor answers, exactly (the row's huge multiplier is
// the system's own answer). Under DN-1d this was the response's first fixture.
TEST(QpDenseArm, TheHs90RowIsSingularOnlyByScaleAndIsNotFlagged) {
    Eigen::MatrixXd m = Eigen::MatrixXd::Zero(3, 3);
    m(0, 0) = m(1, 1) = 2.00000001;
    m(1, 2) = m(2, 1) = -0x1.14b1907515e67p-56;
    const SpMatRM K = upper_of(m);
    KktFactor dense(0, DensePolicy::kAlways);
    Index dense_count = 0;
    Index flagged = 0;
    Index refactors = 0;
    Index retakes = 0;
    hven::linear::FactorizeOutcome cd;
    {
        const DenseTallyScope tally(dense, dense_count, flagged, refactors, retakes);
        cd = factorize_checked(dense, K, DenseShiftSite{2});
    }
    EXPECT_FALSE(dense.dense_shifted);
    EXPECT_FALSE(cd.inertia.numerically_singular);
    EXPECT_FALSE(cd.inertia.perturbed_pivots.has_value());
    EXPECT_EQ(dense_count, 1);
    EXPECT_EQ(flagged, 0);
    EXPECT_EQ(refactors, 0);
    EXPECT_EQ(retakes, 0);
    // Screened, raw-flagged, cleared by the equilibrated re-estimate.
    EXPECT_EQ(dense.factor.counters().dense_condition_estimate_count, 1);
    EXPECT_EQ(dense.factor.counters().dense_equilibrated_estimate_count, 1);
    Vec rhs(3);
    rhs << 0.0, -0x1.fb815d5e24b25p-53, -0x1.0a2549bd45f2fp-3;
    const Vec y = solve_vec(dense, rhs);
    ASSERT_TRUE(y.allFinite());
    EXPECT_LE(std::abs(y(0)), 1e-12);
    Vec acc;
    const double k_norm = symmetric_inf_norm(K, nullptr, acc);
    Vec r;
    EXPECT_LE(dense_backward_error(K, k_norm, rhs, y, r), 1e-15);
}

// Two identical working rows at mu = 0: K is exactly singular whatever its scaling.
SpMatRM duplicated_rows_kkt() {
    Eigen::MatrixXd m = Eigen::MatrixXd::Zero(4, 4);
    m(0, 0) = m(1, 1) = 2.0;
    m(0, 2) = m(2, 0) = m(0, 3) = m(3, 0) = 1.0;
    m(1, 2) = m(2, 1) = m(1, 3) = m(3, 1) = 1.0;
    return upper_of(m);
}

// THE SITE RESPONSE on a K singular whatever its scaling (two identical working rows): it is
// factored equilibrated and shifted; kNever never responds.
TEST(QpDenseArm, FactorizeCheckedShiftsAFlaggedFactor) {
    const SpMatRM K = duplicated_rows_kkt();
    const DenseShiftSite site{2};

    KktFactor sparse(0, DensePolicy::kNever);
    (void)factorize_checked(sparse, K, site);
    EXPECT_FALSE(sparse.dense_shifted);
    EXPECT_EQ(sparse.dense_scale.size(), 0);

    KktFactor dense(0, DensePolicy::kAlways);
    Index dense_count = 0;
    Index flagged = 0;
    Index refactors = 0;
    Index retakes = 0;
    hven::linear::FactorizeOutcome cd;
    {
        const DenseTallyScope tally(dense, dense_count, flagged, refactors, retakes);
        cd = factorize_checked(dense, K, site);
    }
    EXPECT_TRUE(dense.dense_shifted);
    EXPECT_EQ(dense.dense_scale.size(), 4);
    EXPECT_EQ(cd.arm, FactorArm::kDense);
    ASSERT_TRUE(cd.inertia.perturbed_pivots.has_value());
    EXPECT_FALSE(cd.inertia.numerically_singular);
    EXPECT_EQ(inertia_verdict(cd.inertia, 2, 2), InertiaVerdict::kSuspect);
    EXPECT_EQ(dense_count, 2); // the flagged factorization and its shifted refactor
    EXPECT_EQ(flagged, 1);
    EXPECT_EQ(refactors, 1);
    EXPECT_EQ(retakes, 0);
    Vec rhs(4);
    rhs << 1.0, -1.0, 0.5, 0.5; // consistent: the rows agree
    Vec y = solve_vec(dense, rhs);
    (void)refine_shifted_solve(K, rhs, dense, y);
    EXPECT_TRUE(y.allFinite());
    EXPECT_FALSE(shifted_solve_refused(K, rhs, dense, y));

    // The next factorization of a healthy K clears the response.
    const SpMatRM I3 = upper_of(Eigen::MatrixXd::Identity(4, 4));
    KktFactor again(0, DensePolicy::kAlways);
    (void)factorize_checked(again, K, site);
    ASSERT_TRUE(again.dense_shifted);
    (void)factorize_checked(again, I3, site);
    EXPECT_FALSE(again.dense_shifted);
    EXPECT_EQ(again.dense_scale.size(), 0);
}

// A THROW BEFORE THE NEXT FACTORIZATION (analyze()'s input check) leaves the shifted numerics
// solvable, so it leaves the marker that describes them set: the marker may over-claim, never
// under-claim.
TEST(QpDenseArm, AThrowBeforeTheNextFactorizationKeepsTheShiftMarker) {
    const SpMatRM K = duplicated_rows_kkt();
    KktFactor k(0, DensePolicy::kAlways);
    (void)factorize_checked(k, K, DenseShiftSite{2});
    ASSERT_TRUE(k.dense_shifted);
    // A new pattern with an entry below the diagonal: analyze() refuses it.
    SpMatRM bad = upper_of(Eigen::MatrixXd::Identity(4, 4));
    bad.coeffRef(2, 0) = 1.0;
    bad.makeCompressed();
    EXPECT_THROW((void)factorize_checked(k, bad, DenseShiftSite{2}), std::invalid_argument);
    EXPECT_TRUE(solve_vec(k, Vec::Ones(4)).allFinite()); // still solvable
    EXPECT_TRUE(k.dense_shifted);
    EXPECT_EQ(k.dense_scale.size(), 4);
}

// A THROW FROM THE FIRST EQUILIBRATED ATTEMPT leaves the marker set: it is raised before that
// attempt, so a throw from it or from the retake never leaves shifted numerics unmarked. [[1, 1],
// [1, 1]] is exactly singular (flagged); a shift site claiming 3 primal rows on a 2x2 K is
// refused by factorize_equilibrated itself.
TEST(QpDenseArm, AThrowFromTheFirstEquilibratedAttemptLeavesTheShiftMarkerSet) {
    const SpMatRM K = upper_of(Eigen::MatrixXd::Ones(2, 2));
    KktFactor k(0, DensePolicy::kAlways);
    EXPECT_FALSE(k.dense_shifted);
    EXPECT_THROW((void)factorize_checked(k, K, DenseShiftSite{3}), std::invalid_argument);
    EXPECT_TRUE(k.dense_shifted);
    EXPECT_EQ(k.dense_scale.size(), 2);
}

// Ruiz on the upper triangle: rows of max 4 and 1/4 scale to max 1; a zero row keeps 1.
TEST(QpDenseArm, EquilibrationScaleBalancesRowsAndKeepsZeroRows) {
    Eigen::MatrixXd m = Eigen::MatrixXd::Zero(3, 3);
    m(0, 0) = 4.0;
    m(1, 1) = 0.25;
    const Vec d = equilibration_scale(upper_of(m));
    EXPECT_EQ(d(0), 0.5);
    EXPECT_EQ(d(1), 2.0);
    EXPECT_EQ(d(2), 1.0);
}

// THE SCALE'S CAP (dense_session.h kRuizScaleCap = 2^511). A row on the diagonal alone needs
// d = |a|^(-1/2), exact for these powers of four: 2^-1020 keeps its 2^510, and 2^-1022, whose
// scale is the cap itself, is left at 1 as a zero row is, like every smaller one.
TEST(QpDenseArm, ARowAtTheScaleCapIsLeftUnscaled) {
    const auto scale_of = [](double a) {
        Eigen::MatrixXd m = Eigen::MatrixXd::Zero(2, 2);
        m(0, 0) = 1.0;
        m(1, 1) = a;
        const Vec d = equilibration_scale(upper_of(m));
        EXPECT_EQ(d(0), 1.0);
        return d(1);
    };
    EXPECT_EQ(scale_of(0x1p-1018), 0x1p509);
    EXPECT_EQ(scale_of(-0x1p-1020), 0x1p510);
    EXPECT_EQ(scale_of(0x1p-1022), 1.0);
    EXPECT_EQ(scale_of(1e-310), 1.0);
    EXPECT_EQ(scale_of(0x1p-1074), 1.0);
    EXPECT_EQ(scale_of(0.0), 1.0);
}

// THE CAP HOLDS IN EVERY SWEEP, not only at the end: a line that runs away must not disturb its
// neighbour. The second line is coupled to a unit line by 2^-400, so its scale still moves in the
// last sweep; the first line has one entry, 2^-1074, which couples it to the second. The second
// line's scale is the one it has when that entry is zero. Capped only after the last sweep, the
// first scale becomes infinite in the fifth, the second line's largest scaled entry with it, and
// that line is no longer scaled.
TEST(QpDenseArm, ALineAtTheCapDoesNotStopItsNeighboursScaling) {
    const auto scales = [](double coupling) {
        Eigen::MatrixXd m = Eigen::MatrixXd::Zero(3, 3);
        m(0, 1) = coupling;
        m(1, 2) = 0x1p-400;
        m(2, 2) = 1.0;
        return equilibration_scale(upper_of(m));
    };
    const Vec d = scales(0x1p-1074);
    const Vec without = scales(0.0);
    EXPECT_EQ(d(0), 1.0);
    EXPECT_EQ(d(1), without(1));
    EXPECT_EQ(d(2), without(2));
    // The premise: five sweeps are not enough for the second line (its scale halves its distance
    // to 2^400, in the exponent, with each of the eight).
    EXPECT_GT(d(1), 0x1p395);
}

// The published sweep without a cap, written out: the scale a matrix must keep, bit for bit, while
// no entry of it reaches the cap in any sweep (`largest` reports the largest it took).
Vec uncapped_scale(const SpMatRM &A, double &largest) {
    const Index n = A.rows();
    Vec d = Vec::Ones(n);
    largest = 1.0;
    for (int sweep = 0; sweep < 8; ++sweep) {
        Vec r = Vec::Zero(n);
        for (Index i = 0; i < n; ++i) {
            for (SpMatRM::InnerIterator e(A, i); e; ++e) {
                const Index j = e.col();
                const double w = std::abs(e.value()) * d(i) * d(j);
                r(i) = std::max(r(i), w);
                r(j) = std::max(r(j), w);
            }
        }
        double dev = 0.0;
        for (Index i = 0; i < n; ++i) {
            if (r(i) > 0.0 && std::isfinite(r(i))) {
                dev = std::max(dev, std::abs(1.0 - r(i)));
                d(i) /= std::sqrt(r(i));
                largest = std::max(largest, d(i));
            }
        }
        if (dev <= 0.05) {
            break;
        }
    }
    return d;
}

// Over random symmetric matrices of order 1 to 7 with magnitudes from the whole double range:
// below the cap the scale is the uncapped one bit for bit, and on every matrix each scale is
// positive, finite and below the cap, and the product of any two is finite.
TEST(QpDenseArm, TheCapChangesOnlyMatricesThatReachItAndKeepsEveryProductFinite) {
    std::mt19937_64 gen(20261223);
    int kept = 0;
    int capped = 0;
    for (int trial = 0; trial < 4000; ++trial) {
        const Index n = 1 + static_cast<Index>(gen() % 7);
        const int span = trial % 2 == 0 ? 40 : 320;
        Eigen::MatrixXd m = Eigen::MatrixXd::Zero(n, n);
        for (Index i = 0; i < n; ++i) {
            for (Index j = i; j < n; ++j) {
                if (gen() % 2 == 0) {
                    const int e = static_cast<int>(gen() % static_cast<unsigned>(2 * span)) - span;
                    m(i, j) = m(j, i) =
                        static_cast<double>(1 + gen() % 9) * std::pow(10.0, std::min(e, 300));
                }
            }
        }
        const SpMatRM A = upper_of(m);
        const Vec d = equilibration_scale(A);
        double largest = 0.0;
        const Vec free = uncapped_scale(A, largest);
        if (largest < hven::linear::detail::kRuizScaleCap) {
            ++kept;
            ASSERT_EQ(d, free) << "trial " << trial;
        } else {
            ++capped;
        }
        ASSERT_TRUE((d.array() > 0.0).all()) << "trial " << trial;
        ASSERT_LT(d.maxCoeff(), hven::linear::detail::kRuizScaleCap) << "trial " << trial;
        ASSERT_TRUE(std::isfinite(d.maxCoeff() * d.maxCoeff())) << "trial " << trial;
    }
    EXPECT_GT(kept, 1000);
    EXPECT_GT(capped, 100);
}

// TWO ROWS OF LARGEST ENTRY 1e-160, off the diagonal: uncapped, each needs a scale near 1e160,
// the product of the two overflows and the zero between them became NaN, so both shifted attempts
// were lost. Left unscaled, the rows are carried by the shift and the first attempt answers.
TEST(QpDenseArm, RowsWhoseScalesMultiplyToInfinityAreAnsweredByTheFirstShift) {
    for (const double t : {1e-160, 1e-200, 1e-300, 2.28e-312, 0x1p-1074, 0.0}) {
        SCOPED_TRACE(t);
        Eigen::MatrixXd m = Eigen::MatrixXd::Zero(4, 4);
        m(0, 0) = m(1, 1) = 1.0;
        m(0, 2) = m(2, 0) = m(1, 3) = m(3, 1) = t;
        const SpMatRM K = upper_of(m);
        KktFactor k(0, DensePolicy::kAlways);
        Index dense_count = 0, flagged = 0, refactors = 0, retakes = 0;
        hven::linear::FactorizeOutcome o;
        {
            const DenseTallyScope tally(k, dense_count, flagged, refactors, retakes);
            ASSERT_NO_THROW(o = factorize_checked(k, K, DenseShiftSite{2}));
        }
        EXPECT_TRUE(k.dense_shifted);
        EXPECT_EQ(o.arm, FactorArm::kDense);
        EXPECT_EQ(flagged, 1);
        EXPECT_EQ(refactors, 1);
        EXPECT_EQ(retakes, 0);
        EXPECT_EQ(o.inertia.positive, 2);
        EXPECT_EQ(o.inertia.negative, 2);
        Vec b(4);
        b << 1.0, -2.0, 0.0, 0.0;
        const Vec y = solve_vec(k, b);
        ASSERT_TRUE(y.allFinite());
        EXPECT_NEAR(y(0), 1.0, 1e-8);
        EXPECT_NEAR(y(1), -2.0, 1e-8);
        EXPECT_LE(y.tail(2).lpNorm<Eigen::Infinity>(), 1e-8);
    }
}

// diag(1, 1e-310): uncapped, the second scale is finite and its square is not, so both shifted
// attempts were lost and the platform retook the matrix. The first shifted attempt answers now.
TEST(QpDenseArm, ASubnormalDiagonalIsShiftedNotRetaken) {
    Eigen::MatrixXd m = Eigen::MatrixXd::Zero(2, 2);
    m(0, 0) = 1.0;
    m(1, 1) = 1e-310;
    KktFactor k(0, DensePolicy::kAlways);
    Index dense_count = 0, flagged = 0, refactors = 0, retakes = 0;
    {
        const DenseTallyScope tally(k, dense_count, flagged, refactors, retakes);
        (void)factorize_checked(k, upper_of(m), DenseShiftSite{2});
    }
    EXPECT_EQ(flagged, 1);
    EXPECT_EQ(refactors, 1);
    EXPECT_EQ(retakes, 0);
    const Vec y = solve_vec(k, Vec::Ones(2));
    EXPECT_NEAR(y(0), 1.0, 1e-8);
    EXPECT_EQ(y(1), 1.0 / kDenseEquilibratedShift);
}

// A SCALE NO FACTOR CAN BE TAKEN WITH IS A FAILED RESPONSE, NOT AN EXCEPTION: no attempt is made,
// the platform retakes the matrix, and the numerics are not marked shifted.
TEST(QpDenseArm, AnUnusableScaleGoesToThePlatformRetake) {
    const double inf = std::numeric_limits<double>::infinity();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const SpMatRM K = duplicated_rows_kkt();
    for (const double bad : {inf, nan, 0.0, -1.0}) {
        for (Index at = 0; at < 4; at += 3) {
            SCOPED_TRACE(bad);
            KktFactor k(0, DensePolicy::kAlways);
            k.factor.analyze(K);
            ASSERT_TRUE(k.factor.factorize(K).inertia.numerically_singular);
            Vec d = Vec::Ones(4);
            d(at) = bad;
            hven::linear::FactorizeOutcome o;
            ASSERT_NO_THROW(o = dense_shift_response(k, K, DenseShiftSite{2}, d));
            EXPECT_EQ(o.arm, FactorArm::kSparse);
            EXPECT_FALSE(k.dense_shifted);
            EXPECT_EQ(k.dense_scale.size(), 0);
            EXPECT_EQ(k.factor.counters().dense_shift_refactor_count, 0);
            EXPECT_EQ(k.factor.counters().dense_retake_count, 1);
        }
    }
}

// A scale that is finite and overflows in the product with K: the attempt is refused, which is not
// an exactly singular one. The original stays the one flagged factorization, and the platform
// retakes K.
TEST(QpDenseArm, AShiftedMatrixThatIsNotFiniteIsNotCountedAsSingular) {
    const SpMatRM K = duplicated_rows_kkt();
    KktFactor k(0, DensePolicy::kAlways);
    k.factor.analyze(K);
    ASSERT_TRUE(k.factor.factorize(K).inertia.numerically_singular);
    ASSERT_EQ(dense_response_tally(k).flagged, 1);
    const hven::linear::FactorizeOutcome o =
        dense_shift_response(k, K, DenseShiftSite{2}, Vec::Constant(4, 1e200));
    EXPECT_EQ(o.arm, FactorArm::kSparse);
    EXPECT_EQ(k.shifted_exact_singular, 0);
    EXPECT_EQ(dense_response_tally(k).flagged, 1);
    EXPECT_EQ(dense_response_tally(k).refactors, 0);
    EXPECT_EQ(dense_response_tally(k).retakes, 1);
}

// The one retry and the last resort. [[1, 1], [1, 1]] with n_primal = 1 is exactly singular; its
// equilibrated shift diag(+s, -s) has determinant -s^2, exactly zero in floating point at
// s = 2^-30 and taken at 256 s. With both shifted attempts read as singular
// (DenseFactorizeFaultInjector; the retake is the platform's own) the platform retakes.
TEST(QpDenseArm, FactorizeCheckedRetriesOnceThenRetakesOnThePlatform) {
    const DenseShiftSite site{1};
    Eigen::MatrixXd m = Eigen::MatrixXd::Ones(2, 2);
    {
        KktFactor k(0, DensePolicy::kAlways);
        Index dense_count = 0, flagged = 0, refactors = 0, retakes = 0;
        {
            const DenseTallyScope tally(k, dense_count, flagged, refactors, retakes);
            (void)factorize_checked(k, upper_of(m), site);
        }
        EXPECT_TRUE(k.dense_shifted);
        EXPECT_EQ(flagged, 1); // the original; the exactly singular first shift is a retry
        EXPECT_EQ(refactors, 2);
        EXPECT_EQ(k.shifted_exact_singular, 1);
        EXPECT_EQ(retakes, 0);
    }
    {
        using hven::linear::detail::testing::DenseFactorizeFaultInjector;
        KktFactor k(0, DensePolicy::kAlways);
        Index dense_count = 0, flagged = 0, refactors = 0, retakes = 0;
        hven::linear::FactorizeOutcome c;
        DenseFactorizeFaultInjector::pass = 1;
        DenseFactorizeFaultInjector::active = true;
        {
            const DenseTallyScope tally(k, dense_count, flagged, refactors, retakes);
            c = factorize_checked(k, upper_of(m), site);
        }
        DenseFactorizeFaultInjector::active = false;
        EXPECT_FALSE(k.dense_shifted);
        EXPECT_EQ(c.arm, FactorArm::kSparse);
        EXPECT_EQ(flagged, 1);
        EXPECT_EQ(refactors, 2);
        EXPECT_EQ(retakes, 1);
    }
}

// THE RETRY ON A REAL MATRIX: a shifted factor flagged again. K = diag(P1, P2), all primal, every
// row's largest entry exactly 1 (so D = I): P1 = [[1, 1], [1, 1]] is exactly singular; P2 =
// [[1, 1], [1, 1 - 2s + 2^-52]] at s = 2^-30 has an eigenvalue ~ -s, so P2 + sI keeps a pivot of
// 2^-52 (rcond ~ 5e-17: flagged, not exact) and P2 + 256 s I is taken.
TEST(QpDenseArm, TheRetryAnswersAShiftThatIsItselfFlagged) {
    const double s = kDenseEquilibratedShift;
    Eigen::MatrixXd m = Eigen::MatrixXd::Zero(4, 4);
    m.topLeftCorner(2, 2).setOnes();
    m(2, 2) = 1.0;
    m(2, 3) = m(3, 2) = 1.0;
    m(3, 3) = 1.0 - 2.0 * s + std::ldexp(1.0, -52);
    const SpMatRM K = upper_of(m);
    ASSERT_EQ(equilibration_scale(K), Vec::Ones(4));
    KktFactor k(0, DensePolicy::kAlways);
    Index dense_count = 0, flagged = 0, refactors = 0, retakes = 0;
    {
        const DenseTallyScope tally(k, dense_count, flagged, refactors, retakes);
        (void)factorize_checked(k, K, DenseShiftSite{4});
    }
    EXPECT_TRUE(k.dense_shifted);
    EXPECT_EQ(flagged, 1);
    EXPECT_EQ(refactors, 2);
    EXPECT_EQ(k.shifted_exact_singular, 0); // the first shift was flagged, not exactly singular
    EXPECT_EQ(retakes, 0);
    // One estimate: the exact singularity and the 256 s factor's D-ratio need none.
    EXPECT_EQ(k.factor.counters().dense_condition_estimate_count, 1);
}

// min 0.5 |x|^2 - x2 subject to rows of Ae at mu = 0, through solve_eqp on both arms.
QpProblem rows_qp(const Eigen::MatrixXd &Ae, const Vec &be, double h2) {
    QpProblem qp;
    Eigen::MatrixXd Hd = Eigen::MatrixXd::Identity(3, 3);
    Hd(2, 2) = h2;
    qp.H = Hd.sparseView();
    qp.g = Vec::Zero(3);
    qp.g(1) = -1.0;
    qp.Ae = Ae.sparseView();
    qp.be = be;
    qp.Ai.resize(0, 3);
    qp.bi = Vec(0);
    qp.lower = Vec::Constant(3, -10.0);
    qp.upper = Vec::Constant(3, 10.0);
    return qp;
}

// The rows x0 + x1 = 1 and t x2 = 0; the stored entries of the second row do not depend on t.
constexpr double kTinyRows[] = {1e-160, 1e-300, 2.28e-312, 0x1p-1074, 0.0};
QpProblem tiny_row_qp(double t) {
    Eigen::MatrixXd Ae(2, 3);
    Ae << 1.0, 1.0, 0.0, 0.0, 0.0, 1.0;
    QpProblem qp = rows_qp(Ae, (Vec(2) << 1.0, 0.0).finished(), 1.0);
    qp.Ae.coeffRef(1, 2) = t;
    qp.Ae.makeCompressed();
    return qp;
}
Vec tiny_row_answer() { return (Vec(3) << 0.0, 1.0, 0.0).finished(); }

struct EqpRun {
    EqpResult res;
    Index dense = 0;
    Index flagged = 0;
    Index refactors = 0;
    Index retakes = 0;
    InertiaVerdict verdict = InertiaVerdict::kWrong;
};

EqpRun eqp_on(DensePolicy policy, const QpProblem &qp, const QpOptions &opts) {
    KktFactor k(0, policy);
    EqpRun r;
    {
        const DenseTallyScope tally(k, r.dense, r.flagged, r.refactors, r.retakes);
        r.res = solve_eqp(qp, WorkingSet(3, 0), Vec::Zero(3), k, opts);
    }
    r.verdict = inertia_verdict(k.factor.inertia(), 3, qp.me());
    return r;
}

// A RANK-DEFICIENT WORKING SET at mu = 0: duplicated rows, consistent and inconsistent. The dense
// factor is flagged and shifted (its inertia reads kSuspect); the consistent answer solves K and is
// the sparse arm's. The inconsistent one misses its rows by O(1) with multipliers ~1/sigma: its
// backward error is ~sigma, inside the shifted gate (the dense gate; the earlier rho-based test
// refused it), and the walk's own row-residual check refuses it. Nothing reaches the platform.
TEST(QpDenseArm, ARankDeficientWorkingSetAtMuZeroIsShiftedAndVerified) {
    QpOptions opts;
    opts.dual_regularization = 0.0;
    Eigen::MatrixXd Ae(2, 3);
    Ae << 1.0, 1.0, 0.0, 1.0, 1.0, 0.0;
    {
        const QpProblem qp = rows_qp(Ae, Vec::Constant(2, 1.0), 1.0);
        const EqpRun s = eqp_on(DensePolicy::kNever, qp, opts);
        const EqpRun d = eqp_on(DensePolicy::kAlways, qp, opts);
        EXPECT_EQ(d.flagged, 1);
        EXPECT_EQ(d.refactors, 1);
        EXPECT_EQ(d.retakes, 0);
        EXPECT_EQ(d.verdict, InertiaVerdict::kSuspect);
        EXPECT_FALSE(d.res.shifted_refused);
        EXPECT_FALSE(d.res.residual_refused);
        EXPECT_NEAR(d.res.x(0) + d.res.x(1), 1.0, 1e-9);
        EXPECT_LE((d.res.x - s.res.x).lpNorm<Eigen::Infinity>(), 1e-6);
    }
    {
        Vec be(2);
        be << 1.0, 1.5;
        const QpProblem qp = rows_qp(Ae, be, 1.0);
        const EqpRun d = eqp_on(DensePolicy::kAlways, qp, opts);
        EXPECT_EQ(d.refactors, 1);
        EXPECT_EQ(d.retakes, 0);
        EXPECT_FALSE(d.res.shifted_refused);
        EXPECT_TRUE(d.res.residual_refused);
    }
}

// A ROW TOO SMALL TO SCALE BY, on every path that asks for the shift: x0 + x1 = 1 and t x2 = 0 at
// mu = 0, with t down to the smallest subnormal and zero. The row holds at every point, so the
// answer is the one of the first row alone, x = (0, 1, 0). The eliminated system (solve_eqp):
TEST(QpDenseArm, ATinyRowIsAnsweredOnTheEliminatedPath) {
    QpOptions opts;
    opts.dual_regularization = 0.0;
    for (const double t : kTinyRows) {
        SCOPED_TRACE(t);
        EqpRun d;
        ASSERT_NO_THROW(d = eqp_on(DensePolicy::kAlways, tiny_row_qp(t), opts));
        EXPECT_GE(d.refactors, 1);
        EXPECT_EQ(d.retakes, 0);
        ASSERT_TRUE(d.res.x.allFinite());
        EXPECT_LE((d.res.x - tiny_row_answer()).lpNorm<Eigen::Infinity>(), 1e-8);
    }
}

// the walk's bordered K0 (rebuild_k0):
TEST(QpDenseArm, ATinyRowIsAnsweredOnTheBorderedPath) {
    QpOptions o;
    o.dual_regularization = 0.0;
    o.working_set_algebra = QpWorkingSetAlgebra::kSchurBorder;
    for (const double t : kTinyRows) {
        SCOPED_TRACE(t);
        const QpEngine engine(o, 0, DensePolicy::kAlways, hven::detail::QpExperimental{});
        QpSolution s;
        ASSERT_NO_THROW(s = engine.solve(tiny_row_qp(t)));
        EXPECT_EQ(s.status, QpStatus::kOptimal);
        EXPECT_GE(s.counters.diagnostics.dense_singular_refactors, 1);
        EXPECT_EQ(s.counters.diagnostics.dense_platform_retakes, 0);
        EXPECT_LE((s.x - tiny_row_answer()).lpNorm<Eigen::Infinity>(), 1e-8);
    }
}

// and the semismooth engine's step and its deferred certification.
TEST(QpDenseArm, ATinyRowIsAnsweredOnTheSemismoothPaths) {
    QpOptions o;
    o.dual_regularization = 0.0;
    for (const double t : kTinyRows) {
        for (const bool deferred : {false, true}) {
            SCOPED_TRACE(::testing::Message() << t << " deferred " << deferred);
            SsnOptions so;
            so.defer_certification = deferred;
            SsnEngine engine(o, 0, DensePolicy::kAlways);
            SsnResult r;
            engine.solve(tiny_row_qp(t), SsnStart{}, so, &r);
            EXPECT_EQ(r.status, QpStatus::kOptimal) << r.escape_detail;
            const Index before = r.dense_singular_refactors;
            EXPECT_GE(before, 1);
            if (deferred) {
                EXPECT_TRUE(engine.finish_deferred_certification(&r)) << r.escape_detail;
                EXPECT_GT(r.dense_singular_refactors, before);
            }
            EXPECT_EQ(r.dense_platform_retakes, 0);
            EXPECT_LE((r.x - tiny_row_answer()).lpNorm<Eigen::Infinity>(), 1e-6);
        }
    }
}

// THE ACOPP30 SHAPE: a second row 1.76 x the first plus a 1e-16 perturbation, at mu = 0 -- a
// near-null pivot the pivot factorization takes. Flagged, shifted, and the sparse arm's answer.
TEST(QpDenseArm, ANearNullPivotIsShiftedToTheSparseAnswer) {
    QpOptions opts;
    opts.dual_regularization = 0.0;
    Eigen::MatrixXd Ae(2, 3);
    Ae << 1.0, 2.0, 0.0, 1.76, 3.52 + 1e-16 * 3.52, 0.0;
    Vec be(2);
    be << 1.0, 1.76;
    const QpProblem qp = rows_qp(Ae, be, 1.0);
    const EqpRun s = eqp_on(DensePolicy::kNever, qp, opts);
    const EqpRun d = eqp_on(DensePolicy::kAlways, qp, opts);
    EXPECT_EQ(d.refactors, 1);
    EXPECT_EQ(d.retakes, 0);
    EXPECT_LE(std::abs(d.res.x(0) + 2.0 * d.res.x(1) - 1.0), 1e-9);
    EXPECT_LE((d.res.x - s.res.x).lpNorm<Eigen::Infinity>(), 1e-6);
}

// AN EXACT-ZERO COLUMN: x3 has no curvature and no row, and the primal regularization is 0 --
// the dense arm reports it exactly singular and the shift recovers x3 = 0.
TEST(QpDenseArm, AnExactZeroColumnIsShiftedNotRetaken) {
    QpOptions opts;
    opts.primal_regularization = 0.0;
    opts.dual_regularization = 0.0;
    Eigen::MatrixXd Ae(1, 3);
    Ae << 1.0, 1.0, 0.0;
    const QpProblem qp = rows_qp(Ae, Vec::Constant(1, 1.0), 0.0);
    const EqpRun d = eqp_on(DensePolicy::kAlways, qp, opts);
    EXPECT_EQ(d.flagged, 1);
    EXPECT_EQ(d.refactors, 1);
    EXPECT_EQ(d.retakes, 0);
    EXPECT_NEAR(d.res.x(2), 0.0, 1e-12);
    EXPECT_NEAR(d.res.x(0) + d.res.x(1), 1.0, 1e-9);
}

// Badly scaled, well posed (curvature over 12 decades): never flagged, the sparse arm's answer.
TEST(QpDenseArm, ABadlyScaledWellPosedFaceIsNotFlagged) {
    QpOptions opts;
    Eigen::MatrixXd Ae(1, 3);
    Ae << 1.0, 1e-3, 1e3;
    QpProblem qp = rows_qp(Ae, Vec::Constant(1, 1.0), 1e6);
    Eigen::MatrixXd Hd = Eigen::MatrixXd::Identity(3, 3);
    Hd(0, 0) = 1e-6;
    Hd(2, 2) = 1e6;
    qp.H = Hd.sparseView();
    const EqpRun s = eqp_on(DensePolicy::kNever, qp, opts);
    const EqpRun d = eqp_on(DensePolicy::kAlways, qp, opts);
    EXPECT_EQ(d.flagged, 0);
    EXPECT_EQ(d.refactors, 0);
    EXPECT_LE((d.res.x - s.res.x).lpNorm<Eigen::Infinity>(),
              1e-8 * std::max(1.0, s.res.x.lpNorm<Eigen::Infinity>()));
}

TEST(QpDenseArm, APerturbedK0ReadsSuspectOnPardisoAndOkOnTheDenseArm) {
    const QpProblem qp = tiny_pivot_qp();
    // The premise, at the factor: the seed K0 is perturbed on the platform session and
    // dense-taken, unperturbed, on the dense arm, with the same sign counts.
    {
        QpOptions opts;
        WorkingSet ws(3, 0);
        const KktAssembly a = assemble_kkt_full(qp, ws, opts);
        KktFactor sparse(0, DensePolicy::kNever);
        KktFactor dense(0, DensePolicy::kAlways);
        const auto os = factorize_checked(sparse, a.K);
        const auto od = factorize_checked(dense, a.K);
        ASSERT_EQ(od.arm, FactorArm::kDense);
        ASSERT_FALSE(od.inertia.perturbed_pivots.has_value());
#ifndef __APPLE__
        ASSERT_TRUE(os.inertia.perturbed_pivots.has_value());
        ASSERT_GE(*os.inertia.perturbed_pivots, 1);
        EXPECT_EQ(inertia_verdict(os.inertia, 3, 1), InertiaVerdict::kSuspect);
#endif
        EXPECT_EQ(od.inertia.positive, 3);
        EXPECT_EQ(od.inertia.negative, 1);
#ifndef __APPLE__
        EXPECT_EQ(os.inertia.positive, 3);
        EXPECT_EQ(os.inertia.negative, 1);
#endif
        EXPECT_EQ(inertia_verdict(od.inertia, 3, 1), InertiaVerdict::kOk);
    }

    for (const auto algebra :
         {QpWorkingSetAlgebra::kSchurBorder, QpWorkingSetAlgebra::kRefactorize}) {
        SCOPED_TRACE(algebra == QpWorkingSetAlgebra::kSchurBorder ? "border" : "refactorize");
        QpOptions opts;
        opts.working_set_algebra = algebra;
        const QpEngine sparse_engine(opts, 0, DensePolicy::kNever, hven::detail::QpExperimental{});
        const QpEngine dense_engine(opts, 0, DensePolicy::kAlways, hven::detail::QpExperimental{});
        const QpSolution s = sparse_engine.solve(qp);
        const QpSolution d = dense_engine.solve(qp);
        EXPECT_EQ(static_cast<int>(s.status), static_cast<int>(QpStatus::kOptimal));
        EXPECT_EQ(static_cast<int>(d.status), static_cast<int>(QpStatus::kOptimal));
        EXPECT_NEAR(d.x(2), 0.0, 1e-12);
        EXPECT_NEAR(objective(qp, d.x), objective(qp, s.x), 1e-7);
#ifndef __APPLE__
        EXPECT_GE(s.counters.diagnostics.inertia_suspect_verdicts, 1);
#endif
        EXPECT_EQ(d.counters.diagnostics.inertia_suspect_verdicts, 0);
        EXPECT_EQ(d.counters.diagnostics.suspect_escalations, 0);
    }
}

// The mu = 0 re-read on a genuinely indefinite face (test_qp_anti_cycling_arm.cpp's
// AMuFreeSuspectReadDoesNotCertifyASaddle): the walk must leave the saddle on both arms. On
// Pardiso the mu-free read is a perturbed kSuspect that the confirming read refuses; on the
// dense arm it is a trusted kWrong or, on an exactly singular face, Pardiso's own kSuspect
// through the fallback. Either way the kWrong stands: no flip.
TEST(QpDenseArm, TheMuFreeRereadDoesNotCertifyASaddleOnEitherArm) {
    QpProblem qp;
    Eigen::MatrixXd Hd = Eigen::MatrixXd::Zero(4, 4);
    Hd(0, 0) = 0.75;
    Hd(0, 2) = -1.0;
    Hd(0, 3) = 0.5;
    Hd(1, 1) = 1.0;
    Hd(2, 2) = 1.0;
    Hd(2, 3) = -1.0;
    Hd(3, 3) = -1.0;
    qp.H = Hd.sparseView();
    qp.g = Vec::Zero(4);
    Eigen::MatrixXd Ae = Eigen::MatrixXd::Zero(1, 4);
    Ae(0, 0) = 1.0;
    Ae(0, 2) = -1.0;
    qp.Ae = Ae.sparseView();
    qp.be = Vec::Zero(1);
    qp.Ai.resize(0, 4);
    qp.bi = Vec(0);
    qp.lower = Vec::Constant(4, -1.0);
    qp.upper = Vec::Constant(4, 1.0);
    qp.lower(0) = 0.0;
    qp.upper(0) = 0.0;
    for (const DensePolicy policy : {DensePolicy::kNever, DensePolicy::kAlways}) {
        for (const auto algebra :
             {QpWorkingSetAlgebra::kRefactorize, QpWorkingSetAlgebra::kSchurBorder}) {
            SCOPED_TRACE(policy == DensePolicy::kAlways ? "dense" : "sparse");
            SCOPED_TRACE(algebra == QpWorkingSetAlgebra::kSchurBorder ? "border" : "refactorize");
            QpOptions o;
            o.max_iterations = 40;
            o.independent_working_set = true;
            o.working_set_algebra = algebra;
            const QpEngine engine(o, 0, policy, hven::detail::QpExperimental{});
            const QpSolution s = engine.solve(qp);
            EXPECT_EQ(static_cast<int>(s.status), static_cast<int>(QpStatus::kOptimal));
            EXPECT_NEAR(objective(qp, s.x), -0.5, 1e-12);
            EXPECT_NEAR(std::abs(s.x(3)), 1.0, 1e-12);
            EXPECT_EQ(s.counters.diagnostics.dep_inertia_rereads, 1);
            EXPECT_EQ(s.counters.diagnostics.dep_inertia_reread_flips, 0);
        }
    }
}

// The mu = 0 re-read on a singular PSD face (ACOPP57's primary QP at major 3,
// test_qp_anti_cycling_arm.cpp's AMuFreeInertiaReReadCertifiesTheSingularPsdFaceOfAcopp57):
// lambda_min(Z'HZ) = +3.0e-12. On Pardiso the mu-free read is kSuspect and is confirmed by a kOk
// read at the pass's mu, and the border path's kWrong flips. On the dense arm the border path's K0
// reads kOk in the first place. Both arms reach the optimum, and every re-read that happens
// flips.
TEST(QpDenseArm, TheMuFreeRereadCertifiesASingularPsdFaceOnBothArms) {
    const hven::test_support::QpDump d = hven::test_support::load_qp_dump(
        std::string(HVEN_QP_E2D4_FIXTURES) + "/ACOPP57_def-qp0.txt");
    for (const DensePolicy policy : {DensePolicy::kNever, DensePolicy::kAlways}) {
        for (const auto algebra :
             {QpWorkingSetAlgebra::kRefactorize, QpWorkingSetAlgebra::kSchurBorder}) {
            SCOPED_TRACE(policy == DensePolicy::kAlways ? "dense" : "sparse");
            SCOPED_TRACE(algebra == QpWorkingSetAlgebra::kSchurBorder ? "border" : "refactorize");
            QpOptions o = d.opts;
            o.working_set_algebra = algebra;
            const QpEngine engine(o, d.threads, policy, hven::detail::QpExperimental{});
            const QpSolution s = d.has_seed ? engine.solve(d.qp, d.seed, d.overrides)
                                            : engine.solve(d.qp, d.overrides);
#if HVEN_TEST_ROUTE_REFERENCE
            EXPECT_EQ(static_cast<int>(s.status), static_cast<int>(QpStatus::kOptimal));
#else
            // The PSD-singular face's label is the backend's inertia trust (the same fixture as
            // QpE2WorkingSet.AMuFreeInertiaReReadCertifies...): portable is a certified kOptimal
            // at the oracle objective or an honest exit.
            if (!hven::test_support::expect_portable_feasible_status(
                    s, std::string("acopp57_qp0_dense_arm_") +
                           (policy == DensePolicy::kAlways ? "dense_" : "sparse_") +
                           (algebra == QpWorkingSetAlgebra::kSchurBorder ? "border"
                                                                         : "refactorize"))) {
                continue;
            }
#endif
            EXPECT_LE(std::abs(hven::test_support::qp_dump_objective(d, s.x) - 0.243742606211),
                      1e-2 * 0.243742606211);
            EXPECT_EQ(s.counters.diagnostics.dep_inertia_reread_flips,
                      s.counters.diagnostics.dep_inertia_rereads);
#if HVEN_TEST_ROUTE_REFERENCE
            // MEASURED (reference build): on Pardiso the border path's K0 reads kWrong twice
            // and both re-reads flip; on the dense arm that K0 reads kOk and nothing is re-read.
            // The refactorize walk reads kOk on both arms.
            if (algebra == QpWorkingSetAlgebra::kSchurBorder && policy == DensePolicy::kNever) {
                EXPECT_GE(s.counters.diagnostics.dep_inertia_reread_flips, 1);
                EXPECT_GE(s.counters.diagnostics.inertia_wrong_verdicts, 1);
            } else {
                EXPECT_EQ(s.counters.diagnostics.dep_inertia_rereads, 0);
                EXPECT_EQ(s.counters.diagnostics.inertia_wrong_verdicts, 0);
            }
#endif
        }
    }
}

// THE ALLINITC SHAPE (SQP ALLINITC's mu-free systems, K11 -> 2.7e9 against a working
// row ~1.3e-8): H = [[2^31, -9.5], [-9.5, 13]], one row a e_1 with a = 2^-26, at mu = 0 -- the
// polish's own system. Singular to working precision raw, for SCALING only (D K D is well
// conditioned): the detector judges the equilibrated matrix (the dense gate) and does not flag it
// (the earlier rho-based test flagged and shifted it), and the raw factor answers the system it was
// handed. The reference is K's own solution in long double.
TEST(QpDenseArm, TheAllinitcShapeMuFreeSystemIsAnsweredOnTheDenseArm) {
    const double h11 = std::ldexp(1.0, 31);
    const double a = std::ldexp(1.0, -26);
    QpProblem qp;
    Eigen::MatrixXd Hd(2, 2);
    Hd << h11, -9.5, -9.5, 13.0;
    qp.H = Hd.triangularView<Eigen::Upper>().toDenseMatrix().sparseView();
    qp.g = Vec(2);
    qp.g << 19.0 - a, -26.0;
    Eigen::MatrixXd row(1, 2);
    row << a, 0.0;
    qp.Ae = row.sparseView();
    qp.be = Vec::Zero(1);
    qp.Ai.resize(0, 2);
    qp.bi = Vec(0);
    qp.lower = Vec::Constant(2, -10.0);
    qp.upper = Vec::Constant(2, 10.0);
    QpOptions opts;
    opts.dual_regularization = 0.0;

    KktFactor k(0, DensePolicy::kAlways);
    Index dense_count = 0, flagged = 0, refactors = 0, retakes = 0;
    EqpResult r;
    {
        const DenseTallyScope tally(k, dense_count, flagged, refactors, retakes);
        r = solve_eqp(qp, WorkingSet(2, 0), Vec::Zero(2), k, opts);
    }
    EXPECT_EQ(flagged, 0);
    EXPECT_EQ(refactors, 0);
    EXPECT_EQ(retakes, 0);
    EXPECT_FALSE(k.dense_shifted);
    EXPECT_EQ(k.factor.counters().dense_equilibrated_estimate_count, 1);
    EXPECT_EQ(inertia_verdict(k.factor.inertia(), 2, 1), InertiaVerdict::kOk);
    EXPECT_FALSE(r.shifted_refused);
    EXPECT_FALSE(r.residual_refused);

    // [[h11 + delta, -9.5, a], [-9.5, 13 + delta, 0], [a, 0, 0]] y = (-g1, -g2, 0).
    using LD = long double;
    const LD delta = opts.primal_regularization;
    const LD x2 = LD{26} / (LD{13} + delta);
    const LD lam = (-(LD{19} - LD{a}) + LD{9.5} * x2) / LD{a};
    EXPECT_LE(std::abs(r.x(0)), 1e-15);
    EXPECT_NEAR(r.x(1), static_cast<double>(x2), 1e-14);
    EXPECT_NEAR(r.lambda_e(0), static_cast<double>(lam), 1e-6);
}

// THE EQUILIBRATED MONITOR. diag(K_A, t B) with K_A = 2.7e9 and t = 1.234e-18,
// B = [[1, 0.7], [0.7, 0.49 (1 + 3e-8)]] (equilibrated near-null curvature ~8 sigma, so each
// refinement step contracts that component ~9x): ||rhs - K y||inf is the big row's roundoff floor
// from the first step on and stalls, refusing an answer whose equilibrated residual is still
// ~1e-3; ||D (rhs - K y)||inf keeps falling to roundoff. K is singular by scale only, so the
// detector no longer flags it (the dense gate): the response is applied here directly, as
// factorize_checked() applies it to a flagged K.
TEST(QpDenseArm, TheUnscaledMonitorStallsWhereTheEquilibratedOneConverges) {
    const double t = 1.234e-18;
    Eigen::MatrixXd m = Eigen::MatrixXd::Zero(3, 3);
    m(0, 0) = 2707302431.897003;
    m(1, 1) = t;
    m(1, 2) = m(2, 1) = 0.7 * t;
    m(2, 2) = 0.49 * t * (1.0 + 3e-8);
    Vec b(3);
    b << 27906.13193018271, 0.3 * std::sqrt(t), -0.1 * std::sqrt(t);
    const SpMatRM K = upper_of(m);
    KktFactor k(0, DensePolicy::kAlways);
    (void)factorize_checked(k, K, DenseShiftSite{3});
    ASSERT_FALSE(k.dense_shifted); // scale only: not flagged
    k.dense_scale = equilibration_scale(K);
    ASSERT_EQ(
        k.factor.factorize_equilibrated(K, 3, k.dense_scale.data(), kDenseEquilibratedShift).status,
        hven::linear::FactorizeOutcome::Status::kOk);
    k.dense_shifted = true;
    const Vec &d = k.dense_scale;
    const auto residual = [&](const Vec &y) {
        return Vec(b - K.selfadjointView<Eigen::Upper>() * y);
    };
    const auto rho = [&](const Vec &y) {
        return residual(y).cwiseProduct(d).lpNorm<Eigen::Infinity>() /
               b.cwiseProduct(d).lpNorm<Eigen::Infinity>();
    };
    const Vec y0 = solve_vec(k, b);
    // The premise: refinement monitored in ||.||inf stops above the tolerance.
    Vec yu = y0;
    double un = residual(yu).lpNorm<Eigen::Infinity>();
    for (Index step = 0; step < kEqpShiftRefineSteps; ++step) {
        const Vec cand = yu + solve_vec(k, residual(yu));
        const double cu = residual(cand).lpNorm<Eigen::Infinity>();
        if (!(cu < un)) {
            break;
        }
        yu = cand;
        un = cu;
    }
    EXPECT_GT(rho(yu), 1e-4);
    Vec y = y0;
    (void)refine_shifted_solve(K, b, k, y);
    EXPECT_LE(rho(y), kDenseShiftedBackwardErrorTol);
}

} // namespace

namespace {

// A NEARLY INCONSISTENT DUPLICATED ROW on a small right-hand side: x0 + x1 = 1e-3 and
// x0 + x1 = 1e-3 + 1e-9, g = (0, -1e-3, 0), at mu = 0. Every KKT matrix of the face is exactly
// singular, so the dense arm answers it equilibrated and shifted. The shifted answer meets each
// row to 5e-10 -- inside feas_tol = 1e-9 at the rows' unit scale. DN-1d's rho (the residual
// against the rhs, ~5e-7) refused it; its normwise backward error is ~sigma, inside
// kDenseShiftedBackwardErrorTol: the answer to a system within 1e-8 of K, as the platform
// session's perturbed pivots give, and used (the dense gate).
QpProblem near_inconsistent_qp() {
    Eigen::MatrixXd Ae(2, 3);
    Ae << 1.0, 1.0, 0.0, 1.0, 1.0, 0.0;
    Vec be(2);
    be << 1e-3, 1e-3 + 1e-9;
    QpProblem qp = rows_qp(Ae, be, 1.0);
    qp.g(1) = -1e-3;
    return qp;
}

QpOptions mu_free_opts() {
    QpOptions o;
    o.dual_regularization = 0.0;
    return o;
}

} // namespace

// The premise of the fixtures below, at solve_eqp: accepted by the backward-error gate, and
// every row met.
TEST(QpDenseArm, ANearlyInconsistentFaceIsAcceptedWithItsRowsMet) {
    const QpProblem qp = near_inconsistent_qp();
    const EqpRun d = eqp_on(DensePolicy::kAlways, qp, mu_free_opts());
    EXPECT_EQ(d.refactors, 1);
    EXPECT_EQ(d.retakes, 0);
    EXPECT_FALSE(d.res.shifted_refused);
    EXPECT_FALSE(d.res.residual_refused);
    ASSERT_TRUE(d.res.x.allFinite());
    const Vec r = qp.Ae * d.res.x - qp.be;
    EXPECT_LE(r.lpNorm<Eigen::Infinity>(), 1e-9);
}

// THE TERMINAL MU-FREE REFINEMENT adopts the shifted answer the gate accepts (DN-1d's rho refused
// it): its rows are met.
TEST(QpDenseArm, TheMuFreeTerminalRefinementAdoptsAnAcceptedShiftedAnswer) {
    const QpProblem qp = near_inconsistent_qp();
    const QpOptions opts; // the walk's options: refine_terminal_mu_free zeroes mu itself
    const QpEngine engine(opts, 0, DensePolicy::kAlways, hven::detail::QpExperimental{});
    const WorkingSet ws(3, 0);
    Vec x = Vec::Zero(3);
    Vec lambda_e = Vec::Zero(2);
    Vec lambda_i = Vec::Zero(0);
    Vec z = Vec::Zero(3);
    QpCounters counters;
    EXPECT_TRUE(QpEngineTestAccess::terminal_mu_free(engine, qp, ws, x, lambda_e, lambda_i, z,
                                                     counters, opts));
    EXPECT_LE((qp.Ae * x - qp.be).lpNorm<Eigen::Infinity>(), 1e-9);
    EXPECT_EQ(counters.diagnostics.dense_shifted_solve_refusals, 0);
    EXPECT_EQ(counters.diagnostics.terminal_mu_refine_rescues, 1);
}

// THE TERMINAL POLISH on the same face: the gate accepts the shifted answer (DN-1d's rho refused
// it), and the polish's own adoption test rejects it.
TEST(QpDenseArm, TheTerminalPolishJudgesAnAcceptedShiftedAnswerByItsOwnTest) {
    const QpProblem qp = near_inconsistent_qp();
    const QpOptions opts;
    const QpEngine engine(opts, 0, DensePolicy::kAlways, hven::detail::QpExperimental{});
    const WorkingSet ws(3, 0);
    Vec x = Vec::Zero(3);
    Vec lambda_e = Vec::Zero(2);
    Vec lambda_i = Vec::Zero(0);
    Vec z = Vec::Zero(3);
    QpCounters counters;
    EXPECT_FALSE(QpEngineTestAccess::terminal_polish(engine, qp, ws, x, lambda_e, lambda_i, z,
                                                     counters, opts));
    EXPECT_EQ(x, Vec::Zero(3));
    EXPECT_EQ(counters.diagnostics.dense_shifted_solve_refusals, 0);
    EXPECT_EQ(counters.diagnostics.terminal_polish_rejected, 1);
    EXPECT_EQ(counters.diagnostics.terminal_polish_adopted, 0);
}

// THE BORDER PATH ON THE SAME FACE (the walk's default algebra): K0 is the face's whole KKT
// matrix, exactly singular, so it holds shifted numerics. DN-1d's per-block rho refused the
// bordered answer (~5e-7) and the eliminated path's too, and the walk ended kNumericalError at the
// exhausted ladder. Its backward error is ~sigma (the dense gate): accepted on both algebras,
// nothing falls back, nothing is refused, and the walk ends where the sparse arm's does with the
// rows met.
TEST(QpDenseArm, AShiftedK0BorderAnswerOnANearlyInconsistentFaceIsUsed) {
    const QpProblem qp = near_inconsistent_qp();
    for (const auto algebra :
         {QpWorkingSetAlgebra::kSchurBorder, QpWorkingSetAlgebra::kRefactorize}) {
        SCOPED_TRACE(algebra == QpWorkingSetAlgebra::kSchurBorder ? "border" : "refactorize");
        QpOptions o = mu_free_opts();
        o.working_set_algebra = algebra;
        const QpEngine sparse_engine(o, 0, DensePolicy::kNever, hven::detail::QpExperimental{});
        const QpEngine dense_engine(o, 0, DensePolicy::kAlways, hven::detail::QpExperimental{});
        const QpSolution s = sparse_engine.solve(qp);
        const QpSolution d = dense_engine.solve(qp);
        EXPECT_EQ(s.counters.diagnostics.dense_shifted_solve_refusals, 0);
        EXPECT_EQ(d.counters.diagnostics.dense_platform_retakes, 0);
        EXPECT_EQ(d.counters.diagnostics.dense_shifted_k0_fallbacks, 0);
        EXPECT_EQ(d.counters.diagnostics.dense_shifted_solve_refusals, 0);
        EXPECT_EQ(d.counters.diagnostics.dense_shifted_terminations, 0);
        EXPECT_GE(d.counters.diagnostics.dense_singular_refactors, 1);
        EXPECT_EQ(static_cast<int>(d.status), static_cast<int>(QpStatus::kOptimal));
        EXPECT_EQ(static_cast<int>(d.status), static_cast<int>(s.status));
        EXPECT_LE((qp.Ae * d.x - qp.be).lpNorm<Eigen::Infinity>(), 1e-9);
    }
}

// THE BORDER PATH'S SHIFTED-K0 GATE, PASSING: a consistent duplicated row at mu = 0 makes K0
// exactly singular, so it holds shifted numerics; the bordered answer solves the unshifted
// bordered system, is used (the border path's refinement runs, nothing falls back), and is the
// sparse arm's answer.
TEST(QpDenseArm, AShiftedK0BorderAnswerMeetingRhoIsUsed) {
    Eigen::MatrixXd Ae(2, 3);
    Ae << 1.0, 1.0, 0.0, 1.0, 1.0, 0.0;
    const QpProblem qp = rows_qp(Ae, Vec::Constant(2, 1.0), 1.0);
    QpOptions o = mu_free_opts();
    o.working_set_algebra = QpWorkingSetAlgebra::kSchurBorder;
    const QpEngine sparse_engine(o, 0, DensePolicy::kNever, hven::detail::QpExperimental{});
    const QpEngine dense_engine(o, 0, DensePolicy::kAlways, hven::detail::QpExperimental{});
    const QpSolution s = sparse_engine.solve(qp);
    const QpSolution d = dense_engine.solve(qp);
    EXPECT_EQ(static_cast<int>(d.status), static_cast<int>(QpStatus::kOptimal));
    EXPECT_GE(d.counters.diagnostics.dense_singular_refactors, 1);
    EXPECT_EQ(d.counters.diagnostics.dense_platform_retakes, 0);
    EXPECT_GE(d.counters.diagnostics.border_refine_steps, 1);
    EXPECT_EQ(d.counters.diagnostics.dense_shifted_k0_fallbacks, 0);
    EXPECT_EQ(d.counters.diagnostics.dense_shifted_solve_refusals, 0);
    EXPECT_EQ(d.counters.diagnostics.eqp_residual_refusals, 0);
    EXPECT_NEAR(d.x(0) + d.x(1), 1.0, 1e-9);
    EXPECT_LE((d.x - s.x).lpNorm<Eigen::Infinity>(), 1e-6);
}

namespace {

// K0 = the free block of a QP with no rows (n0 = 3): [[1, 1, 0], [1, 1 - sigma, 0], [0, 0, 0]],
// sigma = kDenseEquilibratedShift. Ruiz leaves it unscaled (every nonzero row's max is 1); x3 is
// an exact zero column, so the factor is exactly singular and answered shifted; the leading block
// carries an eigenvalue ~ -sigma/2, which the +sigma shift turns into ~ +sigma/2. Along that
// eigenvector a step through the shifted factor maps the residual r to (1 - (-1)) r = 2r.
SpMatRM sign_flip_k0() {
    Eigen::MatrixXd m = Eigen::MatrixXd::Zero(3, 3);
    m(0, 0) = 1.0;
    m(0, 1) = m(1, 0) = 1.0;
    m(1, 1) = 1.0 - kDenseEquilibratedShift;
    return upper_of(m);
}

QpOptions no_reg_opts() {
    QpOptions o;
    o.primal_regularization = 0.0;
    o.dual_regularization = 0.0;
    return o;
}

} // namespace

// THE BORDER REFINEMENT'S FIRST STEP ON A SHIFTED K0 is kept only while its residual falls: from
// sol = 0 with rhs on the sign-flipped eigenvector, the step doubles the residual, so the answer
// stays where it was (and is the gated one). On an unshifted factor the step stays unconditional.
TEST(QpDenseArm, TheBorderRefinementKeepsAShiftedFirstStepOnlyWhileItFalls) {
    const SpMatRM K0 = sign_flip_k0();
    KktFactor k(0, DensePolicy::kAlways);
    (void)factorize_checked(k, K0, DenseShiftSite{3});
    ASSERT_TRUE(k.dense_shifted);
    const QpOptions opts = no_reg_opts();
    SchurComplement schur(k, opts);
    ASSERT_EQ(schur.dim(), 0);
    const Eigen::MatrixXd upper = Eigen::MatrixXd(K0);
    const Eigen::MatrixXd full = upper.selfadjointView<Eigen::Upper>();
    const Eigen::SelfAdjointEigenSolver<Eigen::MatrixXd> es(full);
    Index neg = 0;
    for (Index i = 1; i < 3; ++i) {
        if (es.eigenvalues()(i) < es.eigenvalues()(neg)) {
            neg = i;
        }
    }
    ASSERT_LT(es.eigenvalues()(neg), 0.0);
    const Vec rhs = es.eigenvectors().col(neg);
    const Vec sol = Vec::Zero(3);
    const std::vector<Vec> no_v;
    const std::vector<double> no_d;
    const auto res_inf = [&](const Vec &y) {
        return bordered_residual(K0, 3, no_v, no_d, rhs, y, opts).lpNorm<Eigen::Infinity>();
    };
    // The premise: the unconditional step doubles the residual.
    const Vec stepped = refine_bordered_solve(K0, 3, no_v, no_d, schur, rhs, sol, opts);
    ASSERT_GT(res_inf(stepped), 1.5 * res_inf(sol));
    Index steps = 0;
    const Vec kept = refine_bordered_solve_iterated(K0, 3, no_v, no_d, schur, rhs, sol, opts,
                                                    &steps, nullptr, nullptr, /*shifted_k0=*/true);
    EXPECT_EQ(kept, sol);
    EXPECT_EQ(steps, 1); // spent, not kept
    const Vec taken = refine_bordered_solve_iterated(K0, 3, no_v, no_d, schur, rhs, sol, opts,
                                                     &steps, nullptr, nullptr,
                                                     /*shifted_k0=*/false);
    EXPECT_EQ(taken, stepped);
}

// THE BORDERED BACKWARD ERROR, directly: one normwise backward error of the whole bordered system
// in D' = diag(D, 1) (the dense gate; the earlier test read two blocks against their own rhs).
// K0 = I (2x2), D = 0.5 I, one border e_1 with d = 0: K_b = [[1, 0, 1], [0, 1, 0], [1, 0, 0]], and
// D' K_b D' = [[0.25, 0, 0.5], [0, 0.25, 0], [0.5, 0, 0]] has ||.||inf = 0.75.
TEST(QpDenseArm, TheBorderedShiftedBackwardErrorIsTheWholeSystemsInTheShiftsMetric) {
    Eigen::MatrixXd m = Eigen::MatrixXd::Identity(2, 2);
    const SpMatRM K0 = upper_of(m);
    const std::vector<Vec> v{Vec::Unit(2, 0)};
    const std::vector<double> bd{0.0};
    const Vec scale = Vec::Constant(2, 0.5);
    // The exact answer of rhs = (b0, b1, c) is (c, b1, b0 - c).
    const auto exact = [](const Vec &rhs) {
        Vec y(3);
        y << rhs(2), rhs(1), rhs(0) - rhs(2);
        return y;
    };
    {
        Vec rhs(3);
        rhs << 1e6, 1e6, 1.0;
        Vec y = exact(rhs);
        EXPECT_LE(bordered_shifted_backward_error(K0, v, bd, rhs, y, scale), 1e-15);
        // A border-row miss of 1e-7 (y0 moves; K0's row 0 moves too): D' r = (0.5e-7, 0, 1e-7),
        // D'^-1 y = (2 (1 + 1e-7), 2e6, 1e6 - 1 - ...) -> ||.|| ~ 2e6, D' rhs = (5e5, 5e5, 1).
        y(0) += 1e-7;
        const double eta = bordered_shifted_backward_error(K0, v, bd, rhs, y, scale);
        EXPECT_NEAR(eta, 1e-7 / (0.75 * 2e6 + 5e5), 1e-16); // the residual carries 1e6 x eps
    }
    {
        // No borders: K0 alone in D's metric. rhs (2, 1), y = (2, 1 + 1e-6): D r = (0, 0.5e-6),
        // ||D K0 D|| = 0.25, ||D^-1 y|| = 4, ||D rhs|| = 1.
        const std::vector<Vec> none;
        const std::vector<double> nd;
        Vec rhs(2);
        rhs << 2.0, 1.0;
        Vec y = rhs;
        y(1) += 1e-6;
        EXPECT_NEAR(bordered_shifted_backward_error(K0, none, nd, rhs, y, scale),
                    0.5e-6 / (0.25 * 4.0 + 1.0), 1e-15);
        EXPECT_EQ(bordered_shifted_backward_error(K0, none, nd, Vec::Zero(2), Vec::Zero(2), scale),
                  0.0);
        y(0) = std::numeric_limits<double>::quiet_NaN();
        EXPECT_TRUE(std::isnan(bordered_shifted_backward_error(K0, none, nd, rhs, y, scale)));
    }
    EXPECT_THROW(
        (void)bordered_shifted_backward_error(K0, v, bd, Vec::Zero(3), Vec::Zero(3), Vec::Ones(3)),
        std::invalid_argument);
}

namespace {

// Two duplicated equality rows x0 + x1 = 1 (consistent: K0 exactly singular at mu = 0, so it
// holds shifted numerics) and one inequality row a'x <= b the walk borders in.
QpProblem rows_plus_ineq_qp(double a0, double a1, double b) {
    Eigen::MatrixXd Ae(2, 3);
    Ae << 1.0, 1.0, 0.0, 1.0, 1.0, 0.0;
    QpProblem qp = rows_qp(Ae, Vec::Constant(2, 1.0), 1.0);
    Eigen::MatrixXd Ai(1, 3);
    Ai << a0, a1, 0.0;
    qp.Ai = Ai.sparseView();
    qp.bi = Vec::Constant(1, b);
    return qp;
}

struct BorderRun {
    EqpResult res;
    Index ledger = 0;
    bool shifted = false;
    // The gate's reading on the first Schur solve (bordered_eqp.h's THE SHIFTED-K0 GATE).
    double eta = 0.0;
};

// solve_bordered_eqp through a shifted K0 built on no working rows, with row 0 of Ai and a pin of
// x2 at its upper bound bordered in (m = 2).
BorderRun border_with_live_borders(const QpProblem &qp) {
    const QpOptions o = mu_free_opts();
    const QpEngine engine(o, 0, DensePolicy::kAlways, hven::detail::QpExperimental{});
    BorderState border(0, DensePolicy::kAlways);
    QpCounters counters;
    const WorkingSet k0_ws(3, qp.mi());
    WorkingSet ws(3, qp.mi());
    ws.add_ineq(0);
    ws.bound_state()[2] = BoundState::kAtUpper;
    QpEngineTestAccess::build_border(engine, qp, k0_ws, ws, border, counters, o);
    BorderRun r;
    r.ledger = static_cast<Index>(border.ledger.size());
    r.shifted = border.kkt.dense_shifted;
    r.res = solve_bordered_eqp(qp, border.k0, border.k0_rows, *border.schur, border.ledger, ws,
                               Vec::Zero(3), o, &border.kkt.dense_scale);
    const Vec x0 = Vec::Zero(3);
    const BorderedSystem sys =
        build_bordered_system(qp, border.k0, border.k0_rows, border.ledger, ws, x0, o);
    const Vec sol = border.schur->solve(sys.rhs);
    r.eta = bordered_shifted_backward_error(border.k0.K, sys.border_v, sys.border_d, sys.rhs, sol,
                                            border.kkt.dense_scale);
    return r;
}

} // namespace

// THE BORDER GATE WITH LIVE BORDERS, PASSING: an independent inequality row x0 - x1 <= 0 and a
// pin, over a shifted K0; the bordered system is consistent and the answer is used.
TEST(QpDenseArm, AShiftedK0AnswerWithLiveBordersMeetingRhoIsUsed) {
    QpProblem qp = rows_plus_ineq_qp(1.0, -1.0, 0.0);
    qp.upper(2) = 0.25;
    const BorderRun r = border_with_live_borders(qp);
    ASSERT_TRUE(r.shifted);
    EXPECT_EQ(r.ledger, 2);
    EXPECT_FALSE(r.res.shifted_refused);
    EXPECT_FALSE(r.res.residual_refused);
    EXPECT_NEAR(r.res.x(0), 0.5, 1e-9);
    EXPECT_NEAR(r.res.x(1), 0.5, 1e-9);
    EXPECT_EQ(r.res.x(2), 0.25);
}

// THE BORDER GATE WITH LIVE BORDERS ON AN INCONSISTENT SYSTEM: the bordered inequality row
// x0 + x1 <= 1 - 1e-6, held at equality, contradicts the consistent duplicated rows K0 holds by
// 1e-6. DN-1d's per-block rho refused the answer; it is the shifted system's answer with backward
// error ~sigma, inside the gate (the dense gate), and the bordered residual check (the rows'
// 0.1 (1 + ||rhs||) scale) does not read a 1e-6 contradiction either: the answer is used.
TEST(QpDenseArm, AShiftedK0AnswerWithLiveBordersOnAnInconsistentSystemPassesTheGate) {
    QpProblem qp = rows_plus_ineq_qp(1.0, 1.0, 1.0 - 1e-6);
    qp.upper(2) = 0.25;
    const BorderRun r = border_with_live_borders(qp);
    ASSERT_TRUE(r.shifted);
    EXPECT_EQ(r.ledger, 2);
    EXPECT_LE(r.eta, kDenseShiftedBackwardErrorTol);
    EXPECT_FALSE(r.res.shifted_refused);
    EXPECT_FALSE(r.res.residual_refused);
}

// A TINY BORDER RHS NO LONGER REFUSES (DN-1d's per-block artifact): a feasible bordered row
// x0 - x1 <= 1e-10 (held at equality, consistent with the duplicated rows) beside a pin at 0, so
// the borders' own rhs is 1e-10. The border row's residual is the rounding of an O(1) sum,
// ~1e-16 -- DN-1d's border block read it against its own tiny rhs (~2e-6) and refused a correct
// answer. One backward error of the whole bordered system reads it at rounding: used.
TEST(QpDenseArm, ATinyBorderRhsDoesNotRefuseACorrectShiftedK0Answer) {
    QpProblem qp = rows_plus_ineq_qp(1.0, -1.0, 1e-10);
    qp.upper(2) = 0.0;
    const BorderRun r = border_with_live_borders(qp);
    ASSERT_TRUE(r.shifted);
    EXPECT_EQ(r.ledger, 2);
    EXPECT_LE(r.eta, kDenseShiftedBackwardErrorTol);
    EXPECT_FALSE(r.res.shifted_refused);
    EXPECT_FALSE(r.res.residual_refused);
}

// THE SAME-ROWS RULE: a shifted K0 reports every pivot perturbed, yet on the same working rows it
// is never rebuilt. The walk below runs several border passes on no working rows (the pin of x1
// arrives as a border); K0 is factored once.
TEST(QpDenseArm, AShiftedK0OnTheSameRowsIsFactoredOnce) {
    Eigen::MatrixXd Ae(2, 3);
    Ae << 1.0, 1.0, 0.0, 1.0, 1.0, 0.0;
    QpProblem qp = rows_qp(Ae, Vec::Constant(2, 1.0), 1.0);
    qp.upper(1) = 0.25;
    QpOptions o = mu_free_opts();
    o.working_set_algebra = QpWorkingSetAlgebra::kSchurBorder;
    const QpEngine engine(o, 0, DensePolicy::kAlways, hven::detail::QpExperimental{});
    const QpSolution d = engine.solve(qp);
    EXPECT_EQ(static_cast<int>(d.status), static_cast<int>(QpStatus::kOptimal));
    EXPECT_GE(d.counters.minor_iters, 2);
    EXPECT_GE(d.counters.diagnostics.border_refine_steps, 2);
    EXPECT_EQ(d.counters.diagnostics.dense_shifted_k0_fallbacks, 0);
    EXPECT_EQ(d.counters.diagnostics.dense_singular_refactors, 1);
    EXPECT_EQ(d.counters.factorizations, 1);
    EXPECT_NEAR(d.x(1), 0.25, 1e-12);
    EXPECT_NEAR(d.x(0), 0.75, 1e-9);
}

// THE VERDICT-SITE REFINEMENTS' REPLAY GATES. x2 is free, flat (H22 = 0, mu = 0) and in no row,
// so K's x2 row and column are exactly zero and its stationarity row g2 = -1e-6 is unanswerable:
// the shifted answer puts x2 at |g2|/sigma (the QP is unbounded along +x2 up to its 1e6 bound), on
// every refinement step alike, so neither the solve's own refinement nor its step keeps anything
// and the face row x0 + x1 = 1 is left open by its single shifted solve (~1e-9 against a target
// of ~1e-11 at feasibility_tol = 1e-15). One verdict-site step closes that row (the premise,
// checked below on the eliminated twin's own system). DN-1d's rho (~3e-7) refused the replay at
// both gates; its backward error is ~sigma (the dense gate), so both gates pass it and the
// verdict-site step is taken.
namespace {

QpProblem flat_free_variable_qp() {
    Eigen::MatrixXd Ae(1, 3);
    Ae << 1.0, 1.0, 0.0;
    QpProblem qp = rows_qp(Ae, Vec::Constant(1, 1.0), 0.0);
    qp.g << 0.0, -3.0, -1e-6;
    qp.lower = Vec::Constant(3, -1e6);
    qp.upper = Vec::Constant(3, 1e6);
    return qp;
}

QpOptions flat_free_variable_opts() {
    QpOptions o = mu_free_opts();
    o.primal_regularization = 0.0;
    o.feasibility_tol = 1e-15;
    return o;
}

} // namespace

TEST(QpDenseArm, TheVerdictRefinementsTakeAShiftedReplayTheGateAccepts) {
    const QpProblem qp = flat_free_variable_qp();
    const QpOptions o = flat_free_variable_opts();
    const QpEngine engine(mu_free_opts(), 0, DensePolicy::kAlways, hven::detail::QpExperimental{});
    const WorkingSet ws(3, 0);
    {
        // THE PREMISE, on the system the eliminated twin re-forms: the replay is refused, leaves
        // the row open, and one step through the same factor closes it.
        const KktAssembly a = assemble_kkt(qp, ws, o);
        ASSERT_EQ(a.K.rows(), 4);
        KktFactor k(0, DensePolicy::kAlways);
        factorize_checked(k, a.K, DenseShiftSite{3});
        ASSERT_TRUE(k.dense_shifted);
        Vec rhs(4);
        rhs << -qp.g(0), -qp.g(1), -qp.g(2), qp.be(0);
        Vec y = solve_vec(k, rhs);
        EXPECT_EQ(refine_shifted_solve(a.K, rhs, k, y), 1); // spent, and not kept
        EXPECT_LE(shifted_backward_error(a.K, rhs, k, y), kDenseShiftedBackwardErrorTol);
        // face_row_target at this point: its 1e-14 floor of row_scale = |row|_1 * xmag = 2 |x2|.
        const double row_target = 1e-14 * 2.0 * std::abs(y(2));
        EXPECT_GT(std::abs(y(0) + y(1) - 1.0), 10.0 * row_target);
        const Vec stepped = y + solve_vec(k, rhs - a.K.selfadjointView<Eigen::Upper>() * y);
        EXPECT_LT(std::abs(stepped(0) + stepped(1) - 1.0), row_target);
    }
    {
        Vec x = Vec::Zero(3);
        QpCounters counters;
        EXPECT_TRUE(QpEngineTestAccess::eliminated_verdict_refine(engine, qp, ws, x, counters, o));
        EXPECT_LE(std::abs(x(0) + x(1) - 1.0), 1e-12);
        EXPECT_GT(x(2), 0.0); // along the unbounded direction
        EXPECT_EQ(counters.diagnostics.dense_singular_refactors, 1);
        EXPECT_EQ(counters.diagnostics.verdict_refine_steps, 1);
    }
    {
        BorderState border(0, DensePolicy::kAlways);
        QpCounters counters;
        QpEngineTestAccess::build_border(engine, qp, ws, ws, border, counters, o);
        ASSERT_TRUE(border.kkt.dense_shifted);
        Vec x = Vec::Zero(3);
        EXPECT_TRUE(
            QpEngineTestAccess::border_verdict_refine(engine, qp, ws, x, border, counters, o));
        EXPECT_LE(std::abs(x(0) + x(1) - 1.0), 1e-12);
        EXPECT_GT(x(2), 0.0);
        EXPECT_EQ(counters.diagnostics.verdict_refine_steps, 1);
    }
}

// THE BORDER VERDICT GATE WITH LIVE BORDERS (m = 2). The bordered rows 3e-6 x1 + x2 <= 0.25 +
// 1e-3 (held at equality) and the pin x2 = 0.25 are nearly parallel, so the Schur complement is
// ill-conditioned (its guard is raised here). DN-1d's per-block rho read the FIRST Schur solve at
// ~1e-7 and refused it at the gate's placement (before refinement); its backward error is ~6e-11
// (the dense gate), so the first solve passes, and with large multipliers (g0 = g1 = 1e8) keeping
// the face rows open at the refinement's noise floor, the verdict step closes them and is taken
// (x0, x1 ~ -332, 333). The placement is no longer distinguishable on this fixture (registered).
TEST(QpDenseArm, TheBorderVerdictGatePassesALiveBorderReplayWithASmallBackwardError) {
    QpProblem qp = rows_plus_ineq_qp(0.0, 0.0, 0.25 + 1e-3);
    Eigen::MatrixXd Ai(1, 3);
    Ai << 0.0, 3e-6, 1.0;
    qp.Ai = Ai.sparseView();
    qp.g(0) = 1e8;
    qp.g(1) = 1e8;
    qp.upper(2) = 0.25;
    // The verdict step carries x0, x1 to about -332, 333; the box rule for face re-solves
    // (walk_engine.h) refuses a step past a free variable's bound, so their bounds are opened.
    for (Index i = 0; i < 2; ++i) {
        qp.lower(i) = -1e3;
        qp.upper(i) = 1e3;
    }
    QpOptions o = mu_free_opts();
    o.schur_condition_max = 1e16;
    o.feasibility_tol = 1e-15; // the face rows' target stays tight enough to leave the face open
    const QpEngine engine(o, 0, DensePolicy::kAlways, hven::detail::QpExperimental{});
    BorderState border(0, DensePolicy::kAlways);
    QpCounters counters;
    const WorkingSet k0_ws(3, qp.mi());
    WorkingSet ws(3, qp.mi());
    ws.add_ineq(0);
    ws.bound_state()[2] = BoundState::kAtUpper;
    QpEngineTestAccess::build_border(engine, qp, k0_ws, ws, border, counters, o);
    ASSERT_TRUE(border.kkt.dense_shifted);
    ASSERT_EQ(border.ledger.size(), 2U);
    Vec x = Vec::Zero(3);
    {
        // Both the first solve and the refined replay are inside the gate.
        const BorderedSystem sys =
            build_bordered_system(qp, border.k0, border.k0_rows, border.ledger, ws, x, o);
        const Vec first = border.schur->solve(sys.rhs);
        const Vec refined = refine_bordered_solve_iterated(
            border.k0.K, 3, sys.border_v, sys.border_d, *border.schur, sys.rhs, first, o, nullptr,
            nullptr, nullptr, true);
        const double eta_first = bordered_shifted_backward_error(
            border.k0.K, sys.border_v, sys.border_d, sys.rhs, first, border.kkt.dense_scale);
        const double eta_refined = bordered_shifted_backward_error(
            border.k0.K, sys.border_v, sys.border_d, sys.rhs, refined, border.kkt.dense_scale);
        EXPECT_LE(eta_first, kDenseShiftedBackwardErrorTol);
        EXPECT_LE(eta_refined, kDenseShiftedBackwardErrorTol);
    }
    EXPECT_TRUE(QpEngineTestAccess::border_verdict_refine(engine, qp, ws, x, border, counters, o));
    EXPECT_NEAR(x(2), 0.25, 1e-12);
    EXPECT_EQ(counters.diagnostics.verdict_refine_steps, 1);
    {
        // With the fixture's bounds of +-10 the same step is refused and x does not move.
        QpProblem boxed = qp;
        boxed.lower.head(2).setConstant(-10.0);
        boxed.upper.head(2).setConstant(10.0);
        Vec xb = Vec::Zero(3);
        QpCounters cb;
        EXPECT_FALSE(
            QpEngineTestAccess::border_verdict_refine(engine, boxed, ws, xb, border, cb, o));
        EXPECT_EQ(xb, Vec::Zero(3));
        EXPECT_EQ(cb.diagnostics.verdict_refine_steps, 0);
    }
}

// THE TERMINAL POLISH WHERE ITS ADOPTION TEST SUCCEEDS: the incumbent carries multipliers large
// enough that the polish's adoption test takes the shifted answer (checked directly). DN-1d's rho
// rejection kept it out; the backward-error gate accepts it (the dense gate), so it is adopted.
TEST(QpDenseArm, TheTerminalPolishAdoptsAnAcceptedShiftedAnswerWhereAdoptionSucceeds) {
    const QpProblem qp = near_inconsistent_qp();
    const QpOptions opts;
    const QpEngine engine(opts, 0, DensePolicy::kAlways, hven::detail::QpExperimental{});
    const WorkingSet ws(3, 0);
    const Vec x0 = Vec::Zero(3);
    const Vec le0 = Vec::Constant(2, 1e3);
    const Vec li0 = Vec::Zero(0);
    const Vec z0 = Vec::Zero(3);
    const EqpRun d = eqp_on(DensePolicy::kAlways, qp, mu_free_opts());
    ASSERT_FALSE(d.res.shifted_refused);
    ASSERT_TRUE(
        QpEngineTestAccess::polish_would_adopt(engine, qp, ws, d.res, x0, le0, li0, z0, opts));
    Vec x = x0;
    Vec lambda_e = le0;
    Vec lambda_i = li0;
    Vec z = z0;
    QpCounters counters;
    EXPECT_TRUE(QpEngineTestAccess::terminal_polish(engine, qp, ws, x, lambda_e, lambda_i, z,
                                                    counters, opts));
    EXPECT_LE((qp.Ae * x - qp.be).lpNorm<Eigen::Infinity>(), 1e-9);
    EXPECT_EQ(counters.diagnostics.dense_shifted_solve_refusals, 0);
    EXPECT_EQ(counters.diagnostics.terminal_polish_rejected, 0);
    EXPECT_EQ(counters.diagnostics.terminal_polish_adopted, 1);
}

// A NaN AT A NON-FIRST INDEX REFUSES (inf_norm.h): every gate and keep-while-falling monitor
// reads its residual NaN-sticky, so a NaN past element 0 -- in the middle, or last, past every
// packet width -- refuses or stops exactly as one in element 0 does. Sizes 9 and 17 put the last
// index in the scalar tail of the 2-, 4- and 8-lane reductions.
namespace {

constexpr Index kNanSizes[] = {9, 17};

std::vector<Index> nan_indices(Index n) { return {1, n / 2, n - 1}; }

// A factor of the diagonal 2*I on the platform session, whose sparse factor keeps a NaN where it
// was put; `shifted` marks it as dense shifted numerics with D = 1, which is all the shifted
// gates and refine_shifted_solve read.
KktFactor diagonal_factor(const SpMatRM &K, bool shifted) {
    KktFactor k(0, DensePolicy::kNever);
    (void)factorize_checked(k, K, DenseShiftSite{K.rows()});
    k.dense_shifted = shifted;
    k.dense_scale = shifted ? Vec(Vec::Ones(K.rows())) : Vec();
    return k;
}

} // namespace

TEST(QpNanGates, TheShiftedRatioReadsANonFirstNaNAndTheGateRefuses) {
    for (const Index n : kNanSizes) {
        const SpMatRM K = upper_of(2.0 * Eigen::MatrixXd::Identity(n, n));
        const KktFactor k = diagonal_factor(K, true);
        const Vec rhs = Vec::Constant(n, 2.0);
        ASSERT_EQ(shifted_backward_error(K, rhs, k, Vec::Ones(n)), 0.0);
        ASSERT_FALSE(shifted_solve_refused(K, rhs, k, Vec::Ones(n)));
        for (const Index j : nan_indices(n)) {
            Vec y = Vec::Ones(n);
            y(j) = std::numeric_limits<double>::quiet_NaN();
            EXPECT_TRUE(std::isnan(shifted_backward_error(K, rhs, k, y))) << n << " " << j;
            EXPECT_TRUE(shifted_solve_refused(K, rhs, k, y)) << n << " " << j;
        }
    }
}

TEST(QpNanGates, TheBorderedShiftedRatioReadsANonFirstNaN) {
    for (const Index n : kNanSizes) {
        const SpMatRM K0 = upper_of(Eigen::MatrixXd::Identity(n, n));
        const Vec scale = Vec::Constant(n, 0.5);
        const std::vector<Vec> none;
        const std::vector<double> nd;
        const std::vector<Vec> v{Vec::Unit(n, 0)};
        const std::vector<double> bd{0.0};
        Vec rhs = Vec::Constant(n, 1.0);
        ASSERT_EQ(bordered_shifted_backward_error(K0, none, nd, rhs, rhs, scale), 0.0);
        // With one border reading x0: rhs (1, ..., 1, c), exact answer (c, 1, ..., 1, 1 - c).
        Vec rhs_b(n + 1);
        rhs_b << rhs, 0.25;
        Vec exact_b(n + 1);
        exact_b << rhs, 0.75;
        exact_b(0) = 0.25;
        ASSERT_LE(bordered_shifted_backward_error(K0, v, bd, rhs_b, exact_b, scale), 1e-15);
        for (const Index j : nan_indices(n)) {
            Vec y = rhs;
            y(j) = std::numeric_limits<double>::quiet_NaN();
            EXPECT_TRUE(std::isnan(bordered_shifted_backward_error(K0, none, nd, rhs, y, scale)))
                << n << " " << j;
            Vec yb = exact_b;
            yb(j) = std::numeric_limits<double>::quiet_NaN();
            EXPECT_TRUE(std::isnan(bordered_shifted_backward_error(K0, v, bd, rhs_b, yb, scale)))
                << n << " " << j;
        }
        // The border block's own entry, last of all.
        Vec yb = exact_b;
        yb(n) = std::numeric_limits<double>::quiet_NaN();
        EXPECT_TRUE(std::isnan(bordered_shifted_backward_error(K0, v, bd, rhs_b, yb, scale)));
    }
}

TEST(QpNanGates, TheShiftedRefinementMonitorDoesNotFallToANonFirstNaN) {
    for (const Index n : kNanSizes) {
        const SpMatRM K = upper_of(2.0 * Eigen::MatrixXd::Identity(n, n));
        const KktFactor k = diagonal_factor(K, true);
        const Vec rhs = Vec::Constant(n, 2.0);
        {
            // The premise, finite: from 0.5 one step lands on the answer and is kept.
            Vec y = Vec::Constant(n, 0.5);
            EXPECT_EQ(refine_shifted_solve(K, rhs, k, y), 2);
            EXPECT_EQ(y, Vec::Ones(n));
        }
        for (const Index j : nan_indices(n)) {
            // The same start with a NaN at j: the residual reads NaN, so the first step's
            // candidate cannot read as falling and nothing is kept.
            Vec y0 = Vec::Constant(n, 0.5);
            y0(j) = std::numeric_limits<double>::quiet_NaN();
            Vec y = y0;
            EXPECT_EQ(refine_shifted_solve(K, rhs, k, y), 1) << n << " " << j;
            for (Index i = 0; i < n; ++i) {
                if (i != j) {
                    EXPECT_EQ(y(i), y0(i)) << n << " " << j << " " << i;
                }
            }
        }
    }
}

TEST(QpNanGates, TheUnregularizedPolishDoesNotFallToANonFirstNaN) {
    for (const Index n : kNanSizes) {
        KktAssembly a;
        a.K = upper_of(2.0 * Eigen::MatrixXd::Identity(n, n));
        a.rhs_shift = Vec::Zero(n);
        KktFactor k = diagonal_factor(a.K, false);
        QpOptions o;
        o.primal_regularization = 0.0;
        o.dual_regularization = 0.0;
        const Vec rhs0 = Vec::Constant(n, 2.0);
        {
            // The premise, finite: a 1e-8 miss is polished away.
            Vec y = Vec::Constant(n, 1.0 + 1e-8);
            EXPECT_GE(polish_eqp_core(a, rhs0, o, k, n, 0, kEqpPolishSteps, y), 1);
        }
        for (const Index j : nan_indices(n)) {
            Vec y0 = Vec::Constant(n, 1.0 + 1e-8);
            y0(j) = std::numeric_limits<double>::quiet_NaN();
            Vec y = y0;
            EXPECT_EQ(polish_eqp_core(a, rhs0, o, k, n, 0, kEqpPolishSteps, y), 0) << n << " " << j;
            for (Index i = 0; i < n; ++i) {
                if (i != j) {
                    EXPECT_EQ(y(i), y0(i)) << n << " " << j << " " << i;
                }
            }
        }
    }
}

TEST(QpNanGates, TheVerdictFaceMeasureKeepsANaNInALaterRow) {
    // Three equality rows x_i = 1; a NaN in x reaches only its own row's residual.
    const Eigen::MatrixXd Ae = Eigen::MatrixXd::Identity(3, 3);
    const QpProblem qp = rows_qp(Ae, Vec::Ones(3), 1.0);
    const QpOptions o;
    const QpEngine engine(o, 0, DensePolicy::kNever, hven::detail::QpExperimental{});
    const WorkingSet ws(3, qp.mi());
    ASSERT_EQ(QpEngineTestAccess::face_measure(engine, qp, ws, Vec::Ones(3), o), 0.0);
    for (const Index j : {1, 2}) {
        Vec x = Vec::Ones(3);
        x(j) = std::numeric_limits<double>::quiet_NaN();
        EXPECT_TRUE(std::isnan(QpEngineTestAccess::face_measure(engine, qp, ws, x, o))) << j;
    }
}

// ---------------------------------------------------------------------------
// THE SHIFTED GATES UNDER A WOUNDED FACTOR (the dense-solve wound seam). After the dense
// gate no correct shifted factorization's answer misses its backward error, so the refusal routes
// are reached through DenseSolveFaultInjector (hven/detail/linear/fault_injection.h): a wounded
// set of numerics answers every solve times `scale`, refinement solves included. A sign flip
// (the default) cannot be healed by keep-while-falling refinement; a wound 0 < scale < 2 is, which
// is what the placement fixture uses.
// ---------------------------------------------------------------------------

namespace {

using Wound = hven::linear::detail::testing::DenseSolveFaultInjector;

void arm_wound(int max_numerics, double scale = -1.0) {
    Wound::reset();
    Wound::max_numerics = max_numerics;
    Wound::scale = scale;
    Wound::active = true;
}

class QpDenseArmWound : public ::testing::Test {
  protected:
    void TearDown() override { Wound::reset(); }
};

// The consistent duplicated rows x0 + x1 = 1 (twice) at mu = 0: every KKT matrix of the face is
// exactly singular, so every dense factorization is a shift response.
QpProblem duplicated_consistent_qp() {
    Eigen::MatrixXd Ae(2, 3);
    Ae << 1.0, 1.0, 0.0, 1.0, 1.0, 0.0;
    return rows_qp(Ae, Vec::Constant(2, 1.0), 1.0);
}

} // namespace

// THE SEAM, at solve_eqp: a wounded shifted factor's answer is refused by the shifted gate (its
// refinement keeps nothing), and so by the residual check; a contracting wound is healed by the
// refinement and passes. Unwounded, the same answer passes.
TEST_F(QpDenseArmWound, AWoundedShiftedAnswerIsRefusedAndAContractingWoundIsHealed) {
    const QpProblem qp = duplicated_consistent_qp();
    {
        arm_wound(1);
        const EqpRun d = eqp_on(DensePolicy::kAlways, qp, mu_free_opts());
        EXPECT_EQ(d.refactors, 1);
        EXPECT_EQ(Wound::numerics_wounded, 1);
        EXPECT_GE(Wound::solves_wounded, 2); // the answer and the refinement it spent
        EXPECT_TRUE(d.res.shifted_refused);
        EXPECT_TRUE(d.res.residual_refused);
    }
    {
        arm_wound(1, 1.001);
        const EqpRun d = eqp_on(DensePolicy::kAlways, qp, mu_free_opts());
        EXPECT_EQ(Wound::numerics_wounded, 1);
        EXPECT_FALSE(d.res.shifted_refused);
        EXPECT_FALSE(d.res.residual_refused);
        EXPECT_NEAR(d.res.x(0) + d.res.x(1), 1.0, 1e-9);
    }
}

// THE WALK'S SHIFTED REFUSAL, ONE WOUND (kRefactorize, so every pass is the eliminated path): the
// refused pass takes one rung of the suspect ladder, the rung's refactorization is healthy, and the
// walk ends where the sparse arm's does.
TEST_F(QpDenseArmWound, AWalkRefusalTakesASuspectRungAndRecovers) {
    const QpProblem qp = duplicated_consistent_qp();
    QpOptions o = mu_free_opts();
    o.working_set_algebra = QpWorkingSetAlgebra::kRefactorize;
    const QpSolution s =
        QpEngine(o, 0, DensePolicy::kNever, hven::detail::QpExperimental{}).solve(qp);
    const QpSolution base =
        QpEngine(o, 0, DensePolicy::kAlways, hven::detail::QpExperimental{}).solve(qp);
    ASSERT_EQ(base.counters.diagnostics.dense_shifted_solve_refusals, 0);
    arm_wound(1);
    const QpSolution d =
        QpEngine(o, 0, DensePolicy::kAlways, hven::detail::QpExperimental{}).solve(qp);
    EXPECT_EQ(Wound::numerics_wounded, 1);
    EXPECT_EQ(d.counters.diagnostics.dense_shifted_solve_refusals, 1);
    EXPECT_EQ(d.counters.diagnostics.suspect_escalations,
              base.counters.diagnostics.suspect_escalations + 1);
    EXPECT_EQ(d.counters.diagnostics.dense_shifted_terminations, 0);
    EXPECT_EQ(static_cast<int>(d.status), static_cast<int>(QpStatus::kOptimal));
    EXPECT_LE((d.x - s.x).lpNorm<Eigen::Infinity>(), 1e-6);
}

// THE WALK'S SHIFTED REFUSAL, EVERY FACTOR WOUNDED: each refusal is a rung until the ladder is
// exhausted, and the refused shifted answer is then TERMINAL (no verified step exists):
// kNumericalError at the finite iterate the walk stands on, one dense_shifted_terminations.
TEST_F(QpDenseArmWound, AWalkRefusalAtTheExhaustedLadderIsTerminal) {
    const QpProblem qp = duplicated_consistent_qp();
    QpOptions o = mu_free_opts();
    o.working_set_algebra = QpWorkingSetAlgebra::kRefactorize;
    arm_wound(-1);
    const QpSolution d =
        QpEngine(o, 0, DensePolicy::kAlways, hven::detail::QpExperimental{}).solve(qp);
    EXPECT_EQ(static_cast<int>(d.status), static_cast<int>(QpStatus::kNumericalError));
    EXPECT_EQ(d.counters.diagnostics.dense_shifted_terminations, 1);
    EXPECT_EQ(d.counters.diagnostics.suspect_escalations, kMaxSuspectEscalations);
    EXPECT_EQ(d.counters.diagnostics.dense_shifted_solve_refusals, kMaxSuspectEscalations + 1);
    EXPECT_TRUE(d.x.allFinite());
}

// THE BORDER PATH'S SHIFTED-K0 FALLBACK: K0 (the face's whole KKT, shifted) is wounded; the
// bordered answer fails the gate and the pass takes the eliminated path, whose own factor is
// healthy. The same-rows rule keeps the wounded K0, so every border pass falls back; the walk ends
// where the sparse arm's does.
TEST_F(QpDenseArmWound, AWoundedShiftedK0FallsBackToTheEliminatedPath) {
    const QpProblem qp = duplicated_consistent_qp();
    QpOptions o = mu_free_opts();
    o.working_set_algebra = QpWorkingSetAlgebra::kSchurBorder;
    const QpSolution s =
        QpEngine(o, 0, DensePolicy::kNever, hven::detail::QpExperimental{}).solve(qp);
    arm_wound(1);
    const QpSolution d =
        QpEngine(o, 0, DensePolicy::kAlways, hven::detail::QpExperimental{}).solve(qp);
    EXPECT_EQ(Wound::numerics_wounded, 1);
    EXPECT_GE(d.counters.diagnostics.dense_shifted_k0_fallbacks, 1);
    EXPECT_EQ(d.counters.diagnostics.dense_shifted_solve_refusals,
              d.counters.diagnostics.dense_shifted_k0_fallbacks);
    EXPECT_EQ(d.counters.diagnostics.dense_shifted_terminations, 0);
    EXPECT_EQ(static_cast<int>(d.status), static_cast<int>(QpStatus::kOptimal));
    EXPECT_LE((d.x - s.x).lpNorm<Eigen::Infinity>(), 1e-6);
}

// A NAN K0 ANSWER UNDER THE BORDER STACK ENDS IN A STATUS, NEVER A THROW (TU-1 pilot, STEENBRC: a
// numerically singular sparse K0 overflowed to NaN under a live border, and MKL's LAPACKE NaN
// screens in the dense factor of C threw BackendError out of the SQP solve). The wound (scale NaN)
// poisons one set of K0 numerics from its `skip`-th dense solve on, so the sweep places the NaN at
// every solve the walk takes: the bordered answer (the screen on C's dsytrs, info -8), a border
// column (C itself non-finite: the screen on dsytrf, info -4), the eliminated twin. Every one is
// answered by the walk's own retreat -- the NaN-sticky residual refusal, or the rebuild a stack
// with no usable factorization asks for -- and the next K0 numerics are healthy, so the walk
// finishes at the unwounded answer.
TEST_F(QpDenseArmWound, ANanK0AnswerUnderBordersEndsInAStatusNotAThrow) {
    QpProblem qp;
    qp.H = Eigen::MatrixXd::Identity(3, 3).sparseView();
    qp.g = Vec::Zero(3);
    qp.g << 0.0, -1.0, -2.0;
    Eigen::MatrixXd Ae(1, 3);
    Ae << 1.0, 1.0, 1.0;
    qp.Ae = Ae.sparseView();
    qp.be = Vec::Constant(1, 1.0);
    Eigen::MatrixXd Ai(2, 3);
    Ai << 0.0, 1.0, 0.0, 0.0, 0.0, 1.0; // x1 <= 0.25 and x2 <= 0.5 both bind: borders
    qp.Ai = Ai.sparseView();
    qp.bi = Vec(2);
    qp.bi << 0.25, 0.5;
    qp.lower = Vec::Constant(3, -10.0);
    qp.upper = Vec::Constant(3, 10.0);
    QpOptions o;
    o.working_set_algebra = QpWorkingSetAlgebra::kSchurBorder;
    const QpSolution base =
        QpEngine(o, 0, DensePolicy::kAlways, hven::detail::QpExperimental{}).solve(qp);
    ASSERT_EQ(static_cast<int>(base.status), static_cast<int>(QpStatus::kOptimal));

    int wounded_runs = 0;
    for (int skip = 0; skip < 40; ++skip) {
        arm_wound(1, std::numeric_limits<double>::quiet_NaN());
        Wound::skip = skip;
        QpSolution d;
        ASSERT_NO_THROW(
            d = QpEngine(o, 0, DensePolicy::kAlways, hven::detail::QpExperimental{}).solve(qp))
            << "skip " << skip;
        if (Wound::solves_wounded > 0) {
            ++wounded_runs;
        }
        EXPECT_EQ(static_cast<int>(d.status), static_cast<int>(QpStatus::kOptimal))
            << "skip " << skip;
        EXPECT_LE((d.x - base.x).lpNorm<Eigen::Infinity>(), 1e-6) << "skip " << skip;
    }
    EXPECT_GE(wounded_runs, 30); // the premise: the sweep reaches the walk's solves
}

// THE BORDER VERDICT GATE'S PLACEMENT: on the first Schur solve, before any refinement. A
// contracting wound (scale 1.001) on K0 makes the first solve miss the gate while the refined
// replay meets it (both measured below): a gate placed after refinement would take the verdict
// step; the gate at its placement refuses the replay and the refinement does nothing.
TEST_F(QpDenseArmWound, TheBorderVerdictGateJudgesTheFirstSchurSolve) {
    QpProblem qp = rows_plus_ineq_qp(0.0, 0.0, 0.25 + 1e-3);
    Eigen::MatrixXd Ai(1, 3);
    Ai << 0.0, 3e-6, 1.0;
    qp.Ai = Ai.sparseView();
    qp.g(0) = 1e8;
    qp.g(1) = 1e8;
    qp.upper(2) = 0.25;
    QpOptions o = mu_free_opts();
    o.schur_condition_max = 1e16;
    o.feasibility_tol = 1e-15;
    const QpEngine engine(o, 0, DensePolicy::kAlways, hven::detail::QpExperimental{});
    BorderState border(0, DensePolicy::kAlways);
    QpCounters counters;
    const WorkingSet k0_ws(3, qp.mi());
    WorkingSet ws(3, qp.mi());
    ws.add_ineq(0);
    ws.bound_state()[2] = BoundState::kAtUpper;
    QpEngineTestAccess::build_border(engine, qp, k0_ws, ws, border, counters, o);
    ASSERT_TRUE(border.kkt.dense_shifted);
    ASSERT_EQ(border.ledger.size(), 2U);
    arm_wound(1, 1.001); // K0's numerics, from its next solve on
    Vec x = Vec::Zero(3);
    {
        const BorderedSystem sys =
            build_bordered_system(qp, border.k0, border.k0_rows, border.ledger, ws, x, o);
        const Vec first = border.schur->solve(sys.rhs);
        const Vec refined = refine_bordered_solve_iterated(
            border.k0.K, 3, sys.border_v, sys.border_d, *border.schur, sys.rhs, first, o, nullptr,
            nullptr, nullptr, true);
        EXPECT_GT(bordered_shifted_backward_error(border.k0.K, sys.border_v, sys.border_d, sys.rhs,
                                                  first, border.kkt.dense_scale),
                  kDenseShiftedBackwardErrorTol);
        EXPECT_LE(bordered_shifted_backward_error(border.k0.K, sys.border_v, sys.border_d, sys.rhs,
                                                  refined, border.kkt.dense_scale),
                  kDenseShiftedBackwardErrorTol);
    }
    ASSERT_EQ(Wound::numerics_wounded, 1);
    EXPECT_FALSE(QpEngineTestAccess::border_verdict_refine(engine, qp, ws, x, border, counters, o));
    EXPECT_EQ(x, Vec::Zero(3));
    EXPECT_EQ(counters.diagnostics.verdict_refine_steps, 0);
}

namespace {
using LMat = Eigen::Matrix<long double, Eigen::Dynamic, Eigen::Dynamic>;
using LVec = Eigen::Matrix<long double, Eigen::Dynamic, 1>;
// K = S K0 S at mu = 0, delta = 0: variables (x0, x1, x2), rows (r0 scaled, r1 unit);
// S = diag(1, 1, s | s, 1): x2 at curvature s^2 (coupled to the unit block when `coupled`), row r0
// at scale s. K0 is well conditioned, so the exact answer is S^-1 K0^-1 (S rhs), K0 solved in long
// double.
struct F3 {
    QpProblem qp;
    Vec ystar; // S^-1 y0, y0 from K0 in long double
};
F3 f3_qp(double s, bool coupled) {
    Eigen::MatrixXd H0(3, 3);
    if (coupled) {
        H0 << 2.0, 0.5, 0.3, 0.5, 1.0, 0.2, 0.3, 0.2, 1.0;
    } else {
        H0 << 2.0, 0.5, 0.0, 0.5, 1.0, 0.0, 0.0, 0.0, 1.0;
    }
    Eigen::MatrixXd A0(2, 3);
    A0 << 1.0, 1.0, 1.0, 1.0, -1.0, 0.5;
    Vec g0(3);
    g0 << -1.0, 0.3, 0.7;
    Vec b0(2);
    b0 << 0.4, 0.2;
    Vec sv(3);
    sv << 1.0, 1.0, s;
    Vec sr(2);
    sr << s, 1.0;
    F3 f;
    const Eigen::MatrixXd H = sv.asDiagonal() * H0 * sv.asDiagonal();
    f.qp.H = H.triangularView<Eigen::Upper>().toDenseMatrix().sparseView();
    f.qp.g = g0.cwiseProduct(sv);
    const Eigen::MatrixXd A = sr.asDiagonal() * A0 * sv.asDiagonal();
    f.qp.Ae = A.sparseView();
    f.qp.be = b0.cwiseProduct(sr);
    f.qp.Ai.resize(0, 3);
    f.qp.bi = Vec(0);
    f.qp.lower = Vec::Constant(3, -1e30);
    f.qp.upper = Vec::Constant(3, 1e30);
    LMat K0 = LMat::Zero(5, 5);
    K0.topLeftCorner(3, 3) = H0.cast<long double>();
    K0.bottomLeftCorner(2, 3) = A0.cast<long double>();
    K0.topRightCorner(3, 2) = A0.transpose().cast<long double>();
    LVec r0(5);
    r0 << -g0.cast<long double>(), b0.cast<long double>();
    const LVec y0 = K0.fullPivLu().solve(r0);
    Vec S(5);
    S << sv, sr;
    f.ystar = y0.cast<double>().cwiseQuotient(S);
    return f;
}
} // namespace

// THE RAW FACTORS OF A SCALE-CLEARED KKT ARE ACCURATE IN EVERY BLOCK. The detector clears
// K = S K0 S (raw rcond ~ 1/s^2, screened and raw-flagged, equilibrated rcond K0's) and the dense
// arm keeps dsytrf_rook's factors of the RAW matrix. Rook LDL^T's backward error is relative to
// ||K||, so the concern was a unit-scale block carrying u * s error. MEASURED, s = 1e8, 1e10, 1e12,
// with and without the scaled variable coupled to the unit block: every component of the raw solve
// -- unit primal block, scaled variable, the scaled row's multiplier and the unit row's -- has
// relative error <= ~1e-15, as do the walk's EQP answer and the walk's solution; a factorization of
// D K D (sigma = 0) is no more accurate (measured, ~1e-15). The pivot order, not the scaling,
// decides an LDL^T's rounding, so the factors of S K0 S are S times K0's to rounding. (On the
// coupled fixture at s >= 1e8 the platform session's perturbed, scaled Pardiso factor is the one
// that loses accuracy; not pinned here.)
TEST(QpDenseArm, TheRawFactorsOfAScaleClearedKktAreAccurateInEveryBlock) {
    for (const bool coupled : {false, true}) {
        for (const double s : {1e8, 1e10, 1e12}) {
            SCOPED_TRACE(::testing::Message() << "coupled " << coupled << " s " << s);
            const F3 f = f3_qp(s, coupled);
            QpOptions o = mu_free_opts();
            o.primal_regularization = 0.0;
            const WorkingSet ws(3, 0);
            const KktAssembly a = assemble_kkt(f.qp, ws, o);
            Vec rhs(5);
            rhs << -f.qp.g, f.qp.be;
            const auto worst_relerr = [&](const Vec &y) {
                return (y - f.ystar).cwiseAbs().cwiseQuotient(f.ystar.cwiseAbs()).maxCoeff();
            };
            KktFactor k(0, DensePolicy::kAlways);
            const hven::linear::FactorizeOutcome fo = factorize_checked(k, a.K, DenseShiftSite{3});
            ASSERT_EQ(fo.arm, FactorArm::kDense);
            EXPECT_EQ(k.factor.counters().dense_equilibrated_estimate_count, 1); // raw-flagged
            EXPECT_FALSE(fo.inertia.numerically_singular);                       // and cleared
            EXPECT_FALSE(k.dense_shifted);
            EXPECT_LE(worst_relerr(solve_vec(k, rhs)), 1e-14);
            KktFactor kd(0, DensePolicy::kAlways);
            const EqpResult e = solve_eqp(f.qp, ws, Vec::Zero(3), kd, o);
            Vec ye(5);
            ye << e.x, e.lambda_e;
            EXPECT_FALSE(e.residual_refused);
            EXPECT_LE(worst_relerr(ye), 1e-14);
            const QpSolution w =
                QpEngine(o, 0, DensePolicy::kAlways, hven::detail::QpExperimental{}).solve(f.qp);
            Vec yw(5);
            yw << w.x, w.lambda_e;
            EXPECT_EQ(static_cast<int>(w.status), static_cast<int>(QpStatus::kOptimal));
            EXPECT_LE(worst_relerr(yw), 1e-14);
        }
    }
}

// KOPT-1X: kOptimal's row contract at the terminal polish. The flat-normal point is a KKT point
// whose only defect is an equality row k floor units off (stationarity and complementarity at
// rounding), so nothing but the row disjunct can open the entry test. n = 2, H the projector onto
// null(a) with a = (1, 1) (H a = 0), g = (-1, 1), optimum x = (1, -1), lambda = 0, row_scale 2.
namespace {

QpProblem flat_normal_polish_qp() {
    QpProblem qp;
    Eigen::MatrixXd Hd(2, 2);
    Hd << 0.5, -0.5, -0.5, 0.5;
    qp.H = Hd.triangularView<Eigen::Upper>().toDenseMatrix().sparseView();
    qp.g = Vec(2);
    qp.g << -1.0, 1.0;
    Eigen::MatrixXd Aed(1, 2);
    Aed << 1.0, 1.0;
    qp.Ae = Aed.sparseView();
    qp.be = Vec::Zero(1);
    qp.Ai.resize(0, 2);
    qp.bi = Vec(0);
    qp.lower = Vec::Constant(2, -10.0);
    qp.upper = Vec::Constant(2, 10.0);
    return qp;
}

Vec flat_normal_point(double k, const QpOptions &opts) {
    const double delta = k * opts.feasibility_tol * 2.0;
    Vec x(2);
    x << 1.0 + 0.5 * delta, -1.0 + 0.5 * delta;
    return x;
}

} // namespace

TEST(QpRowContractPolish, TheEntryTestOpensOnAGrayZoneRowAndOnlyThen) {
    const QpProblem qp = flat_normal_polish_qp();
    const QpOptions opts;
    const QpEngine engine(opts, 0, DensePolicy::kNever, hven::detail::QpExperimental{});
    const WorkingSet ws(2, 0);
    const Vec le = Vec::Zero(1);
    const Vec li = Vec::Zero(0);
    const Vec z = Vec::Zero(2);
    for (const double k : {1.5, 3.0, 6.9, 9.5}) {
        bool row_triggered = false;
        EXPECT_TRUE(QpEngineTestAccess::polish_footprint_open(
            engine, qp, ws, flat_normal_point(k, opts), le, li, z, opts, row_triggered))
            << "k=" << k;
        EXPECT_TRUE(row_triggered) << "k=" << k;
    }
    for (const double k : {0.0, 0.5, 0.99}) {
        bool row_triggered = true;
        EXPECT_FALSE(QpEngineTestAccess::polish_footprint_open(
            engine, qp, ws, flat_normal_point(k, opts), le, li, z, opts, row_triggered))
            << "k=" << k;
        EXPECT_FALSE(row_triggered) << "k=" << k;
    }
}

TEST(QpRowContractPolish, TheTerminalPolishAdoptsAGrayZoneRowWithoutASolve) {
    const QpProblem qp = flat_normal_polish_qp();
    const QpOptions opts;
    const QpEngine engine(opts, 0, DensePolicy::kNever, hven::detail::QpExperimental{});
    const WorkingSet ws(2, 0);
    for (const double k : {1.5, 3.0, 6.9, 9.5}) {
        Vec x = flat_normal_point(k, opts);
        Vec le = Vec::Zero(1);
        Vec li = Vec::Zero(0);
        Vec zz = Vec::Zero(2);
        // The pass's own EQP answer: the exact face optimum.
        EqpResult answer;
        answer.x = Vec(2);
        answer.x << 1.0, -1.0;
        answer.lambda_e = Vec::Zero(1);
        answer.lambda_w = Vec(0);
        QpCounters counters;
        EXPECT_TRUE(QpEngineTestAccess::terminal_polish_with(engine, qp, ws, answer, true, x, le,
                                                             li, zz, counters, opts))
            << "k=" << k;
        EXPECT_EQ(counters.diagnostics.terminal_polish_adopted, 1) << "k=" << k;
        EXPECT_EQ(counters.diagnostics.terminal_polish_solves, 0) << "k=" << k;
        EXPECT_LE(std::abs(qp.Ae.row(0).dot(x) - qp.be(0)), opts.feasibility_tol * 2.0)
            << "k=" << k;
    }
}

// THE FLOOR ON THE STATIONARITY COMPARISON: an incumbent whose stationarity is exactly at
// rounding (0 here) must not veto the candidate that fixes its row, whose own stationarity is
// 1e-14 (a multiplier of that size), far inside opt_tol. Row-triggered entries floor the
// incumbent's side at kTerminalPolishStatFactor * opt_tol; ordinary entries do not.
TEST(QpRowContractPolish, ARowTriggeredEntryFloorsTheIncumbentsStationarity) {
    const QpProblem qp = flat_normal_polish_qp();
    const QpOptions opts;
    const QpEngine engine(opts, 0, DensePolicy::kNever, hven::detail::QpExperimental{});
    const WorkingSet ws(2, 0);
    const Vec x = flat_normal_point(3.0, opts);
    const Vec le = Vec::Zero(1);
    const Vec li = Vec::Zero(0);
    const Vec z = Vec::Zero(2);
    ASSERT_LE(terminal_kkt(qp, ws, x, le, li, z).stationarity, 1e-16);
    EqpResult cand;
    cand.x = Vec(2);
    cand.x << 1.0, -1.0;
    cand.lambda_e = Vec::Constant(1, 1e-14);
    cand.lambda_w = Vec(0);
    EXPECT_TRUE(
        QpEngineTestAccess::polish_would_adopt(engine, qp, ws, cand, x, le, li, z, opts, true));
    EXPECT_FALSE(
        QpEngineTestAccess::polish_would_adopt(engine, qp, ws, cand, x, le, li, z, opts, false));
}

// A CANDIDATE WHOSE PRICE OVERFLOWED IS REFUSED. At (1, 0) the price of the pinned x0 is
// 1e308 + 1e308 = inf, and its complementarity 0 * inf = NaN; stationarity falls to zero, so
// nothing else stands against it.
TEST(QpRowContractPolish, ACandidateWithAnInfinitePriceOnItsPinnedBoundIsRefused) {
    constexpr double kInf = std::numeric_limits<double>::infinity();
    QpProblem qp;
    qp.H = SpMatRM(2, 2);
    qp.H.insert(0, 0) = 1e308;
    qp.H.insert(0, 1) = 0.5e308;
    qp.H.insert(1, 1) = 1e308;
    qp.H.makeCompressed();
    qp.g = Vec(2);
    qp.g << 1e308, -0.5e308;
    qp.Ae = SpMatRM(0, 2);
    qp.Ai = SpMatRM(0, 2);
    qp.be = Vec(0);
    qp.bi = Vec(0);
    qp.lower = Vec(2);
    qp.lower << 1.0, -kInf;
    qp.upper = Vec::Constant(2, kInf);
    WorkingSet ws(2, 0);
    ws.bound_state()[0] = BoundState::kAtLower;
    const QpOptions opts;
    const QpEngine engine(opts, 0, DensePolicy::kNever, hven::detail::QpExperimental{});
    Vec x(2);
    x << 1.0, -1.0;
    EqpResult cand;
    cand.x = Vec(2);
    cand.x << 1.0, 0.0;
    cand.lambda_e = Vec(0);
    cand.lambda_w = Vec(0);
    EXPECT_FALSE(QpEngineTestAccess::polish_would_adopt(engine, qp, ws, cand, x, Vec(0), Vec(0),
                                                        Vec::Zero(2), opts));
}

// KOPT-1X R2: THE MULTIPLIER-REPRICING MASK. Two identical equality rows with cancelling
// multipliers leave stationarity unchanged (A'lambda = 0 either way), so a candidate may
// re-price them freely. The incumbent's large pair puts dual_mu*|lambda| above the row, so
// its own read is inside 1x; the candidate's small pair shrinks that footprint and exposes the
// same x at 6.88 floor units. Complementarity improves, so the pre-fix acceptance adopted it
// and the kOptimal exit then stood on a row past 1x. The candidate must not be adopted
// (its ratio past max(1, incumbent's)); one that closes the row still is.
namespace {
QpProblem twin_equality_qp() {
    QpProblem qp = flat_normal_polish_qp();
    Eigen::MatrixXd Aed(2, 2);
    Aed << 1.0, 1.0, 1.0, 1.0;
    qp.Ae = Aed.sparseView();
    qp.be = Vec::Zero(2);
    return qp;
}
} // namespace

TEST(QpRowContractPolish, ARepricedCandidateIsNotAdoptedPastOneFloorUnit) {
    const QpProblem qp = twin_equality_qp();
    const QpOptions opts;
    const QpEngine engine(opts, 0, DensePolicy::kNever, hven::detail::QpExperimental{});
    const WorkingSet ws(2, 0);
    const Vec x = flat_normal_point(6.88, opts);
    Vec le(2);
    le << 25.0, -25.0;
    const Vec li = Vec::Zero(0);
    const Vec z = Vec::Zero(2);
    bool row_triggered = false;
    // The entry opens on the incumbent's complementarity (25 * 3.4e-9), not on its row.
    ASSERT_TRUE(QpEngineTestAccess::polish_footprint_open(engine, qp, ws, x, le, li, z, opts,
                                                          row_triggered));
    ASSERT_FALSE(row_triggered);
    EqpResult cand;
    cand.x = x;
    cand.lambda_e = Vec(2);
    cand.lambda_e << 0.198, -0.198;
    cand.lambda_w = Vec(0);
    EXPECT_FALSE(
        QpEngineTestAccess::polish_would_adopt(engine, qp, ws, cand, x, le, li, z, opts, false));
    EXPECT_FALSE(
        QpEngineTestAccess::polish_would_adopt(engine, qp, ws, cand, x, le, li, z, opts, true));
    EqpResult closed = cand;
    closed.x = Vec(2);
    closed.x << 1.0, -1.0;
    EXPECT_TRUE(
        QpEngineTestAccess::polish_would_adopt(engine, qp, ws, closed, x, le, li, z, opts, false));
}

// THE POLISH'S FACE CONTRACT. Stage 1's candidate is the pass's EQP answer, and the walk can reach
// the polish on a working set that has grown since that EQP (a zero-motion snap onto the answer,
// then the shift homotopy adding the rows the snapped point violates). The flat-normal QP gains
// two rows that are both active at its face optimum (1, -1): row 0 is x0 <= 1, row 1 is x1 <= -1.
// The optimum is stationary with every multiplier zero, so (x, lambda_e, lambda_w) = ((1, -1), 0,
// 0) is the exact answer on the face {row 0} AND on the face {row 1} -- which is what lets the
// same-size test below isolate the face check from the acceptance test's numbers.
namespace {
QpProblem flat_normal_two_row_qp() {
    QpProblem qp = flat_normal_polish_qp();
    Eigen::MatrixXd Aid(2, 2);
    Aid << 1.0, 0.0, 0.0, 1.0;
    qp.Ai = Aid.sparseView();
    qp.bi = Vec(2);
    qp.bi << 1.0, -1.0;
    return qp;
}

WorkingSet face_of(std::initializer_list<Index> rows) {
    WorkingSet ws(2, 2);
    for (const Index r : rows) {
        ws.add_ineq(r);
    }
    return ws;
}

EqpResult face_optimum(Index face_size) {
    EqpResult a;
    a.x = Vec(2);
    a.x << 1.0, -1.0;
    a.lambda_e = Vec::Zero(1);
    a.lambda_w = Vec::Zero(face_size);
    return a;
}
} // namespace

// A same-size answer from ANOTHER face is refused even though its numbers pass: priced on `ws` its
// multipliers would land on the wrong members. The control adopts the identical candidate when it
// names `ws` as its face, so the refusal is the face check and nothing else.
TEST(QpPolishFace, ASameSizeAnswerFromAnotherFaceIsRefused) {
    const QpProblem qp = flat_normal_two_row_qp();
    const QpOptions opts;
    const QpEngine engine(opts, 0, DensePolicy::kNever, hven::detail::QpExperimental{});
    const WorkingSet ws = face_of({1});
    const WorkingSet other = face_of({0});
    const Vec x = flat_normal_point(3.0, opts);
    const Vec le = Vec::Zero(1);
    const Vec li = Vec::Zero(2);
    const Vec z = Vec::Zero(2);
    const EqpResult cand = face_optimum(1);
    EXPECT_TRUE(QpEngineTestAccess::polish_would_adopt_from(engine, qp, ws, cand, ws, x, le, li, z,
                                                            opts, true));
    EXPECT_FALSE(QpEngineTestAccess::polish_would_adopt_from(engine, qp, ws, cand, other, x, le, li,
                                                             z, opts, true));
}

// A bound-state difference is a different face too (price reads z off ws's bound states).
TEST(QpPolishFace, AnAnswerUnderOtherBoundStatesIsRefused) {
    const QpProblem qp = flat_normal_two_row_qp();
    const QpOptions opts;
    const QpEngine engine(opts, 0, DensePolicy::kNever, hven::detail::QpExperimental{});
    const WorkingSet ws = face_of({1});
    WorkingSet pinned = face_of({1});
    pinned.bound_state()[0] = BoundState::kAtUpper;
    const Vec x = flat_normal_point(3.0, opts);
    const EqpResult cand = face_optimum(1);
    EXPECT_FALSE(QpEngineTestAccess::polish_would_adopt_from(
        engine, qp, ws, cand, pinned, x, Vec::Zero(1), Vec::Zero(2), Vec::Zero(2), opts, true));
}

// THE WALK'S CASE: the answer was solved on the empty face and the working set has since gained
// row 0, so the answer holds no multiplier for it. Stage 1 refuses it -- without reading past the
// end of its lambda_w -- and stage 2 re-solves the face the walk actually stands on, which here
// is the same point: adopted, at one polish solve. The control hands stage 1 the answer for ws
// and adopts with no solve.
TEST(QpPolishFace, AnAnswerFromASmallerFaceGoesToStageTwo) {
    const QpProblem qp = flat_normal_two_row_qp();
    const QpOptions opts;
    const QpEngine engine(opts, 0, DensePolicy::kNever, hven::detail::QpExperimental{});
    const WorkingSet ws = face_of({0});
    const WorkingSet before_shift = face_of({});
    {
        const Vec x = flat_normal_point(3.0, opts);
        EXPECT_FALSE(QpEngineTestAccess::polish_would_adopt_from(
            engine, qp, ws, face_optimum(0), before_shift, x, Vec::Zero(1), Vec::Zero(2),
            Vec::Zero(2), opts, true));
    }
    {
        Vec x = flat_normal_point(3.0, opts);
        Vec le = Vec::Zero(1);
        Vec li = Vec::Zero(2);
        Vec zz = Vec::Zero(2);
        QpCounters counters;
        EXPECT_TRUE(QpEngineTestAccess::terminal_polish_from(
            engine, qp, ws, face_optimum(0), before_shift, true, x, le, li, zz, counters, opts));
        EXPECT_EQ(counters.diagnostics.terminal_polish_solves, 1);
        EXPECT_EQ(counters.diagnostics.terminal_polish_adopted, 1);
        EXPECT_NEAR(x(0), 1.0, 1e-12);
        EXPECT_NEAR(x(1), -1.0, 1e-12);
    }
    {
        Vec x = flat_normal_point(3.0, opts);
        Vec le = Vec::Zero(1);
        Vec li = Vec::Zero(2);
        Vec zz = Vec::Zero(2);
        QpCounters counters;
        EXPECT_TRUE(QpEngineTestAccess::terminal_polish_from(engine, qp, ws, face_optimum(1), ws,
                                                             true, x, le, li, zz, counters, opts));
        EXPECT_EQ(counters.diagnostics.terminal_polish_solves, 0);
        EXPECT_EQ(counters.diagnostics.terminal_polish_adopted, 1);
    }
}

// The second-order report: the report's deciding shifts on ACOPP57's
// singular PSD face. The refactorize walk reads kOk directly at the pass's shifts. On the border
// path (reference build, MEASURED) both passes read kWrong and their mu-free re-reads flip -- to
// kSuspect, not kOk, so no mu-free read decides; the certificate's one fresh re-read at the pass's
// options does, and the report carries those shifts (never 0 for the dual one).
TEST(QpDenseArm, TheSecondOrderReportCarriesTheShiftsOfTheDecidingRead) {
    const hven::test_support::QpDump d = hven::test_support::load_qp_dump(
        std::string(HVEN_QP_E2D4_FIXTURES) + "/ACOPP57_def-qp0.txt");
    for (const auto algebra :
         {QpWorkingSetAlgebra::kRefactorize, QpWorkingSetAlgebra::kSchurBorder}) {
        const bool border = algebra == QpWorkingSetAlgebra::kSchurBorder;
        SCOPED_TRACE(border ? "border" : "refactorize");
        QpOptions o = d.opts;
        o.working_set_algebra = algebra;
        const QpEngine engine(o, d.threads, DensePolicy::kNever, hven::detail::QpExperimental{});
        using WalkObs = hven::detail::testing::QpWalkObserver;
        WalkObs::reset();
        WalkObs::active = true;
        const QpSolution s =
            d.has_seed ? engine.solve(d.qp, d.seed, d.overrides) : engine.solve(d.qp, d.overrides);
        [[maybe_unused]] const std::vector<hven::detail::testing::QpWalkMinorRecord> recs =
            WalkObs::records;
        WalkObs::active = false;
        WalkObs::reset();
        const auto &so = s.second_order;
        [[maybe_unused]] const auto &tc = s.counters.diagnostics.terminal_certificate;
        EXPECT_TRUE(second_order_report_well_formed(so));
        if (so.value == QpSecondOrder::kIndicated) {
            // Invariant on every build: the walk's shifts are scalar and never invented.
            EXPECT_EQ(so.diagnostics.indication->regularization_primal, o.primal_regularization);
            EXPECT_TRUE(so.diagnostics.indication->regularization_dual == o.dual_regularization ||
                        so.diagnostics.indication->regularization_dual == 0.0);
        }
#if HVEN_TEST_ROUTE_REFERENCE
        ASSERT_EQ(static_cast<int>(s.status), static_cast<int>(QpStatus::kOptimal));
        ASSERT_EQ(so.value, QpSecondOrder::kIndicated);
        EXPECT_EQ(so.diagnostics.indication->regularization_dual, o.dual_regularization);
        EXPECT_FALSE(so.diagnostics.indication->inertia.has_value());
        if (border) {
            EXPECT_GE(s.counters.diagnostics.dep_inertia_reread_flips, 1);
            ASSERT_FALSE(recs.empty());
            EXPECT_EQ(recs.back().inertia_verdict, 2) << "the deciding pass read kWrong";
            EXPECT_GE(tc.inertia_reread_flips, 1) << "the certificate's fresh re-read decided";
        } else {
            EXPECT_EQ(s.counters.diagnostics.dep_inertia_reread_flips, 0);
        }
#endif
    }
}
