################################################################################
# compat/: the patch rule's in-tree proofs (docs/stability.md; docs/testing.md).
#
# hven_compat_seam_tests -- THE OLD-OBJECT SIMULATION: a whole-library seam executable (the
#   HVEN_TESTING convention: the library from hven_testing_library, NOT hven::hven), whose registry
#   probe rows describe a later release. seam/old_consumer.cpp and seam/new_consumer.cpp play
#   objects compiled against an older and the current <hven/experimental/options.h>, linked into
#   one program.
# hven_compat_consumer -- THE RELEASE CONSUMER (consumer.cpp), the file scripts/check_patch_compat.sh
#   compiles from a base tag against the tag's installed headers; here an ordinary executable
#   against its own build, so it compiles and passes at every commit
#   (PatchCompat.ConsumerAgainstThisBuild). No gtest: it must compile against an installed package.
# hven_compat_abi_layout -- the layout half of the ABI manifest (abi_layout.cpp, which
#   scripts/abi_manifest.sh compiles against a build's headers); built here so it compiles at every
#   commit, run by PatchCompat.AbiLayoutProbe. PatchCompat.AbiManifest runs the script itself on a
#   top-level Ninja Release build on Linux (the manifest's pinned conditions).
# hven_compat_finite_math_consumer -- A CONSUMER COMPILED WITH FINITE-MATH-ONLY
#   (finite_math_consumer.cpp): the infinite defaults of the options and of a declared bound, built by
#   such a compiler, have the right bits (FiniteMathConsumer.InfiniteDefaults). It takes what
#   hven::hven exports and its own flags, not COMPILE_FLAGS, in every HVEN_FP_MODE and build type. It
#   is optimized in every build type, because clang drops nothing at -O0.
# hven_compat_replaced_inline_tests -- A PROGRAM WITH WRONG COPIES OF TWO OF HVEN'S INLINE FUNCTIONS
#   (replaced_inline_functions.cpp), which the linker takes for hven's calls too: hven's keys, warm-start
#   check, counter dump and trace are right all the same. It has a process of its own because of those
#   copies. bound_digest_finite_math.cpp is the library's src/model/bound_digest.cpp compiled with
#   finite-math-only.
# PatchSurface.SyntheticRanges / PatchSurface.CommentLexer -- the self-tests of
#   scripts/check_patch_surface.sh and of its comment stripper scripts/strip_cxx_comments.py
#   (bash, git and python3; not registered on Windows).
################################################################################

hven_add_seam_executable(hven_compat_seam_tests WHOLE_LIBRARY
    SOURCES seam/old_consumer.cpp seam/new_consumer.cpp)

add_executable(hven_compat_consumer consumer.cpp)
_hven_check_seam_placement(hven_compat_consumer FALSE consumer.cpp)
_hven_claim_test_sources(hven_compat_consumer consumer.cpp)
set_property(GLOBAL APPEND PROPERTY HVEN_ORDINARY_TEST_TARGETS hven_compat_consumer)
target_link_libraries(hven_compat_consumer PRIVATE hven::hven)
target_compile_options(hven_compat_consumer PRIVATE ${COMPILE_FLAGS})
add_test(NAME PatchCompat.ConsumerAgainstThisBuild COMMAND hven_compat_consumer)
set_tests_properties(PatchCompat.ConsumerAgainstThisBuild PROPERTIES ENVIRONMENT MKL_NUM_THREADS=1)

add_executable(hven_compat_abi_layout abi_layout.cpp)
_hven_check_seam_placement(hven_compat_abi_layout FALSE abi_layout.cpp)
_hven_claim_test_sources(hven_compat_abi_layout abi_layout.cpp)
set_property(GLOBAL APPEND PROPERTY HVEN_ORDINARY_TEST_TARGETS hven_compat_abi_layout)
target_link_libraries(hven_compat_abi_layout PRIVATE hven::hven)
target_compile_options(hven_compat_abi_layout PRIVATE ${COMPILE_FLAGS})
add_test(NAME PatchCompat.AbiLayoutProbe COMMAND hven_compat_abi_layout)

add_executable(hven_compat_finite_math_consumer finite_math_consumer.cpp)
_hven_check_seam_placement(hven_compat_finite_math_consumer FALSE finite_math_consumer.cpp)
_hven_claim_test_sources(hven_compat_finite_math_consumer finite_math_consumer.cpp)
set_property(GLOBAL APPEND PROPERTY HVEN_ORDINARY_TEST_TARGETS hven_compat_finite_math_consumer)
target_link_libraries(hven_compat_finite_math_consumer PRIVATE hven::hven)
if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    # clang-cl appends what follows /clang: to the end of the command line, in the order given.
    # So this level also holds in a build with /Od, and finite-math-only also holds where
    # HVEN_FP_MODE=SAFER_FAST passes /clang:-fno-finite-math-only, which /fp:fast alone
    # does not override.
    set(_finite_math_flags /fp:fast /clang:-ffinite-math-only /clang:-O2)
elseif(MSVC)
    set(_finite_math_flags /fp:fast)
else()
    set(_finite_math_flags -O2 -ffast-math)
endif()
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    # Clang warns at every infinity() and quiet_NaN() of the headers under this flag.
    list(APPEND _finite_math_flags -Wno-nan-infinity-disabled)
endif()
target_compile_options(hven_compat_finite_math_consumer PRIVATE
    ${SANITIZER_COMPILE_FLAGS} ${_finite_math_flags})
add_test(NAME FiniteMathConsumer.InfiniteDefaults COMMAND hven_compat_finite_math_consumer)
set_tests_properties(FiniteMathConsumer.InfiniteDefaults PROPERTIES ENVIRONMENT MKL_NUM_THREADS=1)

hven_add_isolated_test_executable(hven_compat_replaced_inline_tests
    SOURCES test_replaced_inline_functions.cpp replaced_inline_functions.cpp
        bound_digest_finite_math.cpp)
set_source_files_properties(bound_digest_finite_math.cpp PROPERTIES
    COMPILE_OPTIONS "${_finite_math_flags}")

find_package(Python3 COMPONENTS Interpreter QUIET)
find_program(HVEN_BASH bash)
find_package(Git QUIET)
if(NOT WIN32 AND HVEN_BASH AND GIT_FOUND AND Python3_Interpreter_FOUND)
    add_test(NAME PatchSurface.SyntheticRanges
        COMMAND ${HVEN_BASH} "${CMAKE_CURRENT_SOURCE_DIR}/test_patch_surface.sh"
            "${HVEN_REPO_ROOT}/scripts/check_patch_surface.sh")
    add_test(NAME PatchSurface.CommentLexer
        COMMAND ${Python3_EXECUTABLE} -I "${CMAKE_CURRENT_SOURCE_DIR}/test_strip_cxx_comments.py"
            "${HVEN_REPO_ROOT}/scripts/strip_cxx_comments.py")
else()
    message(STATUS "hven tests: PatchSurface.* need bash, git and python3; not registered")
endif()

get_property(_hven_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND HVEN_BASH AND CMAKE_GENERATOR STREQUAL "Ninja"
   AND NOT _hven_multi_config AND CMAKE_BUILD_TYPE STREQUAL "Release"
   AND CMAKE_SOURCE_DIR STREQUAL HVEN_REPO_ROOT)
    add_test(NAME PatchCompat.AbiManifest
        COMMAND ${HVEN_BASH} "${HVEN_REPO_ROOT}/scripts/abi_manifest.sh" "${CMAKE_BINARY_DIR}")
endif()
