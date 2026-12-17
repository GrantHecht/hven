import GlobalizationProofs.IpmLineSearchTermination

/-!
# IPM driver for v0.2.1, (a): finitely many barrier reductions per solve under the monotone schedule

**Status: PROVED; UNREVIEWED.** Statements (a) of `notes/ipm-driver-v021-statements.md`,
approved 2026-12-17 as drafted. Code anchors are pinned at `d1b883faf`; the file abbreviations
(IS, IG, MG, OPT, OCC, CTX, REG) are the statements note's. Kind (A) where a definition
transcribes a code expression (each one names its anchor), kind (B) otherwise: theorems about the
transcription, not claims that a solver run does anything.

**Setting.** `ipm.monotone_barrier` resolves true (REG:298; OCC:143-183), so the solver builds
`MonotoneBarrierGovernor` (IS:1315-1316) and the only μ update is `fiacco_mccormick_mu`
(IG:2905-2916): WB06 (7) with Ipopt's floor `min(tolerances)/11` in place of WB06's `tol/10`
(MG:235-239). The update is applied only after `!(new_mu < mu)` fails (IG:3106), so every
assignment is a strict decrease by `fm`; every other update only holds μ (A4, A5).

**What is modelled.**
* `fm κ θ fl lo hi μ`: the clamped Fiacco–McCormick map, transcribed from IG:2908-2914, with
  `κ = kBarrierKappaMu = 0.2`, `θ = kBarrierThetaMu = 1.5` (MG:29-30), `fl` the floor
  (IG:2909), `lo = ctx.barrier_min()`, `hi = barrier_max` (IG:3164-3166).
* `muFlo fl lo hi = min(max(fl, lo), hi)`: the effective floor (A3).
* `SchedStep`: one update of the schedule: held, or lowered by `fm` with a strict decrease (A4).
* `decCount μ T`: the number of strict decreases among the first `T` steps.

**What is proved.**
* `fm_ge_flo`, `fm_le`, `fm_no_decrease`: the map never goes below `μ_flo`, contracts by
  `min(κμ, μ^θ)` above it, and cannot lower a μ already at or below it.
* `sched_antitone`: a schedule run is antitone.
* (a1) `sched_count_le_kappa`: at most `N` reductions once `κ^N μ₀ ≤ μ_flo`.
* (a1') `sched_count_le_theta`: at most `N` reductions once `μ₀^(θ^N) ≤ μ_flo` (superlinear).
* (a2) `sched_count_resets`: the per-solve bound, with resets (phase starts, nested entries,
  nested returns): at most `N · (resets + 1)` reductions.

**Additions (each listed in the report).**
* Binders: `autoImplicit` is off in this project, so the statements' auto-bound names are
  declared as implicit binders (`variable`). No hypothesis changes.
* `decCount_succ`, `cnt_succ`, `sched_step_dec`, `fm_le_core`, `fm_lt_of_flo_lt`, `kappa_step`,
  `theta_step`: helpers (the induction steps of (a1), (a1'), (a2)); `rpow_three_halves_sq`,
  `ship_fm_ge`, `ship_succ`: helpers of the shipped witness.
* `sched_count_le_least`: (a1) at the LEAST such `N`, `Jwin κ μ₀ μ_flo = ⌈log_κ(μ_flo/μ₀)⌉₊`,
  reusing `IpmLineSearchTermination`'s rung arithmetic. This is the note's `N(m)` ("the least
  `N` with `κ^N · m ≤ μ_flo`").
* Hypotheses kept as approved but not used by the proof (the linter is silenced on those
  declarations, the hypotheses are not dropped): `fm_le`'s `hθ`, `hμ`; `sched_count_le_kappa`'s
  `hθ`, `hμ0`; `sched_count_resets`'s `hθ`, `hpos`. They are true of the code (θ = 1.5,
  μ > 0 by A3/A4) and do not restrict the statements.

**Vacuity check.** No hypothesis bounds a window by definition. The count theorems hold for EVERY
`T`; `hN` is satisfiable for every `μ₀` (κ < 1), and the witnesses below meet every hypothesis
with a NON-ZERO count (`bw_count`, `ship_count_eq`, `bw2_count`). The bound of (a2) is in terms
of the number of resets in `[0, T)`, which is itself bounded only by `T` (see its docstring): it
is informative when resets are few, and no `T`-independent per-solve bound follows. That is the
design, named in the theorem's docstring, not a vacuity.

**Contract row H-A-SCHED. [EMPIRICAL]** "Under the covered settings, every write of the solver's
μ is a `SchedStep` (the governor update, IS:5143), a phase start (`μ := barrier_initial`,
IS:3695, IS:8468-8469), a nested entry (`μ := max(μ, ‖h‖∞, ‖g+s‖∞)`, IS:1761-1762,
IG:3349-3357), a nested return restoring the stash exactly (IS:1904-1906; exits IS:2042, :4423,
:6523), or the terminal stop-return (IS:4868)." Checked by grep of `mu =` over IS, IMPL and the
globalization headers at `d1b883faf` (the note's A6). It is a contract row, not a theorem.
**Test suggestion:** an assert or a counter at EVERY write of μ: at IS:5143 assert `new == mu`
or (`new < mu` and `new == fiacco_mccormick_mu(mu, …)`), and count the strict decreases; at
IS:1762 and IS:3695 count a reset and record the entry value; at IS:1905 assert the restored
value equals the stash bit for bit and count a reset. A per-solve test then asserts
`reductions ≤ N(M) · (resets + 1)`, with `M` the largest recorded reset value.

The nested entry value `max(μ, ‖h‖∞, ‖g+s‖∞)` is NOT clamped to `barrier_max`. This is the
published choice (WB06 §3.3.1's first restoration barrier parameter), recorded here; it is not a
finding. It is why (a2) takes an arbitrary reset ceiling `M`, not `hi`.

**Covered option settings.** Every option set in which `ipm.monotone_barrier` RESOLVES true: the
default; any `acceptance_mode`, `barrier_governor_mode` or barrier mode with the key set true
(`never_monotone` with the key is refused, OCC:389-393); any `restoration_mode`, `watchdog` on or
off (A5 only holds μ), any `phases` list. NOT covered: the key resolved false (free modes, A9:
μ can rise there), the `kkt_no_numerics` iterations (they only hold μ), and the reported μ after
a stop.

**Rule 7 gaps (exact reals throughout; these apply to every theorem below that is read against
the code).**
* The code's `fm` is IEEE: `fl(0.2·μ)`, `std::pow(μ, 1.5)` and the floor division `/11`. The
  comparisons and `std::min`/`std::max` are exact on doubles; the model's `min`/`max` are ℝ's.
* Monotonicity is exact in IEEE too: μ is assigned only after `new < mu` on doubles. So
  FINITENESS is unconditional in IEEE: a strictly decreasing sequence of doubles bounded below
  by `μ_flo > 0` is finite.
* The κ-bound transfers with `κ` replaced by `κ(1+u)`, `u = 2^-53` (`0.2*mu` is one rounded
  product; no contraction is involved). That transfer is NOT proved here.
* The θ-bound needs `std::pow`'s error, which the standard does not bound: a disclosed gap.
* Release builds use `-ffast-math` (cmake/hven_compile_options.cmake:291); see
  `contracts/ipm-floating-point.md` IFP-14.

**Reused merged results.** `IpmV021.LSTerm.Jwin`, `rung_le_window`, `window_le_iff`
(`IpmLineSearchTermination`). `TinyRowWB06` (`IpmV021Commit`) is consistent with A4's forced
decrease and is not restated.

**Not covered.** Free modes; any claim that a reduction ever happens (these are counts, not
progress); a bound on the number of nested episodes better than the iteration budget; whether the
nested entry values are bounded along a solve; the filter reset at each reduction (A-3.2).
-/

namespace GlobalizationProofs

namespace IpmDriverV021

namespace Barrier

open GlobalizationProofs.IpmV021.LSTerm (Jwin rung_le_window window_le_iff)

/-! ## The definitions -/

/-- The clamped Fiacco–McCormick map, transcribed from IG:2908-2914 (WB06 (7), Ipopt's floor).
Exact reals (rule 7: `fl(0.2·μ)`, `std::pow` and the floor division are IEEE in the code). -/
noncomputable def fm (κ θ fl lo hi μ : ℝ) : ℝ := min (max (max (min (κ * μ) (μ ^ θ)) fl) lo) hi

/-- The effective floor `μ_flo` (A3): `min(max(fl, lo), hi)`. Exact reals (rule 7). -/
noncomputable def muFlo (fl lo hi : ℝ) : ℝ := min (max fl lo) hi

/-- One update of the schedule (A4; IG:3090-3115): μ is held, or lowered by `fm` and strictly
decreases. Exact reals (rule 7: the code's test `new < mu` is on doubles, and is exact). -/
def SchedStep (κ θ fl lo hi μ μ' : ℝ) : Prop := μ' = μ ∨ (μ' = fm κ θ fl lo hi μ ∧ μ' < μ)

/-- The number of strict decreases among the first `T` steps. -/
noncomputable def decCount (μ : ℕ → ℝ) (T : ℕ) : ℕ :=
  ((Finset.range T).filter (fun k => μ (k + 1) < μ k)).card

variable {κ θ fl lo hi μ : ℝ}

/-! ## Helpers -/

/-- Counting one more index. -/
theorem cnt_succ (p : ℕ → Prop) [DecidablePred p] (T : ℕ) :
    ((Finset.range (T + 1)).filter p).card =
      ((Finset.range T).filter p).card + if p T then 1 else 0 := by
  rw [Finset.range_add_one, Finset.filter_insert]
  split_ifs with h
  · rw [Finset.card_insert_of_notMem (by simp)]
  · rfl

/-- `decCount` grows by one exactly at a strict decrease. -/
theorem decCount_succ (μ : ℕ → ℝ) (T : ℕ) :
    decCount μ (T + 1) = decCount μ T + if μ (T + 1) < μ T then 1 else 0 :=
  cnt_succ _ T

/-- A strict decrease along a `SchedStep` is the `fm` branch. -/
theorem sched_step_dec {μ' : ℝ} (h : SchedStep κ θ fl lo hi μ μ') (hdec : μ' < μ) :
    μ' = fm κ θ fl lo hi μ := by
  rcases h with h | ⟨h, _⟩
  · rw [h] at hdec; exact absurd hdec (lt_irrefl _)
  · exact h

/-- `fm_le` with no side condition (the core inequality). -/
theorem fm_le_core : fm κ θ fl lo hi μ ≤ max (min (κ * μ) (μ ^ θ)) (muFlo fl lo hi) := by
  unfold fm muFlo
  rcases le_total (max fl lo) (min (κ * μ) (μ ^ θ)) with h | h
  · rw [max_assoc, max_eq_left h]
    exact (min_le_left _ _).trans (le_max_left _ _)
  · rw [max_assoc, max_eq_right h]
    exact le_max_right _ _

/-! ## The map -/

/-- `fm` never goes below the effective floor. Exact reals (rule 7). -/
theorem fm_ge_flo : muFlo fl lo hi ≤ fm κ θ fl lo hi μ := by
  unfold fm muFlo
  exact min_le_min (max_le_max (le_max_right _ _) le_rfl) le_rfl

set_option linter.unusedVariables false in
/-- Above the floor, `fm` contracts by `min(κμ, μ^θ)`. Exact reals (rule 7: IEEE `fl(0.2·μ)` and
`std::pow`). The approved hypotheses `hθ`, `hμ` are kept; the proof does not need them. -/
theorem fm_le (hθ : 0 < θ) (hμ : 0 < μ) :
    fm κ θ fl lo hi μ ≤ max (min (κ * μ) (μ ^ θ)) (muFlo fl lo hi) :=
  fm_le_core

/-- `fm` cannot lower a μ at or below the floor. Exact reals (rule 7). -/
theorem fm_no_decrease (hμ : μ ≤ muFlo fl lo hi) : ¬ fm κ θ fl lo hi μ < μ :=
  not_lt.mpr (hμ.trans fm_ge_flo)

/-- Converse direction (addition, used by the witness): above the floor, `fm` strictly lowers
μ when `κ < 1`. Exact reals (rule 7). -/
theorem fm_lt_of_flo_lt (hκ1 : κ < 1) (hμ : 0 < μ) (h : muFlo fl lo hi < μ) :
    fm κ θ fl lo hi μ < μ := by
  refine lt_of_le_of_lt fm_le_core (max_lt ?_ h)
  exact (min_le_left _ _).trans_lt (by nlinarith)

/-! ## The schedule -/

/-- A schedule run is antitone (A4: an update never raises μ). Exact reals (rule 7: exact in
IEEE as well, the code's test `new < mu` being on doubles). -/
theorem sched_antitone {μ : ℕ → ℝ} (hstep : ∀ k, SchedStep κ θ fl lo hi (μ k) (μ (k + 1))) :
    Antitone μ := by
  refine antitone_nat_of_succ_le fun k => ?_
  rcases hstep k with h | ⟨_, h⟩
  · exact h.le
  · exact h.le

/-- One reduction from below `max(A, μ_flo)` lands below `max(κA, μ_flo)`. -/
theorem kappa_step (hκ0 : 0 ≤ κ) (hκ1 : κ ≤ 1) (hflo : 0 ≤ muFlo fl lo hi) {A : ℝ}
    (hμ : μ ≤ max A (muFlo fl lo hi)) :
    fm κ θ fl lo hi μ ≤ max (κ * A) (muFlo fl lo hi) := by
  refine fm_le_core.trans (max_le ?_ (le_max_right _ _))
  refine (min_le_left _ _).trans ((mul_le_mul_of_nonneg_left hμ hκ0).trans ?_)
  rw [mul_max_of_nonneg _ _ hκ0]
  exact max_le (le_max_left _ _) ((mul_le_of_le_one_left hflo hκ1).trans (le_max_right _ _))

/-- One reduction from below `max(A, μ_flo)` lands below `max(A^θ, μ_flo)`. -/
theorem theta_step (hθ : 1 ≤ θ) (hflo0 : 0 < muFlo fl lo hi) (hflo1 : muFlo fl lo hi ≤ 1)
    (hμ0 : 0 < μ) {A : ℝ} (hμ : μ ≤ max A (muFlo fl lo hi)) :
    fm κ θ fl lo hi μ ≤ max (A ^ θ) (muFlo fl lo hi) := by
  refine fm_le_core.trans (max_le ?_ (le_max_right _ _))
  refine (min_le_right _ _).trans ((Real.rpow_le_rpow hμ0.le hμ (by linarith)).trans ?_)
  rcases le_total A (muFlo fl lo hi) with h | h
  · rw [max_eq_right h]
    refine le_trans ?_ (le_max_right _ _)
    calc muFlo fl lo hi ^ θ ≤ muFlo fl lo hi ^ (1 : ℝ) :=
          Real.rpow_le_rpow_of_exponent_ge hflo0 hflo1 hθ
      _ = muFlo fl lo hi := Real.rpow_one _
  · rw [max_eq_left h]
    exact le_max_left _ _

set_option linter.unusedVariables false in
/-- **(a1) The κ-bound.** A schedule run from `μ₀ > 0` makes at most `N` strict reductions, for
every horizon `T`, once `κ^N μ₀ ≤ μ_flo`. Exact reals (rule 7: in IEEE the bound transfers with
`κ(1+u)`, not proved here; finiteness alone is unconditional in IEEE). The approved hypotheses
`hθ`, `hμ0` are kept; the proof does not need them. -/
theorem sched_count_le_kappa {μ : ℕ → ℝ} (hκ0 : 0 < κ) (hκ1 : κ < 1) (hθ : 0 < θ)
    (hflo : 0 < muFlo fl lo hi) (hμ0 : 0 < μ 0)
    (hstep : ∀ k, SchedStep κ θ fl lo hi (μ k) (μ (k + 1)))
    {N : ℕ} (hN : κ ^ N * μ 0 ≤ muFlo fl lo hi) (T : ℕ) : decCount μ T ≤ N := by
  have key : ∀ t, μ t ≤ max (κ ^ decCount μ t * μ 0) (muFlo fl lo hi) ∧ decCount μ t ≤ N := by
    intro t
    induction t with
    | zero => simp [decCount]
    | succ t ih =>
      obtain ⟨h1, h2⟩ := ih
      rw [decCount_succ]
      by_cases hd : μ (t + 1) < μ t
      · rw [ite_eq_left hd]
        have hfm := sched_step_dec (hstep t) hd
        have hne : decCount μ t ≠ N := by
          intro he
          rw [he, max_eq_right hN] at h1
          exact fm_no_decrease h1 (by rw [← hfm]; exact hd)
        refine ⟨?_, by omega⟩
        rw [hfm, show κ ^ (decCount μ t + 1) * μ 0 = κ * (κ ^ decCount μ t * μ 0) by ring]
        exact kappa_step hκ0.le hκ1.le hflo.le h1
      · rw [ite_eq_right hd, add_zero]
        refine ⟨?_, h2⟩
        rcases hstep t with h | ⟨_, h⟩
        · rw [h]; exact h1
        · exact absurd h hd
  exact (key T).2

/-- **(a1) at the least `N`** (addition): `N(μ₀) = Jwin κ μ₀ μ_flo = ⌈log_κ(μ_flo/μ₀)⌉₊`, the
least `N` with `κ^N μ₀ ≤ μ_flo` (`window_le_iff`). Exact reals (rule 7, as (a1)). -/
theorem sched_count_le_least {μ : ℕ → ℝ} (hκ0 : 0 < κ) (hκ1 : κ < 1) (hθ : 0 < θ)
    (hflo : 0 < muFlo fl lo hi) (hμ0 : 0 < μ 0)
    (hstep : ∀ k, SchedStep κ θ fl lo hi (μ k) (μ (k + 1))) (T : ℕ) :
    decCount μ T ≤ Jwin κ (μ 0) (muFlo fl lo hi) :=
  sched_count_le_kappa hκ0 hκ1 hθ hflo hμ0 hstep
    (by rw [mul_comm]; exact rung_le_window hκ0 hκ1 hμ0 hflo) T

/-- **(a1') The θ-bound** (superlinear, useful when `μ₀ < 1`): at most `N` strict reductions,
for every horizon `T`, once `μ₀^(θ^N) ≤ μ_flo`. Exact reals (rule 7: the θ-bound needs
`std::pow`'s error, which the standard does not bound; a disclosed gap). -/
theorem sched_count_le_theta {μ : ℕ → ℝ} (hθ : 1 < θ) (hflo0 : 0 < muFlo fl lo hi)
    (hflo1 : muFlo fl lo hi ≤ 1) (hμ0 : 0 < μ 0)
    (hstep : ∀ k, SchedStep κ θ fl lo hi (μ k) (μ (k + 1)))
    {N : ℕ} (hN : μ 0 ^ (θ ^ N) ≤ muFlo fl lo hi) (T : ℕ) : decCount μ T ≤ N := by
  have key : ∀ t, μ t ≤ max (μ 0 ^ (θ ^ decCount μ t)) (muFlo fl lo hi) ∧ 0 < μ t ∧
      decCount μ t ≤ N := by
    intro t
    induction t with
    | zero => simp [decCount, hμ0]
    | succ t ih =>
      obtain ⟨h1, hp, h2⟩ := ih
      rw [decCount_succ]
      by_cases hd : μ (t + 1) < μ t
      · rw [ite_eq_left hd]
        have hfm := sched_step_dec (hstep t) hd
        have hne : decCount μ t ≠ N := by
          intro he
          rw [he, max_eq_right hN] at h1
          exact fm_no_decrease h1 (by rw [← hfm]; exact hd)
        refine ⟨?_, ?_, by omega⟩
        · rw [hfm, pow_succ, Real.rpow_mul hμ0.le]
          exact theta_step hθ.le hflo0 hflo1 hp h1
        · rw [hfm]; exact hflo0.trans_le fm_ge_flo
      · rw [ite_eq_right hd, add_zero]
        rcases hstep t with h | ⟨_, h⟩
        · rw [h]; exact ⟨h1, hp, h2⟩
        · exact absurd h hd
  exact (key T).2.2

set_option linter.unusedVariables false in
/-- **(a2) Resets: the per-solve bound.** Between resets the run is a schedule (`k ∉ R`). Each
segment starts at most at `M` (`h0`, `hR`), and `κ^N M ≤ μ_flo`. Then, for every horizon `T`,
the reductions are at most `N · (resets + 1)`.

Read against a solve: `R` is the set of phase starts, nested entries and nested returns, and
`M = max(barrier_initial, max_e μ̄_e)`, with `μ̄_e = max(μ, ‖h‖∞, ‖g+s‖∞)` at entry `e` (not
clamped to `barrier_max`: the published choice, WB06 §3.3.1, recorded; not a finding). **Two
inputs of this bound are unbounded by design:**
* **the number of phases** (any `phases` list is accepted; the default runs one, OPT:400);
* **the number of returning nested episodes**: under `ipm.line_search_alpha_min` a returning
  episode is not counted against `max_restoration_entries` (restoration.h:120-123;
  OPT:261-267), so it is limited only by the iteration budget (the loop at IS:3819).

So `resets` can grow with `T`, and this theorem gives no `T`-independent per-solve bound; it is a
count in terms of the observed resets. `M` itself depends on the data (`‖h‖∞`, `‖g+s‖∞` at each
entry). Conditional on H-A-SCHED [EMPIRICAL] for the reading against the code (module
docstring). Exact reals (rule 7: the κ(1+u) transfer is not proved here). The approved
hypotheses `hθ`, `hpos` are kept; the proof does not need them. -/
theorem sched_count_resets {μ : ℕ → ℝ} (hκ0 : 0 < κ) (hκ1 : κ < 1) (hθ : 0 < θ)
    (hflo : 0 < muFlo fl lo hi)
    {R : Set ℕ} [DecidablePred (· ∈ R)] (hpos : ∀ k, 0 < μ k)
    (hstep : ∀ k, k ∈ R ∨ SchedStep κ θ fl lo hi (μ k) (μ (k + 1)))
    {M : ℝ} (h0 : μ 0 ≤ M) (hR : ∀ k ∈ R, μ (k + 1) ≤ M) {N : ℕ}
    (hN : κ ^ N * M ≤ muFlo fl lo hi) (T : ℕ) :
    ((Finset.range T).filter (fun k => k ∉ R ∧ μ (k + 1) < μ k)).card ≤
      N * (((Finset.range T).filter (· ∈ R)).card + 1) := by
  have key : ∀ t, ∃ c ≤ N, μ t ≤ max (κ ^ c * M) (muFlo fl lo hi) ∧
      ((Finset.range t).filter (fun k => k ∉ R ∧ μ (k + 1) < μ k)).card ≤
        N * ((Finset.range t).filter (· ∈ R)).card + c := by
    intro t
    induction t with
    | zero => exact ⟨0, Nat.zero_le _, by simp [h0], by simp⟩
    | succ t ih =>
      obtain ⟨c, hcN, h1, h2⟩ := ih
      rw [cnt_succ, cnt_succ]
      by_cases hr : t ∈ R
      · have hn : ¬ (t ∉ R ∧ μ (t + 1) < μ t) := fun h => h.1 hr
        rw [ite_eq_right hn, ite_eq_left hr]
        refine ⟨0, Nat.zero_le _, by simpa using (hR t hr).trans (le_max_left _ _), ?_⟩
        rw [Nat.mul_succ]
        generalize N * ((Finset.range t).filter (· ∈ R)).card = X at h2 ⊢
        omega
      · rw [ite_eq_right hr, add_zero]
        have hs := (hstep t).resolve_left hr
        by_cases hd : μ (t + 1) < μ t
        · rw [ite_eq_left ⟨hr, hd⟩]
          have hfm := sched_step_dec hs hd
          have hne : c ≠ N := by
            intro he
            rw [he, max_eq_right hN] at h1
            exact fm_no_decrease h1 (by rw [← hfm]; exact hd)
          refine ⟨c + 1, by omega, ?_, by omega⟩
          rw [hfm, show κ ^ (c + 1) * M = κ * (κ ^ c * M) by ring]
          exact kappa_step hκ0.le hκ1.le hflo.le h1
        · have hn : ¬ (t ∉ R ∧ μ (t + 1) < μ t) := fun h => hd h.2
          rw [ite_eq_right hn, add_zero]
          refine ⟨c, hcN, ?_, h2⟩
          rcases hs with h | ⟨_, h⟩
          · rw [h]; exact h1
          · exact absurd h hd
  obtain ⟨c, hcN, _, h2⟩ := key T
  rw [Nat.mul_succ]
  generalize N * ((Finset.range T).filter (· ∈ R)).card = X at h2 ⊢
  omega

/-! ## Rule 6 consistency witnesses

Three instances, all with NON-ZERO counts.
* `bw*`: the exact toy run of the statements note (`κ = 1/2`, `θ = 2`, `fl = 1/16`, `lo = 0`,
  `hi = 1`; `μ = 1/2, 1/4, 1/16, 1/16, …`): two reductions; (a1) holds with `N = 3`, (a1') with
  `N = 2` (tight).
* `bw2*`: the (a2) instance: the same constants with one reset to `M = 1` at `k = 2`
  (`R = {1}`): four reductions, bound `4 · (1 + 1) = 8`.
* `ship*`: the SHIPPED-constant check, PROVED (not only computed): `μ₀ = barrier_initial = 0.1`
  (OPT:410), `κ = 0.2`, `θ = 1.5` (MG:29-30), `fl = min(1e-6, 1e-6)/(10 + 1)` (IG:2909, the
  default tolerances), `lo = barrier_min = 1e-12`, `hi = barrier_max = 100` (OPT:414-418). The
  floor is `μ_flo = 1e-6/11`. The run `shipRun` is the schedule itself (reduce while `fm`
  lowers μ). The least κ-bound is 9 (`ship_kappa_least`), the least θ-bound is 5
  (`ship_theta_N`, `ship_theta_not4`), and the run makes EXACTLY 5 reductions
  (`ship_count_eq`): the θ-bound is tight. Exact reals, as every theorem above (rule 7: the
  code's run is in IEEE).

NOT exercised: `lo > fl` (the `barrier_min` clamp binding), `hi < μ` (the clamp from above,
reached at a nested entry with `μ̄ > barrier_max`), the tiny-step trigger, a run with several
nested episodes, a varying `lo` (under `ipm.gradient_scaling`, CTX:241-246), and IEEE
arithmetic. -/

/-! ### The toy run -/

/-- The toy run: `1/2, 1/4, 1/16, 1/16, …`. -/
noncomputable def bwμ : ℕ → ℝ
  | 0 => 1 / 2
  | 1 => 1 / 4
  | _ => 1 / 16

theorem bw_flo : muFlo (1 / 16) 0 1 = 1 / 16 := by norm_num [muFlo]

theorem bw_step : ∀ k, SchedStep (1 / 2) 2 (1 / 16) 0 1 (bwμ k) (bwμ (k + 1))
  | 0 => Or.inr ⟨by norm_num [bwμ, fm], by norm_num [bwμ]⟩
  | 1 => Or.inr ⟨by norm_num [bwμ, fm], by norm_num [bwμ]⟩
  | _ + 2 => Or.inl rfl

theorem bw_kappa (T : ℕ) : decCount bwμ T ≤ 3 :=
  sched_count_le_kappa (by norm_num) (by norm_num) (by norm_num) (by rw [bw_flo]; norm_num)
    (by norm_num [bwμ]) bw_step (by rw [bw_flo]; norm_num [bwμ]) T

theorem bw_theta (T : ℕ) : decCount bwμ T ≤ 2 :=
  sched_count_le_theta (by norm_num) (by rw [bw_flo]; norm_num) (by rw [bw_flo]; norm_num)
    (by norm_num [bwμ]) bw_step (by rw [bw_flo]; norm_num [bwμ]) T

/-- Two reductions: the θ-bound is tight on the toy run. -/
theorem bw_count : decCount bwμ 3 = 2 := by
  rw [decCount_succ, decCount_succ, decCount_succ]
  norm_num [decCount, bwμ]

/-- **The toy witness.** Every hypothesis of (a1) and (a1') holds, and the run makes two
reductions, within both bounds. -/
theorem barrierWitness :
    (∀ k, SchedStep (1 / 2) 2 (1 / 16) 0 1 (bwμ k) (bwμ (k + 1))) ∧
      (∀ T, decCount bwμ T ≤ 3) ∧ (∀ T, decCount bwμ T ≤ 2) ∧ decCount bwμ 3 = 2 :=
  ⟨bw_step, bw_kappa, bw_theta, bw_count⟩

/-! ### The reset run -/

/-- The reset run: `1/2, 1/4` then a reset to `1` at `k = 2`, then `1/2, 1/4, 1/16, 1/16, …`. -/
noncomputable def bw2μ : ℕ → ℝ
  | 0 => 1 / 2
  | 1 => 1 / 4
  | 2 => 1
  | 3 => 1 / 2
  | 4 => 1 / 4
  | _ => 1 / 16

/-- The reset set `R = {1}` (the step from `k = 1` to `k = 2`). -/
def bw2R : Set ℕ := {k | k = 1}

instance : DecidablePred (· ∈ bw2R) := fun k => inferInstanceAs (Decidable (k = 1))

theorem bw2_step : ∀ k, k ∈ bw2R ∨ SchedStep (1 / 2) 2 (1 / 16) 0 1 (bw2μ k) (bw2μ (k + 1))
  | 0 => Or.inr (Or.inr ⟨by norm_num [bw2μ, fm], by norm_num [bw2μ]⟩)
  | 1 => Or.inl rfl
  | 2 => Or.inr (Or.inr ⟨by norm_num [bw2μ, fm], by norm_num [bw2μ]⟩)
  | 3 => Or.inr (Or.inr ⟨by norm_num [bw2μ, fm], by norm_num [bw2μ]⟩)
  | 4 => Or.inr (Or.inr ⟨by norm_num [bw2μ, fm], by norm_num [bw2μ]⟩)
  | _ + 5 => Or.inr (Or.inl rfl)

theorem bw2_resets (T : ℕ) :
    ((Finset.range T).filter (fun k => k ∉ bw2R ∧ bw2μ (k + 1) < bw2μ k)).card ≤
      4 * (((Finset.range T).filter (· ∈ bw2R)).card + 1) :=
  sched_count_resets (M := 1) (by norm_num) (by norm_num) (θ := 2) (by norm_num)
    (by rw [bw_flo]; norm_num)
    (fun k => by
      match k with
      | 0 | 1 | 2 | 3 | 4 => norm_num [bw2μ]
      | _ + 5 => norm_num [bw2μ])
    bw2_step (by norm_num [bw2μ])
    (fun k hk => by rw [show k = 1 from hk]; norm_num [bw2μ]) (by rw [bw_flo]; norm_num) T

/-- Four reductions and one reset by `T = 6`. -/
theorem bw2_count :
    ((Finset.range 6).filter (fun k => k ∉ bw2R ∧ bw2μ (k + 1) < bw2μ k)).card = 4 ∧
      ((Finset.range 6).filter (· ∈ bw2R)).card = 1 := by
  constructor
  · rw [cnt_succ, cnt_succ, cnt_succ, cnt_succ, cnt_succ, cnt_succ]
    norm_num [bw2μ, bw2R]
  · rw [cnt_succ, cnt_succ, cnt_succ, cnt_succ, cnt_succ, cnt_succ]
    norm_num [bw2R]

/-! ### The shipped-constant check -/

/-- `κ_μ = kBarrierKappaMu = 0.2` (MG:29). -/
noncomputable def κS : ℝ := 1 / 5
/-- `θ_μ = kBarrierThetaMu = 1.5` (MG:30). -/
noncomputable def θS : ℝ := 3 / 2
/-- The floor `min(bar_tol, kkt_tol)/(kBarrierTolFactor + 1)` at the default tolerances `1e-6`
(IG:2909, MG:31). -/
noncomputable def flS : ℝ := min (1 / 10 ^ 6) (1 / 10 ^ 6) / (10 + 1)
/-- `barrier_min = 1e-12` (OPT:418). -/
noncomputable def loS : ℝ := 1 / 10 ^ 12
/-- `barrier_max = 100` (OPT:414). -/
noncomputable def hiS : ℝ := 100

/-- The shipped run: from `barrier_initial = 0.1` (OPT:410), reduce while `fm` lowers μ (A4). -/
noncomputable def shipRun : ℕ → ℝ
  | 0 => 1 / 10
  | k + 1 =>
    if fm κS θS flS loS hiS (shipRun k) < shipRun k then fm κS θS flS loS hiS (shipRun k)
    else shipRun k

theorem ship_flo : muFlo flS loS hiS = 1 / 11000000 := by
  norm_num [muFlo, flS, loS, hiS]

theorem ship_step (k : ℕ) : SchedStep κS θS flS loS hiS (shipRun k) (shipRun (k + 1)) := by
  show SchedStep _ _ _ _ _ _ (if _ then _ else _)
  split_ifs with h
  · exact Or.inr ⟨rfl, h⟩
  · exact Or.inl rfl

theorem ship_kappa (T : ℕ) : decCount shipRun T ≤ 9 :=
  sched_count_le_kappa (by norm_num [κS]) (by norm_num [κS]) (by norm_num [θS])
    (by rw [ship_flo]; norm_num) (by norm_num [shipRun]) ship_step
    (by rw [ship_flo]; norm_num [κS, shipRun]) T

/-- The least κ-bound at the shipped constants is 9: `N(0.1) = Jwin 0.2 0.1 μ_flo = 9`. -/
theorem ship_kappa_least : Jwin κS (1 / 10) (muFlo flS loS hiS) = 9 := by
  have hk0 : (0 : ℝ) < κS := by norm_num [κS]
  have hk1 : κS < 1 := by norm_num [κS]
  have hf : (0 : ℝ) < muFlo flS loS hiS := by rw [ship_flo]; norm_num
  have h9 := (window_le_iff (a := 1 / 10) hk0 hk1 (by norm_num) hf 9).mpr (by rw [ship_flo]; norm_num [κS])
  have h8 : ¬ Jwin κS (1 / 10) (muFlo flS loS hiS) ≤ 8 := fun h =>
    absurd ((window_le_iff (a := 1 / 10) hk0 hk1 (by norm_num) hf 8).mp h) (by rw [ship_flo]; norm_num [κS])
  omega

/-- `x^(3/2)` squared is `x^3`. -/
theorem rpow_three_halves_sq {x : ℝ} (hx : 0 ≤ x) : (x ^ (3 / 2 : ℝ)) ^ 2 = x ^ 3 := by
  rw [← Real.rpow_natCast, ← Real.rpow_mul hx]; norm_num

/-- The θ-bound holds at `N = 5`: `0.1^(1.5^5) ≤ μ_flo`. -/
theorem ship_theta_N : (1 / 10 : ℝ) ^ (θS ^ 5) ≤ muFlo flS loS hiS := by
  rw [ship_flo]
  have hx0 : (0 : ℝ) < 1 / 10 := by norm_num
  have h1 : (1 / 10 : ℝ) ^ (θS ^ 5) ≤ (1 / 10 : ℝ) ^ (15 / 2 : ℝ) :=
    Real.rpow_le_rpow_of_exponent_ge hx0 (by norm_num) (by norm_num [θS])
  have h2 : ((1 / 10 : ℝ) ^ (15 / 2 : ℝ)) ^ 2 = (1 / 10) ^ 15 := by
    rw [← Real.rpow_natCast, ← Real.rpow_mul hx0.le]; norm_num
  have h3 : (1 / 10 : ℝ) ^ (15 / 2 : ℝ) ≤ 1 / 11000000 := by
    rw [← pow_le_pow_iff_left₀ (Real.rpow_nonneg hx0.le _) (by norm_num) (two_ne_zero), h2]
    norm_num
  exact h1.trans h3

/-- The θ-bound fails at `N = 4`: `0.1^(1.5^4) > μ_flo`, so 5 is the least θ-bound. -/
theorem ship_theta_not4 : ¬ (1 / 10 : ℝ) ^ (θS ^ 4) ≤ muFlo flS loS hiS := by
  rw [ship_flo, not_le]
  have hx0 : (0 : ℝ) < 1 / 10 := by norm_num
  have h1 : (1 / 10 : ℝ) ^ (6 : ℝ) ≤ (1 / 10 : ℝ) ^ (θS ^ 4) :=
    Real.rpow_le_rpow_of_exponent_ge hx0 (by norm_num) (by norm_num [θS])
  refine lt_of_lt_of_le ?_ h1
  norm_num

theorem ship_theta (T : ℕ) : decCount shipRun T ≤ 5 :=
  sched_count_le_theta (by norm_num [θS]) (by rw [ship_flo]; norm_num) (by rw [ship_flo]; norm_num)
    (by norm_num [shipRun]) ship_step ship_theta_N T

/-- A lower bound carried through one shipped reduction: if `ℓ ≤ μ`, `ℓ' ≤ κℓ` and
`ℓ'^2 ≤ ℓ^3`, then `ℓ' ≤ fm μ`. -/
theorem ship_fm_ge {ℓ ℓ' μ : ℝ} (hℓ : 0 ≤ ℓ) (hℓ' : 0 ≤ ℓ') (hμ : ℓ ≤ μ) (h1 : ℓ' ≤ κS * ℓ)
    (h2 : ℓ' ^ 2 ≤ ℓ ^ 3) (hhi : ℓ' ≤ hiS) : ℓ' ≤ fm κS θS flS loS hiS μ := by
  unfold fm
  refine le_min ?_ hhi
  refine le_trans ?_ (le_max_left _ _)
  refine le_trans ?_ (le_max_left _ _)
  refine le_min (h1.trans (mul_le_mul_of_nonneg_left hμ (by norm_num [κS]))) ?_
  have h3 : ℓ' ≤ ℓ ^ θS := by
    rw [← pow_le_pow_iff_left₀ hℓ' (Real.rpow_nonneg hℓ _) two_ne_zero, θS,
      rpow_three_halves_sq hℓ]
    exact h2
  exact h3.trans (Real.rpow_le_rpow hℓ hμ (by norm_num [θS]))

/-- Above the floor the shipped run reduces. -/
theorem ship_succ {k : ℕ} (hp : 0 < shipRun k) (h : muFlo flS loS hiS < shipRun k) :
    shipRun (k + 1) = fm κS θS flS loS hiS (shipRun k) ∧ shipRun (k + 1) < shipRun k := by
  have hlt := fm_lt_of_flo_lt (κ := κS) (θ := θS) (fl := flS) (lo := loS) (hi := hiS)
    (by norm_num [κS]) hp h
  have he : shipRun (k + 1) = fm κS θS flS loS hiS (shipRun k) := by
    show (if _ then _ else _) = _
    rw [ite_eq_left hlt]
  exact ⟨he, he ▸ hlt⟩

/-- **The shipped-constant check.** The shipped run makes EXACTLY five reductions,
`0.1 → 0.02 → ≈2.83e-3 → ≈1.50e-4 → ≈1.84e-6 → μ_flo` (lower bounds `1/50`, `28/10^4`,
`148/10^6`, `18/10^7`, all above `μ_flo = 1e-6/11`), so the θ-bound 5 is tight; the κ-bound is 9.
Exact reals (rule 7: the code's run is IEEE; `std::pow` is not bounded by the standard). -/
theorem ship_count_eq : decCount shipRun 5 = 5 := by
  have hF : muFlo flS loS hiS = 1 / 11000000 := ship_flo
  have l0 : (1 / 10 : ℝ) ≤ shipRun 0 := le_rfl
  have s0 := ship_succ (k := 0) (by norm_num [shipRun]) (by rw [hF]; norm_num [shipRun])
  have l1 : (1 / 50 : ℝ) ≤ shipRun 1 := by
    rw [s0.1]; exact ship_fm_ge (by norm_num) (by norm_num) l0 (by norm_num [κS]) (by norm_num)
      (by norm_num [hiS])
  have s1 := ship_succ (k := 1) (by linarith) (by rw [hF]; linarith)
  have l2 : (28 / 10 ^ 4 : ℝ) ≤ shipRun 2 := by
    rw [s1.1]; exact ship_fm_ge (by norm_num) (by norm_num) l1 (by norm_num [κS]) (by norm_num)
      (by norm_num [hiS])
  have s2 := ship_succ (k := 2) (by linarith) (by rw [hF]; linarith)
  have l3 : (148 / 10 ^ 6 : ℝ) ≤ shipRun 3 := by
    rw [s2.1]; exact ship_fm_ge (by norm_num) (by norm_num) l2 (by norm_num [κS]) (by norm_num)
      (by norm_num [hiS])
  have s3 := ship_succ (k := 3) (by linarith) (by rw [hF]; linarith)
  have l4 : (18 / 10 ^ 7 : ℝ) ≤ shipRun 4 := by
    rw [s3.1]; exact ship_fm_ge (by norm_num) (by norm_num) l3 (by norm_num [κS]) (by norm_num)
      (by norm_num [hiS])
  have s4 := ship_succ (k := 4) (by linarith) (by rw [hF]; linarith)
  have hall : ∀ k ∈ Finset.range 5, shipRun (k + 1) < shipRun k := by
    intro k hk
    rw [Finset.mem_range] at hk
    interval_cases k
    · exact s0.2
    · exact s1.2
    · exact s2.2
    · exact s3.2
    · exact s4.2
  unfold decCount
  rw [Finset.filter_true_of_mem hall, Finset.card_range]

/-- **The shipped witness.** At the shipped constants every hypothesis of (a1) and (a1') holds
(`ship_step`, the floor `1e-6/11`), the least κ-bound is 9, the least θ-bound is 5, and the run
makes exactly 5 reductions. -/
theorem shippedWitness :
    (∀ k, SchedStep κS θS flS loS hiS (shipRun k) (shipRun (k + 1))) ∧
      muFlo flS loS hiS = 1 / 11000000 ∧
      Jwin κS (1 / 10) (muFlo flS loS hiS) = 9 ∧
      (1 / 10 : ℝ) ^ (θS ^ 5) ≤ muFlo flS loS hiS ∧ ¬ (1 / 10 : ℝ) ^ (θS ^ 4) ≤ muFlo flS loS hiS ∧
      (∀ T, decCount shipRun T ≤ 9) ∧ (∀ T, decCount shipRun T ≤ 5) ∧ decCount shipRun 5 = 5 :=
  ⟨ship_step, ship_flo, ship_kappa_least, ship_theta_N, ship_theta_not4, ship_kappa, ship_theta,
    ship_count_eq⟩

end Barrier

end IpmDriverV021

end GlobalizationProofs
