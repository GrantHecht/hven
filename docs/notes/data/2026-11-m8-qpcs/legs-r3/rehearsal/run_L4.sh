#!/usr/bin/env bash
# Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
# (see LICENSE).
# usage: run_L4.sh <repo> <identity-commit> <tooling-commit> > ../rehearsal-L4.txt
# L4 rehearsal evidence: l4_identity.sh (cases 31, 35) and compare_l4.py (cases 32, 35). Run under box-lane.
set -u
REPO="$(readlink -f "$1")"; GC="$2"; TC="$3"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REL="docs/notes/data/2026-11-m8-qpcs/legs-r3"
cd "$REPO"
"$HERE/evidence_header.sh" L4 "$GC" "$REL/l4_identity.sh"
echo "# instrument commit of the L4 tooling: $(git rev-parse "$TC")"
for p in tests/qp/witness_replay/compare_l4.py tests/qp/witness_replay/witness_eval_aligned.py tests/qp/witness_replay/witness_replay.cpp; do
  echo "# instrument: $p blob $(git rev-parse "$TC:$p")"
done
echo
for spec in "$GC:$REL/l4_identity.sh" "$TC:tests/qp/witness_replay/compare_l4.py"; do
  c="${spec%%:*}"; p="${spec#*:}"
  [ "$(git rev-parse "$c:$p")" = "$(git hash-object "$p")" ] || { echo "ABORT: $p differs from commit $c"; exit 2; }
done
python3 "$HERE/rehearse_l4.py" "$REPO"
