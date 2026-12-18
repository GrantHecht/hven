import GlobalizationProofs.IpmV021Gated
import GlobalizationProofs.IpmV021A7Consistency

/-!
# Consistency models (PROCESS rule 5) for the stricter (gated) filter update

**Status: PROVED; REVIEWED 2026-12-17 (independent review, signed off, no blocking finding; PROCESS rule 2; `GlobalizationProofs/README.md`, review record 2026-12-17, stricter filter update).** Class: RULE-LEVEL — concrete commits and runs of
the abstract relations `IpmV021Gated.CommitGated` and `IpmV021A7.CommitA7`, not solver runs.

Data of `IpmV021A7Consistency` (filter constants `Consistency.cmP`; `r = 1/2`, `αtop ≡ 1`,
`θ_min = 1/4` unless stated; every point evaluable).

* **Where the rules differ** (`gc_rules_differ`). The `gc` data at commit 0: `θ = 1/2 > 1/4`
  (gate closed), the first trial is accepted by (18), and (19) and (20) both hold at it. The
  stricter rule augments the filter (every unlabelled stricter commit from this state does,
  `commitGated_closed_aug`); A-7 keeps it (every unlabelled `CommitA7` commit from this state
  does, `gc_A7_keeps`); the two filters differ (`gc_region_new`).
* **Where the rules agree** (`gc_rules_agree`). The `gc` data at commit 1: `θ = 1/4 ≤ θ_min`
  (gate open), a Case-I step ((19), (20)). Both rules keep the filter; the commit is a commit of
  both relations (`commitA7_open_commitK`, `commitK_open_commitA7`). Also an accepted
  second-order correction at an open gate (`so_commitGated`, `θ_min = 2`), kept by both, reached
  by the gated line search (`so_lsOut_commitGated`).
* **A run of the stricter rule that crosses θ_min** (`gcG_run`, `gcG_fires`). The `gc` data with
  the filter augmented at commit 0 and kept from commit 1 on. The T1, no-cycle and `θ → 0`
  schemas of the stricter rule fire, every hypothesis discharged.

**Not exercised.** Backtracking (every commit is the first rung; trials do not depend on `α`:
DEGENERATE in that sense), `θ = 0`, exceptions, restoration, an SOC accept at a closed gate,
`socAug`, `v021G_theorem2` (no formal `CritData` witness, as for `v021A_theorem2`). Exact reals
(rule 7).
-/

namespace GlobalizationProofs

namespace IpmV021

namespace GatedConsistency

open Filter Topology LSTerm SocCommit Gate A7 Gated Consistency A7Consistency

/-! ## Where the rules differ: a closed-gate step with (19) and (20) -/

/-- The filter after the stricter rule's commit 0 on `gc`: `F_0` and the region of the point 0. -/
noncomputable def gcF : Set (ℝ × ℝ) := cmP.F0 ∪ cmP.openRegion (gcMeas 0)

/-- The augmented filter is a different filter: it contains `(1, 1)`, `F_0` does not. -/
theorem gc_region_new : gcF ≠ cmP.F0 := by
  intro h
  have hin : ((1 : ℝ), (1 : ℝ)) ∈ gcF := by
    right
    rw [cmP_openRegion]
    simp only [gcMeas, Set.mem_ofPred_eq]
    norm_num
  rw [h, cmP_F0] at hin
  simp only [Set.mem_ofPred_eq] at hin
  norm_num at hin

/-- From the `gc` state 0 every unlabelled `CommitA7` commit keeps the filter: the first trial is
accepted (`gc_acc 0`) and A-7's test holds on it (`gc_keep 0`), so no other constructor applies. -/
theorem gc_A7_keeps {st' : FSt ℕ}
    (h : CommitA7 cmP (1 / 2) gcD (1 / 4) (1 / 2) (fun _ => 1) (fun _ => 1) gS
      (fun _ _ _ => False) none (gcSeq 0) st') :
    st'.s = cmP.F0 := by
  have h0 := gc_acc 0
  have h1 : AccG cmP (1 / 2) gcD (1 / 4) gS (gcSeq 0) 1 := by
    have h := gc_acc 0
    rwa [pow_zero, mul_one] at h
  cases h with
  | ladderKeep => rfl
  | socKeep => rfl
  | ladderAug _ j _ hfirst _ hk =>
    rcases Nat.eq_zero_or_pos j with rfl | hj
    · exact absurd (gc_keep 0) hk
    · exact absurd h0 (hfirst 0 hj)
  | restore _ y _ hrej => exact absurd h0 (hrej 0 (Or.inl rfl))
  | socAug _ p hrej0 => exact absurd h1 hrej0

/-- The stricter rule's commit 0 on `gc`: the first rung, accepted by (18) at a closed gate,
augmented. -/
theorem gc_gated_commit0 :
    CommitGated cmP (1 / 2) gcD (1 / 4) (1 / 2) (fun _ => 1) (fun _ => 1) gS
      (fun _ _ _ => False) none (gcSeq 0) ⟨1, gcF⟩ := by
  have hst : (⟨1, gcF⟩ : FSt ℕ) = ⟨gcD.trial (gcSeq 0).x (1 * (1 / 2) ^ 0),
      (gcSeq 0).s ∪ cmP.openRegion (curM gcD (gcSeq 0))⟩ := by
    simp [gcF, gcSeq, gcD, LSData.ofSlope, curM]
  rw [hst]
  exact CommitK.ladderAug _ 0 (Or.inl rfl) (fun i hi => absurd hi (Nat.not_lt_zero i))
    (gc_acc 0) (caseIKeep_closed gc_closed)

/-- **RULE-LEVEL: the two rules differ on a step accepted above θ_min with (19) and (20).** At
the `gc` state 0 (`θ = 1/2 > θ_min = 1/4`) the first trial is accepted and A-7's test holds on
it. The stricter rule commits it with the filter augmented, and every unlabelled stricter commit
from this state augments; `CommitA7` commits it with the filter kept, and every unlabelled
`CommitA7` commit from this state keeps; the two filters differ. Exact reals (rule 7). -/
theorem gc_rules_differ :
    (1 / 4 : ℝ) < (curM gcD (gcSeq 0)).θ ∧
    AccG cmP (1 / 2) gcD (1 / 4) gS (gcSeq 0) (1 * (1 / 2) ^ 0) ∧
    A7Keep cmP (1 / 2) gcD (gcSeq 0) (1 * (1 / 2) ^ 0)
      (gcD.trial (gcSeq 0).x (1 * (1 / 2) ^ 0)) ∧
    CommitGated cmP (1 / 2) gcD (1 / 4) (1 / 2) (fun _ => 1) (fun _ => 1) gS
      (fun _ _ _ => False) none (gcSeq 0) ⟨1, gcF⟩ ∧
    CommitA7 cmP (1 / 2) gcD (1 / 4) (1 / 2) (fun _ => 1) (fun _ => 1) gS
      (fun _ _ _ => False) none (gcSeq 0) ⟨1, cmP.F0⟩ ∧
    (∀ st', CommitGated cmP (1 / 2) gcD (1 / 4) (1 / 2) (fun _ => 1) (fun _ => 1) gS
      (fun _ _ _ => False) none (gcSeq 0) st' → st'.s = gcF) ∧
    (∀ st', CommitA7 cmP (1 / 2) gcD (1 / 4) (1 / 2) (fun _ => 1) (fun _ => 1) gS
      (fun _ _ _ => False) none (gcSeq 0) st' → st'.s = cmP.F0) ∧
    gcF ≠ cmP.F0 := by
  refine ⟨gc_closed, gc_acc 0, gc_keep 0, gc_gated_commit0, gc_run 0, fun st' h => ?_,
    fun st' h => gc_A7_keeps h, gc_region_new⟩
  rw [commitGated_closed_aug gc_closed h, gc_curM]
  rfl

/-! ## Where the rules agree: an open-gate Case-I step -/

/-- **RULE-LEVEL: the two rules agree on an open-gate Case-I step.** At the `gc` state 1
(`θ = 1/4 ≤ θ_min`) the first trial satisfies (19) and (20); the commit keeping the filter is a
commit of both relations. Exact reals (rule 7). -/
theorem gc_rules_agree :
    (curM gcD (gcSeq 1)).θ ≤ 1 / 4 ∧
    CaseIKeep cmP (1 / 2) gcD (1 / 4) (gcSeq 1) (1 * (1 / 2) ^ 0)
      (gcD.trial (gcSeq 1).x (1 * (1 / 2) ^ 0)) ∧
    CommitGated cmP (1 / 2) gcD (1 / 4) (1 / 2) (fun _ => 1) (fun _ => 1) gS
      (fun _ _ _ => False) none (gcSeq 1) (gcSeq 2) ∧
    CommitA7 cmP (1 / 2) gcD (1 / 4) (1 / 2) (fun _ => 1) (fun _ => 1) gS
      (fun _ _ _ => False) none (gcSeq 1) (gcSeq 2) ∧
    (gcSeq 2).s = (gcSeq 1).s :=
  ⟨gc_open 0, ⟨⟨gc_open 0, gc_sw 1⟩, gc_arm 1⟩,
    commitA7_open_commitK (keepBetween_caseI cmP (1 / 2) gcD (1 / 4)) (gc_open 0) (gc_run 1),
    gc_run 1, rfl⟩

/-- **An accepted second-order correction at an open gate, kept by the stricter rule too**
(`θ_min = 2`, gate open at `θ = 1`): `so_commit` is a `CommitGated` commit. -/
theorem so_commitGated :
    CommitGated cmP (1 / 10) rvD 2 (1 / 2) (fun _ => 1) (fun _ => 1 / 4) rvS (fun _ _ _ => False)
      none rvSt ⟨2, ∅⟩ :=
  commitA7_open_commitK (keepBetween_caseI cmP (1 / 10) rvD 2) so_open so_commit

/-- The gated line search on the same data ends in an SOC accept, and the bridge gives a
`CommitGated` commit. -/
theorem so_lsOut_commitGated :
    ∃ o : LSOut cmP (1 / 10) (rvD.gated (some 2)) (1 / 2) (fun _ => 1) (fun _ => 1 / 4) rvS rvSt,
      o.IsSoc ∧ ∃ st', CommitGated cmP (1 / 10) rvD 2 (1 / 2) (fun _ => 1) (fun _ => 1 / 4) rvS
        (fun _ _ _ => False) none rvSt st' := by
  obtain ⟨o, ho⟩ := so_lsOut
  refine ⟨o, ho, lsOut_commitGated (by norm_num) zero_le_one o ?_⟩
  cases o with
  | soc => exact fun h => h
  | _ => exact ho.elim

/-! ## A run of the stricter rule that crosses θ_min -/

/-- The `gc` states under the stricter rule: the filter is `F_0`, then `gcF` from commit 1 on. -/
noncomputable def gcGSeq : ℕ → FSt ℕ
  | 0 => ⟨0, cmP.F0⟩
  | k + 1 => ⟨k + 1, gcF⟩

theorem gcGSeq_x (k : ℕ) : (gcGSeq k).x = k := by cases k <;> rfl

theorem gcG_curM (k : ℕ) : curM gcD (gcGSeq k) = gcMeas k := by
  simp [curM, gcD, LSData.ofSlope, gcGSeq_x]

theorem gcF_notin (n : ℕ) : (gcMeas (n + 2)).pair ∉ gcF := by
  have h : (1 / 2 : ℝ) ^ (n + 3) ≤ 1 / 8 := by
    calc (1 / 2 : ℝ) ^ (n + 3) ≤ (1 / 2) ^ 3 :=
          pow_le_pow_of_le_one (by norm_num) (by norm_num) (by omega)
      _ = 1 / 8 := by norm_num
  rintro (hin | hin)
  · simp only [Meas.pair, gcMeas, cmP_F0, Set.mem_ofPred_eq] at hin; linarith
  · rw [cmP_openRegion] at hin
    simp only [Meas.pair, gcMeas, Set.mem_ofPred_eq] at hin
    norm_num at hin
    linarith [hin.1]

/-- Commit 0 augments (`gc_gated_commit0`); commits `n ≥ 1` are first-rung Case-I accepts at an
open gate, kept. -/
theorem gcG_run :
    LRunGated cmP (1 / 2) gcD (1 / 4) (1 / 2) (fun _ => 1) (fun _ => 1) gS (fun _ _ _ => False)
      (fun _ => none) gcGSeq := by
  intro k
  rcases k with _ | n
  · exact gc_gated_commit0
  · have hst : gcGSeq (n + 1 + 1) = ⟨gcD.trial (gcGSeq (n + 1)).x (1 * (1 / 2) ^ 0),
        (gcGSeq (n + 1)).s⟩ := by
      simp [gcGSeq, gcD, LSData.ofSlope]
    have hnot : (trialM gcD (gcGSeq (n + 1)) (1 * (1 / 2) ^ 0)).pair ∉ (gcGSeq (n + 1)).s := by
      have h : trialM gcD (gcGSeq (n + 1)) (1 * (1 / 2) ^ 0) = gcMeas (n + 2) := by
        simp [trialM, gcD, LSData.ofSlope, gcGSeq]
      rw [h]
      exact gcF_notin n
    have hg : cmP.gswitching (some (1 / 4)) (curM gcD (gcGSeq (n + 1)))
        (gcD.model (gcGSeq (n + 1)).x (1 * (1 / 2) ^ 0)) (1 * (1 / 2) ^ 0) :=
      ⟨gc_open n, gc_sw (n + 1)⟩
    have harm : armijo (1 / 2) (curM gcD (gcGSeq (n + 1)))
        (gcD.meas (gcD.trial (gcGSeq (n + 1)).x (1 * (1 / 2) ^ 0)))
        (gcD.model (gcGSeq (n + 1)).x (1 * (1 / 2) ^ 0)) := gc_arm (n + 1)
    rw [hst]
    exact CommitK.ladderKeep _ 0 (Or.inl rfl) (fun i hi => absurd hi (Nat.not_lt_zero i))
      ⟨trivial, Or.inl ⟨hnot, hg, harm⟩⟩ ⟨hg, harm⟩

theorem gcG_init : FilterInit cmP gcD (gcGSeq 0) := by
  refine ⟨rfl, ?_⟩
  rw [gcG_curM]; simp [gcMeas, cmP]; norm_num

/-- **The stricter rule's schemas fire on `gcG`**: T1, no cycling and `θ → 0`, every hypothesis
discharged (`hfin` with `K = 0`, IL1 with `L = 0`, IL3 with `M = 1`, `θ_min = 1/4 ≥ 0`). -/
theorem gcG_fires :
    (∀ k, (curM gcD (gcGSeq (k + 1))).pair ∉ (gcGSeq (k + 1)).s ∧
      (curM gcD (gcGSeq (k + 1))).θ < cmP.θmax) ∧
    (¬ ∃ K p, 0 < p ∧ ∀ k ≥ K,
      (curM gcD (gcGSeq (k + p))).pair = (curM gcD (gcGSeq k)).pair) ∧
    Tendsto (hSeq gcD gcGSeq) atTop (𝓝 0) := by
  refine ⟨fun k => (v021G_T1 (P := cmP) (η := 1 / 2) (D := gcD) (fun _ _ _ h => h.elim) gcG_run
    gcG_init k).2.2 rfl, ?_, ?_⟩
  · exact v021G_no_cycle (P := cmP) (η := 1 / 2) (D := gcD) (θmin := 1 / 4) (r := 1 / 2)
      (by norm_num) (by norm_num) (by norm_num) (fun _ => one_pos) gcG_run ⟨0, fun _ _ => rfl⟩
      (fun k h0 => by rw [gcG_curM] at h0; simp [gcMeas] at h0)
  · refine v021G_theta_tendsto (P := cmP) (η := 1 / 2) (D := gcD) (θmin := 1 / 4) (r := 1 / 2)
      (by norm_num) (by norm_num) one_pos (LSData.ofSlope_linear _ _ _) (by norm_num)
      (fun _ => one_pos) (fun _ _ _ h => h.elim) gcG_run gcG_init ⟨0, fun _ _ => rfl⟩
      ⟨0, fun k => ?_⟩ (fun k => ?_)
    · rw [gcG_curM]; simp [gcMeas]
    · simp only [gcSlope, abs_neg, gcGSeq_x]
      rw [abs_of_pos (by positivity)]
      exact pow_le_one₀ (by norm_num) (by norm_num)

end GatedConsistency

end IpmV021

end GlobalizationProofs
