#!/usr/bin/env bash
# QPD-x (DECLARATION-QPD-EXEC M-17 steps 5-6) box jobs, run one after another, each in its own box-lane hold (never nested):
#   J1 corun_nr rehearsal run 3 (m1-m6 + cache-hit c1-c4)        lane
#   J2 nlp5_lane_check rehearsal run 2                         lane
#   J3 I-26 holdout_check rehearsal for leg LANE-NLP5            lane
#   J4 P18C exclusive slice (A-3 (iii))                         --exclusive
# Each job writes its log into the round dir and its rc to $C/<job>.rc; this chain's rc file is $C/chain.rc.
set -u
export HVB_DATA=/home/ghecht/hvb-data MKL_NUM_THREADS=1 OMP_NUM_THREADS=1
C=$HVB_DATA/tmp/qpd-x-chain; WT=/home/ghecht/Projects/hven/.claude/worktrees/qpd-decl; RD=$WT/docs/notes/data/2026-11-m8-qpd
PY=$HVB_DATA/venvs/kit-p5/bin/python; KIT=$HVB_DATA/kits/kit-p5-qpd-f5a8437; BL=/home/ghecht/.local/bin/box-lane
cd "$WT"
stamp() { echo "CHAIN $1 $(date -u +%Y-%m-%dT%H:%M:%SZ) head=$(git -C "$WT" rev-parse HEAD)"; }

# J1
T=$HVB_DATA/tmp/qpd-x-corunnr; rm -rf "$T"; mkdir -p "$T"
L=$RD/legs/rehearsal/corun_nr/rehearse_corun_nr-run3.log
bash "$RD/land/render_land.sh" SHIP-QP 8eb8bb2c0efccb347df47026d3d1eab7fbeb31e8 "$T/land-SHIP-QP.toml" > "$T/render.log" 2>&1
{ stamp J1; cat "$T/render.log"; } > "$L"
$BL -- setsid -w env TMPDIR="$T" PYTHONPATH="$KIT" HVB_DATA=$HVB_DATA "$PY" "$RD/legs/rehearsal/corun_nr/rehearse_corun_nr.py" \
   "$RD/round.toml" "$T/land-SHIP-QP.toml" "$T/work" >> "$L" 2>&1
echo $? > "$C/J1.rc"

# J2
T=$HVB_DATA/tmp/qpd-x-nlp5; rm -rf "$T"; mkdir -p "$T"
L=$RD/legs/rehearsal/nlp5_lane/rehearse_nlp5_lane-run2.log
stamp J2 > "$L"
$BL -- setsid -w env TMPDIR="$T" PYTHONPATH="$KIT" HVB_DATA=$HVB_DATA "$PY" "$RD/legs/rehearsal/nlp5_lane/rehearse_nlp5_lane.py" "$T/work" >> "$L" 2>&1
echo $? > "$C/J2.rc"

# J3
T=$HVB_DATA/tmp/qpd-x-i26; rm -rf "$T"; mkdir -p "$T"
L=$RD/legs/rehearsal/holdout/run_lane_nlp5.log
stamp J3 > "$L"
$BL -- setsid -w env TMPDIR="$T" HVB_DATA=$HVB_DATA bash "$RD/legs/rehearsal/holdout/run_lane_nlp5.sh" >> "$L" 2>&1
echo $? > "$C/J3.rc"

# J4 (resume of leg P18C in its own store: the co-run slice walled; the exclusive slice re-runs the wall alone at 1 s)
L=$RD/legs/p18c/p18c-excl.log
stamp J4 > "$L"
$BL --exclusive -- setsid -w env TMPDIR=$HVB_DATA/tmp/qpd-x-p18c PYTHONPATH="$KIT" HVB_DATA=$HVB_DATA "$PY" -m hvb run \
   --corpora-dir docs/notes/data/2026-11-m8-qpd/legs/p18c/corpora --leg P18C docs/notes/data/2026-11-m8-qpd/legs/p18c/round.toml >> "$L" 2>&1
echo $? > "$C/J4.rc"
stamp END >> "$C/chain.log"
echo 0 > "$C/chain.rc"
