import GlobalizationProofs.IpmV021Gate

/-!
# Consistency models (PROCESS rule 5) and the review's counterexample for the θ_min gate

**Status: PROVED; UNREVIEWED (PROCESS rule 2).** Repair round 2026-12-17. Class: RULE-LEVEL —
concrete runs of the abstract gated relations of `IpmV021Gate`, not solver runs.

Filter constants of `Consistency.cmP` (`γ_θ = γ_φ = 1/2`, `δ = 1`, `s_θ = 2`, `s_φ = 1`,
`θ_max = 10`), so (19) at `α = 1` reads `θ² < −m`. Ladder `r = 1/2`, `αtop ≡ 1`, `θ_min = 1/4`.

* **`ga` — a run ABOVE θ_min.** Points `n : ℕ` with `(θ, φ) = (1/2, −n/4)`, trial `n ↦ n + 1`,
  model slope `−1`, Armijo `η = 1/2`. (19) holds at every iterate (`1/4 < 1`), but the gate is
  closed (`1/2 > 1/4`): every commit is a gated first-rung h-type accept ((8b) with equality),
  and the ungated rule REJECTS every one of these trials (Armijo fails: `−1/4 > −1/2`), so the
  run exists only with the gate (`ga_ungated_rejects`). The gated T1 and no-cycle schemas fire
  (`ga_fires`). `θ → 0` does not apply: `φ` is unbounded below (IL1 fails), as it must be on a run
  that never crosses θ_min.
* **`gc` — a run that CROSSES θ_min.** `(θ, φ) = (2^{−(n+1)}, 2^{−n})`, slope `−2^{−n}`, `η = 1/2`.
  Commit 0 (`θ = 1/2 > 1/4`): (19) holds but the gate is closed — a gated h-type accept ((8a)
  with equality), the filter augmented; the ungated rule would take it f-type
  (`gc_ungated_fstep0`). Commits `n ≥ 1` (`θ ≤ 1/4`): gated f-type accepts ((19) and Armijo with
  equality). The gated T1, no-cycle and `θ → 0` schemas fire (`gc_fires`).
* **The review's counterexample (F1/F2), formalized** (`review_soc_counterexample`): `θ = 1`,
  `φ = 0`, `θ_min = 1/10`, slope `−2`, `η = 1/10`, empty filter, first trial `(1, 0)`, corrected
  point `(1, −1/4)`. Ungated: an `LSOut.soc` outcome and a `CommitS.socF` commit exist. Gated: no
  outcome is an SOC accept and no unlabelled `CommitS` commit reaches the corrected point.

**Not exercised.** Backtracking (every commit is the first rung; trials do not depend on `α`:
DEGENERATE in that sense), SOC accepts under the gate (the counterexample shows a REFUSED one),
`θ = 0`, exceptions, restoration, `v021SG_theorem2` (no formal `CritData` witness, as before).
Exact reals (rule 7).
-/

namespace GlobalizationProofs

namespace IpmV021

namespace GateConsistency

open Filter Topology LSTerm SocCommit Gate Consistency

/-! ## `ga`: a run above θ_min -/

noncomputable def gaMeas (n : ℕ) : Meas := ⟨1 / 2, -(n : ℝ) / 4, by norm_num⟩

noncomputable def gaD : LSData ℕ := LSData.ofSlope gaMeas (fun n _ => n + 1) (fun _ => -1)

noncomputable def gaSeq : ℕ → FSt ℕ
  | 0 => ⟨0, cmP.F0⟩
  | k + 1 => ⟨k + 1, (gaSeq k).s ∪ cmP.openRegion (gaMeas k)⟩

theorem gaSeq_x (k : ℕ) : (gaSeq k).x = k := by cases k <;> rfl

theorem ga_curM (k : ℕ) : curM gaD (gaSeq k) = gaMeas k := by
  simp [curM, gaD, LSData.ofSlope, gaSeq_x]

/-- The filter after `k` commits lies in `{θ ≥ 10} ∪ {φ > −k/4}`. -/
theorem gaSeq_filter (k : ℕ) : ∀ p ∈ (gaSeq k).s, 10 ≤ p.1 ∨ -(k : ℝ) / 4 < p.2 := by
  induction k with
  | zero => intro p hp; exact Or.inl hp
  | succ k ih =>
    intro p hp
    rcases hp with hp | hp
    · rcases ih p hp with h | h
      · exact Or.inl h
      · right; push_cast; linarith
    · right
      simp only [cmP_openRegion, gaMeas, Set.mem_ofPred_eq] at hp
      push_cast; linarith [hp.2]

theorem ga_trial (k : ℕ) : trialM gaD (gaSeq k) 1 = gaMeas (k + 1) := by
  simp [trialM, gaD, LSData.ofSlope, gaSeq_x]

/-- Every commit of `ga` is a gated first-rung h-type accept. -/
theorem ga_run :
    LRun cmP (1 / 2) (gaD.gated (some (1 / 4))) (1 / 2) (fun _ => 1) (fun _ => 1)
      (fun _ _ _ => False) (fun _ => none) gaSeq := by
  intro k
  have hst : gaSeq (k + 1) = ⟨(gaD.gated (some (1 / 4))).trial (gaSeq k).x (1 * (1 / 2) ^ 0),
      (gaSeq k).s ∪ cmP.openRegion (curM (gaD.gated (some (1 / 4))) (gaSeq k))⟩ := by
    simp [gaSeq, LSData.gated, gaD, LSData.ofSlope, gaSeq_x, curM]
  rw [hst]
  refine Commit.ladderH _ 0 (Or.inl rfl) (fun i hi => absurd hi (Nat.not_lt_zero i)) ⟨?_, ?_, ?_⟩
  · show (trialM gaD (gaSeq k) (1 * (1 / 2) ^ 0)).pair ∉ (gaSeq k).s
    rw [pow_zero, mul_one, ga_trial]
    intro hin
    rcases gaSeq_filter k _ hin with h | h
    · simp [gaMeas, Meas.pair] at h; norm_num at h
    · simp only [gaMeas, Meas.pair] at h; push_cast at h; linarith
  · rw [pow_zero, mul_one]
    intro hs
    have := (gated_switching_iff cmP gaD (1 / 4) (gaSeq k).x zero_le_one).mp hs
    have h1 := this.1
    simp only [gateOpen, gaD, LSData.ofSlope, gaMeas] at h1
    norm_num at h1
  · show cmP.suffRed (curM gaD (gaSeq k)) (trialM gaD (gaSeq k) (1 * (1 / 2) ^ 0))
    rw [pow_zero, mul_one, ga_trial, ga_curM]
    right
    simp only [gaMeas, cmP]; push_cast; linarith

/-- The ungated rule rejects every trial of `ga` (f-type by (19), Armijo fails). -/
theorem ga_ungated_rejects (k : ℕ) :
    ¬ Acceptable (cmP.strategy cmP.openRegion) (1 / 2) gaD (gaSeq k) 1 := by
  have hsw : cmP.switching (curM gaD (gaSeq k)) (gaD.model (gaSeq k).x 1) 1 := by
    rw [cmP_switching_iff, ga_curM]; simp [gaD, LSData.ofSlope, gaMeas]; norm_num
  rintro (⟨_, _, harm⟩ | ⟨_, hns, _⟩)
  · have h : (trialM gaD (gaSeq k) 1).φ ≤ (curM gaD (gaSeq k)).φ +
        1 / 2 * gaD.model (gaSeq k).x 1 := harm
    rw [ga_trial, ga_curM] at h
    simp [gaD, LSData.ofSlope, gaMeas] at h
    linarith
  · exact hns hsw

/-- **The gated schemas fire on `ga`**: T1 at every commit and no cycling. -/
theorem ga_fires :
    (∀ k, (curM gaD (gaSeq (k + 1))).pair ∉ (gaSeq (k + 1)).s ∧
      (curM gaD (gaSeq (k + 1))).θ < cmP.θmax) ∧
    ¬ ∃ K p, 0 < p ∧ ∀ k ≥ K,
      (curM gaD (gaSeq (k + p))).pair = (curM gaD (gaSeq k)).pair := by
  have hrun := lrun_toS cmP (1 / 2) _ (S := ⟨0, 0, fun x _ => x, fun _ => True⟩) ga_run
  have h0 : FilterInit cmP gaD (gaSeq 0) := by
    refine ⟨rfl, ?_⟩
    rw [ga_curM]; simp [gaMeas, cmP]; norm_num
  refine ⟨fun k => (v021SG_T1 cmP (1 / 2) gaD (by norm_num) (fun _ => one_pos)
    (fun _ _ _ h => h.elim) hrun h0 k).2.2 rfl, ?_⟩
  exact v021SG_no_cycle cmP (1 / 2) gaD (by norm_num) (by norm_num) (by norm_num)
    (fun _ => one_pos) hrun ⟨0, fun _ _ => rfl⟩
    (fun k h0 => by rw [ga_curM] at h0; simp [gaMeas] at h0)

/-! ## `gc`: a run that crosses θ_min -/

noncomputable def gcMeas (n : ℕ) : Meas := ⟨(1 / 2) ^ (n + 1), (1 / 2) ^ n, by positivity⟩

noncomputable def gcSlope (n : ℕ) : ℝ := -(1 / 2) ^ n

noncomputable def gcD : LSData ℕ := LSData.ofSlope gcMeas (fun n _ => n + 1) gcSlope

/-- The filter from commit 1 on: `F_0` and the region of the point `0`. -/
noncomputable def gcF : Set (ℝ × ℝ) := cmP.F0 ∪ cmP.openRegion (gcMeas 0)

noncomputable def gcSeq (k : ℕ) : FSt ℕ := ⟨k, if k = 0 then cmP.F0 else gcF⟩

theorem gc_curM (k : ℕ) : curM gcD (gcSeq k) = gcMeas k := by
  simp [curM, gcD, LSData.ofSlope, gcSeq]

theorem gc_trial (k : ℕ) (α : ℝ) : trialM gcD (gcSeq k) α = gcMeas (k + 1) := by
  simp [trialM, gcD, LSData.ofSlope, gcSeq]

theorem gc_notin (n : ℕ) : (gcMeas (n + 2)).pair ∉ gcF := by
  have h : (1 / 2 : ℝ) ^ (n + 3) ≤ 1 / 8 := by
    calc (1 / 2 : ℝ) ^ (n + 3) ≤ (1 / 2) ^ 3 :=
          pow_le_pow_of_le_one (by norm_num) (by norm_num) (by omega)
      _ = 1 / 8 := by norm_num
  rintro (hin | hin)
  · simp only [Meas.pair, gcMeas, cmP_F0, Set.mem_ofPred_eq] at hin; linarith
  · simp only [Meas.pair, gcMeas, cmP_openRegion, Set.mem_ofPred_eq] at hin; norm_num at hin
    linarith [hin.1]

/-- Commit 0 is a gated h-type accept (gate closed, (19) holds), commits `n ≥ 1` gated f-type
accepts (gate open). -/
theorem gc_run :
    LRun cmP (1 / 2) (gcD.gated (some (1 / 4))) (1 / 2) (fun _ => 1) (fun _ => 1)
      (fun _ _ _ => False) (fun _ => none) gcSeq := by
  intro k
  rcases k with _ | n
  · have hst : gcSeq 1 = ⟨(gcD.gated (some (1 / 4))).trial (gcSeq 0).x (1 * (1 / 2) ^ 0),
        (gcSeq 0).s ∪ cmP.openRegion (curM (gcD.gated (some (1 / 4))) (gcSeq 0))⟩ := by
      simp [gcSeq, gcF, LSData.gated, gcD, LSData.ofSlope, curM]
    rw [hst]
    refine Commit.ladderH _ 0 (Or.inl rfl) (fun i hi => absurd hi (Nat.not_lt_zero i))
      ⟨?_, ?_, ?_⟩
    · show (trialM gcD (gcSeq 0) (1 * (1 / 2) ^ 0)).pair ∉ (gcSeq 0).s
      rw [gc_trial]
      simp [gcSeq, Meas.pair, gcMeas, cmP_F0]; norm_num
    · rw [pow_zero, mul_one]
      intro hs
      have h1 := ((gated_switching_iff cmP gcD (1 / 4) (gcSeq 0).x zero_le_one).mp hs).1
      simp only [gateOpen, gcD, LSData.ofSlope, gcMeas, gcSeq] at h1
      norm_num at h1
    · show cmP.suffRed (curM gcD (gcSeq 0)) (trialM gcD (gcSeq 0) (1 * (1 / 2) ^ 0))
      rw [gc_trial, gc_curM]
      left; simp [gcMeas, cmP]; norm_num
  · have hst : gcSeq (n + 2) = ⟨(gcD.gated (some (1 / 4))).trial (gcSeq (n + 1)).x
        (1 * (1 / 2) ^ 0), (gcSeq (n + 1)).s⟩ := by
      simp [gcSeq, LSData.gated, gcD, LSData.ofSlope]
    have hθ : (gcD.meas (gcSeq (n + 1)).x).θ ≤ 1 / 4 := by
      simp only [gcD, LSData.ofSlope, gcSeq, gcMeas]
      calc (1 / 2 : ℝ) ^ (n + 1 + 1) ≤ (1 / 2) ^ 2 :=
            pow_le_pow_of_le_one (by norm_num) (by norm_num) (by omega)
        _ = 1 / 4 := by norm_num
    have hmod := gated_model_of_open gcD hθ (1 * (1 / 2) ^ 0)
    rw [hst]
    refine Commit.ladderF _ 0 (Or.inl rfl) (fun i hi => absurd hi (Nat.not_lt_zero i))
      ⟨?_, ?_, ?_⟩
    · show (trialM gcD (gcSeq (n + 1)) (1 * (1 / 2) ^ 0)).pair ∉ (gcSeq (n + 1)).s
      rw [gc_trial]
      simp only [gcSeq, Nat.add_one_ne_zero, ↓reduceIte]
      exact gc_notin n
    · show cmP.switching (curM gcD (gcSeq (n + 1)))
        ((gcD.gated (some (1 / 4))).model (gcSeq (n + 1)).x (1 * (1 / 2) ^ 0)) _
      rw [hmod, cmP_switching_iff, gc_curM]
      simp only [gcD, LSData.ofSlope, gcSlope, gcSeq, gcMeas]
      have hp : (0:ℝ) < (1 / 2) ^ (n + 1) := by positivity
      have hp1 : ((1:ℝ) / 2) ^ (n + 1) ≤ 1 := pow_le_one₀ (by norm_num) (by norm_num)
      have hs : ((1:ℝ) / 2) ^ (n + 1 + 1) = (1 / 2) ^ (n + 1) * (1 / 2) := pow_succ _ _
      rw [hs]
      constructor
      · norm_num
      · norm_num; nlinarith
    · show (trialM gcD (gcSeq (n + 1)) (1 * (1 / 2) ^ 0)).φ ≤ (curM gcD (gcSeq (n + 1))).φ +
        1 / 2 * (gcD.gated (some (1 / 4))).model (gcSeq (n + 1)).x (1 * (1 / 2) ^ 0)
      rw [hmod, gc_trial, gc_curM]
      simp only [gcD, LSData.ofSlope, gcSlope, gcSeq, gcMeas]
      have hs : ((1:ℝ) / 2) ^ (n + 1 + 1) = (1 / 2) ^ (n + 1) * (1 / 2) := pow_succ _ _
      rw [hs]; norm_num; linarith

/-- At commit 0 the UNGATED rule classifies the trial f-type (no filter augmentation): the gate
changes the run. -/
theorem gc_ungated_fstep0 : FStep (cmP.strategy cmP.openRegion) (1 / 2) gcD (gcSeq 0) 1 := by
  refine ⟨?_, ?_, ?_⟩
  · show (trialM gcD (gcSeq 0) 1).pair ∉ (gcSeq 0).s
    rw [gc_trial]; simp [gcSeq, Meas.pair, gcMeas, cmP_F0]; norm_num
  · show cmP.switching (curM gcD (gcSeq 0)) (gcD.model (gcSeq 0).x 1) 1
    rw [cmP_switching_iff, gc_curM]; simp [gcD, LSData.ofSlope, gcSlope, gcSeq, gcMeas]; norm_num
  · show (trialM gcD (gcSeq 0) 1).φ ≤ (curM gcD (gcSeq 0)).φ + 1 / 2 * gcD.model (gcSeq 0).x 1
    rw [gc_trial, gc_curM]; simp [gcD, LSData.ofSlope, gcSlope, gcSeq, gcMeas]; norm_num

/-- **The gated schemas fire on `gc`**: T1, no cycling and `θ → 0`, every hypothesis discharged
(`hfin` with `K = 0`, IL1 with `L = 0`, IL3 with `M = 1`). -/
theorem gc_fires :
    (∀ k, (curM gcD (gcSeq (k + 1))).pair ∉ (gcSeq (k + 1)).s ∧
      (curM gcD (gcSeq (k + 1))).θ < cmP.θmax) ∧
    (¬ ∃ K p, 0 < p ∧ ∀ k ≥ K,
      (curM gcD (gcSeq (k + p))).pair = (curM gcD (gcSeq k)).pair) ∧
    Tendsto (hSeq gcD gcSeq) atTop (𝓝 0) := by
  have hrun := lrun_toS cmP (1 / 2) _ (S := ⟨0, 0, fun x _ => x, fun _ => True⟩) gc_run
  have h0 : FilterInit cmP gcD (gcSeq 0) := by
    refine ⟨rfl, ?_⟩
    rw [gc_curM]; simp [gcMeas, cmP]; norm_num
  refine ⟨fun k => (v021SG_T1 cmP (1 / 2) gcD (by norm_num) (fun _ => one_pos)
    (fun _ _ _ h => h.elim) hrun h0 k).2.2 rfl, ?_, ?_⟩
  · exact v021SG_no_cycle cmP (1 / 2) gcD (by norm_num) (by norm_num) (by norm_num)
      (fun _ => one_pos) hrun ⟨0, fun _ _ => rfl⟩
      (fun k h0 => by rw [gc_curM] at h0; simp [gcMeas] at h0)
  · refine v021SG_theta_tendsto cmP (1 / 2) gcD (by norm_num) one_pos
      (LSData.ofSlope_linear _ _ _) (by norm_num) (fun _ => one_pos) (fun _ _ _ h => h.elim)
      hrun h0 ⟨0, fun _ _ => rfl⟩ ⟨0, fun k => ?_⟩ (fun k => ?_)
    · rw [gc_curM]; simp [gcMeas]
    · simp only [gcSlope, abs_neg, gcSeq]
      rw [abs_of_pos (by positivity)]
      exact pow_le_one₀ (by norm_num) (by norm_num)

/-! ## The review's counterexample (F1/F2), formalized -/

/-- Points: `0` the current point `(θ, φ) = (1, 0)`, `1` the first trial `(1, 0)`, `2` the
corrected point `(1, −1/4)`. -/
noncomputable def rvMeas (n : ℕ) : Meas := if n = 2 then ⟨1, -1 / 4, zero_le_one⟩ else ⟨1, 0, zero_le_one⟩

noncomputable def rvD : LSData ℕ := LSData.ofSlope rvMeas (fun _ _ => 1) (fun _ => -2)

def rvSt : FSt ℕ := ⟨0, ∅⟩

noncomputable def rvS : SocRule ℕ := ⟨1, 99 / 100, fun _ _ => 2, fun _ => True⟩

theorem rv_curM : curM rvD rvSt = ⟨1, 0, zero_le_one⟩ := by
  simp [curM, rvD, LSData.ofSlope, rvMeas, rvSt]

theorem rv_sw : cmP.switching (curM rvD rvSt) (rvD.model rvSt.x 1) 1 := by
  rw [cmP_switching_iff, rv_curM]; simp [rvD, LSData.ofSlope]

theorem rv_rej0 : ¬ Acceptable (cmP.strategy cmP.openRegion) (1 / 10) rvD rvSt 1 := by
  rintro (⟨_, _, harm⟩ | ⟨_, hns, _⟩)
  · have h : (trialM rvD rvSt 1).φ ≤ (curM rvD rvSt).φ + 1 / 10 * rvD.model rvSt.x 1 := harm
    simp [trialM, curM, rvD, LSData.ofSlope, rvMeas, rvSt] at h; norm_num at h
  · exact hns rv_sw

theorem rv_reached : SocReached cmP (1 / 10) rvD (fun _ => 1) rvS rvSt 1 :=
  ⟨le_rfl, le_rfl, ⟨trivial, by simp [socGate, curM, trialM, rvD, LSData.ofSlope, rvMeas, rvSt]⟩,
    fun q h1 h2 => by omega⟩

/-- The gate closes Case I at `θ = 1 > 1/10`, and the corrected point fails (18). -/
theorem rv_gated_reject :
    ¬ AccPt cmP (1 / 10) (rvD.gated (some (1 / 10))) rvSt 1 (rvS.pt rvSt.x 1) := by
  rw [accPt_gated_iff cmP (1 / 10) rvD (1 / 10) rvSt zero_le_one]
  rintro (⟨_, hg, _⟩ | ⟨_, _, hp⟩)
  · have h := hg.1
    simp only [gateOpen, rv_curM] at h; norm_num at h
  · rw [rv_curM] at hp
    simp [FilterParams.suffRed, rvS, rvD, LSData.ofSlope, rvMeas, cmP] at hp
    norm_num at hp

/-- **RULE-LEVEL: the review's F1/F2 trace.** Ungated (W&B05 (9)), the corrected point is an SOC
accept (`LSOut.soc`) and an f-type `CommitS.socF` commit; with the gate at `θ_min = 1/10` (WB06
A-5.4/A-5.8, Case II at `θ = 1`), no outcome of the line search is an SOC accept and no unlabelled
gated `CommitS` commit reaches the corrected point. Exact reals (rule 7). -/
theorem review_soc_counterexample :
    (∃ o : LSOut cmP (1 / 10) rvD (1 / 2) (fun _ => 1) (fun _ => 1 / 4) rvS rvSt, o.IsSoc) ∧
    CommitS cmP (1 / 10) rvD (1 / 2) (fun _ => 1) (fun _ => 1 / 4) rvS (fun _ _ _ => False)
      none rvSt ⟨2, ∅⟩ ∧
    (∀ o : LSOut cmP (1 / 10) (rvD.gated (some (1 / 10))) (1 / 2) (fun _ => 1) (fun _ => 1 / 4)
      rvS rvSt, ¬ o.IsSoc) ∧
    ∀ s', ¬ CommitS cmP (1 / 10) (rvD.gated (some (1 / 10))) (1 / 2) (fun _ => 1)
      (fun _ => 1 / 4) rvS (fun _ _ _ => False) none rvSt ⟨2, s'⟩ := by
  have hacc : AccPt cmP (1 / 10) rvD rvSt 1 (rvS.pt rvSt.x 1) := by
    left
    refine ⟨fun h => h, rv_sw, ?_⟩
    show (rvMeas 2).φ ≤ (curM rvD rvSt).φ + 1 / 10 * rvD.model rvSt.x 1
    rw [rv_curM]; simp [rvMeas, rvD, LSData.ofSlope]; norm_num
  refine ⟨⟨.soc 1 rv_rej0 rv_reached ⟨trivial, hacc⟩, trivial⟩, ?_, ?_, ?_⟩
  · obtain ⟨hm, hsw, harm⟩ := hacc.resolve_right (fun h => h.2.1 rv_sw)
    exact CommitS.socF rvSt 1 rv_rej0 rv_reached hm hsw harm trivial
  · intro o ho
    cases o with
    | soc p _ hreach hacc' =>
      have hp : p = 1 := by have := hreach.1; have := hreach.2.1; simp [rvS] at *; omega
      subst hp
      exact rv_gated_reject hacc'.2
    | _ => exact ho.elim
  · intro s' h
    rcases commitSG_none_cases cmP (1 / 10) rvD (fun _ => zero_le_one) h with hc | ⟨p, -, -, -, hθ, -⟩ |
      ⟨p, hreach, -, hm, hns, hp, heq⟩
    · rcases commit_none_cases cmP (1 / 10) _ hc with ⟨j, -, -, heq⟩ | ⟨j, -, -, heq⟩ |
        ⟨y, -, -, -, hp, heq⟩
      · have := congrArg St.x heq; simp [LSData.gated, rvD, LSData.ofSlope, rvSt] at this
      · have := congrArg St.x heq; simp [LSData.gated, rvD, LSData.ofSlope, rvSt] at this
      · have hy : y = 2 := (congrArg St.x heq).symm
        subst hy
        have hp' : cmP.suffRed (curM rvD rvSt) (rvD.meas 2) := hp
        rw [rv_curM] at hp'
        simp [FilterParams.suffRed, rvD, LSData.ofSlope, rvMeas, cmP] at hp'
        norm_num at hp'
    · rw [rv_curM] at hθ; norm_num at hθ
    · have hp1 : p = 1 := by have := hreach.1; have := hreach.2.1; simp [rvS] at *; omega
      subst hp1
      rw [rv_curM] at hp
      simp [FilterParams.suffRed, rvS, rvD, LSData.ofSlope, rvMeas, cmP] at hp
      norm_num at hp

end GateConsistency

end IpmV021

end GlobalizationProofs
