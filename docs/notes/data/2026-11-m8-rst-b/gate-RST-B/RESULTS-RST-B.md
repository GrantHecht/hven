# RST-B measured round: results

Measured 2026-11-25 to 2026-12-02 on the box under `box-lane`; read offline 2026-12-02. Every number below is in a file listed beside it
(paths relative to this directory, `gate-RST-B/`). **Wall-clock is informational and appears nowhere as a bar.** Declaration:
`../DECLARATION-RST-B.md` (frozen at `0bc786791`); freezes `FREEZE.json` (T+CAP, 714 cells) and `FREEZE-NLP46.json` (NLP-46, 46 cells);
binaries `BINARIES.txt` (+ `BINARIES-n0r.txt` for N0r); harness hven-bench `rstb-harness` `8a3d2f97d8348ab7bce7e70780a54eb0e18b3042`;
store `/home/ghecht/Projects/hven-bench-rstb/.scratch/store-rstb` (a copy of the census store; the census itself was not touched). The round was
read at hven worktree head `601e2cb15` (code `34a3348df`; `git diff 34a3348df HEAD -- src include` and `git diff 077798fe6 HEAD -- src include tests` are empty).

## 0. What this is and is not

* The ensemble corpora are T (TRAIN-238), CAP (CAP-238-1, CAP-238-01) read as one ensemble of 6 x0 members, and N (NLP-46) read as its own ensemble of 3
  (member 0 + x1, x2). P = PILOT-62 and U = TU-2 48 are read only through `p_cell` over 6 x0 members.
* **Eight arms were measured and read** (C', F, F+B1, F+B1+B2, F2, F2', F2+B1+B2, F2'+B1+B2) against R = H0 (the census), plus N0r.
  The candidates of the rule are K0 = F, K1 = F+B1+B2, K2 = F2+B1+B2, K3 = F2'+B1+B2; the other arms are components, reported and never ranked.
* **Not-reached rows.** On NLP-46 10, 11 and 12 of 46 cells per member (H0 members 0-2; 10/10/12 for F2 and the three B2 arms) end `dnf_wall` at the 300 s wall; on T+CAP there are none;
  on U five YORKNET cells are wall-KILLED even when re-run alone. Section 2 says how each reader treats them.
* **Two harness fixes, the wrapper, and the supplementary readers are disclosed in section 6 and in `DEVIATIONS.md` items 10-13.** Nothing was pushed.

## 1. Step 1: certificates (V2)

* **N0r certificates** (`DEVIATIONS.md` item 11, committed `44383d41c` before the run; step script `chain/certs_n0r.sh` through the SAME wrapper `chain/cert_leg.sh`,
  `--binaries BINARIES-n0r.txt`, N0r lane sha `fcce15e1...`): **21 cells, 21 STATIONARY, 0 NOT STATIONARY, 0 APPROXIMATELY STATIONARY, 21 reproduced** (7 TRAIN-238, 8 CAP-238-1, 6 CAP-238-01).
  Rows `certs/certificates.csv` (arm `N0r`); log `logs/certs-n0r.log`, `logs/certs-n0r.out` (`certs rc=0`). A first attempt with `--name N0r` was refused by argparse (rc 2, before any cell ran) and the step
  script was corrected to the positional arm name (item 11).
* **All arms** (`certs/certificates.csv`, 1740 rows incl. the census H0 rows; `certs/certs-done.json`): each of C', F, F+B1, F+B1+B2, F2, F2', F2+B1+B2, F2'+B1+B2 has 179 certified-infeasible cells over its members
  and PILOT-62, **179 STATIONARY each, 0 NOT STATIONARY**; all 1740 rows are reproduced. V2 = 0 false certificates holds on every member read. **Gap:** the certificate leg covers TRAIN-238, CAP-238-1, CAP-238-01,
  NLP-46 and PILOT-62; TU2-48 is not a certificate corpus of the harness, so V2 was not read on U.
* **The APPROXIMATELY STATIONARY row** is the only one in the store: arm `H0@t1`, corpus `CAP-238-01`, cell `cutest/MSS1/hven-sqp/sqp-qn+caller_step_limit=0.1+ens_member=t1+trust_region_initial=1.0000000000000002`
  (v0 0.999999999999897, chi(1e-3)/v0 6.26e-9, chi(1)/v0 5.94e-6 >= 1e-6, reproduced). It IS an original census row: it is line 201 of `certs/certificates.csv.pre-r2` (the 2026-11-25 copy of the census rows, 288 lines,
  taken before any RST-B certificate step). It belongs to R's **trust-region (`t`) perturbation member 1**, which no reader here uses as a bar (the x0 ensemble reads members x1..x5; `stability` loads the `t` members for its
  report line only). `tu/stationarity.py` classifies "anything else (referred to the settler)": it is not NOT STATIONARY, so it is not a false certificate and `V2_no_false_certificates` is true everywhere; **the declaration
  does not mention the APPROXIMATE class**, so it carries no declared treatment. It is referred to the settler here.

## 2. Reader treatment of not-reached rows (the QPC-audit check)

* **Zero-filling: none found.** `ens.py read` takes cost only over cells strict-optimal in both rows (`cell_outcome`), `rstb_read cof` keeps not-reached rows out of the cost-of-failure cells and counts them apart (`not_reached=`
  per seed in every `cof-*` file), `cuts` skips a row with no column (reads None), `stability_counts` uses only always-solved cells. No pinned reader substitutes 0 for a missing factorization count.
* **Counting as a non-solve: yes, in p.** `ens.strict_fraction`, `robust_compare`, `pcell`, `stability` and the ens sum-p count a not-reached member row as "not strict-optimal" in p (a non-solve). This only matters on N and U
  (T+CAP has no not-reached row). It is not a zero-fill, but it counts the row. Declared remedy, `DEVIATIONS.md` item 12 (committed `4ee95cbb9` before use; A/A below): `readers/supp/rstb_supp.py robust --nr exclude` and `pcell --nr exclude`
  leave out every cell with a not-reached member row in the base or the arm and list them.
* **U cannot be read by the pinned reader at all.** `rstb_read.py pcell --corpus TU2-48` STOPS on a KILL row, and the alone re-run is already done and KILLs again (YORKNET cells in H0@x1/x2, C'@x1/x2, F@x1/x2, F+B1@x1/x2, F2@x2, F2'@x1/x2).
  The pinned outputs (all `STOP: ... is a KILL row`) are in `readers/pcell-TU2-*.txt`; the U figures below come from the supplementary reader (5 of 48 cells set aside per pair: YORKNET sqp-qn variants).
* **A/A check** (`readers/supp/aa/`): with the switch off, `nleg --supp off` reproduces all six pinned N-leg outputs byte for byte, and `robust --nr off` and `pcell --nr off` reproduce every pinned robust (T+CAP) and PILOT-62
  pcell file byte for byte (every arm, vs H0 and vs F); with the switch ON on the corpora with nothing to set aside (T+CAP robust, PILOT-62 pcell) the output equals the pinned one. No A/A difference was found.

## 3. The readers

All commands as in STATE (`--store store-rstb`, `--binaries BINARIES.txt`); T+CAP corpora `TRAIN-238,CAP-238-1,CAP-238-01`; ens reads with `FREEZE.json` (T+CAP) or `FREEZE-NLP46.json` (NLP-46) against `--base H0`.

| reader | outputs (`readers/`) |
|---|---|
| `ens.py read` | `ens-TC-<arm>.{txt,json}`, `ens-NLP-<arm>.{txt,json}` for the 8 arms |
| `rstb_read.py robust` | `robust-TC-*`, `robust-NLP-*`, `-vs-H0` for 8 arms, `-vs-F` for F+B1, F+B1+B2, F2, F2', F2+B1+B2, F2'+B1+B2 |
| `rstb_read.py pcell` (P) | `pcell-PILOT-*-vs-H0|F.txt` |
| `rstb_read.py pcell` (U, pinned) | `pcell-TU2-*` = STOP (KILL rows); supplementary `supp/out/pcell-TU2-*.supp.txt` |
| `rstb_read.py cof` | `cof-TC-*`, `cof-NLP-*`, `-vs-H0` and `-vs-F` |
| `rstb_read.py stability` | `stability-TC-*-vs-H0|F.txt` (T+CAP only; NLP-46's 3 members cannot be split into halves) |
| `rstb_read.py cuts` | `cuts-TC-*`, `cuts-NLP-*` for the three candidates |
| `rstb_read.py power` | `power-TC-H0`, `power-TC-F`, `power-NLP-H0`, `power-NLP-F` |
| `rstb_read.py pdiv` | `pdiv-TC-{H0,F,F_B1_B2}.txt`; NLP-46 cells (pinned reader cannot): `supp/out/pdiv-NLP-*.txt` |
| N-legs | `nlegs/nleg-N0..N5.txt` (pinned), `readers/supp/out/nleg-N*.supp.txt`, `readers/supp/out/n0r.*.txt` |
| 3e | `readers/report-3e.txt` |

### 3.1 Key numbers (arm vs R = H0; vs F in section 4)

| arm | ens T+CAP (cost+ / no fam- / no pooled- / no robust loss / sum p / tail) | ens NLP-46 (same) | P strict losses / sum p | U strict losses / sum p (5 cells set aside) | cof T+CAP / NLP-46 | stability |
|---|---|---|---|---|---|---|
| C' | F / T / T / T / T / T | F / T / T / T / T / T | 0 / 18.500 -> 18.500 | 0 / 25.333 -> 25.333 | NEUTRAL / NEUTRAL | PASS net 0 |
| F (K0) | F / T / T / T / T / T | F / T / T / T / T / T | 0 / 18.500 -> 18.500 | 0 / 25.333 -> 25.333 | NEUTRAL / NEUTRAL | PASS net 0 |
| F+B1 | F / T / T / T / T / T | F / T / T / T / T / T | 0 / 18.500 -> 18.500 | 0 / 25.333 -> 25.333 | NEUTRAL / NEUTRAL | PASS net 0 |
| F+B1+B2 (K1) | F / T / T / **F** / T / T | F / T / T / **F** / **F** / T | 0 / 18.500 -> 18.000 | **6** / 25.333 -> 18.333 | NEUTRAL / NEUTRAL | PASS net 0 |
| F2 | F / T / T / T / T / T | F / T / T / T / T / T | 1 (ACOPR57) / 18.500 -> 19.167 | 0 / 25.333 -> 26.333 | NEUTRAL / NEUTRAL | PASS net 0 |
| F2' | F / T / T / T / T / T | F / T / T / T / T / T | 0 / 18.500 -> 18.333 | 0 / 25.333 -> 25.333 | NEUTRAL / NEUTRAL | PASS net 0 |
| F2+B1+B2 (K2) | F / T / T / **F** / T / T | F / T / T / **F** / **F** / T | 1 (ACOPR57) / 18.500 -> 18.000 | **6** / 25.333 -> 20.500 | NEUTRAL / NEUTRAL | PASS net 0 |
| F2'+B1+B2 (K3) | F / T / T / **F** / T / T | F / T / T / **F** / **F** / T | 0 / 18.500 -> 18.000 (opt+acc sum p 29.333 -> 28.500: FAIL) | **6** / 25.333 -> 18.333 | NEUTRAL / NEUTRAL | PASS net 0 |

Source: the `CONDITIONS` line of `ens-*`, `robust-*`, `pcell-PILOT-*`, `supp/out/pcell-TU2-*`, the last line of `cof-*`, the last line of `stability-*`. `cost+` is False for every arm (no arm shows a pooled cost "+", which the
declaration does not require). F (K0) gives R's figure in every robust/sum p/cof/stability reading here on T+CAP, N and P (`POOLED LA T = [0,...]`, stability lost = gained = 0); the F-vs-C'
and R-vs-C' differences are in section 5.

**Robust losses against R** (`robust-*-vs-H0`, `pcell-*`, `supp/out/pcell-TU2-*`):
K1 (F+B1+B2): T+CAP `CAP-238-1/sd/CRESC100/default` p 5/6 -> 1/2 (ROBUST; TRAIN CRESC100 default 5/6 -> 2/3 not robust); NLP-46 `NET3/default` p 1 -> 1/3 (ROBUST; also BRITGAS default 2/3 -> 1/3, SAWPATH sqp-qn 2/3 -> 0; ens `sigma_p` False, 22.000 -> 20.333);
U: six `NET3 default...` cells (strict and opt+acc); P none. K2 (F2+B1+B2): the same T+CAP, NLP-46 and U losses plus P `ACOPR57 sqp-qn+adaptive_dual_regularization_max=1e-10`; robust gain `CAP-238-01/sd/DEMBO7/sqp-qn` 1/2 -> 5/6.
K3 (F2'+B1+B2): as K1. F2 alone: one robust gain (`CAP-238-01/sd/DEMBO7/sqp-qn`), one P strict loss (ACOPR57).
**N with not-reached cells set aside** (`supp/out/robust-NLP-*.supp.txt`, 33 of 46 cells kept): the same NET3 loss and `sigma_p` False for K1-K3; 0 losses for every other arm. The pinned and the supplementary N readings agree on every arm.

**B2 vacuity** (`cuts-*`): T+CAP rows with `restoration_budget_cuts >= 1`: 3 rows, 1 distinct name (`sd/CRESC100`) for each of K1-K3; NLP-46: 7 rows / 4 names (`BRITGAS NET3 SAWPATH YORKNET`) for K1 and K3, 5 rows / 4 names for K2.
The pinned `cuts` reader reads each corpus separately; the union over T+CAP and N is 5 distinct names (>= 3), so B2 is not vacuous by the rule's count (no U count: TU2 rows were not passed to `cuts`).
**Benefit-side power** (`power-*`): R's failing-in->=5/6 cells with `restoration_entries >= 2`: T+CAP any member 9 names (`ALLINITC BT12 BT8 CRESC100 CRESC50 HS99EXP MESH MSS1 SPANHYD`), NLP-46 5 names (`MSS2 NET3 STEENBRC STEENBRG YORKNET`): 14. The pinned `benefit_gate` counts a
not-reached member row as failing; NLP-46's event names are rows that ran. **Harm-side exposure** (F's rows, `restoration_unproductive_entries >= 2` on strict-in-every-member cells): 0 names on T+CAP, 0 on NLP-46 (`power-*-F.txt`).

## 4. The decision rule (section 3c), applied step by step

**Part (ii) bars per candidate (each read against R and against F; `robust|pcell|cof --base F` files are `*-vs-F.*`).** The verdicts and counts against F coincide with those against R for K1-K3 (F's rows give the same reader figures as R's), so the two readings agree on every bar.

| bar | K1 F+B1+B2 | K2 F2+B1+B2 | K3 F2'+B1+B2 |
|---|---|---|---|
| sum p per family >= base - 0.5 (T+CAP, N) | T+CAP ok; **N FAIL** (nlp-q 6.000 -> 5.333, nlp-x 16.000 -> 15.000) | T+CAP ok; **N FAIL** | T+CAP ok; **N FAIL** |
| tail guard | pass | pass | pass |
| no pooled "-" and no family "-" (T+CAP, N) | pass | pass | pass |
| no robust loss on T+CAP, N, P, U (strict and opt+acc) | **FAIL** T+CAP 1 name, N 1 name, U 6 cells | **FAIL** T+CAP, N, P (ACOPR57), U | **FAIL** T+CAP, N, U |
| cost of failure POSITIVE on T+CAP and not NEGATIVE on N | **FAIL: NEUTRAL** / NEUTRAL (both with and without the largest name SPANHYD) | **FAIL: NEUTRAL** | **FAIL: NEUTRAL** |
| benefit-side power gate for B1 | met (14 names) | met | met |
| part (i) bars incl. stability guard | stability PASS; V2 ok; N-legs see below | same | same |

**Step 1 (eligibility).** A part-(ii) candidate is ELIGIBLE iff it passes both sets of bars. K1, K2 and K3 each fail the no-robust-loss bar on T+CAP (read against R and against F), on N and on U, the N sum-p bar and the cost-of-failure bar. **No candidate is eligible.**
The pre-registered result sentence ("no robust loss observed; exposure N names") applies to no candidate, since none passes the robust-loss bars.
**Step 2 (rank the eligible):** not applicable.
**Step 3 ("none eligible: part (i) ships alone iff K0 passes part (i)'s bars").** K0 = F, bar by bar:

| part (i) bar | evidence | reading |
|---|---|---|
| leg C | `legC/legC.out`, `legC/ctest-rel.out`, `legC/ctest-dbg.out` (at `077798fe6`; src/include/tests unchanged to head) | Release 4279/4279, Debug 4279/4279: **met** |
| leg M | `mutations/mut.out` (committed `9bd763141`) | `VERDICT MUTATIONS_AS_DECLARED`: **met** |
| N0 (R vs C', all x0 members, every corpus) | pinned `nlegs/nleg-N0.txt`: **FAIL**, 111 differences; supplementary `readers/supp/out/nleg-N0.supp.txt`: 0 unexplained, 175 listed relabels (26 evidenced by the C' counter, 149 `status numerical_error -> stalled` only, counter reads 0), 5044 cells compared, 38 not-reached set aside | **not met as the pinned reader reads it; met on the supplementary reading only if status-only relabels are accepted (the settler's reading)** |
| N1 (F vs C') | pinned `nlegs/nleg-N1.txt`: **FAIL** (15 `trust_region_floor_exits 1 != 0` rows, 15 member-sets not evaluable); supplementary: 0 unexplained, 17 listed F3-counter relabels, 3455 cells compared, **INCOMPLETE**: TU2-48 no cell evaluable (121 cells lack `nonfinite_step_rollbacks`), PILOT-62 6 member-sets lack the selection columns (declared), 38 not-reached set aside | **not met pinned; incomplete supplementary (T+CAP and N evaluable cells: 0 unexplained)** |
| N0r (F+B1+B2 pre-rider vs after, member 0) | `readers/supp/out/n0r.pinned-compare.txt`: 49 differences (48 are the three counter columns the pre-rider binary does not emit, on TU2-48); `n0r.nr-aware.txt` (counter columns set aside, 10 not-reached NLP-46 cells set aside): **1 difference**: PILOT-62 `YORKNET default+qp.working_set_algebra=kRefactorize`, member 0, F+B1+B2 `stalled` / 39229 factorizations vs N0r `numerical_error` / 50072 | **not met: the bar is "0 differences expected; any difference listed"; one difference is listed** (PILOT rows carry no counters, so whether it is the rider's intended effect cannot be read from the rows) |
| no robust loss for K0 on T+CAP, N, P, U | section 3.1 (F: 0 / 0 / 0 / 0; U via the supplementary reader) | **met** |
| V2 | section 1 (F: 179 STATIONARY, 0 false) | **met** |
| one-sided STABLE-SOLVED guard | `stability-TC-F-vs-H0.txt`: PASS, net +0, floor 2 | **met** |

**Step 3 verdict, applied mechanically: K0 does not pass part (i) (N0 and N1 FAIL as read by the pinned readers; N0r shows a difference), so step 3 does not ship part (i) alone. Step 4 applies: NOTHING SHIPS; the branch is held.**
This is the pre-registered rule applied to the committed reader outputs. Two facts bear on it and are the settler's to weigh, not mine to promote: (a) every N0/N1 "unexplained" difference of the pinned readers is a reader limitation I found
(collapsed pilot-format keys, a P-line counter name that C' does not carry, a counter-only F3 relabel, not-reached rows); the supplementary readers (declared before use, A/A checked) show 0 unexplained differences on every evaluable cell of N0-N5
apart from N0r's one PILOT cell; (b) if the settler accepts the status-only relabels, the F3 counter relabel and the N0r cell as listed rather than failing, K0 meets every part (i) bar (N1 remains incomplete on TU2-48/PILOT-62 by declaration) and step 3 would
ship K0 with B1 and B2 off. **The rule gives no promotion either way: no part-(ii) candidate (B1, B2, F2, F2') is eligible.**

### 4.1 N-legs (N2-N5, B1/B2 candidates; informational once nothing is eligible)

Supplementary (pinned = `nlegs/`, FAIL on the pilot-format label column and the 10/8 key collapse; the A/A reproduces them): N2 F+B1 vs F: 0 unexplained over 4633 cells; N3: 0 over 4507; N4: 0 over 4517; N5: 0 over 4499; each with 6 PILOT-62 member-sets NOT-EVALUABLE
(no selection column), 33-38 not-reached cells set aside. Mover lists (the complement, cell by cell, reported not failing): N2 39, N3 136, N4 158, N5 174 cells (`MOVER` lines).

## 5. N0 relabels and the F3 counter (what the pinned reader called "differences")

* N0: every H0 -> C' difference on T+CAP, NLP-46, TU2-48 and PILOT-62 is one column, `status numerical_error -> stalled`, plus on TU2-48 the C' counters absent from H0's rows; 175 cells; no other column moves.
  The C' relabel code (`46761076f`) fires at "below the entry cap and no step accepted since the resume"; the ledger counter used as evidence by the pinned reader (`restoration_no_progress_requests`, a P-line name) does not exist on C' rows, and the C' counter
  `restoration_no_progress_refusals` reads 0 on 149 of the 175 relabelled cells. The claim "no other C' path changes a status" is code-level, not row-level.
* N1: F vs C' differs only in `side.trust_region_floor_exits` 1 -> 0 (17 cells), the F3 relabel moving the counter; no other column.

## 6. Section 3e reports and the BRITGAS prediction scoring (`readers/report-3e.txt`; scoring text literal; NR = not reached, never a number)

| prediction | arm | scored on | result |
|---|---|---|---|
| PILOT 030 refused by B1, `stalled`, fewer factorizations than R | F+B1 | status + factorizations, member 0 | **HIT** (stalled / 869 vs R numerical_error / 3299) |
| PILOT 022 refused by B1 near major 18 | F+B1 | same | **HIT** (stalled / 102404 vs R 178441) |
| PILOT 025 and TU-2 A0 BRITGAS default: B1 inert | F+B1 | rows equal F's, member 0 | **HIT** both (numerical_error / 75120 = F; TU-2 row equal to F's on every column) |
| B2 cuts the first entry in every member (`cuts=1`, stalled, majors <= 2, 25000-30000 factorizations), TU-2 A0 BRITGAS default | K1, K2, K3 | literal | **MISS** for each: member 0 matches (stalled / 27096, cuts 1, majors 1); members 1-5 are solved (optimal or acceptable), cuts 0. (The stop reason `restoration_work_limit` is not a row column; scored on the observable parts.) |
| same, NLP-46 BRITGAS default | K1, K2, K3 | literal over reached members | **MISS** for each: member 0 matches, member 1 optimal / 67545 with cuts 0, member 2 NOT REACHED (not scored). The declared consequence ("a hit is a loss of about 2/3 in sum p") did not occur: the NLP-46 loss is on NET3 (and BRITGAS 2/3 -> 1/3 is a non-robust sum-p movement) |
| PILOT 025 long unsolved run | F2 | not solved and more factorizations than R | **MISS** (F2 m0 optimal / 202769; R m0 numerical_error / 75120) |
| NLP-46 BRITGAS default: the crawl ends earlier in the members R loses by a crawl | F+B1+B2 | members R lost | **NOT SCOREABLE**: R loses no reached member (m0, m1 optimal; m2 not reached) |
| TRAIN MSS1 default: B1 refuses at the third request, still failing, fewer factorizations | F+B1 | entries <= 2, not solved, below R's m0 | **HIT** (stalled / 8550, entries 2; R entries per member 9, 5, 8, 6, 10, 10; R m0 10711) |
| DEMBO7 (TRAIN default and sqp-qn; CAP-238-01 both) and CRESC50 sqp-qn: gains kept | F+B1+B2 | every member R solves strictly stays optimal | **HIT** on DEMBO7 x4 and CAP-238-01 CRESC50 sqp-qn; TRAIN CRESC50 sqp-qn **NOT SCOREABLE** (R solves no member) |

Totals over the 19 scored lines in `report-3e.txt`: 10 HIT (PILOT 030, PILOT 022, PILOT 025 inert, TU-2 BRITGAS inert, TRAIN MSS1, DEMBO7 x4, CAP-238-01 CRESC50 sqp-qn), 7 MISS (the B2 first-entry prediction x 3 arms x 2 cells, F2 on PILOT 025), 2 NOT SCOREABLE. The B2 first-entry prediction, **blind for K1 and K2 and for every NLP-46 cell, is missed everywhere it was blind**; it was "seen, not blind" only for K3 on TU-2 member 0, where member 0 holds and the other five members are solved.
The 33-cell table (status and factorizations per member for R and all eight arms), the NLP-46 restoration counters, the h at every B1 refusal (`restoration_refusal_feasibility`, with the 1e-6 flag) and the NLP-46 cells of the 26-cell endpoint
(`readers/supp/out/pdiv-NLP-*.txt`; the 21 T+CAP cells `readers/pdiv-TC-*.txt`) are in the files named. **Not run:** the informational owner replay (issue-#19 variants), the diagnosis's row-level first-divergence count (registered for the walk round), legs S (install smoke) and CI.

## 7. Disclosures, deviations and deferred items

1. **Harness fixes** (`DEVIATIONS.md` item 10 and its addendum): `i19_run.member_stores` read point-dump files as arms (certificate leg crashed before any row); point filenames over 255 bytes crashed it again after 800 cells (rows were only written at the end). Harness `6ff0dd4` -> `ec32111` -> `8a3d2f97`; no row-producing path changed; the certificate step re-read every certified cell and all 1740 rows are stored.
2. **Certificate-leg wrapper:** `chain/cert_leg.sh` (ported from QPC r4: one `box-lane` around the whole step, pass-through shim, rc mapping with `CERT-NOT-READ harness-crash` never read as "false certificate"); rehearsal evidence `rehearsal-certs/`, `rehearsal-certs-r2/`.
3. **Supplementary readers** (`DEVIATIONS.md` items 12-13; `readers/supp/rstb_supp.py`, `readers/supp/report_3e.py`, committed before any supplementary figure was computed; items S1-S7, pdiv-nlp): the first full supplementary N-leg run (collapsing loader) was superseded and is not stored; S2/S7 were amended after seeing the first full run, and that is stated in item 12.
4. **The pinned N-leg reader compared 8 of 48 TU2-48 cells and 10 of 62 PILOT-62 cells** (key collapse); every pinned `nlegs/` figure on those corpora understates coverage. `scripts/compare_replay.py` (walk/ssn/ipm replay corpora) named in the declaration's N0 row was **not run** (those corpora are not in this round's store).
5. **NLP-46 not-reached cells** (10-12 per member, `dnf_wall` at the 300 s wall) are wall-dependent: the B2 arms reach one cell (member 1) that H0 does not. They are set aside by the supplementary readers; the pinned ens/robust readers count them as non-solves, equally in base and arm unless a member differs.
6. **Rows deferred:** the ensemble-corpus rows (3274 csv/json files, about 81 MB, 15 MB compressed) stay in the store; `logs/ens-rows-manifest.sha256` lists their sha256. The pilot-format rows (PILOT-62, TU2-48, including `alone/` and `rows.corun.csv`) and `tu2_cells.tsv` are copied to `rows-pilot-format/`.
7. **Not run in this round:** leg S, leg CI, the informational owner replay, TU2-48 certificates, `compare_replay.py` N0.
8. **No push** was made; the tree contains only explicit-pathspec commits; no solver ran except the 21 N0r certificate cells.
