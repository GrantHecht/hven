// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <utility>

namespace hven::detail {

/// @brief Says that the SQP solve on this thread gives its subproblems to the active-set kernel.
///
/// The trace events have no field for it: they name the option `qp_mode`, which reads `walk` for
/// the kernel too. ConsoleTraceSink reads it, which writes while the solve runs and on its thread.
/// A sink that is handed stored events later sees none, and prints the option.
class KernelSolveScope {
  public:
    explicit KernelSolveScope(bool on) noexcept : outer_(std::exchange(active_, on)) {}
    ~KernelSolveScope() { active_ = outer_; }
    KernelSolveScope(const KernelSolveScope &) = delete;
    KernelSolveScope &operator=(const KernelSolveScope &) = delete;

    static bool active() noexcept { return active_; }

  private:
    static inline thread_local bool active_ = false;
    bool outer_; ///< of the solve whose callback started this one
};

} // namespace hven::detail
