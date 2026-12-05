#!/usr/bin/env bash
# Rehearsal of the LEG-SCOPED R-SELF (settler ruling 2026-12-03, INTERPRETATIONS-QPD I-RSELF-LEG) at the new blobs of
# legs/qpdcore.py, legs/holdout_check.py, legs/runcells_qpd.sh, legs/wall_rerun.sh, legs/preflight_leg.sh, plus the ruled
# preflight change (a BINARIES key matched by more than one line = rc 2 PIN-INPUT).  Every INSTRUMENTS.txt / BINARIES mutation is
# COMMITTED in a throwaway detached worktree of hven at BASE (D-13 git-based case form; never pushed; removed at the end), and
# every mutation is checked non-vacuous (PRECONDITION lines) before its cases run.
#   run_rself.sh BASE WORK        (HVB_DATA set; run inside a box-lane hold)
# Cases per instrument X (leg L):
#   pos       base tree, L = REHEARSAL-RSELF (the new line's leg): R-SELF ok (the shim then stops at its own later check)
#   wrongleg  base tree, L = G1-B: the line covering G1-B carries the G1-B blob, not X's -> rc 2 R-SELF (right blob, wrong leg)
#   noline    base tree, L = G6: no line for X covers G6 -> rc 2 R-SELF
#   noleg     base tree, no --leg (shims) -> rc 2 R-SELF
#   dup       M-dup: a second line with X's blob, legs={REHEARSAL-RSELF} -> rc 2 R-SELF (two lines covering one leg, same blob)
#   twoblob   M-twoblob: X's G1-B line also lists REHEARSAL-RSELF -> rc 2 R-SELF (two lines covering one leg, two blobs)
#   unscoped  M-unscoped: X's new line without its legs={} token -> rc 2 R-SELF
#   core      M-core (X != qpdcore): qpdcore's new line re-scoped away from REHEARSAL-RSELF -> rc 2 R-SELF (the core's own check)
# Preflight (I-2), in M-pfg1b (the new preflight and qpdcore lines carry G1-B instead of the G1-B blob lines, so the new blob
# reaches G1-B's table): pfctl (no BINARIES change) rc 1, no REFUSE line; pfdup (the declare line duplicated) rc 2 PIN-INPUT
# `line count 2 ... ambiguous`; pfdel (the declare line deleted) rc 2 PIN-INPUT `line count 0`; plus pf-unknown (leg QPD-X, rc 2 LEG).
set -uo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd); legs=$(cd "$here/../.." && pwd); round=$(dirname "$legs")
BASE=${1:?base sha}; W=${2:?work}; REPO=$(git -C "$round" rev-parse --show-toplevel); SUB=$(git -C "$round" rev-parse --show-prefix)
: "${HVB_DATA:?}"; PY="$HVB_DATA/venvs/kit-p5/bin/python"
HARNESS=/home/ghecht/Projects/hven-bench-qpdr-i19; HARNESS_SHA=56fa03fdf40acb38275f0a46058ddbd2da925f0e
fails=0; n=0; npre=0
INSTRS="legs/qpdcore.py legs/holdout_check.py legs/runcells_qpd.sh legs/wall_rerun.sh legs/preflight_leg.sh"
echo "REHEARSAL R-SELF (leg-scoped) base $BASE utc $(date -u +%Y-%m-%dT%H:%M:%SZ) host $(hostname) box_lane=${BOX_LANE:-unset} TMPDIR=${TMPDIR:-unset}"
for f in $INSTRS; do echo "INSTRUMENT $f blob $(git -C "$round" rev-parse "$BASE:$SUB$f")"; done
wt() { local d="$W/wt-$1"; git -C "$REPO" worktree add -q --detach "$d" "$BASE" >/dev/null 2>&1 || { echo "cannot make worktree $d"; exit 2; }; echo "$d/$SUB"; }
commit() { git -C "$1" -c user.name=rehearsal -c user.email=rehearsal@localhost commit -q -am "rehearsal mutation (never pushed)" && echo "  committed $(git -C "$1" rev-parse --short HEAD) in $(basename "$(dirname "$(dirname "$(dirname "$(dirname "$1")")")")")"; }
pre() { npre=$((npre+1)); if eval "$2"; then echo "  PRECONDITION ok $1"; else echo "  PRECONDITION-FAIL $1: $2"; fails=$((fails+1)); fi; }
newblob() { git -C "$round" rev-parse "$BASE:$SUB$1"; }
oldblob() { grep -oE "[0-9a-f]{40} $1 legs=\{G1-B,P18,PREFLIGHT,REHEARSAL\}" "$2/INSTRUMENTS.txt" | cut -c1-40; }
invoke() {  # invoke DIR INSTR LEG|- -> output on stdout, rc in $irc
  local d=$1 f=$2 lg=$3 la=(); [ "$lg" = - ] || la=(--leg "$lg")
  case "$f" in
    legs/qpdcore.py) out=$(cd "$d" && "$PY" legs/qpdcore.py rself --rel legs/qpdcore.py --path legs/qpdcore.py "${la[@]}" 2>&1) ;;
    legs/holdout_check.py) out=$(cd "$d" && "$PY" legs/holdout_check.py "${la[@]}" --harness "$HARNESS" --harness-sha "$HARNESS_SHA" --pairs legs/rehearsal/holdout/case16-train.pairs 2>&1) ;;
    legs/runcells_qpd.sh) out=$(bash "$d/legs/runcells_qpd.sh" "${la[@]}" --run g1bR --binary QB --tasks "$d/legs/g1b/tasks_g1bR.tsv" --width 4 --out "$TMPDIR/rself-out" --box-lane-log "$TMPDIR/rself-bll.log" 2>&1) ;;
    legs/wall_rerun.sh) out=$(bash "$d/legs/wall_rerun.sh" "${la[@]}" --corun "$TMPDIR/rself-none" --diffs "$TMPDIR/rself-none.txt" --rerun-root "$TMPDIR/rself-rr" --box-lane-log "$TMPDIR/rself-bll.log" 2>&1) ;;
    legs/preflight_leg.sh) out=$(bash "$d/legs/preflight_leg.sh" "${lg/#-/}" 2>&1) ;;
  esac
  irc=$?
}
case_() {  # case_ ID DIR INSTR LEG RC TOKEN REGEX [NOTREGEX]
  local id=$1 d=$2 f=$3 lg=$4 erc=$5 etok=$6 rx=$7 nrx=${8:-}; n=$((n+1))
  invoke "$d" "$f" "$lg"
  echo "----- case $id ($f, leg $lg)"; echo "$out" | grep -E '^(R-SELF|ARGS|LEG|TABLE|REFUSE|FAIL|SUMMARY|RESULT|TRAIN)' | head -8 | sed 's/^/    /'
  local res; res=$(echo "$out" | grep '^RESULT' | tail -1)
  if [ "$irc" = "$erc" ] && { [ "$etok" = - ] || echo "$res" | grep -qE " $etok( |\$)"; } && echo "$out" | grep -qE -- "$rx" \
     && { [ -z "$nrx" ] || ! echo "$out" | grep -qE -- "$nrx"; }; then echo "CASE $id PASS rc=$irc"
  else echo "CASE $id FAIL rc=$irc (want $erc $etok) /$rx/${nrx:+ not /$nrx/}"; fails=$((fails+1)); fi
}
mkdir -p "$TMPDIR"; : > "$TMPDIR/rself-bll.log"; printf 'x\n' > "$TMPDIR/rself-none.txt"
# ---- base tree
B=$(wt base)
for f in $INSTRS; do
  short=$(basename "$f"); nb=$(newblob "$f")
  pre "base-$short-newline" "grep -qE '$nb $f legs=\\{REHEARSAL-RSELF\\}' $B/INSTRUMENTS.txt"
  pre "base-$short-g1bline-other-blob" "ob=\$(oldblob $f $B); [ -n \"\$ob\" ] && [ \"\$ob\" != $nb ]"
  pre "base-$short-no-G6-line" "! grep -E ' $f( |\$)' $B/INSTRUMENTS.txt | grep -qE 'legs=\\{[^}]*\\bG6\\b'"
done
case_ pos-qpdcore "$B" legs/qpdcore.py REHEARSAL-RSELF 0 - "^R-SELF legs/qpdcore.py [0-9a-f]{40} ok for leg REHEARSAL-RSELF"
case_ pos-holdout "$B" legs/holdout_check.py REHEARSAL-RSELF 0 - "^R-SELF legs/holdout_check.py [0-9a-f]{40} ok for leg REHEARSAL-RSELF.*qpdcore.py [0-9a-f]{40} ok"
case_ pos-runcells "$B" legs/runcells_qpd.sh REHEARSAL-RSELF 2 ARGS "^R-SELF legs/runcells_qpd.sh [0-9a-f]{40} ok for leg REHEARSAL-RSELF" "^RESULT .* R-SELF"
case_ pos-wallrerun "$B" legs/wall_rerun.sh REHEARSAL-RSELF 2 ARGS "^R-SELF legs/wall_rerun.sh [0-9a-f]{40} ok for leg REHEARSAL-RSELF" "^RESULT .* R-SELF"
case_ pos-preflight "$B" legs/preflight_leg.sh REHEARSAL-RSELF 1 TABLE "^R-SELF legs/preflight_leg.sh [0-9a-f]{40} ok for leg REHEARSAL-RSELF"
for f in $INSTRS; do
  short=$(basename "$f" | sed 's/\..*//')
  case_ wrongleg-$short "$B" "$f" G1-B 2 R-SELF "R-SELF .*$f blob [0-9a-f]{40} != [0-9a-f]{40}, the INSTRUMENTS.txt line for leg G1-B"
  case_ noline-$short "$B" "$f" G6 2 R-SELF "R-SELF .*no INSTRUMENTS.txt line for $f covers leg G6"
  [ "$f" = legs/preflight_leg.sh ] || case_ noleg-$short "$B" "$f" - 2 R-SELF "R-SELF .*no valid leg given"
done
case_ pf-unknown "$B" legs/preflight_leg.sh QPD-X 2 LEG "^LEG unknown leg 'QPD-X'"
# ---- M-dup: a second line with each new blob, same leg set
D=$(wt dup); for f in $INSTRS; do echo "#   rehearsal-dup | $(newblob "$f") $f legs={REHEARSAL-RSELF} | duplicate (case dup)" >> "$D/INSTRUMENTS.txt"; done; commit "$D"
for f in $INSTRS; do pre "dup-$(basename "$f")" "[ \$(grep -cE '$(newblob "$f") $f legs=\\{REHEARSAL-RSELF\\}' $D/INSTRUMENTS.txt) = 2 ]"; done
for f in $INSTRS; do short=$(basename "$f" | sed 's/\..*//')
  case_ dup-$short "$D" "$f" REHEARSAL-RSELF 2 R-SELF "R-SELF .*2 INSTRUMENTS.txt lines for (legs/qpdcore.py|$f) cover leg REHEARSAL-RSELF.*ambiguous"; done
# ---- M-twoblob: each G1-B line also lists REHEARSAL-RSELF
T=$(wt twoblob); sed -i -E 's/legs=\{G1-B,P18,PREFLIGHT,REHEARSAL\}/legs={G1-B,P18,PREFLIGHT,REHEARSAL,REHEARSAL-RSELF}/' "$T/INSTRUMENTS.txt"; commit "$T"
for f in $INSTRS; do pre "twoblob-$(basename "$f")" "grep -qE ' $f legs=\\{G1-B,P18,PREFLIGHT,REHEARSAL,REHEARSAL-RSELF\\}' $T/INSTRUMENTS.txt && grep -qE '$(newblob "$f") $f legs=\\{REHEARSAL-RSELF\\}' $T/INSTRUMENTS.txt"; done
for f in $INSTRS; do short=$(basename "$f" | sed 's/\..*//')
  case_ twoblob-$short "$T" "$f" REHEARSAL-RSELF 2 R-SELF "R-SELF .*2 INSTRUMENTS.txt lines for (legs/qpdcore.py|$f) cover leg REHEARSAL-RSELF \(blobs [0-9a-f]{12}, [0-9a-f]{12}\)"; done
# ---- M-unscoped: each new line without its legs={} token
U=$(wt unscoped); for f in $INSTRS; do sed -i -E "s#($(newblob "$f") $f) legs=\{REHEARSAL-RSELF\}#\1#" "$U/INSTRUMENTS.txt"; done; commit "$U"
for f in $INSTRS; do pre "unscoped-$(basename "$f")" "grep -qE '$(newblob "$f") $f \\| ' $U/INSTRUMENTS.txt && ! grep -qE '$(newblob "$f") $f legs=' $U/INSTRUMENTS.txt"; done
for f in $INSTRS; do short=$(basename "$f" | sed 's/\..*//')
  case_ unscoped-$short "$U" "$f" REHEARSAL-RSELF 2 R-SELF "R-SELF .*an INSTRUMENTS.txt line for (legs/qpdcore.py|$f) \(blob [0-9a-f]{40}\) carries 0 legs="; done
# ---- M-core: qpdcore's new line re-scoped to another pseudo-leg (the shim's own line still covers REHEARSAL-RSELF)
C=$(wt core); sed -i -E "s#($(newblob legs/qpdcore.py) legs/qpdcore.py) legs=\{REHEARSAL-RSELF\}#\1 legs={REHEARSAL-OTHER}#" "$C/INSTRUMENTS.txt"; commit "$C"
pre core-rescoped "grep -qE '$(newblob legs/qpdcore.py) legs/qpdcore.py legs=\\{REHEARSAL-OTHER\\}' $C/INSTRUMENTS.txt"
for f in legs/holdout_check.py legs/runcells_qpd.sh legs/wall_rerun.sh legs/preflight_leg.sh; do short=$(basename "$f" | sed 's/\..*//')
  case_ core-$short "$C" "$f" REHEARSAL-RSELF 2 R-SELF "R-SELF .*no INSTRUMENTS.txt line for legs/qpdcore.py covers leg REHEARSAL-RSELF"; done
# ---- preflight PIN-INPUT (ruled: an ambiguous BINARIES key = rc 2), in M-pfg1b: the new preflight + qpdcore lines carry G1-B
pfg1b() { local d=$1
  for f in legs/preflight_leg.sh legs/qpdcore.py; do
    sed -i -E "s#( $f) legs=\{G1-B,P18,PREFLIGHT,REHEARSAL\}#\1 legs={P18,PREFLIGHT,REHEARSAL}#; s#($(newblob "$f") $f) legs=\{REHEARSAL-RSELF\}#\1 legs={REHEARSAL-RSELF,G1-B}#" "$d/INSTRUMENTS.txt"; done; }
pfpre() { local d=$1 tag=$2
  for f in legs/preflight_leg.sh legs/qpdcore.py; do pre "$tag-$(basename "$f")-g1b-on-new" "grep -qE '$(newblob "$f") $f legs=\\{REHEARSAL-RSELF,G1-B\\}' $d/INSTRUMENTS.txt && grep -qE ' $f legs=\\{P18,PREFLIGHT,REHEARSAL\\}' $d/INSTRUMENTS.txt"; done; }
P0=$(wt pfctl); pfg1b "$P0"; commit "$P0"; pfpre "$P0" pfctl
pre pfctl-one-declare "[ \$(grep -cP '^declare\\tarm=QB\\tlane=i19\\t' $P0/legs/lbuild/BINARIES-extra.txt) = 1 ]"
case_ pfctl "$P0" legs/preflight_leg.sh G1-B 1 - "^SUMMARY leg G1-B failing checks: [1-9][0-9]* refusals: 0" "^REFUSE "
P1=$(wt pfdup); pfg1b "$P1"; x="$P1/legs/lbuild/BINARIES-extra.txt"; dl=$(grep -P '^declare\tarm=QB\tlane=i19\t' "$x"); printf '%s\n' "$dl" >> "$x"; commit "$P1"; pfpre "$P1" pfdup   # run 1: grep x >> x was refused by grep; run 2: this comment hid pfpre
pre pfdup-two-declare "[ \$(grep -cP '^declare\\tarm=QB\\tlane=i19\\t' $x) = 2 ]"
case_ pfdup "$P1" legs/preflight_leg.sh G1-B 2 PIN-INPUT "^REFUSE BINARIES declare arm=QB lane=i19 line count 2 \(need 1\): an ambiguous pin input"
P2=$(wt pfdel); pfg1b "$P2"; x2="$P2/legs/lbuild/BINARIES-extra.txt"; sed -i '/^declare\t/d' "$x2"; commit "$P2"; pfpre "$P2" pfdel
pre pfdel-no-declare "! grep -q '^declare' $x2"
case_ pfdel "$P2" legs/preflight_leg.sh G1-B 2 PIN-INPUT "^REFUSE BINARIES declare arm=QB lane=i19 line count 0 \(need 1\): a missing pin input"
for w in "$W"/wt-*; do git -C "$REPO" worktree remove --force "$w"; done
rm -rf "$TMPDIR/rself-out" "$TMPDIR/rself-rr" "$TMPDIR/rself-none.txt" "$TMPDIR/rself-bll.log"
echo "REHEARSAL R-SELF cases=$n fails=$fails preconditions=$npre rc=$([ $fails = 0 ] && echo 0 || echo 1)"
[ "$fails" = 0 ]
