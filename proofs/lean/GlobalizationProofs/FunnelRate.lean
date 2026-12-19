import GlobalizationProofs.Funnel

/-!
# G1: width-update lemmas — the contraction rate, the restoration re-base, and its repairs

Pointwise facts about one width update. Sources: KLV24 (Kiessling, Leyffer & Vanaret,
arXiv:2409.09208v1) (12), (13), (14), Theorem 1 case 1, Algorithm 2's restoration exit; Gould &
Toint, "Nonlinear programming without a penalty function or a filter", Math. Program. 122 (2010)
(cited **GT10**; the RAL-TR-2007-016 report), Algorithm 2.1 and (2.41); Fletcher & Leyffer,
"Nonlinear programming without a penalty function", Math. Program. 91 (2002) (cited **FL02**),
§3.4 and Algorithm 2. The hven statements they settle are the IPM audit's C.10 / C.11 and the SQP
audit's Appendix B F1 / F2 (`docs/notes/2026-12-design-departures-{ipm,sqp}.md`, branch
`mac/design-departures-audit` @ def47e84a). No hven constant appears in a published-method lemma.
-/

namespace GlobalizationProofs

namespace FunnelParams

variable (P : FunnelParams)

/-- The contraction factor of KLV24 Theorem 1, case 1: `ρ = 1 − (1−β)(1−κ)` (printed θ there). -/
def ρ : ℝ := 1 - (1 - P.β) * (1 - P.κ)

theorem ρ_lt_one : P.ρ < 1 := by
  unfold ρ; nlinarith [mul_pos (sub_pos.mpr P.hβ1) (sub_pos.mpr P.hκ1)]

theorem ρ_pos : 0 < P.ρ := by
  unfold ρ; nlinarith [P.hβ0, P.hβ1, P.hκ0, P.hκ1, mul_pos P.hβ0 (sub_pos.mpr P.hκ1)]

theorem β_le_ρ : P.β ≤ P.ρ := by
  unfold ρ; nlinarith [mul_pos (sub_pos.mpr P.hβ1) P.hκ0]

/-- **C.10a (KLV24 Theorem 1 case 1, the published update (13)).** On an accepted h-type step
(`h(x̂) ≤ βτ`, (12)), `τ⁺ = (1−κ)h(x̂) + κτ ≤ ρτ`. No hypothesis on the current point: it holds
even when `x_k` lies outside the funnel. -/
theorem klv_contract (τ : ℝ) (cur t : Meas) (hp : t.θ ≤ P.β * τ) :
    P.klvUpdate τ cur t ≤ P.ρ * τ := by
  unfold klvUpdate ρ
  nlinarith [mul_le_mul_of_nonneg_left hp (le_of_lt (sub_pos.mpr P.hκ1))]

/-- **C.10b (the max-form update (14) = GT10 (2.41) with `κ_tx1 = β`, hven IPM's "standard").**
On an accepted h-type step, `τ⁺ ≤ ρτ` PROVIDED the current point is inside the funnel,
`h_k ≤ τ`. Necessity of that proviso: `max_contract_needs_membership` (static) and
`Example.F2_width_grows` (run-reached). -/
theorem max_contract (τ : ℝ) (cur t : Meas) (hc : cur.θ ≤ τ) (hp : t.θ ≤ P.β * τ) :
    P.maxUpdate τ cur t ≤ P.ρ * τ := by
  have hτ : 0 ≤ τ := le_trans cur.θ_nonneg hc
  have hβρ : P.β * τ ≤ P.ρ * τ := mul_le_mul_of_nonneg_right P.β_le_ρ hτ
  unfold maxUpdate
  split_ifs
  · refine max_le hβρ ?_
    unfold ρ
    nlinarith [mul_le_mul_of_nonneg_left hc (le_of_lt P.hκ0),
      mul_le_mul_of_nonneg_left hp (le_of_lt (sub_pos.mpr P.hκ1))]
  · exact hβρ

/-- **C.10c (static half).** Without membership of the current point the max form can WIDEN the
funnel on an accepted h-type step: `τ = 1`, `h(x̂) = 0`, `h_k = 2/κ` give `τ⁺ = 2`. -/
theorem max_contract_needs_membership :
    ∃ (τ : ℝ) (cur t : Meas), t.θ ≤ P.β * τ ∧ τ < cur.θ ∧ τ < P.maxUpdate τ cur t := by
  have hκ := P.hκ0
  refine ⟨1, ⟨2 / P.κ, 0, by positivity⟩, ⟨0, 0, le_rfl⟩, ?_, ?_, ?_⟩
  · show (0 : ℝ) ≤ P.β * 1; linarith [P.hβ0]
  · show (1 : ℝ) < 2 / P.κ; rw [lt_div_iff₀ hκ]; linarith [P.hκ1]
  · unfold maxUpdate
    simp only [show (0 : ℝ) ≤ 2 / P.κ by positivity, ↓reduceIte]
    refine lt_max_of_lt_right ?_
    show (1 : ℝ) < P.κ * (2 / P.κ) + (1 - P.κ) * 0
    rw [mul_div_cancel₀ _ (ne_of_gt hκ)]; norm_num

/-- GT10 (2.41) in its own constants: `θ^max⁺ = max{κ_tx1 θ^max, θ(x⁺) + κ_tx2 (θ(x) − θ(x⁺))}`
on an accepted c-iteration (no `θ(x⁺) ≤ θ(x)` branch: GT10's c-iteration ratio test (2.39) makes
`θ` decrease). KLV24 (14) is the case `κ_tx1 = β`, `κ_tx2 = κ`. -/
def gtUpdate (κ1 κ2 τ : ℝ) (cur t : Meas) : ℝ := max (κ1 * τ) (t.θ + κ2 * (cur.θ - t.θ))

/-- GT10's own guarantee for (2.41): monotonicity, given `θ(x⁺) ≤ θ(x) ≤ θ^max` (the latter is
GT10's invariant (2.45)). No rate: GT10's c-iteration does not test `θ(x⁺)` against the width. -/
theorem gt_monotone {κ1 κ2 τ : ℝ} {cur t : Meas} (h1 : κ1 ≤ 1) (h2 : κ2 ≤ 1)
    (hdec : t.θ ≤ cur.θ) (hc : cur.θ ≤ τ) : gtUpdate κ1 κ2 τ cur t ≤ τ := by
  have hτ : 0 ≤ τ := le_trans cur.θ_nonneg hc
  unfold gtUpdate
  refine max_le (by nlinarith) ?_
  nlinarith [mul_le_mul_of_nonneg_right h2 (sub_nonneg.mpr hdec)]

/-- GT10 (2.41) under a KLV24-style h-type gate `θ(x⁺) ≤ βτ` and membership: contraction by
`max(κ_tx1, 1 − (1−β)(1−κ_tx2))`. -/
theorem gt_contract {κ1 κ2 τ : ℝ} {cur t : Meas} (h2 : κ2 ≤ 1) (h2' : 0 ≤ κ2)
    (hc : cur.θ ≤ τ) (hp : t.θ ≤ P.β * τ) :
    gtUpdate κ1 κ2 τ cur t ≤ max κ1 (1 - (1 - P.β) * (1 - κ2)) * τ := by
  have hτ : 0 ≤ τ := le_trans cur.θ_nonneg hc
  unfold gtUpdate
  refine max_le (mul_le_mul_of_nonneg_right (le_max_left _ _) hτ)
    (le_trans ?_ (mul_le_mul_of_nonneg_right (le_max_right _ _) hτ))
  nlinarith [mul_le_mul_of_nonneg_left hc h2', mul_le_mul_of_nonneg_left hp (sub_nonneg.mpr h2)]

/-! ### The restoration re-base (SQP audit F1/F2; IPM audit C.11) -/

/-- The Eq. (13) re-base at a restoration resume, as a function of the resumed point's violation
`h_r` alone: `τ⁺ = (1−κ)h_r + κτ` (KLV24 Algorithm 2's exit; hven SQP `funnel.cpp:133` at `af040ad00`; hven IPM's
exit hook with `τ = τ_stash`). -/
def rebase (τ hr : ℝ) : ℝ := (1 - P.κ) * hr + P.κ * τ

/-- **SQP F1.** If `h_r > τ` the re-base WIDENS the funnel by exactly `(1−κ)(h_r − τ)` and leaves
the resumed point OUTSIDE the re-based funnel, by exactly `κ(h_r − τ)`. -/
theorem rebase_widens (τ hr : ℝ) (h : τ < hr) :
    P.rebase τ hr - τ = (1 - P.κ) * (hr - τ) ∧ 0 < P.rebase τ hr - τ ∧
      hr - P.rebase τ hr = P.κ * (hr - τ) ∧ 0 < hr - P.rebase τ hr := by
  unfold rebase
  refine ⟨by ring, ?_, by ring, ?_⟩
  · nlinarith [mul_pos (sub_pos.mpr P.hκ1) (sub_pos.mpr h)]
  · nlinarith [mul_pos P.hκ0 (sub_pos.mpr h)]

/-- **SQP F2 (first half).** The re-base is non-expansive iff the resumed point is inside the
current funnel: `τ⁺ ≤ τ ↔ h_r ≤ τ`; and then the resumed point is inside the re-based funnel. -/
theorem rebase_le_iff (τ hr : ℝ) : P.rebase τ hr ≤ τ ↔ hr ≤ τ := by
  unfold rebase
  constructor
  · intro h; by_contra hc; push Not at hc
    nlinarith [mul_pos (sub_pos.mpr P.hκ1) (sub_pos.mpr hc)]
  · intro h; nlinarith [mul_le_mul_of_nonneg_left h (le_of_lt (sub_pos.mpr P.hκ1))]

theorem rebase_member (τ hr : ℝ) (h : hr ≤ τ) : hr ≤ P.rebase τ hr := by
  unfold rebase; nlinarith [mul_le_mul_of_nonneg_left h (le_of_lt P.hκ0)]

/-- **SQP F2 (the bound on the feasibility arm's widening).** If `h_r ≤ E` (the feasibility arm:
`E = (m_E + m_I)·ε_feas`, see `l1_le_card_mul`) and `τ ≥ 0`, then `τ⁺ − τ ≤ (1−κ)E`; and the
re-base is non-expansive when `E ≤ τ`. -/
theorem rebase_feasibility_arm (τ hr E : ℝ) (hτ : 0 ≤ τ) (hE : hr ≤ E) :
    P.rebase τ hr - τ ≤ (1 - P.κ) * E ∧ (E ≤ τ → P.rebase τ hr ≤ τ) := by
  refine ⟨?_, fun h => (P.rebase_le_iff τ hr).mpr (le_trans hE h)⟩
  unfold rebase
  nlinarith [mul_le_mul_of_nonneg_left hE (le_of_lt (sub_pos.mpr P.hκ1)),
    mul_nonneg (le_of_lt (sub_pos.mpr P.hκ1)) hτ]

/-- `ℓ₁ ≤ m · ℓ∞` for a finite family: the feasibility arm's inf-norm test `|v_i| ≤ ε` gives the
ℓ₁ violation bound `card · ε` used in SQP F2. -/
theorem l1_le_card_mul {ι : Type} [Fintype ι] (v : ι → ℝ) (ε : ℝ) (h : ∀ i, |v i| ≤ ε) :
    ∑ i, |v i| ≤ Fintype.card ι * ε := by
  simpa using Finset.sum_le_card_nsmul Finset.univ (fun i => |v i|) ε (fun i _ => h i)

/-- **SQP F2 (why the safety hypothesis `τ ≥ E` is not maintained).** Under (13), h-type steps to
feasible trial points (`h(x̂) = 0`) shrink the width geometrically: after `n` of them,
`τ_n = κⁿ τ_0`, which falls below every `E > 0`. -/
theorem klv_width_below (τ0 E : ℝ) (hE : 0 < E) (cur : Meas) :
    ∃ n : ℕ, (fun τ => P.klvUpdate τ cur ⟨0, 0, le_rfl⟩)^[n] τ0 < E := by
  have hit : ∀ n : ℕ, (fun τ => P.klvUpdate τ cur ⟨0, 0, le_rfl⟩)^[n] τ0 = P.κ ^ n * τ0 := by
    intro n
    induction n with
    | zero => simp
    | succ n ih =>
      rw [Function.iterate_succ_apply', ih]; unfold klvUpdate; ring
  obtain ⟨n, hn⟩ := exists_pow_lt_of_lt_one (show 0 < E / (|τ0| + 1) by positivity) P.hκ1
  refine ⟨n, ?_⟩
  rw [hit]
  have h1 : P.κ ^ n * τ0 ≤ P.κ ^ n * (|τ0| + 1) :=
    mul_le_mul_of_nonneg_left (by linarith [le_abs_self τ0]) (pow_nonneg P.hκ0.le n)
  have h2 : P.κ ^ n * (|τ0| + 1) < E := by
    rw [lt_div_iff₀ (by positivity)] at hn; exact hn
  linarith

/-! ### The floored re-base (the SQP restoration resume at `af040ad00`)

hven SQP's restoration resume at `af040ad00` (S:8756, 8761-8763 of `src/sqp/sqp_solver.cpp`) calls
`resume_from_restoration(h_r)` (Eq. (13), FC:121-137 of `src/sqp/globalization/funnel.cpp`) and
then `admit_restored_point(h_r)` (`width := max(width, h_r)`, FC:139-154): Eq. (13), floored at
the resumed point. `rebase` above is NOT edited: the interior-point conformance (`IpmConformed`)
reads it, and the interior-point resume did not change. -/

/-- The SQP restoration resume at `af040ad00`: Eq. (13), floored at the resumed point (FC:133 then
FC:152). -/
noncomputable def floorRebase (τ hr : ℝ) : ℝ := max (P.rebase τ hr) hr

/-- From inside the funnel the floor never acts: `h_r ≤ τ` gives the Eq. (13) value. -/
theorem floorRebase_of_le {τ hr : ℝ} (h : hr ≤ τ) : P.floorRebase τ hr = P.rebase τ hr :=
  max_eq_left (P.rebase_member τ hr h)

/-- At a widening resume (`τ < h_r`) the floor acts: `τ⁺ = h_r` (Eq. (13) alone leaves the
resumed point outside, `rebase_widens`' fourth conjunct). -/
theorem floorRebase_of_gt {τ hr : ℝ} (h : τ < hr) : P.floorRebase τ hr = hr :=
  max_eq_right (by linarith [(P.rebase_widens τ hr h).2.2.2])

/-- Membership after every floored re-base. -/
theorem floorRebase_member (τ hr : ℝ) : hr ≤ P.floorRebase τ hr := le_max_right _ _

/-- The floored re-base is non-expansive iff the resumed point is inside the current funnel (as
`rebase_le_iff`). -/
theorem floorRebase_le_iff (τ hr : ℝ) : P.floorRebase τ hr ≤ τ ↔ hr ≤ τ := by
  constructor
  · intro h; exact le_trans (P.floorRebase_member τ hr) h
  · intro h; exact max_le ((P.rebase_le_iff τ hr).mpr h) h

/-- The floored re-base widens iff the resumed point is outside the current funnel. -/
theorem floorRebase_widen_iff (τ hr : ℝ) : τ < P.floorRebase τ hr ↔ τ < hr := by
  rw [← not_le, ← not_le, P.floorRebase_le_iff]

/-- **The cost of the floor, exactly.** At a widening resume (`τ < h_r`) the shipped width
exceeds `τ` by `h_r − τ`, where Eq. (13) alone exceeded it by `(1−κ)(h_r − τ)`; the extra
widening is `κ(h_r − τ)`, exactly the amount by which Eq. (13) left the point outside
(`rebase_widens`). At `κ = ½` the widening doubles. -/
theorem floorRebase_widens {τ hr : ℝ} (h : τ < hr) :
    P.floorRebase τ hr - τ = hr - τ ∧
      P.floorRebase τ hr - P.rebase τ hr = P.κ * (hr - τ) ∧
      P.floorRebase τ hr - τ = (P.rebase τ hr - τ) / (1 - P.κ) := by
  have hw := P.rebase_widens τ hr h
  have hk : (1 - P.κ) ≠ 0 := ne_of_gt (sub_pos.mpr P.hκ1)
  rw [P.floorRebase_of_gt h]
  refine ⟨rfl, by linarith [hw.2.2.1], ?_⟩
  rw [hw.1, mul_div_cancel_left₀ _ hk]

/-! ### Three candidate repairs of the SQP resume (SQP audit §2, entry 31)

Pointwise, under each repair's OWN weak guard. Under hven SQP's actual reduction gate
(`h_r ≤ κ_r · h(requesting iterate)`) all three contract from inside the funnel:
`SqpResume.clamp_gate`, `SqpResume.flCut_gate`, `SqpResume.gate_implies_klvExit`. -/

/-- Repair 1, the clamp (what hven's watchdog caller already does, `sqp_solver.cpp:9470-9512`):
re-base with `min(h_r, τ)` in place of `h_r`. -/
noncomputable def clampRebase (τ hr : ℝ) : ℝ := (1 - P.κ) * min hr τ + P.κ * τ

/-- The clamp never widens. -/
theorem clamp_le (τ hr : ℝ) : P.clampRebase τ hr ≤ τ := by
  unfold clampRebase
  nlinarith [mul_le_mul_of_nonneg_left (min_le_right hr τ) (le_of_lt (sub_pos.mpr P.hκ1))]

/-- The clamp restores membership exactly when no clamping was needed: `h_r ≤ τ⁺ ↔ h_r ≤ τ`. So it
does NOT put an outside resumed point back inside the funnel. -/
theorem clamp_member_iff (τ hr : ℝ) : hr ≤ P.clampRebase τ hr ↔ hr ≤ τ := by
  constructor
  · intro h; exact le_trans h (P.clamp_le τ hr)
  · intro h
    have : P.clampRebase τ hr = P.rebase τ hr := by
      unfold clampRebase rebase; rw [min_eq_left h]
    rw [this]; exact P.rebase_member τ hr h

/-- The clamp gives no contraction: at `h_r = τ` it returns `τ`. -/
theorem clamp_no_contraction (τ : ℝ) : P.clampRebase τ τ = τ := by
  unfold clampRebase; rw [min_self]; ring

/-- **Repair 2 = C.11a, KLV24 Algorithm 2's exit test `h_r ≤ β·min(τ, h_entry)`.** With
`h_r ≥ 0` it makes the re-base an h-type step: membership `h_r ≤ τ⁺`, contraction `τ⁺ ≤ ρτ`,
and the interior margin `τ⁺ − h_r ≥ κ(1−β)τ`. Only the `τ` half of the `min` is used. -/
theorem klvExit (τ hr hE : ℝ) (h0 : 0 ≤ hr) (hx : hr ≤ P.β * min τ hE) :
    hr ≤ P.rebase τ hr ∧ P.rebase τ hr ≤ P.ρ * τ ∧ P.κ * (1 - P.β) * τ ≤ P.rebase τ hr - hr := by
  have hβ : hr ≤ P.β * τ :=
    le_trans hx (mul_le_mul_of_nonneg_left (min_le_left _ _) P.hβ0.le)
  have hτ : 0 ≤ τ := by
    by_contra hc; push Not at hc; nlinarith [mul_neg_of_pos_of_neg P.hβ0 hc]
  have hle : hr ≤ τ := le_trans hβ (by nlinarith [P.hβ1])
  refine ⟨P.rebase_member τ hr hle, ?_, ?_⟩
  · have := P.klv_contract τ ⟨0, 0, le_rfl⟩ ⟨hr, 0, h0⟩ hβ
    unfold klvUpdate at this; unfold rebase; linarith
  · unfold rebase
    nlinarith [mul_le_mul_of_nonneg_left hβ P.hκ0.le]

/-- **C.11b, the shipped IPM exit (Uno's variant: `h_r ≤ τ ∧ h_r ≤ β·h_ref`).** Membership and
monotonicity survive; contraction is LOST: at `h_r = τ` the re-base returns `τ` (the point
resumes on the funnel boundary with no width progress). -/
theorem ipmExit (τ hr : ℝ) (hx : hr ≤ τ) :
    hr ≤ P.rebase τ hr ∧ P.rebase τ hr ≤ τ ∧ (hr = τ → P.rebase τ hr = τ) := by
  refine ⟨P.rebase_member τ hr hx, (P.rebase_le_iff τ hr).mpr hx, fun h => ?_⟩
  subst h; unfold rebase; ring

/-- Repair 3, FL02's envelope cut (FL02 §3.4 and Algorithm 2, "reduce the upper bound to
`u = max{ĥ, u/10}`"). -/
noncomputable def flCut (τ hr : ℝ) : ℝ := max hr (τ / 10)

/-- The cut always restores membership. -/
theorem flCut_member (τ hr : ℝ) : hr ≤ flCut τ hr := le_max_left _ _

/-- The cut never widens UNDER FL02's own guard `ĥ < u` (FL02 Algorithm 2 applies it only then);
without the guard (`h_r > τ`) it widens to `h_r`. -/
theorem flCut_le (τ hr : ℝ) (hτ : 0 ≤ τ) (h : hr ≤ τ) : flCut τ hr ≤ τ :=
  max_le h (by linarith)

theorem flCut_widens (τ hr : ℝ) (h : τ < hr) : τ < flCut τ hr := lt_of_lt_of_le h (le_max_left _ _)

/-- The cut contracts by `max(β, 1/10)` when `h_r ≤ βτ` (KLV24's h-type gate) ... -/
theorem flCut_contract (τ hr : ℝ) (hτ : 0 ≤ τ) (h : hr ≤ P.β * τ) :
    flCut τ hr ≤ max P.β (1 / 10) * τ :=
  max_le (le_trans h (mul_le_mul_of_nonneg_right (le_max_left _ _) hτ))
    (by nlinarith [le_max_right P.β (1 / 10 : ℝ)])

/-- ... but under FL02's guard alone it has no uniform rate: for every `ρ' < 1` some `h_r < τ`
gives `τ⁺ > ρ'τ`. -/
theorem flCut_no_rate (ρ' : ℝ) (h : ρ' < 1) :
    ∃ τ hr : ℝ, hr < τ ∧ ρ' * τ < flCut τ hr := by
  refine ⟨1, (1 + max ρ' 0) / 2, by linarith [max_lt h zero_lt_one], ?_⟩
  refine lt_of_lt_of_le ?_ (le_max_left _ _)
  have := le_max_left ρ' 0
  have : max ρ' 0 < 1 := max_lt h zero_lt_one
  linarith

end FunnelParams

end GlobalizationProofs
