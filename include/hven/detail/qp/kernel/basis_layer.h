// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <array>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <hven/detail/qp/kernel/basis_factor.h>

/// @file
/// @brief The basis layer of the classical active-set QP kernel: the partition of the labels into
/// basic, superbasic, temporary and nonbasic, its guarded transitions, the reaction to every
/// outcome of a column exchange, and repair.
///
/// The problem is in slack form: A x - s = 0, one label per structural x_j (0 <= j < n) and one per
/// slack s_i (n + i). A nonbasic slack is a working row. The layer owns the partition and the
/// factors (BasisFactor) and keeps them together: the labels change exactly when factors of the new
/// basis exist. It never moves x: a repair relabels columns at their current values.
///
/// It decides nothing about steps, shifts or phases. What it needs of the iterate is passed with
/// every call that can factorize (KernelPoint), and its tests read only the basics it computes from
/// that, never the stored ones. The two phases of the kernel use it (feasibility_kernel.h).

namespace hven::detail::basis {

/// kTemporary: a superbasic label frozen at its value.
enum class LabelState : std::uint8_t { kNonbasic, kBasic, kSuperbasic, kTemporary };

/// Bounds by label (n + m entries): the kernel's box for structurals, the row sides for slacks.
/// lower <= upper; equal means fixed, and then finite. The storage must outlive its use here.
struct LabelBox {
    std::span<const double> lower;
    std::span<const double> upper;
};

/// What the recomputation after a factorization reads. A nonbasic slack has its target (the working
/// row's active side plus its shift); every other slack is the activity of its row at x.
struct KernelPoint {
    std::span<const double> x;            ///< n stored structurals
    std::span<const double> slack_target; ///< m entries, read for nonbasic slacks only
    std::span<const double> cost;         ///< n + m entries by label
};

enum class NonbasicSide : std::uint8_t { kLower, kUpper };

/// Labels inherited from another solve (or from a crash), with the values that go with them.
/// Everything is changed in place.
struct StartLabels {
    std::span<LabelState> state;    ///< n + m entries
    std::span<NonbasicSide> side;   ///< n + m entries, read and set where the state is kNonbasic
    std::span<double> x;            ///< n structurals
    std::span<double> slack_target; ///< m entries, meaningful for nonbasic slacks
};
struct SeedChanges {
    Index relabelled = 0; ///< labels whose state the box did not allow
    Index moved = 0;      ///< nonbasic labels moved from an infinite to a finite side
};
/// Fits inherited labels to the box of a new solve; BasisLayer::start takes only labels that fit.
///   - A fixed structural becomes nonbasic. So does the superbasic or temporary slack of an
///     equality row; a basic one stays basic. Every other temporary becomes superbasic.
///   - A nonbasic label without a finite side becomes superbasic. A structural keeps its value, or
///     takes 0 if that is not finite; the value of a superbasic slack is its row's activity.
///   - A nonbasic label at an infinite side moves to its finite side.
///   - Every nonbasic structural gets the value of its side, and a slack that became nonbasic or
///     moved gets it as its target; other targets are left alone.
/// @throws std::invalid_argument on inconsistent sizes, or a box that is crossed, NaN, or fixed at
/// an infinite value.
SeedChanges fit_start_labels(const LabelBox &box, const StartLabels &labels);

/// Where the labels a solve starts from come from.
enum class SeedOrigin : std::uint8_t {
    kEarlierSolve, ///< a warm start: the labels an earlier solve of the same shape ended with
    kNew,          ///< a cold or seeded start: a crash chose them. There is no re-basis
};

/// A re-basis may lower the estimate of the smallest singular value to this fraction of its value
/// for the basis it replaces (BasisLayer::start).
inline constexpr double kRebasisKeepFraction = 0.1;

/// The largest number of superbasics a repair may leave.
inline constexpr Index kNoSuperbasicLimit = std::numeric_limits<Index>::max();

struct Exchange {
    Index leaving;  ///< basic; becomes nonbasic, so it needs a finite side (and the point a target)
    Index entering; ///< nonbasic or superbasic, not fixed, not barred
    /// The caller's pivot test failed, or passed only in its absolute form: an update the library
    /// accepts is then checked by a rank-revealing factorization of the new basis.
    bool low_pivot = false;
    /// The step that led to the exchange moved the entering variable: whenever the exchange is not
    /// made, a nonbasic entering label becomes superbasic at its value.
    bool moved = false;
};

/// One column a repair replaced. label is -1 where the starting basis was short of a column.
struct Repaired {
    Index label;
    Index row;
    /// The slack before: nonbasic (its row leaves the working set), superbasic or temporary.
    LabelState slack_before;
    bool operator==(const Repaired &) const = default;
};

enum class LayerEvent : std::uint8_t {
    kDone,     ///< the call did what it was asked; the factors are usable
    kRepaired, ///< a repair changed the basis: derived vectors and any pending decision are void
    kStatus,   ///< the solve ends with `reason`
};

struct LayerOutcome {
    LayerEvent event = LayerEvent::kDone;
    BasisReason reason = BasisReason::kNone;
    bool committed = false;  ///< exchange: the labels are those of the new basis
    bool abandoned = false;  ///< exchange: the old basis was repaired instead
    bool relabelled = false; ///< exchange: not made, and the entering label became superbasic
    bool rebased = false;    ///< the starting basis was chosen anew from the basics and superbasics
    bool refactorized = false; ///< the standing factors were made in this call
    std::vector<Repaired> repaired;
    /// Nonempty iff a position changed its label: position k now holds what position
    /// from_position[k] held before the call, -1 for a label that was not basic.
    std::vector<Index> from_position;
};

struct LayerCounters {
    Index repair_events = 0; ///< events that replaced a column
    Index repair_readings = 0;
    Index repair_factorizations = 0;
    Index repair_all_slack = 0;
    Index repair_ladder_exhausted_then_accepted = 0;
    Index repair_reentry = 0;    ///< entries of a label a repair had removed
    Index repair_recurrence = 0; ///< labels barred, one that is barred again included
    Index repair_slack_from_s = 0;
    Index exchange_abandoned = 0;
    Index abandoned_to_superbasic = 0; ///< entering labels relabelled, statuses included
    Index depblk_classical_ok = 0;     ///< low-pivot exchanges the library accepted
    Index depblk_classical_ok_repaired = 0;
    Index seed_completed = 0;   ///< columns a short starting basis was given
    Index rebases = 0;          ///< starting bases chosen anew
    Index rebases_rejected = 0; ///< choices tried and given up
};

class BasisLayer {
  public:
    explicit BasisLayer(const BasisOptions &options = {});
    ~BasisLayer();
    BasisLayer(BasisLayer &&) noexcept;
    BasisLayer &operator=(BasisLayer &&) noexcept;
    BasisLayer(const BasisLayer &) = delete;
    BasisLayer &operator=(const BasisLayer &) = delete;

    /// Makes this a new layer, as the constructor does, and keeps the storage of the LU objects
    /// (BasisFactor::restart). Labels, factors, counters and the condition record are gone.
    /// @throws std::invalid_argument as the constructor does; then nothing has changed.
    void restart(const BasisOptions &options);

    /// Starts a solve from labels that fit the box (fit_start_labels), at most m of them basic. A
    /// short basis is completed with slacks of the rows a rank-revealing factorization leaves
    /// uncovered. Then the basis is factorized. If the labels are those of an earlier solve and the
    /// factors look more than ten times as ill-conditioned as condition_record() (never, if there
    /// is none), the basic set is chosen anew, once, from the basics and superbasics: a re-basis.
    ///
    /// A re-basis is given up if the new basis is not accepted as it is (no repair is started on
    /// it), or if its sigma_ind() is below kRebasisKeepFraction times that of the basis it is to
    /// replace. Labels, estimates and factors are then again those of the old basis, which costs
    /// one more factorization. The rule compares estimates, which can be far too large: it does
    /// not say that a basis is well conditioned, and re-bases at consecutive starts may each lower
    /// the estimate by that fraction. A choice that falls short of a full basis is completed with
    /// slacks, each of which can leave one superbasic more; if that would exceed
    /// `superbasic_limit`, the re-basis is given up before the new basis is factorized. The limit
    /// is a status only after a repair.
    ///
    /// A status while a short basis is being completed leaves the slack basis.
    /// point.slack_target must hold the targets of all rows that can be nonbasic afterwards.
    /// @throws std::invalid_argument on inconsistent sizes, a box fit_start_labels rejects, a label
    /// that does not fit, or more than m basic labels.
    LayerOutcome start(const MatrixView &a, const LabelBox &box, std::span<const LabelState> seed,
                       const KernelPoint &point, Index superbasic_limit = kNoSuperbasicLimit,
                       SeedOrigin origin = SeedOrigin::kEarlierSolve);

    /// Moves of one label that leave the basis alone. False (a defect; Debug asserts): the guard
    /// failed and nothing changed.
    ///   to_superbasic: from nonbasic or temporary, not fixed.
    ///   to_nonbasic: from superbasic, with a finite side.
    ///   to_temporary: from superbasic.
    [[nodiscard]] bool to_superbasic(Index label);
    [[nodiscard]] bool to_nonbasic(Index label);
    [[nodiscard]] bool to_temporary(Index label);

    /// Exchanges one basic label. Refused as a contract violation, with basis and factors as they
    /// were, unless the factors are usable, no refactorization is due and the conditions stated at
    /// Exchange hold.
    ///   committed and kDone: the exchange stands.
    ///   committed and kRepaired: it stands, then the new basis was repaired.
    ///   abandoned (with kRepaired): the old basis had to be refactorized or read first, and that
    ///     ended in a repair; the exchange was not made.
    ///   kStatus: the solve ends; `committed` still says which basis the labels are. If it is the
    ///     old one, what was known about its rank still holds, with or without factors.
    LayerOutcome exchange(const Exchange &e, const KernelPoint &point,
                          Index superbasic_limit = kNoSuperbasicLimit);

    /// Factorizes the current basis if a trigger is due: update count, fill, an unstable update,
    /// or factors that are gone. kDone without a factorization otherwise.
    LayerOutcome maintain(const KernelPoint &point, Index superbasic_limit = kNoSuperbasicLimit);
    /// Reads the rank of the current basis: one rank-revealing factorization unless this basis
    /// matrix has had one, then an ordinary one unless the factors are fresh. For a caller whose
    /// indicated conditioning is not usable.
    LayerOutcome read_rank(const KernelPoint &point, Index superbasic_limit = kNoSuperbasicLimit);
    /// Factorizes the current basis at a ladder entry (BasisFactor::factorize).
    LayerOutcome refactorize(const KernelPoint &point, int entry = 1,
                             Index superbasic_limit = kNoSuperbasicLimit);
    /// BasisFactor::remake.
    LayerOutcome remake(int entry, const KernelPoint &point,
                        Index superbasic_limit = kNoSuperbasicLimit);

    /// Checked solves (BasisFactor::solve, solve_transpose). The solution is valid on kDone only.
    LayerOutcome solve(const KernelPoint &point, std::span<const double> b, std::span<double> x,
                       Index superbasic_limit = kNoSuperbasicLimit);
    LayerOutcome solve_transpose(const KernelPoint &point, std::span<const double> c,
                                 std::span<double> y, Index superbasic_limit = kNoSuperbasicLimit);

    /// BasisFactor::credit.
    void credit(Index solves);

    /// One certified reading of the current basis, for a caller that needs its bound now; no more
    /// than certified_bound() may already hold. kDone says nothing about a bound: ask
    /// factor().certified_bound(). kRepaired: the reading proved the basis nearly singular.
    /// Refused as a contract violation without usable factors.
    LayerOutcome certify(const KernelPoint &point, Index superbasic_limit = kNoSuperbasicLimit);

    /// A certified reading proved the basis near-singular: it is repaired, never accepted.
    LayerOutcome repair_refuted(const KernelPoint &point,
                                Index superbasic_limit = kNoSuperbasicLimit);

    /// A label that repairs have removed twice is barred: it may not enter the basis again, unless
    /// lift_bars() allows it.
    [[nodiscard]] bool entry_allowed(Index label) const;
    /// Every barred label may enter again. The next removal bars it as the second one did.
    void lift_bars();
    /// The removals of this solve that count toward the bar: lift_bars() takes one off.
    [[nodiscard]] int repair_removals(Index label) const;
    /// The status of a caller that could proceed only by bringing a barred label into the basis:
    /// end_solve(BasisReason::kRepairBarred).
    LayerOutcome end_barred();
    /// The status of a caller that has to end the solve for a reason of this list it found itself,
    /// such as a step that overflows (kNonfiniteSolve). Counted under the reason's name like the
    /// layer's own, so only for what no call here has returned as a status already. Labels and
    /// factors stay as they are.
    /// @throws std::invalid_argument for kNone.
    LayerOutcome end_solve(BasisReason reason);

    [[nodiscard]] LabelState state(Index label) const;
    /// Of every label, as they stand now.
    [[nodiscard]] std::span<const LabelState> states() const;
    [[nodiscard]] std::span<const Index> labels() const; ///< position -> basic label
    [[nodiscard]] Index superbasics() const;             ///< temporaries not counted
    /// certified_bound() there is what is proved about the current basis, and by what; whether the
    /// basis may be called certified is evidence(), which a factorization that calls the basis
    /// singular turns to kRefuted though a bound found before it stays defined. A proof and a
    /// verdict take its sigma_lo, and there is none without it. sigma_ind() is an estimate: it may
    /// stand in where only the choice of a label, or that a multiplier's sign is left open, rests
    /// on the error bound of a computed multiplier.
    [[nodiscard]] const BasisFactor &factor() const;
    [[nodiscard]] const LayerCounters &counters() const;
    /// The condition reading (BasisFactor::factor_condition) that the next start compares its own
    /// with. It is recorded when a repair or a re-basis has ended, given up or not, and at a start
    /// that finds none on record; it lives on from solve to solve and drops by a tenth at every
    /// start from an earlier solve's labels that asks for no re-basis. None where the reading to
    /// record is not finite or the basis has no pivoted structural: that is not a small reading,
    /// and at a start it asks for nothing.
    [[nodiscard]] std::optional<double> condition_record() const;

    /// Checks the partition against the factorization's labels, the box and the removal record; the
    /// first violation found, empty if there is none. Debug builds assert it after every call.
    [[nodiscard]] std::string violation() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hven::detail::basis
