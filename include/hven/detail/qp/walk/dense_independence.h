// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief The walk's METRIC-FREE working-set independence test, dense path (docs/notes/
/// 2026-12-qp-independence-test-design.md, sections 4 and 5.4; stage S1).
//
// OBJECTS (design 4.1; design rev C1a). The test matrix is B = R A_{.,F0}, fixed for the solve:
// F0 the columns with lower != upper on the effective box (a fixed column is not a variable: it
// enters no norm, residual or coefficient of B -- fixed columns were never in F, so what this
// changes for them is the ROW NORMS); R divides each row by its 2-norm over F0 (an empty one by
// 1). No column scale (D = I). The members are B's equality rows and working inequality rows
// restricted to the free columns F (neither pinned nor fixed); a pin removes its column. A' =
// A_{W,F}^T is n_F x m. A candidate is a row of B restricted to F, or a pin e_j on F (pins as
// rows: certifying [A_F; e_j'] certifies the column-deleted A_{F \ j}). The INVARIANT is
// sigma_min(A_{W,F}) >= tau_sigma.
//
// FACTOR (5.4). A' = Q T with Q n_F x n_F orthogonal (explicit, the qpOASES TQ form) and T = [R; 0]
// upper trapezoidal, kept by Givens updates: a row joins (a column of A' appended), a row leaves (a
// column deleted, T re-triangularized), a pin joins (a row of A' deleted: Q's row zeroed down to
// one entry), a pin leaves (a row of A' appended). A' itself is kept EXPLICITLY: every residual and
// every singular value is read from it, so the factor's drift from orthogonality only slows c's
// convergence and never enters a certified bound. Rebuilt from A' (Householder QR) after
// kDenseIndependenceRefresh updates and at every reading.
//
// THE TEST (4.2-4.3). For candidate a: c from R c = Q_1' a, one correction step c += R^-1 Q_1' r,
// the EXPLICIT residual r = a - A'c, rho = ||r||, g = A r. With phi = 10 (n_F + m) eps (1 +
// ||c||_1) (the witness floor; unit rows):
//   s_hi = (rho + phi) / sqrt(1 + ||c||^2)                       -- rigorous (y = (-c, 1))
//   s_lo = (rho - phi - ||g|| / sigma_lo) / sqrt(1 + (||c|| + ||g|| / sigma_lo^2)^2)
//   sig_hi = min(sigma_hi, s_hi), sig_lo = dense_grow_lo(sigma_lo, s_lo) = sigma_lo s_lo /
//   hypot(sigma_lo, s_lo)
// with [sigma_lo, sigma_hi] the current set's certified bracket. Verdicts, in order (design rev
// 3.4, with T the state's target below; UNDECIDED after one re-measurement of an unmeasured
// bracket when the verdict would change were sigma_lo sigma_hi -- design rev 2 R2): DEPENDENT (s_hi
// < kDenseFloorTol: certified below the hard floor, never admitted), NEAR-DEPENDENT (s_hi < tau:
// certified below the target), INDEPENDENT (s_lo >= tau and sig_lo >= T: the candidate clears the
// target on its own and the grown set's bound clears T; in NORMAL this is sig_lo >= tau), else
// UNDECIDED. Only INDEPENDENT may join; the others carry c, the metric-free dependency
// coefficients. A reading with rho + phi <= kDenseWitnessTol is WITNESSED (dependent at rounding):
// only a witnessed reading hands an exact dependency to the Farkas path (to_dep_test's `inexact` is
// false only for it or an INDEPENDENT one).
//
// THE STATE (design rev 3.4, C3). NORMAL while sigma_lo >= tau (T = tau); DEGRADED while
// kDenseFloorTol <= sigma_lo < tau (T = kDenseFloorTol). Only a full reading that finds a
// deficiency no member can release (kStuck) or one the equality rows alone carry (kFixedPart),
// with its measured sigma_lo >= kDenseFloorTol, enters DEGRADED (instead of handing the solve to
// the default test), and so does a FORCED exit (design rev C4 E4: the degraded exchange) whose
// certified bracket lands below tau; a bracket that reaches tau again (a re-measure -- one
// re-measure follows every drop while DEGRADED -- or a certified admission) returns it to
// NORMAL.
//
// THE BRACKET. A re-measurement reads A''s singular VALUES (LAPACK dgesvd, no vectors, through
// hven::linear::dense_singular_values), +- 10 (n_F + m) eps sqrt(m) (backward stability;
// ||A'||_2 <= sqrt(m)); a set met again (exchange re-test copies, pass-over loops) is served
// from a cache of the last kDenseBracketCacheSize measured sets, matched on the exact member and
// free-column sets (design rev C7: same bracket, no SVD). An admission sets the bracket to the
// reading's [sig_lo, sig_hi]; a drop keeps sigma_lo
// (interlacing: removing a row or freeing a column never lowers sigma_min) and resets sigma_hi to 1
// (>= the smallest row norm >= sigma_min). Growth the walk did not test (a shift add, a restore) is
// read on arrival: independent, it sets the bracket like an admission; otherwise the set is marked
// UNREAD and the next pass top's reading releases members.

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include <hven/core/solver_counters.h>
#include <hven/core/types.h>
#include <hven/detail/qp/qp_problem.h>
#include <hven/detail/qp/walk/ws_independence.h>
#include <hven/detail/qp/working_set.h>
#include <hven/qp/qp_types.h>

namespace hven::detail {

/// The dense path's cap on the free-column count n_F (design 5.4: n_F^2 doubles, 18 MB).
constexpr Index kDenseIndependenceCap = 1500;
/// The census's rank tolerance (design rev 6 section 3.2's tau_R): a non-INDEPENDENT verdict whose
/// candidate lies within this distance of the row space (rho, the candidate row-normalized) is
/// counted dependent by rank, one farther out refused on conditioning alone. Read by nothing else.
constexpr double kIndepCensusRankTol = 1e-10;
/// The witness threshold tau_D (design 3.3): witnessed dependent at rho + phi <= tau_D.
constexpr double kDenseWitnessTol = 1e-10;
/// The hard floor tau_floor (design rev 3.3/C3): the working rows are never certified below it
/// (a DEPENDENT verdict, s_hi below it, is never admitted). sqrt(eps) ~ 1.5e-8 is where the
/// corrected seminormal solve stops being QR-accurate; the rule's own rounding floor in s units
/// is at most ~2.6e-10 at the dense cap. A calibration, swept with the forced exits.
constexpr double kDenseFloorTol = 1e-8;
/// The witness floor's safety factor (R-E's kDepRereadKappa).
constexpr double kDenseFloorKappa = 10.0;
/// Factor updates between two rebuilds from the explicit A'.
constexpr Index kDenseIndependenceRefresh = 128;
/// The exchange guard eps_den (design 4.5): a dependency coefficient below this multiple of eps
/// times ||c||_inf is zero (it cannot name a leaver).
constexpr double kDenseCoeffEpsFactor = 1e3;
/// The exchange guard on the multiplier jump (design 4.5, qpOASES's maxDualJump).
constexpr double kDenseDualJumpCap = 1e8;
/// The exchange's leaver support (design 4.5): a member may leave only if its scaled dependency
/// coefficient is >= kappa * ||c||_inf. MEASURED (qp-indep S1b, the 21-QP set): every leaver the
/// re-test refused carried <= 5.1e-4 ||c||_inf, every one it passed >= 5.5e-3.
constexpr double kDenseLeaverSupportKappa = 1e-3;
/// Re-tests one exchange exit may spend on the support's members, in ratio order.
constexpr Index kDenseExchangeTries = 4;
/// Measured brackets kept for reuse, by working set (exact match on members and free columns).
constexpr std::size_t kDenseBracketCacheSize = 8;
/// Design rev 2 (s1i) R1: a multiplier-sign drop is MARGINAL when its violation is below
/// eta * mu * max(1, |lambda|inf, |z|inf), mu the dual regularization (the leak scale of the
/// regularized solve). A calibration resting on one cell (ACOPP118 d0_m7); not tuned.
constexpr double kDenseMarginalDropEta = 1e2;
/// THE RE-MEASURE BUDGET (design rev 2 R2 item 3): the target trigger's re-measures per solve are
/// at most max(kDenseRemeasureBudgetMin, minors / kDenseRemeasureBudgetDiv); the floor decisions
/// (the copy test, the forced admission, the coefficient certificate) are exempt. The floor is 16
/// (S1n C; 8 before): minors / 4 starves the start of a solve (BRITGAS d0_m41 omf: the 9th
/// re-measure refused at minor 34 decided an exchange its measurement would have refused).
constexpr Index kDenseRemeasureBudgetMin = 16;
constexpr Index kDenseRemeasureBudgetDiv = 4;
/// R1's certificate reads per point (design rev 2: "bound it at 4 per point").
constexpr Index kDenseMarginalCertReads = 4;

/// THE GROWN SET'S BOUND (design rev C2, design rev 2 R2): for A with sigma_min(A) >= sigma and a
/// candidate a at distance d from A's row space over sqrt(1 + ||c||^2) >= s, sigma_min([A; a']) >=
/// sigma s / hypot(sigma, s) (>= min(sigma, s) / sqrt(2), the bound it replaces; equal to s for an
/// empty A, sigma = +inf). 0 when either argument is not positive.
double dense_grow_lo(double sigma_lo, double s_lo);

enum class IndepVerdict : std::uint8_t { kIndependent, kDependent, kNearDependent, kUndecided };

struct IndepReading {
    IndepVerdict verdict = IndepVerdict::kUndecided;
    double rho = 0.0;    // ||r||, the explicit residual of c
    double phi = 0.0;    // its rounding floor
    double c_norm = 0.0; // ||c||_2
    double s_hi = 0.0;
    double s_lo = 0.0;
    double sig_hi = 0.0; // the grown set's certified bracket on sigma_min
    double sig_lo = 0.0;
    double g_norm = 0.0; // ||A r|| with its rounding floor (the orthogonality defect of c)
    bool remeasured = false;
    bool witnessed = false; // rho + phi <= kDenseWitnessTol (dependent at rounding)
    double target = 0.0;    // T: tau (NORMAL) or kDenseFloorTol (DEGRADED) at the reading
    Vec c;                  // over the factor's columns (member order: members())
};

/// The outcome of a full reading of the working set (the entry reading, and any pass top after
/// growth that did not certify).
struct IndepSetReading {
    /// kDegraded: a kStuck or kFixedPart deficiency with the measured sigma_lo >= kDenseFloorTol;
    /// the set is held, read, DEGRADED (design rev C3), not handed to the default test.
    enum class Outcome : std::uint8_t {
        kFullRank,
        kRelease,
        kStuck,
        kFixedPart,
        kRefused,
        kDegraded
    };
    Outcome outcome = Outcome::kFullRank;
    double sigma_min = 0.0;
    RankRepair release; // kRelease: the members to release (rank_repair's release set)
};

/// The null-space EQP's reduced-Hessian order cap (design rev 5 section 7, step N1). Above it the
/// pass keeps the regularized solve (QpCounters::eqp_nullspace_order_cap). Chosen from the
/// design's cost table: re-forming Z'(H + delta I)Z costs n_F n_Z^2 + n_Z^3 / 3 flops a pass, about
/// 1.5e9 at n_F = 1500, n_Z = 1000 -- below the dense KKT arm's 5e9 at order 2500 that the design
/// judged not viable per pass -- and every order measured on the 32 cells and the 21-QP set
/// (NET3_d1m0's maximum, 948) lies under it, so the cap bounds the cost without excluding a
/// measured pass. Larger orders are step N4's (reduced-Hessian updating), not a re-formed factor's.
constexpr Index kNullspaceOrderCap = 1000;

/// The answer of DenseIndependence::solve_nullspace_eqp.
///
/// THE STEP (design rev 5, arm N): on the working set's row-normalized rows A' = Q [R; 0] =
/// [Y Z] [R; 0] (the independence test's own Householder/Givens factor, n_F x n_F Q, m x m R),
/// the proximal EQP (H_FF + delta I) x + A' lam = r, A x = b (r = -g_F - H_F,fixed x_fixed +
/// delta x_k,F; b the rows' right-hand sides less their fixed-column part) is solved as
///   x = Y w + Z p, R' w = b, (Z'(H + delta I)Z) p = Z'(r - (H + delta I) Y w), R lam = Y'(r - (H
///   + delta I) x),
/// then ONE refinement step: the same three solves on the residuals of the EXPLICIT rows (the
/// mu-free system, not Q T), added to (x, lam). x and lam come out of the same solve; no dual
/// regularization enters. The reduced Hessian is formed explicitly and factorized by hven's dense
/// symmetric-indefinite (Bunch-Kaufman) factor; its inertia is reported (`indefinite`) but not
/// acted on (the stationary point of an indefinite face is returned, as the regularized solve
/// returns it).
///
/// PRIOR ART. This is the classical null-space (variable-reduction) treatment of an active-set
/// QP step: a TQ/QR factor of the working rows gives a basis Z of their null space, the step on
/// the face comes from a factor of the reduced Hessian Z'HZ and the multipliers from the
/// triangular factor (Gill, Murray, Saunders & Wright's QPOPT user's guide: the TQ factorization
/// and the reduced-Hessian Cholesky factor of its active-set method; Gill & Wong 2015, "Methods
/// for convex and general quadratic programming", the variable-reduction/null-space mode SQIC
/// uses beside its block mode). Here the factor is the independence test's QR (which certifies
/// sigma_min of the same normalized rows, so cond(R) is what the test certified) rather than a
/// basis LU, and the one refinement step against the explicit rows follows Gould, Hribar &
/// Nocedal 2001 (fixed-precision refinement keeps a null-space step on the face).
struct NullspaceEqp {
    enum class Outcome : std::uint8_t {
        kSolved,     ///< x / lambda_e / lambda_w hold the answer
        kNotCurrent, ///< the factor does not hold ws NORMAL; nothing computed
        kOrderCap,   ///< n_Z > the order cap; nothing computed
        kSingular,   ///< the reduced Hessian is exactly singular (a zero Bunch-Kaufman pivot)
        kNonFinite   ///< a non-finite reduced Hessian, D block, or answer
    };
    Outcome outcome = Outcome::kNotCurrent;
    Index order = 0;         ///< n_Z = n_F - m (set from kOrderCap on)
    bool indefinite = false; ///< the reduced Hessian has a negative eigenvalue (kSolved only)
    Vec x;                   ///< n (pinned columns at their pinned values)
    Vec lambda_e;            ///< me
    Vec lambda_w;            ///< ws.active_ineq() order
};

class DenseIndependence {
  public:
    /// @throws std::invalid_argument If tau_sigma is not finite and > 0.
    explicit DenseIndependence(double tau_sigma);

    double tau_sigma() const { return tau_; }
    /// True once a factor of some working set is held.
    bool built() const { return built_; }
    /// The factor's working set needs a full reading (unread growth, or never read).
    bool unread() const { return unread_; }
    Index free_count() const { return nf_; }
    Index member_count() const { return m_; }
    double sigma_lo() const { return sigma_lo_; }
    /// The factor's state (design rev 3.4): DEGRADED holds a set certified only above
    /// kDenseFloorTol; the admission target T is then kDenseFloorTol.
    bool degraded() const { return degraded_; }
    double target() const { return degraded_ ? kDenseFloorTol : tau_; }
    double sigma_hi() const { return sigma_hi_; }
    /// Member k (a kEq or kRow WsMember) of the factor's column k.
    const std::vector<WsMember> &members() const { return cols_; }
    /// The explicit A' (n_F x m; rows in free_columns() order, columns in members() order).
    const Mat &explicit_rows() const { return at_; }
    /// The free columns, in A''s row order.
    const std::vector<Index> &free_columns() const { return frow_; }
    /// The test matrix's scales (computed with the first factor of the solve): the column scale
    /// D_j (1 for every column: no column equilibration, design rev C1a), the row norms of B's
    /// rows (the 2-norm over F0), and whether a row carries mass on a fixed column (else its B
    /// norm is its full-column norm).
    static constexpr double col_scale(Index) { return 1.0; }
    double row_scale(bool is_eq, Index r) const { return is_eq ? enorm_(r) : inorm_(r); }
    bool row_has_fixed_mass(bool is_eq, Index r) const {
        return (is_eq ? efix_ : ifix_)[static_cast<std::size_t>(r)] != 0;
    }

    /// Rebuilds the factor of `ws` from scratch, members in canonical order (equality rows, then
    /// ws.active_ineq()); the bracket is left unread.
    void rebuild(const QpProblem &qp, const WorkingSet &ws, QpCounters &counters);

    /// Whether sync(ws) would leave the factor NORMAL without a reading (no side effect): the
    /// factor is built on ws's size, read and not DEGRADED, and every change from it to `ws` is a
    /// drop (sigma_lo survives by interlacing) or growth an INDEPENDENT reading approved on the
    /// same intermediate set at a bracket >= tau. Growth sync would test on arrival, and a DEGRADED
    /// factor a drop might restore, read false (conservative).
    bool certifies(const WorkingSet &ws) const;

    /// Why certifies(ws) is false, for the census (QpCounters::indep_census_*); kNone exactly when
    /// it is true. The first failing condition in certifies()'s own order: the factor not built,
    /// unread since its build (kUnreadSinceBuild) or since growth that did not read INDEPENDENT on
    /// arrival (kUnreadGrowth), DEGRADED, built on another size, then the first member of `ws` the
    /// factor does not hold that no reading approved on its intermediate set at all
    /// (kUntestedGrowth) or approved only below tau (kBelowTauGrowth).
    enum class CertifyGap {
        kNone,
        kUnbuilt,
        kUnreadSinceBuild,
        kUnreadGrowth,
        kDegraded,
        kShapeMismatch,
        kUntestedGrowth,
        kBelowTauGrowth,
    };
    CertifyGap certify_gap(const WorkingSet &ws) const;

    /// Whether the factor is OF `ws` exactly (the same free columns and the same members), so Q
    /// and T are the QR of ws's own row-normalized working rows.
    bool holds(const WorkingSet &ws) const;

    /// THE NULL-SPACE EQP on the test's own factor (design rev 5, step N1). See NullspaceEqp.
    /// Never refactors: a factor that does not hold `ws` NORMAL (read, sigma_lo >= tau, m <= n_F)
    /// reports kNotCurrent and computes nothing.
    /// @throws std::invalid_argument If x_k is not of size qp.n(), ws is not of qp's sizes,
    ///         delta is negative or not finite, or order_cap is negative.
    NullspaceEqp solve_nullspace_eqp(const QpProblem &qp, const WorkingSet &ws, const Vec &x_k,
                                     double delta, Index order_cap) const;

    /// Brings the factor to `ws`: drops first (a row leaves, a pin is freed), then growth (a pin
    /// joins, a row joins). Growth approved by a preceding INDEPENDENT reading (or a forced exit's
    /// certification) sets the bracket from it; any other growth is tested on arrival
    /// (QpCounters::indep_ungated_growth) and marks the set unread unless it reads INDEPENDENT. A
    /// certified growth whose bracket lands below tau enters DEGRADED (only a forced exit's can:
    /// a voluntary one in NORMAL clears tau). A factor never built is built and marked unread.
    void sync(const QpProblem &qp, const WorkingSet &ws, QpCounters &counters);

    /// The rule on the CURRENT factor (sync first) for the candidate row `idx` of Ai (`is_ineq`) or
    /// the pin of column `idx`. Counts the verdict. An INDEPENDENT reading is recorded as approved
    /// for this candidate (sync then admits it under the reading's bracket).
    IndepReading test(const QpProblem &qp, bool is_ineq, Index idx, QpCounters &counters);

    /// The design's exchange re-test. A ROW leaver is first offered THE EXCHANGE LEMMA (design rev
    /// C4 E2(i)): for A (full row rank, sigma_min >= sigma_lo) and a = A'c + r, replacing row j by
    /// a gives sigma_min(N') >= sigma_min(A) |c_j| / sqrt(1 + ||c||^2); with the computed c, err =
    /// ||A r|| / sigma_lo^2 (+ phi) bounds its error, so sigma_lo (|c_j| - err) / sqrt(1 + (||c||
    /// + err)^2) >= tau certifies N' with no copy and no SVD (QpCounters::
    /// indep_exchange_lemma_passes; >= tau also certifies the candidate's own separation). Else
    /// (and for a pin leaver, whose lemma matrix is the pins-as-rows one sigma_lo does not bound):
    /// on a copy of the factor with the leaver released, the candidate must read INDEPENDENT. A
    /// pass is approved on this factor; the copy's measured brackets return to its cache.
    ///
    /// `floor` (THE DEGRADED EXCHANGE, design rev C4 E4a / C3 (a)-(b)): the leaver's coefficient
    /// must be CERTIFIED nonzero with the computed sign -- |c_j| > err for a row, |a_j - b_j'c| >
    /// ||b_j|| err + rounding for a pin (b_j the members on its column) -- so N' is exactly full
    /// rank and the entering multiplier sign-valid; and N' is certified only against
    /// kDenseFloorTol (the lemma's bound, else the copy's grown-set bound dense_grow_lo(sigma_lo,
    /// s_lo), after at most one re-measure of the copy when its bracket binds), with no
    /// requirement on the candidate's own separation. A certificate refused on a bracket not
    /// measured on this set re-measures it once first (design rev 2 defect 3).
    bool exchange_retest(const QpProblem &qp, bool leaver_is_ineq, Index leaver, bool is_ineq,
                         Index idx, QpCounters &counters, bool floor = false);

    /// THE DEGRADED ADMISSION (design rev C4 E4b), the add site's last exit before the honest end:
    /// the candidate (on the CURRENT factor, sync first) is admitted when it does not read
    /// DEPENDENT and the grown set's bound dense_grow_lo(sigma_lo, s_lo) is >= kDenseFloorTol
    /// (after at most one re-measure when the bracket binds). Admitted, it is approved like an
    /// INDEPENDENT reading, so sync certifies it under that bound (DEGRADED when below tau).
    bool forced_admission(const QpProblem &qp, bool is_ineq, Index idx, QpCounters &counters);

    /// Design rev 2 (s1i) defect 4, the degraded exchange's exclusions (design rev C4 E4a:
    /// "excluding those E2 already refused at tau_floor"): appends to `out` (once each) the leavers
    /// a target exchange_retest of candidate (is_ineq, idx) refused AT THE FLOOR on the current set
    /// and bracket -- its copy read DEPENDENT, or a grown-set bound below kDenseFloorTol that no
    /// re-measure of the floor mode could raise, and no lemma bound at the floor -- so the floor
    /// mode would refuse each again on this factor. Returns the number appended.
    Index floor_refused_leavers(bool is_ineq, Index idx,
                                std::vector<std::pair<bool, Index>> &out) const;

    /// The reading in dependency_test's convention for `ws` (the factor's set): v_e, v_w in
    /// ws.active_ineq() order, v_pin at the pinned columns (fixed ones included: the unscaled
    /// residual there), rho in the candidate's FULL-column units (||a - sum v_k a_k|| on F over
    /// the full-column ||a||, so the implied test's rho ||a|| ||x_F + p_F|| bounds the face value
    /// in x units); verdict kIndependent for an
    /// INDEPENDENT reading, else kDependent (a reading that is not WITNESSED sets
    /// DepTest::inexact, so no exact Farkas certificate is read from it).
    DepTest to_dep_test(const QpProblem &qp, const WorkingSet &ws, const IndepReading &r,
                        bool is_ineq, Index idx) const;

    /// The full reading of `ws` (rebuilds the factor): the bracket from A''s singular values; below
    /// tau_sigma, the null directions (right singular vectors below tau_sigma) go to
    /// rank_release_from_null. kFixedPart: a deficiency carried by the equality rows alone.
    IndepSetReading read_set(const QpProblem &qp, const WorkingSet &ws, const Vec &shift,
                             const QpOptions &opts, QpCounters &counters);

  private:
    struct Approval {
        bool is_ineq = false;
        Index idx = -1;
        double sig_lo = 0.0;
        double sig_hi = 0.0;
        std::uint64_t base = 0; // fingerprint() of the set the reading was taken on
    };
    std::uint64_t fingerprint() const;
    std::uint64_t fingerprint_without_row(Index leaver) const;
    Vec candidate(const QpProblem &qp, bool is_ineq, Index idx) const;
    IndepReading reading(const Vec &a) const;
    void classify(IndepReading &r) const;
    /// The reading's s_lo with the set's lower bound taken as @p sigma_lo (0 past the count).
    double s_lo_at(const IndepReading &r, double sigma_lo) const;
    /// THE RE-MEASURE TRIGGER (design rev 2 R2 item 2): the bracket is unmeasured on this set and
    /// the verdict would change were sigma_lo sigma_hi -- INDEPENDENT against target() (@p floor
    /// false), or the grown set's bound clearing kDenseFloorTol (@p floor: the copy test and the
    /// forced admission). Never because sigma_hi is loose in itself.
    bool remeasure_changes_verdict(const IndepReading &r, bool floor) const;
    /// After a re-measure: s_lo re-read at the new sigma_lo, then classified.
    void reread_after_remeasure(IndepReading &r) const;
    void remeasure(QpCounters &counters);
    bool cache_lookup();
    void cache_store();
    void add_column(const Vec &a, WsMember mem, QpCounters &counters);
    void delete_column(Index k, QpCounters &counters);
    void delete_free_row(Index p, QpCounters &counters);
    void add_free_row(const QpProblem &qp, Index j, QpCounters &counters);
    void refactor(QpCounters &counters);
    void compute_scaling(const QpProblem &qp);
    void settle_state(QpCounters &counters);

    double tau_;
    bool built_ = false;
    bool unread_ = true;
    bool unread_by_growth_ = false; // census only: unread_ was set by sync's untested growth
    bool measured_ = false;         // the bracket was re-measured on this exact set
    bool degraded_ = false;         // design rev 3.4's DEGRADED state
    Index nf_ = 0;
    Index m_ = 0;
    Index n_ = 0;
    Index updates_ = 0;
    double sigma_lo_ = 0.0;
    double sigma_hi_ = 1.0;
    Mat q_;                      // n_F x n_F
    Mat t_;                      // n_F x m, Q' A' (upper trapezoidal)
    Mat at_;                     // n_F x m, A' explicit
    std::vector<Index> frow_;    // A' row -> column of x
    std::vector<Index> fpos_;    // column of x -> A' row, or -1
    std::vector<WsMember> cols_; // A' column -> member
    std::vector<double> cnorm_;  // A' column -> the member row's B norm (row_scale)
    bool scaled_ = false;        // enorm_ / inorm_ computed (once per solve)
    Vec enorm_;                  // me: B's equality row norms
    Vec inorm_;                  // mi: B's inequality row norms
    std::vector<char> efix_;     // me: the row carries mass on a fixed column
    std::vector<char> ifix_;     // mi
    std::vector<Approval> approved_;
    struct CachedBracket {
        std::uint64_t fp = 0;
        std::vector<std::uint64_t> key; // sorted member and free-column codes
        double lo = 0.0;
        double hi = 0.0;
    };
    std::vector<std::uint64_t> set_key() const;
    std::vector<CachedBracket> cache_; // ring, kDenseBracketCacheSize
    struct FloorRefusal {
        std::uint64_t fp = 0;  // fingerprint() of the set
        double sigma_lo = 0.0; // its bracket when refused
        bool leaver_is_ineq = false;
        Index leaver = -1;
        bool is_ineq = false;
        Index idx = -1;
    };
    std::vector<FloorRefusal> floor_refused_; // defect 4's memo (floor_refused_leavers)
    std::size_t cache_next_ = 0;
};

} // namespace hven::detail
