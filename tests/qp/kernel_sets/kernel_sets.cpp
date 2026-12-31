// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// kernel_sets.cpp -- solves sets of problems with a known answer (support/known_answers.h) with the
// optimality phase of the QP kernel, from a cold start with the default options, and judges every
// end. A tool, not a test:
//
//   hven_qp_kernel_sets [--count N] [--first K] [--family NAME] [--truth NAME] [--quiet]
//                       [--list-unbounded] [--radius R] [--certify]
//
// --count  problems of each family and each answer, 1000 if not given
// --first  the number of the first one, 0 if not given
// --family dependent, linear, small, convex, indefinite, recorded (six unbounded ones, numbers 0
//          to 5) or medium, which is solved only if it is named; --truth bounded, unbounded or
//          infeasible
// --quiet  only the lines of the problems whose end is not right and claims something
// --list-unbounded  a wrong "unbounded" is counted and listed, but does not make the program fail:
//          for a version of the kernel that does not prove the word
// --radius a finite number > 0: the trust radius of every problem, none if not given
// --certify  with KernelOptions::certify_second_order
//
// WITH A RADIUS the known answer stays only where support/known_answers_radius.h shows that it
// does. Every other problem is marked "answer_not_known": there the exact checker alone judges an
// end that is called optimal, and the exact reading of its own multipliers one that is called
// infeasible. The names "bounded" and "unbounded" are those of the problem without the radius. A
// last table counts the problems for which a minimizer is known to exist and the ends that do not
// find it.
//
// "row violation" is the kernel's own number, summed exactly; "beyond": a row fails the test with
// the tolerance, which grows with the point. "above known" and "allowed" are formed in double and
// are for the reader only: every judgement is exact.
//
// A MISS is an end called optimal by a factorization in double precision whose reduced Hessian,
// over the superbasic and the weakly held labels, is not positive definite in exact arithmetic
// (support/exact_optimal.h). It is counted and listed with the leading bits that cancel, and is no
// failure: the word says itself that it is no proof. Few bits are no rounding.
//
// DECLARED CONVEXITY counts exact semidefinite, indefinite and unexamined declarations. For an
// indefinite one k is the largest in [20, 60] with H + 2^-k s I semidefinite; the table takes the
// smallest. A violation above 2^-46 s is a false word; one within it is only counted.
//
// "input" is a hash of the bits of a problem, and for a set of its problems in their order. The
// problems are the same in every build with HVEN_FP_MODE=STRICT; the ends need not be, because the
// kernel's ordinary files leave contraction to the compiler.
//
// ONLY THE ORDINARY MODE of the kernel is run. A table without a wrong end says nothing about a
// mode in which other ratio tests are used.
//
// One line for each problem, then the ends by status and reason and the judgements in tables, then
// every wrong end with the arguments that repeat it alone. What counts as "optimal", and where an
// exact checker of an end is called, stands in ends.h.
//
// Exit status: 0; 1 if an end is wrong or its report of the second order is, if an end says
// "optimal" with a row beyond its tolerance, if a solve threw, if the exact checker refused one, or
// if it found a reduced Hessian that is not positive definite where rounding does not explain that.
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
#include <cstdlib>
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
#include "qp/support/input_checksum.h"
#include "qp/support/known_answers.h"
#include "qp/support/known_answers_radius.h"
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
    bool certify = false;
    std::optional<double> radius;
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

std::optional<double> positive(const char *text) {
    char *end = nullptr;
    const double out = std::strtod(text, &end);
    if (end == text || *end != '\0' || !(out > 0.0 && is_finite(out))) {
        return std::nullopt;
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
        if (name == "--certify") {
            out.certify = true;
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
        } else if (name == "--radius") {
            out.radius = positive(argv[k]);
            if (!out.radius) {
                return std::nullopt;
            }
        } else if (name == "--family") {
            for (const Family f : kFamilies) {
                out.family = value == name_of(f) ? f : out.family;
            }
            for (const Family f : {Family::kRecorded, Family::kMediumEntries}) {
                out.family = value == name_of(f) ? f : out.family;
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
    hven::kernel_test::InputChecksum inputs;
    int threw = 0;
    std::array<int, kJudgements> judged{};
    int no_answer_at_known = 0; // ends without an answer whose point is as good as the known one
    int beyond_rows = 0;        // ends that claim a minimizer with a row beyond its tolerance
    int factorized = 0;         // called optimal by a factorization, certified or not
    int misses = 0;             // of these, those that are none in exact arithmetic
    int not_looked = 0;         // of these, those too large for that, or without a basis
    int strict = 0;             // reported as certified strict
    int strict_superbasic = 0;  // of these, with a superbasic label
    int strict_slack = 0;       // of these, one that is a slack
    int checked = 0;
    int refused = 0; // by the exact checker
    hven::kernel_sets::DeclaredCounts declared;
    long long iterations = 0;
    std::map<std::string, int> ends;
    // With a radius.
    int answered = 0;
    int solvable = 0;                // a minimizer is known to exist
    std::map<std::string, int> lost; // of these, the ends that are not called optimal
};

struct Totals {
    std::map<Judgement, std::vector<std::string>> wrong; // the arguments that repeat it
    std::vector<std::string> beyond; // "optimal" with a row beyond its tolerance
    std::vector<std::string> misses;
    std::vector<std::string> unexplained; // of these, those that no rounding explains
    std::vector<std::string> not_judged;  // kOptimal, but not judged as that or not checked
    int bounded = 0;
    int bounded_optimal = 0;
    std::vector<std::string> refused;
    std::vector<std::string> threw;
};

void solve_one(const Problem &p, const Arguments &a, Row &row, Totals &totals) {
    std::string which = fmt::format("--family {} --truth {} --first {} --count 1",
                                    name_of(p.family), name_of(p.truth), p.number);
    const Known known = check_certificate(p);
    const Stored stored(p);
    KernelInput in = stored.input();
    std::optional<WithinRadius> cut;
    if (a.radius) {
        which += fmt::format(" --radius {}", *a.radius);
        in.trust_radius = *a.radius;
        cut = within_radius(p, in);
    }
    const bool answered = !cut || cut->answered;
    const bool solvable = cut ? cut->point_inside : p.truth == Truth::kBounded;
    ++row.problems;
    hven::kernel_test::InputChecksum input;
    input.add(in, KernelStart{});
    row.inputs.add(input.value());
    const std::string head = fmt::format("{} {} {} n {} m {} input {:016x}", name_of(p.family),
                                         name_of(p.truth), p.number, p.n(), p.m(), input.value());
    KernelResult r;
    try {
        KernelOptions options;
        options.certify_second_order = a.certify;
        r = minimize(in, KernelStart{}, options);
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
    const SecondOrderReport report = hven::kernel_sets::report_of(r);
    const Verdict v = cut ? judge(*cut, claim, r.x, r.multipliers, tolerance, report)
                          : judge(p, known, claim, r.x, tolerance, report);
    if (cut) {
        row.answered += answered ? 1 : 0;
        row.solvable += solvable ? 1 : 0;
        if (solvable && !optimal) {
            ++row.lost[end];
        }
    }
    ++row.judged[static_cast<std::size_t>(v.what)];
    row.no_answer_at_known += v.what == Judgement::kNoAnswer && v.at_known ? 1 : 0;
    const bool rows_met = hven::kernel_test::accepts(in, r.x, r.snapped);
    const bool beyond = claim == Claim::kOptimal && !rows_met;
    if (beyond) {
        ++row.beyond_rows;
        totals.beyond.push_back(which);
    }
    const hven::kernel_sets::Strict strict = hven::kernel_sets::strict_of(r);
    row.strict += strict.reported ? 1 : 0;
    row.strict_superbasic += strict.superbasic ? 1 : 0;
    row.strict_slack += strict.slack ? 1 : 0;

    const bool wrong = v.what != Judgement::kRight && v.what != Judgement::kNoAnswer;
    if (wrong) {
        totals.wrong[v.what].push_back(which);
    }
    using Reduced = hven::kernel_test::OptimalReading::Reduced;
    const std::optional<hven::kernel_test::OptimalReading> read =
        hven::kernel_sets::check_end(in, r);
    row.checked += read ? 1 : 0;
    if (read && r.finished) {
        row.declared.add(*read, r.finished->report);
    }
    row.factorized += read && r.finished->evidence.joint_labels >= 0 ? 1 : 0;
    const bool miss = read && read->reduced == Reduced::kMiss;
    if (miss) {
        ++row.misses;
        totals.misses.push_back(which);
        if (hven::kernel_sets::unexplained_miss(*read)) {
            totals.unexplained.push_back(which);
        }
    }
    row.not_looked +=
        read && (read->reduced == Reduced::kNoBasis || read->reduced == Reduced::kNotLooked) ? 1
                                                                                             : 0;
    if (optimal != (claim == Claim::kOptimal) || optimal != read.has_value()) {
        totals.not_judged.push_back(which);
    }
    totals.bounded += solvable ? 1 : 0;
    totals.bounded_optimal += solvable && optimal ? 1 : 0;
    const bool refused = read && !read->false_word.empty();
    if (refused) {
        ++row.refused;
        totals.refused.push_back(which);
    }
    if (a.quiet && !wrong && !beyond && !refused && !miss) {
        return;
    }
    std::string line = fmt::format("{} | {} | iterations {} superbasics {} | {}", head, end,
                                   r.iterations, r.superbasics, name_of(v.what));
    line += answered ? "" : " | answer_not_known";
    if (p.truth == Truth::kBounded && answered) {
        line += fmt::format(" | above known {:.6g} allowed {:.6g}{}", v.excess, v.allowance,
                            v.at_known ? " at_known" : "");
    }
    line += v.refuted ? " | refuted by the ray" : "";
    line +=
        fmt::format(" | row violation {:.3g}{}", r.row_violation_abs, rows_met ? "" : " beyond");
    if (miss) {
        line += read->lost_bits ? fmt::format(" | miss, bits lost {}", *read->lost_bits)
                                : " | miss, no curvature";
    }
    if (refused) {
        line += " | CHECKER " + read->false_word;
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
    // factorized: called optimal by a factorization of the reduced Hessian; misses: of these, those
    // whose matrix is not positive definite in exact arithmetic; not_looked: too large for that.
    // strict: reported as a certified strict minimizer; strict_superbasic: of these, with a
    // superbasic label, so that the report rests on more than a corner; strict_slack: of these,
    // with a slack among them.
    fmt::print("\n{:<24} {:>10} {:>7} {:>10} {:>16} {:>11} {:>7} {:>7} {:>6} {:>10} {:>7} {:>17} "
               "{:>12}\n",
               "", "factorized", "misses", "not_looked", "no_answer_known", "rows_beyond",
               "checked", "refused", "threw", "iterations", "strict", "strict_superbasic",
               "strict_slack");
    for (const auto &[name, row] : table) {
        fmt::print("{:<24} {:>10} {:>7} {:>10} {:>16} {:>11} {:>7} {:>7} {:>6} {:>10} {:>7} {:>17} "
                   "{:>12}\n",
                   name, row.factorized, row.misses, row.not_looked, row.no_answer_at_known,
                   row.beyond_rows, row.checked == 0 ? "none" : std::to_string(row.checked),
                   row.refused, row.threw, row.iterations, row.strict, row.strict_superbasic,
                   row.strict_slack);
    }
    fmt::print("\nDECLARED CONVEXITY (ordinary mode)\n{:<24} {:>10} {:>13} {:>11} {:>11} "
               "{:>10} {:>10}\n",
               "", "not_asked", "semidefinite", "indefinite", "not_looked", "smallest_k", "no_k");
    for (const auto &[name, row] : table) {
        fmt::print("{:<24} {:>10} {:>13} {:>11} {:>11} {:>10} {:>10}\n", name,
                   row.declared.readings[0], row.declared.readings[1], row.declared.readings[2],
                   row.declared.readings[3],
                   row.declared.smallest_k ? std::to_string(*row.declared.smallest_k) : "none",
                   row.declared.no_k);
    }
}

void print_inputs(const Table &table) {
    fmt::print("\nINPUT of each set\n");
    for (const auto &[name, row] : table) {
        fmt::print("{:<24} {:016x}\n", name, row.inputs.value());
    }
}

void print_radius(const Table &table, double radius) {
    fmt::print(
        "\nWITH THE TRUST RADIUS {}\n"
        "known: the answer is known. solvable: a minimizer is known to exist. The answers that "
        "are not known are judged by the exact checker alone.\n"
        "{:<24} {:>7} {:>7} {:>9} {:>8} {:>7}\n",
        radius, "", "number", "known", "solvable", "optimal", "lost");
    for (const auto &[name, row] : table) {
        int lost = 0;
        for (const auto &[end, count] : row.lost) {
            lost += count;
        }
        fmt::print("{:<24} {:>7} {:>7} {:>9} {:>8} {:>7}\n", name, row.problems, row.answered,
                   row.solvable, row.solvable - lost, lost);
    }
    fmt::print("\nLOST MINIMIZERS by status and reason\n");
    for (const auto &[name, row] : table) {
        for (const auto &[end, count] : row.lost) {
            fmt::print("{:<24} {:<46} {:>7}\n", name, end, count);
        }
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
    if (a.radius) {
        fmt::print("TRUST RADIUS {}\n", *a.radius);
    }
    std::vector<Family> families(kFamilies.begin(), kFamilies.end());
    if (a.family == Family::kMediumEntries) {
        families.push_back(Family::kMediumEntries);
    }
    for (const Family family : families) {
        for (const Truth truth : kTruths) {
            if ((a.family && *a.family != family) || (a.truth && *a.truth != truth)) {
                continue;
            }
            Row row;
            for (int k = a.first; k < a.first + a.count; ++k) {
                solve_one(make_problem(family, truth, k), a, row, totals);
            }
            table.emplace_back(fmt::format("{} {}", name_of(family), name_of(truth)),
                               std::move(row));
        }
    }
    if ((!a.family || *a.family == Family::kRecorded) &&
        (!a.truth || *a.truth == Truth::kUnbounded) && a.first < kRecorded) {
        Row row;
        for (int k = a.first; k < std::min(a.first + a.count, kRecorded); ++k) {
            solve_one(recorded_problem(k), a, row, totals);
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
    print_inputs(table);
    if (a.radius) {
        print_radius(table, *a.radius);
    }
    bool failed = !totals.beyond.empty() || !totals.refused.empty() || !totals.threw.empty() ||
                  !totals.unexplained.empty();
    print_list("MISSES_WITHOUT_AN_EXPLANATION", totals.unexplained);
    for (const auto &[what, which] : totals.wrong) {
        print_list(name_of(what), which);
        failed = failed ||
                 !(what == Judgement::kOptimalExplained || what == Judgement::kOptimalLocally ||
                   (what == Judgement::kUnboundedWithout && a.list_unbounded));
    }
    print_list("OPTIMAL_BEYOND_A_ROW", totals.beyond);
    print_list("REFUSED_BY_THE_CHECKER", totals.refused);
    print_list("MISSES", totals.misses);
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
                       "[--truth NAME] [--quiet] [--list-unbounded] [--radius R] [--certify]\n",
                       stderr);
            return 2;
        }
        return run(*a);
    } catch (const std::exception &e) {
        std::fprintf(stderr, "hven_qp_kernel_sets: %s\n", e.what());
        return 3;
    }
}
