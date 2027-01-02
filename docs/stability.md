# Stability: what a release may change

This page says which parts of hven's public surface a release may change, and how a change
reaches you. Each rule names the header, script or test that states or enforces it.

## Releases

hven's version is `MAJOR.MINOR.PATCH` (this is 0.2.4; `project()` in `CMakeLists.txt`
carries the version, with CHANGELOG.md's heading).

hven follows semantic versioning:
- While the version is 0.x, a minor release (0.x → 0.(x+1)) may contain breaking changes and a
  patch release may not. The one thing a patch release may change before 1.0 is the default
  value of a public option, below.
- From 1.0.0, a breaking change requires a new major version.

This page calls the release that may break things a **breaking release**: a minor release while
hven is 0.x, a major release from 1.0.0.

- **A breaking release** may change the public API. Changes are listed in
  [CHANGELOG.md](../CHANGELOG.md); the 0.2 changes are in [migration-0.2.md](migration-0.2.md).
- **A patch release** changes no public API and no stable layout. Until 1.0 it may change the
  default value of a public option, if [CHANGELOG.md](../CHANGELOG.md) lists the change with the
  old and the new value; an infinite default that is only spelled differently is no change. It never
  adds, removes, renames or reorders an option, type, signature, enumerator or member
  (`scripts/check_patch_surface.sh`). Every header under `include/hven/` outside
  `experimental/` and `detail/` must be unchanged except in its comments, its declared default
  values and its declared description texts, and so must the options-dump fixtures; the released ABI manifests must be unchanged.
  A default change is declared in `tests/compat/declared_default_changes.txt` (header, member, old
  and new value, and the member's options-dump line); the script refuses a default change that is
  not declared, a declaration the range does not contain, and a declared member the CHANGELOG
  section does not name.
  A patch may also correct the description text of an entry in a stable header's table (today the
  counter tables of `core/solver_counters.h`), if `tests/compat/declared_text_changes.txt` declares
  it (header, table, entry, sha256 of the old and the new text). The script accepts only a field it
  can tell is a description: names, keys, types, order and layout may not change. The CHANGELOG
  need not list such a correction.
  A line may be added to a stable header only if `tests/compat/declared_header_additions.txt`
  declares it (header, the line, a reason); that file says which lines may be declared.
  `scripts/check_patch_compat.sh` accepts the earlier release's consumer failing only on exactly
  the declared defaults (the library's new value against the old one compiled into the object);
  every other check of that consumer, the layout and the symbols must still pass. An object compiled against an earlier
  patch's installed headers must link against the later `libhven.a` (which from 0.2.3 on needs
  `libhven_lusol.a` after it; the CMake package names it) and behave as the later
  release documents (`scripts/check_patch_compat.sh`, which runs `tests/compat/consumer.cpp`).
  The ABI manifest (`scripts/abi_manifest.sh`, `tests/compat/abi_layout.cpp`) records the size and
  alignment of the stable types, the offset of every `IpmOptions` and `SqpOptions` field, and the
  offset of every counter field, core and diagnostics. A patch must reproduce the pinned build
  conditions and base layout lines and keep every base symbol. Saved manifests for `v0.2.0`,
  `v0.2.2`, `v0.2.3` and `v0.2.4` are in `tests/compat/manifest/`. The checker looks for the file in
  the base tag first, then in the current checkout. `v0.2.1` has no saved manifest, so the checker
  generates it from the base build with that tag's script.

Exempt from both rules:
- anything in `hven::detail` or under `include/hven/detail/` (internal);
- the experimental surface below. It is outside the compatibility promise: it may change or be
  removed in any release, including a patch release, and a removed key is refused by name.

A changed default reaches you differently depending on how your program was built. A default is
a member initializer in a public header, so an object compiled against an older release's headers
keeps the old values of the members whose default changed, while the library's experimental keys
(which read their defaults at run time) take the new ones; the mix is not a configuration the
release was measured in. Recompile against the new release's headers to get the whole new default,
or set the old values (CHANGELOG.md gives them) to keep the old behavior. The 0.2.1 interior-point
search is the first case: `barrier_initial` (1e-3 to 0.1), `advanced.restoration_mode` (kOff to
kL1Nested) and `advanced.max_second_order_corrections` (0 to 4) change default, with its
experimental keys.

Everything else has one of three tiers:

| Tier | What it covers | What may change it |
| --- | --- | --- |
| stable | the user option fields, the core counters | Changes only at a breaking release, and every change is listed in that release's migration guide. A patch release may change an option's default value, listed in the CHANGELOG with the old and new value. |
| advanced / diagnostic | the advanced option blocks, the diagnostic counter blocks | May change at any breaking release without a deprecation period; never changes in a patch release, except that an option's default value may (CHANGELOG), and the layout is fixed within a patch series. |
| experimental | the string-keyed registry options, the nested experimental counter store | Outside the compatibility promise: may change or be removed in any release, including a patch release; a removed key is refused by name. |

The advanced / diagnostic tier differs from the stable tier in its commitment, not in which
releases may change it: a stable change gets a migration note, and an advanced or diagnostic change
does not.

## Options

Each option has a tier, shown in [options-reference.md](options-reference.md) and in
`OptionInfo::tier` (`include/hven/solver/options_reference.h`):

| Tier | Where | `OptionTier` |
| --- | --- | --- |
| stable | every field outside `advanced` and `experimental`, `common.` included | `kUser` |
| advanced | `advanced.`, `advanced.ipqp.` | `kAdvanced` |
| experimental | `experimental.` | `kExperimental` |

### Experimental options

- Experimental keys live in each options struct's `experimental` member, an `ExperimentalOptions`
  container (`include/hven/solver/experimental_options.h`). Only keys you set are stored, and a
  default options value prints no experimental line in `dump_options`
  (`ExperimentalOptions.TheDefaultOptionsDumpPrintsNoExperimentalLine`).
- You name a key by its string (`o.experimental.set("qp.converged_refinement", "true")`) or
  through the typed tags of `<hven/experimental/options.h>`. The umbrella `<hven/hven.h>` does
  not include that header: including it is the opt-in.
- A tag carries only the key's identity. Defaults, ranges and liveness come from the library at
  run time, so an object built against older headers gets the running library's defaults and
  refusals (`include/hven/experimental/options.h`).
- An unknown, removed or retyped key, a value of the wrong type and a value out of range each
  throw `std::invalid_argument` naming the key. A key set on the engine it does not apply to is
  refused by that engine's `validate()` (`include/hven/solver/experimental_options.h`).
- Key ids are append-only and never reused, and tag names are never reused. A removed key's id
  moves to the library's tombstone table (`include/hven/detail/core/experimental_registry.h`), and
  `removed_experimental_options()` lists the tombstones (`options_reference.h`).
- Every live key records the release that added it. In 0.2.0 every key's `since` is `"0.2.0"`, and
  no non-experimental row has one. Those six keys are SQP-scope. 0.2.1 adds three SQP-scope keys,
  `sqp.trust_region_reset` (id 19), `sqp.trust_region_shrink_to_step` (id 22) and
  `qp.restore_face_before_pricing` (id 26), and the interior-point engine's first seventeen,
  `ipm.line_search_alpha_min`, `ipm.acceptance_reset_on_free_mu`,
  `ipm.perturbed_pivot_curvature_test`, `ipm.barrier_model_slope`, `ipm.unit_multiplier_start`,
  `ipm.free_mu_sigma_min`, `ipm.slack_multiplier_clamp`, `ipm.primal_divergence_test`,
  `ipm.undamped_bound_multiplier_step`, `ipm.slack_reset_rule`, `ipm.monotone_barrier`,
  `ipm.published_inertia_correction` (ids 7 to 18), `ipm.relax_inequality_rows` (20),
  `ipm.gradient_scaling` (21), `ipm.published_multiplier_estimate` (23), `ipm.step_residual_test`
  (25) and `ipm.filter_augment_above_theta_min` (27), all with `since` `"0.2.1"`; id 24 was never
  assigned. 0.2.3 adds three SQP-scope keys, `sqp.certify_second_order` (id 28),
  `sqp.relative_optimality_test` (id 29) and `sqp.active_set_kernel` (id 30), and the
  interior-point key `ipm.violation_limit_factor` (id 31). 0.2.5 adds the SQP-scope keys
  `sqp.first_violation_limit` (id 32) and `sqp.estimate_initial_multipliers` (id 33). The stored default of
  `sqp.active_set_kernel` is false, but an unset key lets the solver choose, and it chooses the
  kernel wherever `true` would be accepted ([known-limitations.md](known-limitations.md), entry
  42). 0.2.3 removes
  `sqp.restoration_slack_reset` (id 4), `sqp.restoration_proximity` (id 5),
  `sqp.row_scaling_power_of_two` (id 6) and `sqp.trust_region_reset` (id 19). The test
  `ExperimentalOptions.TheExperimentalInfoRowsAndTheTombstonesAreTheRegistrys`
  (`tests/solver/test_experimental_options.cpp`) checks these exact lists.

### Removed enumerator values

An option enum is an input, so a removed enumerator's integer is never reused and the remaining
values are never renumbered. A stored integer from an older release must never quietly select a
different algorithm (`RemovedEnumerator` and `EnumHoles<E>`,
`include/hven/detail/core/options_registry.h`). A removed value in the middle of an enum is a
declared hole. `validate()` refuses it with a message naming the field, the integer, the removed
enumerator, the release that removed it, the replacement, and `docs/migration-0.2.md`
(`throw_removed_enumerator`, `src/solver/option_enum_names.cpp`). The 0.2.0 holes:

| Enum | Integer | Was | Use instead |
| --- | --- | --- | --- |
| `IpmSolvePhaseMode` | 1 | `kOptimizeWithoutObjective` | `kSolveEquations` or `kOptimize` |
| `SqpRestorationCurvature` | 1 | `kRegularized` | `kModelThenRegularized` or `kModel` |

A value removed from the end of an enum leaves no hole: its integer is simply past the last value,
and `validate()` refuses it as out of range, naming the field. `IpmStepLengthRule` 2 and 3 and
`SsnSigmaRule` 2 are refused this way. The `ValidateRefusals.IpmEveryRefusablePath` and
`ValidateRefusals.SqpEveryRefusablePath` rows (`tests/solver/test_validate_refusals.cpp`) check
both kinds of refusal and the message's wording.

## Counters

Each engine's counters have three tiers (`include/hven/core/solver_counters.h`;
[counters-reference.md](counters-reference.md) lists every counter by tier):

- **Core** (stable tier). The direct fields of `IpmCounters`, `SqpCounters` and `QpCounters`. A
  core counter changes only at a breaking release, and every change is listed in that release's
  migration guide ([counters.md](counters.md)).
- **Diagnostics** (diagnostic tier). The nested `diagnostics` block (`counters.diagnostics.<name>`; the STABILITY
  paragraph on `QpDiagnosticCounters`, `SqpDiagnosticCounters` and `IpmDiagnosticCounters`):
  - The block may change, with members added, renamed or removed, at any breaking release
    without a deprecation period.
  - It never changes in a patch release: the layout is fixed within a patch series. The ABI manifest records the offset of every member
    (`tests/compat/abi_layout.cpp`), and a patch release must reproduce it exactly
    (`scripts/check_patch_compat.sh`).
  - The experimental counter store nested in it keeps its fixed layout. Which counters it holds
    follows the experimental tier (next item).
  - Trace consumers must tolerate added and missing keys in the trace's two extensible regions,
    `solve.end.counters` and `iter.diagnostics` (below).
- **Experimental** (experimental tier). The `ExperimentalCounters` store at `counters.diagnostics.experimental`
  (`include/hven/core/experimental_counters.h`):
  - The store's own layout changes only at a breaking release; its capacity is
    `kExperimentalCounterSlots`.
  - The counters in it are outside the compatibility promise: they may change or be removed in any
    release, including a patch release.
  - Name a counter through the tags of `<hven/experimental/counters.h>` (the opt-in) or by name.
    An unknown or removed counter throws `std::invalid_argument` naming it.
  - Only counters the solve wrote are emitted. A live counter that was not written reads 0, and
    `written<K>()` tells the two apart.

## The QP second-order report

The second-order report of the QP subproblems
([qp-subproblems.md](qp-subproblems.md#second-order-evidence)) has two tiers:

- **Stable:** `enum class QpSecondOrder`, its four enumerators and their `to_string` spellings
  (`certified`, `convex`, `indicated`, `unverified`); `SqpIterationInfo::qp_second_order` and its
  trace key `iter.sqp.qp_second_order` (in the v1 freeze); `SolveRecord::second_order`. A new
  enumerator is a breaking change: a later release that produces `kCertified` uses the one that
  exists.
- **Diagnostic:** the provenance -- `QpSecondOrderDiagnostics` and every type it holds
  (`QpFormulation`, `QpConvexityBasis`, `QpIndication`, `QpIndicationMatrix`,
  `QpIndicationDiagonal`, `QpInertiaCounts`), their members, enumerators and spellings;
  `SqpIterationDiagnostics::qp_second_order_diagnostics` and its trace key;
  `SolveRecord::second_order_diagnostics`; and the four counters
  `counters.diagnostics.qp_second_order_{certified,convex,indicated,unverified}`. The provenance
  vocabulary is expected to grow with a certifying QP kernel, at a breaking release.

## The machine trace

The JSON-lines trace carries its schema version in every line (`"v": 1`), and a reader rejects any
other value. [trace-schema-v1.md](trace-schema-v1.md) is the schema, and its sections 5 and 6 are
the rules:

- Within v1 the trace may only gain a new record, a new trailing key in a record or block, or a
  new enum value. Each is declared in the schema's freeze table. Any other change (a rename, a
  removal, a retype or a change of meaning) is v2.
- A reader ignores unknown keys and unknown records, does not rely on key order, and keeps a
  default arm on every enum switch.
- Two objects are extensible regions outside the freeze (the schema's section 6.1):
  - `solve.end.counters` follows the counter tiers above: core keys are stable tier,
    `diagnostics` keys diagnostic tier, and `diagnostics.experimental` keys experimental tier.
  - `iter.diagnostics` keys may change at any breaking release, never in a patch release, and
    always with the matching change to `IpmIterationDiagnostics` or `SqpIterationDiagnostics`.

  Inside both regions a reader tolerates added and missing keys: it ignores an unknown key and
  treats a missing key as absent.
- `v` stays 1. The freeze is tagged at v0.2.0, and any later change outside the two regions is v2.

The golden streams a reader can test against are
`tests/trace/golden/trace_v1/{ipm_complete,sqp_complete,ipm_aborted}.jsonl` (`TraceV1Fixtures.*`).
