################################################################################
# The second sparse solver: HVEN_WITH_SPRAL.
#
# Included by the root CMakeLists.txt, only with the switch ON, after the sparse backend is
# resolved. Builds two vendored static libraries from their own CMakeLists.txt, their tests,
# examples and install rules off, and appends them to HVEN_VENDORED_LIBRARIES:
#
#   ssids::ssids       dep/ssids-cpp, a sparse symmetric indefinite factorization (C++), a fork of
#                      SPRAL's SSIDS
#   metis_nd::metis_nd dep/metis-nd, METIS' nested dissection ordering (C), for the order that
#                      solver takes
#
# Both are linked PRIVATE, exported and renamed as lusol is (libhven_ssids.a,
# libhven_metis_nd.a), and no public hven header includes theirs. Both are compiled strict
# floating-point (cmake/hven_strict_fp.cmake). No solve uses them yet.
#
# Inside hven, ssids has no link line of its own: its BLAS, LAPACK and OpenMP runtime are the
# ones on hven's link line, so a program holds one of each. Where hven links no OpenMP runtime
# (sequential or TBB MKL), ssids is built without OpenMP and factorizes with one thread.
#
# This is a file for include(), not a function: enable_language() needs the directory scope.
################################################################################

# metis-nd is C. Enabling C can overwrite CMake's two precompiled-header settings, which are not
# kept per language, with the C compiler's: a GNU C compiler beside clang++ would rename hven's
# precompiled header and change its first line. The C++ compiler's values are put back.
set(_hven_pch_extension "${CMAKE_PCH_EXTENSION}")
set(_hven_pch_prologue "${CMAKE_PCH_PROLOGUE}")
enable_language(C)
set(CMAKE_PCH_EXTENSION "${_hven_pch_extension}")
set(CMAKE_PCH_PROLOGUE "${_hven_pch_prologue}")

# Static even in a parent project that builds shared libraries, as hven itself is.
set(_hven_build_shared_libs "${BUILD_SHARED_LIBS}")
set(BUILD_SHARED_LIBS OFF)

set(METIS_ND_TESTS OFF)
set(METIS_ND_INSTALL OFF)
add_subdirectory(dep/metis-nd)

# The BLAS target is empty and the symbols are stated (MKL and Accelerate have dgemm_), so that
# ssids-cpp neither searches for a BLAS of its own nor puts this machine's MKL paths into the
# exported target. OpenMP is added below, so that the runtime is hven's and no second one.
add_library(hven_ssids_blas INTERFACE)
set(SSIDS_BLAS_LIBRARIES hven_ssids_blas)
set(SSIDS_BLAS_UNDERSCORE ON)
set(SSIDS_BUILD_TESTS OFF)
set(SSIDS_BUILD_EXAMPLES OFF)
set(SSIDS_INSTALL OFF)
set(SSIDS_USE_OPENMP OFF)
set(SSIDS_USE_HWLOC OFF)
add_subdirectory(dep/ssids-cpp)
unset(SSIDS_BLAS_LIBRARIES)

set(BUILD_SHARED_LIBS "${_hven_build_shared_libs}")
unset(_hven_build_shared_libs)

# ssids-cpp's own compile options travel on ssids_internal, which would put them after the strict
# ones: cleared here, and given to ssids itself where they are still wanted.
set_property(TARGET ssids_internal PROPERTY INTERFACE_COMPILE_OPTIONS "")
set_property(TARGET ssids_internal PROPERTY INTERFACE_LINK_LIBRARIES "")
set_property(TARGET ssids PROPERTY LINK_LIBRARIES "$<BUILD_INTERFACE:ssids_internal>")
set_property(TARGET ssids PROPERTY INTERFACE_LINK_LIBRARIES "")
if(MSVC)
    target_compile_options(ssids PRIVATE /EHsc)
endif()

# hven's SIMD target, in the configurations where hven's own sources get it: ssids' AVX kernels
# are compiled only if the target has AVX.
foreach(_hven_flag IN LISTS SIMD_FLAGS)
    target_compile_options(ssids PRIVATE
        "$<$<OR:$<CONFIG:RELEASE>,$<CONFIG:RELWITHDEBINFO>>:${_hven_flag}>")
endforeach()
target_compile_options(ssids PRIVATE ${SANITIZER_COMPILE_FLAGS})

# OpenMP, on the terms of the MKL threading layer.
set(HVEN_SSIDS_OPENMP ON)
if(APPLE)
    # Accelerate brings no OpenMP runtime, so this is the only one of the build.
    find_package(OpenMP REQUIRED COMPONENTS CXX)
    target_compile_options(ssids PRIVATE "SHELL:${OpenMP_CXX_FLAGS}")
    target_include_directories(ssids PRIVATE ${OpenMP_CXX_INCLUDE_DIRS})
    list(APPEND LINK_LIBS ${OpenMP_CXX_LIBRARIES})
elseif(MKL_USE_SEQUENTIAL OR (WIN32 AND MKL_USE_TBB))
    set(HVEN_SSIDS_OPENMP OFF)
    if(NOT MSVC)
        target_compile_options(ssids PRIVATE -Wno-unknown-pragmas -Wno-unused-variable)
    endif()
elseif(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    target_compile_options(ssids PRIVATE /clang:-fopenmp=libiomp5)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(ssids PRIVATE -fopenmp=libiomp5)
else()
    # GCC's OpenMP calls are served by libiomp5, which MKL_LIBRARIES holds; -fopenmp at the link
    # would add libgomp, and is not given.
    target_compile_options(ssids PRIVATE -fopenmp)
endif()
message(STATUS "HVEN_WITH_SPRAL: ssids-cpp with OpenMP ${HVEN_SSIDS_OPENMP}")

# Last: the strict options must end each list.
hven_strict_fp_target(metis_nd)
hven_strict_fp_target(ssids)

# Link-only targets, as lusol is: their headers are not installed.
set_property(TARGET metis_nd PROPERTY INTERFACE_INCLUDE_DIRECTORIES
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/dep/metis-nd/include>")
set_property(TARGET ssids PROPERTY INTERFACE_INCLUDE_DIRECTORIES
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/dep/ssids-cpp/include>")
set_target_properties(metis_nd PROPERTIES OUTPUT_NAME hven_metis_nd)
set_target_properties(ssids PROPERTIES OUTPUT_NAME hven_ssids)

list(APPEND HVEN_VENDORED_LIBRARIES ssids::ssids metis_nd::metis_nd)
