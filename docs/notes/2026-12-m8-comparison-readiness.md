# M8 comparison readiness: inventory, protocol draft, gaps, decisions

**Amended 2026-12-12: owner rule on closed-source results.** Closed-source lanes (SNOPT) are still run, but their rows, tables, timings and any value derived from them stay in the private bench repository; the published comparison covers the open-source solvers we run and results third parties have published, cited as theirs.

Date: 2026-12-11. Status: RULED (owner decisions of 2026-12-11, recorded below and against each
decision in §4); the governing rule is now `cp1-v3`, `docs/notes/2026-11-m8-cp1-accuracy-rule.md`.
The body below is kept as the record of the analysis; recommendations the owner overrode are marked
**SUPERSEDED** where they stand, not deleted. Originally: DRAFT for owner ruling. Read-only analysis: nothing was built, run,
or decoded for this note, and no box lane was used. Base: hven `origin/m8` = `4e4100ac7`;
hven-bench `origin/main` = `c7f8334` plus the unmerged branch `origin/cp3` (`ec61f70`).

Scope: what remains between today and milestone M8's main deliverable, the published comparison
of hven against IPOPT, SNOPT and Knitro, and its companion read of the held-out problems. The
brief calls them CP-3 (the comparison artifact) and CP-2 (the one-time holdout read).

Rules followed while writing this note: no HOLDOUT result was opened. The HOLDOUT problem
*names* appear below only where hven-bench `docs/sets.md` already lists them. No SNOPT source was
read; SNOPT facts come from the SIAM Review paper and hven-bench `docs/lanes.md`.

**Owner decisions of 2026-12-11** (they override this note's recommendations where different):

- D1 yes: `cutest-small-dense v1` (97 TRAIN / 42 HOLDOUT) is in the comparison and the HOLDOUT read.
- D3: no Knitro licence; Knitro is a named gap in the same-machine comparison. **Approved in addition:**
  an indirect comparison against Mittelmann's AMPL-NLP table as a separate, clearly labelled table
  (hven's two engines plus local IPOPT and SNOPT on his exact 47 instances on our machine, IPOPT and
  SNOPT as anchors; amended 2026-12-12: the published table carries IPOPT as the only local anchor and
  our SNOPT rows stay private, while his published SNOPT column is cited as his), never merged into same-machine standings, with caveats stated. Its `.nl` files are
  generated from his AMPL sources with AMPL Community Edition when the owner renews the licence.
  Approximating his instances from CUTEst names stays rejected. (`cp1-v3` §11.)
- D9: the "within 2x of IPOPT" band is an internal goal only; the publication shows relative
  performance, with no framing around a band or a lane "carrying" it. (`cp1-v3` §8.1.)
- D11: option (a), the reading relabelled "the M8 solver changes generalize" (older-pin arm against
  the frozen pin), conditions unchanged.
- D12: in M8 before the freeze: the QP default flip; the working-set independence test (dense and
  sparse). Moved to M9: the QP feasibility phase; the SQP QP-linear-algebra cost work. (`cp1-v3` §12.)
- D14: no HSL licence; IPOPT stays on MKL Pardiso; no MA57 arm (a disclosed limitation).
- D15: fully serialized timing for M8. D16: isolated run time is the cross-algorithm and
  cross-solver metric; iteration and factorization counters compare two configurations of the same
  engine; no timing where run time is not needed for a comparison's goal.
- D2, D4-D8, D10, D13: this note's recommendations stand.

**Milestone split (owner decision, 2026-12-11, after the rulings above; supersedes the M8 placement
of the comparison throughout this note).** M8 closes first and tags `v0.2.0` (landed solver work,
fallback-walk removal, final API round; the QP default flip only if its evidence is clean by about
2026-12-18, else M8.5). **M8.5** tags `v0.2.1`, allows no public API change, and contains the
working-set independence test (dense reference and sparse path), the comparison FREEZE, the TRAIN
campaign, the single HOLDOUT read, the Mittelmann leg and the tuning-holdout report. M9: the QP
feasibility phase and the SQP QP-linear-algebra cost work, with the first-order mode. The roadmap's
"published comparison" exit criterion moves from M8 to M8.5. Further rulings: `cp1-v3` RATIFIED; the
Mittelmann ceiling is 1,800 s with censoring on both sides stated; the class-robustness verdict stays
internal; the flip lands on its own evidence (the fallback walk is deleted instead of a feasibility
phase); the owner opens the real-cell HOLDOUT guard at the freeze. **Stage-2 IPOPT link fix:** option
(C), rebuild IPOPT 3.14.19 against MKL's sequential layer, with the symbol-binding check
(`LD_DEBUG=bindings` and `nm -D` on the built IPOPT lane binary, showing which MKL `pardiso` binds to)
recorded in the build evidence.

---

## 0. The four things that decide how far away the comparison is

1. **The rules and the generator mostly exist. They are on two unmerged branches.** The comparison
   rule `cp1-v2` (hven `origin/cp1`,
   `docs/notes/2026-11-m8-cp1-accuracy-rule.md`, 275 lines, applying owner ruling C528) and the
   holdout-declaration template (same branch,
   `docs/notes/2026-11-m8-cp2-holdout-declaration.TEMPLATE.md`) are not on `m8`. The generator
   (hven-bench `origin/cp3`, `schema/cp3.py`, 1024 lines, 80 self-tests) is not on hven-bench
   `main`. The same goes for the schema event that adds the wall-clock column it ranks on
   (`solve_wall_s`) and the referee scales (`ref_x_norm_inf`, `ref_mult_scale`). A dry run over old
   TRAIN rows exists and is marked as one. Ratifying and merging these is small work. Every other
   step depends on it.
2. **The solver is not frozen, and the SQP engine's trajectory is still being redesigned.** No
   TU-4 freeze declaration exists. Tuning (TU-2) adopted no default and TU-3 shipped no label.
   Meanwhile the QP walk has several trajectory-changing changes open: the default flip of
   `converged_refinement` and `strict_row_certificate`; the working-set independence test
   (`origin/qp-indep`, a spike that is not for merge); the border-path redesign recommended in
   `docs/notes/2026-12-qp-linear-algebra-cost.md` §11 item 3; and a phase 1 /
   anti-degeneracy round. Each one invalidates every `hven-sqp` row. The holdout can be read only
   once, so **nothing hven-side can be run as final until that queue is closed.** On speed, the
   same note (§11 item 4) measures the SQP default at 28.7 s on ACOPP118 against IPOPT's 0.05 s,
   and says the gap is the minor-iteration count, not the linear algebra. The 2x-of-IPOPT speed
   band of `cp1-v2` §4 is therefore out of reach for the SQP lane at any freeze that comes soon.
   (**SUPERSEDED in framing** by D9: the band is an internal goal, not a published standing.)
3. **Knitro cannot be compared as things stand.** The Mittelmann AMPL-NLP table (retrieved
   2026-11-13, hven-bench `published/2026-11-13-mittelmann-nlp/`) overlaps our pinned sets in
   **zero** problems. Six of its names are exact CUTEst names, but our fixed-dimension rule
   excludes them. No ready-made `.nl` files exist on the box or upstream: Mittelmann publishes
   120 `.mod` files and zero `.nl` (`docs/design-external-sets.md` §6). `cp1-v2` §2.5 already
   records Knitro as a named gap. The one route that turns it into a measurement is a locally
   licensed Knitro lane. The 2026-12-03 ruling lets bench tooling interface with any comparator,
   so this is the owner's call (D3). (**Ruled:** no licence; named gap, plus the indirect
   Mittelmann leg on his own 47 instances, `cp1-v3` §11.)
4. **The comparison set is small, and the external lanes have only run on part of it.** IPOPT
   and SNOPT have run only on the 45 TRAIN problems of HS and CUTEst-NLP (M7 run H4, September,
   hven pin `3904a477`). The 139-problem small-dense CUTEst set (97 TRAIN / 42 HOLDOUT) is in
   neither the CP-3 store nor the CP-2 template. As drafted, the HOLDOUT read covers 18 problems.
   There is also a build question nobody has resolved: the benchmark install of hven links MKL's
   sequential layer (ruling C449), and the IPOPT lane, which links hven for the referee, "does not
   link and is not built" under that install (`DECLARATION-TU-1.md` §1). A single campaign of all
   four lanes at one pin, which the template's item 7 requires, has not yet been shown to build.

Net: the instruments are about 80 % there. What is missing is mostly decisions plus one build fix,
and the schedule is set by the solver freeze, not by tooling. The timing itself is not the
bottleneck. Isolated wall-clock is the cross-solver metric (owner direction, §2.5). Taken fully
serialized, it costs about 5-5.5 exclusive box-hours for TRAIN plus HOLDOUT (§2.15). A calibrated
co-run protocol would save little at this set size, because cells at the wall ceiling dominate
either way. Section 3 orders the work. Section 4
lists the decisions.

---

## 1. Inventory (what exists today)

Marked **UNVERIFIED** where I read a claim in a document but did not check the object itself.

### 1.1 Governing documents

| item | where | state |
|---|---|---|
| M8 brief (scope, CP-1/2/3, HB-1..5, TU-1..4, exit criteria 7, 10, 11) | hven `docs/notes/2026-11-m8-brief.md` | on `m8`; still says "DRAFT for owner review" in its header |
| Roadmap M8 entry; the 2026-08-31 amendment (scope is "second derivatives available"; accuracy rule defined once; M9b set is a subset) | hven `docs/notes/2026-08-26-roadmap-m6-m8-draft.md` `:242-301`, `:363-370` | on `m8` |
| M7 close: suite v1 figures, engine selection guidance | hven `docs/notes/2026-10-m7-close.md` §3 | on `m8`. CUTEst TRAIN optimal counts at the close gate: hven-ipm 17, hven-sqp 16, IPOPT 15 (HS 22/22 on the hven and IPOPT lanes) (closed-source solver comparison held privately) |
| CP-1 accuracy and comparison rule, `cp1-v2` | hven `origin/cp1` `4c98c694c`, `docs/notes/2026-11-m8-cp1-accuracy-rule.md` | **not on `m8`**; header says "DRAFT for owner review", body applies owner rulings C528 (2026-11-24) |
| CP-2 holdout declaration template (108 cells; one campaign; abort protocol; leakage disclosure) | hven `origin/cp1`, `docs/notes/2026-11-m8-cp2-holdout-declaration.TEMPLATE.md` | **not on `m8`**; unfilled |
| TU-1 declaration (TRAIN families, folds, K1-K5 classes, adoption rule) | hven `docs/notes/data/2026-11-m8-tu/DECLARATION-TU-1.md` (pin `0ee37c2c`) | on `m8` |
| TU-2 result: **defaults unchanged** (settler ruling, addendum 2026-11-24) | `docs/notes/data/2026-11-m8-tu/RESULTS-TU-2.md` §Addendum | on `m8` |
| TU-3 result: **no label ships** (K1-K5 all NONE) | `docs/notes/data/2026-11-m8-tu/RESULTS-TU-3.md` | on `m8` |
| TU-4 freeze declaration | — | **does not exist** |
| M8 ledger | not in `docs/notes/` on `m8` (expected at `docs/notes/2026-11-m8-ledger.md` per the brief §0) | UNVERIFIED where the C-numbered rulings live (not read: `.superpowers/` is out of bounds) |

### 1.2 The harness (hven-bench, private, `/home/ghecht/Projects/hven-bench`)

The local checkout sits on branch `rstb-cert-fixes`. Everything below was read from
`origin/main` or `origin/cp3` with `git show`.

| capability | where | state |
|---|---|---|
| Serial runner: one cell per process, box lock, `MKL_NUM_THREADS=1` and `OMP_NUM_THREADS=1`, provenance block, holdout refusal | `runners/run_serial.py`; `schema/holdout_guard.py` | on main |
| Co-run mode (HB-2): one process per physical core, deterministic columns only, external lanes always solo | `runners/corun.py`, `docs/corun.md` | on main |
| Summaries (HB-1): shifted geometric means, Dolan–Moré profiles, success rate with explicit status map, recomputable header | `schema/summaries.py` (`hb1-v2`), `tests/test_summaries.py` | on main |
| Referee: four `kkt_*` columns computed at every lane's returned point by hven's own `compute_declared_diagnostics_from_grad_lag`; SNOPT bound-price rule; 57 oracle expectations | `lanes/external/declared_point.cpp`; `docs/lanes.md` "The referee" | on main |
| CP-3 generator `cp1-v2`: two success readings, referee gate, pool-minimum reference, wall currency with a 0.1 s shift and a 600 s penalty, band, TU-1 classes, pairwise profiles, held-out section, FINAL-mode refusals | `schema/cp3.py`, `tests/test_cp3.py` | **`origin/cp3` only** (6 commits ahead of main; diverged from main, which has since taken the kit phases) |
| Schema event 2026-11-24: `solve_wall_s`, `ref_x_norm_inf`, `ref_mult_scale` emitted by all four lanes | `origin/cp3` `d4af95e`, `ec61f70` | **`origin/cp3` only** |
| CP-3 dry run (labelled DRY RUN, mixed pins, old TRAIN rows) | `origin/cp3:comparison/2026-11-cp3-dry-run/` | exists; reading B and the wall currency are UNOBSERVED on pre-event rows, by design |
| Published-table ingest (HB-4): Mittelmann AMPL-NLP, 47 problems, nine solvers incl. KNITRO-16.0, IPOPT-3.14.5, SNOPT-7.7; conventions transcribed; two-pass verified; overlap = 0 | `published/2026-11-13-mittelmann-nlp/` (`README.md`, `ampl-nlp-conventions.csv`, `overlap.csv`, `overlap-nearmiss.csv`) | on main |
| Sequenced-workload lane (HB-5): chain binaries for hven and IPOPT, `chain-v1` schema, comparer, summary | `lanes/chain/`, `runners/run_chains.py`, `docs/hb5-sequenced.md` | instrument on main; only a 4-problem smoke (`runs/2026-11-m8-hb5-smoke`); "rows taken once at the TU-4 pin" |
| Deep-DNF F7 cells (HB-3) | — | no rows found (UNVERIFIED that none exist off main) |
| Measurement kit `hvb` (phases 0-6b merged) | `docs/kit/PLAN.md`, `SPEC-v2.md` | phases 0-5 landed. **Phase 6, the timing tier** (serial exclusive mode for external lanes on the kit store, summaries on classified populations, system-state preflight), is "deferred to the comparison milestone" and not started |

### 1.3 Comparator lanes and their build state on this box

| lane | version | build | notes |
|---|---|---|---|
| `hven-ipm`, `hven-sqp` | pin in `cmake/hven_pin.cmake`: `fd1e318b` (2026-11-23) | Release install via `scripts/build_hven_pin.sh` (clang++, LTO off, **MKL sequential**, C449) | lane binary on disk dated 2026-10-30 (`build/lanes/hven/hven_bench_cell`); so the on-disk build is **older than the declared pin** (UNVERIFIED which sha it carries) |
| `ipopt` | 3.14.19, `linear_solver = pardisomkl` only (built `--without-hsl --without-mumps`), EPL-2.0 | `~/Software/ipopt-pardisomkl/install` (`libipopt.so.3.14.19` present) | threaded MKL layer, run at 1 thread; four options set by the lane, everything else default (`docs/lanes.md` §ipopt). **Under the sequential hven install the target does not link** (TU-1 §1) |
| `snopt` | 7.7.7 (Feb 2021) via snOptA, C++ interface 2.2.0 | `~/Software/snopt7/lib` (`libsnopt7.so`, `libsnopt7_cpp.so` present) | no Hessian (BFGS, limited-memory once n > 75); relative tolerances; affine/nonlinear split not declared, so every SNOPT reading is a lower bound (`docs/lanes.md` caveats 1-3) |
| Knitro | — | **none** | only as Mittelmann's published KNITRO-16.0 column; overlap 0 |
| CUTEst / SIFDecode | CUTEst 2.7.1 (`d76788ae`), SIFDecode 3.1.1 (`979967c9`), SIF collection `ebbc673b` | `~/Software/cutest`, `~/Software/sifdecode`; decoded store under `$HVB_DATA/decoded/cutest` | stamped into every row |
| AMPL | `~/Software/ampl` present | — | the 2026-09-16 community licence was temporary to 2026-10-16 (memory; UNVERIFIED now). Standing rule: no AMPL writes, ready-made `.nl` only, and none exist |

### 1.4 Corpora, counts, and the split

All three sets use one seeded per-name hash split (`schema/split.py`, seed
`hven-bench/split-v1/2026-09-14`, 70/30). A problem's assignment depends only on its name.
`docs/sets.md` publishes the assignments.

| set | rule | TRAIN | HOLDOUT | reference optimum | wall ceiling (pin) |
|---|---|---|---|---|---|
| `hs-27` (v2 since TU-2: 10,000-factorization budget) + HS071 bootstrap | Hock–Schittkowski, cross-checked against two AMPL ports and the 2008 FEX column | 21 + HS071 = 22 | 6 | `f_star` per problem (R1) | 600 s |
| `cutest-nlp-35` (v2 since TU-2: 250,000-factorization budget) | `nlpsif/`, fixed n and m, 100 ≤ n ≤ 5000 | 23 | 12 | none (pool minimum, R2) | 300 s (10 of 46 M7 outcomes were censored by it, `docs/sets.md`) |
| `cutest-small-dense v1` (EX-2, ruling C193) | `nlpsif/`, fixed n and m, n < 100, n + m ≤ 300 | 97 | 42 | none | none declared ("pass `--budget-wall-s 300`") |
| **total** | | **142** | **60** | | |

Kit corpora built from these: TRAIN-238 = (22 HS + 97 small-dense) × 2 SQP labels; NLP-46 =
23 CUTEst-NLP × 2 labels. The "547 TRAIN cells" of the December notes are the 142 TRAIN problems ×
four SQP labels, minus a few (`docs/notes/2026-12-row-accuracy.md` §7.1).

The HOLDOUT guard is a refusal, not an approval mechanism. `run_serial.py` refuses
`--split HOLDOUT`. `holdout_guard.py` refuses HOLDOUT names for the small-dense set, and the
fetch and decode scripts never touch them. The CP-3 generator admits non-TRAIN rows only in FINAL
mode, against a committed declaration marked APPROVED and checked with `git cat-file`.
**No runner path exists today that will run a HOLDOUT cell even with approval.** That path is a
gap (G7).

### 1.5 Existing four-lane evidence and baselines

| artifact | content | pins |
|---|---|---|
| hven-bench `runs/2026-09-m7-h4-external/` | IPOPT and SNOPT on 45 TRAIN problems, run twice; IPOPT's 45 rows byte-identical across the runs (the closed-source lane's determinism record held privately) | hven `3904a477` (referee), IPOPT rows harness `42d50c6`, SNOPT rows `c5262ab` |
| hven `docs/notes/data/2026-10-m7-close-gate/gates/suitev1/` | suite v1, four lanes, TRAIN only | M7 close |
| hven `bench/baselines/2026-10-m7-close-corpus/` | the 57-cell census baseline (CEN-R3) | M7 close |
| hven-bench `runs/2026-11-m8-*` | adapter port, co-run equivalence, PF-1 TRAIN, pin bump to `48e1eeae`, TU-1 pilot | various M8 pins |

None of these can be used as comparison rows. They predate the schema event, they span mixed
pins, and they predate the freeze.

---

## 2. The protocol draft

This section is the protocol for ruling. Where it adopts `cp1-v2` unchanged it says so and does
not restate the definitions. Where it adds to or departs from `cp1-v2`, the change is marked
**[NEW]** and listed again in §4.

### 2.1 What published comparisons do (sources read for this note)

Only the four items below were read. Each is cited to the passage used.

- **Dolan and Moré**, "Benchmarking optimization software with performance profiles", Math.
  Program. 91 (2002) 201-213 (arXiv cs/0102001v2, read). Their §2 defines the ratio
  `r_{p,s} = t_{p,s} / min_s t_{p,s}`, with `r_{p,s} = r_M` if and only if solver s fails on p,
  and `ρ_s(τ) = |{p : r_{p,s} ≤ τ}| / n_p`. They show the choice of `r_M` does not affect the
  profile below it. Their COPS protocol (§3): "the same options for all models", iteration limits
  raised as far as allowed, "all other parameters were left at the solvers' default settings".
  Solves ran one at a time "to minimize the effect of fluctuation in the machine load". Each
  solve was killed at 3,600 s wall and counted unsuccessful. A cycle was repeated when two time
  measurements disagreed by more than 10 %, and the times were reproduced to within 10 %. On
  stopping criteria: "Ideally we would have used the same stopping criteria, but this is not
  possible in the AMPL environment". They judge that such differences are "not likely to change
  computing times by more than a factor of two".
- **Wächter and Biegler**, "On the implementation of an interior-point filter line-search
  algorithm for large-scale nonlinear programming", Math. Program. 106 (2006) 25-57 (preprint of
  2004-03-19, read; §4). Test set: CUTEr, all problems with analytic C² functions and at least as
  many free variables as equalities. Variable-size problems were run at default size, except 46
  that were shrunk to fit the time limit. 11 problems that "appeared unbounded below" were removed
  after a first IPOPT pass (954 remain). Limits: 1 h CPU and 3000 iterations, for IPOPT, KNITRO
  3.1.1 and LOQO 6.06 alike. Tolerances: IPOPT at `tol = 1e-8`, the others at their default
  "1e-6". They state the criteria "are not directly comparable", that the comparison "is not
  meant to be a rigorous assessment", and that a careful one "would require very careful handling
  of subtle details such as comparable termination criteria". Profiles: Dolan–Moré with
  `r = ∞` on failure, on iterations, function evaluations and CPU time. **Local optima:**
  problems are dropped from a profile when the final objectives differ by
  `(f_max − f_min) / (1 + max(|f_min|, |f_max|)) > 1e-1` (their eq. 38; 75 problems were dropped).
  **Timer floor:** problems where the fastest solver took under 0.05 s were excluded from the time
  profile (444 problems). Evaluation counts were corrected for one solver's known double count.
- **Gill, Murray and Saunders**, "SNOPT: An SQP algorithm for large-scale constrained
  optimization", SIAM Review 47 (2005) 99-131 (read; §7). SNOPT 7.1 on 1020 CUTEr problems at
  "the dimensions set in the CUTEr distribution". 13 problems were omitted, among them **BIGBANK
  and NET4 as nonsmooth** (BIGBANK is in our CUTEst TRAIN set; NET4 is excluded from ours by size).
  An options file is published in full (major feasibility 1e-6, major optimality 2e-6,
  2000 major iterations). Outcomes are reported as SNOPT-only classes: optimal, optimal at low
  accuracy, infeasible, false infeasibility, unbounded, terminated, and so on. The paper says an
  "optimal" declaration is first-order only and may not be a constrained local minimizer. No
  cross-solver profile is shown.
- **Mittelmann**, AMPL-NLP benchmark page dated 7 Nov 2026 and the shifted-geometric-mean page
  (transcribed under HB-4; conventions in `ampl-nlp-conventions.csv`, read). All codes run "in
  default mode" with a 2 h limit on an AMD Ryzen 9 5900X. Cells are wall seconds. The summary is
  a shifted geometric mean with shift 10 s, scaled by the best solver's mean. No tolerance, no
  solved criterion, and no failure treatment in the mean are stated. He says he does not use
  performance profiles.

Byrd, Nocedal and Waltz, "KNITRO: an integrated package for nonlinear optimization" (2005
preprint) was also read. It has **no** comparison protocol of its own: it points to an external
performance-profile page (its ref. 25). It contributes nothing to the protocol and is listed only
because the task named it.

Not read, and worth reading before the final protocol: Gould and Scott, "A note on performance
profiles for benchmarking software", ACM TOMS 43 (2016), which covers the dependence of profiles on
the solver set and why pairwise profiles are safer. Beiranvand, Hare and Lucet, "Best practices
for comparing optimization algorithms", Optim. Eng. 18 (2017).

What the survey supports. First, every published comparison runs competitors at their defaults
and states, rather than fixes, the tolerance mismatch. `cp1-v2`'s "natural tolerance is the bar"
follows that convention, and its referee reading B goes beyond it. Second, wall-clock comparisons
are serial, repeated, and floor-limited (Dolan–Moré's 10 % repeat rule; Wächter–Biegler's 0.05 s
floor). `cp1-v2` has no repetition rule and handles the timer floor only through its shift. Third,
local-optimum disagreement is handled in the literature by **excluding** problems from profiles.
`cp1-v2` forbids exclusion and flags the cases instead (`multi_basin`). The stricter choice is
defensible, but a reader will expect the literature's view too.

### 2.2 Problem sets and inclusion rules

- **Sets.** All three pinned sets, both splits: 142 TRAIN + 60 HOLDOUT = 202 problems
  **[NEW: the brief and the template name 18 HOLDOUT problems from HS and CUTEst-NLP only; this
  draft adds `cutest-small-dense v1`, decision D1]**. Every problem keeps its set, split and class
  columns. Results are always printed per set and per split, never only pooled, because 119 of the
  202 problems have n < 100.
- **Inclusion** is the pins' mechanical rules, already frozen. No problem is added or removed
  after any comparison row is read. A problem is excluded only for a pre-declared,
  solver-independent reason:
  - the problem fails to decode, or fails the derivative check or bridge oracle;
  - it is nonsmooth by its own SIF documentation. **BIGBANK is the test case.** GMS 2005 omit it
    as nonsmooth, but it is a TRAIN problem that hven has been developing on. Recommendation:
    keep it, flag it as nonsmooth per GMS 2005 §7.2, and report the standings with and without
    it (D8).
  - Never because a solver failed it, because it is slow, or because of its residual.
- **Hessian provenance**: `exact` on every problem (pins). The scope is "second derivatives
  available" (roadmap amendment).
- **M9b subset**: the M9b like-for-like set must be a subset of this one. Taking all 202 problems
  keeps that easy.

### 2.3 Solvers, versions and option policy

- **Versions** as in §1.3, stamped in every row. Each lane's resolved options are dumped and
  digested (`sets/options-dumps/`). The artifact tabulates the tolerances it read from the dumps
  (`cp1-v2` §2.1).
- **Competitors at defaults** (as in all four sources). The lane sets only what the harness
  needs: output routing, the iteration ceiling so that it cannot bind before the wall, the wall
  limit, and IPOPT's `linear_solver = pardisomkl`, because the build has no other linear solver.
  Disclosed in the headline (`cp1-v2` §6 fix 6). Mittelmann's footnote that IPOPT "may" do better
  with other linear algebra is quoted beside it.
- **hven at its shipped defaults at the freeze pin.** Two engines, one default lane each, named in
  the store manifest before any row is read. Because TU-2 and TU-3 adopted nothing, "the tuned
  configuration" is the shipped default. The comparison has **no separate tuned arm**.
- **Tolerance comparability: report, do not convert** (`cp1-v2` §2.1-2.3, §3). Each solver stops
  on its own test. Reading B re-checks every claimed success with one referee at
  `eps_ref = 1e-6`: primal residual against `max(1, ||x||_inf)`, and stationarity and
  complementarity against the IPOPT paper's multiplier scale with `s_max = 100`. Nobody's
  tolerance is tightened or loosened to "match".

### 2.4 Success criteria (verified independently of each solver's own status)

Adopt `cp1-v2` §2.1-2.4 unchanged:

- **Reading A** (headline): the lane's own success statuses, acceptable-level ones included and
  counted separately.
- **Reading B**: reading A **and** the referee gate at the returned point, recomputed in one
  common way for all lanes by hven's public diagnostic routine. A standing is MET only when it
  holds under both readings.
- **Objective agreement.** R1 is the HS `f_star`. R2 is the pool minimum over primal-feasible
  reading-A rows, with a stationarity-certified flag. The signed gap goes into split bins. A
  `multi_basin` flag is raised at a pool spread above 1e-5 relative, and `ref_beaten` when a row
  beats `f_star`. The gap is context. It never re-grades a cell.
- **[NEW] Literature-convention sensitivity profile.** Alongside the headline profiles, print one
  set of profiles that drops problems failing Wächter–Biegler's eq. 38 test (objectives differ
  by more than 1e-1 relative among the lanes that succeeded), labelled as the IPOPT-paper
  convention. It is context only: it changes no standing (D6).
- **Resolution before signing** (`cp1-v2` §6 fix 3): every row solved under A and failing B is
  listed with its residual. The external multiplier mapping or the row is resolved before
  publication. The known cases from the dry run are DALLASM on the IPOPT lane
  and HS25 at a non-reference objective; any closed-source-lane cases are held privately.

### 2.5 Metrics

**Which metric for which question** (owner direction relayed 2026-12-11; consistent with
`cp1-v2` §2.6, owner ruling Q5):

| question | primary metric | instrument |
|---|---|---|
| hven against IPOPT / SNOPT / Knitro, or hven's SQP engine against its IPM engine (different algorithms) | **isolated wall-clock of the solve call** (`solve_wall_s`), plus solved counts | serial, alone on the machine (§2.15); counts are supporting data and never replace time |
| two configurations of the *same* hven engine (default against an option, tuned against untuned) | counters: iterations, factorizations, evaluations, minors | co-run allowed (CLAUDE.md §7: deterministic columns at one thread) |

Iteration and factorization counts measure different units across algorithm classes. They are
therefore never the ranking metric across solvers or across hven's two engines (§2.13). The
CP-2 pre-change arm (§2.11) compares the same engine at two pins. Its counter reading is a
same-algorithm comparison and may be taken under co-run.

- Solved counts under A, under B, and under both, per lane, set, split and class.
- **Primary cross-solver metric: isolated `solve_wall_s`.** Shifted geometric mean with a 0.1 s
  shift and a 1 s sensitivity row (`cp1-v2`), plus **[NEW] a 10 s row** so the number can be read
  against Mittelmann's convention (D5). The performance profiles in time are the headline figure.
  The roadmap's earlier "counters primary" wording is superseded for the cross-solver standing
  only. Counters remain the currency for hven's own regressions.
- **Supporting data: evaluation counts** (the closest thing to a common unit, §2.13). `cp1-v2`
  sums `eval_f + eval_g + eval_jac + eval_hess`, and the lanes count differently: IPOPT's count
  omits its scaling pass (`docs/lanes.md` caveat 5), and SNOPT has one combined user call.
  **[NEW] Use harness-counted model calls for every lane** (the model-side counters
  `harness_eval_*`, which see every call), not each solver's self-report. Print `eval_hess`
  separately, so SNOPT's zero is visible and not read as a win (G9; D7).
- **Profiles**: Dolan–Moré, **pairwise only**: one per (hven default lane, external lane), never
  two hven lanes together, never "best of hven" (`cp1-v2` §6 fix 7). They are drawn on
  `solve_wall_s` and on harness evaluations. Native iteration counts are printed per lane and
  never ranked across solvers (KNITRO's iterations include rejected trial points, as the IPOPT
  paper notes; SNOPT's majors are not interior-point iterations).
- **Paired wins and losses** with a ±2-problem tie (`cp1-v2` §6 fix 5).
- **Timer floor** **[NEW]**: problems where every lane solved in under 0.05 s go into a separate
  "fast" bucket in the time profile, as Wächter–Biegler do. They stay in the counts and in the
  shifted mean, where the 0.1 s shift already damps them. A profile of ratios between
  sub-millisecond times measures overhead, not algorithms (D5).
- **Repetitions** **[NEW]**: each *solved* cell's `solve_wall_s` is the **median of 3** serial
  solves. Statuses and counters must agree byte for byte across the three (deterministic at
  1 thread); any disagreement is reported. If the spread exceeds 10 %, the problem is re-run once,
  alone, following Dolan–Moré's rule. Failed cells are run once: their time never enters a mean or
  a profile, because they are charged the penalty. Wall-terminated rows cannot be repeated as
  measurements in any case (`docs/lanes.md` "Determinism") (D4).

### 2.6 Time limits and budgets

- `cp1-v2` §2.6: **the wall ceiling is the only binding budget.** HS 600 s, CUTEst 300 s,
  small-dense 300 s **[NEW: its pin declares none]**. Iteration ceilings are raised so they cannot
  bind first. One uniform penalty of 600 s applies to every failed cell in every lane.
- **The censoring problem.** At 300 s, 10 of 46 M7 hven outcomes on CUTEst-NLP were decided by
  the ceiling (`docs/sets.md` "The ceiling CENSORS"). The literature ceilings are 1 h (IPOPT
  paper, Dolan–Moré) and 2 h (Mittelmann). A ceiling well below the literature's makes a
  slow-but-sound solver look like a failing one. That works against hven-sqp today. **[NEW]
  Recommendation (D2):** keep 300/600 s for the headline as ruled, and add one **extension leg**:
  every (problem, lane) cell that ends `dnf_wall` in the headline is re-run alone at 3,600 s and
  reported as a sensitivity table. It changes no headline standing. It costs at most the number of
  censored cells × 1 h of exclusive box time; about 10-15 cells is an estimate.

### 2.7 Hardware and serialization

- One box (AMD Ryzen 7 5800X3D, 8 physical cores, as stamped in M7 rows) and one solve at a time,
  alone on the machine (`box-lane --exclusive`). `MKL_NUM_THREADS=1` and `OMP_NUM_THREADS=1` in
  every child. Process start, library initialization and problem load fall outside
  `solve_wall_s`.
- **[NEW] System-state preflight**, recorded in the provenance block and fail-closed: CPU
  governor and frequency-boost state, load average, no other solver process on the box (lock
  ancestry checked), the same kernel and microcode across the campaign. This is part of kit
  phase 6 (G5).
- **MKL layers.** hven runs the sequential layer and IPOPT the threaded layer at 1 thread. That
  asymmetry is disclosed. Fixing it is G2.
- No co-run rows enter the comparison. Co-run is allowed only for rehearsal.

### 2.8 Failures, local optima, infeasible problems

- Status buckets per `schema/columns.py`: optimal, infeasible, dnf_budget, dnf_wall, error.
  Every non-success counts as a failure at the 600 s penalty under both readings.
- **Infeasibility claims.** A lane's `infeasible` is a failure unless the problem is known to be
  infeasible. None of the pinned problems is known to be. hven's non-certified `kInfeasible`
  (`sqp_infeasibility_certified = 0`) is reported as making no claim about the model. A
  false-infeasibility count is printed per lane, as GMS 2005 Table 3 does.
- **Unbounded**: none expected. A lane reporting one is listed by name.
- **Local optima**: not failures under A or B. They are counted through `multi_basin` and the gap
  bins, and shown in the §2.4 sensitivity profile. hs025 and hs033 are already on record as
  alternate local optima (M7 close §5.4).
- **Errors** (crash, NaN, harness error rows): failures, listed by name, never silently dropped.
  The harness must fail closed on 100 % error rows (memory: "harness error rows", C617).

### 2.9 What is reported about hven's own configurations

- **SUPERSEDED by D9** (the band is internal; the artifact names no carrying lane; `cp1-v3` §8).
- **Headline**: hven's two default lanes (IPM; SQP with exact Hessian), each paired against IPOPT
  and SNOPT (amended 2026-12-12: the SNOPT pairing is internal only). The band of `cp1-v2` §4 (coverage at least IPOPT's, and a shifted-mean solve time at
  most 2x IPOPT's, on the full set and on the commonly solved subset) is assessed for **the one
  lane the manifest names as hven's default**. Recommendation: name the lane the M7 selection
  guidance and the freeze-time TRAIN rows support, decided **before** the final rows (D9). At the
  M7 close that was the IPM lane on count.
- **Secondary, labelled context, no standing:** `sqp-qn` (damped L-BFGS, no `eval_hess`) beside
  SNOPT, which also runs without a Hessian. That is the only like-for-like pairing in M8 (amended
  2026-12-12: internal only, since it carries SNOPT rows).
  **Not a "beat SNOPT" claim**: the first-order mode is M9 (roadmap amendment). `sqp-ipm` and
  `sqp-ssn` (the QP-mode labels) go in an appendix table with counts only.
- **Engine complementarity** (the union of what the two engines solve) is printed as a count with
  the note that no switching ships (A5-R1 unscheduled). It never enters a profile or standing.

### 2.10 Provenance and reproducibility

- Every CSV carries the provenance block: toolchain, host, CPU, kernel, date, hven sha, harness
  sha, lane binary sha256, IPOPT/SNOPT/CUTEst/SIFDecode versions, set pins and digests, options
  digests, protocol (serial, repetitions, preflight), and the `cp1-v2` rule id with its
  parameters.
- **FINAL-mode refusals** (already in `cp3.py`): a dirty harness, mixed pins, untracked inputs,
  and a declaration not present at its stated commit.
- **One store manifest** names every input CSV by sha256. The artifact can be regenerated from the
  committed rows by `cp3.py` and `summaries.verify_artifact`.
- **Publication form.** The artifact directory (`comparison.md` plus the CSVs it cites) is
  committed to hven-bench. A copy of the artifact and the store manifest goes into
  `docs/notes/data/` in hven. Amended 2026-12-12: the SNOPT rows stay in the private bench
  repository and enter neither the published artifact nor hven's tree (previously: "stay as
  committed harness rows", brief §0).
- **Re-derivation**: any later change to a definition is `cp1-v3`. M8's artifact stays readable
  under `cp1-v2` (`cp1-v2` §9).

### 2.11 The HOLDOUT, used exactly once

- **Gate**: a filled CP-2 declaration, committed, and approved by the owner for that declaration
  only (G-HOLDOUT, brief Q3), with every template item filled: the freeze pin, harness sha, cell
  list copied from the pins, campaign command, viewing log and abort protocol.
- **[NEW] Order: TRAIN campaign first, HOLDOUT campaign second, at one pin.** The TRAIN rows are
  taken, checked by the generator in dry-run mode (referee resolution, error rows, build sha) and
  committed. Only then is the HOLDOUT campaign started, on the same box, binaries, ceilings and
  protocol. An infrastructure failure in the TRAIN half therefore cannot burn the HOLDOUT. The
  template's "one campaign" (item 4) is read as one campaign for the HOLDOUT cells, with the TRAIN
  rows a separate frozen input at the identical pin (D10).
- **The pre-registered reading needs re-scoping** (D11). The brief compares the tuned defaults
  with the defaults at the TU-1 pin. TU-2 adopted nothing, so no *tuned* default exists. The
  defaults moved after TU-1 for other reasons: failure-driven fixes, the QP certificate contract,
  the degeneracy work. A "pre-tuning arm" at `0ee37c2c` would test the whole of M8's solver work
  for generalization. That is a legitimate question, but not the one pre-registered. Two options:
  (a) keep the 36-cell older-pin arm and relabel the reading "M8 solver changes generalize". It
  costs a second hven build in the campaign, and every change since TU-1 was chosen on TRAIN, so
  it is a fair test. (b) Drop the arm and pre-register a comparison-level reading instead: the
  HOLDOUT standings of each hven lane against IPOPT do not fall below the TRAIN standings by more
  than the ±2 tie. Recommendation: (a). It answers the overfitting question M8 actually has, and
  it keeps the template's 108-cell shape (more if D1 adds small-dense).
- **Disclosures** (template item 6 / `cp1-v2` §6 fix 4): held-out *instances*, not independent
  ones. Siblings sit on both sides of the split, and the HS models come from hven's own test
  battery.
- **Spent afterwards.** M9b needs a fresh holdout from a new set version (brief Q3).

### 2.12 The sequenced-workload section (HB-5)

A separate section from the cold standing. Chains of one problem continued along one parameter,
cold against warm per engine, plus an IPOPT warm-start arm. SNOPT is left at defaults. Rows are
taken once at the freeze pin, TRAIN only. Neither the brief nor `cp1-v2` puts chains in the
HOLDOUT read; this draft does not either. If the rows argue for a default change (M7-29: warm
worse than cold, 24 against 5; M7-30: the IPM re-entry `mu` reset), that is a declared event
**before** the freeze, and it moves the freeze. Scope valve (brief §1): if it runs long, the
cold comparison ships alone with the sequenced claim as a named gap.

### 2.13 What each solver counts, and what is comparable across algorithm classes

Sources: hven-bench `docs/lanes.md` (the IPOPT and SNOPT "Counters" tables, which cite IPOPT's
`IpSolveStatistics.hpp` / `IpTimingStatistics.hpp` and the SNOPT User's Guide §8.6 EXIT block);
the Knitro 15/16 callable-library reference
(`artelys.com/app/docs/knitro/3_referenceManual/callableLibraryAPI.html`, read 2026-12-11).

| count | hven (own counters) | IPOPT 3.14 | SNOPT 7.7 | Knitro (API, if licensed) |
|---|---|---|---|---|
| iterations | IPM iterations; SQP majors | `IterationCount()`, interior-point iterations, restoration included (Wächter–Biegler §4) | "No. of major iterations" | `KN_get_number_iters` (meaning depends on the algorithm Knitro picks) |
| inner iterations | QP minors (SQP) | — | "No. of iterations" = total QP minors | `KN_get_number_cg_iters` (CG iterations) |
| function values | `eval_f`, `eval_g` separately | `NumberOfEvaluations`: objective and constraints separately | **one** count, "User function calls (total)": snOptA's single user function returns f, c and derivatives together | `KN_get_number_FC_evals`: objective and constraints requested together |
| first derivatives | `eval_jac` (+ gradient) | objective gradient and constraint Jacobian separately | (inside the one count) | `KN_get_number_GA_evals`: gradient and Jacobian together |
| second derivatives | `eval_hess` | `eval_hess` | **none** (BFGS / L-BFGS) | `KN_get_number_H_evals`, `KN_get_number_HV_evals` |
| factorizations | yes | **not exposed** (timing statistics hold times, not counts) | **not exposed** (LUSOL work appears only as `L+U` / `BSwap` log columns) | **not exposed** (no getter; a user linear-solver callback exists but changes the solver) |
| linear solves | yes (backend solves) | not exposed | not exposed | not exposed |
| solve time | harness `solve_wall_s` | harness `solve_wall_s` | harness `solve_wall_s` | harness `solve_wall_s`; also `KN_get_solve_time_real` / `_cpu` (recorded, not used, so the one timer stays the harness's) |

What is honestly comparable:

- **Not comparable across classes: iterations.** An interior-point iteration (one Newton step on
  the barrier system, one factorization plus a few solves), an SQP major iteration (one QP
  subproblem, which may cost hundreds of minors and factorizations) and an SQP minor iteration
  (one working-set change) are different units. KNITRO's iteration count also includes rejected
  trial points (Wächter–Biegler §4.2). Iterations are printed per lane and never ranked.
- **Not comparable: factorizations and linear solves.** hven alone exposes them. They are hven
  diagnostics and same-engine configuration metrics only.
- **Comparable, with stated limits: evaluation counts.** They measure how often a solver asks the
  model for information, which matters when evaluations are expensive. Limits: (1) SNOPT exposes
  only a combined count. The harness's own model-side counters supply the per-kind split for every
  lane, so the supporting column uses those counts (D7). (2) Hessian evaluations exist only for
  the Hessian-using solvers. An evaluation comparison against SNOPT compares a different amount of
  information per call and is labelled as such. (3) Evaluation counts are blind to linear-algebra
  cost, which is where most of the time goes on these sets (§11 of the QP linear-algebra note).
  So they support the time comparison. They cannot stand in for it.
- **Comparable: time.** The one quantity every solver pays in the same currency (owner direction).
  It is measured by one harness timer around the solve call, the same in every lane (`cp1-v2`
  §2.6).

### 2.14 Threading and linear-algebra policy (what makes the times comparable)

The policy is **one thread per solve, every solver, by construction where possible and by
environment otherwise**, with each solver's own default linear solver unless the build offers no
choice.

| solver | threads | BLAS / MKL layer | sparse linear solver |
|---|---|---|---|
| hven (both engines) | 1 (`common.threads = 1`) | MKL **sequential** layer, linked (C449): single-threaded by construction | MKL Pardiso (Linux); Apple Accelerate only off-box (macOS CI, UNOBSERVED for timing) |
| IPOPT 3.14.19 | 1 (`MKL_NUM_THREADS=1`, `OMP_NUM_THREADS=1` in the child) | MKL **threaded** layer (`mkl_intel_thread` + `iomp5`) pinned to one thread | `pardisomkl`, the only linear solver in this build (no HSL, no MUMPS). IPOPT's default MA27 is absent, so this is a forced deviation from defaults, disclosed with Mittelmann's footnote |
| SNOPT 7.7.7 | 1 by construction (links only libgfortran / libm / libgcc / libc) | none | LUSOL (its own) |
| Knitro (if licensed, G16) | `numthreads = 1`, `blas_numthreads = 1`, `linsolver_numthreads = 1`, plus the environment variables | `blasoption` left at auto, resolved value recorded | `linsolver` left at its default (`auto`), resolved choice recorded; an `mklpardiso` (6) row as sensitivity if wanted |

Disclosures in the headline: single-threaded is a choice. Mittelmann runs default threading on a
12-core machine, so his absolute times are not ours even before hardware differs. hven and IPOPT
share the MKL Pardiso kernel, which makes their pairing a comparison of algorithms over one
kernel. SNOPT's LUSOL and Knitro's choice are each solver's own.

**Open fairness point (D14). Ruled: no HSL licence, no MA57 arm; a disclosed limitation.** IPOPT on `pardisomkl` is not IPOPT as most users run it (MA27/MA57
from HSL). If an HSL licence can be obtained (the 2026-12-03 ruling allows any comparator in bench
tooling), add an IPOPT+MA57 arm. Keep the `pardisomkl` arm as the headline pairing, because it
isolates the algorithm, and show the MA57 arm beside it so no reader can say IPOPT was hobbled.

The MKL layer asymmetry (sequential for hven, threaded-at-1 for IPOPT) is small but real (G2). The
calibration experiment of §2.15 also measures it: one IPOPT sample run against a sequential-layer
build, if G2 produces one.

### 2.15 The timing plan: which cells are timed, the calibration experiment, and box time

**(a) Which cells get serialized wall-clock.**

The design has three phases. Only phase 2 produces quoted times.

1. **Status sweep (co-run allowed).** All cells, all lanes, full wall budget honored, one process
   per pinned physical core, one thread each (the HB-2 protocol, `docs/corun.md`). It establishes
   statuses, counters and residuals. Under CLAUDE.md §7, contention can only push a cell toward a
   deadline outcome, never toward a false success. So a cell that succeeds in the sweep is a
   success, and a cell that walls is unconfirmed. The external lanes currently run solo even in
   co-run mode (their solver-side wall option makes the status deadline-dependent). Running them
   in the sweep needs a declared change to the tiering rule (they would get the full budget and a
   solo re-run on `dnf_wall`, as hven cells do).
2. **Timing (serial, alone).** Every (problem, lane) cell that **succeeded in phase 1** is timed
   alone, median of 3. Cells that failed by status (error, infeasible, budget) are not timed: the
   penalty is charged without a measured time. This covers more than the commonly solved subset.
   A problem only one solver solves still needs that solver's time for the profile, so the
   owner's "cells every solver solves" is the subset for the *commonly-solved* statistics, and
   the timed set is "every successful cell".
3. **Wall confirmation (serial, alone, once).** Every cell that ended `dnf_wall` in phase 1 is run
   alone once at the full ceiling. If it now succeeds, it moves to phase 2. If it walls again, it
   is a confirmed failure, charged the penalty. This is the expensive phase. Its cost is the number
   of walling cells × the ceiling, which is why the ceiling is the main cost lever.

**(b) The calibration experiment for a pinned co-run timing protocol.** Proposed, for the owner's
decision. Not needed for M8 if option (i) below is chosen, but cheap enough to run anyway as
evidence for later.

- **Sample.** 48 cells: 12 per lane (hven-ipm, hven-sqp, IPOPT, SNOPT), all of them cells solved by
  at least two lanes, so between-solver ratios exist. They are stratified by alone-time in four
  decades: under 0.05 s, 0.05-0.5 s, 0.5-5 s, and 5-120 s, three per lane per decade. They are
  drawn from TRAIN with a seed fixed in the declaration, never from HOLDOUT. Both sets are
  included, and the 5-120 s decade necessarily draws from CUTEst-NLP.
- **Arms.** Alone (whole box idle, `box-lane --exclusive`), co-run width 2 and co-run width 4.
  One process per pinned physical core, SMT siblings idle, `MKL_NUM_THREADS=OMP_NUM_THREADS=1`.
  The co-runners are other sample cells drawn in a fixed shuffled order, so each process sees a
  realistic mixed load and not its own twin. That matters on this CPU: the 5800X3D's 96 MB L3 is
  shared by all cores, so a cache-hungry neighbour (Pardiso on a large KKT) can slow one solver
  more than another. That differential slowdown is exactly what would corrupt between-solver
  ratios.
- **Repetitions.** 5 per cell per arm. Arm order is interleaved (alone, w2, w4, alone, ...), so
  thermal or background drift does not masquerade as a width effect.
- **Measured.** For each cell, the slowdown `s_w = t_w / t_alone` (median over repetitions). For
  each problem and pair of lanes, the ratio drift `d_w = (t_A/t_B)_w / (t_A/t_B)_alone − 1`. For
  each pair of lanes, the drift of the shifted geometric mean ratio (shift 0.1 s). Alone-vs-alone
  noise is the floor: the same statistics between two alone repetitions.
- **Proposed acceptance threshold** for a width w, per decade and overall:
  - between-solver ratio drift: median `|d_w|` ≤ 2 % and 90th percentile ≤ 5 %, and in every
    case at most twice the alone-vs-alone noise at the same percentile;
  - shifted-geometric-mean ratio drift ≤ 2 % for every lane pair;
  - no lane's median slowdown differs from another lane's by more than 3 percentage points
    (the slowdown is uniform, so ratios are preserved);
  - the sub-0.05 s decade may fail without failing the width. Those cells are timed alone in any
    protocol, because their ratios measure overhead.
  - Absolute times from a co-run are never quoted, whatever the outcome. Only ratios, profiles and
    shifted-mean ratios may come from a calibrated co-run.
- **If width 4 fails and width 2 passes**, the protocol is declared at width 2. If both fail, the
  timing phase is serial, and the calibration is recorded as a negative result.
- **Validity.** It holds for the box, kernel, microcode, BIOS power settings and solver binaries of
  the calibration. It is re-run after any change to them, and at least once per milestone that
  publishes times.

**Proposed amendment wording for CLAUDE.md §7** (a proposal for the owner's decision only; this
note does not change CLAUDE.md):

> A wall-clock figure may also be asserted from a **calibrated co-run**: one process per pinned
> physical core (SMT siblings idle), `MKL_NUM_THREADS=1` and `OMP_NUM_THREADS=1` in every process,
> at a width no greater than the width a committed calibration artifact accepted, on the box,
> kernel and binaries that artifact names. The calibration runs a declared sample of cells alone
> and at the candidate widths and accepts a width only if the between-solver time ratios it would
> report drift within the declared threshold of their alone values. From such a run only
> **ratios** (performance profiles, shifted-geometric-mean ratios, paired wins and losses) are
> quoted, never absolute seconds. Cells under the calibration's timer floor, and every cell that
> ends at its time limit, are re-run alone. The protocol, the width and the calibration artifact
> are declared in every artifact produced this way. Without a current calibration artifact, the
> serial rule above applies unchanged.

**(c) Box-time estimates for the timing phase.** These are estimates from committed rows, not
measurements. Inputs: the M7 H4 external run (IPOPT about 27 min per pass over
the 45 TRAIN problems, `runs/2026-09-m7-h4-external/README.md`; the four-lane totals below also
cover the internal closed-source lane, whose own time is not stated here). Kit PLAN §0 item 4: one member of
NLP-46 (hven-sqp, two labels, 46 cells) costs 3,928 s, of which 3,001 s are ten cells at the 300 s
wall, so about 33 min per single label. hven-ipm CUTEst is assumed at about 15 min, with two
`dnf_wall` cells at the M7 close (UNVERIFIED at today's head). Small-dense: 238 hven-sqp cells
cost 85 CPU-seconds, and the external lanes are assumed comparable (UNVERIFIED). One full serial
pass of 4 lanes × 142 TRAIN problems is about **1.7 h**, of which about **1 h is cells sitting at
the 300 s wall**.

| | (i) fully serialized | (ii) calibrated pinned co-run (width 4) |
|---|---|---|
| calibration experiment | — (optional, 1.5 h as evidence) | **~1.5 h** exclusive (48 cells × 3 arms × 5 repetitions; alone pass about 50 min, w2 about 25, w4 about 13, plus interleave overhead) |
| TRAIN phase 1 (status) | folded into phase 2/3 (the serial pass *is* the sweep): **1.7 h** | ~0.5 h (1.7 h / 4 × ~1.15 contention) |
| TRAIN phase 2 (time successes ×3) | 2 more repetitions of the successful cells: **~1.4 h** | ratios from co-run at width 4: **~0.5 h**; sub-0.05 s cells alone (minutes) |
| TRAIN phase 3 (wall confirmation) | included in the first pass | **~1 h** (about a dozen walling cells × 300 s, alone) |
| HOLDOUT (60 problems; 12 large CUTEst incl. TAXR213322 at m = 570,781) | **~2-2.5 h** (one full pass about 1.2 h + 2 repetitions of successes) | **~1.5 h** (co-run status + timing, walling cells alone) |
| **timing phase total** | **~5-5.5 h** | **~3.5 h + 1.5 h calibration ≈ 5 h** |
| rehearsal (G10, one pass, informational) | ~1.7 h | ~0.5 h co-run (statuses only) |
| optional 3,600 s extension leg (D2) | ≤ 12 h (about 12 cells × 1 h, alone) | same; wall-dependent statuses run alone in either option |

Reading the table: **at M8's set size the co-run protocol saves almost nothing.** The cost is
dominated by cells that walk into the wall ceiling, and those must run alone under either
protocol. Calibration costs about what it saves. Co-run timing pays off for repeated comparisons
(M9b, a standing dashboard, a larger set). The levers that actually bound the box time:

1. **The ceiling.** Each walling cell costs the ceiling once. At 300 s that is about 1 h per
   TRAIN pass. At 3,600 s it would be about 12 h, hence the extension leg is optional and
   alone-only.
2. **Time only successes, repeat only successes.** Already in (a); it removes about 60 % of the
   repetition cost.
3. **No timing for problems every lane fails.** They contribute the penalty to every lane and no
   ratio. They still need one run per lane to establish the failure.
4. **Repetitions.** 3 is the floor for a median. 5 costs about 40 % more on the solved cells only,
   about 0.6 h on TRAIN.
5. **Status sweep at width 4 first** (option (ii) phase 1, allowed today under §7 for statuses
   alone). It finds walling cells early and lets phase 3 be scheduled overnight, even when the
   timing itself is serial.

**Recommendation (D15; ruled: option (i)).** Take M8's published times **fully serialized** (option (i): about
5-5.5 h exclusive, schedulable as two overnight windows, TRAIN then HOLDOUT). That needs no rule
change. Run the calibration experiment (1.5 h) beside it as evidence. Bring the amendment to the
owner separately, so the M8 artifact never rests on a rule adopted to produce it.

---

## 3. Gap list (ordered; sized; with dependencies)

Sizes: **S** is at most one agent-day, **M** is 2-4 agent-days, **L** is over a week or open-ended.
Box time is estimated, not measured.

| # | gap | size | depends on | notes |
|---|---|---|---|---|
| G1 | **Ratify and merge the rule.** Owner ruling on `cp1-v2` plus this draft's additions (§4); hven `origin/cp1` → `m8` (rule + template; a `cp1-v3` id if D2/D4/D5/D6/D7 are adopted) | S | owner | the header still says DRAFT; C528 rulings are applied in the body |
| G2 | **Four-lane single-pin build.** The IPOPT lane links hven for the referee but does not link against the sequential-MKL install (TU-1 §1). Options: build a second hven install at the same sha with the threaded layer for the IPOPT lane only, with an equality proof that the referee is unaffected; or isolate the referee into a separately linked object that carries no MKL. Declared harness event | M | — | UNVERIFIED how the M7 close-gate suite-v1 leg built all four lanes (it predates C449) |
| G3 | **Merge hven-bench `cp3` into main.** 6 commits; the schema event touches `run_serial.py`, `columns.py`, `summaries.py` and all four lane sources, while main has since taken the kit phases. Rebase and re-run the 80 CP-3 self-tests plus the suite | S-M | — | conflicts likely in `runners/run_serial.py` and `schema/` |
| G4 | **Re-port the lanes to the freeze-pin API**; pin bump (`fd1e318b` → freeze) as a declared pin event; refresh the on-disk lane binaries (dated 2026-10-30) | S | the freeze | the AP-2 break has landed, so expect drift only, not a port |
| G5 | **Timing instrument.** System-state preflight (governor, boost, load, lock ancestry), 3-repetition median with byte-equality of counters and statuses, a 10 % repeat rule, and fail-closed on error rows. Either kit phase 6 or the same features in `run_serial.py` | M | G1 (D4) | recommendation: extend `run_serial.py`, since `cp3.py` reads its CSVs; port to the kit later |
| G6 | **CP-3 generator updates** for the additions: small-dense set pin and classes (D1), the 10 s shift row (D5), the eq.-38 sensitivity profile (D6), harness-counted evaluations (D7), the timer-floor bucket, the BIGBANK with/without row (D8), the extension-leg table (D2), a false-infeasibility count, repetition columns | M | G1, G3 | each item is small; together about 3 days with self-tests |
| G7 | **The approved-HOLDOUT run path.** Today every runner refuses HOLDOUT unconditionally. A `--holdout-declaration` path is needed that admits HOLDOUT only with the committed, approved declaration (the same check as `cp3.py`'s `holdout_gate`), writes a viewing log, and refuses a second run under the same declaration. The small-dense HOLDOUT SIFs also need a fetch and decode path (deliberately absent today) | M | G1, D1 | must be built and tested **on fixtures only**, never against HOLDOUT problems |
| G8 | **Referee resolution** before signing (`cp1-v2` §6 fix 3): DALLASM on the IPOPT lane, solved under A but failing B (any closed-source-lane cases held privately); HS25. Diagnose the multiplier mapping or document the row | M | G3 | from TRAIN rows; it may move the SNOPT/IPOPT mapping, which is a declared lane event |
| G9 | **Uniform evaluation counts.** Confirm that every lane emits harness-side model-call counts (IPOPT does, in the side file; UNVERIFIED for SNOPT and the hven lanes) and promote them to the companion column | S | G3 | |
| G10 | **TRAIN rehearsal at the current head.** One full four-lane TRAIN pass, 142 problems, serial, dry-run mode, through G2-G9. It reads readiness only, finds harness defects, and calibrates campaign duration. Its rows are **not** comparison rows | M (box: about 2-3 exclusive hours for one repetition, estimate) | G2, G3, G5, G6 | first real reading of where hven stands against IPOPT under `cp1-v2`; it can shape D9 |
| G11 | **The solver freeze (TU-4).** A declaration fixing the code pin, defaults, labels (none) and the comparison lane options | S to write; **L to reach** | §3.1 | the critical path |
| G12 | **HB-5 chain rows** at the freeze pin (TRAIN; hven warm/cold + IPOPT warm) | M (box: unknown, the smoke was 4 problems) | G11 | scope valve: may become a named gap |
| G13 | **Final TRAIN campaign** at the freeze pin: 4 lanes × 142 problems × 3 repetitions, serial, plus the extension leg | S effort; box ~3 h exclusive under option (i) of §2.15, plus the optional extension leg (estimate) | G10, G11 | |
| G14 | **CP-2 declaration filled and approved**, then the HOLDOUT campaign (4 lanes + the pre-change arm on both hven lanes; 18 or 60 problems) | S effort; box ~2-2.5 h exclusive under option (i) (estimate; TAXR213322 with m = 570,781 dominates); the pre-change arm's counter reading may co-run (same-engine comparison) | G7, G13, owner | read once |
| G15 | **CP-3 FINAL artifact**, review, publication; hven `docs/notes/data/` copy | S-M | G14 | an independent review of the artifact against `cp1-v2` before it is called published |
| G16 | **NOT PURSUED (D3: no licence).** **Knitro as a local lane** (only if D3 = yes): licence, TNLP-like callback adapter on the IPOPT pattern, options dump, referee wiring, `notices/` entry. Then Knitro joins the four lanes at the freeze, and the published-table anchor becomes context | M-L | owner (licence) | replaces "Knitro: named gap" with a measurement |
| G18 | **Calibration experiment** (§2.15 b): a declaration with the seeded sample and the acceptance thresholds, a co-run driver that mixes co-runners from the sample and interleaves arms, and a drift reader. Only after D15 | M (box ~1.5 h exclusive) | G2, G3, G5 | evidence for the proposed §7 amendment; not on M8's critical path under option (i) |
| G19 | **Status-sweep tiering change** (§2.15 a, phase 1): let external lanes co-run with the full budget honored and a solo re-run on `dnf_wall`; today they are always solo | S | G3 | declared harness event; optional, it only saves scheduling |
| G20 | **NOT PURSUED (D14: no HSL licence).** **IPOPT + MA57 arm** (only if D14 = yes): HSL licence, a second IPOPT build, the lane takes the build as a parameter | S-M | owner (licence) | sensitivity beside the `pardisomkl` headline |
| G17 | HB-3 deep-DNF F7 rows (brief exit criterion 7, not CP) | M (solo, deadline-bound) | G11 | listed so it is not forgotten; not on the comparison path |
| G21 | **[added 2026-12-11, D3] Mittelmann indirect leg** (`cp1-v3` §11): the `.nl` files from his AMPL sources (owner, AMPL Community Edition licence), an `.nl` problem source for the lanes (AMPL Solver Library, external install), the leg's table generator, then one run of the four lanes on the 47 instances at the M8.5 freeze (1,800 s ceiling, censored both sides) | M (box: unknown; up to 47 x 4 cells, large instances, 1,800 s ceiling) | owner (licence), G2, G11 | never merged into same-machine tables |

### 3.1 What pending solver work invalidates which rows, and the freeze rule

| pending change | what it moves | rows it invalidates |
|---|---|---|
| QP default flip: `QpOptions::converged_refinement` + `strict_row_certificate` ON (`docs/notes/2026-12-walk-degenerate-faces.md` §17, `2026-12-row-accuracy.md` §7; held for NLP-level losses and a phase 1) | the SQP walk's trajectory on every SQP label (TRAIN 547: 482 solved both ways, but cells move) | every `hven-sqp` row (all labels); the census baseline; any HOLDOUT `hven-sqp` row |
| Working-set independence test (`origin/qp-indep-design`, spike on `origin/qp-indep`; staged S0-S4) | walk trajectory, dependent-pin admissions | every `hven-sqp` row |
| Border-path redesign (`2026-12-qp-linear-algebra-cost.md` §10.6 / §11 item 3) or its interim padding rule | walk trajectory (declared) and wall | every `hven-sqp` row |
| Adaptive retained-analysis capacity (same note, §8.1; "numerics-neutral by construction") | wall only, if neutral as claimed | `hven-sqp` **wall** columns (the comparison currency), not statuses or counters |
| Phase 1 / anti-degeneracy (the walk note's precondition for the flip) | walk trajectory | every `hven-sqp` row |
| Any HB-5-driven warm-start default (M7-29, M7-30) | warm paths, and the IPM `mu` re-entry | chain rows; IPM rows only if the cold path changes |
| A change to hven's referee routine (`compute_declared_diagnostics_from_grad_lag`) | the `kkt_*` columns of **all four** lanes | reading B on every row, external lanes included |
| IPOPT / SNOPT / CUTEst / SIFDecode version change | that lane, or every lane | all rows of the affected lane(s) |

Inferred, not verified: the IPM lane does not use the QP walk, so the walk changes above leave
`hven-ipm` statuses and counters alone. They would still move the IPM lane's wall columns if a
shared linear-algebra path changed.

**Freeze rule (recommended; SUPERSEDED by `cp1-v3` §12: the freeze is the M8.5 freeze, tag `v0.2.1`).** The TU-4 freeze is declared only when **all** of these hold:
(1) no trajectory-changing SQP or QP work remains on the M8 list. Each item above is landed,
ruled out of M8, or moved to M9 with its own registration. (2) The census and replay are green at
the pin, and CI is green on all three lanes. (3) The G10 rehearsal has passed at a head no older
than the last landed trajectory change. (4) The referee routine has not changed since the
rehearsal. After the freeze, nothing lands on the comparison pin. Fixes go to `m8` but are not
compared. The HOLDOUT is read only after the final TRAIN campaign at that pin is committed.

**The scheduling consequence.** The comparison's date is the date the SQP walk work above closes.
If that is open-ended, the owner faces a choice (D12): freeze at a date and publish the SQP lane as
it stands, with its speed gap named; or hold the comparison until the walk redesign lands. Any
change landed after the HOLDOUT read cannot be held out again in M8.

---

## 4. Decisions (owner's or the settler's), each with a recommended answer

- **D1. Include `cutest-small-dense v1` (97 TRAIN / 42 HOLDOUT) in the comparison and the HOLDOUT
  read?** *Recommend yes.* It is pinned and split, and none of its HOLDOUT has been run (the guard
  refuses it). It triples the held-out sample, from 18 to 60. It needs G7's fetch and decode path
  and a CP-2 template amendment.
  **Owner: yes.**
- **D2. Wall ceilings.** *Recommend:* keep 600/300 s and the 600 s penalty for the headline (as
  ruled), declare 300 s for small-dense, and add the 3,600 s extension leg for headline `dnf_wall`
  cells as a sensitivity table.
  **Owner: recommendation stands.**
- **D3. Knitro.** (a) Named gap, as `cp1-v2` already says. (b) License Knitro and run it as a local
  fifth lane (G16). (c) Build a variable-dimension CUTEst set around the six exact Mittelmann
  names. *Recommend (b) if a licence on acceptable terms is available, otherwise (a).* Reject (c):
  Mittelmann's instances are AMPL ports at sizes we cannot verify without his `.nl` files, so the
  "overlap" would not be the same instance, and the IPOPT anchor (his 3.14.5 with unknown linear
  algebra against our 3.14.19 on `pardisomkl`) could not calibrate it honestly.
  **Owner: (a), no licence; plus an approved indirect Mittelmann leg on his exact 47 instances (`cp1-v3` §11); (c) stays rejected.**
- **D4. Repetitions for the wall currency.** *Recommend* median of 3 on successful cells only,
  counters and statuses byte-equal, a 10 % repeat rule (Dolan–Moré), failed cells run once.
  **Owner: recommendation stands.**
- **D5. Shift rows and the timer floor.** *Recommend* keeping 0.1 s as headline (ruled), adding
  1 s and 10 s sensitivity rows (10 s is Mittelmann's), and a 0.05 s timer-floor bucket in the
  time profile (Wächter–Biegler).
  **Owner: recommendation stands.**
- **D6. The literature's local-optimum exclusion.** *Recommend* printing it as a labelled
  sensitivity profile (eq. 38, 1e-1). It never moves a standing, and `cp1-v2` §3's "no exclusion"
  stays the headline rule.
  **Owner: recommendation stands.**
- **D7. Evaluation companion.** *Recommend* harness-counted model calls for every lane, with
  `eval_hess` broken out.
  **Owner: recommendation stands.**
- **D8. BIGBANK** (nonsmooth per GMS 2005, in our TRAIN). *Recommend* keeping it, flagging it, and
  printing the standings with and without it.
  **Owner: recommendation stands.**
- **D9. Which hven lane carries the band.** *Recommend* naming it in the store manifest after the
  G10 rehearsal and before the final rows. On today's evidence that is the IPM lane (M7 close §3),
  with the SQP lane's speed reported as a named gap (ACOPP118 28.7 s against 0.05 s).
  **SUPERSEDED. Owner: the band is an internal goal only; no lane carries it in the publication.**
- **D10. One campaign or two at the freeze.** *Recommend* TRAIN first, committed and checked, then
  the HOLDOUT campaign at the identical pin and box.
  **Owner: recommendation stands.**
- **D11. The CP-2 pre-registered reading.** No tuned default exists (TU-2 changed nothing).
  *Recommend* option (a) of §2.11: keep the older-pin arm, re-labelled "M8 solver changes
  generalize", with the brief's two conditions unchanged.
  **Owner: (a).**
- **D12. The freeze trigger.** *Recommend* the §3.1 freeze rule, and a dated decision: list the
  SQP walk items that must be in M8 (the flip and phase 1, and qp-indep only if its staged
  criteria pass by then). Everything else moves to M9 explicitly, so the freeze cannot drift.
  **Owner (as amended by the milestone split): before the M8.5 freeze: the QP default flip (M8 if clean by ~2026-12-18, else M8.5) and the working-set independence test (dense and sparse, M8.5); M9: the QP feasibility phase and the SQP QP-linear-algebra cost work. The recommended list (flip and phase 1) is SUPERSEDED.**
- **D13. Status of the brief and `cp1-v2`.** Both headers still say DRAFT. *Recommend* ratifying
  `cp1-v2` with this draft's additions as `cp1-v3` in one ruling, and merging it to `m8` before
  G10, so the rehearsal runs under the rule that will govern the final artifact.
  **Owner: recommendation stands (ratified as `cp1-v3`).**
- **D14. IPOPT's linear solver.** The local build has only `pardisomkl`; IPOPT's default MA27 and
  its usual MA57 come from HSL. *Recommend* keeping `pardisomkl` as the headline pairing (one shared
  kernel with hven), and adding an IPOPT+MA57 sensitivity arm if an HSL licence can be had (G20).
  **Owner: no HSL licence; no MA57 arm (G20 closed as not available).**
- **D15. Timing protocol for the published times.** (i) Fully serialized, about 5-5.5 h exclusive.
  (ii) A calibrated pinned co-run at width 4, about 3.5 h plus 1.5 h of calibration, and it needs
  the §7 amendment drafted in §2.15. *Recommend (i)* for M8. Run the calibration as evidence, and
  rule on the amendment separately, for M9b and later comparisons.
  **Owner: (i).**
- **D16. Metric split** (owner direction, recorded here for ratification). Isolated wall-clock is
  the cross-algorithm and cross-solver metric (performance profiles on time, plus solved counts).
  Evaluation counts are supporting data. Counters under co-run are for same-engine configuration
  comparisons only. *Recommend* recording it in `cp1-v3`, with the roadmap's "counters primary"
  line marked superseded for cross-solver use.
  **Owner: adopted** (with: no timing where run time is not needed for a comparison's goal).

---

## 5. Sources

- Dolan, E. D., Moré, J. J. (2002). Benchmarking optimization software with performance profiles.
  *Math. Program.* 91, 201-213. arXiv:cs/0102001v2. §2 definitions; §3 COPS protocol.
- Wächter, A., Biegler, L. T. (2006). On the implementation of an interior-point filter
  line-search algorithm for large-scale nonlinear programming. *Math. Program.* 106, 25-57
  (preprint 2004-03-19 read). §4, eq. (37)-(38), the KNITRO/LOQO comparison paragraphs.
- Gill, P. E., Murray, W., Saunders, M. A. (2005). SNOPT: An SQP algorithm for large-scale
  constrained optimization. *SIAM Review* 47(1), 99-131. §7, Fig. 3, Tables 2-3.
- Byrd, R. H., Nocedal, J., Waltz, R. A. (2005 preprint). KNITRO: an integrated package for
  nonlinear optimization. No comparison protocol; cited only as read.
- Artelys Knitro reference manual: callable-library API (solution-statistics getters) and user options (`numthreads`, `blas_numthreads`, `linsolver`, `linsolver_numthreads`, `feastol`/`opttol`), artelys.com/app/docs/knitro/3_referenceManual/, read 2026-12-11.
- Mittelmann, H. AMPL-NLP benchmark (page dated 7 Nov 2026) and the shifted-geometric-mean page,
  as transcribed in hven-bench `published/2026-11-13-mittelmann-nlp/`.
