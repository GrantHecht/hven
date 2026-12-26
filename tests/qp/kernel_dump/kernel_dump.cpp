// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// kernel_dump.cpp -- writes everything the QP kernel returns for the random problems near the
// limits (support/kernel_random_problems.h), so that two builds can be compared byte for byte with
// cmp. For a change that is not meant to change any result. A tool, not a test:
//
//   hven_qp_kernel_dump OUTPUT [--both-phases] [RULE=0|1]...
//
// Without --both-phases only phase 1 runs. With it the same problems get a cost and are minimized,
// and problems with a known answer (support/known_answers.h) are added; the lines then have the
// multipliers and the tests of the finished point too (result_line.h).
//
// RULE is a member of KernelOptions that switches a rule of the kernel; without it the default
// holds.
//
// One line for each problem and each value of KernelOptions::return_to_saved. Doubles are written
// as the 16 hexadecimal digits of their bits, counters in the order of their declaration. Of the
// trace, the number of events and a 64-bit FNV-1a hash of all their fields. The hash is no proof
// of equality, but every other field is written in full. The counters of the row sides are written
// only for a solve that moved them. "input" is a hash of the bits of the problem and the start. It
// is the same in every build with HVEN_FP_MODE=STRICT (support/kernel_random_problems.h). The
// results are only comparable between builds with the same compiler and flags on the same machine:
// contraction and the order of operations are the compiler's choice in the kernel's ordinary files.

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <fmt/format.h>

#include <hven/detail/qp/kernel/feasibility_kernel.h>

#include "qp/kernel_dump/result_line.h"
#include "qp/support/kernel_random_problems.h"

namespace {

using namespace hven::detail::kernel;
using namespace hven::kernel_dump;

void set_rule(KernelOptions &options, const std::string &rule) {
    const bool on = rule.ends_with("=1");
    const std::string name = rule.substr(0, rule.size() - std::min<std::size_t>(2, rule.size()));
    if (!on && !rule.ends_with("=0")) {
        throw std::invalid_argument("not RULE=0 or RULE=1: " + rule);
    }
    if (name == "move_row_sides") {
        options.move_row_sides = on;
    } else if (name == "crossed_rows_as_two") {
        options.crossed_rows_as_two = on;
    } else if (name == "row_limit_margin") {
        options.row_limit_margin = on;
    } else if (name == "derive_sides") {
        options.derive_sides = on;
    } else if (name == "refactor_before_end") {
        options.refactor_before_end = on;
    } else {
        throw std::invalid_argument("no rule " + name);
    }
}

std::string solve(const hven::kernel_test::LimitProblem &p, bool return_to_saved,
                  const std::vector<std::string> &rules) {
    Hash hash;
    KernelOptions options;
    for (const std::string &rule : rules) {
        set_rule(options, rule);
    }
    options.return_to_saved = return_to_saved;
    options.trace = [&](const TraceEvent &e) { hash.add(e); };
    const KernelResult r = find_feasible_point(p.input(), p.start, options);
    Line l;
    write_result(l, r);
    if (r.row_sides.moved != 0 || r.row_sides.refactorized != 0) {
        l.name("row_sides");
        l.counters(r.row_sides);
    }
    if (r.proofs.limit_margin != 0) {
        l.name("proofs");
        l.counters(r.proofs);
    }
    if (r.derived_sides.derived != 0 || r.derived_sides.refused_end != 0) {
        l.name("derived_sides");
        l.counters(r.derived_sides);
    }
    l.name("trace");
    l.put(hash.count());
    return fmt::format("{} {:016x}", l.text(), hash.value());
}

} // namespace

int main(int argc, char **argv) {
    if (argc < 2) {
        std::fputs("usage: hven_qp_kernel_dump OUTPUT [--both-phases] [RULE=0|1]...\n", stderr);
        return 2;
    }
    try {
        const bool both = argc > 2 && std::string(argv[2]) == "--both-phases";
        const std::vector<std::string> rules(argv + (both ? 3 : 2), argv + argc);
        std::ofstream out(argv[1], std::ios::binary);
        if (both) {
            KernelOptions options;
            for (const std::string &rule : rules) {
                set_rule(options, rule);
            }
            write_both_phases(out, options);
        }
        hven::basis_test::Draw draw(hven::kernel_test::kLimitSeed);
        for (int c = 0; !both && c < hven::kernel_test::kLimitProblems; ++c) {
            const auto p = hven::kernel_test::next_limit_problem(draw, c);
            const std::string input = input_text(p.input(), p.start);
            for (const bool back : {false, true}) {
                out << c << (back ? " return" : " plain") << input << solve(p, back, rules) << '\n';
            }
        }
        out.close();
        if (!out) {
            fmt::print(stderr, "hven_qp_kernel_dump: cannot write {}\n", argv[1]);
            return 1;
        }
    } catch (const std::exception &e) {
        fmt::print(stderr, "hven_qp_kernel_dump: {}\n", e.what());
        return 1;
    }
    return 0;
}
