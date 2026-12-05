#!/usr/bin/env bash
# build_r3.sh <B8|X8|RD8>   (DECLARATION-QPCS-legs-r3 r3-2 as read under r4; INTERPRETATIONS-r4 reading 16)
# Builds one arm: a detached worktree of the arm's SHA, hven-bench-qpcs scripts/census_build.sh (Release, clang, no LTO, sequential
# MKL; the lane = hven-bench-qpcs branch qpcs-witness), the SENS-Q grid (legs-r3/grid, tests/ of the RD8 source), then appends the arm's
# BINARIES.txt line via binaries_line_r3.py (which fails closed, writing nothing, on any pin mismatch).  RD8ON needs no build: after
# RD8 it is `build_r3.sh RD8ON`, an alias line of the same binary.  Run under box-lane:  box-lane -- bash build_r3.sh <ARM>
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$here/env_r3.sh"
arm="${1:?arm}"
if [ "$arm" = RD8ON ]; then
  exec python3 "$here/binaries_line_r3.py" --arm RD8ON --alias-of RD8 --out "$BINARIES"
fi
[ -n "${BOX_LANE:-}" ] || { echo "build_r3: refusing to build outside box-lane (BOX_LANE unset)" >&2; exit 2; }
sha="$(arm_sha "$arm")"; d="$ARMS/$arm"
grep -q "^declare $arm " "$BINARIES" 2>/dev/null && { echo "build_r3: BINARIES already has $arm" >&2; exit 2; }
[ ! -e "$d/build" ] || { echo "build_r3: $d is not fresh" >&2; exit 2; }
[ "$(git -C "$BENCH" rev-parse HEAD)" = 903675bc42ed8122862d09c87977f7cb3cb085a3 ] || { echo "build_r3: harness checkout not at 903675bc" >&2; exit 2; }
git -C "$BENCH" status --porcelain --untracked-files=no | grep -q . && { echo "build_r3: harness checkout is dirty" >&2; exit 2; }
mkdir -p "$d"
[ -d "$d/src" ] || git -C "$HVEN" worktree add --detach "$d/src" "$sha" >/dev/null
# the RD8 source supplies tests/ (qp/support/qp_dump.h) for every arm's grid
tsha="$(arm_sha RD8)"
[ -d "$ARMS/RD8/src" ] || { mkdir -p "$ARMS/RD8"; git -C "$HVEN" worktree add --detach "$ARMS/RD8/src" "$tsha" >/dev/null; }
bash "$BENCH/scripts/census_build.sh" "$sha" "$d/src" "$d" "$d/lane" > "$d.build.log" 2>&1 || { tail -30 "$d.build.log" >&2; exit 1; }
rm -rf "$d/grid"
cmake -S "$R3/legs-r3/grid" -B "$d/grid" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_PREFIX_PATH="$d/install" \
      -Uhven_DIR -DHVEN_TESTS_DIR="$ARMS/RD8/src/tests" -DHVEN_GRID_PIN_SHA="$sha" > "$d/grid.configure.log" 2>&1
cmake --build "$d/grid" > "$d/grid.build.log" 2>&1 || { tail -20 "$d/grid.build.log" >&2; exit 1; }
python3 "$here/binaries_line_r3.py" --arm "$arm" --hven-sha "$sha" --prefix "$d/install" --hven-cache "$d/build/CMakeCache.txt" \
  --lane-cache "$d/lane/CMakeCache.txt" --lane-bin "$d/lane/lanes/hven/hven_bench_cell" --lane-src "$(cat "$d/lane/lanes/hven/hven_bench_cell.lane-src")" \
  --grid-bin "$d/grid/hven_qp_dump_grid" --census-script "$BENCH/scripts/census_build.sh" \
  --compiler-line "$(clang++ --version | head -1)" --out "$BINARIES"
echo "BUILD_R3_DONE $arm"
