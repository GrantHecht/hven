################################################################################
# The golden-numerics rig.
#
# One seam, one set of traces: the native arms (hven::linear::SymmetricFactor,
# including the parity-configured arms) are always built, so the default build
# -- and CI -- runs the whole harness. The two old-seam adapters that once
# proved old-vs-new reproduction at the engine migrations are retired; the
# traces stay as regression tests against the native arms.
#
# Targets:
#   hven_golden_rig          the ctest suite (assert mode)
#   hven_golden_rig_report   the same traces in report mode, dumping
#                            observed-vs-expected in the expected tables' own
#                            CSV format
#   hven_golden_rig_audit    the consumed-surface audit's runtime instrument
#                            and its pre-registered coverage test
################################################################################

find_package(Git QUIET)

# The commit this rig was configured at, stamped into every report row's
# provenance column. Configure-time rather than build-time on purpose: a report
# is read together with the configure that produced it, and a build-time stamp
# would need a reconfigure-on-every-commit rule that costs more than it is
# worth here. Re-run cmake to refresh it.
set(HVEN_RIG_COMMIT "unknown")
if(Git_FOUND)
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" rev-parse --short=12 HEAD
        # hven's own root, reached relatively -- see the note on HVEN_SRC_DIR
        # in tests/CMakeLists.txt for why not ${CMAKE_SOURCE_DIR}. Here a
        # wrong root fails quietly rather than loudly: a parent-project build
        # would stamp every report row with the PARENT's commit.
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/../.."
        OUTPUT_VARIABLE HVEN_RIG_COMMIT
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET)
    if(HVEN_RIG_COMMIT STREQUAL "")
        set(HVEN_RIG_COMMIT "unknown")
    endif()
endif()

# The build configuration this rig was configured at, stamped the same way
# and for the same reason as HVEN_RIG_COMMIT above: it goes into every
# observation's provenance and, for a float row, into the context match the
# expected-table reader enforces before asserting one (a float row is pinned
# to the build configuration(s) it was proven invariant across at derivation
# -- see docs/testing.md and each expected/<trace>.csv's own "build-config"
# metadata line). All of this project's presets are single-config Ninja
# generators, so CMAKE_BUILD_TYPE is always meaningfully set here; the
# "unknown" fallback only matters for a configure that skips the preset
# entirely.
if(CMAKE_BUILD_TYPE)
    set(HVEN_RIG_BUILD_CONFIG "${CMAKE_BUILD_TYPE}")
else()
    set(HVEN_RIG_BUILD_CONFIG "unknown")
endif()

# The floating-point mode is part of the build a float row was read under: the
# recipes are compiled with it, so on the collocation-chain fixtures it changes
# the last bits of the matrix itself. See expected_table.cpp's pinned_fp_mode().
set(HVEN_RIG_FP_MODE "${HVEN_FP_MODE}")

################################################################################
# Support objects: the seam abstraction and its adapters, the recipes, the
# expected-table reader and comparison engine, and the shared trace scaffolding.
################################################################################

add_library(hven_golden_rig_support OBJECT
    seam_native.cpp
    seam_registry.cpp
    recipes.cpp
    expected_table.cpp
    trace_support.cpp
)

target_include_directories(hven_golden_rig_support PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../../include
)
target_include_directories(hven_golden_rig_support PUBLIC ${INCLUDE_DIRS})
target_link_libraries(hven_golden_rig_support PUBLIC
    Eigen3::Eigen fmt::fmt-header-only Threads::Threads GTest::gtest
)
target_compile_options(hven_golden_rig_support PRIVATE ${COMPILE_FLAGS})
target_compile_definitions(hven_golden_rig_support PUBLIC
    HVEN_RIG_EXPECTED_DIR="${CMAKE_CURRENT_SOURCE_DIR}/expected"
    HVEN_RIG_COMMIT="${HVEN_RIG_COMMIT}"
    HVEN_RIG_BUILD_CONFIG="${HVEN_RIG_BUILD_CONFIG}"
    HVEN_RIG_FP_MODE="${HVEN_RIG_FP_MODE}"
)

################################################################################
# The trace suite, and the same traces in report mode.
################################################################################

set(HVEN_RIG_TRACE_SOURCES
    traces_sqp.cpp
    traces_interior_point.cpp
)

add_executable(hven_golden_rig ${HVEN_RIG_TRACE_SOURCES})
target_link_libraries(hven_golden_rig PRIVATE
    hven_golden_rig_support hven::hven GTest::gtest_main
)
target_compile_options(hven_golden_rig PRIVATE ${COMPILE_FLAGS})
# HVEN_GTEST_DISCOVERY_MODE: POST_BUILD everywhere except Windows, where it is
# PRE_TEST -- see the ../CMakeLists.txt comment above this variable's
# definition for why.
gtest_discover_tests(hven_golden_rig DISCOVERY_MODE ${HVEN_GTEST_DISCOVERY_MODE} ${HVEN_GTEST_PROPERTIES})

add_executable(hven_golden_rig_report ${HVEN_RIG_TRACE_SOURCES} report_main.cpp)
target_link_libraries(hven_golden_rig_report PRIVATE
    hven_golden_rig_support hven::hven GTest::gtest
)
target_compile_options(hven_golden_rig_report PRIVATE ${COMPILE_FLAGS})

################################################################################
# The consumed-surface audit.
#
# The runtime half is a LINK-LEVEL interposer on the sparse backend's phase
# entry point: --wrap redirects every reference to it -- from hven's own
# session -- through a recorder that
# forwards to the real symbol unchanged. That is what lets the audit see a
# touchpoint written inside a private method of a seam it does not own, which
# is exactly the case its pre-registered coverage test is about.
#
# Its own executable, so the --wrap flag (which applies to a whole link) stays
# off the trace suite.
#
# PLATFORM SCOPE: Linux only (UNIX AND NOT APPLE), for two independent
# reasons, not one:
#
#   1. --wrap is a GNU ld / LLVM lld ELF-format feature; it has no COFF
#      equivalent. lld-link (the linker this project's Windows preset uses)
#      does not implement it -- confirmed the hard way: passing
#      -Wl,--wrap=pardiso through clang-cl on Windows produces "lld-link:
#      warning: ignoring unknown argument '-Wl,--wrap=pardiso'" followed by
#      an undefined-symbol error on __real_pardiso, because nothing actually
#      wired __wrap_pardiso to the real symbol. It has no Mach-O equivalent
#      either -- ld64 has never implemented --wrap or a comparable
#      link-time symbol-aliasing mechanism (Mach-O's nearest analogue,
#      dyld's __DATA,__interpose section, is a runtime interposition table,
#      not a linker flag, and would need a materially different
#      implementation here, not a flag swap) -- which is the deeper reason
#      "Apple has no such entry point" was never actually tested against a
#      linker that could have proven or disproven it.
#   2. Even where the toolchain could support it, this target has no
#      Windows (or Apple) MISSION to prove: the audit exists to observe
#      real pardiso touchpoints, which exist only through the Linux/MKL
#      backend -- there is nothing for this target to observe on Windows or
#      macOS, with or without a working --wrap. Porting the wrap mechanism to a
#      platform with nothing for it to watch would be effort spent widening
#      toolchain coverage for a target with no reason to run there, not
#      closing a real gap.
#
# GoldenRigAudit.StaticScanSelfTest (below, outside this if() block) is
# UNSCOPED on purpose: it is the audit's separate static-scanner half, run as
# a plain shell script against a committed sample file, with no linker
# involvement and no old-seam dependency at all -- it runs on every platform
# this repo builds on, including macOS and Windows CI, and confirms the
# scanner itself works on a machine that has neither sibling checkout. (Its
# own COMMAND still needs an explicit interpreter on Windows -- see the
# add_test() call below -- CreateProcess() cannot execute a bare .sh file the
# way Unix's shebang-aware exec() can; that is a process-launch mechanism
# question, unrelated to what makes hven_golden_rig_audit above Linux-only.)
################################################################################

if(UNIX AND NOT APPLE)
    add_executable(hven_golden_rig_audit
        audit/pardiso_recorder.cpp
        audit/test_audit_shim.cpp
    )
    target_link_libraries(hven_golden_rig_audit PRIVATE
        hven_golden_rig_support hven::hven GTest::gtest_main
    )
    target_include_directories(hven_golden_rig_audit PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/audit)
    target_compile_options(hven_golden_rig_audit PRIVATE ${COMPILE_FLAGS})
    target_link_options(hven_golden_rig_audit PRIVATE "-Wl,--wrap=pardiso")
    # HVEN_GTEST_DISCOVERY_MODE is POST_BUILD here unconditionally in
    # practice: this target only ever configures on UNIX-and-not-APPLE,
    # where the variable (../CMakeLists.txt) is never switched to PRE_TEST.
    # Spelled with the variable anyway, not the literal, so this call site
    # does not silently stop matching the other three if that variable's own
    # condition ever changes.
    gtest_discover_tests(hven_golden_rig_audit DISCOVERY_MODE ${HVEN_GTEST_DISCOVERY_MODE} ${HVEN_GTEST_PROPERTIES})
endif()

# The static half's self-test. Runs the scanner over a committed sample that
# carries one line of every touchpoint class plus two negative controls, so it
# checks the SCANNER on a machine that has neither sibling checkout -- which is
# what keeps it in ordinary CI rather than only in a derivation run.
#
# static_scan.sh is invoked directly on Linux and macOS, relying on its own
# `#!/usr/bin/env bash` shebang -- both platforms' exec() honors it, and both
# already run and pass this test. Windows' CreateProcess() has no shebang
# concept at all and cannot launch a bare .sh file as a process; ctest
# reports that as BAD_COMMAND ("Process not started ... [inappropriate file
# type or format]"), not a script failure, which is exactly what a real
# windows-clang-release run surfaced the first time it got far enough to
# reach this test. Run through an explicit bash interpreter on WIN32 instead
# -- found via find_program(... REQUIRED) rather than assumed bare "bash" on
# PATH, so a missing interpreter fails loudly at configure time instead of
# mysteriously at test time. Git for Windows (preinstalled on GitHub's
# windows-latest runner image, and already this project's Windows CI steps'
# `shell: bash`) is what resolves it there.
if(WIN32)
    find_program(HVEN_BASH_EXECUTABLE NAMES bash REQUIRED)
    add_test(NAME GoldenRigAudit.StaticScanSelfTest
             COMMAND "${HVEN_BASH_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/audit/static_scan.sh" --self-test)
else()
    add_test(NAME GoldenRigAudit.StaticScanSelfTest
             COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/audit/static_scan.sh" --self-test)
endif()
