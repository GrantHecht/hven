#!/usr/bin/env bash
# QPD I-23 (DECLARATION-QPD D-6.2; leg L-LEAN, D-7; rehearsal cases 14, 16, 27).
#   lean_check.sh --src HVEN_CHECKOUT --sha H --out RESULT.json
# At H: `lake build` rc 0; no `sorry` token in proofs/lean/QpdProofs/*.lean; `lake env lean Axioms.lean` output equals
# the committed axioms.txt, which holds 15 theorems, each [propext, Classical.choice, Quot.sound].
# rc 0 pass; rc 1 otherwise (tokens BUILD SORRY AXIOMS); rc 2 missing toolchain (TOOLCHAIN) or an input refusal
# (R-SELF: this file's blob is not its INSTRUMENTS.txt line; SHA: --sha unresolvable or not the checkout's clean HEAD;
# INPUT). It provisions nothing: the project's .lake/packages must already be present at the manifest's revisions.
# --out is an hvb-external/1 JSON (the L-LEAN precondition's source; non-vacuity count `theorems`).
set -uo pipefail
self="${BASH_SOURCE[0]}"; legs=$(cd "$(dirname "$self")" && pwd); instr="$legs/../INSTRUMENTS.txt"
src=""; sha=""; out=""
while [ "$#" -gt 0 ]; do
  case "$1" in
    --src) src="${2:-}"; shift 2 ;; --sha) sha="${2:-}"; shift 2 ;; --out) out="${2:-}"; shift 2 ;;
    *) echo "INPUT unknown argument $1"; echo "RESULT rc=2 INPUT"; exit 2 ;;
  esac
done
tokens=(); counts_theorems=0; counts_sorry=0; counts_files=0; build_rc=-1; lean_rc=-1; axioms_equal=false; head=""; tcv=""
inputs=()
emit() {  # emit RC: write --out (if given), print the trailer, exit RC
  local rc="$1" ins="" i
  for i in "${inputs[@]+"${inputs[@]}"}"; do ins+="${ins:+,}$i"; done
  if [ -n "$out" ]; then
    printf '{"format":"hvb-external/1","rc":%d,"counts":{"theorems":%d,"sorry":%d,"lean_files":%d},' \
      "$rc" "$counts_theorems" "$counts_sorry" "$counts_files" > "$out"
    printf '"values":{"instrument":"legs/lean_check.sh","instrument_blob":"%s","hven_sha":"%s","build_rc":%d,"lean_rc":%d,' \
      "$blob" "$head" "$build_rc" "$lean_rc" >> "$out"
    printf '"axioms_equal":%s,"toolchain":"%s","tokens":"%s","utc":"%s"},"inputs":[%s]}\n' \
      "$axioms_equal" "$tcv" "${tokens[*]-}" "$(date -u +%Y-%m-%dT%H:%M:%SZ)" "$ins" >> "$out"
  fi
  echo "RESULT rc=$rc ${tokens[*]-}"; exit "$rc"
}
refuse() { tokens+=("$1"); echo "$1 $2"; emit 2; }
addin() { inputs+=("{\"path\":\"$1\",\"sha256\":\"$(sha256sum "$1" | cut -d' ' -f1)\"}"); }

# --- R-SELF (D-6.1): blob and provenance stamp first
blob=$(git hash-object "$self")
echo "INSTRUMENT legs/lean_check.sh blob $blob"
echo "STAMP host=$(hostname) utc=$(date -u +%Y-%m-%dT%H:%M:%SZ) src=${src:-?} sha=${sha:-?}"
[ -n "$out" ] || { echo "INPUT --out is required"; echo "RESULT rc=2 INPUT"; exit 2; }
want=$(grep -oE '[0-9a-f]{40} legs/lean_check\.sh' "$instr" 2>/dev/null | cut -d' ' -f1)
[ "$(printf '%s\n' "$want" | grep -c .)" = 1 ] || refuse R-SELF "INSTRUMENTS.txt ($instr) has no single blob line for legs/lean_check.sh"
[ "$want" = "$blob" ] || refuse R-SELF "blob $blob != INSTRUMENTS.txt $want"

# --- inputs: the checkout, at H, clean
[ -n "$src" ] && [ -d "$src/proofs/lean" ] || refuse INPUT "--src ${src:-?} has no proofs/lean"
src=$(cd "$src" && pwd); lean="$src/proofs/lean"
want_sha=$(git -C "$src" rev-parse --verify --quiet "${sha:-NONE}^{commit}") || refuse SHA "--sha ${sha:-?} does not resolve in $src"
head=$(git -C "$src" rev-parse HEAD)
[ "$head" = "$want_sha" ] || refuse SHA "$src HEAD $head is not --sha $want_sha"
dirty=$(git -C "$src" status --porcelain -- proofs/lean)
[ -z "$dirty" ] || refuse SHA "$src proofs/lean is not clean at $head: $(echo "$dirty" | head -3 | tr '\n' ' ')"
echo "AT $head (proofs/lean clean)"

# --- toolchain (rc 2 when missing; never auto-installed)
lake="${LAKE:-$(command -v lake || true)}"; [ -n "$lake" ] || lake="${ELAN_HOME:-$HOME/.elan}/bin/lake"
elan="$(dirname "$lake")/elan"
[ -x "$lake" ] && [ -x "$elan" ] || refuse TOOLCHAIN "no lake/elan (looked for $lake, $elan)"
tc=$(tr -d '[:space:]' < "$lean/lean-toolchain")
"$elan" toolchain list 2>/dev/null | awk '{print $1}' | grep -qxF "$tc" || refuse TOOLCHAIN "toolchain $tc is not installed (elan toolchain list)"
tcv=$(cd "$lean" && "$lake" --version 2>&1 | head -1)
echo "TOOLCHAIN $tc: $tcv"
[ -d "$lean/.lake/packages/mathlib" ] || refuse INPUT "$lean/.lake/packages/mathlib is absent (provision the manifest's packages first; this instrument fetches nothing)"
for f in lean-toolchain lakefile.toml lake-manifest.json Axioms.lean axioms.txt QpdProofs.lean; do addin "$lean/$f"; done

# --- (1) lake build rc 0
( cd "$lean" && "$lake" build ) > "$out.lake-build.log" 2>&1; build_rc=$?
tail -3 "$out.lake-build.log" | sed 's/^/  lake build: /'
if [ "$build_rc" -ne 0 ]; then tokens+=(BUILD); echo "BUILD lake build rc $build_rc (log $out.lake-build.log)"; fi

# --- (2) no sorry token in proofs/lean/QpdProofs/*.lean
shopt -s nullglob; files=("$lean"/QpdProofs/*.lean); shopt -u nullglob
counts_files=${#files[@]}
[ "$counts_files" -gt 0 ] || refuse INPUT "no proofs/lean/QpdProofs/*.lean"
for f in "${files[@]}"; do addin "$f"; done
hits=$(grep -nwH 'sorry' "${files[@]}" || true)
counts_sorry=$(printf '%s' "$hits" | grep -c . || true)
if [ "$counts_sorry" -gt 0 ]; then tokens+=(SORRY); echo "SORRY $counts_sorry token(s):"; echo "$hits" | head -5 | sed 's/^/  /'; fi

# --- (3) axioms: the committed file is 15 conforming theorems, and the live output equals it byte for byte
re="^'QpdProofs\.[A-Za-z0-9_']+' depends on axioms: \[propext, Classical\.choice, Quot\.sound\]$"
nlines=$(grep -c '' "$lean/axioms.txt"); nconf=$(grep -cE "$re" "$lean/axioms.txt" || true)
ndist=$(grep -E "$re" "$lean/axioms.txt" | cut -d"'" -f2 | sort -u | grep -c . || true)
if [ "$nlines" -ne 15 ] || [ "$nconf" -ne 15 ] || [ "$ndist" -ne 15 ]; then
  tokens+=(AXIOMS); echo "AXIOMS committed axioms.txt: $nlines lines, $nconf conforming, $ndist distinct (15 each required)"
fi
if [ "$build_rc" -eq 0 ]; then
  ( cd "$lean" && "$lake" env lean Axioms.lean ) > "$out.axioms.out" 2> "$out.axioms.err"; lean_rc=$?
  if [ "$lean_rc" -ne 0 ]; then tokens+=(AXIOMS); echo "AXIOMS lake env lean Axioms.lean rc $lean_rc"; sed 's/^/  stderr: /' "$out.axioms.err" | head -5
  elif cmp -s "$out.axioms.out" "$lean/axioms.txt"; then axioms_equal=true; counts_theorems=$nconf
  else tokens+=(AXIOMS); echo "AXIOMS output differs from the committed axioms.txt:"; diff "$lean/axioms.txt" "$out.axioms.out" | head -8 | sed 's/^/  /'
  fi
else
  echo "AXIOMS not evaluated (lake build failed)"
fi
[ "$axioms_equal" = true ] && echo "AXIOMS equal: $counts_theorems theorems, each [propext, Classical.choice, Quot.sound]"
[ "${#tokens[@]}" -eq 0 ] && emit 0
emit 1
