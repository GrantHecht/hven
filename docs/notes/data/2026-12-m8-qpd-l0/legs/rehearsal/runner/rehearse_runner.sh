#!/usr/bin/env bash
# Rehearsal of legs/run_l0.sh's C807 paths (L0-10 runner side, L0-11, L0-12, L0-13, L0-14).  Synthetic, never evidence.
#
#   rehearse_runner.sh <scratch-dir>
#
# Sources legs/run_l0.sh (which then defines its functions without running main), points its state dir, log, A-1 records,
# store and rows dir at <scratch-dir>/<case>/, replaces box-lane by a stub (hvb_stub.py: scripted toy slices, no kit, no
# hold, no solver) and, in the A-1 cases only, git fetch / rev-parse / diff by a shell function with scripted return codes.
# Every other call (the kit loader for the live config, ready_check.py --verify-record, git hash-object, the projection
# python) is the real one.  Each case runs in its own subshell; a STOP (`die`) there is an `exit 1` of that subshell.
#
#   a1-fetch / a1-revparse / a1-diff   one of the three git commands fails -> rc 1, STATE FAILED, ONE record with ok false
#                and that command's rc (the later ones null), names []                                       (L0-11)
#   a1-forb      git diff lists src/foo.cpp -> rc 1, record ok false naming it                               (L0-11)
#   a1-ok        all four legs pass; with a SLICE-START line per leg after, ready_check.check_a1 accepts all four (L0-11)
#   disc-excl    a certificate leg whose first slice is a zero-attempt plan discovery (all tasks exclusive): PLAN-DISCOVERY,
#                then an exclusive slice, COMPLETE (FIRST-EXCL pre-set so no pause)                          (L0-12)
#   disc-zero    discovery with co-run work, then a zero-attempt co-run slice -> STOP, STATE FAILED          (L0-12)
#   disc-noplan  a first slice that writes no plan -> STOP                                                   (L0-12)
#   disc-ea      a zero-attempt first slice of EA (not a certificate leg) -> STOP                            (L0-12)
#   failed       on disc-zero's FAILED state: `--continue` rc 1, a fresh start rc 1, `--clear-failed` without id rc 2,
#                with a malformed id rc 1, all leaving FAILED; `--clear-failed T-REH-1` rc 0, CLEAR-FAILED logged, the
#                interrupted state restored, FAILED archived                                                 (L0-12)
#   proj-fail    the first exclusive hold's projection crashes (a torn journal line) -> rc 1, STATE FAILED, FIRST-EXCL
#                absent, PROJECTION-PENDING kept, no PAUSED-FOR-PROJECTION                                    (L0-13)
#   proj-resume  after --clear-failed and the journal repaired: run_leg re-reports the pending hold FIRST, then pauses
#                (FIRST-EXCL written, STATE PAUSED-FOR-PROJECTION, rc 0); the next run_leg completes without a second pause
#                                                                                                            (L0-13)
#   ready-ok / ready-counts / ready-blob   ready_verify on a synthetic READY source of the LIVE round: identity and full
#                pass; counts.legs_complete 3 -> STOP in mode full only; a checker blob other than the INSTRUMENTS.txt pin
#                -> STOP                                                                                      (L0-10)
#   decide-*     decide_outcome on the kit's two-line output: L2/SHIP-CAP, L1/STOP READY, L3/NOTHING accepted; a
#                mismatched pair, two DECISION lines and the old one-line form refused                        (L0-14)
set -u
SCR=$(realpath -m "$1"); HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd); RUNNER=$(realpath "$HERE/../../run_l0.sh")
rm -rf "$SCR"; mkdir -p "$SCR"
# shellcheck source=../../run_l0.sh
source "$RUNNER"
cat > "$SCR/bl_stub.sh" <<EOF
#!/usr/bin/env bash
exec "$PY" "$HERE/hvb_stub.py" "\$@"
EOF
chmod +x "$SCR/bl_stub.sh"
NP=0; NF=0
result() { if [ "$2" = PASS ]; then NP=$((NP+1)); else NF=$((NF+1)); fi; echo "CASE $1 $2 -- $3"; }

fresh() {   # fresh <case>: the runner's paths under $SCR/<case>
  C=$SCR/$1; mkdir -p "$C/run/tmp" "$C/store" "$C/rows" "$C/stub"
  R=$C/run; L=$R/run_l0.log; A1J=$R/A1.jsonl; S=$C/store; OUT=$C/rows; BL=$SCR/bl_stub.sh; TMPDIR=$R/tmp
  export STUBD=$C/stub STUB_STORE=$S TMPDIR
  : > "$L"
}
gitstub() {
  git() {
    case "$1 ${2:-}" in
      "fetch -q") return "${G_FETCH:-0}" ;;
      "rev-parse --verify") [ "${G_REV:-0}" = 0 ] && echo b9b6fffc8a3ee238f8c81c30f41e33e3abea8130; return "${G_REV:-0}" ;;
      "diff --name-only") [ "${G_DIFF:-0}" = 0 ] && printf '%s\n' ${G_NAMES:-CLAUDE.md}; return "${G_DIFF:-0}" ;;
    esac
    command git "$@"
  }
}
jq_() { "$PY" -c "import json,sys; r=[json.loads(l) for l in open(sys.argv[1])]; print(eval(sys.argv[2]))" "$@"; }

# ------------------------------------------------------------------------------------------------ L0-11
a1fail() {   # a1fail <case> <var=rc> <expect-rc-dict>
  local name=$1 setv=$2 want=$3 rc got
  fresh "$name"
  ( gitstub; export "${setv?}"; ARMED=1; echo GATE > "$R/STATE"; a1 EA ) > "$C/out.txt" 2>&1; rc=$?
  got=$(jq_ "$A1J" '(len(r), r[0]["ok"], r[0]["rc"], r[0]["names"], r[0]["leg"])')
  if [ $rc = 1 ] && [ "$(state)" = FAILED ] && grep -q '^prior=GATE ' "$R/FAILED" && [ "$got" = "(1, False, $want, [], 'EA')" ]; then
    result "$name" PASS "rc=$rc state=$(state) record=$got [$(grep -m1 'RESULT run_l0' "$L")]"
  else result "$name" FAIL "rc=$rc state=$(state) record=$got"; fi
}
a1fail a1-fetch G_FETCH=1 "{'diff': None, 'fetch': 1, 'rev_parse': None}"
a1fail a1-revparse G_REV=128 "{'diff': None, 'fetch': 0, 'rev_parse': 128}"
a1fail a1-diff G_DIFF=128 "{'diff': 128, 'fetch': 0, 'rev_parse': 0}"

fresh a1-forb
( gitstub; export G_NAMES="CLAUDE.md src/foo.cpp"; ARMED=1; echo GATE > "$R/STATE"; a1 EAN ) > "$C/out.txt" 2>&1; rc=$?
got=$(jq_ "$A1J" '(len(r), r[0]["ok"], r[0]["names"], "src/foo.cpp" in r[0]["why"])')
[ $rc = 1 ] && [ "$(state)" = FAILED ] && [ "$got" = "(1, False, ['CLAUDE.md', 'src/foo.cpp'], True)" ] &&
  result a1-forb PASS "rc=$rc record=$got" || result a1-forb FAIL "rc=$rc state=$(state) record=$got"

fresh a1-ok
( gitstub; ARMED=1; echo GATE > "$R/STATE"
  for lg in EA EAN CERT-QB CERT; do a1 "$lg"; done
  i=0; for lg in EA EAN CERT-QB CERT; do i=$((i+1)); sleep 0; log "SLICE-START $i leg=$lg tier=corun $(now)"; done
  pyl - "$LEGS" "$L" "$A1J" <<'PYEOF'
import sys
from pathlib import Path
sys.path.insert(0, sys.argv[1])
import ready_check as rc
fails, counts = [], {}
rc.check_a1(Path(sys.argv[2]), Path(sys.argv[3]), fails, counts)
print(f"CHECK_A1 fails={fails} a1_legs_checked={counts.get('a1_legs_checked')}")
sys.exit(1 if fails or counts.get("a1_legs_checked") != 4 else 0)
PYEOF
) > "$C/out.txt" 2>&1; rc=$?
[ $rc = 0 ] && [ "$(state)" = GATE ] && result a1-ok PASS "rc=$rc $(grep CHECK_A1 "$C/out.txt") $(jq_ "$A1J" '[x["names_sha256"][:12] for x in r]')" ||
  result a1-ok FAIL "rc=$rc state=$(state) $(tail -3 "$C/out.txt" | tr '\n' ' ')"

# ------------------------------------------------------------------------------------------------ L0-12
fresh disc-excl
printf 'corun discover-excl 2\nexclusive complete\n' > "$STUBD/script"; echo "X x" > "$R/FIRST-EXCL"; mkdir -p "$S/legs/CERT-QB"
( ARMED=1; echo READ10 > "$R/STATE"; run_leg CERT-QB ) > "$C/out.txt" 2>&1; rc=$?
seq_=$(grep -oE '^SLICE-START [0-9]+ leg=CERT-QB tier=[a-z]+' "$L" | awk '{print $4}' | tr '\n' ,)
[ $rc = 0 ] && grep -q '^PLAN-DISCOVERY CERT-QB: a zero-attempt first slice (rc 5); tiers recomputed from the plan: 0 2$' "$L" &&
  [ "$seq_" = "tier=corun,tier=exclusive," ] && grep -q '^LEG CERT-QB COMPLETE$' "$L" &&
  result disc-excl PASS "rc=$rc slices=$seq_ [$(grep '^PLAN-DISCOVERY' "$L")]" || result disc-excl FAIL "rc=$rc slices=$seq_ $(tail -3 "$L" | tr '\n' ' ')"

fresh disc-zero
printf 'corun discover-corun 2\ncorun zero\n' > "$STUBD/script"; mkdir -p "$S/legs/CERT"
( ARMED=1; echo CERT-QB > "$R/STATE"; run_leg CERT ) > "$C/out.txt" 2>&1; rc=$?
[ $rc = 1 ] && [ "$(state)" = FAILED ] && grep -q '^PLAN-DISCOVERY CERT' "$L" && grep -q 'a co-run slice started no attempt with 2 co-run' "$L" &&
  result disc-zero PASS "rc=$rc state=$(state) [$(grep -m1 'RESULT run_l0' "$L")]" || result disc-zero FAIL "rc=$rc state=$(state) $(tail -2 "$L" | tr '\n' ' ')"
DZ=$C

fresh disc-noplan
printf 'corun discover-noplan\n' > "$STUBD/script"; mkdir -p "$S/legs/CERT"
( ARMED=1; echo CERT-QB > "$R/STATE"; run_leg CERT ) > "$C/out.txt" 2>&1; rc=$?
[ $rc = 1 ] && [ "$(state)" = FAILED ] && grep -q 'the first slice wrote no plan' "$L" &&
  result disc-noplan PASS "rc=$rc [$(grep -m1 'RESULT run_l0' "$L")]" || result disc-noplan FAIL "rc=$rc $(tail -2 "$L" | tr '\n' ' ')"

fresh disc-ea
printf 'corun discover-corun 2\n' > "$STUBD/script"; mkdir -p "$S/legs/EA"
( ARMED=1; echo GATE > "$R/STATE"; run_leg EA ) > "$C/out.txt" 2>&1; rc=$?
[ $rc = 1 ] && [ "$(state)" = FAILED ] && ! grep -q '^PLAN-DISCOVERY' "$L" && grep -q 'allowed for the certificate legs only' "$L" &&
  result disc-ea PASS "rc=$rc [$(grep -m1 'RESULT run_l0' "$L" | cut -c1-120)]" || result disc-ea FAIL "rc=$rc $(tail -2 "$L" | tr '\n' ' ')"

# failed: reuse disc-zero's state dir
C=$DZ; R=$C/run; L=$R/run_l0.log; A1J=$R/A1.jsonl; S=$C/store; OUT=$C/rows; TMPDIR=$R/tmp
( main --continue ) > "$C/f1.txt" 2>&1; r1=$?; s1=$(state)
( main ) > "$C/f2.txt" 2>&1; r2=$?; s2=$(state)
( main --clear-failed ) > "$C/f3.txt" 2>&1; r3=$?; s3=$(state)
( main --clear-failed 'bad id!' ) > "$C/f4.txt" 2>&1; r4=$?; s4=$(state)
( main --clear-failed T-REH-1 ) > "$C/f5.txt" 2>&1; r5=$?; s5=$(state)
arch=$(ls "$R"/FAILED.cleared-* 2>/dev/null | wc -l)
if [ "$r1 $r2 $r3 $r4 $r5" = "1 1 2 1 0" ] && [ "$s1 $s2 $s3 $s4" = "FAILED FAILED FAILED FAILED" ] && [ "$s5" = CERT-QB ] &&
   grep -q '^CLEAR-FAILED ruling=T-REH-1 prior=CERT-QB ' "$L" && [ "$arch" = 1 ] && [ ! -e "$R/FAILED" ] && grep -q 'state FAILED' "$C/f1.txt"; then
  result failed PASS "rc continue=$r1 fresh=$r2 noid=$r3 badid=$r4 clear=$r5; state after clear=$s5; [$(grep '^CLEAR-FAILED' "$L" | cut -c1-120)]"
else result failed FAIL "rc $r1 $r2 $r3 $r4 $r5 states $s1 $s2 $s3 $s4 $s5 arch=$arch"; fi

# ------------------------------------------------------------------------------------------------ L0-13
fresh proj
printf 'corun discover-excl 3\nexclusive excl-torn\nexclusive complete\n' > "$STUBD/script"; mkdir -p "$S/legs/CERT"
( ARMED=1; echo CERT-QB > "$R/STATE"; run_leg CERT ) > "$C/out.txt" 2>&1; rc=$?
[ $rc = 1 ] && [ "$(state)" = FAILED ] && [ ! -e "$R/FIRST-EXCL" ] && [ -f "$R/PROJECTION-PENDING" ] && ! grep -q 'STATE PAUSED-FOR-PROJECTION' "$L" &&
  grep -q 'projection report failed' "$L" &&
  result proj-fail PASS "rc=$rc state=$(state) FIRST-EXCL absent, PROJECTION-PENDING='$(cut -c1-40 "$R/PROJECTION-PENDING")...' [$(grep -m1 'RESULT run_l0' "$L" | cut -c1-140)]" ||
  result proj-fail FAIL "rc=$rc state=$(state) $(ls "$R") $(tail -2 "$L" | tr '\n' ' ')"
( main --clear-failed T-REH-2 ) > "$C/c.txt" 2>&1; rcc=$?
"$PY" -c 'import sys; p=sys.argv[1]; t=open(p).read(); open(p,"w").write(t[:t.rindex("{torn")])' "$S/legs/CERT/cells.jsonl"
( ARMED=1; run_leg CERT ) > "$C/out2.txt" 2>&1; rc=$?
calls_before=$(cat "$STUBD/n")
if [ $rcc = 0 ] && [ $rc = 0 ] && [ "$(state)" = PAUSED-FOR-PROJECTION ] && [ -f "$R/FIRST-EXCL" ] && [ ! -e "$R/PROJECTION-PENDING" ] &&
   grep -q '^PROJECTION exclusive cells attempted=1 completed=1 walled=0$' "$L" && [ "$calls_before" = 2 ]; then
  result proj-resume PASS "clear rc=$rcc; resume rc=$rc state=$(state) stub calls=$calls_before (the pending hold reported before any new slice) [$(grep -m1 '^PROJECTION exclusive' "$L")]"
else result proj-resume FAIL "clear rc=$rcc resume rc=$rc state=$(state) calls=$calls_before"; fi
( ARMED=1; run_leg CERT ) > "$C/out3.txt" 2>&1; rc=$?
[ $rc = 0 ] && grep -q '^LEG CERT COMPLETE$' "$L" && [ "$(grep -c 'STATE PAUSED-FOR-PROJECTION' "$L")" = 1 ] &&
  result proj-next PASS "rc=$rc LEG CERT COMPLETE, one pause in all" || result proj-next FAIL "rc=$rc $(tail -2 "$L" | tr '\n' ' ')"

# ------------------------------------------------------------------------------------------------ L0-10 (runner side)
fresh ready
CFG=$(live_config); PIN=$(pinned_blob ready_check.py)
mk() { "$PY" -c 'import json,sys; print(json.dumps({"format":"hvb-external/1","rc":0,"counts":{"legs_complete":int(sys.argv[3]),"rehearsals_checked":7},
  "values":{"round_id":"2026-12-qpd-l0","config_sha256":sys.argv[1],"checker_blob":sys.argv[2]},"inputs":[]}))' "$@"; }
mk "$CFG" "$PIN" 4 > "$C/good.json"; mk "$CFG" "$PIN" 3 > "$C/legs3.json"; mk "$CFG" "$(printf '1%.0s' {1..40})" 4 > "$C/blob.json"
( ARMED=1; echo CERT > "$R/STATE"; ready_verify "$C/good.json" identity t1 && ready_verify "$C/good.json" full t2 && ready_verify "$C/legs3.json" identity t3 ) > "$C/o1.txt" 2>&1; ra=$?
( ARMED=1; echo FILTER > "$R/STATE"; ready_verify "$C/legs3.json" full t4 ) > "$C/o2.txt" 2>&1; rb=$?; sb=$(state)
rm -f "$R/FAILED"; ( ARMED=1; echo CERT > "$R/STATE"; ready_verify "$C/blob.json" identity t5 ) > "$C/o3.txt" 2>&1; rcb=$?; scb=$(state)
[ $ra = 0 ] && result ready-ok PASS "identity+full on the good source, identity on legs_complete=3: rc 0 (config $CFG pin $PIN)" || result ready-ok FAIL "rc=$ra $(tail -3 "$C/o1.txt" | tr '\n' ' ')"
[ $rb = 1 ] && [ "$sb" = FAILED ] && grep -q 'counts.legs_complete=3 != 4' "$C/o2.txt" && result ready-counts PASS "rc=$rb state=$sb [$(grep -m1 'VERIFY FAIL' "$C/o2.txt" | sed 's/^ *//')]" || result ready-counts FAIL "rc=$rb $(tail -3 "$C/o2.txt" | tr '\n' ' ')"
[ $rcb = 1 ] && [ "$scb" = FAILED ] && grep -q 'checker_blob' "$C/o3.txt" && result ready-blob PASS "rc=$rcb state=$scb [$(grep -m1 'VERIFY FAIL' "$C/o3.txt" | sed 's/^ *//' | cut -c1-120)]" || result ready-blob FAIL "rc=$rcb $(tail -3 "$C/o3.txt" | tr '\n' ' ')"

# ------------------------------------------------------------------------------------------------ L0-14
fresh decide
dcase() {   # dcase <id> <want rc> <file content>
  printf '%b' "$3" > "$C/$1.log"; ( decide_outcome "$C/$1.log" ) > "$C/$1.out" 2>&1; local r=$?
  [ "$r" = "$2" ] && result "$1" PASS "rc=$r $(tail -1 "$C/$1.out" | cut -c1-110)" || result "$1" FAIL "rc=$r want $2 $(tail -1 "$C/$1.out")"
}
dcase decide-l2 0 "TRACE NOSTOP=1 N=1\nROW L2 when 'NOSTOP and N'\nDECISION SHIP-CAP\n"
dcase decide-l1 0 "ROW L1 when 'not NOSTOP'\nDECISION STOP READY\n"
dcase decide-l3 0 "ROW L3 when 'NOSTOP and not N'\nDECISION NOTHING\n"
dcase decide-mismatch 1 "ROW L2 when 'NOSTOP and N'\nDECISION NOTHING\n"
dcase decide-two 1 "ROW L2 when 'NOSTOP and N'\nDECISION SHIP-CAP\nDECISION SHIP-CAP\n"
dcase decide-oldform 1 "SHIP-CAP [L2]\n"

echo "RESULT rehearse_runner rc=$([ $NF = 0 ] && echo 0 || echo 1) cases=$((NP+NF)) pass=$NP (synthetic, never evidence)"
[ $NF = 0 ]
