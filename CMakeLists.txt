cmake_minimum_required(VERSION 3.24)
project(hven VERSION 0.2.4 LANGUAGES CXX)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

################################################################################
# Submodule helpers
#
# cmake/git-submodule-init.cmake and cmake/git-submodule-update.cmake (both
# carried verbatim from the project they were extracted from) define the `git-submodule-init` /
# `git-submodule-update` convenience targets (run manually, e.g. `ninja
# git-submodule-update`, after a fresh clone). The FATAL_ERROR checks below
# tell a fresh clone exactly what command closes the gap when dep/eigen or
# dep/fmt is missing — the same pattern a consumer's root
# CMakeLists.txt uses for its own dep/ submodules.
################################################################################

include(cmake/git-submodule-init.cmake)
include(cmake/git-submodule-update.cmake)

if("${CMAKE_SOURCE_DIR}" STREQUAL "${CMAKE_BINARY_DIR}")
    message(FATAL_ERROR "In-source builds not allowed. Please make a new directory (called a build directory) and run CMake from there. You may need to remove CMakeCache.txt.")
endif()

if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    message(FATAL_ERROR "You cannot build hven with the Microsoft Compiler. Please use Clang or GCC and try again.")
endif()

# Needed before CMAKE_INSTALL_INCLUDEDIR is referenced by any target below
# (both the vendored-dependency interface targets and the hven target itself
# use it in their INSTALL_INTERFACE genex).
include(GNUInstallDirs)

# CMAKE_CXX_STANDARD / CMAKE_CXX_STANDARD_REQUIRED are set once, by
# hven_compile_options() below — not duplicated here, so there is a single
# owner for those two settings. CMAKE_CXX_EXTENSIONS is not touched by that
# macro, so it is owned here instead.
set(CMAKE_CXX_EXTENSIONS OFF)

################################################################################
############### Options #########################################################
################################################################################

# ON when hven is the top-level project; OFF under add_subdirectory(), so a consumer does
# not pull Google Test over the network (FetchContent) just by adding hven to its tree.
option(HVEN_BUILD_TESTS "Build the hven C++ unit test suite (requires Google Test via FetchContent)" ${PROJECT_IS_TOP_LEVEL})
option(HVEN_BUILD_BENCH "Build the hven benchmark suite" OFF)
option(HVEN_BUILD_BINDINGS "Build the hven Python bindings" OFF)
# ON when hven is the top-level project (the examples are part of the normal build and
# of ctest); OFF under add_subdirectory(), so a consumer does not compile them.
option(HVEN_BUILD_EXAMPLES "Build the examples/ programs (one self-contained program per problem)" ${PROJECT_IS_TOP_LEVEL})

# bindings/ is an empty scaffolding directory today (no CMakeLists.txt yet)
# — fail loudly rather than silently no-op if someone turns the option on
# before the subdirectory exists. bench/ became real at M3 (the SQP engine's
# bench harness) and is wired in below, next to the tests.
if(HVEN_BUILD_BINDINGS)
    message(FATAL_ERROR "HVEN_BUILD_BINDINGS=ON but bindings/ has no CMakeLists.txt yet — not yet available.")
endif()

################################################################################
############### Build Settings ###################################################
################################################################################

# HVEN_LINK_TIME_OPT: a NAMESPACED CACHE option. Two defects are closed here,
# and they compound.
#
# (1) SHADOWING. The original `set(LINK_TIME_OPT FALSE)` was a NORMAL variable,
#     and a normal variable shadows the cache entry a `-D` command line
#     creates: the cache recorded ON, hven_compile_options() read FALSE, and
#     its else() force-set CMAKE_INTERPROCEDURAL_OPTIMIZATION OFF. The switch
#     was unreachable from the command line, silently.
#
# (2) COLLISION, which removing (1) exposes. Under add_subdirectory (tycho's
#     consumption mode) CMP0077 is NEW at this file's cmake_minimum_required,
#     so option() honours a parent project's normal variable of the same name.
#     tycho sets an UNPREFIXED `LINK_TIME_OPT` in two places -- FALSE at its
#     root, TRUE in its own compile-options module on the full-release branch
#     -- so an unprefixed option() here would have silently inherited tycho's
#     LTO choice for hven. The deleted plain set() had been masking that by
#     accident. The prefix closes it by construction, and tycho needs no
#     change.
#
# The DEFAULT DOES NOT MOVE: OFF, because thin-LTO was measured to buy this
# library nothing (M4 Task 9's bench legs). No back-compat alias for the old
# spelling -- nothing outside this repository consumed it, and an alias would
# reintroduce exactly the unprefixed name (2) exists to avoid.
#
# BUILD_HVEN_WHEEL still forces LTO on by shadowing this inside
# hven_compile_options(); that shadowing is deliberate and stays.
option(HVEN_LINK_TIME_OPT
       "Build hven with IPO/LTO. Default OFF: measured to buy nothing on this library. Forced ON by BUILD_HVEN_WHEEL."
       OFF)
set(CLANG_MAX_INLINE_DEPTH 225)

# MKL threading layer (Linux/Windows; ignored on Apple, whose Accelerate backend
# has no such choice).
#   intel       (default) MKL's Intel-OpenMP layer: mkl_intel_thread + libiomp5.
#               A positive Options::threads / MKL_NUM_THREADS > 1 runs Pardiso
#               and LAPACK multi-threaded. The historical configuration.
#   sequential  mkl_sequential, no OpenMP runtime linked or redistributed. Every
#               MKL call is single-threaded; a threads > 1 request is IGNORED
#               (see docs/build.md, "MKL threading layer"). Removes libiomp5's
#               per-process bring-up and its idle-spin/barrier cost.
# Installed packages record the choice (hvenConfig.cmake), so find_package(hven)
# consumers link the same layer.
set(HVEN_MKL_THREADING "intel" CACHE STRING "MKL threading layer: intel or sequential")
set_property(CACHE HVEN_MKL_THREADING PROPERTY STRINGS intel sequential)
if(NOT HVEN_MKL_THREADING STREQUAL "intel" AND NOT HVEN_MKL_THREADING STREQUAL "sequential")
    message(FATAL_ERROR "HVEN_MKL_THREADING must be 'intel' or 'sequential', got '${HVEN_MKL_THREADING}'")
endif()
if(APPLE)
    set(HVEN_MKL_THREADING "intel")  # no MKL here; keeps the recorded value neutral
    unset(MKL_USE_SEQUENTIAL)
elseif(HVEN_MKL_THREADING STREQUAL "sequential")
    set(MKL_USE_SEQUENTIAL ON)
else()
    unset(MKL_USE_SEQUENTIAL)
endif()
# The MKL adapter asks MKL's OpenMP runtime whether a call can have threads of its own. Defined
# where MKL comes without that runtime; where it is missing by mistake, the link fails.
if(MKL_USE_SEQUENTIAL OR (WIN32 AND MKL_USE_TBB))
    add_compile_definitions(HVEN_MKL_NO_OPENMP)
endif()

# A second sparse solver beside the platform's: ssids-cpp and metis-nd, vendored under dep/ and
# built into hven (cmake/hven_sparse_solver.cmake). ON needs a C compiler too. OFF is the build
# without them. No solve uses them yet.
option(HVEN_WITH_SPRAL "Build the vendored sparse solver ssids-cpp and metis-nd into hven" OFF)

# Floating-point optimization policy, for the library, its tests and its bench alike.
# STRICT: no fast-math relaxations (the default; the expected values in tests/ belong to it)
# SAFER_FAST: all fast-math optimizations except finite-math-only
# For the flags of a program that uses hven see docs/getting-started.md, "Fast-math flags in your
# program".
set(_HVEN_FP_MODE_DEFAULT "STRICT")

set(HVEN_FP_MODE "${_HVEN_FP_MODE_DEFAULT}" CACHE STRING
    "Floating-point optimization mode. Valid values: STRICT, SAFER_FAST."
)
set_property(CACHE HVEN_FP_MODE PROPERTY STRINGS STRICT SAFER_FAST)

# Normalize to uppercase for comparison without FORCE-writing back to the cache,
# so that ccmake / cmake-gui edits are not silently overwritten on re-configure.
string(TOUPPER "${HVEN_FP_MODE}" HVEN_FP_MODE)

set(_HVEN_VALID_FP_MODES STRICT SAFER_FAST)
list(FIND _HVEN_VALID_FP_MODES "${HVEN_FP_MODE}" _HVEN_FP_MODE_INDEX)
if(_HVEN_FP_MODE_INDEX EQUAL -1)
    message(FATAL_ERROR
        "Invalid HVEN_FP_MODE='${HVEN_FP_MODE}'. Valid values: STRICT, SAFER_FAST."
    )
endif()

set(_HVEN_WINDOWS_CLANG_NO_FINITE_MATH_ONLY_FLAG "-fno-finite-math-only")
if(WIN32 AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang"
   AND CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    # clang-cl ignores raw GNU-style frontend flags; forward them explicitly.
    set(_HVEN_WINDOWS_CLANG_NO_FINITE_MATH_ONLY_FLAG "/clang:-fno-finite-math-only")
endif()

if(WIN32 AND HVEN_FP_MODE STREQUAL "SAFER_FAST")
    if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        message(FATAL_ERROR
            "HVEN_FP_MODE=SAFER_FAST requires Clang on Windows to disable finite-math-only."
        )
    endif()

    include(CheckCXXCompilerFlag)
    check_cxx_compiler_flag(
        "${_HVEN_WINDOWS_CLANG_NO_FINITE_MATH_ONLY_FLAG}"
        HVEN_HAS_NO_FINITE_MATH_ONLY_FLAG
    )
    if(NOT HVEN_HAS_NO_FINITE_MATH_ONLY_FLAG)
        message(FATAL_ERROR
            "The active Windows Clang frontend does not support "
            "${_HVEN_WINDOWS_CLANG_NO_FINITE_MATH_ONLY_FLAG}, so "
            "HVEN_FP_MODE=SAFER_FAST is unavailable."
        )
    endif()
endif()

# Auto-detect ccache to accelerate repeated builds.
find_program(CCACHE_PROGRAM ccache)
if(CCACHE_PROGRAM)
    set(CMAKE_CXX_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
    message(STATUS "ccache found: ${CCACHE_PROGRAM}")
endif()

################################################################################
##########################  Set Compiler Flags  ################################
################################################################################

# SIMD arch, release/debug, LTO, FP-mode, sanitizer, and inline-threshold
# flag assembly lives in cmake/hven_compile_options.cmake (hven_compile_options()).
# This is also where CMAKE_CXX_STANDARD / CMAKE_CXX_STANDARD_REQUIRED get set
# (see the single-owner comment above).
include(cmake/hven_compile_options.cmake)
hven_compile_options()

# The one exception to that uniform regime (CLAUDE.md section 7): the sources of the strict
# directories and the vendored LU library are compiled strict floating-point. The helpers build
# and register those targets; the check runs at the end of this directory, after src/ and tests/
# have registered theirs, and fails the configure if one lost its strict options or strict code
# is compiled any other way.
include(cmake/hven_strict_fp.cmake)
cmake_language(DEFER DIRECTORY "${PROJECT_SOURCE_DIR}" CALL hven_check_strict_fp)

message(STATUS "Floating-point mode: ${HVEN_FP_MODE}")
if(HVEN_FP_MODE STREQUAL "STRICT")
    message(STATUS "IEEE 754 compliance: STRICT (no fast-math relaxations)")
else()
    message(STATUS "IEEE 754 compliance: SAFER_FAST (fast-math except finite-math-only)")
endif()

if(UNIX AND NOT APPLE AND NOT HVEN_MKL_THREADING STREQUAL "sequential")
    # MKL's threading layer is Intel's libiomp5; the compile flag matches the
    # runtime library resolved by hven_resolve_sparse_backend() below.
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        list(APPEND COMPILE_FLAGS "-fopenmp=libiomp5")
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "GCC|GNU")
        list(APPEND COMPILE_FLAGS "-fopenmp")
    endif()
endif()

################################################################################
###################### Find and set our dependencies ###########################
################################################################################

set(_hven_deps eigen fmt lusol-cpp)
if(HVEN_WITH_SPRAL)
    list(APPEND _hven_deps metis-nd ssids-cpp)
endif()
foreach(_hven_dep IN LISTS _hven_deps)
    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/dep/${_hven_dep}/CMakeLists.txt")
        message(FATAL_ERROR
            "Bundled ${_hven_dep} not found at dep/${_hven_dep}/. "
            "Run: git submodule update --init dep/${_hven_dep}")
    endif()
endforeach()

# Eigen — header-only, vendored at dep/eigen. Exposed as a SYSTEM interface
# target so Eigen's own warnings do not pollute consumer builds.
add_library(hven_dep_eigen INTERFACE)
target_include_directories(hven_dep_eigen SYSTEM INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/dep/eigen>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
add_library(Eigen3::Eigen ALIAS hven_dep_eigen)

# fmt — header-only, vendored at dep/fmt. FMT_HEADER_ONLY avoids building
# fmt's compiled-library sources (dep/fmt/CMakeLists.txt is not added).
add_library(hven_dep_fmt INTERFACE)
target_include_directories(hven_dep_fmt SYSTEM INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/dep/fmt/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_compile_definitions(hven_dep_fmt INTERFACE FMT_HEADER_ONLY)
add_library(fmt::fmt-header-only ALIAS hven_dep_fmt)

# lusol-cpp -- the sparse LU factorization (a C++ port of LUSOL), vendored at dep/lusol-cpp and
# built from its own CMakeLists.txt as the static library `lusol` (alias lusol::lusol). Its tests,
# examples and install rules stay off (they default off under add_subdirectory; set here so a
# parent's cache cannot turn them on). hven links it PRIVATE: no public hven header includes it.
# Because libhven.a is static, the link still reaches every consumer, so `lusol` is installed and
# exported with hven's own targets (the install block below) as hven::lusol, a link-only target
# nobody names: find_package(hven) and add_subdirectory(hven) consumers need nothing new.
set(LUSOL_BUILD_TESTS OFF)
set(LUSOL_BUILD_EXAMPLES OFF)
set(LUSOL_INSTALL OFF)
add_subdirectory(dep/lusol-cpp)
# The strict floating-point exception (CLAUDE.md section 7): lusol-cpp's arithmetic is validated
# bit-for-bit against the reference LUSOL with contraction off; it already compiles with
# -ffp-contract=off and no fast-math flag of its own, and this pins it (on every frontend) and
# registers it for the check.
hven_strict_fp_target(lusol)
# The exported target is link-only: its headers are not installed (no public hven header needs
# them), so lusol-cpp's own $<INSTALL_INTERFACE:include> would name headers that are not there.
# Keep its build-tree include directory only.
set_property(TARGET lusol PROPERTY INTERFACE_INCLUDE_DIRECTORIES
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/dep/lusol-cpp/include>")
# hven's copy installs as libhven_lusol.a, so it cannot collide with a separately installed
# lusol-cpp (liblusol.a) in the same prefix. Only the archive's file name changes; the target
# is still `lusol` and is exported as hven::lusol.
set_target_properties(lusol PROPERTIES OUTPUT_NAME hven_lusol)

# The vendored libraries that are compiled, not header-only. The hven target links this list, and
# so does every target under tests/ that compiles hven's sources a second time.
set(HVEN_VENDORED_LIBRARIES lusol::lusol)

# Set up external dependencies
find_package(Threads REQUIRED)

# Apple Accelerate vs. Intel MKL resolution, plus the resulting
# INCLUDE_DIRS/LINK_LIBS, lives in cmake/hven_sparse_backend.cmake
# (hven_resolve_sparse_backend()). It hard FATAL_ERRORs when the platform
# backend cannot be located.
include(cmake/hven_sparse_backend.cmake)
hven_resolve_sparse_backend()

if(UNIX)
    list(APPEND LINK_LIBS m)
endif()

# ssids-cpp and metis-nd. After the backend: they take its BLAS and its OpenMP runtime.
if(HVEN_WITH_SPRAL)
    include(cmake/hven_sparse_solver.cmake)
endif()

################################################################################
# Preprocessor definitions the interior-point engine (src/ipm, src/model,
# src/util) assumes are set project-wide. Applied here, at directory
# scope, so every target configured below (hven itself, the
# hven_*_tests executables, and golden_rig) sees the same preprocessor
# state the engine's numerics depend on — most load-bearingly the first
# two, which must never be removed: Eigen matrices left uninitialized (the
# release-build default) can silently carry NaN/garbage into a computation
# instead of a reproducible zero, and EIGEN_DONT_PARALLELIZE keeps Eigen's own
# internal threading from contending with the engine's explicit thread pool.
add_compile_definitions(EIGEN_INITIALIZE_MATRICES_BY_ZERO)
add_compile_definitions(EIGEN_DONT_PARALLELIZE)
# fmt is already FMT_HEADER_ONLY (hven_dep_fmt, above); this additionally
# sets -DFMT_USE_LOCALE=0 so the engine's fmt-based printing is
# locale-independent.
add_compile_definitions(FMT_USE_LOCALE=0)
# The two sizing knobs the engine's headers/sources read directly (the QP
# thread default and the arena size) are NOT defined here at directory
# scope. They are usage requirements of the hven target -- one of them is
# read by a PUBLIC header -- so they are attached to the target itself,
# further down, where a consumer inherits them by linking rather than by
# happening to be configured under this directory.
if(WIN32)
    # clang-cl against the MSVC STL: std::mutex's constexpr default
    # constructor trips a known STL/compiler interaction the engine's
    # thread_pool.h (many std::mutex members) then hits at compile time.
    add_compile_definitions(_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR)

    # VERIFIED header chain that pulls <windows.h> into the interior-point
    # engine's translation units, unguarded (no NOMINMAX defined anywhere
    # before this definition): include/hven/detail/util/thread_pool.h itself
    # does `#elif defined(_WIN32) #include <windows.h>` (its Windows
    # thread-naming/affinity path), and that header is pulled in transitively
    # by non_linear_program.h -> ipm_solver.h -> every driver TU, so
    # windows.h's own `max`/`min` function-like macros are live for the rest
    # of each such translation unit -- exactly the classic collision with the
    # `std::max`/`std::min` calls further down in thread_pool.h itself and in
    # non_linear_program.h, barrier_math.h, inertia_regularization.h, and
    # others reached the same way. One further, independent site, same
    # pattern, found by a sweep of every <windows.h>/_WIN32 site:
    # src/util/get_core_count.cpp includes <Windows.h> directly (its
    # GetLogicalProcessorInformation path), with WIN32_LEAN_AND_MEAN locally
    # defined but no NOMINMAX. NOMINMAX/WIN32_LEAN_AND_MEAN are
    # compile-definition-only: no source is touched, and defining NOMINMAX
    # before ANY <windows.h> inclusion in a TU is exactly the documented,
    # standard fix for this exact collision. No core/ or linear/ file
    # includes <windows.h> at all (grepped clean), so narrowing what
    # windows.h itself declares (WIN32_LEAN_AND_MEAN, which
    # get_core_count.cpp already opts into locally) costs nothing here; hven
    # uses none of the subsystems it excludes (winsock, COM, GDI, ...).
    add_compile_definitions(NOMINMAX)
    add_compile_definitions(WIN32_LEAN_AND_MEAN)
endif()

################################################################################
# Code Directories
################################################################################

add_library(hven STATIC)
add_library(hven::hven ALIAS hven)

target_include_directories(hven PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

# The C++20 requirement TRAVELS WITH THE TARGET, not just with this directory.
# hven_compile_options() sets CMAKE_CXX_STANDARD, which governs targets defined
# under this project and nothing else: a parent project that does
# add_subdirectory(hven) and links hven::hven from a target of ITS own gets the
# headers without the standard, and include/hven/linear/symmetric_factor.h
# needs <concepts>. Below C++20 that consumer fails to compile, inside a header
# it did not write, for a reason its own CMakeLists never mentions. A PUBLIC
# compile feature makes the requirement part of the target's usage
# requirements, so a consumer is raised to C++20 instead of being diagnosed at
# the preprocessor.
target_compile_features(hven PUBLIC cxx_std_20)

# Consumers of hven::hven need Eigen types and the sparse-backend link flags,
# so these are linked PUBLIC rather than PRIVATE. INCLUDE_DIRS/LINK_LIBS are
# applied on every platform (on Apple, hven_resolve_sparse_backend() leaves
# them as just Threads::Threads + ${CMAKE_DL_LIBS} since MKL_* is never
# populated there) so there is one link block, not a platform-asymmetric one;
# AccelerateSparse::AccelerateSparse is added on top for Apple specifically.
#
# Every entry here is wrapped in $<BUILD_INTERFACE:...>: Eigen3::Eigen and
# fmt::fmt-header-only are ALIASes of local (non-exported) INTERFACE targets,
# and INCLUDE_DIRS/LINK_LIBS/AccelerateSparse::AccelerateSparse resolve to
# absolute paths captured on THIS build machine (MKL's find_library() hits,
# the Apple SDK's framework search). None of that belongs baked into
# hvenTargets.cmake -- install(EXPORT) would either reject the unexported
# ALIAS targets outright or silently pin an install-tree consumer to this
# machine's MKL location. BUILD_INTERFACE keeps all of it build-tree-only;
# the install/export block at the end of this file re-attaches every one of
# them for install-tree consumers via cmake/hvenConfig.cmake.in, which must
# be kept in sync with whatever is wrapped here.
target_link_libraries(hven PUBLIC
    $<BUILD_INTERFACE:Eigen3::Eigen>
    $<BUILD_INTERFACE:fmt::fmt-header-only>
    $<BUILD_INTERFACE:Threads::Threads>
)
# lusol-cpp: PRIVATE and NOT BUILD_INTERFACE-wrapped. A static library's private dependency is
# still on its consumers' link line ($<LINK_ONLY:hven::lusol> in hvenTargets.cmake), so the
# target is exported with hven (the install block below) instead of re-attached by
# hvenConfig.cmake.in.
# ssids-cpp and metis-nd are on the same terms (hven::ssids, hven::metis_nd).
target_link_libraries(hven PRIVATE ${HVEN_VENDORED_LIBRARIES})
target_include_directories(hven PUBLIC $<BUILD_INTERFACE:${INCLUDE_DIRS}>)
target_link_libraries(hven PUBLIC $<BUILD_INTERFACE:${LINK_LIBS}>)
if(APPLE)
    target_link_libraries(hven PUBLIC $<BUILD_INTERFACE:AccelerateSparse::AccelerateSparse>)
endif()

# Usage requirements a consumer's own translation units need regardless of
# whether they compile hven's Eigen/fmt-touching public headers via
# add_subdirectory or an installed hven::hven -- these are plain macros, not
# paths, so unlike the block above they are safe (and necessary) to bake
# directly into the exported target rather than route through BUILD_INTERFACE
# + config-file re-attachment. FMT_HEADER_ONLY was previously reached only by
# linking the fmt::fmt-header-only ALIAS (now BUILD_INTERFACE-only above);
# the other three were previously directory-scope add_compile_definitions()
# calls above, which apply to hven's own sources and anything add_subdirectory
# ()'d under this directory (src/, tests/) but never to an external consumer's
# translation units.
target_compile_definitions(hven PUBLIC
    FMT_HEADER_ONLY
    FMT_USE_LOCALE=0
    EIGEN_INITIALIZE_MATRICES_BY_ZERO
    EIGEN_DONT_PARALLELIZE
)

# Platform/backend macros that hven's PUBLIC headers themselves branch on --
# these change struct LAYOUT, not just codegen, so an install-tree consumer
# that omits them gets a different sizeof/offsetof than the library was built
# with. Audited by tracing the transitive #include closure of every header
# under include/hven/ that is NOT under include/hven/detail/ (the public
# surface) for #ifdef/#ifndef/#if defined() on anything hven's own build
# defines (as opposed to compiler/OS builtins like __APPLE__/_WIN32, which
# the consumer's own compiler already supplies correctly):
#
#   - USE_ACCELERATE_SPARSE gates two double members and two setter
#     declarations directly on IpmSolver's settings struct
#     (include/hven/ipm/ipm_solver.h) -- a real ABI-layout hazard on Apple.
#   - NOMINMAX / WIN32_LEAN_AND_MEAN / _DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR
#     are needed for include/hven/detail/util/thread_pool.h to
#     even COMPILE on Windows (it is reached from
#     include/hven/detail/model/non_linear_program.h, an installed header
#     that was public until M8 AP-2 B2); without them a Windows
#     consumer hits the exact <windows.h> max/min collision and
#     constexpr-mutex-constructor failure this project's own build works
#     around for itself (see the if(WIN32) add_compile_definitions() block
#     above).
#
# ACCELERATE_NEW_LAPACK / HVEN_USE_ACCELERATE_LAPACK were checked and are
# NOT exported: the only header that requires them
# (hven/detail/linear/lapacke_shim.h) is reached exclusively from
# src/linear/dense_symmetric_factor.cpp, never from any header a consumer
# includes. Likewise MKL_LP64 (mkl_types.h only branches on MKL_ILP64, which
# hven never defines, so MKL_INT is `int` regardless) and the MKL_INT-using
# headers (pardiso_session.h, fault_injection.h, accelerate_session.h) are
# .cpp-only, never reached from a public header either.
if(APPLE)
    target_compile_definitions(hven PUBLIC USE_ACCELERATE_SPARSE)
endif()
if(WIN32)
    target_compile_definitions(hven PUBLIC
        NOMINMAX
        WIN32_LEAN_AND_MEAN
        _DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR
    )
endif()

# The alignment Eigen assumes for its own heap allocations and fixed-size
# vectorized types (EIGEN_MAX_ALIGN_BYTES) is the actual ABI-layout quantity
# behind the heap corruption scripts/check_install_smoke.sh found live: it is
# derived from whichever SIMD ISA macros (__AVX512F__/__AVX__/__AVX2__/...)
# are defined at the point <Eigen/Core> is included, which SIMD_FLAGS (below)
# controls for hven's own sources but says nothing about a consumer's TU.
# Codegen flags (-march/-mtune/-ffast-math/the inline-threshold pair) are
# NOT re-exported here -- they affect instruction selection, not layout, and
# exporting them would (a) force -march=native to re-evaluate on the
# consumer's own host, which gives NO cross-machine guarantee and can
# reproduce the exact corruption class this is fixing if the consumer's CPU
# supports a narrower ISA than the build machine's, (b) silently flip a
# strict-FP consumer to fast-math, and (c) collide with any consumer that
# sets its own -inline-threshold (an unwrapped "-mllvm"/"-inline-threshold=N"
# pair split by CMake's option de-duplication is a hard clang error the
# moment the consumer's value differs from hven's). Resolved by an actual
# compile+run against hven's own SIMD_FLAGS (cmake/probes/
# eigen_max_align_bytes.cpp) rather than duplicating Eigen's ISA-to-alignment
# table here, so it tracks Eigen's own logic exactly and can never drift.
#
# Invoked as a direct compiler call (execute_process), not try_compile/
# try_run: try_compile's generated CMakeLists.txt unconditionally forwards
# the CALLING scope's CURRENT CMAKE_CXX_FLAGS (which cmake/FindMKL.cmake
# mutates via a bare `set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -DMKL_LP64
# ${ABI}")`, above) with a plain set() that silently shadows any override
# passed through CMAKE_FLAGS "-DCMAKE_CXX_FLAGS=..." -- confirmed live: that
# form of this probe compiled with "-DMKL_LP64 -m64" only and reported 16
# regardless of SIMD_FLAGS, i.e. it never saw -march=native at all. Calling
# the compiler directly sidesteps try_compile's variable-forwarding rules
# entirely and uses exactly and only the flags listed here.
execute_process(
    COMMAND "${CMAKE_CXX_COMPILER}" -std=c++20 ${SIMD_FLAGS}
        -I "${CMAKE_CURRENT_SOURCE_DIR}/dep/eigen"
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/probes/eigen_max_align_bytes.cpp"
        -o "${CMAKE_CURRENT_BINARY_DIR}/hven_align_probe"
    RESULT_VARIABLE _hven_align_compile_result
    OUTPUT_VARIABLE _hven_align_compile_output
    ERROR_VARIABLE _hven_align_compile_output
)
if(NOT _hven_align_compile_result EQUAL 0)
    message(FATAL_ERROR
        "hven: failed to compile the EIGEN_MAX_ALIGN_BYTES probe (see "
        "cmake/probes/eigen_max_align_bytes.cpp) with SIMD_FLAGS='${SIMD_FLAGS}': "
        "${_hven_align_compile_output}")
endif()
execute_process(
    COMMAND "${CMAKE_CURRENT_BINARY_DIR}/hven_align_probe"
    RESULT_VARIABLE _hven_align_run_result
    OUTPUT_VARIABLE HVEN_EIGEN_MAX_ALIGN_BYTES
)
if(NOT _hven_align_run_result EQUAL 0 OR NOT HVEN_EIGEN_MAX_ALIGN_BYTES MATCHES "^[0-9]+$")
    message(FATAL_ERROR
        "hven: failed to run the EIGEN_MAX_ALIGN_BYTES probe (exit "
        "${_hven_align_run_result}, output '${HVEN_EIGEN_MAX_ALIGN_BYTES}'). "
        "This value is required to export a correct ABI contract to hven's "
        "consumers -- see cmake/probes/eigen_max_align_bytes.cpp.")
endif()
unset(_hven_align_compile_result)
unset(_hven_align_compile_output)
unset(_hven_align_run_result)
message(STATUS
    "hven: EIGEN_MAX_ALIGN_BYTES resolved to ${HVEN_EIGEN_MAX_ALIGN_BYTES} "
    "for the active SIMD flags")
# PUBLIC (not INTERFACE-only): forcing this on hven's own sources too is a
# no-op (it is exactly the value Eigen would have auto-derived from the same
# SIMD_FLAGS) and removes any risk of the exported value silently drifting
# from what hven's own build actually used.
target_compile_definitions(hven PUBLIC
    EIGEN_MAX_ALIGN_BYTES=${HVEN_EIGEN_MAX_ALIGN_BYTES})
# The same value on the vendored Eigen target, so every in-tree TU that
# includes Eigen agrees with hven's -- including those that link
# Eigen3::Eigen but not hven::hven (the golden rig's support objects, the
# seam executables). The probe always sees SIMD_FLAGS, but SIMD_FLAGS reach
# only Release/RelWithDebInfo compiles; in any other configuration a TU
# without this define auto-derives a smaller value (16 without AVX), which
# flips EIGEN_MALLOC_ALREADY_ALIGNED. Linked into one binary with hven, the
# two variants of each COMDAT Eigen allocator (plain realloc vs the
# offset-header handmade_aligned_realloc) are an ODR violation, and the
# variant the linker keeps follows object order: a Makefile-generator Debug
# build corrupted the heap in hven_golden_rig/_audit (CF-1-R1) while the
# Ninja preset's order happened not to crash.
target_compile_definitions(hven_dep_eigen INTERFACE
    EIGEN_MAX_ALIGN_BYTES=${HVEN_EIGEN_MAX_ALIGN_BYTES})

# The same value, readable from C++: the generated hven/core/build_config.h records the
# alignment the library was built with (installed alongside the other headers), so a consumer
# can check its own translation unit against it without reading hvenTargets.cmake.
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/include/hven/core/build_config.h.in"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/include/hven/core/build_config.h"
    @ONLY)
target_include_directories(hven PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/generated/include>)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/generated/include/hven/core/build_config.h"
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/hven/core)

target_compile_options(hven PRIVATE ${COMPILE_FLAGS})

# HVEN_VERSION_STRING follows the version-string-on-the-command-line idiom: it makes src/core/version.cpp forward the single source
# of truth (this file's `project()` VERSION) instead of carrying its own hardcoded
# copy, and gives tests/core/test_version.cpp the same macro to compare
# against so the test actually guards against the two drifting apart.
target_compile_definitions(hven PRIVATE HVEN_VERSION_STRING="${PROJECT_VERSION}")

# The engine's two build-supplied sizing knobs.
#
# HVEN_DEFAULT_IPM_THREADS, the most threads the interior-point solver takes
# by itself (with common.threads = 0 it chooses the smaller of this and the
# physical cores the process may use), is PUBLIC:
# include/hven/ipm/ipm_options.h carries the #ifndef fallback, src/ipm/ipm_solver.cpp
# resolves common.threads = 0 against it, and src/ipm/solver_init.cpp sizes the
# Accelerate thread pool from it.
#
# HVEN_DEFAULT_ARENA_SIZE is PRIVATE: the only reader is
# src/util/memory_management.cpp, an hven source, and nothing in
# any header names it.
target_compile_definitions(hven
    PUBLIC HVEN_DEFAULT_IPM_THREADS=8
    PRIVATE HVEN_DEFAULT_ARENA_SIZE=256)

# Sources come from src/CMakeLists.txt via target_sources(hven PRIVATE ...).
add_subdirectory(src)

################################################################################
# SNOPT — the SQP engine's third-party comparison oracle (migrated at M3;
# foreign solvers are permitted in bench/analysis as comparison oracles by
# standing policy, never on the library surface).
#
# SNOPT is COMMERCIAL AND NOT VENDORED. Its binary and licence stay entirely
# OUTSIDE this repository and are referenced by path; nothing SNOPT-derived is
# committed here — see bench/snopt_f7_driver.h's banner for the full source
# firewall.
#
# THE GUARD IS LOAD-BEARING, NOT A CONVENIENCE. The SQP suite's SNOPT gate
# tests and the SNOPT bench target are built ONLY when an installation is
# actually found; without one the suite registers its no-SNOPT count and no
# target references SNOPT. Both configurations are proven at the M3 gate, by
# configuring once with -DHVEN_SQP_SNOPT_DIR pointed at a nonexistent path.
#
# The detection lives HERE, above both add_subdirectory calls, because
# tests/ is added before bench/ and both consume the single result — a cache
# variable set inside bench/ would not exist yet when tests/ is configured.
################################################################################
set(HVEN_SQP_SNOPT_DIR "$ENV{HOME}/Software/snopt7" CACHE PATH
    "Path to a SNOPT 7 installation (expects include/snoptProblem.hpp and lib/libsnopt7_cpp). \
Set to a nonexistent path to build without SNOPT.")

set(HVEN_SQP_HAVE_SNOPT OFF)
if(NOT WIN32 AND EXISTS "${HVEN_SQP_SNOPT_DIR}/include/snoptProblem.hpp")
    # The public C++ interface layer (libsnopt7_cpp) and the solver core
    # (libsnopt7). Both are required: the wrapper classes live in the former
    # and every f_sn* entry point in the latter. NO_DEFAULT_PATH keeps this
    # from silently picking up some other SNOPT on the system.
    find_library(HVEN_SQP_SNOPT_CPP_LIBRARY NAMES snopt7_cpp
        HINTS "${HVEN_SQP_SNOPT_DIR}/lib" NO_DEFAULT_PATH)
    find_library(HVEN_SQP_SNOPT_LIBRARY NAMES snopt7
        HINTS "${HVEN_SQP_SNOPT_DIR}/lib" NO_DEFAULT_PATH)
    if(HVEN_SQP_SNOPT_CPP_LIBRARY AND HVEN_SQP_SNOPT_LIBRARY)
        set(HVEN_SQP_HAVE_SNOPT ON)
        add_library(hven_sqp_snopt INTERFACE)
        # SYSTEM so SNOPT's headers never contribute warnings to our build.
        target_include_directories(hven_sqp_snopt SYSTEM INTERFACE
            "${HVEN_SQP_SNOPT_DIR}/include")
        # libsnopt7 is a Fortran library, so libgfortran is required at link
        # time even though every caller here is C++. The Itanium C++ ABI is
        # shared between the GCC build of the wrapper and this clang build,
        # and no std:: type crosses the interface (the wrapper's ABI is raw
        # pointers and PODs only), so mixing the two is safe.
        target_link_libraries(hven_sqp_snopt INTERFACE
            "${HVEN_SQP_SNOPT_CPP_LIBRARY}" "${HVEN_SQP_SNOPT_LIBRARY}" gfortran)
        # Consumers compile against the same guard the sources test, so a
        # translation unit compiled without SNOPT is inert rather than broken.
        target_compile_definitions(hven_sqp_snopt INTERFACE HVEN_SQP_HAVE_SNOPT)
        message(STATUS "SNOPT found at ${HVEN_SQP_SNOPT_DIR} "
                       "(${HVEN_SQP_SNOPT_CPP_LIBRARY}); SNOPT bench + gate test enabled")
    else()
        message(STATUS "SNOPT headers found at ${HVEN_SQP_SNOPT_DIR} but libraries were not; "
                       "building WITHOUT SNOPT")
    endif()
else()
    message(STATUS "No SNOPT installation at HVEN_SQP_SNOPT_DIR=${HVEN_SQP_SNOPT_DIR}; "
                   "building WITHOUT SNOPT (the SQP suite stays at its no-SNOPT size)")
endif()

# One Accelerate thread for every test: with more, counters can differ from run to run.
# HVEN_GTEST_PROPERTIES goes to every gtest_discover_tests() call and is empty off Apple; the
# function at the end of this file gives the add_test() tests the same setting.
# ENVIRONMENT_MODIFICATION applies on top of a test's own ENVIRONMENT, which it keeps.
set(HVEN_GTEST_PROPERTIES "")
if(APPLE)
    set(HVEN_TEST_THREAD_ENVIRONMENT "VECLIB_MAXIMUM_THREADS=set:1")
    set(HVEN_GTEST_PROPERTIES
        PROPERTIES ENVIRONMENT_MODIFICATION "${HVEN_TEST_THREAD_ENVIRONMENT}")
endif()

if(HVEN_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# The SQP engine's bench harness (bench/CMakeLists.txt). Built whenever the
# SQP suite is, not only under HVEN_BUILD_BENCH: the suite's subprocess
# wall-deadline tests invoke the corpus runner binary, and the probes ride
# along because an uncompiled probe rots silently. UNIX-only, matching tests/sqp — the corpus runner
# enforces wall deadlines by fork/exec.
if(NOT WIN32 AND (HVEN_BUILD_TESTS OR HVEN_BUILD_BENCH))
    add_subdirectory(bench)
endif()

################################################################################
# Examples. examples/CMakeLists.txt serves both ways it can be built: from here
# (hven::hven is the in-tree alias) and as its own top-level project against an
# install tree, the way a stranger would. Default ON at top level (see the option).
################################################################################
if(HVEN_BUILD_EXAMPLES)
    enable_testing()
    add_subdirectory(examples)
endif()

################################################################################
# Install / export
#
# No PROJECT_IS_TOP_LEVEL guard: hven's primary consumer pulls this
# project in via add_subdirectory() and needs these same rules to fire as
# part of ITS OWN `cmake --install` so libhven.a, hven's headers, and hven's
# own export files land inside that consumer's install tree alongside its
# own -- that is the only way a `find_package()` install-tree consumer of
# the parent project ends up able to link the solver symbols its headers
# declare. A consumer that wants
# hven on its own still gets a normal install by configuring hven/ as the
# top-level project (its CMakeLists.txt already tests that way -- see
# cmake/git-submodule-*.cmake and the FATAL_ERROR guards above, which run
# the same regardless of who is the top-level project).
#
# Only the `hven` target and the vendored compiled libraries it links (`lusol`;
# with HVEN_WITH_SPRAL also `ssids` and `metis_nd`) are installed/exported.
# hven_dep_eigen and hven_dep_fmt (the local INTERFACE
# targets ALIASed to Eigen3::Eigen / fmt::fmt-header-only) are deliberately
# NOT part of hvenTargets: every link
# to them on the `hven` target above is BUILD_INTERFACE-wrapped, so they
# never appear in the exported target's usage requirements in the first
# place, and install(EXPORT) never has to reason about exporting an ALIAS of
# a target that is itself un-exported.
################################################################################

include(CMakePackageConfigHelpers)

# No INCLUDES DESTINATION here: the `hven` target already declares its own
# $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}> include directory (see
# target_include_directories(hven PUBLIC ...) above) -- adding INCLUDES
# DESTINATION on top of that duplicated the same path twice in the generated
# hvenTargets.cmake's INTERFACE_INCLUDE_DIRECTORIES. One source of truth.
install(TARGETS hven
    EXPORT hvenTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

# lusol-cpp's static library (libhven_lusol.a), in the same export set: libhven.a's link interface
# names it, so install(EXPORT) requires it there, and hvenTargets.cmake defines it as
# hven::lusol for that link line alone. Its headers are not installed (see the lusol-cpp block
# above); its licence is in notices/.
install(TARGETS lusol
    EXPORT hvenTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

# ssids-cpp's and metis-nd's static libraries (libhven_ssids.a, libhven_metis_nd.a), likewise.
if(HVEN_WITH_SPRAL)
    install(TARGETS ssids metis_nd
        EXPORT hvenTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    )
endif()

# The licence of hven and the notices of what is linked or compiled into it, in one folder, for a
# program that is distributed with hven inside (docs/build.md).
set(_hven_notices
    LICENSE
    cmake/LICENSE.FindMKL
    notices/asset-apache2.txt
    notices/boost-bsl1.txt
    notices/eigen-mpl2.txt
    notices/fmt-mit.txt
    notices/lusol-cpp-mit-bsd3.txt)
if(NOT APPLE)
    list(APPEND _hven_notices notices/intel-issl.pdf)
endif()
if(HVEN_WITH_SPRAL)
    list(APPEND _hven_notices notices/metis-nd-apache2.txt notices/ssids-cpp-bsd3.txt)
endif()
install(FILES ${_hven_notices} DESTINATION ${CMAKE_INSTALL_DATADIR}/hven/notices)

install(DIRECTORY include/hven
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
    FILES_MATCHING PATTERN "*.h"
)

# Eigen and fmt are vendored submodules with no install rules of their own;
# hven publishes them under the standard Eigen3::Eigen / fmt::fmt-header-only
# names (see the hven_dep_eigen/hven_dep_fmt block above), so a self-contained
# install needs their headers too -- flattened directly into
# CMAKE_INSTALL_INCLUDEDIR, the same include root hven's own headers land in,
# so hvenConfig.cmake.in can reconstruct both as IMPORTED targets purely from
# PACKAGE_PREFIX_DIR without any consumer-side find_package(Eigen3) /
# find_package(fmt). This mirrors the parent project's own root CMakeLists.txt precedent
# for the identical situation (its bundled-Eigen / bundled-fmt install
# blocks) -- chosen over find_dependency(Eigen3)/find_dependency(fmt) because
# neither is a real, independently-installed package here: they are vendored
# submodule checkouts with no upstream Config file, so find_dependency would
# require a consumer to have their OWN Eigen3/fmt CMake packages installed,
# which is not this project's vendoring contract on the add_subdirectory side
# either.
if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/dep/eigen/Eigen/Core")
    message(FATAL_ERROR
        "Bundled Eigen not found at dep/eigen/. "
        "Run: git submodule update --init dep/eigen")
endif()
install(DIRECTORY dep/eigen/Eigen
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
install(DIRECTORY dep/eigen/unsupported
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/dep/fmt/include/fmt/format.h")
    message(FATAL_ERROR
        "Bundled fmt not found at dep/fmt/. "
        "Run: git submodule update --init dep/fmt")
endif()
install(DIRECTORY dep/fmt/include/fmt
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

# MKL and AccelerateSparse are real system/SDK dependencies, not vendored
# ones -- unlike Eigen/fmt above, a consumer must independently have MKL (or,
# on Apple, the Accelerate framework) available, exactly as an
# add_subdirectory() consumer already must. hvenConfig.cmake.in re-finds
# whichever one hven itself was built against via find_dependency(), which
# needs these two custom Find modules (neither MKL nor AccelerateSparse ships
# a real upstream CMake package) on the consumer's module path -- install
# them alongside the rest of the package config, the same pattern the parent
# project's own root CMakeLists.txt uses for the identical re-find.
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/FindMKL.cmake"
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/FindAccelerateSparse.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/hven
)

if(APPLE)
    set(HVEN_SPARSE_SOLVER "AccelerateSparse")
else()
    set(HVEN_SPARSE_SOLVER "MKL")
endif()
# hvenConfig.cmake.in records whether the second sparse solver is in the library.
if(HVEN_WITH_SPRAL)
    set(HVEN_WITH_SPRAL_INSTALLED ON)
else()
    set(HVEN_WITH_SPRAL_INSTALLED OFF)
endif()
# hvenConfig.cmake.in replays this before find_dependency(MKL).
set(HVEN_MKL_THREADING_INSTALLED "${HVEN_MKL_THREADING}")

write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/hvenConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)

# PATH_VARS CMAKE_INSTALL_INCLUDEDIR makes @PACKAGE_CMAKE_INSTALL_INCLUDEDIR@
# available in hvenConfig.cmake.in, computed relative to the relocated
# install prefix rather than the hardcoded literal "include" -- a consumer
# that installs hven with -DCMAKE_INSTALL_INCLUDEDIR=<something else> still
# gets a config file whose EXISTS checks (Eigen/fmt/hven headers) point at
# where the headers actually landed.
configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/hvenConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/hvenConfig.cmake"
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/hven
    PATH_VARS CMAKE_INSTALL_INCLUDEDIR
)

install(EXPORT hvenTargets
    FILE hvenTargets.cmake
    NAMESPACE hven::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/hven
)

install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/hvenConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/hvenConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/hven
)

################################################################################
# One Accelerate thread for the add_test() tests (see HVEN_GTEST_PROPERTIES above). Last in the
# file, so that every directory's tests exist.
################################################################################
if(APPLE)
    function(_hven_pin_test_threads dir)
        get_property(_tests DIRECTORY "${dir}" PROPERTY TESTS)
        if(_tests)
            set_property(TEST ${_tests} DIRECTORY "${dir}" APPEND PROPERTY
                ENVIRONMENT_MODIFICATION "${HVEN_TEST_THREAD_ENVIRONMENT}")
        endif()
        get_property(_subdirs DIRECTORY "${dir}" PROPERTY SUBDIRECTORIES)
        foreach(_subdir IN LISTS _subdirs)
            _hven_pin_test_threads("${_subdir}")
        endforeach()
    endfunction()
    # set_property(TEST ... DIRECTORY) needs CMake 3.28.
    if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.28)
        _hven_pin_test_threads("${CMAKE_CURRENT_SOURCE_DIR}")
    else()
        message(STATUS "hven tests: CMake older than 3.28; VECLIB_MAXIMUM_THREADS=1 is set for "
                       "the Google Test tests only")
    endif()
endif()
