# CONTRACT SHEET — v0.2.1 IPM TARGETS: never-commit rule (a), inertia-free test (b)

STATUS: every result named below is proved in Lean, statements APPROVED by the lead, REVIEWED
2026-12-16 (lead check @ `4a72eea70`; riders 1–4 of the lead
review @ `eaedfd930` applied; reviewed means faithful as scoped, nothing more). First-rung change @ `4a72eea70`: REVIEWED 2026-12-16 (lead check @ `4a72eea70`) (the `hmin`, `hrej` and
`v021_criticality_run` rows). There is NO v0.2.1 code pin: the v0.2.1 branch is not merged, and
this sheet claims nothing about any v0.2.1 code. It maps each hypothesis to the shape of the assert
or test a future implementation would carry, or marks it not code-assertable. v0.2.0 anchors are
at `ef0cc6796`. Statements: `proofs/lean/notes/ipm-v021-statements.md`. Exact reals throughout
(rule 7): every comparison below is exact in Lean and toleranced or rounded in C++; each assert
shape must say which tolerance it uses.

## (a) `GlobalizationProofs/IpmV021Commit.lean` — the abstract commit rule

| Hypothesis / row | Assert or test shape | Assertable? |
|---|---|---|
| `Commit.ladderF/H` `hmin` (`j = 0 ∨ α_min ≤ αtop·r^j`; first-rung change, reviewed 2026-12-16 (lead check @ `4a72eea70`)) | at every ladder commit, assert the committed rung is the FIRST trial `α_max`, or the committed ABSOLUTE rung `α_max·r^j` is `≥ α_min` as computed by (18) on the absolute slope at the current point; the first trial is never compared with `α_min` | yes |
| `Commit.ladderF/H` `hfirst` | the committed rung is the first acceptable one: every earlier rung was evaluated and rejected | yes (trace of the ladder) |
| `Commit.restore` `hrej`, `hθ` (first-rung change, reviewed 2026-12-16 (lead check @ `4a72eea70`)) | restoration is entered only with `θ > 0` and after the first trial `α_max` and every rung `≥ α_min` were rejected (when `α_min > α_max`, the first trial alone) | yes |
| no `commitFb` | every commit carries a label: ladder, restore, or one of the four named exceptions; an unlabelled untested commit is a failure | yes (exhaustive label enum) |
| `ShapeOK` / `NamedExc` effects | per exception: filter unchanged, augmented by the current region, or shrunk to an up-closed `G ⊇ F_0` | yes (filter diff per commit) |
| `hfin` = H-TINY, H-WD-FIN, H-SOFT-FIN | finitely many exceptions per μ-phase | NOT assertable (a property of an infinite run); a per-phase COUNTER can be logged, and a test can bound it on a corpus. H-WD-FIN is an unproved hypothesis (lead's gap): no bound on watchdog activations per phase is known for hven, an open item on the code side |
| `TinyRowWB06` (WB06 §3.9) | two consecutive tiny labels within a phase are followed by a μ-event or termination | yes (phase-boundary check on the label trace) |
| IL1 `hbdd`, IL3 `hlin`/`hslope`, IL4 `hL4` | unchanged from `notes/filter-criticality-statements.md` §4 | as recorded there |

**Rung units (rider 3, generalized; rider-3 generalization @ the commit on top of `c5193ac90`:
accepted by the lead's scoped check @ `eecce0761`).** `Commit`'s rungs are `αtop x · r^j` in
ABSOLUTE `α` (`trial x α = x + α d`), where `αtop x` is the ladder's top rung, the
fraction-to-boundary step `α_max(x)`, `0 < αtop x ≤ 1`; `αmin` is compared in the same absolute
units, after the first rung (which is exempt). So the `hmin` assert compares the absolute rung `α_max·r^j` with (18) evaluated on the
absolute slope `gᵀd`, and `alphaMin_le_IL2` and the switching statements apply unscaled. Absolute
units are used because the rescaled reading (rungs `r^j` from 1 as `α/α_max`, slope `α_max·gᵀd`)
is not neutral: (9) there carries `δ·α_max^{1−s_φ}` for `δ`, and (18) evaluated on the rescaled
slope and converted back keeps only its second term (the first, `γ_θ`, picks up `α_max`; the
third, `δθ^{s_θ}/(−gᵀd)^{s_φ}`, picks up `α_max^{1−s_φ}`).

| Row | Assert or test shape | Assertable? |
|---|---|---|
| `hαtop` (`0 < αtop x`) | the top rung (the fraction-to-boundary step) is positive at every ladder start; `≤ 1` is its intended range, used by no carried theorem | yes |
| `NamedExc.tiny` | a tiny commit takes the full step `αtop x` (WB06 §3.9: `α_k^max`) | yes |
| `v021_criticality_run` (`wb_theorem2`'s IL6, IL6R; IL6R includes `j = 0` since the first-rung change, reviewed 2026-12-16 (lead check @ `4a72eea70`)) | stated at `αtop ≡ 1` only: `wb_theorem2`'s IL6 is on rungs `r^j` from 1, and its proof rules out `j = 0` through `Δ = 1`; with `Δ = αtop(x_k)` that step needs a uniform lower bound on `αtop`, which it does not take. For a ladder from `α_max < 1` it applies only in `α/α_max` units, with the (9) factor above | NOT carried over |

## (b) `GlobalizationProofs/IpmInertiaFree.lean` — the curvature test on the computed step

| Hypothesis | Assert or test shape | Assertable? |
|---|---|---|
| `hstat` (`H d + JᵀΔλ = −(g + Jᵀλ) + e₁`) | the stationarity-row solve residual `e₁` is computed and its `e₁ᵀd` is reported next to the test | yes (residual of the KKT solve) |
| `hfeas` (`J d − δ_cΔλ = −c + e₂`) | only for the `c`-reading forms; the `J d` reading does not need it | yes (residual) |
| `htest` on `J d` (hven's documented departure from CZ16 (28), forced by `δ_c`) | `κ·dᵀd ≤ dᵀHd + max((λ⁺)ᵀ(J d), 0)`, read on the RAW solve output (before the far-slack override and fraction-to-boundary scaling), the assembled `H` (with `Σ`, `δ_w`), `d` over `(x, s)`, `λ⁺ = λ + Δλ` unscaled | yes — this IS the guard |
| `htest` on `c` | must NOT be used once `δ_c > 0` (`deltaC_test_admits_ascent`, RULE-LEVEL) | a test case: the 1×1 witness must be rejected by the guard |
| `hΛ` (`‖λ⁺‖∞ ≤ Λ`) | the per-iterate `‖λ⁺‖∞` is measurable and can be logged; a uniform `Λ` over a run is NOT assertable (analysis constant) | per-iterate only |
| `θ = ‖c‖₁` (`l1`) | the same measure as `current.infeasibility` (`src/ipm/ipm_solver_globalization.cpp:1036` @ ef0cc6796) on the same constraint block the solve used | yes (rule 8) |

Not covered (both parts): the bound-multiplier condensation and the nested l1 restoration's
condensed rows; SOC directions; far-slack rows; cross-μ behaviour (F9); the funnel; eval-error
rejections (F7); floating point beyond `e₁`, `e₂`.

Code note, as the lead reports it (not a claim about code read for this sheet): under the new line
search hven evaluates WB06 (19) and (23) (W&B05 (9) and (18)) in `α/α_max` units, which makes the left side of (19)
too small by `α_max^{s_φ−1}`; the lead reports it is being fixed to absolute `α`. The asserts
above target the absolute-units model and will not hold until that fix lands.
