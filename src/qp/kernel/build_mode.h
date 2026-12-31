// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// build_mode.h -- private to src/qp/kernel/. The QP kernel's ordinary translation units test for
// NaN, infinity and overflow with is_finite(), which reads the bit pattern, and with comparisons; a
// compiler that may assume that neither occurs can remove the latter. No HVEN_FP_MODE has such a
// flag; this stops a file that gets it from elsewhere.

#if defined(__FINITE_MATH_ONLY__) && __FINITE_MATH_ONLY__ == 1
#error                                                                                             \
    "the QP kernel does not compile with -ffinite-math-only, which assumes that NaN and infinity do not occur; add -fno-finite-math-only"
#endif
