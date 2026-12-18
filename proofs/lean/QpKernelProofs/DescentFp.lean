import QpKernelProofs.FpEta
import QpKernelProofs.FrobTrackFp
import QpKernelProofs.Descent

/-!
# T2, floating-point part: AXPY (Claim AX), the line-model bounds, CERT / Theorem D-FP, and the
# computed step-rule inputs

Formalized against the APPROVED TRANSCRIPTION of the dense design §5.5 (errata G5, G6 applied; decided
2026-12-14). The kernel module these theorems gate does not exist yet, so there are no file:line
citations; each definition transcribes the approved formula verbatim. Same no-overflow scope as
groups 9–14 (`FpModel.lean`) — binary64 round-to-nearest with gradual underflow and an UNBOUNDED
exponent; every theorem applies to a real execution only when no operation overflows, and the
design's non-finiteness refusals have no counterpart here (they only narrow the defined cases) —
but over the EXTENDED model `FPModelR` (defined below): `FPModel` plus the two result-relative
rounding laws Claim AX needs. `FPModel` itself is unchanged by this group, so every groups 9–14
theorem keeps its exact pre-group-15 statement.

## 15a. AXPY and Claim AX

The only operation that moves `x`; two separate operations, no fma. Per coordinate:
`t_j := fl(α·d_j)`, `s_j := fl(x_j + t_j)`, and `x⁺_j` is `b` if `(j, b)` is a snap, else
`min(max(s_j, l_j), u_j)`; a coordinate with `d_j = 0` and no snap is copied. The deviation bound is
`δ_hi,j := (u ×up (|s_j| +up |t_j|)) +up η +up c_j` with `c_j := 0` if `x⁺_j = s_j`, else
`succ(|fl(x⁺_j − s_j)|)`; `δ_hi,j := 0` for a copied coordinate.

* `axpyC_ge` answers the first review check item: `c_j` as defined bounds `|x⁺_j − s_j|` for EVERY
  real `x⁺_j` — the snap value `b` included, with nothing assumed of `b` — by Claim OUT and the
  symmetry `pred(v) = −succ(−v)`, `fl(−x) = −fl(x)`.
* `axpy_coord_sound` is Claim AX. The proof needs the rounding error measured against the ROUNDED
  RESULT: `|t − αd| ≤ u|t| + η/2` (`fl_err_res`) and `|s − (x + t)| ≤ u|s|` (`fl_add_err_res`, the
  second review check item — "addition is exact when subnormal" is used exactly in the form "the sum
  of two doubles has no absolute error term relative to its rounded value"). Both laws live in the
  extension `FPModelR` below, added for this group; they hold for binary64 round-to-nearest (half an
  ulp of the result) and are NOT derivable from the exact-relative `fl_err`/`fl_add_err`, whose
  second-order deficit `u²(|s| + |t|)/(1 − u)` the `η` term cannot absorb. As proved, the real
  content consumed is
  `u(|s| + |t|) + η/2 + c`, so the `+up η` coefficient carries a factor-2 slack GIVEN
  subnormal-exact addition; with `fl_err_res` alone on both operations (`η/2` each) the `η` is
  consumed exactly.
* `axpy_copied`: the copied coordinate deviates by `0 = δ_hi,j`.
-/

namespace QpKernelProofs

open Matrix

/-- **The extended arithmetic model for group 15**: `FPModel` (the groups 9–14 model, unchanged)
plus the two RESULT-relative rounding laws Claim AX's proof needs — round-to-nearest's error is at
most half an ulp of the ROUNDED RESULT:

* `fl_err_res`: `|fl(x) − x| ≤ u·|fl(x)| + η/2` (for a normal result, `ulp(fl x)/2 ≤ u|fl x|`; for
  a subnormal or zero result the error is ≤ `η/2`);
* `fl_add_err_res`: `|fl(a + b) − (a + b)| ≤ u·|fl(a + b)|` for doubles `a`, `b`, with NO absolute
  term — a double sum whose rounded value is subnormal is exact ("addition is exact when
  subnormal", Hauser's lemma), and a normal sum's error is ≤ half an ulp of the result.

Scope (the approved wording, verbatim): both laws are
true of binary64 round-to-nearest-even with gradual underflow; FALSE under flush-to-zero / denormals-are-zero.
Neither is derivable from
`fl_err`/`fl_add_err` (relative-to-exact leaves a `u²|fl x|/(1−u)` second-order deficit that `η`
cannot absorb).

Platform assumptions under which the two laws, and so every group-15 theorem, describe a real
execution:
* round-to-nearest-even with flush-to-zero and denormals-are-zero cleared (`FpEnvGuard`; the
  guard's AArch64 half has never been compiled);
* no x87 extended-precision evaluation;
* no FMA contraction and no reassociation — a requirement on the descent module, which is not yet
  written;
* no overflow (the `FpModel` scope: no theorem takes a no-overflow argument).

The laws live HERE, in an extension, and not as fields of `FPModel`, so that no groups 9–14
theorem changes statement: each still quantifies over the groups 9–14 model class `FPModel`,
exactly as before group 15. Group 15's theorems quantify over `FPModelR`. The model is inhabited
(`trivialModelR`), so no theorem here is vacuous. -/
structure FPModelR extends FPModel where
  fl_err_res : ∀ x, |fl x - x| ≤ u * |fl x| + η / 2
  fl_add_err_res : ∀ a b, rep a → rep b → |fl (a + b) - (a + b)| ≤ u * |fl (a + b)|

-- `trivialModel` carries `η = (1/2)^1074`; unfolding it exceeds the default recursion depth.
set_option maxRecDepth 20000 in
/-- **An inhabitant** (non-vacuity of `FPModelR`): `trivialModel` — exact arithmetic — satisfies
both result-relative laws with error `0`. The groups 9–14 witness proofs are reused unchanged
through `toFPModel := trivialModel`. -/
noncomputable def trivialModelR : FPModelR where
  toFPModel := trivialModel
  fl_err_res := fun x => by
    simp only [triv_fl, sub_self, abs_zero]
    have h1 : 0 ≤ trivialModel.u * |x| := mul_nonneg trivialModel.u_pos.le (abs_nonneg x)
    linarith [trivialModel.η_pos]
  fl_add_err_res := fun a b _ _ => by
    simp only [triv_fl, sub_self, abs_zero]
    exact mul_nonneg trivialModel.u_pos.le (abs_nonneg _)

theorem triv_toFPModel : trivialModelR.toFPModel = trivialModel := rfl

namespace FPModelR

open FPModel

variable (M : FPModelR)

/-! ### 15a. AXPY (Claim AX) -/

/-- The clamp/snap deviation term `c_j` (design §5.5 AXPY): `0` if `x⁺_j = s_j`, else
`succ(|fl(x⁺_j − s_j)|)`. -/
noncomputable def axpyC (xp s : ℝ) : ℝ := if xp = s then 0 else M.succ |M.fl (xp - s)|

/-- `c_j ≥ |x⁺_j − s_j|` for EVERY real `x⁺_j` — in particular for a snap value `b`, with nothing
assumed of `b` (the first review check item: PROVED). Claim OUT plus `pred(v) = −succ(−v)` and
`fl(−x) = −fl(x)`; no representability is needed. -/
theorem axpyC_ge (xp s : ℝ) : |xp - s| ≤ M.axpyC xp s := by
  unfold axpyC
  split_ifs with h
  · simp [h]
  · rcases le_total s xp with hle | hge
    · have h0 : 0 ≤ M.fl (xp - s) := M.fl_nonneg_of_nonneg _ (by linarith)
      rw [abs_of_nonneg (by linarith : (0:ℝ) ≤ xp - s), abs_of_nonneg h0]
      exact M.out_up _
    · have h0 : M.fl (xp - s) ≤ 0 := by
        have := M.fl_mono (show xp - s ≤ 0 by linarith)
        rwa [M.fl_zero] at this
      rw [abs_of_nonpos (by linarith : xp - s ≤ 0), abs_of_nonpos h0]
      have hd := M.out_dn (xp - s)
      rw [M.pred_eq] at hd
      linarith

/-- The AXPY deviation bound `δ_hi,j := (u ×up (|s_j| +up |t_j|)) +up η +up c_j` (design §5.5). -/
noncomputable def axpyDeltaHi (xp s t : ℝ) : ℝ :=
  M.addUp (M.addUp (M.mulUp M.u (M.addUp |s| |t|)) M.η) (M.axpyC xp s)

/-- **Claim AX, per coordinate** (design §5.5): with `t = fl(α·d)`, `s = fl(x + t)` and `x⁺` ANY
real — the stored result after snap or clamp; every branch is covered because `c` accounts for
`|x⁺ − s|` — the stored coordinate deviates from the ideal `y = x + αd` by at most `δ_hi`.
Hypothesis: `x` is a stored double. Proved. -/
theorem axpy_coord_sound (x α d xp : ℝ) (hx : M.rep x) :
    |xp - (x + α * d)| ≤ M.axpyDeltaHi xp (M.fl (x + M.fl (α * d))) (M.fl (α * d)) := by
  set t := M.fl (α * d) with ht
  set s := M.fl (x + t) with hs
  have hA : |t - α * d| ≤ M.u * |t| + M.η / 2 := M.fl_err_res _
  have hB : |s - (x + t)| ≤ M.u * |s| := M.fl_add_err_res x t hx (M.fl_rep _)
  have hC : |xp - s| ≤ M.axpyC xp s := M.axpyC_ge xp s
  have hsum : |xp - (x + α * d)| ≤ M.u * (|s| + |t|) + M.η + M.axpyC xp s := by
    have e : xp - (x + α * d) = (xp - s) + (s - (x + t)) + (t - α * d) := by ring
    have h3 : |xp - (x + α * d)| ≤ |xp - s| + |s - (x + t)| + |t - α * d| := by
      rw [e]
      have := abs_add_le (xp - s) (s - (x + t))
      have := abs_add_le ((xp - s) + (s - (x + t))) (t - α * d)
      linarith
    have hη := M.η_pos
    linarith
  have h1 : |s| + |t| ≤ M.addUp |s| |t| := M.addUp_ge _ _
  have h2 : M.u * (|s| + |t|) ≤ M.mulUp M.u (M.addUp |s| |t|) :=
    (mul_le_mul_of_nonneg_left h1 M.u_pos.le).trans (M.mulUp_ge _ _)
  have h3 := M.addUp_ge (M.mulUp M.u (M.addUp |s| |t|)) M.η
  have h4 := M.addUp_ge (M.addUp (M.mulUp M.u (M.addUp |s| |t|)) M.η) (M.axpyC xp s)
  unfold axpyDeltaHi
  linarith

/-- The copied coordinate (`d_j = 0`, no snap): `x⁺_j = x_j` deviates from `y_j = x_j + α·0` by
exactly `0 = δ_hi,j`. -/
theorem axpy_copied (x α : ℝ) : |x - (x + α * 0)| ≤ 0 := by simp

/-! ### 15b. The line-model bounds (design §5.5)

`r_j` = the STORED entries of row `j` of `H`; a row is modelled as a list of (entry, operand)
pairs, so `r_j` is the list length and the exact sum is over the stored entries (the unstored
entries are zero, so it equals the full row sum). `dot_hi(|a|, |b|)` is the up-accumulated
`s = add_up(s, mul_up(|a_k|, |b_k|))`; every theorem that reads a `dot_hi` value takes it as an
ARBITRARY real bounded below by the exact absolute sum, which `dotHi_ge`/`dotHiV_ge` give for the
concrete accumulation. -/

theorem list_sum_map_const {α : Type*} (L : List α) (c : ℝ) :
    (L.map fun _ => c).sum = L.length * c := by
  induction L with
  | nil => simp
  | cons x L ih =>
    simp only [List.map_cons, List.sum_cons, List.length_cons, ih]
    push_cast
    ring

/-- The up-accumulated sum `s = 0; s = add_up(s, v_k)` (the `Σup` of the design). -/
noncomputable def sumUp (L : List ℝ) : ℝ := L.foldl M.addUp 0

theorem sumUp_foldl_ge (L : List ℝ) : ∀ s : ℝ, s + L.sum ≤ L.foldl M.addUp s := by
  induction L with
  | nil => intro s; simp
  | cons q L ih =>
    intro s
    have h1 := M.addUp_ge s q
    have h2 := ih (M.addUp s q)
    simp only [List.foldl_cons, List.sum_cons]
    linarith

/-- `Σ v ≤ Σup v` (sign-agnostic: Claim OUT at every accumulation). -/
theorem sumUp_ge (L : List ℝ) : L.sum ≤ M.sumUp L := by
  have := M.sumUp_foldl_ge L 0
  simpa [sumUp] using this

/-- `dot_hi(|a|, |b|)` over a pair list: `s = 0; s = add_up(s, mul_up(|a_k|, |b_k|))`. -/
noncomputable def dotHi (L : List (ℝ × ℝ)) : ℝ := M.sumUp (L.map fun p => M.mulUp |p.1| |p.2|)

theorem dotHi_ge (L : List (ℝ × ℝ)) : (L.map fun p => |p.1 * p.2|).sum ≤ M.dotHi L := by
  refine le_trans ?_ (M.sumUp_ge _)
  induction L with
  | nil => simp
  | cons p L ih =>
    simp only [List.map_cons, List.sum_cons]
    have h1 : |p.1 * p.2| ≤ M.mulUp |p.1| |p.2| := by
      rw [abs_mul]
      exact M.mulUp_ge _ _
    linarith

theorem dotHi_nonneg (L : List (ℝ × ℝ)) : 0 ≤ M.dotHi L := by
  refine le_trans ?_ (M.dotHi_ge L)
  exact List.sum_nonneg (by
    simp only [List.mem_map]
    rintro _ ⟨p, -, rfl⟩
    exact abs_nonneg _)

/-- `dot_hi` of two stored vectors. -/
noncomputable def dotHiV {K : ℕ} (a b : Fin K → ℝ) : ℝ :=
  M.dotHi (List.ofFn fun k => (a k, b k))

theorem dotHiV_ge {K : ℕ} (a b : Fin K → ℝ) : ∑ k, |a k * b k| ≤ M.dotHiV a b := by
  have h := M.dotHi_ge (List.ofFn fun k => (a k, b k))
  rw [List.map_ofFn] at h
  simpa [dotHiV, Function.comp_def, List.sum_ofFn] using h

/-- The form the error-propagation sums need: `Σ a_k·|b_k| ≤ dot_hi(|a|, |b|)` (no sign assumption
on `a`). -/
theorem dotHiV_ge_mul_abs {K : ℕ} (a b : Fin K → ℝ) : ∑ k, a k * |b k| ≤ M.dotHiV a b := by
  refine le_trans (Finset.sum_le_sum fun k _ => ?_) (M.dotHiV_ge a b)
  calc a k * |b k| ≤ |a k| * |b k| := mul_le_mul_of_nonneg_right (le_abs_self _) (abs_nonneg _)
    _ = |a k * b k| := (abs_mul _ _).symm

/-- `E_dot(N, P) ≥ 0` for `P ≥ 0`. -/
theorem eDot_nonneg {N : ℕ} (hN : N ≤ 2 ^ 26) {P : ℝ} (hP : 0 ≤ P) : 0 ≤ M.eDot N P := by
  have hK := M.nat_mul_u_lt_one hN
  have hg0 : 0 ≤ M.gammaUp N :=
    le_trans (mul_nonneg (Nat.cast_nonneg N) M.u_pos.le)
      ((M.gam_ge_mul hK).trans (M.gammaUp_bounds hN).1)
  have h1 : M.gammaUp N * P ≤ M.mulUp (M.gammaUp N) P := M.mulUp_ge _ _
  have h2 := M.addUp_ge (M.mulUp (M.gammaUp N) P) (M.fl (N * M.η))
  have hfe := M.fl_nat_eta (lt_of_le_of_lt hN (by norm_num) : N < 2 ^ 53)
  have h3 : 0 ≤ (N : ℝ) * M.η := mul_nonneg (Nat.cast_nonneg N) M.η_pos.le
  simp only [eDot]
  nlinarith [mul_nonneg hg0 hP]

/-- BK-DOT through `e_dot`, packaged: a plain `K`-term dot of stored data errs by at most
`E_dot(K, P)` for any `P ≥ Σ|a_k b_k|`. -/
theorem dotFl_err_eDot {K : ℕ} (a b : Fin K → ℝ) (hK : K ≤ 2 ^ 26) {P : ℝ}
    (hP : ∑ k, |a k * b k| ≤ P) :
    |M.dotFl a b - ∑ k, a k * b k| ≤ M.eDot K P :=
  (M.dotFl_err_θ a b).trans
    (M.eDot_ge hK (Finset.sum_nonneg fun _ _ => abs_nonneg _) hP)

/-- `ĝ_j`: the plain loop `s = g_j; s += fl(h·x)` over the `r_j` stored (entry, operand) pairs of
row `j` (design §5.5, "gradient from scratch"). -/
noncomputable def rowGHat (g : ℝ) (L : List (ℝ × ℝ)) : ℝ :=
  M.flSumFrom 0 (g :: L.map fun p => M.fl (p.1 * p.2))

/-- `ε_g,j := (Γ(r_j + 1) ×up (|g_j| +up a_j)) +up r_j·η` (design §5.5). The product `r_j·η` is
`eta_times(r_j)`: EXACT for `r_j < 2⁵³` (`fl_nat_eta`), so it needs no rounding direction — the
review check item on "is `r_j·η` itself rounded up" is answered by exactness. -/
noncomputable def epsG (g : ℝ) (r : ℕ) (a : ℝ) : ℝ :=
  M.addUp (M.mulUp (M.gammaUp (r + 1)) (M.addUp |g| a)) (M.fl (r * M.η))

/-- **The `ε_g` claim** (design §5.5): `|ĝ_j − (g_j + Σ_k h_k·x_k)| ≤ ε_g,j` with
`a_j ≥ Σ_k |h_k·x_k|` (the computed `dot_hi(|H_j·|, |x|)` qualifies, `dotHi_ge`). The review check
item on `r_j·η` against the `N·η` necessity results: `r_j·η` IS enough for the `r_j + 1` summands,
because the extra summand `g_j` enters the loop exactly and additions carry no absolute error
(`fl_add_err`, the subnormal-exact-addition family) — the absolute floor comes from the `r_j`
products only, totalling `(1 + θ)·r_j·η/2 ≤ r_j·η`; and `Γ(r_j + 1)` (not `Γ(r_j)`) is required,
because the first product passes through `r_j + 1` roundings. Proved. -/
theorem rowGHat_err (g : ℝ) (hg : M.rep g) (L : List (ℝ × ℝ))
    (hr : L.length + 1 ≤ 2 ^ 26) {a : ℝ} (ha : (L.map fun p => |p.1 * p.2|).sum ≤ a) :
    |M.rowGHat g L - (g + (L.map fun p => p.1 * p.2).sum)| ≤ M.epsG g L.length a := by
  set r := L.length with hrdef
  let L' := (g, g, (0 : ℝ)) :: L.map fun p => (p.1 * p.2, M.fl (p.1 * p.2), M.η / 2)
  have hL' : ∀ t ∈ L', M.AbsTerm t := by
    intro t ht
    rcases List.mem_cons.mp ht with rfl | ht
    · exact ⟨hg, by simpa using mul_nonneg M.u_pos.le (abs_nonneg g), le_rfl⟩
    · obtain ⟨p, -, rfl⟩ := List.mem_map.mp ht
      exact ⟨M.fl_rep _, M.fl_err _, by linarith [M.η_pos]⟩
  have h := M.flSum_abs L' hL'
  have e1 : (L'.map fun t => t.2.1) = g :: L.map fun p => M.fl (p.1 * p.2) := by
    simp [L', List.map_map, Function.comp_def]
  have e2 : (L'.map fun t => t.1).sum = g + (L.map fun p => p.1 * p.2).sum := by
    simp [L', List.map_map, Function.comp_def]
  have e3 : (L'.map fun t => |t.1|).sum = |g| + (L.map fun p => |p.1 * p.2|).sum := by
    simp [L', List.map_map, Function.comp_def]
  have e4 : (L'.map fun t => t.2.2).sum = r * (M.η / 2) := by
    simp only [L', List.map_cons, List.map_map, List.sum_cons, Function.comp_def]
    rw [list_sum_map_const]
    ring
  have hlen : L'.length = r + 1 := by simp [L', hrdef]
  rw [e1, e2, e3, e4, hlen] at h
  have hK := M.nat_mul_u_lt_one hr
  have hΓ := (M.gammaUp_bounds hr).1
  have hθΓ : M.θ (r + 1) ≤ M.gammaUp (r + 1) := (M.θ_le_gam hK).trans hΓ
  have hθ1 : M.θ (r + 1) ≤ 1 := hθΓ.trans ((M.gammaUp_bounds hr).2.trans (by norm_num))
  have hθ0 := M.θ_nonneg (r + 1)
  have hΓ0 : 0 ≤ M.gammaUp (r + 1) :=
    le_trans (mul_nonneg (Nat.cast_nonneg _) M.u_pos.le) ((M.gam_ge_mul hK).trans hΓ)
  have hS0 : 0 ≤ (L.map fun p => |p.1 * p.2|).sum :=
    List.sum_nonneg (by
      simp only [List.mem_map]
      rintro _ ⟨p, -, rfl⟩
      exact abs_nonneg _)
  have hX0 : 0 ≤ |g| + (L.map fun p => |p.1 * p.2|).sum := by
    have := abs_nonneg g; linarith
  have hθmul : M.θ (r + 1) * (|g| + (L.map fun p => |p.1 * p.2|).sum) ≤
      M.gammaUp (r + 1) * (|g| + (L.map fun p => |p.1 * p.2|).sum) :=
    mul_le_mul_of_nonneg_right hθΓ hX0
  have hX : |g| + (L.map fun p => |p.1 * p.2|).sum ≤ M.addUp |g| a :=
    le_trans (by linarith) (M.addUp_ge |g| a)
  have hmul : M.gammaUp (r + 1) * (|g| + (L.map fun p => |p.1 * p.2|).sum) ≤
      M.mulUp (M.gammaUp (r + 1)) (M.addUp |g| a) :=
    (mul_le_mul_of_nonneg_left hX hΓ0).trans (M.mulUp_ge _ _)
  have hη : (1 + M.θ (r + 1)) * (r * (M.η / 2)) ≤ r * M.η := by
    have h0 : 0 ≤ (r : ℝ) * M.η := mul_nonneg (Nat.cast_nonneg r) M.η_pos.le
    nlinarith
  have hfe : M.fl (r * M.η) = r * M.η :=
    M.fl_nat_eta (lt_of_lt_of_le (Nat.lt_of_succ_le hr) (by norm_num))
  have hadd := M.addUp_ge (M.mulUp (M.gammaUp (r + 1)) (M.addUp |g| a)) (M.fl (r * M.η))
  simp only [rowGHat, epsG]
  linarith

/-- `ĥ_j`: the plain loop `s = 0; s += fl(h·d)` over the `r_j` stored pairs of row `j`
(the curvature product `fl(Hd)`, design §5.5). -/
noncomputable def rowHHat (L : List (ℝ × ℝ)) : ℝ :=
  M.flSumFrom 0 (L.map fun p => M.fl (p.1 * p.2))

/-- `ε_h,j := (Γ(r_j) ×up a_j) +up r_j·η` (design §5.5), `a_j ≥ Σ_k |h_k·d_k|`. -/
noncomputable def epsH (r : ℕ) (a : ℝ) : ℝ :=
  M.addUp (M.mulUp (M.gammaUp r) a) (M.fl (r * M.η))

/-- **The `ε_h` claim** (design §5.5): `|ĥ_j − Σ_k h_k·d_k| ≤ ε_h,j`. Here `Γ(r_j)` suffices (no
`+1`): the loop starts at `0.0`, whose first addition is exact, so the deepest term passes through
`r_j` roundings. Proved. -/
theorem rowHHat_err (L : List (ℝ × ℝ)) (hr : L.length ≤ 2 ^ 26) {a : ℝ}
    (ha : (L.map fun p => |p.1 * p.2|).sum ≤ a) :
    |M.rowHHat L - (L.map fun p => p.1 * p.2).sum| ≤ M.epsH L.length a := by
  set r := L.length with hrdef
  let L' := L.map fun p => (p.1 * p.2, M.fl (p.1 * p.2), M.η / 2)
  have hL' : ∀ t ∈ L', M.AbsTerm t := by
    intro t ht
    obtain ⟨p, -, rfl⟩ := List.mem_map.mp ht
    exact ⟨M.fl_rep _, M.fl_err _, by linarith [M.η_pos]⟩
  have h := M.flSum_abs L' hL'
  have e1 : (L'.map fun t => t.2.1) = L.map fun p => M.fl (p.1 * p.2) := by
    simp [L', List.map_map, Function.comp_def]
  have e2 : (L'.map fun t => t.1).sum = (L.map fun p => p.1 * p.2).sum := by
    simp [L', List.map_map, Function.comp_def]
  have e3 : (L'.map fun t => |t.1|).sum = (L.map fun p => |p.1 * p.2|).sum := by
    simp [L', List.map_map, Function.comp_def]
  have e4 : (L'.map fun t => t.2.2).sum = r * (M.η / 2) := by
    simp only [L', List.map_map, Function.comp_def]
    rw [list_sum_map_const]
  have hlen : L'.length = r := by simp [L', hrdef]
  rw [e1, e2, e3, e4, hlen] at h
  have hK := M.nat_mul_u_lt_one hr
  have hΓ := (M.gammaUp_bounds hr).1
  have hθΓ : M.θ r ≤ M.gammaUp r := (M.θ_le_gam hK).trans hΓ
  have hθ1 : M.θ r ≤ 1 := hθΓ.trans ((M.gammaUp_bounds hr).2.trans (by norm_num))
  have hθ0 := M.θ_nonneg r
  have hΓ0 : 0 ≤ M.gammaUp r :=
    le_trans (mul_nonneg (Nat.cast_nonneg _) M.u_pos.le) ((M.gam_ge_mul hK).trans hΓ)
  have hS0 : 0 ≤ (L.map fun p => |p.1 * p.2|).sum :=
    List.sum_nonneg (by
      simp only [List.mem_map]
      rintro _ ⟨p, -, rfl⟩
      exact abs_nonneg _)
  have hθmul : M.θ r * (L.map fun p => |p.1 * p.2|).sum ≤
      M.gammaUp r * (L.map fun p => |p.1 * p.2|).sum :=
    mul_le_mul_of_nonneg_right hθΓ hS0
  have hmul : M.gammaUp r * (L.map fun p => |p.1 * p.2|).sum ≤ M.mulUp (M.gammaUp r) a :=
    (mul_le_mul_of_nonneg_left ha hΓ0).trans (M.mulUp_ge _ _)
  have hη : (1 + M.θ r) * (r * (M.η / 2)) ≤ r * M.η := by
    have h0 : 0 ≤ (r : ℝ) * M.η := mul_nonneg (Nat.cast_nonneg r) M.η_pos.le
    nlinarith
  have hfe : M.fl (r * M.η) = r * M.η :=
    M.fl_nat_eta (lt_of_le_of_lt hr (by norm_num))
  have hadd := M.addUp_ge (M.mulUp (M.gammaUp r) a) (M.fl (r * M.η))
  simp only [rowHHat, epsH]
  linarith

/-! #### The slope and curvature enclosures `γ_hi`, `κ_hi`, `κ_lo` -/

/-- `γ_hi := γ̂ +up E_dot(n, P_γ) +up dot_hi(ε_g, |d|)` with `γ̂ = fl(ĝᵀd)` (design §5.5). `Pγ` and
`Dg` are the computed `dot_hi` values, taken as arbitrary reals; the theorems state the lower
bounds they must satisfy (`dotHiV_ge`, `dotHiV_ge_mul_abs` give them for the concrete `dot_hi`). -/
noncomputable def gammaHiF {n : ℕ} (ĝ d : Fin n → ℝ) (Pγ Dg : ℝ) : ℝ :=
  M.addUp (M.addUp (M.dotFl ĝ d) (M.eDot n Pγ)) Dg

/-- **`γ ≤ γ_hi`** (design §5.5): the true slope `∇q(x)ᵀd` at the stored `x` is bounded by the
computed `γ_hi`, given per-coordinate gradient error bounds `ε_g` (supplied by `rowGHat_err`),
`P_γ ≥ Σ|ĝ_k d_k|` and `D_g ≥ Σ ε_g,k·|d_k|`. Proved. -/
theorem gammaHi_sound {n : ℕ} (H : Matrix (Fin n) (Fin n) ℝ) (g x d ĝ εg : Fin n → ℝ)
    {Pγ Dg : ℝ} (hn : n ≤ 2 ^ 26)
    (hg : ∀ k, |ĝ k - qGrad H g x k| ≤ εg k)
    (hPγ : ∑ k, |ĝ k * d k| ≤ Pγ)
    (hDg : ∑ k, εg k * |d k| ≤ Dg) :
    qGrad H g x ⬝ᵥ d ≤ M.gammaHiF ĝ d Pγ Dg := by
  have hdot : |M.dotFl ĝ d - ∑ k, ĝ k * d k| ≤ M.eDot n Pγ := M.dotFl_err_eDot ĝ d hn hPγ
  have hsplit : qGrad H g x ⬝ᵥ d = (∑ k, ĝ k * d k) + ∑ k, (qGrad H g x k - ĝ k) * d k := by
    have e : qGrad H g x ⬝ᵥ d = ∑ k, qGrad H g x k * d k := rfl
    rw [e, ← Finset.sum_add_distrib]
    exact Finset.sum_congr rfl fun k _ => by ring
  have herr : ∑ k, (qGrad H g x k - ĝ k) * d k ≤ Dg := by
    refine le_trans (Finset.sum_le_sum fun k _ => ?_) hDg
    calc (qGrad H g x k - ĝ k) * d k ≤ |(qGrad H g x k - ĝ k) * d k| := le_abs_self _
      _ = |qGrad H g x k - ĝ k| * |d k| := abs_mul _ _
      _ ≤ εg k * |d k| :=
        mul_le_mul_of_nonneg_right (by rw [abs_sub_comm]; exact hg k) (abs_nonneg _)
  have h1 : ∑ k, ĝ k * d k ≤ M.dotFl ĝ d + M.eDot n Pγ := by
    have := (abs_le.mp hdot).1
    linarith
  have h2 := M.addUp_ge (M.dotFl ĝ d) (M.eDot n Pγ)
  have h3 := M.addUp_ge (M.addUp (M.dotFl ĝ d) (M.eDot n Pγ)) Dg
  rw [hsplit]
  unfold gammaHiF
  linarith

/-- `κ_hi := κ̂ +up E_dot(n, P_κ) +up dot_hi(|d|, ε_h)` with `κ̂ = fl(dᵀĥ)` (design §5.5). -/
noncomputable def kappaHiF {n : ℕ} (ĥ d : Fin n → ℝ) (Pκ Dh : ℝ) : ℝ :=
  M.addUp (M.addUp (M.dotFl d ĥ) (M.eDot n Pκ)) Dh

/-- `κ_lo := (κ̂ −dn E_dot(n, P_κ)) −dn dot_hi(|d|, ε_h)` (design §5.5). -/
noncomputable def kappaLoF {n : ℕ} (ĥ d : Fin n → ℝ) (Pκ Dh : ℝ) : ℝ :=
  M.subDn (M.subDn (M.dotFl d ĥ) (M.eDot n Pκ)) Dh

/-- **`κ ≤ κ_hi`** (design §5.5): given per-coordinate curvature-product error bounds `ε_h`
(supplied by `rowHHat_err`), `P_κ ≥ Σ|d_k ĥ_k|` and `D_h ≥ Σ |d_k|·ε_h,k`. Proved. -/
theorem kappaHi_sound {n : ℕ} (H : Matrix (Fin n) (Fin n) ℝ) (d ĥ εh : Fin n → ℝ)
    {Pκ Dh : ℝ} (hn : n ≤ 2 ^ 26)
    (hh : ∀ k, |ĥ k - (H *ᵥ d) k| ≤ εh k)
    (hPκ : ∑ k, |d k * ĥ k| ≤ Pκ)
    (hDh : ∑ k, |d k| * εh k ≤ Dh) :
    d ⬝ᵥ (H *ᵥ d) ≤ M.kappaHiF ĥ d Pκ Dh := by
  have hdot : |M.dotFl d ĥ - ∑ k, d k * ĥ k| ≤ M.eDot n Pκ := M.dotFl_err_eDot d ĥ hn hPκ
  have hsplit : d ⬝ᵥ (H *ᵥ d) = (∑ k, d k * ĥ k) + ∑ k, d k * ((H *ᵥ d) k - ĥ k) := by
    have e : d ⬝ᵥ (H *ᵥ d) = ∑ k, d k * (H *ᵥ d) k := rfl
    rw [e, ← Finset.sum_add_distrib]
    exact Finset.sum_congr rfl fun k _ => by ring
  have herr : ∑ k, d k * ((H *ᵥ d) k - ĥ k) ≤ Dh := by
    refine le_trans (Finset.sum_le_sum fun k _ => ?_) hDh
    calc d k * ((H *ᵥ d) k - ĥ k) ≤ |d k * ((H *ᵥ d) k - ĥ k)| := le_abs_self _
      _ = |d k| * |(H *ᵥ d) k - ĥ k| := abs_mul _ _
      _ ≤ |d k| * εh k :=
        mul_le_mul_of_nonneg_left (by rw [abs_sub_comm]; exact hh k) (abs_nonneg _)
  have h1 : ∑ k, d k * ĥ k ≤ M.dotFl d ĥ + M.eDot n Pκ := by
    have := (abs_le.mp hdot).1
    linarith
  have h2 := M.addUp_ge (M.dotFl d ĥ) (M.eDot n Pκ)
  have h3 := M.addUp_ge (M.addUp (M.dotFl d ĥ) (M.eDot n Pκ)) Dh
  rw [hsplit]
  unfold kappaHiF
  linarith

/-- **`κ_lo ≤ κ`** (design §5.5): the two-sided enclosure's lower half. Proved. -/
theorem kappaLo_sound {n : ℕ} (H : Matrix (Fin n) (Fin n) ℝ) (d ĥ εh : Fin n → ℝ)
    {Pκ Dh : ℝ} (hn : n ≤ 2 ^ 26)
    (hh : ∀ k, |ĥ k - (H *ᵥ d) k| ≤ εh k)
    (hPκ : ∑ k, |d k * ĥ k| ≤ Pκ)
    (hDh : ∑ k, |d k| * εh k ≤ Dh) :
    M.kappaLoF ĥ d Pκ Dh ≤ d ⬝ᵥ (H *ᵥ d) := by
  have hdot : |M.dotFl d ĥ - ∑ k, d k * ĥ k| ≤ M.eDot n Pκ := M.dotFl_err_eDot d ĥ hn hPκ
  have hsplit : d ⬝ᵥ (H *ᵥ d) = (∑ k, d k * ĥ k) + ∑ k, d k * ((H *ᵥ d) k - ĥ k) := by
    have e : d ⬝ᵥ (H *ᵥ d) = ∑ k, d k * (H *ᵥ d) k := rfl
    rw [e, ← Finset.sum_add_distrib]
    exact Finset.sum_congr rfl fun k _ => by ring
  have herr : -Dh ≤ ∑ k, d k * ((H *ᵥ d) k - ĥ k) := by
    have hb : ∑ k, |d k * ((H *ᵥ d) k - ĥ k)| ≤ Dh := by
      refine le_trans (Finset.sum_le_sum fun k _ => ?_) hDh
      calc |d k * ((H *ᵥ d) k - ĥ k)| = |d k| * |(H *ᵥ d) k - ĥ k| := abs_mul _ _
        _ ≤ |d k| * εh k :=
          mul_le_mul_of_nonneg_left (by rw [abs_sub_comm]; exact hh k) (abs_nonneg _)
    have habs : |∑ k, d k * ((H *ᵥ d) k - ĥ k)| ≤ Dh :=
      (Finset.abs_sum_le_sum_abs _ _).trans hb
    linarith [(abs_le.mp habs).1]
  have h1 : M.dotFl d ĥ - M.eDot n Pκ ≤ ∑ k, d k * ĥ k := by
    have := (abs_le.mp hdot).2
    linarith
  have h2 := M.subDn_le (M.dotFl d ĥ) (M.eDot n Pκ)
  have h3 := M.subDn_le (M.subDn (M.dotFl d ĥ) (M.eDot n Pκ)) Dh
  rw [hsplit]
  unfold kappaLoF
  linarith

/-- `γ̂ ≤ γ_hi` when the two added error terms are non-negative — in branch (b) of the step rule
(`γ_hi < 0`) this gives the orientation `γ̂ < 0` that `α_c`'s sign rests on. -/
theorem gammaHiF_ge_dotFl {n : ℕ} (ĝ d : Fin n → ℝ) {Pγ Dg : ℝ} (hn : n ≤ 2 ^ 26)
    (hPγ : 0 ≤ Pγ) (hDg : 0 ≤ Dg) : M.dotFl ĝ d ≤ M.gammaHiF ĝ d Pγ Dg := by
  have hE := M.eDot_nonneg hn hPγ
  have h1 := M.addUp_ge (M.dotFl ĝ d) (M.eDot n Pγ)
  have h2 := M.addUp_ge (M.addUp (M.dotFl ĝ d) (M.eDot n Pγ)) Dg
  unfold gammaHiF
  linarith

/-- `κ_lo ≤ κ̂` when the two subtracted error terms are non-negative — what the step rule's
`κ_lo > 0 ⇒ κ̂ > 0` rests on. -/
theorem kappaLoF_le_dotFl {n : ℕ} (ĥ d : Fin n → ℝ) {Pκ Dh : ℝ} (hn : n ≤ 2 ^ 26)
    (hPκ : 0 ≤ Pκ) (hDh : 0 ≤ Dh) : M.kappaLoF ĥ d Pκ Dh ≤ M.dotFl d ĥ := by
  have hE := M.eDot_nonneg hn hPκ
  have h1 := M.subDn_le (M.dotFl d ĥ) (M.eDot n Pκ)
  have h2 := M.subDn_le (M.subDn (M.dotFl d ĥ) (M.eDot n Pκ)) Dh
  unfold kappaLoF
  linarith

/-! ### 15c. CERT and Theorem D-FP (design §5.5, errata G5)

`T_hi(α) := (α ×up γ_hi) +up Q +up Σup_j (BIG_j ×up δ_hi,j) +up ((0.5 ×up h_max) ×up S ×up S)`,
`BIG_j := |ĝ_j| +up ε_g,j +up (α ×up (|ĥ_j| +up ε_h,j))`, `S := Σup_j δ_hi,j`, `Q := 0.5 ×up P`
with `P` the upper endpoint of `α²·κ_hi` over `α² ∈ [α ×dn α, α ×up α]`:
`P = (α ×up α) ×up κ_hi` if `κ_hi ≥ 0`, else `P = (α ×dn α) ×up κ_hi`.

**The `α ×dn α` decision (the shape flagged at review): SOUND, no guard needed.** `α ×dn α` can be
`pred(0) = −η` when `α²` underflows — the shape that refuted FROB-TRACK-FP (`ft_T2_wrong_sign`) and
the `a4a67e874` `c_hi` (`chi_term_wrong_sign`). Those two were DIVISIONS by the rounded product: a
sign flip in the divisor flips the bound's side. Here the rounded product MULTIPLIES `κ_hi < 0`:
Claim OUT gives `α ×dn α ≤ α²` unconditionally (`−η ≤ α²` included), multiplying a lower bound of
`α²` by a negative `κ_hi` yields an upper bound of `α²κ_hi`, and the outer `×up` is sign-agnostic
(Claim OUT again). `certP_ge` proves it for every value of `α ×dn α` the model allows.

`CERT(α) :⇔ α > 0 ∧ every quantity finite ∧ T_hi(α) < 0`; the finiteness clause is outside the
no-overflow model (it only narrows the defined cases), so the Lean `CERT` is `0 < α` plus
`T_hi(α) < 0`. -/

/-- `BIG_j := |ĝ_j| +up ε_g,j +up (α ×up (|ĥ_j| +up ε_h,j))` — the computed bound on
`|∇q(y)_j|`. -/
noncomputable def certBig {n : ℕ} (α : ℝ) (ĝ εg ĥ εh : Fin n → ℝ) (j : Fin n) : ℝ :=
  M.addUp (M.addUp |ĝ j| (εg j)) (M.mulUp α (M.addUp |ĥ j| (εh j)))

/-- `S := Σup_j δ_hi,j`. -/
noncomputable def certS {n : ℕ} (δ : Fin n → ℝ) : ℝ := M.sumUp (List.ofFn δ)

open Classical in
/-- Errata G5's `P`: the upper endpoint of `α²·κ_hi` with `α² ∈ [α ×dn α, α ×up α]`. -/
noncomputable def certP (α κhi : ℝ) : ℝ :=
  if 0 ≤ κhi then M.mulUp (M.mulUp α α) κhi else M.mulUp (M.mulDn α α) κhi

/-- `α²κ ≤ P` whenever `κ ≤ κ_hi` — BOTH branches, the underflowed `α ×dn α = pred(0) = −η`
case included (see the section header: multiplication by a negative `κ_hi`, not division). Proved. -/
theorem certP_ge {α κ κhi : ℝ} (hκ : κ ≤ κhi) : α ^ 2 * κ ≤ M.certP α κhi := by
  have hα2 : 0 ≤ α ^ 2 := sq_nonneg α
  have h0 : α ^ 2 * κ ≤ α ^ 2 * κhi := mul_le_mul_of_nonneg_left hκ hα2
  unfold certP
  split_ifs with hs
  · have h1 : α ^ 2 ≤ M.mulUp α α := by rw [sq]; exact M.mulUp_ge α α
    have h2 : α ^ 2 * κhi ≤ M.mulUp α α * κhi := mul_le_mul_of_nonneg_right h1 hs
    have h3 := M.mulUp_ge (M.mulUp α α) κhi
    linarith
  · have hs' : κhi < 0 := lt_of_not_ge hs
    have h1 : M.mulDn α α ≤ α ^ 2 := by rw [sq]; exact M.mulDn_le α α
    have h2 : α ^ 2 * κhi ≤ M.mulDn α α * κhi := by nlinarith
    have h3 := M.mulUp_ge (M.mulDn α α) κhi
    linarith

/-- `T_hi(α)` (design §5.5, errata G5 applied). -/
noncomputable def certThi {n : ℕ} (α γhi κhi hmax : ℝ) (ĝ εg ĥ εh δ : Fin n → ℝ) : ℝ :=
  M.addUp
    (M.addUp (M.addUp (M.mulUp α γhi) (M.mulUp (1 / 2) (M.certP α κhi)))
      (M.sumUp (List.ofFn fun j => M.mulUp (M.certBig α ĝ εg ĥ εh j) (δ j))))
    (M.mulUp (M.mulUp (M.mulUp (1 / 2) hmax) (M.certS δ)) (M.certS δ))

/-- **Theorem D-FP** (design §5.5): `CERT(α)` implies `q(x⁺) < q(x)` EXACTLY, for the stored `x`,
`x⁺` and the QP's own `g`, `H`. Hypotheses are precisely the claims of the preceding groups:
`γ ≤ γ_hi` and `κ ≤ κ_hi` (`gammaHi_sound`, `kappaHi_sound`), the per-coordinate gradient and
curvature-product error bounds (`rowGHat_err`, `rowHHat_err`), the AXPY deviation bounds
(`axpy_coord_sound` — `x⁺` is otherwise arbitrary, so snap and clamp are covered), and
`h_max ≥ |H_jk|` with `h_max ≥ 0` (it is a max of absolute values). Proof: the sketch given at review —
`q(x⁺) − q(x) = [αγ + ½α²κ] + [∇q(y)ᵀδ + ½δᵀHδ]` with `y = x + αd`, `δ = x⁺ − y`
(`lemmaD_identity` twice), `|∇q(y)_j| ≤ |ĝ_j| + ε_g,j + α(|ĥ_j| + ε_h,j)` and
`|δᵀHδ| ≤ h_max·(Σ|δ_j|)²`. Proved. -/
theorem certified_descent_fp {n : ℕ} (H : Matrix (Fin n) (Fin n) ℝ) (hH : H.IsSymm)
    (g x d xp ĝ εg ĥ εh δ : Fin n → ℝ) {α γhi κhi hmax : ℝ}
    (hα : 0 < α)
    (hγ : qGrad H g x ⬝ᵥ d ≤ γhi)
    (hκ : d ⬝ᵥ (H *ᵥ d) ≤ κhi)
    (hg : ∀ j, |ĝ j - qGrad H g x j| ≤ εg j)
    (hh : ∀ j, |ĥ j - (H *ᵥ d) j| ≤ εh j)
    (hδ : ∀ j, |xp j - (x j + α * d j)| ≤ δ j)
    (hHmax : ∀ i j, |H i j| ≤ hmax) (hmax0 : 0 ≤ hmax)
    (hcert : M.certThi α γhi κhi hmax ĝ εg ĥ εh δ < 0) :
    qModel H g xp < qModel H g x := by
  set y : Fin n → ℝ := x + α • d with hy
  set dv : Fin n → ℝ := xp - y with hdv
  have hxp : xp = y + dv := by rw [hdv]; ring
  have hyj : ∀ j, y j = x j + α * d j := fun j => by
    rw [hy]; simp [Pi.add_apply, Pi.smul_apply, smul_eq_mul]
  have hdvj : ∀ j, |dv j| ≤ δ j := fun j => by
    rw [hdv]
    have e : (xp - y) j = xp j - (x j + α * d j) := by
      simp only [Pi.sub_apply, hyj j]
    rw [e]
    exact hδ j
  have hδ0 : ∀ j, 0 ≤ δ j := fun j => (abs_nonneg _).trans (hδ j)
  -- the two exact identities
  have hid1 : qModel H g y - qModel H g x =
      α * (qGrad H g x ⬝ᵥ d) + 1 / 2 * α ^ 2 * (d ⬝ᵥ (H *ᵥ d)) := by
    rw [hy]
    exact lemmaD_identity H hH g x d α
  have hid2 : qModel H g xp - qModel H g y =
      qGrad H g y ⬝ᵥ dv + 1 / 2 * (dv ⬝ᵥ (H *ᵥ dv)) := by
    have h := lemmaD_identity H hH g y dv 1
    rw [one_smul, ← hxp] at h
    rw [h]
    ring
  -- (1) α·γ ≤ α ×up γ_hi
  have hB1 : α * (qGrad H g x ⬝ᵥ d) ≤ M.mulUp α γhi :=
    (mul_le_mul_of_nonneg_left hγ hα.le).trans (M.mulUp_ge _ _)
  -- (2) ½α²κ ≤ Q = 0.5 ×up P
  have hB2 : 1 / 2 * α ^ 2 * (d ⬝ᵥ (H *ᵥ d)) ≤ M.mulUp (1 / 2) (M.certP α κhi) := by
    have hP := M.certP_ge hκ (α := α)
    calc 1 / 2 * α ^ 2 * (d ⬝ᵥ (H *ᵥ d)) = 1 / 2 * (α ^ 2 * (d ⬝ᵥ (H *ᵥ d))) := by ring
      _ ≤ 1 / 2 * M.certP α κhi := by linarith
      _ ≤ M.mulUp (1 / 2) (M.certP α κhi) := M.mulUp_ge _ _
  -- (3) ∇q(y)ᵀδ ≤ Σup_j (BIG_j ×up δ_j)
  have hgy : ∀ j, |qGrad H g y j| ≤ M.certBig α ĝ εg ĥ εh j := by
    intro j
    have e : qGrad H g y j = qGrad H g x j + α * (H *ᵥ d) j := by
      rw [hy]
      simp only [qGrad, mulVec_add, mulVec_smul, Pi.add_apply, Pi.smul_apply, smul_eq_mul]
      ring
    have habs1 : |qGrad H g x j| ≤ |ĝ j| + εg j := by
      have h1 : |qGrad H g x j| ≤ |ĝ j| + |qGrad H g x j - ĝ j| := by
        have := abs_add_le (ĝ j) (qGrad H g x j - ĝ j)
        simpa using this
      have h2 : |qGrad H g x j - ĝ j| ≤ εg j := by rw [abs_sub_comm]; exact hg j
      linarith
    have habs2 : |(H *ᵥ d) j| ≤ |ĥ j| + εh j := by
      have h1 : |(H *ᵥ d) j| ≤ |ĥ j| + |(H *ᵥ d) j - ĥ j| := by
        have := abs_add_le (ĥ j) ((H *ᵥ d) j - ĥ j)
        simpa using this
      have h2 : |(H *ᵥ d) j - ĥ j| ≤ εh j := by rw [abs_sub_comm]; exact hh j
      linarith
    have h3 : |qGrad H g y j| ≤ (|ĝ j| + εg j) + α * (|ĥ j| + εh j) := by
      rw [e]
      have h4 := abs_add_le (qGrad H g x j) (α * (H *ᵥ d) j)
      have h5 : |α * (H *ᵥ d) j| = α * |(H *ᵥ d) j| := by
        rw [abs_mul, abs_of_pos hα]
      have h6 : α * |(H *ᵥ d) j| ≤ α * (|ĥ j| + εh j) :=
        mul_le_mul_of_nonneg_left habs2 hα.le
      linarith
    have h7 : |ĝ j| + εg j ≤ M.addUp |ĝ j| (εg j) := M.addUp_ge _ _
    have h8 : α * (|ĥ j| + εh j) ≤ M.mulUp α (M.addUp |ĥ j| (εh j)) :=
      (mul_le_mul_of_nonneg_left (M.addUp_ge _ _) hα.le).trans (M.mulUp_ge _ _)
    have h9 := M.addUp_ge (M.addUp |ĝ j| (εg j)) (M.mulUp α (M.addUp |ĥ j| (εh j)))
    unfold certBig
    linarith
  have hB3 : qGrad H g y ⬝ᵥ dv ≤
      M.sumUp (List.ofFn fun j => M.mulUp (M.certBig α ĝ εg ĥ εh j) (δ j)) := by
    have hterm : ∀ j, qGrad H g y j * dv j ≤ M.mulUp (M.certBig α ĝ εg ĥ εh j) (δ j) := by
      intro j
      have h1 : qGrad H g y j * dv j ≤ |qGrad H g y j| * |dv j| := by
        calc qGrad H g y j * dv j ≤ |qGrad H g y j * dv j| := le_abs_self _
          _ = |qGrad H g y j| * |dv j| := abs_mul _ _
      have h2 : |qGrad H g y j| * |dv j| ≤ M.certBig α ĝ εg ĥ εh j * δ j :=
        mul_le_mul (hgy j) (hdvj j) (abs_nonneg _) ((abs_nonneg _).trans (hgy j))
      exact (h1.trans h2).trans (M.mulUp_ge _ _)
    calc qGrad H g y ⬝ᵥ dv = ∑ j, qGrad H g y j * dv j := rfl
      _ ≤ ∑ j, M.mulUp (M.certBig α ĝ εg ĥ εh j) (δ j) :=
          Finset.sum_le_sum fun j _ => hterm j
      _ = (List.ofFn fun j => M.mulUp (M.certBig α ĝ εg ĥ εh j) (δ j)).sum :=
          List.sum_ofFn.symm
      _ ≤ M.sumUp _ := M.sumUp_ge _
  -- (4) ½δᵀHδ ≤ (0.5 ×up h_max) ×up S ×up S
  have hSd : ∑ j, |dv j| ≤ M.certS δ := by
    calc ∑ j, |dv j| ≤ ∑ j, δ j := Finset.sum_le_sum fun j _ => hdvj j
      _ = (List.ofFn δ).sum := List.sum_ofFn.symm
      _ ≤ M.certS δ := M.sumUp_ge _
  have hSd0 : 0 ≤ ∑ j, |dv j| := Finset.sum_nonneg fun _ _ => abs_nonneg _
  have hS0 : 0 ≤ M.certS δ := hSd0.trans hSd
  have hrow : ∀ i, |(H *ᵥ dv) i| ≤ hmax * ∑ j, |dv j| := by
    intro i
    have e2 : (H *ᵥ dv) i = ∑ j, H i j * dv j := rfl
    rw [e2]
    calc |∑ j, H i j * dv j| ≤ ∑ j, |H i j * dv j| := Finset.abs_sum_le_sum_abs _ _
      _ ≤ ∑ j, hmax * |dv j| := Finset.sum_le_sum fun j _ => by
          rw [abs_mul]
          exact mul_le_mul_of_nonneg_right (hHmax i j) (abs_nonneg _)
      _ = hmax * ∑ j, |dv j| := (Finset.mul_sum _ _ _).symm
  have hquad_real : dv ⬝ᵥ (H *ᵥ dv) ≤ hmax * ((∑ j, |dv j|) * (∑ j, |dv j|)) := by
    calc dv ⬝ᵥ (H *ᵥ dv) = ∑ i, dv i * (H *ᵥ dv) i := rfl
      _ ≤ ∑ i, |dv i| * (hmax * ∑ j, |dv j|) := Finset.sum_le_sum fun i _ => by
          calc dv i * (H *ᵥ dv) i ≤ |dv i * (H *ᵥ dv) i| := le_abs_self _
            _ = |dv i| * |(H *ᵥ dv) i| := abs_mul _ _
            _ ≤ |dv i| * (hmax * ∑ j, |dv j|) :=
                mul_le_mul_of_nonneg_left (hrow i) (abs_nonneg _)
      _ = hmax * ((∑ i, |dv i|) * (∑ j, |dv j|)) := by
          rw [← Finset.sum_mul]
          ring
  have hB4 : 1 / 2 * (dv ⬝ᵥ (H *ᵥ dv)) ≤
      M.mulUp (M.mulUp (M.mulUp (1 / 2) hmax) (M.certS δ)) (M.certS δ) := by
    set Sd := ∑ j, |dv j| with hSdDef
    set S := M.certS δ with hSDef
    have hm1 : (1 : ℝ) / 2 * hmax ≤ M.mulUp (1 / 2) hmax := M.mulUp_ge _ _
    have hm2 := M.mulUp_ge (M.mulUp (1 / 2) hmax) S
    have hm3 := M.mulUp_ge (M.mulUp (M.mulUp (1 / 2) hmax) S) S
    have h2 : Sd * Sd ≤ S * S := mul_le_mul hSd hSd hSd0 hS0
    have h3 : 1 / 2 * hmax * S ≤ M.mulUp (1 / 2) hmax * S :=
      mul_le_mul_of_nonneg_right hm1 hS0
    have h4 : 1 / 2 * hmax * S * S ≤ M.mulUp (M.mulUp (1 / 2) hmax) S * S :=
      mul_le_mul_of_nonneg_right (h3.trans hm2) hS0
    have h5 : 1 / 2 * (dv ⬝ᵥ (H *ᵥ dv)) ≤ 1 / 2 * (hmax * (Sd * Sd)) := by
      linarith [hquad_real]
    have h6 : 1 / 2 * (hmax * (Sd * Sd)) ≤ 1 / 2 * (hmax * (S * S)) := by
      have := mul_le_mul_of_nonneg_left h2 hmax0
      linarith
    have e : 1 / 2 * (hmax * (S * S)) = 1 / 2 * hmax * S * S := by ring
    linarith
  -- assemble
  have ha1 := M.addUp_ge (M.mulUp α γhi) (M.mulUp (1 / 2) (M.certP α κhi))
  have ha2 := M.addUp_ge
    (M.addUp (M.mulUp α γhi) (M.mulUp (1 / 2) (M.certP α κhi)))
    (M.sumUp (List.ofFn fun j => M.mulUp (M.certBig α ĝ εg ĥ εh j) (δ j)))
  have ha3 := M.addUp_ge
    (M.addUp (M.addUp (M.mulUp α γhi) (M.mulUp (1 / 2) (M.certP α κhi)))
      (M.sumUp (List.ofFn fun j => M.mulUp (M.certBig α ĝ εg ĥ εh j) (δ j))))
    (M.mulUp (M.mulUp (M.mulUp (1 / 2) hmax) (M.certS δ)) (M.certS δ))
  have hfinal := hcert
  unfold certThi at hfinal
  linarith [hid1, hid2, hB1, hB2, hB3, hB4]

/-! #### The end-to-end dense composition

Every hypothesis of `certified_descent_fp` discharged by the shipped formulas themselves: the rows
dense (`r_j = n`), the `dot_hi` values the concrete up-accumulations, the `δ_hi` the AXPY bounds.
What remains of `CERT(α)` is exactly its computed test `T_hi(α) < 0` (and `α > 0`); `x`, `g`
stored doubles, `n + 1 ≤ 2²⁶`, `h_max` a bound on `|H_jk|`. -/

/-- The mirror of `dotHiV_ge_mul_abs` with the absolute value on the left factor:
`Σ |a_k|·b_k ≤ dot_hi(|a|, |b|)`. -/
theorem dotHiV_ge_abs_mul {K : ℕ} (a b : Fin K → ℝ) : ∑ k, |a k| * b k ≤ M.dotHiV a b := by
  refine le_trans (Finset.sum_le_sum fun k _ => ?_) (M.dotHiV_ge a b)
  calc |a k| * b k ≤ |a k| * |b k| := mul_le_mul_of_nonneg_left (le_abs_self _) (abs_nonneg _)
    _ = |a k * b k| := (abs_mul _ _).symm

variable {n : ℕ}

/-- `ĝ` from scratch over dense rows: `ĝ_j = fl(g_j + Σ_k H_jk x_k)` by the plain loop. -/
noncomputable def denseGHat (g : Fin n → ℝ) (H : Matrix (Fin n) (Fin n) ℝ)
    (x : Fin n → ℝ) : Fin n → ℝ :=
  fun j => M.rowGHat (g j) (List.ofFn fun k => (H j k, x k))

/-- `ε_g` with `a_j := dot_hi(|H_j·|, |x|)` computed. -/
noncomputable def denseEpsG (g : Fin n → ℝ) (H : Matrix (Fin n) (Fin n) ℝ)
    (x : Fin n → ℝ) : Fin n → ℝ :=
  fun j => M.epsG (g j) n (M.dotHi (List.ofFn fun k => (H j k, x k)))

/-- `ĥ = fl(Hd)` over dense rows. -/
noncomputable def denseHHat (H : Matrix (Fin n) (Fin n) ℝ) (d : Fin n → ℝ) : Fin n → ℝ :=
  fun j => M.rowHHat (List.ofFn fun k => (H j k, d k))

/-- `ε_h` with `a_j := dot_hi(|H_j·|, |d|)` computed. -/
noncomputable def denseEpsH (H : Matrix (Fin n) (Fin n) ℝ) (d : Fin n → ℝ) : Fin n → ℝ :=
  fun j => M.epsH n (M.dotHi (List.ofFn fun k => (H j k, d k)))

/-- The AXPY deviation bounds `δ_hi,j` of the stored step. -/
noncomputable def denseDelta (x : Fin n → ℝ) (α : ℝ) (d xp : Fin n → ℝ) : Fin n → ℝ :=
  fun j => M.axpyDeltaHi (xp j) (M.fl (x j + M.fl (α * d j))) (M.fl (α * d j))

/-- `γ_hi` with `P_γ := dot_hi(|ĝ|, |d|)` and `dot_hi(ε_g, |d|)` computed. -/
noncomputable def denseGammaHi (g : Fin n → ℝ) (H : Matrix (Fin n) (Fin n) ℝ)
    (x d : Fin n → ℝ) : ℝ :=
  M.gammaHiF (M.denseGHat g H x) d (M.dotHiV (M.denseGHat g H x) d)
    (M.dotHiV (M.denseEpsG g H x) d)

/-- `κ_hi` with `P_κ := dot_hi(|d|, |ĥ|)` and `dot_hi(|d|, ε_h)` computed. -/
noncomputable def denseKappaHi (H : Matrix (Fin n) (Fin n) ℝ) (d : Fin n → ℝ) : ℝ :=
  M.kappaHiF (M.denseHHat H d) d (M.dotHiV d (M.denseHHat H d))
    (M.dotHiV d (M.denseEpsH H d))

/-- `κ_lo`, same computed inputs. -/
noncomputable def denseKappaLo (H : Matrix (Fin n) (Fin n) ℝ) (d : Fin n → ℝ) : ℝ :=
  M.kappaLoF (M.denseHHat H d) d (M.dotHiV d (M.denseHHat H d))
    (M.dotHiV d (M.denseEpsH H d))

/-- The dense `ε_g` claim, composed. -/
theorem denseGHat_err (g : Fin n → ℝ) (H : Matrix (Fin n) (Fin n) ℝ) (x : Fin n → ℝ)
    (hrepg : ∀ j, M.rep (g j)) (hn : n + 1 ≤ 2 ^ 26) (j : Fin n) :
    |M.denseGHat g H x j - qGrad H g x j| ≤ M.denseEpsG g H x j := by
  have h := M.rowGHat_err (g j) (hrepg j) (List.ofFn fun k => (H j k, x k))
    (by rw [List.length_ofFn]; exact hn) (M.dotHi_ge _)
  have e1 : ((List.ofFn fun k => (H j k, x k)).map fun p => p.1 * p.2).sum
      = ∑ k, H j k * x k := by
    rw [List.map_ofFn]
    simp only [Function.comp_def]
    exact List.sum_ofFn
  have e2 : qGrad H g x j = g j + ∑ k, H j k * x k := by
    simp only [qGrad, Pi.add_apply]
    have e : (H *ᵥ x) j = ∑ k, H j k * x k := rfl
    rw [e]
    ring
  rw [e1, ← e2] at h
  have e3 : (List.ofFn fun k => (H j k, x k)).length = n := by simp
  rw [e3] at h
  simpa [denseGHat, denseEpsG] using h

/-- The dense `ε_h` claim, composed. -/
theorem denseHHat_err (H : Matrix (Fin n) (Fin n) ℝ) (d : Fin n → ℝ)
    (hn : n ≤ 2 ^ 26) (j : Fin n) :
    |M.denseHHat H d j - (H *ᵥ d) j| ≤ M.denseEpsH H d j := by
  have h := M.rowHHat_err (List.ofFn fun k => (H j k, d k))
    (by rw [List.length_ofFn]; exact hn) (M.dotHi_ge _)
  have e1 : ((List.ofFn fun k => (H j k, d k)).map fun p => p.1 * p.2).sum
      = ∑ k, H j k * d k := by
    rw [List.map_ofFn]
    simp only [Function.comp_def]
    exact List.sum_ofFn
  have e2 : (H *ᵥ d) j = ∑ k, H j k * d k := rfl
  rw [e1, ← e2] at h
  have e3 : (List.ofFn fun k => (H j k, d k)).length = n := by simp
  rw [e3] at h
  simpa [denseHHat, denseEpsH] using h

/-- **Theorem D-FP, end to end** for the dense shipped formulas: `T_hi(α) < 0` with every input
computed as the design computes it — `ĝ`, `ε_g`, `ĥ`, `ε_h` by the loops, the `dot_hi` values by
the up-accumulation, `δ_hi` by AXPY — gives exact descent of the STORED `x⁺` over the stored `x`.
Proved. -/
theorem dense_descent_fp (H : Matrix (Fin n) (Fin n) ℝ) (hH : H.IsSymm)
    (g x d xp : Fin n → ℝ) {α hmax : ℝ}
    (hrepx : ∀ j, M.rep (x j)) (hrepg : ∀ j, M.rep (g j))
    (hn : n + 1 ≤ 2 ^ 26) (hα : 0 < α)
    (hHmax : ∀ i j, |H i j| ≤ hmax) (hmax0 : 0 ≤ hmax)
    (hcert : M.certThi α (M.denseGammaHi g H x d) (M.denseKappaHi H d) hmax
      (M.denseGHat g H x) (M.denseEpsG g H x) (M.denseHHat H d) (M.denseEpsH H d)
      (M.denseDelta x α d xp) < 0) :
    qModel H g xp < qModel H g x := by
  have hn' : n ≤ 2 ^ 26 := Nat.le_of_succ_le hn
  refine M.certified_descent_fp H hH g x d xp (M.denseGHat g H x) (M.denseEpsG g H x)
    (M.denseHHat H d) (M.denseEpsH H d) (M.denseDelta x α d xp) hα ?_ ?_ ?_ ?_ ?_
    hHmax hmax0 hcert
  · exact M.gammaHi_sound H g x d _ _ hn' (M.denseGHat_err g H x hrepg hn)
      (M.dotHiV_ge _ _) (M.dotHiV_ge_mul_abs _ _)
  · exact M.kappaHi_sound H d _ _ hn' (M.denseHHat_err H d hn')
      (M.dotHiV_ge _ _) (M.dotHiV_ge_abs_mul _ _)
  · exact M.denseGHat_err g H x hrepg hn
  · exact M.denseHHat_err H d hn'
  · exact fun j => M.axpy_coord_sound (x j) α (d j) (xp j) (hrepx j)

/-- The dense `κ_lo` is a true lower curvature bound (what the step rule's `κ_lo > 0` reads). -/
theorem dense_kappaLo_sound (H : Matrix (Fin n) (Fin n) ℝ) (d : Fin n → ℝ)
    (hn : n ≤ 2 ^ 26) :
    M.denseKappaLo H d ≤ d ⬝ᵥ (H *ᵥ d) :=
  M.kappaLo_sound H d _ _ hn (M.denseHHat_err H d hn)
    (M.dotHiV_ge _ _) (M.dotHiV_ge_abs_mul _ _)

/-! ### 15d. The computed step-rule inputs (design §5.5, errata G6)

Branch (b) (`γ_hi < 0`, `κ_hi > 0`): `α_D := (2 ×dn (−γ_hi)) /dn κ_hi` (non-finite ⇒
NoCertifiedStep — outside the no-overflow model, narrows the defined cases),
`α_s := (−γ_hi) /dn κ_hi`, `α_c := fl(−γ̂/κ̂)` read only when `κ_lo > 0` and `α_c < α_D`.
Branch (c) (`γ_hi ≥ 0`, `κ_hi < 0`): threshold `(2 ×up γ_hi) /up (−κ_hi)` (`= 2γ_hi/|κ_hi|`
rounded up, since `|κ_hi| = −κ_hi` there).

**`α_s` as written is REFUTED** (`alphaSRaw_wrong_sign`, witness `alphaSRaw_neg_example`): the
admissibility `0 ≤ α_s` fails when the positive quotient `(−γ_hi)/κ_hi` underflows — `fl` returns
`0` and the down-rounding takes `pred(0) = −η < 0` (binary64: any `γ_hi = −η`, `κ_hi = 2⁶⁰`
reaches it). The same `pred`-of-an-underflowing-positive family as groups 13d/14e; with a negative
`α_s` the rule can RETURN the moving step `α = −η < 0`, so this is a soundness defect of the rule's
properties, not liveness. **Guard**: `α_s := max(0, (−γ_hi) /dn κ_hi)` (equivalently, refuse
`α_s < 0`); with the clamp, `α_N = 0` already maps to NoCertifiedStep inside the rule, and both
admissibility conjuncts are proved (`alphaS_bounds`). `α_D` needs no guard — only its upper
one-sided bound is used. -/

/-- `α_D := (2 ×dn (−γ_hi)) /dn κ_hi` (errata G6). -/
noncomputable def alphaD (γhi κhi : ℝ) : ℝ := M.divDn (M.mulDn 2 (-γhi)) κhi

/-- `α_s` AS WRITTEN: `(−γ_hi) /dn κ_hi`. Refuted as an admissible `α_s` — see
`alphaSRaw_wrong_sign`. -/
noncomputable def alphaSRaw (γhi κhi : ℝ) : ℝ := M.divDn (-γhi) κhi

/-- `α_s` with the needed guard: clamped at `0`. -/
noncomputable def alphaS (γhi κhi : ℝ) : ℝ := max 0 (M.alphaSRaw γhi κhi)

/-- Branch (c)'s threshold `(2 ×up γ_hi) /up (−κ_hi)`. -/
noncomputable def tauC (γhi κhi : ℝ) : ℝ := M.divUp (M.mulUp 2 γhi) (-κhi)

/-- `α_c := fl(−γ̂/κ̂)` — plain rounding, no `pred`. -/
noncomputable def alphaC (γh κh : ℝ) : ℝ := M.fl (-γh / κh)

/-- **The `α_s` refutation, mechanism**: when the positive quotient underflows to a rounded `0`
(true in binary64 for `0 < (−γ_hi)/κ_hi < η/2`), the unguarded `α_s` is exactly `−η < 0`,
violating `0 ≤ α_s`. -/
theorem alphaSRaw_wrong_sign {γhi κhi : ℝ} (hfl : M.fl (-γhi / κhi) = 0) :
    M.alphaSRaw γhi κhi = -M.η := by
  unfold alphaSRaw divDn
  rw [hfl, M.pred_eq, neg_zero, M.succ_zero]

-- `trivialModel` carries `η = (1/2)^1074`; unfolding it exceeds the default recursion depth.
set_option maxRecDepth 20000 in
/-- **The `α_s` refutation, witness**: a complete instance in the inhabitant `trivialModelR` with
`γ_hi < 0 < κ_hi` (branch (b)) and the computed unguarded `α_s` negative. -/
theorem alphaSRaw_neg_example :
    trivialModelR.alphaSRaw (-(trivialModel.η / 2)) 1 < 0 ∧
      -(trivialModel.η / 2) < 0 ∧ (0 : ℝ) < 1 := by
  have hη := trivialModel.η_pos
  refine ⟨?_, by linarith, by norm_num⟩
  simp only [alphaSRaw, divDn, triv_toFPModel, triv_fl, triv_pred, neg_neg, div_one]
  linarith

theorem alphaD_le {γhi κhi : ℝ} (hκ : 0 < κhi) : M.alphaD γhi κhi ≤ -2 * γhi / κhi := by
  have h1 : M.mulDn 2 (-γhi) ≤ 2 * -γhi := M.mulDn_le _ _
  have h2 : M.alphaD γhi κhi ≤ M.mulDn 2 (-γhi) / κhi := M.divDn_le _ _
  have h3 : M.mulDn 2 (-γhi) / κhi ≤ 2 * -γhi / κhi := by gcongr
  have e : 2 * -γhi / κhi = -2 * γhi / κhi := by ring
  linarith [e ▸ h3]

theorem alphaSRaw_le {γhi κhi : ℝ} : M.alphaSRaw γhi κhi ≤ -γhi / κhi := M.divDn_le _ _

/-- The guarded `α_s` is admissible: `0 ≤ α_s ≤ −γ_hi/κ_hi` in branch (b). -/
theorem alphaS_bounds {γhi κhi : ℝ} (hγ : γhi ≤ 0) (hκ : 0 < κhi) :
    0 ≤ M.alphaS γhi κhi ∧ M.alphaS γhi κhi ≤ -γhi / κhi :=
  ⟨le_max_left _ _, max_le (div_nonneg (neg_nonneg.mpr hγ) hκ.le) M.alphaSRaw_le⟩

/-- Branch (c)'s computed threshold dominates the exact one: `2γ_hi/(−κ_hi) ≤ τ_c` — and
`−κ_hi = |κ_hi|` there, so this is `stepRule`'s `≥ 2γ_hi/|κ_hi|` requirement. -/
theorem tauC_ge {γhi κhi : ℝ} (_hγ : 0 ≤ γhi) (hκ : κhi < 0) :
    2 * γhi / -κhi ≤ M.tauC γhi κhi := by
  have h1 : 2 * γhi ≤ M.mulUp 2 γhi := M.mulUp_ge _ _
  have h2 : M.mulUp 2 γhi / -κhi ≤ M.tauC γhi κhi := M.divUp_ge _ _
  have hpos : 0 < -κhi := neg_pos.mpr hκ
  have h3 : 2 * γhi / -κhi ≤ M.mulUp 2 γhi / -κhi := by gcongr
  linarith

/-- `α_c ≥ 0` under the orientation `γ̂ ≤ 0` and `κ̂ > 0` (plain round-to-nearest of a
non-negative quotient is non-negative; no `pred` is taken). `κ̂ > 0` comes from `κ_lo > 0` through
`κ_lo ≤ κ̂` (`kappaLoF_le_dotFl`), and in branch (b) the orientation comes from
`γ̂ ≤ γ_hi < 0` (`gammaHiF_ge_dotFl`). -/
theorem alphaC_nonneg {γh κh : ℝ} (hγ : γh ≤ 0) (hκ : 0 < κh) : 0 ≤ M.alphaC γh κh :=
  M.fl_nonneg_of_nonneg _ (div_nonneg (neg_nonneg.mpr hγ) hκ.le)

/-- The step rule's inputs built from the computed forms (errata G6, with the adopted `α_s`
clamp). `γh`, `κh` are the computed `γ̂ = fl(ĝᵀd)`, `κ̂ = fl(dᵀĥ)`. -/
noncomputable def computedInputs (γhi κhi κlo γh κh : ℝ) (αmax : Option ℝ) : StepInputs where
  γhi := γhi
  κhi := κhi
  κlo := κlo
  αD := M.alphaD γhi κhi
  αs := M.alphaS γhi κhi
  αc := M.alphaC γh κh
  τc := M.tauC γhi κhi
  αmax := αmax

/-- **The computed forms are admissible** (design §5.5 "the one step rule"): under the orientation
`γ̂ ≤ 0`, the formula fact `κ_lo ≤ κ̂` (`kappaLoF_le_dotFl`), and a non-negative ratio test, the
computed `StepInputs` satisfy `StepInputs.Admissible`, so every `stepRule_*` property of the ideal
rule transfers to the computed rule. Proved. -/
theorem computedInputs_admissible {γhi κhi κlo γh κh : ℝ} {αmax : Option ℝ}
    (hγh : γh ≤ 0) (hκlo : κlo ≤ κh)
    (hαmax : ∀ a, αmax = some a → 0 ≤ a) :
    (M.computedInputs γhi κhi κlo γh κh αmax).Admissible :=
  ⟨fun _ hκ => M.alphaD_le hκ,
   fun hγ hκ => M.alphaS_bounds hγ.le hκ,
   fun h => M.alphaC_nonneg hγh (lt_of_lt_of_le h hκlo),
   fun hγ hκ => M.tauC_ge hγ hκ,
   hαmax⟩

/-- **Safety of the computed step rule** (ideal step point): a moving step `α > 0` returned by
`stepRule` on the computed inputs certifies `q(x + αd) < q(x)`, given true slope/curvature bounds
`γ ≤ γ_hi`, `κ ≤ κ_hi` (groups 15b). Descent of the STORED step is Theorem D-FP
(`certified_descent_fp`), gated by `CERT`, not by the step rule alone. Proved. -/
theorem computed_stepRule_descent {ι : Type*} [Fintype ι] (H : Matrix ι ι ℝ) (hH : H.IsSymm)
    (g x d : ι → ℝ) {γhi κhi κlo γh κh : ℝ} {αmax : Option ℝ}
    (hγh : γh ≤ 0) (hκlo : κlo ≤ κh)
    (hαmax : ∀ a, αmax = some a → 0 ≤ a)
    (hγ : qGrad H g x ⬝ᵥ d ≤ γhi) (hκ : d ⬝ᵥ (H *ᵥ d) ≤ κhi)
    {k : MoveKind} {α : ℝ}
    (h : stepRule (M.computedInputs γhi κhi κlo γh κh αmax) = .step k α) (hα : 0 < α) :
    qModel H g (x + α • d) < qModel H g x :=
  stepRule_descent H hH g x d (M.computedInputs_admissible hγh hκlo hαmax) hγ hκ h hα

end FPModelR

end QpKernelProofs
