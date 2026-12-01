#!/usr/bin/env bash
# rehearse_runners_r3.sh <scratch dir> -- fail-closed rehearsal of run_arm_r3.sh, sensq_r3.sh, postcheck_r3.py and harness_binaries_r3.py on
# planted inputs (no solve is run; no real binary is used).  `CASE ... verdict=PASS|FAIL` lines; rc 0 iff all PASS.
set -u
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
S="$(mkdir -p "${1:?scratch}" && cd "$1" && pwd)"; rm -rf "$S"/*; fail=0
case_() { local v=PASS; [ "$2" = "$3" ] || { v=FAIL; fail=1; }; echo "CASE runners $1 expected=$2 observed=$3 verdict=$v"; }
mkdir -p "$S/inst/lane/lanes/hven" "$S/inst/grid" "$S/inst/install" "$S/fix"
echo lane > "$S/inst/lane/lanes/hven/hven_bench_cell"; chmod +x "$S/inst/lane/lanes/hven/hven_bench_cell"; echo X > "$S/inst/lane/lanes/hven/hven_bench_cell.lane-src"
echo grid > "$S/inst/grid/hven_qp_dump_grid"; chmod +x "$S/inst/grid/hven_qp_dump_grid"
G=$(sha256sum "$S/inst/grid/hven_qp_dump_grid" | cut -d' ' -f1); L=$(sha256sum "$S/inst/lane/lanes/hven/hven_bench_cell" | cut -d' ' -f1)
SHA=1111111111111111111111111111111111111111
mk() { echo "declare $1 hven_sha=$SHA lane_sha256=$L lane_src=0123456789012345678901234567890123456789 prefix=$S/inst/install grid_sha256=$2 census_build_blob=abc CMAKE_BUILD_TYPE=Release compiler='clang version 22.1.8' D:hven.X=1"; }
mk B8 $G > "$S/BIN.txt"; mk RD8 $G >> "$S/BIN.txt"; mk RD8ON $G >> "$S/BIN.txt"
export BINARIES="$S/BIN.txt" SCR="$S/scr"; mkdir -p "$SCR"
# --- harness_binaries_r3.py
python3 "$here/harness_binaries_r3.py" "$S/BIN.txt" "$S/hb.txt" >/dev/null; case_ "harness-binaries-derive" 0 $?
grep -q "^declare RD8ON options=H0 set=qp.stationarity_witness_reading:true " "$S/hb.txt" && grep -q "$SHA $L\$" "$S/hb.txt"; case_ "harness-binaries-RD8ON-set-and-pin-sha-pair" 0 $?
python3 "$here/harness_binaries_r3.py" "$S/BIN.txt" "$S/hb.txt" >/dev/null; case_ "harness-binaries-refuses-overwrite" 2 $?
# --- run_arm_r3.sh
bash "$here/run_arm_r3.sh" B --store "$S/store" >/dev/null 2>&1; case_ "run_arm-unknown-arm-B" 2 $?
bash "$here/run_arm_r3.sh" RDON --store "$S/store" >/dev/null 2>&1; case_ "run_arm-unknown-arm-RDON" 2 $?
bash "$here/run_arm_r3.sh" B8 --store "$S/elsewhere" >/dev/null 2>&1; case_ "run_arm-store-root-not-declared-name" 2 $?
bash "$here/run_arm_r3.sh" B8 >/dev/null 2>&1; case_ "run_arm-no-store" 2 $?
BOX_LANE=0 bash "$here/run_arm_r3.sh" B8 --store "$S/store" >/dev/null 2>&1; case_ "run_arm-inside-box-lane" 2 $?
mkdir -p "$S/store/TRAIN-238/B8/x"; touch "$S/store/TRAIN-238/B8/x/results.csv"
bash "$here/run_arm_r3.sh" B8 --store "$S/store" --corpora TRAIN-238 >/dev/null 2>&1; case_ "run_arm-nonempty-arm-directory" 2 $?
bash "$here/run_arm_r3.sh" X8 --store "$S/s2/store" >/dev/null 2>&1; case_ "run_arm-no-BINARIES-line-for-arm" 2 $?
BINARIES="$S/absent.txt" bash "$here/run_arm_r3.sh" B8 --store "$S/store" >/dev/null 2>&1; case_ "run_arm-BINARIES-missing" 2 $?
# a harness that exits 0 and writes nothing (the C617 class): the declared line parses, the run proceeds, the postcheck refuses (rc 2)
PY=/bin/true BENCH="$S" bash "$here/run_arm_r3.sh" B8 --store "$S/s3/store" --corpora TRAIN-238 > "$S/s3.out" 2>&1; rc=$?; case_ "run_arm-harness-rc0-empty-store-refused" 2 $rc
grep -q 'POSTCHECK TRAIN-238 B8 rows=0' "$S/s3.out" && grep -q '^R-ERR TRAIN-238 B8: no rows' "$S/s3.out"; case_ "run_arm-reaches-postcheck-with-parsed-declare-line" 0 $?
# the one-lane health mode refuses outside box-lane and for the exclusive phase
( unset BOX_LANE; python3 "$here/health_r3.py" --one-lane B8 --store "$S/hs" --binary x --binaries "$S/hb.txt" --hven-sha $SHA --hven-prefix "$S/inst/install" --phase corun >/dev/null 2>&1 ); rc=$?; [ "$rc" != 0 ]; case_ "health-one-lane-refuses-outside-box-lane" 0 $?
( export BOX_LANE=0; python3 "$here/health_r3.py" --one-lane B8 --store "$S/hs" --binary x --binaries "$S/hb.txt" --hven-sha $SHA --hven-prefix "$S/inst/install" --phase exclusive >/dev/null 2>&1 ); rc=$?; [ "$rc" != 0 ]; case_ "health-one-lane-refuses-exclusive-phase" 0 $?
# --- postcheck_r3.py : planted stores
mkr() { mkdir -p "$1"; printf '# run.mode: x\nproblem,outcome\n' > "$1/results.csv"; shift; for o in "$@"; do echo "p,$o" >> "$S/_last"; done; }
mkdir -p "$S/pc/TRAIN-238/B8/a" "$S/pc/CAP-238-1/B8/a" "$S/pc/NLP-46/B8/a"
printf '# h\nproblem,outcome\np1,error\np2,error\n' > "$S/pc/TRAIN-238/B8/a/results.csv"
printf '# h\nproblem,outcome\np1,optimal\np2,error\n' > "$S/pc/CAP-238-1/B8/a/results.csv"
printf '# h\nproblem,outcome\np1,optimal\n' > "$S/pc/NLP-46/B8/a/results.csv"
python3 "$here/postcheck_r3.py" "$S/pc" B8 TRAIN-238 >/dev/null; case_ "postcheck-100pct-error-store-refused" 2 $?
python3 "$here/postcheck_r3.py" "$S/pc" B8 CAP-238-1 >/dev/null; case_ "postcheck-some-error-rows" 1 $?
python3 "$here/postcheck_r3.py" "$S/pc" B8 NLP-46 >/dev/null; case_ "postcheck-clean-store" 0 $?
python3 "$here/postcheck_r3.py" "$S/pc" B8 CAP-238-01 >/dev/null; case_ "postcheck-empty-corpus-refused" 2 $?
# --- sensq_r3.sh
export BOX_LANE=0
bash "$here/sensq_r3.sh" B --store "$S/health" >/dev/null 2>&1; case_ "sensq-unknown-arm" 2 $?
bash "$here/sensq_r3.sh" B8 --store "$S/odd" >/dev/null 2>&1; case_ "sensq-store-root-not-declared-name" 2 $?
( unset BOX_LANE; bash "$here/sensq_r3.sh" B8 --store "$S/health" --fixtures "$S/fix" >/dev/null 2>&1 ); case_ "sensq-outside-box-lane" 2 $?
bash "$here/sensq_r3.sh" B8 --store "$S/health" --fixtures "$S/fix" >/dev/null 2>&1; case_ "sensq-fixture-dir-not-67-dumps" 2 $?
BINARIES="$S/BIN.txt" bash "$here/sensq_r3.sh" X8 --store "$S/health" --fixtures "$S/fix" --limit 1 >/dev/null 2>&1; case_ "sensq-no-BINARIES-line" 2 $?
mk B8 0000000000000000000000000000000000000000000000000000000000000000 > "$S/BIN-badgrid.txt"
BINARIES="$S/BIN-badgrid.txt" bash "$here/sensq_r3.sh" B8 --store "$S/health" --fixtures "$S/fix" --limit 1 >/dev/null 2>&1; case_ "sensq-grid-hash-mismatch" 2 $?
mkdir -p "$S/health/sensq"; touch "$S/health/sensq/B8.csv"
bash "$here/sensq_r3.sh" B8 --store "$S/health" --fixtures "$S/fix" --limit 1 >/dev/null 2>&1; case_ "sensq-existing-arm-csv-refused" 2 $?
# a grid that fails every cell: rc 1 with CELL_FAIL logged (the failing grid writes no row)
rm -rf "$S/health"; printf '#!/bin/sh\nexit 3\n' > "$S/inst/grid/hven_qp_dump_grid"; echo d > "$S/fix/a.txt"
G2=$(sha256sum "$S/inst/grid/hven_qp_dump_grid" | cut -d' ' -f1); mk B8 $G2 > "$S/BIN-fail.txt"
BINARIES="$S/BIN-fail.txt" bash "$here/sensq_r3.sh" B8 --store "$S/health" --fixtures "$S/fix" --limit 1 >/dev/null 2>&1; case_ "sensq-100pct-cell-failure-is-rc1" 1 $?
grep -c CELL_FAIL "$S/health/sensq/B8.log" | grep -q '^2$'; case_ "sensq-cell-fail-lines-logged" 0 $?
grep -q '^hven.pin.sha: '$SHA'$' "$S/health/sensq/B8.prov" && grep -q '^mkl.num_threads:' "$S/health/sensq/B8.prov"; case_ "sensq-prov-fields-written" 0 $?
exit $fail
