#!/usr/bin/env bash
# QPD I-2 preflight_leg.sh <leg> (DECLARATION-QPD D-3 stage 2 item 4, D-6.2 I-2; C739 ruling 8; DECLARATION-QPD-EXEC M-5, M-7,
# M-9, M-14): every leg's FIRST act.
# TABLES AT THIS BLOB.
#  (1) G1-B's table (unchanged in text except the premise check; G1-B itself stays pinned to the G1-B blob's line).
#  (2) ONE generic kit-leg table (EXEC M-9), for every kit leg of round.toml that the kit runs (`hvb run`): ER ERN ERT ERP
#      CERT-QB EA EAN EAT PILOT CERT G6 NUL STAB COMP-QP COMP-A..COMP-D N0-QP N0-A..N0-D H5.  R-SELF and the round-local
#      instrument lines are scoped to the kit leg's DECLARED leg (EXEC M-3 map): ER/ERN/ERT/ERP/CERT-QB -> E-R; EA/EAN/EAT/PILOT/
#      CERT -> E-A; G6 -> G6; NUL/STAB -> STAB; COMP-* -> COMP; N0-* -> N0; H5 -> H5.  It checks, each failing check printing
#      its line:
#      - INTERP and KIT (the export's kit_identity = INSTRUMENTS.txt KIT-TREE, not dirty);
#      - the instrument-identity TRIPLE (M-9): the live round.toml's config_sha256 / raw_sha256 (kit loader) and KIT-TREE
#        equal INSTRUMENTS.txt's KIT-LEG-TRIPLE line, and the `hvb rehearse` record it names is committed, hashes to the line,
#        and is of that config and kit tree with rc 0 and 0 non-PASS cells;
#      - the round-local instruments the leg calls or is read by (freeze_check.py, holdout_check.py, qpdcore.py; journal_read.py
#        and corun_nr.py where their leg set holds the declared leg): leg-scoped R-SELF (legs/qpdcore.py rself), committed at
#        HEAD, and a `REHEARSED <path> <blob> <evidence> <sha256> PASS` line in legs/rehearsal/KIT-LEGS.txt (committed; the
#        evidence committed and hashing to the sha256); for G6 also G6's runcells2 and gate instruments (settler ruling
#        C768-5): legs/runcells_qpd.sh (I-25, G6 nlp5 table), legs/wall_rerun.sh (I-21, G6 scope), legs/g6_run.sh,
#        legs/g6_input_check.py, legs/stabe_r4.py (M-4, I-18) and tools/power.py (I-18, frozen), each with the same three checks;
#      - BINARIES: the store's BINARIES.json hashes to INSTRUMENTS.txt's KIT-BINARIES line (EXEC M-1); every arm the leg plans
#        has an entry (none: REFUSE, rc 2 PIN-INPUT) whose build record names the same build_id, the round's [build] lanes_tree
#        as lane_src, and a lane binary on disk hashing to lane_sha256;
#      - HARNESS: the corpus harness checkout (D-2.3) at its sha (I-26 reads its split pins);
#      - DECODED: the kit's decoded tree verifies for every cutest problem the leg plans (hvb.data.decoded.verify) and its
#        manifest hashes to INSTRUMENTS.txt's KIT-DECODED line;
#      - HOLDOUT: I-26 (legs/holdout_check.py --leg <declared leg>) over every (problem_set, problem) the leg plans;
#      - PREMISE: P4, P13 branch (a), P14 branch (k), P18-corpus, each with the EXACT status token RESOLVED;
#      - MODE: legs/MODE.sha256 committed, and the store's MODE/MODE.json and MANIFEST.json hash to it (EXEC M-6);
#      - FREEZE (EXEC M-7): legs/freeze_check.py rc 0 on the live round file; otherwise REFUSE, rc 2 FREEZE;
#      - RUNNER (EXEC M-5 as amended by DECLARATION-QPD-EXEC-ADD1 A-9), for G6, NUL and STAB only: the recorded result of the
#        runner check, legs/runner/RUNNER-NLP5.SOURCE.json (committed at HEAD), and `legs/runner_nlp5_check.py verify` rc 0 on
#        it: verify checks the record (mode governed with the governed params, rc 0, the live blobs of the checker, the I-3 core
#        and legs/ROW-MAP.txt, config_sha256, kit tree, the declared input locations -- the store's legs/H5 and
#        $HVB_DATA/rows/2026-12-qpd-x/H5R/PROD-R -- and every input file's sha256), then RE-RUNS the governed check on those live
#        inputs and requires its rc 0 and the record equal to the re-run's document except values.utc (settler ruling C785 R1);
#        otherwise REFUSE, rc 2 RUNNER.  The checker itself is in the instrument list of G6 and STAB (leg-scoped R-SELF, committed, REHEARSED).
#        (`hvb read RUNNER-NLP5` is no longer called: A-9.)
#      A planner refusal (an unbound K before `hvb bind K`, a leg the pinned planner cannot plan) is FAIL PLAN, and the checks
#      that need the plan then fail too.
#  (3) ONE runcells2 table (EXEC M-7, M-9, M-14; settler ruling C763 task 3) for the runcells2 legs H5R and LANE-NLP5 (I-25's
#      EXEC tables).  It checks, each failing check printing its line:
#      - INTERP and KIT (as (2));
#      - the instruments, leg-scoped R-SELF (legs/qpdcore.py rself) and committed at HEAD: runcells_qpd.sh, holdout_check.py,
#        qpdcore.py, freeze_check.py, for H5R runner_nlp5_check.py (the reader of H5R's rows, A-9) and the data file
#        legs/ROW-MAP.txt, and for LANE-NLP5 nlp5_lane_check.py and the roster legs/lane_nlp5/tasks_lane_nlp5_h0.tsv;
#        each instrument (not the roster) with a `REHEARSED <path> <blob> <evidence> <sha256> PASS <legs>` line in
#        legs/rehearsal/RUNCELLS-LEGS.txt whose comma-separated <legs> field holds the leg (committed; the evidence committed and
#        hashing to the sha256);
#      - COMMITTED data and closure at HEAD: tools/runcells2.py (blob 64f99796), legs/TOPOLOGY.txt, legs/COLUMNS-QB-row.txt,
#        legs/MEASURE-COLUMNS.txt, tools/tasks_nlp5_x.tsv (blob a2508b8b); for LANE-NLP5 also readings/stabe-cells.txt (blob
#        ec8bc88e), legs/lane_nlp5/derive_h0_roster.sh (whose output must equal the roster) and legs/lbuild/BINARIES-extra.txt;
#      - BINARIES: the corpus-lane QB (store BINARIES.json hashing to KIT-BINARIES; its QB entry's BUILD.json naming the same
#        build_id 3eabb21723212e26 and the round's lanes_tree; the lane binary re-hashing); for LANE-NLP5 also the i19 QB
#        declare line of legs/lbuild/BINARIES-extra.txt (count 0 or > 1: REFUSE, rc 2 PIN-INPUT; the lane binary re-hashing);
#      - HARNESS: the corpus harness at e80654847 (I-25's EXEC tables, I-26); for LANE-NLP5 also the i19 checkout at 56fa03f
#        (nlp5_lane_check.py's HARNESS-SPLIT control reads its sets/ and schema/ trees; I-26 and R-MEASURE read the corpus harness);
#      - DECODED: every file the kit manifest ($HVB_DATA/decoded/cutest.MANIFEST.sha256, hashing to KIT-DECODED) lists for the
#        leg's problems equals the corpus harness's .scratch/h3/decoded copy (runcells2 runs there);
#      - HOLDOUT: I-26 (--leg <leg>, the corpus harness) over the leg's roster (H5R: the x101 lines of tools/tasks_nlp5_x.tsv);
#      - PREMISE: none -- D-5 names no premise these QB-only, no-re-run legs use (printed, not checked);
#      - FREEZE (EXEC M-7): legs/freeze_check.py rc 0 on the live round file; otherwise REFUSE, rc 2 FREEZE.
# rc 0 iff every check holds; rc 2 on an unknown leg, a missing INSTRUMENTS.txt, this script's own R-SELF, or any REFUSE line
# (RESULT carries every refusal token, comma-joined: PIN-INPUT, FREEZE, RUNNER); rc 1 otherwise.  A D-7 leg with no table at
# this blob (N-CAP, N-R, Q, EP, GEN, LAND, CI, the L-* legs) is rc 1 TABLE where this blob's INSTRUMENTS.txt line covers it,
# else rc 2 R-SELF: the script never passes a leg it cannot check.  The leg is checked against the closed list BEFORE R-SELF
# (unknown: rc 2 LEG).
set -uo pipefail
legs=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd); round=$(dirname "$legs"); self="$legs/preflight_leg.sh"; instr="$round/INSTRUMENTS.txt"
SELF_REL=legs/preflight_leg.sh; leg=${1:-}
utc() { date -u +%Y-%m-%dT%H:%M:%SZ; }
blob=$(git hash-object "$self"); echo "INSTRUMENT $SELF_REL blob $blob"; echo "STAMP host=$(hostname) utc=$(utc) leg=$leg commit=$(git -C "$round" rev-parse HEAD)"
[ -f "$instr" ] || { echo "R-SELF no INSTRUMENTS.txt at $instr"; echo "RESULT preflight rc=2 R-SELF"; exit 2; }
kitleg=0; rcleg=0; rleg=$leg
case "$leg" in
  ER|ERN|ERT|ERP|CERT-QB) kitleg=1; rleg=E-R ;;
  EA|EAN|EAT|PILOT|CERT) kitleg=1; rleg=E-A ;;
  G6) kitleg=1; rleg=G6 ;;
  NUL|STAB) kitleg=1; rleg=STAB ;;
  COMP-QP|COMP-A|COMP-B|COMP-C|COMP-D) kitleg=1; rleg=COMP ;;
  N0-QP|N0-A|N0-B|N0-C|N0-D) kitleg=1; rleg=N0 ;;
  H5) kitleg=1; rleg=H5 ;;
  H5R|LANE-NLP5) rcleg=1 ;;
  G1-B|L-BUILD|L-MUT|L-LEAN|L-SEAM|E-R|N-CAP|N0|N1|N-R|E-A|Q|COMP|EP|GEN|LAND|CI|REHEARSAL-RSELF) ;;
  *) echo "LEG unknown leg '$leg' (D-7, or a kit leg of round.toml)"; echo "RESULT preflight rc=2 LEG"; exit 2 ;;
esac
: "${HVB_DATA:?HVB_DATA is not set}"; PY="$HVB_DATA/venvs/kit-p5/bin/python"
# R-SELF, leg-scoped (I-RSELF-LEG): this script's line whose legs={...} covers <leg>, through legs/qpdcore.py rself
rs=$("$PY" "$legs/qpdcore.py" rself --rel "$SELF_REL" --path "$self" --leg "$rleg" 2>&1); rsrc=$?
[ "$rsrc" = 0 ] || { echo "R-SELF $(printf '%s\n' "$rs" | grep -E '^R-SELF ' | head -1 | sed 's/^R-SELF //') (qpdcore rself rc $rsrc)"; echo "RESULT preflight rc=2 R-SELF"; exit 2; }
printf '%s\n' "$rs" | grep -E '^R-SELF ' | head -1
[ "$leg" = G1-B ] || [ "$kitleg" = 1 ] || [ "$rcleg" = 1 ] || { echo "TABLE leg $leg has no check table at this blob (its instruments are not committed for it); not cleared"; echo "RESULT preflight rc=1 TABLE"; exit 1; }
bad=0; ref=0; fail() { echo "FAIL $1 $2"; bad=$((bad+1)); }; ok() { echo "ok   $1 $2"; }; rtok=""; refuse() { echo "REFUSE $1 $2"; ref=$((ref+1)); local t=${3:-PIN-INPUT}; case ",$rtok," in *",$t,"*) ;; *) rtok="${rtok:+$rtok,}$t" ;; esac; }
# interpreter pin (ruling 10: shims print INTERP themselves)
pin_sha=$(grep -oE 'kit-p5\.pip-freeze\.txt, sha256 [0-9a-f]{64}' "$instr" | awk '{print $3}')
pin_ver=$(grep -oE '\), Python [0-9]+\.[0-9]+\.[0-9]+, created' "$instr" | awk '{print $3}' | tr -d ,)
live_sha=$("$PY" -m pip freeze 2>/dev/null | sha256sum | cut -c1-64); live_ver=$("$PY" -c 'import sys; print(sys.version.split()[0])' 2>/dev/null)
if [ -n "$pin_sha" ] && [ "$live_sha" = "$pin_sha" ] && [ "$live_ver" = "$pin_ver" ]; then ok INTERP "python=$PY version=$live_ver freeze_sha256=$live_sha"
else fail INTERP "python $PY $live_ver freeze $live_sha != pinned $pin_ver $pin_sha"; fi

# premise_check P [BRANCH]: exactly one TAB-separated line whose field 1 is P; field 2 must be EXACTLY the token RESOLVED
# (UNRESOLVED, or any other status, fails); with BRANCH, field 3 must begin `branch=BRANCH`.  (EXEC M-14 fix: the blob before
# this one matched `^P<space>.*RESOLVED`, which UNRESOLVED also satisfies.)
premise_check() {
  local P=$1 br=$2 pr="$round/legs/PREMISES-RESOLVED.txt" n st f3
  n=$(awk -F'\t' -v p="$P" '$1==p' "$pr" 2>/dev/null | grep -c .)
  [ "$n" = 1 ] || { fail PREMISE "$P: $n lines in legs/PREMISES-RESOLVED.txt (need exactly 1)"; return; }
  st=$(awk -F'\t' -v p="$P" '$1==p{print $2}' "$pr"); f3=$(awk -F'\t' -v p="$P" '$1==p{print $3}' "$pr")
  [ "$st" = RESOLVED ] || { fail PREMISE "$P status '$st' is not RESOLVED in legs/PREMISES-RESOLVED.txt"; return; }
  if [ -n "$br" ]; then case "$f3" in "branch=$br"*) ;; *) fail PREMISE "$P resolved in '${f3:0:40}', not branch=$br"; return ;; esac; fi
  ok PREMISE "$P RESOLVED${br:+ branch=$br}"
}
if [ "$kitleg" = 1 ]; then
# ---- the generic kit-leg table (EXEC M-9)
KITX="$HVB_DATA/kits/kit-p6b-qpd-1a1a0c1"; CHARNESS=/home/ghecht/Projects/hven-bench-qpc; CHARNESS_SHA=e80654847013a53f5d5676b03a495811e2cc2907
rtoml="$round/round.toml"; repo_sub=$(git -C "$round" rev-parse --show-prefix); work=$(mktemp -d "${TMPDIR:-$HVB_DATA/tmp}/preflight.XXXXXX")
trap 'rm -rf "$work"' EXIT
committed() { [ -f "$round/$1" ] && [ "$(git -C "$round" rev-parse "HEAD:$repo_sub$1" 2>/dev/null)" = "$(git hash-object "$round/$1")" ]; }
kv() { grep -oE "^# *$1 .*" "$instr" | head -1 | grep -oE "$2=[^ ]+" | head -1 | cut -d= -f2-; }
# KIT
kit_tree=$(grep -oE 'KIT-TREE [0-9a-f]{40}' "$instr" | head -1 | awk '{print $2}')
kid=$(PYTHONPATH="$KITX" "$PY" -c 'import sys; from pathlib import Path; from hvb.guard.self import kit_identity
k = kit_identity(Path(sys.argv[1])); print(k.version, k.tree, int(k.dirty))' "$KITX" 2>&1 | tail -1)
set -- $kid; if [ "${2:-}" = "$kit_tree" ] && [ "${3:-}" = 0 ]; then ok KIT "export $KITX version=$1 tree=$2"; else fail KIT "export $KITX: '$kid' != KIT-TREE $kit_tree clean"; fi
# facts from the kit itself: round identity, the leg's plan (arms, (problem_set, problem)), the decoded tree, the store
facts_py='import json, sys
from pathlib import Path
from hvb.config.load import load_round
from hvb.data import decoded, paths
from hvb.run import plan as P
rt, leg = Path(sys.argv[1]), sys.argv[2]
lr = load_round(rt)
print("CFG", lr.config_sha256, lr.raw_sha256, lr.round.round.id)
store = paths.store_root(lr.round.round.id); print("STORE", store)
print("LANES_TREE", lr.round.build.lanes_tree)
try:
    from hvb.store.bindings import read_bindings
    b = read_bindings(lr, store)
    L = P.find_leg(lr, leg)
    if L.kind == "certificates":
        cells = [c for src in L.of_legs for c in P.plan_leg(lr, src, bindings=b).cells if c.arm in L.arms]
    else:
        cells = list(P.plan_leg(lr, leg, bindings=b).cells)
except Exception as exc:
    print("PLAN-FAIL", type(exc).__name__, str(exc).splitlines()[0] if str(exc) else ""); sys.exit(0)
print("PLAN", len(cells))
for a in sorted({c.arm for c in cells}): print("ARM", a)
for s, p in sorted({(c.problem_set, c.problem) for c in cells}): print("PAIR", s, p)
cut = sorted({c.problem for c in cells if c.problem_set == "cutest"})
try:
    t = decoded.open_tree(); decoded.verify(t, cut)
    print("DECODED-OK", len(cut), t.manifest_sha256)
except Exception as exc:
    print("DECODED-FAIL", type(exc).__name__, str(exc).splitlines()[0] if str(exc) else "")'
facts=$(cd "$work" && PYTHONPATH="$KITX" "$PY" -c "$facts_py" "$rtoml" "$leg" 2>&1); frc=$?
fl() { printf '%s\n' "$facts" | sed -n "s/^$1 //p"; }
[ "$frc" = 0 ] && [ -n "$(fl CFG)" ] || fail KIT "the kit could not load $rtoml: $(printf '%s' "$facts" | tail -1)"
set -- $(fl CFG); cfg=${1:-}; raw=${2:-}; rid=${3:-}; store=$(fl STORE); lanes_tree=$(fl LANES_TREE)
# TRIPLE (M-9)
t_cfg=$(kv KIT-LEG-TRIPLE config_sha256); t_raw=$(kv KIT-LEG-TRIPLE raw_sha256); t_kit=$(kv KIT-LEG-TRIPLE kit_tree)
t_reh=$(kv KIT-LEG-TRIPLE rehearse); t_rsha=$(kv KIT-LEG-TRIPLE rehearse_sha256)
if [ -n "$cfg" ] && [ "$cfg" = "$t_cfg" ] && [ "$raw" = "$t_raw" ] && [ "$t_kit" = "$kit_tree" ]; then ok TRIPLE "config_sha256=$cfg raw_sha256=$raw kit_tree=$t_kit"
else fail TRIPLE "live config $cfg raw $raw / KIT-TREE $kit_tree != INSTRUMENTS.txt KIT-LEG-TRIPLE ($t_cfg $t_raw $t_kit)"; fi
if [ -n "$t_reh" ] && committed "$t_reh" && [ "$(sha256sum "$round/$t_reh" | cut -c1-64)" = "$t_rsha" ] && \
   "$PY" -c 'import json,sys; d=json.load(open(sys.argv[1])); sys.exit(0 if d["config_sha256"]==sys.argv[2] and d["kit"]["tree"]==sys.argv[3] and not d["kit"]["dirty"] and d["rc"]==0 and not d["non_pass"] and d["counts"]["PASS"]==d["cells"]>0 else 1)' "$round/$t_reh" "$cfg" "$kit_tree" 2>/dev/null
then ok TRIPLE "rehearse record $t_reh sha256=$t_rsha (config $cfg, kit $kit_tree, rc 0, all PASS)"
else fail TRIPLE "rehearse record '$t_reh' missing, uncommitted, not hashing to $t_rsha, or not this config/kit with rc 0 and all PASS"; fi
# INSTRUMENT: round-local instruments, leg-scoped R-SELF + committed + REHEARSED PASS in legs/rehearsal/KIT-LEGS.txt
KINSTR="legs/freeze_check.py legs/holdout_check.py legs/qpdcore.py"
case "$rleg" in H5|G6|E-R|E-A|N0|STAB|COMP) KINSTR="$KINSTR legs/journal_read.py" ;; esac
case "$rleg" in E-R|E-A|N0|STAB|COMP) KINSTR="$KINSTR legs/corun_nr.py" ;; esac
# G6's runcells2 and gate instruments (C768-5): the NLP5 rows (I-25, I-21), the view, its check, the r4 list and power.py
case "$rleg" in G6) KINSTR="$KINSTR legs/runcells_qpd.sh legs/wall_rerun.sh legs/g6_run.sh legs/g6_input_check.py legs/stabe_r4.py tools/power.py" ;; esac
# the runner check's instrument (ADD1 A-9): G6, NUL and STAB are gated on its recorded result
case "$rleg" in G6|STAB) KINSTR="$KINSTR legs/runner_nlp5_check.py" ;; esac
ev=legs/rehearsal/KIT-LEGS.txt; committed "$ev" || fail REHEARSAL "$ev missing or not committed"
for f in $KINSTR; do
  committed "$f" || { fail INSTRUMENT "$f missing, or its working-tree blob differs from HEAD"; continue; }
  b=$(git hash-object "$round/$f")
  rs=$("$PY" "$legs/qpdcore.py" rself --rel "$f" --path "$round/$f" --leg "$rleg" 2>&1) \
    || { fail INSTRUMENT "$f: $(printf '%s\n' "$rs" | grep -E '^R-SELF ' | head -1 | sed 's/^R-SELF //')"; continue; }
  ok INSTRUMENT "$f $b (the line for leg $rleg)"
  line=$(grep -E "^REHEARSED $f $b " "$round/$ev" 2>/dev/null | tail -1)
  [ -n "$line" ] || { fail REHEARSAL "$f: no REHEARSED line at its current blob $b in $ev"; continue; }
  set -- $line; evf=$4; evs=$5; st=$6
  [ "$st" = PASS ] || { fail REHEARSAL "$f $b: evidence status $st (not PASS)"; continue; }
  committed "$evf" && [ "$(sha256sum "$round/$evf" | cut -c1-64)" = "$evs" ] || { fail REHEARSAL "$f: evidence $evf missing, uncommitted or not hashing to $evs"; continue; }
  ok REHEARSAL "$f $b $evf PASS"
done
# PLAN
if [ -n "$(fl PLAN)" ]; then ok PLAN "leg $leg plans $(fl PLAN) cells, arms $(fl ARM | paste -sd, -)"; else fail PLAN "leg $leg: $(fl PLAN-FAIL)"; fi
# BINARIES (M-1; the leg's arms)
bj="$store/BINARIES.json"; t_bin=$(kv KIT-BINARIES sha256)
if [ -f "$bj" ] && [ "$(sha256sum "$bj" | cut -c1-64)" = "$t_bin" ]; then ok BINARIES "$bj sha256=$t_bin"; else fail BINARIES "$bj absent or not hashing to the KIT-BINARIES line ($t_bin)"; fi
for a in $(fl ARM); do
  e=$("$PY" -c 'import json,sys; d=json.load(open(sys.argv[1])); e=d.get(sys.argv[2])
if e is None: sys.exit(3)
print(e["build_id"], e["lane_sha256"])' "$bj" "$a" 2>/dev/null); erc=$?
  [ "$erc" = 3 ] && { refuse BINARIES "arm $a: no entry in $bj (a missing pin input)" PIN-INPUT; continue; }
  [ "$erc" = 0 ] || { fail BINARIES "arm $a: $bj unreadable"; continue; }
  set -- $e; bid=$1; lsha=$2; brec="$HVB_DATA/builds/$bid/BUILD.json"
  r=$("$PY" -c 'import json,sys; d=json.load(open(sys.argv[1])); print(d["build_id"], d["lane_src"], d["lane_path"])' "$brec" 2>/dev/null)
  set -- $r
  if [ "${1:-}" = "$bid" ] && [ "${2:-}" = "$lanes_tree" ] && [ -f "${3:-/nonexistent}" ] && [ "$(sha256sum "$3" | cut -c1-64)" = "$lsha" ]; then
    ok BINARIES "arm $a build $bid lane_src $2 lane $3 sha256=$lsha"
  else fail BINARIES "arm $a build $bid: record '$r' does not give lanes_tree $lanes_tree and a lane binary hashing to $lsha"; fi
done
# HARNESS (D-2.3 corpus harness; I-26 reads its pins)
[ "$(git -C "$CHARNESS" rev-parse HEAD 2>/dev/null)" = "$CHARNESS_SHA" ] && ok HARNESS "$CHARNESS $CHARNESS_SHA" || fail HARNESS "$CHARNESS is not at $CHARNESS_SHA"
# DECODED
t_dec=$(kv KIT-DECODED manifest_sha256)
d=$(fl DECODED-OK); set -- $d
if [ -n "$d" ] && [ "${2:-}" = "$t_dec" ]; then ok DECODED "$1 cutest problems verify against the kit manifest sha256=$2"
else fail DECODED "decoded tree: '${d:-$(fl DECODED-FAIL)}'$([ -n "$(fl PLAN)" ] || echo ' (no plan: nothing verified)') (manifest must hash to $t_dec)"; fi
# HOLDOUT (I-26 over the leg's planned names)
fl PAIR > "$work/pairs"
if [ -s "$work/pairs" ]; then
  out=$(cd "$round" && "$PY" "$legs/holdout_check.py" --leg "$rleg" --harness "$CHARNESS" --harness-sha "$CHARNESS_SHA" --pairs "$work/pairs" 2>&1); hrc=$?
  [ "$hrc" = 0 ] && ok HOLDOUT "$(echo "$out" | grep -E '^RESULT' | tail -1) over $(grep -c . "$work/pairs") planned names" \
    || fail HOLDOUT "I-26 rc $hrc: $(echo "$out" | grep -E '^(HOLDOUT|R-SELF|NONVAC)' | head -2 | tr '\n' ' ')"
else fail HOLDOUT "no planned name to check (the leg did not plan)"; fi
# PREMISE (D-5.1; EXEC A-2, M-6, A-4, A-3)
premise_check P4 ""; premise_check P13 "(a)"; premise_check P14 "(k)"; premise_check P18-corpus ""
# MODE (M-6)
if committed legs/MODE.sha256 && [ -n "$store" ] && (cd "$store" && grep -vE '^#' "$round/legs/MODE.sha256" | sha256sum -c --quiet >/dev/null 2>&1); then
  ok MODE "$store/MODE equals legs/MODE.sha256 ($(grep -vE '^#' "$round/legs/MODE.sha256" | grep -c .) files)"
else fail MODE "legs/MODE.sha256 missing, uncommitted, or the store's MODE/ differs from it"; fi
# FREEZE (M-7)
out=$(PYTHONPATH="$KITX" "$PY" "$legs/freeze_check.py" "$rtoml" 2>&1); zrc=$?
[ "$zrc" = 0 ] && ok FREEZE "$(echo "$out" | grep -E '^FREEZE-OK' | head -1)" || refuse FREEZE "freeze_check rc $zrc: $(echo "$out" | grep -E '^FREEZE ' | head -1)" FREEZE
# RUNNER (M-5 as amended by ADD1 A-9): G6, NUL, STAB -- the recorded runner-check result, re-verified (never trusted as a file)
case "$leg" in G6|NUL|STAB)
  rsrc=legs/runner/RUNNER-NLP5.SOURCE.json
  if committed "$rsrc"; then
    out=$(cd "$work" && PYTHONPATH="$KITX" "$PY" "$legs/runner_nlp5_check.py" verify "$round/$rsrc" 2>&1); urc=$?
  else out="RUNNER $rsrc missing or not committed at HEAD"; urc=x; fi
  [ "$urc" = 0 ] && ok RUNNER "runner_nlp5_check verify rc 0: $(echo "$out" | grep -E '^RUNNER-VERIFY ok' | tail -1 | cut -c1-200)" \
    || { why=$(echo "$out" | grep -E '^VERIFY-FAIL ' | head -1); [ -n "$why" ] || why=$(echo "$out" | grep -E '^RESULT runner_nlp5_check ' | tail -1)
         [ -n "$why" ] || why=$(echo "$out" | grep . | tail -1); refuse RUNNER "runner check rc $urc: $(echo "$why" | cut -c1-200)" RUNNER; } ;;
esac
elif [ "$rcleg" = 1 ]; then
# ---- the runcells2 table (H5R, LANE-NLP5; EXEC M-7, M-9, M-14, C763 task 3)
KITX="$HVB_DATA/kits/kit-p6b-qpd-1a1a0c1"; rtoml="$round/round.toml"; repo_sub=$(git -C "$round" rev-parse --show-prefix)
CH=/home/ghecht/Projects/hven-bench-qpc; CH_SHA=e80654847013a53f5d5676b03a495811e2cc2907
IH=/home/ghecht/Projects/hven-bench-qpdr-i19; IH_SHA=56fa03fdf40acb38275f0a46058ddbd2da925f0e
work=$(mktemp -d "${TMPDIR:-$HVB_DATA/tmp}/preflight.XXXXXX"); trap 'rm -rf "$work"' EXIT
committed() { [ -f "$round/$1" ] && [ "$(git -C "$round" rev-parse "HEAD:$repo_sub$1" 2>/dev/null)" = "$(git hash-object "$round/$1")" ]; }
kv() { grep -oE "^# *$1 .*" "$instr" | head -1 | grep -oE "$2=[^ ]+" | head -1 | cut -d= -f2-; }
kit_tree=$(grep -oE 'KIT-TREE [0-9a-f]{40}' "$instr" | head -1 | awk '{print $2}')
kid=$(PYTHONPATH="$KITX" "$PY" -c 'import sys; from pathlib import Path; from hvb.guard.self import kit_identity
k = kit_identity(Path(sys.argv[1])); print(k.version, k.tree, int(k.dirty))' "$KITX" 2>&1 | tail -1)
set -- $kid; if [ "${2:-}" = "$kit_tree" ] && [ "${3:-}" = 0 ]; then ok KIT "export $KITX version=$1 tree=$2"; else fail KIT "export $KITX: '$kid' != KIT-TREE $kit_tree clean"; fi
lanes_tree=$(cd "$work" && PYTHONPATH="$KITX" "$PY" -c 'import sys; from pathlib import Path; from hvb.config.load import load_round
print(load_round(Path(sys.argv[1])).round.build.lanes_tree)' "$rtoml" 2>/dev/null | tail -1)
[[ "$lanes_tree" =~ ^[0-9a-f]{40}$ ]] && ok KIT "round lanes_tree $lanes_tree" || fail KIT "the kit could not load $rtoml's lanes_tree"
# INSTRUMENT + REHEARSAL (legs/rehearsal/RUNCELLS-LEGS.txt)
RINSTR="legs/runcells_qpd.sh legs/holdout_check.py legs/qpdcore.py legs/freeze_check.py"; RDATA_SELF=""
[ "$leg" = H5R ] && { RINSTR="$RINSTR legs/runner_nlp5_check.py"; RDATA_SELF="legs/ROW-MAP.txt"; }
[ "$leg" = LANE-NLP5 ] && { RINSTR="$RINSTR legs/nlp5_lane_check.py"; RDATA_SELF="legs/lane_nlp5/tasks_lane_nlp5_h0.tsv"; }
ev=legs/rehearsal/RUNCELLS-LEGS.txt; committed "$ev" || fail REHEARSAL "$ev missing or not committed"
for f in $RINSTR $RDATA_SELF; do
  committed "$f" || { fail INSTRUMENT "$f missing, or its working-tree blob differs from HEAD"; continue; }
  b=$(git hash-object "$round/$f")
  rs=$("$PY" "$legs/qpdcore.py" rself --rel "$f" --path "$round/$f" --leg "$leg" 2>&1) \
    || { fail INSTRUMENT "$f: $(printf '%s\n' "$rs" | grep -E '^R-SELF ' | head -1 | sed 's/^R-SELF //')"; continue; }
  ok INSTRUMENT "$f $b (the line for leg $leg)"
  case " $RDATA_SELF " in *" $f "*) continue ;; esac
  line=$(grep -E "^REHEARSED $f $b " "$round/$ev" 2>/dev/null | awk -v L="$leg" '{n=split($7, a, ","); for (i=1; i<=n; i++) if (a[i]==L) print}' | tail -1)
  [ -n "$line" ] || { fail REHEARSAL "$f: no REHEARSED line for leg $leg at its current blob $b in $ev"; continue; }
  set -- $line; evf=$4; evs=$5; st=$6
  [ "$st" = PASS ] || { fail REHEARSAL "$f $b: evidence status $st (not PASS)"; continue; }
  committed "$evf" && [ "$(sha256sum "$round/$evf" | cut -c1-64)" = "$evs" ] || { fail REHEARSAL "$f: evidence $evf missing, uncommitted or not hashing to $evs"; continue; }
  ok REHEARSAL "$f $b $evf PASS ($leg)"
done
# COMMITTED data / closure (blob-pinned where the declaration pins it)
pinned() { committed "$1" && { [ -z "$2" ] || [ "$(git hash-object "$round/$1")" = "$2" ]; } && ok COMMITTED "$1 $(git hash-object "$round/$1")" || fail COMMITTED "$1 missing, uncommitted${2:+ or not blob $2}"; }
pinned tools/runcells2.py 64f99796bdab704178b6ede4c95ff4853957a666; pinned tools/tasks_nlp5_x.tsv a2508b8b33e49794fd80dc313c1f8006665776a3
pinned legs/TOPOLOGY.txt ""; pinned legs/COLUMNS-QB-row.txt ""; pinned legs/MEASURE-COLUMNS.txt ""
if [ "$leg" = LANE-NLP5 ]; then
  pinned readings/stabe-cells.txt ec8bc88eae015e4de7c1fde27d6ddf9118a8a877; pinned legs/lane_nlp5/derive_h0_roster.sh ""; pinned legs/lbuild/BINARIES-extra.txt ""
  cmp -s "$round/legs/lane_nlp5/tasks_lane_nlp5_h0.tsv" <(bash "$round/legs/lane_nlp5/derive_h0_roster.sh" 2>/dev/null) \
    && ok COMMITTED "legs/lane_nlp5/tasks_lane_nlp5_h0.tsv = derive_h0_roster.sh output (census labels)" \
    || fail COMMITTED "legs/lane_nlp5/tasks_lane_nlp5_h0.tsv differs from derive_h0_roster.sh's output"
  roster="$round/legs/lane_nlp5/tasks_lane_nlp5_h0.tsv"
else
  awk -F'\t' '$1 ~ /__x101$/' "$round/tools/tasks_nlp5_x.tsv" > "$work/h5r.tsv"; roster="$work/h5r.tsv"
  [ "$(grep -c . "$roster")" = 5 ] && ok COMMITTED "H5R roster: the 5 x101 lines of tools/tasks_nlp5_x.tsv" || fail COMMITTED "H5R roster has $(grep -c . "$roster") x101 lines, not 5"
fi
# BINARIES: the corpus-lane QB (store BINARIES.json + BUILD.json); LANE-NLP5 also the i19 QB declare line
bj="$HVB_DATA/stores/2026-12-qpd-x/BINARIES.json"; t_bin=$(kv KIT-BINARIES sha256)
if [ -f "$bj" ] && [ -n "$t_bin" ] && [ "$(sha256sum "$bj" | cut -c1-64)" = "$t_bin" ]; then ok BINARIES "$bj sha256=$t_bin"; else fail BINARIES "$bj absent or not hashing to the KIT-BINARIES line ($t_bin)"; fi
e=$("$PY" -c 'import json,sys; d=json.load(open(sys.argv[1])); e=d.get("QB")
if e is None: sys.exit(3)
print(e["build_id"], e["lane_sha256"], e["hven_sha"])' "$bj" 2>/dev/null); erc=$?
if [ "$erc" = 3 ]; then refuse BINARIES "arm QB: no entry in $bj (a missing pin input)" PIN-INPUT
elif [ "$erc" != 0 ]; then fail BINARIES "$bj unreadable"
else
  set -- $e; bid=$1; lsha=$2; hsha=$3
  r=$("$PY" -c 'import json,sys; d=json.load(open(sys.argv[1])); print(d["build_id"], d["lane_src"], d["lane_path"], d["lane_sha256"], d["hven_sha"])' "$HVB_DATA/builds/$bid/BUILD.json" 2>/dev/null)
  set -- $r
  if [ "$bid" = 3eabb21723212e26 ] && [ "${1:-}" = "$bid" ] && [ "${2:-}" = "$lanes_tree" ] && [ "${4:-}" = "$lsha" ] && [ "${5:-}" = "$hsha" ] && [ -f "${3:-/nonexistent}" ] && [ "$(sha256sum "$3" | cut -c1-64)" = "$lsha" ]; then
    ok BINARIES "QB corpus-lane build $bid lane_src $2 lane $3 sha256=$lsha"
  else fail BINARIES "QB build $bid: BUILD.json '$r' does not give build 3eabb21723212e26, lanes_tree $lanes_tree and a lane binary hashing to $lsha"; fi
fi
if [ "$leg" = LANE-NLP5 ]; then
  x="$round/legs/lbuild/BINARIES-extra.txt"; l=$(grep -P '^declare\tarm=QB\tlane=i19\t' "$x" 2>/dev/null); c=$(printf '%s' "$l" | grep -c .)
  if [ "$c" != 1 ]; then refuse BINARIES "declare arm=QB lane=i19 line count $c (need 1): a missing or ambiguous pin input" PIN-INPUT
  else
    lp=$(printf '%s' "$l" | tr '\t' '\n' | sed -n 's/^lane_path=//p'); ls_=$(printf '%s' "$l" | tr '\t' '\n' | sed -n 's/^lane_sha256=//p'); lb=$(printf '%s' "$l" | tr '\t' '\n' | sed -n 's/^build_id=//p')
    [ "$lb" = 41e9bd90f0a03ecf ] && [ -f "$lp" ] && [ "$(sha256sum "$lp" | cut -c1-64)" = "$ls_" ] && ok BINARIES "QB i19-lane build $lb lane $lp sha256=$ls_" || fail BINARIES "QB i19 declare line: build '$lb' / $lp does not hash to $ls_"
  fi
fi
# HARNESS
[ "$(git -C "$CH" rev-parse HEAD 2>/dev/null)" = "$CH_SHA" ] && ok HARNESS "$CH $CH_SHA" || fail HARNESS "$CH is not at $CH_SHA"
if [ "$leg" = LANE-NLP5 ]; then [ "$(git -C "$IH" rev-parse HEAD 2>/dev/null)" = "$IH_SHA" ] && ok HARNESS "$IH $IH_SHA" || fail HARNESS "$IH is not at $IH_SHA"; fi
# DECODED: the kit manifest's files of the leg's problems = the corpus harness's copies
man="$HVB_DATA/decoded/cutest.MANIFEST.sha256"; t_dec=$(kv KIT-DECODED manifest_sha256)
if [ -f "$man" ] && [ "$(sha256sum "$man" | cut -c1-64)" = "$t_dec" ]; then
  : > "$work/dec"; for pb in $(cut -f2 "$roster" | sort -u); do grep -E "^[0-9a-f]{64}  \./$pb/" "$man" >> "$work/dec" || fail DECODED "$pb: not in the kit manifest"; done
  if [ -s "$work/dec" ] && (cd "$CH/.scratch/h3/decoded" 2>/dev/null && sha256sum -c --quiet "$work/dec" >/dev/null 2>&1); then ok DECODED "$(grep -c . "$work/dec") files of $(cut -f2 "$roster" | sort -u | grep -c .) problems equal the kit manifest (sha256=$t_dec) in $CH"
  else fail DECODED "the corpus harness's decoded files of the leg's problems differ from the kit manifest"; fi
else fail DECODED "$man absent or not hashing to the KIT-DECODED line ($t_dec)"; fi
# HOLDOUT (I-26 over the roster)
out=$(cd "$round" && "$PY" "$legs/holdout_check.py" --leg "$leg" --harness "$CH" --harness-sha "$CH_SHA" --task-file "$roster" 2>&1); hrc=$?
[ "$hrc" = 0 ] && ok HOLDOUT "$(echo "$out" | grep -E '^RESULT' | tail -1) over $(grep -c . "$roster") roster lines" \
  || fail HOLDOUT "I-26 rc $hrc: $(echo "$out" | grep -E '^(HOLDOUT|R-SELF|NONVAC|INPUT)' | head -2 | tr '\n' ' ')"
echo "ok   PREMISE none (D-5 names no premise used by the QB-only, no-re-run runcells2 leg $leg)"
# FREEZE (M-7)
fz=$(PYTHONPATH="$KITX" "$PY" "$legs/freeze_check.py" "$rtoml" 2>&1); fzrc=$?
[ "$fzrc" = 0 ] && ok FREEZE "$(echo "$fz" | grep -E '^FREEZE-OK' | head -1)" || refuse FREEZE "freeze_check rc $fzrc: $(echo "$fz" | grep -E '^FREEZE ' | head -1)" FREEZE
else
# ---- G1-B's table (D-7: I-19, I-21, I-25, I-26; the I-3 core; I-19's and I-25's declared closure; the data files they read)
HARNESS=/home/ghecht/Projects/hven-bench-qpdr-i19; HARNESS_SHA=56fa03fdf40acb38275f0a46058ddbd2da925f0e
REHEARSED_INSTR="legs/g1b_read.py legs/qpdcore.py legs/wall_rerun.sh legs/runcells_qpd.sh legs/holdout_check.py"
CLOSURE="tools/band.py tools/calib_extra.py tools/g1_control.py tools/diaglines.py tools/runcells2.py tools/tasks_pdiv26.tsv legs/lbuild/BINARIES-extra.txt legs/TOPOLOGY.txt"
DATA="legs/COLUMNS-QB-row.txt legs/MEASURE-COLUMNS.txt legs/diag/DIAG-COLUMNS.txt legs/g1b/tasks_g1bR.tsv legs/g1b/tasks_g1bS.tsv legs/g1b/decoded-i19.sha256 legs/PREMISES-RESOLVED.txt"
TASKS="tools/tasks_pdiv26.tsv legs/g1b/tasks_g1bR.tsv legs/g1b/tasks_g1bS.tsv"
PREMISES="P18"
repo_sub=$(git -C "$round" rev-parse --show-prefix)
for f in $REHEARSED_INSTR $CLOSURE $DATA; do
  p="$round/$f"; [ -f "$p" ] || { fail INSTRUMENT "$f missing"; continue; }
  b=$(git hash-object "$p"); hb=$(git -C "$round" rev-parse "HEAD:$repo_sub$f" 2>/dev/null)
  [ "$hb" = "$b" ] || { fail INSTRUMENT "$f working-tree blob $b != committed $hb (uncommitted or changed)"; continue; }
  case " $DATA " in *" $f "*) ok COMMITTED "$f $b"; continue ;; esac
  rs=$("$PY" "$legs/qpdcore.py" rself --rel "$f" --path "$p" --leg "$leg" 2>&1) \
    || { fail INSTRUMENT "$f: $(printf '%s\n' "$rs" | grep -E '^R-SELF ' | head -1 | sed 's/^R-SELF //')"; continue; }
  ok INSTRUMENT "$f $b (the line for leg $leg)"
done
ev="$legs/rehearsal/G1-B.txt"
if [ ! -f "$ev" ] || [ "$(git -C "$round" rev-parse "HEAD:${repo_sub}legs/rehearsal/G1-B.txt" 2>/dev/null)" != "$(git hash-object "$ev")" ]; then
  fail REHEARSAL "legs/rehearsal/G1-B.txt missing or not committed"
else
  for f in $REHEARSED_INSTR; do
    b=$(git hash-object "$round/$f")
    line=$(grep -E "^REHEARSED $f $b " "$ev" | tail -1)
    if [ -z "$line" ]; then fail REHEARSAL "$f: no REHEARSED line at its current blob $b"; continue; fi
    set -- $line; evf=$4; evs=$5; st=$6
    [ "$st" = PASS ] || { fail REHEARSAL "$f $b: evidence status $st (not all PASS)"; continue; }
    [ -f "$round/$evf" ] && [ "$(sha256sum "$round/$evf" | cut -c1-64)" = "$evs" ] && [ "$(git -C "$round" rev-parse "HEAD:$repo_sub$evf" 2>/dev/null)" = "$(git hash-object "$round/$evf")" ] \
      || { fail REHEARSAL "$f: evidence $evf missing, uncommitted or not hashing to $evs"; continue; }
    ok REHEARSAL "$f $b $evf PASS"
  done
fi
# ---- BINARIES (the leg's binaries: QB lane=i19 declare, QB+pdiv6 diag)
x="$round/legs/lbuild/BINARIES-extra.txt"
for k in "declare	arm=QB	lane=i19	" "diag	diag_id=QB+pdiv6	"; do
  l=$(grep -F "$k" "$x" 2>/dev/null); c=$(printf '%s' "$l" | grep -c .)
  [ "$c" = 0 ] && { refuse BINARIES "$(printf '%s' "$k" | tr '\t' ' ')line count 0 (need 1): a missing pin input (refusal class, C741 ruling 2)"; continue; }
  [ "$c" = 1 ] || { refuse BINARIES "$(printf '%s' "$k" | tr '\t' ' ')line count $c (need 1): an ambiguous pin input (refusal class, settler ruling 2026-12-03)"; continue; }
  lp=$(printf '%s' "$l" | tr '\t' '\n' | sed -n 's/^lane_path=//p'); ls_=$(printf '%s' "$l" | tr '\t' '\n' | sed -n 's/^lane_sha256=//p')
  [ -f "$lp" ] && [ "$(sha256sum "$lp" | cut -c1-64)" = "$ls_" ] && ok BINARIES "$lp $ls_" || fail BINARIES "$lp does not hash to its line ($ls_)"
done
# ---- harness at its sha; decoded instances equal the manifest; I-26 over the task lists
[ "$(git -C "$HARNESS" rev-parse HEAD 2>/dev/null)" = "$HARNESS_SHA" ] && ok HARNESS "$HARNESS $HARNESS_SHA" || fail HARNESS "$HARNESS is not at $HARNESS_SHA"
man="$round/legs/g1b/decoded-i19.sha256"
for pb in $(cat $(printf "$round/%s " $TASKS) | cut -f2 | sort -u); do
  [ -f "$HARNESS/.scratch/h3/decoded/$pb/libpb.so" ] || fail DECODED "$pb: no decoded libpb.so"
  grep -q "  $pb/libpb.so\$" "$man" || fail DECODED "$pb: not in the decoded manifest"
done
if (cd "$HARNESS/.scratch/h3/decoded" 2>/dev/null && sha256sum -c --quiet <(grep -v '^#' "$man") >/dev/null 2>&1); then ok DECODED "$(grep -c '  ' "$man") files equal legs/g1b/decoded-i19.sha256"
else fail DECODED "the decoded instances differ from legs/g1b/decoded-i19.sha256"; fi
for t in $TASKS; do
  out=$(cd "$round" && "$PY" "$legs/holdout_check.py" --leg "$leg" --harness "$HARNESS" --harness-sha "$HARNESS_SHA" --task-file "$round/$t" 2>&1); hrc=$?
  [ "$hrc" = 0 ] && ok HOLDOUT "$t: $(echo "$out" | grep -E '^RESULT')" || fail HOLDOUT "$t: I-26 rc $hrc: $(echo "$out" | grep -E '^HOLDOUT' | head -2 | tr '\n' ' ')"
done
# ---- premises
pr="$round/legs/PREMISES-RESOLVED.txt"
for P in $PREMISES; do premise_check "$P" ""; done
fi
echo "SUMMARY leg $leg failing checks: $bad refusals: $ref"
[ "$ref" = 0 ] || { echo "RESULT preflight rc=2 $rtok"; exit 2; }
[ "$bad" = 0 ] && { echo "RESULT preflight rc=0"; exit 0; } || { echo "RESULT preflight rc=1"; exit 1; }
