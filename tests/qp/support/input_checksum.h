// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// input_checksum.h -- a hash of everything the QP kernel is given, for programs whose output is
// compared between builds (kernel_dump, kernel_sets).

#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>
#include <type_traits>
#include <utility>

#include <hven/detail/qp/kernel/feasibility_kernel.h>

namespace hven::kernel_test {

/// A 64-bit FNV-1a hash of the bits of everything the kernel is given. Two builds were given the
/// same problem if the hashes agree (but for a collision); comparing their results says something
/// about the kernel only then.
class InputChecksum {
  public:
    void add(std::uint64_t v) {
        for (int i = 0; i < 8; ++i) {
            value_ = (value_ ^ ((v >> (8 * i)) & 0xffU)) * 0x100000001b3U;
        }
    }
    void add(double v) { add(std::bit_cast<std::uint64_t>(v)); }
    template <class T> void add(std::span<const T> v) {
        add(static_cast<std::uint64_t>(v.size()));
        for (const T &e : v) {
            if constexpr (std::is_same_v<T, double>) {
                add(e);
            } else {
                add(static_cast<std::uint64_t>(e));
            }
        }
    }
    void add(const detail::kernel::KernelInput &in, const detail::kernel::KernelStart &start);
    [[nodiscard]] std::uint64_t value() const { return value_; }

  private:
    std::uint64_t value_ = 0xcbf29ce484222325U;
};

inline void InputChecksum::add(const detail::kernel::KernelInput &in,
                               const detail::kernel::KernelStart &start) {
    const auto matrix = [this](const auto *outer, const auto *inner, const double *values,
                               std::size_t size) {
        add(std::span(outer, size + 1));
        const auto entries = static_cast<std::size_t>(outer[size]);
        add(std::span(inner, entries));
        add(std::span(values, entries));
    };
    add(static_cast<std::uint64_t>(in.a.rows));
    matrix(in.a.col_start.data(), in.a.row_index.data(), in.a.values.data(), in.lower.size());
    for (const std::span<const double> v :
         {in.row_lower, in.row_upper, in.lower, in.upper, in.cost}) {
        add(v);
    }
    if (!in.price_cap.empty()) {
        add(in.price_cap);
    }
    add(static_cast<std::uint64_t>(in.hessian.outer != nullptr));
    if (in.hessian.outer != nullptr) {
        matrix(in.hessian.outer, in.hessian.inner, in.hessian.values, in.lower.size());
    }
    const detail::cert::LowRankView &low = in.hessian.low_rank;
    if (low.p + low.q > 0) {
        add(static_cast<std::uint64_t>(low.vars));
        add(static_cast<std::uint64_t>(low.p));
        add(static_cast<std::uint64_t>(low.q));
        const auto vars = static_cast<std::size_t>(low.vars);
        add(std::span<const double>(low.u, vars * static_cast<std::size_t>(low.p)));
        add(std::span<const double>(low.theta, static_cast<std::size_t>(low.p)));
        add(std::span<const double>(low.v, vars * static_cast<std::size_t>(low.q)));
    }
    for (const double v :
         {in.trust_radius, in.feasibility_tolerance, in.optimality_tolerance, in.infinite_bound}) {
        add(v);
    }
    add(static_cast<std::uint64_t>(in.convex_declared));
    add(static_cast<std::uint64_t>(start.kind));
    add(std::span<const double>(start.x));
    add(std::span(std::as_const(start.labels.state)));
    add(std::span(std::as_const(start.labels.side)));
}

} // namespace hven::kernel_test
