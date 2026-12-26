// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// result_line.h -- a result of the QP kernel as one line of text, for kernel_dump.cpp. It names no
// member that an older version of the kernel may lack: a program for such a version can include it,
// and the two outputs can be compared.

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <ostream>
#include <string>
#include <type_traits>
#include <vector>

#include <fmt/format.h>

#include <hven/detail/qp/kernel/feasibility_kernel.h>
#include <hven/detail/qp/kernel/optimality_phase.h>

#include "qp/support/input_checksum.h"
#include "qp/support/kernel_random_problems.h"
#include "qp/support/known_answers.h"

namespace hven::kernel_dump {

using namespace detail::kernel;
namespace cert = detail::cert;

class Line {
  public:
    void name(const char *n) { fmt::format_to(std::back_inserter(text_), " {}", n); }
    void put(double v) {
        fmt::format_to(std::back_inserter(text_), " {:016x}", std::bit_cast<std::uint64_t>(v));
    }
    void put(Index v) { fmt::format_to(std::back_inserter(text_), " {}", v); }
    void put(int v) { put(static_cast<Index>(v)); }
    void put(bool v) { put(static_cast<Index>(v)); }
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
    // Without the last `left_out` members, and without the one that `without` names, if any.
    template <class C>
    void counters(const C &c, std::size_t left_out = 0, const Index *without = nullptr) {
        static_assert(std::is_trivially_copyable_v<C> &&
                      std::has_unique_object_representations_v<C>);
        static_assert(sizeof(C) % sizeof(Index) == 0);
        std::vector<Index> all(sizeof(C) / sizeof(Index));
        std::memcpy(all.data(), &c, sizeof(C));
        all.resize(all.size() - left_out);
        if (without != nullptr) {
            const auto at =
                reinterpret_cast<const char *>(without) - reinterpret_cast<const char *>(&c);
            all.erase(all.begin() + at / static_cast<std::ptrdiff_t>(sizeof(Index)));
        }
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

// What both phases have in common.
inline void write_result(Line &l, const KernelResult &r) {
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
    // solves_saved is left out, because an older kernel lacks it (an older one can include this).
    const auto &factor = r.factor;
    const Index *saved = nullptr;
    [&](const auto &f) {
        if constexpr (requires { f.solves_saved; }) {
            saved = &f.solves_saved;
        }
    }(factor);
    l.counters(factor, 0, saved);
}

inline void write(Line &l, const cert::RowReading &c) {
    l.put(c.holds);
    l.put(c.formed);
    l.put(c.failed_rows);
    l.put(c.row);
    l.put(c.violation_absolute);
    l.put(c.limit_absolute);
    l.put(c.violation_of_scaled_row);
    l.put(c.over_limit);
}
inline void write(Line &l, const cert::CapReading &c) {
    l.put(c.holds);
    l.put(c.formed);
    l.put(c.size);
    l.put(c.limit);
    l.put(c.relative);
    l.put(c.label);
}
inline void write(Line &l, const cert::StationarityReading &c) {
    l.put(c.holds);
    l.put(c.formed);
    l.put(c.largest);
    l.put(c.limit);
    l.put(c.relative);
    l.put(c.label);
    l.put(c.rho);
    l.put(c.floor);
    l.put(c.exact);
}
inline void write(Line &l, const cert::WrongSigned &c) {
    l.put(c.rows);
    l.put(c.row);
    l.put(c.bounds);
    l.put(c.column);
}
inline void write(Line &l, const cert::SecondOrderEvidence &c) {
    l.put(c.convex);
    l.put(c.declared);
    l.put(c.reduced_positive_definite);
    l.put(c.reduced_sigma_class);
    l.put(c.reduced_sigma);
    l.put(c.basis);
    l.put(c.sigma_certified);
    l.put(c.sigma_indicated);
    l.put(c.weakly_active);
    l.put(c.temporary_left);
}
inline void write(Line &l, const OptimalityCounters &c) {
    l.put(c.starts);
    l.put(c.iterations);
    l.put(c.held);
    l.put(c.released);
    l.put(c.released_held);
    l.put(c.released_sides);
    l.put(c.releases_undone);
    l.put(c.price_weight_reset);
    l.put(c.steps);
    l.put(c.capped_steps);
    l.put(c.exact_line_models);
    l.put(c.curvature_exact_zero);
    l.put(c.barred_candidate_skipped);
    l.put(c.unsound_exchanges);
    l.put(c.repaired_columns);
    l.put(c.exit_refactorized);
    l.put(c.exit_refactorized_withdrawn);
    l.put(c.exit_refactorized_status);
    l.put(c.exit_refactorized_end);
    l.put(c.directions_renewed);
    l.put(c.undecided_column_solves);
    l.put(c.undecided_resolved_by_solve);
    l.put(c.reentries);
    l.put(c.steps_exact_descent);
    l.put(c.steps_booked);
    l.put(c.step_ascent_hi);
    l.put(c.ascent_unbounded);
    l.put(c.far_corrections);
    l.put(c.far_sides);
    l.put(c.far_undecided);
    l.put(c.far_small_pivots);
    l.put(c.far_pivot_min);
    l.put(c.far_pivot_max);
    l.put(c.unbounded_withheld);
    l.put(c.ray_exact);
    l.put(c.ray_length);
    l.put(c.ray_fall);
}

inline void write(Line &l, const FinishedPoint &f) {
    const cert::TerminalCaps &c = f.caps;
    l.put(c.outcome);
    l.put(c.defect);
    l.put(c.label);
    for (const cert::Cap cap : {cert::Cap::kRows, cert::Cap::kSign, cert::Cap::kStationarity,
                                cert::Cap::kComplementarity}) {
        l.put(c.failed.contains(cap));
    }
    write(l, c.rows);
    write(l, c.sign);
    write(l, c.stationarity);
    write(l, c.complementarity);
    for (const double v :
         {c.tolerance, c.scale, c.objective.lo, c.objective.hi, c.curvature.lo, c.curvature.hi}) {
        l.put(v);
    }
    write(l, c.wrong_signed);
    l.put(c.zeroed);
    l.put(c.exact_columns);
    l.put(c.weak_sides);
    l.put(c.weakly_active);
    l.put(f.report);
    write(l, f.evidence);
}

// What the optimality phase adds: the multipliers, the tests of the finished point, its counters.
// A new member is noticed by its size. Left out, because an older kernel lacks them: row_sides,
// proofs, derived_sides, of the optimality phase the counters from releases_turned to
// releases_put_back, and those of the reduced space from stops_passed_over. So a new counter of the
// reduced space goes behind that one, and is left out without a count kept here.
inline void write_optimality(Line &l, const KernelResult &r) {
    static_assert(sizeof(OptimalityCounters) == 60 * sizeof(Index));
    l.name("y");
    l.put(r.row_multipliers);
    l.name("z");
    l.put(r.bound_multipliers);
    l.put(r.multiplier_state);
    l.put(r.held_by);
    l.name("reads");
    l.put(r.within_rounding_only);
    l.put(r.endpoint_passed);
    l.name("finished");
    l.put(r.finished.has_value());
    if (r.finished) {
        write(l, *r.finished);
    }
    l.name("optimality");
    write(l, r.optimality);
    l.name("reduced");
    constexpr std::size_t written = offsetof(ReducedCounters, stops_passed_over) / sizeof(Index);
    static_assert(written == 29, "a counter of ReducedCounters was added or removed before "
                                 "stops_passed_over, which changes the lines of older dumps: a new "
                                 "one belongs behind stops_passed_over");
    l.counters(r.reduced, sizeof(ReducedCounters) / sizeof(Index) - written);
}

inline std::string input_text(const KernelInput &in, const KernelStart &start) {
    kernel_test::InputChecksum bits;
    bits.add(in, start);
    return fmt::format(" input {:016x}", bits.value());
}

// Both phases, for the random problems near the limits, each with a small integer cost, and for
// linear and quadratic problems with a known answer.
inline void write_both_phases(std::ostream &out, const KernelOptions &rules) {
    const auto solve = [&](const KernelInput &in, const KernelStart &start, bool return_to_saved) {
        Hash hash;
        KernelOptions options = rules;
        options.return_to_saved = return_to_saved;
        options.trace = [&](const TraceEvent &e) { hash.add(e); };
        const KernelResult r = minimize(in, start, options);
        Line l;
        write_result(l, r);
        write_optimality(l, r);
        l.name("trace");
        l.put(hash.count());
        out << (return_to_saved ? " return" : " plain") << input_text(in, start)
            << fmt::format("{} {:016x}\n", l.text(), hash.value());
    };
    basis_test::Draw draw(kernel_test::kLimitSeed);
    basis_test::Draw costs(7);
    for (int c = 0; c < kernel_test::kLimitProblems; ++c) {
        kernel_test::LimitProblem p = kernel_test::next_limit_problem(draw, c);
        for (double &v : p.q.cost) {
            v = static_cast<double>(costs.below(9) - 4);
        }
        for (const bool back : {false, true}) {
            out << c;
            solve(p.input(), p.start, back);
        }
    }
    constexpr int kEach = 200;
    for (const known_answers::Family family : known_answers::kFamilies) {
        for (const known_answers::Truth truth : known_answers::kTruths) {
            for (int k = 0; k < kEach; ++k) {
                const known_answers::Stored p(known_answers::make_problem(family, truth, k));
                out << name_of(family) << ' ' << name_of(truth) << ' ' << k;
                solve(p.input(), KernelStart{}, false);
            }
        }
    }
}

} // namespace hven::kernel_dump
