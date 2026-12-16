# Filter line-search termination (absolute units, first-trial SOC): statements, rulings, proofs

Status: statements APPROVED by the lead with rulings (a)–(g) below; **PROVED; UNREVIEWED**
(PROCESS rule 2). Modules: `GlobalizationProofs/IpmLineSearchTermination.lean` (the rule, the
theorems, the floored corollary, the cap, the bridges, two countermodels) and
`GlobalizationProofs/IpmLineSearchConsistency.lean` (rule 5 witnesses). Kind (B): theorems about an
ABSTRACT line-search rule; **no hven code is cited or claimed** (no file, line or constant name;
the merged sha is not yet sent). Exact reals (rule 7). Contract sheet:
`contracts/ipm-ls-termination-targets.md`. Built on `IpmV021Commit` (reviewed).

## Sources (by step and equation number only; copies held outside the repo, never in git)

- WB06 (held copy, checked): Algorithm A steps A-5.1 (`α_{k,0} = α_k^max`, from (15a)), A-5.3
  (filter), A-5.4 (Cases I/II: (19)+(20) or (18)), A-5.5 (SOC gate), A-5.6 ((26), (27), (28)),
  A-5.7 (SOC filter test), A-5.8 (SOC Cases I/II, (19) evaluated at `α_{k,0}`), A-5.9 (`p_max`,
  `κ_soc`), A-5.10 (halving; restoration when `α_{k,l} < α_k^min` of (23)), A-9; the paragraph
  after A-9 (an evaluation error rejects the step size at once and continues at A-5.10); §2.4
  (24)–(28); the constants paragraph after Algorithm A (`κ_soc = 0.99`, `p_max = 4`, `γ_α = 0.05`,
  `γ_θ = γ_φ = 10⁻⁵`, `δ = 1`, `s_θ = 1.1`, `s_φ = 2.3`, `η_φ = 10⁻⁴`).
- WB05 (held copy, **checked this batch** — the draft's UNVERIFIED-AGAINST-SOURCE tag is dropped,
  ruling (b)):

| Draft citation | Check against WB05 | Verdict |
|---|---|---|
| (8) = WB06 (18) | WB05 (8a)/(8b), §2.1: sufficient reduction in θ or in f | holds |
| (9) = WB06 (19) | WB05 (9): the f-type switching condition | holds |
| (10) (linear model) | WB05 (10): `m_k(α) = α g_kᵀd_k` | holds |
| (11) = WB06 (20) | WB05 (11): the Armijo condition | holds |
| (13) (filter augmentation, via `Commit`) | WB05 (13) | holds |
| (18) = WB06 (23) without the θ_min split | WB05 (18): `γ_α·min{γ_θ, γ_f θ/(−gᵀd), δθ^{s_θ}/(−gᵀd)^{s_f}}` if `gᵀd < 0`, else `γ_α γ_θ`; WB06 (23) drops the third term when `θ > θ_min` | holds |
| Remark 1 (`α_min > 0` when `θ > 0`) | WB05 §2.5 Remark 1; it also argues termination at `θ = 0` via Armijo for small steps — the content of `hwin` here | holds |
| Lemma 4 (28) (IL4) | WB05 Lemma 4 (28): `θ = 0 ⇒ m_k(α) < 0` | holds |
| Lemma 7 (Armijo for small α) | WB05 Lemma 7 (36), along subsequences with a uniform model decrease | holds |
| Lemma 9 (filter acceptance for small α) | WB05 Lemma 9: for `α ≤ min{c₅, c₆θ}` — the bound VANISHES at `θ = 0`, so `window_at_feasible` takes the margin of Lemma 4 (29) instead (stated in its docstring) | holds, with that nuance |
| step 4.5 interval `[τ₁, τ₂]` | WB05 Algorithm I step 4.5 | holds |
| strict `<` at the α_min test | WB05 Algorithm I step 4.2 (strict), as WB06 A-5.10; WB06's prose next to (23) says `≤` | holds |

No WB05 number in the draft was wrong. The citation slip of `notes/ipm-v021-statements.md`
("W&B05 (19) and (23)", which are WB06's numbers) was fixed in its own commit, as were the same
slip in `contracts/ipm-v021-targets.md` and the README row, and "(W&B05 (9), (18), (19))" in the
statements note's rider-3 record (W&B05 (19) is Remark 3's up-closure, not a switching
statement; it now reads (9), its descent form (16), and (18)).

## Lead rulings (binding)

- (a) `p_max = 0` reads as "no SOC" (`SocReached` needs `1 ≤ p ≤ pmax`). The lead reports this is
  how the code behaves: no correction is built at `p_max = 0`. ACCEPTED. (The literal A-5.9 with
  `p_max = 0` would not bound the SOC loop: A-5.5 sets `p ← 1`, so `p = p_max` never fires.)
- (b) Every WB05 number checked (table above).
- (c) An UN-EVALUABLE trial is modelled as NOT `Acceptable`; the lead reports the code counts it
  as a rejected rung. Stated in the module header and in `LSOut`'s docstring. The termination
  theorems read acceptance only through excluded middle, so eval-error rejections are covered;
  `hwin` excludes eval errors inside the window.
- (d) The floored corollary, (i)–(iii), below.
- (e) `Commit` is NOT changed. `lsOut_ladder_commit` covers only non-SOC, non-restore outcomes;
  its docstring points to `CommitS` and `SocCommit.lsOut_commitS` (`IpmV021Soc`,
  `notes/ipm-v021-soc-statements.md`).
- (f) Rule 5 witnesses in a NEW module, `IpmLineSearchConsistency` (below).
- (g) This note, README rows (UNREVIEWED), the contract sheet.
- (SOC vocabulary, a later lead ruling, applied before finalising.) The MAIN `SocReached` has NO
  A-5.7 filter clause: the lead reports that hven's loop continues after ANY rejection of a
  corrected point (filter included) while `p < p_max` and `θ(x_soc) ≤ κ_soc·θ_old`. No paper or
  code is cited for this; it is the lead's report. The A-5.7 version is kept as
  `SocReachedA57`, with `socReachedA57_socReached`. The bound `1 + p_max + J` is unchanged (it
  uses only `p ≤ p_max`); downward closure is re-proved (`socReached_down`), and
  `socCount_of_soc_accept` checks that an SOC accept at `p` performed exactly `p` corrections.
  `soc_one_trial_htype` became `soc_one_trial_htype_A57` (stated for the strict rule), and
  `soc_two_trials_htype_main` (RULE-LEVEL) shows the main rule admits a second h-type correction.
  `SocRule.pt` reads the point only, so `X` is the full iterate (primal, multipliers) within one
  μ-phase, as for `D.trial`. Names kept stable for the SOC Commit batch: `AccPt`, `SocRule`,
  `SocReached`, `LSOut`.

## The model (Lean; verbatim in `IpmLineSearchTermination.lean`)

`σ := P.strategy P.openRegion`; rung `j` is `αtop st.x * r ^ j`.
- `AccPt P η D st α y`: the filter test on `y`, with the switching condition and the Armijo
  right-hand side read on the ORIGINAL model at `α` (A-5.8). `accPt_trial`: at the trial point it
  IS `Acceptable` (definitional).
- `SocRule X := ⟨pmax, κsoc, pt⟩`; `socθold`; `socGate` (A-5.5, `l = 0`); `SocReached` (SOC trial
  `p` performed: `1 ≤ p ≤ pmax`, the gate, and every earlier SOC point rejected (for any
  reason) and `κsoc`-decreasing; NO filter clause); `SocReachedA57` (the same plus WB06 A-5.7's
  filter clause); `socCount`.
- `LSOut P η D r αtop αmin S st : Type` with `first`, `soc p`, `rung j`, `restore j` (as in the
  draft; the `restore` rung is STRICTLY below `α_min` and NOT evaluated). `LSOut.trials`:
  `1`, `1 + p`, `1 + socCount + j`, `1 + socCount + (j − 1)`.
- `Jmin r a m := ⌊logb r (m / a)⌋₊`, `Jwin r a ᾱ := ⌈logb r (ᾱ / a)⌉₊`.
- NEW: `alphaMin23` (WB06 (23), with `θ_min`), `flooredAlphaMin base floor := fun x => max (base x)
  floor`, `LSOutCap` (the hard cap on LADDER RUNGS, below; lead's correction 2026-12-16),
  `LSOut.rungs` (`1`, `1`, `1 + j`, `j`), `capIdx N := max N 1`, `LSOut.EndsBy`.

## Theorems (all PROVED; signatures verbatim in the module)

Approved, unchanged in statement:
- `rung_ge_iff`, `rung_le_window` (now via the new `window_le_iff : Jwin r a ᾱ ≤ n ↔ a * r ^ n ≤ ᾱ`).
- `lsOut_unique` (no hypotheses).
- `ls_terminates_alphaMin` — **UNCONDITIONAL; the explicit bound**:
  `0 < r < 1`, `0 < αtop st.x`, `0 < αmin st.x` ⟹ `Nonempty LSOut ∧ ∀ o, o.trials ≤ 1 + pmax + Jmin`.
- `ls_terminates_window` — **CONDITIONAL SCHEMA** on `hwin`; `ls_terminates_min`.
- `lsOut_restore_theta_pos` — for the UN-FLOORED W&B05 (18) rule only (docstring restricted, ruling
  (d)(iii)); NEW sibling `lsOut_restore_theta_pos23` for WB06 (23) at any `θ_min`; both via the new
  `lsOut_restore_alphaMin_pos` (a restore forces `α_min > 0`).
- `lsOut_restore_hrej`, `lsOut_ladder_commit` (bridges to the reviewed `Commit`).
- `window_at_feasible` — **CONDITIONAL SCHEMA** (statement unchanged; see "Corrections").
- `soc_one_trial_htype` (kept, RENAMED `soc_one_trial_htype_A57` and stated for `SocReachedA57`
  by the SOC-vocabulary ruling; countermodel for the main rule: `soc_two_trials_htype_main`).
- `ls_no_outcome_without_window` — RULE-LEVEL countermodel (WB06 default constants, flat data,
  `pmax = 4`, `κ_soc = 0.99`; every trial and SOC point fails Armijo; `LSOut` is empty).
- `ls_bound_attained` — concrete witness, now in `IpmLineSearchConsistency` (full name
  `GlobalizationProofs.IpmV021.LSTerm.Consistency.ls_bound_attained`), the draft's data exactly.

### The floored corollary (ruling (d)), verbatim

(i)
```lean
theorem ls_terminates_floored {r : ℝ} {αtop αmin : X → ℝ} (S : SocRule X) (st : FSt X)
    (hr0 : 0 < r) (hr1 : r < 1) (hαtop : 0 < αtop st.x) {floor : ℝ} (hfl : 0 < floor)
    (hfloor : floor ≤ αmin st.x) :
    Nonempty (LSOut P η D r αtop αmin S st) ∧ ∀ o : LSOut P η D r αtop αmin S st,
      o.trials ≤ 1 + S.pmax + Jmin r (αtop st.x) (αmin st.x) ∧
      o.trials ≤ 1 + S.pmax + Jmin r (αtop st.x) floor

theorem ls_terminates_flooredRule {r : ℝ} {αtop base : X → ℝ} (S : SocRule X) (st : FSt X)
    (hr0 : 0 < r) (hr1 : r < 1) (hαtop : 0 < αtop st.x) {floor : ℝ} (hfl : 0 < floor) :
    Nonempty (LSOut P η D r αtop (flooredAlphaMin base floor) S st) ∧
      ∀ o : LSOut P η D r αtop (flooredAlphaMin base floor) S st,
        o.trials ≤ 1 + S.pmax + Jmin r (αtop st.x) floor
```
Both bounds are stated; `Jmin r a α_min ≤ Jmin r a floor` is `Jmin_anti`. The hypothesis is
pointwise (`floor ≤ αmin st.x`); the lead's "for all `x`" form implies it.

(ii) The cap. **CORRECTED 2026-12-16 (lead's correction; the lead's report, no code anchor).**
The first version capped ALL evaluated points (trial and SOC points) at `N`. The lead reports that
hven's cap counts LADDER RUNGS: the loop is "for `j = 0, 1, …`" with the cap test `j ≥ N` for
`j > 0`, so it counts the rungs `0..N−1`, the first trial included; the second-order corrections
run inside `j = 0` and are not counted; and `α_min` is tested BEFORE the cap, so at the same `j`
the `α_min` exit wins. The trial-count `LSOutCap` is REPLACED (not kept beside the new one).
**Modelling choice**: the search is deterministic, so the capped loop IS the uncapped trace cut at
rung `capIdx N = max N 1` (the cap test never runs at `j = 0`, so `N = 0` acts as `N = 1`).
`LSOutCap` wraps `LSOut` instead of re-indexing the trace: `done o` when `o.EndsBy N` (`first` and
`soc` always; `rung j` iff `j < capIdx N`; `restore j` iff `j ≤ capIdx N`, the `α_min` exit
winning at the same rung) or `capped` (no uncapped trace ends before the cap — it ends later, or
never, as `LSOut` may be empty), with `rungs = capIdx N` and `trials = socCount + capIdx N`.
`lsOutCap_unique`; `ls_capped_terminates` (the cap alone: rungs `≤ capIdx N`, points
`≤ pmax + capIdx N`, no hypotheses at all); helpers `lsOut_trials_le_rungs` (`trials ≤ pmax +
rungs`), `lsOutCap_trials_le_rungs`, `lsOut_rungs_le` (`rungs ≤ 1 + Jmin`), `lsOut_not_endsBy_le`.
```lean
theorem ls_capped_floored {r : ℝ} {αtop αmin : X → ℝ} (S : SocRule X) (st : FSt X) {N : ℕ}
    (hN : 1 ≤ N) (hr0 : 0 < r) (hr1 : r < 1) (hαtop : 0 < αtop st.x) {floor : ℝ}
    (hfl : 0 < floor) (hfloor : floor ≤ αmin st.x) :
    Nonempty (LSOutCap P η D N r αtop αmin S st) ∧
      ∀ c : LSOutCap P η D N r αtop αmin S st,
        c.rungs ≤ min (1 + Jmin r (αtop st.x) floor) N ∧
        c.trials ≤ S.pmax + min (1 + Jmin r (αtop st.x) floor) N ∧
        (1 + Jmin r (αtop st.x) floor ≤ N → ¬ c.IsCapped)

theorem ls_cap_dead {r : ℝ} {αtop αmin : X → ℝ} (S : SocRule X) (st : FSt X) {N : ℕ}
    (hr0 : 0 < r) (hr1 : r < 1) (hαtop : 0 < αtop st.x) {floor : ℝ} (hfl : 0 < floor)
    (hfloor : floor ≤ αmin st.x) (hN : 1 + Jmin r (αtop st.x) floor ≤ N) :
    ∀ c : LSOutCap P η D N r αtop αmin S st, ¬ c.IsCapped

theorem Jmin_half_floor_le {a : ℝ} (ha0 : 0 < a) (ha1 : a ≤ 1) :
    Jmin (1 / 2) a (1 / 10 ^ 12) ≤ 39

theorem ls_cap_dead_default {αtop αmin : X → ℝ} (S : SocRule X) (st : FSt X)
    (hαtop0 : 0 < αtop st.x) (hαtop1 : αtop st.x ≤ 1) (hfloor : 1 / 10 ^ 12 ≤ αmin st.x) :
    ∀ c : LSOutCap P η D 100 (1 / 2) αtop αmin S st, ¬ c.IsCapped
```
`ls_capped_floored` needs `N ≥ 1` only for its `min` form (rung `0` is always evaluated). The
lead reports a real run observed ending after exactly `40` rejected rungs at a feasible point,
`40 = 1 + 39`, the behaviour `floored_restore_at_feasible` describes (the floored rule restores at
`θ = 0`); with the cap `100` the cap is dead there (`ls_cap_dead_default`).

(iii) What the floor costs — RULE-LEVEL countermodel:
```lean
theorem floored_restore_at_feasible :
    ∃ (P : FilterParams) (η : ℝ) (D : LSData ℝ) (st : FSt ℝ) (S : SocRule ℝ) (αtop : ℝ → ℝ)
      (γα floor : ℝ) (gd : ℝ → ℝ)
      (o : LSOut P η D (1 / 2) αtop
        (flooredAlphaMin (fun x => P.alphaMin γα (D.meas x).θ (gd x)) floor) S st),
      0 < η ∧ 0 < γα ∧ 0 < floor ∧ D.Linear gd ∧ (curM D st).θ = 0 ∧ gd st.x < 0 ∧
      0 < αtop st.x ∧ P.alphaMin γα (curM D st).θ (gd st.x) = 0 ∧ o.IsRestore ∧
      ¬ 0 < (curM D st).θ
```
Data: smooth and feasible (`θ ≡ 0`, `φ(y) = −y + 4y²`, model slope `−1` = the true slope), WB06
default constants (`η = 10⁻⁴`, `γ_α = 0.05`, `pmax = 4`, `κ_soc = 0.99`), `r = 1/2`, `αtop = 1`,
floor `1/4`. (18) is `0` there, so `α_min = 1/4`; the Armijo window is `α ≤ (1 − η)/4 < 1/4`; the
first trial, the four SOC points and the rungs `1/2`, `1/4` are rejected; `1/8 < 1/4` restores.
**For the lead, a fact the code needs: the floored rule's restoration request does not imply
infeasibility.** `lsOut_restore_theta_pos` is FALSE for the floored rule; any consumer that reads
`θ > 0` from a restore request (as `Commit.restore`'s `hθ` does) needs it from elsewhere. On the
same data the un-floored rule accepts the rung `1/8` (`ls_window_attained`).

## Corrections and changes against the approved draft

No approved statement was false. Changes:
1. `window_at_feasible`: statement unchanged. The draft's `ᾱ = min(1, (1−η)(−s)/Cφ, τ/Cθ)`
   implicitly assumed `η ≥ 0` (the trial must also satisfy `φ_t ≤ φ(x)` for the margin argument);
   the signature allows `η < 0`, so the proof uses `ᾱ = min(1, min(1, 1−η)(−s)/Cφ, τ/Cθ)`.
2. `ls_bound_attained` moved to the consistency module (namespace `LSTerm.Consistency`).
3. `ls_no_outcome_without_window`: as approved; the witness uses the WB06 default constants and
   `pmax = 4`.
4. Added (not in the draft): `window_le_iff`, `Jmin_anti`, `rung_lt_rung`, `socCount_le`,
   `ls_exists_of_event`, `lsOut_restore_alphaMin_pos`, `alphaMin23`, `lsOut_restore_theta_pos23`,
   `switching_at_feasible`, `alphaMin_feasible`, the floored corollary and the cap (ruling (d)),
   `floored_restore_at_feasible`, the fm-data lemmas, and the consistency module.
5. SOC-vocabulary ruling: `SocReached` lost its filter clause; added `SocReachedA57`,
   `socReachedA57_socReached`, `socReached_down`, `socCount_of_soc_accept`,
   `soc_two_trials_htype_main`; `soc_one_trial_htype` → `soc_one_trial_htype_A57`.

## The explicit bound, and why floor

Rung `j ≥ 1` is evaluated iff `α_min ≤ αtop·r^j` (STRICT `<` restores). With
`q = log(α_min/αtop)/log r`, the evaluated rungs after the first trial are exactly `j = 1..⌊q⌋₊`,
so `J = Jmin = ⌊q⌋₊`; `α_min ≥ αtop` gives `J = 0`. `⌈q⌉₊` is valid but over-counts by one when
`q ∉ ℤ`. Under the `≤` reading (WB06 prose next to (23)) `⌊q⌋₊` stays an upper bound. **Total trials
≤ 1 + p_max + J**, attained. Window: the first rung at or below `ᾱ` is `Jwin = ⌈log(ᾱ/αtop)/log r⌉₊`.

**The two cases.** The real split is `α_min(x) > 0` versus `α_min(x) = 0`, not `θ > 0` versus
`θ = 0`. `α_min > 0`: `ls_terminates_alphaMin`, UNCONDITIONAL. Under (18) this holds when `θ > 0`
(`alphaMin_pos`, needs `γ_α > 0`) and when `gᵀd ≥ 0`. `α_min = 0` (under (18): `θ = 0 ∧ gᵀd < 0`):
the α_min exit never fires; `ls_terminates_window` is a CONDITIONAL SCHEMA on `hwin`, which cannot be
dropped (`ls_no_outcome_without_window`); `window_at_feasible` derives it from IL7-type rows plus a
filter margin (conditional too). The FLOOR removes this case: with `α_min ≥ floor > 0` termination
is unconditional (corollary (i)), at the price of (iii).

## Hypotheses and satisfiability (rule 6)

- `hr0`, `hr1`: WB06 fixes `r = 1/2` (A-5.10). WB05's `[τ₁, τ₂]` is not covered.
- `hαtop`: WB06 (15a) defines `α_max` as a max over `(0, 1]`. Taken as given.
- `hαmin`: discharged by `alphaMin_pos` for (18) at `θ > 0`; for the floored rule by the floor.
- `hwin` (CONDITIONAL): satisfiable (witness 2). `window_at_feasible`'s rows hold for smooth data
  with bounded `d`; `hmargin` holds when `F` is `F₀` plus finitely many open quadrants with corners
  `θ_i > 0` and `(0, φ(x)) ∉ F` (WB05 Lemma 4 (29)). Compactness and the constraint qualification
  enter only through the IL7 constants (as in `wb_accept_window`).
- `hκ : κ_soc ≤ 1 − γ_θ`: holds at the WB06 defaults (`0.99 ≤ 1 − 10⁻⁵`).
- `hfl`, `hfloor`: a positive floor, as the lead describes the code; no value is claimed.

## Consistency witnesses (rule 5; `IpmLineSearchConsistency`, RULE-LEVEL)

1. `ls_bound_attained`: the draft's witness (`X = ℕ`, (18) with `γ_α = 1/2`, `J = 4`, `pmax = 2`),
   first trial f-branch rejection, two SOC trials, h-type rejections, restore; `7 = 1 + 2 + 4`.
2. `ls_window_attained`: smooth feasible data, un-floored (18) (`α_min = 0`), window
   `(1 − η)/4`, `Jwin = 3`, rung `1/8` accepted f-type after four SOC trials; `8 = 1 + 4 + 3`.
   `window_at_feasible` fires with `Cθ = 1`, `Cφ = 4`, `τ = 1`.
3. `ls_floored_attained`: the same data with floor `1/4`: restore at `θ = 0`,
   `7 = 1 + 4 + Jmin(1/4) = 1 + 4 + min(Jmin, Jwin)` (so `ls_terminates_min`'s hypotheses hold at
   once and its bound is attained), `3 = 1 + Jmin(1/4)` rungs; the RUNG cap `N = 2` fires after
   `2 = min(3, 2)` rungs and `6 = 4 + min(3, 2)` points (both capped bounds attained); the cap
   `N = 3` is dead (`ls_cap_dead`). (The trial-cap version used `N = 5`, firing at `5 = min(7, 5)`.)
`ls_consistent_fires` applies `ls_terminates_alphaMin`, `ls_terminates_window`, `ls_terminates_min`,
`ls_terminates_floored`, `ls_capped_floored`, `ls_cap_dead` and `window_at_feasible` to these data.

**Unexercised:** an accepted first trial; an SOC accept; an h-type accept; a filter rejection
(every filter is `∅`); an SOC loop stopped by the `κ_soc` test or the filter; `pmax = 0`;
`soc_one_trial_htype_A57`'s regime and `SocReachedA57`; window plus restore; `θ > 0` with a window;
`lsOut_restore_theta_pos23`; a cap firing on an empty `LSOut`; `r ≠ 1/2`; `αtop` varying with `x`;
eval errors (modelled only as rejections). Degenerate: in witness 1 the trial point does not depend
on `α`; in witnesses 2–3 all SOC points coincide.

## Findings for the lead

1. **The floored rule's restoration request does not imply infeasibility**
   (`floored_restore_at_feasible`, RULE-LEVEL, smooth data, WB06 default constants). Anything
   downstream that assumes `θ > 0` at a restore request (the restoration phase, `Commit.restore`'s
   `hθ`) needs another source for it, or the floor must not fire at `θ = 0`.
2. **SOC accepts are outside the reviewed `Commit`** (unchanged); they are in `CommitS`
   (`IpmV021Soc`, `notes/ipm-v021-soc-statements.md`).
3. **`p_max = 0`** reads as "no SOC" (ruling (a), the lead's report of the code).
4. **h-type regime at `α_{k,0}` with `κ_soc ≤ 1 − γ_θ`: at most one SOC trial**
   (`soc_one_trial_htype_A57`), UNDER THE A-5.7 RULE ONLY; the bound tightens to `2 + J` there.
   Under the main rule (the loop continues after a filter rejection) it fails
   (`soc_two_trials_htype_main`).
5. **Units.** `J` depends only on `α_min/αtop`; `α_min` computed in `α/α_max` units is not
   `α_min^abs/α_max`. Rule 8: `α_min` must read the same absolute slope as the switching test and
   the model.

## Tolerance gaps (rule 7) and not covered

- Exact ℝ throughout. Floating point can put a rung on either side of `α_min`, and `r^j` is
  computed by repeated multiplication; `Jmin` matches a code loop counter only up to rounding at
  the boundary rung. Not modelled: the toleranced filter test, the toleranced θ comparisons in the
  SOC gate and the `κ_soc` test, `<` versus `≤` at A-5.10 beyond the strict reading.
- Abstracted: the θ_min gate of WB06 Case I (inherited from `Filter.switching`); the SOC direction
  (26)/(27) and its step (28) (oracle `pt`); the SOC gate on an UN-EVALUABLE first trial (WB06 goes
  straight to A-5.10 there; the model reads the gate on `D.meas`, which is total). Modelled: A-5.8
  reads (19)/(20) at `α_{k,0}`.
- NOT covered: the watchdog; the tiny step (§3.9); soft restoration (§3.3.2); μ updates and the
  filter reset; the `α_max` computation (15a) (`αtop` is given); filter augmentation A-7/A-9 and
  which α A-7 reads after an SOC accept; WB05's variable backtracking factor; the restoration phase
  itself; the floor's value and the cap's value (concepts only).

## Effort

Estimate ≈750 Lean lines. Actual: ≈830 lines of Lean code excluding docstrings and blank lines
(`IpmLineSearchTermination.lean` 977 lines and `IpmLineSearchConsistency.lean` 321 lines in all).
The estimate did not include the floored corollary, the cap, the (23) sibling, the SOC-vocabulary
change with its countermodel, or the two extra witnesses; the approved items alone came in under
it. One session.
