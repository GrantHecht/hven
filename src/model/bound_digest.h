// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// bound_digest.h -- private to src/model/. The bound digest that hven's own code calls.

#include <cstdint>

#include <hven/model/assembly_declaration.h>

namespace hven::detail {

/// @brief The value of materialized_bound_digest (model/structure_identity.h), from a function that
///        exists only in the library.
///
/// materialized_bound_digest is inline: a program that calls it has a copy of its own, compiled
/// with the program's flags, and a linker may use that copy for hven's calls too. Under
/// -ffinite-math-only such a copy can take an infinite side for a finite one.
///
/// @throws std::invalid_argument whatever AssemblyDeclaration::materialize_variable_bounds throws.
std::uint64_t library_bound_digest(const AssemblyDeclaration &declaration);

} // namespace hven::detail
