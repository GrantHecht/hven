# Nonsmooth-composite module, file 4 (CompositeArmijo): shipped-constant statements

2026-12-14. Statement review returned same day: S0/S1/S2/S3/S5/S7 APPROVED AS WRITTEN;
required changes R1–R4 applied below exactly, and the approved proof push is COMMITTED as
`GlobalizationProofs/Nonsmooth/CompositeArmijo.lean` (all statements in §S0–§S8 are proved
there; the signatures below match the committed Lean, including the shipped-constant defs
such as `maxEscapes`). The R1 H-NOISE finding is in §S4.

**Faithfulness review @ 6ec655de9 — fix round (2026-12-14).** Items 1, 2, 4 and the smaller
items are applied in the sections below and in the Lean docstrings; two statement changes
(`probe_complete` gains `hnoise` and concludes about the readings; `escape_h_strict_chain`
gains the named H-RESTART over the alternating restored/escape sequence). Item 3 (S8): the
replacement statements of §S8-R were APPROVED (2026-12-14, with decisions: keep the
little-o conjunct, include the H-SOCGAP consistency instance, add the sharpness identity);
they are PROVED in `GlobalizationProofs/Nonsmooth/SocArmijo.lean`.

**Reviewed 2026-12-14** (this note, `CompositeArmijo` and `SocArmijo`): independent review at
6ec655de9; re-review plus first review of SocArmijo at 1cc23f4a2; signed off
2026-12-14. Reviewed means the statements and prose are faithful as scoped, nothing more: it
is not a solver-run convergence claim, and a conditional schema stays conditional.

Every constant is anchored to its code source at
`m8-api-round` @ f651ed1f8 (the anchored files are byte-identical at this branch's HEAD;
verified by `git diff f651ed1f8 HEAD`). Named hypotheses are listed per statement; nothing
below claims uniformity in a direction or an arc — any statement that needs a scaling-family
property introduces it as a NAMED hypothesis (condition 4).

All signatures live in `namespace GlobalizationProofs.Nonsmooth`, over the committed
predicates `HasRightExpansionAt` / `HasArcExpansionAt` / `arcPath`
(`GlobalizationProofs/Nonsmooth/OneSided.lean`). Annotations follow the maintainer's rule:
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
- **H-CRIT** (the `0` slope slot): `h′(x; d) = 0` EXACTLY — the critical-direction
  hypothesis, i.e. S1's slope sum vanishes. Supplied by the caller (the certificate generates
  candidates on the critical cone, `second_order_certificate.h:34-44`).
- **H-NEG** (`hq`): the EXACT composite curvature (exactly classified, H-CLASS) is negative.
- **H-CLASS** (inherited from S1): exact row classification.

**Non-claim (review fix, item 4; tolerance gaps carried, PROCESS rule 7).** The shipped
REFUTE does NOT establish these hypotheses, in either mode. Its gate `cr.h2 < −cr.thr`
(`thr = kSecondOrderCompositeRel·Σ|q_k| + err`, `second_order_certificate.cpp:676,763`)
tests a COMPUTED curvature assembled under `feas_tol` classification (`cpp:431`; H-CLASS not
met) and `kSecondOrderConeTol` face reads (`.h:84`), along a direction whose slope is zero
only to `eps1 = |slope| + 4n·ε·slope_err` (`cpp:677`), on a cone built from a multiplier
stationary only to `1e-3·zscale + stationarity_tol` per free coordinate (`cpp:519`), prices
snapped to interval ends within `1e-6` (`.h:78`), with bound multipliers (`g = J'm`,
`cpp:495-533`) this model does not carry. So H-CRIT holds only approximately and H-NEG is a
statement about a different quantity. What the exact-mode code verifies is a lower `h` at
three probe points within the probe radius (`cpp:693-719`) — S4, not S2. The earlier wording
here ("the shipped gate is stricter", "implies H-NEG whenever the reading is exact") is
withdrawn. Registered code finding (2026-12-14): the exact-mode REFUTE wording ("PROVES x is not a
local minimizer", `.h:26-28`; "the violation decreases locally along a critical direction",
`sqp_solver.cpp:8230-8233`) is stronger than the code verifies.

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

**R1 finding (H-NOISE's support in the shipped budget — recorded as a finding).** The code's
`R(t) = e0 + eps1·t` (`second_order_certificate.cpp:677-678`) is a COMPOUND of three roles:
(i) a two-reading floating-point evaluation budget, `8·kEpsD·Σ_active(|c_k(x)| + |∇c_k(x)|·|x|)`
(the `noise` accumulation at `:619`); (ii) the kink offsets `2·|c_k|` (`kink_off`,
`:641-643`) — PREDICTION model error from treating a near-kink row as exactly at the kink,
not reading error; and (iii) the first-order residual `|slope| + 4n·kEpsD·slope_err`
(`eps1`, `:677`) — also prediction-side. Only (i) is a bound on the readings' error, so
H-NOISE as stated below is implied by component (i) alone being a valid two-reading bound,
and holds A FORTIORI with the full budget (components (ii)/(iii) only make the shipped test
stricter). The residual empirical content of H-NOISE has **TWO named-empirical cores**
(review fix; the earlier "exactly this" named only the second):
1. **Per-row evaluation error.** Component (i) is a valid two-reading bound only if each
   reading of each row is accurate to about `4ε·(|c_k| + |∇c_k|·|x|)` (`8ε` per row covers
   two readings). That is a CONDITIONING assumption on the user's model code (how `c_k` is
   evaluated), not something the certificate checks.
2. **x-only magnitudes.** Component (i)'s magnitudes are evaluated at `x` only
   (`|c_k(x)|`, `|∇c_k(x)|·|x|`), while the second reading is taken at `x + t·d`; within the
   probe radius `0.1·(1+‖x‖∞)` this is a comparability assumption about the row magnitudes,
   not a theorem.

The budget SUPPORTS H-NOISE in form; those two are its named-empirical cores. No papering
over: the statements carry H-NOISE as a hypothesis, never assert it.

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

**S4b — probe COMPLETENESS** (R1 rename of the reviewed `probe_confirms`). **Review fix
(statement change):** the reviewed form concluded about the TRUE `h`, while the code tests
the READINGS (`cpp:707`). Of the two offered fixes — relabel it "true-value completeness",
or add `hnoise` — the latter was chosen: it is two lines of statement and makes the
conclusion the quantity the code reads (PROCESS rule 8), so the S4 pair is symmetric.
Re-proved (`linarith`-level: the true drop `≥ κ/4·t² ≥ 8·B` survives the `≤ B` reading
error with room, `B = e0 + e1·t`). **[provable — PROVED]** given H-REM and H-NOISE.

```lean
theorem probe_complete {h hhat : ℝ → ℝ} {κ e0 e1 t : ℝ}
    (hκ : 0 < κ) (ht : 0 < t) (he0 : 0 ≤ e0) (he1 : 0 ≤ e1)
    (hnoise : |hhat 0 - h 0| + |hhat t - h t| ≤ e0 + e1 * t)
    (hdrop : h t - h 0 ≤ -(κ / 2) * t ^ 2 + κ / 4 * t ^ 2)
    (hdom : remainderFactor * (e0 + e1 * t) ≤ κ / 2 * t ^ 2) :
    e0 + e1 * t < hhat 0 - hhat t
```

Named hypotheses:
- **H-NOISE** (`hnoise`): as in S4a, with the same two named-empirical cores.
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

## S5. Escape-Armijo: a CONSISTENCY fact (shipped σ_esc = 1e-4)

The escape search's acceptance `h0 - h(y) ≥ kEscapeArmijo · 0.5·κ·t²`
(`second_order_certificate.cpp:732`, `kEscapeArmijo = 1e-4` at `:45`; capped at
`kEscapeDoublings = 40` doublings `:46` inside `kEscapeCapRel·(1+‖x‖∞)` `:47`). The module
shows the test is satisfiable at all small scales on a genuinely negative-curvature ray — a
CONSISTENCY fact (review fix, relabelled): the test is not vacuous. It says nothing about
the shipped search, which starts at `4·t₁` and doubles OUTWARD (`cpp:721-737`), stops at the
first failure, evaluates the BOX-CLAMPED point (`cpp:730`), and never visits small scales.
Tolerance gaps as in S2 (H-CRIT/H-NEG approximate for the code's candidate). **[provable]**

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
`a_k ≠ 0`, `m_k = 1` where `b_k > 0`, `m_k = 0` where `b_k < 0`. **[provable — PROVED]**

**Relation to the code (review fix, item 1; the earlier "checks this lemma's CONCLUSION"
is WITHDRAWN, as is the earlier R3 framing).** `kMultiplierInconsistent`
(`second_order_certificate.h:123`) is raised only when `classify()` returns false
(`cpp:1365-1366`), and `classify()`'s only `return false` is the free-coordinate stationarity
test `|g_i| > kSecondOrderMultiplierGross·zscale_i + stationarity_tol` (`cpp:519-520`,
`kSecondOrderMultiplierGross = 1e-3`, `.h:110`). It checks a stationarity PREMISE (an
approximate `hstat`, per free coordinate) to 1e-3 relative. The code IMPOSES the
conclusion by orienting the cone by price (`cpp:446-494`: a kink price at an interval end,
within `kSecondOrderPriceMargin = 1e-6` (`.h:78`), becomes a one-sided weak row; an interior
price a two-sided strong row).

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
determined signs are no longer assumed anywhere.

**Non-claims (review fix, item 4; tolerance gaps carried).** (a) This is a per-direction,
single-multiplier inequality: from a PASS bound `dᵀHd ≥ −tol` it gives the PRIMAL bound
`h''(x; d) ≥ −tol` along that `d`. It is NOT the second-order necessary condition in the
max-over-multipliers sense (`second_order_certificate.h:37-38`), a different (dual)
statement that is not formalized here. (b) The code meets H-MULT only to tolerance: H-CLASS
(`feas_tol` classification, `cpp:431`), face reads to `kSecondOrderConeTol`, `hstat` only to
`1e-3·zscale + stationarity_tol` per free coordinate (`cpp:519`), `hcrit` only to `eps1`
(`cpp:677`), prices snapped at a `1e-6` margin (`.h:78`), and bound multipliers
(`cpp:495-533`) that this model does not carry. [named-empirical]
**V3-7 (dim C = 0)**: unchanged — a first-order fact, recorded as out of scope.

## S7. The escape budget terminates (shipped budget 3, ruling C783)

`max_restoration_escapes = 3` (`sqp_options.h:565`; doc block `:546-564`): per restoration
entry at most 3 escapes, each from a strictly lower-violation point (the S5/S2 guards); with
`max_restoration_entries = 10` (`sqp_options.h:544`) the solve's escapes are bounded by the
product. Counter-machine shape, like IC-1(a). **[provable]**

(Signatures as committed: the shipped budget enters through the def `maxEscapes`, with
`maxEscapes_eq : maxEscapes = 3` — the earlier text here showed an inlined literal `3`.)

```lean
theorem escape_budget_le {esc : ℕ → ℕ}
    (h0 : esc 0 = 0)
    (hstep : ∀ k, esc (k + 1) = esc k ∨ (esc (k + 1) = esc k + 1 ∧ esc k < maxEscapes)) :
    ∀ k, esc k ≤ maxEscapes

theorem escape_h_strict_chain {hR hE : ℕ → ℝ} {n : ℕ}
    (hesc : ∀ k < n, hE k < hR k)
    (hrestart : ∀ k < n, hR (k + 1) ≤ hE k) :
    ∀ i ≤ n, ∀ j < i, hR i < hR j
```

Named hypotheses: the event structure — `hstep` is the shipped guard ("Once an entry has
escaped this many times a further refuted point ends the solve kInfeasible UNCERTIFIED",
`sqp_options.h:560-562`). **Review fix (statement change):** the chain is now indexed over the
ALTERNATING sequence — `hR k` the restored point's `h` at the `k`-th check, `hE k` that
check's escape point's `h`. `hesc` is what the code guarantees, WITHIN one check only (the
guard `h_best < h0`, `second_order_certificate.cpp:738-740`). **H-RESTART** (`hrestart`):
the restarted sub-solve from `x_escape` (`sqp_solver.cpp:8303-8309`) ends no higher than
`h(x_escape)` — NOT shown by the code, carried as a named hypothesis. The reviewed single
`hdec` silently assumed it. Tolerance gap: `h` is the value the code reads (`h_at`).

## S8 (R4 applied). The SOC acceptance statements — finite scale, along arcs

**STATUS (faithfulness review item 3: OVERCLAIM — SUPERSEDED).** The substantive
replacement is PROVED in `Nonsmooth/SocArmijo` (§S8-R; reviewed 2026-12-14). The theorems of this
section stay committed, labelled bookkeeping, for history. As committed, `q` and `R` are
FREE reals, so each `hrem`/`hgap` pair is equivalent to its conclusion (take `R = 0` and
solve for `q`): S8a/S8b are BOOKKEEPING, and no committed theorem uses the arc's extra
power. H-MODEL is false for the code: `pred_df = −(g·p + ½·pᵀHp)`
(`sqp_solver.cpp:1217-1225`), not minus the slope. The conclusions are single CONJUNCTS:
acceptance also needs `h_new ≤ width` (Eq. (8), `funnel.cpp:63`) and the switching branch
(Eq. (10), `funnel.cpp:86`), and nothing applies in full-step mode (`funnel.cpp:58`). The
"composite Armijo" label below was a misnomer: KLV Eq. (11) is on `f` alone
(`funnel.cpp:90`). The former `maratos_*` example is unconstrained (the shipped SOC shift
gives `s = 0`) with a negative exact-Hessian model decrease at `d = (1,0)`; it is renamed
`arc_coefficient_example_*` and kept as an arc-vs-ray coefficient illustration (RULE-LEVEL).
The replacement is §S8-R (proved). The text below is the R4 record, kept for history with
these corrections.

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

**S8a — f-type Armijo CONJUNCT at the shipped σ = 1e-4 (KLV Eq. (11) on `f` alone,
funnel.h:98), finite scale.** **[provable — PROVED; bookkeeping as stated]**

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
  contract's first-order exactness along its own step (answer to ask 3, 2026-12-14: `Δ` is the
  full-step `pred_df`, `t` explicit).
- **H-REM2** (`hrem`): the arc remainder is realized to `R·t²` at the JUDGED `t` — a
  finite-scale, per-arc realization (what `HasArcExpansionAt` guarantees only for small `t`;
  at the judged step it is a hypothesis). [named-empirical at the judged scale]
- **H-CURV** (`hgap`): `(q/2 + R)·t ≤ (1 − σ)·Δ`. THE MARATOS CONTENT LIVES HERE, and it is
  why the predicate is arc-first: along the ray the coefficient is `dᵀ∇²φ d`; the arc's `w`
  adds `∇φ·w`. Whether the shipped shift achieves it on a given model is the engine's
  benchmark claim [named-empirical]; given it, acceptance is proved. **(Withdrawn per the
  STATUS above: with `q`, `R` free this hypothesis is the conclusion restated, and what
  follows is the Armijo conjunct only, not acceptance.)**

**The two-line example (R4's requirement), committed as `arc_coefficient_example_ray` /
`_arc` / `_bound_gap` (renamed from `maratos_*`; an arc-vs-ray COEFFICIENT illustration,
NOT the Maratos effect — see STATUS above; CLASS: RULE-LEVEL):** for `φ(y) = −y₁ + 2y₁² + y₂` at `x = 0`, `d = (1,0)`, `Δ = 1`,
`R = 0`: the ray (`w = 0`) coefficient is `q = 4` and `4/2 > (1 − σ)·1` — the bound FAILS;
the corrected arc `w = (0, −8)` has `q = 4 + ∇φ·w = −4` and `−4/2 ≤ (1 − σ)·1` — the bound
HOLDS. Both expansions are exact (`hasRightExpansionAt_poly`); no `w = 0` predicate can
express the corrected coefficient.

```lean
theorem arc_coefficient_example_ray :
    HasArcExpansionAt (fun y : ℝ × ℝ => -y.1 + 2 * y.1 ^ 2 + y.2)
      ((0 : ℝ), (0 : ℝ)) (1, 0) 0 (-1) 4
theorem arc_coefficient_example_arc :
    HasArcExpansionAt (fun y : ℝ × ℝ => -y.1 + 2 * y.1 ^ 2 + y.2)
      ((0 : ℝ), (0 : ℝ)) (1, 0) (0, -8) (-1) (-4)
theorem arc_coefficient_example_bound_gap :
    ¬(((4 : ℝ) / 2 + 0) * 1 ≤ (1 - sigmaArmijo) * 1)
      ∧ (((-4 : ℝ) / 2 + 0) * 1 ≤ (1 - sigmaArmijo) * 1)
```

**S8b — Eq. (12) CONJUNCT at the shipped β = 0.99 (KLV Eq. (12), funnel.h:110, h-type
branch `funnel.cpp:98`), finite scale.** **[provable — PROVED; bookkeeping as stated]**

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
right-neighbourhood). They are consistency checks only and carry no Maratos content (nor,
per the STATUS above, do the finite-scale statements as committed).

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

## Review asks — RESOLVED (2026-12-14)

1. Classification `if`s: keep exact; the `feas_tol` tolerance gap stays a disclosed
   non-claim — not modeled in this module.
2. Answered by R2: only the finite-scale S4 pair; the `4t₁ ≤ radius` refusal stays prose.
3. Superseded by R4: `Δ` is the full-step `pred_df`, `t` explicit.
4. YES — constants as defs with checked artifact equalities (done, table above).

## S8-R. Replacement S8 statements (faithfulness item 3) — APPROVED, now PROVED (reviewed 2026-12-14)

2026-12-14. These statements were approved with decisions (keep (i)'s little-o conjunct;
include the H-SOCGAP consistency instance, PROCESS rule 5; add the sharpness identity; state
H-SOCGAP as a hypothesis the shipped SOC is not shown to achieve in general; keep `powell_*`
RULE-LEVEL with the idealization list in each docstring; an explicit non-claims line). All
are PROVED in `GlobalizationProofs/Nonsmooth/SocArmijo.lean`, which is **reviewed 2026-12-14**
(provenance and meaning at the top of this note).
The approved signatures below are committed VERBATIM; the additions are listed under
"Proved additions" at the end of this section. Code anchors at f651ed1f8.

**What changes against the committed S8.** (i) `q` is no longer a free real: it is DERIVED
as `φ''(x)(d,d) + φ'(x)(w)` — in Euclidean coordinates `dᵀ∇²φ(x)d + ∇φ(x)·w` — and the
finite-scale remainder is DERIVED from a named Lipschitz-Hessian constant `L`; nothing about
`R` is assumed. (ii) `Δ` is the code's model decrease `−(g·p + ½·H(p,p))` with `H` a named
model Hessian, and the gap `½·(∇²φ(x) − H)(p,p)` appears explicitly. (iii) The conclusion is
the f-type Armijo CONJUNCT only, and says so. (iv) The example is Powell's classical Maratos
problem, with the correction built by the `soc.h:41-48` shift.

### (i) The expansion, with `q` tied to the Hessian and `R` derived

```lean
variable {E : Type*} [NormedAddCommGroup E] [NormedSpace ℝ E]

/-- B(t) = L·r·v² + M·(2t·nd·nw + t²·nw²) + (M + L·r)·r·nw, with r = t·nd + t²/2·nw
(bounds ‖γ(t) − x‖) and v = nd + t·nw (bounds ‖γ'(t)‖). -/
noncomputable def arcRemainderCoeff (M L nd nw t : ℝ) : ℝ :=
  L * (t * nd + t ^ 2 / 2 * nw) * (nd + t * nw) ^ 2
    + M * (2 * t * nd * nw + t ^ 2 * nw ^ 2)
    + (M + L * (t * nd + t ^ 2 / 2 * nw)) * (t * nd + t ^ 2 / 2 * nw) * nw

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
          ≤ arcRemainderCoeff ‖φ'' x‖ L ‖d‖ ‖w‖ t * t ^ 2
```

Hypotheses:
- **H-C2** (`hφ`, `hφ'`): `φ` has derivative `φ'` and `φ'` has derivative `φ''` at every
  point of a convex set `S` (`hS`) containing the arc on `[0, T]` (`harc`). For the SQP
  objective, `φ = f` scaled by `obj_scale` (`sqp_solver.cpp:1189-1191`).
- **H-LIPHESS** (`hL`, `hlip`): `φ''` is center-Lipschitz at `x` on `S`, with the NAMED
  constant `L`. This is weaker than a global Lipschitz Hessian. It is a model-contract
  property, not code-checkable [named-empirical].
- Nothing else. `M = ‖φ''(x)‖` is a value at `x`, not an assumption. The bound on
  `|ψ''(u) − q|` is the three-term split `[φ''(γu) − φ''(x)](v,v)` + `φ''(x)(v,v) − φ''(x)(d,d)`
  + `[φ'(γu) − φ'(x)]w`, the last term by the mean-value inequality on the segment
  `[x, γ(u)] ⊂ S`. Two mean-value passes, on `ψ'` and then on `ψ`, give the `t²` factor.
- Per-arc (condition 4): one fixed `(x, d, w)`.

### (ii)+(iii) The f-type Armijo conjunct at the judged SOC point, with the code's `Δ`

```lean
/-- predicted_decrease, sqp_solver.cpp:1217-1225 -/
noncomputable def modelDecrease (g : E →L[ℝ] ℝ) (H : E →L[ℝ] E →L[ℝ] ℝ) (p : E) : ℝ :=
  -(g p + 1 / 2 * H p p)

theorem arcPath_one_two_smul (x p s : E) : arcPath x p ((2 : ℝ) • s) 1 = x + (p + s)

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
    sigmaArmijo * modelDecrease (φ' x) H p ≤ φ x - φ (x + (p + s))
```

Code reading: `x + (p + s)` is `mj.x_soc = st.x + mj.qs_soc.x` (`sqp_solver.cpp:11652`) with
`s := qs_soc.x − p`. The arc is `(x, p, w = 2s)`, so `½·φ'(x)w = φ'(x)s`. `p` is the rejected
step `qs.x`. `H`/`g` are the QP's `qp.H` and `qp.g = obj_scale·∇f` (`sqp_solver.cpp:1189-1191`),
and `modelDecrease (φ' x) H p` is the `pred_df` computed at `:11415-11416` and reused UNCHANGED
at `:11667`. The conclusion is `actual_df ≥ kFunnelSigma·pred_df` (`funnel.cpp:90`).

Hypotheses: H-C2 and H-LIPHESS as in (i), at `T = 1`; and **H-SOCGAP** (`hgap`), an
inequality checkable given `L` (`B(1)` contains the named-empirical Lipschitz constant `L` of
H-LIPHESS). Its terms are the explicit model gap
`½·(∇²f(x) − H)(p,p)`, the arc term `∇f(x)·s` (THE ARC'S EXTRA POWER: at `s = 0` this is the
ray statement), and the derived remainder `B(1)`.

Docstring disclosures (iii): this is the Armijo CONJUNCT ONLY. Acceptance at the funnel
(`FunnelStrategy::judge`) also needs: finite values (`funnel.cpp:47-51`); `h_new ≤ width`
(Eq. (8), `:63`); and the f-type switching branch `pred_df ≥ δ·h_old²` (Eq. (10), `:86`).
On the h-type branch, Eq. (12) at `:98` decides instead, and this theorem says nothing. In
full-step mode (`:58`) every finite trial is accepted and nothing here applies. Tolerance
gaps (rule 7): `pred_df` comes from the quasi-Newton bridge when one is active
(`sqp_solver.cpp:11415`), a model this `H` must then name. The QP solves are inexact, and
`obj_scale`/solve scaling must match `φ`. With an equality basis reduction the SOC goes
through `build_reduced_soc_subproblem` (`:11540-11544`), a reduced-basis variant of the
`soc.h:41-48` shift that is not modelled here. Floating-point evaluation of `f` and `pred_df` is not modelled.

### (iv) Powell's classical Maratos problem

Source: Chamberlain, Powell, Lemaréchal & Pedersen (1982), §3, Eqs. (3.1)–(3.4) (held copy,
papers-batch6), with their parameter `τ = 2`: `f = 2(x₁² + x₂² − 1) − x₁`, one equality
`c = x₁² + x₂² − 1`, `B_k = I` (the Lagrangian Hessian at `x* = (1,0)`), and iterate
`(cos θ, sin θ)`. Maratos' own thesis (1978) is cited there and not held. In hven's sign
convention (`∇f + λ∇c = 0`), `λ* = −3/2` and `∇²f + λ*∇²c = 4I − 3I = I`.

CLASS: **RULE-LEVEL.** The funnel conjuncts and the soc.h shift are evaluated on the
exact-arithmetic SQP data of one iteration, not on a shipped run. Named idealizations:
- `H = I` (the multiplier estimate equals `λ*`);
- exact QP solves;
- the trust region is inactive;
- `obj_scale = 1` with no solve scaling;
- `second_order_correction` on (the default, `sqp_options.h:132`) and elastic not applied
  (the SOC trigger, `sqp_solver.cpp:11529-11530`);
- no equality-basis reduction, so the NON-reduced `build_soc_subproblem` branch is the one
  taken (`sqp_solver.cpp:11540-11544`);
- not full-step mode;
- the iterate lies exactly on the circle (`h_old = 0`).

```lean
def dot2 (u v : ℝ × ℝ) : ℝ := u.1 * v.1 + u.2 * v.2
noncomputable def powellF (y : ℝ × ℝ) : ℝ := 2 * (y.1 ^ 2 + y.2 ^ 2 - 1) - y.1
noncomputable def powellC (y : ℝ × ℝ) : ℝ := y.1 ^ 2 + y.2 ^ 2 - 1
noncomputable def powellGradF (y : ℝ × ℝ) : ℝ × ℝ := (4 * y.1 - 1, 4 * y.2)
noncomputable def powellGradC (y : ℝ × ℝ) : ℝ × ℝ := (2 * y.1, 2 * y.2)
noncomputable def powellX (θ : ℝ) : ℝ × ℝ := (Real.cos θ, Real.sin θ)
noncomputable def powellP (θ : ℝ) : ℝ × ℝ := (Real.sin θ ^ 2, -(Real.sin θ * Real.cos θ))
noncomputable def powellS (θ : ℝ) : ℝ × ℝ :=            -- s = −(sin²θ/2)·x
  (-(Real.sin θ ^ 2 / 2 * Real.cos θ), -(Real.sin θ ^ 2 / 2 * Real.sin θ))
noncomputable def powellQpObj (θ : ℝ) (d : ℝ × ℝ) : ℝ :=  -- g·d + ½ d·d  (H = I)
  dot2 (powellGradF (powellX θ)) d + 1 / 2 * dot2 d d
noncomputable def powellDelta (θ : ℝ) : ℝ := -powellQpObj θ (powellP θ)   -- pred_df
noncomputable def powellBeSoc (θ : ℝ) : ℝ :=             -- soc.h:41-48, equality row
  -powellC (powellX θ)
    - (powellC (powellX θ + powellP θ) - powellC (powellX θ)
        - dot2 (powellGradC (powellX θ)) (powellP θ))

-- (iv-0) the QP data are the derivatives; H = I is the Lagrangian Hessian at x*
theorem powell_grad_spec (y v : ℝ × ℝ) :
    HasDerivAt (fun t : ℝ => powellF (y + t • v)) (dot2 (powellGradF y) v) 0 ∧
      HasDerivAt (fun t : ℝ => powellC (y + t • v)) (dot2 (powellGradC y) v) 0
theorem powell_lagrangian_hessian :
    powellGradF (1, 0) + (-(3 : ℝ) / 2) • powellGradC (1, 0) = 0
      ∧ (4 : ℝ) + (-(3 : ℝ) / 2) * 2 = 1

-- (iv-1) p is the QP minimizer on Je·d = −c(x)
theorem powell_qp_step (θ : ℝ) :
    dot2 (powellGradC (powellX θ)) (powellP θ) = -powellC (powellX θ)
      ∧ ∀ d : ℝ × ℝ, dot2 (powellGradC (powellX θ)) d = -powellC (powellX θ) →
          powellQpObj θ (powellP θ) ≤ powellQpObj θ d

-- (iv-2) p + s is the QP minimizer on the SHIFTED row Je·d = be_soc
theorem powell_soc_qp_step (θ : ℝ) :
    dot2 (powellGradC (powellX θ)) (powellP θ + powellS θ) = powellBeSoc θ
      ∧ ∀ d : ℝ × ℝ, dot2 (powellGradC (powellX θ)) d = powellBeSoc θ →
          powellQpObj θ (powellP θ + powellS θ) ≤ powellQpObj θ d

-- (iv-3) the full step: f-type, raises h (SOC trigger), FAILS Armijo
theorem powell_full_step_fails {θ : ℝ} (hθ : Real.sin θ ≠ 0) :
    powellC (powellX θ) = 0
      ∧ 0 < powellDelta θ
      ∧ |powellC (powellX θ)| < |powellC (powellX θ + powellP θ)|
      ∧ powellF (powellX θ) - powellF (powellX θ + powellP θ)
          < sigmaArmijo * powellDelta θ

-- (iv-4) the corrected point PASSES Armijo; closed forms
theorem powell_soc_passes {θ : ℝ} (hθ : Real.sin θ ≠ 0) :
    sigmaArmijo * powellDelta θ
        ≤ powellF (powellX θ) - powellF (powellX θ + (powellP θ + powellS θ))
      ∧ powellF (powellX θ) - powellF (powellX θ + (powellP θ + powellS θ))
          = Real.sin θ ^ 2 * (1 - Real.cos θ + Real.cos θ ^ 2) / 2
      ∧ |powellC (powellX θ + (powellP θ + powellS θ))| = Real.sin θ ^ 4 / 4
```

The arithmetic, with `σ₂ = sin²θ`:
- `Δ = σ₂/2 > 0` and `h_old = 0`, so the switching test `Δ ≥ δ·h_old²` (`funnel.cpp:86`)
  selects the f-type branch.
- Full step: `h(x+p) = σ₂ > 0 = h_old`, which is the SOC trigger `h_new > h_old`
  (`sqp_solver.cpp:11529-11530`). `f(x) − f(x+p) = −σ₂ < σ·σ₂/2`, so Armijo FAILS whatever
  the width.
- Shift: `be_soc = −σ₂` (`Je·p = 0`).
- Corrected point: `f(x) − f(x_soc) = σ₂(1 − cos θ + cos²θ)/2 ≥ (3/8)·σ₂ ≥ σ·σ₂/2`, so Armijo
  PASSES. `h(x_soc) = σ₂²/4`, so the ceiling conjunct needs `width ≥ sin⁴θ/4`: a
  hypothesis, not proved; it holds for any positive width once `θ` is small.
- These hold for EVERY `θ` with `sin θ ≠ 0`, not only near `x*`.

**Non-claims.** Not stated: the funnel ceiling at the corrected point (it REDUCES to
`width ≥ sin⁴θ/4`, `powell_soc_width_iff`, and is not proved), and the funnel verdict ACCEPT
(no Lean transcription of `FunnelStrategy::judge`). H-SOCGAP is a hypothesis: the shipped SOC is
not shown to achieve it in general, only at Powell's data under the named idealizations
(`powell_socgap`).

### Proved additions (beyond the approved signatures)

- **Sharpness (decision 3):** `soc_armijo_identity φ φ' φ'' H x p s` — the exact identity
  `φ x − φ (x + (p + s)) = modelDecrease (φ' x) H p − ½(φ'' x p p − H p p) − φ' x s − R`, with
  `R = φ (arcPath x p (2•s) 1) − φ x − 1·φ' x p − 1²/2·(φ'' x p p + φ' x (2•s))`, (i)'s remainder
  at `t = 1`. No hypotheses; H-SOCGAP is this identity's Armijo condition with `R` replaced by
  its bound `B(1)`.
- **Consistency instance (decision 2, PROCESS rule 5):** `powell_socgap` — H-SOCGAP holds at
  Powell's data (`φ = powellF`, `φ' = powellGradCLM`, `φ'' = dotCLM 4`, `H = dotCLM 1`,
  `S = univ`, `L = 0`) for `|sin θ| ≤ 1/50`; and `powell_soc_armijo_via_conjunct` — the Armijo
  conjunct at Powell's corrected point OBTAINED THROUGH `soc_full_step_armijo_conjunct`. The
  `1/50` bound comes from `B(1) ≤ 8·(3|sin θ|³ + (3/2) sin⁴θ)` in the sup norm of `ℝ × ℝ`
  (`‖4⟨·,·⟩‖ ≤ 8`, `‖p‖ ≤ |sin θ|`, `‖2s‖ ≤ sin²θ`); `B` is norm-dependent, and the instance
  uses `ℝ × ℝ`'s product (sup) norm. Regimes not exercised: `L > 0`, a model Hessian other
  than the exact Lagrangian Hessian at `x*`, inequality rows, `|sin θ| > 1/50`. The `1/50`
  restriction is an artifact of this loose remainder bound (sup norm, two mean-value passes,
  triangle inequality), not of the problem: with the exact remainder the gap condition holds
  at every `θ` tested, and `powell_soc_passes` gives the Armijo conjunct for ALL `θ` with
  `sin θ ≠ 0`.
- **Width reduction (decision 6):** `powell_soc_width_iff θ τ` —
  `|c(x+p+s)| ≤ τ ↔ sin⁴θ/4 ≤ τ`.
- Supporting lemmas: `arcRemainderCoeff_mono` / `_zero` / `continuous_arcRemainderCoeff`,
  `hasDerivAt_arcPath`, `norm_arcPath_sub_le`, `arc_curvature_bound` (the pointwise
  `|ψ''(u) − q| ≤ B(t)`), `hasDerivAt_quad_zero`, the closed forms `powellC_X`, `powellC_XP`,
  `powellF_X`, `powellF_XP`, `powellDelta_eq`, `powellC_XPS`, `powellF_drop_XPS`, and the
  instance's `powellGradCLM`, `dotCLM` (+ `_apply`), `powellF_hasFDerivAt`,
  `powellGradCLM_hasFDerivAt`, `norm_dotCLM_le`, `norm_powellP_le`,
  `norm_two_smul_powellS_le`, `powell_modelDecrease_eq`.

**Deviations from the approved statements:** none in any approved signature. Placement: a new
module `Nonsmooth/SocArmijo.lean` (imports `CompositeArmijo`) rather than appending to file 4.

### Line counts (actual; estimate was 380–480 without the instance)

| Part | Lines (code) | Lines (with docstrings) |
|---|---|---|
| (i) incl. `arc_curvature_bound` and `B` lemmas | 221 | 256 |
| (ii)/(iii) + sharpness identity | 34 | 73 |
| (iv) Powell (defs, grad/Hessian checks, QP steps, closed forms, fails/passes, width) | 134 | 240 |
| Consistency instance (rule 5) | 115 | 159 |
| Module header | 6 | 36 |
| **Total** | **510** | **765** |
