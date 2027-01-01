// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// hven/solver/options_reference.h: the generated options reference, and the range text the
// registry's renderers share. The per-engine rows
// (ipm_option_info, sqp_option_info) are built in src/ipm/ipm_options.cpp and
// src/sqp/sqp_options.cpp, next to the tables they walk; this file reads only their result.

#include <cstddef>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

#include <fmt/format.h>

#include <hven/detail/core/options_registry.h>
#include <hven/detail/solver/option_info_builder.h>
#include <hven/solver/options_reference.h>

namespace hven::detail {

std::string describe_option_range(const OptionRange &r, bool integral) {
    switch (r.kind) {
    case OptionRange::Kind::kAny:
        return "any";
    case OptionRange::Kind::kText:
        return std::string(r.text);
    case OptionRange::Kind::kInterval:
        break;
    }
    if (r.has_lo && r.has_hi) {
        return fmt::format("{}{}, {}{}", r.lo_open ? "(" : "[", format_double(r.lo),
                           format_double(r.hi), r.hi_open ? ")" : "]");
    }
    const std::string bound = fmt::format("{} {}", r.lo_open ? ">" : ">=", format_double(r.lo));
    if (integral)
        return bound;
    return r.finite ? "finite, " + bound : bound + " (+inf allowed)";
}

} // namespace hven::detail

namespace hven {

namespace {

// A table cell: the pipe is the one character Markdown reads inside one.
std::string cell(std::string_view text) {
    std::string out;
    for (const char c : text) {
        if (c == '|')
            out += '\\';
        out += c;
    }
    return out;
}

std::string code(std::string_view text) { return "`" + cell(text) + "`"; }

// A description cell: a row's doc keeps its header comment's line structure (lines separated by
// '\n', paragraphs by an empty line). A table cell is one line, so the lines of a paragraph are
// joined by one space (each line's leading spaces dropped) and the paragraphs by `<br><br>`.
std::string doc_cell(std::string_view doc) {
    std::string out;
    bool paragraph_break = false;
    std::size_t start = 0;
    while (start <= doc.size()) {
        std::size_t end = doc.find('\n', start);
        if (end == std::string_view::npos)
            end = doc.size();
        std::string_view line = doc.substr(start, end - start);
        const std::size_t first = line.find_first_not_of(' ');
        line = first == std::string_view::npos ? std::string_view{} : line.substr(first);
        if (line.empty()) {
            paragraph_break = !out.empty();
        } else {
            if (paragraph_break)
                out += "<br><br>";
            else if (!out.empty())
                out += ' ';
            out += line;
            paragraph_break = false;
        }
        start = end + 1;
    }
    return cell(out);
}

void emit(std::ostream &os, const std::string &text) {
    os.write(text.data(), static_cast<std::streamsize>(text.size()));
}

constexpr std::string_view kCommonPrefix = "common.";

bool is_common(const OptionInfo &o) { return o.name.rfind(kCommonPrefix, 0) == 0; }

void table_header(std::ostream &os, bool two_defaults) {
    if (two_defaults) {
        emit(os, "| Option | Type | IPM default | SQP default | Range | Description |\n"
                 "|---|---|---|---|---|---|\n");
    } else {
        emit(os, "| Option | Type | Default | Range | Description |\n"
                 "|---|---|---|---|---|\n");
    }
}

void section(std::ostream &os, const std::vector<OptionInfo> &rows, OptionTier tier) {
    table_header(os, false);
    for (const OptionInfo &o : rows) {
        if (is_common(o) || o.tier != tier)
            continue;
        emit(os, fmt::format("| {} | {} | {} | {} | {} |\n", code(o.name), code(o.type),
                             code(o.default_value), cell(o.range), doc_cell(o.doc)));
    }
    emit(os, "\n");
}

constexpr std::string_view kExperimentalPromise =
    "Experimental keys (`experimental.`) may be added, changed, given a new default, or removed in "
    "**any** release, a patch included. They are not subject to deprecation. Each change has a "
    "CHANGELOG line. A removed key is refused with the name of its replacement, never ignored. Set "
    "them through the typed keys of `<hven/experimental/options.h>` (a header the umbrella does "
    "not include: including it is the opt-in) or by name "
    "(`options.experimental.set(\"<key>\", \"<value>\")`, the options dump's spelling). Only "
    "explicitly set keys are stored and printed by `dump_options`.\n\n";

// The `experimental` member's own doc, as Markdown paragraphs (the cell's paragraph breaks become
// blank lines).
std::string doc_paragraphs(std::string_view doc) {
    std::string text = doc_cell(doc);
    std::string out;
    constexpr std::string_view kBreak = "<br><br>";
    std::size_t start = 0;
    for (std::size_t at = text.find(kBreak); at != std::string::npos;
         start = at + kBreak.size(), at = text.find(kBreak, start))
        out += text.substr(start, at - start) + "\n\n";
    return out + text.substr(start) + "\n\n";
}

void experimental_section(std::ostream &os, const std::vector<OptionInfo> &rows,
                          const std::string &member_doc) {
    emit(os, std::string(kExperimentalPromise));
    emit(os, "The `experimental` member: " + doc_paragraphs(member_doc));
    bool any = false;
    for (const OptionInfo &o : rows) {
        if (o.tier != OptionTier::kExperimental)
            continue;
        if (!any)
            emit(os, "| Option | Type | Default | Range | Since | Description |\n"
                     "|---|---|---|---|---|---|\n");
        any = true;
        emit(os, fmt::format("| {} | {} | {} | {} | {} | {} |\n", code(o.name), code(o.type),
                             code(o.default_value), cell(o.range), cell(o.since), doc_cell(o.doc)));
    }
    emit(os, any ? "\n" : "None in this release.\n\n");
}

} // namespace

void write_options_reference(std::ostream &os) {
    const std::vector<OptionInfo> &ipm = ipm_option_info();
    const std::vector<OptionInfo> &sqp = sqp_option_info();

    emit(os, "# hven options reference\n\n"
             "<!-- GENERATED by `hven_options_reference` (`cmake --build <dir> --target "
             "options-reference`); do not edit. A test fails when this file and the generator's "
             "output differ. -->\n\n"
             "Every field of `IpmOptions` and `SqpOptions`, read off the tables the options dump "
             "is written over. Names are the dumped names (`dump_options`); a nested struct is "
             "flattened under its member name. Defaults are the value-initialized structs'. A "
             "range describes the accepted values; an `optional` field's range describes its "
             "engaged value and `unset` is always allowed. This page is the contract for every "
             "option.\n\n"
             "The interior-point options are in `hven/ipm/ipm_options.h`, the SQP options in "
             "`hven/sqp/sqp_options.h`, the shared ones in `hven/solver/common_options.h`, and "
             "the QP-layer ones (`qp.`, `advanced.ipqp.`) in `hven/qp/qp_options.h` and "
             "`hven/qp/qp_types.h`. The rows are also available as data: `ipm_option_info()` and "
             "`sqp_option_info()` in `hven/solver/options_reference.h`.\n\n");

    // ---- common ----
    emit(os, "## Common options (`common.`)\n\n"
             "Shared by both engines, spelled once; where the defaults or ranges differ they are "
             "given per engine.\n\n");
    table_header(os, true);
    for (const OptionInfo &a : ipm) {
        if (!is_common(a))
            continue;
        const OptionInfo *b = nullptr;
        for (const OptionInfo &s : sqp) {
            if (s.name == a.name)
                b = &s;
        }
        if (b == nullptr)
            continue;
        const std::string range =
            a.range == b->range ? a.range : "IPM: " + a.range + "; SQP: " + b->range;
        emit(os, fmt::format("| {} | {} | {} | {} | {} | {} |\n", code(a.name), code(a.type),
                             code(a.default_value), code(b->default_value), cell(range),
                             doc_cell(a.doc)));
    }
    emit(os, "\n`common.threads` = 0 on the interior-point engine chooses the smaller of "
             "`HVEN_DEFAULT_IPM_THREADS` (8) and the physical cores this process may use, at "
             "least 1; on the SQP engine it leaves the backend's own default alone. Any count of 0 "
             "or more is accepted, with no warning. With MKL the sparse factorization uses at most "
             "6 threads, whatever the count: "
             "[concurrency.md](concurrency.md#how-many-threads-a-factorization-uses) says why, and "
             "what else the count reaches. On small problems fewer threads can be faster.\n\n");
    emit(os,
         "### What `optimality_tol` and `feasibility_tol` test, and what `optimal` guarantees\n\n"
         "Both engines compare the tolerances with measures of the problem they actually "
         "solve, which is the scaled problem when scaling is on (the trace's `stationarity`, "
         "`feasibility`, `complementarity` keys and the console's `_scl` columns). On an "
         "unscaled solve those are your units. On the SQP engine scaling is on when "
         "`row_scaling` is set or when `column_scaling` installs column factors (`kAlways`, or "
         "`kAuto` when the start Jacobian's column spread reaches `column_scaling_threshold`; "
         "`result.scaling` says which). An SQP `optimal`, unless "
         "`sqp.relative_optimality_test` is set, then guarantees: the scaled "
         "stationarity and NLP complementarity are <= `optimality_tol` (complementarity: each "
         "inequality multiplier times its row's slack, and, for each variable within "
         "`feasibility_tol` of the side its bound multiplier pays for, that multiplier times the "
         "distance to that side, the largest of them; a bound multiplier that pays for a side "
         "the variable is not near counts in full, as |z|, in the stationarity and is not "
         "multiplied by the distance; a bound's product is new in v0.2.3); the scaled "
         "feasibility "
         "and, on any scaled solve, the caller-unit feasibility (rows and box) are <= "
         "`feasibility_tol`; and (on every scaled solve since v0.2.2; on a column-scaled one "
         "before) every component j of the caller-unit "
         "Lagrangian gradient has |r_j| <= `optimality_tol`, as on an unscaled solve (up to "
         "v0.2.2 a component could also pass by being small against the terms it sums); the "
         "complementarity in your units (the scaled one over the objective factor, the bounds' "
         "products also over the variables near a side in your units) is <= "
         "`optimality_tol` (since v0.2.2); and the inequality multipliers' sign test is read "
         "in your units. A point the "
         "scaled test passes and whose stationarity these tests refuse first has its multipliers "
         "re-estimated (a refusal by complementarity alone is not polished) by "
         "least squares at the same x (`stationarity_polishes`; adopted only when every test "
         "passes at the new prices, `stationarity_polish_adoptions`); otherwise the refusal is "
         "counted in `scaled_convergence_refusals` and the solve iterates on, and a window of 10 "
         "refused majors that each left x unchanged to rounding level (componentwise 10 eps "
         "max(1, |x_j|)) while the refusing measure did not fall by 10% ends the solve `stalled` "
         "(stop "
         "reason `caller_stationarity_stalled`, the message naming the measure that refused; "
         "`acceptable` when the point passes the acceptable tier in your units). An SQP "
         "`acceptable` on a scaled solve "
         "passes the acceptable tolerances in your units: the feasibility as above, every "
         "stationarity component <= "
         "`termination.acceptable_stationarity_tol`, and the complementarity at "
         "`termination.acceptable_complementarity_tol`. The test reads the scaled numbers; the "
         "result reports the stationarity from the returned multipliers. The result's "
         "`stationarity`, `feasibility` and "
         "`complementarity` fields are re-measured in your units at the returned point and "
         "multipliers, so check them when the bound matters. (`convergence` is in your units "
         "too; without column scaling it describes the inequality multipliers before the "
         "negative ones were set to zero.) On an optimal "
         "exit they are always measured (finite). On the interior-point engine the problem is "
         "scaled under the experimental `ipm.gradient_scaling`, and by an `objective_scale` "
         "other than 1 (the objective alone; its caller-unit tests since v0.2.3). On such a "
         "solve its `optimal` guarantees the scaled stationarity and "
         "complementarity <= `optimality_tol` and the scaled feasibility and the violation of the "
         "declared variable bounds <= `feasibility_tol`, "
         "and, as Ipopt's, the caller-unit stationarity <= 1, constraint violation <= 1e-4 and "
         "complementarity <= 1e-4. These three bounds are fixed and are not your tolerances: with "
         "an objective factor below 1 the caller-unit stationarity and complementarity can be "
         "`optimality_tol` over the factor, up to the bounds, and under `ipm.gradient_scaling` "
         "the caller-unit feasibility can exceed `feasibility_tol`, by at most 1e-4. Its "
         "`acceptable` "
         "needs every iterate of the window inside the four `termination.acceptable_*_tol` "
         "tolerances both scaled and in your units (stationarity and complementarity over the "
         "objective factor, the equality and inequality rows' violation), where Ipopt's "
         "unscaled acceptable caps are the looser 1e10, 1e-2 and 1e-2. Where the last phase of an "
         "interior-point solve was a feasibility phase (`IpmPhase::kSolve`), `optimal` and "
         "`acceptable` say nothing about optimality: the stationarity is reported as NaN.\n\n"
         "The test is made in double precision. On any solve, scaled or not, the true "
         "stationarity can exceed `optimality_tol` by the rounding of the terms it sums: about "
         "1e-16 times |grad f_j| + sum_i |J_ij lambda_i|, plus the rounding of your own "
         "derivatives, that of J multiplied by |lambda|. From terms of about 1e10 on, this is "
         "more than 1e-6, and it has no fixed limit. The reported value has the same rounding: "
         "it can read 0. On a scaled SQP solve no `optimal` or `acceptable` is returned with a "
         "value above the tolerance of that word; on an interior-point solve with objective or "
         "row scaling the value can lie above the tolerance. The complementarity and the bound on "
         "`f` hold up to the same rounding."
         "\n\n");

    emit(os, "## Interior-point engine: user options\n\n"
             "The stable tier: these fields change only at a breaking release (a patch release may "
             "change a default value, declared in the CHANGELOG), and every change "
             "is listed in that release's migration guide ([stability.md](stability.md)).\n\n");
    section(os, ipm, OptionTier::kUser);
    emit(os, "## Interior-point engine: advanced options\n\n"
             "The advanced tier (`advanced.`): these fields may change at any breaking release "
             "without a deprecation period, and never change in a patch release except a default "
             "value declared in the CHANGELOG (the layout is fixed within a patch series).\n\n");
    section(os, ipm, OptionTier::kAdvanced);
    emit(os, "## SQP engine: user options\n\n"
             "The stable tier, including the `qp.` block: these fields change only at a breaking "
             "release (a patch release may change a default value, declared in the CHANGELOG), "
             "and every change is listed in that release's migration guide.\n\n");
    section(os, sqp, OptionTier::kUser);
    emit(os, "## SQP engine: advanced options\n\n"
             "The advanced tier (`advanced.`, including `advanced.ipqp.`): these fields may "
             "change at any breaking release without a deprecation period, and never change in a "
             "patch release except a default value declared in the CHANGELOG (the layout is "
             "fixed within a patch series).\n\n");
    section(os, sqp, OptionTier::kAdvanced);
    emit(os, "## Interior-point engine: experimental options (`experimental.`)\n\n");
    experimental_section(os, ipm, detail::ipm_experimental_member_doc());
    emit(os, "## SQP engine: experimental options (`experimental.`)\n\n");
    experimental_section(os, sqp, detail::sqp_experimental_member_doc());
    emit(os, "## Removed experimental options\n\n"
             "Every experimental key a release removed, graduated or retyped. Naming one is "
             "refused with the replacement below.\n\n");
    const std::vector<RemovedExperimentalOption> &removed = removed_experimental_options();
    if (removed.empty()) {
        emit(os, "None.\n\n");
    } else {
        emit(os, "| Option | Kind | In | Replacement |\n|---|---|---|---|\n");
        for (const RemovedExperimentalOption &r : removed)
            emit(os, fmt::format("| {} | {} | {} | {} |\n", code(r.name), r.kind,
                                 cell(r.removed_in), cell(r.replacement)));
        emit(os, "\n");
    }

    // ---- enumerator legend: every enum type that appears, once, in first-seen order ----
    emit(os, "## Enumerators\n\n| Type | Enumerators |\n|---|---|\n");
    std::vector<std::string> seen;
    for (const std::vector<OptionInfo> *rows : {&ipm, &sqp}) {
        for (const OptionInfo &o : *rows) {
            constexpr std::string_view kOneOf = "one of ";
            if (o.range.rfind(kOneOf, 0) != 0)
                continue;
            bool dup = false;
            for (const std::string &t : seen)
                dup = dup || t == o.type;
            if (dup)
                continue;
            seen.push_back(o.type);
            emit(os,
                 fmt::format("| {} | {} |\n", code(o.type), cell(o.range.substr(kOneOf.size()))));
        }
    }
    emit(os, "\n`IpmOptions::phases` is a list of `kOptimize` and `kSolve`.\n");
}

} // namespace hven
