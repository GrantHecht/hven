// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// curvature_excess(): what is left of a predicted fall when all that the first-order residuals of
// the point can give is taken off. In exact numbers a positive result proves negative curvature.

#include <cmath>
#include <functional>
#include <initializer_list>
#include <limits>
#include <random>
#include <stdexcept>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/walk/exact_sum.h>
#include <hven/detail/sqp/curvature_excess.h>

namespace {

using namespace hven;
using hven::detail::curvature_excess;
using hven::detail::EndStep;
using hven::detail::ExactAccumulator;
using hven::detail::ExactSign;
using hven::detail::falls_by_curvature;
using hven::detail::NlpEval;

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
constexpr double kTiny = 1e-15;

template <class M> M rows(Index m, Index n, std::initializer_list<double> values) {
    M out(m, n);
    Index k = 0;
    for (const double v : values) {
        if (v != 0.0) {
            out.insert(k / n, k % n) = v;
        }
        ++k;
    }
    out.makeCompressed();
    return out;
}

// One free variable at 0 with f'(0) = 0, no curvature and no row, and the step -1. Each case
// changes what it is about.
struct Point {
    std::vector<double> g{0.0}, x{0.0}, z{0.0}, lower{-kInf}, upper{kInf}, d{-1.0};
    std::vector<double> ce{}, lambda_e{}, ci{}, lambda_i{};
    SpMatRM h{1, 1};
    Eigen::SparseMatrix<double, Eigen::RowMajor> je{0, 1}, ji{0, 1};

    static Vec vec(const std::vector<double> &v) {
        return Eigen::Map<const Vec>(v.data(), static_cast<Index>(v.size()));
    }
    double excess() const {
        NlpEval ev;
        ev.grad = vec(g);
        ev.ce = vec(ce);
        ev.ci = vec(ci);
        ev.Je = je;
        ev.Ji = ji;
        const Vec x_ = vec(x), le = vec(lambda_e), li = vec(lambda_i), z_ = vec(z), lo = vec(lower),
                  up = vec(upper), d_ = vec(d);
        return curvature_excess(EndStep{ev, h, x_, le, li, z_, lo, up, d_});
    }
    void curve(double h00) { h = rows<SpMatRM>(1, 1, {h00}); }
    void equality(double a, double c, double lambda) {
        je = rows<decltype(je)>(1, 1, {a});
        ce = {c};
        lambda_e = {lambda};
    }
    void inequality(double a, double c, double lambda) {
        ji = rows<decltype(ji)>(1, 1, {a});
        ci = {c};
        lambda_i = {lambda};
    }
};

// The first-order part of the fall is all explained, with nothing to spare; with the curvature -1
// the result is half the square of the step.
void expect_all_explained(Point p) {
    const double without = p.excess();
    EXPECT_LE(without, 0.0);
    EXPECT_GE(without, -kTiny);
    p.curve(-1.0);
    EXPECT_NEAR(p.excess(), 0.5 * p.d[0] * p.d[0], kTiny);
    EXPECT_LE(p.excess(), 0.5 * p.d[0] * p.d[0]);
}

TEST(CurvatureExcess, CurvatureAloneIsAllExcess) { expect_all_explained(Point{}); }

TEST(CurvatureExcess, AnOpenGradientExplainsItsFall) {
    Point p;
    p.g = {3.0};
    expect_all_explained(p);
}

// A multiplier of a bound explains the way back to the bound, at either side.
TEST(CurvatureExcess, APriceExplainsTheWayToItsBound) {
    Point p;
    p.g = p.z = {2.0};
    p.x = {0.25};
    p.lower = {0.0};
    p.d = {-0.25};
    expect_all_explained(p);
    p.g = p.z = {-2.0};
    p.lower = {-kInf};
    p.upper = {0.5};
    p.d = {0.25};
    expect_all_explained(p);
}

// ... and no more than that, however long the step is.
TEST(CurvatureExcess, APriceExplainsNoMoreThanTheDistance) {
    Point p;
    p.g = p.z = {2.0};
    p.x = {0.25};
    p.lower = {0.0};
    p.d = {1.0}; // away from the bound
    EXPECT_NEAR(p.excess(), -2.5, kTiny);
    p.x = {-0.25}; // beyond the bound, and back to it
    p.d = {0.25};
    EXPECT_NEAR(p.excess(), -0.5, kTiny);
    p.d = {0.125}; // half the way back
    EXPECT_NEAR(p.excess(), -0.25, kTiny);
}

// A step that goes beyond the bound by a rounding error, or by more.
TEST(CurvatureExcess, AStepBeyondTheBoundIsExplained) {
    Point p;
    p.g = p.z = {2.0};
    p.x = {0.25};
    p.lower = {0.0};
    p.d = {-0.5};
    expect_all_explained(p);
    p.g = p.z = {-2.0};
    p.lower = {-kInf};
    p.upper = {0.5};
    p.d = {0.5};
    expect_all_explained(p);
}

// At the upper bound a multiplier >= 0 has the wrong sign. It is an open gradient there, not a
// price for the way to the far lower bound, which would hide everything.
TEST(CurvatureExcess, APriceOfTheWrongSignIsNoneOfTheFarBound) {
    Point p;
    p.g = p.z = {2.0};
    p.lower = {-1000.0};
    p.upper = {0.0};
    expect_all_explained(p);
}

// Between two bounds that are close together a multiplier of either sign is right. At the lower one
// a multiplier < 0 is the price of the upper one: it explains 1e-9, and not the fall along the
// other variable.
TEST(CurvatureExcess, BetweenTwoCloseBoundsEitherSignIsAPrice) {
    for (const double sign : {1.0, -1.0}) {
        SCOPED_TRACE(sign);
        Point p;
        p.g = p.z = {-sign, 0.0};
        p.x = {0.0, 0.0};
        p.lower = {sign > 0.0 ? 0.0 : -1e-9, -kInf};
        p.upper = {sign > 0.0 ? 1e-9 : 0.0, kInf};
        p.d = {0.0, 1.0};
        p.h = rows<SpMatRM>(2, 2, {0.0, 0.0, 0.0, -1.0});
        p.je = decltype(p.je)(0, 2);
        p.ji = decltype(p.ji)(0, 2);
        EXPECT_NEAR(p.excess(), 0.5 - 1e-9, kTiny);
    }
}

TEST(CurvatureExcess, ARowsMissExplainsItsFall) {
    for (const double sign : {1.0, -1.0}) {
        SCOPED_TRACE(sign);
        Point p;
        p.g = {sign};
        p.d = {-0.5 * sign};
        p.equality(1.0, 0.5 * sign, -sign); // c + d = 0: the row is met after the step
        expect_all_explained(p);
        p.equality(1.0, 0.0, -sign); // met before it, and missed after it
        expect_all_explained(p);
        p.equality(1.0, 0.25 * sign, -sign); // some of both
        expect_all_explained(p);
    }
}

TEST(CurvatureExcess, ARowsSlackExplainsItsFall) {
    Point p;
    p.g = {-1.0};
    p.d = {0.5};
    p.inequality(1.0, -0.5, 1.0);
    expect_all_explained(p);
    p.inequality(1.0, 0.0, 1.0); // violated after the step
    expect_all_explained(p);
    p.inequality(1.0, -0.25, 1.0);
    expect_all_explained(p);
}

// The slack that is left after the step explains nothing twice, and a violated row explains
// nothing.
TEST(CurvatureExcess, ARowThatIsMetCostsNothingMore) {
    Point p;
    p.g = {1.0};
    p.d = {-0.5};
    p.inequality(-1.0, -1.0, 1.0); // fall 1/2, slack 1 before, 1/2 after
    EXPECT_NEAR(p.excess(), -0.5, kTiny);
    p.d = {0.5};
    p.inequality(-1.0, 0.5, 1.0); // violated by 1/2, met after: f rises by 1/2
    EXPECT_NEAR(p.excess(), -0.5, kTiny);
}

TEST(CurvatureExcess, ARowsPriceOfTheWrongSignExplainsItsFall) {
    Point p;
    p.g = {2.0};
    p.d = {-0.5};
    p.inequality(2.0, -3.0, -1.0);
    expect_all_explained(p);
}

// Entries beside the diagonal are stored once and count twice: d'Hd = -2 for x0 x1 along (1, -1).
TEST(CurvatureExcess, TheUpperTriangleStandsForBoth) {
    Point p;
    p.g = p.x = p.z = {0.0, 0.0};
    p.lower = {-kInf, -kInf};
    p.upper = {kInf, kInf};
    p.d = {1.0, -1.0};
    p.h = rows<SpMatRM>(2, 2, {0.0, 1.0, 0.0, 0.0});
    p.je = decltype(p.je)(0, 2);
    p.ji = decltype(p.ji)(0, 2);
    EXPECT_NEAR(p.excess(), 1.0, kTiny);
}

// An end of a random problem: the curvature along the step is +6e-8. The first order gives a fall
// of 1.97e-8 and explains 1.97e-8. The rounded difference of the two is +3e-24; it is not positive.
TEST(CurvatureExcess, AnEndThatRoundedSumsLetThroughIsNotPassed) {
    Point p;
    p.g = {-2.0, 6.061552815197077, 8.246211260788309};
    p.h = rows<SpMatRM>(3, 3,
                        {3.9999999410824256, 0.0, 0.0, 0.0, 6.999999882164851, 1.0, 0.0, 0.0,
                         5.891757437481715e-08});
    p.x = {0.0, -1.0, 2.0615528151970772};
    p.z = {20.184658386673657, 0.0, 0.0};
    p.lower = {0.0, -1.0, -kInf};
    p.upper = {6.0, 2.0, kInf};
    p.d = {0.0, 0.0, -2.3882469220417794e-09};
    p.je = decltype(p.je)(0, 3);
    p.ji = rows<decltype(p.ji)>(2, 3, {3.0, -1.0, 0.0, 1.0, 0.0, -2.0615528151970772});
    p.ci = {0.0, -4.923497165520985e-09};
    p.lambda_i = {6.061552815197077, 3.9999999410824256};
    const double excess = p.excess();
    EXPECT_LE(excess, 0.0);
    EXPECT_GE(excess, -1e-20);
    EXPECT_FALSE(falls_by_curvature(excess, 5.000000019693989));
}

// Without curvature nothing is passed where the rounding of the sums is far above that of f: falls
// of up to 2e4, their last digit 4e-12, and f of the size of 1. A row explains the fall to its last
// digit, whether it is met after the step or not.
TEST(CurvatureExcess, LargeMultipliersMakeNoCurvature) {
    const double lambda = 3e11;
    for (int k = 1; k <= 200; ++k) {
        SCOPED_TRACE(k);
        Point p;
        p.d = {k * 1e-8 / 3.0};
        p.g = {-lambda * 0.1};
        p.equality(0.1, -0.1 * p.d[0], lambda);
        EXPECT_FALSE(falls_by_curvature(p.excess(), 1.0));
        p.inequality(0.1, -0.1 * p.d[0], lambda);
        p.equality(0.0, 0.0, 0.0);
        EXPECT_FALSE(falls_by_curvature(p.excess(), 1.0));
    }
}

// The result is a lower bound: below the exact number, and by no more than two units.
TEST(CurvatureExcess, TheResultIsRoundedDown) {
    for (int k = 1; k <= 100; ++k) {
        SCOPED_TRACE(k);
        Point p;
        const double h = -k / 7.0;
        p.d = {k / 3.0};
        p.curve(h);
        const double excess = p.excess();
        const auto above = [&](double v) { // the sign of -h d^2 / 2 - v
            ExactAccumulator a;
            a.add_product({-0.5 * h, p.d[0], p.d[0]});
            a.add_product({v}, true);
            return a.sign();
        };
        EXPECT_EQ(above(excess), ExactSign::kPositive);
        EXPECT_EQ(above(std::nextafter(std::nextafter(excess, kInf), kInf)), ExactSign::kNegative);
    }
}

// Whatever the point, the multipliers and the step are: positive means negative curvature.
TEST(CurvatureExcess, APositiveResultProvesNegativeCurvature) {
    std::mt19937_64 rng(1);
    const auto pick = [&rng](std::initializer_list<double> of) {
        return *(of.begin() + static_cast<std::ptrdiff_t>(rng() % of.size()));
    };
    const auto number = [&] { return pick({-3.0, -1.0, -0.3, 0.0, 0.0, 0.1, 0.7, 2.0}); };
    int positive = 0;
    for (int k = 0; k < 20000; ++k) {
        SCOPED_TRACE(k);
        Point p;
        const double scale = pick({1.0, 1e-3, 1e-8});
        p.x = {number(), number()};
        p.d = {scale * number(), scale * number()};
        p.lower = {p.x[0] - pick({0.0, 0.1, 5.0, kInf}), p.x[1] - pick({0.0, 0.1, 5.0, kInf})};
        p.upper = {p.x[0] + pick({0.0, 0.3, 5.0, kInf}), p.x[1] + pick({0.0, 0.3, 5.0, kInf})};
        p.z = {number(), number()};
        p.h = rows<SpMatRM>(2, 2, {number(), number(), 0.0, number()});
        p.je = rows<decltype(p.je)>(1, 2, {number(), number()});
        p.ji = rows<decltype(p.ji)>(1, 2, {number(), number()});
        p.ce = {pick({0.0, 1e-9, -1e-9, 0.2})};
        p.ci = {pick({0.0, 1e-9, -1e-9, -0.2})};
        p.lambda_e = {number()};
        p.lambda_i = {number()};
        // The multipliers fit up to a rounding error, or not at all.
        for (Index j = 0; j < 2; ++j) {
            const auto i = static_cast<std::size_t>(j);
            p.g.resize(2);
            p.g[i] = p.z[i] - p.je.coeff(0, j) * p.lambda_e[0] - p.ji.coeff(0, j) * p.lambda_i[0] +
                     pick({0.0, 0.0, 0.0, 1e-9, 0.5});
        }
        if (p.excess() > 0.0) {
            ++positive;
            ExactAccumulator curvature;
            for (Index i = 0; i < 2; ++i) {
                for (SpMatRM::InnerIterator it(p.h, i); it; ++it) {
                    curvature.add_product({(it.col() == i ? 1.0 : 2.0) * it.value(),
                                           p.d[static_cast<std::size_t>(i)],
                                           p.d[static_cast<std::size_t>(it.col())]});
                }
            }
            EXPECT_EQ(curvature.sign(), ExactSign::kNegative);
        }
    }
    EXPECT_GT(positive, 500);
}

// Nothing is proved by a number that is not finite, wherever it stands.
TEST(CurvatureExcess, WhatIsNotFiniteProvesNothing) {
    const std::vector<std::function<void(Point &, double)>> places{
        [](Point &p, double v) { p.g[0] = v; },
        [](Point &p, double v) { p.x[0] = v; },
        [](Point &p, double v) { p.z[0] = v; },
        [](Point &p, double v) { p.d[0] = v; },
        [](Point &p, double v) { p.curve(v); },
        [](Point &p, double v) { p.equality(v, 0.0, 1.0); },
        [](Point &p, double v) { p.equality(1.0, v, 1.0); },
        [](Point &p, double v) { p.equality(0.0, 0.0, v); },
        [](Point &p, double v) { p.inequality(v, 0.0, 1.0); },
        [](Point &p, double v) { p.inequality(1.0, v, 1.0); },
        [](Point &p, double v) { p.inequality(0.0, 0.0, v); },
    };
    for (std::size_t k = 0; k < places.size(); ++k) {
        for (const double v : {kNan, kInf, -kInf}) {
            SCOPED_TRACE(k);
            SCOPED_TRACE(v);
            Point p;
            p.curve(-1.0);
            places[k](p, v);
            const double excess = p.excess();
            EXPECT_TRUE(std::isnan(excess)) << excess;
            EXPECT_FALSE(falls_by_curvature(excess, 1.0));
        }
    }
    Point p; // beyond the largest double
    p.curve(-1e308);
    p.d = {1e10};
    EXPECT_TRUE(std::isnan(p.excess()));
}

TEST(CurvatureExcess, TheFallHasToShowInF) {
    constexpr double kEps = std::numeric_limits<double>::epsilon();
    EXPECT_FALSE(falls_by_curvature(100.0 * kEps, 0.0));
    EXPECT_TRUE(falls_by_curvature(101.0 * kEps, 0.0));
    EXPECT_FALSE(falls_by_curvature(101.0 * kEps, -1e6));
    EXPECT_TRUE(falls_by_curvature(101e6 * kEps, -1e6));
    EXPECT_FALSE(falls_by_curvature(-1.0, 0.0));
    EXPECT_FALSE(falls_by_curvature(1.0, kNan));
    EXPECT_FALSE(falls_by_curvature(kInf, 0.0));
}

TEST(CurvatureExcess, SizesThatDoNotFitThrow) {
    const std::vector<std::function<void(Point &)>> wrong{
        [](Point &p) { p.x = {0.0, 0.0}; },
        [](Point &p) { p.z = {}; },
        [](Point &p) { p.lower = {}; },
        [](Point &p) { p.upper = {}; },
        [](Point &p) { p.d = {1.0, 1.0}; },
        [](Point &p) { p.lambda_e = {1.0}; },
        [](Point &p) { p.lambda_i = {1.0}; },
        [](Point &p) { p.ce = {1.0}; },
        [](Point &p) { p.ci = {1.0}; },
        [](Point &p) { p.h = SpMatRM(2, 1); },
        [](Point &p) { p.h = SpMatRM(1, 2); },
        [](Point &p) { p.je = decltype(p.je)(0, 2); },
        [](Point &p) { p.ji = decltype(p.ji)(0, 2); },
    };
    for (std::size_t k = 0; k < wrong.size(); ++k) {
        SCOPED_TRACE(k);
        Point p;
        wrong[k](p);
        EXPECT_THROW((void)p.excess(), std::invalid_argument);
    }
}

} // namespace
