// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// hven_options_reference: writes the generated options reference (docs/options-reference.md) to the
// file named by the output argument, or to stdout without one. Regenerate the checked-in file with
// `cmake --build <dir> --target options-reference`.
//
// With `--header-docs <file>` it also writes the option tables' doc strings as JSON for
// scripts/sync_header_docs.py: {"<header path>": {"<struct>": {"table": "<table macro>",
// "members": {"<member>": "<doc>", ...}}, ...}, ...}, members in declaration order. The member
// comments in the option struct headers are generated from it
// (`cmake --build <dir> --target header-docs`); HeaderDocs.InSync fails when they differ.

#include <cstdio>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include <hven/detail/ipm/ipm_options_fields.h>
#include <hven/detail/sqp/sqp_options_fields.h>
#include <hven/ipm/ipm_options.h>
#include <hven/solver/options_reference.h>
#include <hven/sqp/sqp_options.h>

namespace {

// Every struct an option table lists: its header (repository-relative) and its table macro. A
// struct the walk reaches that is missing here is an error, so a new table cannot be skipped.
struct TableSource {
    std::string_view owner;
    std::string_view header;
    std::string_view table;
};
constexpr TableSource kTables[] = {
    {"CommonOptions", "include/hven/solver/common_options.h", "HVEN_COMMON_OPTIONS_FIELDS"},
    {"QpOptions", "include/hven/qp/qp_types.h", "HVEN_QP_OPTIONS_FIELDS"},
    {"IpqpOptions", "include/hven/qp/qp_options.h", "HVEN_IPQP_OPTIONS_FIELDS"},
    {"IpmLinearOptions", "include/hven/ipm/ipm_options.h", "HVEN_IPM_LINEAR_OPTIONS_FIELDS"},
    {"IpmTerminationOptions", "include/hven/ipm/ipm_options.h",
     "HVEN_IPM_TERMINATION_OPTIONS_FIELDS"},
    {"IpmAdvancedOptions", "include/hven/ipm/ipm_options.h", "HVEN_IPM_ADVANCED_OPTIONS_FIELDS"},
    {"IpmOptions", "include/hven/ipm/ipm_options.h", "HVEN_IPM_OPTIONS_FIELDS"},
    {"SqpLinearOptions", "include/hven/sqp/sqp_options.h", "HVEN_SQP_LINEAR_OPTIONS_FIELDS"},
    {"SqpTerminationOptions", "include/hven/sqp/sqp_options.h",
     "HVEN_SQP_TERMINATION_OPTIONS_FIELDS"},
    {"SqpAdvancedOptions", "include/hven/sqp/sqp_options.h", "HVEN_SQP_ADVANCED_OPTIONS_FIELDS"},
    {"SqpOptions", "include/hven/sqp/sqp_options.h", "HVEN_SQP_OPTIONS_FIELDS"},
};

struct Row {
    std::string_view owner;
    std::string_view member;
    std::string_view doc;
};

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
    out += '"';
    return out;
}

// Both engines' walks; a struct both reach (CommonOptions) is listed once, and its two walks must
// carry the same doc per member.
bool collect(std::vector<Row> &rows) {
    bool ok = true;
    const auto add = [&](const hven::detail::OptionMeta &m, const auto &) {
        for (const Row &r : rows) {
            if (r.owner == m.owner && r.member == m.member) {
                if (r.doc != m.doc) {
                    std::cerr << "hven_options_reference: " << m.owner << "::" << m.member
                              << " has two different docs\n";
                    ok = false;
                }
                return;
            }
        }
        rows.push_back({m.owner, m.member, m.doc});
    };
    const hven::IpmOptions ipm{};
    const hven::SqpOptions sqp{};
    hven::detail::for_each_option(ipm, add);
    hven::detail::for_each_option(sqp, add);
    return ok;
}

bool write_header_docs(const char *path) {
    std::vector<Row> rows;
    if (!collect(rows))
        return false;
    for (const Row &r : rows) {
        bool known = false;
        for (const TableSource &t : kTables)
            known = known || t.owner == r.owner;
        if (!known) {
            std::cerr << "hven_options_reference: no header listed for " << r.owner << "\n";
            return false;
        }
    }
    std::string out = "{\n";
    std::vector<std::string_view> headers;
    for (const TableSource &t : kTables) {
        bool seen = false;
        for (const std::string_view h : headers)
            seen = seen || h == t.header;
        if (!seen)
            headers.push_back(t.header);
    }
    for (std::size_t h = 0; h < headers.size(); ++h) {
        out += "  " + json_string(headers[h]) + ": {\n";
        bool first_struct = true;
        for (const TableSource &t : kTables) {
            if (t.header != headers[h])
                continue;
            out += first_struct ? "" : ",\n";
            first_struct = false;
            out += "    " + json_string(t.owner) + ": {\n      \"table\": " + json_string(t.table) +
                   ",\n      \"members\": {\n";
            bool first_member = true;
            for (const Row &r : rows) {
                if (r.owner != t.owner)
                    continue;
                out += first_member ? "" : ",\n";
                first_member = false;
                out += "        " + json_string(r.member) + ": " + json_string(r.doc);
            }
            if (first_member) {
                std::cerr << "hven_options_reference: no rows walked for " << t.owner << "\n";
                return false;
            }
            out += "\n      }\n    }";
        }
        out += h + 1 < headers.size() ? "\n  },\n" : "\n  }\n";
    }
    out += "}\n";
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) {
        std::cerr << "hven_options_reference: cannot open " << path << " for writing\n";
        return false;
    }
    file << out;
    file.flush();
    if (!file) {
        std::cerr << "hven_options_reference: write to " << path << " failed\n";
        return false;
    }
    return true;
}

} // namespace

int main(int argc, char **argv) {
    const char *output = nullptr;
    const char *header_docs = nullptr;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--header-docs" && i + 1 < argc && header_docs == nullptr) {
            header_docs = argv[++i];
        } else if (!arg.starts_with("--") && output == nullptr) {
            output = argv[i];
        } else {
            std::cerr << "usage: hven_options_reference [output-file] [--header-docs <file>]\n";
            return 2;
        }
    }
    if (header_docs != nullptr && !write_header_docs(header_docs))
        return 1;
    if (output != nullptr) {
        std::ofstream out(output, std::ios::binary | std::ios::trunc);
        if (!out) {
            std::cerr << "hven_options_reference: cannot open " << output << " for writing\n";
            return 1;
        }
        hven::write_options_reference(out);
        out.flush();
        if (!out) {
            std::cerr << "hven_options_reference: write to " << output << " failed\n";
            return 1;
        }
        return 0;
    }
    if (header_docs == nullptr)
        hven::write_options_reference(std::cout);
    return 0;
}
