import GlobalizationProofs.IpmV021Gate

/-!
# The conformed v0.2.1 commit relation: WB06 A-7's filter augmentation

**Status: PROVED; REVIEWED 2026-12-17 (independent review, signed off, no blocking finding; six wording points fixed in the repair commit; PROCESS rule 2; `GlobalizationProofs/README.md`, review record 2026-12-17).** Repair round 2 (2026-12-17), finding B1 of the
independent review of the gated relations. Kind (B): theorems about an ABSTRACT rule; the rule
is transcribed from the code @ `f17626a06` (anchors below).

**The rule** (WB06 Algorithm A with A-7 as printed; Ipopt `UpdateForNextIteration`).
* Acceptance is unchanged: WB06 A-5.4 Case I (`θ(x_k) ≤ θ_min` and (19): the Armijo test (20)
  decides) or Case II (otherwise: (18) decides), and the trial must not be in the filter
  (`AccG`, which also requires the trial to be evaluable, review finding N1). A corrected point
  is judged the same way at the first step length `α_{k,0}` with the original direction's model
  value (`AccPtG`, WB06 A-5.8).
* **The filter update (A-7) is a separate test of the ACCEPTED step**: the filter is augmented
  unless (19) WITHOUT the θ_min gate and (20) both hold at the accepted step (`A7Keep`). So a
  Case-I accept never augments; a Case-II accept augments unless `θ(x_k) > θ_min` and (19) and
  (20) both hold — the NEW case, a step accepted by (18) that leaves the filter unchanged
  (`ladderKeep_closed_gate`). For an accepted second-order correction (19)/(20) are read with the
  ORIGINAL first step length `α_{k,0}` and the original direction's model value, at the corrected
  point's measures (as Ipopt does; WB06 A-6's literal `α_k := α_{k,soc}` is not followed, see
  `SocCommit.a7_literal_breaks_T1`). A restoration return augments (A-9).

Code @ `f17626a06` (`src/ipm/ipm_solver_globalization.cpp`): acceptance
`SwitchingAcceptance::is_iterate_acceptable` `:2247-2341` (Case I `:2302-2316`, Case II
`:2319-2339`), the gated (19) `compute_switching_holds` `:2202` (parameter `theta_min_gate`);
the A-7 verdict `accepted_step_satisfies_switching_and_armijo_` `:2308` (f-type: true) and
`:2333-2336` (h-type: ungated (19) and (20)); the augmentation `FilterAcceptance::
register_accepted_step` `:2671-2706` (augments on an h-type accept whose verdict is false).
The rule is active under the experimental key `ipm.line_search_alpha_min` only
(`published_filter_augmentation_`, `:2334`). **Off the key (the v0.2.0-compatible path) every
h-type accept augments, and there is no `α_min` test**: the ladder is capped and the untested
rung is committed (`switching_acceptance.h:104-111` @ `f17626a06`; `Filter.commitFb`), in
the units `α/α_max`. Precisely: with `ipm.line_search_alpha_min` off, the untested rung is
committed only with restoration off (`switching_acceptance.h:104-108`); otherwise recovery takes
the exhausted ladder. The off-key filter update IS "every h-type accept augments". That path is
not this relation, and the former gated relations (`Commit`/`CommitS` on `D.gated (some θmin)`,
augment-on-every-Case-II-accept) were removed in this round because they matched neither WB06
A-7 nor the on-key code: what differs off the key is the second-order correction (run after the
whole ladder, with its own backtrack on the corrected direction) and the exhausted-ladder
outcomes, not the augmentation. **[Updated 2026-12-17: the stricter update, augment on every
Case-II accept, is again a code path, as an option: `ipm.filter_augment_above_theta_min`
(experimental key 27, off by default; the stricter update), with `ipm.line_search_alpha_min` on;
this rule (A-7) stays the default (anchors at `b9d121bbd`: `src/ipm/ipm_solver.cpp:1269-1278`
selects the rule, `src/ipm/ipm_solver_globalization.cpp:2333-2337` is the A-7 verdict this module
models, `:2707-2711` the augment-or-keep split). Its relation is
`IpmV021Gated.CommitGated`, with this module's acceptance, `α_min` rule, second-order correction
and restoration, not the removed relations; T1, no cycling, `θ → 0` and Theorem 2 are proved
there under this module's hypotheses.]**

**A ladder stop that no constructor covers (`restore`).** `CommitA7.restore` needs every rung at
or above `α_min` rejected. The code's ladder can also stop at its trial bound
`kLineSearchMaxTrials = 100` (`ipm_solver_globalization.cpp:1232-1235`, flag
`trial_bound_exit`, `solver_context.h:63-65` @ `f17626a06`) before reaching `α_min` and go to
restoration; that needs a backtrack divisor close to 1. No constructor of `CommitA7` covers that
commit. The termination theorem excludes restoration and is unaffected.

**What is proved** (hypotheses on the ORIGINAL data `D`): termination of the line search and the
bridge from its outcome to a commit (`v021A_ls_terminates`, `lsOut_commitA7`); reading lemmas
for every constructor; T1 (`v021A_T1`, `v021A_T1_mono`); no cycling (`v021A_no_cycle`);
`θ → 0` (`v021A_theta_tendsto`); WB05 Theorem 2 end to end (`v021A_theorem2`), which needs one
hypotheses beyond the reviewed `SocCommit.v021S_theorem2`: `hcoh` (see its docstring) and
`0 < θ_min`.

**Tolerance gaps (rule 7).** Exact reals. The code compares `θ ≤ θ_min`, evaluates (19) with
`std::pow`, uses the roundoff-relaxed Armijo test under the key and a margined filter entry;
the statements do not cover a run with infinitely many steps that pass only through the round-off
slack of (18) or (20), nor T1 (i) at a step that passes (18) only through it.
`θ_min`'s lazy derivation from `θ₀` is not modelled. One μ-phase (F9). The filter-reset
heuristic of `register_accepted_step` (`:2676-2690`) is a filter shrink, not an ordinary commit;
it is an exception (`Exc.revert`-shaped), not modelled by the unlabelled constructors.
-/

namespace GlobalizationProofs

namespace IpmV021

namespace A7

open Filter Topology SqpQuadratic SqpCriticality LSTerm SocCommit Gate

variable {X : Type} (P : FilterParams) (η : ℝ) (D : LSData X)

/-! ## The rule -/

/-- **Evaluable gated acceptance of a trial** (WB06 A-5.4 with N1): the trial at `α` can be
evaluated and is accepted by Case I (`θ(x_k) ≤ θ_min`, (19), (20)) or Case II (¬ gated (19),
(18)), and is not in the filter. Exact reals (rule 7). -/
def AccG (θmin : ℝ) (S : SocRule X) (st : FSt X) (α : ℝ) : Prop :=
  S.ev (D.trial st.x α) ∧ Acceptable (P.gstrategy (some θmin) P.openRegion) η D st α

/-- **Gated acceptance of a point `y` judged at `α`** (WB06 A-5.8 with A-5.4's gate): the filter
test on `y`, with the gated (19) and (20) read on the model at `α`, or ¬ gated (19) and (18).
Exact reals (rule 7). -/
def AccPtG (θmin : ℝ) (st : FSt X) (α : ℝ) (y : X) : Prop :=
  ((D.meas y).pair ∉ st.s ∧ P.gswitching (some θmin) (curM D st) (D.model st.x α) α ∧
      armijo η (curM D st) (D.meas y) (D.model st.x α)) ∨
  ((D.meas y).pair ∉ st.s ∧ ¬ P.gswitching (some θmin) (curM D st) (D.model st.x α) α ∧
      P.suffRed (curM D st) (D.meas y))

/-- **SOC trial `p` is performed, with the gated acceptance** (as `SocReached`, every earlier
corrected point rejected by `AccPtG`). The first `κ_soc` test compares with the rejected first
trial's θ (`socθold`, review finding N3). -/
def SocReachedG (θmin : ℝ) (αtop : X → ℝ) (S : SocRule X) (st : FSt X) (p : ℕ) : Prop :=
  1 ≤ p ∧ p ≤ S.pmax ∧ (S.ev (D.trial st.x (αtop st.x)) ∧ socGate D αtop st) ∧
    ∀ q, 1 ≤ q → q < p →
      ¬ AccPtG P η D θmin st (αtop st.x) (S.pt st.x q) ∧ S.ev (S.pt st.x q) ∧
        (D.meas (S.pt st.x q)).θ ≤ S.κsoc * socθold D αtop S st.x q

/-- **The A-7 test** on an accepted point `y` judged at `α`: (19) WITHOUT the θ_min gate and
(20). The filter is left unchanged iff it holds. Exact reals (rule 7); code `:2333-2336`. -/
def A7Keep (st : FSt X) (α : ℝ) (y : X) : Prop :=
  P.switching (curM D st) (D.model st.x α) α ∧ armijo η (curM D st) (D.meas y) (D.model st.x α)

/-- **The conformed v0.2.1 commit relation (WB06 A-5 with A-7 as printed).** Rungs
`αtop x · r^j` as in `Commit`.
* `ladderKeep` / `ladderAug`: the FIRST rung accepted by `AccG` (`hfirst`, `hacc`), the first
  rung or at or above `α_min` (`hmin`); the filter is unchanged if the A-7 test holds on the
  accepted trial (`ladderKeep`), augmented by the open region of the current point otherwise.
* `restore`: θ > 0, the first rung and every rung at or above `α_min` rejected by `AccG`, the
  oracle point admissible and passing (18); the filter is augmented (A-9). (The code's ladder can
  also stop at `kLineSearchMaxTrials` and go to restoration; no constructor covers that, see the
  module docstring.)
* `exc`: a labelled exception.
* `socKeep` / `socAug`: the first trial rejected (`hrej0`), SOC trial `p` performed
  (`SocReachedG`), the corrected point evaluable and accepted by `AccPtG` at `α_{k,0}`; the
  filter is unchanged iff the A-7 test holds on the corrected point at `α_{k,0}`.
**Reviewed 2026-12-17.** Exact reals (rule 7). -/
inductive CommitA7 (θmin r : ℝ) (αtop αmin : X → ℝ) (S : SocRule X)
    (ExcOK : Exc → FSt X → FSt X → Prop) : Option Exc → FSt X → FSt X → Prop
  | ladderKeep (st : FSt X) (j : ℕ) (hmin : j = 0 ∨ αmin st.x ≤ αtop st.x * r ^ j)
      (hfirst : ∀ i < j, ¬ AccG P η D θmin S st (αtop st.x * r ^ i))
      (hacc : AccG P η D θmin S st (αtop st.x * r ^ j))
      (hkeep : A7Keep P η D st (αtop st.x * r ^ j) (D.trial st.x (αtop st.x * r ^ j))) :
      CommitA7 θmin r αtop αmin S ExcOK none st ⟨D.trial st.x (αtop st.x * r ^ j), st.s⟩
  | ladderAug (st : FSt X) (j : ℕ) (hmin : j = 0 ∨ αmin st.x ≤ αtop st.x * r ^ j)
      (hfirst : ∀ i < j, ¬ AccG P η D θmin S st (αtop st.x * r ^ i))
      (hacc : AccG P η D θmin S st (αtop st.x * r ^ j))
      (hkeep : ¬ A7Keep P η D st (αtop st.x * r ^ j) (D.trial st.x (αtop st.x * r ^ j))) :
      CommitA7 θmin r αtop αmin S ExcOK none st
        ⟨D.trial st.x (αtop st.x * r ^ j), st.s ∪ P.openRegion (curM D st)⟩
  | restore (st : FSt X) (y : X) (hθ : 0 < (curM D st).θ)
      (hrej : ∀ j : ℕ, (j = 0 ∨ αmin st.x ≤ αtop st.x * r ^ j) →
        ¬ AccG P η D θmin S st (αtop st.x * r ^ j))
      (hm : (D.meas y).pair ∉ st.s) (hp : P.suffRed (curM D st) (D.meas y)) :
      CommitA7 θmin r αtop αmin S ExcOK none st ⟨y, st.s ∪ P.openRegion (curM D st)⟩
  | exc (e : Exc) (st st' : FSt X) (h : ExcOK e st st') :
      CommitA7 θmin r αtop αmin S ExcOK (some e) st st'
  | socKeep (st : FSt X) (p : ℕ) (hrej0 : ¬ AccG P η D θmin S st (αtop st.x))
      (hreach : SocReachedG P η D θmin αtop S st p) (hev : S.ev (S.pt st.x p))
      (hacc : AccPtG P η D θmin st (αtop st.x) (S.pt st.x p))
      (hkeep : A7Keep P η D st (αtop st.x) (S.pt st.x p)) :
      CommitA7 θmin r αtop αmin S ExcOK none st ⟨S.pt st.x p, st.s⟩
  | socAug (st : FSt X) (p : ℕ) (hrej0 : ¬ AccG P η D θmin S st (αtop st.x))
      (hreach : SocReachedG P η D θmin αtop S st p) (hev : S.ev (S.pt st.x p))
      (hacc : AccPtG P η D θmin st (αtop st.x) (S.pt st.x p))
      (hkeep : ¬ A7Keep P η D st (αtop st.x) (S.pt st.x p)) :
      CommitA7 θmin r αtop αmin S ExcOK none st
        ⟨S.pt st.x p, st.s ∪ P.openRegion (curM D st)⟩

/-- A labelled run of the conformed commit relation. -/
def LRunA7 (θmin r : ℝ) (αtop αmin : X → ℝ) (S : SocRule X)
    (ExcOK : Exc → FSt X → FSt X → Prop) (lab : ℕ → Option Exc) (seq : ℕ → FSt X) : Prop :=
  ∀ k, CommitA7 P η D θmin r αtop αmin S ExcOK (lab k) (seq k) (seq (k + 1))

/-! ## Reading lemmas -/

variable {P η D}

/-- **Reading lemma for a kept accepted point** (`ladderKeep`, `socKeep`; reviewed 2026-12-17). A point
accepted by the gated test (judged at `α`) on which the A-7 test holds was accepted EITHER by
Case I at an open gate (`θ(x_k) ≤ θ_min`, (19), (20)) OR — the new case — by Case II at a
closed gate (`θ(x_k) > θ_min`, (18)) with (19) and (20) holding too. In both it is not in the
filter. -/
theorem accPtG_keep_cases {θmin α : ℝ} {st : FSt X} {y : X}
    (hacc : AccPtG P η D θmin st α y) (hkeep : A7Keep P η D st α y) :
    ((curM D st).θ ≤ θmin ∧ (D.meas y).pair ∉ st.s ∧
        P.switching (curM D st) (D.model st.x α) α ∧
        armijo η (curM D st) (D.meas y) (D.model st.x α)) ∨
    (θmin < (curM D st).θ ∧ (D.meas y).pair ∉ st.s ∧ P.suffRed (curM D st) (D.meas y) ∧
        P.switching (curM D st) (D.model st.x α) α ∧
        armijo η (curM D st) (D.meas y) (D.model st.x α)) := by
  rcases hacc with ⟨hm, hg, harm⟩ | ⟨hm, hng, hp⟩
  · exact Or.inl ⟨hg.1, hm, hg.2, harm⟩
  · refine Or.inr ⟨?_, hm, hp, hkeep.1, hkeep.2⟩
    by_contra hc
    exact hng ⟨not_lt.mp hc, hkeep.1⟩

/-- **Reading lemma for an augmenting accepted point** (`ladderAug`, `socAug`; reviewed 2026-12-17). A
point accepted by the gated test on which the A-7 test fails was accepted by (18) (Case II), is
not in the filter, and EITHER ungated (19) fails (an h-type step in W&B05's sense) OR the gate
is closed (`θ(x_k) > θ_min`) with (19) holding and (20) failing. -/
theorem accPtG_aug_cases {θmin α : ℝ} {st : FSt X} {y : X}
    (hacc : AccPtG P η D θmin st α y) (hkeep : ¬ A7Keep P η D st α y) :
    (D.meas y).pair ∉ st.s ∧ P.suffRed (curM D st) (D.meas y) ∧
      (¬ P.switching (curM D st) (D.model st.x α) α ∨
        (θmin < (curM D st).θ ∧ P.switching (curM D st) (D.model st.x α) α ∧
          ¬ armijo η (curM D st) (D.meas y) (D.model st.x α))) := by
  rcases hacc with ⟨hm, hg, harm⟩ | ⟨hm, hng, hp⟩
  · exact absurd ⟨hg.2, harm⟩ hkeep
  · refine ⟨hm, hp, ?_⟩
    by_cases hs : P.switching (curM D st) (D.model st.x α) α
    · refine Or.inr ⟨?_, hs, fun harm => hkeep ⟨hs, harm⟩⟩
      by_contra hc
      exact hng ⟨not_lt.mp hc, hs⟩
    · exact Or.inl hs

/-- At the trial point, the gated acceptance of `AccG` is `AccPtG` on the trial. -/
theorem accG_accPtG {θmin α : ℝ} {S : SocRule X} {st : FSt X}
    (h : AccG P η D θmin S st α) : AccPtG P η D θmin st α (D.trial st.x α) := h.2

/-- **The new case** (reviewed 2026-12-17): a trial accepted at a CLOSED gate on which the A-7 test holds
(`ladderKeep` with `θ(x_k) > θ_min`) leaves the filter unchanged, yet it passed (18) and the
filter test, the model value is negative and `φ` falls by the Armijo amount `η·m(α)`. -/
theorem ladderKeep_closed_gate {θmin α : ℝ} {S : SocRule X} {st : FSt X}
    (hθ : θmin < (curM D st).θ) (hacc : AccG P η D θmin S st α)
    (hkeep : A7Keep P η D st α (D.trial st.x α)) :
    (trialM D st α).pair ∉ st.s ∧ P.suffRed (curM D st) (trialM D st α) ∧
      D.model st.x α < 0 ∧ (trialM D st α).φ ≤ (curM D st).φ + η * D.model st.x α := by
  rcases accPtG_keep_cases (accG_accPtG hacc) hkeep with ⟨hle, -⟩ | ⟨-, hm, hp, hs, harm⟩
  · exact absurd hle (not_le.mpr hθ)
  · exact ⟨hm, hp, hs.1, harm⟩

/-- **Reading lemma: Case I, f-type** (gate open, reviewed 2026-12-17). At `θ(x_k) ≤ θ_min` a trial with
(19) and (20) is accepted by `AccG` (if evaluable and not in the filter) and kept. -/
theorem accG_of_open_ftype {θmin α : ℝ} {S : SocRule X} {st : FSt X}
    (hopen : (curM D st).θ ≤ θmin) (hev : S.ev (D.trial st.x α))
    (hf : FStep (P.strategy P.openRegion) η D st α) :
    AccG P η D θmin S st α ∧ A7Keep P η D st α (D.trial st.x α) :=
  ⟨⟨hev, Or.inl ⟨hf.1, ⟨hopen, hf.2.1⟩, hf.2.2⟩⟩, hf.2.1, hf.2.2⟩

/-- **Reading lemma: an h-type step** (either gate state, reviewed 2026-12-17). A trial with ¬(19), (18)
and not in the filter is accepted by `AccG` (if evaluable) and augments. -/
theorem accG_of_htype {θmin α : ℝ} {S : SocRule X} {st : FSt X}
    (hev : S.ev (D.trial st.x α)) (hh : HStep (P.strategy P.openRegion) D st α) :
    AccG P η D θmin S st α ∧ ¬ A7Keep P η D st α (D.trial st.x α) :=
  ⟨⟨hev, Or.inr ⟨hh.1, fun hg => hh.2.1 hg.2, hh.2.2⟩⟩, fun hk => hh.2.1 hk.1⟩

/-- **Reading lemma: the gate closed** (reviewed 2026-12-17). At `θ(x_k) > θ_min` an evaluable trial is
accepted by `AccG` iff it is not in the filter and passes (18) (Case II), whatever (19) says. -/
theorem accG_closed_iff {θmin α : ℝ} {S : SocRule X} {st : FSt X}
    (hθ : θmin < (curM D st).θ) :
    AccG P η D θmin S st α ↔ S.ev (D.trial st.x α) ∧ (trialM D st α).pair ∉ st.s ∧
      P.suffRed (curM D st) (trialM D st α) := by
  constructor
  · rintro ⟨hev, ⟨hm, hg, -⟩ | ⟨hm, -, hp⟩⟩
    · exact absurd hg.1 (not_le.mpr hθ)
    · exact ⟨hev, hm, hp⟩
  · rintro ⟨hev, hm, hp⟩
    exact ⟨hev, Or.inr ⟨hm, fun hg => absurd hg.1 (not_le.mpr hθ), hp⟩⟩

/-! ## From the line search to the relation -/

theorem accE_gated_iff {θmin α : ℝ} {S : SocRule X} {st : FSt X} (hα : 0 ≤ α) :
    AccE P η (D.gated (some θmin)) S st α ↔ AccG P η D θmin S st α :=
  ⟨fun h => ⟨h.1, (acceptable_gated_iff P η D θmin P.openRegion st hα).mp h.2⟩,
    fun h => ⟨h.1, (acceptable_gated_iff P η D θmin P.openRegion st hα).mpr h.2⟩⟩

theorem accPt_gated_iffG {θmin α : ℝ} {st : FSt X} (hα : 0 ≤ α) (y : X) :
    AccPt P η (D.gated (some θmin)) st α y ↔ AccPtG P η D θmin st α y :=
  accPt_gated_iff P η D θmin st hα y

/-- `SocReached` on the gated data is `SocReachedG` on `D`. -/
theorem socReached_gated_iff {θmin : ℝ} {αtop : X → ℝ} {S : SocRule X} {st : FSt X} {p : ℕ}
    (hαtop : 0 ≤ αtop st.x) :
    SocReached P η (D.gated (some θmin)) αtop S st p ↔ SocReachedG P η D θmin αtop S st p := by
  constructor
  · rintro ⟨h1, h2, h3, h4⟩
    exact ⟨h1, h2, h3, fun q hq hqp => ⟨fun ha => (h4 q hq hqp).1
      ((accPt_gated_iffG hαtop _).mpr ha), (h4 q hq hqp).2.1, (h4 q hq hqp).2.2⟩⟩
  · rintro ⟨h1, h2, h3, h4⟩
    exact ⟨h1, h2, h3, fun q hq hqp => ⟨fun ha => (h4 q hq hqp).1
      ((accPt_gated_iffG hαtop _).mp ha), (h4 q hq hqp).2.1, (h4 q hq hqp).2.2⟩⟩

/-- **Every line-search outcome that is not a restoration request is a conformed commit**
(reviewed 2026-12-17). The line search is `LSOut` on the gated data (its tests are WB06's gated tests,
`acceptable_gated_iff`, `accPt_gated_iff`); the commit's filter update is then decided by the
A-7 test on the accepted point. No coherence hypothesis: `AccG` carries evaluability, as the
line search does (N1). Exact reals (rule 7). -/
theorem lsOut_commitA7 {θmin r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X} {st : FSt X}
    {ExcOK : Exc → FSt X → FSt X → Prop} (hr0 : 0 ≤ r) (hαtop : 0 ≤ αtop st.x)
    (o : LSOut P η (D.gated (some θmin)) r αtop αmin S st) (hres : ¬ o.IsRestore) :
    ∃ st', CommitA7 P η D θmin r αtop αmin S ExcOK none st st' := by
  have hrung : ∀ i : ℕ, 0 ≤ αtop st.x * r ^ i := fun i => mul_nonneg hαtop (pow_nonneg hr0 i)
  cases o with
  | first hacc =>
    have h0 : AccG P η D θmin S st (αtop st.x * r ^ 0) := by
      rw [pow_zero, mul_one]; exact (accE_gated_iff hαtop).mp hacc
    have hf : ∀ i < 0, ¬ AccG P η D θmin S st (αtop st.x * r ^ i) :=
      fun i hi => absurd hi (Nat.not_lt_zero i)
    by_cases hk : A7Keep P η D st (αtop st.x * r ^ 0) (D.trial st.x (αtop st.x * r ^ 0))
    · exact ⟨_, .ladderKeep st 0 (Or.inl rfl) hf h0 hk⟩
    · exact ⟨_, .ladderAug st 0 (Or.inl rfl) hf h0 hk⟩
  | soc p hrej0 hreach hacc =>
    have hrej0' : ¬ AccG P η D θmin S st (αtop st.x) :=
      fun h => hrej0 ((accE_gated_iff hαtop).mpr h)
    have hreach' := (socReached_gated_iff hαtop).mp hreach
    have hacc' := (accPt_gated_iffG hαtop _).mp hacc.2
    by_cases hk : A7Keep P η D st (αtop st.x) (S.pt st.x p)
    · exact ⟨_, .socKeep st p hrej0' hreach' hacc.1 hacc' hk⟩
    · exact ⟨_, .socAug st p hrej0' hreach' hacc.1 hacc' hk⟩
  | rung j hj hrej0 _ hmin hprev hacc =>
    have hfirst : ∀ i < j, ¬ AccG P η D θmin S st (αtop st.x * r ^ i) := by
      intro i hi h
      rcases Nat.eq_zero_or_pos i with hz | hp
      · subst hz
        rw [pow_zero, mul_one] at h
        exact hrej0 ((accE_gated_iff hαtop).mpr h)
      · exact hprev i hp hi ((accE_gated_iff (hrung i)).mpr h)
    have hacc' := (accE_gated_iff (hrung j)).mp hacc
    by_cases hk : A7Keep P η D st (αtop st.x * r ^ j) (D.trial st.x (αtop st.x * r ^ j))
    · exact ⟨_, .ladderKeep st j (Or.inr (hmin j hj le_rfl)) hfirst hacc' hk⟩
    · exact ⟨_, .ladderAug st j (Or.inr (hmin j hj le_rfl)) hfirst hacc' hk⟩
  | restore => exact absurd trivial hres

/-- **Termination of the conformed line search** (reviewed 2026-12-17). The search part is the gated
line search (`ls_terminates_alphaMin_gated`, unchanged): with `0 < r < 1`, `αtop > 0` and
`α_min > 0` there is exactly one terminating trace, with at most `1 + pmax + Jmin` trials, and
unless it requests restoration it is a conformed commit (`lsOut_commitA7`). Exact reals
(rule 7). -/
theorem v021A_ls_terminates {θmin r : ℝ} {αtop αmin : X → ℝ} (S : SocRule X) (st : FSt X)
    {ExcOK : Exc → FSt X → FSt X → Prop} (hr0 : 0 < r) (hr1 : r < 1) (hαtop : 0 < αtop st.x)
    (hαmin : 0 < αmin st.x) :
    ∃ o : LSOut P η (D.gated (some θmin)) r αtop αmin S st,
      (∀ o' : LSOut P η (D.gated (some θmin)) r αtop αmin S st, o' = o) ∧
      o.trials ≤ 1 + S.pmax + Jmin r (αtop st.x) (αmin st.x) ∧
      (¬ o.IsRestore → ∃ st', CommitA7 P η D θmin r αtop αmin S ExcOK none st st') := by
  obtain ⟨⟨o⟩, huniq, hbound⟩ := ls_terminates_alphaMin_gated P η D S st hr0 hr1 hαtop hαmin
  exact ⟨o, fun o' => huniq o' o, hbound o, lsOut_commitA7 hr0.le hαtop.le o⟩

/-! ## T1 -/

/-- **The shape of an unlabelled conformed commit** (reviewed 2026-12-17): the new point is not in the old
filter, and the filter is either unchanged or augmented by the open region of the current point
with (18) on the new point. -/
theorem commitA7_none_form {θmin r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} {st st' : FSt X}
    (h : CommitA7 P η D θmin r αtop αmin S ExcOK none st st') :
    ∃ y, (D.meas y).pair ∉ st.s ∧ (st' = ⟨y, st.s⟩ ∨
      (P.suffRed (curM D st) (D.meas y) ∧ st' = ⟨y, st.s ∪ P.openRegion (curM D st)⟩)) := by
  cases h with
  | ladderKeep _ j _ _ hacc hk =>
    rcases accPtG_keep_cases (accG_accPtG hacc) hk with ⟨-, hm, -⟩ | ⟨-, hm, -⟩
    · exact ⟨_, hm, Or.inl rfl⟩
    · exact ⟨_, hm, Or.inl rfl⟩
  | ladderAug _ j _ _ hacc hk =>
    obtain ⟨hm, hp, -⟩ := accPtG_aug_cases (accG_accPtG hacc) hk
    exact ⟨_, hm, Or.inr ⟨hp, rfl⟩⟩
  | restore _ y _ _ hm hp => exact ⟨y, hm, Or.inr ⟨hp, rfl⟩⟩
  | socKeep _ p _ _ _ hacc hk =>
    rcases accPtG_keep_cases hacc hk with ⟨-, hm, -⟩ | ⟨-, hm, -⟩
    · exact ⟨_, hm, Or.inl rfl⟩
    · exact ⟨_, hm, Or.inl rfl⟩
  | socAug _ p _ _ _ hacc hk =>
    obtain ⟨hm, hp, -⟩ := accPtG_aug_cases hacc hk
    exact ⟨_, hm, Or.inr ⟨hp, rfl⟩⟩

/-- Every unlabelled conformed commit lands admissible, from ANY source. -/
theorem commitA7_none_lands_admissible {θmin r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} {st st' : FSt X}
    (h : CommitA7 P η D θmin r αtop αmin S ExcOK none st st') :
    (curM D st').pair ∉ st'.s := by
  obtain ⟨y, hm, rfl | ⟨hp, rfl⟩⟩ := commitA7_none_form h
  · exact hm
  · rintro (hin | hin)
    · exact hm hin
    · exact not_mem_openRegion_of_suffRed P hp hin

/-- One conformed commit of any label keeps the filter up-closed and containing `F_0`, given
`ShapeOK`. -/
theorem commitA7_shape_step {θmin r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} (hshape : ShapeOK P ExcOK) {l : Option Exc}
    {st st' : FSt X} (h : CommitA7 P η D θmin r αtop αmin S ExcOK l st st')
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

/-- One conformed commit of any label never removes a pair, when every exception only augments. -/
theorem commitA7_mono_step {θmin r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop}
    (haug : ∀ e st st', ExcOK e st st' → ∃ G, FilterParams.UpClosed G ∧ st'.s = st.s ∪ G)
    {l : Option Exc} {st st' : FSt X} (h : CommitA7 P η D θmin r αtop αmin S ExcOK l st st') :
    st.s ⊆ st'.s := by
  cases h with
  | ladderKeep | socKeep => exact subset_rfl
  | ladderAug | restore | socAug => exact Set.subset_union_left
  | exc e a b hexc =>
    obtain ⟨G, -, hs⟩ := haug _ _ _ hexc
    rw [hs]; exact Set.subset_union_left

/-- **T1 for the conformed rule** (reviewed 2026-12-17). As `SocCommit.v021S_T1`: along every labelled run
from `F_0` whose exceptions have the admissible shape, (iii) every filter is up-closed and
contains `F_0`; one step after every UNLABELLED commit, (i) the iterate is admissible and (iv)
`θ < θ_max`. No hypothesis on `θ_min`, `r` or `αtop`: a kept point passed the filter test, an
augmenting one also (18). Exact reals (rule 7). -/
theorem v021A_T1 {θmin r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} (hshape : ShapeOK P ExcOK) {lab : ℕ → Option Exc}
    {seq : ℕ → FSt X} (hrun : LRunA7 P η D θmin r αtop αmin S ExcOK lab seq)
    (h0 : FilterInit P D (seq 0)) (k : ℕ) :
    FilterParams.UpClosed (seq k).s ∧ P.F0 ⊆ (seq k).s ∧
      (lab k = none → (curM D (seq (k + 1))).pair ∉ (seq (k + 1)).s ∧
        (curM D (seq (k + 1))).θ < P.θmax) := by
  have hinv : ∀ n, FilterParams.UpClosed (seq n).s ∧ P.F0 ⊆ (seq n).s := by
    intro n
    induction n with
    | zero => rw [h0.1]; exact ⟨P.upClosed_F0, subset_rfl⟩
    | succ n ih => exact commitA7_shape_step hshape (hrun n) ih.1 ih.2
  refine ⟨(hinv k).1, (hinv k).2, fun hl => ?_⟩
  have hk := hrun k
  rw [hl] at hk
  have hadm := commitA7_none_lands_admissible hk
  refine ⟨hadm, ?_⟩
  by_contra hc
  exact hadm ((hinv (k + 1)).2 (not_lt.mp hc))

/-- **T1 (ii) for the conformed rule when every exception only augments** (reviewed 2026-12-17). -/
theorem v021A_T1_mono {θmin r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop}
    (haug : ∀ e st st', ExcOK e st st' → ∃ G, FilterParams.UpClosed G ∧ st'.s = st.s ∪ G)
    {lab : ℕ → Option Exc} {seq : ℕ → FSt X}
    (hrun : LRunA7 P η D θmin r αtop αmin S ExcOK lab seq)
    (k : ℕ) : ∀ j ≤ k, (seq j).s ⊆ (seq k).s := by
  have hstep : ∀ n, (seq n).s ⊆ (seq (n + 1)).s := fun n => commitA7_mono_step haug (hrun n)
  induction k with
  | zero => intro j hj; rw [Nat.le_zero.mp hj]
  | succ n ih =>
    intro j hj
    rcases Nat.lt_or_ge j (n + 1) with hlt | hge
    · exact (ih j (Nat.lt_succ_iff.mp hlt)).trans (hstep n)
    · rw [le_antisymm hj hge]

/-! ## No cycling and θ → 0 -/

/-- **Every unlabelled conformed commit is a point step of `D`** (reviewed 2026-12-17). Kept steps are
reference f-steps (ladder) or `PtStep.keep` (SOC); augmenting steps with ¬(19) are reference
h-steps or `PtStep.aug`; an augmenting step at a closed gate with (19) and ¬(20) is
restoration-shaped (`θ > θ_min ≥ 0`, (18), not in the filter); a restoration is one. Needs
`0 ≤ θ_min` for that case, `0 < r` and `0 < αtop` for the rungs. -/
theorem commitA7_none_ptStep {θmin r : ℝ} (hθmin : 0 ≤ θmin) (hr0 : 0 < r) {αtop αmin : X → ℝ}
    (hαtop : ∀ x, 0 < αtop x) {S : SocRule X} {ExcOK : Exc → FSt X → FSt X → Prop}
    {st st' : FSt X} (h : CommitA7 P η D θmin r αtop αmin S ExcOK none st st') :
    PtStep P η D αtop st st' := by
  cases h with
  | ladderKeep _ j _ _ hacc hk =>
    have hα : 0 < αtop st.x * r ^ j := mul_pos (hαtop _) (pow_pos hr0 j)
    rcases accPtG_keep_cases (accG_accPtG hacc) hk with ⟨-, hm, hs, harm⟩ |
        ⟨-, hm, -, hs, harm⟩
    · exact .ref _ _ (RefStep.f (σ := P.strategy P.openRegion) st _ hα ⟨hm, hs, harm⟩)
    · exact .ref _ _ (RefStep.f (σ := P.strategy P.openRegion) st _ hα ⟨hm, hs, harm⟩)
  | ladderAug _ j _ _ hacc hk =>
    have hα : 0 < αtop st.x * r ^ j := mul_pos (hαtop _) (pow_pos hr0 j)
    obtain ⟨hm, hp, hns | ⟨hθ, -, -⟩⟩ := accPtG_aug_cases (accG_accPtG hacc) hk
    · exact .ref _ _ (RefStep.h (σ := P.strategy P.openRegion) st _ hα ⟨hm, hns, hp⟩)
    · exact .ref _ _ (RefStep.restore (σ := P.strategy P.openRegion) st _
        (lt_of_le_of_lt hθmin hθ) hm hp)
  | restore _ y hθ _ hm hp =>
    exact .ref _ _ (RefStep.restore (σ := P.strategy P.openRegion) st y hθ hm hp)
  | socKeep _ p _ _ _ hacc hk =>
    rcases accPtG_keep_cases hacc hk with ⟨-, hm, hs, harm⟩ | ⟨-, hm, -, hs, harm⟩
    · exact .keep _ _ hm hs harm
    · exact .keep _ _ hm hs harm
  | socAug _ p _ _ _ hacc hk =>
    obtain ⟨hm, hp, hns | ⟨hθ, -, -⟩⟩ := accPtG_aug_cases hacc hk
    · exact .aug _ _ hm hns hp
    · exact .ref _ _ (RefStep.restore (σ := P.strategy P.openRegion) st _
        (lt_of_le_of_lt hθmin hθ) hm hp)

/-- **Conditional schema: no cycling for the conformed rule (conditional on `hfin`, i.e.
H-TINY, H-WD-FIN and H-SOFT-FIN)** (reviewed 2026-12-17). As `SocCommit.v021S_no_cycle`, with `0 ≤ θ_min`
(read by `commitA7_none_ptStep`). The new case (a kept Case-II step) decreases `φ` by (19)'s
`m < 0` and Armijo like any f-type step. `hL4` is W&B05 Lemma 4's (28) (IL4). One μ-phase (F9);
exact reals (rule 7). -/
theorem v021A_no_cycle {θmin : ℝ} (hθmin : 0 ≤ θmin) (hη : 0 < η) {r : ℝ} (hr0 : 0 < r)
    {αtop αmin : X → ℝ} (hαtop : ∀ x, 0 < αtop x) {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} {lab : ℕ → Option Exc} {seq : ℕ → FSt X}
    (hrun : LRunA7 P η D θmin r αtop αmin S ExcOK lab seq) (hfin : ∃ K, ∀ k ≥ K, lab k = none)
    (hL4 : ∀ k, (curM D (seq k)).θ = 0 → ∀ α, 0 < α → D.model (seq k).x α < 0) :
    ¬ ∃ K p, 0 < p ∧ ∀ k ≥ K, (curM D (seq (k + p))).pair = (curM D (seq k)).pair := by
  obtain ⟨K, hK⟩ := hfin
  refine ptRun_no_cycle P η D hη hαtop (K := K) (fun k hk => ?_) hL4
  have h := hrun k
  rw [hK k hk] at h
  exact commitA7_none_ptStep hθmin hr0 hαtop h

/-- **Conditional schema: θ → 0 for the conformed rule (conditional on `hfin`)**
(reviewed 2026-12-17). As `SocCommit.v021S_theta_tendsto`, with `0 ≤ θ_min`. The tail after the last
exception's successor is a run of point steps from an admissible state containing `F_0`
(`v021A_T1`), so `ptRun_theta_tendsto` applies. One μ-phase (F9); exact reals (rule 7). -/
theorem v021A_theta_tendsto {θmin : ℝ} (hθmin : 0 ≤ θmin) (hη : 0 < η) {M : ℝ} (hM : 0 < M)
    {s : X → ℝ} (hlin : D.Linear s) {r : ℝ} (hr0 : 0 < r) {αtop αmin : X → ℝ}
    (hαtop : ∀ x, 0 < αtop x) {S : SocRule X} {ExcOK : Exc → FSt X → FSt X → Prop}
    (hshape : ShapeOK P ExcOK) {lab : ℕ → Option Exc} {seq : ℕ → FSt X}
    (hrun : LRunA7 P η D θmin r αtop αmin S ExcOK lab seq) (h0 : FilterInit P D (seq 0))
    (hfin : ∃ K, ∀ k ≥ K, lab k = none) (hbdd : ∃ L, ∀ k, L ≤ (curM D (seq k)).φ)
    (hslope : ∀ k, |s (seq k).x| ≤ M) :
    Tendsto (hSeq D seq) atTop (𝓝 0) := by
  obtain ⟨K, hK⟩ := hfin
  have hT := v021A_T1 hshape hrun h0
  refine ptRun_theta_tendsto P η D hη hM hlin hαtop (K := K + 1) (fun k hk => ?_)
    (hT (K + 1)).2.1 ((hT K).2.2 (hK K le_rfl)).1 hbdd hslope
  have h := hrun k
  rw [hK k (by omega)] at h
  exact commitA7_none_ptStep hθmin hr0 hαtop h

/-! ## WB05 Theorem 2 for the conformed rule -/

/-- An all-`none` conformed run does not read its exception relation. -/
theorem lrunA7_none_excOK {θmin r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} {seq : ℕ → FSt X}
    (h : LRunA7 P η D θmin r αtop αmin S ExcOK (fun _ => none) seq)
    (ExcOK' : Exc → FSt X → FSt X → Prop) :
    LRunA7 P η D θmin r αtop αmin S ExcOK' (fun _ => none) seq := by
  intro k
  have hk : CommitA7 P η D θmin r αtop αmin S ExcOK none (seq k) (seq (k + 1)) := h k
  show CommitA7 P η D θmin r αtop αmin S ExcOK' none (seq k) (seq (k + 1))
  generalize seq k = st at hk ⊢
  generalize seq (k + 1) = st' at hk ⊢
  cases hk with
  | ladderKeep _ j hmin hfirst hacc hk => exact .ladderKeep _ j hmin hfirst hacc hk
  | ladderAug _ j hmin hfirst hacc hk => exact .ladderAug _ j hmin hfirst hacc hk
  | restore _ y hθ hrej hm hp => exact .restore _ y hθ hrej hm hp
  | socKeep _ p hrej0 hreach hev hacc hk => exact .socKeep _ p hrej0 hreach hev hacc hk
  | socAug _ p hrej0 hreach hev hacc hk => exact .socAug _ p hrej0 hreach hev hacc hk

/-- At an open gate the gated acceptance is the ungated one. -/
theorem acceptable_open_iff {θmin α : ℝ} {st : FSt X} (hopen : (curM D st).θ ≤ θmin) :
    Acceptable (P.gstrategy (some θmin) P.openRegion) η D st α ↔
      Acceptable (P.strategy P.openRegion) η D st α := by
  constructor
  · rintro (⟨hm, hs, harm⟩ | ⟨hm, hns, hp⟩)
    · exact Or.inl ⟨hm, hs.2, harm⟩
    · exact Or.inr ⟨hm, fun hs => hns ⟨hopen, hs⟩, hp⟩
  · rintro (⟨hm, hs, harm⟩ | ⟨hm, hns, hp⟩)
    · exact Or.inl ⟨hm, ⟨hopen, hs⟩, harm⟩
    · exact Or.inr ⟨hm, fun hs => hns hs.2, hp⟩

/-- At an open gate `AccPtG` is `AccPt`. -/
theorem accPtG_open_iff {θmin α : ℝ} {st : FSt X} {y : X} (hopen : (curM D st).θ ≤ θmin) :
    AccPtG P η D θmin st α y ↔ AccPt P η D st α y := by
  constructor
  · rintro (⟨hm, hs, harm⟩ | ⟨hm, hns, hp⟩)
    · exact Or.inl ⟨hm, hs.2, harm⟩
    · exact Or.inr ⟨hm, fun hs => hns ⟨hopen, hs⟩, hp⟩
  · rintro (⟨hm, hs, harm⟩ | ⟨hm, hns, hp⟩)
    · exact Or.inl ⟨hm, ⟨hopen, hs⟩, harm⟩
    · exact Or.inr ⟨hm, fun hs => hns hs.2, hp⟩

/-- **At an open gate a conformed commit is a reviewed SOC-enabled commit** (reviewed 2026-12-17), given
the coherence `hcoh` at the rungs: an ungated-acceptable rung in `(0, 1]` is evaluable. Below
`θ_min` Case I is W&B05's f-type test, so the A-7 test holds exactly on f-type accepts (kept) and
fails on h-type accepts (augmented): the conformed and the reviewed filter updates agree. `hcoh`
is needed because `CommitS`'s rejection clauses (`hfirst`, `hrej`, `hrej0`) are ungated
acceptance WITHOUT evaluability, while `CommitA7` rejects an un-evaluable rung (N1). -/
theorem commitA7_open_commitS {θmin r : ℝ} (hr0 : 0 < r) (hr1 : r ≤ 1) {αtop αmin : X → ℝ}
    {S : SocRule X} {ExcOK ExcOK' : Exc → FSt X → FSt X → Prop} {st st' : FSt X}
    (hαtop0 : 0 < αtop st.x) (hαtop1 : αtop st.x ≤ 1) (hopen : (curM D st).θ ≤ θmin)
    (hcoh : ∀ α, 0 < α → α ≤ 1 → Acceptable (P.strategy P.openRegion) η D st α →
      S.ev (D.trial st.x α))
    (h : CommitA7 P η D θmin r αtop αmin S ExcOK none st st') :
    CommitS P η D r αtop αmin S ExcOK' none st st' := by
  have hrung0 : ∀ i : ℕ, 0 < αtop st.x * r ^ i := fun i => mul_pos hαtop0 (pow_pos hr0 i)
  have hrung1 : ∀ i : ℕ, αtop st.x * r ^ i ≤ 1 := fun i =>
    (mul_le_of_le_one_right hαtop0.le (pow_le_one₀ hr0.le hr1)).trans hαtop1
  have hrej : ∀ i : ℕ, ¬ AccG P η D θmin S st (αtop st.x * r ^ i) →
      ¬ Acceptable (P.strategy P.openRegion) η D st (αtop st.x * r ^ i) :=
    fun i h ha => h ⟨hcoh _ (hrung0 i) (hrung1 i) ha, (acceptable_open_iff hopen).mpr ha⟩
  have hrej0 : ¬ AccG P η D θmin S st (αtop st.x) →
      ¬ Acceptable (P.strategy P.openRegion) η D st (αtop st.x) := by
    intro h ha
    have := hrej 0
    rw [pow_zero, mul_one] at this
    exact this h ha
  have hreachS : ∀ {p}, SocReachedG P η D θmin αtop S st p → SocReached P η D αtop S st p :=
    fun h => ⟨h.1, h.2.1, h.2.2.1, fun q hq hqp => ⟨fun ha => (h.2.2.2 q hq hqp).1
      ((accPtG_open_iff hopen).mpr ha), (h.2.2.2 q hq hqp).2.1, (h.2.2.2 q hq hqp).2.2⟩⟩
  cases h with
  | ladderKeep _ j hmin hfirst hacc hk =>
    rcases accPtG_keep_cases (accG_accPtG hacc) hk with ⟨-, hm, hs, harm⟩ | ⟨hθ, -⟩
    · exact .ladderF st j hmin (fun i hi => hrej i (hfirst i hi)) ⟨hm, hs, harm⟩
    · exact absurd hopen (not_le.mpr hθ)
  | ladderAug _ j hmin hfirst hacc hk =>
    obtain ⟨hm, hp, hns | ⟨hθ, -⟩⟩ := accPtG_aug_cases (accG_accPtG hacc) hk
    · exact .ladderH st j hmin (fun i hi => hrej i (hfirst i hi)) ⟨hm, hns, hp⟩
    · exact absurd hopen (not_le.mpr hθ)
  | restore _ y hθ hr hm hp => exact .restore st y hθ (fun j hj => hrej j (hr j hj)) hm hp
  | socKeep _ p h0 hreach hev hacc hk =>
    rcases accPtG_keep_cases hacc hk with ⟨-, hm, hs, harm⟩ | ⟨hθ, -⟩
    · exact .socF st p (hrej0 h0) (hreachS hreach) hm hs harm hev
    · exact absurd hopen (not_le.mpr hθ)
  | socAug _ p h0 hreach hev hacc hk =>
    obtain ⟨hm, hp, hns | ⟨hθ, -⟩⟩ := accPtG_aug_cases hacc hk
    · exact .socH st p (hrej0 h0) (hreachS hreach) hm hns hp hev
    · exact absurd hopen (not_le.mpr hθ)

/-- **The θ-margin along an all-`none` conformed run** (reviewed 2026-12-17; W&B05 Lemma 4 (29)). From
`F_0` (margin `θ_max`) every filter has a positive θ-margin: kept steps keep the filter; an
augmenting step augments by the open region of a point with `θ > 0` — for ¬(19) at a step in
`(0, 1]` through IL4 (at `θ = 0` the model is negative so (19) holds), for a closed gate from
`θ > θ_min ≥ 0`, for a restoration by its precondition. -/
theorem v021A_margin {θmin r : ℝ} (hθmin : 0 ≤ θmin) (hr0 : 0 < r) (hr1 : r ≤ 1)
    {αtop αmin : X → ℝ} (hαtop0 : ∀ x, 0 < αtop x) (hαtop1 : ∀ x, αtop x ≤ 1) {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} {seq : ℕ → FSt X}
    (hrun : LRunA7 P η D θmin r αtop αmin S ExcOK (fun _ => none) seq)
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
    -- ¬(19) at a step in (0, 1] forces θ > 0 (IL4)
    have hpos : ∀ α, 0 < α → α ≤ 1 →
        ¬ P.switching (curM D (seq n)) (D.model (seq n).x α) α → 0 < (curM D (seq n)).θ := by
      intro α hα0 hα1 hns
      rcases (curM D (seq n)).θ_nonneg.lt_or_eq with h | h
      · exact h
      · exact absurd (switching_at_feasible P h.symm (hL4 n h.symm α hα0 hα1) hα0) hns
    have hstep : CommitA7 P η D θmin r αtop αmin S ExcOK none (seq n) (seq (n + 1)) := hrun n
    generalize hst : seq n = st at hstep haug hpos
    generalize seq (n + 1) = st' at hstep ⊢
    cases hstep with
    | ladderKeep => exact ⟨τ, hτ, by rw [← hst]; exact hmargin⟩
    | socKeep => exact ⟨τ, hτ, by rw [← hst]; exact hmargin⟩
    | ladderAug _ j _ _ hacc hk =>
      obtain ⟨-, -, hns | ⟨hθ, -⟩⟩ := accPtG_aug_cases (accG_accPtG hacc) hk
      · exact haug (hpos _ (mul_pos (hαtop0 _) (pow_pos hr0 j))
          ((mul_le_of_le_one_right (hαtop0 _).le (pow_le_one₀ hr0.le hr1)).trans (hαtop1 _))
          hns)
      · exact haug (lt_of_le_of_lt hθmin hθ)
    | restore _ y hθ => exact haug hθ
    | socAug _ p _ _ _ hacc hk =>
      obtain ⟨-, -, hns | ⟨hθ, -⟩⟩ := accPtG_aug_cases hacc hk
      · exact haug (hpos _ (hαtop0 _) (hαtop1 _) hns)
      · exact haug (lt_of_le_of_lt hθmin hθ)

/-- **WB05 Theorem 2 for the conformed rule, end to end** (reviewed 2026-12-17): along an all-`none`
conformed run at `αtop ≡ 1` from `F_0`, `θ → 0` and `liminf χ = 0`. **A conditional schema**, as
`SocCommit.v021S_theorem2`: the IL rows are hypotheses about the run's data, on the ORIGINAL
data. Hypotheses beyond `v021S_theorem2`'s:
* `0 < θ_min` (`hθmin`): the proof needs the gate to stay OPEN from some index on, which it gets
  from `θ → 0` and `θ_min > 0` (the code's `θ_min = 10⁻⁴·max(1, θ₀) > 0`).
* `hcoh` (NEW, review finding N1's coherence): at an open gate, every ungated-acceptable trial at
  a step in `(0, 1]` is evaluable. The conformed relation rejects an un-evaluable rung (as the
  code does); W&B05's Lemma 10 argument (IL6: every earlier rung of a committed ladder is NOT
  acceptable) needs rejection by the acceptance test itself, which an un-evaluable but
  model-acceptable rung would not give. `v021S_theorem2` did not need it because `CommitS`'s
  rejection clauses are ungated acceptance without evaluability.
Proof: `θ → 0` from the point-step run (`v021A_theta_tendsto`, with `0 ≤ θ_min`); from some `K` on
the gate is open, so the tail is a reviewed SOC-enabled run (`commitA7_open_commitS`), started at
an admissible state with up-closed filters containing `F_0` (`v021A_T1`) and a positive θ-margin
(`v021A_margin`); `SocCommit.v021S_liminf_of` gives the tail's `liminf χ = 0`, which is the run's.
Stated at `αtop ≡ 1` (`α/α_max` units), as `v021S_theorem2`. One μ-phase (F9); IL7θ vs `δ_c > 0`
disclosed as in `wb_theorem2`; exact reals (rule 7). -/
theorem v021A_theorem2 (Dc : CritData X) (hη0 : 0 < η) (hη1 : η < 1) {θmin : ℝ}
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
      Filter.liminf (fun k => Dc.crit (seq k).x) atTop = 0 := by
  have hrun' := lrunA7_none_excOK hrun (fun _ _ _ => False)
  have hT := v021A_T1 (fun _ _ _ h => h.elim) hrun' h0
  have hθ : Tendsto (hSeq Dc.toLS seq) atTop (𝓝 0) :=
    v021A_theta_tendsto hθmin.le hη0 hM hlin hr0 (fun _ => one_pos) (fun _ _ _ h => h.elim)
      hrun' h0 ⟨0, fun _ _ => rfl⟩ ⟨L, hL1⟩ hslope
  refine ⟨hθ, ?_⟩
  obtain ⟨K, hK⟩ := Filter.eventually_atTop.mp (hθ.eventually (gt_mem_nhds hθmin))
  have hopen : ∀ k ≥ K, (curM Dc.toLS (seq k)).θ ≤ θmin := fun k hk => (hK k hk).le
  have hadm : ∀ k, (curM Dc.toLS (seq k)).pair ∉ (seq k).s := by
    intro k
    cases k with
    | zero =>
      rw [h0.1]
      exact fun h => absurd h0.2 (not_lt.mpr h)
    | succ n => exact ((hT n).2.2 rfl).1
  have hmargin := v021A_margin hθmin.le hr0 hr1.le (fun _ => one_pos) (fun _ => le_rfl) hrun'
    h0 hL4
  have hrunS : LRunS P η Dc.toLS r (fun _ => 1) αmin S (fun _ _ _ => False) (fun _ => none)
      (fun n => seq (n + K)) := by
    intro n
    have e : n + 1 + K = n + K + 1 := by omega
    show CommitS P η Dc.toLS r (fun _ => 1) αmin S (fun _ _ _ => False) none (seq (n + K))
      (seq (n + 1 + K))
    rw [e]
    exact commitA7_open_commitS hr0 hr1.le one_pos le_rfl (hopen _ (by omega))
      (fun α hα0 hα1 ha => hcoh (n + K) α (hopen _ (by omega)) hα0 hα1 ha) (hrun' (n + K))
  have hθK : Tendsto (hSeq Dc.toLS (fun n => seq (n + K))) atTop (𝓝 0) :=
    (tendsto_add_atTop_iff_nat K).mpr hθ
  have hres := v021S_liminf_of P η Dc hη0 hη1 hr0 hr1 hrunS hθK
    (fun k => hadm (k + K)) (fun k => (hT (k + K)).1) (fun k => (hT (k + K)).2.1)
    (fun k => hmargin (k + K)) (fun k => hL1 (k + K)) hM hlin (fun k => hslope (k + K))
    (fun k => hL4 (k + K))
    (fun ε hε => by
      obtain ⟨ε₁, ε₂, h1, h2, hc, hb⟩ := hIL2 ε hε
      exact ⟨ε₁, ε₂, h1, h2, fun k => hc (k + K), fun k => hb (k + K)⟩)
    hCθ hCφ (fun k => hIL7θ (k + K)) (fun k => hIL7φ (k + K))
  rw [← Filter.liminf_nat_add (fun k => Dc.crit (seq k).x) K]
  exact hres

end A7

end IpmV021

end GlobalizationProofs
