#!/usr/bin/env bash
# QPD-x kit re-pin step 5 (DECLARATION-QPD-EXEC-KITPIN.md): full rehearsals against the NEW kit export kit-p6b-qpd-1a1a0c1,
# each in its own box-lane hold (never nested), drivers unchanged (they take the kit from PYTHONPATH / the instrument's own path):
#   corun  legs/rehearsal/corun_nr/rehearse_corun_nr.py   run 5  (m1-m6, c1-c4; corun_nr.py blob unchanged, kit-private names)
#   g6     legs/rehearsal/g6/rehearse_g6.py               run 2  (g6_input_check.py re-blobbed 44b09298)
#   nlp5   legs/rehearsal/nlp5_lane/rehearse_nlp5_lane.py run 5  (nlp5_lane_check.py re-blobbed a2b37063)
#   rehearse_p6b.sh <job>...      logs into the rehearsal dirs; scratch under $HVB_DATA/tmp/qpd-x-p6b-<job>
set -uo pipefail
export HVB_DATA=/home/ghecht/hvb-data MKL_NUM_THREADS=1 OMP_NUM_THREADS=1
WT=/home/ghecht/Projects/hven/.claude/worktrees/qpd-decl; RD=$WT/docs/notes/data/2026-11-m8-qpd
PY=$HVB_DATA/venvs/kit-p5/bin/python; KIT=$HVB_DATA/kits/kit-p6b-qpd-1a1a0c1; BL=/home/ghecht/.local/bin/box-lane
cd "$WT"
hdr() { echo "$1 (KIT RE-PIN p6b) $(date -u +%Y-%m-%dT%H:%M:%SZ) head=$(git rev-parse HEAD) kit=$KIT tree=$(cat $KIT/KIT-TREE) $2"; }
for job in "$@"; do
  T=$HVB_DATA/tmp/qpd-x-p6b-$job; [ -e "$T" ] && { chmod -R u+w "$T"; rm -rf "$T"; }; mkdir -p "$T"
  case $job in
    corun)
      L=$RD/legs/rehearsal/corun_nr/rehearse_corun_nr-run5.log
      hdr "RUN5" "corun_nr blob $(git hash-object $RD/legs/corun_nr.py) rehearse blob $(git hash-object $RD/legs/rehearsal/corun_nr/rehearse_corun_nr.py)" > "$L"
      bash "$RD/land/render_land.sh" SHIP-QP 8eb8bb2c0efccb347df47026d3d1eab7fbeb31e8 "$T/land-SHIP-QP.toml" >> "$L" 2>&1
      $BL -- setsid -w env TMPDIR="$T" PYTHONPATH="$KIT" HVB_DATA=$HVB_DATA "$PY" "$RD/legs/rehearsal/corun_nr/rehearse_corun_nr.py" \
         "$RD/round.toml" "$T/land-SHIP-QP.toml" "$T/work" >> "$L" 2>&1 ;;
    g6)
      L=$RD/legs/rehearsal/g6/rehearse_g6-run2.log
      hdr "RUN 2" "rehearse blob $(git hash-object $RD/legs/rehearsal/g6/rehearse_g6.py) g6_input_check.py blob $(git hash-object $RD/legs/g6_input_check.py)" > "$L"
      $BL -- setsid -w env TMPDIR="$T" PYTHONPATH="$KIT" HVB_DATA=$HVB_DATA "$PY" "$RD/legs/rehearsal/g6/rehearse_g6.py" "$T/work" >> "$L" 2>&1 ;;
    nlp5)
      L=$RD/legs/rehearsal/nlp5_lane/rehearse_nlp5_lane-run5.log
      hdr "RUN 5" "nlp5_lane_check.py blob $(git hash-object $RD/legs/nlp5_lane_check.py) rehearse blob $(git hash-object $RD/legs/rehearsal/nlp5_lane/rehearse_nlp5_lane.py)" > "$L"
      $BL -- setsid -w env TMPDIR="$T" PYTHONPATH="$KIT" HVB_DATA=$HVB_DATA "$PY" "$RD/legs/rehearsal/nlp5_lane/rehearse_nlp5_lane.py" "$T/work" >> "$L" 2>&1 ;;
    *) echo "unknown job $job"; exit 2 ;;
  esac
  rc=$?; echo "EXIT rc=$rc" >> "$L"; echo "JOB $job rc=$rc log=$L"
done
