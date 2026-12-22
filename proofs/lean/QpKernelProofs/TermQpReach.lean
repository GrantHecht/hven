import QpKernelProofs.TermQp

/-!
# The active-set machine on a quadratic program: steps exist, and where runs end

Exact arithmetic, the setting of `TermQp`: one epoch, fixed sides, an exact ratio test.

* `ratio_test`, `exists_move`, `release_step`, `Good.progress`: if the objective is bounded below on
  the feasible set, every state of the method that is not terminal has a step to a state of the
  method. No condition on the active rows; `H` may have any sign. The proofs choose the directions;
  that a direction of the method qualifies is a hypothesis of the step lemmas in `TermQp`.
* `Good.kkt`: a terminal state is first-order optimal. `Kkt.global_min`: a global minimizer, if `H`
  is positive semidefinite. `Good.kkt_of_no_step`: if the objective is bounded below, a run that
  cannot be continued has ended at a first-order point.
* `qp_reaches`: some finite run ends at a first-order point, without T3, if the objective is bounded
  below and, at every feasible point, all rows at a side together with the frozen rows are
  independent.
* `enabled_of_licq`: `Enabled` for the machine of `TermNd`, in which a departure strictly lowers
  `q`, under the same two conditions and with every temporary strictly between its sides.

First-order refers to the sides of the epoch; if a side was widened at its start, to the widened
side. Nothing is said about curvature at a terminal state, nor about rounding. The list "Not
modelled" of `TermQp` applies here too.
-/

namespace QpKernelProofs

namespace QpLink

open Matrix

variable {κ ι : Type*} [Fintype κ] [Fintype ι] [DecidableEq ι] {D : QpData κ ι}

namespace QpData

variable {app : MState ι (κ → ℝ) → ι → Prop}

omit [DecidableEq ι] in
/-- **The exact ratio test**: from a feasible point, along any direction, the full step is feasible,
or a shorter step ends at a blocker. -/
theorem ratio_test {x : κ → ℝ} (hx : D.Feas x) (p : κ → ℝ) {αm : ℝ} (hm : 0 ≤ αm) :
    ∃ α, 0 ≤ α ∧ α ≤ αm ∧ D.Feas (x + α • p) ∧ (α = αm ∨ ∃ b, D.Blocks (x + α • p) p b) := by
  classical
  have hcont : ∀ i, Continuous fun α : ℝ => ((D.act (x + α • p) i : ℝ) : EReal) := fun i => by
    simp only [act_step]
    exact continuous_coe_real_ereal.comp (by fun_prop)
  have hcl : IsClosed {α : ℝ | D.Feas (x + α • p)} := by
    simp only [Feas, Set.ofPred_forall, Set.ofPred_and]
    exact isClosed_iInter fun i => (isClosed_le continuous_const (hcont i)).inter
      (isClosed_le (hcont i) continuous_const)
  have hK : IsCompact (Set.Icc 0 αm ∩ {α : ℝ | D.Feas (x + α • p)}) := isCompact_Icc.inter_right hcl
  obtain ⟨α, ⟨⟨h0, h1⟩, hf⟩, hmax⟩ := hK.exists_isGreatest ⟨0, ⟨le_rfl, hm⟩, by simpa using hx⟩
  refine ⟨α, h0, h1, hf, ?_⟩
  by_contra hno
  push Not at hno
  obtain ⟨hne, hno⟩ := hno
  have hlt : α < αm := lt_of_le_of_ne h1 hne
  have hev : ∀ i, ∀ᶠ β in nhdsWithin α (Set.Ioi α),
      D.lo i ≤ ((D.act (x + β • p) i : ℝ) : EReal) ∧
        ((D.act (x + β • p) i : ℝ) : EReal) ≤ D.up i := by
    intro i
    have hsgn := hno i
    simp only [Blocks, not_or, not_and, not_lt] at hsgn
    have hgt : ∀ᶠ β in nhdsWithin α (Set.Ioi α), α < β := eventually_mem_nhdsWithin
    have hmono : ∀ β, D.act (x + β • p) i = D.act (x + α • p) i + (β - α) * (D.a i ⬝ᵥ p) :=
      fun β => by rw [act_step, act_step]; ring
    refine Filter.Eventually.and ?_ ?_
    · by_cases hs : D.a i ⬝ᵥ p < 0
      · have hl : D.lo i < ((D.act (x + α • p) i : ℝ) : EReal) :=
          lt_of_le_of_ne (hf i).1 fun h => absurd (hsgn.2 h.symm) (not_le.mpr hs)
        exact ((((hcont i).tendsto α).eventually_const_lt hl).filter_mono
          nhdsWithin_le_nhds).mono fun _ h => h.le
      · filter_upwards [hgt] with β hβ
        refine (hf i).1.trans (EReal.coe_le_coe_iff.mpr ?_)
        rw [hmono β]
        nlinarith [mul_nonneg (sub_pos.mpr hβ).le (not_lt.mp hs)]
    · by_cases hs : 0 < D.a i ⬝ᵥ p
      · have hl : ((D.act (x + α • p) i : ℝ) : EReal) < D.up i :=
          lt_of_le_of_ne (hf i).2 fun h => absurd (hsgn.1 h) (not_le.mpr hs)
        exact ((((hcont i).tendsto α).eventually_lt_const hl).filter_mono
          nhdsWithin_le_nhds).mono fun _ h => h.le
      · filter_upwards [hgt] with β hβ
        refine le_trans (EReal.coe_le_coe_iff.mpr ?_) (hf i).2
        rw [hmono β]
        nlinarith [mul_nonneg (sub_pos.mpr hβ).le (neg_nonneg.mpr (not_lt.mp hs))]
  have hall := (Filter.eventually_all.mpr hev).and
    ((eventually_nhdsWithin_of_eventually_nhds (eventually_lt_nhds hlt)).and
      (eventually_mem_nhdsWithin (a := α) (s := Set.Ioi α)))
  obtain ⟨β, hβ, hβm, hβα⟩ := hall.exists
  have hβα : α < β := hβα
  exact absurd (hmax ⟨⟨h0.trans hβα.le, hβm.le⟩, hβ⟩) (not_le.mpr hβα)

/-- **The Newton point of a face.** If every direction of the face with zero curvature
has zero slope, the quadratic has a stationary point on the face. -/
theorem exists_newton (H : Matrix κ κ ℝ) (c : κ → ℝ) (F : Submodule ℝ (κ → ℝ))
    (h0 : ∀ d ∈ F, d ⬝ᵥ (H *ᵥ d) = 0 → c ⬝ᵥ d = 0) :
    ∃ p ∈ F, ∀ d ∈ F, (H *ᵥ p + c) ⬝ᵥ d = 0 := by
  classical
  let L : F →ₗ[ℝ] Module.Dual ℝ F :=
    { toFun := fun u =>
        { toFun := fun v => (H *ᵥ (u : κ → ℝ)) ⬝ᵥ (v : κ → ℝ)
          map_add' := fun v w => by simp [dotProduct_add]
          map_smul' := fun r v => by simp [dotProduct_smul] }
      map_add' := fun u v => by ext w; simp [mulVec_add, add_dotProduct]
      map_smul' := fun r u => by ext w; simp [mulVec_smul, smul_dotProduct] }
  let l : Module.Dual ℝ F :=
    { toFun := fun v => c ⬝ᵥ (v : κ → ℝ)
      map_add' := fun v w => by simp [dotProduct_add]
      map_smul' := fun r v => by simp [dotProduct_smul] }
  have hl : l ∈ LinearMap.range L := by
    rw [← Subspace.dualCoannihilator_dualAnnihilator_eq (W := LinearMap.range L),
      Submodule.mem_dualAnnihilator]
    intro v hv
    rw [Submodule.mem_dualCoannihilator] at hv
    have h1 : (H *ᵥ (v : κ → ℝ)) ⬝ᵥ (v : κ → ℝ) = 0 := hv (L v) ⟨v, rfl⟩
    exact h0 v v.2 (by rwa [dotProduct_comm] at h1)
  obtain ⟨p, hp⟩ := hl
  refine ⟨-(p : κ → ℝ), F.neg_mem p.2, fun d hd => ?_⟩
  have h2 : (H *ᵥ (p : κ → ℝ)) ⬝ᵥ d = c ⬝ᵥ d :=
    congrArg (fun f : Module.Dual ℝ F => f ⟨d, hd⟩) hp
  rw [mulVec_neg, add_dotProduct, neg_dotProduct, h2, neg_add_cancel]

variable (D) in
/-- The directions that keep the values of the labels in `J`. -/
def face (J : Finset ι) : Submodule ℝ (κ → ℝ) where
  carrier := {d | ∀ i ∈ J, D.a i ⬝ᵥ d = 0}
  add_mem' := fun hu hv i hi => by rw [dotProduct_add, hu i hi, hv i hi, add_zero]
  zero_mem' := fun _ _ => dotProduct_zero _
  smul_mem' := fun c _ hu i hi => by rw [dotProduct_smul, hu i hi, smul_zero]

omit [Fintype ι] [DecidableEq ι] in
theorem exists_dual {J : Finset ι} (hJ : LinearIndepOn ℝ D.a (J : Set ι)) {j : ι} (hj : j ∈ J) :
    ∃ p : κ → ℝ, D.a j ⬝ᵥ p = 1 ∧ ∀ i ∈ J, i ≠ j → D.a i ⬝ᵥ p = 0 := by
  classical
  have hn : D.a j ∉ Submodule.span ℝ (D.a '' (↑J \ {j})) := by
    have := (linearIndepOn_iff_notMem_span (K := ℝ)).mp hJ j hj
    simpa using this
  obtain ⟨f, hf, hf0⟩ := Submodule.exists_dual_map_eq_bot_of_notMem hn inferInstance
  obtain ⟨v, rfl⟩ := (dotProductEquiv ℝ κ).surjective f
  have hv : ∀ u : κ → ℝ, dotProductEquiv ℝ κ v u = v ⬝ᵥ u := fun _ => rfl
  rw [hv] at hf
  refine ⟨(v ⬝ᵥ D.a j)⁻¹ • v, ?_, fun i hi hij => ?_⟩
  · rw [dotProduct_smul, dotProduct_comm (D.a j), smul_eq_mul, inv_mul_cancel₀ hf]
  · have : dotProductEquiv ℝ κ v (D.a i) = 0 := by
      have h1 : dotProductEquiv ℝ κ v (D.a i) ∈
          Submodule.map (dotProductEquiv ℝ κ v) (Submodule.span ℝ (D.a '' (↑J \ {j}))) :=
        Submodule.mem_map_of_mem (Submodule.subset_span ⟨i, ⟨hi, hij⟩, rfl⟩)
      rw [hf0] at h1
      simpa using h1
    rw [hv] at this
    rw [dotProduct_smul, dotProduct_comm (D.a i), this, smul_zero]

/-- A label with a nonzero multiplier gives, once released, a direction of descent, and the ratio
test gives a step along it that is not past the line minimizer. -/
theorem release_step {x : κ → ℝ} {J : Finset ι} (hf : D.Feas x)
    (hJ : LinearIndepOn ℝ D.a (J : Set ι)) {μ : ι → ℝ} (hμ : D.Mult x J μ) {j : ι} (hj : j ∈ J)
    (h0 : μ j ≠ 0) : ∃ (p : κ → ℝ) (α : ℝ) (blk : Option ι), (∀ i ∈ J, i ≠ j → D.a i ⬝ᵥ p = 0) ∧
      0 ≤ α ∧ qGrad D.H D.g x ⬝ᵥ p < 0 ∧ α * (p ⬝ᵥ (D.H *ᵥ p)) ≤ -(qGrad D.H D.g x ⬝ᵥ p) ∧
      D.Feas (x + α • p) ∧ (∀ b, blk = some b → D.Blocks (x + α • p) p b) ∧
      (blk = none → 0 < α) := by
  obtain ⟨p₀, h1, h2⟩ := exists_dual hJ hj
  obtain ⟨p, hp, hd⟩ : ∃ p : κ → ℝ, (∀ i ∈ J, i ≠ j → D.a i ⬝ᵥ p = 0) ∧
      qGrad D.H D.g x ⬝ᵥ p < 0 := by
    refine ⟨-(μ j) • p₀, fun i hi hij => by rw [dotProduct_smul, h2 i hi hij, smul_zero], ?_⟩
    rw [dotProduct_smul, hμ.slope h2, h1]
    simp only [smul_eq_mul]
    nlinarith [mul_self_pos.mpr h0]
  set γ := qGrad D.H D.g x ⬝ᵥ p
  set k := p ⬝ᵥ (D.H *ᵥ p)
  have hm : 0 < -γ / (|k| + 1) := div_pos (by linarith) (by positivity)
  obtain ⟨α, ha0, ha1, hfα, hend⟩ := ratio_test hf p hm.le
  have hk : α * k ≤ -γ := by
    have h3 : α * (|k| + 1) ≤ -γ := (le_div_iff₀ (by positivity)).mp ha1
    nlinarith [mul_le_mul_of_nonneg_left (le_abs_self k) ha0]
  rcases hend with rfl | ⟨b, hb⟩
  · exact ⟨p, _, none, hp, ha0, hd, hk, hfα, by simp, fun _ => hm⟩
  · exact ⟨p, α, some b, hp, ha0, hd, hk, hfα, fun b' h => by cases h; exact hb, by simp⟩

omit [DecidableEq ι] in
/-- **A MOVE exists** at a point that is not stationary on its face, if the objective is bounded
below on the feasible points of the face. `H` may have any sign. -/
theorem exists_move {x : κ → ℝ} {J : Finset ι} (hf : D.Feas x) (hs : ¬ D.Stat x J)
    (hbd : ∃ m, ∀ y, D.Feas y → m ≤ qModel D.H D.g y) :
    ∃ (p : κ → ℝ) (α : ℝ) (blk : Option ι), (∀ i ∈ J, D.a i ⬝ᵥ p = 0) ∧ 0 ≤ α ∧
      (qGrad D.H D.g x ⬝ᵥ p < 0 ∨ qGrad D.H D.g x ⬝ᵥ p = 0 ∧ p ⬝ᵥ (D.H *ᵥ p) < 0) ∧
      α * (p ⬝ᵥ (D.H *ᵥ p)) ≤ -(qGrad D.H D.g x ⬝ᵥ p) ∧ D.Feas (x + α • p) ∧
      (∀ b, blk = some b → D.Blocks (x + α • p) p b) ∧ (blk = none → D.Stat (x + α • p) J) := by
  obtain ⟨m, hm⟩ := hbd
  by_cases hneg : ∃ p : κ → ℝ, (∀ i ∈ J, D.a i ⬝ᵥ p = 0) ∧ p ⬝ᵥ (D.H *ᵥ p) ≤ 0 ∧
      (qGrad D.H D.g x ⬝ᵥ p < 0 ∨ qGrad D.H D.g x ⬝ᵥ p = 0 ∧ p ⬝ᵥ (D.H *ᵥ p) < 0)
  · obtain ⟨p, hp, hk, hd⟩ := hneg
    -- far along `p` the value is below `m`
    obtain ⟨αm, h0, hlow⟩ : ∃ αm : ℝ, 0 ≤ αm ∧ qModel D.H D.g (x + αm • p) < m := by
      have hid := fun t => lemmaD_identity D.H D.symm D.g x p t
      set γ := qGrad D.H D.g x ⬝ᵥ p
      set k := p ⬝ᵥ (D.H *ᵥ p)
      set M := |qModel D.H D.g x - m| + 1
      have hM : qModel D.H D.g x - m < M := by
        have := le_abs_self (qModel D.H D.g x - m); simp only [M]; linarith
      have hM1 : 1 ≤ M := by simp only [M]; linarith [abs_nonneg (qModel D.H D.g x - m)]
      rcases hd with hd | ⟨hd0, hd⟩
      · refine ⟨M / -γ, div_nonneg (by linarith) (by linarith), ?_⟩
        have h1 := hid (M / -γ)
        have h2 : M / -γ * γ = -M := by
          rw [div_neg, neg_mul, div_mul_cancel₀ _ hd.ne]
        rw [h2] at h1
        nlinarith [mul_nonneg (sq_nonneg (M / -γ)) (neg_nonneg.mpr hk)]
      · have ht0 : 0 ≤ 2 * M / -k := div_nonneg (by linarith) (by linarith)
        refine ⟨2 * M / -k + 1, by linarith, ?_⟩
        have h1 := hid (2 * M / -k + 1)
        rw [hd0, mul_zero, zero_add] at h1
        set t := 2 * M / -k
        have ht : t * -k = 2 * M := div_mul_cancel₀ _ (by linarith)
        nlinarith [mul_nonneg (mul_nonneg ht0 ht0) (show 0 ≤ -k by linarith)]
    obtain ⟨α, ha0, -, hfα, rfl | ⟨b, hb⟩⟩ := ratio_test hf p h0
    · exact absurd (hm _ hfα) (not_le.mpr hlow)
    · refine ⟨p, α, some b, hp, ha0, hd, ?_, hfα, fun b' h => by cases h; exact hb, by simp⟩
      have hg : qGrad D.H D.g x ⬝ᵥ p ≤ 0 := by
        rcases hd with hd | hd <;> [exact hd.le; exact hd.1.le]
      nlinarith [mul_nonneg ha0 (neg_nonneg.mpr hk)]
  · push Not at hneg
    have hflip : ∀ p ∈ D.face J, p ⬝ᵥ (D.H *ᵥ p) ≤ 0 →
        qGrad D.H D.g x ⬝ᵥ p = 0 ∧ p ⬝ᵥ (D.H *ᵥ p) = 0 := by
      intro p hp hk
      have h1 := hneg p hp hk
      have h2 := hneg (-p) ((D.face J).neg_mem hp) (by simpa [mulVec_neg] using hk)
      simp only [dotProduct_neg, mulVec_neg, neg_dotProduct, neg_neg, neg_nonneg, neg_eq_zero] at h2
      have h3 := le_antisymm h2.1 h1.1
      exact ⟨h3, le_antisymm hk (h1.2 h3)⟩
    obtain ⟨p, hp, hN⟩ := exists_newton D.H (qGrad D.H D.g x) (D.face J)
      fun d hd h => (hflip d hd h.le).1
    have hst : D.Stat (x + (1 : ℝ) • p) J := by
      intro d hd
      have := hN d hd
      rw [one_smul, qGrad, mulVec_add]
      rw [qGrad] at this
      rw [← this]
      congr 1
      abel
    have hNp := hN p hp
    rw [add_dotProduct, dotProduct_comm] at hNp
    have hk : 0 < p ⬝ᵥ (D.H *ᵥ p) := by
      by_contra hk
      obtain ⟨-, hk0⟩ := hflip p hp (not_lt.mp hk)
      refine hs fun d hd => ?_
      have h1 := hN d hd
      -- zero curvature at the minimum: `p` is in the kernel of `H` on the face
      have h2 : (D.H *ᵥ p) ⬝ᵥ d = 0 := by
        have hpos : ∀ t : ℝ, 0 ≤ (d + t • p) ⬝ᵥ (D.H *ᵥ (d + t • p)) := fun t => by
          by_contra hlt
          have h := hflip (d + t • p) ((D.face J).add_mem hd ((D.face J).smul_mem t hp))
            (not_le.mp hlt).le
          linarith [h.2, not_le.mp hlt]
        have hsym : p ⬝ᵥ (D.H *ᵥ d) = (D.H *ᵥ p) ⬝ᵥ d := by
          rw [dotProduct_mulVec, ← mulVec_transpose, D.symm.eq]
        have hex : ∀ t : ℝ, (d + t • p) ⬝ᵥ (D.H *ᵥ (d + t • p)) =
            d ⬝ᵥ (D.H *ᵥ d) + 2 * t * ((D.H *ᵥ p) ⬝ᵥ d) := fun t => by
          simp only [mulVec_add, mulVec_smul, dotProduct_add, add_dotProduct, dotProduct_smul,
            smul_dotProduct, smul_eq_mul, hsym, hk0]
          rw [dotProduct_comm d (D.H *ᵥ p)]
          ring
        by_contra hne
        have h3 := hpos (-(d ⬝ᵥ (D.H *ᵥ d) + 1) / (2 * ((D.H *ᵥ p) ⬝ᵥ d)))
        rw [hex] at h3
        have : 2 * (-(d ⬝ᵥ (D.H *ᵥ d) + 1) / (2 * ((D.H *ᵥ p) ⬝ᵥ d))) * ((D.H *ᵥ p) ⬝ᵥ d) =
            -(d ⬝ᵥ (D.H *ᵥ d) + 1) := by field_simp
        rw [this] at h3
        linarith
      rwa [add_dotProduct, h2, zero_add] at h1
    have hd : qGrad D.H D.g x ⬝ᵥ p < 0 := by linarith
    obtain ⟨α, ha0, ha1, hfα, rfl | ⟨b, hb⟩⟩ := ratio_test hf p zero_le_one
    · exact ⟨p, 1, none, hp, ha0, Or.inl hd, by linarith, hfα, by simp, fun _ => hst⟩
    · refine ⟨p, α, some b, hp, ha0, Or.inl hd, ?_, hfα, fun b' h => by cases h; exact hb, by simp⟩
      nlinarith [mul_le_mul_of_nonneg_right ha1 hk.le]

/-- **Rule C has no gap on a quadratic program** (steps of length zero included): from a state of
the method that is not terminal there is a step to a state of the method, if the objective is
bounded below on the feasible set. -/
theorem Good.progress {σ : MState ι (κ → ℝ)} (h : D.Good σ)
    (hbd : ∃ m, ∀ y, D.Feas y → m ≤ qModel D.H D.g y) (ht : ¬ (D.model app).Terminal σ) :
    ∃ σ', (D.model app).StepZ σ σ' ∧ D.Good σ' := by
  rcases hb : σ.blk with _ | b
  swap
  · obtain ⟨h1, h2, h3⟩ := h.held b hb
    refine ⟨_, .base (.add (car' := false) hb (by simp)) (Or.inl rfl),
      Finset.disjoint_insert_left.mpr ⟨fun h' => h2 (Finset.mem_union_right _ h'), h.disj⟩,
      h.temps, h.feas, fun i hi => ?_, h.frozen, ?_, by simp⟩
    · rcases Finset.mem_insert.mp hi with rfl | hi
      · exact h1
      · exact h.face i hi
    · simpa only [Finset.insert_union] using h3
  by_cases hd : (D.model app).done σ
  swap
  · obtain ⟨p, α, blk, hp, h0, hds, hmin, hf, hbl, hend⟩ :=
      exists_move h.feas (fun h' => hd (h.done_iff.mpr h')) hbd
    exact ⟨_, move_stepZ h hb (fun h' => hd (h.done_iff.mpr h')) hp h0 hds hmin hf hbl hend⟩
  have hs := h.done_iff.mp hd
  cases hc : σ.car
  swap
  · exact ⟨_, .base (.append hb hc hd) (Or.inl rfl), h.disj, h.temps, h.feas, h.face, h.frozen,
      h.indep, h.held⟩
  by_cases hta : ∃ j ∈ σ.T, (D.model app).thawAppOk σ j
  · obtain ⟨j, hj, hok⟩ := hta
    have hg := h.step (W := σ.W) (T := σ.T.erase j) subset_rfl (Finset.erase_subset _ _) (p := 0)
      (by simp) (α := 0) (by simpa using h.feas) σ.car (blk := σ.blk) (by simp [hb])
    refine ⟨_, .base (.thawAppend hb hc hd hj hok) (Or.inl rfl), ?_⟩
    simpa using hg
  push Not at hta
  by_cases hth : ∃ j ∈ σ.T, (D.model app).thawOk σ j
  · obtain ⟨j, hj, hok⟩ := hth
    obtain ⟨μ, hμ, hμj⟩ := id hok
    obtain ⟨p, α, blk, hp, h0, hds, hmin, hf, hbl, hend⟩ :=
      release_step h.feas h.indep hμ (Finset.mem_union_right _ hj) hμj
    refine ⟨_, thaw_stepZ h hb hc hs hta hj hok (fun i hi => ?_) h0 hds hmin hf hbl hend false⟩
    have hjW : j ∉ σ.W := fun h' => Finset.disjoint_left.mp h.disj h' hj
    exact hp i (TermModel.union_erase_right_sub _ _ _ hi) (by rintro rfl; simp [hjW] at hi)
  push Not at hth
  by_cases hdl : ∃ j ∈ σ.W, (D.model app).delOk σ j
  · obtain ⟨j, hj, hok⟩ := hdl
    obtain ⟨μ, hμ, hsg⟩ := id hok
    have hμj : μ j ≠ 0 := by rcases hsg with h | h <;> [exact h.2.2.ne; exact h.2.2.ne']
    obtain ⟨p, α, blk, hp, h0, hds, hmin, hf, hbl, hend⟩ :=
      release_step h.feas h.indep hμ (Finset.mem_union_left _ hj) hμj
    refine ⟨_, delete_stepZ h hb hc hs hta hth hj hok (fun i hi => ?_) h0 hds hmin hf hbl hend
      false⟩
    have hjT : j ∉ σ.T := fun h' => Finset.disjoint_left.mp h.disj hj h'
    exact hp i (TermModel.union_erase_left_sub _ _ _ hi) (by rintro rfl; simp [hjT] at hi)
  push Not at hdl
  exact absurd ⟨hb, hc, hd, hta, hth, hdl⟩ ht

/-! ### Terminal states -/

variable (D) in
/-- First-order conditions: multipliers for the gradient, each zero or of the sign that fits the
side at which the label is. -/
def Kkt (x : κ → ℝ) : Prop := D.Feas x ∧ ∃ μ : ι → ℝ, qGrad D.H D.g x = ∑ i, μ i • D.a i ∧
  ∀ i, (0 < μ i → (D.act x i : EReal) = D.lo i) ∧ (μ i < 0 → (D.act x i : EReal) = D.up i)

/-- **Terminal means first-order optimal.** Temporaries that are still held have multiplier zero. -/
theorem Good.kkt {σ : MState ι (κ → ℝ)} (h : D.Good σ) (ht : (D.model app).Terminal σ) :
    D.Kkt σ.x := by
  obtain ⟨-, -, hd, -, hth, hdl⟩ := ht
  obtain ⟨μ, hμ⟩ := (h.done_iff.mp hd).mult
  have hT : ∀ i ∈ σ.T, μ i = 0 := fun i hi => not_not.mp fun hne => hth i hi ⟨μ, hμ, hne⟩
  have hW : ∀ i, μ i ≠ 0 → i ∈ σ.W := fun i hi => by
    have h1 : i ∈ σ.W ∪ σ.T := not_not.mp fun hn => hi (hμ.1 i hn)
    exact (Finset.mem_union.mp h1).resolve_right fun hn => hi (hT i hn)
  refine ⟨h.feas, μ, hμ.2, fun i => ⟨fun hi => ?_, fun hi => ?_⟩⟩
  · have hiW := hW i hi.ne'
    rcases h.face i hiW with h1 | h1
    · exact h1
    · by_contra hne
      exact hdl i hiW ⟨μ, hμ, Or.inr ⟨h1, lt_of_le_of_ne (h.feas i).1 (Ne.symm hne), hi⟩⟩
  · have hiW := hW i hi.ne
    rcases h.face i hiW with h1 | h1
    · by_contra hne
      exact hdl i hiW ⟨μ, hμ, Or.inl ⟨h1, lt_of_le_of_ne (h.feas i).2 hne, hi⟩⟩
    · exact h1

omit [DecidableEq ι] in
/-- For a convex quadratic a first-order point is a global minimizer. -/
theorem Kkt.global_min {x : κ → ℝ} (h : D.Kkt x) (hpsd : ∀ d : κ → ℝ, 0 ≤ d ⬝ᵥ (D.H *ᵥ d))
    {y : κ → ℝ} (hy : D.Feas y) : qModel D.H D.g x ≤ qModel D.H D.g y := by
  obtain ⟨hx, μ, hμ, hs⟩ := h
  have h1 := lemmaD_identity D.H D.symm D.g x (y - x) 1
  rw [one_smul, add_sub_cancel] at h1
  have h2 : 0 ≤ qGrad D.H D.g x ⬝ᵥ (y - x) := by
    rw [hμ, sum_dotProduct]
    refine Finset.sum_nonneg fun i _ => ?_
    have h3 : D.a i ⬝ᵥ (y - x) = D.act y i - D.act x i := dotProduct_sub _ _ _
    rw [smul_dotProduct, smul_eq_mul, h3]
    rcases lt_trichotomy (μ i) 0 with h0 | h0 | h0
    · have h4 := (hy i).2
      rw [← (hs i).2 h0, EReal.coe_le_coe_iff] at h4
      nlinarith
    · rw [h0, zero_mul]
    · have h4 := (hy i).1
      rw [← (hs i).1 h0, EReal.coe_le_coe_iff] at h4
      nlinarith
  linarith [hpsd (y - x)]

/-- **A run that cannot be continued has ended at a first-order point**: a state of the method that
no step leaves to a state of the method is terminal and first-order optimal, if the objective is
bounded below. That runs are finite is a separate statement. -/
theorem Good.kkt_of_no_step {σ : MState ι (κ → ℝ)} (h : D.Good σ)
    (hbd : ∃ m, ∀ y, D.Feas y → m ≤ qModel D.H D.g y)
    (hno : ¬ ∃ σ', (D.model app).StepZ σ σ' ∧ D.Good σ') :
    (D.model app).Terminal σ ∧ D.Kkt σ.x := by
  have ht : (D.model app).Terminal σ := by
    by_contra ht
    exact hno (h.progress hbd ht)
  exact ⟨ht, h.kkt ht⟩

/-- **Some finite run ends at a first-order point**, from every state of the method, if the
objective is bounded below on the feasible set and, at EVERY feasible point, all rows at a side
together with the frozen rows are independent. T3 and `Enabled` are not assumed. That no run is
infinite is `no_infinite_run_qp`. -/
theorem qp_reaches (hbd : ∃ m, ∀ y, D.Feas y → m ≤ qModel D.H D.g y)
    (hl : ∀ x, D.Feas x → ∀ T ⊆ D.T0, (∀ i ∈ T, D.act x i = D.τ i) → D.Licq x T)
    (σ₀ : MState ι (κ → ℝ)) (h₀ : D.Good σ₀) :
    ∃ σ, Relation.ReflTransGen (D.model app).StepZ σ₀ σ ∧ (D.model app).Terminal σ ∧ D.Good σ ∧
      D.Kkt σ.x := by
  obtain ⟨σ, hr, ht, hg⟩ := TermModel.reaches_terminalZ (M := D.model app) (need := D.need)
    (P := D.Good) (fun σ h => ⟨h.inv, h.need (hl σ.x h.feas σ.T h.temps h.frozen)⟩)
    (fun σ h ht => h.progress hbd ht) σ₀ h₀
  exact ⟨σ, hr, ht, hg, hg.kkt ht⟩

/-! ### The machine with T3 -/

/-- **`Enabled` for the machine as it is (departures strictly lower `q`)**, under independence of
the active rows and with every temporary strictly between its sides. The directions are chosen in
the proof; they are not the directions of the method (`newton_departure_blocked`). -/
theorem enabled_of_licq (hbd : ∃ m, ∀ y, D.Feas y → m ≤ qModel D.H D.g y)
    (hl : ∀ x, D.Feas x → ∀ T ⊆ D.T0, (∀ i ∈ T, D.act x i = D.τ i) → D.Licq x T)
    (hT : ∀ i ∈ D.T0, D.lo i < (D.τ i : EReal) ∧ (D.τ i : EReal) < D.up i) :
    (D.model app).Enabled D.Good := by
  classical
  -- a release along which no active row and no temporary changes has positive length
  have key : ∀ σ, D.Good σ → ∀ (μ : ι → ℝ), D.Mult σ.x (σ.W ∪ σ.T) μ → ∀ j ∈ σ.W ∪ σ.T, μ j ≠ 0 →
      (∀ p : κ → ℝ, qGrad D.H D.g σ.x ⬝ᵥ p = μ j * (D.a j ⬝ᵥ p) → qGrad D.H D.g σ.x ⬝ᵥ p < 0 →
        ¬ D.Blocks σ.x p j) →
      ∃ (p : κ → ℝ) (α : ℝ) (blk : Option ι), (∀ i ∈ σ.W ∪ σ.T, i ≠ j → D.a i ⬝ᵥ p = 0) ∧
        D.Feas (σ.x + α • p) ∧ (∀ b, blk = some b → D.Blocks (σ.x + α • p) p b) ∧
        qModel D.H D.g (σ.x + α • p) < qModel D.H D.g σ.x := by
    intro σ h μ hμ j hj h0 hnb
    let J : Finset ι := (Finset.univ.filter fun i => D.AtSide σ.x i) ∪ σ.T
    have hsub : σ.W ∪ σ.T ⊆ J := Finset.union_subset_union
      (fun i hi => Finset.mem_filter.mpr ⟨Finset.mem_univ _, h.face i hi⟩) subset_rfl
    have hJ : LinearIndepOn ℝ D.a (J : Set ι) := by
      have := hl σ.x h.feas σ.T h.temps h.frozen
      simpa [J, Licq] using this
    have hμ' : D.Mult σ.x J μ := ⟨fun i hi => hμ.1 i fun h' => hi (hsub h'), hμ.2⟩
    obtain ⟨p, α, blk, hp, h1, hd, hmin, hf, hb, hend⟩ := release_step h.feas hJ hμ' (hsub hj) h0
    refine ⟨p, α, blk, fun i hi => hp i (hsub hi), hf, hb, q_lt ?_ (Or.inl hd) hmin⟩
    rcases h1.eq_or_lt with rfl | h1
    · rcases blk with _ | b
      · exact hend rfl
      have hbb := hb b rfl
      rw [zero_smul, add_zero] at hbb
      have hbj : b = j := by
        by_contra hne
        exact hbb.atSide.2 (hp b (Finset.mem_union_left _
          (Finset.mem_filter.mpr ⟨Finset.mem_univ _, hbb.atSide.1⟩)) hne)
      exact absurd (hbj ▸ hbb) (hnb p (hμ'.slope hp) hd)
    · exact h1
  refine ⟨fun σ _ h hb hd => ?_, fun σ _ h b hb => ?_, fun σ _ h hb hc hd j hj hok => ?_,
    fun σ _ h hb hc hd => ⟨h.disj, h.temps, h.feas, h.face, h.frozen, h.indep, h.held⟩,
    fun σ _ h hb hc hd hta j hj hok => ?_, fun σ _ h hb hc hd hta hth j hj hok => ?_⟩
  · obtain ⟨p, α, blk, hp, h0, hds, hmin, hf, hbl, hend⟩ :=
      exists_move h.feas (fun h' => hd (h.done_iff.mpr h')) hbd
    have hg := h.step subset_rfl subset_rfl hp hf σ.car hbl
    refine ⟨σ.x + α • p, ?_, ?_⟩
    · rcases h0.eq_or_lt with rfl | h0
      · simp
      · exact (q_lt (D := D) h0 hds hmin).le
    · rcases blk with _ | b
      · left
        rw [← hb] at hg
        exact ⟨hg.done_iff.mpr (hend rfl), hg⟩
      · have := (hg.inv (app := app)).2 b rfl
        exact Or.inr ⟨b, this.1, this.2, hg⟩
  · obtain ⟨h1, h2, h3⟩ := h.held b hb
    refine ⟨false, by simp, Finset.disjoint_insert_left.mpr
      ⟨fun h' => h2 (Finset.mem_union_right _ h'), h.disj⟩, h.temps, h.feas, fun i hi => ?_,
      h.frozen, ?_, by simp⟩
    · rcases Finset.mem_insert.mp hi with rfl | hi
      · exact h1
      · exact h.face i hi
    · simpa only [Finset.insert_union] using h3
  · have hg := h.step (W := σ.W) (T := σ.T.erase j) subset_rfl (Finset.erase_subset _ _) (p := 0)
      (by simp) (α := 0) (by simpa using h.feas) σ.car (blk := σ.blk) (by simp [hb])
    simpa using hg
  · obtain ⟨μ, hμ, hμj⟩ := id hok
    obtain ⟨p, α, blk, hp, hf, hbl, hq⟩ := key σ h μ hμ j (Finset.mem_union_right _ hj) hμj
      fun p _ _ hbb => by
        have h1 := hT j (h.temps hj)
        rw [← h.frozen j hj] at h1
        rcases hbb.atSide.1 with h2 | h2
        · exact h1.1.ne' h2
        · exact h1.2.ne h2
    have hjW : j ∉ σ.W := fun h' => Finset.disjoint_left.mp h.disj h' hj
    have hg := h.step subset_rfl (Finset.erase_subset j σ.T) (fun i hi => hp i
      (TermModel.union_erase_right_sub _ _ _ hi) (by rintro rfl; simp [hjW] at hi)) hf false hbl
    exact ⟨_, false, blk, hq, (hg.inv (app := app)).2, hg⟩
  · obtain ⟨μ, hμ, hsg⟩ := id hok
    have hμj : μ j ≠ 0 := by rcases hsg with h | h <;> [exact h.2.2.ne; exact h.2.2.ne']
    obtain ⟨p, α, blk, hp, hf, hbl, hq⟩ := key σ h μ hμ j (Finset.mem_union_left _ hj) hμj
      fun p hs hd hbb => by
        rw [hs] at hd
        rcases hsg with ⟨h1, h2, h3⟩ | ⟨h1, h2, h3⟩ <;> rcases hbb with ⟨h4, h5⟩ | ⟨h4, h5⟩
        · exact h2.ne h4
        · nlinarith
        · nlinarith
        · exact h2.ne' h4
    have hjT : j ∉ σ.T := fun h' => Finset.disjoint_left.mp h.disj hj h'
    have hg := h.step (Finset.erase_subset j σ.W) subset_rfl (fun i hi => hp i
      (TermModel.union_erase_left_sub _ _ _ hi) (by rintro rfl; simp [hjT] at hi)) hf false hbl
    exact ⟨_, false, blk, hq, (hg.inv (app := app)).2, hg⟩

end QpData

end QpLink

end QpKernelProofs
