import QpKernelProofs.MultiplierBound

/-!
# An error bound for the computed slope of the sum of infeasibilities

Phase 1 moves along a stored direction `p` and lowers the sum of the violations of a fixed list of
violated variables and rows. The computed slope is the rounded sum of `± rate`, one rate per member.
For a structural variable the rate is the entry `p_j` that moves it. For a row the rate is the
component of its slack in the solution of the linear system for `p`; but the slack is not stored,
the violation of the row is read from `x`, and it moves at the rate `a_iᵀp`. The two differ by the
residual of row `i` in that system. This file bounds the difference between the computed slope and
the exact slope along the stored `p`.

* `Mem`, `trueSlope`, `along_eq`: the members, and which slope is meant.
* `rowHi_ge`, `solve_split`: a computable upper reading of the residual of a row.
* `slope_split`: the splitting of the error without rounding.
* `slope_err`, `slope_neg`, `step_lowers`: the bound in the rounding model and its use.
* `defect_needed`: without the residuals of the rows the conclusion is false.
* `least_certified`: a test on computed numbers that shows that a label is the least one.

Scope. No bound of a singular value is used, so nothing is said about the exact solution of the
linear system, nor, but for `least_certified`, about the sign of a multiplier; there the error
bounds of the multipliers are a hypothesis. The step is the exact point `x + αp`: a rounded
step, a clamped or a snapped coordinate is not covered. The list of members is fixed; `step_lowers`
is about the signed distances to the sides, which are the violations only as long as no member
passes its side. That the lists contain every violated member is for the caller to ensure: a member
that is missing, also a row whose slack does not move, is missing in the conclusion too. The sums,
that of a residual included, are taken in the stored order, without fused operations. The model has
an unbounded exponent: executions with an overflow are outside.
-/

namespace QpKernelProofs.SlopeBound

open Matrix hiding vec
open QpKernelProofs MultiplierBound

variable {m : Type*} [Fintype m] [DecidableEq m]

/-! ### The members -/

/-- A member of the list of violated variables and rows. `var c j`: the structural variable `j` with
cost `c = ±1`. `row c L s r`: a row with the stored entries `L`, cost `c`, stored rate `s` of its
slack, and an upper reading `r` of `|s − aᵀp|`. The slack need not be basic: `s = ±1` for a slack
that enters, `s = 0` for one that does not move. -/
inductive Mem (m : Type*) where
  | var (c : ℝ) (j : m)
  | row (c : ℝ) (L : List (m × ℝ)) (s r : ℝ)

namespace Mem

/-- The cost. -/
def cost : Mem m → ℝ
  | var c _ => c
  | row c _ _ _ => c

/-- The rate that the code uses. -/
def rate (p : m → ℝ) : Mem m → ℝ
  | var _ j => p j
  | row _ _ s _ => s

/-- The value whose violation is counted: the variable, or the row read from `x`. -/
def val (x : m → ℝ) : Mem m → ℝ
  | var _ j => x j
  | row _ L _ _ => vec L ⬝ᵥ x

/-- The reading of the residual; 0 for a variable. -/
def defect : Mem m → ℝ
  | var _ _ => 0
  | row _ _ _ r => r

/-- What is asked of a member: the cost is `±1`, the rate is a stored number, and `r` bounds the
residual of the row. -/
def Ok (M : FPModelR) (p : m → ℝ) (q : Mem m) : Prop :=
  |q.cost| = 1 ∧ M.rep (q.rate p) ∧ |q.rate p - q.val p| ≤ q.defect

end Mem

/-- The readings of the rows of a list; a variable has none. -/
def rowReadings : List (Mem m) → List ℝ
  | [] => []
  | .var _ _ :: K => rowReadings K
  | .row _ _ _ r :: K => r :: rowReadings K

omit [Fintype m] [DecidableEq m] in
theorem rowReadings_sum (K : List (Mem m)) : (rowReadings K).sum = (K.map Mem.defect).sum := by
  induction K with
  | nil => rfl
  | cons q K ih => cases q <;> simp [rowReadings, Mem.defect, ih]

/-- **The exact slope** of the signed sum over `K` along the stored direction `p`. -/
def trueSlope (p : m → ℝ) (K : List (Mem m)) : ℝ := (K.map fun q => q.cost * q.val p).sum

/-- The signed sum `Σ c·(value)` over `K`. The sides of the members are constants and left out. -/
def signedSum (x : m → ℝ) (K : List (Mem m)) : ℝ := (K.map fun q => q.cost * q.val x).sum

/-- `trueSlope` is the slope: the signed sum changes by `α·trueSlope` from `x` to `x + αp`. -/
theorem along_eq (x p : m → ℝ) (α : ℝ) (K : List (Mem m)) :
    signedSum (x + α • p) K - signedSum x K = α * trueSlope p K := by
  have hv : ∀ q : Mem m, q.val (x + α • p) = q.val x + α * q.val p := fun q => by
    cases q <;> simp [Mem.val, dotProduct_add, dotProduct_smul]
  induction K with
  | nil => simp [signedSum, trueSlope]
  | cons q K ih =>
    simp only [signedSum, trueSlope, List.map_cons, List.sum_cons, hv] at ih ⊢
    linear_combination ih

/-! ### The residual of a row -/

section Fp

variable (M : FPModelR)

/-- An upper reading of `|g − Σ v·w_i|` from the computed value `dHat` and its rounding bound;
`P` is an upper reading of `Σ|v·w_i|`. -/
noncomputable def rowHi {l : Type*} (g : ℝ) (K : List (l × ℝ)) (w : l → ℝ) (P : ℝ) : ℝ :=
  M.addUp |dHat M g K w| (M.epsG g K.length P)

theorem rowHi_ge {l : Type*} [Fintype l] [DecidableEq l] (g : ℝ) (hg : M.rep g)
    (K : List (l × ℝ)) (w : l → ℝ) (hK : K.length + 1 ≤ 2 ^ 26) {P : ℝ}
    (hP : (K.map fun q => |q.2 * w q.1|).sum ≤ P) :
    |g - vec K ⬝ᵥ w| ≤ rowHi M g K w P := by
  have h1 := dHat_err M g hg K w hK hP
  have h2 := abs_sub_abs_le_abs_sub (g - vec K ⬝ᵥ w) (dHat M g K w)
  rw [abs_sub_comm (g - vec K ⬝ᵥ w)] at h2
  have h3 := M.addUp_ge |dHat M g K w| (M.epsG g K.length P)
  simp only [rowHi]
  linarith

omit [Fintype m] in
theorem vec_some (L : List (m × ℝ)) (j : m) :
    vec (L.map fun q => (some q.1, q.2)) (some j) = vec L j := by
  induction L with
  | nil => rfl
  | cons q L ih => simp [vec, ih, Pi.single_apply]

omit [Fintype m] in
theorem vec_none (L : List (m × ℝ)) : vec (L.map fun q => (some q.1, q.2)) none = 0 := by
  induction L with
  | nil => rfl
  | cons q L ih => simp [vec, ih]

/-- **The residual of the solve is the one that is needed.** Row `i` of `b − B p` starts from the
entry `−a_iq p_q` of the right-hand side and subtracts the basic columns, the slack column with its
entry `−1` (`none`) among them. Its exact value is `s − a_iᵀp`, the slack rate minus the rate of the
row. So the residual of the solve check, taken for the stored `p` and summed in the order that
`dHat` describes, may be used in `rowHi`, whatever the place of the slack column in the sum. Two
things to observe: `rowHi_ge` asks that the start entry is a stored number, which holds for
`p_q = ±1`; and the length that enters `rowHi` is that of the whole list, one more than the length
of `L`. If row `i` has no entry in the entering column, or the slack of another row enters, `a = 0`;
the list can then be longer than the row by one. For the row whose own slack enters, and for a slack
that is neither basic nor entering, there is no slack column in the sum, and the value has the same
form with `s = p_q` and `s = 0`. -/
theorem solve_split (L : List (m × ℝ)) (q : m) (a s : ℝ) (p : m → ℝ) :
    -(a * p q) - vec ((none, -1) :: L.map fun e => (some e.1, e.2)) ⬝ᵥ
        (fun o : Option m => o.elim s p) = s - vec ((q, a) :: L) ⬝ᵥ p := by
  have h : vec (L.map fun e => (some e.1, e.2)) ⬝ᵥ (fun o : Option m => o.elim s p) =
      vec L ⬝ᵥ p := by
    simp [dotProduct, Fintype.sum_option, vec_none, vec_some]
  simp only [vec, add_dotProduct, h]
  simp
  ring

/-! ### The bound -/

/-- **The splitting without rounding.** `V` is the list of the members that count, each with its
cost `c = ±1`, the computed rate `p̂`, the exact rate `t` of the row or variable along the stored
direction, and an upper reading `δ` of `|p̂ − t|`: 0 for a structural variable, the residual of its
row for a slack. `Out` is the same for the members left out. -/
theorem slope_split (V Out : List (ℝ × ℝ × ℝ × ℝ))
    (hV : ∀ q ∈ V, |q.1| = 1 ∧ |q.2.1 - q.2.2.1| ≤ q.2.2.2)
    (hO : ∀ q ∈ Out, |q.1| = 1 ∧ |q.2.1 - q.2.2.1| ≤ q.2.2.2) :
    |(V.map fun q => q.1 * q.2.1).sum -
        ((V.map fun q => q.1 * q.2.2.1).sum + (Out.map fun q => q.1 * q.2.2.1).sum)| ≤
      (V.map fun q => q.2.2.2).sum + (Out.map fun q => |q.2.1| + q.2.2.2).sum := by
  have key : ∀ K : List (ℝ × ℝ × ℝ × ℝ), (∀ q ∈ K, |q.1| = 1 ∧ |q.2.1 - q.2.2.1| ≤ q.2.2.2) →
      |(K.map fun q => q.1 * q.2.1).sum - (K.map fun q => q.1 * q.2.2.1).sum| ≤
        (K.map fun q => q.2.2.2).sum ∧
      |(K.map fun q => q.1 * q.2.2.1).sum| ≤ (K.map fun q => |q.2.1| + q.2.2.2).sum := by
    intro K
    induction K with
    | nil => simp
    | cons q K ih =>
      intro h
      obtain ⟨h1, h2⟩ := ih fun x hx => h x (List.mem_cons_of_mem _ hx)
      obtain ⟨c1, c2⟩ := h q List.mem_cons_self
      simp only [List.map_cons, List.sum_cons]
      have e1 : |q.1 * q.2.1 - q.1 * q.2.2.1| ≤ q.2.2.2 := by
        rw [← mul_sub, abs_mul, c1, one_mul]; exact c2
      have e2 : |q.1 * q.2.2.1| ≤ |q.2.1| + q.2.2.2 := by
        rw [abs_mul, c1, one_mul]
        have := abs_sub_abs_le_abs_sub q.2.2.1 q.2.1
        rw [abs_sub_comm] at this
        linarith
      constructor
      · have := abs_add_le (q.1 * q.2.1 - q.1 * q.2.2.1)
          ((K.map fun q => q.1 * q.2.1).sum - (K.map fun q => q.1 * q.2.2.1).sum)
        rw [show q.1 * q.2.1 + (K.map fun q => q.1 * q.2.1).sum -
          (q.1 * q.2.2.1 + (K.map fun q => q.1 * q.2.2.1).sum) = (q.1 * q.2.1 - q.1 * q.2.2.1) +
          ((K.map fun q => q.1 * q.2.1).sum - (K.map fun q => q.1 * q.2.2.1).sum) by ring]
        linarith
      · exact (abs_add_le _ _).trans (by linarith)
  have a := (key V hV).1
  have b := (key Out hO).2
  rw [← sub_sub]
  exact (abs_sub _ _).trans (by linarith)

/-- The computed slope `σ₀`: `s = 0; s = fl(s ± rate)` over `V` in the stored order. -/
noncomputable def slopeFl (p : m → ℝ) (V : List (Mem m)) : ℝ :=
  M.flSumFrom 0 (V.map fun q => q.cost * q.rate p)

/-- **The bound** `e_σ = ((Γ(|V|) ×up Σup_V |rate|) +up Σup_Out |rate|) +up Σup_rows r`, the last
sum over the rows of `V` and of `Out`. -/
noncomputable def eSlope (p : m → ℝ) (V Out : List (Mem m)) : ℝ :=
  M.addUp (M.addUp (M.mulUp (M.gammaUp V.length) (M.sumUp (V.map fun q => |q.rate p|)))
    (M.sumUp (Out.map fun q => |q.rate p|))) (M.sumUp (rowReadings (V ++ Out)))

/-- The rounding of the sum alone. The products with `±1` are exact, and a sum of stored numbers has
no underflow error, so there is no absolute term. -/
theorem slopeFl_err (p : m → ℝ) (V : List (Mem m))
    (hV : ∀ q ∈ V, q.Ok M p) (hn : V.length ≤ 2 ^ 26) :
    |slopeFl M p V - (V.map fun q => q.cost * q.rate p).sum| ≤
      M.gammaUp V.length * (V.map fun q => |q.rate p|).sum := by
  let L := V.map fun q => (q.cost * q.rate p, q.cost * q.rate p, (0 : ℝ))
  have habs : ∀ q ∈ V, |q.cost * q.rate p| = |q.rate p| := fun q hq => by
    rw [abs_mul, (hV q hq).1, one_mul]
  have hL : ∀ t ∈ L, M.AbsTerm t := by
    intro t ht
    obtain ⟨q, hq, rfl⟩ := List.mem_map.mp ht
    have h0 := mul_nonneg M.u_pos.le (abs_nonneg (q.cost * q.rate p))
    refine ⟨?_, by simpa only [sub_self, abs_zero, add_zero] using h0, le_rfl⟩
    rcases (abs_eq zero_le_one).mp (hV q hq).1 with h | h
    · simpa [h] using (hV q hq).2.1
    · simpa [h] using M.rep_neg _ (hV q hq).2.1
  have h := M.flSum_abs L hL
  have e1 : (L.map fun t => t.2.1) = V.map fun q => q.cost * q.rate p := by
    simp [L, List.map_map, Function.comp_def]
  have e2 : (L.map fun t => t.1) = V.map fun q => q.cost * q.rate p := by
    simp [L, List.map_map, Function.comp_def]
  have e3 : (L.map fun t => |t.1|) = V.map fun q => |q.rate p| := by
    simp only [L, List.map_map, Function.comp_def]
    exact List.map_congr_left habs
  have e4 : (L.map fun t => t.2.2).sum = 0 := by
    simp [L, List.map_map, Function.comp_def]
  rw [e1, e2, e3, e4, mul_zero, add_zero] at h
  refine h.trans ?_
  have hθ : M.θ L.length ≤ M.gammaUp V.length := by
    simp only [L, List.length_map]
    exact (M.θ_le_gam (M.nat_mul_u_lt_one hn)).trans (M.gammaUp_bounds hn).1
  exact mul_le_mul_of_nonneg_right hθ (List.sum_nonneg (by
    simp only [List.mem_map]; rintro _ ⟨q, -, rfl⟩; exact abs_nonneg _))

/-- **The error bound of the computed slope**, against the exact slope along the stored direction,
over all members, those left out of the sum included. A violated row whose slack is neither basic
nor entering belongs to `Out` with the rate 0 and the reading of its residual: the row still moves
at the rate `aᵀp`. -/
theorem slope_err (p : m → ℝ) (V Out : List (Mem m)) (hV : ∀ q ∈ V, q.Ok M p)
    (hO : ∀ q ∈ Out, q.Ok M p) (hn : V.length ≤ 2 ^ 26) :
    |slopeFl M p V - trueSlope p (V ++ Out)| ≤ eSlope M p V Out := by
  let f : Mem m → ℝ × ℝ × ℝ × ℝ := fun q => (q.cost, q.rate p, q.val p, q.defect)
  have hf : ∀ K : List (Mem m), (∀ q ∈ K, q.Ok M p) →
      ∀ t ∈ K.map f, |t.1| = 1 ∧ |t.2.1 - t.2.2.1| ≤ t.2.2.2 := by
    intro K hK t ht
    obtain ⟨q, hq, rfl⟩ := List.mem_map.mp ht
    exact ⟨(hK q hq).1, (hK q hq).2.2⟩
  have h1 := slope_split (V.map f) (Out.map f) (hf V hV) (hf Out hO)
  simp only [f, List.map_map, Function.comp_def, List.sum_map_add] at h1
  have h2 := slopeFl_err M p V hV hn
  have h3 : trueSlope p (V ++ Out) = (V.map fun q => q.cost * q.val p).sum +
      (Out.map fun q => q.cost * q.val p).sum := by simp [trueSlope]
  have h4 : (rowReadings (V ++ Out)).sum =
      (V.map fun q => q.defect).sum + (Out.map fun q => q.defect).sum := by
    rw [rowReadings_sum]; simp
  have hΓ : 0 ≤ M.gammaUp V.length :=
    (mul_nonneg (Nat.cast_nonneg _) M.u_pos.le).trans
      ((M.gam_ge_mul (M.nat_mul_u_lt_one hn)).trans (M.gammaUp_bounds hn).1)
  have o1 := mul_le_mul_of_nonneg_left (M.sumUp_ge (V.map fun q => |q.rate p|)) hΓ
  have o2 := M.mulUp_ge (M.gammaUp V.length) (M.sumUp (V.map fun q => |q.rate p|))
  have o3 := M.sumUp_ge (Out.map fun q => |q.rate p|)
  have o4 := M.sumUp_ge (rowReadings (V ++ Out))
  have o5 := M.addUp_ge
    (M.mulUp (M.gammaUp V.length) (M.sumUp (V.map fun q => |q.rate p|)))
    (M.sumUp (Out.map fun q => |q.rate p|))
  have o6 := M.addUp_ge
    (M.addUp (M.mulUp (M.gammaUp V.length) (M.sumUp (V.map fun q => |q.rate p|)))
      (M.sumUp (Out.map fun q => |q.rate p|))) (M.sumUp (rowReadings (V ++ Out)))
  rw [h3]
  have h5 := (abs_sub_le (slopeFl M p V) ((V.map fun q => q.cost * q.rate p).sum)
    ((V.map fun q => q.cost * q.val p).sum + (Out.map fun q => q.cost * q.val p).sum))
  simp only [eSlope]
  linarith

/-- `σ₀ < −e_σ`: the exact slope along the stored direction is negative. -/
theorem slope_neg (p : m → ℝ) (V Out : List (Mem m)) (hV : ∀ q ∈ V, q.Ok M p)
    (hO : ∀ q ∈ Out, q.Ok M p) (hn : V.length ≤ 2 ^ 26)
    (h : slopeFl M p V < -eSlope M p V Out) : trueSlope p (V ++ Out) < 0 :=
  neg_certified (slope_err M p V Out hV hO hn) (by linarith)

/-- Then the signed sum falls on the exact ray, for every positive step. -/
theorem step_lowers (x p : m → ℝ) (V Out : List (Mem m)) (hV : ∀ q ∈ V, q.Ok M p)
    (hO : ∀ q ∈ Out, q.Ok M p) (hn : V.length ≤ 2 ^ 26)
    (h : slopeFl M p V < -eSlope M p V Out) {α : ℝ} (hα : 0 < α) :
    signedSum (x + α • p) (V ++ Out) < signedSum x (V ++ Out) := by
  have h1 := along_eq x p α (V ++ Out)
  have h2 := mul_neg_of_pos_of_neg hα (slope_neg M p V Out hV hO hn h)
  linarith

end Fp

/-! ### The least label -/

/-- **A test for the least label on computed numbers.** `r` orders the labels; `d̂` is signed so
that a negative value is wrong. The label `j` is certified, and every label before it is certified
on the other side: `e ≤ d̂`. Then `j` is the least label with a negative exact multiplier. A label
for which both signs are wrong (a superbasic one) must not come before `j`: for it `0 ≤ d` is not
enough. `ι` is the type of the labels that the rule may choose; all others are left out of it. The
test fails if a label before `j` is undecided, or certified but not taken; then nothing is said. -/
theorem least_certified {ι : Type*} (r : ι → ι → Prop) (dh d e : ι → ℝ)
    (h : ∀ j, |dh j - d j| ≤ e j) {j : ι} (hj : e j < -dh j) (hb : ∀ i, r i j → e i ≤ dh i) :
    d j < 0 ∧ ∀ i, r i j → 0 ≤ d i :=
  ⟨neg_certified (h j) hj, fun i hi => by
    have := (abs_le.mp (h i)).2
    have := hb i hi
    linarith⟩

/-! ### Instances -/

/-- The two members of the examples: the variable `x₀` below its side, and the row
`½x₀ + ½x₁` above its side, with the stored rate `s` and the reading `r`. -/
noncomputable def exMem (s r : ℝ) : List (Mem (Fin 2)) :=
  [.var (-1) 0, .row 1 [(0, 1 / 2), (1, 1 / 2)] s r]

/-- `Γ(2) ≤ 10u`. -/
theorem gammaUp_two (M : FPModelR) : 0 ≤ M.gammaUp 2 ∧ M.gammaUp 2 ≤ 10 * M.u := by
  have hu : M.u ≤ 1 / 16 := (M.u_le_pow (j := 4) (by norm_num)).trans (by norm_num)
  have hu0 := M.u_pos
  have hη0 := M.η_pos
  have hη := M.η_le_u
  have h1 := M.pred_ge _ (M.rep_one_sub_nat_u 2 (by norm_num)) (by push_cast; linarith)
  have hd : 1 / 2 ≤ M.subDn 1 ((2 : ℕ) * M.u) := by
    rw [FPModel.subDn, M.fl_exact _ (M.rep_one_sub_nat_u 2 (by norm_num))]
    push_cast at h1 ⊢
    nlinarith
  have hq0 : 0 ≤ (2 : ℕ) * M.u / M.subDn 1 ((2 : ℕ) * M.u) :=
    div_nonneg (by positivity) (le_trans (by norm_num) hd)
  have hq : (2 : ℕ) * M.u / M.subDn 1 ((2 : ℕ) * M.u) ≤ 4 * M.u := by
    rw [div_le_iff₀ (lt_of_lt_of_le (by norm_num) hd)]
    push_cast
    nlinarith
  rw [M.gammaUp_eq (by norm_num)]
  have := M.divUp_ge ((2 : ℕ) * M.u) (M.subDn 1 ((2 : ℕ) * M.u))
  refine ⟨hq0.trans this, ?_⟩
  have := up_le M hq0
  rw [FPModel.divUp]
  linarith

/-- The bound for two members with rates of size at most 1 and one reading `r`. -/
theorem eSlope_two (M : FPModelR) {a b r : ℝ} (ha : |a| ≤ 1) (hb : |b| ≤ 1) (hr : 0 ≤ r) :
    M.addUp (M.addUp (M.mulUp (M.gammaUp 2) (M.sumUp [|a|, |b|])) (M.sumUp [])) (M.sumUp [r]) ≤
      4 * r + 800 * M.u := by
  have hu0 := M.u_pos
  have hη0 := M.η_pos
  have hη := M.η_le_u
  have hu : M.u ≤ 1 / 16 := (M.u_le_pow (j := 4) (by norm_num)).trans (by norm_num)
  obtain ⟨g0, g1⟩ := gammaUp_two M
  have hup : ∀ {x c : ℝ}, 0 ≤ x → 2 * x + 2 * M.η ≤ c → 0 ≤ M.succ (M.fl x) ∧
      M.succ (M.fl x) ≤ c := fun hx h => ⟨hx.trans (M.out_up _), (up_le M hx).trans h⟩
  simp only [FPModelR.sumUp, List.foldl_cons, List.foldl_nil]
  obtain ⟨a1, b1⟩ : 0 ≤ M.addUp 0 |a| ∧ M.addUp 0 |a| ≤ 3 :=
    hup (by positivity) (by linarith)
  obtain ⟨a2, b2⟩ : 0 ≤ M.addUp (M.addUp 0 |a|) |b| ∧ M.addUp (M.addUp 0 |a|) |b| ≤ 9 :=
    hup (by positivity) (by linarith)
  have h3 : M.gammaUp 2 * M.addUp (M.addUp 0 |a|) |b| ≤ 10 * M.u * 9 :=
    mul_le_mul g1 b2 a2 (by positivity)
  obtain ⟨a4, b4⟩ : 0 ≤ M.mulUp (M.gammaUp 2) (M.addUp (M.addUp 0 |a|) |b|) ∧
      M.mulUp (M.gammaUp 2) (M.addUp (M.addUp 0 |a|) |b|) ≤ 180 * M.u + 2 * M.η :=
    hup (mul_nonneg g0 a2) (by linarith)
  obtain ⟨a5, b5⟩ : 0 ≤ M.addUp (M.mulUp (M.gammaUp 2) (M.addUp (M.addUp 0 |a|) |b|)) 0 ∧
      M.addUp (M.mulUp (M.gammaUp 2) (M.addUp (M.addUp 0 |a|) |b|)) 0 ≤
        2 * (M.mulUp (M.gammaUp 2) (M.addUp (M.addUp 0 |a|) |b|)) + 2 * M.η :=
    hup (by linarith) (by linarith)
  obtain ⟨a6, b6⟩ : 0 ≤ M.addUp 0 r ∧ M.addUp 0 r ≤ 2 * r + 2 * M.η :=
    hup (by linarith) (by linarith)
  exact (hup (by linarith) (by linarith)).2

/-- **LOGICAL COUNTERMODEL** (for the bound of the residual of a row). `p = (1, 1)`, the stored rate
of the slack is `1 − 2⁻⁴⁰` and the row moves at the rate 1. With the reading 0 in place of the
residual `2⁻⁴⁰` the test passes, and the exact slope is 0. In `trivialModelR`, which rounds nothing
but the upward operations. That a solve returns this rate is not claimed. -/
theorem defect_needed :
    let V := exMem (1 - (1 / 2) ^ 40) 0
    slopeFl trivialModelR 1 V < -eSlope trivialModelR 1 V [] ∧ trueSlope 1 V = 0 := by
  have h0 : trueSlope 1 (exMem (1 - (1 / 2) ^ 40) 0) = 0 := by
    simp [trueSlope, exMem, Mem.cost, Mem.val, vec_dot]; norm_num
  have h1 : slopeFl trivialModelR 1 (exMem (1 - (1 / 2) ^ 40) 0) = -(1 / 2) ^ 40 := by
    have hf : ∀ x, trivialModelR.fl x = x := fun _ => rfl
    simp only [slopeFl, exMem, Mem.cost, Mem.rate, List.map_cons, List.map_nil,
      FPModel.flSumFrom, hf, Pi.one_apply]
    norm_num
  have h2 : eSlope trivialModelR 1 (exMem (1 - (1 / 2) ^ 40) 0) [] ≤
      4 * 0 + 800 * trivialModelR.u :=
    eSlope_two trivialModelR (a := 1) (b := 1 - (1 / 2) ^ 40) (by simp)
      (by rw [abs_of_nonneg] <;> norm_num) le_rfl
  have hu : trivialModelR.u ≤ (1 / 2) ^ 53 := trivialModelR.u_le
  refine ⟨?_, h0⟩
  rw [h1]
  generalize eSlope trivialModelR 1 (exMem (1 - (1 / 2) ^ 40) 0) [] = e at h2 ⊢
  generalize trivialModelR.u = w at h2 hu
  norm_num at h2 hu ⊢
  linarith

/-- **The hypotheses of `slope_neg` hold together and its test passes**, in every model: `p = −1` on
two variables, `x₀` and the row `½x₀ + ½x₁` both above their sides, the reading of the residual 1/8.
Degenerate: the residual is 0, no operation of the sum rounds, and no member is left out. -/
theorem slope_example (M : FPModelR) :
    let V : List (Mem (Fin 2)) := [.var 1 0, .row 1 [(0, 1 / 2), (1, 1 / 2)] (-1) (1 / 8)]
    (∀ q ∈ V, q.Ok M (-1)) ∧ slopeFl M (-1) V < -eSlope M (-1) V [] := by
  have hr1 : M.rep (-1) := M.rep_neg 1 M.rep_one
  have hr2 : M.rep (-2) := M.rep_neg 2 (by simpa using M.rep_nat 2 (by norm_num))
  intro V
  refine ⟨?_, ?_⟩
  · intro q hq
    simp only [V, List.mem_cons, List.not_mem_nil, or_false] at hq
    rcases hq with rfl | rfl
    · simp [Mem.Ok, Mem.cost, Mem.rate, Mem.val, Mem.defect, hr1]
    · simp [Mem.Ok, Mem.cost, Mem.rate, Mem.val, Mem.defect, hr1, vec_dot]; norm_num
  · have h1 : slopeFl M (-1) V = -2 := by
      simp only [slopeFl, V, Mem.cost, Mem.rate, List.map_cons, List.map_nil,
        FPModel.flSumFrom, Pi.neg_apply, Pi.one_apply]
      norm_num [M.fl_exact _ hr1, M.fl_exact _ hr2]
    have h2 : eSlope M (-1) V [] ≤ 4 * (1 / 8) + 800 * M.u :=
      eSlope_two M (a := -1) (b := -1) (by simp) (by simp) (by norm_num)
    have hu : M.u ≤ (1 / 2) ^ 10 := M.u_le_pow (by norm_num)
    rw [h1]
    norm_num at h2 hu ⊢
    linarith

end QpKernelProofs.SlopeBound
