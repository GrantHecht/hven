#!/usr/bin/env bash
# RST-B certificate-leg rehearsal (DEVIATIONS item 10): the real cert_leg glue (ported from QPC r4) against a throwaway copy of the store, arm F
# (21 certificate cells over TRAIN-238/CAP-238-1/CAP-238-01), cases (a)-(d). The real store is only read (cp -a); rows of the copies are discarded.
# usage: rstb_certs_rehearsal.sh <out-dir> [cases, default abcd]   (case d may be re-run alone: the summary is appended to, not truncated, when cases != abcd)
set -u
source "$(dirname "$0")/../gate-RST-B/chain/env.sh"
source "$(dirname "$0")/../gate-RST-B/chain/cert_leg.sh"
REH=${1:?out dir}; mkdir -p $REH; REALSTORE=$STORE
CASES=${2:-abcd}; SUM=$REH/summary.txt; [ "$CASES" = abcd ] && : > $SUM
ARMS="F"
cd $HB || exit 1
fresh() { rm -rf $REH/store-$1; cp -a --reflink=auto $REALSTORE $REH/store-$1; rm -rf $REH/run-$1; mkdir -p $REH/run-$1/logs; }
leg() { ( STORE=$REH/store-$1; RUN=$REH/run-$1; export STORE RUN; cert_leg $REH/leg-$1.log $ARMS ) > $REH/leg-$1.out 2>&1; echo $? > $REH/leg-$1.rc; }
mkshim() { mkdir -p $REH/shim-$1; printf '%s\n' '#!/usr/bin/env bash' "$2" > $REH/shim-$1/box-lane; chmod +x $REH/shim-$1/box-lane; }
say() { echo "$*" | tee -a $SUM; }
has() { case $CASES in *$1*) return 0;; esac; return 1; }
say "rehearsal start $(date -Is) harness $(git -C $HB rev-parse HEAD)"

if has a; then
# (a) forced timeout: the shim sleeps 400 s before the command (> the harness's wall+60 subprocess timeout)
fresh a; mkshim a '[ "$1" = "--" ] && shift; sleep 400; exec "$@"'
t0=$(date +%s); CERT_SHIM_DIR=$REH/shim-a leg a; t1=$(date +%s)
say "(a) rc=$(cat $REH/leg-a.rc) elapsed=$((t1-t0))s"; say "(a) stop text: $(tail -1 $REH/run-a/STOP.txt | cut -c1-260)"
say "(a) harness: $(tail -1 $REH/leg-a.log | cut -c1-120)"

fi
if has b; then
# (b) a fake NOT STATIONARY point written over the first dump: leg must exit 0 and V2 must be false
fresh b
$PY - <<PY > /dev/null
import sys; sys.path.insert(0, "$HB/tu"); import stationarity as s, math
p = {"n":1,"m":1,"x":[0.0],"xl":[-math.inf],"xu":[math.inf],"c":[0.0],"cl":[1.0],"cu":[math.inf],"J":([0],[0],[1000.0])}
open("$REH/fake_ns.txt","w").write(s.format_dump(p))
PY
mkshim b '[ "$1" = "--" ] && shift; pt=""; prev=""; for a in "$@"; do [ "$prev" = "--dump-point" ] && pt=$a; prev=$a; done
"$@"; rc=$?
if [ ! -f '$REH'/b.first ]; then touch '$REH'/b.first; cp '$REH'/fake_ns.txt "$pt"; fi
exit $rc'
rm -f $REH/b.first; CERT_SHIM_DIR=$REH/shim-b leg b
say "(b) rc=$(cat $REH/leg-b.rc)"
$PY - <<PY | tee -a $SUM
import sys; sys.path.insert(0, "$HB/tu"); import i19_run as R, ens
f = R.false_certificates("$REH/store-b", "F")
res = ens.apply_false_certs({"conditions": {}, "pass": True}, {"F": f} if f else {})
print("(b) false_certificates(F) =", f, "-> V2_no_false_certificates =", res["conditions"]["V2_no_false_certificates"], "arm pass =", res["pass"])
PY

fi
if has c; then
# (c) a missing point file: the shim runs nothing and writes nothing
fresh c; mkshim c 'exit 0'
CERT_SHIM_DIR=$REH/shim-c leg c
say "(c) rc=$(cat $REH/leg-c.rc)"; say "(c) stop text: $(tail -1 $REH/run-c/STOP.txt | cut -c1-260)"; say "(c) harness: $(tail -1 $REH/leg-c.log | cut -c1-140)"

fi
if has d; then
# (d) a queue wait longer than the harness timeout: two dummies hold both lanes for 421 s, then the wrapped leg (the REAL shim) runs
fresh d
~/.local/bin/box-lane -- sleep 421 > $REH/dummy1.log 2>&1 & echo $! > $REH/dummy1.pid
~/.local/bin/box-lane -- sleep 421 > $REH/dummy2.log 2>&1 & echo $! > $REH/dummy2.pid
# Both dummies are QUEUED, not necessarily both holding (a foreign job may hold one lane); the wrapped leg queues behind them. The
# evidence is the leg's own `box-lane: lane N acquired <ts>` line versus its start time (wait > the harness's wall+60 timeout).
sleep 5
say "(d) leg queued at $(date -Is); dummies queued: $(cat $REH/dummy1.pid $REH/dummy2.pid | tr '\n' ' ')"
t0=$(date +%s); leg d; t1=$(date +%s)
say "(d) rc=$(cat $REH/leg-d.rc) elapsed=$((t1-t0))s"; say "(d) box-lane acquisition line: $(grep -m1 "lane . acquired" $REH/leg-d.log)"; say "(d) CERT lines: $(grep -c '^CERT' $REH/leg-d.log)"; say "(d) harness tail: $(tail -1 $REH/leg-d.log | cut -c1-140)"
fi
wait; say "REHEARSAL DONE $(date -Is)"; touch $REH/DONE
