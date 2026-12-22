import GlobalizationProofs.SqpDriverTranscription

/-!
# The exits of the restoration phase in the SQP driver model

**Which exit keeps the restored point** (RS-11; code pin `907091f84`, the test is the same at
`22b0d355d`). A restoration that ends without a resume reports the restored point if the verdict
is a certified infeasibility, or if the point is no worse than the entry point; else the entry
point. `SubOut.status` is the status of the sub-solve, and a certified verdict comes only from a
sub-solve that ended `optimal`. Until 2026-12-22 the model asked for a sub-solve status
`infeasible` (`contracts/README.md`, correction 41).

* `exitState_certified`: a certified point is kept, also one that is worse than the entry point.
* `certified_exit_differs`: an answer on which the corrected and the former exit end at different
  points. `certified_can_be_worse` shows that such an answer is possible: the restoration minimizes
  the sum of the violations, the comparison reads the largest one.

**When the non-finite exit is taken** (RS-10, `NonFinExit`). **This part describes the code AFTER a
change that is decided and not merged yet** (2026-12-22); at the pins above one flag decides, and
every answer that is not finite takes that exit. After the change there are two flags, one for the
restored point's constraint data (`SubOut.rowsFin`), one for the objective and its gradient,
and with a missing objective the exit depends on whether the restoration claims infeasibility.
* `exitState_nonfin`, `exitState_general`: the writes of the two exits.
* `resumed_finite`, `claims_no_resume`: an answer with anything not finite never resumes, and
  neither does one that claims infeasibility.
* `nonFinExit_of_objFin`: with a finite objective the rule is the old one.
* `restoStep_second_ignores_objFin`: if the run over all rows follows, the objective of the first
  answer is not read.
* `missing_objective_exits`: the example above with a missing objective, with and without a claim.
The status and the reason that the parent reports, and the record of the excursion, are not part of
the model's state, so nothing is said about them here.

MODEL statements.
-/

namespace GlobalizationProofs

namespace SqpDriver

noncomputable section

open Classical

variable {σ : Sig} {cfg : Cfg}

/-! ## 1. A certified point is kept -/

/-- **RS-11, the certified verdict** (S:8877-8888): an answer that does not take the non-finite
exit, of a phase that was not stopped, whose sub-solve ended `optimal` and whose infeasibility was
certified, is reported with its own point and multipliers, whatever the comparison with the entry
point says. A certificate is taken only from a restoration that claims infeasibility, so `hf`
holds also when `f` is not finite, as long as the constraints are (`nonFinExit_of_claims`). MODEL
statement. -/
theorem exitState_certified (q : DState σ) (o : SubOut σ) {xr : Vec σ.n} (hx : o.xr = some xr)
    (hf : ¬ NonFinExit cfg o) (hs : o.stopped = false) (ho : o.status = .optimal)
    (hc : o.certified = true) :
    exitState cfg q o =
      { q with x := xr, lamE := o.lamE, lamI := o.lamI, atStart := false, latch := o.latch } := by
  simp [exitState, hx, hf, hs, ho, hc]

/-! ## 2. An example that ends differently before and after the correction -/

/-- `exitState` as it stood before the correction, with `status = infeasible`. It is kept for the
example only. Its one flag is read as the conjunction of the two. -/
def exitStateFormer (s : DState σ) (o : SubOut σ) : DState σ :=
  let keep : Prop := o.stopped = false ∧
    (o.status = .infeasible ∧ o.certified = true ∨ o.noWorse = true)
  let nonFin : DState σ :=
    if o.stopped = true then { s with latch := o.latch }
    else { s with lamE := 0, lamI := 0, latch := o.latch }
  match o.xr with
  | some xr =>
    if o.rowsFin = false ∨ o.objFin = false then nonFin
    else if keep then
      { s with x := xr, lamE := o.lamE, lamI := o.lamI, atStart := false, latch := o.latch }
    else { s with latch := o.latch }
  | none => nonFin

/-- One variable and the three equality rows `x = 0`, `x = 0`, `x = 1`. The other carriers are
trivial. -/
def rxSig : Sig where
  n := 1
  me := 3
  mi := 0
  Bundle := Unit
  QpCtx := Unit
  Eqb := Unit
  Seed := Unit
  FP := Unit
  Best := Unit
  clamp := id

/-- The sum of the violations of the three rows, which the restoration minimizes. -/
def rxSum (x : ℝ) : ℝ := |x| + |x| + |x - 1|

/-- The largest violation, which the comparison with the entry point reads. -/
def rxMax (x : ℝ) : ℝ := max |x| |x - 1|

/-- `x = 0` minimizes the sum of the violations, the sum there is `1`, and the largest violation is
larger there than at `x = 1/2`. So a certified point can be worse than the entry point in the
measure of the comparison. -/
theorem certified_can_be_worse :
    (∀ x, rxSum 0 ≤ rxSum x) ∧ rxSum 0 = 1 ∧ rxMax (1 / 2) < rxMax 0 := by
  refine ⟨fun x => ?_, by norm_num [rxSum], ?_⟩
  · have h1 := abs_sub_abs_le_abs_sub (1 : ℝ) x
    rw [abs_one, abs_sub_comm] at h1
    have h2 := abs_nonneg x
    simp only [rxSum, abs_zero, zero_sub, abs_neg, abs_one]
    linarith
  · have h : |(1 / 2 : ℝ) - 1| = 1 / 2 := by rw [abs_sub_comm, abs_of_pos] <;> norm_num
    simp only [rxMax, abs_zero, zero_sub, abs_neg, abs_one, h]
    norm_num [abs_of_pos]

/-- The requester's state at the entry point `x = 1/2`, where the sum of the violations is `3/2`.
The objective is `0`. -/
def rxEntry : DState rxSig :=
  { iter := 0, x := fun _ => 1 / 2, lamE := 0, lamI := 0,
    ev := ⟨.val (0 : ℝ), .val ((3 / 2 : ℝ) : EReal), true, ()⟩, Δ := ((1 : ℝ) : Radius),
    funnel := ⟨100, 100, false, true, false⟩, rej := 0, counted := 0, qpFail := 0, rungs := ∅,
    pending := none, fp := none, stale := false, haveSeed := false, atStart := true,
    started := true, seed := (), qp := (), resto := ⟨0, 0, false⟩, stepsAccepted := 0,
    spentResto := 0, rollback := none, fs := none, eqb := (), latch := ⟨false, false, false⟩,
    best := () }

/-- The answer of a sub-solve that ended `optimal` at `x = 0` with a certificate: the three
multipliers `(1/2, 1/2, −1)` lie in `[−1, 1]`, that of the violated row is the sign of its residual,
and with the gradients `1, 1, 1` of the rows they add up to `0`. The point is worse than the entry
point in the largest violation, `1` against `1/2`. -/
def rxCert : SubOut rxSig :=
  { status := .optimal, xr := some fun _ => 0,
    evr := ⟨.val (0 : ℝ), .val ((1 : ℝ) : EReal), true, ()⟩, rowsFin := true,
    objFin := true, feasR := .val ((1 : ℝ) : EReal), boxR := .val ((0 : ℝ) : EReal),
    hR := .val ((1 : ℝ) : EReal), pricedFeas := .val ((1 : ℝ) : EReal), stalled := false,
    certified := true, stopped := false, r3 := false, noWorse := false, spent := 1,
    lamE := ![1 / 2, 1 / 2, -1], lamI := 0, latch := ⟨false, false, false⟩ }

/-- **The two exits differ on this answer**: the corrected one reports the certified point `x = 0`
with its multipliers, as the code does, the former one went back to the entry point `x = 1/2`. -/
theorem certified_exit_differs :
    (exitState cfg rxEntry rxCert).x = (fun _ => 0) ∧
      (exitState cfg rxEntry rxCert).lamE = ![1 / 2, 1 / 2, -1] ∧
      (exitStateFormer rxEntry rxCert).x = (fun _ => 1 / 2) ∧
      (exitStateFormer rxEntry rxCert).lamE = 0 := by
  have h := exitState_certified (cfg := cfg) rxEntry rxCert rfl (by simp [NonFinExit, rxCert]) rfl
    rfl rfl
  have h' : exitStateFormer rxEntry rxCert = { rxEntry with latch := rxCert.latch } := by
    simp [exitStateFormer, rxCert]
  rw [h, h']
  exact ⟨rfl, rfl, rfl, rfl⟩

/-! ## 3. The non-finite exit (RS-10, after the decided change) -/

/-- With a finite objective the rule is that of the one flag: the non-finite exit is taken if and
only if the point or its constraint data are not finite. -/
theorem nonFinExit_of_objFin {o : SubOut σ} (h : o.objFin = true) :
    NonFinExit cfg o ↔ o.xr = none ∨ o.rowsFin = false := by
  simp [NonFinExit, h]

/-- An answer that claims infeasibility takes the non-finite exit only for its point or its
constraint data, whatever its objective is. -/
theorem nonFinExit_of_claims {o : SubOut σ} (h : Claims cfg o) :
    NonFinExit cfg o ↔ o.xr = none ∨ o.rowsFin = false := by
  simp [NonFinExit, h]

/-- An answer that claims infeasibility never passes the resume gate. -/
theorem claims_no_resume {o : SubOut σ} {hIn : Rd} (h : Claims cfg o) : ¬ ResumeGate cfg hIn o := by
  obtain ⟨h1, h2, h3⟩ := h
  rintro ⟨-, -, -, hf | ⟨-, -, -, -, hr⟩⟩
  · exact h3 hf
  · rcases hr with hr | hr | ⟨hr, -⟩ | ⟨-, hr⟩
    · simp [h1] at hr
    · simp [h1] at hr
    · simp [h1] at hr
    · exact hr h2

/-- An answer that passes the resume gate does not take the non-finite exit. -/
theorem resumeGate_not_nonFin {o : SubOut σ} {hIn : Rd} (h : ResumeGate cfg hIn o) :
    ¬ NonFinExit cfg o := by
  obtain ⟨h1, ⟨h2, h3⟩, -⟩ := h
  rintro (h | h | ⟨h, -⟩)
  · simp [h] at h1
  · simp [h] at h2
  · simp [h] at h3

/-- **An answer with anything not finite never resumes** (RS-7 with RS-10): the answer that a resume
installs, the first or that of the run over all rows, has a point, both flags true, and it does not
claim infeasibility. The state after the resume is the one that `resumeState` makes of this answer.
"Finite" means the two flags, not the values in `evr`. MODEL statement. -/
theorem resumed_finite {s s' : DState σ} {o₁ o₂ : SubOut σ}
    (h : restoStep cfg s o₁ o₂ = .resumed s') :
    ∃ q o, (q = admitState s false o₁ ∧ o = o₁ ∨
        q = admitState (admitState s false o₁) true o₂ ∧ o = o₂) ∧
      o.xr = some s'.x ∧ o.rowsFin = true ∧ o.objFin = true ∧ ¬ Claims cfg o ∧
      s' = resumeState cfg q o s'.x := by
  by_cases hr : RefuseEntry cfg s false ∨ RefuseBudget cfg s
  · rw [restoStep_refuse hr] at h
    cases h
  · rw [not_or] at hr
    obtain ⟨q, o, x, hq, ⟨hg, hx, he⟩ | he⟩ :=
      restoStep_admitted (o₁ := o₁) (o₂ := o₂) hr.1 hr.2 <;> rw [he] at h <;> cases h
    exact ⟨q, o, hq, hx, hg.2.1.1, hg.2.1.2, fun hc => claims_no_resume hc hg, rfl⟩

/-- **RS-10, the writes of the non-finite exit** (S:8487-8515): the point does not move; the
multipliers are `0`, but for a stopped phase, which gets back the entry point's (RS-15); the latch
is the sub-solve's. They are the same for both reasons to take this exit. MODEL statement. -/
theorem exitState_nonfin (q : DState σ) {o : SubOut σ} (h : NonFinExit cfg o) :
    exitState cfg q o =
      if o.stopped = true then { q with latch := o.latch }
      else { q with lamE := 0, lamI := 0, latch := o.latch } := by
  cases hx : o.xr <;> simp [exitState, hx, h]

/-- **The writes of the general exit** (RS-11, S:8654-8902), for every answer that does not take
the non-finite exit, a missing objective with a claim of infeasibility included: the restored
point with the sub-solve's multipliers, if the phase was not stopped and the point is certified or
no worse than the entry point; else the entry point with its own multipliers. MODEL statement. -/
theorem exitState_general (q : DState σ) {o : SubOut σ} {xr : Vec σ.n} (hx : o.xr = some xr)
    (h : ¬ NonFinExit cfg o) :
    exitState cfg q o =
      if o.stopped = false ∧ (o.status = .optimal ∧ o.certified = true ∨ o.noWorse = true) then
        { q with x := xr, lamE := o.lamE, lamI := o.lamI, atStart := false, latch := o.latch }
      else { q with latch := o.latch } := by
  simp [exitState, hx, h]

/-- **If the run over all rows follows, the objective of the first answer is not read** (RS-13): a
first answer with finite constraint data and the continuation bit gives the same result with either
value of its objective flag. MODEL statement. -/
theorem restoStep_second_ignores_objFin (s : DState σ) {o₁ : SubOut σ} (o₂ : SubOut σ)
    (hf : o₁.rowsFin = true) (h3 : o₁.r3 = true) (b : Bool) :
    restoStep cfg s { o₁ with objFin := b } o₂ = restoStep cfg s o₁ o₂ := by
  cases hx : o₁.xr with
  | none => simp [restoStep, hx, exitState, admitState]
  | some x => simp [restoStep, hx, hf, h3, admitState]

/-- The entry state of the example with multipliers that are not `0`. -/
def rxEntryOne : DState rxSig := { rxEntry with lamE := ![1, 1, 1] }

/-- **The example with a missing objective**, from an entry state with the multipliers `(1, 1, 1)`.
The certified answer of the example above, with `f` not finite, claims infeasibility for every
feasibility tolerance below `1/2`, and the exit is the general one: the point `x = 0` with its
multipliers. If the same sub-solve ends at its iteration limit, there is no claim, and the exit is
the non-finite one: the entry point `x = 1/2` with multipliers `0`, also if the restored point is no
worse. The last two lines are the same end at the iteration limit with a finite objective and a worse
point: the general exit goes back to the entry point and keeps its multipliers. (An exit does not
read `evr`, so its values are left as they were.) -/
theorem missing_objective_exits (h1 : cfg.feasTol < 1 / 2) (b : Bool) :
    (exitState cfg rxEntryOne { rxCert with objFin := false }).x = (fun _ => 0) ∧
      (exitState cfg rxEntryOne { rxCert with objFin := false }).lamE = ![1 / 2, 1 / 2, -1] ∧
      (exitState cfg rxEntryOne
        { rxCert with objFin := false, status := .iterLimit, noWorse := b }).x = (fun _ => 1 / 2) ∧
      (exitState cfg rxEntryOne
        { rxCert with objFin := false, status := .iterLimit, noWorse := b }).lamE = 0 ∧
      (exitState cfg rxEntryOne { rxCert with status := .iterLimit }).x = (fun _ => 1 / 2) ∧
      (exitState cfg rxEntryOne { rxCert with status := .iterLimit }).lamE = ![1, 1, 1] := by
  have hc : Claims cfg { rxCert with objFin := false } := by
    refine ⟨rfl, ⟨_, rfl, EReal.coe_lt_coe_iff.mpr (by linarith)⟩, ?_⟩
    rintro ⟨r, hr, hle⟩
    simp only [rxCert, Rd.val.injEq] at hr
    subst hr
    have := EReal.coe_le_coe_iff.mp hle
    linarith
  have hn : ¬ NonFinExit cfg { rxCert with objFin := false } := by
    rw [nonFinExit_of_claims hc]
    simp [rxCert]
  have e1 := exitState_certified rxEntryOne { rxCert with objFin := false } rfl hn rfl rfl rfl
  have h2 : NonFinExit cfg { rxCert with objFin := false, status := .iterLimit, noWorse := b } :=
    Or.inr (Or.inr ⟨rfl, fun h => by cases h.1⟩)
  have e3 : exitState cfg rxEntryOne { rxCert with status := .iterLimit } =
      { rxEntryOne with latch := rxCert.latch } := by
    simp [exitState, NonFinExit, rxCert]
  rw [e1, exitState_nonfin rxEntryOne h2, e3]
  exact ⟨rfl, rfl, rfl, rfl, rfl, rfl⟩

end

end SqpDriver

end GlobalizationProofs
