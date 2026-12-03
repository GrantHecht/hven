# L-LEAN evidence (QPD, I-23) -- run 2026-12-03

Instrument: `legs/lean_check.sh` blob 653e027fb7f0c067c8baeda3429f5702fd88ff14 (stage-2 commit d27ed10f5, listed in
INSTRUMENTS.txt before the run). Kit export kit-p3-qpd-8d91377 (KIT-TREE 1773dabce5943d62288f8206ba77ffe3775b4215) for
`hvb precondition record`. Box work under `box-lane -- setsid -w`, not exclusive.

## Run at H: RESULT rc=0
Source: a detached hven worktree at H = 6399124ff35fb456c0e72d5f6e9cc7177d100bab (HEAD checked equal; proofs/lean clean).
Toolchain leanprover/lean4:v4.36.0 (Lake 5.0.0-src+611c117). Provisioning (not part of the instrument, which fetches
nothing): `.lake/packages` reflink-copied from the qpd-amend worktree, itself at H with a byte-identical
lake-manifest.json (mathlib HEAD fc4f59e577feb1a4956671bc04ac18aaaf8cd842 = the manifest's rev). The checkout had no
`.lake/build`, so both proof modules compiled fresh (lake-build.log: QpdProofs.Termination 11 s, QpdProofs.FloatAccum
12 s; warnings only: module-system hint, one unused variable, two unused-tactic lints).
- `lake build` rc 0; 0 `sorry` tokens in the 2 files of proofs/lean/QpdProofs/*.lean;
- `lake env lean Axioms.lean` output byte-equal to the committed axioms.txt: 15 distinct theorems, each
  [propext, Classical.choice, Quot.sound].

Record: `PRECONDITION L-LEAN kind=lean rc=0 passed=1 counts=lean_files=2,sorry=0,theorems=15`.

| file | sha256 |
|---|---|
| L-LEAN.source.json (= store L-LEAN.source.json) | f06266039d2976a800e520fa1e499e48aba78f487520696f4345f6e0dd839279 |
| L-LEAN.record.json (copy of store L-LEAN.json) | d5bbc3d095970a2920cb69ef331f28a48b5f4c81c4a841edb864e7825a4ba81e |
| lake-build.log | f0e36939f2349839d6b09be53b4935e27df445a8593ac3f393d7f8c2e2612967 |
| rehearse.log | c62cc382892ca5a22f422814dbab1083b9323f195cf69c72c43f1684b28226a0 |

## Rehearsal (D-13 cases 27, 14; case 16 = the H run): rehearse.log
Each fault case ran on a scratch git repository holding H's proofs/lean (git archive) plus the patch, committed, so the
instrument saw a clean checkout at the patched commit; the H tree was never modified.

| case | patch | expected | observed |
|---|---|---|---|
| 27 sorry | a theorem proved `by sorry` appended to Termination.lean | 1 | rc 1 SORRY |
| 27 axiom | an `axiom` plus a theorem using it, printed by Axioms.lean | 1 | rc 1 AXIOMS (16th line, [qpd_rehearsal_ax]) |
| 27 type error | `(1 : Nat) = 2 := rfl` appended | 1 | rc 1 BUILD |
| 27 missing toolchain | no lake/elan on PATH or ELAN_HOME | 2 | rc 2 TOOLCHAIN |
| 27 missing toolchain | lean-toolchain names an uninstalled v4.99.0 | 2 | rc 2 TOOLCHAIN |
| perturbed axioms.txt | `, Quot.sound` dropped from the last line | 1 | rc 1 AXIOMS (14 conforming; output differs) |
| perturbed axioms.txt | last line deleted | 1 | rc 1 AXIOMS (14 lines; output differs) |
| unresolvable SHA | --sha 0123...4567 | 2 | rc 2 SHA |
| 14 R-SELF | a copy of the script with one comment line appended | 2 | rc 2 R-SELF |
