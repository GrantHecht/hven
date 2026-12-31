// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#ifndef HVEN_TESTS_SUPPORT_BUILD_FP_MODE_H
#define HVEN_TESTS_SUPPORT_BUILD_FP_MODE_H

// Which floating-point mode the library and tests were built in (HVEN_FP_MODE): SAFER_FAST
// only where the fast-math flags are applied, in a Release or RelWithDebInfo build.
#if !defined(HVEN_TEST_SAFER_FAST)
#error "HVEN_TEST_SAFER_FAST is set by tests/CMakeLists.txt from HVEN_FP_MODE"
#endif

namespace hven::test_support {

/// @brief True where HVEN_FP_MODE=SAFER_FAST and the fast-math flags are used, false otherwise.
inline constexpr bool kSaferFast = HVEN_TEST_SAFER_FAST != 0;

} // namespace hven::test_support

#endif // HVEN_TESTS_SUPPORT_BUILD_FP_MODE_H
