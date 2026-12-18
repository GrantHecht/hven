import GlobalizationProofs.SqpCriticality
import GlobalizationProofs.FilterFeasibility

/-!
# IF-2: the filter / WB05 instantiation of the CriticalityRun skeleton

IF-2 was RELEASED statements-first on 2026-12-14 (decided on the SQ-1 hand-back review);
the statement review (same day) then APPROVED THE PROOFS in the order PM → T2b → T2 → T3 →
T3c → T10 → T5, and this file now holds them all, green (status and the per-theorem
FilterParams field table: `proofs/lean/notes/filter-criticality-statements.md` §8). Every
theorem is a CONDITIONAL SCHEMA over the IL rows of that document's §4 — hypotheses about
the oracle run, not claims the shipped solver satisfies them.

**Judged against WB05 only** (Wächter & Biegler, SIAM J. Optim. 16(1):1–31 (2005), the line
search filter method's global convergence analysis; display and lemma numbers cited are that
paper's). No KLV26/funnel material appears here or in the statements document — the funnel
instantiation is SQ-1 (`SqpCriticality`); the skeleton (`CriticalityRun`, `CritData`,
`Certified`) is shared, exactly as it was built to be.

The criticality oracle `crit` is read as WB05 (24), `χ(x_k) = ‖p_k‖₂` (the tangential
component of the decomposed step). The per-step decrease certificate is WB05 Lemma 2's
conclusion — the uniformly negative model slope `m_k(α) ≤ −ε₂·α`, i.e. `ε₂·α ≤ pred(α)` —
instantiating the skeleton's abstract certificate slot (`Wb05Cert` below); WB05's committed-step
decrease (Lemma 5's (31)) is already green as `wb_cert` / `filter_step_class`
(`FunnelConvergence` / `FilterFeasibility`) and is NOT duplicated. The feasibility half,
WB05 Theorem 1, is already green as `WB_theorem1`; `wb_crit_run_theta_tendsto` below carries
it over to classified runs — outcome (51a) of WB05 Theorem 2.

Hypotheses IL1–IL7 (constants, anchors @ f651ed1f8, assert shapes, and the per-accept-type
IPM findings) live in the statements document, §4–§5.
-/

namespace GlobalizationProofs

namespace FilterCriticality

open Filter Topology SqpQuadratic SqpCriticality SqpCriticality.CriticalityRun

variable {X : Type}

/-- **IF-2's per-step decrease certificate** (WB05 Lemma 2's conclusion at the oracle): the
model slope is uniformly negative on the activated set — `m_k(α) ≤ −ε₂·α` for all trial step
sizes, i.e. `ε₂·α ≤ pred(α)` with `pred = −m`. The χ slot of the skeleton's certificate
signature is unused: activation (`χ_k ≥ ε`, `θ_k ≤ ε₁`) is carried by the theorems' gates,
matching WB05 Lemma 2's own hypothesis shape. WB05 proves the conclusion from Assumptions
(G2)–(G5); at the oracle it is a HYPOTHESIS (IL2) — the uniformity over `k` of `ε₁, ε₂` is
where the constraint qualification and compactness enter, exactly as SQ-1's L3 row records
for the funnel side. -/
def Wb05Cert (ε₂ : ℝ) : ℝ → ℝ → ℝ → Prop := fun _χ α pred => ε₂ * α ≤ pred

/-- **IF2-T1 — WB05 Theorem 2 outcome (51a) for classified runs**: a `CriticalityRun` of the
filter strategy is a reference filter run (`isRun`), so WB05 Theorem 1 applies verbatim —
`θ(x_k) → 0` under `η > 0`, the linear model (10) with bounded slope (Lemma 1), and `φ`
bounded below along the run. -/
theorem wb_crit_run_theta_tendsto
    (P : FilterParams) (D : CritData X) {η : ℝ} (hη : 0 < η)
    (R : CriticalityRun (P.strategy P.openRegion) η D)
    (h0 : FilterInit P D.toLS (R.seq 0))
    {M : ℝ} (hM : 0 < M) {s : X → ℝ} (hlin : D.toLS.Linear s)
    (hbdd : ∃ L, ∀ k, L ≤ (curM D.toLS (R.seq k)).φ)
    (hslope : ∀ k, |s (R.seq k).x| ≤ M) :
    Tendsto (hSeq D.toLS R.seq) atTop (𝓝 0) :=
  WB_theorem1 P η D.toLS hη hM hlin R.isRun h0 hbdd hslope

/-- **Monotone-trial membership** (the WB05 (19)/(42)/(43) route, the filter-admissibility
step of Lemma 9): a trial no worse than the current pair in BOTH coordinates inherits the
current pair's admissibility to an up-closed filter. This is the membership mechanism of the
acceptance-window statement IF2-T2. -/
theorem mem_of_pair_le {F : Set (ℝ × ℝ)} (hup : FilterParams.UpClosed F)
    {cur t : Meas} (hcur : cur.pair ∉ F) (hθ : t.θ ≤ cur.θ) (hφ : t.φ ≤ cur.φ) :
    t.pair ∉ F :=
  fun hin => hcur (hup t.pair hin cur.pair hθ hφ)

/-- The oracle's model value, spelled out (`PredData.toLS`): `m(α) = −pred(α)`. -/
theorem toLS_model (D : CritData X) (x : X) (α : ℝ) : D.toLS.model x α = -(D.pred x α) := rfl

/-- The rpow bookkeeping under the slope certificate: `c·α ≤ p` with `c, α > 0` gives
`c^q·α ≤ p^q·α^{1−q}` for `q ≥ 0` — the step that turns WB05 (9)'s right side into a linear
function of α (used by IF2-T2's switching clause and IF2-T10's h-exclusion). -/
theorem cert_rpow_bound {c α p q : ℝ} (hc : 0 < c) (hα : 0 < α) (hq : 0 ≤ q)
    (h : c * α ≤ p) : c ^ q * α ≤ p ^ q * α ^ (1 - q) := by
  have h1 : (c * α) ^ q ≤ p ^ q := Real.rpow_le_rpow (by positivity) h hq
  have h2 : (c * α) ^ q = c ^ q * α ^ q := Real.mul_rpow hc.le hα.le
  have h3 : α ^ q * α ^ (1 - q) = α := by
    rw [← Real.rpow_add hα, show q + (1 - q) = 1 by ring, Real.rpow_one]
  calc c ^ q * α = c ^ q * (α ^ q * α ^ (1 - q)) := by rw [h3]
    _ = (c * α) ^ q * α ^ (1 - q) := by rw [h2]; ring
    _ ≤ p ^ q * α ^ (1 - q) := mul_le_mul_of_nonneg_right h1 (Real.rpow_nonneg hα.le _)

/-- WB05 (9) under the LINEAR model (N1, the route set at statement review, 2026-12-14): for `α > 0` and slope `s < 0`,
`(−(α·s))^{s_φ}·α^{1−s_φ} = (−s)^{s_φ}·α` — the switching threshold is a strictly increasing
linear function of α, so (9) at an accepted rung implies (9) at every larger rung. -/
theorem switch_rpow_linear {α s q : ℝ} (hα : 0 < α) (hs : s < 0) :
    (-(α * s)) ^ q * α ^ (1 - q) = (-s) ^ q * α := by
  have h1 : -(α * s) = α * -s := by ring
  have h2 : α ^ q * α ^ (1 - q) = α := by
    rw [← Real.rpow_add hα, show q + (1 - q) = 1 by ring, Real.rpow_one]
  rw [h1, Real.mul_rpow hα.le (by linarith : (0:ℝ) ≤ -s)]
  calc α ^ q * (-s) ^ q * α ^ (1 - q) = (-s) ^ q * (α ^ q * α ^ (1 - q)) := by ring
    _ = (-s) ^ q * α := by rw [h2]

/-- **IF2-PM (WB05 Lemma 4 (29) at the oracle): the filter's θ-margin stays positive** along a
classified filter run. Review note N2: `hL4` (WB05 (28), a hypothesis here as in
`filter_step_cases`) is gated by `α ≤ 1` like every per-trial row; the committed-rung bound
`hΔ1` (from IL6's ladder, `r^j ≤ 1`) feeds that gate at the committed rung. Induction:
`F_0`'s margin is `θmax` (positive since `FilterInit` gives `0 ≤ θ_0 < θmax`); f-steps keep
the filter; h-steps and restores augment by the open region of a point with `θ > 0` — for
h-steps via `hL4` (at `θ = 0` the model is negative, so (9) holds and `HStep`'s ¬(9) clause
is contradicted), for restores from `r_coh` — and the new margin is `min τ ((1−γθ)·θ)`. -/
theorem wb_crit_run_pos_margin
    (P : FilterParams) (D : CritData X) {η : ℝ}
    (R : CriticalityRun (P.strategy P.openRegion) η D)
    (h0 : FilterInit P D.toLS (R.seq 0))
    (hL4 : ∀ k, (curM D.toLS (R.seq k)).θ = 0 →
      ∀ α, 0 < α → α ≤ 1 → D.toLS.model (R.seq k).x α < 0)
    (hΔ1 : ∀ k, R.Δ k ≤ 1) :
    ∀ k, ∃ τ, 0 < τ ∧ ∀ m : Meas, m.θ < τ → m.pair ∉ (R.seq k).s := by
  intro k
  induction k with
  | zero =>
    refine ⟨P.θmax, ?_, ?_⟩
    · have := (curM D.toLS (R.seq 0)).θ_nonneg
      linarith [h0.2]
    · intro m hm
      rw [h0.1]
      exact fun h => absurd h (not_le.mpr hm)
  | succ n ih =>
    obtain ⟨τ, hτ, hmargin⟩ := ih
    -- the open-region augmentation at a θ > 0 point keeps a positive margin
    have haug : ∀ (hθpos : 0 < (curM D.toLS (R.seq n)).θ),
        ∃ τ', 0 < τ' ∧ ∀ m : Meas, m.θ < τ' →
          m.pair ∉ (R.seq n).s ∪ P.openRegion (curM D.toLS (R.seq n)) := by
      intro hθpos
      refine ⟨min τ ((1 - P.γθ) * (curM D.toLS (R.seq n)).θ),
        lt_min hτ (mul_pos (by linarith [P.hγθ1]) hθpos), ?_⟩
      intro m hm
      rintro (h | h)
      · exact hmargin m (lt_of_lt_of_le hm (min_le_left _ _)) h
      · exact absurd h.1 (not_lt.mpr (le_of_lt (lt_of_lt_of_le hm (min_le_right _ _))))
    cases hn : R.kind n with
    | fStep =>
      obtain ⟨_, heq⟩ := R.f_coh n hn
      rw [heq]
      exact ⟨τ, hτ, hmargin⟩
    | hStep =>
      obtain ⟨hstep, heq⟩ := R.h_coh n hn
      have hθpos : 0 < (curM D.toLS (R.seq n)).θ := by
        rcases (curM D.toLS (R.seq n)).θ_nonneg.lt_or_eq with h | h
        · exact h
        · exfalso
          apply hstep.2.1
          have hm := hL4 n h.symm (R.Δ n) (R.Δ_pos n) (hΔ1 n)
          refine ⟨hm, ?_⟩
          rw [← h, Real.zero_rpow (by linarith [P.hsθ]), mul_zero]
          exact mul_pos (Real.rpow_pos_of_pos (by linarith) _)
            (Real.rpow_pos_of_pos (R.Δ_pos n) _)
      rw [heq]
      exact haug hθpos
    | restore =>
      obtain ⟨y, hθpos, _, _, heq⟩ := R.r_coh n hn
      rw [heq]
      exact haug hθpos

/-- **IF2-T2b: the backtracking ladder floor** (first accepted rung, ladder from α = 1;
the filter-side analogue of SQ-1's ladder lemma — no `Δstart` binder, no compatibility
clause). Every rung before the first accepted one sits strictly above the window top `hi`
(the factor-r ladder cannot step over a window wider than one shrink, `hgap`), so the
committed rung is at most one shrink below it: `r·hi ≤ r^j`. -/
theorem wb_ladder_floor {r lo hi : ℝ} (hr0 : 0 < r) (hr1 : r < 1)
    (hhi : 0 < hi) (hhi1 : hi ≤ 1) (hgap : lo < r * hi)
    (Acc : ℝ → Prop) (hAcc : ∀ α, 0 < α → lo < α → α ≤ hi → Acc α)
    {j : ℕ} (hleast : ∀ i < j, ¬ Acc (r ^ i)) :
    r * hi ≤ r ^ j := by
  have key : ∀ i, i < j → hi < r ^ i := by
    intro i
    induction i with
    | zero =>
      intro hij
      by_contra hcon
      have h1 : (1:ℝ) ≤ hi := by simpa using not_lt.mp hcon
      have hAcc0 : Acc (r ^ 0) := by
        have : Acc 1 := hAcc 1 one_pos (by nlinarith) h1
        simpa using this
      exact hleast 0 hij hAcc0
    | succ i ih =>
      intro hij
      have hi' := ih (Nat.lt_of_succ_lt hij)
      by_contra hcon
      have hle : r ^ (i + 1) ≤ hi := not_lt.mp hcon
      have hlo' : lo < r ^ (i + 1) := by
        have h2 : r * r ^ i = r ^ (i + 1) := by rw [pow_succ]; ring
        nlinarith [hgap]
      exact hleast (i + 1) hij (hAcc _ (pow_pos hr0 _) hlo' hle)
  cases j with
  | zero =>
    have : r * hi < 1 := by nlinarith
    simpa using this.le
  | succ i =>
    have hkey := key i (Nat.lt_succ_self i)
    rw [pow_succ]
    nlinarith [hkey, hr0]

/-- **IF2-T2 (WB05 Lemmas 7 + 9 with Lemma 10's (46)/(47)): the acceptance window.** At
criticality (`χ_k ≥ ε`) and near feasibility (`θ_k ≤ ε₁`), every trial step size in the
window `(μw·θ_k^{s_θ}, min(ᾱ, c₆·θ_k)]` is accepted as a FULL f-type step: switching from
the slope certificate (`μw = δ/ε₂^{s_φ}`), Armijo from Lemma 7 (`ᾱ`-cap, via IL7φ),
membership from Lemma 9's monotone route ((42)/(43) via IL7θ/IL7φ + `mem_of_pair_le`
against `hmem`/`hup`, T1's per-run facts taken here as explicit hypotheses). -/
theorem wb_accept_window
    (P : FilterParams) (D : CritData X) {η : ℝ} (hη0 : 0 < η) (hη1 : η < 1)
    (R : CriticalityRun (P.strategy P.openRegion) η D)
    {ε ε₁ ε₂ : ℝ} (hε : 0 < ε) (hε₁ : 0 < ε₁) (hε₂ : 0 < ε₂)
    (hIL2 : ∀ k α, ε ≤ D.crit (R.seq k).x → (curM D.toLS (R.seq k)).θ ≤ ε₁ →
      0 < α → α ≤ 1 → ε₂ * α ≤ D.pred (R.seq k).x α)
    {Cθ Cφ : ℝ} (hCθ : 0 < Cθ) (hCφ : 0 < Cφ)
    (hIL7θ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM D.toLS (R.seq k) α).θ ≤ (1 - α) * (curM D.toLS (R.seq k)).θ + Cθ * α ^ 2)
    (hIL7φ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM D.toLS (R.seq k) α).φ ≤
        (curM D.toLS (R.seq k)).φ - D.pred (R.seq k).x α + Cφ * α ^ 2)
    (hmem : ∀ k, (curM D.toLS (R.seq k)).pair ∉ (R.seq k).s)
    (hup : ∀ k, FilterParams.UpClosed (R.seq k).s) :
    ∃ μw αhi c₆, 0 < μw ∧ 0 < αhi ∧ 0 < c₆ ∧
      ∀ k, ε ≤ D.crit (R.seq k).x → (curM D.toLS (R.seq k)).θ ≤ ε₁ →
        ∀ α, 0 < α → μw * (curM D.toLS (R.seq k)).θ ^ P.sθ < α →
          α ≤ min αhi (c₆ * (curM D.toLS (R.seq k)).θ) →
          FStep (P.strategy P.openRegion) η D.toLS (R.seq k) α := by
  refine ⟨P.δ / ε₂ ^ P.sφ, min ((1 - η) * ε₂ / Cφ) 1, 1 / Cθ,
    div_pos P.hδ (Real.rpow_pos_of_pos hε₂ _),
    lt_min (div_pos (mul_pos (by linarith) hε₂) hCφ) one_pos, by positivity, ?_⟩
  intro k hχ hθε₁ α hα0 hlo hhiB
  have hαhi : α ≤ min ((1 - η) * ε₂ / Cφ) 1 := le_trans hhiB (min_le_left _ _)
  have hα1 : α ≤ 1 := le_trans hαhi (min_le_right _ _)
  have hαc : α ≤ 1 / Cθ * (curM D.toLS (R.seq k)).θ := le_trans hhiB (min_le_right _ _)
  have hCθα : α * Cθ ≤ (curM D.toLS (R.seq k)).θ := by
    rwa [one_div_mul_eq_div, le_div_iff₀ hCθ] at hαc
  have hαφ : Cφ * α ≤ (1 - η) * ε₂ := by
    have h1 : α ≤ (1 - η) * ε₂ / Cφ := le_trans hαhi (min_le_left _ _)
    rw [le_div_iff₀ hCφ] at h1
    linarith
  have hpred := hIL2 k α hχ hθε₁ hα0 hα1
  have hθnn := (curM D.toLS (R.seq k)).θ_nonneg
  have hpredpos : 0 < D.pred (R.seq k).x α := lt_of_lt_of_le (mul_pos hε₂ hα0) hpred
  have h7θ := hIL7θ k α hα0 hα1
  have h7φ := hIL7φ k α hα0 hα1
  -- Lemma 9's (43): the trial does not leave the current pair's shadow in θ
  have hθt : (trialM D.toLS (R.seq k) α).θ ≤ (curM D.toLS (R.seq k)).θ := by
    nlinarith [mul_le_mul_of_nonneg_left hCθα hα0.le]
  -- Lemma 9's (42): nor in φ
  have hφt : (trialM D.toLS (R.seq k) α).φ ≤ (curM D.toLS (R.seq k)).φ := by
    nlinarith [mul_le_mul_of_nonneg_right hαφ hα0.le,
      mul_le_mul_of_nonneg_left hpred (show (0:ℝ) ≤ 1 - η by linarith)]
  have hmem' : (trialM D.toLS (R.seq k) α).pair ∉ (R.seq k).s :=
    mem_of_pair_le (hup k) (hmem k) hθt hφt
  -- switching (9) from the certificate
  have hswB : P.δ * (curM D.toLS (R.seq k)).θ ^ P.sθ < ε₂ ^ P.sφ * α := by
    have h2 : (0:ℝ) < ε₂ ^ P.sφ := Real.rpow_pos_of_pos hε₂ _
    rw [div_mul_eq_mul_div, div_lt_iff₀ h2] at hlo
    linarith
  have hcert_pow : ε₂ ^ P.sφ * α ≤
      (D.pred (R.seq k).x α) ^ P.sφ * α ^ (1 - P.sφ) :=
    cert_rpow_bound hε₂ hα0 (by linarith [P.hsφ]) hpred
  have hsw' : D.toLS.model (R.seq k).x α < 0 ∧
      P.δ * (curM D.toLS (R.seq k)).θ ^ P.sθ <
        (-(D.toLS.model (R.seq k).x α)) ^ P.sφ * α ^ (1 - P.sφ) := by
    rw [toLS_model, neg_neg]
    exact ⟨neg_lt_zero.mpr hpredpos, lt_of_lt_of_le hswB hcert_pow⟩
  -- Armijo (11) from Lemma 7's ᾱ-cap
  have harm' : (trialM D.toLS (R.seq k) α).φ ≤
      (curM D.toLS (R.seq k)).φ + η * D.toLS.model (R.seq k).x α := by
    rw [toLS_model]
    nlinarith [mul_le_mul_of_nonneg_right hαφ hα0.le,
      mul_le_mul_of_nonneg_left hpred (show (0:ℝ) ≤ 1 - η by linarith)]
  exact ⟨hmem', hsw', harm'⟩

set_option maxHeartbeats 1000000 in
/-- **IF2-T3 from the run's facts** (repair round 2, 2026-12-17): `wb_fTail_false` with
`FilterInit` replaced by what its proof reads of it, `θ → 0` (`hθ0`) and a positive θ-margin at
every index (`hmargin`), so that it applies to a run started at a LATER state of an enclosing
run. The statement and proof are otherwise `wb_fTail_false`'s; `hM`, `hslope`, `hL4` were read
only to derive the two facts. -/
theorem wb_fTail_false_of
    (P : FilterParams) (D : CritData X) {η : ℝ} (hη0 : 0 < η) (hη1 : η < 1)
    (R : CriticalityRun (P.strategy P.openRegion) η D)
    (hθ0 : Tendsto (hSeq D.toLS R.seq) atTop (𝓝 0))
    (hmargin : ∀ k, ∃ τ, 0 < τ ∧ ∀ m : Meas, m.θ < τ → m.pair ∉ (R.seq k).s)
    {L : ℝ} (hL1 : ∀ k, L ≤ (curM D.toLS (R.seq k)).φ)
    {s : X → ℝ} (hlin : D.toLS.Linear s)
    {K : ℕ} (hf : ∀ k, K ≤ k → R.kind k = .fStep)
    {ε ε₁ ε₂ : ℝ} (hε : 0 < ε) (hε₁ : 0 < ε₁) (hε₂ : 0 < ε₂)
    (hIL2 : ∀ k α, ε ≤ D.crit (R.seq k).x → (curM D.toLS (R.seq k)).θ ≤ ε₁ →
      0 < α → α ≤ 1 → ε₂ * α ≤ D.pred (R.seq k).x α)
    {Cθ Cφ : ℝ} (hCθ : 0 < Cθ) (hCφ : 0 < Cφ)
    (hIL7θ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM D.toLS (R.seq k) α).θ ≤ (1 - α) * (curM D.toLS (R.seq k)).θ + Cθ * α ^ 2)
    (hIL7φ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM D.toLS (R.seq k) α).φ ≤
        (curM D.toLS (R.seq k)).φ - D.pred (R.seq k).x α + Cφ * α ^ 2)
    {r : ℝ} (hr0 : 0 < r) (hr1 : r < 1)
    (hIL6 : ∀ k, ∃ j, R.Δ k = r ^ j ∧
      ∀ i < j, ¬ Acceptable (P.strategy P.openRegion) η D.toLS (R.seq k) (r ^ i))
    (hfreq : ∃ᶠ k in Filter.atTop, ε ≤ D.crit (R.seq k).x) : False := by
  classical
  have hΔ1 : ∀ k, R.Δ k ≤ 1 := by
    intro k
    obtain ⟨j, heq, -⟩ := hIL6 k
    rw [heq]
    exact pow_le_one₀ hr0.le hr1.le
  have hfreeze := R.fTail_width_const hf
  obtain ⟨τ, hτ, hmargin⟩ := hmargin K
  -- the committed pred is positive on the tail (switching's m < 0 clause at the accepted rung)
  have hpredpos : ∀ k, K ≤ k → 0 < D.pred (R.seq k).x (R.Δ k) := by
    intro k hk
    obtain ⟨hFk, -⟩ := R.f_coh k (hf k hk)
    have h1 : D.toLS.model (R.seq k).x (R.Δ k) < 0 := hFk.2.1.1
    rw [toLS_model] at h1
    linarith
  have hdec : ∀ k, K ≤ k →
      (curM D.toLS (R.seq (k + 1))).φ ≤ (curM D.toLS (R.seq k)).φ -
        η * D.pred (R.seq k).x (R.Δ k) := by
    intro k hk
    have := R.fstep_decrease (hf k hk)
    linarith
  have hmono : ∀ a b, K ≤ a → a ≤ b →
      (curM D.toLS (R.seq b)).φ ≤ (curM D.toLS (R.seq a)).φ := by
    intro a b ha hab
    induction b, hab using Nat.le_induction with
    | base => exact le_rfl
    | succ n hn ih =>
      have h1 := hdec n (le_trans ha hn)
      have hp := hpredpos n (le_trans ha hn)
      nlinarith [ih]
  -- WB05 (31)-style telescoping: the committed pred is eventually small on the tail
  have hps : ∀ c, 0 < c → ∀ᶠ k in Filter.atTop,
      K ≤ k → D.pred (R.seq k).x (R.Δ k) < c := by
    intro c hc
    by_contra hcon
    rw [Filter.not_eventually] at hcon
    have hcon' : ∃ᶠ k in Filter.atTop,
        K ≤ k ∧ c ≤ D.pred (R.seq k).x (R.Δ k) := by
      refine hcon.mono fun k hk => ?_
      push Not at hk
      exact hk
    have hchain : ∀ m : ℕ, ∃ k, K ≤ k ∧
        (curM D.toLS (R.seq k)).φ ≤ (curM D.toLS (R.seq K)).φ - m * (η * c) := by
      intro m
      induction m with
      | zero => exact ⟨K, le_rfl, by simp⟩
      | succ m ih =>
        obtain ⟨k, hk, hφ⟩ := ih
        obtain ⟨k', hge, hkK, hcle⟩ := Filter.frequently_atTop.mp hcon' k
        have h1 : (curM D.toLS (R.seq k')).φ ≤ (curM D.toLS (R.seq k)).φ :=
          hmono k k' hk hge
        have h2 := hdec k' hkK
        refine ⟨k' + 1, by omega, ?_⟩
        push_cast
        nlinarith [mul_le_mul_of_nonneg_left hcle hη0.le]
    obtain ⟨m, hm⟩ := exists_nat_gt (((curM D.toLS (R.seq K)).φ - L) / (η * c))
    obtain ⟨k, -, hφ⟩ := hchain m
    rw [div_lt_iff₀ (mul_pos hη0 hc)] at hm
    linarith [hL1 k]
  -- the smallness budget: the last rejected rung must clear the margin, Lemma 7's cap, and 1
  set B := min 1 (min (τ / (2 * Cθ)) ((1 - η) * ε₂ / Cφ)) with hBdef
  have hB : 0 < B :=
    lt_min one_pos (lt_min (by positivity) (div_pos (mul_pos (by linarith) hε₂) hCφ))
  have hB1 : B ≤ 1 := min_le_left _ _
  set c₀ := ε₂ * (r * B) with hc₀def
  have hc₀ : 0 < c₀ := by positivity
  have hev : ∀ᶠ k in Filter.atTop, K ≤ k ∧
      (curM D.toLS (R.seq k)).θ ≤ ε₁ ∧ (curM D.toLS (R.seq k)).θ < τ / 2 ∧
      D.pred (R.seq k).x (R.Δ k) < c₀ := by
    have h1 : ∀ᶠ k in Filter.atTop, K ≤ k :=
      Filter.eventually_atTop.mpr ⟨K, fun _ h => h⟩
    have h2 : ∀ᶠ k in Filter.atTop,
        (curM D.toLS (R.seq k)).θ < min ε₁ (τ / 2) := by
      obtain ⟨N, hN⟩ := Metric.tendsto_atTop.mp hθ0 (min ε₁ (τ / 2))
        (lt_min hε₁ (by linarith))
      refine Filter.eventually_atTop.mpr ⟨N, fun k hk => ?_⟩
      have hd := hN k hk
      rw [Real.dist_eq, sub_zero] at hd
      calc (curM D.toLS (R.seq k)).θ ≤ |hSeq D.toLS R.seq k| := le_abs_self _
        _ < _ := hd
    filter_upwards [h1, h2, hps c₀ hc₀] with k hk1 hk2 hk3
    exact ⟨hk1, le_of_lt (lt_of_lt_of_le hk2 (min_le_left _ _)),
      lt_of_lt_of_le hk2 (min_le_right _ _), hk3 hk1⟩
  -- the chosen index
  obtain ⟨k, hχk, hkK, hθε₁, hθτ, hpsm⟩ := (hfreq.and_eventually hev).exists
  obtain ⟨j, hΔeq, hleast⟩ := hIL6 k
  have hΔpos := R.Δ_pos k
  -- the committed rung is below r·B (certificate at the committed rung)
  have hαsmall : R.Δ k < r * B := by
    have h1 := hIL2 k (R.Δ k) hχk hθε₁ hΔpos (hΔ1 k)
    have h2 : ε₂ * R.Δ k < ε₂ * (r * B) := by
      calc ε₂ * R.Δ k ≤ D.pred (R.seq k).x (R.Δ k) := h1
        _ < c₀ := hpsm
        _ = ε₂ * (r * B) := hc₀def
    exact lt_of_mul_lt_mul_left h2 hε₂.le
  have hj1 : j ≠ 0 := by
    intro h0j
    rw [h0j, pow_zero] at hΔeq
    rw [hΔeq] at hαsmall
    nlinarith [mul_le_mul_of_nonneg_left hB1 hr0.le]
  -- the last rejected rung
  set ρ := r ^ (j - 1) with hρdef
  have hρpos : 0 < ρ := pow_pos hr0 _
  have hρ1 : ρ ≤ 1 := pow_le_one₀ hr0.le hr1.le
  have hρr : ρ * r = R.Δ k := by
    rw [hΔeq, hρdef, ← pow_succ]
    congr 1
    omega
  have hρB : ρ < B := by
    have h1 : ρ * r < B * r := by rw [hρr]; linarith [hαsmall]
    exact lt_of_mul_lt_mul_right h1 hr0.le
  have hρτ : ρ < τ / (2 * Cθ) :=
    lt_of_lt_of_le hρB (le_trans (min_le_right _ _) (min_le_left _ _))
  have hρη : ρ ≤ (1 - η) * ε₂ / Cφ :=
    le_of_lt (lt_of_lt_of_le hρB (le_trans (min_le_right _ _) (min_le_right _ _)))
  -- (40) cannot hold: the rejected rung's trial clears the FROZEN margin
  have hmem' : (trialM D.toLS (R.seq k) ρ).pair ∉ (R.seq k).s := by
    rw [hfreeze k hkK]
    apply hmargin
    have h7 := hIL7θ k ρ hρpos hρ1
    have hθnn := (curM D.toLS (R.seq k)).θ_nonneg
    have h2 : ρ * (2 * Cθ) < τ := (lt_div_iff₀ (by positivity)).mp hρτ
    nlinarith [h7, hθτ, h2, mul_nonneg (mul_nonneg hCθ.le hρpos.le) (sub_nonneg.mpr hρ1),
      mul_nonneg hρpos.le hθnn]
  -- (9) holds at the rejected rung: the hlin route (N1)
  obtain ⟨hFk, -⟩ := R.f_coh k (hf k hkK)
  obtain ⟨hmneg, hswk⟩ := hFk.2.1
  have hlin_k : D.toLS.model (R.seq k).x (R.Δ k) = R.Δ k * s (R.seq k).x := hlin _ _
  have hsx : s (R.seq k).x < 0 := by
    rw [hlin_k] at hmneg
    by_contra hcon
    push Not at hcon
    nlinarith
  have hswlin : P.δ * (curM D.toLS (R.seq k)).θ ^ P.sθ <
      (-(s (R.seq k).x)) ^ P.sφ * R.Δ k := by
    rw [hlin_k] at hswk
    rwa [switch_rpow_linear hΔpos hsx] at hswk
  have hsw' : D.toLS.model (R.seq k).x ρ < 0 ∧
      P.δ * (curM D.toLS (R.seq k)).θ ^ P.sθ <
        (-(D.toLS.model (R.seq k).x ρ)) ^ P.sφ * ρ ^ (1 - P.sφ) := by
    have h1 : D.toLS.model (R.seq k).x ρ = ρ * s (R.seq k).x := hlin _ _
    refine ⟨by rw [h1]; exact mul_neg_of_pos_of_neg hρpos hsx, ?_⟩
    rw [h1, switch_rpow_linear hρpos hsx]
    have hαρ : R.Δ k < ρ := by
      rw [← hρr]
      nlinarith [mul_pos hρpos (sub_pos.mpr hr1)]
    have hpow : (0:ℝ) < (-(s (R.seq k).x)) ^ P.sφ :=
      Real.rpow_pos_of_pos (by linarith) _
    nlinarith [hswlin]
  -- (39) cannot hold: Armijo at the rejected rung (Lemma 7's cap)
  have hpredρ := hIL2 k ρ hχk hθε₁ hρpos hρ1
  have harm' : (trialM D.toLS (R.seq k) ρ).φ ≤
      (curM D.toLS (R.seq k)).φ + η * D.toLS.model (R.seq k).x ρ := by
    rw [toLS_model]
    have h7 := hIL7φ k ρ hρpos hρ1
    have hCρ : ρ * Cφ ≤ (1 - η) * ε₂ := (le_div_iff₀ hCφ).mp hρη
    have h8 : Cφ * ρ ^ 2 ≤ (1 - η) * (ε₂ * ρ) := by
      nlinarith [mul_le_mul_of_nonneg_right hCρ hρpos.le]
    have h9 : (1 - η) * (ε₂ * ρ) ≤ (1 - η) * D.pred (R.seq k).x ρ :=
      mul_le_mul_of_nonneg_left hpredρ (show (0:ℝ) ≤ 1 - η by linarith)
    linarith [h7]
  exact hleast (j - 1) (by omega) (Or.inl ⟨hmem', hsw', harm'⟩)

set_option maxHeartbeats 1000000 in
/-- **IF2-T3 (WB05 Lemma 8, the contradiction core): no all-f tail carries χ ≥ ε frequently.**
The frequent subsequence is named in the binder (`hfreq`). WB05's route, at the oracle: the
tail filter is frozen (`fTail_width_const`) with a positive θ-margin (IF2-PM); θ → 0 (IF2-T1);
each tail step pays `η·pred_k` (`fstep_decrease`), so with L1 the committed `pred` is
eventually small and — through the certificate at the committed rung — so is the committed
step size; at a frequent index far enough out, the LAST REJECTED rung `ρ = α_k/r` has no
admissible rejection cause: membership holds against the frozen margin (IL7θ drives the trial
θ under it), switching (9) holds at ρ because it held at the accepted committed rung and, for
the LINEAR model (review note N1: `hlin` is exactly what makes (9)'s threshold the strictly
increasing function `(−s)^{s_φ}·α` of α — `switch_rpow_linear`), it is monotone in α, and
Armijo holds by Lemma 7's cap (IL7φ + the certificate at ρ). That contradicts IL6's
least-rung clause. -/
theorem wb_fTail_false
    (P : FilterParams) (D : CritData X) {η : ℝ} (hη0 : 0 < η) (hη1 : η < 1)
    (R : CriticalityRun (P.strategy P.openRegion) η D)
    (h0 : FilterInit P D.toLS (R.seq 0))
    {L : ℝ} (hL1 : ∀ k, L ≤ (curM D.toLS (R.seq k)).φ)
    {M : ℝ} (hM : 0 < M) {s : X → ℝ} (hlin : D.toLS.Linear s)
    (hslope : ∀ k, |s (R.seq k).x| ≤ M)
    (hL4 : ∀ k, (curM D.toLS (R.seq k)).θ = 0 →
      ∀ α, 0 < α → α ≤ 1 → D.toLS.model (R.seq k).x α < 0)
    {K : ℕ} (hf : ∀ k, K ≤ k → R.kind k = .fStep)
    {ε ε₁ ε₂ : ℝ} (hε : 0 < ε) (hε₁ : 0 < ε₁) (hε₂ : 0 < ε₂)
    (hIL2 : ∀ k α, ε ≤ D.crit (R.seq k).x → (curM D.toLS (R.seq k)).θ ≤ ε₁ →
      0 < α → α ≤ 1 → ε₂ * α ≤ D.pred (R.seq k).x α)
    {Cθ Cφ : ℝ} (hCθ : 0 < Cθ) (hCφ : 0 < Cφ)
    (hIL7θ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM D.toLS (R.seq k) α).θ ≤ (1 - α) * (curM D.toLS (R.seq k)).θ + Cθ * α ^ 2)
    (hIL7φ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM D.toLS (R.seq k) α).φ ≤
        (curM D.toLS (R.seq k)).φ - D.pred (R.seq k).x α + Cφ * α ^ 2)
    {r : ℝ} (hr0 : 0 < r) (hr1 : r < 1)
    (hIL6 : ∀ k, ∃ j, R.Δ k = r ^ j ∧
      ∀ i < j, ¬ Acceptable (P.strategy P.openRegion) η D.toLS (R.seq k) (r ^ i))
    (hfreq : ∃ᶠ k in Filter.atTop, ε ≤ D.crit (R.seq k).x) : False :=
  wb_fTail_false_of P D hη0 hη1 R
    (wb_crit_run_theta_tendsto P D hη0 R h0 hM hlin ⟨L, hL1⟩ hslope)
    (wb_crit_run_pos_margin P D R h0 hL4 (fun k => by
      obtain ⟨j, heq, -⟩ := hIL6 k
      rw [heq]
      exact pow_le_one₀ hr0.le hr1.le)) hL1 hlin hf hε hε₁ hε₂ hIL2 hCθ hCφ hIL7θ hIL7φ hr0 hr1
    hIL6 hfreq

/-- **IF2-T3c from the run's facts** (repair round 2): `wb_fTail_crit_tendsto` with
`FilterInit` replaced by `hθ0` and `hmargin`, as `wb_fTail_false_of`. -/
theorem wb_fTail_crit_tendsto_of
    (P : FilterParams) (D : CritData X) {η : ℝ} (hη0 : 0 < η) (hη1 : η < 1)
    (R : CriticalityRun (P.strategy P.openRegion) η D)
    (hθ0 : Tendsto (hSeq D.toLS R.seq) atTop (𝓝 0))
    (hmargin : ∀ k, ∃ τ, 0 < τ ∧ ∀ m : Meas, m.θ < τ → m.pair ∉ (R.seq k).s)
    {L : ℝ} (hL1 : ∀ k, L ≤ (curM D.toLS (R.seq k)).φ)
    {s : X → ℝ} (hlin : D.toLS.Linear s)
    {K : ℕ} (hf : ∀ k, K ≤ k → R.kind k = .fStep)
    (hIL2 : ∀ ε, 0 < ε → ∃ ε₁ ε₂, 0 < ε₁ ∧ 0 < ε₂ ∧
      ∀ k α, ε ≤ D.crit (R.seq k).x → (curM D.toLS (R.seq k)).θ ≤ ε₁ →
        0 < α → α ≤ 1 → ε₂ * α ≤ D.pred (R.seq k).x α)
    {Cθ Cφ : ℝ} (hCθ : 0 < Cθ) (hCφ : 0 < Cφ)
    (hIL7θ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM D.toLS (R.seq k) α).θ ≤ (1 - α) * (curM D.toLS (R.seq k)).θ + Cθ * α ^ 2)
    (hIL7φ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM D.toLS (R.seq k) α).φ ≤
        (curM D.toLS (R.seq k)).φ - D.pred (R.seq k).x α + Cφ * α ^ 2)
    {r : ℝ} (hr0 : 0 < r) (hr1 : r < 1)
    (hIL6 : ∀ k, ∃ j, R.Δ k = r ^ j ∧
      ∀ i < j, ¬ Acceptable (P.strategy P.openRegion) η D.toLS (R.seq k) (r ^ i)) :
    Tendsto R.critSeq atTop (𝓝 0) := by
  rw [Metric.tendsto_atTop]
  intro ε hε
  by_contra hcon
  push Not at hcon
  have hfreq : ∃ᶠ k in Filter.atTop, ε ≤ D.crit (R.seq k).x := by
    rw [Filter.frequently_atTop]
    intro a
    obtain ⟨k, hk, hd⟩ := hcon a
    refine ⟨k, hk, ?_⟩
    rw [Real.dist_eq, sub_zero,
      abs_of_nonneg (show (0:ℝ) ≤ R.critSeq k from D.crit_nonneg _)] at hd
    exact hd
  obtain ⟨ε₁, ε₂, hε₁, hε₂, hIL2'⟩ := hIL2 ε hε
  exact wb_fTail_false_of P D hη0 hη1 R hθ0 hmargin hL1 hlin hf hε hε₁ hε₂ hIL2'
    hCθ hCφ hIL7θ hIL7φ hr0 hr1 hIL6 hfreq

/-- **IF2-T3c (WB05 Lemma 8's conclusion): on an all-f tail the criticality oracle has the
FULL limit** `lim χ = 0` — which is why IF-2 has no SQ-1-T4 liminf analogue to state. Direct
from IF2-T3 at each level ε through WB05 Lemma 2's per-ε certificate package. -/
theorem wb_fTail_crit_tendsto
    (P : FilterParams) (D : CritData X) {η : ℝ} (hη0 : 0 < η) (hη1 : η < 1)
    (R : CriticalityRun (P.strategy P.openRegion) η D)
    (h0 : FilterInit P D.toLS (R.seq 0))
    {L : ℝ} (hL1 : ∀ k, L ≤ (curM D.toLS (R.seq k)).φ)
    {M : ℝ} (hM : 0 < M) {s : X → ℝ} (hlin : D.toLS.Linear s)
    (hslope : ∀ k, |s (R.seq k).x| ≤ M)
    (hL4 : ∀ k, (curM D.toLS (R.seq k)).θ = 0 →
      ∀ α, 0 < α → α ≤ 1 → D.toLS.model (R.seq k).x α < 0)
    {K : ℕ} (hf : ∀ k, K ≤ k → R.kind k = .fStep)
    (hIL2 : ∀ ε, 0 < ε → ∃ ε₁ ε₂, 0 < ε₁ ∧ 0 < ε₂ ∧
      ∀ k α, ε ≤ D.crit (R.seq k).x → (curM D.toLS (R.seq k)).θ ≤ ε₁ →
        0 < α → α ≤ 1 → ε₂ * α ≤ D.pred (R.seq k).x α)
    {Cθ Cφ : ℝ} (hCθ : 0 < Cθ) (hCφ : 0 < Cφ)
    (hIL7θ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM D.toLS (R.seq k) α).θ ≤ (1 - α) * (curM D.toLS (R.seq k)).θ + Cθ * α ^ 2)
    (hIL7φ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM D.toLS (R.seq k) α).φ ≤
        (curM D.toLS (R.seq k)).φ - D.pred (R.seq k).x α + Cφ * α ^ 2)
    {r : ℝ} (hr0 : 0 < r) (hr1 : r < 1)
    (hIL6 : ∀ k, ∃ j, R.Δ k = r ^ j ∧
      ∀ i < j, ¬ Acceptable (P.strategy P.openRegion) η D.toLS (R.seq k) (r ^ i)) :
    Tendsto R.critSeq atTop (𝓝 0) :=
  wb_fTail_crit_tendsto_of P D hη0 hη1 R
    (wb_crit_run_theta_tendsto P D hη0 R h0 hM hlin ⟨L, hL1⟩ hslope)
    (wb_crit_run_pos_margin P D R h0 hL4 (fun k => by
      obtain ⟨j, heq, -⟩ := hIL6 k
      rw [heq]
      exact pow_le_one₀ hr0.le hr1.le)) hL1 hlin hf hIL2 hCθ hCφ hIL7θ hIL7φ hr0 hr1 hIL6

set_option maxHeartbeats 1000000 in
/-- **IF2-T10 from the run's facts** (repair round 2): `wb_nonopt_eventually_fstep` with
`FilterInit` replaced by `hθ0` and the invariants it reads (`hadm`, `hup`), as
`wb_fTail_false_of`; `hL1`, `hM`, `hlin`, `hslope` were read only to derive `hθ0`. -/
theorem wb_nonopt_eventually_fstep_of
    (P : FilterParams) (D : CritData X) {η : ℝ} (hη0 : 0 < η) (hη1 : η < 1)
    (R : CriticalityRun (P.strategy P.openRegion) η D)
    (hθ0 : Tendsto (hSeq D.toLS R.seq) atTop (𝓝 0))
    (hadm : ∀ k, (curM D.toLS (R.seq k)).pair ∉ (R.seq k).s)
    (hup : ∀ k, FilterParams.UpClosed (R.seq k).s)
    {ε ε₁ ε₂ : ℝ} (hε : 0 < ε) (hε₁ : 0 < ε₁) (hε₂ : 0 < ε₂)
    (hIL2 : ∀ k α, ε ≤ D.crit (R.seq k).x → (curM D.toLS (R.seq k)).θ ≤ ε₁ →
      0 < α → α ≤ 1 → ε₂ * α ≤ D.pred (R.seq k).x α)
    {Cθ Cφ : ℝ} (hCθ : 0 < Cθ) (hCφ : 0 < Cφ)
    (hIL7θ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM D.toLS (R.seq k) α).θ ≤ (1 - α) * (curM D.toLS (R.seq k)).θ + Cθ * α ^ 2)
    (hIL7φ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM D.toLS (R.seq k) α).φ ≤
        (curM D.toLS (R.seq k)).φ - D.pred (R.seq k).x α + Cφ * α ^ 2)
    {r : ℝ} (hr0 : 0 < r) (hr1 : r < 1)
    (hIL6 : ∀ k, ∃ j, R.Δ k = r ^ j ∧
      ∀ i < j, ¬ Acceptable (P.strategy P.openRegion) η D.toLS (R.seq k) (r ^ i))
    {αmin : ℕ → ℝ}
    (hIL6R : ∀ k, R.kind k = .restore → ∀ j : ℕ, αmin k ≤ r ^ j →
      ¬ Acceptable (P.strategy P.openRegion) η D.toLS (R.seq k) (r ^ j))
    (hαmin : ∀ k, ε ≤ D.crit (R.seq k).x → (curM D.toLS (R.seq k)).θ ≤ ε₁ →
      αmin k ≤ P.δ * (curM D.toLS (R.seq k)).θ ^ P.sθ / ε₂ ^ P.sφ) :
    ∀ᶠ k in Filter.atTop, ε ≤ D.crit (R.seq k).x → R.kind k = .fStep := by
  classical
  have hΔ1 : ∀ k, R.Δ k ≤ 1 := by
    intro k
    obtain ⟨j, heq, -⟩ := hIL6 k
    rw [heq]
    exact pow_le_one₀ hr0.le hr1.le
  obtain ⟨μw, αhi, c₆, hμw, hαhi, hc₆, hwin⟩ :=
    wb_accept_window P D hη0 hη1 R hε hε₁ hε₂ hIL2 hCθ hCφ hIL7θ hIL7φ
      hadm hup
  set μ' := max μw (P.δ / ε₂ ^ P.sφ) with hμ'def
  have hμ'0 : 0 < μ' := lt_of_lt_of_le hμw (le_max_left _ _)
  have hsθ1 : 0 < P.sθ - 1 := by linarith [P.hsθ]
  set tθ := min ε₁ (min ((min αhi 1) / c₆)
    ((r * c₆ / μ') ^ ((1:ℝ) / (P.sθ - 1)))) with htθdef
  have htθ : 0 < tθ :=
    lt_min hε₁ (lt_min (by positivity) (Real.rpow_pos_of_pos (by positivity) _))
  have hev : ∀ᶠ k in Filter.atTop, (curM D.toLS (R.seq k)).θ < tθ := by
    obtain ⟨N, hN⟩ := Metric.tendsto_atTop.mp hθ0 tθ htθ
    refine Filter.eventually_atTop.mpr ⟨N, fun k hk => ?_⟩
    have hd := hN k hk
    rw [Real.dist_eq, sub_zero] at hd
    calc (curM D.toLS (R.seq k)).θ ≤ |hSeq D.toLS R.seq k| := le_abs_self _
      _ < _ := hd
  refine hev.mono fun k hθsm => ?_
  intro hχ
  have hθnn := (curM D.toLS (R.seq k)).θ_nonneg
  have hθε₁ : (curM D.toLS (R.seq k)).θ ≤ ε₁ :=
    le_of_lt (lt_of_lt_of_le hθsm (min_le_left _ _))
  have hc₆θ : c₆ * (curM D.toLS (R.seq k)).θ ≤ min αhi 1 := by
    have h1 : (curM D.toLS (R.seq k)).θ < (min αhi 1) / c₆ :=
      lt_of_lt_of_le hθsm (le_trans (min_le_right _ _) (min_le_left _ _))
    rw [lt_div_iff₀ hc₆] at h1
    linarith
  -- the (46) regime: μ'·θ^{s_θ} < r·c₆·θ whenever θ > 0
  have hregime : 0 < (curM D.toLS (R.seq k)).θ →
      μ' * (curM D.toLS (R.seq k)).θ ^ P.sθ < r * c₆ * (curM D.toLS (R.seq k)).θ := by
    intro hpos
    have h1 : (curM D.toLS (R.seq k)).θ < (r * c₆ / μ') ^ ((1:ℝ) / (P.sθ - 1)) :=
      lt_of_lt_of_le hθsm (le_trans (min_le_right _ _) (min_le_right _ _))
    have h2 : (curM D.toLS (R.seq k)).θ ^ (P.sθ - 1) <
        ((r * c₆ / μ') ^ ((1:ℝ) / (P.sθ - 1))) ^ (P.sθ - 1) :=
      Real.rpow_lt_rpow hθnn h1 hsθ1
    have h3 : ((r * c₆ / μ') ^ ((1:ℝ) / (P.sθ - 1))) ^ (P.sθ - 1) = r * c₆ / μ' := by
      rw [← Real.rpow_mul (by positivity), one_div,
        inv_mul_cancel₀ (ne_of_gt hsθ1), Real.rpow_one]
    rw [h3] at h2
    have hθsθ : (curM D.toLS (R.seq k)).θ ^ P.sθ =
        (curM D.toLS (R.seq k)).θ ^ (P.sθ - 1) * (curM D.toLS (R.seq k)).θ := by
      have h4 := Real.rpow_add hpos (P.sθ - 1) 1
      rw [Real.rpow_one] at h4
      rw [show P.sθ - 1 + 1 = P.sθ by ring] at h4
      exact h4
    rw [hθsθ]
    have h6 : μ' * (curM D.toLS (R.seq k)).θ ^ (P.sθ - 1) < r * c₆ := by
      have h5 := (lt_div_iff₀ hμ'0).mp h2
      linarith [h5]
    calc μ' * ((curM D.toLS (R.seq k)).θ ^ (P.sθ - 1) * (curM D.toLS (R.seq k)).θ)
        = μ' * (curM D.toLS (R.seq k)).θ ^ (P.sθ - 1) * (curM D.toLS (R.seq k)).θ := by ring
      _ < r * c₆ * (curM D.toLS (R.seq k)).θ := mul_lt_mul_of_pos_right h6 hpos
  cases hkind : R.kind k with
  | fStep => rfl
  | hStep =>
    exfalso
    obtain ⟨hHk, -⟩ := R.h_coh k hkind
    have hnsw := hHk.2.1
    have hpredk := hIL2 k (R.Δ k) hχ hθε₁ (R.Δ_pos k) (hΔ1 k)
    have hpredpos : 0 < D.pred (R.seq k).x (R.Δ k) :=
      lt_of_lt_of_le (mul_pos hε₂ (R.Δ_pos k)) hpredk
    rcases hθnn.lt_or_eq with hpos | hzero
    · -- ¬(9) at the committed rung pins it at or below the switching threshold
      have hswB : ε₂ ^ P.sφ * R.Δ k ≤ P.δ * (curM D.toLS (R.seq k)).θ ^ P.sθ := by
        by_contra hcon
        push Not at hcon
        apply hnsw
        refine ⟨by rw [toLS_model]; linarith, ?_⟩
        rw [toLS_model, neg_neg]
        exact lt_of_lt_of_le hcon
          (cert_rpow_bound hε₂ (R.Δ_pos k) (by linarith [P.hsφ]) hpredk)
      have hE : (0:ℝ) < ε₂ ^ P.sφ := Real.rpow_pos_of_pos hε₂ _
      have hΔsmall : R.Δ k ≤ μ' * (curM D.toLS (R.seq k)).θ ^ P.sθ := by
        have h1 : R.Δ k ≤ P.δ / ε₂ ^ P.sφ * (curM D.toLS (R.seq k)).θ ^ P.sθ := by
          rw [div_mul_eq_mul_div, le_div_iff₀ hE]
          linarith [hswB]
        exact le_trans h1
          (mul_le_mul_of_nonneg_right (le_max_right _ _) (Real.rpow_nonneg hθnn _))
      have hreg := hregime hpos
      have hgap' : μw * (curM D.toLS (R.seq k)).θ ^ P.sθ <
          r * (c₆ * (curM D.toLS (R.seq k)).θ) := by
        have h1 : μw * (curM D.toLS (R.seq k)).θ ^ P.sθ ≤
            μ' * (curM D.toLS (R.seq k)).θ ^ P.sθ :=
          mul_le_mul_of_nonneg_right (le_max_left _ _) (Real.rpow_nonneg hθnn _)
        nlinarith [hreg]
      obtain ⟨j, hΔeq, hleast⟩ := hIL6 k
      have hfloor := wb_ladder_floor hr0 hr1 (mul_pos hc₆ hpos)
        (le_trans hc₆θ (min_le_right _ _)) hgap'
        (Acceptable (P.strategy P.openRegion) η D.toLS (R.seq k))
        (fun α hα0 hlo hhi => Or.inl (hwin k hχ hθε₁ α hα0 hlo
          (le_min (le_trans hhi (le_trans hc₆θ (min_le_left _ _))) hhi))) hleast
      rw [← hΔeq] at hfloor
      nlinarith [hfloor, hΔsmall, hreg]
    · -- θ = 0: (9) holds at the committed rung — WB05 Lemma 4's case
      apply hnsw
      refine ⟨by rw [toLS_model]; linarith, ?_⟩
      rw [toLS_model, neg_neg, ← hzero, Real.zero_rpow (by linarith [P.hsθ]), mul_zero]
      exact mul_pos (Real.rpow_pos_of_pos hpredpos _)
        (Real.rpow_pos_of_pos (R.Δ_pos k) _)
  | restore =>
    exfalso
    obtain ⟨y, hpos, -, -, -⟩ := R.r_coh k hkind
    have hc₆θpos : 0 < c₆ * (curM D.toLS (R.seq k)).θ := mul_pos hc₆ hpos
    have hex : ∃ n : ℕ, r ^ n < c₆ * (curM D.toLS (R.seq k)).θ :=
      exists_pow_lt_of_lt_one hc₆θpos hr1
    obtain ⟨i, hi, hmin⟩ : ∃ i : ℕ, r ^ i < c₆ * (curM D.toLS (R.seq k)).θ ∧
        ∀ m < i, ¬ (r ^ m < c₆ * (curM D.toLS (R.seq k)).θ) :=
      ⟨Nat.find hex, Nat.find_spec hex, fun m hm => Nat.find_min hex hm⟩
    have hc₆θ1 : c₆ * (curM D.toLS (R.seq k)).θ ≤ 1 :=
      le_trans hc₆θ (min_le_right _ _)
    have hi1 : i ≠ 0 := by
      intro h0i
      rw [h0i, pow_zero] at hi
      linarith
    have hprev : c₆ * (curM D.toLS (R.seq k)).θ ≤ r ^ (i - 1) := by
      have := hmin (i - 1) (Nat.sub_lt (Nat.pos_of_ne_zero hi1) one_pos)
      linarith [not_lt.mp this]
    have hri : r * (c₆ * (curM D.toLS (R.seq k)).θ) ≤ r ^ i := by
      have h2 : r ^ i = r ^ (i - 1) * r := by
        rw [← pow_succ]
        congr 1
        omega
      rw [h2]
      nlinarith [hprev, hr0]
    have hreg := hregime hpos
    have hloi : μw * (curM D.toLS (R.seq k)).θ ^ P.sθ < r ^ i := by
      have h1 : μw * (curM D.toLS (R.seq k)).θ ^ P.sθ ≤
          μ' * (curM D.toLS (R.seq k)).θ ^ P.sθ :=
        mul_le_mul_of_nonneg_right (le_max_left _ _) (Real.rpow_nonneg hθnn _)
      nlinarith [hreg, hri]
    have hhii : r ^ i ≤ min αhi (c₆ * (curM D.toLS (R.seq k)).θ) :=
      le_min (le_trans hi.le (le_trans hc₆θ (min_le_left _ _))) hi.le
    have hFi := hwin k hχ hθε₁ (r ^ i) (pow_pos hr0 i) hloi hhii
    have hαmini : αmin k ≤ r ^ i := by
      have h1 := hαmin k hχ hθε₁
      have hE : (0:ℝ) < ε₂ ^ P.sφ := Real.rpow_pos_of_pos hε₂ _
      have h2 : P.δ * (curM D.toLS (R.seq k)).θ ^ P.sθ / ε₂ ^ P.sφ ≤
          μ' * (curM D.toLS (R.seq k)).θ ^ P.sθ := by
        rw [div_le_iff₀ hE]
        have h3 : P.δ / ε₂ ^ P.sφ ≤ μ' := le_max_right _ _
        rw [div_le_iff₀ hE] at h3
        nlinarith [Real.rpow_nonneg hθnn P.sθ]
      nlinarith [h1, h2, hreg, hri]
    exact hIL6R k hkind i hαmini (Or.inl hFi)

set_option maxHeartbeats 1000000 in
/-- **IF2-T10 (WB05 Lemma 10 at the oracle): at criticality the filter is eventually not
augmented** — nonoptimal majors are eventually f-type. For large k (θ small, Lemma 10's
(45)–(47) regime): an h-step's committed rung would need ¬(9), which under the certificate
pins it at or below `μ'·θ^{s_θ}` — but the backtracking ladder cannot pass the acceptance
window (IF2-T2 + IF2-T2b against IL6's least-rung clause); a restore would need every rung
above `α_min` rejected (IL6R), yet (18)'s bound (`hαmin`) puts a window rung above `α_min`
— same contradiction. At θ = 0 the certificate makes (9) hold outright and `r_coh` rules a
restore out, as in WB05 Lemma 4. -/
theorem wb_nonopt_eventually_fstep
    (P : FilterParams) (D : CritData X) {η : ℝ} (hη0 : 0 < η) (hη1 : η < 1)
    (R : CriticalityRun (P.strategy P.openRegion) η D)
    (h0 : FilterInit P D.toLS (R.seq 0))
    {L : ℝ} (hL1 : ∀ k, L ≤ (curM D.toLS (R.seq k)).φ)
    {M : ℝ} (hM : 0 < M) {s : X → ℝ} (hlin : D.toLS.Linear s)
    (hslope : ∀ k, |s (R.seq k).x| ≤ M)
    {ε ε₁ ε₂ : ℝ} (hε : 0 < ε) (hε₁ : 0 < ε₁) (hε₂ : 0 < ε₂)
    (hIL2 : ∀ k α, ε ≤ D.crit (R.seq k).x → (curM D.toLS (R.seq k)).θ ≤ ε₁ →
      0 < α → α ≤ 1 → ε₂ * α ≤ D.pred (R.seq k).x α)
    {Cθ Cφ : ℝ} (hCθ : 0 < Cθ) (hCφ : 0 < Cφ)
    (hIL7θ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM D.toLS (R.seq k) α).θ ≤ (1 - α) * (curM D.toLS (R.seq k)).θ + Cθ * α ^ 2)
    (hIL7φ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM D.toLS (R.seq k) α).φ ≤
        (curM D.toLS (R.seq k)).φ - D.pred (R.seq k).x α + Cφ * α ^ 2)
    {r : ℝ} (hr0 : 0 < r) (hr1 : r < 1)
    (hIL6 : ∀ k, ∃ j, R.Δ k = r ^ j ∧
      ∀ i < j, ¬ Acceptable (P.strategy P.openRegion) η D.toLS (R.seq k) (r ^ i))
    {αmin : ℕ → ℝ}
    (hIL6R : ∀ k, R.kind k = .restore → ∀ j : ℕ, αmin k ≤ r ^ j →
      ¬ Acceptable (P.strategy P.openRegion) η D.toLS (R.seq k) (r ^ j))
    (hαmin : ∀ k, ε ≤ D.crit (R.seq k).x → (curM D.toLS (R.seq k)).θ ≤ ε₁ →
      αmin k ≤ P.δ * (curM D.toLS (R.seq k)).θ ^ P.sθ / ε₂ ^ P.sφ) :
    ∀ᶠ k in Filter.atTop, ε ≤ D.crit (R.seq k).x → R.kind k = .fStep :=
  wb_nonopt_eventually_fstep_of P D hη0 hη1 R
    (wb_crit_run_theta_tendsto P D hη0 R h0 hM hlin ⟨L, hL1⟩ hslope)
    (fun k => (T1_filter_invariant P η D.toLS R.isRun h0 k).1)
    (fun k => (T1_filter_invariant P η D.toLS R.isRun h0 k).2.2.1)
    hε hε₁ hε₂ hIL2 hCθ hCφ hIL7θ hIL7φ hr0 hr1 hIL6 hIL6R hαmin

set_option maxHeartbeats 1000000 in
/-- **IF2-T5's (51b) from the run's facts** (repair round 2, 2026-12-17): `liminf χ = 0` with
`FilterInit` replaced by what the proof reads of it — `θ → 0` (`hθ0`), admissibility and
up-closure at every index (`hadm`, `hup`) and a positive θ-margin at every index (`hmargin`) —
so that it applies to a run started at a LATER state of an enclosing run (the tail of a run, as
`v021A_theorem2` needs it). Hypotheses and proof otherwise `wb_theorem2`'s; `hM`, `hslope`,
`hL4` were read only to derive the facts. A **conditional schema**, with `wb_theorem2`'s scope
paragraphs (one μ-phase; IL7θ vs `δ_c > 0`). -/
theorem wb_theorem2_of
    (P : FilterParams) (D : CritData X) {η : ℝ} (hη0 : 0 < η) (hη1 : η < 1)
    (R : CriticalityRun (P.strategy P.openRegion) η D)
    (hθ0 : Tendsto (hSeq D.toLS R.seq) atTop (𝓝 0))
    (hadm : ∀ k, (curM D.toLS (R.seq k)).pair ∉ (R.seq k).s)
    (hup : ∀ k, FilterParams.UpClosed (R.seq k).s)
    (hmargin : ∀ k, ∃ τ, 0 < τ ∧ ∀ m : Meas, m.θ < τ → m.pair ∉ (R.seq k).s)
    {L : ℝ} (hL1 : ∀ k, L ≤ (curM D.toLS (R.seq k)).φ)
    {s : X → ℝ} (hlin : D.toLS.Linear s)
    {αmin : ℕ → ℝ}
    (hIL2 : ∀ ε, 0 < ε → ∃ ε₁ ε₂, 0 < ε₁ ∧ 0 < ε₂ ∧
      (∀ k α, ε ≤ D.crit (R.seq k).x → (curM D.toLS (R.seq k)).θ ≤ ε₁ →
        0 < α → α ≤ 1 → ε₂ * α ≤ D.pred (R.seq k).x α) ∧
      (∀ k, ε ≤ D.crit (R.seq k).x → (curM D.toLS (R.seq k)).θ ≤ ε₁ →
        αmin k ≤ P.δ * (curM D.toLS (R.seq k)).θ ^ P.sθ / ε₂ ^ P.sφ))
    {Cθ Cφ : ℝ} (hCθ : 0 < Cθ) (hCφ : 0 < Cφ)
    (hIL7θ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM D.toLS (R.seq k) α).θ ≤ (1 - α) * (curM D.toLS (R.seq k)).θ + Cθ * α ^ 2)
    (hIL7φ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM D.toLS (R.seq k) α).φ ≤
        (curM D.toLS (R.seq k)).φ - D.pred (R.seq k).x α + Cφ * α ^ 2)
    {r : ℝ} (hr0 : 0 < r) (hr1 : r < 1)
    (hIL6 : ∀ k, ∃ j, R.Δ k = r ^ j ∧
      ∀ i < j, ¬ Acceptable (P.strategy P.openRegion) η D.toLS (R.seq k) (r ^ i))
    (hIL6R : ∀ k, R.kind k = .restore → ∀ j : ℕ, αmin k ≤ r ^ j →
      ¬ Acceptable (P.strategy P.openRegion) η D.toLS (R.seq k) (r ^ j)) :
    Filter.liminf R.critSeq Filter.atTop = 0 := by
  -- frequent smallness at every level: Lemma 8 on an all-f tail, Lemma 10 otherwise
  have hsmall : ∀ ε, 0 < ε → ∃ᶠ k in Filter.atTop, R.critSeq k < ε := by
    intro ε hε
    by_cases hM8 : ∀ᶠ k in Filter.atTop, R.kind k = StepKind.fStep
    · obtain ⟨K, hf⟩ := Filter.eventually_atTop.mp hM8
      have hIL2' : ∀ ε', 0 < ε' → ∃ ε₁ ε₂, 0 < ε₁ ∧ 0 < ε₂ ∧
          ∀ k α, ε' ≤ D.crit (R.seq k).x → (curM D.toLS (R.seq k)).θ ≤ ε₁ →
            0 < α → α ≤ 1 → ε₂ * α ≤ D.pred (R.seq k).x α := by
        intro ε' hε'
        obtain ⟨ε₁, ε₂, h1, h2, h3, -⟩ := hIL2 ε' hε'
        exact ⟨ε₁, ε₂, h1, h2, h3⟩
      have ht := wb_fTail_crit_tendsto_of P D hη0 hη1 R hθ0 hmargin hL1 hlin hf
        hIL2' hCθ hCφ hIL7θ hIL7φ hr0 hr1 hIL6
      have hev : ∀ᶠ k in Filter.atTop, R.critSeq k < ε := by
        obtain ⟨N, hN⟩ := Metric.tendsto_atTop.mp ht ε hε
        refine Filter.eventually_atTop.mpr ⟨N, fun k hk => ?_⟩
        have hd := hN k hk
        rw [Real.dist_eq, sub_zero,
          abs_of_nonneg (show (0:ℝ) ≤ R.critSeq k from D.crit_nonneg _)] at hd
        exact hd
      exact hev.frequently
    · have hfreq : ∃ᶠ k in Filter.atTop, ¬ R.kind k = StepKind.fStep :=
        Filter.not_eventually.mp hM8
      obtain ⟨ε₁, ε₂, hε₁, hε₂, hcert, hbnd⟩ := hIL2 ε hε
      have hT10 := wb_nonopt_eventually_fstep_of P D hη0 hη1 R hθ0 hadm hup
        hε hε₁ hε₂ hcert hCθ hCφ hIL7θ hIL7φ hr0 hr1 hIL6 hIL6R hbnd
      refine (hfreq.and_eventually hT10).mono fun k hk => ?_
      by_contra hcon
      push Not at hcon
      exact hk.1 (hk.2 hcon)
  -- liminf bookkeeping (S3)
  have hbdd : Filter.IsBoundedUnder (· ≥ ·) Filter.atTop R.critSeq :=
    Filter.isBoundedUnder_of ⟨0, fun k => D.crit_nonneg _⟩
  have hcob : Filter.IsCoboundedUnder (· ≥ ·) Filter.atTop R.critSeq := by
    refine ⟨1, fun a ha => ?_⟩
    rw [Filter.eventually_map] at ha
    obtain ⟨k, hk1, hk2⟩ := ((hsmall 1 one_pos).and_eventually ha).exists
    exact le_trans hk2 hk1.le
  have hub : ∀ ε, 0 < ε → Filter.liminf R.critSeq Filter.atTop ≤ ε := fun ε hε =>
    Filter.liminf_le_of_frequently_le ((hsmall ε hε).mono fun k hk => hk.le) hbdd
  have hlb : (0:ℝ) ≤ Filter.liminf R.critSeq Filter.atTop :=
    Filter.le_liminf_of_le hcob (Filter.Eventually.of_forall fun k => D.crit_nonneg _)
  refine le_antisymm ?_ hlb
  by_contra hgt
  push Not at hgt
  have h2 := hub (Filter.liminf R.critSeq Filter.atTop / 2) (by linarith)
  linarith

set_option maxHeartbeats 1000000 in
/-- **IF2-T5 (WB05 Theorem 2): the headline** — (51a) `θ → 0` and (51b)
`liminf χ = 0` over ALL majors, with no labelled h-branch hypothesis and no
restore-free-tail cap (Lemma 10 closes both at criticality). **A conditional schema**: the
IL rows (IL1–IL7, several not code-assertable — see the statements document §4) are
hypotheses about the oracle run, and this theorem claims nothing about the shipped solver
satisfying them; it is a fact about the acceptance relation's runs, not a solver-run or
whole-system claim. The liminf's well-definedness bookkeeping is carried explicitly (the
S3 discipline).
**Scope (finding F9)**: the oracle run is ONE barrier subproblem — `φ` is φ_μ at FIXED μ
(hven clears the filter and re-arms its θ-bounds at every μ-event,
`src/ipm/ipm_solver.cpp:4455`, `:7004`); this theorem claims NOTHING across μ updates — it
binds the final/frozen-μ phase or a rule-level fixed-μ run.
**Scope (IL7θ vs constraint regularization — disclosed 2026-12-14, faithfulness review)**:
IL7θ's `(1 − α)·θ` contraction is WB05 (27a)'s consequence of EXACT constraint
linearization. hven's IPM regularizes the KKT constraint block (WB06 (13)'s `δ_c > 0` on
inertia correction), under which the search direction solves a PERTURBED linearization and
the exact `(1 − α)θ` contraction need not hold on those iterates. DISCLOSED, not checked
against the code: the theorem binds runs whose oracle satisfies IL7θ as stated —
`δ_c = 0` steps, or a run model charging the perturbation to `Cθ·α²` with evidence. -/
theorem wb_theorem2
    (P : FilterParams) (D : CritData X) {η : ℝ} (hη0 : 0 < η) (hη1 : η < 1)
    (R : CriticalityRun (P.strategy P.openRegion) η D)
    (h0 : FilterInit P D.toLS (R.seq 0))
    {L : ℝ} (hL1 : ∀ k, L ≤ (curM D.toLS (R.seq k)).φ)
    {M : ℝ} (hM : 0 < M) {s : X → ℝ} (hlin : D.toLS.Linear s)
    (hslope : ∀ k, |s (R.seq k).x| ≤ M)
    (hL4 : ∀ k, (curM D.toLS (R.seq k)).θ = 0 →
      ∀ α, 0 < α → α ≤ 1 → D.toLS.model (R.seq k).x α < 0)
    {αmin : ℕ → ℝ}
    (hIL2 : ∀ ε, 0 < ε → ∃ ε₁ ε₂, 0 < ε₁ ∧ 0 < ε₂ ∧
      (∀ k α, ε ≤ D.crit (R.seq k).x → (curM D.toLS (R.seq k)).θ ≤ ε₁ →
        0 < α → α ≤ 1 → ε₂ * α ≤ D.pred (R.seq k).x α) ∧
      (∀ k, ε ≤ D.crit (R.seq k).x → (curM D.toLS (R.seq k)).θ ≤ ε₁ →
        αmin k ≤ P.δ * (curM D.toLS (R.seq k)).θ ^ P.sθ / ε₂ ^ P.sφ))
    {Cθ Cφ : ℝ} (hCθ : 0 < Cθ) (hCφ : 0 < Cφ)
    (hIL7θ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM D.toLS (R.seq k) α).θ ≤ (1 - α) * (curM D.toLS (R.seq k)).θ + Cθ * α ^ 2)
    (hIL7φ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM D.toLS (R.seq k) α).φ ≤
        (curM D.toLS (R.seq k)).φ - D.pred (R.seq k).x α + Cφ * α ^ 2)
    {r : ℝ} (hr0 : 0 < r) (hr1 : r < 1)
    (hIL6 : ∀ k, ∃ j, R.Δ k = r ^ j ∧
      ∀ i < j, ¬ Acceptable (P.strategy P.openRegion) η D.toLS (R.seq k) (r ^ i))
    (hIL6R : ∀ k, R.kind k = .restore → ∀ j : ℕ, αmin k ≤ r ^ j →
      ¬ Acceptable (P.strategy P.openRegion) η D.toLS (R.seq k) (r ^ j)) :
    Tendsto (hSeq D.toLS R.seq) atTop (𝓝 0) ∧
      Filter.liminf R.critSeq Filter.atTop = 0 := by
  refine ⟨wb_crit_run_theta_tendsto P D hη0 R h0 hM hlin ⟨L, hL1⟩ hslope, ?_⟩
  exact wb_theorem2_of P D hη0 hη1 R
    (wb_crit_run_theta_tendsto P D hη0 R h0 hM hlin ⟨L, hL1⟩ hslope)
    (fun k => (T1_filter_invariant P η D.toLS R.isRun h0 k).1)
    (fun k => (T1_filter_invariant P η D.toLS R.isRun h0 k).2.2.1)
    (wb_crit_run_pos_margin P D R h0 hL4 (fun k => by
      obtain ⟨j, heq, -⟩ := hIL6 k
      rw [heq]
      exact pow_le_one₀ hr0.le hr1.le)) hL1 hlin hIL2 hCθ hCφ hIL7θ hIL7φ hr0 hr1 hIL6 hIL6R

/-! ## F3: what the N = 2 cap costs (decided PROVE 2026-12-14, with a paired positive) -/

/-- The F3 witness's filter constants — the SHIPPED values @ f651ed1f8:
`γθ = 1e-5`, `γφ = 1e-8` (filter_acceptance.h:18-21), `δ = 1`, `sθ = 1.1`, `sφ = 2.3`
(switching_acceptance.h:13-20), `θmax = 1e4·max(1, θ₀) = 1e4` at `θ₀ = 1` (:1830-1836). -/
noncomputable def capP : FilterParams where
  γθ := 1/100000
  γφ := 1/100000000
  δ := 1
  sθ := 11/10
  sφ := 23/10
  θmax := 10000
  hγθ0 := by norm_num
  hγθ1 := by norm_num
  hγφ0 := by norm_num
  hγφ1 := by norm_num
  hδ := one_pos
  hsθ := by norm_num
  hsφ := by norm_num

/-- The F3 witness oracle: `θ = |x|`, `φ ≡ 0`, `trial(x, α) = (1−α)x + 4α²` (so the trial
family's curvature constant is `Cθ = 4`), `pred ≡ 0` (hence model `m ≡ −0`: the strict (9)
never holds and every accept must be h-type), `crit ≡ 0`. -/
noncomputable def capD : CritData ℝ where
  meas x := ⟨|x|, 0, abs_nonneg x⟩
  trial x α := (1 - α) * x + 4 * α ^ 2
  pred _ _ := 0
  crit _ := 0
  crit_nonneg _ := le_rfl

/-- At the stalled iterate `x = 1` (θ = 1, filter = F₀), the rungs α ∈ {1, 1/2, 1/4} are all
REJECTED under the shipped margins: f-type fails (9)'s `m < 0` clause (`m = −0`); h-type
fails (8) — (8a) needs `θ_t ≤ (1 − 10⁻⁵)·1` and the trial θ values are 4, 3/2, 1; (8b)
needs `0 ≤ −10⁻⁸`. The Armijo constant is the SHIPPED `η = ηφ = 10⁻⁸`
(`switching_acceptance.h:13-25`; corrected from the unshipped η = 1/2 per the 2026-12-14
faithfulness review — η enters no branch of this refutation, so the change is purely the
honest constant). -/
theorem cap_rung_rejected {α : ℝ} (hα : α = 1 ∨ α = 1/2 ∨ α = 1/4) :
    ¬ Acceptable (capP.strategy capP.openRegion) (1/100000000) capD.toLS ⟨1, capP.F0⟩ α := by
  intro hacc
  rcases hacc with hF | hH
  · exact absurd hF.2.1.1 (by norm_num : ¬(-(0:ℝ) < 0))
  · have h := hH.2.2
    rcases hα with rfl | rfl | rfl
    · rcases h with h | h
      · have h' : |(1 - (1:ℝ)) * 1 + 4 * (1:ℝ) ^ 2| ≤ (1 - 1/100000) * |(1:ℝ)| := h
        rw [abs_one, abs_of_nonneg (by norm_num : (0:ℝ) ≤ (1 - (1:ℝ)) * 1 + 4 * (1:ℝ) ^ 2)]
          at h'
        norm_num at h'
      · have h' : (0:ℝ) ≤ 0 - 1/100000000 * |(1:ℝ)| := h
        rw [abs_one] at h'
        norm_num at h'
    · rcases h with h | h
      · have h' : |(1 - (1:ℝ)/2) * 1 + 4 * ((1:ℝ)/2) ^ 2| ≤ (1 - 1/100000) * |(1:ℝ)| := h
        rw [abs_one,
          abs_of_nonneg (by norm_num : (0:ℝ) ≤ (1 - (1:ℝ)/2) * 1 + 4 * ((1:ℝ)/2) ^ 2)] at h'
        norm_num at h'
      · have h' : (0:ℝ) ≤ 0 - 1/100000000 * |(1:ℝ)| := h
        rw [abs_one] at h'
        norm_num at h'
    · rcases h with h | h
      · have h' : |(1 - (1:ℝ)/4) * 1 + 4 * ((1:ℝ)/4) ^ 2| ≤ (1 - 1/100000) * |(1:ℝ)| := h
        rw [abs_one,
          abs_of_nonneg (by norm_num : (0:ℝ) ≤ (1 - (1:ℝ)/4) * 1 + 4 * ((1:ℝ)/4) ^ 2)] at h'
        norm_num at h'
      · have h' : (0:ℝ) ≤ 0 - 1/100000000 * |(1:ℝ)| := h
        rw [abs_one] at h'
        norm_num at h'

/-- **F3, both halves (decided PROVE 2026-12-14). Classification: RULE-LEVEL.**

**Negative half (this theorem): what the N = 2 cap costs.** There is an oracle run under the
SHIPPED ladder structure — `CapStep` with N = 2, divisor 2 (the shipped DEFAULTS,
`ipm_options_fields.h:211-215`) and the shipped commit-untested fallback `commitFb`
(`generic_line_search` returns α = r^N, `NoopRecovery` answers `kAcceptAsIs`,
`XSL += alpha*DXSL` commits, :1069-1082) — satisfying IL1, IL3, IL4 (gated), IL2 (the per-ε
package), IL7θ/IL7φ (IL5 is structural in `CapStep`: the ladder starts at α = 1), on which
θ NEVER leaves `θlo = 1`: WB05 Theorem 1's conclusion (θ → 0) fails outright. The witness
runs the SHIPPED filter constants (`capP`) at the fixed point `x = 1`: rungs 1 and 1/2 are
rejected (margin arithmetic in `cap_rung_rejected`), the capped ladder exhausts, and the
untested commit at α = 1/4 lands exactly back on x = 1.

**Paired positive half (`wb_uncapped_first_accept_on_cap_witness`): the cap is the SOLE
cause OF THIS FIXED POINT** (corrected 2026-12-14: the positive half shows one accepted
θ-decreasing rung on the witness state, not θ → 0 — "sole cause of the stall at this state",
never "removing the cap restores Theorem 1"). On the SAME oracle data, same state, same η,
the UNCAPPED factor-1/2 ladder accepts
at its FOURTH rung: α = 1/8 clears the shipped (8a) margin — trial θ = 7/8 + 4/64 = 15/16 =
0.9375 ≤ 0.99999 = (1 − 10⁻⁵)·1 — while α = 1/4 does NOT (trial θ = 3/4 + 4/16 = 1 >
0.99999, and (8b) needs 0 ≤ −10⁻⁸): the first accepted rung is j = 3, an h-type accept, and
θ STRICTLY decreases there (15/16 < 1). So the candidate α = 1/8 (proposed at statement review, 2026-12-14) checks out against
the shipped margins, and the rung the fallback commits UNTESTED (1/4) is one the test would
have rejected.

**Honest scope, exactly as disclosed in the statements document §9:** the IL2 package holds
via `ε₁ = 1/2 < θlo = 1` — the run never enters the near-feasible region, so WB05 Lemma 2's
certificate holds vacuously. WB05's `ε₁` IS near-feasibility, and what the cap defeats here
is the FEASIBILITY half of the analysis (Theorem 1, θ → 0), which needs no criticality
certificate — NOT the optimality half. RULE-LEVEL: the shipped facts in the statement are
the cap, the divisor and the fallback rule; everything else (the toy measures/trial family,
`pred ≡ 0`, the IL rows) is oracle abstraction. No shipped-solver run is claimed to stall —
the shipped system has the restoration interceptor (`FeasibilitySwitchRecovery`,
:1693-1745) and the θ-bound machinery OUTSIDE this rule; the theorem bounds what the capped
ladder alone guarantees, and licenses no code change. No witness value is excluded by
shipped option validation (the cap and divisor are the defaults). All three cap theorems run
the SHIPPED Armijo constant `η = ηφ = 10⁻⁸` (`switching_acceptance.h:13-25`); the previously
used η = 1/2 was NOT a shipped constant (2026-12-14 correction — η enters no branch of any of
the three proofs). One more shipped-behaviour caveat (2026-12-14): at θ = 1 the shipped
solver would enter RESTORATION for the first two ladder exhaustions of a barrier phase
(`max_restoration_entries = 2`, `ipm_options_fields.h:205-210`) before the commit-untested
fallback fires, so the modelled fallback is the POST-REFUSAL one — the stall this theorem
exhibits is what the capped ladder alone guarantees after restoration's budget is spent. -/
theorem wb_cap_cost_theta_stall_exists :
    ∃ (P : FilterParams) (D : CritData ℝ) (η : ℝ) (seq : ℕ → St ℝ (Set (ℝ × ℝ)))
      (L : ℝ) (s : ℝ → ℝ) (M Cθ Cφ : ℝ),
      0 < η ∧ η < 1 ∧
      IsRun (CapStep (P.strategy P.openRegion) η D.toLS 2 (1/2)
        (commitFb D.toLS 2 (1/2))) seq ∧
      FilterInit P D.toLS (seq 0) ∧
      (∀ k, L ≤ (curM D.toLS (seq k)).φ) ∧
      D.toLS.Linear s ∧ 0 < M ∧ (∀ k, |s (seq k).x| ≤ M) ∧
      (∀ k, (curM D.toLS (seq k)).θ = 0 →
        ∀ α, 0 < α → α ≤ 1 → D.toLS.model (seq k).x α < 0) ∧
      (∀ ε, 0 < ε → ∃ ε₁ ε₂, 0 < ε₁ ∧ 0 < ε₂ ∧
        ∀ k α, ε ≤ D.crit (seq k).x → (curM D.toLS (seq k)).θ ≤ ε₁ →
          0 < α → α ≤ 1 → ε₂ * α ≤ D.pred (seq k).x α) ∧
      0 < Cθ ∧ 0 < Cφ ∧
      (∀ k α, 0 < α → α ≤ 1 →
        (trialM D.toLS (seq k) α).θ ≤ (1 - α) * (curM D.toLS (seq k)).θ + Cθ * α ^ 2) ∧
      (∀ k α, 0 < α → α ≤ 1 →
        (trialM D.toLS (seq k) α).φ ≤
          (curM D.toLS (seq k)).φ - D.pred (seq k).x α + Cφ * α ^ 2) ∧
      ∃ θlo, 0 < θlo ∧ ∀ k, θlo ≤ (curM D.toLS (seq k)).θ := by
  refine ⟨capP, capD, 1/100000000, fun _ => ⟨1, capP.F0⟩, 0, fun _ => 0, 1, 4, 1,
    by norm_num, by norm_num, ?_, ⟨rfl, ?_⟩, fun k => le_rfl, ?_, one_pos, ?_, ?_,
    fun ε hε => ⟨1/2, ε, by norm_num, hε, ?_⟩,
    by norm_num, one_pos, ?_, ?_, ⟨1, one_pos, ?_⟩⟩
  · -- IsRun: every step is the exhausted-ladder fallback, landing back on x = 1
    intro k
    refine CapStep.fallback _ _ (fun j hj => ?_) ?_
    · interval_cases j
      · exact cap_rung_rejected (Or.inl (by norm_num))
      · exact cap_rung_rejected (Or.inr (Or.inl (by norm_num)))
    · show (⟨1, capP.F0⟩ : St ℝ (Set (ℝ × ℝ))) =
        ⟨(1 - ((1:ℝ)/2) ^ 2) * 1 + 4 * (((1:ℝ)/2) ^ 2) ^ 2, capP.F0⟩
      congr 1
      norm_num
  · -- FilterInit: θ₀ = 1 < θmax
    show |(1:ℝ)| < 10000
    rw [abs_one]
    norm_num
  · -- IL3: linear with slope s ≡ 0
    intro x α
    show -(0:ℝ) = α * 0
    simp
  · -- slope bound
    intro k
    show |(0:ℝ)| ≤ 1
    rw [abs_zero]
    norm_num
  · -- IL4 (gated): vacuous, θ ≡ 1 ≠ 0
    intro k hθ α _ _
    have h : |(1:ℝ)| = 0 := hθ
    rw [abs_one] at h
    norm_num at h
  · -- IL2 certificate: vacuous, the near-feasibility gate ε₁ = 1/2 < θ ≡ 1 never opens
    intro k α _ hθ _ _
    have h : |(1:ℝ)| ≤ 1/2 := hθ
    rw [abs_one] at h
    norm_num at h
  · -- IL7θ with Cθ = 4: equality for this trial family
    intro k α hα0 hα1
    have h0 : (0:ℝ) ≤ (1 - α) * 1 + 4 * α ^ 2 := by nlinarith [sq_nonneg α]
    show |(1 - α) * 1 + 4 * α ^ 2| ≤ (1 - α) * |(1:ℝ)| + 4 * α ^ 2
    rw [abs_of_nonneg h0, abs_one]
  · -- IL7φ with Cφ = 1: φ ≡ 0, pred ≡ 0
    intro k α _ _
    show (0:ℝ) ≤ 0 - 0 + 1 * α ^ 2
    nlinarith [sq_nonneg α]
  · -- the stall: θ ≡ 1 ≥ θlo = 1
    intro k
    show (1:ℝ) ≤ |(1:ℝ)|
    rw [abs_one]

/-- **The paired positive half of F3** — full statement, margins and classification in
`wb_cap_cost_theta_stall_exists`'s docstring. On the witness's stalled iterate, the UNCAPPED
factor-1/2 ladder rejects rungs 0–2 (α = 1, 1/2, 1/4 — the third is the very rung the
shipped fallback commits untested) and ACCEPTS rung 3 (α = 1/8, h-type, shipped (8a)
margin: 15/16 ≤ 1 − 10⁻⁵), where θ strictly decreases. -/
theorem wb_uncapped_first_accept_on_cap_witness :
    (∀ i < 3, ¬ Acceptable (capP.strategy capP.openRegion) (1/100000000) capD.toLS
      ⟨1, capP.F0⟩ (((1:ℝ)/2) ^ i)) ∧
    Acceptable (capP.strategy capP.openRegion) (1/100000000) capD.toLS
      ⟨1, capP.F0⟩ (((1:ℝ)/2) ^ 3) ∧
    (trialM capD.toLS ⟨1, capP.F0⟩ (((1:ℝ)/2) ^ 3)).θ <
      (curM capD.toLS ⟨1, capP.F0⟩).θ := by
  refine ⟨?_, ?_, ?_⟩
  · intro i hi
    interval_cases i
    · exact cap_rung_rejected (Or.inl (by norm_num))
    · exact cap_rung_rejected (Or.inr (Or.inl (by norm_num)))
    · exact cap_rung_rejected (Or.inr (Or.inr (by norm_num)))
  · refine Or.inr ⟨?_, ?_, ?_⟩
    · -- member: trial θ = 15/16 is far under θmax = 10⁴
      intro h
      have h' : (10000:ℝ) ≤ |(1 - ((1:ℝ)/2) ^ 3) * 1 + 4 * (((1:ℝ)/2) ^ 3) ^ 2| := h
      rw [abs_of_nonneg (by norm_num)] at h'
      norm_num at h'
    · -- ¬switching: m = −0
      intro hsw
      exact absurd hsw.1 (by norm_num : ¬(-(0:ℝ) < 0))
    · -- (8a) at the shipped margin: 15/16 ≤ 1 − 10⁻⁵
      left
      show |(1 - ((1:ℝ)/2) ^ 3) * 1 + 4 * (((1:ℝ)/2) ^ 3) ^ 2| ≤
        (1 - 1/100000) * |(1:ℝ)|
      rw [abs_of_nonneg (by norm_num), abs_one]
      norm_num
  · show |(1 - ((1:ℝ)/2) ^ 3) * 1 + 4 * (((1:ℝ)/2) ^ 3) ^ 2| < |(1:ℝ)|
    rw [abs_of_nonneg (by norm_num), abs_one]
    norm_num

end FilterCriticality

end GlobalizationProofs
