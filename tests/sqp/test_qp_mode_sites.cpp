// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_qp_mode_sites.cpp -- `qp.mode`'s `site` key.
//
// TWO FAMILIES, and they hold each other up.
//
//   (i)  THE COUNT IDENTITIES. Every kernel call site in the SQP driver writes
//        a `qp.mode` line, so the stream partitioned by `site` reconciles
//        against the counters that price those invocations.
//
//        `run_elastic_ladder`'s climb is the reason: its length is not known in
//        advance, so it is priced by `elastic_activations + elastic_escalations`
//        rather than by majors.
//
//   (ii) THE SOURCE SCAN. The list in (i) is complete only while the driver's
//        call sites are the ones it names, and nothing in the type system says
//        so.
//
//        The scan reads the SQP driver's files under src/sqp and requires
//        every `QpEngine::solve` / SSN `solve` / `refine_on_face` invocation
//        in them to be covered by a nearby emit or by an explicit `// trace:`
//        marker.
//
//        A site added later then fails this test rather than going silently
//        unrepresented. Precedent: tests/core/test_layering.cpp.

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/trace/json_lines_trace_sink.h>

#include "model/support/hs_problems.h"
#include "support/sqp_driver_sources.h"
#include "support/sqp_walk.h"

#ifndef HVEN_SRC_ROOT
#error "HVEN_SRC_ROOT must be defined by tests/sqp/CMakeLists.txt"
#endif

namespace hven {
namespace {

using ::hven::test_support::HsProblem;
using ::hven::test_support::make_hs;
using ::hven::test_support::read_sqp_driver_files;
using ::hven::test_support::sqp_driver_file_names;

// ===========================================================================
// (i) THE COUNT IDENTITIES
// ===========================================================================

std::vector<std::string> split_lines(const std::string &s) {
    std::vector<std::string> out;
    std::istringstream in(s);
    std::string line;
    while (std::getline(in, line)) {
        out.push_back(line);
    }
    return out;
}

/// The `site` token of every `qp.mode` line, counted. Deliberately textual: the
/// pin is on the SERIALIZED stream, which is what a reader of the artifact gets.
std::map<std::string, Index> site_census(const std::string &stream) {
    std::map<std::string, Index> out;
    for (const std::string &l : split_lines(stream)) {
        if (l.find("\"ev\":\"qp.mode\"") == std::string::npos) {
            continue;
        }
        const auto k = l.find("\"site\":\"");
        if (k == std::string::npos) {
            ++out["MISSING"];
            continue;
        }
        const auto b = k + 8;
        const auto e = l.find('"', b);
        ++out[l.substr(b, e - b)];
    }
    return out;
}

Index at(const std::map<std::string, Index> &m, const char *k) {
    const auto it = m.find(k);
    return it == m.end() ? Index{0} : it->second;
}

/// One traced solve of an HS cell, returned as its site census beside the
/// counters the identities are written against.
struct SiteRun {
    std::map<std::string, Index> sites;
    SqpCounters counters;
    Index unfired_entries = 0;
    std::size_t majors_with_a_qp = 0;
};

SiteRun run_cell(int hs, QpMode mode) {
    SqpOptions opts = hven::test_support::with_sqp_walk();
    opts.qp_mode = mode;
    opts.common.max_iterations = 60;
    const HsProblem p = make_hs(hs);
    SqpSolver driver(opts);
    std::ostringstream os;
    JsonLinesTraceSink json(os);
    driver.attach_trace(&json);
    const SqpResult sol =
        driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());

    SiteRun r;
    r.sites = site_census(os.str());
    r.counters = sol.counters;
    for (const std::string &l : split_lines(os.str())) {
        if (l.find("\"ev\":\"fallback.verdict\"") != std::string::npos &&
            l.find("\"verdict\":\"unfired\"") != std::string::npos) {
            ++r.unfired_entries;
        }
    }
    // COUNTED FROM THE STREAM, not from `sol.history`: the restoration
    // sub-solve's rows are in the stream at depth 1 and its dispatch lines are
    // too, while the parent's `history` carries neither.
    for (const std::string &l : split_lines(os.str())) {
        if (l.find("\"ev\":\"iter\"") != std::string::npos &&
            l.find("\"qp_solved\":true") != std::string::npos) {
            ++r.majors_with_a_qp;
        }
    }
    return r;
}

/// THE FIVE IDENTITIES, checked on one cell. Each site's line count equals the
/// counter that PRICES those invocations, and the whole stream is compared
/// against the solve's FOLDED counters -- the restoration sub-solve's lines are
/// in the stream (at depth 1) and its `elastic_*`/`soc_steps` are in the fold,
/// so the two sides describe the same population.
void expect_site_identities(const SiteRun &r) {
    EXPECT_EQ(at(r.sites, "MISSING"), 0) << "every qp.mode line carries a site key";

    // `run_elastic_ladder` walks the elastic QP ONCE PER RUNG: one walk per
    // activation, plus one more per escalation. This is the identity the
    // unbounded climb makes necessary -- no per-major count can stand in.
    EXPECT_EQ(at(r.sites, "elastic_rung"),
              r.counters.elastic_activations + r.counters.diagnostics.elastic_escalations)
        << "elastic_rung == elastic_activations + elastic_escalations";

    // The fallback returns the cold walk on exactly two branches: an entry
    // whose evidence never FIRED, and a rung A the engine declined.
    EXPECT_EQ(at(r.sites, "fallback_rung_b"),
              r.unfired_entries + r.counters.diagnostics.ipqp_fallback_rung_b)
        << "fallback_rung_b == unfired entries + ipqp_fallback_rung_b";

    // The warm grade runs once per subproblem the routing chain sends it, and
    // `ipqp_to_ssn` is incremented beside that line (a stopped grade writes neither).
    EXPECT_EQ(at(r.sites, "ssn_warm_grade"), r.counters.diagnostics.ipqp.ipqp_to_ssn)
        << "ssn_warm_grade == ipqp_to_ssn";

    // One walk per correction ATTEMPT, which is what soc_steps counts.
    EXPECT_EQ(at(r.sites, "soc_resolve"), r.counters.soc_steps) << "soc_resolve == soc_steps";

    // One walk per cap RETRY. Exact, and identically 0 == 0 on every
    // cell in the table below, which all run at `qp_iteration_limit_retry`'s default of
    // false: the NON-VACUOUS reading of this site lives with the lever, in
    // tests/sqp/test_qp_cap_levers.cpp, where a capped fixture turns it on.
    EXPECT_EQ(at(r.sites, "cap_retry"), r.counters.diagnostics.qp_cap_retries)
        << "cap_retry == qp_cap_retries";

    // THE DISPATCH SITE IS BOUNDED, NOT EXACT, and the bound is the reading: a
    // major that solves a QP writes at least its own arm's line, and at most two
    // -- the handing arm's and the walk's, when an arm hands off.
    const Index majors = static_cast<Index>(r.majors_with_a_qp);
    EXPECT_GE(at(r.sites, "dispatch"), majors) << "one dispatch line per major that solved a QP";
    EXPECT_LE(at(r.sites, "dispatch"), 2 * majors) << "at most the handing arm's and the walk's";
}

/// One cell of the table below: the solve, and the ONE site it is here to make
/// non-vacuous. `nullptr` means "no non-dispatch site fires here", which is
/// itself a reading -- the baseline a walk cell writes.
struct Cell {
    int hs;
    QpMode mode;
    const char *exercises;
};

TEST(QpModeSites, EveryKernelInvocationIsAccountedForBySite) {
    // OBSERVED, MKL/Linux, both configs. The IDENTITIES are asserted; the
    // per-cell `exercises` column is the NON-VACUITY premise, so a cell that
    // stops reaching its site fails here rather than passing 0 == 0.
    const std::vector<Cell> cells{
        {24, QpMode::kWalk, nullptr}, // the baseline: dispatch and nothing else
        {33, QpMode::kSsn, nullptr},  // the same, through the SSN arm
        {11, QpMode::kIpqp, "elastic_rung"},
        {10, QpMode::kSsn, "elastic_rung"}, // a LONG climb (48 escalations)
        // HS15's `fallback_rung_b` premise RETIRED (declared) with the proximal EQP:
        // the polished QP answers solve this subproblem, so the cell no longer reaches the
        // certified fallback's rung B at all and `at(r.sites, "fallback_rung_b")` reads
        // 0. The cell STAYS in the table without a required site -- the site identities
        // `expect_site_identities` checks still run on it, which is the other half of
        // this test -- and the site itself keeps its own required cell in HS38 below,
        // the natural-stall one, which is unmoved.
        {15, QpMode::kIpqp, nullptr},
        {27, QpMode::kIpqp, "ssn_warm_grade"},  // three sites on one cell
        {45, QpMode::kIpqp, "ssn_warm_grade"},  // the grade three times over
        {38, QpMode::kIpqp, "fallback_rung_b"}, // the natural-stall cell
        {77, QpMode::kWalk, "soc_resolve"},     // the battery's own SOC cell
    };

    std::map<std::string, Index> seen;
    for (const Cell &c : cells) {
        SCOPED_TRACE("HS" + std::to_string(c.hs) + " mode " +
                     std::to_string(static_cast<int>(c.mode)));
        const SiteRun r = run_cell(c.hs, c.mode);
        expect_site_identities(r);
        if (c.exercises != nullptr) {
            EXPECT_GT(at(r.sites, c.exercises), 0) << "this cell's own reason for being here";
        }
        for (const auto &kv : r.sites) {
            seen[kv.first] += kv.second;
        }
    }

    // AND EVERY SPELLING REACHED A REAL STREAM. The enum has five values; a
    // table that never exercises one would leave its string unproven, which is
    // exactly how `"unknown"` reaches an artifact.
    for (const char *site :
         {"dispatch", "ssn_warm_grade", "fallback_rung_b", "elastic_rung", "soc_resolve"}) {
        EXPECT_GT(at(seen, site), 0) << "no cell in the table exercises site " << site;
    }
    EXPECT_EQ(at(seen, "unknown"), 0) << "an unspelled QpModeSite enumerator reached the stream";
}

TEST(QpModeSites, TheLadderRungCountIsTheClimbAndNotTheMajorCount) {
    // THE IDENTITY THAT MAKES THE `site` KEY NECESSARY, isolated. HS10 at kSsn
    // runs 8 ladders over 14 majors and climbs 48 rungs between them.
    //
    // So no per-major reading can reconcile the walk invocations this solve
    // made -- only `elastic_activations + elastic_escalations` can.
    const SiteRun r = run_cell(10, QpMode::kSsn);
    ASSERT_GT(r.counters.diagnostics.elastic_escalations, r.counters.elastic_activations)
        << "fixture premise: the climb is longer than the number of ladders";
    EXPECT_EQ(at(r.sites, "elastic_rung"),
              r.counters.elastic_activations + r.counters.diagnostics.elastic_escalations);
    EXPECT_GT(at(r.sites, "elastic_rung"), at(r.sites, "dispatch"))
        << "and it outnumbers the dispatch lines, which is the whole point";
}

// ===========================================================================
// (ii) THE SOURCE SCAN
// ===========================================================================
//
// WHY IT EXISTS. The per-site list above is complete only while the driver's
// kernel call sites are the ones it names. Nothing in the type system says so.
//
// A new `engine_.solve(...)` compiles, passes every other test, and writes no
// `qp.mode` line -- leaving the schema document quietly wrong about what the
// stream reconciles against. This test is the thing that fails.
//
// THE RULE IS COUNT-MATCHED PAIRING IN FILE ORDER, not "some emit nearby".
// Between one EMITTING kernel call site and the next
// there is EXACTLY ONE `qp.mode` emit.
//
// So every emit is consumed by exactly one call, and a call that borrows its
// neighbour's emit fails.
//
// A SITE MARKED SILENT IS TRANSPARENT to that count: it consumes no emit, which
// is what "silent" means. The kSsn arm needs this -- its own emit is written at
// the end of the arm, past two `refine_on_face` calls silent by kind.
//
// It is no loophole: a bare call carries no marker, so it becomes an EMITTING
// site and must find an emit of its own.
//
// THREE NEGATIVE PROBES earlier rules ACCEPTED and this one rejects. Each was
// run against a mutated copy of the driver and each now fails; no mutant is
// committed.
//
//   (a) A SECOND BARE CALL. Insert `(void)engine.solve(qp, overrides);` on the
//       line after `certified_feasibility_fallback`'s unfired-path walk.
//
//       The old rule PASSED it: the emit two lines below was inside its 20-line
//       window and covered both calls.
//
//       The new rule sees two EMITTING sites with ZERO emits between the first
//       and the second, and fails naming the FIRST -- "sqp_solver.cpp:1169:
//       expected exactly 1 qp.mode emit ... found 0".
//
//   (b) AN EMPTY MARKER. Truncate one silent marker to
//       `// trace: qp.mode silent --`.
//
//       The old rule matched the prefix and ACCEPTED it, so the call it covered
//       vanished from the check.
//
//       A reason must now carry at least `kMinReason` non-space characters, so
//       the truncated line is not a marker.
//
//       It fails TWICE: the malformed check names the line, and the pairing then
//       reports its call site ("sqp_solver.cpp:4131: ... found 0") as uncovered.
//
//   (c) A CALL SHARING A MARKER'S WINDOW. Plant
//       `const QpSolution extra = engine_.solve(qp, ipqp_overrides);` ONE line
//       below the marked `refine_on_face` at :4132.
//
//       That is three lines below the marker itself, so inside `kMarkerBefore`.
//       An earlier version PASSED it at one and at two lines below, with the silent
//       list still printing (4).
//
//       The upward search bound the SAME marker to both calls, so both dropped
//       out of the pairing; only at five lines below -- outside the window --
//       did it fail.
//
//       The binding is now ONE-TO-ONE: the marker is consumed by its nearest
//       site below (the refine call), so the planted call is unclaimed and
//       therefore EMITTING.
//
//       All three offsets now fail alike, with "sqp_solver.cpp:4133: expected
//       exactly 1 qp.mode emit ... found 0".
//
// WHAT IT DELIBERATELY DOES NOT DO. It does not parse C++. It reads LINES, skips
// comment lines when looking for invocations, and asks one counting question per
// call site.
//
// THREE LIMITS OF THAT, stated rather than discovered:
//
//   1. A SHAPE MATCHER SEES ONLY THE SHAPES IT KNOWS. A kernel reached through a
//      wrapper whose call does not read `.solve(` / `->solve(` /
//      `.refine_on_face(` is invisible here.
//
//   2. THE COUNT IS TEXTUAL, NOT DYNAMIC. The kIpqp arm's single written emit
//      (inside `emit_ipqp_route_and_mode`) fires once per ROUTE at run time, so
//      the scan sees one emit and family (i) checks the per-route count.
//
//   3. THE COMMENT SKIP IS PER LINE, NOT PER TOKEN. `is_call_line` and
//      `is_emit_call` skip only FULL-line comments, so a trailing comment on a
//      code line that names an emit helper counts as an emit.
//
//      And `is_emit_call`'s `"void "` test is a HEURISTIC for "this is a
//      definition" that a future call could trip.
//
// A NEW MARKER IS A THING TO QUESTION, not to accept: it says a kernel runs and
// writes nothing. The test PRINTS every marker with its reason so a reviewer
// sees the whole silent list without opening the driver.

/// A maximal run of consecutive call LINES that form one invocation expression.
///
/// The run extends only across a line that does NOT end in `;` -- the walk
/// dispatch's four-armed ternary is one site spread over four lines, while a
/// second statement beside an existing call is its own site, which is exactly
/// what probe (a) turns on.
struct CallSite {
    int first = 0; // 1-based
    int last = 0;
    std::string text; // the first line, for the failure message
};

struct Marker {
    int line = 0;
    std::string reason;
};

struct DriverSource {
    std::string name;
    std::vector<std::string> lines;
};

std::vector<DriverSource> read_driver_source() {
    std::vector<DriverSource> out;
    for (const auto &file : read_sqp_driver_files(HVEN_SRC_ROOT)) {
        DriverSource source;
        source.name = file.name;
        std::istringstream in(file.text);
        for (std::string l; std::getline(in, l);) {
            source.lines.push_back(l);
        }
        out.push_back(std::move(source));
    }
    return out;
}

bool is_comment_line(const std::string &l) {
    const auto first = l.find_first_not_of(" \t");
    return first != std::string::npos && l.compare(first, 2, "//") == 0;
}

std::string rstrip(const std::string &l) {
    const auto e = l.find_last_not_of(" \t\r");
    return e == std::string::npos ? std::string() : l.substr(0, e + 1);
}

/// A KERNEL INVOCATION LINE, matched by SHAPE rather than by a receiver list:
/// any `.solve(` / `->solve(` / `.refine_on_face(` / `->refine_on_face(` in a
/// code line. Matching by shape is the fail-safe direction -- a call through a
/// receiver nobody anticipated is CAUGHT rather than missed.
///
/// BOTH SPELLINGS OF EACH, and that is load-bearing rather than tidy: an earlier change
/// moved `engine_` behind a unique_ptr, so four `engine_.refine_on_face(`
/// lines became `engine_->refine_on_face(` and this scan silently lost them --
/// caught by the >= 10 floor probe below, which is exactly the probe's job.
///
/// ONE EXCLUSION, and it is by kind: `sub.solve(...)` is the restoration
/// sub-driver, a whole nested SQP solve that writes its own stream at depth 1
/// (its own dispatch lines included), not a kernel this driver dispatches to.
bool is_call_line(const std::string &l) {
    if (is_comment_line(l)) {
        return false;
    }
    const bool call = l.find(".solve(") != std::string::npos ||
                      l.find("->solve(") != std::string::npos ||
                      l.find(".refine_on_face(") != std::string::npos ||
                      l.find("->refine_on_face(") != std::string::npos;
    return call && l.find("sub.solve(") == std::string::npos;
}

/// AN EMIT **CALL**, not the emit helper's own definition. Without this the
/// count would treat `void emit_qp_mode_line(...) {` as an emit -- proven by
/// mutation before the fix, when a bare call planted beside an emit helper's
/// definition passed.
bool is_emit_call(const std::string &l) {
    if (is_comment_line(l)) {
        return false;
    }
    if (l.find("emit_qp_mode_line(") == std::string::npos) {
        return false;
    }
    return l.find("void ") == std::string::npos; // a definition, not a call
}

/// THE ONE SANCTIONED MARKER FORM: `// trace: qp.mode silent -- <reason>`, with
/// at least `kMinReason` non-space characters of reason. An empty or
/// whitespace-only reason is NOT a marker -- probe (b).
constexpr std::size_t kMinReason = 3;
constexpr std::string_view kMarkerPrefix = "// trace: qp.mode silent --";

/// Does this line CLAIM to be a marker? Any `// trace:` line does, which is what
/// makes a malformed one a loud failure rather than a silent non-match.
bool claims_to_be_marker(const std::string &l) { return l.find("// trace:") != std::string::npos; }

/// The reason text, or empty when the line is not a well-formed marker.
std::string marker_reason(const std::string &l) {
    const auto p = l.find(kMarkerPrefix);
    if (p == std::string::npos) {
        return {};
    }
    std::string r = rstrip(l.substr(p + kMarkerPrefix.size()));
    const auto b = r.find_first_not_of(" \t");
    if (b == std::string::npos) {
        return {};
    }
    r = r.substr(b);
    return r.size() >= kMinReason ? r : std::string();
}

std::vector<CallSite> call_sites(const std::vector<std::string> &lines) {
    std::vector<CallSite> out;
    for (std::size_t i = 0; i < lines.size();) {
        if (!is_call_line(lines[i])) {
            ++i;
            continue;
        }
        CallSite s;
        s.first = static_cast<int>(i) + 1;
        s.text = lines[i];
        std::size_t j = i;
        // Extend across a continuation only: a line ending in `;` closes the
        // statement, so the next call is a site of its own.
        while (!rstrip(lines[j]).ends_with(';') && j + 1 < lines.size() &&
               is_call_line(lines[j + 1])) {
            ++j;
        }
        s.last = static_cast<int>(j) + 1;
        out.push_back(s);
        i = j + 1;
    }
    return out;
}

/// Every well-formed marker in the file, with wrapped reasons joined so the
/// printed list is worth reading, and every line that CLAIMS to be a marker
/// without being one.
struct MarkerScan {
    std::vector<Marker> markers;
    std::vector<std::string> malformed;
};

MarkerScan scan_markers(const std::vector<std::string> &lines) {
    MarkerScan out;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::string r = marker_reason(lines[i]);
        if (r.empty()) {
            if (claims_to_be_marker(lines[i])) {
                out.malformed.push_back(std::to_string(i + 1) + ": " + lines[i]);
            }
            continue;
        }
        Marker m{static_cast<int>(i) + 1, r};
        for (std::size_t j = i + 1;
             j < lines.size() && is_comment_line(lines[j]) && marker_reason(lines[j]).empty() &&
             !claims_to_be_marker(lines[j]);
             ++j) {
            const std::string t = rstrip(lines[j]);
            const std::string body = t.substr(t.find("//") + 2);
            const auto nb = body.find_first_not_of(" \t");
            if (nb == std::string::npos) {
                break;
            }
            m.reason += " " + body.substr(nb);
        }
        out.markers.push_back(m);
    }
    return out;
}

/// How far ABOVE a call site's first line a marker binds to it.
constexpr int kMarkerBefore = 4;

/// The one-to-one marker-to-site binding, built ONCE for the whole file.
///
/// ONE MARKER, ONE SITE. The first version searched UPWARD
/// from each call independently, so two calls within `kMarkerBefore` lines of
/// the same marker BOTH bound to it and both dropped out of the pairing -- the
/// borrow-your-neighbour's-emit hole reappearing on the marker arm. Probe (c)
/// is that mutation.
///
/// The search now runs DOWNWARD from each marker, in file order, and the marker
/// is CONSUMED by the nearest unclaimed site below it. A second call in the same
/// window is unclaimed, therefore EMITTING, and must pair with an emit of its
/// own.
struct MarkerBinding {
    /// Per call site: the line of the marker that claimed it, or -1.
    std::vector<int> marker_of_site;
    /// Markers that claimed no site -- decoration that has drifted from the call
    /// it once explained.
    std::vector<Marker> orphans;
};

MarkerBinding bind_markers(const std::vector<CallSite> &sites, const std::vector<Marker> &markers) {
    MarkerBinding b;
    b.marker_of_site.assign(sites.size(), -1);
    for (const Marker &m : markers) {
        bool claimed = false;
        for (std::size_t k = 0; k < sites.size() && !claimed; ++k) {
            if (b.marker_of_site[k] >= 0 || sites[k].first <= m.line ||
                sites[k].first - m.line > kMarkerBefore) {
                continue;
            }
            b.marker_of_site[k] = m.line; // the NEAREST unclaimed site wins
            claimed = true;
        }
        if (!claimed) {
            b.orphans.push_back(m);
        }
    }
    return b;
}

TEST(QpModeSiteScan, TheScanActuallyReadsTheDriverAndFindsItsKernelCalls) {
    // THE VACUOUS-PASS GUARD, and it comes first for the reason
    // tests/core/test_layering.cpp's does: a wrong path, a renamed file or
    // a missing definition would make the rule below check nothing and pass.
    for (const std::string &name : sqp_driver_file_names()) {
        const std::filesystem::path path = std::filesystem::path(HVEN_SRC_ROOT) / "sqp" / name;
        ASSERT_TRUE(std::filesystem::is_regular_file(path))
            << "HVEN_SRC_ROOT does not name a driver file: " << path;
    }

    const std::vector<DriverSource> files = read_driver_source();
    std::size_t total_lines = 0;
    std::size_t total_sites = 0;
    Index total_emits = 0;
    std::size_t total_markers = 0;
    std::string report;
    std::string listing;
    std::string orphan_report;
    for (const DriverSource &file : files) {
        total_lines += file.lines.size();
        const std::vector<CallSite> sites = call_sites(file.lines);
        total_sites += sites.size();
        for (const std::string &l : file.lines) {
            total_emits += is_emit_call(l) ? 1 : 0;
        }
        const MarkerScan ms = scan_markers(file.lines);
        total_markers += ms.markers.size();
        for (const std::string &m : ms.malformed) {
            report += "\n  " + file.name + ":" + m;
        }
        for (const Marker &m : ms.markers) {
            listing += "\n  " + file.name + ":" + std::to_string(m.line) + "  " + m.reason;
        }
        const MarkerBinding binding = bind_markers(sites, ms.markers);
        for (const Marker &m : binding.orphans) {
            orphan_report += "\n  " + file.name + ":" + std::to_string(m.line) + "  " + m.reason;
        }
    }
    ASSERT_GT(total_lines, 1000u) << "the driver is far shorter than it should be";

    EXPECT_GE(total_sites, 10u) << "the scan found only " << total_sites
                                << " kernel call sites in the driver, which means the reader is "
                                   "broken, not that the driver stopped solving QPs";
    EXPECT_GE(total_emits, 5) << "no qp.mode emits found -- the pairing rule would be vacuous";

    // BOTH COVERAGE KINDS MUST BE IN USE, or a rule that only ever sees one of
    // them is not the rule this file claims to enforce.
    EXPECT_GE(total_markers, 4u) << "no silent markers found -- that arm of the rule is dead";

    // AND NO LINE MAY CLAIM TO BE A MARKER WITHOUT BEING ONE. An empty or
    // truncated reason is the second blind spot the fix closed (probe (b)):
    // it must fail here rather than quietly covering a call site.
    EXPECT_TRUE(report.empty())
        << "a silent marker must read `// trace: qp.mode silent -- <reason>` with at least "
        << kMinReason
        << " characters of reason. These lines claim to be markers and are not, so the call "
           "sites they were meant to cover are UNCOVERED:"
        << report;

    // THE SILENT LIST, PRINTED. A reviewer sees every kernel call the driver
    // makes without a `qp.mode` line, and the reason each gives.
    //
    // A NEW ENTRY IS A THING TO QUESTION: it says a kernel ran and the stream
    // does not know.
    std::cout << "qp.mode SILENT CALL SITES (" << total_markers << "):" << listing << "\n";
    // Every marker must CONSUME a call site, or it is decoration that has drifted
    // away from the call it once explained. The binding is one-to-one, so this
    // reads it rather than re-deriving it.
    EXPECT_TRUE(orphan_report.empty())
        << "a silent marker must sit within " << kMarkerBefore
        << " lines above the call it explains, and CONSUMES that one call. These claimed none "
           "-- either they have drifted, or a nearer call took the marker they were written for:"
        << orphan_report;
}

/// The pairing check for one driver file: returns its problems and sets the numbers of
/// emitting and silent call sites.
std::vector<std::string> pairing_problems(const std::string &name,
                                          const std::vector<std::string> &lines,
                                          Index &emitting_count, Index &silent_count) {
    std::vector<std::string> problems;
    const std::vector<CallSite> sites = call_sites(lines);
    const auto emits_in = [&](int from, int to) {
        Index n = 0;
        for (int j = from; j < to && j < static_cast<int>(lines.size()); ++j) {
            n += is_emit_call(lines[static_cast<std::size_t>(j)]) ? 1 : 0;
        }
        return n;
    };

    // THE EMITTING SITES, in file order. A site that CONSUMED a marker drops out
    // here and pays nothing; its marker is checked, printed and bound by the test
    // above, so it is accounted for -- just not by the emit count.
    //
    // The binding is ONE-TO-ONE, so a second call sharing a
    // marker's window does not share its silence: it is emitting, and it lands
    // in this list.
    const MarkerBinding binding = bind_markers(sites, scan_markers(lines).markers);
    std::vector<CallSite> emitting;
    silent_count = 0;
    for (std::size_t k = 0; k < sites.size(); ++k) {
        if (binding.marker_of_site[k] >= 0) {
            ++silent_count;
        } else {
            emitting.push_back(sites[k]);
        }
    }
    emitting_count = static_cast<Index>(emitting.size());

    if (emitting.empty()) {
        for (std::size_t i = 0; i < lines.size(); ++i) {
            if (is_emit_call(lines[i])) {
                problems.push_back(name + ":" + std::to_string(i + 1) +
                                   ": an emit appears without an emitting kernel call site  |" +
                                   lines[i]);
            }
        }
        return problems;
    }

    // Nothing may emit before the first call site: such an emit belongs to no
    // invocation at all.
    if (const Index before = emits_in(0, emitting.front().first - 1); before != 0) {
        problems.push_back(name + ": an emit appears BEFORE the first kernel call site (" +
                           std::to_string(before) + " of them)");
    }
    for (std::size_t k = 0; k < emitting.size(); ++k) {
        const CallSite &s = emitting[k];
        const int stop =
            (k + 1 < emitting.size()) ? emitting[k + 1].first - 1 : static_cast<int>(lines.size());
        const Index found = emits_in(s.last, stop);
        if (found == 1) {
            continue;
        }
        problems.push_back(name + ":" + std::to_string(s.first) +
                           (s.last != s.first ? "-" + std::to_string(s.last) : "") +
                           ": expected exactly 1 qp.mode emit before the next EMITTING kernel "
                           "call, found " +
                           std::to_string(found) + "  |" + s.text);
    }
    return problems;
}

TEST(QpModeSiteScan, EveryKernelCallSitePairsWithItsOwnQpModeEmit) {
    const std::vector<DriverSource> files = read_driver_source();
    std::vector<std::string> problems;
    Index emitting = 0;
    Index silent = 0;
    for (const DriverSource &file : files) {
        Index file_emitting = 0;
        Index file_silent = 0;
        const std::vector<std::string> file_problems =
            pairing_problems(file.name, file.lines, file_emitting, file_silent);
        problems.insert(problems.end(), file_problems.begin(), file_problems.end());
        emitting += file_emitting;
        silent += file_silent;
    }
    ASSERT_GT(emitting, 0);
    ASSERT_GT(silent, 0) << "non-vacuous: the silent arm of the rule is exercised";

    std::string report;
    for (const std::string &p : problems) {
        report += "\n  " + p;
    }
    EXPECT_TRUE(problems.empty())
        << "Since M6 W4 T5 EVERY kernel invocation in the SQP driver writes a `qp.mode` line, "
           "tagged by `site`, so the stream reconciles against invocation counts "
           "(docs/trace-schema-v0.md). The pairing is COUNT-MATCHED in file order: between one "
           "EMITTING kernel call site and the next there is exactly one emit "
           "(`emit_qp_mode_line`), "
           "so every emit is consumed by exactly one call and a call that borrows its "
           "neighbour's emit fails here. A site carrying `// trace: qp.mode silent -- <reason>` "
           "within "
        << kMarkerBefore
        << " lines above it consumes none. Adding a `site` value means updating `QpModeSite`, the "
           "serializer's spelling, the identity table in this file, and the schema document.\n"
           "Unpaired site(s):"
        << report;
}

TEST(QpModeSiteScan, APlantedSecondFileIsHeldToTheRule) {
    const std::vector<std::string> bare_call{"    engine.solve(qp);"};
    const std::vector<std::string> bare_emit{"    emit_qp_mode_line(site);"};
    const std::vector<std::string> call_then_emit{"    engine.solve(qp);",
                                                  "    emit_qp_mode_line(site);"};
    const std::vector<std::string> silent_call{"// trace: qp.mode silent -- by kind",
                                               "    engine.refine_on_face(qp);"};

    Index emitting = 0;
    Index silent = 0;
    const std::vector<std::string> missing_emit =
        pairing_problems("second.cpp", bare_call, emitting, silent);
    ASSERT_EQ(missing_emit.size(), 1U);
    EXPECT_NE(missing_emit.front().find("second.cpp:1"), std::string::npos);
    EXPECT_EQ(emitting, 1);
    EXPECT_EQ(silent, 0);

    const std::vector<std::string> missing_call =
        pairing_problems("second.cpp", bare_emit, emitting, silent);
    ASSERT_EQ(missing_call.size(), 1U);
    EXPECT_NE(missing_call.front().find("second.cpp:1"), std::string::npos);
    EXPECT_EQ(emitting, 0);
    EXPECT_EQ(silent, 0);

    EXPECT_TRUE(pairing_problems("second.cpp", call_then_emit, emitting, silent).empty());
    EXPECT_EQ(emitting, 1);
    EXPECT_EQ(silent, 0);

    EXPECT_TRUE(pairing_problems("second.cpp", silent_call, emitting, silent).empty());
    EXPECT_EQ(emitting, 0);
    EXPECT_EQ(silent, 1);
}

} // namespace
} // namespace hven
