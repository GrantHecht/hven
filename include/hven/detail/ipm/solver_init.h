// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

namespace hven::linear::detail {
struct FactorBackend;
}

namespace hven::detail {

/// @brief Ensures the math runtime is initialized (thread pool, CPU dispatch,
///        memory allocators). Thread-safe (std::call_once, on the sparse solver's own flag).
///
/// What that is belongs to the sparse solver (FactorBackend::start_up): on MKL the
/// threading layer is brought up; on Accelerate VECLIB_MAXIMUM_THREADS is set, if unset,
/// to HVEN_DEFAULT_IPM_THREADS, a trivial BLAS call is made and the sparse solver is
/// warmed up.
///
/// @return The wall-clock time in milliseconds the first init took,
///         or 0.0 if already initialized.
double ensure_solver_initialized();

/// The same for one sparse solver: ensure_solver_initialized() is this for the build's.
double ensure_solver_initialized(const hven::linear::detail::FactorBackend &backend);

} // namespace hven::detail
