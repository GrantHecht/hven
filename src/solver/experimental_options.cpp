// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The experimental options' registry, the container's out-of-line checks, resolution, the dump
// lines and the info rows. Every typed operation of `ExperimentalOptions` lands here with only the
// key's (id, type code): the default, the range and the liveness of a key are this library's, so
// an object compiled against an older release's headers gets this release's answers.
//
// CLAUDE.md section 4: every refusal is a single `throw std::invalid_argument(fmt::format(...))`
// naming the key. The range test is written in the negated-acceptance form (`!(v > lo)`), which
// refuses NaN in every HVEN_FP_MODE, because none has finite-math-only (the reasoning is recorded
// in src/sqp/sqp_options.cpp).
//
// THE TAG-FREE RULE: this file expands the key list's macro with its own row macros and never
// includes <hven/experimental/options.h>; the library defines no tag type.

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#if defined(__APPLE__)
#include <xlocale.h>
#endif

#include <fmt/format.h>

#include <hven/core/version.h>
#include <hven/detail/core/experimental_counter_registry.h>
#include <hven/detail/core/experimental_registry.h>
#include <hven/detail/solver/experimental_resolved.h>
#include <hven/detail/solver/option_info_builder.h>
#include <hven/solver/experimental_options.h>
#include <hven/solver/options_reference.h>

namespace hven::detail {
namespace {

enum class Layer : std::uint8_t { kQp, kSqp, kIpm, kTest };

template <class T> constexpr ExperimentalType type_code_of() {
    if constexpr (std::is_same_v<T, bool>)
        return ExperimentalType::kBool;
    else if constexpr (std::is_enum_v<T>)
        return ExperimentalType::kEnum;
    else if constexpr (std::is_same_v<T, double>)
        return ExperimentalType::kDouble;
    else
        return ExperimentalType::kInteger;
}

// ---- Identity (the key list) ------------------------------------------------------------------
struct KeyIdentity {
    std::uint32_t id;
    std::string_view tag;
    std::string_view name;
    ExperimentalType type;
};

#define HVEN_DETAIL_IDENTITY_ROW(T, i, n, Ty) KeyIdentity{i, #T, n, type_code_of<Ty>()},
constexpr KeyIdentity kIdentityRows[] = {
    KeyIdentity{0, "", "", ExperimentalType::kBool}, // sentinel: keeps the array non-empty
    HVEN_EXPERIMENTAL_OPTION_KEYS(HVEN_DETAIL_IDENTITY_ROW)
        HVEN_DETAIL_EXPERIMENTAL_TEST_KEYS(HVEN_DETAIL_IDENTITY_ROW)};
#undef HVEN_DETAIL_IDENTITY_ROW
constexpr std::size_t kIdentityCount = std::size(kIdentityRows) - 1;

// ---- Metadata (the registry's tables) ---------------------------------------------------------
struct AbsentCell {
    bool has = false;
    double value = 0.0;
};
constexpr AbsentCell absent_cell(NoAbsent) { return {}; }
constexpr AbsentCell absent_cell(double v) { return {true, v}; }

struct KeyMeta {
    std::uint32_t id;
    Layer layer;
    std::string_view member;
    double default_value;
    AbsentCell absent;
    OptionRange range;
    std::string_view since;
    std::string_view doc;
};

#define HVEN_DETAIL_META_ROW(L)                                                                    \
    [[maybe_unused]] constexpr auto meta_row_##L =                                                 \
        [](std::uint32_t i, std::string_view m, double def, AbsentCell a, OptionRange r,           \
           std::string_view since,                                                                 \
           std::string_view doc) { return KeyMeta{i, Layer::L, m, def, a, r, since, doc}; };
HVEN_DETAIL_META_ROW(kQp)
HVEN_DETAIL_META_ROW(kSqp)
HVEN_DETAIL_META_ROW(kIpm)
HVEN_DETAIL_META_ROW(kTest)
#undef HVEN_DETAIL_META_ROW

#define HVEN_DETAIL_QP_ROW(i, m, def, ab, r, s, d)                                                 \
    meta_row_kQp(i, #m, static_cast<double>(def), absent_cell(ab), r, s, d),
#define HVEN_DETAIL_SQP_ROW(i, m, def, ab, r, s, d)                                                \
    meta_row_kSqp(i, #m, static_cast<double>(def), absent_cell(ab), r, s, d),
#define HVEN_DETAIL_IPM_ROW(i, m, def, ab, r, s, d)                                                \
    meta_row_kIpm(i, #m, static_cast<double>(def), absent_cell(ab), r, s, d),
#define HVEN_DETAIL_TEST_ROW(i, m, def, ab, r, s, d)                                               \
    meta_row_kTest(i, #m, static_cast<double>(def), absent_cell(ab), r, s, d),
constexpr KeyMeta kMetaRows[] = {
    KeyMeta{0, Layer::kTest, "", 0.0, {}, r_any(), "", ""}, // sentinel
    HVEN_EXPERIMENTAL_QP_OPTIONS(HVEN_DETAIL_QP_ROW)
        HVEN_DETAIL_EXPERIMENTAL_TEST_QP_OPTIONS(HVEN_DETAIL_QP_ROW)
            HVEN_EXPERIMENTAL_SQP_OPTIONS(HVEN_DETAIL_SQP_ROW)
                HVEN_EXPERIMENTAL_IPM_OPTIONS(HVEN_DETAIL_IPM_ROW)
                    HVEN_DETAIL_EXPERIMENTAL_TEST_OPTIONS(HVEN_DETAIL_TEST_ROW)};
#undef HVEN_DETAIL_QP_ROW
#undef HVEN_DETAIL_SQP_ROW
#undef HVEN_DETAIL_IPM_ROW
#undef HVEN_DETAIL_TEST_ROW
constexpr std::size_t kMetaCount = std::size(kMetaRows) - 1;

// ---- Tombstones -------------------------------------------------------------------------------
struct Tombstone {
    std::uint32_t id;
    std::string_view tag;
    std::string_view name;
    ExperimentalTombstoneKind kind;
    std::string_view removed_in;
    std::string_view replacement;
};
#define HVEN_DETAIL_TOMBSTONE_ROW(i, T, n, k, in, repl)                                            \
    Tombstone{i, #T, n, ExperimentalTombstoneKind::k, in, repl},
constexpr Tombstone kTombstoneRows[] = {
    Tombstone{0, "", "", ExperimentalTombstoneKind::kRemoved, "", ""}, // sentinel
    HVEN_EXPERIMENTAL_REMOVED_OPTIONS(HVEN_DETAIL_TOMBSTONE_ROW)
        HVEN_DETAIL_EXPERIMENTAL_TEST_REMOVED(HVEN_DETAIL_TOMBSTONE_ROW)};
#undef HVEN_DETAIL_TOMBSTONE_ROW
constexpr std::size_t kTombstoneCount = std::size(kTombstoneRows) - 1;

// ---- The joined live table --------------------------------------------------------------------
struct Key {
    KeyIdentity identity;
    KeyMeta meta;
};

constexpr std::string_view layer_prefix(Layer l) {
    switch (l) {
    case Layer::kQp:
        return "qp.";
    case Layer::kSqp:
        return "sqp.";
    case Layer::kIpm:
        return "ipm.";
    case Layer::kTest:
        return "test.";
    }
    return "";
}

// A QP-table key may carry any QP-layer prefix.
constexpr bool prefix_matches(Layer l, std::string_view name) {
    if (l == Layer::kQp)
        return name.starts_with("qp.") || name.starts_with("ipqp.") || name.starts_with("ssn.");
    return name.starts_with(layer_prefix(l));
}

constexpr bool value_admitted(ExperimentalType t, double v, const OptionRange &r);

constexpr bool registry_is_consistent() {
    for (std::size_t a = 1; a <= kIdentityCount; ++a) {
        std::size_t rows = 0;
        for (std::size_t b = 1; b <= kMetaCount; ++b)
            rows += kMetaRows[b].id == kIdentityRows[a].id ? 1 : 0;
        if (rows != 1)
            return false; // a key without exactly one metadata row
        for (std::size_t b = a + 1; b <= kIdentityCount; ++b) {
            if (kIdentityRows[b].id == kIdentityRows[a].id)
                return false; // a duplicate id
            if (kIdentityRows[b].name == kIdentityRows[a].name)
                return false; // a live name twice
            if (kIdentityRows[b].tag == kIdentityRows[a].tag)
                return false; // a tag twice
        }
        for (std::size_t t = 1; t <= kTombstoneCount; ++t) {
            if (kTombstoneRows[t].id == kIdentityRows[a].id)
                return false; // a tombstone id that is live
            if (kTombstoneRows[t].tag == kIdentityRows[a].tag)
                return false; // a retired tag name reused
            if (kTombstoneRows[t].name == kIdentityRows[a].name &&
                kTombstoneRows[t].kind != ExperimentalTombstoneKind::kRetyped)
                return false; // only a retyped key's name may be live again
        }
    }
    for (std::size_t b = 1; b <= kMetaCount; ++b) {
        std::size_t keys = 0;
        for (std::size_t a = 1; a <= kIdentityCount; ++a) {
            if (kIdentityRows[a].id != kMetaRows[b].id)
                continue;
            ++keys;
            if (!prefix_matches(kMetaRows[b].layer, kIdentityRows[a].name))
                return false; // the name's layer is not its table's
            const ExperimentalType t = kIdentityRows[a].type;
            if (!value_admitted(t, kMetaRows[b].default_value, kMetaRows[b].range))
                return false; // a default outside the key's type or range
            if (kMetaRows[b].absent.has &&
                !value_admitted(t, kMetaRows[b].absent.value, kMetaRows[b].range))
                return false; // an absent value outside the key's type or range
        }
        if (keys != 1)
            return false; // a metadata row naming no key
    }
    for (std::size_t t = 1; t <= kTombstoneCount; ++t)
        for (std::size_t u = t + 1; u <= kTombstoneCount; ++u)
            if (kTombstoneRows[t].id == kTombstoneRows[u].id)
                return false; // a tombstone id twice
    return true;
}

constexpr bool value_admitted(ExperimentalType t, double v, const OptionRange &r) {
    if (t == ExperimentalType::kBool && !(v == 0.0 || v == 1.0))
        return false;
    if (t == ExperimentalType::kInteger && static_cast<double>(static_cast<std::int64_t>(v)) != v)
        return false;
    if (r.kind != OptionRange::Kind::kInterval)
        return true;
    if (r.has_lo && (r.lo_open ? !(v > r.lo) : !(v >= r.lo)))
        return false;
    if (r.has_hi && (r.hi_open ? !(v < r.hi) : !(v <= r.hi)))
        return false;
    if (r.finite && v == std::numeric_limits<double>::infinity())
        return false;
    return true;
}

static_assert(registry_is_consistent(),
              "the experimental options' key list, metadata tables and tombstones disagree: every "
              "live id needs exactly one metadata row in the table of its name's layer, ids and "
              "tag names are never reused, and every default and absent value lies in its range");

const std::vector<Key> &live_keys() {
    static const std::vector<Key> keys = [] {
        std::vector<Key> out;
        for (std::size_t a = 1; a <= kIdentityCount; ++a)
            for (std::size_t b = 1; b <= kMetaCount; ++b)
                if (kMetaRows[b].id == kIdentityRows[a].id)
                    out.push_back(Key{kIdentityRows[a], kMetaRows[b]});
        std::sort(out.begin(), out.end(),
                  [](const Key &x, const Key &y) { return x.identity.id < y.identity.id; });
        return out;
    }();
    return keys;
}

const Key *find_live(std::uint32_t id) {
    for (const Key &k : live_keys())
        if (k.identity.id == id)
            return &k;
    return nullptr;
}

const Key *find_live(std::string_view name) {
    for (const Key &k : live_keys())
        if (k.identity.name == name)
            return &k;
    return nullptr;
}

const Tombstone *find_tombstone(std::uint32_t id) {
    for (std::size_t t = 1; t <= kTombstoneCount; ++t)
        if (kTombstoneRows[t].id == id)
            return &kTombstoneRows[t];
    return nullptr;
}

const Tombstone *find_tombstone(std::string_view name) {
    for (std::size_t t = 1; t <= kTombstoneCount; ++t)
        if (kTombstoneRows[t].name == name)
            return &kTombstoneRows[t];
    return nullptr;
}

std::string_view type_word(ExperimentalType t) {
    switch (t) {
    case ExperimentalType::kBool:
        return "bool";
    case ExperimentalType::kInteger:
        return "integer";
    case ExperimentalType::kDouble:
        return "double";
    case ExperimentalType::kEnum:
        return "enum";
    }
    return "unknown";
}

std::string_view kind_word(ExperimentalTombstoneKind k) {
    switch (k) {
    case ExperimentalTombstoneKind::kRemoved:
        return "removed";
    case ExperimentalTombstoneKind::kGraduated:
        return "graduated";
    case ExperimentalTombstoneKind::kRetyped:
        return "retyped";
    }
    return "removed";
}

[[noreturn]] void throw_unknown(std::string_view name) {
    throw std::invalid_argument(fmt::format(
        "experimental option '{}' is not known to hven {}; see the Experimental options section "
        "of docs/options-reference.md",
        name, ::hven::version()));
}

[[noreturn]] void throw_tombstoned(const Tombstone &t, ExperimentalType caller_type) {
    if (t.kind == ExperimentalTombstoneKind::kRetyped) {
        throw std::invalid_argument(fmt::format(
            "experimental option '{}' (id {}, {}) was retyped in {} to {}; rebuild against the "
            "current <hven/experimental/options.h>",
            t.name, t.id, type_word(caller_type), t.removed_in, t.replacement));
    }
    throw std::invalid_argument(fmt::format("experimental option '{}' was {} in {} ({})", t.name,
                                            kind_word(t.kind), t.removed_in, t.replacement));
}

[[noreturn]] void throw_tombstoned_by_name(const Tombstone &t) {
    throw std::invalid_argument(fmt::format("experimental option '{}' was {} in {} ({})", t.name,
                                            kind_word(t.kind), t.removed_in, t.replacement));
}

// The key a typed call names: live with the caller's type, or a refusal naming why not.
const Key &resolve_typed(std::uint32_t id, ExperimentalType t) {
    if (const Key *k = find_live(id)) {
        if (k->identity.type != t) {
            throw std::invalid_argument(fmt::format(
                "experimental option '{}' (id {}) is a {} in hven {}, but the caller's key names "
                "a {}; rebuild against the current <hven/experimental/options.h>",
                k->identity.name, id, type_word(k->identity.type), ::hven::version(),
                type_word(t)));
        }
        return *k;
    }
    if (const Tombstone *s = find_tombstone(id))
        throw_tombstoned(*s, t);
    throw std::invalid_argument(fmt::format(
        "experimental option with id {} is not known to hven {}; see the Experimental options "
        "section of docs/options-reference.md",
        id, ::hven::version()));
}

const Key &resolve_name(std::string_view name) {
    if (const Key *k = find_live(name))
        return *k;
    if (const Tombstone *s = find_tombstone(name))
        throw_tombstoned_by_name(*s);
    throw_unknown(name);
}

std::string range_words(const Key &k) {
    return describe_option_range(k.meta.range, k.identity.type == ExperimentalType::kInteger);
}

double as_double(const ExperimentalValue &v) {
    if (const bool *b = std::get_if<bool>(&v))
        return *b ? 1.0 : 0.0;
    if (const std::int64_t *i = std::get_if<std::int64_t>(&v))
        return static_cast<double>(*i);
    return std::get<double>(v);
}

std::string spell(const ExperimentalValue &v) {
    if (const bool *b = std::get_if<bool>(&v))
        return *b ? "true" : "false";
    if (const std::int64_t *i = std::get_if<std::int64_t>(&v))
        return format_int(static_cast<long long>(*i));
    return format_double(std::get<double>(v));
}

ExperimentalValue default_of(const Key &k) {
    switch (k.identity.type) {
    case ExperimentalType::kBool:
        return ExperimentalValue(k.meta.default_value != 0.0);
    case ExperimentalType::kInteger:
    case ExperimentalType::kEnum:
        return ExperimentalValue(static_cast<std::int64_t>(k.meta.default_value));
    case ExperimentalType::kDouble:
        return ExperimentalValue(k.meta.default_value);
    }
    return ExperimentalValue(false);
}

// The range check every stored value passes, at `set` and again at `validate`.
void check_range(const Key &k, const ExperimentalValue &v) {
    if (k.identity.type == ExperimentalType::kBool)
        return;
    if (!range_admits(k.meta.range, as_double(v))) {
        throw std::invalid_argument(fmt::format("experimental option '{}' ({}) must be {}",
                                                k.identity.name, spell(v), range_words(k)));
    }
}

// A typed-by-name value converted to the key's own alternative, or a refusal.
ExperimentalValue convert(const Key &k, const ExperimentalValue &v) {
    const std::string_view name = k.identity.name;
    switch (k.identity.type) {
    case ExperimentalType::kBool:
        if (std::holds_alternative<bool>(v))
            return v;
        throw std::invalid_argument(fmt::format(
            "experimental option '{}' takes a bool (true or false); got {}", name, spell(v)));
    case ExperimentalType::kInteger:
    case ExperimentalType::kEnum:
        if (std::holds_alternative<std::int64_t>(v))
            return v;
        throw std::invalid_argument(
            fmt::format("experimental option '{}' takes an integer; got {}", name, spell(v)));
    case ExperimentalType::kDouble:
        if (std::holds_alternative<double>(v))
            return v;
        if (const std::int64_t *i = std::get_if<std::int64_t>(&v)) {
            const double d = static_cast<double>(*i);
            // Exact only: the double must convert back to the same integer.
            if (d < 9223372036854775808.0 && static_cast<std::int64_t>(d) == *i)
                return ExperimentalValue(d);
            throw std::invalid_argument(fmt::format(
                "experimental option '{}' takes a double; the integer {} has no exact double", name,
                *i));
        }
        throw std::invalid_argument(
            fmt::format("experimental option '{}' takes a double; got {}", name, spell(v)));
    }
    throw std::invalid_argument(fmt::format("experimental option '{}': unknown type", name));
}

// Whether the whole text is one double, by the rules of std::from_chars. Apple's libc++ has that
// function for floating point only from macOS 26 on, so there strtod_l reads the text in the C
// locale (a null locale), after what it alone would accept has been refused.
bool parse_double(std::string_view text, double &value) {
    double parsed = 0.0;
#if defined(__APPLE__)
    if (text.empty() || text.front() == '+' || text.front() == ' ' || text.front() == '\t' ||
        text.front() == '\n' || text.front() == '\v' || text.front() == '\f' ||
        text.front() == '\r')
        return false;
    const std::string_view magnitude = text.front() == '-' ? text.substr(1) : text;
    if (magnitude.starts_with("0x") || magnitude.starts_with("0X"))
        return false;

    std::string copy(text);
    char *end = nullptr;
    const int old_errno = errno;
    errno = 0;
    parsed = strtod_l(copy.c_str(), &end, nullptr);
    const int error = errno;
    errno = old_errno;
    if (end != copy.data() + copy.size() ||
        (error == ERANGE && (std::isinf(parsed) || parsed == 0.0)))
        return false;
#else
    const auto [end, error] =
        std::from_chars(text.data(), text.data() + text.size(), parsed, std::chars_format::general);
    if (error != std::errc() || end != text.data() + text.size() || text.empty())
        return false;
#endif
    value = parsed;
    return true;
}

ExperimentalValue parse(const Key &k, std::string_view text) {
    const std::string_view name = k.identity.name;
    switch (k.identity.type) {
    case ExperimentalType::kBool:
        if (text == "true")
            return ExperimentalValue(true);
        if (text == "false")
            return ExperimentalValue(false);
        throw std::invalid_argument(fmt::format(
            "experimental option '{}' takes a bool ('true' or 'false'); got '{}'", name, text));
    case ExperimentalType::kInteger:
    case ExperimentalType::kEnum: {
        std::int64_t i = 0;
        const auto [p, ec] = std::from_chars(text.data(), text.data() + text.size(), i);
        if (ec != std::errc() || p != text.data() + text.size() || text.empty()) {
            throw std::invalid_argument(fmt::format(
                "experimental option '{}' takes a decimal integer; got '{}'", name, text));
        }
        return ExperimentalValue(i);
    }
    case ExperimentalType::kDouble: {
        double d = 0.0;
        if (!parse_double(text, d)) {
            throw std::invalid_argument(
                fmt::format("experimental option '{}' takes a double; got '{}'", name, text));
        }
        return ExperimentalValue(d);
    }
    }
    throw std::invalid_argument(fmt::format("experimental option '{}': unknown type", name));
}

bool engine_admits(Layer l, OptionEngine e) {
    switch (l) {
    case Layer::kIpm:
        return e == OptionEngine::kIpm;
    case Layer::kQp:
    case Layer::kSqp:
    case Layer::kTest:
        return e == OptionEngine::kSqp;
    }
    return false;
}

template <class T> T from_value_as(const ExperimentalValue &v) {
    if constexpr (std::is_same_v<T, bool>)
        return std::get<bool>(v);
    else if constexpr (std::is_same_v<T, double>)
        return std::get<double>(v);
    else
        return static_cast<T>(std::get<std::int64_t>(v));
}

} // namespace

bool range_admits(const OptionRange &r, double v) {
    if (std::isnan(v))
        return false;
    if (r.kind != OptionRange::Kind::kInterval)
        return true;
    if (r.has_lo && (r.lo_open ? !(v > r.lo) : !(v >= r.lo)))
        return false;
    if (r.has_hi && (r.hi_open ? !(v < r.hi) : !(v <= r.hi)))
        return false;
    if (r.finite && std::isinf(v))
        return false;
    return true;
}

void validate_experimental(const ExperimentalOptions &o, OptionEngine engine,
                           std::string_view solver) {
    using A = ExperimentalOptionsAccess;
    for (std::size_t n = 0; n < A::size(o); ++n) {
        const std::uint32_t id = A::id(o, n);
        const ExperimentalValue &v = A::value(o, n);
        const Key *k = find_live(id);
        if (k == nullptr) {
            if (const Tombstone *s = find_tombstone(id)) {
                throw std::invalid_argument(
                    fmt::format("{}: experimental option '{}' was {} in {} ({})", solver, s->name,
                                kind_word(s->kind), s->removed_in, s->replacement));
            }
            throw std::invalid_argument(
                fmt::format("{}: experimental option with id {} is not known to hven {}", solver,
                            id, ::hven::version()));
        }
        // Re-convert (type) and re-check (range): a stored entry passes the same tests `set` made.
        const ExperimentalValue c = convert(*k, v);
        if (c != v) {
            throw std::invalid_argument(
                fmt::format("{}: experimental option '{}' holds a value of the wrong type", solver,
                            k->identity.name));
        }
        check_range(*k, v);
        if (!engine_admits(k->meta.layer, engine)) {
            throw std::invalid_argument(fmt::format(
                "{}: experimental option '{}' applies to {} only", solver, k->identity.name,
                engine == OptionEngine::kIpm ? "SqpSolver" : "IpmSolver"));
        }
    }
}

SqpExperimental resolve_sqp_experimental(const ExperimentalOptions &o) {
    using A = ExperimentalOptionsAccess;
    SqpExperimental out;
    for (std::size_t n = 0; n < A::size(o); ++n) {
        [[maybe_unused]] const ExperimentalValue &v = A::value(o, n);
        switch (A::id(o, n)) {
#define HVEN_DETAIL_RESOLVE_QP(i, m, def, ab, r, s, d)                                             \
    case i:                                                                                        \
        out.qp.m = from_value_as<ExperimentalKeyValueType<i>::type>(v);                            \
        break;
#define HVEN_DETAIL_RESOLVE_SQP(i, m, def, ab, r, s, d)                                            \
    case i:                                                                                        \
        out.m = from_value_as<ExperimentalKeyValueType<i>::type>(v);                               \
        break;
            HVEN_EXPERIMENTAL_QP_OPTIONS(HVEN_DETAIL_RESOLVE_QP)
            HVEN_DETAIL_EXPERIMENTAL_TEST_QP_OPTIONS(HVEN_DETAIL_RESOLVE_QP)
            HVEN_EXPERIMENTAL_SQP_OPTIONS(HVEN_DETAIL_RESOLVE_SQP)
            HVEN_DETAIL_EXPERIMENTAL_TEST_OPTIONS(HVEN_DETAIL_RESOLVE_SQP)
#undef HVEN_DETAIL_RESOLVE_QP
#undef HVEN_DETAIL_RESOLVE_SQP
        default:
            break; // validate() refused every entry outside this engine's scope
        }
    }
    return out;
}

IpmExperimental resolve_ipm_experimental(const ExperimentalOptions &o) {
    using A = ExperimentalOptionsAccess;
    IpmExperimental out;
    for (std::size_t n = 0; n < A::size(o); ++n) {
        [[maybe_unused]] const ExperimentalValue &v = A::value(o, n);
        switch (A::id(o, n)) {
#define HVEN_DETAIL_RESOLVE_IPM(i, m, def, ab, r, s, d)                                            \
    case i:                                                                                        \
        out.m = from_value_as<ExperimentalKeyValueType<i>::type>(v);                               \
        break;
            HVEN_EXPERIMENTAL_IPM_OPTIONS(HVEN_DETAIL_RESOLVE_IPM)
#undef HVEN_DETAIL_RESOLVE_IPM
        default:
            break;
        }
    }
    return out;
}

std::string experimental_dump_lines(const ExperimentalOptions &o) {
    std::string out;
    for (const auto &[name, value] : o.entries())
        out += "experimental." + name + " = " + value + "\n";
    return out;
}

std::vector<QpDumpKey> qp_dump_keys() {
    std::vector<QpDumpKey> out;
    for (const Key &k : live_keys()) {
        if (k.meta.layer != Layer::kQp)
            continue;
        QpDumpKey row;
        row.name = std::string(k.identity.name);
        row.has_absent = k.meta.absent.has;
        if (row.has_absent) {
            KeyMeta m = k.meta;
            m.default_value = k.meta.absent.value;
            row.absent = spell(default_of(Key{k.identity, m}));
        }
        out.push_back(std::move(row));
    }
    std::sort(out.begin(), out.end(),
              [](const QpDumpKey &x, const QpDumpKey &y) { return x.name < y.name; });
    return out;
}

std::vector<OptionInfo> experimental_option_info(OptionEngine engine) {
    std::vector<OptionInfo> out;
    for (const Key &k : live_keys()) {
        if (!engine_admits(k.meta.layer, engine))
            continue;
        OptionInfo info;
        info.name = "experimental." + std::string(k.identity.name);
        info.type = std::string(
            k.identity.type == ExperimentalType::kInteger ? "Index" : type_word(k.identity.type));
        info.default_value = spell(default_of(k));
        info.range = k.identity.type == ExperimentalType::kBool ? "true or false" : range_words(k);
        info.doc = std::string(k.meta.doc);
        info.tier = OptionTier::kExperimental;
        info.since = std::string(k.meta.since);
        out.push_back(std::move(info));
    }
    return out;
}

} // namespace hven::detail

namespace hven {

using detail::ExperimentalOptionsAccess;

ExperimentalOptions &ExperimentalOptions::set_checked(std::uint32_t id, ExperimentalType t,
                                                      ExperimentalValue v) {
    const detail::Key &k = detail::resolve_typed(id, t);
    detail::check_range(k, v);
    const auto it = std::lower_bound(entries_.begin(), entries_.end(), id,
                                     [](const Entry &e, std::uint32_t x) { return e.id < x; });
    if (it != entries_.end() && it->id == id)
        it->value = std::move(v);
    else
        entries_.insert(it, Entry{id, std::move(v)});
    return *this;
}

ExperimentalValue ExperimentalOptions::get_checked(std::uint32_t id, ExperimentalType t) const {
    const detail::Key &k = detail::resolve_typed(id, t);
    for (const Entry &e : entries_)
        if (e.id == id)
            return e.value;
    return detail::default_of(k);
}

bool ExperimentalOptions::is_set_checked(std::uint32_t id, ExperimentalType t) const {
    detail::resolve_typed(id, t);
    return std::any_of(entries_.begin(), entries_.end(),
                       [id](const Entry &e) { return e.id == id; });
}

void ExperimentalOptions::reset_checked(std::uint32_t id, ExperimentalType t) {
    detail::resolve_typed(id, t);
    std::erase_if(entries_, [id](const Entry &e) { return e.id == id; });
}

ExperimentalOptions &ExperimentalOptions::set(std::string_view name, std::string_view value) {
    const detail::Key &k = detail::resolve_name(name);
    return set_checked(k.identity.id, k.identity.type, detail::parse(k, value));
}

ExperimentalOptions &ExperimentalOptions::set(std::string_view name,
                                              const ExperimentalValue &value) {
    const detail::Key &k = detail::resolve_name(name);
    return set_checked(k.identity.id, k.identity.type, detail::convert(k, value));
}

std::string ExperimentalOptions::get(std::string_view name) const {
    const detail::Key &k = detail::resolve_name(name);
    return detail::spell(get_checked(k.identity.id, k.identity.type));
}

bool ExperimentalOptions::is_set(std::string_view name) const {
    const detail::Key &k = detail::resolve_name(name);
    return is_set_checked(k.identity.id, k.identity.type);
}

void ExperimentalOptions::reset(std::string_view name) {
    const detail::Key &k = detail::resolve_name(name);
    reset_checked(k.identity.id, k.identity.type);
}

std::vector<std::pair<std::string, std::string>> ExperimentalOptions::entries() const {
    std::vector<std::pair<std::string, std::string>> out;
    out.reserve(entries_.size());
    for (const Entry &e : entries_) {
        const detail::Key *k = detail::find_live(e.id);
        // A stored entry was live when set; a container is never shared across libraries.
        const std::string name =
            k != nullptr ? std::string(k->identity.name) : fmt::format("<id {}>", e.id);
        out.emplace_back(name, detail::spell(e.value));
    }
    return out;
}

ExperimentalKeyState experimental_key_state(std::string_view name) noexcept {
    if (detail::find_live(name) != nullptr)
        return ExperimentalKeyState::kLive;
    if (detail::find_tombstone(name) != nullptr)
        return ExperimentalKeyState::kRemoved;
    return ExperimentalKeyState::kUnknown;
}

const std::vector<RemovedExperimentalOption> &removed_experimental_options() {
    static const std::vector<RemovedExperimentalOption> rows = [] {
        std::vector<RemovedExperimentalOption> out;
        for (std::size_t t = 1; t <= detail::kTombstoneCount; ++t) {
            const detail::Tombstone &s = detail::kTombstoneRows[t];
            out.push_back(RemovedExperimentalOption{s.id, std::string(s.tag), std::string(s.name),
                                                    std::string(detail::kind_word(s.kind)),
                                                    std::string(s.removed_in),
                                                    std::string(s.replacement)});
        }
        return out;
    }();
    return rows;
}

const std::vector<RemovedExperimentalOption> &removed_experimental_counters() {
    static const std::vector<RemovedExperimentalOption> rows = [] {
        std::vector<RemovedExperimentalOption> out;
        for (std::size_t t = 1; t <= detail::kExperimentalCounterTombstoneCount; ++t) {
            const detail::ExperimentalCounterTombstone &s =
                detail::kExperimentalCounterTombstones[t];
            out.push_back(RemovedExperimentalOption{s.id, std::string(s.tag), std::string(s.name),
                                                    std::string(detail::kind_word(s.kind)),
                                                    std::string(s.removed_in),
                                                    std::string(s.replacement)});
        }
        std::sort(out.begin(), out.end(), [](const auto &a, const auto &b) { return a.id < b.id; });
        return out;
    }();
    return rows;
}

} // namespace hven
