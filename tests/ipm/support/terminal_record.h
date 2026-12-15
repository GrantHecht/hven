// The interior-point TERMINAL RECORD's carriers, captured together (12b-3). A step attempt
// that ENDS a phase -- an uncorrectable factorization, one that left no numerics, a trial
// ladder no point of which could be evaluated -- is on one more record at the same point,
// on every carrier (history, trace line, callback event), and outside the counted
// iterations. These helpers run one solve with a sink and a callback attached, and one with
// neither, and check the rule every such exit keeps; each test adds the facts of its own
// failing attempt.
#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <vector>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/ipm/ipm_solver.h>
#include <hven/solver/iteration_record.h>
#include <hven/trace/trace.h>

#include "solver/support/iteration_record_eq.h"

namespace hven::test {

/// One callback event's record-shaped members, copied out (the event's views die with it).
struct TerminalEventCopy {
    Index iteration = 0;
    std::optional<double> step_norm;
    std::optional<IpmIterationInfo> ipm;
    Eigen::VectorXd x;
    double stationarity = 0.0;
};

struct TerminalCarriers {
    IpmResult result;
    std::vector<IterationRecord> lines; ///< every `iter` line's record, in order
    std::vector<TerminalEventCopy> events;
};

class TerminalLineSink final : public TraceSink {
  public:
    explicit TerminalLineSink(std::vector<IterationRecord> &lines) : lines_(lines) {}
    void on_iter(const IterTraceEvent &event) override { lines_.push_back(event.record); }

  private:
    std::vector<IterationRecord> &lines_;
};

/// `solve(engine)` with a sink and a vectors+diagnostics callback attached. The callback answers
/// `on_terminal` (default kStop -- the action must be ignored) on an event that repeats the
/// previous event's iteration in the same phase, kContinue otherwise.
inline TerminalCarriers solve_with_carriers(IpmSolver &engine,
                                            const std::function<IpmResult(IpmSolver &)> &solve,
                                            CallbackAction on_terminal = CallbackAction::kStop) {
    TerminalCarriers c;
    TerminalLineSink sink(c.lines);
    engine.attach_trace(&sink);
    engine.set_iteration_callback(
        [&c, on_terminal](const IterationEvent &e) {
            // The same iteration of the same phase: the terminal record's event.
            const bool repeats = !c.events.empty() && c.events.back().iteration == e.iteration &&
                                 c.events.back().ipm.has_value() && e.ipm.has_value() &&
                                 c.events.back().ipm->phase == e.ipm->phase;
            c.events.push_back(
                TerminalEventCopy{e.iteration, e.step_norm, e.ipm, e.x, e.stationarity});
            return repeats ? on_terminal : CallbackAction::kContinue;
        },
        IterationPayload::kVectors | IterationPayload::kDiagnostics);
    c.result = solve(engine);
    engine.attach_trace(nullptr);
    engine.clear_iteration_callback();
    return c;
}

/// The rule: one record per counted iteration plus the terminal one; it is the same record on
/// all three carriers; it sits at the previous record's point with the previous record's state;
/// and the history does not depend on what is attached.
inline void expect_terminal_record(const TerminalCarriers &c, const IpmResult &bare) {
    const std::vector<IterationRecord> &h = c.result.history;
    ASSERT_GE(h.size(), 2U);
    EXPECT_EQ(static_cast<Index>(h.size()), c.result.iterations + 1)
        << "the counted records plus the terminal one; `iterations` does not see it";
    ASSERT_EQ(c.lines.size(), h.size()) << "one trace line per record, the terminal one included";
    ASSERT_EQ(c.events.size(), h.size()) << "one event per record, the terminal one included";
    for (std::size_t k = 0; k < h.size(); ++k) {
        SCOPED_TRACE("record " + std::to_string(k));
        EXPECT_TRUE(same_record(c.lines[k], h[k])) << "trace line == history record";
        EXPECT_EQ(c.events[k].iteration, h[k].iteration);
        EXPECT_TRUE(same_value(c.events[k].step_norm, h[k].step_norm));
        EXPECT_TRUE(same_block(c.events[k].ipm, h[k].ipm)) << "event == history record";
    }
    const IterationRecord &last = h.back();
    const IterationRecord &before = h[h.size() - 2];
    EXPECT_EQ(last.iteration, before.iteration) << "the same point";
    EXPECT_EQ(c.events.back().x, c.events[c.events.size() - 2].x) << "the same point";
    EXPECT_TRUE(
        same_value(c.events.back().stationarity, c.events[c.events.size() - 2].stationarity));
    // The state does not move.
    EXPECT_TRUE(same_value(last.f, before.f));
    EXPECT_TRUE(same_value(last.stationarity, before.stationarity));
    EXPECT_TRUE(same_value(last.feasibility, before.feasibility));
    EXPECT_TRUE(same_value(last.complementarity, before.complementarity));
    EXPECT_EQ(last.recovering, before.recovering);
    EXPECT_EQ(last.factorizations, before.factorizations);
    ASSERT_TRUE(last.ipm.has_value() && before.ipm.has_value());
    EXPECT_TRUE(same_value(last.ipm->mu, before.ipm->mu));
    EXPECT_NE(last.accepted, std::optional<bool>(true)) << "the attempt ended the phase";
    // Attached or not, the same history (the terminal record's callback action was ignored:
    // the bare solve had no callback to stop it).
    EXPECT_EQ(c.result.status, bare.status);
    EXPECT_EQ(c.result.stop_reason, bare.stop_reason);
    EXPECT_EQ(c.result.iterations, bare.iterations);
    ASSERT_EQ(bare.history.size(), h.size());
    for (std::size_t k = 0; k < h.size(); ++k) {
        EXPECT_TRUE(same_record(bare.history[k], h[k])) << "record " << k;
    }
}

} // namespace hven::test
