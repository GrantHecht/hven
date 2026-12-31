// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief A call in another floating-point mode of the thread. The data of a test are constants
/// that are written before the mode changes, and its results are looked at after the mode is back:
/// under flushing 0x1p-1074 == 0.0 holds in the test too.

#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#define HVEN_TEST_HAS_FP_MODE 1
#elif defined(__aarch64__)
#include "qp/support/fp_control_aarch64.h"
#define HVEN_TEST_HAS_FP_MODE 1
#endif

#ifdef HVEN_TEST_HAS_FP_MODE

namespace hven::fp_mode {

inline constexpr unsigned kPlain = 0;
/// FTZ and DAZ. With FTZ alone x86-64 flushes results and not operands, and no comparison changes.
inline constexpr unsigned kFlushing = 0x8040U;
inline constexpr unsigned kUpward = 0x4000U;

/// f() with the bits `mode` set as well. The word comes back also if f throws. f calls functions of
/// the library and does no arithmetic of its own, which could move across the change.
template <class F> auto in(unsigned mode, F &&f) {
    struct Restore {
        unsigned word;
        ~Restore() { _mm_setcsr(word); }
    };
    const Restore restore{_mm_getcsr()};
    _mm_setcsr(restore.word | mode);
    return f();
}

/// Whether the smallest subnormal number reads as 0 now. The answer is stored before the function
/// returns: inlined, a compiler could otherwise compare only after the mode is back.
inline bool flushes() {
    const volatile double tiny = 0x1p-1074;
    const volatile bool zero = tiny == 0.0;
    return zero;
}

} // namespace hven::fp_mode

#endif
