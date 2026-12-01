# INTERPRETATIONS-r4 -- the settler's readings of the frozen spec (DECLARATION-QPCS-legs-r3, as amended by r4)

> These are READINGS of the frozen text, recorded at stage 2 so that every instrument and every reviewer reads the spec the same way.
> They are NOT bar changes: no bar, STOP rule, arm definition, corpus count or instrument spec in r3/r4 is altered by this file, and
> a reading that turned out to contradict the frozen text would be a STOP, not an amendment.

1. **R-PROTO.** Serial-mode files (the exclusive tier) need `mkl.num_threads: 1` and no co-run lines; any other `run.mode` is rc 2.
2. **Witness union.** The witness union applies to the counters and SENS-Q kinds only; `results.csv` carries no `witness.*`.
3. **Case 22.** Some void error rows give rc 1; all rows void gives rc 2 (the C617 class).
4. **Case 12.** A missing `<arm>.prov` prints under token R-MODE.
5. **SENS-Q positive controls.** The six SENS-Q positive controls are checked in `sensq_compare_r3.py --witness`, per the spec; the L3 reader checks the per-corpus read sum.
6. **R-COUNT scope.** The counts for TRAIN-238, CAP-238-1, CAP-238-01, NLP-46 and `L2W:<n>` are hard-enforced.
7. **Integer columns.** In corpora counters files only `witness.*` must be integers; other mismatches surface as DIFF. For SENS-Q the integer columns are as `r3core` documents.
8. **L5 report.** The L5 report reads NLP-46 `wall_s` only; the SENS-Q CSV has no wall column.
9. **`--l2w-store`.** `l2w_cells_r3.py` gains `--l2w-store` for the budget and cell-set checks (case 28c).
10. **R-PROV stage-2 time.** The R-PROV stage-2 time is the latest commit time among the leg's INSTRUMENTS lines.
11. **Evidence line format.** `CASE ... verdict=PASS|FAIL`.
12. **G3 "writes".** G3 "writes" excludes member declarations.
13. **`certificate_gate_refusals` is RESERVED.** Nothing writes it, including the seam.
14. **DISCLOSURE (L4 exit data-half).** L4's exit data-half field is 0 on all 1116 p7 dumps, so L4 agreement on that field is vacuous. The field's correctness is covered non-vacuously by L0 (FX3, FX5 and FX6 assert an exit refusal of true). RESULTS must state this.
15. **`run_l4_mutations.py`.** It declares no rc and no bar (r3-4.10). It is not a preflight instrument for L6, and `preflight_leg.sh` no longer lists it in L6's instrument set (amended before any leg row; the script's blob, every INSTRUMENTS line for it, and its rehearsal evidence were regenerated).
16. **D-entry rule (BINARIES.txt `D:` entries).** `D:` records every -D entry of the hven build and the lane build (prefixed `hven.` / `lane.`), EXCEPT a closed list of path/identity entries: CMAKE_INSTALL_PREFIX, CMAKE_PREFIX_PATH, HVEN_I19_ARM_SHA, HVEN_I19_ARM_PREFIX. Each excluded entry must equal the arm's own recorded `prefix=` or `hven_sha` value; `build_r3.sh` (through `binaries_line_r3.py`) asserts this at build time and fails closed (non-zero exit, no BINARIES line written) on any mismatch, and refuses any -D entry outside the closed list that differs between arms. These path/identity entries do not change compiled code beyond the arm identity the lane hash already captures. Rehearsed with a planted mismatching prefix and a planted extra arm-specific -D (`runner-r3/rehearsal-build_r3.txt`); both fail.
17. **Options-digest key.** R-MODE's expected options digest is keyed by (arm, label, set_version), not (arm, label). The options dump legitimately includes set-level terms (for example `common.max_factorizations`), so the frozen (arm, label) key cannot describe valid rows (observed on the R3 health cells: the same label has different digests under the hs and sd sets). The finer key is strictly stronger: every row is still bound to exactly one expected digest, and no bar is loosened. No leg row exists, and stage-2 instruments may change until their leg's first row; `make_columns_r3.py`, `r3core.py` and the rehearsal driver were changed accordingly and re-rehearsed. `OPTIONS-DIGESTS.txt` lines are `<arm> <label> <set_version> <digest>`.
