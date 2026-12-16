import QpKernelProofs.ExactAcc
import QpKernelProofs.Farkas

/-!
# 11c. `farkas_exact_exceeds` decides the exact real certificate; composition with Theorem F(i)

Code: `origin/m8-integration` @ `8b9280332`, `src/qp/walk/walk_engine.cpp` (`WE.cpp:L`):
`farkas_exact_exceeds` (`WE.cpp:77-121`), called as the last step of `farkas_certifies`
(`WE.cpp:6929-7084`, the call at `WE.cpp:7083`) with `threshold = kInfeasibilityMarginFactor·margin`
(`WE.cpp:7072`) and the multiplier `y_i = max(y_i_raw, 0)` (`WE.cpp:6937`). The QP's rows are
`A_E x = b_E`, `A_I x ≤ b_I`, box `l ≤ x ≤ u` (`qp_problem.h:9-10, 66`).

The code walks the stored entries of the sparse `A_E`, `A_I`; here every entry `(j, i)` is walked
(dense). The two agree: an unstored entry is an exact zero, and with every input finite a product
with a zero factor adds nothing and refuses nothing (`place_valid`).

* `exceeds_iff`: for finite inputs, `farkas_exact_exceeds = true` iff (a) every column with exact
  `w_i = Σ_j a_ji y_j ≠ 0` has its NEEDED side (`l_i` if `w_i > 0`, `u_i` if `w_i < 0`) finite in
  the code's sense (`|c| < infinite_bound`), and (b) `S − T > 0` for the exact real
  `S = Σ_{w_i ≠ 0} w_i c_i − y_Eᵀb_E − y_Iᵀb_I` and the threshold double's value `T` (entered as the
  negated one-factor product `−T`, `WE.cpp:119`).
* `certifies_infeasible`: `farkas_exact_exceeds = true`, `T ≥ 0` and `y_I ≥ 0` (the clipped `y`)
  imply that `A_E x = b_E`, `A_I x ≤ b_I`, `l ≤ x ≤ u` has NO real solution `x`, through
  `theoremF_i` with zero slacks; `certifies_infeasible_tol` gives the stronger tolerance form under
  the extra hypothesis that `T` covers the exact `Σ|y_E|ρ_E + Σ y_I ρ_I`.
-/

namespace QpKernelProofs

namespace ExactAcc

open Classical

/-- The real value of a 64-bit word (`0` for inf/NaN, which the code never multiplies). -/
noncomputable def wv (w : ℕ) : ℝ := match decode w with
  | some d => d.val
  | none => 0

/-- A word is a finite double. -/
def Fin64 (w : ℕ) : Prop := biasedOf w ≠ 0x7FF

/-- The inputs of `farkas_exact_exceeds` as 64-bit words; `B` is `infinite_bound` (`> 0`, `+∞`
allowed; `qp_problem.h:80`). -/
structure FInput (n me mi : ℕ) where
  AE : Fin me → Fin n → ℕ
  AI : Fin mi → Fin n → ℕ
  bE : Fin me → ℕ
  bI : Fin mi → ℕ
  lo : Fin n → ℕ
  hi : Fin n → ℕ
  yE : Fin me → ℕ
  yI : Fin mi → ℕ
  T : ℕ
  B : EReal

variable {n me mi : ℕ} (I : FInput n me mi)

/-- `!(std::abs(c) < qp.infinite_bound)` is false, i.e. the side is usable (`WE.cpp:107`): `c` is
finite and `|c| < B` (an infinite `c` compares false even with `B = +∞`). -/
def FInput.sideOk (c : ℕ) : Prop := Fin64 c ∧ ((|wv c| : ℝ) : EReal) < I.B

/-- The column accumulator's calls (`WE.cpp:83-97`): `a_ji·y_j` over `A_E` then `A_I`. -/
def FInput.colCalls (i : Fin n) : List (Bool × List ℕ) :=
  List.ofFn (fun j : Fin me => (false, [I.AE j i, I.yE j])) ++
    List.ofFn (fun j : Fin mi => (false, [I.AI j i, I.yI j]))

/-- The total's calls of a column with chosen bound `c` (`WE.cpp:110`): `a_ji·y_j·c`. -/
def FInput.prodCalls (i : Fin n) (c : ℕ) : List (Bool × List ℕ) :=
  List.ofFn (fun j : Fin me => (false, [I.AE j i, I.yE j, c])) ++
    List.ofFn (fun j : Fin mi => (false, [I.AI j i, I.yI j, c]))

/-- The right-hand-side and threshold calls (`WE.cpp:112-119`), all negated. -/
def FInput.rhsCalls : List (Bool × List ℕ) :=
  List.ofFn (fun j : Fin me => (true, [I.yE j, I.bE j])) ++
    List.ofFn (fun j : Fin mi => (true, [I.yI j, I.bI j])) ++ [(true, [I.T])]

/-- One column of the loop (`WE.cpp:81-111`): `none` = `return false`; `some L` = the calls it adds
to the total. -/
noncomputable def FInput.colStep (i : Fin n) : Option (List (Bool × List ℕ)) :=
  match runCalls (I.colCalls i) St.clear with
  | none => none
  | some st =>
    if st.sign = 0 then some []
    else
      let c := if st.sign = 1 then I.lo i else I.hi i
      if I.sideOk c then some (I.prodCalls i c) else none

/-- The column loop. -/
noncomputable def FInput.collect (I : FInput n me mi) :
    List (Fin n) → Option (List (Bool × List ℕ))
  | [] => some []
  | i :: is => match I.colStep i, FInput.collect I is with
    | some a, some b => some (a ++ b)
    | _, _ => none

/-- `farkas_exact_exceeds` (`WE.cpp:77-121`). -/
noncomputable def FInput.exceeds : Bool :=
  match I.collect (List.finRange n) with
  | none => false
  | some L => match runCalls (L ++ I.rhsCalls) St.clear with
    | none => false
    | some st => decide (st.sign = 1)

/-! ### The exact real quantities -/

/-- `w_i = Σ_j a_ji y_j` (exact). -/
noncomputable def FInput.w (i : Fin n) : ℝ :=
  ∑ j, wv (I.AE j i) * wv (I.yE j) + ∑ j, wv (I.AI j i) * wv (I.yI j)

/-- The bound the minimum uses: `l_i` if `w_i > 0`, else `u_i`. -/
noncomputable def FInput.cw (i : Fin n) : ℕ := if 0 < I.w i then I.lo i else I.hi i

/-- `S = Σ_{w_i ≠ 0} w_i c_i − y_Eᵀb_E − y_Iᵀb_I` (exact). -/
noncomputable def FInput.S : ℝ :=
  ∑ i, (if I.w i = 0 then 0 else I.w i * wv (I.cw i)) -
    (∑ j, wv (I.yE j) * wv (I.bE j) + ∑ j, wv (I.yI j) * wv (I.bI j))

/-- Every input word is a finite double. -/
def FInput.AllFinite : Prop :=
  (∀ j i, Fin64 (I.AE j i)) ∧ (∀ j i, Fin64 (I.AI j i)) ∧ (∀ j, Fin64 (I.bE j)) ∧
    (∀ j, Fin64 (I.bI j)) ∧ (∀ j, Fin64 (I.yE j)) ∧ (∀ j, Fin64 (I.yI j)) ∧ Fin64 I.T

/-! ### Call values -/

theorem decodeAll_cons_fin {w : ℕ} {ws : List ℕ} (h : Fin64 w) (hs : ∀ x ∈ ws, Fin64 x) :
    ∃ d ds, decode w = some d ∧ decodeAll ws = some ds ∧ decodeAll (w :: ws) = some (d :: ds) := by
  obtain ⟨ds, h1, -, -⟩ := decodeAll_some ws hs
  obtain ⟨d, hd⟩ : ∃ d, decode w = some d := by
    cases hdw : decode w with
    | none => exact absurd ((decode_none_iff w).mp hdw) h
    | some d => exact ⟨d, rfl⟩
  exact ⟨d, ds, hd, h1, by simp [decodeAll, hd, h1]⟩

theorem wv_of {w : ℕ} {d : Dec} (h : decode w = some d) : wv w = d.val := by simp [wv, h]

theorem prod_vals : ∀ (ws : List ℕ) (ds : List Dec), decodeAll ws = some ds →
    (ds.map Dec.val).prod = (ws.map wv).prod
  | [], ds, h => by simp [decodeAll] at h; subst h; simp
  | w :: ws, ds, h => by
    simp only [decodeAll] at h
    cases hw : decode w with
    | none => simp [hw] at h
    | some d =>
      cases hws : decodeAll ws with
      | none => simp [hw, hws] at h
      | some ds' =>
        simp only [hw, hws, Option.some.injEq] at h
        subst h
        simp [prod_vals ws ds' hws, wv_of hw]

theorem callVal_list (neg0 : Bool) (ws : List ℕ) (h : ∀ x ∈ ws, Fin64 x) :
    callVal (neg0, ws) = (if neg0 then -1 else 1) * (ws.map wv).prod := by
  obtain ⟨ds, hds, -, -⟩ := decodeAll_some ws h
  simp only [callVal, hds, realProd]
  rw [prod_vals ws ds hds]

theorem valid_of (neg0 : Bool) (ws : List ℕ) (h1 : 1 ≤ ws.length) (h3 : ws.length ≤ 3)
    (h : ∀ x ∈ ws, Fin64 x) : ValidCall (neg0, ws) := ⟨h1, h3, h⟩

theorem sum_ofFn_append {k l : ℕ} (f : Fin k → Bool × List ℕ) (g : Fin l → Bool × List ℕ) :
    ((List.ofFn f ++ List.ofFn g).map callVal).sum = ∑ j, callVal (f j) + ∑ j, callVal (g j) := by
  simp [List.map_ofFn, List.sum_ofFn, Function.comp_def]

/-- `realSign x = 1 ↔ 0 < x`. -/
theorem realSign_eq_one (x : ℝ) : realSign x = 1 ↔ 0 < x := by
  rcases lt_trichotomy x 0 with h | h | h
  · simp [realSign, h, not_lt.mpr h.le]
  · simp [realSign, h]
  · simp [realSign, h]

theorem realSign_eq_zero (x : ℝ) : realSign x = 0 ↔ x = 0 := by
  rcases lt_trichotomy x 0 with h | h | h
  · simp [realSign, h, not_lt.mpr h.le, h.ne]
  · simp [realSign, h]
  · simp [realSign, h, h.ne']

variable {I}

/-- The column accumulator returns the exact sign of `w_i`. -/
theorem colSign (hf : I.AllFinite) (hN : me + mi ≤ 2 ^ 254) (i : Fin n) :
    ∃ st, runCalls (I.colCalls i) St.clear = some st ∧ st.sign = realSign (I.w i) := by
  obtain ⟨hAE, hAI, -, -, hyE, hyI, -⟩ := hf
  have hv : ∀ c ∈ I.colCalls i, ValidCall c := by
    intro c hc
    simp only [FInput.colCalls, List.mem_append, List.mem_ofFn] at hc
    rcases hc with ⟨j, rfl⟩ | ⟨j, rfl⟩
    · exact valid_of _ _ (by simp) (by simp) (by simp [hAE j i, hyE j])
    · exact valid_of _ _ (by simp) (by simp) (by simp [hAI j i, hyI j])
  obtain ⟨st, h1, h2⟩ := accSign_exact (I.colCalls i) (by simp [FInput.colCalls]; omega) hv
  refine ⟨st, h1, ?_⟩
  rw [h2]; congr 1
  rw [FInput.colCalls, sum_ofFn_append, FInput.w]
  congr 1
  · refine Finset.sum_congr rfl fun j _ => ?_
    rw [callVal_list _ _ (by simp [hAE j i, hyE j])]; simp
  · refine Finset.sum_congr rfl fun j _ => ?_
    rw [callVal_list _ _ (by simp [hAI j i, hyI j])]; simp

/-- One column, decided (`WE.cpp:96-110`). -/
theorem colStep_eq (hf : I.AllFinite) (hN : me + mi ≤ 2 ^ 254) (i : Fin n) :
    I.colStep i = if I.w i = 0 then some []
      else if I.sideOk (I.cw i) then some (I.prodCalls i (I.cw i)) else none := by
  obtain ⟨st, h1, h2⟩ := colSign hf hN i
  simp only [FInput.colStep, h1, h2]
  by_cases hw : I.w i = 0
  · simp [hw, realSign]
  · have h0 : ¬ realSign (I.w i) = 0 := fun h => hw ((realSign_eq_zero _).mp h)
    have hc : (if realSign (I.w i) = 1 then I.lo i else I.hi i) = I.cw i := by
      unfold FInput.cw
      by_cases hp : 0 < I.w i
      · simp [hp, (realSign_eq_one _).mpr hp]
      · rw [ite_f (fun h => hp ((realSign_eq_one _).mp h)), ite_f hp]
    simp only [h0, hw, ↓reduceIte, hc]

theorem collect_some (f : Fin n → List (Bool × List ℕ)) :
    ∀ l : List (Fin n), (∀ i ∈ l, I.colStep i = some (f i)) → I.collect l = some (l.flatMap f)
  | [], _ => rfl
  | i :: is, h => by
    simp only [FInput.collect, h i (by simp), collect_some f is (fun j hj => h j (by simp [hj])),
      List.flatMap_cons]

theorem collect_none : ∀ l : List (Fin n), (∃ i ∈ l, I.colStep i = none) → I.collect l = none
  | [], h => by simp at h
  | i :: is, h => by
    simp only [FInput.collect]
    rcases h with ⟨j, hj, hn⟩
    rcases List.mem_cons.mp hj with rfl | hj'
    · rw [hn]
    · rw [collect_none is ⟨j, hj', hn⟩]; cases I.colStep i <;> rfl

/-- **11c, `farkas_exact_exceeds` decides the exact certificate**: for finite inputs (and a product
count `≤ 2²⁵⁴`), it returns `true` iff every column with exact `w_i ≠ 0` has its needed side usable
(`|c| < infinite_bound`) and the exact `S − T > 0`. Proved (statement under review). -/
theorem exceeds_iff (hf : I.AllFinite) (hN : n * (me + mi) + me + mi + 1 ≤ 2 ^ 254) :
    I.exceeds = true ↔ (∀ i, I.w i ≠ 0 → I.sideOk (I.cw i)) ∧ 0 < I.S - wv I.T := by
  have hN' : me + mi ≤ 2 ^ 254 := by nlinarith [Nat.zero_le n]
  by_cases hall : ∀ i, I.w i ≠ 0 → I.sideOk (I.cw i)
  · let f : Fin n → List (Bool × List ℕ) := fun i =>
      if I.w i = 0 then [] else I.prodCalls i (I.cw i)
    have hcol := collect_some (I := I) f (List.finRange n) (fun i _ => by
      rw [colStep_eq hf hN' i]
      by_cases hw : I.w i = 0
      · simp [f, hw]
      · simp [f, hw, hall i hw])
    obtain ⟨hAE, hAI, hbE, hbI, hyE, hyI, hT⟩ := hf
    set L := (List.finRange n).flatMap f
    have hv : ∀ c ∈ L ++ I.rhsCalls, ValidCall c := by
      intro c hc
      rcases List.mem_append.mp hc with hc | hc
      · obtain ⟨i, -, hc⟩ := List.mem_flatMap.mp hc
        simp only [f] at hc
        split_ifs at hc with hw
        · simp at hc
        · have hs := (hall i hw).1
          simp only [FInput.prodCalls, List.mem_append, List.mem_ofFn] at hc
          rcases hc with ⟨j, rfl⟩ | ⟨j, rfl⟩
          · exact valid_of _ _ (by simp) (by simp) (by simp [hAE j i, hyE j, hs])
          · exact valid_of _ _ (by simp) (by simp) (by simp [hAI j i, hyI j, hs])
      · simp only [FInput.rhsCalls, List.mem_append, List.mem_ofFn, List.mem_singleton] at hc
        rcases hc with (⟨j, rfl⟩ | ⟨j, rfl⟩) | rfl
        · exact valid_of _ _ (by simp) (by simp) (by simp [hyE j, hbE j])
        · exact valid_of _ _ (by simp) (by simp) (by simp [hyI j, hbI j])
        · exact valid_of _ _ (by simp) (by simp) (by simp [hT])
    have hlen : (L ++ I.rhsCalls).length ≤ 2 ^ 254 := by
      have h1 : L.length ≤ n * (me + mi) := by
        simp only [L, List.length_flatMap]
        calc ((List.finRange n).map fun i => (f i).length).sum
            ≤ ((List.finRange n).map fun _ => me + mi).sum :=
              List.sum_le_sum fun i _ => by
                simp only [f]; split_ifs <;> simp [FInput.prodCalls]
          _ = n * (me + mi) := by simp
      simp [FInput.rhsCalls]; omega
    obtain ⟨st, h1, h2⟩ := accSign_exact (L ++ I.rhsCalls) hlen hv
    have hsum : ((L ++ I.rhsCalls).map callVal).sum = I.S - wv I.T := by
      have hL : (L.map callVal).sum = ∑ i, (if I.w i = 0 then 0 else I.w i * wv (I.cw i)) := by
        have hfm : ∀ l : List (Fin n), ((l.flatMap f).map callVal).sum =
            (l.map fun i => ((f i).map callVal).sum).sum := by
          intro l; induction l with
          | nil => rfl
          | cons i l ih => simp [List.flatMap_cons, ih]
        rw [hfm, ← List.ofFn_eq_map, List.sum_ofFn]
        refine Finset.sum_congr rfl fun i _ => ?_
        simp only [f]
        split_ifs with hw
        · simp
        · have hs := (hall i hw).1
          rw [FInput.prodCalls, sum_ofFn_append, FInput.w, add_mul, Finset.sum_mul, Finset.sum_mul]
          congr 1
          · refine Finset.sum_congr rfl fun j _ => ?_
            rw [callVal_list _ _ (by simp [hAE j i, hyE j, hs])]; simp; ring
          · refine Finset.sum_congr rfl fun j _ => ?_
            rw [callVal_list _ _ (by simp [hAI j i, hyI j, hs])]; simp; ring
      have hR : (I.rhsCalls.map callVal).sum =
          -(∑ j, wv (I.yE j) * wv (I.bE j) + ∑ j, wv (I.yI j) * wv (I.bI j)) - wv I.T := by
        simp only [FInput.rhsCalls, List.map_append, List.sum_append, List.map_ofFn, List.sum_ofFn,
          Function.comp_def, List.map_cons, List.map_nil, List.sum_cons, List.sum_nil]
        rw [callVal_list _ _ (by simp [hT])]
        have e1 : ∀ j, callVal (true, [I.yE j, I.bE j]) = -(wv (I.yE j) * wv (I.bE j)) := fun j => by
          rw [callVal_list _ _ (by simp [hyE j, hbE j])]; simp
        have e2 : ∀ j, callVal (true, [I.yI j, I.bI j]) = -(wv (I.yI j) * wv (I.bI j)) := fun j => by
          rw [callVal_list _ _ (by simp [hyI j, hbI j])]; simp
        simp only [e1, e2, Finset.sum_neg_distrib]
        simp; ring
      rw [List.map_append, List.sum_append, hL, hR, FInput.S]; ring
    unfold FInput.exceeds
    rw [hcol]
    simp only [h1]
    rw [h2, hsum, decide_eq_true_iff, realSign_eq_one]
    exact ⟨fun h => ⟨hall, h⟩, fun h => h.2⟩
  · push Not at hall
    obtain ⟨i, hw, hs⟩ := hall
    have hnone := collect_none (I := I) (List.finRange n) ⟨i, List.mem_finRange i, by
      rw [colStep_eq hf hN' i]; simp [hw, hs]⟩
    unfold FInput.exceeds
    rw [hnone]
    simp only [Bool.false_eq_true, false_iff, not_and]
    exact fun h => absurd (h i hw) hs

/-- The `FSystem` of Theorem F read from the decoded data, with slacks `ρ` and the code's side
classification (a side is finite iff `sideOk`). -/
noncomputable def FInput.sys (I : FInput n me mi) (ρE : Fin me → ℝ) (ρI : Fin mi → ℝ) :
    FSystem (Fin n) (Fin me) (Fin mi) where
  AE := Matrix.of fun j i => wv (I.AE j i)
  bE := fun j => wv (I.bE j)
  AI := Matrix.of fun j i => wv (I.AI j i)
  bI := fun j => wv (I.bI j)
  ρE := ρE
  ρI := ρI
  lo := fun i => if I.sideOk (I.lo i) then some (wv (I.lo i)) else none
  hi := fun i => if I.sideOk (I.hi i) then some (wv (I.hi i)) else none

/-- **11c, composition with Theorem F(i)**: if `farkas_exact_exceeds` returns `true` on finite
inputs with the clipped multiplier `y_I ≥ 0` and a threshold `T` covering the slack term
`Σ|y_E|ρ_E + Σ y_I ρ_I` (for any `ρ ≥ 0`), then NO `x` satisfies `|A_E x − b_E| ≤ ρ_E`,
`A_I x − b_I ≤ ρ_I` and every USABLE side of the box (`sideOk`; sides at or beyond
`infinite_bound`, infinite or NaN impose nothing here, so every point of the QP's box qualifies).
Proved (statement under review). -/
theorem certifies_infeasible_tol (hf : I.AllFinite) (hN : n * (me + mi) + me + mi + 1 ≤ 2 ^ 254)
    (hyI : ∀ j, 0 ≤ wv (I.yI j)) (ρE : Fin me → ℝ) (ρI : Fin mi → ℝ)
    (hT : ∑ j, |wv (I.yE j)| * ρE j + ∑ j, wv (I.yI j) * ρI j ≤ wv I.T)
    (hex : I.exceeds = true) (x : Fin n → ℝ)
    (hlo : ∀ i, I.sideOk (I.lo i) → wv (I.lo i) ≤ x i)
    (hhi : ∀ i, I.sideOk (I.hi i) → x i ≤ wv (I.hi i))
    (hE : ∀ j, |∑ i, wv (I.AE j i) * x i - wv (I.bE j)| ≤ ρE j)
    (hI : ∀ j, ∑ i, wv (I.AI j i) * x i - wv (I.bI j) ≤ ρI j) : False := by
  obtain ⟨hside, hS⟩ := (exceeds_iff hf hN).mp hex
  set P := I.sys ρE ρI
  have hplus : yPlus (fun j => wv (I.yI j)) = fun j => wv (I.yI j) := by
    funext j; simp [yPlus, hyI j]
  have hw : ∀ i, P.w (fun j => wv (I.yE j)) (yPlus fun j => wv (I.yI j)) i = I.w i := by
    intro i
    rw [hplus]
    simp only [FSystem.w, P, FInput.sys, Pi.add_apply, Matrix.vecMul, dotProduct, Matrix.of_apply,
      FInput.w]
    congr 1 <;> exact Finset.sum_congr rfl fun j _ => mul_comm _ _
  have hcol : ∀ i, colMin (I.w i) (P.lo i) (P.hi i) =
      if I.w i = 0 then some 0 else some (I.w i * wv (I.cw i)) := by
    intro i
    simp only [colMin, P, FInput.sys]
    by_cases h0 : I.w i = 0
    · simp [h0]
    · have hs := hside i h0
      by_cases hp : 0 < I.w i
      · have : I.cw i = I.lo i := by simp [FInput.cw, hp]
        rw [this] at hs ⊢; simp [h0, hp, hs]
      · have : I.cw i = I.hi i := by simp [FInput.cw, hp]
        rw [this] at hs ⊢; simp [h0, hp, hs]
  have hcert : formA P (fun j => wv (I.yE j)) (fun j => wv (I.yI j)) = .certified := by
    rw [formA_eq_certified_iff]
    simp only [hw, hcol]
    refine ⟨fun i => by split_ifs <;> rfl, ?_⟩
    have hsum : ∑ i, (if I.w i = 0 then some (0 : ℝ) else some (I.w i * wv (I.cw i))).getD 0 =
        ∑ i, (if I.w i = 0 then 0 else I.w i * wv (I.cw i)) :=
      Finset.sum_congr rfl fun i _ => by split_ifs <;> rfl
    rw [hsum, hplus]
    simp only [FSystem.rhs, P, FInput.sys, dotProduct]
    simp only [FInput.S] at hS
    have : ∑ i, |wv (I.yE i)| * ρE i + ∑ i, wv (I.yI i) * ρI i ≤ wv I.T := hT
    linarith
  refine theoremF_i P _ _ hcert ⟨x, fun i => ⟨fun a ha => ?_, fun a ha => ?_⟩, fun j => ?_,
    fun j => ?_⟩
  · simp only [P, FInput.sys] at ha
    split_ifs at ha with h
    cases ha; exact hlo i h
  · simp only [P, FInput.sys] at ha
    split_ifs at ha with h
    cases ha; exact hhi i h
  · simpa [P, FInput.sys, Matrix.mulVec, dotProduct] using hE j
  · simpa [P, FInput.sys, Matrix.mulVec, dotProduct] using hI j

/-- **11c, the QP as posed is infeasible**: `farkas_exact_exceeds = true` on finite inputs, the
clipped `y_I ≥ 0` and `T ≥ 0` (the code's `10·margin`) imply that `A_E x = b_E`, `A_I x ≤ b_I`,
`l ≤ x ≤ u` has no real solution. Proved (statement under review). -/
theorem certifies_infeasible (hf : I.AllFinite) (hN : n * (me + mi) + me + mi + 1 ≤ 2 ^ 254)
    (hyI : ∀ j, 0 ≤ wv (I.yI j)) (hT : 0 ≤ wv I.T) (hex : I.exceeds = true) (x : Fin n → ℝ)
    (hlo : ∀ i, I.sideOk (I.lo i) → wv (I.lo i) ≤ x i)
    (hhi : ∀ i, I.sideOk (I.hi i) → x i ≤ wv (I.hi i))
    (hE : ∀ j, ∑ i, wv (I.AE j i) * x i = wv (I.bE j))
    (hI : ∀ j, ∑ i, wv (I.AI j i) * x i ≤ wv (I.bI j)) : False :=
  certifies_infeasible_tol hf hN hyI 0 0 (by simpa using hT) hex x hlo hhi
    (fun j => by simp [hE j]) (fun j => by simpa using hI j)

end ExactAcc

end QpKernelProofs
