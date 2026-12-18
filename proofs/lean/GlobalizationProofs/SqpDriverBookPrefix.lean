import GlobalizationProofs.SqpDriverRollback

/-!
# The SQP driver transition model, P2-B on finite prefixes (pin f6d11276a)

Status: **P2. REVIEWED 2026-12-16 (GlobalizationProofs/README.md, SQP driver P2 sign-off)**. Code pin `f6d11276a` (v0.2.1 release candidate; re-pinned from `ef0cc6796` (tag `v0.2.0`) on 2026-12-17, `contracts/README.md` correction 35).

**Correction 24 (notes §7 item 17; `contracts/README.md` correction 24): `IsLeafRun` is
unsatisfiable in the model.** An infinite run of continuing majors cannot exist: `iter` (the
budget clock, S:10173) rises by one at every continuing major (`cont_iter`); every continuing leaf
except `ROLLBACK/MEASURE` passed the exit test, so `iter < maxIter` held at its start
(`cont_budget`); and a `ROLLBACK/MEASURE` disarms the snapshot it needs, so two never follow each
other. `cont_run_length_le` gives the explicit bound (a run of continuing majors from a state with
clock `iter₀` has at most `maxIter - iter₀ + 1` majors), and `isLeafRun_impossible` is its
corollary. LOGICAL COUNTERMODEL class (PROCESS rule 4): it is a statement about the model's
hypothesis, and the code agrees (a solve ends by `eff_max_iter`).

**Correction 26 (lead ruling, 2026-12-16; notes §7 item 19): the infinite-run P2-B statements are
RETIRED.** `book_isSolveRun`, `resume_count_le_max_model` and
`accept_between_resumes_model` took `IsLeafRun` as a hypothesis, so they were true but vacuous,
and a true but vacuous theorem in the axiom list reads as evidence it is not. They are deleted.
The APPROVED P2-B run statements are the PREFIX forms below, over a run of `n` continuing majors
(`∀ k < n, Major …`): `book_isSolveRun_prefix` (the run's book, held constant after `n`, is a
`SqpRestorationGuards.IsSolveRun`), `resume_count_le_max_prefix`,
`accept_between_resumes_prefix`. The rule-5 witness (`SqpDriverP2Model`) satisfies the first
two (`p2_book_prefix`); the third is applied by `p2_accept_between` to the resumes at majors 2 and
4 of a five-major run with a commit in between. `IsLeafRun` moved here from
`SqpDriver.lean` §16, unchanged; its only use is `isLeafRun_impossible`.

MODEL statements. Tolerance gaps (PROCESS rule 7): ℝ width (FP-11), ℝ `h` (FP-9), NaN fails every
comparison (FP-15); `FunnelStrategy` only; production build only.
-/

namespace GlobalizationProofs

namespace SqpDriver

noncomputable section

open Classical

variable {σ : Sig} {cfg : Cfg} {O : Oracles σ} {s : DState σ} {a : Ans σ}

/-! ## 1. The budget clock -/

theorem preludeState_iter : (preludeState cfg s a).iter = s.iter := by
  have hs : (seedState cfg s).iter = s.iter := by
    unfold seedState; split_ifs <;> (try split) <;> rfl
  have hw : (watchState cfg a.resid (seedState cfg s)).iter = (seedState cfg s).iter := by
    unfold watchState; split
    · rfl
    · dsimp only; split_ifs <;> rfl
  unfold preludeState; dsimp only; split <;> exact hw.trans hs

theorem dispS_iter : (dispS cfg s a).iter = s.iter := by
  have hb : (buildState (preludeState cfg s a) a).iter = (preludeState cfg s a).iter := by
    unfold buildState; dsimp only; split <;> split_ifs <;> rfl
  exact hb.trans preludeState_iter

theorem takeRung_iter (r : Rung) (q : QpOut σ) (e : Option σ.Eqb) (X : DState σ) :
    (takeRung cfg r q e X).iter = X.iter := by
  unfold takeRung; dsimp only; cases r <;> cases e <;> simp

set_option linter.unusedTactic false in
theorem restoStep_iter {q : DState σ} {o₁ o₂ : SubOut σ} :
    (restoStep cfg q o₁ o₂).st.iter = q.iter := by
  by_cases h : RefuseEntry cfg q false ∨ RefuseBudget cfg q
  · rw [restoStep_refuse h]; rfl
  · rw [not_or] at h
    obtain ⟨q', o, x, hq, he⟩ := restoStep_admitted (o₁ := o₁) (o₂ := o₂) h.1 h.2
    rcases hq with ⟨rfl, -⟩ | ⟨rfl, -⟩ <;>
    rcases he with ⟨-, -, he⟩ | he <;> rw [he] <;>
    simp [RestoResult.st, resumeState, exitState, admitState] <;> split <;>
    (try split_ifs) <;> rfl

theorem resto_iter {q s' : DState σ} {cand : Option (Vec σ.n)} {res : RestoResult σ}
    {arm : FinishArm} (hR : Resto cfg O q cand res) (he : restoOutcome a arm res = .cont s') :
    s'.iter = q.iter + 1 := by
  obtain ⟨q', rfl, rfl⟩ := restoOutcome_cont he
  obtain ⟨o₁, o₂, hres, -⟩ := hR
  have := restoStep_iter (cfg := cfg) (q := q) (o₁ := o₁) (o₂ := o₂)
  rw [hres] at this
  show q'.iter + 1 = _
  rw [← this]; rfl

/-- **The budget clock rises at every continuing major** (S:12150, the loop increment; the
commit's increment S:12240-12401). MODEL statement. -/
theorem cont_iter {c : Leaf} {s' : DState σ} (h : Major cfg O c s (.cont s')) :
    s'.iter = s.iter + 1 := by
  generalize ho : Outcome.cont s' = o at h
  cases h with
  | rollbackMeasure _ a r b => cases ho; rfl
  | rollbackSubproblem _ a r b =>
    cases ho
    exact congrArg (· + 1) (dispS_iter (cfg := cfg) (s := s) (a := a))
  | ladderRung _ a r =>
    cases ho
    show (takeRung cfg r a.qs a.eqbRung _).iter + 1 = _
    rw [takeRung_iter]; exact congrArg (· + 1) (dispS_iter (cfg := cfg) (a := a))
  | ladderRestoration _ a res _ _ _ _ _ _ _ hR =>
    rw [resto_iter hR ho.symm, dispS_iter]
  | failureStep _ a v sfx =>
    dsimp only at ho
    split at ho
    · cases ho
    · cases ho
      show (dispS cfg s a).iter + 1 = _
      rw [dispS_iter]
  | routedRestoration _ a nr res _ _ _ _ _ _ hR =>
    rw [resto_iter hR ho.symm]
    exact congrArg (· + 1) (dispS_iter (cfg := cfg) (a := a))
  | routedRung _ a r =>
    cases ho
    show (takeRung cfg r a.qs a.eqbRung _).iter + 1 = _
    rw [takeRung_iter]; exact congrArg (· + 1) (dispS_iter (cfg := cfg) (a := a))
  | eqbHandoffZero _ a =>
    cases ho; exact congrArg (· + 1) (dispS_iter (cfg := cfg) (a := a))
  | rejectShrink _ a =>
    cases ho; exact congrArg (· + 1) (dispS_iter (cfg := cfg) (a := a))
  | floorRestoration _ a res _ _ _ _ _ hR =>
    rw [resto_iter hR ho.symm]
    exact congrArg (· + 1) (dispS_iter (cfg := cfg) (a := a))
  | restoreVerdict _ a why res _ _ _ _ hR =>
    rw [resto_iter hR ho.symm]
    exact congrArg (· + 1) (dispS_iter (cfg := cfg) (a := a))
  | accept _ a xC sfx =>
    split at ho
    · cases ho
    · cases ho
      show (dispS cfg s a).iter + 1 = _
      rw [dispS_iter]
  | _ => cases ho

/-- `Ptest` at the post-prelude state bounds the major-start clock. -/
theorem iter_lt_of_ptest (h : Ptest cfg (preludeState cfg s a) a) : s.iter < cfg.maxIter := by
  have h2 := h.2
  have hp : (preludeState cfg s a).spentResto = s.spentResto := preludeState_frame.spent
  by_contra hn
  exact h2 (Or.inr (Or.inr (Or.inr (by
    show cfg.maxIter ≤ (preludeState cfg s a).iter + (preludeState cfg s a).spentResto
    rw [preludeState_iter, hp]; omega))))

/-- **Every continuing major but `ROLLBACK/MEASURE` started under the budget** (the exit test,
S:10171-10173); a `ROLLBACK/MEASURE` consumes an armed snapshot and disarms it (S:9588). MODEL
statement. -/
theorem cont_budget {c : Leaf} {s' : DState σ} (h : Major cfg O c s (.cont s')) :
    (s.rollback.isSome = true ∧ s'.rollback = none) ∨ s.iter < cfg.maxIter := by
  generalize ho : Outcome.cont s' = o at h
  cases h with
  | rollbackMeasure _ a r b _ _ hr =>
    cases ho; exact Or.inl ⟨by rw [hr]; rfl, rfl⟩
  | rollbackSubproblem _ a r b _ hP => exact Or.inr (iter_lt_of_ptest hP)
  | ladderRung _ a r _ hP => exact Or.inr (iter_lt_of_ptest hP.1)
  | ladderRestoration _ a res _ hP => exact Or.inr (iter_lt_of_ptest hP.1)
  | failureStep _ a v sfx _ hP => exact Or.inr (iter_lt_of_ptest hP.1.1)
  | routedRestoration _ a nr res _ hP => exact Or.inr (iter_lt_of_ptest hP.1.1.1)
  | routedRung _ a r _ hP => exact Or.inr (iter_lt_of_ptest hP.1.1.1)
  | eqbHandoffZero _ a _ hP => exact Or.inr (iter_lt_of_ptest hP.1.1)
  | rejectShrink _ a _ hP => exact Or.inr (iter_lt_of_ptest hP.1.1.1)
  | floorRestoration _ a res _ hP => exact Or.inr (iter_lt_of_ptest hP.1.1.1)
  | restoreVerdict _ a why res _ hP => exact Or.inr (iter_lt_of_ptest hP.1.1.1)
  | accept _ a xC sfx _ hP => exact Or.inr (iter_lt_of_ptest hP.1.1.1)
  | _ => cases ho

/-- **The explicit bound on a run of continuing majors** (correction 24). A run of `n` continuing
majors from `seq 0` has `n ≤ maxIter - (seq 0).iter + 1` (truncated subtraction); from an initial
state (`Init`: `iter = 0`) that is at most `maxIter + 1` continuing majors. The count: `iter`
rises by one at EVERY continuing major, `ROLLBACK/MEASURE` included (`cont_iter`; the model writes
the loop increment on it too, S:12150); every continuing leaf but `ROLLBACK/MEASURE` needs
`iter < maxIter` at its start (`cont_budget`, the exit test S:10171-10173); a `ROLLBACK/MEASURE`
skips the exit test but needs an armed snapshot and disarms it (S:9588), so once the clock reaches
`maxIter` at most one more continuing major runs, and it is a `ROLLBACK/MEASURE`. The bound reads
only `iter`; the exit test also counts `spentResto` (S:10173), so it is not sharp when
restoration has spent budget. MODEL statement. -/
theorem cont_run_length_le {cfg : Cfg} {O : Oracles σ} {seq : ℕ → DState σ}
    {leaf : ℕ → Leaf} {n : ℕ}
    (hrun : ∀ k < n, Major cfg O (leaf k) (seq k) (.cont (seq (k + 1)))) :
    n ≤ cfg.maxIter - (seq 0).iter + 1 := by
  have hk : ∀ k ≤ n, (seq 0).iter + k = (seq k).iter := by
    intro k hk
    induction k with
    | zero => rfl
    | succ k ih => rw [cont_iter (hrun k (by omega)), ← ih (by omega)]; omega
  by_contra hn
  set j := cfg.maxIter - (seq 0).iter
  rcases cont_budget (hrun j (by omega)) with ⟨-, hnone⟩ | hlt
  · rcases cont_budget (hrun (j + 1) (by omega)) with ⟨hs, -⟩ | hlt
    · rw [hnone] at hs; cases hs
    · have := hk (j + 1) (by omega); omega
  · have := hk j (by omega); omega

/-- An infinite run of continuing majors, with the leaf of each. Its only use is
`isLeafRun_impossible`, which shows no such run exists (correction 24); the P2-B statements that
took it as a hypothesis are retired (correction 26). Moved here from `SqpDriver.lean` §16,
unchanged. -/
def IsLeafRun (cfg : Cfg) (O : Oracles σ) (seq : ℕ → DState σ) (leaf : ℕ → Leaf) : Prop :=
  ∀ k, Major cfg O (leaf k) (seq k) (.cont (seq (k + 1)))

/-- **Correction 24: no solve has infinitely many continuing majors.** Under the model, `iter`
rises at every continuing major and `maxIter` binds: by `cont_run_length_le`, a run of continuing
majors from a state with clock `iter₀` has at most `maxIter - iter₀ + 1` majors (at most
`maxIter + 1` from an initial state), the last of which, if it runs at `iter ≥ maxIter`, is a
`ROLLBACK/MEASURE` (it skips the exit test but consumes the armed snapshot, so two never follow
each other). Hence `IsLeafRun` is unsatisfiable. LOGICAL COUNTERMODEL class (a fact about the
model's hypothesis; the code agrees: `eff_max_iter` ends every solve). MODEL statement. -/
theorem isLeafRun_impossible {cfg : Cfg} {O : Oracles σ} (seq : ℕ → DState σ)
    (leaf : ℕ → Leaf) : ¬ IsLeafRun cfg O seq leaf := fun hrun => by
  have := cont_run_length_le (n := cfg.maxIter - (seq 0).iter + 2) (fun k _ => hrun k)
  omega

/-! ## 2. The P2-B statements on finite prefixes -/

/-- **P2-B: a run of continuing majors is a solve-run of `SqpRestorationGuards`** (the APPROVED
statement since correction 26; its `hrun`, code hypothesis G2, discharged): the book of a run of
`n` continuing majors, held constant after `n`, is a `SqpRestorationGuards.IsSolveRun`. The
hypothesis is satisfiable (`p2_book_prefix`, `SqpDriverP2Model`). MODEL statement. -/
theorem book_isSolveRun_prefix {cfg : Cfg} {O : Oracles σ} {seq : ℕ → DState σ}
    {leaf : ℕ → Leaf} {n : ℕ}
    (hrun : ∀ k < n, Major cfg O (leaf k) (seq k) (.cont (seq (k + 1)))) :
    SqpRestorationGuards.IsSolveRun cfg.maxEntries (fun k => (seq (min k n)).book) := by
  intro k
  by_cases hk : k < n
  · simp only [Nat.min_eq_left (Nat.succ_le_of_lt hk), Nat.min_eq_left hk.le]
    rcases book_step (hrun k hk) with ⟨e, hadm, -⟩ | ⟨e, -⟩ | ⟨e, -⟩
    · exact Or.inl ⟨e, hadm⟩
    · exact Or.inr (Or.inl e)
    · exact Or.inr (Or.inr e)
  · right; right
    simp only [Nat.min_eq_right (Nat.le_of_not_lt hk),
      Nat.min_eq_right (Nat.le_succ_of_le (Nat.le_of_not_lt hk))]

/-- **P2-B: at most `max_restoration_entries` resumes** in a run of `n` continuing majors from a
zero counter (the APPROVED statement since correction 26; `SqpRestorationGuards.
resume_count_le_max` with `hR` discharged: on a continuing major the counter rises exactly at a
resume). The hypotheses are satisfiable (`p2_book_prefix`, `SqpDriverP2Model`). MODEL
statement. -/
theorem resume_count_le_max_prefix {cfg : Cfg} {O : Oracles σ} {seq : ℕ → DState σ}
    {leaf : ℕ → Leaf} {n : ℕ}
    (hrun : ∀ k < n, Major cfg O (leaf k) (seq k) (.cont (seq (k + 1))))
    (h0 : (seq 0).resto.entries = 0) :
    ((Finset.range n).filter (fun k => (leaf k).resumes = true)).card ≤ cfg.maxEntries := by
  have hR : ∀ k, (k < n ∧ (leaf k).resumes = true) ↔
      (seq (min (k + 1) n)).book.entries = (seq (min k n)).book.entries + 1 := by
    intro k
    by_cases hk : k < n
    · simp only [Nat.min_eq_left (Nat.succ_le_of_lt hk), Nat.min_eq_left hk.le, hk, true_and]
      rcases book_step (hrun k hk) with ⟨e, -, hc⟩ | ⟨e, hc⟩ | ⟨e, hc, -⟩
      · simp [e, hc]
      · simp [e, Leaf.resumes_of_commits hc]
      · simp [e, hc]
    · simp only [hk, false_and, false_iff, Nat.min_eq_right (Nat.le_of_not_lt hk),
        Nat.min_eq_right (Nat.le_succ_of_le (Nat.le_of_not_lt hk))]
      omega
  have := SqpRestorationGuards.resume_count_le_max (book_isSolveRun_prefix hrun)
    (by simpa [DState.book] using h0) hR n
  have he : (Finset.range n).filter (fun k => k < n ∧ (leaf k).resumes = true) =
      (Finset.range n).filter (fun k => (leaf k).resumes = true) := by
    ext k; simp only [Finset.mem_filter, Finset.mem_range]; tauto
  rwa [he] at this

/-- **P2-B: an accepted step between any two resumes** of a run of continuing majors (the
APPROVED statement since correction 26; `SqpRestorationGuards.accept_between_resumes` with
`hres₁`, `hnores` and `hadm₂` discharged; the model needs no "no resume in between" hypothesis,
since a resume in between only raises the mark to an accepted count that is already at least the
first one's). Prefix hypothesis (`∀ k ≤ k₂`). WITNESSED by `p2_accept_between` (`SqpDriverP2Model`), which
applies it to the resumes at majors 2 and 4 of the five-major run, a commit in between. MODEL
statement. -/
theorem accept_between_resumes_prefix {cfg : Cfg} {O : Oracles σ} {seq : ℕ → DState σ}
    {leaf : ℕ → Leaf} {k₁ k₂ : ℕ}
    (hrun : ∀ k ≤ k₂, Major cfg O (leaf k) (seq k) (.cont (seq (k + 1)))) (hlt : k₁ < k₂)
    (h₁ : (leaf k₁).resumes = true) (h₂ : (leaf k₂).resumes = true) :
    (seq k₁).stepsAccepted < (seq k₂).stepsAccepted := by
  have hb : ∀ k ≤ k₂, (seq k).stepsAccepted ≤ (seq (k + 1)).stepsAccepted ∧
      (seq k).resto.entries ≤ (seq (k + 1)).resto.entries ∧
      ((seq (k + 1)).resto.accAtResume = (seq k).resto.accAtResume ∨
        (seq (k + 1)).resto.accAtResume = (seq k).stepsAccepted) := by
    intro k hk
    rcases book_step (hrun k hk) with ⟨e, -, -⟩ | ⟨e, -⟩ | ⟨e, -⟩ <;>
      simp only [DState.book, SqpRestorationGuards.Book.mk.injEq] at e <;> omega
  have hr₁ : (seq (k₁ + 1)).resto.accAtResume = (seq k₁).stepsAccepted ∧
      1 ≤ (seq (k₁ + 1)).resto.entries := by
    rcases book_step (hrun k₁ hlt.le) with ⟨e, -, -⟩ | ⟨-, hc⟩ | ⟨-, hc, -⟩
    · simp only [DState.book, SqpRestorationGuards.Book.mk.injEq] at e; omega
    · rw [Leaf.resumes_of_commits hc] at h₁; cases h₁
    · rw [hc] at h₁; cases h₁
  have hinv : ∀ j, k₁ + 1 ≤ j → j ≤ k₂ → (seq k₁).stepsAccepted ≤ (seq j).resto.accAtResume ∧
      (seq k₁).stepsAccepted ≤ (seq j).stepsAccepted ∧ 1 ≤ (seq j).resto.entries := by
    intro j hj hj₂
    induction j, hj using Nat.le_induction with
    | base => exact ⟨hr₁.1.ge, (hb k₁ hlt.le).1, hr₁.2⟩
    | succ j _ ih =>
      obtain ⟨i1, i2, i3⟩ := ih (by omega)
      obtain ⟨b1, b2, b3⟩ := hb j (by omega)
      refine ⟨?_, by omega, by omega⟩
      rcases b3 with e | e <;> rw [e] <;> omega
  obtain ⟨i1, -, i3⟩ := hinv k₂ (by omega) le_rfl
  rcases book_step (hrun k₂ le_rfl) with ⟨-, hadm, -⟩ | ⟨-, hc⟩ | ⟨-, hc, -⟩
  · rcases hadm.2 with h | h
    · simp only [DState.book] at h; omega
    · simp only [DState.book] at h; omega
  · rw [Leaf.resumes_of_commits hc] at h₂; cases h₂
  · rw [hc] at h₂; cases h₂

end

end SqpDriver

end GlobalizationProofs
