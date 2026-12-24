// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The library's own bound digest once more, compiled with finite-math-only as HVEN_FP_MODE=FAST
// compiles it, optimized in every build type, and under another name.

#if defined(__clang__) || defined(__GNUC__)
#if !defined(__FINITE_MATH_ONLY__) || __FINITE_MATH_ONLY__ != 1
#error "this file must be compiled with finite-math-only"
#endif
#endif

#define library_bound_digest finite_math_bound_digest
#include "../../src/model/bound_digest.cpp"
