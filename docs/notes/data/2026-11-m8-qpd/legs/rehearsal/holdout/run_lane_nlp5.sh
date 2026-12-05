#!/usr/bin/env bash
# Rehearsal of I-26 legs/holdout_check.py FOR LEG LANE-NLP5 (DECLARATION-QPD-EXEC A-6; settler ruling C757 item 3): the cases of
# run.sh (D-13 cases 14, 16, 36, NONVAC) at the leg-scoped blob, every call with --leg LANE-NLP5, plus the LANE-NLP5 positive
# control (tools/tasks_nlp5_x.tsv: the five NLP5 names, TRAIN) and a leg-scope case (--leg G1-B at this blob: R-SELF).
# Derived from run.sh (the G1-B-blob rehearsal, unchanged).
# Inputs are the committed files of this directory (and tools/tasks_pdiv26.tsv taken from qpd 846377366 by blob).
# Every case checks the rc, the token AND a case-specific line, and every input is checked to be non-vacuous first
# (the name really is HOLDOUT/unknown in the pin, the patch really changed the pin), so no case can pass on the wrong path.
#   HVB_DATA=... run.sh   (from anywhere; uses the pinned interpreter)
set -uo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd); legs=$(cd "$here/../.." && pwd); round=$(dirname "$legs")
repo=$(git -C "$here" rev-parse --show-toplevel)
PY="$HVB_DATA/venvs/kit-p5/bin/python"; INST="$legs/holdout_check.py"
HB=/home/ghecht/Projects/hven-bench; HSHA=56fa03fdf40acb38275f0a46058ddbd2da925f0e; HARN=/home/ghecht/Projects/hven-bench-qpdr-i19
mkdir -p "$TMPDIR"; tmp=$(mktemp -d "$TMPDIR/holdout-lane-nlp5.XXXX"); fails=0; n=0
echo "REHEARSAL I-26 holdout_check.py blob $(git hash-object "$INST") commit $(git -C "$repo" rev-parse HEAD) utc $(date -u +%Y-%m-%dT%H:%M:%SZ) host $(hostname)"
pre() { if ! eval "$2"; then echo "PRECONDITION-FAIL $1: $2"; fails=$((fails+1)); return 1; fi; echo "PRECONDITION ok $1: $2"; }
case_() {  # case_ ID EXPECT_RC EXPECT_TOKEN REQUIRED_REGEX -- argv...
  local id="$1" erc="$2" etok="$3" req="$4"; shift 5; n=$((n+1))
  local out; out=$("$@" 2>&1); local rc=$?
  echo "----- case $id: $*"; echo "$out" | sed 's/^/    /'
  local res; res=$(echo "$out" | grep '^RESULT holdout_check' | tail -1)
  if [ "$rc" = "$erc" ] && { [ -z "$etok" ] || echo "$res" | grep -qw -- "$etok"; } && echo "$out" | grep -qE -- "$req"; then
    echo "CASE $id PASS rc=$rc token=${etok:--} line~/$req/"
  else
    echo "CASE $id FAIL rc=$rc (want $erc) token want ${etok:--} line~/$req/"; fails=$((fails+1))
  fi
}
H=(--leg LANE-NLP5 --harness "$HARN" --harness-sha "$HSHA")
pdiv="$tmp/tasks_pdiv26.tsv"; git -C "$repo" cat-file blob d214416a660b71e1d1bdba2c3277adfcf6f9a220 > "$pdiv"
pre pdiv-blob "[ \"\$(git hash-object $pdiv)\" = d214416a660b71e1d1bdba2c3277adfcf6f9a220 ] && [ \$(grep -c . $pdiv) = 104 ]"
pin="$HARN/sets/split-v1.json"; sdp="$HARN/sets/cutest-small-dense.json"
pyq() { "$PY" -c "import json,sys; $1"; }

# LANE-NLP5 positive control: the five NLP5 names of tools/tasks_nlp5_x.tsv (blob a2508b8b), all TRAIN
nlp5="$round/tools/tasks_nlp5_x.tsv"
pre nlp5-blob "git hash-object $nlp5 | grep -q '^a2508b8b' && [ \$(cut -f2 $nlp5 | sort -u | grep -c .) = 5 ]"
case_ lane-pos 0 "" "^TRAIN 5 name\(s\)" -- "$PY" "$INST" "${H[@]}" --task-file "$nlp5"
# leg scope: the same blob called for G1-B (whose line pins the older blob) is refused
case_ lane-scope 2 R-SELF "^R-SELF legs/holdout_check.py blob [0-9a-f]{40} != [0-9a-f]{40}, the INSTRUMENTS.txt line for leg G1-B" -- "$PY" "$INST" --leg G1-B --harness "$HARN" --harness-sha "$HSHA" --task-file "$nlp5"
# 16: positive controls -- the declared G1-B task file (20 names) and a pairs list mixing sets
case_ 16a 0 "" "^TRAIN 20 name\(s\)" -- "$PY" "$INST" "${H[@]}" --task-file "$pdiv"
case_ 16b 0 "" "^TRAIN 3 name\(s\)" -- "$PY" "$INST" "${H[@]}" --pairs "$here/case16-train.pairs"
# 36(a): a task file with hs001 (HOLDOUT in split-v1.json)
pre 36a-holdout "pyq \"d=json.load(open('$pin')); sys.exit(0 if any(a['problem']=='hs001' and a['split']=='HOLDOUT' for a in d['assignments']) else 1)\""
case_ 36a 2 HOLDOUT "^HOLDOUT hs/hs001 is a HOLDOUT member" -- "$PY" "$INST" "${H[@]}" --task-file "$here/case36a-hs001.tsv"
# 36(b): a store with a row for a HOLDOUT name (READING7)
pre 36b-holdout "pyq \"d=json.load(open('$pin')); sys.exit(0 if any(a['problem']=='READING7' and a['split']=='HOLDOUT' for a in d['assignments']) else 1)\""
case_ 36b 2 HOLDOUT "^HOLDOUT cutest/READING7 is a HOLDOUT member" -- "$PY" "$INST" "${H[@]}" --store "$here/store36b"
# 36(c): an unknown name
pre 36c-unknown "! grep -rq NOSUCHPROB $HARN/sets"
case_ 36c 2 HOLDOUT "^HOLDOUT cutest/NOSUCHPROB is in no committed set pin" -- "$PY" "$INST" "${H[@]}" --pairs "$here/case36c-unknown.pairs"
# 36(d): split-v1.json altered so that split.py --verify fails (patch applied in a throwaway worktree of hven-bench at 56fa03f)
wt="$tmp/harness-d"; git -C "$HB" worktree add -q --detach "$wt" "$HSHA"
before=$(sha256sum "$wt/sets/split-v1.json" | cut -d' ' -f1)
(cd "$wt" && patch -p1 --no-backup-if-mismatch < "$here/case36d-split-pin.patch"); prc=$?
after=$(sha256sum "$wt/sets/split-v1.json" | cut -d' ' -f1)
pre 36d-patch-applied "[ $prc = 0 ] && [ '$before' != '$after' ] && [ \"\$(git -C $wt diff --name-only)\" = sets/split-v1.json ]"
case_ 36d 2 HOLDOUT "^HOLDOUT PIN-VERIFY harness schema/split.py --verify rc 1" -- "$PY" "$INST" --leg LANE-NLP5 --harness "$wt" --harness-sha "$HSHA" --task-file "$pdiv"
git -C "$HB" worktree remove --force "$wt"
# 36(e): a small-dense HOLDOUT name (holdout_guard.py rc 3)
pre 36e-sd-holdout "pyq \"d=json.load(open('$sdp')); sys.exit(0 if any(e['problem']=='ACOPP14' and e['split']=='HOLDOUT' for e in d['problems']) else 1)\""
case_ 36e 2 HOLDOUT "^GUARD harness schema/holdout_guard.py on 1 small-dense name\(s\): rc 3" -- "$PY" "$INST" "${H[@]}" --pairs "$here/case36e-sd-holdout.pairs"
# non-vacuity (D-6.1 rc 3): no name read
case_ nonvac 3 NONVAC "^NONVAC no problem name was read" -- "$PY" "$INST" "${H[@]}" --pairs "$here/case-nonvac-empty.pairs"
# 14: R-SELF -- (i) the instrument with one comment line appended; (ii) INSTRUMENTS.txt without the instrument's line
m="$tmp/mirror"; mkdir -p "$m/legs"; cp -r "$legs/interp" "$m/legs/"; cp "$round/INSTRUMENTS.txt" "$m/INSTRUMENTS.txt"
cp "$legs/qpdcore.py" "$m/legs/qpdcore.py"; cp "$legs/MEASURE-COLUMNS.txt" "$legs/COLUMNS-QB-row.txt" "$m/legs/" 2>/dev/null
cp "$INST" "$m/legs/holdout_check.py"; echo "# rehearsal case 14: one appended comment line" >> "$m/legs/holdout_check.py"
pre 14i-differs "! cmp -s $INST $m/legs/holdout_check.py"
case_ 14i 2 R-SELF "^R-SELF legs/holdout_check.py blob [0-9a-f]{40} != [0-9a-f]{40}, the INSTRUMENTS.txt line for leg LANE-NLP5" -- "$PY" "$m/legs/holdout_check.py" "${H[@]}" --task-file "$pdiv"
cp "$INST" "$m/legs/holdout_check.py"; grep -v ' legs/holdout_check\.py ' "$round/INSTRUMENTS.txt" > "$m/INSTRUMENTS.txt"
pre 14ii-line-removed "grep -q ' legs/holdout_check\.py ' $round/INSTRUMENTS.txt && ! grep -q 'legs/holdout_check\.py' $m/INSTRUMENTS.txt"
case_ 14ii 2 R-SELF "^R-SELF INSTRUMENTS.txt has no blob line for legs/holdout_check.py" -- "$PY" "$m/legs/holdout_check.py" "${H[@]}" --task-file "$pdiv"
rm -rf "$tmp"
echo "REHEARSAL I-26 leg=LANE-NLP5 cases=$n fails=$fails rc=$([ $fails = 0 ] && echo 0 || echo 1)"
[ "$fails" = 0 ]
