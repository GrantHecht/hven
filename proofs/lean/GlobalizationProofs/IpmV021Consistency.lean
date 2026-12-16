import GlobalizationProofs.IpmV021Commit

/-!
# Consistency model (PROCESS rule 5) for the v0.2.1 commit rule

**Status: PROVED; REVIEWED 2026-12-16 (lead scoped check @ `eecce0761`, first-rung change
requested)** (lead review @ `eaedfd930`, riders 1–4 applied at `c5193ac90`; the rider-3 `cmαtop`
model at `eecce0761` was accepted by the scoped check). **First-rung change @ the commit on top of
`eecce0761`: pending the lead's check** — `cmαtop` is now `1/8` at the point `1/2`, so
`cm_alphaMin_le` gains `x ≠ 1/2`, the ladder commits use `hmin`'s right disjunct, and
`v021_consistent` gains the conjunct `cmαtop (cmSeq 4).x < cmαmin (cmSeq 4).x`. Reviewed means
the statements and prose are faithful as scoped, nothing more. Class: a RULE-LEVEL consistency
witness — a concrete run of the abstract commit relation of `IpmV021Commit`, not a solver run,
and no claim about v0.2.1 code.

**The witness.** Filter constants `γ_θ = γ_φ = 1/2`, `δ = 1`, `s_θ = 2`, `s_φ = 1`,
`θ_max = 10`; Armijo `η = 1/2`; ladder divisor `r = 1/2`; ladder top rung `αtop x = 1/8` at
`x = 1/2` and `1/2` elsewhere (a fraction-to-boundary step below 1), so the rungs are
`αtop x·(1/2)^j`; `α_min` is W&B05's (18) (`FilterParams.alphaMin` with `γ_α = 1/2`, value `1/4`
on slope `0`). Points are reals `x`, with `θ(x) = |x|`, `φ(x) = 0`, trial `x ↦ x/2` for every `α`
and the linear model of slope `0`. The run starts at `x = 1` with `F_0` and carries ONE exception
of each kind, then a restoration, then reference steps forever:

| commit | label | from → to | filter |
|---|---|---|---|
| 0 | `tiny` | `1 → 1/2` (the full step, at `αtop = 1/2`) | unchanged |
| 1 | `relax` | `1/2 → 1/4` | unchanged |
| 2 | `soft` | `1/4 → 1/8` | augmented at entry by the region of `1/4` |
| 3 | `revert` | `1/8 → 1/2` (the snapshot) | unchanged |
| 4 | `none` (restore; `α_min = 1/4 > αtop = 1/8`) | `1/2 → 1/16` | augmented by the region of `1/2` |
| `k ≥ 5` | `none` (ladder, h-type, rung `αtop·r^0 = 1/2 ≥ α_min = 1/4`) | `x → x/2` | augmented by the region of `x` |

At commit 4 every rung is rejected (the trial `1/4` lies in the region the soft entry added),
so only the restoration exit is possible. There `α_min = 1/4 > αtop = 1/8 ≥ αtop·r^j`, so the
range of `hrej` is the first rung `j = 0` alone: the first-rung exemption is what keeps `hrej`
from being vacuous (the regime `α_min > αtop` is exercised by a restoration). The revert target
`1/2` is INADMISSIBLE to its filter: T1 (i) fails at an exception target, as the cost table of the
statements note says it may. Every hypothesis of `v021_T1`, `v021_no_cycle` and
`v021_theta_tendsto` holds, `hfin` with `K = 4`, and the WB06 §3.9 row `TinyRowWB06` holds;
`v021_consistent_fires` applies both conditional schemas.

**Degenerate in places, and what it does NOT exercise.** `φ ≡ 0` and the model slope is `0`, so
there is no f-type commit and no Armijo test is ever active (DEGENERATE in the f-branch); the
ladder never backtracks (only rung `αtop·r^0`); the trial point does not depend on `α`, so the
top rung enters only through `hmin`, `hrej`'s range and the tiny step's full-step parameter
(DEGENERATE in that sense); a FIRST-RUNG ACCEPT with `α_min > αtop` is not exercised (every
ladder commit has `α_min ≤ αtop`; the regime is exercised only by the restoration at commit 4);
no revert shrinks the filter; the tiny step leaves the filter unchanged (the augmenting
alternative is not exercised); the exception predicates are free and instantiated by point
equalities (what v0.2.1's tiny, relaxed, snapshot and soft criteria are is not modelled); one
μ-phase only (no phase end, `ev ≡ False`); `v021_criticality_run` is not exercised (its run is
all-`none`, and it is stated at `αtop ≡ 1`); exact reals (rule 7).
-/

namespace GlobalizationProofs

namespace IpmV021

namespace Consistency

open Filter Topology

/-- The filter constants of the witness. -/
noncomputable def cmP : FilterParams where
  γθ := 1 / 2
  γφ := 1 / 2
  δ := 1
  sθ := 2
  sφ := 1
  θmax := 10
  hγθ0 := by norm_num
  hγθ1 := by norm_num
  hγφ0 := by norm_num
  hγφ1 := by norm_num
  hδ := by norm_num
  hsθ := by norm_num
  hsφ := by norm_num

/-- Measures `θ(x) = |x|`, `φ(x) = 0`. -/
noncomputable def cmMeas (x : ℝ) : Meas := ⟨|x|, 0, abs_nonneg x⟩

/-- The line-search data: trial `x/2`, linear model of slope `0`. -/
noncomputable def cmD : LSData ℝ := LSData.ofSlope cmMeas (fun x _ => x / 2) (fun _ => 0)

/-- `α_min` from W&B05 (18), `γ_α = 1/2`, read on the model slope `0`. -/
noncomputable def cmαmin (x : ℝ) : ℝ := cmP.alphaMin (1 / 2) |x| 0

/-- The ladder's top rung (the fraction-to-boundary step `α_max`): `1/8` at the point `1/2` (the
source of the restoration, commit 4, where `α_min = 1/4 > 1/8`, so only the first rung is in
`hrej`'s range — the first-rung exemption exercised), and `1/2` everywhere else (every ladder commit
and the tiny step use a top rung strictly below 1). -/
noncomputable def cmαtop (x : ℝ) : ℝ := if x = 1 / 2 then 1 / 8 else 1 / 2

/-- The exception relation: `NamedExc` with point-equality predicates. -/
def cmExc : Exc → FSt ℝ → FSt ℝ → Prop :=
  NamedExc cmP cmD cmαtop (fun x => x = 1) (fun x x' => x = 1 / 2 ∧ x' = 1 / 4)
    (fun _ x' => x' = 1 / 2) (fun x x' => x = 1 / 4 ∧ x' = 1 / 8)

/-- The labels: one exception of each kind, then `none` forever. -/
def cmLab : ℕ → Option Exc
  | 0 => some .tiny
  | 1 => some .relax
  | 2 => some .soft
  | 3 => some .revert
  | _ => none

/-- The transition taken at commit `k`. -/
noncomputable def cmNext : ℕ → FSt ℝ → FSt ℝ
  | 0, st => ⟨1 / 2, st.s⟩
  | 1, st => ⟨1 / 4, st.s⟩
  | 2, st => ⟨1 / 8, st.s ∪ cmP.openRegion (curM cmD st)⟩
  | 3, st => ⟨1 / 2, st.s⟩
  | 4, st => ⟨1 / 16, st.s ∪ cmP.openRegion (curM cmD st)⟩
  | _ + 5, st => ⟨st.x / 2, st.s ∪ cmP.openRegion (curM cmD st)⟩

/-- The run. -/
noncomputable def cmSeq : ℕ → FSt ℝ
  | 0 => ⟨1, cmP.F0⟩
  | k + 1 => cmNext k (cmSeq k)

theorem cmSeq_succ (k : ℕ) : cmSeq (k + 1) = cmNext k (cmSeq k) := rfl

theorem cmP_openRegion (cur : Meas) :
    cmP.openRegion cur = {p | 1 / 2 * cur.θ < p.1 ∧ cur.φ - 1 / 2 * cur.θ < p.2} := by
  ext p; simp only [FilterParams.openRegion, cmP, Set.mem_ofPred_eq]; norm_num

theorem cmP_F0 : cmP.F0 = {p | 10 ≤ p.1} := rfl

/-- The tail invariant from commit 5 on: `0 < x ≤ 1/16` and the filter lies in
`{θ ≥ 10} ∪ {θ > x}`. -/
theorem cmSeq_tail (n : ℕ) :
    0 < (cmSeq (n + 5)).x ∧ (cmSeq (n + 5)).x ≤ 1 / 16 ∧
      (cmSeq (n + 5)).s ⊆ {p | 10 ≤ p.1 ∨ (cmSeq (n + 5)).x < p.1} := by
  induction n with
  | zero =>
    refine ⟨by simp [cmSeq, cmNext], by simp [cmSeq, cmNext], ?_⟩
    simp only [cmSeq, cmNext, cmP_openRegion, cmP_F0, curM, cmD, LSData.ofSlope, cmMeas]
    intro p hp
    simp only [Set.mem_union, Set.mem_ofPred_eq] at hp ⊢
    rcases hp with ((hp | hp) | hp)
    · exact Or.inl hp
    · right; norm_num [abs_of_pos] at hp; linarith [hp.1]
    · right; norm_num [abs_of_pos] at hp; linarith [hp.1]
  | succ n ih =>
    obtain ⟨hpos, hle, hsub⟩ := ih
    have e : cmSeq (n + 1 + 5) = ⟨(cmSeq (n + 5)).x / 2,
        (cmSeq (n + 5)).s ∪ cmP.openRegion (curM cmD (cmSeq (n + 5)))⟩ := rfl
    rw [e]
    refine ⟨by simp only; linarith, by simp only; linarith, ?_⟩
    simp only [cmP_openRegion, curM, cmD, LSData.ofSlope, cmMeas, abs_of_pos hpos]
    intro p hp
    simp only [Set.mem_union, Set.mem_ofPred_eq] at hp ⊢
    rcases hp with hp | hp
    · rcases hsub hp with h | h
      · exact Or.inl h
      · right; linarith
    · right; linarith [hp.1]

theorem cmSeq_pos (k : ℕ) : 0 < (cmSeq k).x := by
  match k with
  | 0 => simp [cmSeq]
  | 1 => simp [cmSeq, cmNext]
  | 2 => simp [cmSeq, cmNext]
  | 3 => simp [cmSeq, cmNext]
  | 4 => simp [cmSeq, cmNext]
  | n + 5 => exact (cmSeq_tail n).1

/-- No trial is ever f-type acceptable: the model value is `0`. -/
theorem cm_not_switching (st : FSt ℝ) (α : ℝ) :
    ¬ cmP.switching (curM cmD st) (cmD.model st.x α) α := by
  intro h
  have h1 := h.1
  simp [cmD, LSData.ofSlope] at h1

/-- At commit 4 (the point `1/2`, after the soft entry) every trial is rejected: the trial `1/4`
lies in the region of `1/4`. -/
theorem cm_reject4 (α : ℝ) :
    ¬ Acceptable (cmP.strategy cmP.openRegion) (1 / 2) cmD (cmSeq 4) α := by
  rintro (h | h)
  · exact cm_not_switching _ _ h.2.1
  · apply h.1
    show (cmMeas ((cmSeq 4).x / 2)).pair ∈ (cmSeq 4).s
    simp only [cmSeq, cmNext, cmP_openRegion, cmP_F0, curM, cmD, LSData.ofSlope, cmMeas,
      Meas.pair]
    right
    simp only [Set.mem_ofPred_eq]
    norm_num [abs_of_pos]

theorem cm_alphaMin_le (x : ℝ) (hx : x ≠ 1 / 2) : cmαmin x ≤ cmαtop x * (1 / 2 : ℝ) ^ 0 := by
  simp only [cmαmin, cmαtop, FilterParams.alphaMin, lt_irrefl, ↓reduceIte, pow_zero, cmP, hx]
  norm_num

/-- The run is a labelled run of the v0.2.1 commit relation. -/
theorem cm_run : LRun cmP (1 / 2) cmD (1 / 2) cmαtop cmαmin cmExc cmLab cmSeq := by
  intro k
  match k with
  | 0 =>
    exact Commit.exc .tiny _ _ ⟨rfl, by simp [cmSeq, cmNext, cmD, LSData.ofSlope], Or.inl rfl⟩
  | 1 => exact Commit.exc .relax _ _ ⟨⟨rfl, rfl⟩, rfl⟩
  | 2 => exact Commit.exc .soft _ _ ⟨⟨rfl, rfl⟩, Or.inl rfl⟩
  | 3 => exact Commit.exc .revert _ _ ⟨rfl, Or.inl rfl⟩
  | 4 =>
    have hθ : 0 < (curM cmD (cmSeq 4)).θ := by
      simp [curM, cmD, LSData.ofSlope, cmMeas, cmSeq, cmNext]
    refine Commit.restore (cmSeq 4) (1 / 16) hθ (fun j _ => cm_reject4 _) ?_ ?_
    · simp only [cmSeq, cmNext, cmP_openRegion, cmP_F0, curM, cmD, LSData.ofSlope, cmMeas,
        Meas.pair, Set.mem_union, Set.mem_ofPred_eq, not_or, not_and, not_lt]
      norm_num [abs_of_pos]
    · left
      simp only [cmSeq, cmNext, curM, cmD, LSData.ofSlope, cmMeas, cmP]
      norm_num [abs_of_pos]
  | n + 5 =>
    obtain ⟨hpos, hle, hsub⟩ := cmSeq_tail n
    refine Commit.ladderH (cmSeq (n + 5)) 0
      (Or.inr (cm_alphaMin_le _ (fun h => by rw [h] at hle; norm_num at hle)))
      (fun i hi => absurd hi (Nat.not_lt_zero i)) ⟨?_, cm_not_switching _ _, ?_⟩
    · intro hin
      have := hsub hin
      simp only [Set.mem_ofPred_eq, trialM, cmD, LSData.ofSlope, cmMeas, Meas.pair] at this
      rw [abs_of_pos (by linarith)] at this
      rcases this with h | h <;> linarith
    · left
      simp only [trialM, curM, cmD, LSData.ofSlope, cmMeas, cmP, pow_zero]
      rw [abs_of_pos (by linarith), abs_of_pos hpos]
      linarith

/-- The WB06 §3.9 row holds on the witness (one phase, `ev ≡ False`). -/
theorem cm_tinyRow : TinyRowWB06 cmLab (fun _ => False) := by
  intro k h1 _ h2
  match k with
  | 0 => simp [cmLab] at h2
  | 1 => simp [cmLab] at h1
  | 2 => simp [cmLab] at h1
  | 3 => simp [cmLab] at h1
  | _ + 4 => simp [cmLab] at h1

/-- **Consistency model (rule 5) for the v0.2.1 commit rule: every hypothesis is satisfiable at
once.** A concrete labelled run carrying one exception of each kind and a restoration, then
reference steps, with: the run (`LRun`), `FilterInit`, `ShapeOK` (by `namedExc_shape`), `hfin`
(`K = 4`), IL3 linearity and bounded slope, IL1 (`φ` bounded below), IL4 (`hL4`, vacuous: `θ > 0`
throughout), `η, r, M > 0`, the WB06 §3.9 row, and the top rung `0 < αtop < 1` (every ladder
commit is taken at rung `αtop·r^0 = 1/2`). Further, at commit 4 `αtop = 1/8 < α_min = 1/4` (the
restoration's `hrej` ranges over the first rung only), every exception kind occurs, commit 4
rejects every rung, and the revert target is inadmissible (T1 (i) genuinely fails at an exception
target). RULE-LEVEL; degenerate in the f-branch (`φ ≡ 0`, slope `0`); the unexercised regimes are
listed in the module header. Exact reals (rule 7). -/
theorem v021_consistent :
    LRun cmP (1 / 2) cmD (1 / 2) cmαtop cmαmin cmExc cmLab cmSeq ∧
      FilterInit cmP cmD (cmSeq 0) ∧ ShapeOK cmP cmExc ∧ (∃ K, ∀ k ≥ K, cmLab k = none) ∧
      cmD.Linear (fun _ => 0) ∧ (∀ k, |(fun _ : ℝ => (0 : ℝ)) (cmSeq k).x| ≤ 1) ∧
      (∃ L, ∀ k, L ≤ (curM cmD (cmSeq k)).φ) ∧
      (∀ k, (curM cmD (cmSeq k)).θ = 0 → ∀ α, 0 < α → cmD.model (cmSeq k).x α < 0) ∧
      (0 : ℝ) < 1 / 2 ∧ TinyRowWB06 cmLab (fun _ => False) ∧
      (∀ e : Exc, ∃ k, cmLab k = some e) ∧
      (∀ α, ¬ Acceptable (cmP.strategy cmP.openRegion) (1 / 2) cmD (cmSeq 4) α) ∧
      (curM cmD (cmSeq 4)).pair ∈ (cmSeq 4).s ∧ (∀ x, 0 < cmαtop x ∧ cmαtop x < 1) ∧
      cmαtop (cmSeq 4).x < cmαmin (cmSeq 4).x := by
  refine ⟨cm_run, ⟨rfl, ?_⟩, namedExc_shape cmP cmD _ _ _ _ _, ⟨4, fun k hk => ?_⟩,
    LSData.ofSlope_linear _ _ _, fun k => by simp, ⟨0, fun k => le_refl _⟩, fun k hk => ?_,
    by norm_num, cm_tinyRow, fun e => ?_, cm_reject4, ?_,
    fun x => by unfold cmαtop; split_ifs <;> norm_num, ?_⟩
  · simp [curM, cmD, LSData.ofSlope, cmMeas, cmSeq, cmP]
  · match k, hk with
    | n + 4, _ => cases n <;> rfl
  · exfalso
    have := cmSeq_pos k
    simp only [curM, cmD, LSData.ofSlope, cmMeas] at hk
    rw [abs_of_pos this] at hk
    linarith
  · cases e
    · exact ⟨0, rfl⟩
    · exact ⟨1, rfl⟩
    · exact ⟨3, rfl⟩
    · exact ⟨2, rfl⟩
  · simp only [cmSeq, cmNext, cmP_openRegion, cmP_F0, curM, cmD, LSData.ofSlope, cmMeas,
      Meas.pair, Set.mem_union, Set.mem_ofPred_eq]
    right
    norm_num [abs_of_pos]
  · simp only [cmSeq, cmNext, cmαtop, cmαmin, FilterParams.alphaMin, lt_irrefl, ↓reduceIte, cmP]
    norm_num

/-- **The two conditional schemas FIRE on the witness.** `v021_theta_tendsto` gives `θ → 0` and
`v021_no_cycle` gives no eventual cycle, with every hypothesis discharged by `v021_consistent`.
RULE-LEVEL; exact reals (rule 7). -/
theorem v021_consistent_fires :
    Tendsto (hSeq cmD cmSeq) atTop (𝓝 0) ∧
      ¬ ∃ K p, 0 < p ∧ ∀ k ≥ K, (curM cmD (cmSeq (k + p))).pair = (curM cmD (cmSeq k)).pair := by
  obtain ⟨hrun, h0, hshape, hfin, hlin, hslope, hbdd, hL4, hη, -, -, -, -, hαtop, -⟩ :=
    v021_consistent
  exact ⟨v021_theta_tendsto cmP (1 / 2) cmD hη one_pos hlin (by norm_num)
      (fun x => (hαtop x).1) hshape hrun h0 hfin hbdd hslope,
    v021_no_cycle cmP (1 / 2) cmD hη (by norm_num) (fun x => (hαtop x).1) hrun hfin hL4⟩

end Consistency

end IpmV021

end GlobalizationProofs
