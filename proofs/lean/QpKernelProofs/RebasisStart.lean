import QpKernelProofs.EntryLabels
import QpKernelProofs.LuCert

/-!
# A re-basis at the start of a solve: trigger, comparison, restoration

A solve that starts from an inherited basis factorizes it and reads a condition number from the
factors. If the reading has grown too much, a re-basis is ATTEMPTED: another basis is chosen from
the basic and superbasic columns and factorized. The attempt is accepted or rejected; a rejected
attempt restores the state found before it. This module treats the rules of such a start.

**The attempt** (`Saved`, `Candidate`, `outcome`). A candidate is rejected if it is not `clean`: it
would need a repair, its factorizations fail (every entry of the ladder is used up, a result is not
finite, storage runs out), or it has more superbasics than allowed. It is also rejected if its
estimate is below `f` times the estimate of the basis it replaces, `0 ≤ f ≤ 1`.
* `rejected_identity`, `rejected_keep`, `outcome_entry`, `outcome_part`, `outcome_cert`: after an
  accepted or a rejected attempt the partition rule, the finite sides, the size of the basis and
  the truth of a certified bound stand, and no label is counted as removed.
* `attempts_est`, `attempts_full`: after `k` attempts in a row the estimate is at least `f ^ k`
  times the first one; with `f = 1` it never falls.
* `plain_loses`: this is sharp. **A stated limit of the rule**: for `f < 1` several accepted
  attempts together can lower the estimate by more than the factor `f`, and the comparison does not
  prevent it. The attempts lie at different starts; each needs its own firing of the trigger.

**The trigger** (`Fires`, `record`). The reading `k` fires against the record `r` if `10 r < k`. The
record is made only if there is none, after the test, and shrinks by `9/10` at a warm start that
does not fire. After an attempt it is the reading of the basis that stands. A reading that is
undefined, infinite or not a number is `none`: it does not fire and is not recorded
(`undefined_reading`).

**Which starts are counted.** The first start, and any start that finds nothing on record, may be
cold or warm: it only records. Every other start counted here is WARM. A cold start that finds a
record has no test, no factor `9/10` and no attempt; it is left out of the count. A repair also
writes the record, with the reading after it. That is not modelled: the statements on the trigger
are for starts between which no repair is made.
* `record_first_never_fires`, `every_start_never_fires`: two other rules that never fire.
* `unchanged_fires_iff`, `grown_fires`, `ninefold_fires`: when the present rule fires.
* `restored_record_refires`: if a rejection restores the old record too, an unchanged reading fires
  again at the next start.
* `rejections_le`, `rejections_le_scaled`, `rejections_le_double`, `alternating_fires_iff`: bounds
  for rejections at consecutive starts; no bound on the number of attempts over many solves.

**The work** (`startWork`): `start_work_le`, `start_work_one`, `start_work_attained`.

**The estimate is a real number here, and nothing is claimed about the smallest singular value.** It
stands for `1/γ`, where `γ` is a lower bound on the 1-norm of the inverse in exact arithmetic. So it
is not below the inverse of that norm, but it can be far above it (`estimate_too_large`). It is no
bound on the smallest singular value, from either side. The value `0` means that there is no usable
estimate; against a basis with estimate `0` every `clean` candidate is accepted, also one with
estimate `0`. Every statement on estimates compares estimates only.

Not modelled: how a candidate is chosen, factorized and evaluated; a refactorization of the restored
basis that fails, after which the solve ends with the status of that factorization; that a repeated
factorization gives the same values (the rule restores the numbers);
rounding in the test and in the products with `f` and `9/10`; what changes the estimate between two
attempts, such as an exchange, a repair, new matrix data or a factorization with other options; a
re-basis inside a solve, which the rules exclude.
-/

namespace QpKernelProofs

namespace RebasisStart

open Matrix EntryLabels Phase1RT

/-! ### One attempt -/

/-- What is saved before an attempt and restored by a rejection. `K` is the type of the latch, `R`
that of the rank record. The record of the condition reading is NOT part of it: after a rejection it
becomes the reading of the restored basis (`record`, `restored_record_refires`). -/
structure Saved (L K R : Type*) (m : ℕ) where
  /-- the labels -/
  lab : L → Lab
  /-- the basis matrix and its certified bound, if there is one -/
  cert : Refresh.State m
  /-- the estimate of the standing factorization -/
  est : ℝ
  /-- the ladder entry of the standing factorization -/
  entry : ℕ
  /-- the latch of the rank-revealing factorization -/
  latch : K
  /-- the rank record -/
  rank : R
  /-- the reference size of the basic solution -/
  xRef : ℝ
  /-- the reference size of the multipliers -/
  piRef : ℝ

variable {L K R : Type*} {m : ℕ}

/-- A candidate: the state its factorization and evaluation would leave, and whether it can be used
as it is. If it is not `clean`, `new` has no meaning and `outcome` does not read it. -/
structure Candidate (L K R : Type*) (m : ℕ) where
  /-- the state with the new basis -/
  new : Saved L K R m
  /-- the new basis can be used as it is: it needs no repair, its factorization did not use up the
  ladder, run out of storage or give a result that is not finite, and the number of superbasics is
  within its limit. Which of these fails is not modelled. -/
  clean : Prop

open Classical in
/-- **The rule.** The candidate is accepted if it is `clean` and its estimate is at least `f` times
the estimate of the basis it replaces. Otherwise the saved state is restored; the factorization that
restores it is taken to succeed. -/
noncomputable def outcome (f : ℝ) (s : Saved L K R m) (c : Candidate L K R m) : Saved L K R m :=
  if c.clean ∧ f * s.est ≤ c.new.est then c.new else s

variable {f : ℝ} {s : Saved L K R m} {c : Candidate L K R m}

/-- An accepted candidate stands: the rule itself. -/
theorem outcome_accepted (h1 : c.clean) (h2 : f * s.est ≤ c.new.est) : outcome f s c = c.new :=
  ite_eq_left ⟨h1, h2⟩

/-- **A rejected attempt is the identity on the saved state.** This is the rule itself: everything
listed in `Saved` is restored. -/
theorem rejected_identity (h : ¬ c.clean ∨ c.new.est < f * s.est) : outcome f s c = s :=
  ite_eq_right fun h' => h.elim (fun h => h h'.1) fun h => absurd h'.2 (not_le.mpr h)

/-- For the certified bound a rejected attempt is ONE event, the one that changes nothing. Read as a
change of the basis and a change back it would lose the bound (`Refresh.Step.drop`). -/
theorem rejected_keep (M : FPModel) (h : ¬ c.clean ∨ c.new.est < f * s.est) :
    Refresh.Step M s.cert (outcome f s c).cert := by
  rw [rejected_identity h]; exact .keep _

/-- **A certified bound stays true** through an attempt, accepted or rejected, if the refresh rule
led to the state before it and leads from there to the candidate. -/
theorem outcome_cert {M : FPModel} {B₀ : Matrix (Fin m) (Fin m) ℝ}
    (h0 : Relation.ReflTransGen (Refresh.Step M) ⟨B₀, none⟩ s.cert)
    (hc : Relation.ReflTransGen (Refresh.Step M) s.cert c.new.cert) {Φ : ℝ}
    (hΦ : (outcome f s c).cert.cert = some Φ) :
    IsUnit (outcome f s c).cert.B.det ∧ frobSq (outcome f s c).cert.B⁻¹ ≤ Φ := by
  have h : Relation.ReflTransGen (Refresh.Step M) ⟨B₀, none⟩ (outcome f s c).cert := by
    unfold outcome
    split_ifs
    · exact h0.trans hc
    · exact h0
  obtain ⟨h1, h2, -⟩ := Refresh.refresh_invariant h hΦ
  exact ⟨h1, h2⟩

section Labels

variable [DecidableEq L] [Fintype L] {pin struct : L → Prop} {bd : L → Bool → Prop}

omit [DecidableEq L] in
/-- On the labels every attempt is a reduced re-basis; a rejected one is the identity. -/
theorem outcome_rebasis {k : L → Prop} (hc : ReBasis struct k s.lab c.new.lab) :
    ReBasis struct k s.lab (outcome f s c).lab := by
  unfold outcome
  split_ifs
  · exact hc
  · exact rebasis_refl _ _ _

/-- **An attempt, accepted or rejected, is part of the entry of the solve**, and it counts no
removed label: the count is that of the completion, `J.card`. Hypotheses: the labels before the
attempt are those after the completion (`hs`), with no other repair in between, and those of the
candidate are a reduced re-basis of them (`hc`). -/
theorem outcome_entry {st₀ : L → Lab} {side : L → Bool} {J S : Finset L}
    (hJ : CompletionOk struct m (ingested pin struct bd side st₀) J S)
    (hs : s.lab = repaired (ingested pin struct bd side st₀) J S)
    (hc : ReBasis struct (Kept pin struct s.lab) s.lab c.new.lab) :
    Entry pin struct bd m st₀ (outcome f s c).lab J.card := by
  have h := outcome_rebasis (f := f) hc
  rw [hs] at h
  exact .mk hJ h .refl

/-- **After the attempt**, accepted or rejected, the partition rule holds, every nonbasic label is
at a finite side, no label is temporary, and the basis has `m` columns. -/
theorem outcome_part {st₀ : L → Lab} {side : L → Bool} {J S : Finset L}
    (hbox : ∀ l b, pin l → bd l b)
    (hJ : CompletionOk struct m (ingested pin struct bd side st₀) J S)
    (hs : s.lab = repaired (ingested pin struct bd side st₀) J S)
    (hc : ReBasis struct (Kept pin struct s.lab) s.lab c.new.lab) :
    PartOk pin struct (outcome f s c).lab ∧ SideIn bd (outcome f s c).lab ∧
      (∀ l, (outcome f s c).lab l ≠ .temp) ∧ num .basic (outcome f s c).lab = m := by
  have h := outcome_entry (f := f) hJ hs hc
  exact ⟨(entry_part hbox h).1, entry_sides hbox h, (entry_part hbox h).2⟩

end Labels

/-! ### Several attempts -/

/-- One attempt, accepted or rejected, leaves at least `f` times the estimate. For an accepted one
this is the test of the rule itself. -/
theorem outcome_est (hf : f ≤ 1) (h0 : 0 ≤ s.est) : f * s.est ≤ (outcome f s c).est := by
  unfold outcome
  split_ifs with h
  · exact h.2
  · nlinarith

/-- **After `k` attempts in a row**, accepted or rejected, the estimate is at least `f ^ k` times
the first one. In a row: nothing but the attempts changes the estimate in between, so no exchange,
no repair and no new matrix data. A comparison of estimates; it says nothing about singular
values. -/
theorem attempts_est {s : ℕ → Saved L K R m} {c : ℕ → Candidate L K R m} {k : ℕ} (hf0 : 0 ≤ f)
    (hf1 : f ≤ 1) (h0 : 0 ≤ (s 0).est) (h : ∀ i < k, s (i + 1) = outcome f (s i) (c i)) :
    f ^ k * (s 0).est ≤ (s k).est := by
  induction k with
  | zero => simp
  | succ k ih =>
    have h1 := ih fun i hi => h i (by omega)
    have h2 : 0 ≤ (s k).est := (mul_nonneg (pow_nonneg hf0 k) h0).trans h1
    rw [h k (by omega), pow_succ', mul_assoc]
    exact (mul_le_mul_of_nonneg_left h1 hf0).trans (outcome_est hf1 h2)

/-- **With `f = 1` the estimate never falls** over attempts in a row, between any two of the
states. -/
theorem attempts_full {s : ℕ → Saved L K R m} {c : ℕ → Candidate L K R m} {k : ℕ}
    (h : ∀ i < k, s (i + 1) = outcome 1 (s i) (c i)) {i j : ℕ} (hij : i ≤ j) (hj : j ≤ k) :
    (s i).est ≤ (s j).est := by
  induction j, hij using Nat.le_induction with
  | base => exact le_rfl
  | succ j _ ih =>
    refine (ih (by omega)).trans ?_
    rw [h j (by omega)]
    unfold outcome
    split_ifs with h'
    · simpa using h'.2
    · exact le_rfl

/-- **The bound of `attempts_est` is sharp** (RULE-LEVEL, a stated limit of the comparison; the
trigger is not part of the statement): from every state there is a sequence of attempts, all
accepted, after which the estimate is exactly `f ^ k` times the first one, for every `k`. A
degenerate instance: the estimates are chosen numbers and the states differ in nothing else, not
even in the basis. That a selection of columns produces such a sequence is not claimed. -/
theorem plain_loses (f : ℝ) (s₀ : Saved L K R m) :
    ∃ (s : ℕ → Saved L K R m) (c : ℕ → Candidate L K R m), s 0 = s₀ ∧
      (∀ i, (c i).clean ∧ f * (s i).est ≤ (c i).new.est ∧ s (i + 1) = outcome f (s i) (c i)) ∧
      ∀ k, (s k).est = f ^ k * s₀.est := by
  let s : ℕ → Saved L K R m := fun i => { s₀ with est := f ^ i * s₀.est }
  have h : ∀ i, f * (s i).est ≤ (s (i + 1)).est := fun i => by
    show f * (f ^ i * s₀.est) ≤ f ^ (i + 1) * s₀.est
    rw [pow_succ', mul_assoc]
  exact ⟨s, fun i => ⟨s (i + 1), True⟩, by simp [s],
    fun i => ⟨trivial, h i, (outcome_accepted (c := ⟨s (i + 1), True⟩) trivial (h i)).symm⟩,
    fun _ => rfl⟩

/-- **Why nothing is claimed about singular values** (LOGICAL COUNTERMODEL to "the estimate is a
lower bound", for an estimate from one vector; a practical estimator uses several and is not treated
here). `B = diag(1, δ)`: the vector `e₀` has 1-norm `1` and `B⁻¹ e₀` has 1-norm `1`, so the
estimate from it is `1`; but `‖B e₁‖ = δ` with `‖e₁‖ = 1`, for every `δ > 0`, however small. -/
theorem estimate_too_large {δ : ℝ} (hδ : 0 < δ) :
    ∑ i, |((diagonal ![1, δ])⁻¹ *ᵥ Pi.single 0 1) i| = 1 ∧
      vn (Pi.single 1 1 : Fin 2 → ℝ) = 1 ∧
      vn (diagonal ![1, δ] *ᵥ (Pi.single 1 1 : Fin 2 → ℝ)) = δ := by
  have e : (diagonal ![1, δ])⁻¹ = diagonal ![1, δ⁻¹] := by
    refine inv_eq_right_inv ?_
    rw [diagonal_mul_diagonal, ← diagonal_one]
    congr 1; funext i; fin_cases i <;> simp [hδ.ne']
  refine ⟨by rw [e]; simp [Fin.sum_univ_two, mulVec_diagonal], ?_, ?_⟩
  · simp [vn, dotProduct, Fin.sum_univ_two]
  · simp [vn, dotProduct, Fin.sum_univ_two, mulVec_diagonal, Real.sqrt_mul_self hδ.le]

/-- **Both outcomes occur**, for one candidate. Structurals `0` basic and `1` superbasic; the
candidate exchanges them and halves the estimate. It is rejected for `f = 3/4`, accepted for
`f = 1/4`. The hypotheses of `outcome_part` hold. A degenerate instance: one row, no slack, nothing
pinned, no infinite side, no certified bound. Not exercised: a completion that changes a label, a
candidate that needs a repair, one with a better estimate, a rank shortfall. -/
theorem attempt_example :
    ∃ (s : Saved (Fin 2) Unit Unit 1) (c : Candidate (Fin 2) Unit Unit 1),
      CompletionOk (fun _ => True) 1 (ingested (fun _ => False) (fun _ => True) (fun _ _ => True)
        (fun _ => false) ![.basic, .super]) ∅ ∅ ∧
      s.lab = repaired (ingested (fun _ => False) (fun _ => True) (fun _ _ => True)
        (fun _ => false) ![.basic, .super]) ∅ ∅ ∧
      s.lab = ![.basic, .super] ∧ s.est = 1 ∧ c.new.est = 1 / 2 ∧
      ReBasis (fun _ => True) (Kept (fun _ => False) (fun _ => True) s.lab) s.lab c.new.lab ∧
      outcome (3 / 4) s c = s ∧
      outcome (1 / 4) s c = c.new ∧ c.new.lab = ![.super, .basic] := by
  let s : Saved (Fin 2) Unit Unit 1 := ⟨![.basic, .super], ⟨1, none⟩, 1, 1, (), (), 1, 1⟩
  let c : Candidate (Fin 2) Unit Unit 1 :=
    ⟨⟨![.super, .basic], ⟨1, none⟩, 1 / 2, 1, (), (), 1, 1⟩, True⟩
  have i : ingested (fun _ : Fin 2 => False) (fun _ => True) (fun _ _ => True) (fun _ => false)
      ![.basic, .super] = ![.basic, .super] := by
    funext l; fin_cases l <;> simp [ingested, reenter, reconcile, settle]
  refine ⟨s, c, by rw [i]; exact ⟨by simp, by simp, by decide⟩,
    by rw [i]; funext l; simp [repaired, s], rfl, rfl, rfl,
    ⟨fun l h => h.1.elim, ?_, ?_, by decide⟩,
    rejected_identity (.inr (by norm_num [s, c])),
    outcome_accepted trivial (by norm_num [s, c]), rfl⟩
  · intro l _ _; fin_cases l <;> simp [c]
  · intro l h1 h2; fin_cases l <;> simp [s] at h1 h2

/-! ### The trigger -/

/-- The test at a start: a record `r` exists, the reading `k` is defined, and `10 r < k`. `none`
stands for "no record" and for a reading that is undefined, infinite or not a number. -/
def Fires (r k : Option ℝ) : Prop := ∃ a b, r = some a ∧ k = some b ∧ 10 * a < b

@[simp] theorem fires_some {a b : ℝ} : Fires (some a) (some b) ↔ 10 * a < b := by
  simp [Fires]

@[simp] theorem fires_none (k : Option ℝ) : ¬ Fires none k := by simp [Fires]

open Classical in
/-- **The record on file at start `n`**, before its test, if no repair writes it. A start with a
record on file is a warm start; cold starts with a record are not counted.
`k n` is the reading of the start
factorization, `k' n` the reading of the basis that stands after an attempt: that of the new basis
if it was accepted, `k n` if it was rejected. The test comes first. If it fires, `k' n` replaces the
record; if `k' n` is `none`, nothing is on record afterwards.
If not, and nothing is on record, `k n` is recorded; an existing record shrinks to `9/10`. -/
noncomputable def record (k k' : ℕ → Option ℝ) : ℕ → Option ℝ
  | 0 => none
  | n + 1 =>
    if Fires (record k k' n) (k n) then k' n
    else match record k k' n with
      | none => k n
      | some a => some (9 / 10 * a)

theorem record_fired {k k' : ℕ → Option ℝ} {n : ℕ} (h : Fires (record k k' n) (k n)) :
    record k k' (n + 1) = k' n := ite_eq_left h

theorem record_first {k k' : ℕ → Option ℝ} {n : ℕ} (h : record k k' n = none) :
    record k k' (n + 1) = k n := by simp [record, h]

theorem record_shrinks {k k' : ℕ → Option ℝ} {n : ℕ} {a : ℝ} (h : record k k' n = some a)
    (hf : ¬ Fires (some a) (k n)) : record k k' (n + 1) = some (9 / 10 * a) := by
  simp [record, h, hf]

/-- **An undefined reading**, which includes an infinite one and one that is not a number, does not
fire and is not recorded: without a record there is still none, and an existing one shrinks. -/
theorem undefined_reading {k k' : ℕ → Option ℝ} {n : ℕ} (h : k n = none) :
    ¬ Fires (record k k' n) (k n) ∧
      record k k' (n + 1) = (record k k' n).map fun a => 9 / 10 * a := by
  have h1 : ¬ Fires (record k k' n) (k n) := by simp [Fires, h]
  refine ⟨h1, ?_⟩
  cases hr : record k k' n with
  | none => rw [record_first hr, h]; rfl
  | some a => rw [hr] at h1; exact record_shrinks hr h1

/-- **Recording before the test** (RULE-LEVEL): if every start records its reading and then tests
it, the test compares a reading with itself and never fires. -/
theorem record_first_never_fires {k : ℝ} (hk : 0 ≤ k) : ¬ Fires (some k) (some k) := by
  rw [fires_some]; linarith

/-- **Recording at every start** (RULE-LEVEL): each start is then compared with the one before. The
readings `1, 9, 81, …` grow without bound and never fire. -/
theorem every_start_never_fires (n : ℕ) :
    ¬ Fires (some ((9 : ℝ) ^ n)) (some ((9 : ℝ) ^ (n + 1))) := by
  rw [fires_some, pow_succ]
  have : (0 : ℝ) < 9 ^ n := by positivity
  linarith

/-- The factor `10` is used up by `22` factors `9/10`, and not by fewer. -/
theorem shrunk_fires_iff (j : ℕ) : 10 * (9 / 10 : ℝ) ^ j < 1 ↔ 22 ≤ j := by
  constructor
  · intro h
    by_contra hj
    have : (9 / 10 : ℝ) ^ 21 ≤ (9 / 10) ^ j :=
      pow_le_pow_of_le_one (by norm_num) (by norm_num) (by omega)
    norm_num at this h; linarith
  · intro h
    have : (9 / 10 : ℝ) ^ j ≤ (9 / 10) ^ 22 :=
      pow_le_pow_of_le_one (by norm_num) (by norm_num) h
    norm_num at this ⊢; linarith

/-- While no test fires, the record made at start `0` shrinks geometrically. -/
theorem record_quiet {k k' : ℕ → Option ℝ} {a : ℝ} (h0 : k 0 = some a) (n : ℕ)
    (hq : ∀ i ≤ n, ¬ Fires (record k k' i) (k i)) :
    record k k' (n + 1) = some ((9 / 10) ^ n * a) := by
  induction n with
  | zero => rw [record_first rfl, h0]; simp
  | succ n ih =>
    have h1 := ih fun i hi => hq i (by omega)
    have h2 := hq (n + 1) le_rfl
    rw [h1] at h2
    rw [record_shrinks h1 h2, pow_succ]; congr 1; ring

/-- **An unchanged reading fires at every 23rd warm start**, if an attempt leaves the reading as it
is, as a rejected one does, and no repair writes the record: `22` warm starts without an attempt lie
between two attempts. Start `0`, cold or warm, makes the record. -/
theorem unchanged_fires_iff {a : ℝ} (ha : 0 < a) (n : ℕ) :
    Fires (record (fun _ => some a) (fun _ => some a) n) (some a) ↔ 0 < n ∧ 23 ∣ n := by
  have key : ∀ j : ℕ, Fires (some ((9 / 10) ^ j * a)) (some a) ↔ 22 ≤ j := fun j => by
    rw [fires_some, ← shrunk_fires_iff j]
    constructor <;> intro h
    · by_contra h'
      rw [not_lt] at h'
      nlinarith
    · nlinarith
  have hr : ∀ n : ℕ, record (fun _ => some a) (fun _ => some a) (n + 1)
      = some ((9 / 10) ^ (n % 23) * a) := by
    intro n
    induction n with
    | zero => rw [record_first rfl]; simp
    | succ n ih =>
      by_cases h : 22 ≤ n % 23
      · rw [record_fired (by rw [ih]; exact (key _).mpr h)]
        have : (n + 1) % 23 = 0 := by omega
        simp [this]
      · rw [record_shrinks ih (by rw [key]; exact h)]
        have : (n + 1) % 23 = n % 23 + 1 := by omega
        rw [this, pow_succ]; congr 1; ring
  cases n with
  | zero => simp [record]
  | succ n => rw [hr, key]; omega

/-- **A reading that is not smaller than the first one**: if the reading at start `23` is not, the
trigger has fired by then, whatever the readings in between were, undefined ones included. No repair
may write the record in between: a repair in the solve of start `10` that records the same reading
again would delay the firing. -/
theorem grown_fires {k k' : ℕ → Option ℝ} {a b : ℝ} (ha : 0 < a) (h0 : k 0 = some a)
    (h1 : k 23 = some b) (hab : a ≤ b) : ∃ i ≤ 23, Fires (record k k' i) (k i) := by
  by_contra hc
  have hq : ∀ i ≤ 23, ¬ Fires (record k k' i) (k i) := fun i hi h => hc ⟨i, hi, h⟩
  have h2 := hq 23 le_rfl
  rw [record_quiet h0 22 fun i hi => hq i (by omega), h1, fires_some] at h2
  have := (shrunk_fires_iff 22).mpr le_rfl
  exact h2 (by nlinarith)

/-- The readings `1, 9, 81, …`, which never fire if every start records, fire at start `2`. -/
theorem ninefold_fires (k' : ℕ → Option ℝ) :
    ¬ Fires (record (fun n => some ((9 : ℝ) ^ n)) k' 1) (some (9 ^ 1)) ∧
      Fires (record (fun n => some ((9 : ℝ) ^ n)) k' 2) (some (9 ^ 2)) := by
  have h1 : record (fun n => some ((9 : ℝ) ^ n)) k' 1 = some 1 := by
    rw [record_first rfl]; simp
  have h2 : ¬ Fires (some (1 : ℝ)) (some (9 ^ 1)) := by rw [fires_some]; norm_num
  refine ⟨by rw [h1]; exact h2, ?_⟩
  rw [record_shrinks h1 h2, fires_some]; norm_num

/-- **If a rejection restores the old record as well, an unchanged reading fires again at the next
start** (RULE-LEVEL; this is why the record is not part of `Saved`), and at every later one, also if
the record shrinks further by factors `q ≤ 1`. -/
theorem restored_record_refires {a b q : ℝ} (ha : 0 ≤ a) (hq : q ≤ 1)
    (h : Fires (some a) (some b)) : Fires (some (q * a)) (some b) := by
  rw [fires_some] at h ⊢
  nlinarith

/-- **Rejections at consecutive warm starts.** Each records its reading (`record_fired`), and the
next start fires against it, which is the hypothesis `h`: so after `N` further rejections the
reading is at least `10 ^ N`. The readings may change between the starts, through exchanges or new
data; no repair writes the record in between. -/
theorem rejections_le {k : ℕ → ℝ} {N : ℕ} (h0 : 1 ≤ k 0)
    (h : ∀ i < N, Fires (some (k i)) (some (k (i + 1)))) : (10 : ℝ) ^ N ≤ k N := by
  induction N with
  | zero => simpa using h0
  | succ N ih =>
    have h1 := ih fun i hi => h i (by omega)
    have h2 := h N (by omega)
    rw [fires_some] at h2
    rw [pow_succ]; linarith

/-- With readings of at most `U < 10 ^ (n + 1)` at most `n` rejections at consecutive starts follow
the first one. -/
theorem rejections_le_of_lt {k : ℕ → ℝ} {N n : ℕ} {U : ℝ} (h0 : 1 ≤ k 0)
    (h : ∀ i < N, Fires (some (k i)) (some (k (i + 1)))) (hU : k N ≤ U)
    (hn : U < 10 ^ (n + 1)) : N ≤ n := by
  by_contra hc
  have h1 : (10 : ℝ) ^ (n + 1) ≤ 10 ^ N := pow_le_pow_right₀ (by norm_num) (by omega)
  linarith [rejections_le h0 h]

/-- At most `14` follow the first one, so at most `15` in a row, if the reading is at least `1` and
at most `g / θ`, with a growth limit `g = 1e4` and an absolute singularity tolerance `θ = 3.7e-11`
on entries of size at most `1`. That every accepted factorization keeps this limit is a hypothesis
here (`hU`). The first one fires against a record that may have shrunk below `1`. -/
theorem rejections_le_scaled {k : ℕ → ℝ} {N : ℕ} (h0 : 1 ≤ k 0)
    (h : ∀ i < N, Fires (some (k i)) (some (k (i + 1)))) (hU : k N ≤ 1e4 / 3.7e-11) : N ≤ 14 :=
  rejections_le_of_lt h0 h hU (by norm_num)

/-- At most `308` follow the first one, if the reading is only known to be a finite double. -/
theorem rejections_le_double {k : ℕ → ℝ} {N : ℕ} (h0 : 1 ≤ k 0)
    (h : ∀ i < N, Fires (some (k i)) (some (k (i + 1)))) (hU : k N ≤ 2 ^ 1024) : N ≤ 308 := by
  refine rejections_le_of_lt h0 h hU ?_
  calc (2 : ℝ) ^ 1024 = 2 ^ 4 * (2 ^ 10) ^ 102 := by rw [← pow_mul, ← pow_add]
    _ < 10 ^ 3 * (10 ^ 3) ^ 102 := by norm_num
    _ = 10 ^ (308 + 1) := by rw [← pow_mul, ← pow_add]

/-- **No bound over many solves** (RULE-LEVEL). The readings alternate between `1` and `11`, and
every attempt leaves a basis with reading `1`: every second start fires, for ever. The number of
attempts is bounded only by the number of starts. -/
theorem alternating_fires_iff (n : ℕ) :
    Fires (record (fun n => some (if Even n then 1 else 11)) (fun _ => some 1) n)
      (some (if Even n then 1 else 11)) ↔ Odd n := by
  set k : ℕ → Option ℝ := fun n => some (if Even n then 1 else 11) with hk
  have k0 : ∀ j : ℕ, k (2 * j) = some 1 := fun j => by simp [hk]
  have k1 : ∀ j : ℕ, k (2 * j + 1) = some 11 := fun j => by simp [hk]
  have key : ∀ j : ℕ, ∃ a : ℝ, 0 ≤ a ∧ a ≤ 1 ∧ record k (fun _ => some 1) (2 * j + 1) = some a := by
    intro j
    induction j with
    | zero => exact ⟨1, by norm_num, le_rfl, by rw [record_first rfl]; exact k0 0⟩
    | succ j ih =>
      obtain ⟨a, _, h2, h3⟩ := ih
      have f1 : Fires (record k (fun _ => some 1) (2 * j + 1)) (k (2 * j + 1)) := by
        rw [h3, k1, fires_some]; linarith
      have r2 : record k (fun _ => some 1) (2 * (j + 1)) = some 1 := record_fired f1
      refine ⟨9 / 10 * 1, by norm_num, by norm_num, record_shrinks r2 ?_⟩
      rw [k0, fires_some]; norm_num
  change Fires (record k (fun _ => some 1) n) (k n) ↔ Odd n
  rcases Nat.even_or_odd' n with ⟨j, rfl | rfl⟩
  · refine ⟨fun h => absurd h ?_, fun h => absurd h (by simp)⟩
    cases j with
    | zero => simp [record]
    | succ j =>
      obtain ⟨a, _, h2, h3⟩ := key j
      have f1 : Fires (record k (fun _ => some 1) (2 * j + 1)) (k (2 * j + 1)) := by
        rw [h3, k1, fires_some]; linarith
      have r2 : record k (fun _ => some 1) (2 * (j + 1)) = some 1 := record_fired f1
      rw [r2, k0, fires_some]; norm_num
  · obtain ⟨a, _, h2, h3⟩ := key j
    refine ⟨fun _ => ⟨j, rfl⟩, fun _ => ?_⟩
    rw [h3, k1, fires_some]; linarith

/-! ### The work of a start -/

/-- The most factorizations that the evaluation of one basis makes, repairs excluded: one normal
factorization, `20` later entries of the ladder of `21`, and one rank-revealing factorization. Those
that fail are counted, so the number also holds for a basis on which the whole ladder fails. -/
def evalMax : ℕ := 1 + 20 + 1

/-- One attempt: the factorizations `eval` that evaluate the new basis, and whether it is
accepted. -/
structure Attempt where
  /-- factorizations that evaluate the new basis, failed ones included -/
  eval : ℕ
  /-- the new basis is accepted -/
  accepted : Bool

/-- An attempt makes one factorization to select the columns, those that evaluate the new basis, and
after a rejection one that restores the old factors. -/
def Attempt.work (a : Attempt) : ℕ := 1 + a.eval + if a.accepted then 0 else 1

/-- The factorizations of a start, repairs excluded: those that evaluate the inherited basis, and
those of the attempts. -/
def startWork (e : ℕ) (as : List Attempt) : ℕ := e + (as.map Attempt.work).sum

/-- For any number of attempts at one start: at most `22`, and `24` more for each attempt. -/
theorem start_work_le {e : ℕ} {as : List Attempt} (he : e ≤ evalMax)
    (h : ∀ a ∈ as, a.eval ≤ evalMax) : startWork e as ≤ evalMax + (evalMax + 2) * as.length := by
  induction as with
  | nil => simpa [startWork] using he
  | cons a as ih =>
    have h1 := ih fun b hb => h b (by simp [hb])
    have h2 := h a (by simp)
    have h3 : a.work ≤ evalMax + 2 := by unfold Attempt.work; split_ifs <;> omega
    simp only [startWork, List.map_cons, List.sum_cons, List.length_cons] at h1 ⊢
    rw [Nat.mul_succ]; omega

/-- **The work of a start with at most one attempt** (`h1`, which is a rule and is not derived): at
most `46` factorizations, and at most `45` if no attempt is rejected; repairs excluded. This work
precedes the first protocol run, so it is not part of `DriftModel.protocol_bound`. -/
theorem start_work_one {e : ℕ} {as : List Attempt} (he : e ≤ evalMax)
    (h : ∀ a ∈ as, a.eval ≤ evalMax) (h1 : as.length ≤ 1) :
    startWork e as ≤ 46 ∧ ((∀ a ∈ as, a.accepted = true) → startWork e as ≤ 45) := by
  match as, h1 with
  | [], _ => simp only [startWork, evalMax] at he ⊢; simp; omega
  | [a], _ =>
    have h2 := h a (by simp)
    have e1 : startWork e [a] = e + (1 + a.eval + if a.accepted then 0 else 1) := by
      simp [startWork, Attempt.work]
    unfold evalMax at he h2
    rw [e1]
    refine ⟨by split_ifs <;> omega, fun h3 => ?_⟩
    rw [ite_eq_left (h3 a (by simp))]; omega

/-- Both numbers are reached in this count. Whether one start can use every ladder entry twice is
not claimed. -/
theorem start_work_attained : startWork evalMax [⟨evalMax, false⟩] = 46 ∧
    startWork evalMax [⟨evalMax, true⟩] = 45 := ⟨rfl, rfl⟩

end RebasisStart

end QpKernelProofs
