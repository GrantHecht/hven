// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The Farkas row-half verifier (QpEngine::farkas_certifies) on products that UNDERFLOW. Its rounded
// test widens w = A'y by a RELATIVE bound (gamma * |A|'|y|) and floors the final sum by a relative
// term; a product a_ij y_j below the subnormal range (or rounded inside it, to an absolute
// 2^-1075) leaves w and |A|'|y| short by an amount neither covers, and a bound of up to
// infinite_bound magnifies it. Every fixture below is FEASIBLE by construction (a feasible point
// is named, and its feasibility checked exactly in rational arithmetic outside this file:
// a separate script), so any `true` is a wrong answer; the
// rounded test alone returned true on T1-T5 and T8 (same script, a line-by-line replay).
//
// Sign convention (farkas_unbounded's): rows Ae x = be, Ai x <= bi, y_i >= 0; w = Ae'y_e + Ai'y_i;
// the QP is infeasible iff some y has min_{l<=x<=u} w'x > y'b.

#include <cmath>
#include <cstdint>
#include <limits>
#include <random>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/walk/exact_sum.h>
#include <hven/detail/qp/walk/walk_engine.h>

#include "qp/support/exact_data.h"
#include "qp/support/qp_engine_ordinary_access.h"

using namespace hven;
using namespace hven::detail;
using hven::exact_data::between;

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();

QpProblem make_qp(const Eigen::MatrixXd &ae, const Vec &be, const Eigen::MatrixXd &ai,
                  const Vec &bi, const Vec &lo, const Vec &up, double ib) {
    const Index n = lo.size();
    QpProblem qp;
    qp.H = Eigen::SparseMatrix<double>(n, n);
    qp.H.setIdentity();
    qp.g = Vec::Zero(n);
    if (ae.rows() > 0) {
        qp.Ae = ae.sparseView(0.0, 0.0); // keep every nonzero, subnormals included
    } else {
        qp.Ae.resize(0, n);
    }
    qp.be = be;
    if (ai.rows() > 0) {
        qp.Ai = ai.sparseView(0.0, 0.0);
    } else {
        qp.Ai.resize(0, n);
    }
    qp.bi = bi;
    qp.lower = lo;
    qp.upper = up;
    qp.infinite_bound = ib;
    return qp;
}

Vec vec(std::initializer_list<double> v) {
    Vec out(static_cast<Index>(v.size()));
    Index k = 0;
    for (const double d : v) {
        out(k++) = d;
    }
    return out;
}

Eigen::MatrixXd mat(Index r, Index c, std::initializer_list<double> v) {
    Eigen::MatrixXd m(r, c);
    Index k = 0;
    for (const double d : v) {
        m(k / c, k % c) = d;
        ++k;
    }
    return m;
}

bool verifies(const QpProblem &qp, const Vec &y_e, const Vec &y_i) {
    const QpOptions opts; // feasibility_tol 1e-9
    const QpEngine eng(opts, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{});
    return QpEngineTestAccess::farkas_certifies(eng, qp, Vec::Zero(qp.n()), opts, y_e, y_i);
}

const Eigen::MatrixXd kNone(0, 0);

} // namespace

// ---- ExactAccumulator ---------------------------------------------------------------------------

TEST(ExactAccumulator, SignsOfTinyResiduesAfterHugeCancellations) {
    ExactAccumulator a;
    a.add_product({0x1p970, 0x1p970, 0x1p970});
    a.add_product({0x1p-1074, 0x1p-1074, 0x1p-1074}); // 2^-3222, the smallest triple product
    a.add_product({0x1p970, 0x1p970, 0x1p970}, /*negate=*/true);
    EXPECT_EQ(a.sign(), ExactSign::kPositive);
    a.add_product({0x1p-1074, 0x1p-1074, 0x1p-1074}, true);
    EXPECT_EQ(a.sign(), ExactSign::kZero);
    a.add_product({0x1p-1074, 0x1p-1074, 0x1p-1074}, true);
    EXPECT_EQ(a.sign(), ExactSign::kNegative);
    a.clear();
    EXPECT_EQ(a.sign(), ExactSign::kZero);
}

TEST(ExactAccumulator, AProductThatUnderflowsInDoubleIsStillCounted) {
    // 1e-26 * 1e-298 == 0 in binary64; exactly it is positive.
    ASSERT_EQ(1e-26 * 1e-298, 0.0);
    ExactAccumulator a;
    a.add_product({1e-26, 1e-298});
    EXPECT_EQ(a.sign(), ExactSign::kPositive);
    a.add_product({-1e-26, 1e-298}); // the exact negative: an exact zero
    EXPECT_EQ(a.sign(), ExactSign::kZero);
}

TEST(ExactAccumulator, ZeroFactorsAddNothingAndNonFiniteRefuses) {
    ExactAccumulator a;
    a.add_product({0.0, 1e300, 1e300});
    EXPECT_EQ(a.sign(), ExactSign::kZero);
    a.add_product({0.0, kInf}); // 0 * inf has no exact value
    EXPECT_EQ(a.sign(), ExactSign::kRefused);
    a.clear();
    a.add_product({std::numeric_limits<double>::quiet_NaN()});
    EXPECT_EQ(a.sign(), ExactSign::kRefused);
    a.clear();
    a.add_product({-3.0});
    EXPECT_EQ(a.sign(), ExactSign::kNegative);
}

TEST(ExactAccumulator, OrderIndependentOnRandomSumsWithExactCancellation) {
    // Random products of 1..3 factors over the whole binary64 range, then the same terms negated
    // in another order: always an exact zero; plus one smallest subnormal: always its sign.
    std::mt19937_64 g(20261213);
    for (int c = 0; c < 2000; ++c) {
        struct T {
            int k;
            double f[3];
        };
        std::vector<T> t(1 + g() % 40);
        for (T &x : t) {
            x.k = 1 + static_cast<int>(g() % 3);
            for (double &f : x.f) {
                const double size = between(g, -1.0, 1.0); // one draw per statement
                const int e = static_cast<int>(g() % 2075) - 1074;
                f = std::ldexp(size, e / x.k);
            }
        }
        ExactAccumulator a;
        const auto add = [&](const T &x, bool neg) {
            if (x.k == 1) {
                a.add_product({x.f[0]}, neg);
            } else if (x.k == 2) {
                a.add_product({x.f[0], x.f[1]}, neg);
            } else {
                a.add_product({x.f[0], x.f[1], x.f[2]}, neg);
            }
        };
        for (const T &x : t) {
            add(x, false);
        }
        for (std::size_t k = t.size(); k-- > 0;) {
            add(t[k], true);
        }
        ASSERT_EQ(a.sign(), ExactSign::kZero) << "case " << c;
        const bool neg = (g() & 1) != 0;
        a.add_product({0x1p-1074}, neg);
        ASSERT_EQ(a.sign(), neg ? ExactSign::kNegative : ExactSign::kPositive) << "case " << c;
    }
}

TEST(ExactAccumulator, AFactorCountOutsideOneToThreeRefuses) {
    ExactAccumulator a;
    a.add_product({0x1p970, 0x1p970, 0x1p970, 0x1p970}); // beyond the digit buffers: refused
    EXPECT_EQ(a.sign(), ExactSign::kRefused);
    a.clear();
    a.add_product({});
    EXPECT_EQ(a.sign(), ExactSign::kRefused);
    a.clear();
    a.add_product({2.0, 3.0, 5.0});
    EXPECT_EQ(a.sign(), ExactSign::kPositive);
}

// ---- farkas_certifies: feasible QPs the rounded test certified ----------------------------------

// T1, the reviewer's: 1e-26 x = -5e-8, |x| <= 1e19, feasible at x = -5e18.
// fl(1e-26 * 1e-298) = 0, so w = |w| = 0 and y'b ~ -5e-306 beats the margin ~1e-306; exactly the
// box minimum is ~ -1e-305 < y'b.
TEST(FarkasUnderflow, TheReviewersCounterexampleIsNotACertificate) {
    const QpProblem qp =
        make_qp(mat(1, 1, {1e-26}), vec({-5e-8}), kNone, Vec(0), vec({-1e19}), vec({1e19}), 1e20);
    EXPECT_FALSE(verifies(qp, vec({1e-298}), Vec(0)));
}

// T2: a residual-sized y (the engine's first candidate is the residual at x) on a subnormal
// coefficient, finite bounds near the top of the range (infinite_bound = +inf, legal).
// 1e-316 x = -1.5e-8, |x| <= 1.6e308: feasible at x ~ -1.5e308.
TEST(FarkasUnderflow, AResidualSizedMultiplierOnASubnormalCoefficientIsNotACertificate) {
    const QpProblem qp = make_qp(mat(1, 1, {1e-316}), vec({-1.5e-8}), kNone, Vec(0),
                                 vec({-1.6e308}), vec({1.6e308}), kInf);
    EXPECT_FALSE(verifies(qp, vec({1.5e-8}), Vec(0)));
}

// T3: a thousand inequality rows 1e-26 x <= -5e-8, each product 1e-26 * 2e-298 below half the
// smallest subnormal: every one rounds to 0, their exact sum (2e-321) is representable.
TEST(FarkasUnderflow, ManyProductsEachBelowTheSubnormalRangeAreNotDropped) {
    constexpr Index m = 1000;
    const Eigen::MatrixXd ai = Eigen::MatrixXd::Constant(m, 1, 1e-26);
    const QpProblem qp =
        make_qp(kNone, Vec(0), ai, Vec::Constant(m, -5e-8), vec({-1e19}), vec({1e19}), 1e20);
    EXPECT_FALSE(verifies(qp, Vec(0), Vec::Constant(m, 2e-298)));
}

// T4: a column with one infinite bound (its coefficient read exactly by ExactSum, in range)
// beside the bounded column whose product underflows. Feasible at (0, -5e18).
TEST(FarkasUnderflow, AnUnboundedNeighbourDoesNotShieldTheBoundedColumn) {
    const QpProblem qp = make_qp(mat(1, 2, {1e300, 1e-26}), vec({-5e-8}), kNone, Vec(0),
                                 vec({0.0, -1e19}), vec({kInf, 1e19}), 1e20);
    EXPECT_FALSE(verifies(qp, vec({1e-298}), Vec(0)));
}

// T5: one row, a huge and a tiny coefficient; the huge column's term is exact, the tiny one is
// lost. Feasible at (0, -5e18).
TEST(FarkasUnderflow, AMixedHugeAndTinyRowIsNotACertificate) {
    const QpProblem qp = make_qp(mat(1, 2, {1e10, 1e-26}), vec({-5e-8}), kNone, Vec(0),
                                 vec({0.0, -1e19}), vec({1.0, 1e19}), 1e20);
    EXPECT_FALSE(verifies(qp, vec({1e-298}), Vec(0)));
}

// T6: a subnormal right-hand side (y'b underflows). The rounded test already refused this one;
// the exact reading must too.
TEST(FarkasUnderflow, ASubnormalRightHandSideIsNotACertificate) {
    const QpProblem qp =
        make_qp(mat(1, 1, {1e-26}), vec({-5e-320}), kNone, Vec(0), vec({-1e19}), vec({1e19}), 1e20);
    EXPECT_FALSE(verifies(qp, vec({1e-298}), Vec(0)));
    EXPECT_FALSE(verifies(qp, vec({1.0}), Vec(0)));
}

// T7: |A|'|y| overflows (and A'y cancels to 0). Feasible at 0; refused.
TEST(FarkasUnderflow, AnOverflowingMagnitudeIsNotACertificate) {
    const QpProblem qp = make_qp(mat(1, 2, {1e300, -1e300}), vec({0.0}), kNone, Vec(0),
                                 vec({-1.0, -1.0}), vec({1.0, 1.0}), 1e20);
    EXPECT_FALSE(verifies(qp, vec({1e10}), Vec(0)));
    EXPECT_FALSE(verifies(qp, vec({-1e300}), Vec(0)));
}

// T8 (found by random search): ordinary data, a FIXED variable, a subnormal multiplier -- the
// margin underflows with y, and the rounding of the subnormal products decides.
TEST(FarkasUnderflow, ASubnormalMultiplierOnOrdinaryDataIsNotACertificate) {
    const double a = 0x1.59249572e1a8cp-45;
    const double b = -0x1.7028934da2301p-20;
    const double x = -0x1.111237e502b1cp+25;
    const QpProblem qp = make_qp(kNone, Vec(0), mat(1, 1, {a}), vec({b}), vec({x}), vec({x}), 1e20);
    EXPECT_FALSE(verifies(qp, Vec(0), vec({0x0.00000032a1084p-1022})));
}

// ---- honest certificates stay certificates ------------------------------------------------------

// H1: T1's structure made infeasible (1e-26 * 1e19 = 1e-7 < 2e-7), multiplier 1.
TEST(FarkasUnderflow, AnHonestCertificateOnTinyDataStillCertifies) {
    const QpProblem qp =
        make_qp(mat(1, 1, {1e-26}), vec({-2e-7}), kNone, Vec(0), vec({-1e19}), vec({1e19}), 1e20);
    EXPECT_TRUE(verifies(qp, vec({1.0}), Vec(0)));
}

// H2: T2's structure made infeasible (1e-316 * 1.6e308 ~ 1.6e-8 < 1e-7), residual-sized y.
TEST(FarkasUnderflow, AnHonestCertificateOnASubnormalCoefficientStillCertifies) {
    const QpProblem qp = make_qp(mat(1, 1, {1e-316}), vec({-1e-7}), kNone, Vec(0), vec({-1.6e308}),
                                 vec({1.6e308}), kInf);
    EXPECT_TRUE(verifies(qp, vec({1e-7}), Vec(0)));
}

// H3: the exact value must clear the MARGIN, not just zero. T1's structure with b = -1.05e-7 is
// infeasible by 5e-9, inside the row's tolerance (10 * 1e-9): exactly S = 1.05e-305 - 1e-305
// ~ 5e-307 > 0 but below the threshold 10 * 1e-9 * 1e-298 = 1e-306, so y is not a certificate
// (the rounded test, reading w = 0, accepts it). b = -1.2e-7 (S ~ 2e-306) still certifies.
TEST(FarkasUnderflow, TheExactValueMustClearTheMarginNotJustZero) {
    const QpProblem within = make_qp(mat(1, 1, {1e-26}), vec({-1.05e-7}), kNone, Vec(0),
                                     vec({-1e19}), vec({1e19}), 1e20);
    EXPECT_FALSE(verifies(within, vec({1e-298}), Vec(0)));
    const QpProblem beyond =
        make_qp(mat(1, 1, {1e-26}), vec({-1.2e-7}), kNone, Vec(0), vec({-1e19}), vec({1e19}), 1e20);
    EXPECT_TRUE(verifies(beyond, vec({1e-298}), Vec(0)));
}

// ---- property: on a FEASIBLE QP no y certifies --------------------------------------------------

// Random small systems over the whole binary64 range (subnormal coefficients, bounds up to 2^1000,
// infinite_bound 1e20 or +inf, infinite bounds), made feasible WITHOUT rounding: the point x* has
// one nonzero coordinate, a power of two 2^k, so a_jc * 2^k is exact (k is chosen so it neither
// underflows nor overflows); be_j is that product, bi_j = fl(a_jc 2^k + s) with s >= 0 (>= the
// exact product, rounding being monotone), and the box is widened around x* by rounded offsets in
// the outward direction. Any y the verifier accepts is a wrong answer. Multipliers span 2^-1074
// . 2^60 (subnormal ones included: the margin underflows with them). The same generator, run
// against a line-by-line replay of the pre-fix rounded test (that script's sibling,
// a property-test script), finds false certificates.
TEST(FarkasUnderflow, PropertyNoMultiplierCertifiesAFeasibleQp) {
    std::mt19937_64 g(0xFA4C5);
    const auto mag = [&](int lo, int hi) {
        const int e = lo + static_cast<int>(g() % static_cast<std::uint64_t>(hi - lo + 1));
        const double sign = (g() & 1) != 0 ? -1.0 : 1.0; // one draw per statement
        return sign * std::ldexp(between(g, 0.5, 2.0), e);
    };
    int certified = 0;
    int cases = 0;
    for (int c = 0; c < 4000; ++c) {
        const Index n = 1 + static_cast<Index>(g() % 3);
        const Index me = static_cast<Index>(g() % 3);
        const Index mi = static_cast<Index>(g() % 3);
        if (me + mi == 0) {
            continue;
        }
        const Index col = static_cast<Index>(g() % static_cast<std::uint64_t>(n));
        const int k = -40 + static_cast<int>(g() % 81); // x*_col = 2^k
        const double xs = std::ldexp(1.0, k);
        Eigen::MatrixXd ae = Eigen::MatrixXd::Zero(me, n);
        Eigen::MatrixXd ai = Eigen::MatrixXd::Zero(mi, n);
        const auto coeff = [&]() {
            // Keep a * 2^k inside the normal range so the right-hand side is exact.
            return (g() % 5 == 0) ? 0.0 : mag(-1020 + 40, 960);
        };
        for (Index j = 0; j < me; ++j) {
            for (Index i = 0; i < n; ++i) {
                ae(j, i) = (i == col || g() % 2 == 0) ? coeff() : 0.0;
            }
        }
        for (Index j = 0; j < mi; ++j) {
            for (Index i = 0; i < n; ++i) {
                ai(j, i) = (i == col || g() % 2 == 0) ? coeff() : 0.0;
            }
        }
        // A few subnormal coefficients on columns other than x*'s (exactness of b unaffected).
        for (Index i = 0; i < n; ++i) {
            if (i != col && g() % 3 == 0) {
                if (me > 0) {
                    ae(static_cast<Index>(g() % static_cast<std::uint64_t>(me)), i) =
                        mag(-1074, -1023);
                }
                if (mi > 0) {
                    ai(static_cast<Index>(g() % static_cast<std::uint64_t>(mi)), i) =
                        mag(-1074, -1023);
                }
            }
        }
        Vec be(me);
        Vec bi(mi);
        for (Index j = 0; j < me; ++j) {
            be(j) = ae(j, col) * xs; // exact: a power-of-two scaling inside the normal range
        }
        for (Index j = 0; j < mi; ++j) {
            const double s = (g() % 2 == 0) ? 0.0 : std::abs(mag(-1074, 20));
            bi(j) = ai(j, col) * xs + s; // >= the exact product
        }
        const double ib = (g() % 2 == 0) ? 1e20 : kInf;
        Vec lo(n);
        Vec up(n);
        for (Index i = 0; i < n; ++i) {
            const double xi = i == col ? xs : 0.0;
            const auto off = [&]() {
                switch (g() % 4) {
                case 0:
                    return 0.0;
                case 1:
                    return kInf;
                default:
                    return std::abs(mag(-1074, 1000));
                }
            };
            lo(i) = xi - off(); // <= xi (monotone rounding), possibly -inf
            up(i) = xi + off();
        }
        const QpProblem qp = make_qp(me > 0 ? ae : kNone, be, mi > 0 ? ai : kNone, bi, lo, up, ib);
        for (int r = 0; r < 8; ++r) {
            Vec ye(me);
            Vec yi(mi);
            const int top = (r % 2 == 0) ? -1000 : 60; // half the draws entirely tiny
            for (Index j = 0; j < me; ++j) {
                ye(j) = mag(-1074, top);
            }
            for (Index j = 0; j < mi; ++j) {
                yi(j) = std::abs(mag(-1074, top));
            }
            ++cases;
            if (verifies(qp, ye, yi)) {
                ++certified;
                ADD_FAILURE() << "feasible QP certified infeasible: case " << c << " draw " << r;
            }
        }
    }
    EXPECT_EQ(certified, 0);
    EXPECT_GT(cases, 20000);
}

// ---- end to end: QpEngine::solve, default options -----------------------------------------------

namespace {
// One equality row sum_i a x_i = b over n columns, |x_i| <= bound, infinite_bound = +inf (legal:
// every finite bound is then a bound). H = I, g = 0.
QpProblem wide_row(Index n, double a, double b, double bound) {
    QpProblem qp;
    qp.H = Eigen::SparseMatrix<double>(n, n);
    qp.H.setIdentity();
    qp.g = Vec::Zero(n);
    std::vector<Eigen::Triplet<double>> t;
    t.reserve(static_cast<std::size_t>(n));
    for (Index i = 0; i < n; ++i) {
        t.emplace_back(0, i, a);
    }
    SpMatRM ae(1, n);
    ae.setFromTriplets(t.begin(), t.end());
    qp.Ae = ae;
    qp.be = Vec::Constant(1, b);
    qp.Ai.resize(0, n);
    qp.bi = Vec(0);
    qp.lower = Vec::Constant(n, -bound);
    qp.upper = Vec::Constant(n, bound);
    qp.infinite_bound = kInf;
    return qp;
}

QpStatus solve_status(const QpProblem &qp, bool converged_refinement) {
    const QpOptions opts;
    hven::detail::QpExperimental xo;
    xo.converged_refinement = converged_refinement;
    const QpEngine eng(opts, 0, hven::linear::DensePolicy::kNever, xo);
    return eng.solve(qp).status;
}
} // namespace

// FEASIBLE (exactly: n a B = 4e5 * fl(2e-319) * 1.7e308 ~ 1.36e-5 >= 1.1e-5, x_i ~ -1.4e308). The
// walk ends at x ~ 0 with the row's residual 1.1e-5 structural, and the terminal classification's
// first candidate, the residual y = 1.1e-5, has every product a y below half the smallest
// subnormal: the rounded test read w = 0 and ended kInfeasible (MEASURED before the fix, both
// converged_refinement settings: terminal_farkas_certificates = 1, status kInfeasible).
TEST(FarkasUnderflowEngine, AFeasibleQpWithUnderflowingProductsIsNotDeclaredInfeasible) {
    const QpProblem qp = wide_row(400000, 2e-319, -1.1e-5, 1.7e308);
    for (const bool cr : {false, true}) {
        EXPECT_NE(solve_status(qp, cr), QpStatus::kInfeasible) << "converged_refinement=" << cr;
    }
}

// The same row made infeasible (n a B ~ 1.36e-5 < 1.6e-5): the exact reading keeps the verdict.
TEST(FarkasUnderflowEngine, TheInfeasibleTwinIsStillDeclaredInfeasible) {
    const QpProblem qp = wide_row(400000, 2e-319, -1.6e-5, 1.7e308);
    for (const bool cr : {false, true}) {
        EXPECT_EQ(solve_status(qp, cr), QpStatus::kInfeasible) << "converged_refinement=" << cr;
    }
}

// ---- the threshold's sign (fail closed) ---------------------------------------------------------
//
// farkas_certifies proves infeasibility from S = min_box w'x - y'b > T only for T >= 0 (Lean:
// certifies_infeasible, proofs/lean (QpKernelProofs), merged separately). T = 10 * margin and the
// margin sums |y| * row_tolerance(rs, 0, opts); row_tolerance is max(feasibility_tol * rs,
// min(dual_regularization * 0, ...)), so feasibility_tol < 0 with dual_regularization = +inf
// (inf * 0 = NaN; std::max returns the negative term) makes T < 0. Both options are invalid at the
// SQP boundary (sqp_options.cpp) but reach farkas_certifies through a QpEngine handed options
// directly. A negative or NaN threshold never certifies.
namespace {
bool certifies_with(const QpProblem &qp, const Vec &y_i, const QpOptions &opts) {
    const QpEngine eng(QpOptions{}, 0, hven::linear::DensePolicy::kNever,
                       hven::detail::QpExperimental{});
    return QpEngineTestAccess::farkas_certifies(eng, qp, Vec::Zero(qp.n()), opts, Vec::Zero(0),
                                                y_i);
}
} // namespace

TEST(FarkasThreshold, ANegativeOrNanThresholdNeverCertifies) {
    // FEASIBLE: x in [0, 1], the row x <= 1. y_i = 1 gives S = 0 - 1 = -1: no certificate, yet
    // S > T = 10 * (-1) * 1 = -10, which the rounded and the exact test would both pass.
    const QpProblem feasible =
        make_qp(kNone, Vec(0), mat(1, 1, {1.0}), vec({1.0}), vec({0.0}), vec({1.0}), 1e20);
    QpOptions negative;
    negative.feasibility_tol = -1.0;
    negative.dual_regularization = kInf;
    EXPECT_FALSE(certifies_with(feasible, vec({1.0}), negative));
    QpOptions nan_tol;
    nan_tol.feasibility_tol = std::numeric_limits<double>::quiet_NaN();
    EXPECT_FALSE(certifies_with(feasible, vec({1.0}), nan_tol));
    EXPECT_FALSE(certifies_with(feasible, vec({1.0}), QpOptions{}));

    // INFEASIBLE: x in [0, 1], the row -x <= -2. y_i = 1 gives S = -1 + 2 = 1 > T: certified under
    // valid options; under the invalid pair the threshold is negative and nothing is certified
    // (fail closed: a kInfeasible can only become a non-certified outcome, never the reverse).
    const QpProblem infeasible =
        make_qp(kNone, Vec(0), mat(1, 1, {-1.0}), vec({-2.0}), vec({0.0}), vec({1.0}), 1e20);
    EXPECT_TRUE(certifies_with(infeasible, vec({1.0}), QpOptions{}));
    EXPECT_FALSE(certifies_with(infeasible, vec({1.0}), negative));
    EXPECT_FALSE(certifies_with(infeasible, vec({1.0}), nan_tol));
}
