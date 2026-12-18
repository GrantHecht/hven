import GlobalizationProofs.IpmV021Soc
import GlobalizationProofs.IpmV021Positivity

/-!
# IPM driver for v0.2.1, (c): the committed point is `post` of the tested point

**Status: PROVED; UNREVIEWED.** Statements (c) of `notes/ipm-driver-v021-statements.md`, approved
2026-12-17 as drafted; `relax_stales_filter` stays a PROVED countermodel (decided 2026-12-17),
labelled RULE-LEVEL. Code anchors are pinned at `d1b883faf`; the file abbreviations (IS, IG, BM,
…) are the statements note's. Kind (A) where a definition transcribes a code expression (each one
names its anchor), kind (B) otherwise: theorems about the transcription, not claims that a solver
run does anything.

**What is modelled.** An iterate `Pt` carries the primal `x`, the slacks `s`, the equality
multipliers `y`, the slack multipliers `lam`, the bound multipliers `z`, and the relaxation vector
`r` (problem data that the measures read, moved only by the tiny-slack relaxation). The code's
TESTED vector `XSL2` (IG:823) is `tested`; the vector `XSL += alpha*DXSL` before the
post-processing (IS:6370-6381) is `stepped`; the post-processing is `post = relaxOp ∘ clampOp`:
the κ_Σ clamps of `apply_bound_dual_step` (IS:6419-6422; WB06 (16)), then `relax_tiny_slacks`
under `ipm.slack_reset_rule = 2` (IS:6449-6458; BM:100-117; WB06 §3.5). The measures the filter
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
  rung (accepted or rejected), exactly the measures the code's test read; so the merged T1,
  no-cycle and A-7 statements, which read the data only through `LSData`, apply verbatim to the
  stretch through the clamp-only `ipmLS`. *Tail after the last relaxation* (`RelaxFin`,
  `relaxFin_hlast`, `tail_clamp_only`, `tail_ladder_is_trial`, and their `_of_relaxFin` forms):
  the conditional schemas
  (`v021_no_cycle`, `v021_theta_tendsto`, `v021S_*`, the A-7 and gated forms) apply to that tail
  through `WB_theorem1_from`'s admissible-start form.

**Conditional schemas** (PROCESS rule 3). `tail_clamp_only` and `tail_ladder_is_trial` are
CONDITIONAL on the [EMPIRICAL] hypothesis H-RELAX-FIN (finitely many relaxations in each barrier
phase), which the code does NOT enforce (no counter, no cap). **`RelaxFin` is in its
UNBOUNDED form** (amended 2026-12-17: the bounded form was vacuous): `RelaxFin relaxAt a`
says that from the phase start `a` on, only finitely many commits relax. On any window `[a, b)`
with `b : ℕ` the bounded form held trivially with `K = b`, so its only content was on the final,
unbounded phase, which is what the amended form states. `relaxFin_hlast` derives from it the tail
form `hlast : ∀ k ≥ K, ¬ relaxAt k` ("`K` is after the last relaxation"), which
`tail_clamp_only` and `tail_ladder_is_trial` take as before; `tail_clamp_only_of_relaxFin` and
`tail_ladder_is_trial_of_relaxFin` take `RelaxFin` itself. Every schema that applies to the tail
stays conditional on this hypothesis too, in addition to its own.

**The (b) definitions.** The three definitions this module's statements read (`PosV`,
`kSigmaClamp`, `relaxSlack`) are owned by the (b) module `IpmV021Positivity`, namespace
`IpmDriverV021.Positivity`; the approved statements' `Positivity.*` names resolve to them
unchanged. (They were placeholders in a `Conform.Positivity` sub-namespace until (b) landed,
verbatim the same definitions.)

**Disclosed exceptions (no conformance claimed).** The soft step (finding F1: the κ_Σ clamp
after R-3 moves the tested multipliers; `NamedExc.soft` stays free; finding F4 is a defect at
`d1b883faf`); the commits from a RESTORED point (finding F3, widened 2026-12-17): the non-finite
rollback (IS:3939-3943, snapshot IS:6346), the watchdog revert (IG:1993-2000) and the watchdog
cancel (IG:2018-2020) restore `XSL` and `z` from a snapshot (the watchdog's taken at
IG:1958-1960) but not `slack_relaxation_` (`r`), a defect at `d1b883faf` on all three paths (the
rollback fixed at <sha pending>; the watchdog fix in progress, <sha pending>); the model is of the
FIXED code, in which each of them restores `r` and so ENDS a stretch (`stretch_clamp_only`); the
watchdog relaxed step (`NamedExc.relax`, untested by design); the tiny step (untested by design,
WB06 §3.9; `tiny_conform` identifies its point only).

**Covered settings, hypotheses not proved here.** The default search, plus `watchdog` on (its
relaxed step, revert and cancel are the disclosed exceptions above),
`restoration_mode` `kOff`, and `ipm.slack_multiplier_clamp` / `ipm.undamped_bound_multiplier_step`
off (multiplier blocks only). NOT covered: `ipm.line_search_alpha_min` off and the classic merit
path. [EMPIRICAL] H-C-PATHS: the statements note's C4 table is every path to the commit, and C1
is every read of the measures (a contract row, checked by grep at `d1b883faf`).

**Rule 7 gaps (exact reals throughout).** IFP-3: the trial's and the commit's
`x + fl(alpha·DXSL)` are the same expression, but under `-ffast-math` contraction their bits are
not guaranteed equal in Release (IG:823 / IS:6370). The model's `α·d` is the code's
`fl(alpha·fl(α^max·d))`. Relax's θ identity holds in ℝ only: in IEEE, `r += target − S` then
`g + S − r` round differently. φ's `log` is `std::log`. The filter test's margins are FP
(IFP-12). These gaps apply to every theorem below that is read against the code.
-/

namespace GlobalizationProofs

namespace IpmDriverV021

namespace Conform

open IpmV021 IpmV021.LSTerm

/-- The relaxation leaves a slack at or above `smin` unchanged (BM:100-117). -/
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

/-- The code's vector BEFORE `post` (IS:6370-6381): `lam`, `z` undamped at `αz` when
`alpha > 0`. Exact reals (rule 7; IFP-3). -/
noncomputable def stepped (αmax αz alpha : ℝ) (P : Pt n m p q) (d : Dir n m p q) : Pt n m p q :=
  ⟨P.x + (alpha * αmax) • d.dx, P.s + (alpha * αmax) • d.ds, P.y + (alpha * αmax) • d.dy,
   P.lam + (if 0 < alpha then αz else 0) • d.dlam, P.z + (if 0 < alpha then αz else 0) • d.dz,
   P.r⟩

/-- The κ_Σ clamps (IS:6419-6422, IS:720-724; WB06 (16)): `lam` against the slack `s` of the
point, `z` against the bound distances `dist` at the point (the new `x`). Exact reals (rule 7). -/
noncomputable def clampOp (κ μc : ℝ) (dist : Pt n m p q → Fin q → ℝ) (P : Pt n m p q) :
    Pt n m p q :=
  { P with lam := fun i => Positivity.kSigmaClamp κ μc (P.s i) (P.lam i),
           z := fun k => Positivity.kSigmaClamp κ μc (dist P k) (P.z k) }

/-- The tiny-slack relaxation (IS:6449-6458; BM:100-117; WB06 §3.5), when `on`: each slack is
raised by `relaxSlack` and the relaxation vector moves by the same amount (BM:112-113). Exact
reals (rule 7). -/
noncomputable def relaxOp (on : Bool) (μ smin mv : ℝ) (P : Pt n m p q) : Pt n m p q :=
  if on then
    let s' := fun i => Positivity.relaxSlack μ (P.lam i) smin mv (P.s i)
    { P with s := s', r := fun i => P.r i + (s' i - P.s i) }
  else P

/-- `post = relax ∘ clamp` (C5: the clamp at IS:6421 runs before relax at IS:6449). -/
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

/-- `post` keeps θ exactly: relax moves `s` and `r` by the same amount per row (C5, BM:112-113),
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
the committed `r' ≥ r` (C6). Code: the test IG:811-891, the commit IS:6370-6381, `post`
IS:6419-6458, all @ `d1b883faf`. Exact reals (rule 7: IFP-3, the absolute α, relax's θ identity,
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
step is `alpha·α^max`, IG:1185-1213). Exact reals (rule 7: the model's `α·d` is the code's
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
(IG:1262-1270). Untested by design (WB06 §3.9); no conformance claimed. Exact reals (rule 7). -/
theorem tiny_conform {meas : Pt n m p q → Meas} {postP : Pt n m p q → Pt n m p q}
    (hαmax : 0 < αmax P) :
    (ipmLS meas model dir αmax αz postP).trial P (αmax P) =
      postP (stepped (αmax P) (αz P) 1 P (dir P)) := by
  show postP (stepped (αmax P) (αz P) (αmax P / αmax P) P (dir P)) = _
  rw [div_self hαmax.ne']

/-- The SOC instance of the merged `SocRule`: the corrected point `l` is
`postP (stepped (αsoc P l) (αzsoc P l) 1 P (dsoc P l))` (the early SOC accept commits
`DXSL := dxsl_soc`, `alpha := 1`, then `post`; IG:1317-1328, 1757-1763, 1792-1804, 1571-1579). -/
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
IS:4236-4275, 2136-2150, 1926-2043; IG:2737-2775). Exact reals (rule 7). -/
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
filter is not re-measured at a relaxation (C6; no acceptance call after IS:6456). Class:
RULE-LEVEL (about the measures and the acceptance rule only; the shipped-scale numbers are in
finding F5). Exact reals (rule 7). -/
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
outside a nested phase, `alpha > 0`, IS:6449-6458) and some slack is below `smin`. -/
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
stretch with no relaxation the code's verdicts are the model's verdicts, and the merged T1,
no-cycle and A-7 statements (which read the data only through `LSData`) apply verbatim to the
stretch through this `ipmLS`. Exact reals (rule 7, as `commit_conform`). -/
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
  In the code this is a commit from a RESTORED point. A non-finite rollback (IS:3939-3943,
  snapshot IS:6346), a watchdog revert (IG:1993-2000) and a watchdog cancel (IG:2018-2020)
  restore `XSL` and `z` from a snapshot (the watchdog's is taken at IG:1958-1960). At `d1b883faf`
  none of them restores `slack_relaxation_` (finding F3, a defect at `d1b883faf`), so `hpre`
  holds there at those commits, but the restored point's θ is then measured against the advanced
  `r`. In the fixed code (fixed at <sha pending>) each of them restores `r` with `XSL`, so `hpre`
  fails at such a commit when a relaxation fired since the snapshot, and the stretch ENDS there.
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
only content is on the final, unbounded phase. -/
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
constant, so the tail is a run in ONE fixed measure. The merged conditional schemas
(`v021_no_cycle`, `v021_theta_tendsto`, `v021S_*`, the A-7 and gated forms) apply to that tail
through the clamp-only `ipmLS` (`clampLS_rung_eq`, `tail_ladder_is_trial`) and
`WB_theorem1_from`'s admissible-start form; each is then conditional on H-RELAX-FIN as well as
on its own hypotheses. H-RELAX-FIN is [EMPIRICAL]: the code does not enforce it. `hcommit` and
`hpre` are required from `K` on only (restated 2026-12-17; they were required at every `k`, which
excluded SOC accepts, nested returns and exception commits anywhere in the run). In the fixed
code (finding F3, fixed at <sha pending>) a commit after `K` from a point restored with a
different `r` violates `hpre`, so the tail hypotheses also exclude it. Exact reals (rule 7). -/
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

end Witness

end Conform

end IpmDriverV021

end GlobalizationProofs
