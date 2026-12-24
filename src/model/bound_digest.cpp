// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// bound_digest.cpp -- library_bound_digest (bound_digest.h). A TU because it must not be inline.
//
// The sides are read as bit patterns, so a build with finite-math-only (HVEN_FP_MODE=FAST) does not
// fold the tests. They are taken by reference: under that flag clang may assume that a double
// passed by value is finite, and then folds a test of its bits too.

#include "bound_digest.h"

#include <bit>
#include <cstdint>

#include <hven/core/pattern_hash.h>

namespace hven::detail {

namespace {

constexpr std::uint64_t kExponentBits = 0x7FF0000000000000U;
constexpr std::uint64_t kSignBit = 0x8000000000000000U;

bool finite_side(const double &side) {
    return (std::bit_cast<std::uint64_t>(side) & kExponentBits) != kExponentBits;
}

// lower == upper: the same bits, or two zeros of any sign. materialize_variable_bounds refuses NaN.
bool equal_sides(const double &lower, const double &upper) {
    const auto low = std::bit_cast<std::uint64_t>(lower);
    const auto up = std::bit_cast<std::uint64_t>(upper);
    return low == up || ((low | up) & ~kSignBit) == 0;
}

} // namespace

std::uint64_t library_bound_digest(const AssemblyDeclaration &declaration) {
    Fnv1a hash;
    for (const VariableBound &bound : declaration.materialize_variable_bounds()) {
        std::int64_t structure = 0;
        if (finite_side(bound.lower)) {
            structure |= 1;
        }
        if (finite_side(bound.upper)) {
            structure |= 2;
        }
        if (equal_sides(bound.lower, bound.upper)) {
            structure |= 4;
        }
        hash.feed_index(bound.index);
        hash.feed_index(structure);
    }
    return hash.value();
}

} // namespace hven::detail
