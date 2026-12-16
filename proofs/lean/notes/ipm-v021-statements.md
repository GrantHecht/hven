# v0.2.1 IPM statements: never-commit soundness (a), inertia-free descent (b)

Status: **statements first, for the lead's review. UNREVIEWED. Nothing here is proved.** Every
signature below type-checks against the tree at tag v0.2.0 (`ef0cc6796`) in a scratch file with
`sorry` bodies (never committed). The blocks below abbreviate those signatures: implicit binders
and repeated hypotheses are elided (`(hstat)`, `…same…`). Code anchors are at `ef0cc6796`. The v0.2.1 branch
`v021-ipm-fallback` is not pushed, so the v0.2.1 rule is modelled ABSTRACTLY and no v0.2.1 code
fact is cited. Papers are cited by section or equation number only. WB05 = Wächter & Biegler 2005
(held). WB06 = the IPOPT paper, not held: every WB06 citation is UNVERIFIED-AGAINST-SOURCE.
CPLP82 = the watchdog paper (held). CZ = Chiang & Zavala, not held on this machine.

## (a) Never-commit soundness for the v0.2.1 IPM rule

**The rule, abstract.** Every committed transition is a ladder accept at a rung `r^j ≥ α_min`, a
restoration exit, or one of four labelled exceptions. All other commits are forbidden: there is
no `commitFb`. The filter state is `Set (ℝ × ℝ)` exactly as in `Filter.lean` (open region, T0).

```lean
namespace GlobalizationProofs.IpmV021
abbrev FSt (X : Type) := St X (Set (ℝ × ℝ))
inductive Exc | tiny | relax | revert | soft
variable {X : Type} (P : FilterParams) (η : ℝ) (D : LSData X)

inductive Commit (r : ℝ) (αmin : X → ℝ) (ExcOK : Exc → FSt X → FSt X → Prop) :
    Option Exc → FSt X → FSt X → Prop
  | ladderF (st) (j : ℕ) (hmin : αmin st.x ≤ r ^ j)
      (hfirst : ∀ i < j, ¬ Acceptable (P.strategy P.openRegion) η D st (r ^ i))
      (h : FStep (P.strategy P.openRegion) η D st (r ^ j)) :
      Commit r αmin ExcOK none st ⟨D.trial st.x (r ^ j), st.s⟩
  | ladderH (st) (j : ℕ) (hmin : αmin st.x ≤ r ^ j) (hfirst : …same…)
      (h : HStep (P.strategy P.openRegion) D st (r ^ j)) :
      Commit r αmin ExcOK none st ⟨D.trial st.x (r ^ j), st.s ∪ P.openRegion (curM D st)⟩
  | restore (st) (y : X) (hθ : 0 < (curM D st).θ)
      (hrej : ∀ j : ℕ, αmin st.x ≤ r ^ j → ¬ Acceptable (P.strategy P.openRegion) η D st (r ^ j))
      (hm : (D.meas y).pair ∉ st.s) (hp : P.suffRed (curM D st) (D.meas y)) :
      Commit r αmin ExcOK none st ⟨y, st.s ∪ P.openRegion (curM D st)⟩
  | exc (e : Exc) (st st') (h : ExcOK e st st') : Commit r αmin ExcOK (some e) st st'

def LRun (r) (αmin) (ExcOK) (lab : ℕ → Option Exc) (seq : ℕ → FSt X) : Prop :=
  ∀ k, Commit P η D r αmin ExcOK (lab k) (seq k) (seq (k + 1))

def NamedExc (tiny : X → Prop) (relaxOK : X → X → Prop) (snap : FSt X → X → Prop)
    (soft : X → X → Prop) : Exc → FSt X → FSt X → Prop
  | .tiny, st, st' => tiny st.x ∧ st'.x = D.trial st.x 1 ∧
      (st'.s = st.s ∨ st'.s = st.s ∪ P.openRegion (curM D st))      -- CHECK WB06 §3.9
  | .relax, st, st' => relaxOK st.x st'.x ∧ st'.s = st.s
  | .revert, st, st' => snap st st'.x ∧ (st'.s = st.s ∨ P.Shrink st.s st'.s)
  | .soft, st, st' => soft st.x st'.x ∧
      (st'.s = st.s ∪ P.openRegion (curM D st) ∨ st'.s = st.s)      -- entry ∨ continuation

def ShapeOK (ExcOK : Exc → FSt X → FSt X → Prop) : Prop := ∀ e st st', ExcOK e st st' →
  (∃ G, FilterParams.UpClosed G ∧ st'.s = st.s ∪ G) ∨ P.Shrink st.s st'.s
```

**Survives VERBATIM** on every run, or tail of a run, whose labels are all `none`, because
`commit_none_ref` makes such a run an `IsRun (FilterRef P η D)`:
- `Core.lean`: `refStep_preserves`, `refRun_invariant`, `refStep_dichotomy`, `restoreFb_sound`.
- `Filter.lean`: `T1_filter_invariant` (all four parts), `filter_step_cases`, `filter_no_cycle`,
  `FilterParams.strategy_lawful`, `self_mem_openRegion`, `T0_closed_region_not_lawful`.
- `FilterEvents.lean`: `filter_no_cycle_of_member`, `filter_no_cycle_tail`, `T1_after_restart`,
  `FilterParams.shrink_keeps`, `shrink_not_monotone`.
- `FilterFeasibility.lean`: `filter_step_class`, `filter_separation`, `filter_aug_finite`,
  `WB_theorem1`.
- `AlphaMin.lean`: `alphaMin`, `switching_iff`, `alphaMin_no_switching`, `alphaMin_models_fail`,
  `alphaMin_pos`, `backtracking_finite`. These make the α_min trigger legitimate (WB05 §2.3 (a),
  (b)). `FunnelConvergence.lean`: `wb_cert`, and `wb_cert_alphaMin`, whose `hα` the ladder now
  supplies.
- `FilterCriticality.lean`: `wb_crit_run_theta_tendsto`, `wb_crit_run_pos_margin`,
  `wb_ladder_floor`, `wb_accept_window`, `wb_fTail_false`, `wb_fTail_crit_tendsto`,
  `wb_nonopt_eventually_fstep`, `wb_theorem2`. Of the **IL rows of `wb_theorem2`**:
  - IL1 (`hL1`), IL2's certificate clause, IL3 (`hlin`, `hslope`), IL4 (`hL4`), IL7θ and IL7φ are
    oracle and problem rows. The rule does not touch them, and they are unchanged.
  - IL6 and IL6R are rule rows that v0.2.0 violates (F3, `wb_cap_cost_theta_stall_exists`).
    `v021_criticality_run` discharges them **by construction**.
  - IL2's `αmin` clause is discharged by `alphaMin_le_IL2` when α_min is (18).
- `IpmFilterBudget.clears_eventually_stop`, if v0.2.1 keeps the clear heuristic. A clear is a
  `Shrink`, which `ShapeOK` admits.

**New statements** (kind B, about the rule; each is a conditional schema where marked):

```lean
theorem namedExc_shape (tiny relaxOK snap soft) : ShapeOK P (NamedExc P D tiny relaxOK snap soft)
theorem commit_none_ref (hr0 : 0 < r) (h : Commit P η D r αmin ExcOK none st st') :
    FilterRef P η D st st'
theorem filterRef_lands_admissible (h : FilterRef P η D st st') : (curM D st').pair ∉ st'.s
theorem v021_T1 (hr0 : 0 < r) (hshape : ShapeOK P ExcOK) (hrun : LRun P η D r αmin ExcOK lab seq)
    (h0 : FilterInit P D (seq 0)) (k : ℕ) :
    FilterParams.UpClosed (seq k).s ∧ P.F0 ⊆ (seq k).s ∧
      (lab k = none → (curM D (seq (k+1))).pair ∉ (seq (k+1)).s ∧ (curM D (seq (k+1))).θ < P.θmax)
theorem v021_T1_mono (haug : ∀ e st st', ExcOK e st st' →
      ∃ G, FilterParams.UpClosed G ∧ st'.s = st.s ∪ G)
    (hrun : LRun P η D r αmin ExcOK lab seq) (k : ℕ) : ∀ j ≤ k, (seq j).s ⊆ (seq k).s
theorem v021_no_cycle (hη : 0 < η) (hr0 : 0 < r) (hrun : LRun P η D r αmin ExcOK lab seq)
    (hfin : ∃ K, ∀ k ≥ K, lab k = none)                                   -- conditional schema
    (hL4 : ∀ k, (curM D (seq k)).θ = 0 → ∀ α, 0 < α → D.model (seq k).x α < 0) :
    ¬ ∃ K p, 0 < p ∧ ∀ k ≥ K, (curM D (seq (k + p))).pair = (curM D (seq k)).pair
theorem WB_theorem1_from (hη : 0 < η) (hM : 0 < M) (hlin : D.Linear s)
    (hrun : IsRun (FilterRef P η D) seq) (hF0 : P.F0 ⊆ (seq 0).s)
    (hup : FilterParams.UpClosed (seq 0).s) (hm0 : (curM D (seq 0)).pair ∉ (seq 0).s)
    (hbdd : ∃ L, ∀ k, L ≤ (curM D (seq k)).φ) (hslope : ∀ k, |s (seq k).x| ≤ M) :
    Tendsto (hSeq D seq) atTop (𝓝 0)
theorem v021_theta_tendsto (hη) (hM) (hlin) (hr0) (hshape : ShapeOK P ExcOK) (hrun)
    (h0 : FilterInit P D (seq 0)) (hfin : ∃ K, ∀ k ≥ K, lab k = none)       -- conditional schema
    (hbdd) (hslope) : Tendsto (hSeq D seq) atTop (𝓝 0)
theorem v021_criticality_run (Dc : CritData X) (hr0 : 0 < r) (hr1 : r < 1)
    (hαpos : ∀ x, 0 < (Dc.toLS.meas x).θ → 0 < αmin x)
    (hrun : LRun P η Dc.toLS r αmin ExcOK (fun _ => none) seq) :
    ∃ R : CriticalityRun (P.strategy P.openRegion) η Dc, R.seq = seq ∧
      (∀ k, ∃ j, R.Δ k = r ^ j ∧ ∀ i < j, ¬ Acceptable (P.strategy P.openRegion) η Dc.toLS (R.seq k) (r ^ i)) ∧
      (∀ k, R.kind k = .restore → ∀ j : ℕ, αmin (R.seq k).x ≤ r ^ j →
        ¬ Acceptable (P.strategy P.openRegion) η Dc.toLS (R.seq k) (r ^ j))
theorem alphaMin_le_IL2 (hγα0 : 0 < γα) (hγα1 : γα ≤ 1) (hθ : 0 ≤ θ) (hε₂ : 0 < ε₂)
    (hcert : ε₂ ≤ -s) : P.alphaMin γα θ s ≤ P.δ * θ ^ P.sθ / ε₂ ^ P.sφ
```

`filterRef_lands_admissible` needs no hypothesis on the source state. The proof of
`strategy_lawful.update_member` never reads the current point's membership. This is what restarts
T1 (i) one step after any exception. `WB_theorem1_from` restates `WB_theorem1` from an admissible,
up-closed start containing `F_0` in place of `FilterInit`; the proof is a reprise. `hcert` is IL2's
certificate under IL3 linearity: `ε₂α ≤ −αs` gives `ε₂ ≤ −s`.

**Hypotheses and satisfiability (rule 6).**
- `hr0`, `hr1`: the divisor (`backtrack_divisor > 1`; v0.2.0 default `r = 1/2`).
- `hαpos`: discharged by `alphaMin_pos` for `αmin x = P.alphaMin γα θ(x) gd(x)`, from the same
  `dirderiv` model (IL3).
- `hshape`: discharged for `NamedExc` by `namedExc_shape`.
- `hfin` (finitely many exceptions) is THE hard hypothesis. It is gated per μ-phase, as F9 scopes
  `wb_theorem2`. It is not established for any v0.2.1 code; see the cost table.
- `hbdd`, `hslope`, `hlin`, `hL4`: IL1, IL3, IL4, with their existing satisfiability notes
  (`notes/filter-criticality-statements.md` §4).
- Consistency model (rule 5), owed by the proof push: one run carrying one exception of each kind,
  then reference steps, with `hfin` holding.

**Cost of each exception.**

| Exception | Breaks | Survives | Replaces it |
|---|---|---|---|
| tiny (WB06 §3.9) | the target is not filter-tested: T1 (i), (iv) fail there, and the step is not a `RefStep`, so `wb_theorem2`'s classification fails | T1 (ii), (iii), `F0 ⊆` (filter unchanged or augmented) | H-TINY: finitely many tiny steps per phase (`v021_no_cycle`, `v021_theta_tendsto`), or tiny ⇒ μ-event (a phase boundary; `T1_after_restart` restarts T1). CHECK WB06 §3.9: is the filter tested or augmented, and does μ update? |
| watchdog relax | T1 (i), (iv) at the target | (ii), (iii) (filter unchanged) | H-WD-FIN: finitely many activations per phase. v0.2.0's machine bounds relaxed commits per activation by `M − 1` (`IpmWatchdog.window_closes`, `relax_characterized`), but activations only by the budget (`arming_consec_lb`). A macro-step lemma collapsing one episode is NOT stated |
| watchdog revert | T1 (ii) under rollback (`shrink_not_monotone`); it repeats one earlier pair | (i) if the snapshot was a `none`-target and nothing added since arming excludes it (`filterRef_lands_admissible`); (iii) (`shrink_keeps`) | H-WD-FIN. Under v0.2.1 never-commit, IR-4's W1 caveat (the snapshot as an unaccepted drift point) disappears whenever the arming iterate is a ladder target |
| soft restoration (filter augmented at entry) | T1 (i), (iv) at targets (a primal-dual-error test, not a filter test); `filter_aug_finite` needs membership at later augmenting sources | (ii), (iii), `F0 ⊆`. Entry augmentation forbids the entry pair afterwards when θ > 0 (`self_mem_openRegion`) | H-SOFT-FIN: finitely many soft steps per phase. Section number for soft restoration in WB06: UNVERIFIED |

**The ladder costs nothing:** a ladder commit is a `RefStep` plus `α ≥ α_min`, a sub-relation.

**v0.2.0 facts at `ef0cc6796`** (the gap v0.2.1 closes; nothing about v0.2.1 is claimed):
- The ladder is capped: `max_line_search_backtracks = 2` (`include/hven/ipm/ipm_options.h:257`),
  the ladder starts at `alpha = 1.0` (`src/ipm/ipm_solver_globalization.cpp:1045`), and
  `XSL += alpha * DXSL` commits (`src/ipm/ipm_solver.cpp:5200`).
- (18) is not implemented (`include/hven/detail/ipm/globalization/switching_acceptance.h:80-87`).
- No tiny-step state (`include/hven/detail/ipm/monitored_governor.h:75-77`).
- Watchdog `T = 10`, `M = 3` (`include/hven/detail/ipm/globalization/watchdog.h:25-26`).
- The soft feasibility pre-stage commits the full fraction-to-boundary step under a
  primal-dual-error reduction test, not a filter test (`src/ipm/ipm_solver.cpp:4914-4937`).

**Unexercised regimes / not covered.**
- Termination of the ladder at θ = 0, where `alphaMin` can be 0; WB05 Lemma 4 / IL4 territory.
- A `wb_theorem2` tail form: needs `CriticalityRun` from an admissible start; not stated.
- Infinitely many exceptions of any kind. No macro-step or near-stay lemma is stated.
- Cross-μ behaviour (F9), the funnel (only the filter is modelled), SOC, eval-error rejections
  (F7), and what v0.2.1's relaxed criterion, snapshot and soft test are (free predicates here).
- Exact reals throughout: no tolerance on the filter test, θ, or α_min (rule 7).

## (b) Inertia-free descent (the Chiang–Zavala test)

**Claim: pure linear algebra.** Nothing below needs symmetry, definiteness or inertia of `H`. The
scalar core and `slope_identity`, `inertiaFree_bound_general` and `deltaC_test_admits_ascent` were
checked TRUE by a scratch proof (not committed). The rest are one-line corollaries.

**hven's convention at `ef0cc6796`** (variant σ = +1, with an optional −δ_c block):
- The solve is `kkt_sol_.solve(RHS, DXSL)` then `DXSL = -DXSL` (`src/ipm/ipm_solver.cpp:4477`,
  `:4525`), so `K·DXSL = −RHS`.
- RHS primal block: `∇f + Jᵀλ` plus the μ-form bound terms (`:3456-3459`). Slack block:
  `λ_I − μ/s` (`include/hven/detail/barrier/barrier_math.h:115-118`). Together these are
  `∇φ_μ + Jᵀλ` in the `(x, s)` space.
- Slack column coefficient `+1` (`include/hven/detail/model/non_linear_program.h:767`).
- The slack row reads `(λ_I/s)·ds + dλ_I = −R` (`barrier_math.h:88-91`). So the stationarity row
  is `H d + Jᵀ Δλ = −(∇φ_μ + Jᵀλ)`, with the Lagrangian `+λᵀc` and `λ⁺ = λ + Δλ`.
- `(2,2)` block: 0, or `−δ_c I` once engaged. `PerturbC(−dual_shift)`
  (`src/ipm/ipm_solver.cpp:2107-2113`; `non_linear_program.h:793-810`) gives
  `J d − δ_c Δλ = −c`.
- **δ_c engages in the guard's regime.** Classic mode engages it on `Singular() || neigs < m`,
  a signal the code attributes to, among other things, a masked rank deficiency from Pardiso's
  static pivot perturbation (`:2116-2126`). Proximal mode applies it up front whenever it is
  available (`:2139-2156`).

**Statements** (`namespace GlobalizationProofs.IpmInertiaFree`, `open Matrix`; `H` stands for
`W + Σ + δ_w I` as ONE matrix):

```lean
theorem inertiaFree_scalar {a gd t κ dd : ℝ} (hgd : gd = -a + t)
    (htest : κ * dd ≤ a + max (-t) 0) : gd ≤ -κ * dd + max t 0
theorem slope_identity (H : Matrix (Fin n) (Fin n) ℝ) (J : Matrix (Fin m) (Fin n) ℝ)
    (g d e₁ : Fin n → ℝ) (c lam dlam e₂ : Fin m → ℝ) {σ δc : ℝ} (hσ : σ * σ = 1)
    (hstat : H *ᵥ d + σ • (Jᵀ *ᵥ dlam) = -(g + σ • (Jᵀ *ᵥ lam)) + e₁)
    (hfeas : J *ᵥ d - (σ * δc) • dlam = -c + e₂) :
    g ⬝ᵥ d = -(d ⬝ᵥ (H *ᵥ d)) + σ * ((lam + dlam) ⬝ᵥ c) - δc * ((lam + dlam) ⬝ᵥ dlam)
      + e₁ ⬝ᵥ d - σ * ((lam + dlam) ⬝ᵥ e₂)
theorem inertiaFree_descent (hstat : H *ᵥ d + Jᵀ *ᵥ dlam = -(g + Jᵀ *ᵥ lam)) (hfeas : J *ᵥ d = -c)
    (htest : κ * (d ⬝ᵥ d) ≤ d ⬝ᵥ (H *ᵥ d) + max (-((lam + dlam) ⬝ᵥ c)) 0) :
    g ⬝ᵥ d ≤ -κ * (d ⬝ᵥ d) + max ((lam + dlam) ⬝ᵥ c) 0
theorem inertiaFree_descent_feasible (hstat) (hfeas : J *ᵥ d = 0)
    (htest : κ * (d ⬝ᵥ d) ≤ d ⬝ᵥ (H *ᵥ d)) : g ⬝ᵥ d ≤ -κ * (d ⬝ᵥ d)
theorem inertiaFree_strict (hκ : 0 < κ) (hd : d ≠ 0) (hstat) (hfeas : J *ᵥ d = 0)
    (htest : κ * (d ⬝ᵥ d) ≤ d ⬝ᵥ (H *ᵥ d)) : g ⬝ᵥ d < 0
theorem inertiaFree_descent_of_nonpos (hstat) (hfeas : J *ᵥ d = -c)
    (hsign : (lam + dlam) ⬝ᵥ c ≤ 0) (htest) : g ⬝ᵥ d ≤ -κ * (d ⬝ᵥ d)
theorem inertiaFree_bound_sigma (hσ : σ = 1 ∨ σ = -1)
    (hstat : H *ᵥ d + σ • (Jᵀ *ᵥ dlam) = -(g + σ • (Jᵀ *ᵥ lam))) (hfeas : J *ᵥ d = -c) (htest) :
    g ⬝ᵥ d ≤ -κ * (d ⬝ᵥ d) + max (-((lam + dlam) ⬝ᵥ c)) 0 + σ * ((lam + dlam) ⬝ᵥ c)
theorem inertiaFree_bound_general (hδc : 0 ≤ δc)
    (hstat : H *ᵥ d + Jᵀ *ᵥ dlam = -(g + Jᵀ *ᵥ lam) + e₁)
    (hfeas : J *ᵥ d - δc • dlam = -c + e₂) (htest) :
    g ⬝ᵥ d ≤ -κ * (d ⬝ᵥ d) + max ((lam + dlam) ⬝ᵥ c) 0 + δc / 4 * (lam ⬝ᵥ lam)
      + e₁ ⬝ᵥ d - (lam + dlam) ⬝ᵥ e₂
theorem inertiaFree_descent_Jd (hstat : H *ᵥ d + Jᵀ *ᵥ dlam = -(g + Jᵀ *ᵥ lam) + e₁)
    (htest : κ * (d ⬝ᵥ d) ≤ d ⬝ᵥ (H *ᵥ d) + max ((lam + dlam) ⬝ᵥ (J *ᵥ d)) 0) :
    g ⬝ᵥ d ≤ -κ * (d ⬝ᵥ d) + max (-((lam + dlam) ⬝ᵥ (J *ᵥ d))) 0 + e₁ ⬝ᵥ d
theorem deltaC_test_admits_ascent : ∃ (H J : Matrix (Fin 1) (Fin 1) ℝ) (g d lam dlam : Fin 1 → ℝ)
    (δc κ : ℝ), 0 < δc ∧ 0 < κ ∧ H *ᵥ d + Jᵀ *ᵥ dlam = -(g + Jᵀ *ᵥ lam) ∧
      J *ᵥ d - δc • dlam = -(0 : Fin 1 → ℝ) ∧
      κ * (d ⬝ᵥ d) ≤ d ⬝ᵥ (H *ᵥ d) + max (-((lam + dlam) ⬝ᵥ (0 : Fin 1 → ℝ))) 0 ∧ 0 < g ⬝ᵥ d
theorem shipped_slope_identity (J : Matrix (Fin m) (Fin n) ℝ) (g d : Fin n → ℝ) (lam : Fin m → ℝ) :
    (g + Jᵀ *ᵥ lam) ⬝ᵥ d = g ⬝ᵥ d + lam ⬝ᵥ (J *ᵥ d)
```

All are new statements, and all are pure linear algebra; none is a conditional schema. The
derived bounds, with `g = ∇φ_μ` and `λ⁺ = λ + Δλ`:
- `c = 0`, `δ_c = 0`: `∇φ_μᵀd ≤ −κ·dᵀd`, which is strictly negative for `κ > 0`, `d ≠ 0`.
- `c ≠ 0`, `δ_c = 0`: `∇φ_μᵀd ≤ −κ·dᵀd + max((λ⁺)ᵀc, 0)`, and `≤ −κ·dᵀd` whenever `(λ⁺)ᵀc ≤ 0`.
- `δ_c > 0`, test read on `c`: an extra `−δ_c(λ⁺)ᵀΔλ ≤ (δ_c/4)‖λ‖²`. **Descent is lost even at
  `c = 0`.** `deltaC_test_admits_ascent`, a RULE-LEVEL countermodel, has `H = J = δ_c = κ = 1`,
  `λ = 10`, `g = −1`, so `d = Δλ = −9/2` and `∇φᵀd = 9/2 > 0`, with the test passing.
- Repair: read the test on `c̃ := −J d`. `inertiaFree_descent_Jd` then needs only the
  stationarity row, so δ_c and the feasibility residual drop out.
- Wrong sign (σ = −1, test as quoted): the max term no longer compensates; the bound is
  `−κ·dᵀd + max(−t, 0) − t` with `t = (λ⁺)ᵀc`.

**Hypotheses and satisfiability (rule 6).**
- `hstat`/`hfeas` are the system hven solves. They hold exactly only for an exact solve. Under
  Pardiso's pivot perturbation they hold up to residuals `e₁`, `e₂`, which are measurable (the solve
  residual), so `inertiaFree_bound_general` is the honest form.
- `htest` is the guard itself, with κ > 0 a named tuning constant.
- Consistency witnesses: `n = m = 1`, `H = 2`, `J = 1`, `λ = 0`, `g = −1`, `c = −1`, `d = 1`,
  `Δλ = −1`, `κ = 1`; every hypothesis of `inertiaFree_descent` holds and the bound reads
  `−1 ≤ 0`. A feasible witness: `n = 2`, `m = 1`, `J = [1 0]`, `H = I`, `d = (0, 1)`, `Δλ = 0`,
  `g = (0, −1)`.

**Rule 8 (same quantity).** The test must read the following:
- the RAW solve output, before the far-slack multiplier override (`ipm_solver.cpp:4530-4538`)
  and before fraction-to-boundary scaling (`:4625-4627`);
- the same `H` that was assembled;
- the same RHS constraint block `c` the solve used;
- `d` over the full `(x, s)` primal.

With `c = 0` and `δ_c = 0`, the shipped `dirderiv` (`ipm_solver_globalization.cpp:1043`) equals
`∇φ_μᵀd` (`shipped_slope_identity`). Otherwise it differs by `λᵀJd`, which is IC-2's misfit.

**CHECK AGAINST CZ eq. (28)** (the paper is not on this machine; the bound is derived from the
stated system only):
1. The sign of λ in the stationarity row (σ), and hence of `(λ⁺)ᵀc` inside the max.
2. Whether `λ⁺` is `λ + Δλ` from the full, unscaled step.
3. Whether the test matrix includes Σ and δ_w, as the lead's quote does.
4. Whether CZ carry a `−δ_c I` block, and whether their test reads `c`, `J d`, or `c − δ_cΔλ`.
5. The norm and space of `κ·dᵀd`: Euclidean, and over x only or `(x, s)`.
6. Whether CZ's conclusion is about `∇φ_μᵀd` or about a merit or model slope.

**Unexercised regimes / not covered.**
- The bound-multiplier condensation and the nested l1 restoration's condensed rows
  (`l1_restoration.h`).
- SOC directions.
- Far-slack rows, where the assembled diagonal is not `λ/s` (`barrier_math.h:88-91`).
- How often the test passes, and any inertia statement.
- Floating point beyond the residuals `e₁`, `e₂`.
