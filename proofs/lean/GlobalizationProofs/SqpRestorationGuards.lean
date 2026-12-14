import Mathlib

/-!
# SR-3, SR-4, SR-6: the restoration subsystem's guards — entry rule, stall window, hand-back

Code pinned at `m8-api-round` @ f651ed1f8.

## SR-3 — the entry rule (`restoration_entry_admissible`, `restoration.h:129-132`)

`entries < max_entries ∧ (entries == 0 ∨ steps_accepted > accepted_at_resume)`, applied at
`sqp_solver.cpp:7214-7222`; a refused request ends the solve (`kRestorationRefused`);
`accepted_at_resume` is marked at each resume (`sqp_solver.cpp:8481-8483`). In-house: KLV26 has
no entry budget; the statements certify the driver's own well-foundedness.
* `entries_le_max`: along any solve-run, the entry counter never exceeds `max_entries`
  (default 10, `sqp_options.h:544`) — at most 10 resumes per solve;
* `resume_count_le_max`: every prefix contains at most `max_entries` resumes (the
  `Finset.filter` form `SqpResume.eventually_of_count_le` and the capped run theorems consume);
* `accept_between_resumes`: between two consecutive resumes at least one accepted step occurs —
  the phase-switch graph is well-founded; "infinitely many resumes" is unreachable in any run,
  budget-free included (the formal content of review blocker 2, promoted to a theorem).
* Refusal terminal is a code fact (the refused branch returns the solve's terminal status;
  nothing transitions from it) — hypothesis G1 below, not a theorem.

## SR-4 — the stall window (`RestorationStallWindow::observe`, `restoration.h:65-78`)

Constants: `kRestorationStallFraction = 0.9` (`:42`), `kRestorationStallMinPasses = 5` (`:46`).
The deque keeps, as `samples_.front()`, the LATEST sample at or before `F − window` and at
least 5 passes back; the verdict is `¬(best ≤ 0.9 · front.best)`. With the running best
non-increasing (which `observe`'s running-min guarantees), that latest-reference verdict is
equivalent to the existential form transcribed here (`Stalled`): a later qualifying reference
has a smaller best, so the two forms imply each other (`0.9·b_latest ≤ 0.9·b_j < b_n` one way;
the latest reference is its own witness the other way).
* `stall_needs_passes`: a verdict needs a reference at least 5 passes back and `window`
  factorizations back — at least 6 observed passes in the run; no single pass, however
  expensive, can fire it alone (`no_stall_early`);
* `stall_monotone_window`: shrinking the window only adds verdicts (larger windows are strictly
  more patient) — monotone in the window length;
* `no_stall_of_decreasing`: a run whose best falls by at least 10% against every qualifying
  reference never stalls.
The 73 open slow/stall cells are EMPIRICAL (the register's), not Lean work.

## SR-6 — the failure-exit hand-back (I1; `sqp_solver.cpp:8740-8770` region)

A restoration FAILURE exit (not a certified kInfeasible, not stopped-in-recovery) keeps the
restored point only if it is no worse than the entry by the gate measures; otherwise the ENTRY
point is restored verbatim. So the exit hands back a point with `h ≤ h_entry` and the box held
(the objective may be worse — FL02: restoration "makes no demands on f" [held]; the no-worse
exit is hven's):
* `handback_no_worse`: by cases on the no-worse gate, the handed-back violation is `≤ h_entry`
  and box feasibility holds;
* `episodes_never_increase`: composed with SR-3's finiteness, every chain of restoration
  episodes is violation-non-increasing across each episode — the subsystem never raises the
  solve's incumbent violation.

## Code hypotheses

G1. Refusal terminal: the refused entry ends the solve (`kRestorationRefused`); no transition
    leaves that state (code fact, `sqp_solver.cpp:7214-7222` region).
G2. The counter model transcribes the bookkeeping: `entries` increments exactly at resumes,
    `steps_accepted` at accepted steps, `accepted_at_resume := steps_accepted` at each resume
    (`:8481-8483`); a resume requires `restoration_entry_admissible` at its entry.
G3. The stall model's `b` is `observe`'s running best (non-increasing by construction; a NaN
    never improves it — exact arithmetic here), `F` the cumulative factorization count
    (non-decreasing).
G4. The hand-back gate `gates_r.no_worse_than(entry_gates)` implies `h_r ≤ h_entry` and box
    feasibility at the restored point (the gate's measures include the l1 violation and the
    box; `sqp_solver.cpp:8745-8752`).
-/

namespace GlobalizationProofs

namespace SqpRestorationGuards

/-! ## SR-3: the entry rule -/

/-- `restoration_entry_admissible` (`restoration.h:129-132`). -/
def EntryAdmissible (entries maxEntries accepted acceptedAtResume : ℕ) : Prop :=
  entries < maxEntries ∧ (entries = 0 ∨ acceptedAtResume < accepted)

/-- The driver's bookkeeping state (code hypothesis G2). -/
structure Book where
  entries : ℕ
  accepted : ℕ
  acceptedAtResume : ℕ

/-- One main-loop event, as the counters see it: a resume (admissible, counts an entry, marks
the accepted count), an accepted step, or anything else. -/
inductive Ev : Book → Book → Prop
  | resume (b : Book) (maxE : ℕ)
      (h : EntryAdmissible b.entries maxE b.accepted b.acceptedAtResume) :
      Ev b ⟨b.entries + 1, b.accepted, b.accepted⟩
  | accept (b : Book) : Ev b ⟨b.entries, b.accepted + 1, b.acceptedAtResume⟩
  | other (b : Book) : Ev b b

/-- A run of events against one cap: every resume admissible against `maxE`. -/
def IsSolveRun (maxE : ℕ) (seq : ℕ → Book) : Prop :=
  ∀ k, (seq (k + 1) = ⟨(seq k).entries + 1, (seq k).accepted, (seq k).accepted⟩ ∧
          EntryAdmissible (seq k).entries maxE (seq k).accepted (seq k).acceptedAtResume) ∨
       (seq (k + 1) = ⟨(seq k).entries, (seq k).accepted + 1, (seq k).acceptedAtResume⟩) ∨
       (seq (k + 1) = seq k)

/-- **SR-3(a): the counter never exceeds the cap** — at most `maxE` (default 10,
`sqp_options.h:544`) resumes in any solve-run from a zero counter. -/
theorem entries_le_max {maxE : ℕ} {seq : ℕ → Book} (hrun : IsSolveRun maxE seq)
    (h0 : (seq 0).entries = 0) : ∀ k, (seq k).entries ≤ maxE := by
  intro k
  induction k with
  | zero => omega
  | succ n ih =>
    rcases hrun n with ⟨he, hadm⟩ | he | he <;> rw [he]
    · exact hadm.1
    · exact ih
    · exact ih

/-- The entry counter counts the resumes exactly, so every prefix holds at most `maxE` resume
events — the `Finset`-count shape `SqpResume.eventually_of_count_le` and the capped run
theorems consume. (Stated through the counter: a resume at `k` means the counter strictly
increased, and the counter is monotone and bounded by `maxE`.) -/
theorem resume_count_le_max {maxE : ℕ} {seq : ℕ → Book} (hrun : IsSolveRun maxE seq)
    (h0 : (seq 0).entries = 0) {R : ℕ → Prop}
    (hR : ∀ k, R k ↔ (seq (k + 1)).entries = (seq k).entries + 1) [DecidablePred R] :
    ∀ n, ((Finset.range n).filter R).card ≤ maxE := by
  -- the counter is non-decreasing and rises exactly at resume indices
  have hmono : ∀ k, (seq k).entries ≤ (seq (k + 1)).entries := by
    intro k
    rcases hrun k with ⟨he, _⟩ | he | he <;> rw [he]
    exact Nat.le_succ _
  have hcount : ∀ n, (seq 0).entries + ((Finset.range n).filter R).card ≤ (seq n).entries := by
    intro n
    induction n with
    | zero => simp
    | succ m ih =>
      rw [Finset.range_add_one, Finset.filter_insert]
      by_cases hRm : R m
      · rw [ite_eq_left_of_eq_true _ _ (by simpa using hRm),
          Finset.card_insert_of_notMem (by simp)]
        have hstep := (hR m).mp hRm
        have := hmono m
        omega
      · rw [ite_eq_right_of_eq_false _ _ (by simpa using hRm)]
        exact le_trans ih (hmono m)
  intro n
  have h1 := hcount n
  have h2 := entries_le_max hrun h0 n
  omega

/-- **SR-3(b): an accepted step between consecutive resumes.** If resumes happen at `k₁ < k₂`
(both admissible transitions) with the counter positive at `k₂` (every resume after the first),
then some step strictly between them was accepted: the accepted count at `k₂` exceeds the mark
the `k₁` resume stored. The phase-switch graph is well-founded. -/
theorem accept_between_resumes {maxE : ℕ} {seq : ℕ → Book}
    {k₁ k₂ : ℕ} (hlt : k₁ < k₂)
    (hres₁ : seq (k₁ + 1) = ⟨(seq k₁).entries + 1, (seq k₁).accepted, (seq k₁).accepted⟩)
    (hnores : ∀ j, k₁ < j → j < k₂ →
      (seq (j + 1)).acceptedAtResume = (seq j).acceptedAtResume)
    (hadm₂ : EntryAdmissible (seq k₂).entries maxE (seq k₂).accepted (seq k₂).acceptedAtResume)
    (hpos : (seq k₂).entries ≠ 0) :
    (seq k₁).accepted < (seq k₂).accepted := by
  -- the mark the k₁ resume stored survives, unchanged, to k₂
  have hconst : ∀ j, k₁ + 1 ≤ j → j ≤ k₂ → (seq j).acceptedAtResume = (seq k₁).accepted := by
    intro j hj1 hj2
    induction j with
    | zero => omega
    | succ m ihm =>
      rcases Nat.lt_or_ge (k₁ + 1) (m + 1) with hgt | hle
      · rw [hnores m (by omega) (by omega), ihm (by omega) (by omega)]
      · have hm : m = k₁ := by omega
        subst hm
        rw [hres₁]
  have hmark := hconst k₂ (by omega) le_rfl
  rcases hadm₂.2 with h | h
  · exact absurd h hpos
  · rw [hmark] at h
    exact h

/-! ## SR-4: the stall window -/

/-- The stall verdict (`observe`, `restoration.h:65-78`), existential form (equivalent to the
deque's latest-reference form when `b` is non-increasing — module header): at pass `n` with
window `W`, some reference pass `j` lies at least 5 passes and `W` factorizations back and the
best has NOT fallen to 90% of its value. `F` is cumulative factorizations, `b` the running
best. -/
def Stalled (F : ℕ → ℤ) (b : ℕ → ℝ) (W : ℤ) (n : ℕ) : Prop :=
  ∃ j, F j ≤ F n - W ∧ j + 5 ≤ n ∧ (9 / 10 : ℝ) * b j < b n

/-- **SR-4(a): a verdict rests on at least 6 passes** — the reference lies ≥ 5 passes back
(indices `j` and `n` with `j + 5 ≤ n` span 6 observations) and ≥ `W` factorizations back. -/
theorem stall_needs_passes {F : ℕ → ℤ} {b : ℕ → ℝ} {W : ℤ} {n : ℕ}
    (h : Stalled F b W n) : 5 ≤ n ∧ ∃ j, j + 5 ≤ n ∧ F j ≤ F n - W := by
  obtain ⟨j, hF, hj, _⟩ := h
  exact ⟨by omega, j, hj, hF⟩

/-- No verdict on fewer than 6 passes: a single pass costing more than the window cannot fire
the stall alone. -/
theorem no_stall_early {F : ℕ → ℤ} {b : ℕ → ℝ} {W : ℤ} {n : ℕ} (h : n < 5) :
    ¬ Stalled F b W n := by
  rintro ⟨j, _, hj, _⟩
  omega

/-- **SR-4(b): monotone in the window length** — shrinking the window only adds verdicts;
equivalently, a larger window is more patient: `Stalled W → Stalled W'` for `W' ≤ W`. -/
theorem stall_monotone_window {F : ℕ → ℤ} {b : ℕ → ℝ} {W W' : ℤ} (hW : W' ≤ W) {n : ℕ}
    (h : Stalled F b W n) : Stalled F b W' n := by
  obtain ⟨j, hF, hj, hb⟩ := h
  exact ⟨j, by omega, hj, hb⟩

/-- **SR-4(c): sufficient progress never stalls** — a run whose best falls by at least 10%
against every qualifying reference has no stall verdict at any pass. -/
theorem no_stall_of_decreasing {F : ℕ → ℤ} {b : ℕ → ℝ} {W : ℤ}
    (hprog : ∀ j n, F j ≤ F n - W → j + 5 ≤ n → b n ≤ (9 / 10 : ℝ) * b j) :
    ∀ n, ¬ Stalled F b W n := by
  rintro n ⟨j, hF, hj, hb⟩
  exact absurd (hprog j n hF hj) (not_le.mpr hb)

/-! ## SR-6: the failure-exit hand-back -/

/-- **The hand-back is never worse than the entry.** The failure exit keeps the restored point
iff the no-worse gate passes (G4: then `h_r ≤ h_entry` and the box holds); otherwise it
restores the entry point verbatim (`sqp_solver.cpp:8745-8752`). Either way the handed-back
point's violation is at most the entry's and the box holds at it. -/
theorem handback_no_worse {X : Type} (h : X → ℝ) (inBox : X → Prop) (noWorse : Prop)
    [Decidable noWorse] (xEntry xR : X)
    (hgate : noWorse → h xR ≤ h xEntry ∧ inBox xR) (hentry : inBox xEntry) :
    h (if noWorse then xR else xEntry) ≤ h xEntry ∧
      inBox (if noWorse then xR else xEntry) := by
  by_cases hnw : noWorse
  · rw [ite_eq_left_of_eq_true _ _ (by simpa using hnw)]
    exact hgate hnw
  · rw [ite_eq_right_of_eq_false _ _ (by simpa using hnw)]
    exact ⟨le_rfl, hentry⟩

/-- **Composition with SR-3**: a back-to-back chain of restoration episodes (each entered where
the previous exited), each handing back a point no more violated than its own entry, never
raises the incumbent violation above the FIRST entry's — the subsystem as a whole never
increases the solve's incumbent violation (the objective may be worse; deliberately
unconstrained, FL02). SR-3 bounds the chain's length at `max_entries`. -/
theorem episodes_never_increase {X : Type} (h : X → ℝ) (entry exit : ℕ → X)
    (hep : ∀ k, h (exit k) ≤ h (entry k)) (hchain : ∀ k, entry (k + 1) = exit k) :
    ∀ n, h (exit n) ≤ h (entry 0) := by
  intro n
  induction n with
  | zero => exact hep 0
  | succ m ih =>
    calc h (exit (m + 1)) ≤ h (entry (m + 1)) := hep (m + 1)
      _ = h (exit m) := by rw [hchain m]
      _ ≤ h (entry 0) := ih

end SqpRestorationGuards

end GlobalizationProofs
