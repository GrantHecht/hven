// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/kkt/schur_complement.h>

#include "support/route_reference.h"
using namespace hven;
using namespace hven::detail;
using hven::Index;
using hven::SpMatRM;
using hven::Vec;

// K0 = [H Aᵀ; A 0] with H = diag(2,3), A = [1 1]. Saddle point: inertia (2,1,0).
// (Repeated verbatim from the dissolved test_kkt_system.cpp's make_kkt3().)
// hven's SymmetricFactor validates the STRUCTURAL diagonal at analyze() --
// every row's diagonal entry must be present in the pattern, value zero or
// not (symmetric_factor.h; the engine's own assemblies emit it
// unconditionally). The dissolved seam forwarded the pattern unvalidated, so
// these dense-built fixtures could drop the zero diagonal via sparseView();
// this builder keeps it explicit, exactly as test_kkt_factor.cpp's fixture
// does.
static SpMatRM upper_with_structural_diag(const Eigen::MatrixXd &D) {
    SpMatRM K(D.rows(), D.cols());
    for (Eigen::Index r = 0; r < D.rows(); ++r) {
        for (Eigen::Index c = r; c < D.cols(); ++c) {
            if (r == c || D(r, c) != 0.0) {
                K.insert(r, c) = D(r, c);
            }
        }
    }
    K.makeCompressed();
    return K;
}

static SpMatRM make_kkt3() {
    Eigen::MatrixXd D(3, 3);
    D << 2, 0, 1, 0, 3, 1, 1, 1, 0;
    return upper_with_structural_diag(D);
}

TEST(Schur, BorderedSolveMatchesDirectFactorization) {
    // Border with one constraint row a = (0,1,0), i.e. additionally pin
    // variable 1. Compare against factorizing the 4x4 system directly.
    SpMatRM K0 = make_kkt3();
    QpOptions opts;
    detail::KktFactor kkt(0, hven::linear::DensePolicy::kNever);
    detail::factorize_checked(kkt, K0);
    SchurComplement schur(kkt, opts);
    Vec v(3);
    v << 0, 1, 0;
    schur.add_border(v, -opts.dual_regularization);
    Vec rhs(4);
    rhs << 1, 2, 0.5, 0;
    Vec x = schur.solve(rhs);

    Eigen::MatrixXd K4 = Eigen::MatrixXd::Zero(4, 4);
    K4.topLeftCorner(3, 3) = Eigen::MatrixXd(K0).selfadjointView<Eigen::Upper>();
    K4.block(0, 3, 3, 1) = v;
    K4.block(3, 0, 1, 3) = v.transpose();
    K4(3, 3) = -opts.dual_regularization;
    Vec x_ref = K4.fullPivLu().solve(rhs);
    EXPECT_LT((x - x_ref).norm(), 1e-9);

    schur.drop_border(0);
    EXPECT_EQ(schur.dim(), 0);
}

// A non-finite K0 answer under a live border (STEENBRC, TU-1 pilot: a
// numerically singular sparse K0 overflowed to NaN on a right-hand side of
// norm 3e11 while one border was live). The bordered answer carries the NaN
// to the caller's NaN-sticky residual check, as the borderless stack's
// plain K0 solve always has; it does not throw out of the dense solve of C.
// The stack is untouched: a finite solve after it is the healthy answer.
TEST(Schur, NonFiniteK0AnswerUnderABorderPropagatesWithoutThrowing) {
    SpMatRM K0 = make_kkt3();
    QpOptions opts;
    detail::KktFactor kkt(0, hven::linear::DensePolicy::kNever);
    detail::factorize_checked(kkt, K0);
    SchurComplement schur(kkt, opts);
    Vec v(3);
    v << 0, 1, 0;
    schur.add_border(v, -opts.dual_regularization);
    ASSERT_EQ(schur.dim(), 1);

    Vec finite(4);
    finite << 1, 2, 0.5, 0;
    const Vec healthy = schur.solve(finite);
    ASSERT_TRUE(healthy.allFinite());

    Vec bad = finite;
    bad(0) = std::numeric_limits<double>::quiet_NaN();
    Vec x;
    EXPECT_NO_THROW(x = schur.solve(bad));
    EXPECT_FALSE(x.allFinite());
    EXPECT_FALSE(schur.needs_refactorization());
    EXPECT_EQ(schur.solve(finite), healthy);
}

TEST(Schur, RefactorizationTriggerFires) {
    SpMatRM K0 = make_kkt3();
    QpOptions opts;
    opts.max_schur_border_dimension = 2;
    detail::KktFactor kkt(0, hven::linear::DensePolicy::kNever);
    detail::factorize_checked(kkt, K0);
    SchurComplement schur(kkt, opts);

    Vec v0(3);
    v0 << 1, 0, 0;
    Vec v1(3);
    v1 << 0, 1, 0;
    Vec v2(3);
    v2 << 0, 0, 1;

    schur.add_border(v0, 1.0);
    EXPECT_FALSE(schur.needs_refactorization());
    schur.add_border(v1, 2.0);
    EXPECT_FALSE(schur.needs_refactorization());
    schur.add_border(v2, 3.0); // dim() == 3 > schur_cap == 2
    EXPECT_TRUE(schur.needs_refactorization());
}

TEST(Schur, DropBorderMatchesDirectFactorizationOfSurvivor) {
    // Add two borders, drop the first, and check solve() matches a 4x4
    // system directly factorized from K0 + the SECOND border only.
    SpMatRM K0 = make_kkt3();
    QpOptions opts;
    detail::KktFactor kkt(0, hven::linear::DensePolicy::kNever);
    detail::factorize_checked(kkt, K0);
    SchurComplement schur(kkt, opts);

    Vec v1(3);
    v1 << 0, 1, 0;
    Vec v2(3);
    v2 << 1, 0, 0;
    schur.add_border(v1, -opts.dual_regularization);
    schur.add_border(v2, -opts.dual_regularization);
    ASSERT_EQ(schur.dim(), 2);

    schur.drop_border(0); // removes v1; v2 becomes the sole survivor
    ASSERT_EQ(schur.dim(), 1);

    Vec rhs(4);
    rhs << 1, 2, 0.5, 0;
    Vec x = schur.solve(rhs);

    Eigen::MatrixXd K4 = Eigen::MatrixXd::Zero(4, 4);
    K4.topLeftCorner(3, 3) = Eigen::MatrixXd(K0).selfadjointView<Eigen::Upper>();
    K4.block(0, 3, 3, 1) = v2;
    K4.block(3, 0, 1, 3) = v2.transpose();
    K4(3, 3) = -opts.dual_regularization;
    Vec x_ref = K4.fullPivLu().solve(rhs);
    EXPECT_LT((x - x_ref).norm(), 1e-9);
}

TEST(Schur, DropBorderThrowsOnOutOfRange) {
    SpMatRM K0 = make_kkt3();
    QpOptions opts;
    detail::KktFactor kkt(0, hven::linear::DensePolicy::kNever);
    detail::factorize_checked(kkt, K0);
    SchurComplement schur(kkt, opts);
    EXPECT_THROW(schur.drop_border(0), std::out_of_range);

    Vec v(3);
    v << 0, 1, 0;
    schur.add_border(v, -opts.dual_regularization);
    EXPECT_THROW(schur.drop_border(1), std::out_of_range);
    EXPECT_THROW(schur.drop_border(-1), std::out_of_range);
}

TEST(Schur, IndefiniteSchurSolveMatchesDirect) {
    // Two borders producing a genuinely indefinite (mixed-sign eigenvalues)
    // 2x2 Schur complement: v1 pins variable 1 with d1=-mu (as in the tests
    // above); v2=(1,0,1) carries a large positive d2=5.0, coupled to v1
    // off-diagonally through K0^-1. By hand (see task-8-report.md, Fix round
    // 1): C ~= [[-0.20000001, -0.2], [-0.2, 4.8]], eig(C) ~= [-0.208, 4.808]
    // -- one negative, one positive eigenvalue, neither block trivial.
    SpMatRM K0 = make_kkt3();
    QpOptions opts;
    detail::KktFactor kkt(0, hven::linear::DensePolicy::kNever);
    detail::factorize_checked(kkt, K0);
    SchurComplement schur(kkt, opts);

    Vec v1(3);
    v1 << 0, 1, 0;
    Vec v2(3);
    v2 << 1, 0, 1;
    const double d1 = -opts.dual_regularization;
    const double d2 = 5.0;
    schur.add_border(v1, d1);
    schur.add_border(v2, d2);
    ASSERT_EQ(schur.dim(), 2);

    Vec rhs(5);
    rhs << 1, 2, 0.5, 0.3, -0.7;
    Vec x = schur.solve(rhs);

    Eigen::MatrixXd K5 = Eigen::MatrixXd::Zero(5, 5);
    K5.topLeftCorner(3, 3) = Eigen::MatrixXd(K0).selfadjointView<Eigen::Upper>();
    K5.block(0, 3, 3, 1) = v1;
    K5.block(3, 0, 1, 3) = v1.transpose();
    K5.block(0, 4, 3, 1) = v2;
    K5.block(4, 0, 1, 3) = v2.transpose();
    K5(3, 3) = d1;
    K5(4, 4) = d2;
    Vec x_ref = K5.fullPivLu().solve(rhs);
    EXPECT_LT((x - x_ref).norm(), 1e-8);

    // True inertia of C, computed independently of SchurComplement via
    // SelfAdjointEigenSolver on the same 2x2 matrix built by hand.
    Eigen::MatrixXd K0d = Eigen::MatrixXd(K0).selfadjointView<Eigen::Upper>();
    Eigen::MatrixXd K0inv = K0d.inverse();
    Eigen::Matrix2d C;
    C(0, 0) = d1 - v1.dot(K0inv * v1);
    C(1, 1) = d2 - v2.dot(K0inv * v2);
    C(0, 1) = C(1, 0) = -v1.dot(K0inv * v2);
    Eigen::SelfAdjointEigenSolver<Eigen::Matrix2d> eig(C);
    const Index true_neg = (eig.eigenvalues().array() < 0.0).count();
    ASSERT_EQ(true_neg, 1); // sanity-check the hand algebra above
    EXPECT_EQ(schur.expected_neg_eigs_delta(), true_neg);
}

TEST(Schur, AntiDiagonalSchurBlock) {
    // Construct borders so C is (bit-for-bit) exactly anti-diagonal: pick
    // d_i = v_i^T K0^-1 v_i via the SAME K0 solve calls add_border
    // uses internally, so each diagonal entry of C cancels to exactly 0.0,
    // leaving C = [[0, c], [c, 0]] with c = -v1^T K0^-1 v2 ~= 0.2. This is
    // the pattern the reviewer found Eigen::LDLT silently mis-solves
    // (info()==NumericalIssue, garbage vectorD(), solve() wrong with no
    // exception raised) -- Bunch-Kaufman must instead form a 2x2 pivot block
    // here and solve it correctly (dim 2 is small enough that a 2x2 block
    // spans the WHOLE of C).
    SpMatRM K0 = make_kkt3();
    QpOptions opts;
    detail::KktFactor kkt(0, hven::linear::DensePolicy::kNever);
    detail::factorize_checked(kkt, K0);

    Vec v1(3);
    v1 << 1, 0, 0;
    Vec v2(3);
    v2 << 0, 1, 0;
    const double d1 = v1.dot(detail::solve_vec(kkt, v1));
    const double d2 = v2.dot(detail::solve_vec(kkt, v2));

    SchurComplement schur(kkt, opts);
    schur.add_border(v1, d1);
    schur.add_border(v2, d2);
    ASSERT_EQ(schur.dim(), 2);
    ASSERT_FALSE(schur.needs_refactorization());

    Vec rhs(5);
    rhs << 1, -2, 0.5, 0.25, -0.4;
    Vec x = schur.solve(rhs);

    Eigen::MatrixXd K5 = Eigen::MatrixXd::Zero(5, 5);
    K5.topLeftCorner(3, 3) = Eigen::MatrixXd(K0).selfadjointView<Eigen::Upper>();
    K5.block(0, 3, 3, 1) = v1;
    K5.block(3, 0, 1, 3) = v1.transpose();
    K5.block(0, 4, 3, 1) = v2;
    K5.block(4, 0, 1, 3) = v2.transpose();
    K5(3, 3) = d1;
    K5(4, 4) = d2;
    Vec x_ref = K5.fullPivLu().solve(rhs);
    EXPECT_LT((x - x_ref).norm(), 1e-8);

    // True inertia: 1 positive, 1 negative (the anti-diagonal 2x2 block has
    // eigenvalues +-c).
    EXPECT_EQ(schur.expected_neg_eigs_delta(), 1);
}

TEST(Schur, SingularOneByOneSchurBlockThrowsOnInertiaQuery) {
    // F3 regression: pick d == v^T K0^-1 v (the SAME computation add_border
    // does internally, as AntiDiagonalSchurBlock above already relies on) so
    // C = d - v^T K0^-1 v cancels to EXACTLY 0.0 for a single 1x1 border.
    // LAPACKE_dsytrf reports a zero pivot (info > 0) for that, so
    // needs_refactorization() must report true, and expected_neg_eigs_delta()
    // -- which used to silently return 0 for any singular C, a plausible but
    // WRONG "no negative eigenvalues" answer for a matrix with no usable
    // factorization -- must instead throw, matching solve()'s own behavior on
    // a singular C.
    SpMatRM K0 = make_kkt3();
    QpOptions opts;
    detail::KktFactor kkt(0, hven::linear::DensePolicy::kNever);
    detail::factorize_checked(kkt, K0);

    Vec v(3);
    v << 1, 0, 0;
    const double d = v.dot(detail::solve_vec(kkt, v)); // makes C = d - v^T K0^-1 v == 0.0 exactly

    SchurComplement schur(kkt, opts);
    schur.add_border(v, d);
    ASSERT_EQ(schur.dim(), 1);

    EXPECT_TRUE(schur.needs_refactorization());
    EXPECT_THROW(schur.expected_neg_eigs_delta(), std::logic_error);
}

// A non-finite border makes C non-finite. Before factor_c screened C itself the two
// backends reached different states: MKL's LAPACKE screened C for NaN and
// try_factorize THREW (info < 0), which escaped the SQP solve when a
// numerically singular K0 overflowed to NaN on a border column; Apple's shim
// has no screen, so dsytrf_ reported an exact zero pivot and the border was
// committed in the ordinary singular_ state -- OBSERVED on the macOS CI job. factor_c now screens C
// itself, so both platforms reach
// the Apple state: the add commits, and needs_refactorization() reports it.
//
// The no-evidence branch (a rebuild that threw) stays reachable through
// allocation failure inside factor_c, the same
// untestable-without-allocator-injection class as the other allocation-failure paths.
//
// What both backends owe: no evidence reader may dereference the absent
// evidence, and every one of them must tell the caller to stop bordering this
// factorization.
TEST(Schur, NonFiniteBorderNeverLeavesAReadableEvidenceState) {
    SpMatRM K0 = make_kkt3();
    QpOptions opts;
    detail::KktFactor kkt(0, hven::linear::DensePolicy::kNever);
    detail::factorize_checked(kkt, K0);
    SchurComplement schur(kkt, opts);

    Vec v1(3);
    v1 << 0, 1, 0;
    schur.add_border(v1, -opts.dual_regularization);
    ASSERT_EQ(schur.dim(), 1);
    ASSERT_FALSE(schur.needs_refactorization());

    Vec v2(3);
    v2 << 1, 0, 0;
    const double nan_d = std::numeric_limits<double>::quiet_NaN();

    EXPECT_NO_THROW(schur.add_border(v2, nan_d));
    EXPECT_EQ(schur.dim(), 2) << "the non-finite add commits its border, as singular";
    EXPECT_THROW((void)schur.solve(Vec::Ones(5)), BackendError)
        << "a solve through it is refused as the exactly singular one is";

    EXPECT_TRUE(std::isinf(schur.cond_estimate()));
    EXPECT_FALSE(schur.nearly_singular());
    EXPECT_TRUE(schur.needs_refactorization())
        << "there is no usable cached factorization, so the caller must rebuild K0 rather than "
           "keep bordering";
    EXPECT_THROW((void)schur.expected_neg_eigs_delta(), std::logic_error);

    // The surviving borders are still real borders at their original indices:
    // dropping from the top empties the stack and restores a healthy one, which
    // it could not do if the add had skewed the three arrays against each other.
    while (schur.dim() > 0) {
        schur.drop_border(schur.dim() - 1);
    }
    EXPECT_EQ(schur.dim(), 0);
    EXPECT_FALSE(schur.needs_refactorization());
}

TEST(Schur, InertiaBookkeepingPinnedVariable) {
    // Hand algebra (see task-8-report.md): with K0 as above and v = (0,1,0),
    // d = -mu, C = d - v^T K0^-1 v is a 1x1 matrix equal to
    // -1e-8 - 0.2 ~= -0.2000000, i.e. strictly negative -- so C's LDLT has
    // exactly one negative diagonal entry.
    SpMatRM K0 = make_kkt3();
    QpOptions opts;
    detail::KktFactor kkt(0, hven::linear::DensePolicy::kNever);
    detail::factorize_checked(kkt, K0);
    SchurComplement schur(kkt, opts);
    Vec v(3);
    v << 0, 1, 0;
    schur.add_border(v, -opts.dual_regularization);
    EXPECT_EQ(schur.expected_neg_eigs_delta(), 1);
}

// cond_estimate() is a pure RATIO of largest to smallest |block eigenvalue|,
// so at dim 1 it is structurally blind: max_abs == min_abs and the answer is
// exactly 1.0 however small the block is. A 1x1 Schur complement drifting
// toward zero would therefore sail past schur_cond_max right up to the moment
// LAPACKE_dsytrf reports an exact zero pivot -- and the solves it produces are
// meaningless long before that. needs_refactorization() must catch it on the
// magnitude of the block itself.
TEST(Schur, NearlySingularOneByOneNeedsRefactorization) {
    QpOptions opts;
    Eigen::MatrixXd K0d(1, 1);
    K0d << 1.0;
    SpMatRM K0 = K0d.triangularView<Eigen::Upper>().toDenseMatrix().sparseView();
    K0.makeCompressed();

    detail::KktFactor kkt(0, hven::linear::DensePolicy::kNever);
    detail::factorize_checked(kkt, K0);

    // C = d - v^T K0^-1 v = (1 + eps) - 1 = eps, a single 1x1 block.
    Vec v(1);
    v << 1.0;

    SchurComplement healthy(kkt, opts);
    healthy.add_border(v, 1.0 + 0.5); // C = 0.5: perfectly ordinary
    EXPECT_FALSE(healthy.needs_refactorization());

    SchurComplement sick(kkt, opts);
    sick.add_border(v, 1.0 + 1e-15);             // C ~ 1e-15: numerically singular
    EXPECT_DOUBLE_EQ(sick.cond_estimate(), 1.0); // the ratio is blind, as designed
    EXPECT_TRUE(sick.needs_refactorization());   // ... and the magnitude check is not
}

// ---------------------------------------------------------------------------
// The incremental C and the batch path. The contract under test:
// C and its factorization are BIT-IDENTICAL to a from-scratch assembly of the
// current border list, however the stack got there.
// ---------------------------------------------------------------------------
namespace {

// A deterministic symmetric indefinite K0 (n0 = 10) and a pool of border
// columns; nothing here depends on a particular value, only on both sides of
// each comparison seeing the same ones.
struct IncrementalFixture {
    static constexpr Index kN0 = 10;
    SpMatRM K0;
    std::vector<Vec> pool;
    std::vector<double> diag;

    IncrementalFixture() {
        std::uint64_t s = 0x9E3779B97F4A7C15ull;
        const auto next = [&s]() {
            s = s * 6364136223846793005ull + 1442695040888963407ull;
            return static_cast<double>((s >> 33) % 2001) / 1000.0 - 1.0; // [-1, 1]
        };
        Eigen::MatrixXd D = Eigen::MatrixXd::Zero(kN0, kN0);
        for (Index i = 0; i < kN0; ++i) {
            D(i, i) = (i < 7 ? 3.0 : -2.0) + 0.1 * next();
            for (Index j = i + 1; j < kN0; ++j) {
                if ((i + j) % 3 == 0) {
                    D(i, j) = 0.4 * next();
                }
            }
        }
        K0 = upper_with_structural_diag(D);
        for (int b = 0; b < 14; ++b) {
            Vec v(kN0);
            for (Index i = 0; i < kN0; ++i) {
                v(i) = (b + i) % 4 == 0 ? 0.0 : next();
            }
            pool.push_back(v);
            diag.push_back(b % 3 == 0 ? -1e-8 : 0.5 * next());
        }
    }
};

// Bitwise equality of two solves of the same rhs.
void expect_same_bits(const Vec &a, const Vec &b) {
    ASSERT_EQ(a.size(), b.size());
    for (Index i = 0; i < a.size(); ++i) {
        EXPECT_EQ(std::bit_cast<std::uint64_t>(a(i)), std::bit_cast<std::uint64_t>(b(i)))
            << "entry " << i;
    }
}

// The bordered system [K0 V; V' diag(d)] from scratch, dense, for the fixture's first `count`
// borders without the one at `dropped`.
Eigen::MatrixXd bordered_matrix(const IncrementalFixture &fx, Index count, Index dropped = -1) {
    std::vector<std::size_t> live;
    for (Index j = 0; j < count; ++j) {
        if (j != dropped) {
            live.push_back(static_cast<std::size_t>(j));
        }
    }
    const Index n0 = IncrementalFixture::kN0;
    const auto m = static_cast<Index>(live.size());
    Eigen::MatrixXd M = Eigen::MatrixXd::Zero(n0 + m, n0 + m);
    const Eigen::MatrixXd upper = Eigen::MatrixXd(fx.K0);
    M.topLeftCorner(n0, n0) = upper.selfadjointView<Eigen::Upper>();
    for (Index j = 0; j < m; ++j) {
        const std::size_t p = live[static_cast<std::size_t>(j)];
        M.block(0, n0 + j, n0, 1) = fx.pool[p];
        M.block(n0 + j, 0, 1, n0) = fx.pool[p].transpose();
        M(n0 + j, n0 + j) = fx.diag[p];
    }
    return M;
}

// What the pre-P1 rebuild computed: C from scratch, factorized lower, evidence
// read off. Returns {cond_estimate, neg_eigs}.
std::pair<double, Index> reference_evidence(detail::KktFactor &kkt, const std::vector<Vec> &vs,
                                            const std::vector<double> &ds) {
    const auto m = static_cast<Index>(vs.size());
    std::vector<Vec> kv;
    for (const Vec &v : vs) {
        kv.push_back(detail::solve_vec(kkt, v));
    }
    Eigen::MatrixXd c = Eigen::MatrixXd::Zero(m, m);
    for (Index i = 0; i < m; ++i) {
        for (Index j = 0; j < m; ++j) {
            c(i, j) = -vs[static_cast<std::size_t>(i)].dot(kv[static_cast<std::size_t>(j)]);
        }
        c(i, i) += ds[static_cast<std::size_t>(i)];
    }
    hven::linear::DenseSymmetricFactor f;
    EXPECT_EQ(f.try_factorize(c, hven::linear::Triangle::kLower),
              hven::linear::DenseFactorizeOutcome::kOk);
    const auto ev = f.block_evidence();
    double mx = 0.0;
    double mn = std::numeric_limits<double>::infinity();
    for (const double e : ev->block_abs_eigs) {
        mx = std::max(mx, e);
        mn = std::min(mn, e);
    }
    return {mx / mn, static_cast<Index>(ev->neg_eigs)};
}

Vec probe_rhs(Index n0, Index m) {
    Vec r(n0 + m);
    for (Index i = 0; i < r.size(); ++i) {
        r(i) = 0.3 + 0.17 * static_cast<double>(i) - 0.05 * static_cast<double>(i * i % 7);
    }
    return r;
}

// The state a batch leaves against the state the same adds leave one at a time, `M` being the
// bordered matrix of both. The batch solves its K0 columns with one multi-right-hand-side solve,
// and whether that rounds as k single solves is the backend's (schur_complement.h, BATCHING). On
// the reference build MKL's sparse solve does so for this fixture, as it does for about four in
// five random ones of its shape; on an AVX-512 processor the scaled session's columns of this one
// differ in the last bit. So the states are the same bits on the reference build and the same up
// to rounding elsewhere: the solves lie within 4 eps cond(M) of each other (0.05 eps cond(M) is
// the largest distance over 3600 random fixtures on the reference build), and the block
// eigenvalues of C move by as much times their own spread. The inertia is an integer and is the
// same everywhere.
void expect_batch_state(const SchurComplement &batched, const SchurComplement &per_add,
                        const Eigen::MatrixXd &M) {
    ASSERT_EQ(batched.dim(), per_add.dim());
    EXPECT_EQ(batched.expected_neg_eigs_delta(), per_add.expected_neg_eigs_delta());
    const Vec rhs = probe_rhs(IncrementalFixture::kN0, batched.dim());
    const Vec x = batched.solve(rhs);
    const Vec y = per_add.solve(rhs);
#if HVEN_TEST_ROUTE_REFERENCE
    (void)M;
    EXPECT_EQ(std::bit_cast<std::uint64_t>(batched.cond_estimate()),
              std::bit_cast<std::uint64_t>(per_add.cond_estimate()));
    expect_same_bits(x, y);
#else
    const double cond =
        M.cwiseAbs().rowwise().sum().maxCoeff() * M.inverse().cwiseAbs().rowwise().sum().maxCoeff();
    const double rounding = 4.0 * std::numeric_limits<double>::epsilon() * cond;
    ASSERT_LT(rounding, 1e-12) << "PREMISE: the bordered system is well conditioned";
    ASSERT_EQ(x.size(), y.size());
    EXPECT_LE((x - y).cwiseAbs().maxCoeff(), rounding * y.cwiseAbs().maxCoeff());
    const double spread = per_add.cond_estimate();
    EXPECT_LE(std::abs(batched.cond_estimate() - spread), rounding * spread * spread);
#endif
}

} // namespace

TEST(Schur, IncrementalCMatchesFromScratchAfterAddsAndDrops) {
    IncrementalFixture fx;
    QpOptions opts;
    opts.max_schur_border_dimension = 100;
    opts.schur_condition_max = 1e300;
    detail::KktFactor kkt(0, hven::linear::DensePolicy::kNever);
    detail::factorize_checked(kkt, fx.K0);
    SchurComplement schur(kkt, opts);

    // The live list mirrors the stack in add order.
    std::vector<Vec> vs;
    std::vector<double> ds;
    const auto add = [&](std::size_t p) {
        schur.add_border(fx.pool[p], fx.diag[p]);
        vs.push_back(fx.pool[p]);
        ds.push_back(fx.diag[p]);
    };
    const auto drop = [&](Index k) {
        schur.drop_border(k);
        vs.erase(vs.begin() + k);
        ds.erase(ds.begin() + k);
    };
    const auto check = [&]() {
        ASSERT_EQ(schur.dim(), static_cast<Index>(vs.size()));
        if (vs.empty()) {
            return;
        }
        ASSERT_FALSE(schur.needs_refactorization());
        const auto [cond, neg] = reference_evidence(kkt, vs, ds);
        EXPECT_EQ(std::bit_cast<std::uint64_t>(schur.cond_estimate()),
                  std::bit_cast<std::uint64_t>(cond));
        EXPECT_EQ(schur.expected_neg_eigs_delta(), neg);

        // And the solve against a stack built fresh from the same list.
        SchurComplement fresh(kkt, opts);
        for (std::size_t i = 0; i < vs.size(); ++i) {
            fresh.add_border(vs[i], ds[i]);
        }
        const Vec rhs = probe_rhs(IncrementalFixture::kN0, schur.dim());
        expect_same_bits(schur.solve(rhs), fresh.solve(rhs));
    };

    for (std::size_t p = 0; p < 6; ++p) {
        add(p);
        check();
    }
    drop(0);
    check();
    drop(2);
    check();
    drop(static_cast<Index>(vs.size()) - 1);
    check();
    for (std::size_t p = 6; p < 11; ++p) {
        add(p);
    }
    check();
    drop(1);
    drop(1);
    check();
    while (!vs.empty()) {
        drop(static_cast<Index>(vs.size()) - 1);
        check();
    }
}

TEST(Schur, BatchedAddsLeaveTheStatePerAddWouldHave) {
    IncrementalFixture fx;
    QpOptions opts;
    opts.max_schur_border_dimension = 100;
    opts.schur_condition_max = 1e300;
    detail::KktFactor kkt(0, hven::linear::DensePolicy::kNever);
    detail::factorize_checked(kkt, fx.K0);

    SchurComplement per_add(kkt, opts);
    SchurComplement batched(kkt, opts);
    per_add.add_border(fx.pool[0], fx.diag[0]);
    batched.add_border(fx.pool[0], fx.diag[0]);

    batched.begin_batch();
    for (std::size_t p = 1; p < 9; ++p) {
        per_add.add_border(fx.pool[p], fx.diag[p]);
        batched.add_border(fx.pool[p], fx.diag[p]);
        // Inside the batch no reader may see a stale factorization, and dim()
        // counts the recorded adds as the per-add stack does.
        EXPECT_EQ(batched.dim(), per_add.dim());
        EXPECT_TRUE(batched.needs_refactorization());
        EXPECT_TRUE(std::isinf(batched.cond_estimate()));
        EXPECT_THROW((void)batched.expected_neg_eigs_delta(), std::logic_error);
    }
    EXPECT_THROW(batched.drop_border(0), std::logic_error);
    EXPECT_THROW(batched.begin_batch(), std::logic_error);
    batched.end_batch();

    expect_batch_state(batched, per_add, bordered_matrix(fx, 9));

    // An empty batch changes nothing, and the stack keeps working afterwards.
    batched.begin_batch();
    batched.end_batch();
    batched.drop_border(3);
    per_add.drop_border(3);
    expect_batch_state(batched, per_add, bordered_matrix(fx, 9, /*dropped=*/3));
}

// The batch lands its columns with ONE multi-right-hand-side K0 solve (PF-4),
// on the sparse arm and on the dense arm, and the state is the per-add one
// (expect_batch_state) -- the K0 columns included, which its solve reads
// through C.
TEST(Schur, BatchLandsWithOneSolveOnEitherArm) {
    for (const auto policy :
         {hven::linear::DensePolicy::kNever, hven::linear::DensePolicy::kAlways}) {
        SCOPED_TRACE(policy == hven::linear::DensePolicy::kNever ? "sparse arm" : "dense arm");
        IncrementalFixture fx;
        QpOptions opts;
        opts.max_schur_border_dimension = 100;
        opts.schur_condition_max = 1e300;
        detail::KktFactor kkt(0, policy);
        detail::factorize_checked(kkt, fx.K0);

        SchurComplement per_add(kkt, opts);
        SchurComplement batched(kkt, opts);
        for (std::size_t p = 0; p < 9; ++p) {
            per_add.add_border(fx.pool[p], fx.diag[p]);
        }
        batched.begin_batch();
        for (std::size_t p = 0; p < 9; ++p) {
            batched.add_border(fx.pool[p], fx.diag[p]);
        }
        const Index solves_before = kkt.factor.counters().solve_count;
        batched.end_batch();
        EXPECT_EQ(kkt.factor.counters().solve_count - solves_before, 1);

        expect_batch_state(batched, per_add, bordered_matrix(fx, 9));
    }
}

// A K0 that can no longer be solved against (re-analyzed behind the stack's
// back, so every solve refuses): the per-add path throws at the batch's first
// add; the batch records every add, its one solve and the single-solve replay
// both throw, and end_batch() raises that throw with nothing landed -- the
// stack, the caller's earlier adds, is the per-add one.
TEST(Schur, BatchWhoseK0SolveThrowsLeavesThePerAddStack) {
    IncrementalFixture fx;
    QpOptions opts;
    opts.max_schur_border_dimension = 100;
    opts.schur_condition_max = 1e300;
    detail::KktFactor kkt(0, hven::linear::DensePolicy::kNever);
    detail::factorize_checked(kkt, fx.K0);

    SchurComplement per_add(kkt, opts);
    SchurComplement batched(kkt, opts);
    for (std::size_t p = 0; p < 3; ++p) {
        per_add.add_border(fx.pool[p], fx.diag[p]);
        batched.add_border(fx.pool[p], fx.diag[p]);
    }
    const double cond = per_add.cond_estimate();
    kkt.factor.analyze(fx.K0); // the numerics are gone: every solve throws

    EXPECT_THROW(per_add.add_border(fx.pool[3], fx.diag[3]), std::logic_error);
    batched.begin_batch();
    for (std::size_t p = 3; p < 7; ++p) {
        batched.add_border(fx.pool[p], fx.diag[p]);
    }
    EXPECT_THROW(batched.end_batch(), std::logic_error);

    EXPECT_EQ(batched.dim(), 3);
    EXPECT_EQ(batched.dim(), per_add.dim());
    // C is the pre-batch one, factorized again to the same evidence.
    EXPECT_EQ(std::bit_cast<std::uint64_t>(batched.cond_estimate()),
              std::bit_cast<std::uint64_t>(cond));
    EXPECT_EQ(batched.expected_neg_eigs_delta(), per_add.expected_neg_eigs_delta());
    // The batch is closed: a drop is accepted and lands on the right border.
    batched.drop_border(1);
    per_add.drop_border(1);
    EXPECT_EQ(batched.dim(), 2);
    EXPECT_EQ(std::bit_cast<std::uint64_t>(batched.cond_estimate()),
              std::bit_cast<std::uint64_t>(per_add.cond_estimate()));
}

#if !defined(__APPLE__)
// A batch on the retake (scaled/matched) numerics: solve_mat's scaled arm (D, then D's
// unscaling, on the scaled session) and its matched arm (the matched session)
// land the columns the per-add path's solve_vec lands (expect_batch_state),
// through ONE solve on the tier's session (none on the platform
// factor), and the bordered solve answers the bordered system. (MKL only: the
// retake tiers are the Pardiso sessions' -- iparm[12] for the matched one.)
TEST(Schur, BatchOnRetakeNumericsLandsThePerAddColumns) {
    for (const auto tier : {detail::PlatformRetake::kScaled, detail::PlatformRetake::kMatched}) {
        SCOPED_TRACE(tier == detail::PlatformRetake::kScaled ? "scaled" : "matched");
        IncrementalFixture fx;
        QpOptions opts;
        opts.max_schur_border_dimension = 100;
        opts.schur_condition_max = 1e300;
        detail::KktFactor kkt(0, hven::linear::DensePolicy::kNever);
        detail::factorize_checked(kkt, fx.K0);
        ASSERT_TRUE(detail::retake_in_place(kkt, fx.K0, tier));
        ASSERT_EQ(kkt.numerics, tier);

        SchurComplement per_add(kkt, opts);
        SchurComplement batched(kkt, opts);
        constexpr std::size_t kAdds = 9;
        for (std::size_t p = 0; p < kAdds; ++p) {
            per_add.add_border(fx.pool[p], fx.diag[p]);
        }
        batched.begin_batch();
        for (std::size_t p = 0; p < kAdds; ++p) {
            batched.add_border(fx.pool[p], fx.diag[p]);
        }
        // The batch's one solve runs on the tier's session, not the platform factor.
        const hven::linear::SymmetricFactor &session =
            tier == detail::PlatformRetake::kScaled ? *kkt.scaled_session : *kkt.matched_session;
        const Index session_before = session.counters().solve_count;
        const Index platform_before = kkt.factor.counters().solve_count;
        batched.end_batch();
        EXPECT_EQ(session.counters().solve_count - session_before, 1);
        EXPECT_EQ(kkt.factor.counters().solve_count - platform_before, 0);

        const Eigen::MatrixXd M = bordered_matrix(fx, static_cast<Index>(kAdds));
        expect_batch_state(batched, per_add, M);
        const Vec rhs = probe_rhs(IncrementalFixture::kN0, batched.dim());
        const Vec x = batched.solve(rhs);
        const Vec ref = M.fullPivLu().solve(rhs);
        EXPECT_LE((x - ref).cwiseAbs().maxCoeff(), 1e-9 * ref.cwiseAbs().maxCoeff());
    }
}

#endif

// A non-finite border inside a batch lands the stack the per-add path builds:
// every add committed, C screened as non-finite (factor_c), nothing thrown.
// Dropping the non-finite border gives both a healthy stack again.
TEST(Schur, BatchWithANonFiniteBorderLeavesThePerAddStack) {
    IncrementalFixture fx;
    QpOptions opts;
    detail::KktFactor kkt(0, hven::linear::DensePolicy::kNever);
    detail::factorize_checked(kkt, fx.K0);
    const double nan_d = std::numeric_limits<double>::quiet_NaN();

    SchurComplement per_add(kkt, opts);
    per_add.add_border(fx.pool[0], fx.diag[0]);
    per_add.add_border(fx.pool[1], fx.diag[1]);
    EXPECT_NO_THROW(per_add.add_border(fx.pool[2], nan_d));
    per_add.add_border(fx.pool[3], fx.diag[3]);

    SchurComplement batched(kkt, opts);
    batched.add_border(fx.pool[0], fx.diag[0]);
    batched.begin_batch();
    batched.add_border(fx.pool[1], fx.diag[1]);
    batched.add_border(fx.pool[2], nan_d);
    batched.add_border(fx.pool[3], fx.diag[3]);
    EXPECT_NO_THROW(batched.end_batch());

    EXPECT_EQ(batched.dim(), per_add.dim());
    EXPECT_EQ(batched.dim(), 4);
    EXPECT_TRUE(batched.needs_refactorization());
    EXPECT_TRUE(per_add.needs_refactorization());
    EXPECT_THROW((void)batched.expected_neg_eigs_delta(), std::logic_error);

    // Both stacks keep their borders at their original indices, and dropping
    // the non-finite one lands on it.
    batched.drop_border(2);
    per_add.drop_border(2);
    EXPECT_EQ(batched.dim(), 3);
    EXPECT_FALSE(batched.needs_refactorization());
    EXPECT_FALSE(per_add.needs_refactorization());
}
