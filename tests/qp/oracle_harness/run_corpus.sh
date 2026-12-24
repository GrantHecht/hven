#!/bin/bash
# One pass of the harness over one corpus list: replay arms, oracle, judge, tables.
# Run it serialized on a quiet machine:  setsid -w run_corpus.sh NAME LISTFILE ARMS [MANIFEST...]
#   NAME      the run's name: outputs go to $QPH_RUNS/NAME/{runs,judged.tsv,tables.md}
#   LISTFILE  one dump id per line, relative to $QPH_CORPUS
#   ARMS      comma list (base,wit,rk,db,rb,eb,pt,ipqp,ssn)
# A pass in which judge.py could not judge a QP (its exit code 4) still writes tables.md, then says how many
# rows were not judged and ends with 4, without RUN_OK.
# The oracle's outputs are shared across runs ($QPH_CORPUS/oracle/<id>.json): computed once per QP.
# Env: QPH_CORPUS (default $HVB_DATA/qp-corpus), QPH_RUNS (default $QPH_CORPUS/runs),
#      QPH_REPLAY (the replay binary), QPH_PYTHON (python with numpy/scipy/cyipopt/highspy/clarabel),
#      QPH_REPLAY_CAP / QPH_ORACLE_CAP (per-QP wall caps, s; default 300 / 300).
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
NAME=$1; LIST=$2; ARMS=$3; shift 3
: "${HVB_DATA:=/home/ghecht/hvb-data}"
: "${QPH_CORPUS:=$HVB_DATA/qp-corpus}"
: "${QPH_RUNS:=$QPH_CORPUS/runs}"
: "${QPH_PYTHON:=$HVB_DATA/tmp/qp-harness/env/bin/python}"
export QPH_PYTHON
IDS=$("$QPH_PYTHON" -I "$HERE/reserved_names.py" "$LIST")  # ends here, with 3, at a reserved problem
OUT=$QPH_RUNS/$NAME
mkdir -p "$OUT"
printf '%s\n' "$IDS" > "$OUT/list.txt"
"$QPH_PYTHON" -I "$HERE/run_pool.py" replay "$OUT/list.txt" "$QPH_CORPUS" "$OUT/runs" "$ARMS" "${QPH_REPLAY_CAP:-300}" | tail -40
"$QPH_PYTHON" -I "$HERE/run_pool.py" oracle "$OUT/list.txt" "$QPH_CORPUS" "$QPH_CORPUS/oracle" "${QPH_ORACLE_CAP:-300}" | tail -40
judged=0
QPH_ARMS=$ARMS "$QPH_PYTHON" -I -W ignore "$HERE/judge.py" "$QPH_CORPUS" "$OUT/runs" "$QPH_CORPUS/oracle" "$OUT/list.txt" "$OUT/judged.tsv" "$@" || judged=$?
[ "$judged" = 0 ] || [ "$judged" = 4 ] || exit "$judged"
"$QPH_PYTHON" -I "$HERE/tables.py" "$OUT/judged.tsv" > "$OUT/tables.md"
if [ "$judged" = 4 ]; then
  n=$(awk -F'\t' 'NR==1{for(i=1;i<=NF;i++)if($i=="class")c=i;next} $c=="judge_error"{n++} END{print n+0}' "$OUT/judged.tsv")
  echo "RUN_INCOMPLETE $OUT: $n rows were not judged (judge_error)" >&2
  exit 4
fi
echo "RUN_OK $OUT"
