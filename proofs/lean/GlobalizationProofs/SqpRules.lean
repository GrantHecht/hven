import Mathlib

/-!
# The rules of the SQP loop, and what each guarantee needs of them

A rule of the code is a named hypothesis on a run or on its end. A guarantee is a statement that
takes only the rules it needs. So each theorem says which rules carry the guarantee, and the
countermodels say what the rules do not give. The code is `src/sqp/sqp_solver.cpp` with the exact
Hessian and the active-set kernel alone (`kernel_alone`), pinned at `550bcbccf`; the rules
name their functions.

Proved from rules that the code has:
* `noWrongOptimal`, `noWrongInfeasible`, `noWrongCertificate`: the words of the end;
* `fewHalvings`, `stayEnds`: how long `x` can stand;
* `resumesEnd`, `ladderEnds`, `openStepsApproach`: restorations and the elastic ladder;
* `acceptanceDescends`, `riseOnlyByLostSign`: what an accepted step gives.

What the rules do NOT give (section 9), each with a run or an end:
* `stays_for_ever_as_coded`: `x` can stand until a limit of the solve ends the run. Subproblems that
  fail, whose last point is judged and refused, empty the list of the subproblems asked, and an
  answered one allows the next cold start. The comment at `take_left_end` says so too;
* `rise_as_coded`: from a point that meets the rows a step can raise `f`;
* `returns_as_coded`: an accepted point can come back;
* `infeasible_on_rounding`: without exact second derivatives the word "infeasible" can rest on a
  violation that is rounding;
* `sum_is_not_enough`: the limit of the rule for open steps of the ladder.
They were made up from the rules; no runs of the solver were searched for them. The three theorems
whose hypotheses contain a name with `_notInCode` say which further rule would close the gap.

**Gaps.** That the code has the rules was read in it and is not proved. Exact real arithmetic; where
rounding enters, it is a hypothesis with its own name. The `zero_step` test requires an inactive
region and a largest entry at most `qp_no_motion_tol` with `qp.feasibility_tol` as its tolerance
input. It can finish, hand off the equality basis or request restoration. The commits made
without a judgement on that path are `zeroStep` if `x` stays fixed and `drift` if it moves.
A drift counts as movement in `StayEnds`. The model gives no bound on the change in `f`,
the violation or `x` across a chain of drifts. Not modelled: full steps after a warm start, a quasi-Newton Hessian, the other QP engines,
"acceptable", the limits of the solve, the inside of a restoration phase (one return or stop here),
and convergence. What else the code does between two majors is listed at `Frame`.
-/

namespace GlobalizationProofs.SqpRules

/-! ### 1. The model -/

/-- Where the step of a major comes from: the QP itself (also its correction, which is judged with
the promise of the QP's own step), the elastic ladder, or the last point of a failed solve. -/
inductive Source
  | main | ladder | lastPoint

/-- Why the ladder offers its step: the caller-unit violation bound passes, the approach test
passes, or the model of `f` promises a fall at an eligible iterate. -/
inductive Offer
  | closed | approach | promise

/-- What one major ends with. `zeroStep` and `drift` are unjudged commits on the `zero_step`
path in `run_major`. The first leaves `x` fixed while adopting the multipliers, and the second
moves `x`. Both require a region-unlimited step within `qp_no_motion_tol`, computed from its
norm and `qp.feasibility_tol`. The same test can instead finish, hand off the equality basis
or request restoration.
`rung`: the QP gave no usable answer and is asked again, in a smaller region or from a cold start.
`resume`: a restoration phase hands a point back. `stop`: the solve ends here. -/
inductive Act
  | acceptF | acceptH | zeroStep | drift | reject | rung | resume | stop
  deriving DecidableEq

/-- The numbers of the code: tolerance, least radius, the constants of the funnel, the useful share
of the ladder, the cap on restorations. -/
structure Const where
  tol : ℝ
  rmin : ℝ
  sigma : ℝ
  delta : ℝ
  beta : ℝ
  kappa : ℝ
  share : ℝ
  maxResumes : ℕ

/-- What the guarantees ask of the numbers. -/
structure Const.Valid (c : Const) : Prop where
  tol_pos : 0 < c.tol
  rmin_pos : 0 < c.rmin
  sigma_pos : 0 < c.sigma
  delta_pos : 0 < c.delta
  beta_pos : 0 < c.beta
  beta_lt : c.beta < 1
  kappa_pos : 0 < c.kappa
  kappa_lt : c.kappa < 1
  share_pos : 0 < c.share

/-- Exact model of the solver-unit readings of `run_elastic_ladder` on the kernel-only
approach path. Both branches use the box-clipped zero step `p_ref` as reference
(`build_elastic_subproblem`). With omitted equality rows, `allRows` compares the linearized
violation over all model rows at `p_ref` and at the trial step. Otherwise `relaxedRows` compares
the violation of the relaxed rows at `p_ref` with the rung's slack sum plus augmented-row
residual sum at the trial. The C++ sums are rounded, and the all-row branch requires both
readings to be available. -/
inductive LadderApproach
  | allRows (reference trial : ℝ)
  | relaxedRows (reference bound : ℝ)

/-- The ladder's reference reading at `p_ref`. -/
def LadderApproach.baseline : LadderApproach → ℝ
  | .allRows reference _ | .relaxedRows reference _ => reference

/-- The ladder's trial reading, a violation in one branch and a bound in the other. -/
def LadderApproach.stepReading : LadderApproach → ℝ
  | .allRows _ trial | .relaxedRows _ trial => trial

/-- A run, one entry for each major. `Q` holds a subproblem with its start, bit for bit. The answer
of the QP includes `trial`, `mult` and `pred`.

The funnel reads `h`, the row violation sum in the solver's units. `hRow` is the largest row
or bound violation in those units. The ladder separately reads `ladderApproach` for reduction
and `linUserBound` for closure. The latter models the sum of the slack magnitudes and the
augmented-row violations in caller units (solver units when unscaled), over the QP's retained rows.

`radius` is the finite stored radius. `region` is the window the QP gets: the stored radius
capped at `qp.trust_region_radius` if that option is smaller (it is infinite by default).

Two numbers for the fall of the model of `f`: `pred` is the rounded one of the step as it is tried,
cut at the variable bounds; the funnel reads it. `fall` is the exact one of the kernel's own step.

`inBox`: `x` meets its bounds (always so by default; an option leaves the start where it is).
`leftEnd`: the major actually adopts the prices returned by `take_left_end`.
`lastRefused`: the last point of a failed solve was judged and refused, recorded separately from
`act`, the major's ending action. `callerRefused`: the test of the major passed in the solver's
units and failed in the caller's. -/
structure Run (X Y Q : Type*) where
  f : X → ℝ
  h : X → ℝ
  h_nonneg : ∀ z, 0 ≤ h z
  hRow : X → ℝ
  x : ℕ → X
  y : ℕ → Y
  radius : ℕ → ℝ
  region : ℕ → ℝ
  width : ℕ → ℝ
  qp : ℕ → Q
  src : ℕ → Source
  offer : ℕ → Offer
  trial : ℕ → X
  mult : ℕ → Y
  pred : ℕ → ℝ
  fall : ℕ → ℝ
  ladderApproach : ℕ → LadderApproach
  linUserBound : ℕ → ℝ
  inBox : ℕ → Prop
  leftEnd : ℕ → Prop
  lastRefused : ℕ → Prop
  callerRefused : ℕ → Prop
  act : ℕ → Act

variable {X Y Q : Type*}

/-- `x` stands at major `k`. A `drift` moves it. -/
def Run.Stays (R : Run X Y Q) (k : ℕ) : Prop :=
  R.act k = .zeroStep ∨ R.act k = .reject ∨ R.act k = .rung

/-- A judged step is taken. -/
def Run.Accepts (R : Run X Y Q) (k : ℕ) : Prop := R.act k = .acceptF ∨ R.act k = .acceptH

/-- The step of the major is judged, or committed without a judgement. -/
def Run.Tried (R : Run X Y Q) (k : ℕ) : Prop :=
  R.Accepts k ∨ R.act k = .reject ∨ R.act k = .zeroStep ∨ R.act k = .drift

/-- What every version of the loop does, whatever its rules. No rule raises the radius while `x`
stands. The code does more in the places below, and there a run ends, or is read from there on:
* the check at an optimal end starts from the first radius, once for each end (`ask_at_end`);
* the first shrink from infinity sets the stored radius to `trust_region_max`
  (`shrunk_radius`), and the modeled run starts anew there;
* a step was accepted and the derivatives at its end are not finite: the next major takes it back,
  with the point, the multipliers and the width before it and a smaller radius
  (`roll_back_nonfinite_step`);
* where only price times distance of the bounds keeps `x` from passing the test, variables are moved
  onto their bounds, by at most the feasibility tolerance (`try_move_onto_bounds`);
* an end that was kept and is returned after all brings back its point, radius and width, and the
  solve ends (`put_back_end`);
* a point outside its bounds by rounding is moved into them if the Hessian or a Jacobian is not
  finite there (`outside_box_by_rounding`).
Not covered: the full-step mode after a warm start, where the funnel is not asked. Nothing is said
here of a `drift`. -/
structure Frame (R : Run X Y Q) : Prop where
  stays_x : ∀ k, R.Stays k → R.x (k + 1) = R.x k
  stays_radius : ∀ k, R.Stays k → R.radius (k + 1) ≤ R.radius k
  stays_width : ∀ k, R.Stays k → R.width (k + 1) = R.width k
  moves : ∀ k, R.Accepts k → R.x (k + 1) = R.trial k
  width_pos : ∀ k, 0 < R.width k

/-! ### 2. Rules of the step -/

/-- An f-type step (`FunnelStrategy::judge`): the promise is large against the violation, `f` falls
by a share of it, and the width of the funnel stays. -/
def FunnelF (c : Const) (R : Run X Y Q) : Prop :=
  ∀ k, R.act k = .acceptF → c.delta * R.h (R.x k) ^ 2 ≤ R.pred k ∧
    R.f (R.x (k + 1)) ≤ R.f (R.x k) - c.sigma * R.pred k ∧ R.width (k + 1) = R.width k

/-- An h-type step: the promise is small, the violation is below a share of the width, and the
width shrinks. -/
def FunnelH (c : Const) (R : Run X Y Q) : Prop :=
  ∀ k, R.act k = .acceptH → R.pred k < c.delta * R.h (R.x k) ^ 2 ∧
    R.h (R.x (k + 1)) ≤ c.beta * R.width k ∧
    R.width (k + 1) = (1 - c.kappa) * R.h (R.x (k + 1)) + c.kappa * R.width k

/-- The kernel's answer is compared with the zero step (`KernelQpAdapter`), exactly: where that
meets the rows and the bounds, a step whose model value is above the value at 0 is not handed out.
This speaks of `fall`, not of the `pred` that the funnel reads. -/
def NotWorseThanZero (R : Run X Y Q) : Prop :=
  ∀ k, R.src k = .main → R.Tried k → R.inBox k → R.h (R.x k) = 0 → 0 ≤ R.fall k

/-- NOT IN THE CODE: the number that the funnel reads has the sign of the exact one. Two things can
change it: rounding, and the cut at the bounds, which comes after the comparison. -/
def PromiseKeepsSign_notInCode (R : Run X Y Q) : Prop :=
  ∀ k, R.src k = .main → R.Tried k → R.h (R.x k) = 0 → 0 ≤ R.fall k → 0 ≤ R.pred k

/-- The gate of the last point of a failed solve (`run_major`), its half for a feasible iterate. For
a violation above 0 and within the tolerance it is not so on a scaled solve. -/
def LastPointPromises (R : Run X Y Q) : Prop :=
  ∀ k, R.src k = .lastPoint → R.Tried k → R.inBox k → R.h (R.x k) = 0 → 0 < R.pred k

/-- Where `x` meets its bounds, the ladder runs only if the zero step misses a row: after an exact
proof that the QP is infeasible, or after a failed solve at a violated iterate. Where `x` misses a
bound it can run with every row met: the violation that lets it run counts the bounds as well. -/
def LadderOffRows (R : Run X Y Q) : Prop :=
  ∀ k, R.src k = .ladder → R.inBox k → 0 < R.h (R.x k)

/-- NOT IN THE CODE, which takes `0 ≤ pred` at a feasible iterate. To write `<` in the switching
test is no cure: the step then falls to the h-type test, which does not look at `f`. A step with
`pred ≤ 0` at `h = 0` would have to be rejected. -/
def StrictPromise_notInCode (R : Run X Y Q) : Prop := ∀ k, R.act k = .acceptF → 0 < R.pred k

/-! ### 3. Rules of the ladder -/

/-- The weight starts at 100 or above, and each rung multiplies it by 10, up to 10^8
(`run_elastic_ladder`). -/
def WeightGrows (rho : ℕ → ℝ) : Prop :=
  100 ≤ rho 0 ∧ ∀ j, rho (j + 1) = min (10 * rho j) (10 ^ 8)

/-- No rung follows one at the largest weight; `n` is the number of rungs. -/
def StopAtCap (rho : ℕ → ℝ) (n : ℕ) : Prop := ∀ j, j + 1 < n → rho j < 10 ^ 8

/-- The `closed` reading of an optimal rung in `run_elastic_ladder` thresholds the sum of
caller-unit slack magnitudes and augmented-row violations. This is the exact-sum model of the
rounded report. Equality rows set aside as dependent are outside that sum. -/
def ClosedMeansMet (c : Const) (R : Run X Y Q) : Prop :=
  ∀ k, R.src k = .ladder → R.Tried k → R.offer k = .closed → R.linUserBound k ≤ c.tol

/-- The true linearized violation of the retained rows is within tolerance when the closing bound
is read exactly. For each row, `r` is its original residual and `s` is its signed slack contribution
in caller units, so the augmented residual is `r + s`. Both index types range over retained rows.
The premise `hReading` identifies the exact sum represented by `linUserBound`; it does not certify
the accuracy of the C++ sums. -/
theorem closed_retained_rows {E I : Type*} [Fintype E] [Fintype I] {c : Const} {R : Run X Y Q}
    {k : ℕ} {re se : E → ℝ} {ri si : I → ℝ} (hClose : ClosedMeansMet c R)
    (hLadder : R.src k = .ladder) (hTried : R.Tried k) (hOffer : R.offer k = .closed)
    (hReading : R.linUserBound k =
      (∑ e, (|se e| + |re e + se e|)) + (∑ i, (|si i| + max 0 (ri i + si i)))) :
    (∑ e, |re e|) + (∑ i, max 0 (ri i)) ≤ c.tol := by
  have he : (∑ e, |re e|) ≤ ∑ e, (|se e| + |re e + se e|) := by
    apply Finset.sum_le_sum
    intro e _
    have h := abs_sub (re e + se e) (se e)
    rw [add_sub_cancel_right] at h
    simpa only [add_comm] using h
  have hi : (∑ i, max 0 (ri i)) ≤ ∑ i, (|si i| + max 0 (ri i + si i)) := by
    apply Finset.sum_le_sum
    intro i _
    exact max_le (add_nonneg (abs_nonneg _) (le_max_left _ _))
      (by linarith [neg_abs_le (si i), le_max_right 0 (ri i + si i)])
  have hBound := hClose k hLadder hTried hOffer
  rw [hReading] at hBound
  exact (add_le_add he hi).trans hBound

/-- An open rung offered on the kernel-only approach path passes the strict useful-fall comparison
in `run_elastic_ladder`. Both readings come from `LadderApproach`; in particular the reference
is the box-clipped `p_ref` and the relaxed-row branch reads a bound at the trial. -/
def UsefulShare (c : Const) (R : Run X Y Q) : Prop :=
  ∀ k, R.src k = .ladder → R.Tried k → R.offer k = .approach →
    let reading := R.ladderApproach k
    c.share * min 1 (R.region k) * reading.baseline < reading.baseline - reading.stepReading

/-- A step is offered for the model of `f` alone only at an iterate that is feasible in the units of
the SOLVE (`promise_counts`): there no row or bound is off by more than the tolerance. Their sum may
be, and on a scaled solve a row in the units of the user. -/
def PromiseOnlyFeasible (c : Const) (R : Run X Y Q) : Prop :=
  ∀ k, R.src k = .ladder → R.Tried k → R.offer k = .promise → R.hRow (R.x k) ≤ c.tol

/-! ### 4. Rules of the radius and of the loop -/

/-- `rejected_radius` at a rejected step halves the finite stored radius, or shrinks it further
with `trust_region_shrink_to_step`. The effective window can stay capped. A rejected check at an
optimal end can keep the stored radius when the proposed shrink would cross the floor, then stop
in the next major. After a first shrink from infinity to `trust_region_max`, start a new modeled
run. -/
def HalveOnReject (R : Run X Y Q) : Prop :=
  ∀ k, R.act k = .reject → R.radius (k + 1) ≤ R.radius k / 2 ∨
    (R.radius (k + 1) = R.radius k ∧ R.act (k + 1) = .stop)

/-- When the major actually adopts the kernel's left-end prices (`take_left_end` succeeds), the
finite stored radius is at most half its old value. The effective window can stay capped.
A first shrink from infinity is the restart described at `Frame`. -/
def LeftEndHalves (R : Run X Y Q) : Prop :=
  ∀ k, R.leftEnd k → R.radius (k + 1) ≤ R.radius k / 2

/-- A shrink below the least radius is not made: such a major is a `resume` or a `stop`. -/
def FloorAsks (c : Const) (R : Run X Y Q) : Prop := ∀ k, c.rmin ≤ R.radius k

/-- After a failed solve one smaller region and one cold start, each once until a QP is answered
(`choose_retry_rung` with the active-set kernel alone). -/
def RungsOnce (R : Run X Y Q) : Prop :=
  ∀ k, ¬(R.act k = .rung ∧ R.act (k + 1) = .rung ∧ R.act (k + 2) = .rung)

/-- With no step judged in between, the second repetition of a subproblem ends the solve
(`repeats_asked_subproblem`, `AskedSubproblems::ask_afresh`). At the first one the prices are fitted
once for each `x`; where the solve goes on from that, a run is read from there on. The major after a
rung is not compared. The last point of a failed solve counts as a judged step also where it
is refused: the list of subproblems is then emptied. Nor is a major compared that a test in the
units of the user refused; there another rule, not modelled, watches the size of the refusal. -/
def SameQpEnds (R : Run X Y Q) : Prop :=
  ∀ i₁ j₁ i₂ j₂, i₁ < j₁ → i₂ < j₂ → j₁ < j₂ →
    (∀ m, min i₁ i₂ ≤ m → m < j₂ →
      R.act m = .zeroStep ∨ (R.act m = .rung ∧ ¬R.lastRefused m)) →
    ¬R.callerRefused j₁ → ¬R.callerRefused j₂ →
    R.act (j₁ - 1) = .zeroStep → R.act (j₂ - 1) = .zeroStep →
    R.qp i₁ = R.qp j₁ → R.qp i₂ = R.qp j₂ → R.act j₂ = .stop

/-- NOT IN THE CODE: the same with the list kept over a refused last point, and with every major
compared that does not follow a rung. -/
def SameQpAlwaysEnds_notInCode (R : Run X Y Q) : Prop :=
  ∀ i₁ j₁ i₂ j₂, i₁ < j₁ → i₂ < j₂ → j₁ < j₂ →
    (∀ m, min i₁ i₂ ≤ m → m < j₂ → R.act m = .zeroStep ∨ R.act m = .rung) →
    R.act (j₁ - 1) = .zeroStep → R.act (j₂ - 1) = .zeroStep →
    R.qp i₁ = R.qp j₁ → R.qp i₂ = R.qp j₂ → R.act j₂ = .stop

/-- The cap on restorations in one solve (`restoration_entry_admissible`). -/
def EntryCap (c : Const) (R : Run X Y Q) : Prop :=
  ∀ n, ((Finset.range n).filter fun k => R.act k = .resume).card ≤ c.maxResumes

/-! ### 5. The end of a solve -/

inductive Word
  | optimal | infeasible | other
  deriving DecidableEq

/-- The four readings of the first-order test. -/
structure Residuals where
  stationarity : ℝ
  feasibility : ℝ
  complementarity : ℝ
  sign : ℝ

def Residuals.Within (r : Residuals) (tolF tolO : ℝ) : Prop :=
  r.stationarity ≤ tolO ∧ r.feasibility ≤ tolF ∧ r.complementarity ≤ tolO ∧ r.sign ≤ tolO

/-- Each reading of `r` is at most that of `s` plus `e`. -/
def Residuals.UpTo (r s : Residuals) (e : ℝ) : Prop :=
  r.stationarity ≤ s.stationarity + e ∧ r.feasibility ≤ s.feasibility + e ∧
    r.complementarity ≤ s.complementarity + e ∧ r.sign ≤ s.sign + e

/-- The end of a solve: the returned pair, the word, and the readings, as measured and as they are,
in the units of the user, of the functions as they are evaluated.

`seen`: the points that the record of feasible points has judged before the word is given
(`FeasiblePointWitness`): both blocks of rows were read there and are finite, and between the two no
other point had a first block that holds. `watched`: the solve has that record; not so for a problem
made from an assembly, which only an internal header offers.
`statPhase`: the prices fit the violated rows, the slope of the violation is small and passes the
relative test (`infeasible_exit_fault`), and the second-order check did not call the prices
inconsistent. `checked`: the second-order check ran there. `lower`: it found a point nearby with
less violation; a check that was cut short finds none. `rounding`: the violation can be rounding of
the rows (`relative_end_test` with their curvature). `exactHessian`: the solve has exact second
derivatives. `hessianRead`: those of the rows were evaluated at the point and are finite. -/
structure End (X Y : Type*) where
  word : Word
  certified : Prop
  x : X
  y : Y
  measured : X → Y → Residuals
  exact : X → Y → Residuals
  violMeasured : X → ℝ
  viol : X → ℝ
  seen : Set X
  watched : Prop
  statPhase : X → Y → Prop
  checked : Prop
  lower : X → Prop
  exactHessian : Prop
  hessianRead : Prop
  rounding : X → Prop

/-- The four readings pass at the pair that is returned, in the units of the user. Without scaling
it is the pair that was tested: `finish` tests again where it has cut a negative multiplier. A
scaled solve is measured once more after the way back (`hold_word_in_caller_units`), but for the
sign, which the cut has made right. With the experimental `relative_optimality_test` the code has
one limit for the slope and the sign and one for the products, each `optimality_tol` or more; `tolO`
is then the larger of the two. -/
def EndTest (tolF tolO : ℝ) (E : End X Y) : Prop :=
  E.word = .optimal → (E.measured E.x E.y).Within tolF tolO

/-- "Infeasible" is said only at a point that ends the restoration phase: its prices and slope. -/
def PhaseTest (E : End X Y) : Prop := E.word = .infeasible → E.statPhase E.x E.y

/-- ... and only with more than twice the tolerance left ... -/
def ViolationMargin (tolF : ℝ) (E : End X Y) : Prop :=
  E.word = .infeasible → 2 * tolF < E.violMeasured E.x

/-- ... and only after a second-order check that ran and found no way down ... -/
def NotRefuted (E : End X Y) : Prop := E.word = .infeasible → E.checked ∧ ¬E.lower E.x

/-- ... and with exact second derivatives only where those of the rows could be read and the
violation cannot be rounding ... -/
def RoundingRuledOut (E : End X Y) : Prop :=
  E.word = .infeasible → E.exactHessian → E.hessianRead ∧ ¬E.rounding E.x

/-- ... and not once a point was evaluated that meets every row and bound, if a record is kept
(`feasible_point_held`). -/
def NoFeasiblePointSeen (tolF : ℝ) (E : End X Y) : Prop :=
  E.word = .infeasible → E.watched → ∀ z ∈ E.seen, tolF < E.violMeasured z

/-- NOT IN THE CODE: no word "infeasible" with a quasi-Newton Hessian. `docs/statuses.md` says that
there is no allowance for rounding then. -/
def HessianAlwaysExact_notInCode (E : End X Y) : Prop := E.word = .infeasible → E.exactHessian

/-- NOT IN THE CODE for a problem made from an assembly; so for every problem of a user. -/
def AlwaysWatched_notInCode (E : End X Y) : Prop := E.word = .infeasible → E.watched

/-- AN ASSUMPTION ON THE NUMBERS: the readings are off by at most `e`. -/
structure ReadingError (e : ℝ) (E : End X Y) : Prop where
  readings : ∀ x y, (E.exact x y).UpTo (E.measured x y) e
  viol : ∀ x, |E.violMeasured x - E.viol x| ≤ e

/-- The constraints linearized at the returned point: `ce + Je p = 0`, `ci + Ji p ≤ 0`, and the
steps within the variable bounds. No region is in it. -/
structure Linearized (I J K : Type*) where
  ce : I → ℝ
  Je : I → K → ℝ
  ci : J → ℝ
  Ji : J → K → ℝ
  box : Set (K → ℝ)

variable {I J K : Type*} [Fintype I] [Fintype J] [Fintype K]

def Linearized.Holds (L : Linearized I J K) (p : K → ℝ) : Prop :=
  (∀ i, L.ce i + ∑ k, L.Je i k * p k = 0) ∧ ∀ j, L.ci j + ∑ k, L.Ji j k * p k ≤ 0

/-- `certified` is said only with weights whose weighted sum of the rows is positive over the box,
in exact arithmetic (`prove_linearized_infeasible`). -/
def ExactProof (E : End X Y) (L : Linearized I J K) : Prop :=
  E.certified → ∃ (we : I → ℝ) (wi : J → ℝ), (∀ j, 0 ≤ wi j) ∧ ∀ p ∈ L.box,
    0 < ∑ i, we i * (L.ce i + ∑ k, L.Je i k * p k) + ∑ j, wi j * (L.ci j + ∑ k, L.Ji j k * p k)

/-! ### 6. The guarantees -/

/-- O. No wrong "optimal". No rule of the subproblem, the ladder or the radius is used. -/
def NoWrongOptimal (X Y : Type*) : Prop :=
  ∀ (E : End X Y) (tolF tolO e : ℝ), EndTest tolF tolO E → ReadingError e E →
    E.word = .optimal → (E.exact E.x E.y).Within (tolF + e) (tolO + e)

/-- I. No wrong "infeasible" in the documented, local sense. An infeasible QP is not used. The last
two parts hold only where the question was asked. -/
def NoWrongInfeasible (X Y : Type*) : Prop :=
  ∀ (E : End X Y) (tolF e : ℝ), e ≤ tolF → PhaseTest E → ViolationMargin tolF E → NotRefuted E →
    RoundingRuledOut E → NoFeasiblePointSeen tolF E → ReadingError e E →
    E.word = .infeasible → tolF < E.viol E.x ∧ E.statPhase E.x E.y ∧ E.checked ∧ ¬E.lower E.x ∧
      (E.exactHessian → ¬E.rounding E.x) ∧ (E.watched → ∀ z ∈ E.seen, tolF - e < E.viol z)

/-- I, stronger, with two hypotheses that the code does not meet always. -/
def NoWrongInfeasible_notInCode (X Y : Type*) : Prop :=
  ∀ (E : End X Y) (tolF e : ℝ), e ≤ tolF → PhaseTest E → ViolationMargin tolF E → NotRefuted E →
    RoundingRuledOut E → NoFeasiblePointSeen tolF E → ReadingError e E →
    HessianAlwaysExact_notInCode E → AlwaysWatched_notInCode E →
    E.word = .infeasible → tolF < E.viol E.x ∧ E.statPhase E.x E.y ∧ E.checked ∧ ¬E.lower E.x ∧
      ¬E.rounding E.x ∧ ∀ z ∈ E.seen, tolF - e < E.viol z

/-- C. No wrong "certified": the linearized constraints have no solution within the bounds. -/
def NoWrongCertificate (X Y I J K : Type*) [Fintype I] [Fintype J] [Fintype K] : Prop :=
  ∀ (E : End X Y) (L : Linearized I J K), ExactProof E L → E.certified →
    ∀ p ∈ L.box, ¬L.Holds p

/-- L1. While `x` stands, the majors that halve the finite stored radius are few. -/
def FewHalvings (X Y Q : Type*) : Prop :=
  ∀ (c : Const) (R : Run X Y Q) (s : Finset ℕ) (a b : ℕ), c.Valid → Frame R →
    HalveOnReject R → LeftEndHalves R → FloorAsks c R → a ≤ b → s ⊆ Finset.Ico a b →
    (∀ k ∈ Finset.Icc a b, R.Stays k) → (∀ k ∈ s, R.act k = .reject ∨ R.leftEnd k) →
    2 ^ s.card * c.rmin ≤ R.radius a

/-- L2. `x` does not stand for ever, unless refused last points, or majors that a test in the units
of the user refused, come again and again. `Finite Q` holds for doubles, but the bound that comes
from it is of no use in practice. The major at which `x` does not stand can be a `drift`, so this is
no progress of the solve: nothing is said about a chain of drifts. -/
def StayEnds (X Y Q : Type*) : Prop :=
  ∀ (c : Const) (R : Run X Y Q), Finite Q → c.Valid → Frame R → HalveOnReject R →
    FloorAsks c R → RungsOnce R → SameQpEnds R →
    ∀ k, (∃ m, k ≤ m ∧ ¬R.Stays m) ∨ ∃ m, k ≤ m ∧ (R.lastRefused m ∨ R.callerRefused m)

/-- L2, stronger: `x` does not stand for ever. The major can be a `drift` here too. -/
def StayEnds_notInCode (X Y Q : Type*) : Prop :=
  ∀ (c : Const) (R : Run X Y Q), Finite Q → c.Valid → Frame R → HalveOnReject R →
    FloorAsks c R → RungsOnce R → SameQpAlwaysEnds_notInCode R → ∀ k, ∃ m, k ≤ m ∧ ¬R.Stays m

/-- L3. Between two restorations and without a `drift` no accepted point comes back with the same
width. The code does not give this; no weaker form is known that is of use. -/
def NoReturn_notInCode (X Y Q : Type*) : Prop :=
  ∀ (c : Const) (R : Run X Y Q), c.Valid → Frame R → FunnelF c R → FunnelH c R →
    StrictPromise_notInCode R → ∀ i j, i < j → R.Accepts i →
    (∀ k, i ≤ k → k < j → R.act k ≠ .resume ∧ R.act k ≠ .stop ∧ R.act k ≠ .drift) →
    ¬(R.x j = R.x i ∧ R.width j = R.width i)

/-- L4. From some major on there is no restoration. -/
def ResumesEnd (X Y Q : Type*) : Prop :=
  ∀ (c : Const) (R : Run X Y Q), EntryCap c R → ∃ n, ∀ k, n ≤ k → R.act k ≠ .resume

/-- L5. A ladder has at most seven rungs. -/
def LadderEnds : Prop :=
  ∀ (rho : ℕ → ℝ) (n : ℕ), WeightGrows rho → StopAtCap rho n → n ≤ 7

/-- L6. At an iterate with a row or bound off by more than the tolerance in the units of the SOLVE,
a ladder step whose caller-unit closing bound fails and whose branch-specific approach test
fails cannot be tried. The comparisons use the exact model of the ladder's rounded readings.
Where only the row sum or a caller-unit row exceeds tolerance, a promise of objective decrease
can suffice. Refusal in the all-row branch rules out this trial only. -/
def OpenStepsApproach (X Y Q : Type*) : Prop :=
  ∀ (c : Const) (R : Run X Y Q), ClosedMeansMet c R → UsefulShare c R → PromiseOnlyFeasible c R →
    ∀ k, R.src k = .ladder → c.tol < R.hRow (R.x k) → c.tol < R.linUserBound k →
      (R.ladderApproach k).baseline - (R.ladderApproach k).stepReading ≤
        c.share * min 1 (R.region k) * (R.ladderApproach k).baseline → ¬R.Tried k

/-- D1. Each accepted step lowers `f` by a share of a promise that is large against the violation,
or it shrinks the width by a fixed factor. A `drift` is taken without a judgement and is no accepted
step, here and in D2. -/
def AcceptanceDescends (X Y Q : Type*) : Prop :=
  ∀ (c : Const) (R : Run X Y Q), c.Valid → Frame R → FunnelF c R → FunnelH c R →
    ∀ k, R.Accepts k →
      R.f (R.x (k + 1)) ≤ R.f (R.x k) - c.sigma * c.delta * R.h (R.x k) ^ 2 ∨
      R.width (k + 1) ≤ ((1 - c.kappa) * c.beta + c.kappa) * R.width k

/-- D2. From a point that meets the rows exactly, an accepted step raises `f` only as an h-type
step with a promise below 0, and the width shrinks. Within the bounds it is then a step of the QP
whose exact fall is not below 0. The rise itself has no bound. -/
def RiseOnlyByLostSign (X Y Q : Type*) : Prop :=
  ∀ (c : Const) (R : Run X Y Q), c.Valid → Frame R → FunnelF c R → FunnelH c R →
    NotWorseThanZero R → LastPointPromises R → LadderOffRows R →
    ∀ k, R.Accepts k → R.h (R.x k) = 0 → R.f (R.x k) < R.f (R.x (k + 1)) →
      R.act k = .acceptH ∧ R.pred k < 0 ∧ R.width (k + 1) < R.width k ∧
        (R.inBox k → R.src k = .main ∧ 0 ≤ R.fall k)

/-- D2, stronger: from a point that meets the rows and the bounds no accepted step raises `f`. The
funnel alone does not give this: there it takes a step with a negative promise as an h-type step. -/
def NoRiseWhenFeasible_notInCode (X Y Q : Type*) : Prop :=
  ∀ (c : Const) (R : Run X Y Q), c.Valid → FunnelF c R → FunnelH c R → NotWorseThanZero R →
    PromiseKeepsSign_notInCode R → LastPointPromises R → LadderOffRows R →
    ∀ k, R.Accepts k → R.inBox k → R.h (R.x k) = 0 → R.f (R.x (k + 1)) ≤ R.f (R.x k)

/-! ### 7. The proofs -/

theorem noWrongOptimal : NoWrongOptimal X Y := by
  intro E tF tO e h1 h2 hw
  obtain ⟨a, b, c, d⟩ := h1 hw
  obtain ⟨a1, b1, c1, d1⟩ := h2.readings E.x E.y
  exact ⟨by linarith, by linarith, by linarith, by linarith⟩

theorem noWrongInfeasible : NoWrongInfeasible X Y := by
  intro E t e he h1 h2 h3 h4 h5 h6 hw
  have a := abs_le.1 (h6.viol E.x)
  refine ⟨by linarith [h2 hw, a.2], h1 hw, (h3 hw).1, (h3 hw).2, fun h => (h4 hw h).2,
    fun hs z hz => ?_⟩
  have a := abs_le.1 (h6.viol z)
  linarith [h5 hw hs z hz, a.2]

theorem noWrongInfeasible_notInCode : NoWrongInfeasible_notInCode X Y := by
  intro E t e he h1 h2 h3 h4 h5 h6 h7 h8 hw
  obtain ⟨a, b, c, d, f, g⟩ := noWrongInfeasible E t e he h1 h2 h3 h4 h5 h6 hw
  exact ⟨a, b, c, d, f (h7 hw), g (h8 hw)⟩

theorem noWrongCertificate (I J K : Type*) [Fintype I] [Fintype J] [Fintype K] :
    NoWrongCertificate X Y I J K := by
  intro E L h hc p hp hL
  obtain ⟨we, wi, hwi, h⟩ := h hc
  have h := h p hp
  have h1 : ∑ i, we i * (L.ce i + ∑ k, L.Je i k * p k) = 0 :=
    Finset.sum_eq_zero fun i _ => by rw [hL.1 i, mul_zero]
  have h2 : ∑ j, wi j * (L.ci j + ∑ k, L.Ji j k * p k) ≤ 0 :=
    Finset.sum_nonpos fun j _ => mul_nonpos_of_nonneg_of_nonpos (hwi j) (hL.2 j)
  linarith

theorem resumesEnd : ResumesEnd X Y Q := by
  intro c R h
  by_contra hn
  push Not at hn
  have hinf : {k | R.act k = .resume}.Infinite := Set.infinite_of_not_bddAbove fun ⟨n, hb⟩ => by
    obtain ⟨k, hk, hk2⟩ := hn (n + 1)
    have := hb hk2
    omega
  obtain ⟨t, ht, hc⟩ := hinf.exists_subset_card_eq (c.maxResumes + 1)
  have h1 := h (t.sup id + 1)
  have h2 : t ⊆ (Finset.range (t.sup id + 1)).filter fun k => R.act k = .resume := fun k hk =>
    Finset.mem_filter.2
      ⟨Finset.mem_range.2 (Nat.lt_succ_of_le (Finset.le_sup (f := id) hk)), ht hk⟩
  have := Finset.card_le_card h2
  omega

theorem ladderEnds : LadderEnds := by
  intro rho n h1 h2
  by_contra hn
  push Not at hn
  have h := h2 6 (by omega)
  have g : ∀ j, min (100 * 10 ^ j) (10 ^ 8) ≤ rho j := by
    intro j
    induction j with
    | zero => exact (min_le_left _ _).trans (by simpa using h1.1)
    | succ j ih =>
      rw [h1.2 j]
      refine le_min ?_ (min_le_right _ _)
      rcases min_le_iff.1 ih with h | h
      · exact (min_le_left _ _).trans (by rw [pow_succ]; linarith)
      · exact (min_le_right _ _).trans (by linarith [show (0 : ℝ) < 10 ^ 8 by norm_num])
  have := g 6
  norm_num at this h
  linarith

theorem openStepsApproach : OpenStepsApproach X Y Q := by
  intro c R h1 h2 h3 k hs hh hl hf ht
  cases ho : R.offer k with
  | closed => linarith [h1 k hs ht ho]
  | approach => exact (not_lt_of_ge hf) (h2 k hs ht ho)
  | promise => linarith [h3 k hs ht ho]

theorem fac (c : Const) (hc : c.Valid) {w z : ℝ} (hz : z ≤ c.beta * w) :
    (1 - c.kappa) * z + c.kappa * w ≤ ((1 - c.kappa) * c.beta + c.kappa) * w := by
  nlinarith [mul_le_mul_of_nonneg_left hz (sub_nonneg.2 hc.kappa_lt.le)]

theorem acceptanceDescends : AcceptanceDescends X Y Q := by
  intro c R hc _ h1 h2 k hk
  rcases hk with hk | hk
  · obtain ⟨a, b, _⟩ := h1 k hk
    left
    nlinarith [mul_le_mul_of_nonneg_left a hc.sigma_pos.le]
  · obtain ⟨_, b, d⟩ := h2 k hk
    right
    rw [d]
    exact fac c hc b

theorem riseOnlyByLostSign : RiseOnlyByLostSign X Y Q := by
  intro c R hc hF h1 h2 h3 h4 h5 k hk h0 hr
  have hH : R.act k = .acceptH := by
    refine hk.resolve_left fun hf => ?_
    obtain ⟨a, b, _⟩ := h1 k hf
    rw [h0] at a
    nlinarith [mul_nonneg hc.sigma_pos.le (show 0 ≤ R.pred k by linarith)]
  obtain ⟨a, b, d⟩ := h2 k hH
  have hp : R.pred k < 0 := by rw [h0] at a; linarith
  refine ⟨hH, hp, ?_, fun hb => ?_⟩
  · rw [d]
    have := fac c hc b
    nlinarith [mul_pos (mul_pos (sub_pos.2 hc.kappa_lt) (sub_pos.2 hc.beta_lt)) (hF.width_pos k)]
  · cases hs : R.src k with
    | main => exact ⟨rfl, h3 k hs (.inl hk) hb h0⟩
    | ladder => exact absurd h0 (h5 k hs hb).ne'
    | lastPoint => linarith [h4 k hs (.inl hk) hb h0]

theorem noRiseWhenFeasible_notInCode : NoRiseWhenFeasible_notInCode X Y Q := by
  intro c R hc h1 h2 h3 h3' h4 h5 k hk hb h0
  have hp : 0 ≤ R.pred k := by
    cases hs : R.src k with
    | main => exact h3' k hs (.inl hk) h0 (h3 k hs (.inl hk) hb h0)
    | ladder => exact absurd h0 (h5 k hs hb).ne'
    | lastPoint => exact (h4 k hs (.inl hk) hb h0).le
  rcases hk with hk | hk
  · have := (h1 k hk).2.1
    nlinarith [mul_nonneg hc.sigma_pos.le hp]
  · have := (h2 k hk).1
    rw [h0] at this
    norm_num at this
    linarith

theorem noReturn_notInCode : NoReturn_notInCode X Y Q := by
  intro c R hc hF h1 h2 h3 i j hij hi hn
  have shr : ∀ m, R.act m = .acceptH → R.width (m + 1) < R.width m := by
    intro m hm
    obtain ⟨_, b, d⟩ := h2 m hm
    rw [d]
    have := fac c hc b
    nlinarith [mul_pos (mul_pos (sub_pos.2 hc.kappa_lt) (sub_pos.2 hc.beta_lt)) (hF.width_pos m)]
  have key : ∀ m, i + 1 ≤ m → m ≤ j → R.width m < R.width i ∨
      (R.width m = R.width i ∧ R.f (R.x m) < R.f (R.x i)) := by
    intro m hm
    induction m, hm using Nat.le_induction with
    | base =>
      intro _
      rcases hi with hi | hi
      · obtain ⟨_, b, d⟩ := h1 i hi
        exact .inr ⟨d, by nlinarith [mul_pos hc.sigma_pos (h3 i hi)]⟩
      · exact .inl (shr i hi)
    | succ m hm ih =>
      intro hj
      have ih := ih (by omega)
      have hnm := hn m (by omega) (by omega)
      have hcase : R.Stays m ∨ R.act m = .acceptF ∨ R.act m = .acceptH := by
        unfold Run.Stays
        cases h : R.act m <;> simp_all
      rcases hcase with h | h | h
      · rw [hF.stays_width m h, hF.stays_x m h]; exact ih
      · obtain ⟨_, b, d⟩ := h1 m h
        rw [d]
        have := mul_pos hc.sigma_pos (h3 m h)
        rcases ih with ih | ⟨ih, ih'⟩
        · exact .inl ih
        · exact .inr ⟨ih, by linarith⟩
      · left
        have h5 : R.width m ≤ R.width i := by rcases ih with ih | ih; exacts [ih.le, ih.1.le]
        exact (shr m h).trans_le h5
  rintro ⟨hx, hw⟩
  rcases key j hij le_rfl with h | h
  · linarith
  · rw [hx] at h; exact lt_irrefl _ h.2

theorem fewHalvings : FewHalvings X Y Q := by
  intro c R s a b hc hF h1 h2 h3 hab hs hst hk
  have main : ∀ b, a ≤ b → (∀ k ∈ Finset.Icc a b, R.Stays k) →
      2 ^ (s.filter (· < b)).card * R.radius b ≤ R.radius a := by
    intro b hab
    induction b, hab using Nat.le_induction with
    | base =>
      intro _
      have : s.filter (· < a) = ∅ := Finset.filter_eq_empty_iff.2 fun x hx => by
        have := (Finset.mem_Ico.1 (hs hx)).1; omega
      simp [this]
    | succ m hm ih =>
      intro hst
      have ih := ih fun k hk => hst k (Finset.Icc_subset_Icc_right (Nat.le_succ m) hk)
      have hr := hF.stays_radius m (hst m (Finset.mem_Icc.2 ⟨hm, Nat.le_succ m⟩))
      by_cases hms : m ∈ s
      · have e : s.filter (· < m + 1) = insert m (s.filter (· < m)) := by
          ext x; simp only [Finset.mem_filter, Finset.mem_insert]
          constructor
          · rintro ⟨h, h'⟩; by_cases hx : x = m; exacts [.inl hx, .inr ⟨h, by omega⟩]
          · rintro (rfl | ⟨h, h'⟩); exacts [⟨hms, by omega⟩, ⟨h, by omega⟩]
        rw [e, Finset.card_insert_of_notMem (by simp)]
        have : R.radius (m + 1) ≤ R.radius m / 2 := by
          rcases hk m hms with h | h
          · refine (h1 m h).resolve_right fun h' => ?_
            have := hst (m + 1) (Finset.mem_Icc.2 ⟨by omega, le_rfl⟩)
            simp [Run.Stays, h'.2] at this
          · exact h2 m h
        have h2 := mul_le_mul_of_nonneg_left this
          (by positivity : (0 : ℝ) ≤ 2 ^ ((s.filter (· < m)).card + 1))
        rw [pow_succ] at h2 ⊢
        linarith
      · have e : s.filter (· < m + 1) = s.filter (· < m) := by
          ext x; simp only [Finset.mem_filter]
          constructor
          · rintro ⟨h, h'⟩; exact ⟨h, by rcases Nat.lt_succ_iff_lt_or_eq.1 h' with h'' | rfl
                                         exacts [h'', absurd h hms]⟩
          · rintro ⟨h, h'⟩; exact ⟨h, by omega⟩
        rw [e]
        exact (mul_le_mul_of_nonneg_left hr (by positivity)).trans ih
  have := main b hab hst
  have e : s.filter (· < b) = s :=
    Finset.filter_true_of_mem fun x hx => (Finset.mem_Ico.1 (hs hx)).2
  rw [e] at this
  exact (mul_le_mul_of_nonneg_left (h3 b) (by positivity)).trans this

/-- L2 with the rule for repeated subproblems asked from major `k` on only. -/
theorem stay_core (c : Const) (R : Run X Y Q) (hQ : Finite Q) (hc : c.Valid) (hF : Frame R)
    (h1 : HalveOnReject R) (h3 : FloorAsks c R) (h4 : RungsOnce R) (k : ℕ)
    (h5 : ∀ i₁ j₁ i₂ j₂, k ≤ i₁ → k ≤ i₂ → i₁ < j₁ → i₂ < j₂ → j₁ < j₂ →
      (∀ m, min i₁ i₂ ≤ m → m < j₂ → R.act m = .zeroStep ∨ R.act m = .rung) →
      R.act (j₁ - 1) = .zeroStep → R.act (j₂ - 1) = .zeroStep →
      R.qp i₁ = R.qp j₁ → R.qp i₂ = R.qp j₂ → R.act j₂ = .stop) :
    ∃ m, k ≤ m ∧ ¬R.Stays m := by
  by_contra hn
  push Not at hn
  -- finitely many rejections
  have hfin : {m | k ≤ m ∧ R.act m = .reject}.Finite := by
    by_contra hinf
    obtain ⟨N, hN⟩ := pow_unbounded_of_one_lt (R.radius k / c.rmin) (one_lt_two)
    obtain ⟨t, ht, hcard⟩ := Set.Infinite.exists_subset_card_eq hinf N
    have hb : k ≤ max k (t.sup id + 1) := le_max_left _ _
    let R' : Run X Y Q := { R with leftEnd := fun _ => False }
    have := fewHalvings c R' t k (max k (t.sup id + 1)) hc
      ⟨hF.1, hF.2, hF.3, hF.4, hF.5⟩ h1 (fun _ h => h.elim) h3 hb
      (fun m hm => Finset.mem_Ico.2 ⟨(ht hm).1, by
        have := Finset.le_sup (f := id) hm; simp only [id] at this; omega⟩)
      (fun m hm => hn m (Finset.mem_Icc.1 hm).1) (fun m hm => .inl (ht hm).2)
    rw [hcard] at this
    rw [div_lt_iff₀ hc.rmin_pos] at hN
    exact absurd this (not_le.2 hN)
  obtain ⟨K, hK⟩ := hfin.bddAbove
  have hzr : ∀ m, max k (K + 1) ≤ m → R.act m = .zeroStep ∨ R.act m = .rung := by
    intro m hm
    rcases hn m (by omega) with h | h | h
    · exact .inl h
    · have := hK (show m ∈ _ from ⟨by omega, h⟩); omega
    · exact .inr h
  have hz : ∀ n, ∃ m, n < m ∧ max k (K + 1) ≤ m ∧ R.act m = .zeroStep := by
    intro n
    by_contra hno
    push Not at hno
    set p := max (n + 1) (max k (K + 1)) with hp
    refine h4 p ⟨?_, ?_, ?_⟩
    · exact (hzr p (by omega)).resolve_left (hno p (by omega) (by omega))
    · exact (hzr (p+1) (by omega)).resolve_left (hno (p+1) (by omega) (by omega))
    · exact (hzr (p+2) (by omega)).resolve_left (hno (p+2) (by omega) (by omega))
  have pair : ∀ n, ∃ u v, n < u ∧ u < v ∧ max k (K + 1) ≤ u ∧ R.act u = .zeroStep ∧
      R.act v = .zeroStep ∧ R.qp (u + 1) = R.qp (v + 1) := by
    intro n
    let S := {m | n < m ∧ max k (K + 1) ≤ m ∧ R.act m = .zeroStep}
    have hS : S.Infinite := Set.infinite_of_not_bddAbove fun ⟨b, hb⟩ => by
      obtain ⟨m, a1, a2, a3⟩ := hz (max n b)
      have := hb (show m ∈ S from ⟨by omega, a2, a3⟩)
      omega
    obtain ⟨u, hu, v, hv, hne, he⟩ := hS.exists_ne_map_eq_of_mapsTo
      (f := fun m => R.qp (m + 1)) (t := Set.univ) (fun _ _ => trivial) Set.finite_univ
    rcases lt_or_gt_of_ne hne with h | h
    · exact ⟨u, v, hu.1, h, hu.2.1, hu.2.2, hv.2.2, he⟩
    · exact ⟨v, u, hv.1, h, hv.2.1, hv.2.2, hu.2.2, he.symm⟩
  obtain ⟨u, v, _, a2, a3, a4, a5, a6⟩ := pair 0
  obtain ⟨u', v', b1, b2, b3, b4, b5, b6⟩ := pair v
  have := h5 (u+1) (v+1) (u'+1) (v'+1) (by omega) (by omega) (by omega) (by omega)
    (by omega)
    (fun m hm _ => hzr m (by omega)) (by simpa using a5) (by simpa using b5) a6 b6
  rcases hn (v'+1) (by omega) with h | h | h <;> simp [h] at this

theorem stayEnds : StayEnds X Y Q := by
  intro c R hQ hc hF h1 h3 h4 h5 k
  by_contra hn
  push Not at hn
  obtain ⟨ha, hb⟩ := hn
  obtain ⟨m, hm, hs⟩ := stay_core c R hQ hc hF h1 h3 h4 k
    fun i₁ j₁ i₂ j₂ k1 k2 a b d g => h5 i₁ j₁ i₂ j₂ a b d
      (fun m h h' => (g m h h').imp_right fun r => ⟨r, (hb m (by omega)).1⟩)
      (hb j₁ (by omega)).2 (hb j₂ (by omega)).2
  exact hs (ha m hm)

theorem stayEnds_notInCode : StayEnds_notInCode X Y Q := by
  intro c R hQ hc hF h1 h3 h4 h5 k
  exact stay_core c R hQ hc hF h1 h3 h4 k fun i₁ j₁ i₂ j₂ _ _ => h5 i₁ j₁ i₂ j₂

/-! ### 8. The hypotheses hold together: small made-up runs, no behaviour of the solver -/

/-- The constants of the witnesses; `rmin` and `tol` are 1. -/
noncomputable def wc : Const := ⟨1, 1, 1/10000, 999/1000, 99/100, 1/2, 1/1000000, 10⟩

theorem wc_valid : wc.Valid := by constructor <;> norm_num [wc]

def jAct : ℕ → Act
  | 0 => .acceptH | 1 => .acceptF | 2 => .acceptF | 3 => .resume | 4 => .reject | 5 => .rung
  | 6 => .zeroStep | 7 => .zeroStep | _ => .stop

noncomputable def jRun : Run ℝ Unit Unit where
  f z := -z
  h z := if z = 0 then 2 else 0
  h_nonneg z := by split_ifs <;> norm_num
  hRow z := if z = 0 then 2 else 0
  x k := match k with | 0 => 0 | 1 => 1 | 2 => 2 | _ => 3
  y _ := ()
  radius k := match k with | 0 => 4 | 1 => 4 | 2 => 4 | 3 => 4 | 4 => 4 | _ => 2
  region k := match k with | 0 => 4 | 1 => 4 | 2 => 4 | 3 => 4 | 4 => 4 | _ => 2
  width k := match k with | 0 => 100 | _ => 50
  qp _ := ()
  src k := match k with | 0 => .ladder | 2 => .lastPoint | _ => .main
  offer _ := .approach
  trial k := match k with | 0 => 1 | 1 => 2 | _ => 3
  mult _ := ()
  pred k := match k with | 1 => 1 | 2 => 1 | _ => 0
  fall k := match k with | 1 => 1 | 2 => 1 | _ => 0
  ladderApproach k := .relaxedRows 2 (match k with | 0 => 3/2 | _ => 0)
  linUserBound k := match k with | 0 => 3/2 | _ => 0
  inBox _ := True
  leftEnd k := k = 4
  lastRefused _ := False
  callerRefused _ := False
  act := jAct

/-- Splits a statement about major `k` into the nine first majors and the rest. -/
macro "majors" k:ident : tactic =>
  `(tactic| (rcases $k:ident with _ | _ | _ | _ | _ | _ | _ | _ | $k:ident))

theorem j_frame : Frame jRun := by
  constructor <;> intro k <;> majors k <;>
    norm_num [Run.Stays, Run.Accepts, jRun, jAct]

theorem j_funnelF : FunnelF wc jRun := by
  intro k; majors k <;> norm_num [jRun, jAct, wc]

theorem j_funnelH : FunnelH wc jRun := by
  intro k; majors k <;> norm_num [jRun, jAct, wc]

theorem j_strict : StrictPromise_notInCode jRun := by
  intro k; majors k <;> norm_num [jRun, jAct]

theorem j_notWorse : NotWorseThanZero jRun := by
  intro k; majors k <;> norm_num [jRun, jAct, Run.Tried, Run.Accepts]

theorem j_sign : PromiseKeepsSign_notInCode jRun := by
  intro k; majors k <;> norm_num [jRun, jAct, Run.Tried, Run.Accepts]

theorem j_lastPoint : LastPointPromises jRun := by
  intro k; majors k <;> norm_num [jRun, jAct, wc]

theorem j_offRows : LadderOffRows jRun := by
  intro k; majors k <;> norm_num [jRun, jAct]

theorem j_closed : ClosedMeansMet wc jRun := by
  intro k _ _ h; simp [jRun] at h

theorem j_share : UsefulShare wc jRun := by
  intro k; majors k <;> norm_num [jRun, jAct, wc, LadderApproach.baseline, LadderApproach.stepReading]

theorem j_promise : PromiseOnlyFeasible wc jRun := by
  intro k _ _ h; simp [jRun] at h

theorem j_halve : HalveOnReject jRun := by
  intro k; majors k <;> norm_num [jRun, jAct]

theorem j_leftEnd : LeftEndHalves jRun := by
  intro k h; have h : k = 4 := h; subst h; norm_num [jRun]

theorem j_floor : FloorAsks wc jRun := by
  intro k; majors k <;> norm_num [jRun, wc]

theorem j_rungs : RungsOnce jRun := by
  intro k; majors k <;> norm_num [jRun, jAct]

theorem j_zero {k : ℕ} (h : jRun.act k = .zeroStep) : k = 6 ∨ k = 7 := by
  revert h; majors k <;> simp [jRun, jAct]

theorem j_sameAlways : SameQpAlwaysEnds_notInCode jRun := by
  intro i₁ j₁ i₂ j₂ h1 h2 h3 _ h5 h6 _ _
  have a := j_zero h5
  have b := j_zero h6
  have : j₂ = 8 := by omega
  subst this; rfl

theorem j_same : SameQpEnds jRun := fun i₁ j₁ i₂ j₂ a b d g _ _ =>
  j_sameAlways i₁ j₁ i₂ j₂ a b d fun m h h' => (g m h h').imp_right And.left

theorem j_resume {k : ℕ} (h : jRun.act k = .resume) : k = 3 := by
  revert h; majors k <;> simp [jRun, jAct]

theorem j_cap : EntryCap wc jRun := by
  intro n
  have h : ((Finset.range n).filter fun k => jRun.act k = .resume) ⊆ {3} := fun k hk =>
    Finset.mem_singleton.2 (j_resume (Finset.mem_filter.1 hk).2)
  exact (Finset.card_le_card h).trans (by norm_num [wc])

/-- L1: one halving, with the multipliers of the point left, at major 4. -/
theorem w_fewHalvings : ∃ (c : Const) (R : Run ℝ Unit Unit) (s : Finset ℕ) (a b : ℕ), c.Valid ∧
    Frame R ∧ HalveOnReject R ∧ LeftEndHalves R ∧ FloorAsks c R ∧ a ≤ b ∧ s ⊆ Finset.Ico a b ∧
    (∀ k ∈ Finset.Icc a b, R.Stays k) ∧ (∀ k ∈ s, R.act k = .reject ∨ R.leftEnd k) ∧
    s.card = 1 := by
  refine ⟨wc, jRun, {4}, 4, 5, wc_valid, j_frame, j_halve, j_leftEnd, j_floor, by norm_num,
    by simp, ?_, ?_, rfl⟩
  · intro k hk
    have : k = 4 ∨ k = 5 := by have := Finset.mem_Icc.1 hk; omega
    rcases this with rfl | rfl
    exacts [.inr (.inl rfl), .inr (.inr rfl)]
  · intro k hk; rw [Finset.mem_singleton.1 hk]; exact .inl rfl

/-- L2, both forms: with a rejection, a rung and two zero steps, and no refused last point. -/
theorem w_stayEnds : ∃ (c : Const) (R : Run ℝ Unit Unit), Finite Unit ∧ c.Valid ∧ Frame R ∧
    HalveOnReject R ∧ FloorAsks c R ∧ RungsOnce R ∧ SameQpEnds R ∧
    SameQpAlwaysEnds_notInCode R ∧ (∀ k, ¬R.lastRefused k ∧ ¬R.callerRefused k) ∧
    (∃ k, R.act k = .reject) ∧ (∃ k, R.act k = .rung) ∧
    (∃ k, R.act k = .zeroStep ∧ R.act (k + 1) = .zeroStep ∧ R.act (k + 2) = .stop) :=
  ⟨wc, jRun, inferInstance, wc_valid, j_frame, j_halve, j_floor, j_rungs, j_same, j_sameAlways,
    fun _ => ⟨id, id⟩, ⟨4, rfl⟩, ⟨5, rfl⟩, ⟨6, rfl, rfl, rfl⟩⟩

/-- L3: an h-type step and two f-type steps. -/
theorem w_noReturn : ∃ (c : Const) (R : Run ℝ Unit Unit) (i j : ℕ), c.Valid ∧ Frame R ∧
    FunnelF c R ∧ FunnelH c R ∧ StrictPromise_notInCode R ∧ i < j ∧ R.Accepts i ∧
    ∀ k, i ≤ k → k < j → R.act k ≠ .resume ∧ R.act k ≠ .stop ∧ R.act k ≠ .drift := by
  refine ⟨wc, jRun, 0, 3, wc_valid, j_frame, j_funnelF, j_funnelH, j_strict, by norm_num,
    .inr rfl, ?_⟩
  intro k _ hk
  interval_cases k <;> simp [jRun, jAct]

/-- L4: with a restoration. -/
theorem w_resumesEnd : ∃ (c : Const) (R : Run ℝ Unit Unit), EntryCap c R ∧
    ∃ k, R.act k = .resume := ⟨wc, jRun, j_cap, 3, rfl⟩

/-- L5: seven rungs, the most that `LadderEnds` allows. -/
theorem w_ladderEnds : ∃ rho : ℕ → ℝ, WeightGrows rho ∧ StopAtCap rho 7 := by
  refine ⟨fun j => min (100 * 10 ^ j) (10 ^ 8), ⟨by norm_num, fun j => ?_⟩, fun j hj => ?_⟩
  · change min (100 * (10 : ℝ) ^ (j + 1)) (10 ^ 8) =
      min (10 * min (100 * 10 ^ j) (10 ^ 8)) (10 ^ 8)
    have e : 100 * (10 : ℝ) ^ (j + 1) = 10 * (100 * 10 ^ j) := by rw [pow_succ]; ring
    rw [e]
    rcases le_total (100 * (10 : ℝ) ^ j) (10 ^ 8) with h | h
    · rw [min_eq_left h]
    · rw [min_eq_right h, min_eq_right (by linarith), min_eq_right (by norm_num)]
  · have : j ≤ 5 := by omega
    interval_cases j <;> norm_num

/-- D1: both kinds of accepted steps. -/
theorem w_acceptanceDescends : ∃ (c : Const) (R : Run ℝ Unit Unit), c.Valid ∧ Frame R ∧
    FunnelF c R ∧ FunnelH c R ∧ (∃ k, R.act k = .acceptF) ∧ ∃ k, R.act k = .acceptH :=
  ⟨wc, jRun, wc_valid, j_frame, j_funnelF, j_funnelH, ⟨1, rfl⟩, ⟨0, rfl⟩⟩

/-- D2, stronger form: the ladder at a violated point; at feasible points a step of the QP and a
last point. -/
theorem w_noRise : ∃ (c : Const) (R : Run ℝ Unit Unit), c.Valid ∧ FunnelF c R ∧ FunnelH c R ∧
    NotWorseThanZero R ∧ PromiseKeepsSign_notInCode R ∧ LastPointPromises R ∧ LadderOffRows R ∧
    (∀ k, R.inBox k) ∧ (∃ k, R.src k = .ladder ∧ R.Accepts k) ∧
    (∃ k, R.src k = .main ∧ R.Accepts k ∧ R.h (R.x k) = 0) ∧
    ∃ k, R.src k = .lastPoint ∧ R.Accepts k ∧ R.h (R.x k) = 0 :=
  ⟨wc, jRun, wc_valid, j_funnelF, j_funnelH, j_notWorse, j_sign, j_lastPoint, j_offRows,
    fun _ => trivial, ⟨0, rfl, .inr rfl⟩, ⟨1, rfl, .inl rfl, by norm_num [jRun]⟩,
    ⟨2, rfl, .inl rfl, by norm_num [jRun]⟩⟩

/-- Every rule of the run at once, those with `_notInCode` too: none contradicts the others. The run
does not show a `drift`, a last point that is refused, a point outside its bounds, or a step of the
ladder that closes the rows or is offered for `f`. -/
theorem w_all : ∃ (c : Const) (R : Run ℝ Unit Unit), c.Valid ∧ Frame R ∧ FunnelF c R ∧
    FunnelH c R ∧ StrictPromise_notInCode R ∧ NotWorseThanZero R ∧ PromiseKeepsSign_notInCode R ∧
    LastPointPromises R ∧ LadderOffRows R ∧ ClosedMeansMet c R ∧ UsefulShare c R ∧
    PromiseOnlyFeasible c R ∧ HalveOnReject R ∧ LeftEndHalves R ∧ FloorAsks c R ∧ RungsOnce R ∧
    SameQpEnds R ∧ SameQpAlwaysEnds_notInCode R ∧ EntryCap c R :=
  ⟨wc, jRun, wc_valid, j_frame, j_funnelF, j_funnelH, j_strict, j_notWorse, j_sign, j_lastPoint,
    j_offRows, j_closed, j_share, j_promise, j_halve, j_leftEnd, j_floor, j_rungs, j_same,
    j_sameAlways, j_cap⟩

noncomputable def lRun : Run ℝ Unit Unit where
  f _ := 0
  h _ := 2
  h_nonneg _ := by norm_num
  hRow _ := 2
  x _ := 0
  y _ := ()
  radius _ := 1
  region _ := 1
  width _ := 100
  qp _ := ()
  src _ := .ladder
  offer _ := .approach
  trial _ := 0
  mult _ := ()
  pred _ := 0
  fall _ := 0
  ladderApproach k := .allRows 2 (match k with | 0 => 3/2 | _ => 2)
  linUserBound k := match k with | 0 => 3/2 | _ => 2
  inBox _ := True
  leftEnd _ := False
  lastRefused _ := False
  callerRefused _ := False
  act k := match k with | 0 => .acceptH | _ => .resume

/-- L6: a rung that approaches is tried at major 0, one that does not is met at major 1. -/
theorem w_openSteps : ∃ (c : Const) (R : Run ℝ Unit Unit), ClosedMeansMet c R ∧ UsefulShare c R ∧
    PromiseOnlyFeasible c R ∧ (∃ k, R.src k = .ladder ∧ c.tol < R.linUserBound k ∧ R.Tried k) ∧
    ∃ k, R.src k = .ladder ∧ c.tol < R.hRow (R.x k) ∧ c.tol < R.linUserBound k ∧
      (R.ladderApproach k).baseline - (R.ladderApproach k).stepReading ≤
        c.share * min 1 (R.region k) * (R.ladderApproach k).baseline := by
  refine ⟨wc, lRun, ?_, ?_, ?_, ⟨0, rfl, by norm_num [wc, lRun], .inl (.inr rfl)⟩,
    ⟨1, rfl, by norm_num [wc, lRun], by norm_num [wc, lRun], by
      norm_num [wc, lRun, LadderApproach.baseline, LadderApproach.stepReading]⟩⟩
  · intro k _ _ h; simp [lRun] at h
  · intro k _ ht _
    rcases k with _ | k
    · norm_num [wc, lRun, LadderApproach.baseline, LadderApproach.stepReading]
    · simp [Run.Tried, Run.Accepts, lRun] at ht
  · intro k _ _ h; simp [lRun] at h

/-- An end; `h`: the solve has exact second derivatives, and they were read. -/
noncomputable def endOf (w : Word) (c h : Prop) : End ℝ Unit where
  word := w
  certified := c
  x := 0
  y := ()
  measured _ _ := ⟨1/2, 1/2, 1/2, 1/2⟩
  exact _ _ := ⟨3/4, 3/4, 3/4, 3/4⟩
  violMeasured z := 3 + z ^ 2
  viol z := 3 + z ^ 2 + 1/4
  seen := {0, 1}
  watched := True
  statPhase x _ := x = 0
  checked := True
  lower x := x = 1
  exactHessian := h
  hessianRead := h
  rounding x := x = 1 ∨ ¬h

theorem end_error (w : Word) (c h : Prop) : ReadingError (1/4) (endOf w c h) := by
  constructor <;> intros <;> norm_num [endOf, Residuals.UpTo]

theorem end_margin (c h : Prop) : ViolationMargin 1 (endOf .infeasible c h) :=
  fun _ => by norm_num [endOf]

theorem end_notRefuted (c h : Prop) : NotRefuted (endOf .infeasible c h) :=
  fun _ => ⟨trivial, by norm_num [endOf]⟩

theorem end_seen (c h : Prop) : NoFeasiblePointSeen 1 (endOf .infeasible c h) := by
  intro _ _ z _
  have := sq_nonneg z
  simp only [endOf]; linarith

/-- O: the word is said, and the readings are not exact. -/
theorem w_optimal : ∃ (E : End ℝ Unit) (tolF tolO e : ℝ), EndTest tolF tolO E ∧
    ReadingError e E ∧ E.word = .optimal ∧ 0 < e ∧ 0 < tolF ∧ 0 < tolO :=
  ⟨endOf .optimal False True, 1, 1, 1/4, fun _ => by norm_num [Residuals.Within, endOf],
    end_error _ _ _, rfl, by norm_num, by norm_num, by norm_num⟩

/-- I, both forms: the word is said after two points were evaluated. -/
theorem w_infeasible : ∃ (E : End ℝ Unit) (tolF e : ℝ), e ≤ tolF ∧ PhaseTest E ∧
    ViolationMargin tolF E ∧ NotRefuted E ∧ RoundingRuledOut E ∧ NoFeasiblePointSeen tolF E ∧
    ReadingError e E ∧ HessianAlwaysExact_notInCode E ∧ AlwaysWatched_notInCode E ∧
    E.word = .infeasible ∧ E.seen.Nonempty ∧ 0 < e :=
  ⟨endOf .infeasible False True, 1, 1/4, by norm_num, fun _ => rfl, end_margin _ _,
    end_notRefuted _ _, fun _ _ => ⟨trivial, by norm_num [endOf]⟩, end_seen _ _, end_error _ _ _,
    fun _ => trivial, fun _ => trivial, rfl, ⟨0, by simp [endOf]⟩, by norm_num⟩

/-- C: `1 + p = 0` with `0 ≤ p ≤ 1` has no solution, and the flag says so. -/
theorem w_certificate : ∃ (E : End ℝ Unit) (L : Linearized Unit Empty Unit), ExactProof E L ∧
    E.certified ∧ L.box.Nonempty := by
  refine ⟨endOf .infeasible True True,
    ⟨fun _ => 1, fun _ _ => 1, Empty.elim, Empty.elim, {p | 0 ≤ p () ∧ p () ≤ 1}⟩,
    fun _ => ⟨fun _ => 1, Empty.elim, fun j => j.elim, fun p hp => ?_⟩, trivial,
    ⟨fun _ => 0, by simp⟩⟩
  have : 0 ≤ p () := hp.1
  simp only [Finset.univ_unique, Finset.sum_singleton, Finset.univ_eq_empty, Finset.sum_empty,
    PUnit.default_eq_unit]
  linarith

/-! ### 9. Where a guarantee is lost

RULE-LEVEL: the rules as the code has them allow the run. LOGICAL COUNTERMODEL: only the need for
the one hypothesis is shown. -/

/-- RULE-LEVEL for I: with a quasi-Newton Hessian the word is said although the violation can be
rounding, because the question is not asked (`may_be_rounding`). -/
theorem infeasible_on_rounding : ∃ (E : End ℝ Unit) (tolF e : ℝ), e ≤ tolF ∧ PhaseTest E ∧
    ViolationMargin tolF E ∧ NotRefuted E ∧ RoundingRuledOut E ∧ NoFeasiblePointSeen tolF E ∧
    ReadingError e E ∧ E.word = .infeasible ∧ ¬E.exactHessian ∧ E.rounding E.x :=
  ⟨endOf .infeasible False False, 1, 1/4, by norm_num, fun _ => rfl, end_margin _ _,
    end_notRefuted _ _, fun _ h => h.elim, end_seen _ _, end_error _ _ _, rfl, id, .inr id⟩

/-- A warm failure and the cold retry at the same point and radius have distinct keys in
`subproblem_key`. The key here retains the seed flag and the multiplier choice. The last
point of a failed solve is a trial at distance `1/4` that promises a fall of 1, and the
constant objective makes the funnel refuse it. The refused judgement clears the ask list;
the ending action is a retry. Its zero-step answer adopts the other multiplier choice. -/
noncomputable def cRun : Run ℝ Bool (Bool × Bool) where
  f _ := 0
  h _ := 0
  h_nonneg _ := le_rfl
  hRow _ := 0
  x _ := 0
  y k := decide (k / 2 % 2 = 0)
  radius _ := 1
  region _ := 1
  width _ := 100
  qp k := (decide (k % 2 = 0), decide (k / 2 % 2 = 0))
  src k := if k % 2 = 0 then .lastPoint else .main
  offer _ := .closed
  trial k := if k % 2 = 0 then 1/4 else 0
  mult k := !decide (k / 2 % 2 = 0)
  pred k := if k % 2 = 0 then 1 else 0
  fall _ := 0
  ladderApproach _ := .relaxedRows 0 0
  linUserBound _ := 0
  inBox _ := True
  leftEnd _ := False
  lastRefused k := k % 2 = 0
  callerRefused _ := False
  act k := if k % 2 = 0 then .rung else .zeroStep

/-- RULE-LEVEL: a failed solve whose last point is judged and refused, a cold start in the same
region, a zero step, and so on. Every other rule of L2 holds, and `x` stands for ever. The gate of
the last point is passed (`0 < pred` at a feasible iterate), and what refuses it is the test of an
f-type step. -/
theorem stays_for_ever_as_coded : ∃ (c : Const) (R : Run ℝ Bool (Bool × Bool)),
    Finite (Bool × Bool) ∧ c.Valid ∧ Frame R ∧ HalveOnReject R ∧ LeftEndHalves R ∧ FloorAsks c R ∧
    RungsOnce R ∧ SameQpEnds R ∧ (∀ k, R.lastRefused k →
      R.src k = .lastPoint ∧ R.h (R.x k) = 0 ∧ 0 < R.pred k ∧
      R.f (R.x k) - c.sigma * R.pred k < R.f (R.trial k)) ∧ (∃ k, R.lastRefused k) ∧
    (∀ k, R.lastRefused k → R.act k = .rung ∧ R.act (k + 1) = .zeroStep ∧ R.qp k ≠ R.qp (k + 1)) ∧
    (∀ k, ¬R.callerRefused k) ∧
    ∀ k, R.Stays k := by
  have hs : ∀ k, cRun.act k = .rung ∨ cRun.act k = .zeroStep := fun k => by
    simp only [cRun]; split_ifs <;> simp
  refine ⟨wc, cRun, inferInstance, wc_valid, ?_, ?_, fun _ h => h.elim, ?_, ?_, ?_, ?_, ⟨0, rfl⟩,
    ?_, fun _ => id, ?_⟩
  · refine ⟨fun _ _ => rfl, fun _ _ => le_rfl, fun _ _ => rfl, fun k h => ?_, fun _ => ?_⟩
    · rcases hs k with h' | h' <;> simp [Run.Accepts, h'] at h
    · norm_num [cRun]
  · intro k h; rcases hs k with h' | h' <;> simp [h'] at h
  · intro k; norm_num [cRun, wc]
  · rintro k ⟨h, h', _⟩
    simp only [cRun] at h h'
    split_ifs at h h'
    omega
  · intro i₁ j₁ i₂ j₂ h1 h2 h3 h4 _ _ h5 h6
    exfalso
    -- the interval holds two majors at least, so one of them is a judged rung
    have key : ∀ m, min i₁ i₂ ≤ m → m < j₂ → m % 2 ≠ 0 := by
      intro m ha hb hm
      rcases h4 m ha hb with h | ⟨_, h⟩
      · simp [cRun, hm] at h
      · exact h hm
    have a := key (j₂ - 1) (by omega) (by omega)
    have b := key (j₂ - 2) (by omega) (by omega)
    omega
  · intro k hk; have hk : k % 2 = 0 := hk; norm_num [cRun, wc, hk]
  · intro k hk
    have hwarm : k % 2 = 0 := hk
    have hcold : (k + 1) % 2 ≠ 0 := by omega
    simp [cRun, hwarm, hcold]
  · intro k; rcases hs k with h | h
    exacts [.inr (.inr h), .inl h]

/-- `f = x`, `h = 0`, and each step goes up by 1 as an h-type step with the promise `p`. -/
noncomputable def upRun (p q : ℝ) : Run ℝ Unit Unit where
  f z := z
  h _ := 0
  h_nonneg _ := le_rfl
  hRow _ := 0
  x k := k
  y _ := ()
  radius _ := 2
  region _ := 2
  width k := 100 * (1/2) ^ k
  qp _ := ()
  src _ := .main
  offer _ := .closed
  trial k := k + 1
  mult _ := ()
  pred _ := p
  fall _ := q
  ladderApproach _ := .relaxedRows 0 0
  linUserBound _ := 0
  inBox _ := True
  leftEnd _ := False
  lastRefused _ := False
  callerRefused _ := False
  act _ := .acceptH

theorem up_rules {p : ℝ} (q : ℝ) (hp : p < 0) : Frame (upRun p q) ∧ FunnelF wc (upRun p q) ∧
    FunnelH wc (upRun p q) ∧ LastPointPromises (upRun p q) ∧ LadderOffRows (upRun p q) ∧
    ∀ k, (upRun p q).Accepts k ∧ (upRun p q).inBox k ∧ (upRun p q).h ((upRun p q).x k) = 0 ∧
      (upRun p q).f ((upRun p q).x (k + 1)) = (upRun p q).f ((upRun p q).x k) + 1 := by
  refine ⟨?_, ?_, ?_, ?_, ?_, ?_⟩
  · constructor <;> intro k <;> simp [Run.Stays, upRun]
  · intro k h; cases h
  · intro k _
    refine ⟨by simpa [upRun] using hp, ?_, ?_⟩
    · change (0 : ℝ) ≤ 99/100 * (100 * (1/2) ^ k); positivity
    · simp only [upRun, wc, pow_succ]; ring
  · intro k h; cases h
  · intro k h; cases h
  · intro k; exact ⟨.inr rfl, trivial, rfl, by simp [upRun]⟩

/-- RULE-LEVEL for D2: the exact fall is 0, as the kernel asks, and the promise that the funnel
reads is below 0 by as little as one likes. `f` rises by 1 at each step. -/
theorem rise_as_coded (d : ℝ) (hd : 0 < d) : ∃ (c : Const) (R : Run ℝ Unit Unit), c.Valid ∧
    Frame R ∧ FunnelF c R ∧ FunnelH c R ∧ NotWorseThanZero R ∧ LastPointPromises R ∧
    LadderOffRows R ∧ ∀ k, R.pred k = -d ∧ R.Accepts k ∧ R.inBox k ∧ R.h (R.x k) = 0 ∧
      R.f (R.x (k + 1)) = R.f (R.x k) + 1 := by
  obtain ⟨a, b, c, d', e, g⟩ := up_rules 0 (neg_lt_zero.2 hd)
  exact ⟨wc, upRun (-d) 0, wc_valid, a, b, c, fun _ _ _ _ _ => le_rfl, d', e,
    fun k => ⟨rfl, g k⟩⟩

/-- LOGICAL COUNTERMODEL for D2 without `NotWorseThanZero`: the promise is exact, and -1. -/
theorem notWorseThanZero_needed : ∃ (c : Const) (R : Run ℝ Unit Unit), c.Valid ∧ Frame R ∧
    FunnelF c R ∧ FunnelH c R ∧ PromiseKeepsSign_notInCode R ∧ LastPointPromises R ∧
    LadderOffRows R ∧ ∀ k, R.Accepts k ∧ R.inBox k ∧ R.h (R.x k) = 0 ∧
      R.f (R.x (k + 1)) = R.f (R.x k) + 1 := by
  obtain ⟨a, b, c, d', e, g⟩ := up_rules (-1) (show (-1 : ℝ) < 0 by norm_num)
  exact ⟨wc, upRun (-1) (-1), wc_valid, a, b, c, fun _ _ _ _ h => h, d', e, g⟩

/-- RULE-LEVEL for L3: 1 and -1 change places, `f = 1 - x ^ 2` is 0 at both, and each step
promises 0. -/
theorem returns_as_coded : ∃ (c : Const) (R : Run ℝ Unit Unit), c.Valid ∧ Frame R ∧
    FunnelF c R ∧ FunnelH c R ∧ NotWorseThanZero R ∧ PromiseKeepsSign_notInCode R ∧
    (∀ k, R.Accepts k) ∧ ∀ k, R.x (k + 2) = R.x k ∧ R.width k = 100 := by
  let R : Run ℝ Unit Unit :=
    { upRun 0 0 with
      f := fun x => 1 - x ^ 2, x := fun k => (-1) ^ k, width := fun _ => 100
      trial := fun k => (-1) ^ (k + 1), act := fun _ => .acceptF }
  refine ⟨wc, R, wc_valid, ?_, ?_, ?_, fun _ _ _ _ _ => le_rfl, fun _ _ _ _ _ => le_rfl,
    fun _ => .inl rfl, fun k => ⟨by simp [R, pow_add], rfl⟩⟩
  · constructor <;> intro k <;> simp [Run.Stays, R]
  · intro k _
    refine ⟨by norm_num [R, upRun], ?_, rfl⟩
    simp only [R, upRun, ← pow_mul, mul_comm _ 2]; simp [pow_mul]
  · intro k h; cases h

/-- RULE-LEVEL for the limit of L6: no row is off by more than the tolerance in the units of the
solve, their sum is, and an open step that does not approach is tried for the model of `f`. -/
theorem sum_is_not_enough : ∃ (c : Const) (R : Run ℝ Unit Unit), c.Valid ∧ ClosedMeansMet c R ∧
    UsefulShare c R ∧ PromiseOnlyFeasible c R ∧ ∀ k, R.src k = .ladder ∧ c.tol < R.h (R.x k) ∧
      c.tol < R.linUserBound k ∧ (R.ladderApproach k).stepReading = (R.ladderApproach k).baseline ∧
      R.Tried k := by
  let R : Run ℝ Unit Unit := { lRun with
    hRow := fun _ => 1, offer := fun _ => .promise
    ladderApproach := fun _ => .relaxedRows 2 2, linUserBound := fun _ => 2
    act := fun _ => .acceptH }
  exact ⟨wc, R, wc_valid, fun _ _ _ h => by simp [R] at h, fun _ _ _ h => by simp [R] at h,
    fun _ _ _ _ => by simp [R, wc], fun _ => ⟨rfl, by norm_num [R, lRun, wc],
      by norm_num [R, wc], rfl, .inl (.inr rfl)⟩⟩

end GlobalizationProofs.SqpRules
