// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// kernel_dump.cpp -- writes everything the QP kernel returns for the random problems near the
// limits (support/kernel_random_problems.h), so that two builds can be compared byte for byte with
// cmp. For a change that is not meant to change any result. A tool, not a test:
//
//   hven_qp_kernel_dump OUTPUT [RULE=0|1]...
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
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

#include <fmt/format.h>

#include <hven/detail/qp/kernel/feasibility_kernel.h>

#include "qp/support/input_checksum.h"
#include "qp/support/kernel_random_problems.h"

namespace {

using namespace hven::detail::kernel;

class Line {
  public:
    void name(const char *n) { fmt::format_to(std::back_inserter(text_), " {}", n); }
    void put(double v) {
        fmt::format_to(std::back_inserter(text_), " {:016x}", std::bit_cast<std::uint64_t>(v));
    }
    void put(Index v) { fmt::format_to(std::back_inserter(text_), " {}", v); }
    template <class E>
        requires std::is_enum_v<E>
    void put(E v) {
        put(static_cast<Index>(v));
    }
    template <class T> void put(const std::vector<T> &v) {
        put(static_cast<Index>(v.size()));
        for (const T &e : v) {
            put(e);
        }
    }
    void put(const SnappedPair &p) {
        put(p.label);
        put(p.value);
        put(p.above_upper);
        put(p.below_lower);
        put(static_cast<Index>(p.opened));
    }
    // A struct whose members are all Index.
    template <class C> void counters(const C &c) {
        static_assert(std::is_trivially_copyable_v<C> &&
                      std::has_unique_object_representations_v<C>);
        static_assert(sizeof(C) % sizeof(Index) == 0);
        std::vector<Index> all(sizeof(C) / sizeof(Index));
        std::memcpy(all.data(), &c, sizeof(C));
        put(all);
    }
    [[nodiscard]] const std::string &text() const { return text_; }

  private:
    std::string text_;
};

class Hash {
  public:
    void add(const TraceEvent &e) {
        add(static_cast<std::uint64_t>(e.kind));
        add(static_cast<std::uint64_t>(e.iteration));
        add(static_cast<std::uint64_t>(e.step));
        add(static_cast<std::uint64_t>(e.label));
        add(std::bit_cast<std::uint64_t>(e.value));
        ++count_;
    }
    [[nodiscard]] std::uint64_t value() const { return value_; }
    [[nodiscard]] Index count() const { return count_; }

  private:
    void add(std::uint64_t v) {
        for (int i = 0; i < 8; ++i) {
            value_ = (value_ ^ ((v >> (8 * i)) & 0xffU)) * 0x100000001b3U;
        }
    }
    std::uint64_t value_ = 0xcbf29ce484222325U;
    Index count_ = 0;
};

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
    l.name("end");
    l.put(r.status);
    l.put(r.reason);
    l.put(r.basis_reason);
    l.put(r.label);
    l.name("x");
    l.put(r.x);
    l.name("state");
    l.put(r.labels.state);
    l.name("side");
    l.put(r.labels.side);
    l.name("shift");
    l.put(r.shift);
    l.name("superbasics");
    l.put(r.superbasics);
    l.name("tolerance");
    l.put(r.tolerance_lower);
    l.put(r.tolerance_upper);
    l.name("multipliers");
    l.put(r.multipliers);
    l.name("rows");
    l.put(r.row_violation_abs);
    l.put(r.row_violation_row);
    l.put(r.rows_beyond_tol);
    l.name("end_point");
    l.put(r.end_row);
    l.put(r.end_residual);
    l.put(r.end_tolerance);
    l.name("iterations");
    l.put(r.iterations);
    l.put(r.iteration_cap);
    l.put(r.expand_step);
    l.put(r.expand_length);
    l.name("snapped");
    l.put(r.snapped);
    l.name("pins");
    l.put(r.trust_region_pins);
    l.name("kernel");
    l.counters(r.counters);
    l.name("layer");
    l.counters(r.layer);
    l.name("factor");
    l.counters(r.factor);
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
        std::fputs("usage: hven_qp_kernel_dump OUTPUT [RULE=0|1]...\n", stderr);
        return 2;
    }
    try {
        const std::vector<std::string> rules(argv + 2, argv + argc);
        std::ofstream out(argv[1], std::ios::binary);
        hven::basis_test::Draw draw(hven::kernel_test::kLimitSeed);
        for (int c = 0; c < hven::kernel_test::kLimitProblems; ++c) {
            const auto p = hven::kernel_test::next_limit_problem(draw, c);
            hven::kernel_test::InputChecksum bits;
            bits.add(p.input(), p.start);
            const std::string input = fmt::format(" input {:016x}", bits.value());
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
