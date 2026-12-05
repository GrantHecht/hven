#!/usr/bin/env bash
# QPD owed instrument legs/g6_run.sh (DECLARATION-QPD-EXEC M-4, M-5, M-17 step 9; DECLARATION-QPD I-18; PREFREEZE-GATES-r4
# r4-3 items 1, 3, 5; round.toml [[precondition]] G6, kind gate, nonvac members: "K chosen (values.K) or EXPLORATORY (rc 1,
# no K)").  Two subcommands, each its own act:
#
#   g6_run.sh view --store <round store> --nlp5 <I-25 G6 nlp5 co-run sub-run> --rerun-root <I-21 G6 root> --out <view>
#     Writes the LEGACY-LAYOUT DERIVED VIEW power.py reads (M-4; it replaces r4-3 item 1's symlinked view and item 3's derived
#     copies): for every part of the kit's FINAL records of leg G6, <store>/legs/G6/parts/<corpus>/QB@x<s>/<slot>/<set>/
#     (corpus TRAIN-238 | CAP-238-1 | CAP-238-01, s = 101..141), a byte copy of its results.csv, counters-hven-sqp.csv and
#     solver_exceptions.csv (where present) at <view>/<corpus>/R@x<s>/<slot>/<set>/ -- the harness run_serial layout under the
#     member name power.py hard-codes (R@x%d, power.py line 31; not edited).  The final kit record already is the replacing or
#     reproduced row (EXEC M-2; G6 has one arm).  And <view>/nlp5/<task>.row for the 205 tasks of tools/tasks_nlp5_x.tsv:
#     the co-run sub-run's row, or, where I-21's MAPPING.txt (leg G6) maps the task with outcome REPLACING, that solo re-run
#     row (r4-3 item 3: the co-run sub-run is never edited; both rows stay on disk).  Every derived file's sha256 (and its
#     source path and sha256) goes to <view>/VIEW-MANIFEST.tsv; the inputs to <view>/VIEW.prov.  Refuses an existing <view>.
#
#   g6_run.sh gate --view <view> --out <SOURCE.json>
#     The G6 precondition source.  Runs legs/g6_input_check.py on the view and its recorded inputs (any rc != 0: a STOP, rc 2
#     INPUT-CHECK, NO source written), then tools/power.py (blob 335aa1d6, unedited, its default B) with the CORPUS harness
#     checkout hven-bench-qpc at e80654847 as its harness argument (M-4: the i19 checkout raises Stop on a dnf_wall row),
#     the view as its store, <view>/nlp5 as its NLP5 directory and readings/stabe-cells-r4.txt as its list; power.py's full
#     output goes to <SOURCE dir>/power.out.  Exactly one `DECISION: K = <k>` line (k in the binding grid) -> rc 0, values.K =
#     k; exactly one `DECISION: EXPLORATORY ...` line -> rc 1, no K; anything else, or power.py rc != 0 -> rc 2 POWER, no source.
#     SOURCE.json = hvb-external/1: counts.members = the evaluation members read (41; g6_input_check COUNT), counts.view_rows,
#     counts.nlp5_rows; values.K (rc 0 only), values.decision, the instrument / checker / power.py blobs, the view manifest
#     and power.out sha256.  Refuses an existing <SOURCE.json>.
#
# Both begin with R-SELF (leg G6, legs/qpdcore.py rself) and the interpreter pin.  rc 0 = done (gate: K chosen); rc 1 = gate
# EXPLORATORY; rc 2 = R-SELF, INTERP, ARGS, VIEW (a source part or task file malformed), MAPPING, INPUT-CHECK, HARNESS, POWER.
set -uo pipefail
legs=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd); round=$(dirname "$legs"); self="$legs/g6_run.sh"; instr="$round/INSTRUMENTS.txt"
SELF_REL=legs/g6_run.sh; LEG=G6
H_COR=/home/ghecht/Projects/hven-bench-qpc; H_COR_SHA=e80654847013a53f5d5676b03a495811e2cc2907
POWER="$round/tools/power.py"; POWER_BLOB=335aa1d63add98ca138957ec127d8bd710c236ce
TASKS="$round/tools/tasks_nlp5_x.tsv"; TASKS_BLOB=a2508b8b
GRID=" 11 16 21 26 31 36 41 "
utc() { date -u +%Y-%m-%dT%H:%M:%SZ; }
refuse() { echo "$1 $2"; echo "RESULT g6_run rc=2 $1"; exit 2; }
blob=$(git hash-object "$self"); echo "INSTRUMENT $SELF_REL blob $blob"; echo "STAMP host=$(hostname) utc=$(utc) argv=$*"
: "${HVB_DATA:?HVB_DATA is not set}"; PY="$HVB_DATA/venvs/kit-p5/bin/python"
rs=$("$PY" "$legs/qpdcore.py" rself --rel "$SELF_REL" --path "$self" --leg "$LEG" 2>&1); rsrc=$?
[ "$rsrc" = 0 ] || refuse R-SELF "$(printf '%s\n' "$rs" | grep -E '^R-SELF ' | head -1 | sed 's/^R-SELF //') (qpdcore rself rc $rsrc)"
printf '%s\n' "$rs" | grep -E '^R-SELF ' | head -1
pin_sha=$(grep -oE 'kit-p5\.pip-freeze\.txt, sha256 [0-9a-f]{64}' "$instr" | awk '{print $3}')
pin_ver=$(grep -oE '\), Python [0-9]+\.[0-9]+\.[0-9]+, created' "$instr" | awk '{print $3}' | tr -d ,)
live_sha=$("$PY" -m pip freeze 2>/dev/null | sha256sum | cut -c1-64); live_ver=$("$PY" -c 'import sys; print(sys.version.split()[0])' 2>/dev/null)
[ -n "$pin_sha" ] && [ "$live_sha" = "$pin_sha" ] && [ "$live_ver" = "$pin_ver" ] || refuse INTERP "python $PY $live_ver freeze $live_sha != pinned $pin_ver $pin_sha"
echo "INTERP python=$PY version=$live_ver freeze_sha256=$live_sha"

cmd=${1:-}; shift || true
store=""; nlp5=""; rr=""; out=""; view=""
while [ $# -gt 0 ]; do
  case "$1" in
    --store) store=$2; shift 2 ;; --nlp5) nlp5=$2; shift 2 ;; --rerun-root) rr=$2; shift 2 ;; --out) out=$2; shift 2 ;;
    --view) view=$2; shift 2 ;; *) refuse ARGS "unknown argument $1" ;;
  esac
done
sha() { sha256sum "$1" | cut -c1-64; }

if [ "$cmd" = view ]; then
  [ -n "$store" ] && [ -n "$nlp5" ] && [ -n "$rr" ] && [ -n "$out" ] || refuse ARGS "view needs --store --nlp5 --rerun-root --out"
  [ ! -e "$out" ] || refuse ARGS "view $out exists"
  parts="$store/legs/G6/parts"; [ -d "$parts" ] || refuse VIEW "no kit parts directory $parts"
  [ "$(git hash-object "$TASKS" | cut -c1-8)" = "$TASKS_BLOB" ] || refuse VIEW "tools/tasks_nlp5_x.tsv is not blob $TASKS_BLOB"
  prov() { sed -n "s/^$1=//p" "$nlp5/RUN.prov" 2>/dev/null | head -1; }
  [ "$(prov leg)/$(prov run)/$(prov binary_id)/$(prov rerun)" = "G6/nlp5/QB/0" ] || refuse VIEW "$nlp5 is not I-25's G6 nlp5 co-run sub-run (RUN.prov leg/run/binary/rerun $(prov leg)/$(prov run)/$(prov binary_id)/$(prov rerun))"
  mkdir -p "$out" || refuse ARGS "cannot create $out"; mf="$out/VIEW-MANIFEST.tsv"
  printf '# rel\tsha256\tsource\tsource_sha256\tkind\n' > "$mf"
  np=0; nf=0
  while IFS= read -r d; do
    rel=${d#"$parts"/}; IFS=/ read -r corpus marm slot setid extra <<< "$rel"
    case "$corpus" in TRAIN-238|CAP-238-1|CAP-238-01) ;; *) refuse VIEW "kit part $rel: corpus $corpus is not a G6 TRAIN/CAP corpus" ;; esac
    [[ "$marm" =~ ^QB@x(10[1-9]|1[1-3][0-9]|14[01])$ ]] && [ -n "$slot" ] && [ -n "$setid" ] && [ -z "$extra" ] || refuse VIEW "kit part $rel is not <corpus>/QB@x101..x141/<slot>/<set>"
    vd="$out/$corpus/R@${marm#QB@}/$slot/$setid"; mkdir -p "$vd"; np=$((np+1))
    for f in results.csv counters-hven-sqp.csv solver_exceptions.csv; do
      [ -f "$d/$f" ] || continue
      cp -p "$d/$f" "$vd/$f" && chmod u+w "$vd/$f"; s=$(sha "$vd/$f")
      [ "$s" = "$(sha "$d/$f")" ] || refuse VIEW "copy of $d/$f does not re-hash"
      printf '%s\t%s\t%s\t%s\tkit-final\n' "${vd#"$out"/}/$f" "$s" "$d/$f" "$s" >> "$mf"; nf=$((nf+1))
    done
  done < <(find "$parts" -name results.csv -printf '%h\n' | sort)
  [ "$np" -gt 0 ] || refuse VIEW "no kit part under $parts"
  # NLP5 .row view: co-run row, or the REPLACING solo re-run row of I-21's mapping (leg G6)
  map="$rr/MAPPING.txt"; mkdir -p "$out/nlp5"; nr=0; nrep=0
  field() { tr '\t' '\n' <<< "$1" | sed -n "s/^$2=//p" | head -1; }
  while IFS=$'\t' read -r t _; do
    [ -n "$t" ] && [ "${t:0:1}" != "#" ] || continue
    src="$nlp5/$t.row"; kind=corun
    if [ -f "$map" ]; then
      ml=$(grep -P "\tleg=G6\t" "$map" | grep -P "\ttask=$t\t" || true); nm=$(printf '%s' "$ml" | grep -c .)
      [ "$nm" -le 1 ] || refuse MAPPING "$nm mapping lines for $t in $map"
      if [ "$nm" = 1 ]; then
        oc=$(field "$ml" outcome)
        case "$oc" in REPLACING) src=$(field "$ml" rerun_row); kind=replacing; nrep=$((nrep+1)) ;; REPRODUCED-WALL) kind=reproduced-wall ;; *) kind="rerun-$oc" ;; esac
      fi
    fi
    [ -f "$src" ] || refuse VIEW "NLP5 $t: no row $src"
    cp -p "$src" "$out/nlp5/$t.row" && chmod u+w "$out/nlp5/$t.row"; s=$(sha "$out/nlp5/$t.row")
    printf '%s\t%s\t%s\t%s\t%s\n' "nlp5/$t.row" "$s" "$src" "$(sha "$src")" "$kind" >> "$mf"; nr=$((nr+1))
  done < "$TASKS"
  { echo "format=qpd-g6-view/1"; echo "instrument=$SELF_REL:$blob"; echo "utc=$(utc)"; echo "store=$(realpath "$store")"
    echo "nlp5=$(realpath "$nlp5")"; echo "rerun_root=$(realpath "$rr")"; echo "kit_parts=$np"; echo "kit_files=$nf"
    echo "nlp5_rows=$nr"; echo "nlp5_replaced=$nrep"; echo "manifest_sha256=$(sha "$mf")"; } > "$out/VIEW.prov"
  echo "VIEW $out: $np kit parts ($nf files), $nr NLP5 rows ($nrep replaced by I-21 re-runs); manifest sha256 $(sha "$mf")"
  echo "RESULT g6_run rc=0 view"; exit 0
fi

if [ "$cmd" = gate ]; then
  [ -n "$view" ] && [ -n "$out" ] || refuse ARGS "gate needs --view --out"
  [ ! -e "$out" ] || refuse ARGS "$out exists"
  vp() { sed -n "s/^$1=//p" "$view/VIEW.prov" 2>/dev/null | head -1; }
  [ "$(vp format)" = qpd-g6-view/1 ] || refuse ARGS "$view has no g6_run.sh VIEW.prov"
  ic=$("$PY" "$legs/g6_input_check.py" --store "$(vp store)" --view "$view" --nlp5 "$(vp nlp5)" --rerun-root "$(vp rerun_root)" 2>&1); icrc=$?
  printf '%s\n' "$ic" | sed 's/^/  g6_input_check /'
  [ "$icrc" = 0 ] || refuse INPUT-CHECK "g6_input_check.py rc $icrc: a STOP before power.py (no source written)"
  [ "$(git hash-object "$POWER")" = "$POWER_BLOB" ] || refuse POWER "tools/power.py is not blob $POWER_BLOB"
  [ "$(git -C "$H_COR" rev-parse HEAD 2>/dev/null)" = "$H_COR_SHA" ] && [ -z "$(git -C "$H_COR" status --porcelain -- tu schema 2>/dev/null)" ] \
    || refuse HARNESS "corpus harness $H_COR is not at $H_COR_SHA with clean tu/ schema/"
  od=$(dirname "$out"); po="$od/power.out"; [ ! -e "$po" ] || refuse ARGS "$po exists"
  "$PY" "$POWER" "$H_COR" "$view" "$view/nlp5" "$round/readings/stabe-cells-r4.txt" > "$po" 2>&1; prc=$?
  tail -12 "$po" | sed 's/^/  power.py /'
  [ "$prc" = 0 ] || refuse POWER "power.py rc $prc (output $po)"
  nk=$(grep -cE '^DECISION: K = [0-9]+$' "$po"); ne=$(grep -cE '^DECISION: EXPLORATORY' "$po")
  if [ "$nk" = 1 ] && [ "$ne" = 0 ]; then
    K=$(sed -nE 's/^DECISION: K = ([0-9]+)$/\1/p' "$po"); case "$GRID" in *" $K "*) ;; *) refuse POWER "K = $K is not in the grid$GRID" ;; esac; grc=0
  elif [ "$nk" = 0 ] && [ "$ne" = 1 ]; then K=""; grc=1
  else refuse POWER "power.py printed $nk K-decision and $ne EXPLORATORY lines (need exactly one decision)"; fi
  vrows=$(printf '%s\n' "$ic" | sed -nE 's/^CLASS .* \(TRAIN\/CAP ([0-9]+), NLP5 ([0-9]+)\).*/\1 \2/p')
  "$PY" - "$out" "$grc" "$K" "$vrows" "$blob" "$(git hash-object "$legs/g6_input_check.py")" "$POWER_BLOB" "$(sha "$view/VIEW-MANIFEST.tsv")" "$(sha "$po")" "$view" "$po" "$(utc)" <<'PY' || refuse ARGS "cannot write the source"
import json, sys
out, rc, K, vrows, blob, cblob, pblob, msha, posha, view, po, utc = sys.argv[1:13]
vr = vrows.split()
doc = {"format": "hvb-external/1", "rc": int(rc),
       "counts": {"members": 41, "view_rows": int(vr[0]), "nlp5_rows": int(vr[1])},
       "values": {"decision": f"K = {K}" if K else "EXPLORATORY", "instrument": "legs/g6_run.sh", "instrument_blob": blob,
                  "g6_input_check_blob": cblob, "power_blob": pblob, "utc": utc},
       "inputs": [{"path": view + "/VIEW-MANIFEST.tsv", "sha256": msha}, {"path": po, "sha256": posha}]}
if K:
    doc["values"]["K"] = int(K)
open(out, "x").write(json.dumps(doc, sort_keys=True, indent=1) + "\n")
PY
  echo "G6 $( [ "$grc" = 0 ] && echo "K = $K" || echo EXPLORATORY ) source=$out sha256=$(sha "$out") power.out sha256=$(sha "$po")"
  echo "RESULT g6_run rc=$grc"; exit "$grc"
fi
refuse ARGS "usage: g6_run.sh view ... | gate ..."
