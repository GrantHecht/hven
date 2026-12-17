# Contract sheet: floating-point evaluation of the IPM ladder, cap and acceptance arithmetic

Code pin `f651ed1f8`. UNREVIEWED (P0). Abbreviations are in `README.md` (IPM section).

## Scope

The P1 model is over ℝ, with `WithTop ℝ` for the funnel width's `+∞` sentinel (the IPM analogue
of the SQP radius choice). The driver runs in IEEE-754 binary64. This sheet lists every place where
the difference matters to a **routing decision** of the ladder, the cap, the acceptance test or the
chain, and says whether the ℝ statement holds **exactly** in floating point or is a **disclosed
gap** that every theorem docstring citing the row must repeat (PROCESS rule 7).

**The build regime is part of the contract.** Release builds default to
`HVEN_FP_MODE=SAFER_FAST`: `-ffast-math -fno-finite-math-only` (CML:120-134; CMK:280-303, where
`FP_FLAGS` are appended to `RELEASE_FLAGS` only). So Release allows reassociation,
reciprocal-for-division and FMA contraction, while still honouring NaN and ∞; Debug builds carry no
FP flags. Rows that depend on codegen say so and are tagged [I].

## Lean signature (text)

```lean
-- Funnel width: ⊤ ↔ +inf. Scaling and the convex re-base are ⊤-absorbing (IFP-7):
def wscale (k : ℝ) : WithTop ℝ → WithTop ℝ | ⊤ => ⊤ | (r : ℝ) => ((k * r : ℝ) : WithTop ℝ)
def wconv (κ : ℝ) : WithTop ℝ → ℝ → WithTop ℝ | ⊤, _ => ⊤ | (a : ℝ), b => ((κ*a + (1-κ)*b : ℝ) : WithTop ℝ)
-- The ladder's α: the model writes (1/d)^j; the code divides repeatedly (IFP-1).
-- θ, φ and the filter entries are ℝ; the code's NaN/±∞ cases are disclosed (IFP-5, IFP-6).
```

## C++ anchors (verified at `f651ed1f8`)

Ladder α: IG:1045, 1061, 1084. Floor and rollback: IS:3057-3058, 3261-3263. Commit: IS:5200.
Extended: IG:1557-1577. Screen: IG:96-104, 798. Trial θ: IG:848. Switching: IG:1795-1816.
Filter: FA:41-60; IG:2072-2109. Funnel: FU:161-164; IG:1900-1950, 2026-2027. Watchdog: WD:120-164.
Narrowing: IG:1046, 1391, 1544; OCI:262-265, 320. Build: CML:120-134; CMK:280-303.

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| IFP-1 | **The rung α is a repeated division.** `α_0 = 1.0`, `α_{j+1} = fl(α_j / d)`; the model writes `(1/d)^j`. For `d = 2^k` (the default `d = 2`) every `α_j = 2^{−kj}` is exact while `kj ≤ 1074`, also under `-freciprocal-math` since `1/d` is exact. For other `d`, `α_j = d^{−j}(1 + δ_j)` with `|δ_j| ≲ j·2^{−53}`: a **disclosed gap**. [R code, flags; I error bound] | IG:1045, 1061, 1084; OPT:260; CMK:291-292 | yes: **TRACE @ IG:1052**: `α`; the replay checks `α == ldexp(1, −k·j)` when `d = 2^k` | `ladder_accept_rung`, `ladder_exhaust_alpha`, `commit_alpha_cases`, all IC-1/F3 theorems |
| IFP-2 | **The cap floor is a `pow`, the rollback a product.** `step_cap_floor = std::pow(1.0/d, m)` (once per phase); `next_cap = fl(fl(rbCap·rbα)/d)`; refuse iff `next_cap < floor`. Over ℝ: after an accepted rung `j < m` with cap 1 the rollback is admitted; after an `α = d^{−m}` commit it is refused (`rollback_refused_after_exhaust`). Exact for `d = 2^k`. Otherwise the admitted case at `j = m − 1` compares two differently rounded values of `d^{−m}`, and for `d → 1⁺` the refusal margin `1/d` can fall inside the rounding: **disclosed gap**. [R; I for the boundary] | IS:3057-3058, 3261-3263 | yes: **UNIT**: sweep `d ∈ {2, 3, 1.5, 1 + 2^{−40}}`, `m ∈ {1, 2, 5}` | `rollback_admitted_after_accept`, `rollback_refused_after_exhaust`, `cap_bounds_inv` |
| IFP-3 | **The extended call 0 rung 0 point vs the committed point.** The trial is `XSL + fl(1.0·fl(scale·DXSL))` (IG:1560, 788) with `scale = α` (IG:1558); the commit is `XSL + fl(α·DXSL)` (IS:5200). Without contraction these are the same correctly rounded values componentwise. Under FMA contraction (`-ffp-contract=fast`, implied by `-ffast-math`) either site may fuse `x + a·y` differently, so bitwise equality is **not guaranteed in Release**. The model reads "the committed point was tested" as equality of the exact expressions. [R expressions; I codegen] | IG:788, 1558-1564; IS:5200; CMK:291 | yes: **TRACE** (test build): a hash of both vectors at IG:1560 and IS:5200; a Release mismatch is the disclosure's evidence | `exhaust_commit_tested_rejected` (regime (ii) reading) |
| IFP-4 | **The extended scale and dirderiv.** `scale_{k+1} = fl(α_result·scale_k)` (IFP-1's gap applies), and the extended ladder's `dd` is `dot(grad, fl(scale·DXSL))`, which the model writes `scale·dd`. **Disclosed gap.** [R] | IG:1043, 1560, 1575 | yes: **TRACE @ IG:1043** per context | `extGo`; `commit_alpha_cases` (extended α) |
| IFP-5 | **The trial screen covers values only.** `screen_trial_values` checks the objective and every constraint value (IG:96-104, 798). It does not check `btest`, the restoration objective terms (IG:807-812), the ℓ1 sum `θ_t` (IG:848), or `φ = objective + auxiliary` (IG:1813-1814, 2097, 2105-2107). With FTB-positive slacks (KD-7) those are finite or `±∞` by overflow; a NaN needs `∞ − ∞` (e.g. `ptest → −∞` by overflow with `btest → +∞`). The model's `Meas` is ℝ-valued: **disclosed gap**. [R; I for the reachable cases] | IG:96-104, 798-848, 1813-1814, 2097, 2105-2107 | yes: **ASSERT @ IG:1066** (test build): `isfinite(theta_t) && isfinite(ptest + btest)`; a failure is the evidence | TE-4; `accTest` |
| IFP-6 | **NaN passes some acceptance comparisons.** Filter membership blocks a trial only if `φ > φ_j ∧ θ > θ_j` (FA:41-48), so a NaN φ is never blocked; `is_acceptable_to_current` skips its ceiling branch on a NaN φ and passes via `θ_t ≤ (1−γ_θ)θ_c` (IG:2076-2087), so a NaN-φ trial can be **H-accepted by the filter**. Armijo is false on NaN (IG:1815). A NaN θ passes the ceiling (`θ_t > θ_max` is false), fails the funnel's membership (`θ ≤ τ` is false), but passes the filter's membership and can be H-accepted by the filter through its φ-branch `φ_t − φ_c ≤ −γ_φθ_c`. (A NaN θ_t needs a NaN in the nested shift or `∞ − ∞` there; the screened values alone give at most `+∞`.) The ℝ model has no NaN: **disclosed gap**. [R comparisons; I reachability, via IFP-5] | FA:41-48; IG:1815, 1842, 1924, 1932, 2076-2087 | **NOT ASSERTABLE** universally; **UNIT** on `is_iterate_acceptable` with NaN φ / NaN θ documents the behaviour | `accTest` (every docstring citing it) |
| IFP-7 | **The `+∞` width sentinel is exact.** `reset_bounds` sets `width_ = +inf` (IG:1908); `kFunnelBeta·inf = inf` (IG:1932, 1945, 1948); `convex_combination(inf, θ, κ) = κ·inf + (1−κ)·θ = inf` for finite θ (FU:162-164; IG:2027); `max(·, inf) = inf`; `θ ≤ inf` for finite θ. `WithTop ℝ` with `wscale`/`wconv` reproduces each exactly. [R] | IG:1908, 1932, 1945-1948, 1977-1979, 2027; FU:162-164 | yes: **UNIT** on `FunnelAcceptance` from a reset state | `resetOp`, `funnelRegister`, `resumeOp`; `funnel_inf_stash_persists` (F-3) |
| IFP-8 | **The switching condition is FP-sensitive.** `lhs = α·pow(m_f/α, 2.3)` with `m_f = fl(−α·dd)`, so `fl(m_f/α) ≠ −dd` in general; `rhs = pow(θ_c, 1.1)`; both are non-integer powers. **Disclosed gap** near equality. [R] | IG:1071, 1800-1804 | **NOT ASSERTABLE** as an equality with the ℝ value; disclosed | `switching` |
| IFP-9 | **Exact μ equality in the watchdog.** The machine compares doubles with `!=` (WD:122, 151). The model's `μ ≠ μ'` on ℝ is the same test on finite values, so there is **no model gap**; the behavioural consequence (ULP changes of a free-mode μ reset the count) is the design's risk 4. [R] | WD:122, 151 | yes: **TRACE**: μ bits fed to the watchdog | `WdStub.step` (reused `IpmWatchdog.step`) |
| IFP-10 | **Integer narrowing of the ladder options.** `int j < Index m` (IG:1046), `const int max_soc = Index` (IG:1391), `const int max_extended = Index` (IG:1544); validation checks only `≥ 0` (OCI:262-265). The model's `ℕ` values equal the code's iff each option is `≤ INT_MAX`; above it the conversion is implementation-defined (a SOC link can be built and then return `kAcceptAsIs` at once). Every P1 theorem carries the `≤ INT_MAX` reading. [R] | IG:1046, 1391-1393, 1544-1546; OCI:262-265 | yes: **UNIT**: options above `INT_MAX` (a validation bound would close it) | `Cfg.m`, `Cfg.soc`, `Cfg.ext` |
| IFP-11 | **Funnel width arithmetic.** `max(1, 1.5·θ₀)`, `max(β·τ, κθ_c + (1−κ)θ_t)`, `β·τ` and the re-base are FP operations; monotonicity-type facts hold over ℝ and need `fl` monotonicity in FP (as the SQP FP-11). **Disclosed gap.** [I] | IG:1902, 1945-1948, 2027 | **NOT ASSERTABLE** as a universal; a per-run TRACE of the width can witness it | `funnelRegister`; `phantom_register_breaks_membership` (an ℝ witness) |
| IFP-12 | **Filter margins and the log10 ceiling.** `φ − γ_φθ`, `(1−γ_θ)θ`, the dominance prune, and `log10(φ_t − φ_c) > 5 + basval` are FP operations; the model uses `Real.logb 10`. **Disclosed gap** near equality. [R] | FA:52-60; IG:2076-2087 | **NOT ASSERTABLE** as a universal; UNIT examples | `filterAugment`, `accToCurrent` |
| IFP-13 | **One θ expression at the chain's two reads.** SOC's trigger θ (IG:1411) and the feasibility switch's θ (IG:1736) are the same `RHS.tail(ncons).lpNorm<1>()` on the same, unmodified vector, so they agree exactly even under reassociation (same code, same data) [R expressions; I that the compiler emits the same reduction order for both]. The ladder's current θ (IG:1036, `all_cons()`) is the same block. | IG:1036, 1411, 1736 | yes: **TRACE**: the three values bitwise | `ChainIn.θc` (one field for both reads) |
| IFP-14 | **Debug vs Release.** Every gap above is a Release (SAFER_FAST) gap; Debug builds are strict IEEE. A conformance replay that asserts any IFP row records its build mode, and an exact-equality row (IFP-1, IFP-3, IFP-13) is asserted in Debug first. [R] | CML:120-134; CMK:280-303 | yes: **replay configuration check** | every IFP row |

**Counts: 14 rows. 10 assertable, 4 not assertable.**

## NOT promised (condition 4)

- **That Release and Debug produce the same iterates.** The fast-math regime is a deliberate
  performance choice; the model is of the exact arithmetic.
- **That a trial point and the commit at the same α are the same bits** in Release (IFP-3).
- **That `θ_t`, `φ_t` are finite on a judged rung** (IFP-5).
- **That the switching/Armijo/filter verdicts near equality match the ℝ verdicts** (IFP-6, 8, 11, 12).
