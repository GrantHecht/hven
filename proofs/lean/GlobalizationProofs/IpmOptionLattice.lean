import Mathlib

/-!
# IM-2: the validated option lattice (strat Q12)

Code pinned at `m8-api-round` @ f651ed1f8: `IpmOptions::validate`'s strategy-combination
guards (`src/ipm/ipm_options.cpp:294-316`):
* funnel/filter acceptance with the `kClassicAdaptive` governor is refused unless
  `never_monotone` opts in (the designed monotone safeguard would be missing);
* `never_monotone = true` with the `kMonitored` governor is refused (a direct contradiction).

The lattice: `IpmAcceptanceMode` (4: kClassicMerit, kMerit, kFunnel, kFilter;
`ipm_enums.h:106-115`) × `IpmBarrierGovernorMode` (2: kClassicAdaptive, kMonitored;
`:126-132`) × `never_monotone` (2) — 16 triples. Proved:
* `valid_card`: the valid set is EXACTLY 10 of the 16 (16 − 2 funnel/filter-adaptive-opt-out
  − 4 never_monotone-with-monitored);
* `presets_valid`: all five shipped presets (`ipm_solver_presets.h:61-131`: classic, filter_l1,
  soc_recovery_l1, soc_proximal, merit_l1) lie in the valid set.
The matrix's soundness boundary as a checked artifact.

## Code hypotheses

L1. The transcription: `Valid` below is `validate`'s two guards, and the preset triples are
    `ipm_solver_presets.h`'s fields, both at the pin. Other `validate` clauses (ranges,
    removed-enumerator refusals) constrain single options, not this lattice.
-/

namespace GlobalizationProofs

namespace IpmOptionLattice

/-- `IpmAcceptanceMode` (`ipm_enums.h:106-115`). -/
inductive Acc
  | classicMerit | merit | funnel | filter
  deriving DecidableEq

/-- `IpmBarrierGovernorMode` (`ipm_enums.h:126-132`). -/
inductive Gov
  | classicAdaptive | monitored
  deriving DecidableEq

/-- `validate`'s two strategy-combination guards (`ipm_options.cpp:294-316`), as the
characteristic function of the ACCEPTED set. -/
def valid (a : Acc) (g : Gov) (nm : Bool) : Bool :=
  !(decide ((a = Acc.funnel ∨ a = Acc.filter) ∧ g = Gov.classicAdaptive ∧ nm = false)) &&
    !(decide (nm = true ∧ g = Gov.monitored))

/-- The 16 triples of the lattice, listed. -/
def allTriples : List (Acc × Gov × Bool) :=
  [Acc.classicMerit, Acc.merit, Acc.funnel, Acc.filter].flatMap fun a =>
    [Gov.classicAdaptive, Gov.monitored].flatMap fun g =>
      [false, true].map fun nm => (a, g, nm)

/-- The listing is the whole lattice: every triple appears, exactly once. -/
theorem allTriples_complete : ∀ t : Acc × Gov × Bool, t ∈ allTriples ∧ allTriples.length = 16 := by
  intro t
  obtain ⟨a, g, nm⟩ := t
  cases a <;> cases g <;> cases nm <;> exact ⟨by decide, by decide⟩

/-- **Q12: the valid set is exactly 10 of the 16 triples.** -/
theorem valid_card :
    (allTriples.filter (fun t => valid t.1 t.2.1 t.2.2)).length = 10 := by
  decide

/-- **All five shipped presets are valid** (`ipm_solver_presets.h:61-131`): classic
(classic-merit, adaptive, false), filter_l1 (filter, monitored, false), soc_recovery_l1 and
soc_proximal (classic-merit, monitored, false), merit_l1 (merit, adaptive, false). -/
theorem presets_valid :
    valid Acc.classicMerit Gov.classicAdaptive false = true ∧
    valid Acc.filter Gov.monitored false = true ∧
    valid Acc.classicMerit Gov.monitored false = true ∧
    valid Acc.merit Gov.classicAdaptive false = true := by
  decide

/-- The two refusal families, as checked rejections: the funnel/filter-adaptive opt-out and the
never_monotone-with-monitored contradiction. -/
theorem refusals :
    valid Acc.funnel Gov.classicAdaptive false = false ∧
    valid Acc.filter Gov.classicAdaptive false = false ∧
    valid Acc.classicMerit Gov.monitored true = false ∧
    valid Acc.funnel Gov.monitored true = false := by
  decide

end IpmOptionLattice

end GlobalizationProofs
