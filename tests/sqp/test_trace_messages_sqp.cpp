// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_trace_messages_sqp.cpp -- M8 TR-B: the SQP's restoration episodes that RESUME the solve
// are written as `restoration_exited{s: resumed}`, one per `restoration_entered`.

#include <stdexcept>
#include <string>
#include <string_view>

#include <gtest/gtest.h>

#include <hven/detail/model/problem_access.h>
#include <hven/sqp/sqp_solver.h>
#include <hven/trace/trace.h>

#include "model/support/hs_problems.h"
#include "support/sqp_walk.h"

using hven::test_support::with_sqp_walk;

namespace hven {
namespace {

using ::hven::test_support::hs_numbers;
using ::hven::test_support::make_hs;

struct Tally final : TraceSink {
    Index entered = 0;
    Index exited = 0;
    Index resumed = 0;
    Index resumed_notices = 0;
    void on_message(const MessageTraceEvent &e) override {
        if (e.kind == MessageKind::kRestorationEntered) {
            ++entered;
        } else if (e.kind == MessageKind::kRestorationExited) {
            ++exited;
            if (e.s && *e.s == "resumed") {
                ++resumed;
                resumed_notices += e.severity == MessageSeverity::kNotice ? 1 : 0;
            }
        }
    }
};

TEST(TraceMessagesSqpResume, AResumedRestorationIsANoticeAndEveryEntryHasAnExit) {
    Index resumed = 0;
    for (const int hs : hs_numbers()) {
        for (const double scale : {1.0, -3.0, 10.0, 50.0}) {
            SCOPED_TRACE("hs" + std::to_string(hs) + " scale " + std::to_string(scale));
            const auto p = make_hs(hs);
            SqpOptions opts;
            opts.common.verbosity = Verbosity::kSilent;
            opts.common.max_iterations = 200;
            opts.advanced.max_restoration_entries = 4;
            SqpSolver driver(with_sqp_walk(opts));
            Tally tally;
            driver.attach_trace(&tally);
            Vec x0 = p.model->start_point() * scale;
            try {
                driver.solve(hven::detail::problem_ref(*p.model), x0);
            } catch (const std::exception &) {
                continue;
            }
            EXPECT_EQ(tally.exited, tally.entered);
            EXPECT_EQ(tally.resumed_notices, tally.resumed);
            resumed += tally.resumed;
        }
    }
    EXPECT_GE(resumed, 1) << "premise: the scan reaches a resumed restoration";
}

// An exception out of the restoration sub-solve (here a callback's, raised at a depth-1 event --
// the public, seam-free way to throw inside the phase) must leave the trace and the counters whole:
// the open `restoration_entered` gets its paired `restoration_exited{s: interrupted}` (`a` absent:
// no restored point was measured), the work the sub-solve had already done is folded into the
// partial result's counters, and the ORIGINAL exception propagates unchanged. The excursion
// counter `restoration_entries` counts MEASURED excursions only, so it does not move.
struct InjectedThrow final : std::runtime_error {
    using std::runtime_error::runtime_error;
    int id = 0;
};

struct ExceptionTally final : TraceSink {
    Index entered = 0;
    Index exited = 0;
    Index exited_interrupted_unmeasured = 0;
    void on_message(const MessageTraceEvent &e) override {
        if (e.kind == MessageKind::kRestorationEntered) {
            ++entered;
        } else if (e.kind == MessageKind::kRestorationExited) {
            ++exited;
            if (e.s && *e.s == "interrupted" && !e.a) {
                ++exited_interrupted_unmeasured;
            }
        }
    }
};

TEST(TraceMessagesSqpException, AThrowInTheRestorationPhaseClosesTheEntryAndFoldsItsWork) {
    Index thrown_cases = 0;
    for (const int hs : hs_numbers()) {
        for (const double scale : {1.0, -3.0, 10.0, 50.0}) {
            SCOPED_TRACE("hs" + std::to_string(hs) + " scale " + std::to_string(scale));
            const auto p = make_hs(hs);
            SqpOptions opts;
            opts.common.verbosity = Verbosity::kSilent;
            opts.common.max_iterations = 200;
            opts.advanced.max_restoration_entries = 4;
            SqpSolver driver(with_sqp_walk(opts));
            ExceptionTally tally;
            driver.attach_trace(&tally);
            Index sub_events = 0;
            bool fired = false;
            driver.set_iteration_callback(
                [&](const IterationEvent &e) {
                    if ((e.sqp ? e.sqp->depth : Index{0}) >= 1 && ++sub_events == 3) {
                        fired = true;
                        InjectedThrow t("injected in the phase");
                        t.id = 4242;
                        throw t;
                    }
                    return CallbackAction::kContinue;
                },
                kDefaultIterationPayload, CallbackScope::kIncludeRestoration);
            Vec x0 = p.model->start_point() * scale;
            try {
                driver.solve(hven::detail::problem_ref(*p.model), x0);
            } catch (const InjectedThrow &t) {
                ASSERT_TRUE(fired);
                EXPECT_STREQ("injected in the phase", t.what());
                EXPECT_EQ(4242, t.id) << "the original exception, not a copy or a wrapper";
                ++thrown_cases;
                EXPECT_EQ(tally.exited, tally.entered);
                EXPECT_GE(tally.entered, 1);
                EXPECT_EQ(1, tally.exited_interrupted_unmeasured);
                const SqpCounters &c = driver.last_result().counters;
                EXPECT_GE(c.restoration_iters, 1) << "the sub-solve's majors are folded";
                EXPECT_GE(c.factorizations, 2) << "and its factorizations";
                // Counts MEASURED excursions; this one never produced a restored point.
                EXPECT_EQ(tally.entered - 1, c.restoration_entries);
                continue;
            } catch (const std::exception &) {
                continue; // a model-side failure of this scan point, not the fixture
            }
        }
    }
    EXPECT_GE(thrown_cases, 1) << "premise: the scan throws inside a restoration phase";
}

} // namespace
} // namespace hven
