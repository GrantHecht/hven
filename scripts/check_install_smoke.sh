#!/usr/bin/env bash
# End-to-end check of hven's install/export rules (root CMakeLists.txt's
# install(TARGETS hven EXPORT hvenTargets ...) block and
# cmake/hvenConfig.cmake.in): configures hven standalone into a scratch build
# directory, builds it, installs it into a scratch prefix, then configures,
# builds, and runs tests/install_smoke/ against that installed prefix via
# find_package(hven) -- proving a bare `find_package(hven)` +
# `target_link_libraries(app hven::hven)` actually links and runs, not just
# configures.
#
# Wired into .github/workflows/ci.yml on all three platforms -- see the "Run
# install smoke" step in each job. That step also inspects the artifacts
# this script leaves behind (the installed hvenTargets.cmake, the hven
# configure log) via scripts/check_export_contract.sh, which is why the two
# CI-only knobs below exist: a plain local run needs neither.
#
# Requires: a system C++ toolchain (NOT a conda-toolchain compiler -- conda's
# libstdc++ rpath is not what this project's presets link against), Intel
# MKL on Linux (MKLROOT/ONEAPI_ROOT, or the FindMKL.cmake fallback paths)
# or Apple Accelerate on macOS.
#
# NEITHER configure below pins CMAKE_CXX_COMPILER: the library and the smoke
# consumer are both built by whatever `c++` CMake's default search finds, so on
# a machine whose default is GCC this whole check runs under GCC, not under the
# clang the project's presets select. For the CONSUMER that is deliberate, and
# it is what the standalone-include TUs are for: someone who
# consumes an installed hven package compiles with their own toolchain, so the
# installed headers should be read by the system default front end rather than
# by a pinned one. A caller that needs a specific compiler passes
# -DCMAKE_CXX_COMPILER=... as an argument to this script (see EXTRA_CMAKE_ARGS
# below, which reaches both configures); whether to pin one here instead is
# registered as an open question, not settled by this comment.
#
# WHAT THAT UNPINNED FRONT END NOW TURNS ON. It is no
# longer only a hygiene question. With HVEN_LINK_TIME_OPT=ON the members of the
# installed libhven.a are LLVM bitcode, and a clang consumer that does not
# enable LTO for itself cannot link them through ld.bfd, while both GCC arms
# pass. This script's default front end here and in CI is GCC, so a green run
# of it says nothing about that path: the clang arms have to be asked for, by
# passing -DCMAKE_CXX_COMPILER=... as an argument to this script -- the
# passthrough described just above, which already exists and was NOT added or
# changed for this. The constraint, the four measured arms and the registered
# remedy are in docs/build.md's "LTO installs" section.
#
# THE CLANG ARM IS A REQUIRED SECOND ARM. One run
# of this script proves ONE front end, and the default one is GCC here and in
# CI; the paragraph above is why that is no longer only a hygiene question. So
# the gate is two runs, not one, and CI runs both on every push (the default arm
# in a job of its own, the clang arm in the main Linux job, on its build tree):
#
#   ./scripts/check_install_smoke.sh                                 # the default arm
#   ./scripts/check_install_smoke.sh -DCMAKE_CXX_COMPILER=clang++    # the clang arm
#
# Nothing about this script's DEFAULT behaviour changed for that: the second arm
# is the passthrough described above, invoked by the caller. Give the two arms
# separate HVEN_INSTALL_SMOKE_WORKDIR values if both trees are to be inspected
# afterwards -- they would otherwise configure over each other.
#
# Optional environment:
#   HVEN_INSTALL_SMOKE_WORKDIR  Use this directory instead of a fresh
#                                mktemp one, and do NOT delete it on exit.
#                                Lets a caller (CI) inspect the installed
#                                hvenTargets.cmake and the configure log
#                                after this script returns. Local runs
#                                leave this unset and get the original
#                                scratch-dir-with-cleanup behavior.
#   HVEN_INSTALL_SMOKE_JOBS      Build parallelism (default 6).
#   HVEN_INSTALL_SMOKE_BUILD_DIR Install this already built Release tree of
#                                hven instead of configuring and building the
#                                library again; only the consumer is then
#                                configured and built (the arguments below
#                                reach it alone, and no hven configure log is
#                                written). CI's Linux job uses it for the clang
#                                arm, on the tree it has just built and tested.
#
# Optional arguments:
#   Any arguments given are forwarded as extra -D cache-variable overrides
#   to BOTH cmake configure invocations below (hven itself and the smoke
#   consumer). Local runs pass none and get the previous behavior exactly.
#   CI's Windows job passes the same CMAKE_C(XX)_COMPILER/_AR/_RANLIB/
#   CMAKE_LINKER overrides windows-clang-release uses in CMakePresets.json
#   -- without them, plain `cmake -S ... -B ...` on that runner would pick
#   up whatever default MSVC toolchain a bash shell resolves instead of
#   clang-cl, and the consumer's link would not match how hven itself, or
#   MKL's import libraries, were built.

set -euo pipefail

HVEN_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
EXTRA_CMAKE_ARGS=("$@")
# Below, EXTRA_CMAKE_ARGS is expanded as
# "${EXTRA_CMAKE_ARGS[@]+"${EXTRA_CMAKE_ARGS[@]}"}", not the plain
# "${EXTRA_CMAKE_ARGS[@]}" the local-run case would suggest: under `set
# -u` (above), bash < 4.4 -- which is exactly what macOS ships as
# /bin/bash (3.2, frozen at the last GPLv2 release) -- treats
# "${EXTRA_CMAKE_ARGS[@]}" on an EMPTY array as an unbound-variable error,
# not as zero words. Confirmed live: a CI run's macOS job
# failed configuring hven itself (no extra args on that call site) with
# exactly "line 75: EXTRA_CMAKE_ARGS[@]: unbound variable" before this
# fix. The `+` form only expands the alternate value (the array itself)
# when the parameter is SET, which an empty array satisfies, so it is
# old-bash-safe for zero args (the macOS/Linux local-run and CI case) and
# behaves identically to a plain expansion whenever args are actually
# present (the Windows CI case).

if [ -n "${HVEN_INSTALL_SMOKE_WORKDIR:-}" ]; then
    WORK_DIR="${HVEN_INSTALL_SMOKE_WORKDIR}"
    mkdir -p "${WORK_DIR}"
    HVEN_INSTALL_SMOKE_OWN_WORKDIR=0
else
    WORK_DIR="$(mktemp -d /tmp/hven-install-smoke.XXXXXX)"
    HVEN_INSTALL_SMOKE_OWN_WORKDIR=1
fi
BUILD_DIR="${HVEN_INSTALL_SMOKE_BUILD_DIR:-${WORK_DIR}/hven-build}"
INSTALL_PREFIX="${WORK_DIR}/hven-install"
SMOKE_BUILD_DIR="${WORK_DIR}/smoke-build"
CONFIGURE_LOG="${WORK_DIR}/hven-configure.log"

cleanup() {
    if [ "${HVEN_INSTALL_SMOKE_OWN_WORKDIR}" = "1" ]; then
        rm -rf "${WORK_DIR}"
    fi
}
trap cleanup EXIT

echo "== hven install smoke: workdir ${WORK_DIR}"

if [ -n "${HVEN_INSTALL_SMOKE_BUILD_DIR:-}" ]; then
    if ! grep -qx 'CMAKE_BUILD_TYPE:[A-Z]*=Release' "${BUILD_DIR}/CMakeCache.txt"; then
        echo "FAIL: ${BUILD_DIR} is not a configured Release build of hven" >&2
        exit 1
    fi
    echo "== installing from the existing build tree ${BUILD_DIR}"
else
    echo "== configuring hven (Release) into ${BUILD_DIR}"
    # Teed (not redirected) so the "resolved to N" line from the
    # EIGEN_MAX_ALIGN_BYTES probe (root CMakeLists.txt) is both visible in this
    # script's own output and preserved as a file a caller can grep afterward.
    # pipefail (set above) still fails this step if cmake itself fails.
    cmake -S "${HVEN_ROOT}" -B "${BUILD_DIR}" -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        -DHVEN_BUILD_TESTS=OFF \
        "${EXTRA_CMAKE_ARGS[@]+"${EXTRA_CMAKE_ARGS[@]}"}" | tee "${CONFIGURE_LOG}"

    echo "== building hven"
    cmake --build "${BUILD_DIR}" --parallel "${HVEN_INSTALL_SMOKE_JOBS:-6}"
fi

echo "== installing hven into ${INSTALL_PREFIX}"
cmake --install "${BUILD_DIR}" --prefix "${INSTALL_PREFIX}"
# The experimental opt-in headers ship with the package (the umbrella does not include them).
for h in experimental/option_list.h experimental/options.h solver/experimental_options.h \
    experimental/counter_list.h experimental/counters.h core/experimental_counters.h; do
    [ -f "${INSTALL_PREFIX}/include/hven/${h}" ] || {
        echo "FAIL: ${h} is not installed under ${INSTALL_PREFIX}/include/hven" >&2
        exit 1
    }
done
echo "-- the experimental headers are installed"
# The vendored sparse LU installs under hven's own archive name, so it cannot collide with a
# separately installed lusol-cpp (liblusol.a) in the same prefix. The archive's file name follows
# the toolchain: libhven_lusol.a with GNU-style tools, hven_lusol.lib with clang-cl/MSVC.
lusol_found=$(find "${INSTALL_PREFIX}" \( -name 'libhven_lusol.a' -o -name 'hven_lusol.lib' \) | wc -l)
lusol_upstream=$(find "${INSTALL_PREFIX}" \( -name 'liblusol.a' -o -name 'lusol.lib' \) | wc -l)
if [ "${lusol_found}" -ne 1 ] || [ "${lusol_upstream}" -ne 0 ]; then
    echo "FAIL: expected exactly one libhven_lusol.a (hven_lusol.lib on Windows) and no liblusol.a" \
        "(lusol.lib) under ${INSTALL_PREFIX}" >&2
    exit 1
fi
echo "-- the vendored LU installs under the hven_lusol archive name"

echo "== configuring the smoke consumer against the installed package"
cmake -S "${HVEN_ROOT}/tests/install_smoke" -B "${SMOKE_BUILD_DIR}" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="${INSTALL_PREFIX}" \
    "${EXTRA_CMAKE_ARGS[@]+"${EXTRA_CMAKE_ARGS[@]}"}"

echo "== building the smoke consumer"
cmake --build "${SMOKE_BUILD_DIR}" --parallel "${HVEN_INSTALL_SMOKE_JOBS:-6}"

echo "== running the smoke consumer"
"${SMOKE_BUILD_DIR}/hven_install_smoke"

echo "== hven install smoke: PASSED"
echo "HVEN_INSTALL_SMOKE_INSTALL_PREFIX=${INSTALL_PREFIX}"
if [ -z "${HVEN_INSTALL_SMOKE_BUILD_DIR:-}" ]; then
    echo "HVEN_INSTALL_SMOKE_CONFIGURE_LOG=${CONFIGURE_LOG}"
fi
