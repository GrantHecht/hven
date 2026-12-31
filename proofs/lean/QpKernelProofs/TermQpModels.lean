import QpKernelProofs.TermQpLeast
import QpKernelProofs.TermQpTest

/-!
# Small quadratic programs for the active-set machine: countermodels and runs

Exact arithmetic. What fails when a hypothesis of `TermQp`, `TermQpReach` or `TermQpLeast` is
dropped, and instances that meet the hypotheses. Every instance has at most three variables.

Countermodels:
* `minimum_step_rhs_outside`: a minimum step in the ratio test takes the right-hand side out of the
  finite set of sides and start values.
* `newton_departure_blocked`: with independent active rows the direction of the method can have
  a step of length zero, so T3 fails.
* `fan_stuck`: without independent active rows the machine with T3 can be stuck.
* `wheel_cycles`, `wheel_not_min`: without independent active rows, and with free choices, a run can
  cycle for ever at a point that is not the solution, on a strictly convex program.
* `ray_no_step`: without a lower bound on the objective there may be no step.
* `dup_active_dependent`, `fan_active_dependent`: a nonsingular basis, or independent working rows,
  does not make the active rows independent.

Runs and instances: `corner_reaches`, `corner_run` (a DELETE of length zero), `frozen_run` (a
temporary, two finite sides, negative curvature), `wheel_reaches_least` (the least-label rule).

Not exercised by any instance: a label with equal sides, APPEND, a MOVE in state K, a basis repair,
an explicit run that obeys the least-label rule at a tie.
-/

namespace QpKernelProofs

namespace QpLink

open Matrix

/-! ### Counterexamples -/

/-- **A minimum step takes the right-hand side out of the finite set.** One variable, objective
`-x`, one row `x ≤ 0`, working tolerance `δ`, minimum step `τ ≤ δ`. From any `x₀` in `(-τ, 0)` the
ratio test with a minimum step returns `min(δ - x₀, max(-x₀, τ)) = τ`; the row is added at `x₀ + τ >
0`. The test of the method passes there (no direction is left), but no right-hand side made of the
side `0` and the value `x₀` at the start fits. Class: RULE-LEVEL. -/
theorem minimum_step_rhs_outside {τ δ x₀ : ℝ} (hτδ : τ ≤ δ) (h1 : -τ < x₀) (h2 : x₀ < 0)
    (doneK : MState Unit (Fin 1 → ℝ) → Prop) (o₁ o₂ o₃ : MState Unit (Fin 1 → ℝ) → Unit → Prop) :
    let x := x₀ + min (δ - x₀) (max (-x₀) τ)
    0 < x ∧ x ≤ δ ∧
      (∀ d : Fin 1 → ℝ, (∀ i ∈ ({()} : Finset Unit), (fun _ => 1 : Fin 1 → ℝ) ⬝ᵥ d = 0) →
        qGrad (0 : Matrix (Fin 1) (Fin 1) ℝ) (fun _ => -1) (fun _ => x) ⬝ᵥ d = 0) ∧
      ¬ (qpTermModel (H := 0) (by simp [Matrix.IsSymm]) (fun _ => -1) (fun _ _ => 1)
        (rhsSet_finite fun _ : Unit => {0, x₀}) doneK o₁ o₂ o₃).done
          ⟨{()}, ∅, fun _ => x, false, none⟩ := by
  intro x
  have hx : x = x₀ + τ := by
    simp only [x]
    rw [max_eq_right (by linarith), min_eq_right (by linarith)]
  refine ⟨by linarith, by linarith, fun d hd => ?_, ?_⟩
  · have := hd () (by simp)
    simp [dotProduct] at this
    simp [qGrad, dotProduct, this]
  · simp only [qpTermModel, Bool.false_eq_true, ↓reduceIte]
    rintro ⟨b, hb, hf, -⟩
    have h3 := hb ()
    have h4 := hf () (by simp)
    simp [dotProduct] at h3 h4
    rcases h3 with h3 | h3 <;> linarith

namespace QpData

/-- Two variables, `x ≥ 0`, `y ≥ 0`, `H = [2 1; 1 2]`, `g = (-1, 0)`. -/
noncomputable def corner : QpData (Fin 2) (Fin 2) where
  H := !![2, 1; 1, 2]
  symm := by ext i j; fin_cases i <;> fin_cases j <;> rfl
  g := ![-1, 0]
  a := ![![1, 0], ![0, 1]]
  lo := 0
  up := ⊤
  T0 := ∅
  τ := 0

theorem corner_indep (s : Set (Fin 2)) : LinearIndepOn ℝ corner.a s := by
  suffices h : LinearIndepOn ℝ corner.a Set.univ from h.mono (Set.subset_univ s)
  rw [linearIndepOn_univ_iff, Fintype.linearIndependent_iff]
  intro c hc
  have h0 := congrFun hc 0
  have h1 := congrFun hc 1
  simp [corner, Fin.sum_univ_two] at h0 h1
  exact Fin.forall_fin_two.mpr ⟨h0, h1⟩

/-- **T3 fails for the direction of the method, also with independent active rows.** At the origin
of `corner` with the first row working, the state is one of the method, stationary, and the first
row may be deleted. The Newton direction `(2/3, -1/3)` of the new face is a direction of descent,
but no step of positive length along it is feasible: the second row blocks at once. Class:
RULE-LEVEL (the rule in exact arithmetic; a degenerate vertex, as `y ≥ 0` is active and not
working). -/
theorem newton_departure_blocked (app : MState (Fin 2) (Fin 2 → ℝ) → Fin 2 → Prop) :
    let σ : MState (Fin 2) (Fin 2 → ℝ) := ⟨{0}, ∅, 0, false, none⟩
    let p : Fin 2 → ℝ := ![2 / 3, -1 / 3]
    corner.Good σ ∧ corner.Licq σ.x σ.T ∧ (corner.model app).done σ ∧ (corner.model app).delOk σ 0 ∧
      corner.H *ᵥ p + qGrad corner.H corner.g σ.x = 0 ∧ qGrad corner.H corner.g σ.x ⬝ᵥ p < 0 ∧
      corner.Blocks σ.x p 1 ∧ ∀ α : ℝ, 0 ≤ α → corner.Feas (σ.x + α • p) → α = 0 := by
  intro σ p
  have hg : corner.Good σ := by
    refine ⟨by simp [σ], by simp [σ], fun i => ?_, fun i _ => ?_, by simp [σ], corner_indep _,
      by simp [σ]⟩
    · simp [σ, act, corner]
    · simp [σ, act, corner, AtSide]
  have hm : corner.Mult σ.x (σ.W ∪ σ.T) ![-1, 0] := by
    refine ⟨by simp [σ, Fin.forall_fin_two], ?_⟩
    ext i; fin_cases i <;> simp [σ, qGrad, corner, Fin.sum_univ_two]
  refine ⟨hg, corner_indep _, hg.done_iff.mpr hm.stat, ⟨_, hm, Or.inl ⟨?_, ?_, ?_⟩⟩, ?_, ?_, ?_,
    fun α h0 hf => ?_⟩
  · simp [σ, act, corner]
  · simp [σ, act, corner]
  · simp
  · ext i; fin_cases i <;> simp [σ, p, qGrad, corner] <;> norm_num
  · simp [σ, p, qGrad, corner, dotProduct, Fin.sum_univ_two]
  · refine Or.inr ⟨by simp [σ, act, corner], ?_⟩
    simp [p, corner, dotProduct, Fin.sum_univ_two]
    norm_num
  · have h1 : (0 : EReal) ≤ ((corner.act (σ.x + α • p) 1 : ℝ) : EReal) := (hf 1).1
    rw [← EReal.coe_zero, EReal.coe_le_coe_iff] at h1
    simp [σ, p, act, corner, dotProduct, Fin.sum_univ_two] at h1
    linarith

/-- **The hypotheses of `qp_reaches` can be met**: `corner` satisfies them, and its run from the
state of `newton_departure_blocked` ends at the minimizer. -/
theorem corner_reaches (app : MState (Fin 2) (Fin 2 → ℝ) → Fin 2 → Prop) :
    ∃ σ, Relation.ReflTransGen (corner.model app).StepZ ⟨{0}, ∅, 0, false, none⟩ σ ∧
      (corner.model app).Terminal σ ∧
      ∀ y, corner.Feas y → qModel corner.H corner.g σ.x ≤ qModel corner.H corner.g y := by
  have hq : ∀ d : Fin 2 → ℝ, 0 ≤ d ⬝ᵥ (corner.H *ᵥ d) := fun d => by
    simp [corner, mulVec, dotProduct, Fin.sum_univ_two]
    nlinarith [sq_nonneg (d 0 + d 1), sq_nonneg (d 0), sq_nonneg (d 1)]
  obtain ⟨σ, hr, ht, -, hk⟩ := qp_reaches (D := corner) (app := app) ⟨-1, fun y _ => by
      simp [qModel, corner, mulVec, dotProduct, Fin.sum_univ_two]
      nlinarith [sq_nonneg (y 0 + y 1), sq_nonneg (y 0 - 1), sq_nonneg (y 1)]⟩
    (fun x _ T _ _ => corner_indep _) _ (newton_departure_blocked app).1
  exact ⟨σ, hr, ht, fun y hy => hk.global_min hq hy⟩

/-- Two variables, three rows through the origin: `x ≥ 0`, `y ≥ 0`, `y - x ≥ 0`; `H = I`,
`g = (-1, 3)`. -/
noncomputable def fan : QpData (Fin 2) (Fin 3) where
  H := 1
  symm := by simp [Matrix.IsSymm]
  g := ![-1, 3]
  a := ![![1, 0], ![0, 1], ![-1, 1]]
  lo := 0
  up := ⊤
  T0 := ∅
  τ := 0

/-- **With T3 the machine can be stuck**: without independent active rows `Enabled` is false, for a
strictly convex objective and a state of the method. The origin is the solution of `fan`, but with
the first two rows working the first multiplier is negative; every departure to a feasible point
would have to lower `q`. Class: RULE-LEVEL (the machine with T3; a degenerate vertex). The machine
with departures of length zero is not stuck here (`Good.progress`). -/
theorem fan_stuck (app : MState (Fin 3) (Fin 2 → ℝ) → Fin 3 → Prop) :
    let σ : MState (Fin 3) (Fin 2 → ℝ) := ⟨{0, 1}, ∅, 0, false, none⟩
    fan.Good σ ∧ ¬ (fan.model app).Terminal σ ∧
      (∀ y, fan.Feas y → qModel fan.H fan.g 0 ≤ qModel fan.H fan.g y) ∧
      (¬ ∃ σ', (fan.model app).Step σ σ' ∧ fan.Good σ') ∧ ¬ (fan.model app).Enabled fan.Good := by
  intro σ
  have hg : fan.Good σ := by
    refine ⟨by simp [σ], by simp [σ], fun i => ?_, fun i _ => ?_, by simp [σ], ?_, by simp [σ]⟩
    · simp [σ, act, fan]
    · simp [σ, act, fan, AtSide]
    · rw [linearIndepOn_finset_iff]
      intro c hc
      have h0 := congrFun hc 0
      have h1 := congrFun hc 1
      simp [σ, fan] at h0 h1
      simp [σ, h0, h1]
  have hm : fan.Mult σ.x (σ.W ∪ σ.T) ![-1, 3, 0] := by
    refine ⟨by simp [σ, Fin.forall_fin_succ], ?_⟩
    ext i; fin_cases i <;> simp [σ, qGrad, fan, Fin.sum_univ_three]
  have hd : (fan.model app).done σ := hg.done_iff.mpr hm.stat
  have hok : (fan.model app).delOk σ 0 :=
    ⟨_, hm, Or.inl ⟨by simp [σ, act, fan], by simp [σ, act, fan], by simp⟩⟩
  have hmin : ∀ y, fan.Feas y → qModel fan.H fan.g 0 ≤ qModel fan.H fan.g y := by
    intro y hy
    have h1 : (0 : EReal) ≤ ((fan.act y 0 : ℝ) : EReal) := (hy 0).1
    have h2 : (0 : EReal) ≤ ((fan.act y 2 : ℝ) : EReal) := (hy 2).1
    rw [← EReal.coe_zero, EReal.coe_le_coe_iff] at h1 h2
    simp [act, fan, dotProduct, Fin.sum_univ_two] at h1 h2
    simp [qModel, fan, dotProduct, Fin.sum_univ_two]
    nlinarith [sq_nonneg (y 0), sq_nonneg (y 1)]
  have hnt : ¬ (fan.model app).Terminal σ := fun ht => ht.2.2.2.2.2 0 (by simp [σ]) hok
  have hno : ¬ ∃ σ', (fan.model app).Step σ σ' ∧ fan.Good σ' := by
    rintro ⟨σ', hs, hg'⟩
    have hge : (fan.model app).q σ.x ≤ (fan.model app).q σ'.x := hmin _ hg'.feas
    cases hs with
    | moveBlk _ h => exact h hd
    | moveMin _ h => exact h hd
    | add h => cases h
    | thawAppend _ _ _ hj => simp [σ] at hj
    | append _ h => cases h
    | thawMove _ _ _ _ hj => simp [σ] at hj
    | deleteMove _ _ _ _ _ _ _ h => exact absurd h (not_lt.mpr hge)
  exact ⟨hg, hnt, hmin, hno, fun hE => hno (TermModel.progress hE hg.inv hg hnt)⟩

/-- One variable, `x ≥ 0`, objective `-x`: unbounded below. -/
noncomputable def ray : QpData (Fin 1) (Fin 1) where
  H := 0
  symm := by simp [Matrix.IsSymm]
  g := fun _ => -1
  a := fun _ _ => 1
  lo := 0
  up := ⊤
  T0 := ∅
  τ := 0

/-- **Boundedness below is needed.** At `x = 1` no step leads to a state of the method. Class:
LOGICAL COUNTERMODEL (the method reports an unbounded problem here). -/
theorem ray_no_step (app : MState (Fin 1) (Fin 1 → ℝ) → Fin 1 → Prop) :
    let σ : MState (Fin 1) (Fin 1 → ℝ) := ⟨∅, ∅, 1, false, none⟩
    ray.Good σ ∧ ¬ (ray.model app).Terminal σ ∧
      ¬ ∃ σ', (ray.model app).StepZ σ σ' ∧ ray.Good σ' := by
  intro σ
  have hg : ray.Good σ := by
    refine ⟨by simp [σ], by simp [σ], fun i => ?_, by simp [σ], by simp [σ], by simp [σ],
      by simp [σ]⟩
    simp [σ, act, ray, dotProduct]
  have hst : ∀ x, ¬ ray.Stat x ∅ := fun x h => by
    have := h 1 (by simp)
    simp [qGrad, ray, dotProduct] at this
  have hd : ¬ (ray.model app).done σ := fun h => hst _ (by simpa [σ] using hg.done_iff.mp h)
  refine ⟨hg, fun ht => hd ht.2.2.1, ?_⟩
  rintro ⟨σ', hs, hg'⟩
  cases hs with
  | base hs _ =>
    cases hs with
    | @moveBlk b x' _ _ hq =>
      have h1 := (hg'.held b rfl).1
      have hq : qModel ray.H ray.g x' ≤ qModel ray.H ray.g 1 := hq
      simp [qModel, ray, dotProduct] at hq
      simp [AtSide, act, ray, dotProduct] at h1
      rw [h1] at hq
      norm_num at hq
    | moveMin _ _ _ h => exact hst _ (by simpa [σ] using hg'.done_iff.mp h)
    | add h => cases h
    | thawAppend _ _ h => exact hd h
    | append _ h => cases h
    | thawMove _ _ h => exact hd h
    | deleteMove _ _ h => exact hd h
  | thawZero _ _ h => exact hd h
  | deleteZero _ _ h => exact hd h

/-- Three variables, six rows `aᵢᵀx ≥ 0` through the origin, `H = I`, `g = (1, 1, 0)`. The feasible
cone has the interior point `(-3, 3, 0)`. -/
noncomputable def wheel : QpData (Fin 3) (Fin 6) where
  H := 1
  symm := by simp [Matrix.IsSymm]
  g := ![1, 1, 0]
  a := ![![-1, 1, 1], ![-1, 1, -1], ![0, 1, 1], ![-1, 0, 1], ![-1, 0, -1], ![0, 1, -1]]
  lo := 0
  up := ⊤
  T0 := ∅
  τ := 0

theorem wheel_lo (i : Fin 6) : wheel.lo i = 0 := rfl
theorem wheel_up (i : Fin 6) : wheel.up i = ⊤ := rfl

/-- One turn of the cycle at the origin: DELETE `j` with a step of length zero along a direction of
descent `p` that `b` blocks, then ADD `b`. -/
theorem wheel_turn (app : MState (Fin 6) (Fin 3 → ℝ) → Fin 6 → Prop) {W W' W'' : Finset (Fin 6)}
    (h : wheel.Good ⟨W, ∅, 0, false, none⟩) {j b : Fin 6} (hj : j ∈ W) (hW' : W.erase j = W')
    (hW'' : insert b W' = W'') (μ : Fin 6 → ℝ) (p : Fin 3 → ℝ) (hμ0 : ∀ i ∉ W, μ i = 0)
    (hμ : wheel.g = ∑ i, μ i • wheel.a i) (hμj : μ j < 0) (hp : ∀ i ∈ W', wheel.a i ⬝ᵥ p = 0)
    (hd : wheel.g ⬝ᵥ p < 0) (hb : wheel.a b ⬝ᵥ p < 0) :
    ((wheel.model app).StepZ ⟨W, ∅, 0, false, none⟩ ⟨W', ∅, 0, false, some b⟩ ∧
      wheel.Good ⟨W', ∅, 0, false, some b⟩) ∧
      (wheel.model app).StepZ ⟨W', ∅, 0, false, some b⟩ ⟨W'', ∅, 0, false, none⟩ ∧
      wheel.Good ⟨W'', ∅, 0, false, none⟩ := by
  subst hW' hW''
  have hg0 : qGrad wheel.H wheel.g (0 : Fin 3 → ℝ) = wheel.g := by simp [qGrad]
  have hm : wheel.Mult (0 : Fin 3 → ℝ) (W ∪ ∅) μ := ⟨by simpa using hμ0, by rw [hg0, hμ]⟩
  have h0 : ∀ i, wheel.act (0 : Fin 3 → ℝ) i = 0 := fun i => dotProduct_zero _
  have h1 := delete_stepZ (app := app) h rfl rfl hm.stat (by simp) (by simp) hj
    ⟨μ, hm, Or.inl ⟨by simp [h0, wheel_lo], by simp [h0, wheel_up], hμj⟩⟩ (p := p)
    (by simpa using hp) (α := 0) le_rfl (by simpa [hg0] using hd) (by simpa [hg0] using hd.le)
    (by simpa using h.feas) (blk := some b)
    (fun b' hb' => by cases hb'; exact Or.inr ⟨by simp [h0, wheel_lo], hb⟩) (by simp) false
  simp only [zero_smul, add_zero] at h1
  refine ⟨h1, .base (.add (car' := false) rfl (by simp)) (Or.inl rfl), ?_⟩
  obtain ⟨h2, h3, h4⟩ := h1.2.held b rfl
  exact ⟨by simp, by simp, h.feas, fun i _ => by simp [AtSide, h0, wheel_lo], by simp,
    by simpa using h4, by simp⟩

/-- The twelve states of the cycle. -/
def wheelRun (k : ℕ) : MState (Fin 6) (Fin 3 → ℝ) :=
  match k % 12 with
  | 0 => ⟨{0, 2, 3}, ∅, 0, false, none⟩
  | 1 => ⟨{0, 2}, ∅, 0, false, some 4⟩
  | 2 => ⟨{0, 2, 4}, ∅, 0, false, none⟩
  | 3 => ⟨{2, 4}, ∅, 0, false, some 1⟩
  | 4 => ⟨{1, 2, 4}, ∅, 0, false, none⟩
  | 5 => ⟨{1, 4}, ∅, 0, false, some 5⟩
  | 6 => ⟨{1, 4, 5}, ∅, 0, false, none⟩
  | 7 => ⟨{1, 5}, ∅, 0, false, some 3⟩
  | 8 => ⟨{1, 3, 5}, ∅, 0, false, none⟩
  | 9 => ⟨{3, 5}, ∅, 0, false, some 0⟩
  | 10 => ⟨{0, 3, 5}, ∅, 0, false, none⟩
  | _ => ⟨{0, 3}, ∅, 0, false, some 2⟩

/-- **Without independent active rows a run may never end.** `wheel` is strictly convex, so it is
bounded below, and its feasible set has interior points. Six deletions of length zero, each of a
label with a multiplier of the wrong sign, each blocked by a row that the direction of descent
violates, lead back to the first state. The choices of the deleted label and of the blocker are made
by hand. The cycle is not a run of the rule that takes the least label, nor of the one that takes
the largest rate, among the blockers. Class: RULE-LEVEL, for control rule C with free choices only
(exact arithmetic; a degenerate vertex). -/
theorem wheel_cycles (app : MState (Fin 6) (Fin 3 → ℝ) → Fin 6 → Prop) :
    ∀ k, wheel.Good (wheelRun k) ∧ (wheel.model app).StepZ (wheelRun k) (wheelRun (k + 1)) ∧
      (wheelRun k).x = 0 := by
  have g0 : wheel.Good ⟨{0, 2, 3}, ∅, 0, false, none⟩ := by
    have h0 : ∀ i, wheel.act (0 : Fin 3 → ℝ) i = 0 := fun i => dotProduct_zero _
    refine ⟨by simp, by simp, fun i => ?_, fun i _ => ?_, by simp, ?_, by simp⟩
    · simp [h0, wheel_lo, wheel_up]
    · simp [h0, wheel_lo, AtSide]
    · rw [linearIndepOn_finset_iff]
      intro c hc
      have e0 := congrFun hc 0
      have e1 := congrFun hc 1
      have e2 := congrFun hc 2
      simp [wheel] at e0 e1 e2
      have h3 : c 3 = 0 := by linarith
      have h1 : c 0 = 0 := by linarith
      have h2 : c 2 = 0 := by linarith
      simp [h1, h2, h3]
  have t0 := wheel_turn app (W' := {0, 2}) (W'' := {0, 2, 4}) g0
    (j := 3) (b := 4) (by decide) (by decide) (by decide) ![0, 0, 1, -1, 0, 0]
    ![0, -1, 1] (by simp [Fin.forall_fin_succ])
    (by ext i; fin_cases i <;> simp [wheel, Fin.sum_univ_succ]) (by norm_num)
    (by simp [wheel, dotProduct, Fin.sum_univ_succ])
    (by simp [wheel, dotProduct, Fin.sum_univ_succ])
    (by simp [wheel, dotProduct, Fin.sum_univ_succ])
  have t1 := wheel_turn app (W' := {2, 4}) (W'' := {1, 2, 4}) t0.2.2
    (j := 0) (b := 1) (by decide) (by decide) (by decide) ![-2, 0, 3, 0, 1, 0]
    ![-1, -1, 1] (by simp [Fin.forall_fin_succ])
    (by ext i; fin_cases i <;> simp [wheel, Fin.sum_univ_succ] <;> norm_num) (by norm_num)
    (by simp [wheel, dotProduct, Fin.sum_univ_succ])
    (by simp [wheel, dotProduct, Fin.sum_univ_succ])
    (by simp [wheel, dotProduct, Fin.sum_univ_succ])
  have t2 := wheel_turn app (W' := {1, 4}) (W'' := {1, 4, 5}) t1.2.2
    (j := 2) (b := 5) (by decide) (by decide) (by decide) ![0, 2, -1, 0, -3, 0]
    ![-1, 0, 1] (by simp [Fin.forall_fin_succ])
    (by ext i; fin_cases i <;> simp [wheel, Fin.sum_univ_succ] <;> norm_num) (by norm_num)
    (by simp [wheel, dotProduct, Fin.sum_univ_succ])
    (by simp [wheel, dotProduct, Fin.sum_univ_succ])
    (by simp [wheel, dotProduct, Fin.sum_univ_succ])
  have t3 := wheel_turn app (W' := {1, 5}) (W'' := {1, 3, 5}) t2.2.2
    (j := 4) (b := 3) (by decide) (by decide) (by decide) ![0, 0, 0, 0, -1, 1]
    ![0, -1, -1] (by simp [Fin.forall_fin_succ])
    (by ext i; fin_cases i <;> simp [wheel, Fin.sum_univ_succ]) (by norm_num)
    (by simp [wheel, dotProduct, Fin.sum_univ_succ])
    (by simp [wheel, dotProduct, Fin.sum_univ_succ])
    (by simp [wheel, dotProduct, Fin.sum_univ_succ])
  have t4 := wheel_turn app (W' := {3, 5}) (W'' := {0, 3, 5}) t3.2.2
    (j := 1) (b := 0) (by decide) (by decide) (by decide) ![0, -2, 0, 1, 0, 3]
    ![-1, -1, -1] (by simp [Fin.forall_fin_succ])
    (by ext i; fin_cases i <;> simp [wheel, Fin.sum_univ_succ] <;> norm_num) (by norm_num)
    (by simp [wheel, dotProduct, Fin.sum_univ_succ])
    (by simp [wheel, dotProduct, Fin.sum_univ_succ])
    (by simp [wheel, dotProduct, Fin.sum_univ_succ])
  have t5 := wheel_turn app (W' := {0, 3}) (W'' := {0, 2, 3}) t4.2.2
    (j := 5) (b := 2) (by decide) (by decide) (by decide) ![2, 0, 0, -3, 0, -1]
    ![-1, 0, -1] (by simp [Fin.forall_fin_succ])
    (by ext i; fin_cases i <;> simp [wheel, Fin.sum_univ_succ] <;> norm_num) (by norm_num)
    (by simp [wheel, dotProduct, Fin.sum_univ_succ])
    (by simp [wheel, dotProduct, Fin.sum_univ_succ])
    (by simp [wheel, dotProduct, Fin.sum_univ_succ])
  intro k
  have hk : k % 12 < 12 := Nat.mod_lt _ (by norm_num)
  have hk1 : (k + 1) % 12 = (k % 12 + 1) % 12 := by omega
  simp only [wheelRun, hk1]
  generalize k % 12 = r at hk
  interval_cases r
  · exact ⟨g0, t0.1.1, rfl⟩
  · exact ⟨t0.1.2, t0.2.1, rfl⟩
  · exact ⟨t0.2.2, t1.1.1, rfl⟩
  · exact ⟨t1.1.2, t1.2.1, rfl⟩
  · exact ⟨t1.2.2, t2.1.1, rfl⟩
  · exact ⟨t2.1.2, t2.2.1, rfl⟩
  · exact ⟨t2.2.2, t3.1.1, rfl⟩
  · exact ⟨t3.1.2, t3.2.1, rfl⟩
  · exact ⟨t3.2.2, t4.1.1, rfl⟩
  · exact ⟨t4.1.2, t4.2.1, rfl⟩
  · exact ⟨t4.2.2, t5.1.1, rfl⟩
  · exact ⟨t5.1.2, t5.2.1, rfl⟩

/-- The origin, where `wheel_cycles` stays, is not the solution of `wheel`. -/
theorem wheel_not_min :
    ∃ y, wheel.Feas y ∧ qModel wheel.H wheel.g y < qModel wheel.H wheel.g 0 := by
  refine ⟨![-1 / 2, 0, 0], fun i => ⟨?_, by simp [wheel_up]⟩, ?_⟩
  · rw [wheel_lo, ← EReal.coe_zero, EReal.coe_le_coe_iff]
    fin_cases i <;> simp [act, wheel, dotProduct, Fin.sum_univ_succ] <;> norm_num
  · simp [qModel, wheel, dotProduct, Fin.sum_univ_succ]
    norm_num

end QpData

/-! ### Dependent active rows, and explicit runs -/

/-- **A nonsingular basis makes the nonbasic rows independent, not the active ones.** One variable
`x ≥ 0`, one row `x ≥ 0`, slack form `x - s = 0`, slack basic at its side `0`, `x` nonbasic at its
side `0`: two labels are at a side, one dimension (`dup_active_dependent`). -/
noncomputable def dup : QpData (Fin 1) (Fin 1 ⊕ Fin 1) where
  H := 1
  symm := by simp [Matrix.IsSymm]
  g := 0
  a := lab (1 : Matrix (Fin 1) (Fin 1) ℝ)
  lo := 0
  up := ⊤
  T0 := ∅
  τ := 0

/-- The basis of `dup` is nonsingular, the state is one of the method, and the rows at a side are
dependent. Class: RULE-LEVEL (a state in exact arithmetic, no run; a degenerate vertex). -/
theorem dup_active_dependent :
    IsUnit (basisMat (1 : Matrix (Fin 1) (Fin 1) ℝ) Sum.inr).det ∧
      dup.Good ⟨{Sum.inl 0}, ∅, 0, false, none⟩ ∧ ¬ dup.Licq 0 ∅ := by
  refine ⟨?_, ⟨by simp, by simp, fun i => ?_, fun i _ => ?_, by simp, ?_, by simp⟩, fun h => ?_⟩
  · simp [basisMat, slackForm, fromCols, Matrix.neg_apply]
  · simp [QpData.act, dup]
  · simp [QpData.act, dup, QpData.AtSide]
  · simp [dup, lab]
  · have hi := h.injOn (x₁ := Sum.inl 0) (x₂ := Sum.inr 0)
      (by simp [QpData.AtSide, QpData.act, dup])
      (by simp [QpData.AtSide, QpData.act, dup]) (by ext i; fin_cases i; simp [dup, lab])
    cases hi

/-- The same with rows that are not parallel: three rows of `fan` at the origin of the plane. Class:
RULE-LEVEL (a point in exact arithmetic, no run; a degenerate vertex). -/
theorem fan_active_dependent : ¬ QpData.fan.Licq 0 ∅ := fun h => by
  have h1 := QpData.card_le_of_indep (D := QpData.fan) (J := Finset.univ)
    (h.mono fun i _ => by simp [QpData.AtSide, QpData.act, QpData.fan])
  simp at h1

/-- One variable with two finite sides `0 ≤ x ≤ 2`, `H = -1` (negative), `g = 0`, frozen at
`1` at the start. -/
noncomputable def frozen : QpData (Fin 1) (Fin 1) where
  H := -1
  symm := by simp [Matrix.IsSymm]
  g := 0
  a := fun _ _ => 1
  lo := 0
  up := fun _ => ((2 : ℝ) : EReal)
  T0 := {0}
  τ := 1

/-- A run with a temporary, two finite sides and negative curvature: THAW to the upper side of the
same label, ADD, terminal. The THAW creates a carried direction and the ADD drops it; no step is
made along it. -/
theorem frozen_run (app : MState (Fin 1) (Fin 1 → ℝ) → Fin 1 → Prop) (h : ∀ σ i, ¬ app σ i) :
    let s0 : MState (Fin 1) (Fin 1 → ℝ) := ⟨∅, {0}, 1, false, none⟩
    let s1 : MState (Fin 1) (Fin 1 → ℝ) := ⟨∅, ∅, 1 + (1 : ℝ) • 1, true, some 0⟩
    let s2 : MState (Fin 1) (Fin 1 → ℝ) := ⟨{0}, ∅, 1 + (1 : ℝ) • 1, false, none⟩
    frozen.Good s0 ∧ (frozen.model app).StepZ s0 s1 ∧ frozen.Good s1 ∧
      (frozen.model app).StepZ s1 s2 ∧ frozen.Good s2 ∧ (frozen.model app).Terminal s2 ∧
      (∀ x T, frozen.Licq x T) ∧ ∀ y, frozen.Feas y → -2 ≤ qModel frozen.H frozen.g y := by
  intro s0 s1 s2
  have hle : ∀ y, frozen.Feas y ↔ 0 ≤ y 0 ∧ y 0 ≤ 2 := fun y => by
    have e : ∀ i, frozen.act y i = y 0 := fun i => by simp [QpData.act, frozen, dotProduct]
    constructor
    · intro h
      obtain ⟨h1, h2⟩ := h 0
      rw [e] at h1 h2
      have h1 : ((0 : ℝ) : EReal) ≤ (y 0 : EReal) := h1
      have h2 : (y 0 : EReal) ≤ ((2 : ℝ) : EReal) := h2
      exact ⟨EReal.coe_le_coe_iff.mp h1, EReal.coe_le_coe_iff.mp h2⟩
    · rintro ⟨h1, h2⟩ i
      rw [e]
      refine ⟨?_, ?_⟩
      · show ((0 : ℝ) : EReal) ≤ _; exact EReal.coe_le_coe_iff.mpr h1
      · show _ ≤ ((2 : ℝ) : EReal); exact EReal.coe_le_coe_iff.mpr h2
  have hind : ∀ s : Set (Fin 1), LinearIndepOn ℝ frozen.a s := fun s => by
    suffices h : LinearIndepOn ℝ frozen.a Set.univ from h.mono (Set.subset_univ s)
    rw [linearIndepOn_univ_iff, Fintype.linearIndependent_iff]
    intro c hc i
    have := congrFun hc 0
    simp [frozen] at this
    fin_cases i; exact this
  have g0 : frozen.Good s0 := ⟨by simp [s0], by simp [s0, frozen], (hle _).mpr (by simp [s0]),
    by simp [s0], by simp [s0, QpData.act, frozen, dotProduct], hind _, by simp [s0]⟩
  have m0 : frozen.Mult s0.x (s0.W ∪ s0.T) (fun _ => -1) := by
    refine ⟨fun i hi => absurd (by fin_cases i; simp [s0]) hi, ?_⟩
    ext i; fin_cases i; simp [s0, qGrad, frozen, Matrix.neg_mulVec]
  have t1 := QpData.thaw_stepZ (app := app) g0 rfl rfl m0.stat (fun i _ => h _ _) (j := 0)
    (by simp [s0]) ⟨_, m0, by norm_num⟩ (p := 1) (by simp [s0]) (α := 1) zero_le_one
    (by simp [s0, qGrad, frozen, Matrix.neg_mulVec])
    (by simp [s0, qGrad, frozen, Matrix.neg_mulVec])
    ((hle _).mpr (by simp [s0]; norm_num)) (blk := some 0)
    (fun b hb => by
      cases hb
      refine Or.inl ⟨?_, by simp [frozen, dotProduct]⟩
      have : frozen.act (s0.x + (1 : ℝ) • 1) 0 = 2 := by
        simp [s0, QpData.act, frozen, dotProduct]; norm_num
      rw [this]; rfl) (by simp) true
  have e1 : (⟨s0.W, s0.T.erase 0, s0.x + (1 : ℝ) • 1, true, some 0⟩ :
      MState (Fin 1) (Fin 1 → ℝ)) = s1 := by simp [s0, s1]
  rw [e1] at t1
  have g1 := t1.2
  have ha := (g1.held 0 rfl).1
  have g2 : frozen.Good s2 := ⟨by simp [s2], by simp [s2], g1.feas,
    fun i _ => by fin_cases i; exact ha, by simp [s2], hind _, by simp [s2]⟩
  have m2 : frozen.Mult s2.x (s2.W ∪ s2.T) (fun _ => -2) := by
    refine ⟨fun i hi => absurd (by fin_cases i; simp [s2]) hi, ?_⟩
    ext i; fin_cases i; simp [s2, qGrad, frozen, Matrix.neg_mulVec]; norm_num
  have e2 := TermModel.Step.add (M := frozen.model app) (σ := s1) (a := 0) (car' := false) rfl
    (by simp)
  have hact : frozen.act s2.x 0 = 2 := by simp [s2, QpData.act, frozen, dotProduct]; norm_num
  refine ⟨g0, t1.1, g1, .base (by simpa [s1, s2] using e2) (Or.inl rfl), g2,
    ⟨rfl, rfl, g2.done_iff.mpr m2.stat, by simp [s2], by simp [s2], fun j hj => ?_⟩,
    fun _ _ => hind _, fun y hy => ?_⟩
  · rintro ⟨μ, hμ, hs⟩
    obtain rfl : j = 0 := Subsingleton.elim _ _
    have hm := congrFun hμ.2 0
    simp [s2, qGrad, frozen, Matrix.neg_mulVec] at hm
    rcases hs with ⟨hs, -, -⟩ | ⟨-, -, hs⟩
    · rw [hact] at hs
      have hs : ((2 : ℝ) : EReal) = ((0 : ℝ) : EReal) := hs
      rw [EReal.coe_eq_coe_iff] at hs
      norm_num at hs
    · linarith
  · obtain ⟨h1, h2⟩ := (hle y).mp hy
    simp [qModel, frozen, Matrix.neg_mulVec, dotProduct]
    nlinarith

/-- On `wheel`, which allows an infinite run with free choices, some run that obeys the least-label
rule leads from the first state of the cycle to the minimizer. -/
theorem wheel_reaches_least (app : MState (Fin 6) (Fin 3 → ℝ) → Fin 6 → Prop) :
    ∃ σ, Relation.ReflTransGen (fun s s' => (QpData.wheel.model app).StepZ s s' ∧
        QpData.wheel.Good s' ∧ (s'.x = s.x → QpData.wheel.Least app s s')) (QpData.wheelRun 0) σ ∧
      (QpData.wheel.model app).Terminal σ ∧ ∀ y, QpData.wheel.Feas y →
        qModel QpData.wheel.H QpData.wheel.g σ.x ≤ qModel QpData.wheel.H QpData.wheel.g y := by
  obtain ⟨σ, hr, ht, -, hk⟩ := QpData.qp_reaches_least (D := QpData.wheel) (app := app)
    ⟨-1, fun y _ => by
      simp [qModel, QpData.wheel, dotProduct, Fin.sum_univ_succ]
      nlinarith [sq_nonneg (y 0 + 1), sq_nonneg (y 1 + 1), sq_nonneg (y 2)]⟩ _
    (QpData.wheel_cycles app 0).1
  refine ⟨σ, hr, ht, fun y hy => hk.global_min (fun d => ?_) hy⟩
  simp [QpData.wheel, dotProduct, Fin.sum_univ_succ]
  nlinarith [sq_nonneg (d 0), sq_nonneg (d 1), sq_nonneg (d 2)]

/-- An explicit run of `corner`: DELETE of length zero, ADD, MOVE to the minimizer, terminal. -/
theorem corner_run (app : MState (Fin 2) (Fin 2 → ℝ) → Fin 2 → Prop) :
    let s0 : MState (Fin 2) (Fin 2 → ℝ) := ⟨{0}, ∅, 0, false, none⟩
    let s1 : MState (Fin 2) (Fin 2 → ℝ) := ⟨∅, ∅, 0, false, some 1⟩
    let s2 : MState (Fin 2) (Fin 2 → ℝ) := ⟨{1}, ∅, 0, false, none⟩
    let s3 : MState (Fin 2) (Fin 2 → ℝ) := ⟨{1}, ∅, ![1 / 2, 0], false, none⟩
    (QpData.corner.model app).StepZ s0 s1 ∧ (QpData.corner.model app).StepZ s1 s2 ∧
      (QpData.corner.model app).StepZ s2 s3 ∧ QpData.corner.Good s3 ∧
      (QpData.corner.model app).Terminal s3 := by
  intro s0 s1 s2 s3
  obtain ⟨g0, -, hd, hok, -, hs, hb, -⟩ := QpData.newton_departure_blocked app
  have t1 := QpData.delete_stepZ (app := app) g0 rfl rfl (g0.done_iff.mp hd) (by simp) (by simp)
    (j := 0) (by simp) hok (p := ![2 / 3, -1 / 3]) (by simp) (α := 0) le_rfl hs
    (by rw [zero_mul]; linarith) (by simpa using g0.feas) (blk := some 1)
    (fun b hb' => by cases hb'; simpa using hb) (by simp) false
  have e1 : (⟨({0} : Finset (Fin 2)).erase 0, ∅, (0 : Fin 2 → ℝ) + (0 : ℝ) • ![2 / 3, -1 / 3],
      false, some 1⟩ : MState (Fin 2) (Fin 2 → ℝ)) = s1 := by simp [s1]
  rw [e1] at t1
  have t2 := TermModel.Step.add (M := QpData.corner.model app) (σ := s1) (a := 1) (car' := false)
    rfl (by simp)
  have g2 : QpData.corner.Good s2 := ⟨by simp [s2], by simp [s2], g0.feas,
    fun i hi => by obtain rfl := Finset.mem_singleton.mp hi; exact (t1.2.held 1 rfl).1,
    by simp [s2], QpData.corner_indep _, by simp [s2]⟩
  have hns : ¬ QpData.corner.Stat s2.x (s2.W ∪ s2.T) := fun h => by
    have := h ![1, 0] (by simp [s2, QpData.corner])
    simp [s2, qGrad, QpData.corner] at this
  have m3 : QpData.corner.Mult ![1 / 2, 0] ({1} ∪ ∅) ![0, 1 / 2] := by
    refine ⟨by simp [Fin.forall_fin_two], ?_⟩
    ext i; fin_cases i <;> simp [qGrad, QpData.corner, Fin.sum_univ_two]
  have e3 : s2.x + (1 / 2 : ℝ) • ![1, 0] = ![1 / 2, 0] := by simp [s2]
  have t3 := QpData.move_stepZ (app := app) g2 rfl hns (p := ![1, 0])
    (by simp [s2, QpData.corner]) (α := 1 / 2) (by norm_num)
    (Or.inl (by simp [s2, qGrad, QpData.corner]))
    (by simp [s2, qGrad, QpData.corner, dotProduct, Fin.sum_univ_two])
    (by
      rw [e3]
      refine fun i => ⟨?_, le_top⟩
      show ((0 : ℝ) : EReal) ≤ _
      rw [EReal.coe_le_coe_iff]
      fin_cases i <;> simp [QpData.act, QpData.corner]) (blk := none) (by simp)
    (fun _ => by rw [e3]; exact m3.stat)
  rw [e3] at t3
  refine ⟨t1.1, .base (by simpa [s1, s2] using t2) (Or.inl rfl), t3.1, t3.2,
    rfl, rfl, t3.2.done_iff.mpr m3.stat, by simp [s3], by simp [s3], fun j hj => ?_⟩
  obtain rfl := Finset.mem_singleton.mp hj
  rintro ⟨μ, hμ, ⟨-, -, hs⟩ | ⟨h, -⟩⟩
  · have h1 := congrFun hμ.2 1
    simp [s3, qGrad, QpData.corner, Fin.sum_univ_two] at h1
    linarith
  · exact EReal.coe_ne_top _ h

end QpLink

end QpKernelProofs
