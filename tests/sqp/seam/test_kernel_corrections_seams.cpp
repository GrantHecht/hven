// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The second-order correction on the active-set kernel, which is where
// SqpSolverImpl::use_active_set_kernel(true) puts it, and the labels the next subproblem
// starts from: those of the correction if it was taken, and else those of the subproblem whose step
// it was to correct. Refusals come in through KernelQpAdapterSeam (docs/testing.md), which also
// shows what a call starts from; the solves behind them are real. Compiled only into
// hven_sqp_seam_tests.

#include <algorithm>
#include <cmath>
#include <numeric>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/inner_boundary.h>
#include <hven/detail/sqp/kernel_qp_adapter.h>
#include <hven/detail/sqp/kernel_qp_adapter_seam.h>
#include <hven/detail/sqp/ladder_testing.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/sqp/sqp_solver_types.h>

#include "sqp/support/two_variable_models.h"

namespace {

using namespace hven;
using namespace hven::detail;
using hven::detail::basis::LabelState;
using hven::detail::basis::NonbasicSide;
using hven::detail::kernel::KernelReason;
using hven::detail::kernel::KernelResult;
using hven::detail::kernel::KernelStart;
using hven::detail::kernel::KernelStatus;
using hven::detail::kernel::StartKind;
using hven::test_support::CircleProblem;
using Seam = hven::detail::testing::KernelQpAdapterSeam;
using WalkSeam = hven::detail::testing::SqpLadderSeam;

class KernelCorrections : public ::testing::Test {
  protected:
    void SetUp() override { TearDown(); }
    void TearDown() override {
        Seam::reset();
        WalkSeam::reset();
    }
};

// ---------------------------------------------------------------- the labels

// min (x0 - a)^2 + (x1 - b)^2 in [0, 4]^2 with x0 + x1 <= 3
QpProblem in_a_corner(double a, double b) {
    QpProblem qp;
    qp.H = SpMatRM(2, 2);
    qp.H.insert(0, 0) = 2.0;
    qp.H.insert(1, 1) = 2.0;
    qp.H.makeCompressed();
    qp.g = Vec(2);
    qp.g << -2.0 * a, -2.0 * b;
    qp.Ae = SpMatRM(0, 2);
    qp.be = Vec(0);
    qp.Ai = SpMatRM(1, 2);
    qp.Ai.insert(0, 0) = 1.0;
    qp.Ai.insert(0, 1) = 1.0;
    qp.Ai.makeCompressed();
    qp.bi = Vec::Constant(1, 3.0);
    qp.lower = Vec::Zero(2);
    qp.upper = Vec::Constant(2, 4.0);
    return qp;
}

KernelQpAnswer ask(KernelQpAdapter &k, const QpProblem &qp, const QpSolution *seed) {
    return k.solve({.qp = qp, .seed = seed, .compare_with_zero = false});
}

// Another problem of the same shape is solved in between, with another working set. Its labels are
// the wrong ones for the first activity, and with those put back the first problem is solved with
// the work of a repeat.
TEST_F(KernelCorrections, LabelsThatArePutBackAreTheOldOnes) {
    KernelQpAdapter k{QpOptions{}};
    EXPECT_FALSE(k.keeps_labels());
    const QpProblem first = in_a_corner(-1.0, 5.0);
    const QpProblem other = in_a_corner(5.0, -1.0);
    const KernelQpAnswer a = ask(k, first, nullptr);
    ASSERT_EQ(a.solution.status, QpStatus::kOptimal);
    QpSolution seed = a.solution;
    seed.x.setZero();

    for (const bool put_back : {false, true}) {
        SCOPED_TRACE(put_back);
        ASSERT_EQ(ask(k, first, &seed).solution.status, QpStatus::kOptimal);
        const KernelQpAnswer repeat = ask(k, first, &seed);
        ASSERT_TRUE(k.keeps_labels());
        k.set_labels_aside();
        ASSERT_EQ(ask(k, other, &seed).solution.status, QpStatus::kOptimal);
        if (put_back) {
            k.put_back_labels();
        }
        const KernelQpAnswer again = ask(k, first, &seed);
        ASSERT_EQ(again.solution.status, QpStatus::kOptimal);
        EXPECT_EQ(again.start, put_back ? StartKind::kWarm : StartKind::kSeeded);
        if (put_back) {
            EXPECT_EQ(again.iterations, repeat.iterations);
            EXPECT_EQ(again.factorizations, repeat.factorizations);
        }
        EXPECT_EQ(again.solution.x, a.solution.x);
    }
}

// What is set aside can be the state without labels, and after a change of the shape the old ones
// have no meaning.
TEST_F(KernelCorrections, LabelsOfAnotherShapeAreNotPutBack) {
    KernelQpAdapter k{QpOptions{}};
    const QpProblem first = in_a_corner(-1.0, 5.0);
    k.set_labels_aside();
    const QpSolution seed = ask(k, first, nullptr).solution;
    ASSERT_TRUE(k.keeps_labels());
    k.put_back_labels();
    EXPECT_FALSE(k.keeps_labels());

    ASSERT_EQ(ask(k, first, nullptr).solution.status, QpStatus::kOptimal);
    k.set_labels_aside();
    k.put_back_labels();
    EXPECT_TRUE(k.keeps_labels());
    // What was put back is no longer aside.
    k.put_back_labels();
    EXPECT_FALSE(k.keeps_labels());

    ASSERT_EQ(ask(k, first, nullptr).solution.status, QpStatus::kOptimal);

    k.set_labels_aside();
    QpProblem wider = first;
    wider.Ai = SpMatRM(0, 2);
    wider.bi = Vec(0);
    ASSERT_EQ(ask(k, wider, nullptr).solution.status, QpStatus::kOptimal);
    k.put_back_labels();
    EXPECT_FALSE(k.keeps_labels());
    EXPECT_EQ(ask(k, first, &seed).start, StartKind::kSeeded);
}

// ---------------------------------------------------------------- the driver

struct Solved : SqpResult {
    MainKernelCounts kernel;
    SideKernelCounts corrections;
    InnerFailures inner;
    Index walks() const {
        return std::accumulate(inner.walks.begin(), inner.walks.end(), Index{0});
    }
    Index walks(InnerPlace p) const { return inner.walks[static_cast<std::size_t>(p)]; }
};

SqpOptions quiet() {
    SqpOptions o;
    o.common.verbosity = Verbosity::kSilent;
    o.trust_region_initial = 10.0;
    return o;
}

Solved solve(const NlpModel &m, const SqpOptions &o = quiet()) {
    SqpSolver s(o);
    SqpSolverImpl &impl = SqpSolverAccess::impl(s);
    impl.use_active_set_kernel(true);
    Solved r{s.solve(problem_ref(m), m.start_point()), {}, {}, {}};
    r.kernel = impl.kernel_counts();
    r.corrections = impl.correction_kernel_counts();
    r.inner = impl.inner_failures();
    return r;
}

Index refused(const SideKernelCounts &c) {
    return std::accumulate(c.refused.begin(), c.refused.end(), Index{0});
}

TEST_F(KernelCorrections, CorrectionsAreKernelsAndCountInTheWork) {
    const Solved r = solve(CircleProblem());
    ASSERT_EQ(r.status, SolveStatus::kOptimal);
    ASSERT_GE(r.counters.soc_steps, 1) << "no correction";
    EXPECT_EQ(r.corrections.asked, r.counters.soc_steps);
    EXPECT_EQ(r.corrections.asked, r.corrections.optimal + r.corrections.inexact +
                                       r.corrections.infeasible + refused(r.corrections));
    EXPECT_EQ(r.walks(), 0);
    // The work of both counts towards the limits of the solve.
    EXPECT_EQ(r.counters.qp_minor_iters, r.kernel.iterations + r.corrections.iterations);
    EXPECT_GE(r.counters.factorizations, r.kernel.factorizations + r.corrections.factorizations);
}

// The circle problem with an entry beside the diagonal of its Hessian, too small to change a step:
// the entries no longer say that H is convex, so a reading can find its second order unverified.
struct CircleNotByEntries final : CircleProblem {
    SpMatRM eval_hess(const Vec &x, double s, const Vec &le, const Vec &li) const override {
        SpMatRM H = CircleProblem::eval_hess(x, s, le, li);
        H.coeffRef(0, 1) = 1e-30;
        H.makeCompressed();
        return H;
    }
};

// A correction needs a step, not a proof: an answer that only lacks its second order is taken, as
// that of a main subproblem is.
TEST_F(KernelCorrections, WithoutItsSecondOrderIsTakenAsAStepIs) {
    const Solved plain = solve(CircleNotByEntries());
    ASSERT_GE(plain.counters.diagnostics.soc_applied, 1) << "no correction was taken";
    Seam::on_reading = [](bool, TerminalCertificate &c) {
        c.holds = false;
        c.reason = QpCertificateRefusal::kSecondOrderUnverified;
        c.failed = 1u << static_cast<unsigned>(QpCertificateRefusal::kSecondOrderUnverified);
        c.nonconvex = true;
        c.inertia_trusted = false;
        c.curvature = -1.0;
    };
    const Solved r = solve(CircleNotByEntries());
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_EQ(r.x, plain.x);
    EXPECT_EQ(r.counters.soc_steps, plain.counters.soc_steps);
    EXPECT_EQ(r.counters.diagnostics.soc_applied, plain.counters.diagnostics.soc_applied);
    EXPECT_EQ(refused(r.corrections), 0);
    EXPECT_GE(r.counters.diagnostics.qp_inexact_accepted_soc, 1);
    Index unverified = 0;
    for (const auto &record : r.history) {
        if (record.sqp && record.sqp->qp_inexact_reason) {
            ++unverified;
            EXPECT_EQ(record.sqp->qp_inexact_reason, QpInexactReason::kSecondOrderUnverified);
            EXPECT_EQ(record.sqp->qp_second_order, QpSecondOrder::kUnverified);
        }
    }
    EXPECT_GE(unverified, 1);
}

// The circle problem with its objective multiplied by 1000 and its row by 10, which makes the
// row's multiplier large: the reading then calls a row missed by some 1e-7 a gray one, which the
// rule of acceptance judges, and not one that is missed outright. The Hessian has an entry beside
// the diagonal, as in CircleNotByEntries. Keeps the point of the last Jacobian.
struct SteepCircle final : CircleProblem {
    mutable Vec at;
    double f(double a, double b) const override { return 1000.0 * CircleProblem::f(a, b); }
    Vec g(double a, double b) const override { return 1000.0 * CircleProblem::g(a, b); }
    double c(double a, double b) const override { return 10.0 * CircleProblem::c(a, b); }
    Vec row(double a, double b) const override { return 10.0 * CircleProblem::row(a, b); }
    Vec curvature(double a, double b, double s, double l) const override {
        return CircleProblem::curvature(a, b, 1000.0 * s, 10.0 * l);
    }
    SpMatRM eval_hess(const Vec &x, double s, const Vec &le, const Vec &li) const override {
        SpMatRM H = CircleProblem::eval_hess(x, s, le, li);
        H.coeffRef(0, 1) = 1e-30;
        H.makeCompressed();
        return H;
    }
    SpMatRM eval_jac_e(const Vec &x) const override {
        at = x;
        return CircleProblem::eval_jac_e(x);
    }
};

// One answer of the kernel with three things wrong at once: its row is missed, its second order
// is not verified and x'H x < 0. It is a step all the same as long as the miss is within the row
// limit of an accepted answer (docs/qp-subproblems.md), relative to max(1, |b|, |a|_1 |x|_inf):
// not asking the second order does not stop asking the rows.
TEST_F(KernelCorrections, AMissedRowIsJudgedAlsoWhereTheSecondOrderIsNot) {
    const SqpOptions o = quiet();
    const double limit = std::max(10.0 * o.qp.feasibility_tol, 0.1 * o.common.feasibility_tol);
    int correction = 0;
    {
        const Solved plain = solve(SteepCircle());
        for (std::size_t i = 0; i < plain.history.size() && correction == 0; ++i) {
            const auto &row = plain.history[i];
            correction = row.sqp && row.soc.value_or(false) ? static_cast<int>(i) + 1 : 0;
        }
    }
    ASSERT_GT(correction, 1) << "no correction was taken";

    for (const bool main : {true, false}) {
        for (const double times : {0.25, 4.0}) {
            SCOPED_TRACE(::testing::Message() << "main " << main << " times " << times);
            const SteepCircle model;
            int call = 0;
            bool here = false;
            Index read = 0;
            Seam::on_result = [&](int solve_of_call, KernelResult &r) {
                call += solve_of_call == 1 ? 1 : 0;
                here = solve_of_call == 1 && call == (main ? 1 : correction);
                if (!here) {
                    return;
                }
                const Vec a = model.row(model.at(0), model.at(1));
                Eigen::Map<Vec> x(r.x.data(), a.size());
                const double scale = std::max(
                    {1.0, std::abs(a.dot(x)), a.lpNorm<1>() * x.lpNorm<Eigen::Infinity>()});
                x += times * limit * scale / a.squaredNorm() * a;
                r.status = KernelStatus::kInexact;
                r.reason = KernelReason::kRowFeasibility;
            };
            Seam::on_reading = [&](bool, TerminalCertificate &c) {
                if (!here) {
                    return;
                }
                ++read;
                // the miss is what was meant, and it is not one that is refused outright
                EXPECT_NEAR(c.row, times * limit, 0.05 * times * limit);
                EXPECT_FALSE(c.fails(QpCertificateRefusal::kRowStructural));
                c.holds = false;
                c.failed |=
                    1u << static_cast<unsigned>(QpCertificateRefusal::kSecondOrderUnverified);
                c.nonconvex = true;
                c.inertia_trusted = false;
                c.curvature = -1.0;
            };
            const Solved r = solve(model);
            const Index taken = times < 1.0 ? 1 : 0;
            EXPECT_EQ(read, 1);
            const Index refused_here =
                main ? r.kernel.refused_inexact
                     : r.corrections
                           .refused[static_cast<std::size_t>(KernelQpRefusal::kInexactRefused)];
            EXPECT_EQ(refused_here, 1 - taken);
            const auto &d = r.counters.diagnostics;
            EXPECT_EQ(main ? d.qp_inexact_accepted_main : d.qp_inexact_accepted_soc, taken);
            EXPECT_EQ(d.qp_inexact_accepted_row_feasibility, taken);
        }
    }
}

// Which call of the kernel is the first correction, counting from 1: that after the first rejected
// step, if it is taken. 0 where none is.
int first_taken_correction() {
    const Solved plain = solve(CircleProblem());
    for (std::size_t i = 0; i < plain.history.size(); ++i) {
        const auto &row = plain.history[i];
        if (row.sqp && row.soc.value_or(false)) {
            return static_cast<int>(i) + 1; // record i is what the attempt of major i led to
        }
    }
    return 0;
}

// Every correction starts from the labels of the rejected step, and what follows a correction that
// was taken starts from its labels: only the first subproblem of the solve has none.
TEST_F(KernelCorrections, StartWarmAndAreStartedFrom) {
    const Solved r = solve(CircleProblem());
    ASSERT_GE(r.counters.diagnostics.soc_applied, 1) << "no correction was taken";
    ASSERT_EQ(r.kernel.optimal + r.kernel.inexact, r.kernel.asked);
    EXPECT_EQ(r.corrections.warm, r.corrections.asked);
    EXPECT_EQ(r.kernel.warm, r.kernel.asked - 1);
}

// The correction starts from the point where the rejected step of its subproblem ended.
TEST_F(KernelCorrections, StartsFromTheEndOfTheStepItCorrects) {
    const int first = first_taken_correction();
    ASSERT_GT(first, 0) << "no correction was taken";
    int call = 0;
    std::vector<double> ended;
    bool checked = false;
    Seam::on_start = [&](const KernelStart &s) {
        ++call;
        if (call != first) {
            return;
        }
        checked = true;
        ASSERT_EQ(s.x.size(), ended.size());
        for (std::size_t i = 0; i < s.x.size(); ++i) {
            EXPECT_EQ(s.x[i], ended[i]);
        }
    };
    Seam::on_result = [&](int, KernelResult &r) {
        if (call == first - 1) {
            ended = r.x;
        }
    };
    const Solved r = solve(CircleProblem());
    ASSERT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_TRUE(checked);
    EXPECT_FALSE(ended.empty());
}

// Changes the side of the first basic label, which says nothing. Returns how many it changed.
std::size_t mark_a_basic_label(KernelResult &r) {
    for (std::size_t k = 0; k < r.labels.state.size(); ++k) {
        if (r.labels.state[k] == LabelState::kBasic) {
            r.labels.side[k] = r.labels.side[k] == NonbasicSide::kLower ? NonbasicSide::kUpper
                                                                        : NonbasicSide::kLower;
            return 1;
        }
    }
    return 0;
}

// The answers of the rejected step and of its correction can have one activity, and then a start is
// warm from either. So the labels of the correction are marked -- the side of a basic label, which
// says nothing -- and the next call is to start with the mark.
TEST_F(KernelCorrections, ThatIsTakenGivesTheNextSubproblemItsLabels) {
    const int first = first_taken_correction();
    ASSERT_GT(first, 0) << "no correction was taken";
    int call = 0;
    std::size_t marked = 0;
    std::vector<NonbasicSide> expected;
    std::vector<NonbasicSide> next;
    StartKind next_kind = StartKind::kCold;
    Seam::on_start = [&](const KernelStart &start) {
        if (++call == first + 1) {
            next = start.labels.side;
            next_kind = start.kind;
        }
    };
    Seam::on_result = [&](int solve, KernelResult &r) {
        if (solve != 1 || call != first) {
            return;
        }
        marked = mark_a_basic_label(r);
        expected = r.labels.side;
    };
    const Solved r = solve(CircleProblem());
    ASSERT_EQ(r.status, SolveStatus::kOptimal);
    ASSERT_EQ(marked, 1u) << "the correction has no basic label";
    EXPECT_EQ(next_kind, StartKind::kWarm);
    EXPECT_EQ(next, expected);
}

// What the kernel says of a way down is of the subproblem at x, here that of the rejected step.
// Where the correction is taken, x moves by another step. No message of a solve shows the two words
// that are left: an end after a step of the kernel is checked and has its own. So they are read as
// the next subproblem starts.
TEST_F(KernelCorrections, ThatIsTakenForgetsTheWayDownOfTheRejectedStep) {
    using Search = hven::detail::kernel::DescentSearch;
    const int first = first_taken_correction();
    ASSERT_GT(first, 1) << "no correction was taken";
    for (const Search word : {Search::kSeenNotMade, Search::kBlockedAtZero}) {
        SCOPED_TRACE(static_cast<int>(word));
        SqpSolver s(quiet());
        SqpSolverImpl &impl = SqpSolverAccess::impl(s);
        impl.use_active_set_kernel(true);
        const auto said = [&impl] {
            return impl.kernel_counts().descent_left || impl.kernel_counts().descent_blocked;
        };
        int result = 0;
        int start = 0;
        bool of_the_rejected_step = false;
        bool after_the_correction = true;
        Seam::on_result = [&](int solve, KernelResult &r) {
            result += solve == 1 ? 1 : 0;
            if (result == first - 1 && r.finished) {
                r.finished->search = word;
            }
        };
        Seam::on_start = [&](const KernelStart &) {
            ++start;
            if (start == first) {
                of_the_rejected_step = said();
            } else if (start == first + 1) {
                after_the_correction = said();
            }
        };
        const CircleProblem model;
        ASSERT_EQ(s.solve(problem_ref(model), model.start_point()).status, SolveStatus::kOptimal);
        ASSERT_TRUE(of_the_rejected_step);
        EXPECT_FALSE(after_the_correction);
    }
}

// The circle problem, with the objective raised at the next point where it is read after `raise`
// is set, and with its row multiplied by `factor`.
struct RaisedCircle final : CircleProblem {
    mutable bool raise = false;
    double factor = 1.0;
    double f(double a, double b) const override {
        return CircleProblem::f(a, b) + (std::exchange(raise, false) ? 1e3 : 0.0);
    }
    double c(double a, double b) const override { return factor * CircleProblem::c(a, b); }
    Vec row(double a, double b) const override { return factor * CircleProblem::row(a, b); }
    Vec curvature(double a, double b, double s, double l) const override {
        return CircleProblem::curvature(a, b, s, factor * l);
    }
};

// A correction with an answer, whose step is rejected as well. The next subproblem, at the same x
// with a smaller radius, starts from the labels of the rejected step: the correction's are marked.
TEST_F(KernelCorrections, ThatIsRejectedLeavesTheLabelsOfTheRejectedStep) {
    const int first = first_taken_correction();
    ASSERT_GT(first, 1) << "no correction was taken";
    const RaisedCircle model;
    int result = 0;
    int start = 0;
    std::size_t marked = 0;
    std::vector<NonbasicSide> of_the_step;
    std::vector<NonbasicSide> of_the_correction;
    std::vector<NonbasicSide> next;
    StartKind next_kind = StartKind::kCold;
    Seam::on_start = [&](const KernelStart &s) {
        if (++start == first + 1) {
            next = s.labels.side;
            next_kind = s.kind;
        }
    };
    Seam::on_result = [&](int solve, KernelResult &r) {
        if (solve != 1) {
            return;
        }
        ++result;
        if (result == first - 1) {
            of_the_step = r.labels.side;
        } else if (result == first) {
            marked = mark_a_basic_label(r);
            of_the_correction = r.labels.side;
            model.raise = true;
        }
    };
    const Solved r = solve(model);
    ASSERT_EQ(r.status, SolveStatus::kOptimal);
    ASSERT_GE(r.counters.diagnostics.soc_rejected, 1) << "the correction was not rejected";
    ASSERT_EQ(refused(r.corrections), 0);
    ASSERT_EQ(marked, 1u) << "the correction has no basic label";
    ASSERT_NE(of_the_correction, of_the_step);
    EXPECT_EQ(next_kind, StartKind::kWarm);
    EXPECT_EQ(next, of_the_step);
}

// A correction has the radius of the subproblem whose step it corrects, the smaller of the trust
// region's and the one of the QP options. Here either of them holds the second step and its
// correction: the largest entry of both is the radius.
TEST_F(KernelCorrections, HasTheRadiusOfTheRejectedStep) {
    constexpr double kRadius = 0.05;
    for (const bool of_the_qp_options : {false, true}) {
        SCOPED_TRACE(of_the_qp_options);
        SqpOptions o = quiet();
        o.common.max_iterations = 2;
        if (of_the_qp_options) {
            o.qp.trust_region_radius = kRadius;
        } else {
            o.trust_region_initial = kRadius;
        }
        std::vector<double> largest;
        Seam::on_result = [&](int solve, KernelResult &r) {
            if (solve == 1) {
                double m = 0.0;
                for (const double v : r.x) {
                    m = std::max(m, std::abs(v));
                }
                largest.push_back(m);
            }
        };
        const Solved r = solve(CircleProblem(), o);
        ASSERT_EQ(r.counters.soc_steps, 1);
        ASSERT_EQ(r.corrections.asked, 1);
        ASSERT_EQ(largest.size(), 3u); // two steps and the correction of the second
        EXPECT_DOUBLE_EQ(largest[1], kRadius);
        EXPECT_DOUBLE_EQ(largest[2], kRadius);
    }
}

// The rows of a correction are held to the row limit of its QP, in the caller's units: on a solve
// that scales the row down it is the limit of the subproblem whose step is corrected, at the same
// radius, and without row scaling it is the kernel's own tolerance.
//
// The limit is read as the tolerance of the kernel's test of its end point. That is the limit
// times the largest of 1, the row's side and the row's 1-norm times the largest |x_j|; with this
// radius the last two are below 1 (the row's 1-norm is at most about 110). The product is rounded
// down, so it can be read a unit in the last place low.
TEST_F(KernelCorrections, HoldsItsRowsToTheRowLimitOfTheRejectedStep) {
    constexpr double kRadius = 0.004;
    for (const bool scaled : {false, true}) {
        for (const bool of_the_qp_options : {false, true}) {
            SCOPED_TRACE(::testing::Message() << scaled << of_the_qp_options);
            SqpOptions o = quiet();
            o.common.max_iterations = 1;
            o.row_scaling = scaled;
            if (of_the_qp_options) {
                o.qp.trust_region_radius = kRadius;
            } else {
                o.trust_region_initial = kRadius;
            }
            // So large a factor that the limit of the scaled row is its rounding, which grows
            // with the radius: a limit of another radius is another number.
            RaisedCircle model;
            model.factor = scaled ? 1e10 : 1.0;
            std::vector<double> limits;
            std::vector<double> largest;
            Seam::on_result = [&](int solve, KernelResult &r) {
                if (solve != 1) {
                    return;
                }
                model.raise = limits.empty(); // the first step is rejected
                limits.push_back(r.end_tolerance);
                double m = 0.0;
                for (const double v : r.x) {
                    m = std::max(m, std::abs(v));
                }
                largest.push_back(m);
            };
            const Solved r = solve(model, o);
            ASSERT_EQ(r.scaling.active, scaled);
            ASSERT_EQ(r.corrections.asked, 1);
            ASSERT_EQ(refused(r.corrections), 0);
            ASSERT_EQ(limits.size(), 2u); // the step and its correction
            EXPECT_DOUBLE_EQ(largest[0], kRadius);
            EXPECT_DOUBLE_EQ(largest[1], kRadius);
            if (scaled) {
                EXPECT_LT(limits[0], o.qp.feasibility_tol);
                EXPECT_EQ(limits[1], limits[0]);
            } else {
                EXPECT_DOUBLE_EQ(limits[0], o.qp.feasibility_tol);
                EXPECT_DOUBLE_EQ(limits[1], o.qp.feasibility_tol);
            }
        }
    }
}

// A correction without an answer is a failed one: it is not taken, no walk is asked in its place,
// and the next subproblem starts from the labels that the rejected step had. The refusal is one
// after which the adapter forgets its own.
TEST_F(KernelCorrections, WithoutAnAnswerLeavesTheLabelsOfTheRejectedStep) {
    const int first = first_taken_correction();
    ASSERT_GT(first, 0) << "no correction was taken";
    int call = 0;
    Seam::on_result = [&](int solve, KernelResult &r) {
        call += solve == 1 ? 1 : 0;
        if (call == first) {
            r.status = KernelStatus::kNumericalError;
            r.reason = KernelReason::kFeasibilityUncertified;
        }
    };
    const Solved r = solve(CircleProblem());
    ASSERT_EQ(r.status, SolveStatus::kOptimal);
    ASSERT_EQ(refused(r.corrections), 1) << "the refused call was not a correction";
    EXPECT_EQ(r.counters.diagnostics.soc_qp_infeasible, 1);
    EXPECT_EQ(r.counters.diagnostics.soc_qp_iteration_limits, 0);
    EXPECT_EQ(r.walks(), 0);
    EXPECT_EQ(r.kernel.warm, r.kernel.asked - 1);
}

// The public counter of corrections that ended at their iteration limit counts the kernel's as it
// counts the walk's, whichever of its two limits it was. The correction is a failed one all the
// same.
TEST_F(KernelCorrections, ThatEndAtTheIterationLimitAreCountedAsSuch) {
    const int first = first_taken_correction();
    ASSERT_GT(first, 0) << "no correction was taken";
    for (const KernelReason why : {KernelReason::kIterationCap, KernelReason::kPhase1Budget}) {
        SCOPED_TRACE(static_cast<int>(why));
        int call = 0;
        Seam::on_result = [&](int solve, KernelResult &r) {
            call += solve == 1 ? 1 : 0;
            if (call == first) {
                r.status = KernelStatus::kIterationLimit;
                r.reason = why;
            }
        };
        const Solved r = solve(CircleProblem());
        ASSERT_EQ(r.status, SolveStatus::kOptimal);
        ASSERT_EQ(r.corrections.refused[static_cast<std::size_t>(KernelQpRefusal::kIterationLimit)],
                  1);
        EXPECT_EQ(r.counters.diagnostics.soc_qp_iteration_limits, 1);
        EXPECT_EQ(r.counters.diagnostics.soc_qp_infeasible, 1);
        EXPECT_EQ(r.counters.diagnostics.qp_maxiter_exits, 0);
        EXPECT_EQ(r.walks(), 0);
    }
}

} // namespace
