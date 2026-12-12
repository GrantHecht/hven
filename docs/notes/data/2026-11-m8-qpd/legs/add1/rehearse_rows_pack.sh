#!/usr/bin/env bash
# DECLARATION-QPD-EXEC-ADD1 (DRAFT) item 2: rehearsal of legs/rows_pack.py and the whole H5R path, on ACOPP30 H0 only.
#   rehearse_rows_pack.sh <work dir under $HVB_DATA/tmp>     (after run_derive.sh; no solve, no box-lane hold needed)
# Input: the REAL I-25 sub-run of run_derive.sh ($HVB_DATA/tmp/qpd-x-add1/i25/PROD-R, ACOPP30 H0, QB corpus-lane build) and the
# kit leg K1 of the UNGOVERNED scratch round legs/add1/round.toml on the scratch data root (never the round or pilot store).
# Path: pack -> hvb ingest (scratch store) -> hvb read of a row_identity condition with RUNNER-NLP5's arm and exclude_columns
# verbatim (member m0: the health cell is H0).  Mutations: each input mutation must be refused, and (where the guard is the
# packager's) the packager with that guard removed (a mirror tree with its own INSTRUMENTS.txt line) must wrongly pass.
set -uo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd); legs=$(dirname "$here"); round=$(dirname "$legs")
W=${1:?work}; REAL=/home/ghecht/hvb-data; SD=$REAL/tmp/qpd-x-add1/data; SUB0=$REAL/tmp/qpd-x-add1/i25/PROD-R
PY=$REAL/venvs/kit-p5/bin/python; KIT=$REAL/kits/kit-p6b-qpd-1a1a0c1; RT="$here/round.toml"; CD=(--corpora-dir "$here/corpora")
PACK="$legs/rows_pack.py"; T=ACOPP30__default__H0
case "$(realpath -m "$W")/" in "$(realpath "$REAL/tmp")"/*) ;; *) echo "RESULT rehearse_rows_pack rc=2 work dir not under \$HVB_DATA/tmp"; exit 2 ;; esac
[ -e "$W" ] && { echo "RESULT rehearse_rows_pack rc=2 $W exists"; exit 2; }
mkdir -p "$W"
fails=0; n=0
echo "REHEARSAL rows_pack rows_pack.py $(git hash-object "$PACK") ROW-MAP $(git hash-object "$legs/ROW-MAP.txt") script $(git hash-object "$0") commit $(git -C "$round" rev-parse HEAD) kit $(cat $KIT/KIT-TREE) utc $(date -u +%Y-%m-%dT%H:%M:%SZ) sub0 $SUB0"
pack() { HVB_DATA=$REAL TMPDIR=$W "$PY" "$@"; }                                  # pack <rows_pack.py> args...
hvb() { (cd "$SD/tmp" && HVB_DATA=$SD TMPDIR=$SD/tmp PYTHONPATH=$KIT "$PY" -m hvb "$@"); }
readv() {  # readv COND OUTDIR: hvb read, then the verdict file's lines (the reader's messages live there, not on stdout)
  hvb read "${CD[@]}" "$RT" --condition "$1" --out "$2"; local rc=$?
  "$PY" -I -c 'import json,sys; d=json.load(open(sys.argv[1])); [print("VERDICT-LINE", l) for l in d["verdict"]["lines"]]' "$2/$1.verdict.json"
  return $rc
}
case_() {  # case_ ID EXPECT_RC TOKEN_REGEX OUT_REGEX -- argv
  local id=$1 erc=$2 tok=$3 rx=$4; shift 5; n=$((n+1))
  local out; out=$("$@" 2>&1); local rc=$?
  echo "----- case $id: $*" | sed "s#$round/##g" | cut -c1-260
  echo "$out" | grep -vE '^(KIT|STAMP|INSTRUMENT|INTERP|STEP |FILE |UNGOVERNED|UNFROZEN|GRADE)' | tail -8 | sed 's/^/    /' | cut -c1-330
  if [ "$rc" = "$erc" ] && echo "$out" | grep -qE -- "$tok" && echo "$out" | grep -qE -- "$rx"; then echo "CASE $id PASS rc=$rc"
  else echo "CASE $id FAIL rc=$rc (want $erc /$tok/ /$rx/)"; fails=$((fails+1)); fi
}
cpsub() { cp -r "$SUB0" "$W/$1"; chmod -R u+w "$W/$1"; echo "$W/$1"; }
resha() { local s=$1 h; h=$(sha256sum "$s/tasks.tsv" | cut -c1-64); sed -i "s/^tasks_sha256=.*/tasks_sha256=$h/" "$s/RUN.prov"; }
mirror() {  # mirror NAME PYEXPR : a mirror round tree with a mutated rows_pack.py whose blob gets its own INSTRUMENTS line
  local d="$W/$1"; mkdir -p "$d/legs"; cp "$round/INSTRUMENTS.txt" "$d/"; cp "$legs/qpdcore.py" "$legs/ROW-MAP.txt" "$d/legs/"
  "$PY" -I -c 'import sys; s=open(sys.argv[1]).read(); old,new=sys.argv[3],sys.argv[4]; assert s.count(old)==1, old; open(sys.argv[2],"w").write(s.replace(old,new))' \
    "$PACK" "$d/legs/rows_pack.py" "$2" "$3"
  local ob nb; ob=$(git hash-object "$PACK"); nb=$(git hash-object "$d/legs/rows_pack.py")
  sed -i "s/$ob legs\/rows_pack.py/$nb legs\/rows_pack.py/" "$d/INSTRUMENTS.txt"; echo "$d/legs/rows_pack.py"
}
# ================= the clean path =================
case_ pack-0 0 'RESULT rows_pack rc=0' 'PACKED leg=REHEARSAL-QC member=m0 rows=1' -- pack "$PACK" --leg REHEARSAL-QC --subrun "$SUB0" --out "$W/t0"
case_ tree-0 0 . "^3$" -- bash -c "find '$W/t0' -type f | wc -l"
case_ ingest-0 0 'INGESTED RR0 files=3' 'written' -- hvb ingest "${CD[@]}" "$RT" RR0 "$W/t0"
echo "## the RUNNER-NLP5-param read of the clean pack (task item 4: must be rc 0)"
case_ read-0 0 'RESULT read' 'ROW-IDENTITY arm=QB member=m0' -- readv RID-0 "$W/v0"
# ================= mutations =================
# (1) a counter changed in one .row (the packager carries values unread by design; the guard is row_identity's compare)
s=$(cpsub sub-c); sed -i 's/^side.qp_minor_iters=482$/side.qp_minor_iters=483/' "$s/$T.row"
case_ c-counter-mutated 0 . 'side.qp_minor_iters=483' -- grep -x 'side.qp_minor_iters=483' "$s/$T.row"
case_ c-counter-pack 0 'RESULT rows_pack rc=0' 'PACKED' -- pack "$PACK" --leg REHEARSAL-QC --subrun "$s" --out "$W/tc"
case_ c-counter-ingest 0 'INGESTED RRC' 'written' -- hvb ingest "${CD[@]}" "$RT" RRC "$W/tc"
case_ c-counter-read 1 'RESULT read' 'DIFF cutest/ACOPP30/default counters.qp_minor_iters 483 != 482' -- readv RID-C "$W/vc"
# (2) member: (a) provenance member != task member -> MEMBER; guard removed -> wrongly packs member=x101 on an H0 row
s=$(cpsub sub-m); sed -i 's/^members=H0$/members=x101/' "$s/RUN.prov"
case_ m-prov 2 'RESULT rows_pack rc=2 MEMBER' 'is not member x101' -- pack "$PACK" --leg REHEARSAL-QC --subrun "$s" --out "$W/tm"
mm=$(mirror mut-member 'if not f[0].endswith(f"__{m}"):' 'if False:')
case_ m-prov-guardless 0 'RESULT rows_pack rc=0' 'PACKED leg=REHEARSAL-QC member=x101' -- pack "$mm" --leg REHEARSAL-QC --subrun "$s" --out "$W/tmg"
#     (b) two members in one sub-run -> MEMBER
s=$(cpsub sub-m2); sed -i 's/^members=H0$/members=H0,x101/' "$s/RUN.prov"
case_ m-two 2 'RESULT rows_pack rc=2 MEMBER' 'exactly one member' -- pack "$PACK" --leg REHEARSAL-QC --subrun "$s" --out "$W/tm2"
#     (c) the x<n> mapping (an H5R-shaped name and provenance, same row bytes): member=x101
s=$(cpsub sub-x); mv "$s/$T.row" "$s/ACOPP30__default__x101.row"; sed -i "s/^$T\t/ACOPP30__default__x101\t/" "$s/tasks.tsv"; sed -i 's/^members=H0$/members=x101/' "$s/RUN.prov"; resha "$s"
case_ m-x101 0 'RESULT rows_pack rc=0' 'PACKED leg=REHEARSAL-QC member=x101' -- pack "$PACK" --leg REHEARSAL-QC --subrun "$s" --out "$W/tx"
#     (d) a wrong `member` key in the packed tree: ingest accepts the syntax, row_identity refuses the member (STATS-PARAM)
cp -r "$W/t0" "$W/twm"; chmod -R u+w "$W/twm"; sed -i 's/^member=m0$/member=x101/' "$W/twm/QB/RUN.prov"
case_ m-tree-ingest 0 'INGESTED RRM' 'written' -- hvb ingest "${CD[@]}" "$RT" RRM "$W/twm"
case_ m-tree-read 2 'STATS-PARAM' "records member 'x101'" -- readv RID-M "$W/vm"
#     (e) the `member` key removed from the packed tree: ingest refuses (ROWS-PROV)
cp -r "$W/t0" "$W/tnm"; chmod -R u+w "$W/tnm"; sed -i '/^member=m0$/d' "$W/tnm/QB/RUN.prov"
case_ m-tree-nokey 2 'ROWS-PROV' 'required key member' -- hvb ingest "${CD[@]}" "$RT" RRX "$W/tnm"
# (3) an extra file in the tree: ingest refuses (ARTIFACT-FILES); the clean tree is the control (ingest-0)
cp -r "$W/t0" "$W/tex"; chmod -R u+w "$W/tex"; echo x > "$W/tex/QB/notes.txt"
case_ x-tree-extra 2 'ARTIFACT-FILES' 'notes.txt' -- hvb ingest "${CD[@]}" "$RT" RRX "$W/tex"
cp -r "$W/t0" "$W/tex2"; chmod -R u+w "$W/tex2"; cp "$SUB0/$T.err" "$W/tex2/QB/rows/" 2>/dev/null || echo x > "$W/tex2/QB/rows/$T.err"
case_ x-tree-extra-rows 2 'ARTIFACT-FILES' "$T.err" -- hvb ingest "${CD[@]}" "$RT" RRX "$W/tex2"
# (4) a ROW-MAP entry dropped: (a) in the packed tree -> ingest ROW-MAP; (b) in the packager's map (mirror, committed line
#     unchanged) -> R-SELF on the data line; guard layers removed one by one
cp -r "$W/t0" "$W/tdr"; chmod -R u+w "$W/tdr"; sed -i '/^side.major_iters counters.major_iters$/d' "$W/tdr/QB/ROW-MAP.txt"
case_ r-tree-drop 2 'ROW-MAP' 'side.major_iters' -- hvb ingest "${CD[@]}" "$RT" RRX "$W/tdr"
d="$W/mir-drop"; mkdir -p "$d/legs"; cp "$round/INSTRUMENTS.txt" "$d/"; cp "$legs/qpdcore.py" "$PACK" "$d/legs/"
grep -v '^side.major_iters counters.major_iters$' "$legs/ROW-MAP.txt" > "$d/legs/ROW-MAP.txt"
case_ r-pack-drop 2 'RESULT rows_pack rc=2 R-SELF' 'legs/ROW-MAP.txt blob' -- pack "$d/legs/rows_pack.py" --leg REHEARSAL-QC --subrun "$SUB0" --out "$W/tr1"
mr=$(mirror mut-rmline 'rm_blob = qc.self_check(ROWMAP_REL, rm_path, a.leg)' 'rm_blob = qc.git_blob(rm_path)'); cp "$d/legs/ROW-MAP.txt" "$(dirname "$mr")/ROW-MAP.txt"
case_ r-pack-drop-noline 2 'RESULT rows_pack rc=2 ROW-MAP' 'keys not in legs/ROW-MAP.txt' -- pack "$mr" --leg REHEARSAL-QC --subrun "$SUB0" --out "$W/tr2"
mr2=$(mirror mut-rmline2 'rm_blob = qc.self_check(ROWMAP_REL, rm_path, a.leg)' 'rm_blob = qc.git_blob(rm_path)'); cp "$d/legs/ROW-MAP.txt" "$(dirname "$mr2")/ROW-MAP.txt"
"$PY" -I -c 'import sys; p=sys.argv[1]; s=open(p).read(); o="        if unl:\n"; assert s.count(o)==1; open(p,"w").write(s.replace(o,"        if False:\n"))' "$mr2"
sed -i "s/[0-9a-f]\{40\} legs\/rows_pack.py legs={H5R,REHEARSAL-QC}/$(git hash-object "$mr2") legs\/rows_pack.py legs={H5R,REHEARSAL-QC}/" "$(dirname "$(dirname "$mr2")")/INSTRUMENTS.txt"
case_ r-pack-drop-nocover 2 'RESULT rows_pack rc=2 OUT' 'the kit refuses the tree' -- pack "$mr2" --leg REHEARSAL-QC --subrun "$SUB0" --out "$W/tr3"
# (5) a .row not named in tasks.tsv: COUNT; guard removed -> wrongly packs (the stray row silently left behind)
s=$(cpsub sub-n); cp "$s/$T.row" "$s/STRAY__default__H0.row"
case_ n-stray 2 'RESULT rows_pack rc=2 COUNT' "extra \['STRAY__default__H0'\]" -- pack "$PACK" --leg REHEARSAL-QC --subrun "$s" --out "$W/tn"
mn=$(mirror mut-extra 'if missing or extra:' 'if missing:')
case_ n-stray-guardless 0 'RESULT rows_pack rc=0' 'PACKED leg=REHEARSAL-QC member=m0 rows=1' -- pack "$mn" --leg REHEARSAL-QC --subrun "$s" --out "$W/tng"
s=$(cpsub sub-n2); rm "$s/$T.row"
case_ n-missing 2 'RESULT rows_pack rc=2 COUNT' "missing \['$T'\]" -- pack "$PACK" --leg REHEARSAL-QC --subrun "$s" --out "$W/tn2"
s=$(cpsub sub-n3); cat "$s/tasks.tsv" "$s/tasks.tsv" > "$s/t2"; mv "$s/t2" "$s/tasks.tsv"; resha "$s"; sed -i 's/^tasks=1$/tasks=2/' "$s/RUN.prov"
case_ n-dup 2 'RESULT rows_pack rc=2 COUNT' 'listed twice' -- pack "$PACK" --leg REHEARSAL-QC --subrun "$s" --out "$W/tn3"
# (6) R-SELF: the packager edited (its committed line unchanged) -> R-SELF; guard removed (the line re-pointed at the edit) -> rc 0
d="$W/mir-rself"; mkdir -p "$d/legs"; cp "$round/INSTRUMENTS.txt" "$d/"; cp "$legs/qpdcore.py" "$legs/ROW-MAP.txt" "$d/legs/"; { cat "$PACK"; echo "# edit"; } > "$d/legs/rows_pack.py"
case_ s-rself 2 'RESULT rows_pack rc=2 R-SELF' 'legs/rows_pack.py blob' -- pack "$d/legs/rows_pack.py" --leg REHEARSAL-QC --subrun "$SUB0" --out "$W/ts"
ms=$(mirror mut-rself 'SELF_REL = "legs/rows_pack.py"' 'SELF_REL = "legs/rows_pack.py"  # edit')
case_ s-rself-guardless 0 'RESULT rows_pack rc=0' 'PACKED' -- pack "$ms" --leg REHEARSAL-QC --subrun "$SUB0" --out "$W/tsg"
case_ s-leg 2 'RESULT rows_pack rc=2 R-SELF' 'covers leg G6' -- pack "$PACK" --leg G6 --subrun "$SUB0" --out "$W/tsl"
case_ s-legprov 2 'RESULT rows_pack rc=2 PROV' "leg='REHEARSAL-QC', need 'H5R'" -- pack "$PACK" --leg H5R --subrun "$SUB0" --out "$W/tsp"
case_ o-exists 2 'RESULT rows_pack rc=2 OUT' 'exists' -- pack "$PACK" --leg REHEARSAL-QC --subrun "$SUB0" --out "$W/t0"
s=$(cpsub sub-rc); sed -i 's/^runcells2_rc=0$/runcells2_rc=1/' "$s/RUN.prov"
case_ p-rc 2 'RESULT rows_pack rc=2 PROV' 'runcells2_rc' -- pack "$PACK" --leg REHEARSAL-QC --subrun "$s" --out "$W/tp"
s=$(cpsub sub-sha); echo >> "$s/tasks.tsv"; echo "x	x	x	-1	-" >> "$s/tasks.tsv"
case_ p-tasksha 2 'RESULT rows_pack rc=2 PROV' 'tasks.tsv sha256' -- pack "$PACK" --leg REHEARSAL-QC --subrun "$s" --out "$W/tp2"
# ================= diagnostic (not a pass/fail case of the packager): the H5R label form =================
# I-25's .row echoes the TASK label (runcells2 passes it as --options; qpdcore.py parse_check requires the echo); for H5R that is
# the full member label `default+ens_member=x101+...`.  row_identity joins on the kit cell's BASE label.  Same bytes, label
# rewritten to the x101 form in the .row and the task line:
s=$(cpsub sub-l); L='default+ens_member=x101+x0_perturb_rel=3.552713678800501e-15+x0_perturb_seed=101'
sed -i "s/^options_label=default$/options_label=$L/" "$s/$T.row"; sed -i "s/\tdefault\t/\t$L\t/" "$s/tasks.tsv"; resha "$s"
case_ d-label-pack 0 'RESULT rows_pack rc=0' 'PACKED' -- pack "$PACK" --leg REHEARSAL-QC --subrun "$s" --out "$W/tl"
case_ d-label-ingest 0 'INGESTED RRL' 'written' -- hvb ingest "${CD[@]}" "$RT" RRL "$W/tl"
case_ d-label-read 2 'COUNT' 'join is not one-to-one' -- readv RID-L "$W/vl"
echo "REHEARSAL rows_pack cases=$n fails=$fails rc=$([ $fails = 0 ] && echo 0 || echo 1)"
[ $fails = 0 ]
