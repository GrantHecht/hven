import QpKernelProofs.TermZero

/-!
# The active-set machine on a quadratic program

Exact arithmetic. One epoch of a quadratic program with one interval for each label (`QpData`), as
an instance of the machine of `TermNd` and `TermZero`.

* `Good`: the states of the method. `Good.inv`: they satisfy the invariant of the machine.
  `Good.mem_R`, `Good.done_iff`: the current right-hand side lies in a finite set fixed at the start
  of the epoch, so `done` is stationarity on the face.
* Fact A is `q_lt`, for symmetric `H` of any sign: a step of positive length that is not past the
  line minimizer lowers `q`; a step of length zero keeps it. Fact B is `blocker_indep`, for
  independent working rows, also for a step of length zero.
* `Good.need`: independence of ALL rows at a side together with the frozen rows (`Licq`) supplies
  `Need`, which replaces T3. `no_infinite_run_qp`: then no run is infinite.
  `no_infinite_run_qp_often`: it is enough that the run visits such points again and again.
* `move_stepZ`, `delete_stepZ`, `thaw_stepZ`: a step of the method, with an exact ratio test and not
  past the line minimizer, is a step of the machine and leads to a state of the method.

The sides are fixed for the epoch and the ratio test is exact. A row that is beyond its side at
the start of the epoch is covered only if its interval is widened once, at the start, and kept;
feasible, terminal and first-order then refer to the widened sides.

A label may be deleted if its multiplier has the wrong sign, with a threshold of exactly zero. A
label with equal sides is never deleted. If the interval of an equality row was widened, its sides
are no longer equal, and this model lets it be deleted like any other row.

Not modelled: tolerances, minimum steps, sides that change during an epoch, a ratio test that
ignores small rates, a step that is cut short with no blocker, the skip of a blocker, resets,
release moves, rounding, how the inertia of the reduced Hessian is controlled.
-/

namespace QpKernelProofs

namespace QpLink

open Matrix

/-- The right-hand sides that take, label by label, a value from a finite set. -/
def rhsSet {ι : Type*} (R : ι → Finset ℝ) : Set (ι → ℝ) := {b | ∀ i, b i ∈ R i}

theorem rhsSet_finite {ι : Type*} [Finite ι] (R : ι → Finset ℝ) : (rhsSet R).Finite :=
  (Set.Finite.pi' fun i => (R i).finite_toSet)

theorem exists_rhs_iff {ι κ : Type*} [Fintype κ] {R : ι → Finset ℝ} (hR : ∀ i, (R i).Nonempty)
    {H : Matrix κ κ ℝ} {g : κ → ℝ} {a : ι → κ → ℝ} {J : Finset ι} {x : κ → ℝ} :
    (∃ b ∈ rhsSet R, FaceStationary H g a b J x) ↔
      (∀ i ∈ J, a i ⬝ᵥ x ∈ R i) ∧ ∀ d, (∀ i ∈ J, a i ⬝ᵥ d = 0) → qGrad H g x ⬝ᵥ d = 0 := by
  classical
  constructor
  · rintro ⟨b, hb, h1, h2⟩
    exact ⟨fun i hi => h1 i hi ▸ hb i, h2⟩
  · rintro ⟨h1, h2⟩
    refine ⟨fun i => if i ∈ J then a i ⬝ᵥ x else (hR i).choose, fun i => ?_,
      fun i hi => by simp [hi], h2⟩
    by_cases hi : i ∈ J
    · simpa [hi] using h1 i hi
    · simpa [hi] using (hR i).choose_spec

/-- One epoch of a quadratic program: minimize `½xᵀHx + gᵀx` subject to `lo ≤ aᵢᵀx ≤ up`, one row
for each label (bounds on variables are rows too). `T0` are the temporaries frozen at the start of
the epoch and `τ` their values. The sides are fixed for the epoch. -/
structure QpData (κ ι : Type*) [Fintype κ] where
  H : Matrix κ κ ℝ
  symm : H.IsSymm
  g : κ → ℝ
  a : ι → κ → ℝ
  lo : ι → EReal
  up : ι → EReal
  T0 : Finset ι
  τ : ι → ℝ

variable {κ ι : Type*} [Fintype κ] [Fintype ι] [DecidableEq ι] (D : QpData κ ι)

namespace QpData

/-- The value of label `i` at `x`. -/
def act (x : κ → ℝ) (i : ι) : ℝ := D.a i ⬝ᵥ x

/-- Feasible for the sides of the epoch. -/
def Feas (x : κ → ℝ) : Prop := ∀ i, D.lo i ≤ (D.act x i : EReal) ∧ (D.act x i : EReal) ≤ D.up i

/-- The label is at one of its sides. -/
def AtSide (x : κ → ℝ) (i : ι) : Prop :=
  (D.act x i : EReal) = D.lo i ∨ (D.act x i : EReal) = D.up i

/-- Along `p` the label would leave its interval at once. -/
def Blocks (x p : κ → ℝ) (i : ι) : Prop :=
  ((D.act x i : EReal) = D.up i ∧ 0 < D.a i ⬝ᵥ p) ∨ ((D.act x i : EReal) = D.lo i ∧ D.a i ⬝ᵥ p < 0)

/-- The finitely many values that a working or frozen label can have in the epoch. -/
noncomputable def R (i : ι) : Finset ℝ := {(D.lo i).toReal, (D.up i).toReal, D.τ i}

/-- `μ` are multipliers at `x` for the labels in `J`. -/
def Mult (x : κ → ℝ) (J : Finset ι) (μ : ι → ℝ) : Prop :=
  (∀ i ∉ J, μ i = 0) ∧ qGrad D.H D.g x = ∑ i, μ i • D.a i

/-- The gradient vanishes on the directions that keep the values of the labels in `J`. -/
def Stat (x : κ → ℝ) (J : Finset ι) : Prop :=
  ∀ d, (∀ i ∈ J, D.a i ⬝ᵥ d = 0) → qGrad D.H D.g x ⬝ᵥ d = 0

/-- The machine of one epoch. `done` in P and in K: stationary on the face of `W ∪ T`. `thawOk`: a
multiplier that is not zero. `delOk`: a multiplier of the wrong sign for the side at which the label
is; never a label with equal sides. `app` is the test for THAW-APPEND and is left open. -/
noncomputable def model (app : MState ι (κ → ℝ) → ι → Prop) : TermModel ι (κ → ℝ) :=
  qpTermModel D.symm D.g D.a (rhsSet_finite D.R)
    (fun σ => ∃ b ∈ rhsSet D.R, FaceStationary D.H D.g D.a b (σ.W ∪ σ.T) σ.x) app
    (fun σ j => ∃ μ, D.Mult σ.x (σ.W ∪ σ.T) μ ∧ μ j ≠ 0)
    (fun σ j => ∃ μ, D.Mult σ.x (σ.W ∪ σ.T) μ ∧
      ((D.act σ.x j : EReal) = D.lo j ∧ (D.act σ.x j : EReal) < D.up j ∧ μ j < 0 ∨
       (D.act σ.x j : EReal) = D.up j ∧ D.lo j < (D.act σ.x j : EReal) ∧ 0 < μ j))

/-- The states of the method in exact arithmetic: feasible, on the face, independent rows, and a
held blocker at its side and independent of the working rows. -/
structure Good (σ : MState ι (κ → ℝ)) : Prop where
  disj : Disjoint σ.W σ.T
  temps : σ.T ⊆ D.T0
  feas : D.Feas σ.x
  face : ∀ i ∈ σ.W, D.AtSide σ.x i
  frozen : ∀ i ∈ σ.T, D.act σ.x i = D.τ i
  indep : LinearIndepOn ℝ D.a (σ.W ∪ σ.T : Finset ι)
  held : ∀ b, σ.blk = some b → D.AtSide σ.x b ∧ b ∉ σ.W ∪ σ.T ∧
    LinearIndepOn ℝ D.a (insert b (σ.W ∪ σ.T) : Finset ι)

/-- Independence of ALL rows at their sides, together with the frozen ones. -/
def Licq (x : κ → ℝ) (T : Finset ι) : Prop := LinearIndepOn ℝ D.a ({i | D.AtSide x i} ∪ (T : Set ι))

variable {D} {app : MState ι (κ → ℝ) → ι → Prop}

/-! ### Fact B -/

omit [Fintype ι] in
/-- **Fact B.** A label whose value changes along a direction that keeps the values of an
independent set is independent of that set. No other hypothesis; a step of length zero is included.
-/
theorem blocker_indep {J : Finset ι} (hJ : LinearIndepOn ℝ D.a (J : Set ι)) {p : κ → ℝ}
    (hp : ∀ i ∈ J, D.a i ⬝ᵥ p = 0) {b : ι} (hb : D.a b ⬝ᵥ p ≠ 0) :
    b ∉ J ∧ LinearIndepOn ℝ D.a (insert b J : Finset ι) := by
  have hbJ : b ∉ J := fun h => hb (hp b h)
  refine ⟨hbJ, ?_⟩
  rw [Finset.coe_insert]
  refine hJ.insert fun h => hb ?_
  refine Submodule.span_induction (p := fun v _ => v ⬝ᵥ p = 0) ?_ (zero_dotProduct _)
    (fun u v _ _ hu hv => by rw [add_dotProduct, hu, hv, add_zero])
    (fun c u _ hu => by rw [smul_dotProduct, hu, smul_zero]) h
  rintro _ ⟨i, hi, rfl⟩
  exact hp i hi

omit [Fintype ι] [DecidableEq ι] in
theorem card_le_of_indep {J : Finset ι} (hJ : LinearIndepOn ℝ D.a (J : Set ι)) :
    J.card ≤ Fintype.card κ := by
  have h := LinearIndependent.fintype_card_le_finrank hJ
  simpa using h

theorem Good.inv {σ : MState ι (κ → ℝ)} (h : D.Good σ) : (D.model app).Inv σ := by
  refine ⟨card_le_of_indep h.indep, fun b hb => ⟨(h.held b hb).2.1, ?_⟩⟩
  have := card_le_of_indep (h.held b hb).2.2
  rwa [Finset.card_insert_of_notMem (h.held b hb).2.1] at this

/-! ### `done` is the test -/

omit [Fintype ι] [DecidableEq ι] in
theorem R_nonempty (i : ι) : (D.R i).Nonempty := ⟨_, Finset.mem_insert_self _ _⟩

omit [Fintype ι] [DecidableEq ι] in
theorem atSide_mem {x : κ → ℝ} {i : ι} (h : D.AtSide x i) : D.act x i ∈ D.R i := by
  rcases h with h | h <;> simp [R, ← h]

omit [Fintype ι] in
/-- **The current right-hand side lies in the finite set**, in every state of the method. -/
theorem Good.mem_R {σ : MState ι (κ → ℝ)} (h : D.Good σ) :
    ∀ i ∈ σ.W ∪ σ.T, D.act σ.x i ∈ D.R i := by
  intro i hi
  rcases Finset.mem_union.mp hi with hi | hi
  · exact atSide_mem (h.face i hi)
  · simp [R, h.frozen i hi]

theorem Good.done_iff {σ : MState ι (κ → ℝ)} (h : D.Good σ) :
    (D.model app).done σ ↔ D.Stat σ.x (σ.W ∪ σ.T) := by
  have : (D.model app).done σ ↔
      ∃ b ∈ rhsSet D.R, FaceStationary D.H D.g D.a b (σ.W ∪ σ.T) σ.x := by
    simp [model, qpTermModel]
  rw [this, exists_rhs_iff R_nonempty]
  exact ⟨fun h => h.2, fun h' => ⟨h.mem_R, h'⟩⟩

theorem Stat.mult {x : κ → ℝ} {J : Finset ι} (h : D.Stat x J) : ∃ μ, D.Mult x J μ := by
  classical
  let L : (κ → ℝ) → (κ → ℝ) →ₗ[ℝ] ℝ := fun v => dotProductBilin ℝ ℝ v
  have hL : ∀ v d, L v d = v ⬝ᵥ d := fun _ _ => rfl
  have h1 : L (qGrad D.H D.g x) ∈ Submodule.span ℝ (Set.range fun i : J => L (D.a i)) := by
    refine mem_span_of_iInf_ker_le_ker fun d hd => ?_
    simp only [Submodule.mem_iInf, LinearMap.mem_ker, hL] at hd ⊢
    exact h d fun i hi => hd ⟨i, hi⟩
  obtain ⟨c, hc⟩ := (Submodule.mem_span_range_iff_exists_fun ℝ).mp h1
  refine ⟨fun i => if hi : i ∈ J then c ⟨i, hi⟩ else 0, fun i hi => by simp [hi], ?_⟩
  refine dotProduct_eq _ _ fun d => ?_
  have h2 := congrArg (fun f : (κ → ℝ) →ₗ[ℝ] ℝ => f d) hc
  simp only [LinearMap.sum_apply, LinearMap.smul_apply, hL, smul_eq_mul] at h2
  rw [← h2, sum_dotProduct]
  simp only [smul_dotProduct, smul_eq_mul]
  rw [← Finset.sum_subset (Finset.subset_univ J) (fun i _ hi => by simp [hi]),
    ← Finset.sum_coe_sort J]
  simp

theorem Mult.stat {x : κ → ℝ} {J : Finset ι} {μ : ι → ℝ} (h : D.Mult x J μ) : D.Stat x J := by
  intro d hd
  rw [h.2, sum_dotProduct]
  refine Finset.sum_eq_zero fun i _ => ?_
  by_cases hi : i ∈ J
  · rw [smul_dotProduct, hd i hi, smul_zero]
  · rw [h.1 i hi, zero_smul, zero_dotProduct]

/-! ### Independence of the active rows replaces T3 -/

omit [DecidableEq ι] in
theorem mult_unique {s : Set ι} (hs : LinearIndepOn ℝ D.a s) {μ ν : ι → ℝ}
    (hμ : ∀ i, μ i ≠ 0 → i ∈ s) (hν : ∀ i, ν i ≠ 0 → i ∈ s)
    (h : ∑ i, μ i • D.a i = ∑ i, ν i • D.a i) : μ = ν := by
  classical
  have h0 : ∑ i, (μ i - ν i) • D.a i = 0 := by simp [sub_smul, Finset.sum_sub_distrib, h]
  have hz : ∀ i, i ∉ s → μ i - ν i = 0 := fun i hi => by
    rw [not_not.mp fun h => hi (hμ i h), not_not.mp fun h => hi (hν i h), sub_zero]
  funext i
  by_cases hi : i ∈ s
  · have h1 : ∑ i : s, (μ i - ν i) • D.a i = 0 := by
      rw [← h0]
      refine Finset.sum_of_injOn (fun i : s => (i : ι)) Subtype.val_injective.injOn (by simp)
        (fun i _ hi => ?_) (fun _ _ => rfl)
      rw [hz i fun h => hi ⟨⟨i, h⟩, by simp, rfl⟩, zero_smul]
    exact sub_eq_zero.mp (Fintype.linearIndependent_iff.mp hs (fun i => μ i - ν i) h1 ⟨i, hi⟩)
  · exact sub_eq_zero.mp (hz i hi)

open Classical in
variable (D) in
/-- The labels with a nonzero multiplier at `x`, among those at a side or in `T`. -/
noncomputable def need (T : Finset ι) (x : κ → ℝ) : Finset ι :=
  if h : ∃ μ : ι → ℝ, (∀ i, μ i ≠ 0 → D.AtSide x i ∨ i ∈ T) ∧
      qGrad D.H D.g x = ∑ i, μ i • D.a i then Finset.univ.filter fun i => h.choose i ≠ 0 else ∅

omit [DecidableEq ι] in
theorem mem_need {T : Finset ι} {x : κ → ℝ} (hl : D.Licq x T) {μ : ι → ℝ}
    (hμ : ∀ i, μ i ≠ 0 → D.AtSide x i ∨ i ∈ T) (h : qGrad D.H D.g x = ∑ i, μ i • D.a i) (i : ι) :
    i ∈ D.need T x ↔ μ i ≠ 0 := by
  have hex : ∃ μ : ι → ℝ, (∀ i, μ i ≠ 0 → D.AtSide x i ∨ i ∈ T) ∧
      qGrad D.H D.g x = ∑ i, μ i • D.a i := ⟨μ, hμ, h⟩
  have := mult_unique hl hex.choose_spec.1 hμ (hex.choose_spec.2.symm.trans h)
  rw [need, dite_eq_left hex, Finset.mem_filter, this]
  simp

omit [DecidableEq ι] in
theorem need_sub {T : Finset ι} {x : κ → ℝ} {i : ι} (h : i ∈ D.need T x) :
    D.AtSide x i ∨ i ∈ T := by
  classical
  rw [need] at h
  split_ifs at h with hex
  · exact hex.choose_spec.1 i (Finset.mem_filter.mp h).2
  · simp at h

/-- **Independent active rows supply `Need`.** -/
theorem Good.need {σ : MState ι (κ → ℝ)} (h : D.Good σ) (hl : D.Licq σ.x σ.T) :
    (D.model app).Need D.need σ := by
  have hW : ∀ i ∈ σ.W ∪ σ.T, D.AtSide σ.x i ∨ i ∈ σ.T := fun i hi =>
    (Finset.mem_union.mp hi).imp (h.face i) id
  have hs : ∀ {μ}, D.Mult σ.x (σ.W ∪ σ.T) μ → ∀ i, μ i ≠ 0 → D.AtSide σ.x i ∨ i ∈ σ.T :=
    fun hμ i hi => hW i (not_not.mp fun hn => hi (hμ.1 i hn))
  have hc : ∀ J : Finset ι, (∀ i ∈ J, D.AtSide σ.x i ∨ i ∈ σ.T) → J.card ≤ Fintype.card κ :=
    fun J hJ => card_le_of_indep (hl.mono fun i hi => hJ i hi)
  refine ⟨fun _ _ hd i hi => ?_, fun _ _ hd j hj hok => ?_, hc _ fun i hi => ?_, fun b hb =>
    hc _ fun i hi => ?_⟩
  · obtain ⟨μ, hμ⟩ := (h.done_iff.mp hd).mult
    exact not_not.mp fun hn => (mem_need hl (hs hμ) hμ.2 i).mp hi (hμ.1 i hn)
  · obtain ⟨μ, hμ, hsgn⟩ := hok
    refine (mem_need hl (hs hμ) hμ.2 j).mpr ?_
    rcases hsgn with h | h
    · exact h.2.2.ne
    · exact h.2.2.ne'
  · rcases Finset.mem_union.mp hi with hi | hi
    · exact hW i hi
    · exact need_sub hi
  · rcases Finset.mem_insert.mp hi with rfl | hi
    · exact Or.inl (h.held _ hb).1
    rcases Finset.mem_union.mp hi with hi | hi
    · exact hW i hi
    · exact need_sub hi

/-- **No infinite run**, zero-length departures included, if every state of the run is a state of
the method (`Good`: feasible for the fixed sides, working labels exactly at a side, independent
working rows) and at every point of the run ALL rows at a side, together with the frozen rows, are
independent. Independent working rows are not enough (`wheel_cycles`). -/
theorem no_infinite_run_qp (f : ℕ → MState ι (κ → ℝ)) (hg : ∀ k, D.Good (f k))
    (hl : ∀ k, D.Licq (f k).x (f k).T) (hf : ∀ k, (D.model app).StepZ (f k) (f (k + 1))) : False :=
  TermModel.no_infinite_runZ f (hg 0).inv (fun k => (hg k).need (hl k)) hf

/-- **Independence is needed only where the run comes to rest**: no infinite run if, after every
index, the run visits a point where the active rows and the frozen ones are independent. -/
theorem no_infinite_run_qp_often (f : ℕ → MState ι (κ → ℝ)) (hg : ∀ k, D.Good (f k))
    (hl : ∀ N, ∃ k ≥ N, D.Licq (f k).x (f k).T)
    (hf : ∀ k, (D.model app).StepZ (f k) (f (k + 1))) : False := by
  obtain ⟨N, hN⟩ := TermModel.infinite_runZ_stalls f (hg 0).inv hf
  obtain ⟨k, hk, hL⟩ := hl N
  refine no_infinite_run_qp (fun i => f (N + i)) (fun i => hg _) (fun i => ?_) fun i => hf _
  rw [(hN k hk).1, (hN k hk).2] at hL
  rwa [(hN _ (Nat.le_add_right N i)).1, (hN _ (Nat.le_add_right N i)).2]

/-! ### Fact A and the steps of the method -/

omit [Fintype ι] [DecidableEq ι] in
/-- **Fact A.** Not past the line minimizer (`α κ ≤ -γ`), a step along a direction of descent or of
negative curvature lowers `q` strictly unless its length is zero. -/
theorem q_lt {x p : κ → ℝ} {α : ℝ} (hα : 0 < α)
    (hp : qGrad D.H D.g x ⬝ᵥ p < 0 ∨ qGrad D.H D.g x ⬝ᵥ p = 0 ∧ p ⬝ᵥ (D.H *ᵥ p) < 0)
    (hmin : α * (p ⬝ᵥ (D.H *ᵥ p)) ≤ -(qGrad D.H D.g x ⬝ᵥ p)) :
    qModel D.H D.g (x + α • p) < qModel D.H D.g x := by
  have h := lemmaD_identity D.H D.symm D.g x p α
  rcases hp with hp | ⟨h0, hp⟩
  · nlinarith [mul_le_mul_of_nonneg_left hmin hα.le, mul_neg_of_pos_of_neg hα hp]
  · rw [h0] at h
    nlinarith [mul_neg_of_pos_of_neg (pow_pos hα 2) hp]

omit [Fintype ι] [DecidableEq ι] in
theorem act_step (x p : κ → ℝ) (α : ℝ) (i : ι) :
    D.act (x + α • p) i = D.act x i + α * (D.a i ⬝ᵥ p) := by
  simp [act, dotProduct_add, dotProduct_smul]

omit [Fintype ι] [DecidableEq ι] in
theorem Blocks.atSide {x p : κ → ℝ} {b : ι} (h : D.Blocks x p b) :
    D.AtSide x b ∧ D.a b ⬝ᵥ p ≠ 0 := by
  rcases h with h | h
  · exact ⟨Or.inr h.1, h.2.ne'⟩
  · exact ⟨Or.inl h.1, h.2.ne⟩

omit [Fintype ι] in
/-- A step that keeps the remaining labels, to a feasible point, with a blocker of the ratio test
held or none, leads to a state of the method. -/
theorem Good.step {σ : MState ι (κ → ℝ)} (h : D.Good σ) {W T : Finset ι} (hW : W ⊆ σ.W)
    (hT : T ⊆ σ.T) {p : κ → ℝ} (hp : ∀ i ∈ W ∪ T, D.a i ⬝ᵥ p = 0) {α : ℝ}
    (hf : D.Feas (σ.x + α • p)) (car : Bool) {blk : Option ι}
    (hb : ∀ b, blk = some b → D.Blocks (σ.x + α • p) p b) :
    D.Good ⟨W, T, σ.x + α • p, car, blk⟩ := by
  have hi : LinearIndepOn ℝ D.a (W ∪ T : Finset ι) :=
    h.indep.mono (Finset.coe_subset.mpr (Finset.union_subset_union hW hT))
  have ha : ∀ i ∈ W ∪ T, D.act (σ.x + α • p) i = D.act σ.x i := fun i hi => by
    rw [act_step, hp i hi, mul_zero, add_zero]
  refine ⟨Finset.disjoint_of_subset_left hW (Finset.disjoint_of_subset_right hT h.disj),
    hT.trans h.temps, hf, fun i hi' => ?_, fun i hi' => ?_, hi, fun b hb' => ?_⟩
  · have := h.face i (hW hi')
    simpa only [AtSide, ha i (Finset.mem_union_left _ hi')] using this
  · rw [ha i (Finset.mem_union_right _ hi')]; exact h.frozen i (hT hi')
  · obtain ⟨h1, h2⟩ := (hb b hb').atSide
    exact ⟨h1, blocker_indep hi hp h2⟩

/-- **MOVE.** -/
theorem move_stepZ {σ : MState ι (κ → ℝ)} (h : D.Good σ) (hb : σ.blk = none)
    (hs : ¬ D.Stat σ.x (σ.W ∪ σ.T)) {p : κ → ℝ} (hp : ∀ i ∈ σ.W ∪ σ.T, D.a i ⬝ᵥ p = 0) {α : ℝ}
    (hα : 0 ≤ α)
    (hd : qGrad D.H D.g σ.x ⬝ᵥ p < 0 ∨ qGrad D.H D.g σ.x ⬝ᵥ p = 0 ∧ p ⬝ᵥ (D.H *ᵥ p) < 0)
    (hmin : α * (p ⬝ᵥ (D.H *ᵥ p)) ≤ -(qGrad D.H D.g σ.x ⬝ᵥ p)) (hf : D.Feas (σ.x + α • p))
    {blk : Option ι} (hbl : ∀ b, blk = some b → D.Blocks (σ.x + α • p) p b)
    (hend : blk = none → D.Stat (σ.x + α • p) (σ.W ∪ σ.T)) :
    (D.model app).StepZ σ ⟨σ.W, σ.T, σ.x + α • p, σ.car, blk⟩ ∧
      D.Good ⟨σ.W, σ.T, σ.x + α • p, σ.car, blk⟩ := by
  have hg := h.step subset_rfl subset_rfl hp hf σ.car hbl
  refine ⟨?_, hg⟩
  have hx : σ.x + α • p = σ.x ∨ (D.model app).q (σ.x + α • p) < (D.model app).q σ.x := by
    rcases hα.eq_or_lt with rfl | hα
    · simp
    · exact Or.inr (q_lt hα hd hmin)
  have hq : (D.model app).q (σ.x + α • p) ≤ (D.model app).q σ.x := by
    rcases hx with hx | hx
    · rw [hx]
    · exact hx.le
  have hs' : ¬ (D.model app).done σ := fun h' => hs (h.done_iff.mp h')
  rcases blk with _ | b
  · refine .base ?_ hx
    have := TermModel.Step.moveMin (M := D.model app) hb hs' hq (by
      have h' : D.Good { σ with x := σ.x + α • p } := by rw [hb]; exact hg
      exact h'.done_iff.mpr (hend rfl))
    simpa only [hb] using this
  · have := (hg.inv (app := app)).2 b rfl
    exact .base (TermModel.Step.moveBlk hb hs' hq this.1 this.2) hx

theorem Mult.slope {x : κ → ℝ} {J : Finset ι} {μ : ι → ℝ} (h : D.Mult x J μ) {j : ι} {p : κ → ℝ}
    (hp : ∀ i ∈ J, i ≠ j → D.a i ⬝ᵥ p = 0) : qGrad D.H D.g x ⬝ᵥ p = μ j * (D.a j ⬝ᵥ p) := by
  rw [h.2, sum_dotProduct, Finset.sum_eq_single j]
  · rw [smul_dotProduct, smul_eq_mul]
  · intro i _ hij
    by_cases hi : i ∈ J
    · rw [smul_dotProduct, hp i hi hij, smul_zero]
    · rw [h.1 i hi, zero_smul, zero_dotProduct]
  · simp

/-- **DELETE merged with its MOVE**, of any length. -/
theorem delete_stepZ {σ : MState ι (κ → ℝ)} (h : D.Good σ) (hb : σ.blk = none)
    (hc : σ.car = false) (hs : D.Stat σ.x (σ.W ∪ σ.T))
    (hta : ∀ i ∈ σ.T, ¬ (D.model app).thawAppOk σ i) (hth : ∀ i ∈ σ.T, ¬ (D.model app).thawOk σ i)
    {j : ι} (hj : j ∈ σ.W) (hok : (D.model app).delOk σ j) {p : κ → ℝ}
    (hp : ∀ i ∈ σ.W.erase j ∪ σ.T, D.a i ⬝ᵥ p = 0) {α : ℝ} (hα : 0 ≤ α)
    (hd : qGrad D.H D.g σ.x ⬝ᵥ p < 0)
    (hmin : α * (p ⬝ᵥ (D.H *ᵥ p)) ≤ -(qGrad D.H D.g σ.x ⬝ᵥ p)) (hf : D.Feas (σ.x + α • p))
    {blk : Option ι} (hbl : ∀ b, blk = some b → D.Blocks (σ.x + α • p) p b)
    (hend : blk = none → 0 < α) (car : Bool) :
    (D.model app).StepZ σ ⟨σ.W.erase j, σ.T, σ.x + α • p, car, blk⟩ ∧
      D.Good ⟨σ.W.erase j, σ.T, σ.x + α • p, car, blk⟩ := by
  have hg := h.step (Finset.erase_subset _ _) subset_rfl hp hf car hbl
  refine ⟨?_, hg⟩
  have hdone := h.done_iff (app := app).mpr hs
  rcases hα.eq_or_lt with rfl | hα
  · rcases blk with _ | b
    · exact absurd (hend rfl) (lt_irrefl _)
    have hbb := hbl b rfl
    have hI := (hg.inv (app := app)).2 b rfl
    simp only [zero_smul, add_zero] at hbb hI ⊢
    refine .deleteZero hb hc hdone hta hth hj hok ?_ hI.1 hI.2
    rintro rfl
    obtain ⟨μ, hμ, hsg⟩ := hok
    have hsl := hμ.slope (j := b) (p := p) fun i hi hij => hp i (by
      simp only [Finset.mem_union, Finset.mem_erase] at hi ⊢; tauto)
    rw [hsl] at hd
    rcases hsg with ⟨h1, h2, h3⟩ | ⟨h1, h2, h3⟩
    · rcases hbb with ⟨h4, _⟩ | ⟨_, h5⟩
      · exact h2.ne h4
      · nlinarith
    · rcases hbb with ⟨_, h5⟩ | ⟨h4, _⟩
      · nlinarith
      · exact h2.ne' h4
  · have hq := q_lt (D := D) hα (Or.inl hd) hmin
    exact .base (TermModel.Step.deleteMove (M := D.model app) hb hc hdone hta hth hj hok hq
      (hg.inv (app := app)).2) (Or.inr hq)

/-- **THAW merged with its MOVE**, of any length. -/
theorem thaw_stepZ {σ : MState ι (κ → ℝ)} (h : D.Good σ) (hb : σ.blk = none)
    (hc : σ.car = false) (hs : D.Stat σ.x (σ.W ∪ σ.T))
    (hta : ∀ i ∈ σ.T, ¬ (D.model app).thawAppOk σ i)
    {j : ι} (hj : j ∈ σ.T) (hok : (D.model app).thawOk σ j) {p : κ → ℝ}
    (hp : ∀ i ∈ σ.W ∪ σ.T.erase j, D.a i ⬝ᵥ p = 0) {α : ℝ} (hα : 0 ≤ α)
    (hd : qGrad D.H D.g σ.x ⬝ᵥ p < 0)
    (hmin : α * (p ⬝ᵥ (D.H *ᵥ p)) ≤ -(qGrad D.H D.g σ.x ⬝ᵥ p)) (hf : D.Feas (σ.x + α • p))
    {blk : Option ι} (hbl : ∀ b, blk = some b → D.Blocks (σ.x + α • p) p b)
    (hend : blk = none → 0 < α) (car : Bool) :
    (D.model app).StepZ σ ⟨σ.W, σ.T.erase j, σ.x + α • p, car, blk⟩ ∧
      D.Good ⟨σ.W, σ.T.erase j, σ.x + α • p, car, blk⟩ := by
  have hg := h.step subset_rfl (Finset.erase_subset _ _) hp hf car hbl
  refine ⟨?_, hg⟩
  have hdone := h.done_iff (app := app).mpr hs
  rcases hα.eq_or_lt with rfl | hα
  · rcases blk with _ | b
    · exact absurd (hend rfl) (lt_irrefl _)
    have hI := (hg.inv (app := app)).2 b rfl
    simp only [zero_smul, add_zero] at hI ⊢
    exact .thawZero hb hc hdone hta hj hok hI.1 hI.2
  · have hq := q_lt (D := D) hα (Or.inl hd) hmin
    exact .base (TermModel.Step.thawMove (M := D.model app) hb hc hdone hta hj hok hq
      (hg.inv (app := app)).2) (Or.inr hq)

end QpData

end QpLink

end QpKernelProofs
