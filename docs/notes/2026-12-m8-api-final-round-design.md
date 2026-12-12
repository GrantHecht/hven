# M8 final API round: the design (experimental options, O1-O5, the round plan)

Status: DESIGN for the final API round before v0.2.0. Nothing in this note changes code. Base:
`origin/m8` at `f5a55bc7e`. Input: `docs/notes/2026-12-m8-api-final-round-inventory.md` (the
inventory, at `4e4100ac7`), refreshed in section 1. Every owner decision this note implements is
already made (O1-O5 and the versioning rule, section 0); the decisions that are still open are
in section 12, each with a recommendation. One pending ruling (whether the two QP options flip
their default in M8) is carried as two branches, A and B, written out where they differ
(section 10).

The note is written so an implementer can execute it without making a design decision. Where a
choice was available, the note makes it and gives the reason in one line.

---

## 0. The binding inputs

- **O1.** A small public enum on the QP solution says why a solve ended `kInexact`. It comes with
  standalone documentation. Documentation is where users look to understand everything about the
  API, and a user must never have to read source. A docs site comes later, so the pages are written
  to be lifted into it unchanged.
- **O2.** Experimental switches are removed or hidden from the stable option structs. A typed
  experimental-options interface is built into the API for options added between major revisions.
  The API is not considered stable after M8 (pre-1.0), but it should be closer.
- **O3.** Counters are split into a stable core and an explicitly unstable diagnostics block. The
  block may be removed in a future release, but not now.
- **O4.** Trace keys are renamed. The trace's counters block is unfrozen.
- **O5.** A trace row contains the iteration callback's per-engine block (the stable subset) plus a
  separate diagnostics member. The shape is the same for IPM and SQP.
- **Versioning.** M8 ships as v0.2.0. A minor release may change the API; a patch release may not.
  v0.2.1 must be able to add experimental options with no public API change. The examples are the
  QP pair `metric_free_independence` / `independence_sigma_tol` (branch `qp-indep`), and possibly
  `converged_refinement` / `strict_row_certificate` if their default flip is deferred. **Hard
  requirement:** adding, changing or removing an experimental option must not change the stable
  API surface, the stable ABI, or the layout of the stable option structs.

The hard requirement also reaches the counters. `qp-indep` adds 26 `QpCounters` fields beside its
two options (`origin/qp-indep` `8ee5089f5`, `include/hven/core/solver_counters.h` +55 lines). If
those counters were struct fields, v0.2.1 would move the layout of `QpCounters` and `SqpCounters`.
Section 2.9 gives experimental options a counter store whose layout does not move.

---

## 1. The inventory, refreshed against `f5a55bc7e`

### 1.1 What changed since `4e4100ac7`

`git diff --stat 4e4100ac7..origin/m8 -- include/hven ':!include/hven/detail'` touches two files:
`core/solver_counters.h` (+13 / -16) and `qp/qp_types.h` (+8 / -7). The landed changes come from
PR #40 (qp-fallback-removal, `bf473a1aa`). PR #39 (cp1-v3) and `f5a55bc7e` (a test) touch no
public header.

| change | effect on the inventory |
|---|---|
| `QpCounters::one_step_fallbacks`, `one_step_fallback_verdicts` removed | C12's two † rows are done. `QpCounters` goes from 168 to 166 fields. Appendix C's two rows are obsolete. |
| `QpOptions::converged_refinement`: the fallback walk is gone (doc only) | B18 is unchanged. The option no longer arms a second walk. |
| `QpOptions::strict_row_certificate`: the gray exit now returns `kInexact` with reason `row_gray` instead of `kNumericalError` (behaviour under the option; registry doc string changed) | B18 is unchanged. `kInexact` is now reachable from one more exit, which O1's reason enum must name (section 3). |
| `optimal_row_gray_exits`, `dead_end_*`, `ascent_refusals`, `terminal_cert_reads` docs | Doc only. |

**A correction to the brief.** The QP certificate contract (`QpStatus::kInexact`,
`detail::TerminalCertificate`, `QpSolution::bound_exports`; PR #38, `a01a53032`) did NOT land after
the inventory: `a01a53032` is an ancestor of `4e4100ac7` (checked with
`git merge-base --is-ancestor`). The inventory already covers it in B8, C6, C11 and §1.4. What has
changed for it since then is the owner's O1 decision, which replaces the inventory's recommendation
(b) with a public reason enum (section 3).

### 1.2 Pending, not on m8: `qp-indep` (`origin/qp-indep` `8ee5089f5`)

- Two `QpOptions` fields: `metric_free_independence` (bool, default false) and
  `independence_sigma_tol` (double, 1e-6). Their headers already say "provisional in name and place
  (it moves to the experimental-options interface at the API round)".
- 26 `QpCounters` fields: `indep_tests` ... `indep_farkas_refusals`.
- Two QP dump tokens, `mfi`, `mfit`.
- A validator line, and re-observed sizeof pins (`QpOptions` 96 → 112, `SqpOptions` 784 → 800).

That diff is the proof that today's machinery fails the hard requirement.

**Sequencing change.** The inventory said the round runs after `qp-indep` lands. That is
superseded. `qp-indep` now lands **after** the round's interface commit (step 7 in section 11), as
two experimental keys and 26 experimental counters, so it is a patch-compatible change (v0.2.1). It
does not touch `QpOptions` or `QpCounters`.

### 1.3 Verdict changes against the inventory

| inventory row | inventory verdict | this design |
|---|---|---|
| B8 (`kInexact` doc) | owner O1 | `QpInexactReason`, public (section 3) |
| B12c `row_scaling_power_of_two` | move to the advanced tier | **experimental key** `sqp.row_scaling_power_of_two` (section 2.12) |
| B15b `restoration_slack_reset` | owner O2 | **experimental key** `sqp.restoration_slack_reset` |
| B17 / C9 QPD arms | remove | **remove** (open question Q1 offers the experimental alternative) |
| B18 `converged_refinement`, `strict_row_certificate` | move to a `detail` testing struct | **experimental keys**. The default depends on the flip ruling (section 10). |
| B19 / C10 witness reading and its 26 counters | move to `detail` | **experimental key** plus 26 **experimental counters** |
| C3 PF-2b backend-solve counters | diagnostics | diagnostics (O3). Names kept. |
| C11 terminal-certificate counters | owner O3 | diagnostics, nested as `terminal_certificate` (section 4) |
| (new) `SqpAdvancedOptions::restoration_proximity` | not in the inventory | **experimental key**: its own doc says "EXPERIMENTAL and uncalibrated: no value is recommended" |
| (new) `IpmLinearOptions::max_dense_dimension`, `SqpLinearOptions::max_dense_dimension` | not in the inventory | **remove** (see below) |

The two `max_dense_dimension` fields are a reserved slot in a stable struct: they accept only
`unset` and refuse every engaged value. The experimental interface is the mechanism that makes such
reservations unnecessary. A caller threshold for `kAuto`, if one is ever wanted, arrives first as an
experimental key. `linear::SymmetricFactor::Options::max_dense_dimension` is a real capability of
the factor layer (B22a), and it stays.

---

## 2. The experimental-options interface

### 2.1 Requirements

1. **R1. Typed.** The owner asked for typed. A C++ caller names an experimental option by a type
   and gets compile-time checking of both the name and the value type.
2. **R2. Layout neutrality.** Adding, changing or removing an experimental option changes no stable
   header, no `sizeof` of a stable option or counter struct, and no default options dump.
3. **R3. Loud refusal.** An unknown or removed name throws `std::invalid_argument` naming the key,
   and for a removed key what replaced it. A value that is out of range, of the wrong type, or set on
   the wrong engine also throws. Nothing is ever silently ignored.
4. **R4. One registry.** One registry drives validation and range metadata, the options dump, the
   generated reference (`options-reference`), `ipm_option_info()` / `sqp_option_info()`, and the
   future Python bindings, as the existing tables already do for the stable options.
5. **R5. No hot-path cost.** The engine reads a plain struct, resolved once per solver
   construction or `set_options()` call.
6. **R6. A documented lifecycle.** The note states how an experimental option is added, changed,
   flipped, graduated and removed, and what the stability promise is.

### 2.2 Prior art

Sources are the projects' documentation, read for this note on 2026-12-11. No source code of any
listed project was read.

| system | mechanism | typed? | unknown name | "unstable" marking | graduation / removal |
|---|---|---|---|---|---|
| **IPOPT** ([options](https://www.coin-or.org/Ipopt/OPTIONS.html)) | string-keyed registry (`OptionsList`), each option registered with a type, range and doc; `ipopt.opt` file | typed per option, set by string | an error at set time (the documented options are the registered ones) | "Options that should be modified by expert users only are marked as *advanced*"; hidden from the printed list unless `print_advanced_options yes` | none stated; options are renamed between versions with release notes |
| **HiGHS** ([options](https://ergo-code.github.io/HiGHS/dev/options/intro/)) | `setOptionValue(name, value)`, typed bool/int/double/string, ranges per option; options file | typed per option, set by string | the setter returns an error status | an "advanced" flag on the option record (the docs pages do not show it) | none stated |
| **OSQP** | a plain C struct `OSQPSettings`; Python `update_settings(**kw)` | typed fields | Python rejects an unknown keyword | none | a new setting is a new struct field, so the layout moves on every addition |
| **Ceres** ([solving](http://ceres-solver.org/nnls_solving.html)) | a plain struct `Solver::Options`, checked by `IsValid(std::string*)` | typed fields | n/a (a compile error) | doc text only | the struct's layout moves on every addition |
| **SCIP** | hierarchical string parameters (`limits/time`), typed bool/int/longint/real/char/string with ranges; each parameter carries an `isadvanced` flag; settings files | typed, by string | the setter returns `SCIP_PARAMETERUNKNOWN` | the advanced flag, hidden from the default help | renamed parameters are listed in release notes |
| **Knitro** (documentation only) | integer parameter ids (`KN_PARAM_*`) plus by-name setters (`KN_set_int_param_by_name`); options file | typed per id | an error return | some options documented as advanced | release notes |
| **Abseil flags** ([guide](https://abseil.io/docs/cpp/guides/flags)) | `ABSL_FLAG(type, name, default, help)`, read with `absl::GetFlag` | typed | "a fatal error to specify a flag on the command-line that has not been defined", unless `--undefok` | none | `ABSL_RETIRED_FLAG` keeps a removed flag parseable: it "Emit[s] a complaint, but don't terminate" when accessed by name, and its value is inaccessible |
| **Rust feature gates** ([unstable book](https://doc.rust-lang.org/unstable-book/)) | `#![feature(name)]` per crate, nightly compiler only (error E0554 on stable) | n/a | an error for an unknown feature | the whole gated surface is unstable; each feature has a tracking issue | stabilization removes the gate (a declared, already-stable feature draws a lint); a removed feature is error E0557 |
| **Vulkan / OpenGL extensions** | named extensions with vendor and status prefixes (`VK_KHR_`, `VK_EXT_`, `VK_NV_`; provisional extensions behind `VK_ENABLE_BETA_EXTENSIONS`), enabled explicitly at device creation | typed entry points and structs | `VK_ERROR_EXTENSION_NOT_PRESENT` | the prefix *is* the status | promotion to core drops the suffix, and the old name stays as an alias |
| **Kubernetes feature gates** ([feature gates](https://kubernetes.io/docs/reference/command-line-tools-reference/feature-gates/)) | `--feature-gates=Name=true` | bool | an unrecognized gate is an error | stages: Alpha ("disabled by default ... may be dropped at any time without notice"), Beta ("usually enabled by default"), GA ("always enabled; you cannot disable it") | GA locks the gate on; the gate is then retired, and a removed-gates page lists it |
| **scikit-learn** ([sklearn.experimental](https://scikit-learn.org/stable/api/sklearn.experimental.html)) | `from sklearn.experimental import enable_halving_search_cv`, an explicit import that turns a feature on | n/a | an import error | "experimental ... aren't subject to deprecation cycles. Use them at your own risks!" | on graduation the enabling import becomes a no-op |

**What hven takes:**

- From IPOPT, HiGHS and SCIP: one registry carrying type, range and doc, with generated
  documentation (hven already has this for its stable options).
- From IPOPT, HiGHS, SCIP and Knitro: a by-name setter for tools and files, alongside typed access.
- From Rust and scikit-learn: an explicit opt-in step in code. Here it is including
  `<hven/experimental/options.h>`, a header the umbrella does not include. The stated promise is
  that experimental features are outside the deprecation rules.
- From Vulkan and Rust: the layer prefix in every name, and promotion that keeps the words.
- From Kubernetes: a written lifecycle, with "default may flip" as an explicit stage.
- From Rust E0557 and Kubernetes' removed-gates page: removed names stay known, so they can be
  refused with a reason.

**What hven does better:**

1. **Typed and by-name over one registry.** IPOPT, HiGHS and SCIP are by-name only, so a typo is a
   runtime error. OSQP and Ceres are typed only, so every addition moves the struct layout. hven
   gives C++ callers compile-time names and types and gives tools a by-name path, and both go
   through the same validation.
2. **Removed names are refused, never tolerated.** Abseil's retired flags parse and then only
   complain. hven throws, with the replacement in the message.
3. **Additions are layout-neutral by construction.** No surveyed C or C++ library with typed
   options gets this: OSQP and Ceres move the layout on every new setting.
4. **Experimental counters are part of the design.** No surveyed system puts the statistics an
   experimental feature produces behind the same mechanism, so adding a feature drags its
   statistics into the stable result.
5. **The record is reproducible.** An explicitly set experimental key prints in the options dump,
   and the dump spelling is the accepted by-name input, so a dumped run can be replayed exactly.

### 2.3 The decisions

| # | decision | one-line reason |
|---|---|---|
| E1 | The container is a stable value type, `hven::ExperimentalOptions`, held as the last member `experimental` of `IpmOptions` and `SqpOptions`. | One `std::vector`-sized member: its `sizeof` never depends on the key set (R2). |
| E2 | Keys are tag types in `hven::experimental`, in `<hven/experimental/options.h>`, outside the stable surface. | Typed names (R1). Removal is a compile error (R3). The include is the opt-in. |
| E3 | Access is typed (`set<Key>(v)`, `get<Key>()`) and by name (`set("qp.x", "true")`). | Typed for C++, by name for tools, files and bindings. One code path validates both. |
| E4 | Unknown, removed (tombstoned), wrong-type, out-of-range and wrong-engine keys throw `std::invalid_argument` at `set` (name, type, range) or at `validate` (engine, cross-field). | R3. Errors surface at the line the caller wrote. |
| E5 | Only explicitly set keys are stored and printed. A key set to its default value is still stored and still printed. | The default dump is invariant under additions (R2). An explicit setting survives a later default flip. |
| E6 | Engines resolve the container once, into `detail::{Qp,Sqp,Ipm}Experimental` plain structs, at construction and at `set_options()`. | R5: per-iteration code reads a `bool`, as it does for any option today. |
| E7 | A key is named `<layer>.<words>` (`qp.`, `ipqp.`, `ssn.`, `sqp.`, `ipm.`), with rule O wording, and the tag is `<Layer><Words>`. | The name is the one it would graduate under, so graduation is a move, not a rename. |
| E8 | Experimental counters live in a fixed-capacity slot store, `ExperimentalCounters`, inside each counters struct's diagnostics block. | Adding a counter uses a slot and moves no layout (section 2.9). |
| E9 | The stability promise is: an experimental key may change or be removed in any release, a patch included. A removed key stays as a tombstone until 1.0. | Patch releases can carry research, and users get a clear error rather than a silent drop. |

### 2.4 Public shape

**`include/hven/solver/experimental_options.h`** (stable surface: the container, not the keys):

```cpp
namespace hven {

/// The value of one experimental option. An enum-typed key is carried as its integer value.
using ExperimentalValue = std::variant<bool, std::int64_t, double>;

/// A key type from <hven/experimental/options.h>.
template <class K>
concept ExperimentalOptionKey = requires {
    typename K::value_type;
    { K::id } -> std::convertible_to<std::uint32_t>;
    { K::name } -> std::convertible_to<std::string_view>;
    { K::default_value } -> std::convertible_to<typename K::value_type>;
} && (std::is_same_v<typename K::value_type, bool> || std::is_same_v<typename K::value_type, Index> ||
      std::is_same_v<typename K::value_type, double> || std::is_enum_v<typename K::value_type>);

/// Options added between major revisions. See docs/stability.md and the "Experimental options"
/// sections of docs/options-reference.md. Every key may change or be removed in any release.
class ExperimentalOptions {
  public:
    // Typed access. set() checks the value against the key's range and throws
    // std::invalid_argument when it is outside it. get() returns the default when the key is unset.
    template <ExperimentalOptionKey K> ExperimentalOptions &set(typename K::value_type v);
    template <ExperimentalOptionKey K> typename K::value_type get() const;
    template <ExperimentalOptionKey K> bool is_set() const;
    template <ExperimentalOptionKey K> void reset();

    // By name, in the options dump's spelling ("true", "1e-06", "kName"). An unknown or removed
    // name, a value that does not parse as the key's type, or one outside its range throws
    // std::invalid_argument naming the key (and, for a removed key, its replacement).
    ExperimentalOptions &set(std::string_view name, std::string_view value);
    std::string get(std::string_view name) const;  // dump spelling; the default if unset
    bool is_set(std::string_view name) const;
    void reset(std::string_view name);

    void clear();
    bool empty() const;
    /// The set keys, ascending by id: (name, value in dump spelling).
    std::vector<std::pair<std::string, std::string>> entries() const;
    bool operator==(const ExperimentalOptions &) const = default;

  private:
    struct Entry {
        std::uint32_t id;
        ExperimentalValue value;
        bool operator==(const Entry &) const = default;
    };
    std::vector<Entry> entries_;  // sorted by id; explicitly set keys only
    ExperimentalOptions &set_value(std::uint32_t id, ExperimentalValue v);  // validates (.cpp)
    std::optional<ExperimentalValue> find(std::uint32_t id) const;
};

}  // namespace hven
```

- The template members are thin and inline: each converts the value to `ExperimentalValue` and calls
  `set_value` / `find`, which are defined in `src/solver/experimental_options.cpp`.
- `sizeof(ExperimentalOptions) == sizeof(std::vector<Entry>)`, which is 24 on Linux x86-64 (pinned;
  section 2.11).
- `Entry` is private and its size does not reach the stable structs. hven ships as a static
  library, so headers and library always match.
- Ids are never reused (section 2.5). A stale id can therefore not alias another key.

**`include/hven/experimental/options.h`** (experimental surface; the umbrella does not include it).
It generates the key tags from one X-macro:

```cpp
// X(Tag, id, "name", Type, default)
// ids are append-only and never reused; a removed key's id moves to the tombstone table.
#define HVEN_EXPERIMENTAL_OPTION_KEYS(X)                                                           \
    X(QpStationarityWitnessReading, 1, "qp.stationarity_witness_reading", bool, false)            \
    X(QpConvergedRefinement,        2, "qp.converged_refinement",        bool, <A: true | B: false>) \
    X(QpStrictRowCertificate,       3, "qp.strict_row_certificate",      bool, <A: true | B: false>) \
    X(SqpRestorationSlackReset,     4, "sqp.restoration_slack_reset",    bool, false)             \
    X(SqpRestorationProximity,      5, "sqp.restoration_proximity",      double, 0.0)             \
    X(SqpRowScalingPowerOfTwo,      6, "sqp.row_scaling_power_of_two",   bool, false)

namespace hven::experimental {
#define HVEN_DETAIL_EXPERIMENTAL_TAG(T, i, n, Ty, d)                                               \
    struct T {                                                                                     \
        using value_type = Ty;                                                                     \
        static constexpr std::uint32_t id = i;                                                     \
        static constexpr std::string_view name = n;                                                \
        static constexpr value_type default_value = d;                                             \
    };
HVEN_EXPERIMENTAL_OPTION_KEYS(HVEN_DETAIL_EXPERIMENTAL_TAG)
#undef HVEN_DETAIL_EXPERIMENTAL_TAG
}  // namespace hven::experimental
```

`qp-indep` (v0.2.1) appends ids 7 and 8: `QpMetricFreeIndependence` and
`QpIndependenceSigmaTol`. An enum-typed key declares its enum in this header too (an experimental
enum is part of the experimental surface), and gets its `EnumTraits` specialization in `detail`, as
the option enums do today.

Usage:

```cpp
#include <hven/hven.h>
#include <hven/experimental/options.h>  // the opt-in

hven::SqpOptions o;
o.experimental.set<hven::experimental::QpStrictRowCertificate>(true);
o.experimental.set("qp.converged_refinement", "true");  // the same registry, by name
```

### 2.5 The registry (detail)

**`include/hven/detail/solver/experimental_registry.h`** holds one metadata table per layer. Each
row reuses the existing `OptionRange` vocabulary (`r_any`, `r_gt`, ...):

```cpp
// X(Tag, member, range, "since", "doc")
#define HVEN_EXPERIMENTAL_QP_OPTIONS(X)                                                            \
    X(QpStationarityWitnessReading, stationarity_witness_reading, r_any(), "0.2.0", "...")          \
    X(QpConvergedRefinement, converged_refinement, r_any(), "0.2.0", "...")                         \
    X(QpStrictRowCertificate, strict_row_certificate, r_any(), "0.2.0", "...")
#define HVEN_EXPERIMENTAL_SQP_OPTIONS(X)                                                           \
    X(SqpRestorationSlackReset, restoration_slack_reset, r_any(), "0.2.0", "...")                   \
    X(SqpRestorationProximity, restoration_proximity, r_ge(0.0), "0.2.0", "...")                    \
    X(SqpRowScalingPowerOfTwo, row_scaling_power_of_two, r_any(), "0.2.0", "...")
#define HVEN_EXPERIMENTAL_IPM_OPTIONS(X) /* empty at v0.2.0 */

// The tombstones: X("name", id, "removed in", "replacement or empty"). Never deleted before 1.0.
#define HVEN_EXPERIMENTAL_REMOVED_OPTIONS(X) /* empty at v0.2.0 */
```

- **Resolved structs.** The same tables generate `detail::QpExperimental` (in
  `detail/qp/qp_experimental.h`), `detail::SqpExperimental` (which holds a `QpExperimental qp;`) and
  `detail::IpmExperimental`. Each member is default-initialized to `Tag::default_value`. These are
  `detail` types, so their layout may change in any release.
- **Scope** follows from the table a key sits in. QP, IPQP, SSN and SQP keys apply to `SqpOptions`;
  IPM keys apply to `IpmOptions`.
- **Consistency checks.** These live in `src/solver/experimental_options.cpp`:
  - every tag in `HVEN_EXPERIMENTAL_OPTION_KEYS` appears in exactly one layer table;
  - ids are unique;
  - no tombstone id equals a live id;
  - the name's layer prefix matches its table.

  Each is a `static_assert` over constexpr arrays generated from the tables.
- **The range check.** One function, `detail::range_admits(const OptionRange &, double)`, is
  written in the negated-acceptance form (`!(v > lo)` refuses NaN), with the same flag-premise note
  as `src/sqp/sqp_options.cpp`. The NaN-catching disassembly pin is extended to that TU. A `kText`
  range is not checked generically: the key's cross-field rule is written by hand in the engine's
  `validate()`, as it is today.
- **Values by name.** Booleans are `true` / `false` only. Integers are decimal. Doubles are parsed
  with `std::from_chars` (`inf` is accepted where the range allows it). Enums are given by enumerator
  name. The accepted spellings are exactly the dump spellings (`render_option_value`), so a dump
  replays.

### 2.6 Refusal semantics (all `std::invalid_argument`, message per CLAUDE.md §4)

| case | where | message shape |
|---|---|---|
| unknown name | `set(name, …)`, `get(name)`, `is_set(name)`, `reset(name)` | `experimental option 'qp.foo' is not known to hven 0.2.0; see the Experimental options section of docs/options-reference.md` |
| removed name | the same | `experimental option 'qp.x' was removed in 0.2.2 (graduated to qp.y: set QpOptions::y)` or `(...removed; the walk always does this)` |
| removed tag | compile time | the tag no longer exists, so naming it is a compile error. The CHANGELOG and the reference's tombstone table name the replacement. |
| value does not parse / wrong type | `set(name, value)` | `experimental option 'qp.x' takes a bool ('true' or 'false'); got 'yes'` |
| out of range | `set` (both forms) | `experimental option 'sqp.restoration_proximity' (-1) must be finite and >= 0` |
| wrong engine | `validate(IpmOptions)` / `validate(SqpOptions)` | `IpmSolver: experimental option 'qp.x' applies to SqpSolver only` |
| cross-field | the engine's `validate()` | as today's hand-written checks |

`validate()` re-checks every stored entry's range. That is cheap, and it guards a container built
before a release changed a range.

### 2.7 Dump, reference, info rows, bindings

- **`dump_options`.** After every stable line, one line per set entry, in id order:
  `experimental.qp.converged_refinement = true`. A default options value prints no experimental
  line. The `experimental` member is one row of the top-level `IpmOptions` / `SqpOptions` table:
  `X(experimental, r_any(), "Experimental options (docs/stability.md).")`, so the arity check counts
  it. The dump and info visitors dispatch on `ExperimentalOptions` with `if constexpr`.
  `render_option_value`'s existing `static_assert` forces every visitor to handle the type, so a
  future visitor cannot drop it silently.
- **`OptionTier`** gains `kExperimental`. **`OptionInfo`** gains `std::string since;`, which is
  empty on stable rows. `ipm_option_info()` / `sqp_option_info()` append one row per registered key
  of that engine: name `experimental.<key>`, the default, range, doc, tier `kExperimental`.
  `options_reference.h` gains `const std::vector<RemovedExperimentalOption> &removed_experimental_options();`
  with `struct RemovedExperimentalOption { std::string name; std::string removed_in; std::string replacement; };`.
- **`write_options_reference`** gains, per engine, an "Experimental options (`experimental.`)"
  section:
  - the stability paragraph (section 2.10);
  - the table: Option, Type, Default, Range, Since, Description;
  - under each key, the experimental counters it owns (name and one-line doc, section 2.9);
  - one shared table, "Removed experimental options": name, removed in, replacement.

  The checked-in `docs/options-reference.md` is regenerated with the `options-reference` target and
  never hand-edited. `OptionsReference.*` fails on drift.
- **Description lint.** A new test `OptionsReference.DescriptionsStandAlone` fails on any option or
  counter description containing `docs/notes/` or a round codename. Matching is a pattern plus an
  allowlist: parenthesized uppercase-and-digit tokens such as `(QPD R1a)`, `(QPD-P)`, `TU-0`,
  `RF-1`. Today the five `qp.degeneracy_*` rows would fail it; they are removed in step 9b.
- **Python bindings** (not built yet; `bindings/` is empty). The binding milestone exposes:
  - `SqpOptions.experimental` as a mapping: `o.experimental["qp.converged_refinement"] = True`,
    `del o.experimental[k]`, `k in o.experimental`, `o.experimental.items()`. Python `bool`, `int`
    and `float` map to the variant, and an `str` is passed to the by-name parser.
  - An unknown or removed key raises `KeyError`, and a bad value raises `ValueError`, each with the
    C++ message.
  - `hven.experimental_options("sqp")` returns the info rows.
  - No per-key Python attribute exists, so adding a key needs no binding change.

### 2.8 How the engine reads it

- **Resolution.** `detail::resolve_experimental(const ExperimentalOptions &)` returns
  `SqpExperimental` / `IpmExperimental`: one pass over the stored entries, each copied into its
  member through a generated switch on id. `SqpSolver`'s and `IpmSolver`'s implementation objects
  store the resolved struct beside their options. They resolve it in the constructor and in
  `set_options()`, right after `validate()`. Nothing reads the container after that.
- **`QpEngine`.** Its constructor takes `const detail::QpExperimental &` with **no default
  argument**, so every construction site must pass the resolved value or fail to compile. The sites
  are the main engine, elastic rung engines, the cap-retry engine, the restoration sub-solve's
  engines, oracle and seam tests, and the replay tools. This closes the silent-default hole. QP-level
  tests that build an engine directly write `detail::QpExperimental{.converged_refinement = true}`,
  with no registry involved.
- **Restoration sub-solve.** It copies the parent's `SqpOptions`, `experimental` included, and the
  copy is resolved again.
- **Hot-handle reuse gate.** `detail::options_fingerprint(const QpOptions &, const QpExperimental &, int threads)`
  folds each `QpExperimental` field **only when it is not its default**, so a default value hashes as
  before. The public `options_fingerprint(const QpOptions &, int)` forwards with a default
  `QpExperimental`. The coverage test (`Options.TheOptionsFingerprintCoversEveryQpOptionsField`)
  gains a generated loop that flips every `QpExperimental` member.
- **QP dump ("D4QP 1").** One generic token per non-default `QpExperimental` field:
  ` x:<member>=<value>` in dump spelling. The legacy tokens `cr=1`, `src=1` and `wr` (if present)
  are still READ by the replay parser, mapped to their keys, so the 89 checked-in fixtures replay
  unchanged. They are no longer written. `docs/qp-dump-format.md` documents the generic token once,
  so a new key needs no format change.
- **Cost.** One resolution per construction (fewer than 10 entries); zero per iteration.

### 2.9 Experimental counters

```cpp
// include/hven/core/experimental_counters.h (stable surface: the container)
inline constexpr std::size_t kExperimentalCounterSlots = 128;
class ExperimentalCounters {
  public:
    template <ExperimentalCounterKey K> Index get() const;  // keys in <hven/experimental/counters.h>
    Index get(std::string_view name) const;                 // unknown/removed: throws
    std::vector<std::pair<std::string, Index>> written() const;  // see "written" below
    ExperimentalCounters &operator+=(const ExperimentalCounters &);  // slot-wise, for the folds
    bool operator==(const ExperimentalCounters &) const = default;
  private:
    std::array<Index, kExperimentalCounterSlots> slots_{};
};
```

- **Registry.** `<hven/experimental/counters.h>` generates tags from
  `X(Tag, slot, "name", OwnerOptionTag or void)`. The detail table adds the doc and the layers that
  count it (QP, SQP, IPM).
  - A QP-level counter is summed into the same slot of the SQP's store by the existing fold.
  - Slots are not names. A removed counter's slot may be reused only at a minor release.
  - Tombstones exist for counter names too.
- **Hot path.** The engine increments `c.diagnostics.experimental.slot(detail::kExpSlotFoo)++` with a
  constexpr index (a friend accessor in `detail`). That costs what a field costs.
- **Capacity.** 128 slots (1 KiB per counters struct). The witness reading needs 26 and `qp-indep`
  needs 26, which leaves 76. Raising the capacity changes the layout, so it is a minor-release
  change. A `static_assert` fails the build when the slots run out.
- **Written.** A counter is written to the trace, to `dump_counters` and to `written()` when its
  owner key's effective value is `true`, or always when it has no owner. So the default goldens do
  not move when an owned counter is added. Trace:
  `counters.diagnostics.experimental: {"qp.witness_reads": 12, ...}`. Dump:
  `diagnostics.experimental.qp.witness_reads = 12`. The trace end record learns the effective owner
  values through a new `const detail::SqpExperimental *` handed to the sink's `SqpSolveEndInfo`, and
  likewise for the IPM.
- **The owner is part of the name.** An experimental counter is named with its owner's layer
  prefix: `qp.witness_reads`, `qp.indep_tests`. When a key graduates, its counters move into the
  diagnostics struct (or the core) under the same words without the prefix (section 2.10).

### 2.10 The stability promise and the lifecycle

This text goes verbatim into `docs/stability.md` (new) and the reference's experimental section:

> **Stability tiers.** hven follows Semantic Versioning before 1.0 as follows: a **patch** release
> (0.2.x) changes no public API; a **minor** release (0.x.0) may change it, and every change is
> listed in `CHANGELOG.md`.
> - **Stable options** (the user tier: top-level fields, `common.`, `termination.`, `qp.`,
>   `linear.`) change only in a minor release, each change with a migration entry.
> - **Advanced options** (`advanced.`) change only in a minor release, each with a CHANGELOG line.
> - **Experimental options** (`experimental.`) may be added, changed, given a new default, or
>   removed in **any** release, a patch included. They are not subject to deprecation. Each change
>   has a CHANGELOG line. A removed key is refused with the name of its replacement, never ignored.
> - **Counters:** the core fields are stable options' peers. The `diagnostics` block may change in
>   any minor release and may be removed in a future one. Its `experimental` store follows the
>   experimental-options rule.
> - **The trace** (schema v1) is frozen at 0.2.0 except its `counters` object, which follows the
>   counter tiers.
> - Anything under `hven/detail/` or in namespace `hven::detail` is internal: not API at all.

**Lifecycle**

| event | when | what the implementer does |
|---|---|---|
| **add** | any release | a key row (next id), a layer-table row (range, since, doc), the resolved member, the read site, its counters (owned), a perturbation in the experimental test helper, a CHANGELOG line, regenerate the reference |
| **change range / meaning** | any release | the row, a CHANGELOG line with evidence when behaviour moves, regenerate |
| **flip default** | any release | the tag's `default_value`, a CHANGELOG line with the measurement that justifies it, regenerate the reference and any goldens the default path moves (a declared re-derivation per CLAUDE.md §7) |
| **graduate** | minor release only | (1) evidence, as for any default; (2) a field with the same words in the right stable struct and tier; (3) the key and its counters are deleted, and a tombstone `"graduated in 0.x.0 to <dump name>"` is added; (4) owned counters become diagnostics or core fields with the same words; (5) a migration entry and a CHANGELOG line |
| **remove** | any release | delete the rows and the code path; add a tombstone `"removed in 0.x.y"` with the behaviour that remains; add a CHANGELOG line |

Graduation does **not** keep an alias window (scikit-learn's no-op import, Vulkan's aliases). A
value that sets two places would need a precedence rule. The tombstone message names the exact
replacement, so the fix is one line.

### 2.11 Tests

| test | proves |
|---|---|
| `ExperimentalOptions.*` (new, `tests/solver/test_experimental_options.cpp`) | typed set/get/is_set/reset; by-name round trip in dump spelling; every refusal row of section 2.6, with messages checked for the key name; an explicit default is stored and printed; `==`; copy and move |
| `OptionsDump.*` | **unchanged fixtures:** `sqp_default.txt`, `ipm_default.txt` and both perturbed fixtures stay byte-identical when a key is added, because unset keys print nothing. `table_rows<T>()` skips the `experimental` row, and the line-count tests assert `lines == stable rows + set entries`. New: `ExperimentalEntriesPrintAfterTheStableLines` |
| sizeof pins (`test_options_dump.cpp`, axis 2) | `IpmOptions` and `SqpOptions` are re-observed once, at the interface commit (declared). New pins: `static_assert(sizeof(ExperimentalOptions) == 24)` and `static_assert(sizeof(ExperimentalCounters) == 8 * kExperimentalCounterSlots)` (Linux x86-64) |
| **the registry probe** (new, in the existing `HVEN_TESTING` seam executable that recompiles library TUs, `docs/testing.md`) | Under `HVEN_TESTING` the key table gains one probe row, `TestProbe` (`test.probe`, id 4294967295). In that executable the test asserts: the four option sizeof values equal the production literals; the default SQP and IPM dumps equal the production fixtures byte for byte; the probe can be set, dumped, resolved and refused on the wrong engine. **This is the executable proof of the hard requirement.** The probe row is test-only and never in a production object. It is recorded as a test-seam use, not a session-file deviation. |
| `OptionsReference.*` | the regenerated file matches; experimental rows carry `kExperimental` and a non-empty `since`; the description lint |
| `Options.TheOptionsFingerprintCoversEveryQpOptionsField` | extended over `QpExperimental` |
| the per-key behaviour tests that exist today (e.g. `QpWalkDegen.*`, the witness tests) | move from `QpOptions{...}.converged_refinement = true` to `QpExperimental{.converged_refinement = true}` with no change in expectation; `ctest` before/after shows the same pass set |
| `scripts/check_patch_surface.sh BASE HEAD` (new) | for a v0.2.x patch range: fails if the diff touches `include/hven/` outside `experimental/` and `detail/`, `tests/solver/fixtures/options_dump/`, or the sizeof pin lines. Run on the `qp-indep` landing as its first real use. |

### 2.12 What moves behind the interface, and the evidence

| switch today | key | default | evidence that it is experimental |
|---|---|---|---|
| `QpOptions::stationarity_witness_reading` + `StationarityWitnessCounters` (26) | `qp.stationarity_witness_reading` + 26 counters `qp.witness_*` | false | A measurement read. The header says "Non-enforcing: status, point and every other counter are unchanged". CHANGELOG QPC-S: "It has not been evaluated as a default". All 26 counters are 0 unless it is set. Only tests and hven-bench arms read them (inventory §3.2). |
| `QpOptions::converged_refinement` | `qp.converged_refinement` | **A: true / B: false** | The header says "EXPERIMENTAL". Walk-degenerate-faces note §7: three TRAIN cells lost, large QPs cost about 1.5-2x. The flip is pending (section 10). |
| `QpOptions::strict_row_certificate` | `qp.strict_row_certificate` | **A: true / B: false** | The header says "EXPERIMENTAL". It is paired with the above in every measurement. |
| counters that are 0 unless `converged_refinement` is on | owned counters `qp.<name>` | — | Candidates whose header says "Under QpOptions::converged_refinement only; 0 with it off": `dead_end_farkas_certificates`, `dead_end_uncertified_violations`, `probe_unverified_restores`, `ascent_saddle_rides`, `ascent_refusals`, `row_accuracy_polish_opens`, `converged_refinement_arms`, plus `farkas_rounding_refusals` and `certificate_gate_refusals` **if** their headers confirm the same. The implementer moves a counter only when its header says it is 0 with the option off. A counter the default path also counts stays a diagnostics field. |
| `SqpAdvancedOptions::restoration_slack_reset` | `sqp.restoration_slack_reset` | false | The header says "False (the default, pending a ruling on the data in docs/notes/2026-12-restoration-speed.md section 5)". §5.2 shows real but partial gains (LAKES phases reach 5.8e3..8.9e3 and six end `numerical_error`). |
| `SqpAdvancedOptions::restoration_proximity` | `sqp.restoration_proximity` | 0.0 | The header says "EXPERIMENTAL and uncalibrated: no value is recommended". It is refused with `kLbfgsDamped`, and that cross-field rule moves to the key's `validate`. |
| `SqpOptions::row_scaling_power_of_two` (user tier) | `sqp.row_scaling_power_of_two` | false | TU-0 exposed nine levers "at their old constants" (`30de4d221`). This is the only one in the user tier, and it was never adopted (inventory B12c). |
| (v0.2.1) `qp-indep`'s pair + 26 counters | `qp.metric_free_independence`, `qp.independence_sigma_tol`, `qp.indep_*` | false, 1e-6 | The branch's own header: "EXPERIMENTAL, PROVISIONAL in name and place". |

**Removed outright** (no key):

- The five `qp.degeneracy_*` options. CHANGELOG QPD: "They have not been evaluated as defaults".
  Their descriptions carry codenames, and the cycle-proof memory (qp-degen D1) superseded them on
  the default path.
- The 14 QPD arm counters and `QpdCounters` / `SqpCounters::qpd`.
- The three cycle-proof counters (`cycle_events`, `cycle_stops`, `point_memory_holds`) stay as plain
  diagnostics fields, and the default-path perturbation mechanism stays. Open question Q1 offers the
  experimental alternative.

**Stays in the advanced tier** (no move), with the reason:

- `crash_basis`, `elastic_ladder_early_exit`, `elastic_witness_start`, `elastic_last_optimal_rung`,
  `ipqp_reseed_after_disproval`, `qp_iteration_limit_retry`, `ssn_proximal_carry`,
  `ssn_certify_from_face`, `lbfgs_update_on_reject`, `lbfgs_nonlinear_only` are default-off.
- All other advanced fields are on, or are tuning values of a shipped mechanism.
- None of their headers marks them experimental or provisional. Each documents a complete
  alternative with stated semantics: a trajectory choice, not a prototype.
- They are tuning levers, which is what the advanced tier is. Registered for M8.5: an audit that
  moves any advanced lever whose last measurement is negative or absent.
- The IPM's advanced tier is algorithm-mode selectors with documented semantics: nothing moves.

### 2.13 Alternatives rejected

| alternative | why not |
|---|---|
| Experimental fields in the option structs, marked in docs (OSQP/Ceres style; today's practice) | It fails the hard requirement: `qp-indep` moved `sizeof(QpOptions)` 96 → 112 |
| Reserved padding (`std::array<double, N> reserved`) or reserved fields (`max_dense_dimension`) | Untyped and unnamed; it documents nothing and still fixes capacity per type |
| A `detail` testing struct only (the inventory's O2 recommendation) | Users cannot reach it and it is not documented. The owner chose a public interface. |
| String-keyed only (IPOPT/HiGHS) | The owner asked for typed. A typo would become a runtime error in C++ code. |
| Pimpl for every options struct | It breaks aggregate designated initializers everywhere, which is a far larger break than the problem |
| Process-wide flags (Abseil) | Global state contradicts per-solver options and thread-safe concurrent solves (the concurrency contract) |
| An alias window at graduation | A value that sets two places needs a precedence rule. A loud one-line migration is simpler and exact. |

---

## 3. O1: why a QP solve ended `kInexact`

**The type.** It goes in `include/hven/core/solver_status.h`, beside `QpStatus`:

```cpp
/// @brief Why a QP subproblem solve ended QpStatus::kInexact: the first condition of the QP's
///        optimality test its answer fails, in the order the test reads them. See
///        docs/qp-subproblems.md.
enum class QpInexactReason {
    kRowFeasibility,         ///< a constraint is violated past the QP's feasibility tolerance
                             ///< by less than the solver's structural margin
    kMultiplierSign,         ///< a multiplier has the wrong sign past the QP's tolerance
    kStationarity,           ///< the QP's stationarity residual exceeds its tolerance
    kComplementarity,        ///< the complementarity gap exceeds its tolerance
    kSecondOrderUnverified,  ///< the Hessian is not known convex and no trusted inertia verdict
                             ///< exists at the answer
};
const char *to_string(QpInexactReason r) noexcept;  // "row_feasibility", "multiplier_sign", ...
```

- There is no `kNone`. Every carrier is a `std::optional<QpInexactReason>`, present if and only if
  the status is `kInexact`. This follows trace rule 1 (a value not computed is `null`, never a
  sentinel).
- The five values are exactly `detail::certificate_reason_is_inexact`
  (`detail/qp/walk/terminal_certificate.h:112`). `kRowStructural`, `kBound` and `kRowAccuracyCap`
  end `kNumericalError` and never reach this enum.
- The mapping is one `constexpr` function,
  `detail::public_inexact_reason(QpCertificateRefusal) -> std::optional<QpInexactReason>`. A unit
  test pins the mapping for all nine refusal values.

**Carriers:**

| where | member | trace / dump |
|---|---|---|
| `detail::QpSolution` (public when the QP-solver API is published) | `std::optional<QpInexactReason> inexact_reason` | QP dump: the existing `tcr` token is unchanged |
| `SqpIterationInfo` (the callback, and the trace row by O5) | `std::optional<QpInexactReason> qp_inexact_reason` | `iter.sqp.qp_inexact_reason`: a string, or `null` |
| `SolveRecord` (ledger, one QP solve) | `std::optional<QpInexactReason> inexact_reason` | — |

The `QpStatus` doc is rewritten to stand alone, with no `detail` reference:

> kInexact: the QP solver stopped at its own answer (finite, inside the bounds, with multipliers),
> but the answer fails the QP's optimality test after the solver's bounded repairs.
> `QpInexactReason` says which condition failed. The SQP engine accepts such an answer only under
> the rule in docs/qp-subproblems.md, and it is never reported as kOptimal.

**The doc page, `docs/qp-subproblems.md` (new).** It is written for users, liftable into a docs
site, with no `docs/notes` links in the body. Sections:

1. What a QP subproblem is in the SQP engine (one paragraph).
2. The five `QpStatus` values, one paragraph each.
3. `kInexact` and its five reasons, each with what it means for the step, in plain words.
4. What the SQP engine does with an inexact answer: the acceptance rule of
   `detail::qp_inexact_verdict`, in words.
   - Thresholds: max(the QP's certificate tolerance, 0.1 × the SQP tolerance).
   - Always refused: a wrong sign in NLP units above `optimality_tol`, and negative curvature
     with an unverified second order.
   - Otherwise accepted: the answer is used as an ordinary step.
   - A refused answer is handled as a failed subproblem.
5. Where a user sees it: the callback field, the trace key, the ledger, and the counters
   `qp_inexact_accepted_<reason>` / `qp_inexact_refused_<why>`.
6. What to do about frequent inexact answers (the QP tolerances, `qp_mode`).

The page is added to `docs/README.md`'s "Using hven" table.

**Counter names follow the enum** (in the diagnostics block):

- `qp_inexact_accepted_row_gray` → `qp_inexact_accepted_row_feasibility`
- `qp_inexact_accepted_second_order` → `qp_inexact_accepted_second_order_unverified`
- `stationarity` and `complementarity` keep their names.

There is no `multiplier_sign` acceptance counter, because the rule refuses a wrong sign. The rule
is stated in counters.md: a counter that counts by a public enum value uses that value's string.

---

## 4. O3: counters, a stable core plus a diagnostics block

**Shape** (struct split; inventory option (a)):

```cpp
struct SqpCounters {
    // core (stable; changes only in a minor release, with a migration entry)
    Index major_iters, qp_minor_iters, factorizations, symbolic_analyses, steps_accepted,
          rejected_steps, soc_steps, restoration_entries, restoration_iters, elastic_activations,
          watchdog_restores;
    StartLevel start_level_used;
    Index nonfinite_step_rollbacks, polish_ignored, payload_ignored, qn_updates,
          dense_factorizations, dense_solve_residual_refusals, scaled_convergence_refusals,
          qp_failures_routed, evals_full;
    SqpDiagnosticCounters diagnostics;  // everything else; unstable
};
struct QpCounters {           // one QP solve (ledger SolveRecord)
    Index minor_iters, factorizations, symbolic_analyses, dense_factorizations;
    QpDiagnosticCounters diagnostics;
};
struct IpmCounters {          // the 14 G6 fields as approved (C295), unchanged
    ...;
    IpmDiagnosticCounters diagnostics;  // holds only `experimental` at 0.2.0
};
```

- **The SQP core** has 21 fields. That is the IPOPT/Knitro scale (inventory §3.3), and it includes
  both counters tycho reads (`major_iters`, `restoration_iters`).
- **Shared names.** 11 names are common to the IPM and SQP cores (`factorizations`,
  `symbolic_analyses`, `restoration_entries`, `restoration_iters`, `soc_steps`,
  `nonfinite_step_rollbacks`, `polish_ignored`, `start_level_used`, `payload_ignored`,
  `dense_factorizations`, `dense_solve_residual_refusals`), each meaning the same on both, per the
  C295 rule. `dense_solve_residual_refusals` is in the SQP core only for that symmetry: the IPM core
  already carries it.
- **`SqpDiagnosticCounters`** holds every other direct field of today's `SqpCounters`, in today's
  order, then the nested `ssn`, `ipqp`, `terminal_certificate`, and finally
  `ExperimentalCounters experimental`. `QpDiagnosticCounters` likewise holds every other
  `QpCounters` field, then `terminal_certificate` and `experimental`.
- **Mechanics:**
  - The X-macro tables split into `HVEN_SQP_COUNTERS_FIELDS` (core) and
    `HVEN_SQP_DIAGNOSTIC_COUNTERS_FIELDS`.
  - The `offsetof` order checks and the arity pins are kept per table.
  - The folds (QP → SQP) move with the fields.
  - The JSON object is `"counters": {core..., "diagnostics": {..., "ssn": {...}, "ipqp": {...}, "terminal_certificate": {...}, "experimental": {...}}}`.
  - `dump_counters` prints `diagnostics.<name>` and `diagnostics.ssn.<name>`.
  - `SqpSolveRecord`'s flat duplicates keep their names. The ones that duplicate diagnostics fields
    are documented as diagnostics-tier.
- **Naming inside the diagnostics block.** Rule O is applied only where the round already touches
  the name:
  - `TerminalCertCounters` → `TerminalCertificateCounters`, nested as `terminal_certificate` in BOTH
    `QpDiagnosticCounters` and `SqpDiagnosticCounters`, its 20 fields losing the `terminal_cert_`
    prefix (`counters.diagnostics.terminal_certificate.reads`; `row_gray` →
    `row_feasibility`, by section 3's rule).
  - `dep_grey_rereads` / `dep_grey_reread_dependent` → `dep_gray_*` (one spelling).
  - `QpdCounters` dissolves (step 9b).
  - `StationarityWitnessCounters` dissolves into experimental counters (step 9a).
  - Other names are kept: they are diagnostics, frozen evidence CSVs carry them, and renaming them
    buys a reader update for no user gain.
- **Docs.** `docs/counters.md`:
  - The "Per-component status" log is replaced by a "Stability" section (core / diagnostics /
    experimental, quoting section 2.10).
  - A core table gets one line per core field, IPM and SQP side by side.
  - The rest stays as today (per-field meaning at the header).
- **Cost.** About 260 test references move `counters.x` → `counters.diagnostics.x` (mechanical; a
  script driven by the diagnostics table's names). The trace goldens are re-derived, and hven-bench
  updates its reader (one declared reader update, shared with O4).

---

## 5. O4: trace keys

**Rule.** A trace key is the C++ member's name. Every key follows rules M/O. A duration is
`<what>_seconds`, and the words match the result structs that carry the same quantity.

| record | old key (member) | new key = member | reason |
|---|---|---|---|
| `solve.end` | `wall_s` | `wall_seconds` | `SolveResult::wall_seconds` |
| `solve.end.ipm` | `total_time_s`, `pre_time_s`, `func_time_s`, `kkt_time_s`, `print_time_s`, `solver_init_time_s`, `misc_time_s` | `total_seconds`, `preprocessing_seconds`, `evaluation_seconds`, `kkt_seconds`, `print_seconds`, `solver_initialization_seconds`, `other_seconds` | `IpmTiming`'s names |
| `solve.end.sqp` | `obj_scale`, `col_spread` | `objective_scale`, `column_spread` | the IPM option's word; rule M's own example |
| `solve.begin.ipm` | `me`, `mi`, `n_reduced`, `obj_scale`, `initial_mu`, `kkt_dim`, `kkt_nnz`, `max_acceptable_iterations` | `equality_rows`, `inequality_rows`, `reduced_variables`, `objective_scale`, `barrier_initial`, `kkt_dimension`, `kkt_nonzeros`, `acceptable_iterations` | rule C (`ProblemStatistics::equality_rows`); the option names |
| `solve.begin.sqp` | `me`, `mi`, `ws_algebra` | `equality_rows`, `inequality_rows`, `working_set_algebra` | rule O's own example |
| `iter` core | members `tested_stationarity` / `stationarity` (keys `stationarity` / `stationarity_caller`); likewise feasibility and complementarity | members renamed to the keys: `stationarity` (what the test compares) and `stationarity_caller` | The TR-S1 meaning is kept, so no key silently changes what it carries; only the C++ spelling moves. The callback's `IterationEvent::stationarity` is the caller-unit value, and the doc of both says so. |
| `iter.sqp` (O5) | `tr_binding`, `cap_binding` | `trust_region_binding`, `step_limit_binding` | rule O words; `step_limit` is `caller_step_limit`'s |
| `iter.diagnostics.sqp` (O5) | `t_s`, `pred_df` | `elapsed_seconds`, `predicted_decrease` | `IterationEvent::elapsed_seconds`; words |
| `message` | `kind: interrupt_skipping_phases` / `stop_requested_skipping_phases` | `stop_skipping_phases`, `s: callback` / `token` (B24) | one concept, one kind |
| `solve.end` / `message` | `stop_reason: restoration_work_limit` | `restoration_stalled` (B3) | collides with `kWorkLimit` |

**Kept, and stated in the schema as exemptions:**

- The `message` payload slots `a`, `b`, `k`, `n`, `p`, `s`, `z`, `expected_n`, `expected_p`: their
  meaning is defined per kind in §3.4's table.
- The math symbols `f`, `h`, `mu`, `rho`, `x`, plus `f_trial`, `h_trial`, `h_lin`, `soc_f`, `soc_h`
  (rule M's math-notation clause).
- `soc` (the established counter word).

**Schema.** `docs/trace-schema-v1.md`:

- §6 freeze table row, "M8 final API round, pre-tag": the renames above, the O5 `iter` shape, and
  the counters object restructured by O3.
- A new §6.1: "`solve.end.counters` is outside the v1 freeze. Its core keys change only in a minor
  release, its `diagnostics` keys in any minor release, and `diagnostics.experimental` in any
  release."
- `v` stays 1. The freeze is tagged at v0.2.0; any later change outside `counters` is v2.
- The three golden lines are re-derived (`HVEN_REGEN_GOLDENS=1`).
- `docs/trace-schema-v0.md` is not touched: frozen v0 artifacts keep their v0 spellings.

---

## 6. O5: one iteration shape

**The rule.** The callback block is the stable subset. The trace row contains that same block,
plus a diagnostics member. Both engines use the same shape.

```cpp
// include/hven/solver/iteration_record.h (the info types move here from solve_result.h, which
// includes this header)
struct IpmIterationInfo { /* stable */ };
struct SqpIterationInfo { /* stable */ };
struct IpmIterationDiagnostics { /* unstable: changes in any minor release */ };
struct SqpIterationDiagnostics { /* unstable */ };
struct IterationDiagnostics {
    std::optional<IpmIterationDiagnostics> ipm;
    std::optional<SqpIterationDiagnostics> sqp;
};
struct IterationRecord {
    /* core, as today with section 5's member names */
    std::optional<IpmIterationInfo> ipm;   // the SAME type IterationEvent::ipm carries
    std::optional<SqpIterationInfo> sqp;
    IterationDiagnostics diagnostics;
};
```

`IpmIterationRow` and `SqpIterationRow` are deleted. The JSON `iter` record is
`{envelope, core..., "ipm"|"sqp": {info...}, "diagnostics": {"ipm"|"sqp": {...}}}`.

**Field allocation.** The stable subset is exactly today's callback blocks (G5), plus O1's reason.
Everything else is diagnostics. Promoting a diagnostics field later is a minor-release addition.

| engine | `Info` (stable) | `Diagnostics` |
|---|---|---|
| IPM | `phase`, `mu`, `alpha_primal`, `alpha_dual`, `regularization_primal`, `regularization_dual`, `inertia_corrections`, `line_search_trials` | `alpha_scale`, `regularization_primal_total`, `proximal_primal`, `perturbed_pivots`, `barrier_objective`, `feasibility_eq`, `feasibility_ineq`, `merit`, `merit_penalty_1`, `merit_penalty_2`, `max_multiplier_eq`, `max_multiplier_ineq`, `first_rejected_trial`, `theta_first_rejected`, `eval_exceptions` |
| SQP | `depth`, `trust_radius`, `violation_l1`, `regularization_dual`, `qp_solved`, `qp_status`, `qp_inexact_reason` (O1), `qp_minor_iterations`, `active_set_size`, `verdict`, `elastic`, `trust_region_binding`, `step_limit_binding` | `mode`, `qp_factorizations`, `elastic_clamped`, `restoration_seed_used`, `ipqp_least_infeasible_primal`, `ipqp_farkas_corroborated`, `active_set_delta`, `weak_active_rows`, `near_active_rows`, `active_rows`, `active_lower_sides`, `active_upper_sides`, `switching_ratio`, `ladder` (`SqpElasticLadderRow`, B9), `predicted_decrease`, `f_trial`, `h_trial`, `soc_f`, `soc_h`, `h_lin`, `qp_minor_iterations_total`, `qp_factorizations_total`, `factorizations_delta`, `elapsed_seconds` |

**One representation of absence.** Where today's row member is `std::optional` and the Info
member is a sentinel (a NaN, 0, or -1), the Info member becomes `std::optional` with the row's
presence rule:

- IPM: `alpha_primal`, `alpha_dual`, `line_search_trials`, `regularization_primal`,
  `regularization_dual`, `inertia_corrections`.
- SQP: `verdict`, `regularization_dual`, `qp_status`, `qp_minor_iterations`.

The trace keeps its v1 meaning (rule 1: null when not computed), and the callback stops using
sentinels.

`IpmIterationInfo::inertia_corrections` documents -1 for a non-finite Newton direction. The
implementer reads how the row encodes that case today and carries the row's encoding. If the row
writes `null` there, the doc says "absent when no ladder ran". If the two differ, that difference
is a finding to report, not a free choice.

**Knock-on changes:**

- `IterationSnapshot` and `IterationEvent` change only through the Info types.
- Examples 09 and 10 and `getting-started.md`'s callback section are updated.
- `ConsoleTraceSink` reads `record.sqp->...` and `record.diagnostics.sqp->...`. Its golden output
  must not move: the console is a rendering of the same numbers, so `HumanTraceGoldens.*` passing
  unchanged is the neutrality check.

---

## 7. The renames, moves and removals (refreshed inventory, final)

| # | item | kind | detail |
|---|---|---|---|
| B3 | `StopReason::kRestorationWorkLimit` → `kRestorationStalled`, string `restoration_stalled` | rename | |
| B6 | `StopReason::kInconsistentEqualities` | remove | The values after it are renumbered contiguous (no ABI is promised; the trace writes names). `MessageKind::kInconsistentEqualities` is **live** (`src/sqp/sqp_solver.cpp:9862`, a notice) and stays. |
| B24 | `MessageKind::kInterruptSkippingPhases` + `kStopRequestedSkippingPhases` → `kStopSkippingPhases` with `s` | merge | |
| B9 | `ElasticEntry` / `ElasticLadderRow` → `SqpElasticEntry` / `SqpElasticLadderRow` | rename | |
| B10 | `advanced.qp_dump_dir` → `qp_dump_directory` | rename | |
| B12a | `ssn_lm_sigma_c` / `ssn_lm_sigma_exponent` → `ssn_levenberg_marquardt_scale` / `_exponent` | rename | |
| B12b | `elastic_rho0_headroom_rungs` → `elastic_rho_initial_headroom_rungs` | rename | |
| B22b | `linear.dense_factorization` (IPM, SQP, `SymmetricFactor::Options`) → `dense_policy` | rename | Open question Q2 offers keeping it |
| new | `IpmLinearOptions::max_dense_dimension`, `SqpLinearOptions::max_dense_dimension` | remove | §1.3 |
| B12c, B15b, B18, B19, `restoration_proximity` | to experimental keys | move | §2.12 |
| B17, C9 | QPD arms and their counters | remove | §2.12 |
| B20 | `QpSolveOverrides` → `detail/qp/qp_solve_overrides.h`, `hven::detail` | move | |
| B23 | `linear::SolveContext`, `kSolveContextCount`, `SolveContextScope`, `SolveTally`, `AnalysisTally` → `hven::linear::detail` in a `detail/linear/` header | move | |
| C3 | PF-2b backend-solve counters | diagnostics | O3 |
| C6 | `qp_inexact_accepted_row_gray` / `_second_order` | rename | §3 |
| C11 | `TerminalCertCounters` → `TerminalCertificateCounters` (`terminal_certificate`, fields unprefixed) | rename | §4 |
| C12 | `dep_grey_*` → `dep_gray_*` | rename | §4 |
| O4 / O5 | trace and record members | rename / restructure | §5, §6 |
| tiers | `OptionTier::kAdvanced`'s doc and the `sqp_options.h` / `ipm_options.h` tier paragraphs: "between break windows" / "any milestone" → section 2.10's wording | doc | |

The inventory's remaining KEEP verdicts stand unchanged.

---

## 8. Documentation (O1's principle applied to the round)

Each page is written for a user and is liftable into a docs site: one H1, relative links, and no
`docs/notes/` links outside an "Engineering records" footer.

| page | status | content |
|---|---|---|
| `docs/stability.md` | new | section 2.10's text, plus the patch / minor / 1.0 rules, plus "how to read the options reference's tiers" |
| `docs/qp-subproblems.md` | new | section 3 |
| `docs/options-reference.md` | generated | the experimental sections, tombstones, and experimental counters; the renamed and removed rows |
| `docs/counters.md` | rewritten in part | §4 (stability section, core table) |
| `docs/trace-schema-v1.md` | amended | §5, §6, and the counters policy |
| `docs/qp-dump-format.md` | amended | the generic `x:` token; legacy tokens read-only |
| `docs/migration-0.2.md` | new sections | "Experimental options" (the six keys and how to set them), "Counters: core and diagnostics" (a before/after for `counters.x` → `counters.diagnostics.x`), "Iteration records" (O5), "Trace keys" (§5's table), "Renamed and removed options" (§7) |
| `docs/getting-started.md`, `examples/08`, `09`, `10` | updated | `examples/08_results_trace_options.cpp` sets one experimental key and prints the dump line, so the reference program covers the interface |
| `docs/README.md` | updated | adds `stability.md` and `qp-subproblems.md` |
| `docs/testing.md` | amended | the registry probe (§2.11) as a use of the `HVEN_TESTING` convention. It is not a session-file deviation, so the "two sanctioned deviations" count is unchanged. |

---

## 9. CHANGELOG

The 0.2.0 entry is consolidated at the tag. The eight `## Unreleased - <round>` sections below
`## 0.2.0` and the top `## Unreleased` fold into one `## 0.2.0` with subsections. The stale line
"There is no migration guide" is replaced by a link to `docs/migration-0.2.md`.

Entries the round adds:

- **Experimental options (new).** `IpmOptions::experimental`, `SqpOptions::experimental`
  (`ExperimentalOptions`), `<hven/experimental/options.h>`, `OptionTier::kExperimental`,
  `OptionInfo::since`, `removed_experimental_options()`, `ExperimentalCounters`. Six keys are listed
  with their former fields. The stability promise is linked. `sizeof(IpmOptions)` and
  `sizeof(SqpOptions)` change once (declared values).
- **Moved to experimental** (each a before/after line): `qp.converged_refinement`,
  `qp.strict_row_certificate` (with the default per the flip branch), `qp.stationarity_witness_reading`
  + 26 `witness_*` counters → `diagnostics.experimental` `qp.witness_*`,
  `advanced.restoration_slack_reset`, `advanced.restoration_proximity`, `row_scaling_power_of_two`,
  and the converged-refinement-only counters.
- **Removed:** the five `qp.degeneracy_*` options; `QpdCounters` / `SqpCounters::qpd` and its 14
  arm counters (the three cycle counters stay as diagnostics fields);
  `StopReason::kInconsistentEqualities`; the two `linear.max_dense_dimension` fields.
- **Counters:** core and diagnostics (O3), with the core field list; `TerminalCertCounters` →
  `TerminalCertificateCounters`; the `qp_inexact_accepted_*` renames; `dep_gray_*`.
- **QP status:** `QpInexactReason` and its three carriers.
- **Iteration records:** O5's shape, with `IpmIterationRow` / `SqpIterationRow` removed.
- **Trace v1:** the key renames (§5); `counters` outside the freeze; the freeze tagged at 0.2.0.
- **Renames:** B3, B24, B9, B10, B12a, B12b, B22b; the moves to `detail` (B20, B23).
- **The inventory's gap lines** (inventory §2): the TU-0 levers (B12d) with their final names;
  `restoration_stall_factorizations` (B13); the DN-1 linear-layer additions (B22a, C14); PF-2b/PF-4
  (B23, C3); the `ReturnBest` enum line (A8); the trace v1 type list (A14); a migration-0.2 line for
  `SecondOrderCheckState` (B7).

---

## 10. The pending ruling: do the two QP options flip in M8?

The interface, the key names and every step in section 11 are **the same in both branches**. That
is deliberate: the stable surface does not depend on the ruling. Only the default, the goldens and
one declared behaviour commit differ.

| | **Branch A: flip in M8** | **Branch B: flip deferred (v0.2.1 or later)** |
|---|---|---|
| key defaults at v0.2.0 | `qp.converged_refinement = true`, `qp.strict_row_certificate = true` | both `false` |
| what the key is | a kill switch for the now-default path, kept until the post-flip HOLDOUT measurement; then removed by tombstone ("the walk always converges its refinement") in any release | an opt-in; flipping it later is a default change of an experimental key, allowed in a patch (v0.2.1, inside the M8.5 comparison freeze per cp1-v3), with its evidence |
| owned counters | written by default (owner effective value true) | written only when set |
| step 14 (section 11) | **one separate declared behaviour commit**: flip the two `default_value`s, regenerate the options reference, re-derive every golden and pin the default path moves (`HVEN_REGEN_GOLDENS=1`, declared per CLAUDE.md §7), cite the TRAIN/HOLDOUT evidence the ruling rests on, CHANGELOG line | none |
| `QpSolveOverrides::row_accuracy_cap` (now `detail`) | live on the default path | inert unless set |
| docs | `qp-subproblems.md` and `stability.md` mention the switch as off-for-diagnosis only | the reference describes the keys as opt-in |

In both branches the API commits (steps 1-13) land with the defaults **false**, so they are
behaviour-neutral and verified by identity. Branch A's flip is step 14, alone, so a behaviour change
is never mixed with an API move (CLAUDE.md §5's "move first, then change" applied to the round).

---

## 11. The commit sequence

**Conventions for every step:**

- One concern per commit, with an explicit pathspec.
- Build Debug and run the listed `ctest` subset. After each group, and before the round is
  declared done, build Release and run the full `ctest` (CLAUDE.md §3).
- Builds and ctest run on a box lane per the box rules, never alongside another build of the same
  tree.
- Generated files are regenerated, never hand-edited:
  - `docs/options-reference.md`: `cmake --build <dir> --target options-reference`, then
    `ctest -R OptionsReference`.
  - The trace goldens:
    `HVEN_REGEN_GOLDENS=1 ./tests/trace/hven_trace_tests --gtest_filter='TraceV1Fixtures.*'`, then
    review the diff, which must contain only the declared keys.
- The options-dump fixtures (`tests/solver/fixtures/options_dump/*.txt`) are captured data with no
  regenerator. A rename changes them only through the commit's declared old → new key map, applied
  by the same `sed` as the source. Their diff must contain nothing else.
- "Identity" below means: the QP oracle replay's base arm over the 88 checked-in fixture dumps is
  byte-identical to the step's parent (the `fixres.sh` method of the fallback-removal note), and
  `TraceV1Fixtures.*` / `HumanTraceGoldens.*` pass without regeneration.

| step | commit | verification |
|---|---|---|
| 0 | Owner answers on Q1-Q3 (section 12). The flip ruling may stay pending; the sequence does not wait for it. | — |
| 1 | B3: `kRestorationStalled` and its string | build; `ctest -R 'StopReason\|Sqp.*Restoration\|TraceV1\|ResultMessage'`; trace goldens regenerated **only if** a golden carries the string (declared); CHANGELOG line |
| 2 | B6: remove `StopReason::kInconsistentEqualities`, renumber | build; `ctest -R 'StopReason\|EnumNames\|ResultMessage'`; identity |
| 3 | B24: `kStopSkippingPhases{s}` | build; `ctest -R 'Message\|Stop\|TraceV1\|HumanTrace'`; goldens regenerated if a golden carries the kind (declared) |
| 4 | B9: the `Sqp` prefix on the elastic ladder types | build; `ctest -R 'Elastic\|TraceV1'`; identity (JSON keys unchanged) |
| 5a | B10, B12a, B12b: the advanced option renames, plus the validation messages | build; `ctest -R 'Options\|Validate'`; dump fixtures re-keyed by the declared map; options reference regenerated |
| 5b | B22b: `dense_policy` (engines and `SymmetricFactor::Options`) | the same as 5a, plus `ctest -R 'Dense\|SymmetricFactor'` |
| 5c | remove the two engine `linear.max_dense_dimension` fields | the same as 5a; sizeof pins re-observed (declared) |
| 6a | B20: `QpSolveOverrides` → `detail` | build; full `ctest` (31 test files touch it); install smoke (`scripts/check_install_smoke.sh`) |
| 6b | B23: the solve-context tallies → `linear::detail` | build; `ctest -R 'Counters\|Linear\|Backend'`; install smoke |
| **7** | **The experimental-options interface, empty** (no keys): §2.4-2.8 and 2.11 for options; `OptionTier::kExperimental`, `OptionInfo::since`; dump, info and reference sections; tombstone machinery; `range_admits` plus the disassembly-pin extension; `IpmOptions::experimental` and `SqpOptions::experimental` (sizeof pins re-observed, declared); the `experimental/` install rule; the umbrella-completeness check exempts `include/hven/experimental/`; `QpEngine(…, const QpExperimental &)` threaded through every construction site; the fingerprint overload; the generic QP-dump token, with the legacy tokens read | build Debug and Release; full `ctest`; `ExperimentalOptions.*`; the **registry probe** in the seam executable; options reference regenerated (new empty sections only); identity; install smoke |
| **8** | **O3: core and diagnostics** (section 4), with `ExperimentalCounters` (empty registry) in each diagnostics block; `TerminalCertificateCounters` nesting; `dep_gray_*`; the `qp_inexact_accepted_*` renames wait for step 10 | build; full `ctest`; trace goldens regenerated (declared: the counters object only; the review checks no `iter` line moved); `dump_counters` tests; `counters.md` updated |
| 9a | `qp.stationarity_witness_reading` + 26 witness counters → experimental key and counters; `StationarityWitnessCounters` deleted | build; `ctest -R 'Witness\|Options\|Counters'`; identity; the witness tests set the key and expect the same counts under the new names |
| 9b | Remove the QPD arms: 5 options, 14 counters, `QpdCounters` / `qpd`; the 3 cycle counters stay as plain diagnostics fields; the legacy QP-dump tokens `rk`, `db`, `rb`, `eb`, `pt` are still READ by the replay and refused with a clear message if set (no fixture sets them: `grep` before the commit) | build; `ctest -R 'QpCycleProof\|QpWalkDegen\|Qpd\|Options'`; identity; options reference regenerated; the description lint now passes |
| 9c | `qp.converged_refinement`, `qp.strict_row_certificate` and their owned counters → experimental, **default false in both branches** | build; full `ctest` (the walk-degen tests move to `QpExperimental{...}`, same expectations); identity; options reference regenerated |
| 9d | `sqp.restoration_slack_reset`, `sqp.restoration_proximity` (its `kLbfgsDamped` refusal moves with it), `sqp.row_scaling_power_of_two` | build; `ctest -R 'Options\|Validate\|Restoration\|Scaling'`; identity; dump fixtures lose the three lines (declared); options reference regenerated |
| 10 | O1: `QpInexactReason`, the three carriers, the doc rewrite, `docs/qp-subproblems.md`, the counter renames | build; `ctest -R 'QpInexact\|Certificate\|Ledger\|Callback'`; a new mapping test; trace goldens regenerated (the new `qp_inexact_reason` key in the `sqp` block, declared) |
| 11 | O5: the iteration shape (section 6); examples 09 and 10 | build; full `ctest`; trace goldens regenerated (declared: the `iter` structure); **`HumanTraceGoldens.*` must pass without regeneration** |
| 12 | O4: the trace key renames (section 5) and the schema doc | build; `ctest -R 'TraceV1\|HumanTrace\|JsonLines'`; goldens regenerated (declared: keys only, values byte-identical after a key-map normalization) |
| 13 | Docs: `stability.md`, `migration-0.2.md` sections, `counters.md` stability section, `README.md`, `getting-started.md`, example 08; CHANGELOG consolidation (section 9) | the docs build, if any; `ctest -R OptionsReference`; examples build and run |
| 14 | **Branch A only:** the flip (section 10) | full `ctest` Debug and Release; goldens and pins re-derived (declared); evidence cited |
| 15 | Re-run the inventory's §6 method from `f5a55bc7e` to the head; confirm every row of §7 is done; run `scripts/check_patch_surface.sh` once against itself (`HEAD..HEAD`, empty) to prove the gate runs | — (the owner tags v0.2.0 and merges) |

After the tag: `qp-indep` rebases onto v0.2.0, re-plumbs onto the experimental keys `qp.metric_free_independence` / `qp.independence_sigma_tol` (ids 7, 8) and 26 owned counters `qp.indep_*`, and lands for v0.2.1. The `check_patch_surface.sh v0.2.0..HEAD` gate must pass on that landing.

Measurement note: steps 1-13 are behaviour-neutral by construction and are verified by counters
and identity only. No timing is taken or quoted. Step 14 carries the flip's own evidence.

---

## 12. Open questions for the owner

1. **Q1. The five QPD arms: remove them, or keep them as experimental keys?** They were never
   evaluated as defaults, and the cycle-proof memory now covers the default path. Keeping them as
   keys costs nothing in API (5 keys, 14 counter slots) but keeps five unexercised code paths in
   the walk. **Recommendation: remove.** The commit is revertible from history if a later
   degeneracy round wants an arm back, and it would then return as an experimental key.
2. **Q2. `linear.dense_factorization` → `dense_policy` (B22b)?** Rule O (a field holding an option
   enum takes the enum's name) says rename. The inventory noted the "context word" waiver.
   **Recommendation: rename now.** After v0.2.0 it costs a minor release, and the field is
   post-freeze, so tycho has never set it.
3. **Q3. The SQP counter core: is the 21-field list in section 4 right?** This is the one list the
   stable promise freezes. **Recommendation: accept as listed.** It covers tycho's two reads and
   hven-bench's headline columns, and anything missed can be promoted from diagnostics in a minor
   release, while demoting a core field costs a migration entry.

(The flip ruling is not asked again here; section 10 carries both branches.)

---

## 13. Method and confidence

- **Read for this note:** the inventory; the fallback-removal note; `git diff 4e4100ac7..origin/m8`;
  `origin/qp-indep`'s diff against m8; the options machinery (`detail/core/options_registry.h`, the
  four field tables, `src/sqp/sqp_options.cpp`, `option_info_builder.h`, `options_reference.h`,
  `tests/solver/test_options_dump.cpp`); `core/solver_counters.h`; `solver/iteration_record.h`;
  `solver/solve_result.h`; `trace/trace.h`; `docs/trace-schema-v1.md`; the naming rules
  (`2026-11-m8-ap2-b8-naming.md`); the terminal-certificate types; and hven-bench's option-override
  code (`lanes/hven/hven_bench_cell.cpp` sets options by hand-written string dispatch with
  `if constexpr (requires ...)` guards, which the by-name setter replaces).
- **Prior art** is from documentation only (section 2.2's links). No other solver's source was
  read. Where a page did not state a fact, the table says what the documentation does say.
- **Not done:** no build, no run. The counter-move test-reference estimate (about 260) is the
  inventory's. The converged-refinement-only counter list in §2.12 is a candidate list that the
  implementer confirms per header, as stated there.
