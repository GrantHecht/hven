import GlobalizationProofs.IpmV021Commit

/-!
# Filter line-search termination in absolute units, with second-order correction at the first trial

**Status: PROVED; REVIEWED 2026-12-17 (independent review, signed off, no blocking finding; six wording points fixed in the repair commit; PROCESS rule 2; `GlobalizationProofs/README.md`, review record 2026-12-17).** Statements approved 2026-12-16 with decisions
(a)–(g) (`notes/ipm-ls-termination-statements.md`). Kind (B): theorems about an ABSTRACT
line-search rule. The rule is the one the statements note fixes; it is NOT a transcription of
any code as a whole, but the repair rounds of 2026-12-17 cite code anchors for single facts
(evaluation errors, the `κ_soc` reference, the θ_min gate) at `a0a8f9b14` and `f17626a06`, each
where it is used. Exact reals (rule 7).

**The rule (one line search from a state `st`; WB06 Algorithm A steps A-5.1–A-5.10, A-9).** The
first trial is the top rung `αtop x` (the fraction-to-boundary step `α_max`, WB06 (15a), given;
A-5.1). If it is not acceptable (A-5.3/A-5.4), up to `pmax` second-order corrections are tried at
that rung only (A-5.5–A-5.9, the corrected points abstract: `SocRule.pt`), each judged by the
switching condition and the Armijo right-hand side of the ORIGINAL model at `αtop x` (A-5.8, so
`AccPt`). Then the rungs `αtop x · r^j`, `j ≥ 1`, are tried (A-5.10; WB06 fixes `r = 1/2`); a
rung is first compared with `α_min` (STRICT `<`, as in A-5.10 and WB05 Algorithm I step 4.2) and,
if below, NOT evaluated: the search goes to restoration (A-9). Absolute units: the trial
parameter is the absolute step (`D.trial x α = x + α d`), and `α_min` is compared in the same
units (rule 8: it must read the same absolute slope as the switching condition and the model).

**Modelling choices** (each also stated where it is used):
* `pmax = 0` reads as "no SOC" (`SocReached` requires `1 ≤ p ≤ pmax`). The literal A-5.9 with
  `pmax = 0` would not bound the SOC loop (A-5.5 sets `p ← 1`, so `p = pmax` never fires). As stated on 2026-12-16,
  this reading is how the code behaves (no correction is built at `pmax = 0`), and it was
  accepted (decision (a)).
* An UN-EVALUABLE trial (an evaluation error) is a REJECTED trial (decision (c), 2026-12-16; WB06, the
  paragraph after A-9, rejects such a step size at once), and the relation says so itself
  (review finding N1, repair round 2): a ladder trial is accepted only when it is evaluable AND
  passes the test (`AccE`, read through `SocRule.ev`), so no model can accept an un-evaluable
  trial. Code @ `f17626a06`: an un-evaluable rung `continue`s to the next rung before the
  acceptance test and before the SOC branch (`ipm_solver_globalization.cpp:1245-1255`). An
  un-evaluable corrected point is rejected and ends the correction loop (`SocReached` needs every
  earlier corrected point evaluable; `LSOut.soc` needs its corrected point evaluable;
  `no_soc_after_eval_error`). The termination theorems read acceptance only through excluded
  middle, so they hold whatever the acceptance outcome of each rung is; the window `hwin` is
  stated with `AccE`, so it excludes eval errors inside the window.
* **The first `κ_soc` test follows the code, not WB06** (review finding N3, repair round 2):
  `socθold` for the first correction is `θ` of the rejected FIRST TRIAL `x_k(α_{k,0})`, as in
  Ipopt (`TrySecondOrderCorrection`) and hven (`soc.h`, the doc of `soc_run_loop`, @ `f17626a06`;
  `ipm_solver_globalization.cpp:1834` passes `theta_at_first_rejection`). WB06 A-5.5 sets
  `θ_old^soc ← θ(x_k)` instead. Under the A-5.5 gate `θ(x_k(α_{k,0})) ≥ θ(x_k)`, so the code's
  reference is the larger one and admits a second correction at least as often as the paper's;
  `soc_one_trial_htype_A57` is stated against the code's reference.
* SOC loop continuation: the MAIN rule `SocReached` continues after ANY rejection of a corrected
  point (the filter test included) while `p < pmax` and the `κ_soc` decrease holds; this is the
  behaviour stated for hven on 2026-12-16 (the shared-SOC-vocabulary decision). WB06's A-5.7
  abort on a filter rejection is the stricter `SocReachedA57`. The corrected-point oracle `pt`
  reads the point only, so `X` is the full iterate within one μ-phase.
* The un-floored `α_min` is W&B05 (18) (`FilterParams.alphaMin`) or WB06 (23) (`alphaMin23`).
  The FLOORED rule (a positive `α_min` floor, as the code was described on 2026-12-16; not read from code here) and a hard cap on
  LADDER RUNGS (the first trial included, SOC points not counted, the `α_min` test before the cap
  test at the same rung; corrected 2026-12-16) are modelled in the section "The floored rule and the
  hard rung cap".

**What is proved.**
* `ls_terminates_alphaMin` (UNCONDITIONAL; the explicit bound): with `0 < r < 1`, `αtop > 0` and
  `α_min > 0`, exactly one terminating trace exists and its trial count is at most
  `1 + pmax + Jmin`, `Jmin = ⌊log_r(α_min/αtop)⌋₊`. Attained (`IpmLineSearchConsistency`).
* `ls_terminates_window` (CONDITIONAL SCHEMA on the window `hwin`), `ls_terminates_min`.
* `ls_terminates_floored`, `ls_capped_terminates`, `ls_capped_floored`, `ls_cap_dead`,
  `ls_cap_dead_default`: the floored corollary and the rung cap (rungs `≤ min(1 + Jmin(floor), N)`,
  points `≤ pmax + min(1 + Jmin(floor), N)`, the cap dead when `1 + Jmin(floor) ≤ N`); `floored_restore_at_feasible` (RULE-LEVEL): the floored rule CAN request restoration at
  a feasible point.
* Bridges to the reviewed `Commit` of `IpmV021Commit`: `lsOut_restore_hrej`,
  `lsOut_ladder_commit` (non-SOC, non-restore outcomes only), `lsOut_restore_theta_pos` (the
  un-floored (18)/(23) rule only).

**Tolerance gaps (rule 7).** Exact reals throughout. Not modelled: floating-point rungs (the code
computes `r^j` by repeated multiplication, so a rung can land on either side of `α_min`; `Jmin`
matches a code loop counter only up to rounding at the boundary rung), the toleranced filter
test, toleranced θ comparisons in the SOC gate and the `κ_soc` test. **The θ_min gate of WB06
Case I is NOT in `FilterParams.switching`** (W&B05 (9) has none; the earlier "inherited" claim was
wrong, review finding F1): this module's relations over arbitrary data `D` are the UNGATED
acceptance test, and the gated test (WB06 A-5.4/A-5.8, the code) is their instance at
`D.gated (some θmin)` (`IpmV021Gate`: reading lemmas `accPt_gated_iff`, `acceptable_gated_iff`).
Only the SEARCH (which trial is accepted, or restoration) is modelled here; what an accept does to
the filter (WB06 A-7) is the commit relation's business (`IpmV021A7.CommitA7`).
One μ-phase, fixed filter during the search.
-/

namespace GlobalizationProofs

namespace IpmV021

namespace LSTerm

open Classical

variable {X : Type} (P : FilterParams) (η : ℝ) (D : LSData X)

/-- Acceptance of a point `y` judged at step `α`: the filter test on `y`, with the switching
condition (W&B05 (9) = WB06 (19)) and the Armijo right-hand side (W&B05 (11) = WB06 (20)) read on
the ORIGINAL model at `α` (WB06 §2.4 and A-5.8). Exact reals (rule 7). -/
def AccPt (st : FSt X) (α : ℝ) (y : X) : Prop :=
  ((D.meas y).pair ∉ st.s ∧ P.switching (curM D st) (D.model st.x α) α ∧
      armijo η (curM D st) (D.meas y) (D.model st.x α)) ∨
  ((D.meas y).pair ∉ st.s ∧ ¬ P.switching (curM D st) (D.model st.x α) α ∧
      P.suffRed (curM D st) (D.meas y))

/-- At the trial point itself, `AccPt` IS `Acceptable` (definitional). -/
theorem accPt_trial (st : FSt X) (α : ℝ) :
    AccPt P η D st α (D.trial st.x α) ↔ Acceptable (P.strategy P.openRegion) η D st α :=
  Iff.rfl

/-- The SOC rule, abstract: the cap `pmax`, the decrease fraction `κsoc`, and the oracle of
corrected points `pt x p` (`p ≥ 1`); WB06 (24)–(28) abstracted (the direction and its step are
not modelled). `pt` is a function of the point (and `p`) only. The real corrected point also
depends on the multipliers and on μ, so, as for `D.trial`, `X` is read as the FULL iterate
(primal, multipliers) within one μ-phase. `pmax = 0` reads as "no SOC" (decision (a); see the
module header). -/
structure SocRule (X : Type) where
  pmax : ℕ
  κsoc : ℝ
  pt : X → ℕ → X
  /-- Evaluability (repair round 2026-12-17, finding F3): `ev y` says the point `y` can be
  produced and evaluated (no evaluation error; for a corrected point also a finite corrected
  direction). Read by the SOC path only: an un-evaluable first trial starts no correction, and an
  un-evaluable corrected point is rejected and ends the correction loop (code @ `a0a8f9b14`:
  `ipm_solver_globalization.cpp:1242-1256` `continue`s before the SOC branch; `:1807-1811`,
  `:1819-1825`, `:1747-1748` end the loop; WB06, the paragraph after A-9). Ladder rungs keep decision
  (c): an un-evaluable rung is a rejected rung. A free predicate: what makes a point
  un-evaluable is not modelled. -/
  ev : X → Prop

/-- **Evaluable acceptance of a trial** (review finding N1, repair round 2): the trial at step
`α` can be evaluated (`S.ev`) AND passes the acceptance test. An un-evaluable trial is a rejected
trial (decision (c); WB06, the paragraph after A-9; code @ `f17626a06`:
`ipm_solver_globalization.cpp:1245-1255` rejects it before the test), so the line search reads
acceptance only through `AccE`: no model accepts an un-evaluable trial. -/
def AccE (S : SocRule X) (st : FSt X) (α : ℝ) : Prop :=
  S.ev (D.trial st.x α) ∧ Acceptable (P.strategy P.openRegion) η D st α

/-- `θ_old` before SOC trial `p`: for `p = 1` the violation of the rejected FIRST TRIAL
`x(αtop x)` (the code's and Ipopt's reference, review finding N3; WB06 A-5.5 reads `θ(x)` instead,
see the module header), else `θ` of corrected point `p − 1` (A-5.9). -/
noncomputable def socθold (αtop : X → ℝ) (S : SocRule X) (x : X) (p : ℕ) : ℝ :=
  if p ≤ 1 then (D.meas (D.trial x (αtop x))).θ else (D.meas (S.pt x (p - 1))).θ

/-- The SOC gate (WB06 A-5.5, `l = 0` case): `θ(x(α_{k,0})) ≥ θ(x)`. Exact (rule 7). -/
def socGate (αtop : X → ℝ) (st : FSt X) : Prop :=
  (curM D st).θ ≤ (trialM D st (αtop st.x)).θ

/-- **SOC trial `p` is performed (the MAIN rule).** `1 ≤ p ≤ pmax`, the gate holds (A-5.5), and
every earlier SOC trial `q < p` was NOT accepted, was evaluable, and passed the `κsoc` decrease
(`θ(x_soc) ≤ κsoc·θ_old`, `θ_old` per `socθold`: the first trial's violation for `q = 1`). There is NO filter clause: as stated on 2026-12-16, hven's loop continues
after ANY rejection of a corrected point (the filter test included) as long as `p < pmax` and the
`κsoc` decrease holds (the shared-SOC-vocabulary decision, 2026-12-16). WB06's own A-5.7 aborts the
SOC loop on a filter rejection; that stricter rule is `SocReachedA57`
(`socReachedA57_socReached`). The weaker rule admits more corrections; the bound
`1 + pmax + Jmin` is unchanged (it uses only `p ≤ pmax`). -/
def SocReached (αtop : X → ℝ) (S : SocRule X) (st : FSt X) (p : ℕ) : Prop :=
  1 ≤ p ∧ p ≤ S.pmax ∧ (S.ev (D.trial st.x (αtop st.x)) ∧ socGate D αtop st) ∧
    ∀ q, 1 ≤ q → q < p →
      ¬ AccPt P η D st (αtop st.x) (S.pt st.x q) ∧ S.ev (S.pt st.x q) ∧
        (D.meas (S.pt st.x q)).θ ≤ S.κsoc * socθold D αtop S st.x q

/-- **SOC trial `p` is performed under WB06's A-5.7 (the STRICTER rule).** As `SocReached`, and
every earlier SOC point also passed the filter (A-5.7 did not abort). -/
def SocReachedA57 (αtop : X → ℝ) (S : SocRule X) (st : FSt X) (p : ℕ) : Prop :=
  1 ≤ p ∧ p ≤ S.pmax ∧ (S.ev (D.trial st.x (αtop st.x)) ∧ socGate D αtop st) ∧
    ∀ q, 1 ≤ q → q < p →
      ¬ AccPt P η D st (αtop st.x) (S.pt st.x q) ∧ S.ev (S.pt st.x q) ∧
        (D.meas (S.pt st.x q)).pair ∉ st.s ∧
        (D.meas (S.pt st.x q)).θ ≤ S.κsoc * socθold D αtop S st.x q

variable {P η D} in
/-- The A-5.7 rule is stricter: every SOC trial it performs, the main rule performs. -/
theorem socReachedA57_socReached {αtop : X → ℝ} {S : SocRule X} {st : FSt X} {p : ℕ}
    (h : SocReachedA57 P η D αtop S st p) : SocReached P η D αtop S st p :=
  ⟨h.1, h.2.1, h.2.2.1, fun q hq hqp =>
    ⟨(h.2.2.2 q hq hqp).1, (h.2.2.2 q hq hqp).2.1, (h.2.2.2 q hq hqp).2.2.2⟩⟩

variable {P η D} in
/-- `SocReached` is downward closed on `[1, p]`. -/
theorem socReached_down {αtop : X → ℝ} {S : SocRule X} {st : FSt X} {p q : ℕ}
    (h : SocReached P η D αtop S st p) (hq : 1 ≤ q) (hqp : q ≤ p) :
    SocReached P η D αtop S st q :=
  ⟨hq, hqp.trans h.2.1, h.2.2.1, fun i hi hiq => h.2.2.2 i hi (lt_of_lt_of_le hiq hqp)⟩

/-- Number of SOC trials performed. -/
noncomputable def socCount (αtop : X → ℝ) (S : SocRule X) (st : FSt X) : ℕ :=
  ((Finset.Icc 1 S.pmax).filter (fun p => SocReached P η D αtop S st p)).card

/-- **The terminating traces of ONE line search from `st`** (WB06 A-5.1–A-5.10 and A-9, `r` for
the backtracking factor ½, rung `j` is `αtop st.x * r ^ j`). Each constructor carries its
first-event conditions, so at most one applies (`lsOut_unique`).
* `first`: the first trial (rung 0) is acceptable.
* `soc p`: rung 0 rejected, SOC trial `p` performed and accepted.
* `rung j`: rung 0 and every SOC trial rejected, rungs `1..j` at or above `α_min`, rungs
  `1..j−1` rejected, rung `j` accepted.
* `restore j`: as above up to rung `j − 1`, and rung `j` is STRICTLY below `α_min`, so it is
  not evaluated and the search goes to restoration (A-9).
Every ladder trial is judged by `AccE` (evaluable AND acceptable; review finding N1): an
un-evaluable trial is a rejected rung (decision (c)). Exact reals (rule 7). -/
inductive LSOut (r : ℝ) (αtop αmin : X → ℝ) (S : SocRule X) (st : FSt X) : Type
  | first (hacc : AccE P η D S st (αtop st.x))
  | soc (p : ℕ) (hrej0 : ¬ AccE P η D S st (αtop st.x))
      (hreach : SocReached P η D αtop S st p)
      (hacc : S.ev (S.pt st.x p) ∧ AccPt P η D st (αtop st.x) (S.pt st.x p))
  | rung (j : ℕ) (hj : 1 ≤ j)
      (hrej0 : ¬ AccE P η D S st (αtop st.x))
      (hsoc : ∀ p, SocReached P η D αtop S st p →
        ¬ (S.ev (S.pt st.x p) ∧ AccPt P η D st (αtop st.x) (S.pt st.x p)))
      (hmin : ∀ i, 1 ≤ i → i ≤ j → αmin st.x ≤ αtop st.x * r ^ i)
      (hprev : ∀ i, 1 ≤ i → i < j →
        ¬ AccE P η D S st (αtop st.x * r ^ i))
      (hacc : AccE P η D S st (αtop st.x * r ^ j))
  | restore (j : ℕ) (hj : 1 ≤ j)
      (hrej0 : ¬ AccE P η D S st (αtop st.x))
      (hsoc : ∀ p, SocReached P η D αtop S st p →
        ¬ (S.ev (S.pt st.x p) ∧ AccPt P η D st (αtop st.x) (S.pt st.x p)))
      (hmin : ∀ i, 1 ≤ i → i < j → αmin st.x ≤ αtop st.x * r ^ i)
      (hprev : ∀ i, 1 ≤ i → i < j →
        ¬ AccE P η D S st (αtop st.x * r ^ i))
      (hlow : αtop st.x * r ^ j < αmin st.x)

variable {P η D}

/-- Trials evaluated: trial points and SOC points. The rung that fails `α_min` is not one. -/
noncomputable def LSOut.trials {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X} {st : FSt X} :
    LSOut P η D r αtop αmin S st → ℕ
  | .first _ => 1
  | .soc p .. => 1 + p
  | .rung j .. => 1 + socCount P η D αtop S st + j
  | .restore j .. => 1 + socCount P η D αtop S st + (j - 1)

/-- The outcome is a restoration request. -/
def LSOut.IsRestore {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X} {st : FSt X} :
    LSOut P η D r αtop αmin S st → Prop
  | .restore .. => True
  | _ => False

/-- The outcome is an SOC accept. -/
def LSOut.IsSoc {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X} {st : FSt X} :
    LSOut P η D r αtop αmin S st → Prop
  | .soc .. => True
  | _ => False

/-- Rungs `j ≥ 1` at or above `α_min`: exactly `j ≤ Jmin` (`rung_ge_iff`),
`Jmin = ⌊log_r(m/a)⌋₊ = ⌊log(m/a) / log r⌋₊`. -/
noncomputable def Jmin (r a m : ℝ) : ℕ := ⌊Real.logb r (m / a)⌋₊

/-- First rung at or below the window top `ᾱ` (`window_le_iff`), `⌈log_r(ᾱ/a)⌉₊`. -/
noncomputable def Jwin (r a ᾱ : ℝ) : ℕ := ⌈Real.logb r (ᾱ / a)⌉₊

/-! ## Rung arithmetic -/

/-- A rung `j ≥ 1` is at or above `m > 0` iff `j ≤ Jmin`. -/
theorem rung_ge_iff {r a m : ℝ} (hr0 : 0 < r) (hr1 : r < 1) (ha : 0 < a) (hm : 0 < m)
    {j : ℕ} (hj : 1 ≤ j) : m ≤ a * r ^ j ↔ j ≤ Jmin r a m := by
  unfold Jmin
  rw [Nat.le_floor_iff' (by omega)]
  have hma : 0 < m / a := div_pos hm ha
  have hlr : Real.log r < 0 := Real.log_neg hr0 hr1
  have hrj : 0 < r ^ j := pow_pos hr0 j
  rw [show m ≤ a * r ^ j ↔ m / a ≤ r ^ j by rw [div_le_iff₀ ha, mul_comm]]
  rw [← Real.log_le_log_iff hma hrj, Real.log_pow, Real.logb, le_div_iff_of_neg hlr]

/-- `Jwin ≤ n` iff rung `n` is at or below the window top `ᾱ > 0`. -/
theorem window_le_iff {r a ᾱ : ℝ} (hr0 : 0 < r) (hr1 : r < 1) (ha : 0 < a) (hᾱ : 0 < ᾱ)
    (n : ℕ) : Jwin r a ᾱ ≤ n ↔ a * r ^ n ≤ ᾱ := by
  unfold Jwin
  rw [Nat.ceil_le]
  have hba : 0 < ᾱ / a := div_pos hᾱ ha
  have hlr : Real.log r < 0 := Real.log_neg hr0 hr1
  rw [show a * r ^ n ≤ ᾱ ↔ r ^ n ≤ ᾱ / a by rw [le_div_iff₀ ha, mul_comm]]
  rw [← Real.log_le_log_iff (pow_pos hr0 n) hba, Real.log_pow, Real.logb,
    div_le_iff_of_neg hlr]

/-- The rung `Jwin` is at or below the window top. -/
theorem rung_le_window {r a ᾱ : ℝ} (hr0 : 0 < r) (hr1 : r < 1) (ha : 0 < a) (hᾱ : 0 < ᾱ) :
    a * r ^ Jwin r a ᾱ ≤ ᾱ :=
  (window_le_iff hr0 hr1 ha hᾱ _).mp le_rfl

/-- `Jmin` is antitone in the threshold: a larger `α_min` leaves fewer rungs. -/
theorem Jmin_anti {r a m₁ m₂ : ℝ} (hr0 : 0 < r) (hr1 : r < 1) (ha : 0 < a) (hm₁ : 0 < m₁)
    (h : m₁ ≤ m₂) : Jmin r a m₂ ≤ Jmin r a m₁ := by
  rcases Nat.eq_zero_or_pos (Jmin r a m₂) with h0 | hpos
  · rw [h0]; exact Nat.zero_le _
  · have hm₂ : 0 < m₂ := lt_of_lt_of_le hm₁ h
    have h2 := (rung_ge_iff hr0 hr1 ha hm₂ hpos).mpr le_rfl
    exact (rung_ge_iff hr0 hr1 ha hm₁ hpos).mp (le_trans h h2)

/-- The rungs strictly decrease. -/
theorem rung_lt_rung {r a : ℝ} (hr0 : 0 < r) (hr1 : r < 1) (ha : 0 < a) {i j : ℕ}
    (hij : i < j) : a * r ^ j < a * r ^ i :=
  mul_lt_mul_of_pos_left (pow_lt_pow_right_of_lt_one₀ hr0 hr1 hij) ha

/-- The number of SOC trials is at most `pmax`. -/
theorem socCount_le (αtop : X → ℝ) (S : SocRule X) (st : FSt X) :
    socCount P η D αtop S st ≤ S.pmax := by
  unfold socCount
  refine (Finset.card_filter_le _ _).trans ?_
  simp

/-- An SOC accept at trial `p` performed exactly `p` SOC trials (`socCount = p`), by downward
closure: every `q ≤ p` is reached, and no `q > p` is (it would need trial `p` rejected). So the
`soc` constructor's count `1 + p` is `1 + socCount`. -/
theorem socCount_of_soc_accept {αtop : X → ℝ} {S : SocRule X} {st : FSt X} {p : ℕ}
    (hreach : SocReached P η D αtop S st p)
    (hacc : S.ev (S.pt st.x p) ∧ AccPt P η D st (αtop st.x) (S.pt st.x p)) :
    socCount P η D αtop S st = p := by
  unfold socCount
  have : (Finset.Icc 1 S.pmax).filter (fun q => SocReached P η D αtop S st q) =
      Finset.Icc 1 p := by
    ext q
    simp only [Finset.mem_filter, Finset.mem_Icc]
    constructor
    · rintro ⟨⟨h1, _⟩, hq⟩
      refine ⟨h1, ?_⟩
      by_contra hc
      exact (hq.2.2.2 p hreach.1 (by omega)).1 hacc.2
    · rintro ⟨h1, h2⟩
      exact ⟨⟨h1, h2.trans hreach.2.1⟩, socReached_down hreach h1 h2⟩
  rw [this]
  simp

/-! ## Uniqueness and termination -/

/-- **At most one terminating trace.** Any two outcomes of the same line search are equal: the
constructors' first-event conditions exclude each other. No hypotheses. -/
theorem lsOut_unique {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X} {st : FSt X}
    (o₁ o₂ : LSOut P η D r αtop αmin S st) : o₁ = o₂ := by
  cases o₁ with
  | first hacc =>
    cases o₂ with
    | first => rfl
    | soc _ hrej0 => exact absurd hacc hrej0
    | rung _ _ hrej0 => exact absurd hacc hrej0
    | restore _ _ hrej0 => exact absurd hacc hrej0
  | soc p hrej0 hreach hacc =>
    cases o₂ with
    | first hacc' => exact absurd hacc' hrej0
    | soc p' _ hreach' hacc' =>
      rcases lt_trichotomy p p' with h | h | h
      · exact absurd hacc.2 ((hreach'.2.2.2 p hreach.1 h).1)
      · subst h; rfl
      · exact absurd hacc'.2 ((hreach.2.2.2 p' hreach'.1 h).1)
    | rung _ _ _ hsoc => exact absurd hacc (hsoc p hreach)
    | restore _ _ _ hsoc => exact absurd hacc (hsoc p hreach)
  | rung j hj hrej0 hsoc hmin hprev hacc =>
    cases o₂ with
    | first hacc' => exact absurd hacc' hrej0
    | soc p _ hreach hacc' => exact absurd hacc' (hsoc p hreach)
    | rung j' hj' _ _ _ hprev' hacc' =>
      rcases lt_trichotomy j j' with h | h | h
      · exact absurd hacc (hprev' j hj h)
      · subst h; rfl
      · exact absurd hacc' (hprev j' hj' h)
    | restore j' hj' _ _ _ hprev' hlow' =>
      rcases lt_or_ge j j' with h | h
      · exact absurd hacc (hprev' j hj h)
      · exact absurd (hmin j' hj' h) (not_le.mpr hlow')
  | restore j hj hrej0 hsoc hmin hprev hlow =>
    cases o₂ with
    | first hacc' => exact absurd hacc' hrej0
    | soc p _ hreach hacc' => exact absurd hacc' (hsoc p hreach)
    | rung j' hj' _ _ hmin' _ hacc' =>
      rcases lt_or_ge j' j with h | h
      · exact absurd hacc' (hprev j' hj' h)
      · exact absurd (hmin' j hj h) (not_le.mpr hlow)
    | restore j' hj' _ _ hmin' _ hlow' =>
      rcases lt_trichotomy j j' with h | h | h
      · exact absurd (hmin' j hj h) (not_le.mpr hlow)
      · subst h; rfl
      · exact absurd (hmin j' hj' h) (not_le.mpr hlow')

/-- **F3 (repair round 2026-12-17): an SOC outcome has an evaluable first trial and an
evaluable accepted corrected point.** WB06, the paragraph after A-9: an evaluation error at a trial
rejects it and goes to A-5.10, never to A-5.5; code @ `a0a8f9b14`:
`ipm_solver_globalization.cpp:1242-1256` (`continue` before the SOC branch). -/
theorem lsOut_soc_evaluable {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X} {st : FSt X}
    (o : LSOut P η D r αtop αmin S st) (hsoc : o.IsSoc) :
    S.ev (D.trial st.x (αtop st.x)) ∧ ∃ p, S.ev (S.pt st.x p) := by
  cases o with
  | soc p _ hreach hacc => exact ⟨hreach.2.2.1.1, p, hacc.1⟩
  | _ => exact hsoc.elim

/-- **F3: no second-order correction after an evaluation error at the first trial.** If the
first trial cannot be evaluated, no SOC trial is performed, and no outcome is an SOC accept: the
search proceeds to the ladder (the first rung `j ≥ 1` that is acceptable or below `α_min` decides,
`lsOut_unique`). This is exactly the trace the review's F3 example shows the previous model
admitted. -/
theorem no_soc_after_eval_error {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X} {st : FSt X}
    (hne : ¬ S.ev (D.trial st.x (αtop st.x))) :
    (∀ p, ¬ SocReached P η D αtop S st p) ∧ ∀ o : LSOut P η D r αtop αmin S st, ¬ o.IsSoc :=
  ⟨fun _ h => hne h.2.2.1.1, fun o h => hne (lsOut_soc_evaluable o h).1⟩

/-- **F5: `α_min ≥ αtop` leaves no rung `j ≥ 1`**: `Jmin = 0`, so after a rejected first trial and
rejected corrections the search restores at rung `1` without evaluating it. -/
theorem Jmin_eq_zero_of_le {r a m : ℝ} (hr0 : 0 < r) (hr1 : r < 1) (ha : 0 < a) (ham : a ≤ m) :
    Jmin r a m = 0 := by
  by_contra hne
  have h1 := (rung_ge_iff hr0 hr1 ha (lt_of_lt_of_le ha ham) (Nat.one_le_iff_ne_zero.mpr hne)).mpr
    le_rfl
  have h2 : a * r ^ Jmin r a m < a := by
    have := rung_lt_rung hr0 hr1 ha (Nat.pos_of_ne_zero hne)
    simpa using this
  linarith

/-- Existence from an event: if some rung `j ≥ 1` is acceptable or below `α_min`, the line
search terminates (the first such rung is the ladder's event). -/
theorem ls_exists_of_event {r : ℝ} {αtop αmin : X → ℝ} (S : SocRule X) (st : FSt X)
    (hev : ∃ j, 1 ≤ j ∧ (AccE P η D S st (αtop st.x * r ^ j) ∨
      αtop st.x * r ^ j < αmin st.x)) :
    Nonempty (LSOut P η D r αtop αmin S st) := by
  by_cases h0 : AccE P η D S st (αtop st.x)
  · exact ⟨.first h0⟩
  by_cases hs : ∃ p, SocReached P η D αtop S st p ∧
      (S.ev (S.pt st.x p) ∧ AccPt P η D st (αtop st.x) (S.pt st.x p))
  · obtain ⟨p, hp, hacc⟩ := hs
    exact ⟨.soc p h0 hp hacc⟩
  have hsoc : ∀ p, SocReached P η D αtop S st p →
      ¬ (S.ev (S.pt st.x p) ∧ AccPt P η D st (αtop st.x) (S.pt st.x p)) :=
    fun p hp hacc => hs ⟨p, hp, hacc⟩
  have hspec := Nat.find_spec hev
  have hbefore : ∀ i, 1 ≤ i → i < Nat.find hev →
      ¬ AccE P η D S st (αtop st.x * r ^ i) ∧
        αmin st.x ≤ αtop st.x * r ^ i := by
    intro i hi hlt
    have hn := Nat.find_min hev hlt
    push Not at hn
    exact (hn hi)
  by_cases hlow : αtop st.x * r ^ Nat.find hev < αmin st.x
  · exact ⟨.restore (Nat.find hev) hspec.1 h0 hsoc (fun i hi hlt => (hbefore i hi hlt).2)
      (fun i hi hlt => (hbefore i hi hlt).1) hlow⟩
  · have hacc := hspec.2.resolve_right hlow
    refine ⟨.rung (Nat.find hev) hspec.1 h0 hsoc (fun i hi hle => ?_)
      (fun i hi hlt => (hbefore i hi hlt).1) hacc⟩
    rcases hle.lt_or_eq with hlt | heq
    · exact (hbefore i hi hlt).2
    · rw [heq]; exact not_lt.mp hlow

/-- **Termination with the explicit bound (UNCONDITIONAL in the rule's data).** With
`0 < r < 1`, a positive top rung `αtop` and a positive `α_min` at the current point, the line
search has a terminating trace (unique by `lsOut_unique`) and every trace evaluates at most
`1 + pmax + Jmin` trials, `Jmin = ⌊log_r(α_min/αtop)⌋₊` (the rungs `j ≥ 1` evaluated are exactly
`1..Jmin`; A-5.10 restores on STRICT `<`). The bound is attained (`ls_bound_attained`). Under
W&B05 (18) `α_min > 0` holds when `θ > 0` (`alphaMin_pos`, W&B05 Remark 1) and when `gᵀd ≥ 0`.
Exact reals (rule 7): the code's rung and `α_min` are floating point, and its trial count matches
`Jmin` only up to rounding at the boundary rung. -/
theorem ls_terminates_alphaMin {r : ℝ} {αtop αmin : X → ℝ} (S : SocRule X) (st : FSt X)
    (hr0 : 0 < r) (hr1 : r < 1) (hαtop : 0 < αtop st.x) (hαmin : 0 < αmin st.x) :
    Nonempty (LSOut P η D r αtop αmin S st) ∧ ∀ o : LSOut P η D r αtop αmin S st,
      o.trials ≤ 1 + S.pmax + Jmin r (αtop st.x) (αmin st.x) := by
  refine ⟨ls_exists_of_event S st ?_, fun o => ?_⟩
  · obtain ⟨l, hl⟩ := exists_pow_lt_of_lt_one (div_pos hαmin hαtop) hr1
    refine ⟨l + 1, by omega, Or.inr ?_⟩
    have h1 : r ^ (l + 1) ≤ r ^ l := pow_le_pow_of_le_one hr0.le hr1.le (Nat.le_succ l)
    rw [lt_div_iff₀ hαtop] at hl
    nlinarith
  · have hsc := socCount_le (P := P) (η := η) (D := D) αtop S st
    cases o with
    | first => simp only [LSOut.trials]; omega
    | soc p _ hreach => simp only [LSOut.trials]; have := hreach.2.1; omega
    | rung j hj _ _ hmin =>
      have := (rung_ge_iff hr0 hr1 hαtop hαmin hj).mp (hmin j hj le_rfl)
      simp only [LSOut.trials]; omega
    | restore j hj _ _ hmin =>
      simp only [LSOut.trials]
      rcases Nat.lt_or_ge j 2 with h | h
      · omega
      · have := (rung_ge_iff hr0 hr1 hαtop hαmin (by omega : 1 ≤ j - 1)).mp
          (hmin (j - 1) (by omega) (by omega))
        omega

/-- **CONDITIONAL SCHEMA: termination from a window.** If every step `α ∈ (0, ᾱ]` is acceptable
(`hwin`, the hard part), the line search terminates within `1 + pmax + Jwin` trials,
`Jwin = ⌈log_r(ᾱ/αtop)⌉₊` (the first rung at or below `ᾱ`), and with `α_min ≤ 0` it does not
restore. This is the case `α_min = 0` (under W&B05 (18): `θ = 0` and `gᵀd < 0`), where the
`α_min` exit never fires; `ls_no_outcome_without_window` shows that `hwin` cannot be dropped, and
`window_at_feasible` derives the acceptance half from IL7-type rows (a conditional schema too);
`hwin` reads `AccE`, so an eval error in the window violates it. Exact reals (rule 7). -/
theorem ls_terminates_window {r : ℝ} {αtop αmin : X → ℝ} (S : SocRule X) (st : FSt X)
    (hr0 : 0 < r) (hr1 : r < 1) (hαtop : 0 < αtop st.x) {ᾱ : ℝ} (hᾱ : 0 < ᾱ)
    (hwin : ∀ α, 0 < α → α ≤ ᾱ → AccE P η D S st α) :
    Nonempty (LSOut P η D r αtop αmin S st) ∧ ∀ o : LSOut P η D r αtop αmin S st,
      o.trials ≤ 1 + S.pmax + Jwin r (αtop st.x) ᾱ ∧ (αmin st.x ≤ 0 → ¬ o.IsRestore) := by
  have hrpos : ∀ j : ℕ, 0 < αtop st.x * r ^ j := fun j => mul_pos hαtop (pow_pos hr0 j)
  have hwinJ : ∀ n, Jwin r (αtop st.x) ᾱ ≤ n →
      AccE P η D S st (αtop st.x * r ^ n) := fun n hn =>
    hwin _ (hrpos n) ((window_le_iff hr0 hr1 hαtop hᾱ n).mp hn)
  -- after a rejected first trial, `Jwin ≥ 1`
  have hJ1 : ¬ AccE P η D S st (αtop st.x) →
      1 ≤ Jwin r (αtop st.x) ᾱ := by
    intro h0
    by_contra hc
    have := hwinJ 0 (by omega)
    rw [pow_zero, mul_one] at this
    exact h0 this
  refine ⟨ls_exists_of_event S st ⟨max 1 (Jwin r (αtop st.x) ᾱ), le_max_left _ _,
    Or.inl (hwinJ _ (le_max_right _ _))⟩, fun o => ⟨?_, ?_⟩⟩
  · have hsc := socCount_le (P := P) (η := η) (D := D) αtop S st
    cases o with
    | first => simp only [LSOut.trials]; omega
    | soc p _ hreach => simp only [LSOut.trials]; have := hreach.2.1; omega
    | rung j hj hrej0 _ _ hprev =>
      have h1 := hJ1 hrej0
      have : j ≤ Jwin r (αtop st.x) ᾱ := by
        by_contra hc
        exact hprev _ h1 (by omega) (hwinJ _ le_rfl)
      simp only [LSOut.trials]; omega
    | restore j hj hrej0 _ _ hprev =>
      have h1 := hJ1 hrej0
      have : j ≤ Jwin r (αtop st.x) ᾱ := by
        by_contra hc
        exact hprev _ h1 (by omega) (hwinJ _ le_rfl)
      simp only [LSOut.trials]; omega
  · intro hle hres
    cases o with
    | restore j _ _ _ _ _ hlow => linarith [hrpos j]
    | _ => exact hres.elim

/-- **Both: the minimum of the two bounds.** With `α_min > 0` AND a window, the trial count is
at most `1 + pmax + min(Jmin, Jwin)`. The window part is a CONDITIONAL SCHEMA on `hwin`. Exact
reals (rule 7). -/
theorem ls_terminates_min {r : ℝ} {αtop αmin : X → ℝ} (S : SocRule X) (st : FSt X)
    (hr0 : 0 < r) (hr1 : r < 1) (hαtop : 0 < αtop st.x) (hαmin : 0 < αmin st.x)
    {ᾱ : ℝ} (hᾱ : 0 < ᾱ)
    (hwin : ∀ α, 0 < α → α ≤ ᾱ → AccE P η D S st α) :
    Nonempty (LSOut P η D r αtop αmin S st) ∧ ∀ o : LSOut P η D r αtop αmin S st, o.trials ≤
      1 + S.pmax + min (Jmin r (αtop st.x) (αmin st.x)) (Jwin r (αtop st.x) ᾱ) := by
  have hA := ls_terminates_alphaMin (P := P) (η := η) (D := D) S st hr0 hr1 hαtop hαmin
  have hW := ls_terminates_window (P := P) (η := η) (D := D) (αmin := αmin) S st hr0 hr1 hαtop
    hᾱ hwin
  refine ⟨hA.1, fun o => ?_⟩
  have h1 := hA.2 o
  have h2 := (hW.2 o).1
  omega

/-! ## Restoration needs `α_min > 0`; the un-floored rules restore only at `θ > 0` -/

/-- A restore outcome forces `α_min > 0` at the current point (the rung below it is positive). -/
theorem lsOut_restore_alphaMin_pos {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X} {st : FSt X}
    (hr0 : 0 < r) (hαtop : 0 < αtop st.x) (o : LSOut P η D r αtop αmin S st)
    (hres : o.IsRestore) : 0 < αmin st.x := by
  cases o with
  | restore j _ _ _ _ _ hlow => linarith [mul_pos hαtop (pow_pos hr0 j)]
  | _ => exact hres.elim

/-- **Restoration only at `θ > 0`, for the UN-FLOORED W&B05 (18) rule.** If `α_min` is W&B05 (18)
(`FilterParams.alphaMin`) on a slope `gd` with IL4's form at the current point
(`θ = 0 ⇒ gd < 0`, W&B05 Lemma 4 (28)), a restore outcome has `θ > 0`: at `θ = 0` with `gd < 0`,
(18) is `0`, and a positive rung is never below it. This is what `Commit.restore`'s `hθ` needs.
Rule 8: `gd` must be the absolute slope of the model the switching test reads. **It is FALSE for
the floored rule** (`floored_restore_at_feasible`): the floor is positive at `θ = 0`. Exact reals
(rule 7). -/
theorem lsOut_restore_theta_pos {r : ℝ} {αtop : X → ℝ} {S : SocRule X} {st : FSt X}
    {γα : ℝ} {gd : X → ℝ}
    (hL4 : (curM D st).θ = 0 → gd st.x < 0) (hr0 : 0 < r) (hαtop : 0 < αtop st.x)
    (o : LSOut P η D r αtop (fun x => P.alphaMin γα (D.meas x).θ (gd x)) S st)
    (hres : o.IsRestore) : 0 < (curM D st).θ := by
  have hpos := lsOut_restore_alphaMin_pos hr0 hαtop o hres
  rcases (curM D st).θ_nonneg.lt_or_eq with h | h
  · exact h
  · exfalso
    have hg := hL4 h.symm
    have h0 : (D.meas st.x).θ = 0 := h.symm
    simp only [FilterParams.alphaMin, hg, ↓reduceIte, h0, mul_zero, zero_div,
      Real.zero_rpow (by linarith [P.hsθ] : P.sθ ≠ 0), min_self] at hpos
    rw [min_eq_right P.hγθ0.le, mul_zero] at hpos
    exact lt_irrefl _ hpos

/-- WB06 (23), the minimal trial step size of the implementation paper: as W&B05 (18) when
`θ ≤ θ_min`, without its third term when `θ > θ_min`, and `γ_α γ_θ` when `gᵀd ≥ 0`. Exact
transcription (real powers); the code's `α_min` is not claimed to be this (it is floored, see
below). -/
noncomputable def alphaMin23 (P : FilterParams) (γα θmin θ gd : ℝ) : ℝ :=
  if gd < 0 then
    (if θ ≤ θmin then γα * min P.γθ (min (P.γφ * θ / (-gd)) (P.δ * θ ^ P.sθ / (-gd) ^ P.sφ))
     else γα * min P.γθ (P.γφ * θ / (-gd)))
  else γα * P.γθ

/-- **Restoration only at `θ > 0`, for the UN-FLOORED WB06 (23) rule.** As
`lsOut_restore_theta_pos`, with `α_min` = WB06 (23) at any `θ_min`. **FALSE for the floored rule**
(`floored_restore_at_feasible`). Exact reals (rule 7). -/
theorem lsOut_restore_theta_pos23 {r : ℝ} {αtop : X → ℝ} {S : SocRule X} {st : FSt X}
    {γα θmin : ℝ} {gd : X → ℝ}
    (hL4 : (curM D st).θ = 0 → gd st.x < 0) (hr0 : 0 < r) (hαtop : 0 < αtop st.x)
    (o : LSOut P η D r αtop (fun x => alphaMin23 P γα θmin (D.meas x).θ (gd x)) S st)
    (hres : o.IsRestore) : 0 < (curM D st).θ := by
  have hpos := lsOut_restore_alphaMin_pos hr0 hαtop o hres
  rcases (curM D st).θ_nonneg.lt_or_eq with h | h
  · exact h
  · exfalso
    have hg := hL4 h.symm
    have h0 : (D.meas st.x).θ = 0 := h.symm
    simp only [alphaMin23, hg, ↓reduceIte, h0, mul_zero, zero_div,
      Real.zero_rpow (by linarith [P.hsθ] : P.sθ ≠ 0), min_self] at hpos
    split_ifs at hpos <;> rw [min_eq_right P.hγθ0.le, mul_zero] at hpos <;> exact lt_irrefl _ hpos

/-! ## Bridges to the reviewed `Commit` -/

/-- **Bridge: a restore outcome supplies `Commit.restore`'s `hrej`.** The first rung and every
rung at or above `α_min` are rejected, in the sense of `AccE` (un-evaluable or not acceptable). With
the coherence `hcoh` of `lsOut_ladder_commit` (the reviewed `Commit` has no evaluability) this is
`Commit.restore`'s `hrej`. Exact reals (rule 7). -/
theorem lsOut_restore_hrej {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X} {st : FSt X}
    (hr0 : 0 < r) (hr1 : r < 1) (hαtop : 0 < αtop st.x)
    (o : LSOut P η D r αtop αmin S st) (hres : o.IsRestore) :
    ∀ j : ℕ, (j = 0 ∨ αmin st.x ≤ αtop st.x * r ^ j) →
      ¬ AccE P η D S st (αtop st.x * r ^ j) := by
  cases o with
  | restore j' hj' hrej0 _ _ hprev hlow =>
    rintro j (h0 | hle)
    · rw [h0, pow_zero, mul_one]; exact hrej0
    · have hlt : j < j' := by
        by_contra hc
        have := (pow_le_pow_of_le_one hr0.le hr1.le (not_lt.mp hc) : r ^ j ≤ r ^ j')
        nlinarith
      rcases Nat.eq_zero_or_pos j with hz | hp
      · rw [hz, pow_zero, mul_one]; exact hrej0
      · exact hprev j hp hlt
  | _ => exact hres.elim

/-- **Bridge: a `first` or `rung` outcome is a ladder step of the reviewed `Commit`.** It covers
ONLY non-SOC, non-restore outcomes. An SOC accept is NOT a `Commit` step: the SOC point is not
`D.trial x α`, so it is neither `ladderF`/`ladderH` nor `RefStep.f`; how SOC accepts enter the
commit relation is `CommitS` (`IpmV021Soc`, beside `Commit`), and
`SocCommit.lsOut_commitS` bridges every non-restore outcome, SOC accepts included, to it
(`Commit` is not changed, decision (e)). A restore outcome gives `Commit.restore`'s
`hrej` (`lsOut_restore_hrej`) and, for the un-floored rules, its `hθ`
(`lsOut_restore_theta_pos`); the oracle point is not part of the line search. **Coherence
`hcoh`** (review finding N1, repair round 2): the reviewed `Commit` has no evaluability, so a rung
the search rejected as UN-EVALUABLE is a `Commit` rejection only if the model does not accept it;
`hcoh` (every acceptable trial is evaluable) says so. It is needed for `hfirst` only. -/
theorem lsOut_ladder_commit {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X} {st : FSt X}
    {ExcOK : Exc → FSt X → FSt X → Prop} (o : LSOut P η D r αtop αmin S st)
    (hcoh : ∀ α, Acceptable (P.strategy P.openRegion) η D st α → S.ev (D.trial st.x α))
    (hsoc : ¬ o.IsSoc) (hres : ¬ o.IsRestore) :
    ∃ st', Commit P η D r αtop αmin ExcOK none st st' := by
  have hrej : ∀ α, ¬ AccE P η D S st α → ¬ Acceptable (P.strategy P.openRegion) η D st α :=
    fun α h ha => h ⟨hcoh α ha, ha⟩
  cases o with
  | first hacc =>
    replace hacc := hacc.2
    have hacc' : Acceptable (P.strategy P.openRegion) η D st (αtop st.x * r ^ 0) := by
      rw [pow_zero, mul_one]; exact hacc
    rcases hacc' with hf | hh
    · exact ⟨_, Commit.ladderF st 0 (Or.inl rfl) (fun i hi => absurd hi (Nat.not_lt_zero i)) hf⟩
    · exact ⟨_, Commit.ladderH st 0 (Or.inl rfl) (fun i hi => absurd hi (Nat.not_lt_zero i)) hh⟩
  | soc => exact absurd trivial hsoc
  | rung j hj hrej0 _ hmin hprev hacc =>
    have hfirst : ∀ i < j, ¬ Acceptable (P.strategy P.openRegion) η D st (αtop st.x * r ^ i) := by
      intro i hi
      rcases Nat.eq_zero_or_pos i with hz | hp
      · rw [hz, pow_zero, mul_one]; exact hrej _ hrej0
      · exact hrej _ (hprev i hp hi)
    rcases hacc.2 with hf | hh
    · exact ⟨_, Commit.ladderF st j (Or.inr (hmin j hj le_rfl)) hfirst hf⟩
    · exact ⟨_, Commit.ladderH st j (Or.inr (hmin j hj le_rfl)) hfirst hh⟩
  | restore => exact absurd trivial hres

/-! ## The window at a feasible point; one SOC trial in the h-type regime -/

/-- At `θ = 0` the switching condition holds for every descent model value. -/
theorem switching_at_feasible (P : FilterParams) {cur : Meas} (hθ : cur.θ = 0) {m α : ℝ} (hm : m < 0)
    (hα : 0 < α) : P.switching cur m α := by
  refine ⟨hm, ?_⟩
  rw [hθ, Real.zero_rpow (by linarith [P.hsθ] : P.sθ ≠ 0), mul_zero]
  exact mul_pos (Real.rpow_pos_of_pos (by linarith) _) (Real.rpow_pos_of_pos hα _)

/-- **CONDITIONAL SCHEMA: the window at a feasible point.** At `θ(x) = 0` with a linear descent
model of slope `s < 0`, IL7-type rows `θ(trial) ≤ Cθ α²` and `φ(trial) ≤ φ(x) + α s + Cφ α²` for
`α ∈ (0, 1]` (the hard part: they carry compactness and the constraint qualification through
their constants, as in `wb_accept_window`), an up-closed filter and a margin `(τ, φ(x)) ∉ F`
(the role of W&B05 Lemma 4 (29) at a feasible point), every `α ∈ (0, ᾱ]` is acceptable (f-type),
with `ᾱ = min(1, min(1, 1−η)(−s)/Cφ, τ/Cθ)`. The analogue of W&B05 Lemmas 7 (Armijo) and 9
(filter) at `θ = 0` (Lemma 9's own bound `c₆ θ` vanishes there; the margin replaces it). The
approved draft's `ᾱ` read `(1−η)(−s)/Cφ`; the `min(1, 1−η)` also covers `η < 0`, which the
signature allows (the statement is unchanged). Exact reals (rule 7). -/
theorem window_at_feasible (hη1 : η < 1) {st : FSt X} (hθ0 : (curM D st).θ = 0)
    {s : ℝ} (hs : s < 0) (hlin : ∀ α, D.model st.x α = α * s) {Cθ Cφ : ℝ}
    (hCθ : 0 < Cθ) (hCφ : 0 < Cφ)
    (h7θ : ∀ α, 0 < α → α ≤ 1 → (trialM D st α).θ ≤ Cθ * α ^ 2)
    (h7φ : ∀ α, 0 < α → α ≤ 1 → (trialM D st α).φ ≤ (curM D st).φ + α * s + Cφ * α ^ 2)
    (hup : FilterParams.UpClosed st.s) {τ : ℝ} (hτ : 0 < τ)
    (hmargin : (τ, (curM D st).φ) ∉ st.s) :
    ∃ ᾱ > 0, ∀ α, 0 < α → α ≤ ᾱ → Acceptable (P.strategy P.openRegion) η D st α := by
  set c := min 1 (1 - η) with hc
  have hc0 : 0 < c := lt_min one_pos (by linarith)
  have hc1 : c ≤ 1 := min_le_left _ _
  have hcη : c ≤ 1 - η := min_le_right _ _
  refine ⟨min 1 (min (c * (-s) / Cφ) (τ / Cθ)),
    lt_min one_pos (lt_min (div_pos (mul_pos hc0 (by linarith)) hCφ) (div_pos hτ hCθ)),
    fun α hα hle => ?_⟩
  have hα1 : α ≤ 1 := le_trans hle (min_le_left _ _)
  have hαφ : α ≤ c * (-s) / Cφ := le_trans hle (le_trans (min_le_right _ _) (min_le_left _ _))
  have hαθ : α ≤ τ / Cθ := le_trans hle (le_trans (min_le_right _ _) (min_le_right _ _))
  rw [le_div_iff₀ hCφ] at hαφ
  rw [le_div_iff₀ hCθ] at hαθ
  have hφ := h7φ α hα hα1
  have hθt := h7θ α hα hα1
  have hsq : α ^ 2 ≤ α := by nlinarith
  have hCa : Cφ * α ^ 2 ≤ c * (-s) * α := by nlinarith
  have hc1' : c * (-s) * α ≤ (-s) * α :=
    mul_le_mul_of_nonneg_right (by nlinarith) hα.le
  have hcη' : c * (-s) * α ≤ (1 - η) * (-s) * α :=
    mul_le_mul_of_nonneg_right (by nlinarith) hα.le
  left
  refine ⟨?_, ?_, ?_⟩
  · -- admissible: `(θ_t, φ_t) ≤ (τ, φ(x))` componentwise and the filter is up-closed
    intro hin
    apply hmargin
    refine hup _ hin _ ?_ ?_
    · show (trialM D st α).θ ≤ τ
      nlinarith
    · show (trialM D st α).φ ≤ (curM D st).φ
      nlinarith
  · show P.switching (curM D st) (D.model st.x α) α
    rw [hlin]
    exact switching_at_feasible P hθ0 (by nlinarith) hα
  · show (trialM D st α).φ ≤ (curM D st).φ + η * D.model st.x α
    rw [hlin]
    nlinarith

/-- **Under the A-5.7 rule, in the h-type regime at the first trial, at most ONE SOC trial.** If
the switching condition fails at `αtop` (so every SOC point is judged by (8), WB06 (18)) and the
first `κ_soc` test already implies (8a) — `κ_soc·θ(x(αtop)) ≤ (1 − γ_θ)·θ(x)` (`hκ`) — an SOC
point that passes the `κ_soc` decrease AND the filter (A-5.7, `SocReachedA57`) passes (8a), so it
is accepted: a second SOC trial is never reached, and the bound tightens there to `2 + Jmin`.
**`hκ` reads the code's reference** (review finding N3): the first test compares with the
rejected first trial's violation (`socθold`). Under WB06's printed A-5.5 reference `θ(x_k)` the
hypothesis was `κ_soc ≤ 1 − γ_θ` alone (true at the defaults `0.99 ≤ 1 − 10⁻⁵`); under the code's
reference that suffices only when `θ(x(αtop)) = θ(x)`, the boundary of the A-5.5 gate. It needs
the A-5.7 clause: under the main rule `SocReached` (no filter clause) an h-type correction can pass
(8a), fail the filter, and the loop goes on (`soc_two_trials_htype_main`). Exact reals
(rule 7). -/
theorem soc_one_trial_htype_A57 {αtop : X → ℝ} {S : SocRule X} {st : FSt X}
    (hκ : S.κsoc * (trialM D st (αtop st.x)).θ ≤ (1 - P.γθ) * (curM D st).θ)
    (hns : ¬ P.switching (curM D st) (D.model st.x (αtop st.x)) (αtop st.x)) :
    ∀ p, SocReachedA57 P η D αtop S st p → p ≤ 1 := by
  intro p hp
  by_contra hc
  obtain ⟨hrej, _, hmem, hκd⟩ := hp.2.2.2 1 le_rfl (by omega)
  apply hrej
  right
  refine ⟨hmem, hns, Or.inl ?_⟩
  simp only [socθold, le_refl, ↓reduceIte] at hκd
  show (D.meas (S.pt st.x 1)).θ ≤ (1 - P.γθ) * (D.meas st.x).θ
  have h1 : S.κsoc * (D.meas (D.trial st.x (αtop st.x))).θ ≤ (1 - P.γθ) * (D.meas st.x).θ := hκ
  linarith

/-! ## The floored rule and the hard rung cap (decision (d); rung semantics as corrected 2026-12-16)

As described on 2026-12-16 (not read from code here), the code's `α_min` is NOT (23) alone: it is the maximum of the (23) value
(with its safety factor `γ_α`) and a fixed positive floor, tested as STRICT `<` before the rung
is evaluated, and the loop also has a hard cap, which counts LADDER RUNGS `j = 0..N−1` (the first
trial included; SOC points uncounted; the `α_min` test runs before the cap test, so at the same
rung the `α_min` exit wins; corrected 2026-12-16). Both are modelled here as concepts; no code
constant or anchor is used (no merged sha was available when this was written). -/

/-- The floored minimal step: `max(base(x), floor)`, for any base rule (W&B05 (18), WB06 (23)). -/
noncomputable def flooredAlphaMin (base : X → ℝ) (floor : ℝ) : X → ℝ := fun x => max (base x) floor

/-- **Floored corollary (i): termination with NO window hypothesis.** For any `α_min` with
`α_min(x) ≥ floor > 0` at the current point (the "for all `x`" form stated on 2026-12-16 implies it), the line
search terminates (uniquely) and every trace evaluates at most `1 + pmax + Jmin(α_min)` trials,
which is at most `1 + pmax + Jmin(floor)` (`Jmin_anti`). The floor makes the bound uniform in
`x`: it depends only on `αtop(x)` and the floor. Exact reals (rule 7). -/
theorem ls_terminates_floored {r : ℝ} {αtop αmin : X → ℝ} (S : SocRule X) (st : FSt X)
    (hr0 : 0 < r) (hr1 : r < 1) (hαtop : 0 < αtop st.x) {floor : ℝ} (hfl : 0 < floor)
    (hfloor : floor ≤ αmin st.x) :
    Nonempty (LSOut P η D r αtop αmin S st) ∧ ∀ o : LSOut P η D r αtop αmin S st,
      o.trials ≤ 1 + S.pmax + Jmin r (αtop st.x) (αmin st.x) ∧
      o.trials ≤ 1 + S.pmax + Jmin r (αtop st.x) floor := by
  have hαmin : 0 < αmin st.x := lt_of_lt_of_le hfl hfloor
  have hA := ls_terminates_alphaMin (P := P) (η := η) (D := D) S st hr0 hr1 hαtop hαmin
  have hJ := Jmin_anti hr0 hr1 hαtop hfl hfloor
  exact ⟨hA.1, fun o => ⟨hA.2 o, (hA.2 o).trans (by omega)⟩⟩

/-- Floored corollary (i) for the floored rule itself, `α_min = max(base, floor)`: no hypothesis
on the base rule. Exact reals (rule 7). -/
theorem ls_terminates_flooredRule {r : ℝ} {αtop base : X → ℝ} (S : SocRule X) (st : FSt X)
    (hr0 : 0 < r) (hr1 : r < 1) (hαtop : 0 < αtop st.x) {floor : ℝ} (hfl : 0 < floor) :
    Nonempty (LSOut P η D r αtop (flooredAlphaMin base floor) S st) ∧
      ∀ o : LSOut P η D r αtop (flooredAlphaMin base floor) S st,
        o.trials ≤ 1 + S.pmax + Jmin r (αtop st.x) floor :=
  let h := ls_terminates_floored (P := P) (η := η) (D := D) S st hr0 hr1 hαtop hfl
    (le_max_right (base st.x) floor)
  ⟨h.1, fun o => (h.2 o).2⟩

/-- Ladder rungs evaluated by an outcome, the first trial (rung `0`) included. SOC points are NOT
rungs: the corrections run inside rung `0`. `restore j` evaluated rungs `0..j−1` (rung `j` fails
the `α_min` test and is not evaluated). -/
def LSOut.rungs {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X} {st : FSt X} :
    LSOut P η D r αtop αmin S st → ℕ
  | .first _ => 1
  | .soc .. => 1
  | .rung j .. => 1 + j
  | .restore j .. => j

/-- Every outcome evaluates at most `pmax` points besides its rungs (the SOC points). -/
theorem lsOut_trials_le_rungs {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X} {st : FSt X}
    (o : LSOut P η D r αtop αmin S st) : o.trials ≤ S.pmax + o.rungs := by
  have hsc := socCount_le (P := P) (η := η) (D := D) αtop S st
  cases o with
  | first => simp only [LSOut.trials, LSOut.rungs]; omega
  | soc p _ hreach => simp only [LSOut.trials, LSOut.rungs]; have := hreach.2.1; omega
  | rung j => simp only [LSOut.trials, LSOut.rungs]; omega
  | restore j hj => simp only [LSOut.trials, LSOut.rungs]; omega

/-- With `0 < r < 1`, `αtop > 0` and `α_min > 0`, every outcome evaluates at most `1 + Jmin`
rungs (rung `0` and the rungs `1..Jmin` at or above `α_min`). -/
theorem lsOut_rungs_le {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X} {st : FSt X}
    (hr0 : 0 < r) (hr1 : r < 1) (hαtop : 0 < αtop st.x) (hαmin : 0 < αmin st.x)
    (o : LSOut P η D r αtop αmin S st) : o.rungs ≤ 1 + Jmin r (αtop st.x) (αmin st.x) := by
  cases o with
  | first => simp only [LSOut.rungs]; omega
  | soc => simp only [LSOut.rungs]; omega
  | rung j hj _ _ hmin =>
    have := (rung_ge_iff hr0 hr1 hαtop hαmin hj).mp (hmin j hj le_rfl)
    simp only [LSOut.rungs]; omega
  | restore j hj _ _ hmin =>
    simp only [LSOut.rungs]
    rcases Nat.lt_or_ge j 2 with h | h
    · omega
    · have := (rung_ge_iff hr0 hr1 hαtop hαmin (by omega : 1 ≤ j - 1)).mp
        (hmin (j - 1) (by omega) (by omega))
      omega

/-- The rung index at which the hard cap `N` fires: `max N 1`. The cap test `j ≥ N` runs only
for `j > 0` (rung `0`, the first trial, is always evaluated), so `N = 0` acts as `N = 1`. -/
def capIdx (N : ℕ) : ℕ := max N 1

/-- **F5: the caps `N = 0` and `N = 1` are the same one-rung cap** (`capIdx N = max N 1`). -/
theorem capIdx_zero : capIdx 0 = 1 ∧ capIdx 1 = 1 := by simp [capIdx]

/-- The uncapped outcome `o` ends before the cap fires. At each rung `j ≥ 1` the `α_min` test
runs FIRST, then the cap test `j ≥ N`, then the evaluation (as stated on 2026-12-16). So `first` and `soc`
(rung `0`) always end first; `rung j` needs `j < capIdx N` (at `j = capIdx N` the `α_min` test
passes, by `hmin`, and the cap fires before the evaluation); `restore j` needs `j ≤ capIdx N` (at
the same `j` the `α_min` exit wins). -/
def LSOut.EndsBy {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X} {st : FSt X} (N : ℕ) :
    LSOut P η D r αtop αmin S st → Prop
  | .first _ => True
  | .soc .. => True
  | .rung j .. => j < capIdx N
  | .restore j .. => j ≤ capIdx N

variable (P η D) in
/-- **The line search with a hard cap `N` on LADDER RUNGS** (corrected 2026-12-16; as
stated, no code anchor). The loop runs over rungs `j = 0, 1, …`; the cap test `j ≥ N` runs
for `j > 0` only, so the cap counts the rungs `0..N−1`, the first trial included. The second-order
corrections run inside rung `0` and are NOT counted. At each rung `j ≥ 1` the `α_min` test runs
BEFORE the cap test, so at the same `j` the `α_min` exit (restoration) wins. Modelling choice: the
search is deterministic, so the capped loop IS the uncapped trace cut at rung `capIdx N`; this
wraps `LSOut` rather than re-indexing the trace. `done o`: the uncapped trace `o` ends before
the cap (`LSOut.EndsBy`), with its own outcome. `capped`: no uncapped trace does (it ends later,
or never: `LSOut` may be empty, as in `ls_no_outcome_without_window`), so the cap fires at rung
`capIdx N` after `capIdx N` evaluated rungs. -/
inductive LSOutCap (N : ℕ) (r : ℝ) (αtop αmin : X → ℝ) (S : SocRule X) (st : FSt X) : Type
  | done (o : LSOut P η D r αtop αmin S st) (h : o.EndsBy N)
  | capped (h : ∀ o : LSOut P η D r αtop αmin S st, ¬ o.EndsBy N)

/-- Rungs evaluated by a capped search (first trial included): the uncapped count, or
`capIdx N` when the cap fires. -/
def LSOutCap.rungs {N : ℕ} {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {st : FSt X} : LSOutCap P η D N r αtop αmin S st → ℕ
  | .done o _ => o.rungs
  | .capped _ => capIdx N

/-- Points evaluated by a capped search (rungs and SOC points): the uncapped count, or
`socCount + capIdx N` when the cap fires (rung `0`, its SOC points, rungs `1..capIdx N − 1`). -/
noncomputable def LSOutCap.trials {N : ℕ} {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {st : FSt X} : LSOutCap P η D N r αtop αmin S st → ℕ
  | .done o _ => o.trials
  | .capped _ => socCount P η D αtop S st + capIdx N

/-- The cap fired. -/
def LSOutCap.IsCapped {N : ℕ} {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X} {st : FSt X} :
    LSOutCap P η D N r αtop αmin S st → Prop
  | .capped _ => True
  | _ => False

/-- The capped search has exactly one outcome. -/
theorem lsOutCap_unique {N : ℕ} {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X} {st : FSt X}
    (c₁ c₂ : LSOutCap P η D N r αtop αmin S st) : c₁ = c₂ := by
  cases c₁ with
  | done o h =>
    cases c₂ with
    | done o' _ => obtain rfl := lsOut_unique o o'; rfl
    | capped h' => exact absurd h (h' o)
  | capped h =>
    cases c₂ with
    | done o' h' => exact absurd h' (h o')
    | capped => rfl

/-- A capped search evaluates at most `pmax` points besides its rungs. -/
theorem lsOutCap_trials_le_rungs {N : ℕ} {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {st : FSt X} (c : LSOutCap P η D N r αtop αmin S st) : c.trials ≤ S.pmax + c.rungs := by
  cases c with
  | done o _ => exact lsOut_trials_le_rungs o
  | capped =>
    have := socCount_le (P := P) (η := η) (D := D) αtop S st
    simp only [LSOutCap.trials, LSOutCap.rungs]; omega

/-- **The cap alone terminates the search within `capIdx N` rungs** and `pmax + capIdx N`
evaluated points, with no hypothesis at all (not even on `r`, `αtop` or `α_min`). Exact reals
(rule 7). -/
theorem ls_capped_terminates {r : ℝ} {αtop αmin : X → ℝ} (S : SocRule X) (st : FSt X) (N : ℕ) :
    Nonempty (LSOutCap P η D N r αtop αmin S st) ∧
      ∀ c : LSOutCap P η D N r αtop αmin S st,
        c.rungs ≤ capIdx N ∧ c.trials ≤ S.pmax + capIdx N := by
  have hr : ∀ c : LSOutCap P η D N r αtop αmin S st, c.rungs ≤ capIdx N := by
    intro c
    cases c with
    | done o h =>
      cases o with
      | first => simp only [LSOutCap.rungs, LSOut.rungs, capIdx]; omega
      | soc => simp only [LSOutCap.rungs, LSOut.rungs, capIdx]; omega
      | rung j => simp only [LSOut.EndsBy] at h; simp only [LSOutCap.rungs, LSOut.rungs]; omega
      | restore j => simp only [LSOut.EndsBy] at h; simp only [LSOutCap.rungs, LSOut.rungs]; omega
    | capped => exact le_rfl
  refine ⟨?_, fun c => ⟨hr c, (lsOutCap_trials_le_rungs c).trans (by have := hr c; omega)⟩⟩
  by_cases h : ∃ o : LSOut P η D r αtop αmin S st, o.EndsBy N
  · obtain ⟨o, ho⟩ := h
    exact ⟨.done o ho⟩
  · push Not at h
    exact ⟨.capped h⟩

/-- An uncapped outcome that does NOT end before the cap reaches rung `capIdx N` at or above
`α_min`: `capIdx N ≤ Jmin`. -/
theorem lsOut_not_endsBy_le {N : ℕ} {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X} {st : FSt X}
    (hr0 : 0 < r) (hr1 : r < 1) (hαtop : 0 < αtop st.x) (hαmin : 0 < αmin st.x)
    (o : LSOut P η D r αtop αmin S st) (h : ¬ o.EndsBy N) :
    capIdx N ≤ Jmin r (αtop st.x) (αmin st.x) := by
  have hc : 1 ≤ capIdx N := le_max_right _ _
  cases o with
  | first => exact absurd trivial h
  | soc => exact absurd trivial h
  | rung j hj _ _ hmin =>
    simp only [LSOut.EndsBy, not_lt] at h
    have := (rung_ge_iff hr0 hr1 hαtop hαmin hj).mp (hmin j hj le_rfl)
    omega
  | restore j hj _ _ hmin =>
    simp only [LSOut.EndsBy, not_le] at h
    exact (rung_ge_iff hr0 hr1 hαtop hαmin hc).mp (hmin _ hc h)

/-- **Floored corollary (ii): the minimum with the hard rung cap.** With a floor
`0 < floor ≤ α_min` and a cap `N ≥ 1` on ladder rungs, the capped search terminates (uniquely,
`lsOutCap_unique`); it evaluates at most `min(1 + Jmin(floor), N)` rungs, the first trial
included, and at most `pmax + min(1 + Jmin(floor), N)` points (rungs and SOC points); when
`1 + Jmin(floor) ≤ N` the cap never fires. A cap `N = 0` acts as `N = 1` (`capIdx`). Exact reals
(rule 7). -/
theorem ls_capped_floored {r : ℝ} {αtop αmin : X → ℝ} (S : SocRule X) (st : FSt X) {N : ℕ}
    (hN : 1 ≤ N) (hr0 : 0 < r) (hr1 : r < 1) (hαtop : 0 < αtop st.x) {floor : ℝ}
    (hfl : 0 < floor) (hfloor : floor ≤ αmin st.x) :
    Nonempty (LSOutCap P η D N r αtop αmin S st) ∧
      ∀ c : LSOutCap P η D N r αtop αmin S st,
        c.rungs ≤ min (1 + Jmin r (αtop st.x) floor) N ∧
        c.trials ≤ S.pmax + min (1 + Jmin r (αtop st.x) floor) N ∧
        (1 + Jmin r (αtop st.x) floor ≤ N → ¬ c.IsCapped) := by
  have hαmin : 0 < αmin st.x := lt_of_lt_of_le hfl hfloor
  have hJ := Jmin_anti hr0 hr1 hαtop hfl hfloor
  have hC := ls_capped_terminates (P := P) (η := η) (D := D) (r := r) (αtop := αtop)
    (αmin := αmin) S st N
  have hcap : capIdx N = N := max_eq_left hN
  have hcapped : ∀ c : LSOutCap P η D N r αtop αmin S st, c.IsCapped →
      N ≤ Jmin r (αtop st.x) floor := by
    intro c hc
    cases c with
    | done => exact hc.elim
    | capped h =>
      obtain ⟨o⟩ := (ls_terminates_floored (P := P) (η := η) (D := D) S st hr0 hr1 hαtop hfl
        hfloor).1
      have := lsOut_not_endsBy_le hr0 hr1 hαtop hαmin o (h o)
      omega
  have hrungs : ∀ c : LSOutCap P η D N r αtop αmin S st,
      c.rungs ≤ min (1 + Jmin r (αtop st.x) floor) N := by
    intro c
    have h1 := (hC.2 c).1
    rw [hcap] at h1
    refine le_min ?_ h1
    cases c with
    | done o _ =>
      have := lsOut_rungs_le hr0 hr1 hαtop hαmin o
      simp only [LSOutCap.rungs]; omega
    | capped h =>
      have := hcapped (.capped h) trivial
      simp only [LSOutCap.rungs]; omega
  refine ⟨hC.1, fun c => ⟨hrungs c, (lsOutCap_trials_le_rungs c).trans (by have := hrungs c; omega),
    fun hle hc => ?_⟩⟩
  have := hcapped c hc
  omega

/-- **The dead cap.** With a floor `0 < floor ≤ α_min` and `1 + Jmin(floor) ≤ N`, no outcome of
the rung-capped search is capped: the `α_min` exit or an accept always comes first. Exact reals
(rule 7). -/
theorem ls_cap_dead {r : ℝ} {αtop αmin : X → ℝ} (S : SocRule X) (st : FSt X) {N : ℕ}
    (hr0 : 0 < r) (hr1 : r < 1) (hαtop : 0 < αtop st.x) {floor : ℝ} (hfl : 0 < floor)
    (hfloor : floor ≤ αmin st.x) (hN : 1 + Jmin r (αtop st.x) floor ≤ N) :
    ∀ c : LSOutCap P η D N r αtop αmin S st, ¬ c.IsCapped := fun c =>
  ((ls_capped_floored (P := P) (η := η) (D := D) S st (by omega) hr0 hr1 hαtop hfl
    hfloor).2 c).2.2 hN

/-- With `r = 1/2`, a top rung `0 < αtop ≤ 1` and the floor `10⁻¹²`: `Jmin ≤ 39`, since
`2⁻⁴⁰ < 10⁻¹²`. -/
theorem Jmin_half_floor_le {a : ℝ} (ha0 : 0 < a) (ha1 : a ≤ 1) :
    Jmin (1 / 2) a (1 / 10 ^ 12) ≤ 39 := by
  by_contra hc
  have h := (rung_ge_iff (r := 1 / 2) (m := 1 / 10 ^ 12) (by norm_num) (by norm_num) ha0
    (by norm_num) (j := 40) (by norm_num)).mpr (by omega)
  have h2 : a * (1 / 2 : ℝ) ^ 40 ≤ (1 / 2) ^ 40 :=
    mul_le_of_le_one_left (by positivity) ha1
  have h3 : (1 / 2 : ℝ) ^ 40 < 1 / 10 ^ 12 := by norm_num
  linarith

/-- **The dead cap at concrete values.** With `r = 1/2`, a top rung `0 < αtop ≤ 1`, a floor
`10⁻¹² ≤ α_min` and a rung cap `N = 100`, the cap never fires: at most `1 + 39 = 40` rungs are
evaluated before an accept or the `α_min` exit. A real run was reported (2026-12-16) as observed ending
after exactly `40` rejected rungs at a feasible point (`1 + 39`), which is the behaviour
`floored_restore_at_feasible` describes: the floored rule restores at `θ = 0`. Exact reals
(rule 7): the code's rungs are floating point. -/
theorem ls_cap_dead_default {αtop αmin : X → ℝ} (S : SocRule X) (st : FSt X)
    (hαtop0 : 0 < αtop st.x) (hαtop1 : αtop st.x ≤ 1) (hfloor : 1 / 10 ^ 12 ≤ αmin st.x) :
    ∀ c : LSOutCap P η D 100 (1 / 2) αtop αmin S st, ¬ c.IsCapped :=
  ls_cap_dead S st (by norm_num) (by norm_num) hαtop0 (by norm_num) hfloor
    (by have := Jmin_half_floor_le hαtop0 hαtop1; omega)

/-! ## Countermodels -/

/-- Filter constants at the WB06 defaults (the constants paragraph after Algorithm A):
`γ_θ = γ_φ = 10⁻⁵`, `δ = 1`, `s_θ = 1.1`, `s_φ = 2.3`; `θ_max = 10⁴`. -/
noncomputable def wbP : FilterParams where
  γθ := 1 / 100000
  γφ := 1 / 100000
  δ := 1
  sθ := 11 / 10
  sφ := 23 / 10
  θmax := 10000
  hγθ0 := by norm_num
  hγθ1 := by norm_num
  hγφ0 := by norm_num
  hγφ1 := by norm_num
  hδ := by norm_num
  hsθ := by norm_num
  hsφ := by norm_num

/-- The WB06 default `η_φ = 10⁻⁴`. -/
noncomputable def wbη : ℝ := 1 / 10000

/-- `W&B05 (18)` vanishes at `θ = 0` on a descent slope. -/
theorem alphaMin_feasible (P : FilterParams) (γα : ℝ) {gd : ℝ} (hg : gd < 0) :
    P.alphaMin γα 0 gd = 0 := by
  simp only [FilterParams.alphaMin, hg, ↓reduceIte, mul_zero, zero_div,
    Real.zero_rpow (by linarith [P.hsθ] : P.sθ ≠ 0), min_self]
  rw [min_eq_right P.hγθ0.le, mul_zero]

/-- Flat data: every point has `θ = 0`, `φ = 0`; trial `x + α`; model slope `−1`. -/
noncomputable def flatD : LSData ℝ :=
  LSData.ofSlope (fun _ => ⟨0, 0, le_rfl⟩) (fun x α => x + α) (fun _ => -1)

/-- **RULE-LEVEL countermodel: without the window the line search need not terminate.** At a
feasible point (`θ = 0`) with a descent slope `−1`, W&B05 (18) gives `α_min = 0`, so the `α_min`
exit never fires; on flat data (`φ ≡ 0`, inconsistent with the model slope `−1`, which is exactly
what `hwin` excludes) every trial and every SOC point fails Armijo, and NO terminating trace
exists. So `hwin` cannot be dropped from `ls_terminates_window`. WB06 default constants,
`pmax = 4`, `κ_soc = 0.99`. Class: RULE-LEVEL (about the rule only; the data is not a smooth
problem). Exact reals (rule 7). -/
theorem ls_no_outcome_without_window :
    ∃ (P : FilterParams) (η : ℝ) (D : LSData ℝ) (st : FSt ℝ) (S : SocRule ℝ),
      0 < η ∧ (curM D st).θ = 0 ∧ D.Linear (fun _ => -1) ∧
      P.alphaMin (1 / 2) (curM D st).θ (-1) = 0 ∧
      IsEmpty (LSOut P η D (1 / 2) (fun _ => 1)
        (fun x => P.alphaMin (1 / 2) (D.meas x).θ (-1)) S st) := by
  let st : FSt ℝ := ⟨0, ∅⟩
  let S : SocRule ℝ := ⟨4, 99 / 100, fun x _ => x, fun _ => True⟩
  have hη : (0 : ℝ) < wbη := by norm_num [wbη]
  have hθ : (curM flatD st).θ = 0 := rfl
  have ham : wbP.alphaMin (1 / 2) (curM flatD st).θ (-1) = 0 := by
    rw [hθ]; exact alphaMin_feasible wbP _ (by norm_num)
  have hno : ∀ α, 0 < α → ∀ y, ¬ AccPt wbP wbη flatD st α y := by
    intro α hα y h
    rcases h with ⟨_, _, harm⟩ | ⟨_, hns, _⟩
    · simp only [armijo, flatD, LSData.ofSlope, curM] at harm
      nlinarith
    · exact hns (switching_at_feasible wbP hθ (by simp [flatD, LSData.ofSlope]; linarith) hα)
  refine ⟨wbP, wbη, flatD, st, S, hη, hθ, LSData.ofSlope_linear _ _ _, ham, ⟨fun o => ?_⟩⟩
  cases o with
  | first hacc => exact hno 1 one_pos _ hacc.2
  | soc p _ _ hacc => exact hno 1 one_pos _ hacc.2
  | rung j _ _ _ _ _ hacc => exact hno _ (by positivity) _ hacc.2
  | restore j _ _ _ _ _ hlow =>
    have : wbP.alphaMin (1 / 2) (flatD.meas st.x).θ (-1) = 0 := ham
    rw [this] at hlow
    have : (0 : ℝ) < 1 * (1 / 2) ^ j := by positivity
    linarith

/-- The smooth feasible data: `θ ≡ 0`, `φ(y) = −y + 4y²`, trial `x + α`, model slope `−1`
(the true slope of `φ` at `0`). At `x = 0`, Armijo with `η` holds iff `4α ≤ 1 − η`. -/
noncomputable def fmMeas (y : ℝ) : Meas := ⟨0, -y + 4 * y ^ 2, le_rfl⟩

/-- See `fmMeas`. -/
noncomputable def fmD : LSData ℝ := LSData.ofSlope fmMeas (fun x α => x + α) (fun _ => -1)

/-- The start state: the point `0`, empty filter. -/
def fmSt : FSt ℝ := ⟨0, ∅⟩

/-- SOC at the WB06 defaults `pmax = 4`, `κ_soc = 0.99`; every corrected point is `x + 1`. -/
noncomputable def fmS : SocRule ℝ := ⟨4, 99 / 100, fun x _ => x + 1, fun _ => True⟩

theorem fm_theta : (curM fmD fmSt).θ = 0 := rfl

/-- At `fmSt`, a point `y` judged at `α > 0` is acceptable iff it is f-type: admissible to the
empty filter and Armijo. -/
theorem fm_accPt_iff {α : ℝ} (hα : 0 < α) (y : ℝ) :
    AccPt wbP wbη fmD fmSt α y ↔ -y + 4 * y ^ 2 ≤ wbη * (α * -1) := by
  have hsw : wbP.switching (curM fmD fmSt) (fmD.model fmSt.x α) α :=
    switching_at_feasible wbP fm_theta (by simp [fmD, LSData.ofSlope]; linarith) hα
  constructor
  · rintro (⟨_, _, harm⟩ | ⟨_, hns, _⟩)
    · simpa [armijo, fmD, LSData.ofSlope, curM, fmMeas, fmSt] using harm
    · exact absurd hsw hns
  · intro h
    left
    refine ⟨fun hin => hin, hsw, ?_⟩
    simpa [armijo, fmD, LSData.ofSlope, curM, fmMeas, fmSt] using h

/-- Steps `α ≥ 1/4` are rejected at `fmSt` (`4α ≥ 1 > 1 − η`). -/
theorem fm_reject {α : ℝ} (hα : 1 / 4 ≤ α) :
    ¬ Acceptable (wbP.strategy wbP.openRegion) wbη fmD fmSt α := by
  rw [← accPt_trial, fm_accPt_iff (by linarith)]
  simp only [fmD, LSData.ofSlope, fmSt, zero_add, wbη]
  nlinarith

/-- Steps `0 < α ≤ (1 − η)/4` are accepted at `fmSt`. -/
theorem fm_accept {α : ℝ} (hα : 0 < α) (hle : α ≤ (1 - wbη) / 4) :
    Acceptable (wbP.strategy wbP.openRegion) wbη fmD fmSt α := by
  rw [← accPt_trial, fm_accPt_iff hα]
  simp only [fmD, LSData.ofSlope, fmSt, zero_add]
  nlinarith

/-- Every corrected point (`y = 1`) is rejected at the first trial. -/
theorem fm_soc_reject (p : ℕ) : ¬ AccPt wbP wbη fmD fmSt 1 (fmS.pt fmSt.x p) := by
  rw [fm_accPt_iff one_pos]
  simp only [fmS, fmSt, wbη]
  norm_num

/-- The floored rule on `fmD` with floor `1/4`: base W&B05 (18), `γ_α = 0.05` (WB06 default). -/
noncomputable def fmFloored : ℝ → ℝ :=
  flooredAlphaMin (fun x => wbP.alphaMin (1 / 20) (fmD.meas x).θ (-1)) (1 / 4)

theorem fm_floored_val : fmFloored fmSt.x = 1 / 4 := by
  simp only [fmFloored, flooredAlphaMin]
  rw [show (fmD.meas fmSt.x).θ = 0 from rfl, alphaMin_feasible wbP _ (by norm_num)]
  norm_num

/-- The restore outcome of the floored search on `fmD`: rungs `1, 1/2, 1/4` are rejected, and
`1/8 < 1/4` sends the search to restoration. -/
noncomputable def fmRestore : LSOut wbP wbη fmD (1 / 2) (fun _ => 1) fmFloored fmS fmSt :=
  .restore 3 (by norm_num) (fun h => fm_reject (by norm_num) h.2) (fun p _ h => fm_soc_reject p h.2)
    (fun i hi hlt => by
      rw [fm_floored_val]
      interval_cases i <;> norm_num)
    (fun i hi hlt h => fm_reject (by interval_cases i <;> norm_num) h.2)
    (by rw [fm_floored_val]; norm_num)

/-- **RULE-LEVEL countermodel: the FLOORED rule requests restoration at a FEASIBLE point.** On
smooth data (`θ ≡ 0`, `φ(y) = −y + 4y²`, the model slope `−1` is the true slope), at the WB06
default constants (`η = 10⁻⁴`, `γ_α = 0.05`, `pmax = 4`, `κ_soc = 0.99`, `r = 1/2`, `αtop = 1`)
with `θ(x) = 0`, `gᵀd = −1 < 0` and a floor `1/4 > 0`: W&B05 (18) is `0` there, so
`α_min = max(0, 1/4) = 1/4`; the first trial, the four SOC points and the rungs `1/2`, `1/4` fail
Armijo (the Armijo window is `α ≤ (1 − η)/4 < 1/4`), and the rung `1/8 < 1/4` is not evaluated:
the outcome is RESTORE at `θ = 0`. So `lsOut_restore_theta_pos` is FALSE for the floored rule.
**A fact the code needs: the floored rule's restoration request does not imply
infeasibility.** A consumer of the restore outcome (e.g. `Commit.restore`'s `hθ : 0 < θ`, or a
restoration phase that assumes `θ > 0`) must not read infeasibility from it; at `θ = 0` the
un-floored rule would have accepted the rung `1/8` (`IpmLineSearchConsistency`). Class:
RULE-LEVEL (about the floored rule; concrete data, no code path or shipped floor value is
claimed). Exact reals (rule 7). -/
theorem floored_restore_at_feasible :
    ∃ (P : FilterParams) (η : ℝ) (D : LSData ℝ) (st : FSt ℝ) (S : SocRule ℝ) (αtop : ℝ → ℝ)
      (γα floor : ℝ) (gd : ℝ → ℝ)
      (o : LSOut P η D (1 / 2) αtop
        (flooredAlphaMin (fun x => P.alphaMin γα (D.meas x).θ (gd x)) floor) S st),
      0 < η ∧ 0 < γα ∧ 0 < floor ∧ D.Linear gd ∧ (curM D st).θ = 0 ∧ gd st.x < 0 ∧
      0 < αtop st.x ∧ P.alphaMin γα (curM D st).θ (gd st.x) = 0 ∧ o.IsRestore ∧
      ¬ 0 < (curM D st).θ :=
  ⟨wbP, wbη, fmD, fmSt, fmS, fun _ => 1, 1 / 20, 1 / 4, fun _ => -1, fmRestore,
    by norm_num [wbη], by norm_num, by norm_num, LSData.ofSlope_linear _ _ _, fm_theta,
    by norm_num, one_pos, by rw [fm_theta]; exact alphaMin_feasible wbP _ (by norm_num),
    trivial, by rw [fm_theta]; exact lt_irrefl 0⟩

/-- Data for `soc_two_trials_htype_main`: the current point `0` and the trial point `1` have
`(θ, φ) = (1, 0)`; every corrected point `n ≥ 2` has `(1/2, 1)`; model slope `0`. -/
noncomputable def hmMeas (n : ℕ) : Meas :=
  if n ≤ 1 then ⟨1, 0, zero_le_one⟩ else ⟨1 / 2, 1, by norm_num⟩

/-- See `hmMeas`. -/
noncomputable def hmD : LSData ℕ := LSData.ofSlope hmMeas (fun _ _ => 1) (fun _ => 0)

/-- The filter `{θ > 1/4, φ > 1/2}` (an open quadrant, up-closed). -/
def hmSt : FSt ℕ := ⟨0, {q | 1 / 4 < q.1 ∧ 1 / 2 < q.2}⟩

/-- `pmax = 2`, `κ_soc = 0.99`, corrected point `p` is `p + 1`. -/
noncomputable def hmS : SocRule ℕ := ⟨2, 99 / 100, fun _ p => p + 1, fun _ => True⟩

/-- **RULE-LEVEL countermodel: without the A-5.7 clause, the h-type regime admits a SECOND SOC
trial.** At the WB06 default constants (`κ_soc = 0.99 ≤ 1 − γ_θ`), with the switching condition
failing at the first trial (model slope `0`), the first corrected point `(θ, φ) = (1/2, 1)`
passes (8a) and the `κ_soc` decrease but lies in the (up-closed) filter, which does not contain
the current point: it is rejected, and under the main rule `SocReached` (the loop continues after
a filter rejection, per hven's behaviour as stated on 2026-12-16) SOC trial `2` is performed, while
the A-5.7 rule stops. So `soc_one_trial_htype_A57` needs its A-5.7 clause. Class: RULE-LEVEL.
Exact reals (rule 7). -/
theorem soc_two_trials_htype_main :
    ∃ (P : FilterParams) (η : ℝ) (D : LSData ℕ) (st : FSt ℕ) (S : SocRule ℕ) (αtop : ℕ → ℝ),
      S.κsoc ≤ 1 - P.γθ ∧ ¬ P.switching (curM D st) (D.model st.x (αtop st.x)) (αtop st.x) ∧
      FilterParams.UpClosed st.s ∧ (curM D st).pair ∉ st.s ∧
      SocReached P η D αtop S st 2 ∧ ¬ SocReachedA57 P η D αtop S st 2 := by
  have hmem : (hmD.meas (hmS.pt hmSt.x 1)).pair ∈ hmSt.s := by
    simp [hmD, LSData.ofSlope, hmMeas, hmS, hmSt, Meas.pair]; norm_num
  have hns : ¬ wbP.switching (curM hmD hmSt) (hmD.model hmSt.x 1) 1 := by
    rintro ⟨hm, _⟩; simp [hmD, LSData.ofSlope] at hm
  refine ⟨wbP, wbη, hmD, hmSt, hmS, fun _ => 1, by norm_num [hmS, wbP], hns,
    fun a ha b h1 h2 => ⟨lt_of_lt_of_le ha.1 h1, lt_of_lt_of_le ha.2 h2⟩, ?_, ?_, ?_⟩
  · simp [curM, hmD, LSData.ofSlope, hmMeas, hmSt, Meas.pair]
  · refine ⟨by norm_num, by norm_num [hmS], ⟨trivial, ?_⟩, fun q hq hq2 => ?_⟩
    · simp [socGate, curM, trialM, hmD, LSData.ofSlope, hmMeas, hmSt]
    · obtain rfl : q = 1 := by omega
      refine ⟨?_, trivial, ?_⟩
      · rintro (⟨hin, _⟩ | ⟨hin, _⟩) <;> exact hin hmem
      · simp [socθold, hmD, LSData.ofSlope, hmMeas, hmS, hmSt]; norm_num
  · rintro ⟨_, _, _, h⟩
    exact (h 1 le_rfl (by norm_num)).2.2.1 hmem

end LSTerm

end IpmV021

end GlobalizationProofs
