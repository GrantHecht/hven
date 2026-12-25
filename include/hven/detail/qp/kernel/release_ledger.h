// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// release_ledger.h -- why a phase of the QP kernel does not go round in a circle. Internal.
//
// A release of a label that is read writes a line: the place (the working sides, the held labels,
// whatever else the phase says), the label, and the value that the phase lowers. The same line is
// not used again unless the value is lower now. Not every release is read. Where a real step was
// made and the value is lower than at the last milestone, this release is the next one, and
// kFreeReleases after it are not read. Otherwise all are read until one is, and after a refusal all
// of them to the end. A step that the expanding tolerance alone can have made is not a real one:
// such steps lower the value a little, a reset lifts it again, and milestones of that kind could
// follow each other for long. A circle never gets below a milestone twice, so from some release on
// it is read; it releases a label in every lap, because nothing else takes a label off its side,
// and then finds its line. So the releases of a solve are bounded in number, whatever the order of
// the choices and whatever happens between them.
//
// To count from the last fall instead would not do: a reset can lift the value and a step lower it
// again, and the count would begin anew in every lap.
//
// It is meant for true degenerate cycles, in which every step has the length 0. The circles seen in
// recorded problems are of another kind, and taking a turned release back ends them alone
// (optimality_phase.h).
//
// One time in its life a line lets the same release pass although the value is not lower: if a
// reset has moved x since it was written. The numbers are new then, and the same step can end
// otherwise. The recorded value stays as it is then: with a higher one in its place the line
// could be used up, renewed and used up again without an end. A line that is written anew at a
// lower value has a new repeat. So the bound of the releases doubles.
//
// THE CLAIM needs one thing of the caller: that the value is lower whenever `lower` says so.
//   - Within a stretch the value never rises, and every step that is counted lowers it.
//   - Across stretches the ends of the enclosures are compared, so they have to enclose.
// A tie, an overlap and an end that is not known (infinite) are not lower.
//
// The feasibility phase keeps a ledger of its own. Its value is the sum of the violations. It
// counts no step, because none of its descents is certified, so that there the values alone decide.
//
// The place is known by a key of 128 bits. Two places with the same key are taken for one: a label
// may then be passed over that was never released here. It can cost an answer and gives no wrong
// one, because the ledger says nothing about the point.

#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

#include <hven/detail/qp/kernel/descent_certificate.h>

namespace hven::detail::kernel {

/// The key of a set of pairs (label, role), in whatever order they are added. Empty: 0.
class PlaceKey {
  public:
    enum class Role : std::uint8_t { kAtLower, kAtUpper, kHeld, kFree, kCount };
    /// With kCount the first argument is a number of the caller's and no label.
    void add(std::int64_t label, Role role) {
        // A sum does not depend on the order. The halves add up different functions of the pair.
        const std::uint64_t pair =
            static_cast<std::uint64_t>(label) * 8U + static_cast<std::uint64_t>(role) + 1U;
        low_ += mix(pair + 0x9e3779b97f4a7c15U);
        high_ += mix(pair ^ 0xd1b54a32d192ed03U);
    }
    [[nodiscard]] bool operator==(const PlaceKey &) const = default;
    /// The slot is taken from this half.
    [[nodiscard]] std::uint64_t low() const { return low_; }

  private:
    // The finalizer of the generator SplitMix64 (Steele, Lea and Flood 2014, "Fast splittable
    // pseudorandom number generators"): a bijection in which every bit of the input reaches every
    // bit of the result.
    static constexpr std::uint64_t mix(std::uint64_t v) {
        v = (v ^ (v >> 30)) * 0xbf58476d1ce4e5b9U;
        v = (v ^ (v >> 27)) * 0x94d049bb133111ebU;
        return v ^ (v >> 31);
    }

    std::uint64_t low_ = 0;
    std::uint64_t high_ = 0;
};

/// For the report alone. No rule reads it.
struct LedgerCounters {
    std::int64_t lines_max = 0;            ///< the most lines at one time
    std::int64_t comparisons = 0;          ///< of a whole key
    std::int64_t other_places = 0;         ///< of these, those with the key of another place
    std::int64_t stretches = 0;            ///< begun
    std::int64_t steps = 0;                ///< counted, in all of them
    std::int64_t repeats = 0;              ///< releases that a line has let pass once more
    std::int64_t refused_after_return = 0; ///< refusals by a line not used since note_return(). A
                                           ///< release that was not read leaves no trace on it
    std::int64_t unpaid = 0; ///< releases written that the line refuses. The bound does not
                             ///< know them: 0, unless the caller has not asked
    std::int64_t milestones = 0;
    std::int64_t switched_on = 0; ///< how often all releases were read from some one on
    std::int64_t on_at = 0;       ///< the number of the first such release, from 1; 0: never
    std::int64_t unread = 0;      ///< releases that were not read
};

class ReleaseLedger {
  public:
    using Index = std::int64_t;

    /// 64 bytes a line and a table at most half full: 134 MB, and half as much again while it is
    /// doubled for the last time. Each phase has a ledger of its own: 268 MB for both at worst.
    static constexpr std::size_t kMostLines = std::size_t{1} << 20;

    /// After a milestone so many releases are not read. Not derived; the longest run of steps of
    /// length 0 in 6652 recorded QPs is 86. The releases of a solve are bounded for every number:
    /// it decides how late a circle is seen, and how often the place and the value are formed.
    static constexpr std::int64_t kFreeReleases = 100;

    explicit ReleaseLedger(std::size_t most_lines = kMostLines,
                           std::int64_t free_releases = kFreeReleases)
        : most_(most_lines), free_releases_(free_releases) {}

    // Stretches, steps and resets are counted whether or not the next release is read: a line or a
    // milestone from before must not seem lower after a reset.

    /// The value can be higher from here on, or is not compared: a step that raised the objective,
    /// a reset, a repair, the start of the phase.
    void begin_stretch() {
        ++stretch_;
        ++counters_.stretches;
        steps_ = 0;
    }
    /// A step whose descent is certified.
    void count_step() {
        steps_ += steps_ < kMostCounted ? 1 : 0;
        ++counters_.steps;
    }
    /// A reset of either phase that has moved x: at least one stored entry differs from what it was
    /// before. One that moves nothing gives no new numbers, and so no repeat.
    void count_reset() { resets_ += resets_ < kMostCounted ? 1 : 0; }
    /// A step that is not due to an expanding tolerance alone. It may stay uncounted.
    void note_real_step() { real_ = true; }
    /// The phase of this ledger begins once more after `iteration`. For the report alone.
    void note_return(Index iteration) { returned_ = iteration; }

    /// Whether the next release is read: look(), knows(), refuses(), write(). Otherwise pass().
    [[nodiscard]] bool reads() const { return free_ == 0; }
    /// The value at the next release, before any label is asked about.
    void look(const cert::ObjectiveRange &value);
    /// A label is released and not read.
    void pass() {
        --free_;
        ++released_;
        ++counters_.unread;
    }
    /// The phase lowers another function from here on. Its values are not compared with those
    /// before; the lines need nothing, if the change belongs to the place.
    void drop_milestone() {
        milestone_ = {};
        free_ = 0;
    }

    /// Whether any label was released here. If not, no label needs to be asked about.
    [[nodiscard]] bool knows(const PlaceKey &place) { return find(place, -1) != nullptr; }
    /// Whether the label was released here in an earlier iteration at a value that was not higher,
    /// as far as is known, and the line has no repeat to give. Never if the ledger is full.
    /// After a refusal there is no milestone any more: each circle that a real step leaves would
    /// cost the free releases again.
    [[nodiscard]] bool refuses(const PlaceKey &place, Index label,
                               const cert::ObjectiveRange &value, Index iteration);
    /// The label is released. A line that was written or used in the same iteration stands as it
    /// is; one whose value is not higher than the present one keeps it, and its repeat is used up.
    /// False: the ledger is full and nothing was written; the measure ends here for this solve.
    [[nodiscard]] bool write(const PlaceKey &place, Index label, const cert::ObjectiveRange &value,
                             Index iteration);

    /// Forgets every line, and the next release is read. The milestone stays. The claim holds for a
    /// solve that does so a bounded number of times.
    void clear();

    /// Gives `keeper` the storage of the table and gets the one that it has, unless that of this
    /// one is larger than 256 kB. Both are without a line afterwards. Before the first and after
    /// the last release of a solve, so that the next solve need not ask for it again.
    void exchange_storage(ReleaseLedger &keeper) noexcept;

    [[nodiscard]] bool full() const { return lines_ == most_; }
    [[nodiscard]] std::size_t lines() const { return lines_; }
    [[nodiscard]] const LedgerCounters &counters() const { return counters_; }

  private:
    // Both counts stop at their largest value. Then nothing is larger any more, and the line
    // refuses.
    static constexpr std::uint32_t kUsed = std::numeric_limits<std::uint32_t>::max();
    static constexpr std::uint32_t kMostCounted = kUsed - 1;
    struct Line {
        PlaceKey place;
        Index label = -1; // -1: an empty slot
        double lo = 0.0;
        double hi = 0.0;
        Index stretch = 0;
        Index iteration = 0;
        std::uint32_t steps = 0;
        std::uint32_t resets = 0; // before it was written; kUsed: its repeat is used up
    };
    static_assert(sizeof(Line) == 64);

    // The lines of one place follow each other, with others between them, up to the first empty
    // slot. With label -1: the first of them.
    [[nodiscard]] Line *find(const PlaceKey &place, Index label);
    [[nodiscard]] bool lower(const cert::ObjectiveRange &value, const Line &line) const {
        return (line.stretch == stretch_ && line.steps < steps_) || value.hi < line.lo;
    }
    [[nodiscard]] std::size_t slot_of(const PlaceKey &place) const {
        return static_cast<std::size_t>(place.low()) & (table_.size() - 1);
    }
    // By the value and the steps the next release can be a milestone.
    [[nodiscard]] bool passes_the_milestone(const cert::ObjectiveRange &value) const {
        return !refused_ && (milestone_.label < 0 || (real_ && lower(value, milestone_)));
    }
    void take_milestone(Index label, const cert::ObjectiveRange &value);
    void grow();

    static constexpr std::size_t kMostKept = 4096; // lines

    std::vector<Line> table_; // empty, or a power of two
    std::size_t lines_ = 0;
    std::size_t most_;
    Index stretch_ = 0;        // lines of an earlier one are compared by their ends alone
    std::uint32_t steps_ = 0;  // counted ones, in this stretch
    std::uint32_t resets_ = 0; // that have moved x
    Index returned_ = -1;

    Line milestone_; // label -1: none. Without a place
    std::int64_t free_releases_;
    std::int64_t free_ = 0; // releases that are not read any more
    Index released_ = 0;    // in all
    bool real_ = false;     // a real step since the milestone
    bool refused_ = false;  // never cleared
    bool on_ = false;       // the last value that was looked at was that of no milestone
    LedgerCounters counters_;
};

/// Counts the releases in a row of one label whose directions led uphill off its side. For the
/// report alone: nothing acts on it.
class TurnedRun {
  public:
    void released(std::int64_t l) { before_ = l == std::exchange(label_, -1) ? run_ : 0; }
    /// The last released label is one of them. The length of the run with it.
    std::int64_t turned(std::int64_t l) {
        label_ = l;
        return run_ = before_ + 1;
    }

  private:
    std::int64_t label_ = -1; // of the last release, if it was turned
    std::int64_t run_ = 0;    // read only then
    std::int64_t before_ = 0; // the last release
};

} // namespace hven::detail::kernel
