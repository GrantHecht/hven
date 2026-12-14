// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// M8 TR-E: the v1 READER FIXTURES. Three small streams written by JsonLinesTraceSink from
// hand-filled records, committed under tests/trace/golden/trace_v1/, so an outside reader (the
// hven-bench trace reader, schema/trace_v1.py) has golden lines to test against that this suite
// holds byte-exact:
//   ipm_complete.jsonl  solve.begin, two iter rows (one restoration), a message, solve.end
//   sqp_complete.jsonl  a depth-0 solve with a nested depth-1 sub-solve (begin, row, end) between
//   its rows ipm_aborted.jsonl   solve.begin and one iter row, no solve.end (an aborted solve,
//   schema 2.1)
// Every value is hand-filled and every double is exactly representable or a pinned literal, so no
// solver, MKL kernel or platform reaches a byte.
//
// TraceSchemaDoc.EveryKeyDocumented reads every key of the same three streams and fails when
// docs/trace-schema-v1.md does not name it (M8 final API round, O4). Its sibling
// TraceSchemaDoc.EveryCounterKeyDocumented does the same for the keys below `solve.end.counters`
// against docs/counters-reference.md, plus every live experimental counter of the registry.
//
// Regenerate (a DECLARED event: every outside reader's fixtures move with it):
//   HVEN_REGEN_GOLDENS=1 ./tests/trace/hven_trace_tests --gtest_filter='TraceV1Fixtures.*'

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <hven/core/solver_counters.h>
#include <hven/experimental/counter_list.h>
#include <hven/trace/json_lines_trace_sink.h>

#ifndef HVEN_TRACE_FIXTURE_DIR
#error "HVEN_TRACE_FIXTURE_DIR must be defined by tests/solver/CMakeLists.txt"
#endif
#ifndef HVEN_DOCS_DIR
#error "HVEN_DOCS_DIR must be defined by tests/trace/CMakeLists.txt"
#endif

namespace {

using namespace hven;

ProblemStatistics statistics() {
    ProblemStatistics st;
    st.variables = 4;
    st.free_variables = 1;
    st.lower_bounded_variables = 1;
    st.upper_bounded_variables = 1;
    st.boxed_variables = 1;
    st.fixed_variables = 0;
    st.constraints = 2;
    st.equality_rows = 1;
    st.lower_bounded_rows = 1;
    return st;
}

SolveBeginTraceEvent begin(TraceEngine engine) {
    SolveBeginTraceEvent e;
    e.engine = engine;
    e.statistics = statistics();
    e.optimality_tol = 1e-8;
    e.feasibility_tol = 1e-8;
    e.max_iterations = 50;
    if (engine == TraceEngine::kIpm) {
        e.ipm.emplace();
    } else {
        e.sqp.emplace();
    }
    return e;
}

IterationRecord ipm_row(Index iteration, bool restoration) {
    IterationRecord r;
    r.ipm.emplace();
    r.diagnostics.ipm.emplace();
    r.iteration = iteration;
    r.tier = restoration ? IterationTier::kRestoration : IterationTier::kBarrier;
    r.recovering = restoration;
    r.f = restoration ? 0.0 : 17.5;
    r.stationarity_caller = 0.5 / static_cast<double>(1 << iteration);
    r.feasibility_caller = 0.25;
    r.complementarity_caller = 0.125;
    // The engine's scaled units, as the convergence test reads them: the caller values times
    // the objective scale (8) for the two dual-scaled measures.
    r.stationarity = 8.0 * r.stationarity_caller;
    r.feasibility = r.feasibility_caller;
    r.complementarity = 8.0 * r.complementarity_caller;
    r.step_norm = 0.5;
    r.accepted = true;
    r.soc = false;
    r.watchdog = false;
    r.factorizations = 3 * (iteration + 1);
    r.ipm->mu = 0.1;
    r.diagnostics.ipm->mu_internal = 0.8; // mu times the objective scale (8)
    r.diagnostics.ipm->merit_penalty_1 = 0.0;
    r.diagnostics.ipm->merit_penalty_2 = 0.0;
    r.diagnostics.ipm->eval_exceptions = 0;
    r.ipm->alpha_primal = 1.0;
    r.ipm->alpha_dual = 0.5;
    return r;
}

IterationRecord sqp_row(Index iteration, int depth) {
    IterationRecord r;
    r.sqp.emplace();
    r.diagnostics.sqp.emplace();
    r.iteration = iteration;
    r.tier = IterationTier::kWalk;
    r.f = -2.5;
    r.stationarity_caller = 0.0625;
    r.feasibility_caller = 0.25;
    r.complementarity_caller = 0.125;
    r.stationarity = 4.0 * r.stationarity_caller;
    r.feasibility = 0.5 * r.feasibility_caller;
    r.complementarity = 4.0 * r.complementarity_caller;
    r.step_norm = 0.75;
    r.accepted = depth == 0;
    r.soc = false;
    r.watchdog = false;
    r.factorizations = 7 + iteration;
    r.sqp->depth = depth;
    r.diagnostics.sqp->mode = QpTraceMode::kWalk;
    r.sqp->trust_radius = 2.0;
    r.sqp->violation_l1 = 1.5;
    r.sqp->qp_solved = true;
    // 12b-2: a record an attempt reached carries every attempt member (absent only on a first
    // record), so the hand row states them: no elastic, nothing binding, an empty active set.
    r.sqp->elastic = false;
    r.sqp->trust_region_binding = false;
    r.sqp->step_limit_binding = false;
    r.sqp->active_set_size = 0;
    r.diagnostics.sqp->elastic_clamped = false;
    r.diagnostics.sqp->restoration_seed_used = false;
    r.diagnostics.sqp->active_set_delta = 0;
    r.diagnostics.sqp->weak_active_rows = 0;
    r.diagnostics.sqp->near_active_rows = 0;
    r.diagnostics.sqp->active_rows = 0;
    r.diagnostics.sqp->active_lower_sides = 0;
    r.diagnostics.sqp->active_upper_sides = 0;
    r.diagnostics.sqp->qp_minor_iterations_total = 0;
    r.diagnostics.sqp->qp_factorizations_total = 0;
    r.diagnostics.sqp->factorizations_delta = 0;
    if (depth == 0) {
        r.diagnostics.sqp->switching_ratio = 0.5; // R_k < 1: an h-type trial
    }
    return r;
}

std::string write_ipm_complete() {
    std::ostringstream os;
    JsonLinesTraceSink sink(os);
    sink.on_solve_begin(begin(TraceEngine::kIpm));
    const IterationRecord a = ipm_row(0, false);
    const IterationRecord b = ipm_row(1, true);
    sink.on_iter(IterTraceEvent{a});
    sink.on_iter(IterTraceEvent{b});
    MessageTraceEvent m;
    m.engine = TraceEngine::kIpm;
    m.kind = MessageKind::kSolverInitialized;
    m.severity = MessageSeverity::kNotice;
    sink.on_message(m);
    const IpmCounters counters{};
    SolveEndTraceEvent e;
    e.engine = TraceEngine::kIpm;
    e.status = SolveStatus::kOptimal;
    e.message = "converged to the requested tolerances";
    e.iterations = 2;
    e.f = 17.5;
    e.ipm.emplace();
    e.ipm->counters = &counters;
    sink.on_solve_end(e);
    return os.str();
}

SolveEndTraceEvent sqp_end(const SqpCounters &counters, double f) {
    SolveEndTraceEvent e;
    e.engine = TraceEngine::kSqp;
    e.status = SolveStatus::kOptimal;
    e.message = "converged to the requested tolerances";
    e.iterations = 2;
    e.f = f;
    e.sqp.emplace();
    e.sqp->counters = &counters;
    return e;
}

// A depth-0 solve whose second row comes from a nested (depth-1) restoration sub-solve: the nested
// begin/end carry the enclosing solve's `sid` and `depth` 1.
std::string write_sqp_complete() {
    std::ostringstream os;
    JsonLinesTraceSink sink(os);
    const SqpCounters counters{};
    sink.on_solve_begin(begin(TraceEngine::kSqp));
    const IterationRecord a = sqp_row(0, 0);
    const IterationRecord b = sqp_row(1, 1);
    const IterationRecord c = sqp_row(2, 0);
    sink.on_iter(IterTraceEvent{a});
    sink.on_solve_begin(begin(TraceEngine::kSqp));
    sink.on_iter(IterTraceEvent{b});
    sink.on_solve_end(sqp_end(counters, -2.0));
    sink.on_iter(IterTraceEvent{c});
    sink.on_solve_end(sqp_end(counters, -2.5));
    return os.str();
}

std::string write_ipm_aborted() {
    std::ostringstream os;
    JsonLinesTraceSink sink(os);
    sink.on_solve_begin(begin(TraceEngine::kIpm));
    const IterationRecord a = ipm_row(0, false);
    sink.on_iter(IterTraceEvent{a});
    return os.str();
}

void check(const char *file, const std::string &actual) {
    const std::filesystem::path path = std::filesystem::path(HVEN_TRACE_FIXTURE_DIR) / file;
    if (std::getenv("HVEN_REGEN_GOLDENS") != nullptr) {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out << actual;
        return;
    }
    std::ifstream in(path, std::ios::binary);
    ASSERT_TRUE(in) << "missing fixture " << path << " (regenerate with HVEN_REGEN_GOLDENS=1)";
    std::ostringstream expected;
    expected << in.rdbuf();
    // The fixtures are LF files; a Windows checkout with autocrlf hands them back with CRLF
    // line ends. Compare line-end-normalized so the byte contract is on the content.
    std::string want = expected.str();
    want.erase(std::remove(want.begin(), want.end(), '\r'), want.end());
    EXPECT_EQ(actual, want) << file;
}

TEST(TraceV1Fixtures, IpmCompleteStream) { check("ipm_complete.jsonl", write_ipm_complete()); }
TEST(TraceV1Fixtures, SqpCompleteStream) { check("sqp_complete.jsonl", write_sqp_complete()); }
TEST(TraceV1Fixtures, IpmAbortedStreamHasNoEnd) {
    const std::string s = write_ipm_aborted();
    EXPECT_EQ(s.find("solve.end"), std::string::npos);
    check("ipm_aborted.jsonl", s);
}

// --- the schema page names every key ---------------------------------------------------------

std::string read_doc(const char *name) {
    const std::filesystem::path path = std::filesystem::path(HVEN_DOCS_DIR) / name;
    std::ifstream in(path, std::ios::binary);
    EXPECT_TRUE(in) << "missing " << path;
    std::ostringstream text;
    text << in.rdbuf();
    // A Windows checkout may give a docs page CRLF line ends; the searches below are written with
    // '\n', so every '\r' is dropped and no page read here depends on the checkout's line ends.
    std::string bytes = text.str();
    bytes.erase(std::remove(bytes.begin(), bytes.end(), '\r'), bytes.end());
    return bytes;
}

struct KeyUse {
    std::string key;
    bool in_counters = false; ///< Somewhere below a `counters` object.
};

// Every object key of one JSON line, in order, with whether it sits below `counters`. A minimal
// scanner: the lines are the sink's own output (no whitespace, RFC 8259 escaping).
std::vector<KeyUse> keys_of(const std::string &line) {
    std::vector<KeyUse> out;
    std::vector<std::string> owners; // the key whose value each open container is
    std::string last_key;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (c == '"') {
            std::size_t j = i + 1;
            std::string s;
            while (j < line.size() && line[j] != '"') {
                if (line[j] == '\\') {
                    ++j;
                }
                s += line[j++];
            }
            if (j + 1 < line.size() && line[j + 1] == ':') {
                const bool below =
                    std::find(owners.begin(), owners.end(), "counters") != owners.end();
                out.push_back({s, below});
                last_key = s;
            }
            i = j;
        } else if (c == '{' || c == '[') {
            owners.push_back(last_key);
            last_key.clear();
        } else if (c == '}' || c == ']') {
            owners.pop_back();
        }
    }
    return out;
}

// docs/trace-schema-v1.md is the schema: every key the three golden streams write is named on it in
// backticks in sections 1-5 (the record definitions). One exemption: the keys BELOW
// `solve.end.counters` (the object itself is named). That tree is generated from the counter field
// tables (HVEN_IPM_COUNTERS_FIELDS, ...), is an extensible region of the schema (section 6.1), and
// its keys are the counters' own names, documented with the counters (docs/counters-reference.md),
// not on this page.
TEST(TraceSchemaDoc, EveryKeyDocumented) {
    // Sections 1-5 only: the freeze table (6) and the v0 map (7) name keys as history, so a key
    // dropped from its record's section must not pass on a change-table mention.
    const std::string page = read_doc("trace-schema-v1.md");
    const std::size_t freeze = page.find("\n## 6. Freeze table");
    ASSERT_NE(freeze, std::string::npos) << "docs/trace-schema-v1.md has no section 6";
    const std::string schema = page.substr(0, freeze);
    std::set<std::string> missing;
    std::size_t checked = 0;
    for (const std::string &stream :
         {write_ipm_complete(), write_sqp_complete(), write_ipm_aborted()}) {
        std::istringstream lines(stream);
        std::string line;
        while (std::getline(lines, line)) {
            for (const KeyUse &k : keys_of(line)) {
                if (k.in_counters) {
                    continue;
                }
                ++checked;
                if (schema.find("`" + k.key + "`") == std::string::npos) {
                    missing.insert(k.key);
                }
            }
        }
    }
    EXPECT_GT(checked, 300U) << "the scanner found too few keys";
    for (const std::string &k : missing) {
        ADD_FAILURE() << "trace key `" << k << "` is not named in docs/trace-schema-v1.md";
    }
}

// The keys below `solve.end.counters`, as dotted paths relative to `counters` (`major_iters`,
// `diagnostics.ssn.ssn_iters`, `diagnostics.experimental.qp.witness_reads`), leaves only: a key
// whose value is an object (`diagnostics`, `ssn`, ...) is a container, not a counter.
std::vector<std::string> counter_paths_of(const std::string &line) {
    std::vector<std::string> out;
    std::vector<std::string> owners;
    std::string last_key;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (c == '"') {
            std::size_t j = i + 1;
            std::string s;
            while (j < line.size() && line[j] != '"') {
                if (line[j] == '\\') {
                    ++j;
                }
                s += line[j++];
            }
            if (j + 1 < line.size() && line[j + 1] == ':') {
                const auto at = std::find(owners.begin(), owners.end(), "counters");
                const bool container = j + 2 < line.size() && line[j + 2] == '{';
                if (at != owners.end() && !container) {
                    std::string path;
                    for (auto o = at + 1; o != owners.end(); ++o) {
                        path += *o + ".";
                    }
                    out.push_back(path + s);
                }
                last_key = s;
            }
            i = j;
        } else if (c == '{' || c == '[') {
            owners.push_back(last_key);
            last_key.clear();
        } else if (c == '}' || c == ']') {
            owners.pop_back();
        }
    }
    return out;
}

// The counters subtree is exempt from EveryKeyDocumented (above) because its keys are documented
// on docs/counters-reference.md, one `### \`<path>\`` entry per counter, generated from the same
// field tables the sink writes the subtree from. This holds the reference to the sink: every key
// the three golden streams write below `counters`, and every live experimental counter of the
// registry (the goldens write none: only written experimental counters are emitted), must have
// its entry.
TEST(TraceSchemaDoc, EveryCounterKeyDocumented) {
    const std::string page = read_doc("counters-reference.md");
    std::set<std::string> missing;
    std::size_t checked = 0;
    for (const std::string &stream :
         {write_ipm_complete(), write_sqp_complete(), write_ipm_aborted()}) {
        std::istringstream lines(stream);
        std::string line;
        while (std::getline(lines, line)) {
            for (const std::string &path : counter_paths_of(line)) {
                ++checked;
                if (page.find("\n### `" + path + "`\n") == std::string::npos) {
                    missing.insert(path);
                }
            }
        }
    }
    EXPECT_GT(checked, 200U) << "the scanner found too few counter keys";
#define HVEN_TEST_EXPERIMENTAL_COUNTER(T, i, n)                                                    \
    ++checked;                                                                                     \
    if (page.find(std::string("\n### `diagnostics.experimental.") + (n) + "`\n") ==                \
        std::string::npos) {                                                                       \
        missing.insert(std::string("diagnostics.experimental.") + (n));                            \
    }
    HVEN_EXPERIMENTAL_COUNTER_KEYS(HVEN_TEST_EXPERIMENTAL_COUNTER)
#undef HVEN_TEST_EXPERIMENTAL_COUNTER
    for (const std::string &k : missing) {
        ADD_FAILURE() << "counter key `" << k << "` has no entry in docs/counters-reference.md";
    }
}

} // namespace
