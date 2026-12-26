# v0.2.1 IPM statements: never-commit soundness (a), inertia-free descent (b)

Status: **statements APPROVED 2026-12-16; all PROVED on branch `mac/lean-v021-ipm-targets`;
REVIEWED 2026-12-16 (checked @ `4a72eea70`). The
review @ `eaedfd930` signed off subject to riders 1–4, applied as recorded in "Review riders
(review @ eaedfd930)" at the end; a scoped check accepted the rider-3
generalization at `eecce0761` (statements marked `-- CHANGED, rider 3` below); first-rung change @ `4a72eea70`: REVIEWED 2026-12-16 (checked @ `4a72eea70`) (statements
marked `-- CHANGED, first rung` below; see "First-rung change" at the end).** Reviewed means the statements
and prose are faithful as scoped, nothing more: not a solver-run convergence claim; a conditional
schema stays conditional. The approved statements are proved as stated, in
`GlobalizationProofs/IpmInertiaFree.lean` (b), `GlobalizationProofs/IpmV021Commit.lean` (a) and
`GlobalizationProofs/IpmV021Consistency.lean` (the rule-5 consistency model). The decisions
and the source-check resolutions are recorded in "Decisions and resolutions" at the end; the map
from each statement to its `module:theorem` is in "Proved: statement → theorem". One statement
gained a conjunct (`v021_criticality_run`, recorded there; accepted under rider 1), one
lost an unused hypothesis (`WB_theorem1_from`'s `hup`, rider 2), and the ladder was generalized
to rungs `αtop x · r^j` in absolute `α` (rider 3; the approved forms are the instance
`αtop = fun _ => 1`); no statement proved false. The blocks
below abbreviate the signatures: implicit binders and repeated hypotheses are elided (`(hstat)`,
`…same…`). Code anchors are at `ef0cc6796`. The v0.2.1 branch `v021-ipm-fallback` is not merged,
so the v0.2.1 rule is modelled ABSTRACTLY and no v0.2.1 code fact is cited or claimed. Papers are
cited by author-year and section or equation number only. WB05 = Wächter & Biegler 2005 (held).
WB06 = Wächter & Biegler 2006, the IPOPT implementation paper (§3.9 read for the review; the copy
used is outside the repo). CPLP82 = the watchdog paper (held). CZ16 = Chiang & Zavala 2016
(preprint; read for the review; the copy used is outside the repo).

## (a) Never-commit soundness for the v0.2.1 IPM rule

**The rule, abstract.** Every committed transition is a ladder accept at a rung
`αtop x · r^j` that is the first rung (`j = 0`, exempt from `α_min`) or `≥ α_min` (absolute step `α`, `trial x α = x + α d`; the ladder starts at
`αtop x`, the fraction-to-boundary step `α_max`, `0 < αtop x ≤ 1`), a
restoration exit, or one of four labelled exceptions. All other commits are forbidden: there is
no `commitFb`. The filter state is `Set (ℝ × ℝ)` exactly as in `Filter.lean` (open region, T0).

```lean
namespace GlobalizationProofs.IpmV021
abbrev FSt (X : Type) := St X (Set (ℝ × ℝ))
inductive Exc | tiny | relax | revert | soft
variable {X : Type} (P : FilterParams) (η : ℝ) (D : LSData X)

-- CHANGED, rider 3: `αtop`, rungs `αtop st.x * r ^ j` (the approved form is `αtop = fun _ => 1`)
-- CHANGED, first rung: `hmin` and `hrej` exempt `j = 0` from `α_min`
inductive Commit (r : ℝ) (αtop αmin : X → ℝ) (ExcOK : Exc → FSt X → FSt X → Prop) :
    Option Exc → FSt X → FSt X → Prop
  | ladderF (st : FSt X) (j : ℕ) (hmin : j = 0 ∨ αmin st.x ≤ αtop st.x * r ^ j)
      (hfirst : ∀ i < j, ¬ Acceptable (P.strategy P.openRegion) η D st (αtop st.x * r ^ i))
      (h : FStep (P.strategy P.openRegion) η D st (αtop st.x * r ^ j)) :
      Commit r αtop αmin ExcOK none st ⟨D.trial st.x (αtop st.x * r ^ j), st.s⟩
  | ladderH (st : FSt X) (j : ℕ) (hmin : j = 0 ∨ αmin st.x ≤ αtop st.x * r ^ j)
      (hfirst : ∀ i < j, ¬ Acceptable (P.strategy P.openRegion) η D st (αtop st.x * r ^ i))
      (h : HStep (P.strategy P.openRegion) D st (αtop st.x * r ^ j)) :
      Commit r αtop αmin ExcOK none st
        ⟨D.trial st.x (αtop st.x * r ^ j), st.s ∪ P.openRegion (curM D st)⟩
  | restore (st : FSt X) (y : X) (hθ : 0 < (curM D st).θ)
      (hrej : ∀ j : ℕ, (j = 0 ∨ αmin st.x ≤ αtop st.x * r ^ j) →
        ¬ Acceptable (P.strategy P.openRegion) η D st (αtop st.x * r ^ j))
      (hm : (D.meas y).pair ∉ st.s) (hp : P.suffRed (curM D st) (D.meas y)) :
      Commit r αtop αmin ExcOK none st ⟨y, st.s ∪ P.openRegion (curM D st)⟩
  | exc (e : Exc) (st st' : FSt X) (h : ExcOK e st st') :
      Commit r αtop αmin ExcOK (some e) st st'

-- CHANGED, rider 3
def LRun (r : ℝ) (αtop αmin : X → ℝ) (ExcOK : Exc → FSt X → FSt X → Prop)
    (lab : ℕ → Option Exc) (seq : ℕ → FSt X) : Prop :=
  ∀ k, Commit P η D r αtop αmin ExcOK (lab k) (seq k) (seq (k + 1))

-- CHANGED, rider 3: the tiny step commits the full step `αtop x` (WB06 §3.9: `α_k^max`)
def NamedExc (αtop : X → ℝ) (tiny : X → Prop) (relaxOK : X → X → Prop)
    (snap : FSt X → X → Prop) (soft : X → X → Prop) : Exc → FSt X → FSt X → Prop
  | .tiny, st, st' => tiny st.x ∧ st'.x = D.trial st.x (αtop st.x) ∧
      (st'.s = st.s ∨ st'.s = st.s ∪ P.openRegion (curM D st))      -- WB06 §3.9: both kept open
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
  (b)). `FunnelConvergence.lean`: `wb_cert`, and `wb_cert_alphaMin`, whose `hα` the ladder
  supplies for every rung after the first. The first rung is exempt from `α_min`; `wb_cert`, with
  its slope bound, covers it.
- `FilterCriticality.lean`: `wb_crit_run_theta_tendsto`, `wb_crit_run_pos_margin`,
  `wb_ladder_floor`, `wb_accept_window`, `wb_fTail_false`, `wb_fTail_crit_tendsto`,
  `wb_nonopt_eventually_fstep`, `wb_theorem2`. Of the **IL rows of `wb_theorem2`**:
  - IL1 (`hL1`), IL2's certificate clause, IL3 (`hlin`, `hslope`), IL4 (`hL4`), IL7θ and IL7φ are
    oracle and problem rows. The rule does not touch them, and they are unchanged.
  - IL6 and IL6R are rule rows that v0.2.0 violates (F3, `wb_cap_cost_theta_stall_exists`).
    `v021_criticality_run` discharges them **by construction**, for ladders from 1 (`αtop ≡ 1`,
    rider 3).
  - IL2's `αmin` clause is discharged by `alphaMin_le_IL2` when α_min is (18).
- `IpmFilterBudget.clears_eventually_stop`, if v0.2.1 keeps the clear heuristic. A clear is a
  `Shrink`, which `ShapeOK` admits.

**New statements** (kind B, about the rule; each is a conditional schema where marked):

```lean
-- CHANGED, rider 3 (namedExc_shape … v021_theta_tendsto): `αtop` added, `hαtop : ∀ x, 0 < αtop x`
-- where a rung's positivity is used (`αtop ≤ 1` is not needed by any of them)
theorem namedExc_shape (αtop : X → ℝ) (tiny : X → Prop) (relaxOK : X → X → Prop)
    (snap : FSt X → X → Prop) (soft : X → X → Prop) :
    ShapeOK P (NamedExc P D αtop tiny relaxOK snap soft)
theorem commit_none_ref {r : ℝ} {αtop αmin : X → ℝ} {ExcOK : Exc → FSt X → FSt X → Prop}
    (hr0 : 0 < r) (hαtop : ∀ x, 0 < αtop x) {st st' : FSt X}
    (h : Commit P η D r αtop αmin ExcOK none st st') : FilterRef P η D st st'
theorem filterRef_lands_admissible (h : FilterRef P η D st st') : (curM D st').pair ∉ st'.s
theorem v021_T1 {r : ℝ} {αtop αmin : X → ℝ} {ExcOK : Exc → FSt X → FSt X → Prop}
    (hr0 : 0 < r) (hαtop : ∀ x, 0 < αtop x) (hshape : ShapeOK P ExcOK) {lab : ℕ → Option Exc}
    {seq : ℕ → FSt X} (hrun : LRun P η D r αtop αmin ExcOK lab seq) (h0 : FilterInit P D (seq 0))
    (k : ℕ) :
    FilterParams.UpClosed (seq k).s ∧ P.F0 ⊆ (seq k).s ∧
      (lab k = none → (curM D (seq (k + 1))).pair ∉ (seq (k + 1)).s ∧
        (curM D (seq (k + 1))).θ < P.θmax)
theorem v021_T1_mono {r : ℝ} {αtop αmin : X → ℝ} {ExcOK : Exc → FSt X → FSt X → Prop}
    (haug : ∀ e st st', ExcOK e st st' → ∃ G, FilterParams.UpClosed G ∧ st'.s = st.s ∪ G)
    {lab : ℕ → Option Exc} {seq : ℕ → FSt X} (hrun : LRun P η D r αtop αmin ExcOK lab seq)
    (k : ℕ) : ∀ j ≤ k, (seq j).s ⊆ (seq k).s
theorem v021_no_cycle (hη : 0 < η) {r : ℝ} (hr0 : 0 < r) {αtop αmin : X → ℝ}
    (hαtop : ∀ x, 0 < αtop x)
    {ExcOK : Exc → FSt X → FSt X → Prop} {lab : ℕ → Option Exc} {seq : ℕ → FSt X}
    (hrun : LRun P η D r αtop αmin ExcOK lab seq) (hfin : ∃ K, ∀ k ≥ K, lab k = none)  -- cond.
    (hL4 : ∀ k, (curM D (seq k)).θ = 0 → ∀ α, 0 < α → D.model (seq k).x α < 0) :
    ¬ ∃ K p, 0 < p ∧ ∀ k ≥ K, (curM D (seq (k + p))).pair = (curM D (seq k)).pair
theorem WB_theorem1_from (hη : 0 < η) (hM : 0 < M) (hlin : D.Linear s)
    (hrun : IsRun (FilterRef P η D) seq) (hF0 : P.F0 ⊆ (seq 0).s)
    (hm0 : (curM D (seq 0)).pair ∉ (seq 0).s)                         -- `hup` DROPPED, rider 2
    (hbdd : ∃ L, ∀ k, L ≤ (curM D (seq k)).φ) (hslope : ∀ k, |s (seq k).x| ≤ M) :
    Tendsto (hSeq D seq) atTop (𝓝 0)
theorem v021_theta_tendsto (hη : 0 < η) {M : ℝ} (hM : 0 < M) {s : X → ℝ}
    (hlin : D.Linear s) {r : ℝ} (hr0 : 0 < r) {αtop αmin : X → ℝ} (hαtop : ∀ x, 0 < αtop x)
    {ExcOK : Exc → FSt X → FSt X → Prop} (hshape : ShapeOK P ExcOK) {lab : ℕ → Option Exc}
    {seq : ℕ → FSt X}
    (hrun : LRun P η D r αtop αmin ExcOK lab seq) (h0 : FilterInit P D (seq 0))
    (hfin : ∃ K, ∀ k ≥ K, lab k = none)                                   -- conditional schema
    (hbdd : ∃ L, ∀ k, L ≤ (curM D (seq k)).φ) (hslope : ∀ k, |s (seq k).x| ≤ M) :
    Tendsto (hSeq D seq) atTop (𝓝 0)
-- CHANGED, rider 3: `hrun` pinned to `αtop ≡ 1` (NOT carried over; reason below)
-- CHANGED, first rung: the IL6R conjunct includes `j = 0`
theorem v021_criticality_run (Dc : CritData X) (hr0 : 0 < r) (hr1 : r < 1)
    (hαpos : ∀ x, 0 < (Dc.toLS.meas x).θ → 0 < αmin x)
    (hrun : LRun P η Dc.toLS r (fun _ => 1) αmin ExcOK (fun _ => none) seq) :
    ∃ R : CriticalityRun (P.strategy P.openRegion) η Dc, R.seq = seq ∧
      (∀ k, ∃ j, R.Δ k = r ^ j ∧ ∀ i < j, ¬ Acceptable (P.strategy P.openRegion) η Dc.toLS (R.seq k) (r ^ i)) ∧
      (∀ k, R.kind k = .restore → ∀ j : ℕ, (j = 0 ∨ αmin (R.seq k).x ≤ r ^ j) →
        ¬ Acceptable (P.strategy P.openRegion) η Dc.toLS (R.seq k) (r ^ j)) ∧
      (∀ k, R.kind k = .restore → ∃ N : ℕ, ∀ j : ℕ, αmin (R.seq k).x ≤ r ^ j → j < N)  -- ADDED
theorem alphaMin_le_IL2 (hγα0 : 0 < γα) (hγα1 : γα ≤ 1) (hθ : 0 ≤ θ) (hε₂ : 0 < ε₂)
    (hcert : ε₂ ≤ -s) : P.alphaMin γα θ s ≤ P.δ * θ ^ P.sθ / ε₂ ^ P.sφ
```

`filterRef_lands_admissible` needs no hypothesis on the source state. The proof of
`strategy_lawful.update_member` never reads the current point's membership. This is what restarts
T1 (i) one step after any exception. `WB_theorem1_from` restates `WB_theorem1` from an admissible
start containing `F_0` in place of `FilterInit`. The proof is not a reprise after all: it projects
the run onto filters grown from `F_0` (`projF`, always inside the run's filters, so every
acceptance test still passes; `filterRef_shrink_source`) and applies `WB_theorem1` to the
projection, which has the same points. The approved signature also carried
`hup : FilterParams.UpClosed (seq 0).s`, which that proof never uses; rider 2 dropped it (below).
`hcert` is IL2's certificate under IL3 linearity: `ε₂α ≤ −αs` gives `ε₂ ≤ −s`.

**Added conjunct (recorded, not a silent change).** `v021_criticality_run`'s approved signature
carried `hr1 : r < 1` and `hαpos`, which its three approved conclusions do not use. The proof
adds a fourth conjunct that uses them: every restoration rejects only finitely many rungs (there
is `N` with `α_min ≤ r^j ⇒ j < N`; `backtracking_finite`). The three approved conjuncts are
unchanged. **The fourth conjunct was accepted** (rider 1, review @ `eaedfd930`).

**The WB06 §3.9 rule row (ADDED by decision of 2026-12-16; PROVED, REVIEWED 2026-12-16).** A hypothesis on the
abstract rule set, named after WB06 §3.9, not a code fact. `ev k` marks commit `k` as the last of
its μ-phase (μ is reduced after it, or the run terminates):

```lean
def TinyRowWB06 (lab : ℕ → Option Exc) (ev : ℕ → Prop) : Prop :=
  ∀ k, lab k = some .tiny → ¬ ev k → lab (k + 1) = some .tiny → ev (k + 1)
theorem tiny_isolated_in_phase (hrow : TinyRowWB06 lab ev) (hph : ∀ k, a ≤ k → k < b → ¬ ev k)
    (hak : a ≤ k) (hkb : k + 1 < b) : ¬ (lab k = some .tiny ∧ lab (k + 1) = some .tiny)
theorem tiny_isolated_final_phase (hrow) (hph : ∀ k ≥ a, ¬ ev k) (hak : a ≤ k)
    (htiny : lab k = some .tiny) : lab (k + 1) ≠ some .tiny
theorem tiny_count_le (hrow) (hph : ∀ k ≥ a, ¬ ev k) (n : ℕ) :
    ((Finset.range n).filter (fun i => lab (a + i) = some .tiny)).card ≤ (n + 1) / 2
theorem tinyRow_not_hTiny : ∃ lab, TinyRowWB06 lab (fun _ => False) ∧
    ∀ K, ∃ k ≥ K, lab k = some .tiny                                   -- RULE-LEVEL
```

Within a phase, tiny labels are isolated and at most about half of the commits; but the
alternating run `tiny, none, tiny, …` satisfies the row with infinitely many tiny labels, so the
row does not discharge H-TINY.

**Hypotheses and satisfiability (rule 6).**
- `hr0`, `hr1`: the divisor (`backtrack_divisor > 1`; v0.2.0 default `r = 1/2`).
- `hαtop`: the ladder's top rung, the fraction-to-boundary step `α_max(x)`, is positive. The
  intended range is `0 < αtop x ≤ 1`; no carried theorem needs `αtop ≤ 1`.
- `hαpos`: discharged by `alphaMin_pos` for `αmin x = P.alphaMin γα θ(x) gd(x)`, from the same
  `dirderiv` model (IL3).
- `hshape`: discharged for `NamedExc` by `namedExc_shape`.
- `hfin` (finitely many exceptions) is THE hard hypothesis. It is gated per μ-phase, as F9 scopes
  `wb_theorem2`. It is not established for any v0.2.1 code; see the cost table. It packs H-TINY,
  H-WD-FIN and H-SOFT-FIN, so `v021_no_cycle` and `v021_theta_tendsto` are CONDITIONAL SCHEMAS
  (the word is in their docstring titles). **H-WD-FIN stays an unproved hypothesis** (decided
  2026-12-16; recorded as a gap on the code side).
- `hbdd`, `hslope`, `hlin`, `hL4`: IL1, IL3, IL4, with their existing satisfiability notes
  (`notes/filter-criticality-statements.md` §4).
- Consistency model (rule 5): DONE, `IpmV021Consistency:v021_consistent`, and
  `IpmV021Consistency:v021_consistent_fires` applies both conditional schemas to it. The witness:
  `γ_θ = γ_φ = 1/2`, `δ = 1`, `s_θ = 2`, `s_φ = 1`, `θ_max = 10`, `η = 1/2`, `r = 1/2`, `α_min`
  = (18) with `γ_α = 1/2` (value `1/4`), ladder top rung `αtop x = 1/8` at `x = 1/2` and `1/2`
  elsewhere; points `x ∈ ℝ`,
  `θ = |x|`, `φ = 0`, trial `x/2` for every `α`, linear model of slope 0. The run is
  `1 →tiny 1/2 →relax 1/4 →soft 1/8 →revert 1/2 →restore 1/16 → 1/32 → …` (the tiny step at the
  full step `αtop = 1/2`; ladder h-steps at rung `αtop·r^0 = 1/2 ≥ α_min = 1/4` forever, so every
  ladder commit uses a top rung `< 1`). `hfin` holds with `K = 4`, the WB06 §3.9 row holds, the
  soft entry augments the filter so that commit 4 rejects every rung (only the restoration exit is
  possible; there `α_min = 1/4 > αtop = 1/8`, so `hrej` ranges over the first rung only), and the revert target is inadmissible (T1 (i) genuinely fails at an exception
  target). Degenerate in the f-branch (`φ ≡ 0`, slope 0: no f-type commit, no active Armijo test).
  The trial point does not depend on `α`, so `αtop` enters only through `hmin`, `hrej`'s range and
  the tiny step's parameter (degenerate in that sense).
  NOT exercised: a first-rung ACCEPT with `α_min > αtop`, f-type commits, backtracking below rung `αtop·r^0`, a revert that shrinks the filter,
  a tiny step that augments the filter, several μ-phases, `v021_criticality_run` (all-`none`
  runs), and what v0.2.1's tiny/relaxed/snapshot/soft criteria are (free predicates, instantiated
  by point equalities).

**Cost of each exception.**

| Exception | Breaks | Survives | Replaces it |
|---|---|---|---|
| tiny (WB06 §3.9) | the target is not filter-tested: T1 (i), (iv) fail there, and the step is not a `RefStep`, so `wb_theorem2`'s classification fails | T1 (ii), (iii), `F0 ⊆` (filter unchanged or augmented) | H-TINY: finitely many tiny steps per phase (`v021_no_cycle`, `v021_theta_tendsto`). RESOLVED (WB06 §3.9, reading of 2026-12-16): the full step `α_max` is taken when the scaled step is below `10·ε_mach`; the section says nothing about a filter test or augmentation, so both stay open in `NamedExc.tiny`; TWO CONSECUTIVE tiny steps reduce μ (or terminate with a warning when μ ≤ tol/10). So an isolated tiny step is NOT a phase boundary and H-TINY stays a hypothesis. The rule row is `IpmV021Commit:TinyRowWB06`: tiny labels are isolated within a phase (`tiny_isolated_in_phase`, `tiny_isolated_final_phase`, `tiny_count_le`), and the row does NOT imply H-TINY (`tinyRow_not_hTiny`, RULE-LEVEL) |
| watchdog relax | T1 (i), (iv) at the target | (ii), (iii) (filter unchanged) | H-WD-FIN: finitely many activations per phase. v0.2.0's machine bounds relaxed commits per activation by `M − 1` (`IpmWatchdog.window_closes`, `relax_characterized`), but activations only by the budget (`arming_consec_lb`). A macro-step lemma collapsing one episode is NOT stated |
| watchdog revert | T1 (ii) under rollback (`shrink_not_monotone`); it repeats one earlier pair | (i) if the snapshot was a `none`-target and nothing added since arming excludes it (`filterRef_lands_admissible`); (iii) (`shrink_keeps`) | H-WD-FIN. Under v0.2.1 never-commit, IR-4's W1 caveat (the snapshot as an unaccepted drift point) disappears whenever the arming iterate is a ladder target |
| soft restoration (filter augmented at the start of the soft stage) | T1 (i), (iv) at targets (a primal-dual-error test, not a filter test); `filter_aug_finite` needs membership at later augmenting sources | (ii), (iii), `F0 ⊆`. The augmentation forbids the pair of the stage's start afterwards when θ > 0 (`self_mem_openRegion`); it does not protect a point reached by a soft step, from which restoration may be entered | H-SOFT-FIN: finitely many soft steps per phase. Soft restoration is WB06 §3.3.2 (section number checked against a copy held outside the repo; no content of that section is relied on) |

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
- `wb_theorem2` for a ladder that starts at `α_max < 1`: `v021_criticality_run` is stated at
  `αtop ≡ 1` only (rider 3, below).

## (b) Inertia-free descent (the Chiang–Zavala test)

**Claim: pure linear algebra.** Nothing below needs symmetry, definiteness or inertia of `H`. All
statements are PROVED (REVIEWED 2026-12-16) in `GlobalizationProofs/IpmInertiaFree.lean` under the names
below, plus a helper `transpose_mulVec_dot` and two consistency witnesses
(`inertiaFree_consistent`, `inertiaFree_feasible_consistent`, the two listed under rule 6 below).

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

**Checked against CZ16 (RESOLVED, reading of Chiang & Zavala 2016 (preprint),
2026-12-16).** Cited by section and equation number only:
1. `σ = +1`: the Lagrangian is `φ_μ + λᵀc`; the stationarity is CZ16 (3a), and the system is
   CZ16 (4), `[W Jᵀ; J 0][d; λ⁺] = −[g; c]`. hven's convention agrees.
2. `λ⁺` is the FULL multiplier from CZ16 (4), unscaled (`λ⁺ = λ + Δλ` here).
3. `W = H + Σ`, and CZ16 §4.1 has (28) holding for any regularization `δ`, so the regularized
   `W(δ)` is the matrix: one `H` standing for `W + Σ + δ_w I`, as stated.
4. CZ16 has NO `−δ_c` block, and CZ16 (28) reads `c_k`. hven's reading of the test on `J d` is
   therefore hven's DOCUMENTED DEPARTURE from CZ16, forced by `δ_c`; the docstrings of
   `inertiaFree_descent_Jd` and `deltaC_test_admits_ascent` say exactly that. The countermodel is
   classified RULE-LEVEL. It was confirmed (2026-12-16) to have found a real defect in the PLANNED guard, whose
   plan is now repaired to read `J d` (no v0.2.1 code is cited or claimed).
5. `dᵀd` is Euclidean over the full primal, which in hven's terms is `(x, s)`.
6. CZ16's conclusion is on the barrier slope `g_kᵀd_k` (CZ16 (32)), with a constant from bounded
   `λ⁺`. Added as corollaries, below.

**The CZ16 (32)-form corollaries (ADDED by decision of 2026-12-16; PROVED, REVIEWED 2026-12-16).** `θ := ‖c‖₁`
(`IpmInertiaFree:l1`), the measure the shipped line search reads
(`src/ipm/ipm_solver_globalization.cpp:1036` @ ef0cc6796, `lpNorm<1>()` of the RHS constraint
block). The multiplier bound is in the Hölder-dual norm, `‖λ⁺‖∞ ≤ Λ` (Mathlib's sup norm on
`Fin m → ℝ`), so the Hölder step `(λ⁺)ᵀc ≤ ‖λ⁺‖∞·‖c‖₁` (`dot_le_norm_mul_l1`) uses one norm pair
throughout (rule 8). `dᵀd` stays Euclidean.

```lean
theorem inertiaFree_descent_cz32 (hstat : H *ᵥ d + Jᵀ *ᵥ dlam = -(g + Jᵀ *ᵥ lam))
    (hfeas : J *ᵥ d = -c)
    (htest : κ * (d ⬝ᵥ d) ≤ d ⬝ᵥ (H *ᵥ d) + max (-((lam + dlam) ⬝ᵥ c)) 0)
    (hΛ : ‖lam + dlam‖ ≤ Λ) : g ⬝ᵥ d ≤ -κ * (d ⬝ᵥ d) + Λ * l1 c
theorem inertiaFree_descent_Jd_cz32 (hstat : H *ᵥ d + Jᵀ *ᵥ dlam = -(g + Jᵀ *ᵥ lam) + e₁)
    (htest : κ * (d ⬝ᵥ d) ≤ d ⬝ᵥ (H *ᵥ d) + max ((lam + dlam) ⬝ᵥ (J *ᵥ d)) 0)
    (hΛ : ‖lam + dlam‖ ≤ Λ) : g ⬝ᵥ d ≤ -κ * (d ⬝ᵥ d) + Λ * l1 (J *ᵥ d) + e₁ ⬝ᵥ d
theorem inertiaFree_descent_Jd_cz32_feas (hstat) (hfeas : J *ᵥ d = -c + r) (htest) (hΛ) :
    g ⬝ᵥ d ≤ -κ * (d ⬝ᵥ d) + Λ * (l1 c + l1 r) + e₁ ⬝ᵥ d
```

In words: `∇φ_μᵀd ≤ −κ‖d‖₂² + Λ·‖c‖₁` on CZ16's system; on hven's `J d` reading the violation
is the linearized `‖J d‖₁`, and with `J d = −c + r` (`r = e₂ + δ_cΔλ` for hven's system) it is at
most `‖c‖₁ + ‖r‖₁`. `Λ` is a HYPOTHESIS, not derived (CZ16 derive boundedness of `λ⁺` from their
assumptions; nothing here does).

**Unexercised regimes / not covered.**
- The bound-multiplier condensation and the nested l1 restoration's condensed rows
  (`l1_restoration.h`).
- SOC directions.
- Far-slack rows, where the assembled diagonal is not `λ/s` (`barrier_math.h:88-91`).
- How often the test passes, and any inertia statement.
- Floating point beyond the residuals `e₁`, `e₂`.

## Proved: statement → theorem (all PROVED, 2026-12-16; REVIEWED 2026-12-16, checked @ `4a72eea70`)

The rider-3 generalization (listed under rider 3 below) was accepted by a scoped check
@ `eecce0761`. First-rung change @ `4a72eea70`: REVIEWED 2026-12-16 (checked @ `4a72eea70`)
(listed under "First-rung change" below).

(a), `GlobalizationProofs/IpmV021Commit.lean`, namespace `GlobalizationProofs.IpmV021`:
`namedExc_shape`, `commit_none_ref`, `filterRef_lands_admissible`, `v021_T1`, `v021_T1_mono`,
`v021_no_cycle` (CONDITIONAL SCHEMA), `WB_theorem1_from`, `v021_theta_tendsto` (CONDITIONAL
SCHEMA), `v021_criticality_run` (one conjunct added, above), `alphaMin_le_IL2`; the WB06 §3.9
row `TinyRowWB06` with `tiny_isolated_in_phase`, `tiny_isolated_final_phase`, `tiny_count_le`,
`tinyRow_not_hTiny` (RULE-LEVEL); helpers `upClosed_empty`, `commit_none_cases`,
`not_mem_openRegion_of_suffRed`, `filterRef_mono`, `commit_shape_step`, `commit_mono_step`,
`projF`, `filterRef_shrink_source`.

Rule-5 consistency model, `GlobalizationProofs/IpmV021Consistency.lean`, namespace
`GlobalizationProofs.IpmV021.Consistency`: `v021_consistent` (every hypothesis at once, the
witness above), `v021_consistent_fires` (both conditional schemas applied to it); helpers
`cmSeq_tail`, `cmSeq_pos`, `cm_reject4`, `cm_run`, `cm_tinyRow` and the small lemmas
`cmP_openRegion`, `cmP_F0`, `cmSeq_succ`, `cm_not_switching`, `cm_alphaMin_le`.

(b), `GlobalizationProofs/IpmInertiaFree.lean`, namespace `GlobalizationProofs.IpmInertiaFree`:
`inertiaFree_scalar`, `slope_identity`, `inertiaFree_descent`, `inertiaFree_descent_feasible`,
`inertiaFree_strict`, `inertiaFree_descent_of_nonpos`, `inertiaFree_bound_sigma`,
`inertiaFree_bound_general`, `inertiaFree_descent_Jd`, `deltaC_test_admits_ascent` (RULE-LEVEL),
`shipped_slope_identity`; the CZ16 (32)-form corollaries `inertiaFree_descent_cz32`,
`inertiaFree_descent_Jd_cz32`, `inertiaFree_descent_Jd_cz32_feas`; helpers
`transpose_mulVec_dot`, `l1`, `l1_nonneg`, `l1_neg`, `l1_add_le`, `dot_le_norm_mul_l1`,
`max_le_bound`; witnesses `inertiaFree_consistent`, `inertiaFree_feasible_consistent`.

Audit: `globalization-axioms.txt` 475 → 530 entries; the 475 earlier entries are byte-identical;
`axioms.txt` and `qp-kernel-axioms.txt` are cmp-identical; every entry is `propext`,
`Classical.choice`, `Quot.sound` or a subset; no `sorryAx`.

## Decisions and resolutions (2026-12-16)

- Prove (a) and (b) as stated, with the additions below. Done; the one added conjunct is recorded
  above.
- Conditional schemas carry "conditional" in their docstring titles (`v021_no_cycle`,
  `v021_theta_tendsto`, conditional on `hfin` = H-TINY, H-WD-FIN, H-SOFT-FIN). H-WD-FIN stays an
  unproved hypothesis; it is recorded as a gap.
- No claim about v0.2.1 code; the commit rule stays abstract.
- The rule-5 consistency model goes in, with a concrete witness: `v021_consistent`.
- (b) CZ16 check: resolutions 1–6 under "Checked against CZ16" in (b), and the (32)-form
  corollaries with `θ = ‖c‖₁` and `‖λ⁺‖∞ ≤ Λ`.
- (a) WB06 §3.9 check: the full step is taken below `10·ε_mach`; no filter test or augmentation
  is stated, so both stay open in `NamedExc.tiny`; two consecutive tiny steps reduce μ (or
  terminate, when μ ≤ tol/10). An isolated tiny step is not a phase boundary; H-TINY stays a
  hypothesis. The rule row `TinyRowWB06` and its consequences are above.
- Papers: author-year plus section or equation number only; no paper text and no paper file in
  the repo.
- **θ_max is a constant of the run (stated 2026-12-16; no statement change).**
  - The model takes `θ_max` (in `F_0`) as one constant along a run.
  - hven's v0.2.1 code was found not to save `θ_min`/`θ_max` in the restoration stash. After a
    return from restoration, the outer filter keeps the values derived from the nested phase's
    first θ, and that defect is being fixed.
  - hven also re-derives them at every μ event, where the 2006 IPOPT paper sets them once per
    solve; settling that was in progress on 2026-12-16.
  - So within one μ-phase, the model's constant `θ_max` matches the code only after the fix.

## Review riders (review @ eaedfd930, 2026-12-16)

The review signed off `mac/lean-v021-ipm-targets` @ `eaedfd930` subject to four riders, applied in
one commit:

1. **`v021_criticality_run`'s fourth conjunct is KEPT** (restorations reject only finitely many
   rungs). It was accepted; the statement is unchanged.
2. **`WB_theorem1_from` drops `hup`.** Change from the approved form: the hypothesis
   `(hup : FilterParams.UpClosed (seq 0).s)` is removed, and nothing else changes. The proof never
   used it, so the theorem is now stronger (it holds from any admissible start containing `F_0`,
   up-closed or not). The one caller, `v021_theta_tendsto`, no longer builds or passes it; its
   statement is unchanged. The consistency model calls only `v021_theta_tendsto` and
   `v021_no_cycle`, whose statements are unchanged, so it needs no edit.
3. **Rung units.** At `c5193ac90` this rider was met by a caveat (the generalization was
   estimated at ≈70–75 changed lines, over the then ≈60-line budget). The cap was then lifted
   and asked for the generalization, which is done in the commit on top of `c5193ac90`
   (**rider-3 generalization @ the commit on top of c5193ac90: changed statements accepted by a
   scoped check @ `eecce0761`, 2026-12-16** (the status line above)):
   - `Commit`'s rungs are `αtop x · r^j` with `αtop : X → ℝ`, in ABSOLUTE `α`
     (`trial x α = x + α d`), and `αmin` is compared in absolute `α`. So `alphaMin_le_IL2`,
     `alphaMin_pos` and the switching statements (W&B05 (9), its descent form (16), and (18))
     apply unscaled. The
     pre-generalization relation is the instance `αtop = fun _ => 1`; no theorem is duplicated.
   - `NamedExc.tiny` commits the full step `D.trial x (αtop x)` (WB06 §3.9: `α_k^max`).
   - Changed statements (verbatim in the blocks above, marked `-- CHANGED, rider 3`): `Commit`,
     `LRun`, `NamedExc`, `namedExc_shape`, `commit_none_ref`, `v021_T1`, `v021_T1_mono`,
     `v021_no_cycle`, `v021_theta_tendsto`, `v021_criticality_run` (its `hrun` only), and the
     helpers `commit_none_cases` (rungs `αtop st.x * r ^ j`), `commit_shape_step` and
     `commit_mono_step` (`αtop` threaded through). The carried theorems need only
     `hαtop : ∀ x, 0 < αtop x`; `αtop ≤ 1` is the intended range and is used by none of them.
   - **`v021_criticality_run` is NOT carried over**; its `hrun` is pinned to `αtop ≡ 1`, so its
     conjuncts are in `α/α_max` units. Reason: its output feeds `wb_theorem2`, whose IL6 row is
     `Δ_k = r^j` with every earlier rung `r^i` (from 1) rejected. That proof excludes `j = 0`
     because there `Δ_k = 1 > r·B` (`B ≤ 1` a margin built from the IL constants) contradicts the
     certificate, so the committed rung has a rejected predecessor `Δ_k/r` at which (9) and
     Armijo are shown to hold. With rungs `αtop x · r^j` the case `j = 0` gives
     `Δ_k = αtop(x_k)`, which may lie below `r·B` with no rung rejected; the contradiction then
     needs a uniform lower bound on `αtop` along the tail, which `wb_theorem2` does not take.
     `wb_ladder_floor` and IL6R are also stated on rungs `r^j`.
   - Why absolute units (kept from the caveat): reading the rungs `r^j` from 1 as `α/α_max`
     (data with direction `α_max·d`, slope `α_max·gᵀd`) is not neutral. (9) read there is
     absolute (9) with `δ` replaced by `δ·α_max^{1−s_φ}`. (18) evaluated on the rescaled slope and
     converted back to absolute `α` keeps only its second term: the first, `γ_θ`, picks up
     `α_max`, and the third, `δθ^{s_θ}/(−s)^{s_φ}`, picks up `α_max^{1−s_φ}` (confirmed 2026-12-16
     that only the second term is invariant). This is also why `v021_criticality_run`, at
     `αtop ≡ 1`, applies to a ladder from `α_max < 1` only with that (9) factor.
   - Consistency model (as at `eecce0761`; the first-rung change below sets `cmαtop (1/2) = 1/8`):
     `cmαtop ≡ 1/2`. Every ladder commit (`k ≥ 5`) is taken by
     `Commit.ladderH` at rung `cmαtop x · (1/2)^0 = 1/2` with `α_min = 1/4 ≤ 1/2`, and the tiny
     commit 0 takes the full step at `αtop = 1/2`. `v021_consistent` gains the conjunct
     `∀ x, 0 < cmαtop x ∧ cmαtop x < 1`, and every earlier obligation still holds. Degenerate in
     that the trial `x/2` does not depend on `α`.
4. **Soft restoration keeps the WB06 §3.3.2 citation** (confirmed 2026-12-16). The README row for
   H-WD-FIN now says plainly that no bound on watchdog activations per phase is known for hven;
   that is an open item on the code side.

Review status: (a), (b), the consistency model, this note and the README rows are REVIEWED
2026-12-16 (checked @ `4a72eea70`). Rider 2's one changed
statement is recorded above. A scoped check accepted the rider-3 generalization, the
`0 < αtop` hypothesis, `v021_criticality_run` pinned to `αtop ≡ 1`, and the `cmαtop` model.

## First-rung change (scoped check @ eecce0761; first-rung change @ `4a72eea70`: REVIEWED 2026-12-16 (checked @ `4a72eea70`))

**The change.** The first rung is exempt from `α_min`. The published ladder tests the first
trial `α = αtop x` and compares with `α_min` only after a rejection. With `αtop < 1`,
`α_min(x) > αtop x` is possible; then the `eecce0761` form of `ladderF`/`ladderH` forbade
committing an accepted first trial, and `restore`'s `hrej` was vacuous. Now:
- `Commit.ladderF`, `Commit.ladderH`: `hmin : j = 0 ∨ αmin st.x ≤ αtop st.x * r ^ j`.
- `Commit.restore`: `hrej : ∀ j : ℕ, (j = 0 ∨ αmin st.x ≤ αtop st.x * r ^ j) → ¬ Acceptable …
  (αtop st.x * r ^ j)`, and the same `hrej` in `commit_none_cases`' third disjunct.
- `v021_criticality_run`: the IL6R conjunct is strengthened to include `j = 0`:
  `∀ j : ℕ, (j = 0 ∨ αmin (R.seq k).x ≤ r ^ j) → ¬ Acceptable …`. It was free (the
  restoration's `hrej` is passed through unchanged), and it implies `wb_theorem2`'s IL6R form
  by `Or.inr`. The fourth conjunct (finitely many rejected rungs above `α_min`) is unchanged.

**The expectations stated at review, checked by building.** Both held. `v021_T1`, `v021_no_cycle` and
`v021_theta_tendsto` (and `commit_none_ref`, `commit_shape_step`, `commit_mono_step`) build
unchanged: they discard `hmin`. `v021_criticality_run` builds with its proof unchanged: the new
`hrej` implies the old one, and in fact it is passed through to the strengthened IL6R as is.

**Consistency model.** `cmαtop x = 1/8` at `x = 1/2` and `1/2` elsewhere. Commit 4, the
restoration from `x = 1/2`, has `α_min = 1/4 > αtop = 1/8 ≥ αtop·r^j`, so `hrej`'s range is the
first rung `j = 0` alone (under the `eecce0761` form it would have been vacuous); `v021_consistent`
gains the conjunct `cmαtop (cmSeq 4).x < cmαmin (cmSeq 4).x`. The ladder commits (`k ≥ 5`, tail
points `x ≤ 1/16`) keep `αtop = 1/2 ≥ α_min = 1/4` and use `hmin`'s right disjunct;
`cm_alphaMin_le` gains `x ≠ 1/2`. NOT exercised: a first-rung ACCEPT with `α_min > αtop`.

**A code defect, as stated on 2026-12-16** (not a claim about code read here). It was stated
that the units note found a defect: under the new line search, hven evaluates WB06 (19) and (23)
(the switching condition and α_min; W&B05 (9) and (18)) in `α/α_max` units, which makes the left
side of (19) too small by `α_max^{s_φ−1}`. A fix to
absolute `α` was stated to be in progress. So the absolute-units model here is the right target,
and the code will not match it until that fix lands.

