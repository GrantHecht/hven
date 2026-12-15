// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief The experimental-options container: a stable value type holding the explicitly set
///        experimental keys of one `IpmOptions` / `SqpOptions` value.
///
/// The keys themselves are not declared here: they are tag types in `hven::experimental`, in
/// `<hven/experimental/options.h>`, a header the umbrella does not include. Including it is the
/// opt-in to keys that may change or be removed in any release (see the "Experimental options"
/// sections of docs/options-reference.md). A key tag carries only its immutable identity (`id`,
/// `name`, `value_type`); every default, range and liveness fact lives in the library, and every
/// typed operation below asks the library, so an object compiled against an older release's
/// headers gets the current release's defaults, ranges and refusals.

#include <concepts>
#include <cstdint>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include <hven/core/types.h>

namespace hven {

/// The value of one experimental option. An enum-typed key is carried as its integer value.
using ExperimentalValue = std::variant<bool, std::int64_t, double>;

/// The value type of an experimental key, as the library's registry records it.
enum class ExperimentalType : std::uint8_t { kBool, kInteger, kDouble, kEnum };

/// Whether the running library knows a key name (for tools and bindings; never throws).
enum class ExperimentalKeyState : std::uint8_t { kLive, kRemoved, kUnknown };

/// A key type from <hven/experimental/options.h>: identity only.
template <class K>
concept ExperimentalOptionKey =
    requires {
        typename K::value_type;
        { K::id } -> std::convertible_to<std::uint32_t>;
        { K::name } -> std::convertible_to<std::string_view>;
    } && (std::is_same_v<typename K::value_type, bool> ||
          std::is_same_v<typename K::value_type, Index> ||
          std::is_same_v<typename K::value_type, double> || std::is_enum_v<typename K::value_type>);

namespace detail {
struct ExperimentalOptionsAccess;
} // namespace detail

/// Options added between major revisions. See docs/stability.md and the "Experimental options"
/// sections of docs/options-reference.md. Every key may change or be removed in any release.
///
/// Only explicitly set keys are stored (a key set to its default value is still stored and still
/// printed by `dump_options`). An unknown, removed or retyped key, a value of the wrong type and a
/// value outside the key's range each throw `std::invalid_argument` naming the key; a key set on
/// the engine it does not apply to throws from that engine's `validate()`.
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
        return from_value<typename K::value_type>(
            get_checked(K::id, type_code<typename K::value_type>()));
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
    // Disambiguates a string literal, which would otherwise convert to both overloads.
    ExperimentalOptions &set(std::string_view name, const char *value) {
        return set(name, std::string_view(value));
    }
    // By name with a typed value (tools and bindings): the same checks. An integer value is
    // accepted for a double key when it converts exactly; a bool is accepted only by a bool key;
    // an enum key accepts an integer that names one of its enumerators.
    ExperimentalOptions &set(std::string_view name, const ExperimentalValue &value);
    /// The key's value in dump spelling; the current default if unset.
    std::string get(std::string_view name) const;
    bool is_set(std::string_view name) const;
    void reset(std::string_view name);

    void clear() noexcept { entries_.clear(); }
    bool empty() const noexcept { return entries_.empty(); }
    /// The set keys, ascending by id: (name, value in dump spelling).
    std::vector<std::pair<std::string, std::string>> entries() const;
    bool operator==(const ExperimentalOptions &) const = default;

  private:
    friend struct detail::ExperimentalOptionsAccess;

    struct Entry {
        std::uint32_t id;
        ExperimentalValue value;
        bool operator==(const Entry &) const = default;
    };
    std::vector<Entry> entries_; // sorted by id; explicitly set keys only

    // All four defined in src/solver/experimental_options.cpp.
    ExperimentalOptions &set_checked(std::uint32_t id, ExperimentalType t, ExperimentalValue v);
    ExperimentalValue get_checked(std::uint32_t id, ExperimentalType t) const;
    bool is_set_checked(std::uint32_t id, ExperimentalType t) const;
    void reset_checked(std::uint32_t id, ExperimentalType t);

    // Conversions between a C++ type and (ExperimentalType, ExperimentalValue). They carry no
    // key-specific fact.
    template <class T> static constexpr ExperimentalType type_code() {
        if constexpr (std::is_same_v<T, bool>)
            return ExperimentalType::kBool;
        else if constexpr (std::is_enum_v<T>)
            return ExperimentalType::kEnum;
        else if constexpr (std::is_same_v<T, double>)
            return ExperimentalType::kDouble;
        else
            return ExperimentalType::kInteger;
    }
    template <class T> static ExperimentalValue to_value(T v) {
        if constexpr (std::is_same_v<T, bool>)
            return ExperimentalValue(v);
        else if constexpr (std::is_same_v<T, double>)
            return ExperimentalValue(v);
        else
            return ExperimentalValue(static_cast<std::int64_t>(v));
    }
    template <class T> static T from_value(const ExperimentalValue &v) {
        if constexpr (std::is_same_v<T, bool>)
            return std::get<bool>(v);
        else if constexpr (std::is_same_v<T, double>)
            return std::get<double>(v);
        else
            return static_cast<T>(std::get<std::int64_t>(v));
    }
};

/// The registry's view of one name in THIS library (no throw).
ExperimentalKeyState experimental_key_state(std::string_view name) noexcept;

} // namespace hven
