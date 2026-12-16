import GlobalizationProofs.SqpDriverFrames

/-!
# The SQP driver transition model, P2-R and P2-B (pin ef0cc6796)

Status: **P2. UNREVIEWED** (PROCESS rule 2). Code pin `ef0cc6796` (tag `v0.2.0`). The
statements are those of `proofs/lean/notes/sqp-driver-p1p2-statements.md` §4, as approved.

## P2-R. The radius stays at or above `trust_region_min` (design §3f)

`shrunk_ge_of_not_floor`, `radius_ge_min_init`, `radius_ge_min_step`, `radius_ge_min_term`,
`radius_ge_min_reach`, `subCfg_valid`. Unconditional on the model given `Cfg.Valid`: no
`Δmax < ⊤` hypothesis (an invariant, not a termination statement). The write census (FP-18 [R])
is `major_radius`: one major leaves the radius, sets the restart radius (RS-8), shrinks a radius
whose shrink does not hit the floor (R1 `take_rung`, X1, the rollback's snapshot radius under
`rb`), or grows it at a commit (C1).

Tolerance gaps (PROCESS rule 7): the model is over ℝ with `WithTop ℝ`; FP-1 makes the floor test
and the shrink evaluate the same product, so `shrunk_ge_of_not_floor` is exact in IEEE; FP-2's
overflow edge (`2·Δ` overflowing to `+inf`) is absent from the ℝ model but yields `+inf ≥ Δmin`,
so it does not break the invariant; NaN fails every comparison (FP-15), and the radius is never
NaN (FP-5 [R]); `FunnelStrategy` only; production build only. `subCfg_valid` covers the
sub-driver as far as the oracle model reaches: running `radius_ge_min_reach` on the sub-run is
the HELD depth-1 recursion.

## P2-B. The restoration counters (design §5 rows 2-4, finding 5)

`book_step`, `book_isSolveRun`, `entries_le_max_reach`, `resume_count_le_max_model`,
`accept_between_resumes_model`, `entries_counts_admissions`. Unconditional on the model. They
discharge the hypotheses `hrun`/`h0` of `SqpRestorationGuards.entries_le_max`, `hR` of
`resume_count_le_max` and `hres₁`/`hnores`/`hadm₂` of `accept_between_resumes`; those theorems
stay as they are. Finding 5: `entries` counts ADMISSIONS (S:7264), not resumes (S:8482). On a
continuing major the two coincide (`book_step`: refusals and exits are terminal, RS-16); on a
terminal major they need not (`entries_counts_admissions`: an exited restoration counts an entry
and resumes nothing).

MODEL statements. Tolerance gaps as above.
-/

namespace GlobalizationProofs

namespace SqpDriver

noncomputable section

open Classical

variable {σ : Sig} {cfg : Cfg} {O : Oracles σ} {s : DState σ} {a : Ans σ}

/-- The state an outcome carries. -/
def Outcome.st : Outcome σ → DState σ
  | .cont s => s
  | .term _ s => s

theorem restoOutcome_st {arm : FinishArm} {res : RestoResult σ} :
    (restoOutcome a arm res).st = contState res.st a := by
  cases res <;> rfl

/-! ## 1. The radius arithmetic -/

@[simp] theorem shrunk_top (Δmax : Radius) : shrunk Δmax ⊤ = Δmax := rfl

@[simp] theorem shrunk_coe (Δmax : Radius) (r : ℝ) :
    shrunk Δmax (r : Radius) = ((r * (1 / 2) : ℝ) : Radius) := rfl

@[simp] theorem grow_top (Δmax : Radius) : grow Δmax ⊤ = ⊤ := rfl

@[simp] theorem grow_coe (Δmax : Radius) (r : ℝ) :
    grow Δmax (r : Radius) = min ((2 * r : ℝ) : Radius) Δmax := rfl

/-- **P2-R, the shrink** (S:12448-12454; FP-1): a shrink that does not hit the floor lands at or
above `Δmin`; the shrink of `+inf` is `Δmax ≥ Δmin`. Exact in IEEE (FP-1: the floor test and the
shrink evaluate the same product `Δ·0.5`). -/
theorem shrunk_ge_of_not_floor {cfg : Cfg} (hv : cfg.Valid) {Δ : Radius}
    (h : ¬ shrinkHitsFloor cfg.Δmin Δ) : ((cfg.Δmin : ℝ) : Radius) ≤ shrunk cfg.Δmax Δ := by
  induction Δ using WithTop.recTopCoe with
  | top => exact hv.2.2.1
  | coe r =>
    rw [shrunk_coe]
    exact WithTop.coe_le_coe.mpr (not_lt.mp (fun hl => h ⟨r, rfl, hl⟩))

/-- The restart radius `max(Δmin, 0.1·base)` (S:12456-12460; FP-3) is at least `Δmin`. -/
theorem restartRadius_ge (cfg : Cfg) : ((cfg.Δmin : ℝ) : Radius) ≤ restartRadius cfg := by
  unfold restartRadius
  generalize (if cfg.Δinit < ⊤ then cfg.Δinit else cfg.Δmax) = b
  induction b using WithTop.recTopCoe with
  | top => exact le_top
  | coe b => exact WithTop.coe_le_coe.mpr (le_max_left _ _)

/-- The commit growth `min(2Δ, Δmax)` (S:12146; TRH:40) of a radius at or above `Δmin` is at
least `Δmin`. -/
theorem grow_ge {cfg : Cfg} (hv : cfg.Valid) {Δ : Radius} (hΔ : ((cfg.Δmin : ℝ) : Radius) ≤ Δ) :
    ((cfg.Δmin : ℝ) : Radius) ≤ grow cfg.Δmax Δ := by
  induction Δ using WithTop.recTopCoe with
  | top => exact le_top
  | coe r =>
    rw [grow_coe]
    have hr : cfg.Δmin ≤ r := WithTop.coe_le_coe.mp hΔ
    refine le_min (WithTop.coe_le_coe.mpr ?_) hv.2.2.1
    linarith [hv.1]

/-- The radius writes of one major (the FP-18 [R] write census, on the model). -/
def RadiusW (cfg : Cfg) (Δ Δ' : Radius) : Prop :=
  Δ' = Δ ∨ Δ' = restartRadius cfg ∨ (∃ d, ¬ shrinkHitsFloor cfg.Δmin d ∧ Δ' = shrunk cfg.Δmax d) ∨
    Δ' = grow cfg.Δmax Δ

theorem RadiusW.ge {cfg : Cfg} (hv : cfg.Valid) {Δ Δ' : Radius}
    (hΔ : ((cfg.Δmin : ℝ) : Radius) ≤ Δ) (h : RadiusW cfg Δ Δ') :
    ((cfg.Δmin : ℝ) : Radius) ≤ Δ' := by
  rcases h with rfl | rfl | ⟨d, hd, rfl⟩ | rfl
  · exact hΔ
  · exact restartRadius_ge cfg
  · exact shrunk_ge_of_not_floor hv hd
  · exact grow_ge hv hΔ

/-- A restoration requester's outcome radius. -/
theorem resto_radius {q : DState σ} {cand : Option (Vec σ.n)} {res : RestoResult σ}
    {arm : FinishArm} (hR : Resto cfg O q cand res) (hq : q.Δ = s.Δ) :
    RadiusW cfg s.Δ (restoOutcome a arm res).st.Δ := by
  obtain ⟨o₁, o₂, rfl, -⟩ := hR
  rw [restoOutcome_st]
  rcases restoStep_Δ (cfg := cfg) (q := q) (o₁ := o₁) (o₂ := o₂) with e | e
  · exact Or.inl (e.trans hq)
  · exact Or.inr (Or.inl e)

/-- **The radius write census** (FP-18 [R]): every major, continuing or terminal, leaves the
radius, restarts it (RS-8), shrinks a radius whose shrink does not hit the floor, or grows it
(C1). MODEL statement. -/
theorem major_radius {c : Leaf} {r : Outcome σ} (h : Major cfg O c s r) :
    RadiusW cfg s.Δ r.st.Δ := by
  cases h with
  | rollbackMeasure _ a r b hok hkf hr hrb =>
    obtain ⟨r', hr', -, hfl⟩ := hrb
    rw [hr] at hr'; cases hr'
    exact Or.inr (Or.inr (Or.inl ⟨r.Δ, hfl, rfl⟩))
  | nonfiniteIterate => exact Or.inl rfl
  | stopExitTest _ a => exact Or.inl (preludeState_frame (cfg := cfg) (a := a)).Δ
  | finishTest _ a => exact Or.inl (preludeState_frame (cfg := cfg) (a := a)).Δ
  | hfCert _ a =>
    exact Or.inl (((buildState_frame (a := a) _).trans preludeState_frame).Δ)
  | rollbackSubproblem _ a r b hok hP hqf hhf hr hrb =>
    obtain ⟨r', hr', -, hfl⟩ := hrb
    rw [hr] at hr'; cases hr'
    exact Or.inr (Or.inr (Or.inl ⟨r.Δ, hfl, rfl⟩))
  | nonfiniteSubproblem _ a =>
    exact Or.inl (((buildState_frame (a := a) _).trans preludeState_frame).Δ)
  | stopBuild _ a =>
    exact Or.inl (((buildState_frame (a := a) _).trans preludeState_frame).Δ)
  | stopDispatch _ a => exact Or.inl (dispS_frame (cfg := cfg) (a := a)).Δ
  | stopLadder _ a => exact Or.inl (dispS_frame (cfg := cfg) (a := a)).Δ
  | ladderRung _ a r hok hP heg hs3 hU hE1 =>
    show RadiusW cfg s.Δ (takeRung cfg r a.qs a.eqbRung _).Δ
    rw [(takeRung_fields (cfg := cfg) _ _ _ _).2.1]
    have hΔ : (dispS cfg s a).Δ = s.Δ := dispS_frame.Δ
    split_ifs with hr
    · subst hr
      exact Or.inr (Or.inr (Or.inl ⟨_, fun hf => hE1.2.2.2.2.2.2 ⟨rfl, hf⟩, by
        show shrunk cfg.Δmax (dispS cfg s a).Δ = _; rw [hΔ]⟩))
    · exact Or.inl hΔ
  | ladderFeasibleExit _ a => exact Or.inl (dispS_frame (cfg := cfg) (a := a)).Δ
  | ladderRestoration _ a res hok hP heg hs3 hU hE1 hff hR => exact resto_radius hR dispS_frame.Δ
  | curvatureSwitch _ a => exact Or.inl (dispS_frame (cfg := cfg) (a := a)).Δ
  | failureStep _ a v sfx =>
    dsimp only
    split
    · exact Or.inl (dispS_frame (cfg := cfg) (a := a)).Δ
    · show RadiusW cfg s.Δ (if _ then _ else _)
      have hΔ : (dispS cfg s a).Δ = s.Δ := dispS_frame.Δ
      split_ifs
      · exact Or.inr (Or.inr (Or.inr (by rw [← hΔ])))
      · exact Or.inl hΔ
  | floorExitRouted _ a => exact Or.inl (routedState_frame (cfg := cfg) (a := a)).Δ
  | feasibleFailureExit _ a => exact Or.inl (routedState_frame (cfg := cfg) (a := a)).Δ
  | routedRestoration _ a nr res hok hP hRO hNF hfe hff hR => exact resto_radius hR routedState_frame.Δ
  | routedRung _ a r hok hP hRO hr hfl =>
    show RadiusW cfg s.Δ (takeRung cfg r a.qs a.eqbRung _).Δ
    rw [(takeRung_fields (cfg := cfg) _ _ _ _).2.1]
    have hΔ : (routedState cfg s a).Δ = s.Δ := routedState_frame.Δ
    split_ifs with hr'
    · subst hr'
      refine Or.inr (Or.inr (Or.inl ⟨_, fun hf => hfl ⟨rfl, ?_⟩, by rw [hΔ]⟩))
      rw [dispS_frame.Δ]; exact hf
    · exact Or.inl hΔ
  | failureExit _ a => exact Or.inl (failState_frame (cfg := cfg) (a := a)).Δ
  | eqbHandoffZero _ a => exact Or.inl (optS_frame (cfg := cfg) (a := a)).Δ
  | rejectShrink _ a hok hP hv hfl =>
    refine Or.inr (Or.inr (Or.inl ⟨s.Δ, ?_, ?_⟩))
    · rwa [optS_frame.Δ] at hfl
    · show shrunk cfg.Δmax (rejS cfg s a).Δ = _; rw [rejS_frame.Δ]
  | floorExitReject _ a => exact Or.inl (rejS_frame (cfg := cfg) (a := a)).Δ
  | floorRestoration _ a res hok hP hv hfl hfe hR => exact resto_radius hR rejS_frame.Δ
  | restoreVerdict _ a why res hok hP hv hwhy hR =>
    exact resto_radius hR (optS_frame (cfg := cfg) (a := a)).Δ
  | accept _ a xC sfx =>
    split
    · exact Or.inl (optS_frame (cfg := cfg) (a := a)).Δ
    · show RadiusW cfg s.Δ (if _ then _ else _)
      have hΔ : (optS cfg s a).Δ = s.Δ := optS_frame.Δ
      split_ifs
      · exact Or.inr (Or.inr (Or.inr (by rw [← hΔ])))
      · exact Or.inl hΔ

/-! ## 2. P2-R -/

/-- **P2-R, the initial radius** (W1/W2, S:6089-6092): `Δinit ≥ Δmin` by validation
(OC:164-215), and the warm clamp `max(Δmin, min(w, Δinit)) ≥ Δmin`. -/
theorem radius_ge_min_init {cfg : Cfg} {s : DState σ} (hv : cfg.Valid) (h0 : Init cfg s) :
    ((cfg.Δmin : ℝ) : Radius) ≤ s.Δ := by
  rcases h0.2.1 with h | ⟨-, w, h⟩
  · rw [h]; exact hv.2.1
  · rw [h]; exact le_max_left _ _

/-- **P2-R, one continuing major** (design §3f). MODEL statement; the tolerance gaps of the module
header apply (ℝ radius; FP-1 exact, FP-2's overflow edge harmless; FP-5). -/
theorem radius_ge_min_step {cfg : Cfg} {O : Oracles σ} {c : Leaf} {s s' : DState σ}
    (hv : cfg.Valid) (hs : ((cfg.Δmin : ℝ) : Radius) ≤ s.Δ) (h : Major cfg O c s (.cont s')) :
    ((cfg.Δmin : ℝ) : Radius) ≤ s'.Δ :=
  (major_radius h).ge hv hs

/-- **P2-R, one terminal major**: the state a finishing arm reads also has `Δ ≥ Δmin`. MODEL
statement; tolerance gaps as in the module header. -/
theorem radius_ge_min_term {cfg : Cfg} {O : Oracles σ} {c : Leaf} {s s' : DState σ}
    {arm : FinishArm} (hv : cfg.Valid) (hs : ((cfg.Δmin : ℝ) : Radius) ≤ s.Δ)
    (h : Major cfg O c s (.term arm s')) : ((cfg.Δmin : ℝ) : Radius) ≤ s'.Δ :=
  (major_radius h).ge hv hs

/-- **P2-R: `Δ ≥ trust_region_min` at every major** (design §3f). On every state reachable from
an initial state, the radius is at least `Δmin`. Discharges `Δ_pos` and `hL5`
(`SqpCriticality:727`) of the HELD criticality extraction with `Δfl = Δmin`, and the radius half
of `SqpNoSubPropagation.sq1_noSub_of_start_floor`'s `hfl`. Unconditional on the model given
`Cfg.Valid`. MODEL statement: ℝ radius (FP-1 makes the shrink exact in IEEE; FP-2's overflow
edge gives `+inf`, also `≥ Δmin`; FP-5 [R], no NaN radius); NaN fails every comparison (FP-15);
`FunnelStrategy` only; production build only. -/
theorem radius_ge_min_reach {cfg : Cfg} {O : Oracles σ} {s₀ s : DState σ} (hv : cfg.Valid)
    (h0 : Init cfg s₀) (hr : Reach cfg O s₀ s) : ((cfg.Δmin : ℝ) : Radius) ≤ s.Δ := by
  induction hr with
  | refl => exact radius_ge_min_init hv h0
  | tail _ hst ih =>
    obtain ⟨c, hc⟩ := hst
    exact radius_ge_min_step hv ih hc

/-- **P2-R, the sub-driver's configuration** (RS-17 [R], radius part; S:7542-7545): the
sub-driver's radius options validate and inherit `Δmin`. Covers the sub-driver as far as the
oracle model reaches; running `radius_ge_min_reach` on the sub-run is the HELD depth-1
recursion. The RS-17 [I] "default strategy" clause is not consumed. -/
theorem subCfg_valid {cfg : Cfg} (hv : cfg.Valid) (Δ : Radius) (sp : Bool) :
    (subCfg cfg Δ sp).Valid ∧ (subCfg cfg Δ sp).Δmin = cfg.Δmin := by
  refine ⟨⟨hv.1, ?_, ?_, fun _ => le_max_right _ _⟩, rfl⟩
  · show ((cfg.Δmin : ℝ) : Radius) ≤ (if Δ < ⊤ then max Δ (restartRadius cfg) else cfg.Δmax)
    split_ifs
    · exact le_max_of_le_right (restartRadius_ge cfg)
    · exact hv.2.2.1
  · exact le_max_of_le_left hv.2.2.1

/-! ## 3. P2-B -/

theorem PFrame.book {q s : DState σ} (h : PFrame q s) : q.book = s.book := by
  simp [DState.book, h.resto, h.steps]

/-- A continuing restoration leaf: the requester's book gains one entry and the resume mark, and
the entry rule held at the request (RS-1, RS-4, RS-8). -/
theorem resto_book {q s' : DState σ} {cand : Option (Vec σ.n)} {res : RestoResult σ}
    {arm : FinishArm} (hR : Resto cfg O q cand res) (he : restoOutcome a arm res = .cont s') :
    s'.book = ⟨q.book.entries + 1, q.book.accepted, q.book.accepted⟩ ∧
      SqpRestorationGuards.EntryAdmissible q.book.entries cfg.maxEntries q.book.accepted
        q.book.acceptedAtResume ∧ res.kind = .resumed := by
  obtain ⟨q', rfl, rfl⟩ := restoOutcome_cont he
  obtain ⟨o₁, o₂, hres, -⟩ := hR
  obtain ⟨h1, h2, h3, -⟩ := restoStep_resumed hres
  have hE : ¬ RefuseEntry cfg q false := by
    intro hc; rw [restoStep_refuse (Or.inl hc)] at hres; cases hres
  have hadm : admissible cfg q := by
    by_contra hn; exact hE ⟨rfl, Or.inr hn⟩
  refine ⟨?_, hadm, rfl⟩
  simp only [DState.book, contState, h1, h2, h3]

/-- **P2-B, one continuing major** (RS-1, RS-4, RS-8, RS-16; finding 5): a continuing major is a
resume (one more entry, the accepted count marked, the entry rule held at the request), a commit
(one more accepted step), or leaves the book. MODEL statement. -/
theorem book_step {cfg : Cfg} {O : Oracles σ} {c : Leaf} {s s' : DState σ}
    (h : Major cfg O c s (.cont s')) :
    (s'.book = ⟨s.book.entries + 1, s.book.accepted, s.book.accepted⟩ ∧
        SqpRestorationGuards.EntryAdmissible s.book.entries cfg.maxEntries s.book.accepted
          s.book.acceptedAtResume ∧ c.resumes = true) ∨
      (s'.book = ⟨s.book.entries, s.book.accepted + 1, s.book.acceptedAtResume⟩ ∧
        c.commits = true) ∨
      (s'.book = s.book ∧ c.resumes = false ∧ c.commits = false) := by
  generalize ho : Outcome.cont s' = o at h
  have hres : ∀ (q : DState σ) (cand : Option (Vec σ.n)) (res : RestoResult σ) arm (a : Ans σ),
      q.book = s.book → Resto cfg O q cand res → restoOutcome a arm res = .cont s' →
      s'.book = ⟨s.book.entries + 1, s.book.accepted, s.book.accepted⟩ ∧
        SqpRestorationGuards.EntryAdmissible s.book.entries cfg.maxEntries s.book.accepted
          s.book.acceptedAtResume ∧ res.kind = .resumed := by
    intro q cand res arm a hq hR he
    rw [← hq]; exact resto_book hR he
  cases h with
  | rollbackMeasure _ a r b =>
    cases ho; exact Or.inr (Or.inr ⟨rfl, rfl, rfl⟩)
  | rollbackSubproblem _ a r b =>
    cases ho
    refine Or.inr (Or.inr ⟨?_, rfl, rfl⟩)
    show (buildState (preludeState cfg s a) a).book = s.book
    exact ((buildState_frame (a := a) (preludeState cfg s a)).trans
      (preludeState_frame (cfg := cfg) (a := a))).book
  | ladderRung _ a r =>
    cases ho
    refine Or.inr (Or.inr ⟨?_, rfl, rfl⟩)
    obtain ⟨-, -, e1, e2, -⟩ := takeRung_fields (cfg := cfg) r a.qs a.eqbRung
      (let sD := dispS cfg s a
       { sD with qpFail := sD.qpFail + 1, rej := sD.rej + 1, counted := sD.counted + 1 })
    simp only [DState.book, contState, e1, e2]
    exact PFrame.book (dispS_frame (cfg := cfg) (a := a))
  | ladderRestoration _ a res _ _ _ _ _ _ _ hR =>
    obtain ⟨e1, e2, e3⟩ := hres _ _ res _ a (dispS_frame.book) hR ho.symm
    refine Or.inl ⟨e1, e2, ?_⟩
    simp [Leaf.resumes, e3]
  | failureStep _ a v sfx =>
    dsimp only at ho
    split at ho
    · cases ho
    · cases ho
      rename_i hsfx
      have hc : sfx = .commit := by cases sfx <;> simp_all
      subst hc
      refine Or.inr (Or.inl ⟨?_, rfl⟩)
      have := (dispS_frame (cfg := cfg) (s := s) (a := a))
      simp [DState.book, commitState, this.resto, this.steps]
  | routedRestoration _ a nr res _ _ _ _ _ _ hR =>
    obtain ⟨e1, e2, e3⟩ := hres _ _ res _ a (routedState_frame.book) hR ho.symm
    refine Or.inl ⟨e1, e2, ?_⟩
    simp [Leaf.resumes, e3]
  | routedRung _ a r =>
    cases ho
    refine Or.inr (Or.inr ⟨?_, rfl, rfl⟩)
    obtain ⟨-, -, e1, e2, -⟩ := takeRung_fields (cfg := cfg) r a.qs a.eqbRung (routedState cfg s a)
    simp only [DState.book, contState, e1, e2]
    exact PFrame.book (routedState_frame (cfg := cfg) (a := a))
  | eqbHandoffZero _ a =>
    cases ho
    refine Or.inr (Or.inr ⟨PFrame.book (PFrame.trans ?_ (optS_frame (cfg := cfg) (a := a))),
      rfl, rfl⟩)
    exact ⟨rfl, rfl, rfl, rfl⟩
  | rejectShrink _ a =>
    cases ho
    refine Or.inr (Or.inr ⟨?_, rfl, rfl⟩)
    show (rejS cfg s a).book = s.book
    exact (rejS_frame (cfg := cfg) (a := a)).book
  | floorRestoration _ a res _ _ _ _ _ hR =>
    obtain ⟨e1, e2, e3⟩ := hres _ _ res _ a (rejS_frame.book) hR ho.symm
    refine Or.inl ⟨e1, e2, ?_⟩
    simp [Leaf.resumes, e3]
  | restoreVerdict _ a why res _ _ _ _ hR =>
    obtain ⟨e1, e2, e3⟩ := hres (x3State cfg s a) _ res _ a
      (x3State_frame (cfg := cfg) (a := a)).book hR ho.symm
    refine Or.inl ⟨e1, e2, ?_⟩
    simp [Leaf.resumes, e3]
  | accept _ a xC sfx =>
    split at ho
    · cases ho
    · cases ho
      rename_i hsfx
      have hc : sfx = .commit := by cases sfx <;> simp_all
      subst hc
      refine Or.inr (Or.inl ⟨?_, rfl⟩)
      have := (optS_frame (cfg := cfg) (s := s) (a := a))
      simp [DState.book, commitState, this.resto, this.steps]
  | _ => cases ho

/-- A leaf never both commits and resumes. -/
theorem Leaf.resumes_of_commits {c : Leaf} (h : c.commits = true) : c.resumes = false := by
  cases c <;> simp_all [Leaf.commits, Leaf.resumes]

/-- **P2-B: a run of continuing majors is a solve-run of `SqpRestorationGuards`** (its `hrun`,
code hypothesis G2, discharged). MODEL statement. TRUE BUT VACUOUS: `IsLeafRun` is unsatisfiable (`isLeafRun_impossible`, `contracts/README.md`
correction 24); the non-vacuous statement is `book_isSolveRun_prefix`. -/
theorem book_isSolveRun {cfg : Cfg} {O : Oracles σ} {seq : ℕ → DState σ} {leaf : ℕ → Leaf}
    (hrun : IsLeafRun cfg O seq leaf) :
    SqpRestorationGuards.IsSolveRun cfg.maxEntries (fun k => (seq k).book) := by
  intro k
  rcases book_step (hrun k) with ⟨e, hadm, -⟩ | ⟨e, -⟩ | ⟨e, -⟩
  · exact Or.inl ⟨e, hadm⟩
  · exact Or.inr (Or.inl e)
  · exact Or.inr (Or.inr e)

/-- **P2-B: the entry counter never exceeds `max_restoration_entries`** on a reachable state
(`SqpRestorationGuards.entries_le_max` with `hrun` and `h0` discharged). MODEL statement. -/
theorem entries_le_max_reach {cfg : Cfg} {O : Oracles σ} {s₀ s : DState σ}
    (h0 : Init cfg s₀) (hr : Reach cfg O s₀ s) : s.resto.entries ≤ cfg.maxEntries := by
  induction hr with
  | refl => rw [h0.2.2.1]; exact Nat.zero_le _
  | tail _ hst ih =>
    obtain ⟨c, hc⟩ := hst
    rcases book_step hc with ⟨e, hadm, -⟩ | ⟨e, -⟩ | ⟨e, -⟩
    · have := congrArg SqpRestorationGuards.Book.entries e
      simp only [DState.book] at this hadm
      rw [this]; exact hadm.1
    · have := congrArg SqpRestorationGuards.Book.entries e
      simp only [DState.book] at this
      rw [this]; exact ih
    · have := congrArg SqpRestorationGuards.Book.entries e
      simp only [DState.book] at this
      rw [this]; exact ih

/-- **P2-B: at most `max_restoration_entries` resumes in any prefix of a run** from a zero
counter (`SqpRestorationGuards.resume_count_le_max` with `hR` discharged: on a continuing major
the counter rises exactly at a resume). MODEL statement. TRUE BUT VACUOUS: `IsLeafRun` is unsatisfiable (`isLeafRun_impossible`, `contracts/README.md`
correction 24); the non-vacuous statement is `resume_count_le_max_prefix`. -/
theorem resume_count_le_max_model {cfg : Cfg} {O : Oracles σ} {seq : ℕ → DState σ}
    {leaf : ℕ → Leaf} (hrun : IsLeafRun cfg O seq leaf) (h0 : (seq 0).resto.entries = 0)
    (n : ℕ) : ((Finset.range n).filter (fun k => (leaf k).resumes = true)).card ≤ cfg.maxEntries := by
  refine SqpRestorationGuards.resume_count_le_max (book_isSolveRun hrun) h0 (fun k => ?_) n
  rcases book_step (hrun k) with ⟨e, -, hc⟩ | ⟨e, hc⟩ | ⟨e, hc, -⟩
  · simp [e, hc]
  · simp [e, Leaf.resumes_of_commits hc]
  · simp [e, hc]

/-- **P2-B: an accepted step between any two resumes** (`SqpRestorationGuards.
accept_between_resumes` with `hres₁`, `hnores` and `hadm₂` discharged; the model needs no
"no resume in between" hypothesis, since a resume in between only raises the mark to an
accepted count that is already at least the first one's). MODEL statement. TRUE BUT VACUOUS: `IsLeafRun` is unsatisfiable (`isLeafRun_impossible`, `contracts/README.md`
correction 24); the non-vacuous statement is `accept_between_resumes_prefix`. -/
theorem accept_between_resumes_model {cfg : Cfg} {O : Oracles σ} {seq : ℕ → DState σ}
    {leaf : ℕ → Leaf} (hrun : IsLeafRun cfg O seq leaf) {k₁ k₂ : ℕ} (hlt : k₁ < k₂)
    (h₁ : (leaf k₁).resumes = true) (h₂ : (leaf k₂).resumes = true) :
    (seq k₁).stepsAccepted < (seq k₂).stepsAccepted := by
  -- the per-step book facts
  have hb : ∀ k, (seq k).stepsAccepted ≤ (seq (k + 1)).stepsAccepted ∧
      (seq k).resto.entries ≤ (seq (k + 1)).resto.entries ∧
      ((seq (k + 1)).resto.accAtResume = (seq k).resto.accAtResume ∨
        (seq (k + 1)).resto.accAtResume = (seq k).stepsAccepted) := by
    intro k
    rcases book_step (hrun k) with ⟨e, -, -⟩ | ⟨e, -⟩ | ⟨e, -⟩ <;>
      simp only [DState.book, SqpRestorationGuards.Book.mk.injEq] at e <;> omega
  -- the k₁ resume: the mark is the accepted count, the counter positive
  have hr₁ : (seq (k₁ + 1)).resto.accAtResume = (seq k₁).stepsAccepted ∧
      1 ≤ (seq (k₁ + 1)).resto.entries := by
    rcases book_step (hrun k₁) with ⟨e, -, -⟩ | ⟨-, hc⟩ | ⟨-, hc, -⟩
    · simp only [DState.book, SqpRestorationGuards.Book.mk.injEq] at e; omega
    · rw [Leaf.resumes_of_commits hc] at h₁; cases h₁
    · rw [hc] at h₁; cases h₁
  have hinv : ∀ j, k₁ + 1 ≤ j → (seq k₁).stepsAccepted ≤ (seq j).resto.accAtResume ∧
      (seq k₁).stepsAccepted ≤ (seq j).stepsAccepted ∧ 1 ≤ (seq j).resto.entries := by
    intro j hj
    induction j, hj using Nat.le_induction with
    | base => exact ⟨hr₁.1.ge, (hb k₁).1, hr₁.2⟩
    | succ j _ ih =>
      obtain ⟨b1, b2, b3⟩ := hb j
      refine ⟨?_, by omega, by omega⟩
      rcases b3 with e | e <;> rw [e] <;> omega
  obtain ⟨i1, -, i3⟩ := hinv k₂ (by omega)
  rcases book_step (hrun k₂) with ⟨-, hadm, -⟩ | ⟨-, hc⟩ | ⟨-, hc, -⟩
  · rcases hadm.2 with h | h
    · simp only [DState.book] at h; omega
    · simp only [DState.book] at h; omega
  · rw [Leaf.resumes_of_commits hc] at h₂; cases h₂
  · rw [hc] at h₂; cases h₂

/-- An exited restoration leaf counts one entry against its requester (RS-4, RS-10/11/15). -/
theorem resto_exited_entries {q s' : DState σ} {cand : Option (Vec σ.n)} {res : RestoResult σ}
    {arm arm' : FinishArm} (hR : Resto cfg O q cand res) (hk : RestoKind.exited = res.kind)
    (he : restoOutcome a arm res = .term arm' s') : s'.resto.entries = q.resto.entries + 1 := by
  obtain ⟨o₁, o₂, hres, -⟩ := hR
  cases res with
  | refused _ => cases hk
  | resumed _ => cases hk
  | exited q' =>
    simp only [restoOutcome, Outcome.term.injEq] at he
    obtain ⟨-, rfl⟩ := he
    exact (restoStep_exited hres).1

/-- **P2-B, finding 5: `entries` counts admissions, not resumes.** A terminal major whose
restoration EXITED still raised the entry counter by one (S:7264), and resumed nothing.
MODEL statement. -/
theorem entries_counts_admissions {cfg : Cfg} {O : Oracles σ} {c : Leaf} {s s' : DState σ}
    {arm : FinishArm} (h : Major cfg O c s (.term arm s'))
    (hc : (∃ sd, c = .ladderRestoration .exited sd) ∨ (∃ nr, c = .routedRestoration .exited nr) ∨
      c = .floorRestoration .exited ∨ (∃ w, c = .restoreVerdict w .exited)) :
    s'.resto.entries = s.resto.entries + 1 := by
  rcases hc with ⟨sd, rfl⟩ | ⟨nr, rfl⟩ | rfl | ⟨w, rfl⟩
  · obtain ⟨a, res, -, -, -, -, -, -, -, hR, hk, -, ho⟩ := major_ladderRestoration_iff.mp h
    rw [resto_exited_entries hR hk ho.symm, dispS_frame.resto]
  · obtain ⟨a, res, -, -, -, -, -, -, hR, hk, ho⟩ := major_routedRestoration_iff.mp h
    rw [resto_exited_entries hR hk ho.symm, routedState_frame.resto]
  · obtain ⟨a, res, -, -, -, -, -, hR, hk, ho⟩ := major_floorRestoration_iff.mp h
    rw [resto_exited_entries hR hk ho.symm, rejS_frame.resto]
  · obtain ⟨a, res, -, -, -, -, hR, hk, ho⟩ := major_restoreVerdict_iff.mp h
    rw [resto_exited_entries hR hk ho.symm, x3State_frame.resto]

end

end SqpDriver

end GlobalizationProofs
