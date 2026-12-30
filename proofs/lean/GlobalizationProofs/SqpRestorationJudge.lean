import Mathlib

/-!
# The restoration phase that is judged by the violation

The code is `RestorationViolationStrategy::judge`, `RestorationModel::reset_slacks` and
`restoration_phase_restored` (`include/hven/detail/sqp/globalization/restoration.h`,
`src/sqp/globalization/soc_elastic_restoration.cpp`), with `RestorationStallWindow` beside them. A
phase on the active-set kernel minimizes the violation `h` over the bounds, in the variables and one
or two slacks for each row. The slacks of every judged point are set to their closed form.

* `slack_le`, `closed_form`: the closed form satisfies the rows, and the phase's objective is then
  `h`, the least that any slacks allow at this point. The same statement for the linearized rows
  says that the model value after a step is at least the violation of the linearized rows.
* `accepted_lowers`, `no_accepted_point_returns`: an accepted step lowers `h`; so no accepted point
  comes back, and there are at most as many accepted steps as there are stored values.
* `promises_bounded`: the promises of the accepted steps add up to at most `h(x₀) / σ`. So a phase
  in which each promises at least `p` accepts at most `h(x₀) / (σ p)` steps.
* `restored_rows`: where the phase says "restored", no row misses by more than the tolerance.
* `stall_window`: a phase that is not called stalled lowers its best value by a tenth over each
  window; `windows_bounded`: so while it is not restored it has a bounded number of windows.
* `resumed_radius_mem`: the radius with which the main loop goes on (`resumed_radius`) is above 0
  and within the limits; `open_step_widens`: a step that leaves rows open widens the radius only if
  the violation fell by three quarters of what the linearized rows promised, and they promised a
  fall.
* `promise_needed`: RULE-LEVEL. The share of the promise alone can round to nothing; the code asks
  for a fall above 0 too, and that is what `accepted_lowers` uses.

**Gaps.** Exact numbers. `h` and the promise are rounded in the code; the comparison is made on the
stored numbers, so `accepted_lowers` and `no_accepted_point_returns` hold for these as they stand.
Nothing here says that a phase finds a point with less violation where there is one, or that a
rejected step is followed by an accepted one: that is a matter of the subproblem's step. A zero step
is taken unjudged and moves `h` by as much as its length allows, which is not counted here. The
window says nothing at a pass with fewer than five passes before it, and it begins anew with each
run of the phase; the number of runs has its own limit (`max_restoration_escapes`).
-/

namespace GlobalizationProofs.SqpRestorationJudge

open Finset

variable {ε ι : Type*} [Fintype ε] [Fintype ι]

/-! ### 1. The slacks in closed form -/

/-- The violation: the sum of `|cE|` over the equality rows and of `max 0 cI` over the others. -/
def viol (cE : ε → ℝ) (cI : ι → ℝ) : ℝ := ∑ i, |cE i| + ∑ j, max 0 (cI j)

/-- The phase's objective. -/
def phaseObj (sE : ε → ℝ) (sI : ι → ℝ) (sp sm : ε → ℝ) (si : ι → ℝ) : ℝ :=
  ∑ i, sE i * (sp i + sm i) + ∑ j, sI j * si j

/-- The rows of the phase and the signs of its slacks. -/
structure SlackRows (cE sE sp sm : ε → ℝ) (cI sI si : ι → ℝ) : Prop where
  eq : ∀ i, cE i + sE i * (sp i - sm i) = 0
  le : ∀ j, cI j - sI j * si j ≤ 0
  sp0 : ∀ i, 0 ≤ sp i
  sm0 : ∀ i, 0 ≤ sm i
  si0 : ∀ j, 0 ≤ si j

/-- Whatever slacks satisfy the rows, the phase's objective is at least the violation. -/
theorem slack_le {cE sE sp sm : ε → ℝ} {cI sI si : ι → ℝ} (hE : ∀ i, 0 ≤ sE i)
    (hI : ∀ j, 0 ≤ sI j) (h : SlackRows cE sE sp sm cI sI si) :
    viol cE cI ≤ phaseObj sE sI sp sm si := by
  refine add_le_add (sum_le_sum fun i _ => ?_) (sum_le_sum fun j _ => ?_)
  · have h1 := h.eq i
    have h2 := mul_nonneg (hE i) (h.sp0 i)
    have h3 := mul_nonneg (hE i) (h.sm0 i)
    rw [abs_le]
    constructor <;> linarith
  · exact max_le (mul_nonneg (hI j) (h.si0 j)) (by linarith [h.le j])

/-- The closed form satisfies the rows and has the violation as its objective. The factors are at
least 1 in the code; above 0 is enough. -/
theorem closed_form {cE sE : ε → ℝ} {cI sI : ι → ℝ} (hE : ∀ i, 0 < sE i) (hI : ∀ j, 0 < sI j) :
    SlackRows cE sE (fun i => max 0 (-cE i) / sE i) (fun i => max 0 (cE i) / sE i) cI sI
        (fun j => max 0 (cI j) / sI j) ∧
      phaseObj sE sI (fun i => max 0 (-cE i) / sE i) (fun i => max 0 (cE i) / sE i)
        (fun j => max 0 (cI j) / sI j) = viol cE cI := by
  have parts : ∀ a : ℝ, max 0 (-a) - max 0 a = -a ∧ max 0 (-a) + max 0 a = |a| := by
    intro a
    rcases le_total 0 a with h | h
    · rw [max_eq_left (neg_nonpos.2 h), max_eq_right h, abs_of_nonneg h]; constructor <;> ring
    · rw [max_eq_right (neg_nonneg.2 h), max_eq_left h, abs_of_nonpos h]; constructor <;> ring
  refine ⟨⟨fun i => ?_, fun j => ?_, fun i => div_nonneg (le_max_left _ _) (hE i).le,
    fun i => div_nonneg (le_max_left _ _) (hE i).le,
    fun j => div_nonneg (le_max_left _ _) (hI j).le⟩, ?_⟩
  · rw [mul_sub, mul_div_cancel₀ _ (hE i).ne', mul_div_cancel₀ _ (hE i).ne', (parts _).1]; ring
  · rw [mul_div_cancel₀ _ (hI j).ne']; linarith [le_max_right 0 (cI j)]
  · unfold phaseObj viol
    congr 1
    · exact sum_congr rfl fun i _ => by
        rw [mul_add, mul_div_cancel₀ _ (hE i).ne', mul_div_cancel₀ _ (hE i).ne', (parts _).2]
    · exact sum_congr rfl fun j _ => mul_div_cancel₀ _ (hI j).ne'

/-- Where the phase says "restored" every row holds to the tolerance. -/
theorem restored_rows {cE : ε → ℝ} {cI : ι → ℝ} {tol : ℝ} (h : viol cE cI ≤ tol) :
    (∀ i, |cE i| ≤ tol) ∧ ∀ j, cI j ≤ tol := by
  have hE : 0 ≤ ∑ i, |cE i| := sum_nonneg fun _ _ => abs_nonneg _
  have hI : 0 ≤ ∑ j, max 0 (cI j) := sum_nonneg fun _ _ => le_max_left _ _
  unfold viol at h
  constructor
  · intro i
    have : |cE i| ≤ ∑ i, |cE i| :=
      single_le_sum (f := fun i => |cE i|) (fun _ _ => abs_nonneg _) (mem_univ i)
    linarith
  · intro j
    have : max 0 (cI j) ≤ ∑ j, max 0 (cI j) :=
      single_le_sum (f := fun j => max 0 (cI j)) (fun _ _ => le_max_left _ _) (mem_univ j)
    linarith [le_max_right 0 (cI j)]

/-! ### 2. The judge -/

/-- The acceptance test: a promise and a fall above 0, and the fall a share of the promise. -/
def Accepts (σ hOld hNew pred : ℝ) : Prop :=
  0 < pred ∧ 0 < hOld - hNew ∧ σ * pred ≤ hOld - hNew

/-- A phase: at each major the step is accepted, or the point stays. -/
def Phase {X : Type*} (σ : ℝ) (h : X → ℝ) (x : ℕ → X) (pred : ℕ → ℝ) (acc : ℕ → Prop) : Prop :=
  ∀ k, (acc k → Accepts σ (h (x k)) (h (x (k + 1))) (pred k)) ∧ (¬acc k → x (k + 1) = x k)

variable {X : Type*} {σ : ℝ} {h : X → ℝ} {x : ℕ → X} {pred : ℕ → ℝ} {acc : ℕ → Prop}

theorem accepted_lowers (hP : Phase σ h x pred acc) {k : ℕ} (hk : acc k) :
    h (x (k + 1)) < h (x k) := by linarith [((hP k).1 hk).2.1]

theorem mono (hP : Phase σ h x pred acc) {i j : ℕ} (hij : i ≤ j) : h (x j) ≤ h (x i) := by
  induction j, hij using Nat.le_induction with
  | base => exact le_rfl
  | succ j _ ih =>
    by_cases ha : acc j
    · exact (accepted_lowers hP ha).le.trans ih
    · rw [(hP j).2 ha]; exact ih

/-- A point that was left by an accepted step does not come back. -/
theorem no_accepted_point_returns (hP : Phase σ h x pred acc) {i j : ℕ} (hij : i < j)
    (ha : acc i) : x j ≠ x i := fun he => by
  have h1 := mono hP (show i + 1 ≤ j from hij)
  have h2 := accepted_lowers hP ha
  rw [he] at h1
  linarith

/-- At most as many accepted steps as there are stored values. -/
theorem accepted_le_card (hP : Phase σ h x pred acc) [DecidablePred acc] {S : Finset ℝ}
    (hS : ∀ k, h (x k) ∈ S) (n : ℕ) : ((range n).filter acc).card ≤ S.card := by
  refine card_le_card_of_injOn (fun k => h (x k)) (fun k _ => hS k) fun a ha b hb hab => ?_
  have ha' := (mem_filter.1 (mem_coe.1 ha)).2
  have hb' := (mem_filter.1 (mem_coe.1 hb)).2
  have hab : h (x a) = h (x b) := hab
  rcases lt_trichotomy a b with hlt | he | hlt
  · have := mono hP (show a + 1 ≤ b from hlt)
    linarith [accepted_lowers hP ha']
  · exact he
  · have := mono hP (show b + 1 ≤ a from hlt)
    linarith [accepted_lowers hP hb']

/-- The promises of the accepted steps, added up. -/
theorem promises_bounded (hP : Phase σ h x pred acc) [DecidablePred acc] (h0 : ∀ z, 0 ≤ h z)
    (n : ℕ) : σ * ∑ k ∈ (range n).filter acc, pred k ≤ h (x 0) := by
  have key : σ * ∑ k ∈ (range n).filter acc, pred k ≤ h (x 0) - h (x n) := by
    induction n with
    | zero => simp
    | succ n ih =>
      rw [range_add_one, filter_insert]
      split_ifs with ha
      · rw [sum_insert (by simp), mul_add]
        linarith [((hP n).1 ha).2.2]
      · rw [(hP n).2 ha]; exact ih
  linarith [h0 (x n)]

/-- With promises of at least `p` the accepted steps are bounded in number. -/
theorem accepted_bounded (hP : Phase σ h x pred acc) [DecidablePred acc] (h0 : ∀ z, 0 ≤ h z)
    (hσ : 0 < σ) {p : ℝ} (hp : 0 < p) (hpred : ∀ k, acc k → p ≤ pred k) (n : ℕ) :
    (((range n).filter acc).card : ℝ) ≤ h (x 0) / (σ * p) := by
  have h1 := promises_bounded hP h0 n
  have h2 := card_nsmul_le_sum ((range n).filter acc) pred p
    fun k hk => hpred k (mem_filter.1 hk).2
  rw [nsmul_eq_mul] at h2
  rw [le_div_iff₀ (mul_pos hσ hp)]
  nlinarith [mul_le_mul_of_nonneg_left h2 hσ.le]

/-- RULE-LEVEL: the rounded share of a promise can be 0, and then the point with the same violation
passes the share alone. `rnd` is rounding to an integer. -/
theorem promise_needed : ∃ (rnd : ℝ → ℝ) (σ hOld hNew pred : ℝ), Monotone rnd ∧ 0 < σ ∧ 0 < pred ∧
    rnd (σ * pred) ≤ hOld - hNew ∧ ¬hNew < hOld := by
  refine ⟨fun a => (⌊a⌋ : ℝ), 1 / 10000, 1, 1, 1,
    fun a b hab => Int.cast_le.2 (Int.floor_mono hab), by norm_num, by norm_num, ?_, by norm_num⟩
  have : ⌊(1 / 10000 * 1 : ℝ)⌋ = 0 := by rw [Int.floor_eq_iff]; norm_num
  simp only [this]
  norm_num

/-! ### 3. The stall window -/

/-- Pass `k` is not called stalled: `r` is the latest pass that lies at least five passes and one
window of work back, and the best value has fallen to `φ` times the one there. `best` is the running
least value. No such `r`, no verdict. -/
def NotStalled (φ : ℝ) (w : ℕ) (work : ℕ → ℕ) (best : ℕ → ℝ) (k : ℕ) : Prop :=
  ∀ r, r + 5 ≤ k → work r + w ≤ work k → (∀ i, i + 5 ≤ k → work i + w ≤ work k → i ≤ r) →
    best k ≤ φ * best r

/-- **Each window lowers the best value to `φ` times what it was**, `φ = 0.9` in the code: `a m` are
passes that lie at least five passes and one window apart. -/
theorem stall_window {φ : ℝ} (hφ : 0 ≤ φ) {w : ℕ} {work : ℕ → ℕ} {best : ℕ → ℝ}
    (hb : Antitone best) (hn : ∀ k, NotStalled φ w work best k) {a : ℕ → ℕ}
    (h5 : ∀ m, a m + 5 ≤ a (m + 1)) (hw : ∀ m, work (a m) + w ≤ work (a (m + 1))) (m : ℕ) :
    best (a m) ≤ φ ^ m * best (a 0) := by
  induction m with
  | zero => simp
  | succ m ih =>
    classical
    let T := (range (a (m + 1))).filter fun i => i + 5 ≤ a (m + 1) ∧ work i + w ≤ work (a (m + 1))
    have hT : a m ∈ T := mem_filter.2 ⟨mem_range.2 (by have := h5 m; omega), h5 m, hw m⟩
    obtain ⟨h1, h2⟩ := (mem_filter.1 (T.max'_mem ⟨_, hT⟩)).2
    have h3 := hn (a (m + 1)) (T.max' ⟨_, hT⟩) h1 h2 fun i h h' =>
      T.le_max' i (mem_filter.2 ⟨mem_range.2 (by omega), h, h'⟩)
    have h4 : best (T.max' ⟨_, hT⟩) ≤ best (a m) := hb (T.le_max' _ hT)
    calc best (a (m + 1)) ≤ φ * best (T.max' ⟨_, hT⟩) := h3
      _ ≤ φ * (φ ^ m * best (a 0)) := mul_le_mul_of_nonneg_left (h4.trans ih) hφ
      _ = φ ^ (m + 1) * best (a 0) := by ring

/-- So a phase that is never called stalled and never restored has a bounded number of windows. -/
theorem windows_bounded {φ : ℝ} (hφ : 0 ≤ φ) {w : ℕ} {work : ℕ → ℕ} {best : ℕ → ℝ}
    (hb : Antitone best) (hn : ∀ k, NotStalled φ w work best k) {a : ℕ → ℕ}
    (h5 : ∀ m, a m + 5 ≤ a (m + 1)) (hw : ∀ m, work (a m) + w ≤ work (a (m + 1))) {tol : ℝ}
    {M : ℕ} (hM : φ ^ M * best (a 0) ≤ tol) : best (a M) ≤ tol :=
  (stall_window hφ hb hn h5 hw M).trans hM

/-- From a violation of 1000 to a tolerance of 1e-6 at most 197 windows. -/
theorem windows_example : (9 / 10 : ℝ) ^ 197 * 1000 ≤ 1 / 10 ^ 6 := by norm_num

/-- The hypotheses of the judge hold together: one accepted step, then the point stays. -/
theorem phase_exists : ∃ (x : ℕ → ℝ) (pred : ℕ → ℝ) (acc : ℕ → Prop),
    Phase (1 / 10000) (fun z => |z|) x pred acc ∧ acc 0 := by
  refine ⟨fun k => if k = 0 then 1 else 0, fun _ => 1, fun k => k = 0, fun k => ⟨?_, ?_⟩, rfl⟩
  · rintro rfl; norm_num [Accepts]
  · intro hk; simp [hk]

/-! ### The radius after a phase, and after an open step -/

/-- `resumed_radius`, `kResumedRadiusFloor = 1e-4`. -/
noncomputable def resumedRadius (phase lo hi : ℝ) : ℝ := min (max (max phase (1 / 10 ^ 4)) lo) hi

theorem resumed_radius_mem {phase lo hi : ℝ} (hhi : 0 < hi) (h : lo ≤ hi) :
    0 < resumedRadius phase lo hi ∧ lo ≤ resumedRadius phase lo hi ∧
      resumedRadius phase lo hi ≤ hi ∧ min (1 / 10 ^ 4) hi ≤ resumedRadius phase lo hi := by
  have h1 : (1 : ℝ) / 10 ^ 4 ≤ max (max phase (1 / 10 ^ 4)) lo :=
    (le_max_right _ _).trans (le_max_left _ _)
  have h2 : (0 : ℝ) < 1 / 10 ^ 4 := by norm_num
  exact ⟨lt_min (h2.trans_le h1) hhi, le_min (le_max_right _ _) h, min_le_right _ _,
    min_le_min_right hi h1⟩

/-- `feasibility_step_widens` for an open step, `kOpenStepGrowShare = 3/4`. -/
theorem open_step_widens {old lin new : ℝ} (h : 0 < old - lin)
    (h' : 3 / 4 ≤ (old - new) / (old - lin)) : new ≤ old - 3 / 4 * (old - lin) ∧ new < old := by
  rw [le_div_iff₀ h] at h'
  constructor <;> linarith

end GlobalizationProofs.SqpRestorationJudge
