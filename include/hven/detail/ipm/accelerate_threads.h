// Derived from ASSET (AlabamaASRL/asset_asrl), https://github.com/AlabamaASRL/asset_asrl
// Copyright 2020-present The University of Alabama-Astrodynamics and Space Research Lab.
// Original developer: James B. Pezent. Licensed under the Apache License, Version 2.0
// (notices/asset-apache2.txt).
//
// Modified in hven. Copyright 2026-present Grant R. Hecht. Apache License, Version 2.0
// (see LICENSE).

#pragma once

// Apple Accelerate thread control for the interior-point engine. The one-time start-up
// work is the sparse solver's (detail/linear/accelerate_startup.h).
//
// This is deliberately NOT part of hven's linear-algebra surface, and it is
// what the engine keeps for itself when that surface owns everything else
// about the factorization. hven::linear's own num_threads option is applied at
// backend-call scope on MKL and stored-but-not-applied on Accelerate, because
// Accelerate's control is version-split, per-calling-thread, and binary rather
// than a count -- a shape no per-instance option can honestly promise. Until
// some hven surface adopts that contract explicitly, the engine keeps driving
// it here: the per-solve repair of a lingering single-thread pin, and Jet's
// per-worker pin.
//
// What they reach, observed on Apple silicon with macOS 27: the thread count of
// Accelerate's Sparse factorization followed VECLIB_MAXIMUM_THREADS as it was at
// the first dense BLAS or sparse call in the process, so the value that
// ensure_accelerate_initialized() writes reaches it. BLASSetThreading, or a
// setenv() after that call, did not change it. BLASSetThreading reached dense
// BLAS. Other systems are unobserved (docs/concurrency.md, exception 3).

#include <cstdlib>
#include <optional>
#include <string>

#include <Accelerate/Accelerate.h>

// BLASSetThreading (macOS 15+) provides per-thread dynamic control via
// thread-local storage. It supports a binary toggle: single-threaded vs
// multi-threaded. "Multi" returns to the thread count cached from
// VECLIB_MAXIMUM_THREADS at the first BLAS call.
//
// VECLIB_MAXIMUM_THREADS is read exactly once — at the first BLAS call.
// setenv() after that point is a no-op. BLASSetThreading is the only
// working dynamic control (macOS 15+).
#if defined(__MAC_OS_X_VERSION_MAX_ALLOWED) && __MAC_OS_X_VERSION_MAX_ALLOWED >= 150000
#define HVEN_HAS_BLAS_SET_THREADING 1
#endif

// Dynamic thread control for Accelerate BLAS/LAPACK operations.
// On macOS 15+, uses BLASSetThreading (per-thread, thread-local).
// On older systems, falls back to VECLIB_MAXIMUM_THREADS env var
// (global, only effective before first BLAS call).
inline void accelerate_set_num_threads(int num_threads) {
#ifdef HVEN_HAS_BLAS_SET_THREADING
    // The #ifdef only guarantees the DECLARATION exists in this SDK.
    // BLASSetThreading is API_AVAILABLE(macos(15.0)) and therefore weak-linked,
    // so a binary built against a newer SDK with an older deployment target
    // would null-call it. The runtime check is the actual guard.
    if (__builtin_available(macOS 15.0, *)) {
        if (num_threads <= 1)
            BLASSetThreading(BLAS_THREADING_SINGLE_THREADED);
        else
            BLASSetThreading(BLAS_THREADING_MULTI_THREADED);
        return;
    }
#endif
    setenv("VECLIB_MAXIMUM_THREADS", std::to_string(num_threads).c_str(), 1);
}

// Sets the thread setting for a scope. On macOS 15+ the calling thread's mode is put back when the
// scope ends. Before that only the variable is set, and it stays: it is process-wide, without
// effect after the first BLAS call, and a save and restore in two threads could lose the caller's
// value.
class AccelerateThreadScope {
  public:
    explicit AccelerateThreadScope(int num_threads) {
#if defined(HVEN_HAS_BLAS_SET_THREADING)
        if (__builtin_available(macOS 15.0, *)) {
            saved_threading_ = static_cast<int>(BLASGetThreading());
        }
#endif
        accelerate_set_num_threads(num_threads);
    }

    ~AccelerateThreadScope() {
#if defined(HVEN_HAS_BLAS_SET_THREADING)
        if (__builtin_available(macOS 15.0, *)) {
            if (saved_threading_) {
                BLASSetThreading(static_cast<BLAS_THREADING>(*saved_threading_));
            }
        }
#endif
    }

    AccelerateThreadScope(const AccelerateThreadScope &) = delete;
    AccelerateThreadScope &operator=(const AccelerateThreadScope &) = delete;

  private:
    // A BLAS_THREADING, held as int: the type is declared for macOS 15+ only.
    [[maybe_unused]] std::optional<int> saved_threading_;
};
