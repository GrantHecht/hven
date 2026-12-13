// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief The options of both engines as data: one row per field, and the generated reference.
///
/// The rows are read off the same per-struct tables the options dump is written over, so a field
/// cannot be in one and missing from the other. `docs/options-reference.md` is
/// `write_options_reference()`'s output, checked in; a test fails when the two differ.

#include <cstdint>
#include <iosfwd>
#include <string>
#include <vector>

namespace hven {

/// @brief How stable a field is (docs/stability.md).
///
/// hven follows semantic versioning. While the version is 0.x, a minor release (0.x -> 0.(x+1))
/// may contain breaking changes and a patch release may not. From 1.0.0, a breaking change
/// requires a new major version. A BREAKING release is a minor release while hven is 0.x, a major
/// release from 1.0.0.
enum class OptionTier {
    /// The stable tier: changes only at a breaking release, and every change is listed in that
    /// release's migration guide.
    kUser,
    /// The advanced tier (`advanced.`, `advanced.ipqp.`): may change at any breaking release
    /// without a deprecation period; never changes in a patch release (the layout is fixed within
    /// a patch series).
    kAdvanced,
    /// An experimental key (`experimental.`): may be added, changed, given a new default or
    /// removed in any release, a patch included (docs/stability.md).
    kExperimental,
};

/// @brief One options field.
struct OptionInfo {
    /// The dumped name: `common.threads`, `advanced.ipqp.barrier_min`, `barrier_initial`.
    std::string name;
    /// `bool`, `int`, `Index`, `double`, an enum's name, `optional<T>`, `list<T>`, `string` or
    /// `callable`.
    std::string type;
    /// The default, in the options dump's spelling (`1e-06`, `kLoqo`, `unset`, `[kOptimize]`).
    std::string default_value;
    /// The accepted values, in words: `finite, > 0`, `(0, 1)`, `one of kA, kB`, `any`. An
    /// optional's range describes its engaged value and says `unset` is allowed.
    std::string range;
    /// The option's complete description: lines separated by `\n`, paragraphs by an empty line.
    std::string doc;
    OptionTier tier;
    /// The release that added an experimental key (`0.2.0`); empty on stable rows.
    std::string since;
};

/// @brief One removed, graduated or retyped experimental key (a tombstone). The library keeps
///        every tombstone until 1.0 and refuses the key by name with `replacement`.
struct RemovedExperimentalOption {
    /// The key's immutable id.
    std::uint32_t id;
    /// The retired C++ tag name in `hven::experimental`.
    std::string tag;
    /// The dump name (`qp.x`).
    std::string name;
    /// `removed`, `graduated` or `retyped`.
    std::string kind;
    /// The release that removed it.
    std::string removed_in;
    /// What replaced it, or the behaviour that remains.
    std::string replacement;
};

/// @brief Every field of `IpmOptions`, in declaration order, nested structs flattened under their
///        member names, then one row per live interior-point experimental key
///        (`experimental.<key>`, tier kExperimental). Defaults are `IpmOptions{}`'s.
const std::vector<OptionInfo> &ipm_option_info();

/// @brief Every field of `SqpOptions`, in declaration order, nested structs flattened under their
///        member names, then one row per live SQP-scope experimental key (`experimental.<key>`,
///        tier kExperimental). Defaults are `SqpOptions{}`'s.
const std::vector<OptionInfo> &sqp_option_info();

/// @brief Every experimental option this library has removed, graduated or retyped, ascending by
///        id.
const std::vector<RemovedExperimentalOption> &removed_experimental_options();

/// @brief Every experimental counter this library has removed, graduated or retyped, ascending by
///        id.
const std::vector<RemovedExperimentalOption> &removed_experimental_counters();

/// @brief Writes the options reference (Markdown): the shared `common.` options with each engine's
///        default, each engine's user and advanced options, and the enumerator legend.
///
/// The output is the contents of `docs/options-reference.md`. Deterministic, and independent of the
/// caller's stream state. Regenerate with the `options-reference` CMake target.
void write_options_reference(std::ostream &os);

} // namespace hven
