#!/usr/bin/env bash
# Shared assertion script for hven's install-tree ABI export contract, run
# identically on all three CI jobs (linux/macos/windows -- via bash on
# every job, see .github/workflows/ci.yml) against that job's own
# installed hvenTargets.cmake.
#
# Verifies the exact contract documented above the platform-macro and
# EIGEN_MAX_ALIGN_BYTES blocks in the root CMakeLists.txt's
# "Platform/backend macros..." and "The alignment Eigen assumes..."
# comments:
#
#   - the platform-conditional macros are present on their platform and
#     absent everywhere else: USE_ACCELERATE_SPARSE on Apple;
#     NOMINMAX / WIN32_LEAN_AND_MEAN / _DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR
#     on Windows; none of the four on Linux.
#   - EIGEN_MAX_ALIGN_BYTES is exported with a value that MATCHES what the
#     SAME build's configure-time probe (cmake/probes/
#     eigen_max_align_bytes.cpp) actually computed for that machine's SIMD
#     flags -- never a hardcoded literal, since the value is toolchain- and
#     ISA-dependent (16 on Apple Silicon NEON, 32 on x86 AVX2, ...).
#   - NO INTERFACE_COMPILE_OPTIONS property is exported at all -- hven's
#     codegen flags (-march/-mtune/-ffast-math/inline-threshold) are
#     deliberately not re-exported (see the "Codegen flags... are NOT
#     re-exported here" comment in the root CMakeLists.txt).
#   - INTERFACE_INCLUDE_DIRECTORIES is set exactly once (guards against a
#     duplicate entry from an errant extra INCLUDES DESTINATION -- see the
#     "No INCLUDES DESTINATION here" comment above install(TARGETS hven...)
#     in the root CMakeLists.txt).
#
# Usage:
#   check_export_contract.sh <path-to-hvenTargets.cmake> <platform> <expected-align-bytes>
#     platform:              apple | windows | linux
#     expected-align-bytes:  the value THIS SAME BUILD's configure log
#                             reported ("... resolved to N ..." -- see
#                             scripts/check_install_smoke.sh's configure
#                             log capture). Never a literal picked ahead of
#                             time.

set -euo pipefail

fail() {
    echo "FAIL: $*" >&2
    exit 1
}

if [ "$#" -ne 3 ]; then
    fail "usage: $0 <hvenTargets.cmake path> <apple|windows|linux> <expected-align-bytes>"
fi

TARGETS_FILE="$1"
PLATFORM="$2"
EXPECTED_ALIGN="$3"

[ -f "${TARGETS_FILE}" ] || fail "no such file: ${TARGETS_FILE}"
TARGETS_DIR="$(cd "$(dirname "${TARGETS_FILE}")" && pwd)"

case "${PLATFORM}" in
    apple | windows | linux) ;;
    *) fail "unknown platform '${PLATFORM}' (expected apple|windows|linux)" ;;
esac

[[ "${EXPECTED_ALIGN}" =~ ^[0-9]+$ ]] \
    || fail "expected-align-bytes must be numeric, got '${EXPECTED_ALIGN}'"

echo "== checking export contract: ${TARGETS_FILE} (platform=${PLATFORM})"

DEFS_LINE="$(grep -m1 'INTERFACE_COMPILE_DEFINITIONS' "${TARGETS_FILE}" || true)"
[ -n "${DEFS_LINE}" ] \
    || fail "no INTERFACE_COMPILE_DEFINITIONS property found in ${TARGETS_FILE}"

has_macro() {
    # Word-bounded match inside the definitions line: each entry is
    # delimited by semicolons/quotes (already non-word characters), so -w
    # guards against a hypothetical accidental substring match.
    grep -Fqw "$1" <<<"${DEFS_LINE}"
}

case "${PLATFORM}" in
    apple)
        has_macro "USE_ACCELERATE_SPARSE" \
            || fail "USE_ACCELERATE_SPARSE missing from exported INTERFACE_COMPILE_DEFINITIONS on Apple: ${DEFS_LINE}"
        for m in NOMINMAX WIN32_LEAN_AND_MEAN _DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR; do
            has_macro "$m" \
                && fail "Windows-only macro $m leaked into the Apple export: ${DEFS_LINE}"
        done
        ;;
    windows)
        for m in NOMINMAX WIN32_LEAN_AND_MEAN _DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR; do
            has_macro "$m" \
                || fail "$m missing from exported INTERFACE_COMPILE_DEFINITIONS on Windows: ${DEFS_LINE}"
        done
        has_macro "USE_ACCELERATE_SPARSE" \
            && fail "Apple-only macro USE_ACCELERATE_SPARSE leaked into the Windows export: ${DEFS_LINE}"
        ;;
    linux)
        for m in USE_ACCELERATE_SPARSE NOMINMAX WIN32_LEAN_AND_MEAN _DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR; do
            has_macro "$m" \
                && fail "platform macro $m leaked into the Linux export (expected none): ${DEFS_LINE}"
        done
        ;;
esac
echo "-- platform macro set OK for ${PLATFORM}"

ALIGN_VALUE="$(grep -oE 'EIGEN_MAX_ALIGN_BYTES=[0-9]+' <<<"${DEFS_LINE}" | head -n1 | cut -d= -f2 || true)"
[ -n "${ALIGN_VALUE}" ] \
    || fail "EIGEN_MAX_ALIGN_BYTES not found (or non-numeric) in exported definitions: ${DEFS_LINE}"
[[ "${ALIGN_VALUE}" =~ ^[0-9]+$ ]] \
    || fail "EIGEN_MAX_ALIGN_BYTES value '${ALIGN_VALUE}' is not numeric"
[ "${ALIGN_VALUE}" = "${EXPECTED_ALIGN}" ] \
    || fail "exported EIGEN_MAX_ALIGN_BYTES=${ALIGN_VALUE} does not match this build's computed value ${EXPECTED_ALIGN}"
echo "-- EIGEN_MAX_ALIGN_BYTES OK: exported=${ALIGN_VALUE} computed=${EXPECTED_ALIGN}"

# INTERFACE_COMPILE_OPTIONS: checked absent across every generated export
# file in the package directory, not just the primary hvenTargets.cmake --
# hvenConfig.cmake include()s hvenTargets.cmake plus its per-config
# companions (hvenTargets-<config>.cmake) together, so all of them are
# equally part of what a consumer actually sees.
if grep -l 'INTERFACE_COMPILE_OPTIONS' "${TARGETS_DIR}"/hvenTargets*.cmake >/dev/null 2>&1; then
    fail "INTERFACE_COMPILE_OPTIONS found under ${TARGETS_DIR} (expected absent -- codegen flags are not re-exported)"
fi
echo "-- INTERFACE_COMPILE_OPTIONS OK: absent"

INCLUDE_DIRS_COUNT="$(grep -c 'INTERFACE_INCLUDE_DIRECTORIES' "${TARGETS_FILE}" || true)"
[ "${INCLUDE_DIRS_COUNT}" -eq 1 ] \
    || fail "INTERFACE_INCLUDE_DIRECTORIES appears ${INCLUDE_DIRS_COUNT} times in ${TARGETS_FILE} (expected exactly once)"
echo "-- INTERFACE_INCLUDE_DIRECTORIES OK: appears exactly once"

# No public header includes a `detail/` header.
#
# "Public header" = any installed header under <prefix>/include/hven that is not
# itself inside a `detail/` directory. Its #include lines are scanned for any path
# with a `detail/` component; one such line anywhere is a failure. There is no
# allow-list. (Only #include lines match: a string literal or comment that merely
# mentions a detail path is not an include.)
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PREFIX_DIR="$(cd "${TARGETS_DIR}/../../.." && pwd)"
INCLUDE_ROOT="${PREFIX_DIR}/include/hven"
[ -d "${INCLUDE_ROOT}" ] || fail "no installed headers at ${INCLUDE_ROOT} (derived from ${TARGETS_FILE})"

FOUND_PAIRS="$(
    cd "${INCLUDE_ROOT}" &&
        find . -name '*.h' -not -path '*/detail/*' | sed 's|^\./||' | LC_ALL=C sort |
        while IFS= read -r header; do
            { grep -E '^[[:space:]]*#[[:space:]]*include[[:space:]]*[<"][^>"]*detail/' "${header}" || true; } |
                sed -E 's/^[[:space:]]*#[[:space:]]*include[[:space:]]*[<"]([^>"]*)[>"].*/\1/' |
                while IFS= read -r included; do
                    echo "${header}|${included}"
                done
        done | LC_ALL=C sort
)"
[ -z "${FOUND_PAIRS}" ] \
    || fail "public header(s) include a detail/ header (header|included):
${FOUND_PAIRS}"
echo "-- no public header includes a detail/ header"

# The shape of the installed include root (RS-5, CLAUDE.md section 2).
#
#   - Nothing sits directly under include/hven except the umbrella hven.h and directories: a
#     header at the root is a public header with no component, which the layer order has no place
#     for.
#   - Every directory directly under include/hven, and every directory directly under
#     include/hven/detail, is a known component. A new component is added to the two lists below
#     in the same commit that creates it (and to tests/core/test_layering.cpp's classify()), so
#     the set of places a header can live is a decision, never a side effect.
KNOWN_PUBLIC_DIRS="core detail experimental ipm linear model qp solver sqp trace warmstart"
KNOWN_DETAIL_DIRS="barrier core ipm kkt linear model qp solver sqp util warmstart"

ROOT_STRAYS="$(
    cd "${INCLUDE_ROOT}" &&
        find . -mindepth 1 -maxdepth 1 -not -type d | sed 's|^\./||' | LC_ALL=C sort |
        grep -vx 'hven.h' || true
)"
[ -z "${ROOT_STRAYS}" ] \
    || fail "file(s) at the include/hven root other than hven.h:
${ROOT_STRAYS}"
echo "-- include/hven holds only hven.h and component directories"

unknown_dirs() { # <directory> <known component names...>
    local dir="$1" d known k
    shift
    known=" $* "
    for d in $(cd "${dir}" && find . -mindepth 1 -maxdepth 1 -type d | sed 's|^\./||' | LC_ALL=C sort); do
        k="${known}"
        case "${k}" in *" ${d} "*) ;; *) echo "${d}" ;; esac
    done
}
UNKNOWN_PUBLIC="$(unknown_dirs "${INCLUDE_ROOT}" ${KNOWN_PUBLIC_DIRS})"
[ -z "${UNKNOWN_PUBLIC}" ] \
    || fail "unknown directory under include/hven (not a known component: ${KNOWN_PUBLIC_DIRS}):
${UNKNOWN_PUBLIC}"
UNKNOWN_DETAIL="$(unknown_dirs "${INCLUDE_ROOT}/detail" ${KNOWN_DETAIL_DIRS})"
[ -z "${UNKNOWN_DETAIL}" ] \
    || fail "unknown directory under include/hven/detail (not a known component: ${KNOWN_DETAIL_DIRS}):
${UNKNOWN_DETAIL}"
DETAIL_STRAYS="$(cd "${INCLUDE_ROOT}/detail" && find . -mindepth 1 -maxdepth 1 -not -type d | sed 's|^\./||' | LC_ALL=C sort)"
[ -z "${DETAIL_STRAYS}" ] \
    || fail "file(s) directly under include/hven/detail (headers live in a component directory):
${DETAIL_STRAYS}"
echo "-- every include/hven and include/hven/detail directory is a known component"

# The umbrella <hven/hven.h> includes every public header outside experimental/ (added with the
# API-surface round): a public header it does not name is a header no "#include <hven/hven.h>"
# consumer
# can see. experimental/ is the explicit opt-in to unstable keys, so the umbrella names none of it.
[ -f "${INCLUDE_ROOT}/hven.h" ] || fail "no umbrella header at ${INCLUDE_ROOT}/hven.h"
MISSING_FROM_UMBRELLA="$(
    cd "${INCLUDE_ROOT}" &&
        find . -name '*.h' -not -path '*/detail/*' -not -path './experimental/*' -not -path './hven.h' |
        sed 's|^\./||' |
        LC_ALL=C sort | while IFS= read -r header; do
            grep -qE "^#include <hven/${header}>\$" hven.h || echo "${header}"
        done
)"
[ -z "${MISSING_FROM_UMBRELLA}" ] \
    || fail "public header(s) the umbrella hven.h does not include:
${MISSING_FROM_UMBRELLA}"
echo "-- the umbrella hven.h includes every public header outside experimental/"

UMBRELLA_EXPERIMENTAL="$(grep -nE '^#include <hven/experimental/' "${INCLUDE_ROOT}/hven.h" || true)"
[ -z "${UMBRELLA_EXPERIMENTAL}" ] \
    || fail "the umbrella hven.h includes an experimental/ header (they are the explicit opt-in):
${UMBRELLA_EXPERIMENTAL}"
echo "-- the umbrella hven.h includes no experimental/ header"

# THE TAG-FREE RULE (the experimental-options design, section 2.4): the library defines no
# experimental tag type. No file under src/ or include/hven/ other than the two tag headers
# themselves includes <hven/experimental/options.h> or <hven/experimental/counters.h>; library code
# expands only the *_list.h macro headers with its own row macros.
# Layering.NoLibraryFileIncludesExperimentalTags checks the same source rule without an install.
REPO_ROOT_TAGS="$(cd "${SCRIPT_DIR}/.." && pwd)"
TAG_INCLUDERS="$(
    cd "${REPO_ROOT_TAGS}" &&
        grep -rlE '^[[:space:]]*#[[:space:]]*include[[:space:]]*[<"]hven/experimental/(options|counters)\.h[>"]' \
            src include/hven 2>/dev/null |
        grep -vxE 'include/hven/experimental/(options|counters)\.h' || true
)"
[ -z "${TAG_INCLUDERS}" ] \
    || fail "library file(s) include an experimental tag header (the library must stay tag-free):
${TAG_INCLUDERS}"
echo "-- no library file includes an experimental tag header"

# The second sparse solver (HVEN_WITH_SPRAL). The package says whether it has it; the two archives
# are exported then and only then, their headers never, and the licence folder follows.
CONFIG_FILE="${TARGETS_DIR}/hvenConfig.cmake"
WITH_SPRAL="$(sed -nE 's/^set\(hven_WITH_SPRAL (ON|OFF)\)$/\1/p' "${CONFIG_FILE}")"
[ -n "${WITH_SPRAL}" ] || fail "hven_WITH_SPRAL is not recorded in ${CONFIG_FILE}"
for t in ssids metis_nd; do
    if grep -q "add_library(hven::${t} STATIC IMPORTED)" "${TARGETS_FILE}"; then
        [ "${WITH_SPRAL}" = ON ] || fail "hven::${t} is exported with hven_WITH_SPRAL=OFF"
    else
        [ "${WITH_SPRAL}" = OFF ] || fail "hven::${t} is not exported with hven_WITH_SPRAL=ON"
    fi
done
[ ! -e "${PREFIX_DIR}/include/ssids" ] && [ ! -e "${PREFIX_DIR}/include/metis_nd.h" ] \
    || fail "a header of ssids-cpp or metis-nd is installed under ${PREFIX_DIR}/include"
for n in metis-nd-apache2.txt ssids-cpp-bsd3.txt; do
    if [ -f "${PREFIX_DIR}/share/hven/notices/${n}" ]; then
        [ "${WITH_SPRAL}" = ON ] || fail "notice ${n} is installed with hven_WITH_SPRAL=OFF"
    else
        [ "${WITH_SPRAL}" = OFF ] || fail "notice ${n} is missing with hven_WITH_SPRAL=ON"
    fi
done
echo "-- the second sparse solver's exports match hven_WITH_SPRAL=${WITH_SPRAL}"

echo "== export contract OK for platform=${PLATFORM}, align=${ALIGN_VALUE}"
