#!/usr/bin/env bash
# sensq_r3.sh <B8|X8|RD8|RD8ON> --store ROOT [--fixtures DIR] [--limit N]    (DECLARATION-QPCS-legs-r3 r3-4.3)
# SENS-Q for one arm: every dump of the fixture directory (67) x {refactorize, border}, one grid process per cell (900 s kill), into
# <ROOT>/sensq/<arm>.csv, <arm>.log and <arm>.prov.  The grid is the arm's own (BINARIES grid_sha256, checked); RD8ON passes `--witness 1`,
# the other arms none (grid_witness_mode absent/absent/0/1 comes from the grid itself).  `.prov` carries hven.pin.sha, grid.binary.sha256,
# hven.pin.compiler, host.name, host.cpu, generated.utc, mkl.num_threads, omp.num_threads.  --limit N (health rows only) runs the first N dumps.
#   rc 2: unknown arm / root / missing BINARIES line / grid hash mismatch / not under box-lane (BOX_LANE unset) / <arm>.csv exists / the
#         fixture directory does not hold 67 dumps (unless --limit).   rc 1: any CELL_FAIL, or a row count other than 2 x dumps run.
# Run under box-lane:  box-lane -- bash sensq_r3.sh <ARM> --store ROOT
set -uo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$here/env_r3.sh"
arm="${1:-}"; shift || true
store=""; fix="$ARMS/RD8/src/tests/qp/fixtures/e2-d4"; limit=0
while [ $# -gt 0 ]; do case "$1" in
  --store) store="$2"; shift 2 ;; --fixtures) fix="$2"; shift 2 ;; --limit) limit="$2"; shift 2 ;; *) echo "sensq_r3: unknown argument $1" >&2; exit 2 ;; esac; done
case "$arm" in B8|X8|RD8|RD8ON) ;; *) echo "sensq_r3: arm '$arm' is not B8 X8 RD8 RD8ON" >&2; exit 2 ;; esac
[ -n "${BOX_LANE:-}" ] || { echo "sensq_r3: refusing to run outside box-lane (BOX_LANE unset)" >&2; exit 2; }
[ -n "$store" ] || { echo "sensq_r3: --store is required" >&2; exit 2; }
case "$(basename "$store")" in store|store-l5|health*) ;; *) echo "sensq_r3: store root $store is not store, store-l5 (L5, serial) or health*" >&2; exit 2 ;; esac
[ -f "$BINARIES" ] && line="$(grep "^declare $arm " "$BINARIES")" || { echo "sensq_r3: BINARIES has no line for $arm" >&2; exit 2; }
tok() { echo "$line" | python3 -c 'import shlex,sys; t=shlex.split(sys.stdin.read()); print(dict(x.split("=",1) for x in t[2:] if not x.startswith("D:"))[sys.argv[1]])' "$1"; }
sha="$(tok hven_sha)"; gsha="$(tok grid_sha256)"; comp="$(tok compiler)"; prefix="$(tok prefix)"
grid="$(dirname "$prefix")/grid/hven_qp_dump_grid"; [ "$arm" = RD8ON ] && grid="$ARMS/RD8/grid/hven_qp_dump_grid"
[ -x "$grid" ] && [ "$(sha256sum "$grid" | cut -d' ' -f1)" = "$gsha" ] || { echo "sensq_r3: grid $grid is missing or its sha256 is not BINARIES' $gsha" >&2; exit 2; }
shopt -s nullglob; files=("$fix"/*.txt); dumps=(); for f in "${files[@]}"; do [ "$(basename "$f")" = FORMAT.txt ] || dumps+=("$f"); done
[ "$limit" = 0 ] && [ "${#dumps[@]}" != 67 ] && { echo "sensq_r3: $fix holds ${#dumps[@]} dumps, not 67" >&2; exit 2; }
[ "$limit" != 0 ] && dumps=("${dumps[@]:0:$limit}")
out="$store/sensq"; mkdir -p "$out"
[ ! -e "$out/$arm.csv" ] && [ ! -e "$out/$arm.log" ] && [ ! -e "$out/$arm.prov" ] || { echo "sensq_r3: $out/$arm.* exists (fresh store only)" >&2; exit 2; }
wit=(); [ "$arm" = RD8ON ] && wit=(--witness 1)
: > "$out/$arm.log"
for f in "${dumps[@]}"; do for alg in refactorize border; do
  timeout 900 "$grid" --file "$f" --algebra "$alg" --csv "$out/$arm.csv" "${wit[@]}" >> "$out/$arm.log" 2>&1 || echo "CELL_FAIL $arm $(basename "$f") $alg rc=$?" >> "$out/$arm.log"
done; done
{
  echo "hven.pin.sha: $sha"
  echo "grid.binary.sha256: $gsha"
  echo "hven.pin.compiler: $comp"
  echo "host.name: $(hostname)"
  echo "host.cpu: $(grep -m1 'model name' /proc/cpuinfo | sed 's/.*: //')"
  echo "generated.utc: $(date -u +%Y-%m-%dT%H:%M:%SZ)"
  echo "mkl.num_threads: ${MKL_NUM_THREADS:-unset}"
  echo "omp.num_threads: ${OMP_NUM_THREADS:-unset}"
} > "$out/$arm.prov"
rows=$(( $( [ -f "$out/$arm.csv" ] && wc -l < "$out/$arm.csv" || echo 1 ) - 1 )); fails=$(grep -c CELL_FAIL "$out/$arm.log")
echo "SENSQ_R3 $arm rows=$rows expected=$(( 2 * ${#dumps[@]} )) cell_fail=$fails"
[ "$fails" = 0 ] && [ "$rows" = $(( 2 * ${#dumps[@]} )) ] || exit 1
echo SENSQ_R3_DONE
