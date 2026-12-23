// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// build_mode.h -- private to src/qp/kernel/. The QP kernel's ordinary translation units test for
// NaN, infinity and overflow with is_finite(), which reads the bit pattern, and with comparisons; a
// compiler that may assume that neither occurs can remove the latter. The build leaves the kernel
// out in such a mode, and this stops a file that is compiled there all the same.

#if defined(__FINITE_MATH_ONLY__) && __FINITE_MATH_ONLY__ == 1
#error                                                                                             \
    "the QP kernel is not available in a build with HVEN_FP_MODE=FAST, which assumes that NaN and infinity do not occur; configure with SAFER_FAST or STRICT"
#endif
