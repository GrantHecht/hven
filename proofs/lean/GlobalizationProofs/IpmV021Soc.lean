import GlobalizationProofs.IpmLineSearchTermination
import GlobalizationProofs.IpmV021Consistency

/-!
# Second-order-correction accepts in the v0.2.1 commit rule

**Status: PROVED; REVIEWED 2026-12-17 (independent review, signed off, no blocking finding; six wording points fixed in the repair commit; PROCESS rule 2; `GlobalizationProofs/README.md`, review record 2026-12-17).** Statements approved 2026-12-16 (R1–R8, with
changes and conditions; `notes/ipm-v021-soc-statements.md`). Kind (B): theorems about an
ABSTRACT commit rule: the one the statements note fixes, not a transcription of any code as a
whole. Single code facts are cited where used, pinned to commits (evaluability @ `a0a8f9b14`);
`CommitS` itself is the UNGATED rule, and hven's rule under its experimental key is
`IpmV021A7.CommitA7` (code @ `f17626a06`).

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

**A-7 is read at `α_{k,0}`.** As stated on 2026-12-16, this is what hven does: an SOC accept is
classified once, with the original first step and the original slope, and the filter is augmented
exactly when that test took the h-type branch. The literal reading of A-7 after A-6
(`α_k := α_k^soc`) would break T1 (i) (`a7_literal_breaks_T1`, RULE-LEVEL).

**The corrected-point oracle.** `SocRule.pt` reads the point (and `p`) only. The real corrected
point also depends on the multipliers and on μ, so, as for `D.trial`, `X` is read as the FULL
iterate (primal, multipliers) within one μ-phase.

**What survives.** T1 (`v021S_T1`, `v021S_T1_mono`) and the two feasibility schemas
(`v021S_no_cycle`, `v021S_theta_tendsto`), with the reviewed statements over `LRunS`, and WB05
Theorem 2 end to end at `αtop ≡ 1` (`v021S_theorem2`, stated on the original run, no new
hypothesis). Consistency witness: `soc_consistent` (an h-type, then an f-type SOC accept).
`commit_none_ref` FAILS for `CommitS` (`commit_none_ref_fails_soc`): an f-type SOC accept is not
a `RefStep` of the original data. It is replaced by `commitS_none_ref_or_socF` and by the tag
device `commitS_none_tag`.

**The tag device (proof-internal).** `tagD` re-indexes the data by time so that the trial at the
top rung of commit `k` IS the committed point; every unlabelled `CommitS` commit is then a
reference step of the tagged data (`commitS_none_tag`), and the reference-run theorems apply to
the tagged run. `commitS_none_tag` is the ONLY public theorem that mentions tagged data
(tagD condition 1). Every other lemma about tagged data is `private` to this file: Lean then
enforces that no public statement exposes it, which a naming convention alone would not. Every
hypothesis re-established on tagged data is its own named (private) lemma (`tag_*`).

**The θ_min gate (repair rounds 2026-12-17).** `CommitS` over arbitrary data is the UNGATED rule
(W&B05 (9)). Its instance at `D.gated (some θmin)` is NOT WB06's gated rule: it augments on every
Case-II accept, while WB06 A-7 augments only when (19) without the gate or (20) fails (review
finding B1); the statements made about that instance were removed in repair round 2. WB06's rule
is `IpmV021A7.CommitA7`; its Theorem 2 reaches this file's through `v021S_liminf_of`, the
point-step theorems `ptRun_no_cycle`/`ptRun_theta_tendsto` and `PtStep`. **Evaluability (F3):**
`SocReached` needs the first trial and the earlier corrected points evaluable and `socF`/`socH`
carry `hev` (`commitS_eval_error`).

**Tolerance gaps (rule 7).** Exact reals throughout. The A-5.5 gate, the `κ_soc` test, the filter
test on the corrected point and (19)/(20) at `α_{k,0}` are exact here and toleranced in the code.
The code's slack in (18) and (20) (WB06 §3.10) is not modelled: the statements do not cover a run
with infinitely many steps that pass only through it, nor T1 (i) at a step that passes (18) only
through it.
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
is read at `α_{k,0}` (hven's behaviour as stated on 2026-12-16; module header). The A-5.5 gate, the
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
      (harm : armijo η (curM D st) (D.meas (S.pt st.x p)) (D.model st.x (αtop st.x)))
      (hev : S.ev (S.pt st.x p)) :
      CommitS r αtop αmin S ExcOK none st ⟨S.pt st.x p, st.s⟩
  | socH (st : FSt X) (p : ℕ)
      (hrej0 : ¬ Acceptable (P.strategy P.openRegion) η D st (αtop st.x))
      (hreach : SocReached P η D αtop S st p)
      (hm : (D.meas (S.pt st.x p)).pair ∉ st.s)
      (hns : ¬ P.switching (curM D st) (D.model st.x (αtop st.x)) (αtop st.x))
      (hp : P.suffRed (curM D st) (D.meas (S.pt st.x p)))
      (hev : S.ev (S.pt st.x p)) :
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

/-- **F3 (repair round 2026-12-17): after an evaluation error at the first trial, no SOC accept.**
If the first trial `αtop x` cannot be evaluated, every unlabelled SOC-enabled commit from `st` is a
reviewed `Commit` (a ladder commit or a restoration): `SocReached` needs the first trial
evaluable. WB06, the paragraph after A-9; code @ `a0a8f9b14`: `ipm_solver_globalization.cpp:1242-1256`.
An SOC accept also needs its corrected point evaluable (`hev`). -/
theorem commitS_eval_error {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} {st st' : FSt X}
    (hne : ¬ S.ev (D.trial st.x (αtop st.x)))
    (h : CommitS P η D r αtop αmin S ExcOK none st st') :
    Commit P η D r αtop αmin ExcOK none st st' := by
  cases h with
  | ladderF _ j hmin hfirst hf => exact .ladderF _ j hmin hfirst hf
  | ladderH _ j hmin hfirst hh => exact .ladderH _ j hmin hfirst hh
  | restore _ y hθ hrej hm hp => exact .restore _ y hθ hrej hm hp
  | socF _ p _ hreach => exact absurd hreach.2.2.1.1 hne
  | socH _ p _ hreach => exact absurd hreach.2.2.1.1 hne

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
  let S : SocRule ℕ := ⟨1, 1 / 2, fun _ _ => 1, fun _ => True⟩
  let st0 : FSt ℕ := ⟨0, ∅⟩
  have hsw : Consistency.cmP.switching (curM frD st0) (frD.model 0 1) 1 :=
    switching_at_feasible _ (by simp [st0, curM, frD, LSData.ofSlope])
      (by simp [frD, LSData.ofSlope]) one_pos
  refine ⟨Consistency.cmP, 1 / 2, frD, 1 / 2, fun _ => 1, fun _ => 0, S, st0, ⟨1, ∅⟩,
    by norm_num, fun _ => one_pos, ?_, ?_⟩
  · refine CommitS.socF (st := st0) (p := 1) ?_
      ⟨le_rfl, le_rfl, ⟨trivial, ?_⟩, fun q h1 h2 => by omega⟩ (fun h => h) hsw ?_ trivial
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
(`lsOut_ladder_commit`, with its coherence `hcoh`: `CommitS` has no evaluability on the ladder, so
a rung the search rejected as un-evaluable must not be acceptable in the model). Exact reals
(rule 7). -/
theorem lsOut_commitS {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X} {st : FSt X}
    {ExcOK : Exc → FSt X → FSt X → Prop} (o : LSOut P η D r αtop αmin S st)
    (hcoh : ∀ α, Acceptable (P.strategy P.openRegion) η D st α → S.ev (D.trial st.x α))
    (hres : ¬ o.IsRestore) : ∃ st', CommitS P η D r αtop αmin S ExcOK none st st' := by
  cases o with
  | soc p hrej0 hreach hacc =>
    obtain ⟨hev, hacc⟩ := hacc
    have hrej0' : ¬ Acceptable (P.strategy P.openRegion) η D st (αtop st.x) :=
      fun ha => hrej0 ⟨hcoh _ ha, ha⟩
    rcases hacc with ⟨hm, hsw, harm⟩ | ⟨hm, hns, hp⟩
    · exact ⟨_, .socF st p hrej0' hreach hm hsw harm hev⟩
    · exact ⟨_, .socH st p hrej0' hreach hm hns hp hev⟩
  | first hacc =>
    obtain ⟨st', h⟩ := lsOut_ladder_commit (ExcOK := ExcOK) (.first hacc) hcoh (fun h => h) hres
    exact ⟨st', commit_toS P η D h⟩
  | rung j hj hrej0 hsoc hmin hprev hacc =>
    obtain ⟨st', h⟩ := lsOut_ladder_commit (ExcOK := ExcOK)
      (.rung j hj hrej0 hsoc hmin hprev hacc) hcoh (fun h => h) hres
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
`private` (module header; tagD conditions 1 and 3). -/

open Classical in
/-- **PROOF DEVICE (like `projF`), not a model of anything.** Time-tagged data over `ℕ × X`: the
measures and the model are `D`'s (read on the `X` component), and the trial of the tagged point
`(k, x)` at the top rung `α = αtop x` is `(k + 1, (seq (k + 1)).x)`, the point the run commits
next; every other trial is `D`'s, tagged `k + 1`. So the trial at the top rung of commit `k` IS
the committed point, which makes an SOC accept a reference step "at `αtop`" (R7: an SOC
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

/-! ## T1 and the feasibility schemas over `LRunS`

The reviewed statements of `IpmV021Commit` (`v021_T1`, `v021_T1_mono`, `v021_no_cycle`,
`v021_theta_tendsto`) with `LRun` replaced by `LRunS` and an implicit `S`. -/

/-- **T1 for SOC-enabled v0.2.1 runs.** As `v021_T1`: along every labelled run from `F_0` whose
exceptions have the admissible shape, (iii) every filter is up-closed and contains `F_0`; one step
after every UNLABELLED commit (an SOC accept included), (i) the iterate is admissible and (iv)
`θ < θ_max`. For an SOC accept (i) comes from the filter test on the corrected point (and, for
`socH`, from (18)); Armijo is not read. The filter test on the corrected point is exact here and
toleranced in the code (rule 7). -/
theorem v021S_T1 {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X} {ExcOK : Exc → FSt X → FSt X → Prop}
    (hr0 : 0 < r) (hαtop : ∀ x, 0 < αtop x) (hshape : ShapeOK P ExcOK) {lab : ℕ → Option Exc}
    {seq : ℕ → FSt X} (hrun : LRunS P η D r αtop αmin S ExcOK lab seq)
    (h0 : FilterInit P D (seq 0)) (k : ℕ) :
    FilterParams.UpClosed (seq k).s ∧ P.F0 ⊆ (seq k).s ∧
      (lab k = none → (curM D (seq (k + 1))).pair ∉ (seq (k + 1)).s ∧
        (curM D (seq (k + 1))).θ < P.θmax) := by
  have hinv : ∀ n, FilterParams.UpClosed (seq n).s ∧ P.F0 ⊆ (seq n).s := by
    intro n
    induction n with
    | zero => rw [h0.1]; exact ⟨P.upClosed_F0, subset_rfl⟩
    | succ n ih => exact commitS_shape_step P η D hshape (hrun n) ih.1 ih.2
  refine ⟨(hinv k).1, (hinv k).2, fun hl => ?_⟩
  have hk := hrun k
  rw [hl] at hk
  have hadm := commitS_none_lands_admissible P η D hr0 hαtop hk
  refine ⟨hadm, ?_⟩
  by_contra hc
  exact hadm ((hinv (k + 1)).2 (not_lt.mp hc))

/-- **T1 (ii) for SOC-enabled v0.2.1 runs when every exception only augments.** An f-type SOC
accept keeps the filter, an h-type one augments it. -/
theorem v021S_T1_mono {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop}
    (haug : ∀ e st st', ExcOK e st st' → ∃ G, FilterParams.UpClosed G ∧ st'.s = st.s ∪ G)
    {lab : ℕ → Option Exc} {seq : ℕ → FSt X} (hrun : LRunS P η D r αtop αmin S ExcOK lab seq)
    (k : ℕ) : ∀ j ≤ k, (seq j).s ⊆ (seq k).s := by
  have hstep : ∀ n, (seq n).s ⊆ (seq (n + 1)).s := fun n => commitS_mono_step P η D haug (hrun n)
  induction k with
  | zero => intro j hj; rw [Nat.le_zero.mp hj]
  | succ n ih =>
    intro j hj
    rcases Nat.lt_or_ge j (n + 1) with hlt | hge
    · exact (ih j (Nat.lt_succ_iff.mp hlt)).trans (hstep n)
    · rw [le_antisymm hj hge]

/-- The tagged tail: every unlabelled commit is a tagged reference step. -/
private theorem tag_tail {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} (hr0 : 0 < r) (hαtop : ∀ x, 0 < αtop x)
    {lab : ℕ → Option Exc} {seq : ℕ → FSt X} (hrun : LRunS P η D r αtop αmin S ExcOK lab seq)
    {K : ℕ} (hK : ∀ k ≥ K, lab k = none) :
    ∀ k ≥ K, FilterRef P η (tagD D αtop seq) (tagSeq seq k) (tagSeq seq (k + 1)) := by
  intro k hk
  have h := hrun k
  rw [hK k hk] at h
  exact commitS_none_tag P η D hr0 hαtop h

/-- IL4 (W&B05 Lemma 4 (28)) re-established on the tagged run: the tagged model is `D`'s. -/
private theorem tag_L4 (αtop : X → ℝ) {seq : ℕ → FSt X}
    (hL4 : ∀ k, (curM D (seq k)).θ = 0 → ∀ α, 0 < α → D.model (seq k).x α < 0) :
    ∀ k, (curM (tagD D αtop seq) (tagSeq seq k)).θ = 0 →
      ∀ α, 0 < α → (tagD D αtop seq).model (tagSeq seq k).x α < 0 := hL4

/-- Admissibility re-established on the tagged run: tagged measures and filters are `D`'s. -/
private theorem tag_admissible (αtop : X → ℝ) {seq : ℕ → FSt X} {k : ℕ}
    (h : (curM D (seq k)).pair ∉ (seq k).s) :
    (curM (tagD D αtop seq) (tagSeq seq k)).pair ∉ (tagSeq seq k).s := h

/-- `F_0 ⊆` re-established on the tagged run. -/
private theorem tag_F0 {seq : ℕ → FSt X} {k : ℕ} (h : P.F0 ⊆ (seq k).s) :
    P.F0 ⊆ (tagSeq seq k).s := h

/-- IL3 linearity re-established on the tagged data, with the slope read on the `X` component. -/
private theorem tag_linear (αtop : X → ℝ) (seq : ℕ → FSt X) {s : X → ℝ} (hlin : D.Linear s) :
    (tagD D αtop seq).Linear (fun z => s z.2) := fun z α => hlin z.2 α

/-- The bounded slope re-established on the tagged run. -/
private theorem tag_slope {seq : ℕ → FSt X} {s : X → ℝ} {M : ℝ} (h : ∀ k, |s (seq k).x| ≤ M) :
    ∀ k, |(fun z : ℕ × X => s z.2) (tagSeq seq k).x| ≤ M := h

/-- IL1 (`φ` bounded below) re-established on the tagged run. -/
private theorem tag_bdd (αtop : X → ℝ) {seq : ℕ → FSt X} {L : ℝ}
    (h : ∀ k, L ≤ (curM D (seq k)).φ) : ∀ k, L ≤ (curM (tagD D αtop seq) (tagSeq seq k)).φ := h

/-- The tagged θ sequence is the original one. -/
private theorem tag_hSeq (αtop : X → ℝ) (seq : ℕ → FSt X) :
    hSeq (tagD D αtop seq) (tagSeq seq) = hSeq D seq := rfl

/-! ## Point steps (repair round 2, 2026-12-17)

A committed step to an arbitrary point (a corrected point, or a trial) judged at the top rung, on
the ORIGINAL data. The conformed commit relation `A7.CommitA7` (WB06 A-7) has commits of this
shape that are not `CommitS` commits; the run theorems here are stated on `D` only, so the tag
device stays private (tagD condition 1). -/

/-- **A point step at the top rung.** A reference filter step of `D` (`ref`); or a step to any
point `y` that passes the filter test, with (19) and (20) read on the model at `α = αtop x` and the
filter unchanged (`keep`); or a step to any point `y` that passes the filter test, with ¬(19) at
`αtop x` and (18) on `y`, the filter augmented by the open region of the current point (`aug`).
Exact reals (rule 7). -/
inductive PtStep (αtop : X → ℝ) : FSt X → FSt X → Prop
  | ref (st st' : FSt X) (h : FilterRef P η D st st') : PtStep αtop st st'
  | keep (st : FSt X) (y : X) (hm : (D.meas y).pair ∉ st.s)
      (hsw : P.switching (curM D st) (D.model st.x (αtop st.x)) (αtop st.x))
      (harm : armijo η (curM D st) (D.meas y) (D.model st.x (αtop st.x))) :
      PtStep αtop st ⟨y, st.s⟩
  | aug (st : FSt X) (y : X) (hm : (D.meas y).pair ∉ st.s)
      (hns : ¬ P.switching (curM D st) (D.model st.x (αtop st.x)) (αtop st.x))
      (hp : P.suffRed (curM D st) (D.meas y)) :
      PtStep αtop st ⟨y, st.s ∪ P.openRegion (curM D st)⟩

/-- A point step lands admissible, from ANY source. -/
theorem ptStep_lands_admissible {αtop : X → ℝ} {st st' : FSt X}
    (h : PtStep P η D αtop st st') : (curM D st').pair ∉ st'.s := by
  cases h with
  | ref _ h => exact filterRef_lands_admissible P η D h
  | keep y hm => exact hm
  | aug y hm _ hp =>
    rintro (hin | hin)
    · exact hm hin
    · exact not_mem_openRegion_of_suffRed P hp hin

/-- A point step keeps the filter up-closed and containing `F_0`, and never removes a pair. -/
theorem ptStep_shape {αtop : X → ℝ} {st st' : FSt X} (h : PtStep P η D αtop st st')
    (hup : FilterParams.UpClosed st.s) (hF0 : P.F0 ⊆ st.s) :
    FilterParams.UpClosed st'.s ∧ P.F0 ⊆ st'.s ∧ st.s ⊆ st'.s := by
  cases h with
  | ref _ h =>
    cases h with
    | f => exact ⟨hup, hF0, subset_rfl⟩
    | h => exact ⟨FilterParams.upClosed_union hup (P.upClosed_openRegion _),
        hF0.trans Set.subset_union_left, Set.subset_union_left⟩
    | restore => exact ⟨FilterParams.upClosed_union hup (P.upClosed_openRegion _),
        hF0.trans Set.subset_union_left, Set.subset_union_left⟩
  | keep => exact ⟨hup, hF0, subset_rfl⟩
  | aug => exact ⟨FilterParams.upClosed_union hup (P.upClosed_openRegion _),
      hF0.trans Set.subset_union_left, Set.subset_union_left⟩

/-- The three shapes of a reference filter step, with the target spelled out. -/
private theorem filterRef_cases {st st' : FSt X} (h : FilterRef P η D st st') :
    (∃ α, 0 < α ∧ FStep (P.strategy P.openRegion) η D st α ∧
        st' = ⟨D.trial st.x α, st.s⟩) ∨
    (∃ α, 0 < α ∧ HStep (P.strategy P.openRegion) D st α ∧
        st' = ⟨D.trial st.x α, st.s ∪ P.openRegion (curM D st)⟩) ∨
    (∃ y, 0 < (curM D st).θ ∧ (D.meas y).pair ∉ st.s ∧ P.suffRed (curM D st) (D.meas y) ∧
        st' = ⟨y, st.s ∪ P.openRegion (curM D st)⟩) := by
  cases h with
  | f α hα hf => exact Or.inl ⟨α, hα, hf, rfl⟩
  | h α hα hh => exact Or.inr (Or.inl ⟨α, hα, hh, rfl⟩)
  | restore y hθ hm hp => exact Or.inr (Or.inr ⟨y, hθ, hm, hp, rfl⟩)

/-- The three shapes of a point step, with the target spelled out. -/
private theorem ptStep_cases {αtop : X → ℝ} {st st' : FSt X} (h : PtStep P η D αtop st st') :
    FilterRef P η D st st' ∨
    (∃ y, (D.meas y).pair ∉ st.s ∧
        P.switching (curM D st) (D.model st.x (αtop st.x)) (αtop st.x) ∧
        armijo η (curM D st) (D.meas y) (D.model st.x (αtop st.x)) ∧ st' = ⟨y, st.s⟩) ∨
    (∃ y, (D.meas y).pair ∉ st.s ∧
        ¬ P.switching (curM D st) (D.model st.x (αtop st.x)) (αtop st.x) ∧
        P.suffRed (curM D st) (D.meas y) ∧ st' = ⟨y, st.s ∪ P.openRegion (curM D st)⟩) := by
  cases h with
  | ref _ h => exact Or.inl h
  | keep y hm hsw harm => exact Or.inr (Or.inl ⟨y, hm, hsw, harm, rfl⟩)
  | aug y hm hns hp => exact Or.inr (Or.inr ⟨y, hm, hns, hp, rfl⟩)

/-- Every point step of a run is a reference step of the TIME-TAGGED data (proof-internal). -/
private theorem ptStep_tag (αtop : X → ℝ) (hαtop : ∀ x, 0 < αtop x) {seq : ℕ → FSt X} {k : ℕ}
    (h : PtStep P η D αtop (seq k) (seq (k + 1))) :
    FilterRef P η (tagD D αtop seq) (tagSeq seq k) (tagSeq seq (k + 1)) := by
  rcases ptStep_cases P η D h with hr | ⟨y, hm, hsw, harm, he⟩ | ⟨y, hm, hns, hp, he⟩
  · rcases filterRef_cases P η D hr with ⟨α, hα, hf, he⟩ | ⟨α, hα, hh, he⟩ |
        ⟨y, hθ, hm, hp, he⟩
    · have hx : (seq (k + 1)).x = D.trial (seq k).x α := by rw [he]
      have hm' := hf.1
      have harm := hf.2.2
      simp only [trialM, ← hx] at hm' harm
      exact tag_refF P η D αtop seq k hα (tag_trial_of_eq D αtop seq k hx) (by rw [he]) hm'
        hf.2.1 harm
    · have hx : (seq (k + 1)).x = D.trial (seq k).x α := by rw [he]
      have hm' := hh.1
      have hp := hh.2.2
      simp only [trialM, ← hx] at hm' hp
      exact tag_refH P η D αtop seq k hα (tag_trial_of_eq D αtop seq k hx) (by rw [he]) hm'
        hh.2.1 hp
    · exact tag_refR P η D αtop seq k hθ (by rw [he]) (by rw [he]; exact hm) (by rw [he]; exact hp)
  · exact tag_refF P η D αtop seq k (hαtop _) (tag_trial_top D αtop seq k) (by rw [he])
      (by rw [he]; exact hm) hsw (by rw [he]; exact harm)
  · exact tag_refH P η D αtop seq k (hαtop _) (tag_trial_top D αtop seq k) (by rw [he])
      (by rw [he]; exact hm) hns (by rw [he]; exact hp)

/-- **Conditional schema: no cycling for a run whose tail is point steps.** If every step from
`K` on is a point step (`hstep`), the run is not eventually periodic in `(θ, φ)`. `hL4` is W&B05
Lemma 4's (28) (IL4). Stated on `D` only. One μ-phase (F9); exact reals (rule 7). -/
theorem ptRun_no_cycle (hη : 0 < η) {αtop : X → ℝ} (hαtop : ∀ x, 0 < αtop x)
    {seq : ℕ → FSt X} {K : ℕ} (hstep : ∀ k ≥ K, PtStep P η D αtop (seq k) (seq (k + 1)))
    (hL4 : ∀ k, (curM D (seq k)).θ = 0 → ∀ α, 0 < α → D.model (seq k).x α < 0) :
    ¬ ∃ K' p, 0 < p ∧ ∀ k ≥ K', (curM D (seq (k + p))).pair = (curM D (seq k)).pair := by
  have hs : ∀ k ≥ K, FilterRef P η (tagD D αtop seq) (tagSeq seq k) (tagSeq seq (k + 1)) :=
    fun k hk => ptStep_tag P η D αtop hαtop (hstep k hk)
  exact filter_no_cycle_tail P η (tagD D αtop seq) hη (K := K + 1)
    (fun k hk => hs k (by omega))
    (filterRef_lands_admissible P η _ (hs K le_rfl)) (tag_L4 D αtop hL4)

/-- **Conditional schema: θ → 0 for a run whose tail is point steps.** If every step from `K` on
is a point step, the state at `K` is admissible and its filter contains `F_0`, `φ` is bounded
below and the model is linear with a bounded slope (IL1, IL3), then `θ → 0` (W&B05 Theorem 1, from
an admissible start). Stated on `D` only. One μ-phase (F9); exact reals (rule 7). -/
theorem ptRun_theta_tendsto (hη : 0 < η) {M : ℝ} (hM : 0 < M) {s : X → ℝ} (hlin : D.Linear s)
    {αtop : X → ℝ} (hαtop : ∀ x, 0 < αtop x) {seq : ℕ → FSt X} {K : ℕ}
    (hstep : ∀ k ≥ K, PtStep P η D αtop (seq k) (seq (k + 1)))
    (hF0 : P.F0 ⊆ (seq K).s) (hmK : (curM D (seq K)).pair ∉ (seq K).s)
    (hbdd : ∃ L, ∀ k, L ≤ (curM D (seq k)).φ) (hslope : ∀ k, |s (seq k).x| ≤ M) :
    Tendsto (hSeq D seq) atTop (𝓝 0) := by
  obtain ⟨L, hL⟩ := hbdd
  have hs : ∀ k ≥ K, FilterRef P η (tagD D αtop seq) (tagSeq seq k) (tagSeq seq (k + 1)) :=
    fun k hk => ptStep_tag P η D αtop hαtop (hstep k hk)
  have htail : IsRun (FilterRef P η (tagD D αtop seq)) (fun n => tagSeq seq (n + K)) := by
    intro n
    have e : n + 1 + K = n + K + 1 := by omega
    show FilterRef P η _ (tagSeq seq (n + K)) (tagSeq seq (n + 1 + K))
    rw [e]
    exact hs _ (by omega)
  have hF0' : P.F0 ⊆ (tagSeq seq (0 + K)).s := by
    rw [Nat.zero_add]; exact tag_F0 P hF0
  have hm0 : (curM (tagD D αtop seq) (tagSeq seq (0 + K))).pair ∉ (tagSeq seq (0 + K)).s := by
    rw [Nat.zero_add]; exact tag_admissible D αtop hmK
  have h := WB_theorem1_from P η (tagD D αtop seq) hη hM (tag_linear D αtop seq hlin) htail hF0'
    hm0 ⟨L, fun n => tag_bdd D αtop hL _⟩ (fun n => tag_slope hslope _)
  have h' : Tendsto (fun n => hSeq D seq (n + K)) atTop (𝓝 0) := by
    rw [← tag_hSeq D αtop seq]; exact h
  exact (tendsto_add_atTop_iff_nat K).mp h'

/-- **Conditional schema: no cycling for SOC-enabled v0.2.1 runs (conditional on `hfin`, i.e.
H-TINY, H-WD-FIN and H-SOFT-FIN).** As `v021_no_cycle`. SOC accepts are `none`, so they do not
count against `hfin`. Proof: the tagged tail is a reference run (`commitS_none_tag`), admissible
one step after the last exception, with the tagged model `D`'s, so `filter_no_cycle_tail`
applies to it; its conclusion is about `D`'s measures. An f-type SOC accept decreases `φ` by (19)'s
`m < 0` and Armijo, both read at `α_{k,0}`. `hL4` is W&B05 Lemma 4's (28) (IL4). One μ-phase (F9);
exact reals (rule 7). -/
theorem v021S_no_cycle (hη : 0 < η) {r : ℝ} (hr0 : 0 < r) {αtop αmin : X → ℝ}
    (hαtop : ∀ x, 0 < αtop x) {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} {lab : ℕ → Option Exc} {seq : ℕ → FSt X}
    (hrun : LRunS P η D r αtop αmin S ExcOK lab seq) (hfin : ∃ K, ∀ k ≥ K, lab k = none)
    (hL4 : ∀ k, (curM D (seq k)).θ = 0 → ∀ α, 0 < α → D.model (seq k).x α < 0) :
    ¬ ∃ K p, 0 < p ∧ ∀ k ≥ K, (curM D (seq (k + p))).pair = (curM D (seq k)).pair := by
  obtain ⟨K, hK⟩ := hfin
  have hstep := tag_tail P η D hr0 hαtop hrun hK
  exact filter_no_cycle_tail P η (tagD D αtop seq) hη (K := K + 1)
    (fun k hk => hstep k (by omega))
    (filterRef_lands_admissible P η _ (hstep K le_rfl)) (tag_L4 D αtop hL4)

/-- **Conditional schema: θ → 0 for SOC-enabled v0.2.1 runs (conditional on `hfin`, i.e.
H-TINY, H-WD-FIN and H-SOFT-FIN).** As `v021_theta_tendsto`. The tagged tail after the last
exception's successor is a reference run from an admissible start containing `F_0`
(`v021S_T1`), and `WB_theorem1_from` applies to it; W&B05 Lemma 5 (31) then reads (19) and (20)
on the committed pair at `α_{k,0}` for an f-type SOC accept. Its conclusion is about `D`'s θ.
One μ-phase (F9); exact reals (rule 7). -/
theorem v021S_theta_tendsto (hη : 0 < η) {M : ℝ} (hM : 0 < M) {s : X → ℝ}
    (hlin : D.Linear s) {r : ℝ} (hr0 : 0 < r) {αtop αmin : X → ℝ} (hαtop : ∀ x, 0 < αtop x)
    {S : SocRule X} {ExcOK : Exc → FSt X → FSt X → Prop} (hshape : ShapeOK P ExcOK)
    {lab : ℕ → Option Exc} {seq : ℕ → FSt X}
    (hrun : LRunS P η D r αtop αmin S ExcOK lab seq) (h0 : FilterInit P D (seq 0))
    (hfin : ∃ K, ∀ k ≥ K, lab k = none) (hbdd : ∃ L, ∀ k, L ≤ (curM D (seq k)).φ)
    (hslope : ∀ k, |s (seq k).x| ≤ M) :
    Tendsto (hSeq D seq) atTop (𝓝 0) := by
  obtain ⟨K, hK⟩ := hfin
  obtain ⟨L, hL⟩ := hbdd
  have hT := v021S_T1 P η D hr0 hαtop hshape hrun h0
  have hstep := tag_tail P η D hr0 hαtop hrun hK
  have htail : IsRun (FilterRef P η (tagD D αtop seq)) (fun n => tagSeq seq (n + (K + 1))) := by
    intro n
    have e : n + 1 + (K + 1) = n + (K + 1) + 1 := by omega
    show FilterRef P η _ (tagSeq seq (n + (K + 1))) (tagSeq seq (n + 1 + (K + 1)))
    rw [e]
    exact hstep _ (by omega)
  have hF0 : P.F0 ⊆ (tagSeq seq (0 + (K + 1))).s := by
    rw [Nat.zero_add]; exact tag_F0 P (hT (K + 1)).2.1
  have hm0 : (curM (tagD D αtop seq) (tagSeq seq (0 + (K + 1)))).pair ∉
      (tagSeq seq (0 + (K + 1))).s := by
    rw [Nat.zero_add]; exact tag_admissible D αtop ((hT K).2.2 (hK K le_rfl)).1
  have h := WB_theorem1_from P η (tagD D αtop seq) hη hM (tag_linear D αtop seq hlin) htail hF0
    hm0 ⟨L, fun n => tag_bdd D αtop hL _⟩ (fun n => tag_slope hslope _)
  have h' : Tendsto (fun n => hSeq D seq (n + (K + 1))) atTop (𝓝 0) := by
    rw [← tag_hSeq D αtop seq]; exact h
  exact (tendsto_add_atTop_iff_nat (K + 1)).mp h'

/-! ## WB05 Theorem 2 end to end for SOC-enabled runs

`v021S_theorem2` is stated on the ORIGINAL run only (tagD condition 2). Its proof builds a
`CriticalityRun` on SELECTIVELY time-tagged criticality data (`tagC`, private): only the indices
`k` at which the committed point passes the filter test, (19) and (20) at `α = 1` with the filter
unchanged (`RepS`, private; every f-type SOC accept is one) have their trial at `α = 1` replaced by
the committed point, and they are classified `fStep` at `Δ = 1 = r⁰` (IL6 vacuous there). An
h-type SOC accept is classified `restore` with `α_min := 1`. Every hypothesis of `wb_theorem2`
re-established on the tagged data is its own private lemma (`tagC_*`). -/

/-- An all-`none` run does not read its exception relation. -/
theorem lrunS_none_excOK {r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} {seq : ℕ → FSt X}
    (h : LRunS P η D r αtop αmin S ExcOK (fun _ => none) seq)
    (ExcOK' : Exc → FSt X → FSt X → Prop) :
    LRunS P η D r αtop αmin S ExcOK' (fun _ => none) seq := by
  intro k
  have hk : CommitS P η D r αtop αmin S ExcOK none (seq k) (seq (k + 1)) := h k
  show CommitS P η D r αtop αmin S ExcOK' none (seq k) (seq (k + 1))
  generalize seq k = st at hk ⊢
  generalize seq (k + 1) = st' at hk ⊢
  cases hk with
  | ladderF _ j hmin hfirst hf => exact .ladderF _ j hmin hfirst hf
  | ladderH _ j hmin hfirst hh => exact .ladderH _ j hmin hfirst hh
  | restore _ y hθ hrej hm hp => exact .restore _ y hθ hrej hm hp
  | socF _ p hrej0 hreach hm hsw harm hev => exact .socF _ p hrej0 hreach hm hsw harm hev
  | socH _ p hrej0 hreach hm hns hp hev => exact .socH _ p hrej0 hreach hm hns hp hev

/-- The re-tagged indices: the committed point passes the filter test, (19) and (20) at `α = 1`,
and the filter is unchanged. PROOF DEVICE. -/
private def RepS (seq : ℕ → FSt X) (k : ℕ) : Prop :=
  (seq (k + 1)).s = (seq k).s ∧ (D.meas (seq (k + 1)).x).pair ∉ (seq k).s ∧
    P.switching (curM D (seq k)) (D.model (seq k).x 1) 1 ∧
    armijo η (curM D (seq k)) (D.meas (seq (k + 1)).x) (D.model (seq k).x 1)

open Classical in
/-- Selectively time-tagged criticality data: at a `RepS` index the trial at `α = 1` is the
committed point. PROOF DEVICE. -/
private noncomputable def tagC (Dc : CritData X) (seq : ℕ → FSt X) : CritData (ℕ × X) where
  meas z := Dc.meas z.2
  trial z α := (z.1 + 1, if α = 1 ∧ RepS P η Dc.toLS seq z.1 then (seq (z.1 + 1)).x
    else Dc.trial z.2 α)
  pred z α := Dc.pred z.2 α
  crit z := Dc.crit z.2
  crit_nonneg z := Dc.crit_nonneg z.2

open Classical in
private theorem tagC_trial_eq (Dc : CritData X) (seq : ℕ → FSt X) (k : ℕ) (α : ℝ) :
    (tagC P η Dc seq).toLS.trial (tagSeq seq k).x α =
      (k + 1, if α = 1 ∧ RepS P η Dc.toLS seq k then (seq (k + 1)).x
        else Dc.toLS.trial (seq k).x α) := rfl

private theorem tagC_trial_rep (Dc : CritData X) (seq : ℕ → FSt X) {k : ℕ}
    (h : RepS P η Dc.toLS seq k) :
    (tagC P η Dc seq).toLS.trial (tagSeq seq k).x 1 = (tagSeq seq (k + 1)).x := by
  rw [tagC_trial_eq, ite_eq_left_of_eq_true _ _ (eq_true ⟨rfl, h⟩)]; rfl

private theorem tagC_trial_nrep (Dc : CritData X) (seq : ℕ → FSt X) {k : ℕ} {α : ℝ}
    (hn : ¬ (α = 1 ∧ RepS P η Dc.toLS seq k)) :
    (tagC P η Dc seq).toLS.trial (tagSeq seq k).x α = (k + 1, Dc.toLS.trial (seq k).x α) := by
  rw [tagC_trial_eq, ite_eq_right_of_eq_false _ _ (eq_false hn)]

private theorem tagC_trialM_nrep (Dc : CritData X) (seq : ℕ → FSt X) {k : ℕ} {α : ℝ}
    (hn : ¬ (α = 1 ∧ RepS P η Dc.toLS seq k)) :
    trialM (tagC P η Dc seq).toLS (tagSeq seq k) α = trialM Dc.toLS (seq k) α := by
  show Dc.toLS.meas ((tagC P η Dc seq).toLS.trial (tagSeq seq k).x α).2 = _
  rw [tagC_trial_nrep P η Dc seq hn]; rfl

/-- Acceptance at a step whose trial is not re-tagged is the original acceptance (IL6/IL6R
transfer). -/
private theorem tagC_acceptable_iff (Dc : CritData X) (seq : ℕ → FSt X) {k : ℕ} {α : ℝ}
    (hn : ¬ (α = 1 ∧ RepS P η Dc.toLS seq k)) :
    Acceptable (P.strategy P.openRegion) η (tagC P η Dc seq).toLS (tagSeq seq k) α ↔
      Acceptable (P.strategy P.openRegion) η Dc.toLS (seq k) α := by
  simp only [Acceptable, FStep, HStep, tagC_trialM_nrep P η Dc seq hn]
  exact Iff.rfl

/-- `f_coh` at a re-tagged index: an f-type step at `Δ = 1`. -/
private theorem tagC_fcoh_rep (Dc : CritData X) (seq : ℕ → FSt X) {k : ℕ}
    (h : RepS P η Dc.toLS seq k) :
    FStep (P.strategy P.openRegion) η (tagC P η Dc seq).toLS (tagSeq seq k) 1 ∧
      tagSeq seq (k + 1) =
        ⟨(tagC P η Dc seq).toLS.trial (tagSeq seq k).x 1, (tagSeq seq k).s⟩ := by
  have ht := tagC_trial_rep P η Dc seq h
  refine ⟨⟨?_, h.2.2.1, ?_⟩, ?_⟩
  · show (Dc.meas ((tagC P η Dc seq).toLS.trial (tagSeq seq k).x 1).2).pair ∉ (seq k).s
    rw [ht]; exact h.2.1
  · show (Dc.meas ((tagC P η Dc seq).toLS.trial (tagSeq seq k).x 1).2).φ ≤ _
    rw [ht]; exact h.2.2.2
  · rw [ht]; simp [tagSeq, h.1]

/-- `f_coh` at a step that is not re-tagged, from the original f-step. -/
private theorem tagC_fcoh (Dc : CritData X) (seq : ℕ → FSt X) {k : ℕ} {α : ℝ}
    (hn : ¬ (α = 1 ∧ RepS P η Dc.toLS seq k))
    (hf : FStep (P.strategy P.openRegion) η Dc.toLS (seq k) α)
    (he : seq (k + 1) = ⟨Dc.toLS.trial (seq k).x α, (seq k).s⟩) :
    FStep (P.strategy P.openRegion) η (tagC P η Dc seq).toLS (tagSeq seq k) α ∧
      tagSeq seq (k + 1) =
        ⟨(tagC P η Dc seq).toLS.trial (tagSeq seq k).x α, (tagSeq seq k).s⟩ := by
  refine ⟨?_, ?_⟩
  · simp only [FStep, tagC_trialM_nrep P η Dc seq hn]; exact hf
  · rw [tagC_trial_nrep P η Dc seq hn]; simp only [tagSeq, he]

/-- `h_coh` at a step that is not re-tagged, from the original h-step. -/
private theorem tagC_hcoh (Dc : CritData X) (seq : ℕ → FSt X) {k : ℕ} {α : ℝ}
    (hn : ¬ (α = 1 ∧ RepS P η Dc.toLS seq k))
    (hh : HStep (P.strategy P.openRegion) Dc.toLS (seq k) α)
    (he : seq (k + 1) = ⟨Dc.toLS.trial (seq k).x α,
      (seq k).s ∪ P.openRegion (curM Dc.toLS (seq k))⟩) :
    HStep (P.strategy P.openRegion) (tagC P η Dc seq).toLS (tagSeq seq k) α ∧
      tagSeq seq (k + 1) =
        ⟨(tagC P η Dc seq).toLS.trial (tagSeq seq k).x α,
          (P.strategy P.openRegion).hUpdate (tagSeq seq k).s
            (curM (tagC P η Dc seq).toLS (tagSeq seq k))
            (trialM (tagC P η Dc seq).toLS (tagSeq seq k) α)⟩ := by
  refine ⟨?_, ?_⟩
  · simp only [HStep, tagC_trialM_nrep P η Dc seq hn]; exact hh
  · rw [tagC_trial_nrep P η Dc seq hn]; simp only [tagSeq, he]; rfl

/-- `r_coh`: an oracle point (a restoration exit or an h-type SOC point), tagged `k + 1`. -/
private theorem tagC_rcoh (Dc : CritData X) (seq : ℕ → FSt X) {k : ℕ} {y : X}
    (hθ : 0 < (curM Dc.toLS (seq k)).θ) (hm : (Dc.toLS.meas y).pair ∉ (seq k).s)
    (hp : P.suffRed (curM Dc.toLS (seq k)) (Dc.toLS.meas y))
    (he : seq (k + 1) = ⟨y, (seq k).s ∪ P.openRegion (curM Dc.toLS (seq k))⟩) :
    ∃ y', 0 < (curM (tagC P η Dc seq).toLS (tagSeq seq k)).θ ∧
      (P.strategy P.openRegion).member (tagSeq seq k).s ((tagC P η Dc seq).toLS.meas y') ∧
      (P.strategy P.openRegion).hProgress (tagSeq seq k).s
        (curM (tagC P η Dc seq).toLS (tagSeq seq k)) ((tagC P η Dc seq).toLS.meas y') ∧
      tagSeq seq (k + 1) = ⟨y', (P.strategy P.openRegion).hUpdate (tagSeq seq k).s
        (curM (tagC P η Dc seq).toLS (tagSeq seq k)) ((tagC P η Dc seq).toLS.meas y')⟩ :=
  ⟨(k + 1, y), hθ, hm, hp, by simp only [tagSeq, he]; rfl⟩

/-- IL7θ re-established on the tagged data, with `Cθ' = max(Cθ, θ_max)`: at a re-tagged step
`α = 1` the committed point has `θ < θ_max` (`hT`). -/
private theorem tagC_IL7θ (Dc : CritData X) (seq : ℕ → FSt X) {Cθ : ℝ}
    (hIL7θ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM Dc.toLS (seq k) α).θ ≤ (1 - α) * (curM Dc.toLS (seq k)).θ + Cθ * α ^ 2)
    (hT : ∀ k, (curM Dc.toLS (seq (k + 1))).θ < P.θmax) :
    ∀ k α, 0 < α → α ≤ 1 →
      (trialM (tagC P η Dc seq).toLS (tagSeq seq k) α).θ ≤
        (1 - α) * (curM (tagC P η Dc seq).toLS (tagSeq seq k)).θ + max Cθ P.θmax * α ^ 2 := by
  intro k α hα hα1
  by_cases h : α = 1 ∧ RepS P η Dc.toLS seq k
  · obtain ⟨rfl, hr⟩ := h
    have ht := tagC_trial_rep P η Dc seq hr
    show (Dc.meas ((tagC P η Dc seq).toLS.trial (tagSeq seq k).x 1).2).θ ≤ _
    rw [ht]
    show (Dc.meas (seq (k + 1)).x).θ ≤ (1 - 1) * (curM Dc.toLS (seq k)).θ + max Cθ P.θmax * 1 ^ 2
    have h1 : (Dc.meas (seq (k + 1)).x).θ < P.θmax := hT k
    have h2 := le_max_right Cθ P.θmax
    simp only [sub_self, zero_mul, one_pow, mul_one, zero_add]
    linarith
  · rw [tagC_trialM_nrep P η Dc seq h]
    have h1 := hIL7θ k α hα hα1
    have : Cθ * α ^ 2 ≤ max Cθ P.θmax * α ^ 2 :=
      mul_le_mul_of_nonneg_right (le_max_left _ _) (sq_nonneg α)
    exact h1.trans (by show _ ≤ (1 - α) * (curM Dc.toLS (seq k)).θ + _; linarith)

/-- IL7φ re-established on the tagged data, with `Cφ' = Cφ + M`: at a re-tagged step `α = 1`,
Armijo (20) and `pred(1) = −s ≤ M` give the row. -/
private theorem tagC_IL7φ (Dc : CritData X) (seq : ℕ → FSt X) (hη0 : 0 < η) (hη1 : η < 1)
    {M : ℝ} {s : X → ℝ} (hlin : Dc.toLS.Linear s) (hslope : ∀ k, |s (seq k).x| ≤ M) {Cφ : ℝ}
    (hCφ : 0 < Cφ)
    (hIL7φ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM Dc.toLS (seq k) α).φ ≤
        (curM Dc.toLS (seq k)).φ - Dc.pred (seq k).x α + Cφ * α ^ 2) :
    ∀ k α, 0 < α → α ≤ 1 →
      (trialM (tagC P η Dc seq).toLS (tagSeq seq k) α).φ ≤
        (curM (tagC P η Dc seq).toLS (tagSeq seq k)).φ -
          (tagC P η Dc seq).pred (tagSeq seq k).x α + (Cφ + M) * α ^ 2 := by
  intro k α hα hα1
  by_cases h : α = 1 ∧ RepS P η Dc.toLS seq k
  · obtain ⟨rfl, hr⟩ := h
    have ht := tagC_trial_rep P η Dc seq hr
    show (Dc.meas ((tagC P η Dc seq).toLS.trial (tagSeq seq k).x 1).2).φ ≤
      (curM Dc.toLS (seq k)).φ - Dc.pred (seq k).x 1 + (Cφ + M) * 1 ^ 2
    rw [ht]
    have harm : (Dc.meas (seq (k + 1)).x).φ ≤
        (curM Dc.toLS (seq k)).φ + η * Dc.toLS.model (seq k).x 1 := hr.2.2.2
    have hm : Dc.toLS.model (seq k).x 1 = -Dc.pred (seq k).x 1 := rfl
    have hl := hlin (seq k).x 1
    have hsl := abs_le.mp (hslope k)
    rw [hm] at harm hl
    show (Dc.meas (seq (k + 1)).x).φ ≤ _
    nlinarith [mul_le_mul_of_nonneg_left (show Dc.pred (seq k).x 1 ≤ M by linarith)
      (show (0 : ℝ) ≤ 1 - η by linarith)]
  · rw [tagC_trialM_nrep P η Dc seq h]
    have h1 := hIL7φ k α hα hα1
    have hM : 0 ≤ M := (abs_nonneg _).trans (hslope k)
    have : Cφ * α ^ 2 ≤ (Cφ + M) * α ^ 2 :=
      mul_le_mul_of_nonneg_right (by linarith) (sq_nonneg α)
    show _ ≤ (curM Dc.toLS (seq k)).φ - Dc.pred (seq k).x α + _
    linarith

/-- IL2's `α_min` clause for an h-type SOC accept classified `restore` with `α_min := 1`:
¬(19) at `α = 1` and IL2's certificate `ε₂ ≤ pred(1)` give `ε₂^{s_φ} ≤ δθ^{s_θ}`. -/
private theorem il2_one_of_not_switching (Dc : CritData X) {x : X} {cur : Meas} {ε₂ : ℝ}
    (hε₂ : 0 < ε₂) (hcert : ε₂ * 1 ≤ Dc.pred x 1)
    (hns : ¬ P.switching cur (Dc.toLS.model x 1) 1) :
    (1 : ℝ) ≤ P.δ * cur.θ ^ P.sθ / ε₂ ^ P.sφ := by
  have hns' : ¬ P.switching cur (-Dc.pred x 1) 1 := hns
  rw [mul_one] at hcert
  have hpos : 0 < Dc.pred x 1 := lt_of_lt_of_le hε₂ hcert
  have hle : P.δ * cur.θ ^ P.sθ ≥ (Dc.pred x 1) ^ P.sφ := by
    by_contra hc
    push Not at hc
    refine hns' ⟨by linarith, ?_⟩
    rw [neg_neg, Real.one_rpow, mul_one]
    exact hc
  rw [le_div_iff₀ (Real.rpow_pos_of_pos hε₂ _), one_mul]
  exact (Real.rpow_le_rpow hε₂.le hcert (by linarith [P.hsφ])).trans hle

/-- The classification of one commit of the tagged run (proof-internal). -/
private theorem tagC_classify (Dc : CritData X) {r : ℝ} (hr0 : 0 < r) (hr1 : r < 1)
    {αmin : X → ℝ} {S : SocRule X} {ExcOK : Exc → FSt X → FSt X → Prop} {seq : ℕ → FSt X}
    (hrun : LRunS P η Dc.toLS r (fun _ => 1) αmin S ExcOK (fun _ => none) seq)
    (hL4 : ∀ k, (curM Dc.toLS (seq k)).θ = 0 →
      ∀ α, 0 < α → α ≤ 1 → Dc.toLS.model (seq k).x α < 0) (k : ℕ) :
    ∃ (kd : StepKind) (Δ αm : ℝ), 0 < Δ ∧
      (∃ j, Δ = r ^ j ∧ ∀ i < j, ¬ Acceptable (P.strategy P.openRegion) η
        (tagC P η Dc seq).toLS (tagSeq seq k) (r ^ i)) ∧
      (kd = .fStep → FStep (P.strategy P.openRegion) η (tagC P η Dc seq).toLS (tagSeq seq k) Δ ∧
        tagSeq seq (k + 1) = ⟨(tagC P η Dc seq).toLS.trial (tagSeq seq k).x Δ,
          (tagSeq seq k).s⟩) ∧
      (kd = .hStep → HStep (P.strategy P.openRegion) (tagC P η Dc seq).toLS (tagSeq seq k) Δ ∧
        tagSeq seq (k + 1) = ⟨(tagC P η Dc seq).toLS.trial (tagSeq seq k).x Δ,
          (P.strategy P.openRegion).hUpdate (tagSeq seq k).s
            (curM (tagC P η Dc seq).toLS (tagSeq seq k))
            (trialM (tagC P η Dc seq).toLS (tagSeq seq k) Δ)⟩) ∧
      (kd = .restore →
        (∃ y, 0 < (curM (tagC P η Dc seq).toLS (tagSeq seq k)).θ ∧
          (P.strategy P.openRegion).member (tagSeq seq k).s ((tagC P η Dc seq).toLS.meas y) ∧
          (P.strategy P.openRegion).hProgress (tagSeq seq k).s
            (curM (tagC P η Dc seq).toLS (tagSeq seq k)) ((tagC P η Dc seq).toLS.meas y) ∧
          tagSeq seq (k + 1) = ⟨y, (P.strategy P.openRegion).hUpdate (tagSeq seq k).s
            (curM (tagC P η Dc seq).toLS (tagSeq seq k)) ((tagC P η Dc seq).toLS.meas y)⟩) ∧
        ∀ j : ℕ, αm ≤ r ^ j → ¬ Acceptable (P.strategy P.openRegion) η
          (tagC P η Dc seq).toLS (tagSeq seq k) (r ^ j)) ∧
      (αm = αmin (seq k).x ∨
        (αm = 1 ∧ ¬ P.switching (curM Dc.toLS (seq k)) (Dc.toLS.model (seq k).x 1) 1)) := by
  by_cases hrep : RepS P η Dc.toLS seq k
  · obtain ⟨hf, he⟩ := tagC_fcoh_rep P η Dc seq hrep
    exact ⟨.fStep, 1, αmin (seq k).x, one_pos, ⟨0, (pow_zero r).symm, fun i hi => absurd hi
      (Nat.not_lt_zero i)⟩, fun _ => ⟨hf, he⟩, (fun h => by cases h), (fun h => by cases h),
      Or.inl rfl⟩
  have hn : ∀ α : ℝ, ¬ (α = 1 ∧ RepS P η Dc.toLS seq k) := fun _ h => hrep h.2
  have hacc := fun α => tagC_acceptable_iff P η Dc seq (k := k) (hn α)
  have hk : CommitS P η Dc.toLS r (fun _ => 1) αmin S ExcOK none (seq k) (seq (k + 1)) := hrun k
  rcases commitS_none_cases P η Dc.toLS hk with hc | ⟨p, -, -, hm, hsw, harm, he⟩ |
      ⟨p, hrej0, -, hm, hns, hp, he⟩
  · rcases commit_none_cases P η Dc.toLS hc with ⟨j, hfirst, hf, he⟩ | ⟨j, hfirst, hh, he⟩ |
        ⟨y, hθ, hrej, hm, hp, he⟩
    · simp only [one_mul] at hfirst hf he
      exact ⟨.fStep, r ^ j, αmin (seq k).x, pow_pos hr0 j,
        ⟨j, rfl, fun i hi => (hacc _).not.mpr (hfirst i hi)⟩,
        fun _ => tagC_fcoh P η Dc seq (hn _) hf he, (fun h => by cases h), (fun h => by cases h),
        Or.inl rfl⟩
    · simp only [one_mul] at hfirst hh he
      exact ⟨.hStep, r ^ j, αmin (seq k).x, pow_pos hr0 j,
        ⟨j, rfl, fun i hi => (hacc _).not.mpr (hfirst i hi)⟩, (fun h => by cases h),
        fun _ => tagC_hcoh P η Dc seq (hn _) hh he, (fun h => by cases h), Or.inl rfl⟩
    · simp only [one_mul] at hrej
      exact ⟨.restore, 1, αmin (seq k).x, one_pos,
        ⟨0, (pow_zero r).symm, fun i hi => absurd hi (Nat.not_lt_zero i)⟩,
        (fun h => by cases h), (fun h => by cases h),
        fun _ => ⟨tagC_rcoh P η Dc seq hθ hm hp he,
          fun j hj => (hacc _).not.mpr (hrej j (Or.inr hj))⟩, Or.inl rfl⟩
  · exact absurd ⟨by rw [he], by rw [he]; exact hm, hsw, by rw [he]; exact harm⟩ hrep
  · have hθ : 0 < (curM Dc.toLS (seq k)).θ := by
      rcases (curM Dc.toLS (seq k)).θ_nonneg.lt_or_eq with hpos | h0
      · exact hpos
      · exact absurd (switching_at_feasible P h0.symm (hL4 k h0.symm 1 one_pos le_rfl) one_pos)
          hns
    exact ⟨.restore, 1, 1, one_pos,
      ⟨0, (pow_zero r).symm, fun i hi => absurd hi (Nat.not_lt_zero i)⟩,
      (fun h => by cases h), (fun h => by cases h),
      fun _ => ⟨tagC_rcoh P η Dc seq hθ hm hp he, fun j hj => by
        have hj0 : j = 0 := by
          by_contra hne
          exact absurd hj (not_le.mpr (pow_lt_one₀ hr0.le hr1 hne))
        subst hj0
        rw [pow_zero]
        exact (hacc 1).not.mpr hrej0⟩,
      Or.inr ⟨rfl, hns⟩⟩

/-- **WB05 Theorem 2 end to end for all-`none` SOC-enabled runs at `αtop ≡ 1`** ((51a) `θ → 0`
and (51b) `liminf χ = 0`), stated on the ORIGINAL run. The hypotheses are exactly
`wb_theorem2`'s IL1, IL2, IL3, IL4, IL7θ and IL7φ, read on the ORDINARY trials of `seq`; IL6 and
IL6R are discharged by construction (an SOC accept is charged to the first rung `j = 0`), so they
are not hypotheses, and the corrected points need no IL7 row. **No new hypothesis.** Proof: a
`CriticalityRun` on selectively tagged data (section header): an f-type SOC accept is an f-step at
`Δ = 1`, an h-type SOC accept a restoration with `α_min := 1` (its `θ > 0` from ¬(19) at `1` and
IL4, its IL6R from `hrej0`, its IL2 `α_min` clause from ¬(19) at `1` and IL2's certificate), and IL7
holds at the re-tagged steps with `Cθ' = max(Cθ, θ_max)` (`v021S_T1`) and `Cφ' = Cφ + M` (Armijo
and `pred(1) = −s ≤ M`); then `wb_theorem2` applies verbatim. A **conditional schema**, as
`wb_theorem2` (the IL rows are hypotheses about the run's data; several are not code-assertable).
Stated at `αtop ≡ 1` (`α/α_max` units), for the reason recorded at `v021_criticality_run`. Scope
F9 (one μ-phase); IL7θ vs `δ_c > 0` disclosed as in `wb_theorem2`. The A-5.5 gate, the `κ_soc`
test, the filter test on the corrected point and (19)/(20) at `α_{k,0}` are exact here and
toleranced in the code (rule 7). -/
theorem v021S_theorem2 (Dc : CritData X) (hη0 : 0 < η) (hη1 : η < 1) {r : ℝ} (hr0 : 0 < r)
    (hr1 : r < 1) {αmin : X → ℝ} {S : SocRule X} {ExcOK : Exc → FSt X → FSt X → Prop}
    {seq : ℕ → FSt X}
    (hrun : LRunS P η Dc.toLS r (fun _ => 1) αmin S ExcOK (fun _ => none) seq)
    (h0 : FilterInit P Dc.toLS (seq 0))
    {L : ℝ} (hL1 : ∀ k, L ≤ (curM Dc.toLS (seq k)).φ)
    {M : ℝ} (hM : 0 < M) {s : X → ℝ} (hlin : Dc.toLS.Linear s)
    (hslope : ∀ k, |s (seq k).x| ≤ M)
    (hL4 : ∀ k, (curM Dc.toLS (seq k)).θ = 0 →
      ∀ α, 0 < α → α ≤ 1 → Dc.toLS.model (seq k).x α < 0)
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
  set T := tagC P η Dc seq with hT
  have hT1 : ∀ k, (curM Dc.toLS (seq (k + 1))).θ < P.θmax := fun k =>
    ((v021S_T1 P η Dc.toLS hr0 (fun _ => one_pos) (fun _ _ _ h => h.elim)
      (lrunS_none_excOK P η Dc.toLS hrun (fun _ _ _ => False)) h0 k).2.2 rfl).2
  choose kd Δ αm hΔ hIL6 hf hh hr hαm using
    tagC_classify P η Dc hr0 hr1 hrun hL4
  let R : CriticalityRun (P.strategy P.openRegion) η T :=
    ⟨tagSeq seq, kd, Δ, hΔ, fun k hk => hf k hk, fun k hk => hh k hk, fun k hk => (hr k hk).1⟩
  have hIL2' : ∀ ε, 0 < ε → ∃ ε₁ ε₂, 0 < ε₁ ∧ 0 < ε₂ ∧
      (∀ k α, ε ≤ T.crit (R.seq k).x → (curM T.toLS (R.seq k)).θ ≤ ε₁ →
        0 < α → α ≤ 1 → ε₂ * α ≤ T.pred (R.seq k).x α) ∧
      (∀ k, ε ≤ T.crit (R.seq k).x → (curM T.toLS (R.seq k)).θ ≤ ε₁ →
        αm k ≤ P.δ * (curM T.toLS (R.seq k)).θ ^ P.sθ / ε₂ ^ P.sφ) := by
    intro ε hε
    obtain ⟨ε₁, ε₂, h1, h2, hcert, hbnd⟩ := hIL2 ε hε
    refine ⟨ε₁, ε₂, h1, h2, hcert, fun k hc hθ => ?_⟩
    rcases hαm k with he | ⟨he, hns⟩
    · rw [he]; exact hbnd k hc hθ
    · rw [he]
      exact il2_one_of_not_switching P Dc h2 (hcert k 1 hc hθ one_pos le_rfl) hns
  have hres := FilterCriticality.wb_theorem2 P T hη0 hη1 R h0 hL1 hM
    (s := fun z => s z.2) (fun z α => hlin z.2 α) hslope hL4 hIL2'
    (lt_max_of_lt_left hCθ) (by linarith : 0 < Cφ + M)
    (tagC_IL7θ P η Dc seq hIL7θ hT1)
    (tagC_IL7φ P η Dc seq hη0 hη1 hlin hslope hCφ hIL7φ) hr0 hr1 hIL6
    (fun k hk => (hr k hk).2)
  exact hres

/-- **WB05 Theorem 2's (51b) for an all-`none` SOC-enabled run from its run facts** (repair
round 2, 2026-12-17). `v021S_theorem2`'s liminf with `FilterInit` replaced by what its proof reads
of it — `θ → 0` (`hθ0`), admissibility, up-closure, `F_0 ⊆` and a positive θ-margin at every index
(`hadm`, `hup`, `hF0`, `hmargin`) — so that it applies to a run that starts at a LATER state of an
enclosing run (the tail of an `A7.CommitA7` run once the θ_min gate stays open,
`A7.v021A_theorem2`). Same proof as `v021S_theorem2` (the selectively tagged `CriticalityRun`), with
`FilterCriticality.wb_theorem2_of` in place of `wb_theorem2`. A **conditional schema**; scope as
`v021S_theorem2`. Exact reals (rule 7). -/
theorem v021S_liminf_of (Dc : CritData X) (hη0 : 0 < η) (hη1 : η < 1) {r : ℝ} (hr0 : 0 < r)
    (hr1 : r < 1) {αmin : X → ℝ} {S : SocRule X} {ExcOK : Exc → FSt X → FSt X → Prop}
    {seq : ℕ → FSt X}
    (hrun : LRunS P η Dc.toLS r (fun _ => 1) αmin S ExcOK (fun _ => none) seq)
    (hθ0 : Tendsto (hSeq Dc.toLS seq) atTop (𝓝 0))
    (hadm : ∀ k, (curM Dc.toLS (seq k)).pair ∉ (seq k).s)
    (hup : ∀ k, FilterParams.UpClosed (seq k).s) (hF0 : ∀ k, P.F0 ⊆ (seq k).s)
    (hmargin : ∀ k, ∃ τ, 0 < τ ∧ ∀ m : Meas, m.θ < τ → m.pair ∉ (seq k).s)
    {L : ℝ} (hL1 : ∀ k, L ≤ (curM Dc.toLS (seq k)).φ)
    {M : ℝ} (hM : 0 < M) {s : X → ℝ} (hlin : Dc.toLS.Linear s)
    (hslope : ∀ k, |s (seq k).x| ≤ M)
    (hL4 : ∀ k, (curM Dc.toLS (seq k)).θ = 0 →
      ∀ α, 0 < α → α ≤ 1 → Dc.toLS.model (seq k).x α < 0)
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
    Filter.liminf (fun k => Dc.crit (seq k).x) atTop = 0 := by
  set T := tagC P η Dc seq with hT
  have hT1 : ∀ k, (curM Dc.toLS (seq (k + 1))).θ < P.θmax := fun k => by
    by_contra hc
    exact hadm (k + 1) (hF0 (k + 1) (not_lt.mp hc))
  choose kd Δ αm hΔ hIL6 hf hh hr hαm using
    tagC_classify P η Dc hr0 hr1 hrun hL4
  let R : CriticalityRun (P.strategy P.openRegion) η T :=
    ⟨tagSeq seq, kd, Δ, hΔ, fun k hk => hf k hk, fun k hk => hh k hk, fun k hk => (hr k hk).1⟩
  have hIL2' : ∀ ε, 0 < ε → ∃ ε₁ ε₂, 0 < ε₁ ∧ 0 < ε₂ ∧
      (∀ k α, ε ≤ T.crit (R.seq k).x → (curM T.toLS (R.seq k)).θ ≤ ε₁ →
        0 < α → α ≤ 1 → ε₂ * α ≤ T.pred (R.seq k).x α) ∧
      (∀ k, ε ≤ T.crit (R.seq k).x → (curM T.toLS (R.seq k)).θ ≤ ε₁ →
        αm k ≤ P.δ * (curM T.toLS (R.seq k)).θ ^ P.sθ / ε₂ ^ P.sφ) := by
    intro ε hε
    obtain ⟨ε₁, ε₂, h1, h2, hcert, hbnd⟩ := hIL2 ε hε
    refine ⟨ε₁, ε₂, h1, h2, hcert, fun k hc hθ => ?_⟩
    rcases hαm k with he | ⟨he, hns⟩
    · rw [he]; exact hbnd k hc hθ
    · rw [he]
      exact il2_one_of_not_switching P Dc h2 (hcert k 1 hc hθ one_pos le_rfl) hns
  have hres := FilterCriticality.wb_theorem2_of P T hη0 hη1 R hθ0 hadm hup hmargin hL1
    (s := fun z => s z.2) (fun z α => hlin z.2 α) hIL2'
    (lt_max_of_lt_left hCθ) (by linarith : 0 < Cφ + M)
    (tagC_IL7θ P η Dc seq hIL7θ hT1)
    (tagC_IL7φ P η Dc seq hη0 hη1 hlin hslope hCφ hIL7φ) hr0 hr1 hIL6
    (fun k hk => (hr k hk).2)
  exact hres

/-- **RULE-LEVEL: why A-7 is read at `α_{k,0}`.** Under the LITERAL reading of A-7 after an SOC
accept ((19) and (20) "for `α_k`", with `α_k := α_k^soc` from A-6), a Case-I accept (switching
and Armijo at `α_{k,0} = α0`) can be followed by a filter augmentation, because (19) can fail at
the smaller `α_k^soc = αs`; and Armijo does not imply (18), so the accepted point `t` can lie in
the added open region. Then T1 (i) fails at `x_{k+1}`. Arithmetic only: `t` is abstract, not
derived from WB06 (24)–(28). The constructors encode the reading at `α_{k,0}` (decided 2026-12-16;
stated to be what hven does). Exact reals (rule 7). -/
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

/-! ## Consistency witness (PROCESS rule 5)

A concrete SOC-enabled run (RULE-LEVEL: data for the abstract rule, not a solver run). It reuses
`IpmV021Consistency.cmP` (`γ_θ = γ_φ = 1/2`, `δ = 1`, `s_θ = 2`, `s_φ = 1`, `θ_max = 10`) with
`η = 1/2`, `r = 1/2`, `αtop ≡ 1`, `α_min` = W&B05 (18) with `γ_α = 1/2`, and
`S = ⟨pmax = 1, κ_soc = 1/2, pt n _ = n + 1⟩`. Points are `X = ℕ` with `(θ, φ, slope)`: point
`0` is `(1, 0, −1/2)`, point `1` is `(1/4, 0, −1)`, point `n + 2` is `(2^{−(n+3)}, −1, 0)`.
Trials are stationary at points `0` and `1`, and `n ↦ n + 1` for `n ≥ 2`. The run:
* commit `0` is an h-type SOC accept: the first trial fails (8), the SOC gate holds with
  equality, ¬(19) (`1 < 1/2` fails), the corrected point `1` passes (8a) (`1/4 ≤ 1/2`) and the
  filter gains `{θ > 1/2, φ > −1/2}`;
* commit `1` is an f-type SOC accept: (19) holds (`1/16 < 1`), the first trial fails Armijo
  (`0 > −1/2`), the corrected point `2` = `(1/8, −1)` passes the filter test and Armijo
  (`−1 ≤ −1/2`), and the filter is unchanged (A-7 read at `α_{k,0}`: (19) and (20) hold there);
* then first-rung h-type ladder commits forever (θ halves, `φ = −1`).
Every SOC trial satisfies the MAIN rule `SocReached` (with `pmax = 1` its continuation clause is
vacuous). -/

open Consistency

/-- Measures of the witness. -/
noncomputable def scMeas : ℕ → Meas
  | 0 => ⟨1, 0, by norm_num⟩
  | 1 => ⟨1 / 4, 0, by norm_num⟩
  | n + 2 => ⟨(1 / 2) ^ (n + 3), -1, by positivity⟩

/-- Model slopes of the witness. -/
noncomputable def scSlope : ℕ → ℝ
  | 0 => -1 / 2
  | 1 => -1
  | _ => 0

/-- The witness data: stationary trials at `0` and `1`, `n ↦ n + 1` beyond. -/
noncomputable def scD : LSData ℕ :=
  LSData.ofSlope scMeas (fun n _ => if n ≤ 1 then n else n + 1) scSlope

/-- The SOC rule of the witness: one correction, `κ_soc = 1/2`, corrected point `n + 1`. -/
noncomputable def scS : SocRule ℕ := ⟨1, 1 / 2, fun n _ => n + 1, fun _ => True⟩

/-- `α_min` of the witness: W&B05 (18), `γ_α = 1/2`. -/
noncomputable def scαmin (n : ℕ) : ℝ := cmP.alphaMin (1 / 2) (scMeas n).θ (scSlope n)

/-- The transition taken at commit `k`. -/
noncomputable def scNext : ℕ → FSt ℕ → FSt ℕ
  | 0, st => ⟨1, st.s ∪ cmP.openRegion (curM scD st)⟩
  | 1, st => ⟨2, st.s⟩
  | n + 2, st => ⟨n + 3, st.s ∪ cmP.openRegion (curM scD st)⟩

/-- The witness run. -/
noncomputable def scSeq : ℕ → FSt ℕ
  | 0 => ⟨0, cmP.F0⟩
  | k + 1 => scNext k (scSeq k)

theorem scSeq_x (k : ℕ) : (scSeq k).x = k := by
  cases k with
  | zero => rfl
  | succ k =>
    show (scNext k (scSeq k)).x = k + 1
    match k with
    | 0 => rfl
    | 1 => rfl
    | _ + 2 => rfl

theorem sc_curM (k : ℕ) : curM scD (scSeq k) = scMeas k := by
  simp [curM, scD, LSData.ofSlope, scSeq_x]

theorem cmP_switching_iff (cur : Meas) (m α : ℝ) :
    cmP.switching cur m α ↔ m < 0 ∧ cur.θ ^ 2 < -m := by
  simp [FilterParams.switching, cmP]

/-- The filter from commit `2` on lies strictly right of `θ = 2^{−(n+3)}`. -/
theorem scSeq_tail (n : ℕ) : ∀ p ∈ (scSeq (n + 2)).s, (1 / 2 : ℝ) ^ (n + 3) < p.1 := by
  induction n with
  | zero =>
    intro p hp
    have e : (scSeq 2).s = cmP.F0 ∪ cmP.openRegion (scMeas 0) := by
      show (scSeq 1).s = _
      show (scSeq 0).s ∪ cmP.openRegion (curM scD (scSeq 0)) = _
      rw [sc_curM]; rfl
    rw [e] at hp
    rcases hp with hp | hp
    · have h10 : (10 : ℝ) ≤ p.1 := hp
      norm_num; linarith
    · have h := hp.1
      simp [cmP, scMeas] at h
      norm_num; linarith
  | succ n ih =>
    intro p hp
    have e : (scSeq (n + 1 + 2)).s =
        (scSeq (n + 2)).s ∪ cmP.openRegion (scMeas (n + 2)) := by
      show (scSeq (n + 2)).s ∪ cmP.openRegion (curM scD (scSeq (n + 2))) = _
      rw [sc_curM]
    rw [e, cmP_openRegion] at hp
    rcases hp with hp | hp
    · have h1 := ih p hp
      have : (1 / 2 : ℝ) ^ (n + 1 + 3) < (1 / 2) ^ (n + 3) :=
        pow_lt_pow_right_of_lt_one₀ (by norm_num) (by norm_num) (by omega)
      linarith
    · simp only [scMeas, Set.mem_ofPred_eq] at hp
      have := hp.1
      rw [show n + 1 + 3 = (n + 3) + 1 by omega, pow_succ]
      linarith

theorem sc_reject0 : ¬ Acceptable (cmP.strategy cmP.openRegion) (1 / 2) scD (scSeq 0) 1 := by
  rintro (⟨-, hsw, -⟩ | ⟨-, -, hp⟩)
  · rw [show FilterParams.strategy cmP cmP.openRegion = cmP.strategy cmP.openRegion from rfl]
      at hsw
    have := ((cmP_switching_iff _ _ _).mp hsw).2
    simp [curM, scD, LSData.ofSlope, scMeas, scSlope, scSeq] at this
    norm_num at this
  · rcases hp with hp | hp <;>
      simp [trialM, curM, scD, LSData.ofSlope, scMeas, scSeq, cmP] at hp <;> norm_num at hp

theorem sc_reject1 : ¬ Acceptable (cmP.strategy cmP.openRegion) (1 / 2) scD (scSeq 1) 1 := by
  have hsw : cmP.switching (curM scD (scSeq 1)) (scD.model (scSeq 1).x 1) 1 := by
    rw [cmP_switching_iff, sc_curM, scSeq_x]
    simp [scD, LSData.ofSlope, scMeas, scSlope]; norm_num
  rintro (⟨-, -, harm⟩ | ⟨-, hns, -⟩)
  · simp only [armijo, trialM, curM, scSeq_x] at harm
    simp [scD, LSData.ofSlope, scMeas, scSlope] at harm
    norm_num at harm
  · exact hns hsw

/-- The witness is an SOC-enabled run, all commits unlabelled. -/
theorem sc_run :
    LRunS cmP (1 / 2) scD (1 / 2) (fun _ => 1) scαmin scS (fun _ _ _ => False)
      (fun _ => none) scSeq := by
  intro k
  match k with
  | 0 =>
    refine CommitS.socH (scSeq 0) 1 sc_reject0
      ⟨le_rfl, le_rfl, ⟨trivial, ?_⟩, fun q h1 h2 => by omega⟩ ?_ ?_ ?_ trivial
    · show (curM scD (scSeq 0)).θ ≤ (scD.meas (scD.trial (scSeq 0).x 1)).θ
      simp [curM, scD, LSData.ofSlope, scSeq]
    · simp [scD, LSData.ofSlope, scS, scMeas, scSeq, cmP_F0, Meas.pair]; norm_num
    · rw [cmP_switching_iff, sc_curM]
      simp [scD, LSData.ofSlope, scMeas, scSlope, scSeq]; norm_num
    · left; simp [curM, scD, LSData.ofSlope, scS, scMeas, scSeq, cmP]; norm_num
  | 1 =>
    refine CommitS.socF (scSeq 1) 1 sc_reject1
      ⟨le_rfl, le_rfl, ⟨trivial, ?_⟩, fun q h1 h2 => by omega⟩ ?_ ?_ ?_ trivial
    · show (curM scD (scSeq 1)).θ ≤ (scD.meas (scD.trial (scSeq 1).x 1)).θ
      rw [sc_curM, scSeq_x]; simp [scD, LSData.ofSlope]
    · rw [scSeq_x]
      show (scMeas 2).pair ∉ (scSeq 0).s ∪ cmP.openRegion (curM scD (scSeq 0))
      rw [sc_curM, cmP_openRegion]
      simp [scMeas, Meas.pair, scSeq, cmP_F0]; norm_num
    · rw [cmP_switching_iff, sc_curM, scSeq_x]
      simp [scD, LSData.ofSlope, scMeas, scSlope]; norm_num
    · simp only [armijo, sc_curM, scSeq_x]
      simp [scD, LSData.ofSlope, scS, scMeas, scSlope]; norm_num
  | n + 2 =>
    have hx := scSeq_x (n + 2)
    have e : scSeq (n + 2 + 1) =
        ⟨scD.trial (scSeq (n + 2)).x ((fun _ => (1 : ℝ)) (scSeq (n + 2)).x * (1 / 2) ^ 0),
          (scSeq (n + 2)).s ∪ cmP.openRegion (curM scD (scSeq (n + 2)))⟩ := by
      show scNext (n + 2) (scSeq (n + 2)) = _
      simp [scNext, scD, LSData.ofSlope, hx]
    rw [e]
    refine CommitS.ladderH (scSeq (n + 2)) 0 (Or.inl rfl)
      (fun i hi => absurd hi (Nat.not_lt_zero i)) ⟨?_, ?_, ?_⟩
    · intro hin
      have h1 := scSeq_tail n _ hin
      simp [trialM, scD, LSData.ofSlope, hx, scMeas, Meas.pair] at h1
      have : (2 : ℝ) ^ (n + 3) < 2 ^ (n + 1 + 3) := pow_lt_pow_right₀ (by norm_num) (by omega)
      rw [inv_lt_inv₀ (by positivity) (by positivity)] at h1
      linarith
    · show ¬ cmP.switching _ _ _
      rw [cmP_switching_iff]
      simp [scD, LSData.ofSlope, hx, scSlope]
    · left
      show (scD.meas (scD.trial (scSeq (n + 2)).x _)).θ ≤ (1 - cmP.γθ) * (curM scD (scSeq (n + 2))).θ
      rw [sc_curM]
      simp [scD, LSData.ofSlope, hx, scMeas, cmP]
      rw [show n + 1 + 3 = (n + 3) + 1 by omega, pow_succ]
      ring_nf; rfl

theorem sc_theta_pos (k : ℕ) : 0 < (curM scD (scSeq k)).θ := by
  rw [sc_curM]
  match k with
  | 0 => simp [scMeas]
  | 1 => simp [scMeas]
  | n + 2 => simp only [scMeas]; positivity

/-- **Consistency model (rule 5) for SOC accepts: every hypothesis is satisfiable at once.** The
run (`LRunS`), `FilterInit`, `ShapeOK` (no exceptions), IL3 linearity and bounded slope (`M = 1`),
IL1 (`φ ≥ −1`), IL4 (vacuous: `θ > 0` throughout); commit `0` is an h-type SOC accept and commit
`1` an f-type SOC accept (`soc_consistent_active` records that the MAIN `SocReached` holds at both
and that (19) and Armijo are active at commit `1`). RULE-LEVEL; exact reals (rule 7). -/
theorem soc_consistent :
    LRunS cmP (1 / 2) scD (1 / 2) (fun _ => 1) scαmin scS (fun _ _ _ => False)
      (fun _ => none) scSeq ∧
    FilterInit cmP scD (scSeq 0) ∧ ShapeOK (X := ℕ) cmP (fun _ _ _ => False) ∧
    scD.Linear scSlope ∧ (∀ k, |scSlope (scSeq k).x| ≤ 1) ∧
    (∀ k, -1 ≤ (curM scD (scSeq k)).φ) ∧
    (∀ k, (curM scD (scSeq k)).θ = 0 → ∀ α, 0 < α → scD.model (scSeq k).x α < 0) ∧
    -- commit 0 is an h-type SOC accept, commit 1 an f-type SOC accept
    (¬ Acceptable (cmP.strategy cmP.openRegion) (1 / 2) scD (scSeq 0) 1 ∧
      (scSeq 1).x = scS.pt (scSeq 0).x 1 ∧
      ¬ cmP.switching (curM scD (scSeq 0)) (scD.model (scSeq 0).x 1) 1 ∧
      (scSeq 1).s = (scSeq 0).s ∪ cmP.openRegion (curM scD (scSeq 0))) ∧
    (¬ Acceptable (cmP.strategy cmP.openRegion) (1 / 2) scD (scSeq 1) 1 ∧
      (scSeq 2).x = scS.pt (scSeq 1).x 1 ∧
      cmP.switching (curM scD (scSeq 1)) (scD.model (scSeq 1).x 1) 1 ∧
      (scSeq 2).s = (scSeq 1).s) := by
  refine ⟨sc_run, ⟨rfl, ?_⟩, fun _ _ _ h => h.elim, LSData.ofSlope_linear _ _ _, fun k => ?_,
    fun k => ?_, fun k hk => absurd hk (sc_theta_pos k).ne', ⟨sc_reject0, rfl, ?_, rfl⟩,
    ⟨sc_reject1, rfl, ?_, rfl⟩⟩
  · simp [curM, scD, LSData.ofSlope, scMeas, scSeq, cmP]
  · rw [scSeq_x]
    match k with
    | 0 => simp [scSlope]; norm_num
    | 1 => simp [scSlope]
    | _ + 2 => simp [scSlope]
  · rw [sc_curM]
    match k with
    | 0 => simp [scMeas]
    | 1 => simp [scMeas]
    | _ + 2 => simp [scMeas]
  · rw [cmP_switching_iff, sc_curM]
    simp [scD, LSData.ofSlope, scMeas, scSlope, scSeq]; norm_num
  · rw [cmP_switching_iff, sc_curM, scSeq_x]
    simp [scD, LSData.ofSlope, scMeas, scSlope]; norm_num

/-- **The SOC accepts of the witness are genuine.** Both satisfy the MAIN rule `SocReached`
(trial `p = 1`); at commit `1` Armijo FAILS at the first trial and HOLDS at the corrected point,
both read on the original model at `α_{k,0} = 1`, and (19) holds there: the f-branch is not
degenerate. RULE-LEVEL; exact reals (rule 7). -/
theorem soc_consistent_active :
    SocReached cmP (1 / 2) scD (fun _ => 1) scS (scSeq 0) 1 ∧
      SocReached cmP (1 / 2) scD (fun _ => 1) scS (scSeq 1) 1 ∧
      ¬ armijo (1 / 2) (curM scD (scSeq 1)) (trialM scD (scSeq 1) 1) (scD.model (scSeq 1).x 1) ∧
      armijo (1 / 2) (curM scD (scSeq 1)) (scD.meas (scSeq 2).x) (scD.model (scSeq 1).x 1) := by
  refine ⟨⟨le_rfl, le_rfl, ⟨trivial, ?_⟩, fun q h1 h2 => by omega⟩,
    ⟨le_rfl, le_rfl, ⟨trivial, ?_⟩, fun q h1 h2 => by omega⟩, ?_, ?_⟩
  · show (curM scD (scSeq 0)).θ ≤ (scD.meas (scD.trial (scSeq 0).x 1)).θ
    simp [curM, scD, LSData.ofSlope, scSeq]
  · show (curM scD (scSeq 1)).θ ≤ (scD.meas (scD.trial (scSeq 1).x 1)).θ
    rw [sc_curM, scSeq_x]; simp [scD, LSData.ofSlope]
  · simp only [armijo, trialM, sc_curM, scSeq_x]
    simp [scD, LSData.ofSlope, scMeas, scSlope]
  · simp only [armijo, sc_curM, scSeq_x]
    simp [scD, LSData.ofSlope, scMeas, scSlope]; norm_num

/-- **The two conditional schemas FIRE on the witness**: `v021S_theta_tendsto` gives `θ → 0` and
`v021S_no_cycle` gives no eventual cycle, every hypothesis discharged by `soc_consistent`
(`hfin` with `K = 0`). RULE-LEVEL; exact reals (rule 7). -/
theorem soc_consistent_fires :
    Tendsto (hSeq scD scSeq) atTop (𝓝 0) ∧
      ¬ ∃ K p, 0 < p ∧ ∀ k ≥ K, (curM scD (scSeq (k + p))).pair = (curM scD (scSeq k)).pair := by
  obtain ⟨hrun, h0, hshape, hlin, hslope, hφ, hL4, -, -⟩ := soc_consistent
  exact ⟨v021S_theta_tendsto cmP (1 / 2) scD (by norm_num) one_pos hlin (by norm_num)
      (fun _ => one_pos) hshape hrun h0 ⟨0, fun _ _ => rfl⟩ ⟨-1, hφ⟩ hslope,
    v021S_no_cycle cmP (1 / 2) scD (by norm_num) (by norm_num) (fun _ => one_pos) hrun
      ⟨0, fun _ _ => rfl⟩ hL4⟩

end SocCommit

end IpmV021

end GlobalizationProofs
