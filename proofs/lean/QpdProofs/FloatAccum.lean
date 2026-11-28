/-
QPD amendment A1: the gamma_{k+2} evaluation-error bound of the closing floor.

Standard model only: every floating operation returns (exact result) * (1 + delta), |delta| <= u.
Underflow (gradual or flush-to-zero) is OUT OF SCOPE here; the code carries a separate absolute
term for it, argued in prose (design section 1.2, rider R7).

Contents.
* `gam k u = k u / (1 - k u)` and its two algebraic facts (monotone; absorbs one more rounding).
* `Tree`: a summation in ANY order (any binary bracketing). A leaf is a term t carrying its own
  rounding (a rounded product a_k * x_k), or none (delta = 0 is allowed, which models the exact
  product inside an FMA: fma(a, b, c) = (a b + c)(1 + delta) is `node (leaf (a b) with delta 0) c`).
* `accum`: any computed value of a tree with k leaves is within gam k * sum |t_i| of the exact sum.
* `floor_compose`: the A1 composition (A) + (B) + (D) <= gam (k + 2) * (X + alpha P).
-/
import Mathlib.Tactic

namespace QpdProofs

noncomputable section

/-- gamma_k = k u / (1 - k u). -/
def gam (k : ℕ) (u : ℝ) : ℝ := k * u / (1 - k * u)

lemma gam_nonneg {k : ℕ} {u : ℝ} (hu : 0 ≤ u) (hk : (k : ℝ) * u < 1) : 0 ≤ gam k u := by
  unfold gam
  apply div_nonneg
  · positivity
  · linarith

lemma gam_mono {j k : ℕ} {u : ℝ} (hu : 0 ≤ u) (hjk : j ≤ k) (hk : (k : ℝ) * u < 1) :
    gam j u ≤ gam k u := by
  unfold gam
  have hj : (j : ℝ) ≤ k := by exact_mod_cast hjk
  have hju : (j : ℝ) * u ≤ k * u := mul_le_mul_of_nonneg_right hj hu
  have h1 : 0 < 1 - (k : ℝ) * u := by linarith
  have h2 : 0 < 1 - (j : ℝ) * u := by linarith
  rw [div_le_div_iff₀ h2 h1]
  nlinarith [mul_nonneg (by positivity : (0 : ℝ) ≤ j) hu, mul_nonneg (by positivity : (0:ℝ) ≤ k) hu]

/-- One more rounding on top of gam m: gam m + u (1 + gam m) <= gam (m + 1). -/
lemma gam_succ {m : ℕ} {u : ℝ} (hu : 0 ≤ u) (hm : ((m : ℝ) + 1) * u < 1) :
    gam m u + u * (1 + gam m u) ≤ gam (m + 1) u := by
  unfold gam
  push_cast
  have h1 : 0 < 1 - ((m : ℝ) + 1) * u := by linarith
  have h2 : 0 < 1 - (m : ℝ) * u := by nlinarith
  have e : (m : ℝ) * u / (1 - m * u) + u * (1 + m * u / (1 - m * u)) =
      ((m : ℝ) + 1) * u / (1 - m * u) := by
    field_simp
    ring
  rw [e, div_le_div_iff₀ h2 h1]
  nlinarith [mul_nonneg (by positivity : (0 : ℝ) ≤ m) hu, mul_nonneg hu hu]

/-- A summation tree: leaves are terms, nodes are additions. Any bracketing = any order. -/
inductive Tree
  | leaf (t : ℝ)
  | node (l r : Tree)

namespace Tree

def leaves : Tree → ℕ
  | leaf _ => 1
  | node l r => l.leaves + r.leaves

def exact : Tree → ℝ
  | leaf t => t
  | node l r => l.exact + r.exact

def absSum : Tree → ℝ
  | leaf t => |t|
  | node l r => l.absSum + r.absSum

lemma leaves_pos : ∀ T : Tree, 1 ≤ T.leaves
  | leaf _ => le_refl _
  | node l _ => by
      simp only [leaves]
      have := leaves_pos l
      omega

lemma absSum_nonneg : ∀ T : Tree, 0 ≤ T.absSum
  | leaf t => abs_nonneg t
  | node l r => add_nonneg (absSum_nonneg l) (absSum_nonneg r)

lemma abs_exact_le : ∀ T : Tree, |T.exact| ≤ T.absSum
  | leaf t => le_refl _
  | node l r => (abs_add_le _ _).trans (add_le_add (abs_exact_le l) (abs_exact_le r))

end Tree

/-- `Computed u T c`: c is a value the standard model allows for T (each leaf and each node
rounds once, by its own delta with |delta| <= u; the deltas are arbitrary and independent). -/
inductive Computed (u : ℝ) : Tree → ℝ → Prop
  | leaf (t δ : ℝ) (hδ : |δ| ≤ u) : Computed u (.leaf t) (t * (1 + δ))
  | node (l r : Tree) (cl cr δ : ℝ) (hl : Computed u l cl) (hr : Computed u r cr) (hδ : |δ| ≤ u) :
      Computed u (.node l r) ((cl + cr) * (1 + δ))

/-- THE ACCUMULATION LEMMA. Any computed value of a k-leaf tree, in any order, with or without
FMA, is within gam k * sum |t_i| of the exact sum (provided k u < 1). -/
theorem accum {u : ℝ} (hu : 0 ≤ u) :
    ∀ {T : Tree} {c : ℝ}, Computed u T c → (T.leaves : ℝ) * u < 1 →
      |c - T.exact| ≤ gam T.leaves u * T.absSum := by
  intro T c h
  induction h with
  | leaf t δ hδ =>
      intro hk
      simp only [Tree.leaves, Tree.exact, Tree.absSum, Nat.cast_one] at hk ⊢
      have e : t * (1 + δ) - t = t * δ := by ring
      rw [e, abs_mul]
      have hg : u ≤ gam 1 u := by
        unfold gam
        simp only [Nat.cast_one, one_mul]
        rw [le_div_iff₀ (by linarith)]
        nlinarith
      calc |t| * |δ| ≤ |t| * u := mul_le_mul_of_nonneg_left hδ (abs_nonneg t)
        _ ≤ |t| * gam 1 u := mul_le_mul_of_nonneg_left hg (abs_nonneg t)
        _ = gam 1 u * |t| := by ring
  | node l r cl cr δ hl hr hδ ihl ihr =>
      intro hk
      simp only [Tree.leaves, Tree.exact, Tree.absSum] at hk ⊢
      set k := l.leaves + r.leaves
      have hl1 := Tree.leaves_pos l
      have hr1 := Tree.leaves_pos r
      set m := max l.leaves r.leaves with hmdef
      have hmk : m + 1 ≤ k := by omega
      have hkR : ((m : ℝ) + 1) * u < 1 := by
        have : ((m : ℝ) + 1) ≤ (k : ℝ) := by exact_mod_cast hmk
        have := mul_le_mul_of_nonneg_right this hu
        push_cast at hk ⊢
        linarith
      have hmu : (m : ℝ) * u < 1 := by nlinarith
      have hlu : (l.leaves : ℝ) * u < 1 := by
        have : (l.leaves : ℝ) ≤ m := by exact_mod_cast le_max_left _ _
        nlinarith
      have hru : (r.leaves : ℝ) * u < 1 := by
        have : (r.leaves : ℝ) ≤ m := by exact_mod_cast le_max_right _ _
        nlinarith
      have el := ihl hlu
      have er := ihr hru
      have gl : gam l.leaves u ≤ gam m u := gam_mono hu (le_max_left _ _) hmu
      have gr : gam r.leaves u ≤ gam m u := gam_mono hu (le_max_right _ _) hmu
      have gm0 : 0 ≤ gam m u := gam_nonneg hu hmu
      have Al := Tree.absSum_nonneg l
      have Ar := Tree.absSum_nonneg r
      -- the children's error, against gam m
      have ec : |cl + cr - (l.exact + r.exact)| ≤ gam m u * (l.absSum + r.absSum) := by
        calc |cl + cr - (l.exact + r.exact)| = |(cl - l.exact) + (cr - r.exact)| := by ring_nf
          _ ≤ |cl - l.exact| + |cr - r.exact| := abs_add_le _ _
          _ ≤ gam l.leaves u * l.absSum + gam r.leaves u * r.absSum := add_le_add el er
          _ ≤ gam m u * l.absSum + gam m u * r.absSum :=
              add_le_add (mul_le_mul_of_nonneg_right gl Al) (mul_le_mul_of_nonneg_right gr Ar)
          _ = gam m u * (l.absSum + r.absSum) := by ring
      have hsum : |cl + cr| ≤ (1 + gam m u) * (l.absSum + r.absSum) := by
        have h1 : |cl + cr| ≤ |cl + cr - (l.exact + r.exact)| + |l.exact + r.exact| := by
          have := abs_add_le (cl + cr - (l.exact + r.exact)) (l.exact + r.exact)
          simpa using this
        have h2 : |l.exact + r.exact| ≤ l.absSum + r.absSum :=
          (abs_add_le _ _).trans (add_le_add (Tree.abs_exact_le l) (Tree.abs_exact_le r))
        nlinarith
      have e : (cl + cr) * (1 + δ) - (l.exact + r.exact) =
          (cl + cr - (l.exact + r.exact)) + δ * (cl + cr) := by ring
      have gk : gam (m + 1) u ≤ gam k u := gam_mono hu hmk (by push_cast at hk ⊢; linarith)
      calc |(cl + cr) * (1 + δ) - (l.exact + r.exact)|
          = |(cl + cr - (l.exact + r.exact)) + δ * (cl + cr)| := by rw [e]
        _ ≤ |cl + cr - (l.exact + r.exact)| + |δ| * |cl + cr| := by
            rw [← abs_mul]; exact abs_add_le _ _
        _ ≤ gam m u * (l.absSum + r.absSum) + u * ((1 + gam m u) * (l.absSum + r.absSum)) := by
            apply add_le_add ec
            exact mul_le_mul hδ hsum (abs_nonneg _) hu
        _ = (gam m u + u * (1 + gam m u)) * (l.absSum + r.absSum) := by ring
        _ ≤ gam (m + 1) u * (l.absSum + r.absSum) :=
            mul_le_mul_of_nonneg_right (gam_succ hu hkR) (add_nonneg Al Ar)
        _ ≤ gam k u * (l.absSum + r.absSum) :=
            mul_le_mul_of_nonneg_right gk (add_nonneg Al Ar)

/-- THE A1 COMPOSITION. With X = sum |a_k||x_k|, P = sum |a_k||p_k| (k stored terms), the three
error sources the rounding floor phi does not cover:
(A) |Aix - a.x| <= gam k X                         (by `accum`),
(B) alpha |Aip - a.p| <= alpha gam k P              (by `accum`),
(D) |a.x_new - (a.x + alpha a.p)| <= u Xn + u alpha P, where Xn = sum |a_k||x_new_k| and
    Xn <= X + alpha P (1 + u)                       (the update rounds once with FMA, twice without),
sum to at most gam (k + 2) (X + alpha P). -/
theorem floor_compose {k : ℕ} {u X P α Xn eA eB eD : ℝ} (hu : 0 ≤ u)
    (hk : ((k : ℝ) + 2) * u < 1) (hX : 0 ≤ X) (hP : 0 ≤ P) (hα : 0 ≤ α)
    (hA : eA ≤ gam k u * X) (hB : eB ≤ α * (gam k u * P)) (hD : eD ≤ u * Xn + u * (α * P))
    (hXn : Xn ≤ X + α * P * (1 + u)) :
    eA + eB + eD ≤ gam (k + 2) u * (X + α * P) := by
  have hk0 : (k : ℝ) * u < 1 := by nlinarith
  have hk1 : ((k : ℝ) + 1) * u < 1 := by nlinarith
  have g0 := gam_nonneg hu hk0
  have s1 := gam_succ (m := k) hu hk1
  have s2 := gam_succ (m := k + 1) hu (by push_cast; linarith)
  have g1 : 0 ≤ gam (k + 1) u := gam_nonneg hu (by push_cast; linarith)
  have hαP : 0 ≤ α * P := mul_nonneg hα hP
  -- gam k + u <= gam (k+1) and gam k + 2u + u^2 <= gam (k+2)
  have c1 : gam k u + u ≤ gam (k + 2) u := by
    have : gam (k + 1) u ≤ gam (k + 2) u := gam_mono hu (by omega) (by push_cast; linarith)
    nlinarith
  have c2 : gam k u + u * (1 + u) + u ≤ gam (k + 2) u := by
    have e2 : ((k + 1 + 1 : ℕ)) = k + 2 := rfl
    rw [← e2]
    nlinarith
  calc eA + eB + eD ≤ gam k u * X + α * (gam k u * P) + (u * Xn + u * (α * P)) := by linarith
    _ ≤ gam k u * X + α * (gam k u * P) + (u * (X + α * P * (1 + u)) + u * (α * P)) := by
        nlinarith
    _ = (gam k u + u) * X + (gam k u + u * (1 + u) + u) * (α * P) := by ring
    _ ≤ gam (k + 2) u * X + gam (k + 2) u * (α * P) :=
        add_le_add (mul_le_mul_of_nonneg_right c1 hX) (mul_le_mul_of_nonneg_right c2 hαP)
    _ = gam (k + 2) u * (X + α * P) := by ring

end

end QpdProofs
