#!/usr/bin/env bash
# l5_r3.sh <RD8|RD8ON> --cells <gate-r3/L5/L5-cells.txt> [--dry]    (DECLARATION-QPCS-legs-r3 r3-4 row L5, r3-10; r4)
# One L5 slice: the arm's L5 NLP-46 cells (l5_r3.py: exclusive phase, one `box-lane --exclusive` per base-label leg), then the arm's SENS-Q
# (sensq_r3.sh under its own `box-lane --exclusive`), into .scratch/legs-r3/store-l5.  The box is released between every step, so other
# work can queue between them; a slice (one arm) is well under the 60-90 min slice bound.  SENS-Q rows are taken as the leg says; the L5
# report reads no SENS-Q wall (r3-4.9 names no SENS-Q wall source; INTERPRETATIONS-r4 reading 8), so no SENS-Q wall is quoted.
#   rc 2: unknown arm; run inside box-lane; a non-empty store-l5/NLP-46/<arm> or store-l5/sensq/<arm>.*; no tier-assignment.csv; a step's
#         refusal.   rc 1: some error rows (postcheck) or a SENS-Q CELL_FAIL / row count.   Not run under box-lane itself.
set -uo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$here/env_r3.sh"
export PATH="$HOME/.local/bin:$PATH"
arm="${1:-}"; shift || true
cells=""; dry=0
while [ $# -gt 0 ]; do case "$1" in --cells) cells="$2"; shift 2 ;; --dry) dry=1; shift ;; *) echo "l5_r3: unknown argument $1" >&2; exit 2 ;; esac; done
case "$arm" in RD8|RD8ON) ;; *) echo "l5_r3: arm '$arm' is not RD8 or RD8ON" >&2; exit 2 ;; esac
[ -z "${BOX_LANE:-}" ] || { echo "l5_r3: run outside box-lane (each step takes its own --exclusive acquisition)" >&2; exit 2; }
[ -f "$cells" ] || { echo "l5_r3: --cells $cells is missing" >&2; exit 2; }
store="$SCR/store-l5"
[ -f "$store/NLP-46/tier-assignment.csv" ] || { echo "l5_r3: $store/NLP-46/tier-assignment.csv is missing" >&2; exit 2; }
if [ "$dry" = 0 ]; then
  [ -d "$store/NLP-46/$arm" ] && [ -n "$(ls -A "$store/NLP-46/$arm")" ] && { echo "l5_r3: $store/NLP-46/$arm is non-empty (fresh store only)" >&2; exit 2; }
  for x in csv log prov; do [ -e "$store/sensq/$arm.$x" ] && { echo "l5_r3: $store/sensq/$arm.$x exists (fresh store only)" >&2; exit 2; }; done
fi
hb="$SCR/harness-binaries.txt"
[ -f "$hb" ] || python3 "$here/harness_binaries_r3.py" "$BINARIES" "$hb" || exit 2
line="$(grep "^declare $arm " "$hb")" || { echo "l5_r3: harness-binaries.txt has no line for $arm" >&2; exit 2; }
bin="$(echo "$line" | tr ' ' '\n' | grep '^bin=' | cut -d= -f2-)"; prefix="$(echo "$line" | tr ' ' '\n' | grep '^prefix=' | cut -d= -f2-)"; sha="$(echo "$line" | awk '{print $(NF-1)}')"
[ -x "$bin" ] && [ -d "$prefix" ] || { echo "l5_r3: lane $bin or prefix $prefix missing" >&2; exit 2; }
cells="$(cd "$(dirname "$cells")" && pwd)/$(basename "$cells")"
echo "L5_R3 $arm start $(date -Is) pid=$$ store=$store cells=$cells dry=$dry"
dryarg=(); [ "$dry" = 1 ] && dryarg=(--dry)
( cd "$BENCH" && "$PY" "$here/l5_r3.py" "$arm" --store "$store" --cells "$cells" --binary "$bin" --binaries "$hb" --hven-sha "$sha" --hven-prefix "$prefix" "${dryarg[@]}" )
rc=$?
echo "L5_R3 $arm nlp46 rc=$rc $(date -Is)"
[ "$dry" = 1 ] && exit "$rc"
[ "$rc" = 0 ] || exit 2
python3 "$here/postcheck_r3.py" "$store" "$arm" NLP-46; prc=$?
[ "$prc" = 2 ] && exit 2
echo "L5_R3 $arm sensq start $(date -Is)"
box-lane --exclusive -- bash "$here/sensq_r3.sh" "$arm" --store "$store"; src=$?
echo "L5_R3 $arm sensq rc=$src $(date -Is)"
[ "$src" = 0 ] || exit "$src"
echo "L5_R3_DONE $arm $(date -Is)"
exit "$prc"
