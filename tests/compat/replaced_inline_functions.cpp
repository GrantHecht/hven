// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// A program's own copies of two inline functions of hven's headers, with wrong answers. A real
// program gets such copies from its compiler, under -ffinite-math-only for example; here they are
// written by hand, so that every compiler gives the same ones. The linker takes the copy of the
// program's object for every call that is not inlined, those in libhven.a included. The headers
// that define the two functions are not included: this file breaks the one-definition rule on
// purpose.

#include <cstdint>

namespace hven {

struct AssemblyDeclaration;

inline std::uint64_t materialized_bound_digest(const AssemblyDeclaration &) { return 42; }
inline bool counter_absent_at_pos_inf(double) { return true; }

} // namespace hven

// Taking the addresses makes the compiler emit both functions.
using BoundDigest = std::uint64_t (*)(const hven::AssemblyDeclaration &);
using CounterAbsent = bool (*)(double);
extern const BoundDigest replaced_bound_digest;
extern const CounterAbsent replaced_counter_absent;
const BoundDigest replaced_bound_digest = &hven::materialized_bound_digest;
const CounterAbsent replaced_counter_absent = &hven::counter_absent_at_pos_inf;
