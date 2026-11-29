# DECLARATION-QPC-r4 certificate-leg glue (sourced by driverEA.sh and by legs/qpc_r4_rehearsal.sh; env.sh must be sourced first).
# cert_leg <logfile> <arm-or-member>...   one box-lane acquisition around the whole `i19_run.py certs`; the shim directory is first on PATH inside it.
# Returns 0 on rc 0; on any nonzero rc calls stop() with the r4 label (rc 3 = harness STOP text; other rc = CERT-NOT-READ / harness-crash).
cert_leg() {
  local log=$1; shift
  local shim=${CERT_SHIM_DIR:-$G/gate-QPC/chain/shim}
  ${CERT_BOXLANE:-$HOME/.local/bin/box-lane} -- env PATH=$shim:$PATH $PY $HB/tu/i19_run.py certs --store $STORE --binaries $BIN "$@" > $log 2>&1; local rc=$?
  echo "== certs rc=$rc $(date -Is)"; tail -3 $log
  if [ $rc -eq 0 ]; then return 0; fi
  if [ $rc -eq 3 ]; then
    stop "certificate leg harness STOP (rc 3): $(grep -m1 '^STOP' $log) (log $log)"
  fi
  stop "CERT-NOT-READ harness-crash rc=$rc, $(tail -1 $log | cut -c1-200) (log $log); V2 is NOT assumed, the leg is NOT a false certificate"
}
