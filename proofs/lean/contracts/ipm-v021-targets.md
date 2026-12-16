# CONTRACT SHEET — v0.2.1 IPM TARGETS: never-commit rule (a), inertia-free test (b)

STATUS: every result named below is proved in Lean, statements APPROVED by the lead, REVIEWED
2026-12-16 (lead review @ `eaedfd930`, signed off subject to riders 1–4, applied; reviewed means
faithful as scoped, nothing more). There is NO v0.2.1 code pin: the v0.2.1 branch is not merged, and
this sheet claims nothing about any v0.2.1 code. It maps each hypothesis to the shape of the assert
or test a future implementation would carry, or marks it not code-assertable. v0.2.0 anchors are
at `ef0cc6796`. Statements: `proofs/lean/notes/ipm-v021-statements.md`. Exact reals throughout
(rule 7): every comparison below is exact in Lean and toleranced or rounded in C++; each assert
shape must say which tolerance it uses.

## (a) `GlobalizationProofs/IpmV021Commit.lean` — the abstract commit rule

| Hypothesis / row | Assert or test shape | Assertable? |
|---|---|---|
| `Commit.ladderF/H` `hmin` (`α_min ≤ r^j`) | at every ladder commit, assert the committed rung is `≥ α_min` as computed by (18) at the current point | yes |
| `Commit.ladderF/H` `hfirst` | the committed rung is the first acceptable one: every earlier rung was evaluated and rejected | yes (trace of the ladder) |
| `Commit.restore` `hrej`, `hθ` | restoration is entered only with `θ > 0` and after every rung `≥ α_min` was rejected | yes |
| no `commitFb` | every commit carries a label: ladder, restore, or one of the four named exceptions; an unlabelled untested commit is a failure | yes (exhaustive label enum) |
| `ShapeOK` / `NamedExc` effects | per exception: filter unchanged, augmented by the current region, or shrunk to an up-closed `G ⊇ F_0` | yes (filter diff per commit) |
| `hfin` = H-TINY, H-WD-FIN, H-SOFT-FIN | finitely many exceptions per μ-phase | NOT assertable (a property of an infinite run); a per-phase COUNTER can be logged, and a test can bound it on a corpus. H-WD-FIN is an unproved hypothesis (lead's gap): no bound on watchdog activations per phase is known for hven, an open item on the code side |
| `TinyRowWB06` (WB06 §3.9) | two consecutive tiny labels within a phase are followed by a μ-event or termination | yes (phase-boundary check on the label trace) |
| IL1 `hbdd`, IL3 `hlin`/`hslope`, IL4 `hL4` | unchanged from `notes/filter-criticality-statements.md` §4 | as recorded there |

**Rung units (rider 3, lead review @ `eaedfd930`; caveat, not a generalization).** `Commit`'s
rungs are `r^j` starting at 1 in the trial parameter. A ladder that starts at the
fraction-to-boundary step `α_max(x) ≤ 1` has, in absolute units (`trial x α = x + α d`), the rungs
`α_max·r^j`. `alphaMin_le_IL2` (with `alphaMin_pos`) and the switching statements, W&B05 (9),
(18) and (19), apply in those absolute units, with `s = gᵀd` and the absolute certificate `ε₂`.
`Commit`'s rungs correspond to `α/α_max`, i.e. data with direction `α_max·d` and slope
`α_max·gᵀd`. In those units the Armijo test, filter membership, (8) and (13) are unchanged for
the linear model, and `αmin` may be taken as `α_min/α_max` because it is a free function. The
switching test is not unit-neutral: read in `α/α_max` units it is the absolute test with `δ`
replaced by `δ·α_max^{1−s_φ}`. (18) evaluated on the rescaled slope and converted back keeps its
second term, multiplies its third term `δθ^{s_θ}/(−s)^{s_φ}` by `α_max^{1−s_φ}`, and its first
term `γ_θ` by `α_max`. So an assert of the `hmin` row must compare like with like: the absolute
rung `α_max·r^j` against the absolute (18), or `r^j` against `α_min/α_max`, never mixed.

With the ladder starting at `α_max` instead of 1, the theorems of `IpmV021Commit`:

| Theorem | Holds? | Reason |
|---|---|---|
| `upClosed_empty`, `not_mem_openRegion_of_suffRed` | holds | measures and sets only |
| `filterRef_lands_admissible`, `filterRef_mono`, `filterRef_shrink_source`, `projF` | holds | about `FilterRef`, which takes any `α > 0`; no ladder |
| `WB_theorem1_from` | holds | a `FilterRef` run, ladder-agnostic; read in absolute units |
| `namedExc_shape` | holds | `ShapeOK` reads only filter effects; `NamedExc.tiny`'s `trial x 1` is the full step only in `α/α_max` units |
| `alphaMin_le_IL2` | holds | a real inequality; it applies in absolute units |
| `TinyRowWB06`, `tiny_isolated_in_phase`, `tiny_isolated_final_phase`, `tiny_count_le`, `tinyRow_not_hTiny` | holds | labels only |
| `commit_none_ref` | does not apply as proved | hypothesis is a `Commit` step on rungs `r^j`; the proof uses only `0 < rung`, so it would transfer, unproved |
| `commit_none_cases` | does not apply as proved | it classifies `Commit`'s `r^j` constructors |
| `commit_shape_step`, `commit_mono_step` | do not apply as proved | hypothesis is a `Commit` step; the filter effects they read are unit-free |
| `v021_T1`, `v021_T1_mono` | do not apply as proved | hypothesis `LRun` on rungs `r^j` from 1 (rung 1 never tried when `α_max < 1`) |
| `v021_no_cycle`, `v021_theta_tendsto` | do not apply as proved | same `LRun` hypothesis; in `α/α_max` units the f/h classification differs by the (9) factor |
| `v021_criticality_run` | does not apply as proved | its IL6/IL6R conjuncts are in `α/α_max` units, and `wb_theorem2` reads `Δ` through (9) and `Δ ≤ 1` |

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
