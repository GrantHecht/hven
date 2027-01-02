// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_layering.cpp -- the regression net for CLAUDE.md section 2's layer order, checked where it
// is cheapest to check: the include directives of the headers and translation units themselves.
//
// TWO PARTS. The CoreLayering tests (first half of this file) pin the bottom layer: nothing in
// core/ reaches up. The Layering tests (second half) enforce the whole order over every file under
// include/hven (public and detail/) and src/, with an explicit allow-list of known upward pairs,
// each carrying a debt note. The first half is the special case that was written first and is kept
// whole; the second subsumes it.
//
// ---- the core-only half ----
//
// WHAT IT ASSERTS. `core/` is the BOTTOM tier of the repository map. Every other
// tier -- linear/, model/, kkt/, qp/, warmstart/, solver/,
// ipm/, sqp/, trace/, and the detail/ bodies of all of them -- is allowed to depend on
// core/, and core/ is allowed to depend on none of them. So a header in
// include/hven/core/ may include: standard-library headers, third-party headers
// hven vendors (Eigen, fmt), and OTHER core/ headers. Nothing else under hven/.
//
// WHY IT EXISTS, stated because a rule with no failure story is decoration. Before
// an earlier refactor, core/ledger.h included sqp/sqp_solver_types.h and, through it,
// detail/globalization/ and detail/warmstart/ -- core/ depending upward on
// drivers/. That refactor eliminated it by moving the counters, the two status enums and
// StartLevel into core/ homes. Nothing then stopped it coming back: the property
// was asserted once, by hand, with `clang++ -H` in a report, and a single
// `#include <hven/sqp/sqp_solver_types.h>` added to a core/ header would compile
// cleanly, pass every other test, and silently restore the inversion while the
// plan record still claimed it was gone. This test is the thing that fails.
//
// TWO CONCRETE ROUTES BACK IN, both live:
//   * core/ledger.h's private section used to carry a note asserting the very
//     dependency that refactor deleted. It has been corrected and now says the opposite,
//     but a reader who wants a status-rendering helper is exactly the reader who
//     reaches for sqp/sqp_solver_types.h.
//   * core/start_level.h once re-declared `using Index = Eigen::Index;` rather
//     than including qp/qp_types.h for it; a later change deleted that alias and the
//     header now takes `Index` from core/types.h. A later "simplification" that
//     reaches for qp/qp_types.h from any core/ header is still the inversion.
//
// DIRECT INCLUDES ARE ENOUGH, and that is a proof rather than a shortcut: if
// EVERY core/ header includes only core/ headers (plus non-hven ones), then the
// transitive closure of any core/ header contains only core/ headers, by
// induction on the closure. Checking one hop at every node therefore checks the
// whole closure, and does it without a compiler, a build tree or a parse of
// anything outside this directory.
//
// WHAT IT DELIBERATELY DOES NOT DO. It does not parse C++ -- it reads include
// DIRECTIVES, which is all the invariant is about. A line whose first non-space
// character is not '#' is not a directive and is skipped, so a commented-out or
// prose mention of an include (there is one in core/ledger.h, pointing at this
// file) cannot trip it.

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <regex>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#ifndef HVEN_INCLUDE_ROOT
#error "HVEN_INCLUDE_ROOT (the include/hven directory) must be defined by tests/CMakeLists.txt"
#endif
#ifndef HVEN_SRC_ROOT
#error "HVEN_SRC_ROOT (the src directory) must be defined by tests/CMakeLists.txt"
#endif

namespace {

// One include directive, with enough context to name it in a failure message.
struct IncludeSite {
    std::string file; // file name only -- the directory is fixed and known
    int line = 0;     // 1-based
    std::string path; // exactly what was between the <> or ""
};

// Reads the include directives out of one file. Deliberately minimal: a line is
// a directive iff its first non-whitespace character is '#', the token that
// follows is `include`, and the next non-whitespace character opens a `<...>` or
// `"..."`. Anything else is not a directive and is ignored.
std::vector<IncludeSite> scan_includes(std::istream &in, const std::string &file) {
    std::vector<IncludeSite> out;
    std::string line;
    int lineno = 0;
    while (std::getline(in, line)) {
        ++lineno;

        std::string_view s(line);
        const auto first = s.find_first_not_of(" \t");
        if (first == std::string_view::npos || s[first] != '#') {
            continue;
        }
        s.remove_prefix(first + 1);

        const auto kw = s.find_first_not_of(" \t");
        if (kw == std::string_view::npos) {
            continue;
        }
        s.remove_prefix(kw);
        constexpr std::string_view kInclude = "include";
        if (s.substr(0, kInclude.size()) != kInclude) {
            continue;
        }
        s.remove_prefix(kInclude.size());

        const auto open = s.find_first_not_of(" \t");
        if (open == std::string_view::npos) {
            continue;
        }
        s.remove_prefix(open);
        char closer = '\0';
        if (s.front() == '<') {
            closer = '>';
        } else if (s.front() == '"') {
            closer = '"';
        } else {
            continue; // a macro-expanded include; not something this rule polices
        }
        s.remove_prefix(1);
        const auto end = s.find(closer);
        if (end == std::string_view::npos) {
            continue;
        }

        out.push_back(IncludeSite{file, lineno, std::string(s.substr(0, end))});
    }
    return out;
}

std::vector<IncludeSite> scan_includes(const std::filesystem::path &file) {
    std::ifstream in(file);
    EXPECT_TRUE(in.good()) << "could not open " << file.string();
    return scan_includes(in, file.filename().string());
}

bool includes_experimental_tag(const IncludeSite &site) {
    return site.path == "hven/experimental/options.h" ||
           site.path == "hven/experimental/counters.h";
}

// The verdict on one include path. Empty means "allowed"; otherwise the returned
// string is the reason, phrased for a failure message.
//
// Both spellings the repository uses in practice are handled -- `<hven/x/y.h>`
// and `"hven/x/y.h"` reach this function identically, since only the text
// between the delimiters is passed in.
std::string violation_reason(std::string path) {
    std::replace(path.begin(), path.end(), '\\', '/');

    constexpr std::string_view kHven = "hven/";
    if (path.compare(0, kHven.size(), kHven) == 0) {
        const std::string rest = path.substr(kHven.size());
        const auto slash = rest.find('/');
        // `hven/foo.h` -- no tier directory at all. Nothing like this exists
        // today (include/hven's only loose header is solver_interface_adapter.h,
        // which no core/ header has any reason to want), and a core/ header
        // reaching for one would be reaching outside core/ just the same.
        const std::string tier =
            (slash == std::string::npos) ? std::string() : rest.substr(0, slash);
        // include/hven/detail/core/ is core's own internal tier (RS-1a): the same layer, one
        // directory over, and scanned by this test as well.
        if (tier == "detail" && rest.compare(0, 12, "detail/core/") == 0) {
            return {};
        }
        // The experimental key LISTS (`hven/experimental/*_list.h`, an options-API addition) are
        // core-level: one X-macro each, no include at all, expanded by the core registry. The
        // tag headers beside them (`options.h`, `counters.h`) are not: they include solver/.
        if (tier == "experimental" && rest.size() > 7 &&
            rest.compare(rest.size() - 7, 7, "_list.h") == 0) {
            return {};
        }
        if (tier != "core") {
            return tier.empty()
                       ? "reaches outside core/ (a loose header directly under include/hven/)"
                       : "reaches UP into hven/" + tier +
                             "/ -- core/ is the bottom tier and may "
                             "depend on no tier above it";
        }
        return {};
    }

    // A relative include that climbs out of this directory can only land in a
    // sibling tier or outside include/hven entirely. `#include "types.h"` and
    // friends stay inside core/ and are fine.
    if (path.find("../") != std::string::npos) {
        return "climbs out of core/ with a relative path";
    }

    // Everything else is a standard-library or vendored third-party header
    // (Eigen, fmt), which core/ is free to use.
    return {};
}

std::vector<std::filesystem::path> headers_under(const std::filesystem::path &dir) {
    std::vector<std::filesystem::path> headers;
    if (!std::filesystem::is_directory(dir)) {
        return headers;
    }
    // Recursive so that a future subdirectory is covered the day it appears rather than the day
    // someone remembers this file.
    for (const auto &entry : std::filesystem::recursive_directory_iterator(dir)) {
        if (entry.is_regular_file() && entry.path().extension() == ".h") {
            headers.push_back(entry.path());
        }
    }
    std::sort(headers.begin(), headers.end());
    return headers;
}

// include/hven/core and include/hven/detail/core, both reached from the one directory definition
// tests/CMakeLists.txt passes (HVEN_INCLUDE_ROOT), so no second definition has to be kept.
std::filesystem::path core_dir() { return std::filesystem::path(HVEN_INCLUDE_ROOT) / "core"; }
std::filesystem::path core_detail_dir() {
    return std::filesystem::path(HVEN_INCLUDE_ROOT) / "detail" / "core";
}

// Every header of core's two directories: include/hven/core and include/hven/detail/core.
std::vector<std::filesystem::path> core_headers() {
    std::vector<std::filesystem::path> headers = headers_under(core_dir());
    const std::vector<std::filesystem::path> detail = headers_under(core_detail_dir());
    headers.insert(headers.end(), detail.begin(), detail.end());
    return headers;
}

// The directory a scanned header lives in, spelled for a failure message.
std::string label_of(const std::filesystem::path &h) {
    return h.parent_path().parent_path().filename() == "detail" ? "include/hven/detail/core/"
                                                                : "include/hven/core/";
}

} // namespace

// THE SCAN MUST BE SHOWN TO HAVE HAPPENED, and this test exists before the rule
// itself because the rule's failure mode is a VACUOUS PASS: a wrong
// HVEN_INCLUDE_ROOT, a renamed directory or a build that stopped passing the
// definition would make the scan find zero files and the invariant test below
// would report success while checking nothing. So the directory is asserted to
// exist, to be non-empty, and to contain the specific headers this rule is about.
TEST(CoreLayering, TheScanActuallyReadsTheCoreHeaders) {
    const std::filesystem::path dir = core_dir();
    ASSERT_TRUE(std::filesystem::is_directory(dir))
        << "include/hven/core does not exist under HVEN_INCLUDE_ROOT: " << dir.string()
        << " -- the layering check below would pass vacuously.";

    const std::vector<std::filesystem::path> headers = core_headers();
    ASSERT_FALSE(headers.empty()) << "no .h files found under " << dir.string();

    // Anchors: the header the inversion ran through, and the one carrying the
    // Index re-declaration a future simplification is most likely to "fix" by
    // including qp/qp_types.h. If either is ever renamed, this test is the place
    // that says so out loud instead of quietly scanning less.
    // THE COUNT: 11 public headers and 7 internal ones (the seventh: the
    // detail/core/options_registry.h, the options registry's vocabulary -- ranges, field metadata,
    // rendering and the table-check macros -- which every layer's options table includes, so it
    // sits at the bottom), so a new core file has to be acknowledged here, in the same commit,
    // with the reason for it. It is asserted inside this
    // test, not as a test of its own, so the gtest list stays what it was. The eighth internal one
    // (an options-API addition): detail/core/experimental_registry.h, the experimental options'
    // metadata tables, which the QP layer's resolved struct (detail/qp/qp_experimental.h) expands,
    // so it sits at the bottom with the options registry it extends. The twelfth public one and
    // the ninth internal one (a later options-API addition): core/experimental_counters.h, the
    // experimental
    // counter store every counters object nests, and detail/core/experimental_counter_registry.h,
    // its registry, which the QP layer's activation pass expands.
    // The thirteenth public one: core/qp_second_order.h, the QP second-order report's
    // public types, which the ledger's SolveRecord and the SQP iteration record carry.
    EXPECT_EQ(headers_under(core_dir()).size(), 13U)
        << "include/hven/core/ gained or lost a header: acknowledge it here";
    EXPECT_EQ(headers_under(core_detail_dir()).size(), 9U)
        << "include/hven/detail/core/ gained or lost a header: acknowledge it here";
    EXPECT_EQ(headers.size(), 22U);

    std::vector<std::string> names;
    names.reserve(headers.size());
    for (const auto &h : headers) {
        names.push_back(h.filename().string());
    }
    EXPECT_NE(std::find(names.begin(), names.end(), "ledger.h"), names.end())
        << "core/ledger.h was not scanned";
    EXPECT_NE(std::find(names.begin(), names.end(), "start_level.h"), names.end())
        << "core/start_level.h was not scanned";

    // Every header must also actually have been READ. A file that opens but
    // yields no directives at all is legal (core/version.h has none today), so
    // this asserts the weaker, sufficient thing: the whole set together carries
    // at least the includes we know are there.
    std::size_t total_directives = 0;
    for (const auto &h : headers) {
        total_directives += scan_includes(h).size();
    }
    EXPECT_GT(total_directives, 0u) << "scanned " << headers.size()
                                    << " core/ headers and found no #include directives at all, "
                                       "which means the reader is broken, not that the headers are";
}

// THE RULE. See this file's header note for why one hop at every node is
// equivalent to checking the whole transitive closure.
TEST(CoreLayering, NoCoreHeaderDependsUpwardOnAnotherTier) {
    std::vector<std::string> violations;

    for (const auto &header : core_headers()) {
        for (const IncludeSite &site : scan_includes(header)) {
            const std::string reason = violation_reason(site.path);
            if (!reason.empty()) {
                violations.push_back(label_of(header) + site.file + ":" +
                                     std::to_string(site.line) + ": #include of '" + site.path +
                                     "' " + reason);
            }
        }
    }

    std::string report;
    for (const std::string &v : violations) {
        report += "\n  " + v;
    }
    EXPECT_TRUE(violations.empty())
        << "core/ is the bottom tier of CLAUDE.md section 2's map and must depend on no tier "
           "above it. A core/ header including a linear/, model/, qp/, "
           "warmstart/, solver/, ipm/, sqp/, trace/ or detail/ header reopens the include-graph "
           "inversion M3 phase-C S2 eliminated.\n"
           "Offending include directive(s):"
        << report
        << "\n\nIf the type you need lives above core/, MOVE THE TYPE DOWN rather than the "
           "include up -- that is what S2 did for the counters, the status enums and "
           "StartLevel. If a deliberate ruling changes the tier order itself, change this "
           "test with it, in the same commit, and say so.";
}

// ======================================================================================
// The whole-order half. CLAUDE.md section 2, "Layering, for every header and TU":
//
//   core < util < barrier < linear < model < qp-data < kkt < qp-engines < warmstart
//        < solver < {ipm, sqp} public types < trace < engine implementations < hven.h
//
// A file includes only files of its own layer or a lower one, and ipm and sqp never include each
// other. The layer of a file follows from its path alone (classify() below):
//   - qp-data is include/hven/qp/*.h plus detail/qp/*.h (qp_problem, working_set);
//   - qp-engines is detail/qp/{walk,ssn,ipqp}/ plus src/qp/**;
//   - engine implementations are detail/{ipm,sqp}/** and src/{ipm,sqp}/**;
//   - every other include/hven/X, detail/X and src/X sits at X's layer.
// Trace is structural: its events carry the engines' public types, and the engine
// implementations emit into it.
//
// As with the core half, direct includes are enough: the rule is monotone, so checking one hop at
// every node checks the transitive closure. A file whose path has no layer is itself a failure,
// so a new directory has to be placed in the order the day it appears.
// ======================================================================================

namespace {

enum class Layer {
    kCore,
    kUtil,
    kBarrier,
    kLinear,
    kModel,
    kQpData,
    kKkt,
    kQpEngines,
    kWarmstart,
    kSolver,
    kEnginePublic, // include/hven/ipm and include/hven/sqp
    kTrace,
    kEngineImpl, // detail/{ipm,sqp} and src/{ipm,sqp}
    kUmbrella    // hven.h and the PCH header: may include anything
};

const char *layer_name(Layer l) {
    switch (l) {
    case Layer::kCore:
        return "core";
    case Layer::kUtil:
        return "util";
    case Layer::kBarrier:
        return "barrier";
    case Layer::kLinear:
        return "linear";
    case Layer::kModel:
        return "model";
    case Layer::kQpData:
        return "qp-data";
    case Layer::kKkt:
        return "kkt";
    case Layer::kQpEngines:
        return "qp-engines";
    case Layer::kWarmstart:
        return "warmstart";
    case Layer::kSolver:
        return "solver";
    case Layer::kEnginePublic:
        return "ipm/sqp public";
    case Layer::kTrace:
        return "trace";
    case Layer::kEngineImpl:
        return "engine implementation";
    case Layer::kUmbrella:
        return "umbrella";
    }
    return "?";
}

struct Placed {
    Layer layer = Layer::kCore;
    std::string family; // "ipm" or "sqp" for the engine layers, otherwise empty
};

std::vector<std::string> split_path(const std::string &p) {
    std::vector<std::string> parts;
    std::size_t i = 0;
    while (i <= p.size()) {
        const auto j = p.find('/', i);
        parts.push_back(p.substr(i, j == std::string::npos ? std::string::npos : j - i));
        if (j == std::string::npos) {
            break;
        }
        i = j + 1;
    }
    return parts;
}

// `rel` is a repo-relative generic path: include/hven/... or src/.... Empty optional means the
// path names no component of the order.
std::optional<Placed> classify(const std::string &rel) {
    if (rel == "include/hven/hven.h" || rel == "src/hven_pch.h") {
        return Placed{Layer::kUmbrella, {}};
    }
    std::vector<std::string> parts = split_path(rel);
    // src/strict_fp/<component>/ holds that component's strict floating-point TUs.
    if (rel.rfind("src/strict_fp/", 0) == 0) {
        parts.erase(parts.begin() + 1);
    }
    std::string comp;
    std::string sub; // the directory below the component, when the file is not directly in it
    enum { kPublic, kDetail, kSrc } where;
    if (rel.rfind("include/hven/detail/", 0) == 0 && parts.size() >= 5) {
        where = kDetail;
        comp = parts[3];
        sub = parts.size() > 5 ? parts[4] : std::string();
    } else if (rel.rfind("include/hven/", 0) == 0 && parts.size() >= 4) {
        where = kPublic;
        comp = parts[2];
    } else if (rel.rfind("src/", 0) == 0 && parts.size() >= 3) {
        where = kSrc;
        comp = parts[1];
        sub = parts.size() > 3 ? parts[2] : std::string();
    } else {
        return std::nullopt;
    }
    (void)sub;
    if (comp == "core") {
        return Placed{Layer::kCore, {}};
    }
    // include/hven/experimental/: the `*_list.h` key lists are core-level (the library's core
    // registry expands them); the tag headers (`options.h`, `counters.h`) include the stable
    // containers in solver/, so they sit at the solver level. No library file includes them.
    if (comp == "experimental") {
        const bool tags = rel.ends_with("/options.h") || rel.ends_with("/counters.h");
        return Placed{tags ? Layer::kSolver : Layer::kCore, {}};
    }
    if (comp == "util") {
        return Placed{Layer::kUtil, {}};
    }
    if (comp == "barrier") {
        return Placed{Layer::kBarrier, {}};
    }
    if (comp == "linear") {
        return Placed{Layer::kLinear, {}};
    }
    if (comp == "model") {
        return Placed{Layer::kModel, {}};
    }
    if (comp == "qp") {
        // qp data: the public qp/*.h and the files directly in detail/qp/. Everything deeper in
        // detail/qp (walk, ssn, ipqp) and all of src/qp is an engine.
        if (where == kPublic || (where == kDetail && sub.empty())) {
            return Placed{Layer::kQpData, {}};
        }
        return Placed{Layer::kQpEngines, {}};
    }
    if (comp == "kkt") {
        return Placed{Layer::kKkt, {}};
    }
    if (comp == "warmstart") {
        return Placed{Layer::kWarmstart, {}};
    }
    if (comp == "solver") {
        return Placed{Layer::kSolver, {}};
    }
    if (comp == "trace") {
        return Placed{Layer::kTrace, {}};
    }
    if (comp == "ipm" || comp == "sqp") {
        return Placed{where == kPublic ? Layer::kEnginePublic : Layer::kEngineImpl, comp};
    }
    return std::nullopt;
}

// Why a pair is in the order's way: the verdict on one include of `from` that names `to`.
// Empty means "fine". Layers compare by order; the two engine families never include each other.
std::string order_violation(const Placed &from, const Placed &to) {
    if (!from.family.empty() && !to.family.empty() && from.family != to.family) {
        return "an " + from.family + " file includes an " + to.family +
               " file -- ipm and sqp are siblings";
    }
    if (static_cast<int>(to.layer) > static_cast<int>(from.layer)) {
        return std::string("a ") + layer_name(from.layer) + " file includes a " +
               layer_name(to.layer) + " file -- upward";
    }
    return {};
}

struct FileScan {
    std::string rel; // repo-relative, generic separators
    Placed placed;
    std::vector<IncludeSite> includes; // only the hven/ ones, path as written
};

std::string normalised(std::string p) {
    std::replace(p.begin(), p.end(), '\\', '/');
    return p;
}

// Every .h/.cpp under include/hven and src, in a fixed order. `unplaced` receives the paths no
// layer was found for.
std::vector<FileScan> scan_tree(std::vector<std::string> &unplaced) {
    std::vector<FileScan> out;
    const std::filesystem::path include_root(HVEN_INCLUDE_ROOT);
    const std::filesystem::path src_root(HVEN_SRC_ROOT);
    struct Root {
        std::filesystem::path dir;
        std::string prefix;
    };
    for (const Root &r : {Root{include_root, "include/hven/"}, Root{src_root, "src/"}}) {
        if (!std::filesystem::is_directory(r.dir)) {
            continue;
        }
        for (const auto &e : std::filesystem::recursive_directory_iterator(r.dir)) {
            const auto ext = e.path().extension();
            if (!e.is_regular_file() || (ext != ".h" && ext != ".cpp")) {
                continue;
            }
            FileScan f;
            f.rel = r.prefix + normalised(std::filesystem::relative(e.path(), r.dir).string());
            const auto placed = classify(f.rel);
            if (!placed) {
                unplaced.push_back(f.rel);
                continue;
            }
            f.placed = *placed;
            for (IncludeSite &s : scan_includes(e.path())) {
                s.path = normalised(s.path);
                if (s.path.rfind("hven/", 0) == 0) {
                    f.includes.push_back(std::move(s));
                }
            }
            out.push_back(std::move(f));
        }
    }
    std::sort(out.begin(), out.end(),
              [](const FileScan &a, const FileScan &b) { return a.rel < b.rel; });
    std::sort(unplaced.begin(), unplaced.end());
    return out;
}

// One allow-listed upward pair, file to file, with the debt that explains it. Every entry is
// re-derived from the tree, and an entry that no longer occurs fails
// EveryAllowListedPairStillOccurs, so the list can only shrink by paying the debt. The numbers
// are stable names, not a count: a paid debt leaves a gap.
struct AllowedPair {
    const char *file;     // repo-relative
    const char *included; // as written in the #include, hven/...
    const char *debt;     // why it exists and what removes it
};

constexpr AllowedPair kAllowed[] = {
    // 1 -- the fixed-variable enum is an IpmOptions field, so the model layer names the ipm header.
    {"include/hven/detail/model/fixed_variable_treatment.h", "hven/ipm/ipm_enums.h",
     "DEBT 1: the fixed-variable treatment enum is declared with IpmOptions. Removed by the "
     "model-contract unification (T8 section 6 group), which moves the enum below the model "
     "layer."},
    // (2 and 3, the IPQP/SSN engines' include of the sqp public types, were paid by moving
    // IpqpOptions, QpMode and the Ssn*Rule enums to qp/qp_options.h; the numbers are not reused.)
    // 4-5 -- Problem's warm hand-off from a result.
    {"src/model/problem.cpp", "hven/solver/solve_result.h",
     "DEBT 4: Problem's warm hand-off reads a SolveResult. Removed when the hand-off moves to the "
     "solver layer (model-contract unification)."},
    {"src/model/problem.cpp", "hven/detail/solver/result_access.h", "DEBT 5: as debt 4."},
    // 6 -- the IPQP engine emits its own trace events.
    {"src/qp/ipqp/ipqp_engine.cpp", "hven/trace/trace.h",
     "DEBT 6: the IPQP engine emits its own trace events. Removed when the engine's events go "
     "through a sink interface owned below trace/ (trace upgrade)."},
    // 7-8 -- one TU prints both engines' counters.
    {"src/solver/counters_dump.cpp", "hven/ipm/ipm_solver_types.h",
     "DEBT 7: one TU prints both engines' counters. Removed by the per-engine split of "
     "counters_dump (RS-7), after which each half sits at its engine's layer."},
    {"src/solver/counters_dump.cpp", "hven/sqp/sqp_solver_types.h", "DEBT 8: as debt 7."},
    // 9-11 -- one TU renders both engines' result messages.
    {"src/solver/result_message.cpp", "hven/ipm/ipm_options.h",
     "DEBT 9: one TU renders both engines' result messages. Removed by the per-engine split of "
     "result_message (RS-7)."},
    {"src/solver/result_message.cpp", "hven/sqp/sqp_options.h", "DEBT 10: as debt 9."},
    {"src/solver/result_message.cpp", "hven/sqp/sqp_solver_types.h", "DEBT 11: as debt 9."},
    // (12, the JSON-lines serializer's include of the funnel header, was unused and deleted.)
};

bool allowed(const std::string &file, const std::string &included) {
    for (const AllowedPair &a : kAllowed) {
        if (file == a.file && included == a.included) {
            return true;
        }
    }
    return false;
}

// "hven/x/y.h" -> "include/hven/x/y.h"
std::string repo_path_of(const std::string &included) { return "include/" + included; }

} // namespace

// THE SCAN MUST BE SHOWN TO HAVE HAPPENED -- the rule's failure mode is a vacuous pass, a wrong
// root or a renamed directory scanning nothing.
TEST(Layering, TheScanReadsTheWholeTree) {
    ASSERT_TRUE(std::filesystem::is_directory(HVEN_INCLUDE_ROOT)) << HVEN_INCLUDE_ROOT;
    ASSERT_TRUE(std::filesystem::is_directory(HVEN_SRC_ROOT)) << HVEN_SRC_ROOT;

    std::vector<std::string> unplaced;
    const std::vector<FileScan> files = scan_tree(unplaced);

    std::string report;
    for (const std::string &u : unplaced) {
        report += "\n  " + u;
    }
    EXPECT_TRUE(unplaced.empty())
        << "file(s) under include/hven or src/ whose path names no layer of the order. A new "
           "directory has to be placed in CLAUDE.md section 2's order AND in classify() above, in "
           "the same commit:"
        << report;

    // Floors, not exact counts (the core half pins its own exact counts): a scan that finds a
    // fraction of the tree has stopped looking.
    std::size_t headers = 0, sources = 0, directives = 0;
    for (const FileScan &f : files) {
        (f.rel.rfind("include/", 0) == 0 ? headers : sources) += 1;
        directives += f.includes.size();
    }
    EXPECT_GE(headers, 150U);
    EXPECT_GE(sources, 50U);
    EXPECT_GE(directives, 600U);

    // Anchors: one file per layer, and the shape of the two special rules. If one is renamed,
    // this says so out loud instead of quietly scanning less.
    struct Anchor {
        const char *rel;
        Layer layer;
        const char *family;
    };
    const Anchor anchors[] = {
        {"include/hven/core/ledger.h", Layer::kCore, ""},
        {"include/hven/detail/util/thread_pool.h", Layer::kUtil, ""},
        {"include/hven/detail/barrier/barrier_math.h", Layer::kBarrier, ""},
        {"include/hven/linear/symmetric_factor.h", Layer::kLinear, ""},
        {"include/hven/model/problem.h", Layer::kModel, ""},
        {"include/hven/qp/qp_types.h", Layer::kQpData, ""},
        {"include/hven/detail/qp/qp_problem.h", Layer::kQpData, ""},
        {"include/hven/detail/kkt/kkt_assembly.h", Layer::kKkt, ""},
        {"include/hven/detail/qp/walk/walk_engine.h", Layer::kQpEngines, ""},
        {"src/qp/ipqp/ipqp_engine.cpp", Layer::kQpEngines, ""},
        {"src/strict_fp/qp/walk/exact_sum.cpp", Layer::kQpEngines, ""},
        {"include/hven/warmstart/warm_start.h", Layer::kWarmstart, ""},
        {"src/solver/result_message.cpp", Layer::kSolver, ""},
        {"include/hven/ipm/ipm_solver.h", Layer::kEnginePublic, "ipm"},
        {"include/hven/sqp/sqp_options.h", Layer::kEnginePublic, "sqp"},
        {"src/trace/json_lines_trace_sink.cpp", Layer::kTrace, ""},
        {"include/hven/detail/sqp/sqp_solver_impl.h", Layer::kEngineImpl, "sqp"},
        {"src/ipm/ipm_solver.cpp", Layer::kEngineImpl, "ipm"},
        {"include/hven/hven.h", Layer::kUmbrella, ""},
    };
    for (const Anchor &a : anchors) {
        const auto it = std::find_if(files.begin(), files.end(),
                                     [&](const FileScan &f) { return f.rel == a.rel; });
        ASSERT_NE(it, files.end()) << a.rel << " was not scanned (renamed or moved?)";
        EXPECT_EQ(it->placed.layer, a.layer)
            << a.rel << " is placed at " << layer_name(it->placed.layer);
        EXPECT_EQ(it->placed.family, a.family) << a.rel;
    }

    // Every hven/ include must name a file that exists: a dangling one inside a platform #if
    // would otherwise be invisible to this scan and to every build that does not take the branch.
    // The one generated public header is written into the build tree by configure_file
    // (include/hven/core/build_config.h.in), so it is not in the scanned source tree.
    std::string dangling;
    for (const FileScan &f : files) {
        for (const IncludeSite &s : f.includes) {
            if (s.path == "hven/core/build_config.h") {
                continue;
            }
            const std::filesystem::path target =
                std::filesystem::path(HVEN_INCLUDE_ROOT).parent_path() / s.path;
            if (!std::filesystem::exists(target)) {
                dangling +=
                    "\n  " + f.rel + ":" + std::to_string(s.line) + " includes '" + s.path + "'";
            }
        }
    }
    EXPECT_TRUE(dangling.empty()) << "include(s) of a hven header that does not exist:" << dangling;
}

// THE RULE.
TEST(Layering, NoIncludeGoesUpTheLayerOrder) {
    std::vector<std::string> unplaced;
    const std::vector<FileScan> files = scan_tree(unplaced);
    ASSERT_FALSE(files.empty());

    std::string report;
    for (const FileScan &f : files) {
        for (const IncludeSite &s : f.includes) {
            const auto to = classify(repo_path_of(s.path));
            if (!to) {
                continue; // reported as a dangling or unplaced file by the scan test
            }
            const std::string why = order_violation(f.placed, *to);
            if (!why.empty() && !allowed(f.rel, s.path)) {
                report += "\n  " + f.rel + ":" + std::to_string(s.line) + ": #include <" + s.path +
                          "> -- " + why;
            }
        }
    }
    EXPECT_TRUE(report.empty())
        << "CLAUDE.md section 2's layer order is core < util < barrier < linear < model < "
           "qp-data < kkt < qp-engines < warmstart < solver < {ipm, sqp} public < trace < "
           "engine implementations. A file may include its own layer or a lower one; ipm and "
           "sqp never include each other. MOVE THE TYPE DOWN rather than the include up. Do not "
           "add to kAllowed to make this pass: an entry is a debt with a named owner, and a new "
           "one is a design decision.\nOffending include(s):"
        << report;
}

// A stale allow-list entry is itself a failure: the debt is paid, so the entry must go.
TEST(Layering, EveryAllowListedPairStillOccurs) {
    std::vector<std::string> unplaced;
    const std::vector<FileScan> files = scan_tree(unplaced);

    for (const AllowedPair &a : kAllowed) {
        const auto file = std::find_if(files.begin(), files.end(),
                                       [&](const FileScan &f) { return f.rel == a.file; });
        ASSERT_NE(file, files.end()) << "allow-listed file " << a.file << " no longer exists: "
                                     << "remove its kAllowed entry (" << a.debt << ")";
        const auto inc = std::find_if(file->includes.begin(), file->includes.end(),
                                      [&](const IncludeSite &s) { return s.path == a.included; });
        ASSERT_NE(inc, file->includes.end())
            << a.file << " no longer includes " << a.included << ": the debt is paid, remove its "
            << "kAllowed entry (" << a.debt << ")";
        // The pair must still BE a violation; one that became legal (the order was re-cut) is
        // equally stale.
        const auto to = classify(repo_path_of(a.included));
        ASSERT_TRUE(to.has_value()) << a.included;
        EXPECT_FALSE(order_violation(file->placed, *to).empty())
            << a.file << " -> " << a.included
            << " is no longer an upward pair: remove its kAllowed entry";
        EXPECT_NE(std::string(a.debt).find("DEBT"), std::string::npos)
            << a.file << " has no debt note";
    }
}

// Public headers never include detail/ (CLAUDE.md section 2). check_export_contract.sh asserts the
// same on the installed tree; this is the source-tree twin, so the failure shows before an install.
TEST(Layering, PublicHeadersDoNotIncludeDetail) {
    std::vector<std::string> unplaced;
    const std::vector<FileScan> files = scan_tree(unplaced);

    std::string report;
    std::size_t public_headers = 0;
    for (const FileScan &f : files) {
        if (f.rel.rfind("include/hven/", 0) != 0 || f.rel.rfind("include/hven/detail/", 0) == 0) {
            continue;
        }
        ++public_headers;
        for (const IncludeSite &s : f.includes) {
            if (s.path.rfind("hven/detail/", 0) == 0) {
                report +=
                    "\n  " + f.rel + ":" + std::to_string(s.line) + " includes <" + s.path + ">";
            }
        }
    }
    EXPECT_GE(public_headers, 40U) << "the public headers were not scanned";
    EXPECT_TRUE(report.empty()) << "public header(s) include a detail/ header:" << report;
}

TEST(Layering, NoLibraryFileIncludesExperimentalTags) {
    for (const auto &[root, prefix] :
         {std::pair{HVEN_SRC_ROOT, "src/"}, std::pair{HVEN_INCLUDE_ROOT, "include/hven/"}}) {
        ASSERT_TRUE(std::filesystem::is_directory(root)) << root;
        for (const auto &entry : std::filesystem::recursive_directory_iterator(root)) {
            if (!std::filesystem::is_regular_file(entry.symlink_status())) {
                continue;
            }
            const std::string file =
                prefix + entry.path().lexically_relative(root).generic_string();
            if (file == "include/hven/experimental/options.h" ||
                file == "include/hven/experimental/counters.h") {
                continue;
            }
            for (const IncludeSite &site : scan_includes(entry.path())) {
                EXPECT_FALSE(includes_experimental_tag(site))
                    << file << ":" << site.line << " includes <" << site.path
                    << ">, an experimental tag header reserved for consumers.";
            }
        }
    }
}

TEST(Layering, ExperimentalTagScanFindsIncludes) {
    std::istringstream source("// #include <hven/experimental/options.h>\n"
                              "#include <hven/experimental/option_list.h>\n"
                              "\t# include \"hven/experimental/counters.h\"\n"
                              "#include<hven/experimental/options.h>\n");
    const auto includes = scan_includes(source, "example.in");
    ASSERT_EQ(includes.size(), 3U);
    EXPECT_FALSE(includes_experimental_tag(includes[0]));
    EXPECT_TRUE(includes_experimental_tag(includes[1]));
    EXPECT_EQ(includes[1].line, 3);
    EXPECT_TRUE(includes_experimental_tag(includes[2]));
}

// ---------------------------------------------------------------------------------------------
// FORWARD DECLARATIONS ARE INCLUDES IN DISGUISE. A `struct X;` (or `friend struct X;`) of a type
// whose definition sits ABOVE the declaring file in the layer order is an upward dependency that
// the include scan above cannot see. The known ones are listed here with the reason each is
// tolerated; a new unlisted one fails NoForwardDeclarationGoesUpTheLayerOrder, and a listed one
// that no longer occurs fails KnownForwardDeclarationsStillOccur. The scan reads a declaration that
// stands on a line of its own (`struct X;`, `friend class X;`), which is how clang-format lays them
// out in every file of this tree; it does not parse C++.
// ---------------------------------------------------------------------------------------------
namespace {

struct KnownForward {
    const char *file; // repo-relative
    const char *name; // the forward-declared (or befriended) type, unqualified
    const char *why;
};

constexpr KnownForward kKnownForward[] = {
    {"include/hven/warmstart/sqp_warm_start.h", "SqpResult",
     "SqpWarmStart befriends the SQP result that builds it; goes with the model-contract "
     "unification of the warm hand-off."},
    {"include/hven/solver/solve_result.h", "IpmSolverImpl",
     "SolveResult befriends the engines that fill it (friend declarations, no definition needed)."},
    {"include/hven/solver/solve_result.h", "SqpSolverImpl", "as IpmSolverImpl."},
    {"include/hven/detail/solver/result_message.h", "IpmOptions",
     "the shared message renderer takes both engines' options by reference (debt 9-11's header "
     "half; removed with the per-engine split)."},
    {"include/hven/detail/solver/result_message.h", "SqpOptions", "as IpmOptions."},
    {"include/hven/detail/solver/result_message.h", "SqpResult", "as IpmOptions."},
    {"include/hven/detail/qp/ipqp/ipqp_engine.h", "TraceSink",
     "the IPQP engine emits its own trace events (debt 6's header half; removed with it)."},
    {"include/hven/detail/qp/ipqp/ipqp_engine.h", "IpqpIterTraceEvent", "as TraceSink."},
    {"include/hven/detail/qp/ipqp/ipqp_engine.h", "IpqpRegTraceEvent", "as TraceSink."},
    {"include/hven/detail/qp/ipqp/ipqp_engine.h", "IpqpRestartTraceEvent", "as TraceSink."},
    {"include/hven/detail/qp/ipqp/ipqp_engine.h", "IpqpCertifyTraceEvent", "as TraceSink."},
    {"include/hven/detail/qp/ipqp/ipqp_engine.h", "IpqpEscapeTraceEvent", "as TraceSink."},
    // The public solver handles are opaque (pimpl): the header names the implementation class and
    // its accessor, which are defined in the engine implementation layer, and the trace sink the
    // handle attaches. By design; they go only with the handle design itself.
    {"include/hven/ipm/ipm_solver.h", "TraceSink", "the handle attaches a sink (opaque handle)."},
    {"include/hven/ipm/ipm_solver.h", "IpmSolverImpl", "the handle's pimpl (opaque handle)."},
    {"include/hven/ipm/ipm_solver.h", "IpmSolverAccess", "the handle's befriended accessor."},
    {"include/hven/sqp/sqp_solver.h", "TraceSink", "the handle attaches a sink (opaque handle)."},
    {"include/hven/sqp/sqp_solver.h", "SqpSolverImpl", "the handle's pimpl (opaque handle)."},
    {"include/hven/sqp/sqp_solver.h", "SqpSolverAccess", "the handle's befriended accessor."},
    {"include/hven/sqp/sqp_options.h", "GlobalizationStrategy",
     "SqpAdvancedOptions::make_strategy returns the strategy interface, whose definition is "
     "internal (the header says so); a caller that implements one includes the internal header."},
    {"include/hven/detail/model/problem_access.h", "SolveResult",
     "the engines' door into Problem names the result type it hands a warm start from (debt 4-5's "
     "header half)."},
};

struct ForwardDecl {
    std::string file;
    int line;
    std::string name;
};

// type name -> the headers that DEFINE it (a class/struct head with no ';' on its line).
using Definitions = std::vector<std::pair<std::string, std::string>>;

void scan_forward_decls(std::vector<ForwardDecl> &decls, Definitions &defs) {
    static const std::regex fwd(
        R"(^\s*(?:friend\s+)?(?:class|struct)\s+(?:\w+::)*(\w+)\s*;\s*(?://.*)?$)");
    static const std::regex def(
        R"(^\s*(?:template\s*<[^>]*>\s*)?(?:class|struct)\s+(\w+)\b[^;]*$)");
    const std::filesystem::path include_root(HVEN_INCLUDE_ROOT);
    const std::filesystem::path src_root(HVEN_SRC_ROOT);
    struct Root {
        std::filesystem::path dir;
        std::string prefix;
    };
    for (const Root &r : {Root{include_root, "include/hven/"}, Root{src_root, "src/"}}) {
        for (const auto &e : std::filesystem::recursive_directory_iterator(r.dir)) {
            const auto ext = e.path().extension();
            if (!e.is_regular_file() || (ext != ".h" && ext != ".cpp")) {
                continue;
            }
            const std::string rel =
                r.prefix + normalised(std::filesystem::relative(e.path(), r.dir).string());
            std::ifstream in(e.path());
            std::string line;
            int lineno = 0;
            std::smatch m;
            while (std::getline(in, line)) {
                ++lineno;
                // A CRLF file read where the stream does not translate keeps the '\r', which the
                // trailing-comment tail of `fwd` cannot cross: the declaration would be missed.
                if (!line.empty() && line.back() == '\r') {
                    line.pop_back();
                }
                if (std::regex_match(line, m, fwd)) {
                    decls.push_back({rel, lineno, m[1].str()});
                } else if (ext == ".h" && std::regex_match(line, m, def)) {
                    defs.emplace_back(m[1].str(), rel);
                }
            }
        }
    }
}

// The forward declarations whose every definition sits above the declaring file.
std::vector<ForwardDecl> upward_forward_decls() {
    std::vector<ForwardDecl> decls;
    Definitions defs;
    scan_forward_decls(decls, defs);
    std::vector<ForwardDecl> up;
    for (const ForwardDecl &d : decls) {
        const auto from = classify(d.file);
        if (!from) {
            continue;
        }
        std::size_t n_defs = 0, n_up = 0;
        for (const auto &[name, file] : defs) {
            if (name != d.name || file == d.file) {
                continue;
            }
            const auto to = classify(file);
            if (!to) {
                continue;
            }
            ++n_defs;
            n_up += order_violation(*from, *to).empty() ? 0U : 1U;
        }
        if (n_defs > 0 && n_up == n_defs) {
            up.push_back(d);
        }
    }
    return up;
}

bool known_forward(const std::string &file, const std::string &name) {
    for (const KnownForward &k : kKnownForward) {
        if (file == k.file && name == k.name) {
            return true;
        }
    }
    return false;
}

} // namespace

TEST(Layering, NoForwardDeclarationGoesUpTheLayerOrder) {
    const std::vector<ForwardDecl> up = upward_forward_decls();
    std::string report;
    for (const ForwardDecl &d : up) {
        if (!known_forward(d.file, d.name)) {
            report += "\n  " + d.file + ":" + std::to_string(d.line) + ": forward-declares '" +
                      d.name + "', which is defined in a layer above this file";
        }
    }
    EXPECT_TRUE(report.empty())
        << "A forward declaration of a higher layer's type is an upward dependency. Move the "
           "type down, or (a design decision with a named owner) list it in kKnownForward:"
        << report;
}

TEST(Layering, KnownForwardDeclarationsStillOccur) {
    const std::vector<ForwardDecl> up = upward_forward_decls();
    // The check must have looked: a vacuous pass is its failure mode.
    EXPECT_GE(up.size(), std::size(kKnownForward) / 2);
    for (const KnownForward &k : kKnownForward) {
        const bool found = std::any_of(up.begin(), up.end(), [&](const ForwardDecl &d) {
            return d.file == k.file && d.name == k.name;
        });
        EXPECT_TRUE(found) << k.file << " no longer forward-declares '" << k.name
                           << "' upward: remove its kKnownForward entry (" << k.why << ")";
    }
}

namespace {

// The position just past a CMake bracket ("[[...]]", "[==[...]==]") that opens at `at`, or npos if
// none opens there. An unclosed bracket runs to the end of the text.
std::size_t end_of_bracket(const std::string &text, std::size_t at) {
    if (at >= text.size() || text[at] != '[') {
        return std::string::npos;
    }
    const std::size_t open = text.find_first_not_of('=', at + 1);
    if (open == std::string::npos || text[open] != '[') {
        return std::string::npos;
    }
    const std::string closer = "]" + std::string(open - at - 1, '=') + "]";
    const std::size_t close = text.find(closer, open + 1);
    return close == std::string::npos ? text.size() : close + closer.size();
}

// Every install(...) command of a CMake text, from its name through its closing parenthesis.
// Parentheses in comments, quoted arguments, bracket arguments and after a backslash do not
// count, and line ends (LF or CRLF) play no part in where a command ends. A command that never
// closes is returned up to the end of the text.
std::vector<std::string> install_commands(const std::string &text) {
    const auto is_word = [](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_';
    };
    std::vector<std::string> out;
    std::size_t start = std::string::npos;
    int depth = 0;
    std::size_t i = 0;
    while (i < text.size()) {
        const char c = text[i];
        if (c == '#') {
            const std::size_t past = end_of_bracket(text, i + 1);
            i = past != std::string::npos ? past : std::min(text.find('\n', i), text.size());
        } else if (c == '"') {
            for (++i; i < text.size() && text[i] != '"'; ++i) {
                i += text[i] == '\\' ? 1 : 0;
            }
            ++i;
        } else if (c == '\\') {
            i += 2;
        } else if (c == '[' && depth > 0 && end_of_bracket(text, i) != std::string::npos &&
                   (text[i - 1] == '(' ||
                    std::isspace(static_cast<unsigned char>(text[i - 1])) != 0)) {
            i = end_of_bracket(text, i);
        } else if (depth == 0 && is_word(c)) {
            std::string name;
            const std::size_t at = i;
            for (; i < text.size() && is_word(text[i]); ++i) {
                name += static_cast<char>(std::tolower(static_cast<unsigned char>(text[i])));
            }
            const std::size_t paren = text.find_first_not_of(" \t", i);
            if (name == "install" && paren != std::string::npos && text[paren] == '(') {
                start = at;
            }
        } else {
            if (c == '(') {
                ++depth;
            } else if (c == ')' && --depth == 0 && start != std::string::npos) {
                out.push_back(text.substr(start, i + 1 - start));
                start = std::string::npos;
            }
            ++i;
        }
    }
    if (start != std::string::npos) {
        out.push_back(text.substr(start));
    }
    return out;
}

} // namespace

// THE TYPE THAT IS NOT INSTALLED (src/kkt/numeric_refusal.h): a consumer sees the BackendError it
// derives from. No installed file names it, nothing of src/ is installed, and its own header says
// so. In src/ the factorization that throws it and the two places that ask are the only users.
TEST(Layering, TheTypeOfARefusedMatrixIsNotInstalled) {
    const auto text_of = [](const std::filesystem::path &p) {
        std::ifstream in(p, std::ios::binary);
        EXPECT_TRUE(in.good()) << "could not open " << p.string();
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    const auto users_under = [&](const std::filesystem::path &dir) {
        std::vector<std::string> out;
        for (const auto &e : std::filesystem::recursive_directory_iterator(dir)) {
            const auto ext = e.path().extension();
            if (!e.is_regular_file() || (ext != ".h" && ext != ".cpp" && ext != ".in")) {
                continue;
            }
            const std::string text = text_of(e.path());
            if (text.find("NumericRefusal") != std::string::npos ||
                text.find("#include \"../kkt/numeric_refusal.h\"") != std::string::npos) {
                out.push_back(normalised(std::filesystem::relative(e.path(), dir).string()));
            }
        }
        std::sort(out.begin(), out.end());
        return out;
    };
    const std::filesystem::path src(HVEN_SRC_ROOT);
    EXPECT_EQ(users_under(HVEN_INCLUDE_ROOT), std::vector<std::string>{});
    EXPECT_EQ(users_under(src),
              (std::vector<std::string>{"kkt/kkt_factor.cpp", "kkt/numeric_refusal.h",
                                        "sqp/equality_basis.cpp", "sqp/inner_boundary.cpp"}));
    EXPECT_NE(text_of(src / "kkt/numeric_refusal.h")
                  .find("not in the installed set, and consumers never catch the type"),
              std::string::npos);
    // The cutting of commands, on a CRLF text with parentheses wherever they must not count.
    const std::string first = "install(FILES \"a)\\\")\" b\\) [=[)]=] # )\r\n"
                              "    #[[ ) ]] (c) DESTINATION d)";
    const std::string second = "INSTALL (FILES\r\n    src/kkt/numeric_refusal.h DESTINATION d)";
    EXPECT_EQ(install_commands("# install(src/)\r\n" + first +
                               "\r\nset(x \"install(\" src/)\r\n  " + second + "\r\n# src/\r\n"),
              (std::vector<std::string>{first, second}));
    // The install rules: one that names a path of src/ would install it.
    const std::string rules = text_of(src.parent_path() / "CMakeLists.txt");
    const std::vector<std::string> commands = install_commands(rules);
    for (const std::string &command : commands) {
        EXPECT_EQ(command.find("src/"), std::string::npos) << command;
        EXPECT_EQ(command.find("DIRECTORY src"), std::string::npos) << command;
    }
    EXPECT_GE(commands.size(), 5U) << "premise: the install rules were found";
}

// THE KKT LAYER ASKS NO PLATFORM. What differs between sparse solvers is the solver's to say
// (detail/linear/factor_session.h), so no file of include/hven/detail/kkt or src/kkt has a
// preprocessor line that asks for a platform or includes a solver's own header, or names the
// build's solver (platform_backend) in its code.
namespace {

bool asks_a_platform(std::string_view line) {
    if (line.substr(0, line.find("//")).find("platform_backend") != std::string_view::npos) {
        return true;
    }
    const auto first = line.find_first_not_of(" \t");
    if (first == std::string_view::npos || line[first] != '#') {
        return false;
    }
    for (const std::string_view token : {"USE_ACCELERATE_SPARSE", "__APPLE__", "_WIN32",
                                         "__linux__", "Accelerate/", "<mkl", "\"mkl"}) {
        if (line.find(token) != std::string_view::npos) {
            return true;
        }
    }
    return false;
}

} // namespace

TEST(Layering, TheKktLayerAsksNoPlatform) {
    // The matcher, on lines it has to tell apart.
    EXPECT_TRUE(asks_a_platform("#ifdef USE_ACCELERATE_SPARSE"));
    EXPECT_TRUE(asks_a_platform("  #  if defined(__APPLE__)"));
    EXPECT_TRUE(asks_a_platform("#include <Accelerate/Accelerate.h>"));
    EXPECT_TRUE(asks_a_platform("#include <mkl.h>"));
    EXPECT_FALSE(asks_a_platform("// USE_ACCELERATE_SPARSE is not asked for here"));
    EXPECT_FALSE(asks_a_platform("#include <hven/detail/linear/factor_session.h>"));
    EXPECT_TRUE(asks_a_platform("    return linear::detail::platform_backend().failure_class(c);"));
    EXPECT_FALSE(asks_a_platform("    return c; // platform_backend() is not asked"));

    std::vector<std::string> scanned;
    std::vector<std::string> violations;
    for (const auto &dir : {std::filesystem::path(HVEN_INCLUDE_ROOT) / "detail" / "kkt",
                            std::filesystem::path(HVEN_SRC_ROOT) / "kkt"}) {
        ASSERT_TRUE(std::filesystem::is_directory(dir)) << dir.string();
        for (const auto &e : std::filesystem::recursive_directory_iterator(dir)) {
            const auto ext = e.path().extension();
            if (!e.is_regular_file() || (ext != ".h" && ext != ".cpp")) {
                continue;
            }
            scanned.push_back(e.path().filename().string());
            std::ifstream in(e.path());
            ASSERT_TRUE(in.good()) << e.path().string();
            std::string line;
            for (int lineno = 1; std::getline(in, line); ++lineno) {
                if (asks_a_platform(line)) {
                    violations.push_back(scanned.back() + ":" + std::to_string(lineno) + ": " +
                                         line);
                }
            }
        }
    }
    for (const char *anchor : {"kkt_factorization.cpp", "kkt_factorization.h", "kkt_factor.cpp"}) {
        EXPECT_NE(std::find(scanned.begin(), scanned.end(), anchor), scanned.end())
            << anchor << " was not scanned";
    }
    EXPECT_EQ(violations, std::vector<std::string>{});
}

// src/sqp/driver/README.md is the map of the SQP driver. It names every .cpp and .h file of that
// folder, and every .cpp and .h file it names exists: in the folder, or below src/ or
// include/hven/.
TEST(DriverPage, NamesTheFilesOfTheFolderAndNoFileThatIsNot) {
    const std::filesystem::path src(HVEN_SRC_ROOT);
    const std::filesystem::path include(HVEN_INCLUDE_ROOT);
    const std::filesystem::path driver = src / "sqp" / "driver";
    std::ifstream in(driver / "README.md", std::ios::binary);
    ASSERT_TRUE(in) << "src/sqp/driver/README.md cannot be opened";
    const std::string page((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

    const std::regex file_name(R"([A-Za-z0-9_/]+\.(?:cpp|h)\b)");
    std::vector<std::string> named;
    for (std::sregex_iterator it(page.begin(), page.end(), file_name), end; it != end; ++it) {
        named.push_back(it->str());
    }
    for (const std::string &name : named) {
        EXPECT_TRUE(std::filesystem::is_regular_file(driver / name) ||
                    std::filesystem::is_regular_file(src / name) ||
                    std::filesystem::is_regular_file(include / name))
            << "README.md names a file that does not exist: " << name;
    }

    std::size_t files = 0;
    for (const auto &entry : std::filesystem::recursive_directory_iterator(driver)) {
        const std::string ext = entry.path().extension().string();
        if (!entry.is_regular_file() || (ext != ".cpp" && ext != ".h")) {
            continue;
        }
        ++files;
        const std::string name = entry.path().lexically_relative(driver).generic_string();
        EXPECT_NE(std::find(named.begin(), named.end(), name), named.end())
            << "README.md does not name the file " << name;
    }
    EXPECT_GE(files, 20U) << "premise: the files of the folder were found";
}

// --- A LARGEST-ENTRY NORM INSIDE std::max ----------------------------------------------------
//
// `std::max(a, v.lpNorm<Eigen::Infinity>())` loses a NaN, and with it every other entry of v. A
// measure of error is folded with nan_sticky_max / nan_sticky_inf_norm (detail/core/inf_norm.h).
// The calls below are no measures of error, or read values already screened for finiteness, unless
// their reason says "open": then a NaN can reach them, and what follows is not settled yet. The
// number per file is exact: a new call is a decision, a call that is gone leaves the list.
//
// It counts text and sees only a norm written inside the call. It does not see a norm that stands
// alone or is first put into a variable, a loop over the entries, a residual clipped with
// std::max(0.0, r), `.abs().maxCoeff()`, or an allowed call replaced by another in the same file.

namespace {

struct NormInMax {
    const char *file;
    int calls;
    const char *why;
};

constexpr NormInMax kNormInMax[] = {
    {"include/hven/detail/qp/walk/certificate_seam.h", 1, "the scale of a tolerance"},
    {"include/hven/detail/qp/walk/walk_engine.h", 3, "the scale of a tolerance"},
    {"src/ipm/ipm_solver.cpp", 7,
     "open: residuals in restoration, and the multipliers after its return, which can overflow"},
    {"src/ipm/ipm_solver_globalization.cpp", 2, "residuals of a point screened finite"},
    {"src/qp/ipqp/ipqp_engine.cpp", 15,
     "scales of tolerances, sizes of finite steps, and (open) the growth of the multipliers"},
    {"src/qp/ssn/ssn_engine.cpp", 3,
     "open: the size of the multipliers, which a step taken without a merit test can overflow"},
    {"src/qp/walk/walk_engine.cpp", 3, "the scale of a tolerance, and two values of a test record"},
    {"src/sqp/driver/sqp_elastic_ladder.cpp", 1, "the scale of a tolerance"},
    {"src/sqp/driver/sqp_evaluation.cpp", 2, "an evaluation and prices screened finite"},
    {"src/sqp/driver/sqp_major.cpp", 1, "the scale of a tolerance"},
    {"src/sqp/driver/sqp_record.cpp", 2, "the scale of a tolerance"},
    {"src/sqp/driver/sqp_restoration.cpp", 1, "a radius from a finite point and its bounds"},
    {"src/sqp/globalization/second_order_certificate.cpp", 1, "the scale of a tolerance"},
};

// The calls of std::max or std::min whose arguments hold a largest-entry norm, comments left out.
// A call inside another counts once, as the outer one.
int norms_inside_max(const std::string &source) {
    static const std::regex comment(R"(//[^\n]*)");
    static const std::regex norm(
        R"(lpNorm\s*<\s*(Eigen::)?Infinity\s*>|cwiseAbs\(\)\s*\.maxCoeff)");
    const std::string text = std::regex_replace(source, comment, "");
    int calls = 0;
    std::size_t at = 0;
    while ((at = text.find("std::m", at)) != std::string::npos) {
        const std::string_view name = std::string_view(text).substr(at, 9);
        if (name != "std::max(" && name != "std::min(") {
            ++at;
            continue;
        }
        std::size_t end = at + name.size();
        for (int depth = 1; end < text.size() && depth > 0; ++end) {
            depth += text[end] == '(' ? 1 : text[end] == ')' ? -1 : 0;
        }
        calls += std::regex_search(text.substr(at, end - at), norm) ? 1 : 0;
        at = end;
    }
    return calls;
}

} // namespace

TEST(NormInMax, TheScanCountsTheCallsThatItIsFor) {
    EXPECT_EQ(norms_inside_max("m = std::max(m, v.lpNorm<Eigen::Infinity>());"), 1);
    EXPECT_EQ(norms_inside_max("m = std::max(m,\n    f(a).template lpNorm<Infinity>() / s);"), 1);
    EXPECT_EQ(norms_inside_max("m = std::max({1.0, v.cwiseAbs().maxCoeff(), 2.0});"), 1);
    EXPECT_EQ(norms_inside_max("m = std::max(std::max(1.0, a), v.lpNorm<Eigen::Infinity>());"), 1);
    EXPECT_EQ(norms_inside_max("// std::max(m, v.lpNorm<Eigen::Infinity>())\nstd::max(a, b);"), 0);
    EXPECT_EQ(norms_inside_max("m = nan_sticky_max(m, nan_sticky_inf_norm(v));"), 0);
}

TEST(NormInMax, NoNewCallLosesANaN) {
    for (const auto &[dir, prefix] :
         {std::pair{HVEN_INCLUDE_ROOT, "include/hven/"}, std::pair{HVEN_SRC_ROOT, "src/"}}) {
        for (const auto &e : std::filesystem::recursive_directory_iterator(dir)) {
            const auto ext = e.path().extension();
            if (!e.is_regular_file() || (ext != ".h" && ext != ".cpp")) {
                continue;
            }
            const std::string file =
                prefix + normalised(std::filesystem::relative(e.path(), dir).string());
            std::ifstream in(e.path());
            const std::string text{std::istreambuf_iterator<char>(in), {}};
            int allowed = 0;
            for (const NormInMax &k : kNormInMax) {
                allowed = file == k.file ? k.calls : allowed;
            }
            EXPECT_EQ(norms_inside_max(text), allowed)
                << file << ": a largest-entry norm inside std::max or std::min loses a NaN. Fold a "
                << "measure of error with nan_sticky_max and nan_sticky_inf_norm "
                << "(hven/detail/core/inf_norm.h); otherwise correct this file's entry in "
                   "kNormInMax.";
        }
    }
}
