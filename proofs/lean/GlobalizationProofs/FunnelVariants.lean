import GlobalizationProofs.FunnelConvergence

/-!
# G3 counterexamples: where hven's funnel variants lose KLV24 Theorem 1

Each result exhibits a run of the stated relation, from a legitimate initial state (KLV24 (9)),
with the objective bounded below, along which `h(x_k)` does NOT tend to zero. Same scope as `T2`
and `F2`: a run shows that the theorem's hypotheses fail on a legitimate run of the RELATION (the
Lean model of the variant); it is not a claim that hven fails to converge on some problem. The
instances are abstract (`LSData` on a small point type, chosen measure tables), not C² problems;
they show what the acceptance logic alone does and does not guarantee, which is the level at
which KLV24's Theorem 1 argues. All constants are generic: every result holds for every
`FunnelParams` (in particular KLV24 Table 1's and hven's).
-/

namespace GlobalizationProofs

namespace FunnelVariants

open Filter Topology

noncomputable section

variable (P : FunnelParams)

/-- A constant positive sequence does not tend to zero. -/
theorem not_tendsto_of_ge {u : ℕ → ℝ} {a : ℝ} (ha : 0 < a) (h : ∀ k, a ≤ u k) :
    ¬ Tendsto u atTop (𝓝 0) := by
  intro ht
  obtain ⟨N, hN⟩ := eventually_atTop.mp (ht.eventually (gt_mem_nhds ha))
  linarith [hN N le_rfl, h N]

/-! ## (c) The μ-event width wipe with a floor -/

/-- Every point has `h = βτ̄`, `f = 0`; the direction moves to the next point; model slope 0. -/
def wipeD : LSData ℕ where
  meas _ := ⟨P.β * P.τbar, 0, (mul_pos P.hβ0 P.hτbar).le⟩
  trial x _ := x + 1
  model _ α := α * 0

/-- hven's wipe value: `τ` re-derived by (9) from the current `θ` (`FunnelAcceptance::reset_bounds`). -/
def wipeW : ℝ := P.initWidth (P.β * P.τbar)

/-- The run: an h-type step, then a wipe, repeated. -/
def wipeSeq (upd : ℝ → Meas → Meas → ℝ) (k : ℕ) : St ℕ ℝ :=
  ⟨(k + 1) / 2, if k % 2 = 0 then wipeW P else upd (wipeW P) ((wipeD P).meas 0) ((wipeD P).meas 0)⟩

/-- **G3(c), counterexample in the ABSTRACT wipe relation: infinitely many wipes to a value ≥ a
floor.** For every width update `upd`, there is a run whose steps alternate between an accepted
h-type reference step and a wipe that keeps the point and re-derives `τ = max(τ̄, κ̄h)` (the
formula of hven's IPM `FunnelAcceptance::reset_bounds` + next capture,
`src/ipm/ipm_solver_globalization.cpp:1900-1917`), starting from (9), with `f ≡ 0`, along which
`h ≡ βτ̄ > 0`. So in the abstract relation with a positive floor KLV24 Theorem 1 fails;
`wipe_theorem1` shows a vanishing wipe bound (or finitely many wipes) suffices there.
NOT an hven execution: the relation allows a wipe after every step, while hven wipes only at a
μ-event (`src/ipm/ipm_solver.cpp:4454-4456`) under its governor's schedule; at a monotone-advance
event the gate `sub_err ≤ 10μ` holds (`src/ipm/ipm_solver_globalization.cpp:1293`, `:2385`;
all four IPM anchors @ f651ed1f8 [ANCHOR-DRIFT 2026-12-14: re-anchored from a1bcf9a30
`:1904-1921`, `ipm_solver.cpp:4416-4418`, `:1297`, `:2389`; cited lines unchanged]), and
`φ_μ` changes across events where this instance keeps `f` fixed. Reachability in one solve: the
number of μ-events is bounded only by the iteration budget (`max_iterations`), so "infinitely many
wipes" is a statement about the budget-free idealization, not about one shipped solve. -/
theorem wipe_floor_counterexample (upd : ℝ → Meas → Meas → ℝ) (η : ℝ) :
    FunnelInit P (wipeD P) (wipeSeq P upd 0) ∧
    (∀ k, RefStep (P.strategy upd) η (wipeD P) (wipeSeq P upd k) (wipeSeq P upd (k + 1)) ∨
      ((wipeSeq P upd (k + 1)).x = (wipeSeq P upd k).x ∧
        (curM (wipeD P) (wipeSeq P upd (k + 1))).θ ≤ (wipeSeq P upd (k + 1)).s ∧
        (wipeSeq P upd (k + 1)).s = P.initWidth (curM (wipeD P) (wipeSeq P upd (k + 1))).θ)) ∧
    (∀ k, (curM (wipeD P) (wipeSeq P upd k)).φ = 0) ∧
    ¬ Tendsto (hSeq (wipeD P) (wipeSeq P upd)) atTop (𝓝 0) := by
  have hpos : 0 < P.β * P.τbar := mul_pos P.hβ0 P.hτbar
  have hW : P.τbar ≤ wipeW P := le_max_left _ _
  have hθW : P.β * P.τbar ≤ wipeW P := le_trans (by nlinarith [P.hβ1, P.hτbar]) hW
  refine ⟨rfl, fun k => ?_, fun _ => rfl, not_tendsto_of_ge hpos (fun _ => le_rfl)⟩
  obtain ⟨j, rfl | rfl⟩ := Nat.even_or_odd' k
  · left
    have e0 : wipeSeq P upd (2 * j) = ⟨j, wipeW P⟩ := by
      simp only [wipeSeq, show (2 * j + 1) / 2 = j by omega, show 2 * j % 2 = 0 by omega,
        ↓reduceIte]
    have e1 : wipeSeq P upd (2 * j + 1) =
        ⟨(wipeD P).trial j ((1 / 2 : ℝ) ^ 0),
          upd (wipeW P) ((wipeD P).meas j) ((wipeD P).meas ((wipeD P).trial j ((1 / 2 : ℝ) ^ 0)))⟩ := by
      simp only [wipeSeq, show (2 * j + 1 + 1) / 2 = j + 1 by omega,
        show (2 * j + 1) % 2 = 1 by omega, wipeD]
      rfl
    rw [e0, e1]
    refine RefStep.h (σ := P.strategy upd) ⟨j, wipeW P⟩ _ (by norm_num) ⟨?_, ?_, ?_⟩
    · exact hθW
    · show ¬ (P.δ * (P.β * P.τbar) ^ 2 ≤ -((1 / 2 : ℝ) ^ 0 * 0))
      have := mul_pos P.hδ (pow_pos hpos 2)
      simp only [mul_zero, neg_zero, not_le]; exact this
    · show P.β * P.τbar ≤ P.β * wipeW P
      exact mul_le_mul_of_nonneg_left hW P.hβ0.le
  · right
    simp only [wipeSeq, show (2 * j + 1 + 1 + 1) / 2 = j + 1 by omega,
      show (2 * j + 1 + 1) / 2 = j + 1 by omega, show (2 * j + 1 + 1) % 2 = 0 by omega,
      ↓reduceIte, curM, wipeD]
    exact ⟨trivial, hθW, rfl⟩

/-! ## (d) A HYPOTHETICAL candidate-relative resume gate (not hven's)

The relation below measures restoration progress against a REJECTED TRIAL. hven does not: its
reduction gate reads the violation at the REQUESTING iterate (`SqpResume.HvenResume`, and
`sqp_solver.cpp:7613` at `af040ad00`), and a rejected trial only ever seeds the phase's start
point, and only if its violation is below the requesting iterate's (`sqp_solver.cpp:7615-7673` at
`af040ad00`; re-anchored 2026-12-18 from `:7361-7364`, `:7366-7424` @ f651ed1f8, which were
re-anchored 2026-12-14 from a1bcf9a30 `:7263-7266`, `:7268-7326`; cited lines unchanged), which
the large candidate `c` of the run below would fail. The counterexamples in this section are
therefore statements about a hypothetical candidate-relative, uncapped rule. They were stated in an
earlier revision as statements about hven; an independent review found that attribution wrong, and
it is withdrawn. Under hven's actual gate the shipped floored re-base (`gate_contract_floor`; the
floor is inactive from inside, `gate_floor_inactive`), the bare Eq. (13) re-base, the clamp and
FL02's cut all contract from a point inside the funnel (`SqpResume`). -/

/-- A HYPOTHETICAL reduction resume whose progress test is relative to a rejected trial at `α`:
adopt any `y` with `h(y) ≤ (1/10)·h(trial)` and `h(y) < τ` (FL02's guard), and re-base by `R`.
Not hven's gate (see the section note). -/
def CandidateRelativeResume {X : Type} (σ : Strategy ℝ) (η : ℝ) (D : LSData X) (R : ℝ → ℝ → ℝ)
    (st st' : St X ℝ) : Prop :=
  ∃ y α, 0 < α ∧ ¬ Acceptable σ η D st α ∧ (D.meas y).θ ≤ (1 / 10) * (trialM D st α).θ ∧
    (D.meas y).θ < st.s ∧ st' = ⟨y, R st.s (D.meas y).θ⟩

/-- Points of the resume counterexample: `a j` (resumed iterates), `b j` (after an f-type step),
`c` (the rejected candidate restoration starts from). -/
inductive Pt
  | a (j : ℕ)
  | b (j : ℕ)
  | c

/-- `t_j = 1 + 2^{-j}`: strictly decreasing, in `(1, 2]`. -/
def tt (j : ℕ) : ℝ := 1 + (1 / 2 : ℝ) ^ j

theorem tt_ge (j : ℕ) : 1 ≤ tt j := by unfold tt; linarith [pow_nonneg (by norm_num : (0 : ℝ) ≤ 1 / 2) j]
theorem tt_le (j : ℕ) : tt j ≤ 2 := by
  unfold tt; linarith [pow_le_one₀ (by norm_num : (0 : ℝ) ≤ 1 / 2) (by norm_num : (1 / 2 : ℝ) ≤ 1) (n := j)]
theorem tt_lt (j : ℕ) : tt (j + 1) < tt j := by
  unfold tt; rw [pow_succ]; linarith [pow_pos (by norm_num : (0 : ℝ) < 1 / 2) j]

/-- The widths of the run under re-base rule `R`. -/
def TT (R : ℝ → ℝ → ℝ) : ℕ → ℝ
  | 0 => P.initWidth (tt 0)
  | j + 1 => R (TT R j) (tt (j + 1))

/-- The candidate's violation, larger than every width of the run. -/
def Θc (R : ℝ → ℝ → ℝ) : ℝ := 10 * |TT P R 0| + 20

/-- Slope of the linear model at each point of the run. -/
def resSlope : Pt → ℝ
  | .a j => -(P.δ * tt j ^ 2)
  | _ => 0

def resD (R : ℝ → ℝ → ℝ) : LSData Pt where
  meas
    | .a j => ⟨tt j, 0, by linarith [tt_ge j]⟩
    | .b j => ⟨tt j, -(P.δ * tt j ^ 2), by linarith [tt_ge j]⟩
    | .c => ⟨Θc P R, 0, by unfold Θc; positivity⟩
  trial
    | .a j, _ => .b j
    | .b _, _ => .c
    | .c, _ => .c
  model x α := α * resSlope P x

def resSeq (R : ℝ → ℝ → ℝ) (k : ℕ) : St Pt ℝ :=
  if k % 2 = 0 then ⟨.a (k / 2), TT P R (k / 2)⟩ else ⟨.b (k / 2), TT P R (k / 2)⟩

/-- **Counterexample for the HYPOTHETICAL candidate-relative, uncapped resume rule.** For every
re-base rule `R` that keeps the resumed point inside a non-widened funnel when `1 ≤ h_r < τ` (the
Eq. (13) re-base, the clamp and FL02's cut under its own guard all do) and every Armijo constant
`η ∈ (0, 1]`, there is a run alternating an f-type reference step of the published funnel with a
`CandidateRelativeResume`, from (9), with `f ≥ −4δ`, along which `h ≥ 1` forever. It needs the
gate to be relative to a large rejected trial and the resumes to recur without bound; hven's gate
is relative to the requesting iterate and its resumes are capped per solve, so this is not an
hven run. -/
theorem candResume_counterexample (R : ℝ → ℝ → ℝ)
    (hR : ∀ τ h, 1 ≤ h → h < τ → h ≤ R τ h ∧ R τ h ≤ τ) {η : ℝ} (hη1 : η ≤ 1) :
    FunnelInit P (resD P R) (resSeq P R 0) ∧
    (∀ k, RefStep (P.strategy P.klvUpdate) η (resD P R) (resSeq P R k) (resSeq P R (k + 1)) ∨
      CandidateRelativeResume (P.strategy P.klvUpdate) η (resD P R) R (resSeq P R k) (resSeq P R (k + 1))) ∧
    (∀ k, -(4 * P.δ) ≤ (curM (resD P R) (resSeq P R k)).φ) ∧
    (∀ k, 1 ≤ (curM (resD P R) (resSeq P R k)).θ) ∧
    ¬ Tendsto (hSeq (resD P R) (resSeq P R)) atTop (𝓝 0) := by
  have hinv : ∀ j, tt j ≤ TT P R j ∧ TT P R j ≤ TT P R 0 := by
    intro j
    induction j with
    | zero =>
      refine ⟨?_, le_rfl⟩
      show tt 0 ≤ max P.τbar (P.κbar * tt 0)
      exact le_max_of_le_right (by nlinarith [P.hκbar, tt_ge 0])
    | succ j ih =>
      have := hR (TT P R j) (tt (j + 1)) (tt_ge _) (lt_of_lt_of_le (tt_lt j) ih.1)
      exact ⟨this.1, le_trans this.2 ih.2⟩
  have hT0 : 0 ≤ TT P R 0 := le_trans (by linarith [tt_ge 0]) (hinv 0).1
  have hΘ : ∀ j, TT P R j < Θc P R := by
    intro j; unfold Θc; rw [abs_of_nonneg hT0]; linarith [(hinv j).2]
  have hφ : ∀ k, (curM (resD P R) (resSeq P R k)).φ = 0 ∨
      ∃ j, (curM (resD P R) (resSeq P R k)).φ = -(P.δ * tt j ^ 2) := by
    intro k; unfold resSeq; split_ifs
    · exact Or.inl rfl
    · exact Or.inr ⟨k / 2, rfl⟩
  have hθ : ∀ k, 1 ≤ (curM (resD P R) (resSeq P R k)).θ := by
    intro k; unfold resSeq; split_ifs
    · exact tt_ge _
    · exact tt_ge _
  refine ⟨?_, fun k => ?_, fun k => ?_, hθ, not_tendsto_of_ge one_pos hθ⟩
  · rfl
  · obtain ⟨j, rfl | rfl⟩ := Nat.even_or_odd' k
    · left
      have e0 : resSeq P R (2 * j) = ⟨.a j, TT P R j⟩ := by
        simp only [resSeq, show 2 * j % 2 = 0 by omega, show 2 * j / 2 = j by omega, ↓reduceIte]
      have e1 : resSeq P R (2 * j + 1) = ⟨(resD P R).trial (.a j) 1, TT P R j⟩ := by
        simp only [resSeq, show (2 * j + 1) % 2 = 1 by omega, show (2 * j + 1) / 2 = j by omega]
        rfl
      rw [e0, e1]
      refine RefStep.f (σ := P.strategy P.klvUpdate) _ 1 one_pos ⟨(hinv j).1, ?_, ?_⟩
      · show P.δ * tt j ^ 2 ≤ -(1 * -(P.δ * tt j ^ 2)); linarith
      · show -(P.δ * tt j ^ 2) ≤ 0 + η * (1 * -(P.δ * tt j ^ 2))
        nlinarith [mul_nonneg P.hδ.le (sq_nonneg (tt j)), mul_nonneg (sub_nonneg.mpr hη1)
          (mul_nonneg P.hδ.le (sq_nonneg (tt j)))]
    · right
      have e1 : resSeq P R (2 * j + 1) = ⟨.b j, TT P R j⟩ := by
        simp only [resSeq, show (2 * j + 1) % 2 = 1 by omega, show (2 * j + 1) / 2 = j by omega]
        rfl
      have e2 : resSeq P R (2 * j + 1 + 1) = ⟨.a (j + 1), TT P R (j + 1)⟩ := by
        simp only [resSeq, show (2 * j + 1 + 1) % 2 = 0 by omega,
          show (2 * j + 1 + 1) / 2 = j + 1 by omega, ↓reduceIte]
      rw [e1, e2]
      refine ⟨.a (j + 1), 1, one_pos, ?_, ?_, ?_, rfl⟩
      · have hout : ¬ (Θc P R ≤ TT P R j) := not_le.mpr (hΘ j)
        rintro (hf | hh)
        · exact hout hf.1
        · exact hout hh.1
      · show tt (j + 1) ≤ 1 / 10 * Θc P R
        unfold Θc; rw [abs_of_nonneg hT0]; linarith [tt_le (j + 1)]
      · exact lt_of_lt_of_le (tt_lt j) (hinv j).1
  · have hδ := P.hδ
    rcases hφ k with h | ⟨j, h⟩
    · rw [h]; linarith
    · have h4 : tt j ^ 2 ≤ 4 := by nlinarith [tt_le j, tt_ge j]
      rw [h]; nlinarith [mul_le_mul_of_nonneg_left h4 hδ.le]

/-- The candidate-relative rule with the Eq. (13) re-base (hypothetical; not hven's gate). -/
theorem candResume_rebase_counterexample {η : ℝ} (hη1 : η ≤ 1) :
    ¬ Tendsto (hSeq (resD P P.rebase) (resSeq P P.rebase)) atTop (𝓝 0) ∧
    ∀ k, RefStep (P.strategy P.klvUpdate) η (resD P P.rebase) (resSeq P P.rebase k)
        (resSeq P P.rebase (k + 1)) ∨
      CandidateRelativeResume (P.strategy P.klvUpdate) η (resD P P.rebase) P.rebase
        (resSeq P P.rebase k) (resSeq P P.rebase (k + 1)) := by
  have := candResume_counterexample P P.rebase
    (fun τ h _ hlt => ⟨P.rebase_member τ h hlt.le, (P.rebase_le_iff τ h).mpr hlt.le⟩) hη1
  exact ⟨this.2.2.2.2, this.2.1⟩

/-- The candidate-relative rule with the clamp (hypothetical; not hven's gate). -/
theorem candResume_clamp_counterexample {η : ℝ} (hη1 : η ≤ 1) :
    ¬ Tendsto (hSeq (resD P P.clampRebase) (resSeq P P.clampRebase)) atTop (𝓝 0) ∧
    ∀ k, RefStep (P.strategy P.klvUpdate) η (resD P P.clampRebase) (resSeq P P.clampRebase k)
        (resSeq P P.clampRebase (k + 1)) ∨
      CandidateRelativeResume (P.strategy P.klvUpdate) η (resD P P.clampRebase) P.clampRebase
        (resSeq P P.clampRebase k) (resSeq P P.clampRebase (k + 1)) := by
  have := candResume_counterexample P P.clampRebase
    (fun τ h _ hlt => ⟨(P.clamp_member_iff τ h).mpr hlt.le, P.clamp_le τ h⟩) hη1
  exact ⟨this.2.2.2.2, this.2.1⟩

/-- The candidate-relative rule with FL02's cut `max(h_r, τ/10)` under FL02's guard `h_r < τ`
(hypothetical; not hven's gate). -/
theorem candResume_flcut_counterexample {η : ℝ} (hη1 : η ≤ 1) :
    ¬ Tendsto (hSeq (resD P FunnelParams.flCut) (resSeq P FunnelParams.flCut)) atTop (𝓝 0) ∧
    ∀ k, RefStep (P.strategy P.klvUpdate) η (resD P FunnelParams.flCut)
        (resSeq P FunnelParams.flCut k) (resSeq P FunnelParams.flCut (k + 1)) ∨
      CandidateRelativeResume (P.strategy P.klvUpdate) η (resD P FunnelParams.flCut) FunnelParams.flCut
        (resSeq P FunnelParams.flCut k) (resSeq P FunnelParams.flCut (k + 1)) := by
  have := candResume_counterexample P FunnelParams.flCut
    (fun τ h h1 hlt => ⟨FunnelParams.flCut_member τ h,
      FunnelParams.flCut_le τ h (by linarith) hlt.le⟩) hη1
  exact ⟨this.2.2.2.2, this.2.1⟩

/-! ## (b) W&B05-form switching without a slope bound -/

variable (Q : FilterParams)

/-- Decrease `d_k = 2^{-k}`; step `α_k = (d_k^{s_f}/(2δ))^{1/(s_f−1)}`; slope `−d_k/α_k`. -/
def wbd (k : ℕ) : ℝ := (1 / 2 : ℝ) ^ k
def wbα (k : ℕ) : ℝ := (wbd k ^ Q.sφ / (2 * Q.δ)) ^ (1 / (Q.sφ - 1))

theorem wbd_pos (k : ℕ) : 0 < wbd k := pow_pos (by norm_num) k
theorem wbα_pos (k : ℕ) : 0 < wbα Q k :=
  Real.rpow_pos_of_pos (div_pos (Real.rpow_pos_of_pos (wbd_pos k) _) (mul_pos two_pos Q.hδ)) _

/-- The slope of the run's linear model, `−d_k/α_k`. -/
def wbSlope (k : ℕ) : ℝ := -(wbd k / wbα Q k)

def wbD : LSData ℕ where
  meas k := ⟨1, 2 * wbd k, zero_le_one⟩
  trial x _ := x + 1
  model k α := α * wbSlope Q k

theorem wbD_linear : (wbD Q).Linear (wbSlope Q) := fun _ _ => rfl

/-- **G3(b), counterexample: the W&B05 (9) switching form without a slope bound.** For every
`s_f > 1` and Armijo constant `η ∈ (0, 1]` there is a run of f-type reference steps of the
funnel with W&B05-form switching (any width update), from (9), with `f ≥ 0`, along which
`h ≡ 1`. The step sizes `α_k → 0` while `(9)` keeps holding, which needs `|g_kᵀd_k| → ∞`; so by
`wb_theorem1` the slope along the run is unbounded — for the UNRESTRICTED relation a slope bound
or a positive accepted-step floor is necessary. Not an hven execution: hven's capped ladder
accepts only `α ∈ {r^j : j < N}`, so its accepted step sizes cannot tend to zero; with a sound
fallback that floor already gives a certificate (`wb_cert_alphaMin`). Contrast KLV24 (10), whose
certificate needs no slope bound (`KLV_theorem1`). -/
theorem wb_unbounded_slope_counterexample (upd : ℝ → Meas → Meas → ℝ) (hs : 1 < Q.sφ) {η : ℝ}
    (hη1 : η ≤ 1) :
    FunnelInit P (wbD Q) (⟨0, P.initWidth 1⟩ : St ℕ ℝ) ∧
    IsRun (RefStep (P.strategyS Q.switching upd) η (wbD Q)) (fun k => ⟨k, P.initWidth 1⟩) ∧
    (∀ k, 0 ≤ (curM (wbD Q) (⟨k, P.initWidth 1⟩ : St ℕ ℝ)).φ) ∧
    ¬ Tendsto (hSeq (wbD Q) (fun k => (⟨k, P.initWidth 1⟩ : St ℕ ℝ))) atTop (𝓝 0) := by
  refine ⟨rfl, fun k => ?_, fun k => by show 0 ≤ 2 * wbd k; linarith [wbd_pos k],
    not_tendsto_of_ge one_pos (fun _ => le_rfl)⟩
  have hα := wbα_pos Q k
  have hd := wbd_pos k
  have hm : wbα Q k * wbSlope Q k = -wbd k := by
    show wbα Q k * -(wbd k / wbα Q k) = -wbd k
    field_simp
  refine RefStep.f (σ := P.strategyS Q.switching upd) (⟨k, P.initWidth 1⟩ : St ℕ ℝ) (wbα Q k) hα
    ⟨?_, ?_, ?_⟩
  · show (1 : ℝ) ≤ max P.τbar (P.κbar * 1)
    exact le_max_of_le_right (by linarith [P.hκbar])
  · show wbα Q k * wbSlope Q k < 0 ∧
      Q.δ * (1 : ℝ) ^ Q.sθ < (-(wbα Q k * wbSlope Q k)) ^ Q.sφ * wbα Q k ^ (1 - Q.sφ)
    rw [hm, neg_neg, Real.one_rpow, mul_one]
    refine ⟨by linarith, ?_⟩
    have hA : 0 < wbd k ^ Q.sφ / (2 * Q.δ) :=
      div_pos (Real.rpow_pos_of_pos hd _) (mul_pos two_pos Q.hδ)
    have hpow : wbα Q k ^ (1 - Q.sφ) = (wbd k ^ Q.sφ / (2 * Q.δ))⁻¹ := by
      unfold wbα
      rw [← Real.rpow_mul hA.le, show 1 / (Q.sφ - 1) * (1 - Q.sφ) = -1 by
        field_simp [show Q.sφ - 1 ≠ 0 by linarith]; ring, Real.rpow_neg_one]
    rw [hpow, inv_div, mul_div_assoc', mul_div_cancel_left₀ _ (Real.rpow_pos_of_pos hd _).ne']
    linarith [Q.hδ]
  · show 2 * wbd (k + 1) ≤ 2 * wbd k + η * (wbα Q k * wbSlope Q k)
    rw [hm]
    have : wbd (k + 1) = wbd k / 2 := by unfold wbd; rw [pow_succ]; ring
    rw [this]; nlinarith

include P in
/-- The slope along the counterexample run is unbounded (by `wb_theorem1`). -/
theorem wb_counterexample_slope_unbounded (hs : 1 < Q.sφ) {η : ℝ} (hη : 0 < η) (hη1 : η ≤ 1) :
    ¬ ∃ M, 0 < M ∧ ∀ k, |wbSlope Q k| ≤ M := by
  rintro ⟨M, hM, hb⟩
  obtain ⟨hi, hr, hf, hn⟩ := wb_unbounded_slope_counterexample P Q P.maxUpdate hs hη1
  exact hn (wb_theorem1 P η (wbD Q) Q P.maxUpdate P.max_lawful
    (fun τ cur t hc hp => P.max_contract τ cur t hc hp) hη hM (wbD_linear Q) hr hi ⟨0, hf⟩
    (fun k => hb k))

end

end FunnelVariants

end GlobalizationProofs
