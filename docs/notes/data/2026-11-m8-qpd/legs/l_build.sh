#!/usr/bin/env bash
# QPD leg L-BUILD (DECLARATION-QPD D-7) on the kit: a shim, no logic.  Run inside a held box lane (never nests box-lane).
#   l_build.sh arms              -> `hvb build` every arm of round.toml (I-1's build and BINARIES record are the kit's)
#   l_build.sh F1|F3 XML [XML..] -> I-6 pass-set verdict over the ctest JUnit XML(s), recorded as precondition L-F1 / L-F3
#   l_build.sh i19-declare ARM             -> the arm's i19 lane (pdiv-cell harness, D-2.3) + a `declare` line
#   l_build.sh i19-diag DIAG_ID DERIVED_SHA -> the diagnostic binary of D-2.4 on the i19 lane + a `diag` line
# The two i19 steps (C739 ruling 1) do for the i19 lane exactly what `hvb build` does for the corpus lane: they call the
# kit's own `hvb.data.builds.build_arm` (from the detached kit CHECKOUT $HVB_KIT, KIT-TREE verified) with lanes_tree = the
# i19 harness's lanes tree, so build_id, recipe and the library closure are computed by the kit's code, the BUILD.json
# lands in $HVB_DATA/builds/<build_id>/ like every arm's, and the round store's BINARIES.json is NOT touched.  The record
# line (D-2.4 / D-2.3 BINARIES.txt fields) is appended to legs/lbuild/BINARIES-extra.txt; an id already recorded is refused.
#   env for the i19 steps: HVB_DATA, HVB_KIT (kit checkout at the pinned commit), HVEN_REPO (default ~/Projects/hven).
set -euo pipefail
legs=$(cd "$(dirname "$0")" && pwd); round="$legs/../round.toml"; hvb=(${HVB:-python3 -m hvb})
case "${1:?arms|F1|F3|i19-declare|i19-diag}" in
  arms) exec "${hvb[@]}" build "$round" ;;
  F1|F3) id="L-$1"; shift; out="${HVB_RESULT_DIR:?}/$id.hvcheck.json"
         "$legs/ctest_passset_qpd.py" --out "$out" "$@" || true
         exec "${hvb[@]}" precondition record "$round" "$id" --from "$out" ;;
  i19-declare|i19-diag) ;;
  *) echo "l_build.sh: unknown step $1" >&2; exit 2 ;;
esac

# ------------------------------------------------------------------ i19 steps (C739 ruling 1)
step=$1; shift
die() { echo "$1 $2" | tee /dev/stderr; echo "RESULT l_build $step rc=${3:-2} $1"; exit "${3:-2}"; }
instr="$legs/../INSTRUMENTS.txt"; extra="$legs/lbuild/BINARIES-extra.txt"
I19_SHA=56fa03fdf40acb38275f0a46058ddbd2da925f0e          # D-2.3: pdiv-cell harness i19 56fa03f (hven-bench-qpdr-i19)
I19_LANES_TREE=2282ece2b66d77f5ce0ad656c4fe413fb5f7d41f   # = git rev-parse 56fa03f:lanes (verified below)
PDIV6=(a70c79e34 1b3b5e06d c3b4b8f1d 964ea80ec 10f0b4699 fd8fb73f7)    # D-2.4 field 3, in this order
PDIV6_PROFILES="PDIV-DIAG,PDIV-DIAG-SEED-1,PDIV-DIAG-SEED-2,PDIV-SEEDONLY-1,PDIV-SEEDONLY-2"   # D-2.4.1 closed table
PDIV6_COLUMNS="side.backend_solves_detector,side.backend_solve_rhs_detector,side.backend_solve_refine_detector"   # D-2.4.1
: "${HVB_DATA:?}" "${HVB_KIT:?kit checkout}"; HVEN_REPO=${HVEN_REPO:-$HOME/Projects/hven}
echo "INSTRUMENT legs/l_build.sh blob $(git hash-object "$0") step $step argv $*"
echo "STAMP host=$(hostname) utc=$(date -u +%Y-%m-%dT%H:%M:%SZ) box_lane=${BOX_LANE:-unset} phys=${BOX_LANE_PHYS:-unset}"
# interpreter pin (INSTRUMENTS.txt INTERPRETER PIN)
PY="$HVB_DATA/venvs/kit-p5/bin/python"
pin_sha=$(grep -oE 'kit-p5\.pip-freeze\.txt, sha256 [0-9a-f]{64}' "$instr" | awk '{print $3}')
pin_ver=$(grep -oE '\), Python [0-9]+\.[0-9]+\.[0-9]+, created' "$instr" | awk '{print $3}' | tr -d ,)
live_sha=$("$PY" -m pip freeze | sha256sum | cut -c1-64); live_ver=$("$PY" -c 'import sys; print(sys.version.split()[0])')
[ -n "$pin_sha" ] && [ "$live_sha" = "$pin_sha" ] && [ "$live_ver" = "$pin_ver" ] \
  || die INTERP "python $PY $live_ver freeze $live_sha != pinned $pin_ver $pin_sha"
echo "INTERP python=$PY version=$live_ver freeze_sha256=$live_sha"
# kit checkout identity (the kit's own KIT-TREE algorithm) against INSTRUMENTS.txt
kit_tree=$(grep -oE 'KIT-TREE [0-9a-f]{40}' "$instr" | head -1 | awk '{print $2}')
kid=$(cd "$HVB_KIT" && TMPDIR="$HVB_DATA/tmp/g1b-build" PYTHONPATH="$HVB_KIT" "$PY" -c \
  'from pathlib import Path; import hvb.guard.self as s; k=s.kit_identity(Path(".")); print(k.version, k.tree, int(k.dirty))')
set -- $kid "$@"; kver=$1; ktree=$2; kdirty=$3; shift 3
[ "$ktree" = "$kit_tree" ] && [ "$kdirty" = 0 ] || die KIT "kit checkout $HVB_KIT tree $ktree dirty=$kdirty != KIT-TREE $kit_tree"
echo "KIT version=$kver tree=$ktree dirty=$kdirty checkout=$HVB_KIT head=$(git -C "$HVB_KIT" rev-parse HEAD)"
[ "$(git -C "$HVB_KIT" rev-parse "$I19_SHA:lanes")" = "$I19_LANES_TREE" ] || die BUILD-LANES "$I19_SHA:lanes != $I19_LANES_TREE"
[ -n "${BOX_LANE:-}" ] || die HOLD "not inside a box-lane hold"
mkdir -p "$HVB_DATA/tmp/g1b-build" "$(dirname "$extra")"; touch "$extra"
qb_sha=$(awk '/^\[\[arm\]\]/{a=1} a&&/^name = "QB"$/{q=1} q&&/^hven_sha/{gsub(/"/,"",$3); print $3; exit}' "$round")
[[ "$qb_sha" =~ ^[0-9a-f]{40}$ ]] || die CONFIG "QB hven_sha not found in round.toml"

build() {  # build NAME SHA -> prints the BUILD.json path; the kit's build_arm, lanes_tree = the i19 lanes tree
  local name=$1 sha=$2
  echo "HVB-CALL hvb.data.builds.build_arm arm=$name hven_sha=$sha lanes_tree=$I19_LANES_TREE kit_root=$HVB_KIT hven_repo=$HVEN_REPO" >&2
  (cd "$HVB_KIT" && TMPDIR="$HVB_DATA/tmp/g1b-build" PYTHONPATH="$HVB_KIT" HVB_DATA="$HVB_DATA" "$PY" -c '
import os, sys
from pathlib import Path
from hvb.data.builds import build_arm
from hvb.data.paths import build_dir
from hvb.run.lane import default_lane_config, read_lane_env
cfg = default_lane_config()
rec = build_arm(sys.argv[1], sys.argv[2], hven_repo=Path(sys.argv[3]), kit_root=Path(sys.argv[4]),
                lane=read_lane_env(os.environ, cfg), cfg=cfg, lanes_tree=sys.argv[5])
print(build_dir(rec.build_id) / "BUILD.json")' "$name" "$sha" "$HVEN_REPO" "$HVB_KIT" "$I19_LANES_TREE")
}
flags() {  # flags BUILD.json -> the D-2.3 flag fields (recipe, build type, compiler, every -D entry), TAB separated
  jq -r '["recipe=\(.recipe.id):\(.recipe.sha256)", "build_type=\(.build_type)", "compiler=\(.compiler)"]
         + [.cmake_cache | to_entries | sort_by(.key)[] | "D:\(.key)=\(.value)"] | join("\t")' "$1"
}
normflags() {  # normflags BUILD.json -> the -D set with the build's own install prefix, build dir and sha as placeholders
  local bdir sha; bdir=$(dirname "$1"); sha=$(jq -r .hven_sha "$1")
  flags "$1" | tr '\t' '\n' | sed -e "s#$bdir/install#@INSTALL@#g" -e "s#$bdir/lanesrc#@KIT@#g" -e "s#$bdir/src#@SRC@#g" -e "s#$sha#@SHA@#g"
}
binary() {  # binary BUILD.json -> build_id, prefix, lane path + sha256 (re-hashed), lane source, closure
  local bj=$1 lp; lp=$(jq -r .lane_path "$bj")
  [ "$(sha256sum "$lp" | cut -c1-64)" = "$(jq -r .lane_sha256 "$bj")" ] || die PIN-LANE "$lp does not hash to its BUILD.json"
  jq -r '["build_id=\(.build_id)", "prefix=\(.cmake_cache.CMAKE_INSTALL_PREFIX)", "lane_path=\(.lane_path)",
          "lane_sha256=\(.lane_sha256)", "lane_src=\(.lane_src)", "lib_closure_sha256=\(.lib_closure_sha256)",
          "libs=\(.libs | length)", "eigen_align=\(.eigen_align)"] | join("\t")' "$bj"
}

if [ "$step" = i19-declare ]; then
  arm=${1:?arm}; [ "$arm" = QB ] || die CONFIG-ARM "only QB has canonical i19 rows at G1-B (D-2.5 target table); got $arm"
  grep -qP "^declare\tarm=$arm\tlane=i19\t" "$extra" && die DUP "a declare line for $arm lane=i19 is already in $extra"
  bj=$(build "$arm" "$qb_sha"); echo "BUILT $arm lane=i19 $bj"
  bin=$(binary "$bj"); fl=$(flags "$bj")
  line="declare	arm=$arm	lane=i19	hven_sha=$qb_sha	base=$qb_sha	$bin	lane_harness=hven-bench $I19_SHA	$fl"
  printf '%s\n' "$line" >> "$extra"; echo "RECORD $(printf '%s' "$line" | cut -f1-12)"
  echo "RESULT l_build $step rc=0"; exit 0
fi

# i19-diag (I-1 --diag checks, D-6.2: id, patch blobs, re-derived tree, flags equal to the base arm's, closed lists)
did=${1:?diag id}; dsha=${2:?derived commit}
[ "$did" = "QB+pdiv6" ] || die DIAG-ID "unknown or not-yet-declared diag id $did (G1-B builds QB+pdiv6 only)"
grep -qP "^diag\tdiag_id=\Q$did\E\t" "$extra" && die DUP "a diag line for $did is already in $extra"
base=$(grep -P "^declare\tarm=QB\tlane=i19\t" "$extra" || true)
[ "$(printf '%s\n' "$base" | grep -c .)" = 1 ] || die BINARIES "need exactly one QB lane=i19 declare line in $extra first"
base_sha=$(printf '%s' "$base" | tr '\t' '\n' | sed -n 's/^hven_sha=//p')
[ "$base_sha" = "$qb_sha" ] || die BINARIES "QB declare sha $base_sha != round.toml QB $qb_sha"
patches=""; n=0; wt="$HVB_DATA/tmp/g1b-build/rederive.$$"
git -C "$HVEN_REPO" worktree add -q --detach "$wt" "$base_sha"
trap 'git -C "$HVEN_REPO" worktree remove --force "$wt" >/dev/null 2>&1 || true' EXIT
for c in "${PDIV6[@]}"; do
  n=$((n+1)); p="diag/pdiv-$n-$c.patch"; f="$legs/$p"; [ -f "$f" ] || die DIAG-PATCH "missing $p"
  b=$(git hash-object "$f"); s=$(sha256sum "$f" | cut -c1-64)
  cb=$(git -C "$legs" log -1 --format=%H -- "$p"); [ -n "$cb" ] || die DIAG-PATCH "$p is not committed"
  [ "$(git -C "$legs" rev-parse "HEAD:docs/notes/data/2026-11-m8-qpd/legs/$p" 2>/dev/null)" = "$b" ] || die DIAG-PATCH "$p differs from its committed blob"
  git -C "$wt" -c user.name=hvb -c user.email=hvb@localhost am --keep-cr -q "$f" || die DIAG-PATCH "$p does not apply"
  patches+="${patches:+,}legs/$p:$b:$s"
done
rtree=$(git -C "$wt" rev-parse 'HEAD^{tree}'); dtree=$(git -C "$HVEN_REPO" rev-parse "$dsha^{tree}")
[ "$rtree" = "$dtree" ] || die DIAG-TREE "re-derived tree $rtree != tree of $dsha ($dtree)"
[ "$(git -C "$HVEN_REPO" rev-parse "$dsha~6")" = "$base_sha" ] || die DIAG-TREE "$dsha~6 is not the base $base_sha"
echo "DERIVED $did commit $dsha tree $dtree (re-derived from the committed patches onto $base_sha in a throwaway worktree)"
bj=$(build "$did" "$dsha"); echo "BUILT $did lane=i19 $bj"
bbj=$(dirname "$(printf '%s' "$base" | tr '\t' '\n' | sed -n 's/^lane_path=//p')"); bbj="${bbj%/lane/lanes/hven}/BUILD.json"
[ -f "$bbj" ] || die BINARIES "no BUILD.json for the base declare line ($bbj)"
diff <(normflags "$bbj") <(normflags "$bj") >/dev/null || die DIAG-FLAGS "the -D set / recipe / compiler differ from the base arm's: $(diff <(normflags "$bbj") <(normflags "$bj") | head -5 | tr '\n' ' ')"
bin=$(binary "$bj"); fl=$(flags "$bj")
line="diag	diag_id=$did	base_arm=QB	base_sha=$base_sha	patches=$patches	derived_commit=$dsha	derived_tree=$dtree	$bin	lane_harness=hven-bench $I19_SHA	$fl	env_profiles=$PDIV6_PROFILES	diag_columns=$PDIV6_COLUMNS"
printf '%s\n' "$line" >> "$extra"; echo "RECORD $(printf '%s' "$line" | cut -f1-8)"
echo "RESULT l_build $step rc=0"
