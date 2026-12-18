import GlobalizationProofs.Nonsmooth.L1Rule

/-!
# Nonsmooth composites, file 4: SR-5's shipped-constant statements

(Module name `CompositeArmijo` is historical: S8's Armijo test is KLV Eq. (11) on the
objective `f` ALONE, `funnel.cpp:90` — not an Armijo test on a composite merit.)

Statement review 2026-12-14: S0/S1/S2/S3/S5/S7 approved as written; R1–R4 applied here
exactly (see `notes/nonsmooth-file4-statements.md` for the statement-level record and the
R1 H-NOISE finding). Faithfulness review @ 6ec655de9: fix round applied (items 1, 2, 4 and
the smaller items); item 3 (S8): the replacement statements were approved 2026-12-14 (note §S8-R),
now PROVED in `Nonsmooth/SocArmijo` (reviewed 2026-12-14); this file's S8 theorems stay as
labelled bookkeeping. Reviewed 2026-12-14: independent review at 6ec655de9; re-review plus first
review of SocArmijo at 1cc23f4a2; signed off 2026-12-14. Reviewed means the statements
and prose are faithful as scoped, nothing more: it is not a solver-run convergence claim, and a
conditional schema stays conditional. Code pinned at
`m8-api-round` @ f651ed1f8.

TOLERANCE GAPS (PROCESS rule 7; repeated in every code-facing docstring below): the Lean
model classifies rows by EXACT values (the code: `feas_tol`, `second_order_certificate.cpp:431`
— H-CLASS), reads faces exactly (the code: `kSecondOrderConeTol = 1e-9`, `.h:84`), takes
criticality and multiplier stationarity EXACTLY (the code: slope zero only to `eps1`,
`cpp:677`; stationarity per free coordinate only to `1e-3·zscale + stationarity_tol`,
`cpp:519`; prices snapped to interval ends within `1e-6`, `.h:78`), and carries NO bound
multipliers (the code prices bounds by `g = J'm`, `cpp:495-533`).

Contents, by section of the statements note:
* Shipped constants as defs (review ask 4): `sigmaArmijo` (funnel.h:98), `betaFunnel`
  (funnel.h:110), `remainderFactor` (second_order_certificate.h:107), `sigmaEscape`
  (second_order_certificate.cpp:45), `maxEscapes` (sqp_options.h:565), each with a checked
  equality to its artifact value.
* S0 `hasRightExpansionAt_sum`; S1 `composite_h_arc_expansion` (the certificate's h″
  classification formula, `second_order_certificate.h:19-24`).
* S2 `refute_sound` (+ the curvature sign lemma `eventually_pos_of_curv_pos`). The shipped
  REFUTE does NOT establish its hypotheses (tolerance gaps above); see its docstring.
* S3 `probe_step_dominates` (the t₁ formula, `second_order_certificate.cpp:695-698`).
* S4 (R1): `probe_sound` — the direction the code RELIES on: a passed test plus the named
  noise hypothesis H-NOISE forces a true decrease — and `probe_complete` (the completeness
  half, stated about the READINGS under the same H-NOISE). The vacuous eventual form was
  dropped (R2).
* S5 `escape_armijo_eventually` (`kEscapeArmijo`, second_order_certificate.cpp:732) — a
  CONSISTENCY fact only: the shipped search doubles OUTWARD from `4·t₁` (`cpp:721-737`).
* S6 (R3): `multiplier_signs_determined` — the determined-sign clauses are CONSEQUENCES of
  stationarity-along-d + criticality + the ℓ1 boxes, proved; `pass_quadratic_le_composite`
  restated with H-MULT reduced accordingly. The code's `kMultiplierInconsistent` refusal
  checks a stationarity PREMISE (to 1e-3 relative), not this conclusion; the code imposes
  the conclusion by orienting the cone by price.
* S7 `escape_budget_le`, `escape_h_strict_chain` (`max_restoration_escapes = 3`,
  sqp_options.h:565, ruling C783); the restarted sub-solve's no-increase is the NAMED
  hypothesis H-RESTART.
* S8 (R4; faithfulness item 3 — superseded by `Nonsmooth/SocArmijo`): finite-scale
  `soc_arc_armijo` / `soc_full_step_armijo` / `soc_arc_funnel` with the named remainder
  H-REM2. As stated `q` and `R` are FREE reals, so each hypothesis pair is equivalent to its
  conclusion — these are BOOKKEEPING, and H-MODEL's slope `−Δ` is not the code's `pred_df` (see the S8
  docstrings). The former `maratos_*` example is renamed `arc_coefficient_example_*`: an
  unconstrained arc-vs-ray coefficient illustration, NOT the Maratos effect. The eventual
  forms survive only as `*_first_order` lemmas, explicitly labelled first-order consistency
  with NO second-order content (`hq` removed).

Per-arc discipline throughout (condition 4): one fixed arc; the only family-level
ingredient anywhere is S8's H-MODEL shape (`t·Δ`), carried in the statement (and under
review with the rest of S8).
-/

namespace GlobalizationProofs

namespace Nonsmooth

open Filter Topology Asymptotics

/-! ## Shipped constants (review ask 4: defs with checked artifact equalities) -/

/-- KLV Eq. (11) Armijo fraction `kFunnelSigma` (funnel.h:98). -/
noncomputable def sigmaArmijo : ℝ := 1 / 10000

theorem sigmaArmijo_eq : sigmaArmijo = 1 / 10 ^ 4 := by norm_num [sigmaArmijo]

theorem sigmaArmijo_pos : 0 < sigmaArmijo := by norm_num [sigmaArmijo]

theorem sigmaArmijo_lt_one : sigmaArmijo < 1 := by norm_num [sigmaArmijo]

/-- KLV Eq. (12) funnel margin `kFunnelBeta` (funnel.h:110). -/
noncomputable def betaFunnel : ℝ := 99 / 100

theorem betaFunnel_eq : betaFunnel = 0.99 := by norm_num [betaFunnel]

/-- `kSecondOrderRemainderFactor` (second_order_certificate.h:107). -/
noncomputable def remainderFactor : ℝ := 16

theorem remainderFactor_eq : remainderFactor = 16 := rfl

/-- `kEscapeArmijo` (second_order_certificate.cpp:45). -/
noncomputable def sigmaEscape : ℝ := 1 / 10000

theorem sigmaEscape_eq : sigmaEscape = 1 / 10 ^ 4 := by norm_num [sigmaEscape]

/-- `max_restoration_escapes` default (sqp_options.h:565, ruling C783). -/
def maxEscapes : ℕ := 3

theorem maxEscapes_eq : maxEscapes = 3 := rfl

/-! ## S0: the finite-sum rule -/

/-- Finite sums of one-sided expansions expand with the summed coefficients. -/
theorem hasRightExpansionAt_sum {ι : Type*} (s : Finset ι) {g : ι → ℝ → ℝ} {p q : ι → ℝ}
    (hexp : ∀ i ∈ s, HasRightExpansionAt (g i) (p i) (q i)) :
    HasRightExpansionAt (fun t => ∑ i ∈ s, g i t) (∑ i ∈ s, p i) (∑ i ∈ s, q i) := by
  induction s using Finset.cons_induction with
  | empty => simpa using hasRightExpansionAt_const 0
  | cons a s ha ih =>
    have h1 := (hexp a (Finset.mem_cons_self a s)).add
      (ih fun i hi => hexp i (Finset.mem_cons.mpr (Or.inr hi)))
    have h2 : HasRightExpansionAt (fun t => ∑ i ∈ Finset.cons a s ha, g i t)
        (p a + ∑ i ∈ s, p i) (q a + ∑ i ∈ s, q i) :=
      h1.congr_fun fun t => by rw [Finset.sum_cons]
    exact h2.imp_coeff (Finset.sum_cons ha).symm (Finset.sum_cons ha).symm

/-! ## S1: the composite h along one arc — the certificate's h″ formula -/

/-- **The composite** `h = Σ_E |cE_k| + Σ_I max(cI_k, 0)` **along one arc**
(`second_order_certificate.h:11-13`): value-classified rows (H-CLASS: classification by the
TRUE values at `0` — the exact-classification hypothesis; the shipped `feas_tol` tolerance
gap is a disclosed non-claim, per the review; the `aE k = 0` / `bI k = 0` face reads are
exact here, `kSecondOrderConeTol = 1e-9`-toleranced in code), per-row expansions along the one
fixed arc (H-ROWS, `hE`/`hI`). The slope coefficient is the composite one-sided slope; the second
coefficient is EXACTLY the certificate's `h''(x; d)` classification formula
(`second_order_certificate.h:19-24`) at `w = 0`, extended verbatim to arcs. -/
theorem composite_h_arc_expansion {me mi : ℕ}
    {cE : Fin me → ℝ → ℝ} {cI : Fin mi → ℝ → ℝ}
    {aE qE : Fin me → ℝ} {bI qI : Fin mi → ℝ}
    (hE : ∀ k, HasRightExpansionAt (cE k) (aE k) (qE k))
    (hI : ∀ k, HasRightExpansionAt (cI k) (bI k) (qI k)) :
    HasRightExpansionAt
      (fun t => (∑ k, |cE k t|) + ∑ k, max (cI k t) 0)
      ((∑ k, if cE k 0 = 0 then |aE k| else Real.sign (cE k 0) * aE k)
        + ∑ k, if 0 < cI k 0 then bI k else if cI k 0 = 0 then max (bI k) 0 else 0)
      ((∑ k, if cE k 0 = 0 then (if aE k = 0 then |qE k| else Real.sign (aE k) * qE k)
             else Real.sign (cE k 0) * qE k)
        + ∑ k, if 0 < cI k 0 then qI k
               else if cI k 0 = 0 then
                 (if 0 < bI k then qI k else if bI k = 0 then max (qI k) 0 else 0)
               else 0) := by
  have hEabs : ∀ k : Fin me, HasRightExpansionAt (fun t => |cE k t|)
      (if cE k 0 = 0 then |aE k| else Real.sign (cE k 0) * aE k)
      (if cE k 0 = 0 then (if aE k = 0 then |qE k| else Real.sign (aE k) * qE k)
       else Real.sign (cE k 0) * qE k) := by
    intro k
    by_cases h0 : cE k 0 = 0
    · by_cases ha : aE k = 0
      · simp only [if_pos h0, if_pos ha]
        exact ((hE k).abs_of_root_degenerate h0 ha).imp_coeff (by rw [ha, abs_zero]) rfl
      · simp only [if_pos h0, if_neg ha]
        exact (hE k).abs_of_root h0 ha
    · simp only [if_neg h0]
      exact (hE k).abs_of_ne_zero h0
  have hIpos : ∀ k : Fin mi, HasRightExpansionAt (fun t => max (cI k t) 0)
      (if 0 < cI k 0 then bI k else if cI k 0 = 0 then max (bI k) 0 else 0)
      (if 0 < cI k 0 then qI k
       else if cI k 0 = 0 then
         (if 0 < bI k then qI k else if bI k = 0 then max (qI k) 0 else 0)
       else 0) := by
    intro k
    rcases lt_trichotomy (cI k 0) 0 with hneg | h0 | hpos
    · simp only [if_neg (not_lt.mpr hneg.le), if_neg (ne_of_lt hneg)]
      exact (hI k).posPart_of_neg hneg
    · have hn0 : ¬(0 < cI k 0) := by rw [h0]; exact lt_irrefl 0
      simp only [if_neg hn0, if_pos h0]
      rcases lt_trichotomy (bI k) 0 with hb | hb | hb
      · simp only [if_neg (not_lt.mpr hb.le), if_neg (ne_of_lt hb)]
        exact ((hI k).posPart_of_root_slope_neg h0 hb).imp_coeff
          (max_eq_right hb.le).symm rfl
      · have hbn : ¬(0 < bI k) := by rw [hb]; exact lt_irrefl 0
        simp only [if_neg hbn, if_pos hb]
        exact ((hI k).posPart_of_root_degenerate h0 hb).imp_coeff
          (by rw [hb, max_self]) rfl
      · simp only [if_pos hb]
        exact ((hI k).posPart_of_root_slope_pos h0 hb).imp_coeff
          (max_eq_left hb.le).symm rfl
    · simp only [if_pos hpos]
      exact (hI k).posPart_of_pos hpos
  exact (hasRightExpansionAt_sum Finset.univ fun k _ => hEabs k).add
    (hasRightExpansionAt_sum Finset.univ fun k _ => hIpos k)

/-! ## S2: REFUTE soundness -/

/-- Curvature sign lemma: a vanishing value, zero one-sided slope, and strictly positive
one-sided curvature are eventually strictly positive on `0⁺`. -/
theorem eventually_pos_of_curv_pos {ψ : ℝ → ℝ} {q : ℝ}
    (h : HasRightExpansionAt ψ 0 q) (h0 : ψ 0 = 0) (hq : 0 < q) :
    ∀ᶠ t in 𝓝[>] (0 : ℝ), 0 < ψ t := by
  filter_upwards [hasRightExpansionAt_iff.mp h (q / 4) (by positivity),
    eventually_mem_set.mpr self_mem_nhdsWithin] with t hbt ht
  rw [h0, sub_zero] at hbt
  have h2 := (abs_le.mp hbt).1
  have ht2 : (0 : ℝ) < t ^ 2 := pow_pos (Set.mem_Ioi.mp ht) 2
  nlinarith

/-- **REFUTE soundness** (strat Q6, `second_order_certificate.h:26-28`), a statement about
EXACT quantities: a critical direction (H-CRIT: one-sided slope exactly `0`) with negative
composite curvature (H-NEG: `q < 0`, `q` the exact one-sided curvature of the exactly
classified composite, H-CLASS) has `h` strictly below `h(0)` on every right-neighbourhood —
the point is not a local minimizer of `h` along the ray.

NON-CLAIM (tolerance gaps, PROCESS rule 7): the shipped REFUTE does NOT establish these
hypotheses, in either mode. Its gate `cr.h2 < -cr.thr` (`second_order_certificate.cpp:763`,
`thr` at `:676`) is applied to a COMPUTED curvature assembled under `feas_tol` row
classification (`cpp:431`; H-CLASS not met) and `kSecondOrderConeTol` face reads (`.h:84`),
along a direction whose slope is zero only to `eps1 = |slope| + 4n·ε·slope_err` (`cpp:677`)
and whose cone rests on a multiplier stationary only to `1e-3·zscale + stationarity_tol` per
free coordinate (`cpp:519`), prices snapped to interval ends within `1e-6` (`.h:78`), with
bound multipliers this model does not carry (H-CRIT holds only approximately). What the
exact-mode code verifies is a lower `h` at three probe points within the probe radius
(`cpp:693-719`), not this theorem's conclusion; the header's "PROVES x is not a local
minimizer" wording (`.h:26-28`) and the exact-mode diagnostic "the violation decreases
locally along a critical direction" (`sqp_solver.cpp:8230-8233`) are stronger than the code
verifies (registered code finding, 2026-12-14). -/
theorem refute_sound {h : ℝ → ℝ} {q : ℝ}
    (hexp : HasRightExpansionAt h 0 q) (hq : q < 0) :
    ∀ᶠ t in 𝓝[>] (0 : ℝ), h t < h 0 := by
  have hdiff : HasRightExpansionAt (fun t => h 0 - h t) 0 (-q) :=
    ((hasRightExpansionAt_const (h 0)).sub hexp).imp_coeff (by ring) (by ring)
  have h0 : (fun t => h 0 - h t) 0 = 0 := sub_self (h 0)
  filter_upwards [eventually_pos_of_curv_pos hdiff h0 (by linarith)] with t ht
  linarith

/-! ## S3: the probe step t₁ dominates the remainder model -/

/-- **The t₁ formula** (`second_order_certificate.cpp:695-698`, `C = remainderFactor = 16`):
beyond `t₁ = (C·e1 + √(C²e1² + 2Cκe0))/κ` the predicted decrease `κ/2·t²` dominates the
stated remainder `R(t) = e0 + e1·t` by the factor `C`. -/
theorem probe_step_dominates {κ e0 e1 t : ℝ}
    (hκ : 0 < κ) (he0 : 0 ≤ e0) (he1 : 0 ≤ e1)
    (ht : (remainderFactor * e1
        + Real.sqrt ((remainderFactor * e1) ^ 2 + 2 * remainderFactor * κ * e0)) / κ ≤ t) :
    remainderFactor * (e0 + e1 * t) ≤ κ / 2 * t ^ 2 := by
  rw [remainderFactor_eq] at *
  have hBnn : (0 : ℝ) ≤ (16 * e1) ^ 2 + 2 * 16 * κ * e0 := by positivity
  have hsq : Real.sqrt ((16 * e1) ^ 2 + 2 * 16 * κ * e0) ^ 2
      = (16 * e1) ^ 2 + 2 * 16 * κ * e0 := Real.sq_sqrt hBnn
  have hsnn : 0 ≤ Real.sqrt ((16 * e1) ^ 2 + 2 * 16 * κ * e0) := Real.sqrt_nonneg _
  rw [div_le_iff₀ hκ] at ht
  have h2 : Real.sqrt ((16 * e1) ^ 2 + 2 * 16 * κ * e0) ≤ κ * t - 16 * e1 := by
    nlinarith
  have h3 : Real.sqrt ((16 * e1) ^ 2 + 2 * 16 * κ * e0) ^ 2 ≤ (κ * t - 16 * e1) ^ 2 :=
    sq_le_sq' (by linarith) h2
  rw [hsq] at h3
  nlinarith [hκ, mul_pos hκ hκ]

/-! ## S4 (R1): probe soundness and completeness -/

/-- **Probe SOUNDNESS** — the direction the exact-mode REFUTE relies on
(`second_order_certificate.cpp:706-708`): if the COMPUTED readings `ĥ` pass the test
`ĥ(0) − ĥ(t) > e0 + e1·t`, and the budget bounds the two readings' error (H-NOISE:
`|ĥ(0) − h(0)| + |ĥ(t) − h(t)| ≤ e0 + e1·t`), then the TRUE `h` strictly decreased.
H-NOISE's support in the shipped budget, and its residual empirical content, are the R1
finding in `notes/nonsmooth-file4-statements.md` §S4: the budget supports H-NOISE in form,
with TWO named-empirical cores — a per-row, per-reading evaluation error of at most about
`4ε·(|c_k| + |∇c_k|·|x|)` (a conditioning assumption on the user's model code), and those
magnitudes taken at `x` only (`noise` accumulates at `cpp:619`) while the second reading is at
`x + t·d`. Tolerance gap (rule 7): the probe direction is a computed candidate, so this
theorem's decrease is along THAT direction, with no criticality claim (see `refute_sound`). -/
theorem probe_sound {h hhat : ℝ → ℝ} {e0 e1 t : ℝ}
    (hnoise : |hhat 0 - h 0| + |hhat t - h t| ≤ e0 + e1 * t)
    (htest : e0 + e1 * t < hhat 0 - hhat t) :
    h t < h 0 := by
  have ha := le_abs_self (hhat 0 - h 0)
  have hb := neg_abs_le (hhat t - h t)
  linarith

/-- **Probe COMPLETENESS** (R1 rename of the reviewed `probe_confirms`; review fix: now about
the READINGS, the quantity the code tests at `second_order_certificate.cpp:707`, PROCESS
rule 8): a true second-order decrease of at least `κ/2·t²` realized to within `κ/4·t²`
(H-REM, the per-arc smallness the three shrinking probes check empirically), read through the
same H-NOISE budget as `probe_sound`, makes the COMPUTED test `ĥ(0) − ĥ(t) > e0 + e1·t` pass
whenever the probe step dominates the budget (S3's conclusion with the shipped factor 16).
H-NOISE's two named-empirical cores are as in `probe_sound`. -/
theorem probe_complete {h hhat : ℝ → ℝ} {κ e0 e1 t : ℝ}
    (hκ : 0 < κ) (ht : 0 < t) (he0 : 0 ≤ e0) (he1 : 0 ≤ e1)
    (hnoise : |hhat 0 - h 0| + |hhat t - h t| ≤ e0 + e1 * t)
    (hdrop : h t - h 0 ≤ -(κ / 2) * t ^ 2 + κ / 4 * t ^ 2)
    (hdom : remainderFactor * (e0 + e1 * t) ≤ κ / 2 * t ^ 2) :
    e0 + e1 * t < hhat 0 - hhat t := by
  rw [remainderFactor_eq] at hdom
  have ha := neg_abs_le (hhat 0 - h 0)
  have hb := le_abs_self (hhat t - h t)
  nlinarith [pow_pos ht 2, mul_pos hκ (pow_pos ht 2), mul_nonneg he1 ht.le]

/-! ## S5: the escape search's Armijo test — a consistency fact -/

/-- **Escape-Armijo, CONSISTENCY FACT** (`second_order_certificate.cpp:732`,
`kEscapeArmijo = 1e-4` at `:45`): on a genuinely negative-curvature critical ray (H-CRIT
through the `0` slope, H-NEG through `q ≤ -κ`), the escape acceptance inequality
`h(0) − h(t) ≥ σ_esc·(κ/2)·t²` holds at every sufficiently small scale — i.e. the test is
satisfiable, not vacuous. It is NOT a statement about the shipped search: that search starts
at `4·t₁` and doubles OUTWARD (`cpp:721-737`), stopping at the first failure, at the cap
`kEscapeCapRel·(1+‖x‖∞)`, or after 40 doublings, and it evaluates the BOX-CLAMPED point
(`cpp:730`), not the ray point; small scales are never visited. Tolerance gaps (rule 7):
H-CRIT/H-NEG hold for the code's candidate only approximately (see `refute_sound`). -/
theorem escape_armijo_eventually {h : ℝ → ℝ} {q κ : ℝ}
    (hexp : HasRightExpansionAt h 0 q) (hκ : 0 < κ) (hqκ : q ≤ -κ) :
    ∀ᶠ t in 𝓝[>] (0 : ℝ), sigmaEscape * (κ / 2) * t ^ 2 ≤ h 0 - h t := by
  have hε : (0 : ℝ) < (1 - sigmaEscape) * (κ / 2) := by
    have h1 : sigmaEscape = 1 / 10000 := rfl
    nlinarith
  filter_upwards [hasRightExpansionAt_iff.mp hexp _ hε] with t hbt
  have h2 := (abs_le.mp hbt).2
  have h3 : sigmaEscape = 1 / 10000 := rfl
  nlinarith [sq_nonneg t]

/-! ## S6 (R3): the multiplier signs are determined, then PASS -/

/-- **The determined-sign lemma** (R3): on kink rows, the multiplier's sign structure is a
CONSEQUENCE, not a hypothesis. From the fixed values on violated/satisfied rows, the ℓ1
boxes on kink rows (H-MULT, reduced), stationarity along `d` (`hstat`), and criticality
(`hcrit`, S1's slope sum `= 0`), subtracting gives a sum of nonnegative row terms equal to
zero; each vanishes, forcing `m_k = sign(a_k)` where `a_k ≠ 0`, `m_k = 1` where `b_k > 0`,
`m_k = 0` where `b_k < 0`.

Relation to the code (review fix, item 1): the shipped `kMultiplierInconsistent` refusal does
NOT check this lemma's conclusion. It is raised only when `classify()` returns false
(`second_order_certificate.cpp:1365-1366`), and `classify()`'s only `return false` is the
free-coordinate stationarity test `|g_i| > kSecondOrderMultiplierGross·zscale_i +
stationarity_tol` (`cpp:519-520`, `kSecondOrderMultiplierGross = 1e-3` at `.h:110`) — it
checks a stationarity PREMISE (an approximate `hstat`) to 1e-3 relative. The code IMPOSES the
conclusion instead, by orienting the cone by price (`cpp:446-494`: a kink price at an
interval end within `kSecondOrderPriceMargin = 1e-6` becomes a one-sided weak row, an
interior price a two-sided strong row). Tolerance gaps (rule 7): H-CLASS (exact
classification here, `feas_tol` in code, `cpp:431`), `hstat` exact here but 1e-3-relative
per free coordinate in code, prices not snapped here (1e-6 margin in code), and no bound
multipliers in this model. -/
theorem multiplier_signs_determined {me mi : ℕ}
    {cE0 aE mE : Fin me → ℝ} {cI0 bI mI : Fin mi → ℝ}
    (hmE_viol : ∀ k, cE0 k ≠ 0 → mE k = Real.sign (cE0 k))
    (hmE_box : ∀ k, cE0 k = 0 → |mE k| ≤ 1)
    (hmI_viol : ∀ k, 0 < cI0 k → mI k = 1)
    (hmI_sat : ∀ k, cI0 k < 0 → mI k = 0)
    (hmI_box : ∀ k, cI0 k = 0 → 0 ≤ mI k ∧ mI k ≤ 1)
    (hstat : (∑ k, mE k * aE k) + (∑ k, mI k * bI k) = 0)
    (hcrit : ((∑ k, if cE0 k = 0 then |aE k| else Real.sign (cE0 k) * aE k)
        + ∑ k, if 0 < cI0 k then bI k else if cI0 k = 0 then max (bI k) 0 else 0) = 0) :
    (∀ k, cE0 k = 0 → aE k ≠ 0 → mE k = Real.sign (aE k)) ∧
      (∀ k, cI0 k = 0 → 0 < bI k → mI k = 1) ∧
      (∀ k, cI0 k = 0 → bI k < 0 → mI k = 0) := by
  -- the row gaps
  set fE : Fin me → ℝ := fun k =>
    (if cE0 k = 0 then |aE k| else Real.sign (cE0 k) * aE k) - mE k * aE k with hfE
  set fI : Fin mi → ℝ := fun k =>
    (if 0 < cI0 k then bI k else if cI0 k = 0 then max (bI k) 0 else 0) - mI k * bI k with hfI
  have hfE_nn : ∀ k, 0 ≤ fE k := by
    intro k
    by_cases h0 : cE0 k = 0
    · have hbox := hmE_box k h0
      have h1 : mE k * aE k ≤ |mE k| * |aE k| := by
        rw [← abs_mul]; exact le_abs_self _
      have h2 : |mE k| * |aE k| ≤ 1 * |aE k| :=
        mul_le_mul_of_nonneg_right hbox (abs_nonneg _)
      simp only [hfE, if_pos h0]
      nlinarith [le_abs_self (aE k)]
    · simp only [hfE, if_neg h0, hmE_viol k h0, sub_self, le_refl]
  have hfI_nn : ∀ k, 0 ≤ fI k := by
    intro k
    rcases lt_trichotomy (cI0 k) 0 with hneg | h0 | hpos
    · have hn0 : ¬(0 < cI0 k) := not_lt.mpr hneg.le
      simp only [hfI, if_neg hn0, if_neg (ne_of_lt hneg), hmI_sat k hneg, zero_mul,
        sub_zero, le_refl]
    · have hn0 : ¬(0 < cI0 k) := by rw [h0]; exact lt_irrefl 0
      obtain ⟨hm0, hm1⟩ := hmI_box k h0
      simp only [hfI, if_neg hn0, if_pos h0]
      rcases le_total (bI k) 0 with hb | hb
      · rw [max_eq_right hb]
        nlinarith
      · rw [max_eq_left hb]
        nlinarith
    · simp only [hfI, if_pos hpos, hmI_viol k hpos, one_mul, sub_self, le_refl]
  have hsum : (∑ k, fE k) + (∑ k, fI k) = 0 := by
    simp only [hfE, hfI, Finset.sum_sub_distrib]
    linarith
  have hsE_nn : (0 : ℝ) ≤ ∑ k, fE k := Finset.sum_nonneg fun k _ => hfE_nn k
  have hsI_nn : (0 : ℝ) ≤ ∑ k, fI k := Finset.sum_nonneg fun k _ => hfI_nn k
  have hE0 : ∀ k ∈ Finset.univ, fE k = 0 :=
    (Finset.sum_eq_zero_iff_of_nonneg fun k _ => hfE_nn k).mp (by linarith)
  have hI0 : ∀ k ∈ Finset.univ, fI k = 0 :=
    (Finset.sum_eq_zero_iff_of_nonneg fun k _ => hfI_nn k).mp (by linarith)
  refine ⟨?_, ?_, ?_⟩
  · intro k h0 ha
    have hk := hE0 k (Finset.mem_univ k)
    simp only [hfE, if_pos h0] at hk
    have h1 : mE k * aE k = |aE k| := by linarith
    rcases lt_or_gt_of_ne ha with hneg | hpos
    · rw [abs_of_neg hneg] at h1
      rw [Real.sign_of_neg hneg]
      exact mul_right_cancel₀ ha (by linarith : mE k * aE k = -1 * aE k)
    · rw [abs_of_pos hpos] at h1
      rw [Real.sign_of_pos hpos]
      exact mul_right_cancel₀ ha (by linarith : mE k * aE k = 1 * aE k)
  · intro k h0 hb
    have hk := hI0 k (Finset.mem_univ k)
    have hn0 : ¬(0 < cI0 k) := by rw [h0]; exact lt_irrefl 0
    simp only [hfI, if_neg hn0, if_pos h0, max_eq_left hb.le] at hk
    exact mul_right_cancel₀ (ne_of_gt hb) (by linarith : mI k * bI k = 1 * bI k)
  · intro k h0 hb
    have hk := hI0 k (Finset.mem_univ k)
    have hn0 : ¬(0 < cI0 k) := by rw [h0]; exact lt_irrefl 0
    simp only [hfI, if_neg hn0, if_pos h0, max_eq_right hb.le] at hk
    have h1 : mI k * bI k = 0 := by linarith
    rcases mul_eq_zero.mp h1 with hm | hb'
    · exact hm
    · exact absurd hb' (ne_of_lt hb)

/-- **PASS implication** (strat Q7, `second_order_certificate.h:34-44`), H-MULT reduced per
R3: with the fixed values on violated/satisfied rows, the ℓ1 boxes on kink rows,
stationarity along `d`, and criticality, the single-multiplier quadratic form lies below the
composite curvature — per direction, for THIS multiplier. What it delivers from a PASS bound
`dᵀHd ≥ -tol` is the PRIMAL composite-curvature bound `h''(x; d) ≥ -tol` along that `d`. It
is NOT the second-order necessary condition in the max-over-multipliers sense
(`second_order_certificate.h:37-38`), which is a different (dual) statement over the whole
multiplier set and is not formalized here. Tolerance gaps (rule 7): H-CLASS (exact classification
here, `feas_tol` in code, `cpp:431`), exact face reads (`kSecondOrderConeTol` in code),
`hstat`/`hcrit` exact here but only approximate in code (stationarity 1e-3-relative per free
coordinate, `cpp:519`; slope to `eps1`, `cpp:677`), prices not snapped here (1e-6 margin in
code, `.h:78`), and no bound multipliers in this model. -/
theorem pass_quadratic_le_composite {me mi : ℕ}
    {cE0 aE qE mE : Fin me → ℝ} {cI0 bI qI mI : Fin mi → ℝ}
    (hmE_viol : ∀ k, cE0 k ≠ 0 → mE k = Real.sign (cE0 k))
    (hmE_box : ∀ k, cE0 k = 0 → |mE k| ≤ 1)
    (hmI_viol : ∀ k, 0 < cI0 k → mI k = 1)
    (hmI_sat : ∀ k, cI0 k < 0 → mI k = 0)
    (hmI_box : ∀ k, cI0 k = 0 → 0 ≤ mI k ∧ mI k ≤ 1)
    (hstat : (∑ k, mE k * aE k) + (∑ k, mI k * bI k) = 0)
    (hcrit : ((∑ k, if cE0 k = 0 then |aE k| else Real.sign (cE0 k) * aE k)
        + ∑ k, if 0 < cI0 k then bI k else if cI0 k = 0 then max (bI k) 0 else 0) = 0) :
    (∑ k, mE k * qE k) + (∑ k, mI k * qI k)
      ≤ (∑ k, if cE0 k = 0 then (if aE k = 0 then |qE k| else Real.sign (aE k) * qE k)
              else Real.sign (cE0 k) * qE k)
        + ∑ k, if 0 < cI0 k then qI k
               else if cI0 k = 0 then
                 (if 0 < bI k then qI k else if bI k = 0 then max (qI k) 0 else 0)
               else 0 := by
  obtain ⟨hE_sign, hI_pos, hI_neg⟩ := multiplier_signs_determined hmE_viol hmE_box hmI_viol
    hmI_sat hmI_box hstat hcrit
  refine add_le_add (Finset.sum_le_sum fun k _ => ?_) (Finset.sum_le_sum fun k _ => ?_)
  · by_cases h0 : cE0 k = 0
    · by_cases ha : aE k = 0
      · simp only [if_pos h0, if_pos ha]
        have hbox := hmE_box k h0
        have h1 : mE k * qE k ≤ |mE k| * |qE k| := by
          rw [← abs_mul]; exact le_abs_self _
        have h2 : |mE k| * |qE k| ≤ 1 * |qE k| :=
          mul_le_mul_of_nonneg_right hbox (abs_nonneg _)
        linarith
      · simp only [if_pos h0, if_neg ha]
        rw [hE_sign k h0 ha]
    · simp only [if_neg h0]
      rw [hmE_viol k h0]
  · rcases lt_trichotomy (cI0 k) 0 with hneg | h0 | hpos
    · have hn0 : ¬(0 < cI0 k) := not_lt.mpr hneg.le
      simp only [if_neg hn0, if_neg (ne_of_lt hneg), hmI_sat k hneg, zero_mul, le_refl]
    · have hn0 : ¬(0 < cI0 k) := by rw [h0]; exact lt_irrefl 0
      simp only [if_neg hn0, if_pos h0]
      rcases lt_trichotomy (bI k) 0 with hb | hb | hb
      · simp only [if_neg (not_lt.mpr hb.le), if_neg (ne_of_lt hb), hI_neg k h0 hb,
          zero_mul, le_refl]
      · have hbn : ¬(0 < bI k) := by rw [hb]; exact lt_irrefl 0
        simp only [if_neg hbn, if_pos hb]
        obtain ⟨hm0, hm1⟩ := hmI_box k h0
        rcases le_total (qI k) 0 with hq | hq
        · rw [max_eq_right hq]
          nlinarith
        · rw [max_eq_left hq]
          nlinarith
      · simp only [if_pos hb, hI_pos k h0 hb, one_mul, le_refl]
    · simp only [if_pos hpos, hmI_viol k hpos, one_mul, le_refl]

/-! ## S7: the escape budget -/

/-- **The escape budget terminates** (`max_restoration_escapes = 3`, sqp_options.h:565):
a counter that only ever increments under the `< 3` guard never exceeds 3. -/
theorem escape_budget_le {esc : ℕ → ℕ}
    (h0 : esc 0 = 0)
    (hstep : ∀ k, esc (k + 1) = esc k ∨ (esc (k + 1) = esc k + 1 ∧ esc k < maxEscapes)) :
    ∀ k, esc k ≤ maxEscapes := by
  intro k
  induction k with
  | zero => rw [h0]; exact Nat.zero_le _
  | succ k ih =>
    rcases hstep k with heq | ⟨hinc, hlt⟩
    · rw [heq]; exact ih
    · rw [hinc]; exact hlt

/-- **The escape chain** over the ALTERNATING sequence of one restoration entry: `hR k` is
`h` at the restored point the `k`-th certificate check runs at, `hE k` is `h` at that
check's escape point. The code guarantees only the within-check strict decrease
`hE k < hR k` (`hesc`: the guard `h_best < h0`, `second_order_certificate.cpp:738-740`,
committed as `h_escape` at `:742`). That the restarted sub-solve from `x_escape`
(`sqp_solver.cpp:8303-8309`) ends no higher, `hR (k+1) ≤ hE k`, is NOT shown by the code
and is carried as the NAMED hypothesis **H-RESTART** (`hrestart`). Under both, the restored
points' `h` is strictly decreasing across the chain. Tolerance gap (rule 7): `h` here is the
value the code reads (`h_at`); no exact-arithmetic claim about the true `h` is made. -/
theorem escape_h_strict_chain {hR hE : ℕ → ℝ} {n : ℕ}
    (hesc : ∀ k < n, hE k < hR k)
    (hrestart : ∀ k < n, hR (k + 1) ≤ hE k) :
    ∀ i ≤ n, ∀ j < i, hR i < hR j := by
  intro i
  induction i with
  | zero => intro _ j hj; exact absurd hj (Nat.not_lt_zero j)
  | succ i ih =>
    intro hi j hj
    have hstep : hR (i + 1) < hR i :=
      lt_of_le_of_lt (hrestart i (by omega)) (hesc i (by omega))
    rcases Nat.lt_succ_iff_lt_or_eq.mp hj with hji | rfl
    · exact lt_trans hstep (ih (by omega) j hji)
    · exact hstep

/-! ## S8 (R4): the SOC acceptance statements, finite scale, along arcs

Faithfulness item 3 — SUPERSEDED by `Nonsmooth/SocArmijo` (reviewed 2026-12-14): as stated, `q` and
`R` are FREE reals, so each `hrem`/`hgap` pair is equivalent to its conclusion (take `R = 0` and
solve for `q`) — these three theorems are BOOKKEEPING, not a second-order acceptance result,
and no theorem here uses the arc's extra power. H-MODEL's slope `−Δ` is not the code's model:
`pred_df = −(g·p + ½·pᵀHp)` (`sqp_solver.cpp:1217-1225`, used at `:11415-11416` and,
unchanged, at `:11667`). The conclusions are the Armijo / Eq. (12) CONJUNCTS only: acceptance
also needs `h_new ≤ width` (Eq. (8), `funnel.cpp:63`) and the switching branch (Eq. (10),
`funnel.cpp:86`), and in full-step mode (`funnel.cpp:58`) nothing here applies. The
substantive replacement — `q` tied to `∇²φ` with `R` derived from a named Lipschitz-Hessian
constant, the code's `Δ` with the model gap explicit, and Powell's Maratos problem — is PROVED
in `Nonsmooth/SocArmijo` (statements: `notes/nonsmooth-file4-statements.md` §S8-R). -/

/-- **SOC f-type Armijo CONJUNCT at the shipped σ** (KLV Eq. (11), on the objective `f`
alone, `kFunnelSigma = 1e-4`, funnel.h:98, tested at `funnel.cpp:90`), finite scale along the
arc (R4): with H-MODEL (`p = -Δ` and the `t·Δ` model decrease in the conclusion), H-REM2
(`hrem`: the arc remainder realized to `R·t²` at the JUDGED `t`), the Armijo inequality
follows from the coefficient bound `(q/2 + R)·t ≤ (1 − σ)·Δ`. BOOKKEEPING as stated (`q`, `R`
free; see the section note); H-MODEL is not the code's `pred_df`. -/
theorem soc_arc_armijo {E : Type*} [NormedAddCommGroup E] [NormedSpace ℝ E]
    {φ : E → ℝ} {x d w : E} {q Δ R t : ℝ} (ht : 0 < t)
    (hrem : |φ (arcPath x d w t) - φ x - t * (-Δ) - t ^ 2 / 2 * q| ≤ R * t ^ 2)
    (hgap : (q / 2 + R) * t ≤ (1 - sigmaArmijo) * Δ) :
    sigmaArmijo * (t * Δ) ≤ φ x - φ (arcPath x d w t) := by
  have h1 := (abs_le.mp hrem).2
  nlinarith [mul_le_mul_of_nonneg_right hgap ht.le]

/-- The full step `t = 1` (the judged SOC trial, `sqp_solver.cpp:11652,11671`). Armijo
conjunct only; BOOKKEEPING as stated (see the section note). -/
theorem soc_full_step_armijo {E : Type*} [NormedAddCommGroup E] [NormedSpace ℝ E]
    {φ : E → ℝ} {x d w : E} {q Δ R : ℝ}
    (hrem : |φ (arcPath x d w 1) - φ x + Δ - q / 2| ≤ R)
    (hgap : q / 2 + R ≤ (1 - sigmaArmijo) * Δ) :
    sigmaArmijo * Δ ≤ φ x - φ (arcPath x d w 1) := by
  have h1 : |φ (arcPath x d w 1) - φ x - 1 * (-Δ) - 1 ^ 2 / 2 * q| ≤ R * 1 ^ 2 := by
    have he : φ (arcPath x d w 1) - φ x - 1 * (-Δ) - 1 ^ 2 / 2 * q
        = φ (arcPath x d w 1) - φ x + Δ - q / 2 := by ring
    rw [he, one_pow, mul_one]
    exact hrem
  have h2 : (q / 2 + R) * 1 ≤ (1 - sigmaArmijo) * Δ := by rw [mul_one]; exact hgap
  have h := soc_arc_armijo one_pos h1 h2
  rwa [one_mul] at h

/-- **SOC funnel ceiling at the shipped β** (KLV Eq. (12), `kFunnelBeta = 0.99`,
funnel.h:110), finite scale along the arc (R4): the strict-interior bound on the
second-order model plus H-REM2 keeps the trial inside the funnel. The Eq. (12) conjunct
only (`funnel.cpp:98`, h-type branch); BOOKKEEPING as stated (`q`, `R` free; see the
section note). -/
theorem soc_arc_funnel {E : Type*} [NormedAddCommGroup E] [NormedSpace ℝ E]
    {h : E → ℝ} {x d w : E} {p q R t τ : ℝ}
    (hrem : |h (arcPath x d w t) - h x - t * p - t ^ 2 / 2 * q| ≤ R * t ^ 2)
    (hgap : h x + t * p + t ^ 2 / 2 * q + R * t ^ 2 < betaFunnel * τ) :
    h (arcPath x d w t) < betaFunnel * τ := by
  have h1 := (abs_le.mp hrem).2
  linarith

/-! ### The arc-coefficient example (renamed from `maratos_*`, review item 3)

CLASS: RULE-LEVEL (about the one-variable expansion and S8's coefficient bound only; no
solver path). This is an arc-vs-ray COEFFICIENT illustration, NOT the Maratos effect: the
function is unconstrained, so the shipped SOC (`soc.h:41-48`, which shifts only constraint
rows) would produce `s = 0`, and the exact-Hessian model decrease at `d = (1,0)` is
`-(-1 + ½·4) = -1 < 0`, so `Δ = 1` is not this function's model decrease.

`φ(y) = -y₁ + 2y₁² + y₂` at `x = 0`, `d = (1,0)`, `Δ = 1`, `R = 0`: along the ray the
second coefficient is `4` and `4/2 > (1 − σ)·1` — the bound FAILS; along the arc
`w = (0,-8)` (the `∇φ·w` term of the arc coefficient) it is `-4` and `-4/2 ≤ (1 − σ)·1` —
the bound HOLDS. What it shows: the arc's second coefficient carries `∇φ·w`, which no
`w = 0` predicate can express. Powell's classical Maratos problem, the replacement example,
is proved in `Nonsmooth/SocArmijo` (`powell_full_step_fails`, `powell_soc_passes`). -/

/-- The witness, ray side: exact expansion `(-1, 4)` along `w = 0`. CLASS: RULE-LEVEL. -/
theorem arc_coefficient_example_ray :
    HasArcExpansionAt (fun y : ℝ × ℝ => -y.1 + 2 * y.1 ^ 2 + y.2)
      ((0 : ℝ), (0 : ℝ)) (1, 0) 0 (-1) 4 := by
  have harc : ∀ t : ℝ,
      arcPath ((0 : ℝ), (0 : ℝ)) ((1 : ℝ), (0 : ℝ)) (0 : ℝ × ℝ) t = (t, 0) := by
    intro t
    simp [arcPath, Prod.smul_mk, smul_eq_mul]
  have hpoly := hasRightExpansionAt_poly 0 (-1) 4
  refine HasRightExpansionAt.congr_fun hpoly fun t => ?_
  show (fun y : ℝ × ℝ => -y.1 + 2 * y.1 ^ 2 + y.2)
      (arcPath ((0 : ℝ), (0 : ℝ)) ((1 : ℝ), (0 : ℝ)) (0 : ℝ × ℝ) t)
      = 0 + -1 * t + 4 / 2 * t ^ 2
  rw [harc t]
  show -t + 2 * t ^ 2 + 0 = 0 + -1 * t + 4 / 2 * t ^ 2
  ring

/-- The witness, corrected-arc side: exact expansion `(-1, -4)` along `w = (0, -8)` —
`q_arc = dᵀ∇²φ d + ∇φ·w = 4 + (-8) = -4`. CLASS: RULE-LEVEL. -/
theorem arc_coefficient_example_arc :
    HasArcExpansionAt (fun y : ℝ × ℝ => -y.1 + 2 * y.1 ^ 2 + y.2)
      ((0 : ℝ), (0 : ℝ)) (1, 0) (0, -8) (-1) (-4) := by
  have harc : ∀ t : ℝ,
      arcPath ((0 : ℝ), (0 : ℝ)) ((1 : ℝ), (0 : ℝ)) ((0 : ℝ), (-8 : ℝ)) t
        = (t, t ^ 2 / 2 * (-8)) := by
    intro t
    simp [arcPath, Prod.smul_mk, smul_eq_mul]
  have hpoly := hasRightExpansionAt_poly 0 (-1) (-4)
  refine HasRightExpansionAt.congr_fun hpoly fun t => ?_
  show (fun y : ℝ × ℝ => -y.1 + 2 * y.1 ^ 2 + y.2)
      (arcPath ((0 : ℝ), (0 : ℝ)) ((1 : ℝ), (0 : ℝ)) ((0 : ℝ), (-8 : ℝ)) t)
      = 0 + -1 * t + -4 / 2 * t ^ 2
  rw [harc t]
  show -t + 2 * t ^ 2 + t ^ 2 / 2 * (-8) = 0 + -1 * t + -4 / 2 * t ^ 2
  ring

/-- The bound gap at `Δ = 1`, `R = 0`, `t = 1`: the ray coefficient fails `S8`'s hypothesis,
the arc's satisfies it. CLASS: RULE-LEVEL. -/
theorem arc_coefficient_example_bound_gap :
    ¬(((4 : ℝ) / 2 + 0) * 1 ≤ (1 - sigmaArmijo) * 1)
      ∧ (((-4 : ℝ) / 2 + 0) * 1 ≤ (1 - sigmaArmijo) * 1) := by
  constructor <;> norm_num [sigmaArmijo]

/-! ### First-order consistency lemmas (labelled; NO second-order content)

R4's resolution: the eventual forms say only that a strict first-order model decrease is
eventually accepted — true along the PLAIN RAY too, for ANY second coefficient (`q` does not
appear in the hypotheses). They are kept as consistency checks, nothing more; they carry no
Maratos content (and, per review item 3, neither do the finite-scale statements above as
currently stated). Armijo / funnel CONJUNCTS only, as in the section note. -/

/-- First-order consistency of the f-type Armijo test (KLV Eq. (11) on `f` alone; no
second-order content). -/
theorem soc_arc_armijo_first_order {E : Type*} [NormedAddCommGroup E] [NormedSpace ℝ E]
    {φ : E → ℝ} {x d w : E} {p q Δ : ℝ}
    (hφ : HasArcExpansionAt φ x d w p q) (hp : p = -Δ) (hΔ : 0 < Δ) :
    ∀ᶠ t in 𝓝[>] (0 : ℝ), sigmaArmijo * (t * Δ) ≤ φ x - φ (arcPath x d w t) := by
  have hψ : HasRightExpansionAt (fun t => φ (arcPath x d w t)) p q := hφ
  have hpoly := hasRightExpansionAt_poly (φ x) (-(sigmaArmijo * Δ)) 0
  have hχ := hpoly.sub hψ
  have hχ0 : (fun t => (φ x + -(sigmaArmijo * Δ) * t + 0 / 2 * t ^ 2)
      - φ (arcPath x d w t)) 0 = 0 := by
    simp
  have hslope : (0 : ℝ) < -(sigmaArmijo * Δ) - p := by
    rw [hp]
    have h1 : sigmaArmijo = 1 / 10000 := rfl
    nlinarith
  filter_upwards [hχ.eventually_pos_of_slope_pos hχ0 hslope] with t ht
  nlinarith [ht]

/-- First-order (indeed zeroth-order) consistency of the funnel ceiling: a strict-interior
start stays inside on a right-neighbourhood (no second-order content). -/
theorem soc_arc_funnel_first_order {E : Type*} [NormedAddCommGroup E] [NormedSpace ℝ E]
    {h : E → ℝ} {x d w : E} {p q τ : ℝ}
    (hh : HasArcExpansionAt h x d w p q) (hτ : h x < betaFunnel * τ) :
    ∀ᶠ t in 𝓝[>] (0 : ℝ), h (arcPath x d w t) < betaFunnel * τ := by
  have hψ : HasRightExpansionAt (fun t => h (arcPath x d w t)) p q := hh
  have h0 : (fun t => h (arcPath x d w t)) 0 = h x := by
    show h (arcPath x d w 0) = h x
    rw [arcPath_zero]
  have hopen : ∀ᶠ y in 𝓝 ((fun t => h (arcPath x d w t)) 0), y < betaFunnel * τ := by
    rw [h0]
    exact (isOpen_lt continuous_id continuous_const).eventually_mem hτ
  exact hψ.tendsto.eventually hopen

end Nonsmooth

end GlobalizationProofs
