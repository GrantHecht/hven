# Nonsmooth-composite module, file 4 (CompositeArmijo): shipped-constant statements

2026-12-14. Statement review returned same day: S0/S1/S2/S3/S5/S7 APPROVED AS WRITTEN;
required changes R1–R4 applied below exactly, and the approved proof push is COMMITTED as
`GlobalizationProofs/Nonsmooth/CompositeArmijo.lean` (all statements in this note are now
proved there; signatures below match the committed Lean verbatim). The R1 H-NOISE finding is
in §S4. Every constant is anchored to its code source at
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

Shipped constants (review ask 4 answered YES: defs in `FunnelConstantsTwo`'s style, each
with a checked artifact equality — `sigmaArmijo_eq`, `betaFunnel_eq`, `remainderFactor_eq`,
`sigmaEscape_eq`, `maxEscapes_eq`; no inlined rationals in statements):

| Lean def (committed) | value | source @ f651ed1f8 |
|---|---|---|
| `sigmaArmijo` | `1e-4` | `include/hven/detail/sqp/globalization/funnel.h:98` (KLV Eq. (11) Armijo fraction) |
| `betaFunnel` | `0.99` | `funnel.h:110` (KLV Eq. (12) margin) |
| (prose anchor only — Eq. (10) stays with the funnel modules) | `0.999` | `funnel.h:95` (KLV Eq. (10) switching coefficient) |
| `remainderFactor` | `16` | `include/hven/detail/sqp/globalization/second_order_certificate.h:107` (`kSecondOrderRemainderFactor`) |
| (prose anchor only — the REFUTE gate's relative margin) | `1e-6` | `second_order_certificate.h:87` (`kSecondOrderCompositeRel`) |
| (prose anchor only — the probe radius) | `1e-1` | `second_order_certificate.h:106` (`kSecondOrderProbeRadiusRel`) |
| `sigmaEscape` | `1e-4` | `src/sqp/globalization/second_order_certificate.cpp:45` (`kEscapeArmijo`) |
| (prose anchor only — escape doubling cap) | `40` | `second_order_certificate.cpp:46` |
| `maxEscapes` | `3` | `include/hven/sqp/sqp_options.h:565` (`max_restoration_escapes`, ruling C783) |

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
    (ht : (remainderFactor * e1
        + Real.sqrt ((remainderFactor * e1) ^ 2 + 2 * remainderFactor * κ * e0)) / κ ≤ t) :
    remainderFactor * (e0 + e1 * t) ≤ κ / 2 * t ^ 2
```

Named hypotheses: none (the remainder MODEL `R(t) = e0 + eps1·t` is the code's own stated
noise budget; whether the true evaluation noise fits it is what the probes check —
[named-empirical], carried in S4).

## S4 (R1 applied). Probe soundness AND completeness

**R1 finding (H-NOISE's support in the shipped budget — for the lead).** The code's
`R(t) = e0 + eps1·t` (`second_order_certificate.cpp:677-678`) is a COMPOUND of three roles:
(i) a two-reading floating-point evaluation budget, `8·kEpsD·Σ_active(|c_k(x)| + |∇c_k(x)|·|x|)`
(the `noise` accumulation at `:620`); (ii) the kink offsets `2·|c_k|` (`kink_off`,
`:641-643`) — PREDICTION model error from treating a near-kink row as exactly at the kink,
not reading error; and (iii) the first-order residual `|slope| + 4n·kEpsD·slope_err`
(`eps1`, `:677`) — also prediction-side. Only (i) is a bound on the readings' error, so
H-NOISE as stated below is implied by component (i) alone being a valid two-reading bound,
and holds A FORTIORI with the full budget (components (ii)/(iii) only make the shipped test
stricter). The residual empirical content of H-NOISE is therefore exactly this: **component
(i)'s magnitudes are evaluated at `x` only (`|c_k(x)|`, `|∇c_k(x)|·|x|`), while the second
reading is taken at `x + t·d`; within the probe radius `0.1·(1+‖x‖∞)` this is a
comparability assumption about the row magnitudes, not a theorem.** The budget SUPPORTS
H-NOISE in form; that comparability is its named-empirical core. No papering over: the
statement carries H-NOISE as a hypothesis, never asserts it.

**S4a — probe SOUNDNESS** (the direction the exact-mode REFUTE relies on; the shipped test
is `ĥ(0) − ĥ(t) > e0 + eps1·t` at `second_order_certificate.cpp:706-708`). **[provable —
PROVED]** given H-NOISE.

```lean
theorem probe_sound {h hhat : ℝ → ℝ} {e0 e1 t : ℝ}
    (hnoise : |hhat 0 - h 0| + |hhat t - h t| ≤ e0 + e1 * t)
    (htest : e0 + e1 * t < hhat 0 - hhat t) :
    h t < h 0
```

Named hypotheses:
- **H-NOISE** (`hnoise`): the budget bounds the two readings' total error — see the R1
  finding above for what the shipped budget does and does not guarantee about it.

**S4b — probe COMPLETENESS** (R1 rename of the reviewed `probe_confirms`; unchanged
otherwise). **[provable — PROVED]** given H-REM.

```lean
theorem probe_complete {h : ℝ → ℝ} {κ e0 e1 t : ℝ}
    (hκ : 0 < κ) (ht : 0 < t) (he0 : 0 ≤ e0) (he1 : 0 ≤ e1)
    (hdrop : h t - h 0 ≤ -(κ / 2) * t ^ 2 + κ / 4 * t ^ 2)
    (hdom : remainderFactor * (e0 + e1 * t) ≤ κ / 2 * t ^ 2) :
    e0 + e1 * t < h 0 - h t
```

Named hypotheses:
- **H-REM** (`hdrop`): at the probe scale `t`, the expansion's `o(t²)` remainder is at most
  `(κ/4)·t²` — the per-arc smallness realization the three shrinking probes check
  empirically. [named-empirical]
- `hdom`: S3's conclusion at the probe step.

**R2 applied:** the reviewed `probe_confirms_eventually` was VACUOUS for `e1 > 0` (its
premise `16·e1·t ≤ (κ/2)·t²` fails for all small `t`, so the eventual implication holds
trivially; for `e1 = 0` it reduces to S2). DROPPED. The finite-scale pair above is the whole
of S4; the code's own guard for a noise floor too high for the local radius is the
`4·t₁ ≤ radius` refusal (`second_order_certificate.cpp:700-702`), described here in prose
only.

## S5. Escape-Armijo decrease is eventually realized (shipped σ_esc = 1e-4)

The escape search's acceptance `h0 - h(y) ≥ kEscapeArmijo · 0.5·κ·t²`
(`second_order_certificate.cpp:732`, `kEscapeArmijo = 1e-4` at `:45`; capped at
`kEscapeDoublings = 40` doublings `:46` inside `kEscapeCapRel·(1+‖x‖∞)` `:47`). The module
guarantees the test is satisfiable at all small scales on a genuinely negative-curvature
ray. **[provable]**

```lean
theorem escape_armijo_eventually {h : ℝ → ℝ} {q κ : ℝ}
    (hexp : HasRightExpansionAt h 0 q) (hκ : 0 < κ) (hqκ : q ≤ -κ) :
    ∀ᶠ t in 𝓝[>] (0 : ℝ), sigmaEscape * (κ / 2) * t ^ 2 ≤ h 0 - h t
```

(Approved as written; the inlined rational became the def `sigmaEscape` per review ask 4.)

Named hypotheses: H-CRIT and H-NEG as in S2 (through `hexp`'s `0` slope and `hqκ`). The
escape POINT the code commits additionally satisfies the strict guard `h_best < h0`
(`second_order_certificate.cpp:737-740`) — a checked runtime fact, no hypothesis needed.

## S6 (R3 applied). PASS implication: the determined-sign lemma, then the inequality

**R3 applied:** the reviewed determined-sign clauses (`hmE_kink_sign`, `hmI_kink_pos`,
`hmI_kink_neg`) were consequences, not hypotheses. They are now PROVED as
`multiplier_signs_determined`: subtracting stationarity-along-`d` from criticality gives
`Σ_kinkE (|a_k| − m_k·a_k) + Σ_kinkI (max(b_k,0) − m_k·b_k) = 0` with every term `≥ 0`
(fixed values on violated/satisfied rows make their terms vanish identically; the ℓ1 boxes
make the kink terms nonnegative), hence every term vanishes: `m_k = sign(a_k)` where
`a_k ≠ 0`, `m_k = 1` where `b_k > 0`, `m_k = 0` where `b_k < 0`. The code's
`kMultiplierInconsistent` refusal (`second_order_certificate.h:123`, tolerance
`kSecondOrderMultiplierGross` `:110`) now checks a theorem's CONCLUSION — the right
relationship. **[provable — PROVED]**

```lean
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
      (∀ k, cI0 k = 0 → bI k < 0 → mI k = 0)
```

S6 restated with H-MULT reduced to: fixed values on violated/satisfied rows, the ℓ1 boxes on
kink rows, stationarity along `d` (`hstat`), and criticality (`hcrit`, S1's slope sum `= 0`).
**[provable — PROVED]**

```lean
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
               else 0
```

Named hypotheses (**H-MULT, reduced per R3**): the fixed values on violated/satisfied rows
and the ℓ1 boxes on kink rows (the restoration phase's stationary multiplier structure,
`second_order_certificate.h:35-39`), plus stationarity along `d` and criticality. The
determined signs are no longer assumed anywhere. The code's gross-inconsistency check that
H-MULT holds to tolerance stays [named-empirical].
**V3-7 (dim C = 0)**: unchanged — a first-order fact, recorded as out of scope.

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

## S8 (R4 applied). The SOC acceptance statements — finite scale, along arcs

**R4 applied:** the reviewed eventual forms did not contain what the prose claimed — `hq`
was unused, and eventual Armijo holds along the plain ray for ANY `q` (first-order
domination). The SOC is judged at the FULL step; the Maratos content is a finite-scale
fact. Both statements are now finite-scale with the explicit named remainder **H-REM2**,
and the Maratos content lives in the coefficient-bound hypothesis, witnessed by the
required two-line example below.

The SQP SOC trial is `x_soc = x + d_soc` (`src/sqp/sqp_solver.cpp:11652`), `d_soc = p + s`
with `s` the shifted-QP correction built from the quadratic residual `c(x+p) − c(x) − Jp`
(`include/hven/detail/sqp/globalization/soc.h:41-48`); acceptance re-judges `(f, h)` at
`x_soc` against the UNCHANGED model decrease (`sqp_solver.cpp:11667`, judged at `:11671`).

**S8a — composite Armijo at the shipped σ = 1e-4 (KLV Eq. (11), funnel.h:98), finite
scale.** **[provable — PROVED]**

```lean
theorem soc_arc_armijo {E : Type*} [NormedAddCommGroup E] [NormedSpace ℝ E]
    {φ : E → ℝ} {x d w : E} {q Δ R t : ℝ} (ht : 0 < t)
    (hrem : |φ (arcPath x d w t) - φ x - t * (-Δ) - t ^ 2 / 2 * q| ≤ R * t ^ 2)
    (hgap : (q / 2 + R) * t ≤ (1 - sigmaArmijo) * Δ) :
    sigmaArmijo * (t * Δ) ≤ φ x - φ (arcPath x d w t)
```

with the full-step corollary (`t = 1`, the judged SOC trial):

```lean
theorem soc_full_step_armijo {E : Type*} [NormedAddCommGroup E] [NormedSpace ℝ E]
    {φ : E → ℝ} {x d w : E} {q Δ R : ℝ}
    (hrem : |φ (arcPath x d w 1) - φ x + Δ - q / 2| ≤ R)
    (hgap : q / 2 + R ≤ (1 - sigmaArmijo) * Δ) :
    sigmaArmijo * Δ ≤ φ x - φ (arcPath x d w 1)
```

Named hypotheses:
- **H-MODEL** (`p = -Δ` folded into `hrem`, and the `t·Δ` shape of the conclusion): the
  model decrease scales as `t·Δ` with `Δ = pred_df > 0` at the full step — the subproblem
  contract's first-order exactness along its own step (lead's answer to ask 3: `Δ` is the
  full-step `pred_df`, `t` explicit).
- **H-REM2** (`hrem`): the arc remainder is realized to `R·t²` at the JUDGED `t` — a
  finite-scale, per-arc realization (what `HasArcExpansionAt` guarantees only for small `t`;
  at the judged step it is a hypothesis). [named-empirical at the judged scale]
- **H-CURV** (`hgap`): `(q/2 + R)·t ≤ (1 − σ)·Δ`. THE MARATOS CONTENT LIVES HERE, and it is
  why the predicate is arc-first: along the ray the coefficient is `dᵀ∇²φ d`; the arc's `w`
  adds `∇φ·w`. Whether the shipped shift achieves it on a given model is the engine's
  benchmark claim [named-empirical]; given it, acceptance is proved.

**The two-line example (R4's requirement), committed as `maratos_ray` / `maratos_arc` /
`maratos_bound_gap`:** for `φ(y) = −y₁ + 2y₁² + y₂` at `x = 0`, `d = (1,0)`, `Δ = 1`,
`R = 0`: the ray (`w = 0`) coefficient is `q = 4` and `4/2 > (1 − σ)·1` — the bound FAILS;
the corrected arc `w = (0, −8)` has `q = 4 + ∇φ·w = −4` and `−4/2 ≤ (1 − σ)·1` — the bound
HOLDS. Both expansions are exact (`hasRightExpansionAt_poly`); no `w = 0` predicate can
express the corrected coefficient.

```lean
theorem maratos_ray :
    HasArcExpansionAt (fun y : ℝ × ℝ => -y.1 + 2 * y.1 ^ 2 + y.2)
      ((0 : ℝ), (0 : ℝ)) (1, 0) 0 (-1) 4
theorem maratos_arc :
    HasArcExpansionAt (fun y : ℝ × ℝ => -y.1 + 2 * y.1 ^ 2 + y.2)
      ((0 : ℝ), (0 : ℝ)) (1, 0) (0, -8) (-1) (-4)
theorem maratos_bound_gap :
    ¬(((4 : ℝ) / 2 + 0) * 1 ≤ (1 - sigmaArmijo) * 1)
      ∧ (((-4 : ℝ) / 2 + 0) * 1 ≤ (1 - sigmaArmijo) * 1)
```

**S8b — funnel ceiling at the shipped β = 0.99 (KLV Eq. (12), funnel.h:110), finite
scale.** **[provable — PROVED]**

```lean
theorem soc_arc_funnel {E : Type*} [NormedAddCommGroup E] [NormedSpace ℝ E]
    {h : E → ℝ} {x d w : E} {p q R t τ : ℝ}
    (hrem : |h (arcPath x d w t) - h x - t * p - t ^ 2 / 2 * q| ≤ R * t ^ 2)
    (hgap : h x + t * p + t ^ 2 / 2 * q + R * t ^ 2 < betaFunnel * τ) :
    h (arcPath x d w t) < betaFunnel * τ
```

Named hypotheses: H-REM2 as in S8a; `h` is S1's composite assembled along the SOC arc
(H-ROWS, H-CLASS).

**First-order consistency lemmas (kept per R4's allowance, labelled, `hq` removed — NO
second-order content):** `soc_arc_armijo_first_order` (a strict first-order model decrease
is eventually accepted — true along the plain ray too, for any second coefficient) and
`soc_arc_funnel_first_order` (a strict-interior start stays inside the funnel on a
right-neighbourhood). They are consistency checks only; the Maratos content is exclusively
in the finite-scale statements above.

```lean
theorem soc_arc_armijo_first_order {E : Type*} [NormedAddCommGroup E] [NormedSpace ℝ E]
    {φ : E → ℝ} {x d w : E} {p q Δ : ℝ}
    (hφ : HasArcExpansionAt φ x d w p q) (hp : p = -Δ) (hΔ : 0 < Δ) :
    ∀ᶠ t in 𝓝[>] (0 : ℝ), sigmaArmijo * (t * Δ) ≤ φ x - φ (arcPath x d w t)
theorem soc_arc_funnel_first_order {E : Type*} [NormedAddCommGroup E] [NormedSpace ℝ E]
    {h : E → ℝ} {x d w : E} {p q τ : ℝ}
    (hh : HasArcExpansionAt h x d w p q) (hτ : h x < betaFunnel * τ) :
    ∀ᶠ t in 𝓝[>] (0 : ℝ), h (arcPath x d w t) < betaFunnel * τ
```

**What S8 does NOT state** (disclosed non-claims, unchanged): that the shipped SOC
re-solve's `s` satisfies H-CURV (the engine's benchmark claim, not a theorem of this
module); any uniformity across directions, radii, or iterates (condition 4); and anything
about the IPM SOC loop beyond its trials being rays in corrected directions
(`include/hven/detail/ipm/globalization/soc.h:110-121`), covered at `w = 0`.

## Review asks — RESOLVED (lead, 2026-12-14)

1. Classification `if`s: keep exact; the `feas_tol` tolerance gap stays a disclosed
   non-claim — not modeled in this module.
2. Answered by R2: only the finite-scale S4 pair; the `4t₁ ≤ radius` refusal stays prose.
3. Superseded by R4: `Δ` is the full-step `pred_df`, `t` explicit.
4. YES — constants as defs with checked artifact equalities (done, table above).
