# hven selectable-strategies audit — verdict pass (experimental register v1)

- **Audited:** hven IPM engine and SQP driver at commit `3a7e14fbf` (worktree
  `/Users/granthec/Source/hven-m8-api-round`, branch `mac/design-departures-audit`, read-only), 2026-12-12.
  Source line anchors inherited from the fact inventory reference worktree HEAD `7c1b1a086`
  (docs-only difference from `3a7e14fbf`); every anchor this pass re-verified is marked `[src✓]`.
- **Inputs:** `strategy-matrix-inventory.md` (the fact base; cited `[inv §]`), `ipm-inventory.md`
  (`[ipm N]`), `2026-12-design-departures-ipm.md` pre-amendment scratch copy (`[ipm-rep N]` = its
  inventory-entry numbers; its Appendix A = the verified entry-29/30 traces), `sqp-inventory.md`
  (`[sqp N]`) with its two mirrors for class practice,
  `2026-12-design-departures-sqp.md` (`[sqp-rep N]` = its entry numbers; `[sqp-rep F#]` = its
  Appendix B formalization queue; `[sqp-rep App C]` = its per-strategy findings),
  `../probes/ipm-probes-results.md` (`[probe 2026-12-12]`), and the Lean formalization of the
  filter/funnel acceptance core (branch `lean-filter-linesearch` @ `ed8932a26`,
  `GlobalizationProofs` README; cited `[lean <theorem>]` — 40 theorems, no sorry, axioms audited).
  No `docs/notes/2026-12-*.md` in the worktree was read or relied on.
- **Evidence legend:** `[src✓ file:line]` re-read in worktree source by this pass; `[inv]`/`[ipm]`/
  `[sqp]`/`[ipm-rep]` as above; `[docs date]` an in-repo doc/note as an input read it;
  `[data …]` an in-repo evidence directory an input read; `[probe 2026-12-12]` the live probe run.
  **PROVISIONAL** marks a verdict that leans on per-label corpus sweep evidence living in
  **hven-bench** (`hb:docs/w2-a4-*`), which is not readable from this repository: the A4-0 label
  roster's per-label rows (funnel, line-search, and several other labels) exist only there
  [inv §I.1, §V], so any verdict resting on them is provisional until re-read against hven-bench.
- **Verdict framework (the owner rules, binding):**
  1. A non-optimal implementation may ship only if truthfully labeled experimental/WIP.
     An unlabeled non-optimal value presented as stable is itself a finding. (hven's research-tier
     declaration — `IpmAdvancedOptions` "MAY CHANGE IN ANY MILESTONE" `[src✓ ipm_options.h:19-22]`,
     `SqpAdvancedOptions` "research tier" [inv §II] — is accepted as a truthful tier-level label;
     per-value findings below are where a value's presentation exceeds that label.)
  2. Experimental is transit, not residence. Every KEEP verdict below carries three fields:
     **P** (promotion criterion — the evidence that would make it optimal), **E** (the experiment or
     work that tests it), **R** (removal on failure). The consolidated table in §5 is the first
     version of the project's experimental register.
  3. Every hven-original formalizable decision gets **[provable]** with a precise self-contained
     mathematical statement for a Lean formalizer, noting the published statement it replaces;
     faithful published implementations need only model↔code assumptions. The report ends with the
     numbered Formalization-queue appendix (defect candidates → default-path → non-default).
  4. Funnel and filter — and every selectable alternative — are first-class, each judged against
     its own theory, not against the default's.
- **No default change is recommended anywhere in this report.** Verdicts are register entries.

Verdict key: **KO** keep-and-make-optimal · **KE** keep-as-experimental · **RC** retire-candidate.
Completeness key: **CP** complete published method (cited) · **PP** partial published ·
**HO** hven-original · **LG** legacy (pre-hven lineage).

---

## 1. IPM families

### 1.1 `acceptance_mode` — IpmAcceptanceMode (4 values; default kFilter)

**Default and why.** `kFilter` since the M7 W2 **D1 default event** (owner-approved 2026-09-18):
pre-registered A4-2 selection rule, "the default becomes the TWO-FIELD core — acceptance_strategy =
filter, barrier_governor = monitored" [docs 2026-09-m7-ledger.md:889,895; data
2026-09-m7-w2-d1-ipm-default/README.md §1-3; docs 2026-10-m7-close.md:134 "wins both IPM families;
STEENBRD caveat"] [inv §I.1].

| value | class | basis |
|---|---|---|
| kFilter (default) | CP | Wächter–Biegler (θ,φ) filter; constants = IPOPT source defaults incl. η_φ=1e-8 and the 5/5 reset counter [ipm-rep 28]; carve-outs = the entry-29/30/31 departures, which are the IPM report's, not this one's |
| kFunnel | PP | KLV arXiv:2409.09208 on the W&B switching skeleton; disclosed omissions: `funnel_gamma` refinement not implemented, update strategy 1 not KLV Eq.(13) strategy 2 (funnel_acceptance.h:89-96) [inv §I.1]. **Matrix fact: the two engines ship DIFFERENT funnels under the one KLV citation** — the IPM funnel transcribes Uno SOURCE defaults (τ̄=1.0, κ̄=1.5, β=0.9999, and the "standard" MAX-form width update), the SQP funnel transcribes the KLV PAPER's Table 1 (β=0.99) with the paper's relaxed Eq.(13) [ipm 33; sqp 13; sqp-rep App A.7]. The Lean work proves the shipped max-form update can RE-WIDEN the funnel from a point outside it while the published (13) cannot [lean klv_update_le_any; lean F2_run] — both forms are lawful inside the funnel [lean max_lawful, klv_lawful] |
| kMerit | CP | ModernMeritAcceptance: WMNO Math. Program. 107 §3.1 single penalty / Curtis–Nocedal flexible, restoration-exit tracker transcribed from Uno (modern_merit.h:16,27; ipm_solver_globalization.cpp:584-585) [inv §I.1]; disclosed: ignores `objective_multiplier` and `step_length` (:666-671) |
| kClassicMerit | LG | PSIOPT heritage; the ONLY fused-path strategy (`drives_classic_path()`); no sufficient-decrease, f-OR-feasibility secondary rule [ipm 32; ipm-rep 32] |

**Test/corpus exercise** [inv §I.1]. kFilter: every default-configured solve + 35 unit TESTs.
kFunnel: two solves (`test_ipm_counters.cpp:105-118` Maratos+watchdog, :215-225 hs071) + 28 unit
TESTs; admitted to the A4-0 roster but **no in-repo funnel verdict row** — the per-label rows are in
hven-bench. kMerit: **no end-to-end solve anywhere in tests/ or bench/** — construct-only +
22 unit TESTs. kClassicMerit: solves under the pre-D1 pin (`test_ipm_solver_entry.cpp:2021-2024`,
bench env pin `HVEN_LEG_IPM_PRE_D1_DEFAULTS`).

**Probe evidence** [probe 2026-12-12]. The committed-rejected hole (IPM report entry 29) fires at
defaults under BOTH strategies on the 51-problem smoke battery: filter 9 committed-rejected steps
on 5/51 cells; funnel 32 steps on 7/51 cells (hs012 alone 21) — **3.5× harder under funnel**,
consistent with the funnel header's own out-of-funnel disclosure (funnel_acceptance.h:60-68).
`max_line_search_backtracks` 2→20 eliminates the event entirely under both (+3 iters filter,
net −8 funnel); never-commit converts exactly those cells to kStalled. All ends kOptimal and
gate-clean either way on this battery (smoke scale, Accelerate only — caveats as the probe states).

**Shared-code service.** All three generic strategies run through one `generic_line_search`; only
kClassicMerit dispatches the per-variant classic path [inv §III.1; src✓ ipm_solver_globalization.cpp:1017-1021].

**Verdicts.**
- **kFilter — KO.** P: close the entry-29/30 defect candidates on the default path (the probe's
  P1a arm is the cheapest fix candidate) and reproduce the D1 criterion-2 win at the next declared
  re-derivation. E: the IPM report's ranked experiments 1-2 (backtracks flip + dirderiv fix +
  battery). R: n/a (default); a default change is its own declared event, not this register's.
- **kFunnel — KE.** First-class per rule 4: judged against KLV, it is a faithful-to-Uno-source
  port whose own weakness here is exposure, not theory — the recovery fallback violates its
  invariant 3.5× more often than the filter's [probe 2026-12-12], and the Lean counterexample run
  shows the mechanism exactly: the commit lands outside the funnel and the next h-type step then
  WIDENS the funnel under the shipped max-form update, where KLV's published (13) would not
  [lean F2_run, F2_commit_not_sound, klv_update_le_any]. P: a per-label corpus verdict
  (**PROVISIONAL** — the A4 funnel rows are hven-bench) showing parity or a win AND a measured
  funnel run with the entry-29 hole closed AND a decision on the update form (max vs published
  (13)) now that the difference is proved, not just disclosed. E: re-run the `ipm-acc-funnel`
  label after the backtracks/never-commit decision; port the probe's funnel leg to the corpus;
  one-constant A/B of the update form. R: remove the value (keep the SQP funnel, a different
  implementation with the paper's constants [sqp 13]) if it loses both families again with the
  hole closed.
- **kMerit — KE.** A complete published method with **zero integration evidence**: no solve test,
  no in-repo corpus label, and its only shipping vehicle (`merit_l1` preset) is never solved in
  tests [inv §I.9]. P: one end-to-end solve test + one corpus label row. E: add an hs071-class
  solve test under kMerit (both penalty rules); include a `ipm-acc-merit` label in the next A4-style
  sweep. R: retire kMerit AND I.2 AND the `merit_l1` preset if the M9-window sweep ships no label.
- **kClassicMerit — RC.** Lost the pre-registered D1 selection; retained solely as the
  bit-identical `classic` preset for consumer compatibility; the IPM report already names it a
  retirement candidate once tycho's pins allow [ipm-rep 32, §2]. Retirement is gated on the tycho
  pin, not on further measurement. Until then its labeling is truthful (preset + research tier).

### 1.2 `merit_penalty_rule` — IpmMeritPenaltyRule (2 values; default kSinglePenalty)

Read ONLY under kMerit [inv §I.2; interaction III.7]. kSinglePenalty = WMNO 2006 §3.1 (CP);
kFlexible = Curtis–Nocedal 2008 penalty interval (CP). Tests: unit only for both
(`test_merit_rules.cpp` 22 TESTs); **no solve for either** (the gate, kMerit, has none). No
rationale found beyond enum comments. Presets: all five write kSinglePenalty.

- **kSinglePenalty — KE** (rides kMerit's row; it is kMerit's default sub-rule). P/E/R: identical
  to kMerit's — this family cannot outlive its gate.
- **kFlexible — KE.** P: a solve-level A/B against kSinglePenalty once kMerit has a solve test.
  E: fold into kMerit's label run. R: retires with kMerit.

### 1.3 `restoration_mode` — IpmRestorationMode (3 values; default kOff) + recovery links

**Default and why.** `kOff` kept by D1 ("`restoration_mode` stays `off`", data
2026-09-m7-w2-d1-ipm-default/README.md §1); `l1_nested` **REGISTERED as its own one-field decision
for the M8 tuning window** (MSS2/ACOPR57 for; STEENBRD point-quality against)
[docs 2026-09-m7-ledger.md:891] [inv §I.7]. No later in-repo decision: the M8 TU-1 IPM pool holds
only `barrier_initial` [data 2026-11-m8-tu/DECLARATION-TU-1.md:116,251].

| value | class | basis |
|---|---|---|
| kOff (default) | — | the class treats restoration as integral on the filter side; hven's α_min-omission argument leans on the switch existing [ipm-rep 36, 29] |
| kL1Nested | PP | Ipopt-style elastic ρ·Σ(n+p) + prox, run CONDENSED in place (pivot ~1/μ) — hven-only variant with disclosed deviations (a)-(e) incl. no dormant LS branch, no separate iteration budget (l1_restoration.h:89-110) [inv §I.7; ipm 37; ipm-rep 37] |
| kProximalSwitch | HO | objective replaced by a proximal term; comment cites Uno but Uno's actual restoration differs — no class precedent [ipm 38; ipm-rep 38] |

**Test exercise** [inv §I.7]. kL1Nested: many solves (stop_reason, trace, counters, exit-door,
golden human-trace) + two bench variants. kProximalSwitch: solves + parameterized seams + 21 unit
TESTs; **no bench variant**. **Shared-code service:** the mode gates the whole outer recovery
wrapper — `FeasibilitySwitchRecovery` wrapped only when `!= kOff`, `FeasibilityStallDetector`
consulted only when configured [inv §I.7, §III.4] — so kOff removes the class's terminal answer to
line-search failure (the entry-29 interaction).

**Verdicts.**
- **kOff — KO** (it is the shipped default and D1-backed). P: the already-registered M8 one-field
  `l1_nested` decision is run and kOff survives it — or loses it, which is a declared default
  event. E: the registered M8 window experiment, gated by the STEENBRD diagnosis [ipm-rep 37
  experiment]. R: n/a (default).
- **kL1Nested — KE.** The one alternative with a REGISTERED promotion path already on the books.
  P: wins the M8 one-field decision with STEENBRD's 1053907.76-vs-9030.08 miss diagnosed
  (condensation vs elastic formulation) [docs 2026-09-m7-ledger.md:891; ipm-rep 37]. E: STEENBRD
  under a non-condensed reference / Ipopt resto settings, then the one-field battery. R: if the
  M8 window closes with the decision run and lost, demote to preset-only or remove; if the window
  closes with the decision never run, that is a register violation to escalate, not silence.
- **kProximalSwitch — KE.** P: beats or complements kL1Nested on the same one-field battery
  (preset `soc_proximal`'s 12/17 consumer-suite figure is suite-local and unreproduced in-repo
  [inv §V]). E: A/B vs kL1Nested inside the M8 event [ipm-rep 38]. R: remove value + `soc_proximal`
  preset if it loses the A/B and no niche (cheap-restoration) survives.

**Recovery links (I.9: SOC count, extended backtracks, watchdog — compose with every acceptance
kind per ipm_options.cpp:288-290 [inv §I.9]):**

- **SOC (`max_second_order_corrections`, default 0) — KE.** CP (W&B 2006 §2.4, soc.h:19) but
  class-unanimously ON upstream and OFF here with the evidence never isolated from the preset
  bundle [ipm-rep 34]. Solve test exists (Maratos, default filter). Its exhaustion path takes the
  original rejected step — entry-29 family, fixed with it. P: isolated option-flip battery win
  (`max_second_order_corrections=4`). E: ipm-rep §3 item 8's flip + battery. R: none (published
  method, tested); failure keeps it opt-in with the negative result recorded.
- **Extended backtracks (`max_extended_backtracks`, default 0) — RC.** HO (the ladder-continuation
  semantics are hven's, watchdog.h:31-50 [src✓]). **No solve test anywhere** (unit-inert contexts
  only, `test_watchdog.cpp:311,354`); its only shipping use, preset `soc_recovery_l1`, carries the
  registered NET3 divergence ("Grant: 'eventually fix'") [inv §I.9]; and the probe shows the plain
  `max_line_search_backtracks` option achieves deep backtracking directly, eliminating the
  committed-rejected event at 20 trials [probe 2026-12-12] — the link is a second mechanism for a
  job the first option does. Retire after the backtracks decision lands; `soc_recovery_l1` must be
  re-cut without it (its own figures are unreproduced in-repo anyway [inv §V]). **Owner ruling
  (2026-12-13, truth pass): KEEP + LABEL in 0.2.0, no removal** — it sits in the code path of the
  line-search defect candidate (untested step committed after rejected trials; the 2→20 backtracks
  probe) queued for v0.2.1, and its fate is decided with that fallback work, not days before it on
  a recommendation made before the defect was understood.
- **Watchdog (`watchdog`, default false) — KE.** CP (Chamberlain–Powell–Lemaréchal–Pedersen 1982,
  constants per the W&B reference) with a disclosed hven narrowing of "shortened iteration" to
  full/forced rejections [src✓ watchdog.h:239-247; ipm 35]. One solve test (kFunnel + watchdog,
  counters). P: isolated flip battery (class default is ON) [ipm-rep 35]. E: option flip + battery,
  batched with SOC's. R: none on failure (published, tested); stays opt-in.

### 1.4 `barrier_governor_mode` (2) + `never_monotone` (default kMonitored)

**Default and why.** kMonitored by D1 (same event and citations as 1.1); A4-0 pre-registered pick
`ipm-bar-monitored` on cutest [docs 2026-09-m7-ledger.md:883] [inv §I.3].

- **kMonitored — KO.** PP: Ipopt adaptive/fixed mu-update transcription with three un-isolated
  measure deviations (inf-norm² unaveraged, every-iterate monitoring, no tiny-step rule) — the
  IPM report's JD entry 15 with a residual P3 experiment. P: the deviations isolated (IPOPT-faithful
  measure variant loses or ties). E: ipm-rep §3 item 17. R: n/a (default).
- **kClassicAdaptive — KE.** CP-adjacent (= IPOPT never-monotone-mode / LOQO's own mode, non-default
  everywhere [ipm-rep 16]). Exercised in solves under the pre-D1 pin; load-bearing for presets
  `classic` and `merit_l1` and as kMonitored's free-mode delegate (composition, not selection)
  [inv §I.3]. P: none sought — it exists as the no-safeguard research mode and the classic preset's
  governor. E: none of its own. R: retires automatically when its last consumer (classic preset /
  merit_l1) retires; never promotable to default per D1's own record.
- **`never_monotone`** is a consent flag, not a strategy: read nowhere but validation
  [src✓ grep: only ipm_options.cpp validation + preset table + docs]. No solve with it true exists
  [inv §I.3]. Not a register row; the untested-legal-cell fact is Finding F5.

### 1.5 Line-search merit — IpmLineSearchMode per phase (4 values)

**The exemplar shared-code finding.** `kNone` short-circuits both paths (full step accepted);
otherwise the classic path dispatches per value, while **`generic_line_search` receives `lsmode`
and never reads it** [src✓ ipm_solver_globalization.cpp:1011-1021,1029-1099 — re-verified this
pass: after the kNone early-out, `lsmode` is dead in the generic body]. Under kMerit/kFunnel/
kFilter the three non-kNone values are indistinguishable; since D1 the shipped default
`optimize_line_search_mode = kAugmentedLagrangian` **selects nothing on a default solve** — stated
in the D1 ledger entry itself ("`opt_ls_mode` selects nothing under `filter`",
2026-09-m7-ledger.md:895) and in a test comment [inv §I.4, §III.1].

- **kNone — KO.** Load-bearing: the solve-phase default (`solve_line_search_mode = kNone`,
  PSIOPT-heritage kSolve stage) [inv §I.4; ipm 44]. P: already in role; criterion = the kSolve
  stage's stall-detector compensation stays adequate (interaction III.2). E: none new. R: n/a.
- **kAugmentedLagrangian / kLagrangian / kL1 (the classic merit-variant selector) — RC**, coupled
  to kClassicMerit (1.1): LG, selectable only on the fused path, dead everywhere else. Pre-D1
  evidence (`ipm-ls-l1` cutest win; `ipm-ls-lang` NET3 divergence at 556) measured the classic path
  only [docs 2026-09-m7-ledger.md:867,883] (**PROVISIONAL** per-label detail: hven-bench). Retire
  with kClassicMerit; until then the generic-path dead parameter should be removed or the option
  re-documented as classic-only (Finding F4).
- Non-kNone in the SOLVE phase: dump-only; kNone in the OPTIMIZE phase: never set anywhere
  [inv §I.4] — untested legal cells, see §3.

### 1.6 `step_length_rule` — IpmStepLengthRule (4 values; default kEqualityMultipliersPrimal)

Semantics re-verified [src✓ ipm_solver_globalization.cpp:938-951]: with α_P (primal
fraction-to-boundary) and α_D (dual): default = x,s,λe at α_P, λi at α_D (matches Ipopt
`alpha_for_y=primal` [ipm 19]); kAllMinimum = all at min(α_P,α_D); kEqualityMultipliersDual = λe
at α_D; kEqualityMultipliersMaximum = λe at max(α_P,α_D). **No citation in source for any variant;
no rationale found** [inv §I.5].

- **kEqualityMultipliersPrimal — KO.** P: survives the entry-19 z-scaling experiment (the z·α·α_d
  departure is the IPM report's, entry 19, not this family's). E: ipm-rep §3 item 13 batch. R: n/a.
- **kAllMinimum — KE.** Class-analog (uniform minimum step is a known conservative rule);
  dump-only exercise. P: one corpus label row. E: add to the next sweep's roster. R: remove at the
  next sweep close if unlabelled — same bar the owner set for untested values.
- **kEqualityMultipliersDual — RC.** **Zero references in tests/ and bench/** [src✓ grep], no
  citation, no rationale, HO. Plain retire.
- **kEqualityMultipliersMaximum — RC.** Same facts [src✓ grep]; additionally max(α_P,α_D) can move
  λe by a longer step than either cap alone justifies — an uncited, untested, unprotected rule.

### 1.7 Barrier oracle — IpmBarrierMode per phase (2 values; default kLoqo/kLoqo)

- **kLoqo — KO.** CP formula (IPOPT `mu_oracle=loqo` / NWW 3.6) made the default by D1 — the IPM
  report's JD entry 13 with the in-repo evidence this framework asks for. P: n/a-default; holdout
  halves noted never run [ipm-rep 13]. E: next declared re-derivation. R: n/a.
- **kProbe — KE.** PP: Mehrotra-μ without corrector = IPOPT `mu_oracle=probing` analog, with the
  DISCLOSED half-sensitivity defect (predictor x paired with CURRENT z; "the shipped default ...
  never reaches this oracle", ipm_solver_globalization.cpp:1192-1203) [inv §I.6; ipm 14]. Solve
  tests exist (hs071 μ-trace-must-differ, infinite-bound, seam). The disclosure is a truthful WIP
  label — compliant with owner rule 1. P: fix the bound-pair pairing + one corpus label. E: pair
  fix is small; fold into a battery window. R: remove if unfixed and unlabelled by the window after.

### 1.8 `inertia_mode` — IpmInertiaMode (2 values; default kClassic)

- **kClassic — KO.** Default; "assumes the exact model Hessian" [inv §I.8]. The ladder-constant
  debt is the IPM report's entry 22, not a selection issue. P: survives entry-22's class-values
  battery. E: ipm-rep §3 item 11. R: n/a.
- **kProximalRegularization — KE.** CP (Cipolla–Gondzio floor attributed in source) [inv §I.8];
  solve tests exist; **negative evidence on record** ("ipm-inertia-prox is the worst" on READING8
  flips, 2026-09-m7-ledger.md:891) and two presets still ship it. P: a battery showing the
  always-on regularization wins a class of problems the ladder loses. E: A/B inside the entry-22
  ladder battery. R: if it loses again, remove the mode AND re-cut `soc_recovery_l1`/`soc_proximal`
  without it (their consumer-suite figures are unreproduced in-repo [inv §V]).

### 1.9 `solve_phase_mode` — IpmSolvePhaseMode (3; default kSolveEquations) and `phases`

Unread on a default solve (`phases = {kOptimize}`) [inv §I.10].

- **kSolveEquations — KO** (default of its phase kind; solves exist via phases incl. kSolve +
  bench variants). P: in role. E: none. R: n/a.
- **kOptimize (as a solve-phase mode) — KE.** Dump-only [inv §I.10]. PSIOPT phase-chaining
  heritage. P: one solve test driving a kSolve phase in kOptimize mode. E: cheap test add. R:
  remove the enum value at the next break window if still untested.
- **kOptimizeWithoutObjective — RC.** **Zero references in tests/ or bench/** [src✓ grep], no
  rationale found [inv §I.10]. Plain retire.

### 1.10 `linear.pivot_strategy` — IpmPivotStrategy (2; default kTwoByTwo) [user tier]

Pardiso-only; on Accelerate the IPM never forwards it and the linear layer would throw on a
non-default [inv §I.11]. Any change is IPARM-SURFACE-governed (CLAUDE.md §6).

- **kTwoByTwo — KO.** Default; part of the entry-27 Pardiso combination whose validation debt is
  the IPM report's. P: survives the IPARM-SURFACE-labelled sweep. E: ipm-rep §3 item 10. R: n/a.
- **kOneByOne — KE.** Exercised at the linear layer directly (pardiso-only options tests, dense-arm,
  fault-injection seam) but dump-only at the IPM level. P: a role in the iparm sweep (speed/
  stability trade on a named class). E: same sweep. R: keep the linear-layer capability, drop the
  IPM-level plumbing if the sweep finds no IPM-level use.

### 1.11 Adjacent IPM knobs (I.12) — noted, not registered

`fixed_variable_treatment` (3 values, class-standard, well-exercised), `linear.ordering`
(kParallelNestedDissection has 0 test refs — same untested-value pattern, flagged to the backlog,
not registered here: linear tier, not globalization), `solve_parallelism`, `dense_policy`,
`phases` [inv §I.12]. Named presets: see Findings F7/F9.

---

## 2. SQP families

### 2.1 `advanced.make_strategy` — globalization factory (default empty = FunnelStrategy)

**Default and why.** FunnelStrategy, the only library implementation — KLV arXiv:2409.09208
transcription with the PAPER's Table 1 constants, deliberately diverging from the IPM port (no
θ_min/θ_max; β = 0.99 vs the IPM's Uno-source 0.9999 — the two-funnels matrix fact of §1.1)
[sqp 13; inv §II.1; sqp-rep App A.7]. The M7 close record and the TRAIN-547 eventing around it
are the default's working evidence [sqp 11,12,28]. Its hven-original sub-rules are the SQP
departure report's subjects, cited not re-derived: the five-conjunct restoration signature is its
UD entry 15 (fail-safety provable, [sqp-rep F4]); the **restoration resume with no acceptability
test is its defect candidate #31** — the reduction arm's Eq.(13) re-base can WIDEN the width and
leave the adopted iterate outside the funnel ([sqp-rep F1], two-line proof; feasibility-arm safety
hypothesis [sqp-rep F2]); the failed-QP trial step is its defect candidate #11 ([sqp-rep F3]
separates "funnel invariants hold" from "KLV theory applies"). **The published-KLV source check
settles the scope of that application: h → 0 only — stationarity's step hypothesis (global QP
solution / Cauchy decrease) and the Δ° radius reset are unenforced in the driver; see F12.**

- **FunnelStrategy (default) — KO.** P: the two DC rulings land (#31's resume clamp or
  KLV-faithful exit test; #11's row-gate ruling) and the signature/resume constructions hold at
  the next corpus re-derivation. E: the SQP report's §2 experiments (resume counter + clamp
  battery; three-option TRAIN sweep). R: n/a (default).
- **The open factory itself — KE, weakened by [sqp-rep App C].** `std::function` over a
  `detail::` interface a caller must reach into an internal header for [inv §II.1]; test-only
  implementations. The SQP report's Appendix C finds **six `dynamic_cast<FunnelStrategy*>` sites**
  gating width-retraction, full-step mode and elastic-funnel-restoration rollback correctness to
  the one shipped strategy — a custom strategy silently loses those behaviors — and the
  base-class `resume_from_restoration` default RE-INITIALIZES, which is what FL02/FLT/IPOPT all
  forbid at switch-back [sqp-rep App C]. So the seam is not actually strategy-agnostic today.
  P: a second supported strategy with the dynamic_cast seams lifted into the interface. E: none
  scheduled — demand-driven. R: freeze to an enum (funnel-only) at a break window if no consumer
  appears; the test strategies move to the test seam convention.

### 2.2 `qp_mode` — QpMode (3 values; default kWalk)

**Default and why.** kWalk; A4-0 (2026-09-17): "default stands (`sqp-ssn`, `sqp-ipm` lose on
cost)" on hs and cutest [docs 2026-10-m7-w2-a4-a5-disposition.md:47-48] [inv §II.2].

- **kWalk — KO.** Heavy exercise; the terminal fallback ("THE WALK IS THE LAST BRANCH"). P: in
  role. E: standing corpus. R: n/a.
- **kSsn — KE.** HO engineering tier (semismooth Newton QP with hven's own gating rules, §2.10);
  ~14 test files + bench labels; lost on cost at A4-0. P: a corpus cost win or a named robustness
  niche (the W3 ratification machinery exists to adjudicate exactly this). E: re-run `sqp-ssn`
  after the ratified R1/R4 options settle (§2.10). R: the tier is big; failure at the next window
  demotes it to a build-optional component before removal — flag for an owner ruling, since
  removal interacts with the elastic/IPQP surfaces.
- **kIpqp — KE with an infrastructure caveat.** Lost on cost at A4-0 as a main-QP kernel, but the
  IpqpEngine is load-bearing beyond this enum: the elastic `kTier` rung engine builds one
  [inv §II.3] and elastic rho evidence-pricing reads the IPQP tier [sqp 26]. P (as main kernel):
  corpus win. E: `sqp-ipm` label re-run. R: retire the ENUM VALUE only; the engine stays while
  kTier or rho-pricing uses it.

### 2.3 `elastic_rung_engine` — SqpElasticRungEngine (2; default kWalk)

Default by the M7 exit criterion — "a heuristic that cannot show a win ships disabled"
[docs 2026-09-m7-w0-t3-design.md:155-160; 2026-10-m7-close.md:177-178] [inv §II.3].

- **kWalk — KO.** P: in role. E: none. R: n/a.
- **kTier — KE.** HO; 3 vehicle TESTs + scattered singles. The shipped-OFF ruling IS this row's
  removal clause already written by the owner. P: show the win the M7 criterion demands. E: re-run
  the t3 vehicle on the corpus at the next window. R: remove per the standing ruling if it again
  cannot show a win.

### 2.4 `hessian_mode` — SqpHessianMode (2; default kExact)

Default by measurement: RETAKE17/20 "Exact 16/23 ... QN 8/23" [docs 2026-09-m7-ledger.md:1021;
2026-10-m7-close.md:120-121] [inv §II.4].

- **kExact — KO.** P: in role. E: standing corpus. R: n/a.
- **kLbfgsDamped — KO (capability, not experiment).** CP stack (Powell damping, BNS compact form,
  Oren–Luenberger scaling — all cited in source) serving a different input class (no second
  derivatives); owner intent on record: "beat SNOPT ... when only first derivatives are available"
  [docs 2026-08-26-hessian-approximation-register.md]. Heavy tests + bench label `sqp-qn`. Its
  "make-optimal" ledger is the QN gap itself (8/23 vs 16/23). P: close toward the hessian
  register's SNOPT target. E: the register's own program; note D22's fact for experiment design —
  at defaults a QN solve with ≤400 variables runs DENSE full-memory damped BFGS, not L-BFGS
  (`max_lbfgs_full_memory_dimension = 400`) [inv §II.4], so "L-BFGS" sweep rows under n=400 measure
  the dense model. R: n/a (capability); sub-levers below.
- Sub-levers `lbfgs_memory/lbfgs_update_on_reject/lbfgs_nonlinear_only/max_lbfgs_full_memory_dimension`
  — **KE** as one register row. P: swept inside the QN program. E: same. R: fold unused ones into
  constants.

### 2.5 `column_scaling` — SqpColumnScaling (3; default kAuto) + `row_scaling`

Default by measurement: "SCL C102: kAuto on 46 TRAIN cells vs RETAKE15 converts SAWPATH, 0 lost;
SCW `59939b29` made it the default" [docs 2026-10-m7-close.md:135] [inv §II.5].

- **kAuto — KO.** P: in role. E: standing. R: n/a.
- **kOff — KO (infrastructure value).** Forced by the restoration sub-solve on every entry
  [inv §III.11] — load-bearing, not experimental. P: remains the restoration forcing. E/R: n/a.
- **kAlways — KE.** The forcing arm (14 test refs). P: a class of problems where unconditional
  scaling beats the 2^26-gated auto rule. E: one sweep column. R: demote to test-only forcing if
  none found.
- `row_scaling` (default false; kAuto engagement turns the row layer on anyway [inv §III.17]) —
  **KE**: P: a win for row-alone scaling. E: sweep column. R: fold into kAuto's engagement logic.

### 2.6 `restoration_curvature` — SqpRestorationCurvature (3; default kModelThenRegularized)

Default by measurement: RST round 2026-10-22, "default ON ruled accepted on measurement,
kRegularized-alone rejected (loses STEENBRC/E/G)" [docs 2026-09-m7-ledger.md:1021;
2026-10-m7-close.md:139] [inv §II.6].

- **kModelThenRegularized — KO.** P: in role. E: standing. R: n/a.
- **kModel — KO (infrastructure value).** It is the de facto QN-mode behavior (the default
  degrades to kModel under kLbfgsDamped [inv §III.12]) and the first stage of the default. P: in
  role. E/R: n/a.
- **kRegularized — RC.** Rejected alone by the RST ratification on measurement — the owner's
  named retire pattern. Its one residual role (forcing sub-solve kExact, interaction III.11) is a
  property of the default's second stage too. Plain retire; keep the LM model code (the default's
  stage 2), remove the alone-selector.

### 2.7 `trust_region_growth` — SqpTrustRegionGrowth (3; default kRatio)

Default: CGT BTR Table 6.1.1 constants; "[KLV] states the RULE ... but no values"
[inv §II.7]. TU-0 exposed the levers; TU-2's ranked winner ("SOC off + uniform kAnyAccepted") was
ruled "defaults unchanged ... not shipped" after review found V3 vacuous [data
2026-11-m8-tu/RESULTS-TU-2.md:10-11,125-133]; TU-3: "NONE for every cluster ... No label ships"
[RESULTS-TU-3.md:8-10].

- **kRatio — KO.** P: in role. E: standing. R: n/a.
- **kRatioOrFeasibilityStep — RC.** Its registered experiment (TU-2/TU-3) ran and shipped nothing.
  Caveat (Finding F6): TU-3's result rows name growth options that DO NOT EXIST in this source
  (`kRatioByStepType`, `trust_region_growth_after_soc`, …) [inv §II.7] — the sweep's lever set and
  this source disagree, so the negative is slightly clouded; the retire stands on "no label ships"
  plus no other evidence, and F6 goes to the gaps list.
- **kAnyAccepted — RC.** The TU-2 "win" was vacated as vacuous (V3) and TU-3 shipped nothing.
  Same F6 caveat. Plain retire; re-admission requires a new registered sweep, not this register.

### 2.8 `advanced.second_order_correction` (bool; default true) and `max_restoration_escapes`

- **SOC on — KO.** Fletcher/filterSQP-standard; claimed "cheap edge over Uno" in source; TU-2's
  SOC-off winner was not shipped (vacuous V3) [inv §II.8]. The `false` value is a test lever
  (13 sites), not an alternative strategy — no register row. P: in role. E: standing. R: n/a.
- **`max_restoration_escapes` (Index, default 3) — KO.** HO default-path mechanism (the
  second-order infeasibility certificate always runs at certification; the count only bounds
  escapes) [inv §II.9; sqp 33]. Formalization queue Q6/Q7. P: in role; criterion = the ainf-v3
  design note's own validation plan. E: that note's program. R: n/a.

### 2.9 SSN tier rules — 3 enums (inert at kWalk) [inv §II.10]

Governed by the W3 ratification [docs 2026-10-m7-w3-ratification-design.md:64-73,172] — this
family is the cleanest existing example of the owner's register discipline, and the verdicts below
mostly transcribe it.

- **SsnSigmaRule kLadder (default) — KO.** P: in role. E: standing. R: n/a.
- **kResidualArmed — KE.** HO (the hven deviation: LM residual sizing armed only once the ladder
  arms, floor retained [src✓ qp_options.h:45-55, ssn_engine.cpp:415-435]) — "ADOPTED as a
  bounded-downside OPTION" by W3. Note the inversion: the published-faithful proactive form is
  the REJECTED one. P: the ratification's own promotion terms. E: SQP-level solve exists
  (test_tu0_levers.cpp:333 is kResidualAlways; armed needs its own — add one). R: per ratification.
- **kResidualAlways — RC.** "REJECTED" by the W3 ratification — the owner's named retire pattern.
  CP-faithful form (LM theory's proactive sizing) — record the rejection AGAINST ITS OWN THEORY
  per rule 4: the ratification measured it and rejected it; retire the value, keep the citation.
- **SsnHintRule kIterationZeroFree (default) — KO.** P: in role. E: standing. R: n/a.
- **kWatchdog — RC.** "REJECT ratified" (W3 :172) AND no SQP-level test with it set [inv §II.10].
  Plain retire.
- **SsnInfeasibilityRule kSymptoms (default) — KO.** P: in role; note the Farkas gate's pending
  re-derivation may change this default via its own event. E: standing. R: n/a.
- **kFarkasGated — KE.** "ADOPTED on the FALSE-POSITIVE axis ... The 1e-4 re-derivation was
  ORDERED before any default change" — the register fields are already written by the ratification.
  P: the ordered 1e-4 re-derivation. E: that re-derivation. R: per ratification if it fails.

### 2.10 `IpqpBarrierInitialRule` (2; default kFixed) [inv §II.11]

- **kFixed — KO.** P: in role (M7 close A2 shipped unchanged). E: standing. R: n/a.
- **kComplementarity — KE.** Tested (12 TESTs + seams + bench arm). P: the a2-mu0 design note's
  own criterion [docs 2026-10-m7-w2-a2-mu0-design.md, cited not read — gap]. E: its sweep. R:
  remove if the M9 window closes without a label.

### 2.11 `QpWorkingSetAlgebra` (2; default kSchurBorder) [inv §II.12]

- **kSchurBorder — KO.** P: in role. E: standing. R: n/a.
- **kRefactorize — KO (infrastructure value).** Reached INTERNALLY at default settings as retry
  rung R3 (`algebra_retry_engine`) [inv §III.18] and very heavily tested — a rung, not an
  experiment. A7's measured-cost auto-rule was designed and "landed nothing"; no `ws_algebra_rule`
  field exists [inv §II.12]. P: in role. E/R: n/a.

### 2.12 Boolean strategy levers (II.13) — register rows for the experimental ones

Default-true, evidence-backed, load-bearing (one KO group row, fields shared: P = holds at next
corpus re-derivation; E = standing corpus; R = revert is a declared event): `equality_basis`
(RETAKE21 STAYS ON), `project_start_point` (RETAKE21), `elastic_funnel_restoration` (TRAIN 547:
484→487, none lost), `adaptive_dual_regularization`, `restoration_elastic_seed`,
`QpOptions::independent_working_set` (RETAKE13 14/23 vs 8/23 OFF) [inv §II.13 citations].

Two default-true levers carry SQP-report defect candidates and get their own rows (fields
transcribed from that report, not re-derived):
- **`qp_failure_step` (default true) — KO under an OPEN DC ruling** [sqp-rep 11, DC, P1]. The
  evidence cuts both ways on record (RETAKE11→12 8→14/23 for; 477 off-row accepted steps,
  SPANHYD excursions against; G1 gate lost DALLASM, won ACOPR57 — "left for a ruling").
  P: a gate variant that keeps DALLASM and stops SPANHYD on TRAIN, or explicit owner acceptance
  of the trade. E: the report's three-option TRAIN sweep (relative row gate / f-type h-raise
  refusal / SNOPT finish-phase-1-first). R: flip the default to false — the comparator-faithful
  behavior, one line [sqp-rep 11; sqp-rep F3, F6].
- **`warm_full_step` (default true) — KE** [sqp-rep 21, UD, P2]. The only accept-every-finite-trial
  warm mode in the class; motivation is a paper argument (Kungurtsev–Diehl 2014), no A/B vs
  globalized warm starts was ever measured; while armed, no funnel inequality constrains committed
  iterates (safety envelope = [sqp-rep F5](a)-(d): watchdog bounds each excursion, exit re-base is
  width-clamped, the mode never certifies). P: measured major savings on warm chains without
  robustness regressions. E: on/off A/B over the warm-start suite and tycho-shaped warm corpora.
  R: default false (the option doc already specifies exact off-behavior equivalence).

Experimental rows:
- **`restoration_proximity` (double, 0=off) — KE.** Labeled "EXPERIMENTAL and uncalibrated: no
  value is recommended" in source — exactly the owner-rule-1 compliant form. P: a calibrated value
  with a win. E: calibration sweep. R: remove field.
- **`restoration_slack_reset` — KE.** "pending a ruling on the data in docs/notes/
  2026-12-restoration-speed.md §5" (source comment) — the ruling IS this row's P/E/R.
- **`elastic_witness_start` / `elastic_last_optimal_rung` — KE.** One test file each. P: a corpus
  cell that needs them. E: fold into the next elastic sweep. R: remove at the following window.
- **`ssn_proximal_carry` — KE.** Not in the W3 ratified list. P: ratify it. E: next W3-style
  round. R: remove if left unratified again.
- **`ssn_certify_from_face` — KE.** Bench label exists (`sqp-ssn-certify-face`); under QN it
  certifies B, not the NLP (disclosed) [inv §III.14]. P: label win + the QN-certification caveat
  resolved. E: label re-run. R: remove with kSsn if that tier retires.
- **`elastic_ladder_early_exit`, `crash_basis`, `qp_iteration_limit_retry` — KE** (one row each,
  tested lightly). P: one corpus win each. E: next sweep. R: remove unlabelled.
- **`ipqp_reseed_after_disproval` — RC.** "inert on TRAIN, ships OFF" [docs 2026-10-m7-close.md:
  178-179] and exactly one test file — a completed negative. Plain retire.

Not families despite appearances (matrix corrections, no verdicts): `SqpElasticEntry` is a
diagnostic OUTPUT; continuation/predictor are detail-only structs with no public selector
[inv §II.14, D17/D25].

---

## 3. Combinations — meaningful, untested, unsound

**Collapsed by dead code.** The acceptance × line-search product is mostly vacuous: under 3 of 4
acceptance modes (incl. the default) the three non-kNone line-search values are one value
[src✓ 1.5]. Real cells: {kClassicMerit} × {kAugLag, kLagrangian, kL1} (legacy, both RC) and
{any} × {kNone vs not-kNone}. The matrix's apparent 4×4 per phase is effectively 4×2 + a legacy 1×3.

**The unsound default-adjacent cell — now PROVED unsound, not just observed.** acceptance ∈
{kFilter, kFunnel} × `max_line_search_backtracks=2` × restoration kOff × recovery none (ALL
defaults except the acceptance choice) is the committed-rejected hole. Empirically it fires under
BOTH first-class strategies, 3.5× harder under funnel [probe 2026-12-12]. Formally, the Lean
development models exactly this cell (`CapStep N r Fb` with hven's N=2, r=1/2, and `commitFb` =
the kAcceptAsIs commit) and proves on constructed runs that the commit fallback is **not a sound
fallback under either strategy**: the filter run cycles forever through a committed iterate inside
the filter [lean T2_run, T2_inside_filter, T2_periodic, T2_commit_not_sound], and the funnel run
commits outside the funnel and then re-widens it under the shipped max-form update
[lean F2_run, F2_commit_not_sound]. The same work proves the REPAIR is strategy-dependent — a
first-class combination fact per owner rule 4: the filter's α_min is positive whenever θ > 0, so
an α_min trigger ends every failing backtrack [lean alphaMin_pos, backtracking_finite], but the
funnel's derived α_min is ≤ 0 whenever h ≤ βτ [lean funnelAlphaMin_nonpos_inside], so inside the
inner funnel α_min alone cannot end a failing loop and the funnel line search needs an explicit
floor or iteration cap routing to restoration/stop. One repair spec does NOT fit both selectable
strategies. Soundness of the restoration/stay fallbacks for ANY cap N is also proved
[lean capStep_ref_or_stay, capRun_invariant, restoreFb_sound, stayFb_sound]. SOC-exhaustion and
extended-backtracks-exhaustion land in the same accept-as-is family [ipm-rep 29, 34;
src✓ watchdog.h].

**Validated lattice (sound by construction).** validate() enforces: {kFunnel,kFilter} ×
kClassicAdaptive requires `never_monotone=true`; `never_monotone` × kMonitored throws
[inv §III.3; src✓ ipm_options.cpp:294-314]. kClassicMerit/kMerit × either governor carry no guard.
Preset `merit_l1` occupies the unguarded kMerit × kClassicAdaptive cell.

**Untested legal cells** (no solve anywhere; grep-verified by the inventory, spot-checked here):
`never_monotone=true` solves; kNone in the OPTIMIZE phase (an accept-everything optimize stage —
arguably unsound: no globalization at all, though also no committed-REJECTED steps since nothing
is rejected); non-kNone in the SOLVE phase; kMerit × anything end-to-end; kFlexible × anything
end-to-end; step-length Dual/Maximum × anything; kOptimizeWithoutObjective × anything;
`ssn_hint_rule` non-default at the SQP level; every preset except `filter_l1` as a solved
configuration [inv §I.4, I.5, I.9, I.10, II.10].

**Mechanism-coupling cells that are meaningful and covered:**
- line-search kNone × recovery × restoration: kNone starves the rejection-driven recovery gate
  entirely — restoration can then enter only via the FeasibilityStallDetector, which exists for
  exactly this stage and only when a restoration mode is configured [inv §III.2]. Sound, by a
  compensating HO rule (queue Q3).
- kL1Nested × kClassicAdaptive governor × barrier mode: in-phase monotone forcing makes
  LOQO/PROBE unreachable for the phase [inv §III.5]. Sound, intentional, tested via the kL1Nested
  solves.
- watchdog/SOC/extended × every acceptance kind: declared composable (ipm_options.cpp:288-290);
  solve-tested only as {SOC × kFilter} and {watchdog × kFunnel} [inv §I.9] — the other
  combinations are validated-but-unexercised.
- SQP restoration sub-solve forcings pin one known-good combination (walk kernel, kOff scaling,
  funnel strategy, equality_basis off, kExact-under-kRegularized) regardless of user selections
  [inv §III.11] — a designed sound cell that also means several user selections silently do not
  apply inside restoration (documented, pinned by `RestorationStaysOnTheWalkUnderKSsn`).
- make_strategy × {warm_full_step, width retraction, elastic_funnel_restoration, nonfinite
  rollback}: a non-FunnelStrategy strategy silently loses all four — six
  `dynamic_cast<FunnelStrategy*>` sites gate them to the shipped type, and the base-class resume
  default re-initializes (the pattern FL02/FLT/IPOPT forbid at switch-back) [sqp-rep App C;
  inv §III.16]. The custom-strategy × anything column of the matrix is therefore a different,
  weaker algorithm than its options suggest — unsound-by-omission rather than untested.
- kLbfgsDamped degrades kModelThenRegularized→kModel and refuses `restoration_proximity>0`
  [inv §III.12-13] — guarded, sound.
- `linear.max_refinement_steps` (adjacent knob): any nonzero value **throws on Apple Accelerate
  by design**; demonstrated live — all 27 HS solves with `--refinement 1` throw
  [probe 2026-12-12, arm5]. The option's testable domain is platform-dependent: an MKL-only cell.

---

## 4. Findings — defects by matrix

- **F1 (doc defect, verified).** `include/hven/ipm/ipm_options.h:14` — the options header's OWN
  usage example is `IpmOptions o = ipm_preset("funnel");`. There is no "funnel" preset; the five
  are `classic, filter_l1, soc_recovery_l1, soc_proximal, merit_l1`, and an unrecognized name
  throws `std::invalid_argument` [src✓ ipm_options.h:14, ipm_options.cpp:329-361]. The library's
  front-door example throws.
- **F2 (test defect, verified in source; confirm by running).**
  `tests/ipm/test_ipm_stop_reason.cpp` — `TheLagrangianMeritVariantAbsorbsUnevaluableTrials` and
  `TheL1MeritVariantAbsorbsUnevaluableTrials` (:1141-1147) set `optimize_line_search_mode` to
  kLagrangian/kL1 via `make_anchor_only_solver` (:374-400), which does NOT pin `acceptance_mode`
  [src✓]. Under the post-D1 default (kFilter) the lsmode value selects nothing (F4), so these
  tests run the GENERIC absorb path and never reach the `ls_lang`/`ls_l1` catch arms their comment
  (:1119-1126) says they target. They pass for the wrong reason. Fix: pin kClassicMerit in the
  helper or per-test.
- **F3 (stale comments, verified).** Three pre-D1 default comments in `src/ipm/ipm_solver.cpp`
  state the retired defaults as current: ~:1130-1132 ("Neutrality on the default (all-off) path ...
  ClassicMeritAcceptance ... ClassicAdaptiveGovernor"), ~:1173-1174 ("Default (classic_merit)
  builds ClassicMeritAcceptance"), ~:1213-1214 ("Default (classic_adaptive) builds
  ClassicAdaptiveGovernor") [src✓]. Same staleness in modern_merit.h:52-53 and
  funnel_acceptance.h:34-35 [inv §I.1]. Since D1 the defaults are kFilter/kMonitored.
- **F4 (dead selector on the live path, verified — the exemplar).** `generic_line_search` takes
  `lsmode` and never reads it [src✓ ipm_solver_globalization.cpp:1029-1099]; the shipped default
  `optimize_line_search_mode = kAugmentedLagrangian` is therefore inert on every default solve —
  a fact the D1 ledger states but the option's own documentation surface does not [inv §I.4].
  Either drop the parameter from the generic signature and re-document the option as
  classic-only, or implement per-variant generic behavior; today's shape invites exactly F2.
- **F5 (untested legal consent flag).** `never_monotone` is read nowhere but validation [src✓];
  no solve with it true exists anywhere in tests/bench [inv §I.3]. The guarded configuration
  (filter/funnel on an unsafeguarded governor) has never been executed under test.
- **F6 (evidence/source mismatch).** TU-3's result rows name trust-region growth options absent
  from this source (`kRatioByStepType`, `trust_region_growth_after_soc`, `..._ratio_max`,
  `..._on_step_limit`, `..._funnel_guard`) [inv §II.7; data RESULTS-TU-3.md:38-44] — the sweep ran
  a lever set this tree does not have. The §2.7 retire verdicts stand on "no label ships" but the
  negative evidence is clouded; reconcile before any re-admission.
- **F7 (unexercised supported combinations).** The presets are the declared "supported
  combinations" of the research tier, yet no preset but `filter_l1` is ever solved in tests, and
  the comparative figures in their comments ("12 of 17 …") come from the consumer project's suite
  with no in-repo reproduction artifact [inv §I.9, §V].
- **F8 (probe facts attached to the matrix).** At stock defaults the committed-rejected hole fires
  under both first-class acceptance strategies (filter 5/51 cells, funnel 7/51 — 3.5× more
  events); backtracks 2→20 removes it (+3 iters filter, −8 funnel); never-commit converts exactly
  those cells to kStalled; the P2 dirderiv correction is measurable but behaviorally inert on this
  battery; the refinement option is unrunnable on Accelerate [probe 2026-12-12]. Smoke scale —
  corpus confirmation pending (gap).
- **F9 (strategy seam not strategy-agnostic).** Six `dynamic_cast<FunnelStrategy*>` sites gate
  width-retraction, full-step and elastic-restoration rollback correctness to the one shipped
  strategy, and the `GlobalizationStrategy` base-class resume default re-initializes where every
  class comparator requires acceptability-or-contraction at switch-back [sqp-rep App C]. Cited
  from the SQP report, carried here because it is a MATRIX defect: the `make_strategy` selector
  offers a cell (custom strategy) whose semantics silently differ from the documented ones.
- **F10 (one KLV citation, two funnels, one proved asymmetry).** The IPM ships Uno-source funnel
  constants and the max-form width update; the SQP ships KLV-paper Table 1 and Eq.(13)
  [ipm 33; sqp 13; sqp-rep App A.7]. The max form can re-widen from outside the funnel; (13)
  cannot [lean klv_update_le_any, F2_run]. Any cross-engine funnel claim must say which funnel.
- **F11 (labeling obligations met, for the record).** The two in-source "EXPERIMENTAL/uncalibrated"
  and "pending a ruling" labels (`restoration_proximity`, `restoration_slack_reset`) are the
  owner-rule-1 compliant pattern; the kProbe half-sensitivity disclosure likewise. No value was
  found presented as stable while known non-optimal — the near-misses are F1 (a throwing example
  presented as the canonical usage) and F3 (stale default claims), both presentation defects
  rather than unlabeled-non-optimal shipping.
- **F12 (SQP driver, defect candidate: theory hypothesis not enforced; Linux source check
  2026-12-13).** With the PUBLISHED Kiessling–Leyffer–Vanaret paper in hand (Math. Prog. B 217:
  323-367 (2026), now in the papers store), the Linux check (hvb-data/tmp/qp-indep/s1v/
  source-check.md; code read at origin/m8 bcf77d151, byte-identical to da09b3813 for the files
  cited) settles what the funnel theory requires of the QP step: **Theorem 1 (h → 0) needs
  nothing from the step** — hven's judged steps meet its (16)/(17) tests, matching Lean's
  `KLV_theorem1` — but **stationarity (Lemmas 4/5, Theorem 2; inherited from
  Fletcher–Leyffer–Toint 2002 Lemma 5/Theorem 7) assumes the GLOBAL QP solution**, or per
  Remark 1 a step with predicted decrease at least the Cauchy step's. hven checks **no
  Cauchy-type condition on any offered step class**: `funnel.cpp:47-114` applies only the
  non-finite guard and eqs (8)/(10)/(11)/(12)/(13); `qp_inexact_acceptance.cpp:69-95` checks
  first-order readings, signs and curvature but no decrease; the failed-QP gate
  (`sqp_solver.cpp:10877-10890`) asks only `pred > 0` or "violation halves". Second, independent
  gap: **no start-of-major-iteration radius reset to a floor Δ°** (paper Algorithm 3; FLT
  Theorem 7 relies on it) — the radius only shrinks or conditionally grows, and
  `trust_region_min` is an exit floor, not Δ°. Consequence: with a convex QP every KKT point is
  global and the hypothesis holds automatically; with a nonconvex QP a certified LOCAL minimizer
  can carry NEGATIVE predicted reduction (smallest example: q(d) = −d − d²/2 on |d| ≤ Δ,
  1 < Δ < 2, at d = −Δ) and is then accepted as an h-type step — exactly the event FLT Theorem 7
  rules out. Disposition (lead, 2026-12-13): v0.2.0 docs claim h → 0 only; the Cauchy-decrease
  safeguard on every offered step (kOptimal, kInexact, failed-QP; Gould–Toint (2.24) form,
  nondecreasing in Δ), the Δ° reset, and the bounded-multipliers assumption are scheduled for
  v0.2.1 WITH Lean statements. Cross-refs: §2.1 defect candidates #31/#11 (same driver);
  formalization queue (stationarity-half hypotheses are formalized nowhere today — the Lean
  README lists Lemmas 2–4/Theorem 2 as future work with the QP step as a postcondition oracle).

---

## 5. Experimental register (v1) — every KEEP verdict, both engines

KO rows carry fields too (owner rule 2); for standing defaults P = "holds its evidence at the next
declared re-derivation", E = "standing corpus / the named event", R = "a default change is its own
declared event" unless stated. Abbreviated below; §1-§2 hold the full text.

| # | engine | value / lever | verdict | P (promotion criterion) | E (experiment) | R (removal on failure) |
|---|---|---|---|---|---|---|
| 1 | IPM | acceptance kFilter (default) | KO | entry-29/30 closed + D1 re-derivation holds | probe P1a→corpus, dirderiv fix battery | — (default) |
| 2 | IPM | acceptance kFunnel | KE | corpus parity w/ hole closed (PROVISIONAL: hb rows) + update-form decision [lean klv_update_le_any] | funnel label re-run post-backtracks decision; max-vs-(13) A/B | remove value if loses both families again |
| 3 | IPM | acceptance kMerit | KE | 1 solve test + 1 corpus label | add solve test; `ipm-acc-merit` label | retire kMerit + I.2 + merit_l1 if M9 sweep ships no label |
| 4 | IPM | merit_penalty kSinglePenalty | KE | rides #3 | rides #3 | rides #3 |
| 5 | IPM | merit_penalty kFlexible | KE | solve-level A/B vs #4 | fold into #3's label run | retires with #3 |
| 6 | IPM | governor kMonitored (default) | KO | measure deviations isolated | IPOPT-faithful measure variant + battery | — |
| 7 | IPM | governor kClassicAdaptive | KE | none sought (preset service) | — | retires with classic/merit_l1 presets |
| 8 | IPM | line-search kNone | KO | stall-detector compensation stays adequate | — | — |
| 9 | IPM | restoration kOff (default) | KO | survives the REGISTERED M8 one-field decision | the M8 l1_nested event (gated on STEENBRD diagnosis) | — |
| 10 | IPM | restoration kL1Nested | KE | wins the M8 decision w/ STEENBRD diagnosed | STEENBRD under non-condensed ref, then battery | preset-only or remove on loss; unrun window = escalation |
| 11 | IPM | restoration kProximalSwitch | KE | beats/complements #10 on the same battery | A/B inside the M8 event | remove value + soc_proximal preset |
| 12 | IPM | SOC count (opt-in) | KE | isolated flip battery win (class ships ON) | `max_soc=4` flip + battery | stays opt-in, negative recorded |
| 13 | IPM | watchdog (opt-in) | KE | isolated flip battery win | flip + battery (batch w/ #12) | stays opt-in |
| 14 | IPM | inertia kClassic (default) | KO | survives ladder-constants battery | class-values ladder battery | — |
| 15 | IPM | inertia kProximalRegularization | KE | a battery win on a named class | A/B inside #14's battery | remove mode; re-cut presets |
| 16 | IPM | barrier kLoqo (default) | KO | holdout halves run at next re-derivation | next declared event | — |
| 17 | IPM | barrier kProbe | KE | bound-pair fix + corpus label | pair fix + battery window | remove if unfixed by following window |
| 18 | IPM | step-length kEqMultPrimal (default) | KO | survives z-scaling experiment | ipm-rep item-13 batch | — |
| 19 | IPM | step-length kAllMinimum | KE | one corpus label row | next sweep roster | remove at sweep close if unlabelled |
| 20 | IPM | solve-phase kSolveEquations (default) | KO | in role | — | — |
| 21 | IPM | solve-phase kOptimize | KE | one solve test | cheap test add | drop enum value at next break window |
| 22 | IPM | pivot kTwoByTwo (default) | KO | survives IPARM-SURFACE sweep | labelled iparm sweep (§6-governed) | — |
| 23 | IPM | pivot kOneByOne | KE | a role in the iparm sweep | same sweep | drop IPM-level plumbing |
| 24 | SQP | FunnelStrategy (default) | KO | DC #31 resume ruling + DC #11 gate ruling land; sub-rules hold at re-derivation [sqp-rep F1-F4] | sqp-rep §2 experiments (resume counter/clamp; TRAIN sweep) | — |
| 25 | SQP | make_strategy open factory | KE | second supported strategy w/ dynamic_cast seams lifted [sqp-rep App C] | demand-driven | freeze to enum at a break window |
| 26 | SQP | qp_mode kWalk (default) | KO | in role | standing | — |
| 27 | SQP | qp_mode kSsn | KE | corpus cost win or named niche | `sqp-ssn` re-run after R1/R4 settle | demote to build-optional, then owner ruling |
| 28 | SQP | qp_mode kIpqp | KE | corpus win as main kernel | `sqp-ipm` re-run | retire enum value only; engine stays (kTier/ρ-pricing) |
| 29 | SQP | elastic rung kWalk (default) | KO | in role | — | — |
| 30 | SQP | elastic rung kTier | KE | show the win the M7 criterion demands | t3 vehicle on corpus | remove per standing shipped-OFF ruling |
| 31 | SQP | hessian kExact (default) | KO | in role | standing | — |
| 32 | SQP | hessian kLbfgsDamped | KO (capability) | progress to the hessian register's SNOPT target | the register's program (mind the n≤400 dense fact) | — |
| 33 | SQP | lbfgs sub-levers (4) | KE | swept inside the QN program | same | fold unused into constants |
| 34 | SQP | column_scaling kAuto (default) | KO | in role | standing | — |
| 35 | SQP | column_scaling kOff | KO (infra) | remains the restoration forcing | — | — |
| 36 | SQP | column_scaling kAlways | KE | a class where it beats gated auto | one sweep column | demote to test-only forcing |
| 37 | SQP | row_scaling=true | KE | a win for row-alone scaling | sweep column | fold into kAuto engagement |
| 38 | SQP | rest. curvature kModelThenRegularized (default) | KO | in role | standing | — |
| 39 | SQP | rest. curvature kModel | KO (infra: QN-mode de facto) | in role | — | — |
| 40 | SQP | TR growth kRatio (default) | KO | in role | standing | — |
| 41 | SQP | SOC on (default) | KO | in role | standing | — |
| 42 | SQP | max_restoration_escapes=3 | KO | ainf-v3 note's validation plan | that note's program | — |
| 43 | SQP | SsnSigmaRule kLadder (default) | KO | in role | standing | — |
| 44 | SQP | SsnSigmaRule kResidualArmed | KE | W3 ratification's own terms | add an armed SQP-level solve test; label run | per ratification |
| 45 | SQP | SsnHintRule kIterationZeroFree (default) | KO | in role | standing | — |
| 46 | SQP | SsnInfeasibilityRule kSymptoms (default) | KO | in role (Farkas re-derivation may move it) | standing | — |
| 47 | SQP | SsnInfeasibilityRule kFarkasGated | KE | the ORDERED 1e-4 re-derivation | that re-derivation | per ratification |
| 48 | SQP | IpqpBarrierInitialRule kFixed (default) | KO | in role | standing | — |
| 49 | SQP | IpqpBarrierInitialRule kComplementarity | KE | a2-mu0 note's criterion | its sweep | remove if M9 window ships no label |
| 50 | SQP | ws algebra kSchurBorder (default) | KO | in role | standing | — |
| 51 | SQP | ws algebra kRefactorize | KO (infra: retry rung R3) | in role | — | — |
| 52 | SQP | default-true boolean group (6 levers, §2.12) | KO | hold at next corpus re-derivation | standing corpus | revert = declared event |
| 53 | SQP | restoration_proximity | KE | a calibrated value with a win | calibration sweep | remove field |
| 54 | SQP | restoration_slack_reset | KE | the pending 2026-12 ruling | restoration-speed §5 data ruling | per ruling |
| 55 | SQP | elastic_witness_start | KE | a corpus cell that needs it | next elastic sweep | remove at following window |
| 56 | SQP | elastic_last_optimal_rung | KE | same | same | same |
| 57 | SQP | ssn_proximal_carry | KE | ratify it | next W3-style round | remove if unratified again |
| 58 | SQP | ssn_certify_from_face | KE | label win + QN caveat resolved | label re-run | remove with kSsn if tier retires |
| 59 | SQP | elastic_ladder_early_exit | KE | one corpus win | next sweep | remove unlabelled |
| 60 | SQP | crash_basis | KE | one corpus win | next sweep | remove unlabelled |
| 61 | SQP | qp_iteration_limit_retry | KE | one corpus win | next sweep | remove unlabelled |
| 62 | SQP | qp_failure_step=true (default) | KO (open DC) | gate variant keeps DALLASM, stops SPANHYD — or owner acceptance [sqp-rep 11] | three-option TRAIN sweep [sqp-rep §2] | flip default to false (comparator-faithful, one line) |
| 63 | SQP | warm_full_step=true (default) | KE | measured warm-chain major savings, no robustness regression [sqp-rep 21, F5] | on/off A/B over warm suite + tycho warm corpora | default false (doc specifies off-equivalence) |

Retire-candidates (not register rows; listed for the ledger): IPM — acceptance kClassicMerit
(tycho-pin-gated), line-search variant selector kAugLag/kLagrangian/kL1 (coupled to it),
step-length kEqualityMultipliersDual, kEqualityMultipliersMaximum, extended backtracks,
solve-phase kOptimizeWithoutObjective. SQP — restoration_curvature kRegularized,
TR growth kRatioOrFeasibilityStep, kAnyAccepted (both with the F6 caveat), SsnSigmaRule
kResidualAlways, SsnHintRule kWatchdog, ipqp_reseed_after_disproval.
**Register rows: 63 keeps (IPM 23, SQP 40). Retire-candidates: 12 rows (IPM 6, SQP 6).**

---

## 6. Gaps

- **Inherited not-verified** [inv §V; sqp §gaps]: test coverage is by grep + reading, not
  execution; whether a "solve" test reaches a rejection/restoration path is read from assertions.
  Golden-rig recipes grepped for option names only. `2026-08-26-hessian-approximation-register.md`,
  `2026-12-restoration-speed.md`, `2026-10-m7-w2-a2-mu0-design.md` cited by inputs, not read in
  detail; `m7-qn-design.md` not found by name. QP-engine internals (walk inertia gate, SSN/IPQP
  tiers) not read beyond headers. Inventory anchors are vs `7c1b1a086`; every anchor marked
  `[src✓]` was re-read by this pass, the rest inherit the docs-only-difference assumption.
- **hven-bench dependency.** The A4-0 per-label rows (notably `ipm-acc-funnel`'s verdict,
  `ipm-ls-*` detail) live in `hb:docs/w2-a4-*` — every verdict marked PROVISIONAL (register rows
  2, and the 1.5 retire's evidentiary detail) must be re-read against hven-bench before the
  register's next revision. Preset comparative figures have no in-repo reproduction (F7).
- **Confirm by running** (the two suspect tests and friends): (1) F2 — run the two merit-variant
  stop-reason tests with kClassicMerit pinned and confirm they then exercise (and still pass on)
  the `ls_lang`/`ls_l1` catch arms; (2) run one solve with `never_monotone=true` ×
  kClassicAdaptive × kFilter to execute the F5 cell once; (3) a kMerit end-to-end solve (register
  row 3's E) — these three are cheap and close the matrix's worst observation gaps.
- **F6 reconciliation**: identify which tree TU-3's growth-option rows ran against.
- **Probe scale**: all §F8 facts are a 51-problem Accelerate smoke battery; the corpus legs
  (CUTEst, MKL, arm5 refinement) are explicitly pending [probe 2026-12-12].

---

## Appendix — Formalization queue

Per owner rule 3: numbered, self-contained, ordered defect candidates → default-path →
non-default. Entries cover hven-original SELECTABLE mechanisms surfaced by this matrix. Not
duplicated here, referenced by their own numbers: the two IPM default-path defect candidates
(committed-rejected commit; Lagrangian directional derivative) = **IPM report entries 29/30,
Appendix A.1/A.2** — and the committed-rejected statement is now MECHANIZED: the commit fallback
is proved not sound under either strategy [lean T2_commit_not_sound, F2_commit_not_sound], the
Lagrangian-model error bound and (27b) failure are proved [lean T4_bounded_multipliers,
T4_27b_fails], and the per-strategy α_min repair facts are proved [lean alphaMin_pos,
funnelAlphaMin_nonpos_inside]. The SQP driver's hven-original statements = **SQP report Appendix B
F1-F11** (resume width growth F1/F2, failure-step funnel semantics F3, restoration-signature
fail-safety F4, full-step safety envelope F5, box invariance F6, signed-slack no-loss/witness F7,
open-relaxation price contamination F8, BCN/Oettli–Prager assumptions F9/F10, growth-rule
dominance F11). Queue entries below avoid all of those; where one abuts, it cites.

**Q1 [provable] — Extended-backtracks exhaustion commits an untested rung (defect-candidate
family; generalizes IPM report entry 29).**
Objects: divisor d > 1, internal trial budget m ≥ 1, external budget N ≥ 0; the backtracking
ladder tests α ∈ {d⁻ʲ} in increasing j, each internal loop returning, on exhaustion, the value one
division past its last tested rung; the extended link seeds each external call with the live α and
scales a copy of the direction so the callee's rungs continue the same geometric sequence
[src✓ watchdog.h:31-50].
Hypotheses: every trial is rejected; no other recovery link intervenes.
Conclusion: the set of TESTED step sizes is exactly {d⁻ʲ : 0 ≤ j ≤ m(1+N) − 1}, and the step
size COMMITTED on final exhaustion (via kAcceptAsIs) is d^(−m(1+N)), which is not in the tested
set. Hence for every finite (m, N) the mechanism violates the invariant "no rejected/untested
step is committed"; the extended link changes the exponent, never the property.
Lean hook: this is the existing `CapStep N r Fb`/`commitFb` model with N = m(1+N_ext) — the
unsoundness of `commitFb` is already proved for N = 2 [lean T2_commit_not_sound,
F2_commit_not_sound], and `capRun_invariant` shows any N with a SOUND fallback keeps the
invariant, so only the exponent arithmetic above is new.
Replaces: Wächter–Biegler Eq. (23) (α_min with restoration fallback), which the skeleton
deliberately omits (switching_acceptance.h:75-82).

**Q2 [provable] — Default step-length rule and its variants preserve strict interiority.**
Objects: current (s, λ, z) > 0 componentwise; direction (Δx, Δs, Δλe, Δλi, Δz); τ ∈ (0,1);
α_P = max{α ∈ (0,1] : s + αΔs ≥ (1−τ)s, bound distances likewise}, α_D the dual analogue over
λi and z [src✓ ipm_solver_globalization.cpp:925-961; barrier_math.h:57-73].
Hypotheses: the rule assigns block steps per §1.6 (default: x,s,λe ← α_P; λi ← α_D;
kAllMinimum: all ← min; kEqMultDual: λe ← α_D; kEqMultMax: λe ← max(α_P, α_D)); the backtrack
scalar α ∈ (0,1] multiplies the pre-scaled direction.
Conclusion: under all four rules, every variable protected by a fraction-to-boundary cap remains
strictly positive after the update (s⁺ ≥ (1−τ)·α-interpolated bound > 0, λi⁺ > 0, z⁺ > 0), for
every α ∈ (0,1]. Note what is NOT concluded: λe is unprotected by any cap, so kEqMultMax may
scale Δλe by a factor exceeding both caps — interiority holds (λe is unsigned) but no bound on
‖λe⁺‖ follows; this is the formal content of the §1.6 retire rationale.
Replaces: Ipopt's `alpha_for_y = primal` rule (the default's published anchor); the three
variants replace no published statement (uncited in source).

**Q3 [provable] — kNone acceptance totality starves the recovery gate; the stall detector is the
exact compensating rule (default-path for the kSolve stage).**
Objects: the mechanism of §1.5 with lsmode = kNone; the dispatch predicate
`should_dispatch_recovery(good, citer) = good ∧ ¬citer.accepted`; the detector state (window
W = 50, growth factor c = 1.25) with per-iteration violation v_k ≥ 0 and running best
b_k = min_{j ≤ k} v_j [src✓ ipm_solver_globalization.cpp:1011-1016; inv §III.2;
ipm 39 constants].
Hypotheses: lsmode = kNone on every iteration of a phase; the detector fires at iteration k iff
v_j ≥ c·b_j for the W consecutive iterations j = k−W+1..k.
Conclusion: (i) every step is marked accepted, hence the dispatch predicate is identically false
and no recovery link (SOC, extended, watchdog, restoration-via-ladder) can ever run in the phase;
(ii) the detector never fires on any trajectory with v_k nonincreasing, and fires within W
iterations of the first time the violation sits at or above c times the incumbent best for a full
window — so restoration remains reachable in the kNone stage iff a restoration mode is configured,
exactly as the code comment claims (ipm_solver.cpp:3901-3910).
Replaces: the W&B line-search/restoration coupling, removed wholesale in this stage (PSIOPT
heritage); the detector is hven-original.

**Q4 [provable] — Elastic penalty l1-exactness and the exact-penalty threshold (SQP default
path; completes [sqp-rep F7/F8]).**
The witness-feasibility and signed-slack no-loss claims are ALREADY QUEUED as [sqp-rep F7], and
the open-relaxation price identity |λ_j| = ρ as [sqp-rep F8] — referenced, not duplicated. What
remains for the matrix:
Objects: the augmented problem of elastic.h with slack column scaling σ_j = max(1, |residual_j|)
and slack objective coefficients ρ·σ_j, H extended by zeros [src✓ elastic.h:146-178].
Hypotheses: ρ > 0; relaxed rows as F7 defines them.
Conclusions: (a) at any augmented point, the slack objective term equals ρ·Σ_j σ_j s_j = ρ × the
l1 violation of the relaxed rows measured in ORIGINAL row units — the penalty is exactly
ρ‖violation‖₁ under the scaling, which is the identity every driver-side test is written against
(elastic.h's own stated intent); (b) (exact-penalty threshold) if ρ > ‖λ*‖∞ of the unrelaxed
QP's optimal multipliers, every elastic optimum has s = 0 and solves the unrelaxed QP — the
in-header ladder rationale, pinned by a fixture, stated here as the theorem it claims to be.
Replaces: SNOPT's elastic mode (Gill–Murray–Saunders): all rows relaxed, s⁺/s⁻ pair, persistent;
hven relaxes only violated rows, one signed slack, per-subproblem.

**Q5 [provable] — Elastic weight-exhaustion test (SQP default path).**
Objects: the final rung at ρ_max with violation bound v_f ≥ 0, predecessor bound v_p; the
predicate `exhausted(has_prev, v_p, v_f) = ¬has_prev ∨ |v_p − v_f| ≤ ε·max(1, v_f)` with
ε = 1e-3 [src✓ elastic.h:86-100].
Conclusion: the predicate is symmetric in the sign of the gain by construction; a real worsening
(v_f − v_p > ε·max(1, v_f)) and a real gain are both classified not-exhausted; and on any ladder
whose rung bounds are nonincreasing and bounded below, the final-rung predicate is monotone in ε
(enlarging ε can only add exhaustion verdicts). Model↔code assumption to discharge: "bound" is
the rung step's slack-plus-residual violation measure in original row units (Q4(b)'s quantity).
Replaces: SNOPT's unbounded tenfold weight escalation (no published termination predicate at the
cap; the symmetric tolerance is hven's, derivation recorded in-header).

**Q6 [provable] — Second-order infeasibility certificate, REFUTE soundness (SQP default path;
exact mode).**
Objects: h(x) = ‖cE(x)‖₁ + Σ_j max(0, cI_j(x)) on the box l ≤ x ≤ u; a point x̄ passing the
first-order restoration certificate; a critical direction d (box-feasible, h′(x̄; d) = 0); the
composite second directional derivative h″(x̄; d) as the signed/kinked combination of
q_k = dᵀ∇²c_k(x̄)d given in second_order_certificate.h [src✓ :17-31].
Hypotheses: cE, cI ∈ C² near x̄; the kink/violated-row classification at x̄ is exact; exact
Hessians (the EXACT tier).
Conclusion: if h″(x̄; d) < 0 for some critical d, then x̄ is not a local minimizer of h on the
box: for sufficiently small t > 0, h(x̄ + td) < h(x̄). (Hence an "escape" restart point with
strictly lower violation exists; each escape strictly decreases h, so with the escape budget
E = 3 the certification loop terminates after at most E restarts.)
Replaces: the class's practice of certifying local infeasibility on first-order restoration
stationarity alone (IPOPT/filterSQP/Uno); the composite-curvature refutation is hven-original
(design note ainf-v3).

**Q7 [provable] — Second-order certificate, PASS implication and the dimension-0 ruling (V3-7).**
Objects: as Q6; the single-multiplier reduced Hessian H = Σ_k m_k ∇²c_k(x̄) with m the phase's
stationary selector/prices; the critical cone C at x̄.
Hypotheses: m is a stationary multiplier for the h-problem at x̄; dᵀH d ≤ h″(x̄; d) for every
d ∈ C (the header's stated inequality, to be proved as part of the entry); exact tier.
Conclusions: (a) if dᵀH d ≥ −tol for all d ∈ C, then the second-order NECESSARY condition for
local minimality of h at x̄ holds in the max-over-multiplier-set sense to tolerance tol; (b) if
dim C = 0 (strong rows of full rank n), the condition holds vacuously and a PASS requires no
curvature information — first-order data suffice (the V3-7 ruling, both modes).
Replaces: nothing published (hven-original addition on top of W&B-style restoration);
model↔code assumptions: the cone construction (weak/strong row classification at margins
kSecondOrderPriceMargin, kSecondOrderConeTol) matches the mathematical C.

**Q8 [provable] — Watchdog revert restores a strategy-accepted state (non-default).**
Objects: the WatchdogRecovery wrapper: snapshot (XSL, bound duals z) taken at arming; trial
window of at most 3 relaxed iterations; revert writes the snapshot back, zeroes DXSL and sets
α = 0 [src✓ watchdog.h:188-260 and its scope note].
Hypotheses: "shortened iteration" = a dispatched full/forced rejection (the hven narrowing);
arming occurs after 10 consecutive shortened iterations; the snapshot is taken at a committed,
strategy-accepted iterate.
Conclusion: on revert, the solver state (x, s, λ, z) equals a previously strategy-accepted
iterate exactly, and the subsequent commit is a no-op (XSL += 0·DXSL); hence the watchdog-wrapped
method's set of committed iterates ⊆ {strategy-accepted iterates} ∪ {at most 3 relaxed-window
iterates per activation}, and every activation's relaxed excursion is erased unless one of its
iterates improved the merit proxy. Model↔code assumption: the bound-dual snapshot restores z
consistently with Σ (the header's own stated rationale).
Replaces: Chamberlain–Powell–Lemaréchal–Pedersen 1982 watchdog, whose "shortened iteration"
hven conservatively narrows (disclosed in-header; the narrowing is the hven-original part).

**Q9 [provable] — SSN residual-sized proximal rule (kResidualArmed/kResidualAlways,
non-default).**
Objects: residual norm r = ‖F‖∞ / f_scale with f_scale fixed at the start residual; exponent
p ≥ 1, constant c > 0; σ_LM = clamp(c·min(r, rᵖ), σ_init, σ_max); the applied σ = max(σ_LM,
ladder floor) at the single apply_sigma site [src✓ ssn_engine.cpp:190-200, 415-435].
Hypotheses: p ≥ 1 (shipped exponent 2); σ_init ≤ σ_max.
Conclusions: (a) σ_LM ∈ [σ_init, σ_max] always; (b) on r ≤ 1, σ_LM is nondecreasing in r (min =
rᵖ branch), so residual progress monotonically relaxes the damping; (c) under kResidualArmed the
rule is inert (σ = ladder value) on any solve whose ladder never arms — the hven "armed" variant
equals the ladder on easy solves and equals kResidualAlways after first arming; (d) the floor is
falsifiable only because the max is taken at one site (the in-code invariant).
Replaces: Levenberg–Marquardt residual sizing σ ~ c‖F‖ᵖ (the published form is the PROACTIVE
kResidualAlways; the armed gating is hven-original — and note the ratification adopted the
hven-original form and rejected the faithful one, §2.10).

**Q10 [provable] — Farkas-gated infeasibility exit is sound where the symptom rule is not
(kFarkasGated, non-default).**
Objects: QP rows Ax = b (E), Cx ≤ d (I), box; a dual increment y = (y_E, y_I, y_B) between the
window-reference and current duals; the exact Farkas condition: y_I ≥ 0, y_B sign-consistent
with its active bound sides, AᵀyE + CᵀyI + y_B = 0, and bᵀy_E + dᵀy_I + (bound terms) < 0.
Hypotheses: y satisfies the exact condition.
Conclusion: the QP's feasible set is empty (Farkas/Gale certificate of infeasibility) — an exit
fired by an exact certificate is never a false positive; whereas the kSymptoms conjuncts
(stalled residual window + diverging multipliers) are satisfiable by feasible QPs (exhibit: any
degenerate feasible QP whose duals are unbounded along a recession direction of the optimal
face), so the symptom rule admits false positives the gate removes. The approximate version
(tolerance 1e-4, the ordered re-derivation) weakens conclusion to: the residual of the Farkas
identity bounds the distance to a true certificate — the re-derivation's subject.
Replaces: the shipped symptom heuristic (hven-original); published anchor: Farkas' lemma.

**Q11 [provable] — The classic-merit secondary acceptance rule admits non-monotone cycles
(kClassicMerit, non-default, legacy).**
Objects: the acceptance predicate ACC(x, x⁺): merit(x⁺) < merit(x) OR
(f(x⁺) < f(x) AND (‖c(x⁺)‖₂ < ‖c(x)‖₂ OR ‖c(x⁺)‖∞ < ‖c(x)‖∞)), with merit as in ipm 32 and no
sufficient-decrease margin [inv §I.1; ipm 32].
Conclusion (existence statement for a formalizer): there exist smooth (f, c) and a pair x ≠ x′
with ACC(x, x′) and ACC(x′, x) — i.e., the secondary rule's lexicographic disjunction is not a
well-founded order, so an iteration accepting through it admits a 2-cycle with no quantity
monotonically decreasing; no Lyapunov function of (merit, f, ‖c‖₂, ‖c‖∞) certifies termination
of acceptance alone. (Convergence, where it occurs, must come from the step-generation side.)
Replaces: Armijo-type sufficient decrease (W&B (20) / standard merit line-search theory), which
the legacy rule predates; this is the formal content of the §1.1 retire rationale.

**Q12 [provable] — The validated option lattice (acceptance × governor × never_monotone) is
exactly as documented.**
Objects: A = {kClassicMerit, kMerit, kFunnel, kFilter}, G = {kClassicAdaptive, kMonitored},
n ∈ {false, true}; the validate() predicate V(a, g, n) = ¬(a ∈ {kFunnel, kFilter} ∧
g = kClassicAdaptive ∧ ¬n) ∧ ¬(n ∧ g = kMonitored) [src✓ ipm_options.cpp:294-314].
Conclusion: the valid set has exactly 10 of the 16 triples: the 8 with n = false minus the 2
{kFunnel, kFilter} × kClassicAdaptive pairs, plus the 4 with n = true ∧ g = kClassicAdaptive;
all five presets lie in it; and the two never-executed-under-test regions are precisely
{n = true} (F5) and {a = kMerit} × anything end-to-end (register row 3).
Replaces: nothing published (hven's own consent-flag construction); queued to make the matrix's
soundness boundary a checked artifact rather than prose.

— End of report. 12 formalization-queue entries (plus, by reference: IPM report entries 29/30,
SQP report F1-F11, and the already-mechanized Lean core at `lean-filter-linesearch` @ ed8932a26);
63 register rows; 12 retire-candidate rows.
