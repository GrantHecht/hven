################################################################################
# Flags kept identical to the module this was extracted from.
#
# hven_compile_options()
#
# Assembles hven's shared C++ compile-flag set: SIMD architecture flags,
# release/debug flags, LTO/IPO settings, floating-point mode (derived from
# HVEN_FP_MODE), sanitizer instrumentation, and the combined COMPILE_FLAGS
# list consumed by targets across the project (src/, tests/, bench/,
# bindings/).
#
# Implemented as a macro, not a function: it sets many caller-scope variables
# (COMPILE_FLAGS, CMAKE_POSITION_INDEPENDENT_CODE, CMAKE_CXX_STANDARD,
# CMAKE_INTERPROCEDURAL_OPTIMIZATION, ...) that must be visible to code that
# runs after this is called (add_subdirectory() calls elsewhere in the root
# CMakeLists.txt). A function() would confine all of those to a function-local
# scope and drop them on return unless every one were forwarded individually
# via PARENT_SCOPE; a macro avoids that entirely by executing directly in the
# caller's scope, matching the behavior of the code this was extracted from.
#
# Extracted from a compile-options module -- no flag values were changed by
# the extraction.
#
# Prerequisites the caller must set before invoking (all read from caller
# scope; the wheel path below sets two of them itself, noted per entry):
#
#   HVEN_FP_MODE    STRICT | SAFER_FAST. Selects FP_FLAGS. An unset or
#                   unrecognized value silently yields no FP flags, so callers
#                   should validate it first.
#   _HVEN_WINDOWS_CLANG_NO_FINITE_MATH_ONLY_FLAG
#                   The spelling of -fno-finite-math-only that the active
#                   Windows frontend accepts ("/clang:-..." under clang-cl).
#                   Only read when WIN32 and HVEN_FP_MODE=SAFER_FAST.
#   BUILD_HVEN_WHEEL
#                   TRUE selects the portable wheel SIMD baseline (AVX2 /
#                   apple-m1) and forces LTO; unset/FALSE selects -march=native.
#   HVEN_LINK_TIME_OPT
#                   TRUE enables IPO/LTO. Ignored when BUILD_HVEN_WHEEL forces
#                   it on. FALSE/unset does NOT disable IPO -- it leaves
#                   CMAKE_INTERPROCEDURAL_OPTIMIZATION exactly as the caller
#                   left it (see the else() branch below).
#   CLANG_MAX_INLINE_DEPTH
#                   Value for Clang's -inline-threshold. Overwritten to 400 by
#                   the wheel path; otherwise used as given.
#   COMPILE_TIME_TRACE
#                   ON adds -ftime-trace directory-wide (Clang only).
################################################################################

macro(hven_compile_options)

set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(SIMD_FLAGS)
set(FP_FLAGS)
# RELEASE_FLAGS/DEBUG_FLAGS/COMMON_FLAGS/COMPILE_FLAGS are accumulator
# variables this macro only ever APPENDs to below -- reset here for the same
# reason SIMD_FLAGS/FP_FLAGS are reset just above. This macro is a macro, not
# a function, so it executes directly in the CALLER's variable scope; when
# hven is add_subdirectory()'d by a parent project that has ALREADY called
# ITS OWN, identically-named compile-options macro in that same scope (the
# parent project does, via its own macro of the same kind, before
# add_subdirectory(dep/hven)), add_subdirectory's child scope still sees the
# parent's values for any variable this macro does not locally reset first.
# Without this reset, hven's own target ends up compiled with BOTH the
# parent's flag lists AND hven's own appended after them -- normally
# silently redundant (harmless duplicate flags), but a HARD clang error the
# moment they disagree: found live via a parent-project wheel configure,
# where the parent project's own -inline-threshold=400 leaked into hven's
# target's command line ahead of
# hven's own (default) -inline-threshold=225, and CMake's option
# de-duplication collapsed the shared "-mllvm" down to one copy, leaving the
# second "-inline-threshold=225" as an argument clang rejects outright with
# no "-mllvm" of its own.
set(COMMON_FLAGS)
set(RELEASE_FLAGS)
set(DEBUG_FLAGS)


# Release Flags
if(NOT WIN32)
    list(APPEND RELEASE_FLAGS "-O3")
endif()


## Generic Binary Flags
if(BUILD_HVEN_WHEEL)
    # Detect architecture for wheel builds
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64|ARM64")
        # ARM64 wheels are macOS-only (Apple Silicon); target M1 baseline
        list(APPEND SIMD_FLAGS "-mcpu=apple-m1")
        message(STATUS "Building ARM64 wheel targeting Apple M1+")
    elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
        # x86-64 (Intel/AMD) - use AVX2 (x86-64-v3 flags written out for older compilers)
        list(APPEND SIMD_FLAGS "-mcx16")
        list(APPEND SIMD_FLAGS "-mpopcnt")
        list(APPEND SIMD_FLAGS "-msse3")
        list(APPEND SIMD_FLAGS "-msse4.1")
        list(APPEND SIMD_FLAGS "-msse4.2")
        list(APPEND SIMD_FLAGS "-mssse3")
        list(APPEND SIMD_FLAGS "-mavx")
        list(APPEND SIMD_FLAGS "-mavx2")
        list(APPEND SIMD_FLAGS "-mbmi")
        list(APPEND SIMD_FLAGS "-mbmi2")
        list(APPEND SIMD_FLAGS "-mf16c")
        list(APPEND SIMD_FLAGS "-mfma")
        list(APPEND SIMD_FLAGS "-mlzcnt")
        list(APPEND SIMD_FLAGS "-mmovbe")
        list(APPEND SIMD_FLAGS "-mxsave")
        message(STATUS "Building x86-64 wheel with AVX2 support")
    else()
        # Fallback for other architectures
        list(APPEND SIMD_FLAGS "-march=native")
        message(WARNING "Unknown architecture ${CMAKE_SYSTEM_PROCESSOR}, using -march=native")
    endif()

    # Windows runs out of ram with HVEN_LINK_TIME_OPT on gh-actions
    if(NOT WIN32)
        if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
            list(APPEND SIMD_FLAGS "-mtune=skylake")
        endif()
    endif()
    set(HVEN_LINK_TIME_OPT TRUE)   ### DO LTO - Recommended for full release
    set(CLANG_MAX_INLINE_DEPTH 400)

else()
    # HVEN_SIMD_ARCH selects the SIMD target for non-wheel builds. The default,
    # `native`, is the library's regime and the regime every re-derived pin
    # was derived under. CI jobs pass a FIXED baseline (`x86-64-v3` on the
    # x86 jobs, `apple-m1` on the macOS job) so each job compiles ONE
    # defined arithmetic instead of a per-runner `native` lottery — the CI
    # flag posture decided with the uniform-flag-regime change. Rationale, alternatives, and the
    # L-1 flake-class evidence: docs/notes/2026-08-16-m3-u0-design.md §2 and
    # docs/notes/2026-08-15-linux-runner-divergence-register.md.
    set(HVEN_SIMD_ARCH "native" CACHE STRING
        "SIMD target for non-wheel builds: native (default), an -march= value \
(e.g. x86-64-v3), or an Apple -mcpu= value (apple-*)")
    if(HVEN_SIMD_ARCH STREQUAL "native")
        list(APPEND SIMD_FLAGS "-march=native")
        if(NOT WIN32)
            list(APPEND SIMD_FLAGS "-mtune=native")
        endif()
    elseif(HVEN_SIMD_ARCH MATCHES "^apple-")
        list(APPEND SIMD_FLAGS "-mcpu=${HVEN_SIMD_ARCH}")
    else()
        list(APPEND SIMD_FLAGS "-march=${HVEN_SIMD_ARCH}")
    endif()
endif()


if(WIN32)
     list(APPEND RELEASE_FLAGS "/MD")
     list(APPEND RELEASE_FLAGS "/DNDEBUG")
     list(APPEND RELEASE_FLAGS "/O2")
     list(APPEND RELEASE_FLAGS "/Ob2")
     list(APPEND SIMD_FLAGS "/arch:AVX2")
     list(APPEND RELEASE_FLAGS "/GS-")
     list(APPEND RELEASE_FLAGS "/Gw")
endif()

if(NOT WIN32)
    # Debugging Flags
    set(DEBUG_FLAGS "-g" "-ggdb3")
    # Common Flags
    list(APPEND COMMON_FLAGS "-pthread")
endif()


# HVEN_LINK_TIME_OPT's REACH, stated because a set() in an included .cmake
# module is easy to misread as reaching nothing. include() introduces NO
# variable scope of its own, and this is a macro (see the macro's definition
# above), not a function, so every set() below executes in the CALLER's scope
# -- the scope of the root CMakeLists.txt at the point it invokes
# hven_compile_options() (CMakeLists.txt:158), which is ABOVE both
# add_subdirectory() calls. That reach is exactly why the old else() below
# could switch a caller's own IPO off. CMAKE_INTERPROCEDURAL_OPTIMIZATION is
# read by add_library()/add_executable() to initialise each target's
# INTERPROCEDURAL_OPTIMIZATION property, so setting it here DOES reach hven and
# every target defined after this call. Verified, not assumed: with
# HVEN_LINK_TIME_OPT=ON a Release configure puts -flto=thin on all 43 of the
# hven target's compile entries -- the 42 objects archived into libhven.a plus
# the target's PCH -- and on the link lines of its consumers
# (docs/notes/data/2026-09-m6-w6-lto/reach.txt).
if(HVEN_LINK_TIME_OPT)
  if(${CMAKE_CXX_COMPILER_ID} STREQUAL "Clang")
    if(WIN32)
        ## clang-cl flag
        if(BUILD_HVEN_WHEEL)
            ## Do full LTO for CI builds since it is single threaded anyway
            list(APPEND RELEASE_FLAGS "-flto=full")
            list(APPEND RELEASE_FLAGS "/opt:lldltojobs=1")
        else()
            list(APPEND RELEASE_FLAGS "-flto=thin")
            list(APPEND RELEASE_FLAGS "/opt:lldltojobs=8")
        endif()
    else()
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)
    endif()

  elseif(${CMAKE_CXX_COMPILER_ID} STREQUAL "GNU")
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)
    set(CMAKE_CXX_COMPILE_OPTIONS_IPO ${CMAKE_CXX_COMPILE_OPTIONS_IPO} -flto=1)
  endif()

else()
  # THIS BRANCH DELIBERATELY DOES NOTHING.
  #
  # It used to `set(CMAKE_INTERPROCEDURAL_OPTIMIZATION OFF)`. Because this is a
  # macro, that set() landed in the caller's directory scope and SHADOWED the
  # cache entry a consumer's own -DCMAKE_INTERPROCEDURAL_OPTIMIZATION=ON
  # created: a project that turns IPO on for itself, includes hven, and leaves
  # HVEN_LINK_TIME_OPT alone had its IPO silently switched off -- for its own
  # targets too, since the variable is directory-scoped, not hven-scoped.
  # It is the same shadow class one level down from the directory-scoped
  # variable problem, and is exercised by the install/consume smoke check.
  #
  # Leaving the variable alone is the whole fix, and it changes nothing for the
  # default caller: with HVEN_LINK_TIME_OPT OFF and nothing else set,
  # CMAKE_INTERPROCEDURAL_OPTIMIZATION stays UNSET, which is CMake's own "no
  # IPO". What moves is only the case where the caller had already said ON --
  # hven now respects that answer instead of overwriting it. HVEN_LINK_TIME_OPT
  # therefore turns IPO ON and never turns it OFF; a caller that wants it off
  # says so itself.
  #
  # The BUILD_HVEN_WHEEL branch's forcing above is unaffected: it sets
  # HVEN_LINK_TIME_OPT TRUE, so the wheel path takes the ON branch.
endif()



list(APPEND COMMON_FLAGS "$<$<STREQUAL:${CMAKE_CXX_COMPILER_ID},Clang>:-mllvm>")
list(APPEND COMMON_FLAGS "$<$<STREQUAL:${CMAKE_CXX_COMPILER_ID},Clang>:-inline-threshold=${CLANG_MAX_INLINE_DEPTH}>")



if(${CMAKE_CXX_COMPILER_ID} STREQUAL "GNU" AND FALSE)
    list(APPEND RELEASE_FLAGS "-finline-limit=1000")
    list(APPEND RELEASE_FLAGS "--param=inline-unit-growth=500")    #40,40
    list(APPEND RELEASE_FLAGS "--param=early-inlining-insns=50")   #14,14
    list(APPEND RELEASE_FLAGS "--param=large-function-insns=3500") #2700,2700
    list(APPEND RELEASE_FLAGS "--param=large-function-growth=120") #100,100
    list(APPEND RELEASE_FLAGS "--param=inline-min-speedup=10")     #30,15
endif()


if(NOT WIN32)
  list(APPEND RELEASE_FLAGS "-fomit-frame-pointer")
  list(APPEND RELEASE_FLAGS "-fno-stack-protector")
  #list(APPEND RELEASE_FLAGS "-fcf-protection=none")
  list(APPEND RELEASE_FLAGS "-fno-asynchronous-unwind-tables")

  # Align every loop head to 32 bytes.
  #
  # Without this, a loop head lands wherever the accumulated .text size of
  # everything linked before it happens to put it, and the engine's hot loops
  # sit at a different offset after any unrelated translation unit changes
  # size. That is not a theoretical hazard: sixteen bytes of padding injected
  # into a TU that links ahead of the interior-point engine -- with no source
  # logic changed anywhere -- moved NonLinearProgram::analyze_sparsity's loop
  # heads from a 32-byte boundary to mid-window and cost 2.4% of whole-solve
  # wall time on Zen 3, whose instruction fetch and op cache both work in
  # 32-byte windows. A padding sweep showed the penalty is a cliff at
  # (offset mod 32) == 16 and zero at 0, 32, 48, 64 and 128, so what was
  # being measured was which side of a fetch window the loop opened on.
  #
  # Pinning loop heads to the window boundary removes that degree of freedom:
  # the same two arms then read the same time, and the flag costs nothing on
  # an arm that was already lucky. It buys determinism against this class of
  # perturbation, not layout-independent timing in general -- function starts
  # and data layout still move. Price: about 1.6% more archive.
  #
  # Derived and verified on Linux with clang; the 32 is Zen 3's fetch-window
  # size. The macOS and Windows jobs have not been measured for it, and the
  # Windows branch above does not carry it at all (MSVC-style frontends have
  # no equivalent switch).
  list(APPEND RELEASE_FLAGS "-falign-loops=32")
endif()

if(HVEN_FP_MODE STREQUAL "STRICT")
    # No fast-math, and contraction as the compiler has it by default: one
    # regime on every platform. A GNU-style front end needs no flag for that.
    # Windows names it: /fp:precise. /fp:strict is a different regime (no
    # contraction, strict floating-point exceptions, the caller's rounding
    # mode) and belongs to the strict directories and lusol-cpp alone, which
    # put it behind these flags themselves (cmake/hven_strict_fp.cmake).
    if(WIN32)
        list(APPEND FP_FLAGS "/fp:precise")
    endif()
elseif(HVEN_FP_MODE STREQUAL "SAFER_FAST")
    if(WIN32)
        list(APPEND FP_FLAGS "/fp:fast")
        list(APPEND FP_FLAGS "${_HVEN_WINDOWS_CLANG_NO_FINITE_MATH_ONLY_FLAG}")
    else()
        list(APPEND FP_FLAGS "-ffast-math")
        list(APPEND FP_FLAGS "-fno-finite-math-only")
    endif()
endif()

list(APPEND RELEASE_FLAGS ${SIMD_FLAGS})
list(APPEND RELEASE_FLAGS ${FP_FLAGS})


################################################################################
# Sanitizers (opt-in; off by default)
#
# Two mutually exclusive modes:
#
# HVEN_ENABLE_SANITIZERS=ON
#     AddressSanitizer + UndefinedBehaviorSanitizer. Catches heap/stack
#     overflow, use-after-free, leaks, and common UB (null derefs, signed
#     overflow, misaligned loads, ...). Does NOT catch uninitialized reads.
#
# HVEN_ENABLE_MSAN=ON (clang only)
#     MemorySanitizer. Catches reads of uninitialized memory. Much higher
#     false-positive rate because any write by a non-instrumented library
#     (MKL, libiomp5, libstdc++ on Fedora) "poisons" its outputs. Use with
#     MSAN_OPTIONS=exitcode=0:halt_on_error=0 and grep hven source paths
#     out of the noise. The MSan runtime is linked statically — no
#     LD_PRELOAD needed, just run the sanitized binary directly.
#
# You cannot enable both at the same time (ASan and MSan are mutually
# exclusive in the clang runtime).
################################################################################
set(HVEN_ENABLE_SANITIZERS OFF CACHE BOOL
    "Enable AddressSanitizer + UndefinedBehaviorSanitizer on hven targets")
set(HVEN_ENABLE_MSAN OFF CACHE BOOL
    "Enable MemorySanitizer on hven targets (clang only; mutually exclusive with HVEN_ENABLE_SANITIZERS)")
set(SANITIZER_COMPILE_FLAGS "")
if(HVEN_ENABLE_SANITIZERS AND HVEN_ENABLE_MSAN)
    message(FATAL_ERROR
        "HVEN_ENABLE_SANITIZERS and HVEN_ENABLE_MSAN are mutually exclusive. Pick one.")
endif()
if(HVEN_ENABLE_SANITIZERS)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
        list(APPEND SANITIZER_COMPILE_FLAGS
             "-fsanitize=address,undefined"
             "-fno-omit-frame-pointer"
             # Default to recoverable UBSan so the process continues past the
             # first diagnostic; use UBSAN_OPTIONS=halt_on_error=1 at runtime
             # to turn this back on.
             "-fsanitize-recover=all"
             "-g")
        # Apply link flags globally so any hven shared library / executable
        # target (tests, bench, bindings) links against libasan/libubsan
        # correctly.
        add_link_options(-fsanitize=address,undefined)
        # On clang, force the dynamic sanitizer runtime so a shared library
        # can be loaded via LD_PRELOAD=$(clang -print-file-name=
        # libclang_rt.asan-x86_64.so). Without this, clang links libclang_rt.asan.a
        # statically, which produces duplicate-symbol errors at dlopen time.
        if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
            list(APPEND SANITIZER_COMPILE_FLAGS "-shared-libsan")
            add_link_options(-shared-libsan)
        endif()
        message(STATUS "Sanitizers ENABLED (AddressSanitizer + UBSan)")
    else()
        message(WARNING "HVEN_ENABLE_SANITIZERS: unsupported compiler, ignoring")
    endif()
endif()
if(HVEN_ENABLE_MSAN)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        list(APPEND SANITIZER_COMPILE_FLAGS
             "-fsanitize=memory"
             "-fsanitize-memory-track-origins=2"
             "-fno-omit-frame-pointer"
             "-fsanitize-recover=all"
             "-g")
        add_link_options(-fsanitize=memory)
        # Note: Fedora compiler-rt only ships static libclang_rt.msan.a, so we
        # cannot LD_PRELOAD an MSan runtime into an un-instrumented process
        # the way we do for ASan. To use MSan you must build a standalone
        # C++ binary that links the MSan runtime statically and exercises
        # the suspect code path directly.
        message(STATUS "MemorySanitizer ENABLED (clang, track-origins=2) — standalone binaries only")
    else()
        message(FATAL_ERROR "HVEN_ENABLE_MSAN requires clang (got ${CMAKE_CXX_COMPILER_ID})")
    endif()
endif()

################################################################################
# Auto-init trivial stack/aggregate variables (debug aid)
#
# HVEN_AUTO_INIT_STACK=ON fills uninitialized trivial stack variables with
# 0xAAAA... (clang/gcc 12+). This makes reads of uninitialized memory produce
# deterministic poison values instead of whatever the compiler happens to
# leave on the stack — handy for reproducing UB that ASan misses.
#
# Cheap to enable (no runtime cost at -O3 for values that get optimized out,
# small cost for values that actually live on the stack). Off by default to
# match production behavior, but safe to ship.
################################################################################
set(HVEN_AUTO_INIT_STACK OFF CACHE BOOL
    "Fill trivial uninitialized stack variables with 0xAA poison pattern (debug aid)")
if(HVEN_AUTO_INIT_STACK)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
        list(APPEND SANITIZER_COMPILE_FLAGS "-ftrivial-auto-var-init=pattern")
        message(STATUS "Trivial auto-var init ENABLED (pattern 0xAA)")
    else()
        message(WARNING "HVEN_AUTO_INIT_STACK: unsupported compiler, ignoring")
    endif()
endif()

# Combine Flags
set(COMPILE_FLAGS ${COMMON_FLAGS})
list(APPEND COMPILE_FLAGS ${SANITIZER_COMPILE_FLAGS})
# Wrap each flag individually in a genex to avoid broken genex fragments.
# Embedding a semicolon-separated list inside a single genex breaks the
# generator expression when CMake stores it as a list property (e.g.,
# COMPILE_OPTIONS), because semicolons inside the genex become list separators.
# The REUSE_FROM PCH mechanism then evaluates these fragments incorrectly.
foreach(_flag IN LISTS RELEASE_FLAGS)
    list(APPEND COMPILE_FLAGS "$<$<OR:$<CONFIG:RELEASE>,$<CONFIG:RELWITHDEBINFO>>:${_flag}>")
endforeach()
foreach(_flag IN LISTS DEBUG_FLAGS)
    list(APPEND COMPILE_FLAGS "$<$<OR:$<CONFIG:DEBUG>,$<CONFIG:RELWITHDEBINFO>>:${_flag}>")
endforeach()

if(COMPILE_TIME_TRACE AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    add_compile_options(-ftime-trace)
    message(STATUS "Compile-time tracing enabled (-ftime-trace)")
endif()

if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang"
   AND NOT CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    # GNU-style Clang frontend only: clang-cl (MSVC frontend variant) does not
    # reliably forward arbitrary raw GNU-style -W flags without an explicit
    # /clang: prefix -- see the _HVEN_WINDOWS_CLANG_NO_FINITE_MATH_ONLY_FLAG
    # precedent above. Not gating on any clang-cl preset for now; revisit
    # with /clang:-Wabsolute-value if Windows warning coverage is wanted
    # later.
    add_compile_options(-Wabsolute-value)
endif()

endmacro()
