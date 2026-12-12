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

**Revision 2 (2026-12-11).** Revised after a design review (13 findings, all accepted; each was
checked against the code at `2e26c032b` first). Section 14 records every finding, its disposition
and where the note changed. The main changes: experimental key tags carry identity only and every
typed operation goes through the library (2.3-2.6); the QP dump records the complete experimental
configuration (2.8); the experimental counter store carries its own written-bitmap (2.9); the
inexact reason is kept from the raw QP answer, with an explicit disposition (3); the generated
references become the complete user contract (8); the commit plan states every fixture and pin
change and labels each step honestly (11).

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
- **Patch compatibility, defined** (coordinator ruling on the review). A patch release is
  compatible when both hold: (1) **source**: every program that compiled against v0.2.0's headers
  compiles against v0.2.1's with the same meaning, except that naming a removed experimental tag
  is a compile error; (2) **object**: an object file compiled against v0.2.0's installed headers,
  linked against the v0.2.1 archive, behaves as v0.2.1 documents. In particular it sees v0.2.1's
  experimental defaults and ranges, and it gets a refusal naming the change when it touches a key
  that v0.2.1 removed or retyped. hven ships as a static library, so "header and library always
  match" is not assumed: package upgrades, incremental builds and prebuilt consumer objects all
  break it.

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
| (new) `QpCounters::certificate_gate_refusals`, `SqpCounters::certificate_gate_refusals` | not in the inventory | **remove**. No code writes it (`solver_counters.h:764`: "RESERVED ... no code path writes the field now"); only the SQP folds (`sqp_solver.cpp:2120, 7462, 10163, 10286, 11252`), three seam asserts and the bench QPC side file read it. |
| (new) public `options_fingerprint(const QpOptions &, int)` (`qp_types.h:298`) | not in the inventory | **move to `hven::detail`** (section 2.8). Its only callers are library internals and tests; once experimental QP settings leave `QpOptions` it cannot describe an engine's configuration. |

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
7. **R7. Object compatibility.** An object compiled against an older patch's headers gets the
   current library's defaults, ranges and refusals (section 0, "Patch compatibility"). No default,
   range or liveness fact is compiled into a caller's object.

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
   and the dump spelling is the accepted by-name input, so the same release replays a dumped run
   exactly. Across releases an unset key follows the CHANGELOG's default changes (the options dump
   records what the caller asked for). The QP dump, which is hven's replay artifact, records the
   complete effective experimental configuration, so it replays exactly across a default change
   (section 2.8).
6. **Old objects stay correct.** No surveyed C++ library with typed options states what an object
   compiled against an older header sees after an upgrade. In hven a key tag carries identity only,
   and every typed read or write asks the library (section 2.4).

### 2.3 The decisions

| # | decision | one-line reason |
|---|---|---|
| E1 | The container is a stable value type, `hven::ExperimentalOptions`, held as the last member `experimental` of `IpmOptions` and `SqpOptions`. | One `std::vector`-sized member: its `sizeof` never depends on the key set (R2). |
| E2 | Keys are tag types in `hven::experimental`, in `<hven/experimental/options.h>`, outside the stable surface. A tag carries **only** its immutable identity: `id`, `name`, `value_type`. | Typed names (R1). Removal is a compile error for a rebuilt caller (R3). The include is the opt-in. No default, range or liveness is compiled into a caller (R7). |
| E3 | Access is typed (`set<Key>(v)`, `get<Key>()`) and by name (`set("qp.x", "true")`, `set("qp.x", ExperimentalValue{true})`). | Typed for C++, by name for tools, files and bindings. One code path validates all of them. |
| E4 | Unknown, removed (tombstoned), retyped, wrong-type, out-of-range and wrong-engine keys throw `std::invalid_argument` at `set` / `get` / `is_set` / `reset` (identity, type, range) or at `validate` (engine, cross-field). | R3. Errors surface at the line the caller wrote. |
| E5 | Only explicitly set keys are stored and printed. A key set to its default value is still stored and still printed. | The default dump is invariant under additions (R2). An explicit setting survives a later default flip. |
| E6 | Engines resolve the container once, into `detail::{Qp,Sqp,Ipm}Experimental` plain structs, at construction and at `set_options()`. | R5: per-iteration code reads a `bool`, as it does for any option today. |
| E7 | A key is named `<layer>.<words>` (`qp.`, `ipqp.`, `ssn.`, `sqp.`, `ipm.`), with rule O wording, and the tag is `<Layer><Words>`. | The name is the one it would graduate under, so graduation is a move, not a rename. |
| E8 | Experimental counters live in a fixed-capacity slot store, `ExperimentalCounters`, inside each counters struct's diagnostics block. The store carries a written-bitmap beside its slots. A counter has an immutable `id` (its identity) and a library-internal slot (its storage). | Adding a counter uses a slot and moves no layout (section 2.9). The bitmap lets the store answer "was this counter written" without the options. |
| E9 | The stability promise is: an experimental key may change or be removed in any release, a patch included. A removed key stays as a tombstone until 1.0. | Patch releases can carry research, and users get a clear error rather than a silent drop. |
| E10 | **Every typed operation is out of line.** The inline template members only pass `(K::id, type code of K::value_type)` and the value to functions defined in `src/solver/experimental_options.cpp`, which check the id against the library's registry (live, tombstoned, retyped, unknown) and the type code against the row, and supply the default and range. The library never includes the tag-generating headers and never instantiates a tag type. | R7 (an old object sees the current defaults and refusals). It also avoids two definitions of one tag type in a program: no tag type is defined in the library at all. |
| E11 | An id means one `(name, type)` pair forever. Changing a key's type gives it a new id (the name may stay); the old id becomes a tombstone of kind "retyped". Ids are never reused. | An old object's typed call carries the old id, so it is refused with a message naming the new type, never reinterpreted. |

### 2.4 Public shape

**`include/hven/solver/experimental_options.h`** (stable surface: the container, not the keys; the
umbrella includes it):

```cpp
namespace hven {

/// The value of one experimental option. An enum-typed key is carried as its integer value.
using ExperimentalValue = std::variant<bool, std::int64_t, double>;

/// The value type of an experimental key, as the library's registry records it.
enum class ExperimentalType : std::uint8_t { kBool, kInteger, kDouble, kEnum };

/// Whether the running library knows a key name (for tools and bindings; never throws).
enum class ExperimentalKeyState : std::uint8_t { kLive, kRemoved, kUnknown };

/// A key type from <hven/experimental/options.h>: identity only.
template <class K>
concept ExperimentalOptionKey = requires {
    typename K::value_type;
    { K::id } -> std::convertible_to<std::uint32_t>;
    { K::name } -> std::convertible_to<std::string_view>;
} && (std::is_same_v<typename K::value_type, bool> || std::is_same_v<typename K::value_type, Index> ||
      std::is_same_v<typename K::value_type, double> || std::is_enum_v<typename K::value_type>);

/// Options added between major revisions. See docs/stability.md and the "Experimental options"
/// sections of docs/options-reference.md. Every key may change or be removed in any release.
class ExperimentalOptions {
  public:
    // Typed access. Each call passes the key's id and type to the library, which checks that the
    // key is live in THIS library with THIS type, checks the value against the key's current
    // range, and supplies the current default. A removed or retyped key throws
    // std::invalid_argument naming the change; so does a value outside the range.
    template <ExperimentalOptionKey K> ExperimentalOptions &set(typename K::value_type v) {
        return set_checked(K::id, type_code<typename K::value_type>(), to_value(v));
    }
    template <ExperimentalOptionKey K> typename K::value_type get() const {
        return from_value<typename K::value_type>(get_checked(K::id, type_code<typename K::value_type>()));
    }
    template <ExperimentalOptionKey K> bool is_set() const {
        return is_set_checked(K::id, type_code<typename K::value_type>());
    }
    template <ExperimentalOptionKey K> void reset() {
        reset_checked(K::id, type_code<typename K::value_type>());
    }

    // By name, in the options dump's spelling ("true", "1e-06", "kName"). An unknown or removed
    // name, a value that does not parse as the key's type, or one outside its range throws
    // std::invalid_argument naming the key (and, for a removed key, its replacement).
    ExperimentalOptions &set(std::string_view name, std::string_view value);
    // By name with a typed value (tools and bindings): the same checks. An integer value is
    // accepted for a double key when it converts exactly; a bool is accepted only by a bool key;
    // an enum key accepts an integer that names one of its enumerators.
    ExperimentalOptions &set(std::string_view name, const ExperimentalValue &value);
    std::string get(std::string_view name) const;  // dump spelling; the current default if unset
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
    // All four defined in src/solver/experimental_options.cpp.
    ExperimentalOptions &set_checked(std::uint32_t id, ExperimentalType t, ExperimentalValue v);
    ExperimentalValue get_checked(std::uint32_t id, ExperimentalType t) const;
    bool is_set_checked(std::uint32_t id, ExperimentalType t) const;
    void reset_checked(std::uint32_t id, ExperimentalType t);
    // type_code / to_value / from_value: constexpr conversions between a C++ type and
    // (ExperimentalType, ExperimentalValue). They carry no key-specific fact.
};

/// The registry's view of one name in THIS library (no throw).
ExperimentalKeyState experimental_key_state(std::string_view name) noexcept;

}  // namespace hven
```

- **What is inline, and why that is safe.** The inline template bodies contain only the tag's
  identity (`K::id`, the type code) and type conversions. Neither ever changes for a given id
  (E11). Defaults, ranges, liveness, engine scope and doc text exist only in the library's
  registry, read through the four `*_checked` functions. An object compiled against v0.2.0's
  header therefore gets v0.2.1's default from `get<K>()`, v0.2.1's range check from `set<K>()`,
  and a refusal for a key v0.2.1 removed or retyped.
- `sizeof(ExperimentalOptions) == sizeof(std::vector<Entry>)`, which is 24 on Linux x86-64 (pinned;
  section 2.11). `Entry` and `ExperimentalValue` are part of the stable layout: changing either is
  a minor-release change.
- Ids are never reused (E11). A stale id can therefore not alias another key.
- `experimental_key_state` is what the Python binding uses to tell `KeyError` from `ValueError`
  without parsing a message (section 2.7).

**`include/hven/experimental/option_list.h`** (experimental surface) holds the one X-macro. It
defines nothing else, so library TUs can expand it without defining a tag type:

```cpp
// X(Tag, id, "name", Type)
// ids are append-only and never reused. A removed key's row is deleted here and its id moves to
// the library's tombstone table; a retyped key gets a new row with a new id (E11).
#define HVEN_EXPERIMENTAL_OPTION_KEYS(X)                                                           \
    X(QpStationarityWitnessReading, 1, "qp.stationarity_witness_reading", bool)                   \
    X(QpConvergedRefinement,        2, "qp.converged_refinement",        bool)                    \
    X(QpStrictRowCertificate,       3, "qp.strict_row_certificate",      bool)                    \
    X(SqpRestorationSlackReset,     4, "sqp.restoration_slack_reset",    bool)                    \
    X(SqpRestorationProximity,      5, "sqp.restoration_proximity",      double)                  \
    X(SqpRowScalingPowerOfTwo,      6, "sqp.row_scaling_power_of_two",   bool)
```

**`include/hven/experimental/options.h`** (experimental surface; the umbrella does not include
it; callers include it as the opt-in) generates the tags:

```cpp
#include <hven/experimental/option_list.h>
#include <hven/solver/experimental_options.h>

namespace hven::experimental {
#define HVEN_DETAIL_EXPERIMENTAL_TAG(T, i, n, Ty)                                                  \
    struct T {                                                                                     \
        using value_type = Ty;                                                                     \
        static constexpr std::uint32_t id = i;                                                     \
        static constexpr std::string_view name = n;                                                \
    };
HVEN_EXPERIMENTAL_OPTION_KEYS(HVEN_DETAIL_EXPERIMENTAL_TAG)
#undef HVEN_DETAIL_EXPERIMENTAL_TAG
}  // namespace hven::experimental
```

`qp-indep` (v0.2.1) appends ids 7 and 8: `QpMetricFreeIndependence` and
`QpIndependenceSigmaTol`. An enum-typed key declares its enum in `option_list.h` too (an
experimental enum is part of the experimental surface), and gets its `EnumTraits` specialization
in `detail`, as the option enums do today. Adding an enumerator is a range change of that key; a
different enum type is a retype (E11).

**The rule that keeps the library tag-free.** No file under `src/` or `include/hven/` (other than
`include/hven/experimental/options.h` and `counters.h` themselves) includes
`<hven/experimental/options.h>` or `<hven/experimental/counters.h>`. Library code includes only
the `*_list.h` macro headers and expands them with its own row macros. `check_export_contract.sh`
enforces this (step 7).

Usage:

```cpp
#include <hven/hven.h>
#include <hven/experimental/options.h>  // the opt-in

hven::SqpOptions o;
o.experimental.set<hven::experimental::QpStrictRowCertificate>(true);
o.experimental.set("qp.converged_refinement", "true");  // the same registry, by name
```

### 2.5 The registry (library-internal)

**`include/hven/detail/solver/experimental_registry.h`** holds one metadata table per layer, keyed
by id. The library is the only reader. Each row reuses the existing `OptionRange` vocabulary
(`r_any`, `r_gt`, ...):

```cpp
// X(id, member, default, absent, range, "since", "doc")
//   default: the value an unset key takes in THIS library (may change in any release)
//   absent:  the value that reproduces the solver's behaviour from before the key existed
//            (immutable; used only to read a QP dump that predates the key, section 2.8); the
//            token kNoAbsent when no value does, and such a dump then refuses
//   doc:     the complete user contract (section 8); the reference and nothing else prints it
#define HVEN_EXPERIMENTAL_QP_OPTIONS(X)                                                            \
    X(1, stationarity_witness_reading, false, false, r_any(), "0.2.0", "...")                      \
    X(2, converged_refinement, <A: true | B: false>, false, r_any(), "0.2.0", "...")               \
    X(3, strict_row_certificate, <A: true | B: false>, false, r_any(), "0.2.0", "...")
#define HVEN_EXPERIMENTAL_SQP_OPTIONS(X)                                                           \
    X(4, restoration_slack_reset, false, false, r_any(), "0.2.0", "...")                           \
    X(5, restoration_proximity, 0.0, 0.0, r_ge(0.0), "0.2.0", "...")                               \
    X(6, row_scaling_power_of_two, false, false, r_any(), "0.2.0", "...")
#define HVEN_EXPERIMENTAL_IPM_OPTIONS(X) /* empty at v0.2.0 */

// The tombstones: X(id, "name", kind, "in", "replacement or remaining behaviour"), kind one of
// kRemoved, kGraduated, kRetyped. Never deleted before 1.0.
#define HVEN_EXPERIMENTAL_REMOVED_OPTIONS(X) /* empty at v0.2.0 */
```

- **One source per fact.** Identity (id, name, type) lives in `option_list.h` and nowhere else.
  Everything else lives in this file and nowhere else. The library expands both macros into
  constexpr arrays in `src/solver/experimental_options.cpp`.
- **Resolved structs.** The same tables generate `detail::QpExperimental` (in
  `detail/qp/qp_experimental.h`), `detail::SqpExperimental` (which holds a `QpExperimental qp;`) and
  `detail::IpmExperimental`. Each member's type comes from `option_list.h` and its default member
  initializer from this table's `default` column. These are `detail` types, so their layout may
  change in any release.
- **Scope** follows from the table a key sits in. QP, IPQP, SSN and SQP keys apply to `SqpOptions`;
  IPM keys apply to `IpmOptions`. The QP-layer keys (the `qp.`, `ipqp.` and `ssn.` tables) are the
  ones the QP dump records (section 2.8).
- **Consistency checks.** These live in `src/solver/experimental_options.cpp`. Each is a
  `static_assert` over the generated constexpr arrays:
  - every id in `HVEN_EXPERIMENTAL_OPTION_KEYS` has exactly one metadata row, and every metadata
    row's id is in it;
  - ids are unique, and no tombstone id equals a live id;
  - a live name appears once; a tombstoned name may equal a live name only for kind `kRetyped`;
  - the name's layer prefix matches its table;
  - every `default` and `absent` value is of the key's type and inside its range.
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
| removed tag, rebuilt caller | compile time | the tag no longer exists, so naming it is a compile error. The CHANGELOG and the reference's tombstone table name the replacement. |
| removed tag, caller object built against an older header | every typed call (`set<K>`, `get<K>`, `is_set<K>`, `reset<K>`) | the removed-name message above, found by the tag's id |
| retyped key, caller object built against an older header | every typed call | `experimental option 'qp.x' (id 7, bool) was retyped in 0.2.2 to double (id 9); rebuild against the current <hven/experimental/options.h>` |
| value does not parse / wrong type | `set(name, value)`, `set(name, ExperimentalValue)` | `experimental option 'qp.x' takes a bool ('true' or 'false'); got 'yes'` |
| out of range | `set` (every form) | `experimental option 'sqp.restoration_proximity' (-1) must be finite and >= 0` |
| wrong engine | `validate(IpmOptions)` / `validate(SqpOptions)` | `IpmSolver: experimental option 'qp.x' applies to SqpSolver only` |
| cross-field | the engine's `validate()` | as today's hand-written checks |

`validate()` re-checks every stored entry against the registry (live, type, range). That is
cheap, and it covers a container whose entries were stored before a check that `set` could not
have made, for example an engine-scope rule.

### 2.7 Dump, reference, info rows, bindings

- **`dump_options`.** After every stable line, one line per set entry, in id order:
  `experimental.qp.converged_refinement = true`. A default options value prints no experimental
  line. The `experimental` member is one row of the top-level `IpmOptions` / `SqpOptions` table:
  `X(experimental, r_any(), "...")`, so the arity check counts it. The dump and info visitors
  dispatch on `ExperimentalOptions` with `if constexpr`. `render_option_value`'s existing
  `static_assert` forces every visitor to handle the type, so a future visitor cannot drop it
  silently.
- **`OptionTier`** gains `kExperimental`. **`OptionInfo`** gains `std::string since;`, which is
  empty on stable rows. `ipm_option_info()` / `sqp_option_info()` append one row per live key
  of that engine: name `experimental.<key>`, the default, range, doc, tier `kExperimental`.
  `options_reference.h` gains `const std::vector<RemovedExperimentalOption> &removed_experimental_options();`
  with `struct RemovedExperimentalOption { std::string name; std::string kind; std::string removed_in; std::string replacement; };`.
- **`write_options_reference`** gains, per engine, an "Experimental options (`experimental.`)"
  section:
  - the stability paragraph (section 2.10);
  - the table: Option, Type, Default, Range, Since, Description (the full doc, section 8);
  - under each key, the experimental counters it owns (name and full doc, section 2.9);
  - one shared table, "Removed experimental options": name, kind, in, replacement.

  The checked-in `docs/options-reference.md` is regenerated with the `options-reference` target and
  never hand-edited. `OptionsReference.*` fails on drift. Its preamble no longer says "the header
  comments carry the full contract": section 8 makes the reference the contract.
- **Description lint.** A new test `OptionsReference.DescriptionsStandAlone` fails on any option or
  counter description containing `docs/notes/`, a source path (`.h`, `.cpp`), a round codename, or
  a `detail::` name. Matching is a pattern plus an allowlist. The codename pattern is
  parenthesized or bare uppercase-and-digit tokens such as `(QPD R1a)`, `(QPD-P)`, `TU-0`, `RF-1`,
  `M8 QPC`. Today the five `qp.degeneracy_*` rows fail it; they are removed in step 9b.
- **Python bindings** (not built yet; `bindings/` is empty). The binding milestone exposes:
  - `SqpOptions.experimental` as a mapping: `o.experimental["qp.converged_refinement"] = True`,
    `del o.experimental[k]`, `k in o.experimental`, `o.experimental.items()`.
  - **Conversion.** Python `bool` → `ExperimentalValue{bool}`, `int` → `std::int64_t`, `float` →
    `double`, each passed to `set(name, const ExperimentalValue &)`. A Python `str` goes to the
    by-name string parser `set(name, std::string_view)` (an enum key is set by its enumerator name
    this way). Any other Python type raises `TypeError` in the binding before C++ is called.
  - **Errors, without parsing messages.** The binding first calls `experimental_key_state(name)`:
    `kUnknown` or `kRemoved` raises `KeyError`, carrying the message `get(name)` would throw (the
    binding calls it to obtain the text). For a live key it then calls the setter, and any
    `std::invalid_argument` from it raises `ValueError` with the C++ message.
  - `hven.experimental_options("sqp")` returns the info rows.
  - No per-key Python attribute exists, so adding a key needs no binding change.

### 2.8 How the engine reads it

- **Resolution.** `detail::resolve_experimental(const ExperimentalOptions &)` returns
  `SqpExperimental` / `IpmExperimental`: one pass over the stored entries, each copied into its
  member through a generated switch on id. `SqpSolver`'s and `IpmSolver`'s implementation objects
  store the resolved struct beside their options. They resolve it in the constructor and in
  `set_options()`, right after `validate()`. Nothing reads the container after that.
- **`QpEngine`.** Its constructor takes `const detail::QpExperimental &` with **no default
  argument**, so every construction site that is compiled must pass the resolved value or fail to
  compile. The known sites are the main engine, elastic rung engines, the cap-retry engine, the
  restoration sub-solve's engines, the oracle and seam tests, the replay tools
  (`tests/qp/oracle_harness/qp_oracle_replay.cpp:213, 318`, `qp_trace_replay.cpp:258`) and two
  optional bench targets (`bench/ssn_safeguard_probe.cpp:176`, `bench/ipqp_e1_arm.h:527`). Because
  the compiler only catches compiled sites, step 7 configures with every optional target on
  (section 11, "Coverage"). QP-level tests that build an engine directly write
  `detail::QpExperimental{.converged_refinement = true}`, with no registry involved.
- **Restoration sub-solve.** It copies the parent's `SqpOptions`, `experimental` included, and the
  copy is resolved again.
- **Hot-handle reuse gate.** `options_fingerprint` moves to `hven::detail` (it leaves
  `qp_types.h` for `detail/qp/walk/walk_engine.h`) and becomes
  `detail::options_fingerprint(const QpOptions &, const QpExperimental &, int threads)`.
  - It folds every `QpOptions` field as today, then, for **every** `QpExperimental` member in id
    order, the triple `(id, type code, value bits)`: `fold(id); fold(type); fold(bits)`. Folding
    the id makes two different `true` members hash differently.
  - Nothing is folded "only when not default": the fingerprint is compared only between engines
    in one process (its contract in `qp_types.h`), so it needs no cross-version stability. The
    gate compares fingerprints built by the same function, so reuse decisions are unchanged.
  - The engine's reuse gate always calls the three-argument form with the engine's own resolved
    value. There is no form without `QpExperimental`.
  - The coverage test (`Options.TheOptionsFingerprintCoversEveryQpOptionsField`) gains a generated
    loop over `QpExperimental`'s members. It asserts two things: each single-member flip moves the
    fingerprint away from the default's, and the single-member flips' fingerprints are pairwise
    distinct.
  - Callers today: `walk_engine.h:2490`, `tests/qp/seam/test_qp_walk_degen.cpp:97-108`,
    `tests/solver/test_dense_auto.cpp:225`, `tests/solver/test_options.cpp:773-778`. No bench,
    example, tycho or hven-bench code calls it (checked with `git grep` in both repositories).
- **QP dump: version 2 (`D4QP 2`).** The writer (`src/qp/qp_dump_writer.cpp`) writes version 2
  only. Version 2 is version 1 with three changes:
  1. The `result` line no longer carries the switch tokens `rk`, `db`, `rb`, `eb`, `pt`, `cr`,
     `src`. It keeps its outcome and information tokens (`status`, `minors`, `facts`, `hkc`,
     `maxiter`, `tcr`) and the producer notes `src=external` and `mm=<name>`.
  2. A new line follows `result`:
     `experimental qp.converged_refinement=false qp.stationarity_witness_reading=false qp.strict_row_certificate=false`.
     It lists the **complete effective configuration** of every live QP-layer key, by canonical
     registry name, sorted by name, in dump spelling. A default value is written like any other.
     Because every live key is written, a later default change cannot change what the dump
     replays.
  3. The header line is `D4QP 2`.

  **Reading** (`tests/qp/support/qp_dump.h` and `tests/qp/oracle_harness/qpio.py`; both get a
  version dispatch, one function per version):
  - **Version 2.** Every name on the `experimental` line must be a live QP-layer key: a tombstoned
    name refuses with the tombstone message, and an unknown name refuses. A live QP-layer key the
    line does not name (the dump predates the key) takes the key's immutable `absent` value, or
    the read refuses when the key has none (`kNoAbsent`). Any `result` token outside version 2's
    documented list refuses. A non-external dump without an `experimental` line refuses.
  - **Version 1** (the 88 checked-in fixtures under `tests/qp/fixtures/`). Its own parser, with
    version 1's historical rule: an absent switch token means false. `cr=1` maps to
    `qp.converged_refinement`, `src=1` to `qp.strict_row_certificate`. `rk=1`, `db=1`, `rb=1`,
    `eb=1` and `pt=1` refuse after step 9b, naming the removal ("the degeneracy arms were removed
    in 0.2.0"); none of the 88 fixtures carries one (checked: the fixtures' `result` lines carry
    only `hkc=` (24) and `src=external` (2)). Live keys version 1 never recorded
    (`qp.stationarity_witness_reading`, and every later key) take their `absent` value. Version 1's
    informational tokens are an explicit allowlist: the outcome tokens above, `src=external`,
    `mm=<name>`, and the scratch tokens `docs/qp-dump-format.md` lists under "Not recorded". Any
    other token refuses. The allowlist is fixed by reading all 88 fixtures in the step-7 commit.
  - **External dumps** (`src=external` on the `result` line, written by `qpio.write_dump` and
    `mm_convert.py`). An external dump is a problem, not a recorded solve. It runs on the replaying
    library's default `QpOptions` and default experimental configuration, as version 1's external
    dumps run on default `QpOptions` today. It carries no `experimental` line. The Python producer
    writes `D4QP 2` from step 7 on.
  - `docs/qp-dump-format.md` documents both versions. A new QP-layer key needs no format change:
    it appears on the `experimental` line by name.
- **Cost.** One resolution per construction (fewer than 10 entries); zero per iteration.

### 2.9 Experimental counters

```cpp
// include/hven/core/experimental_counters.h (stable surface: the container; the umbrella
// includes it)
inline constexpr std::size_t kExperimentalCounterSlots = 128;

template <class K>
concept ExperimentalCounterKey = requires {
    { K::id } -> std::convertible_to<std::uint32_t>;
    { K::name } -> std::convertible_to<std::string_view>;
};

class ExperimentalCounters {
  public:
    // Typed and by-name reads go through the library: the id (or name) is checked against the
    // registry and mapped to its slot there. A removed counter throws std::invalid_argument
    // naming the removal. A live counter that was not written reads 0; written<K>() tells the
    // two apart.
    template <ExperimentalCounterKey K> Index get() const { return get_checked(K::id); }
    template <ExperimentalCounterKey K> bool written() const { return written_checked(K::id); }
    Index get(std::string_view name) const;
    bool written(std::string_view name) const;
    /// The written live counters, ascending by id: (name, value).
    std::vector<std::pair<std::string, Index>> written() const;
    /// Slot-wise sum and written-bit OR (the QP -> SQP folds).
    ExperimentalCounters &operator+=(const ExperimentalCounters &);
    bool operator==(const ExperimentalCounters &) const = default;

  private:
    std::array<Index, kExperimentalCounterSlots> slots_{};
    std::array<std::uint64_t, kExperimentalCounterSlots / 64> written_bits_{};
    Index get_checked(std::uint32_t id) const;      // src/core/experimental_counters.cpp
    bool written_checked(std::uint32_t id) const;   // likewise
    friend struct detail::ExperimentalCounterAccess;  // the library's slot accessor
};
```

- **Identity and storage are separate.** `<hven/experimental/counter_list.h>` holds
  `X(Tag, id, "name")`; `<hven/experimental/counters.h>` generates the tags from it (identity
  only, as for options). The library's table
  `detail/core/experimental_counter_registry.h` holds
  `X(id, slot, owner_option_id or 0, layers, "since", "doc")`.
  - Counter ids are never reused. Slots are never reused before 1.0, and slot numbers never leave
    the library: no public header, dump, trace or docs page carries one.
  - Because callers only ever pass ids, a minor release may re-lay the slots (for example to raise
    the capacity) without affecting any caller's code.
  - Tombstones exist for counter ids and names, as for options.
  - A counter's owner is a `bool` option key, or 0 for "no owner". A `static_assert` refuses a
    non-bool owner.
- **Activation.** The store answers "was this counter written" by itself, so no consumer needs
  the options:
  - At the start of every solve that writes a store (`QpEngine::run`, `SqpSolver::solve`, the
    restoration sub-solve, `IpmSolver::solve`), the library calls
    `detail::activate_experimental_counters(store, resolved)`. It sets the written bit of every
    unowned counter of that layer, and of every owned counter whose owner key's **effective** value
    in `resolved` is `true`.
  - The folds (`operator+=`) OR the bits, so an SQP store's bit is set when any folded QP solve had
    it set.
  - A counter whose bit is clear is never emitted. Its slot is 0 by construction: the hot path
    increments only under its owner's guard. A debug-build assertion in the trace writer checks
    that no clear-bit slot is non-zero.
- **Hot path.** The engine increments `detail::exp_slot(c.diagnostics.experimental, kExpSlotFoo)++`
  with a constexpr index from the library's table (the friend accessor). That costs what a field
  costs.
- **Capacity.** 128 slots plus a 128-bit bitmap: `sizeof(ExperimentalCounters) == 1040` on Linux
  x86-64 (pinned). The witness reading needs 26, the converged-refinement keys own 6 (section
  2.12), and `qp-indep` needs 26, which leaves 70. Raising the capacity changes the layout, so it
  is a minor-release change. A `static_assert` fails the build when the slots run out.
- **Emission.** The trace's `counters.diagnostics.experimental` object, `dump_counters`'
  `diagnostics.experimental.<name>` lines and `written()` all list exactly the written live
  counters, by name: `counters.diagnostics.experimental: {"qp.witness_reads": 12, ...}`. Nothing
  beyond the counters struct itself is passed to the trace sink: `SqpSolveEndInfo` and
  `IpmSolveEndInfo` are unchanged by this section.
- **The owner is part of the name.** An experimental counter is named with its owner's layer
  prefix: `qp.witness_reads`, `qp.indep_tests`. When a key graduates, its counters move into the
  diagnostics struct (or the core) under the same words without the prefix (section 2.10).

### 2.10 The stability promise and the lifecycle

This text goes verbatim into `docs/stability.md` (new) and the reference's experimental section:

> **Stability tiers.** hven follows Semantic Versioning before 1.0 as follows: a **patch** release
> (0.2.x) changes no public API; a **minor** release (0.x.0) may change it, and every change is
> listed in `CHANGELOG.md`. "No public API change" means two things. Code that compiled against
> the previous patch compiles against the new one with the same meaning (naming a removed
> experimental key is the one exception: it stops compiling). And an object file compiled against
> the previous patch's headers, linked with the new library, behaves as the new release documents,
> including its experimental defaults, and refuses a removed or retyped experimental key by name.
> - **Stable options** (the user tier: top-level fields, `common.`, `termination.`, `qp.`,
>   `linear.`) change only in a minor release, each change with a migration entry.
> - **Advanced options** (`advanced.`) change only in a minor release, each with a CHANGELOG line.
> - **Experimental options** (`experimental.`) may be added, changed, given a new default, or
>   removed in **any** release, a patch included. They are not subject to deprecation. Each change
>   has a CHANGELOG line. A removed key is refused with the name of its replacement, never ignored.
> - **Counters:** the core fields are stable options' peers. The `diagnostics` block may change in
>   any minor release and may be removed in a future one. Its `experimental` store follows the
>   experimental-options rule.
> - **Iteration records:** the per-engine blocks (`IpmIterationInfo`, `SqpIterationInfo`) are
>   stable. The `diagnostics` member (`IpmIterationDiagnostics`, `SqpIterationDiagnostics`) may
>   change in any minor release, never in a patch.
> - **The trace** (schema v1) is frozen at 0.2.0 except two extensible regions, which follow the
>   tiers of the C++ members they mirror: `solve.end.counters` (the counter tiers above) and
>   `iter.diagnostics` (the iteration-diagnostics tier above). A v1 reader already ignores unknown
>   keys; inside these two regions it must also accept a missing key, read as absent. Any change
>   outside them is schema v2.
> - Anything under `hven/detail/` or in namespace `hven::detail` is internal: not API at all.

**Lifecycle**

| event | when | what the implementer does |
|---|---|---|
| **add** | any release | an `option_list.h` row (next id, name, type), a registry row (default, absent, range, since, full doc), the resolved member, the read site, its counters (owned, section 2.9), a line in the experimental perturbation helper and its fixture (section 2.11), a CHANGELOG line, regenerate the reference |
| **change range / meaning** | any release | the registry row, a CHANGELOG line with evidence when behaviour moves, regenerate |
| **flip default** | any release | the registry row's `default` (never `absent`), a CHANGELOG line with the measurement that justifies it, regenerate the reference and any goldens the default path moves (a declared re-derivation per CLAUDE.md §7). Old objects see the new default with no rebuild. |
| **retype** | any release | a new `option_list.h` row (new id; the name may stay), its registry row, a `kRetyped` tombstone for the old id naming the new type, a CHANGELOG line |
| **graduate** | minor release only | (1) evidence, as for any default; (2) a field with the same words in the right stable struct and tier; (3) the key and its counters are deleted, and a `kGraduated` tombstone `"graduated in 0.x.0 to <dump name>"` is added; (4) owned counters become diagnostics or core fields with the same words; (5) a migration entry and a CHANGELOG line |
| **remove** | any release | delete the rows and the code path; add a `kRemoved` tombstone with the behaviour that remains; add a CHANGELOG line. A QP dump that recorded the key then refuses to replay, by name. |

Graduation does **not** keep an alias window (scikit-learn's no-op import, Vulkan's aliases). A
value that sets two places would need a precedence rule. The tombstone message names the exact
replacement, so the fix is one line.

### 2.11 Tests

| test | proves |
|---|---|
| `ExperimentalOptions.*` (new, `tests/solver/test_experimental_options.cpp`) | typed set/get/is_set/reset; by-name round trip in dump spelling; by-name typed `set(name, ExperimentalValue)` with each conversion rule of section 2.4; `experimental_key_state`; every refusal row of section 2.6 that the production registry can reach, with messages checked for the key name; an explicit default is stored and printed; `==`; copy and move |
| `OptionsDump.*` | **Stable fixtures are unchanged by any key addition.** `sqp_default.txt`, `ipm_default.txt`, the five IPM preset fixtures and both `*_perturbed.txt` fixtures cover stable lines only: `ipm_all_perturbed()` / `sqp_all_perturbed()` leave `experimental` empty, `table_rows<T>()` skips the `experimental` row, and the "every field perturbed" test compares stable lines. New: `ExperimentalEntriesPrintAfterTheStableLines`; and `ExperimentalPerturbed`, which compares a new helper, `sqp_experimental_perturbed()` (every live SQP-scope key set to a non-default value), against `tests/solver/fixtures/experimental_dump/sqp_experimental_perturbed.txt` and fails when a live key has no line there. That fixture changes when a key is added, which a patch may do (it sits outside `options_dump/`). An IPM twin appears with the first IPM key. |
| sizeof pins (`test_options_dump.cpp`, axis 2) | Every value the round moves is re-observed in the step that moves it, and only there (section 11 lists each one). New pins: `static_assert(sizeof(ExperimentalOptions) == 24)` and `static_assert(sizeof(ExperimentalCounters) == 1040)` (Linux x86-64) |
| **the registry probe** (new, in the existing `HVEN_TESTING` seam executable that recompiles library TUs, `docs/testing.md`) | Under `HVEN_TESTING` the key list gains one probe row, `TestProbe` (`test.probe`, id 4294967295). In that executable the test asserts: the four option sizeof values equal the production literals; the default SQP and IPM dumps equal the production fixtures byte for byte; the probe can be set, dumped, resolved and refused on the wrong engine. This proves that an **addition** moves nothing stable. The probe row is test-only and never in a production object. It is recorded as a test-seam use, not a session-file deviation. |
| **the old-object simulation** (new, `hven_compat_tests`: a standalone executable built like the seam executable, recompiling the library TUs with `HVEN_TESTING` and not linking `hven::hven`) | It proves R7 in-tree, before any second release exists. A consumer TU, `tests/compat/old_consumer.cpp`, defines its own "old header" tags with the production tag macro: `ProbeDefault` (bool), `ProbeRetyped` (bool), `ProbeRemoved` (bool), and counter tags `ProbeCounterLive` and `ProbeCounterRemoved`. The library side of the same executable carries test-only registry rows that describe a **later** release: `ProbeDefault` live with default `true`; `ProbeRetyped`'s id tombstoned `kRetyped`, with the name live again as a `double` under a new id; `ProbeRemoved` and `ProbeCounterRemoved` tombstoned. The consumer asserts: `get<ProbeDefault>()` returns `true` (the library's default; the consumer's header has none); every typed call on `ProbeRetyped` throws a message naming "retyped" and "double", while `set("test.retyped", "0.5")` succeeds; every typed call on `ProbeRemoved` throws the removal message; `get<ProbeCounterRemoved>()` throws and `ProbeCounterLive` reads its written value; an `SqpOptions` built and copied in the consumer TU validates, resolves and destroys correctly in the library TUs. The library TUs define no tag type (the tag-free rule, section 2.4), so the program has one definition of each tag. |
| `scripts/check_patch_compat.sh BASE_TAG BUILD_DIR` (new) | The release-time proof of section 0's object rule, run before every patch tag. (1) It installs `BASE_TAG`'s headers from a temporary `git worktree` of the tag. (2) It compiles the **tag's** `tests/compat/consumer.cpp` against them, with the flags an installed consumer uses (`-DEIGEN_MAX_ALIGN_BYTES=32` included). (3) It links that object against `BUILD_DIR`'s `libhven.a` and runs it. The consumer is committed in this round and frozen at each tag. It constructs, copies and destroys every stable options, counters and result struct; runs one SQP and one IPM solve on the example problems and checks their statuses; sets and reads every experimental key and counter its tag knew, through the typed API, checking `get<K>()` against the running library's `sqp_option_info()` default; and exits non-zero on any failure. (4) It regenerates the ABI manifest (next row) and diffs it against the tag's. |
| the ABI manifest (`scripts/abi_manifest.sh BUILD_DIR`, new) | A text file of every public type's `sizeof` / `alignof`, every option and counter member's `offsetof` (generated from the field tables), a hand-listed set for the result and record structs, and the demangled defined symbols of `libhven.a` outside any `detail` namespace. The v0.2.0 manifest is committed at `tests/compat/manifest/v0.2.0.txt` in step 15. A patch must reproduce every layout line exactly and keep every symbol line (new symbols are allowed). |
| `scripts/check_patch_surface.sh BASE HEAD` (new) and its self-test `PatchSurface.SyntheticRanges` (new ctest, `tests/compat/test_patch_surface.sh`) | The script fails a patch range when it changes: a header under `include/hven/` outside `experimental/` and `detail/` (comment-only changes are allowed; the comparison strips comments with `clang -fpreprocessed -dD -E -P`, so generated header docs may improve in a patch); anything under `tests/solver/fixtures/options_dump/`; a sizeof pin line; or `tests/compat/manifest/`. The self-test builds throw-away repositories with one synthetic commit per rule, each expected to pass or fail: an experimental key appended, a `detail/` change, a `src/` change, a comment-only stable-header change, a regenerated reference, an `experimental_dump/` fixture change (all pass); a stable-header token change, an `options_dump/` fixture change, a sizeof pin change, a manifest change (all fail). Real ranges: step 9a's commit range is run once and must **fail**, naming the stable lines it moved (recorded in the commit message); the `qp-indep` landing's `v0.2.0..HEAD` must pass. |
| `QpDump.*` (new, `tests/qp/test_qp_dump.cpp`, plus seam cases) | The version-1 parser reads all 88 checked-in fixtures with no refusal, and yields the same `QpOptions` and the same effective experimental configuration as today's parser (checked at the step-7 commit against its parent); `rk=1` and the other removed tokens refuse with the removal message (synthetic dumps); an unknown version-1 token refuses; version 2 round-trips writer to reader; on the seam executable, a tombstoned or unknown name on the `experimental` line refuses, a missing live key takes its `absent` value, and a `kNoAbsent` key refuses. `tests/qp/oracle_harness/qpio_selftest.py` (run by ctest under `python3 -I` when Python is found) does the same for `qpio.py`. |
| `ExperimentalCounters.*` (new) | activation sets exactly the unowned and effectively-owned bits per layer; `+=` sums slots and ORs bits; an unwritten counter is not emitted by `written()`, `dump_counters` or the trace; a removed counter (seam probe) throws by id and by name |
| `OptionsReference.*` | the regenerated file matches; experimental rows carry `kExperimental` and a non-empty `since`; the description lint |
| `HeaderDocs.InSync` (new, section 8) | the header comments generated from the field tables match the headers |
| `Options.TheOptionsFingerprintCoversEveryQpOptionsField` | extended over `QpExperimental`: each single-member flip moves the fingerprint, and the flips are pairwise distinct |
| the per-key behaviour tests that exist today (e.g. `QpWalkDegen.*`, the witness tests) | move from `QpOptions{...}.converged_refinement = true` to `QpExperimental{.converged_refinement = true}` with no change in expectation; `ctest` before/after shows the same pass set |

### 2.12 What moves behind the interface, and the evidence

| switch today | key | default | evidence that it is experimental |
|---|---|---|---|
| `QpOptions::stationarity_witness_reading` + `StationarityWitnessCounters` (26) | `qp.stationarity_witness_reading` + 26 counters `qp.witness_*` | false | A measurement read. The header says "Non-enforcing: status, point and every other counter are unchanged". CHANGELOG QPC-S: "It has not been evaluated as a default". All 26 counters are 0 unless it is set. Only tests and hven-bench arms read them (inventory §3.2). |
| `QpOptions::converged_refinement` | `qp.converged_refinement` | **A: true / B: false** | The header says "EXPERIMENTAL". Walk-degenerate-faces note §7: three TRAIN cells lost, large QPs cost about 1.5-2x. The flip is pending (section 10). |
| `QpOptions::strict_row_certificate` | `qp.strict_row_certificate` | **A: true / B: false** | The header says "EXPERIMENTAL". It is paired with the above in every measurement. |
| the six counters section 2.12.1 lists as owned | owned counters `qp.<name>` | — | Each is written only under a guard on `QpOptions::converged_refinement`, audited at the write site (2.12.1). |
| `SqpAdvancedOptions::restoration_slack_reset` | `sqp.restoration_slack_reset` | false | The header says "False (the default, pending a ruling on the data in docs/notes/2026-12-restoration-speed.md section 5)". §5.2 shows real but partial gains (LAKES phases reach 5.8e3..8.9e3 and six end `numerical_error`). |
| `SqpAdvancedOptions::restoration_proximity` | `sqp.restoration_proximity` | 0.0 | The header says "EXPERIMENTAL and uncalibrated: no value is recommended". It is refused with `kLbfgsDamped`, and that cross-field rule moves to the key's `validate`. |
| `SqpOptions::row_scaling_power_of_two` (user tier) | `sqp.row_scaling_power_of_two` | false | TU-0 exposed nine levers "at their old constants" (`30de4d221`). This is the only one in the user tier, and it was never adopted (inventory B12c). |
| (v0.2.1) `qp-indep`'s pair + 26 counters | `qp.metric_free_independence`, `qp.independence_sigma_tol`, `qp.indep_*` | false, 1e-6 | The branch's own header: "EXPERIMENTAL, PROVISIONAL in name and place". |

#### 2.12.1 Counter ownership, audited at the write sites

Read at `2e26c032b` from the guard around each increment, not from the header comments. A counter
is **owned** by `qp.converged_refinement` only when every increment sits under a guard on that
option. Everything else stays an ordinary diagnostics field.

| counter | write site | guard | verdict |
|---|---|---|---|
| `dead_end_farkas_certificates` | `walk_engine.cpp:3617` | `dead_end_certified` is set only inside `if (eff_opts.converged_refinement && ...)` (`:3589`) | owned: `qp.dead_end_farkas_certificates` |
| `dead_end_uncertified_violations` | `:3597` | the same block (`:3589`) | owned: `qp.dead_end_uncertified_violations` |
| `probe_unverified_restores` | `:5549` | `verify != nullptr`; the verifier is passed only when `eff_opts.converged_refinement && eff_opts.independent_working_set` (`:2195-2197`) | owned: `qp.probe_unverified_restores` |
| `ascent_saddle_rides` | `:2921` | inside `if (eff_opts.converged_refinement)` (`:2906`) | owned: `qp.ascent_saddle_rides` |
| `ascent_refusals` | `:3006` | `ascent_refused` is set only at `:2930`, inside the same block | owned: `qp.ascent_refusals` |
| `row_accuracy_polish_opens` | `:2316` | a finite `row_accuracy_cap`, which is +inf unless `opts_.converged_refinement` (`:615`) | owned: `qp.row_accuracy_polish_opens` |
| `converged_refinement_arms` | `:3938` | `eqp_refinement_ == kModel` after a release re-admission (`:3936`); `kModel` is the start state exactly when the option is **off** (`:498-499`) | **not owned**: it counts on the default path and is inert with the option on. Stays a diagnostics field. |
| `farkas_rounding_refusals` | `:3335` | not option-gated (header `solver_counters.h:831`: "NOT option-gated") | **not owned**: diagnostics field |
| `optimal_row_gray_exits` | `:2384` | counted under either `strict_row_certificate` setting (header `:730`) | **not owned**: diagnostics field |
| `certificate_gate_refusals` | none (header `:764`: "no code path writes the field now") | — | **removed** in step 9c, before the tag, with its five SQP folds, its three seam asserts (`test_qp_witness_seams.cpp:140, 192, 227`) and the bench QPC side file's column (`bench/corpus_cells.h:1733`) |
| the 26 `StationarityWitnessCounters` fields | `walk_engine.cpp:2403, 2410` (and the seam stamp at `:2523`, `HVEN_TESTING` only) | inside `if (eff_opts.stationarity_witness_reading)` (`:2402`) | owned by `qp.stationarity_witness_reading`: `qp.witness_*` |

No counter is owned by `qp.strict_row_certificate`: its only effect on counting is the exit kind
`optimal_row_gray_exits` already counts either way. The step-9c commit re-reads these guards at its
own base and stops if any has moved.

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
| Defaults and ranges in the public tags, read by inline templates (this note's revision 1) | An object compiled against an older header keeps the old default and never sees a removal; two releases' tags in one program are two definitions of one type. Identity-only tags with out-of-line checks cost one call per `set` / `get`, which happens outside the solve. |
| One typed block per key family in the counters struct | Every new family moves the counters struct's layout. The slot array does not, and is cheaper to read than a name-keyed map. |
| Writing in the QP dump only the experimental values that differ from the default | Replays change meaning when a default changes, which any release may do. |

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

- There is no `kNone`. Every carrier is a `std::optional`, and its presence rule is stated per
  carrier below. This follows trace rule 1 (a value not computed is `null`, never a sentinel).
- The five values are exactly `detail::certificate_reason_is_inexact`
  (`detail/qp/walk/terminal_certificate.h:112`). `kRowStructural`, `kBound` and `kRowAccuracyCap`
  end `kNumericalError` and never reach this enum.
- The mapping is one `constexpr` function,
  `detail::public_inexact_reason(QpCertificateRefusal) -> std::optional<QpInexactReason>`. A unit
  test pins the mapping for all nine refusal values.

**Raw and effective status: what the review found.** The SQP driver decides every inexact QP
answer before anything reads its status. `detail::resolve_qp_inexact`
(`src/sqp/qp_inexact_acceptance.cpp:144`) rewrites `QpSolution::status` from `kInexact` to
`kOptimal` when it accepts the answer, and to `kNumericalError` (multipliers cleared) when it
refuses it; `face_refinement_taken` (`:175`) does the same for the face refinement. The calls sit
at every site that consumes an answer (`sqp_solver.cpp:2108, 2346, 2405, 6818, 10257, 11225`). The
row's and the callback's `qp_status` are copied from the resolved status (`sqp_solver.cpp:2604`,
`8636`). So an SQP-side `qp_status` is never `kInexact`, and a reason keyed to it could never
appear. The design therefore keeps `qp_status` as the **effective** status (its meaning today, so
no consumer changes) and adds what the QP solver actually said:

```cpp
// include/hven/core/solver_status.h, beside QpInexactReason
/// @brief What the SQP engine did with a QP answer that ended QpStatus::kInexact. See
///        docs/qp-subproblems.md.
enum class QpInexactDisposition {
    kAccepted,                ///< used as an ordinary step; the effective status reads kOptimal
    kRefusedMultiplierSign,   ///< a multiplier's sign failed; the effective status reads kNumericalError
    kRefusedResidual,         ///< a residual was past the acceptance bound; kNumericalError
    kRefusedCurvature,        ///< second order unverified and the curvature along the answer is
                              ///< negative (or not a number); kNumericalError
};
const char *to_string(QpInexactDisposition d) noexcept;  // "accepted", "refused_multiplier_sign", ...
```

The four values are `detail::QpInexactVerdict`'s four, one to one (`kRefusedSign`,
`kRefusedReading`, `kRefusedCurvature` renamed for users). The verdict's "reason not inexact"
branch cannot be reached from a raw `kInexact`, so it needs no public value.

**Carriers:**

| where | member | presence | trace / dump |
|---|---|---|---|
| `detail::QpSolution` | `std::optional<QpInexactReason> inexact_reason` | written by the walk and `refine_on_face` at their `kInexact` exit; present iff the **raw** status was `kInexact`; never cleared by the driver | QP dump: the existing `tcr` token is unchanged |
| `detail::QpSolution` | `std::optional<QpInexactDisposition> inexact_disposition` | written by `resolve_qp_inexact` / `face_refinement_taken` before they rewrite the status; present iff `inexact_reason` is | — |
| `SqpIterationInfo` (the callback, and the trace row by O5) | `std::optional<QpInexactReason> qp_inexact_reason`, `std::optional<QpInexactDisposition> qp_inexact_disposition` | taken from the **same** `QpSolution` whose resolved status the row's `qp_status` reports (`sqp_solver.cpp:10652, 10781`; where the row reports `fallback_main_status`, the main solve's reason and disposition are saved beside it). Both present iff that answer's raw status was `kInexact`. | `iter.sqp.qp_inexact_reason`, `iter.sqp.qp_inexact_disposition`: strings, or `null` |
| `SolveRecord` (ledger, one QP-engine solve) | `std::optional<QpInexactReason> inexact_reason` | present iff `status` is `kInexact`. The ledger records the engine's own raw status (the engine emits it before the driver decides), so here the simple rule holds. | — |

**Identities** (asserted in tests and stated in `docs/trace-schema-v1.md` §4): on an SQP row,
`qp_inexact_disposition == accepted` implies `qp_status == kOptimal`; any `refused_*` implies
`qp_status == kNumericalError`; `qp_inexact_reason` and `qp_inexact_disposition` are both `null`
or both present; a `kMultiplierSign` reason always has disposition `refused_multiplier_sign`.

The `QpStatus` doc is rewritten to stand alone, with no `detail` reference:

> kInexact: the QP solver stopped at its own answer (finite, inside the bounds, with multipliers),
> but the answer fails the QP's optimality test after the solver's bounded repairs.
> `QpInexactReason` says which condition failed first. Inside the SQP engine such an answer is
> decided at once by the rule in docs/qp-subproblems.md: an accepted answer is used as an ordinary
> step and reported with status kOptimal, a refused one is reported with status kNumericalError.
> In both cases the iteration record also carries the reason and the decision
> (`qp_inexact_reason`, `qp_inexact_disposition`).

**The doc page, `docs/qp-subproblems.md` (new).** It is written for users, liftable into a docs
site, with no `docs/notes` links in the body. Sections:

1. What a QP subproblem is in the SQP engine (one paragraph).
2. The five `QpStatus` values, one paragraph each.
3. `kInexact` and its five reasons, each with what it means for the step, in plain words.
4. **When the SQP engine accepts an inexact answer as optimal.** The page states the rule of
   `detail::qp_inexact_verdict` (`src/sqp/qp_inexact_acceptance.cpp:70-96`, bounds from
   `qp_inexact_bounds`, `:55-66`) exactly, in user terms. An inexact answer is **accepted**, and
   from then on is reported with status `kOptimal` and used as an ordinary step (its multipliers
   adopted; the second-order correction and trust-radius growth allowed), only when all four
   conditions hold, checked in this order:
   1. **Multiplier signs.** The QP's own sign condition did not fail at all (whichever condition
      it reported first). The wrong-sign reading is at most 10 × `qp.optimality_tol`. And the
      answer's wrong-signed multipliers, measured in the problem's own units (for each inequality
      row |λ⁻| × max(1, the largest absolute entry of the row gradient), for each active bound the wrong-signed bound
      multiplier), are at most `common.optimality_tol`. Otherwise: `refused_multiplier_sign`.
   2. **Residuals.** Every first-order reading is within its bound, whichever one the QP reported
      first:
      - row and bound violation ≤ max(10 × `qp.feasibility_tol`, 0.1 × `common.feasibility_tol`);
      - stationarity ≤ max(10 × `qp.optimality_tol`, 0.1 × `common.optimality_tol`);
      - complementarity ≤ max(100 × `qp.feasibility_tol`, 0.1 × `common.optimality_tol`).

      Otherwise: `refused_residual`.
   3. **Curvature.** When the subproblem's Hessian is not known convex and no trusted inertia
      verdict exists, the curvature along the answer (dᵀHd for the step d) is not negative.
      Otherwise: `refused_curvature`.
   4. A reading that is not a number fails its condition.

   At the defaults (`qp` tolerances 1e-9, SQP tolerances 1e-6) the residual bounds are 1e-7 for
   rows and stationarity and 1e-7 for complementarity, a decade under the SQP's own tolerances, so
   an accepted answer is invisible to the SQP's convergence tests. A **refused** answer is
   reported with status `kNumericalError` and its multipliers are discarded. It is then handled
   as any failed subproblem: the retry ladder, the elastic mode, then restoration. A refused face
   refinement leaves the answer it was refining in place. The rule is applied at every place the
   SQP engine solves a subproblem: the main subproblem and its retry, the interior-point QP's
   fallback, the second-order correction, each elastic rung, the face refinement, and all of
   these inside restoration.
5. Where a user sees it: the callback fields and trace keys (`qp_inexact_reason`,
   `qp_inexact_disposition`), the ledger's per-solve `inexact_reason`, and the diagnostics
   counters `qp_inexact_accepted_<reason>`, `qp_inexact_accepted_<site>` and
   `qp_inexact_refused_<why>`.
6. What to do about frequent inexact answers (the QP tolerances, `qp_mode`).

The page is added to `docs/README.md`'s "Using hven" table. The constants it quotes (10, 100,
0.1) are read from `kCertificateRowFactor`, `kCertificateStationarityFactor`,
`kCertificateComplementarityFactor` and `kInexactAcceptanceFraction` by a test
(`QpSubproblemsDoc.ConstantsMatch`) that greps the page for the stated values, so the page cannot
drift from the code silently.

**Counter names follow the enums** (in the diagnostics block):

- `qp_inexact_accepted_row_gray` → `qp_inexact_accepted_row_feasibility`
- `qp_inexact_accepted_second_order` → `qp_inexact_accepted_second_order_unverified`
- `qp_inexact_refused_sign` → `qp_inexact_refused_multiplier_sign`
- `qp_inexact_refused_reading` → `qp_inexact_refused_residual`
- `stationarity`, `complementarity`, `refused_curvature` and the four per-site counters
  (`_main`, `_soc`, `_elastic`, `_face`) keep their names.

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
    `HVEN_SQP_DIAGNOSTIC_COUNTERS_FIELDS`, and likewise for the IPM.
  - `QpCounters` has no field table today (its 166 fields are dumped through `SqpCounters`' folds
    and read by tests directly). Step 8 creates `HVEN_QP_COUNTERS_FIELDS` and
    `HVEN_QP_DIAGNOSTIC_COUNTERS_FIELDS`, with the same `offsetof` order check and arity pin as
    the other tables. The tables are also what section 8's counters reference is generated from.
  - Every counter table row gains a doc column: `X(field, absent, "doc")` (section 8).
  - The `offsetof` order checks and the arity pins are kept per table. The IPM's
    `static_assert(sizeof(IpmCounters) == (kIpmCountersFieldCount + 4) * sizeof(Index))`
    (`solver_counters.h:3379`) is rewritten to add `sizeof(IpmDiagnosticCounters)`. The byte-wise
    `QpCounters` tests (`tests/qp/seam/test_qp_walk_seam.cpp:237-299, 1365`,
    `test_qp_anti_cycling_arm.cpp:438`) are re-checked: they compare bytes, which still works
    with the store's bitmap, but each one's offset arithmetic is re-derived.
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
- **Docs.** Section 8: `docs/counters.md` becomes the hand-written concepts page and
  `docs/counters-reference.md` (new, generated) the per-field contract for every counter, core,
  diagnostics and experimental. Nothing about a counter's meaning is left only in a header.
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
- A new §6.1, "Extensible regions": "Two objects are outside the v1 freeze. (1)
  `solve.end.counters`: its core keys change only in a minor release, its `diagnostics` keys in
  any minor release, and `diagnostics.experimental` in any release. (2) `iter.diagnostics`: its
  keys change only in a minor release, never in a patch, and always with the matching change to
  `IpmIterationDiagnostics` / `SqpIterationDiagnostics`. Inside both regions a reader ignores an
  unknown key (as everywhere, §5) and reads a missing key as absent."
- §5 (reader contract) gains the missing-key sentence for the two regions.
- §4 (identities) gains section 3's four inexact identities.
- `v` stays 1. The freeze is tagged at v0.2.0; any later change outside the two regions is v2.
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
struct IpmIterationDiagnostics { /* unstable: changes in any minor release, never in a patch */ };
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
The JSON `iter.diagnostics` object mirrors the diagnostics structs and is the second extensible
region of trace v1 (section 5); the `iter.ipm` / `iter.sqp` blocks are frozen with the schema.

| engine | `Info` (stable) | `Diagnostics` |
|---|---|---|
| IPM | `phase`, `mu`, `alpha_primal`, `alpha_dual`, `regularization_primal`, `regularization_dual`, `inertia_corrections`, `line_search_trials` | `alpha_scale`, `regularization_primal_total`, `proximal_primal`, `perturbed_pivots`, `barrier_objective`, `feasibility_eq`, `feasibility_ineq`, `merit`, `merit_penalty_1`, `merit_penalty_2`, `max_multiplier_eq`, `max_multiplier_ineq`, `first_rejected_trial`, `theta_first_rejected`, `eval_exceptions` |
| SQP | `depth`, `trust_radius`, `violation_l1`, `regularization_dual`, `qp_solved`, `qp_status` (effective, section 3), `qp_inexact_reason` and `qp_inexact_disposition` (O1), `qp_minor_iterations`, `active_set_size`, `verdict`, `elastic`, `trust_region_binding`, `step_limit_binding` | `mode`, `qp_factorizations`, `elastic_clamped`, `restoration_seed_used`, `ipqp_least_infeasible_primal`, `ipqp_farkas_corroborated`, `active_set_delta`, `weak_active_rows`, `near_active_rows`, `active_rows`, `active_lower_sides`, `active_upper_sides`, `switching_ratio`, `ladder` (`SqpElasticLadderRow`, B9), `predicted_decrease`, `f_trial`, `h_trial`, `soc_f`, `soc_h`, `h_lin`, `qp_minor_iterations_total`, `qp_factorizations_total`, `factorizations_delta`, `elapsed_seconds` |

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
| C6 | `qp_inexact_accepted_row_gray` / `_second_order`, `qp_inexact_refused_sign` / `_reading` | rename | §3 |
| new | `QpInexactReason`, `QpInexactDisposition` and their carriers | add | §3 |
| new | `options_fingerprint` → `hven::detail`, with a `QpExperimental` argument | move | §1.3, §2.8 |
| new | `certificate_gate_refusals` (QP and SQP) | remove | §1.3, §2.12.1 |
| C11 | `TerminalCertCounters` → `TerminalCertificateCounters` (`terminal_certificate`, fields unprefixed) | rename | §4 |
| C12 | `dep_grey_*` → `dep_gray_*` | rename | §4 |
| O4 / O5 | trace and record members | rename / restructure | §5, §6 |
| tiers | `OptionTier::kAdvanced`'s doc and the `sqp_options.h` / `ipm_options.h` tier paragraphs: "between break windows" / "any milestone" → section 2.10's wording | doc | |

The inventory's remaining KEEP verdicts stand unchanged.

---

## 8. Documentation (O1's principle applied to the round)

**The principle** (owner, binding). Documentation is where users look to understand everything
about the API, and a user must never need to read source. A docs site is built later, so every
page is written to be lifted into it: one H1, relative links, no `docs/notes/` links outside an
"Engineering records" footer, and no source paths, `detail::` names or round codenames in the
body. Revision 1 of this note did not meet this. Its options reference still said "the header
comments carry the full contract" (`src/solver/options_reference.cpp:100`,
`docs/options-reference.md:5`), and it left per-counter meaning in the headers. This section
replaces that.

### 8.1 One source for every option and counter: the field tables

Every option and every counter already has a row in an X-macro field table (the counters gain
`QpCounters`' table in step 8, section 4). The row's doc string becomes the **complete user
contract** for that field. Two generated outputs are derived from it, and nothing else describes
the field:

1. **The reference pages.** `hven_options_reference` (exists) writes `docs/options-reference.md`.
   A new `hven_counters_reference` writes `docs/counters-reference.md`. Each prints every row's
   full doc. The options preamble's "one-line descriptions summarize; the header comments carry
   the full contract" sentence is replaced by "This page is the contract for every option."
2. **The header comments.** Each generator also writes, with `--header-docs <file>`, a JSON map of
   header path → struct → member → doc text. `scripts/sync_header_docs.py --write <json>` replaces
   the contiguous `///` block directly above each listed member declaration in its struct with
   the doc text, wrapped at 100 columns. One line above each such struct says
   `/// Member comments are generated from <table macro>; edit the table.` With `--check` the
   script changes nothing and fails on any difference. A new ctest, `HeaderDocs.InSync`, runs it.
   A hand edit to a generated comment therefore fails the build's tests, which makes "generated,
   never hand-edited" enforced.

Experimental keys and experimental counters follow the same rule through their registry rows
(sections 2.5, 2.9). Their tags are generated by a macro, so they carry no comment of their own;
`option_list.h` and `counter_list.h` point to the reference.

**What a doc string must contain.** The writing rules are checked where a check can be mechanical:

- **Options.** What the option controls; the units; what the default does; every accepted value
  and what it does (for an enum-typed option, every enumerator by name: the lint checks that each
  enumerator `EnumTraits` lists appears in the text); its interactions with other options (by
  their dump names) and the refusals `validate()` applies to it; and when it matters ("only with
  `qp_mode = kWalk`").
- **Counters.** The rules are in the next subsection.
- **All rows.** No `docs/notes/` path, no source path, no `detail::` name, no round codename. The
  description lint (`OptionsReference.DescriptionsStandAlone`, section 2.7) runs over every
  option and counter row.

### 8.2 What `docs/counters-reference.md` says about each counter

One entry per field, in table order, grouped by tier (core, then diagnostics by group, then
experimental). The generator writes the first five items from data it already has; the doc string
supplies the rest:

1. **Key.** The path, identical in C++, `dump_counters` and the trace
   (`diagnostics.terminal_certificate.reads`).
2. **Tier and since.** Core / diagnostics / experimental, and the release that added it.
3. **Where it appears.** IPM, SQP, and/or the per-QP-solve ledger record (`SolveRecord`).
4. **Type.** A count (`Index`), or the field's own type for the few that are not
   (`start_level_used`, `rejection_run_histogram`).
5. **Folding.** For an SQP field summed from a QP field, the generator writes "Summed over every QP
   subproblem of the solve (main, retry, second-order correction, elastic rungs, face refinement)
   and over restoration's" from the fold tables. It does not repeat the QP field's text: it links
   to it.
6. **The event.** Exactly what one increment means, in user terms, with the condition under which
   it happens. ("A QP answer the SQP engine accepted although it ended inexact with reason
   `row_feasibility`.")
7. **Presence.** "Always present", or when it is absent and how absence shows (`null` in the
   trace). Taken from the table's `absent` column and stated in words by the doc.
8. **Relationships.** Any identity it satisfies with other counters
   (`sum of qp_inexact_accepted_<reason> == sum of qp_inexact_accepted_<site>`). An identity
   stated here must be asserted by a test, and the doc names that test's suite.
9. **Experimental only.** The owner key, and "written only when `<owner>` is true".
10. **Core only.** For a name shared by IPM and SQP, the sentence "means the same on both engines"
    or the precise difference.

`docs/counters.md` stays the hand-written concepts page: what counters are for (the asserted
currency of correctness and performance claims), the three tiers (quoting section 2.10), the rules
(including "a counter that counts by a public enum value uses that value's string"), the curvature
source labels, and how to compare two runs. Its "Per-component status" log and its "What the
shipped IPM default makes live" section are engineering history. They move verbatim to
`docs/notes/2026-12-counters-history.md`, linked from the footer.

### 8.3 The pages

| page | status | content |
|---|---|---|
| `docs/stability.md` | new | section 2.10's text, plus the patch / minor / 1.0 rules, plus "how to read the options reference's tiers" |
| `docs/qp-subproblems.md` | new | section 3, including the acceptance rule in full |
| `docs/options-reference.md` | generated | every option's full contract (8.1); the experimental sections, tombstones and experimental counters; the renamed and removed rows |
| `docs/counters-reference.md` | new, generated | 8.2 |
| `docs/counters.md` | rewritten | 8.2's concepts page |
| `docs/trace-schema-v1.md` | amended | §5, §6, the two extensible regions, the inexact identities. It is already a per-key page; a new test, `TraceSchemaDoc.EveryKeyDocumented`, reads every key of the three golden lines and fails when the page does not name it. |
| `docs/qp-dump-format.md` | amended | version 2 and version 1, each with its reading rule (section 2.8) |
| `docs/migration-0.2.md` | new sections | "Experimental options" (the six keys and how to set them), "Counters: core and diagnostics" (a before/after for `counters.x` → `counters.diagnostics.x`), "Iteration records" (O5), "Trace keys" (§5's table), "Renamed and removed options" (§7), "The QP dump" (version 2) |
| `docs/getting-started.md`, `examples/08`, `09`, `10` | updated | `examples/08_results_trace_options.cpp` sets one experimental key and prints the dump line, so the reference program covers the interface |
| `docs/README.md` | updated | adds `stability.md`, `qp-subproblems.md` and `counters-reference.md` |
| `docs/testing.md` | amended | the registry probe and the old-object simulation (§2.11) as uses of the `HVEN_TESTING` convention. Neither is a session-file deviation, so the "two sanctioned deviations" count is unchanged. |

### 8.4 Scope: what this round does, and what waits

**In this round, and blocking the tag:**

- the generators, `sync_header_docs.py`, `HeaderDocs.InSync`, the lint over every row;
- the full contract text for every option row (about 170 rows; most need today's header comment
  merged into the row and any codename or source reference rewritten);
- the full contract text for every core and experimental counter, and the generated entry
  structure (8.2) for every diagnostics counter;
- the pages in 8.3.

**Diagnostics counter text: an owner question (Q4, section 12).** There are about 400 diagnostics
fields after the round (`QpCounters`' 169, `SqpCounters`' 154 less the core, the SSN, IPQP and
terminal-certificate groups). Most of today's comments cite source files, design notes or round
codenames, so each needs rewriting, not just moving. The work is mechanical and editorial, and it
parallelizes by struct. The recommendation is to finish it in the round. Text-only changes are
patch-safe (the patch-surface check strips comments), so if the tag date presses, the
diagnostics text can land as v0.2.1 without any API effect.

**Waits for the docs-site milestone, with the reason:** a generated API reference for the
classes and functions (`SqpSolver`, `IpmSolver`, the problem contract, warm start, the linear
layer). For those declarations the header comments stay the only complete description until then,
so the principle is not yet met there. The reason to wait is that the reference is produced by the
site's own extraction tool from those header comments, and choosing that tool is part of building
the site. Registered with that milestone: run the description lint over every public header's
`///` comments outside `detail/`, and rewrite what fails, so the text the site lifts stands alone.
Today many of those comments cite notes and codenames, so that rewrite is the same kind of work as
the diagnostics text, at a larger size.

---

## 9. CHANGELOG

The 0.2.0 entry is consolidated at the tag. The eight `## Unreleased - <round>` sections below
`## 0.2.0` and the top `## Unreleased` fold into one `## 0.2.0` with subsections. The stale line
"There is no migration guide" is replaced by a link to `docs/migration-0.2.md`.

Entries the round adds:

- **Experimental options (new).** `IpmOptions::experimental`, `SqpOptions::experimental`
  (`ExperimentalOptions`, `ExperimentalValue`, `ExperimentalType`, `ExperimentalKeyState`,
  `experimental_key_state()`), `<hven/experimental/options.h>`, `option_list.h`, `counters.h`,
  `counter_list.h`, `OptionTier::kExperimental`, `OptionInfo::since`,
  `removed_experimental_options()`, `ExperimentalCounters`. Six keys are listed with their former
  fields. The stability promise, including what "no API change in a patch" means for objects
  compiled against an older patch, is linked. The `sizeof` values of the option structs change
  (declared, section 11).
- **Moved to experimental** (each a before/after line): `qp.converged_refinement`,
  `qp.strict_row_certificate` (with the default per the flip branch), `qp.stationarity_witness_reading`
  + 26 `witness_*` counters → `diagnostics.experimental` `qp.witness_*`,
  `advanced.restoration_slack_reset`, `advanced.restoration_proximity`, `row_scaling_power_of_two`,
  and the six counters only `qp.converged_refinement` writes (section 2.12.1, each named).
- **Removed:** the five `qp.degeneracy_*` options; `QpdCounters` / `SqpCounters::qpd` and its 14
  arm counters (the three cycle counters stay as diagnostics fields);
  `StopReason::kInconsistentEqualities`; the two `linear.max_dense_dimension` fields;
  `certificate_gate_refusals` (never written). `options_fingerprint` moved to `hven::detail`.
- **Counters:** core and diagnostics (O3), with the core field list; `TerminalCertCounters` →
  `TerminalCertificateCounters`; the `qp_inexact_accepted_*` and `qp_inexact_refused_*` renames;
  `dep_gray_*`. Every counter is documented in `docs/counters-reference.md` (new).
- **QP status:** `QpInexactReason`, `QpInexactDisposition` and their carriers; `qp_status` keeps
  its meaning (the status after the SQP engine's decision).
- **QP dump:** version 2 (the complete experimental configuration by name); version 1 still read.
- **Iteration records:** O5's shape, with `IpmIterationRow` / `SqpIterationRow` removed.
- **Trace v1:** the key renames (§5); the two extensible regions (`solve.end.counters`,
  `iter.diagnostics`); the new `iter.sqp` keys `qp_inexact_reason` and `qp_inexact_disposition`;
  the freeze tagged at 0.2.0.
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
| step 14 (section 11) | **one separate declared behaviour commit**: flip the two registry rows' `default` (never their `absent`), regenerate the options reference, re-derive every golden and pin the default path moves (`HVEN_REGEN_GOLDENS=1`, declared per CLAUDE.md §7), cite the TRAIN/HOLDOUT evidence the ruling rests on, CHANGELOG line | none |
| `QpSolveOverrides::row_accuracy_cap` (now `detail`) | live on the default path | inert unless set |
| docs | `qp-subproblems.md` and `stability.md` mention the switch as off-for-diagnosis only | the reference describes the keys as opt-in |

In both branches the API commits (steps 1-13) land with the defaults **false**, so the **default
path** is numerically unchanged by them and each is verified by identity. They are not all
behaviour-neutral for every caller: step 9b removes live opt-in mechanisms (section 11 labels each
step). Branch A's flip is step 14, alone, so a default-path behaviour change is never mixed with
an API move (CLAUDE.md §5's "move first, then change" applied to the round).

---

## 11. The commit sequence

**Conventions for every step:**

- One concern per commit, with an explicit pathspec.
- Build Debug and run the listed `ctest` subset. After each group, and before the round is
  declared done, build Release and run the full `ctest` (CLAUDE.md §3).
- Builds and ctest run on a box lane per the box rules, never alongside another build of the same
  tree.
- **Coverage.** The build directory used for every step from 5a on is configured with
  `-DHVEN_BUILD_TESTS=ON -DHVEN_BUILD_BENCH=ON -DHVEN_BUILD_EXAMPLES=ON`, so every optional target
  compiles: the bench probes (`hven_sqp_ssn_safeguard_probe`, `hven_sqp_ipqp_e1_arm`,
  `hven_sqp_tau_bar_sweep_probe`), the corpus and crossover benches, the QP replay tools
  (`hven_qp_oracle_replay`, `hven_qp_trace_replay`), the seam executables and the examples. The
  SNOPT bridge target builds only where `HVEN_SQP_HAVE_SNOPT` is found. Where it is not, the step
  records that the target was not built, and the bridge's own sources are checked by the absence
  gates below instead. `bindings/` is empty, so there is nothing to build there.
- **ctest never passes on zero tests.** Every `ctest -R` below is run with `--no-tests=error`, and
  a commit that deletes tests lists the test names it deletes.
- **Absence gates.** A step that removes or renames a name runs `rg` over the whole repository
  (excluding `docs/notes/`, `CHANGELOG.md`, frozen CSVs and `dep/`) for the old spelling, and the
  hit list must be empty or contain only the lines the step declares (for example, the version-1
  token table in `docs/qp-dump-format.md`). The patterns are given per step.
- Generated files are regenerated, never hand-edited:
  - `docs/options-reference.md` and `docs/counters-reference.md`:
    `cmake --build <dir> --target options-reference counters-reference`, then
    `ctest -R 'OptionsReference|CountersReference'`.
  - Header comments: `scripts/sync_header_docs.py --write`, then `ctest -R HeaderDocs` (from step
    8 on, section 8).
  - The trace goldens:
    `HVEN_REGEN_GOLDENS=1 ./tests/trace/hven_trace_tests --gtest_filter='TraceV1Fixtures.*'`, then
    review the diff, which must contain only the declared keys.
- The options-dump fixtures (`tests/solver/fixtures/options_dump/*.txt`: `ipm_default`,
  `ipm_perturbed`, five `ipm_preset_*`, `sqp_default`, `sqp_perturbed`) are captured data with no
  regenerator. A step changes them only as its row below declares: a rename through the commit's
  old → new key map, applied by the same `sed` as the source; a removal by deleting the named
  lines. Their diff must contain nothing else. The axis-1 line-count tests in
  `test_options_dump.cpp` move with them.
- The sizeof pins (`test_options_dump.cpp:69-90`) are re-observed in the step that moves them,
  and only that step. The values are observed on Linux x86-64 by building and reading the
  failing assert, never computed by hand. Each re-observed value is listed in the commit message.
  A row below names the pins a step **may** move; a removed `bool` can leave a size unchanged
  through padding, and then the pin is unchanged and the message says so.
- "Identity" below means: the QP oracle replay's base arm over the 88 checked-in fixture dumps is
  byte-identical to the step's parent (the `fixres.sh` method of the fallback-removal note), and
  `TraceV1Fixtures.*` / `HumanTraceGoldens.*` pass without regeneration unless the row declares a
  regeneration.

**Labels.** Each step carries one label, describing who can see a difference:

- **API**: a rename, move or type change. The default path is numerically unchanged (identity),
  and no caller's results change; callers' code must be updated.
- **API-dead**: removes a field or value that had no effect (it refused every engaged value, or
  nothing wrote it). Identity; callers that named it stop compiling.
- **FORMAT**: a written format changes (trace keys, counters object, QP dump). Numbers are
  byte-identical after the declared key map.
- **OPT-IN REMOVAL**: removes a mechanism a caller could switch on. The default path is
  numerically unchanged (identity), but **a caller who had enabled it gets different behaviour
  or a refusal**. Refusal tests are part of the step.
- **BEHAVIOUR**: changes the default path (step 14 only).

| step | label | commit | fixtures and pins | verification |
|---|---|---|---|---|
| 0 | — | Owner answers on Q1-Q4 (section 12). The flip ruling may stay pending; the sequence does not wait for it. | — | — |
| 1 | API (+FORMAT if a golden carries the string) | B3: `kRestorationStalled` and its string | none | build; `ctest -R 'StopReason\|Sqp.*Restoration\|TraceV1\|ResultMessage'`; trace goldens regenerated **only if** a golden carries the string (declared); absence gate `rg 'kRestorationWorkLimit\|restoration_work_limit'`; CHANGELOG line |
| 2 | API-dead | B6: remove `StopReason::kInconsistentEqualities` (retired: no engine produces it), renumber | none | build; `ctest -R 'StopReason\|EnumNames\|ResultMessage'`; identity; absence gate `rg 'StopReason::kInconsistentEqualities'` (`MessageKind::kInconsistentEqualities` stays) |
| 3 | API + FORMAT | B24: `kStopSkippingPhases{s}` | none | build; `ctest -R 'Message\|Stop\|TraceV1\|HumanTrace'`; goldens regenerated if a golden carries the kind (declared); absence gate `rg 'InterruptSkippingPhases\|StopRequestedSkippingPhases\|interrupt_skipping_phases\|stop_requested_skipping_phases'` |
| 4 | API | B9: the `Sqp` prefix on the elastic ladder types | none | build; `ctest -R 'Elastic\|TraceV1'`; identity (JSON keys unchanged) |
| 5a | API | B10, B12a, B12b: the advanced option renames, plus the validation messages | `sqp_default.txt`, `sqp_perturbed.txt`: 4 lines re-keyed each (`advanced.qp_dump_dir`, `advanced.ssn_lm_sigma_c`, `advanced.ssn_lm_sigma_exponent`, `advanced.elastic_rho0_headroom_rungs`; lines 84, 111, 112, 114). No IPM fixture changes. No pin moves. | build; `ctest -R 'Options\|Validate'`; options reference regenerated; absence gate on the four old names; identity |
| 5b | API | B22b: `dense_policy` (engines and `SymmetricFactor::Options`) | `linear.dense_factorization` re-keyed in all 9 fixtures (7 IPM line 40, 2 SQP line 49). No pin moves. | the same as 5a, plus `ctest -R 'Dense\|SymmetricFactor'`; absence gate `rg '\bdense_factorization\b'` (the factor layer's `dense_factorize_count` and similar names are not hits) |
| 5c | API-dead | remove the two engine `linear.max_dense_dimension` fields (`linear::SymmetricFactor::Options::max_dense_dimension` stays) | `linear.max_dense_dimension` line deleted from all 9 fixtures (7 IPM line 42, 2 SQP line 50). Pins that may move: `IpmLinearOptions` (56), `IpmOptions` (472), `SqpLinearOptions` (24), `SqpOptions` (784). | the same as 5a; absence gate `rg 'max_dense_dimension' include/hven/ipm include/hven/sqp include/hven/detail/ipm include/hven/detail/sqp src/ipm src/sqp tests/solver` |
| 6a | API | B20: `QpSolveOverrides` → `detail` | none | build; full `ctest` (31 test files touch it); install smoke (`scripts/check_install_smoke.sh`) |
| 6b | API | B23: the solve-context tallies → `linear::detail` | none | build; `ctest -R 'Counters\|Linear\|Backend'`; install smoke |
| **7** | API + FORMAT (QP dump) | **The experimental-options interface, empty** (no keys): sections 2.4-2.8 and the 2.11 rows for options; `OptionTier::kExperimental`, `OptionInfo::since`; dump, info and reference sections; the registry with its tombstone and `absent` machinery; `range_admits` plus the disassembly-pin extension; `IpmOptions::experimental` and `SqpOptions::experimental`; `QpEngine(…, const QpExperimental &)` threaded through every construction site, bench probes and replay tools included; `options_fingerprint` → `detail` with the `(id, type, value)` fold; QP dump version 2 (writer, both C++ parsers by version, `qpio.py` reader and producer, `qpio_selftest.py`); the registry probe and the old-object simulation; `tests/compat/consumer.cpp`, `scripts/check_patch_compat.sh`, `scripts/abi_manifest.sh`, `scripts/check_patch_surface.sh` and its self-test. **Repository-structure changes in the same commit** (finding 11): `include/hven/experimental/` added to `KNOWN_PUBLIC_DIRS` in `scripts/check_export_contract.sh`; the umbrella check changed to "every public header outside `experimental/`" plus a new check that `hven.h` includes **no** header under `experimental/`; the tag-free rule (section 2.4) added to the same script; `tests/core/test_layering.cpp`'s `classify()` places `experimental` at `kCore` (its headers include only `core/types.h`, the standard library and, for `options.h` / `counters.h`, the stable containers); the repository's `CLAUDE.md` structure block and its "the umbrella: includes every public header" line amended to "every public header outside `experimental/`, whose headers are the explicit opt-in to unstable keys". The self-containment test and the install rule already cover every header by glob (`tests/CMakeLists.txt:600-614`, `CMakeLists.txt:665`), so they need no edit; the install smoke checks that `include/hven/experimental/*.h` is installed. | Stable options-dump fixtures: none change (the `experimental` row prints nothing when empty). Pins that move: `IpmOptions`, `SqpOptions` (one `std::vector`-sized member each). New pins: `sizeof(ExperimentalOptions) == 24`. `tests/solver/fixtures/experimental_dump/` is created empty, with a README. | build Debug and Release; full `ctest`; `ExperimentalOptions.*`, `QpDump.*`, `PatchSurface.*`; the registry probe and the old-object simulation; options reference regenerated (new empty sections only); identity (the QP replay reads the 88 fixtures through the version-1 parser); install smoke; `scripts/check_export_contract.sh` |
| **8** | API + FORMAT (counters object) | **O3: core and diagnostics** (section 4), with `ExperimentalCounters` (empty registry, written-bitmap, activation calls) in each diagnostics block; the `QpCounters` tables; the doc column on every counter table; `hven_counters_reference` and `docs/counters-reference.md`; `sync_header_docs.py` and `HeaderDocs.InSync`; `TerminalCertificateCounters` nesting; `dep_gray_*`; the `qp_inexact_*` renames wait for step 10 | No options-dump fixture changes. Pins: `IpmCounters`' static_assert rewritten (section 4); new pin `sizeof(ExperimentalCounters) == 1040`; every counters table's arity and `offsetof` pins re-derived per table. | build; full `ctest`; trace goldens regenerated (declared: the counters object only; the review checks no `iter` line moved); `dump_counters` tests; `CountersReference.*`, `HeaderDocs.*`; absence gate `rg 'TerminalCertCounters\|terminal_cert_\|dep_grey'` (frozen CSV headers excepted); the in-repo bench readers (`bench/corpus_cells.h` and the benches that read `counters.*`) compile under the coverage configuration |
| 9a | API (opt-in path unchanged) | `qp.stationarity_witness_reading` + 26 witness counters → experimental key and owned counters; `StationarityWitnessCounters` deleted; the bench override and the oracle replay's `wit` arm (`qp_oracle_replay.cpp:421`) set the key | `sqp_default.txt`, `sqp_perturbed.txt`: line 37 (`qp.stationarity_witness_reading`) deleted. `experimental_dump/sqp_experimental_perturbed.txt` created with `experimental.qp.stationarity_witness_reading = true`. Pins that may move: `QpOptions` (96), `SqpOptions`. `QpCounters` and `SqpCounters` lose the nested `witness` struct (their table pins move). | build; `ctest -R 'Witness\|Options\|Counters'`; identity; the witness tests set the key and expect the same counts under the new names; absence gate `rg 'StationarityWitnessCounters\|counters\.witness\|\.witness\.'`; `scripts/check_patch_surface.sh` run on this step's range, expected to **fail** (recorded) |
| 9b | **OPT-IN REMOVAL** | Remove the QPD arms: the 5 options, the 14 counters, `QpdCounters` / `SqpCounters::qpd`. The 3 cycle-proof counters stay as plain diagnostics fields, and the default-path cycle-proof memory stays. **Procedure for the code:** treat each of the five options as `false` at its read sites, delete every branch that becomes unreachable, then delete every function, constant and header section left unreferenced (`-Wunused-function` and a grep for each name confirm it). Code the default path still calls (in `degeneracy_band.h` or elsewhere) stays with its tests. **Everything that names the arms:** the five `QpOptions` fields and their table rows; `walk_engine.cpp` / `walk_engine.h` arm code; `counters_dump.cpp`, `json_lines_trace_sink.cpp`, `sqp_solver.cpp`, `sqp_solver_impl.h` folds and emission; the QP dump writer's tokens; the version-1 parser's tokens (now refusals); `qp_oracle_replay.cpp`'s `rk`/`db`/`rb`/`eb`/`pt` arms and `qp_trace_replay.cpp`; `tests/qp/qpd_mutations.py` (mutations of deleted code removed; if none survive, the script is deleted and the oracle harness README's mention with it); `tests/qp/support/qpd_scenarios.h`; `tests/qp/seam/test_qpd_walk_seam.cpp` and `tests/sqp/test_qpd_counter_fold.cpp` (deleted, with their `CMakeLists.txt` entries, `tests/qp/CMakeLists.txt:106`, `tests/sqp/CMakeLists.txt:35`); `tests/qp/test_degeneracy_bands.cpp` (tests of deleted functions removed; tests of surviving functions kept; the file and its `tests/qp/CMakeLists.txt:15` entry deleted only if none survive); the arm cases in `test_options.cpp`, `test_threads.cpp`, `test_callback.cpp`, `test_counters_dump.cpp`, `test_sqp_solver.cpp`, `test_start_point_projection.cpp`, `test_json_lines_trace_sink.cpp`, `test_trace_v1_contract.cpp`; `options_perturbed.h`. **Refusal tests:** a version-1 QP dump carrying `rk=1` (and each of the other four) refuses naming the removal; the CHANGELOG and migration entries say what a caller who set an arm gets now (the default path). | `sqp_default.txt`, `sqp_perturbed.txt`: lines 30-34 (`qp.degeneracy_*`) deleted. Pins that may move: `QpOptions`, `SqpOptions`. The counters tables lose the QPD table and the 14 rows. | build; `ctest --no-tests=error -R 'QpCycleProof\|QpWalkDegen\|Options\|QpDump'` and the full `ctest`; identity; options reference and counters reference regenerated; the description lint passes; absence gate `rg 'degeneracy_(repair_key\|drop_band\|ratio_band\|exchange_band\|perturbation)\|QpdCounters\|counters\.qpd\|\bqpd\.'` (declared survivors: the version-1 token table in `docs/qp-dump-format.md`, the migration entry); the deleted test names are listed in the commit message |
| 9c | API (opt-in path unchanged) + API-dead | `qp.converged_refinement`, `qp.strict_row_certificate` and the six owned counters (section 2.12.1) → experimental, **default false in both branches**; `converged_refinement_arms`, `farkas_rounding_refusals`, `optimal_row_gray_exits` stay diagnostics fields; `certificate_gate_refusals` removed (QP field, SQP field, five folds, three seam asserts, the bench QPC side file's column at `bench/corpus_cells.h:1733`); the guards of 2.12.1 re-read at this step's base first | `sqp_default.txt`, `sqp_perturbed.txt`: lines 35-36 deleted. `sqp_experimental_perturbed.txt` gains `experimental.qp.converged_refinement = true` and `experimental.qp.strict_row_certificate = true`. Pins that may move: `QpOptions`, `SqpOptions`; counters table pins move. | build; full `ctest` (the walk-degen tests move to `QpExperimental{...}`, same expectations); identity; references regenerated; absence gate `rg 'certificate_gate_refusals\|\.converged_refinement\b\|\.strict_row_certificate\b'` outside the resolved struct and the registry |
| 9d | API (opt-in path unchanged) | `sqp.restoration_slack_reset`, `sqp.restoration_proximity` (its `kLbfgsDamped` refusal moves with it), `sqp.row_scaling_power_of_two` | `sqp_default.txt`, `sqp_perturbed.txt`: 3 lines deleted (42 `row_scaling_power_of_two`, 94 `advanced.restoration_proximity`, 98 `advanced.restoration_slack_reset`). `sqp_experimental_perturbed.txt` gains 3 lines. Pins that may move: `SqpOptions`, `SqpAdvancedOptions` (448). | build; `ctest -R 'Options\|Validate\|Restoration\|Scaling'`; identity; options reference regenerated; absence gate on the three old member spellings |
| 10 | API + FORMAT | O1: `QpInexactReason`, `QpInexactDisposition`, the carriers, the raw-reason plumbing through `QpSolution` and the row (section 3), the `QpStatus` doc rewrite, `docs/qp-subproblems.md`, the counter renames, `QpSubproblemsDoc.ConstantsMatch` | none | build; `ctest -R 'QpInexact\|Certificate\|Ledger\|Callback\|QpSubproblemsDoc'`; a mapping test for both enums; the four identities of section 3 asserted on every SQP trace row the suite produces; identity; trace goldens regenerated (declared: two new `iter.sqp` keys and the counter renames) |
| 11 | API + FORMAT | O5: the iteration shape (section 6); examples 09 and 10 | none | build; full `ctest`; trace goldens regenerated (declared: the `iter` structure); **`HumanTraceGoldens.*` must pass without regeneration** |
| 12 | FORMAT | O4: the trace key renames (section 5) and the schema doc, with the two extensible regions; `TraceSchemaDoc.EveryKeyDocumented` | none | build; `ctest -R 'TraceV1\|HumanTrace\|JsonLines\|TraceSchemaDoc'`; goldens regenerated (declared: keys only, values byte-identical after a key-map normalization) |
| 13 | docs | `stability.md`, `migration-0.2.md` sections, `counters.md` rewrite and the history move, `README.md`, `getting-started.md`, example 08; every option and counter row's full text (section 8.4); CHANGELOG consolidation (section 9) | none | `ctest -R 'OptionsReference\|CountersReference\|HeaderDocs'`; examples build and run |
| 14 | **BEHAVIOUR** (Branch A only) | the flip (section 10) | Goldens and pins re-derived (declared); `sqp_experimental_perturbed.txt` unchanged (it sets `true` explicitly) | full `ctest` Debug and Release; evidence cited |
| 15 | — | Re-run the inventory's §6 method from `f5a55bc7e` to the head; confirm every row of §7 is done; generate and commit `tests/compat/manifest/v0.2.0.txt`; run `scripts/check_patch_compat.sh` with the head as its own base (the consumer, built against the head's installed headers, linked to the head's archive) to prove the release check runs end to end | — | — (the owner tags v0.2.0 and merges) |

**Outside this repository, owned by the round** (finding 10). hven-bench's
`lanes/hven/hven_bench_cell.cpp` sets `qp.stationarity_witness_reading` (`:894-903`, guarded by
`if constexpr (requires ...)`) and `row_scaling_power_of_two` (`:1002`) by field, and it reads
counters through `dump_counters`, whose keys gain `diagnostics.` in step 8. One hven-bench commit,
on a branch, lands with the round's merge. It sets both keys through `ExperimentalOptions::set(name,
value)`. Its counter reader maps the new `diagnostics.*` and `diagnostics.experimental.*` keys to
its existing CSV column names, so frozen-baseline comparisons are unaffected. It drops its use of
`certificate_gate_refusals`. Verification: hven-bench builds against the round's head and passes
its own tests and a one-cell smoke, run untimed (no timing is quoted). Its two
`scripts/w2_*compare.py` readers name moved counters only in frozen-CSV column names, so they are
not touched. tycho reads none of the moved or removed names (checked with `git grep` at its
current head), so it needs no change.

After the tag: `qp-indep` rebases onto v0.2.0, re-plumbs onto the experimental keys
`qp.metric_free_independence` / `qp.independence_sigma_tol` (ids 7, 8) and 26 owned counters
`qp.indep_*`, and lands for v0.2.1. Before that landing, both `scripts/check_patch_surface.sh
v0.2.0..HEAD` and `scripts/check_patch_compat.sh v0.2.0 <build>` must pass. This is the first real
positive use of each.

**Measurement note.** Every step but 14 leaves the default path numerically unchanged, and each is
verified by counters and identity only. Step 9b changes behaviour for callers who had enabled a QPD
arm, and its refusal tests and migration entry are its evidence. No timing is taken or quoted.
Step 14 carries the flip's own evidence.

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

4. **Q4. Per-field text for the diagnostics counters: tag-blocking, or allowed to follow in
   v0.2.1?** (New in revision 2; section 8.4.) Your principle makes the generated counters
   reference the contract, so every counter needs standalone text. The core and experimental
   counters, and every option, are tag-blocking in this design. About 400 diagnostics counters
   remain, and most of their current comments cite source files or design notes, so each needs
   rewriting. Text changes cannot change the API, so they are allowed in a patch.
   **Recommendation: tag-blocking.** The work splits by struct and runs in parallel. Diagnostics
   are in every trace a user reads, so they need the same standard. Choose "may follow in
   v0.2.1" only if the tag date has to hold and the text is not done.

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
- **Read for revision 2** (at `2e26c032b`): the review's findings, and the code each one cites.
  That code: `src/sqp/qp_inexact_acceptance.cpp` and its header; the six `resolve_qp_inexact` call
  sites and the row/info copies in `src/sqp/sqp_solver.cpp`; `detail/qp/qp_problem.h`
  (`QpSolution`); `core/ledger.h`; the write sites and guards in `src/qp/walk/walk_engine.cpp`
  listed in 2.12.1; `options_fingerprint` and its callers; `src/qp/qp_dump_writer.cpp`,
  `tests/qp/support/qp_dump.h`, `tests/qp/oracle_harness/qpio.py`, and the 88 fixtures' `result`
  tokens; the options-dump fixtures and `test_options_dump.cpp`'s pins;
  `scripts/check_export_contract.sh`, `tests/core/test_layering.cpp`, the self-containment and
  install rules; `src/solver/options_reference.cpp` and the counters tables (row counts);
  `bench/` (`QpEngine` sites, `corpus_cells.h`); and hven-bench and tycho, searched with
  `git grep` for every moved name.
- **Not done:** no build, no run. The counter-move test-reference estimate (about 260) is the
  inventory's. Line numbers are at `2e26c032b`. The sizeof values in section 11 are the values
  today; the new values are observed by the implementer, not predicted here.

---

## 14. Review record (revision 2)

Review: Codex, read-only, of revision 1 (`2e26c032b`). Verdict: "implementable after the listed
fixes". Coordinator ruling: all findings accepted, each to be checked against the code before it
is applied. Each was checked, and none was found wrong. Where the check added a fact, the
disposition says so.

| # | finding (severity) | checked against | disposition | where the note changed |
|---|---|---|---|---|
| 1 | Typed keys baked defaults and liveness into inline templates in public tags: stale defaults and silent removals for old objects, and two tag definitions in one program (blocker) | revision 1's §2.4 code (`K::default_value` in the inline `get`) | **Accepted.** Tags carry identity only (id, name, type). Defaults, ranges, liveness and `absent` values live only in the library's registry. Every typed operation passes `(id, type)` to an out-of-line function. A retype gets a new id. The library never defines a tag type. | §0 (patch compatibility defined), R7, E2/E10/E11, §2.4, §2.5, §2.6, §2.10 lifecycle, §2.11 (old-object simulation), §2.13 |
| 2 | The QP dump wrote experimental values only when they differ from the current default, so a replay changes meaning across a default change; the test parser ignores unknown tokens (blocker) | `qp_dump_writer.cpp:107-130`, `docs/qp-dump-format.md`, `tests/qp/support/qp_dump.h:128-150` (unknown tokens ignored), `qpio.py:147`, the 88 fixtures' tokens | **Accepted.** `D4QP 2` records every live QP-layer key's effective value by canonical name. A version-2 dump missing a key uses the key's immutable `absent` value, or refuses when there is none. Unknown and tombstoned names refuse. Version 1 keeps its own parser and its historical "absent means false" rule, with an explicit token allowlist. The Python reader and producer are updated. The check added one fact: external dumps (`src=external`) are problems, not recorded solves, and replay on the current defaults. | §2.8, §2.11 (`QpDump.*`), §2.13, §8.3, §9, §11 step 7 |
| 3 | The counter store could not implement "written only when the owner is on" without the options, and fixing that leaked a `detail` type into `SqpSolveEndInfo`; inline slot access goes stale (blocker; the fixed array itself judged sound) | revision 1's §2.9; `trace.h:352-380` | **Accepted.** The store carries a written-bitmap, set by `activate_experimental_counters` at solve start from the resolved options and ORed by the folds. Counter ids are immutable and separate from library-internal slots; typed reads validate the id out of line; slot numbers are never serialized; slots are never reused before 1.0. `SqpSolveEndInfo` is unchanged. The 128-slot array is kept. | §2.9, E8, §2.11 (`ExperimentalCounters.*`, pin 1040) |
| 4 | `qp_inexact_reason` "present iff status is kInexact" can never be present on SQP rows, because the driver resolves the status first; the doc wrongly said an inexact answer is never reported optimal (blocker) | `qp_inexact_acceptance.cpp:144-172, 175-193`; the six call sites (`sqp_solver.cpp:2108 ... 11225`); the row and info copies (`:2604`, `:8636`); `core/ledger.h` (the ledger keeps the raw status) | **Accepted.** `qp_status` keeps its effective meaning. The raw reason is recorded on `QpSolution` by the walk, and a new public `QpInexactDisposition` is recorded by the driver's decision. Both are carried on `SqpIterationInfo` from the same answer the row's status describes. Four identities are asserted. The ledger keeps the simple rule, because it records the raw status. `docs/qp-subproblems.md` states the acceptance rule exactly, with its constants pinned by a test. | §3, §6 table, §7, §9, §11 step 10 |
| 5 | Docs still delegated the full contract to header comments (blocker) | `options_reference.cpp:100`, `docs/options-reference.md:5`, revision 1's §4 docs bullet | **Accepted.** The field-table rows are the single source of every option's and counter's contract. Two generated outputs come from them: the reference pages and the header comments (`sync_header_docs.py`, drift-checked by `HeaderDocs.InSync`). The note defines what each counter entry must contain. Scope is stated: options, core and experimental counters are tag-blocking; the diagnostics text is owner question Q4; a class/function API reference waits for the docs-site milestone, with the reason. | §8 (rewritten), §4 docs bullet, §2.7, §12 Q4 |
| 6 | The converged-refinement counter-ownership list was wrong for `converged_refinement_arms`, `farkas_rounding_refusals`, `optimal_row_gray_exits`; `certificate_gate_refusals` is dead (should-fix) | every write site and guard in `walk_engine.cpp` (table in 2.12.1) | **Accepted.** An audited owner table, read from the guards: six owned counters; the three named stay diagnostics; `certificate_gate_refusals` is removed. The check added one fact: `probe_unverified_restores`' guard also requires `independent_working_set`, which is still under the option. | §1.3, §2.12, §2.12.1, §9, §11 step 9c |
| 7 | The fingerprint must fold the option identity, not just values; the public `options_fingerprint` overload becomes misleading (should-fix) | `walk_engine.cpp:95-157` (today's per-switch tags 1-9), `qp_types.h:257-298`, callers in the library and tests; bench, examples, tycho and hven-bench have none | **Accepted.** Every `QpExperimental` member is folded as `(id, type, value)`, always. The test asserts pairwise-distinct single-member flips. `options_fingerprint` moves to `detail`, with no form lacking `QpExperimental`. | §1.3, §2.8, §2.11, §7, §9 |
| 8 | The compatibility "proof" recompiled both sides with the same probe, and the patch script's planned first run was vacuous (`HEAD..HEAD`) (should-fix) | revision 1's §2.11 and step 15 | **Accepted**, with the coordinator's definition: source compatibility plus correct behaviour of an object compiled against v0.2.0 headers when linked with v0.2.1. In-tree: the old-object simulation. At release: `check_patch_compat.sh` builds the tag's frozen consumer against the tag's installed headers and links it with the candidate archive; an ABI manifest is diffed. `check_patch_surface.sh` gets a synthetic-range self-test, a real negative run (step 9a) and its first real positive run at `qp-indep`. | §0, §2.10 text, §2.11, §11 steps 7, 9a, 15 |
| 9 | The commit plan understated fixture and pin changes and called steps 1-13 behaviour-neutral, though QPD removal is a live opt-in removal (should-fix) | the 9 options-dump fixtures (line numbers checked), `test_options_dump.cpp:69-90`, `test_degeneracy_bands.cpp` | **Accepted.** Every step lists its exact fixture lines and the pins it may move, re-observed in that step. Steps carry labels (API, API-dead, FORMAT, OPT-IN REMOVAL, BEHAVIOUR). Step 9b is labelled OPT-IN REMOVAL, with refusal tests. Experimental keys get their own perturbed fixture outside `options_dump/`, so a patch can add a key without touching a stable fixture. | §2.11 (`OptionsDump.*`), §10 last paragraph, §11 |
| 10 | Consumer coverage was incomplete: bench probes and replay tools construct `QpEngine`; QPD reaches mutation scripts, oracle arms and CMake lists; bench counter readers; `ctest -R Qpd` can pass on zero tests (should-fix) | `bench/ssn_safeguard_probe.cpp:176`, `bench/ipqp_e1_arm.h:527`, `qp_oracle_replay.cpp:213, 318, 421`, `qp_trace_replay.cpp:258`, `qpd_mutations.py`, `tests/qp/CMakeLists.txt:15, 106`, `tests/sqp/CMakeLists.txt:35`, `bench/corpus_cells.h:1733`; hven-bench `hven_bench_cell.cpp:894-1014` | **Accepted.** A coverage configuration with every optional target on, `--no-tests=error`, per-step `rg` absence gates, an explicit file list for step 9b, and the hven-bench update as an owned deliverable with its own verification. tycho was checked and needs nothing. | §2.8, §11 conventions, step 9b, "Outside this repository" |
| 11 | The opt-in header conflicts with the enforced "umbrella includes every public header" rule and the directory and layering checks (should-fix) | `check_export_contract.sh:165, 201-214`, `test_layering.cpp:406`, `CLAUDE.md` structure block; the self-containment (`tests/CMakeLists.txt:600`) and install (`CMakeLists.txt:665`) rules glob every header already | **Accepted.** In step 7's commit: the known-directory list, the umbrella check (plus a check that the umbrella includes nothing under `experimental/`), the tag-free rule, the layering classifier (`experimental` at `kCore`), and `CLAUDE.md`. The self-containment test and install rule need no edit, which the check established; the install smoke checks the headers. Only key headers are opt-in; both containers stay in the umbrella. | §2.4, §11 step 7 |
| 12 | Iteration diagnostics were declared unstable, but trace v1 was frozen except `counters` (should-fix) | revision 1's §2.10, §5, §6 | **Accepted**, by making `iter.diagnostics` a second extensible region of trace v1. It changes only in a minor release, with the C++ struct, and readers treat a missing key there as absent. Stated in the stability text, the schema doc and §6. | §2.10 text, §5 schema bullets, §6 |
| 13 | The Python binding adapter was underspecified (nit) | `bindings/` is empty | **Accepted.** There is a typed by-name setter, `set(name, ExperimentalValue)`, with explicit conversion rules; Python scalars map to it and `str` goes to the string parser. `experimental_key_state()` tells `KeyError` from `ValueError` without parsing a message. | §2.4, §2.7 |

**Kept from revision 1, as the review judged sound:** the single stable `ExperimentalOptions`
value with a fixed `Entry`, which keeps `IpmOptions` / `SqpOptions` layouts unchanged across
registry-only changes; the immutable registry with resolve-once structs (thread-safe;
`set_options()` already refuses replacement during a solve, `sqp_solver.cpp:3044`); the no-default
`QpExperimental` argument on `QpEngine`; the stable-core / unstable-diagnostics counter split; the
common callback-block-plus-diagnostics iteration shape; the fixed-slot counter array; and the
option moves and the dense-limit removals.

**New owner question from the fixes:** Q4 (section 12) only. The other consequences (a public
`QpInexactDisposition`, QP dump version 2, `options_fingerprint` moving to `detail`, the
`certificate_gate_refusals` removal) follow directly from decisions already made, and this note
makes them.
