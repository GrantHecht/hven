#!/usr/bin/env bash
# Settler ruling C768-3 evidence for I-21 (legs/wall_rerun.sh) D-13 cases 37(c) / 46(c): a wall REPRODUCED by the solo re-run.
# That branch cannot be rehearsed on the ruled roster at the G6 blob (ACOPP30 H0 reaches in ~1 s; the G6/REHEARSAL-QC wall
# is 300 s).  It is accepted as covered by the rehearsal of blob 004a8ed4 at P18's 1 s wall (legs/rehearsal/g1b/I-21.txt:
# `MAPPED LAKES__default__H0 outcome=REPRODUCED-WALL`) ONLY IF the branch's code is unchanged in blob 907a8149.
#
# THE BRANCH (the lines a re-run that walls again executes after the pre-loop checks, which the G6-blob REPLACING case
# 9/16/37(b)/46(b) already ran at 907a8149, run_i21x-run3.log): the re-run loop from `rc_all=0; seq=$done_n` to the end of
# the file, i.e. 004a8ed4 lines 75-97 == 907a8149 lines 92-114.  It holds: the per-task re-run directory and task file, the
# I-25 `--rerun --width 1 --wall` call, the I-25 rc-2 refusal, the outcome classification (REPLACING if the re-run .row has
# CELL_END; REPRODUCED-WALL if the re-run runcells2.log has `done <task> rc=124`; else CRASH, rc 1), the MAPPING.txt line,
# the co-run manifest re-check (CORUN-CHANGED) and the RESULT line.  The REPRODUCED-WALL decision itself is
# 004a8ed4 line 87 == 907a8149 line 104.
# Exit: 0 = byte-identical; 1 = the branch differs (a STOP under C768-3); 2 = a blob cannot be read.
set -uo pipefail
cd "$(git -C "$(dirname "${BASH_SOURCE[0]}")" rev-parse --show-toplevel)" || exit 2
OLD=004a8ed42202c43de012fe66b58d9a5d4dc00098; NEW=907a8149aec1bc664956530f2e51f3ec5a05d3ee
o=$(git cat-file -p "$OLD") || exit 2; n=$(git cat-file -p "$NEW") || exit 2
echo "BRANCH-IDENTITY legs/wall_rerun.sh old=$OLD ($(printf '%s\n' "$o" | wc -l) lines) new=$NEW ($(printf '%s\n' "$n" | wc -l) lines) commit $(git rev-parse HEAD) utc $(date -u +%Y-%m-%dT%H:%M:%SZ)"
ob=$(printf '%s\n' "$o" | sed -n '75,97p'); nb=$(printf '%s\n' "$n" | sed -n '92,114p')
# the ranges are anchored, not just numbered: each must start at the loop head and end at the RESULT line
for side in old new; do
  b=$([ $side = old ] && echo "$ob" || echo "$nb")
  [ "$(printf '%s\n' "$b" | head -1)" = 'rc_all=0; seq=$done_n' ] || { echo "ANCHOR $side range does not start at the loop head"; exit 1; }
  [ "$(printf '%s\n' "$b" | tail -1)" = 'echo "RESULT wall_rerun rc=$rc_all"; exit "$rc_all"' ] || { echo "ANCHOR $side range does not end at the RESULT line"; exit 1; }
done
echo "OLD 75-97  sha256 $(printf '%s\n' "$ob" | sha256sum | cut -c1-64)"
echo "NEW 92-114 sha256 $(printf '%s\n' "$nb" | sha256sum | cut -c1-64)"
echo "REPRODUCED-WALL line: old 87 = $(printf '%s\n' "$o" | sed -n 87p | sed 's/^ *//')"
echo "REPRODUCED-WALL line: new 104 = $(printf '%s\n' "$n" | sed -n 104p | sed 's/^ *//')"
echo "----- diff of the branch (empty = byte-identical)"
if diff <(printf '%s\n' "$ob") <(printf '%s\n' "$nb"); then echo "(empty)"; bv=0; else bv=1; fi
echo "----- full diff old -> new (context; every hunk must end before new line 92)"
diff -u <(printf '%s\n' "$o") <(printf '%s\n' "$n") --label "$OLD" --label "$NEW"
last=$(diff -u <(printf '%s\n' "$o") <(printf '%s\n' "$n") | sed -nE 's/^@@ -[0-9,]+ \+([0-9]+),([0-9]+) @@.*/\1 \2/p' | awk '{e=$1+$2-1} END{print e}')
echo "LAST-HUNK-END new line $last"
[ "$last" -lt 92 ] || bv=1
echo "RESULT branch_identity rc=$bv $([ $bv = 0 ] && echo BYTE-UNCHANGED || echo CHANGED)"; exit $bv
