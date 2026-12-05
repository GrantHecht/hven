#!/usr/bin/env bash
# C622 rehearsal: qpc_sigma_r4.py must fail closed (nonzero exit, no table) on bad inputs. Throwaway store = symlinks into the
# read-only qpc-store under .scratch/ (nothing is written to the store).
set -uo pipefail
W=/home/ghecht/Projects/hven/.claude/worktrees/qpc; G=$W/docs/notes/data/2026-11-m8-qpc; HB=/home/ghecht/Projects/hven-bench-qpc
PY=$HB/.scratch/venv/bin/python; S=$HB/.scratch/qpc-store; T=$W/.scratch/sigma-rehearsal; NR=$G/gate-QPC/reads/not-reached-NLP46.txt
rm -rf $T; mkdir -p $T/store/NLP-46 $T/lists
link() { for d in "$@"; do ln -s $S/NLP-46/$d $T/store/NLP-46/$d; done; }
link H0 H0@x1 H0@x2 QPC QPC@x1 QPC@x2 tier-assignment.csv       # QPC-C1 absent entirely; QPC complete
run() { $PY $G/legs/qpc_sigma_r4.py $HB $T/store $G/BINARIES.txt $G/cells/FREEZE-NLP46.json "$1" --not-reached "$2" 2>&1; }
fail=0
expect() { # name arm list wantnonzero
  out=$(run "$2" "$3"); rc=$?; shown=$(echo "$out" | grep -c '^SIGMA ')
  if [ "$4" = nonzero ]; then
    if [ $rc -ne 0 ] && [ $shown -eq 0 ]; then echo "REHEARSAL $1: rc=$rc, no table -> FAILS CLOSED (ok)"; else echo "REHEARSAL $1: rc=$rc table_lines=$shown -> DID NOT FAIL CLOSED"; fail=1; fi
  else
    if [ $rc -eq 0 ] && [ $shown -gt 0 ]; then echo "REHEARSAL $1: rc=0, table printed (positive control ok)"; else echo "REHEARSAL $1: rc=$rc table_lines=$shown -> positive control BROKEN"; fail=1; fi
  fi
  echo "$out" | grep -m1 'STOP' | sed 's/^/    /'
}
expect "control-good-store-QPC" QPC $NR zero
sed '1s#.*#NLP-46 cutest/NOSUCHPROB/hven-sqp/default#' $NR > $T/lists/absent.txt
expect "listed-name-not-in-store" QPC $T/lists/absent.txt nonzero
tail -n +2 $NR > $T/lists/incomplete.txt
expect "list-incomplete-(derived NOT-REACHED cell unlisted)" QPC $T/lists/incomplete.txt nonzero
sed '1s#.*#NLP-46 cutest/ACOPP118/hven-sqp/default#' $NR > $T/lists/reached.txt
expect "listed-cell-was-reached" QPC $T/lists/reached.txt nonzero
: > $T/lists/empty.txt
expect "empty-list" QPC $T/lists/empty.txt nonzero
echo "garbage line" > $T/lists/garbage.txt
expect "malformed-list" QPC $T/lists/garbage.txt nonzero
expect "store-missing-an-arm-(QPC-C1)" QPC-C1 $NR nonzero
rm $T/store/NLP-46/QPC@x2
expect "store-missing-an-arm-member-(QPC@x2)" QPC $NR nonzero
rm -rf $T/store/NLP-46/H0@x2
expect "store-missing-a-baseline-member-(H0@x2)" QPC $NR nonzero
[ $fail -eq 0 ] && echo "REHEARSAL ALL FAIL-CLOSED CASES PASS" || { echo "REHEARSAL HAD A FAILURE"; exit 1; }
