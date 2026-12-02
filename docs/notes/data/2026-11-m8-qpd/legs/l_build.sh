#!/usr/bin/env bash
# QPD leg L-BUILD (DECLARATION-QPD D-7) on the kit: a shim, no logic.  Run inside a held box lane (never nests box-lane).
#   l_build.sh arms              -> `hvb build` every arm of round.toml (I-1's build and BINARIES record are the kit's)
#   l_build.sh F1|F3 XML [XML..] -> I-6 pass-set verdict over the ctest JUnit XML(s), recorded as precondition L-F1 / L-F3
set -euo pipefail
legs=$(cd "$(dirname "$0")" && pwd); round="$legs/../round.toml"; hvb=(${HVB:-python3 -m hvb})
case "${1:?arms|F1|F3}" in
  arms) exec "${hvb[@]}" build "$round" ;;
  F1|F3) id="L-$1"; shift; out="${HVB_RESULT_DIR:?}/$id.hvcheck.json"
         "$legs/ctest_passset_qpd.py" --out "$out" "$@" || true
         exec "${hvb[@]}" precondition record "$round" "$id" --from "$out" ;;
  *) echo "l_build.sh: unknown step $1" >&2; exit 2 ;;
esac
