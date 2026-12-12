#!/usr/bin/env bash
# Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
# (see LICENSE).
# usage: run_L0.sh <repo> <guard-commit> <passset-commit> > ../rehearsal-L0.txt
# Builds the L0 rehearsal evidence: c2_static_guard.py (cases 30, 35, 36-41) and ctest_passset.py
# (cases 29, 35), plus the guard on the R1 commits 1'-4' and the current head (informational: R1 runs
# it on each commit with --require-src-change). Run under box-lane.
set -u
REPO="$(readlink -f "$1")"; GC="$2"; PC="$3"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
LEG="$(dirname "$HERE")"
REL="docs/notes/data/2026-11-m8-qpcs/legs-r3"
cd "$REPO"
"$HERE/evidence_header.sh" L0 "$GC" "$REL/c2_static_guard.py"
echo "# instrument commit of ctest_passset.py: $(git rev-parse "$PC")"
echo "# instrument: $REL/ctest_passset.py blob $(git rev-parse "$PC:$REL/ctest_passset.py")"
echo
# the working-tree blobs must equal the committed ones, or the evidence would be about something else
for spec in "$GC:$REL/c2_static_guard.py" "$PC:$REL/ctest_passset.py"; do
  c="${spec%%:*}"; p="${spec#*:}"
  [ "$(git rev-parse "$c:$p")" = "$(git hash-object "$p")" ] || { echo "ABORT: $p differs from commit $c"; exit 2; }
done
echo "## c2_static_guard.py (matrix column E): cases 30, 35, 36-41; mutant patches on base f02e11035"
python3 "$HERE/rehearse_guard.py" "$REPO"
echo
echo "## c2_static_guard.py on the R1 commits (informational; R1 passes --require-src-change)"
for c in 3929c36f6 d75a4d7aa cea63964f f16d89393 HEAD; do
  out="$(python3 "$LEG/c2_static_guard.py" "$REPO" f02e11035 "$c" --require-src-change)"
  echo "$c ($(git rev-parse --short=9 "$c")): $(echo "$out" | grep '^CHANGED') -> $(echo "$out" | grep '^RESULT')"
done
echo
echo "## ctest_passset.py (matrix column F): cases 29, 35"
python3 "$HERE/rehearse_passset.py"
