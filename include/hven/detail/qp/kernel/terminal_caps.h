// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <cstdint>
#include <limits>
#include <span>
#include <vector>

#include <hven/detail/core/finite_screen.h>
#include <hven/detail/qp/kernel/basis_certificate.h>
#include <hven/detail/qp/kernel/descent_certificate.h>
#include <hven/detail/qp/kernel/dual_limits.h>
#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/kernel/kernel_arithmetic.h>
#include <hven/detail/qp/kernel/multiplier_bound.h>

/// @file
/// @brief The tests that a finished point of the QP kernel and its multipliers have to pass before
/// the point may be called optimal, and what is known of the second order there. The kernel tests
/// the rows and then every column by itself; with one scale there are four tests.
///
/// The problem: minimize q(x) = c'x + x'Hx / 2 with every row a_i'x between its sides and x in the
/// kernel's box. The signs: H x + c = A'y + z, so a multiplier of a lower side is >= 0 and one of
/// an upper side <= 0.
///
/// WHAT FOLLOWS IF ALL FOUR TESTS PASS, in exact arithmetic on the stored doubles, with the
/// returned y and the limits e3, e4 of the tests 3 and 4: for every v in the box that meets every
/// row between `side_lower` and `side_upper`, and for any symmetric H,
///   (c + H x)'(v - x) >= -(e3 sum_j |v_j - x_j| + e4),
/// and therefore q(x) - q(v) <= e3 sum_j |v_j - x_j| + e4 if H is positive semidefinite. Without
/// that nothing is said about points far away. The bound grows with the distance: that the
/// objective is within a tolerance of the best value does not follow.
///
/// With the tests BY COLUMN (read_terminal_caps) the same holds with other numbers: in place of
/// e3 sum_j |v_j - x_j| there is sum_j 10 m_j |v_j - x_j|, the limits of the columns, and in place
/// of e4 the sum of |y_i| times the distance of row i from its side, which is reported and
/// has no limit there. `limit` of both readings is a NaN then.
///
/// NOT TESTED, and nothing follows without it: that `rows` and `columns` hold the same matrix
/// (tests 1 and 4 read the one, test 3 the other), and that H is symmetric with both triangles
/// stored.
///
/// NOT COVERED: a limit that the caller sets on the sum of the row violations. "Passed" means these
/// tests and nothing more; it is no status of a solve.
///
/// Left sides are rounded up and right sides down, so a test can refuse what is just within its
/// limit and never accepts what is beyond it. Free functions of a strict-FP translation unit under
/// FpEnvGuard; no solver state.

namespace hven::detail::cert {

/// Where a label stands: those of the columns first, then the slacks of the rows. A slack at its
/// lower side is a working row at its lower side.
enum class Standing : std::uint8_t { kBasic, kSuperbasic, kTemporary, kAtLower, kAtUpper };

/// A finished point. H, c and x are not scaled. Rows, columns, row sides and prices are the
/// kernel's: row i is the caller's times 2^rows.exponent[i], exactly.
struct TerminalPoint {
    SymCsrView hessian{0, nullptr, nullptr, nullptr}; ///< one row per column, also if H = 0
    std::span<const double> cost;
    ScaledRows rows;       ///< with the CALLER's sides, also where they cross or were moved: test 1
    SparseColumns columns; ///< the same matrix by columns; that it is the same is not tested
    /// The sides that multipliers belong to: the caller's, also after the kernel has moved its own;
    /// for a pair of sides that crosses by a rounding, what the kernel took in their place.
    std::span<const double> side_lower;
    std::span<const double> side_upper;
    std::span<const double> lower; ///< the kernel's box
    std::span<const double> upper;
    std::span<const double> x;
    std::span<const Standing> standing; ///< by label
    std::span<const double> price;      ///< pi, by row
    double feasibility_tolerance = 0.0;
    double dual_tolerance = 0.0; ///< of a multiplier at scale 1
    /// With another rule than kOneScale read_terminal_caps() reads the tests by column (see there).
    DualRule dual_rule = DualRule::kOneScale;
    double optimality_tolerance = 0.0; ///< of the tests by column: the tolerance of dual_limits.h
};

enum class CapsOutcome : std::uint8_t {
    kUnsupported,         ///< no guard for this environment, nothing was read
    kNotAnEnd,            ///< the input is not a finished point: TerminalCaps::defect
    kNonfiniteMultiplier, ///< a multiplier to be returned is not finite
    kFailed,
    kPassed,
};

/// Why the input is not a finished point. The statement above needs the first four. The last is not
/// asked of a slack: the sides here are the original ones, and after the kernel has moved its own
/// the slack of a row with equal sides stands between two different ones.
enum class PointDefect : std::uint8_t {
    kNone,
    kNotFinite,    ///< an x_j
    kOutsideBox,   ///< an x_j
    kOffItsSide,   ///< a nonbasic x_j is not on its side exactly
    kNoSide,       ///< a working row at a side that does not exist
    kFixedAndFree, ///< a superbasic or temporary column whose two bounds are equal
};

/// The four tests, in their order.
enum class Cap : std::uint8_t { kNone, kRows, kSign, kStationarity, kComplementarity };
/// A set of them.
class CapSet {
  public:
    void add(Cap cap) { bits_ |= 1U << static_cast<unsigned>(cap); }
    [[nodiscard]] bool contains(Cap cap) const {
        return (bits_ >> static_cast<unsigned>(cap) & 1U) != 0;
    }
    [[nodiscard]] bool empty() const { return bits_ == 0; }
    /// The first in the order of the tests, kNone if the set is empty.
    [[nodiscard]] Cap first() const {
        for (const Cap cap : {Cap::kRows, Cap::kSign, Cap::kStationarity, Cap::kComplementarity}) {
            if (contains(cap)) {
                return cap;
            }
        }
        return Cap::kNone;
    }

  private:
    unsigned bits_ = 0;
};

// The readings. Every size and every quotient is an UPPER bound of the exact value, every limit and
// every divisor a LOWER bound. A size or quotient that could not be formed is +inf, a limit is a
// NaN; `formed` is false if the size or the limit of a test is missing, and then the test does not
// hold. A size can be +inf and formed: a multiplier that weights a side that is not there.
// Test 2 reads the multipliers as they are formed, |w_j| of a temporary column in double included:
// how far that is from the exact value is bounded in test 3.

/// Test 1, of the row with the largest violation of a side of `rows`. Bounds need no reading: x is
/// in the box exactly.
struct RowReading {
    bool holds = false;
    bool formed = false;
    std::int64_t failed_rows = 0;
    std::int64_t row = -1; ///< -1 if no row has a finite side; then the numbers are 0
    /// In the caller's units, negative inside.
    double violation_absolute = std::numeric_limits<double>::infinity();
    double limit_absolute = std::numeric_limits<double>::quiet_NaN(); ///< feasibility_tolerance
    /// The same violation times 2^exponent of the row: in units of the kernel's row.
    double violation_of_scaled_row = std::numeric_limits<double>::infinity();
    double over_limit = std::numeric_limits<double>::infinity(); ///< at most 1 if it holds
};

/// Test 2 or 4.
struct CapReading {
    bool holds = false;
    bool formed = false;
    double size = std::numeric_limits<double>::infinity();
    double limit = std::numeric_limits<double>::quiet_NaN(); ///< t or e4
    /// size / s in test 2, size / max(1, |q(x)|) in test 4.
    double relative = std::numeric_limits<double>::infinity();
    Index label = -1; ///< test 2: the label it belongs to, -1 if there is none
};

/// Test 3.
struct StationarityReading {
    bool holds = false; ///< not the same as largest <= limit: with an exact sum the limit is t
    bool formed = false;
    double largest = std::numeric_limits<double>::infinity();  ///< of all rho_j
    double limit = std::numeric_limits<double>::quiet_NaN();   ///< e3 = 2 t
    double relative = std::numeric_limits<double>::infinity(); ///< largest / s
    // The column that decides: one that fails comes before every one that passes.
    Index label = -1;   ///< -1 without a column
    double rho = 0.0;   ///< in double, no bound without `floor`; or the exact one rounded up
    double floor = 0.0; ///< the bound of the rounding in double; +inf if there is none
    bool exact = false; ///< `floor` is above t: the terms were summed exactly
};

/// The largest wrong-signed parts of the RETURNED y and z, in absolute units; no test reads them.
/// +inf with an outcome that returns no multipliers.
struct WrongSigned {
    /// The part of y_i as in (ii) below, times max(1, max_j |a_ij|); rounded up.
    double rows = std::numeric_limits<double>::infinity();
    Index row = -1;
    double bounds = std::numeric_limits<double>::infinity(); ///< that of z_j, exact
    Index column = -1;
};

/// [lo, hi] holds the exact value. Both ends are finite, or both are infinite if one would be.
struct Enclosed {
    double lo = -std::numeric_limits<double>::infinity();
    double hi = std::numeric_limits<double>::infinity();
    [[nodiscard]] bool formed() const { return is_finite(lo); }
};

/// Of the tests by column only.
struct ColumnTests {
    Index rows_wrong_sign = 0; ///< y_i set to 0 in step (a)
    Index rows_off_side = 0;   ///< in step (b)
    /// Test 1 holds, test 4 is named, and the multipliers of the rows of (b) have been put back by
    /// the second reading (read_terminal_caps()).
    bool off_side_by_rounding = false;
    Index failed = 0; ///< columns
    /// Of these, the ones that would pass at 10 m_j + F_j: so far the loop may leave a column.
    Index beyond_exact_limit = 0;
    /// How near the point is to its limits: the largest quotient of rho_j and m_j over all columns
    /// with a test, rounded up; +inf without an m_j. A rho_j in double is without its F_j here.
    double largest_quotient = 0.0;
    Index quotient_column = -1; ///< -1 if every rho_j is 0
    /// Every column that failed is one of those. Nothing is said of the rows (test 1).
    [[nodiscard]] bool only_beyond_exact_limit() const {
        return failed > 0 && failed == beyond_exact_limit;
    }
};

struct TerminalCaps {
    CapsOutcome outcome = CapsOutcome::kUnsupported;
    PointDefect defect = PointDefect::kNone;
    Index label = -1; ///< with kNotAnEnd and kNonfiniteMultiplier: the first such label
    /// Every test that does not hold, for whatever reason: one without a reading is among them. All
    /// are read, also after one has failed.
    CapSet failed;

    RowReading rows;                  ///< 1
    CapReading sign;                  ///< 2
    StationarityReading stationarity; ///< 3
    CapReading complementarity;       ///< 4
    ColumnTests by_column;

    /// t: dual_tolerance s, rounded down; NaN if an entry of H x or its error bound is not finite.
    double tolerance = std::numeric_limits<double>::quiet_NaN();
    /// s = max(1, |c|, |H x|), largest magnitudes: a lower bound, a few units in the last place
    /// below it unless t is subnormal. Taken from t, so a NaN if dual_tolerance is not > 0.
    double scale = std::numeric_limits<double>::quiet_NaN();
    /// q(x) and x'Hx for the caller's c and H. The terms are summed exactly and rounded outward
    /// once. q(0) = 0, so objective.hi < 0 proves that x is better than 0.
    Enclosed objective;
    Enclosed curvature;
    WrongSigned wrong_signed;

    Index zeroed = 0;        ///< row multipliers of the wrong sign set to 0
    Index exact_columns = 0; ///< columns whose w_j was summed exactly
    /// Working sides of labels with two different sides whose multiplier is at most t.
    Index weak_sides = 0;

    [[nodiscard]] bool passed() const { return outcome == CapsOutcome::kPassed; }
};

/// The storage of read_terminal_caps(), for a caller that reads more than one point. Nothing of a
/// reading is left in it for the next one.
struct CapsWork {
    /// Why a row has lost its multiplier.
    enum class Dropped : std::uint8_t { kNo, kSign, kDistance };

    std::vector<double> value; ///< the caller's matrix, by columns
    std::vector<double> row_max;
    std::vector<double> gradient;
    std::vector<double> gradient_error;
    std::vector<double> w;
    std::vector<double> side;
    std::vector<double> distance;
    std::vector<double> lost;
    std::vector<Dropped> why;
    std::vector<std::uint8_t> mark;
    std::vector<std::uint8_t> off;
    std::vector<std::uint8_t> beyond_rounding;
    std::vector<std::uint8_t> weak;
};

/// Forms the multipliers of the point and reads the tests, all of them. With kOneScale:
///   (i)   y_i = 2^exponent_i price_i, in one operation; 0 where the slack is basic or superbasic.
///   (ii)  The wrong-signed part of each y_i: of a working row whose sides differ, the part against
///         the sign of its side; none of a working row whose sides are equal; all of |y_i| if the
///         slack is temporary, whatever the sides are.
///   (iii) A y_i whose part in (ii) is at most t is set to 0. A larger one stays, and test 2 fails.
///         Nothing is set to 0 if t is not finite.
///   (iv)  With this y: w_j = c_j + (H x)_j - sum_i a_ij y_i in double, with a bound `floor` of its
///         rounding. Where `floor` is not at most t, the terms are summed exactly instead. The
///         multiplier z_j of a nonbasic column is that value (the exact sum is rounded to nearest),
///         and so is that of a basic column with lower = upper: x_j is at both, and one of them can
///         take any value. That of every other column is 0. (The kernel keeps no variable with
///         equal sides in the basis, fit_start_labels, so it never asks for the second case.)
/// The tests:
///   1. Every side of `rows` is met within feasibility_tolerance, summed exactly and rounded up
///      (rows_within_tolerance()).
///   2. The largest wrong-signed part of a multiplier is at most t: of the y_i as in (ii); of the
///      z_j of nonbasic columns likewise, none if lower = upper; |w_j| of a temporary column.
///   3. For every column rho_j is at most e3, the part of the exact w_j that no multiplier of a
///      bound can take: |w_j| if the column is basic, superbasic or temporary; the part below 0 at
///      its lower and above 0 at its upper side; 0 if it is nonbasic with lower = upper. In double:
///      rho_j + floor <= t + floor. With the exact sum: rho_j <= t. The rounded z_j is subtracted
///      from nothing.
///   4. sum_i |y_i| |a_i'x - r_i| <= e4, with r_i the side that y_i weights: the lower one if
///      y_i > 0, the upper one if y_i < 0. Bounds have no part in it, because a nonbasic x_j lies
///      on its side exactly. e4 = 100 feasibility_tolerance max(1, |q(x)|), rounded down, with the
///      lower bound of |q(x)| that TerminalCaps::objective gives; a NaN if 2 q(x) is not finite.
/// Tests 2 and 3 fail if t is not finite, test 4 if e4 is not finite. Both tolerances must be
/// finite and > 0; that is not tested here.
///
/// BY COLUMN. With another `dual_rule` than kOneScale test 1 stays, and in place of the others
/// there is one test of every column, with m_j, F_j and the limits of dual_limits.h for
/// `optimality_tolerance`. First, in this order:
///   (a) y_i as in (i), but only the slack of a row whose sides differ is asked where it stands:
///       its y_i is 0 where it is not working, and also if it has the wrong sign there, whatever
///       its size. That of a row with equal sides is 0 only with a basic slack.
///   (b) y_i = 0 if the row is more than feasibility_tolerance from the side that y_i weights, in
///       exact arithmetic (rows_off_side()).
/// Then, with this y, for every column with lower < upper and rho_j as in test 3:
///   it passes if rho_j in double and F_j together are at most 10 m_j, and otherwise if the exact
///   rho_j is at most 10 m_j. m_j is `optimality_tolerance` max(1, |g_j| - e_j) here, e_j the error
///   bound of the computed g_j, rounded down, so that it is no larger than for the exact g_j
///   (column_limit_at_end()).
/// The columns that have a multiplier z_j are those of (iv). It is w_j in double where F_j is at
/// most m_j, and otherwise the exact w_j rounded to nearest: z_j differs from the exact w_j of the
/// returned y by at most m_j, or it is the double nearest to it.
/// The worst column is the one with the largest rho_j / m_j, among those that fail if there are
/// any. If it fails, it counts for one of the tests 2, 3 and 4, and `failed` has at most that one:
///   for test 3 if the rows of (a) and (b) together had less in it, sum |a_ij y_i|, than what it is
///   beyond its limit: they do not explain it; also if it has no limit;
///   otherwise for test 2 if those of (a) had no less than those of (b), and else for test 4.
/// So `holds` says no more than which test is named.
///
/// THE SECOND READING. The rounding of a row can be larger than feasibility_tolerance, and (b) then
/// takes the multiplier of a row that no computed point meets more closely. It is asked where (b)
/// has set a y_i to 0 and the point has not passed, no row that had a multiplier is further from
/// its side than feasibility_tolerance + N_i, and no row is missed by more than that
/// (rows_within_tolerance()).
/// The multipliers of (b) are put back and every column is read anew. If every column passes, y, z
/// and all that is read with them are of this reading: stationarity, the column counts, the weak
/// sides and the size of the complementarity; rows_off_side stays that of the first one. Tests 2
/// and 3 hold, and test 4 fails if test 1 holds: such a point is never passed, because the claim
/// holds row by row and not for all rows at one point. If a column fails, everything is of the
/// first reading.
///
/// Of the readings
///   - `sign` has the row of (a) with the most in the worst column, if test 2 is named: |y_i| and
///     its label. Otherwise it has the largest |y_i| of (a) in any row;
///   - `stationarity` is that of the worst column, with `floor` = F_j and `relative` = rho_j / m_j;
///     `largest` is that of all rho_j;
///   - `complementarity.size` is the sum of |y_i| times the distance of row i over the rows that
///     keep a multiplier. It has no limit: each row is within feasibility_tolerance of its side,
///     or, after the second reading, within that and its rounding;
///   - the limits are NaN and the quotients of tests 2 and 4 +inf; `formed` speaks of the sizes.
/// `tolerance` and `scale` are as above and nothing reads them. The working side of a row is weak
/// if |a_ij y_i| <= 10 m_j in every column, that of a column if |z_j| <= 10 m_j.
/// What a point that passes solves exactly is a problem with other costs and row sides only: c_j
/// changed by at most 10 m_j, the sides by at most feasibility_tolerance. That is a backward error;
/// it says nothing about the distance to a minimizer of the given problem.
///
/// y and z receive the pair that tests 3 and 4 have read, with kPassed and kFailed; with every
/// other outcome both are all 0, because a part of a multiplier vector says nothing. With
/// kNonfiniteMultiplier the readings that need x only are there: test 1, t, s, q(x) and x'Hx. Both
/// are set to 0 before the point is read: they must not overlap anything in it, `price` least of
/// all.
/// @throws std::invalid_argument if the sizes differ, or if the starts of H, `rows` or `columns` do
/// not begin at 0 or decrease, or an index in `rows` or `columns` does not exist
///
/// `work` gives the vectors that the reading needs. They are written anew before they are read.
[[nodiscard]] TerminalCaps read_terminal_caps(const TerminalPoint &point, std::span<double> y,
                                              std::span<double> z, CapsWork &work);
[[nodiscard]] TerminalCaps read_terminal_caps(const TerminalPoint &point, std::span<double> y,
                                              std::span<double> z);

/// The labels that count as not held by first order: every temporary label, and every label at a
/// side unless its multiplier in y or z has the sign of that side and is beyond 10 m_j; for a row,
/// |a_ij y_i| beyond 10 m_j in some column j that is not fixed. A multiplier at the limit is not
/// beyond it. The objective can fall along such a label by its curvature. Left out are the labels
/// whose two sides are equal and the variables in no term (empty_column()).
///
/// 10 m_j is weak_limit(), rounded up, and the products are rounded down: no label that belongs to
/// the list in exact arithmetic is missing. One that is nearly beyond its limit can be too many.
///
/// A row that is beyond the limit of one column is not in the list, also if it is within that of
/// another: a direction can then leave the row along that other column at a slope that counts as 0,
/// and nothing here says so.
///
/// `labels` receives them in increasing order, each once. y and z are those that
/// read_terminal_caps() has returned for `point`, with kPassed or kFailed.
void weakly_held(const TerminalPoint &point, std::span<const double> y, std::span<const double> z,
                 CapsWork &work, std::vector<Index> &labels);

/// Whether variable j has no cost, no entry in its row and column of H and none in its column of
/// the rows, exactly: a stored 0 is no entry, a NaN is one. q and every row are then the same for
/// every x_j, so its label says nothing about the other variables, and along x_j the objective is
/// constant. For a variable only, and for data whose sizes have been checked (check of
/// read_terminal_caps()); `hessian` stores both triangles.
[[nodiscard]] bool empty_column(const SymCsrView &hessian, std::span<const double> cost,
                                const SparseColumns &a, Index j);

/// Whether the entries of H alone show that it is positive semidefinite: every stored entry off the
/// diagonal is 0 and every one on it is finite and >= 0. False says nothing about H. For the
/// caller's H, not a scaled one.
/// @throws std::invalid_argument if the view is malformed
[[nodiscard]] bool convex_by_entries(SymCsrView h);

/// The smallest proven lower bound of the smallest singular value of the scaled basis with which a
/// certificate of the second order is given out. Below the same number the basis layer calls a
/// basis singular.
inline constexpr double kCertifiedBasisSigma = 1.85e-11;

/// What was read about the second order at a finished point. It can be formed also where a test
/// fails; then it speaks about H and the working sides only, and what the header says of a point
/// that has passed does not hold.
struct SecondOrderEvidence {
    bool convex = false;   ///< a proof that H is positive semidefinite
    bool declared = false; ///< the caller says that it is
    /// The factorization of the reduced Hessian over all superbasic labels and all weakly held ones
    /// (weakly_held()) together: how many labels that is, 0 at a corner that is held by every side,
    /// and how many pivots have passed their test. -1 if none was made: H is convex or declared so,
    /// there are more labels than the limit of superbasics, the factors of the basis are updated
    /// ones, or a solve has failed.
    Index joint_labels = -1;
    Index joint_pivots = 0;
    Index columns_aside = 0; ///< empty_column() at a side or temporary: they are not asked

    // Of the certificate alone. The reading that looks for one keeps them to itself: in the result
    // of a solve they have the values below, also with SecondOrder::kCertified.
    bool temporary_left = false; ///< of a column that is not empty (empty_column()), or a slack
    bool reduced_positive_definite = false; ///< H with the working sides held
    /// The sigma that the bound behind `reduced_positive_definite` was formed with (`sigma` of
    /// reduced_column_bound()), and whether it was proven at that time to be a lower bound of
    /// sigma_min of this basis. With an estimate that bound is an indication and stays one: that
    /// the basis is certified afterwards proves nothing about it, the bound has to be formed anew.
    EvidenceClass reduced_sigma_class = EvidenceClass::kIndicated;
    double reduced_sigma = 0.0;
    /// What is known of the basis at the end. Without rows there is no basis, and nothing in the
    /// reduced Hessian rests on one: then both classes are kCertified and the two numbers +inf.
    EvidenceClass basis = EvidenceClass::kIndicated;
    double sigma_certified = 0.0; ///< with kCertified: the proven bound for the basis
    /// A side at which a label stands does not hold the point: its multiplier, less the bound of
    /// its error, is not above the limit within which it counts as 0, 10 m_j + F_j, for a row the
    /// smallest of these over |a_ij|. Fixed labels and empty columns are not asked.
    bool weakly_active = false;
};
/// In the order in which they are asked for, which is not one of strength: kConvex and kCertified
/// are proofs, kDeclared is the caller's word, kIndicated is a computation in double precision. The
/// caller's word comes before the last two so that with declared convexity nothing of the basis or
/// of the reduced Hessian is needed. With kCertified and kIndicated a better point can exist far
/// from x.
///
/// kCertified, at a point that has passed the tests by column: for every variable that no side
/// holds, take from its cost its slope: its entry of c + Hx less its column times the returned
/// multipliers. Move onto x every held side that x misses, every other side that x oversteps, and
/// both sides of a pair that crosses (lower above upper, within the tolerance). Each cost then
/// changes by at most 10 times the optimality tolerance times max(1, |its entry of c + Hx|), each
/// side by at most the feasibility tolerance times max(1, |side|), and nothing else is changed.
/// Then x is a strict local minimizer of this QP, among the variables that occur in it. That can
/// hold in a very small neighbourhood only: min y^2/2 - 20 x y + 2e-8 x with 0 <= x <= 1 and
/// |y| <= 1 is certified at 0 and falls from about x = 1e-10 on.
/// The solver screens the prices of selected inequalities. Converting a very small row price back
/// to the subproblem's units can put it below the screening threshold. In the problem as it was
/// given the objective can still fall from x, along slopes below the tolerance. Variables in no
/// term are left aside (columns_aside): along them the objective is constant.
///
/// kDeclared: the caller's word, not tested. It says something only at a point that has passed the
/// four tests. If H is positive semidefinite, no feasible point is then better by more than the
/// tests leave open, which grows with the distance. If only H + E is, for some E with
/// |E_ij| <= u |H_ij|, add u/2 sum_ij |H_ij| far_i far_j to that, far_i being the longest way from
/// x_i to a feasible point; that can be infinite. If the word is simply wrong, a much better point
/// can exist.
///
/// kIndicated: a Cholesky factorization of the reduced Hessian over all superbasic labels and all
/// weakly held ones together, on factors of the basis made anew, gave every pivot above the larger
/// of two numbers: max(100, k + 1) u times its diagonal entry, u = 2^-53, for the k-th pivot, and
/// 10 u M sum_ij |H_ij| max_i z_i^2, the estimated rounding error of that entry, which is z'Hz. M
/// is the estimated condition of the basis, 1 without rows; where the estimate is not finite no
/// pivot is above. It is no proof: the word can stand at a point that is no minimizer, even at a
/// maximizer. Through rounding, with one label, that takes an M far below the condition. With
/// several it can happen with a right M too: a later pivot carries the error of the earlier ones,
/// divided by them, and its limit counts that of its own diagonal entry only. A small price is a
/// cause of its own, at any condition: above its limit it counts as holding its side, and a
/// movement off that side can still have a slope that counts as 0, as in the example at kCertified
/// with - 9e-10 y besides, where 0 is no minimizer. The limit of a pivot is one of the whole of H
/// and of z, so the units of the variables count: a curvature of 1e-16 in one variable, beside one
/// of 1 in another, is not verified even where both are exact.
enum class SecondOrder : std::uint8_t {
    kConvex,
    kDeclared,
    kCertified,
    kIndicated,
    kUnverified,
};
/// The first that applies. kCertified needs a certified basis with sigma_certified >=
/// kCertifiedBasisSigma, a certified reduced_sigma > 0 (a NaN is neither) and no weakly active
/// side, reduced_positive_definite and no temporary. kIndicated needs a pivot for each of the
/// joint_labels.
///
/// A basis is certified by a reading, which has a work limit (basis::BasisOptions). With the
/// default one and more than about 200 basic structurals, unless the solve was long, there is no
/// reading, and without one no kCertified.
[[nodiscard]] SecondOrder second_order(const SecondOrderEvidence &evidence);

} // namespace hven::detail::cert
