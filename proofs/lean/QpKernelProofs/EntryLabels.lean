import QpKernelProofs.Phase1Labels

/-!
# Entry of a solve: the reduced re-basis and the labels before phase 1

A solve may inherit a basis and a set of superbasics from an earlier solve whose box was
different. Before phase 1 the labels are reconciled with the new box, the basis is completed by
slacks, and a re-basis may choose a better conditioned basis from the basic and superbasic columns.
A label is *pinned* when its box has zero width: a fixed structural, or the slack of an equality
row.

**Matrices.** Let `W` hold the basic and superbasic columns. The slacks of a set `E` of rows stay
basic, and the re-basis works on the reduced matrix: `W` without these slack columns and without the
rows `E`.
* `slack_block_det`, `slack_block_nonsingular_iff`: a square matrix that contains the slack columns
  of `E` is nonsingular iff the block of the other columns and the other rows is.
* `bs_reduced_extends`: if `W` has full row rank, so has the reduced matrix; a choice of columns
  that is nonsingular on the reduced rows exists; and every such choice, with the slacks of `E`, is
  a nonsingular basis of all rows.
* `slack_fill_nonsingular_iff`: the same when slacks of unpivoted rows complete the choice.
* `shortfall_slack_new`: a slack that completes a choice of maximal rank was not among the columns.

**Labels.** `PartOk` is the partition rule: a pinned structural is nonbasic, and a pinned slack is
basic or nonbasic.
* `reconcile_part`, `completed_part`, `rebasis_part`: the rule holds after the reconciliation of
  arbitrary labels, and is kept by the completion of the basis and by the reduced re-basis.
* `entry_part`, `entry_then_phase1`: the whole entry, followed by any sequence of phase-1 events.
* `temporary_escapes`, `stale_kept_set_breaks_part`, `shortfall_frees_row`,
  `reduced_choice_ignores_coupling`: why the rules are worded as they are, and what they do not
  give.

**Inherited temporaries.** Phase 1 has no temporaries, so an inherited temporary is read as a
superbasic: a pinned one becomes nonbasic like a pinned superbasic, any other one superbasic.

Not modelled: floating-point rank decisions, tolerances and conditioning; how the columns to remove
and the rows to fill are found; the values of the variables and the phase-0 step; how an inherited
label outside the new box, or at an infinite side, is ingested before the reconciliation; the limit
on repeated removals of one column; an entry that ends with an error. The inherited labels are those
found after every earlier step of the start: seeded fixings dropped, starting basis chosen. The two
parts are not linked by a theorem: that the labels chosen as basic form a nonsingular matrix is not
part of the label model.
-/

namespace QpKernelProofs

namespace EntryLabels

open Matrix Phase1RT

/-! ### Matrices: slack columns of kept rows -/

section Matrices

variable {ι κ : Type*} [Fintype ι] [DecidableEq ι]

/-- If the columns `j ∈ E` of a square matrix are multiples `d j` of the unit vectors of their rows,
its determinant is the product of these factors and the determinant of the remaining block. -/
theorem slack_block_det (M : Matrix ι ι ℝ) (E : ι → Prop) [DecidablePred E] (d : ι → ℝ)
    (hM : ∀ i j, E j → M i j = if i = j then d j else 0) :
    M.det = (∏ j : {j // E j}, d j) *
      (M.submatrix (Subtype.val : {i // ¬ E i} → ι) Subtype.val).det := by
  rw [M.twoBlockTriangular_det E fun i hi j hj => by
    rw [hM i j hj, ite_eq_right (by rintro rfl; exact hi hj)]]
  congr 1
  rw [← det_diagonal]
  congr 1
  ext i j
  rw [toSquareBlockProp_def, of_apply, hM _ _ j.2, diagonal_apply]
  simp only [Subtype.ext_iff]
  split_ifs with h
  · rw [h]
  · rfl

/-- **Kept slacks.** A square matrix that contains the slack columns of the rows `E`, with any
nonzero entries, is nonsingular iff its other columns restricted to the other rows are. -/
theorem slack_block_nonsingular_iff (M : Matrix ι ι ℝ) (E : ι → Prop) [DecidablePred E]
    {d : ι → ℝ} (hd : ∀ j, E j → d j ≠ 0)
    (hM : ∀ i j, E j → M i j = if i = j then d j else 0) :
    IsUnit M.det ↔ IsUnit (M.submatrix (Subtype.val : {i // ¬ E i} → ι) Subtype.val).det := by
  have hp : ∏ j : {j // E j}, d j ≠ 0 := Finset.prod_ne_zero_iff.mpr fun j _ => hd j j.2
  rw [slack_block_det M E d hM, isUnit_iff_ne_zero, isUnit_iff_ne_zero, mul_ne_zero_iff]
  exact and_iff_right hp

/-- The columns `σ e` of `A` are the slack columns of the rows `e ∈ E`, with nonzero entries. -/
structure SlackCols (A : Matrix ι κ ℝ) (E : ι → Prop) (σ : {i // E i} → κ) (d : ι → ℝ) : Prop where
  col : ∀ i e, A i (σ e) = if i = e then d e else 0
  ne : ∀ i, E i → d i ≠ 0

/-- The columns that are offered to the re-basis, on the rows that remain. -/
def reduced (A : Matrix ι κ ℝ) (E : ι → Prop) (σ : {i // E i} → κ) :
    Matrix {i // ¬ E i} {k // k ∉ Set.range σ} ℝ :=
  A.submatrix Subtype.val Subtype.val

/-- The full choice of basic columns: the kept slack for a row in `E`, the chosen column for any
other row. -/
def glue (E : ι → Prop) [DecidablePred E] (σ : {i // E i} → κ) (f : {i // ¬ E i} → κ) : ι → κ :=
  fun i => if h : E i then σ ⟨i, h⟩ else f ⟨i, h⟩

omit [DecidableEq ι] in
/-- Rows are independent iff no nonzero combination of them vanishes. -/
theorem row_indep_iff (A : Matrix ι κ ℝ) :
    LinearIndependent ℝ A.row ↔ ∀ z : ι → ℝ, z ᵥ* A = 0 → z = 0 := by
  rw [← vecMul_injective_iff]
  exact injective_iff_map_eq_zero A.vecMulLinear

omit [DecidableEq ι] in
/-- Rows are independent iff the rank is their number. -/
theorem row_indep_iff_rank [Fintype κ] (A : Matrix ι κ ℝ) :
    LinearIndependent ℝ A.row ↔ A.rank = Fintype.card ι := by
  rw [linearIndependent_iff_card_eq_finrank_span, A.rank_eq_finrank_span_row, Set.finrank, eq_comm]

/-- **The reduced matrix has full row rank iff the original one has.** -/
theorem reduced_rank_iff [Fintype κ] {A : Matrix ι κ ℝ} {E : ι → Prop} [DecidablePred E]
    {σ : {i // E i} → κ} {d : ι → ℝ} (hs : SlackCols A E σ d) :
    LinearIndependent ℝ A.row ↔ LinearIndependent ℝ (reduced A E σ).row := by
  classical
  have hsplit : ∀ (z : ι → ℝ) k, (z ᵥ* A) k
      = (∑ i : {i // E i}, z i * A i k) + ∑ i : {i // ¬ E i}, z i * A i k := fun z k =>
    (Fintype.sum_subtype_add_sum_subtype E fun i => z i * A i k).symm
  rw [row_indep_iff, row_indep_iff]
  constructor
  · intro h y hy
    ext i
    let z : ι → ℝ := fun i => if hi : E i then 0 else y ⟨i, hi⟩
    have h0 : z ᵥ* A = 0 := by
      ext k
      rw [hsplit]
      have e1 : ∑ i : {i // E i}, z i * A i k = 0 :=
        Finset.sum_eq_zero fun i _ => by simp [z, i.2]
      have e2 : ∑ i : {i // ¬ E i}, z i * A i k = ∑ i : {i // ¬ E i}, y i * A i k :=
        Finset.sum_congr rfl fun i _ => by simp [z, i.2]
      rw [e1, e2, zero_add]
      by_cases hk : k ∈ Set.range σ
      · obtain ⟨e, rfl⟩ := hk
        refine Finset.sum_eq_zero fun i _ => ?_
        rw [hs.col, ite_eq_right (by intro h; exact i.2 (by rw [h]; exact e.2)), mul_zero]
      · exact congrFun hy ⟨k, hk⟩
    have := congrFun (h z h0) i
    simpa [z, i.2] using this
  · intro h z hz0
    have hE : ∀ i, E i → z i = 0 := by
      intro i hi
      have h1 : (z ᵥ* A) (σ ⟨i, hi⟩) = z i * d i := by
        simp [vecMul, dotProduct, hs.col]
      rw [hz0] at h1
      exact (mul_eq_zero.mp h1.symm).resolve_right (hs.ne i hi)
    have hR := h (fun i => z i) (by
      ext k
      have h1 := hsplit z k
      rw [hz0, Finset.sum_eq_zero fun i _ => by rw [hE i i.2, zero_mul], zero_add] at h1
      exact h1.symm)
    ext i
    by_cases hi : E i
    · exact hE i hi
    · exact congrFun hR ⟨i, hi⟩

/-- A matrix of full row rank contains a nonsingular square choice of columns. -/
theorem exists_basis_columns [Fintype κ] (W : Matrix ι κ ℝ) (h : LinearIndependent ℝ W.row) :
    ∃ f : ι → κ, IsUnit (W.submatrix id f).det := by
  obtain ⟨γ, a, ha, hsp, hli⟩ := exists_linearIndependent' ℝ W.col
  have : Finite γ := Finite.of_injective a ha
  have := Fintype.ofFinite γ
  have hc : Fintype.card γ = Fintype.card ι := by
    rw [← finrank_span_eq_card hli, hsp, ← W.rank_eq_finrank_span_cols]
    exact (row_indep_iff_rank W).mp h
  let e : ι ≃ γ := (Fintype.equivOfCardEq hc).symm
  refine ⟨a ∘ e, ?_⟩
  rw [← isUnit_iff_isUnit_det, ← linearIndependent_col_iff_isUnit]
  exact hli.comp e e.injective

/-- A matrix that contains a nonsingular square choice of columns has full row rank. In particular
the basic and superbasic columns have full row rank when the basis is nonsingular. -/
theorem full_row_rank_of_basis [Fintype κ] {A : Matrix ι κ ℝ} {f : ι → κ}
    (h : IsUnit (A.submatrix id f).det) : A.rank = Fintype.card ι := by
  rw [← isUnit_iff_isUnit_det, ← vecMul_injective_iff_isUnit] at h
  rw [← row_indep_iff_rank, ← vecMul_injective_iff]
  intro y z hyz
  exact h (funext fun j => congrFun hyz (f j))

/-- The columns of a nonsingular choice are distinct. -/
theorem choice_injective {A : Matrix ι κ ℝ} {f : ι → κ}
    (h : IsUnit (A.submatrix id f).det) : Function.Injective f := by
  intro i j hij
  by_contra hne
  exact h.ne_zero (det_zero_of_column_eq hne fun k => by simp [hij])

/-- For any choice of columns, the full basis is nonsingular iff the choice is nonsingular on the
rows outside `E`. No assumption on the rank is made. -/
theorem glue_nonsingular_iff {A : Matrix ι κ ℝ} {E : ι → Prop} [DecidablePred E]
    {σ : {i // E i} → κ} {d : ι → ℝ} (hs : SlackCols A E σ d)
    (f : {i // ¬ E i} → {k // k ∉ Set.range σ}) :
    IsUnit (A.submatrix id (glue E σ fun i => f i)).det
      ↔ IsUnit ((reduced A E σ).submatrix id f).det := by
  rw [slack_block_nonsingular_iff _ E hs.ne fun i j hj => by simp [glue, hj, hs.col]]
  have : (A.submatrix id (glue E σ fun i => (f i : κ))).submatrix
      (Subtype.val : {i // ¬ E i} → ι) Subtype.val = (reduced A E σ).submatrix id f := by
    ext i j
    simp [glue, j.2, reduced]
  rw [this]

/-- **The reduced re-basis extends.** Let `A` hold the basic and superbasic columns, among them the
slacks of the rows `E`, and let it have full row rank. Without these slacks and without the rows `E`
it still has full row rank, so a nonsingular choice of as many columns as rows remain exists; and
WHICHEVER nonsingular choice is made, it gives with the slacks of `E` a nonsingular basis of the
original rows, with distinct columns. -/
theorem bs_reduced_extends [Fintype κ] {A : Matrix ι κ ℝ} {E : ι → Prop} [DecidablePred E]
    {σ : {i // E i} → κ} {d : ι → ℝ} (hs : SlackCols A E σ d) (hA : A.rank = Fintype.card ι) :
    LinearIndependent ℝ (reduced A E σ).row ∧
      (∃ f, IsUnit ((reduced A E σ).submatrix id f).det) ∧
      ∀ f, IsUnit ((reduced A E σ).submatrix id f).det →
        IsUnit (A.submatrix id (glue E σ fun i => f i)).det ∧
          Function.Injective (glue E σ fun i => (f i : κ)) := by
  classical
  have h1 := (reduced_rank_iff hs).mp ((row_indep_iff_rank A).mpr hA)
  refine ⟨h1, exists_basis_columns _ h1, fun f hf => ?_⟩
  have h2 := (glue_nonsingular_iff hs f).mpr hf
  exact ⟨h2, choice_injective h2⟩

/-- The square matrix with the slack column in every row of `U` and the chosen column of `A` in
every other row. -/
def slackFill (A : Matrix ι κ ℝ) (U : ι → Prop) [DecidablePred U] (d : ι → ℝ)
    (g : {i // ¬ U i} → κ) : Matrix ι ι ℝ :=
  of fun i j => if h : U j then (if i = j then d j else 0) else A i (g ⟨j, h⟩)

/-- **Rank shortfall.** Let the re-basis find pivots only in the rows outside `U`, where `U`
contains the kept rows `E` and the unpivoted rows. The chosen columns completed by the slacks of all
rows of `U` are nonsingular iff the choice is nonsingular on its pivot rows. -/
theorem slack_fill_nonsingular_iff (A : Matrix ι κ ℝ) (U : ι → Prop) [DecidablePred U]
    {d : ι → ℝ} (hd : ∀ i, U i → d i ≠ 0) (g : {i // ¬ U i} → κ) :
    IsUnit (slackFill A U d g).det
      ↔ IsUnit (A.submatrix (Subtype.val : {i // ¬ U i} → ι) g).det := by
  rw [slack_block_nonsingular_iff _ U hd fun i j hj => by simp [slackFill, hj]]
  have : (slackFill A U d g).submatrix (Subtype.val : {i // ¬ U i} → ι) Subtype.val
      = A.submatrix Subtype.val g := by
    ext i j
    simp [slackFill, j.2]
  rw [this]

/-- **A completing slack is new.** If the choice `g` is nonsingular on its pivot rows and has as
many columns as the rank of `W`, no column of `W` is the slack of an unpivoted row. So in exact
arithmetic a slack inserted on a shortfall was neither basic nor superbasic. With kept rows this is
to be read for the REDUCED matrix: the slack of a kept row is a column of the full matrix, so there
the hypotheses exclude each other. -/
theorem shortfall_slack_new [Fintype κ] {W : Matrix ι κ ℝ} {U : ι → Prop} [DecidablePred U]
    {g : {i // ¬ U i} → κ} (hg : IsUnit (W.submatrix (Subtype.val : {i // ¬ U i} → ι) g).det)
    (hr : W.rank = Fintype.card {i // ¬ U i}) {i : ι} (hi : U i) {a : ℝ} (ha : a ≠ 0) (k : κ) :
    ¬ ∀ i', W i' k = if i' = i then a else 0 := by
  intro hk
  rw [← isUnit_iff_isUnit_det] at hg
  have hinj := mulVec_injective_iff_isUnit.mpr hg
  have hli : LinearIndependent ℝ fun j => W.col (g j) := by
    rw [Fintype.linearIndependent_iff]
    intro y hy
    refine congrFun (hinj (a₂ := 0) ?_)
    ext p
    have := congrFun hy p
    simpa [mulVec, dotProduct, Finset.sum_apply, mul_comm] using this
  have hle : Submodule.span ℝ (Set.range fun j => W.col (g j)) ≤
      Submodule.span ℝ (Set.range W.col) :=
    Submodule.span_mono (by rintro _ ⟨j, rfl⟩; exact ⟨g j, rfl⟩)
  have heq := Submodule.eq_of_le_of_finrank_eq hle (by
    rw [finrank_span_eq_card hli, ← W.rank_eq_finrank_span_cols, hr])
  have hmem : W.col k ∈ Submodule.span ℝ (Set.range fun j => W.col (g j)) :=
    heq ▸ Submodule.subset_span ⟨k, rfl⟩
  obtain ⟨y, hy⟩ := (Submodule.mem_span_range_iff_exists_fun ℝ).mp hmem
  have hy0 : y = 0 := by
    refine hinj ?_
    ext p
    have h1 := congrFun hy p
    have h2 : W.col k p = 0 := by
      rw [col_apply, hk, ite_eq_right (by rintro rfl; exact p.2 hi)]
    rw [h2] at h1
    simpa [mulVec, dotProduct, Finset.sum_apply, mul_comm] using h1
  have h3 := congrFun hy i
  rw [hy0, col_apply, hk, ite_eq_left rfl] at h3
  simp at h3
  exact ha h3.symm

/-- **What the reduction does not give** (RULE-LEVEL counterexample to "a well conditioned reduced
choice gives a well conditioned basis"). Rows `0` (kept) and `1`; the re-basis sees row `1` only,
where the candidates `(M, 1)` and `(0, 9/10)` show `1` and `9/10`. The larger one gives a basis
whose inverse has the entry `M`, the smaller one a basis whose inverse does not depend on `M`. So a
choice that is well conditioned on the reduced rows can be arbitrarily badly conditioned on all
rows. -/
theorem reduced_choice_ignores_coupling (M : ℝ) :
    !![-1, M; 0, 1] * !![-1, M; 0, 1] = (1 : Matrix (Fin 2) (Fin 2) ℝ) ∧
      !![-1, 0; 0, 9 / 10] * !![-1, 0; 0, 10 / 9] = (1 : Matrix (Fin 2) (Fin 2) ℝ) := by
  constructor <;> ext i j <;> fin_cases i <;> fin_cases j <;> simp

end Matrices

/-! ### Labels: reconciliation with the new box -/

section Labels

variable {L : Type*}

open Classical in
/-- **Reconciliation** of an inherited label with the new box. A pinned label stays only if it is
nonbasic, or a basic slack; otherwise it becomes nonbasic, at the nominal side `side l` (its two
sides coincide). Labels that are not pinned are unchanged. -/
noncomputable def reconcile (pin struct : L → Prop) (side : L → Bool) (st : L → Lab) : L → Lab :=
  fun l => if pin l ∧ (st l = .super ∨ st l = .temp ∨ struct l ∧ st l = .basic)
    then .nonb (side l) else st l

variable {pin struct : L → Prop} {side : L → Bool} {st st' : L → Lab}

/-- A pinned structural becomes nonbasic, whatever its inherited label. -/
theorem reconcile_structural {l : L} (hp : pin l) (hs : struct l) :
    ∃ b, reconcile pin struct side st l = .nonb b := by
  unfold reconcile
  cases h : st l <;> simp [hp, hs]

/-- **The rule holds after the reconciliation, from arbitrary inherited labels.** -/
theorem reconcile_part (pin struct : L → Prop) (side : L → Bool) (st : L → Lab) :
    PartOk pin struct (reconcile pin struct side st) := by
  intro l hl
  unfold reconcile
  split_ifs with h
  · simp
  · simp only [hl, true_and, not_or, not_and] at h
    exact h

/-- Labels that already satisfy the rule are not changed. -/
theorem reconcile_of_part (h : PartOk pin struct st) : reconcile pin struct side st = st := by
  funext l
  refine ite_eq_right ?_
  rintro ⟨hp, h1 | h1 | ⟨h1, h2⟩⟩
  · exact (h l hp).1 h1
  · exact (h l hp).2.1 h1
  · exact (h l hp).2.2 h1 h2

/-- **Reading pinned superbasics only is not enough** (RULE-LEVEL counterexample). Label `0` is the
slack of an equality row, inherited as a temporary. No pinned structural and no pinned superbasic is
present, so a rule that treats only these changes nothing; the partition rule fails, and turning the
temporaries into superbasics makes the slack of an equality row superbasic. -/
theorem temporary_escapes :
    ∃ (pin struct : Fin 1 → Prop) (st : Fin 1 → Lab), pin 0 ∧
      (∀ l, pin l → ¬ struct l ∧ st l ≠ .super) ∧
      ¬ PartOk pin struct st ∧ reenter st 0 = .super :=
  ⟨fun _ => True, fun _ => False, fun _ => .temp, trivial, fun _ _ => ⟨id, by simp⟩,
    fun h => (h 0 trivial).2.1 rfl, rfl⟩

section Count

variable [Fintype L]

open Classical in
/-- The reconciliation shortens the basis by the number of pinned structurals in it, and the
superbasics by the number of pinned ones. -/
theorem reconcile_count (pin struct : L → Prop) (side : L → Bool) (st : L → Lab) :
    num .basic (reconcile pin struct side st)
        + (Finset.univ.filter fun l => pin l ∧ struct l ∧ st l = .basic).card = num .basic st ∧
      num .super (reconcile pin struct side st)
        + (Finset.univ.filter fun l => pin l ∧ st l = .super).card = num .super st := by
  simp only [num_eq_sum, Finset.card_filter, ← Finset.sum_add_distrib]
  constructor <;> refine Finset.sum_congr rfl fun l _ => ?_ <;> unfold reconcile <;>
    by_cases hp : pin l <;> by_cases hs : struct l <;> cases st l <;> simp [hp, hs]

end Count

/-! ### Labels: completion of the basis -/

variable [DecidableEq L]

/-- What the repair of the first factorization may do: remove basic structurals `J`, possibly none,
and insert slacks `S` that were not basic, so that the basis has `m` columns afterwards. In contrast
to a repair of a basis of full size, more slacks may be inserted than structurals are removed. -/
structure CompletionOk [Fintype L] (struct : L → Prop) (m : ℕ) (st : L → Lab) (J S : Finset L) :
    Prop where
  out : ∀ l ∈ J, struct l ∧ st l = .basic
  ins : ∀ l ∈ S, ¬ struct l ∧ st l ≠ .basic
  size : num .basic st + S.card = m + J.card

/-- A repair keeps the rule, whatever the numbers of removed and inserted labels are. -/
theorem exchange_part {J S : Finset L} (out : ∀ l ∈ J, struct l ∧ st l = .basic)
    (ins : ∀ l ∈ S, ¬ struct l) (hP : PartOk pin struct st) :
    PartOk pin struct (repaired st J S) := by
  intro l hl
  have h0 := hP l hl
  have hJ : l ∉ J := fun hj => h0.2.2 (out l hj).1 (out l hj).2
  by_cases hS : l ∈ S
  · simp [repaired, hJ, hS, ins l hS]
  · simpa [repaired, hJ, hS] using h0

section Count

variable [Fintype L]

/-- **The completion keeps the rule.** An inserted slack may be pinned: it becomes basic. -/
theorem completed_part {m : ℕ} {J S : Finset L} (h : CompletionOk struct m st J S)
    (hP : PartOk pin struct st) : PartOk pin struct (repaired st J S) :=
  exchange_part h.out (fun l hl => (h.ins l hl).1) hP

/-- **Sizes after the completion**: the basis has `m` columns; the removed structurals join the
superbasics, and the inserted slacks that were superbasic leave them. -/
theorem completed_count {m : ℕ} {J S : Finset L} (h : CompletionOk struct m st J S) :
    num .basic (repaired st J S) = m ∧
      num .super (repaired st J S) + (S.filter fun l => st l = .super).card
        = num .super st + J.card := by
  have hc : ∀ A : Finset L, A.card = ∑ l, if l ∈ A then 1 else 0 := fun A => by simp
  have hf : (S.filter fun l => st l = .super).card
      = ∑ l, if l ∈ S ∧ st l = .super then 1 else 0 := by
    rw [hc]; simp only [Finset.mem_filter]
  have h1 : num .basic (repaired st J S) + J.card = num .basic st + S.card := by
    simp only [num_eq_sum, hc, ← Finset.sum_add_distrib]
    refine Finset.sum_congr rfl fun l _ => ?_
    by_cases hJ : l ∈ J
    · have hS : l ∉ S := fun hS => (h.ins l hS).1 (h.out l hJ).1
      simp [repaired, hJ, hS, (h.out l hJ).2]
    · by_cases hS : l ∈ S
      · simp [repaired, hJ, hS, (h.ins l hS).2]
      · simp [repaired, hJ, hS]
  refine ⟨by have := h.size; omega, ?_⟩
  rw [hf]
  simp only [num_eq_sum, hc, ← Finset.sum_add_distrib]
  refine Finset.sum_congr rfl fun l _ => ?_
  by_cases hJ : l ∈ J
  · have hS : l ∉ S := fun hS => (h.ins l hS).1 (h.out l hJ).1
    simp [repaired, hJ, hS, (h.out l hJ).2]
  · by_cases hS : l ∈ S <;> simp [repaired, hJ, hS]

omit [DecidableEq L] in
/-- A repair of a basis of full size is a completion. -/
theorem completion_of_repair {J S : Finset L} (h : RepairOk struct st J S) :
    CompletionOk struct (num .basic st) st J S :=
  ⟨h.out, h.ins, by rw [h.card]⟩

/-- **Several rounds are one completion**: the first round completes the basis, later rounds remove
further structurals. -/
theorem completion_trans {m : ℕ} {J S J' S' : Finset L} (h : CompletionOk struct m st J S)
    (h' : CompletionOk struct m (repaired st J S) J' S') :
    CompletionOk struct m st (J ∪ J') (S ∪ S') ∧
      repaired (repaired st J S) J' S' = repaired st (J ∪ J') (S ∪ S') := by
  have dJS : ∀ l ∈ J, l ∉ S := fun l hJ hS => (h.ins l hS).1 (h.out l hJ).1
  have o' : ∀ l ∈ J', l ∉ J ∧ l ∉ S ∧ st l = .basic := fun l hl => by
    have h1 := (h'.out l hl).2
    have hS : l ∉ S := fun hS => (h.ins l hS).1 (h'.out l hl).1
    have hJ : l ∉ J := fun hJ => by simp [repaired, hJ] at h1
    exact ⟨hJ, hS, by simpa [repaired, hJ, hS] using h1⟩
  have i' : ∀ l ∈ S', l ∉ J ∧ l ∉ S ∧ st l ≠ .basic := fun l hl => by
    have h1 := (h'.ins l hl).2
    have hJ : l ∉ J := fun hJ => (h'.ins l hl).1 (h.out l hJ).1
    have hS : l ∉ S := fun hS => h1 (by simp [repaired, hJ, hS])
    exact ⟨hJ, hS, by simpa [repaired, hJ, hS] using h1⟩
  refine ⟨⟨fun l hl => ?_, fun l hl => ?_, ?_⟩, ?_⟩
  · rcases Finset.mem_union.mp hl with hl | hl
    · exact h.out l hl
    · exact ⟨(h'.out l hl).1, (o' l hl).2.2⟩
  · rcases Finset.mem_union.mp hl with hl | hl
    · exact h.ins l hl
    · exact ⟨(h'.ins l hl).1, (i' l hl).2.2⟩
  · rw [Finset.card_union_of_disjoint (Finset.disjoint_right.mpr fun l hl => (o' l hl).1),
      Finset.card_union_of_disjoint (Finset.disjoint_right.mpr fun l hl => (i' l hl).2.1)]
    have h1 := h.size
    have h2 := h'.size
    rw [(completed_count h).1] at h2
    omega
  · funext l
    by_cases h1 : l ∈ J' <;> by_cases h2 : l ∈ S' <;> by_cases h3 : l ∈ J <;>
      by_cases h4 : l ∈ S <;> simp_all [repaired]

open Classical in
/-- **A short basis can always be completed without a removal**, by counting: with `m` slacks and at
most `m` basic labels there are enough slacks that are not basic. Which of them give a nonsingular
basis is not part of the label model. -/
theorem completion_exists {m : ℕ} (hm : (Finset.univ.filter fun l => ¬ struct l).card = m)
    (hb : num .basic st ≤ m) : ∃ S, CompletionOk struct m st ∅ S := by
  have hle : m - num .basic st
      ≤ (Finset.univ.filter fun l => ¬ struct l ∧ st l ≠ .basic).card := by
    have h1 : (Finset.univ.filter fun l => ¬ struct l)
        ⊆ (Finset.univ.filter fun l => ¬ struct l ∧ st l ≠ .basic)
          ∪ Finset.univ.filter fun l => st l = .basic := fun l hl => by
      by_cases h : st l = .basic <;> simp_all
    have h2 := (Finset.card_le_card h1).trans (Finset.card_union_le _ _)
    rw [hm] at h2
    unfold num
    omega
  obtain ⟨S, hS, hc⟩ := Finset.exists_subset_card_eq hle
  exact ⟨S, by simp, fun l hl => by simpa using hS hl, by simp; omega⟩

/-! ### Labels: the reduced re-basis -/

omit [DecidableEq L] in
/-- **The reduced re-basis.** The labels `K` are not offered: they keep their labels. The other
basic and the superbasic labels are redistributed between basic and superbasic. Every other label is
unchanged, except that on a rank shortfall slacks become basic. The basis keeps its size. -/
structure ReBasis (struct K : L → Prop) (st st' : L → Lab) : Prop where
  keep : ∀ l, K l → st' l = st l
  offered : ∀ l, ¬ K l → st l = .basic ∨ st l = .super → st' l = .basic ∨ st' l = .super
  rest : ∀ l, st l ≠ .basic → st l ≠ .super → st' l = st l ∨ ¬ struct l ∧ st' l = .basic
  size : num .basic st' = num .basic st

/-- The labels that must be kept: the basic slacks of equality rows. -/
def Kept (pin struct : L → Prop) (st : L → Lab) (l : L) : Prop :=
  pin l ∧ ¬ struct l ∧ st l = .basic

omit [DecidableEq L] in
/-- A re-basis that is skipped, or that returns the current basis, is the identity. -/
theorem rebasis_refl (struct K : L → Prop) (st : L → Lab) : ReBasis struct K st st :=
  ⟨fun _ _ => rfl, fun _ _ h => h, fun _ _ _ => Or.inl rfl, rfl⟩

omit [DecidableEq L] in
/-- **The reduced re-basis keeps the rule** if it keeps at least the basic slacks of equality rows
of the labels it is applied to. A slack inserted on a shortfall may be pinned: it becomes basic. -/
theorem rebasis_part {K : L → Prop} (h : ReBasis struct K st st')
    (hK : ∀ l, Kept pin struct st l → K l) (hP : PartOk pin struct st) :
    PartOk pin struct st' := by
  intro l hl
  obtain ⟨h1, h2, h3⟩ := hP l hl
  by_cases hb : st l = .basic
  · have hs : ¬ struct l := fun hs => h3 hs hb
    rw [h.keep l (hK l ⟨hl, hs, hb⟩), hb]
    simp [hs]
  · rcases h.rest l hb h1 with e | ⟨hs, e⟩
    · rw [e]; exact ⟨h1, h2, h3⟩
    · rw [e]; simp [hs]

omit [DecidableEq L] in
/-- **Superbasics after the re-basis**: their number rises by the number of slacks inserted on a
shortfall that were neither basic nor superbasic. -/
theorem rebasis_count {K : L → Prop} (h : ReBasis struct K st st') :
    num .super st' = num .super st
      + (Finset.univ.filter fun l => st l ≠ .basic ∧ st l ≠ .super ∧ st' l = .basic).card := by
  have key : num .basic st' + num .super st' = num .basic st + num .super st
      + (Finset.univ.filter fun l => st l ≠ .basic ∧ st l ≠ .super ∧ st' l = .basic).card := by
    simp only [num_eq_sum, Finset.card_filter, ← Finset.sum_add_distrib]
    refine Finset.sum_congr rfl fun l _ => ?_
    by_cases ho : st l = .basic ∨ st l = .super
    · have h' : st' l = .basic ∨ st' l = .super := by
        by_cases hK : K l
        · rwa [h.keep l hK]
        · exact h.offered l hK ho
      rcases ho with e | e <;> rcases h' with e' | e' <;> simp [e, e']
    · rw [not_or] at ho
      rcases h.rest l ho.1 ho.2 with e | ⟨_, e⟩ <;> simp [e, ho.1, ho.2]
  have := h.size
  omega

omit [DecidableEq L] in
/-- Without such an insertion the nonbasic labels, and so the working set, are unchanged, and so is
the number of superbasics. -/
theorem rebasis_working_set {K : L → Prop} (h : ReBasis struct K st st')
    (hn : ∀ l, st l ≠ .basic → st l ≠ .super → st' l ≠ .basic) :
    (∀ l b, st l = .nonb b ↔ st' l = .nonb b) ∧ num .super st' = num .super st := by
  constructor
  · intro l b
    by_cases ho : st l = .basic ∨ st l = .super
    · have h' : st' l = .basic ∨ st' l = .super := by
        by_cases hK : K l
        · rwa [h.keep l hK]
        · exact h.offered l hK ho
      rcases ho with e | e <;> rcases h' with e' | e' <;> simp [e, e']
    · rw [not_or] at ho
      rcases h.rest l ho.1 ho.2 with e | ⟨_, e⟩
      · rw [e]
      · exact absurd e (hn l ho.1 ho.2)
  · rw [rebasis_count h, Finset.filter_false_of_mem fun l _ hl => hn l hl.1 hl.2.1 hl.2.2]
    simp

/-- **The kept slacks must be read after the completion** (RULE-LEVEL counterexample). Label `0` is
the slack of an equality row, nonbasic; label `1` is a basic structural. The repair of the first
factorization removes `1` and inserts `0`. No slack is basic before the repair, so a re-basis that
keeps the slacks found then offers `0`, and can make it superbasic. -/
theorem stale_kept_set_breaks_part :
    ∃ (pin struct : Fin 2 → Prop) (st st' : Fin 2 → Lab) (J S : Finset (Fin 2)),
      PartOk pin struct st ∧ CompletionOk struct 1 st J S ∧
      ReBasis struct (Kept pin struct st) (repaired st J S) st' ∧ ¬ PartOk pin struct st' := by
  refine ⟨fun l => l = 0, fun l => l = 1, ![.nonb false, .basic], ![.super, .basic], {1}, {0},
    ?_, ⟨by decide, by decide, by decide⟩, ?_, ?_⟩
  · rintro l rfl; simp
  · refine ⟨?_, fun l _ => by fin_cases l <;> simp [repaired], by decide, by decide⟩
    rintro l ⟨rfl, -, h⟩; simp at h
  · intro h; exact (h 0 rfl).1 rfl

/-- **On a shortfall the re-basis changes the working set** (RULE-LEVEL counterexample to "a
re-basis leaves the working set as it is"; the label model does not say when a shortfall occurs).
Label `0` is a basic structural, label `1` the nonbasic slack of a working row. The completion of
the new basis makes the slack basic and leaves the structural superbasic: the row leaves the working
set and the superbasics rise by one. -/
theorem shortfall_frees_row :
    ∃ (pin struct : Fin 2 → Prop) (st st' : Fin 2 → Lab), PartOk pin struct st ∧
      ReBasis struct (Kept pin struct st) st st' ∧ st 1 = .nonb false ∧ st' 1 = .basic ∧
      num .super st = 0 ∧ num .super st' = 1 := by
  refine ⟨fun l => l = 1, fun l => l = 0, ![.basic, .nonb false], ![.super, .basic],
    ?_, ⟨?_, fun l _ => by fin_cases l <;> simp, by decide, by decide⟩,
    rfl, rfl, by decide, by decide⟩
  · rintro l rfl; simp
  · rintro l ⟨rfl, -, h⟩; simp at h

/-! ### The whole entry -/

/-- The labels handed to the first factorization: inherited labels are reconciled with the box, and
the temporaries that remain become superbasic. -/
noncomputable def ingested (pin struct : L → Prop) (side : L → Bool) (st : L → Lab) : L → Lab :=
  reenter (reconcile pin struct side st)

omit [DecidableEq L] [Fintype L] in
theorem ingested_part (pin struct : L → Prop) (side : L → Bool) (st : L → Lab) :
    PartOk pin struct (ingested pin struct side st) ∧ ∀ l, ingested pin struct side st l ≠ .temp :=
  ⟨reenter_part (reconcile_part pin struct side st), fun l => by
    unfold ingested reenter; split_ifs with h
    · simp
    · exact h⟩

/-- One repair of a basis of full size, on the labels and the count of removed labels. -/
def Repairs (struct : L → Prop) (p p' : (L → Lab) × ℕ) : Prop :=
  ∃ J S, RepairOk struct p.1 J S ∧ p' = (repaired p.1 J S, p.2 + J.card)

/-- **The entry of a solve**, from arbitrary inherited labels `st₀` to the labels `st` phase 1
starts from, with the number `rep` of labels the entry has removed: ingestion; completion of the
basis to `m` columns, possibly with removals; one reduced re-basis (the identity if it is skipped)
that keeps the basic slacks of equality rows AS THEY ARE AFTER THE COMPLETION; then any number of
repairs, caused by the factorizations of the new basis. -/
inductive Entry (pin struct : L → Prop) (m : ℕ) (st₀ st : L → Lab) (rep : ℕ) : Prop
  | mk {side : L → Bool} {J S : Finset L} {st₁ : L → Lab}
      (complete : CompletionOk struct m (ingested pin struct side st₀) J S)
      (rebasis : ReBasis struct
        (Kept pin struct (repaired (ingested pin struct side st₀) J S))
        (repaired (ingested pin struct side st₀) J S) st₁)
      (repairs : Relation.ReflTransGen (Repairs struct) (st₁, J.card) (st, rep))

/-- **After the entry** the partition rule holds, no label is temporary, and the basis has `m`
columns, whatever the inherited labels were. -/
theorem entry_part {m rep : ℕ} {st₀ : L → Lab} (h : Entry pin struct m st₀ st rep) :
    PartOk pin struct st ∧ (∀ l, st l ≠ .temp) ∧ num .basic st = m := by
  have hrep : ∀ {s : L → Lab} {J S : Finset L}, (∀ l, s l ≠ .temp) →
      ∀ l, repaired s J S l ≠ .temp := by
    intro s J S hs l
    unfold repaired
    split_ifs
    · simp
    · simp
    · exact hs l
  obtain @⟨side, J, S, st₁, h1, h2, h3⟩ := h
  obtain ⟨p0, t0⟩ := ingested_part pin struct side st₀
  have p1 := completed_part h1 p0
  have t1 := hrep (J := J) (S := S) t0
  have n1 := (completed_count h1).1
  have p2 := rebasis_part h2 (fun _ h => h) p1
  have t2 : ∀ l, st₁ l ≠ .temp := by
    intro l
    by_cases hK : Kept pin struct (repaired (ingested pin struct side st₀) J S) l
    · rw [h2.keep l hK]; exact t1 l
    · by_cases ho : repaired (ingested pin struct side st₀) J S l = .basic ∨
          repaired (ingested pin struct side st₀) J S l = .super
      · rcases h2.offered l hK ho with e | e <;> simp [e]
      · rw [not_or] at ho
        rcases h2.rest l ho.1 ho.2 with e | ⟨-, e⟩
        · rw [e]; exact t1 l
        · simp [e]
  have n2 := h2.size.trans n1
  have key : ∀ p, Relation.ReflTransGen (Repairs struct) (st₁, J.card) p →
      PartOk pin struct p.1 ∧ (∀ l, p.1 l ≠ .temp) ∧ num .basic p.1 = m := by
    intro p hp
    induction hp with
    | refl => exact ⟨p2, t2, n2⟩
    | tail _ hr ih =>
      obtain ⟨J', S', hr, rfl⟩ := hr
      exact ⟨repaired_part hr ih.1, hrep ih.2.1, (repair_count hr).1.trans ih.2.2⟩
  exact key _ h3

/-- The state in which phase 1 starts pricing: nothing has been tried, and the count of removed
labels starts at `rep`, the removals made during the entry. -/
def startState {X V : Type*} (st : L → Lab) (x : X) (viol : V) (rep : ℕ) : PState L X V :=
  ⟨st, x, viol, ∅, .pricing, 0, rep⟩

/-- **The rule from the start of a solve.** From arbitrary inherited labels, through the entry and
any sequence of phase-1 events: no pinned label is superbasic or temporary, no pinned structural is
basic, and the basis has `m` columns. With `nx + m` labels a pricing pass makes at most `nx`
direction solves between two restarts on new factors. -/
theorem entry_then_phase1 {X V : Type*} {clr : Bool} {m nx rep : ℕ} {st₀ : L → Lab} {x : X}
    {viol : V} {es : List (Ev L)} {t : PState L X V} (h : Entry pin struct m st₀ st rep)
    (hp : Path clr pin struct (startState st x viol rep) es t) (hL : Fintype.card L = nx + m) :
    PartOk pin struct t.st ∧ num .basic t.st = m ∧ t.solves ≤ nx := by
  obtain ⟨h1, -, h2⟩ := entry_part h
  exact ⟨(part_path hp h1 (by simp [startState])).1, (basis_path hp).trans h2,
    solves_le hp ⟨by simp [startState], by simp [startState]⟩ hL h2⟩

/-- **An entry with a reconciliation, an inserted slack and a re-basis.** It has no removal, no
inherited temporary and no rank shortfall. Structurals `0`, `1`; slacks `2`, `3`, `4`; pinned: `0`,
`2`, `3`. Inherited: `0`, `3`, `4` basic, `1`, `2` superbasic. The reconciliation makes `0` and `2`
nonbasic; the completion inserts `2` and removes nothing; the re-basis keeps the slacks `2` and `3`
and exchanges `4` for `1`. -/
theorem entry_example :
    Entry (fun l : Fin 5 => l = 0 ∨ l = 2 ∨ l = 3) (fun l => l = 0 ∨ l = 1) 3
      ![.basic, .super, .super, .basic, .basic]
      ![.nonb false, .basic, .basic, .basic, .super] 0 := by
  have e : ingested (fun l : Fin 5 => l = 0 ∨ l = 2 ∨ l = 3) (fun l => l = 0 ∨ l = 1)
      (fun _ => false) ![.basic, .super, .super, .basic, .basic]
      = ![.nonb false, .super, .nonb false, .basic, .basic] := by
    funext l
    fin_cases l <;> simp [ingested, reenter, reconcile]
  refine .mk (side := fun _ => false) (J := ∅) (S := {2}) ?_ ?_ .refl <;> rw [e]
  · exact ⟨by decide, by decide, by decide⟩
  · refine ⟨?_, ?_, by decide, by decide⟩ <;> simp only [Kept] <;> decide

end Count

end Labels

end EntryLabels

end QpKernelProofs
