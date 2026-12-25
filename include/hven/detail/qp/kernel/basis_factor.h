// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

#include <hven/detail/qp/kernel/terminal_caps.h>

/// @file
/// @brief The basis factorization of the classical active-set QP kernel: a wrapper over the
/// vendored sparse LU (lusol::Factorization) that owns the position <-> label maps of the basis,
/// runs the published stability ladder, reads the rank evidence, checks every solve, and exports
/// the factors for a certified reading.
///
/// A basis B is m columns of [A  -I]. A LABEL names a column: j in [0, n) is structural column j
/// of A, n + i is the slack column -e_i. A POSITION is the index of a column in the selection the
/// working factorization was made from; every position-indexed vector is read through labels().
///
/// Two lusol objects are held: the working one (its factors serve every solve and update) and a
/// rank-revealing one (threshold rook pivoting, factors discarded). Before every factorization on
/// either, the selection is rebuilt SLACK-FIRST: slacks in increasing row order, then the
/// structurals in their current order. That order is what guarantees that a flagged column is
/// always structural.
///
/// Nothing here repairs a basis or knows the partition: an outcome kRepair names the columns to
/// remove, and the caller acts on it. Nothing in the shipped engines calls this module yet.
///
/// Everything computed here is an estimate or an indication, with one exception: certified_bound(),
/// a proved lower bound on the smallest singular value of the basis. The slack basis has one
/// without work. Any other basis gets one from a certified reading (read_bound), which costs a
/// solve for every structural basic column and is made only within a work limit; from then on the
/// bound can be followed over exchanges (follow_exchange) and carried over to new data
/// (carry_bound) at a few solves or none. Where none of this has been done, or has been refused,
/// the bound is undefined. There is no other reading for a small dense nucleus: a basis whose
/// reading does not fit the work limit stays without a bound, whatever its size.

namespace hven::detail::basis {

using Index = std::int64_t;

/// The constraint matrix A (m x n, compressed sparse columns), m >= 1: a problem without rows has
/// no basis, and its caller has no use for this module. The storage is the caller's and must
/// outlive its use here. Entries must be finite, with at most one for each row and column.
struct MatrixView {
    Index rows = 0;
    Index cols = 0;
    std::span<const Index> col_start;
    std::span<const Index> row_index;
    std::span<const double> values;
};

/// Why a solve must end (each has a counter of the same name in BasisCounters).
enum class BasisReason : std::uint8_t {
    kNone,
    kLuLadderExhausted,   ///< every entry of the ladder failed the stability test
    kLuNonfiniteFactors,  ///< every entry overflowed
    kNonfiniteSolve,      ///< a solve a decision needs overflowed on fresh factors
    kLuNonfiniteSpike,    ///< a non-finite spike reached the update (defence)
    kSolveResidual,       ///< a solve's residual test failed after refinement and a ladder pass
    kRowResidual,         ///< a working row's drift could not be corrected
    kTerminalResidual,    ///< the same, at an exit test
    kLuOutOfStorage,      ///< the storage cap was reached
    kLuInternalError,     ///< the LU library reported an unexpected condition
    kLuContractViolation, ///< a defect: the kernel misused the LU library or broke a rule of its
                          ///< own, or a repair was to exchange a column or row that it cannot
    kRepairNsCap,         ///< a repair left more superbasics than the caller's limit
    kRepairNoEvidence,    ///< a repair had no column to remove
    kRepairBarred,        ///< progress needs a column barred from the basis
};
/// The counter's name, e.g. "lu_ladder_exhausted"; "none" for kNone.
[[nodiscard]] std::string_view to_string(BasisReason reason);

/// What ended a solve or cost a basis a column.
struct BasisEndings {
    // One per BasisReason, in its order.
    Index lu_ladder_exhausted = 0;
    Index lu_nonfinite_factors = 0;
    Index nonfinite_solve = 0;
    Index lu_nonfinite_spike = 0;
    Index solve_residual = 0;
    Index row_residual = 0;
    Index terminal_residual = 0;
    Index lu_out_of_storage = 0;
    Index lu_internal_error = 0;
    Index lu_contract_violation = 0;
    Index repair_ns_cap = 0;
    Index repair_no_evidence = 0;
    Index repair_barred = 0;

    Index repair_ladder_exhausted = 0; ///< exhaustions that turned into a column removal
    Index repair_nonfinite_removed = 0;
    Index repair_fallback_working_jumin = 0;
};

struct BasisCounters : BasisEndings {
    Index unstable_repeat = 0; ///< kUnstable on the first update after a kUnstable refactorization
    Index lu_nonfinite_update = 0; ///< updates that overflowed
    Index br_nonfinite = 0;        ///< rank-revealing factorizations that overflowed
    Index br_latch_reused = 0;     ///< triggers answered by the latch record
    Index ladder_steps = 0;

    Index working_factorizations = 0;
    Index rank_factorizations = 0;
    /// Solves with the working factors (estimator and checks included), reading_solve() excepted.
    Index solves = 0;
    /// Solves that a caller did not make because it had their solutions: BasisFactor::credit().
    Index solves_saved = 0;
    Index refinements = 0;
    Index demand_refactorizations = 0; ///< refactorizations a solve on updated factors asked for
    Index reading_solves = 0;          ///< solves made for certified bounds only
    Index certified_readings = 0;      ///< readings that gave a bound
    Index readings_unresolved = 0;     ///< readings that proved nothing
    Index readings_refuted = 0;        ///< readings that proved the basis nearly singular
    Index readings_unaffordable = 0;   ///< readings the work limit did not allow
    Index bounds_followed = 0;         ///< bounds of an exchange's new basis, found before it
    Index bounds_lost = 0;             ///< exchanges for which that failed
    Index bounds_unaffordable = 0;     ///< exchanges for which the work limit did not allow it
    Index bounds_carried = 0;          ///< bounds carried over to new data
};

/// The rank evidence of the current basis matrix. kIndicated carries an estimate, never a bound;
/// sigma_ind == 0 means "no usable estimate". kCertified: certified_bound() is defined and no
/// factorization has called the basis singular.
enum class RankEvidence : std::uint8_t { kNone, kIndicated, kCertified, kRefuted };

enum class BoundSource : std::uint8_t {
    kNone,       ///< there is no bound
    kSlackBasis, ///< every basic column is a slack: B = -I
    kReading,    ///< a certified reading of this basis
    kExchange,   ///< from the bound of the basis before the last exchange
    kNewData,    ///< from the bound of the same labels with the data before the last reset
};
/// What is proved about the current basis matrix B. It belongs to the matrix, not to the factors:
/// it holds until the set of basic labels or the problem data change, whether or not factors stand,
/// and whatever the factorizations say. B is the matrix of the stored values. Ask defined() first:
/// without a bound the numbers are 0 and infinity, which bound nothing.
///
/// A defined bound is true, but it is not the label CERTIFIED. A consumer that needs the label must
/// ask BasisFactor::evidence(): after an update the LU library calls singular that is kRefuted
/// while the bound found before the update is still defined.
struct CertifiedBound {
    BoundSource source = BoundSource::kNone; ///< the last step that led to it
    /// The reading it goes back to: the value of certified_readings that reading had; 0 if it goes
    /// back to a slack basis.
    Index reading = 0;
    Index steps = 0;       ///< exchanges and changes of the data since then
    double sigma_lo = 0.0; ///< 0 < sigma_lo <= sigma_min(B); 0 without a bound
    /// >= ||B^-1||_F^2. A number of its own, never to be computed from sigma_lo: the slack basis
    /// has sigma_lo = 1 and phi_hi = m.
    double phi_hi = std::numeric_limits<double>::infinity();
    /// An estimate of ||B^-1||_F^2 (the Frobenius norm, not the spectral one) that proves nothing:
    /// phi_hi at the last reading attempted, successful or not, or the last change of the data (m
    /// at a slack basis), and from there followed over the exchanges without their error terms.
    /// What phi_hi exceeds it by is lost to those errors.
    double phi_estimate = std::numeric_limits<double>::infinity();
    [[nodiscard]] bool defined() const { return source != BoundSource::kNone; }
};

enum class BoundReading : std::uint8_t {
    kBound,      ///< certified_bound() is defined
    kRefuted,    ///< the smallest singular value is below BasisTolerances::refuted: read_refuted()
    kUnresolved, ///< neither could be proved
    kSkipped,    ///< not made: over the work limit, or already made with these factors
};

/// The input of a certified reading. Up to the order of rows and columns the basis is
/// [[B11, 0], [B21, -I]]: the nucleus B11 holds the structural columns in the rows no basic slack
/// covers, B21 the same columns in the other rows. Row j of B11^-1 is the solution of
/// B' y = e_{positions[j]}, restricted to `rows`.
struct Nucleus {
    std::vector<Index> rows;      ///< nucleus row -> row of the basis, increasing
    std::vector<Index> positions; ///< nucleus column -> position in the basis, increasing
    // B11 compressed by columns.
    std::vector<Index> start;
    std::vector<Index> row;
    std::vector<double> value;
    std::vector<double> coupling; ///< the entries of B21
    Index slacks = 0;             ///< the order of -I
};

/// A column to remove and the row whose slack replaces it.
struct Removal {
    Index label;
    Index row;
    bool operator==(const Removal &) const = default;
};

enum class BasisEvent : std::uint8_t {
    kAccepted, ///< the factors are usable
    kRepair,   ///< remove `removal`, insert the rows' slacks, factorize the new basis
    kStatus,   ///< the solve ends with `reason`
};

/// Why a repair is asked for.
enum class RepairCause : std::uint8_t {
    kNone,
    kSingular,         ///< the working factorization was singular (outside a repair)
    kFlagged,          ///< a rank-revealing factorization or a reading flagged the columns
    kLadderExhausted,  ///< no entry was stable: the smallest-diagonal column goes
    kNonfiniteRecheck, ///< the recomputation overflowed: the smallest-diagonal column goes
    kRefuted,          ///< a certified reading refuted the basis: the smallest-diagonal column goes
};

struct BasisOutcome {
    BasisEvent event = BasisEvent::kAccepted;
    BasisReason reason = BasisReason::kNone;
    RepairCause cause = RepairCause::kNone;
    std::vector<Removal> removal;
    /// Nonempty iff the call reordered the basis: position k now holds what position
    /// from_position[k] held before the call. The caller permutes its position-indexed vectors
    /// with it; vectors passed to and returned by the call itself are already in the new order.
    std::vector<Index> from_position;
};

/// The data of the recomputation that follows every fresh factorization. `rhs` (m entries, by
/// row) is the right-hand side -N x_N of B x_B = -N x_N, whose nonbasic values the caller
/// chooses; `cost` (n + m entries, by label) gives c_B. The computed x_B and pi are test
/// quantities: compared, then discarded.
struct Recomputation {
    std::span<const double> rhs;
    std::span<const double> cost;
};

/// Forms the recomputation's data when a factorization turns out to be needed. False: the data
/// overflow, which ends the solve as the overflow of a solve a decision needs. The data must stay
/// valid until the call that asked for them returns.
using RecomputationSource = std::function<bool(Recomputation &)>;

/// One rank-revealing answer, kept once per basis matrix. A trigger that fires while `set` reuses
/// it, so one basis matrix never costs two rank-revealing factorizations.
struct LatchRecord {
    enum class Outcome : std::uint8_t { kNothingFlagged, kInconclusive };
    bool set = false;
    Outcome outcome = Outcome::kNothingFlagged;
    Index jumin_label = -1; ///< the column of the smallest diagonal, -1 if none
    Index jumin_row = -1;   ///< its pivot row
    double theta = 0.0;     ///< the singularity tolerance used
};

struct BasisTolerances {
    double singularity = 3.7e-11; ///< eps^(2/3), the published LU singularity tolerance
    double growth = 1e4;          ///< growth of x_B or pi that asks for a rank-revealing answer
    double element_growth = 1e4;  ///< the stability test's bound on the factors' growth
    double backward_error = 1e-10;
    double solve_residual = 1e-9;
    double condition = 1e12; ///< max(Amax, Umax) / DUmin that asks for a rank-revealing answer
    /// A basis whose smallest singular value is proved to be smaller is repaired: half the
    /// singularity tolerance.
    double refuted = cert::kCertifiedBasisSigma;
};

struct BasisOptions {
    BasisTolerances tol;
    Index max_updates = 50;                    ///< the published factorization frequency for QP
    std::int64_t max_storage = Index{1} << 26; ///< entries per LU object; 0 = none
    /// The work limit of the certified readings (reading_affordable): since the last reset() their
    /// solves may be this fraction of all others, made or saved, plus an allowance. A reading
    /// takes up to one solve for each basic structural. Provisional, until measured.
    double reading_fraction = 0.25;
    Index reading_allowance = 200;
    bool certify_always = false; ///< no such limit
};

/// How an update of the working factors ended. The labels move to the new basis exactly when the
/// library moved its factors: kOk, kUnstable, kSingular.
enum class UpdateOutcome : std::uint8_t {
    kOk,
    kUnstable,          ///< new labels; refactorize before the next solve
    kSingular,          ///< new labels; the basis is refuted
    kNoFactors,         ///< the update overflowed: old labels, no factors
    kOutOfStorage,      ///< old labels, no factors
    kNonfiniteSpike,    ///< old labels, old factors: the spike overflowed, no update was made
    kRejectedSpike,     ///< the library refused a non-finite spike (defence): old labels, factors
    kNonfiniteDiagonal, ///< a kOk update reported a non-finite value (defence): as kUnstable
    kInternalError,     ///< old labels, no factors
    kContractViolation, ///< old labels, old factors: a precondition failed (a kernel defect)
};

struct UpdateReport {
    UpdateOutcome outcome = UpdateOutcome::kOk;
    double diagonal = 0.0;
    double norm = 0.0;
};

/// The ladder: entries 1..21 are partial, then rook, then complete pivoting, each with the seven
/// published factor tolerances. Entry 1 is the ordinary factorization.
inline constexpr int kLadderEntries = 21;
inline constexpr std::array<double, 7> kLadderTolerances{3.99, 2.00, 1.41, 1.19, 1.09, 1.02, 1.01};

/// The factors in pivot order, built once and checked, for a certified reading. Row k of `lower`
/// holds L(k, .) strictly below the diagonal (unit diagonal implied), row k of `upper` holds
/// U(k, .) with the diagonal first; column indices increase within a row.
struct TriangularRows {
    std::vector<Index> start;
    std::vector<Index> column;
    std::vector<double> value;
};
enum class ExportStatus : std::uint8_t {
    kOk,
    kNotFresh,       ///< no accepted factors, or an update since the factorization
    kNonfinite,      ///< an entry of the built factors is NaN or infinite
    kNotTriangular,  ///< an entry on the wrong side, or a zero or missing diagonal
    kNotPermutation, ///< a pivot order is not a permutation
    kOperationOrder, ///< the elimination operations are not in pivot order
};
struct FactorExport {
    ExportStatus status = ExportStatus::kNotFresh;
    std::vector<Index> row_order;    ///< row_order[k] = the row pivoted at step k
    std::vector<Index> column_order; ///< column_order[k] = the position pivoted at step k
    TriangularRows lower;
    TriangularRows upper;
};

/// The raw factor data build_export() checks, as the LU library reports it: `ops` is the sequence
/// v[row] += value * v[pivot_row] of L^{-1}; urow k lists row k's entries (position, value) in
/// upper_start[k] .. upper_start[k + 1], the diagonal first.
struct RawFactors {
    struct Operation {
        Index row;
        Index pivot_row;
        double value;
    };
    std::vector<Index> row_order;
    std::vector<Index> column_order;
    std::vector<Operation> ops;
    std::vector<Index> upper_start;
    std::vector<Index> upper_column;
    std::vector<double> upper_value;
};
/// Builds the triangular factors and checks them; every failure is a status, never an exception.
[[nodiscard]] FactorExport build_export(const RawFactors &raw);

/// What a rank-revealing factorization of a rectangular selection says. pivoted[k] is the
/// {row, column} of the k-th pivot that was not flagged; `deficient` pairs each column that was
/// flagged or not pivoted with the row at its place; `rows_left` are the remaining rows without a
/// pivot. Columns are indices of the selection (or of the matrix, without one).
struct PivotSelection {
    BasisReason reason = BasisReason::kNone; ///< a status: nothing below is set
    bool inconclusive = false;               ///< it overflowed: nothing below is set
    struct Pivot {
        Index row;
        Index column;
        bool operator==(const Pivot &) const = default;
    };
    std::vector<Pivot> pivoted;
    std::vector<Pivot> deficient;
    std::vector<Index> rows_left;
};

class BasisFactor {
  public:
    explicit BasisFactor(const BasisOptions &options = {});
    ~BasisFactor();
    BasisFactor(BasisFactor &&) noexcept;
    BasisFactor &operator=(BasisFactor &&) noexcept;
    BasisFactor(const BasisFactor &) = delete;
    BasisFactor &operator=(const BasisFactor &) = delete;

    /// Makes this a new object, as the constructor does, and keeps the storage of the LU objects:
    /// their first use costs far more than a small factorization. Nothing else is left of what was
    /// done before, and no result depends on it.
    /// @throws std::invalid_argument as the constructor does; then nothing has changed.
    void restart(const BasisOptions &options);

    /// New problem data and the first basis: `labels` holds rows distinct labels in
    /// [0, cols + rows). No factors afterwards. Throws std::invalid_argument on a bad view.
    void reset(const MatrixView &a, std::span<const Index> labels);
    /// A new label set on the same data; the latch is kept iff the set is unchanged. No factors
    /// afterwards.
    void set_basis(std::span<const Index> labels);
    /// set_basis(labels) for a basis that may have to be given up: put_back() returns to the
    /// present labels, to what is known about their matrix (rank reading, estimates, certified
    /// bound, accepted ladder entries), to the ladder entry and to the reference norms. No factors
    /// afterwards in either case. With `uncounted`, the counters forget which statuses and column
    /// removals the abandoned basis asked for, since none of them happened; the work done stays
    /// counted.
    void try_basis(std::span<const Index> labels);
    void put_back(bool uncounted = false);

    /// Factorizes the current basis at ladder entry `entry` (1..kLadderEntries) and evaluates it:
    /// status, stability test (a failure climbs the ladder), growth and condition triggers, the
    /// inverse-norm estimate, at most one rank-revealing factorization, refresh of the reference
    /// norms. For use outside a repair: an exhausted ladder is a status. Not to be called on
    /// factors that already are a fresh factorization of this basis at that entry: the result would
    /// be bit-identical.
    ///
    /// A stricter attempt destroys the accepted factors it starts from; none are kept aside. A
    /// caller that may have to go back records ladder_entry() first and calls remake().
    /// @throws std::invalid_argument if `entry` is out of range.
    BasisOutcome factorize(const Recomputation &data, int entry = 1);

    /// Makes a factorization of this basis again at a ladder entry it was accepted at, after
    /// stricter attempts have destroyed it. The factors are bit-identical to the accepted ones, so
    /// only the factorization's status is read: no evaluation runs, and the rank evidence, the
    /// latch and the reference norms stand. An overflow is a status, since the stricter entries
    /// have been tried already. A contract violation if this basis matrix was not accepted at
    /// `entry`.
    /// @throws std::invalid_argument if `entry` is out of range.
    BasisOutcome remake(int entry);

    /// A reading inside a repair, at singularity tolerance `theta`: the rank-revealing
    /// factorization first (its flags are the removal), then the working factorization and its
    /// evaluation, skipped when the working factors already are a fresh accepted factorization of
    /// this basis at `theta`. A singular working factorization is the removal, and an exhausted
    /// ladder removes the smallest-diagonal column.
    BasisOutcome reading(const Recomputation &data, double theta);

    /// The all-slack basis, which ends a repair that nothing else ended: status, stability test and
    /// reference norms only; its smallest singular value is 1 exactly, so sigma_ind() is 1 and no
    /// trigger is read. A contract violation if a structural is basic.
    BasisOutcome accept_slack_basis(const Recomputation &data);

    /// The reaction to a non-finite solve output the caller obtained on fresh factors: one
    /// rank-revealing factorization unless this basis matrix has had one. Its flags ask for a
    /// repair; otherwise the status nonfinite_solve.
    BasisOutcome read_after_overflow();

    /// The basis was proved near-singular by a certified reading: it must lose a column. The flags
    /// of the rank-revealing factorization, or the smallest-diagonal column if it flags nothing.
    /// Never accepts.
    BasisOutcome read_refuted();

    /// A rank-revealing factorization of the m x columns.size() matrix with these labels as
    /// columns (columns.size() <= m, slacks first in row order), or of any matrix `w`. Neither the
    /// basis nor its factors are touched.
    PivotSelection select_pivots(std::span<const Index> columns);
    PivotSelection select_pivots(const MatrixView &w);

    /// Counts `reason` and returns the status; without `keep_factors` no solve or update may
    /// follow until the next factorization.
    BasisOutcome end(BasisReason reason, bool keep_factors);

    /// Solves B x = b (b by row, x by position) / B' y = c (c by position, y by row) for a
    /// decision, with the checks: finite output, residual test, one refinement, one
    /// refactorization of updated factors, one ladder pass. On kAccepted the solution is in x / y.
    /// `c` is in the order before the call.
    BasisOutcome solve(const Recomputation &data, std::span<const double> b, std::span<double> x);
    BasisOutcome solve_transpose(const Recomputation &data, std::span<const double> c,
                                 std::span<double> y);
    /// The same with data that are formed only if the solve has to refactorize.
    BasisOutcome solve(const RecomputationSource &source, std::span<const double> b,
                       std::span<double> x);
    BasisOutcome solve_transpose(const RecomputationSource &source, std::span<const double> c,
                                 std::span<double> y);

    /// Replaces the basic column `leaving` by `entering`, which takes its position. Needs usable
    /// factors of full rank: a rank-deficient factorization is never updated (it is repaired and
    /// refactorized), so the LU library's update of deficient factors is never reached.
    UpdateReport replace(Index leaving, Index entering);

    /// The current basis as a certified reading needs it. No factors are used.
    [[nodiscard]] Nucleus nucleus() const;
    /// Solves B' y = e_position for a certified reading (y by row): no check and no reaction, since
    /// the reading proves its bound from whatever finite numbers it is given. False if the result
    /// is not finite, which says nothing about the basis; the factors stand. A contract violation
    /// without usable factors.
    /// @throws std::invalid_argument on a position out of range or a wrong size.
    [[nodiscard]] bool reading_solve(Index position, std::span<double> y);
    /// The caller has kept the solutions of that many solves with the present factors and does not
    /// make them again. They count in the work limit as if it had, so that what it keeps changes no
    /// decision here.
    void credit(Index solves);
    /// Whether that many more reading solves stay within the work limit (BasisOptions).
    [[nodiscard]] bool reading_affordable(Index solves) const;
    /// Makes a certified reading of the current basis with the standing factors, fresh or updated,
    /// and keeps its bound if it is better than the one there is. Makes none if a reading gave the
    /// present bound, or if one was made with fresh factors of this basis at this ladder entry.
    /// The basis and its factors are not touched. A contract violation without usable factors.
    BoundReading read_bound();
    /// Before an exchange, with usable factors: finds the bound of the basis in which `entering`
    /// takes the place of `leaving` from the bound of the present one. It becomes certified_bound()
    /// when exactly that exchange is made next, by replace(), set_basis() or try_basis(). Costs
    /// one solve and one more for each empty span: `column` approximates the solution of B x =
    /// (the entering column), by position, `row` that of B' y = e_{position(leaving)}, by row.
    /// Any numbers are safe; inaccurate ones lose the bound. Does nothing without a bound, or over
    /// the work limit.
    /// @throws std::invalid_argument on a label that is not (respectively is) basic, or a wrong
    /// size.
    void follow_exchange(Index leaving, Index entering, std::span<const double> column = {},
                         std::span<const double> row = {});
    /// The last exchange lost the bound, or the errors of the exchanges have made it more than
    /// twice its Frobenius estimate (phi_hi > 2 phi_estimate, or an unusable estimate), so that a
    /// reading may improve it. False once one was attempted, whatever it gave.
    [[nodiscard]] bool bound_reading_due() const;
    /// After reset(): finds the bound of the current basis from the one its labels had with the
    /// data before the reset. Needs keep_data(true) before both resets. The row scaling between the
    /// two is recognized as far as it is by powers of two. Can be tried once after each reset;
    /// false if there is no such bound, the labels are others, or the data have changed too much.
    bool carry_bound();
    /// Whether reset() keeps a copy of the constraint matrix, for carry_bound() after the next one.
    /// The present matrix is not copied: its storage may be gone.
    void keep_data(bool on);
    [[nodiscard]] const CertifiedBound &certified_bound() const;

    [[nodiscard]] Index rows() const;
    /// Position -> label, and label -> position (-1 if not basic).
    [[nodiscard]] std::span<const Index> labels() const;
    [[nodiscard]] Index position(Index label) const;
    /// The factors are those of the labelled basis and were accepted: solves and updates may run.
    [[nodiscard]] bool usable() const;
    [[nodiscard]] Index updates() const;
    /// A working factorization of this basis matrix has produced factors, accepted or not.
    [[nodiscard]] bool factored() const;
    /// Any refactorization trigger is due: update count, fill, an unstable update.
    [[nodiscard]] bool refactorization_due() const;
    /// The ladder entry of the last working factorization, accepted or not; updates keep it.
    [[nodiscard]] int ladder_entry() const;
    [[nodiscard]] RankEvidence evidence() const;
    /// 1 / (estimate of ||B^-1||_1) at a fresh factorization, lowered by each update.
    [[nodiscard]] double sigma_ind() const;
    /// ||B||_1 times the inverse-norm estimate of the last fresh factorization (inf if none).
    [[nodiscard]] double condition_estimate() const;
    /// max(Amax, Umax) / DUmin of the last factorization; false if no structural was pivoted.
    [[nodiscard]] bool factor_condition(double &kappa) const;
    [[nodiscard]] const LatchRecord &latch() const;
    [[nodiscard]] double reference_x() const;
    [[nodiscard]] double reference_pi() const;
    [[nodiscard]] const BasisCounters &counters() const;

    /// The working factors, checked, in pivot order; kNotFresh unless usable with no update.
    [[nodiscard]] FactorExport export_factors() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hven::detail::basis
