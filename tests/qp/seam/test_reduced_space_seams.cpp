// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The judgement of a last point with superbasic labels, where a solve that it needs surprises the
// basis layer, and where the loop had to stop before it was done. Scripted through
// OptimalityPhaseSeam and, for the solves, BasisFactorSeam: the layer reacts as it always does.

#include <algorithm>
#include <atomic>
#include <cfenv>
#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/basis_factor_seam.h>
#include <hven/detail/qp/kernel/optimality_phase.h>
#include <hven/detail/qp/kernel/optimality_phase_seam.h>
#include <hven/detail/qp/kernel/reduced_reuse_seam.h>
#include <hven/detail/qp/kernel/reduced_unit_seam.h>

#include "qp/support/kernel_test_support.h"

namespace {

using namespace hven::detail::kernel;
using hven::detail::basis::BasisReason;
using hven::detail::basis::LayerEvent;
using hven::detail::basis::LayerOutcome;
using hven::kernel_test::kInf;
using hven::kernel_test::Qp;
using Phase = hven::detail::testing::OptimalityPhaseSeam;
using Lu = hven::detail::testing::BasisFactorSeam;
using Reuse = hven::detail::testing::ReducedReuseSeam;
using Unit = hven::detail::testing::ReducedUnitSeam;
using Report = hven::detail::cert::SecondOrder;
using S = LabelState;
namespace hc = hven::detail::cert;
using Point = std::vector<double>;
using Index = hc::Index;

constexpr Qp::Sides kFree{-kInf, kInf};

class ReducedSpaceSeams : public ::testing::Test {
  protected:
    void SetUp() override { reset(); }
    void TearDown() override { reset(); }
    static void reset() {
        Phase::reset();
        Lu::reset();
        Reuse::reset();
    }
    // H dense, by rows.
    KernelResult solve(const Qp &q, const std::vector<Point> &h) {
        std::vector<hc::Index> outer{0};
        std::vector<hc::Index> inner;
        Point values;
        for (const Point &r : h) {
            for (std::size_t k = 0; k < r.size(); ++k) {
                if (r[k] != 0.0) {
                    inner.push_back(static_cast<hc::Index>(k));
                    values.push_back(r[k]);
                }
            }
            outer.push_back(static_cast<hc::Index>(values.size()));
        }
        KernelInput in = q.input();
        in.hessian = {static_cast<hc::Index>(h.size()), outer.data(), inner.data(), values.data()};
        in.convex_declared = declared;
        return minimize(in, start, options);
    }
    static void expect_end(const KernelResult &r, KernelStatus status, KernelReason reason,
                           Report report) {
        EXPECT_EQ(r.status, status);
        EXPECT_EQ(r.reason, reason) << to_string(r.reason);
        ASSERT_TRUE(r.finished.has_value());
        EXPECT_EQ(r.finished->report, report);
    }
    static void expect_the_same(const KernelResult &r, const KernelResult &as) {
        EXPECT_EQ(r.x, as.x);
        EXPECT_EQ(r.row_multipliers, as.row_multipliers);
        EXPECT_EQ(r.bound_multipliers, as.bound_multipliers);
        EXPECT_EQ(r.labels.state, as.labels.state);
        EXPECT_EQ(r.labels.side, as.labels.side);
    }
    enum class Fault {
        kDependent, // a rank reading then calls the basic column dependent: a repair
        kNotFinite, // and a rank reading finds nothing
        kWrong      // finite, but no solution
    };
    // `basic`: a structural basic label.
    static void spoil_one(Fault fault, Index basic, std::span<double> out) {
        if (fault == Fault::kWrong) {
            out[0] += 1e-3;
        } else {
            out[0] = std::numeric_limits<double>::quiet_NaN();
        }
        if (fault == Fault::kDependent) {
            Lu::on_factorize =
                [basic,
                 done = false](const Lu::Request &q) mutable -> std::optional<Lu::FactorAnswer> {
                if (q.object != Lu::Object::kRank || done) {
                    return std::nullopt;
                }
                done = true;
                return Lu::FactorAnswer{Lu::Status::kSingular, {{basic, 0}}};
            };
        }
    }
    KernelStart start;
    KernelOptions options;
    bool declared = false;
};

// ---- the solves of the judgement ---------------------------------------------------------------

// min x0^2 / 2 + x0 x1 / 2 + x1^2 / 2 with x0 + x1 = 2: (1, 1), one superbasic label. The judgement
// solves three times: once for the diagonal entry of the label and twice for its column, if that
// takes nothing over from the loop. The answers of these solves are what is altered here.
class JudgedSolves : public ReducedSpaceSeams {
  protected:
    void SetUp() override { reset(); }
    static void reset() {
        ReducedSpaceSeams::reset();
        Reuse::off = true;
    }
    enum Which { kDiagonal, kColumn, kSecondSolution };
    // The answer of one solve in the first `judgements` judgements, `times` times in a row. One
    // wrong solution is still repaired by its refinement, two are not.
    static void spoil(Which which, Fault fault, int judgements = 1, int times = 1) {
        Phase::on_caps = [=, judged = 0](hc::TerminalCaps &) mutable {
            if (++judged > judgements) {
                Lu::reset();
                return;
            }
            // x0 enters the basis as long as it may, which is twice after a repair at the most.
            const Index basic = judged <= 2 ? 0 : 1;
            Lu::on_solve = [=, k = 0](Lu::Solve, std::span<double> out) mutable {
                if (k >= which && k < which + times) {
                    spoil_one(fault, basic, out);
                }
                ++k;
            };
        };
    }
    Qp q{{{1.0, 1.0}}, {{2.0, 2.0}}, {kFree, kFree}};
    std::vector<Point> h{{1.0, 0.5}, {0.5, 1.0}};
};

TEST_F(JudgedSolves, WithoutASurprise) {
    std::vector<Lu::Solve> solves;
    Phase::on_caps = [&](hc::TerminalCaps &) {
        Lu::on_solve = [&](Lu::Solve kind, std::span<double>) { solves.push_back(kind); };
    };
    const KernelResult r = solve(q, h);
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kIndicated);
    EXPECT_NEAR(r.x[0], 1.0, 1e-13);
    EXPECT_NEAR(r.x[1], 1.0, 1e-13);
    EXPECT_EQ(r.counters.exit_answer_discarded, 0);
    EXPECT_EQ(r.reduced.judged_runs, 1);
    EXPECT_EQ(r.reduced.judged_columns, 2);
    EXPECT_EQ(solves, (std::vector<Lu::Solve>{Lu::Solve::kForward, Lu::Solve::kForward,
                                              Lu::Solve::kTranspose}));
    // With what the loop has kept nothing is left to solve, and the end is the same.
    Lu::on_solve = nullptr;
    solves.clear();
    Reuse::off = false;
    const KernelResult kept = solve(q, h);
    expect_end(kept, KernelStatus::kOptimal, KernelReason::kNone, Report::kIndicated);
    EXPECT_EQ(kept.x, r.x);
    EXPECT_EQ(kept.reduced.judged_columns, 2);
    EXPECT_TRUE(solves.empty());
}

TEST_F(JudgedSolves, ARepairDiscardsTheAnswer) {
    const KernelResult plain = solve(q, h);
    for (const Which which : {kDiagonal, kColumn, kSecondSolution}) {
        SCOPED_TRACE(which);
        reset();
        spoil(which, Fault::kDependent);
        KernelResult r = solve(q, h);
        expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kIndicated);
        EXPECT_NEAR(r.x[0], 1.0, 1e-9);
        EXPECT_NEAR(r.x[1], 1.0, 1e-9);
        EXPECT_EQ(r.counters.exit_answer_discarded, 1);
        EXPECT_EQ(r.optimality.repaired_columns, 1);
        EXPECT_GT(r.iterations, plain.iterations);
        // The same with no iteration left after the discarded answer.
        reset();
        spoil(which, Fault::kDependent);
        options.max_iterations = plain.iterations;
        r = solve(q, h);
        options.max_iterations = 0;
        EXPECT_EQ(r.status, KernelStatus::kIterationLimit);
        EXPECT_EQ(r.counters.exit_answer_discarded, 1);
        EXPECT_EQ(r.x, plain.x);
        EXPECT_FALSE(r.finished.has_value());
        EXPECT_NE(r.multiplier_state, MultiplierState::kTested);
        EXPECT_EQ(r.superbasics, 2);
    }
}

// The mode is lost at the event of the repair: the tests of the point were of other labels.
TEST_F(JudgedSolves, NothingIsLeftOfTheTestsWhenTheModeIsLost) {
    spoil(kColumn, Fault::kDependent);
    int repairs = 0;
    options.trace = [&](const TraceEvent &e) {
        if (e.kind == TraceKind::kRepair) {
            ++repairs;
            std::fesetround(FE_UPWARD);
        }
    };
    const KernelResult r = solve(q, h);
    std::fesetround(FE_TONEAREST);
    ASSERT_GE(repairs, 1);
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kFpEnvironmentUnsupported) << to_string(r.reason);
    EXPECT_FALSE(r.finished.has_value());
}

// Room for one label, and a second one is held. It is factorized with the first, and there is no
// room for that: nothing is said of the second order. The search has no room either.
TEST_F(ReducedSpaceSeams, AHeldLabelNeedsRoomInTheFactorizationToo) {
    const Qp two{{}, {}, {kFree, kFree}};
    const std::vector<Point> h{{1.0, 0.5}, {0.5, 0.75}};
    options.superbasic_limit = 1;
    KernelResult r = solve(two, h);
    expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified,
               Report::kUnverified);
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kTemporary}));
    EXPECT_EQ(r.finished->weakly_held, std::vector<Index>{1});
    EXPECT_EQ(r.finished->evidence.joint_labels, -1);
    EXPECT_EQ(r.reduced.judged_runs, 0);
    options.superbasic_limit = 2;
    r = solve(two, h);
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kIndicated);
    EXPECT_EQ(r.finished->evidence.joint_labels, 2);
}

// The same where the loop had stopped before it was done: the stop is void with its answer.
TEST_F(JudgedSolves, ARepairDiscardsAStop) {
    spoil(kColumn, Fault::kDependent);
    Phase::stops = [done = false](Index, Index) mutable { return !std::exchange(done, true); };
    const KernelResult r = solve(q, h);
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kIndicated);
    EXPECT_EQ(r.counters.exit_answer_discarded, 1);
    EXPECT_EQ(r.reduced.stops_no_bound, 0);
    EXPECT_EQ(r.reduced.stops_after_test, 0);
}

// A repair leaves two superbasic labels where one is allowed.
TEST_F(JudgedSolves, ARepairCanLeaveTooManyLabels) {
    options.superbasic_limit = 1;
    const KernelResult plain = solve(q, h);
    expect_end(plain, KernelStatus::kOptimal, KernelReason::kNone, Report::kIndicated);
    for (const Which which : {kDiagonal, kColumn, kSecondSolution}) {
        SCOPED_TRACE(which);
        reset();
        spoil(which, Fault::kDependent);
        const KernelResult r = solve(q, h);
        EXPECT_EQ(r.status, KernelStatus::kSizeLimit);
        EXPECT_EQ(r.reason, KernelReason::kBasis) << to_string(r.reason);
        EXPECT_EQ(r.basis_reason, BasisReason::kRepairNsCap);
        EXPECT_EQ(r.x, plain.x);
        EXPECT_FALSE(r.finished.has_value());
        EXPECT_EQ(r.row_multipliers, Point{0.0});
        EXPECT_EQ(r.bound_multipliers, (Point{0.0, 0.0}));
    }
}

// The same at a stop. The factor has gone with the repair, and the end is not counted as one that
// followed a tested label.
TEST_F(JudgedSolves, AStopThatEndsAtARepairHasNoFactorToSpeakOf) {
    options.superbasic_limit = 1;
    spoil(kColumn, Fault::kDependent);
    Phase::stops = [done = false](Index, Index) mutable { return !std::exchange(done, true); };
    const KernelResult r = solve(q, h);
    EXPECT_EQ(r.status, KernelStatus::kSizeLimit);
    EXPECT_EQ(r.basis_reason, BasisReason::kRepairNsCap);
    EXPECT_EQ(r.reduced.start_taken, 1);
    EXPECT_EQ(r.reduced.stops_after_test, 0);
}

// No label is taken out of the basis more than twice. With a repair at every judgement x0 is, and
// then x1, and after that no column may take the place of the slack.
TEST_F(JudgedSolves, ARepairAtEveryJudgementComesToAnEnd) {
    options.max_iterations = 1000;
    for (const Which which : {kDiagonal, kColumn, kSecondSolution}) {
        SCOPED_TRACE(which);
        reset();
        spoil(which, Fault::kDependent, 1000);
        const KernelResult r = solve(q, h);
        EXPECT_LT(r.iterations, 100);
        EXPECT_EQ(r.status, KernelStatus::kNumericalError);
        EXPECT_EQ(r.reason, KernelReason::kBasis) << to_string(r.reason);
        EXPECT_EQ(r.basis_reason, BasisReason::kRepairBarred);
        EXPECT_EQ(r.counters.exit_answer_discarded, 4);
        EXPECT_EQ(r.optimality.repaired_columns, 4);
    }
}

// A solve that fails with every factorization that the layer tries costs the statement only.
TEST_F(JudgedSolves, AStatusCostsTheStatementOnly) {
    const KernelResult plain = solve(q, h);
    for (const Which which : {kDiagonal, kColumn, kSecondSolution}) {
        for (const auto &[fault, reason] :
             {std::pair{Fault::kNotFinite, BasisReason::kNonfiniteSolve},
              std::pair{Fault::kWrong, BasisReason::kSolveResidual}}) {
            SCOPED_TRACE(testing::Message() << which << " " << static_cast<int>(fault));
            reset();
            spoil(which, fault, 1, 1000);
            const KernelResult r = solve(q, h);
            expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified,
                       Report::kUnverified);
            EXPECT_EQ(r.basis_reason, reason);
            EXPECT_TRUE(r.finished->caps.passed());
            expect_the_same(r, plain);
            EXPECT_EQ(r.counters.exit_answer_discarded, 0);
            EXPECT_EQ(r.reduced.judged_columns, which == kDiagonal ? 1 : 2);
            EXPECT_EQ(r.finished->evidence.joint_labels, -1);
        }
    }
}

// Where no factorization is left the search has nothing to solve with. The bound of x2 is weakly
// held and x2^2 falls, so that it would ask.
TEST_F(JudgedSolves, WithoutFactorsNoWayDownIsLookedFor) {
    const Qp three{{{1.0, 1.0, 0.0}}, {{2.0, 2.0}}, {kFree, kFree, {0.0, 1.0}}};
    const std::vector<Point> down{{1.0, 0.5, 0.0}, {0.5, 1.0, 0.0}, {0.0, 0.0, -1.0}};
    EXPECT_NEAR(solve(three, down).x[2], 1.0, 1e-13);
    spoil(kDiagonal, Fault::kWrong, 1, 1000);
    Phase::on_caps = [spoils = Phase::on_caps](hc::TerminalCaps &c) mutable {
        spoils(c);
        Lu::on_factorize = [](const Lu::Request &) {
            return std::optional<Lu::FactorAnswer>({Lu::Status::kNonFinite, {}});
        };
    };
    const KernelResult r = solve(three, down);
    expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified,
               Report::kUnverified);
    EXPECT_EQ(r.finished->weakly_held, std::vector<Index>{2});
    EXPECT_EQ(r.search.searches, 0);
    EXPECT_EQ(r.x[2], 0.0);
}

// A status that no answer survives.
TEST_F(JudgedSolves, ADefectOfTheFactorsEndsTheSolve) {
    spoil(kColumn, Fault::kWrong, 1, 1000);
    Phase::on_caps = [spoils = Phase::on_caps](hc::TerminalCaps &c) mutable {
        spoils(c);
        Lu::on_factorize = [](const Lu::Request &) {
            return std::optional<Lu::FactorAnswer>({Lu::Status::kOutOfStorage, {}});
        };
    };
    const KernelResult r = solve(q, h);
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kBasis) << to_string(r.reason);
    EXPECT_EQ(r.basis_reason, BasisReason::kLuOutOfStorage);
    EXPECT_FALSE(r.finished.has_value());
}

// Another factorization of the same basis changes nothing.
TEST_F(JudgedSolves, FreshFactorsOfTheSameBasisChangeNothing) {
    int made = 0;
    const auto count = [&](const Lu::Request &) -> std::optional<Lu::FactorAnswer> {
        ++made;
        return std::nullopt;
    };
    Lu::on_factorize = count;
    const KernelResult plain = solve(q, h);
    const int before = made;
    for (const Which which : {kDiagonal, kColumn, kSecondSolution}) {
        SCOPED_TRACE(which);
        reset();
        spoil(which, Fault::kWrong, 1, 2);
        Lu::on_factorize = count;
        made = 0;
        const KernelResult r = solve(q, h);
        EXPECT_EQ(made, before + 1);
        expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kIndicated);
        expect_the_same(r, plain);
        EXPECT_EQ(r.counters.exit_answer_discarded, 0);
        EXPECT_EQ(r.reduced.judged_columns, 2);
    }
}

// Where the answer is known without them nothing is solved.
TEST_F(JudgedSolves, NothingIsSolvedThatCannotChangeTheStatement) {
    KernelResult r = solve(q, {{1.0, 0.0}, {0.0, 1.0}});
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex);
    EXPECT_EQ(r.reduced.judged_runs, 0);
    declared = true;
    r = solve(q, h);
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kDeclared);
    EXPECT_EQ(r.reduced.judged_runs, 0);
}

// Whether doubles are rounded to nearest. On x86-64 that is the rounding of MXCSR, which the
// library restores; std::fegetround() may read the x87 control word instead, which it leaves alone.
bool doubles_round_to_nearest() {
    const volatile double one = 1.0, tiny = 0x1p-60;
    const volatile double above = one + tiny, below = one - tiny, negative = -one - tiny;
    return above == one && below == one && negative == -one;
}

// The floating-point environment of the thread, both control words on x86-64, put back at the end.
struct KeptEnvironment {
    std::fenv_t kept;
    KeptEnvironment() { std::fegetenv(&kept); }
    ~KeptEnvironment() { std::fesetenv(&kept); }
};

// The certificate reads the basis and runs over the label once more, with a layer of its own.
// Whatever happens to it there, the answer is that of a solve without it.
TEST_F(JudgedSolves, NothingOfTheCertificateIsLeftButItsWord) {
    const KeptEnvironment environment;
    const KernelResult plain = solve(q, h);
    options.certify_second_order = true;
    KernelResult r = solve(q, h);
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kCertified);
    expect_the_same(r, plain);
    enum class What { kOtherBasis, kRefuted, kDependent, kStatus, kDefect, kThrows, kMode };
    for (const What what : {What::kOtherBasis, What::kRefuted, What::kDependent, What::kStatus,
                            What::kDefect, What::kThrows, What::kMode}) {
        SCOPED_TRACE(static_cast<int>(what));
        reset();
        int readings = 0;
        Phase::on_reading = [&](LayerOutcome &o) {
            ++readings;
            if (what == What::kStatus || what == What::kDefect) {
                o.event = LayerEvent::kStatus;
                o.reason = what == What::kStatus ? BasisReason::kLuLadderExhausted
                                                 : BasisReason::kLuInternalError;
            } else if (what == What::kThrows) {
                throw std::runtime_error("in the certificate");
            } else if (what == What::kMode) {
                std::fesetround(FE_UPWARD);
            }
        };
        Phase::on_caps = [&](hc::TerminalCaps &) {
            if (what == What::kOtherBasis) { // it begins with a repair, before the basis is read
                Lu::on_factorize = [done = false](const Lu::Request &) mutable {
                    return std::exchange(done, true)
                               ? std::nullopt
                               : std::optional<Lu::FactorAnswer>({Lu::Status::kSingular, {{0, 0}}});
                };
            }
            Lu::refutes = [=, done = false]() mutable {
                return what == What::kRefuted && !std::exchange(done, true);
            };
            Lu::on_solve = [&readings, what](Lu::Solve kind, std::span<double> out) {
                if (what == What::kDependent && kind == Lu::Solve::kForward && readings > 0) {
                    spoil_one(Fault::kDependent, 0, out);
                }
            };
        };
        options.certify_second_order = false;
        const KernelResult without = solve(q, h);
        EXPECT_EQ(readings, 0);
        Lu::reset();
        options.certify_second_order = true;
        r = solve(q, h);
        EXPECT_EQ(readings, what == What::kOtherBasis ? 0 : 1);
        expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kIndicated);
        expect_the_same(r, without);
        EXPECT_EQ(r.basis_reason, BasisReason::kNone);
        EXPECT_EQ(r.iterations, plain.iterations);
        EXPECT_EQ(r.counters.exit_answer_discarded, 0);
        EXPECT_EQ(r.optimality.repaired_columns, 0);
        EXPECT_TRUE(doubles_round_to_nearest());
    }
}

// The certificate is about an answer whose sides all hold. Elsewhere no basis is factorized for it:
// not where a side is weakly held, and not where a first-order test has failed.
TEST_F(JudgedSolves, TheCertificateIsAskedForWhereItCanBeGiven) {
    options.certify_second_order = true;
    int made = 0; // after the tests of the finished point
    const auto after_the_tests = [&](bool fail) {
        made = 0;
        Lu::reset();
        Phase::on_caps = [&made, fail](hc::TerminalCaps &c) {
            Lu::on_factorize = [&made](const Lu::Request &) {
                ++made;
                return std::optional<Lu::FactorAnswer>();
            };
            if (fail) {
                c.outcome = hc::CapsOutcome::kFailed;
                c.failed.add(hc::Cap::kStationarity);
            }
        };
    };
    after_the_tests(false);
    expect_end(solve(q, h), KernelStatus::kOptimal, KernelReason::kNone, Report::kCertified);
    EXPECT_GE(made, 1);
    after_the_tests(true);
    expect_end(solve(q, h), KernelStatus::kInexact, KernelReason::kStationarity,
               Report::kIndicated);
    EXPECT_EQ(made, 0);
    after_the_tests(false);
    const KernelResult r = solve(Qp{{{1.0, 1.0, 0.0}}, {{2.0, 2.0}}, {kFree, kFree, {0.0, 1.0}}},
                                 {{1.0, 0.5, 0.0}, {0.5, 1.0, 0.0}, {0.0, 0.0, 1.0}});
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kIndicated);
    EXPECT_EQ(r.finished->weakly_held, std::vector<Index>{2});
    EXPECT_EQ(made, 0);
}

// The layer counts its superbasic labels itself. A list that misses one of them would prove too
// little, so there is no certificate.
TEST_F(JudgedSolves, AListThatMissesALabelGivesNoCertificate) {
    options.certify_second_order = true;
    bool missing = false;
    int lists = 0;
    Phase::on_free = [&](std::vector<Index> &free) {
        ++lists;
        ASSERT_FALSE(free.empty());
        if (missing) {
            free.pop_back();
        }
    };
    Qp two{{{1.0, 1.0}}, {{-10.0, 10.0}}, {kFree, kFree}};
    two.cost = {1.0, 2.0};
    start.kind = StartKind::kWarm;
    start.x = {0.0, 0.0};
    start.labels.state = {S::kBasic, S::kSuperbasic, S::kSuperbasic};
    start.labels.side.assign(3, NonbasicSide::kLower);
    for (missing = false; lists < 2; missing = true) {
        SCOPED_TRACE(missing);
        const KernelResult r = solve(two, {{2.0, 3.0}, {3.0, 5.0}});
        expect_end(r, KernelStatus::kOptimal, KernelReason::kNone,
                   missing ? Report::kIndicated : Report::kCertified);
        ASSERT_GE(lists, 1);
    }
}

// ---- a loop that stops before it is done -------------------------------------------------------

// min -x2 + x0^2 / 2 + 2^-61 x1^2 + x2^2 / 2, x2 in [0, 1]. The multiplier of x2 is 0 at the end.
class StoppedLoop : public ReducedSpaceSeams {
  protected:
    StoppedLoop() { q.cost = {0.0, 0.0, -1.0}; }
    static std::vector<Point> h(double mixed) {
        return {{1.0, mixed, 0.0}, {mixed, 0x1p-60, 0.0}, {0.0, 0.0, 1.0}};
    }
    // Stops where the plain solve has its answer.
    KernelResult stopped_at_the_end(const Qp &p, const std::vector<Point> &of,
                                    KernelResult &plain) {
        reset();
        plain = solve(p, of);
        Phase::stops = [at = plain.iterations](hc::Index iteration, hc::Index) {
            return iteration >= at;
        };
        const KernelResult r = solve(p, of);
        EXPECT_EQ(r.reduced.stops_no_bound, 1);
        EXPECT_EQ(r.iterations, plain.iterations);
        expect_the_same(r, plain);
        return r;
    }
    Qp q{{}, {}, {kFree, kFree, {0.0, 1.0}}};
};

// The tests of the point and what is known of the objective decide, not the way that led there.
TEST_F(StoppedLoop, AtTheEndTheAnswerIsTheSame) {
    KernelResult plain;
    KernelResult r = stopped_at_the_end(q, h(0.0), plain);
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex);
    EXPECT_EQ(plain.reduced.stops_no_bound, 0);
    r = stopped_at_the_end(q, h(0x1p-31), plain); // 2^-60 is below the error estimated for it
    expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified,
               Report::kUnverified);
    declared = true;
    r = stopped_at_the_end(q, h(0x1p-31), plain);
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kDeclared);
    declared = false;
    const Qp row{{{1.0, 1.0}}, {{2.0, 2.0}}, {kFree, kFree}};
    r = stopped_at_the_end(row, {{1.0, 0.5}, {0.5, 1.0}}, plain);
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kIndicated);
}

TEST_F(StoppedLoop, BeforeTheEndTheTestsRefuse) {
    Phase::stops = [](hc::Index, hc::Index) { return true; };
    const KernelResult r = solve(q, h(0.0));
    expect_end(r, KernelStatus::kInexact, KernelReason::kStationarity, Report::kConvex);
    EXPECT_EQ(r.x, (Point{0.0, 0.0, 0.0}));
    EXPECT_EQ(r.reduced.stops_no_bound, 1);
    EXPECT_EQ(r.reduced.stops_after_test, 1); // x0 was taken, and no bound had been asked for
}

// min x0^2 / 2 - x1^2 / 2 + x2^2 / 4 - x2 with x1 in [-1, 1] and x2 in [0, 1]. x2 goes to its
// bound, and x0 and x1 are at 0. Then x1 is made the released label: it is superbasic, has no place
// in the factor and is no temporary. The matrix over x0 alone is (1).
TEST_F(StoppedLoop, TheReleasedLabelIsJudgedToo) {
    Qp p{{}, {}, {kFree, {-1.0, 1.0}, {0.0, 1.0}}};
    p.cost = {0.0, 0.0, -1.0};
    int asked = 0;
    Phase::carries = [&] { return ++asked == 2 ? hc::Index{1} : hc::Index{-1}; };
    Phase::stops = [](hc::Index, hc::Index carried) { return carried == 1; };
    const KernelResult r = solve(p, {{1.0, 0.0, 0.0}, {0.0, -1.0, 0.0}, {0.0, 0.0, 0.5}});
    expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified,
               Report::kUnverified);
    EXPECT_TRUE(r.finished->caps.passed());
    EXPECT_TRUE(r.finished->weakly_held.empty());
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kSuperbasic, S::kNonbasic}));
    EXPECT_EQ(r.finished->evidence.joint_labels, 2);
    EXPECT_EQ(r.finished->evidence.joint_pivots, 1);
}

// min x0^2 / 2 + x0 x1 / 2 + x1^2 / 2 - 10 x1 with x2 = 4 x0 in [-1, 5] and x1 >= 0, from 0, x0 in
// the factor. x1 moves along (-1/2, 1, -2) and takes x2 to -1 after 1/2. x0 takes the place of x2
// in the basis, and x1 goes on alone. Then the loop is stopped, on updated factors. The direction
// of x1 was read on others: with fresh ones the stop is asked for once more, and then it stands.
TEST_F(StoppedLoop, WithADirectionReadOnOtherFactors) {
    const Qp p = [] {
        Qp out{{{-4.0, 0.0, 1.0}}, {{0.0, 0.0}}, {kFree, {0.0, kInf}, {-1.0, 5.0}}};
        out.cost = {0.0, -10.0, 0.0};
        return out;
    }();
    start.kind = StartKind::kWarm;
    start.x = {0.0, 0.0, 0.0};
    start.labels.state = {S::kSuperbasic, S::kNonbasic, S::kBasic, S::kNonbasic};
    start.labels.side.assign(4, NonbasicSide::kLower);
    int asked = 0;
    Phase::stops = [&](hc::Index, hc::Index carried) {
        asked += carried == 1 ? 1 : 0; // the first time before its step
        return carried == 1 && asked > 1;
    };
    const KernelResult r = solve(p, {{1.0, 0.5, 0.0}, {0.5, 1.0, 0.0}, {0.0, 0.0, 0.0}});
    EXPECT_EQ(asked, 3);
    // x2 is at its bound with the multiplier 0, which leaves an estimate.
    expect_end(r, KernelStatus::kInexact, KernelReason::kStationarity, Report::kIndicated);
    EXPECT_EQ(r.x, (Point{-0.25, 0.5, -1.0}));
    EXPECT_EQ(r.labels.state[0], S::kBasic);
    EXPECT_EQ(r.labels.state[1], S::kSuperbasic);
    EXPECT_EQ(r.reduced.stops_no_bound, 1);
    EXPECT_EQ(r.reduced.exchanges_reduced, 1);
    EXPECT_EQ(r.optimality.exit_refactorized, 1);
}

// The same with x3 beside: x3^2 / 2 + x1 x3 / 2, free, not in the row. It stays in the factor, so
// past the side x1 goes along (0, 1, 0, -1/2), with the slope -39/4 and the curvature 3/4. On fresh
// factors the direction is read anew and is the same: x1 goes 13 further, and nothing is left for a
// Newton step to put right.
class RenewedDirection : public StoppedLoop {
  protected:
    RenewedDirection() {
        p.cost = {0.0, -10.0, 0.0, 0.0};
        start.kind = StartKind::kWarm;
        start.x = {0.0, 0.0, 0.0, 0.0};
        start.labels.state = {S::kSuperbasic, S::kNonbasic, S::kBasic, S::kSuperbasic,
                              S::kNonbasic};
        start.labels.side.assign(5, NonbasicSide::kLower);
    }
    // `spoil` gets each solve from the renewal on, counted from 0.
    KernelResult renewed(const std::function<void(std::size_t, std::span<double>)> &spoil,
                         double within = 1e-12) {
        reset();
        solves.clear();
        Phase::stops = [this, spoil, asked = 0](hc::Index, hc::Index carried) mutable {
            asked += carried == 1 ? 1 : 0;
            if (carried == 1 && asked == 3) { // the factors are fresh now
                Lu::on_solve = [this, spoil](Lu::Solve kind, std::span<double> out) {
                    solves.push_back(kind);
                    spoil(solves.size() - 1, out);
                };
            }
            return carried == 1 && asked == 2;
        };
        const KernelResult r = solve(p, {{1.0, 0.5, 0.0, 0.0},
                                         {0.5, 1.0, 0.0, 0.5},
                                         {0.0, 0.0, 0.0, 0.0},
                                         {0.0, 0.5, 0.0, 1.0}});
        EXPECT_GE(solves.size(), 2U);
        EXPECT_EQ(solves.at(0), Lu::Solve::kForward);
        expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kIndicated);
        EXPECT_NEAR(r.x.at(0), -0.25, within);
        EXPECT_NEAR(r.x.at(1), 13.5, within);
        EXPECT_NEAR(r.x.at(2), -1.0, within);
        EXPECT_NEAR(r.x.at(3), -6.75, within);
        return r;
    }
    Qp p{{{-4.0, 0.0, 1.0, 0.0}}, {{0.0, 0.0}}, {kFree, {0.0, kInf}, {-1.0, 5.0}, kFree}};
    std::vector<Lu::Solve> solves;
};

// The solves of the renewal: two for the matrix over x3, one for the direction, and from the fourth
// on those that make it conjugate. So it is if one of them needs still other factors.
TEST_F(RenewedDirection, IsConjugateAndKeepsItsRate) {
    for (const std::size_t wrong :
         {std::size_t{99}, std::size_t{0}, std::size_t{2}, std::size_t{3}}) {
        SCOPED_TRACE(wrong);
        const KernelResult r = renewed([wrong](std::size_t k, std::span<double> out) {
            out[0] += k == wrong || k == wrong + 1 ? 1e-3 : 0.0; // and its refinement
        });
        if (wrong == 99) {
            using K = Lu::Solve;
            const std::vector<K> first{K::kForward, K::kTranspose, K::kForward, K::kTranspose};
            ASSERT_GE(solves.size(), first.size());
            EXPECT_TRUE(std::equal(first.begin(), first.end(), solves.begin()));
        }
        EXPECT_EQ(r.optimality.directions_renewed, 1);
        EXPECT_EQ(r.reduced.newton_directions, 0);
        EXPECT_EQ(r.optimality.steps, 2);
    }
}

// A repair in the run over x3 or in the solve for the direction puts the slack of the row in the
// place of x0. x1 is then no longer the released label: it, x0 and x3 are taken into a new factor,
// and a Newton direction follows. The renewal that was asked for is void with the label.
TEST_F(RenewedDirection, ARepairTakesTheRenewalWithIt) {
    for (const std::size_t at : {std::size_t{0}, std::size_t{2}}) {
        SCOPED_TRACE(at);
        const KernelResult r = renewed(
            [at](std::size_t k, std::span<double> out) {
                if (k == at) {
                    spoil_one(Fault::kDependent, 0, out);
                }
            },
            1e-9); // the row that stops a step of length 0 is left by the expansion of its
                   // tolerance
        EXPECT_EQ(r.optimality.repaired_columns, 1);
        EXPECT_EQ(r.optimality.directions_renewed, 0);
        EXPECT_GE(r.reduced.newton_directions, 1);
    }
}

// min x0^2 + x0 x1 + x1^2 + x2^2 - 3 x0 - 3 x1 - x2 with x0 + x1 / 2 + x2 <= 7/4, x1 + x2 <= 21/16
// and 0 <= x <= 10. x0 and x1 join. x2 moves until the first row stops it, and x0 enters the basis.
// The second row stops x2 after another 1/16. If the factor could not follow the exchange, because
// of an entry of x1 in the row whose quotient is no double, and its run brings no matrix, nothing
// says how to go on past that row: x2 is held, and let go again. By then x1 is basic, and the way
// is the same.
TEST_F(ReducedSpaceSeams, ASideWithoutAFactorHoldsTheReleasedLabel) {
    options.price_rule = PriceRule::kLargestPrice;
    Qp q{{{1.0, 0.5, 1.0}, {0.0, 1.0, 1.0}},
         {{-kInf, 1.75}, {-kInf, 1.3125}},
         {{0.0, 10.0}, {0.0, 10.0}, {0.0, 10.0}}};
    q.cost = {-3.0, -3.0, -1.0};
    const std::vector<Point> h{{2.0, 1.0, 0.0}, {1.0, 2.0, 0.0}, {0.0, 0.0, 2.0}};
    for (const bool fails : {false, true}) {
        SCOPED_TRACE(fails);
        reset();
        std::vector<hc::Index> released;
        std::vector<double> steps;
        options.trace = [&](const TraceEvent &e) {
            if (e.kind == TraceKind::kEnter) {
                released.push_back(e.label);
            } else if (e.kind == TraceKind::kStep) {
                steps.push_back(e.value);
            }
        };
        // The run before the second row is the only one after the third step.
        Phase::without_matrix = [&] { return fails && steps.size() == 3; };
        Phase::on_entering = [altered = !fails](EnteringColumn &c) mutable {
            if (c.label == 1 && !std::exchange(altered, true)) {
                c.entry = std::numeric_limits<double>::max(); // beside the 1 of x0, for the factor
                c.allowed = false;                            // alone
            }
        };
        const KernelResult r = solve(q, h);
        expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kIndicated);
        EXPECT_EQ(released,
                  fails ? (std::vector<hc::Index>{0, 1, 2, 2}) : (std::vector<hc::Index>{0, 1, 2}));
        const std::vector<double> expected{1.5, 1.0, 0.25, 0.0625, 1.0 / 22.0};
        ASSERT_EQ(steps.size(), expected.size());
        ASSERT_EQ(r.x.size(), 3U);
        const Point x{161.0 / 176.0, 21.0 / 22.0, 63.0 / 176.0};
        for (std::size_t k = 0; k < expected.size(); ++k) {
            EXPECT_NEAR(steps[k], expected[k], 1e-13) << k;
        }
        for (std::size_t k = 0; k < x.size(); ++k) {
            EXPECT_NEAR(r.x[k], x[k], 1e-13) << k;
        }
        EXPECT_EQ(r.reduced.carried_to_temporary, fails ? 1 : 0);
        EXPECT_EQ(r.optimality.released_held, fails ? 1 : 0);
        EXPECT_EQ(r.labels.state, (std::vector<S>{S::kBasic, S::kBasic, S::kSuperbasic,
                                                  S::kNonbasic, S::kNonbasic}));
    }
}

// min x0^2 + x0 x1 + x1^2 - 3 x1 x2 / 2 + x2^2 - 3 x0 - 3 x1 - x2 with x0 + x1 / 2 + x2 <= 7/4,
// x1 <= 3/2 and 0 <= x <= 10, from (1, 1, 0) with x0 and x1 in the factor. As above x2 moves until
// the row stops it, x0 enters the basis, which is factorized anew at once, and the factor of x1 can
// be kept from following. But x1 grows with x2,
// and after another 1/4 it is x1 that stops the step: it leaves the factor, no column enters the
// basis, and its factors stay as they are. x2 is held, and has not been tried from there. So it is
// released again, and that does not take the one second chance of the solve.
TEST_F(ReducedSpaceSeams, ALabelHeldAtAnotherSideIsNotSetAside) {
    options.price_rule = PriceRule::kLargestPrice;
    options.basis.max_updates = 1;
    Qp q{{{1.0, 0.5, 1.0}}, {{-kInf, 1.75}}, {{0.0, 10.0}, {0.0, 1.5}, {0.0, 10.0}}};
    q.cost = {-3.0, -3.0, -1.0};
    const std::vector<Point> h{{2.0, 1.0, 0.0}, {1.0, 2.0, -1.5}, {0.0, -1.5, 2.0}};
    start.kind = StartKind::kWarm;
    start.x = {1.0, 1.0, 0.0};
    start.labels.state = {S::kSuperbasic, S::kSuperbasic, S::kNonbasic, S::kBasic};
    start.labels.side.assign(4, NonbasicSide::kLower);
    for (const bool fails : {false, true}) {
        SCOPED_TRACE(fails);
        reset();
        std::vector<hc::Index> released;
        std::vector<double> steps;
        options.trace = [&](const TraceEvent &e) {
            if (e.kind == TraceKind::kEnter) {
                released.push_back(e.label);
            } else if (e.kind == TraceKind::kStep) {
                steps.push_back(e.value);
            }
        };
        // The run before x1 meets its bound is the only one after the first step.
        Phase::without_matrix = [&] { return fails && steps.size() == 1; };
        Phase::on_entering = [altered = !fails](EnteringColumn &c) mutable {
            if (c.label == 1 && !std::exchange(altered, true)) {
                c.entry = std::numeric_limits<double>::max();
                c.allowed = false;
            }
        };
        const KernelResult r = solve(q, h);
        expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kIndicated);
        EXPECT_EQ(released, fails ? (std::vector<hc::Index>{2, 2}) : (std::vector<hc::Index>{2}));
        const Point x{0.0625, 1.5, 0.9375};
        EXPECT_EQ(r.counters.resets_a, 0); // one would clear a mark
        ASSERT_EQ(r.x.size(), x.size());
        for (std::size_t k = 0; k < x.size(); ++k) {
            EXPECT_NEAR(r.x[k], x[k], 1e-13) << k;
        }
        EXPECT_EQ(r.reduced.carried_to_temporary, fails ? 1 : 0);
        EXPECT_EQ(r.optimality.exit_refactorized, 0);
        EXPECT_EQ(r.optimality.second_ledgers, 0);
    }
}

// ---- Newton steps that do not arrive ------------------------------------------------------------

// min a x0^2 / 2 + b x1^2 / 2 - c (x0 + x1), both free, from 0. Every Newton direction is replaced
// by the negative gradient, so that a full step does not reach the minimizer, as it does not at a
// large x or with a factor that is only rounding, but by the same amount on every machine. The
// start factor stands, and no bound of the curvature has been asked for yet.
class SlowNewton : public ReducedSpaceSeams {
  protected:
    KernelResult solve_slowly(double a, double b, double c, bool slow = true) {
        Phase::on_direction = [=, this](std::span<double> d, bool) {
            ++followed;
            d[0] *= slow ? a : 1.0;
            d[1] *= slow ? b : 1.0;
        };
        options.max_iterations = 100;
        Qp p{{}, {}, {kFree, kFree}};
        p.cost = {-c, -c};
        return solve(p, {{a, 0.0}, {0.0, b}});
    }
    int followed = 0;
};

// The largest component of the gradient is 4, 2.4, 1.44 and 0.864, which is more than half of 1.44:
// after three steps the point is left to its tests. It is less than half of the first one.
TEST_F(SlowNewton, StepsThatGainTooLittleEnd) {
    KernelResult r = solve_slowly(1.0, 4.0, 4.0);
    expect_end(r, KernelStatus::kInexact, KernelReason::kStationarity, Report::kConvex);
    EXPECT_NEAR(r.x[0], 3.136, 1e-13);
    EXPECT_NEAR(r.x[1], 1.216, 1e-13);
    EXPECT_EQ(followed, 3);
    EXPECT_EQ(r.reduced.newton_directions, 3);
    EXPECT_EQ(r.reduced.newton_not_halved, 1);
    EXPECT_EQ(r.reduced.stationary_kept, 0);
    EXPECT_EQ(r.reduced.stops_newton, 0);
    followed = 0;
    r = solve_slowly(1.0, 4.0, 4.0, false);
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex);
    EXPECT_EQ(r.x, (Point{4.0, 1.0}));
    EXPECT_EQ(followed, 1);
    EXPECT_EQ(r.reduced.newton_not_halved, 0);
}

// Each step divides both components, 2 at the start, by 3. The tolerance is 1e-9: 20 steps.
TEST_F(SlowNewton, StepsThatGainEnoughGoOn) {
    const KernelResult r = solve_slowly(1.0, 2.0, 2.0);
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex);
    EXPECT_EQ(followed, 20);
    EXPECT_EQ(r.reduced.newton_not_halved, 0);
}

// The same, and there is no bound of the curvature when it is asked for: three steps.
TEST_F(SlowNewton, WithoutABoundTheFourthIsNotMade) {
    Phase::without_matrix = [] { return true; };
    const KernelResult r = solve_slowly(1.0, 2.0, 2.0);
    expect_end(r, KernelStatus::kInexact, KernelReason::kStationarity, Report::kConvex);
    EXPECT_NEAR(std::abs(r.x[0] - 2.0), 2.0 / 27.0, 1e-13);
    EXPECT_EQ(followed, 3);
    EXPECT_EQ(r.reduced.stops_newton, 1);
    EXPECT_EQ(r.reduced.stops_after_test, 1);
    EXPECT_EQ(r.reduced.newton_not_halved, 0);
}

// The same where the matrix is there and its bound alone is missing.
TEST_F(SlowNewton, WithoutABoundAloneTheFourthIsNotMade) {
    Phase::without_bound = [] { return true; };
    const KernelResult r = solve_slowly(1.0, 2.0, 2.0);
    expect_end(r, KernelStatus::kInexact, KernelReason::kStationarity, Report::kConvex);
    EXPECT_NEAR(std::abs(r.x[0] - 2.0), 2.0 / 27.0, 1e-13);
    EXPECT_EQ(followed, 3);
    EXPECT_EQ(r.reduced.stops_newton, 1);
    EXPECT_EQ(r.reduced.stops_after_test, 1);
    EXPECT_EQ(r.reduced.newton_not_halved, 0);
}

// Beside them three variables that go from one bound to the other. Three Newton steps, and the
// point is left to the others; after five iterations a sequence ends, x is read anew, and three
// more steps may be made. The next sequence is longer.
TEST_F(SlowNewton, AResetStartsTheCountAnew) {
    Phase::on_direction = [](std::span<double> d, bool) { d[1] *= 4.0; };
    Qp p{{}, {}, {kFree, kFree, {0.0, 1.0}, {0.0, 1.0}, {0.0, 1.0}}};
    p.cost = {-4.0, -4.0, -1.0, -1.0, -1.0};
    std::vector<Point> h(5, Point(5, 0.0));
    h[0][0] = 1.0;
    h[1][1] = 4.0;
    const KernelResult r = solve(p, h);
    expect_end(r, KernelStatus::kInexact, KernelReason::kStationarity, Report::kConvex);
    EXPECT_EQ(r.counters.resets_a, 1);
    EXPECT_EQ(r.reduced.newton_directions, 6);
    EXPECT_EQ(r.optimality.released, 3);
}

// Beside them x2 with the minimizer 1. It joins after three steps, and the labels are others now.
TEST_F(SlowNewton, ALabelThatJoinsStartsTheCountAnew) {
    Phase::on_direction = [](std::span<double> d, bool) { d[1] *= 4.0; };
    Qp p{{}, {}, {kFree, kFree, {0.0, 4.0}}};
    p.cost = {-4.0, -4.0, -1.0};
    options.max_iterations = 6; // one of phase 1, and no further than the end of a sequence
    const KernelResult r = solve(p, {{1.0, 0.0, 0.0}, {0.0, 4.0, 0.0}, {0.0, 0.0, 1.0}});
    EXPECT_EQ(r.reason, KernelReason::kIterationCap) << to_string(r.reason);
    EXPECT_EQ(r.reduced.joined, 1);
    EXPECT_EQ(r.reduced.newton_directions, 4);
    EXPECT_EQ(r.reduced.newton_not_halved, 1); // the fourth iteration, in which x2 moved
}

// The same with a label that joins where it stands: x2 is held at the start. After three steps that
// gain too little it joins, and another one is made.
TEST_F(SlowNewton, ALabelThatJoinsWithoutAMoveStartsTheCountAnew) {
    Phase::holds_back = [](Index l) { return l == 2; };
    Phase::on_direction = [](std::span<double> d, bool) { d[1] *= 4.0; };
    Qp p{{}, {}, {kFree, kFree, kFree}};
    p.cost = {-4.0, -4.0, 0.0};
    options.max_iterations = 6; // as above
    const KernelResult r = solve(p, {{1.0, 0.0, 0.0}, {0.0, 4.0, 0.0}, {0.0, 0.0, 1.0}});
    EXPECT_EQ(r.reason, KernelReason::kIterationCap) << to_string(r.reason);
    EXPECT_EQ(r.reduced.thawed, 1);
    EXPECT_EQ(r.reduced.newton_directions, 4);
    EXPECT_EQ(r.reduced.newton_not_halved, 1);
}

// With a row that nothing reaches, and new factors in a solve for the fourth direction, one solve
// after the other: the direction is formed again at the same x if its own solve made them, and its
// multiplier is compared with the one before the third step.
TEST_F(SlowNewton, ADirectionThatIsFormedAgainIsNoStep) {
    options.max_iterations = 100;
    Qp p{{{1.0, 0.0}}, {{-kInf, 100.0}}, {kFree, kFree}};
    p.cost = {-2.0, -2.0};
    start.kind = StartKind::kWarm;
    start.x = {0.0, 0.0};
    start.labels.state = {S::kSuperbasic, S::kSuperbasic, S::kBasic};
    start.labels.side.assign(3, NonbasicSide::kLower);
    int steps = 0;
    Phase::on_direction = [&](std::span<double> d, bool) {
        ++steps;
        d[1] *= 2.0;
    };
    int made = 0;
    Lu::on_factorize = [&](const Lu::Request &) -> std::optional<Lu::FactorAnswer> {
        made += steps == 3 ? 1 : 0;
        return std::nullopt;
    };
    int solves = 0;
    const auto run = [&](int spoiled) {
        steps = solves = made = 0;
        Lu::on_solve = [&, spoiled](Lu::Solve, std::span<double> out) {
            if (steps == 3) {
                const int k = solves++;
                if (spoiled >= 0 && (k == spoiled || k == spoiled + 1)) { // and its refinement
                    out[0] += 1e-3;
                }
            }
        };
        const KernelResult r = solve(p, {{1.0, 0.0}, {0.0, 2.0}});
        expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex);
        EXPECT_EQ(r.reduced.newton_not_halved, 0);
        EXPECT_EQ(steps, 20);
    };
    run(-1);
    EXPECT_EQ(made, 0);
    const int plain = solves;
    ASSERT_GE(plain, 1);
    for (int spoiled = 0; spoiled < plain; ++spoiled) {
        SCOPED_TRACE(spoiled);
        run(spoiled);
        EXPECT_GE(made, 1);
    }
}

// ---- a step without a certified descent ---------------------------------------------------------

// min h x0^2 / 2 - 2^-26 x0 from 0. The multiplier is beyond its tolerance of 1e-8, and no step is
// certified, neither by its bounds nor by the exact change.
class RefusedStep : public ReducedSpaceSeams {
  protected:
    void SetUp() override {
        ReducedSpaceSeams::SetUp();
        Phase::refuses_descent = [](bool) { return true; };
        Phase::on_change = [](hc::ObjectiveChange &c, Index) { c.falls = false; };
        options.max_iterations = 100;
    }
    KernelResult solve_with(double curvature, Qp::Sides box) {
        Qp p{{}, {}, {box}};
        p.cost = {-0x1p-26};
        return solve(p, {{curvature}});
    }
};

// The slope is 2^-12: with one scale there is something to be gained. Nothing was released, so the
// point is left to its tests, which refuse it. By column no slope is asked for: the step is given
// up, and the multiplier decides.
TEST_F(RefusedStep, OfNewtonTheTestsDecide) {
    for (const bool one_scale : {false, true}) {
        SCOPED_TRACE(one_scale);
        options.dual_rule = one_scale ? hc::DualRule::kOneScale : hc::DualRule::kOwnGradient;
        const KernelResult r = solve_with(0x1p-40, kFree);
        expect_end(r, KernelStatus::kInexact, KernelReason::kStationarity, Report::kConvex);
        EXPECT_EQ(r.x, Point{0.0});
        EXPECT_EQ(r.reduced.stops_no_descent, 1);
        EXPECT_EQ(r.reduced.stationary_kept, one_scale ? 0 : 1);
        EXPECT_EQ(r.reduced.stops_after_test, 0); // only told where a bound or a factor is missing
    }
}

// min 2^-41 x^2 - 2^-28 x with x / 16 >= -1, x basic at 0 and the slack of the row in the factor.
// Its multiplier, 2^-24, is beyond the tolerance, and the slope is 2^-16. The tests set it to 0,
// because the row is not at its side, and see only 2^-28 at x: the point passes.
TEST_F(RefusedStep, OfNewtonWithASlackThePointCanPass) {
    Qp p{{{0.0625}}, {{-1.0, kInf}}, {kFree}};
    p.cost = {-0x1p-28};
    start.kind = StartKind::kWarm;
    start.x = {0.0};
    start.labels.state = {S::kBasic, S::kSuperbasic};
    start.labels.side.assign(2, NonbasicSide::kLower);
    const KernelResult r = solve(p, {{0x1p-40}});
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex);
    EXPECT_EQ(r.x, Point{0.0});
    EXPECT_EQ(r.reduced.stops_no_descent, 0); // not the cause of an end that passes
}

// The slope is 2^-52, within the tolerance of one scale, and the step is not tried again. The
// multiplier is beyond the limit of an end, which by column is told as a step without descent.
TEST_F(RefusedStep, OfNewtonWithNothingToGainIsKept) {
    for (const bool one_scale : {false, true}) {
        SCOPED_TRACE(one_scale);
        options.dual_rule = one_scale ? hc::DualRule::kOneScale : hc::DualRule::kOwnGradient;
        const KernelResult r = solve_with(1.0, kFree);
        expect_end(r, KernelStatus::kInexact, KernelReason::kStationarity, Report::kConvex);
        EXPECT_EQ(r.reduced.stationary_kept, 1);
        EXPECT_EQ(r.reduced.newton_directions, 1);
        EXPECT_EQ(r.reduced.stops_no_descent, one_scale ? 0 : 1);
    }
}

// The same slope along a released label is an end of its own with one scale, and the label is put
// back.
TEST_F(RefusedStep, OfAReleasedLabelIsAnEnd) {
    options.dual_rule = hc::DualRule::kOneScale;
    const KernelResult r = solve_with(0x1p-40, {0.0, 0x1p20});
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kDescentUncertified) << to_string(r.reason);
    EXPECT_EQ(r.labels.state, std::vector<S>{S::kNonbasic});
    EXPECT_EQ(r.reduced.stops_no_descent, 0);
}

// min x0^2 / 2 + x1^2 / 2 - 4 x0 - x1 with x0 <= 0, from (-1, 0). A fifth of the first step takes
// x0 to its row and into the basis. The factor over x1 is taken away there, and no matrix comes for
// the new basis: without a factor there is no step, and the point is judged where it is.
TEST_F(ReducedSpaceSeams, WithoutAFactorAfterAnExchangeNothingMoves) {
    Phase::without_matrix = [] { return true; };
    bool exchanged = false;
    options.trace = [&](const TraceEvent &e) {
        exchanged = exchanged || e.kind == TraceKind::kExchange;
    };
    Phase::loses = [&](bool) { return exchanged; };
    Qp p{{{1.0, 0.0}}, {{-kInf, 0.0}}, {kFree, kFree}};
    p.cost = {-4.0, -1.0};
    start.kind = StartKind::kWarm;
    start.x = {-1.0, 0.0};
    start.labels.state = {S::kSuperbasic, S::kSuperbasic, S::kBasic};
    start.labels.side.assign(3, NonbasicSide::kLower);
    const KernelResult r = solve(p, {{1.0, 0.0}, {0.0, 1.0}});
    expect_end(r, KernelStatus::kInexact, KernelReason::kStationarity, Report::kConvex);
    EXPECT_NEAR(r.x[1], 0.2, 1e-9);
    EXPECT_EQ(r.reduced.stops_no_factor, 1);
    EXPECT_EQ(r.reduced.stops_no_bound, 0);
}

// min x0^2 / 2 + x1^2 / 2 - 4 x0 - 2^-20 x1 with x0 <= 0, from (-1, 0). x0 meets the row after a
// fifth of the way and enters the basis. The next Newton step, over x1 alone, is refused on the
// updated factors, and there is nothing to be gained by it. The end asks for fresh ones, and with
// them it is tried again.
TEST_F(ReducedSpaceSeams, FreshFactorsGiveTheNewtonStepAnotherTry) {
    bool fresh = false;
    options.trace = [&](const TraceEvent &e) {
        fresh = fresh || e.kind == TraceKind::kFreshFactors;
    };
    int steps = 0;
    Phase::on_direction = [&](std::span<double>, bool) { ++steps; };
    Phase::refuses_descent = [&](bool) { return steps > 1 && !fresh; };
    Phase::on_change = [&](hc::ObjectiveChange &c, Index) {
        c.falls = c.falls && (steps == 1 || fresh);
    };
    Qp p{{{1.0, 0.0}}, {{-kInf, 0.0}}, {kFree, kFree}};
    p.cost = {-4.0, -0x1p-20};
    start.kind = StartKind::kWarm;
    start.x = {-1.0, 0.0};
    start.labels.state = {S::kSuperbasic, S::kSuperbasic, S::kBasic};
    start.labels.side.assign(3, NonbasicSide::kLower);
    const KernelResult r = solve(p, {{1.0, 0.0}, {0.0, 1.0}});
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex);
    EXPECT_EQ(r.x[0], 0.0);
    EXPECT_NEAR(r.x[1], 0x1p-20, 1e-20);
    EXPECT_EQ(r.reduced.stationary_kept, 1);
    EXPECT_EQ(r.counters.resets_b, 0);
}

// The same with the cost -1 of x1, so that there is something to be gained. The refused step asks
// for fresh factors, and its direction is formed anew with them. Before that it is refused twice:
// with the factor over x1 that has followed the exchange, and with the one that is then formed.
TEST_F(ReducedSpaceSeams, ANewtonDirectionIsFormedAnewOnFreshFactors) {
    bool fresh = false;
    options.trace = [&](const TraceEvent &e) {
        fresh = fresh || e.kind == TraceKind::kFreshFactors;
    };
    int steps = 0;
    Phase::on_direction = [&](std::span<double>, bool) { ++steps; };
    Phase::refuses_descent = [&](bool) { return steps > 1 && !fresh; };
    Phase::on_change = [&](hc::ObjectiveChange &c, Index) {
        c.falls = c.falls && (steps == 1 || fresh);
    };
    Qp p{{{1.0, 0.0}}, {{-kInf, 0.0}}, {kFree, kFree}};
    p.cost = {-4.0, -1.0};
    start.kind = StartKind::kWarm;
    start.x = {-1.0, 0.0};
    start.labels.state = {S::kSuperbasic, S::kSuperbasic, S::kBasic};
    start.labels.side.assign(3, NonbasicSide::kLower);
    const KernelResult r = solve(p, {{1.0, 0.0}, {0.0, 1.0}});
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex);
    EXPECT_TRUE(fresh);
    EXPECT_EQ(r.reduced.newton_directions, 4);
}

// min x0^2 / 2 - 2^-20 x0 - x1 with x1 >= 0 and x2 = 2^-60 x1 <= 0, basic. The first Newton step
// over x0 is refused, and there is nothing to be gained by it. x1 is released; the ratio test
// passes over x2, whose rate is noise beside the 1 of x1, but it is a real side, and it stops the
// step at 0. The solve for the column that is to replace x2 makes new factors. With them no column
// has a sound pivot, x1 is put back, and the choice begins anew: the side belongs to the direction
// of x1 alone.
class SideOfALabelPutBack : public ReducedSpaceSeams {
  protected:
    KernelResult solve_with(double cost) {
        int follows = 0;
        int left = 2; // a solve and its refinement
        Phase::refuses_descent = [&](bool) { return follows == 1 && cost != 0.0; };
        Phase::on_change = [&](hc::ObjectiveChange &c, Index) {
            c.falls = c.falls && (follows != 1 || cost == 0.0);
        };
        Phase::on_direction = [&](std::span<double>, bool) { ++follows; };
        Lu::on_solve = [&](Lu::Solve, std::span<double> out) {
            if (follows == (cost != 0.0 ? 3 : 2) && left > 0) {
                --left;
                out[0] += 1e-3;
            }
        };
        Qp p{{{0.0, -0x1p-60, 1.0}}, {{0.0, 0.0}}, {kFree, {0.0, kInf}, {-kInf, 0.0}}};
        p.cost = {cost, -1.0, 0.0};
        start.kind = StartKind::kWarm;
        start.x = {0.0, 0.0, 0.0};
        start.labels.state = {S::kSuperbasic, S::kNonbasic, S::kBasic, S::kNonbasic};
        start.labels.side.assign(4, NonbasicSide::kLower);
        std::vector<Point> h(3, Point(3, 0.0));
        h[0][0] = 1.0;
        return solve(p, h);
    }
};

TEST_F(SideOfALabelPutBack, DoesNotStopANewtonStep) {
    const KernelResult r = solve_with(-0x1p-20);
    EXPECT_EQ(r.reason, KernelReason::kRankUndecided) << to_string(r.reason); // of x1, at the end
    EXPECT_EQ(r.x, (Point{0x1p-20, 0.0, 0.0}));
    EXPECT_EQ(r.reduced.newton_directions, 2);
    EXPECT_EQ(r.optimality.releases_undone, 2);
}

// Without a cost of x0 there is no Newton step, and x1 is released again.
TEST_F(SideOfALabelPutBack, IsReadAnewWithTheNextRelease) {
    const KernelResult r = solve_with(0.0);
    EXPECT_EQ(r.reason, KernelReason::kRankUndecided) << to_string(r.reason);
    EXPECT_EQ(r.optimality.released, 2);
    EXPECT_EQ(r.optimality.far_sides, 2);
}

// min 10^6 x0^2 + 1000 x0 x1 + x1^2 / 2 - x0 - 2^-20 x1 with x0 <= 0, from 0. The row is met at its
// side, and the expansion of its tolerance leaves x0 beyond it by 1e-10. Every step after that is
// refused until the reset before the end puts x0 back. That changes the multiplier of x1 by 1e-7,
// and what was kept of the refused step no longer holds.
class ResetBesideAFactor : public ReducedSpaceSeams {
  protected:
    // `beside`: variables with the curvature 1, no cost and no place in the row, all superbasic.
    KernelResult solve_with(bool lost, std::size_t beside = 0) {
        options.trace = [this](const TraceEvent &e) {
            put_back = put_back || e.kind == TraceKind::kReset;
        };
        Phase::on_direction = [this](std::span<double>, bool) { ++steps; };
        Phase::refuses_descent = [this](bool) { return steps > 1 && !put_back; };
        Phase::on_change = [this](hc::ObjectiveChange &c, Index) {
            c.falls = c.falls && (steps == 1 || put_back);
        };
        Phase::refuses_end_point = [this, lost] {
            return lost && put_back && !std::exchange(refused, true);
        };
        const std::size_t n = 2 + beside;
        Point row(n, 0.0);
        row[0] = 1.0;
        std::vector<Qp::Sides> box(n, kFree);
        box[0] = {-1.0, 1.0};
        Qp p{{row}, {{-kInf, 0.0}}, box};
        p.cost[0] = -1.0;
        p.cost[1] = -0x1p-20;
        std::vector<Point> h(n, Point(n, 0.0));
        for (std::size_t k = 1; k < n; ++k) {
            h[k][k] = 1.0;
        }
        h[0][0] = 2e6;
        h[0][1] = h[1][0] = 1e3;
        start.kind = StartKind::kWarm;
        start.x.assign(n, 0.0);
        start.labels.state.assign(n + 1, S::kSuperbasic);
        start.labels.state[n] = S::kBasic;
        start.labels.side.assign(n + 1, NonbasicSide::kLower);
        return solve(p, h);
    }
    int steps = 0;
    bool put_back = false;
    bool refused = false;
};

TEST_F(ResetBesideAFactor, GivesTheNewtonStepAnotherTry) {
    const KernelResult r = solve_with(false);
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kIndicated);
    EXPECT_EQ(r.x[0], 0.0);
    EXPECT_NEAR(r.x[1], 0x1p-20, 1e-20);
    EXPECT_GE(r.reduced.stationary_kept, 1);
    EXPECT_EQ(r.counters.resets_b, 1);
    EXPECT_EQ(r.optimality.reentries, 0);
}

// The point after the reset fails its test, and phase 1 goes on from it with a label in the factor.
// The phase begins again with a factor of its own.
TEST_F(ResetBesideAFactor, CanLeadBackToPhase1) {
    const KernelResult r = solve_with(true);
    ASSERT_TRUE(refused);
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kIndicated);
    EXPECT_EQ(r.x[0], 0.0);
    EXPECT_NEAR(r.x[1], 0x1p-20, 1e-20);
    EXPECT_EQ(r.optimality.reentries, 1);
    EXPECT_EQ(r.reduced.starts, 2);
}

// x2 stands beside them, is held at each start, and its first trial is refused for the error of its
// own column. After the return to phase 1 that is forgotten: it is tried again, and joins. The last
// factorization is made on fresh factors of the basis alone, and here there are none.
TEST_F(ResetBesideAFactor, BeginsWithoutARefusalAfterPhase1) {
    options.refactor_before_end = false; // the factors of the basis stay the same
    Phase::holds_back = [](Index l) { return l == 2; };
    std::vector<int> refused_before;
    Phase::on_trial = [&](ReducedRun &run, Index l) {
        EXPECT_EQ(l, 2);
        refused_before.push_back(refused ? 1 : 0);
        if (refused_before.size() == 1) {
            run.in_units.lambda = {};
            run.own_column = true;
        }
    };
    const KernelResult r = solve_with(true, 1);
    expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified,
               Report::kUnverified);
    EXPECT_EQ(refused_before, (std::vector<int>{0, 1})); // before the return, and after it
    EXPECT_EQ(r.optimality.reentries, 1);
    EXPECT_EQ(r.reduced.thaw_from_memory, 0);
    EXPECT_EQ(r.reduced.thaw_last_asked, 0);
}

// ---- the trial at the minimizer along a line ----------------------------------------------------

// min x0^2 / 2 + x1^2 / 2 with x0 + x1 = 2 and x1 >= 0: x1 is released at 0 and joins at (1, 1) as
// the first label of the factor, with the bound of its trial. If the basis is repaired in the
// trial, nothing is said of x1: it neither joins nor is it held, and a new factor is chosen.
TEST_F(ReducedSpaceSeams, ARepairInTheTrialAtAMinimizerSaysNothingOfTheLabel) {
    const Qp q{{{1.0, 1.0, 0.0}}, {{2.0, 2.0}}, {kFree, {0.0, 10.0}, kFree}};
    const std::vector<Point> h{{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 0.0}};
    for (const bool repaired : {false, true}) {
        SCOPED_TRACE(repaired);
        reset();
        Phase::refuses_end_point = [&, done = false]() mutable {
            if (repaired && !std::exchange(done, true)) {
                Lu::on_solve = [k = 0](Lu::Solve, std::span<double> out) mutable {
                    if (k++ == 0) {
                        spoil_one(Fault::kDependent, 0, out);
                    }
                };
            }
            return false;
        };
        const KernelResult r = solve(q, h);
        expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex);
        EXPECT_EQ(r.optimality.repaired_columns, repaired ? 1 : 0);
        EXPECT_EQ(r.reduced.trials, 1);
        EXPECT_EQ(r.reduced.joined, repaired ? 0 : 1);
        EXPECT_EQ(r.reduced.joins_held, 0);
        EXPECT_EQ(r.reduced.runs, repaired ? 1 : 0);
    }
}

// ---- cost ---------------------------------------------------------------------------------------

// x0 alone in the factor, which has no bound and gets none, beside labels without a curvature: each
// may ask for the bound, and it is asked for once. The number of runs does not grow with them.
TEST_F(ReducedSpaceSeams, HeldLabelsAskForTheBoundTogether) {
    Phase::without_matrix = [] { return true; };
    std::vector<Index> choices; // that passed on
    const auto runs_beside = [&](std::size_t others) {
        const Qp p{{}, {}, std::vector<Qp::Sides>(others + 1, kFree)};
        std::vector<Point> h(others + 1, Point(others + 1, 0.0));
        h[0][0] = 1.0;
        const KernelResult r = solve(p, h);
        EXPECT_EQ(r.reduced.start_taken, 1);
        EXPECT_EQ(r.optimality.held, static_cast<Index>(others));
        choices.push_back(r.reduced.thaw_without_bound);
        return r.reduced.runs;
    };
    const Index one = runs_beside(1);
    EXPECT_GE(one, 1);
    EXPECT_EQ(runs_beside(8), one);
    EXPECT_GE(choices[0], 1);
    EXPECT_EQ(choices[1], choices[0]);
}

// ---- without units ------------------------------------------------------------------------------

// Every unit is 1. Beside a label with the curvature 2^-60 in the factor one with 1 brings no
// bound. At the minimizer along its line it is held, so that others can still be released.
class WithoutUnits : public ReducedSpaceSeams {
  protected:
    void SetUp() override {
        ReducedSpaceSeams::SetUp();
        Unit::every_unit_is_one = true;
    }
    void TearDown() override {
        Unit::reset();
        ReducedSpaceSeams::TearDown();
    }
};

// min 2^-61 x0^2 + x1^2 / 2 + x2^2 / 2 - 2 x1 - x2: the minimizer is (0, 2, 1).
TEST_F(WithoutUnits, ALabelThatBringsNoBoundIsHeldAtItsMinimizer) {
    Qp p{{}, {}, {kFree, {0.0, 4.0}, {0.0, 2.0}}};
    p.cost = {0.0, -2.0, -1.0};
    const KernelResult r = solve(p, {{0x1p-60, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}});
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex);
    EXPECT_EQ(r.x, (Point{0.0, 2.0, 1.0}));
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kTemporary, S::kTemporary}));
    EXPECT_EQ(r.reduced.trials, 2);
    EXPECT_EQ(r.reduced.joins_held, 2);
    EXPECT_EQ(r.reduced.joined, 0);
    EXPECT_EQ(r.reduced.stops_no_bound, 0);
    EXPECT_EQ(r.reduced.unit_columns, 0);
}

// With a term x1 x2 in x1^2 + x1 x2 + x2^2 - 3 x1 - 3 x2, declared convex: x1 goes to 3/2 and x2 to
// 3/4, and both are held; x1 goes back to 9/8 and x2 forward. Then they join together, and one
// Newton step leads to the minimizer (0, 1, 1).
TEST_F(WithoutUnits, TwoOfThemJoinTogether) {
    Qp p{{}, {}, {kFree, {0.0, 4.0}, {0.0, 4.0}}};
    p.cost = {0.0, -3.0, -3.0};
    declared = true;
    const KernelResult r = solve(p, {{0x1p-60, 0.0, 0.0}, {0.0, 2.0, 1.0}, {0.0, 1.0, 2.0}});
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kDeclared);
    EXPECT_NEAR(r.x[1], 1.0, 1e-15);
    EXPECT_NEAR(r.x[2], 1.0, 1e-15);
    EXPECT_EQ(r.reduced.joins_held, 4);
    EXPECT_EQ(r.reduced.joined_together, 2);
    EXPECT_EQ(r.reduced.joined, 0);
    EXPECT_EQ(r.reduced.stops_no_bound, 0);
}

// The report has to be about EVERY superbasic label. x0 has the curvature 1, and x1 has moved to
// 2^-20 / 2^-60 and joined it: a seam says that its trial has a bound. H is not convex, and x2 is
// at a strictly active side. For x0 without x1 there would be a certificate. The factorization
// takes both, and the pivot of x1 is below the error that is estimated for an entry.
TEST_F(WithoutUnits, TheReportIsAboutEverySuperbasicLabel) {
    Qp p{{}, {}, {kFree, {0.0, kInf}, {0.0, 1.0}}};
    p.cost = {0.0, -0x1p-20, 1.0};
    Phase::on_trial = [](ReducedRun &run, Index) { run.in_units.lambda = {true, 0x1p-61}; };
    options.certify_second_order = true;
    const KernelResult r = solve(p, {{1.0, 0.0, 0.0}, {0.0, 0x1p-60, 0.0}, {0.0, 0.0, -1.0}});
    expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified,
               Report::kUnverified);
    EXPECT_EQ(r.finished->evidence.joint_labels, 2);
    EXPECT_EQ(r.finished->evidence.joint_pivots, 1);
    EXPECT_EQ(r.x, (Point{0.0, 0x1p40, 0.0}));
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kSuperbasic, S::kNonbasic}));
}

// ---- a minimizer along a line -------------------------------------------------------------------

// min x0^2 / 2 - x0 with x0 in [0, 4]: one step to 1, where x0 joins at once, and the end.
TEST_F(ReducedSpaceSeams, ALabelJoinsInTheIterationOfItsMinimizer) {
    Qp p{{}, {}, {{0.0, 4.0}}};
    p.cost = {-1.0};
    const KernelResult r = solve(p, {{1.0}});
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex);
    EXPECT_EQ(r.x, Point{1.0});
    EXPECT_EQ(r.reduced.joined, 1);
    EXPECT_EQ(r.optimality.iterations, 2);
}

// ---- a circle within an iteration ---------------------------------------------------------------

// Eleven boxed variables and x0^2 / 2 - x0. Parts of an iteration that only ask for another one are
// ended after 147 rounds: 21 entries of the ladder, two resets, a second ledger, a last question
// and an updated factor that is formed anew make 48 repeats, and three rounds each and at the
// start. As many as that are allowed.
class Circle : public ReducedSpaceSeams {
  protected:
    KernelResult solve_with(int repeats) {
        rounds = 0;
        Phase::repeats = [this, repeats] { return ++rounds <= repeats; };
        Qp p{{}, {}, std::vector<Qp::Sides>(11, {0.0, 4.0})};
        p.cost.assign(11, 1.0);
        p.cost[0] = -1.0;
        std::vector<Point> h(11, Point(11, 0.0));
        h[0][0] = 1.0;
        return solve(p, h);
    }
    int rounds = 0;
};

TEST_F(Circle, ComesToAnEndOfItsOwn) {
    const KernelResult r = solve_with(1000000);
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kBasis) << to_string(r.reason);
    EXPECT_EQ(r.basis_reason, BasisReason::kLuContractViolation);
    EXPECT_EQ(rounds, 147);
    EXPECT_FALSE(r.finished.has_value()); // nothing is said of the point
}

// The same after the choice of a label: it has not moved, and it is nonbasic again.
TEST_F(Circle, AReleasedLabelIsPutBack) {
    Phase::repeats = [this] { return ++rounds > 1; };
    // Ten fixed variables: the count of the tests over the whole solve grows with the size.
    std::vector<Qp::Sides> sides(11, {0.0, 0.0});
    sides[0] = {0.0, 4.0};
    Qp p{{}, {}, sides};
    p.cost.assign(11, 0.0);
    p.cost[0] = -1.0;
    std::vector<Point> h(11, Point(11, 0.0));
    h[0][0] = 1.0;
    const KernelResult r = solve(p, h);
    EXPECT_EQ(r.basis_reason, BasisReason::kLuContractViolation);
    EXPECT_EQ(rounds, 147);
    EXPECT_EQ(r.optimality.released, 1);
    EXPECT_EQ(r.labels.state[0], S::kNonbasic);
    EXPECT_EQ(r.x[0], 0.0);
}

TEST_F(Circle, TheLimitIsForOneIteration) {
    // The iteration needs two rounds: the choice and the step to 1. The next one begins anew.
    const KernelResult r = solve_with(145);
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex);
    EXPECT_GT(rounds, 147);
    EXPECT_EQ(r.x[0], 1.0);
}

TEST_F(Circle, AStopIsReadInIt) {
    std::atomic<bool> stop{false};
    options.stop = &stop;
    Phase::repeats = [&] {
        stop = ++rounds == 5;
        return true;
    };
    Qp p{{}, {}, {{0.0, 4.0}}};
    p.cost = {-1.0};
    const KernelResult r = solve(p, {{1.0}});
    EXPECT_EQ(r.status, KernelStatus::kIterationLimit);
    EXPECT_EQ(r.reason, KernelReason::kStopRequested);
    EXPECT_EQ(rounds, 5);
}

} // namespace
