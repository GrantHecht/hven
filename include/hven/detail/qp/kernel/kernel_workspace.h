// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// kernel_workspace.h -- the memory of the QP kernel, kept from solve to solve. A small problem
// costs more in allocations than in arithmetic if each solve asks for its vectors anew.

#include <memory>
#include <vector>

#include <hven/detail/qp/kernel/feasibility_kernel.h>

namespace hven::detail::kernel {

/// Gives `to` the storage of `from`, and no element of it. `from` gets what `to` had.
template <class T> void recycle(std::vector<T> &to, std::vector<T> &from) noexcept {
    from.clear();
    to.swap(from);
}

/// The storage of the vectors of a solve, of the choice of its start (CrashWork) and of the tests
/// of its end (cert::CapsWork). INVARIANT: only capacity goes from one solve to the next. Every
/// vector is empty when a solve begins, as in a solve without a workspace, or is written anew
/// before it is read, and the start's factorization is started anew (BasisFactor::restart), so that
/// no result depends on what was solved before, on its size or on how it ended. One solve at a
/// time.
class KernelWorkspace {
  public:
    KernelWorkspace();
    ~KernelWorkspace();
    KernelWorkspace(KernelWorkspace &&) noexcept;
    KernelWorkspace &operator=(KernelWorkspace &&) noexcept;

    /// The vectors of a result that has been read, for the next one.
    void take_back(KernelResult &&result) noexcept;

    struct Impl; ///< src/qp/kernel/solve.h
    [[nodiscard]] Impl &impl() noexcept { return *impl_; }

  private:
    std::unique_ptr<Impl> impl_;
};

} // namespace hven::detail::kernel
