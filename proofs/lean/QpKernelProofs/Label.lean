import QpKernelProofs.TerminalOptimality
import QpKernelProofs.FgmCopositive
import QpKernelProofs.Farkas

/-!
# 10e. Theorem LABEL for the r5 DESIGN labeller (T-R2 r5 §1.3; PO-LABEL), strongest true version

**Scope: this file models the r5 DESIGN, not the 0.2.0 release.** The release (r6 spec §1) has no
`declared` label (a declaration never produces a label), and its `kIndicated` rests on ONE inertia
read where `Report.indicated` here needs two indicator verdicts. `Status.optimal ⇒ KKT of QP(r)` here
ASSUMES a sound first-order verifier (`TerminalData.Sound.f1`); the SHIPPED `kOptimal` is not such a
verifier, so `Status.claim .optimal` must not be presented as the meaning of the shipped status.
`QP(r)` here is the QP perturbed by the COMPUTED residuals (`QProb.perturbed`); the release's
"perturbed by the reported tolerances" is a different object until the two are defined identically.
The r6 release labeller is modelled separately: `labelR6` in `LabelR6.lean` (group 10f), with its
per-label claims in `labelR6_sound`.

Exact-real form. The floating-point verifiers are not formalized: their soundness is the hypothesis
`Sound` (one field per verifier, each a statement about the terminal data only). Following the round-5
review (A.1), the single "strongest label of F7, F3/F4, F2, F5, F6, F8" is split into two labellers
with two output types — a **status** (`Status`) and a **second-order report** (`Report`) — and a
claim per value (`Status.claim`, `Report.claim`).

* (i) `label_run_independent`, `label_sound_every_run`: both labels are functions of the terminal
  data `τ` (and of the verifiers' verdicts on `τ`), so any two runs reaching the same `τ` get the same
  labels, and the claims hold for every run — adversarial ones included — on which the verifiers are
  sound. The stop reason (iteration limit / numerical error / inexact) is recorded in `τ` and selects
  only among claim-free statuses (`status_claim_bearing_indep_stop`).
* (ii) `status_sound`, `report_sound`: for each label the exact proposition it implies.
* Disputes decided: `declared_counterexample` (a declared-convex report does NOT imply a global
  minimizer: the review is right, F2 "under the declaration" is false as stated) and
  `indicated_no_first_order` (an indicated report alone carries no first-order claim: the review is
  right for the report type; under the r5 labeller, which requires F1 for F5, the claim comes from the
  status — `optimal_indicated_kkt`).
-/

namespace QpKernelProofs

open scoped RealInnerProductSpace
open Classical

set_option linter.unusedSectionVars false

/-- Why a run stopped, as recorded in the result. Carries no claim. -/
inductive StopReason
  | iterationLimit
  | numericalError
  | inexact
  deriving DecidableEq

/-- The status (review A.1: a status type, separate from the evidence classes). -/
inductive Status
  | infeasible
  | optimal
  | iterationLimit
  | numericalError
  | inexact
  deriving DecidableEq

/-- The second-order report (review A.1: an evidence-class type). `certifiedStrict` is O1/O2,
`certifiedLocal` is O4, `convex` is a verified `C_cvx`, `declared` is the caller's declaration. -/
inductive Report
  | certifiedStrict
  | certifiedLocal
  | convex
  | declared
  | indicated
  | unverified
  deriving DecidableEq

/-- The verifiers' verdicts on the terminal data. -/
structure Verdicts where
  f1 : Bool
  farkas : Bool
  rankCert : Bool
  pdCert : Bool
  copCert : Bool
  cvx : Bool
  rankInd : Bool
  pdInd : Bool

/-- Terminal data `τ` (T-R2 r5 §1.3): the stored QP, the returned point and multipliers, the terminal
working set `W` and the set `Pset` on whose null space curvature is certified (`W` for O1, `W₊` for
O2), the O4 witness `Y`, the caller's declaration, the decoded Farkas system and vector, and the
recorded stop reason. -/
structure TerminalData (V ι α κE κI : Type*) [NormedAddCommGroup V] [InnerProductSpace ℝ V] where
  P : QProb V ι
  x : V
  μ : ι → ℝ
  W : Finset ι
  Pset : Set ι
  Y : ι → V
  declared : Bool
  sys : FSystem α κE κI
  yE : κE → ℝ
  yI : κI → ℝ
  stop : StopReason

variable {V ι α κE κI : Type*} [NormedAddCommGroup V] [InnerProductSpace ℝ V] [FiniteDimensional ℝ V]
  [Fintype ι] [Fintype α] [Fintype κE] [Fintype κI]

namespace TerminalData

variable (τ : TerminalData V ι α κE κI)

/-- `QP(r)` (T-CC §3.1, Lemma BW): the stored QP perturbed by the computed residuals. -/
noncomputable def QPr : QProb V ι := τ.P.perturbed τ.x τ.μ (τ.W : Set ι)

/-- **Verifier soundness** — the hypotheses that replace the floating-point verifiers. Each field
says what a `true` verdict guarantees about the terminal data; none mentions a run. Certified
curvature is sound only together with certified rank (T-R2 r5 §1.2: `e_M` contains `1/σ_lo`). The
Farkas verdict is Form A evaluated exactly on the decoded system. -/
structure Sound (v : Verdicts) : Prop where
  sym : τ.P.H.IsSymmetric
  f1 : v.f1 = true →
    (∀ i, i ∉ (τ.W : Set ι) →
      (i ∈ τ.P.E → ⟪τ.P.a i, τ.x⟫ = τ.P.b i) ∧ (i ∉ τ.P.E → τ.P.b i ≤ ⟪τ.P.a i, τ.x⟫)) ∧
    (∀ i, i ∉ τ.P.E → 0 ≤ τ.μ i) ∧ (∀ i, τ.μ i ≠ 0 → i ∈ (τ.W : Set ι))
  farkas : v.farkas = true → formA τ.sys τ.yE τ.yI = .certified
  pd : v.rankCert = true → v.pdCert = true →
    (∀ i ∈ τ.Pset, i ∉ τ.P.E → 0 < τ.μ i) ∧
    ∀ p, (∀ i ∈ τ.Pset, ⟪τ.P.a i, p⟫ = 0) → p ≠ 0 → 0 < ⟪p, τ.P.H p⟫
  cop : v.rankCert = true → v.copCert = true →
    τ.P.IsFgmY τ.W τ.Y ∧ (∀ k : V, (∀ i ∈ τ.W, ⟪τ.P.a i, k⟫ = 0) → 0 ≤ ⟪k, τ.P.H k⟫) ∧
    τ.P.ThetaCopositive τ.W τ.μ τ.Y
  cvx : v.cvx = true → ∀ p, 0 ≤ ⟪p, τ.P.H p⟫

end TerminalData

/-- The status labeller (T-R2 r5 §1.3 restricted to statuses): F7, else F1, else the recorded stop
reason. -/
def statusOf (v : Verdicts) (s : StopReason) : Status :=
  if v.farkas then .infeasible
  else if v.f1 then .optimal
  else match s with
    | .iterationLimit => .iterationLimit
    | .numericalError => .numericalError
    | .inexact => .inexact

/-- The report labeller: the strongest of F3, F4, F2 (verified), F2 (declared), F5, F6 whose verdicts
hold. The certified reports need F1 (their claims are about a KKT point); the indicated report does
not (S0 attaches it to any answer). -/
def reportOf (v : Verdicts) (declared : Bool) : Report :=
  if v.f1 && v.rankCert && v.pdCert then .certifiedStrict
  else if v.f1 && v.rankCert && v.copCert then .certifiedLocal
  else if v.cvx then .convex
  else if declared then .declared
  else if v.rankInd && v.pdInd then .indicated
  else .unverified

/-- The labeller: both labels from the terminal data and the verdicts on it. -/
def label (verify : TerminalData V ι α κE κI → Verdicts) (τ : TerminalData V ι α κE κI) :
    Status × Report :=
  (statusOf (verify τ) τ.stop, reportOf (verify τ) τ.declared)

/-- The exact claim of each status about the terminal data (F1, F7; none for F8). -/
def Status.claim (τ : TerminalData V ι α κE κI) : Status → Prop
  | .infeasible => ¬ ∃ x, τ.sys.Feasible x
  | .optimal => τ.QPr.KKT τ.x τ.μ
  | _ => True

/-- The exact claim of each report about the terminal data. -/
def Report.claim (τ : TerminalData V ι α κE κI) (v : Verdicts) : Report → Prop
  | .certifiedStrict => τ.QPr.KKT τ.x τ.μ ∧ τ.QPr.IsStrictLocalMin τ.x
  | .certifiedLocal => τ.QPr.KKT τ.x τ.μ ∧ τ.QPr.IsLocalMin τ.x
  | .convex => (∀ p, 0 ≤ ⟪p, τ.P.H p⟫) ∧ (τ.QPr.KKT τ.x τ.μ → τ.QPr.IsGlobalMin τ.x)
  | .declared => τ.declared = true ∧
      ((∀ p, 0 ≤ ⟪p, τ.P.H p⟫) → τ.QPr.KKT τ.x τ.μ → τ.QPr.IsGlobalMin τ.x)
  | .indicated => v.rankInd = true ∧ v.pdInd = true
  | .unverified => True

namespace TerminalData

variable {τ : TerminalData V ι α κE κI}

theorem QPr_H : τ.QPr.H = τ.P.H := rfl
theorem QPr_a : τ.QPr.a = τ.P.a := rfl
theorem QPr_E : τ.QPr.E = τ.P.E := rfl

theorem kkt_of_f1 {v : Verdicts} (hS : τ.Sound v) (h : v.f1 = true) : τ.QPr.KKT τ.x τ.μ := by
  obtain ⟨h1, h2, h3⟩ := hS.f1 h
  exact QProb.kkt_perturbed τ.P (τ.W : Set ι) h1 h2 h3

end TerminalData

/-- **Theorem LABEL (ii), statuses.** Each status implies its exact claim. Proved (statement under
review). -/
theorem status_sound (τ : TerminalData V ι α κE κI) (v : Verdicts) (hS : τ.Sound v) :
    (statusOf v τ.stop).claim τ := by
  unfold statusOf
  by_cases hf : v.farkas = true
  · simp only [hf, ↓reduceIte, Status.claim]
    exact theoremF_i τ.sys τ.yE τ.yI (hS.farkas hf)
  · by_cases h1 : v.f1 = true
    · simp only [hf, h1, ↓reduceIte, Status.claim, Bool.false_eq_true]
      exact TerminalData.kkt_of_f1 hS h1
    · simp only [hf, h1, Bool.false_eq_true, ↓reduceIte]
      cases τ.stop <;> trivial

/-- **Theorem LABEL (ii), reports.** Each report implies its exact claim. Proved (statement under
review). -/
theorem report_sound (τ : TerminalData V ι α κE κI) (v : Verdicts) (hS : τ.Sound v) :
    (reportOf v τ.declared).claim τ v := by
  have hsym : τ.QPr.H.IsSymmetric := hS.sym
  unfold reportOf
  by_cases hA : (v.f1 && v.rankCert && v.pdCert) = true
  · simp only [hA, ↓reduceIte, Report.claim]
    simp only [Bool.and_eq_true] at hA
    have hK := TerminalData.kkt_of_f1 hS hA.1.1
    obtain ⟨hpos, hpd⟩ := hS.pd hA.1.2 hA.2
    exact ⟨hK, QProb.strictLocalMin_of_pd_on_null hsym hK τ.Pset hpos hpd⟩
  simp only [hA, Bool.false_eq_true, ↓reduceIte]
  by_cases hB : (v.f1 && v.rankCert && v.copCert) = true
  · simp only [hB, ↓reduceIte, Report.claim]
    simp only [Bool.and_eq_true] at hB
    have hK := TerminalData.kkt_of_f1 hS hB.1.1
    obtain ⟨hY, hpsd, hcop⟩ := hS.cop hB.1.2 hB.2
    refine ⟨hK, QProb.fgm_3_6_sufficient hsym hK τ.W (fun i hi => (hS.f1 hB.1.1).2.2 i hi)
      (fun i hi => ?_) hY hpsd hcop⟩
    simp [TerminalData.QPr, QProb.perturbed, QProb.Active, hi]
  simp only [hB, Bool.false_eq_true, ↓reduceIte]
  by_cases hC : v.cvx = true
  · simp only [hC, ↓reduceIte, Report.claim]
    exact ⟨hS.cvx hC, fun hK => QProb.O3_globalMin hsym (hS.cvx hC) hK⟩
  simp only [hC, Bool.false_eq_true, ↓reduceIte]
  by_cases hD : τ.declared = true
  · simp only [hD, ↓reduceIte, Report.claim, true_and]
    exact fun hpsd hK => QProb.O3_globalMin hsym hpsd hK
  simp only [hD, Bool.false_eq_true, ↓reduceIte]
  by_cases hE : (v.rankInd && v.pdInd) = true
  · simp only [hE, ↓reduceIte, Report.claim]
    simpa [Bool.and_eq_true] using hE
  simp only [hE, Bool.false_eq_true, ↓reduceIte, Report.claim]

/-- **Theorem LABEL (i): run independence.** For ANY type of runs and ANY map from runs to their
terminal data, two runs with the same terminal data get the same labels. Proved (statement under
review). -/
theorem label_run_independent {Run : Type*} (terminal : Run → TerminalData V ι α κE κI)
    (verify : TerminalData V ι α κE κI → Verdicts) {r₁ r₂ : Run}
    (h : terminal r₁ = terminal r₂) : label verify (terminal r₁) = label verify (terminal r₂) := by
  rw [h]

/-- **Theorem LABEL, every run** (T-R2 r5 §1.3 "Statement", corrected per review A.1): for every run —
the transitions may be chosen by an adversary — whose terminal data the verifiers judge soundly, the
status claim and the report claim hold. No hypothesis mentions the run. Proved (statement under
review). -/
theorem label_sound_every_run {Run : Type*} (terminal : Run → TerminalData V ι α κE κI)
    (verify : TerminalData V ι α κE κI → Verdicts) (r : Run)
    (hS : (terminal r).Sound (verify (terminal r))) :
    (label verify (terminal r)).1.claim (terminal r) ∧
      (label verify (terminal r)).2.claim (terminal r) (verify (terminal r)) :=
  ⟨status_sound _ _ hS, report_sound _ _ hS⟩

/-- The stop reason selects only among claim-free statuses: whether the status is `optimal` or
`infeasible` does not depend on it. -/
theorem status_claim_bearing_indep_stop (v : Verdicts) (s s' : StopReason) :
    (statusOf v s = .optimal ↔ statusOf v s' = .optimal) ∧
      (statusOf v s = .infeasible ↔ statusOf v s' = .infeasible) := by
  unfold statusOf
  cases v.farkas <;> cases v.f1 <;> cases s <;> cases s' <;> simp

/-- **Corollary (weakest evidence)** (T-R2 r5 §1.3): a certified report used a CERTIFIED rank verdict
and F1; without a certified rank verdict the report is at most `convex`. -/
theorem certified_needs_rank (v : Verdicts) (d : Bool) :
    (reportOf v d = .certifiedStrict ∨ reportOf v d = .certifiedLocal) →
      v.rankCert = true ∧ v.f1 = true := by
  unfold reportOf
  cases v.f1 <;> cases v.rankCert <;> cases v.pdCert <;> cases v.copCert <;> cases v.cvx <;>
    cases d <;> cases v.rankInd <;> cases v.pdInd <;> simp

/-- Status `optimal` with any report gives F1 (in particular with `indicated`, as T-R2 r5 table 1.2's
row F5 intends). -/
theorem optimal_kkt (τ : TerminalData V ι α κE κI) (v : Verdicts) (hS : τ.Sound v)
    (h : statusOf v τ.stop = .optimal) : τ.QPr.KKT τ.x τ.μ := by
  have := status_sound τ v hS
  rwa [h] at this

/-! ### Disputes decided (review A.1) -/

/-- A one-variable unconstrained QP `q(x) = −x²/2`: not convex. -/
noncomputable def concaveQP : QProb ℝ (Fin 0) where
  c := 0
  H := -LinearMap.id
  a := Fin.elim0
  b := Fin.elim0
  E := ∅

/-- Terminal data at `x = 0` for `concaveQP` with the caller's declaration set. -/
noncomputable def declaredTau : TerminalData ℝ (Fin 0) (Fin 0) (Fin 0) (Fin 0) where
  P := concaveQP
  x := 0
  μ := Fin.elim0
  W := ∅
  Pset := ∅
  Y := Fin.elim0
  declared := true
  sys := ⟨0, 0, 0, 0, 0, 0, fun _ => none, fun _ => none⟩
  yE := Fin.elim0
  yI := Fin.elim0
  stop := .inexact

/-- Verdicts: F1 verified, nothing else. -/
def declaredVerdicts : Verdicts := ⟨true, false, false, false, false, false, false, false⟩

/-- **F2 "under the declaration" is FALSE as T-R2 r5 table 1.2 states it** (review A.1 vindicated):
sound verifiers, status `optimal`, report `declared`, and `x̂` is NOT a global minimizer of `QP(r)`.
The declared report's true claim is the conditional `Report.claim .declared`. -/
theorem declared_counterexample :
    declaredTau.Sound declaredVerdicts ∧ statusOf declaredVerdicts declaredTau.stop = .optimal ∧
      reportOf declaredVerdicts declaredTau.declared = .declared ∧
      ¬ declaredTau.QPr.IsGlobalMin declaredTau.x := by
  refine ⟨⟨?_, ?_, ?_, ?_, ?_, ?_⟩, rfl, rfl, ?_⟩
  · intro x y; simp [declaredTau, concaveQP]
  · intro _; exact ⟨fun i => i.elim0, fun i => i.elim0, fun i => i.elim0⟩
  · intro h; cases h
  · intro h; cases h
  · intro h; cases h
  · intro h; cases h
  · rintro ⟨-, hmin⟩
    have := hmin 1 (fun i => i.elim0)
    simp [declaredTau, TerminalData.QPr, QProb.perturbed, concaveQP, QProb.q, QProb.grad] at this
    norm_num at this

/-- A one-variable QP with one inequality row `x ≥ 1`, at the infeasible point `x = 0`. -/
noncomputable def rowQP : QProb ℝ (Fin 1) where
  c := 0
  H := 0
  a := fun _ => 1
  b := fun _ => 1
  E := ∅

/-- Terminal data with the row outside the working set and `x̂` violating it. -/
noncomputable def indicatedTau : TerminalData ℝ (Fin 1) (Fin 0) (Fin 0) (Fin 0) where
  P := rowQP
  x := 0
  μ := 0
  W := ∅
  Pset := ∅
  Y := 0
  declared := false
  sys := ⟨0, 0, 0, 0, 0, 0, fun _ => none, fun _ => none⟩
  yE := Fin.elim0
  yI := Fin.elim0
  stop := .inexact

/-- Verdicts: indicated rank and indicated curvature only (F1 fails). -/
def indicatedVerdicts : Verdicts := ⟨false, false, false, false, false, false, true, true⟩

/-- **An indicated report alone carries no first-order claim** (review A.1 vindicated for the report
type): sound verifiers, report `indicated`, status `inexact`, and `x̂` is not a KKT point of `QP(r)`
(it violates a non-working row). Under the r5 labeller, which gives F5 only together with F1, the
first-order claim comes from status `optimal` (`optimal_kkt`). -/
theorem indicated_no_first_order :
    indicatedTau.Sound indicatedVerdicts ∧
      statusOf indicatedVerdicts indicatedTau.stop = .inexact ∧
      reportOf indicatedVerdicts indicatedTau.declared = .indicated ∧
      ¬ indicatedTau.QPr.KKT indicatedTau.x indicatedTau.μ := by
  refine ⟨⟨?_, ?_, ?_, ?_, ?_, ?_⟩, rfl, rfl, ?_⟩
  · intro x y; simp [indicatedTau, rowQP]
  · intro h; cases h
  · intro h; cases h
  · intro h; cases h
  · intro h; cases h
  · intro h; cases h
  · rintro ⟨hF, -⟩
    have := (hF 0).2 (by simp [indicatedTau, TerminalData.QPr, QProb.perturbed, rowQP])
    simp [indicatedTau, TerminalData.QPr, QProb.perturbed, rowQP] at this
    linarith

end QpKernelProofs
