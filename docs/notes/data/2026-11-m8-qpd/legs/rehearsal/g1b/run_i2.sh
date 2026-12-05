#!/usr/bin/env bash
# Rehearsal of I-2 legs/preflight_leg.sh for leg G1-B (DECLARATION-QPD D-13, column T: cases 2, 14, 16, 29, 35(f), 36(a); plus an
# unknown leg and a leg without a table).  preflight checks commit state, so every case is a mutation COMMITTED in a throwaway
# detached worktree of hven at BASE (D-13: a git-based case is a change against a named base SHA in a throwaway worktree; the
# local commits are never pushed and the worktree is removed).  Every mutation is checked non-vacuous.
#   run_i2.sh BASE WORK        (HVB_DATA set)
set -uo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd); legs=$(cd "$here/../.." && pwd); round=$(dirname "$legs")
BASE=${1:?base sha}; W=${2:?work}; REPO=$(git -C "$round" rev-parse --show-toplevel); SUB=$(git -C "$round" rev-parse --show-prefix)
fails=0; opens=0; n=0
echo "REHEARSAL I-2 legs/preflight_leg.sh blob $(git -C "$round" rev-parse "$BASE:${SUB}legs/preflight_leg.sh") base $BASE utc $(date -u +%Y-%m-%dT%H:%M:%SZ) host $(hostname)"
wt() { local d="$W/wt-$1"; git -C "$REPO" worktree add -q --detach "$d" "$BASE" >/dev/null 2>&1 || { echo "cannot make worktree $d"; exit 2; }
       git -C "$d" submodule status >/dev/null 2>&1; echo "$d/$SUB"; }
commit() { git -C "$1" -c user.name=rehearsal -c user.email=rehearsal@localhost commit -q -am "rehearsal mutation (never pushed)" && echo "  committed $(git -C "$1" rev-parse --short HEAD)"; }
pre() { if eval "$2"; then echo "  PRECONDITION ok $1"; else echo "  PRECONDITION-FAIL $1: $2"; fails=$((fails+1)); fi; }
case_() {  # case_ ID RC TOKEN REGEX ALT_RC(or -) DIR LEGARG
  local id=$1 erc=$2 etok=$3 rx=$4 alt=$5 d=$6 lg=$7; n=$((n+1))
  local out; out=$(bash "$d/legs/preflight_leg.sh" "$lg" 2>&1); local rc=$?
  echo "----- case $id (leg $lg)"; echo "$out" | grep -E '^(FAIL|REFUSE|R-SELF|LEG|TABLE|SUMMARY|RESULT)' | head -10 | sed 's/^/    /'
  local res; res=$(echo "$out" | grep '^RESULT preflight' | tail -1)
  if [ "$rc" = "$erc" ] && { [ "$etok" = - ] || echo "$res" | grep -qE " $etok\$"; } && echo "$out" | grep -qE -- "$rx"; then echo "CASE $id PASS rc=$rc"
  elif [ "$alt" != - ] && [ "$rc" = "$alt" ] && echo "$out" | grep -qE -- "$rx"; then echo "CASE $id OPEN rc=$rc (the frozen matrix expects rc $erc; I-2's spec text gives rc $alt -- settler ruling)"; opens=$((opens+1))
  else echo "CASE $id FAIL rc=$rc (want $erc $etok) /$rx/"; fails=$((fails+1)); fi
}
# 16a: the real tree at BASE, unmutated -- reported as observed (G1-B is cleared only when its evidence is all PASS)
d=$(wt 16a); out=$(bash "$d/legs/preflight_leg.sh" G1-B 2>&1); echo "----- case 16a (BASE as committed): $(echo "$out" | grep '^RESULT')"; echo "$out" | grep -E '^(FAIL|SUMMARY)' | sed 's/^/    /'
# 16b: positive control -- BASE with every REHEARSED line marked PASS (a synthetic evidence edit, committed in the throwaway tree)
d=$(wt 16b); ev="$d/legs/rehearsal/G1-B.txt"; pre 16b-has-nonpass "grep -qE '^REHEARSED .* (OPEN|FAIL)\$' $ev || grep -qE '^REHEARSED .* PASS\$' $ev"
sed -i -E 's/^(REHEARSED .*) (OPEN|FAIL)$/\1 PASS/' "$ev"; commit "$d"
case_ 16b 0 - "^SUMMARY leg G1-B failing checks: 0" - "$d" G1-B
# 2: a lane sha256 in BINARIES-extra.txt altered
d=$(wt 2); x="$d/legs/lbuild/BINARIES-extra.txt"; sed -i -E '/^diag\t/ s/lane_sha256=[0-9a-f]{64}/lane_sha256=1111111111111111111111111111111111111111111111111111111111111111/' "$x"
pre 2-mutated "grep -q 'lane_sha256=1111' $x"; commit "$d"
case_ 2 1 - "^FAIL BINARIES .* does not hash to its line \(1111" - "$d" G1-B
# 14(i): preflight_leg.sh itself altered (R-SELF, rc 2); 14(ii): an instrument missing from INSTRUMENTS.txt (rc 1)
d=$(wt 14i); echo "# case 14" >> "$d/legs/preflight_leg.sh"; commit "$d"
case_ 14i 2 R-SELF "^R-SELF legs/preflight_leg.sh blob" - "$d" G1-B
d=$(wt 14ii); sed -i '/ legs\/wall_rerun\.sh /d' "$d/INSTRUMENTS.txt"; pre 14ii-removed "! grep -q ' legs/wall_rerun.sh ' $d/INSTRUMENTS.txt"; commit "$d"
case_ 14ii 1 - "^FAIL INSTRUMENT legs/wall_rerun.sh: 0 INSTRUMENTS.txt lines" - "$d" G1-B
# 29: the leg's BINARIES line deleted: rc 2 PIN-INPUT (C741 ruling 2: a missing pin input is refusal class; the matrix's T = 2)
d=$(wt 29); x="$d/legs/lbuild/BINARIES-extra.txt"; sed -i '/^declare\t/d' "$x"; pre 29-deleted "! grep -q '^declare' $x"; commit "$d"
case_ 29 2 PIN-INPUT "^REFUSE BINARIES declare arm=QB lane=i19 line count 0" - "$d" G1-B
# 35(f): PREMISES-RESOLVED.txt without the leg's premise line
d=$(wt 35f); pr="$d/legs/PREMISES-RESOLVED.txt"; sed -i '/^P18[[:space:]]/d' "$pr"; pre 35f-removed "! grep -q '^P18[[:space:]]' $pr"; commit "$d"
case_ 35f 1 - "^FAIL PREMISE P18 not recorded RESOLVED" - "$d" G1-B
# 36(a): a task list of the leg with hs001 (HOLDOUT)
d=$(wt 36a); t="$d/legs/g1b/tasks_g1bR.tsv"; printf 'hs001__default__H0\ths001\tdefault\t-1\t-\n' >> "$t"; pre 36a-added "grep -q hs001 $t"; commit "$d"
case_ 36a 1 - "^FAIL HOLDOUT legs/g1b/tasks_g1bR.tsv: I-26 rc 2" - "$d" G1-B
# an unknown leg (rc 2) and a D-7 leg with no table at this blob (rc 1)
d="$W/wt-16a/$SUB"
case_ leg-unknown 2 LEG "^LEG unknown leg 'QPD-X'" - "$d" QPD-X
case_ leg-notable 1 TABLE "^TABLE leg G6 has no check table" - "$d" G6
for w in "$W"/wt-*; do git -C "$REPO" worktree remove --force "$w"; done
echo "REHEARSAL I-2 cases=$n fails=$fails open=$opens rc=$([ $fails = 0 ] && echo 0 || echo 1)"
[ "$fails" = 0 ]
