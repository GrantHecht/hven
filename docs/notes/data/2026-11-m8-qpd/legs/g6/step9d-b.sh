#!/usr/bin/env bash
# QPD-x M-17 step 9d, continuation (settler ruling C794): steps 4 and 5 of step9d.sh, unchanged in substance.
#  step9d.sh stopped at its own guard (21 co-run walls > MAXW=18).  C794: MAXW is the driver's guard, not a frozen rule; run
#  I-21 ONCE with all 21 walls in ONE `box-lane --exclusive` hold (worst case ~105 min) -- a declared, bounded deviation from
#  the 60-90 min slicing convention (DECL:1291), recorded in gate-QPD/G6.md.  No pinned instrument is edited.
#  Pre-checks: clean round dir; A-1 (origin/m8 vs f02e11035 touches only CLAUDE.md); walls file has 21 lines; nlp5-rerun absent.
#  Then: I-21 (wall_rerun.sh, every wall, one exclusive hold) -> journal_read.py budget (G6 + MAPPING) and errors.
set -uo pipefail
export HVB_DATA=/home/ghecht/hvb-data MKL_NUM_THREADS=1 OMP_NUM_THREADS=1 PYTHONDONTWRITEBYTECODE=1
D=/home/ghecht/hvb-data/tmp/qpd-x-g6; export TMPDIR=$D/tmp; mkdir -p "$TMPDIR"
WT=/home/ghecht/Projects/hven/.claude/worktrees/qpd-decl; RD=$WT/docs/notes/data/2026-11-m8-qpd; RT=$RD/round.toml
KIT=$HVB_DATA/kits/kit-p6b-qpd-1a1a0c1; PY=$HVB_DATA/venvs/kit-p5/bin/python; BL=/home/ghecht/.local/bin/box-lane
S=$HVB_DATA/stores/2026-12-qpd-x; OUT=$HVB_DATA/rows/2026-12-qpd-x/G6; L=$D/step9d-b.log; NW_EXPECT=21
now() { date -u +%Y-%m-%dT%H:%M:%SZ; }
log() { echo "$*" >> "$L"; }
die() { log "RESULT step9d-b rc=1 $* $(now)"; echo 1 > "$D/rc-b"; exit 1; }
cd "$WT"
log "STEP9D-B start $(now) head=$(git rev-parse HEAD) kit=$KIT tree=$(cat $KIT/KIT-TREE) ruling=C794"
[ -z "$(git status --porcelain -- docs/notes/data/2026-11-m8-qpd)" ] || die "dirty round dir"
git fetch -q origin m8 || die "git fetch origin m8"
names=$(git diff --name-only f02e11035 origin/m8)
log "A-1 origin/m8=$(git rev-parse origin/m8) names: $(echo $names)"
[ "$names" = CLAUDE.md ] || die "A-1: origin/m8 vs f02e11035 touches: $(echo $names) (not CLAUDE.md only)"
SUB=$OUT/nlp5/PROD-R; WF=$OUT/nlp5-walls.txt
nw=$(grep -c . "$WF"); log "NLP5-WALLS $nw $(paste -sd, "$WF")"
[ "$nw" = $NW_EXPECT ] || die "walls file has $nw lines, not $NW_EXPECT"
[ ! -e "$OUT/nlp5-rerun" ] || die "$OUT/nlp5-rerun exists"
# 4. every co-run wall re-run alone by I-21, ONE exclusive hold (C794 deviation: 21 walls, worst case ~105 min)
I21L=$OUT/i21-nlp5.log
log "I21-START $(now) walls=$nw one-exclusive-hold (C794)"
$BL --exclusive -- setsid -w bash "$RD/legs/wall_rerun.sh" --leg G6 --corun "$SUB" --diffs "$WF" --rerun-root "$OUT/nlp5-rerun" \
    --box-lane-log "$I21L" >> "$I21L" 2>&1; rc=$?
log "I21-END $(now) rc=$rc $(grep -E '^(G6-WALLS|DIFFS|MAPPED|CORUN|RESULT)' "$I21L" | tr '\n' ' ')"
[ $rc = 0 ] || die "I-21 rc=$rc"
# 5. budget (cap 60 over the kit re-runs + the MAPPING re-runs) and the replaced-error list
RR=(); [ -f "$OUT/nlp5-rerun/MAPPING.txt" ] && RR=(--rows-reruns "G6=$OUT/nlp5-rerun/MAPPING.txt")
(cd "$TMPDIR" && env PYTHONPATH="$KIT" "$PY" "$RD/legs/journal_read.py" budget "$RT" --legs G6 "${RR[@]}") > "$D/journal-budget-G6.log" 2>&1; rc=$?
log "STEP budget rc=$rc $(grep -E '^(BUDGET|RESULT|ROWS-RERUNS)' "$D/journal-budget-G6.log" | tr '\n' ' ')"
[ $rc = 0 ] || die "journal_read budget rc=$rc (rc 1 = BUDGET-EXCEEDED, STOP 9)"
(cd "$TMPDIR" && env PYTHONPATH="$KIT" "$PY" "$RD/legs/journal_read.py" errors "$RT" --legs G6) > "$D/journal-errors-G6.log" 2>&1; rc=$?
log "STEP errors rc=$rc $(grep -E '^RESULT' "$D/journal-errors-G6.log" | tr '\n' ' ')"
[ $rc = 0 ] || die "journal_read errors rc=$rc"
log "RESULT step9d-b rc=0 $(now)"; echo 0 > "$D/rc-b"
