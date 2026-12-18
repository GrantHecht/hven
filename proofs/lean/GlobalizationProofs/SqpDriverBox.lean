import GlobalizationProofs.SqpDriverFrames
import GlobalizationProofs.SqpBoxInvariance

/-!
# The SQP driver transition model, P3a: ε-box invariance at every commit site (pin 907091f84)

Status: **P3a. PROVED 2026-12-17; UNREVIEWED** (PROCESS rule 2). The statements were approved to
prove on 2026-12-17 (`proofs/lean/notes/sqp-driver-p3p5-statements.md` §1.3); each is proved as
written, apart from the dropped hypotheses listed below.

Code pin **`907091f84`** (the v0.2.1 release candidate). Its SQP and QP code is byte-identical to
`69dd2182c`, the pin the statements were drafted at (`git diff 69dd2182c 907091f84` touches only
interior-point files and one QP test), so every anchor here reads the same at both. The P1/P2
model is pinned at `ef0cc6796`; at shipped defaults (both experimental radius keys off) its
transitions are the v0.2.1 driver's (notes §0.1, §0.4). **Scope: both radius keys off.** No P3
statement reads the radius.

Abbreviations as in `proofs/lean/contracts/README.md`: S = `src/sqp/sqp_solver.cpp`,
AES = `src/sqp/assembly_eval_seam.cpp`, SER = `src/sqp/globalization/soc_elastic_restoration.cpp`.

## What is proved

* `BoxSig` (a structure beside `Sig`; `Sig`, `DState`, `Ans`, `Major` and `Oracles` are
  unchanged): the variable box `[lb, ub]` the engine reads (`seam.lower()/upper()`, the missing-
  bound rule applied once at assembly, AES:28-30), and the step box `[lo ctx, up ctx]` of a built
  subproblem (`qp.lower`, `qp.upper`, S:1224-1229, AES:837-838).
* `BoxInv B ε s`: the iterate and both snapshots the driver can move `x` back to (the rollback,
  N1/N2, and the watchdog's best point, P4/P5) lie in the box widened by `ε`.
* The commit sites, one theorem each: `accept_inBox` (the exact box after A1-A6, from ANY
  pre-state), `failureStep_inBoxTol` (the `feasTol` box after F1, from any pre-state),
  `rollback_inBox`, `resume_inBox`.
* The invariant over the 26 constructors: `box_step`, `box_term`, `box_reach`,
  `box_reach_boxTol`, `box_run_prefix`, with `ε = boxTol cfg` (the exact box when
  `qpFailureStep = false`, the `feasTol` box otherwise).
* `exact_box_refuted_at_F1` (in `SqpDriverBoxModel`): the exact-box form is refuted at F1.
* `hFull_le_reach`: the SF-5 measure identity in ε-form along runs.

The case split follows the cascade `branch` (the eqb pattern of `SqpDriverStay.eqb_on_step`):
`MajorBox` is stated over `runMajor` with the answers in hand, and `branch_path` records what the
cascade knows when it selects each leaf.

**CONDITIONAL SCHEMAS** (PROCESS rule 3). Every invariant theorem rests on the oracle rows
`QpBox` (QP-3, EL-5, SOC-6: [R] construction, **[empirical]** engines; QP-15 [R], enforced by code
since `69dd2182c`), on RS-19 (discharged by P3b, `SqpDriverDepth1`, under the further hypotheses
`WrapBox` [I] and `SubRefines` [empirical]), on BX-1..BX-5 (`BoxConform`, [R]) and on BX-3
(`ClampSpec`, [R]). None is "proved for the solver".

**Dropped hypotheses** (a statement carries only what its proof uses; dated 2026-12-17):
`rollback_inBox` drops `hε` and `hcl` (the snapshot is in the box by `BoxInv` alone);
`box_term` drops `hεt` (no terminal leaf commits a failure step; F1's stopped arm keeps `x`).

## Tolerance gaps (PROCESS rule 7)

* **FP-6, the box exactness gap.** The step box is `fl(l − x)`, `fl(u − x)` (AES:837-838,
  S:1228-1229), so `fl(x + v)` for a `v` at its bound can sit ulps outside `[l, u]`. The ℝ model
  has no such gap: `step_lands` is exact over ℝ. No commit projects (S:12359); B2 (S:10314)
  repairs only a non-finite subproblem's point. In IEEE arithmetic the invariant holds up to that
  rounding, **not bounded by the model**; the ε-box TRACE of FP-6 is the evidence channel.
* **The F1 tolerance** `feasTol` is `common.feasibility_tol` (S:11378), absolute per coordinate.
* **The effective box**: a declared bound beyond `common.infinite_bound` is not enforced
  (AES:28-30); the statements are about the effective box.
* The model's own gaps: ℝ width (FP-11), ℝ `h` (FP-9), NaN fails every comparison (FP-15),
  `FunnelStrategy` only, production build only (the `HVEN_TESTING` seam
  `perturb_restoration_walk_step` breaks QP-3 in the test build, QP-12).
-/

namespace GlobalizationProofs

namespace SqpDriver

noncomputable section

open Classical

open SqpBoxInvariance

variable {σ : Sig}

/-! ## 1. The box (EXTENSION: a new structure beside `Sig`) -/

/-- EXTENSION (P3). The variable box as the engine reads it: `seam.lower()/upper()`, where the
rule for a missing bound was applied once at assembly (AES:28-30), so a bound beyond
`common.infinite_bound` is ±∞. Also the step box of a built subproblem (`qp.lower`, `qp.upper`:
a field of the opaque `QpCtx`). -/
structure BoxSig (σ : Sig) where
  lb : Fin σ.n → EReal
  ub : Fin σ.n → EReal
  hlu : ∀ i, lb i ≤ ub i
  lo : σ.QpCtx → Fin σ.n → EReal
  up : σ.QpCtx → Fin σ.n → EReal

/-- `x` lies in the box widened by `ε` on every side (`ε = 0`: the exact box). -/
def InBoxε (B : BoxSig σ) (ε : ℝ) (x : Vec σ.n) : Prop :=
  ∀ i, B.lb i - (ε : EReal) ≤ (x i : EReal) ∧ (x i : EReal) ≤ B.ub i + (ε : EReal)

/-- A step within the context's step box widened by `ε`. -/
def InStep (B : BoxSig σ) (ctx : σ.QpCtx) (ε : ℝ) (v : Vec σ.n) : Prop :=
  ∀ i, B.lo ctx i - (ε : EReal) ≤ (v i : EReal) ∧ (v i : EReal) ≤ B.up ctx i + (ε : EReal)

/-- BX-1: the step box of a context built at `x` is inside the variable box shifted by `x`. -/
def BuildBox (B : BoxSig σ) (ctx : σ.QpCtx) (x : Vec σ.n) : Prop :=
  ∀ i, B.lb i ≤ (x i : EReal) + B.lo ctx i ∧ (x i : EReal) + B.up ctx i ≤ B.ub i

/-- BX-3: `σ.clamp` is the componentwise clamp onto the box: its image is in the exact box. -/
def ClampSpec (B : BoxSig σ) : Prop := ∀ x, InBoxε B 0 (σ.clamp x)

/-- The box tolerance: `feasTol` when the failure step is on, else `0` (the exact box). -/
def boxTol (cfg : Cfg) : ℝ := if cfg.qpFailureStep = true then cfg.feasTol else 0

/-- The P3 invariant: the iterate, the rollback snapshot and the watchdog's best point (the two
points N1/N2 and P4/P5 move `x` back to; design §3a's "snapshots strengthening") are in the
ε-box. -/
def BoxInv (B : BoxSig σ) (ε : ℝ) (s : DState σ) : Prop :=
  InBoxε B ε s.x ∧ (∀ r, s.rollback = some r → InBoxε B ε r.x) ∧
    (∀ w, s.fs = some w → InBoxε B ε w.bx)

/-! ## 2. The contract rows P3 consumes (re-pinned at `907091f84`) -/

/-- QP-3 (re-pin): an optimal dispatch answer's step is in the exact step box. [R] construction
(S:1218-1233, AES:837-838, 886-887; the caller step limit only tightens, S:7101-7120);
**[empirical]** engines. ASSERT @ S:10908. FP-6: exact over ℝ only. -/
def QP_3 (B : BoxSig σ) (O : Oracles σ) : Prop :=
  ∀ i q v, O.qp i q → q.status = .optimal → q.p = some v → InStep B i.ctx 0 v

/-- EL-5 (re-pin): a usable ladder's projected step is in the exact step box. [R] build and
projection (SER:63-76, 221-262); **[empirical]** engine. ASSERT @ S:11110. FP-6. -/
def EL_5 (B : BoxSig σ) (O : Oracles σ) : Prop :=
  ∀ i q r v, O.lad i q r → r.usable = true → r.proj.p = some v → InStep B i.ctx 0 v

/-- SOC-6 (re-pin): an optimal SOC step is in the major's exact step box (the reduced branch
copies the box too, S:4906-4916). [R] build; **[empirical]** engine. ASSERT @ S:11816. FP-6. -/
def SOC_6 (B : BoxSig σ) (O : Oracles σ) : Prop :=
  ∀ i a v, O.soc i a → a.status = .optimal → a.p = some v → InStep B i.ctx 0 v

/-- RS-19: a non-stopped sub-solve answer with a point, requested from an ε-boxed point and
candidate, returns an ε-boxed point. Discharged by P3b (`rs19_of_subRefines`). -/
def RS_19 (B : BoxSig σ) (ε : ℝ) (O : Oracles σ) : Prop :=
  ∀ i o xr, O.sub i o → o.stopped = false → o.xr = some xr →
    InBoxε B ε i.x → (∀ c, i.cand = some c → InBoxε B ε c) → InBoxε B ε xr

/-- QP-15 (P3 form): an optimal answer, and a usable ladder's projected answer, has a sized
finite step. [R], enforced by code since `69dd2182c` (S:10893; the projected answer: S:2200,
2202, 2218, SER:230). ASSERT @ S:11558. -/
def QP_15 (O : Oracles σ) : Prop :=
  (∀ i q, O.qp i q → q.status = .optimal → q.p.isSome) ∧
    (∀ i q r, O.lad i q r → r.usable = true → r.proj.p.isSome)

/-- The oracle rows every P3a statement takes. -/
def QpBox (B : BoxSig σ) (O : Oracles σ) : Prop := QP_3 B O ∧ EL_5 B O ∧ SOC_6 B O ∧ QP_15 O

/-! ## 3. The per-major box conformance of the answers -/

/-- The P3 conformance of a major's answers (the pattern of `EqbConform`): it gives the RECORDED
readings their meaning. BX-1 the build's step box (S:1224-1229, AES:837-838; the context is built
at the post-build point, B2 rebuilding after its clamp, S:10325-10330); BX-2 the recorded
`inBoxTol` bit (S:1327-1331 with `common.feasibility_tol`, S:11378); BX-4 B2's point is the clamp
(S:10314-10325); BX-5 the sub-driver slack reset lands in the box when its base point does
(S:11883-11888, SER:453-476). All [R]. -/
structure BoxConform (B : BoxSig σ) (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop where
  build : BuildBox B a.qctx (buildState (preludeState cfg s a) a).x
  inBoxTol : a.inBoxTol = true → ∀ v, a.qs.p = some v → InStep B a.qctx cfg.feasTol v
  b2 : ∀ x ev, a.b2 = some (x, ev) → x = σ.clamp (preludeState cfg s a).x
  sr : ∀ v, (qsE a).p = some v → InBoxε B 0 ((dispS cfg s a).x + v) → InBoxε B 0 a.srX

/-- **A box-conforming major**: some answers admitted by `AnsOk`, with restoration answers
admitted at the path's request, realize it through `runMajor`, and conform (`BoxConform`). Under
QP-14 it is a `Major` (`MajorBox.major`). -/
def MajorBox (B : BoxSig σ) (cfg : Cfg) (O : Oracles σ) (c : Leaf) (s : DState σ)
    (r : Outcome σ) : Prop :=
  ∃ a ra, AnsOk cfg O s a ∧ RestoAnsOk cfg O s a ra ∧ runMajor cfg a ra s = (c, r) ∧
    BoxConform B cfg s a

/-- One continuing box-conforming major. -/
def StepBox (B : BoxSig σ) (cfg : Cfg) (O : Oracles σ) (s s' : DState σ) : Prop :=
  ∃ c, MajorBox B cfg O c s (.cont s')

/-- Reachability through continuing box-conforming majors. -/
def ReachBox (B : BoxSig σ) (cfg : Cfg) (O : Oracles σ) : DState σ → DState σ → Prop :=
  Relation.ReflTransGen (StepBox B cfg O)

section Lemmas

variable {B : BoxSig σ} {cfg : Cfg} {O : Oracles σ} {s : DState σ} {a : Ans σ}

/-! ## 4. Box arithmetic -/

/-- A box-conforming major is a major (`runMajor_sound`, QP-14). MODEL statement. -/
theorem MajorBox.major {c : Leaf} {r : Outcome σ} (hq : QP_14 O) (h : MajorBox B cfg O c s r) :
    Major cfg O c s r := by
  obtain ⟨a, ra, hok, hra, he, -⟩ := h
  have := runMajor_sound hq hok hra
  rw [he] at this
  exact this

/-- Widening the tolerance keeps a point in the box. EReal arithmetic. -/
theorem inBoxε_mono {ε ε' : ℝ} {x : Vec σ.n} (h : ε ≤ ε') (hx : InBoxε B ε x) :
    InBoxε B ε' x := by
  intro i
  have he : (ε : EReal) ≤ ε' := EReal.coe_le_coe_iff.mpr h
  exact ⟨(EReal.sub_le_sub le_rfl he).trans (hx i).1, (hx i).2.trans (add_le_add le_rfl he)⟩

/-- **A step in the step box lands in the box** (BX-1): over ℝ, exactly. FP-6: in IEEE
arithmetic `fl(x + v)` may sit ulps outside, not bounded by the model. -/
theorem step_lands {ctx : σ.QpCtx} {x v : Vec σ.n} {ε : ℝ} (hb : BuildBox B ctx x)
    (hv : InStep B ctx ε v) : InBoxε B ε (x + v) := by
  intro i
  obtain ⟨hl, hu⟩ := hb i
  obtain ⟨vl, vu⟩ := hv i
  have hxv : (((x + v) i : ℝ) : EReal) = (x i : EReal) + (v i : EReal) := by
    rw [Pi.add_apply, EReal.coe_add]
  rw [hxv]
  constructor
  · calc B.lb i - (ε : EReal) ≤ ((x i : EReal) + B.lo ctx i) - ε := EReal.sub_le_sub hl le_rfl
      _ = (x i : EReal) + (B.lo ctx i - ε) := by rw [sub_eq_add_neg, sub_eq_add_neg, add_assoc]
      _ ≤ (x i : EReal) + v i := add_le_add le_rfl vl
  · calc (x i : EReal) + v i ≤ (x i : EReal) + (B.up ctx i + ε) := add_le_add le_rfl vu
      _ = ((x i : EReal) + B.up ctx i) + ε := (add_assoc _ _ _).symm
      _ ≤ B.ub i + ε := add_le_add hu le_rfl

/-- The box tolerance is non-negative when `feasTol` is. -/
theorem boxTol_nonneg {cfg : Cfg} (hε : 0 ≤ cfg.feasTol) : 0 ≤ boxTol cfg := by
  unfold boxTol
  split_ifs
  exacts [hε, le_rfl]

/-- **The invariant at the start**: `prepare_solve` arms neither snapshot (`Init`). The start
point's box membership is the hypothesis `hx` (B5: a warm point is not projected, S:4122, and
`project_start_point = false` is legal). -/
theorem box_init {ε : ℝ} {s₀ : DState σ} (h0 : Init cfg s₀) (hx : InBoxε B ε s₀.x) :
    BoxInv B ε s₀ := by
  obtain ⟨-, -, -, -, -, -, -, hrb, hfs, -⟩ := h0
  exact ⟨hx, ⟨fun r h => (by rw [hrb] at h; cases h), fun w h => (by rw [hfs] at h; cases h)⟩⟩

/-! ## 5. The intermediate states -/

/-- The invariant moves along a state that keeps `x` and the watch, and keeps or disarms the
rollback. -/
theorem boxInv_of {ε : ℝ} {q q' : DState σ} (h : BoxInv B ε q) (hx : q'.x = q.x)
    (hf : q'.fs = q.fs) (hr : q'.rollback = q.rollback ∨ q'.rollback = none) :
    BoxInv B ε q' := by
  refine ⟨hx ▸ h.1, ⟨fun r hr' => ?_, fun w hw => h.2.2 w (hf ▸ hw)⟩⟩
  rcases hr with hr | hr <;> rw [hr] at hr'
  · exact h.2.1 r hr'
  · cases hr'

/-- The first-major seed arms the watch at the current point (S:9698-9746). -/
theorem seedState_box {ε : ℝ} (hs : BoxInv B ε s) : BoxInv B ε (seedState cfg s) := by
  unfold seedState
  split_ifs
  all_goals first
    | exact hs
    | exact ⟨hs.1, ⟨hs.2.1, fun w hw => by cases Option.some.inj hw; exact hs.1⟩⟩

/-- The watchdog records the current point as its best, or reverts to its best point
(S:9756-9880). -/
theorem watchState_box {ε : ℝ} (r : Rd) (hs : BoxInv B ε s) :
    BoxInv B ε (watchState cfg r s) := by
  unfold watchState
  split
  · exact hs
  · rename_i w hw
    have hb : InBoxε B ε w.bx := hs.2.2 w hw
    dsimp only
    by_cases hlt : rdLt r w.bres
    · simp only [hlt, ite_true]
      split_ifs
      all_goals first
        | exact ⟨hs.1, ⟨fun _ h => (by cases h), fun _ h => (by cases h)⟩⟩
        | exact ⟨hs.1, ⟨hs.2.1, fun w' h => by cases Option.some.inj h; exact hs.1⟩⟩
    · simp only [hlt, ite_false]
      split_ifs
      all_goals first
        | exact ⟨hb, ⟨fun _ h => (by cases h), fun _ h => (by cases h)⟩⟩
        | exact ⟨hs.1, ⟨hs.2.1, fun w' h => by cases Option.some.inj h; exact hb⟩⟩

/-- The prelude (P2-P7) keeps the invariant. -/
theorem prelude_box {ε : ℝ} (hs : BoxInv B ε s) : BoxInv B ε (preludeState cfg s a) := by
  have h := watchState_box (cfg := cfg) a.resid (seedState_box (cfg := cfg) hs)
  unfold preludeState
  dsimp only
  split <;> exact h

theorem buildState_fs (q : DState σ) : (buildState q a).fs = q.fs := by
  unfold buildState; dsimp only; split <;> split_ifs <;> rfl

theorem buildState_qp (q : DState σ) : (buildState q a).qp = a.qctx := by
  unfold buildState; dsimp only; split <;> split_ifs <;> rfl

/-- **The build keeps the invariant** (B1/B2): B2 moves `x` to its clamp (BX-3, BX-4), which is
in the exact box. -/
theorem build_inv {ε : ℝ} (hε : 0 ≤ ε) (hcl : ClampSpec B) (hbc : BoxConform B cfg s a)
    (hs : BoxInv B ε s) : BoxInv B ε (buildState (preludeState cfg s a) a) := by
  have hp := prelude_box (cfg := cfg) (a := a) hs
  refine ⟨?_, ⟨fun r h => hp.2.1 r ((buildState_rollback _).symm.trans h),
    fun w h => hp.2.2 w ((buildState_fs _).symm.trans h)⟩⟩
  cases hb2 : a.b2 with
  | none =>
    simp only [buildState, hb2]
    split_ifs <;> exact hp.1
  | some p =>
    obtain ⟨x, ev⟩ := p
    simp only [buildState, hb2]
    rw [hbc.b2 x ev hb2]
    exact inBoxε_mono hε (hcl _)

/-! ## 6. What the cascade knows at a leaf -/

/-- The path facts the leaf writes read: the snapshot a rollback restores, the failure step's
gate, and the verdict branch's prefix. -/
def BrPath (cfg : Cfg) (s : DState σ) (a : Ans σ) : Br σ → Prop
  | .n1 r => s.rollback = some r
  | .n2 r => (buildState (preludeState cfg s a) a).rollback = some r
  | .f1 v => F1g cfg s a ∧ a.qs.p = some v
  | .x2 => Popt cfg s a
  | .x3 => Popt cfg s a
  | .acc xC => Popt cfg s a ∧ (vOut cfg s a).xT = some xC
  | _ => True

theorem path_verdict (hP : Popt cfg s a) : BrPath cfg s a (brVerdict cfg s a) := by
  unfold brVerdict
  split_ifs
  · exact trivial
  · exact hP
  · exact trivial
  · exact hP
  · split
    · rename_i xC hx
      exact ⟨hP, hx⟩
    · exact trivial

theorem path_nf (nr : NoRung) : BrPath cfg s a (brNF cfg s a nr) := by
  unfold brNF
  split_ifs <;> exact trivial

theorem path_route : BrPath cfg s a (brRoute cfg s a) := by
  unfold brRoute
  split_ifs
  · split
    · exact path_nf _
    · split_ifs
      · exact path_nf _
      · exact trivial
  · exact trivial

theorem path_fail : BrPath cfg s a (brFail cfg s a) := by
  unfold brFail
  split_ifs with hcs hF
  · exact trivial
  · exact ⟨hF, (Option.some_get _).symm⟩
  · exact path_route

theorem path_lad : BrPath cfg s a (brLad cfg s a) := by
  unfold brLad
  split_ifs <;> exact trivial

theorem path_opt (hP : Popt0 cfg s a) : BrPath cfg s a (brOpt cfg s a) := by
  unfold brOpt
  split_ifs with hz
  · exact trivial
  · exact path_verdict ⟨hP, hz⟩

theorem path_past (hP : Pqp cfg (preludeState cfg s a) a) (hE : PastElastic a) :
    BrPath cfg s a (brPast cfg s a) := by
  unfold brPast
  split_ifs with hst
  · exact path_opt ⟨hP, hE, hst⟩
  · exact path_fail

theorem path_qp (hP : Pqp cfg (preludeState cfg s a) a) : BrPath cfg s a (brQp cfg s a) := by
  unfold brQp
  split_ifs with heg hs3 hu
  · exact trivial
  · exact path_past hP (Or.inr ⟨by simpa using hs3, hu⟩)
  · exact path_lad
  · exact path_past hP (Or.inl (by simpa using heg))

theorem path_sub : BrPath cfg s a (brSub cfg s a) := by
  unfold brSub
  split
  · exact trivial
  · split
    · rename_i r hr
      split_ifs
      · exact hr
      · exact trivial
    · exact trivial

/-- **The cascade's path facts** at the leaf it selects (S:8965-11909). MODEL statement. -/
theorem branch_path : BrPath cfg s a (branch cfg a s) := by
  unfold branch
  split_ifs with hkf hT hst hqf hs1 hs2
  · exact trivial
  · exact trivial
  · exact trivial
  · exact trivial
  · exact path_qp ⟨⟨hkf, hT⟩, hqf, by simpa using hs1, by simpa using hs2⟩
  · exact path_sub
  · split
    · rename_i r hr
      split_ifs
      · exact hr
      · exact trivial
    · exact trivial

/-! ## 7. The routed steps land in the box -/

/-- The optimal branch's routed answer has a step in the exact step box: QP-15 gives the step,
QP-3 (the dispatch answer) or EL-5 (E3's projected answer) puts it in the box. -/
theorem qsE_step (hq : QpBox B O) (hok : AnsOk cfg O s a) (hP : Popt0 cfg s a) :
    ∃ v, (qsE a).p = some v ∧ InStep B a.qctx 0 v := by
  obtain ⟨h3, h5, -, h15⟩ := hq
  obtain ⟨hPqp, hE, hst⟩ := hP
  obtain ⟨-, hqp, hlad, -⟩ := hok
  have hctx : (qpIn (preDispS cfg s a)).ctx = a.qctx := buildState_qp _
  unfold qsE at hst ⊢
  split_ifs at hst ⊢ with h
  · have hs3 : a.s3 = false := by
      rcases hE with h' | h'
      · simp [h'] at h
      · exact h'.1
    have hl := hlad ⟨hPqp, h.1, hs3⟩
    obtain ⟨v, hv⟩ := Option.isSome_iff_exists.mp (h15.2 _ _ _ hl h.2)
    refine ⟨v, hv, ?_⟩
    rw [← hctx]
    exact h5 _ _ _ _ hl h.2 hv
  · have hl := hqp hPqp
    obtain ⟨v, hv⟩ := Option.isSome_iff_exists.mp (h15.1 _ _ hl hst)
    refine ⟨v, hv, ?_⟩
    rw [← hctx]
    exact h3 _ _ _ hl hst hv

/-- **The trial point of the verdict branch is in the exact box**, whatever the pre-state: the
routed step (QP-3/EL-5 with QP-15), the SOC step (SOC-6), or the slack reset (BX-5 on the routed
step's base point). MODEL statement conditional on `QpBox` and `BoxConform`; FP-6. -/
theorem xT_inBox (hq : QpBox B O) (hok : AnsOk cfg O s a) (hbc : BoxConform B cfg s a)
    (hP : Popt cfg s a) {xC : Vec σ.n} (hx : (vOut cfg s a).xT = some xC) : InBoxε B 0 xC := by
  obtain ⟨v, hv, hstep⟩ := qsE_step hq hok hP.1
  have hland : InBoxε B 0 ((dispS cfg s a).x + v) := step_lands hbc.build hstep
  rw [vOut, pipe_xT] at hx
  split_ifs at hx with hA hS
  · cases hx
    exact hbc.sr v hv hland
  · obtain ⟨⟨hG, hst, -⟩, -⟩ := hS
    cases hp : a.socA.p with
    | none =>
      rw [hp] at hx
      cases hx
    | some w =>
      rw [hp, Option.map_some] at hx
      cases hx
      have hsoc := hok.2.2.2.2.2 ⟨hP, hG⟩
      have hw := hq.2.2.1 _ _ _ hsoc hst hp
      have hctx : (qpIn (dispS cfg s a)).ctx = a.qctx := buildState_qp _
      rw [hctx] at hw
      exact step_lands hbc.build hw
  · rw [hv, Option.map_some] at hx
    cases hx
    exact hland

/-- **The failure step lands in the `feasTol` box**, whatever the pre-state: `retryable` gives
the recorded `inBoxTol` (BX-2), the step box gives the rest (BX-1). FP-6. -/
theorem f1_inBoxTol (hbc : BoxConform B cfg s a) (hF : F1g cfg s a) {v : Vec σ.n}
    (hp : a.qs.p = some v) : InBoxε B cfg.feasTol ((dispS cfg s a).x + v) :=
  step_lands hbc.build (hbc.inBoxTol hF.1.1.2.2.2.2.1.2.2 v hp)

/-- E2's candidate is a clamp (S:11154-11163). -/
theorem candE_clamp {y : Vec σ.n} (h : candE cfg s a = some y) : ∃ z, y = σ.clamp z := by
  unfold candE at h
  split_ifs at h
  cases hp : a.lad.pE with
  | none =>
    rw [hp] at h
    cases h
  | some v =>
    rw [hp, Option.bind_some] at h
    split_ifs at h
    cases h
    exact ⟨_, rfl⟩

/-! ## 8. The restoration shell lands in the box -/

/-- `restoStep_admitted` with the continuation's guard kept: `o₂` is read only when `o₁.r3`. -/
theorem restoStep_cases {q : DState σ} {o₁ o₂ : SubOut σ} (h₁ : ¬ RefuseEntry cfg q false)
    (h₂ : ¬ RefuseBudget cfg q) :
    ∃ q' o x, (q' = admitState q false o₁ ∧ o = o₁ ∨
               q' = admitState (admitState q false o₁) true o₂ ∧ o = o₂ ∧ o₁.r3 = true) ∧
      ((ResumeGate cfg q.ev.h o ∧ o.xr = some x ∧
          restoStep cfg q o₁ o₂ = .resumed (resumeState cfg q' o x)) ∨
        restoStep cfg q o₁ o₂ = .exited (exitState q' o)) := by
  unfold restoStep
  rw [ite_eq_right h₁, ite_eq_right h₂]
  cases hx₁ : o₁.xr with
  | none =>
    exact ⟨_, o₁, q.x, Or.inl ⟨rfl, rfl⟩, Or.inr rfl⟩
  | some x₁ =>
    dsimp only
    by_cases h3 : o₁.kktFin = true ∧ o₁.r3 = true
    · rw [ite_eq_left h3]
      cases hx₂ : o₂.xr with
      | none => exact ⟨_, o₂, q.x, Or.inr ⟨rfl, rfl, h3.2⟩, Or.inr rfl⟩
      | some x₂ =>
        dsimp only
        by_cases hg : ResumeGate cfg q.ev.h o₂
        · rw [ite_eq_left hg]
          exact ⟨_, o₂, x₂, Or.inr ⟨rfl, rfl, h3.2⟩, Or.inl ⟨hg, hx₂, rfl⟩⟩
        · rw [ite_eq_right hg]
          exact ⟨_, o₂, x₂, Or.inr ⟨rfl, rfl, h3.2⟩, Or.inr rfl⟩
    · rw [ite_eq_right h3]
      by_cases hg : ResumeGate cfg q.ev.h o₁
      · rw [ite_eq_left hg]
        exact ⟨_, o₁, x₁, Or.inl ⟨rfl, rfl⟩, Or.inl ⟨hg, hx₁, rfl⟩⟩
      · rw [ite_eq_right hg]
        exact ⟨_, o₁, x₁, Or.inl ⟨rfl, rfl⟩, Or.inr rfl⟩

/-- An exit keeps the requester's point, or installs a non-stopped sub-solve's point (RS-10/11/15,
S:8487-8515, 8654-8902). -/
theorem exitState_x (q : DState σ) (o : SubOut σ) :
    (exitState q o).x = q.x ∨ ∃ xr, o.xr = some xr ∧ o.stopped = false ∧ (exitState q o).x = xr := by
  unfold exitState
  dsimp only
  split
  · rename_i xr hxr
    split_ifs
    all_goals first
      | exact Or.inl rfl
      | (rename_i h; exact Or.inr ⟨xr, hxr, h.2.1, rfl⟩)
  · split_ifs <;> exact Or.inl rfl

/-- **The restoration shell keeps the invariant** (RS-8 on a resume, RS-10/11/15 on an exit, RS-1
and RS-2 on a refusal), from an ε-boxed requester and candidate. Either RS-19 holds, or the
requester is a sub-driver, whose every request is refused (RS-1). -/
theorem restoStep_box {ε : ℝ} {q : DState σ} {cand : Option (Vec σ.n)} {ra : RestoAns σ}
    (hr : RS_19 B ε O ∨ cfg.role = .sub) (hq : BoxInv B ε q)
    (hc : ∀ y, cand = some y → InBoxε B ε y) (hok : RestoOk cfg O q cand ra) :
    (∀ s', restoStep cfg q ra.sub1 ra.sub2 = .resumed s' → BoxInv B ε s') ∧
      InBoxε B ε (restoStep cfg q ra.sub1 ra.sub2).st.x := by
  by_cases hrf : RefuseEntry cfg q false ∨ RefuseBudget cfg q
  · rw [restoStep_refuse hrf]
    exact ⟨fun s' h => (by cases h), hq.1⟩
  · rw [not_or] at hrf
    have h19 : RS_19 B ε O := hr.resolve_right (fun hs => hrf.1 ⟨rfl, Or.inl hs⟩)
    obtain ⟨q', o, x, hq', he⟩ := restoStep_cases (o₁ := ra.sub1) (o₂ := ra.sub2) hrf.1 hrf.2
    have hsub : ∃ i, O.sub i o ∧ i.x = q.x ∧ (∀ c, i.cand = some c → InBoxε B ε c) := by
      rcases hq' with ⟨-, rfl⟩ | ⟨-, rfl, h3⟩
      · exact ⟨_, hok.1 ⟨hrf.1, hrf.2⟩, rfl, hc⟩
      · exact ⟨_, hok.2 h3, rfl, fun c h => by cases h⟩
    obtain ⟨i, hi, hix, hic⟩ := hsub
    have hbox : ∀ xr, o.stopped = false → o.xr = some xr → InBoxε B ε xr :=
      fun xr hst hxr => h19 i o xr hi hst hxr (hix ▸ hq.1) hic
    have hq'x : q'.x = q.x ∧ q'.rollback = q.rollback := by
      rcases hq' with ⟨rfl, -⟩ | ⟨rfl, -⟩ <;> exact ⟨rfl, rfl⟩
    rcases he with ⟨hg, hxr, he⟩ | he <;> rw [he]
    · refine ⟨fun s' h => ?_, hbox x hg.2.2.1 hxr⟩
      cases h
      exact ⟨hbox x hg.2.2.1 hxr, ⟨fun r h => hq.2.1 r (hq'x.2 ▸ h), fun w h => by cases h⟩⟩
    · refine ⟨fun s' h => (by cases h), ?_⟩
      show InBoxε B ε (exitState q' o).x
      rcases exitState_x q' o with h | ⟨xr, hxr, hst, h⟩
      · rw [h, hq'x.1]
        exact hq.1
      · rw [h]
        exact hbox xr hst hxr

/-! ## 9. One major -/

/-- A continuing state: the invariant, except that a failure-step commit's point is in the
`feasTol` box (with the failure step on). -/
def ContBox (B : BoxSig σ) (ε : ℝ) (cfg : Cfg) (c : Leaf) (s' : DState σ) : Prop :=
  (InBoxε B ε s'.x ∨
      (∃ v, c = .failureStep v .commit) ∧ cfg.qpFailureStep = true ∧ InBoxε B cfg.feasTol s'.x) ∧
    (∀ r, s'.rollback = some r → InBoxε B ε r.x) ∧ (∀ w, s'.fs = some w → InBoxε B ε w.bx)

/-- What one major's outcome satisfies: `ContBox` on a continuing state, the ε-box on a terminal
state's point. -/
def OutBox (B : BoxSig σ) (ε : ℝ) (cfg : Cfg) (c : Leaf) : Outcome σ → Prop
  | .cont s' => ContBox B ε cfg c s'
  | .term _ s' => InBoxε B ε s'.x

theorem contBox_of {ε : ℝ} {c : Leaf} {s' : DState σ} (h : BoxInv B ε s') :
    ContBox B ε cfg c s' :=
  ⟨Or.inl h.1, ⟨h.2.1, h.2.2⟩⟩

theorem takeRung_box (r : Rung) (q : QpOut σ) (e : Option σ.Eqb) (X : DState σ) :
    (takeRung cfg r q e X).x = X.x ∧ (takeRung cfg r q e X).fs = X.fs ∧
      (takeRung cfg r q e X).rollback = X.rollback := by
  unfold takeRung; dsimp only; cases r <;> cases e <;> exact ⟨rfl, rfl, rfl⟩

/-- A requester's outcome (RS-16) from the shell's result. -/
theorem resto_out {ε : ℝ} {q : DState σ} {cand : Option (Vec σ.n)} {ra : RestoAns σ}
    (hr : RS_19 B ε O ∨ cfg.role = .sub) (hq : BoxInv B ε q)
    (hc : ∀ y, cand = some y → InBoxε B ε y) (hok : RestoOk cfg O q cand ra) (c : Leaf)
    (arm : FinishArm) :
    OutBox B ε cfg c (restoOutcome a arm (restoStep cfg q ra.sub1 ra.sub2)) := by
  obtain ⟨h1, h2⟩ := restoStep_box hr hq hc hok
  cases hres : restoStep cfg q ra.sub1 ra.sub2 with
  | refused s' =>
    rw [hres] at h2
    exact h2
  | resumed s' =>
    exact contBox_of (h1 s' hres)
  | exited s' =>
    rw [hres] at h2
    exact h2

/-- **One major, every leaf** (the 26 constructors through the cascade, S:8965-11909 and the
caller arm S:12069-12226): from an ε-boxed state, a box-conforming major lands in `OutBox`.
`ε ≥ 0`, `ClampSpec` (B2, E2), `QpBox` (the routed, SOC and slack-reset trial points and the
X2/X3 candidates), RS-19 or the sub-driver role (the restoration answers). MODEL statement,
conditional on those rows; FP-6 and the model's gaps (module docstring). -/
theorem runMajor_box {ε : ℝ} {ra : RestoAns σ} (hε : 0 ≤ ε) (hcl : ClampSpec B)
    (hq : QpBox B O) (hr : RS_19 B ε O ∨ cfg.role = .sub) (hs : BoxInv B ε s)
    (hok : AnsOk cfg O s a) (hra : RestoAnsOk cfg O s a ra) (hbc : BoxConform B cfg s a)
    {c : Leaf} {o : Outcome σ} (hrun : runMajor cfg a ra s = (c, o)) : OutBox B ε cfg c o := by
  have hP := prelude_box (cfg := cfg) (a := a) hs
  have hB := build_inv hε hcl hbc hs
  have hD : BoxInv B ε (dispS cfg s a) := boxInv_of hB rfl rfl (Or.inr rfl)
  have hpath := branch_path (cfg := cfg) (s := s) (a := a)
  unfold runMajor at hrun
  generalize hbr : branch cfg a s = br at hrun hpath
  cases br <;> simp only [finish, Prod.mk.injEq] at hrun <;> obtain ⟨rfl, rfl⟩ := hrun
  case n1 r =>
    simp only [OutBox, ContBox, contState, rollbackState]
    exact ⟨Or.inl (hs.2.1 r hpath), fun _ h => (by cases h), hs.2.2⟩
  case t1 => simp only [OutBox, contState]; exact hs.1
  case t3 => simp only [OutBox, contState]; exact hP.1
  case t24 => simp only [OutBox, contState]; exact hP.1
  case t5 => simp only [OutBox, contState]; exact hB.1
  case n2 r =>
    simp only [OutBox, ContBox, contState, rollbackState]
    exact ⟨Or.inl (hB.2.1 r hpath), fun _ h => (by cases h), hB.2.2⟩
  case t6 => simp only [OutBox, contState]; exact hB.1
  case t7b => simp only [OutBox, contState, qpState]; exact hB.1
  case t7d => simp only [OutBox, contState]; exact hD.1
  case t7l => simp only [OutBox, contState]; exact hD.1
  case e1 r =>
    obtain ⟨h1, h2, h3⟩ := takeRung_box (cfg := cfg) r a.qs a.eqbRung
      { dispS cfg s a with qpFail := (dispS cfg s a).qpFail + 1, rej := (dispS cfg s a).rej + 1,
                           counted := (dispS cfg s a).counted + 1 }
    simp only [OutBox, ContBox, contState, h1, h2, h3]
    exact ⟨Or.inl hD.1, hD.2.1, hD.2.2⟩
  case t8 => simp only [OutBox, contState]; exact hD.1
  case e2 =>
    refine resto_out (q := dispS cfg s a) hr hD (fun y hy => ?_)
      (hra (dispS cfg s a) (candE cfg s a) (by simp only [restoReq, hbr])) _ _
    obtain ⟨z, rfl⟩ := candE_clamp hy
    exact inBoxε_mono hε (hcl z)
  case t9 => simp only [OutBox, contState]; exact hD.1
  case f1 v =>
    obtain ⟨hF, hp⟩ := hpath
    by_cases hC : C0 (dispS cfg s a) a
    · simp only [hC, ↓reduceIte]
      simp only [OutBox, stoppedState]
      exact hD.1
    · simp only [hC, ↓reduceIte, reduceCtorEq]
      simp only [OutBox, ContBox, commitState, Option.some.injEq]
      refine ⟨Or.inr ⟨⟨_, rfl⟩, hF.1.1.1, f1_inBoxTol hbc hF hp⟩, fun r h => ?_, hD.2.2⟩
      rw [← h]
      exact hD.1
  case t10 => simp only [OutBox, contState, routedState]; exact hD.1
  case t11 => simp only [OutBox, contState, routedState]; exact hD.1
  case f3 =>
    have hq' : BoxInv B ε (routedState cfg s a) := by
      simp only [BoxInv, routedState]; exact hD
    exact resto_out (q := routedState cfg s a) hr hq' (fun y hy => by cases hy)
      (hra (routedState cfg s a) none (by simp only [restoReq, hbr])) _ _
  case f2 r =>
    obtain ⟨h1, h2, h3⟩ := takeRung_box (cfg := cfg) r a.qs a.eqbRung (routedState cfg s a)
    simp only [OutBox, ContBox, contState, h1, h2, h3]
    simp only [routedState]
    exact ⟨Or.inl hD.1, hD.2.1, hD.2.2⟩
  case t12 => simp only [OutBox, contState, failState]; exact hD.1
  case z0 =>
    simp only [OutBox, ContBox, contState, optS, optState]
    exact ⟨Or.inl hD.1, hD.2.1, hD.2.2⟩
  case x1 =>
    simp only [OutBox, ContBox, contState, shrinkState, rejS, optS, optState]
    exact ⟨Or.inl hD.1, hD.2.1, hD.2.2⟩
  case t13 => simp only [OutBox, contState, rejS, optS, optState]; exact hD.1
  case x2 =>
    have hq' : BoxInv B ε (rejS cfg s a) := by
      simp only [BoxInv, rejS, optS, optState]; exact hD
    exact resto_out (q := rejS cfg s a) hr hq'
      (fun y hy => inBoxε_mono hε (xT_inBox hq hok hbc hpath hy))
      (hra (rejS cfg s a) (vOut cfg s a).xT (by simp only [restoReq, hbr])) _ _
  case x3 =>
    have hq' : BoxInv B ε (x3State cfg s a) := by
      simp only [BoxInv, x3State, optS, optState]; exact hD
    refine resto_out (q := x3State cfg s a) hr hq' (fun y hy => ?_)
      (hra (x3State cfg s a) (if whyOf cfg s a = .zeroElastic then none else (vOut cfg s a).xT)
        (by simp only [restoReq, hbr])) _ _
    split_ifs at hy
    exact inBoxε_mono hε (xT_inBox hq hok hbc hpath hy)
  case acc xC =>
    obtain ⟨hPv, hx⟩ := hpath
    by_cases hC : C0 (optS cfg s a) a
    · simp only [hC, ↓reduceIte]
      simp only [OutBox, stoppedState, optS, optState]
      exact hD.1
    · simp only [hC, ↓reduceIte, reduceCtorEq]
      simp only [OutBox, ContBox, commitState, optS, optState, Option.some.injEq]
      refine ⟨Or.inl (inBoxε_mono hε (xT_inBox hq hok hbc hPv hx)), fun r h => ?_, hD.2.2⟩
      rw [← h]
      exact hD.1
  case junk => simp only [OutBox, contState]; exact hs.1

/-! ## 10. The commit sites -/

/-- **The accept commits land in the exact box** (A1-A6, `ACCEPT/<k>·COMMIT`, S:12074 → commit
S:12292-12400), from ANY pre-state: the step box is `box − x` (BX-1). A1/A2/A4/A5 read the routed
answer (QP-3, or EL-5 for E3's projection), A3 the SOC answer (SOC-6), A6 the slack reset (BX-5 on
the routed step's base point, which QP-15 supplies). QP-15 is consumed here only. MODEL statement,
CONDITIONAL on `QpBox` and `BoxConform` (QP-3/EL-5/SOC-6 engine halves [empirical]). FP-6: exact
over ℝ; in IEEE arithmetic ulps outside, not bounded by the model. -/
theorem accept_inBox {k : AcceptKind} {s s' : DState σ} (hq : QpBox B O)
    (hb : MajorBox B cfg O (.accept k .commit) s (.cont s')) : InBoxε B 0 s'.x := by
  obtain ⟨a, ra, hok, -, hrun, hbc⟩ := hb
  have hpath := branch_path (cfg := cfg) (s := s) (a := a)
  unfold runMajor at hrun
  generalize hbr : branch cfg a s = br at hrun hpath
  cases br <;> simp only [finish, Prod.mk.injEq, reduceCtorEq, false_and] at hrun
  case acc xC =>
    obtain ⟨hl, ho⟩ := hrun
    obtain ⟨hPv, hx⟩ := hpath
    have hC : ¬ C0 (optS cfg s a) a := by
      intro hC
      simp only [hC, ↓reduceIte, Leaf.accept.injEq, reduceCtorEq, and_false] at hl
    simp only [hC, ↓reduceIte, reduceCtorEq, Outcome.cont.injEq] at ho
    subst ho
    exact xT_inBox hq hok hbc hPv hx

/-- **The failure-step commit lands in the `feasTol` box** (F1, `FAILURE_STEP/<v>·COMMIT`,
S:11408, gate S:11373-11410), from ANY pre-state: `retryable` requires `inBoxTol` (BX-2,
S:1327-1331 with `common.feasibility_tol`, S:11378). Not the exact box: `exact_box_refuted_at_F1`.
MODEL statement, conditional on `BoxConform`. Gaps: `feasTol` is absolute per coordinate (not
scaled); FP-6. -/
theorem failureStep_inBoxTol {v : Verdict} {s s' : DState σ}
    (hb : MajorBox B cfg O (.failureStep v .commit) s (.cont s')) :
    InBoxε B cfg.feasTol s'.x := by
  obtain ⟨a, ra, -, -, hrun, hbc⟩ := hb
  have hpath := branch_path (cfg := cfg) (s := s) (a := a)
  unfold runMajor at hrun
  generalize hbr : branch cfg a s = br at hrun hpath
  cases br <;> simp only [finish, Prod.mk.injEq, reduceCtorEq, false_and] at hrun
  case f1 w =>
    obtain ⟨hl, ho⟩ := hrun
    obtain ⟨hF, hp⟩ := hpath
    have hC : ¬ C0 (dispS cfg s a) a := by
      intro hC
      simp only [hC, ↓reduceIte, Leaf.failureStep.injEq, reduceCtorEq, and_false] at hl
    simp only [hC, ↓reduceIte, reduceCtorEq, Outcome.cont.injEq] at ho
    subst ho
    exact f1_inBoxTol hbc hF hp

/-- **The non-finite rollback lands in the box** (N1/N2, `ROLLBACK/<site>`, S:9579): it restores
the snapshot, which `BoxInv` covers. MODEL statement. The hypotheses `hε` and `hcl` of the
approved signature are DROPPED (2026-12-17): the proof does not use them. -/
theorem rollback_inBox {ε : ℝ} {site : RollbackSite} {s s' : DState σ} (hs : BoxInv B ε s)
    (hb : MajorBox B cfg O (.rollback site) s (.cont s')) : InBoxε B ε s'.x := by
  obtain ⟨a, ra, -, -, hrun, -⟩ := hb
  have hpath := branch_path (cfg := cfg) (s := s) (a := a)
  unfold runMajor at hrun
  generalize hbr : branch cfg a s = br at hrun hpath
  cases br <;> simp only [finish, Prod.mk.injEq, reduceCtorEq, false_and] at hrun
  case n1 r =>
    obtain ⟨-, ho⟩ := hrun
    simp only [Outcome.cont.injEq] at ho
    rw [← ho]
    exact hs.2.1 r hpath
  case n2 r =>
    obtain ⟨-, ho⟩ := hrun
    simp only [Outcome.cont.injEq] at ho
    rw [← ho]
    have hr : (preludeState cfg s a).rollback = some r := (buildState_rollback _).symm.trans hpath
    rcases preludeState_rollback (cfg := cfg) (s := s) (a := a) with h | h <;> rw [h] at hr
    · exact hs.2.1 r hr
    · cases hr

/-- **A resumed restoration lands in the ε-box** (E2/F3/X2/X3 `/RESUMED`, the resume writes
S:8596-8633): RS-19 on the sub-solve's answer, from the requester's ε-boxed point (`build_inv`)
and candidate (E2's clamp, BX-3; X2/X3's trial point, `xT_inBox`). MODEL statement, CONDITIONAL on
RS-19 (P3b), `QpBox`, `ClampSpec`, `BoxConform`; FP-6. -/
theorem resume_inBox {ε : ℝ} {c : Leaf} {s s' : DState σ} (hε : 0 ≤ ε) (hcl : ClampSpec B)
    (hq : QpBox B O) (hr : RS_19 B ε O) (hs : BoxInv B ε s)
    (hb : MajorBox B cfg O c s (.cont s')) (hres : c.resumes = true) : InBoxε B ε s'.x := by
  obtain ⟨a, ra, hok, hra, hrun, hbc⟩ := hb
  obtain ⟨h | ⟨⟨v, rfl⟩, -⟩, -⟩ := runMajor_box hε hcl hq (Or.inl hr) hs hok hra hbc hrun
  · exact h
  · cases hres

/-! ## 11. The invariant -/

/-- The one-major invariant under RS-19 or the sub-driver role. -/
theorem box_step_of {ε : ℝ} {c : Leaf} {s s' : DState σ} (hε : 0 ≤ ε) (hεt : boxTol cfg ≤ ε)
    (hcl : ClampSpec B) (hq : QpBox B O) (hr : RS_19 B ε O ∨ cfg.role = .sub)
    (hs : BoxInv B ε s) (hb : MajorBox B cfg O c s (.cont s')) : BoxInv B ε s' := by
  obtain ⟨a, ra, hok, hra, hrun, hbc⟩ := hb
  obtain ⟨hx, hr', hf⟩ := runMajor_box hε hcl hq hr hs hok hra hbc hrun
  refine ⟨?_, ⟨hr', hf⟩⟩
  rcases hx with h | ⟨-, hfs, h⟩
  · exact h
  · have : boxTol cfg = cfg.feasTol := by rw [boxTol, ite_eq_left hfs]
    exact inBoxε_mono (this ▸ hεt) h

/-- **`box_step`: every continuing major keeps the invariant** (the 26 constructors). MODEL
statement, CONDITIONAL SCHEMA (PROCESS rule 3) on `QpBox` (QP-3/EL-5/SOC-6 engine halves
[empirical]), RS-19 (P3b), `ClampSpec` and `BoxConform` ([R]). `boxTol cfg ≤ ε` absorbs the
failure step. Gaps: FP-6 (exact over ℝ only), `feasTol` absolute, the effective box. -/
theorem box_step {ε : ℝ} {c : Leaf} {s s' : DState σ} (hε : 0 ≤ ε) (hεt : boxTol cfg ≤ ε)
    (hcl : ClampSpec B) (hq : QpBox B O) (hr : RS_19 B ε O) (hs : BoxInv B ε s)
    (hb : MajorBox B cfg O c s (.cont s')) : BoxInv B ε s' :=
  box_step_of hε hεt hcl hq (Or.inl hr) hs hb

/-- The terminal form under RS-19 or the sub-driver role. -/
theorem box_term_of {ε : ℝ} {c : Leaf} {arm : FinishArm} {s s' : DState σ} (hε : 0 ≤ ε)
    (hcl : ClampSpec B) (hq : QpBox B O) (hr : RS_19 B ε O ∨ cfg.role = .sub)
    (hs : BoxInv B ε s) (hb : MajorBox B cfg O c s (.term arm s')) : InBoxε B ε s'.x := by
  obtain ⟨a, ra, hok, hra, hrun, hbc⟩ := hb
  exact runMajor_box hε hcl hq hr hs hok hra hbc hrun

/-- **`box_term`: a terminal state's point is in the ε-box**, including the kept restoration exit
(RS-19) and the stopped C0 state. It is the state the arm reads, not the solve's returned point
(notes §1.7). MODEL statement, conditional schema as `box_step`. The hypothesis `hεt` of the
approved signature is DROPPED (2026-12-17): no terminal leaf commits a failure step (F1's stopped
arm keeps `x`, S:12255-12286). -/
theorem box_term {ε : ℝ} {c : Leaf} {arm : FinishArm} {s s' : DState σ} (hε : 0 ≤ ε)
    (hcl : ClampSpec B) (hq : QpBox B O) (hr : RS_19 B ε O) (hs : BoxInv B ε s)
    (hb : MajorBox B cfg O c s (.term arm s')) : InBoxε B ε s'.x :=
  box_term_of hε hcl hq (Or.inl hr) hs hb

/-- Reachability under RS-19 or the sub-driver role. -/
theorem box_reach_of {ε : ℝ} {s₀ s : DState σ} (hε : 0 ≤ ε) (hεt : boxTol cfg ≤ ε)
    (hcl : ClampSpec B) (hq : QpBox B O) (hr : RS_19 B ε O ∨ cfg.role = .sub)
    (h0 : Init cfg s₀) (hx : InBoxε B ε s₀.x) (hreach : ReachBox B cfg O s₀ s) :
    BoxInv B ε s := by
  induction hreach with
  | refl => exact box_init h0 hx
  | tail _ hst ih =>
    obtain ⟨c, hc⟩ := hst
    exact box_step_of hε hεt hcl hq hr ih hc

/-- **`box_reach`: the invariant along every run of box-conforming majors** from a start in the
ε-box. Discharges `SqpBoxInvariance.box_run_invariant`'s `hpres` with `inBox := BoxInv B ε` and
`sites := StepBox B cfg O`; its `h0` stays the hypothesis `hx` (B5). MODEL statement, conditional
schema as `box_step`. -/
theorem box_reach {ε : ℝ} {s₀ s : DState σ} (hε : 0 ≤ ε) (hεt : boxTol cfg ≤ ε)
    (hcl : ClampSpec B) (hq : QpBox B O) (hr : RS_19 B ε O) (h0 : Init cfg s₀)
    (hx : InBoxε B ε s₀.x) (hreach : ReachBox B cfg O s₀ s) : BoxInv B ε s :=
  box_reach_of hε hεt hcl hq (Or.inl hr) h0 hx hreach

/-- `box_reach` at `ε = boxTol cfg`: the exact box with the failure step off, the `feasTol` box
with it on. -/
theorem box_reach_boxTol {s₀ s : DState σ} (hft : 0 ≤ cfg.feasTol) (hcl : ClampSpec B)
    (hq : QpBox B O) (hr : RS_19 B (boxTol cfg) O) (h0 : Init cfg s₀)
    (hx : InBoxε B (boxTol cfg) s₀.x) (hreach : ReachBox B cfg O s₀ s) :
    BoxInv B (boxTol cfg) s :=
  box_reach (boxTol_nonneg hft) le_rfl hcl hq hr h0 hx hreach

/-- **`box_run_invariant` in prefix form**: along a prefix of `N` continuing box-conforming
majors, every state keeps the invariant. The `∀ k` form over an infinite continuing run is vacuous
in this model (`isLeafRun_impossible`), so it is not restated. Conditional schema as `box_step`. -/
theorem box_run_prefix {ε : ℝ} (hε : 0 ≤ ε) (hεt : boxTol cfg ≤ ε) (hcl : ClampSpec B)
    (hq : QpBox B O) (hr : RS_19 B ε O) (seq : ℕ → DState σ) (N : ℕ)
    (hstep : ∀ k < N, StepBox B cfg O (seq k) (seq (k + 1))) (h0 : BoxInv B ε (seq 0)) :
    ∀ k ≤ N, BoxInv B ε (seq k) := by
  intro k hk
  induction k with
  | zero => exact h0
  | succ n ih =>
    obtain ⟨c, hc⟩ := hstep n (by omega)
    exact box_step hε hεt hcl hq hr (ih (by omega)) hc

/-! ## 12. The measure identity in ε-form -/

/-- One coordinate's violation is at most `ε` on the ε-box. -/
theorem boxViol1_le_of_inBox {l u x ε : ℝ} (hlu : l ≤ u) (hε : 0 ≤ ε)
    (h : l - ε ≤ x ∧ x ≤ u + ε) : boxViol1 l u x ≤ ε := by
  unfold boxViol1
  rcases le_total l x with hl | hl
  · rw [max_eq_left (by linarith)]
    rcases le_total x u with hu | hu
    · rw [max_eq_left (by linarith)]; linarith
    · rw [max_eq_right (by linarith)]; linarith
  · rw [max_eq_right (by linarith), max_eq_left (by linarith)]
    linarith

/-- **SF-5 in ε-form along runs**: with a finite box, `h ≤ hFull ≤ h + n·ε` at every reachable
state, `hFull = h + Σ boxViol1` (`SqpBoxInvariance.h_eq_full_on_box` is the exact case, `ε = 0`,
reached with `qpFailureStep = false`). MODEL statement, conditional schema as `box_step`.
Gaps: FP-9 (`h` is an FP sum; the identity is over ℝ), FP-6. -/
theorem hFull_le_reach {ε : ℝ} {s₀ s : DState σ} (hε : 0 ≤ ε) (hεt : boxTol cfg ≤ ε)
    (hcl : ClampSpec B) (hq : QpBox B O) (hr : RS_19 B ε O) (h0 : Init cfg s₀)
    (hx : InBoxε B ε s₀.x) (hreach : ReachBox B cfg O s₀ s) (l u : Fin σ.n → ℝ)
    (hl : ∀ j, B.lb j = (l j : EReal)) (hu : ∀ j, B.ub j = (u j : EReal)) (h : ℝ) :
    h ≤ h + ∑ j, boxViol1 (l j) (u j) (s.x j) ∧
      h + ∑ j, boxViol1 (l j) (u j) (s.x j) ≤ h + σ.n * ε := by
  have hin := (box_reach hε hεt hcl hq hr h0 hx hreach).1
  have hnn : ∀ j, 0 ≤ boxViol1 (l j) (u j) (s.x j) := fun j =>
    add_nonneg (le_max_left _ _) (le_max_left _ _)
  have hle : ∀ j, boxViol1 (l j) (u j) (s.x j) ≤ ε := by
    intro j
    have hlu : l j ≤ u j := by
      have := B.hlu j
      rw [hl, hu] at this
      exact EReal.coe_le_coe_iff.mp this
    obtain ⟨h1, h2⟩ := hin j
    rw [hl, ← EReal.coe_sub] at h1
    rw [hu, ← EReal.coe_add] at h2
    exact boxViol1_le_of_inBox hlu hε ⟨EReal.coe_le_coe_iff.mp h1, EReal.coe_le_coe_iff.mp h2⟩
  refine ⟨le_add_of_nonneg_right (Finset.sum_nonneg fun j _ => hnn j), ?_⟩
  have hs : ∑ j, boxViol1 (l j) (u j) (s.x j) ≤ ∑ _j : Fin σ.n, ε :=
    Finset.sum_le_sum fun j _ => hle j
  rw [Finset.sum_const, Finset.card_univ, Fintype.card_fin, nsmul_eq_mul] at hs
  linarith

end Lemmas

end

end SqpDriver

end GlobalizationProofs
