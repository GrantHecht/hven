#!/usr/bin/env bash
# Rehearsal of I-2 legs/preflight_leg.sh at its kit-leg blob (run 2: run 1's prem-dup input was vacuous -- grep refuses to append
# a file to itself -- so the duplicate is now written through a temp file and checked by a precondition) (DECLARATION-QPD-EXEC M-9, M-7, M-5, M-14; DECLARATION-QPD D-13
# column T: 14(i)(ii), 16, 35(f); M-7's preflight cases absent / config sha edited / kit tree edited / extra field; the premise
# fix; RUNNER-NLP5).  preflight checks commit state, so every case is a mutation COMMITTED in a throwaway detached worktree of
# hven at BASE (D-13 durable-input rule; never pushed; removed at the end).  Mutation cases (guard removed) are marked MUT:
# each must give a DIFFERENT, wrong outcome on the same input, else the rehearsal fails.
# A FREEZE.json fixture is written ONLY inside throwaway worktrees (legs/freeze_write.py on the throwaway commit); the real
# round has none, and the real-tree cases r0-* show the refusal.
#   HVB_DATA=... TMPDIR=... run_pfx.sh BASE WORK
set -uo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd); legs=$(cd "$here/../.." && pwd); round=$(dirname "$legs")
BASE=${1:?base sha}; W=${2:?work}; REPO=$(git -C "$round" rev-parse --show-toplevel); SUB=$(git -C "$round" rev-parse --show-prefix)
PY="$HVB_DATA/venvs/kit-p5/bin/python"; KITX="$HVB_DATA/kits/kit-p5-qpd-f5a8437"
fails=0; n=0; mkdir -p "$W"
echo "REHEARSAL I-2 legs/preflight_leg.sh blob $(git -C "$round" rev-parse "$BASE:${SUB}legs/preflight_leg.sh") base $BASE utc $(date -u +%Y-%m-%dT%H:%M:%SZ) host $(hostname)"
# a throwaway worktree at the commit with the FULL index but only the round directory's files written (preflight reads nothing
# outside it; no repository config is touched: no sparse-checkout)
wtfrom() { local d="$W/wt-$1"
  { git -C "$REPO" worktree add -q --no-checkout --detach "$d" "$2" && git -C "$d" read-tree HEAD && git -C "$d" checkout -- "$SUB"; } >/dev/null 2>&1 \
    || { echo "cannot make worktree $d"; exit 2; }; echo "$d/$SUB"; }
wt() { wtfrom "$1" "$BASE"; }
commit() { git -C "$1" add -A . >/dev/null && git -C "$1" -c user.name=rehearsal -c user.email=rehearsal@localhost commit -q -m "rehearsal mutation (never pushed)" && git -C "$1" rev-parse HEAD; }
pre() { if eval "$2"; then echo "  PRECONDITION ok $1"; else echo "  PRECONDITION-FAIL $1: $2"; fails=$((fails+1)); fi; }
declare -A RC
case_() {  # case_ ID RC TOKEN REGEX DIR LEG
  local id=$1 erc=$2 etok=$3 rx=$4 d=$5 lg=$6; n=$((n+1))
  local out; out=$(bash "$d/legs/preflight_leg.sh" "$lg" 2>&1); local rc=$?; RC[$id]=$rc
  echo "----- case $id (leg $lg)"; echo "$out" | grep -E '^(FAIL|REFUSE|R-SELF|LEG|TABLE|SUMMARY|RESULT)' | head -12 | cut -c1-240 | sed 's/^/    /'
  local res; res=$(echo "$out" | grep '^RESULT preflight' | tail -1)
  if [ "$rc" = "$erc" ] && { [ "$etok" = - ] || echo "$res" | grep -qE " $etok\$"; } && echo "$out" | grep -qE -- "$rx"; then echo "CASE $id PASS rc=$rc"
  else echo "CASE $id FAIL rc=$rc (want $erc $etok) /$rx/"; fails=$((fails+1)); fi
}
mut() {  # mut ID GUARDED_ID: the guard-removed variant must not reproduce the guarded case's rc
  if [ "${RC[$1]:-x}" != "${RC[$2]:-x}" ]; then echo "MUT $1 PASS: guard removed rc=${RC[$1]} != guarded rc=${RC[$2]} (the guard changes the outcome)"
  else echo "MUT $1 FAIL: guard removed rc=${RC[$1]} == guarded rc=${RC[$2]} (the guard does not bind) -- STOP"; fails=$((fails+1)); fi
}
retag() {  # retag DIR: re-point preflight's INSTRUMENTS.txt line at the tree's (edited) preflight blob
  local d=$1 nb; nb=$(git hash-object "$d/legs/preflight_leg.sh")
  sed -i -E "s/^(#   KIT-LEGS \(M-9, M-7, M-5\) \| I-2 preflight, kit-leg table \| )[0-9a-f]{40} legs\/preflight_leg\.sh/\1$nb legs\/preflight_leg.sh/" "$d/INSTRUMENTS.txt"
  grep -q "$nb legs/preflight_leg.sh legs={H5," "$d/INSTRUMENTS.txt"
}
# a FREEZE.json fixture in a throwaway tree: committed round file, freeze_write.py on the tree's HEAD, then committed
freeze_fixture() {
  local d=$1 h; h=$(git -C "$d" rev-parse HEAD)
  (cd "$d" && TMPDIR="$W" PYTHONPATH="$KITX" "$PY" "$d/legs/freeze_write.py" "$d/round.toml" "$h" --instruments "$d/INSTRUMENTS.txt" --repo "$d" | tail -1)
  [ -f "$d/FREEZE.json" ] && commit "$d" >/dev/null
}

# ---- r0: the real tree at BASE, no FREEZE.json (none exists yet): every governed kit leg is refused (M-7)
d0=$(wt r0)
pre r0-no-freeze "[ ! -e $d0/FREEZE.json ]"
case_ r0-H5 2 FREEZE "^REFUSE FREEZE freeze_check rc 2: FREEZE .*FREEZE.json is absent" "$d0" H5
case_ r0-ER 2 FREEZE "^REFUSE FREEZE freeze_check rc 2" "$d0" ER
case_ r0-G6 2 "FREEZE,RUNNER" "^REFUSE RUNNER hvb read RUNNER-NLP5 rc 2: MANIFEST-MISSING" "$d0" G6
r0out=$(bash "$d0/legs/preflight_leg.sh" H5 2>&1); pre r0-only-freeze "printf '%s\\n' \"\$r0out\" | grep -qx 'SUMMARY leg H5 failing checks: 0 refusals: 1'"
# MUT-freeze: the FREEZE call removed (replaced by an ok line) -> the same real tree passes H5 (rc 0, wrongly)
dm=$(wt mut-freeze); f="$dm/legs/preflight_leg.sh"
python3 - "$f" <<'PY'
import sys; p=sys.argv[1]; s=open(p).read()
a='out=$(PYTHONPATH="$KITX" "$PY" "$legs/freeze_check.py" "$rtoml" 2>&1); zrc=$?'
assert a in s; open(p,'w').write(s.replace(a,'out="FREEZE-OK (guard removed)"; zrc=0'))
PY
retag "$dm"; commit "$dm" >/dev/null
case_ mut-freeze 0 - "^ok   FREEZE FREEZE-OK \(guard removed\)" "$dm" H5
mut mut-freeze r0-H5

# ---- pos: a FREEZE.json fixture (throwaway): H5 passes every check (16, positive control)
dp=$(wt pos); freeze_fixture "$dp"
pre pos-fixture "[ -f $dp/FREEZE.json ] && git -C $dp ls-files --error-unmatch FREEZE.json >/dev/null 2>&1"
case_ pos-H5 0 - "^SUMMARY leg H5 failing checks: 0 refusals: 0" "$dp" H5
case_ pos-ER 0 - "^ok   FREEZE FREEZE-OK" "$dp" ER
case_ pos-N0QP 0 - "^ok   PLAN leg N0-QP plans [0-9]+ cells, arms Q0,QP" "$dp" N0-QP
POS=$(git -C "$dp" rev-parse HEAD)
# RUNNER (M-5): G6 with the fixture -> rc 2 RUNNER (H5R is not ingested; no H5/H5R row exists); NUL also FAIL PLAN (K unbound)
case_ runner-G6 2 RUNNER "^REFUSE RUNNER hvb read RUNNER-NLP5 rc 2: MANIFEST-MISSING" "$dp" G6
case_ runner-NUL 2 RUNNER "^FAIL PLAN leg NUL: Refusal PLAN-UNBOUND" "$dp" NUL
dm=$(wtfrom mut-runner "$POS"); f="$dm/legs/preflight_leg.sh"
python3 - "$f" <<'PY'
import sys; p=sys.argv[1]; s=open(p).read()
a='case "$leg" in G6|NUL|STAB)\n'
assert a in s; open(p,'w').write(s.replace(a,'case "$leg" in NO-RUNNER-GUARD)\n'))
PY
retag "$dm"; commit "$dm" >/dev/null
case_ mut-runner 0 - "^SUMMARY leg G6 failing checks: 0 refusals: 0" "$dm" G6
mut mut-runner runner-G6

# ---- M-7 cases through preflight (FREEZE.json fixture edited, committed): config sha, kit tree, extra field -> rc 2 FREEZE
for c in cfg kit extra; do
  d=$(wtfrom f-$c "$POS")
  case $c in cfg) k=config_sha256; v="'0'*64" ;; kit) k=kit_tree; v="'1'*40" ;; extra) k=extra; v="'x'" ;; esac
  python3 -c "import json;d=json.load(open('$d/FREEZE.json'));d['$k']=$v;open('$d/FREEZE.json','w').write(json.dumps(d))"
  pre f-$c-edited "! cmp -s $d/FREEZE.json $dp/FREEZE.json"; commit "$d" >/dev/null
done
case_ f-cfg 2 FREEZE "^REFUSE FREEZE freeze_check rc 2: FREEZE config_sha256 differs" "$W/wt-f-cfg/$SUB" H5
case_ f-kit 2 FREEZE "^REFUSE FREEZE freeze_check rc 2: FREEZE kit_tree 1111" "$W/wt-f-kit/$SUB" H5
case_ f-extra 2 FREEZE "^REFUSE FREEZE freeze_check rc 2: FREEZE .* is not a valid FreezeInfo" "$W/wt-f-extra/$SUB" H5

# ---- the premise fix (M-14 (a)): P18-corpus recorded UNRESOLVED -> rc 1; the reverted (old) check passes it (rc 0, wrongly)
d=$(wtfrom prem-unres "$POS"); pr="$d/legs/PREMISES-RESOLVED.txt"
awk -F'\t' -v OFS='\t' '$1=="P18-corpus"{$2="UNRESOLVED"}1' "$pr" > "$pr.n" && mv "$pr.n" "$pr"
pre prem-unres-edited "awk -F'\t' '\$1==\"P18-corpus\"{print \$2}' $pr | grep -qx UNRESOLVED"; commit "$d" >/dev/null
case_ prem-unres 1 - "^FAIL PREMISE P18-corpus status 'UNRESOLVED' is not RESOLVED" "$d" H5
dm=$(wtfrom mut-prem "$(git -C "$d" rev-parse HEAD)"); f="$dm/legs/preflight_leg.sh"
python3 - "$f" <<'PY'
import sys; p=sys.argv[1]; s=open(p).read()
a='[ "$st" = RESOLVED ] || { fail PREMISE'
assert a in s; open(p,'w').write(s.replace(a,'grep -qE "^$P[[:space:]].*RESOLVED" "$pr" || { fail PREMISE'))
PY
retag "$dm"; commit "$dm" >/dev/null
case_ mut-prem 0 - "^ok   PREMISE P18-corpus RESOLVED" "$dm" H5
mut mut-prem prem-unres
# 35(f): a premise line removed; P13 recorded in branch (b); P14 recorded twice
d=$(wtfrom prem-del "$POS"); sed -i '/^P14\t/d' "$d/legs/PREMISES-RESOLVED.txt"; pre prem-del "! grep -q '^P14' $d/legs/PREMISES-RESOLVED.txt"; commit "$d" >/dev/null
case_ 35f 1 - "^FAIL PREMISE P14: 0 lines" "$d" H5
d=$(wtfrom prem-br "$POS"); sed -i -E 's/^(P13\tRESOLVED\t)branch=\(a\)/\1branch=(b)/' "$d/legs/PREMISES-RESOLVED.txt"; pre prem-br "grep -qP '^P13\tRESOLVED\tbranch=\(b\)' $d/legs/PREMISES-RESOLVED.txt"; commit "$d" >/dev/null
case_ prem-branch 1 - "^FAIL PREMISE P13 resolved in 'branch=\(b\)" "$d" H5
d=$(wtfrom prem-dup "$POS"); pr="$d/legs/PREMISES-RESOLVED.txt"; { cat "$pr"; grep -P '^P14\t' "$pr"; } > "$pr.n" && mv "$pr.n" "$pr"
pre prem-dup-two "[ \$(grep -cP '^P14\t' $pr) = 2 ]"; commit "$d" >/dev/null
case_ prem-dup 1 - "^FAIL PREMISE P14: 2 lines" "$d" H5

# ---- 14: (i) preflight altered (R-SELF rc 2); (ii) holdout_check.py's kit-leg line removed (rc 1)
d=$(wtfrom 14i "$POS"); echo "# case 14" >> "$d/legs/preflight_leg.sh"; commit "$d" >/dev/null
case_ 14i 2 R-SELF "^R-SELF legs/preflight_leg.sh blob" "$d" H5
d=$(wtfrom 14ii "$POS"); sed -i '/ legs\/holdout_check\.py legs={H5,G6,E-R,E-A,N0,STAB,COMP}/d' "$d/INSTRUMENTS.txt"
pre 14ii-removed "! grep -q 'legs/holdout_check.py legs={H5,' $d/INSTRUMENTS.txt"; commit "$d" >/dev/null
case_ 14ii 1 - "^FAIL INSTRUMENT legs/holdout_check.py: no INSTRUMENTS.txt line for legs/holdout_check.py covers leg H5" "$d" H5
# ---- pins of the kit-leg table: TRIPLE, KIT-BINARIES (case 2's form: the store is never edited), KIT-DECODED, MODE, REHEARSAL
d=$(wtfrom tri "$POS"); sed -i -E 's/^(# KIT-LEG-TRIPLE config_sha256=)[0-9a-f]{64}/\10000000000000000000000000000000000000000000000000000000000000000/' "$d/INSTRUMENTS.txt"; commit "$d" >/dev/null
case_ triple 1 - "^FAIL TRIPLE live config b95e1df7" "$d" H5
d=$(wtfrom reh "$POS"); sed -i -E 's/(rehearse_sha256=)[0-9a-f]{64}/\11111111111111111111111111111111111111111111111111111111111111111/' "$d/INSTRUMENTS.txt"; commit "$d" >/dev/null
case_ rehearse-sha 1 - "^FAIL TRIPLE rehearse record 'legs/rehearsal/hvb-rehearse-x.json'" "$d" H5
d=$(wtfrom bin "$POS"); sed -i -E 's/^(# KIT-BINARIES sha256=)[0-9a-f]{64}/\12222222222222222222222222222222222222222222222222222222222222222/' "$d/INSTRUMENTS.txt"; commit "$d" >/dev/null
case_ 2 1 - "^FAIL BINARIES .*BINARIES.json absent or not hashing to the KIT-BINARIES line \(2222" "$d" H5
d=$(wtfrom dec "$POS"); sed -i -E 's/^(# KIT-DECODED manifest_sha256=)[0-9a-f]{64}/\13333333333333333333333333333333333333333333333333333333333333333/' "$d/INSTRUMENTS.txt"; commit "$d" >/dev/null
case_ decoded 1 - "^FAIL DECODED decoded tree: '5 e0b69cf6" "$d" H5
d=$(wtfrom mode "$POS"); sed -i -E 's/^[0-9a-f]{64}(  MODE\/MODE\.json)/4444444444444444444444444444444444444444444444444444444444444444\1/' "$d/legs/MODE.sha256"; commit "$d" >/dev/null
case_ mode 1 - "^FAIL MODE legs/MODE.sha256 missing, uncommitted, or the store's MODE/ differs" "$d" H5
d=$(wtfrom kl "$POS"); sed -i -E 's/^(REHEARSED legs\/journal_read\.py .*) PASS$/\1 FAIL/' "$d/legs/rehearsal/KIT-LEGS.txt"; commit "$d" >/dev/null
case_ rehearsal 1 - "^FAIL REHEARSAL legs/journal_read.py [0-9a-f]{40}: evidence status FAIL" "$d" H5
# ---- dispatch: an unknown leg (rc 2 LEG); a declared name with no table (rc 1 TABLE); a runcells2 leg outside this blob's line
case_ leg-unknown 2 LEG "^LEG unknown leg 'QPD-X'" "$dp" QPD-X
case_ leg-notable 1 TABLE "^TABLE leg E-R has no check table" "$dp" E-R
case_ leg-h5r 2 R-SELF "^R-SELF no INSTRUMENTS.txt line .* covers leg H5R" "$dp" H5R

for w in "$W"/wt-*; do git -C "$REPO" worktree remove --force "$w"; done
echo "REHEARSAL I-2 kit-leg cases=$n fails=$fails rc=$([ $fails = 0 ] && echo 0 || echo 1)"
[ "$fails" = 0 ]
