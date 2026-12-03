#!/usr/bin/env bash
# l5b_drive.sh -- the whole L5b leg (INTERPRETATIONS-r4 reading 21; settler ruling C755 item 2), run detached.  Writes gate-r3/L5b/.
#   slice 1 = B8, slice 2 = RD8, each `box-lane --exclusive -- setsid -w bash l5b_r3.sh <arm>` (one hold per arm, nothing nested);
#   report (qpcs_l5b_report.py); rc != 0 there = STOP (no re-run).  If cells are flagged: slice 3 = B8 flagged, slice 4 = RD8 flagged,
#   into store-l5b-rerun, and the re-run report.  Resumable: a slice whose arm already holds rows in its store is skipped only when the
#   slice's own rc file says it completed (0 or 1); otherwise the driver stops and names the arm directory to remove.
#   Exit: 0 done, identity held; 3 STOP (identity difference / refusal / slice failure); see gate-r3/L5b/DRIVE.txt.
set -uo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$here/env_r3.sh"
export TMPDIR=/home/ghecht/hvb-data/tmp/qpcs-l5b
T=$TMPDIR; G="$R3/gate-r3/L5b"; mkdir -p "$G"
BL="$HOME/.local/bin/box-lane"
cells="$R3/gate-r3/L5/L5-cells.txt"
note() { echo "$*" | tee -a "$G/DRIVE.txt"; }
stop() { note "L5B STOP $* $(date -Is)"; exit 3; }
note "L5B_DRIVE start $(date -Is) pid=$$ head=$(git -C "$W" rev-parse HEAD)"
pre() { python3 - "$R3/legs-r3/qpcs_l5b_report.py" "$R3/legs-r3/r3core.py" "$R3/legs-r3/INSTRUMENTS.txt" <<'PY'
import sys, os
sys.path.insert(0, os.path.dirname(sys.argv[1]))
import r3core as R
try:
    t, root = R.self_check(sys.argv[1], "L5b", sys.argv[3], [sys.argv[2]])
    print("PREFLIGHT L5b R-SELF ok (reader + r3core blobs equal their INSTRUMENTS lines); stage-2 time %d" % t); sys.exit(0)
except R.Stop as e:
    print("%s %s" % (e.token, e.msg)); sys.exit(2)
PY
}
pre > "$G/preflight-pre.txt" 2>&1 || stop "preflight-pre rc=$? ($(tail -1 "$G/preflight-pre.txt"))"
slice() { # n arm store cells
  local n="$1" arm="$2" st="$3" cl="$4" log="$G/slice$1-$2.log" rcf="$G/slice$1-$2.rc"
  if [ -f "$rcf" ] && grep -Eq '^rc=(0|1)$' "$rcf"; then note "slice $n $arm already complete ($(cat "$rcf")), skipped"; return 0; fi
  if [ -d "$st/NLP-46/$arm" ] && [ -n "$(ls -A "$st/NLP-46/$arm")" ]; then stop "slice $n $arm: $st/NLP-46/$arm holds rows but no completed rc file; remove it and re-run"; fi
  note "slice $n $arm queue $(date -Is)"
  "$BL" --exclusive -- setsid -w bash "$here/l5b_r3.sh" "$arm" --cells "$cl" --store "$st" > "$log" 2>&1
  local rc=$?; echo "rc=$rc" > "$rcf"
  note "slice $n $arm end rc=$rc $(date -Is)"
  case "$rc" in 0|1) ;; *) stop "slice $n $arm rc=$rc (see $log)" ;; esac
}
slice 1 B8 "$T/store-l5b" "$cells"
slice 2 RD8 "$T/store-l5b" "$cells"
rpt() { # store cells out flags
  ( cd "$R3" && python3 legs-r3/qpcs_l5b_report.py --leg L5b --store "$1" --cells "$2" --bench "$BENCH" --flags-out "$4" B8 RD8 ) > "$3" 2>&1
  local rc=$?; echo "rc=$rc" > "${3%.txt}.rc"; return $rc
}
rpt "$T/store-l5b" "$cells" "$G/report.txt" "$G/flags.txt"; rc=$?
note "report rc=$rc $(grep '^IDENTITY\|^FLAGS' "$G/report.txt" | tr '\n' ' ')"
[ "$rc" = 0 ] || stop "report rc=$rc: identity difference or refusal -- hand back to the settler, no re-run"
nf="$(grep -c '^NLP-46 ' "$G/flags.txt")"
if [ "$nf" -gt 0 ]; then
  slice 3 B8 "$T/store-l5b-rerun" "$G/flags.txt"
  slice 4 RD8 "$T/store-l5b-rerun" "$G/flags.txt"
  rpt "$T/store-l5b-rerun" "$G/flags.txt" "$G/report-rerun.txt" "$G/flags-rerun.txt"; rc=$?
  note "report-rerun rc=$rc $(grep '^IDENTITY\|^FLAGS' "$G/report-rerun.txt" | tr '\n' ' ')"
  [ "$rc" = 0 ] || stop "report-rerun rc=$rc: identity difference or refusal"
else
  note "no flagged cells; no re-run slice"
fi
pre > "$G/preflight-post.txt" 2>&1 || stop "preflight-post rc=$?"
note "L5B_DRIVE_DONE $(date -Is)"
exit 0
