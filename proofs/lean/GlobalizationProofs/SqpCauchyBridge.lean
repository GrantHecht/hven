import GlobalizationProofs.SqpCriticality

/-!
# P-3(a) (2026-12-14, reviewed 2026-12-14): the tangential → gated-total-pred bridge

**Reviewed 2026-12-14** (P-1/P-2/P-3 and their R1–R9 fix round): review by Opus at `50bb2c149`;
fix round verified by the lead's diff check at `418fcb6e7`; the R6 witness
`sq1_noSub_propagates_consistent` and the ungated-ladder lemma were checked by the lead at
statement level only. Reviewed means the statements and prose are faithful as scoped, nothing
more: not a solver-run convergence claim; a conditional schema stays conditional.

`Sq1Cert` applies GT 2010 (2.24)'s bound shape to the TOTAL `pred_df` of the judged step. GT 2010
(2.24) (p. 161) bounds only the TANGENTIAL model decrease, measured from the normal point
`x_k + n_k`. The scoped re-review (2026-12-14) asked for the bridge that turns a tangential-form
safeguard into the GATED total-pred row the trichotomy consumes, with every constant named.
This file proves it, in three layers.

1. `normal_model_cost`: in a real inner-product space, for the quadratic model
   `m(d) = ⟪g, d⟫ + ½·q(d)` with `‖g‖ ≤ G` (the bound on `∇f` along the run), `|q(n)| ≤ κH·‖n‖²`
   (L2) and the normal-step bound `‖n_k‖ ≤ κn·h_k`, the normal component's predicted decrease
   `−m(n_k)` is at least `−(G·κn·h_k + ½·κH·(κn·h_k)²)`.
2. `tangential_total_bridge` (one step, scalar): a tangential certificate
   `pT ≥ c₁·χ·min(χ/(1+κH), Δ)`, a normal cost `pN ≥ −C·h`, criticality `χ ≥ ε`, the gate
   `μc·h ≤ Δ` with `μc ≥ 2C/(c₁·ε)`, and `h` small (`2·C·(1+κH)·h ≤ c₁·ε²`) give the TOTAL
   certificate at HALF the constant: `pN + pT ≥ (c₁/2)·χ·min(χ/(1+κH), Δ)`.
3. `sq1_tangential_bridge_package` (run level): along a classified run with `h → 0`, the
   decomposition `pred = pN + pT`, a tangential safeguard on trials at radius `≥ μt·h_k`, and the
   layer-1 normal-cost bound with `C = κn·(G + ½·κH·κn·hb)` (valid while `h_k ≤ hb`), the
   PER-ε-PACKAGED gated total-pred row (SQ1-T3's L3 row) holds with `c₁/2` and
   `μc = max(μt, 2C/(c₁ε), 1)`. `sq1_tangential_bridge_ceil_package` restates the output in
   P-3(b)'s two-part form (band row up to `ν` plus the above-`ν` row). On this route the
   safeguard itself supplies the above-`ν` row.

Also: `sq1Cert_anchor_mono` (the contract value is monotone in its radius slot) and
`above_row_of_monotone` (monotone `Δq` plus the band row at `ν` gives the above-`ν` row). These
two lemmas are the two routes for the row above `ν` named in P-3(b).

**What the v0.2.1 safeguard's assert is justified by.** A per-step TANGENTIAL assert
(code-measurable) plus the three named run-level facts (`‖n_k‖ ≤ κn·h_k`, `‖∇f‖ ≤ G`, `h → 0`)
delivers the gated total row. The run-level facts are NOT code-assertable as stated: `κn`
and `G` can be logged, and the tail on which `h` is small enough depends on `ε`. A conditional
schema: nothing here claims the shipped solver satisfies the hypotheses. Tolerance gap
(rule 7): exact arithmetic in an abstract inner-product space; the code's norms (l∞ trust
region, l1 `h`) differ from the Euclidean `‖·‖` used here by dimension-dependent factors that
must be folded into `κn`, `G` and `κH` (rule 8 — same norm, same measure).

Same point (rule 8), disclosed and not modelled: `htang` is stated with `χ_k = crit(x_k)`, the
measure at the CURRENT point, while GT 2010 (2.24) uses `π_k` at the normal point `x_k + n_k`.
The two differ by `O(‖n_k‖)` (for a Lipschitz measure, itself unstated), so an assert taken at
the normal point discharges `htang` only up to that gap; no named row closes it here.
Constraint qualification (rule 6) enters through the EXISTENCE of a finite `κn` with
`‖n_k‖ ≤ κn·h_k` on the tail: a normal step of size `O(h_k)` needs uniformly well-conditioned
linearized constraints. It is assumed, never derived.
-/

namespace GlobalizationProofs

namespace SqpCriticality

open Filter Topology SqpQuadratic CriticalityRun

variable {X S : Type}

/-- **Layer 1: the normal step's model cost.** For the quadratic model
`m(d) = ⟪g, d⟫ + ½·q(d)` at the current point (`g = ∇f(x_k)`, `q(d) = dᵀH_k d`), the predicted
decrease of the normal step, `−m(n)`, is at least `−(G·κn·h + ½·κH·(κn·h)²)`, given the
gradient bound `‖g‖ ≤ G`, the curvature bound `|q(n)| ≤ κH·‖n‖²` (L2) and the normal-step bound
`‖n‖ ≤ κn·h`. Cauchy–Schwarz plus the two bounds. -/
theorem normal_model_cost {E : Type*} [NormedAddCommGroup E] [InnerProductSpace ℝ E]
    (g nstep : E) (q : E → ℝ) {G κH κn h : ℝ}
    (hG : ‖g‖ ≤ G) (hκH : 0 ≤ κH)
    (hq : |q nstep| ≤ κH * ‖nstep‖ ^ 2) (hn : ‖nstep‖ ≤ κn * h) :
    -(G * (κn * h) + 1 / 2 * κH * (κn * h) ^ 2) ≤ -(inner ℝ g nstep + 1 / 2 * q nstep) := by
  have hcs : |inner ℝ g nstep| ≤ ‖g‖ * ‖nstep‖ := abs_real_inner_le_norm g nstep
  have hG0 : 0 ≤ G := le_trans (norm_nonneg g) hG
  have hgn : ‖g‖ * ‖nstep‖ ≤ G * (κn * h) := mul_le_mul hG hn (norm_nonneg _) hG0
  have hn2 : ‖nstep‖ ^ 2 ≤ (κn * h) ^ 2 := pow_le_pow_left₀ (norm_nonneg _) hn 2
  have hq2 : κH * ‖nstep‖ ^ 2 ≤ κH * (κn * h) ^ 2 := mul_le_mul_of_nonneg_left hn2 hκH
  have h1 := le_abs_self (inner ℝ g nstep)
  have h2 := le_abs_self (q nstep)
  linarith

/-- The contract value is monotone in its radius slot: a certificate at radius `Δ` is a
certificate at every smaller anchor `Δ' ≤ Δ`. (Route "safeguard's Cauchy contract" to P-3(b)'s
above-`ν` row: a contract at the committed `Δ > ν` gives the row anchored at `ν`.) -/
theorem sq1Cert_anchor_mono {c κH χ Δ Δ' p : ℝ} (hc : 0 ≤ c) (hκ : 0 ≤ κH) (hχ : 0 ≤ χ)
    (hΔ : Δ' ≤ Δ) (h : Sq1Cert c κH χ Δ p) : Sq1Cert c κH χ Δ' p := by
  have h1 : (0 : ℝ) < 1 + κH := by linarith
  have hmin : min (χ / (1 + κH)) Δ' ≤ min (χ / (1 + κH)) Δ := min_le_min le_rfl hΔ
  have hm : χ * min (χ / (1 + κH)) Δ' ≤ χ * min (χ / (1 + κH)) Δ :=
    mul_le_mul_of_nonneg_left hmin hχ
  exact le_trans (mul_le_mul_of_nonneg_left hm hc) h

/-- Route "monotone `Δq`" to P-3(b)'s above-`ν` row: if the predicted decrease at radii above
`ν` dominates the one at `ν` (the consequence of GLOBAL QP optimality — the feasible set grows
with `Δ`), the band row at `ν` itself gives the row anchored at `ν` for every `Δ > ν`. -/
theorem above_row_of_monotone {c κH χ ν : ℝ} {pred : ℝ → ℝ}
    (hmono : ∀ Δ, ν < Δ → pred ν ≤ pred Δ) (hband : Sq1Cert c κH χ ν (pred ν)) :
    ∀ Δ, ν < Δ → Sq1Cert c κH χ ν (pred Δ) :=
  fun Δ hΔ => le_trans hband (hmono Δ hΔ)

/-- **Layer 2: the one-step bridge, tangential → total.** With `χ ≥ ε`, a tangential certificate
at constant `c₁`, a normal-component cost `pN ≥ −C·h`, the compatibility gate `μc·h ≤ Δ` with
`μc ≥ 2C/(c₁·ε)`, and `h` small at the `ε` scale (`2·C·(1+κH)·h ≤ c₁·ε²`), the TOTAL predicted
decrease `pN + pT` carries the certificate at constant `c₁/2`. The gate covers radii in the
linear regime `Δ ≤ ε/(1+κH)`; the smallness covers the plateau `Δ > ε/(1+κH)`. -/
theorem tangential_total_bridge {c₁ κH ε χ Δ h C μc pN pT : ℝ}
    (hc : 0 < c₁) (hκ : 0 ≤ κH) (hε : 0 < ε) (hχ : ε ≤ χ) (hΔ : 0 < Δ) (hh : 0 ≤ h)
    (htang : Sq1Cert c₁ κH χ Δ pT) (hnorm : -(C * h) ≤ pN)
    (hμc : 2 * C / (c₁ * ε) ≤ μc) (hgate : μc * h ≤ Δ)
    (hsmall : 2 * C * (1 + κH) * h ≤ c₁ * ε ^ 2) :
    Sq1Cert (c₁ / 2) κH χ Δ (pN + pT) := by
  have h1 : (0 : ℝ) < 1 + κH := by linarith
  have hcε : 0 < c₁ * ε := mul_pos hc hε
  -- the contract value at (χ, Δ) dominates its value at (ε, Δ)
  have hfloor : c₁ * (ε * min (ε / (1 + κH)) Δ) ≤ c₁ * (χ * min (χ / (1 + κH)) Δ) :=
    cauchy_pred_floor hc.le hκ hε.le hχ hΔ.le le_rfl le_rfl
  -- 2·C·h is below the ε-level contract value
  have h2Ch : 2 * C * h ≤ c₁ * (ε * min (ε / (1 + κH)) Δ) := by
    rcases le_total Δ (ε / (1 + κH)) with hle | hle
    · rw [min_eq_right hle]
      have hμ2 : 2 * C ≤ c₁ * ε * μc := by
        have := (div_le_iff₀ hcε).mp hμc
        linarith
      calc 2 * C * h ≤ c₁ * ε * μc * h := mul_le_mul_of_nonneg_right hμ2 hh
        _ = c₁ * ε * (μc * h) := by ring
        _ ≤ c₁ * ε * Δ := mul_le_mul_of_nonneg_left hgate hcε.le
        _ = c₁ * (ε * Δ) := by ring
    · rw [min_eq_left hle]
      have e : c₁ * (ε * (ε / (1 + κH))) = c₁ * ε ^ 2 / (1 + κH) := by
        field_simp
      rw [e, le_div_iff₀ h1]
      linarith
  show c₁ / 2 * (χ * min (χ / (1 + κH)) Δ) ≤ pN + pT
  have ht : c₁ * (χ * min (χ / (1 + κH)) Δ) ≤ pT := htang
  linarith

/-- **Layer 3: the run-level bridge — a tangential safeguard yields SQ1-T3's per-ε-packaged gated
TOTAL-pred row** (2026-12-14, reviewed 2026-12-14). Hypotheses, every constant named:
* `hh0`: `h → 0` along the run (for funnel runs, a theorem: `crit_run_h_tendsto`);
* `hsplit`: the judged `pred` is the normal part plus the tangential part, `pN + pT`;
* `htang`: the tangential safeguard (GT 2010 (2.24) shape at constant `c₁`, L2's `κH`) on
  every trial at radius `≥ μt·h_k` (`μt` is the safeguard's own gate constant; `μt ≤ 0`
  means ungated). It reads `χ_k = crit(x_k)`; GT 2010 (2.24) reads `π_k` at the normal point
  `x_k + n_k`, which differs by `O(‖n_k‖)` (disclosed in the module header, not a named row);
* `hnormal`: the layer-1 normal-cost bound at the gradient bound `G` and normal-step constant
  `κn` (`normal_model_cost` proves it from `‖∇f‖ ≤ G`, L2 and `‖n_k‖ ≤ κn·h_k`; the existence
  of `κn` is where constraint qualification enters);
* `hb > 0`: any violation level, used to linearize the quadratic term.

Conclusion: for every `ε > 0` there is a tail index `K` such that on `k ≥ K` with `ε ≤ χ_k`,
every radius `Δ ≥ μc·h_k` carries `Sq1Cert (c₁/2) κH χ_k Δ (pred_k Δ)`. Here
`μc = max(max μt (2C/(c₁ε))) 1` and `C = κn·(G + ½·κH·κn·hb)`: the lead's
`μc ≥ 2C/(c₁ε)`. The tail is where `h_k ≤ min(hb, c₁ε²/(2(C+1)(1+κH)))` — "h small on the
tail".

A conditional schema; `κn`, `G` and the tail are not code-known. Tolerance gap (rule 7): exact
arithmetic, and the norms must be the code's, with conversion factors folded into the constants.
-/
theorem sq1_tangential_bridge_package {σ : Strategy S} {η : ℝ} {D : CritData X}
    (R : CriticalityRun σ η D)
    (hh0 : Tendsto (hSeq D.toLS R.seq) atTop (𝓝 0))
    {c₁ κH : ℝ} (hc₁ : 0 < c₁) (hκH : 0 ≤ κH)
    (pN pT : X → ℝ → ℝ)
    (hsplit : ∀ k Δ, D.pred (R.seq k).x Δ = pN (R.seq k).x Δ + pT (R.seq k).x Δ)
    {μt : ℝ}
    (htang : ∀ k Δ, 0 < Δ → μt * (curM D.toLS (R.seq k)).θ ≤ Δ →
      Sq1Cert c₁ κH (D.crit (R.seq k).x) Δ (pT (R.seq k).x Δ))
    {G κn hb : ℝ} (hG : 0 ≤ G) (hκn : 0 ≤ κn) (hhb : 0 < hb)
    (hnormal : ∀ k Δ, 0 < Δ → μt * (curM D.toLS (R.seq k)).θ ≤ Δ →
      -(G * (κn * (curM D.toLS (R.seq k)).θ) +
        1 / 2 * κH * (κn * (curM D.toLS (R.seq k)).θ) ^ 2) ≤ pN (R.seq k).x Δ) :
    ∀ ε, 0 < ε → ∃ (K : ℕ) (c₁' μc : ℝ), 0 < c₁' ∧ 0 < μc ∧
      ∀ k, K ≤ k → ε ≤ D.crit (R.seq k).x →
        ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ →
          Sq1Cert c₁' κH (D.crit (R.seq k).x) Δ (D.pred (R.seq k).x Δ) := by
  intro ε hε
  set C : ℝ := κn * (G + 1 / 2 * κH * κn * hb) with hCdef
  have hC : 0 ≤ C := mul_nonneg hκn (by positivity)
  have h1κ : (0 : ℝ) < 1 + κH := by linarith
  set thr : ℝ := min hb (c₁ * ε ^ 2 / (2 * (C + 1) * (1 + κH))) with hthrdef
  have hthr : 0 < thr := lt_min hhb (by positivity)
  obtain ⟨K, hK⟩ := (Metric.tendsto_atTop.mp hh0) thr hthr
  set μc : ℝ := max (max μt (2 * C / (c₁ * ε))) 1 with hμcdef
  have hμc1 : (1 : ℝ) ≤ μc := le_max_right _ _
  have hμct : μt ≤ μc := le_trans (le_max_left _ _) (le_max_left _ _)
  have hμcC : 2 * C / (c₁ * ε) ≤ μc := le_trans (le_max_right _ _) (le_max_left _ _)
  refine ⟨K, c₁ / 2, μc, by positivity, lt_of_lt_of_le one_pos hμc1, ?_⟩
  intro k hk hχ Δ hΔ0 hgate
  have hθ0 : (0 : ℝ) ≤ (curM D.toLS (R.seq k)).θ := (curM D.toLS (R.seq k)).θ_nonneg
  have hθthr : (curM D.toLS (R.seq k)).θ ≤ thr := by
    have hd := hK k hk
    rw [Real.dist_eq, sub_zero] at hd
    exact (lt_of_le_of_lt (le_abs_self _) hd).le
  have hθbar : (curM D.toLS (R.seq k)).θ ≤ hb := le_trans hθthr (min_le_left _ _)
  have hθsm : (curM D.toLS (R.seq k)).θ ≤ c₁ * ε ^ 2 / (2 * (C + 1) * (1 + κH)) :=
    le_trans hθthr (min_le_right _ _)
  have htgate : μt * (curM D.toLS (R.seq k)).θ ≤ Δ :=
    le_trans (mul_le_mul_of_nonneg_right hμct hθ0) hgate
  -- the normal cost, linearized with h ≤ hb: pN ≥ −C·h
  have hnorm : -(C * (curM D.toLS (R.seq k)).θ) ≤ pN (R.seq k).x Δ := by
    have hn := hnormal k Δ hΔ0 htgate
    have hq : 1 / 2 * κH * (κn * (curM D.toLS (R.seq k)).θ) ^ 2 ≤
        1 / 2 * κH * κn * hb * (κn * (curM D.toLS (R.seq k)).θ) := by
      have hk0 : 0 ≤ κn * (curM D.toLS (R.seq k)).θ := mul_nonneg hκn hθ0
      have hkb : κn * (curM D.toLS (R.seq k)).θ ≤ κn * hb :=
        mul_le_mul_of_nonneg_left hθbar hκn
      have := mul_le_mul_of_nonneg_left hkb (mul_nonneg (by norm_num : (0:ℝ) ≤ 1 / 2) hκH)
      nlinarith [mul_le_mul_of_nonneg_right hkb hk0]
    have hCe : C * (curM D.toLS (R.seq k)).θ =
        G * (κn * (curM D.toLS (R.seq k)).θ) +
          1 / 2 * κH * κn * hb * (κn * (curM D.toLS (R.seq k)).θ) := by
      rw [hCdef]; ring
    linarith
  -- "h small on the tail": 2·C·(1+κH)·h ≤ c₁·ε²
  have hsmall : 2 * C * (1 + κH) * (curM D.toLS (R.seq k)).θ ≤ c₁ * ε ^ 2 := by
    have hden : 0 < 2 * (C + 1) * (1 + κH) := by positivity
    have h1 := (le_div_iff₀ hden).mp hθsm
    have h2 : 2 * C * (1 + κH) * (curM D.toLS (R.seq k)).θ ≤
        (curM D.toLS (R.seq k)).θ * (2 * (C + 1) * (1 + κH)) := by
      nlinarith [mul_nonneg hθ0 h1κ.le]
    linarith
  rw [hsplit k Δ]
  exact tangential_total_bridge hc₁ hκH hε hχ hΔ0 hθ0 (htang k Δ hΔ0 htgate) hnorm hμcC
    hgate hsmall

/-- **Layer 3, in P-3(b)'s two-part row form** (2026-12-14, reviewed 2026-12-14): the bridge's output is
SQ1-T3's NEW hL3 package — the band row up to the ceiling `ν` (here `ν = 1`, any positive value
would do) AND the above-`ν` row anchored at `ν`. On this route the tangential safeguard covers
every compatible radius, so it supplies the above-`ν` row itself (via `sq1Cert_anchor_mono`):
neither global QP optimality nor a radius cap is needed. Same hypotheses as
`sq1_tangential_bridge_package`; a conditional schema. -/
theorem sq1_tangential_bridge_ceil_package {σ : Strategy S} {η : ℝ} {D : CritData X}
    (R : CriticalityRun σ η D)
    (hh0 : Tendsto (hSeq D.toLS R.seq) atTop (𝓝 0))
    {c₁ κH : ℝ} (hc₁ : 0 < c₁) (hκH : 0 ≤ κH)
    (pN pT : X → ℝ → ℝ)
    (hsplit : ∀ k Δ, D.pred (R.seq k).x Δ = pN (R.seq k).x Δ + pT (R.seq k).x Δ)
    {μt : ℝ}
    (htang : ∀ k Δ, 0 < Δ → μt * (curM D.toLS (R.seq k)).θ ≤ Δ →
      Sq1Cert c₁ κH (D.crit (R.seq k).x) Δ (pT (R.seq k).x Δ))
    {G κn hb : ℝ} (hG : 0 ≤ G) (hκn : 0 ≤ κn) (hhb : 0 < hb)
    (hnormal : ∀ k Δ, 0 < Δ → μt * (curM D.toLS (R.seq k)).θ ≤ Δ →
      -(G * (κn * (curM D.toLS (R.seq k)).θ) +
        1 / 2 * κH * (κn * (curM D.toLS (R.seq k)).θ) ^ 2) ≤ pN (R.seq k).x Δ) :
    ∀ ε, 0 < ε → ∃ (K : ℕ) (c₁' μc ν : ℝ), 0 < c₁' ∧ 0 < μc ∧ 0 < ν ∧
      (∀ k, K ≤ k → ε ≤ D.crit (R.seq k).x →
        ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
          Sq1Cert c₁' κH (D.crit (R.seq k).x) Δ (D.pred (R.seq k).x Δ)) ∧
      (∀ k, K ≤ k → ε ≤ D.crit (R.seq k).x → μc * (curM D.toLS (R.seq k)).θ ≤ ν →
        ∀ Δ, ν < Δ → Sq1Cert c₁' κH (D.crit (R.seq k).x) ν (D.pred (R.seq k).x Δ)) := by
  intro ε hε
  obtain ⟨K, c₁', μc, hc', hμc, hrow⟩ :=
    sq1_tangential_bridge_package R hh0 hc₁ hκH pN pT hsplit htang hG hκn hhb hnormal ε hε
  refine ⟨K, c₁', μc, 1, hc', hμc, one_pos, fun k hk hχ Δ hΔ0 hg _ => hrow k hk hχ Δ hΔ0 hg, ?_⟩
  intro k hk hχ hgν Δ hΔ
  have hΔ0 : 0 < Δ := lt_trans one_pos hΔ
  exact sq1Cert_anchor_mono hc'.le hκH (le_trans hε.le hχ) hΔ.le
    (hrow k hk hχ Δ hΔ0 (le_trans hgν hΔ.le))

/-- **SQ1-T3 with its L3 row discharged by a TANGENTIAL safeguard** (2026-12-14, reviewed 2026-12-14): the
trichotomy headline with the per-ε-packaged gated total-pred hL3 replaced by the bridge's
hypotheses. These are the tangential safeguard `htang`, the decomposition `hsplit` and the
normal-cost bound `hnormal`, at the named constants `c₁`, `κH`, `μt`, `G`, `κn`, `hb`. `h → 0`
is not an extra hypothesis: it is `crit_run_h_tendsto`. All other rows are T3's.

A conditional schema, not a solver-run claim. Tolerance gap (rule 7): exact arithmetic, with
the norm conversions folded into the constants. -/
theorem sq1_trichotomy_tangential
    (P : FunnelParams) (D : CritData X) {η : ℝ}
    (R : CriticalityRun (P.strategy P.klvUpdate) η D)
    (hη0 : 0 < η) (hη1 : η < 1)
    (h0 : FunnelInit P D.toLS (R.seq 0))
    {L : ℝ} (hL1 : ∀ k, L ≤ (curM D.toLS (R.seq k)).φ)
    {κH : ℝ} (hκH : 0 ≤ κH)
    {c₁ : ℝ} (hc₁ : 0 < c₁) (pN pT : X → ℝ → ℝ)
    (hsplit : ∀ k Δ, D.pred (R.seq k).x Δ = pN (R.seq k).x Δ + pT (R.seq k).x Δ)
    {μt : ℝ}
    (htang : ∀ k Δ, 0 < Δ → μt * (curM D.toLS (R.seq k)).θ ≤ Δ →
      Sq1Cert c₁ κH (D.crit (R.seq k).x) Δ (pT (R.seq k).x Δ))
    {G κn hb : ℝ} (hG : 0 ≤ G) (hκn : 0 ≤ κn) (hhb : 0 < hb)
    (hnormal : ∀ k Δ, 0 < Δ → μt * (curM D.toLS (R.seq k)).θ ≤ Δ →
      -(G * (κn * (curM D.toLS (R.seq k)).θ) +
        1 / 2 * κH * (κn * (curM D.toLS (R.seq k)).θ) ^ 2) ≤ pN (R.seq k).x Δ)
    {Δfl γ : ℝ} (hΔfl : 0 < Δfl) (hγ0 : 0 < γ) (hγ1 : γ < 1) {Δstart : ℕ → ℝ} {K₀ : ℕ}
    (hL5 : ∀ k, K₀ ≤ k → Δfl ≤ Δstart k)
    {μ₆ : ℝ} (hμ₆ : 0 < μ₆)
    (hL6 : ∀ k, ∃ j, R.Δ k = Δstart k * γ ^ j ∧
      ∀ i < j, μ₆ * (curM D.toLS (R.seq k)).θ ≤ Δstart k * γ ^ i →
        ¬ Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq k) (Δstart k * γ ^ i))
    (hL7f : ∀ ε, 0 < ε → ∃ (K : ℕ) (n M μc ν : ℝ), 0 < n ∧ 0 < M ∧ 0 < μc ∧ 0 < ν ∧
      ∀ k, K ≤ k → ε ≤ D.crit (R.seq k).x →
        ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
          D.pred (R.seq k).x Δ - n * M * Δ ^ 2 ≤
            (curM D.toLS (R.seq k)).φ - (trialM D.toLS (R.seq k) Δ).φ)
    (hL7h : ∀ ε, 0 < ε → ∃ (K : ℕ) (n m M μc ν : ℝ),
      0 < n ∧ 0 < m ∧ 0 < M ∧ 0 < μc ∧ 0 < ν ∧
      ∀ k, K ≤ k → ε ≤ D.crit (R.seq k).x →
        ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
          (trialM D.toLS (R.seq k) Δ).θ ≤ 1 / 2 * n * m * M * Δ ^ 2) :
    Tendsto (hSeq D.toLS R.seq) atTop (𝓝 0) ∧
      ((∃ᶠ k in Filter.atTop, R.kind k ≠ .fStep) ∨
        ∀ ε, 0 < ε →
          ∃ᶠ k in Filter.atTop, R.kind k = .fStep ∧ D.crit (R.seq k).x < ε) :=
  sq1_trichotomy P D R hη0 hη1 h0 hL1 hκH
    (sq1_tangential_bridge_ceil_package R (crit_run_h_tendsto P D hη0 R h0 ⟨L, hL1⟩) hc₁ hκH
      pN pT hsplit htang hG hκn hhb hnormal)
    hΔfl hγ0 hγ1 hL5 hμ₆ hL6 hL7f hL7h

end SqpCriticality

end GlobalizationProofs
