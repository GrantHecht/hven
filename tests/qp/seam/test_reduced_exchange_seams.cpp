// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The factor of the reduced Hessian that stays over an exchange of the basis: beside the matrix
// that belongs to it, formed and factorized here and not by the kernel, and where an answer must
// not rest on it. The second part spoils the factor through OptimalityPhaseSeam::on_entering: the
// entry that a label has in the row of the leaving one is altered, which the factor alone reads.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <functional>
#include <limits>
#include <span>
#include <utility>
#include <vector>

#include <Eigen/Dense>
#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/kernel_arithmetic.h>
#include <hven/detail/qp/kernel/optimality_phase.h>
#include <hven/detail/qp/kernel/optimality_phase_seam.h>
#include <hven/detail/qp/kernel/reduced_factor.h>

#include "qp/support/kernel_test_support.h"

namespace {

using namespace hven::detail::kernel;
using hven::basis_test::Draw;
using hven::detail::basis::BasisReason;
using hven::kernel_test::events;
using hven::kernel_test::kInf;
using hven::kernel_test::Qp;
using Phase = hven::detail::testing::OptimalityPhaseSeam;
using Report = hven::detail::cert::SecondOrder;
using S = LabelState;
namespace hc = hven::detail::cert;
using Point = std::vector<double>;
using Index = hc::Index;

constexpr Qp::Sides kFree{-kInf, kInf};

class ReducedExchange : public ::testing::Test {
  protected:
    void SetUp() override { Phase::reset(); }
    void TearDown() override { Phase::reset(); }
    // H dense, by rows.
    KernelResult solve(const Qp &q, const std::vector<Point> &h) {
        std::vector<Index> outer{0};
        std::vector<Index> inner;
        Point values;
        for (const Point &r : h) {
            for (std::size_t k = 0; k < r.size(); ++k) {
                if (r[k] != 0.0) {
                    inner.push_back(static_cast<Index>(k));
                    values.push_back(r[k]);
                }
            }
            outer.push_back(static_cast<Index>(values.size()));
        }
        KernelInput in = q.input();
        in.hessian = {static_cast<Index>(h.size()), outer.data(), inner.data(), values.data()};
        trace.clear();
        options.trace = [this](const TraceEvent &e) { trace.push_back(e); };
        return minimize(in, start, options);
    }
    [[nodiscard]] bool exchanged() const { return !events(trace, TraceKind::kExchange).empty(); }
    KernelStart start;
    KernelOptions options;
    std::vector<TraceEvent> trace;
};

// ---- beside the matrix it belongs to -----------------------------------------------------------

std::size_t at(Index i) { return static_cast<std::size_t>(i); }

struct Made {
    std::vector<Point> rows;
    std::vector<Qp::Sides> row_sides;
    std::vector<Qp::Sides> box;
    Point cost;
    std::vector<Point> h;
    KernelStart start;
};

// Up to 12 variables and 6 rows around a point inside; every fourth problem is not convex. In every
// second one several variables have neither a cost nor curvature of their own there, all others the
// cost of a minimizer without the rows, and the start is that point with every variable
// superbasic: the labels without curvature ask to join after each exchange and are refused.
Made make(int seed) {
    Draw draw(static_cast<std::uint64_t>(seed) + 1);
    const auto unit = [&] { return (static_cast<double>(draw.below(2001)) - 1000.0) / 1000.0; };
    const std::size_t n = 5 + at(draw.below(8));
    const std::size_t m = 1 + at(draw.below(6));
    const bool flat = seed % 2 == 0;
    Made q;
    Point inside(n);
    std::generate(inside.begin(), inside.end(), unit);
    for (std::size_t i = 0; i < m; ++i) {
        Point row(n, 0.0);
        double activity = 0.0;
        for (std::size_t j = 0; j < n; ++j) {
            row[j] = draw.below(2) == 0 ? unit() : 0.0;
            activity += row[j] * inside[j];
        }
        q.rows.push_back(row);
        q.row_sides.push_back({-kInf, activity + 0.3 * std::abs(unit())});
    }
    q.h.assign(n, Point(n, 0.0));
    const std::size_t rank = flat ? n / 2 : n;
    for (std::size_t k = 0; k < rank; ++k) {
        Point v(n, 0.0);
        std::generate(v.begin(), v.end(), [&] { return draw.below(3) == 0 ? unit() : 0.0; });
        v[k] += 1.0;
        for (std::size_t i = 0; i < n; ++i) {
            for (std::size_t j = 0; j < n; ++j) {
                q.h[i][j] += v[i] * v[j];
            }
        }
    }
    if (seed % 4 == 1) {
        q.h[0][0] -= 1.5;
    }
    const Point away = [&] {
        Point z(n);
        std::generate(z.begin(), z.end(), [&] { return 3.0 * unit(); });
        return z;
    }();
    for (std::size_t j = 0; j < n; ++j) {
        double c = flat ? 0.0 : 3.0 * unit();
        for (std::size_t k = 0; k < n && flat; ++k) {
            c -= q.h[j][k] * away[k];
        }
        q.cost.push_back(c);
        q.box.push_back(
            {inside[j] - 2.0 * std::abs(unit()) - 0.01, inside[j] + 2.0 * std::abs(unit()) + 0.01});
    }
    if (flat) {
        q.start.kind = StartKind::kWarm;
        q.start.x = inside;
        q.start.labels.state.assign(n, S::kSuperbasic);
        q.start.labels.state.resize(n + m, S::kBasic);
        q.start.labels.side.assign(n + m, NonbasicSide::kLower);
    }
    return q;
}

// M = Z'HZ for the labels of the factor, with a dense inverse of the basis.
class Beside {
  public:
    explicit Beside(const Made &q) {
        const auto n = static_cast<Eigen::Index>(q.box.size());
        const auto m = static_cast<Eigen::Index>(q.rows.size());
        a_.setZero(m, n + m);
        h_.setZero(n + m, n + m);
        for (Eigen::Index i = 0; i < m; ++i) {
            const Point &row = q.rows[static_cast<std::size_t>(i)];
            const Point side{q.row_sides[static_cast<std::size_t>(i)].upper};
            const int e = hc::row_scale(row, side).exponent; // the kernel's slack is so scaled
            for (Eigen::Index j = 0; j < n; ++j) {
                a_(i, j) = std::ldexp(row[static_cast<std::size_t>(j)], e);
            }
            a_(i, n + i) = -1.0;
        }
        for (Eigen::Index i = 0; i < n; ++i) {
            for (Eigen::Index j = 0; j < n; ++j) {
                h_(i, j) = q.h[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)];
            }
        }
    }
    // Empty where the basis is ill conditioned: the numbers of both sides are then poor.
    [[nodiscard]] Eigen::MatrixXd matrix(std::span<const Index> basis,
                                         std::span<const Index> labels) const {
        Eigen::MatrixXd b(a_.rows(), a_.rows());
        for (std::size_t c = 0; c < basis.size(); ++c) {
            b.col(static_cast<Eigen::Index>(c)) = a_.col(basis[c]);
        }
        const Eigen::MatrixXd inverse = b.fullPivLu().inverse();
        if (!(b.norm() * inverse.norm() < 1e4)) {
            return {};
        }
        Eigen::MatrixXd z =
            Eigen::MatrixXd::Zero(a_.cols(), static_cast<Eigen::Index>(labels.size()));
        for (std::size_t j = 0; j < labels.size(); ++j) {
            const auto column = static_cast<Eigen::Index>(j);
            z(labels[j], column) = 1.0;
            const Eigen::VectorXd basic = -inverse * a_.col(labels[j]);
            for (std::size_t c = 0; c < basis.size(); ++c) {
                z(basis[c], column) = basic(static_cast<Eigen::Index>(c));
            }
        }
        return z.transpose() * h_ * z;
    }

  private:
    Eigen::MatrixXd a_;
    Eigen::MatrixXd h_;
};

// After every exchange the factor that has stayed is that of the present matrix, and the bound that
// has stayed is below the smallest eigenvalue of it in the units that are kept.
TEST_F(ReducedExchange, TheFactorIsThatOfThePresentMatrix) {
    int updated = 0;
    int bounds = 0;
    int renewed = 0; // given up between two exchanges
    double worst = 0.0;
    Index entered = 0;
    Index carried = 0;
    for (int seed = 0; seed < 600; ++seed) {
        SCOPED_TRACE(seed);
        const Made made = make(seed);
        const Beside beside(made);
        Qp q{made.rows, made.row_sides, made.box};
        q.cost = made.cost;
        start = made.start;
        std::size_t exchanges = 0;
        bool was_updated = false;
        Phase::on_bound = [&](const hc::ReducedFactor &f, const hc::KeptBound &kept,
                              std::span<const Index> basis) {
            const std::size_t now = events(trace, TraceKind::kExchange).size();
            renewed += was_updated && !f.stands() && exchanges == now ? 1 : 0;
            exchanges = now;
            was_updated = f.updated();
            if (!f.updated()) {
                return;
            }
            const Eigen::MatrixXd m = beside.matrix(basis, f.labels());
            if (m.size() == 0) {
                return;
            }
            ++updated;
            for (Index j = 0; j < f.size(); ++j) {
                for (Index i = 0; i <= j; ++i) {
                    double sum = -m(i, j);
                    for (Index t = 0; t <= i; ++t) {
                        sum += f.entry(t, i) * f.entry(t, j);
                    }
                    worst = std::max(worst, std::abs(sum) / std::sqrt(m(i, i) * m(j, j)));
                }
            }
            if (kept.lambda.defined) {
                ++bounds;
                ASSERT_EQ(kept.unit.size(), at(f.size()));
                const Eigen::VectorXd u = Eigen::Map<const Eigen::VectorXd>(
                    kept.unit.data(), static_cast<Eigen::Index>(kept.unit.size()));
                const Eigen::MatrixXd in_units = u.asDiagonal() * m * u.asDiagonal();
                const double smallest =
                    Eigen::SelfAdjointEigenSolver<Eigen::MatrixXd>(in_units, Eigen::EigenvaluesOnly)
                        .eigenvalues()(0);
                EXPECT_LE(kept.lambda.value, smallest * (1.0 + 1e-8) + 1e-12);
            }
        };
        const KernelResult r = solve(q, made.h);
        entered += r.reduced.exchanges_reduced;
        carried += r.reduced.exchanges_carried;
    }
    EXPECT_LT(worst, 1e-10);
    // That the sets reach what is asked here.
    EXPECT_GT(updated, 300);
    EXPECT_GT(bounds, 30);
    EXPECT_GT(entered, 300);
    EXPECT_GT(carried, 50);
    EXPECT_GT(renewed, 50);
    std::printf("[ exchange ] updated %d bounds %d renewed %d entered %ld carried %ld worst %.3g\n",
                updated, bounds, renewed, static_cast<long>(entered), static_cast<long>(carried),
                worst);
}

// ---- answers that do not rest on it ------------------------------------------------------------

// min (x0^2 + x1^2 + x2^2) / 2 - 4 x0 - c1 x1 - c2 x2 with 2 x0 + x1 <= 5/2, all free and
// superbasic, from 0. A part of the first step ends at the row, and x0 enters the basis with twice
// the entry of x1. The matrix over x1 and x2 is then diag(5/4, 1), and the multipliers are as c1 -
// 2 to c2. The minimizer on the row has x1 = (8 c1 - 11) / 10 and x2 = c2. For c1 = 2 and c2 = 0
// the first step ends there.
class SpoiledFactor : public ReducedExchange {
  protected:
    void SetUp() override {
        ReducedExchange::SetUp();
        Phase::without_matrix = [this] {
            runs_after += exchanged() ? 1 : 0;
            return false;
        };
        begin({S::kSuperbasic, S::kSuperbasic, S::kSuperbasic, S::kBasic});
    }
    void begin(const std::vector<S> &states) { // one row
        start.kind = StartKind::kWarm;
        start.x.assign(states.size() - 1, 0.0);
        start.labels.state = states;
        start.labels.side.assign(states.size(), NonbasicSide::kLower);
    }
    // The entry of x1 beside that of x0. The factor alone reads it: for it the matrix is
    // diag(1 + quotient^2, 1).
    static void spoil(double quotient) {
        Phase::on_entering = [quotient, of_x0 = 0.0](EnteringColumn &c) mutable {
            if (c.label == 0) {
                of_x0 = c.entry;
            } else if (c.label == 1) {
                c.entry = quotient * of_x0;
                c.allowed = false; // x0 is to enter, however large this is
            }
        };
    }
    KernelResult solve_with(double c1, double c2) {
        Qp q{{{2.0, 1.0, 0.0}}, {{-kInf, 2.5}}, {kFree, kFree, kFree}};
        q.cost = {-4.0, -c1, -c2};
        return solve(q, {{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}});
    }
    static void expect_optimal(const KernelResult &r, double c1, double c2) {
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        ASSERT_GE(r.x.size(), 3U);
        EXPECT_NEAR(r.x[1], 0.8 * c1 - 1.1, 1e-8);
        EXPECT_NEAR(r.x[2], c2, 1e-8);
        EXPECT_NEAR(2.0 * r.x[0] + r.x[1], 2.5, 1e-8);
        EXPECT_EQ(r.reduced.exchanges_reduced, 1);
    }
    int runs_after = 0; // runs over the labels of the factor since the exchange
};

// Every step after the exchange is refused as long as the factor is the one that has stayed. With
// one scale that is an end. It is not taken before the step was tried with a formed one, also where
// the factors of the basis are left as they are.
TEST_F(SpoiledFactor, AnEndAsksForAFormedOne) {
    options.dual_rule = hc::DualRule::kOneScale;
    options.refactor_before_end = false;
    int followed = 0;
    Phase::on_direction = [&](std::span<double>, bool) { ++followed; };
    Phase::refuses_step = [&] { return followed > 1 && runs_after == 0; };
    const KernelResult r = solve_with(4.0, 1.0);
    expect_optimal(r, 4.0, 1.0);
    EXPECT_EQ(r.reduced.newton_directions, 3);
    EXPECT_EQ(runs_after, 1);
}

// With the quotient 12/5 the factor stands for (13/5)^2 in place of 5/4. Then a step to the
// minimizer along the direction leaves up to 11/16 of the multipliers, and does so for these costs.
// The count begins anew once, because x is read anew after five iterations. After three more steps
// the bound is asked for. Its run brings the matrix too, which replaces the factor, and the steps
// that the old one has made do not count: one more ends at the minimizer.
TEST_F(SpoiledFactor, AFactorThatIsReplacedBeginsTheCountAnew) {
    spoil(2.4);
    const KernelResult r = solve_with(4.6, 1.0);
    expect_optimal(r, 4.6, 1.0);
    EXPECT_EQ(r.reduced.newton_not_halved, 0);
    EXPECT_EQ(r.reduced.newton_directions, 1 + 3 + 3 + 1);
}

// The step over x1 is refused as above, and there is nothing to be gained by it. "Stationary" is
// not said before it was tried with a formed factor.
TEST_F(SpoiledFactor, NothingToBeGainedIsAskedWithAFormedOne) {
    int followed = 0;
    Phase::on_direction = [&](std::span<double>, bool) { ++followed; };
    Phase::refuses_step = [&] { return followed > 1 && runs_after == 0; };
    const KernelResult r = solve_with(2.0 + 0x1p-20, 0.0);
    expect_optimal(r, 2.0 + 0x1p-20, 0.0);
    EXPECT_EQ(r.reduced.stationary_kept, 0);
    EXPECT_EQ(runs_after, 1);
}

// Numbers at the end of the range: H = 2^-950 diag(1, 2^-45), and a cost of x0 alone. Its first
// step ends at the row. Without the entry of x1 the factor stands for 2^-995, and the multiplier
// 2^31 of x1 over that is no double. Over 2^-952, the matrix it should be, it is one.
TEST_F(SpoiledFactor, AnOverflowIsNoEndBeforeAFormedOne) {
    begin({S::kSuperbasic, S::kSuperbasic, S::kBasic});
    spoil(0.0);
    Qp q{{{2.0, 1.0}}, {{-kInf, 2.5}}, {kFree, kFree}};
    q.cost = {-0x1p32, 0.0};
    const KernelResult r = solve(q, {{0x1p-950, 0.0}, {0.0, 0x1p-995}});
    EXPECT_EQ(r.reduced.exchanges_reduced, 1);
    EXPECT_NE(r.basis_reason, BasisReason::kNonfiniteSolve);
    EXPECT_GE(runs_after, 1);
}

// The same for the direction of a released label. H over x0 and x1 is as above. x2 in [0, 1/2]
// moves first, and x0 with it, until the row stops x0; it goes on to 1/2, and x1 moves with it so
// that its multiplier stays 0. Conjugate to x1 the direction of x3 has 2^30 over the matrix of x1.
// It moves x1 very much further than x3, and the entries of H for the two are 2^2008 apart. That is
// beyond the range of about 2^100 in which a curvature is told from rounding (LineRates): the one
// along this direction counts as 0, and x3 goes from side to side and can be released many times.
TEST_F(SpoiledFactor, AnOverflowOfAReleasedLabelIsNoEndEither) {
    begin({S::kSuperbasic, S::kSuperbasic, S::kNonbasic, S::kNonbasic, S::kBasic});
    spoil(0.0);
    options.price_rule = PriceRule::kLargestPrice;
    const double s = 0x1p-950;
    Qp q{{{2.0, 1.0, 0.0, 0.0}}, {{-kInf, 2.5}}, {kFree, kFree, {0.0, 0.5}, {0.0, 1.0}}};
    q.cost = {0.0, 0.0, -1024.0, -1.0};
    const KernelResult r = solve(q, {{s, 0.0, -4.0 * s, 0.0},
                                     {0.0, 0x1p-45 * s, 0.0, 0x1p30},
                                     {-4.0 * s, 0.0, 200.0 * s, 0.0},
                                     {0.0, 0x1p30, 0.0, 0x1p1013}});
    EXPECT_EQ(r.reduced.exchanges_reduced, 1);
    EXPECT_GE(r.optimality.released, 2);
    EXPECT_NE(r.basis_reason, BasisReason::kNonfiniteSolve);
    EXPECT_GE(runs_after, 1);
}

// An update that fails takes the factor away, and a run follows: the quotient is no double.
TEST_F(SpoiledFactor, AnUpdateThatFailsIsFollowedByARun) {
    Phase::on_entering = [](EnteringColumn &c) {
        if (c.label == 0) {
            c.entry = 0.5;
        } else if (c.label == 1) {
            c.entry = 0x1p1023;
            c.allowed = false;
        }
    };
    const KernelResult r = solve_with(4.0, 1.0);
    expect_optimal(r, 4.0, 1.0);
    EXPECT_EQ(r.reduced.newton_directions, 2);
    EXPECT_EQ(runs_after, 1);
}

// The same problem beside x3 in [0, 1/2], which is released first and needs the bound of x0, x1 and
// x2. They do not move with it here: `on_direction` holds them. At its bound 1/2 its terms with
// them are their costs -4, -c1 and -c2, and from there on all is as above, but the bound stands
// beside the factor. x4 has no cost at the start and is refused there.
class SpoiledFactorWithABound : public SpoiledFactor {
  protected:
    void SetUp() override {
        SpoiledFactor::SetUp();
        begin({S::kSuperbasic, S::kSuperbasic, S::kSuperbasic, S::kNonbasic, S::kSuperbasic,
               S::kBasic});
        Phase::holds_back = [](Index l) { return l == 4; };
        Phase::on_trial = [this](ReducedRun &run, Index) {
            if (!exchanged()) {
                run.in_units.lambda = {};
            }
        };
        Phase::on_direction = [first = true](std::span<double> d, bool) mutable {
            if (std::exchange(first, false)) {
                d[0] = d[1] = d[2] = 0.0;
            }
        };
    }
    // `term` is that of x4 with x1, and against it with x3.
    KernelResult solve_with(double c1, double c2, double term) {
        Qp q{{{2.0, 1.0, 0.0, 0.0, 0.0}}, {{-kInf, 2.5}}, {kFree, kFree, kFree, {0.0, 0.5}, kFree}};
        q.cost = {0.0, 0.0, 0.0, -400.0, 0.0};
        return solve(q, {{1.0, 0.0, 0.0, -8.0, 0.0},
                         {0.0, 1.0, 0.0, -2.0 * c1, term},
                         {0.0, 0.0, 1.0, -2.0 * c2, 0.0},
                         {-8.0, -2.0 * c1, -2.0 * c2, 400.0, -term},
                         {0.0, term, 0.0, -term, 1.0}});
    }
};

// The bound is there, so no run is asked for after three steps, and the third has not halved what
// was left. The steps are not given up for that before they were made with a formed factor. Before
// x is read anew there is one step less than above, because x3 was released first.
TEST_F(SpoiledFactorWithABound, NewtonStepsAreGivenUpWithAFormedOne) {
    spoil(2.4);
    const KernelResult r = solve_with(4.6, 1.0, 0.0);
    expect_optimal(r, 4.6, 1.0);
    EXPECT_EQ(r.reduced.newton_not_halved, 0);
    EXPECT_EQ(r.reduced.newton_directions, 1 + 2 + 3 + 1);
}

// With the quotient 2^30 the factor stands for 1 + 2^60. Beside that no pivot of x4 is large
// enough, and x4, whose multiplier is 0 again where the first step has ended, would be refused. It
// is asked again with a formed factor, and joins.
TEST_F(SpoiledFactorWithABound, ALabelIsRefusedWithAFormedOne) {
    spoil(0x1p30);
    const KernelResult r = solve_with(2.0, 0.0, 0.5);
    expect_optimal(r, 2.0, 0.0);
    EXPECT_EQ(r.reduced.thaw_refused_pivot, 0);
    EXPECT_EQ(r.reduced.thawed, 1);
    EXPECT_EQ(r.labels.state[4], S::kSuperbasic);
    EXPECT_GE(runs_after, 1);
}

} // namespace
