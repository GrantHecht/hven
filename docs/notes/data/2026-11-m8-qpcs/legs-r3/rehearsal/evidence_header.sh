#!/usr/bin/env bash
# Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
# (see LICENSE).
# usage: evidence_header.sh <leg> <instrument-commit> <instrument path>...   (paths relative to the repo root)
# Prints the head of a legs-r3/rehearsal-<leg>.txt evidence file (DECLARATION-QPCS-legs-r3 r3-3 stage 2,
# item 2): the instrument paths with their git blob shas at the instrument commit, that commit's SHA, the
# governing declarations, and the provenance stamp (toolchain, hardware, date, commit).
set -eu
LEG="$1"; ICOMMIT="$2"; shift 2
TOP="$(git rev-parse --show-toplevel)"
echo "# rehearsal evidence, leg $LEG -- DECLARATION-QPCS-legs-r3 r3-8 as read under DECLARATION-QPCS-legs-r4 (base f02e11035)"
echo "# instrument commit: $(git -C "$TOP" rev-parse "$ICOMMIT")"
for p in "$@"; do
  echo "# instrument: $p blob $(git -C "$TOP" rev-parse "$ICOMMIT:$p")"
done
echo "# provenance: toolchain=$(python3 --version 2>&1),$(git --version),bash-${BASH_VERSION%%(*}; clang=$(clang++ --version | head -1)"
echo "# provenance: host=$(hostname) cpu=$(grep -m1 'model name' /proc/cpuinfo | sed 's/.*: //') kernel=$(uname -r)"
echo "# provenance: utc=$(date -u +%Y-%m-%dT%H:%M:%SZ) qpcs-m8 HEAD=$(git -C "$TOP" rev-parse HEAD)"
echo "# rows are health checks only (no leg rows); observed rc and token sit beside the matrix's expected value"
echo
