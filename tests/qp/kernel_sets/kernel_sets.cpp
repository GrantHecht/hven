// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// kernel_sets.cpp -- solves sets of problems with a known answer (support/known_answers.h) with the
// optimality phase of the QP kernel, from a cold start with the default options, and judges every
// end. A tool, not a test:
//
//   hven_qp_kernel_sets [--count N] [--first K] [--family NAME] [--truth NAME] [--quiet]
//                       [--list-unbounded]
//
// --count  problems of each family and each answer, 1000 if not given
// --first  the number of the first one, 0 if not given
// --family dependent, linear, small, convex, indefinite or recorded (six unbounded ones, numbers 0
//          to 5); --truth bounded, unbounded or infeasible
// --quiet  only the lines of the problems whose end is not right and claims something
// --list-unbounded  a wrong "unbounded" is counted and listed, but does not make the program fail:
//          for a version of the kernel that does not prove the word
//
// "row violation" is the kernel's own number, summed exactly; "beyond": a row fails the test with
// the tolerance, which grows with the point. "above known" and "allowed" are formed in double and
// are for the reader only: every judgement is exact.
//
// ONLY THE ORDINARY MODE of the kernel is run. A table without a wrong end says nothing about a
// mode in which other ratio tests are used.
//
// One line for each problem, then the ends by status and reason and the judgements in tables, then
// every wrong end with the arguments that repeat it alone. What counts as "optimal", and where an
// exact checker of an end is called, stands in ends.h.
//
// Exit status: 0; 1 if an end is wrong or its report of the second order is, if an end says
// "optimal" with a row beyond its tolerance, if a solve threw, or if the exact checker refused one.
// Also 1 if an end kOptimal was not judged as "optimal" or not checked, and if 100 bounded problems
// or more were solved and none was called optimal: then the table shows nothing. "Optimal" on an
// unbounded problem is listed but not counted as wrong where the tolerances explain it
// (EXPLAINED_OPTIMAL) and where x can be a local minimizer (LOCAL_OPTIMAL): both need a reader. The
// numbers of these and of the ends without an answer never make the program fail; they stand in the
// table. 2 for wrong arguments, or if no problem fits them; 3 for an error of the program itself, a
// certificate that proves nothing among them.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <fmt/format.h>

#include <hven/detail/qp/kernel/optimality_phase.h>

#include "qp/kernel_sets/ends.h"
#include "qp/support/known_answers.h"
#include "qp/support/known_answers_recorded.h"

namespace {

using namespace hven::known_answers;
using namespace hven::detail::kernel;

struct Arguments {
    int count = 1000;
    int first = 0;
    std::optional<Family> family;
    std::optional<Truth> truth;
    bool quiet = false;
    bool list_unbounded = false;
};

// Whole numbers below 10^6: the numbers of a family.
std::optional<int> number(std::string_view text) {
    int out = 0;
    if (text.empty() || text.size() > 6) {
        return std::nullopt;
    }
    for (const char c : text) {
        if (c < '0' || c > '9') {
            return std::nullopt;
        }
        out = 10 * out + (c - '0');
    }
    return out;
}

std::optional<Arguments> read_arguments(int argc, char **argv) {
    Arguments out;
    for (int k = 1; k < argc; ++k) {
        const std::string_view name = argv[k];
        if (name == "--quiet") {
            out.quiet = true;
            continue;
        }
        if (name == "--list-unbounded") {
            out.list_unbounded = true;
            continue;
        }
        if (++k == argc) {
            return std::nullopt;
        }
        const std::string_view value = argv[k];
        if (name == "--count" || name == "--first") {
            const std::optional<int> v = number(value);
            if (!v) {
                return std::nullopt;
            }
            (name == "--count" ? out.count : out.first) = *v;
        } else if (name == "--family") {
            for (const Family f : kFamilies) {
                out.family = value == name_of(f) ? f : out.family;
            }
            if (value == name_of(Family::kRecorded)) {
                out.family = Family::kRecorded;
            }
            if (!out.family || value != name_of(*out.family)) {
                return std::nullopt;
            }
        } else if (name == "--truth") {
            for (const Truth t : kTruths) {
                out.truth = value == name_of(t) ? t : out.truth;
            }
            if (!out.truth || value != name_of(*out.truth)) {
                return std::nullopt;
            }
        } else {
            return std::nullopt;
        }
    }
    if (out.count == 0 || out.first + out.count > 1000000) {
        return std::nullopt;
    }
    return out;
}

const char *name_of(KernelStatus s) {
    switch (s) {
    case KernelStatus::kFeasible:
        return "feasible";
    case KernelStatus::kInfeasible:
        return "infeasible";
    case KernelStatus::kIterationLimit:
        return "iteration_limit";
    case KernelStatus::kNumericalError:
        return "numerical_error";
    case KernelStatus::kSizeLimit:
        return "size_limit";
    case KernelStatus::kOptimal:
        return "optimal";
    case KernelStatus::kInexact:
        return "inexact";
    case KernelStatus::kNoVerdict:
        return "no_verdict";
    }
    return "?";
}

std::string end_of(const KernelResult &r) {
    std::string out = fmt::format("{}/{}", name_of(r.status), to_string(r.reason));
    if (r.reason == KernelReason::kBasis) {
        out += fmt::format(":{}", hven::detail::basis::to_string(r.basis_reason));
    }
    return out;
}

// Of the problems of one family with one answer.
struct Row {
    int problems = 0;
    int threw = 0;
    std::array<int, kJudgements> judged{};
    int no_answer_at_known = 0; // ends without an answer whose point is as good as the known one
    int beyond_rows = 0;        // ends that claim a minimizer with a row beyond its tolerance
    int indicated = 0;
    int indicated_at_known = 0;
    int indicated_unknown = 0; // the result does not say
    int checked = 0;
    int refused = 0; // by the exact checker
    long long iterations = 0;
    std::map<std::string, int> ends;
};

struct Totals {
    std::map<Judgement, std::vector<std::string>> wrong; // the arguments that repeat it
    std::vector<std::string> beyond;     // "optimal" with a row beyond its tolerance
    std::vector<std::string> not_judged; // kOptimal, but not judged as that or not checked
    int bounded = 0;
    int bounded_optimal = 0;
    std::vector<std::string> refused;
    std::vector<std::string> threw;
};

void solve_one(const Problem &p, bool quiet, Row &row, Totals &totals) {
    const std::string which = fmt::format("--family {} --truth {} --first {} --count 1",
                                          name_of(p.family), name_of(p.truth), p.number);
    const Known known = check_certificate(p);
    const Stored stored(p);
    const KernelInput in = stored.input();
    ++row.problems;
    const std::string head = fmt::format("{} {} {} n {} m {}", name_of(p.family), name_of(p.truth),
                                         p.number, p.n(), p.m());
    KernelResult r;
    try {
        r = minimize(in, KernelStart{});
    } catch (const std::exception &e) {
        ++row.threw;
        ++row.ends["threw"];
        totals.threw.push_back(which);
        fmt::print("{} | threw {}\n", head, e.what());
        return;
    }
    const std::string end = end_of(r);
    ++row.ends[end];
    row.iterations += r.iterations;
    const Claim claim = hven::kernel_sets::claim_of(r);
    const bool optimal = r.status == KernelStatus::kOptimal; // not by ends.h, which it tests
    const Tolerances tolerance{in.feasibility_tolerance, 10.0 * in.optimality_tolerance};
    const Verdict v = judge(p, known, claim, r.x, tolerance, hven::kernel_sets::report_of(r));
    ++row.judged[static_cast<std::size_t>(v.what)];
    row.no_answer_at_known += v.what == Judgement::kNoAnswer && v.at_known ? 1 : 0;
    const bool rows_met = hven::kernel_test::accepts(in, r.x, r.snapped);
    const bool beyond = claim == Claim::kOptimal && !rows_met;
    if (beyond) {
        ++row.beyond_rows;
        totals.beyond.push_back(which);
    }
    const std::optional<bool> indicated = hven::kernel_sets::only_indicated(r);
    row.indicated_unknown += indicated ? 0 : 1;
    row.indicated += indicated.value_or(false) ? 1 : 0;
    row.indicated_at_known += indicated.value_or(false) && v.at_known ? 1 : 0;

    const bool wrong = v.what != Judgement::kRight && v.what != Judgement::kNoAnswer;
    if (wrong) {
        totals.wrong[v.what].push_back(which);
    }
    const std::optional<std::string> defect = hven::kernel_sets::check_end(p, in, r);
    row.checked += defect ? 1 : 0;
    if (optimal != (claim == Claim::kOptimal) || optimal != defect.has_value()) {
        totals.not_judged.push_back(which);
    }
    totals.bounded += p.truth == Truth::kBounded ? 1 : 0;
    totals.bounded_optimal += p.truth == Truth::kBounded && optimal ? 1 : 0;
    const bool refused = defect && !defect->empty();
    if (refused) {
        ++row.refused;
        totals.refused.push_back(which);
    }
    if (quiet && !wrong && !beyond && !refused) {
        return;
    }
    std::string line = fmt::format("{} | {} | iterations {} superbasics {} | {}", head, end,
                                   r.iterations, r.superbasics, name_of(v.what));
    if (p.truth == Truth::kBounded) {
        line += fmt::format(" | above known {:.6g} allowed {:.6g}{}", v.excess, v.allowance,
                            v.at_known ? " at_known" : "");
    }
    line += v.refuted ? " | refuted by the ray" : "";
    line +=
        fmt::format(" | row violation {:.3g}{}", r.row_violation_abs, rows_met ? "" : " beyond");
    if (indicated.value_or(false)) {
        line += " | only_indicated";
    }
    if (refused) {
        line += " | CHECKER " + *defect;
    }
    fmt::print("{}\n", line);
}

using Table = std::vector<std::pair<std::string, Row>>;

void print_tables(const Table &table) {
    fmt::print("\nENDS by status and reason (ordinary mode)\n");
    for (const auto &[name, row] : table) {
        for (const auto &[end, count] : row.ends) {
            fmt::print("{:<24} {:<46} {:>7}\n", name, end, count);
        }
    }
    fmt::print("\nJUDGEMENTS (ordinary mode)\n{:<24} {:>7}", "", "number");
    for (std::size_t j = 0; j < kJudgements; ++j) {
        fmt::print(" {:>{}}", name_of(static_cast<Judgement>(j)),
                   std::string_view(name_of(static_cast<Judgement>(j))).size());
    }
    fmt::print("\n");
    for (const auto &[name, row] : table) {
        fmt::print("{:<24} {:>7}", name, row.problems);
        for (std::size_t j = 0; j < kJudgements; ++j) {
            fmt::print(" {:>{}}", row.judged[j],
                       std::string_view(name_of(static_cast<Judgement>(j))).size());
        }
        fmt::print("\n");
    }
    // only_indicated: not called optimal for want of a proof of the second order, and nothing else.
    fmt::print("\n{:<24} {:>14} {:>14} {:>16} {:>11} {:>7} {:>7} {:>6} {:>10}\n", "",
               "only_indicated", "of_these_known", "no_answer_known", "rows_beyond", "checked",
               "refused", "threw", "iterations");
    for (const auto &[name, row] : table) {
        const bool said = row.indicated_unknown == 0;
        fmt::print("{:<24} {:>14} {:>14} {:>16} {:>11} {:>7} {:>7} {:>6} {:>10}\n", name,
                   said ? std::to_string(row.indicated) : "not_reported",
                   said ? std::to_string(row.indicated_at_known) : "not_reported",
                   row.no_answer_at_known, row.beyond_rows,
                   row.checked == 0 ? "none" : std::to_string(row.checked), row.refused, row.threw,
                   row.iterations);
    }
}

void print_list(const char *what, const std::vector<std::string> &which) {
    if (!which.empty()) {
        fmt::print("\n{} {}\n", what, which.size());
        for (const std::string &w : which) {
            fmt::print("  {}\n", w);
        }
    }
}

int run(const Arguments &a) {
    Table table;
    Totals totals;
    fmt::print("QP kernel, ORDINARY MODE only, cold start, default options\n");
    for (const Family family : kFamilies) {
        for (const Truth truth : kTruths) {
            if ((a.family && *a.family != family) || (a.truth && *a.truth != truth)) {
                continue;
            }
            Row row;
            for (int k = a.first; k < a.first + a.count; ++k) {
                solve_one(make_problem(family, truth, k), a.quiet, row, totals);
            }
            table.emplace_back(fmt::format("{} {}", name_of(family), name_of(truth)),
                               std::move(row));
        }
    }
    if ((!a.family || *a.family == Family::kRecorded) &&
        (!a.truth || *a.truth == Truth::kUnbounded) && a.first < kRecorded) {
        Row row;
        for (int k = a.first; k < std::min(a.first + a.count, kRecorded); ++k) {
            solve_one(recorded_problem(k), a.quiet, row, totals);
        }
        table.emplace_back("recorded unbounded", std::move(row));
    }
    int problems = 0;
    for (const auto &[name, row] : table) {
        problems += row.problems;
    }
    if (problems == 0) {
        std::fputs("hven_qp_kernel_sets: no problem fits the arguments\n", stderr);
        return 2;
    }
    print_tables(table);
    bool failed = !totals.beyond.empty() || !totals.refused.empty() || !totals.threw.empty();
    for (const auto &[what, which] : totals.wrong) {
        print_list(name_of(what), which);
        failed = failed ||
                 !(what == Judgement::kOptimalExplained || what == Judgement::kOptimalLocally ||
                   (what == Judgement::kUnboundedWithout && a.list_unbounded));
    }
    print_list("OPTIMAL_BEYOND_A_ROW", totals.beyond);
    print_list("REFUSED_BY_THE_CHECKER", totals.refused);
    print_list("THREW", totals.threw);
    print_list("NOT_JUDGED_AS_OPTIMAL", totals.not_judged);
    failed = failed || !totals.not_judged.empty();
    if (totals.bounded >= 100 && totals.bounded_optimal == 0) {
        fmt::print("\nNO OPTIMAL END in {} bounded problems\n", totals.bounded);
        failed = true;
    }
    return failed ? 1 : 0;
}

} // namespace

int main(int argc, char **argv) {
    try {
        const std::optional<Arguments> a = read_arguments(argc, argv);
        if (!a) {
            std::fputs("usage: hven_qp_kernel_sets [--count N] [--first K] [--family NAME] "
                       "[--truth NAME] [--quiet] [--list-unbounded]\n",
                       stderr);
            return 2;
        }
        return run(*a);
    } catch (const std::exception &e) {
        std::fprintf(stderr, "hven_qp_kernel_sets: %s\n", e.what());
        return 3;
    }
}
