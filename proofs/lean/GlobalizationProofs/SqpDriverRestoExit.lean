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

MODEL statements.
-/

namespace GlobalizationProofs

namespace SqpDriver

noncomputable section

open Classical

variable {σ : Sig}

/-! ## 1. A certified point is kept -/

/-- **RS-11, the certified verdict** (S:8877-8888): a finite answer of a phase that was not stopped,
whose sub-solve ended `optimal` and whose infeasibility was certified, is reported with its own
point and multipliers, whatever the comparison with the entry point says. MODEL statement. -/
theorem exitState_certified (q : DState σ) (o : SubOut σ) {xr : Vec σ.n} (hx : o.xr = some xr)
    (hf : o.kktFin = true) (hs : o.stopped = false) (ho : o.status = .optimal)
    (hc : o.certified = true) :
    exitState q o =
      { q with x := xr, lamE := o.lamE, lamI := o.lamI, atStart := false, latch := o.latch } := by
  simp [exitState, hx, hf, hs, ho, hc]

/-! ## 2. An example that ends differently before and after the correction -/

/-- `exitState` as it stood before the correction, with `status = infeasible`. It is kept for the
example only. -/
def exitStateFormer (s : DState σ) (o : SubOut σ) : DState σ :=
  let keep : Prop := o.kktFin = true ∧ o.stopped = false ∧
    (o.status = .infeasible ∧ o.certified = true ∨ o.noWorse = true)
  let nonFin : DState σ :=
    if o.stopped = true then { s with latch := o.latch }
    else { s with lamE := 0, lamI := 0, latch := o.latch }
  match o.xr with
  | some xr =>
    if o.kktFin = false then nonFin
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
    evr := ⟨.val (0 : ℝ), .val ((1 : ℝ) : EReal), true, ()⟩, kktFin := true,
    feasR := .val ((1 : ℝ) : EReal), boxR := .val ((0 : ℝ) : EReal),
    hR := .val ((1 : ℝ) : EReal), pricedFeas := .val ((1 : ℝ) : EReal), stalled := false,
    certified := true, stopped := false, r3 := false, noWorse := false, spent := 1,
    lamE := ![1 / 2, 1 / 2, -1], lamI := 0, latch := ⟨false, false, false⟩ }

/-- **The two exits differ on this answer**: the corrected one reports the certified point `x = 0`
with its multipliers, as the code does, the former one went back to the entry point `x = 1/2`. -/
theorem certified_exit_differs :
    (exitState rxEntry rxCert).x = (fun _ => 0) ∧
      (exitState rxEntry rxCert).lamE = ![1 / 2, 1 / 2, -1] ∧
      (exitStateFormer rxEntry rxCert).x = (fun _ => 1 / 2) ∧
      (exitStateFormer rxEntry rxCert).lamE = 0 := by
  have h := exitState_certified rxEntry rxCert rfl rfl rfl rfl rfl
  have h' : exitStateFormer rxEntry rxCert = { rxEntry with latch := rxCert.latch } := by
    simp [exitStateFormer, rxCert]
  rw [h, h']
  exact ⟨rfl, rfl, rfl, rfl⟩

end

end SqpDriver

end GlobalizationProofs
