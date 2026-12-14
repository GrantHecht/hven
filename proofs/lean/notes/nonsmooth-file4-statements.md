# Nonsmooth-composite module, file 4 (CompositeArmijo): shipped-constant statements, FOR REVIEW

2026-12-14. STATEMENTS ONLY, per the module approval's condition 5: the repository stays
sorry-free, so file 4's Lean is not committed this lifetime — the exact signatures are here
for review, one section per statement. Every constant is anchored to its code source at
`m8-api-round` @ f651ed1f8 (the anchored files are byte-identical at this branch's HEAD;
verified by `git diff f651ed1f8 HEAD`). Named hypotheses are listed per statement; nothing
below claims uniformity in a direction or an arc — any statement that needs a scaling-family
property introduces it as a NAMED hypothesis (condition 4).

All signatures live in `namespace GlobalizationProofs.Nonsmooth`, over the committed
predicates `HasRightExpansionAt` / `HasArcExpansionAt` / `arcPath`
(`GlobalizationProofs/Nonsmooth/OneSided.lean`). Annotations follow the owner's rule:
**[provable]** = closes from the committed module plus elementary algebra; **[named-empirical]**
= a hypothesis the code checks at runtime (probes) or that is supplied by the model contract,
carried as a hypothesis, never asserted.

Shipped constants used below, verified against the headers:

| Lean name (proposed) | value | source @ f651ed1f8 |
|---|---|---|
| `kFunnelSigmaLean` | `1e-4` | `include/hven/detail/sqp/globalization/funnel.h:98` (KLV Eq. (11) Armijo fraction) |
| `kFunnelBetaLean` | `0.99` | `funnel.h:110` (KLV Eq. (12) margin) |
| `kFunnelDeltaLean` | `0.999` | `funnel.h:95` (KLV Eq. (10) switching coefficient) |
| `kRemainderFactorLean` | `16` | `include/hven/detail/sqp/globalization/second_order_certificate.h:107` (`kSecondOrderRemainderFactor`) |
| `kCompositeRelLean` | `1e-6` | `second_order_certificate.h:87` (`kSecondOrderCompositeRel`) |
| `kProbeRadiusRelLean` | `1e-1` | `second_order_certificate.h:106` (`kSecondOrderProbeRadiusRel`) |
| `kEscapeArmijoLean` | `1e-4` | `src/sqp/globalization/second_order_certificate.cpp:45` (`kEscapeArmijo`) |
| `kEscapeDoublingsLean` | `40` | `second_order_certificate.cpp:46` |
| `kMaxEscapesLean` | `3` | `include/hven/sqp/sqp_options.h:565` (`max_restoration_escapes`, ruling C783) |

## S0. Finite-sum rule (prerequisite lemma, goes into OneSided.lean when file 4 lands)

The composite `h = Σ_E |cE_k| + Σ_I max(cI_k, 0)` needs sums of expansions; `add` gives it by
`Finset.sum_induction`. **[provable]**

```lean
theorem hasRightExpansionAt_sum {ι : Type*} (s : Finset ι)
    {g : ι → ℝ → ℝ} {p q : ι → ℝ}
    (hexp : ∀ i ∈ s, HasRightExpansionAt (g i) (p i) (q i)) :
    HasRightExpansionAt (fun t => ∑ i ∈ s, g i t) (∑ i ∈ s, p i) (∑ i ∈ s, q i)
```

Named hypotheses: none beyond the per-row expansions.

## S1. The composite h along one arc: value, slope, and the certificate's h″ formula

The certificate's composite second directional derivative
(`second_order_certificate.h:19-24`):

    h''(x; d) = Σ_viol σ_k q_k + Σ_{kink E, a·d = 0} |q_k| + Σ_{kink E, a·d ≠ 0} sign(a·d) q_k
                + Σ_{kink I, b·d = 0} max(0, q_k) + Σ_{kink I, b·d > 0} q_k

is exactly what files 2–3 assemble, row by row, from per-row one-sided expansions along the
(fixed) arc. Stated over `Fin me`/`Fin mi` with the row classification carried by the row
VALUES at `t = 0` (the certificate's "exact kink/violated classification" hypothesis becomes
these `if`s being decided by the true values — H-CLASS below). **[provable]** from
`hasRightExpansionAt_sum` + `abs_of_ne_zero`/`abs_of_root`/`abs_of_root_degenerate` +
`posPart_of_*`.

```lean
theorem composite_h_arc_expansion {me mi : ℕ}
    {cE : Fin me → ℝ → ℝ} {cI : Fin mi → ℝ → ℝ}
    {aE qE : Fin me → ℝ} {bI qI : Fin mi → ℝ}
    (hE : ∀ k, HasRightExpansionAt (cE k) (aE k) (qE k))
    (hI : ∀ k, HasRightExpansionAt (cI k) (bI k) (qI k)) :
    HasRightExpansionAt
      (fun t => (∑ k, |cE k t|) + ∑ k, max (cI k t) 0)
      ((∑ k, if cE k 0 = 0 then |aE k| else Real.sign (cE k 0) * aE k)
        + ∑ k, if 0 < cI k 0 then bI k
               else if cI k 0 = 0 then max (bI k) 0 else 0)
      ((∑ k, if cE k 0 = 0 then
               (if aE k = 0 then |qE k| else Real.sign (aE k) * qE k)
             else Real.sign (cE k 0) * qE k)
        + ∑ k, if 0 < cI k 0 then qI k
               else if cI k 0 = 0 then
                 (if 0 < bI k then qI k else if bI k = 0 then max (qI k) 0 else 0)
               else 0)
```

Named hypotheses:
- **H-ROWS** (`hE`, `hI`): each row has a one-sided expansion along THE ONE fixed arc. For C²
  rows this is `ContDiffAt.hasRightExpansionAt` applied to `t ↦ c_k(arcPath x d w t)` — the
  chain rule producing `(∇c_k·d, dᵀ∇²c_k d + ∇c_k·w)` is the model contract's, outside this
  module (condition 6). At `w = 0` the `q`-coefficients are the certificate's
  `q_k = dᵀ∇²c_k d` (`second_order_certificate.h:24`).
- **H-CLASS** (implicit in the `if`s): rows are classified by their TRUE values at the point —
  the certificate's "exact kink/violated classification" (menu §10 SR-5 hypotheses). The
  shipped code classifies with tolerance `feas_tol` (`second_order_certificate.h:143`); the
  tolerance gap is disclosed, not modeled. [named-empirical]
- The `aE k = 0` / `bI k = 0` branches are the certificate's cone-membership reads
  (`a·d = 0` to `kSecondOrderConeTol = 1e-9`, `second_order_certificate.h:84`); exact zero
  here, tolerance in code — same disclosure.

Note the slope coefficient: at a critical direction (S2's hypothesis) the slope sum is `0`;
the statement does not assume criticality, it computes the slope too.

## S2. REFUTE soundness (strat Q6, pointwise): negative composite curvature on a critical
direction gives a strictly lower h in every right-neighbourhood

`second_order_certificate.h:26-28` ("h''(x; d) < 0 on a critical d PROVES x is not a local
minimizer"), refutation gate `cr.h2 < -cr.thr` with
`thr = kSecondOrderCompositeRel·Σ|q_k| + err` (`second_order_certificate.cpp:676,763`).
Straight line: `w = 0` (`hasArcExpansionAt_ray_iff`). **[provable]** — one application of the
sign lemma to `-h`.

```lean
theorem refute_sound {h : ℝ → ℝ} {q : ℝ}
    (hexp : HasRightExpansionAt h 0 q) (hq : q < 0) :
    ∀ᶠ t in 𝓝[>] (0 : ℝ), h t < h 0
```

Named hypotheses:
- **H-CRIT** (the `0` slope slot): `h′(x; d) = 0` — the critical-direction hypothesis, i.e.
  S1's slope sum vanishes. Supplied by the caller (the certificate generates candidates on
  the critical cone, `second_order_certificate.h:34-44`).
- **H-NEG** (`hq`): the composite curvature is negative. The shipped gate asserts the
  STRICTER `q < -(kCompositeRelLean·Σ|q_k| + err)` — so the shipped REFUTE implies H-NEG
  whenever the curvature reading is exact (exact-Hessian mode); differenced mode claims
  nothing here, exactly as the header says (`second_order_certificate.h:29-33`).
  [named-empirical in differenced mode; provable premise in exact mode]

## S3. The probe step t₁ dominates the remainder model (shipped C = 16)

`t1 = (C·eps1 + sqrt(C²·eps1² + 2·C·κ·e0)) / κ` with `C = kSecondOrderRemainderFactor = 16`
(`second_order_certificate.cpp:695-698`; `eps1`/`e0` built at `:677-678`): t₁ is the positive
root of `κ/2·t² = C·(e0 + eps1·t)`, so beyond it the predicted decrease dominates the stated
remainder by the factor C. Pure algebra. **[provable]**

```lean
theorem probe_step_dominates {κ e0 e1 t : ℝ}
    (hκ : 0 < κ) (he0 : 0 ≤ e0) (he1 : 0 ≤ e1)
    (ht : (16 * e1 + Real.sqrt ((16 * e1) ^ 2 + 2 * 16 * κ * e0)) / κ ≤ t) :
    16 * (e0 + e1 * t) ≤ κ / 2 * t ^ 2
```

Named hypotheses: none (the remainder MODEL `R(t) = e0 + eps1·t` is the code's own stated
noise budget; whether the true evaluation noise fits it is what the probes check —
[named-empirical], carried in S4).

## S4. Exact-mode probe soundness: a true second-order decrease beats the noise budget

The exact-mode probe test `h0 - h(t) > e0 + t·eps1` (`second_order_certificate.cpp:706-708`)
at the three scales `4t₁, 2t₁, t₁`, all within
`radius = min(kProbeRadiusRelLean·(1+‖x‖∞), t_box)` (`:699-702`). **[provable]** given H-REM.

```lean
theorem probe_confirms {h : ℝ → ℝ} {κ e0 e1 t : ℝ}
    (hκ : 0 < κ) (ht : 0 < t) (he0 : 0 ≤ e0) (he1 : 0 ≤ e1)
    (hdrop : h t - h 0 ≤ -(κ / 2) * t ^ 2 + κ / 4 * t ^ 2)
    (hdom : 16 * (e0 + e1 * t) ≤ κ / 2 * t ^ 2) :
    e0 + e1 * t < h 0 - h t
```

Named hypotheses:
- **H-REM** (`hdrop`): at the probe scale `t`, the expansion's `o(t²)` remainder is at most
  `(κ/4)·t²`. This is a PER-ARC smallness realization — `HasRightExpansionAt h 0 q` with
  `q ≤ -κ` guarantees it for all SUFFICIENTLY small `t` (`hasRightExpansionAt_iff` with
  `ε = κ/4`), but whether the shipped `t₁` is already in that range is exactly what the three
  shrinking probes verify empirically. The hypothesis is named, never asserted.
  [named-empirical]
- `hdom`: S3's conclusion at the probe step.

Eventual form (no H-REM, the module's own guarantee that probes at small enough scales
succeed): **[provable]**

```lean
theorem probe_confirms_eventually {h : ℝ → ℝ} {q κ e0 e1 : ℝ}
    (hexp : HasRightExpansionAt h 0 q) (hκ : 0 < κ) (hqκ : q ≤ -κ)
    (he0 : e0 = 0) (he1 : 0 ≤ e1) :
    ∀ᶠ t in 𝓝[>] (0 : ℝ), 16 * (e0 + e1 * t) ≤ κ / 2 * t ^ 2 → e0 + e1 * t < h 0 - h t
```

(`e0 = 0` names the zero-offset idealization: with a fixed offset `e0 > 0` no `t → 0⁺`
statement can hold — the code handles this by REQUIRING `4t₁ ≤ radius`, i.e. refusing the
refutation when the noise floor is too high for the local radius,
`second_order_certificate.cpp:700-702`. That refusal is the honest reading and is why the
eventual form carries `e0 = 0` as a named hypothesis rather than silently dropping `e0`.)

## S5. Escape-Armijo decrease is eventually realized (shipped σ_esc = 1e-4)

The escape search's acceptance `h0 - h(y) ≥ kEscapeArmijo · 0.5·κ·t²`
(`second_order_certificate.cpp:732`, `kEscapeArmijo = 1e-4` at `:45`; capped at
`kEscapeDoublings = 40` doublings `:46` inside `kEscapeCapRel·(1+‖x‖∞)` `:47`). The module
guarantees the test is satisfiable at all small scales on a genuinely negative-curvature
ray. **[provable]**

```lean
theorem escape_armijo_eventually {h : ℝ → ℝ} {q κ : ℝ}
    (hexp : HasRightExpansionAt h 0 q) (hκ : 0 < κ) (hqκ : q ≤ -κ) :
    ∀ᶠ t in 𝓝[>] (0 : ℝ), (1 / 10 ^ 4) * (κ / 2) * t ^ 2 ≤ h 0 - h t
```

Named hypotheses: H-CRIT and H-NEG as in S2 (through `hexp`'s `0` slope and `hqκ`). The
escape POINT the code commits additionally satisfies the strict guard `h_best < h0`
(`second_order_certificate.cpp:737-740`) — a checked runtime fact, no hypothesis needed.

## S6. PASS implication (strat Q7): the single-multiplier quadratic form lies below the
composite curvature, per direction

`second_order_certificate.h:34-44`: `H = Σ_k m_k ∇²c_k`, `m` the stationary multiplier
(selectors on violated rows, the phase's prices on kink rows), and `dᵀHd ≤ h''(x; d)` for
every critical `d` — so `dᵀHd ≥ -tol` on the cone implies the second-order necessary
condition in the max-over-multipliers sense. Per direction this is a finite-sum inequality
over the row classes; with S1's `q`-formula it is pure algebra. **[provable]**

```lean
theorem pass_quadratic_le_composite {me mi : ℕ}
    {cE0 aE qE mE : Fin me → ℝ} {cI0 bI qI mI : Fin mi → ℝ}
    -- multiplier classes (H-MULT):
    (hmE_viol : ∀ k, cE0 k ≠ 0 → mE k = Real.sign (cE0 k))
    (hmE_kink_sign : ∀ k, cE0 k = 0 → aE k ≠ 0 → mE k = Real.sign (aE k))
    (hmE_kink : ∀ k, cE0 k = 0 → aE k = 0 → |mE k| ≤ 1)
    (hmI_viol : ∀ k, 0 < cI0 k → mI k = 1)
    (hmI_sat : ∀ k, cI0 k < 0 → mI k = 0)
    (hmI_kink_pos : ∀ k, cI0 k = 0 → 0 < bI k → mI k = 1)
    (hmI_kink_neg : ∀ k, cI0 k = 0 → bI k < 0 → mI k = 0)
    (hmI_kink : ∀ k, cI0 k = 0 → bI k = 0 → 0 ≤ mI k ∧ mI k ≤ 1) :
    (∑ k, mE k * qE k) + (∑ k, mI k * qI k)
      ≤ ((∑ k, if cE0 k = 0 then
                 (if aE k = 0 then |qE k| else Real.sign (aE k) * qE k)
               else Real.sign (cE0 k) * qE k)
          + ∑ k, if 0 < cI0 k then qI k
                 else if cI0 k = 0 then
                   (if 0 < bI k then qI k else if bI k = 0 then max (qI k) 0 else 0)
                 else 0)
```

Named hypotheses:
- **H-MULT**: the multiplier's class structure — equalities on determined rows, the ℓ1 box
  `|m| ≤ 1` (E) / `[0,1]` (I) on genuinely degenerate kink rows. This is the restoration
  phase's stationary multiplier as the certificate consumes it
  (`second_order_certificate.h:35-39`, gross-inconsistency refusal
  `kSecondOrderMultiplierGross` at `:110` — the code's check that H-MULT holds to tolerance
  is [named-empirical]; the inequality given H-MULT is provable).
- The per-row content: `m·q ≤ |q|` for `|m| ≤ 1`; `m·q ≤ max(q, 0)` for `m ∈ [0, 1]`;
  equality on every determined row.
- **Determined-sign rows**: on kink-E rows with `a·d ≠ 0` and kink-I rows with `b·d > 0`, the
  hypothesis that the phase's price matches the activity sign is PART of H-MULT (stationarity
  of the ℓ1 subdifferential selection); where it fails the code refuses
  (`kMultiplierInconsistent`, `second_order_certificate.h:123`).
- **V3-7 (dim C = 0)**: the cone-`{0}` vacuity ruling needs no Lean statement beyond
  `d = 0 → dᵀHd = 0 = h''`; it is a first-order fact and is recorded here as out of scope.

## S7. The escape budget terminates (shipped budget 3, ruling C783)

`max_restoration_escapes = 3` (`sqp_options.h:565`; doc block `:546-564`): per restoration
entry at most 3 escapes, each from a strictly lower-violation point (the S5/S2 guards); with
`max_restoration_entries = 10` (`sqp_options.h:544`) the solve's escapes are bounded by the
product. Counter-machine shape, like IC-1(a). **[provable]**

```lean
theorem escape_budget_le {esc : ℕ → ℕ}
    (h0 : esc 0 = 0)
    (hstep : ∀ k, esc (k + 1) = esc k ∨ (esc (k + 1) = esc k + 1 ∧ esc k < 3)) :
    ∀ k, esc k ≤ 3

theorem escape_h_strict_chain {hval : ℕ → ℝ} {n : ℕ}
    (hdec : ∀ k < n, hval (k + 1) < hval k) :
    ∀ i ≤ n, ∀ j < i, hval i < hval j
```

Named hypotheses: the event structure — `hstep` is the shipped guard ("Once an entry has
escaped this many times a further refuted point ends the solve kInfeasible UNCERTIFIED",
`sqp_options.h:560-562`); `hdec` is the per-escape strict decrease
(`second_order_certificate.cpp:737-740` plus the phase restart from `x_escape`).

## S8. The SOC acceptance statements — the ARC statements (why condition 1 forced arcs)

The SQP SOC trial is `x_soc = x + d_soc` (`src/sqp/sqp_solver.cpp:11652`), `d_soc = p + s`
with `s` the shifted-QP correction built from the quadratic residual
`c(x+p) − c(x) − Jp` (`include/hven/detail/sqp/globalization/soc.h:41-48`); acceptance
re-judges `(f, h)` at `x_soc` against the UNCHANGED model decrease
(`sqp_solver.cpp:11667`, judged at `:11671`). The scaling family of such trials is the
parabolic arc `arcPath x d w` with `w` carrying the correction — no ray through `x`
represents it (decision note `notes/nonsmooth-arc-decision.md`). Statements are per-arc;
the only family-level ingredient is the model's linear scaling, NAMED (H-MODEL).

**S8a — f-side (the composite Armijo at the shipped σ = 1e-4, KLV Eq. (11),
`funnel.h:98`).** **[provable]**

```lean
theorem soc_arc_armijo_eventually {E : Type*} [NormedAddCommGroup E] [NormedSpace ℝ E]
    {φ : E → ℝ} {x d w : E} {p q Δ : ℝ}
    (hφ : HasArcExpansionAt φ x d w p q)
    (hp : p = -Δ) (hΔ : 0 < Δ)
    (hq : q < 2 * (1 - 1 / 10 ^ 4) * Δ) :
    ∀ᶠ t in 𝓝[>] (0 : ℝ),
      (1 / 10 ^ 4) * (t * Δ) ≤ φ x - φ (arcPath x d w t)
```

Named hypotheses:
- **H-MODEL** (`hp`, and the `t·Δ` right-hand side): along the arc family the model decrease
  scales as `t·Δ` with `Δ = pred_df > 0` at the full step — the first-order exactness of the
  QP model along its own step, a property of the subproblem contract, not of this module.
  The statement makes it the shape of the conclusion rather than asserting it of the code.
- **H-CURV** (`hq`): the arc's second coefficient is below `2(1−σ)Δ`. THIS is the Maratos
  content, and the reason the predicate had to be arc-first: along the RAY (`w = 0`) the
  coefficient is `dᵀ∇²φ d`, which can exceed the bound and fail Armijo at every scale; the
  SOC's `w` adds `∇φ·w` to `q` (OneSided's arc reading), and the correction is constructed
  to drive exactly that term. Whether the shipped shift achieves H-CURV on a given model is
  the certificate/benchmark side [named-empirical]; given H-CURV the acceptance is provable.

**S8b — h-side (the funnel ceiling at the shipped β = 0.99, KLV Eq. (12),
`funnel.h:110`).** **[provable]** — from `HasRightExpansionAt.tendsto` alone.

```lean
theorem soc_arc_funnel_eventually {E : Type*} [NormedAddCommGroup E] [NormedSpace ℝ E]
    {h : E → ℝ} {x d w : E} {p q τ : ℝ}
    (hh : HasArcExpansionAt h x d w p q)
    (hτ : h x < (99 / 100) * τ) :
    ∀ᶠ t in 𝓝[>] (0 : ℝ), h (arcPath x d w t) < (99 / 100) * τ
```

Named hypotheses: none beyond the arc expansion and the strict-interior start (`hτ`); `h`
here is the composite of S1 assembled along the SOC arc (H-ROWS, H-CLASS as in S1).

**What S8 does NOT state** (disclosed non-claims): that the shipped SOC re-solve's `s`
satisfies H-CURV (that is the engine's benchmark claim, not a theorem of this module); any
uniformity of the eventual thresholds across directions, radii, or iterates (condition 4);
and anything about the IPM SOC loop beyond its trials being rays in corrected directions
(`include/hven/detail/ipm/globalization/soc.h:110-121`), which S2/S5 already cover at
`w = 0`.

## Review asks

1. S1/S6's `if`-classification as the Lean form of "exact classification" — acceptable, or
   should the tolerance gap be modeled (a `feas_tol`-ball hypothesis) now?
2. S4's `e0 = 0` idealization in the eventual form vs. carrying `e0` and stating only the
   `4t₁ ≤ radius`-gated finite-scale form (S4 proper).
3. S8a's H-MODEL shape (`t·Δ` in the conclusion) vs. an explicit `predDf : ℝ → ℝ` function
   hypothesis `predDf t = t·Δ`.
4. Whether `kFunnelSigmaLean`/`kFunnelBetaLean` should be `def`s mirroring
   `FunnelConstantsTwo`'s style rather than inlined rationals (`1/10^4`, `99/100`).
