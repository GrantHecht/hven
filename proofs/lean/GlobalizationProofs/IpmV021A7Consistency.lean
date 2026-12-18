import GlobalizationProofs.IpmV021A7

/-!
# Consistency models (PROCESS rule 5) for the conformed v0.2.1 rule (WB06 A-7)

**Status: PROVED; REVIEWED 2026-12-17 (independent review, signed off, no blocking finding; six wording points fixed in the repair commit; PROCESS rule 2; `GlobalizationProofs/README.md`, review record 2026-12-17).** Repair round 2 (2026-12-17); replaces
`IpmV021GateConsistency` (whose runs were runs of the removed augment-on-every-Case-II
relations). Class: RULE-LEVEL — concrete runs and commits of `IpmV021A7.CommitA7`, not solver
runs.

Filter constants of `Consistency.cmP` (`γ_θ = γ_φ = 1/2`, `δ = 1`, `s_θ = 2`, `s_φ = 1`,
`θ_max = 10`), so (19) at `α` reads `m < 0 ∧ θ² < −m`. Ladder `r = 1/2`, `αtop ≡ 1`,
`θ_min = 1/4` unless stated. Every point is evaluable (`gS`, `rvS`: `ev = True`).

* **`gc` — gate CLOSED with the filter UNCHANGED (the new case), then gate OPEN f-type.**
  `(θ, φ) = (2^{−(n+1)}, 2^{−n})`, slope `−2^{−n}`, `η = 1/2`. Commit 0 (`θ = 1/2 > 1/4`): the
  gate is closed, the trial is accepted by (18) ((8a) with equality), and (19) and (20) hold
  (Armijo with equality), so A-7 leaves the filter at `F_0` (`gc_commit0_closed_keep`; under the
  removed relation it was augmented). Commits `n ≥ 1` (`θ ≤ 1/4`): Case I f-type accepts. The
  T1, no-cycle and `θ → 0` schemas fire (`gc_fires`).
* **`ga` — gate CLOSED with augmentation.** `(θ, φ) = (1/2, −n/4)`, trial `n ↦ n + 1`, slope `−1`,
  `η = 1/2`. Every commit is accepted by (18) ((8b) with equality) at a closed gate; (19) holds
  and (20) fails, so A-7 augments. T1 and no-cycle fire (`ga_fires`); `θ → 0` does not apply
  (`φ` is unbounded below, IL1 fails), as it must on a run that never crosses θ_min.
* **`ho` — gate OPEN, h-type.** One commit at `θ = 1/8 ≤ 1/4` with a zero model value: ¬(19),
  (18) with equality, the filter augmented (`ho_commit`).
* **`so` — an accepted second-order correction.** The review's F1/F2 data at `θ_min = 2`
  (gate open at `θ = 1`): the line search ends in an SOC accept (`LSOut.soc` on the gated data)
  and the conformed commit keeps the filter (`so_lsOut`, `so_commit`).
* **The review's counterexample (F1/F2)** (`review_soc_counterexample`), now for `CommitA7` at
  `θ_min = 1/10`: ungated, an SOC accept; gated, no line-search outcome is an SOC accept and no
  unlabelled conformed commit reaches the corrected point.

**Not exercised.** Backtracking (every commit is the first rung; trials do not depend on `α`:
DEGENERATE in that sense), `θ = 0`, exceptions, restoration, an SOC accept at a closed gate,
`socAug` (an augmenting second-order-correction accept: only `socKeep` is exercised),
`v021A_theorem2` (no formal `CritData` witness, as for `v021S_theorem2`). Exact reals (rule 7).
-/

namespace GlobalizationProofs

namespace IpmV021

namespace A7Consistency

open Filter Topology LSTerm SocCommit Gate A7 Consistency

/-- Every point evaluable, no correction. -/
def gS : SocRule ℕ := ⟨0, 0, fun x _ => x, fun _ => True⟩

/-! ## `gc`: gate closed with the filter unchanged, then gate open f-type -/

noncomputable def gcMeas (n : ℕ) : Meas := ⟨(1 / 2) ^ (n + 1), (1 / 2) ^ n, by positivity⟩

noncomputable def gcSlope (n : ℕ) : ℝ := -(1 / 2) ^ n

noncomputable def gcD : LSData ℕ := LSData.ofSlope gcMeas (fun n _ => n + 1) gcSlope

/-- The filter stays `F_0`. -/
noncomputable def gcSeq (k : ℕ) : FSt ℕ := ⟨k, cmP.F0⟩

theorem gc_curM (k : ℕ) : curM gcD (gcSeq k) = gcMeas k := by
  simp [curM, gcD, LSData.ofSlope, gcSeq]

theorem gc_trial (k : ℕ) (α : ℝ) : trialM gcD (gcSeq k) α = gcMeas (k + 1) := by
  simp [trialM, gcD, LSData.ofSlope, gcSeq]

theorem gc_next (k : ℕ) :
    gcSeq (k + 1) = ⟨gcD.trial (gcSeq k).x (1 * (1 / 2) ^ 0), (gcSeq k).s⟩ := by
  simp [gcSeq, gcD, LSData.ofSlope]

theorem gc_notin (k : ℕ) : (trialM gcD (gcSeq k) (1 * (1 / 2) ^ 0)).pair ∉ (gcSeq k).s := by
  rw [gc_trial]
  have h : (1 / 2 : ℝ) ^ (k + 1 + 1) ≤ 1 := pow_le_one₀ (by norm_num) (by norm_num)
  simp only [gcSeq, cmP_F0, Meas.pair, gcMeas, Set.mem_ofPred_eq, not_le]
  linarith

/-- (19) at `α = 1` at every iterate: `θ² = 4^{−(k+1)} < 2^{−k} = −m`. -/
theorem gc_sw (k : ℕ) :
    cmP.switching (curM gcD (gcSeq k)) (gcD.model (gcSeq k).x (1 * (1 / 2) ^ 0))
      (1 * (1 / 2) ^ 0) := by
  rw [cmP_switching_iff, gc_curM]
  simp only [gcD, LSData.ofSlope, gcSlope, gcSeq, gcMeas, pow_zero, mul_one, one_mul]
  have hp : (0:ℝ) < (1 / 2) ^ k := by positivity
  have hp1 : ((1:ℝ) / 2) ^ k ≤ 1 := pow_le_one₀ (by norm_num) (by norm_num)
  have hs : ((1:ℝ) / 2) ^ (k + 1) = (1 / 2) ^ k * (1 / 2) := pow_succ _ _
  rw [hs]
  constructor
  · linarith
  · nlinarith

/-- (20) at `α = 1` at every iterate, with equality. -/
theorem gc_arm (k : ℕ) :
    armijo (1 / 2) (curM gcD (gcSeq k)) (gcD.meas (gcD.trial (gcSeq k).x (1 * (1 / 2) ^ 0)))
      (gcD.model (gcSeq k).x (1 * (1 / 2) ^ 0)) := by
  have h := gc_trial k (1 * (1 / 2) ^ 0)
  show (trialM gcD (gcSeq k) (1 * (1 / 2) ^ 0)).φ ≤ (curM gcD (gcSeq k)).φ +
    1 / 2 * gcD.model (gcSeq k).x (1 * (1 / 2) ^ 0)
  rw [h, gc_curM]
  simp only [gcD, LSData.ofSlope, gcSlope, gcSeq, gcMeas, pow_zero, mul_one, one_mul]
  have hs : ((1:ℝ) / 2) ^ (k + 1) = (1 / 2) ^ k * (1 / 2) := pow_succ _ _
  rw [hs]; linarith

theorem gc_keep (k : ℕ) :
    A7Keep cmP (1 / 2) gcD (gcSeq k) (1 * (1 / 2) ^ 0)
      (gcD.trial (gcSeq k).x (1 * (1 / 2) ^ 0)) := ⟨gc_sw k, gc_arm k⟩

theorem gc_open (n : ℕ) : (curM gcD (gcSeq (n + 1))).θ ≤ 1 / 4 := by
  rw [gc_curM]
  simp only [gcMeas]
  calc (1 / 2 : ℝ) ^ (n + 1 + 1) ≤ (1 / 2) ^ 2 :=
        pow_le_pow_of_le_one (by norm_num) (by norm_num) (by omega)
    _ = 1 / 4 := by norm_num

theorem gc_closed : (1 / 4 : ℝ) < (curM gcD (gcSeq 0)).θ := by
  rw [gc_curM]; simp only [gcMeas]; norm_num

/-- Every trial of `gc` is accepted: by Case II at commit 0 (gate closed, (8a) with equality),
by Case I from commit 1 on (gate open, (19) and (20)). -/
theorem gc_acc (k : ℕ) : AccG cmP (1 / 2) gcD (1 / 4) gS (gcSeq k) (1 * (1 / 2) ^ 0) := by
  rcases k with _ | n
  · refine ⟨trivial, Or.inr ⟨gc_notin 0, fun hg => ?_, ?_⟩⟩
    · have h1 : (curM gcD (gcSeq 0)).θ ≤ 1 / 4 := hg.1
      exact absurd h1 (not_le.mpr gc_closed)
    · show cmP.suffRed (curM gcD (gcSeq 0)) (trialM gcD (gcSeq 0) (1 * (1 / 2) ^ 0))
      rw [gc_trial, gc_curM]
      left; simp [gcMeas, cmP]; norm_num
  · exact ⟨trivial, Or.inl ⟨gc_notin _, ⟨gc_open n, gc_sw _⟩, gc_arm _⟩⟩

/-- **Commit 0 is the new case**: the gate is CLOSED (`θ = 1/2 > 1/4`), the trial is accepted
(by Case II, `gc_acc`), A-7's (19) and (20) hold, and the commit leaves the filter at `F_0`. -/
theorem gc_commit0_closed_keep :
    (1 / 4 : ℝ) < (curM gcD (gcSeq 0)).θ ∧
      AccG cmP (1 / 2) gcD (1 / 4) gS (gcSeq 0) (1 * (1 / 2) ^ 0) ∧
      A7Keep cmP (1 / 2) gcD (gcSeq 0) (1 * (1 / 2) ^ 0)
        (gcD.trial (gcSeq 0).x (1 * (1 / 2) ^ 0)) ∧
      (gcSeq 1).s = (gcSeq 0).s :=
  ⟨gc_closed, gc_acc 0, gc_keep 0, rfl⟩

/-- Every commit of `gc` is a first-rung `ladderKeep`. -/
theorem gc_run :
    LRunA7 cmP (1 / 2) gcD (1 / 4) (1 / 2) (fun _ => 1) (fun _ => 1) gS (fun _ _ _ => False)
      (fun _ => none) gcSeq := by
  intro k
  rw [gc_next k]
  exact .ladderKeep _ 0 (Or.inl rfl) (fun i hi => absurd hi (Nat.not_lt_zero i)) (gc_acc k)
    (gc_keep k)

theorem gc_init : FilterInit cmP gcD (gcSeq 0) := by
  refine ⟨rfl, ?_⟩
  rw [gc_curM]; simp [gcMeas, cmP]; norm_num

/-- **The conformed schemas fire on `gc`**: T1, no cycling and `θ → 0`, every hypothesis
discharged (`hfin` with `K = 0`, IL1 with `L = 0`, IL3 with `M = 1`, `θ_min = 1/4 ≥ 0`). -/
theorem gc_fires :
    (∀ k, (curM gcD (gcSeq (k + 1))).pair ∉ (gcSeq (k + 1)).s ∧
      (curM gcD (gcSeq (k + 1))).θ < cmP.θmax) ∧
    (¬ ∃ K p, 0 < p ∧ ∀ k ≥ K,
      (curM gcD (gcSeq (k + p))).pair = (curM gcD (gcSeq k)).pair) ∧
    Tendsto (hSeq gcD gcSeq) atTop (𝓝 0) := by
  refine ⟨fun k => (v021A_T1 (P := cmP) (η := 1 / 2) (D := gcD) (fun _ _ _ h => h.elim) gc_run
    gc_init k).2.2 rfl, ?_, ?_⟩
  · exact v021A_no_cycle (P := cmP) (η := 1 / 2) (D := gcD) (θmin := 1 / 4) (r := 1 / 2)
      (by norm_num) (by norm_num) (by norm_num) (fun _ => one_pos) gc_run ⟨0, fun _ _ => rfl⟩
      (fun k h0 => by rw [gc_curM] at h0; simp [gcMeas] at h0)
  · refine v021A_theta_tendsto (P := cmP) (η := 1 / 2) (D := gcD) (θmin := 1 / 4) (r := 1 / 2)
      (by norm_num) (by norm_num) one_pos (LSData.ofSlope_linear _ _ _) (by norm_num)
      (fun _ => one_pos) (fun _ _ _ h => h.elim) gc_run gc_init ⟨0, fun _ _ => rfl⟩
      ⟨0, fun k => ?_⟩ (fun k => ?_)
    · rw [gc_curM]; simp [gcMeas]
    · simp only [gcSlope, abs_neg, gcSeq]
      rw [abs_of_pos (by positivity)]
      exact pow_le_one₀ (by norm_num) (by norm_num)

/-! ## `ga`: gate closed with augmentation -/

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

/-- Every commit of `ga` is a first-rung `ladderAug`: accepted by (18) at a closed gate, with
(19) holding and (20) failing, so A-7 augments. -/
theorem ga_run :
    LRunA7 cmP (1 / 2) gaD (1 / 4) (1 / 2) (fun _ => 1) (fun _ => 1) gS (fun _ _ _ => False)
      (fun _ => none) gaSeq := by
  intro k
  have hst : gaSeq (k + 1) = ⟨gaD.trial (gaSeq k).x (1 * (1 / 2) ^ 0),
      (gaSeq k).s ∪ cmP.openRegion (curM gaD (gaSeq k))⟩ := by
    simp [gaSeq, gaD, LSData.ofSlope, gaSeq_x, curM]
  rw [hst]
  refine .ladderAug _ 0 (Or.inl rfl) (fun i hi => absurd hi (Nat.not_lt_zero i))
    ⟨trivial, Or.inr ⟨?_, ?_, ?_⟩⟩ ?_
  · show (trialM gaD (gaSeq k) (1 * (1 / 2) ^ 0)).pair ∉ (gaSeq k).s
    rw [pow_zero, mul_one, ga_trial]
    intro hin
    rcases gaSeq_filter k _ hin with h | h
    · simp [gaMeas, Meas.pair] at h; norm_num at h
    · simp only [gaMeas, Meas.pair] at h; push_cast at h; linarith
  · intro hg
    have h1 : (curM gaD (gaSeq k)).θ ≤ 1 / 4 := hg.1
    rw [ga_curM] at h1
    norm_num [gaMeas] at h1
  · show cmP.suffRed (curM gaD (gaSeq k)) (trialM gaD (gaSeq k) (1 * (1 / 2) ^ 0))
    rw [pow_zero, mul_one, ga_trial, ga_curM]
    right
    simp only [gaMeas, cmP]; push_cast; linarith
  · show ¬ A7Keep cmP (1 / 2) gaD (gaSeq k) (1 * (1 / 2) ^ 0)
      (gaD.trial (gaSeq k).x (1 * (1 / 2) ^ 0))
    rw [pow_zero, mul_one]
    rintro ⟨-, harm⟩
    have h : (trialM gaD (gaSeq k) 1).φ ≤ (curM gaD (gaSeq k)).φ +
        1 / 2 * gaD.model (gaSeq k).x 1 := harm
    rw [ga_trial, ga_curM] at h
    simp [gaD, LSData.ofSlope, gaMeas] at h
    linarith

/-- **The conformed schemas fire on `ga`**: T1 at every commit and no cycling. -/
theorem ga_fires :
    (∀ k, (curM gaD (gaSeq (k + 1))).pair ∉ (gaSeq (k + 1)).s ∧
      (curM gaD (gaSeq (k + 1))).θ < cmP.θmax) ∧
    ¬ ∃ K p, 0 < p ∧ ∀ k ≥ K,
      (curM gaD (gaSeq (k + p))).pair = (curM gaD (gaSeq k)).pair := by
  have h0 : FilterInit cmP gaD (gaSeq 0) := by
    refine ⟨rfl, ?_⟩
    rw [ga_curM]; simp [gaMeas, cmP]; norm_num
  refine ⟨fun k => (v021A_T1 (P := cmP) (η := 1 / 2) (D := gaD) (fun _ _ _ h => h.elim) ga_run
    h0 k).2.2 rfl, ?_⟩
  exact v021A_no_cycle (P := cmP) (η := 1 / 2) (D := gaD) (θmin := 1 / 4) (r := 1 / 2)
    (by norm_num) (by norm_num) (by norm_num) (fun _ => one_pos) ga_run ⟨0, fun _ _ => rfl⟩
    (fun k h0 => by rw [ga_curM] at h0; simp [gaMeas] at h0)

/-! ## `ho`: gate open, h-type -/

noncomputable def hoMeas (n : ℕ) : Meas :=
  if n = 0 then ⟨1 / 8, 0, by norm_num⟩ else ⟨1 / 16, 0, by norm_num⟩

noncomputable def hoD : LSData ℕ := LSData.ofSlope hoMeas (fun n _ => n + 1) (fun _ => 0)

noncomputable def hoSt : FSt ℕ := ⟨0, cmP.F0⟩

/-- **One commit at an OPEN gate that is h-type**: `θ = 1/8 ≤ 1/4`, ¬(19) (zero model value),
(18) with equality; A-7 augments the filter. -/
theorem ho_commit :
    (curM hoD hoSt).θ ≤ 1 / 4 ∧
    ¬ cmP.switching (curM hoD hoSt) (hoD.model hoSt.x 1) 1 ∧
    CommitA7 cmP (1 / 2) hoD (1 / 4) (1 / 2) (fun _ => 1) (fun _ => 1) gS (fun _ _ _ => False)
      none hoSt ⟨1, cmP.F0 ∪ cmP.openRegion (hoMeas 0)⟩ := by
  refine ⟨by norm_num [curM, hoD, LSData.ofSlope, hoSt, hoMeas],
    fun hs => absurd hs.1 (by norm_num [hoD, LSData.ofSlope]), ?_⟩
  have hst : (⟨1, cmP.F0 ∪ cmP.openRegion (hoMeas 0)⟩ : FSt ℕ) =
      ⟨hoD.trial hoSt.x (1 * (1 / 2) ^ 0), hoSt.s ∪ cmP.openRegion (curM hoD hoSt)⟩ := by
    simp [hoD, LSData.ofSlope, hoSt, curM]
  rw [hst]
  refine .ladderAug _ 0 (Or.inl rfl) (fun i hi => absurd hi (Nat.not_lt_zero i))
    ⟨trivial, Or.inr ⟨?_, ?_, ?_⟩⟩ ?_
  · show (trialM hoD hoSt (1 * (1 / 2) ^ 0)).pair ∉ hoSt.s
    norm_num [trialM, hoD, LSData.ofSlope, hoSt, hoMeas, Meas.pair, cmP_F0]
  · intro hg
    have h := hg.2.1
    norm_num [hoD, LSData.ofSlope] at h
  · show cmP.suffRed (curM hoD hoSt) (trialM hoD hoSt (1 * (1 / 2) ^ 0))
    refine Or.inl ?_
    norm_num [cmP, curM, trialM, hoD, LSData.ofSlope, hoSt, hoMeas]
  · rintro ⟨hs, -⟩
    exact absurd hs.1 (by norm_num [hoD, LSData.ofSlope])

/-! ## `so`: an accepted second-order correction; the review's counterexample -/

/-- Points: `0` the current point `(θ, φ) = (1, 0)`, `1` the first trial `(1, 0)`, `2` the
corrected point `(1, −1/4)`. -/
noncomputable def rvMeas (n : ℕ) : Meas :=
  if n = 2 then ⟨1, -1 / 4, zero_le_one⟩ else ⟨1, 0, zero_le_one⟩

noncomputable def rvD : LSData ℕ := LSData.ofSlope rvMeas (fun _ _ => 1) (fun _ => -2)

def rvSt : FSt ℕ := ⟨0, ∅⟩

noncomputable def rvS : SocRule ℕ := ⟨1, 99 / 100, fun _ _ => 2, fun _ => True⟩

theorem rv_curM : curM rvD rvSt = ⟨1, 0, zero_le_one⟩ := by
  simp [curM, rvD, LSData.ofSlope, rvMeas, rvSt]

theorem rv_sw : cmP.switching (curM rvD rvSt) (rvD.model rvSt.x 1) 1 := by
  rw [cmP_switching_iff, rv_curM]; simp [rvD, LSData.ofSlope]

theorem rv_harm :
    armijo (1 / 10) (curM rvD rvSt) (rvD.meas (rvS.pt rvSt.x 1)) (rvD.model rvSt.x 1) := by
  show (rvMeas 2).φ ≤ (curM rvD rvSt).φ + 1 / 10 * rvD.model rvSt.x 1
  rw [rv_curM]; simp [rvMeas, rvD, LSData.ofSlope]; norm_num

theorem rv_acc : AccPt cmP (1 / 10) rvD rvSt 1 (rvS.pt rvSt.x 1) :=
  Or.inl ⟨fun h => h, rv_sw, rv_harm⟩

theorem rv_rej0 : ¬ Acceptable (cmP.strategy cmP.openRegion) (1 / 10) rvD rvSt 1 := by
  rintro (⟨_, _, harm⟩ | ⟨_, hns, _⟩)
  · have h : (trialM rvD rvSt 1).φ ≤ (curM rvD rvSt).φ + 1 / 10 * rvD.model rvSt.x 1 := harm
    simp [trialM, curM, rvD, LSData.ofSlope, rvMeas, rvSt] at h; norm_num at h
  · exact hns rv_sw

theorem rv_reached : SocReached cmP (1 / 10) rvD (fun _ => 1) rvS rvSt 1 :=
  ⟨le_rfl, le_rfl, ⟨trivial, by simp [socGate, curM, trialM, rvD, LSData.ofSlope, rvMeas, rvSt]⟩,
    fun q h1 h2 => by omega⟩

/-- At `θ_min = 2` the gate is open at `θ = 1`. -/
theorem so_open : (curM rvD rvSt).θ ≤ 2 := by rw [rv_curM]; norm_num

theorem so_rej0 : ¬ AccG cmP (1 / 10) rvD 2 rvS rvSt 1 :=
  fun h => rv_rej0 ((acceptable_open_iff so_open).mp h.2)

theorem so_reach : SocReachedG cmP (1 / 10) rvD 2 (fun _ => 1) rvS rvSt 1 :=
  ⟨le_rfl, le_rfl, rv_reached.2.2.1, fun q h1 h2 => by omega⟩

/-- **An accepted second-order correction, kept** (gate open at `θ_min = 2`): the first trial is
rejected, SOC trial 1 is performed and its corrected point is accepted by Case I at `α_{k,0} = 1`;
A-7's (19) and (20) hold at `α_{k,0}` on the corrected point, so the filter is unchanged. -/
theorem so_commit :
    CommitA7 cmP (1 / 10) rvD 2 (1 / 2) (fun _ => 1) (fun _ => 1 / 4) rvS (fun _ _ _ => False)
      none rvSt ⟨2, ∅⟩ :=
  .socKeep rvSt 1 so_rej0 so_reach trivial ((accPtG_open_iff so_open).mpr rv_acc)
    ⟨rv_sw, rv_harm⟩

/-- The gated line search on the same data ends in that SOC accept, and `lsOut_commitA7` applies
to it. -/
theorem so_lsOut :
    ∃ o : LSOut cmP (1 / 10) (rvD.gated (some 2)) (1 / 2) (fun _ => 1) (fun _ => 1 / 4) rvS rvSt,
      o.IsSoc := by
  refine ⟨.soc 1 (fun h => so_rej0 ((accE_gated_iff zero_le_one).mp h))
    ((socReached_gated_iff zero_le_one).mpr so_reach)
    ⟨trivial, (accPt_gated_iffG zero_le_one _).mpr ((accPtG_open_iff so_open).mpr rv_acc)⟩,
    trivial⟩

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

/-- **RULE-LEVEL: the review's F1/F2 trace, for the conformed rule.** Ungated (W&B05 (9)), the
corrected point is an SOC accept (`LSOut.soc`) and an f-type `CommitS.socF` commit; with the gate
at `θ_min = 1/10` (WB06 A-5.4/A-5.8, Case II at `θ = 1`), no outcome of the line search is an SOC
accept and no unlabelled conformed commit reaches the corrected point. Exact reals (rule 7). -/
theorem review_soc_counterexample :
    (∃ o : LSOut cmP (1 / 10) rvD (1 / 2) (fun _ => 1) (fun _ => 1 / 4) rvS rvSt, o.IsSoc) ∧
    CommitS cmP (1 / 10) rvD (1 / 2) (fun _ => 1) (fun _ => 1 / 4) rvS (fun _ _ _ => False)
      none rvSt ⟨2, ∅⟩ ∧
    (∀ o : LSOut cmP (1 / 10) (rvD.gated (some (1 / 10))) (1 / 2) (fun _ => 1) (fun _ => 1 / 4)
      rvS rvSt, ¬ o.IsSoc) ∧
    ∀ s', ¬ CommitA7 cmP (1 / 10) rvD (1 / 10) (1 / 2) (fun _ => 1) (fun _ => 1 / 4) rvS
      (fun _ _ _ => False) none rvSt ⟨2, s'⟩ := by
  refine ⟨⟨.soc 1 (fun h => rv_rej0 h.2) rv_reached ⟨trivial, rv_acc⟩, trivial⟩, ?_, ?_, ?_⟩
  · exact CommitS.socF rvSt 1 rv_rej0 rv_reached (fun h => h) rv_sw rv_harm trivial
  · intro o ho
    cases o with
    | soc p _ hreach hacc' =>
      have hp : p = 1 := by have := hreach.1; have := hreach.2.1; simp [rvS] at *; omega
      subst hp
      exact rv_gated_reject hacc'.2
    | _ => exact ho.elim
  · intro s' h
    generalize hT : (⟨2, s'⟩ : FSt ℕ) = T at h
    cases h with
    | ladderKeep =>
      have := congrArg St.x hT; simp [rvD, LSData.ofSlope] at this
    | ladderAug =>
      have := congrArg St.x hT; simp [rvD, LSData.ofSlope] at this
    | restore _ y _ _ _ hp =>
      have hy : y = 2 := (congrArg St.x hT).symm
      subst hy
      have hp' : cmP.suffRed (curM rvD rvSt) (rvD.meas 2) := hp
      rw [rv_curM] at hp'
      simp [FilterParams.suffRed, rvD, LSData.ofSlope, rvMeas, cmP] at hp'
      norm_num at hp'
    | socKeep _ p _ _ _ hacc _ =>
      exact rv_gated_reject ((accPt_gated_iffG zero_le_one _).mpr hacc)
    | socAug _ p _ _ _ hacc _ =>
      exact rv_gated_reject ((accPt_gated_iffG zero_le_one _).mpr hacc)

end A7Consistency

end IpmV021

end GlobalizationProofs
