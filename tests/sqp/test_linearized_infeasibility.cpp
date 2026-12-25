// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_linearized_infeasibility.cpp -- the exact check behind an infeasibility claim
// (detail/sqp/globalization/linearized_infeasibility.h), called directly: the points at which a
// solve would end are given, not reached. Each expected value is a hand calculation that stands
// beside it; nothing here is copied from a run.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <random>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/sqp/globalization/linearized_infeasibility.h>

#include "qp/support/cert_exact_oracle.h"

#if defined(__x86_64__) || defined(_M_X64)
#include <xmmintrin.h>
#endif

namespace {

using hven::Vec;
using hven::detail::linearized_rounding_margin;
using hven::detail::linearized_rows_excluded;
using hven::detail::LinearizedInfeasibility;
using hven::detail::LinearizedRows;
using hven::detail::prove_linearized_infeasible;
namespace cert = hven::detail::cert;

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kBig = 1e20; // the default infinite_bound
using Rows = std::vector<std::vector<double>>;

Vec vec(const std::vector<double> &v) {
    return Eigen::Map<const Vec>(v.data(), static_cast<Eigen::Index>(v.size()));
}

// One system: values, Jacobians, point, bounds and weights.
struct System {
    LinearizedRows rows;
    Vec lower, upper, y_e, y_i;

    System(std::vector<double> x, std::vector<double> lo, std::vector<double> up) {
        rows.x = vec(x);
        lower = vec(lo);
        upper = vec(up);
        equalities({}, {}, {});
        inequalities({}, {}, {});
    }
    System &equalities(const std::vector<double> &c, const Rows &j, const std::vector<double> &y) {
        rows.ce = vec(c);
        rows.Je = matrix(j);
        y_e = vec(y);
        return *this;
    }
    System &inequalities(const std::vector<double> &c, const Rows &j,
                         const std::vector<double> &y) {
        rows.ci = vec(c);
        rows.Ji = matrix(j);
        y_i = vec(y);
        return *this;
    }
    [[nodiscard]] LinearizedInfeasibility prove(double infinite_bound = kBig) const {
        return prove_linearized_infeasible(rows.x, rows, lower, upper, y_e, y_i, infinite_bound);
    }
    [[nodiscard]] double margin() const {
        return linearized_rounding_margin(rows, lower, upper, y_e, y_i);
    }
    [[nodiscard]] bool excluded(double distance, double t) const {
        return linearized_rows_excluded(rows, lower, upper, y_e, y_i, distance, t);
    }

  private:
    Eigen::SparseMatrix<double, Eigen::RowMajor> matrix(const Rows &j) const {
        Eigen::SparseMatrix<double, Eigen::RowMajor> m(static_cast<Eigen::Index>(j.size()),
                                                       rows.x.size());
        for (std::size_t r = 0; r < j.size(); ++r) {
            for (std::size_t k = 0; k < j[r].size(); ++k) {
                m.insert(static_cast<Eigen::Index>(r), static_cast<Eigen::Index>(k)) = j[r][k];
            }
        }
        m.makeCompressed();
        return m;
    }
};

void expect_proof(const System &s) {
    const LinearizedInfeasibility r = s.prove();
    EXPECT_TRUE(r.proved);
    EXPECT_EQ(r.distance, "") << "a proof needs no distance";
}
void expect_distance(const System &s, const std::string &distance) {
    const LinearizedInfeasibility r = s.prove();
    EXPECT_FALSE(r.proved);
    EXPECT_EQ(r.distance, distance);
}

// 1 - x/1e6 <= 0 at 0: feasible, solved by x = 1e6.
System small_slope(double lo, double up) {
    System s({0.0}, {lo}, {up});
    s.inequalities({1.0}, {{-1e-6}}, {1.0});
    return s;
}

TEST(LinearizedInfeasibility, ASmallSlopeInAFreeVariableIsNoProof) {
    expect_distance(small_slope(-kInf, kInf), "9.99e+05");
    // Half-bounded: the open side is the one that matters.
    expect_distance(small_slope(0.0, kInf), "9.99e+05");
    // Bounded, and the bounds admit the solution: no side is open, so there is no distance.
    expect_distance(small_slope(0.0, 2e6), "");
}

TEST(LinearizedInfeasibility, TheSameSlopeUnderARealBoundIsAProof) {
    expect_proof(small_slope(-1e5, 1e5)); // the gap is 1 - 0.1
    // The other side open does not matter: moving down raises the row.
    expect_proof(small_slope(-kInf, 1e5));
}

TEST(LinearizedInfeasibility, ASubnormalSlopeInAFreeVariableIsNoProof) {
    // Solved by x = 1e312 in the reals; a slope scaled by a small factor would read 0.
    System s({0.0}, {-kInf}, {kInf});
    s.inequalities({1.0}, {{-1e-312}}, {1.0});
    EXPECT_FALSE(s.prove().proved);
}

TEST(LinearizedInfeasibility, ACurvedRowWithASmallSlope) {
    // 1 - 1e-8 x + h (x - z)^2 at x = z: value 1 - 1e-8 x, slopes (-1e-8, 0).
    const auto at = [](double p, double lo, double up) {
        System s({p, p}, {lo, lo}, {up, up});
        s.inequalities({1.0 - 1e-8 * p}, {{-1e-8, 0.0}}, {1.0});
        return s;
    };
    EXPECT_FALSE(at(50.0, -kInf, kInf).prove().proved);
    EXPECT_FALSE(at(5.0, -kInf, kInf).prove().proved);
    EXPECT_FALSE(at(200.0, 0.0, 2e8).prove().proved); // feasible at 1e8
    expect_proof(at(200.0, 0.0, 5e7));                // 1 - 0.5
    expect_proof(at(200.0, 0.0, 9e5));                // 1 - 0.009
}

TEST(LinearizedInfeasibility, ASquarePlusOne) {
    const auto at = [](double p, double bound) {
        System s({p}, {-bound}, {bound});
        s.inequalities({p * p + 1.0}, {{2.0 * p}}, {1.0});
        return s;
    };
    expect_proof(at(0.0, kInf));
    expect_proof(at(0.0, 1e6));
    expect_distance(at(1e-9, kInf), "4.99e+08"); // solved from 1/(2e-9) = 5e8 on
    expect_proof(at(1e-9, 1e6));                 // 1 - 2e-9 * 1e6
}

TEST(LinearizedInfeasibility, AFeasibleProblemCanHaveAnInfeasibleLinearization) {
    System cube({0.0, 0.0, 0.0}, {-kInf, -kInf, -kInf}, {kInf, kInf, kInf});
    cube.equalities({-1.0}, {{0.0, 0.0, 0.0}}, {-1.0}); // xyz = 1 at the origin
    expect_proof(cube);
}

TEST(LinearizedInfeasibility, ContradictoryRowsNeedExactWeights) {
    // x1 + x2 = 1 and x1 + x2 = 2 at (0.4, 0.4), free. Weights (1, -1) up to the tolerance of a
    // restoration: the rounded ones are exact.
    System pair({0.4, 0.4}, {-kInf, -kInf}, {kInf, kInf});
    pair.equalities({-0.2, -1.2}, {{1.0, 1.0}, {1.0, 1.0}}, {1.0 - 1e-10, -1.0});
    expect_proof(pair);
    pair.y_e(0) = 1.0 - 9e-7; // beyond half of 2^-20, inside half of 2^-10
    expect_proof(pair);
    // 3x <= 3 and 7x >= 14, free: infeasible, but 3 - 7 fl(3/7) is 1.7e-16 and not 0.
    System far({2.0}, {-kInf}, {kInf});
    far.inequalities({3.0, 0.0}, {{3.0}, {-7.0}}, {1.0, 3.0 / 7.0});
    expect_distance(far, "1.80e+16");
    far.y_i = vec({7.0, 3.0});
    expect_proof(far);
}

TEST(LinearizedInfeasibility, TheProofNeedsTheWeightOfEveryRowThatItTakes) {
    // 3x = 3 and -3x = 1 at 1, free. The weight 0 on the second row leaves nothing to add up.
    System pair({1.0}, {-kInf}, {kInf});
    pair.equalities({0.0, -4.0}, {{3.0}, {-3.0}}, {-1.0, -1.0});
    expect_proof(pair);
    pair.y_e(1) = 0.0;
    EXPECT_FALSE(pair.prove().proved);
}

TEST(LinearizedInfeasibility, TheDistanceIsTheLargestOfTheWeightsTried) {
    // The same two rows with the weight off by 1e-9: the slope 7e-9 gives 3/7e-9 = 4.28e8; rounded
    // to 2^-20 the slope is 2^-19 and gives 1.57e6.
    System far({2.0}, {-kInf}, {kInf});
    far.inequalities({3.0, 0.0}, {{3.0}, {-7.0}}, {1.0, 3.0 / 7.0 + 1e-9});
    expect_distance(far, "4.28e+08");
}

TEST(LinearizedInfeasibility, TheDistanceCountsOnlyTheOpenDirections) {
    // 3 - x/1e6 - y with 0 <= y <= 1 at (0, 1): y is at its bound and costs nothing.
    System s({0.0, 1.0}, {-kInf, 0.0}, {kInf, 1.0});
    s.inequalities({2.0}, {{-1e-6, -1.0}}, {1.0});
    expect_distance(s, "1.99e+06");
    // y away from its bound: its room of 1 is charged, and 1 is left of the gap.
    s.rows.x(1) = 0.0;
    s.rows.ci(0) = 3.0;
    expect_distance(s, "1.99e+06");
}

TEST(LinearizedInfeasibility, MixedBoundsAgainstTheSmallestDistance) {
    // Four variables: free, x2 >= 0, 0 <= x3 <= 1, x4 <= 10, at (1, 2, 0, -4), p = z - x:
    //   2 - 1e-3 p1 + 2e-3 p2 - 0.5 p3 + 3e-4 p4 <= 0,   0.15 - 5e-3 p2 + 0.25 p3 + 1e-4 p4 = 0.
    // The smallest M that admits a solution is 1238.8 (a linear program in fractions).
    System s({1.0, 2.0, 0.0, -4.0}, {-kInf, 0.0, 0.0, -kInf}, {kInf, kInf, 1.0, 10.0});
    s.equalities({0.15}, {{0.0, -5e-3, 0.25, 1e-4}}, {0.4});
    s.inequalities({2.0}, {{-1e-3, 2e-3, -0.5, 3e-4}}, {1.0});
    expect_distance(s, "1.23e+03");
}

TEST(LinearizedInfeasibility, TheDistanceEndsAtHalfTheInfiniteBound) {
    System s({0.0}, {-kInf}, {kInf});
    s.inequalities({1.0}, {{-1e-30}}, {1.0});
    EXPECT_EQ(s.prove(1e20).distance, "5.00e+19");
    EXPECT_EQ(s.prove(kInf).distance, "9.99e+29");
}

TEST(LinearizedInfeasibility, ThePrintedDistanceIsNeverAboveAVerifiedOne) {
    std::mt19937_64 gen(11);
    std::uniform_real_distribution<double> power(-12.0, 12.0);
    for (int k = 0; k < 2000; ++k) {
        const double slope = std::pow(10.0, power(gen));
        System s({0.0}, {-kInf}, {kInf});
        s.inequalities({1.0}, {{-slope}}, {1.0});
        const LinearizedInfeasibility r = s.prove(kInf);
        ASSERT_FALSE(r.proved);
        ASSERT_NE(r.distance, "") << slope;
        const double m = std::stod(r.distance);
        EXPECT_LE(m * slope, 1.0 + 1e-15) << slope;
        EXPECT_GE(m * slope, 0.989) << slope << ": three digits lose at most one percent";
        // 1 - slope * M > T with the neighbour of the printed number.
        EXPECT_TRUE(s.excluded(cert::succ(m), s.margin())) << slope;
    }
}

TEST(LinearizedInfeasibility, TheRightSideMovesToTheWeakNeighbour) {
    // One variable fixed at -1, linearized at 0, one row c + z = 0: solved exactly when c = 1. The
    // exact value behind a computed c = 1 + 2^-52 can be 1, so this is no proof, whatever the sign
    // of the weight; the next number is one.
    const double next = cert::succ(1.0);
    for (const double sign : {1.0, -1.0}) {
        System s({0.0}, {-sign}, {-sign});
        s.equalities({sign * next}, {{1.0}}, {sign});
        EXPECT_FALSE(s.excluded(kInf, 0.0)) << sign;
        s.rows.ce(0) = sign * cert::succ(next);
        EXPECT_TRUE(s.excluded(kInf, 0.0)) << sign;
    }
    System i({0.0}, {-1.0}, {-1.0});
    i.inequalities({next}, {{1.0}}, {1.0});
    EXPECT_FALSE(i.excluded(kInf, 0.0));
    i.rows.ci(0) = cert::succ(next);
    EXPECT_TRUE(i.excluded(kInf, 0.0));
}

// Sets flush-to-zero (on x86-64 with denormals-are-zero) and restores the environment.
class FlushToZero {
  public:
#if defined(__x86_64__) || defined(_M_X64) ||                                                      \
    (defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__)))
    static constexpr bool kSupported = true;
#else
    static constexpr bool kSupported = false;
#endif
    /// Whether a subnormal product is 0 now.
    static bool active() {
        const volatile double tiny = 0x1p-1030;
        const volatile double half = 0.5;
        const volatile double product = tiny * half;
        return product == 0.0;
    }

    explicit FlushToZero(bool on) {
#if defined(__x86_64__) || defined(_M_X64)
        saved_ = _mm_getcsr();
        if (on) {
            _mm_setcsr(static_cast<unsigned>(saved_) | 0x8040u);
        }
#elif defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__))
        __asm__ __volatile__("mrs %0, fpcr" : "=r"(saved_));
        const std::uint64_t set = saved_ | (on ? std::uint64_t{1} << 24 : std::uint64_t{0});
        __asm__ __volatile__("msr fpcr, %0" : : "r"(set));
#else
        (void)on;
#endif
    }
    ~FlushToZero() {
#if defined(__x86_64__) || defined(_M_X64)
        _mm_setcsr(static_cast<unsigned>(saved_));
#elif defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__))
        __asm__ __volatile__("msr fpcr, %0" : : "r"(saved_));
#endif
    }
    FlushToZero(const FlushToZero &) = delete;
    FlushToZero &operator=(const FlushToZero &) = delete;

  private:
    std::uint64_t saved_ = 0;
};

TEST(LinearizedInfeasibility, TinyValuesAreNoProofInEitherEnvironment) {
    // c + z = 0 linearized at 0 with z fixed, built in the normal environment.
    struct Case {
        const char *what;
        System system;
        bool proof;
    };
    std::vector<Case> cases;
    const auto add = [&](const char *what, double c, double z, bool proof) {
        for (const double sign : {1.0, -1.0}) {
            System s({0.0}, {sign * z}, {sign * z});
            s.equalities({sign * c}, {{1.0}}, {sign});
            cases.push_back({what, s, proof});
        }
    };
    add("solved by z = 2^-1030", -0x1p-1030, 0x1p-1030, false);
    add("solved by z = -2^-1030", 0x1p-1030, -0x1p-1030, false);
    // A value 2^-1022 minus a constraint bound of 2^-1023 that is read as 0: the exact difference
    // is 2^-1023, and z = -2^-1023 solves the row.
    add("a flushed constraint bound", 0x1p-1022, -0x1p-1023, false);
    // Both read as 0: 1.5 * 2^-1023 - (-1.5 * 2^-1023) gives c = 0, and the exact difference is
    // 1.5 * 2^-1022, more than 2^-1022.
    add("value and constraint bound flushed", 0.0, -0x1.8p-1022, false);
    add("below the threshold", cert::pred(0x1p-969), 0.0, false);
    add("at the threshold", 0x1p-969, 0.0, true);
    for (const bool flush : {false, true}) {
        if (flush && !FlushToZero::kSupported) {
            GTEST_SKIP() << "no way to set flush-to-zero here; the normal environment passed";
        }
        for (Case &k : cases) {
            bool proof = false;
            bool other_sign = false;
            bool active = !flush;
            {
                const FlushToZero env(flush);
                active = FlushToZero::active();
                proof = k.system.excluded(kInf, 0.0);
                k.system.y_e = -k.system.y_e;
                other_sign = k.system.excluded(kInf, 0.0);
                k.system.y_e = -k.system.y_e;
            }
            ASSERT_EQ(active, flush) << "the premise: the environment is the intended one";
            EXPECT_EQ(proof, k.proof) << k.what << (flush ? ", flush-to-zero" : "");
            EXPECT_FALSE(other_sign) << k.what << (flush ? ", flush-to-zero" : "");
        }
    }
}

TEST(LinearizedInfeasibility, RowsOfAnotherPointProveNothing) {
    // 1 + x^2 <= 0 within [-5, 5]. At 0 the linearized row reads 1 <= 0, so weight 1 is a proof.
    // At 1 it reads 2 + 2 (z - 1) <= 0, which z = 0 solves: were 1 returned, a proof from the
    // rows of 0 would be a false statement.
    constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
    const System at_0 = System({0.0}, {-5.0}, {5.0}).inequalities({1.0}, {{0.0}}, {1.0});
    const System at_1 = System({1.0}, {-5.0}, {5.0}).inequalities({2.0}, {{2.0}}, {1.0});
    const System at_nan = System({kNaN}, {-5.0}, {5.0}).inequalities({1.0}, {{0.0}}, {1.0});
    // Two variables, 1 <= 0 at (0, 3).
    const System two =
        System({0.0, 3.0}, {-5.0, -5.0}, {5.0, 5.0}).inequalities({1.0}, {{0.0, 0.0}}, {1.0});
    // At 1/2 without bounds: 5/4 + (z - 1/2) <= 0 has solutions, all of them 5/4 or more away.
    const System open = System({0.5}, {-kInf}, {kInf}).inequalities({1.25}, {{1.0}}, {1.0});
    const auto prove = [](const std::vector<double> &returned, const System &s) {
        return prove_linearized_infeasible(vec(returned), s.rows, s.lower, s.upper, s.y_e, s.y_i,
                                           kBig);
    };
    for (const bool flush : {false, true}) {
        if (flush && !FlushToZero::kSupported) {
            break;
        }
        SCOPED_TRACE(flush);
        std::vector<bool> yes, no;
        {
            const FlushToZero env(flush);
            yes = {prove({0.0}, at_0).proved, prove({-0.0}, at_0).proved,
                   prove({0.0, 3.0}, two).proved, !prove({0.5}, open).distance.empty()};
            no = {prove({1.0}, at_1).proved,           prove({1.0}, at_0).proved,
                  prove({0x1p-1074}, at_0).proved,     prove({-0x1p-1074}, at_0).proved,
                  prove({kNaN}, at_0).proved,          prove({kNaN}, at_nan).proved,
                  prove({0.0, 0.0}, at_0).proved,      prove({}, at_0).proved,
                  prove({0.0, 4.0}, two).proved,       prove({1.0, 3.0}, two).proved,
                  !prove({1.0}, open).distance.empty()};
        }
        EXPECT_EQ(yes, std::vector<bool>(yes.size(), true));
        EXPECT_EQ(no, std::vector<bool>(no.size(), false));
    }
}

TEST(LinearizedInfeasibility, NoDistanceIsTriedOnALargeJacobian) {
    // 1 - x/1e6 <= 0 and rows 0 x <= 1 of weight 0, stored.
    for (const Eigen::Index nonzeros :
         {hven::detail::kDistanceNonzeros, hven::detail::kDistanceNonzeros + 1}) {
        System s({0.0}, {-kInf}, {kInf});
        const auto rows = static_cast<std::size_t>(nonzeros);
        std::vector<double> c(rows, -1.0), y(rows, 0.0);
        Rows j(rows, {0.0});
        c[0] = y[0] = 1.0;
        j[0] = {-1e-6};
        s.inequalities(c, j, y);
        ASSERT_EQ(s.rows.Ji.nonZeros(), nonzeros);
        expect_distance(s, nonzeros == hven::detail::kDistanceNonzeros ? "9.99e+05" : "");
        s.lower(0) = -1e5;
        s.upper(0) = 1e5;
        expect_proof(s); // the proof itself has no such limit
    }
}

TEST(LinearizedInfeasibility, ANegativeWeightOfAnInequalityCountsAsZero) {
    // c = -1 is satisfied; a weight of -1 would "prove" the opposite.
    System s({0.0}, {0.0}, {0.0});
    s.inequalities({-1.0}, {{0.0}}, {-1.0});
    EXPECT_FALSE(s.prove().proved);
    s.equalities({-1.0}, {{0.0}}, {-1.0});
    EXPECT_TRUE(s.prove().proved) << "for an equality both signs are good";
}

TEST(LinearizedInfeasibility, TheRowsAreReadAtThePointAndNotAtZero) {
    // x - 3 = 0 linearized at 5 with 0 <= x <= 10: solved by 3.
    System s({5.0}, {0.0}, {10.0});
    s.equalities({2.0}, {{1.0}}, {1.0});
    EXPECT_FALSE(s.prove().proved);
    // The same row where 3 is outside the bounds: 2 + (4 - 5) = 1.
    s.lower(0) = 4.0;
    EXPECT_TRUE(s.prove().proved);
}

TEST(LinearizedInfeasibility, APointOutsideItsOneBoundStillCounts) {
    // x = -1e-9 with x >= 0, row 1 - x/1e6: the distance runs from the point.
    System s({-1e-9}, {0.0}, {kInf});
    s.inequalities({1.0}, {{-1e-6}}, {1.0});
    expect_distance(s, "9.99e+05");
    s.rows.Ji.coeffRef(0, 0) = 1e-6; // now x >= 0 is the side that matters
    expect_proof(s);
    // The mirror image: x = 1e-9 with x <= 0.
    System m({1e-9}, {-kInf}, {0.0});
    m.inequalities({1.0}, {{1e-6}}, {1.0});
    expect_distance(m, "9.99e+05");
    m.rows.Ji.coeffRef(0, 0) = -1e-6;
    expect_proof(m);
}

TEST(LinearizedInfeasibility, TheOpenSideOfAHalfBoundedVariableIsCutOffNowhere) {
    // Straight to the exact statement, past the early end of prove_linearized_infeasible: solved by
    // x = 1e6 and by x = -1e6.
    System up = small_slope(0.0, kInf);
    System down({0.0}, {-kInf}, {0.0});
    down.inequalities({1.0}, {{1e-6}}, {1.0});
    for (const System *s : {&up, &down}) {
        EXPECT_FALSE(s->excluded(kInf, 0.0));
        EXPECT_FALSE(s->excluded(1.1e6, 0.0));
        EXPECT_TRUE(s->excluded(0.9e6, 0.0));
    }
}

TEST(LinearizedInfeasibility, TheEarlyEndLosesNoProof) {
    // The slopes of three rows cancel exactly, (1 + e)^2 - (1 + 2e) - e^2 = 0 with e = 2^-52, but
    // their rounded sum need not be 0.
    System s({0.0}, {-kInf}, {kInf});
    s.equalities({1.0, 0.0, 0.0}, {{1.0 + 0x1p-52}, {-(1.0 + 0x1p-51)}, {-0x1p-104}},
                 {1.0 + 0x1p-52, 1.0, 1.0});
    expect_proof(s);
    // A negative weight of an inequality counts as 0, its slope too.
    System n({0.0}, {-kInf}, {kInf});
    n.inequalities({1.0, -1.0}, {{0.0}, {5.0}}, {1.0, -1.0});
    expect_proof(n);
}

TEST(LinearizedInfeasibility, NonFiniteDataIsNoProof) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    System s = small_slope(-1e5, 1e5);
    s.rows.ci(0) = nan;
    expect_distance(s, "");
    s = small_slope(-1e5, 1e5);
    s.rows.Ji.coeffRef(0, 0) = kInf;
    expect_distance(s, "");
    s = small_slope(-1e5, 1e5);
    s.rows.x(0) = nan;
    expect_distance(s, "");
    s = small_slope(-1e5, 1e5);
    s.y_i(0) = nan;
    expect_distance(s, "");
}

TEST(LinearizedInfeasibility, SizesThatDisagreeAreNoProof) {
    System s = small_slope(-1e5, 1e5);
    s.y_i = vec({1.0, 1.0});
    expect_distance(s, "");
    EXPECT_THROW((void)s.excluded(kInf, 0.0), std::invalid_argument);
    s = small_slope(-1e5, 1e5);
    s.lower = vec({0.0, 0.0});
    expect_distance(s, "");
    EXPECT_THROW((void)s.excluded(kInf, 0.0), std::invalid_argument);
}

// ---- the margin ----------------------------------------------------------------------------

TEST(LinearizedInfeasibility, TheProofIsAboutTheEvaluatedEntries) {
    // y - z = 0 and y^2/2 + y - z + 1 = 0 without bounds, at y = z = t. No point meets both. The
    // gradient of the second row is (1 + t, -1). At t = 2^-60 it rounds to (1, -1), the gradient of
    // the first: the linearized rows contradict each other. At t = 2^-52 it does not: they are
    // dy - dz = 0 and (1 + t) dy - dz = -1, met at dy = -2^52, which is about 4.5e15 away.
    for (const double t : {0x1p-60, 0x1p-52}) {
        SCOPED_TRACE(t);
        System s({t, t}, {-kInf, -kInf}, {kInf, kInf});
        s.equalities({t - t, t * t / 2 + t - t + 1.0}, {{1.0, -1.0}, {1.0 + t, -1.0}}, {-1.0, 1.0});
        const LinearizedInfeasibility r = s.prove();
        EXPECT_EQ(r.proved, t == 0x1p-60);
        if (!r.proved) {
            EXPECT_EQ(r.distance, "4.50e+15");
        }
    }
}

TEST(LinearizedInfeasibility, ACertifiedSystemCanBeMetWithinATolerance) {
    // 5e-6 + 1e4 x0 - 1e4 x1 <= 0 and 5e-6 - (1e4 + 9e-7) x0 + 1e4 x1 <= 0 with x0 in [0, 10] and
    // x1 in [-11, 11]. Their sum, 1e-5 - 9e-7 x0 <= 0, needs x0 >= 11.1: no point meets both. At
    // x0 = 10 the sum of the two is 1e-6, and at x1 = 10.00000000045 each is violated by 5e-7.
    System s({0.0, 0.0}, {0.0, -11.0}, {10.0, 11.0});
    s.inequalities({5e-6, 5e-6}, {{1e4, -1e4}, {-(1e4 + 9e-7), 1e4}}, {1.0, 1.0});
    EXPECT_TRUE(s.prove().proved);
    const Vec x = vec({10.0, 10.00000000045});
    const Vec at = s.rows.ci + s.rows.Ji * x;
    EXPECT_LE(at.maxCoeff(), 1e-6) << at.transpose();
    EXPECT_GT(at.minCoeff(), 0.0) << at.transpose();
}

TEST(LinearizedInfeasibilityMargin, IsTheStatedSum) {
    // T = 2^-43 (|-2| (|3| + |4| (2 |5| + 7) + |-1| (2 |-6| + 0)) + |0.5| (|8| + |2| (2 |5| + 7)))
    //   = 2^-43 (2 (3 + 68 + 12) + 0.5 (8 + 34)) = 2^-43 * 187.
    // Bounds: [-7, 6] and [none, none]; the negative weight of the second inequality is 0.
    System s({5.0, -6.0}, {-7.0, -kInf}, {6.0, kInf});
    s.equalities({3.0}, {{4.0, -1.0}}, {-2.0});
    s.inequalities({8.0, 1e6}, {{2.0, 0.0}, {1.0, 1.0}}, {0.5, -1.0});
    EXPECT_EQ(s.margin(), 187.0 * 0x1p-43);
}

TEST(LinearizedInfeasibilityMargin, JustInsideAndJustOutside) {
    // One row 1 + a (z - 0) with 0 <= z <= 1 (inequality or equality) and |a| = 1 - g:
    // T = 2^-43 (1 + |a|) = 2^-42 - 2^-43 g, just below 2^-42. The gap is g - 2^-53, because the
    // value 1 goes to its lower neighbour. g = 2^-42 + 2^-53 leaves 2^-42 > T: a proof;
    // g = 2^-42 leaves 2^-42 - 2^-53 < T: none. The two rows differ by one unit in the last place.
    const double outside = 1.0 - (0x1p-42 + 0x1p-53);
    const double inside = 1.0 - 0x1p-42;
    ASSERT_EQ(cert::pred(inside), outside);
    System i({0.0}, {0.0}, {1.0});
    i.inequalities({1.0}, {{-outside}}, {1.0});
    EXPECT_TRUE(i.prove().proved);
    i.inequalities({1.0}, {{-inside}}, {1.0});
    EXPECT_FALSE(i.prove().proved);
    EXPECT_TRUE(i.excluded(kInf, 0.0)) << "the margin refuses it, not the gap";
    // An equality with a weight of either sign: value -1 has the upper neighbour -1 + 2^-53.
    for (const double sign : {1.0, -1.0}) {
        System e({0.0}, {0.0}, {1.0});
        e.equalities({sign}, {{-sign * outside}}, {sign});
        EXPECT_TRUE(e.prove().proved) << sign;
        e.equalities({sign}, {{-sign * inside}}, {sign});
        EXPECT_FALSE(e.prove().proved) << sign;
        EXPECT_TRUE(e.excluded(kInf, 0.0)) << sign;
    }
}

TEST(LinearizedInfeasibilityMargin, TheComparisonIsStrict) {
    // Value 1, no slope: the gap is exactly 1 - 2^-53.
    System s({0.0}, {0.0}, {1.0});
    s.inequalities({1.0}, {{0.0}}, {1.0});
    const double gap = 1.0 - 0x1p-53;
    EXPECT_FALSE(s.excluded(kInf, gap));
    EXPECT_TRUE(s.excluded(kInf, cert::pred(gap)));
}

TEST(LinearizedInfeasibilityMargin, RoundingInTheCallersFunctionIsNotAProof) {
    // 1e-7 (x2/7 - x1/3) <= 0 with 0 <= x1 <= 3000 and 7000 <= x2 <= 8000: affine, and feasible
    // at (3000, 7000). At (2900.1, 7000) the value comes out too large by 3.6e-21.
    const auto g = [](double x1, double x2) { return 1e-7 * (x2 / 7.0 - x1 / 3.0); };
    int without = 0;
    for (int k = 0; k < 700; ++k) {
        const double x1 = 2300.1 + k;
        System s({x1, 7000.0}, {0.0, 7000.0}, {3000.0, 8000.0});
        s.inequalities({g(x1, 7000.0)}, {{-1e-7 / 3.0, 1e-7 / 7.0}}, {1.0});
        EXPECT_FALSE(s.prove().proved) << x1;
        without += s.excluded(kInf, 0.0) ? 1 : 0;
        if (k == 600) {
            EXPECT_TRUE(s.excluded(kInf, 0.0)) << "the gap alone would claim infeasibility";
        }
    }
    EXPECT_GT(without, 50) << "the family must exercise the margin";
}

TEST(LinearizedInfeasibilityMargin, AffineRowsFeasibleAtOneCorner) {
    // sum a_j x_j + a_0 <= 0 over a box, where the least value is at a corner and is <= 0 in
    // exact arithmetic (a_0 is rounded down from the exact sum). The value at another point is
    // computed term by term, as a caller's function would.
    std::mt19937_64 gen(7);
    std::uniform_real_distribution<double> unit(-1.0, 1.0);
    std::uniform_real_distribution<double> width(0.1, 100.0);
    int cases = 0;
    int without = 0;
    for (const int m : {10, 100, 900}) {
        for (int trial = 0; trial < 60; ++trial) {
            std::vector<double> a(m), lo(m), up(m), x(m);
            cert_oracle::Dyadic least = cert_oracle::dy_zero();
            for (int j = 0; j < m; ++j) {
                a[j] = unit(gen) * std::pow(10.0, 3.0 * unit(gen));
                lo[j] = 100.0 * unit(gen);
                up[j] = lo[j] + width(gen);
                x[j] = std::clamp(lo[j] + (up[j] - lo[j]) * std::abs(unit(gen)), lo[j], up[j]);
                least = cert_oracle::dy_add(
                    least, cert_oracle::dy_mul(cert_oracle::decode(a[j]),
                                               cert_oracle::decode(a[j] > 0.0 ? lo[j] : up[j])));
            }
            // a_0: the largest double with least + a_0 <= 0, from a rounded start.
            double a0 = 0.0;
            for (int j = 0; j < m; ++j) {
                a0 -= a[j] * (a[j] > 0.0 ? lo[j] : up[j]);
            }
            const auto sum_sign = [&](double v) {
                return cert_oracle::dy_sign(cert_oracle::dy_add(least, cert_oracle::decode(v)));
            };
            while (sum_sign(a0) > 0) {
                a0 = cert::pred(a0);
            }
            while (sum_sign(cert::succ(a0)) <= 0) {
                a0 = cert::succ(a0);
            }
            double value = a0;
            for (int j = 0; j < m; ++j) {
                value += a[j] * x[j];
            }
            if (!(value > 2e-6)) {
                continue;
            }
            System s(x, lo, up);
            s.inequalities({value}, {a}, {1.0});
            ++cases;
            without += s.excluded(kInf, 0.0) ? 1 : 0;
            EXPECT_FALSE(s.prove().proved) << m << " terms, trial " << trial;
        }
    }
    EXPECT_GT(cases, 100);
    EXPECT_GT(without, 10) << "the family must exercise the margin";
}

TEST(LinearizedInfeasibilityMargin, IsThePriceOfVeryLargeBounds) {
    // x1 + x2 = 1 and = 2 at 0, weights (1, -1): the gap is 1, T = 2^-43 (1 + 2 + 4 B).
    const auto pair = [](double b) {
        System s({0.0, 0.0}, {-b, -b}, {b, b});
        s.equalities({-1.0, -2.0}, {{1.0, 1.0}, {1.0, 1.0}}, {1.0, -1.0});
        return s;
    };
    EXPECT_TRUE(pair(1e12).prove().proved);
    EXPECT_FALSE(pair(1e13).prove().proved);
    EXPECT_TRUE(pair(kInf).prove().proved) << "no bound is not a very large one";
}

} // namespace
