// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#ifndef HVEN_TESTS_SUPPORT_ROUTE_REFERENCE_H
#define HVEN_TESTS_SUPPORT_ROUTE_REFERENCE_H

// The build every exact ROUTE pin was measured on (M7 WX design, docs/notes/
// 2026-10-m7-wx-ci-design.md section 2.1): Linux, x86-64, clang, MKL Pardiso at its AUTO
// dispatch ON THE DERIVATION BOX'S CPU. The last clause is HVEN_TEST_REFERENCE_DISPATCH, which
// tests/CMakeLists.txt decides by probing the configuring host (mkl_dispatch_signature.h): MKL
// picks its kernels per CPU, and an AVX-512 runner moved 39 route cells that an AVX2 runner of
// the same image passed (WX-R13). A route -- minors, factorizations, dep_* / certificate / saddle /
// latch counters, the status of a capped or knife-edge fixture -- is pinned there and nowhere else;
// off it the cell asserts its portable contract and RECORDS the route. This is not a backend
// switch: Windows runs MKL and is off-reference, so are macOS/Accelerate and any non-clang
// compiler.
//
// The arm shape (docs/testing.md "The reference build"):
//
//     #if HVEN_TEST_ROUTE_REFERENCE
//         <the exact pin, verbatim>
//     #else
//         hven::test_support::record_off_reference_route("<key>", "<observed counters>");
//         <the portable contract>
//     #endif
//
// Reached as "support/route_reference.h" (the console_capture.h precedent).
// MKL_CBWR set, or a reference binary run on a host with another dispatch, puts it off-reference
// in fact while the macro still says 1; the sentinel test
// RouteReference.TheReferenceBuildRunsAtMklsAutoDispatch fails both cases.

#include <cstdlib>
#include <string>

#include <gtest/gtest.h>

#if !defined(HVEN_TEST_REFERENCE_DISPATCH)
#error "HVEN_TEST_REFERENCE_DISPATCH is set by tests/CMakeLists.txt's MKL dispatch probe"
#endif

// A pin measured under Release's rounding only is written `#if HVEN_TEST_RELEASE_BUILD` (the build
// type, never NDEBUG, which RelWithDebInfo and MinSizeRel also define).
#if !defined(HVEN_TEST_RELEASE_BUILD)
#error "HVEN_TEST_RELEASE_BUILD is set by tests/CMakeLists.txt from the build type"
#endif

#if defined(__linux__) && defined(__x86_64__) && defined(__clang__) &&                             \
    !defined(USE_ACCELERATE_SPARSE) && HVEN_TEST_REFERENCE_DISPATCH
#define HVEN_TEST_ROUTE_REFERENCE 1
#else
#define HVEN_TEST_ROUTE_REFERENCE 0
#endif

namespace hven::test_support {

/// @brief Which column of a pin that the last bits decide this run reproduces.
///
/// Some readings differ between the Release and the Debug build, and what separates the two is
/// not the build type: the Release flags turn on the SIMD target, so it fuses multiply-adds, and
/// the Debug flags do not. A Debug build given -march has Release's arithmetic on most such
/// readings and Debug's on others, and MKL_ENABLE_INSTRUCTIONS moves the sparse kernels under a
/// binary that was probed without it. So a column is named only for the two builds the readings
/// were taken on; every other run, on the reference host or not, gets kNone and asserts what the
/// test guards instead of the count.
enum class RoundingColumn { kNone, kRelease, kDebug };

inline RoundingColumn rounding_column() {
    RoundingColumn column = RoundingColumn::kNone;
#if HVEN_TEST_ROUTE_REFERENCE
    if (std::getenv("MKL_ENABLE_INSTRUCTIONS") == nullptr) {
#if HVEN_TEST_RELEASE_BUILD && defined(__FMA__)
        column = RoundingColumn::kRelease;
#elif !defined(NDEBUG) && !defined(__FMA__)
        column = RoundingColumn::kDebug;
#endif
    }
#endif
    ::testing::Test::RecordProperty("rounding_column", column == RoundingColumn::kRelease
                                                           ? "release"
                                                       : column == RoundingColumn::kDebug ? "debug"
                                                                                          : "none");
    return column;
}

/// @brief Records the route observed off the reference build as a gtest property
///        `<key>_route` (it lands in the gtest XML), tagged so a reader cannot mistake it for
///        a pin. Call inside a TEST body.
inline void record_off_reference_route(const std::string &key, const std::string &observed) {
    ::testing::Test::RecordProperty(key + "_route",
                                    "UNOBSERVED-ROUTE off the reference build: " + observed);
}

} // namespace hven::test_support

#endif // HVEN_TESTS_SUPPORT_ROUTE_REFERENCE_H
