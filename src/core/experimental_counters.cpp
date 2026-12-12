// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// ExperimentalCounters: id and name lookup against the counter registry, the written list and the
// folds. The registry and its consistency rules are in detail/core/experimental_counter_registry.h.

#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <fmt/format.h>

#include <hven/core/experimental_counters.h>
#include <hven/core/version.h>
#include <hven/detail/core/experimental_counter_registry.h>

namespace hven {
namespace {

using detail::ExperimentalCounterAccess;
using detail::ExperimentalCounterRow;
using detail::ExperimentalCounterTombstone;

std::string_view kind_word(detail::ExperimentalTombstoneKind k) {
    return k == detail::ExperimentalTombstoneKind::kGraduated ? "graduated" : "removed";
}

[[noreturn]] void throw_removed(const ExperimentalCounterTombstone &t) {
    throw std::invalid_argument(fmt::format("experimental counter '{}' was {} in {} ({})", t.name,
                                            kind_word(t.kind), t.removed_in, t.replacement));
}

const ExperimentalCounterTombstone *find_tombstone(std::uint32_t id) {
    for (std::size_t t = 1; t <= detail::kExperimentalCounterTombstoneCount; ++t)
        if (detail::kExperimentalCounterTombstones[t].id == id)
            return &detail::kExperimentalCounterTombstones[t];
    return nullptr;
}

const ExperimentalCounterRow &live_by_id(std::uint32_t id) {
    if (const ExperimentalCounterRow *r = detail::find_experimental_counter(id))
        return *r;
    if (const ExperimentalCounterTombstone *t = find_tombstone(id))
        throw_removed(*t);
    throw std::invalid_argument(
        fmt::format("experimental counter id {} is not known to hven {}; see the experimental tier "
                    "of docs/counters-reference.md",
                    id, ::hven::version()));
}

const ExperimentalCounterRow &live_by_name(std::string_view name) {
    for (std::size_t k = 1; k <= detail::kExperimentalCounterCount; ++k)
        if (detail::kExperimentalCounterRows[k].name == name)
            return detail::kExperimentalCounterRows[k];
    for (std::size_t t = 1; t <= detail::kExperimentalCounterTombstoneCount; ++t)
        if (detail::kExperimentalCounterTombstones[t].name == name)
            throw_removed(detail::kExperimentalCounterTombstones[t]);
    throw std::invalid_argument(
        fmt::format("experimental counter '{}' is not known to hven {}; see the experimental tier "
                    "of docs/counters-reference.md",
                    name, ::hven::version()));
}

} // namespace

Index ExperimentalCounters::get_checked(std::uint32_t id) const {
    return ExperimentalCounterAccess::slot(*this, live_by_id(id).slot);
}

bool ExperimentalCounters::written_checked(std::uint32_t id) const {
    return ExperimentalCounterAccess::is_written(*this, live_by_id(id).slot);
}

Index ExperimentalCounters::get(std::string_view name) const {
    return ExperimentalCounterAccess::slot(*this, live_by_name(name).slot);
}

bool ExperimentalCounters::written(std::string_view name) const {
    return ExperimentalCounterAccess::is_written(*this, live_by_name(name).slot);
}

std::vector<std::pair<std::string, Index>> ExperimentalCounters::written() const {
    std::vector<std::pair<std::string, Index>> out;
    for (std::size_t k = 1; k <= detail::kExperimentalCounterCount; ++k) {
        const ExperimentalCounterRow &r = detail::kExperimentalCounterRows[k];
        if (ExperimentalCounterAccess::is_written(*this, r.slot))
            out.emplace_back(std::string(r.name), ExperimentalCounterAccess::slot(*this, r.slot));
    }
    return out;
}

ExperimentalCounters &ExperimentalCounters::operator+=(const ExperimentalCounters &other) {
    for (std::size_t k = 0; k < kExperimentalCounterSlots; ++k)
        slots_[k] += other.slots_[k];
    for (std::size_t w = 0; w < written_bits_.size(); ++w)
        written_bits_[w] |= other.written_bits_[w];
    return *this;
}

} // namespace hven
