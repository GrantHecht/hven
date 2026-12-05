#!/usr/bin/env bash
# rehearse_build_r3.sh <scratch dir> -- rehearsal of binaries_line_r3.py's fail-closed assertions (INTERPRETATIONS-r4 reading 16), on planted
# CMakeCache.txt files and a copy of the real census_build.sh.  Prints `CASE ... verdict=PASS|FAIL` lines; rc 0 iff all PASS.
set -u
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
S="${1:?scratch}"; rm -rf "$S"; mkdir -p "$S"
CB=/home/ghecht/Projects/hven-bench-qpcs/scripts/census_build.sh
SHA=1111111111111111111111111111111111111111
SHA2=2222222222222222222222222222222222222222
mkcache() { # file prefix sha [extra lines] : hven or lane cache
  local kind="$1" f="$2" prefix="$3" sha="$4"
  if [ "$kind" = hven ]; then
    printf '%s\n' "CMAKE_BUILD_TYPE:STRING=Release" "CMAKE_CXX_COMPILER:FILEPATH=/usr/bin/clang++" "HVEN_BUILD_TESTS:BOOL=OFF" "HVEN_BUILD_BENCH:BOOL=OFF" \
      "HVEN_LINK_TIME_OPT:BOOL=OFF" "HVEN_MKL_THREADING:STRING=sequential" "CMAKE_INSTALL_PREFIX:PATH=$prefix" > "$f"
  else
    printf '%s\n' "CMAKE_BUILD_TYPE:STRING=Release" "CMAKE_CXX_COMPILER:FILEPATH=/usr/bin/clang++" "CMAKE_PREFIX_PATH:STRING=$prefix" \
      "HVEN_I19_ARM_SHA:STRING=$sha" "HVEN_I19_ARM_PREFIX:PATH=$prefix" > "$f"
  fi
}
echo lane > "$S/lane.bin"; echo grid > "$S/grid.bin"
run() { # name out prefix sha hvenextra laneextra [arm]
  local name="$1" out="$2" prefix="$3" sha="$4" hx="$5" lx="$6" arm="${7:-B8}" cb="${8:-$CB}"
  mkcache hven "$S/$name.h" "$3" "$4"; mkcache lane "$S/$name.l" "$3" "$4"
  [ -n "$hx" ] && echo "$hx" >> "$S/$name.h"; [ -n "$lx" ] && echo "$lx" >> "$S/$name.l"
  [ -n "${HPREFIX:-}" ] && sed -i "s#^CMAKE_INSTALL_PREFIX.*#CMAKE_INSTALL_PREFIX:PATH=$HPREFIX#" "$S/$name.h"
  python3 "$here/binaries_line_r3.py" --arm "$arm" --hven-sha "$sha" --prefix "$prefix" --hven-cache "$S/$name.h" --lane-cache "$S/$name.l" \
    --lane-bin "$S/lane.bin" --lane-src 0123456789012345678901234567890123456789 --grid-bin "$S/grid.bin" --census-script "$cb" \
    --compiler-line "clang version 22.1.8 (Fedora 22.1.8-4.fc44)" --out "$out"
}
fail=0
case_() { # name expected-rc observed-rc
  local v=PASS; [ "$2" = "$3" ] || { v=FAIL; fail=1; }
  echo "CASE build_r3 $1 expected=$2 observed=$3 verdict=$v"
}
mkdir -p "$S/p1" "$S/p2"
# positive: B8 line, then X8 with its own prefix and sha (arm-specific path/identity entries excluded, everything else identical)
run a1 "$S/b.txt" "$S/p1" "$SHA" "" "" B8 >/dev/null; case_ "pos-B8-line" 0 $?
run a2 "$S/b.txt" "$S/p2" "$SHA2" "" "" X8 >/dev/null; case_ "pos-X8-line-differs-only-in-excluded-entries" 0 $?
python3 - "$S/b.txt" <<'PY'
import sys; sys.path.insert(0, "/home/ghecht/Projects/hven/.claude/worktrees/qpcs-m8/docs/notes/data/2026-11-m8-qpcs/legs-r3")
import r3core as R
b = R.load_binaries(sys.argv[1]); assert b["B8"]["D"] == b["X8"]["D"] and "CMAKE_INSTALL_PREFIX" not in str(b["B8"]["D"]) and len(b["B8"]["D"]) >= 6, b
print("positive: r3core parses both lines, D entries identical, no path/identity entry recorded")
PY
case_ "pos-r3core-parses-and-D-identical" 0 $?
# planted mismatching prefix: the hven cache's CMAKE_INSTALL_PREFIX is not this arm's prefix
rm -f "$S/m1.txt"; HPREFIX=/elsewhere run m1 "$S/m1.txt" "$S/p1" "$SHA" "" "" B8 >/dev/null; rc=$?
case_ "planted-mismatching-prefix" 2 $rc; [ ! -s "$S/m1.txt" ] && echo "CASE build_r3 planted-mismatching-prefix-no-line-written expected=empty observed=empty verdict=PASS" || { echo "CASE build_r3 planted-mismatching-prefix-no-line-written verdict=FAIL"; fail=1; }
# planted mismatching identity: the lane's HVEN_I19_ARM_SHA is not this arm's sha
rm -f "$S/m2.txt"; run m2 "$S/m2.txt" "$S/p1" "$SHA" "" "" B8 >/dev/null 2>&1   # baseline ok
rm -f "$S/m2.txt"; mkcache hven "$S/m2b.h" "$S/p1" "$SHA"; mkcache lane "$S/m2b.l" "$S/p1" "$SHA2"
python3 "$here/binaries_line_r3.py" --arm B8 --hven-sha "$SHA" --prefix "$S/p1" --hven-cache "$S/m2b.h" --lane-cache "$S/m2b.l" --lane-bin "$S/lane.bin" --lane-src 0123456789012345678901234567890123456789 --grid-bin "$S/grid.bin" --census-script "$CB" --compiler-line "clang version 22.1.8" --out "$S/m2.txt" >/dev/null; case_ "planted-mismatching-arm-sha" 2 $?
# planted extra arm-specific -D: the census_build.sh copy passes one more -D, whose value differs between arms
cp "$CB" "$S/cb-extra.sh"; sed -i 's/-DHVEN_BUILD_TESTS=OFF/-DHVEN_BUILD_TESTS=OFF -DHVEN_ARM_TAG=x/' "$S/cb-extra.sh"
rm -f "$S/e.txt"; HVEN_X=1 run e1 "$S/e.txt" "$S/p1" "$SHA" "HVEN_ARM_TAG:STRING=B8" "" B8 "$S/cb-extra.sh" >/dev/null; case_ "planted-extra-D-name-in-script" 2 $?
# planted extra arm-specific -D value: both arms' caches carry an entry of the declared lists but with a different value
rm -f "$S/f.txt"; run f1 "$S/f.txt" "$S/p1" "$SHA" "" "" B8 >/dev/null
run f2 "$S/f.txt" "$S/p2" "$SHA2" "" "" X8 >/dev/null
rm -f "$S/g.txt"; run g1 "$S/g.txt" "$S/p1" "$SHA" "" "" B8 >/dev/null
mkcache hven "$S/g2.h" "$S/p2" "$SHA2"; sed -i 's/^HVEN_MKL_THREADING.*/HVEN_MKL_THREADING:STRING=intel/' "$S/g2.h"; mkcache lane "$S/g2.l" "$S/p2" "$SHA2"
python3 "$here/binaries_line_r3.py" --arm X8 --hven-sha "$SHA2" --prefix "$S/p2" --hven-cache "$S/g2.h" --lane-cache "$S/g2.l" --lane-bin "$S/lane.bin" --lane-src 0123456789012345678901234567890123456789 --grid-bin "$S/grid.bin" --census-script "$CB" --compiler-line "clang version 22.1.8" --out "$S/g.txt" >/dev/null; case_ "planted-arm-specific-D-value-across-arms" 2 $?
[ "$(grep -c '^declare' "$S/g.txt")" = 1 ] && echo "CASE build_r3 planted-arm-specific-D-no-second-line expected=1-line observed=1-line verdict=PASS" || { echo "CASE build_r3 planted-arm-specific-D-no-second-line verdict=FAIL"; fail=1; }
# Debug build type; non-22.1.8 compiler
rm -f "$S/h.txt"; mkcache hven "$S/h.h" "$S/p1" "$SHA"; sed -i 's/^CMAKE_BUILD_TYPE.*/CMAKE_BUILD_TYPE:STRING=Debug/' "$S/h.h"; mkcache lane "$S/h.l" "$S/p1" "$SHA"
python3 "$here/binaries_line_r3.py" --arm B8 --hven-sha "$SHA" --prefix "$S/p1" --hven-cache "$S/h.h" --lane-cache "$S/h.l" --lane-bin "$S/lane.bin" --lane-src 0123456789012345678901234567890123456789 --grid-bin "$S/grid.bin" --census-script "$CB" --compiler-line "clang version 22.1.8" --out "$S/h.txt" >/dev/null; case_ "planted-Debug-build" 2 $?
rm -f "$S/i.txt"; python3 "$here/binaries_line_r3.py" --arm B8 --hven-sha "$SHA" --prefix "$S/p1" --hven-cache "$S/a1.h" --lane-cache "$S/a1.l" --lane-bin "$S/lane.bin" --lane-src 0123456789012345678901234567890123456789 --grid-bin "$S/grid.bin" --census-script "$CB" --compiler-line "clang version 21.0.0" --out "$S/i.txt" >/dev/null; case_ "planted-wrong-compiler" 2 $?
python3 "$here/binaries_line_r3.py" --arm B8 --hven-sha "$SHA" --prefix "$S/p1" --hven-cache "$S/a1.h" --lane-cache "$S/a1.l" --lane-bin "$S/lane.bin" --lane-src 0123456789012345678901234567890123456789 --grid-bin "$S/grid.bin" --census-script "$CB" --compiler-line "clang version 22.1.8" --out "$S/b.txt" >/dev/null; case_ "duplicate-arm-line" 2 $?
python3 "$here/binaries_line_r3.py" --arm B --hven-sha "$SHA" --out "$S/z.txt" >/dev/null; case_ "stray-arm-name-B" 2 $?
exit $fail
