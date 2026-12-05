#!/usr/bin/env bash
# QPD leg L-MUT (DECLARATION-QPD D-7) on the kit: a shim, no logic.  RUNNER_OUTPUT is qpd_mutations.py's output at H.
#   l_mut.sh RUNNER_OUTPUT -> I-7 verdict (hvcheck mutations, QPD table), recorded as precondition L-MUT
set -euo pipefail
legs=$(cd "$(dirname "$0")" && pwd); round="$legs/../round.toml"; hvb=(${HVB:-python3 -m hvb})
out="${HVB_RESULT_DIR:?}/L-MUT.hvcheck.json"
"$legs/mut_verdict.py" --output "${1:?RUNNER_OUTPUT}" --out "$out" || true
exec "${hvb[@]}" precondition record "$round" L-MUT --from "$out"
