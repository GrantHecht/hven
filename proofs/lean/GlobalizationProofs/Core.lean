import Mathlib

/-!
# The acceptance core of a switching line search, with the strategy as a parameter

Abstract model of the inner loop of a switching line-search method for constrained optimization:
Wächter & Biegler, "Line search filter methods for nonlinear programming: motivation and global
convergence", SIAM J. Optim. 16(1), 2005 (cited **W&B05**), Algorithm I (section 2.4); and
Kiessling, Leyffer & Vanaret, "A unified funnel restoration SQP algorithm", arXiv:2409.09208v1,
2024 (cited **KLV24**), Algorithms 2 and 4.

Both papers share one skeleton. A trial step size `α` is accepted if the trial point is admissible
to the strategy's state ("acceptable to the filter" / "inside the funnel") and EITHER the switching
condition holds and the Armijo condition holds (an f-type step: the state is not changed) OR the
switching condition fails and a strategy-specific sufficient-progress test holds (an h-type step:
the state is updated). When no step size is accepted, the method invokes a feasibility-restoration
phase whose result satisfies the h-type postcondition and updates the state.

What is abstracted away (one line each; every definition below repeats what it simplifies):
* No points or linear algebra: a point type `X` is arbitrary; the problem is seen only through the
  measures `(θ, φ)` of a point, the trial-point map `x ↦ x + α d(x)` and the model value `m(α)`
  paired with it (linear for W&B05, quadratic for KLV24: see `LSData`).
* No floating point: all quantities are exact real numbers, and every comparison is exact. hven
  computes in IEEE double precision with finiteness screens, overflow behaviour and, in places,
  tolerance-scaled comparisons; none of that is modelled. It matters most at exact boundaries
  (the filter's open/closed corner, `h = τ` funnel membership).
* The reference relation `RefStep` OVER-approximates the published algorithms: it does not enforce
  the backtracking order or a minimum step size, so every theorem proved for all `RefStep` runs
  holds a fortiori for the published algorithms' runs.

The strategy interface `Strategy` is general (not tied to an interior-point method or to hven's
constants), so the same core serves an SQP driver.
-/

namespace GlobalizationProofs

/-- Progress measures of one point: infeasibility `θ ≥ 0` (W&B05 θ(x), section 2; KLV24 h(x),
section 2.4.1) and the merit objective `φ` (W&B05 f(x); φ_μ in the barrier setting, W&B05 section
4.3). Simplified: a measure pair only, the point itself is not represented. -/
structure Meas where
  θ : ℝ
  φ : ℝ
  θ_nonneg : 0 ≤ θ

/-- The `(θ, φ)` pair of a measure, as a point of the plane in which filters live (W&B05 (12)). -/
def Meas.pair (m : Meas) : ℝ × ℝ := (m.θ, m.φ)

/-- Problem and search-direction data as the acceptance core sees them. `meas x` gives the measures
of `x`; `trial x α` is the trial point (`x + α d(x)` in a line search, W&B05 (5), KLV24
Algorithm 4); `model x α` is the MODEL VALUE `m_k(α)` paired with that trial: the model's
predicted change of the merit objective, negative for a predicted decrease. The SAME value feeds
the switching condition and the Armijo condition (`FStep`, `HStep`).
* W&B05 (10) is LINEAR, `m_k(α) = α g_kᵀd_k`: `LSData.Linear D s` with `s x = g(x)ᵀd(x)`
  (`LSData.ofSlope` builds such data). hven's IPM `dirderiv` model is of this form.
* KLV24 (5b)/(6b) is QUADRATIC: `m_k(α) = −Δm_f(αd) = α ∇fᵀd + (α²/2) dᵀW d`
  (`LSData.Quadratic D g q`). hven SQP's `predicted_decrease` (`sqp_solver.cpp:1218-1226`, fed to
  the funnel as `pred_df` at `sqp_solver.cpp:11411-11416`; both @ f651ed1f8 [ANCHOR-DRIFT
  2026-12-14: re-anchored from a1bcf9a30 `:1219-1227`, `:11196-11201`; cited lines unchanged]) is
  `−m` for the step it judges.
* `α` is the trial PARAMETER. The reference relation `RefStep` quantifies over every `α > 0`, so
  only the pairing of `trial x α` with `model x α` matters; a trust-region trial family (hven SQP
  judges the full step `p(Δ)` of a radius-limited QP) is covered by reading `α` as an index of the
  family, provided `model x α` is the prediction for `trial x α`. The W&B05 (9) switching form
  reads `α` itself (through `α^{1−s_f}`), the KLV24 (10) form does not.
Simplified: the direction(s) and the model are fixed functions of the point; how they are
computed (W&B05 (3), KLV24 Algorithm 5) is not modelled. -/
structure LSData (X : Type) where
  meas : X → Meas
  trial : X → ℝ → X
  model : X → ℝ → ℝ

/-- The model is LINEAR in the step parameter with slope `s` (W&B05 (10): `s = g_kᵀd_k`). The
results that read the slope (`wb_cert` and everything built on it, the filter `α_min`) take this
as a hypothesis. -/
def LSData.Linear {X : Type} (D : LSData X) (s : X → ℝ) : Prop := ∀ x α, D.model x α = α * s x

/-- The model is KLV24's quadratic (5b)/(6b) along `αd`: `m(α) = α g + (α²/2) q` with
`g = ∇fᵀd` and `q = dᵀW d`. Nothing in the funnel convergence layer needs this form: it needs only
that switching and Armijo read the same model value (`klv_cert`). -/
def LSData.Quadratic {X : Type} (D : LSData X) (g q : X → ℝ) : Prop :=
  ∀ x α, D.model x α = α * g x + α ^ 2 / 2 * q x

/-- Line-search data with the linear model of slope `s`. -/
def LSData.ofSlope {X : Type} (meas : X → Meas) (trial : X → ℝ → X) (s : X → ℝ) : LSData X :=
  ⟨meas, trial, fun x α => α * s x⟩

theorem LSData.ofSlope_linear {X : Type} (meas : X → Meas) (trial : X → ℝ → X) (s : X → ℝ) :
    (LSData.ofSlope meas trial s).Linear s := fun _ _ => rfl

/-- An acceptance strategy (the "globalization strategy" ingredient of KLV24 section 2.1). `S` is
its state: a filter (a set of forbidden pairs) or a funnel width.
* `member s m`: `m` is admissible to state `s` (W&B05 (12); KLV24 (8)).
* `switching cur m α`: the switching condition at current measures `cur` for model value
  `m = m_k(α)` (W&B05 (9); KLV24 (10)).
* `hProgress s cur t`: the h-type sufficient-progress test for trial `t` (W&B05 (8); KLV24 (12)).
* `hUpdate s cur t`: the state after an accepted h-type step or a restoration (W&B05 (13);
  KLV24 (13)).
* `le s s'`: `s'` is at least as restrictive as `s` (filter inclusion; funnel width decrease).
Simplified: the Armijo test (W&B05 (11); KLV24 (11)) is shared and lives outside the interface. -/
structure Strategy (S : Type) where
  member : S → Meas → Prop
  switching : Meas → ℝ → ℝ → Prop
  hProgress : S → Meas → Meas → Prop
  hUpdate : S → Meas → Meas → S
  le : S → S → Prop

/-- The laws an acceptance strategy must satisfy for the invariant theorem `T1`: `le` is a preorder,
admissibility only shrinks along `le`, and an h-type update (from an admissible current point, for
an admissible trial passing the progress test) tightens the state and keeps the trial admissible.
This last law is the abstract content of W&B05 Algorithm I step 6's note ("steps 4.3 and 4.4.2
ensure that (θ(x_{k+1}), f(x_{k+1})) ∉ F_{k+1}") and of KLV24's "all iterates stay within the
funnel whose width is monotonically non-increasing" (section 2.4.2). -/
structure Strategy.Lawful {S : Type} (σ : Strategy S) : Prop where
  le_refl : ∀ s, σ.le s s
  le_trans : ∀ a b c, σ.le a b → σ.le b c → σ.le a c
  member_anti : ∀ s s' m, σ.le s s' → σ.member s' m → σ.member s m
  update_le : ∀ s cur t, σ.member s cur → σ.member s t → σ.hProgress s cur t →
    σ.le s (σ.hUpdate s cur t)
  update_member : ∀ s cur t, σ.member s cur → σ.member s t → σ.hProgress s cur t →
    σ.member (σ.hUpdate s cur t) t

/-- The Armijo condition W&B05 (11) / KLV24 (11): `φ(trial) ≤ φ(current) + η m_k(α)` with the
model value `m` (negative for a descent step). -/
def armijo (η : ℝ) (cur t : Meas) (m : ℝ) : Prop := t.φ ≤ cur.φ + η * m

/-- Algorithm state between iterations: the current point and the strategy state. -/
structure St (X S : Type) where
  x : X
  s : S

section Steps

variable {X S : Type} (σ : Strategy S) (η : ℝ) (D : LSData X)

/-- Measures of the current point of a state. -/
def curM (st : St X S) : Meas := D.meas st.x

/-- Measures of the trial point at step size `α`. -/
def trialM (st : St X S) (α : ℝ) : Meas := D.meas (D.trial st.x α)

/-- An f-type acceptance at `α` (W&B05 Algorithm I steps 4.3 + 4.4.1; KLV24 Algorithm 2, f-type
branch): admissible, switching holds, Armijo holds. -/
def FStep (st : St X S) (α : ℝ) : Prop :=
  σ.member st.s (trialM D st α) ∧ σ.switching (curM D st) (D.model st.x α) α ∧
    armijo η (curM D st) (trialM D st α) (D.model st.x α)

/-- An h-type acceptance at `α` (W&B05 Algorithm I steps 4.3 + 4.4.2; KLV24 Algorithm 2, h-type
branch): admissible, switching fails, the sufficient-progress test holds. -/
def HStep (st : St X S) (α : ℝ) : Prop :=
  σ.member st.s (trialM D st α) ∧ ¬ σ.switching (curM D st) (D.model st.x α) α ∧
    σ.hProgress st.s (curM D st) (trialM D st α)

/-- The trial at `α` is accepted by the strategy (either type). -/
def Acceptable (st : St X S) (α : ℝ) : Prop := FStep σ η D st α ∨ HStep σ D st α

/-- One iteration of the REFERENCE algorithm (W&B05 Algorithm I; KLV24 Algorithm 4 with
Algorithm 2), over-approximated: any accepted `α > 0` may be taken (the backtracking order and
`α_min` are not enforced, which only enlarges the relation).
* `f`: an f-type step; the state is unchanged (W&B05 step 6, "otherwise leave the filter
  unchanged"; KLV24 "the funnel width is not updated").
* `h`: an h-type step; the state is updated (W&B05 step 6 / (13); KLV24 (13)).
* `restore`: the feasibility-restoration oracle (W&B05 step 8; KLV24 Algorithm 2's exit from the
  restoration phase) returns ANY point `y` with the stated postcondition — admissible and passing
  the h-type progress test — and the state is updated as for an h-type step. The precondition
  `0 < θ` records W&B05 Remark 1: α_min (18) is positive only when θ(x_k) > 0, so step 8 is
  reached only then. Simplified: KLV24's exit test `h ≤ β min(τ, h(x_resto))` is stronger than the
  postcondition used here; the restoration phase's own iterations are not modelled. The state
  update on exit is the strategy's ordinary `hUpdate`. hven's IPM funnel instead restores the
  stashed width and applies the Eq. (13) re-base on exit
  (`FunnelAcceptance::notify_switch_to_optimality`, `src/ipm/ipm_solver_globalization.cpp:2007-2028`
  @ f651ed1f8 [ANCHOR-DRIFT 2026-12-14: re-anchored from a1bcf9a30 `:2011-2032`; cited lines
  unchanged])
  while its ordinary h-type update is the max form; with the max-form strategy this constructor
  therefore does not transcribe hven's IPM exit. Both forms keep membership and contract under
  the coded exit gate (`klvExit`, `ipmExit` for the re-base; `max_contract` for the max form), so
  the feasibility conclusions are unaffected, but the transition is not the code's. -/
inductive RefStep : St X S → St X S → Prop
  | f (st : St X S) (α : ℝ) (hα : 0 < α) (h : FStep σ η D st α) :
      RefStep st ⟨D.trial st.x α, st.s⟩
  | h (st : St X S) (α : ℝ) (hα : 0 < α) (h : HStep σ D st α) :
      RefStep st ⟨D.trial st.x α, σ.hUpdate st.s (curM D st) (trialM D st α)⟩
  | restore (st : St X S) (y : X) (hθ : 0 < (curM D st).θ) (hm : σ.member st.s (D.meas y))
      (hp : σ.hProgress st.s (curM D st) (D.meas y)) :
      RefStep st ⟨y, σ.hUpdate st.s (curM D st) (D.meas y)⟩

/-- One iteration of a CAPPED line search with a fallback rule `Fb` (hven's structure:
`BacktrackingLineSearch::generic_line_search`, src/ipm/ipm_solver_globalization.cpp). Trials are
`α_j = r^j` for `j < N` (`N = max_line_search_backtracks`, `r = 1/backtrack_divisor`); the first
accepted rung is taken; if every rung is rejected, the fallback relation `Fb` decides the next
state. hven's default fallback is `commitFb`; a repair is any other `Fb` (see `T3`).
Simplified: un-evaluable trials (which hven also rejects) and the θ_min/θ_max gates are meant to
be part of the strategy's `switching`/`member` predicates, not separate constructors. The FILTER
strategy's `F_0` carries the θ_max ceiling; the FUNNEL strategy's `member` is `h ≤ τ` only, while
hven's IPM checks a shared θ_max ceiling BEFORE funnel membership
(`src/ipm/ipm_solver_globalization.cpp:1829-1850` @ f651ed1f8 [ANCHOR-DRIFT 2026-12-14:
re-anchored from a1bcf9a30 `:1833-1854`; cited lines unchanged]). That ceiling is redundant while the funnel
invariant holds (`τ ≤ τ_0` and the θ_max derived from θ_0), but not after an untested commit and a
max-form re-widening (`F2_run`); the funnel model omits it. -/
inductive CapStep (N : ℕ) (r : ℝ) (Fb : St X S → St X S → Prop) : St X S → St X S → Prop
  | f (st : St X S) (j : ℕ) (hj : j < N) (hfirst : ∀ i < j, ¬ Acceptable σ η D st (r ^ i))
      (h : FStep σ η D st (r ^ j)) : CapStep N r Fb st ⟨D.trial st.x (r ^ j), st.s⟩
  | h (st : St X S) (j : ℕ) (hj : j < N) (hfirst : ∀ i < j, ¬ Acceptable σ η D st (r ^ i))
      (h : HStep σ D st (r ^ j)) :
      CapStep N r Fb st ⟨D.trial st.x (r ^ j), σ.hUpdate st.s (curM D st) (trialM D st (r ^ j))⟩
  | fallback (st st' : St X S) (hrej : ∀ j < N, ¬ Acceptable σ η D st (r ^ j))
      (hfb : Fb st st') : CapStep N r Fb st st'

/-- hven's default fallback (audit entry 29; code: the loop returns `alpha = r^N`, NoopRecovery
answers `kAcceptAsIs`, `XSL += alpha * DXSL` commits): move to the trial point at the next,
UNTESTED rung `r^N` and leave the strategy state unchanged. -/
def commitFb (N : ℕ) (r : ℝ) (st st' : St X S) : Prop :=
  st' = ⟨D.trial st.x (r ^ N), st.s⟩

end Steps

/-- A run of a step relation: a sequence of states each related to the next. -/
def IsRun {T : Type} (R : T → T → Prop) (seq : ℕ → T) : Prop := ∀ k, R (seq k) (seq (k + 1))

section Invariant

variable {X S : Type} {σ : Strategy S} {η : ℝ} {D : LSData X}

/-- **T1 (one step).** A reference step from a state whose current point is admissible leads to a
state whose current point is admissible, and the strategy state only tightens. This is the
abstract form of W&B05 Remark 3 ("(θ(x_k), f(x_k)) ∉ F_k for all k") with "F_k ⊆ F_{k+1}"
(section 2.2), and of KLV24's funnel invariant (section 2.4.2). -/
theorem refStep_preserves (hL : σ.Lawful) {st st' : St X S}
    (hv : σ.member st.s (curM D st)) (h : RefStep σ η D st st') :
    σ.member st'.s (curM D st') ∧ σ.le st.s st'.s := by
  cases h with
  | f α _ hf => exact ⟨hf.1, hL.le_refl _⟩
  | h α _ hh => exact ⟨hL.update_member _ _ _ hv hh.1 hh.2.2, hL.update_le _ _ _ hv hh.1 hh.2.2⟩
  | restore y _ hm hp => exact ⟨hL.update_member _ _ _ hv hm hp, hL.update_le _ _ _ hv hm hp⟩

/-- **T1 (runs).** Along every run of the reference relation that starts at an admissible state,
every iterate is admissible to the current strategy state, and the state only tightens: for
`j ≤ k`, `le (seq j).s (seq k).s`. -/
theorem refRun_invariant (hL : σ.Lawful) {seq : ℕ → St X S} (hrun : IsRun (RefStep σ η D) seq)
    (h0 : σ.member (seq 0).s (curM D (seq 0))) :
    ∀ k, σ.member (seq k).s (curM D (seq k)) ∧ ∀ j ≤ k, σ.le (seq j).s (seq k).s := by
  intro k
  induction k with
  | zero =>
    refine ⟨h0, fun j hj => ?_⟩
    rw [Nat.le_zero.mp hj]; exact hL.le_refl _
  | succ n ih =>
    obtain ⟨hm, hle⟩ := refStep_preserves hL ih.1 (hrun n)
    refine ⟨hm, fun j hj => ?_⟩
    rcases Nat.lt_or_ge j (n + 1) with hlt | hge
    · exact hL.le_trans _ _ _ (ih.2 j (Nat.lt_succ_iff.mp hlt)) hle
    · rw [le_antisymm hj hge]; exact hL.le_refl _

/-- **The step-6 dichotomy** used in W&B05 Lemma 5's proof ("k ∉ A ⇒ (9) and (11) hold for α_k")
and KLV24 Theorem 1 ((16)/(17)): every reference step either leaves the state unchanged and
certifies switching + Armijo at the accepted step size, or updates the state by `hUpdate` and
certifies the h-type progress test. -/
theorem refStep_dichotomy {st st' : St X S} (h : RefStep σ η D st st') :
    (st'.s = st.s ∧ ∃ α, 0 < α ∧ st'.x = D.trial st.x α ∧
        σ.switching (curM D st) (D.model st.x α) α ∧
        armijo η (curM D st) (curM D st') (D.model st.x α)) ∨
    (st'.s = σ.hUpdate st.s (curM D st) (curM D st') ∧
        σ.hProgress st.s (curM D st) (curM D st')) := by
  cases h with
  | f α hα hf => exact Or.inl ⟨rfl, α, hα, rfl, hf.2.1, hf.2.2⟩
  | h α _ hh => exact Or.inr ⟨rfl, hh.2.2⟩
  | restore y _ _ hp => exact Or.inr ⟨rfl, hp⟩

end Invariant

section Repair

variable {X S : Type} {σ : Strategy S} {η : ℝ} {D : LSData X}

/-- **T3 / F3 specification.** A fallback rule is SOUND if each of its transitions is a transition
of the reference algorithm (in practice: the restoration oracle, `RefStep.restore`) or leaves the
state unchanged (stop, or hand control to an outer loop — e.g. a barrier-parameter update — without
moving the iterate). -/
def FallbackSound (σ : Strategy S) (η : ℝ) (D : LSData X) (Fb : St X S → St X S → Prop) : Prop :=
  ∀ st st', Fb st st' → RefStep σ η D st st' ∨ st' = st

/-- **T3 (reduction).** With rungs `r^j > 0` and a sound fallback, every capped step is a reference
step or a stay. Hence every conclusion proved for reference runs holds for the capped method's
runs once stays are removed (`T3` below), whatever the cap `N`. -/
theorem capStep_ref_or_stay {N : ℕ} {r : ℝ} (hr : 0 < r) {Fb : St X S → St X S → Prop}
    (hFb : FallbackSound σ η D Fb) {st st' : St X S} (h : CapStep σ η D N r Fb st st') :
    RefStep σ η D st st' ∨ st' = st := by
  cases h with
  | f j _ _ hf => exact Or.inl (RefStep.f _ _ (pow_pos hr j) hf)
  | h j _ _ hh => exact Or.inl (RefStep.h _ _ (pow_pos hr j) hh)
  | fallback _ _ hfb => exact hFb _ _ hfb

/-- **T3 / F3 (invariant restored).** Under a lawful strategy and a sound fallback, every run of
the capped method from an admissible state keeps every iterate admissible and the state
monotonically tighter — the T1 invariant — for every cap `N`. -/
theorem capRun_invariant (hL : σ.Lawful) {N : ℕ} {r : ℝ} (hr : 0 < r)
    {Fb : St X S → St X S → Prop} (hFb : FallbackSound σ η D Fb) {seq : ℕ → St X S}
    (hrun : IsRun (CapStep σ η D N r Fb) seq) (h0 : σ.member (seq 0).s (curM D (seq 0))) :
    ∀ k, σ.member (seq k).s (curM D (seq k)) ∧ ∀ j ≤ k, σ.le (seq j).s (seq k).s := by
  intro k
  induction k with
  | zero =>
    refine ⟨h0, fun j hj => ?_⟩
    rw [Nat.le_zero.mp hj]; exact hL.le_refl _
  | succ n ih =>
    have hstep : σ.member (seq (n + 1)).s (curM D (seq (n + 1))) ∧ σ.le (seq n).s (seq (n + 1)).s := by
      rcases capStep_ref_or_stay hr hFb (hrun n) with hR | hS
      · exact refStep_preserves hL ih.1 hR
      · rw [hS]; exact ⟨ih.1, hL.le_refl _⟩
    refine ⟨hstep.1, fun j hj => ?_⟩
    rcases Nat.lt_or_ge j (n + 1) with hlt | hge
    · exact hL.le_trans _ _ _ (ih.2 j (Nat.lt_succ_iff.mp hlt)) hstep.2
    · rw [le_antisymm hj hge]; exact hL.le_refl _

/-- The restoration oracle is a sound fallback (W&B05 step 8; KLV24 Algorithm 4's switch to the
restoration phase when `α < α_min`). -/
theorem restoreFb_sound :
    FallbackSound σ η D (fun st st' => ∃ y, 0 < (curM D st).θ ∧ σ.member st.s (D.meas y) ∧
      σ.hProgress st.s (curM D st) (D.meas y) ∧ st' = ⟨y, σ.hUpdate st.s (curM D st) (D.meas y)⟩) := by
  rintro st st' ⟨y, hθ, hm, hp, rfl⟩
  exact Or.inl (RefStep.restore st y hθ hm hp)

/-- Staying put (stop, or return control to an outer loop without moving) is a sound fallback. -/
theorem stayFb_sound : FallbackSound σ η D (fun st st' => st' = st) :=
  fun _ _ h => Or.inr h

end Repair

end GlobalizationProofs
