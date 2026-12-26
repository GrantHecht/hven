import QpKernelProofs.PhaseOneArith

/-!
# One phase-1 iteration: the ratio test, the breakpoint search, and the per-call box

Phase 1 is the simplex method on the sum of infeasibilities. In one iteration a single priced
variable `q` moves at rate `±1` and the basic variables follow along the computed direction.
This file models that one iteration and proves which stops are possible.

* `Phase1RT.neg_sum_has_neg_term`, `Phase1RT.search_ends_passing` — with a negative computed passing
  slope the step ends, at a finite length, at a breakpoint or a side that passed the element test, or
  at a side or breakpoint of `q` itself: never at an uncertified stop, never unbounded.
* `Phase1RT.Inst.away_has_no_flip`, `away_ends_in_exchange` — an out-of-box superbasic that moves away
  from its box has no flip side, and its step ends in a basis exchange.
* `Phase1RT.Inst.exact_search_crosses` — in exact arithmetic the slope does reach a non-negative value.
* `Phase1RT.quotient_order_real`, `quotient_order_fp`, `Inst.pass2_nonempty`, `pivot_passes` — the side
  that binds pass 1 is a pass-2 candidate, and every exchange pivot has magnitude at least `τ`; it is
  below the direction-relative threshold exactly in the band `[τ, τ·‖p‖∞)`.
* `Phase1Box.held_sides`, `Phase1Box.stays_in_box` — the box a phase-1 move is clamped to.
* `Phase1RT.clamp_overshoot`, `reread_change`, `clamp_reread` — the size of a shift re-read.

Not modelled: pricing, the ineligible set, the factorization and its update, and the overflow of an
intermediate result. `FPModel` has an unbounded exponent, so the range limit appears only where the
rule itself tests it: the explicit bound `big` on a quotient.
-/

namespace QpKernelProofs

open Classical

/-- A side of a variable's box, or of a row's range. -/
inductive Side
  | lo
  | up

namespace Phase1RT

/-! ### Rounding -/

/-- The two facts about rounding the ratio test rests on. Exact arithmetic (`Rounding.exact`) and
round-to-nearest (`Rounding.ofFP`) are both instances, so the model below covers both. -/
structure Rounding where
  rd : ℝ → ℝ
  mono : Monotone rd
  zero : rd 0 = 0

/-- Exact arithmetic. -/
def Rounding.exact : Rounding := ⟨id, monotone_id, rfl⟩

/-- Round-to-nearest of the floating-point model. -/
def Rounding.ofFP (M : FPModel) : Rounding := ⟨M.fl, M.fl_mono, M.fl_zero⟩

theorem Rounding.nonneg (R : Rounding) {a : ℝ} (h : 0 ≤ a) : 0 ≤ R.rd a := by
  have := R.mono h; rwa [R.zero] at this

/-- The left-to-right computed sum of a list, started at zero. -/
def Rounding.sum (R : Rounding) (L : List ℝ) : ℝ := L.foldl (fun s x => R.rd (s + x)) 0

theorem Rounding.sum_nonneg (R : Rounding) {L : List ℝ} (h : ∀ x ∈ L, 0 ≤ x) : 0 ≤ R.sum L := by
  have key : ∀ (L : List ℝ) (s : ℝ), (∀ x ∈ L, 0 ≤ x) → 0 ≤ s →
      0 ≤ L.foldl (fun s x => R.rd (s + x)) s := by
    intro L
    induction L with
    | nil => intro s _ hs; simpa using hs
    | cons x L ih =>
      intro s hL hs
      exact ih _ (fun y hy => hL y (List.mem_cons_of_mem _ hy))
        (R.nonneg (add_nonneg hs (hL x List.mem_cons_self)))
  exact key L 0 h le_rfl

/-- **A negative computed sum has a negative term**, whatever the order of the terms. -/
theorem Rounding.neg_term (R : Rounding) {L : List ℝ} (h : R.sum L < 0) : ∃ x ∈ L, x < 0 := by
  by_contra hne
  push Not at hne
  exact absurd (R.sum_nonneg hne) (not_le.mpr h)

/-- The same for round-to-nearest: a negative rounded sum has a negative term. -/
theorem neg_sum_has_neg_term (M : FPModel) {L : List ℝ}
    (h : L.foldl (fun s x => M.fl (s + x)) 0 < 0) : ∃ x ∈ L, x < 0 := by
  by_contra hne
  push Not at hne
  exact absurd (M.fl_sum_nonneg L hne le_rfl) (not_le.mpr h)

/-! ### The data of one iteration -/

/-- The data one phase-1 ratio test reads. Labels `0, …, N−1` name structurals and row slacks alike;
a slack's value is its row's activity and its sides are the row's sides.

* `B` — the basic labels; `q` — the entering label; `qS` — `q` is superbasic (otherwise nonbasic).
* `slack` — the label is a slack.
* `p` — the computed direction, read only at the basic labels and at `q`; every other label is at
  rest. The rate of a basic label is the same number its exchange would pivot on.
* `res j s` — the computed residual of `j` against its side `s`, positive when violated; `none` for
  an infinite side.
* `δ` — the working feasibility tolerance; `inc` — the increment that defines a row side's minimum
  step.
* `τ` — the absolute pivot tolerance; `big` — the largest finite quotient; `t1` — the pricing
  tolerance. -/
structure Inst (N : ℕ) where
  R : Rounding
  τ : ℝ
  big : ℝ
  t1 : ℝ
  B : Finset (Fin N)
  q : Fin N
  qS : Prop
  slack : Fin N → Prop
  p : Fin N → ℝ
  res : Fin N → Side → Option ℝ
  δ : Fin N → ℝ
  inc : Fin N → ℝ

/-- What ended the ratio test over the hard sides. `capped` is a pass-1 bound with no pass-2
candidate; it is present so that its absence is a theorem. -/
inductive RTResult (N : ℕ)
  | noBlocker
  | capped (α : ℝ)
  | block (c : Fin N × Side) (α : ℝ)

/-- What ended the step. `capped` and `unbounded` are present so that their absence is a theorem. -/
inductive Stop (N : ℕ)
  | hard (c : Fin N × Side) (α : ℝ)
  | breakpoint (c : Fin N × Side) (α : ℝ)
  | capped (α : ℝ)
  | unbounded

/-- The breakpoint search: starting from slope `σ`, add the rate `w c` of each breakpoint in turn and
stop at the first one after which the computed slope is non-negative, or else at the last one. -/
noncomputable def search {κ : Type*} (R : Rounding) (w : κ → ℝ) : ℝ → List κ → Option κ
  | _, [] => none
  | _, [c] => some c
  | σ, c :: c' :: L =>
    if 0 ≤ R.rd (σ + w c) then some c else search R w (R.rd (σ + w c)) (c' :: L)

namespace Inst

variable {N : ℕ} (I : Inst N)

/-- The rate at which the residual of side `c.2` of `c.1` grows. For a satisfied side a positive rate
moves toward the side; for a violated one it moves further away. -/
def rate (c : Fin N × Side) : ℝ :=
  match c.2 with
  | .up => I.p c.1
  | .lo => -I.p c.1

/-- The residual of a finite side (zero for an infinite one, where it is never read). -/
def val (c : Fin N × Side) : ℝ := (I.res c.1 c.2).getD 0

/-- `c.1` violates its finite side `c.2` beyond tolerance and carries a phase-1 cost for it. Only a
basic label or a superbasic `q` can: a nonbasic label carries no cost. This side is relaxed. -/
def InViol (c : Fin N × Side) : Prop :=
  (c.1 ∈ I.B ∨ (c.1 = I.q ∧ I.qS)) ∧ (I.res c.1 c.2).isSome ∧ I.δ c.1 < I.val c

/-- The element test, absolute; `q`, whose rate is exactly `±1`, is exempt. -/
def Elt (j : Fin N) : Prop := j = I.q ∨ I.τ ≤ |I.p j|

/-- A hard side that takes part in the ratio test: a finite side of a moving label, not relaxed,
approached, and passing the element test. For `c.1 = q` this is `q`'s flip side. -/
def Hard (c : Fin N × Side) : Prop :=
  (c.1 ∈ I.B ∨ c.1 = I.q) ∧ (I.res c.1 c.2).isSome ∧ ¬ I.InViol c ∧ 0 < I.rate c ∧ I.Elt c.1

/-- The pass-1 tolerance: the working tolerance, or the residual if that is larger. -/
noncomputable def tol (c : Fin N × Side) : ℝ := max (I.δ c.1) (I.val c)

/-- The computed pass-1 quotient. -/
noncomputable def ratio1 (c : Fin N × Side) : ℝ :=
  I.R.rd (I.R.rd (I.tol c - I.val c) / I.rate c)

/-- The computed exact step of a side. -/
noncomputable def ratio2 (c : Fin N × Side) : ℝ := I.R.rd (-I.val c / I.rate c)

/-- The computed breakpoint of a violated side. -/
noncomputable def bpAt (c : Fin N × Side) : ℝ := I.R.rd (I.val c / |I.p c.1|)

/-- A passing member that moves toward its violated side, with a breakpoint in range. -/
def Toward (c : Fin N × Side) : Prop :=
  I.InViol c ∧ I.rate c < 0 ∧ I.Elt c.1 ∧ I.bpAt c ≤ I.big

/-- A passing member that moves away from its violated side. -/
def Away (c : Fin N × Side) : Prop := I.InViol c ∧ 0 < I.rate c ∧ I.Elt c.1

/-- Every (label, side) pair, in increasing label order. -/
def sides (N : ℕ) : List (Fin N × Side) :=
  (List.finRange N).flatMap fun j => [(j, Side.lo), (j, Side.up)]

/-- A member's slope term. -/
noncomputable def term (c : Fin N × Side) : ℝ := if I.rate c < 0 then -|I.p c.1| else |I.p c.1|

/-- The computed passing slope, summed over the passing members in increasing label order. -/
noncomputable def slope : ℝ :=
  I.R.sum (((sides N).filter fun c => I.Toward c ∨ I.Away c).map I.term)

/-- The breakpoints in increasing order, ties by the smallest label. -/
noncomputable def breakpoints : List (Fin N × Side) :=
  ((sides N).filter fun c => I.Toward c).insertionSort
    fun a b => I.bpAt a < I.bpAt b ∨ (I.bpAt a = I.bpAt b ∧ a.1 ≤ b.1)

/-- The breakpoint the search stops at. -/
noncomputable def bpStop : Option (Fin N × Side) :=
  search I.R (fun c => |I.p c.1|) I.slope I.breakpoints

/-- Pass 1: the side with the smallest pass-1 quotient, among those whose quotient is in range. -/
noncomputable def pass1 : Option (Fin N × Side) :=
  ((sides N).filter fun c => I.Hard c ∧ I.ratio1 c ≤ I.big).argmin I.ratio1

/-- Pass 2's candidates at the pass-1 bound `a`: hard sides whose exact step is at most `a`. -/
noncomputable def cands (a : ℝ) : List (Fin N × Side) :=
  (sides N).filter fun c => I.Hard c ∧ I.ratio2 c ≤ a

/-- The step to the chosen blocker: the exact step for a bound; for a row side, at least the minimum
step and at most the pass-1 bound `a`. -/
noncomputable def blockStep (a : ℝ) (c : Fin N × Side) : ℝ :=
  if I.slack c.1 then min a (max (I.ratio2 c) (I.R.rd (I.inc c.1 / I.rate c))) else I.ratio2 c

/-- The two-pass ratio test. Pass 2 takes the largest rate, ties by the smallest label (`argmax`
returns the first maximizer of a list in increasing label order). -/
noncomputable def ratioTest : RTResult N :=
  match I.pass1 with
  | none => .noBlocker
  | some c₁ =>
    match (I.cands (I.ratio1 c₁)).argmax I.rate with
    | none => .capped (I.ratio1 c₁)
    | some r => .block r (I.blockStep (I.ratio1 c₁) r)

/-- The step: the smaller of the ratio test's and the search's; a tie goes to the ratio test. -/
noncomputable def stop : Stop N :=
  match I.ratioTest, I.bpStop with
  | .noBlocker, none => .unbounded
  | .noBlocker, some b => .breakpoint b (I.bpAt b)
  | .capped a, none => .capped a
  | .capped a, some b => if a ≤ I.bpAt b then .capped a else .breakpoint b (I.bpAt b)
  | .block c a, none => .hard c a
  | .block c a, some b => if a ≤ I.bpAt b then .hard c a else .breakpoint b (I.bpAt b)

/-- The rule's slope condition on the entering variable. The rule also requires the computed step to
be accepted by the update of `x`; that is not modelled. -/
def Eligible : Prop := I.slope < -I.t1

/-- What the surrounding iteration establishes about the data. -/
structure WF : Prop where
  τ_pos : 0 < I.τ
  big_nonneg : 0 ≤ I.big
  t1_nonneg : 0 ≤ I.t1
  q_not_basic : I.q ∉ I.B
  /-- The entering rate is exactly `±1`. -/
  p_q : |I.p I.q| = 1
  δ_nonneg : ∀ j, 0 ≤ I.δ j
  /-- Bounds of structurals have tolerance zero. -/
  δ_structural : ∀ j, ¬ I.slack j → I.δ j = 0
  inc_nonneg : ∀ j, 0 ≤ I.inc j
  /-- A nonbasic structural lies in its box. -/
  nonbasic_in_box : ¬ I.qS → ¬ I.slack I.q → ∀ s, I.val (I.q, s) ≤ 0
  /-- No label violates both its sides. -/
  one_side : ∀ j, ¬ (I.InViol (j, .lo) ∧ I.InViol (j, .up))
  /-- Residuals are stored numbers, so negating one is exact. -/
  res_exact : ∀ c, I.R.rd (-I.val c) = -I.val c

end Inst

/-- The label that leaves the basis at a stop, if the stop makes an exchange: the stop's label unless
that is `q` itself. -/
def Stop.leaving {N : ℕ} (q : Fin N) : Stop N → Option (Fin N)
  | .hard c _ => if c.1 = q then none else some c.1
  | .breakpoint c _ => if c.1 = q then none else some c.1
  | .capped _ => none
  | .unbounded => none

/-! ### The breakpoint search -/

section Search

variable {κ : Type*} (R : Rounding) (w : κ → ℝ)

theorem search_mem : ∀ (L : List κ) (σ : ℝ) {c : κ}, search R w σ L = some c → c ∈ L
  | [], _, _, h => by simp [search] at h
  | [a], _, _, h => by simp [search] at h; simp [h]
  | a :: b :: L, σ, c, h => by
    rw [search] at h
    split at h
    · simp at h; simp [h]
    · exact List.mem_cons_of_mem _ (search_mem (b :: L) _ h)

theorem search_isSome : ∀ (L : List κ) (σ : ℝ), L ≠ [] → ∃ c, search R w σ L = some c
  | [], _, h => absurd rfl h
  | [a], _, _ => ⟨a, by simp [search]⟩
  | a :: b :: L, σ, _ => by
    rw [search]
    split
    · exact ⟨a, rfl⟩
    · exact search_isSome (b :: L) _ (by simp)

/-- In exact arithmetic, if the slope past the last breakpoint is non-negative, the search stops at a
point where the slope turns non-negative, and it is negative before every earlier stop. -/
theorem search_exact_crosses : ∀ (L : List κ) (σ : ℝ) {c : κ}, 0 ≤ σ + (L.map w).sum →
    search .exact w σ L = some c →
    ∃ L₁ L₂, L = L₁ ++ c :: L₂ ∧ 0 ≤ σ + (L₁.map w).sum + w c ∧
      ∀ K₁ a K₂, L₁ = K₁ ++ a :: K₂ → σ + (K₁.map w).sum + w a < 0
  | [], _, _, _, h => by simp [search] at h
  | [a], σ, c, hs, h => by
    simp [search] at h
    subst h
    exact ⟨[], [], rfl, by simpa using hs, by simp⟩
  | a :: b :: L, σ, c, hs, h => by
    rw [search] at h
    split at h
    · rename_i h0
      simp at h
      subst h
      exact ⟨[], b :: L, rfl, by simpa [Rounding.exact] using h0, by simp⟩
    · rename_i h0
      have h0' : σ + w a < 0 := by simpa [Rounding.exact] using h0
      have hs' : 0 ≤ σ + w a + ((b :: L).map w).sum := by
        simp only [List.map_cons, List.sum_cons] at hs ⊢; linarith
      obtain ⟨L₁, L₂, hL, h1, h2⟩ := search_exact_crosses (b :: L) (σ + w a) hs' h
      refine ⟨a :: L₁, L₂, by simp [hL], ?_, ?_⟩
      · simp only [List.map_cons, List.sum_cons]; linarith
      · intro K₁ e K₂ hK
        cases K₁ with
        | nil =>
          simp only [List.nil_append, List.cons.injEq] at hK
          obtain ⟨rfl, _⟩ := hK
          simpa using h0'
        | cons k K₁ =>
          simp only [List.cons_append, List.cons.injEq] at hK
          obtain ⟨rfl, hK⟩ := hK
          have := h2 K₁ e K₂ hK
          simp only [List.map_cons, List.sum_cons]; linarith

end Search

/-! ### The order of the two quotients -/

/-- The exact step of a side is at most its pass-1 step (reals). -/
theorem quotient_order_real {tol res rate : ℝ} (ht : 0 ≤ tol) (hr : 0 < rate) :
    -res / rate ≤ (tol - res) / rate :=
  div_le_div_of_nonneg_right (by linarith) hr.le

theorem Rounding.quotient_order (R : Rounding) {tol res rate : ℝ} (ht : 0 ≤ tol) (hr : 0 < rate)
    (hres : R.rd (-res) = -res) :
    R.rd (-res / rate) ≤ R.rd (R.rd (tol - res) / rate) := by
  refine R.mono (div_le_div_of_nonneg_right ?_ hr.le)
  calc -res = R.rd (-res) := hres.symm
    _ ≤ R.rd (tol - res) := R.mono (by linarith)

/-- The computed quotients keep that order under round-to-nearest, for a stored residual. -/
theorem quotient_order_fp (M : FPModel) {tol res rate : ℝ} (ht : 0 ≤ tol) (hr : 0 < rate)
    (hres : M.rep res) :
    M.fl (-res / rate) ≤ M.fl (M.fl (tol - res) / rate) :=
  (Rounding.ofFP M).quotient_order ht hr (M.fl_exact _ (M.rep_neg _ hres))

namespace Inst

variable {N : ℕ} {I : Inst N}

theorem mem_sides (c : Fin N × Side) : c ∈ sides N := by
  obtain ⟨j, s⟩ := c
  simp only [sides, List.mem_flatMap, List.mem_finRange, true_and]
  exact ⟨j, by cases s <;> simp⟩

theorem WF.tol_nonneg (h : I.WF) (c : Fin N × Side) : 0 ≤ I.tol c :=
  (h.δ_nonneg c.1).trans (le_max_left _ _)

theorem ratio1_nonneg {c : Fin N × Side} (hc : I.Hard c) : 0 ≤ I.ratio1 c := by
  obtain ⟨-, -, -, hr, -⟩ := hc
  exact I.R.nonneg (div_nonneg (I.R.nonneg (sub_nonneg.mpr (le_max_right _ _))) hr.le)

theorem WF.ratio2_le_ratio1 (h : I.WF) {c : Fin N × Side} (hc : I.Hard c) :
    I.ratio2 c ≤ I.ratio1 c :=
  I.R.quotient_order (h.tol_nonneg c) hc.2.2.2.1 (h.res_exact c)

theorem pass1_spec {c : Fin N × Side} (hc : I.pass1 = some c) : I.Hard c ∧ I.ratio1 c ≤ I.big := by
  have := List.argmin_mem hc
  simpa [mem_sides] using this

/-- **The side that binds pass 1 is a pass-2 candidate**, so pass 2 is never empty. -/
theorem pass2_nonempty (h : I.WF) {c : Fin N × Side} (hc : I.pass1 = some c) :
    c ∈ I.cands (I.ratio1 c) := by
  have := pass1_spec hc
  simp [cands, mem_sides, this.1, h.ratio2_le_ratio1 this.1]

/-- A hard side of a structural is satisfied, so its exact step is non-negative. -/
theorem WF.ratio2_nonneg (h : I.WF) {c : Fin N × Side} (hc : I.Hard c) (hs : ¬ I.slack c.1) :
    0 ≤ I.ratio2 c := by
  obtain ⟨hm, hf, hv, hr, -⟩ := hc
  refine I.R.nonneg (div_nonneg ?_ hr.le)
  have hle : I.val c ≤ 0 := by
    by_cases hc' : c.1 ∈ I.B ∨ (c.1 = I.q ∧ I.qS)
    · by_contra hlt
      exact hv ⟨hc', hf, by rw [h.δ_structural _ hs]; exact not_le.mp hlt⟩
    · push Not at hc'
      have hq : c.1 = I.q := hm.resolve_left hc'.1
      have := h.nonbasic_in_box (hc'.2 hq) (hq ▸ hs) c.2
      rwa [← hq] at this
  linarith

theorem ratioTest_spec (h : I.WF) :
    (I.ratioTest = .noBlocker ∧ I.pass1 = none) ∨
      ∃ c a, I.ratioTest = .block c a ∧ I.Hard c ∧ 0 ≤ a := by
  unfold ratioTest
  cases hp : I.pass1 with
  | none => exact Or.inl ⟨rfl, rfl⟩
  | some c₁ =>
    right
    have hne := pass2_nonempty h hp
    cases hm : (I.cands (I.ratio1 c₁)).argmax I.rate with
    | none => rw [List.argmax_eq_none] at hm; simp [hm] at hne
    | some r =>
      have hr := List.argmax_mem hm
      have hr' : I.Hard r ∧ I.ratio2 r ≤ I.ratio1 c₁ := by simpa [cands, mem_sides] using hr
      refine ⟨r, I.blockStep (I.ratio1 c₁) r, by simp [hm], hr'.1, ?_⟩
      unfold blockStep
      split
      · refine le_min (ratio1_nonneg (pass1_spec hp).1) (le_max_of_le_right ?_)
        exact I.R.nonneg (div_nonneg (h.inc_nonneg _) hr'.1.2.2.2.1.le)
      · rename_i hs; exact h.ratio2_nonneg hr'.1 hs

theorem mem_breakpoints {c : Fin N × Side} : c ∈ I.breakpoints ↔ I.Toward c := by
  simp [breakpoints, List.mem_insertionSort, mem_sides]

theorem bpStop_toward {c : Fin N × Side} (hc : I.bpStop = some c) : I.Toward c :=
  mem_breakpoints.mp (search_mem _ _ _ _ hc)

theorem abs_rate (c : Fin N × Side) : |I.rate c| = |I.p c.1| := by
  obtain ⟨j, s⟩ := c; cases s <;> simp [rate]

/-- An eligible entering variable has a breakpoint. -/
theorem bpStop_isSome (h : I.WF) (he : I.Eligible) : ∃ c, I.bpStop = some c := by
  apply search_isSome
  have hneg : I.slope < 0 := lt_of_lt_of_le he (by linarith [h.t1_nonneg])
  obtain ⟨x, hx, hx0⟩ := I.R.neg_term hneg
  obtain ⟨c, hc, rfl⟩ := List.mem_map.mp hx
  have hc' : I.Toward c ∨ I.Away c := by simpa [mem_sides] using hc
  have ht : I.Toward c := by
    refine hc'.resolve_right fun ha => ?_
    simp only [term, not_lt.mpr ha.2.1.le, ite_false] at hx0
    exact absurd (abs_nonneg _) (not_le.mpr hx0)
  exact List.ne_nil_of_mem (mem_breakpoints.mpr ht)

theorem bpAt_nonneg (h : I.WF) {c : Fin N × Side} (hc : I.Toward c) : 0 ≤ I.bpAt c :=
  I.R.nonneg (div_nonneg ((h.δ_nonneg _).trans hc.1.2.2.le) (abs_nonneg _))

/-- **The search ends at a passing stop.** For an eligible entering variable the step has a finite
length `α` in `[0, big]` and ends at exactly one of: a breakpoint of a member that moves toward its
violated side, or a hard side; and the label it stops at is either a basic one whose rate passed the
absolute element test, or `q` itself (its own breakpoint if it is superbasic, or its flip side). The
capped and the unbounded outcomes of the model do not occur. That the caller then accepts the rounded
step is not claimed. -/
theorem _root_.QpKernelProofs.Phase1RT.search_ends_passing (h : I.WF) (he : I.Eligible) :
    ∃ c α, 0 ≤ α ∧ α ≤ I.big ∧
      ((I.stop = .breakpoint c α ∧ I.Toward c ∧
          ((c.1 ∈ I.B ∧ I.τ ≤ |I.p c.1|) ∨ (c.1 = I.q ∧ I.qS))) ∨
        (I.stop = .hard c α ∧ I.Hard c ∧ ((c.1 ∈ I.B ∧ I.τ ≤ |I.p c.1|) ∨ c.1 = I.q))) := by
  obtain ⟨b, hb⟩ := bpStop_isSome h he
  have hbT := bpStop_toward hb
  have hb0 := bpAt_nonneg h hbT
  have hbcase : (b.1 ∈ I.B ∧ I.τ ≤ |I.p b.1|) ∨ (b.1 = I.q ∧ I.qS) := by
    rcases hbT.1.1 with hB | hq
    · refine Or.inl ⟨hB, hbT.2.2.1.resolve_left fun hq => h.q_not_basic (hq ▸ hB)⟩
    · exact Or.inr hq
  rcases ratioTest_spec h with ⟨hr, -⟩ | ⟨c, a, hr, hH, ha⟩
  · exact ⟨b, I.bpAt b, hb0, hbT.2.2.2, Or.inl ⟨by simp [stop, hr, hb], hbT, hbcase⟩⟩
  · by_cases hle : a ≤ I.bpAt b
    · refine ⟨c, a, ha, hle.trans hbT.2.2.2, Or.inr ⟨by simp [stop, hr, hb, hle], hH, ?_⟩⟩
      by_cases hq : c.1 = I.q
      · exact Or.inr hq
      · exact Or.inl ⟨hH.1.resolve_right hq, hH.2.2.2.2.resolve_left hq⟩
    · exact ⟨b, I.bpAt b, hb0, hbT.2.2.2, Or.inl ⟨by simp [stop, hr, hb, hle], hbT, hbcase⟩⟩

theorem rate_other (j : Fin N) {s s' : Side} (hs : s' ≠ s) : I.rate (j, s') = -I.rate (j, s) := by
  cases s <;> cases s' <;> simp_all [rate]

/-- **Moving away from the box.** A superbasic `q` beyond its side `s` that moves further away has no
flip side: its relaxed side lies behind it and its other side lies behind that. -/
theorem away_has_no_flip {s : Side} (hv : I.InViol (I.q, s)) (hr : 0 < I.rate (I.q, s))
    (s' : Side) : ¬ I.Hard (I.q, s') := by
  rintro ⟨-, -, hnv, hr', -⟩
  by_cases hs : s' = s
  · subst hs; exact hnv hv
  · rw [rate_other _ hs] at hr'; linarith

/-- Such a step ends in an exchange: some basic label whose rate passed the element test leaves. -/
theorem away_ends_in_exchange (h : I.WF) (he : I.Eligible) {s : Side}
    (hv : I.InViol (I.q, s)) (hr : 0 < I.rate (I.q, s)) :
    ∃ j ∈ I.B, I.stop.leaving I.q = some j ∧ I.τ ≤ |I.p j| := by
  have hne : ∀ j ∈ I.B, j ≠ I.q := fun j hj hq => h.q_not_basic (hq ▸ hj)
  obtain ⟨⟨j, s'⟩, α, -, -, ⟨hst, hT, hc⟩ | ⟨hst, hH, hc⟩⟩ := search_ends_passing h he
  · rcases hc with ⟨hB, hτ⟩ | ⟨rfl, -⟩
    · exact ⟨j, hB, by simp [hst, Stop.leaving, hne j hB], hτ⟩
    · exfalso
      by_cases hs : s' = s
      · subst hs; exact absurd hT.2.1 (not_lt.mpr hr.le)
      · have h1 := h.one_side I.q
        cases s <;> cases s' <;> simp_all [Toward]
  · rcases hc with ⟨hB, hτ⟩ | rfl
    · exact ⟨j, hB, by simp [hst, Stop.leaving, hne j hB], hτ⟩
    · exact absurd hH (away_has_no_flip hv hr s')

/-- **Equality rows.** An equality's two residuals are opposite. When its slack is violated on one side
and moves back, the other side is a hard side whose computed exact step IS the breakpoint, so the row
cannot be carried through to the other side beyond that side's tolerance: either kind of stop at this
label is at the same point, up to the row side's minimum step. The statement is the equality of the
two computed steps; that the step respects the hard side is the ratio test's own bound. -/
theorem equality_far_side {j : Fin N} {s s' : Side} (hs : s' ≠ s)
    (hval : I.val (j, s') = -I.val (j, s)) (hr : I.rate (j, s) < 0) :
    I.ratio2 (j, s') = I.bpAt (j, s) := by
  have h1 : |I.p j| = -I.rate (j, s) := by rw [← abs_rate (j, s), abs_of_neg hr]
  simp only [ratio2, bpAt, hval, rate_other j hs, h1, neg_neg]

/-- **The slope reaches zero in exact arithmetic.** The search's fallback to the last breakpoint is
for rounding only: with exact sums the stop is where the slope of the passing terms first becomes
non-negative, and the slope is negative on every earlier piece. -/
theorem exact_search_crosses (hR : I.R = .exact) {c : Fin N × Side} (hc : I.bpStop = some c) :
    ∃ L₁ L₂, I.breakpoints = L₁ ++ c :: L₂ ∧
      0 ≤ I.slope + (L₁.map fun a => |I.p a.1|).sum + |I.p c.1| ∧
      ∀ K₁ a K₂, L₁ = K₁ ++ a :: K₂ →
        I.slope + (K₁.map fun a => |I.p a.1|).sum + |I.p a.1| < 0 := by
  have hsum : ∀ (L : List ℝ) (s : ℝ),
      L.foldl (fun s x => Rounding.exact.rd (s + x)) s = s + L.sum := by
    intro L
    induction L with
    | nil => simp
    | cons x L ih => intro s; simp only [List.foldl_cons, ih, List.sum_cons]; simp [Rounding.exact]; ring
  have hperm : (I.breakpoints.map fun a => |I.p a.1|).sum =
      (((sides N).filter fun c => I.Toward c).map fun a => |I.p a.1|).sum :=
    ((List.perm_insertionSort _ _).map _).sum_eq
  have hkey : ∀ L : List (Fin N × Side),
      0 ≤ ((L.filter fun c => I.Toward c ∨ I.Away c).map I.term).sum +
        ((L.filter fun c => I.Toward c).map fun a => |I.p a.1|).sum := by
    intro L
    induction L with
    | nil => simp
    | cons a L ih =>
      by_cases hT : I.Toward a
      · have : I.term a = -|I.p a.1| := by simp [term, hT.2.1]
        simp only [List.filter_cons, hT, true_or, decide_true, ite_true, List.map_cons,
          List.sum_cons, this]
        linarith
      · by_cases hA : I.Away a
        · have : I.term a = |I.p a.1| := by simp [term, not_lt.mpr hA.2.1.le]
          simp only [List.filter_cons, hT, hA, or_true, decide_true, decide_false, ite_true,
            Bool.false_eq_true, ite_false, List.map_cons, List.sum_cons, this]
          linarith [abs_nonneg (I.p a.1)]
        · simpa [hT, hA] using ih
  have hslope : I.slope =
      (((sides N).filter fun c => I.Toward c ∨ I.Away c).map I.term).sum := by
    unfold slope Rounding.sum; rw [hR, hsum]; simp
  unfold bpStop at hc
  rw [hR] at hc
  exact search_exact_crosses _ _ _ (by rw [hperm, hslope]; exact hkey _) hc

/-! ### The exchange pivot -/

/-- The direction's norm: `max(1, ‖p_B‖∞)`, the entering component being `±1`. -/
noncomputable def normP (I : Inst N) : ℝ := I.B.fold max 1 fun j => |I.p j|

theorem one_le_normP : 1 ≤ I.normP := (Finset.le_fold_max _).mpr (Or.inl le_rfl)

/-- The basis layer's reading of an exchange pivot `v`: it fails the test relative to the direction's
norm. -/
def SubTol (I : Inst N) (v : ℝ) : Prop := ¬ I.R.rd (I.τ * I.normP) ≤ |v|

/-- A label that leaves the basis is the search's breakpoint or the ratio test's blocker, and not
`q`. -/
theorem leaving_cases {j : Fin N} (hj : I.stop.leaving I.q = some j) :
    j ≠ I.q ∧ ∃ s, I.Toward (j, s) ∨ I.Hard (j, s) := by
  have hrt : ∀ c a, I.ratioTest = .block c a → I.Hard c := by
    intro c a hc
    unfold ratioTest at hc
    split at hc
    · cases hc
    · split at hc
      · cases hc
      · rename_i hm
        cases hc
        have hr := List.argmax_mem hm
        simp only [cands, List.mem_filter, decide_eq_true_eq] at hr
        exact hr.2.1
  have key : ∃ c : Fin N × Side, (I.Toward c ∨ I.Hard c) ∧
      (if c.1 = I.q then none else some c.1) = some j := by
    unfold stop at hj
    split at hj
    · simp [Stop.leaving] at hj
    · rename_i hb; exact ⟨_, Or.inl (bpStop_toward hb), hj⟩
    · simp [Stop.leaving] at hj
    · rename_i hb
      split at hj
      · simp [Stop.leaving] at hj
      · exact ⟨_, Or.inl (bpStop_toward hb), hj⟩
    · rename_i hr _; exact ⟨_, Or.inr (hrt _ _ hr), hj⟩
    · rename_i hr hb
      split at hj
      · exact ⟨_, Or.inr (hrt _ _ hr), hj⟩
      · exact ⟨_, Or.inl (bpStop_toward hb), hj⟩
  obtain ⟨⟨i, s⟩, hc, he⟩ := key
  split at he
  · cases he
  · rename_i hne
    cases he
    exact ⟨hne, s, hc⟩

/-- **Every phase-1 exchange pivot passes the absolute test.** Whatever the outcome of the step, if a
label leaves the basis then it is basic and its rate, on which the exchange pivots, is at least `τ` in
magnitude; and the basis layer reads the pivot as sub-tolerance exactly when it lies in the band
between `τ` and the (computed) relative threshold. Neither eligibility nor any property of the data is
assumed. That the solved column the update reads is this same rate is the model's transcription of
the rule, not a conclusion. -/
theorem _root_.QpKernelProofs.Phase1RT.pivot_passes {j : Fin N} (hj : I.stop.leaving I.q = some j) :
    j ∈ I.B ∧ I.τ ≤ |I.p j| ∧
      (I.SubTol (I.p j) ↔ I.τ ≤ |I.p j| ∧ |I.p j| < I.R.rd (I.τ * I.normP)) := by
  obtain ⟨hne, s, hT | hH⟩ := leaving_cases hj
  · have hτ : I.τ ≤ |I.p j| := hT.2.2.1.resolve_left hne
    exact ⟨hT.1.1.resolve_right fun h => hne h.1, hτ, by simp [SubTol, hτ]⟩
  · have hτ : I.τ ≤ |I.p j| := hH.2.2.2.2.resolve_left hne
    exact ⟨hH.1.resolve_right hne, hτ, by simp [SubTol, hτ]⟩

/-- When no basic label moves faster than the entering one, no exchange pivot is sub-tolerance. -/
theorem no_band_of_norm_one (hτ : I.R.rd I.τ = I.τ) (hn : I.normP = 1)
    {j : Fin N} (hj : I.stop.leaving I.q = some j) : ¬ I.SubTol (I.p j) := by
  have := (pivot_passes hj).2.1
  simp [SubTol, hn, hτ, this]

end Inst

/-! ### Instances, evaluated by the model -/

/-- A superbasic beyond its upper bound that moves away from its box. Label 0 is `q`, box `[0, 4]`,
at 12, moving up. Labels 1 and 2 are the basic slacks of `0.75·x ≥ 15` and `0.75·x ≥ 12`, violated by
6 and 3; label 3 is a basic slack on its lower side, moving inward. Degenerate in the rounding:
the arithmetic is exact. -/
noncomputable def awayInst : Inst 4 where
  R := .exact
  τ := 3.7e-11
  big := 10 ^ 200
  t1 := 1e-9
  B := {1, 2, 3}
  q := 0
  qS := True
  slack := fun j => j ≠ 0
  p := ![1, 3 / 4, 3 / 4, 1]
  res := fun j s => match s with
    | .lo => ![some (-12), some 6, some 3, some 0] j
    | .up => ![some 8, none, none, none] j
  δ := ![0, 1e-9, 1e-9, 1e-9]
  inc := fun _ => 1e-11

/-- An exchange whose pivot lies in the band. Label 0 is `q`, box `[−10, 10]`, at 0; label 1 is a free
basic structural moving `2^37` times faster; label 2 is the basic slack of a row violated by `1/2`,
with rate `1/2`. Degenerate in the rounding: the arithmetic is exact. -/
noncomputable def bandInst : Inst 3 where
  R := .exact
  τ := 3.7e-11
  big := 10 ^ 200
  t1 := 1e-9
  B := {1, 2}
  q := 0
  qS := True
  slack := fun j => j = 2
  p := ![1, 2 ^ 37, 1 / 2]
  res := fun j s => match s with
    | .lo => ![some (-10), none, some (1 / 2)] j
    | .up => ![some (-10), none, none] j
  δ := ![0, 0, 1e-9]
  inc := fun _ => 1e-11

/-- A superbasic slack `q` (label 0) whose row is beyond its upper side by half its tolerance, so that
it is not a member of the violated set, moving further out; `flip` says whether that side takes part.
Label 1 is a basic slack violated by 50 with rate `1/2`. Degenerate in the rounding: the arithmetic
is exact. -/
noncomputable def tolInst (flip : Bool) : Inst 2 where
  R := .exact
  τ := 3.7e-11
  big := 10 ^ 200
  t1 := 1e-9
  B := {1}
  q := 0
  qS := True
  slack := fun _ => True
  p := ![1, 1 / 2]
  res := fun j s => match s with
    | .lo => ![none, some 50] j
    | .up => ![if flip then some 5e-10 else none, none] j
  δ := fun _ => 1e-9
  inc := fun _ => 1e-11

section Eval

theorem sides2 : Inst.sides 2 = [(0, .lo), (0, .up), (1, .lo), (1, .up)] := rfl
theorem sides3 : Inst.sides 3 = [(0, .lo), (0, .up), (1, .lo), (1, .up), (2, .lo), (2, .up)] := rfl
theorem sides4 : Inst.sides 4 = [(0, .lo), (0, .up), (1, .lo), (1, .up), (2, .lo), (2, .up),
    (3, .lo), (3, .up)] := rfl

end Eval

theorem awayInst_wf : awayInst.WF where
  τ_pos := by norm_num [awayInst]
  big_nonneg := by norm_num [awayInst]
  t1_nonneg := by norm_num [awayInst]
  q_not_basic := by simp [awayInst]
  p_q := by simp [awayInst]
  δ_nonneg := by intro j; fin_cases j <;> norm_num [awayInst]
  δ_structural := by intro j; fin_cases j <;> simp [awayInst]
  inc_nonneg := by intro j; norm_num [awayInst]
  nonbasic_in_box := by simp [awayInst]
  one_side := by
    intro j; fin_cases j <;> norm_num [awayInst, Inst.InViol, Inst.val]
  res_exact := by intro c; rfl

theorem awayInst_slope : awayInst.slope = -1 / 2 := by
  norm_num [Inst.slope, Rounding.sum, sides4, List.filter_cons, Inst.Toward, Inst.Away, Inst.InViol,
    Inst.val, Inst.rate, Inst.Elt, Inst.bpAt, Inst.term, awayInst, Rounding.exact, abs_of_pos]

theorem awayInst_eligible : awayInst.Eligible := by
  unfold Inst.Eligible; rw [awayInst_slope]; norm_num [awayInst]

/-- The step runs to the nearer breakpoint, length 4; the slack of `0.75·x ≥ 12` leaves the basis, and
no side of `q` takes part. -/
theorem awayInst_stop : awayInst.stop = .breakpoint (2, .lo) 4 := by
  have hb : awayInst.breakpoints = [(2, .lo), (1, .lo)] := by
    norm_num [Inst.breakpoints, sides4, List.filter_cons, Inst.Toward, Inst.InViol, Inst.val,
      Inst.rate, Inst.Elt, Inst.bpAt, awayInst, Rounding.exact, abs_of_pos, List.insertionSort,
      List.orderedInsert]
  have hs : awayInst.bpStop = some (2, .lo) := by
    unfold Inst.bpStop
    rw [hb, awayInst_slope]
    norm_num [search, awayInst, Rounding.exact, abs_of_pos]
  have hp : awayInst.pass1 = none := by
    norm_num [Inst.pass1, sides4, List.filter_cons, Inst.Hard, Inst.InViol, Inst.val, Inst.rate,
      Inst.Elt, awayInst]
  have hv : awayInst.bpAt (2, .lo) = 4 := by
    norm_num [Inst.bpAt, Inst.val, awayInst, Rounding.exact, abs_of_pos]
  simp [Inst.stop, Inst.ratioTest, hp, hs, hv]

theorem bandInst_wf : bandInst.WF where
  τ_pos := by norm_num [bandInst]
  big_nonneg := by norm_num [bandInst]
  t1_nonneg := by norm_num [bandInst]
  q_not_basic := by simp [bandInst]
  p_q := by simp [bandInst]
  δ_nonneg := by intro j; fin_cases j <;> norm_num [bandInst]
  δ_structural := by intro j; fin_cases j <;> simp [bandInst]
  inc_nonneg := by intro j; norm_num [bandInst]
  nonbasic_in_box := by simp [bandInst]
  one_side := by
    intro j; fin_cases j <;> norm_num [bandInst, Inst.InViol, Inst.val]
  res_exact := by intro c; rfl

theorem bandInst_slope : bandInst.slope = -1 / 2 := by
  norm_num [Inst.slope, Rounding.sum, sides3, List.filter_cons, Inst.Toward, Inst.Away, Inst.InViol,
    Inst.val, Inst.rate, Inst.Elt, Inst.bpAt, Inst.term, bandInst, Rounding.exact, abs_of_pos]

/-- **The band is not empty** (RULE-LEVEL counterexample to "a pivot that passes the absolute test
is never sub-tolerance"): an eligible step whose exchange pivot, `1/2`, passes the absolute test and
is sub-tolerance relative to the direction. -/
theorem bandInst_band : bandInst.Eligible ∧ bandInst.stop.leaving bandInst.q = some 2 ∧
    bandInst.SubTol (bandInst.p 2) := by
  have hb : bandInst.breakpoints = [(2, .lo)] := by
    norm_num [Inst.breakpoints, sides3, List.filter_cons, Inst.Toward, Inst.InViol, Inst.val,
      Inst.rate, Inst.Elt, Inst.bpAt, bandInst, Rounding.exact, abs_of_pos, List.insertionSort,
      List.orderedInsert]
  have hs : bandInst.bpStop = some (2, .lo) := by unfold Inst.bpStop; rw [hb]; simp [search]
  have hf : ∀ a : ℝ, 10 ≤ a → ((Inst.sides 3).filter fun c => bandInst.Hard c ∧
      bandInst.ratio1 c ≤ a) = [(0, .up)] ∧ bandInst.cands a = [(0, .up)] := by
    intro a ha
    constructor <;>
    norm_num [Inst.cands, sides3, List.filter_cons, Inst.Hard, Inst.InViol, Inst.val, Inst.rate,
      Inst.Elt, Inst.ratio1, Inst.ratio2, Inst.tol, bandInst, Rounding.exact, ha]
  have h1 : bandInst.ratio1 (0, .up) = 10 := by
    norm_num [Inst.ratio1, Inst.tol, Inst.val, Inst.rate, bandInst, Rounding.exact]
  have h2 : bandInst.blockStep 10 (0, .up) = 10 := by
    norm_num [Inst.blockStep, Inst.ratio2, Inst.val, Inst.rate, bandInst, Rounding.exact]
  have hp : bandInst.pass1 = some (0, .up) := by
    unfold Inst.pass1
    rw [(hf bandInst.big (by norm_num [bandInst])).1]; rfl
  have hr : bandInst.ratioTest = .block (0, .up) 10 := by
    simp [Inst.ratioTest, hp, h1, (hf 10 le_rfl).2, h2]
  have hv : bandInst.bpAt (2, .lo) = 1 := by
    norm_num [Inst.bpAt, Inst.val, bandInst, Rounding.exact, abs_of_pos]
  refine ⟨?_, ?_, ?_⟩
  · unfold Inst.Eligible; rw [bandInst_slope]; norm_num [bandInst]
  · simp only [Inst.stop, hr, hs, hv]
    norm_num [Stop.leaving, bandInst]
  · have hn : (2 : ℝ) ^ 37 ≤ bandInst.normP :=
      (Finset.le_fold_max _).mpr (Or.inr ⟨1, by simp [bandInst], by simp [bandInst]⟩)
    have : (3.7e-11 : ℝ) * 2 ^ 37 ≤ 3.7e-11 * bandInst.normP :=
      mul_le_mul_of_nonneg_left hn (by norm_num)
    have hp2 : |bandInst.p 2| = 1 / 2 := by norm_num [bandInst, abs_of_pos]
    simp only [Inst.SubTol, hp2, not_le]
    change (1 / 2 : ℝ) < 3.7e-11 * bandInst.normP
    refine lt_of_lt_of_le (by norm_num) this

theorem tolInst_wf (flip : Bool) : (tolInst flip).WF where
  τ_pos := by norm_num [tolInst]
  big_nonneg := by norm_num [tolInst]
  t1_nonneg := by norm_num [tolInst]
  q_not_basic := by simp [tolInst]
  p_q := by simp [tolInst]
  δ_nonneg := by intro j; norm_num [tolInst]
  δ_structural := by simp [tolInst]
  inc_nonneg := by intro j; norm_num [tolInst]
  nonbasic_in_box := by simp [tolInst]
  one_side := by
    intro j; fin_cases j <;> cases flip <;> norm_num [tolInst, Inst.InViol, Inst.val]
  res_exact := by intro c; rfl

/-- **RULE-LEVEL counterexample: which sides of an entering slack count.** If a slack's flip side is
required to lie strictly ahead of it, a slack that is beyond its side but within tolerance has no flip
side when it moves further out. It has no cost term either, because it is not violated beyond
tolerance. The step is then eligible (computed slope `−1/2`) and runs to the other row's breakpoint,
length 100, leaving `q`'s own row violated by more than 100 at tolerance `1e-9`, while the sum of
infeasibilities rises from 50 to more than 100. -/
theorem tolInst_no_flip :
    (tolInst false).Eligible ∧ (tolInst false).stop = .breakpoint (1, .lo) 100 ∧
      ¬ (tolInst true).InViol (0, .up) ∧
      (tolInst true).val (0, .up) + 100 * (tolInst true).rate (0, .up) = 100 + 5e-10 ∧
      (tolInst true).val (1, .lo) = 50 := by
  have hsl : (tolInst false).slope = -1 / 2 := by
    norm_num [Inst.slope, Rounding.sum, sides2, List.filter_cons, Inst.Toward, Inst.Away,
      Inst.InViol, Inst.val, Inst.rate, Inst.Elt, Inst.bpAt, Inst.term, tolInst, Rounding.exact,
      abs_of_pos]
  have hb : (tolInst false).breakpoints = [(1, .lo)] := by
    norm_num [Inst.breakpoints, sides2, List.filter_cons, Inst.Toward, Inst.InViol, Inst.val,
      Inst.rate, Inst.Elt, Inst.bpAt, tolInst, Rounding.exact, abs_of_pos, List.insertionSort,
      List.orderedInsert]
  have hs : (tolInst false).bpStop = some (1, .lo) := by
    unfold Inst.bpStop; rw [hb]; simp [search]
  have hp : (tolInst false).pass1 = none := by
    norm_num [Inst.pass1, sides2, List.filter_cons, Inst.Hard, Inst.InViol, Inst.val, Inst.rate,
      Inst.Elt, tolInst]
  have hv : (tolInst false).bpAt (1, .lo) = 100 := by
    norm_num [Inst.bpAt, Inst.val, tolInst, Rounding.exact, abs_of_pos]
  refine ⟨?_, by simp [Inst.stop, Inst.ratioTest, hp, hs, hv], ?_, ?_, ?_⟩
  · unfold Inst.Eligible; rw [hsl]; norm_num [tolInst]
  · norm_num [Inst.InViol, Inst.val, tolInst]
  · norm_num [Inst.val, Inst.rate, tolInst]
  · norm_num [Inst.val, tolInst]

/-- With the reading used by the model (every finite side that is not relaxed takes part when it is
approached or passed within tolerance), the same step ends at `q`'s own side after the minimum
step. -/
theorem tolInst_flip : (tolInst true).stop = .hard (0, .up) 1e-11 := by
  have hb : (tolInst true).breakpoints = [(1, .lo)] := by
    norm_num [Inst.breakpoints, sides2, List.filter_cons, Inst.Toward, Inst.InViol, Inst.val,
      Inst.rate, Inst.Elt, Inst.bpAt, tolInst, Rounding.exact, abs_of_pos, List.insertionSort,
      List.orderedInsert]
  have hs : (tolInst true).bpStop = some (1, .lo) := by
    unfold Inst.bpStop; rw [hb]; simp [search]
  have hf : ∀ a : ℝ, 5e-10 ≤ a → ((Inst.sides 2).filter fun c => (tolInst true).Hard c ∧
      (tolInst true).ratio1 c ≤ a) = [(0, .up)] ∧ (tolInst true).cands a = [(0, .up)] := by
    intro a ha
    have h1 : (tolInst true).Hard (0, .up) := by
      norm_num [Inst.Hard, Inst.InViol, Inst.val, Inst.rate, Inst.Elt, tolInst]
    have h2 : ∀ c, c ≠ (0, Side.up) → ¬ (tolInst true).Hard c := by
      rintro ⟨j, s⟩ hc
      fin_cases j <;> cases s <;>
        first
        | exact absurd rfl hc
        | norm_num [Inst.Hard, Inst.InViol, Inst.val, Inst.rate, Inst.Elt, tolInst]
    have h3 : (tolInst true).ratio1 (0, .up) = 5e-10 := by
      norm_num [Inst.ratio1, Inst.tol, Inst.val, Inst.rate, tolInst, Rounding.exact]
    have h4 : (tolInst true).ratio2 (0, .up) = -5e-10 := by
      norm_num [Inst.ratio2, Inst.val, Inst.rate, tolInst, Rounding.exact]
    have h5 : (-5e-10 : ℝ) ≤ a := by linarith
    constructor <;>
      simp [Inst.cands, sides2, h1, h2, h3, h4, ha, h5]
  have h1 : (tolInst true).ratio1 (0, .up) = 5e-10 := by
    norm_num [Inst.ratio1, Inst.tol, Inst.val, Inst.rate, tolInst, Rounding.exact]
  have h2 : (tolInst true).blockStep 5e-10 (0, .up) = 1e-11 := by
    norm_num [Inst.blockStep, Inst.ratio2, Inst.val, Inst.rate, tolInst, Rounding.exact]
  have hp : (tolInst true).pass1 = some (0, .up) := by
    unfold Inst.pass1
    rw [(hf (tolInst true).big (by norm_num [tolInst])).1]; rfl
  have hr : (tolInst true).ratioTest = .block (0, .up) 1e-11 := by
    simp [Inst.ratioTest, hp, h1, (hf 5e-10 le_rfl).2, h2]
  have hv : (tolInst true).bpAt (1, .lo) = 100 := by
    norm_num [Inst.bpAt, Inst.val, tolInst, Rounding.exact, abs_of_pos]
  simp only [Inst.stop, hr, hs, hv]
  norm_num

end Phase1RT

/-! ### The per-call box -/

namespace Phase1Box

open Phase1RT (Rounding)

/-- The lower side a phase-1 move of a coordinate at `x` receives: the box's own if `x` satisfies it
(the side is held) or if the step snaps onto it, and `−∞` otherwise (the side is relaxed). -/
noncomputable def loCall (lo : EReal) (x : ℝ) (snapLo : Prop) : EReal :=
  if lo ≤ x ∨ snapLo then lo else ⊥

/-- The upper side, likewise. -/
noncomputable def upCall (up : EReal) (x : ℝ) (snapUp : Prop) : EReal :=
  if x ≤ up ∨ snapUp then up else ⊤

/-- The coordinate's clamp. -/
noncomputable def clamp (s l u : EReal) : EReal := min (max s l) u

variable {lo up : EReal}

/-- The per-call box is ordered, whatever sides are snapped. -/
theorem call_ordered (h : lo ≤ up) (hlo : lo < ⊤) (hup : ⊥ < up) (x : ℝ) (sl su : Prop) :
    loCall lo x sl ≤ upCall up x su ∧ loCall lo x sl < ⊤ ∧ ⊥ < upCall up x su := by
  unfold loCall upCall
  refine ⟨?_, ?_, ?_⟩ <;> split_ifs <;> simp_all

/-- A side that `x` violates is finite, and when the step snaps onto it the call receives it. -/
theorem snap_finite (hlo : lo < ⊤) (hup : ⊥ < up) (x : ℝ) :
    ((x : EReal) < lo → ∃ b : ℝ, lo = b ∧ loCall lo x True = b) ∧
      (up < (x : EReal) → ∃ b : ℝ, up = b ∧ upCall up x True = b) := by
  constructor
  · intro hx
    lift lo to ℝ using ⟨hlo.ne, (bot_le.trans_lt hx).ne'⟩
    exact ⟨lo, rfl, by simp [loCall]⟩
  · intro hx
    lift up to ℝ using ⟨(hx.trans_le le_top).ne, hup.ne'⟩
    exact ⟨up, rfl, by simp [upCall]⟩

/-- The clamped value is a finite number. -/
theorem clamp_finite (hlo : lo < ⊤) (hup : ⊥ < up) (x s : ℝ) :
    ∃ y : ℝ, clamp s (loCall lo x False) (upCall up x False) = y := by
  have h1 : loCall lo x False < ⊤ := by unfold loCall; split_ifs <;> simp_all
  have h2 : ⊥ < upCall up x False := by unfold upCall; split_ifs <;> simp_all
  have h3 : clamp s (loCall lo x False) (upCall up x False) ≠ ⊤ :=
    (min_le_left _ _ |>.trans_lt (max_lt (EReal.coe_lt_top s) h1)).ne
  have h4 : clamp s (loCall lo x False) (upCall up x False) ≠ ⊥ :=
    (lt_min (lt_max_of_lt_left (EReal.bot_lt_coe s)) h2).ne'
  exact ⟨_, (EReal.coe_toReal h3 h4).symm⟩

/-- **Held sides are kept, and the clamp acts only through a held side.** A result different from the
unclamped `s` is a side that `x` satisfied. It does NOT follow that the result differs from a violated
side: see `clamp_value_on_violated_side`. -/
theorem clamp_held (h : lo ≤ up) (x s : ℝ) :
    (lo ≤ x → lo ≤ clamp s (loCall lo x False) (upCall up x False)) ∧
      ((x : EReal) ≤ up → clamp s (loCall lo x False) (upCall up x False) ≤ up) ∧
      (clamp s (loCall lo x False) (upCall up x False) = s ∨
        (clamp s (loCall lo x False) (upCall up x False) = lo ∧ lo ≤ x) ∨
        (clamp s (loCall lo x False) (upCall up x False) = up ∧ (x : EReal) ≤ up)) := by
  unfold clamp loCall upCall
  by_cases h1 : lo ≤ x <;> by_cases h2 : (x : EReal) ≤ up <;>
    simp only [h1, h2, or_false, ite_true, ite_false, true_implies, false_implies, and_true,
      and_false, true_and, false_or, max_bot_right, min_top_right, min_le_right, le_max_right,
      max_eq_left_iff, max_eq_right_iff]
  · refine ⟨le_min (le_max_right _ _) h, ?_⟩
    rcases le_total (max (s : EReal) lo) up with h3 | h3
    · rw [min_eq_left h3]
      rcases le_total (s : EReal) lo with h4 | h4
      · right; left; exact max_eq_right h4
      · left; exact max_eq_left h4
    · right; right; exact min_eq_right h3
  · rcases le_total (s : EReal) lo with h4 | h4
    · right; exact h4
    · left; exact h4
  · rcases le_total (s : EReal) up with h4 | h4
    · left; exact min_eq_left h4
    · right; exact min_eq_right h4

/-- **RULE-LEVEL counterexample to the value form.** `x = 5` violates `[0, 4]` from above, the call is
not a snap, and the free move `s = 4` lands on the violated side; and for a fixed variable `[4, 4]` a
move past it to `s = 3` is clamped onto the held lower side, whose value is the violated side's. So
"the result is never the violated side's value unless snapped" is false; `clamp_held` is the true
form. -/
theorem clamp_value_on_violated_side :
    clamp ((4 : ℝ) : EReal) (loCall ((0 : ℝ) : EReal) 5 False) (upCall ((4 : ℝ) : EReal) 5 False)
        = ((4 : ℝ) : EReal) ∧
      clamp ((3 : ℝ) : EReal) (loCall ((4 : ℝ) : EReal) 5 False) (upCall ((4 : ℝ) : EReal) 5 False)
        = ((4 : ℝ) : EReal) := by
  have h1 : ((0 : ℝ) : EReal) ≤ ((5 : ℝ) : EReal) := EReal.coe_le_coe_iff.mpr (by norm_num)
  have h2 : ¬ ((5 : ℝ) : EReal) ≤ ((4 : ℝ) : EReal) := by rw [EReal.coe_le_coe_iff]; norm_num
  have h3 : ((4 : ℝ) : EReal) ≤ ((5 : ℝ) : EReal) := EReal.coe_le_coe_iff.mpr (by norm_num)
  have h4 : ((0 : ℝ) : EReal) ≤ ((4 : ℝ) : EReal) := EReal.coe_le_coe_iff.mpr (by norm_num)
  have h5 : ((3 : ℝ) : EReal) ≤ ((4 : ℝ) : EReal) := EReal.coe_le_coe_iff.mpr (by norm_num)
  constructor
  · rw [clamp, loCall, upCall, ite_eq_left (Or.inl h1), ite_eq_right (by simpa using h2), min_top_right,
      max_eq_left h4]
  · rw [clamp, loCall, upCall, ite_eq_left (Or.inl h3), ite_eq_right (by simpa using h2), min_top_right,
      max_eq_right h5]

/-- For a coordinate in its box the per-call box is the box. -/
theorem call_eq_box {x : ℝ} (h1 : lo ≤ x) (h2 : (x : EReal) ≤ up) (sl su : Prop) :
    loCall lo x sl = lo ∧ upCall up x su = up := by simp [loCall, upCall, h1, h2]

/-- One move of a coordinate from `x` to `y`: the clamp of some `s` into the per-call box (a coordinate
that is copied has `s = x`), or a snap onto a side. -/
def Move (lo up : EReal) (x y : ℝ) : Prop :=
  (∃ s : ℝ, (y : EReal) = clamp s (loCall lo x False) (upCall up x False)) ∨
    (y : EReal) = lo ∨ (y : EReal) = up

/-- **The hand-over**: from a point in the box, every later point is in the box, whatever moves the
later calls make. -/
theorem stays_in_box (h : lo ≤ up) {x : ℕ → ℝ} (h1 : lo ≤ x 0) (h2 : (x 0 : EReal) ≤ up)
    (hstep : ∀ k, Move lo up (x k) (x (k + 1))) (k : ℕ) : lo ≤ x k ∧ (x k : EReal) ≤ up := by
  induction k with
  | zero => exact ⟨h1, h2⟩
  | succ k ih =>
    rcases hstep k with ⟨s, hs⟩ | hs | hs
    · have := clamp_held h (x k) s
      rw [hs]; exact ⟨this.1 ih.1, this.2.1 ih.2⟩
    · rw [hs]; exact ⟨le_rfl, h⟩
    · rw [hs]; exact ⟨h, le_rfl⟩

/-- A correction's step ratio over a finite side of the per-call box in the direction of motion is
non-negative, in exact arithmetic and under round-to-nearest (`Rounding` covers both). -/
theorem ratio_nonneg (R : Rounding) (x dx b : ℝ) :
    (0 < dx → upCall up x False = b → 0 ≤ R.rd (R.rd (b - x) / dx)) ∧
      (dx < 0 → loCall lo x False = b → 0 ≤ R.rd (R.rd (b - x) / dx)) := by
  constructor
  · intro hd hb
    unfold upCall at hb
    split_ifs at hb with hx
    · have : x ≤ b := by simpa [hb] using hx
      exact R.nonneg (div_nonneg (R.nonneg (by linarith)) hd.le)
    · simp at hb
  · intro hd hb
    unfold loCall at hb
    split_ifs at hb with hx
    · have : b ≤ x := by simpa [hb] using hx
      have h0 : R.rd (b - x) ≤ 0 := by have := R.mono (show b - x ≤ 0 by linarith); rwa [R.zero] at this
      exact R.nonneg (div_nonneg_of_nonpos h0 hd.le)
    · simp at hb

/-- **The per-call box**, all parts together, for one coordinate with box `[lo, up]`, at `x`, moved to
the unclamped value `s`: (i) the box each call receives is ordered, also with a snapped side, and a
violated side that is snapped onto is received as a finite number; (ii) sides satisfied before are
satisfied after, and the clamp acts only through such a side; (iii) inside the box nothing is relaxed;
(iv) a correction's ratio over a side of the per-call box is non-negative. -/
theorem held_sides (h : lo ≤ up) (hlo : lo < ⊤) (hup : ⊥ < up) (x s : ℝ) (R : Rounding) :
    (∀ sl su : Prop, loCall lo x sl ≤ upCall up x su ∧ loCall lo x sl < ⊤ ∧ ⊥ < upCall up x su) ∧
    (((x : EReal) < lo → ∃ b : ℝ, lo = b ∧ loCall lo x True = b) ∧
      (up < (x : EReal) → ∃ b : ℝ, up = b ∧ upCall up x True = b)) ∧
    ((lo ≤ x → lo ≤ clamp s (loCall lo x False) (upCall up x False)) ∧
      ((x : EReal) ≤ up → clamp s (loCall lo x False) (upCall up x False) ≤ up) ∧
      (clamp s (loCall lo x False) (upCall up x False) = s ∨
        (clamp s (loCall lo x False) (upCall up x False) = lo ∧ lo ≤ x) ∨
        (clamp s (loCall lo x False) (upCall up x False) = up ∧ (x : EReal) ≤ up))) ∧
    (lo ≤ x → (x : EReal) ≤ up → ∀ sl su : Prop, loCall lo x sl = lo ∧ upCall up x su = up) ∧
    (∀ dx b : ℝ, (0 < dx → upCall up x False = b → 0 ≤ R.rd (R.rd (b - x) / dx)) ∧
      (dx < 0 → loCall lo x False = b → 0 ≤ R.rd (R.rd (b - x) / dx))) :=
  ⟨call_ordered h hlo hup x, snap_finite hlo hup x, clamp_held h x s,
    fun h1 h2 sl su => call_eq_box h1 h2 sl su, fun dx b => ratio_nonneg R x dx b⟩

end Phase1Box

/-! ### The clamp's residual and the shift re-read -/

namespace Phase1RT

open Phase1Box

/-- **Overshoot at a held side**, exact move: the clamp moves the coordinate back by at most `α|p|`,
and by less than `α·τ` when the element failed the test and the step has positive length. (At `α = 0`
the last bound is `0 < 0`, so positivity is needed.) The upper side is the mirror image. -/
theorem clamp_overshoot {x p α τ : ℝ} (hα : 0 ≤ α) :
    (∀ l, l ≤ x → 0 ≤ max (x + α * p) l - (x + α * p) ∧ max (x + α * p) l - (x + α * p) ≤ α * |p|) ∧
    (∀ u, x ≤ u → 0 ≤ (x + α * p) - min (x + α * p) u ∧
      (x + α * p) - min (x + α * p) u ≤ α * |p|) ∧
    (0 < α → |p| < τ → α * |p| < α * τ) := by
  have h1 : -(α * |p|) ≤ α * p := by nlinarith [neg_abs_le p]
  have h2 : α * p ≤ α * |p| := mul_le_mul_of_nonneg_left (le_abs_self p) hα
  have h3 : 0 ≤ α * |p| := mul_nonneg hα (abs_nonneg p)
  refine ⟨fun l hl => ⟨sub_nonneg.mpr (le_max_left _ _), ?_⟩,
    fun u hu => ⟨sub_nonneg.mpr (min_le_left _ _), ?_⟩, fun ha hp => mul_lt_mul_of_pos_left hp ha⟩
  · rcases max_cases (x + α * p) l with ⟨h, _⟩ | ⟨h, _⟩ <;> rw [h] <;> linarith
  · rcases min_cases (x + α * p) u with ⟨h, _⟩ | ⟨h, _⟩ <;> rw [h] <;> linarith

/-- The deviation of a clamped coordinate from the exact move, with the unclamped value `s` within `d`
of the exact move: at most `α|p| + d`. -/
theorem clamp_deviation {lo up : EReal} {x p α s d y : ℝ} (hα : 0 ≤ α)
    (hs : |s - (x + α * p)| ≤ d)
    (hy : (y : EReal) = clamp s (loCall lo x False) (upCall up x False)) :
    |y - (x + α * p)| ≤ α * |p| + d := by
  have hd := abs_le.mp hs
  have h1 : -(α * |p|) ≤ α * p := by nlinarith [neg_abs_le p]
  have h2 : α * p ≤ α * |p| := mul_le_mul_of_nonneg_left (le_abs_self p) hα
  have h3 : 0 ≤ α * |p| := mul_nonneg hα (abs_nonneg p)
  -- `y` lies between `x` and `s`
  have hb : min x s ≤ y ∧ y ≤ max x s := by
    have e1 : loCall lo x False ≤ x := by unfold loCall; split_ifs with hx <;> simp_all
    have e2 : (x : EReal) ≤ upCall up x False := by unfold upCall; split_ifs with hx <;> simp_all
    constructor
    · have : ((min x s : ℝ) : EReal) ≤ y := by
        rw [hy, clamp]
        refine le_min (le_max_of_le_left (by exact_mod_cast min_le_right x s)) (le_trans ?_ e2)
        exact_mod_cast min_le_left x s
      exact_mod_cast this
    · have : (y : EReal) ≤ ((max x s : ℝ) : EReal) := by
        rw [hy, clamp]
        refine (min_le_left _ _).trans (max_le (by exact_mod_cast le_max_right x s) (e1.trans ?_))
        exact_mod_cast le_max_left x s
      exact_mod_cast this
  rw [abs_le]
  constructor
  · rcases min_cases x s with ⟨h, _⟩ | ⟨h, _⟩ <;> rw [h] at hb <;> linarith [hb.1]
  · rcases max_cases x s with ⟨h, _⟩ | ⟨h, _⟩ <;> rw [h] at hb <;> linarith [hb.2]

section Reread

variable {ι : Type*} [Fintype ι]

/-- **The change of a re-read shift is an identity** in the reals: the drift already present, the
direction's residual on the row, and the row's reading of every coordinate's deviation from the exact
move. -/
theorem reread_change (a x x' p : ι → ℝ) (α β sh : ℝ) :
    (∑ j, a j * x' j - β) - sh =
      (∑ j, a j * x j - β - sh) + α * ∑ j, a j * p j + ∑ j, a j * (x' j - (x j + α * p j)) := by
  have : ∑ j, a j * (x' j - (x j + α * p j)) =
      ∑ j, a j * x' j - ∑ j, a j * x j - α * ∑ j, a j * p j := by
    rw [Finset.mul_sum, ← Finset.sum_sub_distrib, ← Finset.sum_sub_distrib]
    exact Finset.sum_congr rfl fun j _ => by ring
  rw [this]; ring

/-- **Size of a shift re-read.** Every coordinate is of one of two kinds. Either its element failed the
test (`|p j| < τ`) and it was clamped into its per-call box from an unclamped value within `d j` of the
exact move; or its new value is within `d j` of the exact move, whatever produced it (a copied, a
snapped, or a passing and possibly clamped coordinate). For the second kind `d j` must bound the TOTAL
deviation: the rounding of the product and the sum alone does not cover the rounding of the step
length (`rounding_only_insufficient`). The residuals here are exact; the stored ones add their own
error bounds. -/
theorem clamp_reread (a x x' p d : ι → ℝ) (lo up : ι → EReal) {α β sh τ : ℝ} (hα : 0 ≤ α)
    (hτ : 0 ≤ τ)
    (hmove : ∀ j,
      (|p j| < τ ∧ ∃ s, |s - (x j + α * p j)| ≤ d j ∧
        (x' j : EReal) = clamp s (loCall (lo j) (x j) False) (upCall (up j) (x j) False)) ∨
      |x' j - (x j + α * p j)| ≤ d j) :
    |(∑ j, a j * x' j - β) - sh| ≤
      |∑ j, a j * x j - β - sh| + α * |∑ j, a j * p j| + (∑ j, |a j|) * α * τ + ∑ j, |a j| * d j := by
  have hdev : ∀ j, |x' j - (x j + α * p j)| ≤ α * τ + d j := by
    intro j
    rcases hmove j with ⟨hp, s, hs, hy⟩ | h
    · exact (clamp_deviation hα hs hy).trans
        (by linarith [mul_le_mul_of_nonneg_left hp.le hα])
    · linarith [mul_nonneg hα hτ]
  have hsum : |∑ j, a j * (x' j - (x j + α * p j))| ≤ (∑ j, |a j|) * α * τ + ∑ j, |a j| * d j := by
    calc |∑ j, a j * (x' j - (x j + α * p j))|
        ≤ ∑ j, |a j * (x' j - (x j + α * p j))| := Finset.abs_sum_le_sum_abs _ _
      _ ≤ ∑ j, (|a j| * (α * τ) + |a j| * d j) := by
          refine Finset.sum_le_sum fun j _ => ?_
          rw [abs_mul, ← mul_add]
          exact mul_le_mul_of_nonneg_left (hdev j) (abs_nonneg _)
      _ = (∑ j, |a j|) * α * τ + ∑ j, |a j| * d j := by
          rw [Finset.sum_add_distrib, ← Finset.sum_mul]; ring
  rw [reread_change a x x' p α β sh]
  have e : |α * ∑ j, a j * p j| = α * |∑ j, a j * p j| := by rw [abs_mul, abs_of_nonneg hα]
  have t1 := abs_add_le (∑ j, a j * x j - β - sh + α * ∑ j, a j * p j)
    (∑ j, a j * (x' j - (x j + α * p j)))
  have t2 := abs_add_le (∑ j, a j * x j - β - sh) (α * ∑ j, a j * p j)
  rw [e] at t2
  linarith

/-- The same with stored residuals: `r`, `r'` are the row's computed residuals at the two points, with
errors at most `E`, `E'`. The drift term is then the computed one, `r − sh` (that subtraction exact),
and the two errors are added. -/
theorem clamp_reread_computed (a x x' p d : ι → ℝ) (lo up : ι → EReal) {α β sh τ r r' E E' : ℝ}
    (hα : 0 ≤ α) (hτ : 0 ≤ τ)
    (hr : |r - (∑ j, a j * x j - β)| ≤ E) (hr' : |r' - (∑ j, a j * x' j - β)| ≤ E')
    (hmove : ∀ j,
      (|p j| < τ ∧ ∃ s, |s - (x j + α * p j)| ≤ d j ∧
        (x' j : EReal) = clamp s (loCall (lo j) (x j) False) (upCall (up j) (x j) False)) ∨
      |x' j - (x j + α * p j)| ≤ d j) :
    |r' - sh| ≤ |r - sh| + α * |∑ j, a j * p j| + (∑ j, |a j|) * α * τ + ∑ j, |a j| * d j + E + E' := by
  have h := clamp_reread a x x' p d lo up (β := β) (sh := ∑ j, a j * x j - β) hα hτ hmove
  rw [sub_self, abs_zero, zero_add] at h
  have e : r' - sh = (r - sh) + (r' - (∑ j, a j * x' j - β)) - (r - (∑ j, a j * x j - β)) +
      ((∑ j, a j * x' j - β) - (∑ j, a j * x j - β)) := by ring
  rw [e]
  have t1 := abs_add_le ((r - sh) + (r' - (∑ j, a j * x' j - β)) - (r - (∑ j, a j * x j - β)))
    ((∑ j, a j * x' j - β) - (∑ j, a j * x j - β))
  have t2 := abs_sub ((r - sh) + (r' - (∑ j, a j * x' j - β))) (r - (∑ j, a j * x j - β))
  have t3 := abs_add_le (r - sh) (r' - (∑ j, a j * x' j - β))
  linarith

end Reread

/-- An instance of a re-read, nondegenerate in the clamp's term and degenerate in the others: the
solve error, the prior drift and the rounding are zero. Coordinate 0 is basic at its lower bound 0
with the ignored element `−1e-11`, coordinate 1 is `q`, moving at rate 1 for a length 5; the working
row is `(1, 1e-11)`. The clamp holds coordinate 0, and the shift changes
by exactly `5e-11`: the clamp's term alone, within its stated bound `‖a‖₁·α·τ`. -/
theorem reread_instance :
    let a : Fin 2 → ℝ := ![1, 1e-11]
    let p : Fin 2 → ℝ := ![-1e-11, 1]
    let x : Fin 2 → ℝ := ![0, 0]
    let x' : Fin 2 → ℝ := ![0, 5]
    x' 0 = max (x 0 + 5 * p 0) 0 ∧ x' 1 = x 1 + 5 * p 1 ∧ |p 0| < 3.7e-11 ∧
      ∑ j, a j * p j = 0 ∧ (∑ j, a j * x' j - 0) - 0 = 5e-11 ∧
      (5e-11 : ℝ) ≤ (∑ j, |a j|) * 5 * 3.7e-11 := by
  norm_num [Fin.sum_univ_two, abs_of_pos, abs_of_neg]

/-- **A row whose only entry is the clamped coordinate shows no residual.** The clamp returns the
coordinate to the value it had, so the re-read changes the shift by the drift already present and
nothing else: the clamp's term and the direction's residual on the row cancel. A test of the re-read
needs a second moving coordinate in the row. -/
theorem reread_single_entry {ι : Type*} [Fintype ι] (a x x' : ι → ℝ) (β sh : ℝ) (j : ι)
    (ha : ∀ k, k ≠ j → a k = 0) (hx : x' j = x j) :
    (∑ k, a k * x' k - β) - sh = ∑ k, a k * x k - β - sh := by
  have : ∑ k, a k * x' k = ∑ k, a k * x k := by
    refine Finset.sum_congr rfl fun k _ => ?_
    by_cases hk : k = j
    · rw [hk, hx]
    · rw [ha k hk]; ring
  rw [this]

/-- **LOGICAL COUNTERMODEL** for reading `d j` as the rounding of the product and the sum only. One
coordinate, a passing element `p = −10⁷`, `x = 10⁷`, held lower bound 0, and a step length `1 + 2⁻⁵³`
whose error is the rounding of a quotient. The unclamped value is computed exactly (`d = 0`), the
clamp returns 0, and the deviation `10⁷·2⁻⁵³` exceeds `α·τ` at `τ = 3.7e-11`. The numbers are reals
chosen to separate the two readings, not a trace of a binary64 run. -/
theorem rounding_only_insufficient :
    let x : ℝ := 10 ^ 7
    let p : ℝ := -10 ^ 7
    let α : ℝ := 1 + (1 / 2) ^ 53
    0 ≤ x ∧ (3.7e-11 : ℝ) ≤ |p| ∧ α * 3.7e-11 < |max (x + α * p) 0 - (x + α * p)| := by
  refine ⟨by norm_num, by norm_num, ?_⟩
  rw [max_eq_right (by norm_num)]
  norm_num [abs_of_pos]

/-- The clamp's term against the read tolerance. -/
theorem clamp_term_relative {a₁ α τ ftol X δr : ℝ} (hα : 0 ≤ α) (hτ : 0 ≤ τ) (hf : 0 < ftol)
    (hX : 0 < X) (hδ : ftol * a₁ * X ≤ δr) :
    a₁ * α * τ ≤ τ / ftol * (α / X) * δr := by
  calc a₁ * α * τ = τ / ftol * (α / X) * (ftol * a₁ * X) := by field_simp
    _ ≤ τ / ftol * (α / X) * δr := mul_le_mul_of_nonneg_left hδ (by positivity)

/-- The constant: `3.7·10⁻¹¹/10⁻⁹ = 0.037`. -/
theorem tau_over_ftol : (3.7e-11 : ℝ) / 1e-9 = 0.037 := by norm_num

/-- `ε^{2/3}` with `ε = 2⁻⁵²`, given by its cube, is below `3.7·10⁻¹¹`; so `0.037` is an upper bound
for the ratio at the exact default as well. -/
theorem tau_default_lt {τ : ℝ} (h : τ ^ 3 = ((1 / 2 : ℝ) ^ 52) ^ 2) : τ < 3.7e-11 := by
  by_contra hle
  push Not at hle
  have := pow_le_pow_left₀ (by norm_num) hle 3
  rw [h] at this
  norm_num at this

end Phase1RT

end QpKernelProofs
