#!/usr/bin/env bash
# abi_manifest.sh BUILD_DIR [OUT] -- the ABI manifest of a Release build of hven: the stable
# surface plus the two fixed experimental containers (docs/stability.md, the patch rule).
#
#   header   the pinned conditions: the compiler (`--version` first line of the build's
#            CMAKE_CXX_COMPILER), the build type (Release, refused otherwise), the consumer flags;
#   layout   sizeof / alignof of every type tests/compat/abi_layout.cpp lists, and the offsetof
#            of every IpmOptions / SqpOptions option (generated from the field tables). The probe
#            is THIS repository's tests/compat/abi_layout.cpp, compiled against BUILD_DIR's own
#            headers, include paths and definitions (read from its build.ninja: a Ninja build is
#            required) with the pinned consumer flags;
#   symbol   `nm -C --defined-only --extern-only libhven.a`: strong symbols only (T D B R; weak
#            inline and template instantiations dropped), names beginning `hven::`, none
#            containing `::detail::` or `hven::experimental::`, sorted and unique.
#
# A patch release reproduces every header and layout line exactly and keeps every symbol line
# (scripts/check_patch_compat.sh). The release's manifest is committed at
# tests/compat/manifest/<tag>.txt. Writes to OUT (default: stdout). Fails closed: any step that
# cannot be completed exits non-zero with no manifest written.
set -euo pipefail

die() { echo "abi_manifest: $*" >&2; exit 1; }
[ $# -ge 1 ] || die "usage: abi_manifest.sh BUILD_DIR [OUT]"
B=$(cd "$1" 2>/dev/null && pwd) || die "no build directory '$1'"
OUT=${2:-}
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
PROBE_SRC="$HERE/tests/compat/abi_layout.cpp"
[ -f "$PROBE_SRC" ] || die "no layout probe at $PROBE_SRC"
CACHE="$B/CMakeCache.txt"
[ -f "$CACHE" ] || die "$B is not a CMake build directory"
cache() { sed -n "s/^$1:[A-Z]*=//p" "$CACHE" | head -1; }
BUILD_TYPE=$(cache CMAKE_BUILD_TYPE)
[ "$BUILD_TYPE" = Release ] || die "$B is a '$BUILD_TYPE' build; the manifest is pinned to Release"
CXX=$(cache CMAKE_CXX_COMPILER)
# A configure that names the compiler without a directory leaves the bare name in the cache.
case $CXX in
*/*) ;;
*) CXX=$(command -v -- "$CXX") || die "the build's compiler '$(cache CMAKE_CXX_COMPILER)' is not on PATH" ;;
esac
[ -x "$CXX" ] || die "the build's compiler '$CXX' is not executable"
LIB="$B/libhven.a"
[ -f "$LIB" ] || die "no $LIB (build the hven target first)"
NINJA="$B/build.ninja"
[ -f "$NINJA" ] || die "$B is not a Ninja build (its hven compile flags are read from build.ninja)"
# The include paths and definitions of one hven library TU, as the build compiled it.
RULE=$(awk '/^build CMakeFiles\/hven\.dir\/src\/solver\/experimental_options\.cpp\.o/{f=1;next} f&&/^build /{exit} f' "$NINJA")
INCLUDES=$(printf '%s\n' "$RULE" | sed -n 's/^  INCLUDES = //p')
DEFINES=$(printf '%s\n' "$RULE" | sed -n 's/^  DEFINES = //p')
[ -n "$INCLUDES" ] || die "cannot read the hven target's INCLUDES from $NINJA"
# The Eigen alignment is the build's own: the configure-time probe's value, PUBLIC on the hven
# target, read back from the TU's DEFINES -- one source of truth, never a literal that can
# disagree with the library (a hardcoded =32 misstated the header line on arm64 macOS, where the
# probe resolves 16 and the DEFINES side won the redefinition). -Werror=macro-redefined on the
# probe compile below turns any future conflicting redefinition into a hard error instead of a
# silent override.
ALIGN=$(printf '%s\n' "$DEFINES" | grep -o 'EIGEN_MAX_ALIGN_BYTES=[0-9][0-9]*' | head -1 | cut -d= -f2 || true)
[ -n "$ALIGN" ] || die "the hven target's DEFINES in $NINJA carry no EIGEN_MAX_ALIGN_BYTES"
CONSUMER_FLAGS="-std=c++20 -O2 -DNDEBUG -DEIGEN_MAX_ALIGN_BYTES=$ALIGN"

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
# shellcheck disable=SC2086 # INCLUDES / DEFINES are flag lists
eval "\"$CXX\" $CONSUMER_FLAGS -Werror=macro-redefined $DEFINES $INCLUDES -o \"$WORK/abi_layout\" \"$PROBE_SRC\"" \
    > "$WORK/compile.log" 2>&1 || { cat "$WORK/compile.log" >&2; die "the layout probe does not compile"; }
"$WORK/abi_layout" > "$WORK/layout.txt" || die "the layout probe failed"
grep -q '^layout sizeof hven::SqpOptions ' "$WORK/layout.txt" || die "the layout probe printed no layout"
nm -C --defined-only --extern-only "$LIB" > "$WORK/nm.txt" 2>/dev/null || die "nm failed on $LIB"
awk '$2 ~ /^[TDBR]$/ { sub(/^[^ ]* [^ ]* /, ""); print }' "$WORK/nm.txt" |
    grep '^hven::' | grep -v '::detail::' | grep -v '^hven::experimental::' |
    LC_ALL=C sort -u | sed 's/^/symbol /' > "$WORK/symbols.txt" || true
[ -s "$WORK/symbols.txt" ] || die "no stable symbol in $LIB"
{
    echo "# hven ABI manifest (scripts/abi_manifest.sh): the stable surface and the fixed experimental"
    echo "# containers. A patch release reproduces every header and layout line and keeps every symbol."
    echo "header compiler $("$CXX" --version | head -1)"
    echo "header build_type $BUILD_TYPE"
    echo "header consumer_flags $CONSUMER_FLAGS"
    cat "$WORK/layout.txt" "$WORK/symbols.txt"
} > "$WORK/manifest.txt"
if [ -n "$OUT" ]; then cp "$WORK/manifest.txt" "$OUT"; else cat "$WORK/manifest.txt"; fi
