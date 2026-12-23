// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// release_ledger.cpp -- detail/qp/kernel/release_ledger.h. Compiled under the target's ordinary
// flags: it compares numbers and forms none.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include <hven/detail/qp/kernel/release_ledger.h>

#include "build_mode.h"

namespace hven::detail::kernel {

namespace {

constexpr std::size_t kFirstTable = 64;

// The finalizer of the generator SplitMix64 (Steele, Lea and Flood 2014, "Fast splittable
// pseudorandom number generators"): a bijection in which every bit of the input reaches every bit
// of the result.
constexpr std::uint64_t mix(std::uint64_t v) {
    v = (v ^ (v >> 30)) * 0xbf58476d1ce4e5b9U;
    v = (v ^ (v >> 27)) * 0x94d049bb133111ebU;
    return v ^ (v >> 31);
}

} // namespace

// A sum does not depend on the order. The two halves add up different functions of the pair.
void PlaceKey::add(std::int64_t label, Role role) {
    const std::uint64_t pair =
        static_cast<std::uint64_t>(label) * 8U + static_cast<std::uint64_t>(role) + 1U;
    low_ += mix(pair + 0x9e3779b97f4a7c15U);
    high_ += mix(pair ^ 0xd1b54a32d192ed03U);
}

ReleaseLedger::Line *ReleaseLedger::find(const PlaceKey &place, Index label) {
    if (table_.empty()) {
        return nullptr;
    }
    for (std::size_t s = slot_of(place); table_[s].label >= 0; s = (s + 1) & (table_.size() - 1)) {
        ++counters_.comparisons;
        if (!(table_[s].place == place)) {
            ++counters_.other_places;
        } else if (label < 0 || table_[s].label == label) {
            return &table_[s];
        }
    }
    return nullptr;
}

bool ReleaseLedger::refuses(const PlaceKey &place, Index label, const cert::ObjectiveRange &value,
                            Index iteration) {
    if (full()) {
        return false;
    }
    const Line *line = find(place, label);
    if (line == nullptr || line->iteration == iteration) {
        return false;
    }
    if (lower(value, *line) || line->resets < resets_) {
        return false;
    }
    counters_.refused_after_return += line->iteration <= returned_ ? 1 : 0;
    return true;
}

bool ReleaseLedger::write(const PlaceKey &place, Index label, const cert::ObjectiveRange &value,
                          Index iteration) {
    if (full()) {
        return false;
    }
    Line *line = find(place, label);
    if (line == nullptr) {
        if (2 * (lines_ + 1) > table_.size()) {
            grow();
        }
        std::size_t s = slot_of(place);
        while (table_[s].label >= 0) {
            s = (s + 1) & (table_.size() - 1);
        }
        line = &table_[s];
        ++lines_;
        counters_.lines_max = std::max(counters_.lines_max, static_cast<Index>(lines_));
    } else if (line->iteration == iteration) {
        return true;
    } else if (!lower(value, *line)) {
        if (line->resets < resets_) {
            line->resets = kUsed;
            ++counters_.repeats;
        } else {
            ++counters_.unpaid;
        }
        line->iteration = iteration;
        return true;
    }
    *line = {place, label, value.lo, value.hi, counters_.stretches, iteration, steps_, resets_};
    return true;
}

void ReleaseLedger::clear() {
    std::fill(table_.begin(), table_.end(), Line{});
    lines_ = 0;
}

void ReleaseLedger::grow() {
    std::vector<Line> old(table_.empty() ? kFirstTable : 2 * table_.size());
    old.swap(table_);
    for (const Line &line : old) {
        if (line.label >= 0) {
            std::size_t s = slot_of(line.place);
            while (table_[s].label >= 0) {
                s = (s + 1) & (table_.size() - 1);
            }
            table_[s] = line;
        }
    }
}

} // namespace hven::detail::kernel
