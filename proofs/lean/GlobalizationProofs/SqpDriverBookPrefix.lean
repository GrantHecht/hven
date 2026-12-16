import GlobalizationProofs.SqpDriverRollback

/-!
# The SQP driver transition model, P2-B on finite prefixes (pin ef0cc6796)

Status: **P2. UNREVIEWED** (PROCESS rule 2). Code pin `ef0cc6796` (tag `v0.2.0`).

**Correction (notes §7 item 17; `contracts/README.md` correction 24): `IsLeafRun` is
unsatisfiable in the model.** An infinite run of continuing majors cannot exist: `iter` (the
budget clock, S:10041) rises by one at every continuing major (`cont_iter`); every continuing leaf
except `ROLLBACK/MEASURE` passed the exit test, so `iter < maxIter` held at its start
(`cont_budget`); and a `ROLLBACK/MEASURE` disarms the snapshot it needs, so two never follow each
other. `isLeafRun_impossible` proves it. LOGICAL COUNTERMODEL class (PROCESS rule 4): it is a
statement about the model's hypothesis, and the code agrees (a solve ends by `eff_max_iter`).
Consequently the three approved P2-B statements over `IsLeafRun` (`book_isSolveRun`,
`resume_count_le_max_model`, `accept_between_resumes_model`) are TRUE BUT VACUOUS. They stay as
approved; the nearest non-vacuous forms are the PREFIX forms below, over a run of `n` continuing
majors (`∀ k < n, Major …`), which the rule-5 witness (`SqpDriverP2Model`) satisfies:
`book_isSolveRun_prefix` (the run's book, held constant after `n`, is a
`SqpRestorationGuards.IsSolveRun`), `resume_count_le_max_prefix`,
`accept_between_resumes_prefix`.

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
    rcases restoStep_admitted (o₁ := o₁) (o₂ := o₂) h.1 h.2 with he | ⟨q', o, x, hq, he⟩
    · rw [he]; rfl
    · rcases hq with ⟨rfl, -⟩ | ⟨rfl, -⟩ <;>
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

/-- **The budget clock rises at every continuing major** (S:11979, the loop increment; the
commit's increment S:12069-12226). MODEL statement. -/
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
S:10039-10041); a `ROLLBACK/MEASURE` consumes an armed snapshot and disarms it (S:9456). MODEL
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

/-- **Correction 24: `IsLeafRun` is unsatisfiable.** No infinite run of continuing majors
exists in the model: the clock passes `maxIter`, and then two consecutive majors would both have
to be `ROLLBACK/MEASURE`, the second without an armed snapshot. LOGICAL COUNTERMODEL class (a
fact about the model's hypothesis; the code agrees: `eff_max_iter` ends every solve). MODEL
statement. -/
theorem isLeafRun_impossible {cfg : Cfg} {O : Oracles σ} (seq : ℕ → DState σ)
    (leaf : ℕ → Leaf) : ¬ IsLeafRun cfg O seq leaf := by
  intro hrun
  have hk : ∀ k, (seq 0).iter + k = (seq k).iter := by
    intro k
    induction k with
    | zero => rfl
    | succ k ih => rw [cont_iter (hrun k), ← ih]; omega
  set m := cfg.maxIter
  rcases cont_budget (hrun m) with ⟨-, hn⟩ | hlt
  · rcases cont_budget (hrun (m + 1)) with ⟨hs, -⟩ | hlt
    · rw [hn] at hs; cases hs
    · have := hk (m + 1); omega
  · have := hk m; omega

/-! ## 2. The P2-B statements on finite prefixes -/

/-- **P2-B, prefix form of `book_isSolveRun`** (correction 24): the book of a run of `n`
continuing majors, held constant after `n`, is a `SqpRestorationGuards.IsSolveRun`. MODEL
statement. -/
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

/-- **P2-B, prefix form of `resume_count_le_max_model`** (correction 24): at most
`max_restoration_entries` resumes in a run of `n` continuing majors from a zero counter. MODEL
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

/-- **P2-B, prefix form of `accept_between_resumes_model`** (correction 24): an accepted step
between any two resumes of a run of continuing majors. MODEL statement. -/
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
