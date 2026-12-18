# SOC accepts in the v0.2.1 commit rule: statements, decisions, proofs

Status: statements APPROVED (R1–R8, with changes and conditions, 2026-12-16);
**PROVED; REVIEWED 2026-12-17** (PROCESS rule 2). Module: `GlobalizationProofs/IpmV021Soc.lean`
(namespace `GlobalizationProofs.IpmV021.SocCommit`). Kind (B): theorems about an ABSTRACT commit
rule; **no hven code is cited or claimed** (no file, line or constant; the merged sha is not yet
available when this was written). Exact reals (rule 7). The reviewed `Commit` (`IpmV021Commit`) is NOT changed: `CommitS`
sits beside it. The shared SOC vocabulary (`AccPt`, `SocRule`, `socGate`, `SocReached`,
`SocReachedA57`, `LSOut`) is IMPORTED from `IpmLineSearchTermination`, not copied. Contract rows:
`contracts/ipm-v021-targets.md` (c).

## Sources (cited by step and equation number only; copies held outside the repo, never in git)

- WB06: (18) sufficient reduction, (19) switching, (20) Armijo, (22) the filter update; §2.4,
  (24)–(28) and the paragraph after (28) (the original direction is used in (19) and on the right
  side of (20); the corrected point replaces the trial in (20)); Algorithm A: A-5.1, A-5.3/A-5.4,
  A-5.5 (the gate), A-5.7 (filter test on the corrected point), A-5.8 (Cases I/II, (19) at
  `α_{k,0}`), A-5.9, A-6 (`α_k := α_k^soc`), A-7 (augmentation).
- WB05: Algorithm I steps 4.4.1/4.4.2, 6, 8; (8), (9), (11), (13), (18); Remark 1; Lemma 4 (28),
  (29); Lemma 5 (31); Theorems 1 and 2 ((51a)/(51b)). WB05's Algorithm I has no SOC.

## The decisions (2026-12-16), as applied

- **Shared vocabulary.** The main `SocReached` has NO A-5.7 filter clause (as stated on 2026-12-16,
  hven's loop continues after any rejection of a corrected point while `p < p_max` and the
  `κ_soc` decrease holds). The constructors use the MAIN rule. The stricter rule is
  `SocReachedA57` (in the termination module, with `socReachedA57_socReached`).
- **tagD condition 1.** No public theorem mentions tagged data except `commitS_none_tag`, whose
  docstring says it is a proof device. **Choice: `private`**, not an internal namespace. Lean then
  ENFORCES that no public statement exposes a tag lemma, which a namespace naming convention would
  not. `tagD` and `tagSeq` are public `def`s, since `commitS_none_tag`'s statement mentions them;
  their docstrings mark them PROOF DEVICE. The cost is that the private lemmas cannot be named in
  `GlobalizationAxioms.lean`. Their axioms are covered transitively by `commitS_none_tag`,
  `v021S_no_cycle`, `v021S_theta_tendsto` and `v021S_theorem2`.
- **tagD condition 2.** `v021S_theorem2` is stated on the ORIGINAL run only.
- **tagD condition 3.** Every hypothesis re-established on tagged data is its own named
  (private) lemma (list below).
- **A-7 at `α_{k,0}`.** As stated on 2026-12-16, this is what hven does: an SOC accept is classified
  once, with the original first step and slope, and the filter is augmented exactly when that
  test took the h-type branch. `a7_literal_breaks_T1` is kept: it documents why the literal reading
  is not used.
- **`pt`** reads the point only. `X` is the full iterate within one μ-phase, as for `trial`.
- **Tolerance gaps (rule 7).** The A-5.5 gate, the `κ_soc` test, the filter test on the corrected
  point and (19)/(20) at `α_{k,0}` are exact here and toleranced in the code. Every relevant
  docstring says so.

## The constructors (final; `Commit`'s four constructors copied verbatim)

```lean
| socF (st : FSt X) (p : ℕ)
    (hrej0 : ¬ Acceptable (P.strategy P.openRegion) η D st (αtop st.x))
    (hreach : SocReached P η D αtop S st p)
    (hm : (D.meas (S.pt st.x p)).pair ∉ st.s)
    (hsw : P.switching (curM D st) (D.model st.x (αtop st.x)) (αtop st.x))
    (harm : armijo η (curM D st) (D.meas (S.pt st.x p)) (D.model st.x (αtop st.x))) :
    CommitS r αtop αmin S ExcOK none st ⟨S.pt st.x p, st.s⟩
| socH (st : FSt X) (p : ℕ)
    (hrej0 : ¬ Acceptable (P.strategy P.openRegion) η D st (αtop st.x))
    (hreach : SocReached P η D αtop S st p)
    (hm : (D.meas (S.pt st.x p)).pair ∉ st.s)
    (hns : ¬ P.switching (curM D st) (D.model st.x (αtop st.x)) (αtop st.x))
    (hp : P.suffRed (curM D st) (D.meas (S.pt st.x p))) :
    CommitS r αtop αmin S ExcOK none st ⟨S.pt st.x p, st.s ∪ P.openRegion (curM D st)⟩
def LRunS … := ∀ k, CommitS P η D r αtop αmin S ExcOK (lab k) (seq k) (seq (k + 1))
```
R1 (label `none`, no new `Exc`), R2/R3 (the two shapes), R5 (gate `hrej0` + `SocReached`),
R6 (no `hmin`) and R8 (the ladder constructors do not carry "no SOC accepted"; the first-event
order lives in `LSOut`) are as approved.

## Theorems (all PROVED; signatures verbatim in the module)

Stage 1, the relation:
- `commit_toS` (`Commit ⊆ CommitS`), `lrun_toS` (NEW, the run form), `commitS_pmax_zero`
  (`S.pmax = 0` ⟹ `CommitS ↔ Commit`), `commitS_none_cases` (as approved),
  `commitS_shape_step`, `commitS_mono_step`, `commitS_none_lands_admissible` (NEW: an unlabelled
  commit lands admissible from any source; used by `v021S_T1`).
- `commitS_none_ref_or_socF` (as approved):
```lean
theorem commitS_none_ref_or_socF {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} (hr0 : 0 < r) (hαtop : ∀ x, 0 < αtop x)
    {st st' : FSt X} (hL4 : (curM D st).θ = 0 → ∀ α, 0 < α → D.model st.x α < 0)
    (h : CommitS P η D r αtop αmin S ExcOK none st st') :
    FilterRef P η D st st' ∨
      ∃ y, st' = ⟨y, st.s⟩ ∧ (D.meas y).pair ∉ st.s ∧
        P.switching (curM D st) (D.model st.x (αtop st.x)) (αtop st.x) ∧
        armijo η (curM D st) (D.meas y) (D.model st.x (αtop st.x))
```
  `socH` is `RefStep.restore`: `θ > 0` from `hns` and IL4 at `αtop` (`switching_at_feasible`).
- `commit_none_ref_fails_soc` (RULE-LEVEL, as approved): data `frD` (`θ ≡ 0`, `φ(0) = 0`,
  `φ(n ≥ 1) = −1`, stationary trial, slope `−1`), `cmP`, `η = 1/2`, `pmax = 1`. The first trial fails
  Armijo, the corrected point `1` is an f-type SOC accept, and no `FilterRef` step reaches it (an
  f- or h-step moves to the trial `0`, and restoration needs `θ > 0`).
- `lsOut_commitS` (the bridge, as approved): `soc` outcomes split into `socF`/`socH` by the branch
  of `AccPt`; `first`/`rung` go through `lsOut_ladder_commit` and `commit_toS`.
- `a7_literal_breaks_T1` (RULE-LEVEL, kept; the probe proof).

Stage 2, the tag:
```lean
noncomputable def tagD (αtop : X → ℝ) (seq : ℕ → FSt X) : LSData (ℕ × X) where   -- PROOF DEVICE
  meas z := D.meas z.2
  trial z α := (z.1 + 1, if α = αtop z.2 then (seq (z.1 + 1)).x else D.trial z.2 α)
  model z α := D.model z.2 α
def tagSeq (seq : ℕ → FSt X) (k : ℕ) : FSt (ℕ × X) := ⟨(k, (seq k).x), (seq k).s⟩
theorem commitS_none_tag {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} (hr0 : 0 < r) (hαtop : ∀ x, 0 < αtop x)
    {seq : ℕ → FSt X} {k : ℕ} (h : CommitS P η D r αtop αmin S ExcOK none (seq k) (seq (k + 1))) :
    FilterRef P η (tagD D αtop seq) (tagSeq seq k) (tagSeq seq (k + 1))
```
`socF` ↦ `RefStep.f` at `αtop`, and `socH` ↦ `RefStep.h` at `αtop`, which needs no `θ > 0`. Ladder
commits keep their step (both branches of the tag agree there); restorations are the same oracle
step, tagged `k + 1`. `tag_curM` is `rfl` and private.

**Named private tag lemmas** (condition 3): `tag_curM`, `tag_trial_top`, `tag_trial_of_eq`,
`tag_refF`, `tag_refH`, `tag_refR` (stage 2); `tag_tail`, `tag_L4`, `tag_admissible`, `tag_F0`,
`tag_linear`, `tag_slope`, `tag_bdd`, `tag_hSeq` (stage 3); `RepS`, `tagC`, `tagC_trial_eq`,
`tagC_trial_rep`, `tagC_trial_nrep`, `tagC_trialM_nrep`, `tagC_acceptable_iff`, `tagC_fcoh_rep`,
`tagC_fcoh`, `tagC_hcoh`, `tagC_rcoh`, `tagC_IL7θ`, `tagC_IL7φ`, `il2_one_of_not_switching`,
`tagC_classify` (stage 5).

Stage 3, T1 and feasibility over `LRunS`. The statements are the reviewed ones, with `LRun`
replaced by `LRunS` and an implicit `S`: `v021S_T1`, `v021S_T1_mono`, `v021S_no_cycle`,
`v021S_theta_tendsto`.
- `v021S_T1` (i) comes from `hm` (`socF`), and from `hm` plus (18) (`socH`). Armijo is not read.
- `v021S_no_cycle` and `v021S_theta_tendsto` apply `filter_no_cycle_tail` and
  `WB_theorem1_from` to the tagged tail.
- `hfin` is unchanged: SOC accepts are `none`.

Stage 5, WB05 Theorem 2. The statement is as approved, on the original run:
```lean
theorem v021S_theorem2 (Dc : CritData X) (hη0 : 0 < η) (hη1 : η < 1) {r : ℝ} (hr0 : 0 < r)
    (hr1 : r < 1) {αmin : X → ℝ} {S : SocRule X} {ExcOK : Exc → FSt X → FSt X → Prop}
    {seq : ℕ → FSt X}
    (hrun : LRunS P η Dc.toLS r (fun _ => 1) αmin S ExcOK (fun _ => none) seq)
    (h0 : FilterInit P Dc.toLS (seq 0))
    {L : ℝ} (hL1 : ∀ k, L ≤ (curM Dc.toLS (seq k)).φ)
    {M : ℝ} (hM : 0 < M) {s : X → ℝ} (hlin : Dc.toLS.Linear s)
    (hslope : ∀ k, |s (seq k).x| ≤ M)
    (hL4 : ∀ k, (curM Dc.toLS (seq k)).θ = 0 →
      ∀ α, 0 < α → α ≤ 1 → Dc.toLS.model (seq k).x α < 0)
    (hIL2 : ∀ ε, 0 < ε → ∃ ε₁ ε₂, 0 < ε₁ ∧ 0 < ε₂ ∧
      (∀ k α, ε ≤ Dc.crit (seq k).x → (curM Dc.toLS (seq k)).θ ≤ ε₁ →
        0 < α → α ≤ 1 → ε₂ * α ≤ Dc.pred (seq k).x α) ∧
      (∀ k, ε ≤ Dc.crit (seq k).x → (curM Dc.toLS (seq k)).θ ≤ ε₁ →
        αmin (seq k).x ≤ P.δ * (curM Dc.toLS (seq k)).θ ^ P.sθ / ε₂ ^ P.sφ))
    {Cθ Cφ : ℝ} (hCθ : 0 < Cθ) (hCφ : 0 < Cφ)
    (hIL7θ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM Dc.toLS (seq k) α).θ ≤ (1 - α) * (curM Dc.toLS (seq k)).θ + Cθ * α ^ 2)
    (hIL7φ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM Dc.toLS (seq k) α).φ ≤
        (curM Dc.toLS (seq k)).φ - Dc.pred (seq k).x α + Cφ * α ^ 2) :
    Tendsto (hSeq Dc.toLS seq) atTop (𝓝 0) ∧
      Filter.liminf (fun k => Dc.crit (seq k).x) atTop = 0
```
**Proof** (as planned; about 330 lines):
1. `tagC` re-tags the trial at `α = 1` only at the `RepS` indices. At those indices the committed
   point passes the filter test, (19) and (20) at `1`, with the filter unchanged. Every `socF` is
   such an index, and a first-rung `ladderF` may be one.
2. Classification, by index:
   - a `RepS` index is `fStep` at `Δ = 1 = r⁰`, so IL6 is vacuous there;
   - `ladderF` and `ladderH` keep their rung, and IL6 transfers through `tagC_acceptable_iff`;
   - `Commit.restore` is `restore` with `α_min`, and IL6R comes from `hrej`;
   - `socH` is `restore` with `α_min := 1`: `θ > 0` from `hns` and IL4 at `1`; IL6R from
     `hrej0` (`1 ≤ r^j` forces `j = 0`); IL2's `α_min` clause from ¬(19) at `1` and `ε₂ ≤ pred(1)`
     (`il2_one_of_not_switching`).
3. IL7 at a re-tagged `α = 1`:
   - `Cθ' = max(Cθ, θ_max)`, by `v021S_T1` on the run;
   - `Cφ' = Cφ + M`, by Armijo and `pred(1) = −s ≤ M`.
4. `wb_theorem2` is then applied verbatim. No new hypothesis. `lrunS_none_excOK` (NEW, public, no
   tagged data) drops the unused exception relation so that `v021S_T1` applies.

## Consistency witness (rule 5; RULE-LEVEL)

`soc_consistent` (as drafted), `soc_consistent_active` (NEW) and `soc_consistent_fires` (as
drafted). The data:
- the constants `cmP`, with `η = 1/2`, `r = 1/2` and `αtop ≡ 1`;
- `α_min` = (18) with `γ_α = 1/2`;
- `S = ⟨1, 1/2, n ↦ n + 1⟩`;
- point `0` is `(θ, φ, slope) = (1, 0, −1/2)`, point `1` is `(1/4, 0, −1)`, and point `n + 2` is
  `(2^{−(n+3)}, −1, 0)`;
- trials are stationary at points `0` and `1`, and go `n ↦ n + 1` beyond.

The run:
- Commit `0` is an h-type SOC accept: ¬(19) (`1 < 1/2` fails), (8a) (`1/4 ≤ 1/2`), and the filter
  gains `{θ > 1/2, φ > −1/2}`.
- Commit `1` is an f-type SOC accept: (19) holds (`1/16 < 1`), the first trial fails Armijo, and the
  corrected point `(1/8, −1)` passes the filter test and Armijo. The filter is unchanged.
- First-rung h-type ladder commits follow (θ halves, `φ = −1`).

Both SOC trials satisfy the MAIN `SocReached`. `soc_consistent_active` records that, and that
Armijo is active at commit `1`: it fails at the trial and holds at the corrected point. Every
hypothesis of `v021S_T1`, `v021S_no_cycle` and `v021S_theta_tendsto` holds:
- `hfin` with `K = 0`;
- IL4, vacuously (`θ > 0`);
- IL1 with `L = −1`;
- `M = 1`.

**NOT exercised:**
- `p_max ≥ 2`; the `κ_soc` test and the main-vs-A-5.7 continuation (with one correction, the
  continuation clause is vacuous);
- `αtop < 1`;
- backtracking (every ladder commit is at rung `0`);
- exceptions mixed with SOC;
- `θ = 0`;
- α-dependent trials (DEGENERATE in that sense);
- an SOC accept whose corrected point is filter-rejected first;
- `v021S_theorem2` (no `CritData` witness: its IL rows are not exercised here). This is a recorded
  GAP, and it was decided on 2026-12-16 that no witness is to be added for now.

## Corrections

None to the approved statements: every approved statement is proved as written, with the main
`SocReached` in its constructors, per the decision. Additions beyond the batch:
- `lrun_toS`;
- `commitS_none_lands_admissible`;
- `lrunS_none_excOK`;
- `soc_consistent_active`;
- the witness helper lemmas (`scSeq_x`, `sc_curM`, `cmP_switching_iff`, `scSeq_tail`,
  `sc_reject0`, `sc_reject1`, `sc_run`, `sc_theta_pos`);
- the countermodel data `frD`.

`tagD` uses the draft's definition unchanged.

## The filter reset (open question of 2026-12-16): it does NOT fit the existing exception mechanism

As stated on 2026-12-16, hven clears the filter after repeated filter-caused rejections, a capped
number of times per phase. Its EFFECT fits `ShapeOK`'s `Shrink` disjunct (`FilterEvents` already
models a clear as `F ← F_0`). It does not fit the mechanism as it stands, for three reasons:
1. **No label.** `Exc` has exactly `tiny`, `relax`, `revert` and `soft`. `NamedExc`'s only
   shrinking kind is `revert`, whose point predicate is the watchdog snapshot. A clear could enter
   only under an overloaded `revert`, or under a fifth `Exc` kind, which would change the reviewed
   `IpmV021Commit`.
2. **Not one commit.** The clear runs in the accept bookkeeping BEFORE the h-type augmentation
   (from reading the current code; no anchor is cited). An h-type accept that triggers a clear
   therefore moves the filter `F ↦ F_0 ∪ region(x_k)`. That is neither `F ∪ G` nor a `Shrink` of
   `F` in general, so the fused transition is not `ShapeOK`. Only a split reading fits: the accept
   as a ladder commit, then a separate in-place step `F ∪ region ↦ F_0 ∪ region`, which IS a
   `Shrink`. That inserts a step that is not an iteration.
3. **`hfin` is not discharged by the cap.** `IpmFilterBudget` (review correction) records the cap
   per RESET EPOCH, re-armed at feasibility entries and acceptance-state retractions, not per μ-phase.
   Clears per phase are therefore finite only if those re-arms are, and restoration entries are
   `none` commits that may recur.

With a fifth label and the split reading, the clear steps would be covered by `v021S_T1` (iii),
and (i)/(iv) one step after each `none` commit, and by `v021S_no_cycle` and `v021S_theta_tendsto`
under `hfin`. They would not be covered by `v021S_T1_mono` (`shrink_not_monotone`). Not extended.

**Check against the v0.2.1 code (2026-12-16; as stated, no anchors).**
- Reasons 1 and 2 are confirmed. The accept bookkeeping clears first, then augments on an h-type
  accept, so one commit can take `F` to `F_0 ∪ region(cur)`.
- On reason 3, both statements are true, each in its own scope:
  - The clear counter is zeroed at every reset (phase start, monotone μ event, feasibility entry).
  - At a feasibility entry the outer count is stashed, and it is RESTORED at the return, so a
    restoration phase does not re-arm the outer budget.
  - A retraction restores the filter and the count together, so a retracted clear is undone, not
    refunded.
  - The nested restoration phase has its own epoch with its own budget.
- So within one μ-phase the original problem's sequence has at most 5 clears of the outer filter,
  and `hfin` HOLDS for those clears.
- The free-mode clear (the barrier-history reset) is separate. It has no budget and does not occur
  inside one monotone μ-phase.
- **Decision:** no fifth label now. This is a recorded GAP. When the merged v0.2.1
  sha, a small statements batch follows, using the split reading above: the clear as its own
  in-place step, then the augmentation.

## Not covered

- the SOC direction and step (24)–(28) (the oracle `pt`), and `α^soc`;
- the A-6 multiplier step;
- the θ_min gate of Case I — CORRECTED 2026-12-17: not inherited; now modelled (`IpmV021Gate`, section "Repair round 2026-12-17");
- a `v021S_criticality_run` exposing the tagged run;
- criticality at `αtop < 1`;
- SOC inside watchdog, tiny or soft episodes;
- eval errors at the corrected point;
- μ updates (F9);
- the funnel;
- the filter reset (above).

## Audit

`globalization-axioms.txt`: 599 → 628 entries; the earlier entries are byte-identical.
`axioms.txt` and `qp-kernel-axioms.txt` are cmp-identical. Standard axioms only (`propext`,
`Classical.choice`, `Quot.sound`); no `sorry`, `native_decide` or `sorryAx`.

## Repair round 2026-12-17 (reviewed 2026-12-17; statements written before the proofs)

Findings F2 (θ_min gate missing in `CommitS.socF`), F3 (SOC after an evaluation error) and F6
(README reason for `hfin`). The full statement list, code anchors (`a0a8f9b14`), tolerance gaps
and witnesses are in `notes/ipm-ls-termination-statements.md`, section "Repair round 2026-12-17";
this section records what changes for `CommitS`.

- The "inherited" gate claim (section "Not covered", the θ_min line) was wrong:
  `FilterParams.switching` is W&B05 (9) without the gate. Replaced: the gated SOC-enabled
  relation is `CommitS P η (D.gated (some θmin)) …` (module `IpmV021Gate`); its `socF` needs
  `θ(x_k) ≤ θmin` and (19) at `α_{k,0}` (`commitSG_none_cases` [removed in repair round 2]), every other SOC accept is `socH`
  (Case II, (18) on the corrected point). WB06 A-5.8 with A-5.4's gate; code
  `ipm_solver_globalization.cpp:2219-2224`, corrected points judged by the same
  `is_iterate_acceptable` (`:1795-1797`, through `generic_line_search` `:1286-1287`) with the original `α_{k,0}` and slope.
- F3: `CommitS.socF`/`socH` carry `hev : S.ev (S.pt st.x p)`; `SocReached` carries the
  first-trial and earlier-corrected-point evaluability.
- [Repair round 2, 2026-12-17: the gated statements below were REMOVED (review finding B1: the
  gated `CommitS` augments on every Case-II accept, which is not WB06 A-7); successors in
  `IpmV021A7` (`notes/ipm-ls-termination-statements.md`, "Repair round 2").]
- Gated statements [removed in repair round 2]: `v021SG_T1`, `v021SG_no_cycle`, `v021SG_theta_tendsto`, `v021SG_theorem2`
  (hypotheses on the original data, plus `0 ≤ θmin` / `0 < θmin`), `v021G_theorem2` for gated
  `Commit` runs. The ungated `v021S_*` statements keep their form (they gain nothing; `SocRule`
  gains the field `ev`, which they do not read except through `SocReached`).
- F6 (corrected reason): `hfin` stays a hypothesis because the filter clear is not a `CommitS`
  transition at all; NOT because the cap is per epoch. The outer clear count is stashed at a
  feasibility entry (`ipm_solver_globalization.cpp:2780` @ `a0a8f9b14`) and restored at the return
  (`:2831`), so nested restoration does not re-arm the outer budget.
