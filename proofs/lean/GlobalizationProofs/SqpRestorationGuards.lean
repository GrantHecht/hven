import Mathlib

/-!
# SR-3, SR-4, SR-6: the restoration subsystem's guards — entry rule, stall window, hand-back

Code pinned at `m8-api-round` @ f651ed1f8.

## SR-3 — the entry rule (`restoration_entry_admissible`, `restoration.h:129-132`)

`entries < max_entries ∧ (entries == 0 ∨ steps_accepted > accepted_at_resume)`, applied at
`sqp_solver.cpp:7214-7222`; a refused request ends the solve (`kRestorationRefused`). In-house:
KLV26 has no entry budget; the statements certify the driver's own well-foundedness.
**What the model's `resume` event is**: a SUCCESSFUL RESTORATION EPISODE — an admitted entry
that resumes. In C++ the two bookkeeping writes are split: `entries` increments at each ADMITTED
entry (`sqp_solver.cpp:7262-7270`), while `accepted_at_resume` is written only on a successful
resume (`:8479-8483`); a failed terminal entry increments the counter and never resumes. So the
entry counter does NOT count resumes exactly — it bounds them: `resumes ≤ entries ≤ max_entries`,
which is all the convergence use consumes.
* `entries_le_max`: along any solve-run, the entry counter never exceeds `max_entries`
  (default 10, `sqp_options.h:544`) — at most 10 successful episodes per solve;
* `resume_count_le_max`: every prefix contains at most `max_entries` successful episodes (the
  `Finset.filter` form `SqpResume.eventually_of_count_le` and the capped run theorems consume);
* `accept_between_resumes`: between two consecutive successful episodes at least one accepted
  step occurs — the phase-switch graph is well-founded; "infinitely many resumes" is
  unreachable in any run, budget-free included (the formal content of review blocker 2,
  promoted to a theorem).
* Refusal terminal is a code fact (the refused branch returns the solve's terminal status;
  nothing transitions from it) — hypothesis G1 below, not a theorem.

## SR-4 — the stall window (`RestorationStallWindow::observe`, `restoration.h:65-78`)

Constants: `kRestorationStallFraction = 0.9` (`:42`), `kRestorationStallMinPasses = 5` (`:46`).
The deque keeps, as `samples_.front()`, the LATEST sample at or before `F − window` and at
least 5 passes back; the verdict is `¬(best ≤ 0.9 · front.best)`. The latest-reference verdict
is transcribed as `LatestStalled`, the existential form as `Stalled`, and their equivalence is
PROVED under the running best's monotonicity (`latestStalled_iff_stalled`, hypothesis = G3,
which `observe`'s running-min supplies): a later qualifying reference has a smaller best, so
`0.9·b_latest ≤ 0.9·b_j < b_n` one way; the latest reference is its own witness the other way.
* `stall_needs_passes`: a verdict needs a reference at least 5 passes back and `window`
  factorizations back — at least 6 observed passes in the run; no single pass, however
  expensive, can fire it alone (`no_stall_early`);
* `stall_monotone_window`: shrinking the window only adds verdicts (larger windows are strictly
  more patient) — monotone in the window length;
* `no_stall_of_decreasing`: a run whose best falls by at least 10% against every qualifying
  reference never stalls.
The 73 open slow/stall cells are EMPIRICAL (the register's), not Lean work.

## SR-6 — the failure-exit hand-back (I1; `sqp_solver.cpp:8734-8756` region)

A restoration FAILURE exit keeps the restored point only if it passes
`FeasibilityGates::no_worse_than(entry_gates)`; otherwise the ENTRY point is restored verbatim.
(A certified kInfeasible keeps the restored point ungated; a stopped-in-recovery exit returns
the ENTRY point via `return_entry_point()` — see G4.) **What the gate compares** (`sqp_solver_impl.h:623-646`): the
ENGINE-UNIT ∞-NORM convergence measure (`kkt.feasibility`, the inf-norm over rows and box) and,
on a scaled solve, the caller-unit ∞-norm — each active measure at most the entry's. **It does
NOT compare the funnel's row-l1 measure h**, so the exit does NOT guarantee `h_r ≤ h_entry`:
`no_worse_gate_not_l1` — entry rows `(1, 0)`, restored `(0.6, 0.6)` pass the gate (∞-norm
1 → 0.6) while the l1 measure RISES (1 → 1.2). This is a REGISTERED CODE FINDING (v0.2.1):
either the gate gains the l1 funnel measure or the `h`-nonincrease claim is dropped.
* `handback_no_worse`: by cases on the no-worse gate, the handed-back point is no worse than
  the entry IN EACH ACTIVE GATE MEASURE (engine ∞-norm; caller ∞-norm under its guard);
* `episodes_never_increase`: a GENERIC composition LEMMA, not a run property — a chain of
  episodes each no-worse in a GIVEN measure, each entered exactly where the previous exited,
  never raises that measure above the first entry's. The shipped run does not have that
  back-to-back shape: failure exits are TERMINAL (the failed-QP finishes at
  `sqp_solver.cpp:11360-11363` region), and accepted steps lie between successful episodes, so
  the chaining hypothesis is a model idealization. Instantiable at each gate component; NOT at
  the funnel's l1 h, which the gate does not control.

## Code hypotheses

G1. Refusal terminal: the refused entry ends the solve (`kRestorationRefused`); no transition
    leaves that state (code fact, `sqp_solver.cpp:7214-7222` region).
G2. The counter model transcribes the bookkeeping: `entries` increments at admitted entries
    (`:7262-7270`), `steps_accepted` at accepted steps, `accepted_at_resume := steps_accepted`
    at each successful resume (`:8479-8483`); the model's `resume` event is the successful
    episode (entry + resume fused), so model resumes ≤ code entries; a resume requires
    `restoration_entry_admissible` at its entry.
G3. The stall model's `b` is `observe`'s running best (non-increasing by construction; a NaN
    never improves it — exact arithmetic here), `F` the cumulative factorization count
    (non-decreasing).
G4. The hand-back transcription: the ordinary failure exit keeps the restored point iff
    `gates_r.no_worse_than(entry_gates)` (`sqp_solver.cpp:8745-8756`), whose components are the
    engine-unit and (under `caller_guard`) caller-unit ∞-norm measures
    (`sqp_solver_impl.h:640-642`). Two exits bypass the gate and are OUTSIDE
    `handback_no_worse`'s scope (review correction): a CERTIFIED kInfeasible keeps the restored
    point ungated (`sqp_solver.cpp:8745` — it is where the certificate was taken); a
    STOPPED-IN-RECOVERY exit does NOT keep it — it is excluded from the gate (`:8746`) and then
    `return_entry_point()` (`:8762-8763`, defined `:8337-8350`) reinstalls the entry iterate
    and multipliers ("returned the point before feasibility restoration", `:8781-8784`).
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

/-- One main-loop event, as the counters see it: a SUCCESSFUL RESTORATION EPISODE (an admitted
entry that resumes — counts an entry, marks the accepted count; in C++ the two writes are
split, `:7262-7270` and `:8479-8483`, and a failed terminal entry performs only the first),
an accepted step, or anything else. -/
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
`sqp_options.h:544`) successful restoration episodes in any solve-run from a zero counter.
(In C++ `resumes ≤ entries`, so the cap on the model's fused event bounds the code's resumes.) -/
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

/-- In the MODEL the counter counts the successful episodes exactly, so every prefix holds at
most `maxE` of them — the `Finset`-count shape `SqpResume.eventually_of_count_le` and the
capped run theorems consume. (In C++ the counter counts admitted ENTRIES, of which successful
resumes are a subset: `resumes ≤ entries ≤ maxE` is the inherited bound. Stated through the
counter: an episode at `k` means the counter strictly increased, and the counter is monotone
and bounded by `maxE`.) -/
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

/-- **SR-3(b): an accepted step between consecutive successful episodes.** If episodes happen
at `k₁ < k₂` (both admissible transitions) with the counter positive at `k₂` (every one after
the first),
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
deque's latest-reference form `LatestStalled` when `b` is non-increasing —
`latestStalled_iff_stalled`): at pass `n` with window `W`, some reference pass `j` lies at
least 5 passes and `W` factorizations back and the best has NOT fallen to 90% of its value.
`F` is cumulative factorizations, `b` the running best. -/
def Stalled (F : ℕ → ℤ) (b : ℕ → ℝ) (W : ℤ) (n : ℕ) : Prop :=
  ∃ j, F j ≤ F n - W ∧ j + 5 ≤ n ∧ (9 / 10 : ℝ) * b j < b n

/-- The deque's LATEST-REFERENCE verdict, as `observe` computes it (`restoration.h:65-78`):
`samples_.front()` is the latest qualifying pass (at least 5 passes and `W` factorizations
back), and the verdict compares the current best against IT alone. -/
def LatestStalled (F : ℕ → ℤ) (b : ℕ → ℝ) (W : ℤ) (n : ℕ) : Prop :=
  ∃ j, (F j ≤ F n - W ∧ j + 5 ≤ n) ∧ (∀ i, F i ≤ F n - W → i + 5 ≤ n → i ≤ j) ∧
    (9 / 10 : ℝ) * b j < b n

/-- **The latest-reference and existential verdicts agree under G3** (the running best
non-increasing, which `observe`'s running-min supplies): the concrete deque selection is
exactly `Stalled`. Forward: the latest reference is its own existential witness. Backward: the
latest qualifying reference `m` dominates any witness `j` (`j ≤ m`, so `b m ≤ b j`, so
`0.9·b m ≤ 0.9·b j < b n`). -/
theorem latestStalled_iff_stalled {F : ℕ → ℤ} {b : ℕ → ℝ} {W : ℤ} {n : ℕ}
    (hb : ∀ i j, i ≤ j → b j ≤ b i) :
    LatestStalled F b W n ↔ Stalled F b W n := by
  classical
  constructor
  · rintro ⟨j, ⟨hF, hj⟩, -, hlt⟩
    exact ⟨j, hF, hj, hlt⟩
  · rintro ⟨j, hF, hj, hlt⟩
    set S := (Finset.range (n + 1)).filter (fun i => F i ≤ F n - W ∧ i + 5 ≤ n) with hS
    have hjS : j ∈ S := by
      simp only [hS, Finset.mem_filter, Finset.mem_range]
      exact ⟨by omega, hF, hj⟩
    have hne : S.Nonempty := ⟨j, hjS⟩
    have hmQ := Finset.mem_filter.mp (S.max'_mem hne)
    refine ⟨S.max' hne, hmQ.2, ?_, ?_⟩
    · intro i hFi hin
      refine Finset.le_max' S i ?_
      simp only [hS, Finset.mem_filter, Finset.mem_range]
      exact ⟨by omega, hFi, hin⟩
    · have hjm : j ≤ S.max' hne := Finset.le_max' S j hjS
      have hble : b (S.max' hne) ≤ b j := hb j (S.max' hne) hjm
      calc (9 / 10 : ℝ) * b (S.max' hne) ≤ (9 / 10) * b j :=
            mul_le_mul_of_nonneg_left hble (by norm_num)
        _ < b n := hlt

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

/-- `FeasibilityGates::no_worse_than` (`sqp_solver_impl.h:640-642`): each ACTIVE gate measure —
the engine-unit ∞-norm `kkt.feasibility` always, the caller-unit ∞-norm when `caller_guard`
is set (a row- or column-scaled solve) — at most the entry's. The funnel's row-l1 measure is
NOT among the compared measures. -/
def NoWorse (engR engE calR calE : ℝ) (callerGuard : Prop) : Prop :=
  engR ≤ engE ∧ (callerGuard → calR ≤ calE)

/-- **The hand-back is no worse than the entry IN THE GATE'S OWN MEASURES** (G4). The ordinary
failure exit keeps the restored point iff `no_worse_than` passes; otherwise it restores the
entry point verbatim (`sqp_solver.cpp:8745-8756`). Either way the handed-back point's
engine-unit ∞-norm measure is at most the entry's, and so is the caller-unit measure when its
guard is active. Outside this scope: a certified kInfeasible keeps the restored point ungated;
a stopped-in-recovery exit returns the ENTRY point via `return_entry_point()` (G4). NO
conclusion about the funnel's row-l1 h is drawn — the gate does not read it
(`no_worse_gate_not_l1`). -/
theorem handback_no_worse {X : Type} (eng cal : X → ℝ) (callerGuard : Prop) (xEntry xR : X)
    [Decidable (NoWorse (eng xR) (eng xEntry) (cal xR) (cal xEntry) callerGuard)] :
    eng (if NoWorse (eng xR) (eng xEntry) (cal xR) (cal xEntry) callerGuard then xR
         else xEntry) ≤ eng xEntry ∧
      (callerGuard →
        cal (if NoWorse (eng xR) (eng xEntry) (cal xR) (cal xEntry) callerGuard then xR
             else xEntry) ≤ cal xEntry) := by
  by_cases hnw : NoWorse (eng xR) (eng xEntry) (cal xR) (cal xEntry) callerGuard
  · rw [if_pos hnw]
    exact ⟨hnw.1, hnw.2⟩
  · rw [if_neg hnw]
    exact ⟨le_rfl, fun _ => le_rfl⟩

/-- **The gate does not control the funnel measure — the registered code finding (v0.2.1).**
Two rows, no caller gate: entry residuals `(1, 0)`, restored `(0.6, 0.6)`. The ∞-norm falls
(`1 → 0.6`), so `no_worse_than` passes and the restored point is KEPT — while the row-l1
funnel measure RISES (`1 → 1.2`). Hence the exit does not guarantee `h_r ≤ h_entry`; either
the gate gains the l1 measure or that claim is dropped. -/
theorem no_worse_gate_not_l1 :
    max (6 / 10 : ℝ) (6 / 10) ≤ max 1 0 ∧ ¬ ((6 / 10 : ℝ) + 6 / 10 ≤ 1 + 0) := by
  constructor
  · rw [max_self, max_eq_left (by norm_num : (0 : ℝ) ≤ 1)]
    norm_num
  · norm_num

/-- **Composition, per measure — a GENERIC LEMMA, not a run property**: a back-to-back chain of
episodes (each entered exactly where the previous exited), each handing back a point no worse
than its own entry IN A GIVEN measure, never raises that measure above the FIRST entry's. The
shipped run does not have this shape — failure exits are terminal
(`sqp_solver.cpp:11360-11363` region) and accepted steps lie between successful episodes — so
the chaining hypothesis is a model idealization, not a transcription. Instantiable at each gate
component (`handback_no_worse`: the engine ∞-norm, and the caller measure under its guard) —
NOT at the funnel's row-l1 h, which the gate does not control (`no_worse_gate_not_l1`). The
objective may be worse (deliberately unconstrained, FL02). SR-3 bounds the chain's length at
`max_entries`. -/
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
