#!/usr/bin/env bash
# check_patch_compat.sh BASE_TAG BUILD_DIR -- the release-time proof of the patch rule's OBJECT
# half (docs/stability.md): an object compiled against BASE_TAG's installed headers, linked
# against BUILD_DIR's libhven.a, behaves as the newer library documents. Run before every patch
# tag, with BUILD_DIR a Release build of the candidate.
#
#   1. installs BASE_TAG's headers (and its package files) from an export of the tag (`git
#      archive`, submodules from this checkout's own): a Release build of its hven target with
#      BUILD_DIR's compiler and HVEN_FP_MODE, `cmake --install`;
#   2. compiles the TAG's tests/compat/consumer.cpp against them with the pinned consumer flags
#      (-std=c++20 -O2 -DNDEBUG -DEIGEN_MAX_ALIGN_BYTES=32, the installed package's include path
#      and interface definitions, through find_package(hven));
#   3. links that object against BUILD_DIR's libhven.a (the imported target's location is
#      redirected) and runs it: the consumer derives every expectation from the running library
#      (tests/compat/consumer.cpp) and exits non-zero on any mismatch;
#   4. regenerates the ABI manifest of BUILD_DIR (this repository's scripts/abi_manifest.sh) and
#      diffs it against the tag's: the committed tests/compat/manifest/<BASE_TAG>.txt of the tag,
#      or, for a base that has none, the manifest of the base build of step 1 made by the TAG's own
#      abi_manifest.sh (said so in the output). Every header line (compiler, build type, consumer
#      flags: the pinned conditions) and every layout line must be reproduced exactly; every base
#      symbol must still be defined (new symbols are allowed; a layout line the candidate's probe
#      adds is not a failure, a base line it changes or drops is).
#
# Environment: HVEN_PATCH_COMPAT_WORKDIR keeps the work tree (the base build is reused when it is
# of the same commit); HVEN_PATCH_COMPAT_JOBS build parallelism (default 4).
# Exit 0: compatible; 1: not (every failure printed); 2: usage, or a step that could not run.
set -uo pipefail

die() { echo "check_patch_compat: $*" >&2; exit 2; }
[ $# -eq 2 ] || die "usage: check_patch_compat.sh BASE_TAG BUILD_DIR"
BASE=$1
B=$(cd "$2" 2> /dev/null && pwd) || die "no build directory '$2'"
REPO=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
JOBS=${HVEN_PATCH_COMPAT_JOBS:-4}
SHA=$(git -C "$REPO" rev-parse --verify -q "$BASE^{commit}") || die "no commit '$BASE'"
CACHE="$B/CMakeCache.txt"
[ -f "$CACHE" ] || die "$B is not a CMake build directory"
cache() { sed -n "s/^$1:[A-Z]*=//p" "$CACHE" | head -1; }
[ "$(cache CMAKE_BUILD_TYPE)" = Release ] || die "$B is not a Release build"
CXX=$(cache CMAKE_CXX_COMPILER)
FP_MODE=$(cache HVEN_FP_MODE)
[ -f "$B/libhven.a" ] || die "no $B/libhven.a"

if [ -n "${HVEN_PATCH_COMPAT_WORKDIR:-}" ]; then
    W=$HVEN_PATCH_COMPAT_WORKDIR
    mkdir -p "$W" || die "cannot create $W"
    KEEP=1
else
    W=$(mktemp -d)
    KEEP=0
fi
WT="$W/base-src"
cleanup() { [ $KEEP -eq 1 ] || rm -rf "$W"; }
trap cleanup EXIT

# 1. The base: its source exported with `git archive` (no worktree, no repository configuration
# written, no network; docs/notes/ is left out, it is most of the repository's files and the build
# reads none of it), each submodule's recorded commit exported from this checkout's own submodule.
if [ "$(cat "$W/base.sha" 2> /dev/null)" != "$SHA" ]; then
    rm -rf "$W/base-build" "$W/base-install" "$W/base.sha"
fi
rm -rf "$WT"
mkdir -p "$WT"
git -C "$REPO" archive --format=tar "$SHA" -- . ':(exclude)docs/notes' | tar -x -C "$WT" ||
    die "cannot export $BASE"
# A base before the patch tooling cannot be checked: refuse, never fall back.
[ -f "$WT/tests/compat/consumer.cpp" ] ||
    die "$BASE predates the patch tooling: it has no tests/compat/consumer.cpp; refusing"
[ -f "$WT/tests/compat/manifest/$BASE.txt" ] || [ -f "$WT/scripts/abi_manifest.sh" ] ||
    die "$BASE predates the patch tooling: it has neither tests/compat/manifest/$BASE.txt nor scripts/abi_manifest.sh; refusing"
while read -r _ path; do
    sub=$(git -C "$REPO" ls-tree "$SHA" -- "$path" | awk '$2 == "commit" { print $3 }')
    [ -n "$sub" ] || die "$BASE records no commit for the submodule $path"
    mkdir -p "$WT/$path"
    git -C "$REPO/$path" archive --format=tar "$sub" | tar -x -C "$WT/$path" ||
        die "cannot export $path at $sub from this checkout's submodule (fetch it there first)"
done < <(git -C "$REPO" config -f <(git -C "$REPO" show "$SHA:.gitmodules") --get-regexp '^submodule\..*\.path$')
if [ ! -f "$W/base.sha" ]; then
    echo "== building $BASE ($SHA) into $W/base-build"
    cmake -S "$WT" -B "$W/base-build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DHVEN_BUILD_TESTS=OFF \
        -DCMAKE_CXX_COMPILER="$CXX" ${FP_MODE:+-DHVEN_FP_MODE=$FP_MODE} > "$W/base-configure.log" 2>&1 ||
        { tail -20 "$W/base-configure.log" >&2; die "the base does not configure"; }
    cmake --build "$W/base-build" -j "$JOBS" --target hven > "$W/base-build.log" 2>&1 ||
        { tail -20 "$W/base-build.log" >&2; die "the base does not build"; }
    cmake --install "$W/base-build" --prefix "$W/base-install" > "$W/base-install.log" 2>&1 ||
        { tail -20 "$W/base-install.log" >&2; die "the base does not install"; }
    echo "$SHA" > "$W/base.sha"
fi
bad=0

# 2-3. The base's consumer, against the base's installed headers, linked to the candidate library.
C="$W/consumer"
rm -rf "$C"
mkdir -p "$C/src"
cp "$WT/tests/compat/consumer.cpp" "$C/src/consumer.cpp"
cat > "$C/src/CMakeLists.txt" << CMAKE
cmake_minimum_required(VERSION 3.24)
project(hven_patch_compat_consumer LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_FLAGS_RELEASE "-O2 -DNDEBUG")
find_package(hven REQUIRED)
# The headers are the base's; the archive is the candidate's.
set_target_properties(hven::hven PROPERTIES IMPORTED_LOCATION "$B/libhven.a"
    IMPORTED_LOCATION_RELEASE "$B/libhven.a")
add_executable(consumer consumer.cpp)
target_compile_definitions(consumer PRIVATE EIGEN_MAX_ALIGN_BYTES=32)
target_link_libraries(consumer PRIVATE hven::hven)
CMAKE
if ! cmake -S "$C/src" -B "$C/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_COMPILER="$CXX" -DCMAKE_PREFIX_PATH="$W/base-install" > "$C/configure.log" 2>&1; then
    tail -20 "$C/configure.log" >&2
    die "the consumer does not configure against the base install"
fi
if ! cmake --build "$C/build" -j "$JOBS" > "$C/build.log" 2>&1; then
    tail -30 "$C/build.log"
    echo "check_patch_compat: FAIL: the base's consumer does not compile or link against the candidate"
    bad=1
elif ! "$C/build/consumer"; then
    echo "check_patch_compat: FAIL: the base's consumer fails against the candidate library"
    bad=1
fi

# 4. The manifests.
BASE_MANIFEST="$WT/tests/compat/manifest/$BASE.txt"
if [ -f "$BASE_MANIFEST" ]; then
    echo "== base manifest: the committed $BASE_MANIFEST"
else
    echo "== base manifest: generated from the base build by $BASE's scripts/abi_manifest.sh (no committed manifest)"
    bash "$WT/scripts/abi_manifest.sh" "$W/base-build" "$W/base-manifest.txt" || die "cannot generate the base manifest"
    BASE_MANIFEST="$W/base-manifest.txt"
fi
bash "$REPO/scripts/abi_manifest.sh" "$B" "$W/new-manifest.txt" || die "cannot generate the candidate's manifest"
# Every base header and layout line must be reproduced exactly. A missing line is named with the
# candidate's line for the same item (a header line's name; a layout line up to its number).
grep -E '^(header|layout) ' "$BASE_MANIFEST" | LC_ALL=C sort -u > "$W/base.fixed"
grep -E '^(header|layout) ' "$W/new-manifest.txt" | LC_ALL=C sort -u > "$W/new.fixed"
[ -s "$W/base.fixed" ] || die "the base manifest has no header or layout line"
LC_ALL=C comm -23 "$W/base.fixed" "$W/new.fixed" > "$W/lost.fixed"
if [ -s "$W/lost.fixed" ]; then
    echo "check_patch_compat: FAIL: header or layout lines of $BASE the candidate does not reproduce:"
    while IFS= read -r line; do
        case "$line" in
        header\ *) key=$(echo "$line" | cut -d' ' -f1-2) ;; # header <name> <free text>
        *) key=${line% *} ;;                                  # layout <what> <item> <n>
        esac
        now=$(awk -v k="$key " 'index($0, k) == 1' "$W/new.fixed" | head -1)
        echo "    base:      $line"
        echo "    candidate: ${now:-<no such item>}"
    done < "$W/lost.fixed"
    bad=1
fi
grep '^symbol ' "$BASE_MANIFEST" | LC_ALL=C sort > "$W/base.sym"
grep '^symbol ' "$W/new-manifest.txt" | LC_ALL=C sort > "$W/new.sym"
LC_ALL=C comm -23 "$W/base.sym" "$W/new.sym" > "$W/lost.sym"
if [ -s "$W/lost.sym" ]; then
    echo "check_patch_compat: FAIL: symbols of $BASE the candidate no longer defines:"
    head -50 "$W/lost.sym"
    bad=1
fi
added=$(LC_ALL=C comm -13 "$W/base.sym" "$W/new.sym" | wc -l)

if [ $bad -ne 0 ]; then
    echo "check_patch_compat: $BASE -> $B is NOT patch-compatible"
    exit 1
fi
echo "check_patch_compat: $BASE -> $B is patch-compatible ($(wc -l < "$W/base.fixed") header/layout lines reproduced, $(wc -l < "$W/base.sym") symbols kept, $added added)"
exit 0
