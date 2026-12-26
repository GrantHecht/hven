import Mathlib

/-!
# The stored filter entry when its margin rounds away

A filter stores for the point `(θ, φ)` that is left the pair `(θ_s, φ_s)`, with
`θ_s = (1 - γ_θ) θ` and `φ_s = φ - γ_φ θ`, each rounded to a double. A trial `(θ_t, φ_t)` is
blocked if `θ_t > θ_s` and `φ_t > φ_s`. If `γ_φ θ` is below half the spacing of the doubles at `φ`,
then `φ_s = φ`, and the entry does not block its own point (`own_point_not_blocked`).

This file studies one correction in the abstract; it does not say that a solver uses it. If
`θ > 0` and the rounded value is not below `φ`, the stored value is the next smaller double.

* `stored_lt`, `stored_eq`: the stored value is below `φ`; where the margin survives, nothing
  changes.
* `own_point_blocked`, `passes_iff`: the entry blocks its own point, and the exact form of what
  passes.
* `new_refusals`: a trial that is refused by the corrected entry only has exactly the same `φ`.
* `run_infinite_range`: a run in which every step either enters the point that it leaves, or lowers
  `φ`, never settles in finitely many pairs. The doubles are finitely many, so in doubles such a run
  ends; in particular it has no period. How many steps it can have is not said.

**The numbers** are those of a set `G`, with a monotone rounding that does not move them, and for
each of them a smaller number `below x` such that no number of `G` lies between the two. `below x`
need not be in `G`: under the most negative double it stands for minus infinity. All values are real
numbers, so an overflow and a result that is not a number are outside.

**Not claimed.** The correction does not restore the margin `γ_φ θ`, on which the proof of `θ → 0`
in exact reals rests. Nothing is said about an entry with `θ = 0`, about a filter that is cleared,
about steps without a test, or about steps that use a round-off slack.
-/

namespace GlobalizationProofs

namespace LsStored

/-- The numbers of the machine: a set `G`, the rounding `rd`, and the next smaller number `below`.
Nothing else is asked, so the rounding may be to nearest or directed. -/
structure Grid where
  G : Set ℝ
  rd : ℝ → ℝ
  mono : Monotone rd
  rd_eq : ∀ x ∈ G, rd x = x
  below : ℝ → ℝ
  below_lt : ∀ x ∈ G, below x < x
  le_below : ∀ x ∈ G, ∀ y ∈ G, y < x → y ≤ below x

variable (A : Grid)

open Classical in
/-- **The stored value** for `φ`, the violation `θ` and the margin `c`. In the code `c` is
`γ_φ θ`, rounded or not. -/
noncomputable def stored (θ φ c : ℝ) : ℝ :=
  if 0 < θ ∧ ¬ A.rd (φ - c) < φ then A.below φ else A.rd (φ - c)

/-- The pairs `(θ_t, φ_t)` that an entry `(θs, φs)` blocks. -/
def blocked (θs φs : ℝ) : Set (ℝ × ℝ) := {z | θs < z.1 ∧ φs < z.2}

variable {A} {θ φ c θs : ℝ}

/-- For `θ > 0` the stored value is below `φ`. -/
theorem stored_lt (hφ : φ ∈ A.G) (hθ : 0 < θ) : stored A θ φ c < φ := by
  unfold stored
  split_ifs with h
  · exact A.below_lt φ hφ
  · by_contra hc
    exact h ⟨hθ, hc⟩

/-- Where the rounded margin survives, the stored value is the one without the correction. -/
theorem stored_eq (h : A.rd (φ - c) < φ) : stored A θ φ c = A.rd (φ - c) :=
  ite_eq_right fun h' => h'.2 h

/-- RULE-LEVEL. **Without the correction** the entry does not block its own point if the margin
rounds away. -/
theorem own_point_not_blocked (h : A.rd (φ - c) = φ) : (θ, φ) ∉ blocked θs (A.rd (φ - c)) :=
  fun h' => absurd h'.2 (not_lt.mpr h.ge)

/-- **What passes the entry**: a trial with `φ_t` at most the stored value, or `θ_t ≤ θ_s`. The
first gives `φ_t < φ` (`stored_lt`), the second `θ_t < θ`. -/
theorem passes_iff {z : ℝ × ℝ} :
    z ∉ blocked θs (stored A θ φ c) ↔ z.2 ≤ stored A θ φ c ∨ z.1 ≤ θs := by
  show ¬ (θs < z.1 ∧ stored A θ φ c < z.2) ↔ _
  rw [not_and_or, not_lt, not_lt, or_comm]

/-- **The entry blocks its own point.** -/
theorem own_point_blocked (hφ : φ ∈ A.G) (hθ : 0 < θ) (hs : θs < θ) :
    (θ, φ) ∈ blocked θs (stored A θ φ c) :=
  ⟨hs, stored_lt hφ hθ⟩

/-- **The price**: a trial that the corrected entry blocks, and the uncorrected one does not, has
the same `φ`, digit for digit. -/
theorem new_refusals (hφ : φ ∈ A.G) (hc : 0 ≤ c) {z : ℝ × ℝ} (hz : z.2 ∈ A.G)
    (h1 : z ∈ blocked θs (stored A θ φ c)) (h2 : z ∉ blocked θs (A.rd (φ - c))) : z.2 = φ := by
  have h3 : A.rd (φ - c) ≤ φ := (A.mono (sub_le_self φ hc)).trans_eq (A.rd_eq φ hφ)
  have h4 : z.2 ≤ A.rd (φ - c) := not_lt.mp fun h => h2 ⟨h1.1, h⟩
  refine le_antisymm (h4.trans h3) (not_lt.mp fun h5 => ?_)
  have h6 := h1.2
  unfold stored at h6
  split_ifs at h6
  · exact absurd (A.le_below φ hφ _ hz h5) (not_le.mpr h6)
  · exact absurd h4 (not_le.mpr h6)

/-- **A run does not settle in finitely many pairs.** The filter only grows, and each trial passes
the filter of its step. Each step does one of two things. It enters the point `p k` that it leaves,
which has `θ > 0`. Or it lowers `φ`, as a step that passes the exact Armijo test does. Then the
pairs of the run are infinitely many. `θs < θ_k` in the first case: the factor `1 - γ_θ` must
survive the rounding, which can fail only for subnormal `θ`. -/
theorem run_infinite_range {p : ℕ → ℝ × ℝ} {F : ℕ → Set (ℝ × ℝ)} (hG : ∀ k, (p k).2 ∈ A.G)
    (hmono : ∀ k, F k ⊆ F (k + 1)) (hpass : ∀ k, p (k + 1) ∉ F k)
    (hstep : ∀ k, (0 < (p k).1 ∧ ∃ θs c, θs < (p k).1 ∧
      blocked θs (stored A (p k).1 (p k).2 c) ⊆ F (k + 1)) ∨ (p (k + 1)).2 < (p k).2) :
    (Set.range p).Infinite := by
  intro hfin
  let S : Set ℕ := {k | ¬ (p (k + 1)).2 < (p k).2}
  have hF : ∀ i j, i ≤ j → F i ⊆ F j := fun i j h => monotone_nat_of_le_succ hmono h
  -- an entered point does not come back after two or more steps
  have hback : ∀ k ∈ S, ∀ l, k + 2 ≤ l → p l ≠ p k := by
    intro k hk l hl he
    obtain ⟨hθ, θs, c, hs, hb⟩ := (hstep k).resolve_right hk
    obtain ⟨m, rfl⟩ : ∃ m, l = m + 1 := ⟨l - 1, by omega⟩
    exact hpass m (he ▸ hF (k + 1) m (by omega) (hb (own_point_blocked (hG k) hθ hs)))
  -- so there are finitely many entering steps
  have hS : S.Finite := by
    by_contra hinf
    have hfin2 : (Set.range p ×ˢ (Set.Iio 2 : Set ℕ)).Finite := hfin.prod (Set.finite_Iio 2)
    obtain ⟨k, hk, l, hl, hne, he⟩ := Set.Infinite.exists_ne_map_eq_of_mapsTo
      (f := fun k => (p k, k % 2)) (t := Set.range p ×ˢ Set.Iio 2) hinf
      (fun k _ => ⟨⟨k, rfl⟩, Nat.mod_lt k two_pos⟩) hfin2
    have h1 : p k = p l := congrArg Prod.fst he
    have h2 : k % 2 = l % 2 := congrArg Prod.snd he
    rcases Nat.lt_or_gt_of_ne hne with h | h
    · exact hback k hk l (by omega) h1.symm
    · exact hback l hl k (by omega) h1
  -- after the last of them `φ` falls at every step
  obtain ⟨K, hK⟩ := hS.bddAbove
  have hanti : StrictAnti fun n => (p (K + 1 + n)).2 := strictAnti_nat_of_succ_lt fun n => by
    by_contra h
    have : K + 1 + n ≤ K := hK h
    omega
  refine Set.infinite_range_of_injective hanti.injective ((hfin.image Prod.snd).subset ?_)
  rintro _ ⟨n, rfl⟩
  exact ⟨_, ⟨_, rfl⟩, rfl⟩

/-- The integers, with rounding to the nearest one. -/
noncomputable def intGrid : Grid where
  G := Set.range ((↑) : ℤ → ℝ)
  rd x := (⌊x + 1 / 2⌋ : ℤ)
  mono x y h := Int.cast_le.mpr (Int.floor_mono (add_le_add_left h _))
  rd_eq := by
    rintro _ ⟨n, rfl⟩
    have : ⌊(n : ℝ) + 1 / 2⌋ = n := Int.floor_eq_iff.mpr ⟨by linarith, by linarith⟩
    exact_mod_cast this
  below x := x - 1
  below_lt x _ := by linarith
  le_below := by
    rintro _ ⟨n, rfl⟩ _ ⟨m, rfl⟩ h
    have h1 : m < n := by exact_mod_cast h
    exact_mod_cast Int.le_sub_one_of_lt h1

/-- **The hypotheses can be met**, with a margin that rounds away. Degenerate: the integers, and
one entering step from `(1, 0)`; the other steps have `θ = 0` and lower `φ` by one. -/
theorem stored_run_exists : ∃ (p : ℕ → ℝ × ℝ) (F : ℕ → Set (ℝ × ℝ)),
    (∀ k, (p k).2 ∈ intGrid.G) ∧ (∀ k, F k ⊆ F (k + 1)) ∧ (∀ k, p (k + 1) ∉ F k) ∧
    intGrid.rd ((p 0).2 - 1 / 10) = (p 0).2 ∧
    (0 < (p 0).1 ∧ blocked 0 (stored intGrid (p 0).1 (p 0).2 (1 / 10)) ⊆ F 1) ∧
    ∀ k ≥ 1, (p (k + 1)).2 < (p k).2 := by
  let F : ℕ → Set (ℝ × ℝ) := fun k => if k = 0 then ∅ else blocked 0 (stored intGrid 1 0 (1 / 10))
  refine ⟨fun k => (if k = 0 then 1 else 0, -(k : ℝ)), F, fun k => ⟨-k, by push_cast; rfl⟩,
    fun k => ?_, fun k h => ?_, ?_, ⟨by simp, by simp [F]⟩, fun k _ => ?_⟩
  · obtain _ | k := k
    · simp [F]
    · simp [F]
  · obtain _ | k := k
    · simp [F] at h
    · simp [F, blocked] at h
  · have : ⌊(-(0 : ℕ) : ℝ) - 1 / 10 + 1 / 2⌋ = 0 :=
      Int.floor_eq_iff.mpr ⟨by norm_num, by norm_num⟩
    show ((⌊(-(0 : ℕ) : ℝ) - 1 / 10 + 1 / 2⌋ : ℤ) : ℝ) = -((0 : ℕ) : ℝ)
    rw [this]; simp
  · show -((k + 1 : ℕ) : ℝ) < -(k : ℝ)
    push_cast; linarith

end LsStored

end GlobalizationProofs
