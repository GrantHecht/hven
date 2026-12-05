#!/usr/bin/env bash
# Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
# (see LICENSE).
# usage: run_L6.sh <repo> <build dir> <instrument-commit> > ../rehearsal-L6.txt
# L6 rehearsal evidence: run_mutations.py (cases 33, 35). The build dir holds the Release build the case
# mutants compile against (hven_qp_tests). Run under box-lane.
set -u
REPO="$(readlink -f "$1")"; BUILD="$(readlink -f "$2")"; IC="$3"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
P=tests/qp/witness_mutations/run_mutations.py
cd "$REPO"
"$HERE/evidence_header.sh" L6 "$IC" "$P"
[ "$(git rev-parse "$IC:$P")" = "$(git hash-object "$P")" ] || { echo "ABORT: $P differs from commit $IC"; exit 2; }
echo "# build dir: $BUILD (CMAKE_BUILD_TYPE=$(grep '^CMAKE_BUILD_TYPE:' "$BUILD/CMakeCache.txt" | cut -d= -f2), source $(grep '^CMAKE_HOME_DIRECTORY' "$BUILD/CMakeCache.txt" | cut -d= -f2) at $(git rev-parse HEAD))"
echo
python3 "$HERE/rehearse_l6.py" "$REPO" "$BUILD"
