import GlobalizationProofs.FunnelConvergence

/-!
# SF-1: KLV Theorem 1 (h → 0) at hven SQP's quadratic predicted-reduction model

Menu entry SF-1 (`proofs/lean/notes/globalization-menu.md` §1). Code pinned at
`m8-api-round` @ f651ed1f8:

* `pred_df` — hven SQP's predicted reduction of the objective model for the step it judges:
  `detail::predicted_decrease(qp, p) = −(gᵀp + ½ pᵀHp)` (`src/sqp/sqp_solver.cpp:1218-1226`),
  computed ONCE per trial (`sqp_solver.cpp:11415-11416`) into `ctx.pred_df`. This is KLV24's
  quadratic model (6b) evaluated at the full trial step: `Δm_f(d) = −(gᵀd + ½ dᵀWd)`.
* The funnel judge (`src/sqp/globalization/funnel.cpp:33-115`) reads that ONE value in both the
  switching condition Eq. (10) (`pred_df ≥ δ·h_old²`, `funnel.cpp:86`) and the Armijo condition
  Eq. (11) (`f_old − f_new ≥ σ·pred_df`, `funnel.cpp:88-92`). Eq. (8) membership is
  `h_new ≤ τ` (`funnel.cpp:63`), Eq. (12) h-type progress is `h_new ≤ β·τ` (`funnel.cpp:98`),
  Eq. (13) is the width update (`funnel.cpp:109`). Constants are KLV Table 1 verbatim
  (`include/hven/detail/sqp/globalization/funnel.h:90-113`): τ̄ = 100, κ̄ = 1.25, δ = 0.999,
  σ = 1e-4, β = 0.99, κ = 0.5.

**What this file adds on top of the existing convergence layer.** `KLV_theorem1`
(`FunnelConvergence`) already holds for ANY model value read alike by switching and Armijo
(`LSData.model`; the M1 review resolution). This file makes the SQP instantiation a named,
checked artifact:

1. `PredData` — the predicted-reduction ORACLE interface: the abstract `pred_df` as the code
   computes it, with the induced `LSData` reading `m(α) = −pred(α)` in BOTH tests. The two
   axioms KLV Theorem 1 actually uses are visible here:
   - *same model in (10) and (11)*: `toLS` supplies one value to both — made explicit by
     `fStep_iff_code` / `hStep_iff_code` (the Lean tests are exactly the code's tests).
     `klv_cert_needs_shared_model` shows SOME coupling is necessary — arbitrary decoupling is
     insufficient (unrelated values in (10)/(11) break the (17) certificate); it does NOT show
     literal equality logically necessary (weaker order relations could suffice), and it is a
     LOGICAL COUNTERMODEL, impossible in shipped code: C++ reads the one `pred_df` in both
     tests (`funnel.cpp:86`, `:90`);
   - *finiteness*: every oracle value is a real number. The code meets this by the non-finite
     guard (`funnel.cpp:47-52`): a trial with any non-finite judged quantity is rejected before
     any test, so no judged acceptance ever reads a non-finite `pred_df`.
2. `PredData.Quadratic` and `toLS_quadratic` — the SCALAR-RAY quadratic form
   `pred(x, α) = −(α·g(x) + (α²/2)·q(x))` for FIXED `g(x), q(x)`: KLV24 (5b)/(6b) along one ray
   `αd`. **This is NOT the radius-indexed trial family the code produces**: the kernels
   re-solve the QP at each radius and the solutions `p(Δ)` are generally non-collinear, so no
   fixed `(g, q)` satisfies this relation for the code's family (`sqp_solver.cpp:1218-1226`
   recomputes `−(gᵀp + ½pᵀHp)` per trial). It has not been shown that the code family
   satisfies the `Quadratic` hypothesis, and generally it will not.
3. `sqp_funnel_invariant`, `sqp_width_monotone`, **`sqp_KLV_theorem1` — THE SQP result**:
   membership invariant, width monotonicity and h → 0 for reference runs of the funnel with
   the published update (13) at the pred_df oracle, for ANY model value read alike by (10) and
   (11) — which is all KLV Theorem 1 uses (p.338, (16)–(17)). This closes the review's
   linear-model caveat FOR THE SQP ENGINE: nothing in the chain reads a linear model.
   `sqp_KLV_theorem1_scalar_ray` (renamed from `sqp_KLV_theorem1_quadratic` this review round)
   records the scalar-ray special case; its `Quadratic` hypothesis is recorded, not consumed,
   and is not a statement about the code's trial family.

**Code hypotheses (the facts about hven these theorems assume; candidates for asserts/tests)**
H1. `ctx.pred_df` is computed once per judged trial and is the value read by both Eq. (10)
    and Eq. (11) (`sqp_solver.cpp:11415-11416`; `funnel.cpp:86`, `:90`).
H2. Every judged quantity (`f_old`, `f_new`, `h_old`, `h_new`, `pred_df`) is finite at every
    acceptance; the guard `funnel.cpp:47-52` rejects otherwise (the finiteness axiom).
H3. Acceptance is exactly: Eq. (8) necessary (`:63`), then f-type = (10) ∧ (11) with the width
    untouched, h-type = ¬(10) ∧ (12) with update (13) (`:86-110`). Full-step mode
    (`funnel.cpp:58-60`) is DISARMED: an armed judge bypasses every test and is outside this
    relation (menu SF-3); a `kRestore` verdict commits nothing.
H4. The run contains only judged commits and restoration-oracle steps. hven's unjudged commits
    (zero-step short-circuit, warm full-step accepts, the watchdog restore) and its actual
    resume re-base are NOT covered here — they are SF-3/SF-6/SR-1's entries, and the
    conditional run theorems live in `SqpResume`.
H5. Constants: σ = 1e-4 = η > 0, δ = 0.999 > 0, β = 0.99 ∈ (0,1), κ = 0.5 ∈ (0,1),
    τ̄ = 100 > 0, κ̄ = 1.25 > 1 (`funnel.h:90-113`); τ_0 = max(τ̄, κ̄·h_0) (`funnel.cpp:27`).
H6. h = ‖c_E‖₁ + Σ max(0, c_I) ≥ 0 and f is bounded below along the run (KLV24 Assumption 1;
    not checked by any code).
H7. Exact arithmetic: IEEE rounding, overflow of `h_old²` (benign, `funnel.cpp:81-85` comment)
    and tolerance-scaled comparisons are not modelled.
-/

namespace GlobalizationProofs

namespace SqpQuadratic

open Filter Topology

/-- The predicted-reduction oracle as hven SQP's funnel consumes it: `pred x α` is `ctx.pred_df`
for the trial of index `α` from iterate `x` (`α` is the trial-FAMILY index: hven judges the full
step `p(Δ)` of a radius-limited QP, so `α` indexes radii/trials, not a backtracking step size).
Simplified exactly as `LSData` (`Core`): how `pred` is computed is not modelled, only that one
value exists per trial and is a real number (the finiteness axiom; code hypothesis H2). -/
structure PredData (X : Type) where
  meas : X → Meas
  trial : X → ℝ → X
  pred : X → ℝ → ℝ

variable {X : Type}

/-- The line-search data the oracle induces: the model value is `m(α) = −pred(α)` — ONE value,
read by switching and Armijo alike (code hypothesis H1: `ctx.pred_df` is computed once,
`sqp_solver.cpp:11415-11416`, and read at `funnel.cpp:86` and `:90`). -/
def PredData.toLS (D : PredData X) : LSData X :=
  ⟨D.meas, D.trial, fun x α => -(D.pred x α)⟩

/-- The SCALAR-RAY quadratic form: `pred x α = −(α·g(x) + (α²/2)·q(x))` with FIXED
`g(x) = ∇fᵀd`, `q(x) = dᵀWd` — KLV24 (5b)/(6b) along ONE ray `αd`. NOT the code's
radius-indexed trial family: `predicted_decrease(qp, p) = −(gᵀp + ½pᵀHp)`
(`sqp_solver.cpp:1218-1226`) is recomputed at each generally non-collinear `p(Δ)`, so no fixed
`(g, q)` satisfies this relation for that family. -/
def PredData.Quadratic (D : PredData X) (g q : X → ℝ) : Prop :=
  ∀ x α, D.pred x α = -(α * g x + α ^ 2 / 2 * q x)

/-- A scalar-ray quadratic oracle induces quadratic line-search data in the sense of
`LSData.Quadratic` (the same one-ray reading). -/
theorem toLS_quadratic (D : PredData X) {g q : X → ℝ} (h : D.Quadratic g q) :
    D.toLS.Quadratic g q := by
  intro x α
  show -(D.pred x α) = _
  rw [h x α]; ring

/-- The switching test as the code writes it (`funnel.cpp:86`, Eq. (10)):
`pred_df ≥ δ·h_old²`. -/
def CodeSwitching (P : FunnelParams) (D : PredData X) (x : X) (α : ℝ) : Prop :=
  P.δ * (D.meas x).θ ^ 2 ≤ D.pred x α

/-- The Armijo test as the code writes it (`funnel.cpp:88-92`, Eq. (11)):
`f_old − f_new ≥ σ·pred_df`, with σ the shared Armijo constant `η`. -/
def CodeArmijo (η : ℝ) (D : PredData X) (x : X) (α : ℝ) : Prop :=
  η * D.pred x α ≤ (D.meas x).φ - (D.meas (D.trial x α)).φ

/-- **Transcription, f-type.** An `FStep` of the funnel strategy at the induced data is exactly
the code's f-type acceptance: Eq. (8) membership of the trial + the code's (10) + the code's
(11), all reading the ONE oracle value (the shared-model axiom, made definitional). -/
theorem fStep_iff_code (P : FunnelParams) (upd : ℝ → Meas → Meas → ℝ) (η : ℝ) (D : PredData X)
    (st : St X ℝ) (α : ℝ) :
    FStep (P.strategy upd) η D.toLS st α ↔
      (D.meas (D.trial st.x α)).θ ≤ st.s ∧ CodeSwitching P D st.x α ∧ CodeArmijo η D st.x α := by
  simp only [FStep, FunnelParams.strategy, FunnelParams.switching, armijo, curM, trialM,
    PredData.toLS, CodeSwitching, CodeArmijo, neg_neg]
  constructor
  · rintro ⟨h1, h2, h3⟩; exact ⟨h1, h2, by linarith⟩
  · rintro ⟨h1, h2, h3⟩; exact ⟨h1, h2, by linarith⟩

/-- **Transcription, h-type.** An `HStep` is exactly the code's h-type acceptance: Eq. (8)
membership + the code's (10) failing + Eq. (12) `h_new ≤ β·τ` (`funnel.cpp:98`). -/
theorem hStep_iff_code (P : FunnelParams) (upd : ℝ → Meas → Meas → ℝ) (D : PredData X)
    (st : St X ℝ) (α : ℝ) :
    HStep (P.strategy upd) D.toLS st α ↔
      (D.meas (D.trial st.x α)).θ ≤ st.s ∧ ¬ CodeSwitching P D st.x α ∧
        (D.meas (D.trial st.x α)).θ ≤ P.β * st.s := by
  simp only [HStep, FunnelParams.strategy, FunnelParams.switching, curM, trialM,
    PredData.toLS, CodeSwitching, neg_neg]

/-- **Some coupling of the two model values is necessary; arbitrary decoupling is
insufficient.** If switching and Armijo may read UNRELATED model values (here: switching a
value promising descent, Armijo the zero model), the KLV (17) certificate
`σδh² ≤ f_k − f_{k+1}` fails: a step with NO actual objective decrease passes both tests. This
does NOT show literal equality logically necessary — weaker order relations between the two
values could also suffice. **LOGICAL COUNTERMODEL, impossible in shipped code**: hven computes
`ctx.pred_df` once and reads it in both tests (H1; `funnel.cpp:86`, `:90`). Stated for any
funnel constants and any `η > 0`. -/
theorem klv_cert_needs_shared_model (P : FunnelParams) {η : ℝ} (hη : 0 < η) :
    ∃ (cur t : Meas) (m₁ m₂ α : ℝ),
      P.switching cur m₁ α ∧ armijo η cur t m₂ ∧
        ¬ (η * P.δ * cur.θ ^ (2 : ℝ) ≤ cur.φ - t.φ) := by
    refine ⟨⟨1, 0, zero_le_one⟩, ⟨1, 0, zero_le_one⟩, -P.δ, 0, 1, ?_, ?_, ?_⟩
    · show P.δ * (1 : ℝ) ^ 2 ≤ -(-P.δ); norm_num
    · show (0 : ℝ) ≤ 0 + η * 0; norm_num
    · show ¬ (η * P.δ * (1 : ℝ) ^ (2 : ℝ) ≤ 0 - 0)
      rw [Real.one_rpow]
      push Not
      simpa using mul_pos hη P.hδ

section Runs

variable (P : FunnelParams) (η : ℝ) (D : PredData X)

/-- **Funnel membership invariant at the pred_df oracle** (KLV §2.4.2's invariant for hven SQP's
judged commits): along every reference run of the funnel with the published update (13)
(`funnel.cpp:109`), every iterate satisfies `h_k ≤ τ_k`. Instantiates `refRun_invariant`;
no model form is read. -/
theorem sqp_funnel_invariant {seq : ℕ → St X ℝ}
    (hrun : IsRun (RefStep (P.strategy P.klvUpdate) η D.toLS) seq)
    (h0 : FunnelInit P D.toLS (seq 0)) :
    ∀ k, (curM D.toLS (seq k)).θ ≤ (seq k).s := fun k =>
  (refRun_invariant P.klv_lawful hrun (funnel_init_member P D.toLS h0) k).1

/-- **Width monotonicity at the pred_df oracle**: along the same runs, `τ_k ≤ τ_j` for `j ≤ k`. -/
theorem sqp_width_monotone {seq : ℕ → St X ℝ}
    (hrun : IsRun (RefStep (P.strategy P.klvUpdate) η D.toLS) seq)
    (h0 : FunnelInit P D.toLS (seq 0)) :
    ∀ k, ∀ j ≤ k, (seq k).s ≤ (seq j).s := fun k j hj =>
  (refRun_invariant P.klv_lawful hrun (funnel_init_member P D.toLS h0) k).2 j hj

/-- **SF-1 headline: KLV24 Theorem 1 (h → 0) for hven SQP's funnel at the abstract pred_df
oracle.** Along every reference run (update (13), switching (10), the restoration oracle) from
`τ_0 = max(τ̄, κ̄h_0)` with `σ = η > 0` and `f` bounded below: `h(x_k) → 0`. The oracle's two
axioms are all the model facts used: one real value per trial (finiteness, H2), read by both
(10) and (11) (H1; some such coupling is load-bearing: `klv_cert_needs_shared_model`). No
linearity, no quadraticity, no curvature sign is consumed — THE result for hven SQP's
radius-indexed trial family, with `α` the trial index. -/
theorem sqp_KLV_theorem1 (hη : 0 < η) {seq : ℕ → St X ℝ}
    (hrun : IsRun (RefStep (P.strategy P.klvUpdate) η D.toLS) seq)
    (h0 : FunnelInit P D.toLS (seq 0)) (hbdd : ∃ L, ∀ k, L ≤ (curM D.toLS (seq k)).φ) :
    Tendsto (hSeq D.toLS seq) atTop (𝓝 0) :=
  KLV_theorem1 P η D.toLS hη hrun h0 hbdd

/-- **SF-1 at the SCALAR-RAY quadratic model** (renamed from `sqp_KLV_theorem1_quadratic` this
review round): the same conclusion with the one-ray quadratic form stated
(`pred x α = −(α·gᵀd + (α²/2)·dᵀWd)`, KLV24 (5b)/(6b) along `αd`). The hypothesis
`D.Quadratic g q` is recorded, not consumed: the proof is `sqp_KLV_theorem1`, which holds for
any model — negative curvature `q < 0` included. The CODE's radius-indexed trial family has NOT
been shown to satisfy the hypothesis (and generally will not: the per-radius QP solutions are
non-collinear); `sqp_KLV_theorem1` is the result that covers the code's family, with `α` as a
trial index and the model value abstract. -/
theorem sqp_KLV_theorem1_scalar_ray {g q : X → ℝ} (_hquad : D.Quadratic g q) (hη : 0 < η)
    {seq : ℕ → St X ℝ} (hrun : IsRun (RefStep (P.strategy P.klvUpdate) η D.toLS) seq)
    (h0 : FunnelInit P D.toLS (seq 0)) (hbdd : ∃ L, ∀ k, L ≤ (curM D.toLS (seq k)).φ) :
    Tendsto (hSeq D.toLS seq) atTop (𝓝 0) :=
  sqp_KLV_theorem1 P η D hη hrun h0 hbdd

/-- The f-type certificate at the oracle, in the code's own terms: a trial passing the code's
(10) and (11) decreases `f` by at least `σδh_k²` (KLV (17)); this is `klv_cert` re-read through
the transcription. -/
theorem sqp_klv_cert (hη : 0 < η) (x : X) (α : ℝ) (hsw : CodeSwitching P D x α)
    (harm : CodeArmijo η D x α) :
    η * P.δ * (D.meas x).θ ^ (2 : ℝ) ≤ (D.meas x).φ - (D.meas (D.trial x α)).φ := by
  unfold CodeSwitching at hsw
  unfold CodeArmijo at harm
  refine P.klv_cert hη (D.meas x) (D.meas (D.trial x α)) (-(D.pred x α)) α ?_ ?_
  · show P.δ * (D.meas x).θ ^ 2 ≤ -(-(D.pred x α))
    rw [neg_neg]; exact hsw
  · show (D.meas (D.trial x α)).φ ≤ (D.meas x).φ + η * -(D.pred x α)
    linarith

end Runs

end SqpQuadratic

end GlobalizationProofs
