import GlobalizationProofs.SqpDriverModel

/-!
# The SQP driver transition model, P2: shared frame lemmas (pin 907091f84)

Status: **P2. REVIEWED 2026-12-16 (GlobalizationProofs/README.md, SQP driver P2 sign-off)**. Code pin `907091f84` (v0.2.1 release candidate; re-pinned from `ef0cc6796` (tag `v0.2.0`) on 2026-12-17, `contracts/README.md` correction 35).

The micro-steps of one major (`seedState`, `watchState`, `preludeState`, `buildState`,
`qpState`, `dispatchState`, `optState`, `takeRung`, `rollbackState`, `commitState`,
`contState`, `stoppedState`, `admitState`, `exitState`, `resumeState`) and the per-branch states
(`dispS`, `optS`, `routedState`, `failState`, `rejS`, `shrinkState`, `x3State`) leave the fields
P2 reads as stated here: the radius `Δ`, the restoration book (`resto`, `stepsAccepted`), the
rung set, the rollback snapshot, `rej`/`counted` and `started`. This is the model side of the
QP-9 [R] / EQ-7 [R] write census (notes §5): no oracle writes a `DState` field, and the census
lists, per field, the only S lines that write it; each lemma below is that census read on the
transcribed micro-steps.

MODEL statements. Tolerance gaps (PROCESS rule 7): ℝ width (FP-11), ℝ `h` (FP-9), NaN fails every
comparison (FP-15); `FunnelStrategy` only; production build only.
-/

namespace GlobalizationProofs

namespace SqpDriver

noncomputable section

open Classical

variable {σ : Sig} {cfg : Cfg} {O : Oracles σ} {s : DState σ} {a : Ans σ}

/-! ## 1. The prelude (P2-P7) -/

/-- The fields the prelude never writes. -/
structure PFrame (q s : DState σ) : Prop where
  Δ : q.Δ = s.Δ
  resto : q.resto = s.resto
  steps : q.stepsAccepted = s.stepsAccepted
  spent : q.spentResto = s.spentResto

theorem PFrame.refl (s : DState σ) : PFrame s s := ⟨rfl, rfl, rfl, rfl⟩

theorem PFrame.trans {q r s : DState σ} (h₁ : PFrame q r) (h₂ : PFrame r s) : PFrame q s :=
  ⟨h₁.Δ.trans h₂.Δ, h₁.resto.trans h₂.resto, h₁.steps.trans h₂.steps, h₁.spent.trans h₂.spent⟩

theorem seedState_frame : PFrame (seedState cfg s) s := by
  unfold seedState; split_ifs <;> (try split) <;> exact ⟨rfl, rfl, rfl, rfl⟩

theorem seedState_started : (seedState cfg s).started = true := by
  unfold seedState; split_ifs with h
  · exact h
  all_goals rfl

theorem watchState_frame (r : Rd) : PFrame (watchState cfg r s) s := by
  unfold watchState; split
  · exact PFrame.refl _
  · dsimp only; split_ifs <;> exact ⟨rfl, rfl, rfl, rfl⟩

theorem watchState_started (r : Rd) : (watchState cfg r s).started = s.started := by
  unfold watchState; split
  · rfl
  · dsimp only; split_ifs <;> rfl

/-- The watchdog revert disarms the rollback; otherwise the snapshot is kept (S:9789-9842). -/
theorem watchState_rollback (r : Rd) :
    (watchState cfg r s).rollback = s.rollback ∨ (watchState cfg r s).rollback = none := by
  unfold watchState; split
  · exact Or.inl rfl
  · dsimp only; split_ifs <;> simp

/-- With no watch armed the watchdog is the identity. -/
theorem watchState_none (r : Rd) (h : s.fs = none) : watchState cfg r s = s := by
  unfold watchState; rw [h]

theorem preludeState_frame : PFrame (preludeState cfg s a) s := by
  have h := (watchState_frame (cfg := cfg) (s := seedState cfg s) a.resid).trans seedState_frame
  unfold preludeState; dsimp only
  split <;> exact ⟨h.Δ, h.resto, h.steps, h.spent⟩

/-- Every post-prelude state has the funnel started (the first-major seed, S:9698-9746). -/
theorem preludeState_started : (preludeState cfg s a).started = true := by
  have h : (watchState cfg a.resid (seedState cfg s)).started = true := by
    rw [watchState_started]; exact seedState_started
  unfold preludeState; dsimp only; split <;> exact h

theorem preludeState_rollback :
    (preludeState cfg s a).rollback = s.rollback ∨ (preludeState cfg s a).rollback = none := by
  have hs : (seedState cfg s).rollback = s.rollback := by
    unfold seedState; split_ifs <;> (try split) <;> rfl
  have h := watchState_rollback (cfg := cfg) (s := seedState cfg s) a.resid
  rw [hs] at h
  unfold preludeState; dsimp only; split <;> exact h

/-- At a started state with no watch armed, the prelude leaves the funnel and the rollback
(no seed, no watchdog; P6/P7 write neither). -/
theorem preludeState_started_id (hst : s.started = true) (hfs : s.fs = none) :
    (preludeState cfg s a).funnel = s.funnel ∧ (preludeState cfg s a).rollback = s.rollback ∧
      (preludeState cfg s a).fs = none := by
  have hs : seedState cfg s = s := by unfold seedState; rw [ite_eq_left hst]
  unfold preludeState; dsimp only
  rw [hs, watchState_none _ hfs]
  split <;> exact ⟨rfl, rfl, hfs⟩

/-! ## 2. Build, disarm, dispatch, the optimal clear -/

theorem buildState_frame (q : DState σ) : PFrame (buildState q a) q := by
  unfold buildState; dsimp only; split <;> split_ifs <;> exact ⟨rfl, rfl, rfl, rfl⟩

theorem buildState_rollback (q : DState σ) : (buildState q a).rollback = q.rollback := by
  unfold buildState; dsimp only; split <;> split_ifs <;> rfl

theorem buildState_rej (q : DState σ) :
    (buildState q a).rej = q.rej ∧ (buildState q a).counted = q.counted ∧
      (buildState q a).started = q.started ∧ (buildState q a).funnel = q.funnel := by
  unfold buildState; dsimp only; split <;> split_ifs <;> exact ⟨rfl, rfl, rfl, rfl⟩

/-- The state at the elastic test keeps the frame fields of the major-start state. -/
theorem dispS_frame : PFrame (dispS cfg s a) s :=
  (show PFrame (dispS cfg s a) (buildState (preludeState cfg s a) a) from
    ⟨rfl, rfl, rfl, rfl⟩).trans ((buildState_frame _).trans preludeState_frame)

/-- The S:10412 disarm: past the build no snapshot is armed. -/
@[simp] theorem dispS_rollback : (dispS cfg s a).rollback = none := rfl

theorem dispS_started : (dispS cfg s a).started = true := by
  show (buildState (preludeState cfg s a) a).started = true
  rw [(buildState_rej _).2.2.1]; exact preludeState_started

theorem optS_frame : PFrame (optS cfg s a) s :=
  (show PFrame (optS cfg s a) (dispS cfg s a) from ⟨rfl, rfl, rfl, rfl⟩).trans dispS_frame

/-- The rung set: the prelude, the build and the dispatch keep it; the optimal answer clears it
(S:11531-11534). -/
theorem preludeState_rungs : (preludeState cfg s a).rungs = s.rungs := by
  have hs : (seedState cfg s).rungs = s.rungs := by
    unfold seedState; split_ifs <;> (try split) <;> rfl
  have hw : (watchState cfg a.resid (seedState cfg s)).rungs = (seedState cfg s).rungs := by
    unfold watchState; split
    · rfl
    · dsimp only; split_ifs <;> rfl
  unfold preludeState; dsimp only; split <;> exact hw.trans hs

theorem buildState_rungs (q : DState σ) : (buildState q a).rungs = q.rungs := by
  unfold buildState; dsimp only; split <;> split_ifs <;> rfl

theorem dispS_rungs : (dispS cfg s a).rungs = s.rungs :=
  (buildState_rungs (preludeState cfg s a)).trans preludeState_rungs

@[simp] theorem optS_rungs : (optS cfg s a).rungs = ∅ := rfl

@[simp] theorem optS_rollback : (optS cfg s a).rollback = none := rfl

theorem optS_started : (optS cfg s a).started = true := dispS_started

/-! ## 3. The per-branch states -/

theorem routedState_frame : PFrame (routedState cfg s a) s :=
  (show PFrame (routedState cfg s a) (dispS cfg s a) from ⟨rfl, rfl, rfl, rfl⟩).trans
    dispS_frame

theorem routedState_fields : (routedState cfg s a).rungs = s.rungs ∧
    (routedState cfg s a).rollback = none ∧ (routedState cfg s a).started = true := 
  ⟨dispS_rungs, rfl, dispS_started⟩

theorem failState_frame : PFrame (failState cfg s a) s :=
  (show PFrame (failState cfg s a) (dispS cfg s a) from ⟨rfl, rfl, rfl, rfl⟩).trans
    dispS_frame

theorem rejS_frame : PFrame (rejS cfg s a) s :=
  (show PFrame (rejS cfg s a) (optS cfg s a) from ⟨rfl, rfl, rfl, rfl⟩).trans optS_frame

theorem x3State_frame : PFrame (x3State cfg s a) s :=
  (show PFrame (x3State cfg s a) (optS cfg s a) from ⟨rfl, rfl, rfl, rfl⟩).trans optS_frame

/-! ## 4. The leaf writes -/

/-- `take_rung` (S:10966-11007): records the rung; only R1 moves the radius. -/
theorem takeRung_fields (r : Rung) (q : QpOut σ) (e : Option σ.Eqb) (x : DState σ) :
    (takeRung cfg r q e x).rungs = insert r x.rungs ∧
      (takeRung cfg r q e x).Δ = (if r = .shrink then shrunk cfg.Δmax x.Δ else x.Δ) ∧
      (takeRung cfg r q e x).resto = x.resto ∧
      (takeRung cfg r q e x).stepsAccepted = x.stepsAccepted ∧
      (takeRung cfg r q e x).rollback = x.rollback ∧ (takeRung cfg r q e x).rej = x.rej ∧
      (takeRung cfg r q e x).counted = x.counted ∧ (takeRung cfg r q e x).started = x.started := by
  unfold takeRung; dsimp only; cases r <;> cases e <;> simp

/-- `chooseRung` returns only an unused rung (QP-13). -/
theorem chooseRung_fresh {i : RungIn} {r : Rung} (h : chooseRung i = some r) : r ∉ i.used := by
  unfold chooseRung at h
  split_ifs at h <;> cases h <;> simp_all

/-- The restoration shell's result: its radius is the requester's, or the restart radius on a
resume (RS-8). -/
theorem restoStep_Δ {q : DState σ} {o₁ o₂ : SubOut σ} :
    (restoStep cfg q o₁ o₂).st.Δ = q.Δ ∨ (restoStep cfg q o₁ o₂).st.Δ = restartRadius cfg := by
  by_cases h : RefuseEntry cfg q false ∨ RefuseBudget cfg q
  · rw [restoStep_refuse h]; exact Or.inl rfl
  · rw [not_or] at h
    obtain ⟨q', o, x, hq, he⟩ := restoStep_admitted (o₁ := o₁) (o₂ := o₂) h.1 h.2
    rcases he with ⟨-, -, he⟩ | he <;> rw [he]
    · exact Or.inr rfl
    · left; rw [RestoResult.st, (exitState_frame q' o).2.2.1]
      rcases hq with ⟨rfl, -⟩ | ⟨rfl, -⟩ <;> rfl

/-- A refused or exited restoration leaves the requester's radius and keeps its book apart from
the admission count. -/
theorem restoStep_book {q : DState σ} {o₁ o₂ : SubOut σ} :
    (restoStep cfg q o₁ o₂).st.stepsAccepted = q.stepsAccepted ∧
      (restoStep cfg q o₁ o₂).st.rollback = q.rollback :=
  restoStep_frame

end

end SqpDriver

end GlobalizationProofs
