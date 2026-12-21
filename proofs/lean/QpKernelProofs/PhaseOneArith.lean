import QpKernelProofs.DescentFp

/-!
# Arithmetic and floating-point lemmas for the two-phase kernel

UNREVIEWED. Self-contained lemmas that the two-phase active-set kernel's rules rest on: counting
bounds, a telescoped increase, a headroom check on constants, a scaled lower bound on `σ_min(B)`,
and two facts about round-to-nearest. Each is about the stated quantities only; none is a claim
about a solver run.

* `reset_arith` — a reset schedule whose `j`-th gap is at least `5 + 10j` has `R ≤ √(M/5)` resets in
  a budget of `M`.
* `capped_event_bound`, `reentry_event_bound` — events that each raise a sum of capped counts.
* `ascent_telescope` — the total increase of a sequence from per-step bounds.
* `headroom_const`, `headroom_gamma`, `headroom_arith` — the constants of a relative-tolerance test.
* `vn_le_oneNorm_inv`, `sigma_ind_scaled_le` — `σ_min(B) ≥ 1/(√m·c)` for any `c ≥ ‖B⁻¹‖₁`.
* `twosum_exact_decision` — deciding `a − b ≤ t` exactly from a rounded difference and its error.
* `fl_sum_nonneg` — a rounded sum of non-negative terms is non-negative.

The floating-point statements are over `FPModel`: round-to-nearest with gradual underflow and an
UNBOUNDED exponent, so they describe an execution only when no operation overflows
(`FpModel.lean`, Scope).
-/

namespace QpKernelProofs

open Matrix

/-! ### Counting bounds -/

/-- The first `R` gaps `5 + 10j` sum to `5R²`. -/
theorem sum_reset_gaps (R : ℕ) : ∑ j ∈ Finset.range R, (5 + 10 * (j : ℝ)) = 5 * (R : ℝ) ^ 2 := by
  induction R with
  | zero => simp
  | succ R ih => rw [Finset.sum_range_succ, ih]; push_cast; ring

/-- **Reset count**: if the gaps `5 + 10j`, `j < R`, fit in a budget `M`, then `R ≤ √(M/5)`. That a
run's `j`-th gap is at least `5 + 10j` is the caller's hypothesis, not a conclusion. -/
theorem reset_arith {R : ℕ} {M : ℝ} (h : ∑ j ∈ Finset.range R, (5 + 10 * (j : ℝ)) ≤ M) :
    (R : ℝ) ≤ √(M / 5) := by
  rw [sum_reset_gaps] at h
  exact Real.le_sqrt_of_sq_le (by linarith)

/-- If every count stays at most `K` and each of `T` consecutive events raises the sum of the counts
by at least one, then `T ≤ K·|ι|`. -/
theorem capped_event_bound {ι : Type*} [Fintype ι] (c : ℕ → ι → ℕ) {T K : ℕ}
    (hcap : ∀ i, c T i ≤ K) (hstep : ∀ t < T, ∑ i, c t i + 1 ≤ ∑ i, c (t + 1) i) :
    T ≤ K * Fintype.card ι := by
  have hgrow : ∀ t ≤ T, t ≤ ∑ i, c t i := by
    intro t
    induction t with
    | zero => intro _; exact Nat.zero_le _
    | succ t ih =>
      intro ht
      have h1 := ih (Nat.le_of_succ_le ht)
      have h2 := hstep t ht
      omega
  calc T ≤ ∑ i, c T i := hgrow T le_rfl
    _ ≤ ∑ _i : ι, K := Finset.sum_le_sum fun i _ => hcap i
    _ = K * Fintype.card ι := by simp [mul_comm]

/-- **Re-entry events**: with per-index counts capped at 2, at most `2|ι|` events occur. The cap is
needed only at the last event. A run whose counts are ever reset or lowered does not satisfy `hstep`
across the reset. -/
theorem reentry_event_bound {ι : Type*} [Fintype ι] (c : ℕ → ι → ℕ) {T : ℕ}
    (hcap : ∀ i, c T i ≤ 2) (hstep : ∀ t < T, ∑ i, c t i + 1 ≤ ∑ i, c (t + 1) i) :
    T ≤ 2 * Fintype.card ι :=
  capped_event_bound c hcap hstep

/-- **Total increase**: if step `k` raises `q` by at most `b k`, then over `N` steps `q` rises by at
most the sum of the positive parts of the bounds. A step with a certified decrease has `b k < 0` and
adds nothing. -/
theorem ascent_telescope (q b : ℕ → ℝ) (N : ℕ) (h : ∀ k < N, q (k + 1) - q k ≤ b k) :
    q N - q 0 ≤ ∑ k ∈ Finset.range N, max (b k) 0 := by
  rw [← Finset.sum_range_sub]
  exact Finset.sum_le_sum fun k hk => (h k (Finset.mem_range.mp hk)).trans (le_max_left _ _)

/-! ### Headroom of the constants -/

/-- `0.99 + 2⁻⁸ + 3·10⁻³ < 1`. -/
theorem headroom_const : (0.99 : ℝ) + (1 / 2) ^ 8 + 3e-3 < 1 := by norm_num

/-- `2γ_{n+1}/10⁻⁹ ≤ 2.7·10⁻³` for `n ≤ 12000`, with `γ_k = ku/(1 − ku)` and `u = 2⁻⁵³`. -/
theorem headroom_gamma (M : FPModel) {n : ℕ} (hn : n ≤ 12000) :
    2 * M.gam (n + 1) / 1e-9 ≤ 2.7e-3 := by
  have hn' : ((n + 1 : ℕ) : ℝ) ≤ 12001 := by exact_mod_cast Nat.succ_le_succ hn
  have hx : ((n + 1 : ℕ) : ℝ) * M.u ≤ 12001 * (1 / 2) ^ 53 := by
    rw [M.hu]; exact mul_le_mul_of_nonneg_right hn' (by positivity)
  have hx1 : 12001 * (1 / 2 : ℝ) ^ 53 ≤ 1.34e-12 := by norm_num
  have hgam : M.gam (n + 1) ≤ 1.35e-12 := by
    unfold FPModel.gam
    rw [div_le_iff₀ (by linarith)]
    linarith
  rw [div_le_iff₀ (by norm_num)]
  linarith

/-- The headroom facts together, for `n ≤ 12000`: `0.99 + 2⁻⁸ + 2γ_{n+1}/10⁻⁹ + 3·10⁻⁴ < 1`. The last
term is what is left for the rounding of the stored step. -/
theorem headroom_arith (M : FPModel) {n : ℕ} (hn : n ≤ 12000) :
    (0.99 : ℝ) + (1 / 2) ^ 8 + 2 * M.gam (n + 1) / 1e-9 + 3e-4 < 1 := by
  have h1 := headroom_gamma M hn
  have h2 := headroom_const
  linarith

/-! ### A scaled lower bound on `σ_min(B)` from the 1-norm of the inverse -/

section OneNorm

variable {n : Type*} [Fintype n]

/-- The matrix 1-norm, the largest absolute column sum. -/
noncomputable def oneNorm (A : Matrix n n ℝ) : ℝ := ⨆ k, ∑ i, |A i k|

theorem col_sum_le_oneNorm (A : Matrix n n ℝ) (k : n) : ∑ i, |A i k| ≤ oneNorm A :=
  le_ciSup (f := fun k => ∑ i, |A i k|) (Set.finite_range _).bddAbove k

/-- `‖w‖₂ ≤ ‖w‖₁`. -/
theorem vn_le_sum_abs (w : n → ℝ) : vn w ≤ ∑ i, |w i| := by
  refine Real.sqrt_le_iff.mpr ⟨Finset.sum_nonneg fun i _ => abs_nonneg _, ?_⟩
  have h := Finset.sum_sq_le_sq_sum_of_nonneg (s := Finset.univ) (f := fun i => |w i|)
    fun i _ => abs_nonneg _
  simpa [dotProduct, sq_abs, ← sq] using h

/-- `‖w‖₁ ≤ √m·‖w‖₂`. -/
theorem sum_abs_le_sqrt_card (w : n → ℝ) : ∑ i, |w i| ≤ √(Fintype.card n) * vn w := by
  rw [vn, ← Real.sqrt_mul (Nat.cast_nonneg _)]
  refine Real.le_sqrt_of_sq_le ?_
  have h := sq_sum_le_card_mul_sum_sq (s := Finset.univ) (f := fun i => |w i|)
  simpa [dotProduct, sq_abs, ← sq] using h

/-- `‖Aw‖₂ ≤ √m·c·‖w‖₂` when `c` bounds every absolute column sum of `A`. -/
theorem vn_mulVec_le_oneNorm (A : Matrix n n ℝ) {c : ℝ} (hc0 : 0 ≤ c)
    (hc : ∀ k, ∑ i, |A i k| ≤ c) (w : n → ℝ) :
    vn (A *ᵥ w) ≤ √(Fintype.card n) * c * vn w := by
  have h1 : ∑ i, |(A *ᵥ w) i| ≤ c * ∑ k, |w k| := by
    calc ∑ i, |(A *ᵥ w) i| ≤ ∑ i, ∑ k, |A i k| * |w k| := by
          refine Finset.sum_le_sum fun i _ => ?_
          simp only [mulVec, dotProduct]
          exact (Finset.abs_sum_le_sum_abs _ _).trans_eq (by simp [abs_mul])
      _ = ∑ k, (∑ i, |A i k|) * |w k| := by
          rw [Finset.sum_comm]; simp [Finset.sum_mul]
      _ ≤ ∑ k, c * |w k| :=
          Finset.sum_le_sum fun k _ => mul_le_mul_of_nonneg_right (hc k) (abs_nonneg _)
      _ = c * ∑ k, |w k| := by rw [Finset.mul_sum]
  calc vn (A *ᵥ w) ≤ ∑ i, |(A *ᵥ w) i| := vn_le_sum_abs _
    _ ≤ c * ∑ k, |w k| := h1
    _ ≤ c * (√(Fintype.card n) * vn w) := mul_le_mul_of_nonneg_left (sum_abs_le_sqrt_card w) hc0
    _ = √(Fintype.card n) * c * vn w := by ring

variable [DecidableEq n]

/-- `‖v‖₂ ≤ √m·c·‖Bv‖₂` for a nonsingular `B` and any `c ≥ ‖B⁻¹‖₁` (given column by column). -/
theorem vn_le_oneNorm_inv {B : Matrix n n ℝ} (hB : IsUnit B.det) {c : ℝ} (hc0 : 0 ≤ c)
    (hc : ∀ k, ∑ i, |B⁻¹ i k| ≤ c) (v : n → ℝ) :
    vn v ≤ √(Fintype.card n) * c * vn (B *ᵥ v) := by
  have h := vn_mulVec_le_oneNorm B⁻¹ hc0 hc (B *ᵥ v)
  rwa [mulVec_mulVec, nonsing_inv_mul _ hB, one_mulVec] at h

/-- **Scaled indicator**: `σ_min(B) ≥ 1/(√m·‖B⁻¹‖₁)`, in the form `σ·‖v‖ ≤ ‖Bv‖` for every `v`. It
holds for the TRUE 1-norm of the inverse, or an upper bound on it (`vn_le_oneNorm_inv`). A condition
estimator returns a LOWER bound on `‖B⁻¹‖₁`; put in place of the norm, it gives an indicator, not a
lower bound on `σ_min(B)`. -/
theorem sigma_ind_scaled_le {B : Matrix n n ℝ} (hB : IsUnit B.det) (v : n → ℝ) :
    1 / (√(Fintype.card n) * oneNorm B⁻¹) * vn v ≤ vn (B *ᵥ v) := by
  have hN0 : 0 ≤ oneNorm B⁻¹ :=
    Real.iSup_nonneg fun k => Finset.sum_nonneg fun i _ => abs_nonneg _
  have h := vn_le_oneNorm_inv hB hN0 (col_sum_le_oneNorm B⁻¹) v
  rcases (mul_nonneg (Real.sqrt_nonneg (Fintype.card n : ℝ)) hN0).eq_or_lt with h0 | h0
  · rw [← h0]; simpa using vn_nonneg (B *ᵥ v)
  · rw [one_div, inv_mul_le_iff₀ h0]; exact h

end OneNorm

/-! ### Two facts about round-to-nearest -/

namespace FPModel

variable (M : FPModel)

/-- **Exact decision of `a − b ≤ t`** from the rounded difference `g = fl(a − b)` and its rounding
error `e = (a − b) − g`, for a double threshold `t`: accept iff `g < t`, or `g = t` and `e ≤ 0`.
`hexact` is the error-free property of the TwoSum algorithm; it is a HYPOTHESIS here, because the
laws of the abstract model do not imply it (`twosum_not_from_FPModel`). `FPModel.twosum_decision` has
no such hypothesis: it proves the property for nearest rounding on the grid of doubles. -/
theorem twosum_exact_decision {a b g e t : ℝ} (hg : g = M.fl (a - b)) (hexact : g + e = a - b)
    (ht : M.rep t) : (g < t ∨ (g = t ∧ e ≤ 0)) ↔ a - b ≤ t := by
  constructor
  · rintro (h | ⟨h, he⟩)
    · by_contra hc
      have h1 := M.fl_mono (not_le.mp hc).le
      rw [M.fl_exact t ht, ← hg] at h1
      linarith
    · linarith
  · intro h
    have h1 := M.fl_mono h
    rw [M.fl_exact t ht, ← hg] at h1
    rcases h1.lt_or_eq with h2 | h2
    · exact Or.inl h2
    · exact Or.inr ⟨h2, by linarith⟩

/-- A left-to-right rounded sum of non-negative terms, started at a non-negative value, is
non-negative. Only the monotonicity of rounding and `fl 0 = 0` are used, so each partial sum is
non-negative too. -/
theorem fl_sum_nonneg (L : List ℝ) (hL : ∀ x ∈ L, 0 ≤ x) {s : ℝ} (hs : 0 ≤ s) :
    0 ≤ L.foldl (fun s x => M.fl (s + x)) s := by
  induction L generalizing s with
  | nil => simpa using hs
  | cons x L ih =>
    simp only [List.foldl_cons]
    exact ih (fun y hy => hL y (List.mem_cons_of_mem _ hy))
      (M.fl_nonneg_of_nonneg _ (add_nonneg hs (hL x List.mem_cons_self)))

end FPModel

end QpKernelProofs
