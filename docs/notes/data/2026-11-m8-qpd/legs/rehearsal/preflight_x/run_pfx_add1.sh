#!/usr/bin/env bash
# Rehearsal of I-2 legs/preflight_leg.sh at its kit-leg blob (run 2: run 1's prem-dup input was vacuous -- grep refuses to append
# a file to itself -- so the duplicate is now written through a temp file and checked by a precondition) (DECLARATION-QPD-EXEC M-9, M-7, M-5, M-14; DECLARATION-QPD D-13
# column T: 14(i)(ii), 16, 35(f); M-7's preflight cases absent / config sha edited / kit tree edited / extra field; the premise
# fix; RUNNER-NLP5).  preflight checks commit state, so every case is a mutation COMMITTED in a throwaway detached worktree of
# hven at BASE (D-13 durable-input rule; never pushed; removed at the end).  Mutation cases (guard removed) are marked MUT:
# each must give a DIFFERENT, wrong outcome on the same input, else the rehearsal fails.
# A FREEZE.json fixture is written ONLY inside throwaway worktrees (legs/freeze_write.py on the throwaway commit); the real
# round has none, and the real-tree cases r0-* show the refusal.
# Run 3 (settler ruling C763 task 3; preflight blob 0d742596): the full case set again, plus the runcells2 table (H5R, LANE-NLP5):
# real tree refuses FREEZE only; FREEZE fixture positive controls; fixture edits through the runcells2 table; R-SELF / REHEARSAL
# index / BINARIES (i19 declare line: PIN-INPUT for LANE-NLP5 only) / DECODED / HOLDOUT / roster-derivation cases; mutation cases
# for the runcells2 FREEZE call, the REHEARSAL index's leg filter and the roster-derivation check.  The old `leg-h5r` case
# (rc 2 R-SELF: no table) is replaced by these, since H5R now has a table.
# Run 4 (settler ruling C768 task 3; preflight blob after 0d742596): the full case set again, plus the G6 instrument cases:
# the kit-leg table for G6 also checks legs/runcells_qpd.sh, legs/wall_rerun.sh, legs/g6_run.sh, legs/g6_input_check.py,
# legs/stabe_r4.py and tools/power.py (leg-scoped R-SELF, committed, REHEARSED line): g6i-pos (all six ok; H5 does not list
# them), g6i-noreh / g6i-noline / g6i-edit / g6i-dirty / g6i-evsha (each one FAIL line), and MUT mut-g6i (the G6 list removed:
# g6i-noreh's tree reads failing checks 0) -- compared on the SUMMARY line, since G6's rc is 2 in every fixture (RUNNER).
# Run 5 (KIT RE-PIN, DECLARATION-QPD-EXEC-KITPIN.md; preflight blob f0819552): a parameterised copy of run_pfx.sh (c7e07620, run 4,
# kept unedited as the evidence of runs 1-4) with exactly two changes: KITX = the new export kit-p6b-qpd-1a1a0c1, and case rehearse-sha
# expects the record the new KIT-LEG-TRIPLE names (legs/rehearsal/hvb-rehearse-p6b.json).  The full case set of run 4, every MUT.
# Run 6 (DECLARATION-QPD-EXEC-ADD1 A-9, settler ruling C782; preflight blob 96628634 in run 1, its successor in run 2): a copy of run_pfx_p6b.sh (43a2d7ec, run 5,
# kept unedited as the evidence of run 5) adapted to the tree as it now stands -- FREEZE.json is COMMITTED (M-17 step 8,
# e0f10db33), so (a) the real tree at BASE is the positive control (`r0-*` cases pass where the round is not otherwise blocked;
# freeze_write.py is not called: a FREEZE.json exists), (b) the FREEZE refusals and their mutations run on a throwaway tree with
# FREEZE.json removed (`nofz-*`), (c) RUNNER refusals now read `runner check ...` (no `hvb read`); plus the A-9 cases: H5R's list
# (the checker, ROW-MAP.txt), G6/STAB's list (the checker), and the RUNNER PASS path -- never rehearsable before -- on a FIXTURE
# data root F2 (links to the real venvs/kits/builds/decoded/sources, a read-only COPY of the round store's files, legs/H5 = a copy
# of the scratch kit leg K1, rows/2026-12-qpd-x/H5R/PROD-R = five synthetic .row files) with a FORGED governed-shaped
# legs/runner/RUNNER-NLP5.SOURCE.json committed in a throwaway tree (forge_runner_source.py), its stale / rehearsal-mode /
# uncommitted / real-root / moved-blob refusals, and the guard-removal mutations of each A-9 guard.
# Run 7 = log run_pfx_add1-run3.log (settler ruling C785; preflight blob 8323819a, checker 2c2a92a5 whose verify RE-RUNS the governed
# check): this file edited in place (runs 1-2 = its blob d5fec51a, history).  Every earlier case again; the RUNNER PASS path now on a
# result the CHECKER ITSELF produced (`runner_nlp5_check.py check`, governed defaults) on a fixture data root F2 whose kit leg H5 is
# written by the kit's own writer (legs/rehearsal/runner_nlp5/make_fixture_h5.py: the real build and mode table; five agreeing x101
# .row files) -- the hand-made forged SOURCE of runs 1-2 is kept as a NEGATIVE case on the old fixture F3 (K1 copied as H5, five
# copies of one row): REFUSED (VERIFY-FAIL RERUN); and its guard-removal mutation mut-a9-rerun (the checker's re-run removed, the
# mutant blob declared and REHEARSED in its throwaway tree): the forged record wrongly gives G6 rc 0.
#   HVB_DATA=... TMPDIR=... REH_E0=<a rehearsal-mode SOURCE of the checker> run_pfx_add1.sh BASE WORK
set -uo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd); legs=$(cd "$here/../.." && pwd); round=$(dirname "$legs")
BASE=${1:?base sha}; W=${2:?work}; REPO=$(git -C "$round" rev-parse --show-toplevel); SUB=$(git -C "$round" rev-parse --show-prefix)
PY="$HVB_DATA/venvs/kit-p5/bin/python"; KITX="$HVB_DATA/kits/kit-p6b-qpd-1a1a0c1"
fails=0; n=0; mkdir -p "$W"
echo "REHEARSAL I-2 legs/preflight_leg.sh blob $(git -C "$round" rev-parse "$BASE:${SUB}legs/preflight_leg.sh") checker $(git -C "$round" rev-parse "$BASE:${SUB}legs/runner_nlp5_check.py") driver $(git hash-object "${BASH_SOURCE[0]}") base $BASE utc $(date -u +%Y-%m-%dT%H:%M:%SZ) host $(hostname)"
# a throwaway worktree at the commit with the FULL index but only the round directory's files written (preflight reads nothing
# outside it; no repository config is touched: no sparse-checkout)
wtfrom() { local d="$W/wt-$1"
  { git -C "$REPO" worktree add -q --no-checkout --detach "$d" "$2" && git -C "$d" read-tree HEAD && git -C "$d" checkout -- "$SUB"; } >/dev/null 2>&1 \
    || { echo "cannot make worktree $d"; exit 2; }; echo "$d/$SUB"; }
wt() { wtfrom "$1" "$BASE"; }
commit() { git -C "$1" add -A . >/dev/null && git -C "$1" -c user.name=rehearsal -c user.email=rehearsal@localhost commit -q -m "rehearsal mutation (never pushed)" && git -C "$1" rev-parse HEAD; }
pre() { if eval "$2"; then echo "  PRECONDITION ok $1"; else echo "  PRECONDITION-FAIL $1: $2"; fails=$((fails+1)); fi; }
declare -A RC SUM
case_() {  # case_ ID RC TOKEN REGEX DIR LEG
  local id=$1 erc=$2 etok=$3 rx=$4 d=$5 lg=$6; n=$((n+1))
  local out; out=$(bash "$d/legs/preflight_leg.sh" "$lg" 2>&1); local rc=$?; RC[$id]=$rc; SUM[$id]=$(echo "$out" | grep '^SUMMARY' | tail -1)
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
# ---- r0: the real tree at BASE, FREEZE.json committed (M-17 step 8): the positive control; G6 refused on RUNNER only
d0=$(wt r0)
pre r0-freeze "[ -f $d0/FREEZE.json ] && git -C $d0 ls-files --error-unmatch FREEZE.json >/dev/null 2>&1"
case_ r0-H5 0 - "^SUMMARY leg H5 failing checks: 0 refusals: 0" "$d0" H5
case_ r0-ER 0 - "^ok   FREEZE FREEZE-OK" "$d0" ER
case_ r0-G6 2 RUNNER "^REFUSE RUNNER runner check rc x: RUNNER legs/runner/RUNNER-NLP5.SOURCE.json missing or not committed at HEAD" "$d0" G6
r0out=$(bash "$d0/legs/preflight_leg.sh" G6 2>&1); pre r0-G6-only-runner "printf '%s\\n' \"\$r0out\" | grep -qx 'SUMMARY leg G6 failing checks: 0 refusals: 1'"
# ---- nofz: FREEZE.json removed in a throwaway tree: every governed kit leg is refused (M-7)
dn=$(wt nofz); git -C "$dn" rm -q FREEZE.json >/dev/null; commit "$dn" >/dev/null; NOFZ=$(git -C "$dn" rev-parse HEAD)
pre nofz-absent "[ ! -e $dn/FREEZE.json ]"
case_ nofz-H5 2 FREEZE "^REFUSE FREEZE freeze_check rc 2: FREEZE .*FREEZE.json is absent" "$dn" H5
case_ nofz-ER 2 FREEZE "^REFUSE FREEZE freeze_check rc 2" "$dn" ER
case_ nofz-G6 2 "FREEZE,RUNNER" "^REFUSE RUNNER runner check rc x: RUNNER legs/runner/RUNNER-NLP5.SOURCE.json missing" "$dn" G6
nzout=$(bash "$dn/legs/preflight_leg.sh" H5 2>&1); pre nofz-only-freeze "printf '%s\\n' \"\$nzout\" | grep -qx 'SUMMARY leg H5 failing checks: 0 refusals: 1'"
# MUT-freeze: the FREEZE call removed (replaced by an ok line) -> the unfrozen tree passes H5 (rc 0, wrongly)
dm=$(wtfrom mut-freeze "$NOFZ"); f="$dm/legs/preflight_leg.sh"
python3 - "$f" <<'PY'
import sys; p=sys.argv[1]; s=open(p).read()
a='out=$(PYTHONPATH="$KITX" "$PY" "$legs/freeze_check.py" "$rtoml" 2>&1); zrc=$?'
assert a in s; open(p,'w').write(s.replace(a,'out="FREEZE-OK (guard removed)"; zrc=0'))
PY
retag "$dm"; commit "$dm" >/dev/null
case_ mut-freeze 0 - "^ok   FREEZE FREEZE-OK \(guard removed\)" "$dm" H5
mut mut-freeze nofz-H5

# ---- pos: the real (frozen) tree at BASE is the positive control from here on (16)
dp=$d0; POS=$BASE
case_ pos-H5 0 - "^SUMMARY leg H5 failing checks: 0 refusals: 0" "$dp" H5
case_ pos-ER 0 - "^ok   FREEZE FREEZE-OK" "$dp" ER
case_ pos-N0QP 0 - "^ok   PLAN leg N0-QP plans [0-9]+ cells, arms Q0,QP" "$dp" N0-QP
# RUNNER (M-5 / A-9): G6 -> rc 2 RUNNER (no recorded runner-check result exists); NUL also FAIL PLAN (K unbound)
case_ runner-G6 2 RUNNER "^REFUSE RUNNER runner check rc x: RUNNER legs/runner/RUNNER-NLP5.SOURCE.json missing or not committed" "$dp" G6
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
case_ rehearse-sha 1 - "^FAIL TRIPLE rehearse record 'legs/rehearsal/hvb-rehearse-p6b.json'" "$d" H5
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

# ================= the runcells2 table (H5R, LANE-NLP5) =================
case_ nofz-H5R 2 FREEZE "^REFUSE FREEZE freeze_check rc 2: FREEZE .*FREEZE.json is absent" "$dn" H5R
case_ nofz-LANE 2 FREEZE "^REFUSE FREEZE freeze_check rc 2: FREEZE .*FREEZE.json is absent" "$dn" LANE-NLP5
for L in H5R LANE-NLP5; do o=$(bash "$dn/legs/preflight_leg.sh" $L 2>&1); pre "nofz-$L-only-freeze" "printf '%s\\n' \"\$o\" | grep -qx 'SUMMARY leg $L failing checks: 0 refusals: 1'"; done
dm=$(wtfrom mut-freeze-rc "$NOFZ"); f="$dm/legs/preflight_leg.sh"
python3 - "$f" <<'PY'
import sys; p=sys.argv[1]; s=open(p).read()
a='fz=$(PYTHONPATH="$KITX" "$PY" "$legs/freeze_check.py" "$rtoml" 2>&1); fzrc=$?'
assert s.count(a) == 1; open(p,'w').write(s.replace(a,'fz="FREEZE-OK (guard removed)"; fzrc=0'))
PY
retag "$dm"; commit "$dm" >/dev/null
case_ mut-freeze-rc 0 - "^ok   FREEZE FREEZE-OK \(guard removed\)" "$dm" H5R
mut mut-freeze-rc nofz-H5R
case_ pos-H5R 0 - "^SUMMARY leg H5R failing checks: 0 refusals: 0" "$dp" H5R
case_ pos-LANE 0 - "^SUMMARY leg LANE-NLP5 failing checks: 0 refusals: 0" "$dp" LANE-NLP5
case_ rc-f-cfg 2 FREEZE "^REFUSE FREEZE freeze_check rc 2: FREEZE config_sha256 differs" "$W/wt-f-cfg/$SUB" H5R
case_ rc-f-kit 2 FREEZE "^REFUSE FREEZE freeze_check rc 2: FREEZE kit_tree 1111" "$W/wt-f-kit/$SUB" LANE-NLP5
case_ rc-f-extra 2 FREEZE "^REFUSE FREEZE freeze_check rc 2: FREEZE .* is not a valid FreezeInfo" "$W/wt-f-extra/$SUB" LANE-NLP5
# 14 on the runcells2 table: (i) runcells_qpd.sh altered; (ii) nlp5_lane_check.py's line removed
d=$(wtfrom rc14i "$POS"); echo "# case 14" >> "$d/legs/runcells_qpd.sh"; commit "$d" >/dev/null
case_ rc-14i 1 - "^FAIL INSTRUMENT legs/runcells_qpd.sh: legs/runcells_qpd.sh blob [0-9a-f]{40} != 1c3f8e91" "$d" H5R
d=$(wtfrom rc14ii "$POS"); sed -i '/ legs\/nlp5_lane_check\.py legs={LANE-NLP5}/d' "$d/INSTRUMENTS.txt"
pre rc14ii-removed "! grep -q 'legs/nlp5_lane_check.py legs=' $d/INSTRUMENTS.txt"; commit "$d" >/dev/null
case_ rc-14ii 1 - "^FAIL INSTRUMENT legs/nlp5_lane_check.py: INSTRUMENTS.txt has no blob line for legs/nlp5_lane_check.py" "$d" LANE-NLP5
# REHEARSAL index: LANE-NLP5's holdout_check line removed -> rc 1 (H5R's line does not serve LANE-NLP5); MUT: leg filter removed
d=$(wtfrom rcidx "$POS"); sed -i '/^REHEARSED legs\/holdout_check\.py .* PASS LANE-NLP5$/d' "$d/legs/rehearsal/RUNCELLS-LEGS.txt"
pre rcidx-removed "! grep -q 'holdout_check.py .* PASS LANE-NLP5\$' $d/legs/rehearsal/RUNCELLS-LEGS.txt && grep -q 'holdout_check.py .* PASS H5R\$' $d/legs/rehearsal/RUNCELLS-LEGS.txt"; commit "$d" >/dev/null
case_ rc-idx-leg 1 - "^FAIL REHEARSAL legs/holdout_check.py: no REHEARSED line for leg LANE-NLP5" "$d" LANE-NLP5
dm=$(wtfrom mut-idx "$(git -C "$d" rev-parse HEAD)"); f="$dm/legs/preflight_leg.sh"
python3 - "$f" <<'PY'
import sys; p=sys.argv[1]; s=open(p).read()
a="awk -v L=\"$leg\" '{n=split($7, a, \",\"); for (i=1; i<=n; i++) if (a[i]==L) print}'"
assert s.count(a) == 1; open(p,'w').write(s.replace(a, "cat"))
PY
retag "$dm"; commit "$dm" >/dev/null
case_ mut-idx 0 - "^SUMMARY leg LANE-NLP5 failing checks: 0 refusals: 0" "$dm" LANE-NLP5
mut mut-idx rc-idx-leg
d=$(wtfrom rcst "$POS"); sed -i -E 's/^(REHEARSED legs\/runcells_qpd\.sh .*) PASS (H5R,LANE-NLP5)$/\1 FAIL \2/' "$d/legs/rehearsal/RUNCELLS-LEGS.txt"; commit "$d" >/dev/null
case_ rc-idx-status 1 - "^FAIL REHEARSAL legs/runcells_qpd.sh [0-9a-f]{40}: evidence status FAIL" "$d" H5R
# roster: an edited roster whose INSTRUMENTS line is re-pinned passes R-SELF but not the derivation -> rc 1; MUT: derivation removed
d=$(wtfrom rcros "$POS"); r="$d/legs/lane_nlp5/tasks_lane_nlp5_h0.tsv"
sed -i 's/^SAWPATH__NLP-46__sqp-qn__H0\tSAWPATH\tsqp-qn/SAWPATH__NLP-46__default__H0\tSAWPATH\tdefault/' "$r"; nb=$(git hash-object "$r")
sed -i -E "s/[0-9a-f]{40} legs\/lane_nlp5\/tasks_lane_nlp5_h0\.tsv legs=/$nb legs\/lane_nlp5\/tasks_lane_nlp5_h0.tsv legs=/" "$d/INSTRUMENTS.txt"
pre rcros-edited "grep -qP '^SAWPATH__NLP-46__default__H0\t' $r && grep -q '$nb legs/lane_nlp5/tasks_lane_nlp5_h0.tsv' $d/INSTRUMENTS.txt"; commit "$d" >/dev/null
case_ rc-roster 1 - "^FAIL COMMITTED legs/lane_nlp5/tasks_lane_nlp5_h0.tsv differs from derive_h0_roster.sh's output" "$d" LANE-NLP5
dm=$(wtfrom mut-ros "$(git -C "$d" rev-parse HEAD)"); f="$dm/legs/preflight_leg.sh"
python3 - "$f" <<'PY'
import sys; p=sys.argv[1]; s=open(p).read()
a='cmp -s "$round/legs/lane_nlp5/tasks_lane_nlp5_h0.tsv" <(bash "$round/legs/lane_nlp5/derive_h0_roster.sh" 2>/dev/null)'
assert s.count(a) == 1; open(p,'w').write(s.replace(a, 'true'))
PY
retag "$dm"; commit "$dm" >/dev/null
case_ mut-ros 0 - "^SUMMARY leg LANE-NLP5 failing checks: 0 refusals: 0" "$dm" LANE-NLP5
mut mut-ros rc-roster
# BINARIES: the i19 QB declare line deleted -> LANE-NLP5 rc 2 PIN-INPUT, H5R (corpus lane only) unaffected rc 0
d=$(wtfrom rcbin "$POS"); sed -i '/^declare\tarm=QB\tlane=i19\t/d' "$d/legs/lbuild/BINARIES-extra.txt"
pre rcbin-deleted "! grep -qP '^declare\tarm=QB\tlane=i19\t' $d/legs/lbuild/BINARIES-extra.txt"; commit "$d" >/dev/null
case_ rc-bin-i19-lane 2 PIN-INPUT "^REFUSE BINARIES declare arm=QB lane=i19 line count 0" "$d" LANE-NLP5
case_ rc-bin-i19-h5r 0 - "^SUMMARY leg H5R failing checks: 0 refusals: 0" "$d" H5R
d=$(wtfrom rckb "$POS"); sed -i -E 's/^(# KIT-BINARIES sha256=)[0-9a-f]{64}/\12222222222222222222222222222222222222222222222222222222222222222/' "$d/INSTRUMENTS.txt"; commit "$d" >/dev/null
case_ rc-kitbin 1 - "^FAIL BINARIES .*BINARIES.json absent or not hashing to the KIT-BINARIES line \(2222" "$d" H5R
d=$(wtfrom rcdec "$POS"); sed -i -E 's/^(# KIT-DECODED manifest_sha256=)[0-9a-f]{64}/\13333333333333333333333333333333333333333333333333333333333333333/' "$d/INSTRUMENTS.txt"; commit "$d" >/dev/null
case_ rc-decoded 1 - "^FAIL DECODED .*cutest.MANIFEST.sha256 absent or not hashing to the KIT-DECODED line \(3333" "$d" LANE-NLP5
# HOLDOUT: an H5R roster line naming a HOLDOUT problem (hs001; tasks_nlp5_x.tsv edited in the throwaway tree)
d=$(wtfrom rchold "$POS"); sed -i -E 's/^ACOPP118__NLP-46__default__x101\tACOPP118\t/ACOPP118__NLP-46__default__x101\ths001\t/' "$d/tools/tasks_nlp5_x.tsv"
pre rchold-edited "grep -qP '^ACOPP118__NLP-46__default__x101\ths001\t' $d/tools/tasks_nlp5_x.tsv"; commit "$d" >/dev/null
case_ rc-holdout 1 - "^FAIL HOLDOUT I-26 rc 2" "$d" H5R

# ---- run 4 (C768 task 3): G6's runcells2 and gate instruments in the kit-leg table
mutsum() {  # mutsum ID GUARDED_ID: the guard-removed variant must not reproduce the guarded case's SUMMARY line
  if [ -n "${SUM[$1]:-}" ] && [ "${SUM[$1]}" != "${SUM[$2]:-x}" ]; then echo "MUT $1 PASS: guard removed '${SUM[$1]}' != guarded '${SUM[$2]}'"
  else echo "MUT $1 FAIL: guard removed '${SUM[$1]:-}' == guarded '${SUM[$2]:-}' (the guard does not bind) -- STOP"; fails=$((fails+1)); fi
}
G6I="legs/runcells_qpd.sh legs/wall_rerun.sh legs/g6_run.sh legs/g6_input_check.py legs/stabe_r4.py tools/power.py"
case_ g6i-pos 2 RUNNER "^SUMMARY leg G6 failing checks: 0 refusals: 1" "$dp" G6
g6out=$(bash "$dp/legs/preflight_leg.sh" G6 2>&1); h5out=$(bash "$dp/legs/preflight_leg.sh" H5 2>&1)
for f in $G6I; do
  pre "g6i-instr-$f" "printf '%s\n' \"\$g6out\" | grep -qE '^ok   INSTRUMENT $f [0-9a-f]{40} \(the line for leg G6\)'"
  pre "g6i-reh-$f" "printf '%s\n' \"\$g6out\" | grep -qE '^ok   REHEARSAL $f [0-9a-f]{40} legs/rehearsal/.* PASS'"
  pre "g6i-h5-$f" "! printf '%s\n' \"\$h5out\" | grep -qF ' $f '"
done
d=$(wtfrom g6i-noreh "$POS"); sed -i '/^REHEARSED tools\/power\.py /d' "$d/legs/rehearsal/KIT-LEGS.txt"
pre g6i-noreh-deleted "! grep -q '^REHEARSED tools/power.py ' $d/legs/rehearsal/KIT-LEGS.txt"; commit "$d" >/dev/null; DNOREH=$d
case_ g6i-noreh 2 RUNNER "^FAIL REHEARSAL tools/power.py: no REHEARSED line at its current blob" "$d" G6
d=$(wtfrom g6i-noline "$POS"); sed -i '/ tools\/power\.py legs={G6} /d' "$d/INSTRUMENTS.txt"
pre g6i-noline-deleted "! grep -q ' tools/power.py legs=' $d/INSTRUMENTS.txt"; commit "$d" >/dev/null
case_ g6i-noline 2 RUNNER "^FAIL INSTRUMENT tools/power.py: INSTRUMENTS.txt has no blob line for tools/power.py" "$d" G6
d=$(wtfrom g6i-edit "$POS"); echo "# rehearsal g6i-edit: one appended comment line" >> "$d/legs/g6_input_check.py"; commit "$d" >/dev/null
case_ g6i-edit 2 RUNNER "^FAIL INSTRUMENT legs/g6_input_check.py: legs/g6_input_check.py blob [0-9a-f]{40} != [0-9a-f]{40}, the INSTRUMENTS.txt line for leg G6" "$d" G6
d=$(wtfrom g6i-dirty "$POS"); echo "# rehearsal g6i-dirty: uncommitted" >> "$d/legs/wall_rerun.sh"
case_ g6i-dirty 2 RUNNER "^FAIL INSTRUMENT legs/wall_rerun.sh missing, or its working-tree blob differs from HEAD" "$d" G6
d=$(wtfrom g6i-evsha "$POS"); sed -i -E 's/^(REHEARSED legs\/g6_run\.sh [0-9a-f]{40} \S+ )[0-9a-f]{64}/\14444444444444444444444444444444444444444444444444444444444444444/' "$d/legs/rehearsal/KIT-LEGS.txt"
pre g6i-evsha-edited "grep -qE '^REHEARSED legs/g6_run.sh [0-9a-f]{40} \S+ 4{64} PASS' $d/legs/rehearsal/KIT-LEGS.txt"; commit "$d" >/dev/null
case_ g6i-evsha 2 RUNNER "^FAIL REHEARSAL legs/g6_run.sh: evidence .* not hashing to 4444" "$d" G6
dm=$(wtfrom mut-g6i "$(git -C "$DNOREH" rev-parse HEAD)"); f="$dm/legs/preflight_leg.sh"
python3 - "$f" <<'PY'
import sys; p=sys.argv[1]; s=open(p).read()
a='case "$rleg" in G6) KINSTR="$KINSTR legs/runcells_qpd.sh'
assert s.count(a) == 1; open(p,'w').write(s.replace(a,'case "$rleg" in NO-G6-LIST) KINSTR="$KINSTR legs/runcells_qpd.sh'))
PY
retag "$dm"; commit "$dm" >/dev/null
case_ mut-g6i 2 RUNNER "^SUMMARY leg G6 failing checks: 0 refusals: 1" "$dm" G6
mutsum mut-g6i g6i-noreh

# ================= ADD1 A-9 =================
CK=legs/runner_nlp5_check.py
# H5R lists the checker (REHEARSED for H5R) and ROW-MAP.txt; LANE-NLP5 does not; G6 and STAB list the checker; H5 does not
h5rout=$(bash "$dp/legs/preflight_leg.sh" H5R 2>&1); laneout=$(bash "$dp/legs/preflight_leg.sh" LANE-NLP5 2>&1)
stabout=$(bash "$dp/legs/preflight_leg.sh" STAB 2>&1)
pre a9-h5r-checker "printf '%s\n' \"\$h5rout\" | grep -qE '^ok   INSTRUMENT $CK [0-9a-f]{40} \(the line for leg H5R\)'"
pre a9-h5r-reh "printf '%s\n' \"\$h5rout\" | grep -qE '^ok   REHEARSAL $CK [0-9a-f]{40} legs/rehearsal/runner_nlp5/rehearse_runner_nlp5-run[0-9]+\.log PASS \(H5R\)'"
pre a9-h5r-rowmap "printf '%s\n' \"\$h5rout\" | grep -qE '^ok   INSTRUMENT legs/ROW-MAP.txt 83e7e06085bbd0e39d2b31cadbc3f27d2d48e8c3 \(the line for leg H5R\)'"
pre a9-lane-not "! printf '%s\n' \"\$laneout\" | grep -qE 'runner_nlp5_check|ROW-MAP'"
pre a9-g6-checker "printf '%s\n' \"\$g6out\" | grep -qE '^ok   INSTRUMENT $CK [0-9a-f]{40} \(the line for leg G6\)' && printf '%s\n' \"\$g6out\" | grep -qE '^ok   REHEARSAL $CK [0-9a-f]{40} legs/rehearsal/runner_nlp5/.* PASS$'"
pre a9-stab-checker "printf '%s\n' \"\$stabout\" | grep -qE '^ok   INSTRUMENT $CK [0-9a-f]{40} \(the line for leg STAB\)'"
pre a9-h5-not "! printf '%s\n' \"\$h5out\" | grep -q runner_nlp5_check"
pre a9-no-hvb-read "! grep -q 'hvb read' <(grep -v '^#' $dp/legs/preflight_leg.sh)"
d=$(wtfrom a9-rowmap "$POS"); echo "# rehearsal a9-rowmap: one appended comment line" >> "$d/legs/ROW-MAP.txt"; commit "$d" >/dev/null
case_ a9-rowmap 1 - "^FAIL INSTRUMENT legs/ROW-MAP.txt: legs/ROW-MAP.txt blob [0-9a-f]{40} != 83e7e06085bbd0e39d2b31cadbc3f27d2d48e8c3" "$d" H5R
d=$(wtfrom a9-h5r-noreh "$POS"); sed -i '/^REHEARSED legs\/runner_nlp5_check\.py .* PASS H5R$/d' "$d/legs/rehearsal/RUNCELLS-LEGS.txt"
pre a9-h5r-noreh-deleted "! grep -q '^REHEARSED legs/runner_nlp5_check.py .* H5R\$' $d/legs/rehearsal/RUNCELLS-LEGS.txt"; commit "$d" >/dev/null; DH=$d
case_ a9-h5r-noreh 1 - "^FAIL REHEARSAL legs/runner_nlp5_check.py: no REHEARSED line for leg H5R" "$d" H5R
dm=$(wtfrom mut-a9-rinstr "$(git -C "$DH" rev-parse HEAD)"); f="$dm/legs/preflight_leg.sh"
python3 - "$f" <<'PY'
import sys; p=sys.argv[1]; s=open(p).read()
a='[ "$leg" = H5R ] && { RINSTR="$RINSTR legs/runner_nlp5_check.py"; RDATA_SELF="legs/ROW-MAP.txt"; }\n'
assert s.count(a) == 1; open(p,'w').write(s.replace(a, ''))
PY
retag "$dm"; commit "$dm" >/dev/null
case_ mut-a9-rinstr 0 - "^SUMMARY leg H5R failing checks: 0 refusals: 0" "$dm" H5R
mut mut-a9-rinstr a9-h5r-noreh
d=$(wtfrom a9-g6-noreh "$POS"); sed -i '/^REHEARSED legs\/runner_nlp5_check\.py .* PASS$/d' "$d/legs/rehearsal/KIT-LEGS.txt"
pre a9-g6-noreh-deleted "! grep -qE '^REHEARSED legs/runner_nlp5_check.py .* PASS\$' $d/legs/rehearsal/KIT-LEGS.txt"; commit "$d" >/dev/null; DG=$d
case_ a9-g6-noreh 2 RUNNER "^FAIL REHEARSAL legs/runner_nlp5_check.py: no REHEARSED line at its current blob" "$d" G6
dm=$(wtfrom mut-a9-kinstr "$(git -C "$DG" rev-parse HEAD)"); f="$dm/legs/preflight_leg.sh"
python3 - "$f" <<'PY'
import sys; p=sys.argv[1]; s=open(p).read()
a='case "$rleg" in G6|STAB) KINSTR="$KINSTR legs/runner_nlp5_check.py" ;; esac\n'
assert s.count(a) == 1; open(p,'w').write(s.replace(a, ''))
PY
retag "$dm"; commit "$dm" >/dev/null
case_ mut-a9-kinstr 2 RUNNER "^SUMMARY leg G6 failing checks: 0 refusals: 1" "$dm" G6
mutsum mut-a9-kinstr a9-g6-noreh
# ---- the RUNNER PASS path on the fixture data root F2 (synthetic, never evidence; the round store is only READ, by cp -a): the kit
# leg H5 and the H5R sub-run written by make_fixture_h5.py; the committed SOURCE produced by the tree's own checker (governed defaults)
F2="$W/F2"; rm -rf "$F2"; mkdir -p "$F2/stores"
for x in venvs kits builds decoded sources; do ln -s "/home/ghecht/hvb-data/$x" "$F2/$x"; done
cp -a "$HVB_DATA/stores/2026-12-qpd-x" "$F2/stores/"; chmod -R u+w "$F2/stores"
K1="$HVB_DATA/tmp/qpd-x-add1/data/stores/2026-12-qpd-add1/legs/K1"; I25SRC="$HVB_DATA/tmp/qpd-x-add1/i25/PROD-R"
(cd "$W" && HVB_DATA="$F2" TMPDIR="$W" "$F2/venvs/kit-p5/bin/python" "$legs/rehearsal/runner_nlp5/make_fixture_h5.py" "$round" "$K1" "$I25SRC" 2>&1 | grep '^FIXTURE' | cut -c1-220)
rows="$F2/rows/2026-12-qpd-x/H5R/PROD-R"
pre F2-store-copy "cmp -s $F2/stores/2026-12-qpd-x/BINARIES.json $HVB_DATA/stores/2026-12-qpd-x/BINARIES.json && [ ! -e $HVB_DATA/stores/2026-12-qpd-x/legs ] && [ \$(ls $rows/*.row | wc -l) = 5 ] && [ -f $F2/stores/2026-12-qpd-x/legs/H5/MANIFEST.json ]"
produce() {  # produce TREE: the tree's own checker writes legs/runner/RUNNER-NLP5.SOURCE.json on F2 (governed defaults), committed
  local d=$1; mkdir -p "$d/legs/runner"
  (cd "$W" && env -u PYTHONPATH HVB_DATA="$F2" TMPDIR="$W" MKL_NUM_THREADS=1 OMP_NUM_THREADS=1 "$F2/venvs/kit-p5/bin/python" "$d/legs/runner_nlp5_check.py" check --out "$d/legs/runner/RUNNER-NLP5.SOURCE.json" 2>&1 | grep -E '^(EXCLUDED|SAME|RESULT)' | cut -c1-200)
  commit "$d" >/dev/null
}
forge() {  # forge ROOT TREE [overrides]: a HAND-MADE governed-shaped SOURCE (forge_runner_source.py) bound to ROOT's inputs, committed
  local F=$1 d=$2; shift 2
  (cd "$W" && HVB_DATA="$F" TMPDIR="$W" "$F/venvs/kit-p5/bin/python" "$here/forge_runner_source.py" "$d" "$d/legs/runner/RUNNER-NLP5.SOURCE.json" "$@" | tail -1 | cut -c1-200)
  commit "$d" >/dev/null
}
d=$(wtfrom a9-pass "$POS"); produce "$d"; A9P=$(git -C "$d" rev-parse HEAD); DP9=$d
pre a9-pass-produced "grep -q '\"mode\": \"governed\"' $d/legs/runner/RUNNER-NLP5.SOURCE.json && grep -q '\"compared_cells\": 3' $d/legs/runner/RUNNER-NLP5.SOURCE.json && ! grep -q FORGED $d/legs/runner/RUNNER-NLP5.SOURCE.json"
pre a9-pass-committed "git -C $d ls-files --error-unmatch legs/runner/RUNNER-NLP5.SOURCE.json >/dev/null 2>&1"
pre a9-pass-verify-reruns "grep -q 'RERUN the governed check' $d/legs/runner_nlp5_check.py"
HVB_DATA="$F2" case_ a9-pass-G6 0 - "^ok   RUNNER runner_nlp5_check verify rc 0: RUNNER-VERIFY ok .*/legs/runner/RUNNER-NLP5\.SOURCE\.json sha256=[0-9a-f]{64}: governed, rc 0, re-run rc 0" "$d" G6
HVB_DATA="$F2" case_ a9-pass-H5 0 - "^SUMMARY leg H5 failing checks: 0 refusals: 0" "$d" H5
HVB_DATA="$F2" case_ a9-pass-NUL 1 - "^ok   RUNNER runner_nlp5_check verify rc 0" "$d" NUL
rf="$rows/ACOPP118__NLP-46__default__x101.row"; cp "$rf" "$W/keep.row"
sed -i 's/^side.qp_minor_iters=482$/side.qp_minor_iters=483/' "$rf"; pre a9-stale-edited "! cmp -s $rf $W/keep.row"
HVB_DATA="$F2" case_ a9-stale 2 RUNNER "^REFUSE RUNNER runner check rc 2: VERIFY-FAIL STALE the inputs on disk differ from the recorded hashes \(i25\)" "$d" G6
dm=$(wtfrom mut-a9-verify "$A9P"); f="$dm/legs/preflight_leg.sh"
python3 - "$f" <<'PY'
import sys; p=sys.argv[1]; s=open(p).read()
a='out=$(cd "$work" && PYTHONPATH="$KITX" "$PY" "$legs/runner_nlp5_check.py" verify "$round/$rsrc" 2>&1); urc=$?'
assert s.count(a) == 1; open(p,'w').write(s.replace(a, 'out="RUNNER-VERIFY ok (guard removed)"; urc=0'))
PY
retag "$dm"; commit "$dm" >/dev/null
HVB_DATA="$F2" case_ mut-a9-verify 0 - "^ok   RUNNER runner_nlp5_check verify rc 0: RUNNER-VERIFY ok \(guard removed\)" "$dm" G6
mut mut-a9-verify a9-stale
cp "$W/keep.row" "$rf"; pre a9-stale-restored "cmp -s $rf $W/keep.row"
HVB_DATA="$F2" case_ a9-pass-again 0 - "^ok   RUNNER runner_nlp5_check verify rc 0" "$DP9" G6
d=$(wtfrom a9-rehmode "$POS"); mkdir -p "$d/legs/runner"; cp "${REH_E0:?REH_E0}" "$d/legs/runner/RUNNER-NLP5.SOURCE.json"; commit "$d" >/dev/null
pre a9-rehmode-src "grep -q '\"mode\": \"rehearsal\"' $d/legs/runner/RUNNER-NLP5.SOURCE.json"
HVB_DATA="$F2" case_ a9-rehmode 2 RUNNER "^REFUSE RUNNER runner check rc 2: VERIFY-FAIL MODE the result is mode 'rehearsal'" "$d" G6
d=$(wtfrom a9-forged-reh "$POS"); forge "$F2" "$d" 'values.mode="rehearsal"'
HVB_DATA="$F2" case_ a9-forged-reh 2 RUNNER "^REFUSE RUNNER runner check rc 2: VERIFY-FAIL MODE" "$d" G6
d=$(wtfrom a9-uncommitted "$A9P"); echo " " >> "$d/legs/runner/RUNNER-NLP5.SOURCE.json"
HVB_DATA="$F2" case_ a9-uncommitted 2 RUNNER "^REFUSE RUNNER runner check rc x: RUNNER legs/runner/RUNNER-NLP5.SOURCE.json missing or not committed" "$d" G6
case_ a9-realroot 2 RUNNER "^REFUSE RUNNER runner check rc 2: VERIFY-FAIL LOCATION" "$DP9" G6
d=$(wtfrom a9-blob "$A9P"); echo "# rehearsal a9-blob: the checker edited after the record" >> "$d/$CK"; nb=$(git hash-object "$d/$CK")
sed -i -E "s/[0-9a-f]{40} legs\/runner_nlp5_check\.py legs=\{RUNNER-NLP5,H5R,G6,STAB\}/$nb legs\/runner_nlp5_check.py legs={RUNNER-NLP5,H5R,G6,STAB}/" "$d/INSTRUMENTS.txt"
pre a9-blob-repointed "grep -q '$nb legs/runner_nlp5_check.py' $d/INSTRUMENTS.txt"; commit "$d" >/dev/null
HVB_DATA="$F2" case_ a9-blob 2 RUNNER "^REFUSE RUNNER runner check rc 2: VERIFY-FAIL BLOB the recorded instrument / core blob is not the live one" "$d" G6
# ---- the reviewed forgery, now a NEGATIVE case: a hand-made governed-shaped SOURCE over the OLD fixture F3 (legs/H5 = a copy of K1,
# five copies of the ACOPP30 .row, a 4-line RUN.prov); every recorded hash matches F3, so only verify's re-run can refuse it
F3="$W/F3"; rm -rf "$F3"; mkdir -p "$F3/stores"
for x in venvs kits builds decoded sources; do ln -s "/home/ghecht/hvb-data/$x" "$F3/$x"; done
cp -a "$HVB_DATA/stores/2026-12-qpd-x" "$F3/stores/"; mkdir -p "$F3/stores/2026-12-qpd-x/legs"; cp -a "$K1" "$F3/stores/2026-12-qpd-x/legs/H5"; chmod -R u+w "$F3/stores"
rows3="$F3/rows/2026-12-qpd-x/H5R/PROD-R"; mkdir -p "$rows3"
awk -F'\t' '$1 ~ /__x101$/' "$round/tools/tasks_nlp5_x.tsv" > "$rows3/tasks.tsv"
for t in $(cut -f1 "$rows3/tasks.tsv"); do cp "$I25SRC/ACOPP30__default__H0.row" "$rows3/$t.row"; echo "     1.0s done $t rc=0" >> "$rows3/runcells2.log"; done
printf 'format=qpd-run-prov/1\nleg=H5R\nrun=h5r\nnote=FIXTURE (synthetic, never evidence)\n' > "$rows3/RUN.prov"
d=$(wtfrom a9-forged "$POS"); mkdir -p "$d/legs/runner"; forge "$F3" "$d"
pre a9-forged-src "grep -q FORGED $d/legs/runner/RUNNER-NLP5.SOURCE.json"
HVB_DATA="$F3" case_ a9-forged 2 RUNNER "^REFUSE RUNNER runner check rc 2: VERIFY-FAIL RERUN the governed check re-run on the live declared inputs gives rc 2" "$d" G6
dm=$(wtfrom mut-a9-rerun "$POS"); f="$dm/$CK"
python3 - "$f" <<'PY'
import sys; p=sys.argv[1]; s=open(p).read()
a='    rc2, counts2, lines2, tok2, values2, inputs2, cfg2 = evaluate(GOVERNED, rows, hvb_data, info["kit_root"])\n'
assert s.count(a) == 1; open(p,'w').write(s.replace(a, '    return bad\n' + a))
PY
nb=$(git hash-object "$f"); ob=$(git -C "$round" rev-parse "$POS:${SUB}$CK")
sed -i -E "s/$ob legs\/runner_nlp5_check\.py legs=\{RUNNER-NLP5,H5R,G6,STAB\}/$nb legs\/runner_nlp5_check.py legs={RUNNER-NLP5,H5R,G6,STAB}/" "$dm/INSTRUMENTS.txt"
rl=$(grep -E "^REHEARSED $CK $ob " "$dm/legs/rehearsal/KIT-LEGS.txt" | tail -1); echo "${rl/$ob/$nb}" >> "$dm/legs/rehearsal/KIT-LEGS.txt"
pre mut-a9-rerun-declared "grep -q '$nb legs/runner_nlp5_check.py' $dm/INSTRUMENTS.txt && grep -q '^REHEARSED $CK $nb ' $dm/legs/rehearsal/KIT-LEGS.txt"
commit "$dm" >/dev/null; mkdir -p "$dm/legs/runner"; forge "$F3" "$dm"
HVB_DATA="$F3" case_ mut-a9-rerun 0 - "^ok   RUNNER runner_nlp5_check verify rc 0" "$dm" G6
mut mut-a9-rerun a9-forged
chmod -R u+w "$F2/stores" "$F3/stores"; rm -rf "$F2" "$F3"

for w in "$W"/wt-*; do git -C "$REPO" worktree remove --force "$w"; done
echo "REHEARSAL I-2 kit-leg cases=$n fails=$fails rc=$([ $fails = 0 ] && echo 0 || echo 1)"
[ "$fails" = 0 ]
