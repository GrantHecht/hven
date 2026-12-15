# The QP walk code landing on m8 (2026-12-04)

## What landed

- `3cb95b522`: merge of `6399124ff` (the QP walk's degeneracy options and the `SqpCounters::qpd` group)
  into `m8`. The five `QpOptions::degeneracy_*` fields all default to `false`.
- `c1c28d6a5`: merge of the false-infeasibility-certificate fix (ainf-fix) into `m8`.

The one change on the default path is the zero-motion cap, `2(n + mi)` becoming
`2(n + mi + repair re-releases)` (`src/qp/walk/walk_engine.cpp`). The CHANGELOG entry states the
user-visible effects.

## On what basis

Row identity between the baseline arm (QB) and the arm with the new code and its options off (Q0),
measured after the round `2026-12-qpd-l0` from the finished store
(`docs/notes/data/2026-12-m8-qpd-l0/RESULT-QPD-L0.md` section 5, `runs/final/identity/identity-report.txt`):

- 4,284 EA cell pairs (TRAIN-238, CAP-238-1, CAP-238-01; 1,428 each) compared, 4,283 exactly equal on
  status, outcome, iterations, factorizations, `eval_*` and every counters column outside the
  residual class; 105 EAN (NLP-46) pairs compared, all 105 equal. Together 4,388 of 4,389.
- All 52,668 compared residual-class values (51,408 EA, 1,260 EAN) are bit-identical.
- The 14 `qpd.*` columns exist in Q0 only and are 0 on every reached Q0 row (4,284 EA, 105 EAN).
- Both certificate conditions passed (179 of 179 STATIONARY per arm).

This basis is row identity of the options-off arm against the baseline. It says nothing about whether
any option is good.

## The formal outcome is STOP

The round's pre-registered outcome is STOP (instrument refusal), settler ruling C813: four
`signed_rank` stability guards with `expect = "no_reject"` returned rc 3 (NONVAC, no non-zero
difference among 119, 119, 119 and 19 units), which the declaration treats as a refusal. Nothing
shipped under that declaration. This landing is outside the pre-registered decision. It rests on the
owner's approval of 2026-12-04 and on the descriptive identity above, which was not pre-registered
and does not convert the STOP into a pass.

## The one differing cell

`CAP-238-01 / cutest/DEMBO7 / hven-sqp / sqp-qn / x4`: same status, outcome, iterations, `eval_*` and
residual-class values; 16 counters differ by small amounts (for example `factorizations` 1740 / 1741),
and `harness_qpsum_zero_motion_cap_hits` is 1 in QB and 0 in Q0. That the cap change caused the
difference is an inference: no row column carries `pt_repair_rereleases`, so the new cap term was not
observed. The cell is on the round's `[exclude]` list; no condition read it.

## Tests on the combined head

Release and Debug: 4435 passed of 4435 run, 4437 registered. CI run 47448161189 green on linux,
macOS and windows.

## Open items

- The four options (and the experimental fifth) await evaluation in a standalone QP harness; none is a
  default and none has been shown better.
- 33 NLP-46 cells were walled in both arms and were not compared.
- The cap change's new term is unobserved on rows (no column carries it).
