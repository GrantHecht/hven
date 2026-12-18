import GlobalizationProofs.SqpDriverBox
import GlobalizationProofs.SqpDriverRadiusBook

/-!
# The SQP driver transition model, P3b: the depth-1 restoration recursion (pin 907091f84)

Status: **P3b. PROVED 2026-12-17; UNREVIEWED** (PROCESS rule 2). The statements were approved to
prove on 2026-12-17 (`proofs/lean/notes/sqp-driver-p3p5-statements.md` §1.4); each is proved as
written, apart from the dropped hypothesis listed below. Code pin `907091f84` (SQP and QP code
byte-identical to `69dd2182c`); scope: both experimental radius keys off. Abbreviations as in
`proofs/lean/contracts/README.md` (S, SER).

`Sub := Major(role = sub)`: the restoration sub-solve oracle is replaced by runs of the model
itself (design "phase 3"), under two named hypotheses.

* `subRunCfg` refines `subCfg` with what the sub-solve also fixes: no warm start
  (`sub.solve(wrapper, wrapper.start_point(), budget)`, S:8122) and its own budget (S:7675).
* **Depth 1 is by construction.** A sub-driver refuses every restoration request (RS-1 with
  `allow_restoration_ = false`, S:3317-3323, RS-14), so its majors never resume
  (`sub_no_resume`) and its box invariant needs no RS-19 (`sub_box_reach`): the recursion never
  reads the sub-driver's own `Sub` oracle.
* `Returned` (RS-21): the point a sub-solve returns is the final state's `x`, a terminal state's
  `x`, or the best snapshot taken after the watchdog (`finish` S:13108 with its callers S:12208,
  12277, 12578; the snapshot S:9949). [R] for the three sites read; **[I]** that no other `finish`
  caller passes another point.
* `Wrap` (RS-20 [R]): the wrapper's map `original_x = y.head(nx)` (SER:430-432) and its start
  (SER:345-432). **`WrapBox` is RS-20's [I] half, a NAMED hypothesis**: the parent's iterate and
  the wrapper's x-block share coordinates and effective box (the sub-solve reads its box under the
  parent bridge's threshold, S:7593; the column-scaling identity is not traced).
* `SubChain`: the first solve (S:8122), the regularized restart (S:8152-8178) and the escape
  restarts (S:8434-8442), the escape point given by the probe relation `Esc` (SO-3 in ε-form).
* **`SubRefines` is [empirical]**, a code-structure hypothesis: every non-stopped `Sub` answer
  with a point ends a sub-solve chain entered at the requester's point or its candidate. It is
  checked by the registered test item P3-SUB (`contracts/LINUX-WORKLIST.md`), not proved.

`rs19_of_subRefines` discharges RS-19 from `WrapBox`, SO-3 and `SubRefines`, and
`box_reach_depth1` is P3a's invariant with RS-19 so discharged: a **CONDITIONAL SCHEMA**
(PROCESS rule 3) on those three hypotheses and P3a's rows, never "proved for the solver".

**Dropped hypothesis** (dated 2026-12-17): `returned_inBox` drops `hεt` (no terminal leaf commits a
failure step, as for `box_term`).

## Tolerance gaps (PROCESS rule 7)

FP-6 (the box exactness gap: the ℝ model is exact, `fl(x + v)` may sit ulps outside, not bounded
by the model); SO-3's ε-form is over ℝ (`x + t·d` rounds, FP-6 again); `feasTol` absolute per
coordinate; the effective box (AES:28-30); ℝ width (FP-11), ℝ `h` (FP-9), NaN fails every
comparison (FP-15); `FunnelStrategy` only; production build only. The column-scaling identity is
`WrapBox`, not a gap of the arithmetic.
-/

namespace GlobalizationProofs

namespace SqpDriver

noncomputable section

open Classical

variable {σ : Sig}

/-! ## 1. The sub-driver configuration and depth 1 -/

/-- SO-3 (re-pin, ε-form; stronger than the sheet): the escape point of an ε-boxed point is in
the ε-box. [R] over ℝ by a coordinate check of SO2C:538-548, 698-744, 751-753, 769 (`t_box > 0`
required; the clamp branch SO2C:730 is exact). ASSERT @ S:8333 on the ε-box. -/
def SO_3 (B : BoxSig σ) (ε : ℝ) (Esc : Vec σ.n → Vec σ.n → Prop) : Prop :=
  ∀ x xe, Esc x xe → InBoxε B ε x → InBoxε B ε xe

/-- The sub-driver's configuration as the sub-solve runs it: `subCfg` (RS-17, the radius), no warm
start (S:8122) and the sub-solve's own budget (S:7675). -/
def subRunCfg (cfg : Cfg) (Δ : Radius) (sp : Bool) (budget : ℕ) : Cfg :=
  { subCfg cfg Δ sp with warmIngest := false, warmWidth := none, maxIter := budget }

/-- The sub-run configuration is valid, a sub-driver, inherits `Δmin` and the box tolerance
(`subCfg` changes neither `feasTol` nor `qpFailureStep`). -/
theorem subRunCfg_fields {cfg : Cfg} (hv : cfg.Valid) (Δ : Radius) (sp : Bool) (b : ℕ) :
    (subRunCfg cfg Δ sp b).Valid ∧ (subRunCfg cfg Δ sp b).role = .sub ∧
      (subRunCfg cfg Δ sp b).Δmin = cfg.Δmin ∧
      boxTol (subRunCfg cfg Δ sp b) = boxTol cfg := by
  obtain ⟨hv', hm⟩ := subCfg_valid hv Δ sp
  exact ⟨hv', rfl, hm, rfl⟩

/-- A sub-driver's restoration request is refused (RS-1: `role = sub`, `allRows = false`). -/
theorem resto_sub_refused {cfg : Cfg} {O : Oracles σ} {q : DState σ} {cand : Option (Vec σ.n)}
    {res : RestoResult σ} (hrole : cfg.role = .sub) (h : Resto cfg O q cand res) :
    res.kind = .refused := by
  obtain ⟨o₁, o₂, rfl, -, -⟩ := h
  rw [restoStep_refuse (Or.inl ⟨rfl, Or.inl hrole⟩)]
  rfl

/-- **Depth 1**: a sub-driver's major never resumes a restoration (RS-1, `allow_restoration_ =
false` on the sub-driver, S:3317-3323, RS-14), so the recursion never reads the sub-driver's own
`Sub` oracle. MODEL statement. -/
theorem sub_no_resume {cfg : Cfg} {O : Oracles σ} {c : Leaf} {s : DState σ} {r : Outcome σ}
    (hrole : cfg.role = .sub) (h : Major cfg O c s r) : c.resumes = false := by
  cases h with
  | ladderRestoration _ _ res _ _ _ _ _ _ _ hR => rw [resto_sub_refused hrole hR]; rfl
  | routedRestoration _ _ _ res _ _ _ _ _ _ hR => rw [resto_sub_refused hrole hR]; rfl
  | floorRestoration _ _ res _ _ _ _ _ hR => rw [resto_sub_refused hrole hR]; rfl
  | restoreVerdict _ _ _ res _ _ _ _ hR => rw [resto_sub_refused hrole hR]; rfl
  | _ => rfl

/-- **The base case of the recursion**: a sub-driver's run keeps the box invariant with no RS-19
hypothesis (its every restoration request is refused). MODEL statement, conditional on `QpBox`,
`ClampSpec` and `BoxConform` (P3a); FP-6. -/
theorem sub_box_reach {B : BoxSig σ} {cfg : Cfg} {O : Oracles σ} {ε : ℝ} {s₀ s : DState σ}
    (hrole : cfg.role = .sub) (hε : 0 ≤ ε) (hεt : boxTol cfg ≤ ε) (hcl : ClampSpec B)
    (hq : QpBox B O) (h0 : Init cfg s₀) (hx : InBoxε B ε s₀.x)
    (hreach : ReachBox B cfg O s₀ s) : BoxInv B ε s :=
  box_reach_of hε hεt hcl hq (Or.inr hrole) h0 hx hreach

/-! ## 2. The returned point (RS-21) -/

/-- RS-21: the point a sub-solve returns from state `s`: `s.x`, a terminal state's point, or the
best snapshot, taken from `st.x` after the watchdog (S:9949), so a post-prelude point. -/
def Returned (B : BoxSig σ) (cfg : Cfg) (O : Oracles σ) (s : DState σ) (y : Vec σ.n) : Prop :=
  y = s.x ∨ (∃ c arm s', MajorBox B cfg O c s (.term arm s') ∧ y = s'.x) ∨
    (∃ a, y = (preludeState cfg s a).x)

/-- **The returned point is in the ε-box** at a sub-driver state that keeps the invariant: the
three branches of RS-21 (the post-prelude point is `x` or the watch's best point). MODEL
statement, conditional as `sub_box_reach`. The hypothesis `hεt` of the approved signature is
DROPPED (2026-12-17): the proof does not use it. -/
theorem returned_inBox {B : BoxSig σ} {cfg : Cfg} {O : Oracles σ} {ε : ℝ} {s : DState σ}
    {y : Vec σ.n} (hrole : cfg.role = .sub) (hε : 0 ≤ ε) (hcl : ClampSpec B) (hq : QpBox B O)
    (hs : BoxInv B ε s) (hy : Returned B cfg O s y) : InBoxε B ε y := by
  rcases hy with rfl | ⟨c, arm, s', hb, rfl⟩ | ⟨a, rfl⟩
  · exact hs.1
  · exact box_term_of hε hcl hq (Or.inr hrole) hs hb
  · exact (prelude_box hs).1

/-! ## 3. The wrapper and the sub-solve chain -/

/-- RS-20 [R]: the wrapper's map to the original variables (`original_x = y.head(nx)`,
SER:430-432) and its start relation (the x-block `clamp(x_entry)` or `x_entry`, the slacks
`max(0,·)/σ ≥ 0`, SER:357-408; the sub-driver may clamp again, S:4444-4470). -/
structure Wrap {σ' : Sig} (B : BoxSig σ) (B' : BoxSig σ') where
  orig : Vec σ'.n → Vec σ.n
  start : Vec σ.n → Vec σ'.n → Prop

/-- RS-20 [I]: the column-scaling coordinate identity, a NAMED hypothesis. The parent's iterate
and the wrapper's x-block share coordinates and effective box (the sub-solve reads its box under
the parent bridge's threshold, S:7593; the identity is not traced). -/
def WrapBox {σ' : Sig} {B : BoxSig σ} {B' : BoxSig σ'} (W : Wrap B B') : Prop :=
  (∀ ε y, InBoxε B' ε y → InBoxε B ε (W.orig y)) ∧
    (∀ ε xe y, 0 ≤ ε → W.start xe y → InBoxε B ε xe → InBoxε B' ε y)

/-- One sub-solve on the wrapper: a run of conforming sub-driver majors from an initial state at
the wrapper's start, returning a point (RS-21) mapped back by `orig`. -/
def SubSolve {σ' : Sig} {B : BoxSig σ} {B' : BoxSig σ'} (W : Wrap B B') (cfg' : Cfg)
    (O' : Oracles σ') (xe xr : Vec σ.n) : Prop :=
  ∃ s₀ s y, Init cfg' s₀ ∧ W.start xe s₀.x ∧ ReachBox B' cfg' O' s₀ s ∧ Returned B' cfg' O' s y ∧
    xr = W.orig y

/-- The sub-solve's configuration and oracle rows: a sub-driver whose box tolerance is within
`ε`, with P3a's rows on the wrapper's box. -/
def SubOk {σ' : Sig} (B' : BoxSig σ') (ε : ℝ) (cfg' : Cfg) (O' : Oracles σ') : Prop :=
  cfg'.role = .sub ∧ 0 ≤ cfg'.feasTol ∧ boxTol cfg' ≤ ε ∧ QpBox B' O' ∧ ClampSpec B'

/-- The sub-solve chain of one `run_phase`: the first solve (S:8122), then regularized restarts
(S:8152-8178) and escape restarts from the probe's escape point (S:8434-8442). -/
inductive SubChain {σ' : Sig} {B : BoxSig σ} {B' : BoxSig σ'} (W : Wrap B B') (ε : ℝ)
    (Esc : Vec σ.n → Vec σ.n → Prop) : Vec σ.n → Vec σ.n → Prop
  | solve {xe xr} (cfg' : Cfg) (O' : Oracles σ') (hok : SubOk B' ε cfg' O')
      (h : SubSolve W cfg' O' xe xr) : SubChain W ε Esc xe xr
  | restart {xe x₁ xr} (h₁ : SubChain W ε Esc xe x₁) (cfg' : Cfg) (O' : Oracles σ')
      (hok : SubOk B' ε cfg' O') (h₂ : SubSolve W cfg' O' x₁ xr) : SubChain W ε Esc xe xr
  | escape {xe x₁ x₂ xr} (h₁ : SubChain W ε Esc xe x₁) (he : Esc x₁ x₂) (cfg' : Cfg)
      (O' : Oracles σ') (hok : SubOk B' ε cfg' O') (h₂ : SubSolve W cfg' O' x₂ xr) :
      SubChain W ε Esc xe xr

/-- One sub-solve from an ε-boxed point returns an ε-boxed point: `WrapBox` for the start and
the map, `sub_box_reach` for the run, `returned_inBox` for the point. -/
theorem subSolve_inBox {σ' : Sig} {B : BoxSig σ} {B' : BoxSig σ'} {W : Wrap B B'} {ε : ℝ}
    {cfg' : Cfg} {O' : Oracles σ'} {xe xr : Vec σ.n} (hε : 0 ≤ ε) (hwb : WrapBox W)
    (hok : SubOk B' ε cfg' O') (h : SubSolve W cfg' O' xe xr) (hx : InBoxε B ε xe) :
    InBoxε B ε xr := by
  obtain ⟨s₀, s, y, h0, hst, hreach, hret, rfl⟩ := h
  obtain ⟨hrole, -, hεt, hq, hcl⟩ := hok
  have hs := sub_box_reach hrole hε hεt hcl hq h0 (hwb.2 ε xe s₀.x hε hst hx) hreach
  exact hwb.1 ε y (returned_inBox hrole hε hcl hq hs hret)

/-- **The chain returns an ε-boxed point** from an ε-boxed entry: induction on the chain,
`WrapBox` for each link's start and map, `sub_box_reach` for each link, SO-3 (ε-form) for the
escapes. MODEL statement, CONDITIONAL on `WrapBox` ([I], named) and SO-3; FP-6. -/
theorem subChain_inBox {σ' : Sig} {B : BoxSig σ} {B' : BoxSig σ'} {W : Wrap B B'} {ε : ℝ}
    {Esc : Vec σ.n → Vec σ.n → Prop} {xe xr : Vec σ.n} (hε : 0 ≤ ε) (hwb : WrapBox W)
    (hso : SO_3 B ε Esc) (h : SubChain W ε Esc xe xr) (hx : InBoxε B ε xe) :
    InBoxε B ε xr := by
  induction h with
  | solve cfg' O' hok h => exact subSolve_inBox hε hwb hok h hx
  | restart _ cfg' O' hok h₂ ih => exact subSolve_inBox hε hwb hok h₂ ih
  | escape _ he cfg' O' hok h₂ ih => exact subSolve_inBox hε hwb hok h₂ (hso _ _ he ih)

/-! ## 4. The recursion as a refinement of the `Sub` oracle -/

/-- The depth-1 recursion as a refinement of the `Sub` oracle: every non-stopped answer with a
point ends a sub-solve chain entered at the requester's point or its candidate. **[empirical]**,
a code-structure hypothesis, checked by the test item P3-SUB, not proved. -/
def SubRefines {σ' : Sig} {B : BoxSig σ} {B' : BoxSig σ'} (W : Wrap B B') (ε : ℝ)
    (Esc : Vec σ.n → Vec σ.n → Prop) (O : Oracles σ) : Prop :=
  ∀ i o xr, O.sub i o → o.stopped = false → o.xr = some xr →
    ∃ xe, (xe = i.x ∨ i.cand = some xe) ∧ SubChain W ε Esc xe xr

/-- **RS-19 from the recursion**: under `WrapBox` ([I], named), SO-3 and `SubRefines`
([empirical]), the `Sub` oracle keeps the ε-box. MODEL statement, CONDITIONAL SCHEMA; FP-6. -/
theorem rs19_of_subRefines {σ' : Sig} {B : BoxSig σ} {B' : BoxSig σ'} {W : Wrap B B'} {ε : ℝ}
    {Esc : Vec σ.n → Vec σ.n → Prop} {O : Oracles σ} (hε : 0 ≤ ε) (hwb : WrapBox W)
    (hso : SO_3 B ε Esc) (h : SubRefines W ε Esc O) : RS_19 B ε O := by
  intro i o xr hsub hst hxr hix hic
  obtain ⟨xe, hxe, hc⟩ := h i o xr hsub hst hxr
  have hxe' : InBoxε B ε xe := by
    rcases hxe with rfl | hc'
    · exact hix
    · exact hic xe hc'
  exact subChain_inBox hε hwb hso hc hxe'

/-- **P3 with the depth-1 recursion**: the box invariant at `ε = boxTol cfg` along every run of
conforming majors, with RS-19 discharged by `rs19_of_subRefines`. MODEL statement, CONDITIONAL
SCHEMA (PROCESS rule 3) on `QpBox` (QP-3/EL-5/SOC-6 engine halves [empirical]), `ClampSpec` and
`BoxConform` ([R]), `WrapBox` ([I], named), SO-3 ([R] over ℝ) and `SubRefines` ([empirical],
P3-SUB). Gaps: FP-6, SO-3 over ℝ, `feasTol` absolute, the effective box. -/
theorem box_reach_depth1 {σ' : Sig} {B : BoxSig σ} {B' : BoxSig σ'} {W : Wrap B B'}
    {Esc : Vec σ.n → Vec σ.n → Prop} {cfg : Cfg} {O : Oracles σ} {s₀ s : DState σ}
    (hft : 0 ≤ cfg.feasTol) (hcl : ClampSpec B) (hq : QpBox B O) (hwb : WrapBox W)
    (hso : SO_3 B (boxTol cfg) Esc) (href : SubRefines W (boxTol cfg) Esc O)
    (h0 : Init cfg s₀) (hx : InBoxε B (boxTol cfg) s₀.x) (hreach : ReachBox B cfg O s₀ s) :
    BoxInv B (boxTol cfg) s :=
  box_reach_boxTol hft hcl hq (rs19_of_subRefines (boxTol_nonneg hft) hwb hso href) h0 hx hreach

end

end SqpDriver

end GlobalizationProofs
