# PREFREEZE-GATES r3: control-comparison amendment (G1.2 / G3.1 / G4.1)

Follows `PREFREEZE-GATES.md` (c33617bd1) and `PREFREEZE-GATES-r2.md` (def5008e7), which stay in force except as stated
here. **No gate constant changes.** Written after the G1 reading (adabd21e9, control literal-FAIL, VOID as written) and
the detector-counter verification (9b289de5a), and before any G3 or G4 reading.

## Control comparison excludes exactly three keys
The reproduction-control comparison of G1.2, and the same comparison in G3.1 and G4.1, treats a row's fields as in G1.2
(every key=value line except `hven_pin_sha`, compared as strings) EXCEPT these three, which are excluded:
- `side.backend_solves_detector`
- `side.backend_solve_rhs_detector`
- `side.backend_solve_refine_detector`

Every other field stays exact. A mismatch on any other key keeps the original consequence (G1/G3: VOID; G4: the cell is
excluded and listed).

## Reason
r6 and r6S are the same D binary and differ only in the env var `HVEN_PDIV_LOG`, which gates `pdiv_dep_probe`
(ws_independence.cpp, kDetector scope; called from test_candidate, walk_engine.cpp:5528). The probe is const-in,
void-out, on local objects; backend session state is overwritten by phase 33 before any read; its tally is
observation-only. The three excluded counters are the detector solve tallies it inflates. This is a construction
argument; the per-row arithmetic below corroborates it and does not replace it.

## Evidence and caveats (9b289de5a, readings/G1-verify-detector.txt)
- delta_solves == delta_rhs on 104/104 rows; exact reproduction of the delta from the probe records on 103/104 rows.
- Open caveat: r6S CRESC100__default__X1 -- the model overshoots by 8 of 28955 solves, consistent with GMRES breakdown
  exits but not provable from the log; it never undershoots.
- Caveat: the refine counter was checked for sign and support only (Pardiso iparm[6] refinement is not logged).
- All non-detector fields are string-identical on 104/104 G1 rows.

## Consequence
G1 reads PASS under r3 (its picks were informational and moved nothing: kappa_H 3.16e-4, eta 1.78e-6, delta_m
3.16e-4*otol all stand). G3/G4 controls apply this rule.
