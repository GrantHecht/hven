#!/usr/bin/env bash
# Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
# (see LICENSE).
#
# L4 identity check (DECLARATION-QPCS-legs-r3 r3-4.8; unchanged by r4).
#
# usage: l4_identity.sh <repo> <RDA'> [--ref <commit>] [--instruments <INSTRUMENTS.txt>]
#
# Compares the files the L4 replay reads between the C640 L4 input pin (default `7121e69a4`, a
# qpcs-c3 commit) and RDA':
#   src/qp/walk/stationarity_witness.cpp
#   include/hven/detail/qp/walk/stationarity_witness.h
#   include/hven/detail/qp/walk/walk_engine.h
#   include/hven/detail/qp/working_set.h
#   include/hven/detail/qp/qp_problem.h
#   tests/qp/witness_replay/
# (the `git diff --quiet <ref> <RDA'> --` over exactly these pathspecs).
#
# Prints IDENTICAL, or CHANGED followed by the changed paths (`CHANGED <path>` lines).
# rc 0 IDENTICAL; rc 1 CHANGED; rc 2 if either commit does not resolve (token UNRESOLVED) or the
# script's blob sha differs from its INSTRUMENTS.txt line (token R-SELF).
# The exit data-half reading changes stationarity_witness.{h,cpp}, so on RDA' the expected report is
# CHANGED and L4 is re-run (r3-4 L4 row).
#
# The first lines are the R-SELF blob line and a provenance stamp (r3-4.1 R-SELF).
set -u

SELF="$(readlink -f "${BASH_SOURCE[0]}")"
HERE="$(dirname "$SELF")"
PATHS=(
  src/qp/walk/stationarity_witness.cpp
  include/hven/detail/qp/walk/stationarity_witness.h
  include/hven/detail/qp/walk/walk_engine.h
  include/hven/detail/qp/working_set.h
  include/hven/detail/qp/qp_problem.h
  tests/qp/witness_replay/
)
REF=7121e69a4
INSTR=""
POS=()
while [ $# -gt 0 ]; do
  case "$1" in
    --ref) REF="${2:-}"; shift 2 ;;
    --instruments) INSTR="${2:-}"; shift 2 ;;
    *) POS+=("$1"); shift ;;
  esac
done
if [ "${#POS[@]}" -ne 2 ]; then
  sed -n '4,22p' "$SELF"
  exit 2
fi
REPO="${POS[0]}"
RDA="${POS[1]}"

BLOB="$(git hash-object "$SELF")"
TOP="$(git -C "$HERE" rev-parse --show-toplevel 2>/dev/null || true)"
REL="$SELF"
[ -n "$TOP" ] && REL="${SELF#"$TOP"/}"
COMMIT="$(git -C "$HERE" rev-parse HEAD 2>/dev/null || echo unknown)"
echo "R-SELF blob $BLOB $REL"
echo "STAMP toolchain=bash-${BASH_VERSION%%(*}+$(git --version | cut -d' ' -f3) host=$(hostname) utc=$(date -u +%Y-%m-%dT%H:%M:%SZ) qpcs-m8=$COMMIT"

# R-SELF: every INSTRUMENTS.txt line naming this script must carry this blob sha.
IFILE="${INSTR:-$HERE/INSTRUMENTS.txt}"
if [ ! -f "$IFILE" ]; then
  if [ -n "$INSTR" ]; then
    echo "R-SELF INSTRUMENTS file $INSTR does not exist"; echo "RESULT rc=2 R-SELF"; exit 2
  fi
  echo "R-SELF UNPINNED (no INSTRUMENTS.txt next to the script; stage-2 rehearsal use)"
else
  SEEN=0
  while read -r _leg path sha _rest; do
    [ -z "${path:-}" ] && continue
    if [ "$path" = "$REL" ] || [ "${path##*/}" = "$(basename "$SELF")" ]; then
      SEEN=$((SEEN + 1))
      if [ "$sha" != "$BLOB" ]; then
        echo "R-SELF blob $BLOB differs from the INSTRUMENTS.txt line ($sha)"
        echo "RESULT rc=2 R-SELF"; exit 2
      fi
    fi
  done < "$IFILE"
  if [ "$SEEN" -eq 0 ]; then
    echo "R-SELF no INSTRUMENTS.txt line names this instrument"; echo "RESULT rc=2 R-SELF"; exit 2
  fi
  echo "R-SELF PASS ($SEEN INSTRUMENTS.txt line(s))"
fi

for rev in "$REF" "$RDA"; do
  if ! git -C "$REPO" rev-parse --verify --quiet "${rev}^{commit}" >/dev/null; then
    echo "UNRESOLVED revision does not resolve to a commit: $rev"
    echo "RESULT rc=2 UNRESOLVED"
    exit 2
  fi
done
A="$(git -C "$REPO" rev-parse "${REF}^{commit}")"
B="$(git -C "$REPO" rev-parse "${RDA}^{commit}")"
echo "REF $A RDA $B"

if git -C "$REPO" diff --quiet "$A" "$B" -- "${PATHS[@]}"; then
  echo "IDENTICAL"
  echo "RESULT rc=0 IDENTICAL"
  exit 0
fi
echo "CHANGED"
git -C "$REPO" diff --name-only "$A" "$B" -- "${PATHS[@]}" | sed 's/^/CHANGED /'
echo "RESULT rc=1 CHANGED"
exit 1
