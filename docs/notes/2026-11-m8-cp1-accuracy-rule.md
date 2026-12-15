# CP-1: the accuracy-matching and comparison rule

**Amended 2026-12-12: owner rule on closed-source results.** Closed-source lanes (SNOPT) are still run, but their rows, tables, timings and any value derived from them stay in the private bench repository; the published comparison covers the open-source solvers we run and results third parties have published, cited as theirs.

Date: 2026-12-11. Rule id: `cp1-v3`. Status: RATIFIED (owner, 2026-12-11) as the governing rule for the
published comparison (CP-3) and its held-out read (CP-2). Nothing here has been measured.

**Milestone split (owner decision, 2026-12-11, after the D1-D16 rulings).** M8 closes first and tags
`v0.2.0`. **M8.5** tags `v0.2.1` (no public API change allowed in it) and carries the comparison: the
working-set independence test, the comparison FREEZE, the TRAIN campaign, the single HOLDOUT read, the
Mittelmann leg and the tuning-holdout report. The roadmap's "published comparison" exit criterion
(M8 exit criteria 10 and 11) **moves from M8 to M8.5**. Wherever this rule says "M8" about the
comparison, the freeze or the HOLDOUT read, read "M8.5"; the reading's label "the M8 solver changes
generalize" stays as approved. Branch `cp1-v3`,
from `origin/m8`.

`cp1-v3` replaces `cp1-v2` (commit `4c98c694c` on branch `cp1`, readable in git history; it applied
the owner rulings of 2026-11-24, settler ledger C528). `cp1-v3` applies the owner decisions of
2026-12-11 on the comparison readiness note (`docs/notes/2026-12-m8-comparison-readiness.md`, §4,
decisions D1-D16) and adds the protocol that note drafted. Every change from `cp1-v2` is listed in
section 14 so that no definition moves silently. Where `cp1-v2` is kept unchanged, this file restates
it, so that one file governs.

Authority and inputs of record:

- M8 brief, `docs/notes/2026-11-m8-brief.md`: §2 CP-1, CP-2, CP-3; §3 exit criteria 10 and 11;
  HB-1, HB-4, HB-5; Q2 and Q3.
- Roadmap, `docs/notes/2026-08-26-roadmap-m6-m8-draft.md`: the published-comparison bullet and the
  2026-08-31 amendment ("natural tolerance is the bar, matched accuracy is context"; scope "second
  derivatives available"; M9b's set is a subset of M8's).
- The comparison readiness note (above): the protocol draft (§2), the gap list (§3), the decisions
  (§4) with the owner's answers recorded in its header.
- Harness referee, hven-bench `docs/lanes.md` ("the referee: what `kkt_*` means"): the four `kkt_*`
  columns are one quantity, computed by hven's own `compute_declared_diagnostics_from_grad_lag` at
  each lane's returned point, so a per-cell attained residual is comparable across lanes.
- TU-1 declaration, `docs/notes/data/2026-11-m8-tu/DECLARATION-TU-1.md`: the family table (section 9
  below).

## 1. What the rule is, in one paragraph

Every solver runs at its own natural tolerance, at its defaults. A cell is **solved** under two
readings, always printed together: the lane's own status (the headline) and a referee-checked reading
that also requires the returned point to pass one declared residual gate. Across solvers, and across
hven's two engines, the metric is the **isolated run time of the solve call**, taken serially, one
solve alone on the machine, plus solved counts. Iteration and factorization counts compare two
configurations of the *same* engine and are never ranked across algorithm classes. Harness-counted
evaluations are a supporting column. The published artifact shows relative performance (profiles,
shifted-mean ratios, paired wins and losses, solved counts); it carries no pass/fail band. The
reference objective for the objective-gap context is the pool minimum over rows that pass the primal
gate. Nothing is re-tuned, re-graded or re-defined after a HOLDOUT row is read.

## 2. The comparison set

- **Sets** (owner decision D1). All three pinned sets, both splits:

  | set | TRAIN | HOLDOUT | reference optimum | wall ceiling |
  |---|---|---|---|---|
  | `hs-27` v2 (+ HS071 bootstrap) | 22 | 6 | `f_star` per problem (R1) | 600 s |
  | `cutest-nlp-35` v2 | 23 | 12 | pool minimum (R2) | 300 s |
  | `cutest-small-dense v1` | 97 | 42 | pool minimum (R2) | 300 s (declared here; its pin declares none) |
  | total | 142 | 60 | | |

  Problem names and the split are those of the set pins and the seeded per-name hash split
  (hven-bench `schema/split.py`); they are copied from the pins, never typed.
- **Results are printed per set and per split, never only pooled**: 119 of the 202 problems have
  n < 100, and a pooled figure would be a small-problem figure.
- **Inclusion** is the pins' mechanical rules, already frozen. No problem is added or removed after
  any comparison row is read. A problem is excluded only for a pre-declared, solver-independent
  reason: it fails to decode, or fails the derivative check or the bridge oracle. Never because a
  solver failed it, because it is slow, or because of its residual.
- **Nonsmooth problems are kept and flagged** (D8). BIGBANK is nonsmooth by Gould-Orban-Toint /
  GMS 2005 §7.2 and is in TRAIN; it stays, is flagged, and every count and profile table is printed
  once more without it.
- **Hessian provenance**: `exact` on every problem. The scope is "second derivatives available".
- **M9b**: its like-for-like set must be a subset of this one.

## 3. Solvers, versions and option policy

- **Lanes.** `hven-ipm` and `hven-sqp` (hven's two engines, each at its shipped default, one lane
  per engine, named in the store manifest before any row is read); `ipopt` (3.14.19); `snopt`
  (7.7.7). Versions are stamped in every row.
- **Competitors at defaults.** A lane sets only what the harness needs: output routing, the
  iteration ceiling (raised so it cannot bind before the wall ceiling), the wall limit, and IPOPT's
  `linear_solver = pardisomkl`. Each lane's resolved options are dumped and digested
  (`options_digest`), and the artifact tabulates the tolerances it read from the dumps.
- **IPOPT's linear solver** (D14). The local IPOPT build has MKL Pardiso only (no HSL, no MUMPS);
  IPOPT's default MA27 and the usual MA57 are absent, and **no HSL licence is held, so there is no
  MA57 arm.** This is a disclosed limitation, printed in the headline beside Mittelmann's footnote
  that IPOPT "may" do better with other linear algebra. hven and IPOPT share the MKL Pardiso kernel,
  so their pairing compares algorithms over one kernel.
- **Knitro** (D3). No Knitro licence is held. Knitro is a **named gap** in the same-machine
  comparison. The only Knitro figures in M8 are Mittelmann's, in the separately labelled indirect
  table of section 11, which never enters a same-machine table.
- **No tuned arm.** TU-2 adopted no default and TU-3 shipped no label, so hven's comparison lanes are
  its shipped defaults at the freeze pin (section 12).
- **Tolerance comparability: report, do not convert.** Each solver stops on its own test; reading B
  (section 4.1) re-checks every claimed success with one referee. Nobody's tolerance is tightened or
  loosened to "match".

## 4. Definitions

### 4.1 Success, two readings

- **Reading A, own status (the headline).** `outcome == optimal` (hven-bench `schema/columns.py`
  `SUCCESS_OUTCOMES`), which buckets each lane's own success statuses (`kOptimal`/`kAcceptable` for
  hven, `Solve_Succeeded`/`Solved_To_Acceptable_Level` for IPOPT, `Optimal` for SNOPT).
  `infeasible`, `dnf_budget`, `dnf_wall` and `error` are failures. No tolerance re-grade.
- **Reading B, referee.** A row is solved under B iff it is solved under A and the referee gate of
  section 4.2 passes at its returned point. The objective is not part of B: a different local
  solution is not a failure (the multi-basin flag of section 4.4 counts those).
- **Every count, profile and mean is printed under both readings.** A reading that cannot be
  evaluated (a solved row whose referee scales are absent) is `UNOBSERVED`, never zero-filled.
- **Acceptable-level statuses.** The artifact additionally prints, per lane, the count of
  A-successes whose verbatim `status` is an acceptable-level status.
- **Natural tolerance is read, not typed.** Each lane's tolerance options are tabulated from the
  committed options dumps; the reader sees they are different quantities (SNOPT's are relative,
  hven's and the referee's absolute).

### 4.2 The referee gate

With `eps_ref = 1e-6`, per row:

- **x_scale** `= max(1, ||x||_inf)` at the returned point.
- **mult_scale** `= max(100, (||lambda||_1 + ||z||_1) / (m + n)) / 100` over the row and bound
  multipliers at the returned point (the IPOPT paper's `s_d`, `s_max = 100`).
- **Primal gate:** `max(kkt_primal_eq, kkt_primal_ineq) <= eps_ref * x_scale`.
- **Stationarity gate:** `kkt_stationarity <= eps_ref * mult_scale` and
  `kkt_complementarity <= eps_ref * mult_scale`.
- **Referee gate** = primal gate and stationarity gate. A row is **stationarity-certified** iff it
  passes the stationarity gate.

`x_scale` and `mult_scale` are measured by the harness from the lane's own returned point (columns
`ref_x_norm_inf`, `ref_mult_scale`, hven-bench schema event of 2026-11-24). A row without them has no
referee reading: `UNOBSERVED`.

### 4.3 Context columns

- `kkt_max` = max of the four referee residuals, `UNOBSERVED-NULL` where null.
- `feas_rel = max(kkt_primal_eq, kkt_primal_ineq) / x_scale`,
  `stat_rel = max(kkt_stationarity, kkt_complementarity) / mult_scale`.
- `gap = (f - f_ref) / max(1, |f_ref|)`, signed; positive is worse than the reference.
- Context columns never move a cell between solved and unsolved and never enter a mean, profile or
  rate.

### 4.4 The reference objective: pool minimum

Per problem, from the frozen store only. Every cell prints which tier supplied its reference.

- **R1: the pinned published optimum** (`f_star` in the set pin; hs-27 has one).
- **R2: the pool minimum.** Otherwise the minimum objective over the problem's rows, across all lanes
  in the store (in the published artifact, the published lanes only; amended 2026-12-12), that are solved under reading A and pass the primal gate. A flag
  `ref_stationarity_certified` says whether the supplying row also passes the stationarity gate (ties
  broken in favour of a certified row).
- **R4: none.** No row passes: the gap is `UNOBSERVED`.

Part of the definition: the reference may be supplied by the lane it grades (it reads "how far from
the best feasible answer anyone at this pin returned", not "the global optimum"); a pool relative
spread above `1e-5` sets `multi_basin = 1` (counted, never re-graded); a pool row below an R1 `f_star`
by more than `eps_ref` relative sets `ref_beaten = 1` and is listed; the reference is a function of the
store's bytes only. Signed gap bins are split, never folded: `gap < -1e-6`, `|gap| <= 1e-6`,
`1e-6 < gap <= 1e-3`, `gap > 1e-3`.

### 4.5 Literature-convention sensitivity profile (D6)

Alongside the headline profiles, one set of profiles drops the problems that fail Wächter-Biegler's
eq. (38) test (objectives differ by more than `1e-1` relative among the lanes that succeeded),
labelled "IPOPT-paper convention". It is context only. Section 7's "no exclusion" stays the headline
rule.

### 4.6 The calibration grid's absent cell

Carried from `cp1-v2` §2.5 without change of substance: the absent cell (an external solver on a
problem outside the F7 family) was filled at the M7 H4 external run and is completed by CP-2 and
CP-3 on the HOLDOUT rows, with the matched-accuracy reading supplied by sections 4.2-4.4. A cell that
cannot be filled is `UNOBSERVED` with its reason, never borrowed from F7. "Report, do not convert"
holds.

## 5. Metrics: which metric answers which question (D16)

| question | metric | instrument |
|---|---|---|
| hven against IPOPT or SNOPT; hven's SQP engine against its IPM engine (different algorithms) | **isolated run time of the solve call** (`solve_wall_s`) plus solved counts | serial, one solve alone on the machine (section 6) |
| two configurations of the *same* hven engine (default against an option; the frozen pin against an older pin, section 10) | counters: iterations, factorizations, evaluations, QP minors | deterministic columns at one thread; may co-run under CLAUDE.md §7 |

- **Timing is taken only where a comparison's goal needs run time.** Same-engine configuration
  comparisons do not take timing.
- **Run time.** `solve_wall_s`: wall time around the one call that solves, measured identically in
  every lane. Process start, library initialisation, problem load and the referee are outside it.
  Whole-process `wall_s` stays informational.
- **Shifted geometric mean** `exp(mean(ln(max(1, t + shift)))) - shift`, headline shift `0.1 s`,
  sensitivity rows at `1 s` and `10 s` (10 s is Mittelmann's convention) (D5). It is printed per lane
  and as a ratio to each external lane, on the full set (failures charged the penalty) and on the
  commonly solved subset of each pair.
- **Penalty.** One uniform declared absolute penalty: a failed cell (under the reading being
  printed) is charged **600 s**, on every problem and every lane. Never "the maximum budget over
  configs".
- **Performance profiles** (Dolan-Moré), **pairwise only**: one per (hven default lane, external
  lane), never two hven lanes together, never "best of hven". Drawn on `solve_wall_s`.
- **Timer floor** (D5). Problems where every lane solved in under 0.05 s go into a separate "fast"
  bucket of the time profile (Wächter-Biegler). They stay in the counts and in the shifted means.
- **Paired wins and losses**, per (hven lane, external lane): problems where the hven lane is faster,
  slower or tied, and solved-by-only-one counts. A difference of two problems or fewer between the
  win and loss counts is a tie and is never reported as a lead.
- **Repetitions** (D4). Each *solved* cell's `solve_wall_s` is the **median of 3** serial solves.
  Statuses and counters must agree byte for byte across the three; a disagreement is reported. If the
  spread (max - min over the median) exceeds 10 %, the cell is re-run once more, alone, as a fresh
  set of three (Dolan-Moré). Failed cells run once; their time never enters a mean or a profile.
- **Supporting columns: evaluation counts** (D7). Harness-counted model calls for every lane (the
  model-side counters `harness_eval_f`, `harness_eval_g`, `harness_eval_jac`, `harness_eval_hess`,
  which see every call), never each solver's self-report: IPOPT's own count omits its scaling pass,
  and SNOPT has one combined user call. `eval_hess` is printed separately so SNOPT's zero is visible
  and not read as a win. Evaluation counts support the time comparison; they never replace it and are
  never ranked.
- **Native iteration counts** are printed per lane as each solver's own count and are never ranked
  across solvers or across hven's engines. Factorizations and linear solves are exposed only by hven
  and are hven diagnostics.
- **Counts per lane, set, split and class:** solved under A, under B, under both; acceptable-level;
  false-infeasibility (section 7); errors by name.

## 6. Time limits, hardware and serialization

- **The wall ceiling is the only binding budget.** HS 600 s, CUTEst-NLP 300 s, small-dense 300 s
  (D2). Iteration ceilings are raised so they cannot bind first; the artifact lists each lane's
  resolved ceiling, and a cell that ends on an iteration ceiling anyway is reported by name.
- **Extension leg** (D2). Every (problem, lane) cell that ends `dnf_wall` in the headline is re-run
  alone once at 3,600 s and reported as a sensitivity table. It changes no headline figure.
- **Fully serialized timing** (D15). One box, one solve at a time, alone on the machine
  (`box-lane --exclusive`), `MKL_NUM_THREADS=1` and `OMP_NUM_THREADS=1` in every child. No co-run row
  enters the comparison. A co-run may be used for a rehearsal's statuses only.
- **System-state preflight**, recorded in the provenance block and fail-closed: CPU governor and
  frequency-boost state, load average, no other solver process on the box (lock ancestry checked),
  the same kernel and microcode across the campaign.
- **Threading and linear algebra.** One thread per solve, every solver: hven with `threads = 1` on
  MKL's sequential layer; IPOPT on MKL's threaded layer pinned to one thread; SNOPT single-threaded by
  construction (LUSOL). The MKL layer asymmetry between hven and IPOPT is disclosed, and closed if the
  four-lane build provides IPOPT a sequential-layer link. Single-threaded is a choice, and the
  artifact says so (Mittelmann runs default threading on a 12-core machine).
- The box (CPU, cores, kernel) is stamped in every row.

## 7. Failures, infeasibility, local optima, errors

- Every non-success counts as a failure at the 600 s penalty under both readings.
- **Infeasibility claims.** A lane's `infeasible` is a failure; no pinned problem is known to be
  infeasible. hven's non-certified `kInfeasible` (`sqp_infeasibility_certified = 0`) is reported as
  making no claim about the model. A **false-infeasibility count** is printed per lane.
- **Unbounded**: none expected; a lane reporting one is listed by name.
- **Local optima** are not failures under A or B; they are counted through `multi_basin` and the gap
  bins, and shown in the section 4.5 sensitivity profile.
- **Errors** (crash, NaN, harness error rows) are failures, listed by name, never dropped. A campaign
  whose error rows exceed a declared fraction refuses to produce an artifact (fail closed).
- **Success rows resolved before publishing.** Every row solved under A that fails the referee gate
  (known cases: DALLASM on the IPOPT lane; HS25 at a non-reference objective; any closed-source-lane cases held privately) is listed
  with its residual and gap, and the external multiplier mapping or the row is resolved before the
  comparison is signed.

The rule forbids: re-grading any cell on the context columns; excluding a cell because its residual is
loose; using the gap to rank; shifting a lane's options to "match accuracy"; mixing the referee's
residual with a lane's self-reported one in one column; silently dropping an absent value; ranking
native iteration counts across solvers; any "best of hven" entry; re-tuning, re-labelling or
re-defaulting on anything a HOLDOUT read shows.

## 8. What is reported about hven's own configurations

- **Headline**: both hven default lanes (IPM; SQP with exact Hessian), each paired against IPOPT and
  SNOPT (amended 2026-12-12: the SNOPT pairing is internal only). The artifact presents relative performance; it names no lane as hven's representative and
  states no pass/fail band (D9).
- **Secondary, labelled context**: `sqp-qn` (damped L-BFGS, no `eval_hess`) beside SNOPT, which also
  runs without a Hessian; internal only since 2026-12-12 (it carries SNOPT rows). Not a "beat SNOPT" claim (the first-order mode is M9). The QP-mode labels
  go in an appendix table with counts only.
- **Engine complementarity** (the union of what the two engines solve) is printed as a count, with
  the note that no engine switching ships. It never enters a profile.
- **Classes** (section 9) are printed as a per-class solved-count table for every lane.

### 8.1 Internal goals (not published)

The "within 2x of IPOPT" speed band (coverage at least IPOPT's and a shifted-mean run time at most
2.0 times IPOPT's, on the full and commonly solved sets, under both readings) and the class-outlier
test of section 9 are **internal goals only** (D9). The generator may compute them into a separate
internal file for the owner; they are not part of the published artifact and nothing in the published
artifact is framed around them.

## 9. Classes

Classes are the label clusters of the TU-1 declaration (CUTE classification code plus size,
predicates in hven-bench `tu/clusters.py`), applied to every problem of the comparison set:

| class | predicate |
|---|---|
| K1 network | constraint type N (CLASSF `C = N`) |
| K2 quadratic objective, general constraints | `O = Q` and `C = O` |
| K3 constraint-dominant | `m > n` |
| K4 large | `n >= 500` |
| K5 sum-of-squares objective | `O = S` |

A problem may belong to several classes; one in none belongs to `other`. The table is fixed here and is
not re-cut after rows are seen. The internal class-outlier test (section 8.1): the hven lane's solved
count in a class is below every external lane's by two or more problems.

## 10. The HOLDOUT, read exactly once

- **Gate.** A filled CP-2 declaration (template:
  `docs/notes/2026-11-m8-cp2-holdout-declaration.TEMPLATE.md`), committed, and approved by the owner
  for that declaration only (G-HOLDOUT, brief Q3). It names the freeze commit, the older-pin commit,
  the harness commit and the cell list (by sha256 of the list copied from the split pin). The harness
  admits a HOLDOUT cell only through that committed declaration, once (hven-bench's approved-run
  path); without one, every runner refuses.
- **Size** (D1): 60 problems (6 HS + 12 CUTEst-NLP + 42 small-dense).
- **Order** (D10). TRAIN campaign first, HOLDOUT campaign second, at one pin, box, set of binaries,
  ceilings and protocol. The TRAIN rows are taken, checked by the generator in dry-run mode (referee
  resolution, error rows, build sha) and committed before the HOLDOUT campaign starts, so an
  infrastructure failure in the TRAIN half cannot burn the HOLDOUT. The template's "one campaign" is
  one campaign for the HOLDOUT cells.
- **The pre-registered reading is "the M8 solver changes generalize"** (D11). TU-2 adopted nothing, so
  no tuned default exists; the defaults moved after TU-1 for other reasons, each chosen on TRAIN. The
  reading compares each hven engine at the M8.5 freeze commit (tag `v0.2.1`) against the same engine at the TU-1
  declaration's pin (`0ee37c2c`), with the brief's two conditions unchanged: on HOLDOUT, the frozen
  pin (1) loses no cell the older pin solves, and (2) does not worsen the HOLDOUT shifted geometric
  mean of the declared primary counter by more than 10 %. It is a same-engine comparison, so its
  metric is a counter (section 5), not time.
- **Consequence.** If the verdict is "does not generalize": the frozen defaults ship, the verdict is
  printed in the comparison artifact, no generalization claim is made, and nothing is re-tuned. If it
  is "generalizes", the artifact says so, one verdict per hven engine, for the whole configuration.
- **Disclosure.** HOLDOUT-only numbers are printed beside the full-set numbers, labelled "held-out
  instances", with this disclosure: the hash split puts sibling problems on both sides (STEENBRF
  against STEENBR*, TAXR* against TAX*, ACOP* variants, ZAMB2-n, READING7, DALLASL, NET2, and the
  small-dense set's siblings as its pin lists them); the HS models are copied from hven's own test
  battery; M7 and M8 targeted TRAIN cells by name while the competitors run at defaults. Held-out
  instances are not independent instances.
- **Spent afterwards.** M9b needs a fresh holdout from a new set version.

## 11. The indirect comparison against Mittelmann's AMPL-NLP table

A separate, clearly labelled leg, approved by the owner on 2026-12-11 (D3). It places hven relative
to the solvers of Mittelmann's published table, Knitro among them, **indirectly**: through the
solvers that are both in his table and run locally.

- **Instances: exactly his 47**, as listed in his table of 7 Nov 2026 (transcribed and two-pass
  verified in hven-bench `published/2026-11-13-mittelmann-nlp/`). Each `.nl` file is generated from
  his published AMPL source (`plato.asu.edu/ftp/ampl-nlp-source/`) with the AMPL executable under the
  owner's Community Edition licence. The sha256 of every source and every generated `.nl` is
  committed, with the AMPL version and the exact command. Approximating his instances by CUTEst names
  or by hand-restating models is rejected: it would not be the same instance, and the anchor could not
  calibrate it.
- **Lanes**: `hven-ipm`, `hven-sqp`, IPOPT and SNOPT (our SNOPT rows internal only; amended 2026-12-12), at the freeze pin, built and run exactly as in
  the same-machine comparison (sections 3, 5, 6), with one difference: the wall ceiling is **1,800 s**
  per cell (owner ruling 2026-12-11). His limit is 2 h, so the leg is **censored at 1,800 s on both
  sides**: any of his times above 1,800 s and any of ours that end at the ceiling are reported as
  censored at 1,800 s in the placement tables, with his original value (time or failure code) shown
  alongside. The censoring is stated in the leg's heading.
- **Anchors**: IPOPT and SNOPT appear in both tables. Amended 2026-12-12: the published leg anchors on
  IPOPT only, since a SNOPT anchor needs our own SNOPT times; the SNOPT-anchored placement is internal. For each anchor `a` and each column `s` of his
  table, the indirect ratio is

  `(our hven lane / our a) x (his a / his s)`,

  computed on shifted geometric means in his convention (shift 10 s, failures and censored cells charged 1,800 s; his page does not state how he charges failures, which is disclosed). Per-problem ratios are
  printed only where both of the anchor's times are at least 1 s (his cells are whole seconds). The
  IPOPT-anchored and the SNOPT-anchored placements are printed side by side; their disagreement is the
  stated uncertainty of the indirect placement, never averaged away.
- **Tables**: (M1) his table, transcribed verbatim with his codes (`t`, `m`, `i`, and `f`, which his
  page does not define); (M2) our four lanes on the same 47 instances: statuses, run times, solved
  counts under A, reading B where the referee can evaluate the model; (M3) the anchor table: his and
  our anchor times per problem and the per-anchor ratio; (M4) the indirect placement of each hven lane
  against each of his columns, per anchor.
- **Never merged.** No M-table figure enters a same-machine table, profile, count or verdict, and no
  same-machine figure is printed in an M-table. The leg's heading says "indirect comparison" and every
  M-table repeats it.
- **Caveats printed with the leg**: different hardware (his AMD Ryzen 9 5900X, 12 cores; ours as
  stamped) and threading (his solvers at default threading; ours at one thread); different versions
  (his IPOPT 3.14.5 and SNOPT 7.7 against our 3.14.19 and 7.7.7); IPOPT's linear solver (his not
  stated; ours MKL Pardiso, D14); his tolerances and solved criterion are not stated; his `f` code is
  not defined; his solved row disagrees with his numeric cells for three solvers (transcribed as
  printed). The anchors absorb machine speed only as far as the anchor solver's speed scales like the
  others' between the two machines, which is an assumption and is said to be one.
- **Not held out, not tuned on.** The 47 instances are outside the pinned sets; no hven development
  may read their results. Before the freeze, only a harness smoke on a declared subset (statuses
  only, logged) is allowed. The leg's rows are taken once, at the freeze pin, after the TRAIN campaign.
- **Prerequisites** (none exists today): the `.nl` files (owner, AMPL licence); an `.nl` problem source
  for the lanes (the AMPL Solver Library, installed externally, never vendored; its licence read when
  it is adopted); the leg's table generator in hven-bench.

## 12. The comparison freeze (M8.5, tag `v0.2.1`) and what invalidates rows (D12, as amended)

The comparison is frozen at the **M8.5 freeze** (the commit tagged `v0.2.1`). This is the TU-4 freeze
of the M8 brief, moved to M8.5 by the milestone split. **Freeze list:** the QP default flip (in M8 if
its evidence is clean by about 2026-12-18, otherwise in M8.5) and the working-set independence test,
dense reference and sparse path (M8.5). The flip lands on its own evidence without the QP feasibility
phase (owner, 2026-12-11; the fallback walk is removed in M8 instead).

**What is before the freeze, and what moved to M9** (owner decisions 2026-12-11):

| pending change | decision | what it moves |
|---|---|---|
| QP default flip: `QpOptions::converged_refinement` + `strict_row_certificate` ON | **before the freeze: M8 if clean by ~2026-12-18, else M8.5** | the SQP walk's trajectory on every SQP label |
| Working-set independence test, dense reference and sparse path | **before the freeze, in M8.5** | walk trajectory, dependent-pin admissions |
| QP feasibility phase (phase 1 / anti-degeneracy) | **moved to M9** (with the first-order mode) | walk trajectory |
| SQP QP-linear-algebra cost work (border-path redesign or interim padding rule; adaptive retained-analysis capacity) | **moved to M9** | walk trajectory and wall |

**Freeze rule.** The M8.5 freeze is declared only when all of these hold:

1. the two freeze-list items above have landed, each as a declared event with its own evidence, or
   the owner has ruled one out in writing; no other trajectory-changing SQP, QP or IPM work is on the
   M8.5 list (M8.5 allows no public API change);
2. the census and replay are green at the pin, and CI is green on all three platform lanes;
3. a four-lane TRAIN rehearsal has passed at a head no older than the last landed trajectory change;
4. the referee routine has not changed since that rehearsal.

The freeze declaration fixes the hven commit, the defaults, the labels (none), each lane's options,
the harness commit and the set pins. The freeze commit is tagged `v0.2.1`. After the freeze, nothing lands on the comparison pin: fixes
go to the working branch and are not compared. The HOLDOUT is read only after the final TRAIN campaign
at that pin is committed. Any change landed after the HOLDOUT read cannot be held out again.

**Invalidation table.** A change of the left column after rows are taken invalidates the rows on the
right; they are re-taken at the new pin, or the comparison stays at the old pin.

| change | rows it invalidates |
|---|---|
| QP default flip (freeze list) | every `hven-sqp` row, all labels; the census baseline; any `hven-sqp` rehearsal row |
| Working-set independence test (freeze list) | every `hven-sqp` row |
| QP feasibility phase (M9) | none in M8; if it lands on the comparison pin anyway, every `hven-sqp` row |
| SQP QP-linear-algebra cost work (M9) | none in M8; if it lands on the comparison pin anyway, every `hven-sqp` row, or `hven-sqp` run-time columns only if declared numerics-neutral with proof |
| a warm-start default change driven by the sequenced-workload rows | chain rows; `hven-ipm` rows only if the cold path changes |
| any change to hven's referee routine (`compute_declared_diagnostics_from_grad_lag`) | reading B on every row of all four lanes |
| a shared linear-algebra change in hven | run-time columns of both hven lanes; statuses and counters too unless proven neutral |
| IPOPT, SNOPT, CUTEst or SIFDecode version change | every row of the affected lane(s) |
| harness lane-source change touching what a lane passes to its solver | every row of that lane |
| box, kernel, microcode or BIOS power-setting change | every run-time column (statuses and counters stand) |

Inferred, not verified: the IPM lane does not use the QP walk, so the walk changes leave `hven-ipm`
statuses and counters alone.

## 13. Provenance and publication

- Every CSV carries the provenance block: toolchain, host, CPU, kernel, date, hven sha, harness sha,
  lane binary sha256, IPOPT/SNOPT/CUTEst/SIFDecode versions, set pins and digests, options digests,
  the protocol (serial, repetitions, preflight), and the rule id `cp1-v3` with its parameters.
- **FINAL-mode refusals** in the generator: a dirty harness, mixed pins, untracked inputs, and a CP-2
  declaration not committed at its stated sha (checked with `git cat-file`, not a text match).
- **One store manifest** names every input CSV by sha256. The artifact is regenerable from the
  committed rows.
- The artifact directory is committed to hven-bench; a copy of the artifact and its store manifest goes
  into `docs/notes/data/` in hven. Amended 2026-12-12: SNOPT rows stay in the private bench repository
  and enter neither the published artifact nor hven's tree (previously: quoted only from committed
  harness rows).
- **Sequenced workloads** (HB-5) are a separate section from the cold comparison: rows taken once at
  the freeze pin, TRAIN only, not in the HOLDOUT read. If they run long, the cold comparison ships
  alone with the sequenced claim as a named gap.

## 14. Changes from `cp1-v2`

| item | `cp1-v2` | `cp1-v3` |
|---|---|---|
| status | DRAFT | the governing rule |
| sets | HS and CUTEst-NLP; HOLDOUT 18 | all three pinned sets incl. `cutest-small-dense v1`; HOLDOUT 60 (D1) |
| small-dense ceiling | — | 300 s (D2) |
| extension leg | — | `dnf_wall` cells re-run alone at 3,600 s, sensitivity only (D2) |
| band | published standing (2.0x IPOPT + coverage) | internal goal only; artifact shows relative performance (D9) |
| class robustness standing | published standing | per-class counts published; outlier test internal (D9) |
| metric split | wall currency for cross-solver standing | run time across algorithms and solvers; counters for same-engine configurations; no timing where not needed (D16) |
| timing protocol | serial | fully serialized, preflight, median of 3 on solved cells, 10 % re-run rule (D4, D15) |
| shifts | 0.1 s, 1 s | 0.1 s, 1 s, 10 s; 0.05 s timer-floor bucket (D5) |
| eq. (38) | — | labelled sensitivity profile (D6) |
| evaluations | lanes' own sums | harness-counted per lane, `eval_hess` separate, supporting only (D7) |
| BIGBANK | — | kept, flagged, tables also printed without it (D8) |
| HOLDOUT order | one campaign | TRAIN campaign committed first, then HOLDOUT, one pin (D10) |
| HOLDOUT reading | tuned defaults generalize | the M8 solver changes generalize (older-pin arm), conditions unchanged (D11) |
| Knitro | named gap | named gap in the same-machine comparison; Mittelmann indirect leg added (D3) |
| IPOPT linear solver | disclosed | disclosed; no MA57 arm, no HSL licence (D14) |
| freeze | — | freeze rule and invalidation table (D12) |

`cp1-v2` §2-§6 definitions not listed above are unchanged in substance.

## 15. Inheritance by M9b

M9b inherits `cp1-v3` by reference: the same two readings, referee gate, pool-minimum reference (the
M8 frozen reference, never recomputed from M9b's rows), metric split and penalty. M9b adds columns,
never redefines one; changing a definition above, `eps_ref`, a shift or the penalty is a declared event
with a new rule id (`cp1-v4`), and M8's artifact stays readable under `cp1-v3`. M9b needs its own fresh
holdout.

## 16. What the artifact generator does with it

hven-bench's CP-3 generator implements the above: the headline with the handicap and limitation
disclosures, both readings, the shifted means at 0.1, 1 and 10 s, the timer-floor bucket, the paired
tables, the pairwise profiles, the eq. (38) sensitivity profile, the per-class counts, the BIGBANK
with/without tables, the false-infeasibility counts, the harness-counted evaluation columns, the
held-out section with the generalization reading, the context table with split gap bins, the
extension-leg table, and a header with `cp1-v3` and its parameters. The internal goals of section 8.1
go to a separate internal file. The Mittelmann leg's tables are produced by a separate generator and
never by the same-machine one. Its self-tests pin each branch with hand-computed fixtures.
