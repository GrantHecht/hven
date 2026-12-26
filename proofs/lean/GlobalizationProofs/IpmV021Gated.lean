import GlobalizationProofs.IpmV021A7

/-!
# The stricter (gated) filter update of the v0.2.1 line search

**Status: PROVED; REVIEWED 2026-12-17 (independent review, signed off, no blocking finding; PROCESS rule 2; `GlobalizationProofs/README.md`, review record 2026-12-17, stricter filter update).** Kind (B): theorems about an ABSTRACT rule. The
rule is the one `ipm.filter_augment_above_theta_min` (experimental key 27, off by default; the
stricter update) selects on the code path with `ipm.line_search_alpha_min` on; the key is refused
when `ipm.line_search_alpha_min` is off.

**Code anchors, commit `b9d121bbd`** (read against the definitions below; each was checked to do
what the Lean definition says):
* `src/ipm/ipm_solver.cpp:1269-1278`: only under `ipm.line_search_alpha_min`, the solver calls
  `set_published_filter_augmentation(!filter_augment_above_theta_min)`. Key off: the published
  rule (`A7Keep`, `CommitA7`); key on: the stricter rule (`CaseIKeep`, `CommitGated`).
* `src/ipm/ipm_options.cpp:373-380`: `validate()` refuses the key while
  `ipm.line_search_alpha_min` reads false (off it every H-type accept already augments), so
  `CommitGated` is only ever the relation on the `CommitA7` acceptance path.
* `src/ipm/ipm_solver_globalization.cpp:2304-2312`: an accept by the gated switching condition
  (`θ ≤ θ_min` and (19)) plus Armijo (20) sets the A-7 verdict true and leaves the filter
  unchanged, whatever the key (`CaseIKeep`, contained in both rules; `keepBetween_caseI`).
* `src/ipm/ipm_solver_globalization.cpp:2321-2341`: every other accept is H-type; its verdict is
  the flag AND ungated (19) AND (20). With the key on the flag is false, so the verdict is false
  (`CaseIKeep` fails for every accept from `θ_k > θ_min`: `commitGated_closed_aug`); with it off
  the verdict is the published test (`A7Keep`).
* `src/ipm/ipm_solver_globalization.cpp:2707-2711`: the filter is augmented iff `h_type` and not
  the verdict (the keep/augment split of `ladderKeep`/`ladderAug`/`socKeep`/`socAug`).
* `src/ipm/ipm_solver_globalization.cpp:1795-1803`: an accepted second-order correction goes
  through the same acceptance with the original step and slope (`socKeep`/`socAug`).
* `include/hven/detail/ipm/globalization/switching_acceptance.h:162-163` (the setter),
  `:242-247` (the verdict); `filter_acceptance.h:116-122` (the rule's statement);
  `include/hven/detail/core/experimental_registry.h:385` (key 27).

**The rule.** Acceptance, the `α_min` rule, the second-order correction and restoration are those
of `IpmV021A7` (`AccG`, `AccPtG`, `SocReachedG`, the same constructors). Only the filter update
differs:
* the published rule (WB06 A-7, `A7Keep`, the default) leaves the filter unchanged iff (19)
  WITHOUT the θ_min gate and (20) hold at the accepted step;
* the stricter rule (`CaseIKeep`) leaves it unchanged iff the step was accepted by Case I of
  WB06 A-5.4, i.e. `θ(x_k) ≤ θ_min`, (19) and (20). With `θ_min > 0` every step accepted by
  Case II — in particular every step accepted from a point above `θ_min` — augments the filter.
The two differ exactly on a Case-II accept at a closed gate with (19) and (20) holding:
augmented here, kept by A-7 (`commitGated_closed_aug`, `IpmV021A7.ladderKeep_closed_gate`); at an
open gate they agree (`commitK_open_commitA7`, `commitA7_open_commitK`).

**One relation, both rules as instances.** `CommitK K` is the commit relation of `CommitA7` with
the keep-predicate `K` as a parameter. Every result below is proved once, for every `K` with
`CaseIKeep ⊆ K ⊆ A7Keep` (`KeepBetween`): a kept accepted point then satisfies (19) and (20), an
augmenting one passed (18), and at an open gate `K` is `A7Keep`. `CommitGated` is `CommitK` at
`CaseIKeep`; `CommitA7` is `CommitK` at `A7Keep` (`commitA7_iff_commitK`). The reviewed
`CommitA7` and its theorems are unchanged (their statements and proofs); the generic theorems
re-derive them through `commitA7_iff_commitK` as a cross-check, not as their proofs: the instances
`v021K_T1_A7`, `v021K_no_cycle_A7`, `v021K_theta_tendsto_A7`, `v021K_theorem2_A7` (end of file;
instances, added after the review) carry exactly the statements of the `v021A_*` theorems.

**What is proved for the stricter rule** (hypotheses on the ORIGINAL data `D`, exactly those of
the published rule's theorems in `IpmV021A7`): the bridge from line-search termination
(`lsOut_commitGated`, `v021G_ls_terminates`); T1 (`v021G_T1`, `v021G_T1_mono`); no cycling
(`v021G_no_cycle`, `0 ≤ θ_min`); `θ → 0` (`v021G_theta_tendsto`, `0 ≤ θ_min`); WB05 Theorem 2
end to end (`v021G_theorem2`, `0 < θ_min` and `hcoh`, for the reasons given at
`IpmV021A7.v021A_theorem2`). None of these needs a hypothesis the published rule's theorem does
not. Each hypothesis is used by the proof; no claim is made that a weaker set would not suffice
(`0 ≤ θ_min` is used for the closed-gate augmenting step being restoration-shaped, `0 < θ_min`
for the gate to open eventually, `hcoh` for the open-gate tail's rejection clauses).

**Tolerance gaps (rule 7).** Exact reals, as `IpmV021A7`: the code compares `θ ≤ θ_min`,
evaluates (19) with `std::pow`, uses the roundoff-relaxed Armijo test under the key and a margined
filter entry; the statements do not cover a run with infinitely many steps that pass only through
the round-off slack of (18) or (20), nor T1 (i) at a step that passes (18) only through it.
`θ_min`'s lazy derivation from `θ₀` is not modelled. One μ-phase (F9). The
filter-reset heuristic is an exception, not modelled by the unlabelled constructors.
-/

namespace GlobalizationProofs

namespace IpmV021

namespace Gated

open Filter Topology SqpQuadratic SqpCriticality LSTerm SocCommit Gate A7

variable {X : Type} (P : FilterParams) (η : ℝ) (D : LSData X)

/-! ## The rule -/

/-- **The stricter keep test** on an accepted point `y` judged at `α`: the step is a Case-I step
of WB06 A-5.4 (`θ(x_k) ≤ θ_min` and (19), the gated switching condition) with (20). The filter is
left unchanged iff it holds. Exact reals (rule 7). -/
def CaseIKeep (θmin : ℝ) (st : FSt X) (α : ℝ) (y : X) : Prop :=
  P.gswitching (some θmin) (curM D st) (D.model st.x α) α ∧
    armijo η (curM D st) (D.meas y) (D.model st.x α)

/-- **A keep-predicate between the two rules**: every Case-I step is kept, and every kept step
satisfies A-7's test ((19) without the gate and (20)). -/
def KeepBetween (θmin : ℝ) (K : FSt X → ℝ → X → Prop) : Prop :=
  (∀ st α y, CaseIKeep P η D θmin st α y → K st α y) ∧
    ∀ st α y, K st α y → A7Keep P η D st α y

/-- **The commit relation with the keep-predicate as a parameter.** The constructors are those of
`IpmV021A7.CommitA7` (same `AccG`, `AccPtG`, `SocReachedG`, `α_min` rule, restoration and
exception), with `K` in place of `A7Keep` in `ladderKeep`/`ladderAug`/`socKeep`/`socAug`.
Exact reals (rule 7). -/
inductive CommitK (K : FSt X → ℝ → X → Prop) (θmin r : ℝ) (αtop αmin : X → ℝ) (S : SocRule X)
    (ExcOK : Exc → FSt X → FSt X → Prop) : Option Exc → FSt X → FSt X → Prop
  | ladderKeep (st : FSt X) (j : ℕ) (hmin : j = 0 ∨ αmin st.x ≤ αtop st.x * r ^ j)
      (hfirst : ∀ i < j, ¬ AccG P η D θmin S st (αtop st.x * r ^ i))
      (hacc : AccG P η D θmin S st (αtop st.x * r ^ j))
      (hkeep : K st (αtop st.x * r ^ j) (D.trial st.x (αtop st.x * r ^ j))) :
      CommitK K θmin r αtop αmin S ExcOK none st ⟨D.trial st.x (αtop st.x * r ^ j), st.s⟩
  | ladderAug (st : FSt X) (j : ℕ) (hmin : j = 0 ∨ αmin st.x ≤ αtop st.x * r ^ j)
      (hfirst : ∀ i < j, ¬ AccG P η D θmin S st (αtop st.x * r ^ i))
      (hacc : AccG P η D θmin S st (αtop st.x * r ^ j))
      (hkeep : ¬ K st (αtop st.x * r ^ j) (D.trial st.x (αtop st.x * r ^ j))) :
      CommitK K θmin r αtop αmin S ExcOK none st
        ⟨D.trial st.x (αtop st.x * r ^ j), st.s ∪ P.openRegion (curM D st)⟩
  | restore (st : FSt X) (y : X) (hθ : 0 < (curM D st).θ)
      (hrej : ∀ j : ℕ, (j = 0 ∨ αmin st.x ≤ αtop st.x * r ^ j) →
        ¬ AccG P η D θmin S st (αtop st.x * r ^ j))
      (hm : (D.meas y).pair ∉ st.s) (hp : P.suffRed (curM D st) (D.meas y)) :
      CommitK K θmin r αtop αmin S ExcOK none st ⟨y, st.s ∪ P.openRegion (curM D st)⟩
  | exc (e : Exc) (st st' : FSt X) (h : ExcOK e st st') :
      CommitK K θmin r αtop αmin S ExcOK (some e) st st'
  | socKeep (st : FSt X) (p : ℕ) (hrej0 : ¬ AccG P η D θmin S st (αtop st.x))
      (hreach : SocReachedG P η D θmin αtop S st p) (hev : S.ev (S.pt st.x p))
      (hacc : AccPtG P η D θmin st (αtop st.x) (S.pt st.x p))
      (hkeep : K st (αtop st.x) (S.pt st.x p)) :
      CommitK K θmin r αtop αmin S ExcOK none st ⟨S.pt st.x p, st.s⟩
  | socAug (st : FSt X) (p : ℕ) (hrej0 : ¬ AccG P η D θmin S st (αtop st.x))
      (hreach : SocReachedG P η D θmin αtop S st p) (hev : S.ev (S.pt st.x p))
      (hacc : AccPtG P η D θmin st (αtop st.x) (S.pt st.x p))
      (hkeep : ¬ K st (αtop st.x) (S.pt st.x p)) :
      CommitK K θmin r αtop αmin S ExcOK none st
        ⟨S.pt st.x p, st.s ∪ P.openRegion (curM D st)⟩

/-- A labelled run of `CommitK`. -/
def LRunK (K : FSt X → ℝ → X → Prop) (θmin r : ℝ) (αtop αmin : X → ℝ) (S : SocRule X)
    (ExcOK : Exc → FSt X → FSt X → Prop) (lab : ℕ → Option Exc) (seq : ℕ → FSt X) : Prop :=
  ∀ k, CommitK P η D K θmin r αtop αmin S ExcOK (lab k) (seq k) (seq (k + 1))

/-- **The stricter commit relation**: `CommitK` with the keep-predicate `CaseIKeep` (the filter
is left unchanged iff the accepted step is a Case-I step). Exact reals (rule 7). -/
abbrev CommitGated (θmin r : ℝ) (αtop αmin : X → ℝ) (S : SocRule X)
    (ExcOK : Exc → FSt X → FSt X → Prop) : Option Exc → FSt X → FSt X → Prop :=
  CommitK P η D (CaseIKeep P η D θmin) θmin r αtop αmin S ExcOK

/-- A labelled run of the stricter commit relation. -/
abbrev LRunGated (θmin r : ℝ) (αtop αmin : X → ℝ) (S : SocRule X)
    (ExcOK : Exc → FSt X → FSt X → Prop) (lab : ℕ → Option Exc) (seq : ℕ → FSt X) : Prop :=
  LRunK P η D (CaseIKeep P η D θmin) θmin r αtop αmin S ExcOK lab seq

/-- The stricter rule's keep-predicate lies between the two rules. -/
theorem keepBetween_caseI (θmin : ℝ) : KeepBetween P η D θmin (CaseIKeep P η D θmin) :=
  ⟨fun _ _ _ h => h, fun _ _ _ h => ⟨h.1.2, h.2⟩⟩

/-- The published rule's keep-predicate lies between the two rules. -/
theorem keepBetween_A7 (θmin : ℝ) : KeepBetween P η D θmin (A7Keep P η D) :=
  ⟨fun _ _ _ h => ⟨h.1.2, h.2⟩, fun _ _ _ h => h⟩

variable {P η D}

/-- **`CommitA7` is `CommitK` at `A7Keep`**, for every label. -/
theorem commitA7_iff_commitK {θmin r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} {l : Option Exc} {st st' : FSt X} :
    CommitA7 P η D θmin r αtop αmin S ExcOK l st st' ↔
      CommitK P η D (A7Keep P η D) θmin r αtop αmin S ExcOK l st st' := by
  constructor
  · intro h
    cases h with
    | ladderKeep _ j hmin hfirst hacc hk => exact .ladderKeep _ j hmin hfirst hacc hk
    | ladderAug _ j hmin hfirst hacc hk => exact .ladderAug _ j hmin hfirst hacc hk
    | restore _ y hθ hrej hm hp => exact .restore _ y hθ hrej hm hp
    | exc e _ _ hx => exact .exc e _ _ hx
    | socKeep _ p hrej0 hreach hev hacc hk => exact .socKeep _ p hrej0 hreach hev hacc hk
    | socAug _ p hrej0 hreach hev hacc hk => exact .socAug _ p hrej0 hreach hev hacc hk
  · intro h
    cases h with
    | ladderKeep _ j hmin hfirst hacc hk => exact .ladderKeep _ j hmin hfirst hacc hk
    | ladderAug _ j hmin hfirst hacc hk => exact .ladderAug _ j hmin hfirst hacc hk
    | restore _ y hθ hrej hm hp => exact .restore _ y hθ hrej hm hp
    | exc e _ _ hx => exact .exc e _ _ hx
    | socKeep _ p hrej0 hreach hev hacc hk => exact .socKeep _ p hrej0 hreach hev hacc hk
    | socAug _ p hrej0 hreach hev hacc hk => exact .socAug _ p hrej0 hreach hev hacc hk

/-! ## Reading lemmas -/

/-- **A kept accepted point** (any `K` between the rules): it is not in the filter and (19) and
(20) hold at it. -/
theorem accPtG_keepK {θmin α : ℝ} {K : FSt X → ℝ → X → Prop} (hK : KeepBetween P η D θmin K)
    {st : FSt X} {y : X} (hacc : AccPtG P η D θmin st α y) (hkeep : K st α y) :
    (D.meas y).pair ∉ st.s ∧ P.switching (curM D st) (D.model st.x α) α ∧
      armijo η (curM D st) (D.meas y) (D.model st.x α) := by
  have hk := hK.2 st α y hkeep
  rcases hacc with ⟨hm, -, -⟩ | ⟨hm, -, -⟩
  · exact ⟨hm, hk.1, hk.2⟩
  · exact ⟨hm, hk.1, hk.2⟩

/-- **An augmenting accepted point** (any `K` between the rules): it was accepted by (18) (Case
II), is not in the filter, and EITHER ungated (19) fails OR the gate is closed. -/
theorem accPtG_augK {θmin α : ℝ} {K : FSt X → ℝ → X → Prop} (hK : KeepBetween P η D θmin K)
    {st : FSt X} {y : X} (hacc : AccPtG P η D θmin st α y) (hkeep : ¬ K st α y) :
    (D.meas y).pair ∉ st.s ∧ P.suffRed (curM D st) (D.meas y) ∧
      (¬ P.switching (curM D st) (D.model st.x α) α ∨ θmin < (curM D st).θ) := by
  rcases hacc with ⟨hm, hg, harm⟩ | ⟨hm, hng, hp⟩
  · exact absurd (hK.1 st α y ⟨hg, harm⟩) hkeep
  · refine ⟨hm, hp, ?_⟩
    by_cases hs : P.switching (curM D st) (D.model st.x α) α
    · right
      by_contra hc
      exact hng ⟨not_lt.mp hc, hs⟩
    · exact Or.inl hs

/-- **At an open gate every `K` between the rules is A-7's test.** -/
theorem keepK_open_iff {θmin α : ℝ} {K : FSt X → ℝ → X → Prop} (hK : KeepBetween P η D θmin K)
    {st : FSt X} {y : X} (hopen : (curM D st).θ ≤ θmin) :
    K st α y ↔ A7Keep P η D st α y :=
  ⟨hK.2 st α y, fun h => hK.1 st α y ⟨⟨hopen, h.1⟩, h.2⟩⟩

/-- **The stricter keep test at an open gate is A-7's test**; at a closed gate it fails. -/
theorem caseIKeep_open_iff {θmin α : ℝ} {st : FSt X} {y : X} (hopen : (curM D st).θ ≤ θmin) :
    CaseIKeep P η D θmin st α y ↔ A7Keep P η D st α y :=
  keepK_open_iff (keepBetween_caseI P η D θmin) hopen

theorem caseIKeep_closed {θmin α : ℝ} {st : FSt X} {y : X} (hθ : θmin < (curM D st).θ) :
    ¬ CaseIKeep P η D θmin st α y :=
  fun h => absurd h.1.1 (not_le.mpr hθ)

/-- **Where the rules differ** (the stricter rule): at a closed gate (`θ(x_k) > θ_min`) every
unlabelled stricter commit AUGMENTS the filter by the open region of the current point, whatever
(19) and (20) say at the accepted step. (Under A-7 the same step is kept when (19) and (20) hold,
`IpmV021A7.ladderKeep_closed_gate`.) -/
theorem commitGated_closed_aug {θmin r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} {st st' : FSt X} (hθ : θmin < (curM D st).θ)
    (h : CommitGated P η D θmin r αtop αmin S ExcOK none st st') :
    st'.s = st.s ∪ P.openRegion (curM D st) := by
  cases h with
  | ladderKeep _ j _ _ _ hk => exact absurd hk (caseIKeep_closed hθ)
  | ladderAug => rfl
  | restore => rfl
  | socKeep _ p _ _ _ _ hk => exact absurd hk (caseIKeep_closed hθ)
  | socAug => rfl

/-- **Where the rules agree** (any `K` between them): at an open gate a `CommitK` commit is a
`CommitA7` commit. -/
theorem commitK_open_commitA7 {θmin r : ℝ} {K : FSt X → ℝ → X → Prop}
    (hK : KeepBetween P η D θmin K) {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} {st st' : FSt X} (hopen : (curM D st).θ ≤ θmin)
    (h : CommitK P η D K θmin r αtop αmin S ExcOK none st st') :
    CommitA7 P η D θmin r αtop αmin S ExcOK none st st' := by
  cases h with
  | ladderKeep _ j hmin hfirst hacc hk =>
    exact .ladderKeep _ j hmin hfirst hacc ((keepK_open_iff hK hopen).mp hk)
  | ladderAug _ j hmin hfirst hacc hk =>
    exact .ladderAug _ j hmin hfirst hacc (fun h => hk ((keepK_open_iff hK hopen).mpr h))
  | restore _ y hθ hrej hm hp => exact .restore _ y hθ hrej hm hp
  | socKeep _ p hrej0 hreach hev hacc hk =>
    exact .socKeep _ p hrej0 hreach hev hacc ((keepK_open_iff hK hopen).mp hk)
  | socAug _ p hrej0 hreach hev hacc hk =>
    exact .socAug _ p hrej0 hreach hev hacc (fun h => hk ((keepK_open_iff hK hopen).mpr h))

/-- **Where the rules agree, converse**: at an open gate a `CommitA7` commit is a `CommitK`
commit (any `K` between the rules). -/
theorem commitA7_open_commitK {θmin r : ℝ} {K : FSt X → ℝ → X → Prop}
    (hK : KeepBetween P η D θmin K) {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} {st st' : FSt X} (hopen : (curM D st).θ ≤ θmin)
    (h : CommitA7 P η D θmin r αtop αmin S ExcOK none st st') :
    CommitK P η D K θmin r αtop αmin S ExcOK none st st' := by
  cases h with
  | ladderKeep _ j hmin hfirst hacc hk =>
    exact .ladderKeep _ j hmin hfirst hacc ((keepK_open_iff hK hopen).mpr hk)
  | ladderAug _ j hmin hfirst hacc hk =>
    exact .ladderAug _ j hmin hfirst hacc (fun h => hk ((keepK_open_iff hK hopen).mp h))
  | restore _ y hθ hrej hm hp => exact .restore _ y hθ hrej hm hp
  | socKeep _ p hrej0 hreach hev hacc hk =>
    exact .socKeep _ p hrej0 hreach hev hacc ((keepK_open_iff hK hopen).mpr hk)
  | socAug _ p hrej0 hreach hev hacc hk =>
    exact .socAug _ p hrej0 hreach hev hacc (fun h => hk ((keepK_open_iff hK hopen).mp h))

/-! ## From the line search to the relation -/

/-- **Every line-search outcome that is not a restoration request is a `CommitK` commit**, for
every keep-predicate `K` (the filter update is decided after the search). As
`IpmV021A7.lsOut_commitA7`; no coherence hypothesis. Exact reals (rule 7). -/
theorem lsOut_commitK {θmin r : ℝ} {K : FSt X → ℝ → X → Prop} {αtop αmin : X → ℝ}
    {S : SocRule X} {st : FSt X} {ExcOK : Exc → FSt X → FSt X → Prop} (hr0 : 0 ≤ r)
    (hαtop : 0 ≤ αtop st.x) (o : LSOut P η (D.gated (some θmin)) r αtop αmin S st)
    (hres : ¬ o.IsRestore) :
    ∃ st', CommitK P η D K θmin r αtop αmin S ExcOK none st st' := by
  obtain ⟨st', h⟩ := lsOut_commitA7 (ExcOK := ExcOK) hr0 hαtop o hres
  -- the search part is `CommitA7`'s; re-decide the filter update with `K`
  cases (commitA7_iff_commitK.mp h) with
  | ladderKeep _ j hmin hfirst hacc _ =>
    by_cases hk : K st (αtop st.x * r ^ j) (D.trial st.x (αtop st.x * r ^ j))
    · exact ⟨_, .ladderKeep st j hmin hfirst hacc hk⟩
    · exact ⟨_, .ladderAug st j hmin hfirst hacc hk⟩
  | ladderAug _ j hmin hfirst hacc _ =>
    by_cases hk : K st (αtop st.x * r ^ j) (D.trial st.x (αtop st.x * r ^ j))
    · exact ⟨_, .ladderKeep st j hmin hfirst hacc hk⟩
    · exact ⟨_, .ladderAug st j hmin hfirst hacc hk⟩
  | restore _ y hθ hrej hm hp => exact ⟨_, .restore st y hθ hrej hm hp⟩
  | socKeep _ p hrej0 hreach hev hacc _ =>
    by_cases hk : K st (αtop st.x) (S.pt st.x p)
    · exact ⟨_, .socKeep st p hrej0 hreach hev hacc hk⟩
    · exact ⟨_, .socAug st p hrej0 hreach hev hacc hk⟩
  | socAug _ p hrej0 hreach hev hacc _ =>
    by_cases hk : K st (αtop st.x) (S.pt st.x p)
    · exact ⟨_, .socKeep st p hrej0 hreach hev hacc hk⟩
    · exact ⟨_, .socAug st p hrej0 hreach hev hacc hk⟩

/-- **The bridge for the stricter rule.** Every non-restoration outcome of the gated line search
is a `CommitGated` commit. No hypothesis beyond `IpmV021A7.lsOut_commitA7`'s. -/
theorem lsOut_commitGated {θmin r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X} {st : FSt X}
    {ExcOK : Exc → FSt X → FSt X → Prop} (hr0 : 0 ≤ r) (hαtop : 0 ≤ αtop st.x)
    (o : LSOut P η (D.gated (some θmin)) r αtop αmin S st) (hres : ¬ o.IsRestore) :
    ∃ st', CommitGated P η D θmin r αtop αmin S ExcOK none st st' :=
  lsOut_commitK hr0 hαtop o hres

/-- **Termination of the line search, with the bridge to `CommitK`**: with `0 < r < 1`,
`αtop > 0` and `α_min > 0` there is exactly one terminating trace, with at most
`1 + pmax + Jmin` trials, and unless it requests restoration it is a `CommitK` commit. As
`IpmV021A7.v021A_ls_terminates`. Exact reals (rule 7). -/
theorem v021K_ls_terminates {θmin r : ℝ} (K : FSt X → ℝ → X → Prop) {αtop αmin : X → ℝ}
    (S : SocRule X) (st : FSt X) {ExcOK : Exc → FSt X → FSt X → Prop} (hr0 : 0 < r)
    (hr1 : r < 1) (hαtop : 0 < αtop st.x) (hαmin : 0 < αmin st.x) :
    ∃ o : LSOut P η (D.gated (some θmin)) r αtop αmin S st,
      (∀ o' : LSOut P η (D.gated (some θmin)) r αtop αmin S st, o' = o) ∧
      o.trials ≤ 1 + S.pmax + Jmin r (αtop st.x) (αmin st.x) ∧
      (¬ o.IsRestore → ∃ st', CommitK P η D K θmin r αtop αmin S ExcOK none st st') := by
  obtain ⟨⟨o⟩, huniq, hbound⟩ := ls_terminates_alphaMin_gated P η D S st hr0 hr1 hαtop hαmin
  exact ⟨o, fun o' => huniq o' o, hbound o, lsOut_commitK hr0.le hαtop.le o⟩

/-- **Termination of the stricter rule's line search, with the bridge to `CommitGated`.** The
hypotheses of `IpmV021A7.v021A_ls_terminates`. Exact reals (rule 7). -/
theorem v021G_ls_terminates {θmin r : ℝ} {αtop αmin : X → ℝ} (S : SocRule X) (st : FSt X)
    {ExcOK : Exc → FSt X → FSt X → Prop} (hr0 : 0 < r) (hr1 : r < 1) (hαtop : 0 < αtop st.x)
    (hαmin : 0 < αmin st.x) :
    ∃ o : LSOut P η (D.gated (some θmin)) r αtop αmin S st,
      (∀ o' : LSOut P η (D.gated (some θmin)) r αtop αmin S st, o' = o) ∧
      o.trials ≤ 1 + S.pmax + Jmin r (αtop st.x) (αmin st.x) ∧
      (¬ o.IsRestore → ∃ st', CommitGated P η D θmin r αtop αmin S ExcOK none st st') :=
  v021K_ls_terminates (CaseIKeep P η D θmin) S st hr0 hr1 hαtop hαmin

/-! ## T1 -/

/-- The shape of an unlabelled `CommitK` commit (any `K` between the rules). -/
theorem commitK_none_form {θmin r : ℝ} {K : FSt X → ℝ → X → Prop}
    (hK : KeepBetween P η D θmin K) {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} {st st' : FSt X}
    (h : CommitK P η D K θmin r αtop αmin S ExcOK none st st') :
    ∃ y, (D.meas y).pair ∉ st.s ∧ (st' = ⟨y, st.s⟩ ∨
      (P.suffRed (curM D st) (D.meas y) ∧ st' = ⟨y, st.s ∪ P.openRegion (curM D st)⟩)) := by
  cases h with
  | ladderKeep _ j _ _ hacc hk =>
    exact ⟨_, (accPtG_keepK hK (accG_accPtG hacc) hk).1, Or.inl rfl⟩
  | ladderAug _ j _ _ hacc hk =>
    obtain ⟨hm, hp, -⟩ := accPtG_augK hK (accG_accPtG hacc) hk
    exact ⟨_, hm, Or.inr ⟨hp, rfl⟩⟩
  | restore _ y _ _ hm hp => exact ⟨y, hm, Or.inr ⟨hp, rfl⟩⟩
  | socKeep _ p _ _ _ hacc hk => exact ⟨_, (accPtG_keepK hK hacc hk).1, Or.inl rfl⟩
  | socAug _ p _ _ _ hacc hk =>
    obtain ⟨hm, hp, -⟩ := accPtG_augK hK hacc hk
    exact ⟨_, hm, Or.inr ⟨hp, rfl⟩⟩

theorem commitK_none_lands_admissible {θmin r : ℝ} {K : FSt X → ℝ → X → Prop}
    (hK : KeepBetween P η D θmin K) {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} {st st' : FSt X}
    (h : CommitK P η D K θmin r αtop αmin S ExcOK none st st') :
    (curM D st').pair ∉ st'.s := by
  obtain ⟨y, hm, rfl | ⟨hp, rfl⟩⟩ := commitK_none_form hK h
  · exact hm
  · rintro (hin | hin)
    · exact hm hin
    · exact not_mem_openRegion_of_suffRed P hp hin

theorem commitK_shape_step {θmin r : ℝ} {K : FSt X → ℝ → X → Prop} {αtop αmin : X → ℝ}
    {S : SocRule X} {ExcOK : Exc → FSt X → FSt X → Prop} (hshape : ShapeOK P ExcOK)
    {l : Option Exc} {st st' : FSt X} (h : CommitK P η D K θmin r αtop αmin S ExcOK l st st')
    (hup : FilterParams.UpClosed st.s) (hF0 : P.F0 ⊆ st.s) :
    FilterParams.UpClosed st'.s ∧ P.F0 ⊆ st'.s := by
  cases h with
  | ladderKeep | socKeep => exact ⟨hup, hF0⟩
  | ladderAug | restore | socAug =>
    exact ⟨FilterParams.upClosed_union hup (P.upClosed_openRegion _),
      hF0.trans Set.subset_union_left⟩
  | exc e st st' hexc =>
    rcases hshape e st st' hexc with ⟨G, hG, hs⟩ | hsh
    · rw [hs]; exact ⟨FilterParams.upClosed_union hup hG, hF0.trans Set.subset_union_left⟩
    · exact ⟨hsh.2.2, hsh.1⟩

theorem commitK_mono_step {θmin r : ℝ} {K : FSt X → ℝ → X → Prop} {αtop αmin : X → ℝ}
    {S : SocRule X} {ExcOK : Exc → FSt X → FSt X → Prop}
    (haug : ∀ e st st', ExcOK e st st' → ∃ G, FilterParams.UpClosed G ∧ st'.s = st.s ∪ G)
    {l : Option Exc} {st st' : FSt X} (h : CommitK P η D K θmin r αtop αmin S ExcOK l st st') :
    st.s ⊆ st'.s := by
  cases h with
  | ladderKeep | socKeep => exact subset_rfl
  | ladderAug | restore | socAug => exact Set.subset_union_left
  | exc e a b hexc =>
    obtain ⟨G, -, hs⟩ := haug _ _ _ hexc
    rw [hs]; exact Set.subset_union_left

/-- **T1 for `CommitK`** (any `K` between the rules). As `IpmV021A7.v021A_T1`. Exact reals
(rule 7). -/
theorem v021K_T1 {θmin r : ℝ} {K : FSt X → ℝ → X → Prop} (hK : KeepBetween P η D θmin K)
    {αtop αmin : X → ℝ} {S : SocRule X} {ExcOK : Exc → FSt X → FSt X → Prop}
    (hshape : ShapeOK P ExcOK) {lab : ℕ → Option Exc} {seq : ℕ → FSt X}
    (hrun : LRunK P η D K θmin r αtop αmin S ExcOK lab seq) (h0 : FilterInit P D (seq 0))
    (k : ℕ) :
    FilterParams.UpClosed (seq k).s ∧ P.F0 ⊆ (seq k).s ∧
      (lab k = none → (curM D (seq (k + 1))).pair ∉ (seq (k + 1)).s ∧
        (curM D (seq (k + 1))).θ < P.θmax) := by
  have hinv : ∀ n, FilterParams.UpClosed (seq n).s ∧ P.F0 ⊆ (seq n).s := by
    intro n
    induction n with
    | zero => rw [h0.1]; exact ⟨P.upClosed_F0, subset_rfl⟩
    | succ n ih => exact commitK_shape_step hshape (hrun n) ih.1 ih.2
  refine ⟨(hinv k).1, (hinv k).2, fun hl => ?_⟩
  have hk := hrun k
  rw [hl] at hk
  have hadm := commitK_none_lands_admissible hK hk
  refine ⟨hadm, ?_⟩
  by_contra hc
  exact hadm ((hinv (k + 1)).2 (not_lt.mp hc))

/-- **T1 for the stricter rule.** Along every labelled run from `F_0` whose exceptions have the
admissible shape, every filter is up-closed and contains `F_0`; one step after every unlabelled
commit the iterate is admissible and `θ < θ_max`. No hypothesis on `θ_min`, `r` or `αtop`, as
`IpmV021A7.v021A_T1`. Exact reals (rule 7). -/
theorem v021G_T1 {θmin r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} (hshape : ShapeOK P ExcOK) {lab : ℕ → Option Exc}
    {seq : ℕ → FSt X} (hrun : LRunGated P η D θmin r αtop αmin S ExcOK lab seq)
    (h0 : FilterInit P D (seq 0)) (k : ℕ) :
    FilterParams.UpClosed (seq k).s ∧ P.F0 ⊆ (seq k).s ∧
      (lab k = none → (curM D (seq (k + 1))).pair ∉ (seq (k + 1)).s ∧
        (curM D (seq (k + 1))).θ < P.θmax) :=
  v021K_T1 (keepBetween_caseI P η D θmin) hshape hrun h0 k

theorem v021K_T1_mono {θmin r : ℝ} {K : FSt X → ℝ → X → Prop} {αtop αmin : X → ℝ}
    {S : SocRule X} {ExcOK : Exc → FSt X → FSt X → Prop}
    (haug : ∀ e st st', ExcOK e st st' → ∃ G, FilterParams.UpClosed G ∧ st'.s = st.s ∪ G)
    {lab : ℕ → Option Exc} {seq : ℕ → FSt X}
    (hrun : LRunK P η D K θmin r αtop αmin S ExcOK lab seq)
    (k : ℕ) : ∀ j ≤ k, (seq j).s ⊆ (seq k).s := by
  have hstep : ∀ n, (seq n).s ⊆ (seq (n + 1)).s := fun n => commitK_mono_step haug (hrun n)
  induction k with
  | zero => intro j hj; rw [Nat.le_zero.mp hj]
  | succ n ih =>
    intro j hj
    rcases Nat.lt_or_ge j (n + 1) with hlt | hge
    · exact (ih j (Nat.lt_succ_iff.mp hlt)).trans (hstep n)
    · rw [le_antisymm hj hge]

/-- **T1 (ii) for the stricter rule when every exception only augments.** -/
theorem v021G_T1_mono {θmin r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop}
    (haug : ∀ e st st', ExcOK e st st' → ∃ G, FilterParams.UpClosed G ∧ st'.s = st.s ∪ G)
    {lab : ℕ → Option Exc} {seq : ℕ → FSt X}
    (hrun : LRunGated P η D θmin r αtop αmin S ExcOK lab seq)
    (k : ℕ) : ∀ j ≤ k, (seq j).s ⊆ (seq k).s :=
  v021K_T1_mono haug hrun k

/-! ## No cycling and θ → 0 -/

/-- **Every unlabelled `CommitK` commit is a point step of `D`** (any `K` between the rules).
Kept steps satisfy (19) and (20) (reference f-steps or `PtStep.keep`); augmenting steps with
¬(19) are reference h-steps or `PtStep.aug`; an augmenting step at a closed gate is
restoration-shaped (`θ > θ_min ≥ 0`, (18), not in the filter). -/
theorem commitK_none_ptStep {θmin r : ℝ} {K : FSt X → ℝ → X → Prop}
    (hK : KeepBetween P η D θmin K) (hθmin : 0 ≤ θmin) (hr0 : 0 < r) {αtop αmin : X → ℝ}
    (hαtop : ∀ x, 0 < αtop x) {S : SocRule X} {ExcOK : Exc → FSt X → FSt X → Prop}
    {st st' : FSt X} (h : CommitK P η D K θmin r αtop αmin S ExcOK none st st') :
    PtStep P η D αtop st st' := by
  cases h with
  | ladderKeep _ j _ _ hacc hk =>
    have hα : 0 < αtop st.x * r ^ j := mul_pos (hαtop _) (pow_pos hr0 j)
    obtain ⟨hm, hs, harm⟩ := accPtG_keepK hK (accG_accPtG hacc) hk
    exact .ref _ _ (RefStep.f (σ := P.strategy P.openRegion) st _ hα ⟨hm, hs, harm⟩)
  | ladderAug _ j _ _ hacc hk =>
    have hα : 0 < αtop st.x * r ^ j := mul_pos (hαtop _) (pow_pos hr0 j)
    obtain ⟨hm, hp, hns | hθ⟩ := accPtG_augK hK (accG_accPtG hacc) hk
    · exact .ref _ _ (RefStep.h (σ := P.strategy P.openRegion) st _ hα ⟨hm, hns, hp⟩)
    · exact .ref _ _ (RefStep.restore (σ := P.strategy P.openRegion) st _
        (lt_of_le_of_lt hθmin hθ) hm hp)
  | restore _ y hθ _ hm hp =>
    exact .ref _ _ (RefStep.restore (σ := P.strategy P.openRegion) st y hθ hm hp)
  | socKeep _ p _ _ _ hacc hk =>
    obtain ⟨hm, hs, harm⟩ := accPtG_keepK hK hacc hk
    exact .keep _ _ hm hs harm
  | socAug _ p _ _ _ hacc hk =>
    obtain ⟨hm, hp, hns | hθ⟩ := accPtG_augK hK hacc hk
    · exact .aug _ _ hm hns hp
    · exact .ref _ _ (RefStep.restore (σ := P.strategy P.openRegion) st _
        (lt_of_le_of_lt hθmin hθ) hm hp)

/-- **Conditional schema: no cycling for `CommitK` (conditional on `hfin`)** (any `K` between
the rules). As `IpmV021A7.v021A_no_cycle`. One μ-phase (F9); exact reals (rule 7). -/
theorem v021K_no_cycle {θmin : ℝ} {K : FSt X → ℝ → X → Prop} (hK : KeepBetween P η D θmin K)
    (hθmin : 0 ≤ θmin) (hη : 0 < η) {r : ℝ} (hr0 : 0 < r)
    {αtop αmin : X → ℝ} (hαtop : ∀ x, 0 < αtop x) {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} {lab : ℕ → Option Exc} {seq : ℕ → FSt X}
    (hrun : LRunK P η D K θmin r αtop αmin S ExcOK lab seq) (hfin : ∃ K, ∀ k ≥ K, lab k = none)
    (hL4 : ∀ k, (curM D (seq k)).θ = 0 → ∀ α, 0 < α → D.model (seq k).x α < 0) :
    ¬ ∃ K p, 0 < p ∧ ∀ k ≥ K, (curM D (seq (k + p))).pair = (curM D (seq k)).pair := by
  obtain ⟨N, hN⟩ := hfin
  refine ptRun_no_cycle P η D hη hαtop (K := N) (fun k hk => ?_) hL4
  have h := hrun k
  rw [hN k hk] at h
  exact commitK_none_ptStep hK hθmin hr0 hαtop h

/-- **Conditional schema: no cycling for the stricter rule (conditional on `hfin`, i.e. H-TINY,
H-WD-FIN and H-SOFT-FIN).** The hypotheses of `IpmV021A7.v021A_no_cycle` (`0 ≤ θ_min`, IL4).
One μ-phase (F9); exact reals (rule 7). -/
theorem v021G_no_cycle {θmin : ℝ} (hθmin : 0 ≤ θmin) (hη : 0 < η) {r : ℝ} (hr0 : 0 < r)
    {αtop αmin : X → ℝ} (hαtop : ∀ x, 0 < αtop x) {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} {lab : ℕ → Option Exc} {seq : ℕ → FSt X}
    (hrun : LRunGated P η D θmin r αtop αmin S ExcOK lab seq)
    (hfin : ∃ K, ∀ k ≥ K, lab k = none)
    (hL4 : ∀ k, (curM D (seq k)).θ = 0 → ∀ α, 0 < α → D.model (seq k).x α < 0) :
    ¬ ∃ K p, 0 < p ∧ ∀ k ≥ K, (curM D (seq (k + p))).pair = (curM D (seq k)).pair :=
  v021K_no_cycle (keepBetween_caseI P η D θmin) hθmin hη hr0 hαtop hrun hfin hL4

/-- **Conditional schema: θ → 0 for `CommitK` (conditional on `hfin`)** (any `K` between the
rules). As `IpmV021A7.v021A_theta_tendsto`. One μ-phase (F9); exact reals (rule 7). -/
theorem v021K_theta_tendsto {θmin : ℝ} {K : FSt X → ℝ → X → Prop}
    (hK : KeepBetween P η D θmin K) (hθmin : 0 ≤ θmin) (hη : 0 < η) {M : ℝ} (hM : 0 < M)
    {s : X → ℝ} (hlin : D.Linear s) {r : ℝ} (hr0 : 0 < r) {αtop αmin : X → ℝ}
    (hαtop : ∀ x, 0 < αtop x) {S : SocRule X} {ExcOK : Exc → FSt X → FSt X → Prop}
    (hshape : ShapeOK P ExcOK) {lab : ℕ → Option Exc} {seq : ℕ → FSt X}
    (hrun : LRunK P η D K θmin r αtop αmin S ExcOK lab seq) (h0 : FilterInit P D (seq 0))
    (hfin : ∃ K, ∀ k ≥ K, lab k = none) (hbdd : ∃ L, ∀ k, L ≤ (curM D (seq k)).φ)
    (hslope : ∀ k, |s (seq k).x| ≤ M) :
    Tendsto (hSeq D seq) atTop (𝓝 0) := by
  obtain ⟨N, hN⟩ := hfin
  have hT := v021K_T1 hK hshape hrun h0
  refine ptRun_theta_tendsto P η D hη hM hlin hαtop (K := N + 1) (fun k hk => ?_)
    (hT (N + 1)).2.1 ((hT N).2.2 (hN N le_rfl)).1 hbdd hslope
  have h := hrun k
  rw [hN k (by omega)] at h
  exact commitK_none_ptStep hK hθmin hr0 hαtop h

/-- **Conditional schema: θ → 0 for the stricter rule (conditional on `hfin`).** The hypotheses
of `IpmV021A7.v021A_theta_tendsto` (`0 ≤ θ_min`, IL1, IL3). One μ-phase (F9); exact reals
(rule 7). -/
theorem v021G_theta_tendsto {θmin : ℝ} (hθmin : 0 ≤ θmin) (hη : 0 < η) {M : ℝ} (hM : 0 < M)
    {s : X → ℝ} (hlin : D.Linear s) {r : ℝ} (hr0 : 0 < r) {αtop αmin : X → ℝ}
    (hαtop : ∀ x, 0 < αtop x) {S : SocRule X} {ExcOK : Exc → FSt X → FSt X → Prop}
    (hshape : ShapeOK P ExcOK) {lab : ℕ → Option Exc} {seq : ℕ → FSt X}
    (hrun : LRunGated P η D θmin r αtop αmin S ExcOK lab seq) (h0 : FilterInit P D (seq 0))
    (hfin : ∃ K, ∀ k ≥ K, lab k = none) (hbdd : ∃ L, ∀ k, L ≤ (curM D (seq k)).φ)
    (hslope : ∀ k, |s (seq k).x| ≤ M) :
    Tendsto (hSeq D seq) atTop (𝓝 0) :=
  v021K_theta_tendsto (keepBetween_caseI P η D θmin) hθmin hη hM hlin hr0 hαtop hshape hrun h0
    hfin hbdd hslope

/-! ## WB05 Theorem 2 -/

/-- An all-`none` `CommitK` run does not read its exception relation. -/
theorem lrunK_none_excOK {θmin r : ℝ} {K : FSt X → ℝ → X → Prop} {αtop αmin : X → ℝ}
    {S : SocRule X} {ExcOK : Exc → FSt X → FSt X → Prop} {seq : ℕ → FSt X}
    (h : LRunK P η D K θmin r αtop αmin S ExcOK (fun _ => none) seq)
    (ExcOK' : Exc → FSt X → FSt X → Prop) :
    LRunK P η D K θmin r αtop αmin S ExcOK' (fun _ => none) seq := by
  intro k
  have hk : CommitK P η D K θmin r αtop αmin S ExcOK none (seq k) (seq (k + 1)) := h k
  show CommitK P η D K θmin r αtop αmin S ExcOK' none (seq k) (seq (k + 1))
  generalize seq k = st at hk ⊢
  generalize seq (k + 1) = st' at hk ⊢
  cases hk with
  | ladderKeep _ j hmin hfirst hacc hk => exact .ladderKeep _ j hmin hfirst hacc hk
  | ladderAug _ j hmin hfirst hacc hk => exact .ladderAug _ j hmin hfirst hacc hk
  | restore _ y hθ hrej hm hp => exact .restore _ y hθ hrej hm hp
  | socKeep _ p hrej0 hreach hev hacc hk => exact .socKeep _ p hrej0 hreach hev hacc hk
  | socAug _ p hrej0 hreach hev hacc hk => exact .socAug _ p hrej0 hreach hev hacc hk

/-- **The θ-margin along an all-`none` `CommitK` run** (any `K` between the rules; W&B05
Lemma 4 (29)). As `IpmV021A7.v021A_margin`. -/
theorem v021K_margin {θmin r : ℝ} {K : FSt X → ℝ → X → Prop} (hK : KeepBetween P η D θmin K)
    (hθmin : 0 ≤ θmin) (hr0 : 0 < r) (hr1 : r ≤ 1)
    {αtop αmin : X → ℝ} (hαtop0 : ∀ x, 0 < αtop x) (hαtop1 : ∀ x, αtop x ≤ 1) {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} {seq : ℕ → FSt X}
    (hrun : LRunK P η D K θmin r αtop αmin S ExcOK (fun _ => none) seq)
    (h0 : FilterInit P D (seq 0))
    (hL4 : ∀ k, (curM D (seq k)).θ = 0 → ∀ α, 0 < α → α ≤ 1 → D.model (seq k).x α < 0) :
    ∀ k, ∃ τ, 0 < τ ∧ ∀ m : Meas, m.θ < τ → m.pair ∉ (seq k).s := by
  intro k
  induction k with
  | zero =>
    refine ⟨P.θmax, ?_, ?_⟩
    · have := (curM D (seq 0)).θ_nonneg
      linarith [h0.2]
    · intro m hm
      rw [h0.1]
      exact fun h => absurd h (not_le.mpr hm)
  | succ n ih =>
    obtain ⟨τ, hτ, hmargin⟩ := ih
    have haug : ∀ (hθpos : 0 < (curM D (seq n)).θ),
        ∃ τ', 0 < τ' ∧ ∀ m : Meas, m.θ < τ' →
          m.pair ∉ (seq n).s ∪ P.openRegion (curM D (seq n)) := by
      intro hθpos
      refine ⟨min τ ((1 - P.γθ) * (curM D (seq n)).θ),
        lt_min hτ (mul_pos (by linarith [P.hγθ1]) hθpos), ?_⟩
      intro m hm
      rintro (h | h)
      · exact hmargin m (lt_of_lt_of_le hm (min_le_left _ _)) h
      · exact absurd h.1 (not_lt.mpr (le_of_lt (lt_of_lt_of_le hm (min_le_right _ _))))
    have hpos : ∀ α, 0 < α → α ≤ 1 →
        ¬ P.switching (curM D (seq n)) (D.model (seq n).x α) α → 0 < (curM D (seq n)).θ := by
      intro α hα0 hα1 hns
      rcases (curM D (seq n)).θ_nonneg.lt_or_eq with h | h
      · exact h
      · exact absurd (switching_at_feasible P h.symm (hL4 n h.symm α hα0 hα1) hα0) hns
    have hstep : CommitK P η D K θmin r αtop αmin S ExcOK none (seq n) (seq (n + 1)) := hrun n
    generalize hst : seq n = st at hstep haug hpos
    generalize seq (n + 1) = st' at hstep ⊢
    cases hstep with
    | ladderKeep => exact ⟨τ, hτ, by rw [← hst]; exact hmargin⟩
    | socKeep => exact ⟨τ, hτ, by rw [← hst]; exact hmargin⟩
    | ladderAug _ j _ _ hacc hk =>
      obtain ⟨-, -, hns | hθ⟩ := accPtG_augK hK (accG_accPtG hacc) hk
      · exact haug (hpos _ (mul_pos (hαtop0 _) (pow_pos hr0 j))
          ((mul_le_of_le_one_right (hαtop0 _).le (pow_le_one₀ hr0.le hr1)).trans (hαtop1 _))
          hns)
      · exact haug (lt_of_le_of_lt hθmin hθ)
    | restore _ y hθ => exact haug hθ
    | socAug _ p _ _ _ hacc hk =>
      obtain ⟨-, -, hns | hθ⟩ := accPtG_augK hK hacc hk
      · exact haug (hpos _ (hαtop0 _) (hαtop1 _) hns)
      · exact haug (lt_of_le_of_lt hθmin hθ)

/-- **WB05 Theorem 2 for `CommitK`, end to end** (any `K` between the rules): along an all-`none`
run at `αtop ≡ 1` from `F_0`, `θ → 0` and `liminf χ = 0`. **A conditional schema**, with exactly
the hypotheses of `IpmV021A7.v021A_theorem2` (`0 < θ_min`, `hcoh`, IL1–IL4, IL7θ, IL7φ, on the
ORIGINAL data). Proof: `θ → 0` from the point-step run (`v021K_theta_tendsto`); from some `K` on
the gate is open, where a `CommitK` commit is a `CommitA7` commit (`commitK_open_commitA7`) and
hence a reviewed SOC-enabled commit (`IpmV021A7.commitA7_open_commitS`, which needs `hcoh`); the
tail starts admissible with up-closed filters containing `F_0` (`v021K_T1`) and a positive
θ-margin (`v021K_margin`), so `SocCommit.v021S_liminf_of` applies. Stated at `αtop ≡ 1`
(`α/α_max` units). One μ-phase (F9); IL7θ vs `δ_c > 0` disclosed as in `wb_theorem2`; exact
reals (rule 7). -/
theorem v021K_theorem2 (Dc : CritData X) (hη0 : 0 < η) (hη1 : η < 1) {θmin : ℝ}
    (hθmin : 0 < θmin) {K : FSt X → ℝ → X → Prop} (hK : KeepBetween P η Dc.toLS θmin K)
    {r : ℝ} (hr0 : 0 < r) (hr1 : r < 1) {αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} {seq : ℕ → FSt X}
    (hrun : LRunK P η Dc.toLS K θmin r (fun _ => 1) αmin S ExcOK (fun _ => none) seq)
    (h0 : FilterInit P Dc.toLS (seq 0))
    {L : ℝ} (hL1 : ∀ k, L ≤ (curM Dc.toLS (seq k)).φ)
    {M : ℝ} (hM : 0 < M) {s : X → ℝ} (hlin : Dc.toLS.Linear s)
    (hslope : ∀ k, |s (seq k).x| ≤ M)
    (hL4 : ∀ k, (curM Dc.toLS (seq k)).θ = 0 →
      ∀ α, 0 < α → α ≤ 1 → Dc.toLS.model (seq k).x α < 0)
    (hcoh : ∀ k α, (curM Dc.toLS (seq k)).θ ≤ θmin → 0 < α → α ≤ 1 →
      Acceptable (P.strategy P.openRegion) η Dc.toLS (seq k) α →
        S.ev (Dc.toLS.trial (seq k).x α))
    (hIL2 : ∀ ε, 0 < ε → ∃ ε₁ ε₂, 0 < ε₁ ∧ 0 < ε₂ ∧
      (∀ k α, ε ≤ Dc.crit (seq k).x → (curM Dc.toLS (seq k)).θ ≤ ε₁ →
        0 < α → α ≤ 1 → ε₂ * α ≤ Dc.pred (seq k).x α) ∧
      (∀ k, ε ≤ Dc.crit (seq k).x → (curM Dc.toLS (seq k)).θ ≤ ε₁ →
        αmin (seq k).x ≤ P.δ * (curM Dc.toLS (seq k)).θ ^ P.sθ / ε₂ ^ P.sφ))
    {Cθ Cφ : ℝ} (hCθ : 0 < Cθ) (hCφ : 0 < Cφ)
    (hIL7θ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM Dc.toLS (seq k) α).θ ≤ (1 - α) * (curM Dc.toLS (seq k)).θ + Cθ * α ^ 2)
    (hIL7φ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM Dc.toLS (seq k) α).φ ≤
        (curM Dc.toLS (seq k)).φ - Dc.pred (seq k).x α + Cφ * α ^ 2) :
    Tendsto (hSeq Dc.toLS seq) atTop (𝓝 0) ∧
      Filter.liminf (fun k => Dc.crit (seq k).x) atTop = 0 := by
  have hrun' := lrunK_none_excOK hrun (fun _ _ _ => False)
  have hT := v021K_T1 hK (fun _ _ _ h => h.elim) hrun' h0
  have hθ : Tendsto (hSeq Dc.toLS seq) atTop (𝓝 0) :=
    v021K_theta_tendsto hK hθmin.le hη0 hM hlin hr0 (fun _ => one_pos) (fun _ _ _ h => h.elim)
      hrun' h0 ⟨0, fun _ _ => rfl⟩ ⟨L, hL1⟩ hslope
  refine ⟨hθ, ?_⟩
  obtain ⟨N, hN⟩ := Filter.eventually_atTop.mp (hθ.eventually (gt_mem_nhds hθmin))
  have hopen : ∀ k ≥ N, (curM Dc.toLS (seq k)).θ ≤ θmin := fun k hk => (hN k hk).le
  have hadm : ∀ k, (curM Dc.toLS (seq k)).pair ∉ (seq k).s := by
    intro k
    cases k with
    | zero =>
      rw [h0.1]
      exact fun h => absurd h0.2 (not_lt.mpr h)
    | succ n => exact ((hT n).2.2 rfl).1
  have hmargin := v021K_margin hK hθmin.le hr0 hr1.le (fun _ => one_pos) (fun _ => le_rfl)
    hrun' h0 hL4
  have hrunS : LRunS P η Dc.toLS r (fun _ => 1) αmin S (fun _ _ _ => False) (fun _ => none)
      (fun n => seq (n + N)) := by
    intro n
    have e : n + 1 + N = n + N + 1 := by omega
    show CommitS P η Dc.toLS r (fun _ => 1) αmin S (fun _ _ _ => False) none (seq (n + N))
      (seq (n + 1 + N))
    rw [e]
    exact commitA7_open_commitS hr0 hr1.le one_pos le_rfl (hopen _ (by omega))
      (fun α hα0 hα1 ha => hcoh (n + N) α (hopen _ (by omega)) hα0 hα1 ha)
      (commitK_open_commitA7 hK (hopen _ (by omega)) (hrun' (n + N)))
  have hθN : Tendsto (hSeq Dc.toLS (fun n => seq (n + N))) atTop (𝓝 0) :=
    (tendsto_add_atTop_iff_nat N).mpr hθ
  have hres := v021S_liminf_of P η Dc hη0 hη1 hr0 hr1 hrunS hθN
    (fun k => hadm (k + N)) (fun k => (hT (k + N)).1) (fun k => (hT (k + N)).2.1)
    (fun k => hmargin (k + N)) (fun k => hL1 (k + N)) hM hlin (fun k => hslope (k + N))
    (fun k => hL4 (k + N))
    (fun ε hε => by
      obtain ⟨ε₁, ε₂, h1, h2, hc, hb⟩ := hIL2 ε hε
      exact ⟨ε₁, ε₂, h1, h2, fun k => hc (k + N), fun k => hb (k + N)⟩)
    hCθ hCφ (fun k => hIL7θ (k + N)) (fun k => hIL7φ (k + N))
  rw [← Filter.liminf_nat_add (fun k => Dc.crit (seq k).x) N]
  exact hres

/-- **WB05 Theorem 2 for the stricter rule, end to end**: along an all-`none` `CommitGated` run at
`αtop ≡ 1` from `F_0`, `θ → 0` and `liminf χ = 0`. **A conditional schema**, with exactly the
hypotheses of `IpmV021A7.v021A_theorem2`: `0 < θ_min` (the gate opens from some index on, as the
code's `θ_min = 10⁻⁴·max(1, θ₀) > 0`), `hcoh` (at an open gate, every ungated-acceptable trial in
`(0, 1]` is evaluable; the reason is the one at `v021A_theorem2`), IL1–IL4, IL7θ, IL7φ on the
ORIGINAL data. One μ-phase (F9); IL7θ vs `δ_c > 0` disclosed as in `wb_theorem2`; exact reals
(rule 7). -/
theorem v021G_theorem2 (Dc : CritData X) (hη0 : 0 < η) (hη1 : η < 1) {θmin : ℝ}
    (hθmin : 0 < θmin) {r : ℝ} (hr0 : 0 < r) (hr1 : r < 1) {αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} {seq : ℕ → FSt X}
    (hrun : LRunGated P η Dc.toLS θmin r (fun _ => 1) αmin S ExcOK (fun _ => none) seq)
    (h0 : FilterInit P Dc.toLS (seq 0))
    {L : ℝ} (hL1 : ∀ k, L ≤ (curM Dc.toLS (seq k)).φ)
    {M : ℝ} (hM : 0 < M) {s : X → ℝ} (hlin : Dc.toLS.Linear s)
    (hslope : ∀ k, |s (seq k).x| ≤ M)
    (hL4 : ∀ k, (curM Dc.toLS (seq k)).θ = 0 →
      ∀ α, 0 < α → α ≤ 1 → Dc.toLS.model (seq k).x α < 0)
    (hcoh : ∀ k α, (curM Dc.toLS (seq k)).θ ≤ θmin → 0 < α → α ≤ 1 →
      Acceptable (P.strategy P.openRegion) η Dc.toLS (seq k) α →
        S.ev (Dc.toLS.trial (seq k).x α))
    (hIL2 : ∀ ε, 0 < ε → ∃ ε₁ ε₂, 0 < ε₁ ∧ 0 < ε₂ ∧
      (∀ k α, ε ≤ Dc.crit (seq k).x → (curM Dc.toLS (seq k)).θ ≤ ε₁ →
        0 < α → α ≤ 1 → ε₂ * α ≤ Dc.pred (seq k).x α) ∧
      (∀ k, ε ≤ Dc.crit (seq k).x → (curM Dc.toLS (seq k)).θ ≤ ε₁ →
        αmin (seq k).x ≤ P.δ * (curM Dc.toLS (seq k)).θ ^ P.sθ / ε₂ ^ P.sφ))
    {Cθ Cφ : ℝ} (hCθ : 0 < Cθ) (hCφ : 0 < Cφ)
    (hIL7θ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM Dc.toLS (seq k) α).θ ≤ (1 - α) * (curM Dc.toLS (seq k)).θ + Cθ * α ^ 2)
    (hIL7φ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM Dc.toLS (seq k) α).φ ≤
        (curM Dc.toLS (seq k)).φ - Dc.pred (seq k).x α + Cφ * α ^ 2) :
    Tendsto (hSeq Dc.toLS seq) atTop (𝓝 0) ∧
      Filter.liminf (fun k => Dc.crit (seq k).x) atTop = 0 :=
  v021K_theorem2 Dc hη0 hη1 hθmin (keepBetween_caseI P η Dc.toLS θmin) hr0 hr1 hrun h0 hL1
    hM hlin hslope hL4 hcoh hIL2 hCθ hCφ hIL7θ hIL7φ

/-! ## The published rule's theorems as instances of the generic ones

The statements below are those of `IpmV021A7.v021A_T1`, `v021A_no_cycle`, `v021A_theta_tendsto`
and `v021A_theorem2`, restated for `CommitA7` and obtained from the generic `v021K_*` at
`A7Keep` through `commitA7_iff_commitK`: a cross-check of the generic proofs against the
reviewed theorems (instance, added after the review of the reviewed statements). -/

/-- A run of `CommitA7` is a run of `CommitK` at `A7Keep`. -/
theorem lrunA7_lrunK {θmin r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} {lab : ℕ → Option Exc} {seq : ℕ → FSt X}
    (hrun : LRunA7 P η D θmin r αtop αmin S ExcOK lab seq) :
    LRunK P η D (A7Keep P η D) θmin r αtop αmin S ExcOK lab seq :=
  fun k => commitA7_iff_commitK.mp (hrun k)

/-- **`v021K_T1_A7`**: the statement of `IpmV021A7.v021A_T1`, from `v021K_T1` at `A7Keep` (instance, added after
the review of the reviewed statement). -/
theorem v021K_T1_A7 {θmin r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} (hshape : ShapeOK P ExcOK) {lab : ℕ → Option Exc}
    {seq : ℕ → FSt X} (hrun : LRunA7 P η D θmin r αtop αmin S ExcOK lab seq)
    (h0 : FilterInit P D (seq 0)) (k : ℕ) :
    FilterParams.UpClosed (seq k).s ∧ P.F0 ⊆ (seq k).s ∧
      (lab k = none → (curM D (seq (k + 1))).pair ∉ (seq (k + 1)).s ∧
        (curM D (seq (k + 1))).θ < P.θmax) :=
  v021K_T1 (keepBetween_A7 P η D θmin) hshape (lrunA7_lrunK hrun) h0 k

/-- **`v021K_no_cycle_A7`**: the statement of `IpmV021A7.v021A_no_cycle`, from `v021K_no_cycle` at `A7Keep` (instance, added after
the review of the reviewed statement). -/
theorem v021K_no_cycle_A7 {θmin : ℝ} (hθmin : 0 ≤ θmin) (hη : 0 < η) {r : ℝ} (hr0 : 0 < r)
    {αtop αmin : X → ℝ} (hαtop : ∀ x, 0 < αtop x) {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} {lab : ℕ → Option Exc} {seq : ℕ → FSt X}
    (hrun : LRunA7 P η D θmin r αtop αmin S ExcOK lab seq) (hfin : ∃ K, ∀ k ≥ K, lab k = none)
    (hL4 : ∀ k, (curM D (seq k)).θ = 0 → ∀ α, 0 < α → D.model (seq k).x α < 0) :
    ¬ ∃ K p, 0 < p ∧ ∀ k ≥ K, (curM D (seq (k + p))).pair = (curM D (seq k)).pair :=
  v021K_no_cycle (keepBetween_A7 P η D θmin) hθmin hη hr0 hαtop (lrunA7_lrunK hrun) hfin hL4

/-- **`v021K_theta_tendsto_A7`**: the statement of `IpmV021A7.v021A_theta_tendsto`, from `v021K_theta_tendsto` at `A7Keep` (instance, added after
the review of the reviewed statement). -/
theorem v021K_theta_tendsto_A7 {θmin : ℝ} (hθmin : 0 ≤ θmin) (hη : 0 < η) {M : ℝ} (hM : 0 < M)
    {s : X → ℝ} (hlin : D.Linear s) {r : ℝ} (hr0 : 0 < r) {αtop αmin : X → ℝ}
    (hαtop : ∀ x, 0 < αtop x) {S : SocRule X} {ExcOK : Exc → FSt X → FSt X → Prop}
    (hshape : ShapeOK P ExcOK) {lab : ℕ → Option Exc} {seq : ℕ → FSt X}
    (hrun : LRunA7 P η D θmin r αtop αmin S ExcOK lab seq) (h0 : FilterInit P D (seq 0))
    (hfin : ∃ K, ∀ k ≥ K, lab k = none) (hbdd : ∃ L, ∀ k, L ≤ (curM D (seq k)).φ)
    (hslope : ∀ k, |s (seq k).x| ≤ M) :
    Tendsto (hSeq D seq) atTop (𝓝 0) :=
  v021K_theta_tendsto (keepBetween_A7 P η D θmin) hθmin hη hM hlin hr0 hαtop hshape
    (lrunA7_lrunK hrun) h0 hfin hbdd hslope

/-- **`v021K_theorem2_A7`**: the statement of `IpmV021A7.v021A_theorem2`, from `v021K_theorem2` at `A7Keep` (instance, added after
the review of the reviewed statement). -/
theorem v021K_theorem2_A7 (Dc : CritData X) (hη0 : 0 < η) (hη1 : η < 1) {θmin : ℝ}
    (hθmin : 0 < θmin) {r : ℝ} (hr0 : 0 < r) (hr1 : r < 1) {αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} {seq : ℕ → FSt X}
    (hrun : LRunA7 P η Dc.toLS θmin r (fun _ => 1) αmin S ExcOK (fun _ => none) seq)
    (h0 : FilterInit P Dc.toLS (seq 0))
    {L : ℝ} (hL1 : ∀ k, L ≤ (curM Dc.toLS (seq k)).φ)
    {M : ℝ} (hM : 0 < M) {s : X → ℝ} (hlin : Dc.toLS.Linear s)
    (hslope : ∀ k, |s (seq k).x| ≤ M)
    (hL4 : ∀ k, (curM Dc.toLS (seq k)).θ = 0 →
      ∀ α, 0 < α → α ≤ 1 → Dc.toLS.model (seq k).x α < 0)
    (hcoh : ∀ k α, (curM Dc.toLS (seq k)).θ ≤ θmin → 0 < α → α ≤ 1 →
      Acceptable (P.strategy P.openRegion) η Dc.toLS (seq k) α →
        S.ev (Dc.toLS.trial (seq k).x α))
    (hIL2 : ∀ ε, 0 < ε → ∃ ε₁ ε₂, 0 < ε₁ ∧ 0 < ε₂ ∧
      (∀ k α, ε ≤ Dc.crit (seq k).x → (curM Dc.toLS (seq k)).θ ≤ ε₁ →
        0 < α → α ≤ 1 → ε₂ * α ≤ Dc.pred (seq k).x α) ∧
      (∀ k, ε ≤ Dc.crit (seq k).x → (curM Dc.toLS (seq k)).θ ≤ ε₁ →
        αmin (seq k).x ≤ P.δ * (curM Dc.toLS (seq k)).θ ^ P.sθ / ε₂ ^ P.sφ))
    {Cθ Cφ : ℝ} (hCθ : 0 < Cθ) (hCφ : 0 < Cφ)
    (hIL7θ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM Dc.toLS (seq k) α).θ ≤ (1 - α) * (curM Dc.toLS (seq k)).θ + Cθ * α ^ 2)
    (hIL7φ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM Dc.toLS (seq k) α).φ ≤
        (curM Dc.toLS (seq k)).φ - Dc.pred (seq k).x α + Cφ * α ^ 2) :
    Tendsto (hSeq Dc.toLS seq) atTop (𝓝 0) ∧
      Filter.liminf (fun k => Dc.crit (seq k).x) atTop = 0 :=
  v021K_theorem2 Dc hη0 hη1 hθmin (keepBetween_A7 P η Dc.toLS θmin) hr0 hr1
    (lrunA7_lrunK hrun) h0 hL1 hM hlin hslope hL4 hcoh hIL2 hCθ hCφ hIL7θ hIL7φ

end Gated

end IpmV021

end GlobalizationProofs
