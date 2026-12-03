# L-SEAM evidence (QPD, I-24) -- run 2026-12-03

Instrument: `legs/seam_identity.sh` blob bf7658af9c633db8c49b75ad9dd076609ecfc7e5 (commit c19c9982f, listed in
INSTRUMENTS.txt before the run). HVCHECK_ROOT = detached hven at d3d0aef75 (hvcheck.py 638c509f4, qpd-seam.toml 2e108c5ec).
Kit export kit-p3-qpd-8d91377 (KIT-TREE 1773dabce5943d62288f8206ba77ffe3775b4215) for `hvb precondition record`.
clang 22.1.8 (Fedora 22.1.8-4.fc44), cmake 4.3.0. Box work under `box-lane -- setsid -w`, not exclusive, -j4.

## What changed in the instrument (two commits, no rows existed)
1. 91eea12fe: the committed shim (68503f848) only compared two pre-built trees; I-24's build half was missing. Added:
   SHA resolution (rc 2 `SHA`), extraction of H by git archive (+ submodules from the repository's modules/ stores) into
   DIR/A/src and DIR/B/src, the fixed SEAM_REVERT on B, Release and Debug builds of target `hven` with the CMake presets plus
   `-ffile-prefix-map=<tree>/src=/hven-src -ffile-prefix-map=<build dir>=/hven-build`, then the unchanged hvcheck call.
   R-SELF added (D-6.1; D-13 case 14 marks I-24 rc 2).
2. c19c9982f: run 1 of (1) (a8f3b970c) was VACUOUS and was never recorded: it applied SEAM_REVERT with `git apply` inside
   a directory nested in this worktree, where git apply skips every path silently with rc 0, so it compared H with H
   (run1-vacuous.run.log, "RESULT rc=0 PASS"). Fixed: GNU `patch -p1` (fails loudly), plus post-conditions (tree B names no
   `QpZeroMotionCapSeam` / `HVEN_QPD_ZERO_MOTION_CAP_SIZE` under src/ include/; a --patch must change tree A).

## SEAM_REVERT (seam_revert.applied.patch, sha256 eadff2cd...)
The seam commits (5e56a449b, c1f8522f3, 3c6359e30, 3800cb528) do not reverse-apply at H after clang-format 3dea3bce5, so
the reversal is a fixed patch: certificate_seam.h and walk_trace.h return to their exact pre-seam blobs (eced658d9,
8b99e2d6b); in walk_engine.cpp the macro call becomes its production expansion `(2 * (n + mi + seen.pt_repair_rereleases))`
in place, and the two comment lines naming the macro are reworded, every line kept.

## Run at H 6399124ff: RESULT rc=0 PASS
Sources of A and B differ in 3 files (checked after the run). hvcheck: prefix-map present in every compile command; all 130
archive members of build-release/libhven.a and build-debug/libhven.a byte-identical; both walk_engine.cpp.o byte-identical;
no seam symbol (nm regex of qpd-seam.toml). counts archive_members=130 objects_compared=132.
Note: Debug is identical even in .debug_line because the reverted `(` sits at the macro name's column (docs/testing.md at
H describes a textual control that differed in four column entries; this reversal does not).
Tree-A artifacts (not committed): Release libhven.a ba9e9271..., Debug libhven.a 7f3bcfe7..., Release walk_engine.o
6ed1e407..., Debug walk_engine.o a35ac341....
Record: `PRECONDITION L-SEAM kind=object-identity rc=0 passed=1 counts=archive_members=130,executables=0,install_files=0,objects_compared=132`.

| file | sha256 |
|---|---|
| L-SEAM.hvcheck.json (= store L-SEAM.source.json) | 8d72cbe1cd8537d76c66951c318d1e2067100efb20800d2b2d5de54c45b66f0b |
| L-SEAM.record.json (copy of store L-SEAM.json) | 3c79c7e3d1b91c1e3ddf5c8030aed38b56748ff7cf8172cf14a146a3a912f201 |
| L-SEAM.run.log | 7088e57746f4ece7a3d54bf5801a010744e8633d1ff8b67633723f295ce56d79 |
| seam_revert.applied.patch | eadff2cd4e9083301add0504edbe2f21aeb83a764692fbfeca121f1b1ce67eec |
| run1-vacuous.run.log | f54d95a04c57f6a7ca5803d291ab53186ec62c9718b45ebde99073190e2ab418 |
| rehearsal-hoist.hvcheck.json | 0a2540986f3db59755fd932ed319a7fbba15335e2d0cd7d48f0d02a808a2732c |
| rehearsal-hoist.run.log | ae8768de89b7ef008bda92d9debd26ff34d47dd6c952c5023b4419c13099dc49 |
| rehearsal-argv-rself.log (cases 28b, 14, at blob bf7658af9) | c7fa075b607a6f00e08974f2951911fd7c1c13e1cb6f7f78d4c2b65c53794f99 |

## Rehearsal (D-13 cases 28, 14; case 16 = the H run). Inputs committed in legs/rehearsal/seam/ before the H run.
| case | input (base H 6399124ff) | expected | observed |
|---|---|---|---|
| 28a hoist (C654 defect form) | hoist.patch blob 8ef9a9367 (tree A only) | 1 | rc 1 OBJECT-DIFFERS: Debug walk_engine.o (object and archive member); Release identical |
| 28b unresolvable SHA | bad-sha.argv | 2 | rc 2 SHA |
| 14 R-SELF | the script with one comment line appended | 2 | rc 2 R-SELF |
