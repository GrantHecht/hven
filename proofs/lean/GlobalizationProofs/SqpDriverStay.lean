import GlobalizationProofs.SqpDriverRadiusBook

/-!
# The SQP driver transition model, P2-ST2 and P2-SE1 (pin 907091f84)

Status: **P2. REVIEWED 2026-12-16 (GlobalizationProofs/README.md, SQP driver P2 sign-off)**. Code pin `907091f84` (v0.2.1 release candidate; re-pinned from `ef0cc6796` (tag `v0.2.0`) on 2026-12-17, `contracts/README.md` correction 35). The
statements are those of `proofs/lean/notes/sqp-driver-p1p2-statements.md` §4, as approved, with
the decisions of 2026-12-16: `stay_run_bounded` carries its bound IN THE STATEMENT (not
`∃ B`), and is derived from the sharper `stay_run_bounded_sharp`; both name the effective start
radius `effRadius` explicitly. Both were RESTATED in the review fix round (fix 1,
`contracts/README.md` correction 27): Z0 is in the stay set, and their hypotheses carry the
EQ-9 conformance. Everything added or restated in that round is covered by the same sign-off.

## P2-ST2. Corrected floor routing with bounded rungs (design §3d, finding 2)

`rung_step` (the writes of a rung leaf, E1 or F2), `rung_fresh`, `rung_at_floor`,
`stay_step`, `halvingBudget_shrunk`, `eqbHandoffZero_frame`, `stay_run_bounded_count`,
`z0_at_most_once`, `stay_run_bounded_sharp`, `stay_run_bounded`.
`SqpTrustRegion.rejection_run_ends` (:219) assumed "the only non-exiting outcome halves the
radius"; that premise is false (finding 2). The model's actual stay set at one iterate is X1
(`REJECT_SHRINK`), F2 (`ROUTED_RUNG`), E1 (`LADDER_RUNG`) and Z0 (`EQB_HANDOFF_ZERO`): the
continuing leaves that do not move `x`. (The first version of this module omitted Z0; review
finding 1, correction 27.) Every run of them is finite, with an explicit bound.

The count (code facts, S:1339-1364, S:10967, S:11532, S:11598-11608, S:12623-12629; TRH:27): the
shrink factor is `0.5`; there are four rungs (QP-13), each fresh at its iterate; X1 halves the
radius and, via the optimal answer before it (S:11531-11534), clears the rung set; Z0 keeps the
radius and ALSO clears the rung set, through the same optimal answer (S:11532 runs before the
hand-off test at S:11602), so it does not preserve the rungs, it restarts their budget; a shrink
rung halves the radius; a non-shrink rung keeps it and adds a fresh rung other than `shrink`, of
which there are three. A halving needs `Δ/2 ≥ Δmin` (the floor test), so a finite start `Δ₀`
admits at most `⌊log₂(Δ₀/Δmin)⌋₊` halvings, and a start at `+∞` one more (the first shrink lands
at `Δmax`). With `A` halvings and `Z` Z0s the run has at most `3·(A + Z + 1)` non-shrink rungs,
so `N ≤ 4·(A + Z) + 3` (`stay_run_bounded_count`, no conformance needed).

`Z ≤ 1` is EQ-9 (`contracts/equality-basis.md`): the only write of `eqb.on := true` is the solve
start S:6302; every in-loop write (the stale rebuild's refuse/refresh/hand-off S:10263-10301,
`take_rung`'s recompute S:11002-11006, Z0's hand-off S:11603) leaves it off or keeps it; and Z0
fires only with it on and turns it off (S:4790-4792). The model records the Z0 reading and the
basis writes as answers, so EQ-9 enters as the conformance `EqbConform` of a major's answers
(`MajorEqb`), and `z0_at_most_once` PROVES `Z ≤ 1` from it along any run; hence
`N ≤ 4·A + 7` (`stay_run_bounded_sharp`).

## P2-SE1. `hfrozen` and the corrected `hforce' : request ∨ floorExit` (design §3c, finding 3)

`rejectShrink_frame`, `rejectShrink_rungs`, `reject_floor_split`, `se1_request_or_floorExit`
(a CONDITIONAL SCHEMA: its `hroute` is empirical and oracle-dependent).

MODEL statements. Tolerance gaps (PROCESS rule 7): ℝ width (FP-11), ℝ `h` (FP-9), NaN fails every
comparison (FP-15); `FunnelStrategy` only; production build only. The radius is `WithTop ℝ` and
the halving is EXACT ℝ arithmetic (FP-1: the floor test and the shrink evaluate the same IEEE
product `Δ·0.5`, so the floor decision and the stored radius agree in IEEE too; the halving count
is the ℝ count, exact for `Δ·0.5` in the normal range, a disclosed gap only below it).
-/

namespace GlobalizationProofs

namespace SqpDriver

noncomputable section

open Classical

variable {σ : Sig} {cfg : Cfg} {O : Oracles σ} {s : DState σ} {a : Ans σ}

/-! ## 1. Leaf inversions by label -/

theorem Leaf.eq_rejectShrink {c : Leaf} (h : c.label = .REJECT_SHRINK) :
    ∃ rc el, c = .rejectShrink rc el := by
  cases c <;> first | exact ⟨_, _, rfl⟩ | simp [Leaf.label] at h

theorem Leaf.eq_routedRung {c : Leaf} (h : c.label = .ROUTED_RUNG) :
    ∃ r rp, c = .routedRung r rp := by
  cases c <;> first | exact ⟨_, _, rfl⟩ | simp [Leaf.label] at h

theorem Leaf.eq_ladderRung {c : Leaf} (h : c.label = .LADDER_RUNG) : ∃ r, c = .ladderRung r := by
  cases c <;> first | exact ⟨_, rfl⟩ | simp [Leaf.label] at h

/-! ## 2. P2-ST2: the rung leaves -/

/-- `take_rung` followed by the loop increment: the rung set, the radius and the book. -/
theorem takeRung_cont (r : Rung) (q : QpOut σ) (e : Option σ.Eqb) (X : DState σ) :
    (contState (takeRung cfg r q e X) a).rungs = insert r X.rungs ∧
      (contState (takeRung cfg r q e X) a).Δ = (if r = .shrink then shrunk cfg.Δmax X.Δ else X.Δ) ∧
      (contState (takeRung cfg r q e X) a).book = X.book := by
  obtain ⟨e1, e2, e3, e4, -⟩ := takeRung_fields (cfg := cfg) r q e X
  exact ⟨e1, e2, by simp only [DState.book, contState, e3, e4]⟩

/-- **The writes of a rung leaf** (E1 `LADDER_RUNG`, S:11182-11212; F2 `ROUTED_RUNG`,
S:11434-11461, 11516-11520; `take_rung` S:10966-11007; `choose_retry_rung` S:1339-1364, QP-13):
the rung taken is fresh at the major-start state and is added to the rung set; only a shrink rung
moves the radius, to `shrunk(Δ)`; a shrink rung is never taken at the floor; the restoration book
is untouched. MODEL statement; tolerance gaps as in the module header. -/
theorem rung_step {c : Leaf} {s' : DState σ} {r : Rung}
    (h : Major cfg O c s (.cont s')) (hc : c = .ladderRung r ∨ ∃ rp, c = .routedRung r rp) :
    r ∉ s.rungs ∧ s'.rungs = insert r s.rungs ∧
      s'.Δ = (if r = .shrink then shrunk cfg.Δmax s.Δ else s.Δ) ∧
      ¬ (r = .shrink ∧ shrinkHitsFloor cfg.Δmin s.Δ) ∧ s'.book = s.book := by
  rcases hc with rfl | ⟨rp, rfl⟩
  · obtain ⟨a, -, -, -, -, -, hE1, ho⟩ := major_ladderRung_iff.mp h
    simp only [Outcome.cont.injEq] at ho
    subst ho
    have hΔ : (dispS cfg s a).Δ = s.Δ := dispS_frame.Δ
    have hR : (dispS cfg s a).rungs = s.rungs := dispS_rungs
    have hB : (dispS cfg s a).book = s.book := PFrame.book (dispS_frame (cfg := cfg) (a := a))
    obtain ⟨e1, e2, e3⟩ := takeRung_cont (cfg := cfg) (a := a) r a.qs a.eqbRung
      (let sD := dispS cfg s a
       { sD with qpFail := sD.qpFail + 1, rej := sD.rej + 1, counted := sD.counted + 1 })
    have hfr := chooseRung_fresh hE1.2.2.2.2.2.1
    have hfl := hE1.2.2.2.2.2.2
    rw [hΔ] at hfl
    refine ⟨by rw [← hR]; exact hfr, ?_, ?_, hfl, ?_⟩
    · rw [e1]; exact congrArg _ hR
    · rw [e2]
      show (if r = .shrink then shrunk cfg.Δmax (dispS cfg s a).Δ else (dispS cfg s a).Δ) = _
      rw [hΔ]
    · rw [e3]; exact hB
  · obtain ⟨a, -, -, -, hr, hfl, -, ho⟩ := major_routedRung_iff.mp h
    simp only [Outcome.cont.injEq] at ho
    subst ho
    have hΔ : (routedState cfg s a).Δ = s.Δ := routedState_frame.Δ
    have hR : (routedState cfg s a).rungs = s.rungs := routedState_fields.1
    obtain ⟨e1, e2, e3⟩ := takeRung_cont (cfg := cfg) (a := a) r a.qs a.eqbRung
      (routedState cfg s a)
    have hfr := chooseRung_fresh hr
    rw [dispS_frame.Δ] at hfl
    refine ⟨by rw [← dispS_rungs (cfg := cfg) (a := a)]; exact hfr, ?_, ?_, hfl, ?_⟩
    · rw [e1, hR]
    · rw [e2, hΔ]
    · rw [e3]; exact PFrame.book (routedState_frame (cfg := cfg) (a := a))

/-- **P2-ST2, the rung is fresh** (QP-13 [R]; S:1339-1364, S:10967): a rung leaf takes a rung
not yet used at this iterate and records it. MODEL statement; tolerance gaps as in the module
header. -/
theorem rung_fresh {cfg : Cfg} {O : Oracles σ} {c : Leaf} {s s' : DState σ} {r : Rung}
    (h : Major cfg O c s (.cont s')) (hc : c = .ladderRung r ∨ ∃ rp, c = .routedRung r rp) :
    r ∉ s.rungs ∧ s'.rungs = insert r s.rungs :=
  ⟨(rung_step h hc).1, (rung_step h hc).2.1⟩

/-- **P2-ST2, the restrictive half of the corrected ST-2 set** (S:11188-11193, S:11461-11470;
FP-1): at the floor a rung leaf never takes the shrink rung, and keeps the radius. The permissive
half (F1 and the non-shrink rungs ARE legal at the floor) is a fact about the guards, recorded in
`major_failureStep_iff`, `major_ladderRung_iff`, `major_routedRung_iff`. MODEL statement;
tolerance gaps as in the module header. -/
theorem rung_at_floor {cfg : Cfg} {O : Oracles σ} {c : Leaf} {s s' : DState σ} {r : Rung}
    (h : Major cfg O c s (.cont s')) (hc : c = .ladderRung r ∨ ∃ rp, c = .routedRung r rp)
    (hfl : shrinkHitsFloor cfg.Δmin s.Δ) : r ≠ .shrink ∧ s'.Δ = s.Δ := by
  obtain ⟨-, -, hΔ, hnf, -⟩ := rung_step h hc
  have hr : r ≠ .shrink := fun he => hnf ⟨he, hfl⟩
  exact ⟨hr, by rw [hΔ, ite_eq_right hr]⟩

/-! ## 3. P2-SE1: the reject branch -/

/-- **P2-SE1, the X1 frame** (S:11954-12041; FP-1; the QP-9 [R] census): a `REJECT_SHRINK` major
keeps the restoration book, sets `Δ := shrunk(Δ)`, and was taken only off the floor. This
discharges `SqpElastic.elastic_trigger_floor_equivalent`'s `hfrozen` (:268) along a route of X1
majors. MODEL statement; tolerance gaps as in the module header. -/
theorem rejectShrink_frame {cfg : Cfg} {O : Oracles σ} {rc : Cause} {el : Bool}
    {s s' : DState σ} (h : Major cfg O (.rejectShrink rc el) s (.cont s')) :
    s'.book = s.book ∧ s'.Δ = shrunk cfg.Δmax s.Δ ∧ ¬ shrinkHitsFloor cfg.Δmin s.Δ := by
  obtain ⟨a, -, -, -, hfl, -, -, ho⟩ := major_rejectShrink_iff.mp h
  simp only [Outcome.cont.injEq] at ho
  subst ho
  rw [optS_frame.Δ] at hfl
  refine ⟨?_, ?_, hfl⟩
  · show (rejS cfg s a).book = s.book
    exact (rejS_frame (cfg := cfg) (a := a)).book
  · show shrunk cfg.Δmax (rejS cfg s a).Δ = _
    rw [rejS_frame.Δ]

/-- **The X1 rung clear** (S:11531-11534): a `REJECT_SHRINK` major passed the optimal answer,
which cleared the rung set. The companion of `rejectShrink_frame` the stay count needs. MODEL
statement; tolerance gaps as in the module header. -/
theorem rejectShrink_rungs {cfg : Cfg} {O : Oracles σ} {rc : Cause} {el : Bool}
    {s s' : DState σ} (h : Major cfg O (.rejectShrink rc el) s (.cont s')) : s'.rungs = ∅ := by
  obtain ⟨a, -, -, -, -, -, -, ho⟩ := major_rejectShrink_iff.mp h
  simp only [Outcome.cont.injEq] at ho
  subst ho
  rfl

/-- **P2-SE1, the floor split of the reject branch** (S:11997; FP-1): a reject on the optimal
branch ends in `REJECT_SHRINK` exactly off the floor, and in `FLOOR_EXIT_REJECT` or
`FLOOR_RESTORATION` exactly at it. MODEL statement; tolerance gaps as in the module header. -/
theorem reject_floor_split {cfg : Cfg} {O : Oracles σ} {c : Leaf} {s : DState σ}
    {r : Outcome σ} (h : Major cfg O c s r)
    (hc : c.label = .REJECT_SHRINK ∨ c.label = .FLOOR_EXIT_REJECT ∨
      c.label = .FLOOR_RESTORATION) :
    (c.label = .REJECT_SHRINK ↔ ¬ shrinkHitsFloor cfg.Δmin s.Δ) := by
  cases h with
  | rejectShrink _ a hok hP hv hfl =>
    rw [optS_frame.Δ] at hfl
    exact iff_of_true rfl hfl
  | floorExitReject _ a hok hP hv hfl =>
    rw [optS_frame.Δ] at hfl
    exact iff_of_false (by simp [Leaf.label]) (not_not.mpr hfl)
  | floorRestoration _ a res hok hP hv hfl =>
    rw [optS_frame.Δ] at hfl
    exact iff_of_false (by simp [Leaf.label]) (not_not.mpr hfl)
  | _ => simp [Leaf.label] at hc

/-! ## 4. P2-ST2: the stay count -/

/-- **The effective start radius**: `Δ` itself when finite; `Δmax` when `Δ = +∞`, because
`shrunk_radius` sends `+∞` to `Δmax` (S:12627-12629; TRH:27). Read under `Δmax < ⊤`, where the
inner default `0` is never taken. -/
def effRadius (cfg : Cfg) (Δ : Radius) : ℝ := WithTop.untopD (WithTop.untopD 0 cfg.Δmax) Δ

/-- The halving budget of a radius: `⌊log₂(effRadius/Δmin)⌋₊`, plus one at `+∞` (the first
shrink, to `Δmax`). -/
def halvingBudget (cfg : Cfg) (Δ : Radius) : ℕ :=
  ⌊Real.logb 2 (effRadius cfg Δ / cfg.Δmin)⌋₊ + (if Δ = ⊤ then 1 else 0)

/-- **A halving spends one unit of the budget** (S:12623-12629; FP-1): off the floor,
`halvingBudget (shrunk Δ) + 1 ≤ halvingBudget Δ`. Exact ℝ halving (FP-1, module header). -/
theorem halvingBudget_shrunk (hv : cfg.Valid) (hΔmax : cfg.Δmax < ⊤) {Δ : Radius}
    (hfl : ¬ shrinkHitsFloor cfg.Δmin Δ) :
    halvingBudget cfg (shrunk cfg.Δmax Δ) + 1 ≤ halvingBudget cfg Δ := by
  obtain ⟨m, hm⟩ := WithTop.ne_top_iff_exists.mp hΔmax.ne
  induction Δ using WithTop.recTopCoe with
  | top =>
    rw [shrunk_top, ← hm]
    simp [halvingBudget, effRadius, ← hm]
  | coe r =>
    have hr : cfg.Δmin ≤ r * (1 / 2) := not_lt.mp (fun hl => hfl ⟨r, rfl, hl⟩)
    have h0 : 0 < cfg.Δmin := hv.1
    rw [shrunk_coe]
    simp only [halvingBudget, effRadius, WithTop.untopD_coe, WithTop.coe_ne_top, ite_false,
      add_zero]
    have hy : 1 ≤ r * (1 / 2) / cfg.Δmin := (one_le_div h0).mpr hr
    have he : r / cfg.Δmin = r * (1 / 2) / cfg.Δmin * 2 := by field_simp
    rw [he, Real.logb_mul (by positivity) (by norm_num), Real.logb_self_eq_one (by norm_num),
      Nat.floor_add_one (Real.logb_nonneg (by norm_num) hy)]

/-- At most three non-shrink rungs. -/
theorem card_erase_shrink_le (R : Finset Rung) : (R.erase .shrink).card ≤ 3 := by
  have hs : R.erase .shrink ⊆ {.cold, .algebra, .reg} := by
    intro r hr
    rw [Finset.mem_erase] at hr
    cases r <;> simp_all
  exact (Finset.card_le_card hs).trans Finset.card_le_three

/-- **One halving or rung stay major** (X1, F2, E1): a halving off the floor that clears the
rung set (X1), a halving that keeps the non-shrink rungs (a shrink rung), or a kept radius with
one more non-shrink rung (QP-13). The fourth stay leaf, Z0, is `eqbHandoffZero_frame` (a kept
radius with the rung set cleared). MODEL statement; tolerance gaps as in the module header. -/
theorem stay_step {c : Leaf} {s' : DState σ} (h : Major cfg O c s (.cont s'))
    (hc : c.label = .REJECT_SHRINK ∨ c.label = .ROUTED_RUNG ∨ c.label = .LADDER_RUNG) :
    (¬ shrinkHitsFloor cfg.Δmin s.Δ ∧ s'.Δ = shrunk cfg.Δmax s.Δ ∧ s'.rungs = ∅) ∨
      (¬ shrinkHitsFloor cfg.Δmin s.Δ ∧ s'.Δ = shrunk cfg.Δmax s.Δ ∧
        s'.rungs.erase .shrink = s.rungs.erase .shrink) ∨
      (s'.Δ = s.Δ ∧ (s.rungs.erase .shrink).card + 1 = (s'.rungs.erase .shrink).card) := by
  have hrung : ∀ r, (c = .ladderRung r ∨ ∃ rp, c = .routedRung r rp) →
      (¬ shrinkHitsFloor cfg.Δmin s.Δ ∧ s'.Δ = shrunk cfg.Δmax s.Δ ∧ s'.rungs = ∅) ∨
      (¬ shrinkHitsFloor cfg.Δmin s.Δ ∧ s'.Δ = shrunk cfg.Δmax s.Δ ∧
        s'.rungs.erase .shrink = s.rungs.erase .shrink) ∨
      (s'.Δ = s.Δ ∧ (s.rungs.erase .shrink).card + 1 = (s'.rungs.erase .shrink).card) :=
      fun r hc' => by
    obtain ⟨hfr, hR, hΔ, hnf, -⟩ := rung_step h hc'
    by_cases hr : r = .shrink
    · subst hr
      refine Or.inr (Or.inl ⟨fun hf => hnf ⟨rfl, hf⟩, by rw [hΔ, ite_eq_left rfl], ?_⟩)
      rw [hR, Finset.erase_insert_eq_erase]
    · refine Or.inr (Or.inr ⟨by rw [hΔ, ite_eq_right hr], ?_⟩)
      rw [hR, Finset.erase_insert_of_ne hr, Finset.card_insert_of_notMem]
      exact fun hm => hfr (Finset.mem_of_mem_erase hm)
  rcases hc with hc | hc | hc
  · obtain ⟨rc, el, rfl⟩ := Leaf.eq_rejectShrink hc
    obtain ⟨-, hΔ, hfl⟩ := rejectShrink_frame h
    exact Or.inl ⟨hfl, hΔ, rejectShrink_rungs h⟩
  · obtain ⟨r, rp, rfl⟩ := Leaf.eq_routedRung hc
    exact hrung r (Or.inr ⟨rp, rfl⟩)
  · obtain ⟨r, rfl⟩ := Leaf.eq_ladderRung hc
    exact hrung r (Or.inl rfl)

/-! ## 5. P2-ST2 with Z0: the stay set is X1, F2, E1 and Z0 (review fix 1) -/

theorem Leaf.eq_eqbHandoffZero {c : Leaf} (h : c.label = .EQB_HANDOFF_ZERO) :
    c = .eqbHandoffZero := by
  cases c <;> first | rfl | simp [Leaf.label] at h

/-- **The Z0 frame** (S:11531-11534, S:11598-11608; EQ-3): an `EQB_HANDOFF_ZERO` major keeps the
radius and the restoration book, and leaves the rung set EMPTY: it passed the optimal answer,
which cleared `retry_rungs_used` at S:11532 before the hand-off test at S:11602 (review fix 1:
Z0 does not preserve the rung set, it clears it). MODEL statement; tolerance gaps as in the
module header. -/
theorem eqbHandoffZero_frame {cfg : Cfg} {O : Oracles σ} {s s' : DState σ}
    (h : Major cfg O .eqbHandoffZero s (.cont s')) :
    s'.Δ = s.Δ ∧ s'.rungs = ∅ ∧ s'.book = s.book := by
  obtain ⟨a, -, -, -, -, -, ho⟩ := major_eqbHandoffZero_iff.mp h
  simp only [Outcome.cont.injEq] at ho
  subst ho
  exact ⟨(optS_frame (cfg := cfg) (a := a)).Δ, rfl, (optS_frame (cfg := cfg) (a := a)).book⟩

/-- The number of `EQB_HANDOFF_ZERO` majors among the first `N` leaves. -/
theorem z0Count_succ (leaf : ℕ → Leaf) (k : ℕ) :
    ((Finset.range (k + 1)).filter (fun j => (leaf j).label = .EQB_HANDOFF_ZERO)).card =
      ((Finset.range k).filter (fun j => (leaf j).label = .EQB_HANDOFF_ZERO)).card +
        (if (leaf k).label = .EQB_HANDOFF_ZERO then 1 else 0) := by
  rw [Finset.card_filter, Finset.card_filter, Finset.sum_range_succ]

/-- **P2-ST2 with Z0, the counted form** (design §3d, finding 2; review fix 1). Every run of
continuing `REJECT_SHRINK` / `ROUTED_RUNG` / `LADDER_RUNG` / `EQB_HANDOFF_ZERO` majors from
`seq 0` has length
`N ≤ 4·(⌊log₂(Δeff/Δmin)⌋₊ + [Δ₀ = ⊤] + Z) + 3`,
where `Z` is the number of `EQB_HANDOFF_ZERO` majors in the run and `Δeff = effRadius cfg Δ₀`
is the effective start radius (`stay_run_bounded_sharp`). Count: Z0 (S:11598-11608) moves
neither `x` nor the radius, and clears the rung set through the optimal answer before it
(S:11531-11534, `eqbHandoffZero_frame`), so each Z0 restarts the rung budget: it costs one major
plus at most three fresh non-shrink rungs after it, the cost of one halving. No hypothesis bounds
`Z` here; `z0_at_most_once` bounds it by one under EQ-9. Needs `Δmax < ⊤`. TOLERANCE GAP FP-1
(PROCESS rule 7): the halving is EXACT ℝ arithmetic; in IEEE the floor test and the shrink read
the same product `Δ·0.5` (FP-1), exact in the normal range. Other gaps: ℝ width (FP-11), ℝ `h`
(FP-9), NaN fails every comparison (FP-15), `FunnelStrategy` only, production build only.
SATISFIABLE: the hypothesis constrains only the prefix `k < N`; witnesses `p2_stay` (`N = 2`, an
X1 and a rung, `Z = 0`) and `p2_stay_z0` (`N = 1`, a Z0, `Z = 1`) in `SqpDriverP2Model`. MODEL
statement. -/
theorem stay_run_bounded_count {cfg : Cfg} {O : Oracles σ} (hv : cfg.Valid)
    (hΔmax : cfg.Δmax < ⊤) (seq : ℕ → DState σ) (leaf : ℕ → Leaf) :
    ∀ N, (∀ k < N, Major cfg O (leaf k) (seq k) (.cont (seq (k + 1))) ∧
        ((leaf k).label = .REJECT_SHRINK ∨ (leaf k).label = .ROUTED_RUNG ∨
          (leaf k).label = .LADDER_RUNG ∨ (leaf k).label = .EQB_HANDOFF_ZERO)) →
      N ≤ 4 * (⌊Real.logb 2 (effRadius cfg (seq 0).Δ / cfg.Δmin)⌋₊ +
        (if (seq 0).Δ = ⊤ then 1 else 0) +
        ((Finset.range N).filter (fun k => (leaf k).label = .EQB_HANDOFF_ZERO)).card) + 3 := by
  intro N hN
  -- the potential: k + 4·budget(Δ_k) ≤ 4·budget(Δ_0) + |rungs_k \ {shrink}| + 4·Z_k
  have hinv : ∀ k ≤ N, k + 4 * halvingBudget cfg (seq k).Δ ≤
      4 * halvingBudget cfg (seq 0).Δ + ((seq k).rungs.erase .shrink).card +
        4 * ((Finset.range k).filter (fun j => (leaf j).label = .EQB_HANDOFF_ZERO)).card := by
    intro k hk
    induction k with
    | zero => simp
    | succ k ih =>
      have ih := ih (by omega)
      obtain ⟨hM, hL⟩ := hN k (by omega)
      have hcard := card_erase_shrink_le (seq k).rungs
      rw [z0Count_succ]
      by_cases hz : (leaf k).label = .EQB_HANDOFF_ZERO
      · rw [ite_eq_left hz]
        rw [Leaf.eq_eqbHandoffZero hz] at hM
        obtain ⟨hΔ, hR, -⟩ := eqbHandoffZero_frame hM
        rw [hΔ, hR]
        simp only [Finset.erase_empty, Finset.card_empty]
        omega
      · rw [ite_eq_right hz]
        have hL' : (leaf k).label = .REJECT_SHRINK ∨ (leaf k).label = .ROUTED_RUNG ∨
            (leaf k).label = .LADDER_RUNG := by
          rcases hL with h | h | h | h
          · exact Or.inl h
          · exact Or.inr (Or.inl h)
          · exact Or.inr (Or.inr h)
          · exact absurd h hz
        rcases stay_step hM hL' with ⟨hfl, hΔ, hR⟩ | ⟨hfl, hΔ, hR⟩ | ⟨hΔ, hR⟩
        · have hb := halvingBudget_shrunk hv hΔmax hfl
          rw [hΔ, hR]
          simp only [Finset.erase_empty, Finset.card_empty]
          omega
        · have hb := halvingBudget_shrunk hv hΔmax hfl
          rw [hΔ, hR]
          omega
        · rw [hΔ, ← hR]
          omega
  have := hinv N le_rfl
  have hcard := card_erase_shrink_le (seq N).rungs
  simp only [halvingBudget] at this
  omega

/-! ## 6. EQ-9: at most one Z0 per solve (review fix 1) -/

/-- **EQ-9, the equality-basis conformance of one major's answers** (`contracts/equality-basis.md`
EQ-9), read through a projection `on : σ.Eqb → Bool`, the code's `eqb.on`. The model keeps the
basis opaque (`σ.Eqb`) and records its in-loop writes and the Z0 reading as answers; this ties
them to the state's basis:
* `rebuild`: the stale rebuild's basis `a.eqbB` (S:10263-10304: `refuse_equality_basis`
  S:4801-4808, `refresh_equality_basis` S:4823-4887, `hand_off_equality_basis` S:4790-4797, the
  build-time reduce refusal S:10296-10301) is `on` only if the major-start basis was: none of
  them writes `on := true`;
* `rung`: `take_rung`'s recompute `a.eqbRung` (S:11002-11006; `recompute_after_qp_failure`
  S:4888-4899 returns at once unless `eb.on`, and `maybe_switch_off_equality_basis` S:4776-4785
  only clears it) is `on` only if the post-build basis was;
* `view`: the Z0 reading `a.eqbOn` (`st.eqb.on` at S:11602, read only on a zero step by `&&`'s
  short circuit) is `true` only if the post-build basis is `on`;
* `handOff`: Z0's basis `a.eqbZ` (`hand_off_equality_basis`, `eb.on = false` at S:4791) is off.
The one write of `on := true` is the solve start, S:6302, before the loop. `a.eqbB` and `a.dropB` are the
stale build's net effect on the basis, the B2 reduce refusal (S:10334-10339) included (since
correction 34; see `SqpDriver.lean` on `Ans.eqbB`), so the model's `on` bit is the code's, not
only an upper bound on it; every clause above is an implication on that bit. CODE-FACING HYPOTHESIS, [R] at the pin by the write census above; the replay
records `eqb.on` per major (EQ-9's assert column). -/
structure EqbConform (on : σ.Eqb → Bool) (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop where
  rebuild : (preludeState cfg s a).stale = true → on a.eqbB = true → on s.eqb = true
  rung : ∀ b, a.eqbRung = some b → on b = true →
    on (buildState (preludeState cfg s a) a).eqb = true
  view : ZeroStep cfg (qsE a) → a.eqbOn = true → on (dispS cfg s a).eqb = true
  handOff : ZeroStep cfg (qsE a) ∧ a.eqbOn = true ∧ a.eqbSuspect = true → on a.eqbZ = false

/-- **A conforming major**: some answers admitted by `AnsOk`, with restoration answers admitted
at the path's request, realize it through `runMajor`, and their equality-basis readings and
writes conform (EQ-9). It is a `Major` (`MajorEqb.major`). -/
def MajorEqb (on : σ.Eqb → Bool) (cfg : Cfg) (O : Oracles σ) (c : Leaf) (s : DState σ)
    (r : Outcome σ) : Prop :=
  ∃ a ra, AnsOk cfg O s a ∧ RestoAnsOk cfg O s a ra ∧ runMajor cfg a ra s = (c, r) ∧
    EqbConform on cfg s a

/-- A conforming major is a major (`runMajor_sound`; `hq : QP_14 O` dropped as unused,
2026-12-18). -/
theorem MajorEqb.major {on : σ.Eqb → Bool} {cfg : Cfg} {O : Oracles σ} {c : Leaf}
    {s : DState σ} {r : Outcome σ} (h : MajorEqb on cfg O c s r) :
    Major cfg O c s r := by
  obtain ⟨a, ra, hok, hra, he, -⟩ := h
  have := runMajor_sound hok hra
  rw [he] at this
  exact this

theorem seedState_eqb (q : DState σ) : (seedState cfg q).eqb = q.eqb := by
  unfold seedState
  split_ifs <;> rfl

theorem watchState_eqb (r : Rd) (q : DState σ) : (watchState cfg r q).eqb = q.eqb := by
  unfold watchState
  split
  · rfl
  · dsimp only; split_ifs <;> rfl

theorem preludeState_eqb : (preludeState cfg s a).eqb = s.eqb := by
  unfold preludeState
  dsimp only
  split <;> simp only [watchState_eqb, seedState_eqb]

theorem buildState_eqb (q : DState σ) :
    (buildState q a).eqb = if q.stale = true then a.eqbB else q.eqb := by
  unfold buildState
  dsimp only
  split <;> split_ifs <;> rfl

/-- The basis after the build is `on` only if the major-start basis was (EQ-9 `rebuild`). -/
theorem buildState_eqb_on {on : σ.Eqb → Bool} (hc : EqbConform on cfg s a)
    (h : on (buildState (preludeState cfg s a) a).eqb = true) : on s.eqb = true := by
  rw [buildState_eqb] at h
  split_ifs at h with hst
  · exact hc.rebuild hst h
  · rwa [preludeState_eqb] at h

/-- The restoration shell never writes the requester's basis. -/
theorem restoStep_eqb {q : DState σ} {o₁ o₂ : SubOut σ} :
    (restoStep cfg q o₁ o₂).st.eqb = q.eqb := by
  by_cases h : RefuseEntry cfg q false ∨ RefuseBudget cfg q
  · rw [restoStep_refuse h]; rfl
  · rw [not_or] at h
    obtain ⟨q', o, x, hq, he⟩ := restoStep_admitted (o₁ := o₁) (o₂ := o₂) h.1 h.2
    rcases hq with ⟨rfl, -⟩ | ⟨rfl, -⟩ <;>
    rcases he with ⟨-, -, he⟩ | he <;> rw [he] <;>
    simp [RestoResult.st, resumeState, exitState, admitState] <;> split <;>
    split_ifs <;> simp

theorem restoOutcome_cont_eqb {arm : FinishArm} {res : RestoResult σ} {s' : DState σ}
    (h : restoOutcome a arm res = .cont s') : s'.eqb = res.st.eqb := by
  cases res <;> simp only [restoOutcome, reduceCtorEq] at h
  simp only [Outcome.cont.injEq] at h
  subst h
  rfl

theorem takeRung_eqb (r : Rung) (q : QpOut σ) (e : Option σ.Eqb) (X : DState σ) :
    (takeRung cfg r q e X).eqb = (match e with | some b => b | none => X.eqb) := by
  unfold takeRung; dsimp only; cases r <;> cases e <;> simp

theorem brVerdict_ne_z0 : brVerdict cfg s a ≠ .z0 := by
  unfold brVerdict; split_ifs <;> (try split) <;> simp

theorem brFail_ne_z0 : brFail cfg s a ≠ .z0 := by
  unfold brFail brRoute brNF; split_ifs <;> (try split) <;> (try split_ifs) <;> simp

theorem brLad_ne_z0 : brLad cfg s a ≠ .z0 := by
  unfold brLad; split_ifs <;> simp

theorem brSub_ne_z0 : brSub cfg s a ≠ .z0 := by
  unfold brSub; split <;> (try split) <;> (try split_ifs) <;> simp

/-- The cascade selects Z0 only through its guard (S:11602). -/
theorem branch_z0 (h : branch cfg a s = .z0) :
    ZeroStep cfg (qsE a) ∧ a.eqbOn = true ∧ a.eqbSuspect = true := by
  have hpast : brPast cfg s a = .z0 →
      ZeroStep cfg (qsE a) ∧ a.eqbOn = true ∧ a.eqbSuspect = true := by
    intro hp
    unfold brPast at hp
    split_ifs at hp
    · unfold brOpt at hp
      split_ifs at hp with hz
      · exact hz
      · exact absurd hp brVerdict_ne_z0
    · exact absurd hp brFail_ne_z0
  unfold branch at h
  split_ifs at h
  · unfold brQp at h
    split_ifs at h
    · exact hpast h
    · exact absurd h brLad_ne_z0
    · exact hpast h
  · exact absurd h brSub_ne_z0
  · split at h
    · split_ifs at h
    · simp at h

/-- Where each continuing leaf's basis comes from: the post-build basis `bE`. -/
theorem dispS_eqb : (dispS cfg s a).eqb = (buildState (preludeState cfg s a) a).eqb := by
  simp only [dispS, dispatchState, preDispS, qpState]

theorem optS_eqb : (optS cfg s a).eqb = (buildState (preludeState cfg s a) a).eqb := by
  simp only [optS, optState, dispS_eqb]

theorem routedState_eqb : (routedState cfg s a).eqb = (buildState (preludeState cfg s a) a).eqb := by
  simp only [routedState, dispS_eqb]

theorem shrinkState_eqb : (shrinkState cfg s a).eqb = (buildState (preludeState cfg s a) a).eqb := by
  simp only [shrinkState, rejS, optS_eqb]

theorem rejS_eqb : (rejS cfg s a).eqb = (buildState (preludeState cfg s a) a).eqb := by
  simp only [rejS, optS_eqb]

theorem x3State_eqb : (x3State cfg s a).eqb = (buildState (preludeState cfg s a) a).eqb := by
  simp only [x3State, optS_eqb]

theorem contState_eqb (X : DState σ) : (contState X a).eqb = X.eqb := by
  simp only [contState]

theorem rollbackState_eqb (r : Snap σ) (b : σ.Best) (X : DState σ) :
    (rollbackState cfg r b X).eqb = X.eqb := by
  simp only [rollbackState]

theorem commitState_eqb (X : DState σ) (xC : Vec σ.n) (sd : σ.Seed) (fl bd : Bool) (c : JCtx)
    (fe : Bool) (F : FunnelSt) : (commitState cfg X a xC sd fl bd c fe F).eqb = X.eqb := by
  simp only [commitState]

theorem ite_term_cont {p : Prop} [Decidable p] {arm : FinishArm} {t X s' : DState σ}
    (h : (if p then Outcome.term arm t else .cont X) = .cont s') : s' = X := by
  split_ifs at h
  cases h
  rfl

/-- **EQ-9 along one major.** For a conforming major that continues to `s'`: the basis is `on`
after it only if it was `on` before (no in-loop write turns `on` back on), and a Z0 major starts
with the basis `on` and ends with it off. MODEL statement under the EQ-9 hypothesis. TOLERANCE
GAPS (PROCESS rule 7): the statement is Boolean bookkeeping; the routing it rests on carries the
model's gaps: the zero-step test `ZeroStep` over ℝ (FP-7), NaN fails every comparison
(FP-15), `FunnelStrategy` only, production build only (`hand_off_enabled = true`). -/
theorem eqb_on_step {on : σ.Eqb → Bool} {ra : RestoAns σ} {c : Leaf} {s' : DState σ}
    (hc : EqbConform on cfg s a) (h : runMajor cfg a ra s = (c, .cont s')) :
    (on s'.eqb = true → on s.eqb = true) ∧
      (c = .eqbHandoffZero → on s.eqb = true ∧ on s'.eqb = false) := by
  have hB : on (buildState (preludeState cfg s a) a).eqb = true → on s.eqb = true :=
    buildState_eqb_on hc
  have hR : ∀ X : DState σ, X.eqb = (buildState (preludeState cfg s a) a).eqb →
      on (match a.eqbRung with | some b => b | none => X.eqb) = true → on s.eqb = true := by
    intro X hX hon
    rcases hr : a.eqbRung with _ | b <;> simp only [hr] at hon
    · exact hB (hX ▸ hon)
    · exact hB (hc.rung b hr hon)
  unfold runMajor at h
  generalize hbr : branch cfg a s = br at h
  cases br <;> simp only [finish, Prod.mk.injEq] at h <;> obtain ⟨rfl, ho⟩ := h
  case n1 =>
    simp only [Outcome.cont.injEq] at ho; subst ho
    rw [contState_eqb, rollbackState_eqb]
    exact ⟨id, fun h => by cases h⟩
  case n2 =>
    simp only [Outcome.cont.injEq] at ho; subst ho
    rw [contState_eqb, rollbackState_eqb]
    exact ⟨hB, fun h => by cases h⟩
  case e1 =>
    simp only [Outcome.cont.injEq] at ho; subst ho
    rw [contState_eqb, takeRung_eqb]
    exact ⟨hR _ dispS_eqb, fun h => by cases h⟩
  case e2 =>
    refine ⟨fun hon => hB ?_, fun h => by cases h⟩
    rw [restoOutcome_cont_eqb ho, restoStep_eqb, dispS_eqb] at hon; exact hon
  case f1 =>
    have := ite_term_cont ho; subst this
    rw [commitState_eqb]
    exact ⟨fun hon => hB (dispS_eqb ▸ hon), fun h => by cases h⟩
  case f3 =>
    refine ⟨fun hon => hB ?_, fun h => by cases h⟩
    rw [restoOutcome_cont_eqb ho, restoStep_eqb, routedState_eqb] at hon; exact hon
  case f2 =>
    simp only [Outcome.cont.injEq] at ho; subst ho
    rw [contState_eqb, takeRung_eqb]
    exact ⟨hR _ routedState_eqb, fun h => by cases h⟩
  case z0 =>
    simp only [Outcome.cont.injEq] at ho; subst ho
    have hg := branch_z0 hbr
    have hoff : on a.eqbZ = false := hc.handOff hg
    have he : (contState { optS cfg s a with eqb := a.eqbZ, haveSeed := false, stale := true }
        a).eqb = a.eqbZ := by simp only [contState]
    rw [he, hoff]
    refine ⟨fun hon => (Bool.false_ne_true hon).elim, fun _ => ⟨?_, rfl⟩⟩
    have hv := hc.view hg.1 hg.2.1
    rw [dispS_eqb] at hv
    exact hB hv
  case x1 =>
    simp only [Outcome.cont.injEq] at ho; subst ho
    rw [contState_eqb, shrinkState_eqb]
    exact ⟨hB, fun h => by cases h⟩
  case x2 =>
    refine ⟨fun hon => hB ?_, fun h => by cases h⟩
    rw [restoOutcome_cont_eqb ho, restoStep_eqb, rejS_eqb] at hon; exact hon
  case x3 =>
    refine ⟨fun hon => hB ?_, fun h => by cases h⟩
    rw [restoOutcome_cont_eqb ho, restoStep_eqb, x3State_eqb] at hon; exact hon
  case acc =>
    have := ite_term_cont ho; subst this
    rw [commitState_eqb]
    exact ⟨fun hon => hB (optS_eqb ▸ hon), fun h => by cases h⟩
  all_goals exact absurd ho (by simp)

/-- **P2-ST2 with Z0, at most one Z0 per solve** (review fix 1; EQ-9). Along any run of
continuing conforming majors (`MajorEqb`, whatever their leaves), at most one is
`EQB_HANDOFF_ZERO`. Reason: the basis's `on` bit never turns back on inside the loop, Z0 fires
only with it on, and Z0's hand-off turns it off (`eqb_on_step`); the one write of `on := true`
is the solve start S:6302, before the first major. MODEL statement under the CODE-FACING
hypothesis EQ-9 (`EqbConform`, [R] at the pin by its write census, asserted by the replay);
TOLERANCE GAPS (PROCESS rule 7): the count is Boolean bookkeeping; the routing it rests on
carries the model's gaps: the zero-step test `ZeroStep` over ℝ (FP-7), NaN fails every
comparison (FP-15), `FunnelStrategy` only, production build only (`hand_off_enabled = true`; the
`disable_hand_off` seam is excluded). SATISFIABLE: witness `p2_z0_once` (a Z0, then the
zero-step commit at the same iterate, `SqpDriverP2Model`). -/
theorem z0_at_most_once {cfg : Cfg} {O : Oracles σ} (on : σ.Eqb → Bool) (seq : ℕ → DState σ)
    (leaf : ℕ → Leaf) (N : ℕ)
    (hrun : ∀ k < N, MajorEqb on cfg O (leaf k) (seq k) (.cont (seq (k + 1)))) :
    ((Finset.range N).filter (fun k => (leaf k).label = .EQB_HANDOFF_ZERO)).card ≤ 1 := by
  have hstep : ∀ k < N, (on (seq (k + 1)).eqb = true → on (seq k).eqb = true) ∧
      (leaf k = .eqbHandoffZero → on (seq k).eqb = true ∧ on (seq (k + 1)).eqb = false) := by
    intro k hk
    obtain ⟨a, ra, -, -, he, hc⟩ := hrun k hk
    exact eqb_on_step hc he
  have hmono : ∀ i j, i ≤ j → j ≤ N → on (seq j).eqb = true → on (seq i).eqb = true := by
    intro i j hij hjN
    induction j, hij using Nat.le_induction with
    | base => exact id
    | succ j hij ih => exact fun h => ih (by omega) ((hstep j (by omega)).1 h)
  refine Finset.card_le_one.mpr fun j hj k hk => ?_
  simp only [Finset.mem_filter, Finset.mem_range] at hj hk
  have hz : ∀ i < N, (leaf i).label = .EQB_HANDOFF_ZERO →
      on (seq i).eqb = true ∧ on (seq (i + 1)).eqb = false := fun i hi hl =>
    (hstep i hi).2 (Leaf.eq_eqbHandoffZero hl)
  by_contra hne
  rcases Nat.lt_or_gt_of_ne hne with hlt | hlt
  · have h1 := (hz j hj.1 hj.2).2
    have h2 := hmono (j + 1) k (by omega) hk.1.le (hz k hk.1 hk.2).1
    rw [h1] at h2; cases h2
  · have h1 := (hz k hk.1 hk.2).2
    have h2 := hmono (k + 1) j (by omega) hj.1.le (hz j hj.1 hj.2).1
    rw [h1] at h2; cases h2

/-- **P2-ST2, the stay run is bounded, sharp form** (design §3d, finding 2; decided
2026-12-16; RESTATED in review fix 1, `contracts/README.md` correction 27: the stay set includes
Z0; reviewed 2026-12-16). Every run of continuing conforming `REJECT_SHRINK` / `ROUTED_RUNG` /
`LADDER_RUNG` / `EQB_HANDOFF_ZERO` majors from `seq 0` has length
`N ≤ 4·(⌊log₂(Δeff/Δmin)⌋₊ + [Δ₀ = ⊤]) + 7`,
where `Δ₀ = (seq 0).Δ` and `Δeff = effRadius cfg Δ₀` is the EFFECTIVE START RADIUS: `Δ₀` when
finite, `Δmax` when `Δ₀ = +∞` (`shrunk_radius` sends `+∞` to `Δmax`, S:12627-12629); the extra
`[Δ₀ = ⊤]` term is the halving from `+∞` to `Δmax`. Count: `A ≤ ⌊log₂(Δeff/Δmin)⌋₊ + [Δ₀ = ⊤]`
halvings (each needs `Δ/2 ≥ Δmin`, S:12623-12625, hence the FLOOR of the log), at most three
non-shrink rungs between two clears of the rung set (QP-13: four rungs, S:1339-1364), where X1
and Z0 both clear it through the optimal answer before them (S:11531-11534); X1 halves, Z0 does
not and fires at most once (`z0_at_most_once`, EQ-9), so `N ≤ 4·A + 3 + 4`
(`stay_run_bounded_count` with `Z ≤ 1`). Needs `Δmax < ⊤` (the liveness finding, condition 5)
(`hq : QP_14 O` dropped as unused, 2026-12-18). Restates `SqpTrustRegion.rejection_run_ends` (:219), whose premise
is false. HYPOTHESIS EQ-9 (`MajorEqb`): CODE-FACING, [R] at the pin by the write census of
`EqbConform`, asserted by the replay; without it the model allows a Z0 at every major and no
bound holds (the Z0 reading is a recorded answer). TOLERANCE GAP FP-1 (PROCESS rule 7): the
halving is EXACT ℝ arithmetic; in IEEE the floor test and the shrink read the same product
`Δ·0.5` (FP-1), exact in the normal range, so the count is the code's count up to that gap. Other
gaps: ℝ width (FP-11), ℝ `h` (FP-9), NaN fails every comparison (FP-15), `FunnelStrategy` only,
production build only. SATISFIABLE: the hypothesis constrains only the prefix `k < N`; witness
`p2_stay_z0` (`N = 1`, a Z0, `SqpDriverP2Model`). The total run is also bounded by the budget
clock, `cont_run_length_le`. MODEL statement. -/
theorem stay_run_bounded_sharp {cfg : Cfg} {O : Oracles σ} (hv : cfg.Valid)
    (hΔmax : cfg.Δmax < ⊤) (on : σ.Eqb → Bool) (seq : ℕ → DState σ)
    (leaf : ℕ → Leaf) :
    ∀ N, (∀ k < N, MajorEqb on cfg O (leaf k) (seq k) (.cont (seq (k + 1))) ∧
        ((leaf k).label = .REJECT_SHRINK ∨ (leaf k).label = .ROUTED_RUNG ∨
          (leaf k).label = .LADDER_RUNG ∨ (leaf k).label = .EQB_HANDOFF_ZERO)) →
      N ≤ 4 * (⌊Real.logb 2 (effRadius cfg (seq 0).Δ / cfg.Δmin)⌋₊ +
        (if (seq 0).Δ = ⊤ then 1 else 0)) + 7 := by
  intro N hN
  have h := stay_run_bounded_count hv hΔmax seq leaf N
    (fun k hk => ⟨(hN k hk).1.major, (hN k hk).2⟩)
  have hz := z0_at_most_once on seq leaf N (fun k hk => (hN k hk).1)
  omega

/-- **P2-ST2, the stay run is bounded** (design §3d, finding 2; the approved statement, with the
bound IN THE STATEMENT by the decision of 2026-12-16; RESTATED in review fix 1,
`contracts/README.md` correction 27: Z0 joins the stay set and the constant moves from `+2` to
`+3`; reviewed 2026-12-16). Every run of
continuing conforming `REJECT_SHRINK` / `ROUTED_RUNG` / `LADDER_RUNG` / `EQB_HANDOFF_ZERO`
majors from `seq 0` has length
`N ≤ 5·(⌈log₂(Δeff/Δmin)⌉₊ + 3)`,
where `Δeff = effRadius cfg (seq 0).Δ` is the EFFECTIVE START RADIUS: the start radius when
finite, `Δmax` when the run starts at `+∞` (`shrunk_radius` sends `+∞` to `Δmax`,
S:12627-12629). Derived from `stay_run_bounded_sharp`
(`4·(⌊·⌋₊ + [Δ₀ = ⊤]) + 7 ≤ 5·(⌈·⌉₊ + 3)`). Needs `Δmax < ⊤` (the liveness finding, condition
5) (`hq : QP_14 O` dropped as unused, 2026-12-18). Restates `SqpTrustRegion.rejection_run_ends` (:219). HYPOTHESIS EQ-9 (`MajorEqb`):
CODE-FACING, [R] at the pin, asserted by the replay (see `stay_run_bounded_sharp`). TOLERANCE GAP
FP-1 (PROCESS rule 7): the halving is EXACT ℝ arithmetic; in IEEE the floor test and the shrink
read the same product `Δ·0.5` (FP-1), exact in the normal range. Other gaps: ℝ width (FP-11),
ℝ `h` (FP-9), NaN fails every comparison (FP-15), `FunnelStrategy` only, production build only.
SATISFIABLE: the hypothesis constrains only the prefix `k < N` of `seq` and `leaf`; witness
`p2_stay_z0` (`N = 1`). MODEL statement. -/
theorem stay_run_bounded {cfg : Cfg} {O : Oracles σ} (hv : cfg.Valid) (hΔmax : cfg.Δmax < ⊤)
    (on : σ.Eqb → Bool) (seq : ℕ → DState σ) (leaf : ℕ → Leaf) :
    ∀ N, (∀ k < N, MajorEqb on cfg O (leaf k) (seq k) (.cont (seq (k + 1))) ∧
        ((leaf k).label = .REJECT_SHRINK ∨ (leaf k).label = .ROUTED_RUNG ∨
          (leaf k).label = .LADDER_RUNG ∨ (leaf k).label = .EQB_HANDOFF_ZERO)) →
      N ≤ 5 * (⌈Real.logb 2 (effRadius cfg (seq 0).Δ / cfg.Δmin)⌉₊ + 3) := by
  intro N hN
  have h := stay_run_bounded_sharp hv hΔmax on seq leaf N hN
  have hfc := Nat.floor_le_ceil (Real.logb 2 (effRadius cfg (seq 0).Δ / cfg.Δmin))
  have ht : (if (seq 0).Δ = ⊤ then 1 else 0) ≤ 1 := by split_ifs <;> omega
  omega

/-! ## 7. P2-SE1: the corrected `hforce'` -/

/-- **CONDITIONAL SCHEMA. P2-SE1: a route of elastic rejects ends in a restoration request or a
floor exit, with the book frozen** (design §3c, finding 3). `hroute` is the HYPOTHESIS: it is the
N1 "route stays an elastic reject" half, EMPIRICAL and ORACLE-DEPENDENT (the EL NOT-promised list
of `contracts/elastic-ladder.md`); nothing in the model proves it, and this theorem is not
"closed" or "proved for the solver" (PROCESS rule 3). Given it, and `hlink` (each X1 major of the
route continues to the next state), the route reaches a `FLOOR_EXIT_REJECT` (T13, the floor exit)
or a `FLOOR_RESTORATION` (X2, the request) at some `k`, every earlier major is an X1, and the
restoration book at `k` is the book at `0`. Restates `SqpElastic.elastic_trigger_floor_equivalent`
(:262): `hfrozen` (:268) is discharged (`rejectShrink_frame`), `hforce` (:266) is replaced by
`request ∨ floorExit`; the admissibility conclusion follows from the book equality. The QP
infeasibility persistence stays with `infeasible_persists_under_shrink`. Termination of the route
is `stay_run_bounded_count` (the route has no Z0, so no conformance is needed): `Δmax < ⊤` is
needed only for a route starting at `Δ = +∞`. TOLERANCE GAPS
(PROCESS rule 7): exact ℝ halving (FP-1), ℝ width (FP-11), ℝ `h` (FP-9), NaN fails every
comparison (FP-15), `FunnelStrategy` only, production build only. SATISFIABLE (correction 26
audit): `seq` and `leaf` are infinite sequences, but `hroute` constrains only the X1 prefix and
the first major after it, and `hlink` only the X1 majors, so any finite route, extended
arbitrarily, satisfies them. Witnesses (`SqpDriverP2Model`), one per conclusion: `p2_se1` (an X1
at `+∞`, then `FLOOR_RESTORATION`, the request) and `p2_se1_floorExit` (an X1 at `+∞`, then
`FLOOR_EXIT_REJECT`, the floor exit); on both, `hroute` holds by construction of the two-major
route, which says nothing about the code. MODEL statement. -/
theorem se1_request_or_floorExit {cfg : Cfg} {O : Oracles σ} (hv : cfg.Valid)
    (hΔmax : cfg.Δmax < ⊤) (seq : ℕ → DState σ) (leaf : ℕ → Leaf)
    (hroute : ∀ k, (∀ j < k, (leaf j).label = .REJECT_SHRINK) →
      ((leaf k).label = .REJECT_SHRINK ∨ (leaf k).label = .FLOOR_EXIT_REJECT ∨
        (leaf k).label = .FLOOR_RESTORATION) ∧ ∃ r, Major cfg O (leaf k) (seq k) r)
    (hlink : ∀ k, (leaf k).label = .REJECT_SHRINK →
      Major cfg O (leaf k) (seq k) (.cont (seq (k + 1)))) :
    ∃ k, ((leaf k).label = .FLOOR_EXIT_REJECT ∨ (leaf k).label = .FLOOR_RESTORATION) ∧
      (∀ j < k, (leaf j).label = .REJECT_SHRINK) ∧ (seq k).book = (seq 0).book := by
  -- some major leaves the X1 set: otherwise every prefix is a stay run, unbounded
  have hex : ∃ k, (leaf k).label ≠ .REJECT_SHRINK := by
    by_contra hn'
    have hn : ∀ k, (leaf k).label = .REJECT_SHRINK := fun k => by_contra fun h => hn' ⟨k, h⟩
    set B := 4 * (⌊Real.logb 2 (effRadius cfg (seq 0).Δ / cfg.Δmin)⌋₊ +
      (if (seq 0).Δ = ⊤ then 1 else 0)) + 3
    have h0 : ((Finset.range (B + 1)).filter
        (fun k => (leaf k).label = .EQB_HANDOFF_ZERO)).card = 0 := by
      rw [Finset.card_eq_zero, Finset.filter_eq_empty_iff]
      intro k _ hk
      rw [hn k] at hk
      cases hk
    have := stay_run_bounded_count hv hΔmax seq leaf (B + 1)
      (fun k _ => ⟨hlink k (hn k), Or.inl (hn k)⟩)
    omega
  refine ⟨Nat.find hex, ?_, fun j hj => not_not.mp (Nat.find_min hex hj), ?_⟩
  · have hpre : ∀ j < Nat.find hex, (leaf j).label = .REJECT_SHRINK :=
      fun j hj => not_not.mp (Nat.find_min hex hj)
    rcases (hroute _ hpre).1 with h | h | h
    · exact absurd h (Nat.find_spec hex)
    · exact Or.inl h
    · exact Or.inr h
  · have hbook : ∀ j ≤ Nat.find hex, (seq j).book = (seq 0).book := by
      intro j hj
      induction j with
      | zero => rfl
      | succ j ih =>
        have hl : (leaf j).label = .REJECT_SHRINK := not_not.mp (Nat.find_min hex (by omega))
        obtain ⟨rc, el, he⟩ := Leaf.eq_rejectShrink hl
        have hM := hlink j hl
        rw [he] at hM
        rw [(rejectShrink_frame hM).1, ih (by omega)]
    exact hbook _ le_rfl

end

end SqpDriver

end GlobalizationProofs
