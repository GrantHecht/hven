#!/usr/bin/env bash
# run_arm_r3.sh <B8|X8|RD8|RD8ON> --store ROOT [--corpora a,b] [--phase corun|exclusive|all] [--health]
# (DECLARATION-QPCS-legs-r3 r3-2 / r3-10).  One arm's counter legs into a store root, through the harness's `i19_run.py arm` (every leg is its
# own box-lane acquisition; co-run legs one process per pinned physical core, `--exclusive` only on the exclusive tier).  --health runs
# health_r3.py instead (one cell per (set, base label)).
#   rc 2: unknown arm; a root whose basename is not store / store-l2w / store-l5 / health*; a missing BINARIES line or lane/prefix; an arm
#         directory <ROOT>/<corpus>/<arm> that exists and is non-empty; run inside box-lane (legs take their own acquisition); a 100%-error
#         or empty corpus after the run (postcheck_r3.py).   rc 1: some error rows.
# --health-one-lane (health cells only, co-run phase, RESUMING a partly filled health store: only missing cells are planned) holds ONE box-lane
# acquisition for the whole arm instead of one per leg.  Not run under box-lane itself.
set -uo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$here/env_r3.sh"
arm="${1:-}"; shift || true
store=""; corpora="TRAIN-238,CAP-238-1,CAP-238-01,NLP-46"; phase=all; health=0; onelane=0
while [ $# -gt 0 ]; do case "$1" in
  --store) store="$2"; shift 2 ;; --corpora) corpora="$2"; shift 2 ;; --phase) phase="$2"; shift 2 ;; --health) health=1; shift ;; --health-one-lane) health=1; onelane=1; shift ;;
  *) echo "run_arm_r3: unknown argument $1" >&2; exit 2 ;; esac; done
case "$arm" in B8|X8|RD8|RD8ON) ;; *) echo "run_arm_r3: arm '$arm' is not B8 X8 RD8 RD8ON" >&2; exit 2 ;; esac
[ -n "$store" ] || { echo "run_arm_r3: --store is required" >&2; exit 2; }
[ -z "${BOX_LANE:-}" ] || { echo "run_arm_r3: run outside box-lane (each leg takes its own acquisition)" >&2; exit 2; }
case "$(basename "$store")" in store|store-l2w|store-l5|health*) ;; *) echo "run_arm_r3: store root $store is not store, store-l2w, store-l5 or health*" >&2; exit 2 ;; esac
store="$(mkdir -p "$store" && cd "$store" && pwd)"
[ -f "$BINARIES" ] || { echo "run_arm_r3: $BINARIES is missing" >&2; exit 2; }
grep -q "^declare $arm " "$BINARIES" || { echo "run_arm_r3: BINARIES has no line for $arm" >&2; exit 2; }
IFS=, read -ra cs <<< "$corpora"
for c in "${cs[@]}"; do
  if [ "$onelane" = 0 ] && [ -d "$store/$c/$arm" ] && [ -n "$(ls -A "$store/$c/$arm")" ]; then echo "run_arm_r3: $store/$c/$arm exists and is non-empty (fresh store roots only)" >&2; exit 2; fi
done
hb="$SCR/harness-binaries.txt"
[ -f "$hb" ] || python3 "$here/harness_binaries_r3.py" "$BINARIES" "$hb" || exit 2
line="$(grep "^declare $arm " "$hb")"
bin="$(echo "$line" | tr ' ' '\n' | grep '^bin=' | cut -d= -f2-)"; prefix="$(echo "$line" | tr ' ' '\n' | grep '^prefix=' | cut -d= -f2-)"; sha="$(echo "$line" | awk '{print $(NF-1)}')"
[ -x "$bin" ] && [ -d "$prefix" ] || { echo "run_arm_r3: lane $bin or prefix $prefix missing" >&2; exit 2; }
echo "RUN_ARM_R3 $arm start $(date -Is) pid=$$ store=$store corpora=$corpora phase=$phase health=$health"
cd "$BENCH" || exit 2
if [ "$health" = 1 ]; then
  extra=(); wrap=(); [ "$onelane" = 1 ] && { extra=(--one-lane); wrap=(box-lane --); }
  "${wrap[@]}" "$PY" "$here/health_r3.py" "${extra[@]}" "$arm" --store "$store" --binary "$bin" --binaries "$hb" --hven-sha "$sha" --hven-prefix "$prefix" --corpora "$corpora" --phase "$phase"
else
  "$PY" "$BENCH/tu/i19_run.py" arm "$arm" --store "$store" --binary "$bin" --hven-sha "$sha" --hven-prefix "$prefix" --binaries "$hb" --corpora "$corpora" --phase "$phase"
fi
rc=$?
echo "RUN_ARM_R3 $arm harness rc=$rc $(date -Is)"
[ "$rc" = 0 ] || exit "$rc"
python3 "$here/postcheck_r3.py" "$store" "$arm" "${cs[@]}"
exit $?
