import GlobalizationProofs.SqpDriverFrames
import GlobalizationProofs.SqpBoxInvariance

/-!
# The SQP driver transition model, P3a: ε-box invariance at every commit site (pin 907091f84)

Status: **P3a. PROVED 2026-12-17; REVIEWED 2026-12-17** (PROCESS rule 2). The statements were approved to
prove on 2026-12-17 (`proofs/lean/notes/sqp-driver-p3p5-statements.md` §1.3); each is proved as
written, apart from the dropped hypotheses listed below. **Review fix round, 2026-12-17**
(notes §1.12): the exact-box claim at the accept commits is withdrawn. QP-3, EL-5 and SOC-6 are
restated in the relative form the engines' certificate gives, at the engine tolerance `epsQP`,
all three in one form, at some certificate magnitude `m ≥ ‖v‖∞` (second review fix, §1.12 R1);
the headline is now "within `εQP · S` of the box at the accept commits, within `feasTol` at the
failure step", and the exact box holds only under the named hypothesis `EngineExactBox`.

Code pin **`907091f84`** (the v0.2.1 release candidate). Its SQP and QP code is byte-identical to
`69dd2182c`, the pin the statements were drafted at (`git diff 69dd2182c 907091f84` touches only
interior-point files and one QP test), so every anchor here reads the same at both. The P1/P2
model is pinned at `ef0cc6796`; at shipped defaults (both experimental radius keys off) its
transitions are the v0.2.1 driver's (notes §0.1, §0.4). **Scope: both radius keys off.** No P3
statement reads the radius. **All three `qp_mode` values (`kWalk`, the default; `kSsn`; `kIpqp`)
are in scope**: the statements take the engine tolerance `εQP` as a parameter; QP-3's reading is
[R] at `εQP = epsQP …` for the walk and for the face refinements of `kSsn`/`kIpqp`, and [I] at
`max(epsQP …, fb_tol)` for the SSN tier's own answer kept when its refinement is refused (QP-3).
**Both `hessian_mode` values (`kExact`; `kLbfgsDamped`, where every solve goes through the
quasi-Newton lift) are in scope**: QP-3, EL-5 and SOC-6 read the certificate at some magnitude
`m ≥ ‖v‖∞`, which covers the lifted primal's norm (§2a; second review fix, 2026-12-17).
**Scope: `advanced.elastic_rung_engine = kWalk`, the default** (`sqp_options.h:240`; scoped
2026-12-18 at the final review of the P3-P5 package, REVIEWED 2026-12-18). EL-5's [R] engine
reading is the walk's terminal certificate on each rung. Under the experimental `kTier`,
`solve_elastic_rung_on_tier` (S:1993-2037) solves each rung on the interior-point kernel and marks
it `kOptimal` by `ipqp_exit_is_a_usable_step` (S:2018-2020), with no box certificate, so EL-5 is not
claimed there and NO statement of this module covers a parent run under `kTier`. The option is
read only by `elastic_rung_tier` (S:12798-12808), for both ladder call sites; the restoration
sub-driver forces `kWalk` (S:7651), so a sub-run is always in scope.

Abbreviations as in `proofs/lean/contracts/README.md`: S = `src/sqp/sqp_solver.cpp`,
AES = `src/sqp/assembly_eval_seam.cpp`, SER = `src/sqp/globalization/soc_elastic_restoration.cpp`,
QIAC = `src/sqp/qp_inexact_acceptance.cpp`, TC = `src/qp/walk/terminal_certificate.cpp`.

## What is proved

* `BoxSig` (a structure beside `Sig`; `Sig`, `DState`, `Ans`, `Major` and `Oracles` are
  unchanged): the variable box `[lb, ub]` the engine reads (`seam.lower()/upper()`, the missing-
  bound rule applied once at assembly, AES:28-30), and the step box `[lo ctx, up ctx]` of a built
  subproblem (`qp.lower`, `qp.upper`: `seam.build_subproblem`, AES:837-838, and
  `build_subproblem_without_hessian`, AES:886-887).
* `BoxInv B ε s`: the iterate and both snapshots the driver can move `x` back to (the rollback,
  N1/N2, and the watchdog's best point, P4/P5) lie in the box widened by `ε`.
* The engine tolerance: `epsQP qpFeasTol sqpFeasTol = max(10 · qpFeasTol, 0.1 · sqpFeasTol)`
  (`1e-7` at the defaults, `epsQP_default`; a sound upper bound, `10×` loose there, since on
  every traced route the bound reading passes at `10 · qpFeasTol`, §2a); the relative reading `InStepRel` and its absolute
  form at a scale bound `S` (`inStep_of_inStepRel`, `qpStepIn_of_qpBox`); an absolute gate within
  `epsQP` gives the relative reading (`inStepRel_of_inStep`, `qpFeasTol_le_epsQP`); the
  effective box's reading gives the step box's (`rel_lower_of_tighter`, `window_lower`).
* The commit sites, one theorem each: `accept_inBox` (within `εQP · S` of the box after A1-A6,
  from ANY pre-state), `accept_inBox_exact` (the exact box, under `EngineExactBox`),
  `failureStep_inBoxTol` (the `feasTol` box after F1, from any pre-state), `rollback_inBox`,
  `resume_inBox`.
* The invariant over the 26 constructors: `box_step`, `box_term`, `box_reach`,
  `box_reach_boxTol`, `box_run_prefix`, at every `ε ≥ boxTol cfg`, `ε ≥ εQP · S`; the headline
  run tolerance is `runTol cfg εQP S = max(boxTol cfg, εQP · S)`. `box_reach_exact`: the exact box
  with the failure step off, under `EngineExactBox`.
* `exact_box_refuted_at_F1` (in `SqpDriverBoxModel`): the exact-box form is refuted at F1, even
  with exact engines.
* `hFull_le_reach`: the SF-5 measure identity in ε-form along runs.

The case split follows the cascade `branch` (the eqb pattern of `SqpDriverStay.eqb_on_step`):
`MajorBox` is stated over `runMajor` with the answers in hand, and `branch_path` records what the
cascade knows when it selects each leaf.

**CONDITIONAL SCHEMAS** (PROCESS rule 3). Every invariant theorem rests on the oracle rows
`QpBox` (QP-3, EL-5, SOC-6 relative at `εQP`: [R] construction, [R] engines on the routes read,
[I] on the unrefined SSN answer; `StepScale`, a named hypothesis; QP-15 [R], enforced by code
since `69dd2182c`), on RS-19 (discharged by P3b, `SqpDriverDepth1`, under `WrapBox`, itself
discharged for the code's wrapper shape, and `SubRefines` [I], pending the test item P3-SUB), on
BX-1..BX-5 (`BoxConform`, [R]) and on BX-3 (`ClampSpec`, [R]). None is "proved for the solver".

**FINDING (2026-12-17; notes §1.12).** The driver commits `x + v` (S:11559 → 12359; the SOC point
S:11816 → 12337) without projecting onto the box, and no driver guard reads the step against the
box (S:10893 and QIAC:322-331 check size and finiteness only). An optimal step may sit off the step
box by the engine tolerance, relative: `εQP · max(1, |bound|, ‖x_QP‖∞)`. In caller units this can
exceed `common.feasibility_tol` by orders of magnitude on large variables. The exact box at a
commit is therefore NOT a code fact; it is `EngineExactBox`, which no proof here assumes except
where named.

**Dropped hypotheses** (a statement carries only what its proof uses; dated 2026-12-17):
`rollback_inBox` drops `hε` and `hcl` (the snapshot is in the box by `BoxInv` alone);
`box_term` drops `hεt` (no terminal leaf commits a failure step; F1's stopped arm keeps `x`).

## Tolerance gaps (PROCESS rule 7)

* **The engine tolerance** `εQP` (QP-3): relative, per bound, at the certificate's scale; turned
  absolute only through the named scale bound `S` (`StepScale`). It is a disclosed tolerance of
  the CODE, not a gap of the model: the model carries it.
* **FP-6, the rounding gap.** The step box is `fl(l − x)`, `fl(u − x)` (AES:837-838,
  AES:886-887), so `fl(x + v)` can sit ulps beyond what the ℝ model says. `step_lands` is exact
  over ℝ. No commit projects (S:12359); B2 (S:10314) repairs only a non-finite subproblem's point.
  In IEEE arithmetic the invariant holds up to that rounding, **not bounded by the model**; the
  ε-box TRACE of FP-6 is the evidence channel.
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

/-! ### 2a. The engine tolerance (review fix round, 2026-12-17)

An optimal answer is NOT in the exact step box: the engines certify it to a relative tolerance.
The walk's terminal certificate (`src/qp/walk/terminal_certificate.cpp`, TC below) reads each bound
violation over `max(1, |bound|, xmag)` (TC:265-282) with `xmag = ‖x‖∞` of the primal of the QP the
ENGINE solves (TC:106), and passes it at `tau_p = kCertificateRowFactor · qp.feasibility_tol`
(TC:89, 409, 430). That magnitude depends on `hessian_mode` (2026-12-17, second review fix): under
`kExact` the engine's primal is the step (`qp.lower = l - x`, AES:837-838), so `xmag = ‖v‖∞`;
under `kLbfgsDamped` every main, retry, SOC and rung solve goes through `QnLiftBridge::solve`,
which hands the engine the LIFTED problem (`engine.solve(lp, …)`,
`src/sqp/quasi_newton/qn_lift_bridge.cpp:244-245, 254-256, 266-268`; the driver's call sites
S:7067-7070, 10693-10694, 11720-11721, 2011, 2190), whose auxiliary variables are boxed `±∞`
(`src/sqp/quasi_newton/mixed_lift.cpp:216-219`), so `xmag` is the lifted primal's norm, `≥ ‖v‖∞`
(the step is its head, `unlift_walk`, qn_lift_bridge.cpp:218-226); for the elastic QP it includes
the slacks. Hence one form for QP-3, EL-5 and SOC-6: some magnitude `m ≥ ‖v‖∞`.

An answer the walk ends `kInexact` is promoted to `optimal` by `resolve_qp_inexact`
(QIAC:151-163) when `cert.bound ≤ b.row` (QIAC:92), `b.row = max(kCertificateRowFactor ·
qp.feasibility_tol, kInexactAcceptanceFraction · sqp.feasibility_tol)` (QIAC:65-66). The second
term is unreachable for the BOUND reading: whenever `bound_worst > tau_p` the certificate's reason
is `kRowStructural` or `kBound` (TC:428-431; `kRowStructural` outranks `kBound`), neither of
which `certificate_reason_is_inexact` admits (terminal_certificate.h:186-191), so the walk refuses
with `kNumericalError`, not `kInexact` (its own refusal: the outcome `kRefuse`, walk_engine.cpp:4918,
taken at walk_engine.cpp:2641-2661; corrected 2026-12-18: walk_engine.cpp:454-458 is the same
refusal inside `QpEngine::refine_on_face`, from walk_engine.cpp:231; the walk's `kInexact` exits,
walk_engine.cpp:2587-2590 and 2634-2638, are a held certificate and the same reason gate,
walk_engine.cpp:4913); the IPQP tier never returns `kInexact` (ipqp_engine.cpp:852), nor does the
SSN tier. So a promoted answer's bound reading is at most `tau_p`, as a certified one's is.
`epsQP` below is therefore a sound upper bound, `10×` loose at the defaults; it is kept as the
parameter. The SSN tier's own answer, read at `fb_tol` absolute, is a separate bound (QP-3). -/

/-- `kCertificateRowFactor` (`include/hven/detail/qp/walk/terminal_certificate.h:97`). -/
def kCertificateRowFactor : ℝ := 10

/-- `kInexactAcceptanceFraction` (`include/hven/detail/sqp/qp_inexact_acceptance.h:64`). -/
def kInexactAcceptanceFraction : ℝ := 1 / 10

/-- **ε_QP**, the engine's relative box tolerance as a function of the two tolerances it is read
against (QIAC:65-66): `max(kCertificateRowFactor · qp.feasibility_tol, kInexactAcceptanceFraction ·
sqp.feasibility_tol)`, the promotion's `b.row`. On every traced route the BOUND reading passes at
the first term alone, `tau_p = 10 · qp.feasibility_tol` (TC:89; a promoted `kInexact` answer too,
§2a), `1e-8` at the defaults; the second term is unreachable for the bound reading. `epsQP` is a
sound upper bound, `1e-7` at the defaults (`qp.feasibility_tol = 1e-9`, `common.feasibility_tol =
1e-6`; `epsQP_default`), `10×` loose there. -/
def epsQP (qpFeasTol sqpFeasTol : ℝ) : ℝ :=
  max (kCertificateRowFactor * qpFeasTol) (kInexactAcceptanceFraction * sqpFeasTol)

/-- The certificate's scale of one bound, `max(1, |bound|, m)` (TC:280), with `m` the
certificate's magnitude, the `‖x‖∞` of the primal the engine solves for (TC:106; §2a: the step
under `kExact`, the lifted primal under `kLbfgsDamped`). An absent side (`±∞`) reads
`|bound| = 0` here; that side constrains nothing. -/
def certScale (b : EReal) (m : ℝ) : ℝ := max 1 (max |b.toReal| m)

/-- The certificate's reading of a step: every coordinate off the step box by at most
`ε · max(1, |bound|, m)` on the side it violates (TC:265-282), `m` the certificate's magnitude. -/
def InStepRel (B : BoxSig σ) (ctx : σ.QpCtx) (ε m : ℝ) (v : Vec σ.n) : Prop :=
  ∀ i, B.lo ctx i - ((ε * certScale (B.lo ctx i) m : ℝ) : EReal) ≤ (v i : EReal) ∧
    (v i : EReal) ≤ B.up ctx i + ((ε * certScale (B.up ctx i) m : ℝ) : EReal)

/-- QP-3 (re-pin; RESTATED 2026-12-17, review fix round): an optimal dispatch answer's step is
within the engine tolerance `εQP` of the step box, RELATIVE, in the form the certificate gives:
`InStepRel` at SOME magnitude `m ≥ ‖v‖∞`, the certificate's `xmag` (RESTATED again 2026-12-17,
second review fix: was `‖v‖∞` itself, which fails under `kLbfgsDamped`, where the engine solves
the lifted problem and `xmag` is the lifted primal's norm, §2a; EL-5's form, so all three rows
share one). Both `hessian_mode` values are covered. Read at `εQP = epsQP qp.feasibility_tol
common.feasibility_tol`. [R] construction (`seam.build_subproblem`,
AES:837-838 via S:13466; `build_subproblem_without_hessian`, AES:886-887 via S:7212, 13475; the
caller step limit only tightens, S:7101-7120). [R] engine, `qp_mode = kWalk` (the default): the
enforced certificate (TC:89, 265-284, 409, 430; an adopted terminal polish is gated by it,
walk_engine.cpp:2413-2477) and the `kInexact` promotion (QIAC:92, 151-163); the certificate reads
the EFFECTIVE box, which only tightens the step box toward the origin, so its reading implies
this one (`rel_lower_of_tighter`). [R] engine, `kSsn`/`kIpqp` through the face refinement
(`QpEngine::refine_on_face`, walk_engine.cpp:375-388, absolute at `qp.feasibility_tol`, which
implies the relative form, `inStepRel_of_inStep` with `qpFeasTol_le_epsQP`). [I] the SSN tier's
own `optimal` answer kept when its refinement is refused (S:6487 → 6565, 12920 → 12966): its box
reading is the SSN's Fischer-Burmeister test at `fb_tol` (ssn_engine.cpp:251; corrected 2026-12-18 from :250), absolute, so
QP-3 holds there at `max(epsQP …, fb_tol)` and not at `epsQP` alone. The absolute readings give
the relative one at every magnitude, so at `m = ‖v‖∞`. NOT exact: no route
projects (the driver commits `x + v`, S:11559 → 12359); exactness is the named hypothesis
`EngineExactBox`. ASSERT @ S:10908 on the relative reading, route-aware (2026-12-18): at
`max(epsQP …, fb_tol)` on the SSN tier's own answer, the route the QP-3 TRACE records. FP-6. -/
def QP_3 (B : BoxSig σ) (εQP : ℝ) (O : Oracles σ) : Prop :=
  ∀ i q v, O.qp i q → q.status = .optimal → q.p = some v →
    ∃ m, ‖v‖ ≤ m ∧ InStepRel B i.ctx εQP m v

/-- EL-5 (re-pin; RESTATED 2026-12-17): a usable ladder's projected step is within `εQP` of the
step box, relative, at the certificate's magnitude `m`: the elastic QP's own `‖x‖∞`, its slacks
included (and, under `kLbfgsDamped`, the lift's auxiliaries, §2a), so `‖v‖∞ ≤ m` (neither is
modelled). The form QP-3 and SOC-6 share. The rung box only tightens the step box
toward the clamped origin (SER:63-76). [R] build and projection (SER:63-76, 221-262); [R] engine
on the walk (the certificate and the `kInexact` promotion, as QP-3), at
`advanced.elastic_rung_engine = kWalk`, the default (module header, scope; under `kTier` this row
is not claimed). ASSERT @ S:11110. FP-6. -/
def EL_5 (B : BoxSig σ) (εQP : ℝ) (O : Oracles σ) : Prop :=
  ∀ i q r v, O.lad i q r → r.usable = true → r.proj.p = some v →
    ∃ m, ‖v‖ ≤ m ∧ InStepRel B i.ctx εQP m v

/-- SOC-6 (re-pin; RESTATED 2026-12-17): an optimal SOC step is within `εQP` of the major's step
box, relative, at SOME magnitude `m ≥ ‖v‖∞`, the certificate's `xmag` (RESTATED again
2026-12-17, second review fix: was `‖v‖∞` itself; under `kLbfgsDamped` the SOC solve goes through
the lift, S:11720-11721, and `xmag` is the lifted primal's norm; EL-5's form). Both
`hessian_mode` values are covered. The reduced branch copies the box too (S:4906-4916). [R]
build; [R] engine on the walk (the certificate and the `kInexact` promotion, as QP-3). ASSERT @
S:11816. FP-6. -/
def SOC_6 (B : BoxSig σ) (εQP : ℝ) (O : Oracles σ) : Prop :=
  ∀ i a v, O.soc i a → a.status = .optimal → a.p = some v →
    ∃ m, ‖v‖ ≤ m ∧ InStepRel B i.ctx εQP m v

/-- The certificate's scales are at most `S`: the magnitude `m` and every finite step-box bound. -/
def ScaleLe (B : BoxSig σ) (ctx : σ.QpCtx) (m S : ℝ) : Prop :=
  m ≤ S ∧ ∀ j, |(B.lo ctx j).toReal| ≤ S ∧ |(B.up ctx j).toReal| ≤ S

/-- **StepScale** (new, 2026-12-17; a NAMED hypothesis): every routed answer's certificate scale
`max(1, |bound|, m)` is at most `S`, at the magnitude `m ≥ ‖v‖∞` the certificate used. The model
does not carry that magnitude (the step's norm under `kExact`; the lifted primal's under
`kLbfgsDamped`; the elastic QP's, slacks included, on the ladder), so for each of the three rows
this names one at which the row's reading holds and the scale is at most `S` (RESTATED
2026-12-17, second review fix: QP-3 and SOC-6 now take the ladder's form, was `ScaleLe … ‖v‖ S`).
It turns the relative rows into an absolute tolerance `εQP · S` (`qpStepIn_of_qpBox`).
Not code-assertable as a universal over the oracle; along a run it is a TRACE of each routed
answer's scale (the certificate's `xmag` and the bound it reads). -/
def StepScale (B : BoxSig σ) (εQP S : ℝ) (O : Oracles σ) : Prop :=
  1 ≤ S ∧
    (∀ i q v, O.qp i q → q.status = .optimal → q.p = some v →
      ∃ m, ‖v‖ ≤ m ∧ InStepRel B i.ctx εQP m v ∧ ScaleLe B i.ctx m S) ∧
    (∀ i q r v, O.lad i q r → r.usable = true → r.proj.p = some v →
      ∃ m, ‖v‖ ≤ m ∧ InStepRel B i.ctx εQP m v ∧ ScaleLe B i.ctx m S) ∧
    (∀ i a v, O.soc i a → a.status = .optimal → a.p = some v →
      ∃ m, ‖v‖ ≤ m ∧ InStepRel B i.ctx εQP m v ∧ ScaleLe B i.ctx m S)

/-- The routed answers' steps lie in the step box widened by the ABSOLUTE `η` (the three engine
rows in the form the invariant consumes). -/
def QpStepIn (B : BoxSig σ) (η : ℝ) (O : Oracles σ) : Prop :=
  (∀ i q v, O.qp i q → q.status = .optimal → q.p = some v → InStep B i.ctx η v) ∧
    (∀ i q r v, O.lad i q r → r.usable = true → r.proj.p = some v → InStep B i.ctx η v) ∧
    (∀ i a v, O.soc i a → a.status = .optimal → a.p = some v → InStep B i.ctx η v)

/-- **EngineExactBox** (new, 2026-12-17; a NAMED hypothesis, NOT a code fact): the engines return
every optimal step, every usable ladder projection and every optimal SOC step INSIDE the step box.
The code does not promise it (QP-3: a certified answer may sit off the box by `εQP` relative, and
no commit projects, S:12337, 12359). The exact box at accept commits holds only under it
(`accept_inBox_exact`, `box_reach_exact`). -/
def EngineExactBox (B : BoxSig σ) (O : Oracles σ) : Prop := QpStepIn B 0 O

/-- The run tolerance: the failure step's `boxTol` or the engines' `εQP · S`, whichever is
larger. -/
def runTol (cfg : Cfg) (εQP S : ℝ) : ℝ := max (boxTol cfg) (εQP * S)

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

/-- The oracle rows every P3a statement takes (RESTATED 2026-12-17): the relative engine rows at
`εQP ≥ 0`, QP-15, and the scale bound `S`. -/
def QpBox (B : BoxSig σ) (εQP S : ℝ) (O : Oracles σ) : Prop :=
  QP_3 B εQP O ∧ EL_5 B εQP O ∧ SOC_6 B εQP O ∧ QP_15 O ∧ StepScale B εQP S O ∧ 0 ≤ εQP

/-! ## 3. The per-major box conformance of the answers -/

/-- The P3 conformance of a major's answers (the pattern of `EqbConform`): it gives the RECORDED
readings their meaning. BX-1 the build's step box (AES:837-838 via S:13466, AES:886-887 via S:7212,
13475; the context is built
at the post-build point, B2 rebuilding after its clamp, S:10325-10330); BX-2 the recorded
`inBoxTol` bit (S:1327-1331 with `common.feasibility_tol`, S:11378); BX-4 B2's point is the clamp
(S:10314-10325); BX-5 the sub-driver slack reset lands in the ε-box when its base point does, for
every `ε ≥ 0` (S:11883-11888, SER:453-476; ε-form RESTATED 2026-12-17: the base point is only
`εQP`-close once QP-3 is relative). All [R]. -/
structure BoxConform (B : BoxSig σ) (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop where
  build : BuildBox B a.qctx (buildState (preludeState cfg s a) a).x
  inBoxTol : a.inBoxTol = true → ∀ v, a.qs.p = some v → InStep B a.qctx cfg.feasTol v
  b2 : ∀ x ev, a.b2 = some (x, ev) → x = σ.clamp (preludeState cfg s a).x
  sr : ∀ ε v, 0 ≤ ε → (qsE a).p = some v → InBoxε B ε ((dispS cfg s a).x + v) →
    InBoxε B ε a.srX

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

/-! ### 4a. The engine tolerance (2026-12-17, review fix round) -/

/-- `epsQP` at the defaults, `qp.feasibility_tol = 1e-9` (`include/hven/qp/qp_types.h:136`) and
`common.feasibility_tol = 1e-6` (`include/hven/solver/common_options.h:87`): `1e-7`. -/
theorem epsQP_default : epsQP (1 / 10 ^ 9) (1 / 10 ^ 6) = 1 / 10 ^ 7 := by
  unfold epsQP kCertificateRowFactor kInexactAcceptanceFraction
  norm_num

/-- The absolute gate at `qp.feasibility_tol` is within `epsQP`: `kCertificateRowFactor = 10 ≥ 1`.
This is the inequality by which the face refinement's absolute gate gives QP-3. -/
theorem qpFeasTol_le_epsQP {qf sf : ℝ} (hq : 0 ≤ qf) : qf ≤ epsQP qf sf :=
  le_max_of_le_left (by unfold kCertificateRowFactor; linarith)

theorem epsQP_nonneg {qf sf : ℝ} (hq : 0 ≤ qf) : 0 ≤ epsQP qf sf :=
  hq.trans (qpFeasTol_le_epsQP hq)

theorem certScale_one_le (b : EReal) (m : ℝ) : 1 ≤ certScale b m := le_max_left _ _

/-- **An absolute reading implies the relative one**: a step within `δ` of the step box is within
`ε` relative for every `ε ≥ δ ≥ 0` and every magnitude (the certificate's scale is at least `1`).
With `δ = qp.feasibility_tol ≤ epsQP` (`qpFeasTol_le_epsQP`) this is how the face refinement's
absolute gate (walk_engine.cpp:375-388) gives QP-3; with `δ = 0`, how `EngineExactBox` does. -/
theorem inStepRel_of_inStep {ctx : σ.QpCtx} {δ ε m : ℝ} {v : Vec σ.n} (hδ : 0 ≤ δ)
    (hδε : δ ≤ ε) (h : InStep B ctx δ v) : InStepRel B ctx ε m v := by
  have hle : ∀ b : EReal, ((δ : ℝ) : EReal) ≤ ((ε * certScale b m : ℝ) : EReal) := fun b =>
    EReal.coe_le_coe_iff.mpr (by
      have := certScale_one_le b m
      nlinarith)
  intro i
  exact ⟨(EReal.sub_le_sub le_rfl (hle _)).trans (h i).1,
    (h i).2.trans (add_le_add le_rfl (hle _))⟩

/-- **The relative reading at scale `≤ S` is the absolute one at `ε · S`.** -/
theorem inStep_of_inStepRel {ctx : σ.QpCtx} {ε m S : ℝ} {v : Vec σ.n} (hε : 0 ≤ ε) (h1 : 1 ≤ S)
    (hs : ScaleLe B ctx m S) (h : InStepRel B ctx ε m v) : InStep B ctx (ε * S) v := by
  have hle : ∀ b : EReal, |b.toReal| ≤ S →
      ((ε * certScale b m : ℝ) : EReal) ≤ ((ε * S : ℝ) : EReal) := fun b hb =>
    EReal.coe_le_coe_iff.mpr (mul_le_mul_of_nonneg_left (max_le h1 (max_le hb hs.1)) hε)
  intro i
  exact ⟨(EReal.sub_le_sub le_rfl (hle _ (hs.2 i).1)).trans (h i).1,
    (h i).2.trans (add_le_add le_rfl (hle _ (hs.2 i).2))⟩

/-- **The effective box's reading implies the step box's (lower side), over ℝ.** The certificate
reads the EFFECTIVE box (the trust region folded in, TC banner), whose lower end `le` rises above
the step box's `lo` only to a value `≤ 0` (`window_lower`; the caller step limit `max(lower,
-lim)`, S:7101-7120; the rung window, SER:63-76). Then `|le| ≤ |lo|`, so the relative tolerance at
`lo` is at least the one at `le`. -/
theorem rel_lower_of_tighter {lo le v m ε : ℝ} (hε : 0 ≤ ε) (hle : lo ≤ le)
    (hz : le = lo ∨ le ≤ 0) (h : le - ε * max 1 (max |le| m) ≤ v) :
    lo - ε * max 1 (max |lo| m) ≤ v := by
  have habs : |le| ≤ |lo| := by
    rcases hz with rfl | hz
    · exact le_rfl
    · rw [abs_of_nonpos hz, abs_of_nonpos (hle.trans hz)]
      linarith
  have : ε * max 1 (max |le| m) ≤ ε * max 1 (max |lo| m) :=
    mul_le_mul_of_nonneg_left (max_le_max le_rfl (max_le_max habs le_rfl)) hε
  linarith

/-- The upper side of `rel_lower_of_tighter`: the effective upper end falls below the step box's
only to a value `≥ 0`. -/
theorem rel_upper_of_tighter {up ue v m ε : ℝ} (hε : 0 ≤ ε) (hue : ue ≤ up)
    (hz : ue = up ∨ 0 ≤ ue) (h : v ≤ ue + ε * max 1 (max |ue| m)) :
    v ≤ up + ε * max 1 (max |up| m) := by
  have habs : |ue| ≤ |up| := by
    rcases hz with rfl | hz
    · exact le_rfl
    · rw [abs_of_nonneg hz, abs_of_nonneg (hz.trans hue)]
      exact hue
  have : ε * max 1 (max |ue| m) ≤ ε * max 1 (max |up| m) :=
    mul_le_mul_of_nonneg_left (max_le_max le_rfl (max_le_max habs le_rfl)) hε
  linarith

/-- The walk's window (walk_engine.cpp:377-381): centred at `c = min(max(0, lo), up)`, its lower
end `max(lo, c - w)` is `lo` or `≤ 0`. -/
theorem window_lower {lo up w : ℝ} (hlu : lo ≤ up) (hw : 0 ≤ w) :
    max lo (min (max 0 lo) up - w) = lo ∨ max lo (min (max 0 lo) up - w) ≤ 0 := by
  rcases le_total lo 0 with h | h
  · right
    have : min (max 0 lo) up ≤ 0 := by
      rw [max_eq_left h]
      exact min_le_left _ _
    exact max_le h (by linarith)
  · left
    rw [max_eq_right h, min_eq_left hlu]
    exact max_eq_left (by linarith)

/-- The walk's window, upper end: `min(up, c + w)` is `up` or `≥ 0` (no `lo ≤ up` needed). -/
theorem window_upper {lo up w : ℝ} (hw : 0 ≤ w) :
    min up (min (max 0 lo) up + w) = up ∨ 0 ≤ min up (min (max 0 lo) up + w) := by
  rcases le_total 0 up with h | h
  · right
    have : 0 ≤ min (max 0 lo) up := le_min (le_max_left _ _) h
    exact le_min h (by linarith)
  · left
    have : min (max 0 lo) up = up := min_eq_right (h.trans (le_max_left _ _))
    rw [this]
    exact min_eq_left (by linarith)

/-- The scale `S ≥ 1` makes the absolute tolerance `εQP · S` non-negative. -/
theorem qpBox_nonneg {εQP S : ℝ} (hq : QpBox B εQP S O) : 0 ≤ εQP * S :=
  mul_nonneg hq.2.2.2.2.2 (zero_le_one.trans hq.2.2.2.2.1.1)

/-- **The relative rows at scale `≤ S` give the absolute ones at `εQP · S`.** -/
theorem qpStepIn_of_qpBox {εQP S : ℝ} (hq : QpBox B εQP S O) : QpStepIn B (εQP * S) O := by
  obtain ⟨-, -, -, -, ⟨h1, hsq, hsl, hss⟩, hε⟩ := hq
  refine ⟨fun i q v hi hst hp => ?_, fun i q r v hi hu hp => ?_, fun i a v hi hst hp => ?_⟩
  · obtain ⟨m, -, hrel, hs⟩ := hsq i q v hi hst hp
    exact inStep_of_inStepRel hε h1 hs hrel
  · obtain ⟨m, -, hrel, hs⟩ := hsl i q r v hi hu hp
    exact inStep_of_inStepRel hε h1 hs hrel
  · obtain ⟨m, -, hrel, hs⟩ := hss i a v hi hst hp
    exact inStep_of_inStepRel hε h1 hs hrel

/-- An oracle family whose steps are in the exact step box satisfies the relative rows at every
`εQP ≥ 0` (the witnesses' route). -/
theorem qpBox_of_exact {εQP S : ℝ} (he : EngineExactBox B O) (h15 : QP_15 O)
    (hS : StepScale B εQP S O) (hε : 0 ≤ εQP) : QpBox B εQP S O :=
  ⟨fun i q v hi hst hp => ⟨‖v‖, le_rfl, inStepRel_of_inStep le_rfl hε (he.1 i q v hi hst hp)⟩,
    fun i q r v hi hu hp => ⟨‖v‖, le_rfl, inStepRel_of_inStep le_rfl hε (he.2.1 i q r v hi hu hp)⟩,
    fun i a v hi hst hp => ⟨‖v‖, le_rfl, inStepRel_of_inStep le_rfl hε (he.2.2 i a v hi hst hp)⟩,
    h15, hS, hε⟩

/-- `boxTol cfg ≤ runTol` and `εQP · S ≤ runTol`. -/
theorem runTol_ge {cfg : Cfg} {εQP S : ℝ} : boxTol cfg ≤ runTol cfg εQP S ∧ εQP * S ≤ runTol cfg εQP S :=
  ⟨le_max_left _ _, le_max_right _ _⟩

/-- **The invariant at the start**: `prepare_solve` arms neither snapshot (`Init`). The start
point's box membership is the hypothesis `hx` (B5: a warm point is not projected, S:6091, after the
`x0`-only projection S:4444-4470, anchor corrected 2026-12-18; and `project_start_point = false` is
legal). -/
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

/-- The optimal branch's routed answer has a step in the step box widened by `η`: QP-15 gives the
step, QP-3 (the dispatch answer) or EL-5 (E3's projected answer), in absolute form, puts it in
the box. (RESTATED 2026-12-17: `η` and the absolute rows `QpStepIn` replace the exact `QpBox`.) -/
theorem qsE_step {η : ℝ} (hq : QpStepIn B η O) (h15 : QP_15 O) (hok : AnsOk cfg O s a)
    (hP : Popt0 cfg s a) : ∃ v, (qsE a).p = some v ∧ InStep B a.qctx η v := by
  obtain ⟨h3, h5, -⟩ := hq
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

/-- **The trial point of the verdict branch is in the ε-box** for every `ε ≥ η`, `ε ≥ 0`, whatever
the pre-state: the routed step (QP-3/EL-5 with QP-15), the SOC step (SOC-6), or the slack reset
(BX-5 on the routed step's base point). MODEL statement conditional on the absolute rows
`QpStepIn B η O` and `BoxConform`; FP-6. (RESTATED 2026-12-17: the exact box was the case
`η = ε = 0`.) -/
theorem xT_inBox {η ε : ℝ} (hq : QpStepIn B η O) (h15 : QP_15 O) (hε : 0 ≤ ε) (hηε : η ≤ ε)
    (hok : AnsOk cfg O s a) (hbc : BoxConform B cfg s a)
    (hP : Popt cfg s a) {xC : Vec σ.n} (hx : (vOut cfg s a).xT = some xC) : InBoxε B ε xC := by
  obtain ⟨v, hv, hstep⟩ := qsE_step hq h15 hok hP.1
  have hland : InBoxε B ε ((dispS cfg s a).x + v) :=
    inBoxε_mono hηε (step_lands hbc.build hstep)
  rw [vOut, pipe_xT] at hx
  split_ifs at hx with hA hS
  · cases hx
    exact hbc.sr ε v hε hv hland
  · obtain ⟨⟨hG, hst, -⟩, -⟩ := hS
    cases hp : a.socA.p with
    | none =>
      rw [hp] at hx
      cases hx
    | some w =>
      rw [hp, Option.map_some] at hx
      cases hx
      have hsoc := hok.2.2.2.2.2 ⟨hP, hG⟩
      have hw := hq.2.2 _ _ _ hsoc hst hp
      have hctx : (qpIn (dispS cfg s a)).ctx = a.qctx := buildState_qp _
      rw [hctx] at hw
      exact inBoxε_mono hηε (step_lands hbc.build hw)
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
`ε ≥ 0`, `ClampSpec` (B2, E2), the absolute rows `QpStepIn B η O` with `η ≤ ε` and QP-15 (the
routed, SOC and slack-reset trial points and the X2/X3 candidates), RS-19 or the sub-driver role
(the restoration answers). MODEL statement, conditional on those rows; FP-6 and the model's gaps
(module docstring). (RESTATED 2026-12-17: `QpStepIn B η O`, `QP_15 O`, `η ≤ ε` replace the exact
`QpBox B O`.) -/
theorem runMajor_box {ε η : ℝ} {ra : RestoAns σ} (hε : 0 ≤ ε) (hcl : ClampSpec B)
    (hq : QpStepIn B η O) (h15 : QP_15 O) (hηε : η ≤ ε)
    (hr : RS_19 B ε O ∨ cfg.role = .sub) (hs : BoxInv B ε s)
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
      (fun y hy => xT_inBox hq h15 hε hηε hok hbc hpath hy)
      (hra (rejS cfg s a) (vOut cfg s a).xT (by simp only [restoReq, hbr])) _ _
  case x3 =>
    have hq' : BoxInv B ε (x3State cfg s a) := by
      simp only [BoxInv, x3State, optS, optState]; exact hD
    refine resto_out (q := x3State cfg s a) hr hq' (fun y hy => ?_)
      (hra (x3State cfg s a) (if whyOf cfg s a = .zeroElastic then none else (vOut cfg s a).xT)
        (by simp only [restoReq, hbr])) _ _
    split_ifs at hy
    exact xT_inBox hq h15 hε hηε hok hbc hpath hy
  case acc xC =>
    obtain ⟨hPv, hx⟩ := hpath
    by_cases hC : C0 (optS cfg s a) a
    · simp only [hC, ↓reduceIte]
      simp only [OutBox, stoppedState, optS, optState]
      exact hD.1
    · simp only [hC, ↓reduceIte, reduceCtorEq]
      simp only [OutBox, ContBox, commitState, optS, optState, Option.some.injEq]
      refine ⟨Or.inl (xT_inBox hq h15 hε hηε hok hbc hPv hx), fun r h => ?_, hD.2.2⟩
      rw [← h]
      exact hD.1
  case junk => simp only [OutBox, contState]; exact hs.1

/-! ## 10. The commit sites -/

/-- The accept commits land in the `η`-box under the absolute rows (the common core of
`accept_inBox` and `accept_inBox_exact`; 2026-12-17). -/
theorem accept_inBox_of {η : ℝ} {k : AcceptKind} {s s' : DState σ} (hq : QpStepIn B η O)
    (h15 : QP_15 O) (hη : 0 ≤ η)
    (hb : MajorBox B cfg O (.accept k .commit) s (.cont s')) : InBoxε B η s'.x := by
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
    exact xT_inBox hq h15 hη le_rfl hok hbc hPv hx

/-- **The accept commits land within the engine tolerance of the box** (A1-A6,
`ACCEPT/<k>·COMMIT`, S:12074 → commit S:12292-12400; the committed point is `x + v`, S:11559 →
12359, or the SOC point, S:11816 → 12337, NOT projected), from ANY pre-state: within `εQP · S` of
the box, `εQP` the engines' relative tolerance (`epsQP`, QP-3) and `S` the bound on the
certificate's scale (`StepScale`). The step box is `box − x` (BX-1). A1/A2/A4/A5 read the routed
answer (QP-3, or EL-5 for E3's projection), A3 the SOC answer (SOC-6), A6 the slack reset (BX-5 on
the routed step's base point, which QP-15 supplies). QP-15 is consumed here only. MODEL statement,
CONDITIONAL on `QpBox` and `BoxConform`. RESTATED 2026-12-17 (review fix round): the exact box
was claimed before; it holds only under `EngineExactBox` (`accept_inBox_exact`). Gaps: FP-6 (over
ℝ; in IEEE arithmetic ulps more, not bounded by the model). -/
theorem accept_inBox {εQP S : ℝ} {k : AcceptKind} {s s' : DState σ} (hq : QpBox B εQP S O)
    (hb : MajorBox B cfg O (.accept k .commit) s (.cont s')) : InBoxε B (εQP * S) s'.x :=
  accept_inBox_of (qpStepIn_of_qpBox hq) hq.2.2.2.1 (qpBox_nonneg hq) hb

/-- **The exact box at the accept commits, under the named hypothesis `EngineExactBox`** (the
engines return steps inside the step box; NOT a code fact, see QP-3) and QP-15. MODEL statement,
CONDITIONAL on `EngineExactBox`; FP-6. (New, 2026-12-17.) -/
theorem accept_inBox_exact {k : AcceptKind} {s s' : DState σ} (he : EngineExactBox B O)
    (h15 : QP_15 O) (hb : MajorBox B cfg O (.accept k .commit) s (.cont s')) : InBoxε B 0 s'.x :=
  accept_inBox_of he h15 le_rfl hb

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
and candidate (E2's clamp, BX-3; X2/X3's trial point, `xT_inBox`, within `εQP · S ≤ ε`). MODEL
statement, CONDITIONAL on RS-19 (P3b), `QpBox`, `ClampSpec`, `BoxConform`; FP-6. RESTATED
2026-12-17: `QpBox B εQP S O` and `εQP · S ≤ ε` replace the exact `QpBox B O`. -/
theorem resume_inBox {ε εQP S : ℝ} {c : Leaf} {s s' : DState σ} (hε : 0 ≤ ε) (hcl : ClampSpec B)
    (hq : QpBox B εQP S O) (hεq : εQP * S ≤ ε) (hr : RS_19 B ε O) (hs : BoxInv B ε s)
    (hb : MajorBox B cfg O c s (.cont s')) (hres : c.resumes = true) : InBoxε B ε s'.x := by
  obtain ⟨a, ra, hok, hra, hrun, hbc⟩ := hb
  obtain ⟨h | ⟨⟨v, rfl⟩, -⟩, -⟩ := runMajor_box hε hcl (qpStepIn_of_qpBox hq) hq.2.2.2.1 hεq
    (Or.inl hr) hs hok hra hbc hrun
  · exact h
  · cases hres

/-! ## 11. The invariant -/

/-- The one-major invariant under RS-19 or the sub-driver role, with the absolute rows. -/
theorem box_step_of {ε η : ℝ} {c : Leaf} {s s' : DState σ} (hε : 0 ≤ ε) (hεt : boxTol cfg ≤ ε)
    (hcl : ClampSpec B) (hq : QpStepIn B η O) (h15 : QP_15 O) (hηε : η ≤ ε)
    (hr : RS_19 B ε O ∨ cfg.role = .sub)
    (hs : BoxInv B ε s) (hb : MajorBox B cfg O c s (.cont s')) : BoxInv B ε s' := by
  obtain ⟨a, ra, hok, hra, hrun, hbc⟩ := hb
  obtain ⟨hx, hr', hf⟩ := runMajor_box hε hcl hq h15 hηε hr hs hok hra hbc hrun
  refine ⟨?_, ⟨hr', hf⟩⟩
  rcases hx with h | ⟨-, hfs, h⟩
  · exact h
  · have : boxTol cfg = cfg.feasTol := by rw [boxTol, ite_eq_left hfs]
    exact inBoxε_mono (this ▸ hεt) h

/-- **`box_step`: every continuing major keeps the invariant** (the 26 constructors) at every
`ε ≥ boxTol cfg` (the failure step) with `ε ≥ εQP · S` (the engines). MODEL statement,
CONDITIONAL SCHEMA (PROCESS rule 3) on `QpBox` (QP-3/EL-5/SOC-6 relative at `εQP`, the scale
bound `S`), RS-19 (P3b), `ClampSpec` and `BoxConform` ([R]). RESTATED 2026-12-17: `QpBox B εQP S
O` and `εQP · S ≤ ε` replace the exact `QpBox B O`. Gaps: FP-6 (over ℝ only), `feasTol` absolute,
the effective box. -/
theorem box_step {ε εQP S : ℝ} {c : Leaf} {s s' : DState σ} (hε : 0 ≤ ε) (hεt : boxTol cfg ≤ ε)
    (hcl : ClampSpec B) (hq : QpBox B εQP S O) (hεq : εQP * S ≤ ε) (hr : RS_19 B ε O)
    (hs : BoxInv B ε s) (hb : MajorBox B cfg O c s (.cont s')) : BoxInv B ε s' :=
  box_step_of hε hεt hcl (qpStepIn_of_qpBox hq) hq.2.2.2.1 hεq (Or.inl hr) hs hb

/-- The terminal form under RS-19 or the sub-driver role, with the absolute rows. -/
theorem box_term_of {ε η : ℝ} {c : Leaf} {arm : FinishArm} {s s' : DState σ} (hε : 0 ≤ ε)
    (hcl : ClampSpec B) (hq : QpStepIn B η O) (h15 : QP_15 O) (hηε : η ≤ ε)
    (hr : RS_19 B ε O ∨ cfg.role = .sub)
    (hs : BoxInv B ε s) (hb : MajorBox B cfg O c s (.term arm s')) : InBoxε B ε s'.x := by
  obtain ⟨a, ra, hok, hra, hrun, hbc⟩ := hb
  exact runMajor_box hε hcl hq h15 hηε hr hs hok hra hbc hrun

/-- **`box_term`: a terminal state's point is in the ε-box**, including the kept restoration exit
(RS-19) and the stopped C0 state. It is the state the arm reads, not the solve's returned point
(notes §1.7). MODEL statement, conditional schema as `box_step`. The hypothesis `hεt` of the
approved signature is DROPPED (2026-12-17): no terminal leaf commits a failure step (F1's stopped
arm keeps `x`, S:12255-12286). RESTATED 2026-12-17 as `box_step`. -/
theorem box_term {ε εQP S : ℝ} {c : Leaf} {arm : FinishArm} {s s' : DState σ} (hε : 0 ≤ ε)
    (hcl : ClampSpec B) (hq : QpBox B εQP S O) (hεq : εQP * S ≤ ε) (hr : RS_19 B ε O)
    (hs : BoxInv B ε s) (hb : MajorBox B cfg O c s (.term arm s')) : InBoxε B ε s'.x :=
  box_term_of hε hcl (qpStepIn_of_qpBox hq) hq.2.2.2.1 hεq (Or.inl hr) hs hb

/-- Reachability under RS-19 or the sub-driver role, with the absolute rows. -/
theorem box_reach_of {ε η : ℝ} {s₀ s : DState σ} (hε : 0 ≤ ε) (hεt : boxTol cfg ≤ ε)
    (hcl : ClampSpec B) (hq : QpStepIn B η O) (h15 : QP_15 O) (hηε : η ≤ ε)
    (hr : RS_19 B ε O ∨ cfg.role = .sub)
    (h0 : Init cfg s₀) (hx : InBoxε B ε s₀.x) (hreach : ReachBox B cfg O s₀ s) :
    BoxInv B ε s := by
  induction hreach with
  | refl => exact box_init h0 hx
  | tail _ hst ih =>
    obtain ⟨c, hc⟩ := hst
    exact box_step_of hε hεt hcl hq h15 hηε hr ih hc

/-- **`box_reach`: the invariant along every run of box-conforming majors** from a start in the
ε-box, at every `ε ≥ boxTol cfg`, `ε ≥ εQP · S`. Discharges
`SqpBoxInvariance.box_run_invariant`'s `hpres` with `inBox := BoxInv B ε` and
`sites := StepBox B cfg O`; its `h0` stays the hypothesis `hx` (B5). MODEL statement, conditional
schema as `box_step` (RESTATED 2026-12-17 as `box_step`). -/
theorem box_reach {ε εQP S : ℝ} {s₀ s : DState σ} (hε : 0 ≤ ε) (hεt : boxTol cfg ≤ ε)
    (hcl : ClampSpec B) (hq : QpBox B εQP S O) (hεq : εQP * S ≤ ε) (hr : RS_19 B ε O)
    (h0 : Init cfg s₀) (hx : InBoxε B ε s₀.x) (hreach : ReachBox B cfg O s₀ s) : BoxInv B ε s :=
  box_reach_of hε hεt hcl (qpStepIn_of_qpBox hq) hq.2.2.2.1 hεq (Or.inl hr) h0 hx hreach

/-- **The headline along runs**: `box_reach` at `ε = runTol cfg εQP S = max(boxTol cfg, εQP · S)`.
Every reachable state is within `εQP · S` of the box (the engines; `εQP = epsQP …`, QP-3), widened
to `feasTol` when the failure step is on (F1). RESTATED 2026-12-17 (review fix round): the run
tolerance was `boxTol cfg`, which claimed the exact box with the failure step off; that holds
only under `EngineExactBox` (`box_reach_exact`). -/
theorem box_reach_boxTol {εQP S : ℝ} {s₀ s : DState σ} (hft : 0 ≤ cfg.feasTol)
    (hcl : ClampSpec B) (hq : QpBox B εQP S O) (hr : RS_19 B (runTol cfg εQP S) O)
    (h0 : Init cfg s₀) (hx : InBoxε B (runTol cfg εQP S) s₀.x)
    (hreach : ReachBox B cfg O s₀ s) : BoxInv B (runTol cfg εQP S) s :=
  box_reach ((boxTol_nonneg hft).trans runTol_ge.1) runTol_ge.1 hcl hq runTol_ge.2 hr h0 hx
    hreach

/-- **`box_run_invariant` in prefix form**: along a prefix of `N` continuing box-conforming
majors, every state keeps the invariant. The `∀ k` form over an infinite continuing run is vacuous
in this model (`isLeafRun_impossible`), so it is not restated. Conditional schema as `box_step`
(RESTATED 2026-12-17 as `box_step`). -/
theorem box_run_prefix {ε εQP S : ℝ} (hε : 0 ≤ ε) (hεt : boxTol cfg ≤ ε) (hcl : ClampSpec B)
    (hq : QpBox B εQP S O) (hεq : εQP * S ≤ ε) (hr : RS_19 B ε O) (seq : ℕ → DState σ) (N : ℕ)
    (hstep : ∀ k < N, StepBox B cfg O (seq k) (seq (k + 1))) (h0 : BoxInv B ε (seq 0)) :
    ∀ k ≤ N, BoxInv B ε (seq k) := by
  intro k hk
  induction k with
  | zero => exact h0
  | succ n ih =>
    obtain ⟨c, hc⟩ := hstep n (by omega)
    exact box_step hε hεt hcl hq hεq hr (ih (by omega)) hc

/-- **The exact-engine form of `box_reach`**: under the named hypothesis `EngineExactBox` (NOT a
code fact, see QP-3) and QP-15, the invariant holds at every `ε ≥ boxTol cfg`; with the failure
step off, at `ε = 0`, the exact box. MODEL statement, CONDITIONAL SCHEMA on `EngineExactBox`.
(New, 2026-12-17.) -/
theorem box_reach_exact {ε : ℝ} {s₀ s : DState σ} (hε : 0 ≤ ε) (hεt : boxTol cfg ≤ ε)
    (hcl : ClampSpec B) (he : EngineExactBox B O) (h15 : QP_15 O) (hr : RS_19 B ε O)
    (h0 : Init cfg s₀) (hx : InBoxε B ε s₀.x) (hreach : ReachBox B cfg O s₀ s) : BoxInv B ε s :=
  box_reach_of hε hεt hcl he h15 hε (Or.inl hr) h0 hx hreach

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
state, `hFull = h + Σ boxViol1` (`SqpBoxInvariance.h_eq_full_on_box` is the exact case `ε = 0`,
reached only under `EngineExactBox` with `qpFailureStep = false`). `hval` is a free real, SF-5's
row measure `h`, and it CANCELS: the content is `0 ≤ Σ boxViol1 ≤ n·ε`; it is kept so the
statement reads as SF-5's (renamed from `h` 2026-12-17). MODEL statement, conditional schema as
`box_step` (RESTATED 2026-12-17 as `box_step`). Gaps: FP-9 (`h` is an FP sum; the identity is over
ℝ), FP-6. -/
theorem hFull_le_reach {ε εQP S : ℝ} {s₀ s : DState σ} (hε : 0 ≤ ε) (hεt : boxTol cfg ≤ ε)
    (hcl : ClampSpec B) (hq : QpBox B εQP S O) (hεq : εQP * S ≤ ε) (hr : RS_19 B ε O)
    (h0 : Init cfg s₀) (hx : InBoxε B ε s₀.x) (hreach : ReachBox B cfg O s₀ s)
    (l u : Fin σ.n → ℝ) (hl : ∀ j, B.lb j = (l j : EReal)) (hu : ∀ j, B.ub j = (u j : EReal))
    (hval : ℝ) :
    hval ≤ hval + ∑ j, boxViol1 (l j) (u j) (s.x j) ∧
      hval + ∑ j, boxViol1 (l j) (u j) (s.x j) ≤ hval + σ.n * ε := by
  have hin := (box_reach hε hεt hcl hq hεq hr h0 hx hreach).1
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
