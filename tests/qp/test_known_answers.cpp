// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The problems with a known answer: that every certificate proves its answer, that a changed one is
// refused, and that a WRONG known answer is reported when an end is judged by it.

#include <array>
#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/kernel/optimality_phase.h>

#include "qp/kernel_sets/ends.h"
#include "qp/support/known_answers.h"
#include "qp/support/known_answers_radius.h"
#include "qp/support/known_answers_recorded.h"

namespace {

using namespace hven::known_answers;
using hven::detail::kernel::KernelInput;
using hven::detail::kernel::KernelResult;

// min -x_0 - x_1 on x_0 + x_1 <= 4, x in [0, 3]^2: the value -4, at every point of the row.
Problem by_hand() {
    Problem p;
    p.truth = Truth::kBounded;
    p.a = {{1.0, 1.0}};
    p.sides = {{-kInf, 4.0}};
    p.box = {{0.0, 3.0}, {0.0, 3.0}};
    p.cost = {-1.0, -1.0};
    p.point = {3.0, 1.0};
    p.y = {-1.0};
    return p;
}
Judgement judged(const Problem &p, Claim claim, const Values &x) {
    return judge(p, check_certificate(p), claim, x).what;
}

// ---- the known answers -------------------------------------------------------------------------

TEST(KnownAnswers, EveryCertificateProvesItsAnswer) {
    std::vector<Family> families(kFamilies.begin(), kFamilies.end());
    families.push_back(Family::kMediumEntries);
    for (const Family family : families) {
        for (const Truth truth : kTruths) {
            SCOPED_TRACE(name_of(family));
            SCOPED_TRACE(name_of(truth));
            int exact = 0;
            for (int k = 0; k < 300; ++k) {
                Problem p;
                ASSERT_NO_THROW(p = make_problem(family, truth, k)); // reads the certificate
                const Known known = check_certificate(p);
                ASSERT_EQ(known.defect, "");
                ASSERT_LE(dy_cmp(known.twice_lower, known.twice_upper), 0);
                exact += dy_cmp(known.twice_lower, known.twice_upper) == 0 ? 1 : 0;
                // Again the same, and the numbers do not depend on the ones before.
                const Problem again = make_problem(family, truth, k);
                ASSERT_EQ(p.a, again.a);
                ASSERT_EQ(p.cost, again.cost);
                ASSERT_EQ(p.h, again.h);
            }
            if (truth == Truth::kBounded) {
                EXPECT_GT(exact, 100); // whole numbers: the two bounds are one number
            }
        }
    }
}

TEST(KnownAnswers, TheRecordedProblemsAreUnbounded) {
    for (int k = 0; k < kRecorded; ++k) {
        SCOPED_TRACE(k);
        Problem p;
        ASSERT_NO_THROW(p = recorded_problem(k)); // reads the certificate
        // The digits beyond the first double are needed, and the check reads them.
        if (!p.ray_rest.empty()) {
            p.ray_rest.clear();
            EXPECT_NE(check_certificate(p).defect, "");
        }
        p = recorded_problem(k);
        for (double &c : p.cost) {
            c = -c;
        }
        EXPECT_NE(check_certificate(p).defect, "");
    }
    EXPECT_THROW((void)recorded_problem(kRecorded), std::out_of_range);
    EXPECT_THROW((void)recorded_problem(-1), std::out_of_range);
}

// What each family is made for is there.
TEST(KnownAnswers, TheFamiliesAreWhatTheySay) {
    int flat = 0;
    int far = 0;
    int medium_far = 0;
    int medium_entries = 0;
    int medium_others = 0;
    int nearly_along = 0;
    int same_but_cost = 0;
    for (int k = 0; k < 300; ++k) {
        SCOPED_TRACE(k);
        const Problem convex = make_problem(Family::kConvex, Truth::kBounded, k);
        bool off_diagonal = false;
        for (std::size_t j = 0; j < convex.n(); ++j) {
            for (std::size_t i = 0; i < j; ++i) {
                off_diagonal = off_diagonal || convex.h[j][i] != 0.0;
            }
        }
        EXPECT_TRUE(off_diagonal);

        const Problem concave = make_problem(Family::kIndefinite, Truth::kBounded, k);
        bool negative = false;
        for (std::size_t j = 0; j < concave.n(); ++j) {
            negative = negative || concave.h[j][j] < 0.0;
        }
        EXPECT_TRUE(negative);
        const Problem saddle = make_problem(Family::kIndefinite, Truth::kUnbounded, k);
        flat += dy_sign(dot(saddle.cost, saddle.ray)) == 0 ? 1 : 0;

        const Problem small = make_problem(Family::kSmallEntries, Truth::kBounded, k);
        for (const double v : small.point) {
            if (std::abs(v) >= 0x1p44) {
                ++far;
                break;
            }
        }
        // Above the noise of a direction and below the pivot tolerance, but for the few entries
        // that make a row orthogonal to the ray: they are sums.
        const Problem medium = make_problem(Family::kMediumEntries, Truth::kBounded, k);
        for (const Values &row : medium.a) {
            for (const double v : row) {
                const double size = std::abs(v);
                const bool between =
                    size >= 0x1p-42 && size < hven::detail::kernel::kPivotTolerance;
                medium_entries += between ? 1 : 0;
                medium_others += size > 0.0 && size < 0x1p-30 && !between ? 1 : 0;
            }
        }
        for (const double v : medium.point) {
            if (std::abs(v) >= 0x1p36) {
                ++medium_far;
                break;
            }
        }
        // A row and a ray whose product is not 0 but as small as a rounding.
        const Problem open = make_problem(Family::kDependentRows, Truth::kUnbounded, k);
        const Problem twin = make_problem(Family::kDependentRows, Truth::kBounded, k);
        bool nearly = false;
        for (const Values &row : open.a) {
            const Dyadic along = dy_abs(dot(row, open.ray));
            nearly = nearly || (dy_sign(along) != 0 && dy_cmp(along, decode(0x1p-40)) < 0);
        }
        nearly_along += nearly ? 1 : 0;
        EXPECT_EQ(open.a, twin.a);
        bool same = true;
        for (std::size_t i = 0; i < open.m(); ++i) {
            same = same && open.sides[i].lower == twin.sides[i].lower &&
                   open.sides[i].upper == twin.sides[i].upper;
        }
        EXPECT_TRUE(same);
        for (std::size_t j = 0; j < open.n(); ++j) {
            same = same && open.box[j].lower == twin.box[j].lower;
        }
        same_but_cost += same ? 1 : 0;
    }
    EXPECT_GE(flat, 150);
    EXPECT_EQ(far, 150);
    EXPECT_EQ(medium_far, 150);
    EXPECT_GT(medium_entries, 1000);
    EXPECT_LT(medium_others, 30);
    EXPECT_GT(nearly_along, 20);
    EXPECT_GT(same_but_cost, 100);
}

TEST(KnownAnswers, ACertificateThatProvesNothingIsRefused) {
    const Problem good = by_hand();
    ASSERT_EQ(check_certificate(good).defect, "");
    const auto refused = [](Problem p, const std::function<void(Problem &)> &change) {
        change(p);
        return !check_certificate(p).defect.empty();
    };
    EXPECT_TRUE(refused(good, [](Problem &p) { p.point = {3.0, 1.5}; })); // breaks the row
    EXPECT_TRUE(refused(good, [](Problem &p) { p.point = {3.5, 0.0}; })); // leaves the box
    EXPECT_TRUE(refused(good, [](Problem &p) { p.point = {2.0, 1.0}; })); // no minimizer
    EXPECT_TRUE(refused(good, [](Problem &p) { p.y = {-0.5}; }));         // a bound of -5
    EXPECT_TRUE(refused(good, [](Problem &p) { p.y = {1.0}; }));          // no such side
    EXPECT_TRUE(refused(good, [](Problem &p) { p.y.clear(); }));
    EXPECT_TRUE(refused(good, [](Problem &p) { p.truth = Truth::kUnbounded; }));
    EXPECT_TRUE(refused(good, [](Problem &p) { p.truth = Truth::kInfeasible; }));
    EXPECT_TRUE(refused(good, [](Problem &p) { p.h = {{0.0, 1.0}, {1.0, 0.0}}; })); // not B'B
    EXPECT_TRUE(refused(good, [](Problem &p) { p.h = {{0.0, 1.0}, {0.0, 0.0}}; }));

    for (int k = 0; k < 50; ++k) {
        SCOPED_TRACE(k);
        for (const Family family : kFamilies) {
            EXPECT_TRUE(refused(make_problem(family, Truth::kInfeasible, k), [](Problem &p) {
                for (double &v : p.y) {
                    v = -v;
                }
            }));
            // Against the ray the objective rises, or the ray leaves a side.
            if (family != Family::kIndefinite) {
                EXPECT_TRUE(refused(make_problem(family, Truth::kUnbounded, k), [](Problem &p) {
                    for (double &v : p.ray) {
                        v = -v;
                    }
                }));
            }
        }
        // Without the gradient that is positive over the whole box.
        EXPECT_TRUE(refused(make_problem(Family::kIndefinite, Truth::kBounded, k), [](Problem &p) {
            for (std::size_t j = 0; j < p.n(); ++j) {
                p.cost[j] -= p.in_f(j) ? 5.0 : 0.0;
            }
        }));
        EXPECT_TRUE(refused(make_problem(Family::kIndefinite, Truth::kBounded, k),
                            [](Problem &p) { p.falls.clear(); }));
    }
}

// ---- the judgement -----------------------------------------------------------------------------

TEST(KnownAnswers, AnEndIsJudgedByItsPoint) {
    const Problem p = by_hand();
    EXPECT_EQ(judged(p, Claim::kOptimal, {3.0, 1.0}), Judgement::kRight);
    EXPECT_EQ(judged(p, Claim::kOptimal, {1.0, 3.0}), Judgement::kRight); // another minimizer
    EXPECT_EQ(judged(p, Claim::kNone, {1.0, 3.0}), Judgement::kNoAnswer);
    EXPECT_EQ(judged(p, Claim::kUnbounded, {1.0, 3.0}), Judgement::kUnboundedWithout);
    EXPECT_EQ(judged(p, Claim::kInfeasible, {1.0, 3.0}), Judgement::kInfeasibleWithout);
    EXPECT_EQ(judged(p, Claim::kOptimal, {4.0, 0.0}), Judgement::kOutsideBox);
    EXPECT_EQ(judged(p, Claim::kOptimal, {1.0}), Judgement::kOutsideBox);
    EXPECT_EQ(judged(p, Claim::kOptimal, {std::numeric_limits<double>::quiet_NaN(), 0.0}),
              Judgement::kOutsideBox);
    // 100 ftol max(1, 4) = 4e-7, and 2 T s |x - v| next to nothing.
    EXPECT_EQ(judged(p, Claim::kOptimal, {3.0, 1.0 - 3.9e-7}), Judgement::kRight);
    EXPECT_EQ(judged(p, Claim::kOptimal, {3.0, 1.0 - 4.1e-7}), Judgement::kAboveKnown);
    const Verdict v = judge(p, check_certificate(p), Claim::kNone, {2.0, 0.0});
    EXPECT_FALSE(v.at_known);
    EXPECT_EQ(v.excess, 2.0);
    EXPECT_NEAR(v.allowance, 2e-7 + 4e-8, 1e-12); // |q| = 2, and the way is 2
    // Below the known value, but by no more than the broken row explains.
    EXPECT_EQ(judged(p, Claim::kOptimal, {3.0, 1.0 + 1e-9}), Judgement::kRight);
    EXPECT_EQ(judged(p, Claim::kOptimal, {3.0, 3.0}), Judgement::kRight);
    EXPECT_NEAR(judge(p, check_certificate(p), Claim::kOptimal, {3.0, 3.0}).violation, 2.0, 1e-15);

    Problem ray = p;
    ray.truth = Truth::kUnbounded;
    EXPECT_EQ(judge(ray, {}, Claim::kOptimal, {0.0, 0.0}).what, Judgement::kOptimalWithout);
    EXPECT_EQ(judge(ray, {}, Claim::kUnbounded, {0.0, 0.0}).what, Judgement::kRight);
    EXPECT_EQ(judge(ray, {}, Claim::kInfeasible, {0.0, 0.0}).what, Judgement::kInfeasibleWithout);
    ray.truth = Truth::kInfeasible;
    EXPECT_EQ(judge(ray, {}, Claim::kOptimal, {0.0, 0.0}).what, Judgement::kOptimalWithout);
    EXPECT_EQ(judge(ray, {}, Claim::kUnbounded, {0.0, 0.0}).what, Judgement::kUnboundedWithout);
    EXPECT_EQ(judge(ray, {}, Claim::kInfeasible, {0.0, 0.0}).what, Judgement::kRight);
}

// "Optimal" on an unbounded problem, one variable x >= 0 with the ray 1: the slope against 2 T s =
// 2e-8, and a curvature below 0.
TEST(KnownAnswers, OptimalOnAnUnboundedProblem) {
    Problem p;
    p.truth = Truth::kUnbounded;
    p.box = {{0.0, kInf}};
    p.point = {0.0};
    p.ray = {1.0};
    const auto at = [&](double slope, double curvature, double x) {
        p.cost = {slope};
        p.h = {{curvature}};
        EXPECT_EQ(check_certificate(p).defect, "");
        return judged(p, Claim::kOptimal, {x});
    };
    EXPECT_EQ(at(-1.0, 0.0, 0.0), Judgement::kOptimalWithout);
    EXPECT_EQ(at(-2.1e-8, 0.0, 0.0), Judgement::kOptimalWithout);
    EXPECT_EQ(at(-1.9e-8, 0.0, 0.0), Judgement::kOptimalExplained);
    EXPECT_EQ(at(-1.9e-8, 0.0, 1e6), Judgement::kOptimalExplained);
    EXPECT_EQ(at(1.0, -1.0, 0.0), Judgement::kOptimalLocally); // x - x^2 / 2 at 0
    // A strict local minimizer may be reported there, but not that the problem is convex.
    const auto reported = [&](SecondOrderReport report) {
        return judge(p, check_certificate(p), Claim::kOptimal, {0.0}, {}, report).what;
    };
    EXPECT_EQ(reported(SecondOrderReport::kStrict), Judgement::kOptimalLocally);
    EXPECT_EQ(reported(SecondOrderReport::kConvex), Judgement::kOptimalWithout);
    EXPECT_EQ(reported(SecondOrderReport::kUncertified), Judgement::kOptimalWithout);
    EXPECT_EQ(at(-1.9e-8, 0.0, 0.0), Judgement::kOptimalExplained);
    EXPECT_EQ(reported(SecondOrderReport::kConvex), Judgement::kOptimalExplained);
    EXPECT_EQ(reported(SecondOrderReport::kUncertified), Judgement::kReportIsWrong);
    EXPECT_EQ(at(0.0, -1.0, 0.0), Judgement::kOptimalWithout); // the maximum of -x^2 / 2
    EXPECT_EQ(at(-1e-12, -1.0, 0.0), Judgement::kOptimalWithout);
    EXPECT_EQ(at(1.0, -1.0, 2.0), Judgement::kOptimalWithout);

    // The ray alone says nothing against (0, 0) here, its first point does: x_1 = 1 is better.
    p.box = {{0.0, kInf}, {0.0, 1.0}};
    p.cost = {1.0, -1.0};
    p.h = {{-1.0, 0.0}, {0.0, 0.0}};
    p.ray = {1.0, 0.0};
    p.point = {0.0, 1.0};
    ASSERT_EQ(check_certificate(p).defect, "");
    EXPECT_EQ(judged(p, Claim::kOptimal, {0.0, 0.0}), Judgement::kOptimalWithout);
    EXPECT_EQ(judged(p, Claim::kOptimal, {0.0, 1.0}), Judgement::kOptimalLocally);

    // Neither the first point nor the far end of the ray refutes (1e8, 0), a point between them
    // does: (1e8, 1), where the ray passes x_0. The slope along the ray is within the tolerance.
    p.box = {{0.0, kInf}, {0.0, 1.0}};
    p.h.clear();
    p.cost = {-1e-8, -1.0};
    ASSERT_EQ(check_certificate(p).defect, "");
    EXPECT_EQ(judged(p, Claim::kOptimal, {1e8, 0.0}), Judgement::kOptimalWithout);
    EXPECT_TRUE(judge(p, {}, Claim::kOptimal, {1e8, 0.0}).refuted);
    EXPECT_FALSE(judge(p, {}, Claim::kOptimal, {1e8, 1.0}).refuted);
    EXPECT_EQ(judged(p, Claim::kOptimal, {1e8, 1.0}), Judgement::kOptimalExplained);
}

TEST(KnownAnswers, ANullVectorIsFoundByElimination) {
    const auto found = [](const Dense &rows, std::size_t columns) {
        std::vector<std::vector<Dyadic>> exact;
        for (const Values &row : rows) {
            std::vector<Dyadic> &to = exact.emplace_back();
            for (const double v : row) {
                to.push_back(decode(v));
            }
        }
        return detail_check::has_null_vector(exact, columns);
    };
    EXPECT_FALSE(found({}, 0));
    EXPECT_TRUE(found({}, 1));
    EXPECT_TRUE(found({{1.0, 1.0}}, 2));
    EXPECT_TRUE(found({{1.0, 3.0}, {0.5, 1.5}}, 2));
    EXPECT_FALSE(found({{1.0, 1.0}, {1.0, 1.0 + 0x1p-52}}, 2));
    EXPECT_FALSE(found({{0.0, 1.0}, {1.0, 0.0}}, 2));
    EXPECT_TRUE(found({{0.0, 1.0}, {0.0, 2.0}}, 2));
    EXPECT_FALSE(found({{0.0, 0.0, 1.0}, {0.0, 1.0, 5.0}, {2.0, 1.0, 1.0}}, 3));
    EXPECT_TRUE(found({{0.0, 1.0, 1.0}, {1.0, 0.0, 1.0}, {1.0, 1.0, 2.0}}, 3));
    EXPECT_FALSE(found({{0.0, 1.0, 1.0}, {1.0, 0.0, 1.0}, {1.0, 1.0, 2.0}, {1.0, 1.0, 1.0}}, 3));
}

// By the entries alone: each case has one minor that shows it, or none.
TEST(KnownAnswers, AnIndefiniteMatrixIsShownByItsMinors) {
    const auto shown = [](const Dense &h) {
        Problem p; // no ray
        p.h = h;
        return detail_check::shown_indefinite(p);
    };
    EXPECT_TRUE(shown({{-1.0}}));
    EXPECT_TRUE(shown({{1.0, 0.0}, {0.0, -0x1p-1074}}));
    EXPECT_TRUE(shown({{1.0, 2.0}, {2.0, 1.0}}));
    EXPECT_TRUE(shown({{0.0, 1.0}, {1.0, 0.0}}));
    EXPECT_TRUE(shown({{1.0, 0.0, 1.0}, {0.0, 1.0, 0.0}, {1.0, 0.0, 1.0 - 0x1p-53}}));
    EXPECT_FALSE(shown({}));
    EXPECT_FALSE(shown({{0.0}}));
    EXPECT_FALSE(shown({{1.0, -1.0}, {-1.0, 1.0}}));
    EXPECT_FALSE(shown({{2.0, -1.5, -1.5}, {-1.5, 2.0, -1.5}, {-1.5, -1.5, 2.0}})); // it is
}

// Reports of the second order that are wrong on purpose, with ends that are right.
TEST(KnownAnswers, AWrongReportOfTheSecondOrder) {
    using Report = SecondOrderReport;
    const auto with = [](const Problem &p, const Values &x, Report report,
                         Claim claim = Claim::kOptimal) {
        const Known known = check_certificate(p);
        EXPECT_EQ(known.defect, "");
        return judge(p, known, claim, x, {}, report).what;
    };
    // By hand: linear, every point of the row is a minimizer. (3, 1) is a vertex, (2, 2) lies
    // between two others.
    Problem p = by_hand();
    EXPECT_EQ(with(p, {3.0, 1.0}, Report::kStrict), Judgement::kRight); // not refuted
    EXPECT_EQ(with(p, {2.0, 2.0}, Report::kStrict), Judgement::kReportIsWrong);
    EXPECT_EQ(with(p, {2.0, 2.0}, Report::kConvex), Judgement::kRight);
    EXPECT_EQ(with(p, {2.0, 2.0}, Report::kNone), Judgement::kRight);
    EXPECT_EQ(with(p, {2.0, 2.0}, Report::kUncertified), Judgement::kReportIsWrong);
    // An end that claims nothing: only "convex" speaks about the problem.
    EXPECT_EQ(with(p, {2.0, 2.0}, Report::kStrict, Claim::kNone), Judgement::kNoAnswer);
    EXPECT_EQ(with(p, {2.0, 2.0}, Report::kUncertified, Claim::kNone), Judgement::kNoAnswer);
    // With (x_0 - x_1)^2 / 2 more there is one minimizer, (2, 2); with (x_0 + x_1)^2 / 2 and the
    // cost to go with it the whole row is again the set of them.
    p.point = {2.0, 2.0};
    p.root = {{1.0, -1.0}};
    p.h = {{1.0, -1.0}, {-1.0, 1.0}};
    EXPECT_EQ(with(p, {2.0, 2.0}, Report::kStrict), Judgement::kRight);
    EXPECT_EQ(with(p, {2.0, 2.0}, Report::kConvex), Judgement::kRight); // singular, not indefinite
    // On the row but for a rounding: it still counts as held.
    EXPECT_EQ(with(p, {2.0, 2.0 - 0x1p-30}, Report::kStrict), Judgement::kRight);
    p.root = {{1.0, 1.0}};
    p.h = {{1.0, 1.0}, {1.0, 1.0}};
    p.cost = {-5.0, -5.0};
    EXPECT_EQ(with(p, {2.0, 2.0}, Report::kStrict), Judgement::kReportIsWrong);
    // The square alone holds x_0 + x_1, and the row is another one, whose side is far away.
    p.a = {{1.0, -2.0}};
    p.sides = {{-kInf, 9.0}};
    p.cost = {-4.0, -4.0};
    p.y = {0.0};
    EXPECT_EQ(with(p, {2.0, 2.0}, Report::kStrict), Judgement::kReportIsWrong);

    // An indefinite H without a negative entry on its diagonal, and an unbounded problem whose H
    // only the ray shows to be indefinite.
    Problem ray;
    ray.truth = Truth::kUnbounded;
    ray.box = {{0.0, kInf}, {-kInf, kInf}};
    ray.point = {0.0, 0.0};
    ray.cost = {0.0, 0.0};
    ray.h = {{0.0, 1.0}, {1.0, 1.0}};
    ray.ray = {4.0, -1.0};
    EXPECT_EQ(with(ray, {0.0, 0.0}, Report::kConvex, Claim::kUnbounded), Judgement::kReportIsWrong);
    EXPECT_EQ(with(ray, {0.0, 0.0}, Report::kNone, Claim::kUnbounded), Judgement::kRight);
    ray.box.push_back({0.0, kInf});
    ray.point = {0.0, 0.0, 0.0};
    ray.cost = {0.0, 0.0, 0.0};
    ray.h = {{2.0, -1.5, -1.5}, {-1.5, 2.0, -1.5}, {-1.5, -1.5, 2.0}};
    ray.ray = {1.0, 1.0, 1.0};
    EXPECT_EQ(with(ray, {0.0, 0.0, 0.0}, Report::kConvex, Claim::kNone), Judgement::kReportIsWrong);
    EXPECT_EQ(with(ray, {0.0, 0.0, 0.0}, Report::kConvex), Judgement::kOptimalWithout);

    // The families: "convex" is wrong on every indefinite one and right on every other one, the
    // known point being the end.
    int not_strict = 0;
    for (int k = 0; k < 300; ++k) {
        SCOPED_TRACE(k);
        const Problem concave = make_problem(Family::kIndefinite, Truth::kBounded, k);
        ASSERT_EQ(with(concave, concave.point, Report::kConvex), Judgement::kReportIsWrong);
        const Problem open = make_problem(Family::kIndefinite, Truth::kUnbounded, k);
        ASSERT_EQ(with(open, open.point, Report::kConvex, Claim::kUnbounded),
                  Judgement::kReportIsWrong);
        const Problem convex = make_problem(Family::kConvex, Truth::kBounded, k);
        ASSERT_EQ(with(convex, convex.point, Report::kConvex), Judgement::kRight);
        for (const Problem *q : {&concave, &convex}) {
            not_strict += with(*q, q->point, Report::kStrict) == Judgement::kReportIsWrong ? 1 : 0;
        }
        // Inside the box of a column of F, where H is concave.
        for (std::size_t j = 0; j < concave.n(); ++j) {
            if (concave.in_f(j)) {
                Values x = concave.point;
                x[j] += 0x1p-40;
                ASSERT_EQ(with(concave, x, Report::kStrict), Judgement::kReportIsWrong);
            }
        }
    }
    EXPECT_GT(not_strict, 50);
    EXPECT_LT(not_strict, 550);
}

// "Strict" speaks of the variables that are in a term of the problem. Along another one the
// objective is constant and x can move both ways, and the report is right all the same.
TEST(KnownAnswers, AVariableInNoTermRefutesNoStrictMinimizer) {
    const auto strict = [](const Problem &p, const Values &x) {
        const Known known = check_certificate(p);
        EXPECT_EQ(known.defect, "");
        return judge(p, known, Claim::kOptimal, x, {}, SecondOrderReport::kStrict).what;
    };
    // min 2 x_0 - x_0^2 / 2 with x_0 in [0, 1]: 0 is the strict minimizer. x_1 is in no term.
    Problem p;
    p.family = Family::kIndefinite;
    p.truth = Truth::kBounded;
    p.box = {{0.0, 1.0}, {-kInf, kInf}};
    p.cost = {2.0, 0.0};
    p.h = {{-1.0, 0.0}, {0.0, 0.0}};
    p.falls = {1, 0};
    p.point = {0.0, 0.0};
    EXPECT_EQ(strict(p, {0.0, 0.0}), Judgement::kRight);
    EXPECT_EQ(strict(p, {0.0, 3.0}), Judgement::kRight);
    EXPECT_EQ(strict(p, {0x1p-40, 3.0}), Judgement::kReportIsWrong); // x_0 is still read

    // One entry in any term counts, of whatever size: a row whose sides are far away,
    Problem in_row = p;
    in_row.a = {{0.0, 1e-300}};
    in_row.sides = {{-1.0, 1.0}};
    in_row.y = {0.0};
    EXPECT_EQ(strict(in_row, {0.0, 3.0}), Judgement::kReportIsWrong);
    // a cost,
    Problem with_cost = p;
    with_cost.box[1] = {0.0, 1.0};
    with_cost.cost[1] = 1e-300;
    EXPECT_EQ(strict(with_cost, {0.0, 0.5}), Judgement::kReportIsWrong);
    // and H, here with a cost that puts the known point at a bound.
    Problem in_h = with_cost;
    in_h.h[1][1] = -1e-300;
    in_h.cost[1] = 2e-300;
    in_h.falls = {1, 1};
    EXPECT_EQ(strict(in_h, {0.0, 0.5}), Judgement::kReportIsWrong);

    // Beside such a variable another direction is found as before: every point of the row is a
    // minimizer, (3, 1) is a vertex and (2, 2) is none.
    Problem flat = by_hand();
    flat.a[0].push_back(0.0);
    flat.box.push_back({-kInf, kInf});
    flat.cost.push_back(0.0);
    flat.point.push_back(0.0);
    EXPECT_EQ(strict(flat, {3.0, 1.0, 5.0}), Judgement::kRight);
    EXPECT_EQ(strict(flat, {2.0, 2.0, 5.0}), Judgement::kReportIsWrong);
}

// The allowance is a sum of its two parts, each as large as it is said to be.
TEST(KnownAnswers, TheAllowanceGrowsWithTheWayAndTheScale) {
    Problem p; // min x^2 / 2 - s x with x free: the value -s^2 / 2 at s
    p.truth = Truth::kBounded;
    p.box = {{-kInf, kInf}};
    p.h = {{1.0}};
    p.root = {{1.0}};
    p.cost = {-1024.0};
    p.point = {1024.0};
    p.sides.clear();
    ASSERT_EQ(check_certificate(p).defect, "");
    // The excess is e^2 / 2, the allowance 2e-8 * 1024 e + 1e-7 * 2^19.
    EXPECT_EQ(judged(p, Claim::kOptimal, {1024.0 + 0.3235}), Judgement::kRight);
    EXPECT_EQ(judged(p, Claim::kOptimal, {1024.0 + 0.3240}), Judgement::kAboveKnown);
}

// The point of this file: known answers that are wrong on purpose, with ends that are right.
TEST(KnownAnswers, AWrongKnownAnswerIsReported) {
    const Problem p = by_hand();
    const Values end{3.0, 1.0};
    const Known right = check_certificate(p);
    // A value that no point has: the end is reported as above it.
    Known wrong = right;
    wrong.twice_lower = wrong.twice_upper = dy_sub(right.twice_upper, decode(0x1p-10));
    EXPECT_EQ(judge(p, wrong, Claim::kOptimal, end).what, Judgement::kAboveKnown);
    // One that is too high: a point is better than the bound that is said to be proven, whatever
    // the end claims.
    wrong.twice_lower = wrong.twice_upper = dy_add(right.twice_upper, decode(0x1p-10));
    for (const Claim claim :
         {Claim::kOptimal, Claim::kNone, Claim::kUnbounded, Claim::kInfeasible}) {
        EXPECT_EQ(judge(p, wrong, claim, end).what, Judgement::kKnownAnswerIsWrong);
    }
    // The wrong kind of answer.
    Problem other = p;
    other.truth = Truth::kUnbounded;
    EXPECT_EQ(judge(other, {}, Claim::kOptimal, end).what, Judgement::kOptimalWithout);
}

// ---- with the kernel ---------------------------------------------------------------------------

// The same on ends of the kernel: with the right answers none is wrong where nothing is known to go
// wrong, and with an answer moved to either side every one is reported.
TEST(KnownAnswers, TheEndsOfTheKernelOnWholeNumbers) {
    if (!hven::detail::cert::FpEnvGuard::supported()) {
        GTEST_SKIP() << "no guard for this environment";
    }
    int at_minimum = 0;
    for (int k = 0; k < 300; k += 3) { // whole numbers
        SCOPED_TRACE(k);
        const Problem p = make_problem(Family::kLinear, Truth::kBounded, k);
        const Known known = check_certificate(p);
        const Stored stored(p);
        const KernelResult r = hven::detail::kernel::minimize(stored.input(), {});
        const Claim claim = hven::kernel_sets::claim_of(r);
        const Verdict v = judge(p, known, claim, r.x);
        EXPECT_TRUE(v.what == Judgement::kRight || v.what == Judgement::kNoAnswer)
            << name_of(v.what);
        if (v.what != Judgement::kRight) {
            continue;
        }
        ++at_minimum;
        const Dyadic off = times(0x1p-10, larger(decode(1.0), dy_abs(known.twice_upper)));
        Known wrong = known;
        wrong.twice_lower = wrong.twice_upper = dy_sub(known.twice_upper, off);
        EXPECT_EQ(judge(p, wrong, claim, r.x).what, Judgement::kAboveKnown);
        wrong.twice_lower = wrong.twice_upper = dy_add(known.twice_upper, off);
        EXPECT_EQ(judge(p, wrong, claim, r.x).what, Judgement::kKnownAnswerIsWrong);
    }
    EXPECT_GT(at_minimum, 80);
}

// ---- with a trust radius -----------------------------------------------------------------------

WithinRadius cut(const Problem &p, double radius) {
    const Stored stored(p);
    KernelInput in = stored.input();
    in.trust_radius = radius;
    return within_radius(p, in);
}
Judgement judged(const WithinRadius &w, Claim claim, const Values &x, const Values &y = {},
                 SecondOrderReport report = SecondOrderReport::kNone) {
    return judge(w, claim, x, y, {}, report).what;
}

TEST(KnownAnswersRadius, TheAnswerStaysWhereThePointIsInside) {
    const Problem p = by_hand(); // the point (3, 1)
    const WithinRadius all = cut(p, 3.0);
    EXPECT_TRUE(all.answered);
    EXPECT_TRUE(all.point_inside);
    EXPECT_EQ(judged(all, Claim::kOptimal, {3.0, 1.0}), Judgement::kRight);
    EXPECT_EQ(judged(all, Claim::kOptimal, {3.0, 0.5}), Judgement::kAboveKnown);

    const WithinRadius part = cut(p, std::nextafter(3.0, 0.0));
    EXPECT_FALSE(part.answered);
    EXPECT_FALSE(part.point_inside);
    EXPECT_EQ(part.problem.box[0].upper, std::nextafter(3.0, 0.0));
    EXPECT_EQ(part.problem.box[0].lower, 0.0);
    EXPECT_THROW((void)cut(p, kInf), std::invalid_argument);
    Problem crossed = p;
    crossed.box[0] = {3.0, 2.0};
    EXPECT_THROW((void)cut(crossed, 1.0), std::invalid_argument);
}

TEST(KnownAnswersRadius, WithoutAKnownAnswer) {
    const WithinRadius w = cut(by_hand(), 1.0); // the box [0, 1]^2
    ASSERT_FALSE(w.answered);
    EXPECT_EQ(judged(w, Claim::kNone, {1.0, 1.0}), Judgement::kNoAnswer);
    EXPECT_EQ(judged(w, Claim::kOptimal, {1.0, 1.0}), Judgement::kRight);
    EXPECT_EQ(judged(w, Claim::kOptimal, {0.0, 0.0}), Judgement::kRight); // not checked here
    EXPECT_EQ(judged(w, Claim::kOptimal, {2.0, 1.0}), Judgement::kOutsideBox);
    EXPECT_EQ(judged(w, Claim::kUnbounded, {1.0, 1.0}), Judgement::kUnboundedWithout);
    EXPECT_EQ(judged(w, Claim::kOptimal, {1.0, 1.0}, {}, SecondOrderReport::kUncertified),
              Judgement::kReportIsWrong);

    // x_0 + x_1 >= 4 on [0, 3]^2 has no point with a radius of 1: y = -1 gives -2 > -4.
    Problem p = by_hand();
    p.sides = {{4.0, kInf}};
    p.cost = {1.0, 1.0};
    p.y = {1.0};
    const WithinRadius none = cut(p, 1.0);
    ASSERT_FALSE(none.answered);
    EXPECT_EQ(judged(none, Claim::kInfeasible, {1.0, 1.0}, {-1.0}), Judgement::kRight);
    EXPECT_EQ(judged(none, Claim::kInfeasible, {1.0, 1.0}, {1.0}), Judgement::kInfeasibleWithout);
    EXPECT_EQ(judged(none, Claim::kInfeasible, {1.0, 1.0}), Judgement::kInfeasibleWithout);
    // With 2 it has the point (2, 2), and the same multipliers prove nothing.
    EXPECT_EQ(judged(cut(p, 2.0), Claim::kInfeasible, {1.0, 1.0}, {-1.0}),
              Judgement::kInfeasibleWithout);
}

// An unbounded problem has a minimizer if its point is inside, and no known one.
TEST(KnownAnswersRadius, OnTheFamilies) {
    int inside = 0;
    for (int k = 0; k < 100; ++k) {
        SCOPED_TRACE(k);
        for (const Family family : {Family::kLinear, Family::kConvex, Family::kIndefinite,
                                    Family::kSmallEntries, Family::kMediumEntries}) {
            SCOPED_TRACE(name_of(family));
            const Problem open = make_problem(family, Truth::kUnbounded, k);
            const WithinRadius w = cut(open, 5.0);
            EXPECT_FALSE(w.answered);
            EXPECT_TRUE(w.point_inside); // no coordinate is above 5
            EXPECT_EQ(judged(w, Claim::kUnbounded, open.point), Judgement::kUnboundedWithout);
            EXPECT_EQ(judged(w, Claim::kInfeasible, open.point, {}), Judgement::kInfeasibleWithout);
            EXPECT_EQ(judged(w, Claim::kOptimal, open.point), family == Family::kIndefinite
                                                                  ? Judgement::kOptimalLocally
                                                                  : Judgement::kRight);
            EXPECT_TRUE(cut(make_problem(family, Truth::kInfeasible, k), 1.0).answered);
            inside += cut(make_problem(family, Truth::kBounded, k), 5.0).answered ? 1 : 0;
        }
    }
    EXPECT_EQ(inside, 400); // the odd ones of two families have a point far away
}

} // namespace
