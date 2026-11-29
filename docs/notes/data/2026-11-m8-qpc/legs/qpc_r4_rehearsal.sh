#!/usr/bin/env bash
# DECLARATION-QPC-r4 rehearsal: the real cert_leg glue against a throwaway store copy (rows discarded). Cases (a)-(d). usage: qpc_r4_rehearsal.sh
set -u
source "$(dirname "$0")/../gate-QPC/chain/env.sh"
source "$(dirname "$0")/../gate-QPC/chain/cert_leg.sh"
REH=$RUN/rehearsal-r4; mkdir -p $REH; REALSTORE=$STORE
SUM=$REH/summary.txt; : > $SUM
ARMS="QPC@t1"        # 7 certificate cells
cd $HB || exit 1
fresh() { rm -rf $REH/store-$1; cp -a --reflink=auto $REALSTORE $REH/store-$1; rm -rf $REH/store-$1/points; mkdir -p $REH/run-$1/logs; }
leg() { # leg <case> -> runs cert_leg in a subshell against the case's store; echo rc
  ( STORE=$REH/store-$1; RUN=$REH/run-$1; export STORE RUN; cert_leg $REH/leg-$1.log $ARMS ) > $REH/leg-$1.out 2>&1; echo $? > $REH/leg-$1.rc
}
mkshim() { mkdir -p $REH/shim-$1; printf '%s\n' '#!/usr/bin/env bash' "$2" > $REH/shim-$1/box-lane; chmod +x $REH/shim-$1/box-lane; }
say() { echo "$*" | tee -a $SUM; }

# (a) forced timeout: the shim sleeps 400 before the command (> the harness's 360 s subprocess timeout)
fresh a; mkshim a '[ "$1" = "--" ] && shift; sleep 400; exec "$@"'
t0=$(date +%s); CERT_SHIM_DIR=$REH/shim-a leg a; t1=$(date +%s)
say "(a) rc=$(cat $REH/leg-a.rc) elapsed=$((t1-t0))s"; say "(a) stop text: $(tail -1 $REH/run-a/STOP.txt | cut -c1-260)"
say "(a) harness: $(tail -1 $REH/leg-a.log | cut -c1-120)"

# (b) a fake NOT STATIONARY point written over the first dump (non-H0 arm): leg must exit 0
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
f = R.false_certificates("$REH/store-b", "QPC@t1")
res = ens.apply_false_certs({"conditions": {}, "pass": True}, {"QPC@t1": f} if f else {})
print("(b) false_certificates(QPC@t1) =", f, "-> V2_no_false_certificates =", res["conditions"]["V2_no_false_certificates"], "arm pass =", res["pass"])
PY

# (c) a missing point file: the shim runs nothing and writes nothing
fresh c; mkshim c 'exit 0'
CERT_SHIM_DIR=$REH/shim-c leg c
say "(c) rc=$(cat $REH/leg-c.rc)"; say "(c) stop text: $(tail -1 $REH/run-c/STOP.txt | cut -c1-260)"; say "(c) harness: $(tail -1 $REH/leg-c.log | cut -c1-140)"

# (d) a queue wait longer than 360 s: two dummies hold both lanes for 420 s, then the wrapped leg (the REAL shim) starts on the 7-cell subset
fresh d
~/.local/bin/box-lane -- sleep 420 > $REH/dummy1.log 2>&1 & echo $! > $REH/dummy1.pid
~/.local/bin/box-lane -- sleep 420 > $REH/dummy2.log 2>&1 & echo $! > $REH/dummy2.pid
# wait (bounded) until both dummies hold a lane, i.e. each has a `sleep 420` descendant
for i in $(seq 1 3000); do
  n=0; for p in $(cat $REH/dummy1.pid $REH/dummy2.pid); do ps -o pid= --ppid $p >/dev/null 2>&1 && n=$((n+1)); done
  [ -n "$(ps -eo pid,args | awk '$2=="sleep"&&$3=="420"' | head -2 | sed -n 2p)" ] && break; sleep 2
done
say "(d) dummies hold: $(ps -eo pid,args | awk '$2=="sleep"&&$3=="420"{print $1}' | tr '\n' ' ') at $(date -Is)"
t0=$(date +%s); leg d; t1=$(date +%s)
say "(d) rc=$(cat $REH/leg-d.rc) elapsed=$((t1-t0))s"; say "(d) CERT lines: $(grep -c '^CERT' $REH/leg-d.log)"; say "(d) harness tail: $(tail -1 $REH/leg-d.log | cut -c1-140)"
wait; say "REHEARSAL DONE $(date -Is)"; touch $REH/DONE
