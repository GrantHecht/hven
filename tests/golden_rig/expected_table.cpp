// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#include "expected_table.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <utility>

#include <fmt/format.h>

#ifndef HVEN_RIG_EXPECTED_DIR
#error "HVEN_RIG_EXPECTED_DIR must be defined -- it is where the committed expected tables live"
#endif

namespace hven::rig {
namespace {

const char *const kHeader = "arm,quantity,kind,value,tolerance,machine,backend,"
                            "thread_pin_mechanism,thread_pin_value,commit,date";
constexpr std::size_t kColumnCount = 11;

std::string trim(const std::string &s) {
    const auto begin = s.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) {
        return {};
    }
    const auto end = s.find_last_not_of(" \t\r\n");
    return s.substr(begin, end - begin + 1);
}

std::vector<std::string> split_csv(const std::string &line) {
    std::vector<std::string> out;
    std::string field;
    std::istringstream in(line);
    while (std::getline(in, field, ',')) {
        out.push_back(trim(field));
    }
    // A trailing comma means one more (empty) field, which getline drops.
    if (!line.empty() && line.back() == ',') {
        out.emplace_back();
    }
    return out;
}

std::string table_path(const std::string &trace) {
    return std::string(HVEN_RIG_EXPECTED_DIR) + "/" + trace + ".csv";
}

// Formats a double so that reading it back gives the same value. The rig's
// float rows are compared at a tolerance, but a report row is also the raw
// material for a derived table, so it must not lose digits on the way out.
std::string format_exact(double v) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.17g", v);
    return buf;
}

bool parse_double(const std::string &s, double &out) {
    try {
        std::size_t consumed = 0;
        out = std::stod(s, &consumed);
        return consumed == s.size();
    } catch (const std::exception &) {
        return false;
    }
}

bool parse_int(const std::string &s, long long &out) {
    const char *first = s.data();
    const char *last = s.data() + s.size();
    const auto result = std::from_chars(first, last, out);
    return result.ec == std::errc{} && result.ptr == last;
}

} // namespace

const char *expected_table_header() { return kHeader; }

const char *value_kind_name(ValueKind k) {
    switch (k) {
    case ValueKind::kCounter:
        return "counter";
    case ValueKind::kFloat:
        return "float";
    case ValueKind::kState:
        return "state";
    case ValueKind::kPresence:
        return "presence";
    case ValueKind::kBool:
        return "bool";
    case ValueKind::kRecordOnly:
        return "record-only";
    }
    return "unknown";
}

ValueKind value_kind_from_name(const std::string &name) {
    if (name == "counter") {
        return ValueKind::kCounter;
    }
    if (name == "float") {
        return ValueKind::kFloat;
    }
    if (name == "state") {
        return ValueKind::kState;
    }
    if (name == "presence") {
        return ValueKind::kPresence;
    }
    if (name == "bool") {
        return ValueKind::kBool;
    }
    if (name == "record-only") {
        throw std::invalid_argument(
            "expected table: kind 'record-only' is not permitted in a committed table. A "
            "record-only quantity is measured under a DIFFERENT configuration from the one this "
            "row's provenance columns describe -- the cross-thread deviation, for instance, is "
            "measured BETWEEN a multithreaded leg and a pinned one, so no single thread pin "
            "describes it and the pin-refusal that guards every other float row would pass it "
            "through looking perfectly pinned. It is reported as documentation and asserted "
            "nowhere. A derivation that wants a cross-thread number pinned needs a trace "
            "measuring one under a single stated configuration, not this row.");
    }
    if (name == "float0ulp" || name == "bitwise") {
        throw std::invalid_argument(fmt::format(
            "expected table: kind '{}' is not permitted in a committed table. Bitwise equality "
            "is valid only between two observations of ONE pinned-thread process run, never "
            "between a file written on one machine and a run on another -- a trace that needs a "
            "bitwise property asserts it against its own second observation instead.",
            name));
    }
    throw std::invalid_argument(
        fmt::format("expected table: unknown kind '{}' (want counter, float, state, presence or "
                    "bool)",
                    name));
}

bool ExpectedTable::exists(const std::string &trace) {
    std::ifstream in(table_path(trace));
    return in.good();
}

ExpectedTable ExpectedTable::load(const std::string &trace) {
    const std::string path = table_path(trace);
    std::ifstream in(path);
    if (!in) {
        throw std::runtime_error(fmt::format("expected table: cannot open {}", path));
    }

    ExpectedTable table;
    table.trace_ = trace;

    std::string line;
    bool header_seen = false;
    int line_no = 0;
    while (std::getline(in, line)) {
        ++line_no;
        const std::string t = trim(line);
        if (t.empty()) {
            continue;
        }
        if (t[0] == '#') {
            // Metadata is keyed on the text before the FIRST colon of a
            // comment line. A wrapped banner paragraph's continuation lines
            // therefore have no key and are dropped from this map -- harmless,
            // because the map is informational (nothing compares against it)
            // and the file itself remains the readable artifact. Worth knowing
            // before writing a metadata reader that expects whole paragraphs.
            const std::string body = trim(t.substr(1));
            const auto colon = body.find(':');
            if (colon != std::string::npos) {
                table.metadata_.emplace(trim(body.substr(0, colon)), trim(body.substr(colon + 1)));
            }
            continue;
        }
        if (!header_seen) {
            if (t != kHeader) {
                throw std::runtime_error(
                    fmt::format("expected table {}: header row must be exactly\n  {}\ngot\n  {}",
                                path, kHeader, t));
            }
            header_seen = true;
            continue;
        }

        const std::vector<std::string> f = split_csv(t);
        if (f.size() != kColumnCount) {
            throw std::runtime_error(fmt::format("expected table {}:{}: {} columns, want {}", path,
                                                 line_no, f.size(), kColumnCount));
        }

        ExpectedRow row;
        row.arm = f[0];
        row.quantity = f[1];
        try {
            row.kind = value_kind_from_name(f[2]);
        } catch (const std::invalid_argument &e) {
            throw std::invalid_argument(
                fmt::format("expected table {}:{}: {}", path, line_no, e.what()));
        }
        row.value = f[3];
        row.machine = f[5];
        row.backend = f[6];
        row.thread_pin_mechanism = f[7];
        row.thread_pin_value = f[8];
        row.commit = f[9];
        row.date = f[10];

        if (!row.unobserved()) {
            // Comparison policy: a row without a thread pin is invalid.
            if (row.thread_pin_mechanism.empty() || row.thread_pin_value.empty()) {
                throw std::invalid_argument(fmt::format(
                    "expected table {}:{}: row ({}, {}) carries an observed value but no thread "
                    "pin. Every asserted row must record the mechanism the seam pinned with and "
                    "the value it pinned to; without them the row is not an expectation.",
                    path, line_no, row.arm, row.quantity));
            }
            long long pin = 0;
            if (!parse_int(row.thread_pin_value, pin)) {
                throw std::invalid_argument(
                    fmt::format("expected table {}:{}: thread_pin_value '{}' is not an integer",
                                path, line_no, row.thread_pin_value));
            }
            for (const auto &[label, field] :
                 {std::pair<const char *, const std::string *>{"machine", &row.machine},
                  {"backend", &row.backend},
                  {"commit", &row.commit},
                  {"date", &row.date}}) {
                if (field->empty()) {
                    throw std::invalid_argument(fmt::format(
                        "expected table {}:{}: row ({}, {}) carries an observed value but its "
                        "'{}' provenance column is empty",
                        path, line_no, row.arm, row.quantity, label));
                }
            }
            if (row.kind == ValueKind::kFloat) {
                if (f[4].empty() || !parse_double(f[4], row.tolerance) || !(row.tolerance > 0.0)) {
                    throw std::invalid_argument(fmt::format(
                        "expected table {}:{}: row ({}, {}) is a float row and must state a "
                        "positive tolerance",
                        path, line_no, row.arm, row.quantity));
                }
            }
        } else if (!f[4].empty()) {
            parse_double(f[4], row.tolerance);
        }

        table.rows_.push_back(std::move(row));
    }

    if (!header_seen) {
        throw std::runtime_error(fmt::format("expected table {}: no header row found", path));
    }

    // Comparison policy, table-wide: a "build-config" metadata line lists
    // the build configuration(s) every committed float row in this file
    // survived at derivation (see docs/testing.md's second reproduction
    // gate). It is parsed once here, after the whole file -- including its
    // leading comment block -- has been read.
    {
        const auto it = table.metadata_.find("build-config");
        if (it != table.metadata_.end()) {
            std::istringstream in(it->second);
            std::string item;
            while (std::getline(in, item, ',')) {
                const std::string trimmed = trim(item);
                if (!trimmed.empty()) {
                    table.build_configs_.push_back(trimmed);
                }
            }
        }
    }
    if (table.build_configs_.empty()) {
        for (const ExpectedRow &row : table.rows_) {
            if (row.kind == ValueKind::kFloat && !row.unobserved()) {
                throw std::invalid_argument(fmt::format(
                    "expected table {}: row ({}, {}) carries an observed float value but the "
                    "file has no 'build-config' metadata line. A float row's context (machine, "
                    "build configuration, thread pin) must match the observing run's own before "
                    "it is asserted; without a declared build-config set there is nothing to "
                    "match a float row's build configuration against, so the row cannot be "
                    "trusted on any machine, including the one it was derived on.",
                    path, row.arm, row.quantity));
            }
        }
    }

    return table;
}

const ExpectedRow *ExpectedTable::find(const std::string &arm, const std::string &quantity) const {
    for (const ExpectedRow &r : rows_) {
        if (r.arm == arm && r.quantity == quantity) {
            return &r;
        }
    }
    return nullptr;
}

Observation Observation::counter(std::string trace, std::string arm, std::string quantity,
                                 Index v) {
    Observation o;
    o.trace = std::move(trace);
    o.arm = std::move(arm);
    o.quantity = std::move(quantity);
    o.kind = ValueKind::kCounter;
    o.value = std::to_string(v);
    return o;
}

Observation Observation::real(std::string trace, std::string arm, std::string quantity, double v,
                              double tolerance) {
    Observation o;
    o.trace = std::move(trace);
    o.arm = std::move(arm);
    o.quantity = std::move(quantity);
    o.kind = ValueKind::kFloat;
    o.value = format_exact(v);
    o.tolerance = tolerance;
    return o;
}

Observation Observation::state(std::string trace, std::string arm, std::string quantity,
                               std::string s) {
    Observation o;
    o.trace = std::move(trace);
    o.arm = std::move(arm);
    o.quantity = std::move(quantity);
    o.kind = ValueKind::kState;
    o.value = std::move(s);
    return o;
}

Observation Observation::presence(std::string trace, std::string arm, std::string quantity,
                                  bool present) {
    Observation o;
    o.trace = std::move(trace);
    o.arm = std::move(arm);
    o.quantity = std::move(quantity);
    o.kind = ValueKind::kPresence;
    o.value = present ? "present" : "absent";
    return o;
}

Observation Observation::record_only(std::string trace, std::string arm, std::string quantity,
                                     std::string value, std::string why) {
    Observation o;
    o.trace = std::move(trace);
    o.arm = std::move(arm);
    o.quantity = std::move(quantity);
    o.kind = ValueKind::kRecordOnly;
    o.value = std::move(value);
    o.note = std::move(why);
    return o;
}

Observation Observation::boolean(std::string trace, std::string arm, std::string quantity, bool v) {
    Observation o;
    o.trace = std::move(trace);
    o.arm = std::move(arm);
    o.quantity = std::move(quantity);
    o.kind = ValueKind::kBool;
    o.value = v ? "true" : "false";
    return o;
}

namespace {

// Human-readable "a, b, c" for a small set of context values -- used only in
// a mismatch's own detail string, never in a comparison.
std::string join(const std::vector<std::string> &items) {
    std::string out;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i != 0) {
            out += ", ";
        }
        out += items[i].empty() ? std::string("(empty)") : items[i];
    }
    return out.empty() ? std::string("(none)") : out;
}

// The floating-point mode a float row was read under, or empty where the
// table's values do not depend on it.
//
// It matters where the fixture is a collocation chain: the recipe computes the
// matrix, and fast-math rounds some entries the other way. The exact solutions
// of the two matrices agree to 16 digits, but the backend's own rounding error,
// about 1e-12 in the entries the rows read, comes out differently, far beyond a
// 1e-14 tolerance and on one and the same machine. Those tables carry a
// strict-default-rederivation note: their MKL rows were read again when STRICT
// became the default, their Accelerate rows were not. An Accelerate row dated
// before that is therefore a fast-math reading, and one derived again carries a
// later date and is asserted by a STRICT build with no change here.
std::string pinned_fp_mode(const ExpectedTable &table, const ExpectedRow &row) {
    constexpr const char *kStrictDefaultSince = "2026-12-25";
    if (table.metadata().count("strict-default-rederivation") == 0) {
        return {};
    }
    const bool accelerate = row.arm.find("@accelerate") != std::string::npos;
    return accelerate && row.date < kStrictDefaultSince ? "SAFER_FAST" : "STRICT";
}

} // namespace

Comparison compare(const Observation &obs, const ExpectedTable *table, const ObservedContext &ctx) {
    Comparison c;
    if (obs.kind == ValueKind::kRecordOnly) {
        // Short-circuited before any lookup, and before the null-table case:
        // this kind can never appear in a table (the reader refuses it at
        // load), so falling through would report it as "no expectation" and
        // bury a deliberately unassertable quantity among the merely
        // undelivered ones.
        c.verdict = Comparison::Verdict::kRecordOnly;
        c.detail =
            fmt::format("({}, {}) = {} -- recorded as documentation, unassertable by construction",
                        obs.arm, obs.quantity, obs.value);
        return c;
    }
    if (table == nullptr) {
        c.verdict = Comparison::Verdict::kNoExpectation;
        c.detail = fmt::format("no expected table for trace {} -- observed {} = {}", obs.trace,
                               obs.quantity, obs.value);
        return c;
    }
    const ExpectedRow *row = table->find(obs.arm, obs.quantity);
    if (row == nullptr) {
        c.verdict = Comparison::Verdict::kNoExpectation;
        c.detail = fmt::format("no expected row for ({}, {}) -- observed {}", obs.arm, obs.quantity,
                               obs.value);
        return c;
    }
    if (row->unobserved()) {
        c.verdict = Comparison::Verdict::kUnobserved;
        c.detail = fmt::format("({}, {}) is an unfilled slot -- observed {}", obs.arm, obs.quantity,
                               obs.value);
        return c;
    }
    if (row->kind != obs.kind) {
        c.verdict = Comparison::Verdict::kMismatch;
        c.detail = fmt::format("({}, {}): expected a {} row, observed a {}", obs.arm, obs.quantity,
                               value_kind_name(row->kind), value_kind_name(obs.kind));
        return c;
    }

    // A float expectation is assertable only when the observing context
    // matches the row's pinned context -- machine, build configuration (with
    // the floating-point mode where a table's values depend on it), and
    // thread pin all have to agree with the row's own provenance columns.
    // Floats drift by a few ULPs to a few parts in 1e12 across machines and
    // build configurations under -march=native / different libm builds,
    // which is exactly the kind of difference this table's tolerance was
    // never meant to absorb -- it exists to describe arithmetic noise WITHIN
    // one context, not to paper over a different one. A counter, state,
    // presence or bool row carries none of this risk (an integer count or a
    // named state does not drift with the machine underneath it), so this
    // gate applies to kFloat alone; every other kind is asserted regardless
    // of context, unchanged from before.
    if (obs.kind == ValueKind::kFloat) {
        std::vector<std::string> mismatches;
        if (row->machine != ctx.machine) {
            mismatches.push_back(
                fmt::format("machine (pinned '{}', observed '{}')", row->machine, ctx.machine));
        }
        const bool build_config_ok =
            std::find(table->build_configs().begin(), table->build_configs().end(),
                      ctx.build_config) != table->build_configs().end();
        if (!build_config_ok) {
            mismatches.push_back(fmt::format("build configuration (pinned {{{}}}, observed '{}')",
                                             join(table->build_configs()), ctx.build_config));
        }
        const std::string pinned_mode = pinned_fp_mode(*table, *row);
        if (!pinned_mode.empty() && pinned_mode != ctx.fp_mode) {
            mismatches.push_back(fmt::format("floating-point mode (pinned '{}', observed '{}')",
                                             pinned_mode, ctx.fp_mode));
        }
        if (row->thread_pin_mechanism != ctx.thread_pin_mechanism ||
            row->thread_pin_value != ctx.thread_pin_value) {
            mismatches.push_back(fmt::format("thread pin (pinned {}={}, observed {}={})",
                                             row->thread_pin_mechanism, row->thread_pin_value,
                                             ctx.thread_pin_mechanism, ctx.thread_pin_value));
        }
        if (!mismatches.empty()) {
            c.verdict = Comparison::Verdict::kContextMismatch;
            std::string joined_mismatches;
            for (std::size_t i = 0; i < mismatches.size(); ++i) {
                if (i != 0) {
                    joined_mismatches += "; ";
                }
                joined_mismatches += mismatches[i];
            }
            c.detail = fmt::format(
                "({}, {}): NOT ASSERTED -- observing context does not match this row's pinned "
                "context: {}. Observed {} = {}; the row's expectation ({}) is reported but not "
                "evaluated, because a mismatched context is not evidence for or against it.",
                obs.arm, obs.quantity, joined_mismatches, obs.quantity, obs.value, row->value);
            return c;
        }
    }

    switch (obs.kind) {
    case ValueKind::kFloat: {
        double expected = 0.0;
        double observed = 0.0;
        if (!parse_double(row->value, expected) || !parse_double(obs.value, observed)) {
            c.verdict = Comparison::Verdict::kMismatch;
            c.detail = fmt::format("({}, {}): could not read '{}' or '{}' as a number", obs.arm,
                                   obs.quantity, row->value, obs.value);
            return c;
        }
        // Relative to the expectation, floored at one -- see ValueKind::kFloat
        // for why the floor is there rather than a pure ratio.
        const double scale = std::max(1.0, std::abs(expected));
        const double err = std::abs(observed - expected);
        if (err <= row->tolerance * scale) {
            c.verdict = Comparison::Verdict::kMatch;
            c.detail = fmt::format("({}, {}): {} within {} of {}", obs.arm, obs.quantity, obs.value,
                                   row->tolerance, row->value);
        } else {
            c.verdict = Comparison::Verdict::kMismatch;
            c.detail = fmt::format(
                "({}, {}): observed {}, expected {} (relative error {:.3e} exceeds "
                "tolerance {:.3e}); expectation pinned by {}={} on {}",
                obs.arm, obs.quantity, obs.value, row->value, err / scale, row->tolerance,
                row->thread_pin_mechanism, row->thread_pin_value, row->machine);
        }
        return c;
    }
    case ValueKind::kRecordOnly:
        // Unreachable: short-circuited at the top of this function, and the
        // reader refuses the kind in a table, so no row of it can exist here.
        c.verdict = Comparison::Verdict::kRecordOnly;
        c.detail = "record-only";
        return c;
    case ValueKind::kCounter:
    case ValueKind::kState:
    case ValueKind::kPresence:
    case ValueKind::kBool:
        if (row->value == obs.value) {
            c.verdict = Comparison::Verdict::kMatch;
            c.detail = fmt::format("({}, {}): {}", obs.arm, obs.quantity, obs.value);
        } else {
            c.verdict = Comparison::Verdict::kMismatch;
            c.detail = fmt::format("({}, {}): observed {}, expected {} (pinned by {}={} on {})",
                                   obs.arm, obs.quantity, obs.value, row->value,
                                   row->thread_pin_mechanism, row->thread_pin_value, row->machine);
        }
        return c;
    }
    c.verdict = Comparison::Verdict::kMismatch;
    c.detail = "unreachable value kind";
    return c;
}

// A comma or a newline in any emitted field would split or break the row, and
// the damage would surface late and somewhere else: a report row is copied
// into a committed table, and the reader would then refuse the file at
// derivation time with a column-count error pointing nowhere useful. One of
// these fields is user-supplied (the machine name), so sanitize at emission --
// the same treatment the backend version string already gets when it is read.
std::string sanitize_field(std::string s) {
    for (char &c : s) {
        if (c == ',') {
            c = ';';
        } else if (c == '\n' || c == '\r') {
            c = ' ';
        }
    }
    return s;
}

std::string to_csv_row(const Observation &obs, const std::string &machine,
                       const std::string &backend, const std::string &thread_pin_mechanism,
                       int thread_pin_value, const std::string &commit, const std::string &date) {
    std::string tolerance;
    if (obs.kind == ValueKind::kFloat) {
        tolerance = format_exact(obs.tolerance);
    }
    return fmt::format("{},{},{},{},{},{},{},{},{},{},{}", sanitize_field(obs.arm),
                       sanitize_field(obs.quantity), value_kind_name(obs.kind),
                       sanitize_field(obs.value), tolerance, sanitize_field(machine),
                       sanitize_field(backend), sanitize_field(thread_pin_mechanism),
                       thread_pin_value, sanitize_field(commit), sanitize_field(date));
}

} // namespace hven::rig
