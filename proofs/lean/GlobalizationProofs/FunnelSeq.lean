import Mathlib

/-!
# The feasibility argument of a funnel method, on sequences

KLV24 (Kiessling, Leyffer & Vanaret, "A unified funnel restoration SQP algorithm",
arXiv:2409.09208v1) Theorem 1 is an argument about three real sequences only: the infeasibility
`h_k`, the funnel width `τ_k` and the objective `f_k`. This file proves it at that level, with no
reference to points, steps or the acceptance tests, so that the same lemma serves the published
method (line search or trust region — KLV24 §4.1 notes the argument is mechanism-independent),
hven's IPM and SQP funnels, and their variants. The instantiations live in `FunnelConvergence`.

Simplifications with respect to the paper's statement (each one a generalization):
* KLV24's f-type certificate `f_k − f_{k+1} ≥ σδ h_k²` (17) is replaced by `c · h_k^p` for any
  `c > 0`, `p > 0` (real power), so that W&B05-form switching conditions also feed it.
* KLV24's h-type update (16) is replaced by the bare contraction `τ_{k+1} ≤ ρ τ_k`, `ρ < 1`, which
  is all its proof uses (case 1).
* The hypotheses need only hold from some index `K` on, so finitely many exceptional steps (a
  restoration resume, a width wipe, a commit) are allowed before `K`.
* KLV24's standing hypothesis `h^{(k+n)} ≤ β τ^{(k)}` is replaced by the membership `h_k ≤ τ_k`.
  See `FunnelConvergence` for why: the printed hypothesis is not a property of the algorithm's runs.
* Optionally, "stay" steps (nothing measurable changes: a stop, or a hand-off to an outer loop)
  are allowed; the conclusion then has a second alternative, "eventually only stays".
-/

namespace GlobalizationProofs

open Filter Topology

/-- One step of a funnel sequence, as KLV24 Theorem 1 classifies it: an h-type step contracts the
width (`τ_{k+1} ≤ ρ τ_k`, the consequence of (16) proved in case 1), or an f-type step keeps the
width and certifies objective decrease `c · h_k^p ≤ f_k − f_{k+1}` ((17) with `c = σδ`, `p = 2`). -/
def FunnelSeqStep (ρ c p : ℝ) (h τ f : ℕ → ℝ) (k : ℕ) : Prop :=
  τ (k + 1) ≤ ρ * τ k ∨ (τ (k + 1) ≤ τ k ∧ c * h k ^ p ≤ f k - f (k + 1))

/-- A stay: none of the three measures changes. -/
def SeqStay (h τ f : ℕ → ℝ) (k : ℕ) : Prop :=
  h (k + 1) = h k ∧ τ (k + 1) = τ k ∧ f (k + 1) = f k

/-- Either kind of funnel step does not widen a nonnegative width. -/
theorem FunnelSeqStep.tau_le {ρ c p : ℝ} {h τ f : ℕ → ℝ} {k : ℕ} (hρ : ρ < 1)
    (hs : FunnelSeqStep ρ c p h τ f k) (hτ : 0 ≤ τ k) : τ (k + 1) ≤ τ k := by
  rcases hs with hs | hs
  · nlinarith
  · exact hs.1

/-- KLV24 Theorem 1, case 1: a width sequence that is nonnegative and non-increasing from `K` on,
and contracts by `ρ < 1` infinitely often, tends to zero. -/
theorem width_tendsto_zero {ρ : ℝ} {τ : ℕ → ℝ} {K : ℕ} (hnn : ∀ k ≥ K, 0 ≤ τ k)
    (hmono : ∀ k ≥ K, τ (k + 1) ≤ τ k) (hρ : ρ < 1)
    (hinf : ∀ N, ∃ k ≥ N, τ (k + 1) ≤ ρ * τ k) : Tendsto τ atTop (𝓝 0) := by
  set g : ℕ → ℝ := fun n => τ (n + K) with hg
  have hanti : Antitone g := antitone_nat_of_succ_le (fun n => by
    simp only [hg]
    have := hmono (n + K) (by omega)
    rwa [show n + 1 + K = n + K + 1 by omega])
  have hbdd : BddBelow (Set.range g) := ⟨0, by rintro _ ⟨n, rfl⟩; exact hnn _ (by omega)⟩
  have hlim := tendsto_atTop_ciInf hanti hbdd
  have ht0 : 0 ≤ ⨅ n, g n := le_ciInf (fun n => hnn _ (by omega))
  have htle : ∀ n, (⨅ n, g n) ≤ g n := fun n => ciInf_le hbdd n
  have hzero : (⨅ n, g n) = 0 := by
    by_contra hne
    have htpos : 0 < ⨅ n, g n := lt_of_le_of_ne ht0 (Ne.symm hne)
    have hl2 : Tendsto (fun n => ρ * g n) atTop (𝓝 (ρ * ⨅ n, g n)) := hlim.const_mul ρ
    have hlt : ρ * (⨅ n, g n) < ⨅ n, g n := by nlinarith
    obtain ⟨N, hN⟩ := eventually_atTop.mp (hl2.eventually (gt_mem_nhds hlt))
    obtain ⟨k, hk, hc⟩ := hinf (N + K)
    have h1 := hN (k - K) (by omega)
    have h2 := htle (k + 1 - K)
    simp only [hg, show k - K + K = k by omega, show k + 1 - K + K = k + 1 by omega] at h1 h2
    linarith
  rw [hzero] at hlim
  exact (tendsto_add_atTop_iff_nat K).mp hlim

/-- A chain of stays keeps `h`. -/
theorem stay_chain {h τ f : ℕ → ℝ} (k : ℕ) :
    ∀ d, (∀ i, k ≤ i → i < k + d → SeqStay h τ f i) → h (k + d) = h k := by
  intro d
  induction d with
  | zero => intro _; rfl
  | succ d ih =>
    intro hS
    rw [← ih (fun i h1 h2 => hS i h1 (by omega)), ← Nat.add_assoc]
    exact (hS (k + d) (by omega) (by omega)).1

/-- **KLV24 Theorem 1, abstract form, with stays.** Suppose that from index `K` on: `0 ≤ h_k ≤ τ_k`
(funnel membership), `f_k ≥ L` (KLV24 Assumption 1: f bounded below), and every step is a funnel
step (`FunnelSeqStep`) or a stay. Then either `h_k → 0`, or from some index on every step is a stay
(the run has stopped moving). Constants: `ρ < 1`, `c > 0`, `p > 0`. -/
theorem funnel_seq_feasible_or_stays {ρ c p L : ℝ} {K : ℕ} (hρ : ρ < 1) (hc : 0 < c)
    (hp : 0 < p) {h τ f : ℕ → ℝ} (hmem : ∀ k ≥ K, 0 ≤ h k ∧ h k ≤ τ k)
    (hbdd : ∀ k ≥ K, L ≤ f k)
    (hstep : ∀ k ≥ K, FunnelSeqStep ρ c p h τ f k ∨ SeqStay h τ f k) :
    Tendsto h atTop (𝓝 0) ∨ ∃ N, ∀ k ≥ N, SeqStay h τ f k := by
  classical
  by_cases hS : ∃ N, ∀ k ≥ N, SeqStay h τ f k
  · exact Or.inr hS
  left
  push Not at hS
  have hτnn : ∀ k ≥ K, 0 ≤ τ k := fun k hk => le_trans (hmem k hk).1 (hmem k hk).2
  have hmono : ∀ k ≥ K, τ (k + 1) ≤ τ k := by
    intro k hk
    rcases hstep k hk with hs | hs
    · exact hs.tau_le hρ (hτnn k hk)
    · exact le_of_eq hs.2.1
  by_cases hC : ∀ N, ∃ k ≥ N, τ (k + 1) ≤ ρ * τ k
  · -- case 1 of KLV24's proof: the width tends to zero and squeezes `h`
    have hτ := width_tendsto_zero hτnn hmono hρ hC
    refine squeeze_zero' ?_ ?_ hτ
    · exact eventually_atTop.mpr ⟨K, fun k hk => (hmem k hk).1⟩
    · exact eventually_atTop.mpr ⟨K, fun k hk => (hmem k hk).2⟩
  · -- case 2: eventually no contraction; the f-type certificates are summable
    push Not at hC
    obtain ⟨M0, hM0⟩ := hC
    set M := max M0 K with hMdef
    have hcert : ∀ k ≥ M, ¬ SeqStay h τ f k → c * h k ^ p ≤ f k - f (k + 1) := by
      intro k hk hns
      rcases hstep k (by omega) with hs | hs
      · rcases hs with hs | hs
        · exact absurd hs (not_le.mpr (hM0 k (by omega)))
        · exact hs.2
      · exact absurd hs hns
    set g : ℕ → ℝ := fun n => if SeqStay h τ f (n + M) then 0 else h (n + M) ^ p with hg
    have hgnn : ∀ n, 0 ≤ g n := by
      intro n; simp only [hg]; split_ifs
      · exact le_rfl
      · exact Real.rpow_nonneg (hmem _ (by omega)).1 _
    have hsum : ∀ n, c * ∑ i ∈ Finset.range n, g i ≤ f M - f (n + M) := by
      intro n
      induction n with
      | zero => simp
      | succ n ih =>
        rw [Finset.sum_range_succ, mul_add]
        have e : n + 1 + M = n + M + 1 := by omega
        rw [e]
        simp only [hg]
        split_ifs with hst
        · rw [mul_zero, add_zero, hst.2.2]; exact ih
        · have := hcert (n + M) (by omega) hst
          linarith
    have hsumm : Summable g := by
      refine summable_of_sum_range_le hgnn (c := (f M - L) / c) (fun n => ?_)
      rw [le_div_iff₀ hc, mul_comm]
      linarith [hsum n, hbdd (n + M) (by omega)]
    have hg0 := hsumm.tendsto_atTop_zero
    rw [Metric.tendsto_atTop]
    intro ε hε
    obtain ⟨N1, hN1⟩ := eventually_atTop.mp (hg0.eventually (gt_mem_nhds (Real.rpow_pos_of_pos hε p)))
    refine ⟨N1 + M, fun k hk => ?_⟩
    have hex : ∃ j, k ≤ j ∧ ¬ SeqStay h τ f j := by
      obtain ⟨j, hj, hn⟩ := hS k; exact ⟨j, hj, hn⟩
    set j := Nat.find hex with hjdef
    have hj := Nat.find_spec hex
    have hbefore : ∀ i, k ≤ i → i < k + (j - k) → SeqStay h τ f i := by
      intro i hi1 hi2
      by_contra hn
      exact Nat.find_min hex (show i < j by omega) ⟨hi1, hn⟩
    have heq := stay_chain k (j - k) hbefore
    rw [show k + (j - k) = j by omega] at heq
    have hgj := hN1 (j - M) (by omega)
    simp only [hg, show j - M + M = j by omega] at hgj
    simp only [show ¬ SeqStay h τ f j from hj.2, ↓reduceIte] at hgj
    have hjnn := (hmem j (by omega)).1
    have hlt : h j < ε := (Real.rpow_lt_rpow_iff hjnn hε.le hp).mp hgj
    rw [Real.dist_eq, sub_zero, abs_of_nonneg (heq ▸ hjnn)]
    linarith

/-- **KLV24 Theorem 1, abstract form.** If from index `K` on: `0 ≤ h_k ≤ τ_k`, `f_k ≥ L`, and every
step is a funnel step (h-type contraction by `ρ < 1`, or f-type with certificate `c · h_k^p`), then
`h_k → 0`. -/
theorem funnel_seq_feasible {ρ c p L : ℝ} {K : ℕ} (hρ : ρ < 1) (hc : 0 < c) (hp : 0 < p)
    {h τ f : ℕ → ℝ} (hmem : ∀ k ≥ K, 0 ≤ h k ∧ h k ≤ τ k) (hbdd : ∀ k ≥ K, L ≤ f k)
    (hstep : ∀ k ≥ K, FunnelSeqStep ρ c p h τ f k) : Tendsto h atTop (𝓝 0) := by
  rcases funnel_seq_feasible_or_stays hρ hc hp hmem hbdd (fun k hk => Or.inl (hstep k hk)) with
    h1 | ⟨N, hN⟩
  · exact h1
  · -- eventually stationary: the step at `N' = max N K` forces `h_{N'} = 0`
    set N' := max N K
    have hst := hN N' (le_max_left _ _)
    have hzero : h N' = 0 := by
      have hnn := (hmem N' (le_max_right _ _)).1
      rcases hstep N' (le_max_right _ _) with hs | hs
      · have : τ N' ≤ 0 := by rw [hst.2.1] at hs; nlinarith
        linarith [(hmem N' (le_max_right _ _)).2]
      · rw [hst.2.2, sub_self] at hs
        rcases hnn.lt_or_eq with hpos | h0
        · have := mul_pos hc (Real.rpow_pos_of_pos hpos p); linarith [hs.2]
        · exact h0.symm
    have hconst : ∀ k ≥ N', h k = 0 := by
      intro k hk
      have := stay_chain (h := h) (τ := τ) (f := f) N' (k - N')
        (fun i hi _ => hN i (le_trans (le_max_left _ _) hi))
      rw [show N' + (k - N') = k by omega, hzero] at this
      exact this
    exact tendsto_const_nhds.congr' (eventually_atTop.mpr ⟨N', fun k hk => (hconst k hk).symm⟩)

/-- **Width wipes (a variant hypothesis, for hven's IPM μ-event wipe).** Steps flagged by `W` may
reset the width to anything at most `ω_k`, and may change `f` arbitrarily (e.g. a barrier
parameter change); every other step from `K` on is a funnel step; membership holds from `K` on.
If the wipe bound tends to zero, `ω_k → 0`, then `h_k → 0` — whether the wipes are finitely or
infinitely many. (With finitely many wipes the bound is irrelevant; with infinitely many it is
needed: see `FunnelVariants.wipe_floor_counterexample`.) -/
theorem funnel_seq_feasible_wipes {ρ c p L : ℝ} {K : ℕ} (hρ : ρ < 1) (hc : 0 < c) (hp : 0 < p)
    {h τ f ω : ℕ → ℝ} (W : ℕ → Prop) (hω : Tendsto ω atTop (𝓝 0))
    (hmem : ∀ k ≥ K, 0 ≤ h k ∧ h k ≤ τ k) (hbdd : ∀ k ≥ K, L ≤ f k)
    (hwipe : ∀ k ≥ K, W k → τ (k + 1) ≤ ω k)
    (hstep : ∀ k ≥ K, ¬ W k → FunnelSeqStep ρ c p h τ f k) : Tendsto h atTop (𝓝 0) := by
  by_cases hinf : ∀ N, ∃ j ≥ N, W j
  · rw [Metric.tendsto_atTop]
    intro ε hε
    obtain ⟨N0, hN0⟩ := (Metric.tendsto_atTop.mp hω) ε hε
    obtain ⟨j, hj, hW⟩ := hinf (max N0 K)
    have hωlt : ∀ k ≥ N0, ω k < ε := fun k hk => by
      have := hN0 k hk; rw [Real.dist_eq, sub_zero] at this; exact lt_of_le_of_lt (le_abs_self _) this
    have hτlt : ∀ d, τ (j + 1 + d) < ε := by
      intro d
      induction d with
      | zero => exact lt_of_le_of_lt (hwipe j (by omega) hW) (hωlt j (by omega))
      | succ d ih =>
        have hm : j + 1 + d ≥ K := by omega
        rw [show j + 1 + (d + 1) = j + 1 + d + 1 by omega]
        by_cases hWd : W (j + 1 + d)
        · exact lt_of_le_of_lt (hwipe _ hm hWd) (hωlt _ (by omega))
        · exact lt_of_le_of_lt ((hstep _ hm hWd).tau_le hρ
            (le_trans (hmem _ hm).1 (hmem _ hm).2)) ih
    refine ⟨j + 1, fun k hk => ?_⟩
    have hk' := hτlt (k - (j + 1))
    rw [show j + 1 + (k - (j + 1)) = k by omega] at hk'
    have := hmem k (by omega)
    rw [Real.dist_eq, sub_zero, abs_of_nonneg this.1]
    linarith [this.2]
  · push Not at hinf
    obtain ⟨N, hN⟩ := hinf
    exact funnel_seq_feasible (K := max N K) hρ hc hp (fun k hk => hmem k (by omega))
      (fun k hk => hbdd k (by omega)) (fun k hk => hstep k (by omega) (hN k (by omega)))

end GlobalizationProofs
