#!/usr/bin/env bash
# rehearse_l5b_r3.sh -- rehearsal of runner-r3/l5b_r3.sh + l5b_r3.py (dry: plans only, no box, no row).  Writes to stdout.
set -u
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(git -C "$here" rev-parse --show-toplevel)"
T=/home/ghecht/hvb-data/tmp/qpcs-l5b
cells="$here/../gate-r3/L5/L5-cells.txt"
b() { git -C "$root" hash-object "$1"; }
echo "# rehearsal of runner-r3/l5b_r3.sh + l5b_r3.py (INTERPRETATIONS-r4 reading 21; dry: plans only, no box, no row)"
echo "# l5b_r3.sh blob=$(b "$here/l5b_r3.sh") l5b_r3.py blob=$(b "$here/l5b_r3.py") driver blob=$(b "$here/rehearse_l5b_r3.sh")"
echo "# host=$(hostname) utc=$(date -u +%Y-%m-%dT%H:%M:%SZ) qpcs-m8=$(git -C "$root" rev-parse HEAD) cells=gate-r3/L5/L5-cells.txt sha256=$(sha256sum "$cells" | cut -c1-16)"
fails=0
case_() { # name expected_rc expect_grep -- cmd...
  local name="$1" erc="$2" pat="$3"; shift 4
  local out; out="$(env -u BOX_LANE "$@" 2>&1)"; local rc=$?
  printf '%s\n' "$out" | sed 's/^/  | /'
  local ok=PASS
  [ "$rc" = "$erc" ] || ok=FAIL
  [ -z "$pat" ] || printf '%s\n' "$out" | grep -q -- "$pat" || ok=FAIL
  [ "$ok" = PASS ] || fails=$((fails+1))
  echo "CASE $name expected_rc=$erc observed_rc=$rc expect='$pat' verdict=$ok"
}
case_ dry-B8 0 "L5B_DRY B8 legs=2 cells_listed=28 cells_planned=28 unmatched=\[\] corun_legs=0" -- bash "$here/l5b_r3.sh" B8 --cells "$cells" --store $T/store-l5b --dry
case_ dry-RD8 0 "L5B_DRY RD8 legs=2 cells_listed=28 cells_planned=28 unmatched=\[\] corun_legs=0" -- bash "$here/l5b_r3.sh" RD8 --cells "$cells" --store $T/store-l5b --dry
case_ dry-legs-not-boxlane-wrapped 0 "boxlane_wrapped=False corun=False" -- bash "$here/l5b_r3.sh" B8 --cells "$cells" --store $T/store-l5b --dry
case_ arm-RD8ON-refused 2 "is not B8 or RD8" -- bash "$here/l5b_r3.sh" RD8ON --cells "$cells" --store $T/store-l5b --dry
case_ outside-exclusive-refused 2 "run inside box-lane --exclusive" -- bash "$here/l5b_r3.sh" B8 --cells "$cells" --store $T/store-l5b
case_ lane-hold-not-exclusive-refused 2 "run inside box-lane --exclusive" -- env BOX_LANE=0 bash "$here/l5b_r3.sh" B8 --cells "$cells" --store $T/store-l5b
case_ py-outside-exclusive-refused 1 "must run inside" -- bash -c "cd /home/ghecht/Projects/hven-bench-qpcs && /home/ghecht/Projects/hven-bench-qpc/.scratch/venv/bin/python $here/l5b_r3.py B8 --store $T/store-l5b --cells $cells --binary x --binaries x --hven-sha x --hven-prefix x"
case_ wrong-store-root-refused 2 "is not store-l5b or store-l5b-rerun" -- bash "$here/l5b_r3.sh" B8 --cells "$cells" --store $T/store-l5 --dry
case_ cells-missing-refused 2 "is missing" -- bash "$here/l5b_r3.sh" B8 --cells "$T/nonexistent.txt" --store $T/store-l5b --dry
printf '# planted\nNLP-46 cutest/NOSUCHPROB/hven-sqp/default\n' > $T/cells-unknown.txt
case_ cell-not-in-corpus-refused 2 "unmatched=\[('NOSUCHPROB', 'default')\]" -- bash "$here/l5b_r3.sh" B8 --cells $T/cells-unknown.txt --store $T/store-l5b --dry
sed 's/lane_sha256=6c4163c4/lane_sha256=00000000/' "$here/BINARIES.txt" > $T/BINARIES-planted.txt
case_ lane-sha-mismatch-refused 2 "lane binary sha256" -- env BINARIES=$T/BINARIES-planted.txt bash "$here/l5b_r3.sh" B8 --cells "$cells" --store $T/store-l5b --dry
echo "RESULT rehearse_l5b_r3 fail=$fails"
exit $((fails>0))
