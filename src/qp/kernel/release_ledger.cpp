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

} // namespace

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

// The ledger can refuse every label, and then none is written. So it is found here that it is on.
void ReleaseLedger::look(const cert::ObjectiveRange &value) {
    const bool on = full() || !passes_the_milestone(value);
    if (on && !on_) {
        ++counters_.switched_on;
        counters_.on_at = counters_.on_at == 0 ? released_ + 1 : counters_.on_at;
    }
    on_ = on;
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
    refused_ = true;
    counters_.refused_after_return += line->iteration <= returned_ ? 1 : 0;
    return true;
}

bool ReleaseLedger::write(const PlaceKey &place, Index label, const cert::ObjectiveRange &value,
                          Index iteration) {
    ++released_;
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
        take_milestone(label, value);
        return true;
    }
    *line = {place, label, value.lo, value.hi, stretch_, iteration, steps_, resets_};
    take_milestone(label, value);
    return true;
}

void ReleaseLedger::take_milestone(Index label, const cert::ObjectiveRange &value) {
    if (!passes_the_milestone(value)) {
        return;
    }
    milestone_ = {{}, label, value.lo, value.hi, stretch_, 0, steps_, 0};
    ++counters_.milestones;
    free_ = free_releases_;
    real_ = false;
}

void ReleaseLedger::clear() {
    std::fill(table_.begin(), table_.end(), Line{});
    lines_ = 0;
    free_ = 0;
}

void ReleaseLedger::exchange_storage(ReleaseLedger &keeper) noexcept {
    for (ReleaseLedger *l : {this, &keeper}) {
        if (l->table_.capacity() > kMostKept) {
            std::vector<Line>().swap(l->table_);
        }
        l->table_.clear();
        l->lines_ = 0;
    }
    table_.swap(keeper.table_);
}

void ReleaseLedger::grow() {
    if (table_.empty()) {
        table_.assign(kFirstTable, Line{});
        return;
    }
    std::vector<Line> old(2 * table_.size());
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
