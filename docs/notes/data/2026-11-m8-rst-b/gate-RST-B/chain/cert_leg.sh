# RST-B certificate-leg glue, ported from QPC DECLARATION-QPC-r4 (gate-QPC/chain/cert_leg.sh; DEVIATIONS item 15 there). env.sh sourced first.
# cert_leg <logfile> [i19_run certs args...]   ONE `~/.local/bin/box-lane --` acquisition around the whole `i19_run.py certs`; the shim dir is first on PATH inside it
# so the harness's per-cell bare `box-lane` is a pass-through (its subprocess timeout then covers the solve only, not queue wait).
# rc 0 -> return 0; rc 3 -> STOP with the harness STOP text; any other nonzero rc -> STOP `CERT-NOT-READ harness-crash` (never "false certificate").
cert_leg() {
  local log=$1; shift
  local shim=${CERT_SHIM_DIR:-$G/gate-RST-B/chain/shim}
  ${CERT_BOXLANE:-$HOME/.local/bin/box-lane} -- env PATH=$shim:$PATH $PY $HB/tu/i19_run.py certs --store $STORE --binary $H0_LANE --binaries $BIN "$@" > $log 2>&1; local rc=$?
  echo "== certs rc=$rc $(date -Is)"; tail -3 $log
  if [ $rc -eq 0 ]; then return 0; fi
  if [ $rc -eq 3 ]; then
    stop "certificate leg harness STOP (rc 3): $(grep -m1 '^STOP' $log) (log $log)"
  fi
  stop "CERT-NOT-READ harness-crash rc=$rc, $(tail -1 $log | cut -c1-200) (log $log); V2 is NOT assumed"
}
