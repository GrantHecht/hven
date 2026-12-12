// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// hven_counters_reference: writes the generated counters reference (docs/counters-reference.md) to
// the file named by the output argument, or to stdout without one. Regenerate the checked-in file
// with `cmake --build <dir> --target counters-reference`; `--check <file>` exits 1 when the file
// differs from what the tables generate (CountersReference.CheckedInFileIsCurrent).
//
// With `--header-docs <file>` it writes the counter tables' doc strings as JSON for
// scripts/sync_header_docs.py, in the shape `hven_options_reference --header-docs` writes:
// {"<header path>": {"<struct>": {"table": "<table macro>", "members": {"<member>": "<doc>"}}}}.
// The member comments of the counter structs are generated from it
// (`cmake --build <dir> --target header-docs`); HeaderDocs.InSync fails when they differ.
//
// Every entry's key, tier, release, carriers, type and presence come from the tables; the doc
// string (the table's third column) supplies the rest.

#include <array>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include <hven/core/solver_counters.h>
#include <hven/detail/core/experimental_counter_registry.h>
#include <hven/detail/core/experimental_registry.h>

namespace {

using hven::Index;

constexpr std::string_view kHeader = "include/hven/core/solver_counters.h";
constexpr std::string_view kSince = "0.2.0";

template <class T> constexpr std::string_view type_name() {
    if constexpr (std::is_same_v<T, Index>)
        return "count (`Index`)";
    else if constexpr (std::is_same_v<T, double>)
        return "`double`";
    else if constexpr (std::is_same_v<T, bool>)
        return "`bool`";
    else if constexpr (std::is_same_v<T, hven::StartLevel>)
        return "`StartLevel`";
    else if constexpr (std::is_same_v<T, hven::RestorationSubStatus>)
        return "`RestorationSubStatus`";
    else if constexpr (std::is_same_v<T, std::array<Index, 5>>)
        return "`std::array<Index, 5>`";
    else
        static_assert(sizeof(T) == 0, "a counter type the reference does not name");
}

struct Row {
    std::string_view member;
    std::string_view type;
    std::string_view absent;
    std::string_view doc;
};

// Section 8.2 item 5, from the fold tables: the SQP groups the solver folds by expanding a counter
// table over each QP solve's counters (detail::accumulate_qpd_counters,
// accumulate_witness_counters, accumulate_terminal_certificate_counters).
enum class Fold {
    kNone,
    kFromQpDiagnostics, // QpdCounters: the SQP field `diagnostics.qpd.<f>` sums the QP field
                        // `diagnostics.<f>`, linked
    kSameStruct,        // one table on both sides: the SQP value sums the same field of each QP
                        // solve
};

struct Table {
    std::string_view title;   // the section heading
    std::string_view tier;    // core / diagnostics
    std::string_view owner;   // the struct
    std::string_view macro;   // the table macro
    std::string_view prefix;  // the key path before the member name
    std::string_view carried; // where it appears
    std::string_view anchor;  // the entry anchors' scope: "ipm", "sqp", "qp" or "sqp-qp"
    Fold fold;                // how the SQP value is folded from the QP solves' values
    std::vector<Row> rows;
};

#define HVEN_REF_ENTRY(S, f, a, d) Row{#f, type_name<decltype(S::f)>(), #a, d},

constexpr std::string_view kSqpFold =
    "Summed over every QP subproblem of the solve (main, retry, second-order correction, elastic "
    "rungs, face refinement) and over restoration's";

// The experimental option keys by id, for an experimental counter's owner.
std::string_view experimental_key_name(std::uint32_t id) {
#define HVEN_REF_KEY(T, i, n, Ty)                                                                  \
    if (id == (i))                                                                                 \
        return n;
    HVEN_EXPERIMENTAL_OPTION_KEYS(HVEN_REF_KEY)
    HVEN_DETAIL_EXPERIMENTAL_TEST_KEYS(HVEN_REF_KEY)
#undef HVEN_REF_KEY
    return {};
}

std::vector<Table> tables() {
    using namespace hven;
    std::vector<Table> t;
#define HVEN_REF_SQP(f, a, d) HVEN_REF_ENTRY(SqpCounters, f, a, d)
#define HVEN_REF_SQPD(f, a, d) HVEN_REF_ENTRY(SqpDiagnosticCounters, f, a, d)
#define HVEN_REF_SSN(f, a, d) HVEN_REF_ENTRY(SsnCounters, f, a, d)
#define HVEN_REF_IPQP(f, a, d) HVEN_REF_ENTRY(IpqpCounters, f, a, d)
#define HVEN_REF_QPD(f, a, d) HVEN_REF_ENTRY(QpdCounters, f, a, d)
#define HVEN_REF_WIT(f, a, d) HVEN_REF_ENTRY(StationarityWitnessCounters, f, a, d)
#define HVEN_REF_TC(f, a, d) HVEN_REF_ENTRY(TerminalCertificateCounters, f, a, d)
#define HVEN_REF_QP(f, a, d) HVEN_REF_ENTRY(QpCounters, f, a, d)
#define HVEN_REF_QPDIAG(f, a, d) HVEN_REF_ENTRY(QpDiagnosticCounters, f, a, d)
#define HVEN_REF_IPM(f, a, d) HVEN_REF_ENTRY(IpmCounters, f, a, d)
    t.push_back({"IPM core (`IpmCounters`)",
                 "core",
                 "IpmCounters",
                 "HVEN_IPM_COUNTERS_FIELDS",
                 "",
                 "IPM",
                 "ipm",
                 Fold::kNone,
                 {HVEN_IPM_COUNTERS_FIELDS(HVEN_REF_IPM)}});
    t.push_back({"SQP core (`SqpCounters`)",
                 "core",
                 "SqpCounters",
                 "HVEN_SQP_COUNTERS_FIELDS",
                 "",
                 "SQP",
                 "sqp",
                 Fold::kNone,
                 {HVEN_SQP_COUNTERS_FIELDS(HVEN_REF_SQP)}});
    t.push_back({"QP core (`QpCounters`)",
                 "core",
                 "QpCounters",
                 "HVEN_QP_COUNTERS_FIELDS",
                 "",
                 "the per-QP-solve ledger record (`SolveRecord`)",
                 "qp",
                 Fold::kNone,
                 {HVEN_QP_COUNTERS_FIELDS(HVEN_REF_QP)}});
    t.push_back({"SQP diagnostics (`SqpDiagnosticCounters`)",
                 "diagnostics",
                 "SqpDiagnosticCounters",
                 "HVEN_SQP_DIAGNOSTIC_COUNTERS_FIELDS",
                 "diagnostics.",
                 "SQP",
                 "sqp",
                 Fold::kNone,
                 {HVEN_SQP_DIAGNOSTIC_COUNTERS_FIELDS(HVEN_REF_SQPD)}});
    t.push_back({"SQP diagnostics: the SSN tier (`SsnCounters`)",
                 "diagnostics",
                 "SsnCounters",
                 "HVEN_SSN_COUNTERS_FIELDS",
                 "diagnostics.ssn.",
                 "SQP",
                 "sqp",
                 Fold::kNone,
                 {HVEN_SSN_COUNTERS_FIELDS(HVEN_REF_SSN)}});
    t.push_back({"SQP diagnostics: the interior-point QP tier (`IpqpCounters`)",
                 "diagnostics",
                 "IpqpCounters",
                 "HVEN_IPQP_COUNTERS_FIELDS",
                 "diagnostics.ipqp.",
                 "SQP",
                 "sqp",
                 Fold::kNone,
                 {HVEN_IPQP_COUNTERS_FIELDS(HVEN_REF_IPQP)}});
    t.push_back({"SQP diagnostics: degeneracy handling (`QpdCounters`)",
                 "diagnostics",
                 "QpdCounters",
                 "HVEN_QPD_COUNTERS_FIELDS",
                 "diagnostics.qpd.",
                 "SQP",
                 "sqp",
                 Fold::kFromQpDiagnostics,
                 {HVEN_QPD_COUNTERS_FIELDS(HVEN_REF_QPD)}});
    t.push_back({"QP diagnostics (`QpDiagnosticCounters`)",
                 "diagnostics",
                 "QpDiagnosticCounters",
                 "HVEN_QP_DIAGNOSTIC_COUNTERS_FIELDS",
                 "diagnostics.",
                 "the per-QP-solve ledger record (`SolveRecord`)",
                 "qp",
                 Fold::kNone,
                 {HVEN_QP_DIAGNOSTIC_COUNTERS_FIELDS(HVEN_REF_QPDIAG)}});
    t.push_back({"Diagnostics: the stationarity witness (`StationarityWitnessCounters`)",
                 "diagnostics",
                 "StationarityWitnessCounters",
                 "HVEN_WITNESS_COUNTERS_FIELDS",
                 "diagnostics.witness.",
                 "SQP and the per-QP-solve ledger record (`SolveRecord`)",
                 "sqp-qp",
                 Fold::kSameStruct,
                 {HVEN_WITNESS_COUNTERS_FIELDS(HVEN_REF_WIT)}});
    t.push_back({"Diagnostics: the terminal certificate (`TerminalCertificateCounters`)",
                 "diagnostics",
                 "TerminalCertificateCounters",
                 "HVEN_TERMINAL_CERTIFICATE_COUNTERS_FIELDS",
                 "diagnostics.terminal_certificate.",
                 "SQP and the per-QP-solve ledger record (`SolveRecord`)",
                 "sqp-qp",
                 Fold::kSameStruct,
                 {HVEN_TERMINAL_CERTIFICATE_COUNTERS_FIELDS(HVEN_REF_TC)}});
    return t;
}

std::string json_string(std::string_view s) {
    std::string out = "\"";
    for (const char c : s) {
        switch (c) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                char buf[8];
                std::snprintf(buf, sizeof buf, "\\u%04x", static_cast<unsigned>(c));
                out += buf;
            } else {
                out += c;
            }
        }
    }
    return out + '"';
}

std::string header_docs() {
    std::string out = "{\n  " + json_string(kHeader) + ": {\n";
    const std::vector<Table> ts = tables();
    for (std::size_t k = 0; k < ts.size(); ++k) {
        const Table &t = ts[k];
        out += "    " + json_string(t.owner) + ": {\n      \"table\": " + json_string(t.macro) +
               ",\n      \"members\": {\n";
        for (std::size_t r = 0; r < t.rows.size(); ++r) {
            out += "        " + json_string(t.rows[r].member) + ": " + json_string(t.rows[r].doc) +
                   (r + 1 < t.rows.size() ? ",\n" : "\n");
        }
        out += std::string("      }\n    }") + (k + 1 < ts.size() ? ",\n" : "\n");
    }
    return out + "  }\n}\n";
}

std::string presence(std::string_view absent) {
    if (absent == "counter_never_absent")
        return "always present";
    if (absent == "counter_absent_at_pos_inf")
        return "absent (`null` in the trace and `dump_counters`) while it reads +infinity";
    if (absent == "counter_absent_at_zero")
        return "absent (`null` in the trace and `dump_counters`) while it reads 0";
    return std::string("absent per `") + std::string(absent) + "`";
}

std::string reference() {
    std::ostringstream os;
    os << "# Counters reference\n\n"
          "<!-- Generated by hven_counters_reference from the counter tables in\n"
          "     include/hven/core/solver_counters.h. Do not edit: edit the table row, then run\n"
          "     `cmake --build <dir> --target counters-reference header-docs`. -->\n\n"
          "This page is the contract for every counter. Each entry is one row of a counter "
          "table, in table order, grouped by tier: the stable core, then the diagnostics "
          "blocks (no compatibility promise), then the experimental counters. The key is the "
          "path in C++, in `dump_counters` and in the trace. The concepts (what counters are "
          "for, the tiers, how to compare two runs) are in [counters.md](counters.md).\n\n";
    for (const Table &t : tables()) {
        os << "## " << t.title << "\n\n";
        os << "Tier: " << t.tier << ". Appears in: " << t.carried << ". Table: `" << t.macro
           << "`.\n\n";
        for (const Row &r : t.rows) {
            os << "### `" << t.prefix << r.member << "`\n\n";
            os << "<a id=\"" << t.anchor << "-" << t.prefix << r.member << "\"></a>\n";
            os << "Tier: " << t.tier << " | Since: " << kSince << " | Appears in: " << t.carried
               << " | Type: " << r.type << " | Presence: " << presence(r.absent) << "\n\n";
            if (t.fold == Fold::kFromQpDiagnostics)
                os << "Folding (SQP): " << kSqpFold << ", from the QP field [`diagnostics."
                   << r.member << "`](#qp-diagnostics." << r.member << ").\n\n";
            else if (t.fold == Fold::kSameStruct)
                os << "Folding (SQP): " << kSqpFold << ", from this field of each QP solve.\n\n";
            os << r.doc << "\n\n";
        }
    }
    os << "## Experimental counters\n\n";
    if (hven::detail::kExperimentalCounterCount == 0) {
        os << "No experimental counter exists in this release.\n";
    } else {
        for (std::size_t k = 1; k <= hven::detail::kExperimentalCounterCount; ++k) {
            const auto &r = hven::detail::kExperimentalCounterRows[k];
            os << "### `diagnostics.experimental." << r.name << "`\n\n"
               << "Tier: experimental | Since: " << r.since;
            if (r.owner != 0)
                os << " | Owner: `" << experimental_key_name(r.owner) << "` | Written only when `"
                   << experimental_key_name(r.owner) << "` is true";
            os << "\n\n" << r.doc << "\n\n";
        }
    }
    return os.str();
}

std::string slurp(const char *path) {
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return "\x01<unreadable>";
    std::ostringstream ss;
    ss << in.rdbuf();
    std::string s = ss.str();
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i)
        if (!(s[i] == '\r' && i + 1 < s.size() && s[i + 1] == '\n'))
            out += s[i];
    return out;
}

bool write_file(const char *path, const std::string &text) {
    std::ofstream out(path, std::ios::binary);
    out << text;
    out.close();
    return static_cast<bool>(out);
}

} // namespace

int main(int argc, char **argv) {
    const std::vector<std::string_view> args(argv + 1, argv + argc);
    if (args.size() == 2 && args[0] == "--header-docs")
        return write_file(argv[2], header_docs()) ? 0 : 1;
    if (args.size() == 2 && args[0] == "--check") {
        if (slurp(argv[2]) == reference())
            return 0;
        std::cerr << "hven_counters_reference: " << args[1]
                  << " differs from the counter tables. Regenerate it with: cmake --build <dir> "
                     "--target counters-reference\n";
        return 1;
    }
    if (args.size() == 1)
        return write_file(argv[1], reference()) ? 0 : 1;
    if (args.empty()) {
        std::cout << reference();
        return 0;
    }
    std::cerr << "usage: hven_counters_reference [OUT | --check FILE | --header-docs FILE]\n";
    return 2;
}
