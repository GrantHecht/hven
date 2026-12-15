import Mathlib

/-!
# IR-4: the watchdog revert (strat Q8; ipm-rep #35)

Code pinned at `m8-api-round` @ f651ed1f8: `WatchdogState`
(`include/hven/detail/ipm/globalization/watchdog.h:95-174`): constants
`kWatchdogShortenedIterTrigger = 10`, `kWatchdogTrialIterMax = 3` (`:25-26`);
`record_rejected_iteration` (`:120-141`), `accumulate` (`:150-164`),
`record_accepted_iteration` (`:148`). Published reference: Chamberlain–Powell–Lemaréchal–
Pedersen 1982 [not held]; constants per WB06's account. hven's narrowing — "shortened" counts
only dispatched full/forced rejections — is hypothesis W2 below.

The machine is transcribed (`step`, with `T` the arming trigger and `M` the trial cap) and Q8
is proved at the state-machine level:
* `revert_characterized`: `kTrialRevert` is returned EXACTLY from an armed state, at the
  snapshot's μ, with the window exhausted (`M ≤ trial + 1`) and no merit progress — nothing
  else reverts;
* `relax_characterized` + `window_closes`: a relaxed trial increments the count and exists only
  strictly inside the window; once `trial + 1 ≥ M` a same-μ rejected call MUST close the window
  (progress or revert) — at most `M − 2` relaxed outcomes follow an arming, so the committed
  iterates are the strategy-accepted ones plus at most `M − 1` relaxed ones per activation
  (the arming iterate plus the relax outcomes; with the shipped `M = 3`: at most 2);
* `snapshot_invariant_along_relax`: a relaxed step keeps the snapshot (μ, merit) and the armed
  flag unchanged — the state a later revert restores is EXACTLY the one recorded at arming: the
  **ARMING-TIME CURRENT ITERATE** (W1). It is NOT in general a strategy-accepted point: with
  only the watchdog enabled the inner chain is `NoopRecovery` (`ipm_solver.cpp:1240-1271`),
  whose `kAcceptAsIs` answers commit each of the first `T − 1` fully rejected iterations
  unaccepted (the forward at `ipm_solver_globalization.cpp:1593-1603`; the commit
  `XSL += alpha·DXSL` at `ipm_solver.cpp:5200` region; `notify_step_accepted` is not called
  because `Citer.accepted` stays false, `:4955-4963`). On the `T`-th rejection the snapshot
  (`:1605-1615` region) is therefore the point AFTER `T − 1` unaccepted fallback commits.
  Strategy-accepted provenance of the snapshot depends on IC-1's never-commit fallback repair;
* `arming_consec_lb` + `consec_le_calls`: arming needs `T ≤ consec + 1` and the consecutive
  count grows by at most one per rejected call from zero — at least `T` consecutive shortened
  iterations precede every arming; `accept_breaks_run`: a genuine accept zeroes the count
  (`record_accepted_iteration`), so the run never spans an accepted iterate;
* `mu_change_resets_not_reverts`: a μ-change mid-window resets the machine and starts a fresh
  count — it never returns `kTrialRevert` (the snapshot's merit reference is incomparable
  across barrier subproblems).

## Code hypotheses

W1. The driver's snapshot restore (`ipm_solver.cpp` revert site; α = 0 no-ops `:5200`) installs
    exactly the iterate stored at arming — the ARMING-TIME CURRENT ITERATE, i.e. XSL as it
    stood when the trigger fired (`ipm_solver_globalization.cpp:1605-1615` region). With
    `NoopRecovery` as the inner chain that point sits after `T − 1` unaccepted fallback
    commits, so it is NOT a strategy-accepted point; it becomes one only under IC-1's
    never-commit fallback repair. The machine-level invariance proved here makes the revert
    target well-defined; the installer's exactness is the driver's (pinned by its tests).
W2. The narrowing: `record_rejected_iteration` is fed only dispatched full/forced rejections
    (`watchdog.h:147-156` region's counting discipline) — hven-original, empirical ON/OFF.
W3. Exact arithmetic; `T ≥ 1`, `M ≥ 1`.

**2026-12-14 flag closure (dated append; the header's "[not held]" wording above left as
reviewed).** The watchdog paper is now held: Chamberlain–Powell–Lemaréchal–Pedersen,
Mathematical Programming Study 16 (1982), pp. 1–17. The relaxed-accept/revert discipline
this module transcribes is Section 2's six-step algorithm (pp. 4–5): the relaxed criterion
"may be any condition that is never more restrictive than the standard criterion"
(Section 2, p. 4); Step 3 arms it (a "sufficiently less" merit value sets the NEXT
iteration's criterion to relaxed); Step 4 tracks the best-recorded point (the index `l`);
Step 5 is the revert — "If k = l + t, replace x_{k+1} by x_l and set l = k + 1" (p. 5):
a FIXED window `t` after the best point, then restore to the recorded best. This licenses
the published lineage of the machine's `revert_characterized` /
`snapshot_invariant_along_relax` shape (bounded relax window, revert to the snapshotted
point). Differences remain hven's own and stay hypotheses: the arming trigger counts
SHORTENED iterations (W2's narrowing; CPLP82 arms on merit progress, not on a rejection
count), and the constants `T = 10`, `M = 3` are hven's (CPLP82's `t` is unspecified fixed).
The citation licenses this note's wording only — it adds no claim about hven's driver.
[ADDED 2026-12-14] Cross-reference: CPLP82 reverts to its recorded BEST point `x_l`, whereas
hven's snapshot is the ARMING-TIME CURRENT ITERATE, not necessarily strategy-accepted (W1; see
the IR-4 entry in `README.md`).
-/

namespace GlobalizationProofs

namespace IpmWatchdog

open scoped Classical

/-- `WatchdogState`'s fields (`watchdog.h:166-173`). -/
structure W where
  consec : ℕ
  armed : Bool
  trial : ℕ
  haveMu : Bool
  lastMu : ℝ
  snapMu : ℝ
  snapMerit : ℝ

/-- The machine's outcomes (`watchdog.h:88-99`). -/
inductive Out
  | accumulate | armedO | relax | progress | revert
  deriving DecidableEq

/-- `reset()` (`watchdog.h:101-109`). -/
def reset0 : W := ⟨0, false, 0, false, 0, 0, 0⟩

/-- `accumulate` (`watchdog.h:150-164`): μ-change invalidates the count; the incremented count
arms at `T`, snapshotting (μ, merit) and starting the window at trial 1. -/
noncomputable def accum (T : ℕ) (w : W) (mu merit : ℝ) : W × Out :=
  let c := (if w.haveMu ∧ mu ≠ w.lastMu then 0 else w.consec) + 1
  if T ≤ c then (⟨c, true, 1, true, mu, mu, merit⟩, Out.armedO)
  else (⟨c, false, w.trial, true, mu, w.snapMu, w.snapMerit⟩, Out.accumulate)

/-- `record_rejected_iteration` (`watchdog.h:120-141`). -/
noncomputable def step (T M : ℕ) (w : W) (mu merit : ℝ) : W × Out :=
  if w.armed = true then
    if mu ≠ w.snapMu then accum T reset0 mu merit
    else if merit < w.snapMerit then (reset0, Out.progress)
    else if M ≤ w.trial + 1 then (reset0, Out.revert)
    else ({ w with trial := w.trial + 1 }, Out.relax)
  else accum T w mu merit

/-- `record_accepted_iteration` (`watchdog.h:148`): zeroes the consecutive count only. -/
def recordAccepted (w : W) : W := { w with consec := 0 }

/-- `accum` never returns the window outcomes. -/
theorem accum_outcomes (T : ℕ) (w : W) (mu merit : ℝ) :
    (accum T w mu merit).2 = Out.armedO ∨ (accum T w mu merit).2 = Out.accumulate := by
  unfold accum
  by_cases h : T ≤ (if w.haveMu ∧ mu ≠ w.lastMu then 0 else w.consec) + 1
  · rw [ite_eq_left_of_eq_true _ _ (by simpa using h)]
    exact Or.inl rfl
  · rw [ite_eq_right_of_eq_false _ _ (by simpa using h)]
    exact Or.inr rfl

/-- `accum` raises the consecutive count by at most one. -/
theorem accum_consec_le (T : ℕ) (w : W) (mu merit : ℝ) :
    (accum T w mu merit).1.consec ≤ w.consec + 1 := by
  unfold accum
  have hcle : (if w.haveMu ∧ mu ≠ w.lastMu then 0 else w.consec) + 1 ≤ w.consec + 1 := by
    split_ifs <;> omega
  by_cases hT : T ≤ (if w.haveMu ∧ mu ≠ w.lastMu then 0 else w.consec) + 1
  · rw [ite_eq_left_of_eq_true _ _ (by simpa using hT)]
    exact hcle
  · rw [ite_eq_right_of_eq_false _ _ (by simpa using hT)]
    exact hcle

/-- **`kTrialRevert`, characterized**: a revert is returned EXACTLY from an armed state, at the
snapshot's μ, with the window exhausted and no merit progress. Nothing else reverts. -/
theorem revert_characterized (T M : ℕ) (w : W) (mu merit : ℝ) :
    (step T M w mu merit).2 = Out.revert ↔
      w.armed = true ∧ mu = w.snapMu ∧ ¬ (merit < w.snapMerit) ∧ M ≤ w.trial + 1 := by
  unfold step
  by_cases ha : w.armed = true
  · rw [ite_eq_left_of_eq_true _ _ (by simpa using ha)]
    by_cases hmu : mu ≠ w.snapMu
    · rw [ite_eq_left_of_eq_true _ _ (by simpa using hmu)]
      constructor
      · intro h
        rcases accum_outcomes T reset0 mu merit with h' | h' <;> rw [h] at h' <;> cases h'
      · rintro ⟨-, hmu', -, -⟩
        exact absurd hmu' hmu
    · rw [ite_eq_right_of_eq_false _ _ (by simpa using hmu)]
      push Not at hmu
      by_cases hp : merit < w.snapMerit
      · rw [ite_eq_left_of_eq_true _ _ (by simpa using hp)]
        exact ⟨(fun h => nomatch h), fun h => absurd hp h.2.2.1⟩
      · rw [ite_eq_right_of_eq_false _ _ (by simpa using hp)]
        by_cases hM : M ≤ w.trial + 1
        · rw [ite_eq_left_of_eq_true _ _ (by simpa using hM)]
          exact ⟨fun _ => ⟨ha, hmu, hp, hM⟩, fun _ => rfl⟩
        · rw [ite_eq_right_of_eq_false _ _ (by simpa using hM)]
          exact ⟨(fun h => nomatch h), fun h => absurd h.2.2.2 hM⟩
  · rw [ite_eq_right_of_eq_false _ _ (by simpa using ha)]
    constructor
    · intro h
      rcases accum_outcomes T w mu merit with h' | h' <;> rw [h] at h' <;> cases h'
    · rintro ⟨ha', -, -, -⟩
      exact absurd ha' ha

/-- **A relaxed trial, characterized**: relax exists only strictly inside an armed, same-μ,
no-progress window, and it increments the trial count while keeping the snapshot and the armed
flag — the state a later revert restores is exactly the arming-time snapshot. -/
theorem relax_characterized (T M : ℕ) (w : W) (mu merit : ℝ)
    (h : (step T M w mu merit).2 = Out.relax) :
    w.armed = true ∧ mu = w.snapMu ∧ ¬ (merit < w.snapMerit) ∧ w.trial + 1 < M ∧
      (step T M w mu merit).1 = { w with trial := w.trial + 1 } := by
  unfold step at h ⊢
  by_cases ha : w.armed = true
  · rw [ite_eq_left_of_eq_true _ _ (by simpa using ha)] at h ⊢
    by_cases hmu : mu ≠ w.snapMu
    · rw [ite_eq_left_of_eq_true _ _ (by simpa using hmu)] at h
      rcases accum_outcomes T reset0 mu merit with h' | h' <;> rw [h] at h' <;> cases h'
    · rw [ite_eq_right_of_eq_false _ _ (by simpa using hmu)] at h ⊢
      push Not at hmu
      by_cases hp : merit < w.snapMerit
      · rw [ite_eq_left_of_eq_true _ _ (by simpa using hp)] at h
        cases h
      · rw [ite_eq_right_of_eq_false _ _ (by simpa using hp)] at h ⊢
        by_cases hM : M ≤ w.trial + 1
        · rw [ite_eq_left_of_eq_true _ _ (by simpa using hM)] at h
          cases h
        · rw [ite_eq_right_of_eq_false _ _ (by simpa using hM)] at h ⊢
          exact ⟨ha, hmu, hp, not_le.mp hM, rfl⟩
  · rw [ite_eq_right_of_eq_false _ _ (by simpa using ha)] at h
    rcases accum_outcomes T w mu merit with h' | h' <;> rw [h] at h' <;> cases h'

/-- **The window must close**: once `M ≤ trial + 1`, a same-μ rejected call cannot relax — with
the shipped `M = 3` and arming at trial 1, at most `M − 2 = 1` relaxed outcome follows an
arming, so each activation commits at most `M − 1 = 2` relaxed iterates (the arming one
included) before progress or revert. -/
theorem window_closes (T M : ℕ) (w : W) (mu merit : ℝ) (hM : M ≤ w.trial + 1) :
    (step T M w mu merit).2 ≠ Out.relax := by
  intro h
  exact absurd hM (not_le.mpr (relax_characterized T M w mu merit h).2.2.2.1)

/-- A relaxed step keeps the snapshot and the armed flag verbatim (snapshot invariance along
the window — the revert target is the arming-time snapshot). -/
theorem snapshot_invariant_along_relax (T M : ℕ) (w : W) (mu merit : ℝ)
    (h : (step T M w mu merit).2 = Out.relax) :
    (step T M w mu merit).1.snapMu = w.snapMu ∧
      (step T M w mu merit).1.snapMerit = w.snapMerit ∧
      (step T M w mu merit).1.armed = true := by
  obtain ⟨ha, -, -, -, hst⟩ := relax_characterized T M w mu merit h
  rw [hst]
  exact ⟨rfl, rfl, ha⟩

/-- **Arming needs the full consecutive run**: `kArmed` from an unarmed state requires
`T ≤ consec + 1` — the count contributes everything but this call. -/
theorem arming_consec_lb (T M : ℕ) (w : W) (mu merit : ℝ) (ha : w.armed = false)
    (h : (step T M w mu merit).2 = Out.armedO) : T ≤ w.consec + 1 := by
  unfold step at h
  rw [ite_eq_right_of_eq_false _ _ (by simp [ha])] at h
  unfold accum at h
  by_cases hc : T ≤ (if w.haveMu ∧ mu ≠ w.lastMu then 0 else w.consec) + 1
  · by_cases hmu : w.haveMu ∧ mu ≠ w.lastMu
    · rw [ite_eq_left_of_eq_true _ _ (by simpa using hmu)] at hc
      omega
    · rw [ite_eq_right_of_eq_false _ _ (by simpa using hmu)] at hc
      exact hc
  · rw [ite_eq_right_of_eq_false _ _ (by simpa using hc)] at h
    cases h

/-- The consecutive count grows by at most one per rejected call and a genuine accept zeroes it
— so at least `T` consecutive rejected (shortened) calls, unbroken by an accept or a μ-change,
precede every arming. -/
theorem consec_le_calls (T M : ℕ) (mu merit : ℕ → ℝ) (w : ℕ → W)
    (hstep : ∀ k, w (k + 1) = (step T M (w k) (mu k) (merit k)).1)
    (h0 : (w 0).consec = 0) : ∀ k, (w k).consec ≤ k := by
  intro k
  induction k with
  | zero => omega
  | succ n ih =>
    rw [hstep n]
    unfold step
    by_cases ha : (w n).armed = true
    · rw [ite_eq_left_of_eq_true _ _ (by simpa using ha)]
      by_cases hmu : mu n ≠ (w n).snapMu
      · rw [ite_eq_left_of_eq_true _ _ (by simpa using hmu)]
        calc (accum T reset0 (mu n) (merit n)).1.consec ≤ reset0.consec + 1 :=
              accum_consec_le _ _ _ _
          _ ≤ n + 1 := by simp only [reset0]; omega
      · rw [ite_eq_right_of_eq_false _ _ (by simpa using hmu)]
        by_cases hp : merit n < (w n).snapMerit
        · rw [ite_eq_left_of_eq_true _ _ (by simpa using hp)]
          exact Nat.zero_le _
        · rw [ite_eq_right_of_eq_false _ _ (by simpa using hp)]
          by_cases hM : M ≤ (w n).trial + 1
          · rw [ite_eq_left_of_eq_true _ _ (by simpa using hM)]
            exact Nat.zero_le _
          · rw [ite_eq_right_of_eq_false _ _ (by simpa using hM)]
            exact Nat.le_succ_of_le ih
    · rw [ite_eq_right_of_eq_false _ _ (by simpa using ha)]
      calc (accum T (w n) (mu n) (merit n)).1.consec ≤ (w n).consec + 1 :=
            accum_consec_le _ _ _ _
        _ ≤ n + 1 := by omega

/-- A genuine accept zeroes the consecutive count (`record_accepted_iteration`): the arming run
never spans an accepted iterate. -/
theorem accept_breaks_run (w : W) : (recordAccepted w).consec = 0 := rfl

/-- **A μ-change mid-window resets, never reverts**: the armed machine fed a different μ
returns an `accum` outcome (fresh count), not `kTrialRevert` — the snapshot's merit reference
is not comparable across barrier subproblems. -/
theorem mu_change_resets_not_reverts (T M : ℕ) (w : W) (mu merit : ℝ)
    (ha : w.armed = true) (hmu : mu ≠ w.snapMu) :
    (step T M w mu merit).2 = Out.armedO ∨ (step T M w mu merit).2 = Out.accumulate := by
  unfold step
  rw [ite_eq_left_of_eq_true _ _ (by simpa using ha),
    ite_eq_left_of_eq_true _ _ (by simpa using hmu)]
  exact accum_outcomes T reset0 mu merit

end IpmWatchdog

end GlobalizationProofs
