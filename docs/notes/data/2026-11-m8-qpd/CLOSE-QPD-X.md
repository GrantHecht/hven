# CLOSE-QPD-X: round 2026-12-qpd-x is TERMINATED at G6

Settler ruling C800 (2026-12-04). The draft successor ADD2 is withdrawn and was never committed. This note is the round's
last act. It edits no frozen file: DECLARATION-QPD, -EXEC, -EXEC-KITPIN, -EXEC-ADD1, round.toml and the pinned instruments
are all unchanged.

## Outcome

**DECLARATION-QPD, as amended for round 2026-12-qpd-x, is TERMINATED at G6. NOTHING ships under it.**

- **G6 read EXPLORATORY** (gate-QPD/G6.md at 67b462a3a, lines 3 and 156-161). The least favourable improvement power is
  at most 0.020 at every K in 11..41.
- **K is unbound.** The G6 precondition is recorded rc 1, passed=0. `hvb bind K` refuses with rc 2 BIND-SOURCE
  (G6.md:166-174).
- **No terminal row of D-9.3 is reachable as frozen.** Under EXPL the only reachable rows are T1, T2 and T3
  (DECLARATION-QPD.md:982 and the table that follows). Four obstacles stand in the way:
  1. **V-QP needs leg Q.** The N composite (round.toml:1435) contains `VQP-Q0`, which reads leg Q (round.toml:1203-1206;
     DECLARATION-QPD.md:903, :946). Leg Q's artifact declares all seven arms (round.toml:401-405). Its producer
     `legs/vqp_qpd.py` (I-14) was never built.
  2. **E-A cannot run for QB and Q0 alone.** EA, EAN, EAT and PILOT plan seven arms (round.toml:248-273), and CERT plans
     six (round.toml:277-283). `hvb run` has no arm filter: its options are `--leg`, `--slice-minutes`, `--tier`,
     `--new-attempt`, `--kill-orphans`, `--diagnostic`, `--cache`/`--no-cache` and `--corpora-dir` (kit cli.py:609-618).
  3. **N-CAP (c) needs leg N0-QP.** `NCAPc`, a PRE member (round.toml:1393), reads N0-QP, which pairs Q0 with QP
     (round.toml:1326-1329). Its STOP is D-12 rule 2 (DECLARATION-QPD.md:1302). EXEC M-14 moved (c) out of `n_cap.py`
     (DECLARATION-QPD-EXEC.md:697).
  4. **`hvb decide` refuses partial inputs.** It refuses any decision input whose verdict file is missing:
     `DECIDE-INPUT ... no verdict file given (the decision reads it)` (kit decide/engine.py:308). Every G, J and Gm input
     would be missing.

**The four QP options** (repair_key, drop_band, ratio_band, exchange_band) were **not tested as defaults in this round:
improvement undetectable on this suite at K ≤ 41 (G6).** They remain default-off. Their evaluation moves to the standalone
QP harness.

The options-off code (Q0 = H with every QPD default false) gets its own small, pre-registered check:
`docs/notes/data/2026-12-m8-qpd-l0/` (QPD-L0). QPD-L0 reads nothing from this round's store.

## Evidence that exists (all of it)

Store `$HVB_DATA/stores/2026-12-qpd-x` holds:

- **Kit legs H5 and G6.** No other leg directory exists.
  - H5: legs/h5/, hvb verify rc 0, 5 rows.
  - G6: gate-QPD/G6.md, 29,274 rows, verify rc 0.
- **Eight precondition records**, all on config b95e1df7:
  - L-F1, L-F3, L-MUT, L-LEAN, L-SEAM, G1-B and LANE-NLP5: each rc 0, passed=True;
  - G6: rc 1, passed=False.

The I-25 sub-runs under `$HVB_DATA/rows/2026-12-qpd-x/` are H5R, LANE-NLP5 and G6 (nlp5 and the I-21 nlp5-rerun). The
runner check RUNNER-NLP5 (ADD1 A-9) is recorded at legs/runner/RUNNER-NLP5.SOURCE.json.

Outside this round's store:

- the P18C observation round, 2026-12-qpd-p18c (legs/p18c/);
- the informational pilot, 2026-12-qpd-pilot (pilot/);
- the G1-B measurement, taken in the read-only store 2026-12-qpd and re-recorded here (EXEC M-8).

**Nothing else ran.** There is no ER, ERN, ERT, ERP, CERT-QB, EA, EAN, EAT, PILOT, CERT, N-CAP, N0/N1, N-R, Q, NUL,
STAB, COMP, EP or LAND row, and no diagnostic build was made.

## G6 walls budget: after-the-fact confirmation

The pinned budget reader refused with PLAN-UNBOUND (G6.md:117-121). A **scratch wrapper**, not a declared instrument,
imported the unedited `legs/journal_read.py` and dropped the K-ranged comparisons in memory. Its output, verbatim
(`legs/g6/journal-budget-G6.scratch-wrapper.log`, which holds the code):

```
ROWS-RERUNS G6 21 from /home/ghecht/hvb-data/rows/2026-12-qpd-x/G6/nlp5-rerun/MAPPING.txt
BUDGET G6 reruns=21 cap=60 ok
RESULT journal_read budget rc=0
```

This agrees with the count in G6.md:122-129: 21 I-21 re-runs plus 0 kit exclusive attempts, against a cap of 60. No
D-8 STOP arose.

## Open item for a later declaration

**452 G6 journal attempts have verdict `reference`.** They are all final, pool-phase and status `optimal`, on two problems
only: hs025 (246) and hs033 (206).

- **Cause.** `hven_bench_cell` exits with code 3 when a converged objective misses the set's stored reference objective by
  more than 1e-6. For example: "converged to 32.834999999663594, reference 0". The kit maps exit 3 to `reference`
  (kit run/cell.py:214-215).
- **How the kit treats them.** Exactly like `ok` (store/journal.py:147-154). The only record of them is the manifest's
  `reference_failures` and tiers.csv `reference_ok`.
- **Who reads them.** No kit reader or round-local instrument reads either field. So these rows count as solved in every
  population.

Whether a reference miss should count as solved is for a later declaration to decide. It does not touch the G6 reading.
