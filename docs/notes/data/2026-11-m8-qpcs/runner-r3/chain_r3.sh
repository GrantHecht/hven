#!/usr/bin/env bash
# chain_r3.sh -- the QPC-S measurement legs as ONE detached, resumable chain (DECLARATION-QPCS-legs-r3 as amended by r4).
#
#   setsid -f bash runner-r3/chain_r3.sh > .scratch/legs-r3/chain.log 2>&1        (run from the worktree root; NOT under box-lane)
#
# Leg order (settler ruling: QPC-S is a tier-1, default-off, measurement-only round; L5 is DEFERRED and is not run here, and L7 is
# the landing PR's CI, not a box leg):   L0  L1  L2  L2W  L3  L4  L6
#   L1 and L2 share one run of B8, X8 and RD8 (four corpora + SENS-Q) into .scratch/legs-r3/store; the run is the first act of L1.
#   L3 runs RD8ON (four corpora + SENS-Q --witness 1) into the same store.
# Every leg: preflight_leg.sh <leg> first (rc != 0 = STOP 14); the leg; the leg's declared reader(s) with outputs under
# docs/notes/data/2026-11-m8-qpcs/gate-r3/<leg>/; preflight again (an instrument that changed after the leg's first row = STOP 15);
# then gate-r3/<leg>.done.  Any reader rc != 0, or any other STOP of r3-7, writes gate-r3/chain-r3.STOPPED (leg, step, reason) and
# exits 1.  gate-r3/chain-r3.DONE is written when every leg has passed.  Nothing is patched to pass.
#
# Resumable: a leg with gate-r3/<leg>.done is skipped; inside a leg every step has a marker under .scratch/legs-r3/chain-state/ and a
# finished step is skipped.  A partly filled arm store (the runner refuses a non-empty arm directory by design) is resumed through the
# harness's own cell-level resume (`i19_run.py arm`: only cells with no row are planned), exactly the call run_arm_r3.sh makes.  A
# partly written SENS-Q file set (the grid runner refuses an existing <arm>.csv) is moved OUT of the store root to
# .scratch/legs-r3/partial/ and that arm's SENS-Q is re-run from its first row (SENS-Q rows are not resumable by their runner).
# After a STOP is diagnosed, remove gate-r3/chain-r3.STOPPED and relaunch; the chain refuses to start while the file exists.
#
# Protocol notes.  MKL_NUM_THREADS=1 OMP_NUM_THREADS=1 (env_r3.sh).  Every box acquisition is its own box-lane call (the runners take
# their own; this script wraps only the steps that do not).  HVEN_BENCH_XHASH_SIDE is exported per arm because the comparers require
# the x hash side files (xhash-<arm>.csv) and run_arm_r3.sh does not set it; L2W uses its own directory (as r2 did) so that the L2W
# cells never share a side file with the L1/L2 cells of the same arm.  HOLDOUT is never touched (the corpora are the four named
# ones).  The census store is not read.
#
# Rehearsal: CHAIN_REHEARSE=1 CHAIN_GATE_DIR=<scratch> CHAIN_STATE_DIR=<scratch> runs one synthetic leg `RH` (no box, no store);
# CHAIN_RH_READER overrides its reader command (default `true`).  Used by runner-r3's chain rehearsal to prove that a failing reader
# writes chain-r3.STOPPED and that a second launch skips a finished leg.
set -uo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$here/env_r3.sh"
export PATH="$HOME/.local/bin:$PATH"
GATE="${CHAIN_GATE_DIR:-$R3/gate-r3}"
STATE="${CHAIN_STATE_DIR:-$SCR/chain-state}"
CLOG="$SCR/chain-logs"
STORE="$SCR/store"; STOREW="$SCR/store-l2w"
XD="$SCR/xhash"; XDW="$SCR/xhash-l2w"
LEG="$R3/legs-r3"
CORPORA="TRAIN-238,CAP-238-1,CAP-238-01,NLP-46"
CORP="TRAIN-238:238,CAP-238-1:238,CAP-238-01:238,NLP-46:46"
GT=/home/ghecht/Projects/hven/build/_deps/googletest-src
RDA_SHA=5466e5367
P7=/home/ghecht/Projects/hven/.claude/worktrees/qpcs/.scratch/p7
OFFPY=/home/ghecht/Projects/hven/.claude/worktrees/qpcs/.scratch/venv/bin/python
NDUMPS_TRAIN=1038; NDUMPS_SENSQ=78
cur_leg="-"; cur_step="-"

utc() { date -u +%Y-%m-%dT%H:%M:%SZ; }
say() { echo "CHAIN $(utc) [$cur_leg/$cur_step] $*"; }
mkdir -p "$GATE" "$STATE" "$CLOG"

stop() {  # stop <reason...>
  local reason="$*"
  { echo "leg: $cur_leg"; echo "step: $cur_step"; echo "reason: $reason"; echo "utc: $(utc)"; echo "pid: $$"; echo "chain: $0"
    echo "head: $(git -C "$W" rev-parse HEAD 2>/dev/null)"; } > "$GATE/chain-r3.STOPPED"
  say "STOPPED: $reason"
  command -v moshi-hook >/dev/null 2>&1 && moshi-hook notify "QPC-S chain STOPPED at $cur_leg/$cur_step: $reason" >/dev/null 2>&1 || true
  exit 1
}
marker() { echo "$STATE/$1.done"; }
is_done() { [ -f "$(marker "$1")" ]; }
mark() { echo "$(utc) pid=$$" > "$(marker "$1")"; }
step() { cur_step="$1"; say "begin"; }

# reader <leg> <name> <cmd...>: runs the reader, stores its output under gate-r3/<leg>/<name>.txt, STOPs on rc != 0.
reader() {
  local leg="$1" name="$2"; shift 2
  mkdir -p "$GATE/$leg"
  cur_step="reader:$name"; say "run: $*"
  "$@" > "$GATE/$leg/$name.txt" 2>&1; local rc=$?
  echo "rc=$rc" > "$GATE/$leg/$name.rc"
  say "reader rc=$rc ($GATE/$leg/$name.txt)"
  if [ "$rc" != 0 ]; then
    local wall; wall=$(grep -c 'dnf_wall on .* only' "$GATE/$leg/$name.txt" 2>/dev/null || true)
    stop "reader $name rc=$rc (one-arm dnf_wall DIFF lines: ${wall:-0}; those alone go through the r3-9 solo re-run before they are a deviation) -- see $GATE/$leg/$name.txt"
  fi
}

preflight() {  # preflight <leg> <tag>
  local leg="$1" tag="$2"; mkdir -p "$GATE/$leg"
  cur_step="preflight-$tag"
  bash "$LEG/preflight_leg.sh" "$leg" > "$GATE/$leg/preflight-$tag.txt" 2>&1; local rc=$?
  say "preflight_leg.sh $leg rc=$rc"
  if [ "$rc" != 0 ]; then
    [ "$tag" = pre ] && stop "STOP 14: preflight_leg.sh $leg rc=$rc (leg not stage-2 complete)" || stop "STOP 15: preflight_leg.sh $leg rc=$rc AFTER the leg's rows (an instrument changed)"
  fi
}

leg_done() { echo "$(utc) pid=$$ head=$(git -C "$W" rev-parse HEAD)" > "$GATE/$1.done"; say "LEG $1 DONE"; }

# ---------------------------------------------------------------------------------------------------------------- arm runs
arm_fresh() {  # arm_fresh <arm> <store>: true iff no corpus arm directory holds anything
  local arm="$1" store="$2" c; IFS=, read -ra cs <<< "$CORPORA"
  for c in "${cs[@]}"; do [ -d "$store/$c/$arm" ] && [ -n "$(ls -A "$store/$c/$arm")" ] && return 1; done
  return 0
}
harness_line() {  # sets bin prefix sha for <arm> from harness-binaries.txt
  local arm="$1" hb="$SCR/harness-binaries.txt" line
  [ -f "$hb" ] || python3 "$here/harness_binaries_r3.py" "$BINARIES" "$hb" || stop "cannot derive $hb"
  line="$(grep "^declare $arm " "$hb")" || stop "harness-binaries.txt has no line for $arm"
  bin="$(echo "$line" | tr ' ' '\n' | grep '^bin=' | cut -d= -f2-)"; prefix="$(echo "$line" | tr ' ' '\n' | grep '^prefix=' | cut -d= -f2-)"
  sha="$(echo "$line" | awk '{print $(NF-1)}')"
  [ -x "$bin" ] && [ -d "$prefix" ] || stop "lane $bin or prefix $prefix missing for $arm"
}
run_corpora() {  # run_corpora <arm>: four corpora of one arm into the L1/L2/L3 store, one step marker per arm
  local arm="$1" name="run.$1" log="$CLOG/run-$1.log" rc
  is_done "$name" && { say "step $name already done"; return 0; }
  cur_step="$name"; mkdir -p "$XD" "$STORE"
  export HVEN_BENCH_XHASH_SIDE="$XD/xhash-$arm.csv"
  if arm_fresh "$arm" "$STORE"; then
    [ -e "$HVEN_BENCH_XHASH_SIDE" ] && stop "fresh arm store but $HVEN_BENCH_XHASH_SIDE exists (stale side file)"
    say "fresh run: run_arm_r3.sh $arm (log $log)"
    bash "$here/run_arm_r3.sh" "$arm" --store "$STORE" >> "$log" 2>&1; rc=$?
  else
    say "RESUME: $arm store is partly filled; harness cell-level resume (log $log)"
    harness_line "$arm"
    { echo "CHAIN resume $arm $(utc)"
      ( cd "$BENCH" && "$PY" "$BENCH/tu/i19_run.py" arm "$arm" --store "$STORE" --binary "$bin" --hven-sha "$sha" --hven-prefix "$prefix" \
          --binaries "$SCR/harness-binaries.txt" --corpora "$CORPORA" --phase all ); echo "RUN_ARM_R3 $arm harness rc=$? $(date -Is)"
      IFS=, read -ra cs <<< "$CORPORA"; python3 "$here/postcheck_r3.py" "$STORE" "$arm" "${cs[@]}"
    } >> "$log" 2>&1; rc=$?
  fi
  say "arm run rc=$rc"
  if [ "$rc" = 1 ] && tail -n 40 "$log" | grep -q "RUN_ARM_R3 $arm harness rc=0"; then
    say "NOTE: harness rc 0, postcheck rc 1 (some error rows): recorded; the comparers' R-ERR rules judge them"
  elif [ "$rc" != 0 ]; then
    stop "arm run $arm rc=$rc (log $log)"
  fi
  [ -s "$HVEN_BENCH_XHASH_SIDE" ] || stop "arm $arm finished but its x-hash side file $HVEN_BENCH_XHASH_SIDE is missing or empty (the comparers would see every x hash missing)"
  unset HVEN_BENCH_XHASH_SIDE
  mark "$name"
}
run_sensq() {  # run_sensq <arm>
  local arm="$1" name="sensq.$1" log="$CLOG/sensq-$1.log" rc
  is_done "$name" && { say "step $name already done"; return 0; }
  cur_step="$name"; mkdir -p "$STORE/sensq"
  if [ -e "$STORE/sensq/$arm.csv" ] || [ -e "$STORE/sensq/$arm.log" ] || [ -e "$STORE/sensq/$arm.prov" ]; then
    local pd="$SCR/partial/sensq-$arm-$(date -u +%Y%m%dT%H%M%SZ)"; mkdir -p "$pd"
    say "partial SENS-Q for $arm moved out of the store root to $pd (SENS-Q rows are not resumable)"
    for e in csv log prov; do [ -e "$STORE/sensq/$arm.$e" ] && mv "$STORE/sensq/$arm.$e" "$pd/"; done
  fi
  say "box-lane -- sensq_r3.sh $arm (log $log)"
  box-lane -- bash "$here/sensq_r3.sh" "$arm" --store "$STORE" >> "$log" 2>&1; rc=$?
  say "sensq rc=$rc"
  [ "$rc" = 0 ] || stop "SENS-Q $arm rc=$rc (log $log)"
  mark "$name"
}

# ---------------------------------------------------------------------------------------------------------------- L0
guard_commits="3929c36f6 d75a4d7aa cea63964f f16d89393 $RDA_SHA"
build_tree() {  # build_tree <name> <src> <bdir> <Release|Debug>  (one box-lane acquisition; the .scratch/build.sh recipe of the R1 builds)
  local name="$1" src="$2" b="$3" ty="$4"
  is_done "L0.build.$name" && { say "step L0.build.$name already done"; return 0; }
  cur_step="L0.build.$name"; mkdir -p "$(dirname "$b")"
  say "box-lane build $name ($ty) src=$src bdir=$b"
  box-lane -- bash -c '
    set -euo pipefail; src="$1"; b="$2"; ty="$3"; gt="$4"
    cmake -S "$src" -B "$b" -G Ninja -DCMAKE_BUILD_TYPE="$ty" -DCMAKE_CXX_COMPILER=/usr/bin/clang++ -DCMAKE_EXPORT_COMPILE_COMMANDS=TRUE \
      -DHVEN_FP_MODE=SAFER_FAST -DHVEN_BUILD_BENCH=ON -DFETCHCONTENT_SOURCE_DIR_GOOGLETEST="$gt" -DCMAKE_INSTALL_PREFIX="$b/install" > "$b.configure.log" 2>&1
    cmake --build "$b" -j "${BOX_LANE_JOBS:-4}"' _ "$src" "$b" "$ty" "$GT" > "$CLOG/L0-build-$name.log" 2>&1; local rc=$?
  say "build $name rc=$rc"
  [ "$rc" = 0 ] || stop "build $name rc=$rc (log $CLOG/L0-build-$name.log)"
  mark "L0.build.$name"
}
ctest_tree() {  # ctest_tree <name> <bdir>: one box-lane acquisition; the pass/fail verdict is the pass-set reader's, not ctest's rc
  local name="$1" b="$2" xml="$GATE/L0/ctest-$1.junit.xml"
  is_done "L0.ctest.$name" && { say "step L0.ctest.$name already done"; return 0; }
  cur_step="L0.ctest.$name"; rm -f "$xml"
  say "box-lane ctest $name bdir=$b"
  box-lane -- bash -c 'cd "$1" && ctest -j"${BOX_LANE_JOBS:-4}" --output-on-failure --output-junit "$2"' _ "$b" "$xml" > "$CLOG/L0-ctest-$name.log" 2>&1; local rc=$?
  say "ctest $name rc=$rc (not read alone; ctest_passset.py decides)"
  echo "rc=$rc" > "$GATE/L0/ctest-$name.rc"
  [ -s "$xml" ] || stop "ctest $name produced no junit XML (rc=$rc, log $CLOG/L0-ctest-$name.log)"
  mark "L0.ctest.$name"
}
leg_L0() {
  cur_leg=L0; preflight L0 pre
  cur_step="identity"
  local rda full
  rda="$(git -C "$W" rev-parse "$RDA_SHA^{commit}")" || stop "RDA' $RDA_SHA does not resolve"
  grep -q "^declare RD8 hven_sha=$rda " "$BINARIES" || stop "BINARIES RD8 hven_sha is not $rda"
  [ -z "$(git -C "$W" diff --name-only "$rda" HEAD -- src include CMakeLists.txt cmake dep)" ] || stop "src/include/CMake of HEAD differ from RDA' $rda: the worktree builds would not be RDA'"
  local extra; extra="$(git -C "$W" diff --name-only "$rda" HEAD -- tests | grep -vE '^tests/qp/witness_(mutations|replay)/' || true)"
  [ -z "$extra" ] || stop "tests/ of HEAD differ from RDA' outside the L4/L6 tooling: $extra"
  { echo "RDA' = $rda"; echo "B' = $(git -C "$W" rev-parse f02e11035^{commit})"; echo "worktree HEAD = $(git -C "$W" rev-parse HEAD)"
    echo "worktree src/include/CMake/dep identical to RDA'; tests/ differ only in tests/qp/witness_{mutations,replay}/ (L4/L6 tooling, no ctest name)"; echo "utc $(utc)"; } > "$GATE/L0/provenance.txt"
  mkdir -p "$GATE/L0"
  if ! is_done L0.guard; then
    step guard
    local c
    for c in $guard_commits; do
      python3 "$LEG/c2_static_guard.py" "$W" f02e11035 "$c" --require-src-change > "$GATE/L0/guard-$c.txt" 2>&1; local rc=$?
      say "c2_static_guard.py $c rc=$rc"
      [ "$rc" = 0 ] || stop "STOP 10: c2_static_guard.py rc=$rc on $c ($GATE/L0/guard-$c.txt)"
    done
    mark L0.guard
  fi
  build_tree bprime-rel "$ARMS/B8/src" "$SCR/l0/b-bprime-rel" Release
  build_tree bprime-dbg "$ARMS/B8/src" "$SCR/l0/b-bprime-dbg" Debug
  build_tree rda-rel "$W" "$W/.scratch/b-rel" Release
  build_tree rda-dbg "$W" "$W/.scratch/b-dbg" Debug
  ctest_tree bprime-rel "$SCR/l0/b-bprime-rel"
  ctest_tree rda-rel "$W/.scratch/b-rel"
  ctest_tree bprime-dbg "$SCR/l0/b-bprime-dbg"
  ctest_tree rda-dbg "$W/.scratch/b-dbg"
  reader L0 passset python3 "$LEG/ctest_passset.py" --b-release "$GATE/L0/ctest-bprime-rel.junit.xml" --rda-release "$GATE/L0/ctest-rda-rel.junit.xml" \
    --b-debug "$GATE/L0/ctest-bprime-dbg.junit.xml" --rda-debug "$GATE/L0/ctest-rda-dbg.junit.xml"
  preflight L0 post
  leg_done L0
}

# ---------------------------------------------------------------------------------------------------------------- L1 / L2
leg_L1() {
  cur_leg=L1; preflight L1 pre
  local a; for a in B8 X8 RD8; do run_corpora "$a"; done
  for a in B8 X8 RD8; do run_sensq "$a"; done
  reader L1 corpora python3 "$LEG/qpcs_compare_r3.py" --leg L1 --store "$STORE" --bench "$BENCH" --xhash-dir "$XD" --baseline B8 --corpora "$CORP" \
    --out-dir "$GATE/L1" X8
  reader L1 sensq python3 "$LEG/sensq_compare_r3.py" --leg L1 --store "$STORE" --baseline B8 --out-dir "$GATE/L1" X8
  preflight L1 post
  leg_done L1
}
leg_L2() {
  cur_leg=L2; preflight L2 pre
  reader L2 corpora python3 "$LEG/qpcs_compare_r3.py" --leg L2 --store "$STORE" --bench "$BENCH" --xhash-dir "$XD" --baseline B8 --corpora "$CORP" \
    --out-dir "$GATE/L2" RD8
  reader L2 sensq python3 "$LEG/sensq_compare_r3.py" --leg L2 --store "$STORE" --baseline B8 --out-dir "$GATE/L2" RD8
  preflight L2 post
  leg_done L2
}

# ---------------------------------------------------------------------------------------------------------------- L2W
l2w_groups() {  # prints `label<TAB>set_version<TAB>problem_set<TAB>p1,p2,...` per (label, set_version, problem_set) from the derived cell list
  python3 - "$GATE/L2W/L2W-cells.txt" "$STORE/NLP-46/B8" <<'PY'
import csv, os, sys
cells, root = sys.argv[1], sys.argv[2]
want = {}
for ln in open(cells):
    ln = ln.strip()
    if not ln or ln.startswith("#") or ln.startswith("n="):
        continue
    corpus, cid = ln.split(" ", 1)
    if corpus != "NLP-46":
        sys.exit("L2W cell %s is in corpus %s: this chain derives run terms for NLP-46 only" % (cid, corpus))
    want[cid] = None
for dp, _, fn in os.walk(root):
    if "results.csv" in fn:
        rows = [l for l in open(os.path.join(dp, "results.csv"), newline="") if not l.startswith("#")]
        for r in csv.DictReader(rows):
            if r["cell_id"] in want:
                want[r["cell_id"]] = (r["options_label"], r["set_version"], r["problem_set"], r["problem"], r["lane"], r["split"])
groups = {}
for cid, v in sorted(want.items()):
    if v is None:
        sys.exit("L2W cell %s has no B8 row" % cid)
    label, sv, ps, prob, lane, split = v
    if lane != "hven-sqp" or split != "TRAIN":
        sys.exit("L2W cell %s lane/split %s/%s unexpected" % (cid, lane, split))
    groups.setdefault((label, sv, ps), []).append(prob)
for (label, sv, ps), probs in sorted(groups.items()):
    print("%s\t%s\t%s\t%s" % (label, sv, ps, ",".join(sorted(probs))))
PY
}
run_l2w_arm() {  # run_l2w_arm <arm>: r2's run_l2w.sh on the derived cells: budget-iters 2, budget-wall 1200 s, co-run width 4, one box-lane acquisition per (arm, label)
  local arm="$1" label sv ps probs out rc
  harness_line "$arm"
  while IFS=$'\t' read -r label sv ps probs; do
    local name="L2W.run.$arm.$label.$(echo "$sv" | tr -c 'A-Za-z0-9' _)"
    is_done "$name" && { say "step $name already done"; continue; }
    cur_step="$name"; out="$STOREW/L2W/$arm/$label/leg"
    if [ -e "$out" ] && [ -n "$(ls -A "$out")" ]; then
      local pd="$SCR/partial/l2w-$arm-$label-$(date -u +%Y%m%dT%H%M%SZ)"; mkdir -p "$pd"; mv "$out" "$pd/"
      say "partial L2W leg $out moved to $pd and re-run (a leg is one acquisition)"
    fi
    mkdir -p "$(dirname "$out")" "$XDW"
    say "box-lane L2W $arm $label [$sv] problems=$probs"
    ( export HVEN_BENCH_ARM_SHA="$sha" HVEN_BENCH_ARM_PREFIX="$prefix" HVEN_BENCH_XHASH_SIDE="$XDW/xhash-$arm.csv"
      cd "$BENCH" && box-lane -- "$PY" "$BENCH/runners/run_serial.py" --out "$out" --problems "$probs" --split TRAIN --problem-set "$ps" \
        --set-version "$sv" --lanes hven-sqp --options "$label" --budget-iters 2 --budget-wall-s 1200.0 --binary "$bin" --corun-width 4
    ) >> "$CLOG/l2w-$arm.log" 2>&1; rc=$?
    say "L2W $arm $label rc=$rc"
    if [ "$rc" = 1 ] && "$PY" -c "import sys; sys.path.insert(0,'$BENCH/tu'); sys.path.insert(0,'$BENCH'); import cells; sys.exit(0 if cells._rows_without_errors(['--out','$out']) else 1)"; then
      say "NOTE: run_serial rc 1 with only solver-exception error rows: accepted as i19_run.run_leg accepts it"
    elif [ "$rc" != 0 ]; then
      stop "L2W run $arm $label rc=$rc (log $CLOG/l2w-$arm.log)"
    fi
    mark "$name"
  done < "$GATE/L2W/run-terms.txt"
}
leg_L2W() {
  cur_leg=L2W; preflight L2W pre
  mkdir -p "$GATE/L2W"
  reader L2W cells python3 "$LEG/l2w_cells_r3.py" --leg L2W --store "$STORE" --corpora "$CORP" --out-dir "$GATE/L2W"
  local n; n="$(grep '^n=' "$GATE/L2W/L2W-cells.txt" | cut -d= -f2)"
  [ -n "$n" ] || stop "L2W-cells.txt carries no n="
  say "L2W n=$n"
  if [ "$n" = 0 ]; then
    say "no NOT-REACHED cells: L2W is vacuous by rule (r3-4.5), recorded"
    echo "n=0: no NOT-REACHED cells; L2W vacuous by rule, not by failure" > "$GATE/L2W/VACUOUS.txt"
  else
    l2w_groups > "$GATE/L2W/run-terms.txt" 2> "$GATE/L2W/run-terms.err" || stop "cannot derive the L2W run terms: $(cat "$GATE/L2W/run-terms.err")"
    local a; for a in B8 X8 RD8; do run_l2w_arm "$a"; done
    mkdir -p "$GATE/L2W/with-store"
    reader L2W cells-with-store python3 "$LEG/l2w_cells_r3.py" --leg L2W --store "$STORE" --corpora "$CORP" --l2w-store "$STOREW" --out-dir "$GATE/L2W/with-store"
    reader L2W compare python3 "$LEG/qpcs_compare_r3.py" --leg L2W --store "$STOREW" --bench "$BENCH" --xhash-dir "$XDW" --baseline B8 \
      --corpora "L2W:$n" --out-dir "$GATE/L2W" X8 RD8
  fi
  preflight L2W post
  leg_done L2W
}

# ---------------------------------------------------------------------------------------------------------------- L3
leg_L3() {
  cur_leg=L3; preflight L3 pre
  run_corpora RD8ON
  run_sensq RD8ON
  reader L3 corpora python3 "$LEG/qpcs_l3_reader.py" --leg L3 --store "$STORE" --bench "$BENCH" --xhash-dir "$XD" --corpora "$CORP" --out-dir "$GATE/L3" B8 RD8ON
  reader L3 sensq python3 "$LEG/sensq_compare_r3.py" --leg L3 --store "$STORE" --baseline B8 --witness --out-dir "$GATE/L3" RD8ON
  preflight L3 post
  leg_done L3
}

# ---------------------------------------------------------------------------------------------------------------- L4
l4_dumps() { echo "$P7/dumps-train $P7/dumps-sensq"; }
leg_L4() {
  cur_leg=L4; preflight L4 pre
  mkdir -p "$GATE/L4" "$SCR/l4"
  local rda; rda="$(git -C "$W" rev-parse "$RDA_SHA^{commit}")"
  cur_step=identity
  bash "$LEG/l4_identity.sh" "$W" "$rda" > "$GATE/L4/identity.txt" 2>&1; local rc=$?
  say "l4_identity.sh rc=$rc (rc 1 CHANGED is the expected report; L4 is re-run, r3-4 L4 row)"
  [ "$rc" = 0 ] || [ "$rc" = 1 ] || stop "l4_identity.sh rc=$rc ($GATE/L4/identity.txt)"
  cur_step=dumps
  local nt ns; nt=$(ls "$P7/dumps-train" | wc -l); ns=$(ls "$P7/dumps-sensq" | wc -l)
  [ "$nt" = "$NDUMPS_TRAIN" ] && [ "$ns" = "$NDUMPS_SENSQ" ] || stop "p7 dump counts $nt/$ns are not $NDUMPS_TRAIN/$NDUMPS_SENSQ"
  { echo "dumps-train $nt files; dumps-sensq $ns files; listing sha256 $( (ls "$P7/dumps-train"; ls "$P7/dumps-sensq") | sha256sum | cut -d' ' -f1)"; } > "$GATE/L4/dumps.txt"
  # builds: production replay in the RDA' Release tree, strict-IEEE replay in its own tree
  if ! is_done L4.build.prod; then
    cur_step=L4.build.prod
    box-lane -- bash -c 'cmake --build "$1" -j "${BOX_LANE_JOBS:-4}" --target hven_witness_replay' _ "$W/.scratch/b-rel" > "$CLOG/L4-build-prod.log" 2>&1 || stop "production replay build failed ($CLOG/L4-build-prod.log)"
    mark L4.build.prod
  fi
  if ! is_done L4.build.strict; then
    cur_step=L4.build.strict
    box-lane -- bash -c '
      set -euo pipefail; b="$1"; w="$2"; gt="$3"
      cmake -S "$w" -B "$b" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=/usr/bin/clang++ -DCMAKE_EXPORT_COMPILE_COMMANDS=TRUE \
        -DHVEN_FP_MODE=STRICT "-DCMAKE_CXX_FLAGS=-fno-fast-math -ffp-contract=off" -DHVEN_BUILD_BENCH=OFF -DHVEN_BUILD_EXAMPLES=OFF \
        -DFETCHCONTENT_SOURCE_DIR_GOOGLETEST="$gt" > "$b.configure.log" 2>&1
      cmake --build "$b" -j "${BOX_LANE_JOBS:-4}" --target hven_witness_replay' _ "$SCR/l4/b-strict" "$W" "$GT" > "$CLOG/L4-build-strict.log" 2>&1 || stop "strict replay build failed ($CLOG/L4-build-strict.log)"
    python3 - "$SCR/l4/b-strict/compile_commands.json" <<'PY' || stop "the strict tree does not compile stationarity_witness.cpp strict-IEEE (see compile_commands.json)"
import json, sys
e = [x for x in json.load(open(sys.argv[1])) if x["file"].endswith("src/qp/walk/stationarity_witness.cpp")]
c = e[0]["command"] if e else ""
sys.exit(0 if e and "-ffp-contract=off" in c and "-ffast-math" not in c else 1)
PY
    mark L4.build.strict
  fi
  if ! is_done L4.offline; then
    cur_step=L4.offline
    box-lane -- bash -c 'OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1 MKL_NUM_THREADS=1 "$1" -I "$2/tests/qp/witness_replay/witness_eval_aligned.py" "$3" "$4" "$5"' _ \
      "$OFFPY" "$W" "$GATE/L4/offline.tsv" "$P7/dumps-train" "$P7/dumps-sensq" > "$CLOG/L4-offline.log" 2>&1 || stop "offline reference failed ($CLOG/L4-offline.log)"
    mark L4.offline
  fi
  local v exe
  for v in strict production; do
    is_done "L4.replay.$v" && continue
    cur_step="L4.replay.$v"
    [ "$v" = strict ] && exe="$SCR/l4/b-strict/tests/qp/hven_witness_replay" || exe="$W/.scratch/b-rel/tests/qp/hven_witness_replay"
    [ -x "$exe" ] || stop "replay binary $exe missing"
    box-lane -- "$exe" "$GATE/L4/replay-$v.tsv" "$P7/dumps-train" "$P7/dumps-sensq" > "$CLOG/L4-replay-$v.log" 2>&1 || stop "replay ($v) failed ($CLOG/L4-replay-$v.log)"
    mark "L4.replay.$v"
  done
  reader L4 compare-offline-strict python3 "$W/tests/qp/witness_replay/compare_l4.py" "$GATE/L4/offline.tsv" "$GATE/L4/replay-strict.tsv" --name offline-vs-strict
  reader L4 compare-offline-production python3 "$W/tests/qp/witness_replay/compare_l4.py" "$GATE/L4/offline.tsv" "$GATE/L4/replay-production.tsv" --name offline-vs-production
  reader L4 compare-strict-production python3 "$W/tests/qp/witness_replay/compare_l4.py" "$GATE/L4/replay-strict.tsv" "$GATE/L4/replay-production.tsv" --name strict-vs-production
  preflight L4 post
  leg_done L4
}

# ---------------------------------------------------------------------------------------------------------------- L6
leg_L6() {
  cur_leg=L6; preflight L6 pre
  mkdir -p "$GATE/L6"
  cur_step=build; box-lane -- bash -c 'cmake --build "$1" -j "${BOX_LANE_JOBS:-4}"' _ "$W/.scratch/b-rel" > "$CLOG/L6-build.log" 2>&1 || stop "Release build for L6 failed ($CLOG/L6-build.log)"
  reader L6 run_mutations box-lane -- python3 "$W/tests/qp/witness_mutations/run_mutations.py" "$W/.scratch/b-rel"
  # completeness mutants: run and REPORTED, no rc and no bar (r3-4.10, INTERPRETATIONS reading 15); never a STOP, rc recorded
  if ! is_done L6.l4mut; then
    cur_step=L6.l4mut; say "run_l4_mutations.py (reported, non-gating)"
    mkdir -p "$SCR/l6/l4mut"
    python3 "$W/tests/qp/witness_replay/run_l4_mutations.py" "$W/.scratch/b-rel" "$SCR/l6/l4mut" "$GATE/L4/offline.tsv" -- "$P7/dumps-train" "$P7/dumps-sensq" --lane \
      > "$GATE/L6/l4-mutations.txt" 2>&1; echo "rc=$? (declares no rc and no bar; reported only)" > "$GATE/L6/l4-mutations.rc"
    say "l4 completeness mutants: $(cat "$GATE/L6/l4-mutations.rc")"
    mark L6.l4mut
  fi
  preflight L6 post
  leg_done L6
}

# ---------------------------------------------------------------------------------------------------------------- rehearsal leg
leg_RH() {
  cur_leg=RH; cur_step=reader
  reader RH synthetic bash -c "${CHAIN_RH_READER:-true}"
  leg_done RH
}

# ---------------------------------------------------------------------------------------------------------------- main
say "chain start pid=$$ argv='bash $0' gate=$GATE state=$STATE head=$(git -C "$W" rev-parse HEAD 2>/dev/null)"
[ ! -e "$GATE/chain-r3.STOPPED" ] || { say "refusing to start: $GATE/chain-r3.STOPPED exists (diagnose, then remove it)"; cat "$GATE/chain-r3.STOPPED"; exit 1; }
[ ! -e "$GATE/chain-r3.DONE" ] || { say "chain already DONE"; exit 0; }
if [ "${CHAIN_REHEARSE:-0}" = 1 ]; then legs="RH"; else
  legs="L0 L1 L2 L2W L3 L4 L6"
  [ -z "${BOX_LANE:-}" ] || stop "run outside box-lane (every leg takes its own acquisition)"
  cd "$W" || stop "cannot cd to $W"
fi
for l in $legs; do
  if [ -f "$GATE/$l.done" ]; then say "leg $l already done: skipped"; continue; fi
  "leg_$l"
done
echo "$(utc) pid=$$ legs=$legs head=$(git -C "$W" rev-parse HEAD 2>/dev/null)" > "$GATE/chain-r3.DONE"
say "chain-r3.DONE"
