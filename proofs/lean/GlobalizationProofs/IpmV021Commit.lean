import GlobalizationProofs.FilterCriticality
import GlobalizationProofs.FilterEvents
import GlobalizationProofs.AlphaMin

/-!
# Never-commit soundness for an abstract v0.2.1 IPM commit rule

**(a) of `notes/ipm-v021-statements.md`. Status: PROVED; REVIEWED 2026-12-16 (lead scoped check
@ `eecce0761`, first-rung change requested)** (lead review @ `eaedfd930`, riders 1–4 applied at
`c5193ac90`; the rider-3 generalization at `eecce0761` — rungs `αtop x · r^j` in absolute `α`,
`v021_criticality_run` pinned to `αtop ≡ 1` — was accepted by the lead's scoped check).
**First-rung change @ the commit on top of `eecce0761`: pending the lead's check** — the first
rung `j = 0` is exempt from `α_min` (`Commit.ladderF`/`ladderH` `hmin`, `Commit.restore` `hrej`,
`commit_none_cases`, and `v021_criticality_run`'s IL6R conjunct). Reviewed means the statements and
prose are faithful as scoped, nothing more: not a solver-run convergence claim; a conditional
schema stays conditional. Kind (B):
theorems about an ABSTRACT commit rule. **No claim is made about v0.2.1 code**: that branch is not
merged, no v0.2.1 line is cited, and the rule here is the one the statements note fixes, not a
transcription of any code.

**The rule.** Every committed transition is a ladder accept at a rung `αtop x · r^j` that is the
first rung (`j = 0`) or at least `α_min` (absolute step; `αtop x` is the fraction-to-boundary step
`α_max`) (`Commit.ladderF`, `Commit.ladderH`, the first acceptable rung), a restoration exit
(`Commit.restore`, only after the first rung and every rung at or above `α_min` are rejected), or
one of four
LABELLED exceptions (`Commit.exc`): `tiny` (WB06 §3.9), watchdog `relax`, watchdog `revert`, and
`soft` restoration (WB06 §3.3.2). There is no `commitFb`: an untested commit is not a
constructor. The filter state is `Set (ℝ × ℝ)` with the OPEN region, exactly as in `Filter.lean`
(T0).

**What survives.** On every run, or tail of a run, whose labels are all `none`,
`commit_none_ref` makes the run an `IsRun (FilterRef P η D)`, so every reference-run theorem of
`Core`, `Filter`, `FilterEvents`, `FilterFeasibility`, `AlphaMin`, `FunnelConvergence` and
`FilterCriticality` applies VERBATIM (the list is in the statements note; `wb_theorem2`'s rule
rows come from `v021_criticality_run`, which is stated at `αtop ≡ 1`). Across exceptions:
`v021_T1` (T1 (iii) and `F_0 ⊆` always; T1 (i), (iv) one step after every `none` commit),
`v021_T1_mono` (T1 (ii) when every exception only augments).

**Conditional schemas** (PROCESS rule 3). `v021_no_cycle` and `v021_theta_tendsto` take
`hfin : ∃ K, ∀ k ≥ K, lab k = none` — finitely many exceptions — which packs three hypotheses
of the statements note: H-TINY (finitely many tiny steps per μ-phase), H-WD-FIN (finitely many
watchdog activations per phase) and H-SOFT-FIN (finitely many soft-restoration steps per
phase). None is established for any code. H-WD-FIN in particular stays an UNPROVED hypothesis
(the lead records it as a gap). The WB06 §3.9 rule row (`TinyRowWB06`) makes tiny labels
isolated inside a phase but does NOT discharge H-TINY (`tinyRow_not_hTiny`).

**Scope.** One μ-phase (finding F9): `φ` is φ_μ at fixed μ, and nothing is claimed across μ
updates. Exact reals throughout (rule 7): no tolerance on the filter test, on θ, or on α_min;
the code's toleranced comparisons are not modelled. Unexercised regimes are listed in the
statements note and in `IpmV021Consistency`.
-/

namespace GlobalizationProofs

namespace IpmV021

open Filter Topology SqpCriticality

/-- The filter-method state: a point and a filter (a taboo set in the `(θ, φ)` plane). -/
abbrev FSt (X : Type) := St X (Set (ℝ × ℝ))

/-- The four labelled exceptions of the abstract v0.2.1 rule. -/
inductive Exc
  | tiny | relax | revert | soft
  deriving DecidableEq

variable {X : Type} (P : FilterParams) (η : ℝ) (D : LSData X)

/-- **The abstract v0.2.1 commit relation**, labelled: `none` is a ladder or restoration commit,
`some e` an exception of kind `e` whose effect is the free relation `ExcOK e`. The trial parameter
is the ABSOLUTE step `α` (`D.trial x α`, `x + α d` in a line search), and the ladder's rungs are
`αtop x · r^j`, `j = 0, 1, …`: the ladder starts at `αtop x`, the fraction-to-boundary step
`α_max(x)` (`0 < αtop x ≤ 1` in the intended reading; the theorems below need only `0 < αtop x`).
`αmin` is compared in the same absolute units, so W&B05 (18) and the switching test (9) apply
unscaled. The pre-generalization relation (rungs `r^j` from 1) is the instance
`αtop = fun _ => 1` (lead's rider 3 generalization, 2026-12-16).
* `ladderF` / `ladderH`: the FIRST acceptable rung `αtop x · r^j` (`hfirst`), which is the first
  rung `j = 0` or at or above `α_min` (`hmin`), accepted f-type (filter unchanged) or h-type
  (filter augmented by W&B05 (13), open).
* `restore`: θ > 0, the first rung and EVERY rung at or above `α_min` rejected (`hrej`), and the
  oracle point is admissible and passes (8); the filter is augmented as on an h-type step.
**First rung exempt from `α_min`** (lead's first-rung change, 2026-12-16): the ladder tests the
first trial `α = αtop x` unconditionally and compares with `α_min` only after a rejection. With
`αtop x < 1`, `α_min(x) > αtop x` is possible; without the exemption `ladderF`/`ladderH` would
forbid committing an accepted first trial and `hrej` would be vacuous.
* `exc`: a labelled exception.
No constructor commits an untested trial. Exact reals (rule 7).

**Why absolute units.** Reading the ladder as `r^j` from 1 in the units `α/α_max` (data with
direction `α_max·d`, slope `α_max·gᵀd`) is not neutral for W&B05's tests: (9) read there is
absolute (9) with `δ` replaced by `δ·α_max^{1−s_φ}`, and (18) evaluated on the rescaled slope and
converted back keeps only its second term — the first, `γ_θ`, picks up `α_max` and the third,
`δθ^{s_θ}/(−gᵀd)^{s_φ}`, picks up `α_max^{1−s_φ}`. So the rungs carry `αtop` explicitly. -/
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

/-- A labelled run of the commit relation: commit `k` carries label `lab k`. -/
def LRun (r : ℝ) (αtop αmin : X → ℝ) (ExcOK : Exc → FSt X → FSt X → Prop)
    (lab : ℕ → Option Exc) (seq : ℕ → FSt X) : Prop :=
  ∀ k, Commit P η D r αtop αmin ExcOK (lab k) (seq k) (seq (k + 1))

/-- **The named exceptions' effects, abstract.** The predicates `tiny`, `relaxOK`, `snap`, `soft`
are FREE: what v0.2.1's tiny-step criterion, relaxed criterion, snapshot and soft test are is not
modelled.
* `tiny` (WB06 §3.9): the full step `α_k^max` is taken — the trial at `αtop x`, the ladder's top
  rung, in absolute units — and the filter is left unchanged OR augmented: WB06 §3.9 says nothing
  about a filter test or a filter augmentation, so both stay open (lead's resolution, 2026-12-16).
* `relax`: the watchdog's relaxed commit; the filter is unchanged.
* `revert`: the watchdog's return to its snapshot; the filter is unchanged or shrinks
  (`FilterParams.Shrink`).
* `soft` (WB06 §3.3.2): the filter is augmented at entry, unchanged on continuation. -/
def NamedExc (αtop : X → ℝ) (tiny : X → Prop) (relaxOK : X → X → Prop)
    (snap : FSt X → X → Prop) (soft : X → X → Prop) : Exc → FSt X → FSt X → Prop
  | .tiny, st, st' => tiny st.x ∧ st'.x = D.trial st.x (αtop st.x) ∧
      (st'.s = st.s ∨ st'.s = st.s ∪ P.openRegion (curM D st))
  | .relax, st, st' => relaxOK st.x st'.x ∧ st'.s = st.s
  | .revert, st, st' => snap st st'.x ∧ (st'.s = st.s ∨ P.Shrink st.s st'.s)
  | .soft, st, st' => soft st.x st'.x ∧
      (st'.s = st.s ∪ P.openRegion (curM D st) ∨ st'.s = st.s)

/-- Admissible exception shape: the filter is augmented by an up-closed set, or shrinks
(`FilterEvents.Shrink`). -/
def ShapeOK (ExcOK : Exc → FSt X → FSt X → Prop) : Prop :=
  ∀ e st st', ExcOK e st st' →
    (∃ G, FilterParams.UpClosed G ∧ st'.s = st.s ∪ G) ∨ P.Shrink st.s st'.s

theorem upClosed_empty : FilterParams.UpClosed (∅ : Set (ℝ × ℝ)) := fun _ hp => hp.elim

/-- The named exceptions have the admissible shape. -/
theorem namedExc_shape (αtop : X → ℝ) (tiny : X → Prop) (relaxOK : X → X → Prop)
    (snap : FSt X → X → Prop) (soft : X → X → Prop) :
    ShapeOK P (NamedExc P D αtop tiny relaxOK snap soft) := by
  intro e st st' h
  cases e with
  | tiny =>
    obtain ⟨-, -, hs | hs⟩ := h
    · exact Or.inl ⟨∅, upClosed_empty, by rw [hs, Set.union_empty]⟩
    · exact Or.inl ⟨_, P.upClosed_openRegion _, hs⟩
  | relax =>
    obtain ⟨-, hs⟩ := h
    exact Or.inl ⟨∅, upClosed_empty, by rw [hs, Set.union_empty]⟩
  | revert =>
    obtain ⟨-, hs | hs⟩ := h
    · exact Or.inl ⟨∅, upClosed_empty, by rw [hs, Set.union_empty]⟩
    · exact Or.inr hs
  | soft =>
    obtain ⟨-, hs | hs⟩ := h
    · exact Or.inl ⟨_, P.upClosed_openRegion _, hs⟩
    · exact Or.inl ⟨∅, upClosed_empty, by rw [hs, Set.union_empty]⟩

/-- **Never-commit soundness, one step.** With `r > 0` and `αtop > 0` (the ladder's top rung,
positive; `αtop ≤ 1` is not needed), every unlabelled commit is a reference
filter step (`FilterRef`, W&B05 Algorithm I over-approximated). The ladder costs nothing: a ladder
commit is a `RefStep` plus `α ≥ α_min` and first-acceptance, a sub-relation. -/
theorem commit_none_ref {r : ℝ} {αtop αmin : X → ℝ} {ExcOK : Exc → FSt X → FSt X → Prop}
    (hr0 : 0 < r) (hαtop : ∀ x, 0 < αtop x) {st st' : FSt X}
    (h : Commit P η D r αtop αmin ExcOK none st st') : FilterRef P η D st st' := by
  cases h with
  | ladderF _ j _ _ hf => exact RefStep.f _ _ (mul_pos (hαtop _) (pow_pos hr0 j)) hf
  | ladderH _ j _ _ hh => exact RefStep.h _ _ (mul_pos (hαtop _) (pow_pos hr0 j)) hh
  | restore _ y hθ _ hm hp => exact RefStep.restore _ y hθ hm hp

/-- The unlabelled commits, by constructor (the classification `v021_criticality_run` reads). -/
theorem commit_none_cases {r : ℝ} {αtop αmin : X → ℝ} {ExcOK : Exc → FSt X → FSt X → Prop}
    {st st' : FSt X} (h : Commit P η D r αtop αmin ExcOK none st st') :
    (∃ j : ℕ, (∀ i < j, ¬ Acceptable (P.strategy P.openRegion) η D st (αtop st.x * r ^ i)) ∧
        FStep (P.strategy P.openRegion) η D st (αtop st.x * r ^ j) ∧
        st' = ⟨D.trial st.x (αtop st.x * r ^ j), st.s⟩) ∨
    (∃ j : ℕ, (∀ i < j, ¬ Acceptable (P.strategy P.openRegion) η D st (αtop st.x * r ^ i)) ∧
        HStep (P.strategy P.openRegion) D st (αtop st.x * r ^ j) ∧
        st' = ⟨D.trial st.x (αtop st.x * r ^ j), st.s ∪ P.openRegion (curM D st)⟩) ∨
    (∃ y, 0 < (curM D st).θ ∧
        (∀ j : ℕ, (j = 0 ∨ αmin st.x ≤ αtop st.x * r ^ j) →
          ¬ Acceptable (P.strategy P.openRegion) η D st (αtop st.x * r ^ j)) ∧
        (D.meas y).pair ∉ st.s ∧ P.suffRed (curM D st) (D.meas y) ∧
        st' = ⟨y, st.s ∪ P.openRegion (curM D st)⟩) := by
  cases h with
  | ladderF _ j _ hfirst hf => exact Or.inl ⟨j, hfirst, hf, rfl⟩
  | ladderH _ j _ hfirst hh => exact Or.inr (Or.inl ⟨j, hfirst, hh, rfl⟩)
  | restore _ y hθ hrej hm hp => exact Or.inr (Or.inr ⟨y, hθ, hrej, hm, hp, rfl⟩)

/-- A trial passing the sufficient-reduction test (8) is outside the OPEN region (13) of the
current point. -/
theorem not_mem_openRegion_of_suffRed {cur t : Meas} (hp : P.suffRed cur t) :
    t.pair ∉ P.openRegion cur := by
  rintro ⟨h1, h2⟩
  rcases hp with hp | hp
  · exact absurd hp (not_le.mpr h1)
  · exact absurd hp (not_le.mpr h2)

/-- **A reference filter step lands admissible, from ANY source.** No hypothesis on the source
state: the open-region law never reads the current point's membership. This is what restarts
T1 (i) one step after any exception. -/
theorem filterRef_lands_admissible {st st' : FSt X} (h : FilterRef P η D st st') :
    (curM D st').pair ∉ st'.s := by
  cases h with
  | f α _ hf => exact hf.1
  | h α _ hh =>
    rintro (hin | hin)
    · exact hh.1 hin
    · exact not_mem_openRegion_of_suffRed P hh.2.2 hin
  | restore y _ hm hp =>
    rintro (hin | hin)
    · exact hm hin
    · exact not_mem_openRegion_of_suffRed P hp hin

/-- A reference filter step never removes a pair from the filter. -/
theorem filterRef_mono {st st' : FSt X} (h : FilterRef P η D st st') : st.s ⊆ st'.s := by
  cases h with
  | f => exact subset_rfl
  | h => exact Set.subset_union_left
  | restore => exact Set.subset_union_left

/-- One commit of any label keeps the filter up-closed and containing `F_0`, given `ShapeOK`. -/
theorem commit_shape_step {r : ℝ} {αtop αmin : X → ℝ} {ExcOK : Exc → FSt X → FSt X → Prop}
    (hshape : ShapeOK P ExcOK) {l : Option Exc} {st st' : FSt X}
    (h : Commit P η D r αtop αmin ExcOK l st st') (hup : FilterParams.UpClosed st.s)
    (hF0 : P.F0 ⊆ st.s) : FilterParams.UpClosed st'.s ∧ P.F0 ⊆ st'.s := by
  cases h with
  | ladderF => exact ⟨hup, hF0⟩
  | ladderH =>
    exact ⟨FilterParams.upClosed_union hup (P.upClosed_openRegion _),
      hF0.trans Set.subset_union_left⟩
  | restore =>
    exact ⟨FilterParams.upClosed_union hup (P.upClosed_openRegion _),
      hF0.trans Set.subset_union_left⟩
  | exc e st st' hexc =>
    rcases hshape e st st' hexc with ⟨G, hG, hs⟩ | hsh
    · rw [hs]; exact ⟨FilterParams.upClosed_union hup hG, hF0.trans Set.subset_union_left⟩
    · exact ⟨hsh.2.2, hsh.1⟩

/-- **T1 for v0.2.1 runs.** Along every labelled run from `F_0` whose exceptions have the
admissible shape: (iii) every filter is up-closed and contains `F_0`, at every index; and one
step after every UNLABELLED commit, (i) the iterate is admissible and (iv) `θ < θ_max`. At the
target of an exception (i) and (iv) may fail (the cost table of the statements note). -/
theorem v021_T1 {r : ℝ} {αtop αmin : X → ℝ} {ExcOK : Exc → FSt X → FSt X → Prop}
    (hr0 : 0 < r) (hαtop : ∀ x, 0 < αtop x) (hshape : ShapeOK P ExcOK) {lab : ℕ → Option Exc}
    {seq : ℕ → FSt X} (hrun : LRun P η D r αtop αmin ExcOK lab seq) (h0 : FilterInit P D (seq 0))
    (k : ℕ) :
    FilterParams.UpClosed (seq k).s ∧ P.F0 ⊆ (seq k).s ∧
      (lab k = none → (curM D (seq (k + 1))).pair ∉ (seq (k + 1)).s ∧
        (curM D (seq (k + 1))).θ < P.θmax) := by
  have hinv : ∀ n, FilterParams.UpClosed (seq n).s ∧ P.F0 ⊆ (seq n).s := by
    intro n
    induction n with
    | zero => rw [h0.1]; exact ⟨P.upClosed_F0, subset_rfl⟩
    | succ n ih => exact commit_shape_step P η D hshape (hrun n) ih.1 ih.2
  refine ⟨(hinv k).1, (hinv k).2, fun hl => ?_⟩
  have hk := hrun k
  rw [hl] at hk
  have hadm := filterRef_lands_admissible P η D (commit_none_ref P η D hr0 hαtop hk)
  refine ⟨hadm, ?_⟩
  by_contra hc
  exact hadm ((hinv (k + 1)).2 (not_lt.mp hc))

/-- One commit of any label never removes a pair, when every exception only augments. -/
theorem commit_mono_step {r : ℝ} {αtop αmin : X → ℝ} {ExcOK : Exc → FSt X → FSt X → Prop}
    (haug : ∀ e st st', ExcOK e st st' → ∃ G, FilterParams.UpClosed G ∧ st'.s = st.s ∪ G)
    {l : Option Exc} {st st' : FSt X} (h : Commit P η D r αtop αmin ExcOK l st st') :
    st.s ⊆ st'.s := by
  cases h with
  | ladderF => exact subset_rfl
  | ladderH => exact Set.subset_union_left
  | restore => exact Set.subset_union_left
  | exc e a b hexc =>
    obtain ⟨G, -, hs⟩ := haug _ _ _ hexc
    rw [hs]; exact Set.subset_union_left

/-- **T1 (ii) for v0.2.1 runs when every exception only augments.** If no exception shrinks the
filter (no revert-with-shrink), the filter only grows along the whole run. -/
theorem v021_T1_mono {r : ℝ} {αtop αmin : X → ℝ} {ExcOK : Exc → FSt X → FSt X → Prop}
    (haug : ∀ e st st', ExcOK e st st' → ∃ G, FilterParams.UpClosed G ∧ st'.s = st.s ∪ G)
    {lab : ℕ → Option Exc} {seq : ℕ → FSt X} (hrun : LRun P η D r αtop αmin ExcOK lab seq)
    (k : ℕ) : ∀ j ≤ k, (seq j).s ⊆ (seq k).s := by
  have hstep : ∀ n, (seq n).s ⊆ (seq (n + 1)).s := fun n => commit_mono_step P η D haug (hrun n)
  induction k with
  | zero => intro j hj; rw [Nat.le_zero.mp hj]
  | succ n ih =>
    intro j hj
    rcases Nat.lt_or_ge j (n + 1) with hlt | hge
    · exact (ih j (Nat.lt_succ_iff.mp hlt)).trans (hstep n)
    · rw [le_antisymm hj hge]

/-- **Conditional schema: no cycling for v0.2.1 runs (conditional on `hfin`, i.e. H-TINY,
H-WD-FIN and H-SOFT-FIN).** If only finitely many commits are exceptions, the run is not
eventually periodic in `(θ, φ)`. No initial-state hypothesis is needed: the iterate one step
after the last exception's successor is admissible (`filterRef_lands_admissible`) and
`filter_no_cycle_tail` applies. `hfin` is THE hard hypothesis, gated per μ-phase (F9); it is not
established for any code, and H-WD-FIN stays an unproved hypothesis. `hL4` is W&B05 Lemma 4's
(28) (IL4). Exact reals (rule 7). -/
theorem v021_no_cycle (hη : 0 < η) {r : ℝ} (hr0 : 0 < r) {αtop αmin : X → ℝ}
    (hαtop : ∀ x, 0 < αtop x)
    {ExcOK : Exc → FSt X → FSt X → Prop} {lab : ℕ → Option Exc} {seq : ℕ → FSt X}
    (hrun : LRun P η D r αtop αmin ExcOK lab seq) (hfin : ∃ K, ∀ k ≥ K, lab k = none)
    (hL4 : ∀ k, (curM D (seq k)).θ = 0 → ∀ α, 0 < α → D.model (seq k).x α < 0) :
    ¬ ∃ K p, 0 < p ∧ ∀ k ≥ K, (curM D (seq (k + p))).pair = (curM D (seq k)).pair := by
  obtain ⟨K, hK⟩ := hfin
  have hstep : ∀ k ≥ K, FilterRef P η D (seq k) (seq (k + 1)) := fun k hk => by
    have h := hrun k
    rw [hK k hk] at h
    exact commit_none_ref P η D hr0 hαtop h
  exact filter_no_cycle_tail P η D hη (K := K + 1) (fun k hk => hstep k (by omega))
    (filterRef_lands_admissible P η D (hstep K le_rfl)) hL4

/-! ## W&B05 Theorem 1 from an admissible start -/

open scoped Classical in
/-- The projected filters of a reference run: start from `F_0` and add the current iterate's
open region exactly when the projected step cannot keep the filter. A proof device for
`WB_theorem1_from`. -/
noncomputable def projF (seq : ℕ → FSt X) : ℕ → Set (ℝ × ℝ)
  | 0 => P.F0
  | k + 1 =>
    if FilterRef P η D ⟨(seq k).x, projF seq k⟩ ⟨(seq (k + 1)).x, projF seq k⟩ then projF seq k
    else projF seq k ∪ P.openRegion (curM D (seq k))

/-- A reference step from `st` is still a reference step from the same point with a smaller
filter `F`, either keeping `F` or adding the same region. -/
theorem filterRef_shrink_source {st st' : FSt X} {F : Set (ℝ × ℝ)} (hF : F ⊆ st.s)
    (h : FilterRef P η D st st')
    (hn : ¬ FilterRef P η D ⟨st.x, F⟩ ⟨st'.x, F⟩) :
    FilterRef P η D ⟨st.x, F⟩ ⟨st'.x, F ∪ P.openRegion (curM D st)⟩ ∧
      F ∪ P.openRegion (curM D st) ⊆ st'.s := by
  cases h with
  | f α hα hf =>
    exact absurd (RefStep.f (σ := P.strategy P.openRegion) ⟨st.x, F⟩ α hα
      ⟨fun hin => hf.1 (hF hin), hf.2.1, hf.2.2⟩) hn
  | h α hα hh =>
    exact ⟨RefStep.h (σ := P.strategy P.openRegion) ⟨st.x, F⟩ α hα
      ⟨fun hin => hh.1 (hF hin), hh.2.1, hh.2.2⟩, Set.union_subset_union_left _ hF⟩
  | restore y hθ hm hp =>
    exact ⟨RefStep.restore (σ := P.strategy P.openRegion) ⟨st.x, F⟩ y hθ
      (fun hin => hm (hF hin)) hp, Set.union_subset_union_left _ hF⟩

/-- **W&B05 Theorem 1 from an admissible start.** `WB_theorem1` restated from any start that is
admissible and contains `F_0`, in place of `FilterInit`. The proof projects the run onto filters
grown from `F_0` (`projF`, always a subset of the run's filters, so every acceptance test still
passes) and applies `WB_theorem1` to the projection, which has the same points. No up-closure
hypothesis on the start filter: the approved signature's `hup` was unused and is dropped (lead's
rider 2, 2026-12-16), which makes the theorem stronger. Exact reals (rule 7). -/
theorem WB_theorem1_from (hη : 0 < η) {M : ℝ} (hM : 0 < M) {s : X → ℝ} (hlin : D.Linear s)
    {seq : ℕ → FSt X} (hrun : IsRun (FilterRef P η D) seq) (hF0 : P.F0 ⊆ (seq 0).s)
    (hm0 : (curM D (seq 0)).pair ∉ (seq 0).s)
    (hbdd : ∃ L, ∀ k, L ≤ (curM D (seq k)).φ) (hslope : ∀ k, |s (seq k).x| ≤ M) :
    Tendsto (hSeq D seq) atTop (𝓝 0) := by
  have hsub : ∀ k, projF P η D seq k ⊆ (seq k).s := by
    intro k
    induction k with
    | zero => exact hF0
    | succ k ih =>
      simp only [projF]
      split_ifs with hc
      · exact ih.trans (filterRef_mono P η D (hrun k))
      · exact (filterRef_shrink_source P η D ih (hrun k) hc).2
  let pseq : ℕ → FSt X := fun k => ⟨(seq k).x, projF P η D seq k⟩
  have hprun : IsRun (FilterRef P η D) pseq := by
    intro k
    show FilterRef P η D ⟨(seq k).x, projF P η D seq k⟩
      ⟨(seq (k + 1)).x, projF P η D seq (k + 1)⟩
    simp only [projF]
    split_ifs with hc
    · exact hc
    · exact (filterRef_shrink_source P η D (hsub k) (hrun k) hc).1
  have hinit : FilterInit P D (pseq 0) := by
    refine ⟨rfl, ?_⟩
    by_contra hc
    exact hm0 (hF0 (not_lt.mp hc))
  exact WB_theorem1 (seq := pseq) P η D hη hM hlin hprun hinit hbdd hslope

/-- **Conditional schema: θ → 0 for v0.2.1 runs (conditional on `hfin`, i.e. H-TINY, H-WD-FIN
and H-SOFT-FIN).** Along every labelled run from `F_0` with admissible-shape exceptions and only
finitely many of them, with `φ` bounded below (IL1), the model linear with bounded slope (IL3):
`θ(x_k) → 0` (W&B05 Theorem 1's conclusion). The tail after the last exception's successor is a
reference run from an admissible start containing `F_0` (`v021_T1`), and
`WB_theorem1_from` applies. `hfin` is not established for any code; H-WD-FIN stays an unproved
hypothesis. One μ-phase (F9); exact reals (rule 7). -/
theorem v021_theta_tendsto (hη : 0 < η) {M : ℝ} (hM : 0 < M) {s : X → ℝ}
    (hlin : D.Linear s) {r : ℝ} (hr0 : 0 < r) {αtop αmin : X → ℝ} (hαtop : ∀ x, 0 < αtop x)
    {ExcOK : Exc → FSt X → FSt X → Prop} (hshape : ShapeOK P ExcOK) {lab : ℕ → Option Exc}
    {seq : ℕ → FSt X}
    (hrun : LRun P η D r αtop αmin ExcOK lab seq) (h0 : FilterInit P D (seq 0))
    (hfin : ∃ K, ∀ k ≥ K, lab k = none) (hbdd : ∃ L, ∀ k, L ≤ (curM D (seq k)).φ)
    (hslope : ∀ k, |s (seq k).x| ≤ M) :
    Tendsto (hSeq D seq) atTop (𝓝 0) := by
  obtain ⟨K, hK⟩ := hfin
  obtain ⟨L, hL⟩ := hbdd
  have hT := v021_T1 P η D hr0 hαtop hshape hrun h0
  have htail : IsRun (FilterRef P η D) (fun n => seq (n + (K + 1))) := by
    intro n
    have h := hrun (n + (K + 1))
    rw [hK _ (by omega)] at h
    have e : n + 1 + (K + 1) = n + (K + 1) + 1 := by omega
    show FilterRef P η D (seq (n + (K + 1))) (seq (n + 1 + (K + 1)))
    rw [e]
    exact commit_none_ref P η D hr0 hαtop h
  have hF0 : P.F0 ⊆ (seq (0 + (K + 1))).s := by rw [Nat.zero_add]; exact (hT (K + 1)).2.1
  have hm0 : (curM D (seq (0 + (K + 1)))).pair ∉ (seq (0 + (K + 1))).s := by
    rw [Nat.zero_add]; exact ((hT K).2.2 (hK K le_rfl)).1
  have h := WB_theorem1_from P η D hη hM hlin htail hF0 hm0 ⟨L, fun n => hL _⟩
    (fun n => hslope _)
  exact (tendsto_add_atTop_iff_nat (K + 1)).mp h

/-! ## The criticality layer: IL6 and IL6R by construction -/

/-- **`wb_theorem2`'s rule rows IL6 and IL6R hold by construction for unlabelled v0.2.1 runs.**
Every all-`none` labelled run is a classified `CriticalityRun` whose committed radius is the
first acceptable rung (IL6: `Δ_k = r^j`, every earlier rung rejected) and whose restorations come
only after the first rung `j = 0` and every rung at or above `α_min` are rejected (IL6R, with
`αmin k := αmin (seq k).x`; it includes `j = 0` since the first-rung change, and implies
`wb_theorem2`'s IL6R form by `Or.inr`).
Moreover (with `r < 1` and `α_min > 0` wherever `θ > 0`, `hαpos`) the rungs a restoration
rejects are finitely many (`backtracking_finite`). The IL rows that are not rule rows (IL1–IL4,
IL7θ, IL7φ) are untouched. `hαpos` is discharged by `alphaMin_pos` for W&B05's (18). One μ-phase
(F9); exact reals (rule 7).

**Stated at `αtop ≡ 1`, i.e. in `α/α_max` units (rider 3 generalization, NOT carried over).** Its
output feeds `wb_theorem2`, whose IL6 row is `Δ_k = r^j` with every earlier rung `r^i` (from 1)
rejected, and whose proof excludes the case `j = 0` because there `Δ_k = 1 > r·B` (`B ≤ 1` a
margin built from the IL constants) contradicts the certificate; so the committed rung has a
rejected predecessor `Δ_k/r ≤ 1` at which (9) and Armijo are then shown to hold. With rungs `αtop x · r^j` the case `j = 0` gives `Δ_k = αtop(x_k)`, which may lie below
`r·B` with no rung rejected, so that contradiction is unavailable without a uniform lower bound on
`αtop` along the tail, which `wb_theorem2` does not take. (`wb_ladder_floor` and IL6R are also
stated on rungs `r^j`.) So the theorem is the `αtop ≡ 1` instance: for a ladder that starts at
`α_max < 1` it applies only in `α/α_max` units, where (9) carries `δ·α_max^{1−s_φ}`
(see `Commit`). -/
theorem v021_criticality_run (Dc : CritData X) {r : ℝ} (hr0 : 0 < r) (hr1 : r < 1)
    {αmin : X → ℝ} (hαpos : ∀ x, 0 < (Dc.toLS.meas x).θ → 0 < αmin x)
    {ExcOK : Exc → FSt X → FSt X → Prop} {seq : ℕ → FSt X}
    (hrun : LRun P η Dc.toLS r (fun _ => 1) αmin ExcOK (fun _ => none) seq) :
    ∃ R : CriticalityRun (P.strategy P.openRegion) η Dc, R.seq = seq ∧
      (∀ k, ∃ j, R.Δ k = r ^ j ∧
        ∀ i < j, ¬ Acceptable (P.strategy P.openRegion) η Dc.toLS (R.seq k) (r ^ i)) ∧
      (∀ k, R.kind k = .restore → ∀ j : ℕ, (j = 0 ∨ αmin (R.seq k).x ≤ r ^ j) →
        ¬ Acceptable (P.strategy P.openRegion) η Dc.toLS (R.seq k) (r ^ j)) ∧
      (∀ k, R.kind k = .restore → ∃ N : ℕ, ∀ j : ℕ, αmin (R.seq k).x ≤ r ^ j → j < N) := by
  set σ := P.strategy P.openRegion
  have hc : ∀ k, ∃ (kd : StepKind) (Δ : ℝ), 0 < Δ ∧
      (∃ j, Δ = r ^ j ∧ ∀ i < j, ¬ Acceptable σ η Dc.toLS (seq k) (r ^ i)) ∧
      (kd = .fStep → FStep σ η Dc.toLS (seq k) Δ ∧
        seq (k + 1) = ⟨Dc.toLS.trial (seq k).x Δ, (seq k).s⟩) ∧
      (kd = .hStep → HStep σ Dc.toLS (seq k) Δ ∧
        seq (k + 1) = ⟨Dc.toLS.trial (seq k).x Δ,
          σ.hUpdate (seq k).s (curM Dc.toLS (seq k)) (trialM Dc.toLS (seq k) Δ)⟩) ∧
      (kd = .restore →
        (∃ y, 0 < (curM Dc.toLS (seq k)).θ ∧ σ.member (seq k).s (Dc.toLS.meas y) ∧
          σ.hProgress (seq k).s (curM Dc.toLS (seq k)) (Dc.toLS.meas y) ∧
          seq (k + 1) = ⟨y, σ.hUpdate (seq k).s (curM Dc.toLS (seq k)) (Dc.toLS.meas y)⟩) ∧
        (∀ j : ℕ, (j = 0 ∨ αmin (seq k).x ≤ r ^ j) → ¬ Acceptable σ η Dc.toLS (seq k) (r ^ j)) ∧
        ∃ N : ℕ, ∀ j : ℕ, αmin (seq k).x ≤ r ^ j → j < N) := by
    intro k
    rcases commit_none_cases P η Dc.toLS (hrun k) with
      ⟨j, hfirst, hf, heq⟩ | ⟨j, hfirst, hh, heq⟩ | ⟨y, hθ, hrej, hm, hp, heq⟩
    · simp only [one_mul] at hfirst hf heq
      exact ⟨.fStep, r ^ j, pow_pos hr0 j, ⟨j, rfl, hfirst⟩, fun _ => ⟨hf, heq⟩,
        (fun h => by cases h), (fun h => by cases h)⟩
    · simp only [one_mul] at hfirst hh heq
      exact ⟨.hStep, r ^ j, pow_pos hr0 j, ⟨j, rfl, hfirst⟩, (fun h => by cases h),
        fun _ => ⟨hh, heq⟩, (fun h => by cases h)⟩
    · simp only [one_mul] at hrej
      refine ⟨.restore, r ^ 0, pow_pos hr0 0, ⟨0, rfl, fun i hi => absurd hi (Nat.not_lt_zero i)⟩,
        (fun h => by cases h), (fun h => by cases h), fun _ => ⟨⟨y, hθ, hm, hp, heq⟩, hrej, ?_⟩⟩
      obtain ⟨l, hl⟩ := backtracking_finite hr0 hr1 (hαpos _ hθ)
      refine ⟨l, fun j hj => ?_⟩
      by_contra hjl
      have hle : r ^ j ≤ r ^ l := pow_le_pow_of_le_one hr0.le hr1.le (not_lt.mp hjl)
      linarith
  choose kd Δ hΔ hIL6 hf hh hr using hc
  exact ⟨⟨seq, kd, Δ, hΔ, fun k hk => hf k hk, fun k hk => hh k hk, fun k hk => (hr k hk).1⟩,
    rfl, fun k => by obtain ⟨j, hj, hfirst⟩ := hIL6 k; exact ⟨j, hj, hfirst⟩,
    fun k hk => (hr k hk).2.1, fun k hk => (hr k hk).2.2⟩

/-- **IL2's `α_min` clause from W&B05's (18).** Under IL2's certificate `ε₂ ≤ −gᵀd` (IL3
linearity turns `ε₂α ≤ −αgᵀd` into it) and `γ_α ≤ 1`:
`α_min ≤ δ θ^{s_θ} / ε₂^{s_φ}`, which is IL2's `αmin` clause of `wb_theorem2`. Exact reals.

**Units (lead's rider 3, 2026-12-16).** This and the switching statements apply in ABSOLUTE
units — trial parameter `α` with `trial x α = x + α d`, `s` the absolute slope `gᵀd`, `ε₂` the
absolute certificate — which are `Commit`'s units since the rider-3 generalization (rungs
`αtop x · r^j`). In the units `α/α_max` they would not apply unscaled: (18) evaluated on the
rescaled slope `α_max·gᵀd` and converted back keeps only its second term (the first, `γ_θ`, picks
up `α_max`; the third, `δθ^{s_θ}/(−s)^{s_φ}`, picks up `α_max^{1−s_φ}`), and (9) there reads
`δ·α_max^{1−s_φ}` for `δ`. Note that `v021_criticality_run`, which feeds `wb_theorem2`, is still
stated at `αtop ≡ 1` (see its docstring). -/
theorem alphaMin_le_IL2 {γα : ℝ} (hγα0 : 0 < γα) (hγα1 : γα ≤ 1) {θ s ε₂ : ℝ}
    (hθ : 0 ≤ θ) (hε₂ : 0 < ε₂) (hcert : ε₂ ≤ -s) :
    P.alphaMin γα θ s ≤ P.δ * θ ^ P.sθ / ε₂ ^ P.sφ := by
  have hs : s < 0 := by linarith
  have hns : 0 < -s := by linarith
  have _ := hγα0
  unfold FilterParams.alphaMin
  split_ifs
  have hnum : 0 ≤ P.δ * θ ^ P.sθ := mul_nonneg P.hδ.le (Real.rpow_nonneg hθ _)
  have hE : 0 < ε₂ ^ P.sφ := Real.rpow_pos_of_pos hε₂ _
  have hpow : ε₂ ^ P.sφ ≤ (-s) ^ P.sφ :=
    Real.rpow_le_rpow hε₂.le hcert (by linarith [P.hsφ])
  have h1 : P.δ * θ ^ P.sθ / (-s) ^ P.sφ ≤ P.δ * θ ^ P.sθ / ε₂ ^ P.sφ :=
    div_le_div_of_nonneg_left hnum hE hpow
  have hM0 : 0 ≤ min P.γθ (min (P.γφ * θ / -s) (P.δ * θ ^ P.sθ / (-s) ^ P.sφ)) :=
    le_min P.hγθ0.le (le_min (div_nonneg (mul_nonneg P.hγφ0.le hθ) hns.le)
      (div_nonneg hnum (Real.rpow_nonneg hns.le _)))
  have h2 : min P.γθ (min (P.γφ * θ / -s) (P.δ * θ ^ P.sθ / (-s) ^ P.sφ)) ≤
      P.δ * θ ^ P.sθ / (-s) ^ P.sφ := (min_le_right _ _).trans (min_le_right _ _)
  have h3 : γα * min P.γθ (min (P.γφ * θ / -s) (P.δ * θ ^ P.sθ / (-s) ^ P.sφ)) ≤
      min P.γθ (min (P.γφ * θ / -s) (P.δ * θ ^ P.sθ / (-s) ^ P.sφ)) := by
    nlinarith
  linarith

/-! ## The WB06 §3.9 rule row: two consecutive tiny steps end the μ-phase -/

/-- **WB06 §3.9 as a RULE ROW of the abstract model** (a hypothesis on the rule set, NOT a code
fact; no v0.2.1 code is claimed). `ev k` marks commit `k` as the LAST commit of its μ-phase:
after it either μ is reduced or, when μ is already at most `tol/10`, the run terminates with a
warning — either way the phase ends. The row: if commits `k` and `k + 1` are both `tiny` and lie
in the same phase (`¬ ev k`), then commit `k + 1` ends the phase. Lead's resolution
(2026-12-16) of the WB06 §3.9 check: the full step `α_max` is taken when the scaled step is below
`10·ε_mach`; TWO CONSECUTIVE tiny steps reduce μ; an isolated tiny step is therefore NOT a phase
boundary, and H-TINY stays a hypothesis (`tinyRow_not_hTiny`). -/
def TinyRowWB06 (lab : ℕ → Option Exc) (ev : ℕ → Prop) : Prop :=
  ∀ k, lab k = some .tiny → ¬ ev k → lab (k + 1) = some .tiny → ev (k + 1)

/-- Within a phase segment (no phase end at indices `a ≤ k < b`), no two consecutive commits
`k, k + 1 < b` are both tiny. -/
theorem tiny_isolated_in_phase {lab : ℕ → Option Exc} {ev : ℕ → Prop}
    (hrow : TinyRowWB06 lab ev) {a b : ℕ} (hph : ∀ k, a ≤ k → k < b → ¬ ev k) {k : ℕ}
    (hak : a ≤ k) (hkb : k + 1 < b) :
    ¬ (lab k = some .tiny ∧ lab (k + 1) = some .tiny) := by
  rintro ⟨h1, h2⟩
  exact hph (k + 1) (by omega) hkb (hrow k h1 (hph k hak (by omega)) h2)

/-- In the final (infinite) phase — the scope of `v021_no_cycle`, `v021_theta_tendsto` and
`wb_theorem2` (F9) — tiny labels are isolated: a tiny commit is never followed by another. -/
theorem tiny_isolated_final_phase {lab : ℕ → Option Exc} {ev : ℕ → Prop}
    (hrow : TinyRowWB06 lab ev) {a : ℕ} (hph : ∀ k ≥ a, ¬ ev k) {k : ℕ} (hak : a ≤ k)
    (htiny : lab k = some .tiny) : lab (k + 1) ≠ some .tiny :=
  fun h2 => hph (k + 1) (by omega) (hrow k htiny (hph k hak) h2)

/-- Counting form: in the final phase, among any `n` consecutive commits at most `(n + 1) / 2`
are tiny. -/
theorem tiny_count_le {lab : ℕ → Option Exc} {ev : ℕ → Prop}
    (hrow : TinyRowWB06 lab ev) {a : ℕ} (hph : ∀ k ≥ a, ¬ ev k) (n : ℕ) :
    ((Finset.range n).filter (fun i => lab (a + i) = some .tiny)).card ≤ (n + 1) / 2 := by
  have hpair : ∀ i, (if lab (a + i) = some .tiny then 1 else 0) +
      (if lab (a + (i + 1)) = some .tiny then 1 else 0) ≤ 1 := by
    intro i
    by_cases h1 : lab (a + i) = some .tiny
    · have h2 := tiny_isolated_final_phase hrow hph (Nat.le_add_right a i) h1
      rw [show a + i + 1 = a + (i + 1) by omega] at h2
      simp [h1, h2]
    · split_ifs <;> omega
  have key : ∀ n, ((Finset.range n).filter (fun i => lab (a + i) = some .tiny)).card ≤
      (n + 1) / 2 ∧
      ((Finset.range (n + 1)).filter (fun i => lab (a + i) = some .tiny)).card ≤ (n + 2) / 2 := by
    intro n
    induction n with
    | zero =>
      refine ⟨by simp, ?_⟩
      rw [Finset.card_filter, Finset.sum_range_succ, Finset.sum_range_zero]
      split_ifs <;> omega
    | succ n ih =>
      refine ⟨ih.2, ?_⟩
      rw [Finset.card_filter] at ih ⊢
      rw [Finset.sum_range_succ, Finset.sum_range_succ]
      have := hpair n
      omega
  exact (key n).1

/-- **RULE-LEVEL independence witness: the WB06 §3.9 row does not discharge H-TINY.** The labels
`tiny, none, tiny, none, …` in one never-ending phase satisfy `TinyRowWB06` and carry infinitely
many tiny labels. So an isolated tiny step is not a phase boundary, and H-TINY (finitely many tiny
steps per phase, part of `hfin`) stays a hypothesis of `v021_no_cycle` and
`v021_theta_tendsto`. Class: RULE-LEVEL (about the rule row only). -/
theorem tinyRow_not_hTiny :
    ∃ lab : ℕ → Option Exc, TinyRowWB06 lab (fun _ => False) ∧
      ∀ K, ∃ k ≥ K, lab k = some .tiny := by
  refine ⟨fun k => if k % 2 = 0 then some .tiny else none, ?_, fun K => ⟨2 * K, by omega, ?_⟩⟩
  · intro k h1 _ h2
    have e1 : k % 2 = 0 := by by_contra hc; simp [hc] at h1
    have e2 : (k + 1) % 2 = 0 := by by_contra hc; simp [hc] at h2
    omega
  · simp

end IpmV021

end GlobalizationProofs
