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
#include <hven/detail/qp/kernel/low_rank.h>
#include <hven/detail/qp/kernel/multiplier_bound.h>

/// @file
/// @brief The tests that a finished point of the QP kernel and its multipliers have to pass before
/// the point may be called optimal, and what is known of the second order there. The kernel tests
/// the rows and then every column by itself; the tests are named 1 to 4 below.
///
/// The problem: minimize q(x) = c'x + x'Hx / 2 with every row a_i'x between its sides and x in the
/// kernel's box. The signs: H x + c = A'y + z, so a multiplier of a lower side is >= 0 and one of
/// an upper side <= 0.
///
/// WHAT FOLLOWS IF ALL FOUR TESTS PASS, in exact arithmetic on the stored doubles, with the
/// returned y: for every v in the box that meets every row between `side_lower` and `side_upper`,
/// and for any symmetric H,
///   (c + H x)'(v - x) >= -(sum_j 10 m_j |v_j - x_j| + sum_i |y_i| d_i),
/// where d_i is the distance of row i from its side, and therefore
/// q(x) - q(v) <= sum_j 10 m_j |v_j - x_j| + sum_i |y_i| d_i if H is positive semidefinite.
/// Without that nothing is said about points far away. The bound grows with the distance: that
/// the objective is within a tolerance of the best value does not follow. The sum over the rows
/// is reported and has no limit; `limit` of tests 2, 3 and 4 is a NaN.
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
    double optimality_tolerance = 0.0; ///< of the tests: the tolerance of dual_limits.h
    /// By column: a cap on m_j of the column tests; empty: none.
    std::span<const double> price_cap;
    /// Whether `objective` and `curvature` are formed: false leaves both at their defaults
    /// (infinite). The kernel sets this from KernelOptions::certify_second_order; a direct
    /// reading forms them.
    bool form_model = true;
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

// The readings. Every size and every quotient is an UPPER bound of the exact value, every limit
// and every divisor a LOWER bound. A size or quotient that could not be formed is +inf, a limit
// is a NaN; `formed` speaks of the sizes, and the limits of tests 2, 3 and 4 are NaN. A size can
// be +inf and formed: a multiplier that weights a side that is not there.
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
    double limit = std::numeric_limits<double>::quiet_NaN(); ///< NaN: no limit is read
    /// +inf: neither test forms a quotient.
    double relative = std::numeric_limits<double>::infinity();
    Index label = -1; ///< test 2: the label it belongs to, -1 if there is none
};

/// Test 3.
struct StationarityReading {
    bool holds = false; ///< every tested column within its 10 m_j; exact sums use that limit too
    bool formed = false;
    double largest = std::numeric_limits<double>::infinity(); ///< of all rho_j
    double limit = std::numeric_limits<double>::quiet_NaN();  ///< NaN: no limit is read
    /// `rho_j` over `m_j` of the column that decides.
    double relative = std::numeric_limits<double>::infinity();
    // The column that decides: one that fails comes before every one that passes.
    Index label = -1;   ///< -1 without a column
    double rho = 0.0;   ///< in double, no bound without `floor`; or the exact one rounded up
    double floor = 0.0; ///< the bound of the rounding in double; +inf if there is none
    // Summed exactly: the double rho with `floor` is beyond 10 m_j, or a returned z_j has `floor`
    // above m_j.
    bool exact = false;
};

/// The largest wrong-signed parts of the RETURNED y and z, in absolute units; no test reads them.
/// +inf with an outcome that returns no multipliers.
struct WrongSigned {
    /// 0: a wrong-signed y_i is set to 0 in (a) below.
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

/// Of the column tests.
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

    /// q(x) and x'Hx for the caller's c and H, when TerminalPoint::form_model is set; otherwise
    /// both are at their defaults, infinite. The terms are summed exactly and rounded outward
    /// once. q(0) = 0, so objective.hi < 0 proves that x is better than 0.
    Enclosed objective;
    Enclosed curvature;
    WrongSigned wrong_signed;

    Index exact_columns = 0; ///< columns whose w_j was summed exactly
    /// Working sides with two different sides, weak at 10 m_j without a price cap (a row's product
    /// in each column).
    Index weak_sides = 0;

    [[nodiscard]] bool passed() const { return outcome == CapsOutcome::kPassed; }
};

/// The storage of read_terminal_caps(), for a caller that reads more than one point. Nothing of a
/// reading is left in it for the next one.
struct CapsWork {
    /// Why a row has lost its multiplier.
    enum class Dropped : std::uint8_t { kNo, kSign, kDistance };

    LowRankParts low_rank_parts; ///< exact inner products of x with u and v
    std::vector<double> value;   ///< the caller's matrix, by columns
    std::vector<double> gradient;
    std::vector<double> gradient_error;
    std::vector<double> w;
    std::vector<double> distance;
    std::vector<double> lost;
    std::vector<Dropped> why;
    std::vector<std::uint8_t> off;
    std::vector<std::uint8_t> beyond_rounding;
    std::vector<std::uint8_t> weak;
};

/// Forms the multipliers of the point and reads the tests, all of them. Test 1 is that every side
/// of `rows` is met within feasibility_tolerance, summed exactly and rounded up
/// (rows_within_tolerance()).
///
/// In place of the other tests there is one test of every column, with m_j, F_j and the limits of
/// dual_limits.h for `optimality_tolerance` and `price_cap`. First, in this order:
///   (a) y_i = 2^exponent_i price_i, in one operation, for the slack of a row whose sides differ:
///       its y_i is 0 where it is not working, and also if it has the wrong sign there, whatever
///       its size. That of a row with equal sides is 0 only with a basic slack.
///   (b) y_i = 0 if the row is more than feasibility_tolerance from the side that y_i weights, in
///       exact arithmetic (rows_off_side()).
/// Then, with this y, every column with lower < upper is tested, with rho_j the part of the
/// exact w_j that no multiplier of a bound can take: |w_j| if the column is basic, superbasic or
/// temporary, and the part below 0 at its lower or above 0 at its upper side:
///   it passes if rho_j in double and F_j together are at most 10 m_j, and otherwise if the exact
///   rho_j is at most 10 m_j. m_j is min(`optimality_tolerance` max(1, |g_j| - e_j), price_cap_j)
///   here, rounded down, e_j the error bound of the computed g_j, so that it is no larger than for
///   the exact g_j (column_limit_at_end()).
/// A column has a multiplier z_j where it stands at a side or has lower = upper: it is w_j in
/// double where F_j is at most m_j and the double rho_j with F_j is within 10 m_j; otherwise the
/// exact w_j rounded to nearest (where F_j is above m_j, or the exact sum was needed for the
/// test): z_j differs from the exact w_j of the returned y by at most m_j, or it is the double
/// nearest to it. Where an inner product of x with a column of U or V has bits below 2^-1074
/// (LowRankParts::short_of_zero) it is the double nearest to a sum that is within
/// (sum_k theta_k |u_jk| + sum_k |v_jk|) 2^-1074 of the exact w_j. Every other column has 0. (The
/// kernel keeps no variable with equal sides in the basis, fit_start_labels, so it never asks for
/// the basic case there.)
/// `feasibility_tolerance` and `optimality_tolerance` must be finite and > 0; that is not tested
/// here.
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
///     its label. Otherwise it has the largest |y_i| set to 0 in (a), in any row;
///   - `stationarity` is that of the worst column, with `floor` = F_j and `relative` = rho_j / m_j;
///     `largest` is that of all rho_j;
///   - `complementarity.size` is the sum of |y_i| times the distance of row i over the rows that
///     keep a multiplier. It has no limit: each row is within feasibility_tolerance of its side,
///     or, after the second reading, within that and its rounding;
///   - the limits are NaN and the quotients of tests 2 and 4 +inf; `formed` speaks of the sizes.
/// The working side of a row is weak if |a_ij y_i| <= 10 m_j in every column, that of a column
/// if |z_j| <= 10 m_j, with m_j here as without `price_cap`.
/// What a point that passes solves exactly is a problem with other costs and row sides only: c_j
/// changed by at most 10 m_j, the sides by at most feasibility_tolerance. That is a backward error;
/// it says nothing about the distance to a minimizer of the given problem.
///
/// y and z receive the pair that tests 3 and 4 have read, with kPassed and kFailed; with every
/// other outcome both are all 0, because a part of a multiplier vector says nothing. With
/// kNonfiniteMultiplier the readings that need x only are there: test 1, and, when
/// TerminalPoint::form_model is set, q(x) and x'Hx. Both are set to 0 before the point is read:
/// they must not overlap anything in it, `price` least of all.
/// @throws std::invalid_argument if the sizes differ, or if the starts of H, `rows` or `columns` do
/// not begin at 0 or decrease, or an index in `rows` or `columns` does not exist
///
/// `work` gives the vectors that the reading needs. They are written anew before they are read.
[[nodiscard]] TerminalCaps read_terminal_caps(const TerminalPoint &point, std::span<double> y,
                                              std::span<double> z, CapsWork &work);
[[nodiscard]] TerminalCaps read_terminal_caps(const TerminalPoint &point, std::span<double> y,
                                              std::span<double> z);

/// The labels that first order does not hold: every temporary label, every variable at a side
/// unless z_j has the sign of that side and is beyond the limit below, and every row at a side
/// unless y_i has the sign of that side and |a_ij y_i| is beyond that limit in every column j that
/// is not fixed and has an entry in the row. In a column where it is not, x_j can leave the row at
/// a slope that counts as 0. A multiplier at the limit is not beyond it. The objective can fall
/// along such a label by its curvature. Left out are the labels whose two sides are equal, the
/// rows at a side whose columns are all fixed, and the variables in no term (empty_column()).
///
/// The limit is weak_limit() (10 `optimality_tolerance` max(1, |g_j| + gradient_error), rounded up,
/// without `price_cap`), and the products are rounded down: no label that belongs to the list in
/// exact arithmetic is missing. One that is nearly beyond its limit can be too many.
/// `labels` receives them in increasing order, each once. y and z are those that
/// read_terminal_caps() has returned for `point`, with kPassed or kFailed.
void weakly_held(const TerminalPoint &point, std::span<const double> y, std::span<const double> z,
                 CapsWork &work, std::vector<Index> &labels);

/// Whether variable j has no cost, no entry in its row and column of H and none in its column of
/// the rows, exactly: a stored 0 is no entry, a NaN is one; a row j < vars of a low-rank part with
/// an entry of u or v that is not 0 is an entry. q and every row are then the same for every x_j,
/// so its label says nothing about the other variables, and along x_j the objective is constant.
/// For a variable only, and for data whose sizes have been checked (check of read_terminal_caps());
/// `hessian` stores both triangles.
[[nodiscard]] bool empty_column(const SymCsrView &hessian, std::span<const double> cost,
                                const SparseColumns &a, Index j);

/// Whether the entries of H alone show that it is positive semidefinite: every stored entry off the
/// diagonal is 0 and every one on it is finite and >= 0. False with a low-rank part (p + q > 0),
/// and false says nothing about H. For the caller's H, not a scaled one.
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
    /// and how many pivots have passed their test, or all of them where one factorization found it
    /// definite beyond its margin. -1 if none was made: H is convex or declared so, there are more
    /// labels than the limit of superbasics, the factors of the basis are updated ones, or a solve
    /// has failed.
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
/// changes by at most 10 m_j, the optimality tolerance times max(1, |its entry of c + Hx|) or the
/// price cap of the column if that is less, times 10, each side by at most the feasibility
/// tolerance times max(1, |side|), and nothing else is changed. Then x is a strict local minimizer
/// of this QP, among the variables that occur in it. That can hold in a very small neighbourhood
/// only: min y^2/2 - 20 x y + 2e-8 x with 0 <= x <= 1 and |y| <= 1 is certified at 0 and falls from
/// about x = 1e-10 on. The solver screens the prices of selected inequalities. Converting a very
/// small row price back to the subproblem's units can put it below the screening threshold. In the
/// problem as it was given the objective can still fall from x, along slopes below the tolerance.
/// Variables in no term are left aside (columns_aside): along them the objective is constant.
///
/// kDeclared: the caller's word, not tested. It says something only at a point that has passed the
/// four tests. If H is positive semidefinite, no feasible point is then better by more than the
/// tests leave open, which grows with the distance. If only H + E is, for some E with
/// |E_ij| <= u |H_ij|, add u/2 sum_ij |H_ij| far_i far_j to that, far_i being the longest way from
/// x_i to a feasible point; that can be infinite. If the word is simply wrong, a much better point
/// can exist.
///
/// kIndicated: a Cholesky factorization of the reduced Hessian over all superbasic labels and all
/// weakly held ones together, on factors of the basis made anew, passed. Either every pivot was
/// above the larger of two numbers: max(100, k + 1) u times its diagonal entry, u = 2^-53, for the
/// k-th pivot, and 10 u M sum_ij |H_ij| max_i z_i^2 (with a low-rank part of H more,
/// start_reduced_factor()), the estimated rounding error of that entry, which is z'Hz. M is the
/// estimated condition of the basis, 1 without rows; where the estimate is not finite no pivot is
/// above. Or one factorization showed by the usual error bound that the reduced Hessian as
/// computed, scaled to a unit diagonal, has no eigenvalue at or below the largest of these limits,
/// each over its diagonal entry (reduced_definite_at_once()); by rounding a pivot can miss its
/// limit even so. It is no proof: the word can stand at a point that is no minimizer, even at a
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
/// side, reduced_positive_definite and no temporary. kIndicated needs joint_pivots to be
/// joint_labels.
///
/// A basis is certified by a reading, which has a work limit (basis::BasisOptions). With the
/// default one and more than about 200 basic structurals, unless the solve was long, there is no
/// reading, and without one no kCertified.
[[nodiscard]] SecondOrder second_order(const SecondOrderEvidence &evidence);

} // namespace hven::detail::cert
