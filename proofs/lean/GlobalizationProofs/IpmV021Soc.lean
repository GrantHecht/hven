import GlobalizationProofs.IpmLineSearchTermination
import GlobalizationProofs.IpmV021Consistency

/-!
# Second-order-correction accepts in the v0.2.1 commit rule

**Status: PROVED; UNREVIEWED (PROCESS rule 2).** Statements approved by the lead (R1–R8, with
changes and conditions; `notes/ipm-v021-soc-statements.md`). Kind (B): theorems about an
ABSTRACT commit rule. **No hven code is cited or claimed**: no file or line is anchored here, and
the rule is the one the statements note fixes, not a transcription of any code.

**The rule.** `CommitS` is the reviewed `Commit` of `IpmV021Commit` (its four constructors
copied verbatim, so `Commit ⊆ CommitS`, `commit_toS`; `Commit` itself is not changed) plus two
`none`-labelled SOC accepts at the first trial (WB06 A-5.5–A-5.8): `socF` (f-type: (19) and (20)
read at `α_{k,0} = αtop x` on the ORIGINAL model, the filter test on the corrected point, the
filter unchanged) and `socH` (h-type: ¬(19) at `αtop x`, (18) on the corrected point, the filter
test on it, the filter augmented by the open (22)/(13) region of the current point). Their gate
is `LSTerm.SocReached`, the MAIN SOC rule of `IpmLineSearchTermination` (no A-5.7 filter clause;
the shared vocabulary lives there and is imported, not copied). With `pmax = 0` the two
relations coincide (`commitS_pmax_zero`). An SOC accept is a TESTED commit, labelled `none`: it
does not count against `hfin`.

**A-7 is read at `α_{k,0}`.** The lead reports that this is what hven does: an SOC accept is
classified once, with the original first step and the original slope, and the filter is augmented
exactly when that test took the h-type branch. The literal reading of A-7 after A-6
(`α_k := α_k^soc`) would break T1 (i) (`a7_literal_breaks_T1`, RULE-LEVEL).

**The corrected-point oracle.** `SocRule.pt` reads the point (and `p`) only. The real corrected
point also depends on the multipliers and on μ, so, as for `D.trial`, `X` is read as the FULL
iterate (primal, multipliers) within one μ-phase.

**What survives.** T1 (`v021S_T1`, `v021S_T1_mono`) and the two feasibility schemas
(`v021S_no_cycle`, `v021S_theta_tendsto`), with the reviewed statements over `LRunS`.
`commit_none_ref` FAILS for `CommitS` (`commit_none_ref_fails_soc`): an f-type SOC accept is not
a `RefStep` of the original data. It is replaced by `commitS_none_ref_or_socF` and by the tag
device `commitS_none_tag`.

**The tag device (proof-internal).** `tagD` re-indexes the data by time so that the trial at the
top rung of commit `k` IS the committed point; every unlabelled `CommitS` commit is then a
reference step of the tagged data (`commitS_none_tag`), and the reference-run theorems apply to
the tagged run. `commitS_none_tag` is the ONLY public theorem that mentions tagged data (lead's
tagD condition 1). Every other lemma about tagged data is `private` to this file: Lean then
enforces that no public statement exposes it, which a naming convention alone would not. Every
hypothesis re-established on tagged data is its own named (private) lemma (`tag_*`).

**Tolerance gaps (rule 7).** Exact reals throughout. The A-5.5 gate, the `κ_soc` test, the filter
test on the corrected point and (19)/(20) at `α_{k,0}` are exact here and toleranced in the code.
One μ-phase (F9).
-/

namespace GlobalizationProofs

namespace IpmV021

namespace SocCommit

open Filter Topology SqpCriticality LSTerm

variable {X : Type} (P : FilterParams) (η : ℝ) (D : LSData X)

/-- **The v0.2.1 commit relation WITH second-order-correction accepts.** `Commit`'s four
constructors verbatim (`ladderF`, `ladderH`, `restore`, `exc`; see `Commit`), plus:
* `socF`: the first trial `αtop x` is rejected (`hrej0`), SOC trial `p` is performed
  (`hreach`, the MAIN rule `SocReached`), and the corrected point `S.pt x p` passes the filter
  test (`hm`), with the switching condition (19) (`hsw`) and the Armijo condition (20) (`harm`)
  read on the ORIGINAL model at `α_{k,0} = αtop x`; the filter is unchanged.
* `socH`: as above, with ¬(19) at `αtop x` (`hns`) and (18) on the corrected point (`hp`); the
  filter is augmented by the open region of the current point.
There is no `hmin`: SOC runs only at the first trial, which is never compared with `α_min`. A-7
is read at `α_{k,0}` (the lead's report of hven's behaviour; module header). The A-5.5 gate, the
`κ_soc` test, the filter test on the corrected point and (19)/(20) at `α_{k,0}` are exact here and
toleranced in the code (rule 7). -/
inductive CommitS (r : ℝ) (αtop αmin : X → ℝ) (S : SocRule X)
    (ExcOK : Exc → FSt X → FSt X → Prop) : Option Exc → FSt X → FSt X → Prop
  | ladderF (st : FSt X) (j : ℕ) (hmin : j = 0 ∨ αmin st.x ≤ αtop st.x * r ^ j)
      (hfirst : ∀ i < j, ¬ Acceptable (P.strategy P.openRegion) η D st (αtop st.x * r ^ i))
      (h : FStep (P.strategy P.openRegion) η D st (αtop st.x * r ^ j)) :
      CommitS r αtop αmin S ExcOK none st ⟨D.trial st.x (αtop st.x * r ^ j), st.s⟩
  | ladderH (st : FSt X) (j : ℕ) (hmin : j = 0 ∨ αmin st.x ≤ αtop st.x * r ^ j)
      (hfirst : ∀ i < j, ¬ Acceptable (P.strategy P.openRegion) η D st (αtop st.x * r ^ i))
      (h : HStep (P.strategy P.openRegion) D st (αtop st.x * r ^ j)) :
      CommitS r αtop αmin S ExcOK none st
        ⟨D.trial st.x (αtop st.x * r ^ j), st.s ∪ P.openRegion (curM D st)⟩
  | restore (st : FSt X) (y : X) (hθ : 0 < (curM D st).θ)
      (hrej : ∀ j : ℕ, (j = 0 ∨ αmin st.x ≤ αtop st.x * r ^ j) →
        ¬ Acceptable (P.strategy P.openRegion) η D st (αtop st.x * r ^ j))
      (hm : (D.meas y).pair ∉ st.s) (hp : P.suffRed (curM D st) (D.meas y)) :
      CommitS r αtop αmin S ExcOK none st ⟨y, st.s ∪ P.openRegion (curM D st)⟩
  | exc (e : Exc) (st st' : FSt X) (h : ExcOK e st st') :
      CommitS r αtop αmin S ExcOK (some e) st st'
  | socF (st : FSt X) (p : ℕ)
      (hrej0 : ¬ Acceptable (P.strategy P.openRegion) η D st (αtop st.x))
      (hreach : SocReached P η D αtop S st p)
      (hm : (D.meas (S.pt st.x p)).pair ∉ st.s)
      (hsw : P.switching (curM D st) (D.model st.x (αtop st.x)) (αtop st.x))
      (harm : armijo η (curM D st) (D.meas (S.pt st.x p)) (D.model st.x (αtop st.x))) :
      CommitS r αtop αmin S ExcOK none st ⟨S.pt st.x p, st.s⟩
  | socH (st : FSt X) (p : ℕ)
      (hrej0 : ¬ Acceptable (P.strategy P.openRegion) η D st (αtop st.x))
      (hreach : SocReached P η D αtop S st p)
      (hm : (D.meas (S.pt st.x p)).pair ∉ st.s)
      (hns : ¬ P.switching (curM D st) (D.model st.x (αtop st.x)) (αtop st.x))
      (hp : P.suffRed (curM D st) (D.meas (S.pt st.x p))) :
      CommitS r αtop αmin S ExcOK none st ⟨S.pt st.x p, st.s ∪ P.openRegion (curM D st)⟩

/-- A labelled run of the SOC-enabled commit relation: commit `k` carries label `lab k`. -/
def LRunS (r : ℝ) (αtop αmin : X → ℝ) (S : SocRule X) (ExcOK : Exc → FSt X → FSt X → Prop)
    (lab : ℕ → Option Exc) (seq : ℕ → FSt X) : Prop :=
  ∀ k, CommitS P η D r αtop αmin S ExcOK (lab k) (seq k) (seq (k + 1))

/-! ## The relation -/

/-- `Commit ⊆ CommitS`: every reviewed commit is an SOC-enabled commit (for every `S`). -/
theorem commit_toS {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} {l : Option Exc} {st st' : FSt X}
    (h : Commit P η D r αtop αmin ExcOK l st st') :
    CommitS P η D r αtop αmin S ExcOK l st st' := by
  cases h with
  | ladderF _ j hmin hfirst hf => exact .ladderF _ j hmin hfirst hf
  | ladderH _ j hmin hfirst hh => exact .ladderH _ j hmin hfirst hh
  | restore _ y hθ hrej hm hp => exact .restore _ y hθ hrej hm hp
  | exc e _ _ hx => exact .exc e _ _ hx

/-- Every reviewed run is an SOC-enabled run. -/
theorem lrun_toS {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} {lab : ℕ → Option Exc} {seq : ℕ → FSt X}
    (h : LRun P η D r αtop αmin ExcOK lab seq) : LRunS P η D r αtop αmin S ExcOK lab seq :=
  fun k => commit_toS P η D (h k)

/-- **SOC off.** With `pmax = 0` (no correction is ever performed, `SocReached` needs
`1 ≤ p ≤ pmax`) the SOC-enabled relation IS the reviewed one. -/
theorem commitS_pmax_zero {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} (hS : S.pmax = 0) {l : Option Exc} {st st' : FSt X} :
    CommitS P η D r αtop αmin S ExcOK l st st' ↔ Commit P η D r αtop αmin ExcOK l st st' := by
  refine ⟨fun h => ?_, commit_toS P η D⟩
  cases h with
  | ladderF _ j hmin hfirst hf => exact .ladderF _ j hmin hfirst hf
  | ladderH _ j hmin hfirst hh => exact .ladderH _ j hmin hfirst hh
  | restore _ y hθ hrej hm hp => exact .restore _ y hθ hrej hm hp
  | exc e _ _ hx => exact .exc e _ _ hx
  | socF _ p _ hreach => exact absurd (hreach.1.trans (hS ▸ hreach.2.1)) (by omega)
  | socH _ p _ hreach => exact absurd (hreach.1.trans (hS ▸ hreach.2.1)) (by omega)

/-- The unlabelled SOC-enabled commits, by shape: a reviewed `Commit`, an f-type SOC accept, or
an h-type SOC accept. -/
theorem commitS_none_cases {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} {st st' : FSt X}
    (h : CommitS P η D r αtop αmin S ExcOK none st st') :
    Commit P η D r αtop αmin ExcOK none st st' ∨
    (∃ p, ¬ Acceptable (P.strategy P.openRegion) η D st (αtop st.x) ∧
        SocReached P η D αtop S st p ∧ (D.meas (S.pt st.x p)).pair ∉ st.s ∧
        P.switching (curM D st) (D.model st.x (αtop st.x)) (αtop st.x) ∧
        armijo η (curM D st) (D.meas (S.pt st.x p)) (D.model st.x (αtop st.x)) ∧
        st' = ⟨S.pt st.x p, st.s⟩) ∨
    (∃ p, ¬ Acceptable (P.strategy P.openRegion) η D st (αtop st.x) ∧
        SocReached P η D αtop S st p ∧ (D.meas (S.pt st.x p)).pair ∉ st.s ∧
        ¬ P.switching (curM D st) (D.model st.x (αtop st.x)) (αtop st.x) ∧
        P.suffRed (curM D st) (D.meas (S.pt st.x p)) ∧
        st' = ⟨S.pt st.x p, st.s ∪ P.openRegion (curM D st)⟩) := by
  cases h with
  | ladderF _ j hmin hfirst hf => exact Or.inl (.ladderF _ j hmin hfirst hf)
  | ladderH _ j hmin hfirst hh => exact Or.inl (.ladderH _ j hmin hfirst hh)
  | restore _ y hθ hrej hm hp => exact Or.inl (.restore _ y hθ hrej hm hp)
  | socF _ p hrej0 hreach hm hsw harm =>
    exact Or.inr (Or.inl ⟨p, hrej0, hreach, hm, hsw, harm, rfl⟩)
  | socH _ p hrej0 hreach hm hns hp =>
    exact Or.inr (Or.inr ⟨p, hrej0, hreach, hm, hns, hp, rfl⟩)

/-- **Replacement for `commit_none_ref`.** Under IL4 at the source (W&B05 Lemma 4 (28), read
only at `α = αtop x`), every unlabelled SOC-enabled commit is a reference filter step, OR has the
f-type SOC shape (a corrected point that passes the filter test, (19) and (20) at `αtop x`, the
filter unchanged). An h-type SOC accept IS `RefStep.restore`: its `θ > 0` follows from ¬(19) at
`αtop x` and IL4 (at `θ = 0`, IL4 makes (19) true). It is NOT `Commit.restore`: rungs `j ≥ 1` are
never tried, so `hrej` fails. Exact reals (rule 7). -/
theorem commitS_none_ref_or_socF {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} (hr0 : 0 < r) (hαtop : ∀ x, 0 < αtop x)
    {st st' : FSt X} (hL4 : (curM D st).θ = 0 → ∀ α, 0 < α → D.model st.x α < 0)
    (h : CommitS P η D r αtop αmin S ExcOK none st st') :
    FilterRef P η D st st' ∨
      ∃ y, st' = ⟨y, st.s⟩ ∧ (D.meas y).pair ∉ st.s ∧
        P.switching (curM D st) (D.model st.x (αtop st.x)) (αtop st.x) ∧
        armijo η (curM D st) (D.meas y) (D.model st.x (αtop st.x)) := by
  cases h with
  | ladderF _ j hmin hfirst hf =>
    exact Or.inl (commit_none_ref P η D hr0 hαtop (.ladderF (ExcOK := ExcOK) _ j hmin hfirst hf))
  | ladderH _ j hmin hfirst hh =>
    exact Or.inl (commit_none_ref P η D hr0 hαtop (.ladderH (ExcOK := ExcOK) _ j hmin hfirst hh))
  | restore _ y hθ hrej hm hp =>
    exact Or.inl (commit_none_ref P η D hr0 hαtop (.restore (ExcOK := ExcOK) _ y hθ hrej hm hp))
  | socF _ p _ _ hm hsw harm => exact Or.inr ⟨_, rfl, hm, hsw, harm⟩
  | socH _ p _ _ hm hns hp =>
    have hθ : 0 < (curM D st).θ := by
      rcases (curM D st).θ_nonneg.lt_or_eq with hpos | h0
      · exact hpos
      · exact absurd (switching_at_feasible P h0.symm (hL4 h0.symm _ (hαtop _)) (hαtop _)) hns
    exact Or.inl (RefStep.restore _ _ hθ hm hp)

/-- Data for `commit_none_ref_fails_soc`: points `0` (`θ = 0`, `φ = 0`) and `n ≥ 1` (`θ = 0`,
`φ = −1`); the trial is stationary; model slope `−1`. -/
noncomputable def frD : LSData ℕ :=
  LSData.ofSlope (fun n => if n = 0 then ⟨0, 0, le_rfl⟩ else ⟨0, -1, le_rfl⟩) (fun x _ => x)
    (fun _ => -1)

/-- **RULE-LEVEL: `commit_none_ref` FAILS for `CommitS`.** At a feasible point (`θ = 0`) with a
stationary trial, the first trial fails Armijo, and the corrected point `1` passes the filter
test, (19) and (20) at `αtop = 1`: an f-type SOC accept. It is no reference step of the same
data: an f- or h-step would move to the trial point `0`, and a restoration needs `θ > 0`. So the
reviewed one-step soundness does not carry over verbatim; `commitS_none_ref_or_socF` and
`commitS_none_tag` replace it. Constants of `IpmV021Consistency` (`cmP`), `η = 1/2`, `r = 1/2`,
`pmax = 1`. Exact reals (rule 7). -/
theorem commit_none_ref_fails_soc :
    ∃ (P : FilterParams) (η : ℝ) (D : LSData ℕ) (r : ℝ) (αtop αmin : ℕ → ℝ) (S : SocRule ℕ)
      (st st' : FSt ℕ), 0 < r ∧ (∀ x, 0 < αtop x) ∧
      CommitS P η D r αtop αmin S (fun _ _ _ => False) none st st' ∧
      ¬ FilterRef P η D st st' := by
  let S : SocRule ℕ := ⟨1, 1 / 2, fun _ _ => 1⟩
  let st0 : FSt ℕ := ⟨0, ∅⟩
  have hsw : Consistency.cmP.switching (curM frD st0) (frD.model 0 1) 1 :=
    switching_at_feasible _ (by simp [st0, curM, frD, LSData.ofSlope])
      (by simp [frD, LSData.ofSlope]) one_pos
  refine ⟨Consistency.cmP, 1 / 2, frD, 1 / 2, fun _ => 1, fun _ => 0, S, st0, ⟨1, ∅⟩,
    by norm_num, fun _ => one_pos, ?_, ?_⟩
  · refine CommitS.socF (st := st0) (p := 1) ?_ ⟨le_rfl, le_rfl, ?_, fun q h1 h2 => by omega⟩
      (fun h => h) hsw ?_
    · rintro (⟨-, -, harm⟩ | ⟨-, hns, -⟩)
      · simp [armijo, trialM, curM, frD, LSData.ofSlope] at harm
        norm_num at harm
      · exact hns hsw
    · exact (trialM frD st0 1).θ_nonneg.trans' (by simp [st0, curM, frD, LSData.ofSlope])
    · simp [armijo, curM, frD, LSData.ofSlope, S]
      norm_num
  · have key : ∀ st', FilterRef Consistency.cmP (1 / 2) frD st0 st' → st'.x = 0 := by
      intro st' h
      cases h with
      | f => rfl
      | h => rfl
      | restore y hθ => simp [st0, curM, frD, LSData.ofSlope] at hθ
    exact fun h => absurd (key _ h) one_ne_zero

/-- **Bridge to the line-search termination module**: every outcome of one line search that is
not a restoration request is an unlabelled `CommitS` commit. An `LSOut.soc` outcome is `socF` or
`socH` by the branch of its `AccPt`; `first` and `rung` outcomes are ladder commits
(`lsOut_ladder_commit`). Exact reals (rule 7). -/
theorem lsOut_commitS {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X} {st : FSt X}
    {ExcOK : Exc → FSt X → FSt X → Prop} (o : LSOut P η D r αtop αmin S st)
    (hres : ¬ o.IsRestore) : ∃ st', CommitS P η D r αtop αmin S ExcOK none st st' := by
  cases o with
  | soc p hrej0 hreach hacc =>
    rcases hacc with ⟨hm, hsw, harm⟩ | ⟨hm, hns, hp⟩
    · exact ⟨_, .socF st p hrej0 hreach hm hsw harm⟩
    · exact ⟨_, .socH st p hrej0 hreach hm hns hp⟩
  | first hacc =>
    obtain ⟨st', h⟩ := lsOut_ladder_commit (ExcOK := ExcOK) (.first hacc) (fun h => h) hres
    exact ⟨st', commit_toS P η D h⟩
  | rung j hj hrej0 hsoc hmin hprev hacc =>
    obtain ⟨st', h⟩ := lsOut_ladder_commit (ExcOK := ExcOK)
      (.rung j hj hrej0 hsoc hmin hprev hacc) (fun h => h) hres
    exact ⟨st', commit_toS P η D h⟩
  | restore => exact absurd trivial hres

/-- One commit of any label keeps the filter up-closed and containing `F_0`, given `ShapeOK`
(the two SOC cases: unchanged filter, union with an up-closed region). -/
theorem commitS_shape_step {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} (hshape : ShapeOK P ExcOK) {l : Option Exc}
    {st st' : FSt X} (h : CommitS P η D r αtop αmin S ExcOK l st st')
    (hup : FilterParams.UpClosed st.s) (hF0 : P.F0 ⊆ st.s) :
    FilterParams.UpClosed st'.s ∧ P.F0 ⊆ st'.s := by
  cases h with
  | ladderF => exact ⟨hup, hF0⟩
  | socF => exact ⟨hup, hF0⟩
  | ladderH | restore | socH =>
    exact ⟨FilterParams.upClosed_union hup (P.upClosed_openRegion _),
      hF0.trans Set.subset_union_left⟩
  | exc e st st' hexc =>
    rcases hshape e st st' hexc with ⟨G, hG, hs⟩ | hsh
    · rw [hs]; exact ⟨FilterParams.upClosed_union hup hG, hF0.trans Set.subset_union_left⟩
    · exact ⟨hsh.2.2, hsh.1⟩

/-- One commit of any label never removes a pair, when every exception only augments. -/
theorem commitS_mono_step {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop}
    (haug : ∀ e st st', ExcOK e st st' → ∃ G, FilterParams.UpClosed G ∧ st'.s = st.s ∪ G)
    {l : Option Exc} {st st' : FSt X} (h : CommitS P η D r αtop αmin S ExcOK l st st') :
    st.s ⊆ st'.s := by
  cases h with
  | ladderF | socF => exact subset_rfl
  | ladderH | restore | socH => exact Set.subset_union_left
  | exc e a b hexc =>
    obtain ⟨G, -, hs⟩ := haug _ _ _ hexc
    rw [hs]; exact Set.subset_union_left

/-- Every unlabelled SOC-enabled commit lands admissible, from ANY source (`hm` for the SOC
accepts; for `socH` also (18), which keeps the point out of the added open region). -/
theorem commitS_none_lands_admissible {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} (hr0 : 0 < r) (hαtop : ∀ x, 0 < αtop x)
    {st st' : FSt X} (h : CommitS P η D r αtop αmin S ExcOK none st st') :
    (curM D st').pair ∉ st'.s := by
  rcases commitS_none_cases P η D h with hc | ⟨p, -, -, hm, -, -, rfl⟩ | ⟨p, -, -, hm, -, hp, rfl⟩
  · exact filterRef_lands_admissible P η D (commit_none_ref P η D hr0 hαtop hc)
  · exact hm
  · rintro (hin | hin)
    · exact hm hin
    · exact not_mem_openRegion_of_suffRed P hp hin

/-! ## The tag device: SOC accepts as reference steps of time-tagged data

`tagD`, `tagSeq` and `commitS_none_tag` are public; every other lemma about tagged data below is
`private` (module header; lead's tagD conditions 1 and 3). -/

open Classical in
/-- **PROOF DEVICE (like `projF`), not a model of anything.** Time-tagged data over `ℕ × X`: the
measures and the model are `D`'s (read on the `X` component), and the trial of the tagged point
`(k, x)` at the top rung `α = αtop x` is `(k + 1, (seq (k + 1)).x)`, the point the run commits
next; every other trial is `D`'s, tagged `k + 1`. So the trial at the top rung of commit `k` IS
the committed point, which makes an SOC accept a reference step "at `αtop`" (lead's R7: an SOC
accept is charged to the first rung `j = 0`). -/
noncomputable def tagD (αtop : X → ℝ) (seq : ℕ → FSt X) : LSData (ℕ × X) where
  meas z := D.meas z.2
  trial z α := (z.1 + 1, if α = αtop z.2 then (seq (z.1 + 1)).x else D.trial z.2 α)
  model z α := D.model z.2 α

/-- The tagged run: the state `k` with its point tagged by `k`. PROOF DEVICE. -/
def tagSeq (seq : ℕ → FSt X) (k : ℕ) : FSt (ℕ × X) := ⟨(k, (seq k).x), (seq k).s⟩

/-- The tagged current measures are the original ones. -/
private theorem tag_curM (αtop : X → ℝ) (seq : ℕ → FSt X) (k : ℕ) :
    curM (tagD D αtop seq) (tagSeq seq k) = curM D (seq k) := rfl

/-- The tagged trial at the top rung is the next committed point. -/
private theorem tag_trial_top (αtop : X → ℝ) (seq : ℕ → FSt X) (k : ℕ) :
    (tagD D αtop seq).trial (tagSeq seq k).x (αtop (seq k).x) = (tagSeq seq (k + 1)).x := by
  simp [tagD, tagSeq]

/-- At any step `α` whose original trial IS the next committed point, the tagged trial is the
next tagged point (both branches of the tag agree). -/
private theorem tag_trial_of_eq (αtop : X → ℝ) (seq : ℕ → FSt X) (k : ℕ) {α : ℝ}
    (hx : (seq (k + 1)).x = D.trial (seq k).x α) :
    (tagD D αtop seq).trial (tagSeq seq k).x α = (tagSeq seq (k + 1)).x := by
  simp only [tagD, tagSeq]
  split_ifs <;> simp [hx]

/-- The f-type reference step of the tagged data, re-established from its three tests on the
original measures and model at a step `α` where the tagged trial is the next point. -/
private theorem tag_refF (αtop : X → ℝ) (seq : ℕ → FSt X) (k : ℕ) {α : ℝ} (hα : 0 < α)
    (hx : (tagD D αtop seq).trial (tagSeq seq k).x α = (tagSeq seq (k + 1)).x)
    (hs : (seq (k + 1)).s = (seq k).s)
    (hm : (D.meas (seq (k + 1)).x).pair ∉ (seq k).s)
    (hsw : P.switching (curM D (seq k)) (D.model (seq k).x α) α)
    (harm : armijo η (curM D (seq k)) (D.meas (seq (k + 1)).x) (D.model (seq k).x α)) :
    FilterRef P η (tagD D αtop seq) (tagSeq seq k) (tagSeq seq (k + 1)) := by
  have e : tagSeq seq (k + 1) =
      ⟨(tagD D αtop seq).trial (tagSeq seq k).x α, (tagSeq seq k).s⟩ := by
    rw [hx]; simp [tagSeq, hs]
  rw [e]
  refine RefStep.f _ _ hα ⟨?_, hsw, ?_⟩
  · show (D.meas ((tagD D αtop seq).trial (tagSeq seq k).x α).2).pair ∉ (seq k).s
    rw [hx]; exact hm
  · show (D.meas ((tagD D αtop seq).trial (tagSeq seq k).x α).2).φ ≤ _
    rw [hx]; exact harm

/-- The h-type reference step of the tagged data, re-established from its three tests on the
original measures and model at a step `α` where the tagged trial is the next point. -/
private theorem tag_refH (αtop : X → ℝ) (seq : ℕ → FSt X) (k : ℕ) {α : ℝ} (hα : 0 < α)
    (hx : (tagD D αtop seq).trial (tagSeq seq k).x α = (tagSeq seq (k + 1)).x)
    (hs : (seq (k + 1)).s = (seq k).s ∪ P.openRegion (curM D (seq k)))
    (hm : (D.meas (seq (k + 1)).x).pair ∉ (seq k).s)
    (hns : ¬ P.switching (curM D (seq k)) (D.model (seq k).x α) α)
    (hp : P.suffRed (curM D (seq k)) (D.meas (seq (k + 1)).x)) :
    FilterRef P η (tagD D αtop seq) (tagSeq seq k) (tagSeq seq (k + 1)) := by
  have e : tagSeq seq (k + 1) =
      ⟨(tagD D αtop seq).trial (tagSeq seq k).x α,
        (P.strategy P.openRegion).hUpdate (tagSeq seq k).s (curM (tagD D αtop seq) (tagSeq seq k))
          (trialM (tagD D αtop seq) (tagSeq seq k) α)⟩ := by
    rw [hx]; simp [tagSeq, hs, FilterParams.strategy]; rfl
  rw [e]
  refine RefStep.h _ _ hα ⟨?_, hns, ?_⟩
  · show (D.meas ((tagD D αtop seq).trial (tagSeq seq k).x α).2).pair ∉ (seq k).s
    rw [hx]; exact hm
  · show P.suffRed (curM D (seq k)) (D.meas ((tagD D αtop seq).trial (tagSeq seq k).x α).2)
    rw [hx]; exact hp

/-- The restoration reference step of the tagged data (the oracle point tagged `k + 1`). -/
private theorem tag_refR (αtop : X → ℝ) (seq : ℕ → FSt X) (k : ℕ)
    (hθ : 0 < (curM D (seq k)).θ)
    (hs : (seq (k + 1)).s = (seq k).s ∪ P.openRegion (curM D (seq k)))
    (hm : (D.meas (seq (k + 1)).x).pair ∉ (seq k).s)
    (hp : P.suffRed (curM D (seq k)) (D.meas (seq (k + 1)).x)) :
    FilterRef P η (tagD D αtop seq) (tagSeq seq k) (tagSeq seq (k + 1)) := by
  have e : tagSeq seq (k + 1) =
      ⟨(k + 1, (seq (k + 1)).x),
        (P.strategy P.openRegion).hUpdate (tagSeq seq k).s (curM (tagD D αtop seq) (tagSeq seq k))
          ((tagD D αtop seq).meas (k + 1, (seq (k + 1)).x))⟩ := by
    simp [tagSeq, hs, FilterParams.strategy]; rfl
  rw [e]
  exact RefStep.restore _ _ hθ hm hp

/-- **Every unlabelled SOC-enabled commit is a reference step of the TIME-TAGGED data.** This is
the ONLY public theorem about tagged data (`tagD`, `tagSeq`): it is a proof device, and says that
commit `k` of the run, read on the tagged data in which the trial at the top rung of commit `k`
is the committed point, is a `FilterRef` step. A ladder commit is the same step as before (the
tag does not change its trial), a restoration is the same oracle step, an f-type SOC accept is
`RefStep.f` at `αtop`, and an h-type SOC accept is `RefStep.h` at `αtop` (no `θ > 0` is needed
for it, unlike `commitS_none_ref_or_socF`'s `RefStep.restore`). Measures and model are `D`'s, so
every measure/filter conclusion of a reference-run theorem applied to the tagged run is a
conclusion about the original run. Exact reals (rule 7). -/
theorem commitS_none_tag {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} (hr0 : 0 < r) (hαtop : ∀ x, 0 < αtop x)
    {seq : ℕ → FSt X} {k : ℕ} (h : CommitS P η D r αtop αmin S ExcOK none (seq k) (seq (k + 1))) :
    FilterRef P η (tagD D αtop seq) (tagSeq seq k) (tagSeq seq (k + 1)) := by
  rcases commitS_none_cases P η D h with hc | ⟨p, -, -, hm, hsw, harm, he⟩ |
      ⟨p, -, -, hm, hns, hp, he⟩
  · rcases commit_none_cases P η D hc with ⟨j, -, hf, he⟩ | ⟨j, -, hh, he⟩ |
        ⟨y, hθ, -, hm, hp, he⟩
    · have hx : (seq (k + 1)).x = D.trial (seq k).x (αtop (seq k).x * r ^ j) := by rw [he]
      have hm' := hf.1
      have harm := hf.2.2
      simp only [trialM, ← hx] at hm' harm
      exact tag_refF P η D αtop seq k (mul_pos (hαtop _) (pow_pos hr0 j))
        (tag_trial_of_eq D αtop seq k hx) (by rw [he]) hm' hf.2.1 harm
    · have hx : (seq (k + 1)).x = D.trial (seq k).x (αtop (seq k).x * r ^ j) := by rw [he]
      have hm' := hh.1
      have hp := hh.2.2
      simp only [trialM, ← hx] at hm' hp
      exact tag_refH P η D αtop seq k (mul_pos (hαtop _) (pow_pos hr0 j))
        (tag_trial_of_eq D αtop seq k hx) (by rw [he]) hm' hh.2.1 hp
    · exact tag_refR P η D αtop seq k hθ (by rw [he]) (by rw [he]; exact hm) (by rw [he]; exact hp)
  · exact tag_refF P η D αtop seq k (hαtop _) (tag_trial_top D αtop seq k) (by rw [he])
      (by rw [he]; exact hm) hsw (by rw [he]; exact harm)
  · exact tag_refH P η D αtop seq k (hαtop _) (tag_trial_top D αtop seq k) (by rw [he])
      (by rw [he]; exact hm) hns (by rw [he]; exact hp)

/-- **RULE-LEVEL: why A-7 is read at `α_{k,0}`.** Under the LITERAL reading of A-7 after an SOC
accept ((19) and (20) "for `α_k`", with `α_k := α_k^soc` from A-6), a Case-I accept (switching
and Armijo at `α_{k,0} = α0`) can be followed by a filter augmentation, because (19) can fail at
the smaller `α_k^soc = αs`; and Armijo does not imply (18), so the accepted point `t` can lie in
the added open region. Then T1 (i) fails at `x_{k+1}`. Arithmetic only: `t` is abstract, not
derived from WB06 (24)–(28). The constructors encode the reading at `α_{k,0}` (lead's ruling;
the lead reports it is what hven does). Exact reals (rule 7). -/
theorem a7_literal_breaks_T1 :
    ∃ (P : FilterParams) (η : ℝ) (cur t : Meas) (g α0 αs : ℝ),
      0 < η ∧ η < 1 / 2 ∧ 0 < αs ∧ αs < α0 ∧ α0 ≤ 1 ∧
      P.switching cur (α0 * g) α0 ∧ armijo η cur t (α0 * g) ∧ ¬ P.switching cur (αs * g) αs ∧
      t.pair ∉ P.F0 ∧ t.pair ∈ P.openRegion cur := by
  refine ⟨Consistency.cmP, 1/10, ⟨1, 0, by norm_num⟩, ⟨1, -1/5, by norm_num⟩, -2, 1, 1/2,
    by norm_num, by norm_num, by norm_num, by norm_num, le_rfl, ?_, ?_, ?_, ?_, ?_⟩
  · refine ⟨by norm_num, ?_⟩; simp [Consistency.cmP]
  · simp [armijo]; norm_num
  · rintro ⟨-, h⟩; simp [Consistency.cmP] at h
  · simp [FilterParams.F0, Meas.pair, Consistency.cmP]
  · simp [FilterParams.openRegion, Meas.pair, Consistency.cmP]; norm_num

end SocCommit

end IpmV021

end GlobalizationProofs
