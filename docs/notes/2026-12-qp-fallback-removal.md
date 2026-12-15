# Removing the exact-step path's one-step fallback walk (2026-12)

Branch `qp-fallback-removal` from m8 4e4100ac7. Scratch, scripts and logs:
`$HVB_DATA/tmp/flip-reassess/` (the re-assessment) and `$HVB_DATA/tmp/flip-reassess/fr/` (this
change: builds, ctest logs, the harness runs `fr/runs/fr-{Ad,Aq,B}`, the fixture identity check
`fr/fixres.sh`). Counters and statuses only; harness passes are co-runs per CLAUDE.md section 7
(one process per physical core of one box lane, `MKL_NUM_THREADS=1`); no wall-clock is quoted.

## 1. What was removed, and why

Under the EXPERIMENTAL `QpOptions::converged_refinement` (default off), `QpEngine::solve` ran
`run_with_fallback`: a failed exact-step walk (kNumericalError, kInexact, or kIterationLimit off its
rows or by the stagnation reading) was redone once, from the same seed, by a second complete walk
with the option off, and that walk's kOptimal / kInfeasible was adopted. The external flip review
(`$HVB_DATA/tmp/flip-review/codex-review-output.md`) found four contract defects in it, all still
open at 4e4100ac7 and reproduced there by a scratch test over the 89 checked-in fixtures
(`$HVB_DATA/tmp/flip-reassess/scan2.log`):

- **B3** -- the second walk ran under a fresh minor cap: `max_iterations = 5` returned 10 minors on
  13 of 22 triggering fixtures; MM QCAPRI's on-arm solve took 5439 minors against a derived cap of
  at most 4175.
- **B5** -- the ledger record and the QP dump were the first walk's: on all 5 adoptions both read
  kNumericalError while the public answer was kOptimal or kInfeasible.
- **S6** -- about 90 `QpCounters` fields of the walk not kept were dropped from the public counters.
- **S8** -- it re-walked a stagnation stop the SQP deliberately does not retry.

What it bought, measured on the QP oracle harness on-arm at the cycle-proofing head (d4g,
889d00869; `git diff 889d00869 4e4100ac7 -- src include` is empty): it triggered on 221 / 212 / 36
QPs (A default / A sqp-qn / MM) and was adopted on 16 / 5 / 2 -- **every adopted QP is one the
default walk (base arm) already solves correctly**, and every triggered-but-not-adopted QP fails on
both arms. The triggered QPs carried 37 % / 38 % / 63 % of the on-arm minors. Removing it leaves the
on-arm answer of every other QP unchanged (a non-adopted fallback returned the first walk's answer),
so the on-arm class counts after removal were predictable exactly: correct optima 2189 / 2594 / 72
(base 2081 / 2525 / 66), correct infeasibility verdicts 546 / 741 (base 501 / 724), no false answer.

Why not the parked feasibility phase (`docs/notes/2026-12-qp-phase1.md` on branch `qp-phase1`) as
the replacement: its dominant measured loss was phase 1 consuming the shared minor cap on
BRITGAS-type QPs the exact walk certifies infeasible early through the dead-end row certificate.
Since then the walk gained the enforced certificate, cycle stops and the exact Farkas rule, which
make the exact walk's own early verdicts worth more and an up-front phase costlier, while the
fallback's measured value was confined to QPs the default walk already solves.

## 2. The change

- `QpEngine::run_with_fallback` and the engine's `fallback_walk_` flag are gone: every public solve
  is one `run()`, under one minor cap, with one ledger record and one dump. The row-accuracy cap and
  the dead-end row certificate are armed by `converged_refinement` alone (they were also armed on
  the fallback walk's engine).
- **Public API:** `QpCounters::one_step_fallbacks` and `QpCounters::one_step_fallback_verdicts` are
  removed (no `SqpCounters` field folded them; no trace key carried them). The oracle and trace
  replay tools no longer print them.
- **The strict row certificate's gray exit (review S7 leftover).** Under
  `strict_row_certificate`, a row contract still past 1x once the gray returns are spent used to
  return kNumericalError before the terminal certificate was read. It now falls through: the
  certificate is read, the reading records `row_gray` as failed, and the answer leaves kInexact
  with reason `row_gray` (or the reading's own first reason, which then decides the action as
  before), so the SQP's one inexact-acceptance rule decides, as for every other gray reason.
  `optimal_row_gray_exits` keeps counting these exits (kInexact under the option, certified
  kOptimal without it when the certificate holds).
- Inert with both options off (their defaults): the default walk never reached either code path.

## 3. Evidence (all verified by running; `fr/chain.log`, `fr/chain2.log`)

- **ctest**, all targets: Release 4699 / 4699, Debug 4699 / 4699 (`fr/logs/ct-{Release,Debug}.log`).
  Tests: the fallback's own pins are deleted (`QpCycleProof.TheOneStepFallbackSumsEveryQpdCounter`,
  `QpWalkDegen.TheOneStepFallbackSumsEveryTerminalCertificateCounter`) or converted to the one walk's
  answer (CRESC100 m12 SOC: never kOptimal, kNumericalError on the reference route; BRITGAS m4: the
  ascent refusal ends kNumericalError). LEWISPOL's strict-only pin moves kNumericalError -> kInexact
  with `row_gray` failed (the S7 change, declared). New: `ACappedSolveWithTheOptionsOnHonoursMax
  Iterations` and `TheLedgerRecordAndTheQpDumpAreThePublicAnswer` on CRESC100 m12 SOC, ACOPR57 qp4
  and SPANHYD m43 -- both properties failed on these fixtures at 4e4100ac7 (the scratch scan above).
- **Default-path identity.** (a) The oracle replay's base arm (options off) on the 88 checked-in
  fixture dumps: the new binary's result files (status, x, multipliers, every counter) are byte-
  identical to the d4g binary's (4e4100ac7 source), the two removed counter lines aside: 0 of 88
  differ (`fr/fixres.sh`). The QP dump writer is unchanged, and a dump is a function of exactly
  those fields. (b) The harness base arm on all three corpora equals d4g's class for class, status
  for status, minors for minors and factorizations for factorizations on every QP (2965 / 3560 /
  113 QPs; `fr/cmp.py`).
- **Option-on arm** (harness, three corpora) against the prediction of section 1:

| corpus | correct optima | correct infeasible | false answers | QPs whose class changed vs d4g on |
|---|---|---|---|---|
| A default | 2189 (predicted 2189) | 546 (546) | 0 | 16, all fallback-adopted at d4g |
| A sqp-qn | 2594 (2594) | 741 (741) | 0 | 5, all fallback-adopted at d4g |
| MM | 72 (72) | -- | 0 | 2 fallback-adopted (QSHELL, QSTAIR) |

  Every QP whose minors or factorizations moved is one the fallback triggered on at d4g, with one
  exception: MM QSCTAP3, which sat at the harness's 600 s per-QP wall cap at d4g (no counters
  recorded; a wall-clock-dependent status) and now ends kNumericalError after 3458 minors -- the
  first walk alone fits inside the cap. Status-only moves inside the honest-failure class: 3 (A
  default) and 8 (A sqp-qn) QPs move kNumericalError -> kInexact (the strict gray exit, S7).
- **Cost, on arm, new vs d4g** (sums over all QPs of the corpus): minors 150019 -> 120600 (-19.6 %),
  98956 -> 83312 (-15.8 %), 112854 -> 81703 (-27.6 %; QSCTAP3's 3458 now counted);
  factorizations 170955 -> 138996 (-18.7 %), 83653 -> 69408 (-17.0 %), 97921 -> 70253 (-28.3 %).
  (The re-assessment's 37 / 38 / 63 % was the triggered QPs' whole share, first walk included; the
  saving is the second walks alone.)

## 4. Not done here

The options-on NLP TRAIN arm (the next round, before any default flip); HOLDOUT; a Mac build (the
new tests assert contracts only, no backend-dependent pins; the converted pins sit behind
`HVEN_TEST_ROUTE_REFERENCE` as before).
