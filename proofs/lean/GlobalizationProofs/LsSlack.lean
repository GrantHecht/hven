import GlobalizationProofs.Funnel
import GlobalizationProofs.Filter

/-!
# The round-off slack in the f-type (Armijo) test of a switching line search

Wächter & Biegler 2006, section 3.10, relax the Armijo test (20) by `10 ε |φ(x_k)|` (quoted from
the comment at `roundoff_le`, `switching_acceptance.h` @ 22b0d355d; UNVERIFIED-AGAINST-SOURCE). The
other modules of this library read (20) without the slack. This module states what the slack takes
away, and a rule that gives it back.

**Notation.** `F k` is the COMPUTED objective at iterate `k`, `f k` the true value,
`|F k - f k| ≤ E`; `m k ≥ 0` is the decrease the model predicts for the accepted step
(`m = -α ∇φᵀd`), `δ k ≥ 0` the slack, `η` the Armijo constant, `e k` the debt of the carried rule.
The tests are over exact reals; the only rounding modelled is the error of the values. It is
assumed that the value tested at a trial is the value used as "current" at the next iterate.

* `slackAccept`: the rule with the slack granted at every step.
* `carryAccept`, `debtNext`: the carried rule; it is not in the code at 22b0d355d. The slack is
  granted once per stretch and not once per step (what was used is carried as a debt), and only
  when the promised decrease is at most `κ δ`. This limits the loss of a stretch, not the number of
  its steps: for a small `η` steps without decrease end only after very many (`carry_null_steps`).

**Scope.** Consecutive f-type accepts at one barrier parameter. Not modelled: the rounding of the
tests themselves, h-type steps between f-type steps, second-order corrections, steps taken without
a test, a change of the measured objective between test and commit, the gate `θ ≤ θ_min` of (19).

Every counterexample names its class. RULE-LEVEL: the stated rule does it, in exact arithmetic; no
execution of the solver is claimed. The example of the cycle is degenerate: one variable, no
constraint, no bound, so `θ = 0` at every iterate. No cycle with `θ > 0` is given.
-/

namespace GlobalizationProofs

namespace LsSlack

open Filter Topology Finset

/-! ## The two rules -/

/-- (20) with the slack `δ`: `φ_t - φ - δ ≤ -η m`, `m` the predicted decrease. -/
def slackAccept (η δ F Ft m : ℝ) : Prop := Ft - F + η * m ≤ δ

/-- What a trial would owe: its shortfall against the exact Armijo test plus the old debt. -/
def owed (η F Ft m e : ℝ) : ℝ := Ft - F + η * m + e

/-- The carried rule. A trial whose promise `m` exceeds `κ δ` must pass the exact test and pay the
debt; any other trial may owe at most `δ`. -/
noncomputable def carryAccept (η κ δ F Ft m e : ℝ) : Prop :=
  owed η F Ft m e ≤ if m ≤ κ * δ then δ else 0

/-- The debt after an accept. -/
noncomputable def debtNext (η F Ft m e : ℝ) : ℝ := max 0 (owed η F Ft m e)

/-- An infinite stretch of f-type accepts under the slack granted at every step. -/
def SlackRun (η : ℝ) (δ F m : ℕ → ℝ) : Prop :=
  ∀ k, slackAccept η (δ k) (F k) (F (k + 1)) (m k)

/-- An infinite stretch of f-type accepts under the carried rule, from debt zero. -/
structure CarryRun (η κ : ℝ) (δ F m e : ℕ → ℝ) : Prop where
  start : e 0 = 0
  acc : ∀ k, carryAccept η κ (δ k) (F k) (F (k + 1)) (m k) (e k)
  next : ∀ k, e (k + 1) = debtNext η (F k) (F (k + 1)) (m k) (e k)

/-! ## What remains true with the slack granted at every step -/

/-- The total decrease holds up to the SUM of the slacks. -/
theorem slack_total {η : ℝ} {δ F m : ℕ → ℝ} (h : SlackRun η δ F m) (K : ℕ) :
    F K + η * ∑ k ∈ range K, m k ≤ F 0 + ∑ k ∈ range K, δ k := by
  induction K with
  | zero => simp
  | succ K ih =>
    have := h K
    unfold slackAccept at this
    rw [sum_range_succ, sum_range_succ, mul_add]
    linarith

/-- A step decreases the computed objective when `η m` exceeds the slack. -/
theorem slack_decrease {η δ F Ft m : ℝ} (h : slackAccept η δ F Ft m) (hm : δ < η * m) :
    Ft < F := by
  unfold slackAccept at h; linarith

/-- With slacks at most `Δ` and `F` bounded below, `η m k` returns below `Δ + ε` infinitely often.
With no slack the same argument gives the limit 0; here nothing below `Δ` is obtained. -/
theorem slack_liminf {η Δ L : ℝ} {δ F m : ℕ → ℝ} (h : SlackRun η δ F m) (hδ : ∀ k, δ k ≤ Δ)
    (hL : ∀ k, L ≤ F k) {ε : ℝ} (hε : 0 < ε) (N : ℕ) : ∃ k ≥ N, η * m k < Δ + ε := by
  by_contra hc
  push Not at hc
  have key : ∀ n : ℕ, F (N + n) ≤ F N - n * ε := by
    intro n
    induction n with
    | zero => simp
    | succ n ih =>
      have h1 := h (N + n)
      unfold slackAccept at h1
      have h2 := hc (N + n) (Nat.le_add_right _ _)
      have h3 := hδ (N + n)
      rw [show N + (n + 1) = N + n + 1 by ring]
      push_cast
      linarith
  obtain ⟨n, hn⟩ := exists_nat_gt ((F N - L) / ε)
  rw [div_lt_iff₀ hε] at hn
  linarith [key n, hL (N + n)]

/-- **RULE-LEVEL.** The sum in `slack_total` is attained: the objective can RISE by `δ - η m` at
every accept, without bound when `η m < δ`. -/
theorem slack_drift (η δ m : ℝ) :
    SlackRun η (fun _ => δ) (fun k => k * (δ - η * m)) (fun _ => m) := by
  intro k
  unfold slackAccept
  push_cast
  linarith

/-! ## The cycle

`φ(t) = off + 10⁻³ (23 t² - 5 t⁴ + t⁶)`, without constraints (`θ = 0`), Newton direction. -/

noncomputable def phi (off t : ℝ) : ℝ := off + (23 * t ^ 2 - 5 * t ^ 4 + t ^ 6) / 1000

noncomputable def dphi (t : ℝ) : ℝ := (46 * t - 20 * t ^ 3 + 6 * t ^ 5) / 1000

noncomputable def ddphi (t : ℝ) : ℝ := (46 - 60 * t ^ 2 + 30 * t ^ 4) / 1000

theorem phi_deriv (off t : ℝ) : HasDerivAt (phi off) (dphi t) t := by
  have h := ((((hasDerivAt_pow 2 t).const_mul 23).sub ((hasDerivAt_pow 4 t).const_mul 5)).add
    (hasDerivAt_pow 6 t)).div_const 1000 |>.const_add off
  refine h.congr_deriv ?_
  unfold dphi; push_cast; ring

theorem dphi_deriv (t : ℝ) : HasDerivAt dphi (ddphi t) t := by
  have h := ((((hasDerivAt_id t).const_mul 46).sub ((hasDerivAt_pow 3 t).const_mul 20)).add
    ((hasDerivAt_pow 5 t).const_mul 6)).div_const 1000
  refine h.congr_deriv ?_
  unfold ddphi; push_cast; ring

/-- The second derivative is at least `16/1000`: the example is strongly convex. -/
theorem ddphi_ge (t : ℝ) : 16 / 1000 ≤ ddphi t := by
  unfold ddphi; nlinarith [sq_nonneg (t ^ 2 - 1)]

/-- The Newton direction. -/
noncomputable def newton (t : ℝ) : ℝ := -dphi t / ddphi t

/-- The example as line-search data: `θ = 0`, trial `t + α d`, linear model `α φ'(t) d`. -/
noncomputable def exLS (off : ℝ) : LSData ℝ where
  meas t := ⟨0, phi off t, le_rfl⟩
  trial t α := t + α * newton t
  model t α := α * (dphi t * newton t)

/-- An f-type accept with an arbitrary test `A cur trial model` in the place of (20): the filter
or funnel test, the switching condition, `A`. Left out against the code: the gate `θ ≤ θ_min` of
(19), which holds in the example (`θ = 0`), and the rounding of the tests. -/
def FStepA {X S : Type} (σ : Strategy S) (A : Meas → Meas → ℝ → Prop) (D : LSData X)
    (st : St X S) (α : ℝ) : Prop :=
  σ.member st.s (trialM D st α) ∧ σ.switching (curM D st) (D.model st.x α) α ∧
    A (curM D st) (trialM D st α) (D.model st.x α)

/-- With the exact test, `FStepA` is the `FStep` of the core. -/
theorem fStepA_armijo {X S : Type} (σ : Strategy S) (η : ℝ) (D : LSData X) (st : St X S) (α : ℝ) :
    FStepA σ (armijo η) D st α ↔ FStep σ η D st α := Iff.rfl

/-- (20) with a slack that may depend on the current measures and on the model value (`m ≤ 0` for
descent). With `eps10` it is the test `armijo_holds` of the code under the round-off relaxation, in
exact arithmetic: `(φ_t - φ_k) - (-η m_f) ≤ 10 ε |φ_k|` with `m_f = -m`. -/
def slackArmijo (η : ℝ) (δ : Meas → ℝ → ℝ) (cur t : Meas) (m : ℝ) : Prop :=
  t.φ ≤ cur.φ + η * m + δ cur m

/-- The slack of the published method in double precision, `10 · 2⁻⁵² |φ(x_k)|`. -/
noncomputable def eps10 (cur : Meas) : ℝ := 10 / 2 ^ 52 * |cur.φ|

/-- What a run of the example does: full steps for ever between `t = 1` and `t = -1`, every one an
f-type accept, the state updated by `upd`, the objective constant, the slope `-64/1000`. -/
structure Cycles {S : Type} (σ : Strategy S) (A : Meas → Meas → ℝ → Prop)
    (upd : S → Meas → Meas → S) (off : ℝ) (seq : ℕ → St ℝ S) : Prop where
  step : ∀ k, FStepA σ A (exLS off) (seq k) 1 ∧
    seq (k + 1) = ⟨(exLS off).trial (seq k).x 1,
      upd (seq k).s (curM (exLS off) (seq k)) (trialM (exLS off) (seq k) 1)⟩
  moves : ∀ k, (seq k).x = (-1) ^ k
  const : ∀ k, (curM (exLS off) (seq k)).φ = off + 19 / 1000
  grad : ∀ k, |dphi (seq k).x| = 32 / 1000
  slope : ∀ k α, (exLS off).model (seq k).x α = α * (-(64 / 1000))

private theorem ex_at {x : ℝ} (hx : x = 1 ∨ x = -1) (off : ℝ) :
    newton x = -2 * x ∧ phi off x = off + 19 / 1000 ∧ |dphi x| = 32 / 1000 ∧
      dphi x * newton x = -(64 / 1000) := by
  rcases hx with rfl | rfl <;> refine ⟨?_, ?_, ?_, ?_⟩ <;>
    norm_num [newton, phi, dphi, ddphi, abs_of_pos, abs_of_neg]

/-- The cycle for any strategy that admits every feasible pair on an invariant set of states, any
update that keeps the invariant, and any test that passes the null step of the example. -/
theorem cycle_core {S : Type} (σ : Strategy S) (A : Meas → Meas → ℝ → Prop)
    (upd : S → Meas → Meas → S) (I : S → Prop) (off : ℝ) (s0 : S) (h0 : I s0)
    (hmem : ∀ s, I s → ∀ m : Meas, m.θ = 0 → σ.member s m)
    (hupd : ∀ s cur t, I s → cur.θ = 0 → t.θ = 0 → I (upd s cur t))
    (hsw : ∀ (cur : Meas) (m : ℝ), cur.θ = 0 → m < 0 → σ.switching cur m 1)
    (hA : ∀ cur t : Meas, cur.φ = off + 19 / 1000 → t.φ = off + 19 / 1000 →
      A cur t (-(64 / 1000))) :
    ∃ seq : ℕ → St ℝ S, seq 0 = ⟨1, s0⟩ ∧ Cycles σ A upd off seq := by
  let nxt : St ℝ S → St ℝ S := fun st => ⟨(exLS off).trial st.x 1,
    upd st.s (curM (exLS off) st) (trialM (exLS off) st 1)⟩
  let seq : ℕ → St ℝ S := fun k => nxt^[k] ⟨1, s0⟩
  have hs : ∀ k, seq (k + 1) = nxt (seq k) := fun k => Function.iterate_succ_apply' _ _ _
  have hx : ∀ k, (seq k).x = (-1) ^ k := by
    intro k
    induction k with
    | zero => simp [seq]
    | succ k ih =>
      have h1 : (seq k).x = 1 ∨ (seq k).x = -1 := by rw [ih]; exact neg_one_pow_eq_or ℝ k
      have hn := (ex_at h1 off).1
      rw [hs]
      show (seq k).x + 1 * newton (seq k).x = _
      rw [hn, ih]; ring
  have hpm : ∀ k, (seq k).x = 1 ∨ (seq k).x = -1 := fun k => by
    rw [hx]; exact neg_one_pow_eq_or ℝ k
  have hI : ∀ k, I (seq k).s := by
    intro k
    induction k with
    | zero => exact h0
    | succ k ih => rw [hs]; exact hupd _ _ _ ih rfl rfl
  have hφ : ∀ k, (curM (exLS off) (seq k)).φ = off + 19 / 1000 := fun k => (ex_at (hpm k) off).2.1
  have hmod : ∀ k α, (exLS off).model (seq k).x α = α * (-(64 / 1000)) := fun k α => by
    show α * (dphi _ * newton _) = _
    rw [(ex_at (hpm k) off).2.2.2]
  refine ⟨seq, rfl, fun k => ⟨⟨hmem _ (hI k) _ rfl, hsw _ _ rfl ?_, ?_⟩, hs k⟩, hx, hφ,
    fun k => (ex_at (hpm k) off).2.2.1, hmod⟩
  · rw [hmod]; norm_num
  · rw [hmod, one_mul]
    refine hA _ _ (hφ k) ?_
    have := hφ (k + 1)
    rw [hs] at this
    exact this

private theorem filter_sw (P : FilterParams) (cur : Meas) (m : ℝ) (hθ : cur.θ = 0) (hm : m < 0) :
    P.switching cur m 1 := by
  refine ⟨hm, ?_⟩
  rw [hθ, Real.zero_rpow (by linarith [P.hsθ]), mul_zero, Real.one_rpow, mul_one]
  exact Real.rpow_pos_of_pos (by linarith) _

private theorem eps_passes {η off : ℝ} (hoff : 0 ≤ off)
    (h : η * (64 / 1000) ≤ 10 / 2 ^ 52 * (off + 19 / 1000)) (cur t : Meas)
    (hc : cur.φ = off + 19 / 1000) (ht : t.φ = off + 19 / 1000) :
    slackArmijo η (fun c _ => eps10 c) cur t (-(64 / 1000)) := by
  have he : eps10 cur = 10 / 2 ^ 52 * (off + 19 / 1000) := by
    unfold eps10; rw [hc, abs_of_nonneg (by linarith)]
  show t.φ ≤ cur.φ + η * _ + eps10 cur
  rw [he, hc, ht]
  linarith

/-- **RULE-LEVEL. The filter line search with the slack cycles.** From the initial filter `F_0`,
for all filter constants, whenever `η · 64/1000 ≤ 10 · 2⁻⁵² (off + 19/1000)`. Every step is an
f-type accept at the full Newton step, the filter never changes, the objective is constant. -/
theorem filter_slack_cycles (P : FilterParams) (hP : 0 < P.θmax) {η off : ℝ} (hoff : 0 ≤ off)
    (h : η * (64 / 1000) ≤ 10 / 2 ^ 52 * (off + 19 / 1000)) :
    ∃ seq : ℕ → St ℝ (Set (ℝ × ℝ)), FilterInit P (exLS off) (seq 0) ∧
      Cycles (P.strategy P.openRegion) (slackArmijo η (fun c _ => eps10 c)) (fun s _ _ => s) off
        seq := by
  obtain ⟨seq, h0, hc⟩ := cycle_core (P.strategy P.openRegion)
    (slackArmijo η (fun c _ => eps10 c)) (fun s _ _ => s) (fun s => s = P.F0) off P.F0 rfl
    (fun s hs m hm => by
      rw [hs]; show ¬ P.θmax ≤ m.θ; rw [hm]; exact not_le.mpr hP)
    (fun s _ _ hs _ _ => hs) (filter_sw P) (eps_passes hoff h)
  exact ⟨seq, by rw [h0]; exact ⟨rfl, hP⟩, hc⟩

/-- **RULE-LEVEL**, with the data `off = 10⁶` and the constant of the code, `η = 10⁻⁸`. -/
theorem filter_slack_cycles_reported (P : FilterParams) (hP : 0 < P.θmax) :
    ∃ seq : ℕ → St ℝ (Set (ℝ × ℝ)), FilterInit P (exLS (10 ^ 6)) (seq 0) ∧
      Cycles (P.strategy P.openRegion) (slackArmijo (1 / 10 ^ 8) (fun c _ => eps10 c))
        (fun s _ _ => s) (10 ^ 6) seq :=
  filter_slack_cycles P hP (by norm_num) (by norm_num)

/-- **RULE-LEVEL.** The run of `filter_slack_cycles_reported` satisfies every other hypothesis of
`filter_no_cycle` (`η > 0`, the initial state, a negative model at every feasible iterate) and is
periodic in `(θ, φ)`, so that theorem needs the exact test (20). -/
theorem no_cycle_needs_exact_test (P : FilterParams) (hP : 0 < P.θmax) :
    ∃ seq : ℕ → St ℝ (Set (ℝ × ℝ)), FilterInit P (exLS (10 ^ 6)) (seq 0) ∧
      (∀ k, FStepA (P.strategy P.openRegion) (slackArmijo (1 / 10 ^ 8) (fun c _ => eps10 c))
        (exLS (10 ^ 6)) (seq k) 1 ∧
        seq (k + 1) = ⟨(exLS (10 ^ 6)).trial (seq k).x 1, (seq k).s⟩) ∧
      (∀ k, (curM (exLS (10 ^ 6)) (seq k)).θ = 0 → ∀ α, 0 < α →
        (exLS (10 ^ 6)).model (seq k).x α < 0) ∧
      ∃ K p, 0 < p ∧ ∀ k ≥ K, (curM (exLS (10 ^ 6)) (seq (k + p))).pair =
        (curM (exLS (10 ^ 6)) (seq k)).pair := by
  obtain ⟨seq, h0, hc⟩ := filter_slack_cycles_reported P hP
  refine ⟨seq, h0, hc.step, fun k _ α hα => ?_, 0, 1, one_pos, fun k _ => ?_⟩
  · rw [hc.slope]; linarith
  · exact Prod.ext rfl ((hc.const (k + 1)).trans (hc.const k).symm)

/-- **RULE-LEVEL. No value of `η` removes the cycle**: a larger offset restores it. -/
theorem larger_eta_cycles (P : FilterParams) (hP : 0 < P.θmax) (η : ℝ) :
    ∃ off : ℝ, ∃ seq : ℕ → St ℝ (Set (ℝ × ℝ)), FilterInit P (exLS off) (seq 0) ∧
      Cycles (P.strategy P.openRegion) (slackArmijo η (fun c _ => eps10 c)) (fun s _ _ => s) off
        seq := by
  refine ⟨|η| * 2 ^ 52, filter_slack_cycles P hP (by positivity) ?_⟩
  have h1 := le_abs_self η
  have h2 := abs_nonneg η
  have : (10 : ℝ) / 2 ^ 52 * (|η| * 2 ^ 52 + 19 / 1000) = 10 * |η| + 10 / 2 ^ 52 * (19 / 1000) := by
    ring
  rw [this]
  have : (0 : ℝ) ≤ 10 / 2 ^ 52 * (19 / 1000) := by positivity
  linarith

/-- **RULE-LEVEL. Augmenting the filter at such steps does not remove the cycle**: at
`θ = 0` the added region contains no pair with `θ = 0`. -/
theorem augmenting_cycles (P : FilterParams) (hP : 0 < P.θmax) {η off : ℝ} (hoff : 0 ≤ off)
    (h : η * (64 / 1000) ≤ 10 / 2 ^ 52 * (off + 19 / 1000)) :
    ∃ seq : ℕ → St ℝ (Set (ℝ × ℝ)), FilterInit P (exLS off) (seq 0) ∧
      Cycles (P.strategy P.openRegion) (slackArmijo η (fun c _ => eps10 c))
        (P.strategy P.openRegion).hUpdate off seq := by
  obtain ⟨seq, h0, hc⟩ := cycle_core (P.strategy P.openRegion)
    (slackArmijo η (fun c _ => eps10 c)) (P.strategy P.openRegion).hUpdate
    (fun s => ∀ m : Meas, m.θ = 0 → m.pair ∉ s) off P.F0
    (fun m hm => by show ¬ P.θmax ≤ m.θ; rw [hm]; exact not_le.mpr hP)
    (fun s hs m hm => hs m hm)
    (fun s cur t hs hcur _ m hm hin => by
      rcases hin with hin | hin
      · exact hs m hm hin
      · have h1 : (1 - P.γθ) * cur.θ < m.θ := hin.1
        rw [hcur, hm, mul_zero] at h1
        exact lt_irrefl _ h1)
    (filter_sw P) (eps_passes hoff h)
  exact ⟨seq, by rw [h0]; exact ⟨rfl, hP⟩, hc⟩

/-- **RULE-LEVEL. The funnel cycles in the same way**, with the width kept (`upd` the identity) or
tightened by (13) at every step. -/
theorem funnel_slack_cycles (P : FunnelParams) {η off : ℝ} (hoff : 0 ≤ off)
    (h : η * (64 / 1000) ≤ 10 / 2 ^ 52 * (off + 19 / 1000)) (upd : ℝ → Meas → Meas → ℝ)
    (hu : upd = (fun τ _ _ => τ) ∨ upd = P.klvUpdate) :
    ∃ seq : ℕ → St ℝ ℝ, (seq 0).s = P.initWidth 0 ∧
      Cycles (P.strategy P.klvUpdate) (slackArmijo η (fun c _ => eps10 c)) upd off seq := by
  obtain ⟨seq, h0, hc⟩ := cycle_core (P.strategy P.klvUpdate)
    (slackArmijo η (fun c _ => eps10 c)) upd (fun τ => 0 ≤ τ) off (P.initWidth 0)
    (le_trans P.hτbar.le (le_max_left _ _))
    (fun τ hτ m hm => by show m.θ ≤ τ; rw [hm]; exact hτ)
    (fun τ cur t hτ _ ht => by
      rcases hu with rfl | rfl
      · exact hτ
      · show 0 ≤ (1 - P.κ) * t.θ + P.κ * τ
        rw [ht, mul_zero, zero_add]; exact mul_nonneg P.hκ0.le hτ)
    (fun cur m hθ hm => by
      show P.δ * cur.θ ^ 2 ≤ -m
      rw [hθ]; nlinarith)
    (eps_passes hoff h)
  exact ⟨seq, by rw [h0], hc⟩

/-- **RULE-LEVEL. Granting the slack only for a promise of at most `κ δ` does not exclude cycles**
(any `κ > 0`, any `η ≤ κ⁻¹`): with a larger offset the promise of the same example is
below the limit, and the gradient is still `32/1000`. -/
theorem small_promise_cycles (P : FilterParams) (hP : 0 < P.θmax) {η κ : ℝ} (hκ : 0 < κ)
    (hη : η * κ ≤ 1) :
    ∃ off : ℝ, ∃ seq : ℕ → St ℝ (Set (ℝ × ℝ)), FilterInit P (exLS off) (seq 0) ∧
      Cycles (P.strategy P.openRegion)
        (slackArmijo η (fun c m => if -m ≤ κ * eps10 c then eps10 c else 0)) (fun s _ _ => s) off
        seq := by
  obtain ⟨off, hoff, hlim⟩ : ∃ off : ℝ, 0 ≤ off ∧
      64 / 1000 ≤ κ * (10 / 2 ^ 52 * (off + 19 / 1000)) := by
    refine ⟨2 ^ 52 / κ, by positivity, ?_⟩
    have : κ * (10 / 2 ^ 52 * (2 ^ 52 / κ + 19 / 1000)) = 10 + κ * (10 / 2 ^ 52 * (19 / 1000)) := by
      field_simp
    rw [this]
    have : 0 ≤ κ * (10 / 2 ^ 52 * (19 / 1000)) := by positivity
    linarith
  set B := 10 / 2 ^ 52 * (off + 19 / 1000) with hB
  have hB0 : 0 ≤ B := by rw [hB]; positivity
  have hηB : η * (64 / 1000) ≤ B := by
    rcases le_total η 0 with h | h
    · nlinarith
    · calc η * (64 / 1000) ≤ η * (κ * B) := mul_le_mul_of_nonneg_left hlim h
        _ = η * κ * B := by ring
        _ ≤ 1 * B := mul_le_mul_of_nonneg_right hη hB0
        _ = B := one_mul B
  refine ⟨off, ?_⟩
  obtain ⟨seq, h0, hc⟩ := cycle_core (P.strategy P.openRegion)
    (slackArmijo η (fun c m => if -m ≤ κ * eps10 c then eps10 c else 0)) (fun s _ _ => s)
    (fun s => s = P.F0) off P.F0 rfl
    (fun s hs m hm => by
      rw [hs]; show ¬ P.θmax ≤ m.θ; rw [hm]; exact not_le.mpr hP)
    (fun s _ _ hs _ _ => hs) (filter_sw P)
    (fun cur t hcur ht => by
      have he : eps10 cur = B := by
        unfold eps10; rw [hcur, abs_of_nonneg (by linarith)]
      unfold slackArmijo
      simp only [he, neg_neg]
      rw [ite_eq_left hlim, hcur, ht]
      linarith)
  exact ⟨seq, by rw [h0]; exact ⟨rfl, hP⟩, hc⟩

/-- The exact test refuses the full step of the example at both points, for every `η > 0`. -/
theorem exact_refuses {S : Type} (σ : Strategy S) {η off : ℝ} (hη : 0 < η) (st : St ℝ S)
    (hx : st.x = 1 ∨ st.x = -1) : ¬ FStep σ η (exLS off) st 1 := by
  rintro ⟨-, -, h⟩
  have h1 : phi off (st.x + 1 * newton st.x) ≤
      phi off st.x + η * (1 * (dphi st.x * newton st.x)) := h
  have h2 : st.x + 1 * newton st.x = 1 ∨ st.x + 1 * newton st.x = -1 := by
    rw [(ex_at hx off).1]
    rcases hx with h | h <;> rw [h] <;> norm_num
  rw [(ex_at h2 off).2.1, (ex_at hx off).2.1, (ex_at hx off).2.2.2] at h1
  linarith

/-- **RULE-LEVEL.** The relaxed h-type test (18b) can leave the iterate inside the filter that the
same accept writes: for `γ_φ θ ≤ δ` the null step passes, and its pair is in the region added. So
"the iterate is never in the filter" needs the unrelaxed (18b). The null step is only the simplest
case. The region added is the set of the pairs that fail both exact tests (18a) and (18b), so every
step that passes (18) only through a slack, of (18a) or of (18b), ends in it, for every `θ`. -/
theorem relaxed_h_test_lands_in_filter (P : FilterParams) {δ : ℝ} (cur : Meas) (hθ : 0 < cur.θ)
    (hδ : P.γφ * cur.θ ≤ δ) :
    cur.φ - cur.φ - -(P.γφ * cur.θ) ≤ δ ∧ cur.pair ∈ P.openRegion cur :=
  ⟨by linarith, P.self_mem_openRegion cur hθ⟩

/-! ## The carried rule -/

section Carry

variable {η κ : ℝ} {δ F m e : ℕ → ℝ}

theorem CarryRun.debt_nonneg (h : CarryRun η κ δ F m e) (k : ℕ) : 0 ≤ e k := by
  cases k with
  | zero => exact h.start.ge
  | succ k => rw [h.next]; exact le_max_left _ _

/-- The debt never exceeds one slack. -/
theorem CarryRun.debt_le (h : CarryRun η κ δ F m e) {Δ : ℝ} (hδ0 : ∀ k, 0 ≤ δ k)
    (hδ : ∀ k, δ k ≤ Δ) (k : ℕ) : e k ≤ Δ := by
  cases k with
  | zero => rw [h.start]; exact (hδ0 0).trans (hδ 0)
  | succ k =>
    rw [h.next]
    refine max_le ((hδ0 k).trans (hδ k)) ((h.acc k).trans ?_)
    split_ifs
    · exact hδ k
    · exact (hδ0 k).trans (hδ k)

private theorem CarryRun.ref (h : CarryRun η κ δ F m e) (K : ℕ) :
    F K - e K + η * ∑ k ∈ range K, m k ≤ F 0 := by
  induction K with
  | zero => simp [h.start]
  | succ K ih =>
    have h1 : owed η (F K) (F (K + 1)) (m K) (e K) ≤ e (K + 1) := by
      rw [h.next]; exact le_max_right _ _
    unfold owed at h1
    rw [sum_range_succ, mul_add]
    linarith

/-- **The classical total decrease holds up to ONE slack**, whatever the number of steps. -/
theorem carry_total (h : CarryRun η κ δ F m e) {Δ : ℝ} (hδ0 : ∀ k, 0 ≤ δ k) (hδ : ∀ k, δ k ≤ Δ)
    (K : ℕ) : F K + η * ∑ k ∈ range K, m k ≤ F 0 + Δ := by
  linarith [h.ref K, h.debt_le hδ0 hδ K]

/-- The same for the TRUE values, when every computed value is within `E` of the true one. -/
theorem carry_total_true (h : CarryRun η κ δ F m e) {Δ E : ℝ} {f : ℕ → ℝ} (hδ0 : ∀ k, 0 ≤ δ k)
    (hδ : ∀ k, δ k ≤ Δ) (hE : ∀ k, |F k - f k| ≤ E) (K : ℕ) :
    f K + η * ∑ k ∈ range K, m k ≤ f 0 + Δ + 2 * E := by
  linarith [carry_total h hδ0 hδ K, (abs_le.mp (hE K)).1, (abs_le.mp (hE 0)).2]

/-- **Bound on the number of accepts.** `K` accepts, each promising at least `m₀`, that leave the
computed objective at or above `L` satisfy `K · η m₀ ≤ F 0 - L + Δ`. With `L = F 0` (no decrease
at all): at most `Δ / (η m₀)` accepts. -/
theorem carry_count (h : CarryRun η κ δ F m e) {Δ m₀ L : ℝ} (hη : 0 ≤ η) (hδ0 : ∀ k, 0 ≤ δ k)
    (hδ : ∀ k, δ k ≤ Δ) {K : ℕ} (hm : ∀ k < K, m₀ ≤ m k) (hL : L ≤ F K) :
    K * (η * m₀) ≤ F 0 - L + Δ := by
  have h1 : (K : ℝ) * m₀ ≤ ∑ k ∈ range K, m k := by
    have := card_nsmul_le_sum (range K) m m₀ (fun k hk => hm k (mem_range.mp hk))
    simpa using this
  have h2 := mul_le_mul_of_nonneg_left h1 hη
  linarith [carry_total h hδ0 hδ K]

/-- **No infinite stretch without real decrease.** If the computed objective is bounded below, the
promised decreases of an infinite stretch are summable, as with the exact test. -/
theorem carry_summable (h : CarryRun η κ δ F m e) {Δ L : ℝ} (hη : 0 < η) (hm : ∀ k, 0 ≤ m k)
    (hδ0 : ∀ k, 0 ≤ δ k) (hδ : ∀ k, δ k ≤ Δ) (hL : ∀ k, L ≤ F k) : Summable m := by
  refine summable_of_sum_range_le (c := (F 0 - L + Δ) / η) hm (fun K => ?_)
  rw [le_div_iff₀ hη]
  linarith [carry_total h hδ0 hδ K, hL K]

/-- A quantity that the switching condition bounds by the promise tends to zero on an infinite
f-type stretch: `g = δ_sw θ²` for the funnel's (10). -/
theorem carry_certificate (h : CarryRun η κ δ F m e) {Δ L : ℝ} {g : ℕ → ℝ} (hη : 0 < η)
    (hg : ∀ k, 0 ≤ g k) (hgm : ∀ k, g k ≤ m k) (hδ0 : ∀ k, 0 ≤ δ k) (hδ : ∀ k, δ k ≤ Δ)
    (hL : ∀ k, L ≤ F k) : Tendsto g atTop (𝓝 0) :=
  squeeze_zero hg hgm
    (carry_summable h hη (fun k => (hg k).trans (hgm k)) hδ0 hδ hL).tendsto_atTop_zero

/-- **No cycle.** The objective and the promise are not eventually periodic together when the
promise is positive at one point of the period. No lower bound on the objective is assumed. The
objective alone can be periodic for ever: null steps whose promises are at most `κ δ` and have a
sum of at most `δ / η` are all accepted. -/
theorem carry_no_cycle (h : CarryRun η κ δ F m e) {Δ : ℝ} (hη : 0 < η) (hm : ∀ k, 0 ≤ m k)
    (hδ0 : ∀ k, 0 ≤ δ k) (hδ : ∀ k, δ k ≤ Δ) :
    ¬ ∃ K p, 0 < p ∧ 0 < m K ∧ ∀ k ≥ K, F (k + p) = F k ∧ m (k + p) = m k := by
  rintro ⟨K, p, hp, hpos, hper⟩
  have hn : ∀ n : ℕ, F (K + n * p) = F K ∧ m (K + n * p) = m K ∧
      n * m K ≤ ∑ k ∈ range (K + n * p), m k := by
    intro n
    induction n with
    | zero => simpa using sum_nonneg (fun k _ => hm k)
    | succ n ih =>
      have h1 := hper (K + n * p) (Nat.le_add_right _ _)
      have h2 : K + (n + 1) * p = K + n * p + p := by ring
      refine ⟨by rw [h2, h1.1, ih.1], by rw [h2, h1.2, ih.2.1], ?_⟩
      have h3 : ∑ k ∈ range (K + n * p + 1), m k ≤ ∑ k ∈ range (K + (n + 1) * p), m k :=
        sum_le_sum_of_subset_of_nonneg (range_mono (by rw [h2]; omega)) (fun k _ _ => hm k)
      rw [sum_range_succ, ih.2.1] at h3
      push_cast
      linarith [ih.2.2]
  obtain ⟨n, hlt⟩ := exists_nat_gt ((F 0 - F K + Δ) / (η * m K))
  rw [div_lt_iff₀ (mul_pos hη hpos)] at hlt
  have h1 := carry_total h hδ0 hδ (K + n * p)
  rw [(hn n).1] at h1
  have h2 := mul_le_mul_of_nonneg_left (hn n).2.2 hη.le
  linarith

/-- **A measurable promise must be measured.** An accept whose promise exceeds `κ δ` decreases the
computed objective by the exact Armijo amount and pays the debt. -/
theorem carry_measured {η κ δ F Ft m e : ℝ} (h : carryAccept η κ δ F Ft m e) (hm : κ * δ < m) :
    Ft ≤ F - η * m - e ∧ debtNext η F Ft m e = 0 := by
  unfold carryAccept at h
  rw [ite_eq_right (not_le.mpr hm)] at h
  exact ⟨by unfold owed at h; linarith, max_eq_left h⟩

/-- A step without decrease and with a promise above `κ δ` is refused, whatever the debt. -/
theorem carry_refuses_null {η κ δ F Ft m e : ℝ} (hη : 0 < η) (he : 0 ≤ e) (hκδ : 0 ≤ κ * δ)
    (hm : κ * δ < m) (hF : F ≤ Ft) : ¬ carryAccept η κ δ F Ft m e := fun h => by
  have := (carry_measured h hm).1
  have : 0 < η * m := mul_pos hη (hκδ.trans_lt hm)
  linarith

/-- The step of the example with `off = 10⁶` (promise `64/1000`) is refused at once with `κ = 5`. -/
theorem carry_refuses_reported {η Ft e : ℝ} (hη : 0 < η) (he : 0 ≤ e)
    (hF : 10 ^ 6 + 19 / 1000 ≤ Ft) :
    ¬ carryAccept η 5 (10 / 2 ^ 52 * (10 ^ 6 + 19 / 1000)) (10 ^ 6 + 19 / 1000) Ft (64 / 1000) e :=
  carry_refuses_null hη he (by norm_num) (by norm_num) hF

/-- **What is left below the limit.** `K ≥ 1` null steps of constant promise `m ≤ κ δ` are all
accepted exactly when `K · η m ≤ δ`. For a small `η` this is finite but large: `m ≤ κ δ` admits
every `K ≤ 1 / (η κ)`, which is `2 · 10⁷` for `η = 10⁻⁸` and `κ = 5`. -/
theorem carry_null_steps {η κ δ F m : ℝ} (hη : 0 ≤ η) (hm : 0 ≤ m) (hlim : m ≤ κ * δ) {K : ℕ}
    (hK : 0 < K) : (∀ k < K, carryAccept η κ δ F F m (k * (η * m))) ↔ K * (η * m) ≤ δ := by
  have h0 : 0 ≤ η * m := mul_nonneg hη hm
  unfold carryAccept owed
  rw [ite_eq_left hlim]
  constructor
  · intro h
    have h1 := h (K - 1) (by omega)
    rw [Nat.cast_sub (Nat.one_le_iff_ne_zero.mpr hK.ne')] at h1
    push_cast at h1
    linarith
  · intro h k hk
    have h1 : ((k : ℝ) + 1) ≤ K := by exact_mod_cast hk
    have := mul_le_mul_of_nonneg_right h1 h0
    linarith

/-- Without the limit on the promise (`κ` so large that it never binds) the example with `off = 10⁶`
and `η = 10⁻⁸` ends after exactly three null accepts: three fit in the slack, four do not
(`carry_null_steps`). It ends so soon only because the promise is about `3 · 10⁷` slacks. -/
theorem carry_reported_three :
    (3 : ℝ) * (1 / 10 ^ 8 * (64 / 1000)) ≤ 10 / 2 ^ 52 * (10 ^ 6 + 19 / 1000) ∧
      ¬ (4 : ℝ) * (1 / 10 ^ 8 * (64 / 1000)) ≤ 10 / 2 ^ 52 * (10 ^ 6 + 19 / 1000) := by
  constructor <;> norm_num

/-- **No false refusal, if every step truly decreases `φ` by at least `c m` with `κ (c - η) ≥ 1`
and the error of every computed value is at most `δ/2`.** Under these hypotheses the carried rule
accepts every step, for any number of steps. For `κ = 5` they ask for `c ≥ 0.2 + η`; the full
Newton step on a quadratic has `c = 1/2`. Nothing is claimed for a step with a smaller `c`
(`carry_accepts_large`), nor for a stretch that begins with a debt (`full_debt_refuses`). -/
theorem carry_no_false_refusal {c E : ℝ} {f : ℕ → ℝ} (hηc : η ≤ c) (hκ : 1 ≤ κ * (c - η))
    (hm : ∀ k, 0 ≤ m k) (hδ0 : ∀ k, 0 ≤ δ k) (hE : ∀ k, |F k - f k| ≤ E)
    (hEδ : ∀ k, 2 * E ≤ δ k) (hdec : ∀ k, f (k + 1) ≤ f k - c * m k) :
    ∃ e, CarryRun η κ δ F m e := by
  let e : ℕ → ℝ := fun k => Nat.rec 0 (fun k ek => debtNext η (F k) (F (k + 1)) (m k) ek) k
  have hn : ∀ k, e (k + 1) = debtNext η (F k) (F (k + 1)) (m k) (e k) := fun _ => rfl
  have hinv : ∀ k, f k - E ≤ F k - e k := by
    intro k
    induction k with
    | zero =>
      show f 0 - E ≤ F 0 - 0
      linarith [(abs_le.mp (hE 0)).1]
    | succ k ih =>
      have h1 := (abs_le.mp (hE (k + 1))).1
      have h2 := hdec k
      have h3 : 0 ≤ (c - η) * m k := mul_nonneg (by linarith) (hm k)
      have h4 : 0 ≤ η * m k ∨ η * m k < 0 := le_or_gt _ _
      have h5 : f (k + 1) ≤ f k - η * m k := by nlinarith
      rw [hn]
      unfold debtNext owed
      rcases max_cases 0 (F (k + 1) - F k + η * m k + e k) with ⟨h6, _⟩ | ⟨h6, _⟩ <;>
        rw [h6] <;> linarith
  refine ⟨e, rfl, fun k => ?_, hn⟩
  have h1 := (abs_le.mp (hE (k + 1))).2
  have h2 := hdec k
  have h3 := hinv k
  have h4 := hEδ k
  have h5 : owed η (F k) (F (k + 1)) (m k) (e k) ≤ δ k - (c - η) * m k := by
    unfold owed; linarith
  unfold carryAccept
  split_ifs with hs
  · exact h5.trans (by linarith [mul_nonneg (sub_nonneg.mpr hηc) (hm k)])
  · have h6 : (c - η) * (κ * δ k) ≤ (c - η) * m k :=
      mul_le_mul_of_nonneg_left (not_le.mp hs).le (by linarith)
    have h7 : 1 * δ k ≤ κ * (c - η) * δ k := mul_le_mul_of_nonneg_right hκ (hδ0 k)
    linarith

/-- With `κ (c - η) ≥ 2` a step with a promise above the limit is accepted from ANY debt of at most
one slack, also when earlier accepts used the slack up without a true decrease. -/
theorem carry_recovers {η κ δ F Ft m e c E f ft : ℝ} (hηc : η ≤ c) (hκ : 2 ≤ κ * (c - η))
    (hδ0 : 0 ≤ δ) (he : e ≤ δ) (hF : |F - f| ≤ E) (hFt : |Ft - ft| ≤ E) (hE : 2 * E ≤ δ)
    (hdec : ft ≤ f - c * m) (hm : κ * δ < m) : carryAccept η κ δ F Ft m e := by
  unfold carryAccept owed
  rw [ite_eq_right (not_le.mpr hm)]
  have h1 := (abs_le.mp hF).1
  have h2 := (abs_le.mp hFt).2
  have h3 : (c - η) * (κ * δ) ≤ (c - η) * m := mul_le_mul_of_nonneg_left hm.le (by linarith)
  have h4 : 2 * δ ≤ κ * (c - η) * δ := mul_le_mul_of_nonneg_right hκ hδ0
  linarith

/-- **When the slack is off.** A step with true decrease at least `c m` is accepted from the debt
`e` once `(c - η) m ≥ δ + e`, if the error of the two values is at most `δ/2`. So a refusal needs
`(c - η) m < δ` without debt, and `(c - η) m < 2 δ` for any debt of at most `δ`. -/
theorem carry_accepts_large {η κ δ F Ft m e c E f ft : ℝ} (hδ0 : 0 ≤ δ) (hF : |F - f| ≤ E)
    (hFt : |Ft - ft| ≤ E) (hE : 2 * E ≤ δ) (hdec : ft ≤ f - c * m)
    (hm : δ + e ≤ (c - η) * m) : carryAccept η κ δ F Ft m e := by
  have h1 := (abs_le.mp hF).1
  have h2 := (abs_le.mp hFt).2
  have h3 : owed η F Ft m e ≤ 0 := by unfold owed; linarith
  unfold carryAccept
  split_ifs
  · exact h3.trans hδ0
  · exact h3

/-- A trial that enters the range of the slack from above (`κ δ / 2 < m`) is accepted from any
debt of at most `δ`, if its true decrease is at least `c m` with `κ (c - η) ≥ 2` and the error of
the two values is at most `δ/2`. -/
theorem carry_accepts_entering {η κ δ F Ft m e c E f ft : ℝ} (hηc : η ≤ c)
    (hκ : 2 ≤ κ * (c - η)) (hδ0 : 0 ≤ δ) (he : e ≤ δ) (hF : |F - f| ≤ E) (hFt : |Ft - ft| ≤ E)
    (hE : 2 * E ≤ δ) (hdec : ft ≤ f - c * m) (hm : κ * δ / 2 < m) :
    carryAccept η κ δ F Ft m e := by
  by_cases hs : m ≤ κ * δ
  · unfold carryAccept owed
    rw [ite_eq_left hs]
    have h1 := (abs_le.mp hF).1
    have h2 := (abs_le.mp hFt).2
    have h3 : (c - η) * (κ * δ / 2) ≤ (c - η) * m :=
      mul_le_mul_of_nonneg_left hm.le (by linarith)
    have h4 : 2 * δ ≤ κ * (c - η) * δ := mul_le_mul_of_nonneg_right hκ hδ0
    linarith
  · exact carry_recovers hηc hκ hδ0 he hF hFt hE hdec (not_le.mp hs)

/-- **One halving is enough on a quadratic.** Along the direction let the true objective be
`f - α s + α² q / 2` (slope `-s`), let the trial `α` have a true decrease `≥ 0` and a promise
`α s > κ δ`. Then the trial `α/2` truly decreases by at least half its promise and is accepted from
any debt of at most `δ`, if the error of the two values is at most `δ/2` and `κ (1/2 - η) ≥ 2`
(`κ = 5`: `η ≤ 1/10`). -/
theorem carry_accepts_after_halving {η κ δ F Ft e E f s q α : ℝ} (hη : η ≤ 1 / 2)
    (hκ : 2 ≤ κ * (1 / 2 - η)) (hδ0 : 0 ≤ δ) (he : e ≤ δ) (hF : |F - f| ≤ E)
    (hFt : |Ft - (f - α / 2 * s + (α / 2) ^ 2 * q / 2)| ≤ E) (hE : 2 * E ≤ δ)
    (hdec : f - α * s + α ^ 2 * q / 2 ≤ f) (hm : κ * δ < α * s) :
    carryAccept η κ δ F Ft (α / 2 * s) e :=
  carry_accepts_entering hη hκ hδ0 he hF hFt hE (by linarith) (by linarith)

/-- **How long the slack can be off.** Trials with promises `m₀ / 2^j`: if the trial `J` still has
a promise above `κ δ` while the first trial was refused from a debt of at most `δ` with a true
decrease `≥ c m₀`, `c > η`, and errors of at most `δ/2`, then `2^J < 2 / (κ (c - η))`. For `κ = 5`
and `c - η ≥ η = 10⁻⁸` this gives `J ≤ 25`. -/
theorem refused_range_short {η κ δ F Ft m₀ e c E f ft : ℝ} {J : ℕ} (hηc : η < c) (hκ : 0 < κ)
    (hδ : 0 < δ) (he : e ≤ δ) (hF : |F - f| ≤ E) (hFt : |Ft - ft| ≤ E) (hE : 2 * E ≤ δ)
    (hdec : ft ≤ f - c * m₀) (href : ¬ carryAccept η κ δ F Ft m₀ e)
    (hJ : κ * δ < m₀ / 2 ^ J) : (2 : ℝ) ^ J < 2 / (κ * (c - η)) := by
  have h1 : (c - η) * m₀ < δ + e := by
    by_contra h
    exact href (carry_accepts_large hδ.le hF hFt hE hdec (not_lt.mp h))
  have hp : (0 : ℝ) < 2 ^ J := by positivity
  have hd : 0 < c - η := sub_pos.mpr hηc
  rw [lt_div_iff₀ hp] at hJ
  rw [lt_div_iff₀ (mul_pos hκ hd)]
  have h2 := mul_lt_mul_of_pos_left hJ hd
  have h3 : δ * (2 ^ J * (κ * (c - η))) < δ * 2 := by linarith
  exact lt_of_mul_lt_mul_left h3 hδ.le

/-- **RULE-LEVEL. Below the range `m > κ δ` a debt can refuse a good step at every length.** For a
full debt there are values with errors of at most `δ/2` and a true decrease of the whole promise
that are refused, for every promise `0 < m < δ / 2`. This is one step with a given debt; no run
that leads to it is shown. On a stretch with the hypotheses of `carry_no_false_refusal`, which
starts without a debt, no step is refused. -/
theorem full_debt_refuses {η κ δ m : ℝ} (hη : 0 ≤ η) (hm : 0 < m) (hmδ : m < δ / 2) :
    ∃ f ft F Ft : ℝ, ft = f - m ∧ |F - f| ≤ δ / 2 ∧ |Ft - ft| ≤ δ / 2 ∧
      ¬ carryAccept η κ δ F Ft m δ := by
  refine ⟨0, -m, -(δ / 2), δ / 2 - m, by ring, ?_, ?_, ?_⟩
  · rw [abs_le]; constructor <;> linarith
  · rw [abs_le]; constructor <;> linarith
  · intro h
    have h1 : owed η (-(δ / 2)) (δ / 2 - m) m δ ≤ δ := by
      unfold carryAccept at h
      split_ifs at h
      · exact h
      · linarith
    unfold owed at h1
    have := mul_nonneg hη hm.le
    linarith

/-- **RULE-LEVEL. The limit `κ = 1` is too small.** A true decrease of half the promise and errors
of half a slack: with the slack allowed only for a promise of at most `δ`, the step is refused. -/
theorem limit_one_false_refusal {η δ : ℝ} (hη : 0 ≤ η) (hδ : 0 < δ) :
    ∃ f ft F Ft m : ℝ, 0 < m ∧ ft = f - 1 / 2 * m ∧ |F - f| ≤ δ / 2 ∧ |Ft - ft| ≤ δ / 2 ∧
      ¬ carryAccept η 1 δ F Ft m 0 := by
  refine ⟨0, -(3 / 4 * δ), -(δ / 2), -(δ / 4), 3 / 2 * δ, by positivity, by ring, ?_, ?_, ?_⟩
  · rw [abs_le]; constructor <;> linarith
  · rw [abs_le]; constructor <;> linarith
  · intro h
    have h1 := (carry_measured h (by linarith)).1
    have : 0 ≤ η * (3 / 2 * δ) := by positivity
    linarith

end Carry

/-! ## The budget rules -/

/-- At most `N` accepts in a row without a decrease FROM THE PREVIOUS ITERATE. -/
structure BudgetPrevRun (η : ℝ) (N : ℕ) (δ F m : ℕ → ℝ) (n : ℕ → ℕ) : Prop where
  start : n 0 = 0
  step : ∀ k, (F (k + 1) - F k + η * m k ≤ 0 ∧ n (k + 1) = 0) ∨
    (slackAccept η (δ k) (F k) (F (k + 1)) (m k) ∧ n k < N ∧ n (k + 1) = n k + 1)

/-- **RULE-LEVEL. The budget reset by a decrease from the previous iterate does not exclude
cycles**, already for `N = 1`: up by the slack, down by a real decrease, for ever. -/
theorem budget_prev_cycles {η δ m : ℝ} (h : 2 * (η * m) ≤ δ) :
    ∃ F : ℕ → ℝ, ∃ n, BudgetPrevRun η 1 (fun _ => δ) F (fun _ => m) n ∧
      ∀ k, F (k + 2) = F k := by
  refine ⟨fun k => if Even k then 0 else δ - η * m, fun k => if Even k then 0 else 1,
    ⟨by simp, fun k => ?_⟩, fun k => by simp [Nat.even_add]⟩
  by_cases hk : Even k
  · right
    have h1 : ¬ Even (k + 1) := by simpa [Nat.even_add_one] using hk
    simp only [hk, h1, ite_true, ite_false, slackAccept]
    exact ⟨by linarith, by norm_num, by norm_num⟩
  · left
    have h1 : Even (k + 1) := by simpa [Nat.even_add_one] using hk
    simp only [hk, h1, ite_true, ite_false]
    exact ⟨by linarith, trivial⟩

/-- At most `N` accepts in a row without a decrease below the LOWEST value so far (`R`). -/
structure BudgetRecRun (η : ℝ) (N : ℕ) (δ F m R : ℕ → ℝ) (n : ℕ → ℕ) : Prop where
  start : n 0 = 0 ∧ R 0 = F 0
  step : ∀ k, (F (k + 1) ≤ R k - η * m k ∧ R (k + 1) = F (k + 1) ∧ n (k + 1) = 0) ∨
    (¬ F (k + 1) ≤ R k - η * m k ∧ slackAccept η (δ k) (F k) (F (k + 1)) (m k) ∧ n k < N ∧
      R (k + 1) = R k ∧ n (k + 1) = n k + 1)

/-- With the lowest value as reference, every `N + 1` accepts in a row contain a new lowest value,
lower by the Armijo amount. -/
theorem budget_rec_progress {η : ℝ} {N : ℕ} {δ F m R : ℕ → ℝ} {n : ℕ → ℕ}
    (h : BudgetRecRun η N δ F m R n) (k : ℕ) :
    ∃ j, k ≤ j ∧ j ≤ k + N ∧ F (j + 1) ≤ R j - η * m j := by
  by_contra hc
  push Not at hc
  have key : ∀ i ≤ N + 1, i ≤ n (k + i) := by
    intro i
    induction i with
    | zero => intro _; exact Nat.zero_le _
    | succ i ih =>
      intro hi
      rcases h.step (k + i) with h1 | h1
      · exact absurd h1.1 (not_le.mpr (hc _ (by omega) (by omega)))
      · rw [show k + (i + 1) = k + i + 1 by ring, h1.2.2.2.2]
        exact Nat.succ_le_succ (ih (by omega))
  rcases h.step (k + N) with h1 | h1
  · exact absurd h1.1 (not_le.mpr (hc _ (by omega) le_rfl))
  · have := key N (by omega)
    omega

/-- **RULE-LEVEL. The budget with the lowest value refuses good steps near a solution.** For every
`N` there is a run whose TRUE values decrease by half the promise at every step, with computed
values within half a slack, that the budget rule does not accept to the end. The carried rule with
`κ (1/2 - η) ≥ 1` accepts all of it (`carry_no_false_refusal`). -/
theorem budget_rec_false_refusal {η δ : ℝ} (hη : 0 < η) (hδ : 0 < δ) (N : ℕ) :
    ∃ f F m : ℕ → ℝ, (∀ k, 0 < m k) ∧ (∀ k, f (k + 1) ≤ f k - 1 / 2 * m k) ∧
      (∀ k, |F k - f k| ≤ δ / 2) ∧ ¬ ∃ R n, BudgetRecRun η N (fun _ => δ) F m R n := by
  refine ⟨fun k => δ / 2 * (1 / 2) ^ k, fun _ => 0, fun k => δ / 2 * (1 / 2) ^ k,
    fun k => by positivity, fun k => ?_, fun k => ?_, ?_⟩
  · show δ / 2 * (1 / 2) ^ (k + 1) ≤ δ / 2 * (1 / 2) ^ k - 1 / 2 * (δ / 2 * (1 / 2) ^ k)
    rw [pow_succ]; linarith
  · rw [zero_sub, abs_neg, abs_of_nonneg (by positivity)]
    have : ((1 : ℝ) / 2) ^ k ≤ 1 := pow_le_one₀ (by norm_num) (by norm_num)
    nlinarith
  · rintro ⟨R, n, h⟩
    have hR : ∀ k, R k = 0 := by
      intro k
      induction k with
      | zero => exact h.start.2
      | succ k ih =>
        rcases h.step k with h1 | h1
        · exact h1.2.1
        · rw [h1.2.2.2.1, ih]
    obtain ⟨j, -, -, hj⟩ := budget_rec_progress h 0
    rw [hR] at hj
    have : 0 < η * (δ / 2 * (1 / 2) ^ j) := by positivity
    linarith

end LsSlack

end GlobalizationProofs
