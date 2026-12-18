# Filter line-search termination (absolute units, first-trial SOC): statements, decisions, proofs

Status: statements APPROVED 2026-12-16 with decisions (a)–(g) below; **PROVED; REVIEWED 2026-12-17**
(PROCESS rule 2). Modules: `GlobalizationProofs/IpmLineSearchTermination.lean` (the rule, the
theorems, the floored corollary, the cap, the bridges, two countermodels) and
`GlobalizationProofs/IpmLineSearchConsistency.lean` (rule 5 witnesses). Kind (B): theorems about an
ABSTRACT line-search rule; **no hven code is cited or claimed** (no file, line or constant name;
no merged sha was available when this was written). Exact reals (rule 7). Contract sheet:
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
  decision (b)):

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

## Decisions (2026-12-16, binding)

- (a) `p_max = 0` reads as "no SOC" (`SocReached` needs `1 ≤ p ≤ pmax`). As stated on 2026-12-16, this is
  how the code behaves: no correction is built at `p_max = 0`. ACCEPTED. (The literal A-5.9 with
  `p_max = 0` would not bound the SOC loop: A-5.5 sets `p ← 1`, so `p = p_max` never fires.)
- (b) Every WB05 number checked (table above).
- (c) An UN-EVALUABLE trial is modelled as NOT `Acceptable`; as stated on 2026-12-16, the code counts it
  as a rejected rung. Stated in the module header and in `LSOut`'s docstring. The termination
  theorems read acceptance only through excluded middle, so eval-error rejections are covered;
  `hwin` excludes eval errors inside the window.
- (d) The floored corollary, (i)–(iii), below.
- (e) `Commit` is NOT changed. `lsOut_ladder_commit` covers only non-SOC, non-restore outcomes;
  its docstring points to `CommitS` and `SocCommit.lsOut_commitS` (`IpmV021Soc`,
  `notes/ipm-v021-soc-statements.md`).
- (f) Rule 5 witnesses in a NEW module, `IpmLineSearchConsistency` (below).
- (g) This note, README rows (reviewed 2026-12-17), the contract sheet.
- (SOC vocabulary, a later decision of 2026-12-16, applied before finalising.) The MAIN `SocReached` has NO
  A-5.7 filter clause: as stated on 2026-12-16, hven's loop continues after ANY rejection of a
  corrected point (filter included) while `p < p_max` and `θ(x_soc) ≤ κ_soc·θ_old`. No paper or
  code is cited for this; it is a statement of hven's behaviour (2026-12-16), not read from code here. The A-5.7 version is kept as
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
  floor`, `LSOutCap` (the hard cap on LADDER RUNGS, below; corrected 2026-12-16),
  `LSOut.rungs` (`1`, `1`, `1 + j`, `j`), `capIdx N := max N 1`, `LSOut.EndsBy`.

## Theorems (all PROVED; signatures verbatim in the module)

Approved, unchanged in statement:
- `rung_ge_iff`, `rung_le_window` (now via the new `window_le_iff : Jwin r a ᾱ ≤ n ↔ a * r ^ n ≤ ᾱ`).
- `lsOut_unique` (no hypotheses).
- `ls_terminates_alphaMin` — **UNCONDITIONAL; the explicit bound**:
  `0 < r < 1`, `0 < αtop st.x`, `0 < αmin st.x` ⟹ `Nonempty LSOut ∧ ∀ o, o.trials ≤ 1 + pmax + Jmin`.
- `ls_terminates_window` — **CONDITIONAL SCHEMA** on `hwin`; `ls_terminates_min`.
- `lsOut_restore_theta_pos` — for the UN-FLOORED W&B05 (18) rule only (docstring restricted, decision
  (d)(iii)); NEW sibling `lsOut_restore_theta_pos23` for WB06 (23) at any `θ_min`; both via the new
  `lsOut_restore_alphaMin_pos` (a restore forces `α_min > 0`).
- `lsOut_restore_hrej`, `lsOut_ladder_commit` (bridges to the reviewed `Commit`).
- `window_at_feasible` — **CONDITIONAL SCHEMA** (statement unchanged; see "Corrections").
- `soc_one_trial_htype` (kept, RENAMED `soc_one_trial_htype_A57` and stated for `SocReachedA57`
  by the SOC-vocabulary decision; countermodel for the main rule: `soc_two_trials_htype_main`).
- `ls_no_outcome_without_window` — RULE-LEVEL countermodel (WB06 default constants, flat data,
  `pmax = 4`, `κ_soc = 0.99`; every trial and SOC point fails Armijo; `LSOut` is empty).
- `ls_bound_attained` — concrete witness, now in `IpmLineSearchConsistency` (full name
  `GlobalizationProofs.IpmV021.LSTerm.Consistency.ls_bound_attained`), the draft's data exactly.

### The floored corollary (decision (d)), verbatim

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
pointwise (`floor ≤ αmin st.x`); the "for all `x`" form stated on 2026-12-16 implies it.

(ii) The cap. **CORRECTED 2026-12-16 (as stated, no code anchor).**
The first version capped ALL evaluated points (trial and SOC points) at `N`. As stated on 2026-12-16,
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
A real run was reported (2026-12-16) as observed ending after exactly `40` rejected rungs at a feasible point,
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
**A fact the code needs: the floored rule's restoration request does not imply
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
   `switching_at_feasible`, `alphaMin_feasible`, the floored corollary and the cap (decision (d)),
   `floored_restore_at_feasible`, the fm-data lemmas, and the consistency module.
5. SOC-vocabulary decision: `SocReached` lost its filter clause; added `SocReachedA57`,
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
- `hfl`, `hfloor`: a positive floor, as the code was described on 2026-12-16; no value is claimed.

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

## Findings

1. **The floored rule's restoration request does not imply infeasibility**
   (`floored_restore_at_feasible`, RULE-LEVEL, smooth data, WB06 default constants). Anything
   downstream that assumes `θ > 0` at a restore request (the restoration phase, `Commit.restore`'s
   `hθ`) needs another source for it, or the floor must not fire at `θ = 0`.
2. **SOC accepts are outside the reviewed `Commit`** (unchanged); they are in `CommitS`
   (`IpmV021Soc`, `notes/ipm-v021-soc-statements.md`).
3. **`p_max = 0`** reads as "no SOC" (decision (a), the code as stated on 2026-12-16).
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
- Abstracted: the θ_min gate of WB06 Case I — CORRECTED in the repair round 2026-12-17: it was
  NOT inherited (`Filter.switching` is W&B05 (9), ungated); it is now in the model
  (`IpmV021Gate`, section "Repair round 2026-12-17" below); the SOC direction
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
it.

## Repair round 2026-12-17 (reviewed 2026-12-17; statements written before the proofs)

Review of `09e676d70` (independent, PART 1 no, PART 2 no): F1/F2 (θ_min gate missing), F3 (SOC after an
evaluation error) blocking; F4–F6 non-blocking. All accepted. Code pin for this
round: `a0a8f9b14` (review notes kept outside the repository). Cited by file:line.

### F1/F2: the θ_min gate, in the model

Code (`a0a8f9b14`):
- `src/ipm/ipm_solver_globalization.cpp:2219-2224` (`compute_switching_holds`): (19) is tested
  only when `current.infeasibility <= theta_min_` AND `m_f > 0`; otherwise switching is false.
  `:2298-2315`: switching true → f-type (Armijo); false → h-type (`is_h_type_progress_acceptable`).
  This is WB06 A-5.4 (and A-5.8 for a corrected point): Case I needs `θ(x_k) ≤ θ_min` AND (19).
- θ_min: `:2260-2264` sets `θ_min = 10⁻⁴·max(1, θ₀)` lazily from the first current iterate of a
  phase (`switching_acceptance.h:27` `kThetaMinFact = 1e-4`), so `θ_min > 0`. Under the key
  `ipm.line_search_alpha_min` the pair is fixed for the phase (`ipm_solver.cpp:1250`,
  `set_fixed_switching_bounds`; `ipm_solver_globalization.cpp:2170-2176`: a μ-event `reset()`
  keeps it) and is put back at a restoration return (`ipm_solver.cpp:1256-1258`). So within one
  barrier subproblem θ_min is ONE positive constant: in Lean a parameter `θmin : ℝ` with the
  hypothesis `0 < θmin` where a theorem needs it.
- `α_min` (23) reads the same θ_min (`:2516`, `switching_theta_min`), already `alphaMin23`.

Lean (new module `IpmV021Gate`):
- `gateOpen : Option ℝ → ℝ → Prop` (`none` → True: W&B05 (9), no gate; `some t` → `θ ≤ t`).
- `FilterParams.gswitching g cur m α := gateOpen g cur.θ ∧ P.switching cur m α` and
  `FilterParams.gstrategy g region` (the filter strategy with `gswitching` as its switching test).
  `gstrategy_none : P.gstrategy none R = P.strategy R` — the ungated rule is the special case.
- Proof device `LSData.gated g D`: same measures and trials; model value `D.model x α` where the
  gate is open, and `α·|D.model x 1|` where it is closed (nonnegative for `α ≥ 0`, so (19) fails
  there; linear when `D` is). `gated none D = D` (rfl).
- Reading lemmas (the gate IS in the relations): for `α ≥ 0`,
  `acceptable_gated_iff : Acceptable (P.strategy R) η (D.gated g) st α ↔
     Acceptable (P.gstrategy g R) η D st α`, and `accPt_gated_iff` (AccPt on gated data ↔
  `(filter ∧ gswitching ∧ Armijo) ∨ (filter ∧ ¬gswitching ∧ (18))` on `D`). Hence
  `LSOut P η (D.gated (some θmin)) …`, `Commit P η (D.gated (some θmin)) …` and
  `CommitS P η (D.gated (some θmin)) …` ARE the gated line search, commit relation and SOC commits
  (A-5.4/A-5.8 Case I only below θ_min). Their f-branches read `D.model` (gate open there).
  **[Corrected in repair round 2 (review finding B1): true of the line search (acceptance) only.
  The gated `Commit`/`CommitS` augment on every Case-II accept; WB06 A-7 augments only when (19)
  without the gate or (20) fails. They are not WB06's rule; see "Repair round 2" below.]**
- Reviewed ungated statements (`Commit`, `v021_*`, `wb_theorem2`) are unchanged. **[Corrected in
  repair round 2: `Commit` and `v021_*` are unchanged; `wb_theorem2`'s statement is unchanged and
  its proof now goes through `wb_theorem2_of` (repair round 2). F3 changed the unreviewed
  `SocRule`, `SocReached`, `SocReachedA57`, `LSOut.soc`/`rung`/`restore` and
  `CommitS.socF`/`socH`.]**

New main statements (gated; hypotheses on the ORIGINAL data `D`/`Dc`):
- `ls_terminates_alphaMin_gated`, `ls_capped_floored_gated`: as the ungated ones (the termination
  theorems are generic in `D`; acceptance is read only through excluded middle).
- `lsOut_restore_theta_pos23_gated`: restoration only at `θ > 0` for (23) at the gate's θ_min.
- `v021SG_T1` [removed in repair round 2] (T1 for gated SOC-enabled runs), `v021SG_no_cycle` [removed in repair round 2] (`0 ≤ θmin`, IL4 on `D`),
  `v021SG_theta_tendsto` [removed in repair round 2] (IL1, IL3 on `D`), and
- `v021SG_theorem2` [removed in repair round 2] (WB05 Theorem 2 / WB06 Thm 3.x shape, at `αtop ≡ 1`): `0 < θmin`, hypotheses
  exactly `v021S_theorem2`'s on `Dc` (IL1, IL2, IL3, IL4, IL7θ, IL7φ), run of the GATED
  `CommitS`; conclusion `θ → 0` and `liminf χ = 0`. Gated `Commit` runs are covered through
  `commit_toS` (`v021G_theorem2` [removed in repair round 2]). Expected argument (brief): above θ_min every accepted step is
  h-type (sufficient reduction, filter augmented) [this sentence is the error that repair round 2
  corrected: above θ_min an accepted step is h-type, but the filter is augmented only when A-7's
  test fails, so a step accepted by (18) with (19) and (20) true leaves the filter unchanged
  (`IpmV021A7.ladderKeep_closed_gate`)]; IL2 is only used at `θ ≤ ε₁`, and
  `ε₁' = min(ε₁, θmin)` keeps the gate open there; IL7φ transfers because the closed-gate model
  value predicts no more decrease than the real one (`−α|s| ≤ −αs`).
- If any of these fails with the gate, the counterexample is reported, not a weaker statement.

Counterexample formalized (RULE-LEVEL, the reviewer's values): `γθ = γφ = ½`, `δ = 1`, `sθ = 2`,
`sφ = 1`, `θ = 1`, `φ = 0`, `θmin = 1/10`, `αtop = 1`, slope `−2`, `η = 1/10`, empty filter; first
trial `(1, 0)`, corrected point `(1, −¼)`. Ungated: an `LSOut.soc` and a `CommitS.socF` exist.
Gated: the corrected point is not `AccPt` (Case II, (18) fails), so no gated SOC outcome.

### F3: evaluation errors

Code (`a0a8f9b14`):
- `ipm_solver_globalization.cpp:1242-1256`: an `EvaluationError` at a trial → `evaluable = false`
  → α reduced and `continue`, BEFORE the SOC branch (`:1301-1329`, entered only in the `else` of
  an evaluated rejection). Also `soc.h:49-55` (`soc_should_trigger`) refuses when
  `theta_at_first_rejection < 0` (never set on an eval error). So: no SOC after an un-evaluable
  first trial (WB06, paragraph after A-9).
- A corrected point is tested by the ladder with `single_trial_` (`:1222-1225`): if it cannot be
  evaluated, the trial `continue`s and the next pass breaks, so it is NOT accepted and
  `theta_at_first_rejection` stays `−1`; `do_correction` returns `{false, ∞}` (`:1807-1811`) and
  `soc_should_continue` (`soc.h:72-77`) stops the loop; the ladder resumes at rung 1. A failed
  constraint re-evaluation at the corrected point (`:1819-1825`) and a non-finite corrected
  direction (`:1747-1748`) end the loop the same way. So an un-evaluable corrected point is
  rejected AND ends the SOC loop.

Lean (in place, `IpmLineSearchTermination`):
- `SocRule` gains `ev : X → Prop` (the point can be produced and evaluated).
- `SocReached p` (and `SocReachedA57 p`) gain: `S.ev (D.trial st.x (αtop st.x))` (first trial
  evaluable) and, for every `q < p`, `S.ev (S.pt st.x q)` (every earlier corrected point
  evaluable). `LSOut.soc` gains `hev : S.ev (S.pt st.x p)`; the rejection premise of `rung` /
  `restore` becomes `∀ p, SocReached … p → ¬ (S.ev (S.pt st.x p) ∧ AccPt … (S.pt st.x p))`.
- `CommitS.socF`/`socH` gain `hev : S.ev (S.pt st.x p)` (and get the first-trial clause through
  `SocReached`).
- Ladder rungs keep decision (c) (an un-evaluable rung is a rejected rung, represented through the
  total measure). New: `lsOut_soc_evaluable` (an SOC outcome has an evaluable first trial and an
  evaluable accepted corrected point), `no_soc_after_eval_error` (¬ev at the first trial ⇒ no
  outcome is SOC), `commitS_eval_error` (¬ev at the first trial ⇒ an unlabelled `CommitS` commit
  is a `Commit` commit). [Names corrected in repair round 2; the ladder-rung clause is superseded
  by N1 there: every ladder acceptance is `AccE`, evaluable AND acceptable.]

### F4 (report only), F5, F6

- F4: corrected sentence for `include/hven/detail/ipm/globalization/acceptance_mode.h:42-44`
  (no C++ change here): "The minimum step alone bounds a ladder at
  1 + floor(ln(1/alpha_min) / ln(divisor)) trials (a rung divisor^-j is tested while it is at least
  alpha_min) -- 40 at the default divisor 2 and the floor 1e-12 (1 down to 2^-39), but about
  27,600 at a divisor of 1.001."
- F5: `IpmLineSearchConsistency` inventory gains `α_min ≥ αtop` (`Jmin = 0`, new lemma
  `Jmin_eq_zero_of_le`), the cap `N = 0`/`1` (`capIdx 0 = capIdx 1 = 1`, lemma `capIdx_zero`), and
  the list of generic declarations the witnesses do not apply.
- F6: README: `hfin` stays open because clear transitions are not `CommitS` steps; the outer clear
  count is stashed at a feasibility entry and restored at the return
  (`ipm_solver_globalization.cpp:2780`, `:2831` @ `a0a8f9b14`), so nested restoration does not
  re-arm it.

### Tolerance gaps of this round (rule 7)

Exact reals. The code compares `θ ≤ θ_min` in floating point (`:2219`), tests (19) as
`α·(m_f/α)^{s_φ} > δθ^{s_θ}` with `std::pow` (`:2220-2223`), and uses the toleranced Armijo
under the key (`:2234-2238`, roundoff relaxation); the model's gate, (19) and (20) are exact.
θ_min is a constant of the model; the code's lazy derivation from θ₀ is not modelled.
Evaluability is a free predicate: what makes a point un-evaluable (an `EvaluationError`, a
non-finite direction) is not modelled.

### Consistency witnesses of this round (rule 5; `IpmV021GateConsistency` [removed in repair round 2], RULE-LEVEL; file deleted in repair round 2, successor `IpmV021A7Consistency`)

- `gaRun` (ABOVE θ_min): θ ≡ ½ > θmin = ¼ for ever, slope −1, `φ_n = −n/4`; every commit a gated
  first-rung h-type accept that the ungated rule REJECTS (Armijo fails), so the run is gated-only.
- `gcRun` (CROSSES θ_min): `θ_n = 2^{−(n+1)}`, `φ_n = 2^{−n}`, slope `−2^{−n}`, θmin = ¼: commit 0
  is h-type (gate closed, (19) holds), commits `n ≥ 1` are f-type (gate open).
- Both fire the gated schemas they satisfy (T1, no-cycle; θ → 0 for `gcRun`).

### State at hand-back (2026-12-17)

All statements of this section are PROVED as written, with these name changes: the SOC-commit
reading lemma is `commitSG_none_cases` [removed in repair round 2] (it covers `socF` and `socH`); the evaluability lemmas are
`lsOut_soc_evaluable` and `no_soc_after_eval_error` (PART 1) and `commitS_eval_error` (PART 2);
F5's lemma is `Jmin_eq_zero_of_le`. Extra: `window_at_feasible_gated`, `alphaMin23_of_le`,
`gated_linear`, `gated_L4`, `critGated_toLS` (all three [removed in repair round 2]). Nothing failed with the gate, so there is no
counterexample about the method beyond the review's own trace, which is formalized as
`review_soc_counterexample` (kept, restated for `CommitA7`; it shows the UNGATED model admits it and the gated one refuses it).
Open: a formal `CritData` witness for `v021SG_theorem2` [removed in repair round 2] (as before); the gated rule's witnesses
do not exercise backtracking or a gated SOC accept; ladder-rung evaluation errors stay modelled
through the surrogate (decision (c)). Reviewed 2026-12-17: everything in this section.

## Repair round 2 2026-12-17 (reviewed 2026-12-17)

Independent review of the repair round (blocking B1; N1, N3 and documentation points). Code pin
`f17626a06` (branch `v021-ipm-default`), read with `git show`.

### B1: WB06 A-7, the conformed commit relation

Code (`f17626a06`, `src/ipm/ipm_solver_globalization.cpp`): acceptance is unchanged
(`is_iterate_acceptable` `:2247-2341`; Case I `:2302-2316`, Case II `:2319-2339`; the gated (19)
`compute_switching_holds` `:2202`, parameter `theta_min_gate`). The A-7 verdict
`accepted_step_satisfies_switching_and_armijo_` is true on a Case-I accept (`:2308`) and, on a
Case-II accept, `published_filter_augmentation_ && (19) WITHOUT the gate && (20)` (`:2333-2336`);
`FilterAcceptance::register_accepted_step` (`:2671-2706`) augments on an h-type accept whose
verdict is false. For an accepted SOC, (19)/(20) are read with the first step length and the
original slope at the corrected point's measures (Ipopt). Off the key
(`ipm.line_search_alpha_min`), there is no `α_min` test: the ladder is capped, and the untested
rung is committed only with restoration off (`switching_acceptance.h:104-108`), otherwise
recovery takes the exhausted ladder. The off-key filter update IS "every h-type accept augments".
[Updated 2026-12-17, stricter-update option: the stricter update, augment on every Case-II accept, is again a code path, as an option: `ipm.filter_augment_above_theta_min` (experimental key 27, off by default; the stricter update), with `ipm.line_search_alpha_min` on (anchors at `b9d121bbd` in the section "The stricter filter update as an option" below). Its relation is `IpmV021Gated.CommitGated` (`CommitA7`'s acceptance with N1/N3, `α_min` rule, second-order correction and restoration), not these removed relations; A-7 stays the default.] The former gated relations (augment on every Case-II accept, `α_min` test) matched neither WB06
A-7 nor the on-key code; what differs off the key is the second-order correction (run after the
whole ladder, with its own backtrack on the corrected direction) and the exhausted-ladder
outcomes. They are REMOVED (`commitSG_none_cases`,
`v021SG_T1`, `v021SG_no_cycle`, `v021SG_theta_tendsto`, `v021SG_theorem2`, `v021G_theorem2`, the
transfer lemmas `gated_linear`, `gated_slope_abs`, `gated_L4`, `critGated_toLS`, and the
`IpmV021GateConsistency` witnesses).

Ladder stops without a constructor: `CommitA7.restore` needs every rung at or above `α_min`
rejected, but the code's ladder can also stop at `kLineSearchMaxTrials = 100`
(`ipm_solver_globalization.cpp:1232-1235`; `solver_context.h:63-65` @ `f17626a06`) and go to
restoration (only with a backtrack divisor near 1). No constructor covers that commit; the
termination theorem excludes restoration and is unaffected.

Lean, new module `IpmV021A7` (all statements on the ORIGINAL data):
- `AccG` (evaluable gated acceptance), `AccPtG`, `SocReachedG`, `A7Keep` (ungated (19) and (20) at
  the accepted step), `CommitA7` (`ladderKeep`/`ladderAug`, `restore`, `exc`,
  `socKeep`/`socAug`), `LRunA7`.
- Reading lemmas: `accPtG_keep_cases` (kept ⇒ Case I at an open gate, or Case II at a closed gate
  with (19), (20)), `accPtG_aug_cases` (augmented ⇒ (18), and ¬(19) or a closed gate with (19),
  ¬(20)), `ladderKeep_closed_gate` (the new case: filter unchanged, (18), `m < 0`, Armijo
  decrease), `accG_of_open_ftype`, `accG_of_htype`, `accG_closed_iff`, `acceptable_open_iff`,
  `accPtG_open_iff`, `accE_gated_iff`, `accPt_gated_iffG`, `socReached_gated_iff`.
- Line search: `lsOut_commitA7` (every non-restore outcome of the gated `LSOut` is a `CommitA7`
  commit; no coherence hypothesis), `v021A_ls_terminates` (termination with the bound, unique
  trace, and the bridge).
- T1: `commitA7_none_form`, `commitA7_none_lands_admissible`, `commitA7_shape_step`,
  `commitA7_mono_step`, `v021A_T1`, `v021A_T1_mono` (no new hypothesis).
- `commitA7_none_ptStep` (`0 ≤ θ_min`): every unlabelled commit is a `SocCommit.PtStep`.
  `v021A_no_cycle`, `v021A_theta_tendsto` (`0 ≤ θ_min`, otherwise `v021S_*`'s hypotheses).
- Theorem 2: `commitA7_open_commitS` (at an open gate a conformed commit is a `CommitS` commit,
  given `hcoh`), `v021A_margin`, `lrunA7_none_excOK`, `v021A_theorem2` (`0 < θ_min`, the IL rows
  of `v021S_theorem2`, and the NEW `hcoh`: at `θ_k ≤ θ_min`, every ungated-acceptable trial in
  `(0, 1]` is evaluable — needed because IL6 is rejection by the test itself, which an
  un-evaluable but model-acceptable rung would not give).
- Supporting (statements unchanged where they existed): `SocCommit.PtStep`,
  `ptStep_lands_admissible`, `ptStep_shape`, `ptRun_no_cycle`, `ptRun_theta_tendsto`,
  `v021S_liminf_of`; `FilterCriticality.wb_fTail_false_of`, `wb_fTail_crit_tendsto_of`,
  `wb_nonopt_eventually_fstep_of`, `wb_theorem2_of` (FilterInit replaced by the run facts its proof
  reads); `wb_fTail_false`, `wb_fTail_crit_tendsto`, `wb_nonopt_eventually_fstep`, `wb_theorem2`
  keep their statements and now go through the `_of` forms.

### N1: evaluability is part of acceptance

`AccE P η D S st α := S.ev (D.trial st.x α) ∧ Acceptable …`; every acceptance clause of `LSOut`
(`first`, the `hrej0`/`hprev` rejections, `rung`'s `hacc`) reads `AccE` (code `:1245-1255`: an
un-evaluable trial is rejected before the test). Consequences: `ls_exists_of_event`,
`ls_terminates_window`, `ls_terminates_min` read their window/event in `AccE`;
`lsOut_restore_hrej` concludes `¬ AccE`; the bridges to the ungated relations
`lsOut_ladder_commit`, `lsOut_commitS` gain the coherence hypothesis `hcoh` (an acceptable trial
is evaluable), because `Commit`/`CommitS` reject by `Acceptable` alone. `CommitA7` carries
evaluability in `AccG`, so its bridge needs none.

### N3: the first `κ_soc` reference

`socθold D αtop S x 1 = θ(x(αtop x))`, the rejected FIRST TRIAL (code: `soc_run_loop` receives
`theta_at_first_rejection`, `:1834`; Ipopt `TrySecondOrderCorrection`); WB06 A-5.5 prints
`θ(x_k)`. `soc_one_trial_htype_A57`'s `κ_soc` hypothesis is restated at the first trial's θ.

### Witnesses (`IpmV021A7Consistency`, RULE-LEVEL)

`gc` (commit 0: gate closed, (18), (19), (20): filter unchanged; then gate-open f-type; T1, no
cycle, `θ → 0` fire), `ga` (gate closed, (19), ¬(20): augmented; T1, no cycle fire), `ho` (gate
open, h-type, augmented), `so` (an accepted SOC, kept, and the gated `LSOut.soc` outcome),
`review_soc_counterexample` restated for `CommitA7`. No `CritData` witness for `v021A_theorem2`.

## The stricter filter update as an option (2026-12-17; REVIEWED 2026-12-17)

The stricter update (augment on every step accepted by Case II; keep iff the step is a Case-I
step) is again a code path: `ipm.filter_augment_above_theta_min` (experimental key 27, off by
default; the stricter update), with `ipm.line_search_alpha_min` on (the key is refused without
it). A-7 stays the default. Code anchors at `b9d121bbd` (each read against the Lean definition; none disagrees):
`src/ipm/ipm_solver.cpp:1269-1278` (only under `ipm.line_search_alpha_min`, `set_published_filter_augmentation(!filter_augment_above_theta_min)`: key off is `A7Keep`, key on is `CaseIKeep`);
`src/ipm/ipm_options.cpp:373-380` (the key is refused when `ipm.line_search_alpha_min` is off, so `CommitGated` is always on the `CommitA7` acceptance path);
`src/ipm/ipm_solver_globalization.cpp:2304-2312` (an accept by the gated switching condition and Armijo keeps the filter, whatever the key: `CaseIKeep`);
`:2321-2341` (every other accept is H-type; its verdict is flag AND ungated (19) AND (20), so with the key on it is false and the filter is augmented: `commitGated_closed_aug`; with the key off it is the published test);
`:2707-2711` (augment iff `h_type` and not the verdict: the keep/augment split);
`:1795-1803` (an accepted second-order correction is judged by the same acceptance with the original step and slope: `socKeep`/`socAug`);
`switching_acceptance.h:162-163` and `:242-247`, `filter_acceptance.h:116-122`, `experimental_registry.h:385` (setter, verdict, rule statement, key 27).

The statements
below restore, for this code path, what the removed gated relations had (T1, no cycling, `θ → 0`,
Theorem 2), on `CommitA7`'s acceptance (N1 evaluability, N3 `κ_soc` reference), not on the
removed relations.

### Statements (`IpmV021Gated`)

- `CaseIKeep θmin st α y`: gated (19) (`θ(x_k) ≤ θ_min` and (19)) and (20) at `y`, judged at `α`.
- `KeepBetween θmin K`: `CaseIKeep ⊆ K ⊆ A7Keep`. `keepBetween_caseI`, `keepBetween_A7`.
- `CommitK K`: `CommitA7`'s constructors with `K` in place of `A7Keep`. `CommitGated :=
  CommitK (CaseIKeep θmin)`; `commitA7_iff_commitK`: `CommitA7 ↔ CommitK A7Keep`.
- Reading lemmas: `accPtG_keepK` (kept ⇒ not in the filter, (19), (20)), `accPtG_augK`
  (augmented ⇒ (18), not in the filter, ¬(19) or `θ_k > θ_min`), `keepK_open_iff`,
  `caseIKeep_open_iff`, `caseIKeep_closed`, `commitGated_closed_aug` (closed gate ⇒ augmented),
  `commitK_open_commitA7`, `commitA7_open_commitK` (open gate ⇒ the relations coincide).
- Bridge: `lsOut_commitK`, `lsOut_commitGated` (no hypothesis beyond `lsOut_commitA7`'s);
  `v021K_ls_terminates`, `v021G_ls_terminates` (those of `v021A_ls_terminates`).
- `v021K_T1`/`v021G_T1`, `v021K_T1_mono`/`v021G_T1_mono` (no hypothesis on θ_min, `r`, `αtop`);
  `v021K_no_cycle`/`v021G_no_cycle`, `v021K_theta_tendsto`/`v021G_theta_tendsto` (`0 ≤ θ_min`);
  `v021K_margin`; `v021K_theorem2`/`v021G_theorem2` (`0 < θ_min`, `hcoh`, IL rows). Exactly the
  hypotheses of the `v021A_*` counterparts; each hypothesis is used by the proof, and no claim is made that a weaker set would not suffice: `0 ≤ θ_min` makes an augmenting
  closed-gate step restoration-shaped, `0 < θ_min` opens the gate on the tail, `hcoh` serves the
  open-gate tail's rejection clauses as in `v021A_theorem2`.

Instances (added after the review): `v021K_T1_A7`, `v021K_no_cycle_A7`, `v021K_theta_tendsto_A7`, `v021K_theorem2_A7` carry exactly the statements of `v021A_T1`, `v021A_no_cycle`, `v021A_theta_tendsto`, `v021A_theorem2`, obtained from the generic theorems at `A7Keep` through `commitA7_iff_commitK`.

### Witnesses (`IpmV021GatedConsistency`, RULE-LEVEL)

`gc_rules_differ` (gate closed, (18), (19), (20): the stricter rule augments, every stricter
commit from that state augments; A-7 keeps, every `CommitA7` commit from that state keeps; the
filters differ), `gc_rules_agree` (gate open, Case I: one commit of both relations, filter kept),
`so_commitGated`, `so_lsOut_commitGated` (an accepted SOC at an open gate, kept by both; the
bridge applied), `gcG_run`/`gcG_fires` (a stricter run crossing θ_min: augmented at commit 0,
kept after; T1, no cycle, `θ → 0` fire). Not exercised: backtracking, `θ = 0`, exceptions,
restoration, an SOC accept at a closed gate, `socAug`, `v021G_theorem2` (no `CritData` witness).

### Places that name the option

`IpmV021Gated` (module docstring), `IpmV021GatedConsistency` (none, it names the rule only),
`IpmV021A7` and `IpmV021Gate` (module docstrings, the bracketed corrections),
`GlobalizationProofs/README.md` (the two bracketed corrections and the 2026-12-17 stricter-update
entry), this section and the bracketed correction above in this note,
`contracts/ipm-v021-targets.md` (e), `contracts/ipm-ls-termination-targets.md` (the struck row).
