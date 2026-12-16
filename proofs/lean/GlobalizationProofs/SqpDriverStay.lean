import GlobalizationProofs.SqpDriverRadiusBook

/-!
# The SQP driver transition model, P2-ST2 and P2-SE1 (pin ef0cc6796)

Status: **P2. UNREVIEWED** (PROCESS rule 2). Code pin `ef0cc6796` (tag `v0.2.0`). The
statements are those of `proofs/lean/notes/sqp-driver-p1p2-statements.md` §4, as approved, with
the lead's rulings of 2026-12-16: `stay_run_bounded` carries its bound IN THE STATEMENT (not
`∃ B`), and is derived from the sharper `stay_run_bounded_sharp`; both name the effective start
radius `effRadius` explicitly.

## P2-ST2. Corrected floor routing with bounded rungs (design §3d, finding 2)

`rung_step` (the writes of a rung leaf, E1 or F2), `rung_fresh`, `rung_at_floor`,
`stay_step`, `halvingBudget_shrunk`, `stay_run_bounded_sharp`, `stay_run_bounded`.
`SqpTrustRegion.rejection_run_ends` (:219) assumed "the only non-exiting outcome halves the
radius"; that premise is false (finding 2). The model's actual stay set at one iterate is X1
(`REJECT_SHRINK`), F2 (`ROUTED_RUNG`) and E1 (`LADDER_RUNG`): the continuing leaves that do not
move `x`. Every run of them is finite, with an explicit bound.

The count (code facts, S:1316-1341, S:10816, S:11381, S:12448-12454; TRH:27): the shrink factor
is `0.5`; there are four rungs (QP-13), each fresh at its iterate; X1 halves the radius and, via
the optimal answer before it (S:11380-11383), clears the rung set; a shrink rung halves the
radius; a non-shrink rung keeps it and adds a fresh rung other than `shrink`, of which there are
three. A halving needs `Δ/2 ≥ Δmin` (the floor test), so a finite start `Δ₀` admits at most
`⌊log₂(Δ₀/Δmin)⌋₊` halvings, and a start at `+∞` one more (the first shrink lands at `Δmax`). With
`A` halvings, the run has at most `3·(A + 1)` non-shrink rungs, so `N ≤ 4·A + 3`.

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

/-- **The writes of a rung leaf** (E1 `LADDER_RUNG`, S:11031-11061; F2 `ROUTED_RUNG`,
S:11283-11310, 11365-11369; `take_rung` S:10815-10856; `choose_retry_rung` S:1316-1341, QP-13):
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

/-- **P2-ST2, the rung is fresh** (QP-13 [R]; S:1316-1341, S:10816): a rung leaf takes a rung
not yet used at this iterate and records it. MODEL statement; tolerance gaps as in the module
header. -/
theorem rung_fresh {cfg : Cfg} {O : Oracles σ} {c : Leaf} {s s' : DState σ} {r : Rung}
    (h : Major cfg O c s (.cont s')) (hc : c = .ladderRung r ∨ ∃ rp, c = .routedRung r rp) :
    r ∉ s.rungs ∧ s'.rungs = insert r s.rungs :=
  ⟨(rung_step h hc).1, (rung_step h hc).2.1⟩

/-- **P2-ST2, the restrictive half of the corrected ST-2 set** (S:11037-11042, S:11310-11319;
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

/-- **P2-SE1, the X1 frame** (S:11790-11870; FP-1; the QP-9 [R] census): a `REJECT_SHRINK` major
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

/-- **The X1 rung clear** (S:11380-11383): a `REJECT_SHRINK` major passed the optimal answer,
which cleared the rung set. The companion of `rejectShrink_frame` the stay count needs. MODEL
statement; tolerance gaps as in the module header. -/
theorem rejectShrink_rungs {cfg : Cfg} {O : Oracles σ} {rc : Cause} {el : Bool}
    {s s' : DState σ} (h : Major cfg O (.rejectShrink rc el) s (.cont s')) : s'.rungs = ∅ := by
  obtain ⟨a, -, -, -, -, -, -, ho⟩ := major_rejectShrink_iff.mp h
  simp only [Outcome.cont.injEq] at ho
  subst ho
  rfl

/-- **P2-SE1, the floor split of the reject branch** (S:11830; FP-1): a reject on the optimal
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
`shrunk_radius` sends `+∞` to `Δmax` (S:12452-12454; TRH:27). Read under `Δmax < ⊤`, where the
inner default `0` is never taken. -/
def effRadius (cfg : Cfg) (Δ : Radius) : ℝ := WithTop.untopD (WithTop.untopD 0 cfg.Δmax) Δ

/-- The halving budget of a radius: `⌊log₂(effRadius/Δmin)⌋₊`, plus one at `+∞` (the first
shrink, to `Δmax`). -/
def halvingBudget (cfg : Cfg) (Δ : Radius) : ℕ :=
  ⌊Real.logb 2 (effRadius cfg Δ / cfg.Δmin)⌋₊ + (if Δ = ⊤ then 1 else 0)

/-- **A halving spends one unit of the budget** (S:12448-12454; FP-1): off the floor,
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

/-- **One stay major** (X1, F2, E1): a halving off the floor that clears the rung set (X1), a
halving that keeps the non-shrink rungs (a shrink rung), or a kept radius with one more
non-shrink rung (QP-13). MODEL statement; tolerance gaps as in the module header. -/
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

/-- **P2-ST2, the stay run is bounded, sharp form** (design §3d, finding 2; lead ruling
2026-12-16). Every run of continuing `REJECT_SHRINK` / `ROUTED_RUNG` / `LADDER_RUNG` majors from
`seq 0` has length
`N ≤ 4·(⌊log₂(Δeff/Δmin)⌋₊ + [Δ₀ = ⊤]) + 3`,
where `Δ₀ = (seq 0).Δ` and `Δeff = effRadius cfg Δ₀` is the EFFECTIVE START RADIUS: `Δ₀` when
finite, `Δmax` when `Δ₀ = +∞` (`shrunk_radius` sends `+∞` to `Δmax`, S:12452-12454); the extra
`[Δ₀ = ⊤]` term is the halving from `+∞` to `Δmax`. Count: `A ≤ ⌊log₂(Δeff/Δmin)⌋₊ + [Δ₀ = ⊤]`
halvings (each needs `Δ/2 ≥ Δmin`, S:12448-12450, hence the FLOOR of the log), at most three
non-shrink rungs between two X1 clears (QP-13: four rungs, S:1316-1341; X1 clears the set through
the optimal answer before it, S:11380-11383), so `N ≤ 4·A + 3`. Needs `Δmax < ⊤` (the liveness
finding, condition 5). Restates `SqpTrustRegion.rejection_run_ends` (:219), whose premise is
false. TOLERANCE GAP FP-1 (PROCESS rule 7): the halving is EXACT ℝ arithmetic; in IEEE the floor
test and the shrink read the same product `Δ·0.5` (FP-1), exact in the normal range, so the count
is the code's count up to that gap. Other gaps: ℝ width (FP-11), ℝ `h` (FP-9), NaN fails every
comparison (FP-15), `FunnelStrategy` only, production build only. SATISFIABLE (correction 26
audit): `seq` and `leaf` are infinite sequences, but the hypothesis constrains only the prefix
`k < N`; witness `p2_stay` (`N = 2`, `SqpDriverP2Model`). The total run is also bounded by the
budget clock, `cont_run_length_le`. MODEL statement. -/
theorem stay_run_bounded_sharp {cfg : Cfg} {O : Oracles σ} (hv : cfg.Valid)
    (hΔmax : cfg.Δmax < ⊤) (seq : ℕ → DState σ) (leaf : ℕ → Leaf) :
    ∀ N, (∀ k < N, Major cfg O (leaf k) (seq k) (.cont (seq (k + 1))) ∧
        ((leaf k).label = .REJECT_SHRINK ∨ (leaf k).label = .ROUTED_RUNG ∨
          (leaf k).label = .LADDER_RUNG)) →
      N ≤ 4 * (⌊Real.logb 2 (effRadius cfg (seq 0).Δ / cfg.Δmin)⌋₊ +
        (if (seq 0).Δ = ⊤ then 1 else 0)) + 3 := by
  intro N hN
  -- the potential: k + 4·budget(Δ_k) ≤ 4·budget(Δ_0) + |rungs_k \ {shrink}|
  have hinv : ∀ k ≤ N, k + 4 * halvingBudget cfg (seq k).Δ ≤
      4 * halvingBudget cfg (seq 0).Δ + ((seq k).rungs.erase .shrink).card := by
    intro k hk
    induction k with
    | zero => omega
    | succ k ih =>
      have ih := ih (by omega)
      obtain ⟨hM, hL⟩ := hN k (by omega)
      have hcard := card_erase_shrink_le (seq k).rungs
      rcases stay_step hM hL with ⟨hfl, hΔ, hR⟩ | ⟨hfl, hΔ, hR⟩ | ⟨hΔ, hR⟩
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

/-- **P2-ST2, the stay run is bounded** (design §3d, finding 2; the approved statement, with the
bound IN THE STATEMENT by the lead's ruling of 2026-12-16). Every run of continuing
`REJECT_SHRINK` / `ROUTED_RUNG` / `LADDER_RUNG` majors from `seq 0` has length
`N ≤ 5·(⌈log₂(Δeff/Δmin)⌉₊ + 2)`,
where `Δeff = effRadius cfg (seq 0).Δ` is the EFFECTIVE START RADIUS: the start radius when
finite, `Δmax` when the run starts at `+∞` (`shrunk_radius` sends `+∞` to `Δmax`,
S:12452-12454). Derived from `stay_run_bounded_sharp`
(`4·(⌊·⌋₊ + [Δ₀ = ⊤]) + 3 ≤ 5·(⌈·⌉₊ + 2)`). Needs `Δmax < ⊤` (the liveness finding, condition
5). Restates `SqpTrustRegion.rejection_run_ends` (:219). TOLERANCE GAP FP-1 (PROCESS rule 7): the
halving is EXACT ℝ arithmetic; in IEEE the floor test and the shrink read the same product
`Δ·0.5` (FP-1), exact in the normal range. Other gaps: ℝ width (FP-11), ℝ `h` (FP-9), NaN fails
every comparison (FP-15), `FunnelStrategy` only, production build only. SATISFIABLE (correction
26 audit): the hypothesis constrains only the prefix `k < N` of `seq` and `leaf`; witness
`p2_stay` (`N = 2`). MODEL statement. -/
theorem stay_run_bounded {cfg : Cfg} {O : Oracles σ} (hv : cfg.Valid) (hΔmax : cfg.Δmax < ⊤)
    (seq : ℕ → DState σ) (leaf : ℕ → Leaf) :
    ∀ N, (∀ k < N, Major cfg O (leaf k) (seq k) (.cont (seq (k + 1))) ∧
        ((leaf k).label = .REJECT_SHRINK ∨ (leaf k).label = .ROUTED_RUNG ∨
          (leaf k).label = .LADDER_RUNG)) →
      N ≤ 5 * (⌈Real.logb 2 (effRadius cfg (seq 0).Δ / cfg.Δmin)⌉₊ + 2) := by
  intro N hN
  have h := stay_run_bounded_sharp hv hΔmax seq leaf N hN
  have hfc := Nat.floor_le_ceil (Real.logb 2 (effRadius cfg (seq 0).Δ / cfg.Δmin))
  have ht : (if (seq 0).Δ = ⊤ then 1 else 0) ≤ 1 := by split_ifs <;> omega
  omega

/-! ## 5. P2-SE1: the corrected `hforce'` -/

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
is `stay_run_bounded`: `Δmax < ⊤` is needed only for a route starting at `Δ = +∞`. TOLERANCE GAPS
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
    set B := 5 * (⌈Real.logb 2 (effRadius cfg (seq 0).Δ / cfg.Δmin)⌉₊ + 2)
    have := stay_run_bounded hv hΔmax seq leaf (B + 1)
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
