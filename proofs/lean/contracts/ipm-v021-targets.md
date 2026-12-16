# CONTRACT SHEET — v0.2.1 IPM TARGETS: never-commit rule (a), inertia-free test (b)

STATUS: every result named below is proved in Lean, statements APPROVED by the lead, proofs
UNREVIEWED (PROCESS rule 2). There is NO v0.2.1 code pin: the v0.2.1 branch is not merged, and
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
| `hfin` = H-TINY, H-WD-FIN, H-SOFT-FIN | finitely many exceptions per μ-phase | NOT assertable (a property of an infinite run); a per-phase COUNTER can be logged, and a test can bound it on a corpus. H-WD-FIN is an unproved hypothesis (lead's gap) |
| `TinyRowWB06` (WB06 §3.9) | two consecutive tiny labels within a phase are followed by a μ-event or termination | yes (phase-boundary check on the label trace) |
| IL1 `hbdd`, IL3 `hlin`/`hslope`, IL4 `hL4` | unchanged from `notes/filter-criticality-statements.md` §4 | as recorded there |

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
