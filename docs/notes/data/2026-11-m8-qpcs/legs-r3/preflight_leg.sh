#!/usr/bin/env bash
# preflight_leg.sh <leg> [instruments-file]   (DECLARATION-QPCS-legs-r3 r3-4.12; r4)
#
# rc 0 iff every instrument r3-4 lists for <leg> has a line in INSTRUMENTS.txt (leg, path, blob sha, rehearsal evidence path, stage-2
# commit sha), the working-tree git blob sha of each equals its line, and each line's rehearsal evidence file exists, cites the
# instrument's path and blob sha in its first 30 lines, holds at least one PASS case line and no FAIL case line.  A case line is
# `CASE ... verdict=PASS|FAIL` (or a `CASE ...` line whose last token is PASS|FAIL).
# rc 1 otherwise (tokens INSTR-MISSING, INSTR-BLOB, EVIDENCE); rc 2 on an unknown leg, a missing INSTRUMENTS.txt, or this script's own
# blob sha not matching its INSTRUMENTS line (token R-SELF).  Prints its own blob sha and a provenance stamp first.  The optional second
# argument selects another INSTRUMENTS file (used by the rehearsal); the default is INSTRUMENTS.txt next to this script.
set -u
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(git -C "$here" rev-parse --show-toplevel)" || { echo "R-SELF cannot find the repository"; exit 2; }
rel() { python3 -c 'import os,sys; print(os.path.relpath(os.path.realpath(sys.argv[1]), os.path.realpath(sys.argv[2])))' "$1" "$root"; }
D="docs/notes/data/2026-11-m8-qpcs"
me="$here/$(basename "${BASH_SOURCE[0]}")"
merel="$(rel "$me")"
meblob="$(git -C "$root" hash-object "$me")"
echo "INSTRUMENT $merel blob=$meblob leg=${1:-?}"
echo "STAMP toolchain=bash${BASH_VERSION};$(git --version) host=$(hostname) utc=$(date -u +%Y-%m-%dT%H:%M:%SZ) qpcs-m8=$(git -C "$root" rev-parse HEAD)"
leg="${1:-}"
instr="${2:-$here/INSTRUMENTS.txt}"
# the instruments r3-4 lists per leg (the supporting module r3core.py rides with every leg that uses it)
case "$leg" in
  L0)  want="$D/legs-r3/ctest_passset.py $D/legs-r3/c2_static_guard.py" ;;
  L1|L2) want="$D/legs-r3/qpcs_compare_r3.py $D/legs-r3/sensq_compare_r3.py $D/legs-r3/r3core.py" ;;
  L2W) want="$D/legs-r3/l2w_cells_r3.py $D/legs-r3/qpcs_compare_r3.py $D/legs-r3/r3core.py" ;;
  L3)  want="$D/legs-r3/qpcs_l3_reader.py $D/legs-r3/sensq_compare_r3.py $D/legs-r3/r3core.py" ;;
  L4)  want="$D/legs-r3/l4_identity.sh tests/qp/witness_replay/compare_l4.py" ;;
  L5)  want="$D/legs-r3/l5_cells_r3.py $D/legs-r3/qpcs_l5_report.py $D/legs-r3/r3core.py" ;;
  L6)  want="tests/qp/witness_mutations/run_mutations.py" ;;   # run_l4_mutations.py declares no rc and no bar (r3-4.10): not a preflight instrument (INTERPRETATIONS-r4 reading 15)
  L7)  want="$D/legs-r3/l7_check.py" ;;
  *) echo "R-SELF unknown leg '$leg' (L0 L1 L2 L2W L3 L4 L5 L6 L7)"; exit 2 ;;
esac
want="$want $D/legs-r3/preflight_leg.sh"
[ -f "$instr" ] || { echo "R-SELF INSTRUMENTS file $instr is missing"; exit 2; }
# R-SELF: this script's own line for this leg
line="$(awk -v l="$leg" -v p="$merel" '$1==l && $2==p {print}' "$instr")"
[ "$(printf '%s\n' "$line" | grep -c .)" = 1 ] || { echo "R-SELF INSTRUMENTS has no unique line for $merel at leg $leg"; exit 2; }
[ "$(echo "$line" | awk '{print $3}')" = "$meblob" ] || { echo "R-SELF $merel blob $meblob != INSTRUMENTS $(echo "$line" | awk '{print $3}')"; exit 2; }
rc=0
for p in $want; do
  line="$(awk -v l="$leg" -v p="$p" '$1==l && $2==p {print}' "$instr")"
  n="$(printf '%s\n' "$line" | grep -c .)"
  if [ "$n" != 1 ]; then echo "INSTR-MISSING $p has $n INSTRUMENTS lines at leg $leg (need exactly 1)"; rc=1; continue; fi
  blob="$(echo "$line" | awk '{print $3}')"; ev="$(echo "$line" | awk '{print $4}')"; cm="$(echo "$line" | awk '{print $5}')"
  if [ ! -f "$root/$p" ]; then echo "INSTR-BLOB $p does not exist in the working tree"; rc=1; continue; fi
  have="$(git -C "$root" hash-object "$root/$p")"
  [ "$have" = "$blob" ] || { echo "INSTR-BLOB $p working-tree blob $have != INSTRUMENTS $blob"; rc=1; continue; }
  git -C "$root" cat-file -e "$cm^{commit}" 2>/dev/null || { echo "INSTR-BLOB $p stage-2 commit $cm does not resolve"; rc=1; continue; }
  if [ ! -f "$root/$ev" ]; then echo "EVIDENCE $p rehearsal evidence $ev does not exist"; rc=1; continue; fi
  if ! head -30 "$root/$ev" | grep -q "$p" || ! head -30 "$root/$ev" | grep -q "$blob"; then echo "EVIDENCE $p: $ev does not cite the instrument path and blob $blob in its first 30 lines"; rc=1; continue; fi
  if grep -Eq '^CASE .*(verdict=FAIL|[[:space:]]FAIL[[:space:]]*$)|^FAIL' "$root/$ev"; then echo "EVIDENCE $p: $ev holds a FAIL case"; rc=1; continue; fi
  grep -Eq 'verdict=PASS|[[:space:]]PASS[[:space:]]*$' "$root/$ev" || { echo "EVIDENCE $p: $ev holds no PASS case"; rc=1; continue; }
  echo "OK $p blob=$blob evidence=$ev commit=$cm"
done
echo "RESULT preflight_leg $leg rc=$rc"
exit $rc
