import GlobalizationProofs.IpmV021Soc
import GlobalizationProofs.IpmV021Positivity
import GlobalizationProofs.IpmV021Gated

/-!
# IPM driver for v0.2.1, (c): the committed point is `post` of the tested point

**Status: PROVED; REVIEWED 2026-12-17.** Statements (c) of `notes/ipm-driver-v021-statements.md`, approved
2026-12-17 as drafted; `relax_stales_filter` stays a PROVED countermodel (decided 2026-12-17),
labelled RULE-LEVEL. Code anchors are pinned at `907091f84` (re-anchored 2026-12-17 from `d1b883faf`; `contracts/README.md`, IPM section, records the re-anchor); the file abbreviations (IS, IG, BM,
…) are the statements note's. Kind (A) where a definition transcribes a code expression (each one
names its anchor), kind (B) otherwise: theorems about the transcription, not claims that a solver
run does anything.

**What is modelled.** An iterate `Pt` carries the primal `x`, the slacks `s`, the equality
multipliers `y`, the slack multipliers `lam`, the bound multipliers `z`, and the relaxation vector
`r` (problem data that the measures read, moved only by the tiny-slack relaxation). The code's
TESTED vector `XSL2` (IG:823) is `tested`; the vector `XSL += alpha*DXSL` before the
post-processing (IS:6401-6412) is `stepped`; the post-processing is `post = relaxOp ∘ clampOp`:
the κ_Σ clamps of `apply_bound_dual_step` (IS:6450-6453; WB06 (16)), then `relax_tiny_slacks`
under `ipm.slack_reset_rule = 2` (IS:6480-6496; BM:100-125; WB06 §3.5). The measures the filter
reads are `theta` (`‖·‖₁` of the constraint block, IG:890) and `phi` (`φ_μ`, IG:870-879).

**What is proved.**
* What `post` does (`post_x`, `post_theta`, `post_phi_le`, `post_z_mem`, `post_lam_mem_pre`,
  `post_s_pos`): `x` is kept, θ is kept exactly, φ_μ does not increase, the multipliers lie in
  their κ_Σ intervals (`lam` at the PRE-relax slack, finding F6), and the slacks stay positive.
* (c) proper (`stepped_eq_tested_xs`, `commit_conform`, `commit_conform_eq`): the committed point
  `post (stepped …)` has the tested point's `x` and θ, and a φ_μ at most the tested one; on the
  no-relax branch both measures are exactly the tested ones.
* The concrete `D.trial` of the merged model, `ipmLS` (absolute α, `αtop = αmax`, relative
  `α / αmax`), with `ipmLS_rung_conform`/`ipmLS_rung_conform_eq` (what `Commit`/`CommitS` read
  at a rung against what the code's test read), `tiny_conform` (`NamedExc.tiny`'s target is the
  code's `alpha = 1` commit), `soc_conform` (the SOC instance `ipmSoc`), and `restore_conform`
  (the nested return's re-anchoring keeps both measures).
* `relax_stales_filter`, a **RULE-LEVEL countermodel** (finding F5): one relaxation lowers a
  point's own φ_μ by more than the filter margin `γ_φ θ` while θ stays, so a re-measured earlier
  iterate passes the entry stored for it. The filter is NOT re-measured at a relaxation (C6).
* **The framing of the F5 decision** (option (C) for v0.2.1, 2026-12-17). *Between relaxations*
  (`RelaxFires`, `post_eq_clamp_of_no_relax`, `clampLS_rung_eq`, `stretch_clamp_only`,
  `stretch_r_const`): on a stretch of commits on which `r` does not change (no relaxation fires,
  and no commit starts from a restored point carrying a different `r`; the hypotheses are
  required on the window only), every commit is the
  CLAMP-ONLY post (`on = false`), `r` is constant, and the clamp-only `ipmLS` reads, at EVERY
  rung (accepted or rejected), exactly the measures the code's test read (`test_reads`: every
  f-type, h-type and acceptability verdict read at the tested point is the clamp-only `ipmLS`'s).
  *Tail after the last relaxation* (`RelaxFin`, `relaxFin_hlast`, `tail_clamp_only`,
  `tail_ladder_is_trial`, and their `_of_relaxFin` forms): from `K` on every commit is the
  clamp-only post and `r` is constant.
* **The tail as a run of the merged relations, and the merged schemas APPLIED to it**
  (2026-12-17; section "The tail as a run of the merged relations"). Under three explicit tail
  premises, (i) H-MU-FIN (`hμfix`: one μ from `K` on), (ii) H-TAIL-LADDER (every commit from `K`
  on is a ladder accept) and (iii) H-C-PATHS (the code's verdicts are the merged tests read at
  the TESTED point, `testLS`; `CodeLadder`, `CodeLadderK`), plus H-RELAX-FIN's tail form, the
  shifted tail is an all-`none` run of the plain `Commit` (`tail_lrun`), of the A-7 relation
  (`tail_lrunA7`, the code's default update) and of the stricter relation (`tail_lrunGated`)
  over the clamp-only `ipmLS`; and `v021_no_cycle`, `WB_theorem1_from`, `v021_theta_tendsto`,
  `v021A_no_cycle`, `v021A_theta_tendsto`, `v021G_no_cycle`, `v021G_theta_tendsto` and
  `SocCommit.ptRun_theta_tendsto` are applied to it (`tail_no_cycle`, `tail_theorem1`,
  `tail_theta_tendsto` and their `_A7`, `_gated` forms). Not instantiated, with what each needs:
  `v021S_*` with SOC accepts on the tail, and the Theorem 2 forms (see that section).

**Conditional schemas** (PROCESS rule 3). `tail_clamp_only` and `tail_ladder_is_trial` are
CONDITIONAL on the [EMPIRICAL] hypothesis H-RELAX-FIN (finitely many relaxations in each barrier
phase), which the code does NOT enforce (no counter, no cap). **`RelaxFin` is in its
UNBOUNDED form** (amended 2026-12-17: the bounded form was vacuous): `RelaxFin relaxAt a`
says that from the phase start `a` on, only finitely many commits relax. On any window `[a, b)`
with `b : ℕ` the bounded form held trivially with `K = b`, so its only content was on the final,
unbounded phase, which is what the amended form states. `relaxFin_hlast` derives from it the tail
form `hlast : ∀ k ≥ K, ¬ relaxAt k` ("`K` is after the last relaxation"), which
`tail_clamp_only` and `tail_ladder_is_trial` take as before; `tail_clamp_only_of_relaxFin` and
`tail_ladder_is_trial_of_relaxFin` take `RelaxFin` itself. `RelaxFin` PRESUPPOSES a final phase
(one μ from `a` on, finitely many nested entries and returns) without stating that one exists;
the tail schemas state it as the explicit premise H-MU-FIN (`hμfix`), which (a) does not give.
Every tail schema (`tail_lrun`, `tail_no_cycle`, `tail_theorem1`, `tail_theta_tendsto`, the
`_A7` and `_gated` forms) is a conditional schema: conditional on H-RELAX-FIN, H-MU-FIN,
H-TAIL-LADDER and H-C-PATHS (all [EMPIRICAL]; `contracts/ipm-driver-v021-hypotheses.md`), in
addition to the applied schema's own hypotheses.

**The (b) definitions.** The three definitions this module's statements read (`PosV`,
`kSigmaClamp`, `relaxSlack`) are owned by the (b) module `IpmV021Positivity`, namespace
`IpmDriverV021.Positivity`; the approved statements' `Positivity.*` names resolve to them
unchanged. (They were placeholders in a `Conform.Positivity` sub-namespace until (b) landed,
verbatim the same definitions.)

**Disclosed exceptions (no conformance claimed).** The soft step (finding F1: the κ_Σ clamp
after R-3 moves the tested multipliers; `NamedExc.soft` stays free; finding F4 was a defect at
`d1b883faf`, fixed at `59a035b63`); the commits from a RESTORED point (finding F3, widened 2026-12-17): the non-finite
rollback (IS:3953-3957, snapshot IS:6377), the watchdog revert (IG:1997-2004) and the watchdog
cancel (IG:2024-2026) restore `XSL` and `z` from a snapshot (the watchdog's taken at
IG:1959-1961) but not `slack_relaxation_` (`r`) at `d1b883faf`, a defect on all three paths (fixed in
`62980eda2` (rollback) and `15df022b0` (watchdog revert/cancel); at the pin `907091f84` each
restores `r`, IS:3958-3962, IG:2006, 2027); the model is of the FIXED code, the pinned one, in which each of them restores `r` and so ENDS a stretch (`stretch_clamp_only`); the
watchdog relaxed step (`NamedExc.relax`, untested by design); the tiny step (untested by design,
WB06 §3.9; `tiny_conform` identifies its point only).

**Covered settings, hypotheses not proved here.** The default search, plus `watchdog` on (its
relaxed step, revert and cancel are the disclosed exceptions above),
`restoration_mode` `kOff`, and `ipm.slack_multiplier_clamp` / `ipm.undamped_bound_multiplier_step`
off (multiplier blocks only: with the undamped key off the commit is not `post (stepped …)`,
since `stepped` hard-codes the key; it differs only in `lam` and `z`, and the measure statements
still hold, because `post_theta` and `post_phi_le` do not depend on `λ`, although the
relaxation's target `μ/λ` does; see `stepped`. The tail schemas assume the undamped key ON:
`CodeLadder` and `CodeLadderK` require `pre = stepped …`). NOT covered:
`ipm.line_search_alpha_min` off and the classic merit path. [EMPIRICAL] H-C-PATHS: the
statements note's C4 table is every path to the commit, and C1 is every read of the measures (a
row of `contracts/ipm-driver-v021-hypotheses.md`, checked by grep at `d1b883faf` and re-checked over the diff to `907091f84`).

**Rule 7 gaps (exact reals throughout).** IFP-3: the trial's and the commit's
`x + fl(alpha·DXSL)` are the same expression, but under `-ffast-math` contraction their bits are
not guaranteed equal in Release (IG:823 / IS:6401). The model's `α·d` is the code's
`fl(alpha·fl(α^max·d))`. Relax's θ identity holds in ℝ only: in IEEE, `r += target − S` then
`g + S − r` round differently. φ's `log` is `std::log`. The filter test's margins are FP,
and the code relaxes (18) and (20) by a round-off slack that the model does not have (IFP-12).
These gaps apply to every theorem below that is read against the code.
-/

namespace GlobalizationProofs

namespace IpmDriverV021

namespace Conform

open IpmV021 IpmV021.LSTerm

/-- The relaxation leaves a slack at or above `smin` unchanged (BM:100-125). -/
private theorem relaxSlack_of_ge {μ lam smin mv s : ℝ} (h : smin ≤ s) :
    Positivity.relaxSlack μ lam smin mv s = s := by
  unfold Positivity.relaxSlack
  split_ifs with h'
  · exact absurd h' (not_lt.mpr h)
  · rfl

/-! ## The iterate, the tested and the stepped vectors, `post`, the measures -/

/-- The iterate: primal `x`, slacks `s`, equality multipliers `y`, slack multipliers `lam`, bound
multipliers `z`, and the relaxation vector `r` (problem data the measures read; moved only by
`relax`). -/
structure Pt (n m p q : ℕ) where
  x : Fin n → ℝ
  s : Fin m → ℝ
  y : Fin p → ℝ
  lam : Fin m → ℝ
  z : Fin q → ℝ
  r : Fin m → ℝ

/-- A search direction, block by block. -/
structure Dir (n m p q : ℕ) where
  dx : Fin n → ℝ
  ds : Fin m → ℝ
  dy : Fin p → ℝ
  dlam : Fin m → ℝ
  dz : Fin q → ℝ

variable {n m p q p' : ℕ}

/-- The code's TESTED vector `XSL2` at relative `alpha` (IG:823): x, s, y at `alpha·αmax`,
`lam` damped at `alpha·αz`, `z` unchanged. Exact reals (rule 7; IFP-3). -/
def tested (αmax αz alpha : ℝ) (P : Pt n m p q) (d : Dir n m p q) : Pt n m p q :=
  ⟨P.x + (alpha * αmax) • d.dx, P.s + (alpha * αmax) • d.ds, P.y + (alpha * αmax) • d.dy,
   P.lam + (alpha * αz) • d.dlam, P.z, P.r⟩

/-- The code's vector BEFORE `post` (IS:6401-6412): `lam`, `z` undamped at `αz` when
`alpha > 0`. This hard-codes `ipm.undamped_bound_multiplier_step` ON (the default): with the key
off the code commits the damped multipliers `lam + alpha·αz·dlam`, `z + alpha·αz·dz`
(IS:6398-6410, 6452), so the commit is NOT `post (stepped …)`. The damped vector differs from
`stepped` only in `lam` and `z`. Something downstream does read `λ`: the relaxation's target is
`μ/λ` (`Positivity.relaxSlack`, at the clamped `λ`), so with the key off a relaxed commit's `s`
and `r` can differ from those of `post (stepped …)`. The measure statements (`commit_conform`,
`commit_conform_eq`) still hold with `stepped` replaced by the damped vector, because
`post_theta` and `post_phi_le` hold for every pre-`post` vector and do not depend on `λ`, and the
measures of the pre-`post` vector read only `x`, `s`, `r` (C1), which the two vectors share. The
tail schemas (`tail_lrun`, `tail_lrunA7`, `tail_lrunGated` and every schema applied to them)
assume the key ON: their `hpath` (`CodeLadder`, `CodeLadderK`) requires `pre = stepped …`. Exact
reals (rule 7; IFP-3). -/
noncomputable def stepped (αmax αz alpha : ℝ) (P : Pt n m p q) (d : Dir n m p q) : Pt n m p q :=
  ⟨P.x + (alpha * αmax) • d.dx, P.s + (alpha * αmax) • d.ds, P.y + (alpha * αmax) • d.dy,
   P.lam + (if 0 < alpha then αz else 0) • d.dlam, P.z + (if 0 < alpha then αz else 0) • d.dz,
   P.r⟩

/-- The κ_Σ clamps (IS:6450-6453, IS:720-724; WB06 (16)): `lam` against the slack `s` of the
point, `z` against the bound distances `dist` at the point (the new `x`). Exact reals (rule 7). -/
noncomputable def clampOp (κ μc : ℝ) (dist : Pt n m p q → Fin q → ℝ) (P : Pt n m p q) :
    Pt n m p q :=
  { P with lam := fun i => Positivity.kSigmaClamp κ μc (P.s i) (P.lam i),
           z := fun k => Positivity.kSigmaClamp κ μc (dist P k) (P.z k) }

/-- The tiny-slack relaxation (IS:6480-6496; BM:100-125; WB06 §3.5), when `on`: each slack is
raised by `relaxSlack` and the relaxation vector moves by the same amount (BM:120-121). Exact
reals (rule 7). -/
noncomputable def relaxOp (on : Bool) (μ smin mv : ℝ) (P : Pt n m p q) : Pt n m p q :=
  if on then
    let s' := fun i => Positivity.relaxSlack μ (P.lam i) smin mv (P.s i)
    { P with s := s', r := fun i => P.r i + (s' i - P.s i) }
  else P

/-- `post = relax ∘ clamp` (C5: the clamp at IS:6452 runs before relax at IS:6480). -/
noncomputable def post (κ μc μ smin mv : ℝ) (on : Bool) (dist : Pt n m p q → Fin q → ℝ) :
    Pt n m p q → Pt n m p q :=
  relaxOp on μ smin mv ∘ clampOp κ μc dist

/-- θ as the filter reads it (C1, IG:890): `Σ|c_eq| + Σ|g + s − r|`. `ceq`, `g` are fixed
functions of `x`. Exact reals (rule 7). -/
noncomputable def theta (ceq : (Fin n → ℝ) → Fin p' → ℝ) (g : (Fin n → ℝ) → Fin m → ℝ)
    (P : Pt n m p q) : ℝ := ∑ j, |ceq P.x j| + ∑ i, |g P.x i + P.s i - P.r i|

/-- φ_μ as the filter reads it (C1, IG:870-879): `f(x) − μ Σ log s + B_μ(x)`, with the stored
`s = v + r` as the barrier argument. Exact reals; `log` is `std::log` in the code (rule 7). -/
noncomputable def phi (f B : (Fin n → ℝ) → ℝ) (μ : ℝ) (P : Pt n m p q) : ℝ :=
  f P.x - μ * ∑ i, Real.log (P.s i) + B P.x

theorem theta_nonneg (ceq : (Fin n → ℝ) → Fin p' → ℝ) (g : (Fin n → ℝ) → Fin m → ℝ)
    (P : Pt n m p q) : 0 ≤ theta ceq g P :=
  add_nonneg (Finset.sum_nonneg fun _ _ => abs_nonneg _)
    (Finset.sum_nonneg fun _ _ => abs_nonneg _)

/-- The measure pair `(θ, φ_μ)` of a point, as the merged `Meas`. -/
noncomputable def ipmMeas (ceq : (Fin n → ℝ) → Fin p' → ℝ) (g : (Fin n → ℝ) → Fin m → ℝ)
    (f B : (Fin n → ℝ) → ℝ) (μ : ℝ) (P : Pt n m p q) : Meas :=
  ⟨theta ceq g P, phi f B μ P, theta_nonneg ceq g P⟩

/-! ## What `post` does -/

section PostLemmas

variable {κ μc μ smin mv : ℝ} {on : Bool} {dist : Pt n m p q → Fin q → ℝ} {P : Pt n m p q}

private theorem post_fields (κ μc μ smin mv : ℝ) (on : Bool) (dist : Pt n m p q → Fin q → ℝ)
    (P : Pt n m p q) :
    (post κ μc μ smin mv on dist P).x = P.x ∧
    (post κ μc μ smin mv on dist P).lam =
      (fun i => Positivity.kSigmaClamp κ μc (P.s i) (P.lam i)) ∧
    (post κ μc μ smin mv on dist P).z =
      (fun k => Positivity.kSigmaClamp κ μc (dist P k) (P.z k)) ∧
    (post κ μc μ smin mv on dist P).s =
      (if on then fun i => Positivity.relaxSlack μ
        (Positivity.kSigmaClamp κ μc (P.s i) (P.lam i)) smin mv (P.s i) else P.s) ∧
    (∀ i, (post κ μc μ smin mv on dist P).s i - (post κ μc μ smin mv on dist P).r i =
      P.s i - P.r i) := by
  cases on
  · simp [post, relaxOp, clampOp]
  · simp only [post, relaxOp, clampOp, Function.comp_apply, ite_true, true_and]
    intro i; ring

/-- `post` keeps `x`. -/
theorem post_x : (post κ μc μ smin mv on dist P).x = P.x :=
  (post_fields κ μc μ smin mv on dist P).1

/-- `post` keeps θ exactly: relax moves `s` and `r` by the same amount per row (C5, BM:120-121),
so `g + s − r` is unchanged. Exact reals: in IEEE the two roundings differ (rule 7). -/
theorem post_theta {ceq : (Fin n → ℝ) → Fin p' → ℝ} {g : (Fin n → ℝ) → Fin m → ℝ} :
    theta ceq g (post κ μc μ smin mv on dist P) = theta ceq g P := by
  obtain ⟨hx, -, -, -, hsr⟩ := post_fields κ μc μ smin mv on dist P
  unfold theta
  rw [hx]
  congr 1
  refine Finset.sum_congr rfl fun i _ => ?_
  rw [add_sub_assoc, hsr i, ← add_sub_assoc]

/-- `post` does not increase φ_μ: relax only raises slacks (C5), and the clamp does not move
`x` or `s`. Exact reals; `log` is `std::log` in the code (rule 7). -/
theorem post_phi_le {f B : (Fin n → ℝ) → ℝ} (hμ : 0 ≤ μ) (hs : Positivity.PosV P.s)
    (hmv : 0 < mv) :
    phi f B μ (post κ μc μ smin mv on dist P) ≤ phi f B μ P := by
  obtain ⟨hx, -, -, hs', -⟩ := post_fields κ μc μ smin mv on dist P
  unfold phi
  rw [hx]
  have hsum : ∑ i, Real.log (P.s i) ≤ ∑ i, Real.log ((post κ μc μ smin mv on dist P).s i) := by
    refine Finset.sum_le_sum fun i _ => Real.log_le_log (hs i) ?_
    rw [hs']
    cases on
    · exact le_rfl
    · exact Positivity.relaxSlack_raises (hs i) hmv _ _ _
  nlinarith [mul_le_mul_of_nonneg_left hsum hμ]

/-- `z` lies in its κ_Σ interval at the bound distance `dist P` (relax does not move the
distances). Exact reals (rule 7). -/
theorem post_z_mem (hκ : 1 ≤ κ) (hμc : 0 < μc) (hd : ∀ k, 0 < dist P k) (k : Fin q) :
    μc / (κ * dist P k) ≤ (post κ μc μ smin mv on dist P).z k ∧
      (post κ μc μ smin mv on dist P).z k ≤ κ * μc / dist P k := by
  rw [(post_fields κ μc μ smin mv on dist P).2.2.1]
  exact Positivity.kSigmaClamp_mem hκ hμc (hd k) (P.z k)

/-- `lam` is in its interval at the PRE-relax slack (C5; finding F6). After a relaxation the
relaxed rows may lie outside the interval at the relaxed slack; the next commit re-projects.
Exact reals (rule 7). -/
theorem post_lam_mem_pre (hκ : 1 ≤ κ) (hμc : 0 < μc) (hs : Positivity.PosV P.s) (i : Fin m) :
    μc / (κ * P.s i) ≤ (post κ μc μ smin mv on dist P).lam i ∧
      (post κ μc μ smin mv on dist P).lam i ≤ κ * μc / P.s i := by
  rw [(post_fields κ μc μ smin mv on dist P).2.1]
  exact Positivity.kSigmaClamp_mem hκ hμc (hs i) (P.lam i)

/-- `post` keeps the slacks positive. Exact reals (rule 7; (b)'s rule-7 gaps (i)-(ii) on the
IEEE cap apply to `P.s` itself). -/
theorem post_s_pos (hs : Positivity.PosV P.s) (hsmin : 0 < smin) (hmv : 0 < mv) :
    Positivity.PosV (post κ μc μ smin mv on dist P).s := by
  intro i
  rw [(post_fields κ μc μ smin mv on dist P).2.2.2.1]
  cases on
  · exact hs i
  · exact (Positivity.relaxSlack_ge hsmin hmv μ _ (P.s i)).2

/-- On the no-relax branch (`on = false`, or no slack below `smin`), `post` keeps `x`, `s` and
`r`: it is the clamp alone. -/
theorem post_xsr_of_no_relax (hno : on = false ∨ ∀ i, smin ≤ P.s i) :
    (post κ μc μ smin mv on dist P).x = P.x ∧ (post κ μc μ smin mv on dist P).s = P.s ∧
      (post κ μc μ smin mv on dist P).r = P.r := by
  rcases hno with h | h
  · subst h; exact ⟨rfl, rfl, rfl⟩
  · cases on
    · exact ⟨rfl, rfl, rfl⟩
    · refine ⟨rfl, funext fun i => ?_, funext fun i => ?_⟩
      · exact relaxSlack_of_ge (h i)
      · show P.r i + (Positivity.relaxSlack μ _ smin mv (P.s i) - P.s i) = P.r i
        rw [relaxSlack_of_ge (h i), sub_self, add_zero]

end PostLemmas

/-! ## (c) proper -/

section Proper

variable {αmax αz alpha κ μc μ smin mv : ℝ} {on : Bool} {dist : Pt n m p q → Fin q → ℝ}
  {P : Pt n m p q} {d : Dir n m p q}
  {ceq : (Fin n → ℝ) → Fin p' → ℝ} {g : (Fin n → ℝ) → Fin m → ℝ} {f B : (Fin n → ℝ) → ℝ}

/-- The tested and stepped vectors agree on `x`, `s`, `y`, `r`; they differ only in `lam`, `z`
(C2). Exact reals; the bitwise equality of the shared expression is IFP-3 (rule 7). -/
theorem stepped_eq_tested_xs : (stepped αmax αz alpha P d).x = (tested αmax αz alpha P d).x ∧
    (stepped αmax αz alpha P d).s = (tested αmax αz alpha P d).s ∧
    (stepped αmax αz alpha P d).r = (tested αmax αz alpha P d).r :=
  ⟨rfl, rfl, rfl⟩

/-- **(c)** The committed point is `post` of the tested step. Its θ equals the tested θ, and its
φ_μ is at most the tested φ_μ: the tested side at the old relaxation `r`, the committed side at
the committed `r' ≥ r` (C6). Code: the test IG:811-891, the commit IS:6401-6412, `post`
IS:6450-6496, all @ `907091f84`. Exact reals (rule 7: IFP-3, the absolute α, relax's θ identity,
`std::log`, the FP filter margins). -/
theorem commit_conform (hμ : 0 ≤ μ) (hs : Positivity.PosV (tested αmax αz alpha P d).s)
    (hmv : 0 < mv) :
    let C := post κ μc μ smin mv on dist (stepped αmax αz alpha P d)
    C.x = (tested αmax αz alpha P d).x ∧
    theta ceq g C = theta ceq g (tested αmax αz alpha P d) ∧
    phi f B μ C ≤ phi f B μ (tested αmax αz alpha P d) := by
  intro C
  exact ⟨post_x, post_theta, post_phi_le (P := stepped αmax αz alpha P d) hμ hs hmv⟩

/-- Equality on the no-relax branch (`on = false`, or no slack below `smin`): `post` is the
clamp alone, and both measures are exactly the tested ones. Exact reals (rule 7, as
`commit_conform`). -/
theorem commit_conform_eq (hno : on = false ∨ ∀ i, smin ≤ (stepped αmax αz alpha P d).s i) :
    theta ceq g (post κ μc μ smin mv on dist (stepped αmax αz alpha P d)) =
        theta ceq g (tested αmax αz alpha P d) ∧
      phi f B μ (post κ μc μ smin mv on dist (stepped αmax αz alpha P d)) =
        phi f B μ (tested αmax αz alpha P d) := by
  obtain ⟨hx, hs, hr⟩ := post_xsr_of_no_relax (κ := κ) (μc := μc) (μ := μ) (mv := mv)
    (dist := dist) hno
  constructor
  · unfold theta; rw [hx, hs, hr]; rfl
  · unfold phi; rw [hx, hs]; rfl

end Proper

/-! ## The concrete `D.trial` of the merged model -/

/-- The concrete `D.trial` of the merged model (`LSData`, Core.lean:69). Absolute α,
`αtop = αmax`, relative `α / αmax P` (C3: the code's ladder `alpha` is relative, the absolute
step is `alpha·α^max`, IG:1186-1214). Exact reals (rule 7: the model's `α·d` is the code's
`fl(alpha·fl(α^max·d))`). -/
noncomputable def ipmLS (meas : Pt n m p q → Meas) (model : Pt n m p q → ℝ → ℝ)
    (dir : Pt n m p q → Dir n m p q) (αmax αz : Pt n m p q → ℝ)
    (postP : Pt n m p q → Pt n m p q) : LSData (Pt n m p q) where
  meas := meas
  trial P α := postP (stepped (αmax P) (αz P) (α / αmax P) P (dir P))
  model := model

section Instances

variable {κ μc μ smin mv : ℝ} {on : Bool} {dist : Pt n m p q → Fin q → ℝ}
  {ceq : (Fin n → ℝ) → Fin p' → ℝ} {g : (Fin n → ℝ) → Fin m → ℝ} {f B : (Fin n → ℝ) → ℝ}
  {model : Pt n m p q → ℝ → ℝ} {dir : Pt n m p q → Dir n m p q} {αmax αz : Pt n m p q → ℝ}
  {P : Pt n m p q}

/-- What the merged `Commit`/`CommitS` read at a rung (`D.meas (D.trial x α)`, absolute `α`)
against what the code's test read (`meas (tested …)` at relative `α / αmax`): the tested vector's
`x`, `s` are the absolute step's, θ is equal, and φ is at most the tested value. Equality holds on
the no-relax branch (`ipmLS_rung_conform_eq`). Exact reals (rule 7, as `commit_conform`). -/
theorem ipmLS_rung_conform (hαmax : 0 < αmax P) (α : ℝ) (hμ : 0 ≤ μ)
    (hs : Positivity.PosV (tested (αmax P) (αz P) (α / αmax P) P (dir P)).s) (hmv : 0 < mv) :
    let D := ipmLS (ipmMeas ceq g f B μ) model dir αmax αz (post κ μc μ smin mv on dist)
    let T := tested (αmax P) (αz P) (α / αmax P) P (dir P)
    T.x = P.x + α • (dir P).dx ∧ T.s = P.s + α • (dir P).ds ∧
    (D.meas (D.trial P α)).θ = (ipmMeas ceq g f B μ T).θ ∧
    (D.meas (D.trial P α)).φ ≤ (ipmMeas ceq g f B μ T).φ := by
  intro D T
  have hc := commit_conform (κ := κ) (μc := μc) (smin := smin) (on := on) (dist := dist)
    (ceq := ceq) (g := g) (f := f) (B := B) hμ hs hmv
  have he : α / αmax P * αmax P = α := div_mul_cancel₀ α hαmax.ne'
  refine ⟨?_, ?_, hc.2.1, hc.2.2⟩
  · show P.x + (α / αmax P * αmax P) • (dir P).dx = _; rw [he]
  · show P.s + (α / αmax P * αmax P) • (dir P).ds = _; rw [he]

/-- `ipmLS_rung_conform` on the no-relax branch: the measures are exactly the tested ones. Exact
reals (rule 7, as `commit_conform`). -/
theorem ipmLS_rung_conform_eq (α : ℝ)
    (hno : on = false ∨ ∀ i, smin ≤ (stepped (αmax P) (αz P) (α / αmax P) P (dir P)).s i) :
    let D := ipmLS (ipmMeas ceq g f B μ) model dir αmax αz (post κ μc μ smin mv on dist)
    let T := tested (αmax P) (αz P) (α / αmax P) P (dir P)
    (D.meas (D.trial P α)).θ = (ipmMeas ceq g f B μ T).θ ∧
    (D.meas (D.trial P α)).φ = (ipmMeas ceq g f B μ T).φ :=
  commit_conform_eq (κ := κ) (μc := μc) (mv := mv) (dist := dist) hno

/-- Tiny step: `NamedExc.tiny`'s target `D.trial x (αtop x)` is the code's `alpha = 1` commit
(IG:1263-1271). Untested by design (WB06 §3.9); no conformance claimed. Exact reals (rule 7). -/
theorem tiny_conform {meas : Pt n m p q → Meas} {postP : Pt n m p q → Pt n m p q}
    (hαmax : 0 < αmax P) :
    (ipmLS meas model dir αmax αz postP).trial P (αmax P) =
      postP (stepped (αmax P) (αz P) 1 P (dir P)) := by
  show postP (stepped (αmax P) (αz P) (αmax P / αmax P) P (dir P)) = _
  rw [div_self hαmax.ne']

/-- The SOC instance of the merged `SocRule`: the corrected point `l` is
`postP (stepped (αsoc P l) (αzsoc P l) 1 P (dsoc P l))` (the early SOC accept commits
`DXSL := dxsl_soc`, `alpha := 1`, then `post`; IG:1318-1329, 1758-1764, 1793-1805, 1572-1580). -/
noncomputable def ipmSoc (pmax : ℕ) (κsoc : ℝ) (αsoc αzsoc : Pt n m p q → ℕ → ℝ)
    (dsoc : Pt n m p q → ℕ → Dir n m p q) (postP : Pt n m p q → Pt n m p q)
    (ev : Pt n m p q → Prop) : SocRule (Pt n m p q) :=
  ⟨pmax, κsoc, fun P l => postP (stepped (αsoc P l) (αzsoc P l) 1 P (dsoc P l)), ev⟩

/-- SOC: the corrected point the merged `CommitS` commits has the code's tested corrected
point's `x` and θ, and a φ_μ at most its value (`tested … 1 …` with the SOC's own caps). Exact
reals (rule 7, as `commit_conform`). -/
theorem soc_conform {pmax : ℕ} {κsoc : ℝ} {αsoc αzsoc : Pt n m p q → ℕ → ℝ}
    {dsoc : Pt n m p q → ℕ → Dir n m p q} {ev : Pt n m p q → Prop} (l : ℕ) (hμ : 0 ≤ μ)
    (hs : Positivity.PosV (tested (αsoc P l) (αzsoc P l) 1 P (dsoc P l)).s) (hmv : 0 < mv) :
    let C := (ipmSoc pmax κsoc αsoc αzsoc dsoc (post κ μc μ smin mv on dist) ev).pt P l
    let T := tested (αsoc P l) (αzsoc P l) 1 P (dsoc P l)
    C.x = T.x ∧ theta ceq g C = theta ceq g T ∧ phi f B μ C ≤ phi f B μ T :=
  commit_conform hμ hs hmv

/-- Nested return: re-anchoring changes only `y`, `lam`, `z`, so the outer test's measures at
`(x_R, s_R)` are the committed point's (`Commit.restore`'s `hm`, `hp` read the tested values;
IS:4255-4294, 2136-2150, 1926-2043; IG:2756-2794). Exact reals (rule 7). -/
theorem restore_conform {reanchor : Pt n m p q → Pt n m p q} {Q : Pt n m p q}
    (hre : ∀ Q, (reanchor Q).x = Q.x ∧ (reanchor Q).s = Q.s ∧ (reanchor Q).r = Q.r) :
    theta ceq g (reanchor Q) = theta ceq g Q ∧ phi f B μ (reanchor Q) = phi f B μ Q := by
  obtain ⟨hx, hs, hr⟩ := hre Q
  exact ⟨by unfold theta; rw [hx, hs, hr], by unfold phi; rw [hx, hs]⟩

end Instances

/-! ## The countermodel (finding F5) -/

private theorem relaxOp_theta {on : Bool} {μ smin mv : ℝ} {ceq : (Fin n → ℝ) → Fin p' → ℝ}
    {g : (Fin n → ℝ) → Fin m → ℝ} {P : Pt n m p q} :
    theta ceq g (relaxOp on μ smin mv P) = theta ceq g P := by
  cases on
  · rfl
  · unfold theta
    simp only [relaxOp, ite_true]
    congr 1
    refine Finset.sum_congr rfl fun i _ => ?_
    ring_nf

/-- **RULE-LEVEL countermodel (finding F5).** For every filter margin `γ_φ`, one relax step
makes a point's own stored filter entry over-state its φ_μ by more than the margin `γ_φ θ`, with
θ unchanged and positive: the re-measured point `relaxOp true …` lies below the φ-side of the
open region `{θ' > (1−γ_θ)θ, φ' > φ − γ_φθ}` stored for it, so it passes its own entry. The
filter is not re-measured at a relaxation (C6; no acceptance call after IS:6494). Class:
RULE-LEVEL (about the measures and the acceptance rule only; the shipped-scale numbers are in
finding F5).

**What the point stands for** (2026-12-17). The witness point `P` has `s = 1/2 < smin = 1`,
which no committed point has (outside a nested phase every commit relaxes a slack below `smin`).
`relaxOp` applied at `P` stands in for "some `Δ > 0` coming from a LATER point's relaxation":
the entry stored for an earlier iterate is over-stated by whatever a later relaxation moves `r`,
and re-measuring that iterate in the relaxed problem is what `relaxOp` at `P` models. It is not
an observed solve failure; whether a solve can cycle through it is open. Exact reals
(rule 7). -/
theorem relax_stales_filter (γφ : ℝ) :
    ∃ (ceq : (Fin 1 → ℝ) → Fin 0 → ℝ) (g : (Fin 1 → ℝ) → Fin 1 → ℝ) (f B : (Fin 1 → ℝ) → ℝ)
      (μ smin mv : ℝ) (P : Pt 1 1 0 0),
      0 < μ ∧ 0 < smin ∧ 0 < mv ∧ Positivity.PosV P.s ∧ 0 < theta ceq g P ∧
      theta ceq g (relaxOp true μ smin mv P) = theta ceq g P ∧
      phi f B μ (relaxOp true μ smin mv P) < phi f B μ P - γφ * theta ceq g P := by
  set t : ℝ := 1 / (3 * (|γφ| + 1)) with ht
  have hγ : 0 ≤ |γφ| := abs_nonneg γφ
  have ht0 : 0 < t := by positivity
  refine ⟨fun _ j => j.elim0, fun _ _ => t - 1 / 2, fun _ => 0, fun _ => 0, 1, 1, 1 / 4,
    ⟨fun _ => 0, fun _ => 1 / 2, fun _ => 0, fun _ => 1, fun _ => 0, fun _ => 0⟩,
    one_pos, one_pos, by norm_num, fun _ => by norm_num, ?_, ?_, ?_⟩
  · simpa [theta, abs_of_pos ht0] using ht0
  · exact relaxOp_theta
  · have hrel : Positivity.relaxSlack 1 1 1 (1 / 4) (1 / 2) = 3 / 4 := by
      unfold Positivity.relaxSlack; norm_num
    have hth : theta (fun _ j => j.elim0) (fun _ _ => t - 1 / 2)
        (⟨fun _ => 0, fun _ => 1 / 2, fun _ => 0, fun _ => 1, fun _ => 0, fun _ => 0⟩ :
          Pt 1 1 0 0) = t := by
      simp [theta, abs_of_pos ht0]
    rw [hth]
    simp only [phi, relaxOp, ite_true, hrel, Finset.univ_unique, Finset.sum_singleton]
    -- log(3/4) − log(1/2) = log(3/2) ≥ 1 − 2/3 = 1/3 > γφ·t
    have hlog : (1 : ℝ) / 3 ≤ Real.log (3 / 4) - Real.log (1 / 2) := by
      rw [← Real.log_div (by norm_num) (by norm_num)]
      have := Real.one_sub_inv_le_log_of_pos (x := (3 / 4 : ℝ) / (1 / 2)) (by norm_num)
      norm_num at this ⊢
      linarith
    have hγt : γφ * t < 1 / 3 := by
      have h1 : γφ * t ≤ |γφ| * t := mul_le_mul_of_nonneg_right (le_abs_self γφ) ht0.le
      have h2 : |γφ| * t < 1 / 3 := by
        rw [ht, show |γφ| * (1 / (3 * (|γφ| + 1))) = |γφ| / (3 * (|γφ| + 1)) by ring,
          div_lt_iff₀ (by positivity)]
        linarith
      linarith
    nlinarith [hlog, hγt]

/-! ## Between relaxations, and the tail after the last relaxation (the F5 decision, 2026-12-17) -/

section Framing

variable {κ μc μ smin mv : ℝ} {on : Bool} {dist : Pt n m p q → Fin q → ℝ}

/-- The relaxation fires at a commit whose pre-`post` vector is `S`: the branch is on (rule 2,
outside a nested phase, `alpha > 0`, IS:6480-6496) and some slack is below `smin`. -/
def RelaxFires (on : Bool) (smin : ℝ) (S : Pt n m p q) : Prop :=
  on = true ∧ ∃ i, S.s i < smin

theorem not_relaxFires_iff {S : Pt n m p q} :
    ¬ RelaxFires on smin S ↔ (on = false ∨ ∀ i, smin ≤ S.s i) := by
  unfold RelaxFires
  cases on <;> simp

/-- With no relaxation, `post` is the CLAMP-ONLY post (`on = false`). -/
theorem post_eq_clamp_of_no_relax {S : Pt n m p q} (h : ¬ RelaxFires on smin S) :
    post κ μc μ smin mv on dist S = post κ μc μ smin mv false dist S := by
  rcases not_relaxFires_iff.mp h with hoff | hge
  · rw [hoff]
  · cases on
    · rfl
    · have hs : ∀ i, smin ≤ (clampOp κ μc dist S).s i := hge
      show relaxOp true μ smin mv (clampOp κ μc dist S) = clampOp κ μc dist S
      generalize clampOp κ μc dist S = Q at hs
      have e2 : ∀ i, Positivity.relaxSlack μ (Q.lam i) smin mv (Q.s i) = Q.s i :=
        fun i => relaxSlack_of_ge (hs i)
      simp only [relaxOp, ite_true, e2, sub_self, add_zero]

/-- **Between relaxations, every rung.** For the CLAMP-ONLY `ipmLS`, what the merged relations
read at ANY rung `α` (accepted or rejected) is exactly what the code's test read there. So on a
stretch with no relaxation a verdict read at the tested point is the same verdict read on this
`ipmLS` (`test_reads`). The merged run statements are applied on the tail only, under explicit
premises (`tail_lrun`, `tail_lrunA7`, `tail_lrunGated` and the schemas applied to them). Exact
reals (rule 7, as `commit_conform`). -/
theorem clampLS_rung_eq {ceq : (Fin n → ℝ) → Fin p' → ℝ} {g : (Fin n → ℝ) → Fin m → ℝ}
    {f B : (Fin n → ℝ) → ℝ} {model : Pt n m p q → ℝ → ℝ} {dir : Pt n m p q → Dir n m p q}
    {αmax αz : Pt n m p q → ℝ} (P : Pt n m p q) (α : ℝ) :
    let D := ipmLS (ipmMeas ceq g f B μ) model dir αmax αz (post κ μc μ smin mv false dist)
    let T := tested (αmax P) (αz P) (α / αmax P) P (dir P)
    (D.meas (D.trial P α)).θ = (ipmMeas ceq g f B μ T).θ ∧
    (D.meas (D.trial P α)).φ = (ipmMeas ceq g f B μ T).φ :=
  ipmLS_rung_conform_eq (κ := κ) (μc := μc) (mv := mv) (dist := dist) α (Or.inl rfl)

/-- **A stretch between relaxations.** A run `pts` whose commit `k` is `post` of a pre-`post`
vector `pre k` (`stepped …` on a ladder or SOC accept, the re-anchored point on a nested return),
on a window `[a, b)` (`hcommit`, `hpre`, `hno` are required on the window only; restated
2026-12-17, they were required at every `k`). On the window, every commit is the clamp-only post
and `r` is constant.

**What ends a stretch** (the stretch event is "`r` changes at a commit"; 2026-12-17). `r` changes
at commit `k` in exactly two ways, and the window excludes both:
* a relaxation fires (`post` moves `r`): excluded by `hno`;
* the pre-`post` vector carries a different `r` from the current point's: excluded by `hpre`.
  In the code this is a commit from a RESTORED point. A non-finite rollback (IS:3953-3957,
  snapshot IS:6377), a watchdog revert (IG:1997-2004) and a watchdog cancel (IG:2024-2026)
  restore `XSL` and `z` from a snapshot (the watchdog's is taken at IG:1959-1961). At `d1b883faf`
  none of them restored `slack_relaxation_` (finding F3, a defect there), so `hpre` held at
  those commits, but the restored point's θ was measured against the advanced `r`. In the fixed
  code, the pin `907091f84` (fixed in `62980eda2` (rollback) and `15df022b0` (watchdog
  revert/cancel); IS:3958-3962, IG:2006, 2027), each of them restores `r` with `XSL`, so `hpre` fails at such a commit when a
  relaxation fired since the snapshot, and the stretch ENDS there.
  A restoring commit with no relaxation since its snapshot keeps `r` and stays inside the
  stretch. Exact reals (rule 7). -/
theorem stretch_clamp_only {pts pre : ℕ → Pt n m p q} {a b : ℕ}
    (hcommit : ∀ k, a ≤ k → k < b → pts (k + 1) = post κ μc μ smin mv on dist (pre k))
    (hpre : ∀ k, a ≤ k → k < b → (pre k).r = (pts k).r)
    (hno : ∀ k, a ≤ k → k < b → ¬ RelaxFires on smin (pre k)) :
    (∀ k, a ≤ k → k < b → pts (k + 1) = post κ μc μ smin mv false dist (pre k)) ∧
    ∀ k, a ≤ k → k ≤ b → (pts k).r = (pts a).r := by
  refine ⟨fun k hak hkb =>
    (hcommit k hak hkb).trans (post_eq_clamp_of_no_relax (hno k hak hkb)), ?_⟩
  intro k hak hkb
  induction k with
  | zero => rw [Nat.le_zero.mp hak]
  | succ k ih =>
    rcases Nat.eq_or_lt_of_le hak with h | h
    · rw [h]
    · have hk : a ≤ k := Nat.lt_succ_iff.mp h
      rw [hcommit k hk (by omega), post_eq_clamp_of_no_relax (hno k hk (by omega))]
      have := (post_xsr_of_no_relax (κ := κ) (μc := μc) (μ := μ) (smin := smin) (mv := mv)
        (dist := dist) (P := pre k) (on := false) (Or.inl rfl)).2.2
      rw [this, hpre k hk (by omega)]
      exact ih hk (by omega)

/-- `r` is constant on a stretch between relaxations (`stretch_clamp_only`'s second part; the
hypotheses on the window only, restated 2026-12-17; what ends a stretch is in
`stretch_clamp_only`). -/
theorem stretch_r_const {pts pre : ℕ → Pt n m p q} {a b : ℕ}
    (hcommit : ∀ k, a ≤ k → k < b → pts (k + 1) = post κ μc μ smin mv on dist (pre k))
    (hpre : ∀ k, a ≤ k → k < b → (pre k).r = (pts k).r)
    (hno : ∀ k, a ≤ k → k < b → ¬ RelaxFires on smin (pre k)) {k : ℕ} (hak : a ≤ k)
    (hkb : k ≤ b) : (pts k).r = (pts a).r :=
  (stretch_clamp_only hcommit hpre hno).2 k hak hkb

/-- H-RELAX-FIN. [EMPIRICAL] Finitely many relaxations in the barrier phase that starts at `a`
(the final, unbounded phase): only finitely many commits `k ≥ a` relax. The code does NOT enforce
it: no counter, no cap. Unbounded form, amended 2026-12-17: a bounded window was vacuous,
because on any window `[a, b)` with `b : ℕ` the hypothesis holds trivially with `K = b`, so its
only content is on the final, unbounded phase. It PRESUPPOSES that the phase from `a` is final
(one μ from `a` on); that a final phase exists is the separate premise H-MU-FIN, stated
explicitly in the tail schemas (`hμfix`, section "The tail as a run of the merged relations"). -/
def RelaxFin (relaxAt : ℕ → Prop) (a : ℕ) : Prop :=
  ∃ K, ∀ k, a ≤ k → relaxAt k → k < K

/-- H-RELAX-FIN gives the tail hypothesis `hlast`: some `K ≥ a` is after the last relaxation. -/
theorem relaxFin_hlast {relaxAt : ℕ → Prop} {a : ℕ} (h : RelaxFin relaxAt a) :
    ∃ K, a ≤ K ∧ ∀ k, K ≤ k → ¬ relaxAt k := by
  obtain ⟨K, hK⟩ := h
  exact ⟨max a K, le_max_left _ _, fun k hk hr =>
    absurd (hK k (le_of_max_le_left hk) hr) (not_lt.mpr (le_of_max_le_right hk))⟩

/-- **Conditional schema (conditional on H-RELAX-FIN for the final phase, `hlast`): the tail
after the last relaxation.** From `K` on, every commit is the clamp-only post and `r` is
constant, so the tail is a run in ONE fixed measure. This alone does not apply a merged schema:
the tail becomes a run of a merged relation only under the further premises H-MU-FIN,
H-TAIL-LADDER and H-C-PATHS, and the schemas are applied there (`tail_lrun`, `tail_no_cycle`,
`tail_theorem1`, …), each conditional on H-RELAX-FIN as well as on those premises and its own
hypotheses. H-RELAX-FIN is [EMPIRICAL]: the code does not enforce it. `hcommit` and
`hpre` are required from `K` on only (restated 2026-12-17; they were required at every `k`, which
excluded SOC accepts, nested returns and exception commits anywhere in the run). In the fixed
code (finding F3, fixed in `62980eda2` (rollback) and `15df022b0` (watchdog revert/cancel)) a
commit after `K` from a point restored with a different `r` violates `hpre`, so the tail
hypotheses also exclude it. Exact reals (rule 7). -/
theorem tail_clamp_only {pts pre : ℕ → Pt n m p q} {K : ℕ}
    (hcommit : ∀ k, K ≤ k → pts (k + 1) = post κ μc μ smin mv on dist (pre k))
    (hpre : ∀ k, K ≤ k → (pre k).r = (pts k).r)
    (hlast : ∀ k, K ≤ k → ¬ RelaxFires on smin (pre k)) :
    (∀ k, K ≤ k → pts (k + 1) = post κ μc μ smin mv false dist (pre k)) ∧
    ∀ k, K ≤ k → (pts k).r = (pts K).r := by
  refine ⟨fun k hk => (hcommit k hk).trans (post_eq_clamp_of_no_relax (hlast k hk)), ?_⟩
  intro k hk
  exact (stretch_clamp_only (a := K) (b := k) (fun j hj _ => hcommit j hj)
    (fun j hj _ => hpre j hj) (fun j hj _ => hlast j hj)).2 k hk le_rfl

/-- **Conditional schema (conditional on H-RELAX-FIN for the final phase, `hlast`).** On the
tail after the last relaxation, a ladder commit at relative `alpha k` (C3) IS the clamp-only
`ipmLS`'s trial at the absolute step `alpha k · αmax`, the merged `Commit`'s rung. `hcommit` is
required from `K` on only (restated 2026-12-17). Exact reals (rule 7). -/
theorem tail_ladder_is_trial {meas : Pt n m p q → Meas} {model : Pt n m p q → ℝ → ℝ}
    {dir : Pt n m p q → Dir n m p q} {αmax αz : Pt n m p q → ℝ} {pts : ℕ → Pt n m p q}
    {alpha : ℕ → ℝ} {K : ℕ}
    (hcommit : ∀ k, K ≤ k → pts (k + 1) =
      post κ μc μ smin mv on dist (stepped (αmax (pts k)) (αz (pts k)) (alpha k) (pts k)
        (dir (pts k))))
    (hαmax : ∀ k, 0 < αmax (pts k))
    (hlast : ∀ k, K ≤ k →
      ¬ RelaxFires on smin (stepped (αmax (pts k)) (αz (pts k)) (alpha k) (pts k) (dir (pts k))))
    (k : ℕ) (hk : K ≤ k) :
    pts (k + 1) = (ipmLS meas model dir αmax αz (post κ μc μ smin mv false dist)).trial (pts k)
      (alpha k * αmax (pts k)) := by
  rw [hcommit k hk, post_eq_clamp_of_no_relax (hlast k hk)]
  show _ = post κ μc μ smin mv false dist
    (stepped (αmax (pts k)) (αz (pts k)) (alpha k * αmax (pts k) / αmax (pts k)) (pts k)
      (dir (pts k)))
  rw [mul_div_cancel_right₀ _ (hαmax k).ne']

/-- **Conditional schema (conditional on H-RELAX-FIN, `RelaxFin`, for the phase from `a`).**
`tail_clamp_only` from `RelaxFin` itself, with `relaxAt k := RelaxFires on smin (pre k)`: some
`K ≥ a` starts a tail on which every commit is the clamp-only post and `r` is constant.
`hcommit`, `hpre` are required from `a` on only (restated 2026-12-17). H-RELAX-FIN is
[EMPIRICAL]: the code does not enforce it. Exact reals (rule 7). -/
theorem tail_clamp_only_of_relaxFin {pts pre : ℕ → Pt n m p q} {a : ℕ}
    (hcommit : ∀ k, a ≤ k → pts (k + 1) = post κ μc μ smin mv on dist (pre k))
    (hpre : ∀ k, a ≤ k → (pre k).r = (pts k).r)
    (hfin : RelaxFin (fun k => RelaxFires on smin (pre k)) a) :
    ∃ K, a ≤ K ∧ (∀ k, K ≤ k → pts (k + 1) = post κ μc μ smin mv false dist (pre k)) ∧
      ∀ k, K ≤ k → (pts k).r = (pts K).r := by
  obtain ⟨K, haK, hlast⟩ := relaxFin_hlast hfin
  exact ⟨K, haK, tail_clamp_only (fun k hk => hcommit k (haK.trans hk))
    (fun k hk => hpre k (haK.trans hk)) hlast⟩

/-- **Conditional schema (conditional on H-RELAX-FIN, `RelaxFin`, for the phase from `a`).**
`tail_ladder_is_trial` from `RelaxFin` itself, with `relaxAt k` the relaxation firing at the
ladder commit `k`: some `K ≥ a` starts a tail on which each commit IS the clamp-only `ipmLS`'s
trial at the absolute step `alpha k · αmax`. `hcommit` is required from `a` on only (restated
2026-12-17). H-RELAX-FIN is [EMPIRICAL]. Exact reals (rule 7). -/
theorem tail_ladder_is_trial_of_relaxFin {meas : Pt n m p q → Meas}
    {model : Pt n m p q → ℝ → ℝ} {dir : Pt n m p q → Dir n m p q} {αmax αz : Pt n m p q → ℝ}
    {pts : ℕ → Pt n m p q} {alpha : ℕ → ℝ} {a : ℕ}
    (hcommit : ∀ k, a ≤ k → pts (k + 1) =
      post κ μc μ smin mv on dist (stepped (αmax (pts k)) (αz (pts k)) (alpha k) (pts k)
        (dir (pts k))))
    (hαmax : ∀ k, 0 < αmax (pts k))
    (hfin : RelaxFin (fun k => RelaxFires on smin
      (stepped (αmax (pts k)) (αz (pts k)) (alpha k) (pts k) (dir (pts k)))) a) :
    ∃ K, a ≤ K ∧ ∀ k, K ≤ k →
      pts (k + 1) = (ipmLS meas model dir αmax αz (post κ μc μ smin mv false dist)).trial (pts k)
        (alpha k * αmax (pts k)) := by
  obtain ⟨K, haK, hlast⟩ := relaxFin_hlast hfin
  exact ⟨K, haK, fun k hk =>
    tail_ladder_is_trial (fun j hj => hcommit j (haK.trans hj)) hαmax hlast k hk⟩

end Framing

/-! ## The tail as a run of the merged relations (conditional schemas; 2026-12-17)

`tail_clamp_only` makes the tail after the last relaxation a run in ONE fixed measure. This
section turns that into REAL instances of the merged relations and APPLIES the merged schemas to
them. Three premises, each an explicit hypothesis:
* **(i) H-MU-FIN** (`hμfix`): the barrier parameter `μs k` the code tests and commits at is one
  value `μ` from `K` on. In the code that needs finitely many μ-events and finitely many nested
  entries and returns in the solve; (a) bounds the μ-events per phase and per episode but NOT the
  number of returning episodes (A7 of the statements note), so (a) does not give it. `RelaxFin`
  presupposes such a final phase; `hμfix` states that it exists.
* **(ii) H-TAIL-LADDER** (`hpath`'s shape): every commit from `K` on is a ladder accept. This
  excludes from `K` on the SOC accepts, the tiny step, the watchdog's relaxed step, revert and
  cancel, the soft step, the rollback and every nested entry and return; it packs H-TINY,
  H-WD-FIN, H-SOFT-FIN and their SOC/nested analogues for the tail. Commits before `K` are
  unconstrained.
* **(iii) H-C-PATHS** (`hpath`'s verdicts): the code's verdicts at each rung are the merged
  acceptance tests READ AT THE TESTED POINT (`testLS`, the code's `XSL2`, IG:811-891), and the
  filter moves exactly as the relation says. The default code does not satisfy (iii) at a step for
  which a test of (18) or (20) holds only through its round-off slack (WB06 §3.10). The tail schemas
  say nothing about a tail with infinitely many such steps.
Under these and H-RELAX-FIN (`hlast`), the tail from `K` is a run of the merged relation over the
clamp-only `ipmLS` at `μ` (`tail_lrun`, `tail_lrunA7`, `tail_lrunGated`): the verdicts transfer
from the tested point to the committed one by `clampLS_rung_eq` (`test_reads`). Every theorem
here is a **conditional schema**: conditional on H-MU-FIN, H-TAIL-LADDER, H-C-PATHS and
H-RELAX-FIN (all [EMPIRICAL]; `contracts/ipm-driver-v021-hypotheses.md`), and on the applied
schema's own hypotheses. Not a claim that a solver run converges. Exact reals (rule 7: IFP-3,
the absolute α, `std::log`, the FP filter margins).

**Which rule is the code's.** Under the default keys the code's filter update is WB06 A-7
(`IpmV021A7.CommitA7`, the relation of `tail_lrunA7`); under `ipm.filter_augment_above_theta_min`
it is `IpmV021Gated.CommitGated` (`tail_lrunGated`). The plain `IpmV021.Commit` (`tail_lrun`) is
the abstract rule of `IpmV021Commit`; its premise (iii) holds for the code only where the two
updates agree.

**Not instantiated.** `v021S_*` (`IpmV021Soc`): a ladder-only tail is an `LRunS` by `lrun_toS`,
with the same conclusions as `tail_no_cycle`/`tail_theorem1`; a tail WITH SOC accepts
additionally needs an SOC row of H-C-PATHS (the corrected point's verdict read at its tested
measures, `soc_conform` with no relaxation) and `CommitS.soc`/`CommitA7.socKeep`/`socAug`
constructors in the builders. The Theorem 2 forms (`v021A_theorem2`, `v021G_theorem2`,
`v021S_theorem2`): they are stated at `αtop ≡ 1` (`α/α_max` units) on a `CritData`, while
`ipmLS` is in absolute units with `αtop = α^max`; applying them additionally needs the tail
data restated in relative units (where W&B05 (9) carries `δ·α_max^{1−s_φ}`, see `Commit`), a
`CritData` over it, `FilterInit` at `K`, and their IL rows on the tail. -/

section TailRuns

open Filter Topology IpmV021.A7 IpmV021.Gated IpmV021.SocCommit

variable {ceq : (Fin n → ℝ) → Fin p' → ℝ} {g : (Fin n → ℝ) → Fin m → ℝ} {f B : (Fin n → ℝ) → ℝ}
  {model : Pt n m p q → ℝ → ℝ} {dir : Pt n m p q → Dir n m p q} {αmax αz : Pt n m p q → ℝ}

/-- The code's TESTED-point data: the same measure and model as `ipmLS`, with the trial at
absolute `α` the TESTED vector `XSL2` at relative `α / αmax` (IG:823), the point the code's
acceptance test reads (IG:811-891). Exact reals (rule 7). -/
noncomputable def testLS (meas : Pt n m p q → Meas) (model : Pt n m p q → ℝ → ℝ)
    (dir : Pt n m p q → Dir n m p q) (αmax αz : Pt n m p q → ℝ) : LSData (Pt n m p q) where
  meas := meas
  trial P α := tested (αmax P) (αz P) (α / αmax P) P (dir P)
  model := model

private theorem meas_ext' {a b : Meas} (h1 : a.θ = b.θ) (h2 : a.φ = b.φ) : a = b := by
  obtain ⟨_, _, _⟩ := a
  obtain ⟨_, _, _⟩ := b
  simp only at h1 h2
  subst h1 h2
  rfl

/-- The tested and the clamp-only committed trial have the same measures at every rung
(`clampLS_rung_eq`). Exact reals (rule 7). -/
theorem test_trialM {μ κ μc smin mv : ℝ} {dist : Pt n m p q → Fin q → ℝ}
    (st : FSt (Pt n m p q)) (α : ℝ) :
    trialM (testLS (ipmMeas ceq g f B μ) model dir αmax αz) st α =
      trialM (ipmLS (ipmMeas ceq g f B μ) model dir αmax αz
        (post κ μc μ smin mv false dist)) st α := by
  have h := clampLS_rung_eq (κ := κ) (μc := μc) (μ := μ) (smin := smin) (mv := mv)
    (dist := dist) (ceq := ceq) (g := g) (f := f) (B := B) (model := model) (dir := dir)
    (αmax := αmax) (αz := αz) st.x α
  exact meas_ext' h.1.symm h.2.symm

/-- **The verdicts transfer.** Every f-type, h-type and acceptability test of the merged model
(any strategy `σ`) reads the same at the tested data and at the clamp-only `ipmLS`. Exact reals
(rule 7). -/
theorem test_reads {μ κ μc smin mv : ℝ} {dist : Pt n m p q → Fin q → ℝ} {η : ℝ}
    (σ : Strategy (Set (ℝ × ℝ))) (st : FSt (Pt n m p q)) (α : ℝ) :
    let Dt := testLS (ipmMeas ceq g f B μ) model dir αmax αz
    let D := ipmLS (ipmMeas ceq g f B μ) model dir αmax αz (post κ μc μ smin mv false dist)
    (FStep σ η Dt st α ↔ FStep σ η D st α) ∧ (HStep σ Dt st α ↔ HStep σ D st α) ∧
      (Acceptable σ η Dt st α ↔ Acceptable σ η D st α) := by
  intro Dt D
  have h : trialM Dt st α = trialM D st α := test_trialM st α
  unfold Acceptable FStep HStep
  rw [h]
  exact ⟨Iff.rfl, Iff.rfl, Iff.rfl⟩

/-- Evaluability transfers when it reads only `x`, `s`, `r` (the code's check evaluates `f`, `c`
at `x` and `log` of the stored slack, IG:811-891). -/
private theorem test_ev {meas : Pt n m p q → Meas} {μ κ μc smin mv : ℝ}
    {dist : Pt n m p q → Fin q → ℝ} {S : SocRule (Pt n m p q)}
    (hev : ∀ P Q : Pt n m p q, P.x = Q.x → P.s = Q.s → P.r = Q.r → (S.ev P ↔ S.ev Q))
    (x : Pt n m p q) (α : ℝ) :
    S.ev ((testLS meas model dir αmax αz).trial x α) ↔
      S.ev ((ipmLS meas model dir αmax αz (post κ μc μ smin mv false dist)).trial x α) := by
  have h := post_xsr_of_no_relax (κ := κ) (μc := μc) (μ := μ) (smin := smin) (mv := mv)
    (dist := dist) (P := stepped (αmax x) (αz x) (α / αmax x) x (dir x)) (on := false)
    (Or.inl rfl)
  exact hev _ _ h.1.symm h.2.1.symm h.2.2.symm

/-- **H-C-PATHS (iii) with H-TAIL-LADDER (ii), the plain rule's ladder row.** The commit from
`x` (filter `F`) to filter `F'` is a ladder accept at the relative rung `r^j` (C3: absolute
`α^max·r^j`), the first rung or at or above `α_min`, every earlier rung rejected, accepted
f-type (filter kept) or h-type (filter augmented by the open region of `x`); every verdict is
read on `Dt` (the TESTED point, `testLS`); `pre` is the vector before `post` (IS:6401-6412).
The plain `Commit` has no evaluability: a rung the code rejects as un-evaluable but the merged
test would accept violates this premise (the gated rows read evaluability, `AccG`).
`pre = stepped …` hard-codes `ipm.undamped_bound_multiplier_step` ON (see `stepped`). Code: the
ladder IG:1186-1291, the commit IS:6401. Exact reals (rule 7). -/
def CodeLadder (P : FilterParams) (η r : ℝ) (Dt : LSData (Pt n m p q))
    (αmax αz αmin : Pt n m p q → ℝ) (dir : Pt n m p q → Dir n m p q) (x : Pt n m p q)
    (F F' : Set (ℝ × ℝ)) (pre : Pt n m p q) : Prop :=
  ∃ j : ℕ, (j = 0 ∨ αmin x ≤ αmax x * r ^ j) ∧
    (∀ i < j, ¬ Acceptable (P.strategy P.openRegion) η Dt ⟨x, F⟩ (αmax x * r ^ i)) ∧
    ((FStep (P.strategy P.openRegion) η Dt ⟨x, F⟩ (αmax x * r ^ j) ∧ F' = F) ∨
      (HStep (P.strategy P.openRegion) Dt ⟨x, F⟩ (αmax x * r ^ j) ∧
        F' = F ∪ P.openRegion (Dt.meas x))) ∧
    pre = stepped (αmax x) (αz x) (r ^ j) x (dir x)

/-- **H-C-PATHS (iii) with H-TAIL-LADDER (ii), the ladder row of the gated relations**
(`CommitA7` with `Kt = A7Keep`, `CommitGated` with `Kt = CaseIKeep`): a ladder accept at the
relative rung `r^j` by the gated, evaluable test `AccG` (WB06 A-5.4), the first rung or at or
above `α_min`, every earlier rung rejected by it; the filter is kept iff the keep test `Kt` holds
on the accepted trial; every verdict is read on `Dt` (the TESTED point). `pre = stepped …`
hard-codes `ipm.undamped_bound_multiplier_step` ON (see `stepped`). Code: the ladder
IG:1186-1291, the A-7 verdict and the augmentation `filter_acceptance.h` (C1 of the statements
note), the commit IS:6401. Exact reals (rule 7). -/
def CodeLadderK (P : FilterParams) (η θmin r : ℝ) (S : SocRule (Pt n m p q))
    (Dt : LSData (Pt n m p q)) (Kt : FSt (Pt n m p q) → ℝ → Pt n m p q → Prop)
    (αmax αz αmin : Pt n m p q → ℝ) (dir : Pt n m p q → Dir n m p q) (x : Pt n m p q)
    (F F' : Set (ℝ × ℝ)) (pre : Pt n m p q) : Prop :=
  ∃ j : ℕ, (j = 0 ∨ αmin x ≤ αmax x * r ^ j) ∧
    (∀ i < j, ¬ AccG P η Dt θmin S ⟨x, F⟩ (αmax x * r ^ i)) ∧
    AccG P η Dt θmin S ⟨x, F⟩ (αmax x * r ^ j) ∧
    ((Kt ⟨x, F⟩ (αmax x * r ^ j) (Dt.trial x (αmax x * r ^ j)) ∧ F' = F) ∨
      (¬ Kt ⟨x, F⟩ (αmax x * r ^ j) (Dt.trial x (αmax x * r ^ j)) ∧
        F' = F ∪ P.openRegion (Dt.meas x))) ∧
    pre = stepped (αmax x) (αz x) (r ^ j) x (dir x)

variable {κ mv : ℝ} {sminOf : ℝ → ℝ} {on : Bool} {dist : Pt n m p q → Fin q → ℝ}
  {αmin : Pt n m p q → ℝ} {μs : ℕ → ℝ} {μ : ℝ} {pts pre : ℕ → Pt n m p q}
  {F : ℕ → Set (ℝ × ℝ)} {K : ℕ}

/-- The commit at the rung `r^j`, read on the clamp-only `ipmLS` at the absolute step
`α^max·r^j` (proof-internal; `tail_ladder_is_trial`'s identity). -/
private theorem tail_commit_eq (hαmax : ∀ x, 0 < αmax x) {r : ℝ} {k j : ℕ}
    (hc : pts (k + 1) = post κ μ μ (sminOf μ) mv on dist (pre k))
    (hl : ¬ RelaxFires on (sminOf μ) (pre k))
    (hpre : pre k = stepped (αmax (pts k)) (αz (pts k)) (r ^ j) (pts k) (dir (pts k))) :
    pts (k + 1) = (ipmLS (ipmMeas ceq g f B μ) model dir αmax αz
      (post κ μ μ (sminOf μ) mv false dist)).trial (pts k) (αmax (pts k) * r ^ j) := by
  rw [hc, post_eq_clamp_of_no_relax hl, hpre]
  show _ = post κ μ μ (sminOf μ) mv false dist
    (stepped (αmax (pts k)) (αz (pts k)) (αmax (pts k) * r ^ j / αmax (pts k)) (pts k)
      (dir (pts k)))
  rw [mul_div_cancel_left₀ _ (hαmax _).ne']

/-- **Conditional schema (conditional on H-MU-FIN, H-TAIL-LADDER, H-C-PATHS and H-RELAX-FIN):
the tail is a run of the merged `Commit`.** From `K` on, under `hμfix` (i), `hpath` (ii, iii),
the code's commit `hcommit` and `hlast` (H-RELAX-FIN's tail form), the shifted tail
`⟨pts (i + K), F (i + K)⟩` is an all-`none` `LRun` of the merged `IpmV021.Commit` over the
clamp-only `ipmLS` at `μ`, rungs `α^max·r^j` (`αtop = α^max`), for any exception relation. Every
hypothesis is required from `K` on only. Exact reals (rule 7). -/
theorem tail_lrun {P : FilterParams} {η r : ℝ} (hαmax : ∀ x, 0 < αmax x)
    (hμfix : ∀ k, K ≤ k → μs k = μ)
    (hpath : ∀ k, K ≤ k → CodeLadder P η r (testLS (ipmMeas ceq g f B (μs k)) model dir αmax αz)
      αmax αz αmin dir (pts k) (F k) (F (k + 1)) (pre k))
    (hcommit : ∀ k, K ≤ k →
      pts (k + 1) = post κ (μs k) (μs k) (sminOf (μs k)) mv on dist (pre k))
    (hlast : ∀ k, K ≤ k → ¬ RelaxFires on (sminOf (μs k)) (pre k))
    (ExcOK : Exc → FSt (Pt n m p q) → FSt (Pt n m p q) → Prop) :
    LRun P η (ipmLS (ipmMeas ceq g f B μ) model dir αmax αz (post κ μ μ (sminOf μ) mv false dist))
      r αmax αmin ExcOK (fun _ => none) (fun i => ⟨pts (i + K), F (i + K)⟩) := by
  intro i
  have hk : K ≤ i + K := Nat.le_add_left K i
  have hp := hpath _ hk
  have hc := hcommit _ hk
  have hl := hlast _ hk
  rw [hμfix _ hk] at hp hc hl
  obtain ⟨j, hmin, hfirst, hFH, hpre⟩ := hp
  have he := tail_commit_eq (ceq := ceq) (g := g) (f := f) (B := B) (model := model) hαmax hc hl
    hpre
  show IpmV021.Commit P η _ r αmax αmin ExcOK none ⟨pts (i + K), F (i + K)⟩
    ⟨pts (i + 1 + K), F (i + 1 + K)⟩
  rw [show i + 1 + K = i + K + 1 by omega, he]
  have hfirst' : ∀ i' < j, ¬ Acceptable (P.strategy P.openRegion) η
      (ipmLS (ipmMeas ceq g f B μ) model dir αmax αz (post κ μ μ (sminOf μ) mv false dist))
      ⟨pts (i + K), F (i + K)⟩ (αmax (pts (i + K)) * r ^ i') := fun i' hi' hacc =>
    hfirst i' hi' ((test_reads (κ := κ) (μc := μ) (smin := sminOf μ) (mv := mv) (dist := dist)
      (P.strategy P.openRegion) _ _).2.2.mpr hacc)
  rcases hFH with ⟨hf, hF⟩ | ⟨hh, hF⟩
  · rw [hF]
    exact IpmV021.Commit.ladderF ⟨pts (i + K), F (i + K)⟩ j hmin hfirst'
      ((test_reads (κ := κ) (μc := μ) (smin := sminOf μ) (mv := mv) (dist := dist)
        (P.strategy P.openRegion) _ _).1.mp hf)
  · rw [hF]
    exact IpmV021.Commit.ladderH ⟨pts (i + K), F (i + K)⟩ j hmin hfirst'
      ((test_reads (κ := κ) (μc := μ) (smin := sminOf μ) (mv := mv) (dist := dist)
        (η := η) (P.strategy P.openRegion) _ _).2.1.mp hh)

/-- The filter of a `CodeLadder` commit only grows (proof-internal). -/
private theorem codeLadder_mono {P : FilterParams} {η r : ℝ} {Dt : LSData (Pt n m p q)}
    {x : Pt n m p q} {F F' : Set (ℝ × ℝ)} {S : Pt n m p q}
    (h : CodeLadder P η r Dt αmax αz αmin dir x F F' S) : F ⊆ F' := by
  obtain ⟨_, _, _, ⟨_, hF⟩ | ⟨_, hF⟩, _⟩ := h
  · rw [hF]
  · rw [hF]; exact Set.subset_union_left

/-- The filter of a `CodeLadderK` commit only grows (proof-internal). -/
private theorem codeLadderK_mono {P : FilterParams} {η θmin r : ℝ} {S : SocRule (Pt n m p q)}
    {Dt : LSData (Pt n m p q)} {Kt : FSt (Pt n m p q) → ℝ → Pt n m p q → Prop}
    {x : Pt n m p q} {F F' : Set (ℝ × ℝ)} {pre' : Pt n m p q}
    (h : CodeLadderK P η θmin r S Dt Kt αmax αz αmin dir x F F' pre') : F ⊆ F' := by
  obtain ⟨_, _, _, _, ⟨_, hF⟩ | ⟨_, hF⟩, _⟩ := h
  · rw [hF]
  · rw [hF]; exact Set.subset_union_left

/-- **Conditional schema (conditional on H-MU-FIN, H-TAIL-LADDER, H-C-PATHS, H-RELAX-FIN; and
on `v021_no_cycle`'s IL4): no cycling on the tail.** `tail_lrun`, then `IpmV021.v021_no_cycle`
applied to the shifted tail (its `hfin` holds with `K = 0`: every tail label is `none`). The
code's iterates are not eventually periodic in `(θ, φ_μ)` read at the tail's `μ`. `hL4` is
W&B05 Lemma 4's (28) (IL4) on the tail. One μ-phase (H-MU-FIN); exact reals (rule 7). -/
theorem tail_no_cycle {P : FilterParams} {η r : ℝ} (hη : 0 < η) (hr0 : 0 < r)
    (hαmax : ∀ x, 0 < αmax x) (hμfix : ∀ k, K ≤ k → μs k = μ)
    (hpath : ∀ k, K ≤ k → CodeLadder P η r (testLS (ipmMeas ceq g f B (μs k)) model dir αmax αz)
      αmax αz αmin dir (pts k) (F k) (F (k + 1)) (pre k))
    (hcommit : ∀ k, K ≤ k →
      pts (k + 1) = post κ (μs k) (μs k) (sminOf (μs k)) mv on dist (pre k))
    (hlast : ∀ k, K ≤ k → ¬ RelaxFires on (sminOf (μs k)) (pre k))
    (hL4 : ∀ k, K ≤ k → theta ceq g (pts k) = 0 → ∀ α, 0 < α → model (pts k) α < 0) :
    ¬ ∃ K' per, 0 < per ∧ ∀ k ≥ K',
      (ipmMeas ceq g f B μ (pts (k + per))).pair = (ipmMeas ceq g f B μ (pts k)).pair := by
  rintro ⟨K', per, hper, hcyc⟩
  refine IpmV021.v021_no_cycle P η _ hη hr0 hαmax
    (tail_lrun (κ := κ) hαmax hμfix hpath hcommit hlast (fun _ _ _ => False)) ⟨0, fun _ _ => rfl⟩
    (fun k h0 α hα => hL4 (k + K) (Nat.le_add_left K k) h0 α hα) ⟨K', per, hper, fun k hk => ?_⟩
  show (ipmMeas ceq g f B μ (pts (k + per + K))).pair = (ipmMeas ceq g f B μ (pts (k + K))).pair
  rw [show k + per + K = k + K + per by omega]
  exact hcyc _ (by omega)

/-- **Conditional schema (conditional on H-MU-FIN, H-TAIL-LADDER, H-C-PATHS, H-RELAX-FIN; and
on W&B05 Theorem 1's IL1, IL3): θ → 0 on the tail, from an admissible start.** `tail_lrun`, then
`IpmV021.WB_theorem1_from` applied from `K + 1` (the iterate after the first tail commit is
admissible, `filterRef_lands_admissible`; the filter still contains `F_0`). Needs only
`F_0 ⊆ F K` of the start filter (T1 (iii) of the merged run; in the code the filter contains the
θ_max entry at every reset). `hbdd` (IL1), `hlin`, `hslope` (IL3) on the tail. One μ-phase
(H-MU-FIN); exact reals (rule 7). -/
theorem tail_theorem1 {P : FilterParams} {η r : ℝ} (hη : 0 < η) (hr0 : 0 < r)
    (hαmax : ∀ x, 0 < αmax x) (hμfix : ∀ k, K ≤ k → μs k = μ)
    (hpath : ∀ k, K ≤ k → CodeLadder P η r (testLS (ipmMeas ceq g f B (μs k)) model dir αmax αz)
      αmax αz αmin dir (pts k) (F k) (F (k + 1)) (pre k))
    (hcommit : ∀ k, K ≤ k →
      pts (k + 1) = post κ (μs k) (μs k) (sminOf (μs k)) mv on dist (pre k))
    (hlast : ∀ k, K ≤ k → ¬ RelaxFires on (sminOf (μs k)) (pre k))
    (hF0 : P.F0 ⊆ F K) {M : ℝ} (hM : 0 < M) {s : Pt n m p q → ℝ}
    (hlin : ∀ x α, model x α = α * s x) (hbdd : ∃ L, ∀ k, K ≤ k → L ≤ phi f B μ (pts k))
    (hslope : ∀ k, K ≤ k → |s (pts k)| ≤ M) :
    Tendsto (fun k => theta ceq g (pts k)) atTop (𝓝 0) := by
  obtain ⟨L, hL⟩ := hbdd
  set D := ipmLS (ipmMeas ceq g f B μ) model dir αmax αz (post κ μ μ (sminOf μ) mv false dist)
  set tseq : ℕ → FSt (Pt n m p q) := fun i => ⟨pts (i + K), F (i + K)⟩ with htseq
  have hrun := tail_lrun (κ := κ) hαmax hμfix hpath hcommit hlast (fun _ _ _ => False)
  have hstep : ∀ i, FilterRef P η D (tseq i) (tseq (i + 1)) := fun i =>
    IpmV021.commit_none_ref P η D hr0 hαmax (hrun i)
  have hrun' : IsRun (FilterRef P η D) (fun i => tseq (i + 1)) := fun i => hstep (i + 1)
  have hF0' : P.F0 ⊆ (tseq (0 + 1)).s :=
    (show P.F0 ⊆ (tseq 0).s by simpa [htseq] using hF0).trans
      (IpmV021.filterRef_mono P η D (hstep 0))
  have hm0 := IpmV021.filterRef_lands_admissible P η D (hstep 0)
  have h := IpmV021.WB_theorem1_from P η D hη hM (s := s) hlin hrun' hF0' hm0
    ⟨L, fun i => hL _ (by omega)⟩ (fun i => hslope _ (by omega))
  have e : hSeq D (fun i => tseq (i + 1)) = fun i => theta ceq g (pts (i + (K + 1))) := by
    funext i
    show theta ceq g (pts (i + 1 + K)) = _
    rw [show i + 1 + K = i + (K + 1) by omega]
  rw [e] at h
  exact (tendsto_add_atTop_iff_nat (K + 1)).mp h

/-- **Conditional schema (conditional on H-MU-FIN, H-TAIL-LADDER, H-C-PATHS, H-RELAX-FIN; and on
`v021_theta_tendsto`'s hypotheses): θ → 0 on the tail, from `F_0`.** `tail_lrun`, then
`IpmV021.v021_theta_tendsto` applied to the shifted tail. Its `FilterInit` premise holds at `K`
only when the filter at `K` is exactly `F_0` (`h0`): in the code, when `K` is the iterate right
after a filter reset (a μ-event, A-3.2) with nothing added since. `tail_theorem1` is the general
form (`F_0 ⊆ F K`). One μ-phase (H-MU-FIN); exact reals (rule 7). -/
theorem tail_theta_tendsto {P : FilterParams} {η r : ℝ} (hη : 0 < η) (hr0 : 0 < r)
    (hαmax : ∀ x, 0 < αmax x) (hμfix : ∀ k, K ≤ k → μs k = μ)
    (hpath : ∀ k, K ≤ k → CodeLadder P η r (testLS (ipmMeas ceq g f B (μs k)) model dir αmax αz)
      αmax αz αmin dir (pts k) (F k) (F (k + 1)) (pre k))
    (hcommit : ∀ k, K ≤ k →
      pts (k + 1) = post κ (μs k) (μs k) (sminOf (μs k)) mv on dist (pre k))
    (hlast : ∀ k, K ≤ k → ¬ RelaxFires on (sminOf (μs k)) (pre k))
    (h0 : F K = P.F0 ∧ theta ceq g (pts K) < P.θmax) {M : ℝ} (hM : 0 < M)
    {s : Pt n m p q → ℝ} (hlin : ∀ x α, model x α = α * s x)
    (hbdd : ∃ L, ∀ k, K ≤ k → L ≤ phi f B μ (pts k)) (hslope : ∀ k, K ≤ k → |s (pts k)| ≤ M) :
    Tendsto (fun k => theta ceq g (pts k)) atTop (𝓝 0) := by
  obtain ⟨L, hL⟩ := hbdd
  have h := IpmV021.v021_theta_tendsto P η
    (ipmLS (ipmMeas ceq g f B μ) model dir αmax αz (post κ μ μ (sminOf μ) mv false dist)) hη hM
    (s := s) hlin hr0 hαmax (ExcOK := fun _ _ _ => False) (fun _ _ _ h => h.elim)
    (tail_lrun (κ := κ) hαmax hμfix hpath hcommit hlast (fun _ _ _ => False))
    (by show F (0 + K) = P.F0 ∧ theta ceq g (pts (0 + K)) < P.θmax; rw [Nat.zero_add]; exact h0)
    ⟨0, fun _ _ => rfl⟩ ⟨L, fun i => hL _ (by omega)⟩
    (fun i => hslope _ (by omega))
  exact (tendsto_add_atTop_iff_nat K).mp h

/-- The keep tests of the two gated relations transfer from the tested data to the clamp-only
`ipmLS` (proof-internal). -/
private theorem test_keep {μ κ smin mv : ℝ} {dist : Pt n m p q → Fin q → ℝ} {P : FilterParams}
    {η θmin : ℝ} (st : FSt (Pt n m p q)) (α : ℝ) :
    let Dt := testLS (ipmMeas ceq g f B μ) model dir αmax αz
    let D := ipmLS (ipmMeas ceq g f B μ) model dir αmax αz (post κ μ μ smin mv false dist)
    (A7Keep P η Dt st α (Dt.trial st.x α) ↔ A7Keep P η D st α (D.trial st.x α)) ∧
      (CaseIKeep P η Dt θmin st α (Dt.trial st.x α) ↔
        CaseIKeep P η D θmin st α (D.trial st.x α)) := by
  intro Dt D
  have h : trialM Dt st α = trialM D st α := test_trialM st α
  unfold A7Keep CaseIKeep
  rw [show Dt.meas (Dt.trial st.x α) = D.meas (D.trial st.x α) from h]
  exact ⟨Iff.rfl, Iff.rfl⟩

/-- `AccG` transfers (proof-internal). -/
private theorem test_accG {μ κ smin mv : ℝ} {dist : Pt n m p q → Fin q → ℝ} {P : FilterParams}
    {η θmin : ℝ} {S : SocRule (Pt n m p q)}
    (hev : ∀ P Q : Pt n m p q, P.x = Q.x → P.s = Q.s → P.r = Q.r → (S.ev P ↔ S.ev Q))
    (st : FSt (Pt n m p q)) (α : ℝ) :
    AccG P η (testLS (ipmMeas ceq g f B μ) model dir αmax αz) θmin S st α ↔
      AccG P η (ipmLS (ipmMeas ceq g f B μ) model dir αmax αz (post κ μ μ smin mv false dist))
        θmin S st α :=
  and_congr (test_ev hev st.x α)
    (test_reads (κ := κ) (μc := μ) (smin := smin) (mv := mv) (dist := dist)
      (P.gstrategy (some θmin) P.openRegion) st α).2.2

/-- The builder behind `tail_lrunA7` and `tail_lrunGated` (proof-internal): a keep predicate
given on both sides, transferring. -/
private theorem tail_lrunK {P : FilterParams} {η θmin r : ℝ} {S : SocRule (Pt n m p q)}
    (Kf : LSData (Pt n m p q) → FSt (Pt n m p q) → ℝ → Pt n m p q → Prop)
    (hKf : ∀ st α, Kf (testLS (ipmMeas ceq g f B μ) model dir αmax αz) st α
        ((testLS (ipmMeas ceq g f B μ) model dir αmax αz).trial st.x α) ↔
      Kf (ipmLS (ipmMeas ceq g f B μ) model dir αmax αz (post κ μ μ (sminOf μ) mv false dist))
        st α ((ipmLS (ipmMeas ceq g f B μ) model dir αmax αz
          (post κ μ μ (sminOf μ) mv false dist)).trial st.x α))
    (hev : ∀ P Q : Pt n m p q, P.x = Q.x → P.s = Q.s → P.r = Q.r → (S.ev P ↔ S.ev Q))
    (hαmax : ∀ x, 0 < αmax x) (hμfix : ∀ k, K ≤ k → μs k = μ)
    (hpath : ∀ k, K ≤ k → CodeLadderK P η θmin r S
      (testLS (ipmMeas ceq g f B (μs k)) model dir αmax αz)
      (Kf (testLS (ipmMeas ceq g f B (μs k)) model dir αmax αz))
      αmax αz αmin dir (pts k) (F k) (F (k + 1)) (pre k))
    (hcommit : ∀ k, K ≤ k →
      pts (k + 1) = post κ (μs k) (μs k) (sminOf (μs k)) mv on dist (pre k))
    (hlast : ∀ k, K ≤ k → ¬ RelaxFires on (sminOf (μs k)) (pre k))
    (ExcOK : Exc → FSt (Pt n m p q) → FSt (Pt n m p q) → Prop) :
    LRunK P η (ipmLS (ipmMeas ceq g f B μ) model dir αmax αz (post κ μ μ (sminOf μ) mv false dist))
      (Kf (ipmLS (ipmMeas ceq g f B μ) model dir αmax αz (post κ μ μ (sminOf μ) mv false dist)))
      θmin r αmax αmin S ExcOK (fun _ => none) (fun i => ⟨pts (i + K), F (i + K)⟩) := by
  intro i
  have hk : K ≤ i + K := Nat.le_add_left K i
  have hp := hpath _ hk
  have hc := hcommit _ hk
  have hl := hlast _ hk
  rw [hμfix _ hk] at hp hc hl
  obtain ⟨j, hmin, hfirst, hacc, hFK, hpre⟩ := hp
  have he := tail_commit_eq (ceq := ceq) (g := g) (f := f) (B := B) (model := model) hαmax hc hl
    hpre
  show CommitK P η _ _ θmin r αmax αmin S ExcOK none ⟨pts (i + K), F (i + K)⟩
    ⟨pts (i + 1 + K), F (i + 1 + K)⟩
  rw [show i + 1 + K = i + K + 1 by omega, he]
  have hfirst' : ∀ i' < j, ¬ AccG P η
      (ipmLS (ipmMeas ceq g f B μ) model dir αmax αz (post κ μ μ (sminOf μ) mv false dist)) θmin S
      ⟨pts (i + K), F (i + K)⟩ (αmax (pts (i + K)) * r ^ i') := fun i' hi' ha =>
    hfirst i' hi' ((test_accG (κ := κ) (smin := sminOf μ) (mv := mv) (dist := dist) hev _ _).mpr ha)
  have hacc' := (test_accG (κ := κ) (smin := sminOf μ) (mv := mv) (dist := dist) hev _ _).mp hacc
  rcases hFK with ⟨hkeep, hF⟩ | ⟨hkeep, hF⟩
  · rw [hF]
    exact CommitK.ladderKeep ⟨pts (i + K), F (i + K)⟩ j hmin hfirst' hacc'
      ((hKf ⟨pts (i + K), F (i + K)⟩ _).mp hkeep)
  · rw [hF]
    exact CommitK.ladderAug ⟨pts (i + K), F (i + K)⟩ j hmin hfirst' hacc'
      (fun h => hkeep ((hKf ⟨pts (i + K), F (i + K)⟩ _).mpr h))

/-- **Conditional schema (conditional on H-MU-FIN, H-TAIL-LADDER, H-C-PATHS and H-RELAX-FIN):
the tail is a run of the A-7 relation** (`IpmV021A7.CommitA7`, the code's default update).
As `tail_lrun`, with `hpath` the gated ladder row at the A-7 keep test, read on the tested data.
`hev`: the SOC rule's evaluability reads only `x`, `s`, `r` (the code evaluates `f`, `c` at `x`
and `log` of the stored slack). Every hypothesis is required from `K` on only. Exact reals
(rule 7). -/
theorem tail_lrunA7 {P : FilterParams} {η θmin r : ℝ} {S : SocRule (Pt n m p q)}
    (hev : ∀ P Q : Pt n m p q, P.x = Q.x → P.s = Q.s → P.r = Q.r → (S.ev P ↔ S.ev Q))
    (hαmax : ∀ x, 0 < αmax x) (hμfix : ∀ k, K ≤ k → μs k = μ)
    (hpath : ∀ k, K ≤ k → CodeLadderK P η θmin r S
      (testLS (ipmMeas ceq g f B (μs k)) model dir αmax αz)
      (A7Keep P η (testLS (ipmMeas ceq g f B (μs k)) model dir αmax αz))
      αmax αz αmin dir (pts k) (F k) (F (k + 1)) (pre k))
    (hcommit : ∀ k, K ≤ k →
      pts (k + 1) = post κ (μs k) (μs k) (sminOf (μs k)) mv on dist (pre k))
    (hlast : ∀ k, K ≤ k → ¬ RelaxFires on (sminOf (μs k)) (pre k))
    (ExcOK : Exc → FSt (Pt n m p q) → FSt (Pt n m p q) → Prop) :
    LRunA7 P η (ipmLS (ipmMeas ceq g f B μ) model dir αmax αz
      (post κ μ μ (sminOf μ) mv false dist)) θmin r αmax αmin S ExcOK (fun _ => none)
      (fun i => ⟨pts (i + K), F (i + K)⟩) := fun i =>
  commitA7_iff_commitK.mpr (tail_lrunK (fun D => A7Keep P η D)
    (fun st α => (test_keep (κ := κ) (smin := sminOf μ) (mv := mv) (dist := dist) (θmin := θmin)
      st α).1) hev hαmax hμfix hpath hcommit hlast ExcOK i)

/-- **Conditional schema (conditional on H-MU-FIN, H-TAIL-LADDER, H-C-PATHS and H-RELAX-FIN):
the tail is a run of the stricter relation** (`IpmV021Gated.CommitGated`, the update under
`ipm.filter_augment_above_theta_min`). As `tail_lrunA7`, with the Case-I keep test. Exact reals
(rule 7). -/
theorem tail_lrunGated {P : FilterParams} {η θmin r : ℝ} {S : SocRule (Pt n m p q)}
    (hev : ∀ P Q : Pt n m p q, P.x = Q.x → P.s = Q.s → P.r = Q.r → (S.ev P ↔ S.ev Q))
    (hαmax : ∀ x, 0 < αmax x) (hμfix : ∀ k, K ≤ k → μs k = μ)
    (hpath : ∀ k, K ≤ k → CodeLadderK P η θmin r S
      (testLS (ipmMeas ceq g f B (μs k)) model dir αmax αz)
      (CaseIKeep P η (testLS (ipmMeas ceq g f B (μs k)) model dir αmax αz) θmin)
      αmax αz αmin dir (pts k) (F k) (F (k + 1)) (pre k))
    (hcommit : ∀ k, K ≤ k →
      pts (k + 1) = post κ (μs k) (μs k) (sminOf (μs k)) mv on dist (pre k))
    (hlast : ∀ k, K ≤ k → ¬ RelaxFires on (sminOf (μs k)) (pre k))
    (ExcOK : Exc → FSt (Pt n m p q) → FSt (Pt n m p q) → Prop) :
    LRunGated P η (ipmLS (ipmMeas ceq g f B μ) model dir αmax αz
      (post κ μ μ (sminOf μ) mv false dist)) θmin r αmax αmin S ExcOK (fun _ => none)
      (fun i => ⟨pts (i + K), F (i + K)⟩) :=
  tail_lrunK (fun D => CaseIKeep P η D θmin)
    (fun st α => (test_keep (κ := κ) (smin := sminOf μ) (mv := mv) (dist := dist) (θmin := θmin)
      st α).2) hev hαmax hμfix hpath hcommit hlast ExcOK

/-- **Conditional schema (conditional on H-MU-FIN, H-TAIL-LADDER, H-C-PATHS, H-RELAX-FIN; and
on `v021A_no_cycle`'s `0 ≤ θ_min`, IL4): no cycling on the tail, A-7 rule.** `tail_lrunA7`,
then `IpmV021A7.v021A_no_cycle`. One μ-phase (H-MU-FIN); exact reals (rule 7). -/
theorem tail_no_cycle_A7 {P : FilterParams} {η θmin r : ℝ} {S : SocRule (Pt n m p q)}
    (hθmin : 0 ≤ θmin) (hη : 0 < η) (hr0 : 0 < r)
    (hev : ∀ P Q : Pt n m p q, P.x = Q.x → P.s = Q.s → P.r = Q.r → (S.ev P ↔ S.ev Q))
    (hαmax : ∀ x, 0 < αmax x) (hμfix : ∀ k, K ≤ k → μs k = μ)
    (hpath : ∀ k, K ≤ k → CodeLadderK P η θmin r S
      (testLS (ipmMeas ceq g f B (μs k)) model dir αmax αz)
      (A7Keep P η (testLS (ipmMeas ceq g f B (μs k)) model dir αmax αz))
      αmax αz αmin dir (pts k) (F k) (F (k + 1)) (pre k))
    (hcommit : ∀ k, K ≤ k →
      pts (k + 1) = post κ (μs k) (μs k) (sminOf (μs k)) mv on dist (pre k))
    (hlast : ∀ k, K ≤ k → ¬ RelaxFires on (sminOf (μs k)) (pre k))
    (hL4 : ∀ k, K ≤ k → theta ceq g (pts k) = 0 → ∀ α, 0 < α → model (pts k) α < 0) :
    ¬ ∃ K' per, 0 < per ∧ ∀ k ≥ K',
      (ipmMeas ceq g f B μ (pts (k + per))).pair = (ipmMeas ceq g f B μ (pts k)).pair := by
  rintro ⟨K', per, hper, hcyc⟩
  refine v021A_no_cycle hθmin hη hr0 hαmax
    (tail_lrunA7 (κ := κ) hev hαmax hμfix hpath hcommit hlast (fun _ _ _ => False))
    ⟨0, fun _ _ => rfl⟩ (fun k h0 α hα => hL4 (k + K) (Nat.le_add_left K k) h0 α hα)
    ⟨K', per, hper, fun k hk => ?_⟩
  show (ipmMeas ceq g f B μ (pts (k + per + K))).pair = (ipmMeas ceq g f B μ (pts (k + K))).pair
  rw [show k + per + K = k + K + per by omega]
  exact hcyc _ (by omega)

/-- **Conditional schema (conditional on H-MU-FIN, H-TAIL-LADDER, H-C-PATHS, H-RELAX-FIN; and
on `0 ≤ θ_min`, IL1, IL3): θ → 0 on the tail, A-7 rule, from an admissible start.**
`tail_lrunA7`; every tail commit is a point step (`commitA7_none_ptStep`), and
`SocCommit.ptRun_theta_tendsto` applies from `K + 1` (admissible after the first tail commit,
`ptStep_lands_admissible`; `F_0` kept, the filter only grows). Needs only `F_0 ⊆ F K`. One
μ-phase (H-MU-FIN); exact reals (rule 7). -/
theorem tail_theorem1_A7 {P : FilterParams} {η θmin r : ℝ} {S : SocRule (Pt n m p q)}
    (hθmin : 0 ≤ θmin) (hη : 0 < η) (hr0 : 0 < r)
    (hev : ∀ P Q : Pt n m p q, P.x = Q.x → P.s = Q.s → P.r = Q.r → (S.ev P ↔ S.ev Q))
    (hαmax : ∀ x, 0 < αmax x) (hμfix : ∀ k, K ≤ k → μs k = μ)
    (hpath : ∀ k, K ≤ k → CodeLadderK P η θmin r S
      (testLS (ipmMeas ceq g f B (μs k)) model dir αmax αz)
      (A7Keep P η (testLS (ipmMeas ceq g f B (μs k)) model dir αmax αz))
      αmax αz αmin dir (pts k) (F k) (F (k + 1)) (pre k))
    (hcommit : ∀ k, K ≤ k →
      pts (k + 1) = post κ (μs k) (μs k) (sminOf (μs k)) mv on dist (pre k))
    (hlast : ∀ k, K ≤ k → ¬ RelaxFires on (sminOf (μs k)) (pre k))
    (hF0 : P.F0 ⊆ F K) {M : ℝ} (hM : 0 < M) {s : Pt n m p q → ℝ}
    (hlin : ∀ x α, model x α = α * s x) (hbdd : ∃ L, ∀ k, K ≤ k → L ≤ phi f B μ (pts k))
    (hslope : ∀ k, K ≤ k → |s (pts k)| ≤ M) :
    Tendsto (fun k => theta ceq g (pts k)) atTop (𝓝 0) := by
  obtain ⟨L, hL⟩ := hbdd
  set D := ipmLS (ipmMeas ceq g f B μ) model dir αmax αz (post κ μ μ (sminOf μ) mv false dist)
  set tseq : ℕ → FSt (Pt n m p q) := fun i => ⟨pts (i + K), F (i + K)⟩ with htseq
  have hrun := tail_lrunA7 (κ := κ) hev hαmax hμfix hpath hcommit hlast (fun _ _ _ => False)
  have hstep : ∀ i, PtStep P η D αmax (tseq i) (tseq (i + 1)) := fun i =>
    commitA7_none_ptStep hθmin hr0 hαmax (hrun i)
  have hF1 : P.F0 ⊆ (tseq 1).s := by
    show P.F0 ⊆ F (1 + K)
    rw [show 1 + K = K + 1 by omega]
    exact hF0.trans (codeLadderK_mono (hpath K le_rfl))
  have h := ptRun_theta_tendsto P η D hη hM (s := s) hlin hαmax (K := 1)
    (fun k _ => hstep k) hF1 (ptStep_lands_admissible P η D (hstep 0))
    ⟨L, fun i => hL _ (by omega)⟩ (fun i => hslope _ (by omega))
  exact (tendsto_add_atTop_iff_nat K).mp h

/-- **Conditional schema (conditional on H-MU-FIN, H-TAIL-LADDER, H-C-PATHS, H-RELAX-FIN; and
on `v021A_theta_tendsto`'s hypotheses): θ → 0 on the tail, A-7 rule, from `F_0`.**
`tail_lrunA7`, then `IpmV021A7.v021A_theta_tendsto`. Its `FilterInit` premise (`h0`) holds at
`K` only right after a filter reset; `tail_theorem1_A7` is the general form. One μ-phase
(H-MU-FIN); exact reals (rule 7). -/
theorem tail_theta_tendsto_A7 {P : FilterParams} {η θmin r : ℝ} {S : SocRule (Pt n m p q)}
    (hθmin : 0 ≤ θmin) (hη : 0 < η) (hr0 : 0 < r)
    (hev : ∀ P Q : Pt n m p q, P.x = Q.x → P.s = Q.s → P.r = Q.r → (S.ev P ↔ S.ev Q))
    (hαmax : ∀ x, 0 < αmax x) (hμfix : ∀ k, K ≤ k → μs k = μ)
    (hpath : ∀ k, K ≤ k → CodeLadderK P η θmin r S
      (testLS (ipmMeas ceq g f B (μs k)) model dir αmax αz)
      (A7Keep P η (testLS (ipmMeas ceq g f B (μs k)) model dir αmax αz))
      αmax αz αmin dir (pts k) (F k) (F (k + 1)) (pre k))
    (hcommit : ∀ k, K ≤ k →
      pts (k + 1) = post κ (μs k) (μs k) (sminOf (μs k)) mv on dist (pre k))
    (hlast : ∀ k, K ≤ k → ¬ RelaxFires on (sminOf (μs k)) (pre k))
    (h0 : F K = P.F0 ∧ theta ceq g (pts K) < P.θmax) {M : ℝ} (hM : 0 < M)
    {s : Pt n m p q → ℝ} (hlin : ∀ x α, model x α = α * s x)
    (hbdd : ∃ L, ∀ k, K ≤ k → L ≤ phi f B μ (pts k)) (hslope : ∀ k, K ≤ k → |s (pts k)| ≤ M) :
    Tendsto (fun k => theta ceq g (pts k)) atTop (𝓝 0) := by
  obtain ⟨L, hL⟩ := hbdd
  have h := v021A_theta_tendsto (P := P) (η := η)
    (D := ipmLS (ipmMeas ceq g f B μ) model dir αmax αz (post κ μ μ (sminOf μ) mv false dist))
    hθmin hη hM (s := s) hlin hr0 hαmax (ExcOK := fun _ _ _ => False) (fun _ _ _ h => h.elim)
    (tail_lrunA7 (κ := κ) hev hαmax hμfix hpath hcommit hlast (fun _ _ _ => False))
    (by show F (0 + K) = P.F0 ∧ theta ceq g (pts (0 + K)) < P.θmax; rw [Nat.zero_add]; exact h0)
    ⟨0, fun _ _ => rfl⟩ ⟨L, fun i => hL _ (by omega)⟩ (fun i => hslope _ (by omega))
  exact (tendsto_add_atTop_iff_nat K).mp h

/-- **Conditional schema (conditional on H-MU-FIN, H-TAIL-LADDER, H-C-PATHS, H-RELAX-FIN; and
on `v021G_no_cycle`'s `0 ≤ θ_min`, IL4): no cycling on the tail, stricter rule.**
`tail_lrunGated`, then `IpmV021Gated.v021G_no_cycle`. One μ-phase (H-MU-FIN); exact reals
(rule 7). -/
theorem tail_no_cycle_gated {P : FilterParams} {η θmin r : ℝ} {S : SocRule (Pt n m p q)}
    (hθmin : 0 ≤ θmin) (hη : 0 < η) (hr0 : 0 < r)
    (hev : ∀ P Q : Pt n m p q, P.x = Q.x → P.s = Q.s → P.r = Q.r → (S.ev P ↔ S.ev Q))
    (hαmax : ∀ x, 0 < αmax x) (hμfix : ∀ k, K ≤ k → μs k = μ)
    (hpath : ∀ k, K ≤ k → CodeLadderK P η θmin r S
      (testLS (ipmMeas ceq g f B (μs k)) model dir αmax αz)
      (CaseIKeep P η (testLS (ipmMeas ceq g f B (μs k)) model dir αmax αz) θmin)
      αmax αz αmin dir (pts k) (F k) (F (k + 1)) (pre k))
    (hcommit : ∀ k, K ≤ k →
      pts (k + 1) = post κ (μs k) (μs k) (sminOf (μs k)) mv on dist (pre k))
    (hlast : ∀ k, K ≤ k → ¬ RelaxFires on (sminOf (μs k)) (pre k))
    (hL4 : ∀ k, K ≤ k → theta ceq g (pts k) = 0 → ∀ α, 0 < α → model (pts k) α < 0) :
    ¬ ∃ K' per, 0 < per ∧ ∀ k ≥ K',
      (ipmMeas ceq g f B μ (pts (k + per))).pair = (ipmMeas ceq g f B μ (pts k)).pair := by
  rintro ⟨K', per, hper, hcyc⟩
  refine v021G_no_cycle hθmin hη hr0 hαmax
    (tail_lrunGated (κ := κ) hev hαmax hμfix hpath hcommit hlast (fun _ _ _ => False))
    ⟨0, fun _ _ => rfl⟩ (fun k h0 α hα => hL4 (k + K) (Nat.le_add_left K k) h0 α hα)
    ⟨K', per, hper, fun k hk => ?_⟩
  show (ipmMeas ceq g f B μ (pts (k + per + K))).pair = (ipmMeas ceq g f B μ (pts (k + K))).pair
  rw [show k + per + K = k + K + per by omega]
  exact hcyc _ (by omega)

/-- **Conditional schema (conditional on H-MU-FIN, H-TAIL-LADDER, H-C-PATHS, H-RELAX-FIN; and
on `0 ≤ θ_min`, IL1, IL3): θ → 0 on the tail, stricter rule, from an admissible start.**
`tail_lrunGated`; every tail commit is a point step (`commitK_none_ptStep` at
`keepBetween_caseI`), and `SocCommit.ptRun_theta_tendsto` applies from `K + 1`. Needs only
`F_0 ⊆ F K`. One μ-phase (H-MU-FIN); exact reals (rule 7). -/
theorem tail_theorem1_gated {P : FilterParams} {η θmin r : ℝ} {S : SocRule (Pt n m p q)}
    (hθmin : 0 ≤ θmin) (hη : 0 < η) (hr0 : 0 < r)
    (hev : ∀ P Q : Pt n m p q, P.x = Q.x → P.s = Q.s → P.r = Q.r → (S.ev P ↔ S.ev Q))
    (hαmax : ∀ x, 0 < αmax x) (hμfix : ∀ k, K ≤ k → μs k = μ)
    (hpath : ∀ k, K ≤ k → CodeLadderK P η θmin r S
      (testLS (ipmMeas ceq g f B (μs k)) model dir αmax αz)
      (CaseIKeep P η (testLS (ipmMeas ceq g f B (μs k)) model dir αmax αz) θmin)
      αmax αz αmin dir (pts k) (F k) (F (k + 1)) (pre k))
    (hcommit : ∀ k, K ≤ k →
      pts (k + 1) = post κ (μs k) (μs k) (sminOf (μs k)) mv on dist (pre k))
    (hlast : ∀ k, K ≤ k → ¬ RelaxFires on (sminOf (μs k)) (pre k))
    (hF0 : P.F0 ⊆ F K) {M : ℝ} (hM : 0 < M) {s : Pt n m p q → ℝ}
    (hlin : ∀ x α, model x α = α * s x) (hbdd : ∃ L, ∀ k, K ≤ k → L ≤ phi f B μ (pts k))
    (hslope : ∀ k, K ≤ k → |s (pts k)| ≤ M) :
    Tendsto (fun k => theta ceq g (pts k)) atTop (𝓝 0) := by
  obtain ⟨L, hL⟩ := hbdd
  set D := ipmLS (ipmMeas ceq g f B μ) model dir αmax αz (post κ μ μ (sminOf μ) mv false dist)
  set tseq : ℕ → FSt (Pt n m p q) := fun i => ⟨pts (i + K), F (i + K)⟩ with htseq
  have hrun := tail_lrunGated (κ := κ) hev hαmax hμfix hpath hcommit hlast (fun _ _ _ => False)
  have hstep : ∀ i, PtStep P η D αmax (tseq i) (tseq (i + 1)) := fun i =>
    commitK_none_ptStep (keepBetween_caseI P η D θmin) hθmin hr0 hαmax (hrun i)
  have hF1 : P.F0 ⊆ (tseq 1).s := by
    show P.F0 ⊆ F (1 + K)
    rw [show 1 + K = K + 1 by omega]
    exact hF0.trans (codeLadderK_mono (hpath K le_rfl))
  have h := ptRun_theta_tendsto P η D hη hM (s := s) hlin hαmax (K := 1)
    (fun k _ => hstep k) hF1 (ptStep_lands_admissible P η D (hstep 0))
    ⟨L, fun i => hL _ (by omega)⟩ (fun i => hslope _ (by omega))
  exact (tendsto_add_atTop_iff_nat K).mp h

/-- **Conditional schema (conditional on H-MU-FIN, H-TAIL-LADDER, H-C-PATHS, H-RELAX-FIN; and
on `v021G_theta_tendsto`'s hypotheses): θ → 0 on the tail, stricter rule, from `F_0`.**
`tail_lrunGated`, then `IpmV021Gated.v021G_theta_tendsto`; `h0` holds at `K` only right after a
filter reset; `tail_theorem1_gated` is the general form. One μ-phase (H-MU-FIN); exact reals
(rule 7). -/
theorem tail_theta_tendsto_gated {P : FilterParams} {η θmin r : ℝ} {S : SocRule (Pt n m p q)}
    (hθmin : 0 ≤ θmin) (hη : 0 < η) (hr0 : 0 < r)
    (hev : ∀ P Q : Pt n m p q, P.x = Q.x → P.s = Q.s → P.r = Q.r → (S.ev P ↔ S.ev Q))
    (hαmax : ∀ x, 0 < αmax x) (hμfix : ∀ k, K ≤ k → μs k = μ)
    (hpath : ∀ k, K ≤ k → CodeLadderK P η θmin r S
      (testLS (ipmMeas ceq g f B (μs k)) model dir αmax αz)
      (CaseIKeep P η (testLS (ipmMeas ceq g f B (μs k)) model dir αmax αz) θmin)
      αmax αz αmin dir (pts k) (F k) (F (k + 1)) (pre k))
    (hcommit : ∀ k, K ≤ k →
      pts (k + 1) = post κ (μs k) (μs k) (sminOf (μs k)) mv on dist (pre k))
    (hlast : ∀ k, K ≤ k → ¬ RelaxFires on (sminOf (μs k)) (pre k))
    (h0 : F K = P.F0 ∧ theta ceq g (pts K) < P.θmax) {M : ℝ} (hM : 0 < M)
    {s : Pt n m p q → ℝ} (hlin : ∀ x α, model x α = α * s x)
    (hbdd : ∃ L, ∀ k, K ≤ k → L ≤ phi f B μ (pts k)) (hslope : ∀ k, K ≤ k → |s (pts k)| ≤ M) :
    Tendsto (fun k => theta ceq g (pts k)) atTop (𝓝 0) := by
  obtain ⟨L, hL⟩ := hbdd
  have h := v021G_theta_tendsto (P := P) (η := η)
    (D := ipmLS (ipmMeas ceq g f B μ) model dir αmax αz (post κ μ μ (sminOf μ) mv false dist))
    hθmin hη hM (s := s) hlin hr0 hαmax (ExcOK := fun _ _ _ => False) (fun _ _ _ h => h.elim)
    (tail_lrunGated (κ := κ) hev hαmax hμfix hpath hcommit hlast (fun _ _ _ => False))
    (by show F (0 + K) = P.F0 ∧ theta ceq g (pts (0 + K)) < P.θmax; rw [Nat.zero_add]; exact h0)
    ⟨0, fun _ _ => rfl⟩ ⟨L, fun i => hL _ (by omega)⟩ (fun i => hslope _ (by omega))
  exact (tendsto_add_atTop_iff_nat K).mp h

end TailRuns

/-! ## Consistency witness (PROCESS rules 5-6) -/

/-!
**The witness `conformWitness`** (`n = m = 1`, `p = p' = q = 0`; the statements note's rule-6
plan). `g(x) = x − 1`, `f(x) = x²`, `B = 0`, `μ = 1`, `κ = 10`, `μc = 1`, `smin = 1`,
`mv = 1/4`; `P = ⟨x = 0, s = 2, lam = 1, r = 0⟩`, direction `dx = 1`, `ds = −2`, `dlam = −1`,
`αmax = αz = alpha = 1/2`. Tested: `x = 1/4`, `s = 3/2`, `lam = 3/4`; stepped: `lam = 1/2` (the
multipliers DIFFER); the clamp keeps `lam = 1/2`; no relax; `commit_conform_eq` holds with both
measures equal (`cw_eq`). A second instance with `ds = −6` drives `s` to `1/2 < smin`: relax
fires, `s' = 3/4`, θ is equal and φ falls by `log(3/2)` (`cw_strict`, the strict branch). A
run (`cwRun`) starts from `P` with the `ds = −6` ladder commit, then stays (each commit `post`
of the current point): relaxations fire at commits 0 and 1 (`s = 1/2 → 3/4 → 1`), and none from
commit 2 on, so `tail_clamp_only`'s hypotheses hold with `K = 2` and the unbounded `RelaxFin`
from the phase start `0` with `K = 2` (`cw_run`). Class: RULE-LEVEL consistency witness.

**NOT exercised:** the nested elastic blocks; `p ≥ 1`, `q ≥ 1` (no equality multiplier, no bound
multiplier: `post_z_mem` is vacuous here, DEGENERATE in `z`); the SOC instance; a clamp that
binds; `relax_stales_filter`'s scenario at the shipped constants (a separate RULE-LEVEL
countermodel); a nested return (`restore_conform`); the run's commits from 1 on are stays
(alpha = 0 reading of a non-step, DEGENERATE in the direction).
-/

section Witness

open Filter Topology

/-- `g(x) = x − 1`. -/
noncomputable def cwG : (Fin 1 → ℝ) → Fin 1 → ℝ := fun x _ => x 0 - 1
/-- No equality constraint. -/
def cwCeq : (Fin 1 → ℝ) → Fin 0 → ℝ := fun _ j => j.elim0
/-- `f(x) = x²`. -/
noncomputable def cwF : (Fin 1 → ℝ) → ℝ := fun x => x 0 ^ 2
/-- No bound distances (`q = 0`). -/
def cwDist : Pt 1 1 0 0 → Fin 0 → ℝ := fun _ k => k.elim0
/-- The start point. -/
noncomputable def cwP : Pt 1 1 0 0 :=
  ⟨fun _ => 0, fun _ => 2, fun j => j.elim0, fun _ => 1, fun k => k.elim0, fun _ => 0⟩
/-- The direction, with slack step `ds`. -/
noncomputable def cwDir (ds : ℝ) : Dir 1 1 0 0 :=
  ⟨fun _ => 1, fun _ => ds, fun j => j.elim0, fun _ => -1, fun k => k.elim0⟩
/-- The witness's `post`. -/
noncomputable def cwPost : Pt 1 1 0 0 → Pt 1 1 0 0 := post 10 1 1 1 (1 / 4) true cwDist

theorem cw_eq :
    Positivity.PosV (tested (1 / 2) (1 / 2) (1 / 2) cwP (cwDir (-2))).s ∧
    (∀ i, (1 : ℝ) ≤ (stepped (1 / 2) (1 / 2) (1 / 2) cwP (cwDir (-2))).s i) ∧
    (stepped (1 / 2) (1 / 2) (1 / 2) cwP (cwDir (-2))).lam 0 = 1 / 2 ∧
    (tested (1 / 2) (1 / 2) (1 / 2) cwP (cwDir (-2))).lam 0 = 3 / 4 ∧
    (cwPost (stepped (1 / 2) (1 / 2) (1 / 2) cwP (cwDir (-2)))).lam 0 = 1 / 2 ∧
    theta cwCeq cwG (cwPost (stepped (1 / 2) (1 / 2) (1 / 2) cwP (cwDir (-2)))) =
        theta cwCeq cwG (tested (1 / 2) (1 / 2) (1 / 2) cwP (cwDir (-2))) ∧
    phi cwF (fun _ => 0) 1 (cwPost (stepped (1 / 2) (1 / 2) (1 / 2) cwP (cwDir (-2)))) =
        phi cwF (fun _ => 0) 1 (tested (1 / 2) (1 / 2) (1 / 2) cwP (cwDir (-2))) := by
  have hno : ∀ i, (1 : ℝ) ≤ (stepped (1 / 2) (1 / 2) (1 / 2) cwP (cwDir (-2))).s i := by
    intro i; simp [stepped, cwP, cwDir]; norm_num
  have hc := commit_conform_eq (κ := 10) (μc := 1) (μ := 1) (mv := 1 / 4) (on := true)
    (dist := cwDist) (ceq := cwCeq) (g := cwG) (f := cwF) (B := fun _ => 0) (Or.inr hno)
  refine ⟨?_, hno, ?_, ?_, ?_, hc.1, hc.2⟩
  · intro i; simp [tested, cwP, cwDir]; norm_num
  · simp [stepped, cwP, cwDir]; norm_num
  · simp [tested, cwP, cwDir]; norm_num
  · rw [cwPost, (post_fields 10 1 1 1 (1 / 4) true cwDist _).2.1]
    simp [stepped, cwP, cwDir, Positivity.kSigmaClamp]
    norm_num

theorem cw_strict :
    Positivity.PosV (tested (1 / 2) (1 / 2) (1 / 2) cwP (cwDir (-6))).s ∧
    RelaxFires true 1 (stepped (1 / 2) (1 / 2) (1 / 2) cwP (cwDir (-6))) ∧
    (cwPost (stepped (1 / 2) (1 / 2) (1 / 2) cwP (cwDir (-6)))).s 0 = 3 / 4 ∧
    theta cwCeq cwG (cwPost (stepped (1 / 2) (1 / 2) (1 / 2) cwP (cwDir (-6)))) =
        theta cwCeq cwG (tested (1 / 2) (1 / 2) (1 / 2) cwP (cwDir (-6))) ∧
    phi cwF (fun _ => 0) 1 (cwPost (stepped (1 / 2) (1 / 2) (1 / 2) cwP (cwDir (-6)))) <
        phi cwF (fun _ => 0) 1 (tested (1 / 2) (1 / 2) (1 / 2) cwP (cwDir (-6))) := by
  have hpos : Positivity.PosV (tested (1 / 2) (1 / 2) (1 / 2) cwP (cwDir (-6))).s := by
    intro i; simp [tested, cwP, cwDir]; norm_num
  have hc := commit_conform (κ := 10) (μc := 1) (μ := 1) (smin := 1) (mv := 1 / 4) (on := true)
    (dist := cwDist) (ceq := cwCeq) (g := cwG) (f := cwF) (B := fun _ => 0) (by norm_num) hpos
    (by norm_num)
  have hs : (cwPost (stepped (1 / 2) (1 / 2) (1 / 2) cwP (cwDir (-6)))).s 0 = 3 / 4 := by
    rw [cwPost, (post_fields 10 1 1 1 (1 / 4) true cwDist _).2.2.2.1]
    simp [stepped, cwP, cwDir, Positivity.kSigmaClamp, Positivity.relaxSlack]
    norm_num
  refine ⟨hpos, ⟨rfl, 0, ?_⟩, hs, hc.2.1, ?_⟩
  · simp [stepped, cwP, cwDir]; norm_num
  · have hx := (post_fields 10 1 1 1 (1 / 4) true cwDist
      (stepped (1 / 2) (1 / 2) (1 / 2) cwP (cwDir (-6)))).1
    unfold phi
    rw [show (post 10 1 1 1 (1 / 4) true cwDist
      (stepped (1 / 2) (1 / 2) (1 / 2) cwP (cwDir (-6)))) =
        cwPost (stepped (1 / 2) (1 / 2) (1 / 2) cwP (cwDir (-6))) from rfl] at hx
    rw [hx]
    simp only [Finset.univ_unique, Finset.sum_singleton, Fin.default_eq_zero, hs]
    have ht : (tested (1 / 2) (1 / 2) (1 / 2) cwP (cwDir (-6))).s 0 = 1 / 2 := by
      simp [tested, cwP, cwDir]; norm_num
    have : Real.log (1 / 2) < Real.log (3 / 4) := Real.log_lt_log (by norm_num) (by norm_num)
    rw [ht]
    show cwF (stepped (1 / 2) (1 / 2) (1 / 2) cwP (cwDir (-6))).x - 1 * Real.log (3 / 4) + 0 <
      cwF (tested (1 / 2) (1 / 2) (1 / 2) cwP (cwDir (-6))).x - 1 * Real.log (1 / 2) + 0
    have hxe : (stepped (1 / 2) (1 / 2) (1 / 2) cwP (cwDir (-6))).x =
      (tested (1 / 2) (1 / 2) (1 / 2) cwP (cwDir (-6))).x := rfl
    rw [hxe]
    linarith

/-- The pre-`post` vector of the witness run's commit `k`: the `ds = −6` ladder step at `k = 0`,
then the current point (a stay). -/
noncomputable def cwPre (pts : ℕ → Pt 1 1 0 0) : ℕ → Pt 1 1 0 0
  | 0 => stepped (1 / 2) (1 / 2) (1 / 2) cwP (cwDir (-6))
  | k + 1 => pts (k + 1)

/-- The witness run: `cwRun 0 = P`, `cwRun (k+1) = post (pre k)`. -/
noncomputable def cwRun : ℕ → Pt 1 1 0 0
  | 0 => cwP
  | 1 => cwPost (stepped (1 / 2) (1 / 2) (1 / 2) cwP (cwDir (-6)))
  | k + 2 => cwPost (cwRun (k + 1))

theorem cwRun_commit (k : ℕ) : cwRun (k + 1) = cwPost (cwPre cwRun k) := by
  cases k with
  | zero => rfl
  | succ k => rfl

theorem cwRun_pre_r (k : ℕ) : (cwPre cwRun k).r = (cwRun k).r := by
  cases k with
  | zero => rfl
  | succ k => rfl

private theorem cw_lam1 : (cwRun 1).lam 0 = 1 / 2 := by
  show (cwPost (stepped (1 / 2) (1 / 2) (1 / 2) cwP (cwDir (-6)))).lam 0 = 1 / 2
  rw [cwPost, (post_fields 10 1 1 1 (1 / 4) true cwDist _).2.1]
  simp [stepped, cwP, cwDir, Positivity.kSigmaClamp]
  norm_num

private theorem cw_s1 : (cwRun 1).s 0 = 3 / 4 := (cw_strict).2.2.1

private theorem cw_s2 : (cwRun 2).s 0 = 1 := by
  show (cwPost (cwRun 1)).s 0 = 1
  rw [cwPost, (post_fields 10 1 1 1 (1 / 4) true cwDist _).2.2.2.1]
  simp only [ite_true]
  rw [cw_s1, cw_lam1]
  simp [Positivity.kSigmaClamp, Positivity.relaxSlack]
  norm_num

private theorem cw_s_tail (k : ℕ) : (cwRun (k + 2)).s 0 = 1 := by
  induction k with
  | zero => exact cw_s2
  | succ k ih =>
    show (cwPost (cwRun (k + 2))).s 0 = 1
    have hno : ∀ i, (1 : ℝ) ≤ (cwRun (k + 2)).s i := by
      intro i; rw [Fin.fin_one_eq_zero i, ih]
    rw [cwPost, (post_xsr_of_no_relax (κ := 10) (μc := 1) (μ := 1) (mv := 1 / 4) (on := true)
      (dist := cwDist) (Or.inr hno)).2.1, ih]

/-- **The witness run.** Every hypothesis of `tail_clamp_only` holds with `K = 2`; relaxations
do fire at commits 0 and 1 (so the hypothesis is not vacuous on this run); and the unbounded
`RelaxFin` holds from the phase start `0`, with `K = 2`. -/
theorem cw_run :
    (∀ k, cwRun (k + 1) = post 10 1 1 1 (1 / 4) true cwDist (cwPre cwRun k)) ∧
    (∀ k, (cwPre cwRun k).r = (cwRun k).r) ∧
    RelaxFires true 1 (cwPre cwRun 0) ∧ RelaxFires true 1 (cwPre cwRun 1) ∧
    (∀ k, 2 ≤ k → ¬ RelaxFires true 1 (cwPre cwRun k)) ∧
    RelaxFin (fun k => RelaxFires true 1 (cwPre cwRun k)) 0 := by
  have htail : ∀ k, 2 ≤ k → ¬ RelaxFires true 1 (cwPre cwRun k) := by
    intro k hk
    obtain ⟨j, rfl⟩ : ∃ j, k = j + 2 := ⟨k - 2, by omega⟩
    rintro ⟨-, i, hi⟩
    rw [show cwPre cwRun (j + 2) = cwRun (j + 2) from rfl, Fin.fin_one_eq_zero i,
      cw_s_tail j] at hi
    exact lt_irrefl _ hi
  refine ⟨cwRun_commit, cwRun_pre_r, (cw_strict).2.1, ⟨rfl, 0, ?_⟩, htail, ⟨2, ?_⟩⟩
  · show (cwRun 1).s 0 < 1; rw [cw_s1]; norm_num
  · intro k _ hr
    by_contra hc
    exact htail k (by omega) hr

/-! ### The tail witness (rule 6 for the tail schemas; 2026-12-17)

**The witness `tailWitness`** (`n = m = 1`, `p = p' = q = 0`; `cwG`, `cwF`, `B = 0`, `κ = 10`,
`mv = 1/4`, `s_min(μ) = min(1, μ)`, `on = true`; filter constants `γ_θ = γ_φ = 1/2`, `δ = 1`,
`s_θ = 2`, `s_φ = 1`, `θ_max = 10`; `η = r = 1/2`, `θ_min = 1`). The run starts at `cwP`
(commit 0 is unconstrained: no tail hypothesis reads it), then stays at the feasible stationary
point `twP = ⟨x = 0, s = 1, lam = 1, r = 0⟩` (θ = 0, φ_μ = 0 at `μ = 1`), the direction zero,
`α^max = α^z = 1`, the model 0. From `K = 1` on, every commit is an h-type ladder accept at the
first rung (`j = 0`): the trial is admissible, (19) fails (`m = 0`), (8a) holds (`θ = 0`); the
filter is augmented by the open region of `(0, 0)`; no relaxation fires (`s = 1 = s_min`); the
clamp keeps `lam = 1` (inside `[1/10, 10]`). Every new hypothesis of the tail schemas holds:
`hμfix`, `hpath` for the plain, A-7 and stricter rows, `hcommit`, `hlast`, `hev`, `hF0`, and
`h0` at `K = 1` (the filter there is `F_0`); `tail_lrunA7` and `tail_lrunGated` give their runs,
and every hypothesis of `tail_theorem1` holds, so it applies (`θ → 0`, trivially here). Class:
RULE-LEVEL consistency witness.

**DEGENERATE in the direction** (zero step: a stationary feasible point; every tail commit is the
first rung, h-type). **NOT exercised:** an f-type accept, a rejected rung (`j > 0`), the `α_min`
test, an A-7 keep, a nonzero step, a clamp that binds, `p ≥ 1` or `q ≥ 1`; IL4 (`hL4`) FAILS here
(the model is 0 at a feasible point), so `tail_no_cycle*` are not instantiated by this witness,
consistently: the constant run IS periodic. `tailWitnessExp` below instantiates them.
-/

/-- The filter constants of the tail witness. -/
noncomputable def twFP : FilterParams where
  γθ := 1 / 2
  γφ := 1 / 2
  δ := 1
  sθ := 2
  sφ := 1
  θmax := 10
  hγθ0 := by norm_num
  hγθ1 := by norm_num
  hγφ0 := by norm_num
  hγφ1 := by norm_num
  hδ := by norm_num
  hsθ := by norm_num
  hsφ := by norm_num

/-- The stationary point. -/
noncomputable def twP : Pt 1 1 0 0 :=
  ⟨fun _ => 0, fun _ => 1, fun j => j.elim0, fun _ => 1, fun k => k.elim0, fun _ => 0⟩
/-- The zero direction. -/
noncomputable def twDir : Pt 1 1 0 0 → Dir 1 1 0 0 :=
  fun _ => ⟨fun _ => 0, fun _ => 0, fun j => j.elim0, fun _ => 0, fun k => k.elim0⟩
/-- The witness run: `cwP`, then `twP`. -/
noncomputable def twRun : ℕ → Pt 1 1 0 0
  | 0 => cwP
  | _ + 1 => twP
/-- The pre-`post` vectors: the first-rung step from the current point. -/
noncomputable def twPre (k : ℕ) : Pt 1 1 0 0 :=
  stepped 1 1 ((1 / 2 : ℝ) ^ 0) (twRun k) (twDir (twRun k))
/-- The measure pair at `twP`. -/
noncomputable def twM : Meas := ipmMeas cwCeq cwG cwF (fun _ => 0) 1 twP
/-- The filters: `F_0` up to commit 1, then `F_0` and the open region of `twP`. -/
noncomputable def twF (k : ℕ) : Set (ℝ × ℝ) :=
  if k ≤ 1 then twFP.F0 else twFP.F0 ∪ twFP.openRegion twM
/-- The SOC rule's evaluability: every point evaluable (the tail tests no SOC). -/
noncomputable def twS : SocRule (Pt 1 1 0 0) := ⟨0, 1, fun x _ => x, fun _ => True⟩
/-- The tested data at `μ`. -/
noncomputable def twDt (μ : ℝ) : LSData (Pt 1 1 0 0) :=
  testLS (ipmMeas cwCeq cwG cwF (fun _ => 0) μ) (fun _ _ => 0) twDir (fun _ => 1) (fun _ => 1)

private theorem tw_theta : theta cwCeq cwG twP = 0 := by
  simp [theta, cwG, twP]

private theorem tw_phi : phi cwF (fun _ => 0) 1 twP = 0 := by
  simp [phi, cwF, twP]

private theorem twM_eq : twM = ⟨0, 0, le_rfl⟩ := by
  unfold twM ipmMeas
  congr 1
  · exact tw_theta
  · exact tw_phi

private theorem tw_tested (k : ℕ) (hk : 1 ≤ k) (α : ℝ) :
    (twDt 1).meas ((twDt 1).trial (twRun k) α) = twM := by
  obtain ⟨j, rfl⟩ : ∃ j, k = j + 1 := ⟨k - 1, by omega⟩
  have he : tested 1 1 (α / 1) twP (twDir twP) = twP := by
    unfold tested twDir
    congr 1 <;> funext i <;> first | exact i.elim0 | simp [twP]
  show ipmMeas cwCeq cwG cwF (fun _ => 0) 1
    (tested 1 1 (α / 1) twP (twDir twP)) = ipmMeas cwCeq cwG cwF (fun _ => 0) 1 twP
  rw [he]

private theorem tw_cur (k : ℕ) (hk : 1 ≤ k) : (twDt 1).meas (twRun k) = twM := by
  obtain ⟨j, rfl⟩ : ∃ j, k = j + 1 := ⟨k - 1, by omega⟩
  rfl

private theorem tw_F_sub (k : ℕ) : twF k ⊆ twFP.F0 ∪ twFP.openRegion twM := by
  unfold twF
  split_ifs
  · exact Set.subset_union_left
  · exact subset_rfl

private theorem tw_notin (k : ℕ) : twM.pair ∉ twF k := by
  intro h
  rcases tw_F_sub k h with h | h
  · rw [twM_eq] at h
    change (10 : ℝ) ≤ 0 at h
    norm_num at h
  · rw [twM_eq] at h
    obtain ⟨h1, -⟩ := h
    change (1 - 1 / 2 : ℝ) * 0 < 0 at h1
    norm_num at h1

private theorem tw_F_succ (k : ℕ) (hk : 1 ≤ k) :
    twF (k + 1) = twF k ∪ twFP.openRegion ((twDt 1).meas (twRun k)) := by
  rw [tw_cur k hk]
  have h1 : ¬ (k + 1 ≤ 1) := by omega
  unfold twF
  simp only [h1, ↓reduceIte]
  split_ifs
  · rfl
  · rw [Set.union_assoc, Set.union_self]

private theorem tw_noswitch (st : FSt (Pt 1 1 0 0)) (α : ℝ) :
    ¬ twFP.switching ((twDt 1).meas st.x) ((twDt 1).model st.x α) α :=
  fun h => lt_irrefl _ h.1

private theorem tw_hstep (σ : Strategy (Set (ℝ × ℝ))) (hσm : σ.member = fun F m => m.pair ∉ F)
    (hσs : ∀ cur m α, σ.switching cur m α → twFP.switching cur m α)
    (hσp : σ.hProgress = fun _ cur t => twFP.suffRed cur t) (k : ℕ) (hk : 1 ≤ k) (α : ℝ) :
    HStep σ (twDt 1) ⟨twRun k, twF k⟩ α := by
  refine ⟨?_, fun h => tw_noswitch ⟨twRun k, twF k⟩ α (hσs _ _ _ h), ?_⟩
  · rw [hσm]
    show ((twDt 1).meas ((twDt 1).trial (twRun k) α)).pair ∉ twF k
    rw [tw_tested k hk]; exact tw_notin k
  · rw [hσp]
    show twFP.suffRed ((twDt 1).meas (twRun k)) ((twDt 1).meas ((twDt 1).trial (twRun k) α))
    rw [tw_tested k hk, tw_cur k hk, twM_eq]
    left; norm_num

private theorem tw_pre_s (k : ℕ) (hk : 1 ≤ k) : (twPre k).s = fun _ => 1 := by
  obtain ⟨j, rfl⟩ : ∃ j, k = j + 1 := ⟨k - 1, by omega⟩
  funext i; simp [twPre, stepped, twRun, twDir, twP]

private theorem tw_commit (k : ℕ) (hk : 1 ≤ k) :
    twRun (k + 1) = post 10 1 1 (min 1 1) (1 / 4) true cwDist (twPre k) := by
  obtain ⟨j, rfl⟩ : ∃ j, k = j + 1 := ⟨k - 1, by omega⟩
  have hno : ¬ RelaxFires true (min 1 1) (twPre (j + 1)) := by
    rintro ⟨-, i, hi⟩
    rw [tw_pre_s _ hk] at hi
    norm_num at hi
  rw [post_eq_clamp_of_no_relax hno]
  show twP = clampOp 10 1 cwDist (twPre (j + 1))
  simp only [twPre, twRun, clampOp, stepped, twDir, twP, Positivity.kSigmaClamp]
  congr 1 <;> funext i <;> first | exact i.elim0 | norm_num

/-- **The tail witness.** Every new hypothesis of the tail schemas holds from `K = 1` on, the
three runs exist, and `tail_theorem1` applies with all its hypotheses. -/
theorem tailWitness :
    (∀ k, 1 ≤ k → (fun _ => (1 : ℝ)) k = 1) ∧
    (∀ k, 1 ≤ k → CodeLadder twFP (1 / 2) (1 / 2) (twDt 1) (fun _ => 1) (fun _ => 1)
      (fun _ => 0) twDir (twRun k) (twF k) (twF (k + 1)) (twPre k)) ∧
    (∀ k, 1 ≤ k → CodeLadderK twFP (1 / 2) 1 (1 / 2) twS (twDt 1)
      (IpmV021.A7.A7Keep twFP (1 / 2) (twDt 1)) (fun _ => 1) (fun _ => 1) (fun _ => 0) twDir
      (twRun k) (twF k) (twF (k + 1)) (twPre k)) ∧
    (∀ k, 1 ≤ k → CodeLadderK twFP (1 / 2) 1 (1 / 2) twS (twDt 1)
      (IpmV021.Gated.CaseIKeep twFP (1 / 2) (twDt 1) 1) (fun _ => 1) (fun _ => 1) (fun _ => 0)
      twDir (twRun k) (twF k) (twF (k + 1)) (twPre k)) ∧
    (∀ k, 1 ≤ k → twRun (k + 1) = post 10 1 1 (min 1 1) (1 / 4) true cwDist (twPre k)) ∧
    (∀ k, 1 ≤ k → ¬ RelaxFires true (min 1 1) (twPre k)) ∧
    (∀ P Q : Pt 1 1 0 0, P.x = Q.x → P.s = Q.s → P.r = Q.r → (twS.ev P ↔ twS.ev Q)) ∧
    twFP.F0 ⊆ twF 1 ∧ (twF 1 = twFP.F0 ∧ theta cwCeq cwG (twRun 1) < twFP.θmax) ∧
    IpmV021.A7.LRunA7 twFP (1 / 2) (ipmLS (ipmMeas cwCeq cwG cwF (fun _ => 0) 1)
      (fun _ _ => 0) twDir (fun _ => 1) (fun _ => 1) (post 10 1 1 (min 1 1) (1 / 4) false cwDist))
      1 (1 / 2) (fun _ => 1) (fun _ => 0) twS (fun _ _ _ => False) (fun _ => none)
      (fun i => ⟨twRun (i + 1), twF (i + 1)⟩) ∧
    IpmV021.Gated.LRunGated twFP (1 / 2) (ipmLS (ipmMeas cwCeq cwG cwF (fun _ => 0) 1)
      (fun _ _ => 0) twDir (fun _ => 1) (fun _ => 1) (post 10 1 1 (min 1 1) (1 / 4) false cwDist))
      1 (1 / 2) (fun _ => 1) (fun _ => 0) twS (fun _ _ _ => False) (fun _ => none)
      (fun i => ⟨twRun (i + 1), twF (i + 1)⟩) ∧
    Tendsto (fun k => theta cwCeq cwG (twRun k)) atTop (𝓝 0) := by
  have hpre : ∀ k, twPre k = stepped ((fun _ => (1 : ℝ)) (twRun k)) ((fun _ => (1 : ℝ)) (twRun k))
      ((1 / 2 : ℝ) ^ 0) (twRun k) (twDir (twRun k)) := fun _ => rfl
  have hacc : ∀ θmin : ℝ, ∀ k, 1 ≤ k → IpmV021.A7.AccG twFP (1 / 2) (twDt 1) θmin twS
      ⟨twRun k, twF k⟩ (1 * (1 / 2 : ℝ) ^ 0) := fun θmin k hk =>
    ⟨trivial, Or.inr (tw_hstep (twFP.gstrategy (some θmin) twFP.openRegion) rfl
      (fun _ _ _ h => h.2) rfl k hk _)⟩
  have hlad : ∀ k, 1 ≤ k → CodeLadder twFP (1 / 2) (1 / 2) (twDt 1) (fun _ => 1) (fun _ => 1)
      (fun _ => 0) twDir (twRun k) (twF k) (twF (k + 1)) (twPre k) := fun k hk =>
    ⟨0, Or.inl rfl, fun _ h => absurd h (Nat.not_lt_zero _),
      Or.inr ⟨tw_hstep (twFP.strategy twFP.openRegion) rfl (fun _ _ _ h => h) rfl k hk _,
        tw_F_succ k hk⟩, hpre k⟩
  have hladA : ∀ k, 1 ≤ k → CodeLadderK twFP (1 / 2) 1 (1 / 2) twS (twDt 1)
      (IpmV021.A7.A7Keep twFP (1 / 2) (twDt 1)) (fun _ => 1) (fun _ => 1) (fun _ => 0) twDir
      (twRun k) (twF k) (twF (k + 1)) (twPre k) := fun k hk =>
    ⟨0, Or.inl rfl, fun _ h => absurd h (Nat.not_lt_zero _), hacc 1 k hk,
      Or.inr ⟨fun h => tw_noswitch ⟨twRun k, twF k⟩ _ h.1, tw_F_succ k hk⟩, hpre k⟩
  have hladG : ∀ k, 1 ≤ k → CodeLadderK twFP (1 / 2) 1 (1 / 2) twS (twDt 1)
      (IpmV021.Gated.CaseIKeep twFP (1 / 2) (twDt 1) 1) (fun _ => 1) (fun _ => 1) (fun _ => 0)
      twDir (twRun k) (twF k) (twF (k + 1)) (twPre k) := fun k hk =>
    ⟨0, Or.inl rfl, fun _ h => absurd h (Nat.not_lt_zero _), hacc 1 k hk,
      Or.inr ⟨fun h => tw_noswitch ⟨twRun k, twF k⟩ _ h.1.2, tw_F_succ k hk⟩, hpre k⟩
  have hlast : ∀ k, 1 ≤ k → ¬ RelaxFires true (min 1 1) (twPre k) := by
    rintro k hk ⟨-, i, hi⟩
    rw [tw_pre_s k hk] at hi
    norm_num at hi
  have hev : ∀ P Q : Pt 1 1 0 0, P.x = Q.x → P.s = Q.s → P.r = Q.r → (twS.ev P ↔ twS.ev Q) :=
    fun _ _ _ _ _ => Iff.rfl
  have hμ : ∀ k, 1 ≤ k → (fun _ => (1 : ℝ)) k = 1 := fun _ _ => rfl
  have hF1 : twF 1 = twFP.F0 := by simp [twF]
  refine ⟨hμ, hlad, hladA, hladG, tw_commit, hlast, hev, hF1.symm.le, ⟨hF1, ?_⟩,
    tail_lrunA7 (μs := fun _ => 1) (κ := 10) (mv := 1 / 4) (sminOf := fun μ => min 1 μ)
      (on := true) (dist := cwDist) hev (fun _ => one_pos) hμ hladA tw_commit hlast _,
    tail_lrunGated (μs := fun _ => 1) (κ := 10) (mv := 1 / 4) (sminOf := fun μ => min 1 μ)
      (on := true) (dist := cwDist) hev (fun _ => one_pos) hμ hladG tw_commit hlast _, ?_⟩
  · show theta cwCeq cwG twP < 10
    rw [tw_theta]; norm_num
  · refine tail_theorem1 (μs := fun _ => 1) (κ := 10) (mv := 1 / 4)
      (sminOf := fun μ => min 1 μ) (on := true) (dist := cwDist) (by norm_num) (by norm_num)
      (fun _ => one_pos) hμ hlad tw_commit hlast hF1.symm.le one_pos (s := fun _ => 0)
      (fun _ _ => by simp) ⟨0, fun k hk => ?_⟩ (fun _ _ => by simp)
    obtain ⟨j, rfl⟩ : ∃ j, k = j + 1 := ⟨k - 1, by omega⟩
    show (0 : ℝ) ≤ phi cwF (fun _ => 0) 1 twP
    rw [tw_phi]

/-! ### The non-degenerate tail witness (rules 5-6 for the tail schemas; added 2026-12-17)

**The witness `tailWitnessExp`** (`n = 1`, `m = p = p' = q = 0`: no slack row, so no relaxation
can fire; `cwCeq` serves as both `ceq` and `g`). `f(x) = e^{−x}`, `B = 0`, `μ = 1` (with `m = 0`
there is no barrier term, so φ_μ = f), `κ = 10`, `mv = 1/4`, `s_min(μ) = min(1, μ)`,
`on = true`; the filter constants `twFP` (`γ_θ = γ_φ = 1/2`, `δ = 1`, `s_θ = 2`, `s_φ = 1`,
`θ_max = 10`); `η = r = 1/2`, `θ_min = 1`, `α_min = 0`. The direction is the constant `dx = 1`,
`α^max = α^z = 1`, and the model is linear, `α·s(x)` with slope `s(x) = f'(x)·dx = −e^{−x}`.
The run is `x_k = k` from `K = 0`, with the filter `F_0` throughout. At every iterate rung 0
(`α = 1`) is accepted f-type: the trial is admissible (θ = 0 < θ_max), (19) holds
(`m = −e^{−k} < 0` and `δ θ^{s_θ} = 0`), and (20) holds, `e^{−(k+1)} ≤ (1 − η) e^{−k}`, since
`e^{−1} ≤ 1/2`. The A-7 and Case-I keep tests hold (θ = 0 ≤ θ_min), so the filter is kept on all
three rows. The pairs `(0, e^{−k})` are pairwise distinct; IL4 holds (`m < 0` at θ = 0); φ_μ ≥ 0
(IL1, `L = 0`); `|s| ≤ 1` (IL3, `M = 1`). All nine tail schemas are instantiated
(`tailWitnessExp`): `tail_no_cycle`, `tail_theta_tendsto`, `tail_theorem1` and their `_A7`,
`_gated` forms. Class: RULE-LEVEL consistency witness. REVIEWED 2026-12-17.

**Non-degenerate in:** the step (nonzero), the f-type branch, the A-7 and Case-I keep tests,
IL4 (so the no-cycling schemas apply, to a run that is genuinely not periodic), a nonzero slope in
IL3, and a strictly decreasing φ_μ.

**NOT exercised:** an h-type accept and a filter augmentation (the filter stays `F_0`;
`tailWitness` has the h-type branch, degenerately); a rejected rung (`j > 0`) and the `α_min`
test; a relaxation (none can fire with `m = 0`); a nonzero θ (θ ≡ 0, so the six `θ → 0`
conclusions hold trivially on this run, and the θ_min gate is always open); the SOC (`pmax = 0`)
and an evaluability rejection (every point is evaluable, so `AccG` never rejects for it);
multipliers (`m = p = q = 0`: the clamp acts on empty blocks and the undamped key has nothing to
move); the barrier term (φ_μ = f); a commit before the tail (`K = 0`); exception commits. The
iterates are unbounded (`x_k → ∞`, φ_μ → 0 with no minimiser), which the schemas permit: none of
them assumes compactness.
-/

/-- `f(x) = e^{−x}`. -/
noncomputable def txF : (Fin 1 → ℝ) → ℝ := fun x => Real.exp (-(x 0))
/-- No bound distances (`q = 0`). -/
def txDist : Pt 1 0 0 0 → Fin 0 → ℝ := fun _ k => k.elim0
/-- The point with primal `t` (every other block empty). -/
def txPt (t : ℝ) : Pt 1 0 0 0 :=
  ⟨fun _ => t, fun i => i.elim0, fun j => j.elim0, fun i => i.elim0, fun k => k.elim0,
   fun i => i.elim0⟩
/-- The constant direction `dx = 1`. -/
def txDir : Pt 1 0 0 0 → Dir 1 0 0 0 :=
  fun _ => ⟨fun _ => 1, fun i => i.elim0, fun j => j.elim0, fun i => i.elim0, fun k => k.elim0⟩
/-- The slope `s(x) = f'(x)·dx = −e^{−x}`. -/
noncomputable def txSlope : Pt 1 0 0 0 → ℝ := fun P => -Real.exp (-(P.x 0))
/-- The linear model `α·s(x)`. -/
noncomputable def txModel : Pt 1 0 0 0 → ℝ → ℝ := fun P α => α * txSlope P
/-- The witness run: `x_k = k`. -/
def txRun (k : ℕ) : Pt 1 0 0 0 := txPt k
/-- The pre-`post` vectors: the first-rung step from the current point. -/
noncomputable def txPre (k : ℕ) : Pt 1 0 0 0 :=
  stepped 1 1 ((1 / 2 : ℝ) ^ 0) (txRun k) (txDir (txRun k))
/-- The SOC rule's evaluability: every point evaluable (the tail tests no SOC). -/
def txS : SocRule (Pt 1 0 0 0) := ⟨0, 1, fun x _ => x, fun _ => True⟩
/-- The tested data at `μ`. -/
noncomputable def txDt (μ : ℝ) : LSData (Pt 1 0 0 0) :=
  testLS (ipmMeas cwCeq cwCeq txF (fun _ => 0) μ) txModel txDir (fun _ => 1) (fun _ => 1)

private theorem tx_ext {P Q : Pt 1 0 0 0} (h : P.x = Q.x) : P = Q := by
  obtain ⟨_, s, y, l, z, r⟩ := P
  obtain ⟨_, s', y', l', z', r'⟩ := Q
  simp only at h
  subst h
  congr <;> funext i <;> exact i.elim0

private theorem tx_theta (P : Pt 1 0 0 0) : theta cwCeq cwCeq P = 0 := by
  simp [theta]

private theorem tx_phi (P : Pt 1 0 0 0) : phi txF (fun _ => 0) 1 P = Real.exp (-(P.x 0)) := by
  simp [phi, txF]

private theorem tx_trial_x (P : Pt 1 0 0 0) (α : ℝ) :
    ((txDt 1).trial P α).x 0 = P.x 0 + α := by
  simp [txDt, testLS, tested, txDir]

private theorem tx_switching (cur : Meas) (h0 : cur.θ = 0) {m α : ℝ} (hm : m < 0) :
    twFP.switching cur m α := by
  refine ⟨hm, ?_⟩
  show (1 : ℝ) * cur.θ ^ (2 : ℝ) < (-m) ^ (1 : ℝ) * α ^ (1 - 1 : ℝ)
  rw [h0, Real.zero_rpow two_ne_zero, Real.rpow_one, sub_self, Real.rpow_zero]
  linarith

private theorem tx_model_neg (P : Pt 1 0 0 0) {α : ℝ} (hα : 0 < α) : txModel P α < 0 :=
  mul_neg_of_pos_of_neg hα (neg_neg_of_pos (Real.exp_pos _))

private theorem tx_member (k : ℕ) (α : ℝ) :
    ((txDt 1).meas ((txDt 1).trial (txRun k) α)).pair ∉ twFP.F0 := by
  intro h
  change (10 : ℝ) ≤ theta cwCeq cwCeq _ at h
  rw [tx_theta] at h
  norm_num at h

/-- Armijo at the first rung: `e^{−(k+1)} ≤ e^{−k} − η e^{−k}` with `η = 1/2`. -/
private theorem tx_armijo (k : ℕ) :
    armijo (1 / 2) ((txDt 1).meas (txRun k)) ((txDt 1).meas ((txDt 1).trial (txRun k)
      ((fun _ => (1 : ℝ)) (txRun k) * (1 / 2 : ℝ) ^ 0)))
      ((txDt 1).model (txRun k) ((fun _ => (1 : ℝ)) (txRun k) * (1 / 2 : ℝ) ^ 0)) := by
  show phi txF (fun _ => 0) 1 ((txDt 1).trial (txRun k) (1 * (1 / 2 : ℝ) ^ 0)) ≤
    phi txF (fun _ => 0) 1 (txRun k) + 1 / 2 * txModel (txRun k) (1 * (1 / 2 : ℝ) ^ 0)
  rw [tx_phi, tx_phi, tx_trial_x]
  simp only [txModel, txSlope, txRun, txPt, pow_zero, mul_one]
  have h1 : Real.exp (-((k : ℝ) + 1)) = Real.exp (-(k : ℝ)) * Real.exp (-1) := by
    rw [← Real.exp_add]; ring_nf
  have h2 : Real.exp (-1) * Real.exp 1 = 1 := by rw [← Real.exp_add]; norm_num
  have h3 : (1 : ℝ) + 1 ≤ Real.exp 1 := Real.add_one_le_exp 1
  have h4 := Real.exp_pos (-1)
  have h5 := Real.exp_pos (-(k : ℝ))
  have h6 : Real.exp (-1) ≤ 1 / 2 := by nlinarith
  rw [h1]
  nlinarith

private theorem tx_commit (k : ℕ) :
    txRun (k + 1) = post 10 1 1 (min 1 1) (1 / 4) true txDist (txPre k) := by
  apply tx_ext
  rw [post_x]
  funext i
  simp [txPre, stepped, txRun, txPt, txDir]

private theorem tx_noRelax (k : ℕ) : ¬ RelaxFires true (min 1 1) (txPre k) := by
  rintro ⟨-, i, -⟩
  exact i.elim0

private theorem tx_fstep (σ : Strategy (Set (ℝ × ℝ))) (hσm : σ.member = fun F m => m.pair ∉ F)
    (hσs : ∀ cur m α, cur.θ = 0 → m < 0 → σ.switching cur m α) (k : ℕ) :
    FStep σ (1 / 2) (txDt 1) ⟨txRun k, twFP.F0⟩
      ((fun _ => (1 : ℝ)) (txRun k) * (1 / 2 : ℝ) ^ 0) := by
  refine ⟨?_, hσs _ _ _ (tx_theta _) (tx_model_neg _ (by norm_num)), tx_armijo k⟩
  rw [hσm]
  exact tx_member k _

private theorem tx_gsw (θmin : ℝ) (hθ : 0 ≤ θmin) :
    ∀ cur m α, cur.θ = 0 → m < 0 → (twFP.gstrategy (some θmin) twFP.openRegion).switching cur m α :=
  fun cur _ _ h0 hm => ⟨show cur.θ ≤ θmin by rw [h0]; exact hθ, tx_switching cur h0 hm⟩

/-- **The non-degenerate tail witness: the hypotheses.** Every hypothesis of the nine schemas
applied in `tailWitnessExp`, as each states it, at the witness data from `K = 0`: `hpath` for the
plain, A-7 and stricter rows (each an f-type accept at rung 0 with the filter kept), `hcommit`,
`hlast`, `hev`, `hL4`, `hlin`, `hbdd` (`L = 0`), `hslope` (`M = 1`), and `h0` (whose first part
also gives `hF0`). added and REVIEWED 2026-12-17. -/
theorem tailWitnessExp_hyps :
    (∀ k, 0 ≤ k → CodeLadder twFP (1 / 2) (1 / 2) (txDt 1) (fun _ => 1) (fun _ => 1)
      (fun _ => 0) txDir (txRun k) twFP.F0 twFP.F0 (txPre k)) ∧
    (∀ k, 0 ≤ k → CodeLadderK twFP (1 / 2) 1 (1 / 2) txS (txDt 1)
      (IpmV021.A7.A7Keep twFP (1 / 2) (txDt 1)) (fun _ => 1) (fun _ => 1) (fun _ => 0) txDir
      (txRun k) twFP.F0 twFP.F0 (txPre k)) ∧
    (∀ k, 0 ≤ k → CodeLadderK twFP (1 / 2) 1 (1 / 2) txS (txDt 1)
      (IpmV021.Gated.CaseIKeep twFP (1 / 2) (txDt 1) 1) (fun _ => 1) (fun _ => 1) (fun _ => 0)
      txDir (txRun k) twFP.F0 twFP.F0 (txPre k)) ∧
    (∀ k, 0 ≤ k → txRun (k + 1) = post 10 1 1 (min 1 1) (1 / 4) true txDist (txPre k)) ∧
    (∀ k, 0 ≤ k → ¬ RelaxFires true (min 1 1) (txPre k)) ∧
    (∀ P Q : Pt 1 0 0 0, P.x = Q.x → P.s = Q.s → P.r = Q.r → (txS.ev P ↔ txS.ev Q)) ∧
    (∀ k, 0 ≤ k → theta cwCeq cwCeq (txRun k) = 0 → ∀ α, 0 < α → txModel (txRun k) α < 0) ∧
    (∀ x α, txModel x α = α * txSlope x) ∧
    (∃ L, ∀ k, 0 ≤ k → L ≤ phi txF (fun _ => 0) 1 (txRun k)) ∧
    (∀ k, 0 ≤ k → |txSlope (txRun k)| ≤ 1) ∧
    ((fun _ => twFP.F0) 0 = twFP.F0 ∧ theta cwCeq cwCeq (txRun 0) < twFP.θmax) := by
  have hpre : ∀ k, txPre k = stepped ((fun _ => (1 : ℝ)) (txRun k)) ((fun _ => (1 : ℝ)) (txRun k))
      ((1 / 2 : ℝ) ^ 0) (txRun k) (txDir (txRun k)) := fun _ => rfl
  refine ⟨fun k _ => ⟨0, Or.inl rfl, fun _ h => absurd h (Nat.not_lt_zero _),
      Or.inl ⟨tx_fstep _ rfl (fun cur _ _ h0 hm => tx_switching cur h0 hm) k, rfl⟩, hpre k⟩,
    fun k _ => ⟨0, Or.inl rfl, fun _ h => absurd h (Nat.not_lt_zero _),
      ⟨trivial, Or.inl (tx_fstep _ rfl (tx_gsw 1 (by norm_num)) k)⟩,
      Or.inl ⟨⟨tx_switching _ (tx_theta _) (tx_model_neg _ (by norm_num)), tx_armijo k⟩, rfl⟩,
      hpre k⟩,
    fun k _ => ⟨0, Or.inl rfl, fun _ h => absurd h (Nat.not_lt_zero _),
      ⟨trivial, Or.inl (tx_fstep _ rfl (tx_gsw 1 (by norm_num)) k)⟩,
      Or.inl ⟨⟨tx_gsw 1 (by norm_num) _ _ _ (tx_theta _) (tx_model_neg _ (by norm_num)),
        tx_armijo k⟩, rfl⟩, hpre k⟩,
    fun k _ => tx_commit k, fun k _ => tx_noRelax k, fun _ _ _ _ _ => Iff.rfl,
    fun k _ _ _ hα => tx_model_neg _ hα, fun _ _ => rfl,
    ⟨0, fun k _ => by rw [tx_phi]; exact (Real.exp_pos _).le⟩,
    fun k _ => ?_, ⟨rfl, ?_⟩⟩
  · simp only [txSlope, txRun, txPt, abs_neg, abs_of_pos (Real.exp_pos _)]
    exact Real.exp_le_one_iff.mpr (neg_nonpos.mpr (Nat.cast_nonneg k))
  · rw [tx_theta]; show (0 : ℝ) < 10; norm_num

/-- **The non-degenerate tail witness: what makes it non-degenerate.** The step is nonzero
(`x_{k+1} = x_k + 1`), the measure pairs `(0, e^{−k})` are pairwise distinct (so the run is not
eventually periodic), rung 0 is an f-type accept of the plain rule, and both keep tests (A-7 and
Case I) hold on the accepted trial. added and REVIEWED 2026-12-17. -/
theorem tailWitnessExp_nondeg :
    (∀ k, (txRun (k + 1)).x 0 = (txRun k).x 0 + 1) ∧
    (∀ k l, (ipmMeas cwCeq cwCeq txF (fun _ => 0) 1 (txRun k)).pair =
      (ipmMeas cwCeq cwCeq txF (fun _ => 0) 1 (txRun l)).pair → k = l) ∧
    (∀ k, FStep (twFP.strategy twFP.openRegion) (1 / 2) (txDt 1) ⟨txRun k, twFP.F0⟩ 1) ∧
    (∀ k, IpmV021.A7.A7Keep twFP (1 / 2) (txDt 1) ⟨txRun k, twFP.F0⟩ 1
      ((txDt 1).trial (txRun k) 1)) ∧
    (∀ k, IpmV021.Gated.CaseIKeep twFP (1 / 2) (txDt 1) 1 ⟨txRun k, twFP.F0⟩ 1
      ((txDt 1).trial (txRun k) 1)) := by
  refine ⟨fun k => by simp [txRun, txPt], fun k l h => ?_, fun k => ?_, fun k => ?_, fun k => ?_⟩
  · have h2 := congrArg Prod.snd h
    change phi txF (fun _ => 0) 1 (txRun k) = phi txF (fun _ => 0) 1 (txRun l) at h2
    rw [tx_phi, tx_phi] at h2
    have h3 := Real.exp_injective h2
    simp only [txRun, txPt, neg_inj, Nat.cast_inj] at h3
    exact h3
  · have h := tx_fstep (twFP.strategy twFP.openRegion) rfl
      (fun cur _ _ h0 hm => tx_switching cur h0 hm) k
    rwa [show (fun _ => (1 : ℝ)) (txRun k) * (1 / 2 : ℝ) ^ 0 = 1 by norm_num] at h
  · have h := tx_armijo k
    rw [show (fun _ => (1 : ℝ)) (txRun k) * (1 / 2 : ℝ) ^ 0 = 1 by norm_num] at h
    exact ⟨tx_switching _ (tx_theta _) (tx_model_neg _ one_pos), h⟩
  · have h := tx_armijo k
    rw [show (fun _ => (1 : ℝ)) (txRun k) * (1 / 2 : ℝ) ^ 0 = 1 by norm_num] at h
    exact ⟨tx_gsw 1 (by norm_num) _ _ _ (tx_theta _) (tx_model_neg _ one_pos), h⟩

/-- **The non-degenerate tail witness: the nine schemas instantiated.** The conjuncts are the
conclusions of, in order, `tail_no_cycle`, `tail_no_cycle_A7`, `tail_no_cycle_gated`,
`tail_theta_tendsto`, `tail_theta_tendsto_A7`, `tail_theta_tendsto_gated`, `tail_theorem1`,
`tail_theorem1_A7` and `tail_theorem1_gated`, each proved by applying that schema to
`tailWitnessExp_hyps` (the runs `tail_lrun`, `tail_lrunA7`, `tail_lrunGated` are built inside
them). The three no-cycling conclusions are identical statements, as are the six `θ → 0` ones;
what differs is the schema, and so the relation, each is obtained through. RULE-LEVEL consistency
witness (rule 5); added and REVIEWED 2026-12-17. -/
theorem tailWitnessExp :
    (¬ ∃ K' per, 0 < per ∧ ∀ k ≥ K', (ipmMeas cwCeq cwCeq txF (fun _ => 0) 1
      (txRun (k + per))).pair = (ipmMeas cwCeq cwCeq txF (fun _ => 0) 1 (txRun k)).pair) ∧
    (¬ ∃ K' per, 0 < per ∧ ∀ k ≥ K', (ipmMeas cwCeq cwCeq txF (fun _ => 0) 1
      (txRun (k + per))).pair = (ipmMeas cwCeq cwCeq txF (fun _ => 0) 1 (txRun k)).pair) ∧
    (¬ ∃ K' per, 0 < per ∧ ∀ k ≥ K', (ipmMeas cwCeq cwCeq txF (fun _ => 0) 1
      (txRun (k + per))).pair = (ipmMeas cwCeq cwCeq txF (fun _ => 0) 1 (txRun k)).pair) ∧
    Tendsto (fun k => theta cwCeq cwCeq (txRun k)) atTop (𝓝 0) ∧
    Tendsto (fun k => theta cwCeq cwCeq (txRun k)) atTop (𝓝 0) ∧
    Tendsto (fun k => theta cwCeq cwCeq (txRun k)) atTop (𝓝 0) ∧
    Tendsto (fun k => theta cwCeq cwCeq (txRun k)) atTop (𝓝 0) ∧
    Tendsto (fun k => theta cwCeq cwCeq (txRun k)) atTop (𝓝 0) ∧
    Tendsto (fun k => theta cwCeq cwCeq (txRun k)) atTop (𝓝 0) := by
  obtain ⟨hlad, hladA, hladG, hcommit, hlast, hev, hL4, hlin, hbdd, hslope, h0⟩ :=
    tailWitnessExp_hyps
  have hμ : ∀ k, 0 ≤ k → (fun _ => (1 : ℝ)) k = 1 := fun _ _ => rfl
  have hη : (0 : ℝ) < 1 / 2 := by norm_num
  have hθmin : (0 : ℝ) ≤ 1 := zero_le_one
  have hαmax : ∀ x : Pt 1 0 0 0, (0 : ℝ) < (fun _ => (1 : ℝ)) x := fun _ => one_pos
  have hF0 : twFP.F0 ⊆ (fun _ => twFP.F0) 0 := subset_rfl
  refine ⟨?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_⟩
  · exact tail_no_cycle (κ := 10) (mv := 1 / 4) (sminOf := fun μ => min 1 μ) (on := true)
      (dist := txDist) (μs := fun _ => 1) (F := fun _ => twFP.F0) (K := 0) hη hη hαmax hμ hlad
      hcommit hlast hL4
  · exact tail_no_cycle_A7 (κ := 10) (mv := 1 / 4) (sminOf := fun μ => min 1 μ) (on := true)
      (dist := txDist) (μs := fun _ => 1) (F := fun _ => twFP.F0) (K := 0) hθmin hη hη hev hαmax
      hμ hladA hcommit hlast hL4
  · exact tail_no_cycle_gated (κ := 10) (mv := 1 / 4) (sminOf := fun μ => min 1 μ) (on := true)
      (dist := txDist) (μs := fun _ => 1) (F := fun _ => twFP.F0) (K := 0) hθmin hη hη hev hαmax
      hμ hladG hcommit hlast hL4
  · exact tail_theta_tendsto (κ := 10) (mv := 1 / 4) (sminOf := fun μ => min 1 μ) (on := true)
      (dist := txDist) (μs := fun _ => 1) (F := fun _ => twFP.F0) (K := 0) hη hη hαmax hμ hlad
      hcommit hlast h0 one_pos hlin hbdd hslope
  · exact tail_theta_tendsto_A7 (κ := 10) (mv := 1 / 4) (sminOf := fun μ => min 1 μ) (on := true)
      (dist := txDist) (μs := fun _ => 1) (F := fun _ => twFP.F0) (K := 0) hθmin hη hη hev hαmax
      hμ hladA hcommit hlast h0 one_pos hlin hbdd hslope
  · exact tail_theta_tendsto_gated (κ := 10) (mv := 1 / 4) (sminOf := fun μ => min 1 μ)
      (on := true) (dist := txDist) (μs := fun _ => 1) (F := fun _ => twFP.F0) (K := 0) hθmin hη
      hη hev hαmax hμ hladG hcommit hlast h0 one_pos hlin hbdd hslope
  · exact tail_theorem1 (κ := 10) (mv := 1 / 4) (sminOf := fun μ => min 1 μ) (on := true)
      (dist := txDist) (μs := fun _ => 1) (F := fun _ => twFP.F0) (K := 0) hη hη hαmax hμ hlad
      hcommit hlast hF0 one_pos hlin hbdd hslope
  · exact tail_theorem1_A7 (κ := 10) (mv := 1 / 4) (sminOf := fun μ => min 1 μ) (on := true)
      (dist := txDist) (μs := fun _ => 1) (F := fun _ => twFP.F0) (K := 0) hθmin hη hη hev hαmax
      hμ hladA hcommit hlast hF0 one_pos hlin hbdd hslope
  · exact tail_theorem1_gated (κ := 10) (mv := 1 / 4) (sminOf := fun μ => min 1 μ) (on := true)
      (dist := txDist) (μs := fun _ => 1) (F := fun _ => twFP.F0) (K := 0) hθmin hη hη hev hαmax
      hμ hladG hcommit hlast hF0 one_pos hlin hbdd hslope

end Witness

end Conform

end IpmDriverV021

end GlobalizationProofs
