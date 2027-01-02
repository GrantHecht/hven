#!/usr/bin/env bash
# check_patch_compat.sh BASE_TAG BUILD_DIR -- the release-time proof of the patch rule's OBJECT
# half (docs/stability.md): an object compiled against BASE_TAG's installed headers, linked
# against BUILD_DIR's libhven.a, behaves as the newer library documents. Run before every patch
# tag, with BUILD_DIR a Release build of the candidate.
#
#   1. installs BASE_TAG's headers (and its package files) from an export of the tag (`git
#      archive`, submodules from this checkout's own): a Release build of its hven target with
#      BUILD_DIR's compiler, HVEN_FP_MODE, HVEN_MKL_THREADING and the MKL files BUILD_DIR's cache
#      names (so the base, the consumer and the candidate use one MKL), `cmake --install`;
#   2. compiles the TAG's tests/compat/consumer.cpp against them with the pinned consumer flags
#      (-std=c++20 -O2 -DNDEBUG, the installed package's include path and interface definitions --
#      EIGEN_MAX_ALIGN_BYTES among them: the consumer takes the alignment from the package and
#      never overrides it -- through find_package(hven)), after refusing (exit 1) if the base and
#      candidate builds resolved different EIGEN_MAX_ALIGN_BYTES values;
#   3. links that object against BUILD_DIR's libhven.a (the imported target's location is
#      redirected), and against BUILD_DIR's libhven_lusol.a where the build has one, and runs it:
#      the consumer derives every expectation from the running library (tests/compat/consumer.cpp)
#      and exits non-zero on any mismatch;
#   4. regenerates the ABI manifest of BUILD_DIR (this repository's scripts/abi_manifest.sh) and
#      diffs it against tests/compat/manifest/<BASE_TAG>.txt from the tag or, if absent there,
#      from this checkout. If neither has it, the TAG's own abi_manifest.sh makes it from the
#      base build of step 1. The output names the source. Every header line (compiler, build type,
#      consumer flags: the pinned conditions) and every layout line must be reproduced; every base
#      symbol must still be defined (new symbols are allowed; a layout line the candidate's probe
#      adds is not a failure, a base line it changes or drops is).
#
# Environment: HVEN_PATCH_COMPAT_WORKDIR keeps the work tree (the base build is reused when it is
# of the same commit, compiler and pins); HVEN_PATCH_COMPAT_JOBS build parallelism (default 4).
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
MKL_THREADING=$(cache HVEN_MKL_THREADING)
# The vendored LU library, a static dependency of libhven.a from v0.2.3 on.
LUSOL="$B/dep/lusol-cpp/libhven_lusol.a"
if grep -q '^build dep/lusol-cpp/libhven_lusol\.a:' "$B/build.ninja" 2> /dev/null; then
    [ -f "$LUSOL" ] || die "no $LUSOL (build the hven target first)"
else
    LUSOL=
fi

# The archives of the second sparse solver, where the candidate was built with HVEN_WITH_SPRAL.
SPARSE=
for a in dep/ssids-cpp/libhven_ssids.a dep/metis-nd/libhven_metis_nd.a; do
    if grep -q "^build ${a//./\\.}:" "$B/build.ninja" 2> /dev/null; then
        [ -f "$B/$a" ] || die "no $B/$a (build the hven target first)"
        SPARSE="$SPARSE${SPARSE:+;}$B/$a"
    fi
done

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

# The candidate's MKL, as an initial cache for the base build and the consumer: without it
# FindMKL.cmake takes whatever MKL is "latest" on the machine. Empty on an Accelerate build.
PINS="$W/pins.cmake"
sed -nE 's/^((MKL_[A-Z_]+|_MKL_THREADING_CACHED)):([A-Z]+)=(.*)$/set(\1 "\4" CACHE \3 "")/p' \
    "$CACHE" > "$PINS"
STAMP="$SHA $( { echo "$CXX $FP_MODE $MKL_THREADING"; cat "$PINS"; } | cksum)"

# 1. The base: its source exported with `git archive` (no worktree, no repository configuration
# written, no network; docs/notes/ is left out, it is most of the repository's files and the build
# reads none of it), each submodule's recorded commit exported from this checkout's own submodule.
if [ "$(cat "$W/base.sha" 2> /dev/null)" != "$STAMP" ]; then
    rm -rf "$W/base-build" "$W/base-install" "$W/base.sha"
fi
rm -rf "$WT"
mkdir -p "$WT"
git -C "$REPO" archive --format=tar "$SHA" -- . ':(exclude)docs/notes' | tar -x -C "$WT" ||
    die "cannot export $BASE"
# A base before the patch tooling cannot be checked: refuse, never fall back.
[ -f "$WT/tests/compat/consumer.cpp" ] ||
    die "$BASE predates the patch tooling: it has no tests/compat/consumer.cpp; refusing"
MANIFEST_PATH="tests/compat/manifest/$BASE.txt"
BASE_MANIFEST="$WT/$MANIFEST_PATH"
[ -f "$BASE_MANIFEST" ] || BASE_MANIFEST="$REPO/$MANIFEST_PATH"
[ -f "$BASE_MANIFEST" ] || [ -f "$WT/scripts/abi_manifest.sh" ] ||
    die "no saved manifest for $BASE and the tag has no scripts/abi_manifest.sh; refusing"
while read -r _ path; do
    sub=$(git -C "$REPO" ls-tree "$SHA" -- "$path" | awk '$2 == "commit" { print $3 }')
    [ -n "$sub" ] || die "$BASE records no commit for the submodule $path"
    mkdir -p "$WT/$path"
    git -C "$REPO/$path" archive --format=tar "$sub" | tar -x -C "$WT/$path" ||
        die "cannot export $path at $sub from this checkout's submodule (fetch it there first)"
done < <(git -C "$REPO" config -f <(git -C "$REPO" show "$SHA:.gitmodules") --get-regexp '^submodule\..*\.path$')
if [ ! -f "$W/base.sha" ]; then
    echo "== building $BASE ($SHA) into $W/base-build"
    cmake -C "$PINS" -S "$WT" -B "$W/base-build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DHVEN_BUILD_TESTS=OFF -DCMAKE_CXX_COMPILER="$CXX" ${FP_MODE:+-DHVEN_FP_MODE=$FP_MODE} \
        ${MKL_THREADING:+-DHVEN_MKL_THREADING=$MKL_THREADING} > "$W/base-configure.log" 2>&1 ||
        { tail -20 "$W/base-configure.log" >&2; die "the base does not configure"; }
    cmake --build "$W/base-build" -j "$JOBS" --target hven > "$W/base-build.log" 2>&1 ||
        { tail -20 "$W/base-build.log" >&2; die "the base does not build"; }
    cmake --install "$W/base-build" --prefix "$W/base-install" > "$W/base-install.log" 2>&1 ||
        { tail -20 "$W/base-install.log" >&2; die "the base does not install"; }
    echo "$STAMP" > "$W/base.sha"
fi

# The Eigen alignment each build compiled in: the configure-time probe's value, PUBLIC on the
# hven target, read back from each build's Ninja DEFINES. One source of truth -- the consumer
# below takes the value from the installed package's interface and never overrides it -- so the
# two builds MUST agree before anything is compiled, run or compared: an object compiled at one
# alignment against a library allocating at another is heap corruption (the exact failure the
# patch rule exists to catch), not a condition to compare under.
build_align() { grep -o 'EIGEN_MAX_ALIGN_BYTES=[0-9][0-9]*' "$1/build.ninja" 2> /dev/null | head -1 | cut -d= -f2; }
BASE_ALIGN=$(build_align "$W/base-build")
[ -n "$BASE_ALIGN" ] || die "cannot read EIGEN_MAX_ALIGN_BYTES from the base build's build.ninja"
CAND_ALIGN=$(build_align "$B")
[ -n "$CAND_ALIGN" ] || die "cannot read EIGEN_MAX_ALIGN_BYTES from $B/build.ninja"
if [ "$BASE_ALIGN" != "$CAND_ALIGN" ]; then
    echo "check_patch_compat: FAIL: EIGEN_MAX_ALIGN_BYTES mismatch: the base build resolved $BASE_ALIGN, the candidate build resolved $CAND_ALIGN; refusing to compile, run or compare anything under mismatched alignment"
    echo "check_patch_compat: $BASE -> $B is NOT patch-compatible"
    exit 1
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
# So is the LU library libhven.a needs: redirected where the base's package already exports it,
# added after libhven.a on the link line where it does not.
if("$LUSOL" STREQUAL "")
elseif(TARGET hven::lusol)
    set_target_properties(hven::lusol PROPERTIES IMPORTED_LOCATION "$LUSOL"
        IMPORTED_LOCATION_RELEASE "$LUSOL")
else()
    set_property(TARGET hven::hven APPEND PROPERTY INTERFACE_LINK_LIBRARIES "$LUSOL")
endif()
# The second sparse solver's archives, before the BLAS that the package puts on the line. A base
# that exports them itself gets the candidate's files instead.
set(sparse "$SPARSE")
if(sparse AND TARGET hven::ssids)
    foreach(file IN LISTS sparse)
        get_filename_component(name "\${file}" NAME_WE)
        string(REPLACE "libhven_" "hven::" name "\${name}")
        set_target_properties("\${name}" PROPERTIES IMPORTED_LOCATION "\${file}"
            IMPORTED_LOCATION_RELEASE "\${file}")
    endforeach()
elseif(sparse)
    get_target_property(libs hven::hven INTERFACE_LINK_LIBRARIES)
    set_property(TARGET hven::hven PROPERTY INTERFACE_LINK_LIBRARIES \${sparse} \${libs})
endif()
add_executable(consumer consumer.cpp)
# The Eigen alignment comes from the installed package's interface alone (hven exports its probed
# EIGEN_MAX_ALIGN_BYTES as a PUBLIC definition); a consumer-side define would override what the
# library was built at -- the platform-dependent probed value, not a constant -- and corrupt the
# heap wherever the two differ. Any conflicting redefinition is a hard error, never a silent win
# for one side.
target_compile_options(consumer PRIVATE -Werror=macro-redefined)
target_link_libraries(consumer PRIVATE hven::hven)
CMAKE
if ! cmake -C "$PINS" -S "$C/src" -B "$C/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_COMPILER="$CXX" -DCMAKE_PREFIX_PATH="$W/base-install" > "$C/configure.log" 2>&1; then
    tail -20 "$C/configure.log" >&2
    die "the consumer does not configure against the base install"
fi
if ! cmake --build "$C/build" -j "$JOBS" > "$C/build.log" 2>&1; then
    tail -30 "$C/build.log"
    echo "check_patch_compat: FAIL: the base's consumer does not compile or link against the candidate"
    bad=1
else
    # The consumer counts failures and runs EVERY check to its end (it never stops at the first),
    # so a non-zero exit is judged on its whole output. Exit 1 whose failure lines are exactly the
    # default changes this tree declares (tests/compat/declared_default_changes.txt, scripts/
    # declared_defaults.py) is accepted; any other failure, a missing declared one, a crash or a
    # signal (any other exit status) is not.
    "$C/build/consumer" > "$C/consumer.out" 2>&1
    rc=$?
    cat "$C/consumer.out"
    if [ $rc -ne 0 ]; then
        DECL="$REPO/tests/compat/declared_default_changes.txt"
        [ -f "$DECL" ] || DECL=/dev/null
        if [ $rc -eq 1 ] && out=$(python3 -I "$REPO/scripts/declared_defaults.py" consumer "$DECL" "$C/consumer.out"); then
            echo "$out"
        else
            echo "$out"
            echo "check_patch_compat: FAIL: the base's consumer fails against the candidate library (exit $rc)"
            bad=1
        fi
    fi
fi

# 4. The manifests.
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
# An abi_manifest.sh older than the alignment fix hardcoded "=32" into its consumer_flags header
# line even where the build's probed EIGEN_MAX_ALIGN_BYTES differed, misstating the flags actually
# in effect (the build's DEFINES won the redefinition). The two builds' true values were verified
# equal above, so the base line's alignment token is corrected to the base build's measured value
# before comparing; wherever the base's script already told the truth this is the identity.
grep -E '^(header|layout) ' "$BASE_MANIFEST" |
    sed "s/^\(header consumer_flags .*EIGEN_MAX_ALIGN_BYTES=\)[0-9][0-9]*/\1$BASE_ALIGN/" |
    LC_ALL=C sort -u > "$W/base.fixed"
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
added=$(LC_ALL=C comm -13 "$W/base.sym" "$W/new.sym" | wc -l | tr -d ' ')

if [ $bad -ne 0 ]; then
    echo "check_patch_compat: $BASE -> $B is NOT patch-compatible"
    exit 1
fi
echo "check_patch_compat: $BASE -> $B is patch-compatible ($(wc -l < "$W/base.fixed" | tr -d ' ') header/layout lines reproduced, $(wc -l < "$W/base.sym" | tr -d ' ') symbols kept, $added added)"
exit 0
