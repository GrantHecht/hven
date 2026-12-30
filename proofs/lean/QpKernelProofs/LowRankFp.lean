import QpKernelProofs.DescentFp

/-!
# Rounding bounds of a product with `S + U Θ Uᵀ − V Vᵀ`

The code is `src/strict_fp/qp/kernel/low_rank.cpp` (`column_inner_product`, `product_body`,
`low_rank_rows`) and the rows of `src/strict_fp/qp/kernel/descent_certificate.cpp`
(`gradient_body`, `product_body`), with `sum_hi` of `src/strict_fp/qp/kernel/fp_outward.cpp`. The
model and its scope are those of `FpModel.lean`: no operation overflows.

A row is formed from TWO groups. The stored entries of `S` (after `g_j` in a gradient) are added
from left to right, the terms of `U` and then those of `V` are added from left to right in a sum
of their own, and the two sums are added. The magnitudes `a` are added in the same two groups. The
errors of the inner products are added from left to right in one group.

* `twoGroup_abs`: the two-sided bound of such a sum has the same `θ_K` as one list of `K` terms.
* `sumHi_twoGroup_ge`, `sumHi_ge`: `sum_hi` bounds the exact sum of the magnitudes.
* `rowTwoG_err`, `rowTwoH_err`: a row at the COMPUTED inner products, with and without `g`.
* `inner_err`, `weighted_err`: the inner product with a column, and its product with `θ_k`.
* `outerG_err`, `outerH_err`: a row against the EXACT inner products: the row bound and
  `Σ_k |U_jk| err_k + Σ_k |V_jk| err_k`.
* `gradient_lowRank_err`, `product_lowRank_err`: the two rows `j < vars` against `g + H x` and
  `H d`, `H = S + U Θ Uᵀ − V Vᵀ`, with every inner product formed as the code forms it.
* `innerHat_err`: `inner_err` with the bound that the code takes: 0 where nothing is added, because
  `x` (or `d`) is 0 on every variable `i < vars`.
* `gradient_plain_err`, `product_plain_err`: the rows `j ≥ vars`, in which `U` and `V` have no
  entry. There the code adds no second sum and no error of an inner product.

An overflow is outside the model. In the code it reaches the row or its bound as an infinity or a
NaN, and the row is refused.

Conditions, as the code has them: every number of terms is at most `2²⁶`, with `g_j` counted
(`CheckedHessian`: a row length plus `p + q` is below `2²⁶`, and so is the number of variables).
`vars` in `gradient_lowRank_err` and `product_lowRank_err` is any number that the lists of the inner
products do not exceed; the code takes the number of terms that it adds.
-/

namespace QpKernelProofs

namespace FPModelR

variable (M : FPModelR)

private theorem list_abs_sum_le (L : List ℝ) :
    |L.sum| ≤ (L.map fun x => |x|).sum := by
  induction L with
  | nil => simp
  | cons x xs ih =>
    simp only [List.map_cons, List.sum_cons]
    have h := abs_add_le x xs.sum
    have hx := abs_nonneg x
    linarith

private theorem list_sum_map_neg (L : List ℝ) :
    (L.map fun x => -x).sum = -L.sum := by
  induction L with
  | nil => simp
  | cons x xs ih =>
    simp only [List.map_cons, List.sum_cons, ih]
    ring

private theorem list_sum_map_sub {α : Type*} (L : List α) (f g : α → ℝ) :
    (L.map f).sum - (L.map g).sum = (L.map fun x => f x - g x).sum := by
  induction L with
  | nil => simp
  | cons x xs ih =>
    simp only [List.map_cons, List.sum_cons]
    have e : f x + (List.map f xs).sum - (g x + (List.map g xs).sum) =
        f x - g x + ((List.map f xs).sum - (List.map g xs).sum) := by ring
    rw [e, ih]

private theorem list_sum_le_sum {α : Type*} (L : List α) (f g : α → ℝ)
    (h : ∀ x ∈ L, f x ≤ g x) :
    (L.map f).sum ≤ (L.map g).sum := by
  induction L with
  | nil => simp
  | cons x xs ih =>
    simp only [List.map_cons, List.sum_cons]
    have hx := h x (List.mem_cons_self ..)
    have hxs : ∀ y ∈ xs, f y ≤ g y := fun y hy => h y (List.mem_cons_of_mem _ hy)
    have := ih hxs
    linarith

private theorem prod_abs_sum_nonneg (L : List (ℝ × ℝ)) :
    0 ≤ (L.map fun p => |p.1 * p.2|).sum := by
  apply List.sum_nonneg
  intro x hx
  obtain ⟨p, -, rfl⟩ := List.mem_map.mp hx
  exact abs_nonneg _

private theorem list_abs_sum_nonneg (L : List ℝ) :
    0 ≤ (L.map fun x => |x|).sum := by
  apply List.sum_nonneg
  intro x hx
  obtain ⟨y, -, rfl⟩ := List.mem_map.mp hx
  exact abs_nonneg y

private theorem prods_absTerm (M : FPModelR) (L : List (ℝ × ℝ)) :
    ∀ t ∈ L.map (fun p => (p.1 * p.2, M.fl (p.1 * p.2), M.η / 2)),
      M.AbsTerm t := by
  intro t ht
  obtain ⟨p, -, rfl⟩ := List.mem_map.mp ht
  exact ⟨M.fl_rep _, M.fl_err _, by linarith [M.η_pos]⟩

private theorem negProds_absTerm (M : FPModelR) (L : List (ℝ × ℝ)) :
    ∀ t ∈ L.map (fun p => (-(p.1 * p.2), -M.fl (p.1 * p.2), M.η / 2)),
      M.AbsTerm t := by
  intro t ht
  obtain ⟨p, -, rfl⟩ := List.mem_map.mp ht
  refine ⟨M.rep_neg _ (M.fl_rep _), ?_, by linarith [M.η_pos]⟩
  have h := M.fl_err (p.1 * p.2)
  have e : -M.fl (p.1 * p.2) - -(p.1 * p.2) =
      -(M.fl (p.1 * p.2) - p.1 * p.2) := by ring
  rw [e]
  simp only [abs_neg]
  exact h

private theorem absProds_absTerm (M : FPModelR) (L : List (ℝ × ℝ)) :
    ∀ t ∈ L.map (fun p => (|p.1 * p.2|, M.fl (|p.1| * |p.2|), M.η / 2)),
      M.AbsTerm t := by
  intro t ht
  obtain ⟨p, -, rfl⟩ := List.mem_map.mp ht
  refine ⟨M.fl_rep _, ?_, by linarith [M.η_pos]⟩
  have h := M.fl_err (|p.1| * |p.2|)
  have hpos : 0 ≤ |p.1| * |p.2| := mul_nonneg (abs_nonneg _) (abs_nonneg _)
  have hm : |p.1 * p.2| = |p.1| * |p.2| := abs_mul _ _
  simpa [hm, abs_of_nonneg hpos] using h

private theorem lowRank_mulVec_apply {n p q : ℕ}
    (S : Matrix (Fin n) (Fin n) ℝ) (U : Matrix (Fin n) (Fin p) ℝ)
    (Θ : Fin p → ℝ) (V : Matrix (Fin n) (Fin q) ℝ) (x : Fin n → ℝ)
    (j : Fin n) :
    ((S + U * Matrix.diagonal Θ * U.transpose - V * V.transpose).mulVec x) j =
      (∑ i, S j i * x i) +
        ((∑ k, U j k * (Θ k * (∑ i, U i k * x i))) -
          ∑ k, V j k * (∑ i, V i k * x i)) := by
  have hU : ((U * Matrix.diagonal Θ * U.transpose).mulVec x) j =
      ∑ k, U j k * (Θ k * (∑ i, U i k * x i)) := by
    rw [← Matrix.mulVec_mulVec, ← Matrix.mulVec_mulVec]
    have hD : (Matrix.diagonal Θ).mulVec (U.transpose.mulVec x) =
        fun k => Θ k * (U.transpose.mulVec x) k := by
      funext k
      exact Matrix.mulVec_diagonal Θ (U.transpose.mulVec x) k
    rw [hD]
    simp only [Matrix.mulVec_apply_eq_sum, Matrix.transpose_apply]
  have hV : ((V * V.transpose).mulVec x) j =
      ∑ k, V j k * (∑ i, V i k * x i) := by
    rw [← Matrix.mulVec_mulVec]
    simp only [Matrix.mulVec_apply_eq_sum, Matrix.transpose_apply]
  rw [Matrix.sub_mulVec, Matrix.add_mulVec]
  simp only [Pi.add_apply, Pi.sub_apply]
  rw [hU, hV]
  have hS : (Matrix.mulVec S x) j = ∑ i, S j i * x i :=
    Matrix.mulVec_apply_eq_sum S x j
  rw [hS]
  ring

/-! ### Definitions -/

/-- `s = s + a*b` over a list: the rounded products. -/
noncomputable def prods (L : List (ℝ × ℝ)) : List ℝ := L.map fun p => M.fl (p.1 * p.2)

/-- `s = s - a*b` over a list: the rounded products with the other sign. -/
noncomputable def negProds (L : List (ℝ × ℝ)) : List ℝ := L.map fun p => -M.fl (p.1 * p.2)

/-- `a += fabs(a)*fabs(b)` over a list. -/
noncomputable def absProds (L : List (ℝ × ℝ)) : List ℝ := L.map fun p => M.fl (|p.1| * |p.2|)

/-- Two sums, each added from left to right from `0.0`, then added to each other. -/
noncomputable def twoGroupFl (A B : List ℝ) : ℝ := M.fl (M.flSumFrom 0 A + M.flSumFrom 0 B)

/-- `sum_factor_formula(gamma_up(n)) = div_up(1.0, sub_dn(1.0, gamma_up(n)))`. -/
noncomputable def sumFactor (n : ℕ) : ℝ := M.divUp 1 (M.subDn 1 (M.gammaUp n))

/-- `sum_hi(s, n) = mul_up(add_up(s, eta_times(n)), sum_factor(n))`. -/
noncomputable def sumHi (s : ℝ) (n : ℕ) : ℝ := M.mulUp (M.addUp s (M.fl (n * M.η))) (M.sumFactor n)

/-- A gradient row: `g_j`, the entries of `S`, then the sum of the terms of `U` and `V`. -/
noncomputable def rowTwoG (g : ℝ) (L U V : List (ℝ × ℝ)) : ℝ :=
  M.twoGroupFl (g :: M.prods L) (M.prods U ++ M.negProds V)

/-- A row of `H d`: the same without `g_j`. -/
noncomputable def rowTwoH (L U V : List (ℝ × ℝ)) : ℝ :=
  M.twoGroupFl (M.prods L) (M.prods U ++ M.negProds V)

/-- A factor entry with its computed inner product: of `(c, t, T, f)`, the pair `(c, t)`. -/
def atHat (E : List (ℝ × ℝ × ℝ × ℝ)) : List (ℝ × ℝ) := E.map fun e => (e.1, e.2.1)

/-- A factor entry with the error bound of its inner product: the pair `(c, f)`. -/
def atErr (E : List (ℝ × ℝ × ℝ × ℝ)) : List (ℝ × ℝ) := E.map fun e => (e.1, e.2.2.2)

/-- The exact sum `Σ c·T` over `(c, t, T, f)`. -/
def exactSum (E : List (ℝ × ℝ × ℝ × ℝ)) : ℝ := (E.map fun e => e.1 * e.2.2.1).sum

/-! ### Sums of two groups -/

/-- **Two groups**: with `K` terms together, `|ŝ − Σp| ≤ θ_K Σ|p| + (1 + θ_K) Σe`, as for one list.
A term of one group passes the additions of that group and the last one, and the last one is exact
if the other group is empty. -/
theorem twoGroup_abs (A B : List (ℝ × ℝ × ℝ)) (hA : ∀ t ∈ A, M.AbsTerm t)
    (hB : ∀ t ∈ B, M.AbsTerm t) :
    |M.twoGroupFl (A.map fun t => t.2.1) (B.map fun t => t.2.1) -
        ((A.map fun t => t.1).sum + (B.map fun t => t.1).sum)| ≤
      M.θ (A.length + B.length) * ((A.map fun t => |t.1|).sum + (B.map fun t => |t.1|).sum) +
        (1 + M.θ (A.length + B.length)) *
          ((A.map fun t => t.2.2).sum + (B.map fun t => t.2.2).sum) := by
  cases A with
  | nil =>
    have h := M.flSum_abs B hB
    have hs : M.fl (M.flSumFrom 0 (B.map fun t => t.2.1)) =
        M.flSumFrom 0 (B.map fun t => t.2.1) :=
      M.fl_exact _ (M.flSumFrom_rep _ 0 M.rep_zero)
    simp only [twoGroupFl, List.map_nil, M.flSumFrom_nil, zero_add,
      List.sum_nil, List.length_nil]
    rw [hs]
    simpa using h
  | cons a As =>
    cases B with
    | nil =>
      have h := M.flSum_abs (a :: As) hA
      have hs : M.fl (M.flSumFrom 0 ((a :: As).map fun t => t.2.1)) =
          M.flSumFrom 0 ((a :: As).map fun t => t.2.1) :=
        M.fl_exact _ (M.flSumFrom_rep _ 0 M.rep_zero)
      simp only [twoGroupFl, List.map_nil, M.flSumFrom_nil, add_zero,
        List.sum_nil, List.length_nil]
      rw [hs]
      simpa using h
    | cons b Bs =>
      set sA := M.flSumFrom 0 ((a :: As).map fun t => t.2.1)
      set sB := M.flSumFrom 0 ((b :: Bs).map fun t => t.2.1)
      set SA := ((a :: As).map fun t => t.1).sum
      set SB := ((b :: Bs).map fun t => t.1).sum
      set TA := ((a :: As).map fun t => |t.1|).sum
      set TB := ((b :: Bs).map fun t => |t.1|).sum
      set EA := ((a :: As).map fun t => t.2.2).sum
      set EB := ((b :: Bs).map fun t => t.2.2).sum
      have hAfl : |sA - SA| ≤
          M.θ (a :: As).length * TA + (1 + M.θ (a :: As).length) * EA := by
        simpa [sA, SA, TA, EA] using M.flSum_abs (a :: As) hA
      have hBfl : |sB - SB| ≤
          M.θ (b :: Bs).length * TB + (1 + M.θ (b :: Bs).length) * EB := by
        simpa [sB, SB, TB, EB] using M.flSum_abs (b :: Bs) hB
      have hsArep : M.rep sA := by
        simpa [sA] using M.flSumFrom_rep ((a :: As).map fun t => t.2.1) 0 M.rep_zero
      have hsBrep : M.rep sB := by
        simpa [sB] using M.flSumFrom_rep ((b :: Bs).map fun t => t.2.1) 0 M.rep_zero
      set eA := M.θ (a :: As).length * TA + (1 + M.θ (a :: As).length) * EA
      set eB := M.θ (b :: Bs).length * TB + (1 + M.θ (b :: Bs).length) * EB
      have hAe : |sA - SA| ≤ eA := hAfl
      have hBe : |sB - SB| ≤ eB := hBfl
      have hSAabs : |SA| ≤ TA := by
        simpa [SA, TA, List.map_map, Function.comp_def]
          using list_abs_sum_le ((a :: As).map fun t => t.1)
      have hSBabs : |SB| ≤ TB := by
        simpa [SB, TB, List.map_map, Function.comp_def]
          using list_abs_sum_le ((b :: Bs).map fun t => t.1)
      have hsAabs : |sA| ≤ TA + eA := by
        have h1 : |sA| ≤ |sA - SA| + |SA| := by
          have e : sA = (sA - SA) + SA := by ring
          calc |sA| = |(sA - SA) + SA| := congrArg abs e
            _ ≤ |sA - SA| + |SA| := abs_add_le _ _
        linarith
      have hsBabs : |sB| ≤ TB + eB := by
        have h1 : |sB| ≤ |sB - SB| + |SB| := by
          have e : sB = (sB - SB) + SB := by ring
          calc |sB| = |(sB - SB) + SB| := congrArg abs e
            _ ≤ |sB - SB| + |SB| := abs_add_le _ _
        linarith
      have hsumabs : |sA + sB| ≤ TA + TB + eA + eB := by
        have h1 := abs_add_le sA sB
        linarith
      have hfladd : |M.fl (sA + sB) - (sA + sB)| ≤
          M.u * (TA + TB + eA + eB) :=
        (M.fl_add_err sA sB hsArep hsBrep).trans
          (mul_le_mul_of_nonneg_left hsumabs M.u_pos.le)
      have htri : |M.fl (sA + sB) - (SA + SB)| ≤
          M.u * (TA + TB + eA + eB) + eA + eB := by
        have e : M.fl (sA + sB) - (SA + SB) =
            (M.fl (sA + sB) - (sA + sB)) + (sA - SA) + (sB - SB) := by ring
        have h12 := abs_add_le (M.fl (sA + sB) - (sA + sB)) (sA - SA)
        have h123 := abs_add_le
          ((M.fl (sA + sB) - (sA + sB)) + (sA - SA)) (sB - SB)
        rw [e]
        linarith
      have hlin : M.u * (TA + TB + eA + eB) + eA + eB =
          M.θ ((a :: As).length + 1) * TA + M.θ ((b :: Bs).length + 1) * TB +
            (1 + M.θ ((a :: As).length + 1)) * EA +
            (1 + M.θ ((b :: Bs).length + 1)) * EB := by
        simp only [eA, eB]
        rw [M.θ_succ (a :: As).length, M.θ_succ (b :: Bs).length]
        ring
      have hTA0 : 0 ≤ TA := by
        simpa [TA, List.map_map, Function.comp_def]
          using list_abs_sum_nonneg ((a :: As).map fun t => t.1)
      have hTB0 : 0 ≤ TB := by
        simpa [TB, List.map_map, Function.comp_def]
          using list_abs_sum_nonneg ((b :: Bs).map fun t => t.1)
      have hEA0 : 0 ≤ EA := by
        apply List.sum_nonneg
        intro x hx
        obtain ⟨t, ht, rfl⟩ := List.mem_map.mp hx
        exact (hA t ht).2.2
      have hEB0 : 0 ≤ EB := by
        apply List.sum_nonneg
        intro x hx
        obtain ⟨t, ht, rfl⟩ := List.mem_map.mp hx
        exact (hB t ht).2.2
      have hb1 : 1 ≤ (b :: Bs).length := by simp
      have ha1 : 1 ≤ (a :: As).length := by simp
      have hθA : M.θ ((a :: As).length + 1) ≤
          M.θ ((a :: As).length + (b :: Bs).length) :=
        M.θ_mono (by omega)
      have hθB : M.θ ((b :: Bs).length + 1) ≤
          M.θ ((a :: As).length + (b :: Bs).length) :=
        M.θ_mono (by omega)
      have hTA_le := mul_le_mul_of_nonneg_right hθA hTA0
      have hTB_le := mul_le_mul_of_nonneg_right hθB hTB0
      have hEA_le : (1 + M.θ ((a :: As).length + 1)) * EA ≤
          (1 + M.θ ((a :: As).length + (b :: Bs).length)) * EA :=
        mul_le_mul_of_nonneg_right (by linarith) hEA0
      have hEB_le : (1 + M.θ ((b :: Bs).length + 1)) * EB ≤
          (1 + M.θ ((a :: As).length + (b :: Bs).length)) * EB :=
        mul_le_mul_of_nonneg_right (by linarith) hEB0
      have hbig : M.u * (TA + TB + eA + eB) + eA + eB ≤
          M.θ ((a :: As).length + (b :: Bs).length) * (TA + TB) +
            (1 + M.θ ((a :: As).length + (b :: Bs).length)) * (EA + EB) := by
        rw [hlin]
        linarith [hTA_le, hTB_le, hEA_le, hEB_le]
      have hres : |M.fl (sA + sB) - (SA + SB)| ≤
          M.θ ((a :: As).length + (b :: Bs).length) * (TA + TB) +
            (1 + M.θ ((a :: As).length + (b :: Bs).length)) * (EA + EB) :=
        htri.trans hbig
      simpa [twoGroupFl, sA, sB, SA, SB, TA, TB, EA, EB] using hres

/-- **`sum_hi` of two groups** is an upper bound of the exact sum of the magnitudes. -/
theorem sumHi_twoGroup_ge (A B : List (ℝ × ℝ)) {n : ℕ} (hn : A.length + B.length ≤ n)
    (h26 : n ≤ 2 ^ 26) :
    (A.map fun p => |p.1 * p.2|).sum + (B.map fun p => |p.1 * p.2|).sum ≤
      M.sumHi (M.twoGroupFl (M.absProds A) (M.absProds B)) n := by
  set s := M.twoGroupFl (M.absProds A) (M.absProds B)
  set S := (A.map fun p => |p.1 * p.2|).sum + (B.map fun p => |p.1 * p.2|).sum
  let AT : List (ℝ × ℝ × ℝ) :=
    A.map fun p => (|p.1 * p.2|, M.fl (|p.1| * |p.2|), M.η / 2)
  let BT : List (ℝ × ℝ × ℝ) :=
    B.map fun p => (|p.1 * p.2|, M.fl (|p.1| * |p.2|), M.η / 2)
  have hAT : ∀ t ∈ AT, M.AbsTerm t := by
    simpa [AT] using absProds_absTerm M A
  have hBT : ∀ t ∈ BT, M.AbsTerm t := by
    simpa [BT] using absProds_absTerm M B
  have h := M.twoGroup_abs AT BT hAT hBT
  have cA : AT.map (fun t => t.2.1) = M.absProds A := by
    simp [AT, absProds, List.map_map, Function.comp_def]
  have cB : BT.map (fun t => t.2.1) = M.absProds B := by
    simp [BT, absProds, List.map_map, Function.comp_def]
  have sA : (AT.map fun t => t.1).sum = (A.map fun p => |p.1 * p.2|).sum := by
    simp [AT, List.map_map, Function.comp_def]
  have sB : (BT.map fun t => t.1).sum = (B.map fun p => |p.1 * p.2|).sum := by
    simp [BT, List.map_map, Function.comp_def]
  have aA : (AT.map fun t => |t.1|).sum = (A.map fun p => |p.1 * p.2|).sum := by
    simp [AT, List.map_map, Function.comp_def]
  have aB : (BT.map fun t => |t.1|).sum = (B.map fun p => |p.1 * p.2|).sum := by
    simp [BT, List.map_map, Function.comp_def]
  have eA : (AT.map fun t => t.2.2).sum = (A.length : ℝ) * (M.η / 2) := by
    have hmap : AT.map (fun t => t.2.2) = A.map fun _ => M.η / 2 := by
      simp [AT, List.map_map, Function.comp_def]
    rw [hmap, list_sum_map_const]
  have eB : (BT.map fun t => t.2.2).sum = (B.length : ℝ) * (M.η / 2) := by
    have hmap : BT.map (fun t => t.2.2) = B.map fun _ => M.η / 2 := by
      simp [BT, List.map_map, Function.comp_def]
    rw [hmap, list_sum_map_const]
  have lA : AT.length = A.length := by simp [AT]
  have lB : BT.length = B.length := by simp [BT]
  rw [cA, cB, sA, sB, aA, aB, eA, eB, lA, lB] at h
  have herr : (A.length : ℝ) * (M.η / 2) + (B.length : ℝ) * (M.η / 2) =
      ((A.length + B.length : ℕ) : ℝ) * (M.η / 2) := by
    push_cast
    ring
  rw [herr] at h
  have hbound : |s - S| ≤
      M.θ (A.length + B.length) * S +
        (1 + M.θ (A.length + B.length)) *
          (((A.length + B.length : ℕ) : ℝ) * (M.η / 2)) := by
    simpa [s, S] using h
  have hS0 : 0 ≤ S := by
    simpa [S] using add_nonneg (prod_abs_sum_nonneg A) (prod_abs_sum_nonneg B)
  have hs0 : 0 ≤ s := by
    have hA0 : 0 ≤ M.flSumFrom 0 (M.absProds A) := by
      apply M.flSumFrom_nonneg_of
      intro q hq
      simp only [absProds, List.mem_map] at hq
      obtain ⟨p, -, rfl⟩ := hq
      exact M.fl_nonneg_of_nonneg _ (mul_nonneg (abs_nonneg _) (abs_nonneg _))
    have hB0 : 0 ≤ M.flSumFrom 0 (M.absProds B) := by
      apply M.flSumFrom_nonneg_of
      intro q hq
      simp only [absProds, List.mem_map] at hq
      obtain ⟨p, -, rfl⟩ := hq
      exact M.fl_nonneg_of_nonneg _ (mul_nonneg (abs_nonneg _) (abs_nonneg _))
    have hsum0 : 0 ≤ M.flSumFrom 0 (M.absProds A) +
        M.flSumFrom 0 (M.absProds B) := by linarith
    simpa [s, twoGroupFl] using M.fl_nonneg_of_nonneg _ hsum0
  have hS_le0 : S ≤ s + M.θ (A.length + B.length) * S +
      (1 + M.θ (A.length + B.length)) *
        (((A.length + B.length : ℕ) : ℝ) * (M.η / 2)) := by
    have hlow := (abs_le.mp hbound).1
    linarith
  have hθKγ : M.θ (A.length + B.length) ≤ M.gammaUp n :=
    (M.θ_mono hn).trans ((M.θ_le_gam (M.nat_mul_u_lt_one h26)).trans
      (M.gammaUp_bounds h26).1)
  have hθK1 : M.θ (A.length + B.length) ≤ 1 :=
    hθKγ.trans ((M.gammaUp_bounds h26).2.trans (by norm_num))
  have hKη : (1 + M.θ (A.length + B.length)) *
      (((A.length + B.length : ℕ) : ℝ) * (M.η / 2)) ≤ (n : ℝ) * M.η := by
    have hKcast : ((A.length + B.length : ℕ) : ℝ) ≤ (n : ℝ) := by
      exact_mod_cast hn
    have hK0 : 0 ≤ ((A.length + B.length : ℕ) : ℝ) := Nat.cast_nonneg _
    have hmid0 : 0 ≤ ((A.length + B.length : ℕ) : ℝ) * (M.η / 2) :=
      mul_nonneg hK0 (by linarith [M.η_pos])
    calc (1 + M.θ (A.length + B.length)) *
          (((A.length + B.length : ℕ) : ℝ) * (M.η / 2))
        ≤ 2 * (((A.length + B.length : ℕ) : ℝ) * (M.η / 2)) :=
          mul_le_mul_of_nonneg_right (by linarith) hmid0
      _ = ((A.length + B.length : ℕ) : ℝ) * M.η := by ring
      _ ≤ (n : ℝ) * M.η := mul_le_mul_of_nonneg_right hKcast M.η_pos.le
  have hS_le1 : S ≤ s + M.θ (A.length + B.length) * S + (n : ℝ) * M.η := by
    linarith
  have hS_le2 : (1 - M.θ (A.length + B.length)) * S ≤
      s + (n : ℝ) * M.η := by linarith
  have hD0 := (M.denom_hi h26).1
  have hDle := (M.denom_hi h26).2
  have hSD : M.subDn 1 (M.gammaUp n) * S ≤ s + (n : ℝ) * M.η := by
    have h1 : (1 - M.gammaUp n) * S ≤
        (1 - M.θ (A.length + B.length)) * S := by
      apply mul_le_mul_of_nonneg_right _ hS0
      linarith
    have h2 : M.subDn 1 (M.gammaUp n) * S ≤ (1 - M.gammaUp n) * S := by
      apply mul_le_mul_of_nonneg_right _ hS0
      exact hDle
    linarith
  have hSdiv : S ≤ (s + (n : ℝ) * M.η) / M.subDn 1 (M.gammaUp n) := by
    rw [le_div_iff₀ hD0]
    simpa [mul_comm] using hSD
  have hnonneg_sn : 0 ≤ s + (n : ℝ) * M.η := by
    have hη0 : 0 ≤ (n : ℝ) * M.η := mul_nonneg (Nat.cast_nonneg n) M.η_pos.le
    linarith
  have hSF : (1 / M.subDn 1 (M.gammaUp n)) ≤ M.sumFactor n := by
    simp only [sumFactor]
    exact M.divUp_ge 1 _
  have hSF0 : 0 ≤ M.sumFactor n := by
    have h1 : 0 < 1 / M.subDn 1 (M.gammaUp n) := one_div_pos.mpr hD0
    linarith
  have hstep1 : S ≤ (s + (n : ℝ) * M.η) * M.sumFactor n := by
    calc S ≤ (s + (n : ℝ) * M.η) / M.subDn 1 (M.gammaUp n) := hSdiv
      _ = (s + (n : ℝ) * M.η) * (1 / M.subDn 1 (M.gammaUp n)) := by
          rw [div_eq_mul_one_div]
      _ ≤ (s + (n : ℝ) * M.η) * M.sumFactor n :=
          mul_le_mul_of_nonneg_left hSF hnonneg_sn
  have hAd : s + (n : ℝ) * M.η ≤ M.addUp s (M.fl (n * M.η)) := by
    have hfe : M.fl (n * M.η) = (n : ℝ) * M.η :=
      M.fl_nat_eta (lt_of_le_of_lt h26 (by norm_num))
    rw [hfe]
    exact M.addUp_ge s ((n : ℝ) * M.η)
  have hstep2 : (s + (n : ℝ) * M.η) * M.sumFactor n ≤
      M.addUp s (M.fl (n * M.η)) * M.sumFactor n :=
    mul_le_mul_of_nonneg_right hAd hSF0
  have hstep3 : M.addUp s (M.fl (n * M.η)) * M.sumFactor n ≤ M.sumHi s n := by
    simp only [sumHi]
    exact M.mulUp_ge _ _
  exact hstep1.trans (hstep2.trans hstep3)

/-- **`sum_hi` of one group**. -/
theorem sumHi_ge (A : List (ℝ × ℝ)) {n : ℕ} (hn : A.length ≤ n) (h26 : n ≤ 2 ^ 26) :
    (A.map fun p => |p.1 * p.2|).sum ≤ M.sumHi (M.flSumFrom 0 (M.absProds A)) n := by
  have h := M.sumHi_twoGroup_ge A [] (n := n) (by simpa using hn) h26
  have hs : M.twoGroupFl (M.absProds A) (M.absProds []) =
      M.flSumFrom 0 (M.absProds A) := by
    simp only [twoGroupFl, absProds, List.map_nil, M.flSumFrom_nil]
    rw [add_zero]
    exact M.fl_exact _ (M.flSumFrom_rep _ 0 M.rep_zero)
  simpa [hs] using h

/-! ### Rows at the computed inner products -/

/-- **A gradient row** with `r` products: the bound `ε_g` of one list holds for two groups. -/
theorem rowTwoG_err (g : ℝ) (hg : M.rep g) (L U V : List (ℝ × ℝ))
    (hr : L.length + (U.length + V.length) + 1 ≤ 2 ^ 26) {a : ℝ}
    (ha : (L.map fun p => |p.1 * p.2|).sum +
      ((U ++ V).map fun p => |p.1 * p.2|).sum ≤ a) :
    |M.rowTwoG g L U V - (g + (L.map fun p => p.1 * p.2).sum +
        ((U.map fun p => p.1 * p.2).sum - (V.map fun p => p.1 * p.2).sum))| ≤
      M.epsG g (L.length + (U.length + V.length)) a := by
  set r := L.length + (U.length + V.length) with hrdef
  let At : List (ℝ × ℝ × ℝ) :=
    (g, g, (0 : ℝ)) :: L.map fun p => (p.1 * p.2, M.fl (p.1 * p.2), M.η / 2)
  let Bt : List (ℝ × ℝ × ℝ) :=
    (U.map fun p => (p.1 * p.2, M.fl (p.1 * p.2), M.η / 2)) ++
      (V.map fun p => (-(p.1 * p.2), -M.fl (p.1 * p.2), M.η / 2))
  have hAt : ∀ t ∈ At, M.AbsTerm t := by
    intro t ht
    simp only [At, List.mem_cons] at ht
    rcases ht with rfl | htL
    · refine ⟨hg, ?_, le_rfl⟩
      have h0 : 0 ≤ M.u * |g| := mul_nonneg M.u_pos.le (abs_nonneg g)
      simpa using h0
    · exact prods_absTerm M L t htL
  have hBt : ∀ t ∈ Bt, M.AbsTerm t := by
    intro t ht
    simp only [Bt, List.mem_append] at ht
    rcases ht with htU | htV
    · exact prods_absTerm M U t htU
    · exact negProds_absTerm M V t htV
  have h := M.twoGroup_abs At Bt hAt hBt
  have cA : At.map (fun t => t.2.1) = g :: M.prods L := by
    simp [At, prods, List.map_map, Function.comp_def]
  have cB : Bt.map (fun t => t.2.1) = M.prods U ++ M.negProds V := by
    simp [Bt, prods, negProds, List.map_map, List.map_append, Function.comp_def]
  have sA : (At.map fun t => t.1).sum =
      g + (L.map fun p => p.1 * p.2).sum := by
    simp [At, List.map_map, Function.comp_def]
  have sB : (Bt.map fun t => t.1).sum =
      (U.map fun p => p.1 * p.2).sum -
        (V.map fun p => p.1 * p.2).sum := by
    have hmap : Bt.map (fun t => t.1) =
        (U.map fun p => p.1 * p.2) ++
          (V.map fun p => p.1 * p.2).map (fun x => -x) := by
      simp [Bt, List.map_map, Function.comp_def]
    rw [hmap, List.sum_append, list_sum_map_neg]
    ring
  have aA : (At.map fun t => |t.1|).sum =
      |g| + (L.map fun p => |p.1 * p.2|).sum := by
    simp [At, List.map_map, Function.comp_def]
  have aB : (Bt.map fun t => |t.1|).sum =
      (U.map fun p => |p.1 * p.2|).sum +
        (V.map fun p => |p.1 * p.2|).sum := by
    simp [Bt, List.map_map, List.map_append, Function.comp_def]
  have eA : (At.map fun t => t.2.2).sum = (L.length : ℝ) * (M.η / 2) := by
    have hmap : At.map (fun t => t.2.2) =
        (0 : ℝ) :: L.map (fun _ => M.η / 2) := by
      simp [At, List.map_map, Function.comp_def]
    rw [hmap, List.sum_cons, zero_add, list_sum_map_const]
  have eB : (Bt.map fun t => t.2.2).sum =
      (U.length : ℝ) * (M.η / 2) + (V.length : ℝ) * (M.η / 2) := by
    have hmap : Bt.map (fun t => t.2.2) =
        (U.map fun _ => M.η / 2) ++ (V.map fun _ => M.η / 2) := by
      simp [Bt, List.map_map, List.map_append, Function.comp_def]
    rw [hmap, List.sum_append, list_sum_map_const, list_sum_map_const]
  have lA : At.length = L.length + 1 := by simp [At]
  have lB : Bt.length = U.length + V.length := by simp [Bt]
  rw [cA, cB, sA, sB, aA, aB, eA, eB, lA, lB] at h
  have hlent : (L.length + 1) + (U.length + V.length) = r + 1 := by
    rw [hrdef]
    omega
  have herr_eq : (L.length : ℝ) * (M.η / 2) +
      ((U.length : ℝ) * (M.η / 2) + (V.length : ℝ) * (M.η / 2)) =
      (r : ℝ) * (M.η / 2) := by
    rw [hrdef]
    push_cast
    ring
  rw [hlent, herr_eq] at h
  have h26 : r + 1 ≤ 2 ^ 26 := by
    rw [hrdef]
    exact hr
  have hUV : ((U ++ V).map fun p => |p.1 * p.2|).sum =
      (U.map fun p => |p.1 * p.2|).sum +
        (V.map fun p => |p.1 * p.2|).sum := by
    simp [List.map_append, List.sum_append]
  have hX_le : |g| + (L.map fun p => |p.1 * p.2|).sum +
      ((U.map fun p => |p.1 * p.2|).sum +
        (V.map fun p => |p.1 * p.2|).sum) ≤ |g| + a := by
    have ha' := ha
    rw [hUV] at ha'
    linarith [abs_nonneg g]
  have hX : |g| + (L.map fun p => |p.1 * p.2|).sum +
      ((U.map fun p => |p.1 * p.2|).sum +
        (V.map fun p => |p.1 * p.2|).sum) ≤ M.addUp |g| a :=
    hX_le.trans (M.addUp_ge |g| a)
  have hX0 : 0 ≤ |g| + (L.map fun p => |p.1 * p.2|).sum +
      ((U.map fun p => |p.1 * p.2|).sum +
        (V.map fun p => |p.1 * p.2|).sum) := by
    have h1 := abs_nonneg g
    have h2 := prod_abs_sum_nonneg L
    have h3 := prod_abs_sum_nonneg U
    have h4 := prod_abs_sum_nonneg V
    linarith
  have hK := M.nat_mul_u_lt_one h26
  have hΓ := (M.gammaUp_bounds h26).1
  have hθΓ : M.θ (r + 1) ≤ M.gammaUp (r + 1) :=
    (M.θ_le_gam hK).trans hΓ
  have hθ1 : M.θ (r + 1) ≤ 1 :=
    hθΓ.trans ((M.gammaUp_bounds h26).2.trans (by norm_num))
  have hΓ0 : 0 ≤ M.gammaUp (r + 1) :=
    le_trans (mul_nonneg (Nat.cast_nonneg _) M.u_pos.le)
      ((M.gam_ge_mul hK).trans hΓ)
  have hθmul : M.θ (r + 1) *
      (|g| + (L.map fun p => |p.1 * p.2|).sum +
        ((U.map fun p => |p.1 * p.2|).sum +
          (V.map fun p => |p.1 * p.2|).sum)) ≤
      M.gammaUp (r + 1) *
        (|g| + (L.map fun p => |p.1 * p.2|).sum +
          ((U.map fun p => |p.1 * p.2|).sum +
            (V.map fun p => |p.1 * p.2|).sum)) :=
    mul_le_mul_of_nonneg_right hθΓ hX0
  have hmul : M.gammaUp (r + 1) *
      (|g| + (L.map fun p => |p.1 * p.2|).sum +
        ((U.map fun p => |p.1 * p.2|).sum +
          (V.map fun p => |p.1 * p.2|).sum)) ≤
      M.mulUp (M.gammaUp (r + 1)) (M.addUp |g| a) :=
    (mul_le_mul_of_nonneg_left hX hΓ0).trans (M.mulUp_ge _ _)
  have hη : (1 + M.θ (r + 1)) * ((r : ℝ) * (M.η / 2)) ≤ (r : ℝ) * M.η := by
    have h0 : 0 ≤ (r : ℝ) * M.η := mul_nonneg (Nat.cast_nonneg r) M.η_pos.le
    nlinarith
  have hfe : M.fl (r * M.η) = (r : ℝ) * M.η :=
    M.fl_nat_eta (lt_of_lt_of_le (Nat.lt_of_succ_le h26) (by norm_num))
  have hadd := M.addUp_ge (M.mulUp (M.gammaUp (r + 1)) (M.addUp |g| a))
    (M.fl (r * M.η))
  simp only [rowTwoG, epsG]
  linarith

/-- **A row of `H d`** with `r` products: the bound `ε_h` of one list holds for two groups. -/
theorem rowTwoH_err (L U V : List (ℝ × ℝ))
    (hr : L.length + (U.length + V.length) ≤ 2 ^ 26) {a : ℝ}
    (ha : (L.map fun p => |p.1 * p.2|).sum +
      ((U ++ V).map fun p => |p.1 * p.2|).sum ≤ a) :
    |M.rowTwoH L U V - ((L.map fun p => p.1 * p.2).sum +
        ((U.map fun p => p.1 * p.2).sum - (V.map fun p => p.1 * p.2).sum))| ≤
      M.epsH (L.length + (U.length + V.length)) a := by
  set r := L.length + (U.length + V.length) with hrdef
  have hr' : r ≤ 2 ^ 26 := by
    rw [hrdef]
    exact hr
  let At : List (ℝ × ℝ × ℝ) :=
    L.map fun p => (p.1 * p.2, M.fl (p.1 * p.2), M.η / 2)
  let Bt : List (ℝ × ℝ × ℝ) :=
    (U.map fun p => (p.1 * p.2, M.fl (p.1 * p.2), M.η / 2)) ++
      (V.map fun p => (-(p.1 * p.2), -M.fl (p.1 * p.2), M.η / 2))
  have hAt : ∀ t ∈ At, M.AbsTerm t := by
    simpa [At] using prods_absTerm M L
  have hBt : ∀ t ∈ Bt, M.AbsTerm t := by
    intro t ht
    simp only [Bt, List.mem_append] at ht
    rcases ht with htU | htV
    · exact prods_absTerm M U t htU
    · exact negProds_absTerm M V t htV
  have h := M.twoGroup_abs At Bt hAt hBt
  have cA : At.map (fun t => t.2.1) = M.prods L := by
    simp [At, prods, List.map_map, Function.comp_def]
  have cB : Bt.map (fun t => t.2.1) = M.prods U ++ M.negProds V := by
    simp [Bt, prods, negProds, List.map_map, List.map_append, Function.comp_def]
  have sA : (At.map fun t => t.1).sum =
      (L.map fun p => p.1 * p.2).sum := by
    simp [At, List.map_map, Function.comp_def]
  have sB : (Bt.map fun t => t.1).sum =
      (U.map fun p => p.1 * p.2).sum -
        (V.map fun p => p.1 * p.2).sum := by
    have hmap : Bt.map (fun t => t.1) =
        (U.map fun p => p.1 * p.2) ++
          (V.map fun p => p.1 * p.2).map (fun x => -x) := by
      simp [Bt, List.map_map, Function.comp_def]
    rw [hmap, List.sum_append, list_sum_map_neg]
    ring
  have aA : (At.map fun t => |t.1|).sum =
      (L.map fun p => |p.1 * p.2|).sum := by
    simp [At, List.map_map, Function.comp_def]
  have aB : (Bt.map fun t => |t.1|).sum =
      (U.map fun p => |p.1 * p.2|).sum +
        (V.map fun p => |p.1 * p.2|).sum := by
    simp [Bt, List.map_map, List.map_append, Function.comp_def]
  have eA : (At.map fun t => t.2.2).sum = (L.length : ℝ) * (M.η / 2) := by
    have hmap : At.map (fun t => t.2.2) = L.map fun _ => M.η / 2 := by
      simp [At, List.map_map, Function.comp_def]
    rw [hmap, list_sum_map_const]
  have eB : (Bt.map fun t => t.2.2).sum =
      (U.length : ℝ) * (M.η / 2) + (V.length : ℝ) * (M.η / 2) := by
    have hmap : Bt.map (fun t => t.2.2) =
        (U.map fun _ => M.η / 2) ++ (V.map fun _ => M.η / 2) := by
      simp [Bt, List.map_map, List.map_append, Function.comp_def]
    rw [hmap, List.sum_append, list_sum_map_const, list_sum_map_const]
  have lA : At.length = L.length := by simp [At]
  have lB : Bt.length = U.length + V.length := by simp [Bt]
  rw [cA, cB, sA, sB, aA, aB, eA, eB, lA, lB] at h
  have hlent : L.length + (U.length + V.length) = r := hrdef.symm
  have herr_eq : (L.length : ℝ) * (M.η / 2) +
      ((U.length : ℝ) * (M.η / 2) + (V.length : ℝ) * (M.η / 2)) =
      (r : ℝ) * (M.η / 2) := by
    rw [hrdef]
    push_cast
    ring
  rw [hlent, herr_eq] at h
  have hUV : ((U ++ V).map fun p => |p.1 * p.2|).sum =
      (U.map fun p => |p.1 * p.2|).sum +
        (V.map fun p => |p.1 * p.2|).sum := by
    simp [List.map_append, List.sum_append]
  have hX_le : (L.map fun p => |p.1 * p.2|).sum +
      ((U.map fun p => |p.1 * p.2|).sum +
        (V.map fun p => |p.1 * p.2|).sum) ≤ a := by
    have ha' := ha
    rw [hUV] at ha'
    linarith
  have hX0 : 0 ≤ (L.map fun p => |p.1 * p.2|).sum +
      ((U.map fun p => |p.1 * p.2|).sum +
        (V.map fun p => |p.1 * p.2|).sum) := by
    have h1 := prod_abs_sum_nonneg L
    have h2 := prod_abs_sum_nonneg U
    have h3 := prod_abs_sum_nonneg V
    linarith
  have hK := M.nat_mul_u_lt_one hr'
  have hΓ := (M.gammaUp_bounds hr').1
  have hθΓ : M.θ r ≤ M.gammaUp r := (M.θ_le_gam hK).trans hΓ
  have hθ1 : M.θ r ≤ 1 := hθΓ.trans ((M.gammaUp_bounds hr').2.trans (by norm_num))
  have hΓ0 : 0 ≤ M.gammaUp r :=
    le_trans (mul_nonneg (Nat.cast_nonneg _) M.u_pos.le)
      ((M.gam_ge_mul hK).trans hΓ)
  have hθmul : M.θ r *
      ((L.map fun p => |p.1 * p.2|).sum +
        ((U.map fun p => |p.1 * p.2|).sum +
          (V.map fun p => |p.1 * p.2|).sum)) ≤
      M.gammaUp r *
        ((L.map fun p => |p.1 * p.2|).sum +
          ((U.map fun p => |p.1 * p.2|).sum +
            (V.map fun p => |p.1 * p.2|).sum)) :=
    mul_le_mul_of_nonneg_right hθΓ hX0
  have hmul : M.gammaUp r *
      ((L.map fun p => |p.1 * p.2|).sum +
        ((U.map fun p => |p.1 * p.2|).sum +
          (V.map fun p => |p.1 * p.2|).sum)) ≤
      M.mulUp (M.gammaUp r) a :=
    (mul_le_mul_of_nonneg_left hX_le hΓ0).trans (M.mulUp_ge _ _)
  have hη : (1 + M.θ r) * ((r : ℝ) * (M.η / 2)) ≤ (r : ℝ) * M.η := by
    have h0 : 0 ≤ (r : ℝ) * M.η := mul_nonneg (Nat.cast_nonneg r) M.η_pos.le
    nlinarith
  have hfe : M.fl (r * M.η) = (r : ℝ) * M.η :=
    M.fl_nat_eta (lt_of_le_of_lt hr' (by norm_num))
  have hadd := M.addUp_ge (M.mulUp (M.gammaUp r) a) (M.fl (r * M.η))
  simp only [rowTwoH, epsH]
  linarith

/-! ### Inner products with a column -/

/-- **`column_inner_product`**: `L` holds the pairs that are added, all or those with `d_i ≠ 0` (the
others are zero in the exact sum), and `n ≥ L.length` is the number of variables. -/
theorem inner_err (L : List (ℝ × ℝ)) {n : ℕ} (hn : L.length ≤ n) (h26 : n ≤ 2 ^ 26) :
    |M.flSumFrom 0 (M.prods L) - (L.map fun p => p.1 * p.2).sum| ≤
      M.epsH n (M.sumHi (M.flSumFrom 0 (M.absProds L)) n) := by
  set a := M.sumHi (M.flSumFrom 0 (M.absProds L)) n
  let L' : List (ℝ × ℝ × ℝ) :=
    L.map fun p => (p.1 * p.2, M.fl (p.1 * p.2), M.η / 2)
  have hL' : ∀ t ∈ L', M.AbsTerm t := by
    simpa [L'] using prods_absTerm M L
  have h := M.flSum_abs L' hL'
  have e1 : (L'.map fun t => t.2.1) = M.prods L := by
    simp [L', prods, List.map_map, Function.comp_def]
  have e2 : (L'.map fun t => t.1).sum =
      (L.map fun p => p.1 * p.2).sum := by
    simp [L', List.map_map, Function.comp_def]
  have e3 : (L'.map fun t => |t.1|).sum =
      (L.map fun p => |p.1 * p.2|).sum := by
    simp [L', List.map_map, Function.comp_def]
  have e4 : (L'.map fun t => t.2.2).sum = (L.length : ℝ) * (M.η / 2) := by
    have hmap : L'.map (fun t => t.2.2) = L.map fun _ => M.η / 2 := by
      simp [L', List.map_map, Function.comp_def]
    rw [hmap, list_sum_map_const]
  have hlen : L'.length = L.length := by simp [L']
  rw [e1, e2, e3, e4, hlen] at h
  have ha : (L.map fun p => |p.1 * p.2|).sum ≤ a := by
    simpa [a] using M.sumHi_ge L (n := n) hn h26
  have hlen26 : L.length ≤ 2 ^ 26 := hn.trans h26
  have hθlenγ : M.θ L.length ≤ M.gammaUp n :=
    (M.θ_mono hn).trans ((M.θ_le_gam (M.nat_mul_u_lt_one h26)).trans
      (M.gammaUp_bounds h26).1)
  have hθlen1 : M.θ L.length ≤ 1 :=
    hθlenγ.trans ((M.gammaUp_bounds h26).2.trans (by norm_num))
  have hΓ0 : 0 ≤ M.gammaUp n :=
    le_trans (mul_nonneg (Nat.cast_nonneg n) M.u_pos.le)
      ((M.gam_ge_mul (M.nat_mul_u_lt_one h26)).trans
        ((M.gammaUp_bounds h26).1))
  have hS0 : 0 ≤ (L.map fun p => |p.1 * p.2|).sum := prod_abs_sum_nonneg L
  have h1 : M.θ L.length * (L.map fun p => |p.1 * p.2|).sum ≤
      M.gammaUp n * a :=
    mul_le_mul hθlenγ ha hS0 hΓ0
  have h2 : (1 + M.θ L.length) * ((L.length : ℝ) * (M.η / 2)) ≤
      (n : ℝ) * M.η := by
    have hlen_cast : (L.length : ℝ) ≤ (n : ℝ) := by exact_mod_cast hn
    have hη0 : 0 ≤ (L.length : ℝ) * M.η :=
      mul_nonneg (Nat.cast_nonneg _) M.η_pos.le
    have h3 : (1 + M.θ L.length) * ((L.length : ℝ) * (M.η / 2)) ≤
        (L.length : ℝ) * M.η := by nlinarith
    have h4 : (L.length : ℝ) * M.η ≤ (n : ℝ) * M.η :=
      mul_le_mul_of_nonneg_right hlen_cast M.η_pos.le
    linarith
  have hbound : |M.flSumFrom 0 (M.prods L) -
      (L.map fun p => p.1 * p.2).sum| ≤
      M.gammaUp n * a + (n : ℝ) * M.η := by
    linarith
  have hfe : M.fl (n * M.η) = (n : ℝ) * M.η :=
    M.fl_nat_eta (lt_of_le_of_lt h26 (by norm_num))
  have hA := M.mulUp_ge (M.gammaUp n) a
  have hB := M.addUp_ge (M.mulUp (M.gammaUp n) a) (M.fl (n * M.η))
  have hfinal : M.gammaUp n * a + (n : ℝ) * M.η ≤ M.epsH n a := by
    simp only [epsH]
    linarith
  exact hbound.trans hfinal

/-- **`t = theta * s`** against `θ S`, where `|s − S| ≤ e`. -/
theorem weighted_err {θk s S e : ℝ} (hθ : 0 ≤ θk) (h : |s - S| ≤ e) :
    |M.fl (θk * s) - θk * S| ≤
      M.addUp (M.mulUp θk e)
        (M.addUp (M.mulUp (M.mulUp (M.gammaUp 1) θk) (M.addUp |s| e))
          (M.fl ((1 : ℕ) * M.η))) := by
  have he0 : 0 ≤ e := (abs_nonneg _).trans h
  have hfl : |M.fl (θk * s) - θk * s| ≤
      M.u * (θk * |s|) + M.η / 2 := by
    have h := M.fl_err (θk * s)
    simpa [abs_mul, abs_of_nonneg hθ] using h
  have hdiff : |θk * s - θk * S| ≤ θk * e := by
    have e1 : θk * s - θk * S = θk * (s - S) := by ring
    rw [e1, abs_mul, abs_of_nonneg hθ]
    exact mul_le_mul_of_nonneg_left h hθ
  have hmain : |M.fl (θk * s) - θk * S| ≤
      M.u * (θk * |s|) + M.η / 2 + θk * e := by
    have e1 : M.fl (θk * s) - θk * S =
        (M.fl (θk * s) - θk * s) + (θk * s - θk * S) := by ring
    have htriangle := abs_add_le (M.fl (θk * s) - θk * s) (θk * s - θk * S)
    rw [e1]
    linarith
  have h1K : (1 : ℕ) ≤ 2 ^ 26 := by norm_num
  have hgu : M.u ≤ M.gammaUp 1 := by
    have hgm := M.gam_ge_mul (M.nat_mul_u_lt_one h1K)
    have hgm' : M.u ≤ M.gam 1 := by simpa using hgm
    exact hgm'.trans (M.gammaUp_bounds h1K).1
  have hΓ0 : 0 ≤ M.gammaUp 1 := M.u_pos.le.trans hgu
  have hθθ : M.u * θk ≤ M.gammaUp 1 * θk :=
    mul_le_mul_of_nonneg_right hgu hθ
  have hΓθ : M.gammaUp 1 * θk ≤ M.mulUp (M.gammaUp 1) θk :=
    M.mulUp_ge _ _
  have hD0 : 0 ≤ M.mulUp (M.gammaUp 1) θk :=
    (mul_nonneg hΓ0 hθ).trans (M.mulUp_ge _ _)
  have hsabs : |s| ≤ M.addUp |s| e := by
    have h1 := M.addUp_ge |s| e
    linarith [abs_nonneg s]
  have hu1 : M.u * (θk * |s|) ≤ M.mulUp (M.gammaUp 1) θk * |s| := by
    have h1 : M.u * θk * |s| ≤ M.mulUp (M.gammaUp 1) θk * |s| :=
      mul_le_mul_of_nonneg_right (hθθ.trans hΓθ) (abs_nonneg s)
    simpa [mul_assoc] using h1
  have hu2 : M.mulUp (M.gammaUp 1) θk * |s| ≤
      M.mulUp (M.mulUp (M.gammaUp 1) θk) (M.addUp |s| e) := by
    have h2 : M.mulUp (M.gammaUp 1) θk * |s| ≤
        M.mulUp (M.gammaUp 1) θk * M.addUp |s| e :=
      mul_le_mul_of_nonneg_left hsabs hD0
    exact h2.trans (M.mulUp_ge _ _)
  have hpiece1 : M.u * (θk * |s|) ≤
      M.mulUp (M.mulUp (M.gammaUp 1) θk) (M.addUp |s| e) :=
    hu1.trans hu2
  have hpiece2 : θk * e ≤ M.mulUp θk e := M.mulUp_ge _ _
  have hflη : M.fl ((1 : ℕ) * M.η) = M.η := by
    have h := M.fl_nat_eta (N := 1) (by norm_num)
    simpa using h
  have hpiece3 : M.η / 2 ≤ M.fl ((1 : ℕ) * M.η) := by
    rw [hflη]
    linarith [M.η_pos]
  have hadd1 := M.addUp_ge
    (M.mulUp (M.mulUp (M.gammaUp 1) θk) (M.addUp |s| e))
    (M.fl ((1 : ℕ) * M.η))
  have hadd2 := M.addUp_ge (M.mulUp θk e)
    (M.addUp (M.mulUp (M.mulUp (M.gammaUp 1) θk) (M.addUp |s| e))
      (M.fl ((1 : ℕ) * M.η)))
  have hA : M.u * (θk * |s|) + M.η / 2 ≤
      M.mulUp (M.mulUp (M.gammaUp 1) θk) (M.addUp |s| e) +
        M.fl ((1 : ℕ) * M.η) := add_le_add hpiece1 hpiece3
  have hB : M.u * (θk * |s|) + M.η / 2 + θk * e ≤
      (M.mulUp (M.mulUp (M.gammaUp 1) θk) (M.addUp |s| e) +
        M.fl ((1 : ℕ) * M.η)) + M.mulUp θk e :=
    add_le_add hA hpiece2
  have hC := add_le_add hadd1 (le_refl (M.mulUp θk e))
  have hchain : M.u * (θk * |s|) + M.η / 2 + θk * e ≤
      M.addUp (M.mulUp θk e)
        (M.addUp (M.mulUp (M.mulUp (M.gammaUp 1) θk) (M.addUp |s| e))
          (M.fl ((1 : ℕ) * M.η))) := by
    calc M.u * (θk * |s|) + M.η / 2 + θk * e
        ≤ (M.mulUp (M.mulUp (M.gammaUp 1) θk) (M.addUp |s| e) +
            M.fl ((1 : ℕ) * M.η)) + M.mulUp θk e := hB
      _ ≤ M.addUp (M.mulUp (M.mulUp (M.gammaUp 1) θk) (M.addUp |s| e))
            (M.fl ((1 : ℕ) * M.η)) + M.mulUp θk e := hC
      _ = M.mulUp θk e +
            M.addUp (M.mulUp (M.mulUp (M.gammaUp 1) θk) (M.addUp |s| e))
              (M.fl ((1 : ℕ) * M.η)) := by ring
      _ ≤ M.addUp (M.mulUp θk e)
            (M.addUp (M.mulUp (M.mulUp (M.gammaUp 1) θk) (M.addUp |s| e))
              (M.fl ((1 : ℕ) * M.η))) := hadd2
  exact hmain.trans hchain

private theorem atHat_exact_err (M : FPModelR) (U V : List (ℝ × ℝ × ℝ × ℝ))
    (hU : ∀ e ∈ U, |e.2.1 - e.2.2.1| ≤ e.2.2.2)
    (hV : ∀ e ∈ V, |e.2.1 - e.2.2.1| ≤ e.2.2.2)
    (h26 : U.length + V.length ≤ 2 ^ 26) :
    |((atHat U).map fun p => p.1 * p.2).sum -
        ((atHat V).map fun p => p.1 * p.2).sum -
        (exactSum U - exactSum V)| ≤
      M.sumHi (M.flSumFrom 0 (M.absProds (atErr U ++ atErr V)))
        (U.length + V.length) := by
  have hUhat : ((atHat U).map fun p => p.1 * p.2).sum =
      (U.map fun e => e.1 * e.2.1).sum := by
    simp [atHat, List.map_map, Function.comp_def]
  have hVhat : ((atHat V).map fun p => p.1 * p.2).sum =
      (V.map fun e => e.1 * e.2.1).sum := by
    simp [atHat, List.map_map, Function.comp_def]
  have hdiffU : |(U.map fun e => e.1 * e.2.1).sum -
      (U.map fun e => e.1 * e.2.2.1).sum| ≤
      (U.map fun e => |e.1| * e.2.2.2).sum := by
    have e : (U.map fun e => e.1 * e.2.1).sum -
        (U.map fun e => e.1 * e.2.2.1).sum =
        (U.map fun e => e.1 * e.2.1 - e.1 * e.2.2.1).sum :=
      list_sum_map_sub U (fun e => e.1 * e.2.1) (fun e => e.1 * e.2.2.1)
    rw [e]
    calc |(U.map fun e => e.1 * e.2.1 - e.1 * e.2.2.1).sum|
        ≤ ((U.map fun e => e.1 * e.2.1 - e.1 * e.2.2.1).map
            fun x => |x|).sum := list_abs_sum_le _
      _ = (U.map fun e => |e.1 * e.2.1 - e.1 * e.2.2.1|).sum := by
          simp [List.map_map, Function.comp_def]
      _ ≤ (U.map fun e => |e.1| * e.2.2.2).sum := by
          apply list_sum_le_sum
          intro e he
          have hf0 : 0 ≤ e.2.2.2 := (abs_nonneg _).trans (hU e he)
          calc |e.1 * e.2.1 - e.1 * e.2.2.1|
              = |e.1 * (e.2.1 - e.2.2.1)| := by
                rw [show e.1 * e.2.1 - e.1 * e.2.2.1 =
                  e.1 * (e.2.1 - e.2.2.1) by ring]
            _ = |e.1| * |e.2.1 - e.2.2.1| := abs_mul _ _
            _ ≤ |e.1| * e.2.2.2 :=
                mul_le_mul_of_nonneg_left (hU e he) (abs_nonneg _)
  have hdiffV : |(V.map fun e => e.1 * e.2.1).sum -
      (V.map fun e => e.1 * e.2.2.1).sum| ≤
      (V.map fun e => |e.1| * e.2.2.2).sum := by
    have e : (V.map fun e => e.1 * e.2.1).sum -
        (V.map fun e => e.1 * e.2.2.1).sum =
        (V.map fun e => e.1 * e.2.1 - e.1 * e.2.2.1).sum :=
      list_sum_map_sub V (fun e => e.1 * e.2.1) (fun e => e.1 * e.2.2.1)
    rw [e]
    calc |(V.map fun e => e.1 * e.2.1 - e.1 * e.2.2.1).sum|
        ≤ ((V.map fun e => e.1 * e.2.1 - e.1 * e.2.2.1).map
            fun x => |x|).sum := list_abs_sum_le _
      _ = (V.map fun e => |e.1 * e.2.1 - e.1 * e.2.2.1|).sum := by
          simp [List.map_map, Function.comp_def]
      _ ≤ (V.map fun e => |e.1| * e.2.2.2).sum := by
          apply list_sum_le_sum
          intro e he
          have hf0 : 0 ≤ e.2.2.2 := (abs_nonneg _).trans (hV e he)
          calc |e.1 * e.2.1 - e.1 * e.2.2.1|
              = |e.1 * (e.2.1 - e.2.2.1)| := by
                rw [show e.1 * e.2.1 - e.1 * e.2.2.1 =
                  e.1 * (e.2.1 - e.2.2.1) by ring]
            _ = |e.1| * |e.2.1 - e.2.2.1| := abs_mul _ _
            _ ≤ |e.1| * e.2.2.2 :=
                mul_le_mul_of_nonneg_left (hV e he) (abs_nonneg _)
  have hUerrEq : (U.map fun e => |e.1| * e.2.2.2).sum =
      ((atErr U).map fun p => |p.1 * p.2|).sum := by
    have hmap : (atErr U).map (fun p => |p.1 * p.2|) =
        U.map fun e => |e.1 * e.2.2.2| := by
      simp [atErr, List.map_map, Function.comp_def]
    rw [hmap]
    apply le_antisymm
    · apply list_sum_le_sum
      intro e he
      have hf0 : 0 ≤ e.2.2.2 := (abs_nonneg _).trans (hU e he)
      simpa [abs_mul, abs_of_nonneg hf0]
    · apply list_sum_le_sum
      intro e he
      have hf0 : 0 ≤ e.2.2.2 := (abs_nonneg _).trans (hU e he)
      simpa [abs_mul, abs_of_nonneg hf0]
  have hVerrEq : (V.map fun e => |e.1| * e.2.2.2).sum =
      ((atErr V).map fun p => |p.1 * p.2|).sum := by
    have hmap : (atErr V).map (fun p => |p.1 * p.2|) =
        V.map fun e => |e.1 * e.2.2.2| := by
      simp [atErr, List.map_map, Function.comp_def]
    rw [hmap]
    apply le_antisymm
    · apply list_sum_le_sum
      intro e he
      have hf0 : 0 ≤ e.2.2.2 := (abs_nonneg _).trans (hV e he)
      simpa [abs_mul, abs_of_nonneg hf0]
    · apply list_sum_le_sum
      intro e he
      have hf0 : 0 ≤ e.2.2.2 := (abs_nonneg _).trans (hV e he)
      simpa [abs_mul, abs_of_nonneg hf0]
  have htotEq : ((atErr U).map fun p => |p.1 * p.2|).sum +
      ((atErr V).map fun p => |p.1 * p.2|).sum =
      ((atErr U ++ atErr V).map fun p => |p.1 * p.2|).sum := by
    simp [List.map_append, List.sum_append]
  have hdiff : |((atHat U).map fun p => p.1 * p.2).sum -
      ((atHat V).map fun p => p.1 * p.2).sum -
      (exactSum U - exactSum V)| ≤
      ((atErr U ++ atErr V).map fun p => |p.1 * p.2|).sum := by
    have e : ((atHat U).map fun p => p.1 * p.2).sum -
        ((atHat V).map fun p => p.1 * p.2).sum -
        (exactSum U - exactSum V) =
        ((U.map fun e => e.1 * e.2.1).sum -
          (U.map fun e => e.1 * e.2.2.1).sum) -
        ((V.map fun e => e.1 * e.2.1).sum -
          (V.map fun e => e.1 * e.2.2.1).sum) := by
      simp only [exactSum, hUhat, hVhat]
      ring
    rw [e]
    calc |((U.map fun e => e.1 * e.2.1).sum -
          (U.map fun e => e.1 * e.2.2.1).sum) -
        ((V.map fun e => e.1 * e.2.1).sum -
          (V.map fun e => e.1 * e.2.2.1).sum)|
        ≤ |(U.map fun e => e.1 * e.2.1).sum -
            (U.map fun e => e.1 * e.2.2.1).sum| +
          |(V.map fun e => e.1 * e.2.1).sum -
            (V.map fun e => e.1 * e.2.2.1).sum| := by
          have h := abs_add_le
            ((U.map fun e => e.1 * e.2.1).sum -
              (U.map fun e => e.1 * e.2.2.1).sum)
            (-((V.map fun e => e.1 * e.2.1).sum -
              (V.map fun e => e.1 * e.2.2.1).sum))
          have e2 : ((U.map fun e => e.1 * e.2.1).sum -
                (U.map fun e => e.1 * e.2.2.1).sum) -
              ((V.map fun e => e.1 * e.2.1).sum -
                (V.map fun e => e.1 * e.2.2.1).sum) =
              ((U.map fun e => e.1 * e.2.1).sum -
                (U.map fun e => e.1 * e.2.2.1).sum) +
                (-((V.map fun e => e.1 * e.2.1).sum -
                  (V.map fun e => e.1 * e.2.2.1).sum)) := by ring
          rw [e2]
          simpa only [abs_neg] using h
      _ ≤ (U.map fun e => |e.1| * e.2.2.2).sum +
          (V.map fun e => |e.1| * e.2.2.2).sum := by
          linarith [hdiffU, hdiffV]
      _ = ((atErr U ++ atErr V).map fun p => |p.1 * p.2|).sum := by
          rw [hUerrEq, hVerrEq, htotEq]
  have hErrSum : ((atErr U ++ atErr V).map fun p => |p.1 * p.2|).sum ≤
      M.sumHi (M.flSumFrom 0 (M.absProds (atErr U ++ atErr V)))
        (U.length + V.length) :=
    M.sumHi_ge (atErr U ++ atErr V) (by simp [atErr]) h26
  exact hdiff.trans hErrSum

/-! ### Rows against the exact inner products -/

/-- **A gradient row of the whole Hessian.** Of `(c, t, T, f)` in `U` and `V`, `c` is the entry of
the factor, `t` the computed and `T` the exact inner product (with `θ_k` for `U`), and `f` the bound
of its error. The right side is the code's `ε_g,j`: the row bound at the computed inner products,
plus `sum_hi` of `Σ |c| f`. -/
theorem outerG_err (g : ℝ) (hg : M.rep g) (L : List (ℝ × ℝ)) (U V : List (ℝ × ℝ × ℝ × ℝ))
    (hU : ∀ e ∈ U, |e.2.1 - e.2.2.1| ≤ e.2.2.2) (hV : ∀ e ∈ V, |e.2.1 - e.2.2.1| ≤ e.2.2.2)
    (hr : L.length + (U.length + V.length) + 1 ≤ 2 ^ 26) :
    |M.rowTwoG g L (atHat U) (atHat V) -
        (g + (L.map fun p => p.1 * p.2).sum + (exactSum U - exactSum V))| ≤
      M.addUp
        (M.epsG g (L.length + (U.length + V.length))
          (M.sumHi (M.twoGroupFl (M.absProds L) (M.absProds (atHat U ++ atHat V)))
            (L.length + (U.length + V.length))))
        (M.sumHi (M.flSumFrom 0 (M.absProds (atErr U ++ atErr V))) (U.length + V.length)) := by
  have h26n : L.length + (U.length + V.length) ≤ 2 ^ 26 := by omega
  set a := M.sumHi
    (M.twoGroupFl (M.absProds L) (M.absProds (atHat U ++ atHat V)))
    (L.length + (U.length + V.length)) with hadef
  have hLenB : (atHat U ++ atHat V).length = U.length + V.length := by simp [atHat]
  have hAB : (L.map fun p => |p.1 * p.2|).sum +
      ((atHat U ++ atHat V).map fun p => |p.1 * p.2|).sum ≤ a := by
    have h := M.sumHi_twoGroup_ge L (atHat U ++ atHat V)
      (n := L.length + (U.length + V.length)) (by simp [hLenB]) h26n
    simpa [a] using h
  have hu : (atHat U).length = U.length := by simp [atHat]
  have hv : (atHat V).length = V.length := by simp [atHat]
  have hrU : L.length + ((atHat U).length + (atHat V).length) + 1 ≤ 2 ^ 26 := by
    rw [hu, hv]
    exact hr
  have hrow := M.rowTwoG_err g hg L (atHat U) (atHat V) hrU hAB
  rw [hu, hv] at hrow
  have hdiff := atHat_exact_err M U V hU hV (by omega)
  have htri : |M.rowTwoG g L (atHat U) (atHat V) -
      (g + (L.map fun p => p.1 * p.2).sum + (exactSum U - exactSum V))| ≤
      |M.rowTwoG g L (atHat U) (atHat V) -
        (g + (L.map fun p => p.1 * p.2).sum +
          (((atHat U).map fun p => p.1 * p.2).sum -
            ((atHat V).map fun p => p.1 * p.2).sum))| +
      |((atHat U).map fun p => p.1 * p.2).sum -
        ((atHat V).map fun p => p.1 * p.2).sum -
        (exactSum U - exactSum V)| := by
    have e : M.rowTwoG g L (atHat U) (atHat V) -
        (g + (L.map fun p => p.1 * p.2).sum + (exactSum U - exactSum V)) =
        (M.rowTwoG g L (atHat U) (atHat V) -
          (g + (L.map fun p => p.1 * p.2).sum +
            (((atHat U).map fun p => p.1 * p.2).sum -
              ((atHat V).map fun p => p.1 * p.2).sum))) +
        (((atHat U).map fun p => p.1 * p.2).sum -
          ((atHat V).map fun p => p.1 * p.2).sum -
          (exactSum U - exactSum V)) := by ring
    rw [e]
    exact abs_add_le _ _
  have hsumB : |M.rowTwoG g L (atHat U) (atHat V) -
        (g + (L.map fun p => p.1 * p.2).sum +
          (((atHat U).map fun p => p.1 * p.2).sum -
            ((atHat V).map fun p => p.1 * p.2).sum))| +
      |((atHat U).map fun p => p.1 * p.2).sum -
        ((atHat V).map fun p => p.1 * p.2).sum -
        (exactSum U - exactSum V)| ≤
      M.epsG g (L.length + (U.length + V.length)) a +
        M.sumHi (M.flSumFrom 0 (M.absProds (atErr U ++ atErr V)))
          (U.length + V.length) := by
    linarith [hrow, hdiff]
  have hadd := M.addUp_ge
    (M.epsG g (L.length + (U.length + V.length)) a)
    (M.sumHi (M.flSumFrom 0 (M.absProds (atErr U ++ atErr V)))
      (U.length + V.length))
  exact (htri.trans hsumB).trans hadd

/-- **A row of `H d` of the whole Hessian**: the same without `g_j`; the right side is `ε_h,j`. -/
theorem outerH_err (L : List (ℝ × ℝ)) (U V : List (ℝ × ℝ × ℝ × ℝ))
    (hU : ∀ e ∈ U, |e.2.1 - e.2.2.1| ≤ e.2.2.2) (hV : ∀ e ∈ V, |e.2.1 - e.2.2.1| ≤ e.2.2.2)
    (hr : L.length + (U.length + V.length) ≤ 2 ^ 26) :
    |M.rowTwoH L (atHat U) (atHat V) -
        ((L.map fun p => p.1 * p.2).sum + (exactSum U - exactSum V))| ≤
      M.addUp
        (M.epsH (L.length + (U.length + V.length))
          (M.sumHi (M.twoGroupFl (M.absProds L) (M.absProds (atHat U ++ atHat V)))
            (L.length + (U.length + V.length))))
        (M.sumHi (M.flSumFrom 0 (M.absProds (atErr U ++ atErr V))) (U.length + V.length)) := by
  set a := M.sumHi
    (M.twoGroupFl (M.absProds L) (M.absProds (atHat U ++ atHat V)))
    (L.length + (U.length + V.length)) with hadef
  have hLenB : (atHat U ++ atHat V).length = U.length + V.length := by simp [atHat]
  have hAB : (L.map fun p => |p.1 * p.2|).sum +
      ((atHat U ++ atHat V).map fun p => |p.1 * p.2|).sum ≤ a := by
    have h := M.sumHi_twoGroup_ge L (atHat U ++ atHat V)
      (n := L.length + (U.length + V.length)) (by simp [hLenB]) hr
    simpa [a] using h
  have hu : (atHat U).length = U.length := by simp [atHat]
  have hv : (atHat V).length = V.length := by simp [atHat]
  have hrU : L.length + ((atHat U).length + (atHat V).length) ≤ 2 ^ 26 := by
    rw [hu, hv]
    exact hr
  have hrow := M.rowTwoH_err L (atHat U) (atHat V) hrU hAB
  rw [hu, hv] at hrow
  have hdiff := atHat_exact_err M U V hU hV (by omega)
  have htri : |M.rowTwoH L (atHat U) (atHat V) -
      ((L.map fun p => p.1 * p.2).sum + (exactSum U - exactSum V))| ≤
      |M.rowTwoH L (atHat U) (atHat V) -
        ((L.map fun p => p.1 * p.2).sum +
          (((atHat U).map fun p => p.1 * p.2).sum -
            ((atHat V).map fun p => p.1 * p.2).sum))| +
      |((atHat U).map fun p => p.1 * p.2).sum -
        ((atHat V).map fun p => p.1 * p.2).sum -
        (exactSum U - exactSum V)| := by
    have e : M.rowTwoH L (atHat U) (atHat V) -
        ((L.map fun p => p.1 * p.2).sum + (exactSum U - exactSum V)) =
        (M.rowTwoH L (atHat U) (atHat V) -
          ((L.map fun p => p.1 * p.2).sum +
            (((atHat U).map fun p => p.1 * p.2).sum -
              ((atHat V).map fun p => p.1 * p.2).sum))) +
        (((atHat U).map fun p => p.1 * p.2).sum -
          ((atHat V).map fun p => p.1 * p.2).sum -
          (exactSum U - exactSum V)) := by ring
    rw [e]
    exact abs_add_le _ _
  have hsumB : |M.rowTwoH L (atHat U) (atHat V) -
        ((L.map fun p => p.1 * p.2).sum +
          (((atHat U).map fun p => p.1 * p.2).sum -
            ((atHat V).map fun p => p.1 * p.2).sum))| +
      |((atHat U).map fun p => p.1 * p.2).sum -
        ((atHat V).map fun p => p.1 * p.2).sum -
        (exactSum U - exactSum V)| ≤
      M.epsH (L.length + (U.length + V.length)) a +
        M.sumHi (M.flSumFrom 0 (M.absProds (atErr U ++ atErr V)))
          (U.length + V.length) := by
    linarith [hrow, hdiff]
  have hadd := M.addUp_ge
    (M.epsH (L.length + (U.length + V.length)) a)
    (M.sumHi (M.flSumFrom 0 (M.absProds (atErr U ++ atErr V)))
      (U.length + V.length))
  exact (htri.trans hsumB).trans hadd

/-! ### Rows of the whole Hessian, over matrices -/

/-- The computed inner product with a column; `L` holds the pairs that are added. -/
noncomputable def innerHat (L : List (ℝ × ℝ)) : ℝ := M.flSumFrom 0 (M.prods L)

/-- Its error bound, `n` at least the number of terms. Where nothing is added, the code sets the
inner product and its bound to 0. -/
noncomputable def innerErr : List (ℝ × ℝ) → ℕ → ℝ
  | [], _ => 0
  | e :: L, n => M.epsH n (M.sumHi (M.flSumFrom 0 (M.absProds (e :: L))) n)

/-- `inner_err` with the bound that the code takes, also where nothing is added. -/
theorem innerHat_err (L : List (ℝ × ℝ)) {n : ℕ} (hn : L.length ≤ n) (h26 : n ≤ 2 ^ 26) :
    |M.innerHat L - (L.map fun p => p.1 * p.2).sum| ≤ M.innerErr L n := by
  cases L with
  | nil => simp [innerHat, innerErr, prods]
  | cons e L => exact M.inner_err (e :: L) hn h26

/-- The error bound of `theta * s`, where `e` bounds the error of `s`. -/
noncomputable def weightErr (θk s e : ℝ) : ℝ :=
  M.addUp (M.mulUp θk e)
    (M.addUp (M.mulUp (M.mulUp (M.gammaUp 1) θk) (M.addUp |s| e)) (M.fl ((1 : ℕ) * M.η)))

/-- The terms `(c, t, T, f)` of `U` in the row `j`; `Lu k` holds the pairs of the column `k`. -/
noncomputable def entriesU {n p : ℕ} (U : Matrix (Fin n) (Fin p) ℝ) (Θ : Fin p → ℝ)
    (x : Fin n → ℝ) (Lu : Fin p → List (ℝ × ℝ)) (vars : ℕ) (j : Fin n) :
    List (ℝ × ℝ × ℝ × ℝ) :=
  (List.finRange p).map fun k =>
    (U j k, M.fl (Θ k * M.innerHat (Lu k)), Θ k * ∑ i, U i k * x i,
      M.weightErr (Θ k) (M.innerHat (Lu k)) (M.innerErr (Lu k) vars))

/-- The terms `(c, t, T, f)` of `V` in the row `j`; `Lv k` holds the pairs of the column `k`. -/
noncomputable def entriesV {n q : ℕ} (V : Matrix (Fin n) (Fin q) ℝ) (x : Fin n → ℝ)
    (Lv : Fin q → List (ℝ × ℝ)) (vars : ℕ) (j : Fin n) : List (ℝ × ℝ × ℝ × ℝ) :=
  (List.finRange q).map fun k =>
    (V j k, M.innerHat (Lv k), ∑ i, V i k * x i, M.innerErr (Lv k) vars)

/-- **A gradient row `j < vars` of the whole Hessian.** `L`, `Lu` and `Lv` hold the pairs that the
code adds; what it leaves out is zero in the exact sums (`hL`, `hLu`, `hLv`). -/
theorem gradient_lowRank_err {n p q : ℕ} (S : Matrix (Fin n) (Fin n) ℝ)
    (U : Matrix (Fin n) (Fin p) ℝ) (Θ : Fin p → ℝ) (V : Matrix (Fin n) (Fin q) ℝ)
    (g x : Fin n → ℝ) (j : Fin n) (L : List (ℝ × ℝ)) (Lu : Fin p → List (ℝ × ℝ))
    (Lv : Fin q → List (ℝ × ℝ)) {vars : ℕ} (hg : M.rep (g j)) (hΘ : ∀ k, 0 ≤ Θ k)
    (hL : (L.map fun e => e.1 * e.2).sum = ∑ i, S j i * x i)
    (hLu : ∀ k, ((Lu k).map fun e => e.1 * e.2).sum = ∑ i, U i k * x i)
    (hLv : ∀ k, ((Lv k).map fun e => e.1 * e.2).sum = ∑ i, V i k * x i)
    (hu : ∀ k, (Lu k).length ≤ vars) (hv : ∀ k, (Lv k).length ≤ vars) (hvars : vars ≤ 2 ^ 26)
    (hr : L.length + (p + q) + 1 ≤ 2 ^ 26) :
    |M.rowTwoG (g j) L (atHat (M.entriesU U Θ x Lu vars j)) (atHat (M.entriesV V x Lv vars j)) -
        (g j + ((S + U * Matrix.diagonal Θ * U.transpose - V * V.transpose).mulVec x) j)| ≤
      M.addUp
        (M.epsG (g j) (L.length + (p + q))
          (M.sumHi (M.twoGroupFl (M.absProds L)
              (M.absProds (atHat (M.entriesU U Θ x Lu vars j) ++
                atHat (M.entriesV V x Lv vars j))))
            (L.length + (p + q))))
        (M.sumHi (M.flSumFrom 0 (M.absProds (atErr (M.entriesU U Θ x Lu vars j) ++
          atErr (M.entriesV V x Lv vars j)))) (p + q)) := by
  have hUe : ∀ e ∈ M.entriesU U Θ x Lu vars j,
      |e.2.1 - e.2.2.1| ≤ e.2.2.2 := by
    intro e he
    simp only [entriesU, List.mem_map] at he
    obtain ⟨k, hk, rfl⟩ := he
    have hinner := M.innerHat_err (Lu k) (hu k) hvars
    have hinner' : |M.innerHat (Lu k) - ∑ i, U i k * x i| ≤
        M.innerErr (Lu k) vars := by
      simpa [hLu k] using hinner
    have hw := M.weighted_err (θk := Θ k) (s := M.innerHat (Lu k))
      (S := ∑ i, U i k * x i) (e := M.innerErr (Lu k) vars)
      (hΘ k) hinner'
    simpa [weightErr] using hw
  have hVe : ∀ e ∈ M.entriesV V x Lv vars j,
      |e.2.1 - e.2.2.1| ≤ e.2.2.2 := by
    intro e he
    simp only [entriesV, List.mem_map] at he
    obtain ⟨k, hk, rfl⟩ := he
    have h := M.innerHat_err (Lv k) (hv k) hvars
    simpa [hLv k] using h
  have hlenU : (M.entriesU U Θ x Lu vars j).length = p := by simp [entriesU]
  have hlenV : (M.entriesV V x Lv vars j).length = q := by simp [entriesV]
  have hr' : L.length + ((M.entriesU U Θ x Lu vars j).length +
      (M.entriesV V x Lv vars j).length) + 1 ≤ 2 ^ 26 := by
    rw [hlenU, hlenV]
    exact hr
  have hrow := M.outerG_err (g j) hg L
    (M.entriesU U Θ x Lu vars j) (M.entriesV V x Lv vars j) hUe hVe hr'
  rw [hlenU, hlenV] at hrow
  have hExactU : exactSum (M.entriesU U Θ x Lu vars j) =
      ∑ k, U j k * (Θ k * (∑ i, U i k * x i)) := by
    simp only [exactSum, entriesU, List.map_map, Function.comp_def]
    rw [← List.ofFn_eq_map, List.sum_ofFn]
  have hExactV : exactSum (M.entriesV V x Lv vars j) =
      ∑ k, V j k * (∑ i, V i k * x i) := by
    simp only [exactSum, entriesV, List.map_map, Function.comp_def]
    rw [← List.ofFn_eq_map, List.sum_ofFn]
  have hLHS : g j + (L.map fun e => e.1 * e.2).sum +
      (exactSum (M.entriesU U Θ x Lu vars j) -
        exactSum (M.entriesV V x Lv vars j)) =
      g j + ((S + U * Matrix.diagonal Θ * U.transpose - V * V.transpose).mulVec x) j := by
    rw [hL, hExactU, hExactV, lowRank_mulVec_apply S U Θ V x j]
    ring
  rw [← hLHS]
  exact hrow

/-- **A row `j < vars` of `H d`**: the same without `g_j`. -/
theorem product_lowRank_err {n p q : ℕ} (S : Matrix (Fin n) (Fin n) ℝ)
    (U : Matrix (Fin n) (Fin p) ℝ) (Θ : Fin p → ℝ) (V : Matrix (Fin n) (Fin q) ℝ)
    (d : Fin n → ℝ) (j : Fin n) (L : List (ℝ × ℝ)) (Lu : Fin p → List (ℝ × ℝ))
    (Lv : Fin q → List (ℝ × ℝ)) {vars : ℕ} (hΘ : ∀ k, 0 ≤ Θ k)
    (hL : (L.map fun e => e.1 * e.2).sum = ∑ i, S j i * d i)
    (hLu : ∀ k, ((Lu k).map fun e => e.1 * e.2).sum = ∑ i, U i k * d i)
    (hLv : ∀ k, ((Lv k).map fun e => e.1 * e.2).sum = ∑ i, V i k * d i)
    (hu : ∀ k, (Lu k).length ≤ vars) (hv : ∀ k, (Lv k).length ≤ vars) (hvars : vars ≤ 2 ^ 26)
    (hr : L.length + (p + q) ≤ 2 ^ 26) :
    |M.rowTwoH L (atHat (M.entriesU U Θ d Lu vars j)) (atHat (M.entriesV V d Lv vars j)) -
        ((S + U * Matrix.diagonal Θ * U.transpose - V * V.transpose).mulVec d) j| ≤
      M.addUp
        (M.epsH (L.length + (p + q))
          (M.sumHi (M.twoGroupFl (M.absProds L)
              (M.absProds (atHat (M.entriesU U Θ d Lu vars j) ++
                atHat (M.entriesV V d Lv vars j))))
            (L.length + (p + q))))
        (M.sumHi (M.flSumFrom 0 (M.absProds (atErr (M.entriesU U Θ d Lu vars j) ++
          atErr (M.entriesV V d Lv vars j)))) (p + q)) := by
  have hUe : ∀ e ∈ M.entriesU U Θ d Lu vars j,
      |e.2.1 - e.2.2.1| ≤ e.2.2.2 := by
    intro e he
    simp only [entriesU, List.mem_map] at he
    obtain ⟨k, hk, rfl⟩ := he
    have hinner := M.innerHat_err (Lu k) (hu k) hvars
    have hinner' : |M.innerHat (Lu k) - ∑ i, U i k * d i| ≤
        M.innerErr (Lu k) vars := by
      simpa [hLu k] using hinner
    have hw := M.weighted_err (θk := Θ k) (s := M.innerHat (Lu k))
      (S := ∑ i, U i k * d i) (e := M.innerErr (Lu k) vars)
      (hΘ k) hinner'
    simpa [weightErr] using hw
  have hVe : ∀ e ∈ M.entriesV V d Lv vars j,
      |e.2.1 - e.2.2.1| ≤ e.2.2.2 := by
    intro e he
    simp only [entriesV, List.mem_map] at he
    obtain ⟨k, hk, rfl⟩ := he
    have h := M.innerHat_err (Lv k) (hv k) hvars
    simpa [hLv k] using h
  have hlenU : (M.entriesU U Θ d Lu vars j).length = p := by simp [entriesU]
  have hlenV : (M.entriesV V d Lv vars j).length = q := by simp [entriesV]
  have hr' : L.length + ((M.entriesU U Θ d Lu vars j).length +
      (M.entriesV V d Lv vars j).length) ≤ 2 ^ 26 := by
    rw [hlenU, hlenV]
    exact hr
  have hrow := M.outerH_err L
    (M.entriesU U Θ d Lu vars j) (M.entriesV V d Lv vars j) hUe hVe hr'
  rw [hlenU, hlenV] at hrow
  have hExactU : exactSum (M.entriesU U Θ d Lu vars j) =
      ∑ k, U j k * (Θ k * (∑ i, U i k * d i)) := by
    simp only [exactSum, entriesU, List.map_map, Function.comp_def]
    rw [← List.ofFn_eq_map, List.sum_ofFn]
  have hExactV : exactSum (M.entriesV V d Lv vars j) =
      ∑ k, V j k * (∑ i, V i k * d i) := by
    simp only [exactSum, entriesV, List.map_map, Function.comp_def]
    rw [← List.ofFn_eq_map, List.sum_ofFn]
  have hLHS : (L.map fun e => e.1 * e.2).sum +
      (exactSum (M.entriesU U Θ d Lu vars j) -
        exactSum (M.entriesV V d Lv vars j)) =
      ((S + U * Matrix.diagonal Θ * U.transpose - V * V.transpose).mulVec d) j := by
    rw [hL, hExactU, hExactV, lowRank_mulVec_apply S U Θ V d j]
  rw [← hLHS]
  exact hrow

/-- **A gradient row `j ≥ vars`**: `U` and `V` have no entry there, and the row is that of `S`. -/
theorem gradient_plain_err {n p q : ℕ} (S : Matrix (Fin n) (Fin n) ℝ)
    (U : Matrix (Fin n) (Fin p) ℝ) (Θ : Fin p → ℝ) (V : Matrix (Fin n) (Fin q) ℝ)
    (g x : Fin n → ℝ) (j : Fin n) (L : List (ℝ × ℝ)) (hg : M.rep (g j))
    (hU : ∀ k, U j k = 0) (hV : ∀ k, V j k = 0)
    (hL : (L.map fun e => e.1 * e.2).sum = ∑ i, S j i * x i) (hr : L.length + 1 ≤ 2 ^ 26) :
    |M.rowGHat (g j) L -
        (g j + ((S + U * Matrix.diagonal Θ * U.transpose - V * V.transpose).mulVec x) j)| ≤
      M.epsG (g j) L.length (M.sumHi (M.flSumFrom 0 (M.absProds L)) L.length) := by
  set a := M.sumHi (M.flSumFrom 0 (M.absProds L)) L.length with hadef
  have h26 : L.length ≤ 2 ^ 26 := by omega
  have ha : (L.map fun p => |p.1 * p.2|).sum ≤ a := by
    simpa [a] using M.sumHi_ge L (n := L.length) le_rfl h26
  have hrow := M.rowGHat_err (g j) hg L hr ha
  have hmat : ((S + U * Matrix.diagonal Θ * U.transpose - V * V.transpose).mulVec x) j =
      ∑ i, S j i * x i := by
    rw [lowRank_mulVec_apply S U Θ V x j]
    have hUs : (∑ k, U j k * (Θ k * (∑ i, U i k * x i))) = 0 :=
      Finset.sum_eq_zero fun k _ => by rw [hU k, zero_mul]
    have hVs : (∑ k, V j k * (∑ i, V i k * x i)) = 0 :=
      Finset.sum_eq_zero fun k _ => by rw [hV k, zero_mul]
    rw [hUs, hVs, sub_zero, add_zero]
  have htarget : g j + ((S + U * Matrix.diagonal Θ * U.transpose - V * V.transpose).mulVec x) j =
      g j + (L.map fun e => e.1 * e.2).sum := by
    rw [hmat, hL]
  rw [htarget]
  simpa [a] using hrow

/-- **A row `j ≥ vars` of `H d`**. -/
theorem product_plain_err {n p q : ℕ} (S : Matrix (Fin n) (Fin n) ℝ)
    (U : Matrix (Fin n) (Fin p) ℝ) (Θ : Fin p → ℝ) (V : Matrix (Fin n) (Fin q) ℝ)
    (d : Fin n → ℝ) (j : Fin n) (L : List (ℝ × ℝ))
    (hU : ∀ k, U j k = 0) (hV : ∀ k, V j k = 0)
    (hL : (L.map fun e => e.1 * e.2).sum = ∑ i, S j i * d i) (hr : L.length ≤ 2 ^ 26) :
    |M.rowHHat L -
        ((S + U * Matrix.diagonal Θ * U.transpose - V * V.transpose).mulVec d) j| ≤
      M.epsH L.length (M.sumHi (M.flSumFrom 0 (M.absProds L)) L.length) := by
  set a := M.sumHi (M.flSumFrom 0 (M.absProds L)) L.length with hadef
  have ha : (L.map fun p => |p.1 * p.2|).sum ≤ a := by
    simpa [a] using M.sumHi_ge L (n := L.length) le_rfl hr
  have hrow := M.rowHHat_err L hr ha
  have hmat : ((S + U * Matrix.diagonal Θ * U.transpose - V * V.transpose).mulVec d) j =
      ∑ i, S j i * d i := by
    rw [lowRank_mulVec_apply S U Θ V d j]
    have hUs : (∑ k, U j k * (Θ k * (∑ i, U i k * d i))) = 0 :=
      Finset.sum_eq_zero fun k _ => by rw [hU k, zero_mul]
    have hVs : (∑ k, V j k * (∑ i, V i k * d i)) = 0 :=
      Finset.sum_eq_zero fun k _ => by rw [hV k, zero_mul]
    rw [hUs, hVs, sub_zero, add_zero]
  have htarget :
      ((S + U * Matrix.diagonal Θ * U.transpose - V * V.transpose).mulVec d) j =
      (L.map fun e => e.1 * e.2).sum := by
    rw [hmat, hL]
  rw [htarget]
  simpa [a] using hrow

end FPModelR

end QpKernelProofs
