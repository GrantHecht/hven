import GlobalizationProofs.IpmStepRules

/-!
# IPM driver for v0.2.1, (b): slack and multiplier positivity without the per-trial reset

**Status: PROVED; REVIEWED 2026-12-17.** Statements (b) of `notes/ipm-driver-v021-statements.md`, approved
2026-12-17 as drafted, with one decision on the τ rounding gap (disclosed below as gap (ii)). Code
anchors are pinned at `907091f84` (re-anchored 2026-12-17 from `d1b883faf`; `contracts/README.md`, IPM section, records the re-anchor); the file abbreviations (IS, IG, BM, OCC, REG, IMPL, …) are the
statements note's. Kind (A) where a definition transcribes a code expression (each one names its
anchor), kind (B) otherwise: theorems about the transcription, not claims that a solver run does
anything.

**Setting.** `ipm.slack_reset_rule = 2` (the default, REG:281; resolved to 0 only under
`kClassicMerit` with the key unset, OCC:143, :156-157). Under rule 2 the residual completion
writes only `g + S − relax` and never `S` (BM:84-90), so the rule-0 results of `IpmSlackReset`
(the per-trial reset) do not apply: positivity of the stored slack must come from the
fraction-to-boundary rule and the tiny-slack relaxation alone.

**What is modelled.** A state `PSt` carries the blocks the invariant reads: the slacks `s`, the
slack multipliers `lam` (`λ_I`), the bound multipliers `z`, and the bound distances `d` (one per
bound multiplier). `Inv` is componentwise positivity of all four. `PStep` has one constructor per
committed write of the default search (the statements note's B1–B3):
* `step`: the fraction-to-boundary commit (B1.2, B2.2-3, B3.2-3; IS:6401-6412, the caps
  IG:972-1055; WB06 (14c), (15a)-(15b)), followed by the κ_Σ clamps at `μc` against the NEW `s`
  and `d` (IS:6450-6453 → IS:711-743; WB06 (16));
* `stepNC` (added 2026-12-17): the same commit with `ipm.slack_multiplier_clamp` OFF: `λ_I` is
  not clamped (`clamp_slack_mults` false, IS:646-647), `z` is stepped and clamped when bounds
  exist; with no bounds as well, `apply_bound_dual_step` does not run at all (IS:6447-6448),
  which is `stepNC` at `q = 0` (the `z` and `d` blocks are empty);
* `relax`: the tiny-slack relaxation (B1.3; IS:6480-6496, BM:100-125; WB06 §3.5);
* `entry`: the nested entry `min(·, ρ)` (B2.4, B3.4; IS:1802-1811);
* `exit`: the nested return (B2.5, B3.5; IS:1926-2043), from entry values `le`, `ze`;
* `revert`: a rollback or a phase re-init to a state the invariant holds at (B1.4, B1.5;
  IS:3953-3957, IS:8662). Its premise `Inv` of the target is discharged from the run for a return
  to an earlier index by `prun_inv_revert` (the non-finite rollback, the watchdog revert
  IG:1997-2004 and the watchdog cancel IG:2024-2026).

**What is proved.**
* The helpers: `kSigmaClamp_pos` (the clamp is positive for ANY input `z`), `kSigmaClamp_mem`
  (it lands in `[μ/(κd), κμ/d]`), `relaxSlack_ge` (the relaxed slack is at least
  `min(smin, mv) > 0` from ANY input, `s ≤ 0` included), `relaxSlack_raises` (it never lowers a
  positive slack).
* `pstep_inv`: every committed transition preserves `Inv`; `prun_inv`: a run of them keeps `Inv`
  at every index, with `τ` per iteration (`τ : ℕ → ℝ`, as the note's final signature says).
* `trial_slack_pos` (B5): every rung's trial slack `s + a·ds` is positive, so the trial's
  `log(S)` (IG:870-871) is defined.

**Additions (each listed here).**
* Binders: `autoImplicit` is off in this project, so the statements' auto-bound names
  (`κ μ d`, `smin mv`, `s`, `m q`, …) are declared as implicit binders. No hypothesis changes.
* `prun_inv_upto` (the PREFIX form, with `τ` and `smin` per iteration). Two reasons. (1) The
  note says `exit`'s `hle`/`hze` are discharged "by `prun_inv` at the entry index (strong
  induction)": to build the `exit` step at index `N` one needs `Inv` at the entry index `j ≤ N`
  from the steps BEFORE `N` alone, which is the prefix form. (2) `s_min = eps·min(1, step_mu)`
  (IS:6480-6496) varies with the barrier parameter, so the code's run is a run of
  `PStep (τ k) κ ρ (smin k) mv`, not of one fixed `smin`. `prun_inv` (fixed `smin`, as approved)
  is the special case.
* Added 2026-12-17 (review fix round): the constructor `stepNC` (`ipm.slack_multiplier_clamp`
  off); `pstep_inv`, `prun_inv`, `prun_inv_upto` keep their names and statements and now cover
  it. `prun_inv_revert`: returns to an earlier index, discharging `revert`'s premise from the run.
  Witnesses `stepNCWitness` and `revertWitness`.

**Covered option settings** (the note's list). `ipm.slack_reset_rule = 2`, with
`ipm.undamped_bound_multiplier_step` either way (`az = Lmax` or `alpha·Lmax`) and
`ipm.slack_multiplier_clamp` either way (on: `step`; off: `stepNC`, `λ_I` unclamped and its
positivity read off `hl` through (15b); restated 2026-12-17: the earlier text read the key-off
commit as a `step` instance, which it is not, since the clamp does not run on `λ_I`, IS:646-647,
nor at all without bounds, IS:6447-6448); the monotone key either way (`μc > 0` is all that is
used); `ipm.unit_multiplier_start` either way; `restoration_mode` `kL1Nested` or `kOff`; the step
rule `kEqualityMultipliersPrimal` or `kAllMinimum` (`block_min_safe`); `watchdog` on, whose revert
(IG:1997-2004) and cancel (IG:2024-2026) return to the snapshot (IG:1959-1961) of an earlier
committed state, `prun_inv_revert` (the revert's zero-step commit, the clamp at `alpha = 0`, is a
`step` or `stepNC` from that state with `a = az = 0`). [EMPIRICAL] H-B-WRITES:
B1–B3 list every write of `s`, `λ_I`, `z`, `d` under the covered settings, and each is an
instance of a `PStep` constructor, or a return to an earlier committed state (checked by grep
of IS and IG at `d1b883faf`, re-checked over the diff to `907091f84`, which adds no write of these; the row H-B-WRITES of `contracts/ipm-driver-v021-hypotheses.md`
asserts `Inv` at IS:6497 in the test build).

**Rule 7 gaps (exact reals throughout; these apply to every theorem below that is read against
the code).**
* **(i) The cap is rounded.** `an = fl(−τ s/ds)` can exceed the exact cap by one ulp, so
  `fl(s + an·ds)` can fall below `(1−τ)s` by `O(u·s)`. It stays positive while `1 − τ ≫ u`,
  i.e. `μ ≫ 2^-53` (B4).
* **(ii) τ rounds to 1.** `τ = max(fraction_to_boundary, 1 − μ)` (IMPL:1980-1984) is in `(0,1)`
  in ℝ, but in IEEE `fl(1 − μ) = 1` once `μ < 2^-54 ≈ 5.6e-17` (round to nearest). μ never falls
  below `μ_flo = min(max(min(tolerances)/11, barrier_min), barrier_max)` (A3 of the note), so this
  needs BOTH tolerances below about `6.1e-16` (`11·2^-54`) AND `barrier_min < 2^-54` (default
  `1e-12`, the clamp at IG:2932; lowered under `ipm.gradient_scaling`, CTX:243-248). At the
  defaults it cannot happen (corrected 2026-12-17: the earlier text gave `1.2e-15` and omitted
  `barrier_min`). Then the margin `(1 − τ)s` is 0 and
  IEEE positivity of `s + α ds` is NOT implied. Outside a nested phase `relax` restores it at the
  commit (`relaxSlack_ge` works from ANY input; the min/max are exact and `s_min ≥ DBL_MIN`,
  BM:112-114). **Registered v0.2.4 item** (not a release item): cap `τ` at `1 − eps`, or refuse
  such tolerances.
* **The nested-phase gap.** Inside a nested phase no relaxation runs, so under (ii) nothing
  restores `s`: the gap is OPEN there, as it is for the trial's `log(S)` at every rung before
  the commit (`trial_slack_pos` holds in ℝ only).
* **(iii) Underflow and NaN.** `μc/(κ_Σ d)` underflows to 0 only for `d > μc·~1e298`. A NaN `z`
  or `λ` passes through `kSigmaClamp` (`std::max`/`std::min` return their first argument on a
  NaN comparison) and through `relaxSlack`'s `μ/λ`; the non-finite screens (IFP-5) do not cover
  the multipliers.
* **(iv) Same bits at trial and commit.** The trial's `s + α ds` and the commit's are the same
  expression; their bitwise equality under contraction is `contracts/ipm-floating-point.md`
  IFP-3 (re-anchored: IG:823, IS:6401).

**Not covered.** The elastic pairs `(n, p, z_n, z_p)` of a nested phase (their caps join
`Smax`/`Lmax`, IG:1031-1034, but their own commit and re-centre are not modelled); the bound
distance `d` under the proximal restoration's prox term; the far-slack multiplier recovery
(BM:153-162; it changes `dλ` BEFORE the caps, IS:5460 then :5584, so it is covered implicitly);
rules 0 and 1; the equality multipliers (free sign, `IpmStepRules.eqmult_sign_unprotected`).

**Reused merged results.** `IpmStepRules.ftbAlpha`, `ftb_keeps_positive`, `block_min_safe`,
`ftbAlpha_pos`. The definitions `PosV`, `kSigmaClamp`, `relaxSlack` are owned here and read by
`IpmV021Conform` ((c)).
-/

namespace GlobalizationProofs

namespace IpmDriverV021

namespace Positivity

open GlobalizationProofs.IpmStepRules (ftbAlpha ftb_keeps_positive block_min_safe)

/-! ## The definitions and the helpers -/

/-- Componentwise positivity. -/
def PosV {n : ℕ} (v : Fin n → ℝ) : Prop := ∀ i, 0 < v i

/-- WB06 (16) and IS:720-724: the κ_Σ clamp of a multiplier `z` against the distance `d`. Exact
reals (rule 7: gap (iii)). -/
noncomputable def kSigmaClamp (κ μ d z : ℝ) : ℝ := max (min z (κ * μ / d)) (μ / (κ * d))

/-- BM:100-125 (WB06 §3.5): the tiny-slack raise, one component. Exact reals (rule 7: gaps (ii),
(iii)). -/
noncomputable def relaxSlack (μ lam smin mv s : ℝ) : ℝ :=
  if s < smin then min (max (μ / lam) smin) (max s 0 + mv) else s

/-- The κ_Σ clamp is positive for ANY multiplier `z`: its lower end `μ/(κd)` is. Exact reals
(rule 7: gap (iii), a NaN `z` passes through `std::max`). -/
theorem kSigmaClamp_pos {κ μ d : ℝ} (hκ : 0 < κ) (hμ : 0 < μ) (hd : 0 < d) (z : ℝ) :
    0 < kSigmaClamp κ μ d z :=
  lt_of_lt_of_le (div_pos hμ (mul_pos hκ hd)) (le_max_right _ _)

/-- The κ_Σ clamp lands in its interval `[μ/(κd), κμ/d]` (WB06 (16); IS:720-724). Exact reals
(rule 7: gap (iii)). -/
theorem kSigmaClamp_mem {κ μ d : ℝ} (hκ : 1 ≤ κ) (hμ : 0 < μ) (hd : 0 < d) (z : ℝ) :
    μ / (κ * d) ≤ kSigmaClamp κ μ d z ∧ kSigmaClamp κ μ d z ≤ κ * μ / d := by
  have hκ0 : 0 < κ := by linarith
  have hb : μ / (κ * d) ≤ κ * μ / d := by
    rw [div_le_div_iff₀ (mul_pos hκ0 hd) hd]
    have h1 : 0 ≤ (κ - 1) * (κ + 1) := mul_nonneg (by linarith) (by linarith)
    nlinarith [mul_pos hμ hd]
  exact ⟨le_max_right _ _, max_le (min_le_right _ _) hb⟩

/-- The relaxed slack is at least `min(smin, mv) > 0` from ANY input `s`, including `s ≤ 0`
(BM:100-125; WB06 §3.5). This is what restores positivity at a commit outside a nested phase
under gap (ii). Exact reals (rule 7: the min/max are exact in IEEE; `μ/λ` is gap (iii)). -/
theorem relaxSlack_ge {smin mv : ℝ} (hsmin : 0 < smin) (hmv : 0 < mv) (μ lam s : ℝ) :
    min smin mv ≤ relaxSlack μ lam smin mv s ∧ 0 < relaxSlack μ lam smin mv s := by
  have hge : min smin mv ≤ relaxSlack μ lam smin mv s := by
    unfold relaxSlack
    split_ifs with h
    · refine le_min ?_ ?_
      · exact le_trans (min_le_left _ _) (le_max_right _ _)
      · have := le_max_right s 0
        exact le_trans (min_le_right _ _) (by linarith)
    · exact le_trans (min_le_left _ _) (not_lt.mp h)
  exact ⟨hge, lt_of_lt_of_le (lt_min hsmin hmv) hge⟩

/-- The relaxation never lowers a positive slack (C5 of the note: both arguments of the `min`
exceed `s` when `0 < s < smin`). Exact reals (rule 7). -/
theorem relaxSlack_raises {s mv : ℝ} (hs : 0 < s) (hmv : 0 < mv) (μ lam smin : ℝ) :
    s ≤ relaxSlack μ lam smin mv s := by
  unfold relaxSlack
  split_ifs with h
  · refine le_min (le_max_of_le_right h.le) ?_
    rw [max_eq_left hs.le]; linarith
  · exact le_rfl

/-! ## The state, the invariant and the committed transitions -/

/-- The blocks the invariant reads: slacks `s`, slack multipliers `lam`, bound multipliers `z`,
and bound distances `d` (one per bound multiplier). -/
structure PSt (m q : ℕ) where
  s : Fin m → ℝ
  lam : Fin m → ℝ
  z : Fin q → ℝ
  d : Fin q → ℝ

/-- The positivity invariant: every slack, slack multiplier, bound multiplier and bound distance
is positive. -/
def Inv {m q : ℕ} (st : PSt m q) : Prop :=
  PosV st.s ∧ PosV st.lam ∧ PosV st.z ∧ PosV st.d

/-- The committed transitions of the default search (B1–B3), each a constructor, plus `stepNC`
for `ipm.slack_multiplier_clamp` off (added 2026-12-17). Exact reals (rule 7: gaps (i)-(iv)). -/
inductive PStep {m q : ℕ} (τ κ ρ smin mv : ℝ) : PSt m q → PSt m q → Prop
  /-- B1.2/B2.2-3/B3.2-3: the fraction-to-boundary step, primal fraction `a` (the absolute rung
  `alpha·Smax`, or `alpha·cap·Smax` after a rollback), multiplier fraction `az` (`α^z`, or 0),
  then the κ_Σ clamps at `μc` against the NEW `s` and `d`. -/
  | step (st : PSt m q) (ds dlam : Fin m → ℝ) (dz dd : Fin q → ℝ) (a az μc : ℝ)
      (ha0 : 0 ≤ a) (ha1 : a ≤ 1) (haz0 : 0 ≤ az) (haz1 : az ≤ 1) (hμc : 0 < μc)
      (hs : ∀ i, a ≤ ftbAlpha τ (st.s i) (ds i)) (hd : ∀ k, a ≤ ftbAlpha τ (st.d k) (dd k))
      (hl : ∀ i, az ≤ ftbAlpha τ (st.lam i) (dlam i)) (hz : ∀ k, az ≤ ftbAlpha τ (st.z k) (dz k)) :
      PStep τ κ ρ smin mv st
        ⟨st.s + a • ds, fun i => kSigmaClamp κ μc (st.s i + a * ds i) (st.lam i + az * dlam i),
         fun k => kSigmaClamp κ μc (st.d k + a * dd k) (st.z k + az * dz k), st.d + a • dd⟩
  /-- B1.2/B2.2/B3.2-3 with `ipm.slack_multiplier_clamp` OFF (added 2026-12-17): `λ_I` keeps
  its fraction-to-boundary step unclamped (`clamp_slack_mults` false, IS:646-647); `z` is stepped
  and clamped at `μc` against the NEW `d` when bounds exist (IS:660-729); with no bounds,
  `apply_bound_dual_step` does not run (IS:6447-6448), which is this constructor at `q = 0`. -/
  | stepNC (st : PSt m q) (ds dlam : Fin m → ℝ) (dz dd : Fin q → ℝ) (a az μc : ℝ)
      (ha0 : 0 ≤ a) (ha1 : a ≤ 1) (haz0 : 0 ≤ az) (haz1 : az ≤ 1) (hμc : 0 < μc)
      (hs : ∀ i, a ≤ ftbAlpha τ (st.s i) (ds i)) (hd : ∀ k, a ≤ ftbAlpha τ (st.d k) (dd k))
      (hl : ∀ i, az ≤ ftbAlpha τ (st.lam i) (dlam i)) (hz : ∀ k, az ≤ ftbAlpha τ (st.z k) (dz k)) :
      PStep τ κ ρ smin mv st
        ⟨st.s + a • ds, st.lam + az • dlam,
         fun k => kSigmaClamp κ μc (st.d k + a * dd k) (st.z k + az * dz k), st.d + a • dd⟩
  /-- B1.3: the tiny-slack relaxation (after `step`, same iteration). -/
  | relax (st : PSt m q) (μ : ℝ) :
      PStep τ κ ρ smin mv st ⟨fun i => relaxSlack μ (st.lam i) smin mv (st.s i), st.lam, st.z, st.d⟩
  /-- B2.4/B3.4: the nested entry. -/
  | entry (st : PSt m q) :
      PStep τ κ ρ smin mv st ⟨st.s, fun i => min (st.lam i) ρ, fun k => min (st.z k) ρ, st.d⟩
  /-- B2.5/B3.5: the nested return. The multipliers restart from the entry values `le`, `ze` (the
  invariant held there) with fraction `a` within their caps, or are reset to 1. -/
  | exit (st : PSt m q) (le dl : Fin m → ℝ) (ze dz' : Fin q → ℝ) (a : ℝ) (reset : Bool)
      (hle : PosV le) (hze : PosV ze) (ha0 : 0 ≤ a) (ha1 : a ≤ 1)
      (hl : ∀ i, a ≤ ftbAlpha τ (le i) (dl i)) (hz : ∀ k, a ≤ ftbAlpha τ (ze k) (dz' k)) :
      PStep τ κ ρ smin mv st
        ⟨st.s, if reset then 1 else le + a • dl, if reset then 1 else ze + a • dz', st.d⟩
  /-- B1.4/B1.5: a rollback or a re-init to a state the invariant holds at. -/
  | revert (st st₀ : PSt m q) (h : Inv st₀) : PStep τ κ ρ smin mv st st₀

/-! ## The invariant -/

/-- **(b), one step.** Every committed transition of the default search under
`ipm.slack_reset_rule = 2` preserves the positivity of `s`, `λ_I`, `z` and `d`. The
fraction-to-boundary rule keeps `s` and `d` positive (`block_min_safe`); the κ_Σ clamp keeps the
multipliers positive whatever their pre-clamp sign (`kSigmaClamp_pos`); the relaxation keeps `s`
positive from any input (`relaxSlack_ge`). Code: B1–B3 of the note @ `907091f84`. Exact reals
(rule 7: gaps (i)-(iv); under gap (ii) the `step` case is NOT implied in IEEE, and inside a
nested phase nothing restores it). -/
theorem pstep_inv {m q : ℕ} {τ κ ρ smin mv : ℝ} (hτ0 : 0 < τ) (hτ1 : τ < 1) (hκ : 0 < κ)
    (hρ : 0 < ρ) (hsmin : 0 < smin) (hmv : 0 < mv) {st st' : PSt m q}
    (h : PStep τ κ ρ smin mv st st') (hI : Inv st) : Inv st' := by
  obtain ⟨hs, hl, hz, hd⟩ := hI
  cases h with
  | step ds dlam dz dd a az μc ha0 ha1 _ _ hμc hcs hcd _ _ =>
    have hs2 : ∀ i, 0 < st.s i + a * ds i := block_min_safe hτ0 hτ1 st.s ds hs ha0 ha1 hcs
    have hd2 : ∀ k, 0 < st.d k + a * dd k := block_min_safe hτ0 hτ1 st.d dd hd ha0 ha1 hcd
    refine ⟨fun i => ?_, fun i => kSigmaClamp_pos hκ hμc (hs2 i) _,
      fun k => kSigmaClamp_pos hκ hμc (hd2 k) _, fun k => ?_⟩
    · simpa only [Pi.add_apply, Pi.smul_apply, smul_eq_mul] using hs2 i
    · simpa only [Pi.add_apply, Pi.smul_apply, smul_eq_mul] using hd2 k
  | stepNC ds dlam dz dd a az μc ha0 ha1 haz0 haz1 hμc hcs hcd hcl _ =>
    have hs2 : ∀ i, 0 < st.s i + a * ds i := block_min_safe hτ0 hτ1 st.s ds hs ha0 ha1 hcs
    have hd2 : ∀ k, 0 < st.d k + a * dd k := block_min_safe hτ0 hτ1 st.d dd hd ha0 ha1 hcd
    have hl2 : ∀ i, 0 < st.lam i + az * dlam i :=
      block_min_safe hτ0 hτ1 st.lam dlam hl haz0 haz1 hcl
    refine ⟨fun i => ?_, fun i => ?_, fun k => kSigmaClamp_pos hκ hμc (hd2 k) _, fun k => ?_⟩
    · simpa only [Pi.add_apply, Pi.smul_apply, smul_eq_mul] using hs2 i
    · simpa only [Pi.add_apply, Pi.smul_apply, smul_eq_mul] using hl2 i
    · simpa only [Pi.add_apply, Pi.smul_apply, smul_eq_mul] using hd2 k
  | relax μ => exact ⟨fun i => (relaxSlack_ge hsmin hmv μ _ _).2, hl, hz, hd⟩
  | entry => exact ⟨hs, fun i => lt_min (hl i) hρ, fun k => lt_min (hz k) hρ, hd⟩
  | exit le dl ze dz' a reset hle hze ha0 ha1 hcl hcz =>
    cases reset
    · refine ⟨hs, fun i => ?_, fun k => ?_, hd⟩
      · simpa only [Bool.false_eq_true, ite_false, Pi.add_apply, Pi.smul_apply, smul_eq_mul]
          using block_min_safe hτ0 hτ1 le dl hle ha0 ha1 hcl i
      · simpa only [Bool.false_eq_true, ite_false, Pi.add_apply, Pi.smul_apply, smul_eq_mul]
          using block_min_safe hτ0 hτ1 ze dz' hze ha0 ha1 hcz k
    · refine ⟨hs, fun i => ?_, fun k => ?_, hd⟩ <;> simp
  | revert _ h₀ => exact h₀

/-- **Addition: the prefix form, with `τ` and `smin` per iteration.** If the first `N`
transitions of a run are committed transitions (at the iteration's own `τ k ∈ (0,1)` and
`s_min k = eps·min(1, step_mu) > 0`, IS:6480-6496), the invariant holds at every index `≤ N`.
This is the form that discharges `exit`'s `hle`/`hze` (the entry values are a committed state's
multipliers, copied BEFORE the entry clamp, IS:1786-1792 before :1800): at the exit index `N`
the entry index `j ≤ N` is covered by the steps before `N` alone (strong induction). Exact reals
(rule 7: gaps (i)-(iv)). -/
theorem prun_inv_upto {m q : ℕ} {τ smin : ℕ → ℝ} {κ ρ mv : ℝ} (hτ0 : ∀ k, 0 < τ k)
    (hτ1 : ∀ k, τ k < 1) (hκ : 0 < κ) (hρ : 0 < ρ) (hsmin : ∀ k, 0 < smin k) (hmv : 0 < mv)
    {seq : ℕ → PSt m q} {N : ℕ}
    (hrun : ∀ k, k < N → PStep (τ k) κ ρ (smin k) mv (seq k) (seq (k + 1)))
    (h0 : Inv (seq 0)) : ∀ k, k ≤ N → Inv (seq k) := by
  intro k
  induction k with
  | zero => exact fun _ => h0
  | succ k ih =>
    intro hk
    exact pstep_inv (hτ0 k) (hτ1 k) hκ hρ (hsmin k) hmv (hrun k (by omega)) (ih (by omega))

/-- **Addition (2026-12-17): returns to an earlier index.** A run whose transition `k` is a
committed transition FROM an earlier index `j ≤ k` (the ordinary step is `j = k`), or a return to
the state at an earlier index `j ≤ k`, keeps the invariant at every index. This discharges from
the run what `PStep.revert` takes as a premise (`Inv` of its target), as `prun_inv_upto`
discharges `exit`'s `hle`/`hze`: the non-finite rollback (IS:3953-3957) returns to the vector
snapshotted at IS:6377 and steps from it with a capped direction (IS:5581-5584); the watchdog
revert (IG:1997-2004) and the watchdog cancel (IG:2024-2026) return to the snapshot taken at
IG:1959-1961, the revert then committing a zero step (a `step` or `stepNC` from it with
`a = az = 0`). Each target is an earlier committed state, whose `Inv` the run gives (strong
induction). Exact reals (rule 7: gaps (i)-(iv)). -/
theorem prun_inv_revert {m q : ℕ} {τ smin : ℕ → ℝ} {κ ρ mv : ℝ} (hτ0 : ∀ k, 0 < τ k)
    (hτ1 : ∀ k, τ k < 1) (hκ : 0 < κ) (hρ : 0 < ρ) (hsmin : ∀ k, 0 < smin k) (hmv : 0 < mv)
    {seq : ℕ → PSt m q}
    (hrun : ∀ k, ∃ j ≤ k,
      seq (k + 1) = seq j ∨ PStep (τ k) κ ρ (smin k) mv (seq j) (seq (k + 1)))
    (h0 : Inv (seq 0)) : ∀ k, Inv (seq k) := by
  have h : ∀ N, ∀ k ≤ N, Inv (seq k) := by
    intro N
    induction N with
    | zero => intro k hk; rw [Nat.le_zero.mp hk]; exact h0
    | succ N ih =>
      intro k hk
      rcases Nat.lt_or_ge k (N + 1) with hlt | hge
      · exact ih k (by omega)
      · obtain rfl : k = N + 1 := le_antisymm hk hge
        obtain ⟨j, hj, he | hs⟩ := hrun N
        · rw [he]; exact ih j hj
        · exact pstep_inv (hτ0 N) (hτ1 N) hκ hρ (hsmin N) hmv hs (ih j hj)
  exact fun k => h k k le_rfl

/-- **(b), a run.** A run of committed transitions, with `τ` per iteration (`τ k ∈ (0,1)`, B4;
the note's final signature), keeps the invariant at every index: the stored slacks, the slack
multipliers, the bound multipliers and the bound distances stay positive without the per-trial
reset. Code: B1–B5 of the note @ `907091f84`. Exact reals (rule 7: gaps (i)-(iv); the run's
`smin` varies with `step_mu` in the code, see `prun_inv_upto`). -/
theorem prun_inv {m q : ℕ} {τ : ℕ → ℝ} {κ ρ smin mv : ℝ} (hτ0 : ∀ k, 0 < τ k)
    (hτ1 : ∀ k, τ k < 1) (hκ : 0 < κ) (hρ : 0 < ρ) (hsmin : 0 < smin) (hmv : 0 < mv)
    {seq : ℕ → PSt m q} (hrun : ∀ k, PStep (τ k) κ ρ smin mv (seq k) (seq (k + 1)))
    (h0 : Inv (seq 0)) : ∀ k, Inv (seq k) := fun k =>
  prun_inv_upto (smin := fun _ => smin) (N := k) hτ0 hτ1 hκ hρ (fun _ => hsmin) hmv
    (fun j _ => hrun j) h0 k le_rfl

/-- **The trial is interior too (B5):** every rung's slack is positive, so the trial's `log(S)`
(IG:870-871) is defined. The trial's slack block is the same `s + α ds` as the commit's (IG:823).
Exact reals (rule 7: gaps (i), (ii), (iv); under (ii) no relaxation runs before the test, so the
gap is open at every rung). -/
theorem trial_slack_pos {m : ℕ} {τ a : ℝ} {s ds : Fin m → ℝ} (hτ0 : 0 < τ) (hτ1 : τ < 1)
    (hs : PosV s) (ha0 : 0 ≤ a) (ha1 : a ≤ 1) (hcap : ∀ i, a ≤ ftbAlpha τ (s i) (ds i)) :
    PosV (s + a • ds) := by
  intro i
  simpa only [Pi.add_apply, Pi.smul_apply, smul_eq_mul] using
    block_min_safe hτ0 hτ1 s ds hs ha0 ha1 hcap i

/-! ## Consistency witness (PROCESS rules 5-6) -/

/-!
**The witness `posWitness`** (`m = q = 1`, `τ = 1/2`, `κ = 10`, `ρ = 1000`, `smin = 1`,
`mv = 1/4`; the statements note's rule-6 plan). A periodic run `pwSeq` of period 5 fires every
constructor once per period:
* `step` from `s = λ = z = d = 1`: `ds = −4` (cap `1/8`, `a = 1/8`, `s' = 1/2`), `dlam = −1`
  (cap `1/2`, `az = 1/2`), `dd = dz = 0`, `μc = 1`; the clamp keeps `λ' = 1/2` inside
  `[1/5, 20]`;
* `relax` at `μ = 1`: `s = 1/2 < smin = 1` becomes `min(max(2, 1), 3/4) = 3/4`;
* `entry`: no change below `ρ`;
* `exit` with `reset = true` (entry values the multipliers before the entry clamp): `λ = z = 1`;
* `revert` to the start.
Every hypothesis of `pstep_inv`, `prun_inv` and `trial_slack_pos` holds, and `prun_inv` gives
`Inv` along the whole run (`posWitness`). Class: RULE-LEVEL consistency witness.

**NOT exercised:** `m > 1` or `q > 1` blocks; a clamp that binds (from above or below); `τ`
close to 1 (gap (ii)); `exit` with `reset = false` (DEGENERATE: the witness's exit is the reset
branch); a varying `τ` or `smin` (the run is at constant parameters); the elastic pairs; a
nonzero step in `d` or `z` (DEGENERATE: `dd = dz = 0`).
-/

section Witness

/-- The start: `s = λ = z = d = 1`. -/
def pw0 : PSt 1 1 := ⟨fun _ => 1, fun _ => 1, fun _ => 1, fun _ => 1⟩

/-- The zero direction (on `d` and `z`). -/
def pwZero : Fin 1 → ℝ := fun _ => 0

/-- After `step`: `ds = −4`, `dlam = −1`, `a = 1/8`, `az = 1/2`, `μc = 1`, `κ = 10`. -/
noncomputable def pw1 : PSt 1 1 :=
  ⟨pw0.s + (1 / 8 : ℝ) • (fun _ => -4 : Fin 1 → ℝ),
   fun i => kSigmaClamp 10 1 (pw0.s i + 1 / 8 * (-4)) (pw0.lam i + 1 / 2 * (-1)),
   fun k => kSigmaClamp 10 1 (pw0.d k + 1 / 8 * pwZero k) (pw0.z k + 1 / 2 * pwZero k),
   pw0.d + (1 / 8 : ℝ) • pwZero⟩

/-- After `relax` at `μ = 1`, `smin = 1`, `mv = 1/4`. -/
noncomputable def pw2 : PSt 1 1 :=
  ⟨fun i => relaxSlack 1 (pw1.lam i) 1 (1 / 4) (pw1.s i), pw1.lam, pw1.z, pw1.d⟩

/-- After `entry` at `ρ = 1000`. -/
noncomputable def pw3 : PSt 1 1 :=
  ⟨pw2.s, fun i => min (pw2.lam i) 1000, fun k => min (pw2.z k) 1000, pw2.d⟩

/-- After `exit` with `reset = true`. -/
noncomputable def pw4 : PSt 1 1 :=
  ⟨pw3.s, if true then 1 else pw2.lam + (0 : ℝ) • pwZero,
   if true then 1 else pw2.z + (0 : ℝ) • pwZero, pw3.d⟩

/-- The states of one period. -/
noncomputable def pwState : ℕ → PSt 1 1
  | 0 => pw0
  | 1 => pw1
  | 2 => pw2
  | 3 => pw3
  | _ => pw4

/-- The witness run: period 5, `step`, `relax`, `entry`, `exit`, `revert`. -/
noncomputable def pwSeq (k : ℕ) : PSt 1 1 := pwState (k % 5)

private theorem pw0_inv : Inv pw0 :=
  ⟨fun _ => one_pos, fun _ => one_pos, fun _ => one_pos, fun _ => one_pos⟩

private theorem pw_ftb_one {x : ℝ} (hx : 0 < x) : ftbAlpha (1 / 2) x 0 = 1 := by
  unfold ftbAlpha
  split_ifs with h
  · exfalso; linarith
  · rfl

private theorem pw_step : PStep (1 / 2) 10 1000 1 (1 / 4) pw0 pw1 := by
  refine PStep.step pw0 (fun _ => -4) (fun _ => -1) pwZero pwZero (1 / 8) (1 / 2) 1
    (by norm_num) (by norm_num) (by norm_num) (by norm_num) one_pos ?_ ?_ ?_ ?_
  · intro i; simp [pw0, ftbAlpha]; norm_num
  · intro k; show (1 / 8 : ℝ) ≤ ftbAlpha (1 / 2) 1 0; rw [pw_ftb_one one_pos]; norm_num
  · intro i; simp [pw0, ftbAlpha]; norm_num
  · intro k; show (1 / 2 : ℝ) ≤ ftbAlpha (1 / 2) 1 0; rw [pw_ftb_one one_pos]; norm_num

private theorem pw2_lam_pos : PosV pw2.lam := by
  intro i
  exact kSigmaClamp_pos (by norm_num) one_pos (by simp [pw0]; norm_num) _

private theorem pw2_z_pos : PosV pw2.z := by
  intro k
  exact kSigmaClamp_pos (by norm_num) one_pos (by simp [pw0, pwZero]) _

private theorem pw_exit : PStep (1 / 2) 10 1000 1 (1 / 4) pw3 pw4 :=
  PStep.exit pw3 pw2.lam pwZero pw2.z pwZero 0 true pw2_lam_pos pw2_z_pos le_rfl zero_le_one
    (fun i => (IpmStepRules.ftbAlpha_pos (by norm_num) (pw2_lam_pos i) _).le)
    (fun k => (IpmStepRules.ftbAlpha_pos (by norm_num) (pw2_z_pos k) _).le)

/-- Every index of the witness run is a committed transition. -/
theorem pw_hrun (k : ℕ) : PStep (1 / 2) 10 1000 1 (1 / 4) (pwSeq k) (pwSeq (k + 1)) := by
  unfold pwSeq
  have h := Nat.mod_lt k (show 5 > 0 by norm_num)
  rcases (by omega : k % 5 = 0 ∨ k % 5 = 1 ∨ k % 5 = 2 ∨ k % 5 = 3 ∨ k % 5 = 4) with
    hk | hk | hk | hk | hk
  · rw [hk, show (k + 1) % 5 = 1 by omega]; exact pw_step
  · rw [hk, show (k + 1) % 5 = 2 by omega]; exact PStep.relax pw1 1
  · rw [hk, show (k + 1) % 5 = 3 by omega]; exact PStep.entry pw2
  · rw [hk, show (k + 1) % 5 = 4 by omega]; exact pw_exit
  · rw [hk, show (k + 1) % 5 = 0 by omega]; exact PStep.revert pw4 pw0 pw0_inv

/-- **The witness run** (`posWitness`). The constants satisfy every hypothesis of `pstep_inv`
and `prun_inv` (also `1 ≤ κ` of `kSigmaClamp_mem`); every index is a committed transition and
each constructor fires once per period; the step lands at `s = 1/2`, the clamp keeps `λ = 1/2`
(inside `[1/5, 20]`), the relaxation fires (`1/2 < smin`) and raises `s` to `3/4`, the entry
keeps `λ = 1/2`, the exit resets `λ` to 1; `prun_inv` gives `Inv` at every index; and
`trial_slack_pos`'s hypotheses hold at the step (`trial s = 1/2`). -/
theorem posWitness :
    (0 : ℝ) < 1 / 2 ∧ (1 / 2 : ℝ) < 1 ∧ (1 : ℝ) ≤ 10 ∧ (0 : ℝ) < 1000 ∧ (0 : ℝ) < 1 ∧
    (0 : ℝ) < 1 / 4 ∧
    (∀ k, PStep (1 / 2) 10 1000 1 (1 / 4) (pwSeq k) (pwSeq (k + 1))) ∧
    pwSeq 0 = pw0 ∧ pwSeq 1 = pw1 ∧ pwSeq 2 = pw2 ∧ pwSeq 3 = pw3 ∧ pwSeq 4 = pw4 ∧
    pwSeq 5 = pw0 ∧
    pw1.s 0 = 1 / 2 ∧ pw1.lam 0 = 1 / 2 ∧
    (1 / 5 : ℝ) ≤ pw1.lam 0 ∧ pw1.lam 0 ≤ 20 ∧
    pw1.s 0 < 1 ∧ pw2.s 0 = 3 / 4 ∧ pw3.lam 0 = 1 / 2 ∧ pw4.lam 0 = 1 ∧
    (∀ k, Inv (pwSeq k)) ∧
    PosV (pw0.s + (1 / 8 : ℝ) • (fun _ => -4 : Fin 1 → ℝ)) := by
  have hs1 : pw1.s 0 = 1 / 2 := by simp [pw1, pw0]; norm_num
  have hl1 : pw1.lam 0 = 1 / 2 := by simp [pw1, pw0, kSigmaClamp]; norm_num
  have hs2 : pw2.s 0 = 3 / 4 := by
    show relaxSlack 1 (pw1.lam 0) 1 (1 / 4) (pw1.s 0) = 3 / 4
    rw [hs1, hl1]; simp [relaxSlack]; norm_num
  have hl3 : pw3.lam 0 = 1 / 2 := by
    show min (pw1.lam 0) 1000 = 1 / 2
    rw [hl1]; norm_num
  have hinv : ∀ k, Inv (pwSeq k) :=
    prun_inv (τ := fun _ => 1 / 2) (fun _ => by norm_num) (fun _ => by norm_num) (by norm_num)
      (by norm_num) one_pos (by norm_num) pw_hrun (by simpa [pwSeq, pwState] using pw0_inv)
  refine ⟨by norm_num, by norm_num, by norm_num, by norm_num, one_pos, by norm_num, pw_hrun,
    rfl, rfl, rfl, rfl, rfl, rfl, hs1, hl1, by rw [hl1]; norm_num, by rw [hl1]; norm_num,
    by rw [hs1]; norm_num, hs2, hl3, rfl, hinv, ?_⟩
  exact trial_slack_pos (τ := 1 / 2) (by norm_num) (by norm_num) pw0_inv.1 (by norm_num)
    (by norm_num) (fun i => by simp [pw0, ftbAlpha]; norm_num)

/-- After `stepNC` from the start (`ipm.slack_multiplier_clamp` off): as `pw1`, with `λ`
unclamped. -/
noncomputable def pwNC : PSt 1 1 :=
  ⟨pw0.s + (1 / 8 : ℝ) • (fun _ => -4 : Fin 1 → ℝ), pw0.lam + (1 / 2 : ℝ) • (fun _ => -1),
   fun k => kSigmaClamp 10 1 (pw0.d k + 1 / 8 * pwZero k) (pw0.z k + 1 / 2 * pwZero k),
   pw0.d + (1 / 8 : ℝ) • pwZero⟩

/-- **The `stepNC` witness** (added 2026-12-17): the constructor fires from the start with the
`step` witness's data (`ds = −4`, `dlam = −1`, `a = 1/8`, `az = 1/2`, `μc = 1`), `λ` lands at
`1/2` unclamped, and `pstep_inv` gives `Inv`. -/
theorem stepNCWitness :
    PStep (1 / 2) 10 1000 1 (1 / 4) pw0 pwNC ∧ pwNC.lam 0 = 1 / 2 ∧ Inv pwNC := by
  have hs : PStep (1 / 2) 10 1000 1 (1 / 4) pw0 pwNC := by
    refine PStep.stepNC pw0 (fun _ => -4) (fun _ => -1) pwZero pwZero (1 / 8) (1 / 2) 1
      (by norm_num) (by norm_num) (by norm_num) (by norm_num) one_pos ?_ ?_ ?_ ?_
    · intro i; simp [pw0, ftbAlpha]; norm_num
    · intro k; show (1 / 8 : ℝ) ≤ ftbAlpha (1 / 2) 1 0; rw [pw_ftb_one one_pos]; norm_num
    · intro i; simp [pw0, ftbAlpha]; norm_num
    · intro k; show (1 / 2 : ℝ) ≤ ftbAlpha (1 / 2) 1 0; rw [pw_ftb_one one_pos]; norm_num
  refine ⟨hs, ?_, pstep_inv (by norm_num) (by norm_num) (by norm_num) (by norm_num) one_pos
    (by norm_num) hs pw0_inv⟩
  simp [pwNC, pw0]; norm_num

/-- The revert witness run: `pw0`, `pw1`, `pw0`, `pw1`, … (a `step`, then a return to index
`k − 1`). -/
noncomputable def pwRev (k : ℕ) : PSt 1 1 := if k % 2 = 0 then pw0 else pw1

/-- **The revert witness** (added 2026-12-17): every odd transition returns to the state two
indices back (`j = k − 1`), every even one is the `step` witness from `j = k`; every hypothesis
of `prun_inv_revert` holds, and it gives `Inv` along the run with no `Inv` premise on the
targets. -/
theorem revertWitness :
    (∀ k, ∃ j ≤ k, pwRev (k + 1) = pwRev j ∨
      PStep (1 / 2) 10 1000 1 (1 / 4) (pwRev j) (pwRev (k + 1))) ∧
    pwRev 2 = pwRev 0 ∧ (∀ k, Inv (pwRev k)) := by
  have hrun : ∀ k, ∃ j ≤ k, pwRev (k + 1) = pwRev j ∨
      PStep (1 / 2) 10 1000 1 (1 / 4) (pwRev j) (pwRev (k + 1)) := by
    intro k
    rcases Nat.mod_two_eq_zero_or_one k with hk | hk
    · refine ⟨k, le_rfl, Or.inr ?_⟩
      have h1 : (k + 1) % 2 = 1 := by omega
      simp only [pwRev, hk, h1, ↓reduceIte, one_ne_zero]
      exact pw_step
    · refine ⟨k - 1, Nat.sub_le k 1, Or.inl ?_⟩
      have h1 : (k + 1) % 2 = 0 := by omega
      have h2 : (k - 1) % 2 = 0 := by omega
      simp only [pwRev, h1, h2, ↓reduceIte]
  refine ⟨hrun, rfl, prun_inv_revert (τ := fun _ => 1 / 2) (smin := fun _ => 1)
    (fun _ => by norm_num) (fun _ => by norm_num) (by norm_num) (by norm_num) (fun _ => one_pos)
    (by norm_num) hrun (by simpa [pwRev] using pw0_inv)⟩

end Witness

end Positivity

end IpmDriverV021

end GlobalizationProofs
