import Mathlib

/-!
# IC-5: step-length rules preserve interiority (strat Q2); kNone totality (strat Q3)

Code pinned at `m8-api-round` @ f651ed1f8.

## Q2 — fraction-to-boundary interiority

`max_step_to_boundary` (`include/hven/detail/barrier/barrier_math.h:62-73`): per block, the
largest `α ∈ (0, 1]` with `s + α·ds ≥ (1 − bfrac)·s` componentwise, computed as the min over
components of `(if ds < −bfrac·s then −bfrac·s/ds else 1)`. The step assignment
(`ipm_solver_globalization.cpp:933-961`): under the default `kEqualityMultipliersPrimal`, the
primal/slack blocks get `Smax` (the min of the primal-side caps), the inequality multipliers
`Lmax` (the dual-side caps), the equality multipliers the PRIMAL step; under `kAllMinimum`
every block gets `min(Smax, Lmax)`. (The shipped enum has exactly these two rules — the
pre-retirement `kEqMultMax`-style variants are gone; `refuse_removed_enumerator` guards the
hole, `ipm_options.cpp:285`.)
* `ftbAlpha_pos`/`ftbAlpha_le_one`: the per-component cap lies in `(0, 1]`;
* `ftb_keeps_margin` + `ftb_keeps_positive`: EVERY `α ∈ (0, cap]` keeps the component at or
  above `(1 − bfrac)·s > 0` — interiority for the whole backtracking ladder, not only at
  `α = cap`;
* `block_min_safe`: a block stepped at the min of several caps keeps every component's margin —
  so both shipped rules preserve interiority of every CAPPED variable (`kAllMinimum` because
  `min(Smax, Lmax)` is ≤ each cap, the default because each block's step is ≤ its own caps);
* `eqmult_sign_unprotected`: the equality multipliers are NOT a capped block — no cap is
  derived from `λ_e` itself, and a full admissible step can flip its sign. This is the formal
  retire rationale for any variant that steps `λ_e` by a boundary rule expecting sign
  protection: the protection does not exist to begin with (the retired Dual/Maximum variants'
  register note).

## Q3 — kNone totality and the stall detector

Under the feasibility stage's default no-line-search configuration every fraction-to-boundary
step is ACCEPTED, so the rejected-trial gate that dispatches the recovery chain is never
consulted (`feasibility_stall.h:28-40`'s header argument). `FeasibilityStallDetector::observe`
(`:73-82`): fires after `kFeasStallWindow = 50` consecutive observations at or above
`kFeasStallGrowthFactor = 1.25` times the best-seen violation; any observation below the mark
resets the count (and, when a new low, the best); the `best > 0` guard keeps an exactly
feasible stage from reading every observation as elevated.
* `kNone_dispatch_never`: with every trial accepted, a dispatch that requires a rejected trial
  is identically false — the compensating signal must come from elsewhere;
* `observe_fires_iff`: the per-step fire characterization (the guard, the elevation, and the
  window, exactly);
* `plateau_or_decrease_never_fires`: a stage sitting at or below its best never accumulates a
  window — plateaus and improvement never fire (the deliberate narrowing);
* `zero_best_never_fires`: the finishing-stage guard — at `best ≤ 0` nothing fires;
* `elevated_window_fires`: 50 consecutive elevated observations from a fresh window DO fire —
  not a dead switch. The detector is the exact ELEVATED-WORSENING detector, and only that: by
  its own theorems, plateaus and slow improvement never fire; it is not a complete replacement
  for rejected-trial dispatch.

## Code hypotheses

Y1. Transcriptions as cited above (`max_step_to_boundary`, the two-rule step assignment, the
    detector); exact arithmetic.
Y2. `bfrac ∈ (0, 1)` at every call (the τ the governor supplies) and every capped component is
    strictly positive at the iterate (the IPM interior invariant).
Y3. The feasibility stage's acceptance is identically true under its default configuration
    (`feasibility_stall.h` header; the dispatch predicate conjoins a rejected trial).
-/

namespace GlobalizationProofs

namespace IpmStepRules

/-! ## Q2 -/

/-- The per-component fraction-to-boundary cap (`barrier_math.h:64-71`). -/
noncomputable def ftbAlpha (bfrac s ds : ℝ) : ℝ :=
  if ds < -bfrac * s then -bfrac * s / ds else 1

theorem ftbAlpha_pos {bfrac s : ℝ} (hb : 0 < bfrac) (hs : 0 < s) (ds : ℝ) :
    0 < ftbAlpha bfrac s ds := by
  unfold ftbAlpha
  by_cases h : ds < -bfrac * s
  · rw [ite_eq_left_of_eq_true _ _ (by simpa using h)]
    have hds : ds < 0 := lt_trans h (by nlinarith)
    exact div_pos_of_neg_of_neg (by nlinarith) hds
  · rw [ite_eq_right_of_eq_false _ _ (by simpa using h)]
    norm_num

theorem ftbAlpha_le_one {bfrac s : ℝ} (hb : 0 < bfrac) (hs : 0 < s) (ds : ℝ) :
    ftbAlpha bfrac s ds ≤ 1 := by
  unfold ftbAlpha
  by_cases h : ds < -bfrac * s
  · rw [ite_eq_left_of_eq_true _ _ (by simpa using h)]
    have hds : ds < 0 := lt_trans h (by nlinarith)
    rw [div_le_one_iff]
    exact Or.inr (Or.inr ⟨hds, le_of_lt h⟩)
  · rw [ite_eq_right_of_eq_false _ _ (by simpa using h)]

/-- **Every α in `(0, cap]` keeps the fraction-to-boundary margin**: `(1−bfrac)·s ≤ s + α·ds`.
Interiority holds for the whole backtracking ladder below the cap, not only at the cap. -/
theorem ftb_keeps_margin {bfrac s ds α : ℝ} (hb : 0 < bfrac) (hs : 0 < s)
    (h0 : 0 ≤ α) (hle : α ≤ ftbAlpha bfrac s ds) (hα1 : α ≤ 1) :
    (1 - bfrac) * s ≤ s + α * ds := by
  unfold ftbAlpha at hle
  by_cases h : ds < -bfrac * s
  · rw [ite_eq_left_of_eq_true _ _ (by simpa using h)] at hle
    have hds : ds < 0 := lt_trans h (by nlinarith)
    -- α ≤ (−bfrac·s)/ds and ds < 0 give α·ds ≥ −bfrac·s
    have hkey : -bfrac * s ≤ α * ds := by
      have := mul_le_mul_of_nonpos_right hle (le_of_lt hds)
      rwa [div_mul_cancel₀ _ (ne_of_lt hds)] at this
    nlinarith
  · rw [ite_eq_right_of_eq_false _ _ (by simpa using h)] at hle
    have hdge : -bfrac * s ≤ ds := not_lt.mp h
    have : α * (-bfrac * s) ≤ α * ds := mul_le_mul_of_nonneg_left hdge h0
    nlinarith [mul_le_mul_of_nonneg_right hα1 (by nlinarith : (0:ℝ) ≤ bfrac * s)]

/-- The margin is strictly positive, so the stepped component stays strictly positive. -/
theorem ftb_keeps_positive {bfrac s ds α : ℝ} (hb : 0 < bfrac) (hb1 : bfrac < 1) (hs : 0 < s)
    (h0 : 0 ≤ α) (hle : α ≤ ftbAlpha bfrac s ds) (hα1 : α ≤ 1) : 0 < s + α * ds :=
  lt_of_lt_of_le (by nlinarith) (ftb_keeps_margin hb hs h0 hle hα1)

/-- **A block stepped at the min of several caps keeps every component's margin** — both
shipped rules (`kEqualityMultipliersPrimal`: each block at its own blockwise min;
`kAllMinimum`: everything at `min(Smax, Lmax)`) preserve interiority of every capped
component. -/
theorem block_min_safe {bfrac : ℝ} (hb : 0 < bfrac) (hb1 : bfrac < 1) {n : ℕ}
    (s ds : Fin n → ℝ) (hs : ∀ i, 0 < s i) {α : ℝ} (h0 : 0 ≤ α) (hα1 : α ≤ 1)
    (hle : ∀ i, α ≤ ftbAlpha bfrac (s i) (ds i)) :
    ∀ i, 0 < s i + α * ds i := fun i =>
  ftb_keeps_positive hb hb1 (hs i) h0 (hle i) hα1

/-- **The equality multipliers are unprotected**: `λ_e` is a free (sign-unconstrained) block —
no fraction-to-boundary cap is derived from it, and a full admissible step (`α = 1`, every
capped block safe) can flip its sign. The witness: `λ_e = 1`, `dλ_e = −10`, no capped block
binding (`cap = 1`). Retire rationale for boundary-rule variants on `λ_e`. -/
theorem eqmult_sign_unprotected :
    ∃ lam dlam α : ℝ, 0 < α ∧ α ≤ 1 ∧ 0 < lam ∧ lam + α * dlam < 0 :=
  ⟨1, -10, 1, by norm_num, le_rfl, by norm_num, by norm_num⟩

/-! ## Q3 -/

/-- **kNone totality**: a recovery dispatch that requires a rejected trial is identically false
in a stage whose acceptance is identically true (Y3) — the stall detector below is the
compensating signal, the only one such a stage has. -/
theorem kNone_dispatch_never (accepted dispatch : ℕ → Prop)
    (hacc : ∀ k, accepted k) (hgate : ∀ k, dispatch k → ¬ accepted k) : ∀ k, ¬ dispatch k :=
  fun k hd => hgate k hd (hacc k)

/-- `FeasibilityStallDetector`'s state (`feasibility_stall.h:51-57`): best-seen violation and
the consecutive-elevated count. -/
structure Det where
  best : ℝ
  elev : ℕ

/-- One `observe` (`feasibility_stall.h:73-82`), transcribed: `g` is
`kFeasStallGrowthFactor = 1.25`, `W` is `kFeasStallWindow = 50`. Returns the new state and
whether the stage is declared worsening. -/
noncomputable def observe (g : ℝ) (W : ℕ) (d : Det) (θ : ℝ) : Det × Prop :=
  if 0 < d.best ∧ g * d.best ≤ θ then
    (⟨d.best, d.elev + 1⟩, W ≤ d.elev + 1)
  else
    (⟨min d.best θ, 0⟩, False)

/-- **The per-step fire characterization**: `observe` fires iff the best is positive, the
observation is elevated, and the incremented count reaches the window — exactly the three
conjuncts, nothing else. -/
theorem observe_fires_iff (g : ℝ) (W : ℕ) (d : Det) (θ : ℝ) :
    (observe g W d θ).2 ↔ (0 < d.best ∧ g * d.best ≤ θ) ∧ W ≤ d.elev + 1 := by
  unfold observe
  by_cases h : 0 < d.best ∧ g * d.best ≤ θ
  · rw [ite_eq_left_of_eq_true _ _ (by simpa using h)]
    simp [h]
  · rw [ite_eq_right_of_eq_false _ _ (by simpa using h)]
    simp [h]

/-- **Plateaus and improvement never fire** (the deliberate narrowing): an observation at or
below the best resets the window — for `g > 1` and any state, `θ ≤ best` cannot fire and
zeroes the count. -/
theorem plateau_or_decrease_never_fires {g : ℝ} (hg : 1 < g) (W : ℕ) (d : Det) {θ : ℝ}
    (hθ : θ ≤ d.best) : ¬ (observe g W d θ).2 ∧ (observe g W d θ).1.elev = 0 := by
  have hcond : ¬ (0 < d.best ∧ g * d.best ≤ θ) := by
    rintro ⟨hpos, hel⟩
    nlinarith
  unfold observe
  rw [ite_eq_right_of_eq_false _ _ (by simpa using hcond)]
  exact ⟨not_false, rfl⟩

/-- **The finishing-stage guard**: at `best ≤ 0` (an exactly feasible best) nothing fires and
nothing accumulates. -/
theorem zero_best_never_fires (g : ℝ) (W : ℕ) {d : Det} (hbest : d.best ≤ 0) (θ : ℝ) :
    ¬ (observe g W d θ).2 ∧ (observe g W d θ).1.elev = 0 := by
  have hcond : ¬ (0 < d.best ∧ g * d.best ≤ θ) := fun h => absurd h.1 (not_lt.mpr hbest)
  unfold observe
  rw [ite_eq_right_of_eq_false _ _ (by simpa using hcond)]
  exact ⟨not_false, rfl⟩

/-- The detector state after `j` observations from a fresh window at best `b`. -/
noncomputable def run (g : ℝ) (W : ℕ) (b : ℝ) (θ : ℕ → ℝ) : ℕ → Det
  | 0 => ⟨b, 0⟩
  | j + 1 => (observe g W (run g W b θ j) (θ j)).1

/-- **The detector is not a dead switch**: from a fresh window (`elev = 0`, positive best), `W`
consecutive elevated observations fire on the `W`-th. Elevated observations never move the
best, so the elevation mark is frozen along the run. The detector is the exact
ELEVATED-WORSENING detector — by `plateau_or_decrease_never_fires`, plateaus and slow
improvement never fire — not a complete replacement for the rejected-trial dispatch
`kNone_dispatch_never` silences. -/
theorem elevated_window_fires {g : ℝ} (W : ℕ) (hW : 1 ≤ W) {b : ℝ} (hb : 0 < b)
    (θ : ℕ → ℝ) (hel : ∀ j < W, g * b ≤ θ j) :
    (observe g W (run g W b θ (W - 1)) (θ (W - 1))).2 := by
  have hstate : ∀ j, j ≤ W - 1 → run g W b θ j = ⟨b, j⟩ := by
    intro j hj
    induction j with
    | zero => rfl
    | succ m ihm =>
      have hcond : 0 < (⟨b, m⟩ : Det).best ∧ g * (⟨b, m⟩ : Det).best ≤ θ m :=
        ⟨hb, hel m (by omega)⟩
      show (observe g W (run g W b θ m) (θ m)).1 = _
      rw [ihm (by omega)]
      unfold observe
      rw [ite_eq_left_of_eq_true _ _ (by simpa using hcond)]
  rw [hstate (W - 1) le_rfl]
  have hcond : 0 < (⟨b, W - 1⟩ : Det).best ∧ g * (⟨b, W - 1⟩ : Det).best ≤ θ (W - 1) :=
    ⟨hb, hel (W - 1) (by omega)⟩
  unfold observe
  rw [ite_eq_left_of_eq_true _ _ (by simpa using hcond)]
  show W ≤ (W - 1) + 1
  omega

end IpmStepRules

end GlobalizationProofs
