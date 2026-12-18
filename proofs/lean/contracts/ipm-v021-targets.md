# CONTRACT SHEET — v0.2.1 IPM TARGETS: never-commit rule (a), inertia-free test (b)

STATUS: every result named below is proved in Lean, statements APPROVED 2026-12-16, REVIEWED
2026-12-16 (checked @ `4a72eea70`; riders 1–4 of the
review @ `eaedfd930` applied; reviewed means faithful as scoped, nothing more). First-rung change @ `4a72eea70`: REVIEWED 2026-12-16 (checked @ `4a72eea70`) (the `hmin`, `hrej` and
`v021_criticality_run` rows). There is NO v0.2.1 code pin: the v0.2.1 branch is not merged, and
this sheet claims nothing about any v0.2.1 code. It maps each hypothesis to the shape of the assert
or test a future implementation would carry, or marks it not code-assertable. v0.2.0 anchors are
at `ef0cc6796`. Statements: `proofs/lean/notes/ipm-v021-statements.md`. Exact reals throughout
(rule 7): every comparison below is exact in Lean and toleranced or rounded in C++; each assert
shape must say which tolerance it uses.

## (a) `GlobalizationProofs/IpmV021Commit.lean` — the abstract commit rule

| Hypothesis / row | Assert or test shape | Assertable? |
|---|---|---|
| `Commit.ladderF/H` `hmin` (`j = 0 ∨ α_min ≤ αtop·r^j`; first-rung change, reviewed 2026-12-16 (checked @ `4a72eea70`)) | at every ladder commit, assert the committed rung is the FIRST trial `α_max`, or the committed ABSOLUTE rung `α_max·r^j` is `≥ α_min` as computed by (18) on the absolute slope at the current point; the first trial is never compared with `α_min` | yes |
| `Commit.ladderF/H` `hfirst` | the committed rung is the first acceptable one: every earlier rung was evaluated and rejected | yes (trace of the ladder) |
| `Commit.restore` `hrej`, `hθ` (first-rung change, reviewed 2026-12-16 (checked @ `4a72eea70`)) | restoration is entered only with `θ > 0` and after the first trial `α_max` and every rung `≥ α_min` were rejected (when `α_min > α_max`, the first trial alone) | yes |
| no `commitFb` | every commit carries a label: ladder, restore, or one of the four named exceptions; an unlabelled untested commit is a failure | yes (exhaustive label enum) |
| `ShapeOK` / `NamedExc` effects | per exception: filter unchanged, augmented by the current region, or shrunk to an up-closed `G ⊇ F_0` | yes (filter diff per commit) |
| `hfin` = H-TINY, H-WD-FIN, H-SOFT-FIN | finitely many exceptions per μ-phase | NOT assertable (a property of an infinite run); a per-phase COUNTER can be logged, and a test can bound it on a corpus. H-WD-FIN is an unproved hypothesis (a gap recorded 2026-12-16): no bound on watchdog activations per phase is known for hven, an open item on the code side |
| `TinyRowWB06` (WB06 §3.9) | two consecutive tiny labels within a phase are followed by a μ-event or termination | yes (phase-boundary check on the label trace) |
| IL1 `hbdd`, IL3 `hlin`/`hslope`, IL4 `hL4` | unchanged from `notes/filter-criticality-statements.md` §4 | as recorded there |

**Rung units (rider 3, generalized; rider-3 generalization @ the commit on top of `c5193ac90`:
accepted by a scoped check @ `eecce0761`, 2026-12-16).** `Commit`'s rungs are `αtop x · r^j` in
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
| `v021_criticality_run` (`wb_theorem2`'s IL6, IL6R; IL6R includes `j = 0` since the first-rung change, reviewed 2026-12-16 (checked @ `4a72eea70`)) | stated at `αtop ≡ 1` only: `wb_theorem2`'s IL6 is on rungs `r^j` from 1, and its proof rules out `j = 0` through `Δ = 1`; with `Δ = αtop(x_k)` that step needs a uniform lower bound on `αtop`, which it does not take. For a ladder from `α_max < 1` it applies only in `α/α_max` units, with the (9) factor above | NOT carried over |

## (c) `GlobalizationProofs/IpmV021Soc.lean` — SOC accepts in the commit rule (reviewed 2026-12-17)

Statements APPROVED 2026-12-16 (R1–R8, with changes and conditions); PROVED; **reviewed 2026-12-17**
(PROCESS rule 2). Statements: `proofs/lean/notes/ipm-v021-soc-statements.md`. No code pin. The
A-5.5 gate, the `κ_soc` test, the filter test on the corrected point and (19)/(20) at `α_{k,0}` are
exact in Lean and toleranced in the code: each assert shape must say which tolerance it uses.

| Hypothesis / row | Assert or test shape | Assertable? |
|---|---|---|
| `CommitS.socF` / `socH` `hrej0`, `hreach` (main `SocReached`) | an SOC accept is preceded by a rejected first trial `α_max`, happens only at the first trial, only when `θ(x(α_max)) ≥ θ(x_k)`, at correction `p ≤ p_max`, every earlier correction rejected (for any reason) with `θ ≤ κ_soc·θ_old` | yes (trace of the line search) |
| `socF` `hm`, `hsw`, `harm` | on an f-type SOC accept: the corrected point passed the filter test; (19) and (20) were evaluated with the ORIGINAL first step `α_max` and the ORIGINAL slope (the model at `α_{k,0}`), Armijo on the corrected point's φ; the filter is NOT augmented | yes |
| `socH` `hm`, `hns`, `hp` | on an h-type SOC accept: the corrected point passed the filter test and (18); (19) failed at `α_max` on the original slope; the filter is augmented by the CURRENT iterate's margined pair | yes |
| A-7 at `α_{k,0}` (observed 2026-12-16; `a7_literal_breaks_T1`) | the augmentation decision after an SOC accept is the one taken by the first-trial classification; it is never re-evaluated at `α^soc` | yes (trace) |
| R1: SOC accepts are `none` | an SOC accept carries no exception label and does not count toward any per-phase exception counter (`hfin`) | yes (label enum) |
| `v021S_T1` (i), `commitS_none_lands_admissible` | after an SOC accept, the new iterate is not in the updated filter | yes (filter membership after the commit) |
| `commitS_pmax_zero` | with `p_max = 0` no corrected point is ever built, and the commit trace equals the reviewed rule's | yes |
| `v021S_no_cycle`, `v021S_theta_tendsto` (`hfin`, IL1, IL3, IL4) | as in (a): `hfin` NOT assertable; IL rows as recorded in `notes/filter-criticality-statements.md` §4 | as in (a) |
| `v021S_theorem2` (IL1–IL4, IL7θ, IL7φ on the ordinary trials; `αtop ≡ 1`) | as `wb_theorem2`: a conditional schema; several rows NOT assertable; stated at `αtop ≡ 1` (`α/α_max` units), as `v021_criticality_run` | NOT assertable (conditional schema) |

Not covered: the SOC direction and step (24)–(28), `α^soc` and the A-6 multiplier step; SOC
inside watchdog, tiny or soft episodes; eval errors at the corrected point; the filter reset (it
does NOT fit the existing exception mechanism; see the statements note).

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

Code note, as stated on 2026-12-16 (not a claim about code read for this sheet): under the new line
search hven evaluates WB06 (19) and (23) (W&B05 (9) and (18)) in `α/α_max` units, which makes the left side of (19)
too small by `α_max^{s_φ−1}`; a fix to absolute `α` was stated to be in progress on 2026-12-16. The asserts
above target the absolute-units model and will not hold until that fix lands.

## (d) `GlobalizationProofs/IpmV021A7.lean` — the conformed rule, WB06 A-7 (repair round 2 2026-12-17; reviewed 2026-12-17; code pin `f17626a06`)

Exact reals; the code's comparisons are floating point (rule 7). The rule is active under the
experimental key `ipm.line_search_alpha_min` only. Off it the filter update is "every h-type accept
augments"; the untested rung of the capped ladder is committed only with restoration off
(`switching_acceptance.h:104-108`), otherwise recovery takes the exhausted ladder (`Filter.commitFb`);
no row here covers those outcomes, nor the code's ladder stop at `kLineSearchMaxTrials` before
`α_min` (then restoration; `CommitA7.restore` does not cover it).

| Hypothesis / conclusion | Assert or test shape | Assertable? |
|---|---|---|
| `A7Keep` / `CommitA7.ladderKeep`/`ladderAug`/`socKeep`/`socAug` | after every accept the filter is augmented iff NOT ((19) without the θ_min gate AND (20)) at the accepted step (SOC: at `α_{k,0}` with the original slope, the corrected point's measures) (`ipm_solver_globalization.cpp:2308`, `:2333-2336`, `:2671-2706`) | yes (trace: record (19) ungated, (20), and whether the filter grew) |
| the new case (`ladderKeep_closed_gate`) | an accept at `θ_k > θ_min` by (18) with (19) and (20) true leaves the filter unchanged | yes (trace) |
| `AccG` evaluability (N1) | as `ipm-ls-termination-targets.md`, repair round 2 | yes |
| `v021A_T1`, `v021A_T1_mono` | as `v021S_T1`: after every unlabelled commit the iterate is not in the updated filter; `θ < θ_max` | yes (filter membership after the commit) |
| `v021A_no_cycle`, `v021A_theta_tendsto` (`0 ≤ θ_min`, `hfin`, IL1, IL3, IL4) | as (c) | as (c) |
| `v021A_theorem2` (`0 < θ_min`; IL1–IL4, IL7θ, IL7φ; NEW `hcoh`) | as `v021S_theorem2`, plus `hcoh`: at `θ_k ≤ θ_min` every trial in `(0, 1]` the ungated test would accept is evaluable | `hcoh`: NOT assertable as stated (it quantifies over untried steps); the rest as (c) |

## (e) `GlobalizationProofs/IpmV021Gated.lean` — the stricter filter update (2026-12-17; REVIEWED 2026-12-17; code pin `b9d121bbd`)

The rule selected by `ipm.filter_augment_above_theta_min` (experimental key 27, off by default;
the stricter update), with `ipm.line_search_alpha_min` on (the key is refused without it,
`src/ipm/ipm_options.cpp:373-380`). Every row below is pinned at `b9d121bbd`; the key's wiring is
`src/ipm/ipm_solver.cpp:1269-1278` (`set_published_filter_augmentation(!key)` only under
`ipm.line_search_alpha_min`). Acceptance, `α_min`, second-order correction and restoration are (d)'s; only the update
differs. Exact reals; the code's comparisons are floating point (rule 7).

| Hypothesis / conclusion | Assert or test shape | Assertable? |
|---|---|---|
| `CaseIKeep` / `CommitGated` (`CommitK` at `CaseIKeep`) | after every accept the filter is augmented iff the accept was NOT by Case I (`θ_k ≤ θ_min`, (19), (20)); with `θ_min > 0` every Case-II accept augments | after every accept the filter grew iff the accept was H-type (`ipm_solver_globalization.cpp:2321-2341`: verdict = flag AND ungated (19) AND (20), flag false with the key on, so false), and stayed unchanged iff it was F-type (gated (19) and (20): `:2304-2312`); the split is `:2707-2711` (`h_type && !verdict`); an accepted second-order correction is judged the same way at the original step and slope (`:1795-1803`) | yes (trace: record `θ_k`, θ_min, the accept type and whether the filter grew) |
| where the rules differ (`commitGated_closed_aug`) | an accept at `θ_k > θ_min` augments the filter even when (19) and (20) hold (under (d) it would not) | an H-type accept (`ipm_solver_globalization.cpp:2321-2341`) with the key on and ungated (19), (20) true still augments (`:2707-2711`); with the key off the same accept leaves the filter unchanged (`:2333-2337`) | yes (trace) |
| where the rules agree (`commitK_open_commitA7`, `commitA7_open_commitK`) | at `θ_k ≤ θ_min` the filter update equals (d)'s | at `θ_k ≤ θ_min` the ungated and gated (19) coincide, so the key-off and key-on verdicts agree (`ipm_solver_globalization.cpp:2304-2312`, `:2333-2337`); the key changes the verdict only above `θ_min` (`filter_acceptance.h:116-122`) | yes (trace, both options on the same run prefix) |
| `v021G_T1`, `v021G_T1_mono` | as `v021A_T1`, on the stricter rule: after every unlabelled commit the iterate is not in the updated filter (the augmenting branch stores the current pair, `ipm_solver_globalization.cpp:2707-2711`; the keep branch is only taken after (19), (20)) | as (d) |
| `v021G_no_cycle`, `v021G_theta_tendsto` (`0 ≤ θ_min`, `hfin`, IL1, IL3, IL4) | as (d); the filter update they read is the one anchored in the first row (`src/ipm/ipm_solver.cpp:1269-1278`, `ipm_solver_globalization.cpp:2707-2711`) | as (d) |
| `v021G_theorem2` (`0 < θ_min`, `hcoh`, IL1–IL4, IL7θ, IL7φ) | as `v021A_theorem2`; the update is the one anchored in the first row (`ipm_solver_globalization.cpp:2304-2341`, `:2707-2711`) | `hcoh`: NOT assertable as stated; the rest as (c) |
