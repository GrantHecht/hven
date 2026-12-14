import GlobalizationProofs.Nonsmooth.CompositeArmijo

/-!
# Nonsmooth composites, file 5: the SOC Armijo conjunct with `q` tied to the Hessian (S8-R)

The replacement for file 4's S8 bookkeeping statements (faithfulness review @ 6ec655de9,
item 3; statements approved by the lead 2026-12-14, `notes/nonsmooth-file4-statements.md`
§S8-R). Reviewed 2026-12-14: review by Opus at 6ec655de9; re-review plus first review of
SocArmijo by Opus at 1cc23f4a2; signed off 2026-12-14. Reviewed means the statements and prose
are faithful as scoped, nothing more: it is not a solver-run convergence claim, and a
conditional schema stays conditional. Code pinned at `m8-api-round` @ f651ed1f8.

* (i) `arc_expansion_of_lipschitz_hessian`: along the arc `(x, d, w)` the second
  coefficient is DERIVED, `q = φ''(x)(d,d) + φ'(x)(w)` (Euclidean: `dᵀ∇²φ d + ∇φ·w`), and the
  finite-scale remainder is bounded by `arcRemainderCoeff ‖φ''(x)‖ L ‖d‖ ‖w‖ t · t²` from the
  NAMED center-Lipschitz Hessian constant `L` (H-LIPHESS) — nothing about the remainder is
  assumed. The little-o `HasArcExpansionAt` conjunct ties it to the module's predicates.
* (ii)+(iii) `soc_full_step_armijo_conjunct`: the KLV Eq. (11) Armijo CONJUNCT (on `f` alone,
  `funnel.cpp:90`) at the judged SOC point `x + (p + s)` (`sqp_solver.cpp:11652`), against the
  code's model decrease `modelDecrease = −(g·p + ½·H(p,p))` (`sqp_solver.cpp:1217-1225`),
  under the hypothesis H-SOCGAP, checkable given `L` (`B(1)` contains the named-empirical
  Lipschitz constant `L` of H-LIPHESS). `soc_armijo_identity` shows H-SOCGAP is SHARP: the
  actual decrease `φ(x) − φ(x+p+s)` equals `Δ − ½(φ''−H)(p,p) − φ'(x)s − R` exactly, `R` the
  arc remainder at 1; the Armijo margin is that minus `σΔ`.
* (iv) Powell's classical Maratos problem (Chamberlain, Powell, Lemaréchal & Pedersen 1982,
  §3, Eqs. (3.1)–(3.4), parameter 2): the full step raises `h` and FAILS Armijo, the
  `soc.h:41-48`-shifted correction PASSES; and the consistency instance
  (`powell_socgap`, `powell_soc_armijo_via_conjunct`, PROCESS rule 5): H-SOCGAP holds at
  Powell's data for `|sin θ| ≤ 1/50`, so (ii) applies non-vacuously (the `1/50` is an
  artifact of the loose remainder bound, not of the problem; see `powell_socgap`).

Per-arc throughout (condition 4).
-/

namespace GlobalizationProofs
namespace Nonsmooth
open Filter Topology Asymptotics

section General

variable {E : Type*} [NormedAddCommGroup E] [NormedSpace ℝ E]

/-! ## (i) The expansion with `q` tied to the Hessian and `R` derived -/

/-- **The derived remainder coefficient** `B(t)`: with `M = ‖φ''(x)‖`, `L` the named
center-Lipschitz constant of `φ''` at `x`, `nd = ‖d‖`, `nw = ‖w‖`, `r = t·nd + t²/2·nw` (bounds
`‖γ(t) − x‖`) and `v = nd + t·nw` (bounds `‖γ'(t)‖`):
`B(t) = L·r·v² + M·(2t·nd·nw + t²·nw²) + (M + L·r)·r·nw`. -/
noncomputable def arcRemainderCoeff (M L nd nw t : ℝ) : ℝ :=
  L * (t * nd + t ^ 2 / 2 * nw) * (nd + t * nw) ^ 2
    + M * (2 * t * nd * nw + t ^ 2 * nw ^ 2)
    + (M + L * (t * nd + t ^ 2 / 2 * nw)) * (t * nd + t ^ 2 / 2 * nw) * nw

/-- `B` is monotone in `t ≥ 0`. -/
theorem arcRemainderCoeff_mono {M L nd nw u t : ℝ} (hM : 0 ≤ M) (hL : 0 ≤ L) (hd : 0 ≤ nd)
    (hw : 0 ≤ nw) (hu : 0 ≤ u) (hut : u ≤ t) :
    arcRemainderCoeff M L nd nw u ≤ arcRemainderCoeff M L nd nw t := by
  have ht : 0 ≤ t := hu.trans hut
  have hr : 0 ≤ t * nd + t ^ 2 / 2 * nw :=
    add_nonneg (mul_nonneg ht hd) (mul_nonneg (by positivity) hw)
  unfold arcRemainderCoeff
  gcongr

/-- `B(0) = 0`. -/
theorem arcRemainderCoeff_zero (M L nd nw : ℝ) : arcRemainderCoeff M L nd nw 0 = 0 := by
  simp [arcRemainderCoeff]

/-- `B` is continuous (so `B(t) → 0` as `t → 0⁺`). -/
theorem continuous_arcRemainderCoeff (M L nd nw : ℝ) :
    Continuous (arcRemainderCoeff M L nd nw) := by
  unfold arcRemainderCoeff
  fun_prop

/-- The arc's velocity: `γ'(t) = d + t·w`. -/
theorem hasDerivAt_arcPath (x d w : E) (t : ℝ) :
    HasDerivAt (arcPath x d w) (d + t • w) t := by
  have h1 := (hasDerivAt_id t).smul_const d
  have h2 := ((hasDerivAt_pow 2 t).div_const 2).smul_const w
  have h3 := (h1.add h2).const_add x
  convert h3 using 1
  · funext s; simp [arcPath, add_assoc]
  · simp only [one_smul]
    congr 1
    congr 1
    push_cast
    ring

/-- `‖γ(t) − x‖ ≤ t·‖d‖ + t²/2·‖w‖`. -/
theorem norm_arcPath_sub_le (x d w : E) {t : ℝ} (ht : 0 ≤ t) :
    ‖arcPath x d w t - x‖ ≤ t * ‖d‖ + t ^ 2 / 2 * ‖w‖ := by
  have he : arcPath x d w t - x = t • d + (t ^ 2 / 2) • w := by
    simp [arcPath, add_assoc]
  rw [he]
  refine (norm_add_le _ _).trans ?_
  rw [norm_smul, norm_smul, Real.norm_of_nonneg ht,
    Real.norm_of_nonneg (by positivity : (0 : ℝ) ≤ t ^ 2 / 2)]

/-- **The pointwise curvature bound**: with `ψ = φ ∘ γ`,
`ψ''(u) = φ''(γu)(v,v) + φ'(γu)(w)`, `v = d + u·w`, and `|ψ''(u) − q| ≤ B(t)` for `0 ≤ u ≤ t`.
Three terms: the Hessian moved (H-LIPHESS), the velocity moved (`‖φ''(x)‖`), and the gradient
moved (mean value on `S ∩ closedBall x ‖γu − x‖`, convex). -/
theorem arc_curvature_bound
    {φ' : E → E →L[ℝ] ℝ} {φ'' : E → E →L[ℝ] E →L[ℝ] ℝ}
    {S : Set E} {x d w : E} {L u t : ℝ}
    (hS : Convex ℝ S) (hxS : x ∈ S) (hγS : arcPath x d w u ∈ S)
    (hφ' : ∀ y ∈ S, HasFDerivAt φ' (φ'' y) y)
    (hL : 0 ≤ L) (hlip : ∀ y ∈ S, ‖φ'' y - φ'' x‖ ≤ L * ‖y - x‖)
    (hu : 0 ≤ u) (hut : u ≤ t) :
    |(φ'' (arcPath x d w u) (d + u • w) (d + u • w) + φ' (arcPath x d w u) w)
        - (φ'' x d d + φ' x w)| ≤ arcRemainderCoeff ‖φ'' x‖ L ‖d‖ ‖w‖ t := by
  have hρr : ‖arcPath x d w u - x‖ ≤ t * ‖d‖ + t ^ 2 / 2 * ‖w‖ := by
    have h := norm_arcPath_sub_le x d w hu
    have h2 : u * ‖d‖ + u ^ 2 / 2 * ‖w‖ ≤ t * ‖d‖ + t ^ 2 / 2 * ‖w‖ := by gcongr
    linarith
  have hvn : ‖d + u • w‖ ≤ ‖d‖ + t * ‖w‖ := by
    refine (norm_add_le _ _).trans ?_
    rw [norm_smul, Real.norm_of_nonneg hu]
    gcongr
  have hexp : φ'' x (d + u • w) (d + u • w)
      = φ'' x d d + u * φ'' x d w + u * φ'' x w d + u ^ 2 * φ'' x w w := by
    simp only [map_add, map_smul, add_apply,
      smul_apply, smul_eq_mul]
    ring
  generalize arcPath x d w u = γ at hγS hρr ⊢
  generalize d + u • w = v at hvn hexp ⊢
  have hM0 : 0 ≤ ‖φ'' x‖ := ContinuousLinearMap.opNorm_nonneg _
  have hρ0 : 0 ≤ ‖γ - x‖ := norm_nonneg _
  have hut2 : u ^ 2 ≤ t ^ 2 := by gcongr
  -- term 1: the Hessian moved
  have h1 : |(φ'' γ - φ'' x) v v| ≤ L * ‖γ - x‖ * ‖v‖ ^ 2 := by
    rw [← Real.norm_eq_abs]
    refine ((φ'' γ - φ'' x).le_opNorm₂ v v).trans ?_
    have h := hlip γ hγS
    have h' : ‖φ'' γ - φ'' x‖ * ‖v‖ * ‖v‖ ≤ L * ‖γ - x‖ * ‖v‖ * ‖v‖ := by gcongr
    nlinarith
  -- term 2: the velocity moved
  have hb : ∀ a b : E, |φ'' x a b| ≤ ‖φ'' x‖ * ‖a‖ * ‖b‖ := fun a b => by
    rw [← Real.norm_eq_abs]; exact (φ'' x).le_opNorm₂ a b
  have h2 : |φ'' x v v - φ'' x d d|
      ≤ ‖φ'' x‖ * (2 * t * ‖d‖ * ‖w‖ + t ^ 2 * ‖w‖ ^ 2) := by
    rw [hexp]
    have e1 := abs_le.mp (hb d w)
    have e2 := abs_le.mp (hb w d)
    have e3 := abs_le.mp (hb w w)
    have hdw : 0 ≤ ‖φ'' x‖ * ‖d‖ * ‖w‖ := by positivity
    have hww : 0 ≤ ‖φ'' x‖ * ‖w‖ * ‖w‖ := by positivity
    have hcomm : ‖φ'' x‖ * ‖w‖ * ‖d‖ = ‖φ'' x‖ * ‖d‖ * ‖w‖ := by ring
    rw [hcomm] at e2
    rw [abs_le]
    constructor <;>
      nlinarith [mul_le_mul_of_nonneg_right hut hdw, mul_le_mul_of_nonneg_right hut2 hww,
        mul_le_mul_of_nonneg_left e1.1 hu, mul_le_mul_of_nonneg_left e1.2 hu,
        mul_le_mul_of_nonneg_left e2.1 hu, mul_le_mul_of_nonneg_left e2.2 hu,
        mul_le_mul_of_nonneg_left e3.1 (sq_nonneg u), mul_le_mul_of_nonneg_left e3.2 (sq_nonneg u)]
  -- term 3: the gradient moved (mean value on S ∩ closedBall x ‖γ − x‖)
  have h3 : ‖φ' γ - φ' x‖ ≤ (‖φ'' x‖ + L * ‖γ - x‖) * ‖γ - x‖ := by
    have hK : Convex ℝ (S ∩ Metric.closedBall x ‖γ - x‖) := hS.inter (convex_closedBall _ _)
    have hxK : x ∈ S ∩ Metric.closedBall x ‖γ - x‖ := ⟨hxS, Metric.mem_closedBall_self hρ0⟩
    have hγK : γ ∈ S ∩ Metric.closedBall x ‖γ - x‖ :=
      ⟨hγS, by rw [Metric.mem_closedBall, dist_eq_norm]⟩
    have hder : ∀ y ∈ S ∩ Metric.closedBall x ‖γ - x‖,
        HasFDerivWithinAt φ' (φ'' y) (S ∩ Metric.closedBall x ‖γ - x‖) y :=
      fun y hy => (hφ' y hy.1).hasFDerivWithinAt
    have hbd : ∀ y ∈ S ∩ Metric.closedBall x ‖γ - x‖, ‖φ'' y‖ ≤ ‖φ'' x‖ + L * ‖γ - x‖ := by
      intro y hy
      have hy1 := hlip y hy.1
      have hy2 : ‖y - x‖ ≤ ‖γ - x‖ := by
        have h := hy.2
        rwa [Metric.mem_closedBall, dist_eq_norm] at h
      have hy3 : L * ‖y - x‖ ≤ L * ‖γ - x‖ := mul_le_mul_of_nonneg_left hy2 hL
      have htri := norm_sub_norm_le (φ'' y) (φ'' x)
      linarith
    exact hK.norm_image_sub_le_of_norm_hasFDerivWithin_le hder hbd hxK hγK
  have h3' : |(φ' γ - φ' x) w| ≤ (‖φ'' x‖ + L * ‖γ - x‖) * ‖γ - x‖ * ‖w‖ := by
    rw [← Real.norm_eq_abs]
    exact ((φ' γ - φ' x).le_opNorm w).trans
      (mul_le_mul_of_nonneg_right h3 (norm_nonneg w))
  -- assemble
  have hsplit : (φ'' γ v v + φ' γ w) - (φ'' x d d + φ' x w)
      = (φ'' γ - φ'' x) v v + (φ'' x v v - φ'' x d d) + (φ' γ - φ' x) w := by
    simp only [sub_apply]; ring
  rw [hsplit]
  have hv2 : ‖v‖ ^ 2 ≤ (‖d‖ + t * ‖w‖) ^ 2 := by gcongr
  have hsum : |(φ'' γ - φ'' x) v v + (φ'' x v v - φ'' x d d) + (φ' γ - φ' x) w|
      ≤ |(φ'' γ - φ'' x) v v| + |φ'' x v v - φ'' x d d| + |(φ' γ - φ' x) w| := by
    linarith [abs_add_le ((φ'' γ - φ'' x) v v) (φ'' x v v - φ'' x d d),
      abs_add_le ((φ'' γ - φ'' x) v v + (φ'' x v v - φ'' x d d)) ((φ' γ - φ' x) w)]
  have hρr0 : 0 ≤ t * ‖d‖ + t ^ 2 / 2 * ‖w‖ := hρ0.trans hρr
  have k1 : L * ‖γ - x‖ * ‖v‖ ^ 2
      ≤ L * (t * ‖d‖ + t ^ 2 / 2 * ‖w‖) * (‖d‖ + t * ‖w‖) ^ 2 := by gcongr
  have k3 : (‖φ'' x‖ + L * ‖γ - x‖) * ‖γ - x‖ * ‖w‖
      ≤ (‖φ'' x‖ + L * (t * ‖d‖ + t ^ 2 / 2 * ‖w‖)) * (t * ‖d‖ + t ^ 2 / 2 * ‖w‖) * ‖w‖ := by
    gcongr
  unfold arcRemainderCoeff
  linarith

/-- **(i) The arc expansion, `q` tied to the Hessian, `R` derived** (S8-R (i)). Along the
arc `(x, d, w)`, `φ` has the one-sided expansion with slope `φ'(x)(d)` and second coefficient
`q = φ''(x)(d,d) + φ'(x)(w)` — in Euclidean coordinates `dᵀ∇²φ(x)d + ∇φ(x)·w` — and at every
finite scale `t ∈ [0, T]` the remainder is at most `B(t)·t²` (`arcRemainderCoeff`).

Hypotheses: **H-C2** (`hφ`, `hφ'`): `φ'`, `φ''` are the derivatives of `φ`, `φ'` at every
point of the convex set `S` (`hS`) containing the arc on `[0, T]` (`harc`); for the SQP
objective, `φ` is `f` scaled by `obj_scale` (`sqp_solver.cpp:1189-1191`). **H-LIPHESS**
(`hL`, `hlip`): `φ''` is center-Lipschitz at `x` on `S` with the NAMED constant `L` — weaker
than a global Lipschitz Hessian; a model-contract property, not code-checkable
[named-empirical]. `‖φ''(x)‖` is a value, not an assumption. Per-arc (condition 4). The
remainder factor is `t²` (two mean-value passes), not the sharp `t²/2`. -/
theorem arc_expansion_of_lipschitz_hessian
    {φ : E → ℝ} {φ' : E → E →L[ℝ] ℝ} {φ'' : E → E →L[ℝ] E →L[ℝ] ℝ}
    {S : Set E} {x d w : E} {L T : ℝ}
    (hS : Convex ℝ S) (hT : 0 < T)
    (harc : ∀ t ∈ Set.Icc (0 : ℝ) T, arcPath x d w t ∈ S)
    (hφ : ∀ y ∈ S, HasFDerivAt φ (φ' y) y)
    (hφ' : ∀ y ∈ S, HasFDerivAt φ' (φ'' y) y)
    (hL : 0 ≤ L)
    (hlip : ∀ y ∈ S, ‖φ'' y - φ'' x‖ ≤ L * ‖y - x‖) :
    HasArcExpansionAt φ x d w (φ' x d) (φ'' x d d + φ' x w) ∧
      ∀ t ∈ Set.Icc (0 : ℝ) T,
        |φ (arcPath x d w t) - φ x - t * φ' x d - t ^ 2 / 2 * (φ'' x d d + φ' x w)|
          ≤ arcRemainderCoeff ‖φ'' x‖ L ‖d‖ ‖w‖ t * t ^ 2 := by
  have hxS : x ∈ S := by simpa using harc 0 ⟨le_rfl, hT.le⟩
  have hM0 : 0 ≤ ‖φ'' x‖ := ContinuousLinearMap.opNorm_nonneg _
  have hψ : ∀ u ∈ Set.Icc (0 : ℝ) T, HasDerivAt (fun s => φ (arcPath x d w s))
      (φ' (arcPath x d w u) (d + u • w)) u :=
    fun u hu => (hφ _ (harc u hu)).comp_hasDerivAt u (hasDerivAt_arcPath x d w u)
  have hψ1 : ∀ u ∈ Set.Icc (0 : ℝ) T, HasDerivAt (fun s => φ' (arcPath x d w s) (d + s • w))
      (φ'' (arcPath x d w u) (d + u • w) (d + u • w) + φ' (arcPath x d w u) w) u := by
    intro u hu
    have hc : HasDerivAt (fun s => φ' (arcPath x d w s)) (φ'' (arcPath x d w u) (d + u • w)) u :=
      (hφ' _ (harc u hu)).comp_hasDerivAt u (hasDerivAt_arcPath x d w u)
    have hv : HasDerivAt (fun s : ℝ => d + s • w) w u := by
      simpa using ((hasDerivAt_id u).smul_const w).const_add d
    exact hc.clm_apply hv
  have hfin : ∀ t ∈ Set.Icc (0 : ℝ) T,
      |φ (arcPath x d w t) - φ x - t * φ' x d - t ^ 2 / 2 * (φ'' x d d + φ' x w)|
        ≤ arcRemainderCoeff ‖φ'' x‖ L ‖d‖ ‖w‖ t * t ^ 2 := by
    intro t ht
    have hsub : Set.Icc (0 : ℝ) t ⊆ Set.Icc 0 T := Set.Icc_subset_Icc le_rfl ht.2
    have hB0 : 0 ≤ arcRemainderCoeff ‖φ'' x‖ L ‖d‖ ‖w‖ t := by
      have := arcRemainderCoeff_mono hM0 hL (norm_nonneg d) (norm_nonneg w) le_rfl ht.1
      rwa [arcRemainderCoeff_zero] at this
    -- pass 1: the slope's deviation, ≤ B(t)·u
    have pass1 := norm_image_sub_le_of_norm_deriv_le_segment'
      (f := fun s => φ' (arcPath x d w s) (d + s • w) - s * (φ'' x d d + φ' x w))
      (f' := fun u => (φ'' (arcPath x d w u) (d + u • w) (d + u • w)
        + φ' (arcPath x d w u) w) - (φ'' x d d + φ' x w))
      (C := arcRemainderCoeff ‖φ'' x‖ L ‖d‖ ‖w‖ t)
      (fun u hu => ((hψ1 u (hsub hu)).sub (hasDerivAt_mul_const _)).hasDerivWithinAt)
      (fun u hu => by
        rw [Real.norm_eq_abs]
        exact arc_curvature_bound hS hxS (harc u (hsub (Set.Ico_subset_Icc_self hu))) hφ' hL
          hlip hu.1 hu.2.le)
    -- pass 2: the value's deviation, ≤ B(t)·t·t
    have pass2 := norm_image_sub_le_of_norm_deriv_le_segment'
      (f := fun s => φ (arcPath x d w s) - s * φ' x d - s ^ 2 / 2 * (φ'' x d d + φ' x w))
      (f' := fun u => φ' (arcPath x d w u) (d + u • w) - φ' x d - u * (φ'' x d d + φ' x w))
      (C := arcRemainderCoeff ‖φ'' x‖ L ‖d‖ ‖w‖ t * t)
      (fun u hu => by
        have h := (((hψ u (hsub hu)).sub (hasDerivAt_mul_const (φ' x d))).sub
          (((hasDerivAt_pow 2 u).div_const 2).mul_const (φ'' x d d + φ' x w)))
        convert h.hasDerivWithinAt using 1
        push_cast
        ring)
      (fun u hu => by
        have h := pass1 u (Set.Ico_subset_Icc_self hu)
        simp only [arcPath_zero, zero_smul, add_zero, zero_mul, sub_zero] at h
        have hu' : arcRemainderCoeff ‖φ'' x‖ L ‖d‖ ‖w‖ t * u
            ≤ arcRemainderCoeff ‖φ'' x‖ L ‖d‖ ‖w‖ t * t :=
          mul_le_mul_of_nonneg_left hu.2.le hB0
        have he : φ' (arcPath x d w u) (d + u • w) - φ' x d - u * (φ'' x d d + φ' x w)
            = φ' (arcPath x d w u) (d + u • w) - u * (φ'' x d d + φ' x w) - φ' x d := by ring
        rw [he]
        exact h.trans hu')
    have h := pass2 t ⟨ht.1, le_rfl⟩
    simp only [arcPath_zero, zero_mul, sub_zero, ne_eq, OfNat.ofNat_ne_zero, not_false_eq_true,
      zero_pow, zero_div] at h
    rw [Real.norm_eq_abs] at h
    have he : φ (arcPath x d w t) - t * φ' x d - t ^ 2 / 2 * (φ'' x d d + φ' x w) - φ x
        = φ (arcPath x d w t) - φ x - t * φ' x d - t ^ 2 / 2 * (φ'' x d d + φ' x w) := by ring
    rw [he] at h
    calc _ ≤ _ := h
      _ = arcRemainderCoeff ‖φ'' x‖ L ‖d‖ ‖w‖ t * t ^ 2 := by ring
  refine ⟨?_, hfin⟩
  rw [HasArcExpansionAt, hasRightExpansionAt_iff]
  intro ε hε
  have hlim : Tendsto (arcRemainderCoeff ‖φ'' x‖ L ‖d‖ ‖w‖) (𝓝[>] (0 : ℝ)) (𝓝 0) := by
    have h := (continuous_arcRemainderCoeff ‖φ'' x‖ L ‖d‖ ‖w‖).tendsto 0
    rw [arcRemainderCoeff_zero] at h
    exact h.mono_left nhdsWithin_le_nhds
  filter_upwards [hlim (Iio_mem_nhds hε), Ioo_mem_nhdsGT hT] with t hBt ht
  have h := hfin t ⟨ht.1.le, ht.2.le⟩
  rw [arcPath_zero]
  have he : φ (arcPath x d w t) - φ x - φ' x d * t - (φ'' x d d + φ' x w) / 2 * t ^ 2
      = φ (arcPath x d w t) - φ x - t * φ' x d - t ^ 2 / 2 * (φ'' x d d + φ' x w) := by ring
  rw [he]
  exact h.trans (mul_le_mul_of_nonneg_right (le_of_lt hBt) (sq_nonneg t))

/-! ## (ii)+(iii) The f-type Armijo conjunct at the judged SOC point, with the code's `Δ` -/

/-- **The code's model decrease** `Δ = −(g·p + ½·H(p,p))` — `detail::predicted_decrease`,
`sqp_solver.cpp:1217-1225`, computed as `pred_df` at `:11415-11416` and reused UNCHANGED for
the SOC trial at `:11667`; `H` is a NAMED model Hessian (the QP's `qp.H`), `g` the QP's
`qp.g = obj_scale·∇f` (`:1189-1191`). -/
noncomputable def modelDecrease (g : E →L[ℝ] ℝ) (H : E →L[ℝ] E →L[ℝ] ℝ) (p : E) : ℝ :=
  -(g p + 1 / 2 * H p p)

/-- The judged SOC point `x + (p + s)` (`sqp_solver.cpp:11652`, `s := qs_soc.x − p`) is the
`t = 1` point of the arc `(x, p, 2•s)`. -/
theorem arcPath_one_two_smul (x p s : E) : arcPath x p ((2 : ℝ) • s) 1 = x + (p + s) := by
  rw [arcPath, smul_smul]
  norm_num
  abel

/-- **Sharpness of H-SOCGAP** (the lead's bookkeeping check): with `d = p`, `w = 2s`, the arc's
`t = 1` point is `x + p + s` and `q = φ''(x)(p,p) + 2φ'(x)(s)`, and EXACTLY
`φ(x) − φ(x+p+s) = Δ − ½(φ''(x)(p,p) − H(p,p)) − φ'(x)(s) − R`, `R` the arc remainder at
`t = 1` (the quantity (i) bounds by `B(1)`). A pure identity, no hypotheses: H-SOCGAP is this
identity's Armijo condition with `R` replaced by its bound `B(1)` — the equality case up to
`R`. -/
theorem soc_armijo_identity (φ : E → ℝ) (φ' : E → E →L[ℝ] ℝ) (φ'' : E → E →L[ℝ] E →L[ℝ] ℝ)
    (H : E →L[ℝ] E →L[ℝ] ℝ) (x p s : E) :
    φ x - φ (x + (p + s))
      = modelDecrease (φ' x) H p - 1 / 2 * (φ'' x p p - H p p) - φ' x s
        - (φ (arcPath x p ((2 : ℝ) • s) 1) - φ x - 1 * φ' x p
            - 1 ^ 2 / 2 * (φ'' x p p + φ' x ((2 : ℝ) • s))) := by
  rw [arcPath_one_two_smul, map_smul, smul_eq_mul, modelDecrease]
  ring

/-- **(ii)+(iii) The f-type Armijo CONJUNCT at the judged SOC point** (S8-R (ii)+(iii)):
`kFunnelSigma·Δ ≤ f(x) − f(x_soc)` (KLV Eq. (11), on `f` ALONE, `funnel.cpp:90`), with
`x_soc = x + (p + s)` (`sqp_solver.cpp:11652`), `p` the rejected step, `s = qs_soc.x − p`, and `Δ`
the code's `pred_df` (`modelDecrease`, `H` a named model Hessian).

**H-SOCGAP** (`hgap`) is a HYPOTHESIS: `½(φ''(x)−H)(p,p) + φ'(x)(s) + B(1) ≤ (1−σ)·Δ`,
checkable given `L` (`B(1)` contains the named-empirical Lipschitz constant `L` of H-LIPHESS)
— the explicit model gap, the arc term `φ'(x)(s)` (THE ARC'S EXTRA POWER; at `s = 0` this is
the ray statement), and the derived remainder. The shipped SOC is NOT shown to achieve it in
general; it is shown only at Powell's data under the named idealizations (`powell_socgap`). It
is sharp up to `R` (`soc_armijo_identity`). Plus H-C2 and H-LIPHESS of (i) at `T = 1`.

The "model gap" `½(φ''(x)−H)(p,p)` is NOT small: with `H` the Lagrangian Hessian it is
Θ(‖p‖²), the same order as `Δ` (`3Δ` at Powell's data), and H-SOCGAP holds only because the
arc term `φ'(x)(s)` cancels it — which needs first-order stationarity and the SOC achieving
`J·s = −(c(x+p) − c(x) − J·p)`; that joint cancellation IS the Maratos mechanism, so the gap
must not be read as an approximation error.

This is the Armijo CONJUNCT ONLY. Acceptance by `FunnelStrategy::judge` also needs finite
values (`funnel.cpp:47-51`), `h_new ≤ width` (Eq. (8), `:63`), and the f-type switching branch
`pred_df ≥ δ·h_old²` (Eq. (10), `:86`); on the h-type branch Eq. (12) (`:98`) decides and this
theorem says nothing; in full-step mode (`:58`) every finite trial is accepted and nothing here
applies. Tolerance gaps (PROCESS rule 7): `pred_df` comes from the quasi-Newton bridge when one
is active (`sqp_solver.cpp:11415`), whose model this `H` must then name; QP solves are inexact;
`obj_scale`/solve scaling must match `φ`; with an equality-basis reduction the SOC uses
`build_reduced_soc_subproblem` (`:11540-11544`), not modelled; floating-point evaluation is
not modelled. -/
theorem soc_full_step_armijo_conjunct
    {φ : E → ℝ} {φ' : E → E →L[ℝ] ℝ} {φ'' : E → E →L[ℝ] E →L[ℝ] ℝ}
    {H : E →L[ℝ] E →L[ℝ] ℝ} {S : Set E} {x p s : E} {L : ℝ}
    (hS : Convex ℝ S)
    (harc : ∀ t ∈ Set.Icc (0 : ℝ) 1, arcPath x p ((2 : ℝ) • s) t ∈ S)
    (hφ : ∀ y ∈ S, HasFDerivAt φ (φ' y) y)
    (hφ' : ∀ y ∈ S, HasFDerivAt φ' (φ'' y) y)
    (hL : 0 ≤ L)
    (hlip : ∀ y ∈ S, ‖φ'' y - φ'' x‖ ≤ L * ‖y - x‖)
    (hgap : 1 / 2 * (φ'' x p p - H p p) + φ' x s
        + arcRemainderCoeff ‖φ'' x‖ L ‖p‖ ‖(2 : ℝ) • s‖ 1
        ≤ (1 - sigmaArmijo) * modelDecrease (φ' x) H p) :
    sigmaArmijo * modelDecrease (φ' x) H p ≤ φ x - φ (x + (p + s)) := by
  have hR := (arc_expansion_of_lipschitz_hessian hS one_pos harc hφ hφ' hL hlip).2 1
    ⟨zero_le_one, le_rfl⟩
  rw [one_pow, mul_one] at hR
  have hR' := (abs_le.mp hR).2
  rw [soc_armijo_identity φ φ' φ'' H x p s]
  linarith

end General

/-! ## (iv) Powell's classical Maratos problem

Chamberlain, Powell, Lemaréchal & Pedersen (1982), §3, Eqs. (3.1)–(3.4), with their parameter
equal to 2: `f = 2(x₁² + x₂² − 1) − x₁`, one equality `c = x₁² + x₂² − 1`, `B_k = I` (the
Lagrangian Hessian at `x* = (1, 0)`), iterate `(cos θ, sin θ)`. In hven's sign convention
(`∇f + λ∇c = 0`), `λ* = −3/2` and `∇²f + λ*∇²c = 4I − 3I = I`. Everything below is CLASS
RULE-LEVEL: the funnel conjuncts and the `soc.h:41-48` shift evaluated on the exact-arithmetic
SQP data of one iteration, not a shipped run.

NON-CLAIMS: the funnel ceiling `h_new ≤ width` at the corrected point (it reduces to
`width ≥ sin⁴θ/4`, `powell_soc_width_iff`, and is NOT proved), and the full funnel verdict
(ACCEPT) — neither is stated; there is no Lean transcription of `FunnelStrategy::judge` here. -/

/-- The Euclidean dot product on `ℝ × ℝ` (whose `Prod` norm is the sup norm). -/
def dot2 (u v : ℝ × ℝ) : ℝ := u.1 * v.1 + u.2 * v.2
/-- Objective `f = 2(x₁² + x₂² − 1) − x₁`. -/
noncomputable def powellF (y : ℝ × ℝ) : ℝ := 2 * (y.1 ^ 2 + y.2 ^ 2 - 1) - y.1
/-- Constraint `c = x₁² + x₂² − 1` (one equality row; `h = |c|`). -/
noncomputable def powellC (y : ℝ × ℝ) : ℝ := y.1 ^ 2 + y.2 ^ 2 - 1
/-- `∇f` (checked by `powell_grad_spec`). -/
noncomputable def powellGradF (y : ℝ × ℝ) : ℝ × ℝ := (4 * y.1 - 1, 4 * y.2)
/-- `∇c`, the Jacobian row `Je` (checked by `powell_grad_spec`). -/
noncomputable def powellGradC (y : ℝ × ℝ) : ℝ × ℝ := (2 * y.1, 2 * y.2)
/-- The iterate on the circle. -/
noncomputable def powellX (θ : ℝ) : ℝ × ℝ := (Real.cos θ, Real.sin θ)
/-- The QP step `p` at `H = I` (`powell_qp_step`). -/
noncomputable def powellP (θ : ℝ) : ℝ × ℝ := (Real.sin θ ^ 2, -(Real.sin θ * Real.cos θ))
/-- The SOC correction `s = d_soc − p = −(sin²θ/2)·x` (`powell_soc_qp_step`). -/
noncomputable def powellS (θ : ℝ) : ℝ × ℝ :=
  (-(Real.sin θ ^ 2 / 2 * Real.cos θ), -(Real.sin θ ^ 2 / 2 * Real.sin θ))
/-- The QP objective at `H = I`: `g·d + ½·d·d`. -/
noncomputable def powellQpObj (θ : ℝ) (d : ℝ × ℝ) : ℝ :=
  dot2 (powellGradF (powellX θ)) d + 1 / 2 * dot2 d d
/-- The model decrease `Δ = −(g·p + ½·p·p)` (`sqp_solver.cpp:1217-1225` at `H = I`). -/
noncomputable def powellDelta (θ : ℝ) : ℝ := -powellQpObj θ (powellP θ)
/-- The shifted rhs of `soc.h:41-48` for the equality row:
`be_soc = −c(x) − (c(x+p) − c(x) − Je·p)`. -/
noncomputable def powellBeSoc (θ : ℝ) : ℝ :=
  -powellC (powellX θ)
    - (powellC (powellX θ + powellP θ) - powellC (powellX θ)
        - dot2 (powellGradC (powellX θ)) (powellP θ))

/-- A quadratic's derivative at `0`. -/
theorem hasDerivAt_quad_zero (A B C : ℝ) :
    HasDerivAt (fun t : ℝ => A + B * t + C * t ^ 2) B 0 := by
  have h := (((hasDerivAt_id (0 : ℝ)).const_mul B).add
    ((hasDerivAt_pow 2 (0 : ℝ)).const_mul C)).const_add A
  convert h using 1
  · funext t; simp only [id, Pi.add_apply]; ring
  · simp

/-- **(iv-0)** The QP data are the derivatives (directional form): `∇f`, `∇c` as defined. CLASS:
RULE-LEVEL.
IDEALIZATIONS (named; RULE-LEVEL class): `H = I` (the multiplier estimate equals
`λ* = −3/2`); exact QP solves; trust region inactive; `obj_scale = 1`, no solve scaling;
`second_order_correction` on (the default, `sqp_options.h:132`) and elastic not applied (the
SOC trigger, `sqp_solver.cpp:11529-11530`); no equality-basis reduction, so the NON-reduced
`build_soc_subproblem` branch is the one taken (`sqp_solver.cpp:11540-11544`); not full-step
mode; the iterate exactly on the circle (`h_old = 0`); exact arithmetic (no floating-point
evaluation of `f`, `c` or `pred_df`). -/
theorem powell_grad_spec (y v : ℝ × ℝ) :
    HasDerivAt (fun t : ℝ => powellF (y + t • v)) (dot2 (powellGradF y) v) 0 ∧
      HasDerivAt (fun t : ℝ => powellC (y + t • v)) (dot2 (powellGradC y) v) 0 := by
  constructor
  · have hf : (fun t : ℝ => powellF (y + t • v))
        = fun t => powellF y + dot2 (powellGradF y) v * t + 2 * (v.1 ^ 2 + v.2 ^ 2) * t ^ 2 := by
      funext t
      simp only [powellF, powellGradF, dot2, Prod.fst_add, Prod.snd_add, Prod.smul_fst,
        Prod.smul_snd, smul_eq_mul]
      ring
    rw [hf]; exact hasDerivAt_quad_zero _ _ _
  · have hf : (fun t : ℝ => powellC (y + t • v))
        = fun t => powellC y + dot2 (powellGradC y) v * t + (v.1 ^ 2 + v.2 ^ 2) * t ^ 2 := by
      funext t
      simp only [powellC, powellGradC, dot2, Prod.fst_add, Prod.snd_add, Prod.smul_fst,
        Prod.smul_snd, smul_eq_mul]
      ring
    rw [hf]; exact hasDerivAt_quad_zero _ _ _

/-- **(iv-0′)** `H = I` is the Lagrangian Hessian at the solution: `x* = (1,0)` is stationary
with `λ* = −3/2`, and `∇²f + λ*∇²c = 4I − 3I = I`. CLASS: RULE-LEVEL.
IDEALIZATIONS (named; RULE-LEVEL class): `H = I` (the multiplier estimate equals
`λ* = −3/2`); exact QP solves; trust region inactive; `obj_scale = 1`, no solve scaling;
`second_order_correction` on (the default, `sqp_options.h:132`) and elastic not applied (the
SOC trigger, `sqp_solver.cpp:11529-11530`); no equality-basis reduction, so the NON-reduced
`build_soc_subproblem` branch is the one taken (`sqp_solver.cpp:11540-11544`); not full-step
mode; the iterate exactly on the circle (`h_old = 0`); exact arithmetic (no floating-point
evaluation of `f`, `c` or `pred_df`). -/
theorem powell_lagrangian_hessian :
    powellGradF (1, 0) + (-(3 : ℝ) / 2) • powellGradC (1, 0) = 0
      ∧ (4 : ℝ) + (-(3 : ℝ) / 2) * 2 = 1 := by
  refine ⟨?_, by norm_num⟩
  ext <;> norm_num [powellGradF, powellGradC]

/-! ### Closed forms (all use only `sin²θ + cos²θ = 1`) -/

/-- `c(x) = 0`: the iterate is feasible. -/
theorem powellC_X (θ : ℝ) : powellC (powellX θ) = 0 := by
  simp only [powellC, powellX]
  linear_combination Real.cos_sq_add_sin_sq θ

/-- `c(x+p) = sin²θ`. -/
theorem powellC_XP (θ : ℝ) : powellC (powellX θ + powellP θ) = Real.sin θ ^ 2 := by
  simp only [powellC, powellX, powellP, Prod.fst_add, Prod.snd_add]
  linear_combination (1 + Real.sin θ ^ 2) * Real.sin_sq_add_cos_sq θ

/-- `f(x) = −cos θ`. -/
theorem powellF_X (θ : ℝ) : powellF (powellX θ) = -Real.cos θ := by
  simp only [powellF, powellX]
  linear_combination 2 * Real.sin_sq_add_cos_sq θ

/-- `f(x+p) = sin²θ − cos θ`. -/
theorem powellF_XP (θ : ℝ) :
    powellF (powellX θ + powellP θ) = Real.sin θ ^ 2 - Real.cos θ := by
  simp only [powellF, powellX, powellP, Prod.fst_add, Prod.snd_add]
  linear_combination 2 * (1 + Real.sin θ ^ 2) * Real.sin_sq_add_cos_sq θ

/-- `Δ = sin²θ/2`. -/
theorem powellDelta_eq (θ : ℝ) : powellDelta θ = Real.sin θ ^ 2 / 2 := by
  simp only [powellDelta, powellQpObj, powellGradF, powellX, powellP, dot2]
  linear_combination (-(Real.sin θ ^ 2) / 2) * Real.sin_sq_add_cos_sq θ

/-- `c(x+p+s) = sin⁴θ/4`. -/
theorem powellC_XPS (θ : ℝ) :
    powellC (powellX θ + (powellP θ + powellS θ)) = Real.sin θ ^ 4 / 4 := by
  simp only [powellC, powellX, powellP, powellS, Prod.fst_add, Prod.snd_add]
  linear_combination (1 + Real.sin θ ^ 4 / 4) * Real.sin_sq_add_cos_sq θ

/-- `f(x) − f(x+p+s) = sin²θ·(1 − cos θ + cos²θ)/2`. -/
theorem powellF_drop_XPS (θ : ℝ) :
    powellF (powellX θ) - powellF (powellX θ + (powellP θ + powellS θ))
      = Real.sin θ ^ 2 * (1 - Real.cos θ + Real.cos θ ^ 2) / 2 := by
  simp only [powellF, powellX, powellP, powellS, Prod.fst_add, Prod.snd_add]
  linear_combination (-(Real.sin θ ^ 2) / 2 * (Real.sin θ ^ 2 + 1)) * Real.sin_sq_add_cos_sq θ

/-- **(iv-1)** `p` is the QP minimizer on `Je·d = −c(x)` (the unshifted QP; `be = −ce`,
`sqp_solver.cpp:1195`). CLASS: RULE-LEVEL.
IDEALIZATIONS (named; RULE-LEVEL class): `H = I` (the multiplier estimate equals
`λ* = −3/2`); exact QP solves; trust region inactive; `obj_scale = 1`, no solve scaling;
`second_order_correction` on (the default, `sqp_options.h:132`) and elastic not applied (the
SOC trigger, `sqp_solver.cpp:11529-11530`); no equality-basis reduction, so the NON-reduced
`build_soc_subproblem` branch is the one taken (`sqp_solver.cpp:11540-11544`); not full-step
mode; the iterate exactly on the circle (`h_old = 0`); exact arithmetic (no floating-point
evaluation of `f`, `c` or `pred_df`). -/
theorem powell_qp_step (θ : ℝ) :
    dot2 (powellGradC (powellX θ)) (powellP θ) = -powellC (powellX θ)
      ∧ ∀ d : ℝ × ℝ, dot2 (powellGradC (powellX θ)) d = -powellC (powellX θ) →
          powellQpObj θ (powellP θ) ≤ powellQpObj θ d := by
  constructor
  · simp only [dot2, powellGradC, powellC, powellX, powellP]
    linear_combination Real.sin_sq_add_cos_sq θ
  · intro d hd
    simp only [dot2, powellGradC, powellC, powellX] at hd
    have key : powellQpObj θ d - powellQpObj θ (powellP θ)
        = 1 / 2 * ((d.1 - Real.sin θ ^ 2) ^ 2 + (d.2 + Real.sin θ * Real.cos θ) ^ 2) := by
      simp only [powellQpObj, powellGradF, powellX, powellP, dot2]
      linear_combination ((4 - Real.cos θ) / 2) * hd
        + (d.1 - Real.sin θ ^ 2 - (4 - Real.cos θ) / 2) * Real.sin_sq_add_cos_sq θ
    nlinarith [sq_nonneg (d.1 - Real.sin θ ^ 2), sq_nonneg (d.2 + Real.sin θ * Real.cos θ)]

/-- **(iv-2)** `p + s` is the QP minimizer on the SHIFTED row `Je·d = be_soc` (`soc.h:41-48`;
H, g, Je unchanged). CLASS: RULE-LEVEL.
IDEALIZATIONS (named; RULE-LEVEL class): `H = I` (the multiplier estimate equals
`λ* = −3/2`); exact QP solves; trust region inactive; `obj_scale = 1`, no solve scaling;
`second_order_correction` on (the default, `sqp_options.h:132`) and elastic not applied (the
SOC trigger, `sqp_solver.cpp:11529-11530`); no equality-basis reduction, so the NON-reduced
`build_soc_subproblem` branch is the one taken (`sqp_solver.cpp:11540-11544`); not full-step
mode; the iterate exactly on the circle (`h_old = 0`); exact arithmetic (no floating-point
evaluation of `f`, `c` or `pred_df`). -/
theorem powell_soc_qp_step (θ : ℝ) :
    dot2 (powellGradC (powellX θ)) (powellP θ + powellS θ) = powellBeSoc θ
      ∧ ∀ d : ℝ × ℝ, dot2 (powellGradC (powellX θ)) d = powellBeSoc θ →
          powellQpObj θ (powellP θ + powellS θ) ≤ powellQpObj θ d := by
  constructor
  · simp only [dot2, powellGradC, powellBeSoc, powellC, powellX, powellP, powellS,
      Prod.fst_add, Prod.snd_add]
    linear_combination Real.sin_sq_add_cos_sq θ
  · intro d hd
    simp only [dot2, powellGradC, powellBeSoc, powellC, powellX, powellP,
      Prod.fst_add, Prod.snd_add] at hd
    have key : powellQpObj θ d - powellQpObj θ (powellP θ + powellS θ)
        = 1 / 2 * ((d.1 - (powellP θ + powellS θ).1) ^ 2
            + (d.2 - (powellP θ + powellS θ).2) ^ 2) := by
      simp only [powellQpObj, powellGradF, powellX, powellP, powellS, dot2,
        Prod.fst_add, Prod.snd_add]
      linear_combination ((4 - Real.cos θ - Real.sin θ ^ 2 / 2) / 2) * hd
        + (d.1 - Real.sin θ ^ 2 + Real.sin θ ^ 2 / 2 * Real.cos θ
            - (4 - Real.cos θ - Real.sin θ ^ 2 / 2) / 2) * Real.sin_sq_add_cos_sq θ
    nlinarith [sq_nonneg (d.1 - (powellP θ + powellS θ).1),
      sq_nonneg (d.2 - (powellP θ + powellS θ).2)]

/-- **(iv-3) The full step fails**, for every `θ` with `sin θ ≠ 0`: the iterate is feasible,
`Δ > 0 = δ·h_old²` (so the switching test `funnel.cpp:86` selects the f-type branch), the step
RAISES `h` (the SOC trigger `h_new > h_old`, `sqp_solver.cpp:11529-11530`), and the Armijo
conjunct FAILS (`funnel.cpp:90`) — whatever the width. CLASS: RULE-LEVEL.
IDEALIZATIONS (named; RULE-LEVEL class): `H = I` (the multiplier estimate equals
`λ* = −3/2`); exact QP solves; trust region inactive; `obj_scale = 1`, no solve scaling;
`second_order_correction` on (the default, `sqp_options.h:132`) and elastic not applied (the
SOC trigger, `sqp_solver.cpp:11529-11530`); no equality-basis reduction, so the NON-reduced
`build_soc_subproblem` branch is the one taken (`sqp_solver.cpp:11540-11544`); not full-step
mode; the iterate exactly on the circle (`h_old = 0`); exact arithmetic (no floating-point
evaluation of `f`, `c` or `pred_df`). -/
theorem powell_full_step_fails {θ : ℝ} (hθ : Real.sin θ ≠ 0) :
    powellC (powellX θ) = 0
      ∧ 0 < powellDelta θ
      ∧ |powellC (powellX θ)| < |powellC (powellX θ + powellP θ)|
      ∧ powellF (powellX θ) - powellF (powellX θ + powellP θ)
          < sigmaArmijo * powellDelta θ := by
  have hs : 0 < Real.sin θ ^ 2 := by positivity
  rw [powellDelta_eq, powellC_X, powellC_XP, powellF_X, powellF_XP]
  refine ⟨rfl, by positivity, ?_, ?_⟩
  · rw [abs_zero, abs_of_pos hs]; exact hs
  · norm_num [sigmaArmijo]; nlinarith

/-- **(iv-4) The corrected point passes the Armijo conjunct**, for every `θ` with `sin θ ≠ 0`,
with the closed forms of the decrease and of `h(x_soc)`. NON-CLAIM: the ceiling conjunct
(`width ≥ sin⁴θ/4`, `powell_soc_width_iff`) and the funnel verdict are not stated. CLASS:
RULE-LEVEL.
IDEALIZATIONS (named; RULE-LEVEL class): `H = I` (the multiplier estimate equals
`λ* = −3/2`); exact QP solves; trust region inactive; `obj_scale = 1`, no solve scaling;
`second_order_correction` on (the default, `sqp_options.h:132`) and elastic not applied (the
SOC trigger, `sqp_solver.cpp:11529-11530`); no equality-basis reduction, so the NON-reduced
`build_soc_subproblem` branch is the one taken (`sqp_solver.cpp:11540-11544`); not full-step
mode; the iterate exactly on the circle (`h_old = 0`); exact arithmetic (no floating-point
evaluation of `f`, `c` or `pred_df`). -/
theorem powell_soc_passes {θ : ℝ} (hθ : Real.sin θ ≠ 0) :
    sigmaArmijo * powellDelta θ
        ≤ powellF (powellX θ) - powellF (powellX θ + (powellP θ + powellS θ))
      ∧ powellF (powellX θ) - powellF (powellX θ + (powellP θ + powellS θ))
          = Real.sin θ ^ 2 * (1 - Real.cos θ + Real.cos θ ^ 2) / 2
      ∧ |powellC (powellX θ + (powellP θ + powellS θ))| = Real.sin θ ^ 4 / 4 := by
  refine ⟨?_, powellF_drop_XPS θ, by rw [powellC_XPS, abs_of_nonneg (by positivity)]⟩
  rw [powellF_drop_XPS, powellDelta_eq]
  have hs : 0 ≤ Real.sin θ ^ 2 := sq_nonneg _
  have hq : (1 : ℝ) / 2 ≤ 1 - Real.cos θ + Real.cos θ ^ 2 := by
    nlinarith [sq_nonneg (Real.cos θ - 1 / 2)]
  norm_num [sigmaArmijo]
  nlinarith

/-- At Powell's corrected point the funnel ceiling `h_new ≤ τ` (Eq. (8), `funnel.cpp:63`)
reduces to `τ ≥ sin⁴θ/4` — stated as a reduction only; the width is not modelled. CLASS:
RULE-LEVEL.
IDEALIZATIONS (named; RULE-LEVEL class): `H = I` (the multiplier estimate equals
`λ* = −3/2`); exact QP solves; trust region inactive; `obj_scale = 1`, no solve scaling;
`second_order_correction` on (the default, `sqp_options.h:132`) and elastic not applied (the
SOC trigger, `sqp_solver.cpp:11529-11530`); no equality-basis reduction, so the NON-reduced
`build_soc_subproblem` branch is the one taken (`sqp_solver.cpp:11540-11544`); not full-step
mode; the iterate exactly on the circle (`h_old = 0`); exact arithmetic (no floating-point
evaluation of `f`, `c` or `pred_df`). -/
theorem powell_soc_width_iff (θ τ : ℝ) :
    |powellC (powellX θ + (powellP θ + powellS θ))| ≤ τ ↔ Real.sin θ ^ 4 / 4 ≤ τ := by
  rw [powellC_XPS, abs_of_nonneg (by positivity)]

/-! ### The H-SOCGAP consistency instance (PROCESS rule 5)

`soc_full_step_armijo_conjunct` instantiated at Powell's data with `S = univ`, `L = 0`
(`φ''` constant), `φ'' = 4·⟨·,·⟩`, `H = ⟨·,·⟩`. Regimes NOT exercised: a non-constant Hessian
(`L > 0`), a model Hessian other than the exact Lagrangian Hessian at `x*`, inequality rows,
and `|sin θ| > 1/50`. The `|sin θ| ≤ 1/50` restriction is an artifact of the loose remainder
bound `B(1)` (the sup norm of `ℝ × ℝ`, two mean-value passes, the triangle inequality), not of
the problem: with the exact remainder the gap condition holds at every `θ` tested, and
`powell_soc_passes` gives the Armijo conjunct for ALL `θ` with `sin θ ≠ 0`. -/

/-- `∇f(y)` as a continuous linear functional. -/
noncomputable def powellGradCLM (y : ℝ × ℝ) : (ℝ × ℝ) →L[ℝ] ℝ :=
  (4 * y.1 - 1) • ContinuousLinearMap.fst ℝ ℝ ℝ + (4 * y.2) • ContinuousLinearMap.snd ℝ ℝ ℝ

/-- `k·⟨·,·⟩` as a continuous bilinear form. -/
noncomputable def dotCLM (k : ℝ) : (ℝ × ℝ) →L[ℝ] (ℝ × ℝ) →L[ℝ] ℝ :=
  (ContinuousLinearMap.fst ℝ ℝ ℝ).smulRight (k • ContinuousLinearMap.fst ℝ ℝ ℝ)
    + (ContinuousLinearMap.snd ℝ ℝ ℝ).smulRight (k • ContinuousLinearMap.snd ℝ ℝ ℝ)

/-- Evaluation of `powellGradCLM`. -/
@[simp] theorem powellGradCLM_apply (y v : ℝ × ℝ) :
    powellGradCLM y v = dot2 (powellGradF y) v := by
  simp [powellGradCLM, powellGradF, dot2]

/-- Evaluation of `dotCLM`. -/
@[simp] theorem dotCLM_apply (k : ℝ) (u v : ℝ × ℝ) : dotCLM k u v = k * dot2 u v := by
  simp [dotCLM, dot2]; ring

/-- H-C2 for `f`, first derivative. -/
theorem powellF_hasFDerivAt (y : ℝ × ℝ) : HasFDerivAt powellF (powellGradCLM y) y := by
  have hf : HasFDerivAt (Prod.fst : ℝ × ℝ → ℝ) (ContinuousLinearMap.fst ℝ ℝ ℝ) y :=
    hasFDerivAt_fst
  have hs : HasFDerivAt (Prod.snd : ℝ × ℝ → ℝ) (ContinuousLinearMap.snd ℝ ℝ ℝ) y :=
    hasFDerivAt_snd
  have h := ((((hf.mul hf).add (hs.mul hs)).sub_const 1).const_mul 2).sub hf
  convert h using 1
  · funext z; simp only [powellF, Pi.sub_apply, Pi.add_apply, Pi.mul_apply]; ring
  · ext <;> simp [powellGradCLM] <;> ring

/-- H-C2 for `f`, second derivative (constant `4·⟨·,·⟩`). -/
theorem powellGradCLM_hasFDerivAt (y : ℝ × ℝ) :
    HasFDerivAt powellGradCLM (dotCLM 4) y := by
  have hf : powellGradCLM = fun z => (-1 : ℝ) • ContinuousLinearMap.fst ℝ ℝ ℝ + dotCLM 4 z := by
    funext z
    ext <;> simp [dot2, powellGradF]
    ring
  rw [hf]
  exact (dotCLM 4).hasFDerivAt.const_add _

/-- `‖4·⟨·,·⟩‖ ≤ 8` in the sup norm of `ℝ × ℝ`. -/
theorem norm_dotCLM_le : ‖dotCLM 4‖ ≤ 8 := by
  refine ContinuousLinearMap.opNorm_le_bound _ (by norm_num) fun u => ?_
  refine ContinuousLinearMap.opNorm_le_bound _ (by positivity) fun v => ?_
  rw [dotCLM_apply, Real.norm_eq_abs, dot2]
  have h1 : |u.1| ≤ ‖u‖ := norm_fst_le u
  have h2 : |u.2| ≤ ‖u‖ := norm_snd_le u
  have h3 : |v.1| ≤ ‖v‖ := norm_fst_le v
  have h4 : |v.2| ≤ ‖v‖ := norm_snd_le v
  rw [abs_mul, abs_of_pos (by norm_num : (0 : ℝ) < 4)]
  have k := abs_add_le (u.1 * v.1) (u.2 * v.2)
  rw [abs_mul, abs_mul] at k
  have k1 : |u.1| * |v.1| ≤ ‖u‖ * ‖v‖ := mul_le_mul h1 h3 (abs_nonneg _) (norm_nonneg _)
  have k2 : |u.2| * |v.2| ≤ ‖u‖ * ‖v‖ := mul_le_mul h2 h4 (abs_nonneg _) (norm_nonneg _)
  linarith

/-- `‖p‖ ≤ |sin θ|`. -/
theorem norm_powellP_le (θ : ℝ) : ‖powellP θ‖ ≤ |Real.sin θ| := by
  rw [Prod.norm_def, powellP, Real.norm_eq_abs, Real.norm_eq_abs]
  have hs1 : |Real.sin θ| ≤ 1 := Real.abs_sin_le_one θ
  have hc1 : |Real.cos θ| ≤ 1 := Real.abs_cos_le_one θ
  refine max_le ?_ ?_
  · rw [abs_pow, pow_two]
    exact mul_le_of_le_one_right (abs_nonneg _) hs1
  · rw [abs_neg, abs_mul]
    exact mul_le_of_le_one_right (abs_nonneg _) hc1

/-- `‖2s‖ ≤ sin²θ`. -/
theorem norm_two_smul_powellS_le (θ : ℝ) : ‖(2 : ℝ) • powellS θ‖ ≤ Real.sin θ ^ 2 := by
  rw [Prod.norm_def, powellS, Prod.smul_mk, Real.norm_eq_abs, Real.norm_eq_abs, smul_eq_mul,
    smul_eq_mul]
  have hs1 : |Real.sin θ| ≤ 1 := Real.abs_sin_le_one θ
  have hc1 : |Real.cos θ| ≤ 1 := Real.abs_cos_le_one θ
  have hs2 : 0 ≤ Real.sin θ ^ 2 := sq_nonneg _
  refine max_le ?_ ?_
  · have e : 2 * -(Real.sin θ ^ 2 / 2 * Real.cos θ) = -(Real.sin θ ^ 2 * Real.cos θ) := by ring
    rw [e, abs_neg, abs_mul, abs_of_nonneg hs2]
    exact mul_le_of_le_one_right hs2 hc1
  · have e : 2 * -(Real.sin θ ^ 2 / 2 * Real.sin θ) = -(Real.sin θ ^ 2 * Real.sin θ) := by ring
    rw [e, abs_neg, abs_mul, abs_of_nonneg hs2]
    exact mul_le_of_le_one_right hs2 hs1

/-- The code's `Δ` at Powell's data is `powellDelta`. -/
theorem powell_modelDecrease_eq (θ : ℝ) :
    modelDecrease (powellGradCLM (powellX θ)) (dotCLM 1) (powellP θ) = powellDelta θ := by
  simp [modelDecrease, powellDelta, powellQpObj]

/-- **H-SOCGAP holds at Powell's data** for `|sin θ| ≤ 1/50` — the consistency model for (ii):
the hypothesis is satisfiable by the shipped SOC shift's output under the named idealizations,
not a restated inequality. The `|sin θ| ≤ 1/50` restriction is an artifact of the loose
remainder bound `B(1)` (the sup norm of `ℝ × ℝ`, two mean-value passes, the triangle
inequality), not of the problem: with the exact remainder the gap condition holds at every `θ`
tested, and `powell_soc_passes` gives the Armijo conjunct for ALL `θ` with `sin θ ≠ 0`.
CLASS: RULE-LEVEL.
IDEALIZATIONS (named; RULE-LEVEL class): `H = I` (the multiplier estimate equals
`λ* = −3/2`); exact QP solves; trust region inactive; `obj_scale = 1`, no solve scaling;
`second_order_correction` on (the default, `sqp_options.h:132`) and elastic not applied (the
SOC trigger, `sqp_solver.cpp:11529-11530`); no equality-basis reduction, so the NON-reduced
`build_soc_subproblem` branch is the one taken (`sqp_solver.cpp:11540-11544`); not full-step
mode; the iterate exactly on the circle (`h_old = 0`); exact arithmetic (no floating-point
evaluation of `f`, `c` or `pred_df`). -/
theorem powell_socgap {θ : ℝ} (hθ : |Real.sin θ| ≤ 1 / 50) :
    1 / 2 * (dotCLM 4 (powellP θ) (powellP θ) - dotCLM 1 (powellP θ) (powellP θ))
        + powellGradCLM (powellX θ) (powellS θ)
        + arcRemainderCoeff ‖dotCLM 4‖ 0 ‖powellP θ‖ ‖(2 : ℝ) • powellS θ‖ 1
      ≤ (1 - sigmaArmijo)
          * modelDecrease (powellGradCLM (powellX θ)) (dotCLM 1) (powellP θ) := by
  rw [powell_modelDecrease_eq, powellDelta_eq]
  have hB : arcRemainderCoeff ‖dotCLM 4‖ 0 ‖powellP θ‖ ‖(2 : ℝ) • powellS θ‖ 1
      ≤ arcRemainderCoeff 8 0 |Real.sin θ| (Real.sin θ ^ 2) 1 := by
    unfold arcRemainderCoeff
    simp only [zero_mul, zero_add, add_zero, one_pow, one_mul, mul_one]
    have := norm_dotCLM_le
    have := norm_powellP_le θ
    have := norm_two_smul_powellS_le θ
    gcongr
  have hpp : dotCLM 4 (powellP θ) (powellP θ) - dotCLM 1 (powellP θ) (powellP θ)
      = 3 * Real.sin θ ^ 2 := by
    simp only [dotCLM_apply, dot2, powellP]
    linear_combination (3 * Real.sin θ ^ 2) * Real.sin_sq_add_cos_sq θ
  have hgs : powellGradCLM (powellX θ) (powellS θ)
      = -(Real.sin θ ^ 2 / 2) * (4 - Real.cos θ) := by
    simp only [powellGradCLM_apply, dot2, powellGradF, powellX, powellS]
    linear_combination (-(Real.sin θ ^ 2) / 2 * 4) * Real.sin_sq_add_cos_sq θ
  rw [hpp, hgs]
  have hB' : arcRemainderCoeff 8 0 |Real.sin θ| (Real.sin θ ^ 2) 1
      = 8 * (3 * |Real.sin θ| * Real.sin θ ^ 2 + 3 / 2 * (Real.sin θ ^ 2) ^ 2) := by
    unfold arcRemainderCoeff; ring
  rw [hB'] at hB
  have hc : Real.cos θ ≤ 1 := Real.cos_le_one θ
  have ha : 0 ≤ |Real.sin θ| := abs_nonneg _
  have hsq : Real.sin θ ^ 2 = |Real.sin θ| ^ 2 := (sq_abs _).symm
  rw [hsq] at hB ⊢
  norm_num [sigmaArmijo]
  nlinarith [mul_nonneg (sq_nonneg |Real.sin θ|) (sub_nonneg.mpr hc),
    mul_le_mul_of_nonneg_left hθ (pow_nonneg ha 2),
    mul_le_mul_of_nonneg_left hθ (pow_nonneg ha 3), pow_nonneg ha 3, pow_nonneg ha 4]

/-- The Armijo conjunct at Powell's data, OBTAINED THROUGH `soc_full_step_armijo_conjunct`
(not by direct computation, cf. `powell_soc_passes`). CLASS: RULE-LEVEL.
IDEALIZATIONS (named; RULE-LEVEL class): `H = I` (the multiplier estimate equals
`λ* = −3/2`); exact QP solves; trust region inactive; `obj_scale = 1`, no solve scaling;
`second_order_correction` on (the default, `sqp_options.h:132`) and elastic not applied (the
SOC trigger, `sqp_solver.cpp:11529-11530`); no equality-basis reduction, so the NON-reduced
`build_soc_subproblem` branch is the one taken (`sqp_solver.cpp:11540-11544`); not full-step
mode; the iterate exactly on the circle (`h_old = 0`); exact arithmetic (no floating-point
evaluation of `f`, `c` or `pred_df`). -/
theorem powell_soc_armijo_via_conjunct {θ : ℝ} (hθ : |Real.sin θ| ≤ 1 / 50) :
    sigmaArmijo * powellDelta θ
      ≤ powellF (powellX θ) - powellF (powellX θ + (powellP θ + powellS θ)) := by
  have h := soc_full_step_armijo_conjunct (S := Set.univ) (L := 0) (φ := powellF)
    (φ' := powellGradCLM) (φ'' := fun _ => dotCLM 4) (H := dotCLM 1)
    (x := powellX θ) (p := powellP θ) (s := powellS θ) convex_univ
    (fun _ _ => Set.mem_univ _) (fun y _ => powellF_hasFDerivAt y)
    (fun y _ => powellGradCLM_hasFDerivAt y) le_rfl (fun y _ => by
      rw [zero_mul]; exact ContinuousLinearMap.opNorm_le_bound _ le_rfl fun u => by simp)
    (powell_socgap hθ)
  rwa [powell_modelDecrease_eq] at h

end Nonsmooth
end GlobalizationProofs
