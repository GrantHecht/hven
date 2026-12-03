#!/usr/bin/env bash
# QPD I-24 (DECLARATION-QPD D-6.2; leg L-SEAM, D-7; rehearsal cases 14, 16, 28).
#   seam_identity.sh --sha H --work DIR --out RESULT.json [--patch FILE] [--jobs N]
# "Production libhven.a and walk_engine.o at H against H with the seam's src/include delta reverted, built in Release
# and in Debug with -ffile-prefix-map: byte-identical, and nm shows no seam symbol. rc 1 DIFFERS. rc 2 on an unresolvable
# SHA."  Tree A = H (plus --patch, a rehearsal input only); tree B = H plus SEAM_REVERT below. Each tree is extracted
# with git archive (submodules from the repository's modules/ object stores) into DIR/{A,B}/src and built with the
# CMake presets linux-clang-release / linux-clang-debug into DIR/{A,B}/build-{release,debug} (target hven only), adding
# -ffile-prefix-map=<tree>/src=/hven-src -ffile-prefix-map=<build dir>=/hven-build. The comparison is hvcheck
# object-identity with tables/qpd-seam.toml (HVCHECK_ROOT, pinned in INSTRUMENTS.txt): every archive member of both
# libhven.a and both walk_engine.cpp.o byte for byte, the prefix-map precondition, and the nm seam-symbol regex.
# rc: hvcheck's (0 identical; 1 OBJECT-DIFFERS / SYMBOL-PRESENT; 2 refusal; 3 vacuous); this script's own refusals are
# rc 2: R-SELF, SHA (unresolvable), REVERT (SEAM_REVERT does not apply at --sha), INPUT, BUILD.
# SEAM_REVERT, the seam's src/include delta at H reversed: the two headers return to their pre-seam blobs
# (certificate_seam.h eced658d9 = before 5e56a449b; walk_trace.h 8b99e2d6b = before 3800cb528); in walk_engine.cpp the
# macro call is replaced by its production expansion `(derived)` and the two comment lines naming the macro are
# reworded, every line kept in place (the commits themselves do not reverse-apply at H after the clang-format commit
# 3dea3bce5, so the reversal is this fixed patch).
set -uo pipefail
self="${BASH_SOURCE[0]}"; legs=$(cd "$(dirname "$self")" && pwd); instr="$legs/../INSTRUMENTS.txt"
sha=""; work=""; out=""; patch=""; jobs="${BOX_LANE_JOBS:-4}"
while [ "$#" -gt 0 ]; do
  case "$1" in
    --sha) sha="${2:-}"; shift 2 ;; --work) work="${2:-}"; shift 2 ;; --out) out="${2:-}"; shift 2 ;;
    --patch) patch="${2:-}"; shift 2 ;; --jobs) jobs="${2:-}"; shift 2 ;;
    *) echo "INPUT unknown argument $1"; echo "RESULT rc=2 INPUT"; exit 2 ;;
  esac
done
refuse() { echo "$1 $2"; echo "RESULT rc=2 $1"; exit 2; }
blob=$(git hash-object "$self")
echo "INSTRUMENT legs/seam_identity.sh blob $blob"
echo "STAMP host=$(hostname) utc=$(date -u +%Y-%m-%dT%H:%M:%SZ) cxx=$(/usr/bin/clang++ --version | head -1) cmake=$(cmake --version | head -1) sha=${sha:-?} patch=${patch:--}"
want=$(grep -oE '[0-9a-f]{40} legs/seam_identity\.sh' "$instr" 2>/dev/null | cut -d' ' -f1)
[ "$(printf '%s\n' "$want" | grep -c .)" = 1 ] || refuse R-SELF "INSTRUMENTS.txt ($instr) has no single blob line for legs/seam_identity.sh"
[ "$want" = "$blob" ] || refuse R-SELF "blob $blob != INSTRUMENTS.txt $want"
ROOT="${HVCHECK_ROOT:-}"
[ -n "$ROOT" ] && [ -f "$ROOT/tools/hvcheck/hvcheck.py" ] || refuse INPUT "HVCHECK_ROOT (${ROOT:-unset}) holds no tools/hvcheck/hvcheck.py"
[ -n "$out" ] && [ -n "$work" ] || refuse INPUT "--work and --out are required"
repo=$(git -C "$legs" rev-parse --show-toplevel); common=$(cd "$legs" && cd "$(git rev-parse --git-common-dir)" && pwd)
full=$(git -C "$repo" rev-parse --verify --quiet "${sha:-NONE}^{commit}") || refuse SHA "--sha ${sha:-?} does not resolve in $repo"
echo "SHA $full"
if [ -n "$patch" ]; then [ -f "$patch" ] || refuse INPUT "--patch $patch is not a file"; patch=$(cd "$(dirname "$patch")" && pwd)/$(basename "$patch")
  echo "PATCH (rehearsal input, tree A only) $patch sha256 $(sha256sum "$patch" | cut -d' ' -f1) blob $(git hash-object "$patch")"; fi
[ ! -e "$work" ] || [ -z "$(ls -A "$work")" ] || refuse INPUT "--work $work exists and is not empty"
mkdir -p "$work"; work=$(cd "$work" && pwd)

extract() {  # extract TREE: --sha's tree and its submodules into TREE/src
  local s="$1/src" mode type obj path
  mkdir -p "$s"; git -C "$repo" archive "$full" | tar -x -C "$s" || return 1
  while read -r mode type obj path; do
    [ "$type" = commit ] || continue
    mkdir -p "$s/$path"; git --git-dir="$common/modules/$path" archive "$obj" | tar -x -C "$s/$path" || return 1
    echo "  submodule $path $obj"
  done < <(git -C "$repo" ls-tree -r "$full")
}
seam_revert() {
cat <<'PATCH'
diff --git a/include/hven/detail/qp/walk/certificate_seam.h b/include/hven/detail/qp/walk/certificate_seam.h
index bdc681d..eced658 100644
--- a/include/hven/detail/qp/walk/certificate_seam.h
+++ b/include/hven/detail/qp/walk/certificate_seam.h
@@ -219,18 +219,6 @@ inline void qp_post_repair_perturb(const QpProblem &qp, Vec &x, const QpOptions
     ++S::fires;
 }
 
-/// QPD rider N4: THE ZERO-MOTION CAP's SIZE, overridden. Armed (`cap >= 0`), the walk's cap test
-/// reads `cap` in place of the derived 2 (n + mi + repair re-releases) on this thread; the test
-/// itself (`pt_events > cap` ends the solve kNumericalError, zero_motion_cap_hits) is the
-/// production code. It exists because, after the cap was sized correctly, the cap is reached only
-/// by rare QPs whose walks are build-sensitive, so the cap's ENDING of the solve (the Lean model's
-/// cap premise) would otherwise have no fixture that holds in every build. Unarmed (-1) it does
-/// nothing.
-struct QpZeroMotionCapSeam {
-    static inline thread_local Index cap = -1;
-    static Index size(Index derived) { return cap >= 0 ? cap : derived; }
-};
-
 } // namespace hven::detail::testing
 
 #endif // HVEN_TESTING
diff --git a/include/hven/detail/qp/walk/walk_trace.h b/include/hven/detail/qp/walk/walk_trace.h
index a95b3ba..8b99e2d 100644
--- a/include/hven/detail/qp/walk/walk_trace.h
+++ b/include/hven/detail/qp/walk/walk_trace.h
@@ -1183,14 +1183,3 @@ inline void qp_walk_note_inertia(const hven::linear::InertiaEvidence &e, Index e
 } // namespace hven::detail::testing
 
 #endif // HVEN_TESTING
-
-// QPD rider N4: the zero-motion cap's SIZE in `walk_engine.cpp`'s cap test. Production: the
-// derived size itself, `(derived)`, so the test is the production expression and the seam
-// leaves no symbol. Under HVEN_TESTING: the per-thread override (certificate_seam.h). Defined
-// outside the HVEN_TESTING block, after it, so no line above it moves (docs/testing.md).
-#ifdef HVEN_TESTING
-#define HVEN_QPD_ZERO_MOTION_CAP_SIZE(derived)                                                     \
-    ::hven::detail::testing::QpZeroMotionCapSeam::size(derived)
-#else
-#define HVEN_QPD_ZERO_MOTION_CAP_SIZE(derived) (derived)
-#endif
diff --git a/src/qp/walk/walk_engine.cpp b/src/qp/walk/walk_engine.cpp
index fe25fa4..1f6ee41 100644
--- a/src/qp/walk/walk_engine.cpp
+++ b/src/qp/walk/walk_engine.cpp
@@ -1008,11 +1008,11 @@ QpSolution QpEngine::run(const QpProblem &qp_in, const QpSolution *seed, bool wa
         // re-entries at one iterate number at most 2 (n + mi + pt_repair_rereleases), the dead-end
         // repair's re-releases being counted and budgeted; only a repeat release by a mechanism
         // with no budget (the zero-multiplier probe's drop, the dependency check's removal) reaches
-        // it. HVEN_QPD_ZERO_MOTION_CAP_SIZE is the identity in production and, under HVEN_TESTING,
-        // the cap-size seam (walk_trace.h, docs/testing.md).
+        // it. (I-24 control: the seam reverted; the cap test is the production expression, its
+        // line layout kept so that no later line moves.)
         if (eff_opts.independent_working_set &&
             seen.pt_events >
-                HVEN_QPD_ZERO_MOTION_CAP_SIZE(2 * (n + mi + seen.pt_repair_rereleases))) {
+                (2 * (n + mi + seen.pt_repair_rereleases))) {
             ++counters.zero_motion_cap_hits;
             status = QpStatus::kNumericalError;
 #ifdef HVEN_TESTING
PATCH
}
apply_in() {  # apply_in DIR < PATCH: GNU patch (never git apply: inside an enclosing repository it skips paths silently)
  local d="$1" t; t=$(mktemp); cat > "$t"
  ( cd "$d" && patch -p1 --dry-run --batch --forward -s < "$t" && patch -p1 --batch --forward -s --no-backup-if-mismatch < "$t" ); local rc=$?
  rm -f "$t"; return $rc
}
build() {  # build TREE TYPE(release|debug)
  local t="$1" ty="$2" b="$1/build-$2"
  ( cd "$t/src" && cmake --preset "linux-clang-$ty" -B "$b" \
      -DCMAKE_CXX_FLAGS="-ffile-prefix-map=$t/src=/hven-src -ffile-prefix-map=$b=/hven-build" ) > "$t/$ty.configure.log" 2>&1 \
    && cmake --build "$b" --target hven -j "$jobs" > "$t/$ty.build.log" 2>&1
}

echo "TREE A = $full${patch:+ + --patch}"; extract "$work/A" || refuse INPUT "extracting tree A failed"
if [ -n "$patch" ]; then
  pre=$(cd "$work/A/src" && find src include -type f -print0 | sort -z | xargs -0 sha256sum | sha256sum)
  apply_in "$work/A/src" < "$patch" || refuse INPUT "--patch does not apply at $full"
  post=$(cd "$work/A/src" && find src include -type f -print0 | sort -z | xargs -0 sha256sum | sha256sum)
  [ "$pre" != "$post" ] || refuse INPUT "--patch changed nothing under src/ include/ of tree A"
fi
echo "TREE B = $full + SEAM_REVERT (sha256 $(seam_revert | sha256sum | cut -d' ' -f1))"; extract "$work/B" || refuse INPUT "extracting tree B failed"
seam_revert | apply_in "$work/B/src" || refuse REVERT "SEAM_REVERT does not apply at $full"
left=$(grep -rlE 'QpZeroMotionCapSeam|HVEN_QPD_ZERO_MOTION_CAP_SIZE' "$work/B/src/src" "$work/B/src/include" || true)
[ -z "$left" ] || refuse REVERT "tree B still names the seam after SEAM_REVERT: $left"
echo "  tree B: no QpZeroMotionCapSeam / HVEN_QPD_ZERO_MOTION_CAP_SIZE under src/ include/"
seam_revert > "$work/seam_revert.patch"
for t in A B; do for ty in release debug; do
  echo "BUILD $t $ty"; build "$work/$t" "$ty" || refuse BUILD "tree $t $ty failed (logs $work/$t/$ty.{configure,build}.log)"
done; done
python3 "$ROOT/tools/hvcheck/hvcheck.py" object-identity --table "$ROOT/tools/hvcheck/tables/qpd-seam.toml" \
  --a "$work/A" --b "$work/B" --a-src "$work/A/src" --b-src "$work/B/src" --out "$out"
