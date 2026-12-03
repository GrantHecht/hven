#!/usr/bin/env bash
# l5b_r3.sh <B8|RD8> --cells <list> --store <ROOT ending store-l5b | store-l5b-rerun> [--dry]   (INTERPRETATIONS-r4 reading 21; C755)
# One L5b slice: the arm's listed NLP-46 cells through l5b_r3.py.  Run it as
#   ~/.local/bin/box-lane --exclusive -- setsid -w bash l5b_r3.sh <arm> ...
# (one exclusive hold per arm; nothing inside takes box-lane again).  The slice is bounded at 5400 s (90 min).
#   rc 2: unknown arm; not inside an exclusive hold (BOX_LANE != all, unless --dry); a non-empty <ROOT>/NLP-46/<arm>; no
#         tier-assignment.csv; a refusal or a timeout of l5b_r3.py; a 100%-error or empty store (postcheck).   rc 1: some error rows.
set -uo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$here/env_r3.sh"
arm="${1:-}"; shift || true
cells=""; store=""; dry=0
while [ $# -gt 0 ]; do case "$1" in --cells) cells="$2"; shift 2 ;; --store) store="$2"; shift 2 ;; --dry) dry=1; shift ;; *) echo "l5b_r3: unknown argument $1" >&2; exit 2 ;; esac; done
case "$arm" in B8|RD8) ;; *) echo "l5b_r3: arm '$arm' is not B8 or RD8" >&2; exit 2 ;; esac
[ "$dry" = 1 ] || [ "${BOX_LANE:-}" = all ] || { echo "l5b_r3: run inside box-lane --exclusive (BOX_LANE=all), got '${BOX_LANE:-}'" >&2; exit 2; }
[ -f "$cells" ] || { echo "l5b_r3: --cells $cells is missing" >&2; exit 2; }
case "$(basename "$store")" in store-l5b|store-l5b-rerun) ;; *) echo "l5b_r3: store root '$store' is not store-l5b or store-l5b-rerun" >&2; exit 2 ;; esac
[ -f "$store/NLP-46/tier-assignment.csv" ] || { echo "l5b_r3: $store/NLP-46/tier-assignment.csv is missing" >&2; exit 2; }
if [ "$dry" = 0 ] && [ -d "$store/NLP-46/$arm" ] && [ -n "$(ls -A "$store/NLP-46/$arm")" ]; then
  echo "l5b_r3: $store/NLP-46/$arm is non-empty (fresh arm only; to resume, remove the incomplete arm directory)" >&2; exit 2; fi
hb="$SCR/harness-binaries.txt"
[ -f "$hb" ] || { echo "l5b_r3: $hb is missing" >&2; exit 2; }
line="$(grep "^declare $arm " "$hb")" || { echo "l5b_r3: harness-binaries.txt has no line for $arm" >&2; exit 2; }
bin="$(echo "$line" | tr ' ' '\n' | grep '^bin=' | cut -d= -f2-)"; prefix="$(echo "$line" | tr ' ' '\n' | grep '^prefix=' | cut -d= -f2-)"; sha="$(echo "$line" | awk '{print $(NF-1)}')"
[ -x "$bin" ] && [ -d "$prefix" ] || { echo "l5b_r3: lane $bin or prefix $prefix missing" >&2; exit 2; }
pin="$(grep "^declare $arm " "$BINARIES" | tr ' ' '\n' | grep '^lane_sha256=' | cut -d= -f2)"
have="$(sha256sum "$bin" | awk '{print $1}')"
[ -n "$pin" ] && [ "$have" = "$pin" ] || { echo "l5b_r3: lane binary sha256 $have != BINARIES lane_sha256 '$pin' for $arm" >&2; exit 2; }
cells="$(cd "$(dirname "$cells")" && pwd)/$(basename "$cells")"
echo "L5B_R3 $arm start $(date -Is) pid=$$ BOX_LANE=${BOX_LANE:-} MKL_NUM_THREADS=$MKL_NUM_THREADS store=$store cells=$cells dry=$dry lane_sha256=$have"
dryarg=(); [ "$dry" = 1 ] && dryarg=(--dry)
( cd "$BENCH" && timeout 5400 "$PY" "$here/l5b_r3.py" "$arm" --store "$store" --cells "$cells" --binary "$bin" --binaries "$hb" --hven-sha "$sha" --hven-prefix "$prefix" "${dryarg[@]}" )
rc=$?
echo "L5B_R3 $arm nlp46 rc=$rc $(date -Is)"
[ "$rc" = 124 ] && echo "l5b_r3: slice exceeded 5400 s; remove $store/NLP-46/$arm and re-run the slice" >&2
[ "$dry" = 1 ] && exit "$rc"
[ "$rc" = 0 ] || exit 2
python3 "$here/postcheck_r3.py" "$store" "$arm" NLP-46; prc=$?
[ "$prc" = 2 ] && exit 2
echo "L5B_R3_DONE $arm $(date -Is)"
exit "$prc"
