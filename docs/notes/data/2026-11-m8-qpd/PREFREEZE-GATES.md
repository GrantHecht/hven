# QPD pre-freeze gates: frozen constants and readings rules

Design: `.superpowers/qpd-design-v3.1-2026-11-25.md` (accepted, C574), section 7.2. This file freezes every constant,
threshold, sample, pooling rule and decision rule of the six pre-freeze gates. It is committed before the first reading
it governs, and it is never edited after a reading. A later correction goes into a successor file
(`PREFREEZE-GATES-r2.md`) that names the reading it follows. Each reading goes under `readings/`, with the commit that
produced it.

## 0. Base, binaries, harness, protocol

- **R:** QPC's frozen code head f0ba4e1010000 (`f0ba4e101d33826758f1cefb1d41b0a64f228ff7`; freeze commit ff371b35e,
  C584). The pristine lane is built from it with the pin recipe (`scripts/i19_build_install.sh`: Release, no
  tests/bench, no LTO, MKL sequential, clang).
- **D (diagnostic base):** branch `qpd` = ff371b35e plus cherry-picks of the pdiv diagnostic commits a70c79e34,
  1b3b5e06d, c3b4b8f1d, 964ea80ec and 10f0b4699, plus fd8fb73f7 (the HR line). Every line is env-gated and inert
  without `HVEN_PDIV_*`. These diagnostic commits are local and never pushed.
- **D-CANON, D-DEP:** D plus the diagnostic CANON simulator (G3/G4) and the P-DEP2 probe (G5). They are separate
  local diagnostic branches, never pushed. Their computations are side readings on R's path and never feed back into
  a decision, except the G3 tie-break mode (G3.7).
- **Harnesses:**
  - The 26 pdiv cells run on the i19 harness at 56fa03f (worktree `hven-bench-qpdr-i19`), as pdiv ran them
    (`tools/tasks_pdiv26.tsv`, the pdiv `tasks_r4.tsv` verbatim).
  - Census-member cells and evaluation rows run on the ens harness at 27c0268 (worktree `hven-bench-qpdr`, the
    census and QPC harness).
- **Protocol (CLAUDE.md section 7):**
  - Every solver run goes through `box-lane`, with one process per pinned physical core of the lane, SMT siblings
    idle and MKL_NUM_THREADS=1.
  - Only counters, statuses and diagnostic lines are read. Wall-clock is informational and never asserted.
  - A wall-truncated (dnf_wall / timeout) row is a candidate; it is re-run alone (`box-lane --exclusive`) before it
    counts.
- **Census (read-only):** `/home/ghecht/Projects/hven-bench-ens/.scratch/census-m8/store` (members 0..5 = the
  selection seeds).
- **C582(3) marking.** Each reading below is marked:
  - **GATE-DEPENDENT** when it is conditioned on the walk's terminal certificate gate (kOptimal certification,
    CANON's re-gate);
  - **PATH-DEPENDENT** when it is taken on R's path only.
  Readings of either kind are re-checked at QPC-S's head before QPD freezes.

## G1. Calibration re-run at QPC's head (design 7.2.1)

1. **Run:** `tools/tasks_pdiv26.tsv` (26 cells × {H0, P, X1, X2} = 104 rows, pdiv budgets) on D's i19 lane, with
   all diagnostic lines on (`HVEN_PDIV_LOG`, `HVEN_PDIV_VEC`; X1/X2 via `HVEN_PDIV_X0_SEED`), using
   `tools/runcells2.py`. Output: run `r6`.
2. **Reproduction control (exact, else the calibration reading is VOID).** A row's fields are every `key=value` line
   of the cell's row output except `hven_pin_sha`, compared as strings.
   - **C-1:** each H0 and P row of r6 equals the row of R's i19 lane on the same task, run without diagnostic env
     (run `r6R`). This covers 52 rows.
   - **C-2:** each X1 and X2 row of r6 equals the row of D on the same task with only `HVEN_PDIV_X0_SEED` set (no
     log and no vec; run `r6S`). This covers 52 rows.
3. **Readers:** `tools/band.py r6` and `tools/calib_extra.py r6` (committed versions), on the `*__H0.diag` files.
   - Grids: κ_H 10^(e/4), e = −20..8. η 10^(x/4), x = −32..−4. δ_m/otol 10^(x/4), x = −24..8. η_d 10^(x/4),
     x = −32..−4. τ_d 10^(x/2), x = −40..−8.
   - Rule picks: band.py's printed rule picks for κ_H, η and δ_m. calib_extra.py's for η_d and τ_d (minimum mass,
     ties nearest the provisional value).
4. **Stand-or-rederive (κ_H 3.16e-4, η 1.78e-6, δ_m 3.16e-4·otol).** The provisional value stands iff both hold:
   - the new rule pick is the provisional grid point or one of its two neighbours (one grid step, 10^(±1/4));
   - the provisional value's edge mass under the new reading is ≤ 1.5 × the grid minimum of that mass. For κ_H this
     is the runner-up mass; for η and δ_m it is the mass band.py prints.

   Otherwise the new rule pick is adopted. η is read at the κ_H that results from this rule. band.py computes η at
   its own κ_H pick; if κ_H stands at a different grid point, η is re-read at the standing κ_H.
5. **R1b:** IN iff band.py's PRIMARY near-tie count is ≥ 0.5% of drops. Otherwise it is registered.
6. **η_d and τ_d** are the calib_extra.py rule picks (derived; no stand rule).
7. **κ_A is not derived here** (G2).
8. **Marking:** PATH-DEPENDENT.

## G2. Frozen for G-CANON before its reading (design 7.2.2, N3)

- **κ_A = 3.16e-4.** An inequality row j is in A iff b_j − a_j·x\* ≤ κ_A·ftol·s_j, with
  s_j = max(1, |b_j|, ‖a_j‖₁·‖x\*‖∞). Equalities are always in A. Bounds are in A only where x\*_i equals the bound
  exactly.
- **τ_sgn:** the frozen terminal gate's own sign allowance, read through the gate function.
  - At f0ba4e101 the sign check is `detail::dual_signs_hold(worst_wrong_sign(...), sign_scale, opts)`, i.e.
    wrong_sign ≤ `opts.optimality_tol * sign_scale`, with `worst_wrong_sign` unweighted per member.
  - So τ_sgn,k = `opts.optimality_tol * sign_scale` for every sign-constrained member (working inequality rows,
    lower and upper pins), with sign_scale as computed at the gate's own call site for that exit.
  - Equality rows and kFixed pins are not sign-constrained, so they carry no floor.
  - The simulator obtains the allowance by calling the gate's function (or the same expression at the same site);
    it is never re-typed as a constant.
- **Rank rule:** τ_rank = 1e-7 (= kRankNullTol) on the unpivoted keyed-order Householder QR of the row-equilibrated
  M_A. Column h is dependent iff |R_hh| ≤ τ_rank·max_{j<h}|R_jj|. The first column is independent iff it is
  nonzero.
- **Other constants:** δ_m and η take G1's resulting values, or the provisional ones if G1 is VOID.
  kCanonMaxNull = 64. kCanonWork = 4e8 is reported only (the diagnostic simulator is uncapped).
- These are read **once**. P-CANON2's κ_A valley is reported afterwards and never applied this round.

## G3. G-CANON (design 7.2.3; hard pre-implementation gate)

1. **Runs:**
   - The 26 pdiv cells × {H0, P, X1, X2} on D-CANON's i19 lane (`tools/tasks_pdiv26.tsv`; diagnostic lines on).
   - **Control:** H0 and P rows equal G1's r6R rows; X1 and X2 rows equal r6S rows. Rows are compared exactly as in
     G1.2. A mismatch makes G3 VOID; it is reported and nothing is read.
2. **Pairs:** (cell, H0) against (cell, V) for V ∈ {P, X1, X2}, giving 78 pairs.
3. **Classifier:** `tools/canon_classify.py` at this commit.
   - The first QP-level split is the first V-record index k at which status, wi/wb, tr or dimension differ, or a
     sequence ends.
   - A pair is PRIMAL-DEGENERATE iff at k both statuses are kOptimal, the dimensions agree,
     ‖x_A − x_B‖∞/max(1, ‖x_A‖∞) ≤ 1e-12 and |pred_A − pred_B| ≤ 1e-10·max(1, |pred_A|).
4. **Minimum count: 6.** If fewer than 6 pairs are re-identified, extend:
   - Source: the STAB-E cells (G6.2) outside the 26, in ascending (problem, corpus, base) order.
   - For each cell, the five selection-seed pairs (member 0 against member s, s = 1..5, census labels) are run on
     D-CANON's ens lane and classified, all five per cell.
   - Extension stops at the first cell after which the count is ≥ 6, or when the source is exhausted.
   - Below 6 after extension: G-CANON is INCONCLUSIVE. CANON is not implemented this round (registered), and the
     outcome goes to the settler.
5. **Simulator:** design section 2.6.2 steps 1–7, computed on the walk's own (x\*, λ_W, W\*) at every certified
   kOptimal exit and never fed back.
   - It produces both exports, S_v (support only) and S_c (S_v extended in key order by the independent A-members,
     all exact pins included), with their multipliers λ_S.
   - The step 7 re-gate calls the frozen terminal gate's functions on (x\*, λ_S, export).
   - A step 7 refusal, an internal failure or a size skip (d > kCanonMaxNull) is a FALLBACK.
   - A step 2 skip (A = W\*) exports W\* with λ_W.
6. **Agreement of a pair, for one export kind, at the split solve k.** The pair agrees iff:
   - neither side is a FALLBACK;
   - the export sets are identical (row keys, and pin keys with their sides);
   - max over exported members of |λ_A − λ_B| ≤ 1e-8·max(1, ‖λ_A‖∞).
7. **Bar:** the better export agrees on ≥ ceil(5N/6) of the N re-identified pairs. Otherwise CANON is DROPPED
   before implementation.
8. **Selection:**
   - The export with higher agreement wins.
   - A numerical tie is |agree_v − agree_c| ≤ 1 pair. Then the export with fewer total minors in solve k+1 wins,
     summed over both runs of every re-identified pair, with that solve warm-started from the export at solve k.
     These minors are measured by re-running each pair's two runs with `HVEN_QPD_CANON_SEED=v|c` and
     `HVEN_QPD_CANON_AT=k` (the export replaces the walk's outgoing working set at solve k only); they are run only
     if the tie-break is needed.
   - A tie there is totals within 10% of the larger. A remaining tie goes to S_v.
9. **Marking:** GATE-DEPENDENT (kOptimal certification at the split, and the step 7 re-gate).

## G4. P-CANON2 / C3-CANON (design 7.2.4)

1. **Run:** member 0 of TRAIN-238, CAP-238-1, CAP-238-01 (714 cells) and NLP-46 (46 problems × {default, sqp-qn}),
   on D-CANON's ens lane, with census labels and budgets.
   - Wall-truncated rows are re-run alone.
   - **Control:** each row equals R's member-0 row (R lane, same harness, run `m0R`), compared exactly as in G1.2.
     A mismatching cell is excluded and listed. More than 0 mismatches is reported, and the reading still stands on
     the matching cells.
2. **Reported:**
   - the rate of certified kOptimal exits with A ≠ W\*;
   - the distribution of d (nullity);
   - the QR work n_A·m·min(n_A, m);
   - the fallback and skip counts;
   - the κ_A valley, computed from the same exits (never applied).
3. **C3-CANON projection.**
   - Per cell, Q_canon = the number of certified kOptimal exits with A ≠ W\* whose QR work is ≤ kCanonWork (4e8),
     the QRs production would perform.
   - Arm LA = R's `factorizations` + Q_canon. EV is unchanged.
   - S2 per QPC section 5.2 (the reader's `ens.geomean_ens` form), on member 0: over strict-optimal cells (status
     `optimal`), take one term per reader NAME (`ens.name_of` = (set, problem, base); the log-ratios of its corpus
     copies are averaged), the term being the mean log of (arm LA + 1)/(R LA + 1); then the pooled geomean over
     names.
   - This is computed separately on TRAIN/CAP and on NLP-46.
   - PASS iff both are ≤ 1.05. Otherwise CANON is EJECTED (R2 unaffected).
4. **Marking:** GATE-DEPENDENT.

## G5. G-R2 / P-DEP2 (design 7.2.5, N4)

1. **Run:** the G4.1 cells on D-DEP's ens lane. Control as in G4.1, against m0R.
2. **Test population.**
   - Every dependency reading the walk makes on R's path is in the population.
   - A reading decided before the numeric read (the integer screen or R-A) is SCREENED and excluded from every
     denominator.
   - A reading on a set with MANDATORY DEPENDENCE is excluded from C1. Mandatory dependence means n_F = 0, or the
     SVD numerical rank of M̃ (σ_k ≥ τ_rank·σ_1) equals n_F, so that every candidate is dependent.
   - The remaining readings are QUALIFYING.
3. **Oracle (uncapped, diagnostic build only).**
   - **R2b verdict:** a dense keyed-pivot Householder QR of M̃ᵀ.
     - Pivoting takes the largest remaining column norm; columns within 1e-12 relative of the maximum tie, and ties
       go to the lowest key (equalities, then working rows ascending).
     - Rank r = #{k : |R_kk| > τ_rank·|R_11|}.
     - d_QR = ‖(I − Q_rQ_rᵀ)a_F‖/‖a‖. The verdict is dependent iff d_QR ≤ kDepTol (1e-6).
   - **d\*_num:** SVD truncation per design 2.5.2.
   - Both are cached per pass (working-set hash) and computed without a work cap.
4. **R2a.**
   - FGMRES per design 2.5.3: T = [I_F, M̃ᵀ; M̃, 0], right-preconditioned by `DepSystem::solve`, x₀ = P⁻¹[a_F; 0],
     up to K = 20 iterations.
   - After every iteration k = 0..20 the two certificates u_k and ℓ_k are evaluated with the exact design formulas,
     including (1 − γ_{k_n}), ν̂ = (1 + γ_{k_n})·min(√m, ν_M), and fl_u on the certificate's own ŷ.
   - Certified dependent by K iff u_k ≤ kDepTol for some k ≤ K. Certified independent by K iff ℓ_k > kDepTol for
     some k ≤ K.
   - A non-finite iterate or certificate is a straddle from that k on.
   - A reading with no usable factor is routed.
5. **Pooling:**
   - TRAIN/CAP and NLP-46 member-0 cells are pooled by PROBLEM name (bases and corpora pooled; the design's "name",
     as in its "20 pdiv names"). The same convention is used in G6.
   - A name's rate is computed over all its cells' readings that qualify for the criterion.
   - The criterion's value is the unweighted mean over names with ≥ 1 such reading.
   - The 26-cell sample is reported only.
6. **Criteria:**
   - **C1(K):** the mean name rate of certified-dependent-by-K among qualifying readings with R2b verdict dependent.
   - **C2(K):** the mean name rate of certified-independent-by-K among qualifying readings with R2b verdict
     independent AND d\*_num ≥ 1e-4.
   - C1 and C2 PASS iff some K ≤ 20 has C1(K) ≥ 0.90 and C2(K) ≥ 0.90. K_gm is the smallest such K.
   - Both rates are non-decreasing in K, so failure is read at K = 20.
7. **C3-R2.**
   - Per cell, Q_R2b = the number of walk passes with ≥ 1 qualifying or mandatory reading routed at K_gm (or at
     K = 20 if C1/C2 fail), meaning not certified, a straddle, or no usable factor. Only passes whose QR work
     n_F·m·min(n_F, m) ≤ kOracleWork (4e8) count, as production would perform them. One QR is counted per pass.
   - The S2 form is as in G4.3, with Q_R2b in place of Q_canon. PASS iff both corpora are ≤ 1.05.
8. **Exits:**
   - C1 or C2 failing at K = 20, or C3-R2 failing: R2 moves to its own round, and the primary becomes R1a–d + CANON.
   - **Joint:** if C3-R2 and C3-CANON each pass but the joint projection (Q_R2b + Q_canon) on either corpus exceeds
     1.05, the split goes to the settler.
9. **Reported:**
   - the fraction of routed readings that exceed kOracleWork;
   - rates by d\* decade, n_F − m, m and coefficient growth;
   - R2's verdict change against production;
   - the production false-independent count (production independent, R2b dependent);
   - the solves ratio;
   - the R2b/SVD verdict disagreements and rank-edge counts;
   - the 26-cell C1/C2.
10. **Marking:** PATH-DEPENDENT.

## G6. Power (design 7.2.6, M7 + N5)

1. **R's evaluation rows.** R's ens lane runs the x0 members x101..x141 (K = 41; `ens_member=x<seed>`; the harness's
   x0 kind, rel 2^-48).
   - **STAB-E rows and complement rows:** TRAIN-238, CAP-238-1 and CAP-238-01 via `tu/i19_run.py arm R@x<seed>`.
   - **The five NLP-46 pdiv cells** (ACOPP118 default, STEENBRD default, STEENBRE default, BRITGAS default, SAWPATH
     sqp-qn): `tools/runcells2.py` with the census labels plus `ens_member`/`x0_perturb` keys, budget_facts 250000
     and a 300 s wall limit. A timeout row is re-run alone.
   - Member 0 of R (`m0R`) is run too. It serves as the control reference and is never rated.
2. **STAB-E and complement.**
   - STAB-E = the TRAIN/CAP cells whose census class, over members H0 and H0@x1..x5 (`ens.classify`, win_percent
     10), is STATUS-UNSTABLE or COST-UNSTABLE, plus the 26 pdiv cells. The pdiv cells map to their corpus by label:
     `default`/`sqp-qn` → TRAIN-238, `+caller_step_limit=1` → CAP-238-1, `+caller_step_limit=0.1` → CAP-238-01;
     BRITGAS, SAWPATH, ACOPP118, STEENBRD and STEENBRE → NLP-46.
   - The complement is the other TRAIN/CAP cells.
   - Calibration names are the 20 pdiv names; held-out names are the rest.
   - The list is written by `tools/stabe.py` to `readings/stabe-cells.txt` before any evaluation row is read.
3. **Statistic.**
   - Status class: `optimal` → O, `acceptable` → A, everything else (including dnf/not reached) → F.
   - D_c(K) = the fraction of the K(K−1)/2 member pairs whose classes differ, over the K evaluation members only
     (member 0 excluded).
   - Names are PROBLEM names (bases and corpora pooled). D_n = the mean of D_c over the name's cells in the set
     being tested (STAB-E or complement). A name can have cells in both sets.
   - d_n = D_n(R) − D_n(A).
4. **Tests.**
   - **Improvement:** one-sided Wilcoxon signed-rank on STAB-E names, A < R, α = 0.05.
   - **Complement worsening:** one-sided signed-rank, A > R, on complement names, α = 0.10.
   - Zeros are dropped; tied |d| take midranks.
   - p-values in the simulation are exact: the conditional sign-flip distribution by dynamic programming over doubled
     midranks, which is the limit of the declared permutation test.
5. **Population model.**
   - Per cell, p̂_c = the empirical class distribution of R's 41 rows.
   - **R side per replicate:** draw 41 iid rows from p̂_c (a bootstrap realization of R's K = 41 rows), then
     sub-sample K of them without replacement (design 7.1). The same seed subset is used across all cells of a
     replicate.
   - **A side per replicate:** K iid draws per cell from p'_c, the shape-modified distribution. Unaffected cells use
     p'_c = p̂_c.
   - D(p) = 1 − Σp_k² is the population disagreement.
6. **Shapes.**
   - The UNSTABLE names are the STAB-E names with D_n(R, 41 rows) > 0. D_med is the median of their D_n.
   - Counts are rounded half up, with a minimum of 1.
   - Affected names are drawn uniformly at random, afresh in every replicate.
   - **(a)** 15% of UNSTABLE names drop to 0. Every cell of the name becomes a point mass at its modal class (ties
     resolved O > A > F).
   - **(b)** 30% of UNSTABLE names are halved. Each cell takes p' = λp̂ + (1−λ)δ_mode, with λ ∈ [0, 1] solved by
     bisection to D(p') = D(p̂)/2.
   - **(c)** As (a), and in addition 10% of the other STAB-E names worsen: each cell with D(p̂) < D_med takes
     p' = (1−q)δ_mode + qδ_alt with 2q(1−q) = D_med (alt = F, or O when the mode is F). Cells already at or above
     D_med are unchanged.
   - **(d)** As (a) on STAB-E, with an exact relocator in the complement:
     - G = Σ over dropped names of D_n(p̂) − 0, the gain in population D.
     - m5 = round(5% of complement names). Each of m5 random complement names worsens by ΔD = G/m5, applied
       per cell as a target D(p'_c) = min(2/3, D(p̂_c) + ΔD) by mixing toward δ_alt (bisection).
     - The implied ΔD is reported against D_med. The design's "at the median unstable rate" is read as the scale of
       the spread, with the exact-relocator total binding.
7. **Decision.**
   - Replicates B = 2000 per (shape, K), numpy PCG64 seed 20261126. K ∈ {11, 16, 21, 26, 31, 36, 41}.
   - K is the smallest grid value with min over (a), (b), (c) of the improvement power ≥ 0.8. Then, at that K, the
     complement power under (d) must be ≥ 0.8; otherwise K is raised to the smallest grid K ≥ it where both hold.
   - If either condition fails at K = 41, the stability claim is EXPLORATORY and no improvement-gated ship is
     possible.
   - Reported: the held-out improvement gate's power (STAB-E held-out names only, same shapes), and the null
     rejection rate (shape none) at the chosen K.
8. **Marking:** PATH-DEPENDENT (R's rows; QPC-S may move R's statuses).

## Order and exits

- The gates are read in the order G1..G6 as their data arrive, and each against this file.
- If an exit fires (G3 bar failed or INCONCLUSIVE, G4 failed, G5 C1/C2/C3-R2 failed, or a joint failure), work stops
  at that point and the outcome is reported. Readings already in flight on independent data are recorded, and no
  redesign is attempted.
