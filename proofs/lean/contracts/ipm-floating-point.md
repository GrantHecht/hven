# Contract sheet: floating-point evaluation of the IPM ladder, cap and acceptance arithmetic

Code pin `907091f84` (re-anchored 2026-12-17 from `d1b883faf`, itself re-pinned from `f651ed1f8`; per-row triage below; the re-anchor is recorded in `README.md`, IPM section). Status: P0,
REVIEWED 2026-12-17 (with P1). Abbreviations are in `README.md` (IPM section); the paths are
unchanged at `907091f84`. Also used here: AM as in the README, SA likewise.

**Covered settings at `907091f84`.** As in `ipm-trial-evaluation.md`; in particular
`ipm.line_search_alpha_min` is on, which turns on the round-off relaxation of the acceptance
comparisons, the funnel's published width update and switching condition, and the filter's A-7
augmentation (IS:1271-1284). Row ids carry their class; OBSOLETE and SUPERSEDED rows are one line
each, after the table.

## Scope

The P1 model is over ℝ, with `WithTop ℝ` for the funnel width's `+∞` sentinel (the IPM analogue
of the SQP radius choice). The driver runs in IEEE-754 binary64. This sheet lists every place where
the difference matters to a **routing decision** of the ladder, the cap, the acceptance test or the
chain, and says whether the ℝ statement holds **exactly** in floating point or is a **disclosed
gap** that every theorem docstring citing the row must repeat (PROCESS rule 7).

**The build regime is part of the contract.** Release builds default to
`HVEN_FP_MODE=SAFER_FAST`: `-ffast-math -fno-finite-math-only` (CML:120-134; CMK:280-303, where
`FP_FLAGS` are appended to `RELEASE_FLAGS` only; both unchanged at `907091f84`). So Release allows
reassociation, reciprocal-for-division and FMA contraction, while still honouring NaN and ∞; Debug
builds carry no FP flags. Rows that depend on codegen say so and are tagged [I].

## Lean signature (text)

```lean
-- Funnel width: ⊤ ↔ +inf. Scaling and the convex re-base are ⊤-absorbing (IFP-7):
def wscale (k : ℝ) : WithTop ℝ → WithTop ℝ | ⊤ => ⊤ | (r : ℝ) => ((k * r : ℝ) : WithTop ℝ)
def wconv (κ : ℝ) : WithTop ℝ → ℝ → WithTop ℝ | ⊤, _ => ⊤ | (a : ℝ), b => ((κ*a + (1-κ)*b : ℝ) : WithTop ℝ)
-- The ladder's α: the model writes (1/d)^j; the code divides repeatedly (IFP-1).
-- θ, φ and the filter entries are ℝ; the code's NaN/±∞ cases are disclosed (IFP-5, IFP-6).
```

## C++ anchors (verified at `d1b883faf`, re-anchored to `907091f84`)

Ladder α: IG:1218, 1253, 1294; α_min and trial bound IG:1227-1236. Floor and rollback:
IS:3699-3702, 3940-3942. Commit: IS:6401. Screen: IG:98-105, 833. Trial θ: IG:890. Switching:
IG:2221-2249; Armijo IG:2251-2264; round-off relaxation SA:282-284. Filter: FA:46-63;
IG:2550-2564, 2625-2650. Funnel: FU:205-207; IG:2369-2382, 2384-2407, 2425-2445, 2459-2480,
2535-2536. Watchdog: WD:120-164. Narrowing: IG:1190, 1219, 1645, 1862; OCI:313-316, 407; AM:48.
Build: CML:120-134; CMK:280-303.

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| IFP-1 · RE-ANCHORED | **The rung α is a repeated division.** `α_0 = 1.0`, `α_{j+1} = fl(α_j / d)`; the model writes `(1/d)^j`. For `d = 2^k` (the default `d = 2`) every `α_j = 2^{−kj}` is exact while `kj ≤ 1074`, also under `-freciprocal-math` since `1/d` is exact (the ladder stops by `j = 100`, AM:48). For other `d`, `α_j = d^{−j}(1 + δ_j)` with `|δ_j| ≲ j·2^{−53}`: a **disclosed gap**. The α_min stop compares `fl(a_max·α_j)` with α_min (IG:1229); its boundary rung is the rounding case the preamble of `ipm-ls-termination-targets.md` already records. [R code, flags; I error bound] | IG:1218, 1229, 1253, 1294; OPT:275; CMK:291-292 | yes: **TRACE @ IG:1244**: `α`; the replay checks `α == ldexp(1, −k·j)` when `d = 2^k` | `ladder_accept_rung`, `ladder_exhaust_alpha`, `commit_alpha_cases`, all IC-1/F3 theorems |
| IFP-2 · CHANGED | **The cap floor is a constant, the rollback a product.** Under the key `step_cap_floor = kLineSearchAlphaMinFloor = 10⁻¹²` (IS:3699-3702; AM:39), not `(1/d)^m`; `next_cap = fl(fl(rbCap·rbα)/d)`; refuse iff `next_cap < floor` (IS:3940-3942). For `d = 2^k` every cap is a power of 2 and exact, so the refusal happens exactly at the first cap below `10⁻¹²` (for `d = 2`: caps `1, …, 2^{−39}` admitted, the next refused). For other `d` the caps are rounded products and the refusal at the boundary is a **disclosed gap**. `rbα` is the relative rung, so the floor bounds the cap, not the absolute step `a_max·cap·α`. [R; I for the boundary] | IS:3699-3702, 3940-3942; AM:39 | yes: **UNIT**: sweep `d ∈ {2, 3, 1.5, 1 + 2^{−40}}` and the run of rollbacks to the floor | `rollback_admitted_after_accept` (restated), `cap_bounds_inv` (both proved with `capFloor = 10⁻¹²`, 2026-12-17); `rollback_refused_after_exhaust` is OBSOLETE (no exhaustion commit under the key) |
| IFP-3 · CHANGED | **The tested point vs the committed point.** A rung's trial is `XSL + fl(α·DXSL)` (IG:823) and the commit is `XSL += α·DXSL` (IS:6401), the same expression on the same `DXSL`. Without contraction they are the same correctly rounded values componentwise. Under FMA contraction (`-ffp-contract=fast`, implied by `-ffast-math`) either site may fuse `x + a·y` differently, so bitwise equality is **not guaranteed in Release**. The model reads "the committed point was tested" as equality of the exact expressions; after the commit the κ_Σ clamp and the tiny-slack relaxation follow (IS:6444-6496; `notes/ipm-driver-v021-statements.md` (c)). [R expressions; I codegen] | IG:823; IS:6401, 6444-6496; CMK:291 | yes: **TRACE** (test build): a hash of both vectors at IG:823 (accepted rung) and IS:6401; a Release mismatch is the disclosure's evidence | `notes/ipm-driver-v021-statements.md` (b) and (c) cite this row |
| IFP-5 · RE-ANCHORED | **The trial screen covers values only.** `screen_trial_values` checks the objective and every constraint value (IG:98-105, 833). It does not check `btest` (IG:869-877, 879-881), the restoration objective terms (IG:846-851), the ℓ1 sum `θ_t` (IG:890), or `φ = objective + auxiliary` (IG:2255-2256, 2659, 2667-2669). With FTB-positive slacks (KD-7) those are finite or `±∞` by overflow, or `+∞` from `log 0` when τ rounds to 1 (KD-7); a NaN needs `∞ − ∞` (e.g. `ptest → −∞` by overflow with `btest → +∞`). The model's `Meas` is ℝ-valued: **disclosed gap**. [R; I for the reachable cases] | IG:98-105, 823-891, 2255-2256, 2659, 2667-2669 | yes: **ASSERT @ IG:1271** (test build): `isfinite(theta_t) && isfinite(ptest + btest)`; a failure is the evidence | TE-4; `accTest` |
| IFP-6 · CHANGED | **NaN passes some acceptance comparisons.** Filter membership blocks a trial only if `φ > φ_j ∧ θ > θ_j` (FA:46-52), so a NaN φ is never blocked; `is_acceptable_to_current` skips its ceiling branch on a NaN φ and passes via the relaxed `θ_t − (1−γ_θ)θ_c ≤ 10ε|θ_c|` (IG:2631, 2641-2646; SA:282-284), so a NaN-φ trial can be **H-accepted by the filter**. Armijo (relaxed, IG:2257-2261) is false on NaN. A NaN θ passes the ceiling (`θ_t > θ_max` is false, IG:2297), fails the funnel's membership (`θ ≤ τ` is false, IG:2414), but passes the filter's membership and can be H-accepted by the filter through its φ-branch `φ_t − φ_c + γ_φθ_c ≤ 10ε|φ_c|`. (A NaN θ_t needs a NaN in the nested shift or `∞ − ∞` there; the screened values alone give at most `+∞`.) The ℝ model has no NaN: **disclosed gap**. [R comparisons; I reachability, via IFP-5] | FA:46-52; IG:2257-2261, 2297, 2414, 2631, 2641-2646; SA:282-284 | **NOT ASSERTABLE** universally; **UNIT** on `is_iterate_acceptable` with NaN φ / NaN θ documents the behaviour | `accTest` (every docstring citing it) |
| IFP-7 · CHANGED | **The `+∞` width sentinel is exact.** `reset_bounds` sets `width_ = +inf` (IG:2398) except when, under the published update, a μ-event finds a finite width, which it keeps (IG:2391-2394; `initialize_bounds` then returns at once, IG:2371-2374). `max(100, 1.25·θ₀)` is finite (IG:2376-2378). The h-type update `convex_combination(θ_t, w, 1−κ) = (1−κ)θ_t + κ·w` (IG:2436; FU:205-207) maps `inf` to `inf` for finite θ_t; the exit re-base `κ·inf + (1−κ)θ = inf` (IG:2536); the exit test `θ ≤ β·min(w, θ_ref)` reads `min(inf, θ_ref) = θ_ref` (IG:2475-2477); `θ ≤ inf` for finite θ. `WithTop ℝ` with `wscale`/`wconv` (and `min`) reproduces each exactly. [R] | IG:2369-2407, 2414, 2422, 2436, 2472-2477, 2508, 2535-2536; FU:205-207 | yes: **UNIT** on `FunnelAcceptance` from a reset state | `resetOp`, `funnelRegister`, `resumeOp`; `funnel_inf_stash_persists` (F-3) |
| IFP-8 · CHANGED | **The switching condition is FP-sensitive.** Filter: `lhs = s·pow(m_f/s, 2.3)` with `s = fl(a_max·α)` the absolute step and `m_f = fl(−α·dd)` (or `fl(−s·slope)` for a SOC trial), so `fl(m_f/s)` is not `−dd/a_max` in general; `rhs = 1·pow(θ_c, 1.1)` (IG:1280, 1288, 2241-2246). Funnel (published): `fl(m_f/s) ≥ 0.999·θ_c²` (IG:2224-2236). The slope per unit step is itself `fl(dd/a_max)` (IG:1213). Non-integer powers and quotients: **disclosed gap** near equality. The filter's α_min (IG:2550-2564) uses the same powers. [R] | IG:1213, 1280, 1288, 2224-2246, 2550-2564 | **NOT ASSERTABLE** as an equality with the ℝ value; disclosed | `switching` |
| IFP-9 · UNCHANGED | **Exact μ equality in the watchdog.** The machine compares doubles with `!=` (WD:122, 151). The model's `μ ≠ μ'` on ℝ is the same test on finite values, so there is **no model gap**; the behavioural consequence (ULP changes of a free-mode μ reset the count) is the design's risk 4. [R] | WD:122, 151 | yes: **TRACE**: μ bits fed to the watchdog | `WdStub.step` (reused `IpmWatchdog.step`) |
| IFP-10 · CHANGED | **Integer narrowing of the ladder options.** Under the key the ladder reads no rung option: `int j` is bounded by `kLineSearchMaxTrials = 100` (IG:1219-1237; AM:48), and `max_line_search_backtracks` is read only off the key (IG:1190, 1220-1222). `const int max_soc = Index` (IG:1645) remains; `const int max_extended` (IG:1862) is read only off the key (inert, IG:1867-1868). Validation checks only `≥ 0` (OCI:313-316). The model's `Cfg.soc` equals the code's iff the option is `≤ INT_MAX`; above it the conversion is implementation-defined (a correction can then be skipped at once). Every P1 theorem carries the `≤ INT_MAX` reading for `soc`. [R] | IG:1190, 1219-1237, 1645-1647, 1862-1868; OCI:313-316; AM:48 | yes: **UNIT**: `max_second_order_corrections` above `INT_MAX` (a validation bound would close it) | `Cfg.soc` (`Cfg.m`, `Cfg.ext` are not read under the key) |
| IFP-11 · CHANGED | **Funnel width arithmetic.** Under the published update: `max(100, 1.25·θ₀)` (IG:2376-2378), the h-type update `(1−κ)θ_t + κτ` (KLV 2026 (13); IG:2436), `β·τ` (IG:2422), the exit test `β·min(τ, θ_ref)` (IG:2475-2477) and the re-base (IG:2536) are FP operations; monotonicity-type facts hold over ℝ and need `fl` monotonicity in FP (as the SQP FP-11). **Disclosed gap.** [I] | IG:2376-2378, 2422, 2436, 2475-2477, 2536 | **NOT ASSERTABLE** as a universal; a per-run TRACE of the width can witness it | `funnelRegister`; `phantom_register_breaks_membership` (an ℝ witness) |
| IFP-12 · CHANGED | **Filter margins, the log10 ceiling and the round-off relaxation.** `φ − γ_φθ`, `(1−γ_θ)θ` (FA:57-63), the dominance prune, `log10(φ_t − φ_c) > 5 + basval` (IG:2631-2637), and the relaxed (18) and (20) comparisons `lhs − rhs ≤ 10ε|base|` (Waechter-Biegler 2006 §3.10; IG:2641-2646, 2257-2261; SA:282-284) are FP operations; the model uses `Real.logb 10` and exact comparisons. **Disclosed gap:** the relaxation is not in the ℝ model, and it matters far from equality. The slack exceeds the Armijo term for every step whose predicted decrease is below `10ε|φ|/η_φ`, about `2.2e-7 |φ|`. No-cycling and `θ → 0` are not proved for runs with infinitely many steps that pass only through a slack; for the Armijo slack no-cycling is false (`LsSlack.no_cycle_needs_exact_test`, RULE-LEVEL). T1 (i) fails at a step that augments the filter and passes (18) only through a slack, of (18a) or of (18b). [R] | FA:57-63; IG:2257-2261, 2625-2650; SA:282-284 | **NOT ASSERTABLE** as a universal; UNIT examples | `filterAugment`, `accToCurrent`, `armijo` |
| IFP-13 · CHANGED | **One θ expression at the chain's reads.** SOC's trigger θ (IG:1668-1671), the feasibility switch's θ (IG:2119) and the dispatch's (IS:2056-2058) are the same `‖RHS.tail(ncons)‖₁` on the same, unmodified vector, so they agree exactly even under reassociation (same code, same data) [R expressions; I that the compiler emits the same reduction order for each]. Outside a nested phase the ladder's current θ (IG:1164, `all_cons()`) is the same block; inside one it is `‖c + n − p‖₁` (IG:1163), but neither SOC nor the feasibility switch acts there (IG:1654-1655, 2112). | IG:1163-1164, 1654-1655, 1668-1671, 2112, 2119; IS:2056-2058 | yes: **TRACE**: the values bitwise | `ChainIn.θc` (one field for both reads) |
| IFP-14 · UNCHANGED | **Debug vs Release.** Every gap above is a Release (SAFER_FAST) gap; Debug builds are strict IEEE. A conformance replay that asserts any IFP row records its build mode, and an exact-equality row (IFP-1, IFP-3, IFP-13) is asserted in Debug first. [R] | CML:120-134; CMK:280-303 | yes: **replay configuration check** | every IFP row |

- **IFP-4 · OBSOLETE.** The extended scale and its slope: extended backtracking is inert under the
  key (IG:1867-1868). The slope arithmetic that replaced it (`fl(dd/a_max)`, the SOC reference
  slope) is in IFP-8.

**Counts: 14 ids. Live rows 13 (9 assertable, 4 not assertable). By class: 2 unchanged,
2 re-anchored, 9 changed, 1 obsolete, 0 superseded.**

**Known open point at IFP-7 (decided 2026-12-17).** The `+∞` width stashed at an entry before
the phase's first test survives the exit re-base. If the episode made a test, the funnel then
admits every θ ≤ θ_max until the next μ-event. **Registered for the funnel work (v0.2.4); not a
release item.** Details: `ipm-driver-conformance-labels.md` (known open points) and
`funnel_inf_stash_persists`.

## NOT promised (condition 4)

- **That Release and Debug produce the same iterates.** The fast-math regime is a deliberate
  performance choice; the model is of the exact arithmetic.
- **That a trial point and the commit at the same α are the same bits** in Release (IFP-3).
- **That `θ_t`, `φ_t` are finite on a judged rung** (IFP-5).
- **That the switching/Armijo/filter/funnel verdicts near equality match the ℝ verdicts**
  (IFP-6, 8, 11, 12), with or without the round-off relaxation.
