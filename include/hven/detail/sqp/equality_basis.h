// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// equality_basis.h — an independent row basis of the equality Jacobian.
//
// compute() eliminates the fixed columns S = {i : l_i == u_i}, equilibrates the
// rows on the free columns F, and splits them into a retained set B and a dropped
// set D with a_r(F) = sum_k C(k, r) a_k(F) for r in D. The rank decision is the
// hven::linear backend's inertia of the shifted equilibrated Gram matrix G - t I
// at two declared shifts (factor_row_dependence() in the .cpp); D is chosen from a
// Rayleigh-Ritz null basis by pivoted Gram-Schmidt with a declared tie rule, the
// retained set is checked by a masked Gram factorization, and a split is accepted
// only when every dropped row reconstructs from B to tau_lo with |C~| <= coef_cap,
// every intermediate is finite, and the lift system K below factors with inertia
// (|B|, |D|, 0) on clean evidence and passes a probe solve; otherwise nothing is
// dropped (kUndecidable, refusal() says why). Rows empty on F are dropped with a
// zero coefficient column.
//
// THE NUMERICAL-RANK CONTRACT. The split decides NUMERICAL
// rank at declared thresholds, not exact rank. On the unit-norm rows (M, the .cpp),
// with eps the double machine epsilon (2^-52 = 2u, u the unit roundoff; so the
// default pivot_factor 20 is 40 in unit-roundoff terms), m the nonempty rows,
// t_lo = max(pivot_factor m eps, 1e-10) ||G||_inf, t_hi = gap_ratio t_lo and
// tau_lo = pivot_factor (|F| + me) eps (20 m eps and
// 20 (|F| + me) eps at the defaults, as implemented):
//   DEPENDENT   n_neg(G - t I) = k > 0 at both shifts on clean evidence, and every
//               dropped row reconstructs from B to tau_lo (1 + ||c~||_1). A row that
//               close to span(B) is dependent BY CONTRACT whether or not it is exactly
//               so: rows (1, 0), (1, delta) with delta <= tau_lo drop one row. That is
//               the contract's direction, not a defect: the QP regularizes its duals at
//               dual_mu >> tau_lo, so such a row is dependent for every subproblem hven
//               builds.
//   RETAINED    n_neg(G - t_lo I) = 0 on clean evidence: lambda_min(G) >= t_lo - eta.
//   UNDECIDABLE everything else (the counts disagree, a residual above tau_lo, a
//               coefficient above the cap, unclean evidence): nothing is dropped.
// eta is the Gram-formation plus factorization error. It is NOT bounded by a
// machine-checkable number (no practical sparse LDL^T gives one); t_lo's floor is the
// declared margin it is assumed to sit under, and the probe solve, the perturbed-pivot
// check and the reconstruction arbiter are fail-closed evidence, not a proof.
//
// THE NARROWER RETAINED MARGIN. With t_lo = max(20 m eps, 1e-10) ||G||_inf
// (eps as above), n_neg(G - t_lo I) = 0 on clean evidence gives
// lambda_min(G) >= t_lo - eta (Weyl) and kFullRank even when the t_hi count is
// positive: the RETAINED arm with the narrower margin t_lo. Measured t_hi counts on
// the full-rank collocation chain: 0/0/2/3/3 at 400/700/1000/1500/2000 intervals
// (t_lo counts 0). A chain WITH a real dependence then reads t_hi = k + 3 against
// t_lo = k and is undecidable (a known limitation; fails safe).
//
// With N = [-C; I] (rows B then D), Je(:,F)^T N = 0 and
//   lift(lambda_B)  = the minimum-norm lambda with Je(:,F)^T lambda = Je(B,F)^T lambda_B
//                     (with row units, the minimum of sum_r (u_r lambda_r)^2)
//   fold(lambda)    = lambda(B) + C lambda(D)          (fold(lift(y)) == y)
//   reduce(qp)      : Ae <- Ae(B,:), be <- be(B) + t,  t = C (I + C^T C)^-1 gamma,
//                     gamma = N^T (be - Ae d),  d = qp.lower on S and 0 elsewhere.
// With row units u_r (set_row_units; Ub, Ud those of B and D) t is instead
// Ub^2 C (Ud^2 + C^T Ub^2 C)^-1 gamma, the least-squares share in the caller's units,
// and K is formed from Cs = Ub C Ud^-1 in place of C; without units Cs = C. K's unknowns
// then carry the units, and its right-hand sides and answers are rescaled around it.
// Every (I + C^T C)^-1 is a solve with the quasidefinite K = [I_B C; C^T -I_D]
// through the hven::linear backend, with up to two steps of explicit refinement. Its
// a-posteriori forward-error ESTIMATE is ||r^||_2 + gamma_{w+1} || |K| |x^| + |b| ||_2
// (||K^-1||_2 <= 1; exact in real arithmetic), inflated outward by
// (1 + 4 (w + nk + 2) u) for its own evaluation and norm rounding (w = K's largest row
// count, nk = |B| + |D|; the derivation is at solve_k() in the .cpp); a solve is
// accepted iff the inflated estimate is <= lift_forward_tol ||b||_2, b and x the
// right-hand side and unknowns of K. C is in the units of the Je it was computed from.
// With nothing dropped every operation is the identity.

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include <hven/core/types.h>
#include <hven/detail/model/nlp_model.h>
#include <hven/detail/qp/qp_problem.h>
#include <hven/sqp/sqp_solver_types.h>

namespace hven::detail {

/// @brief A deterministic uniform value in [-1, 1] of (i, j): splitmix64, identical on every
///        platform and standard library.
double hash_uniform(std::uint64_t i, std::uint64_t j);

/// @brief Acceptance thresholds of an EqualityBasis split.
struct EqualityBasisTolerances {
    /// tau_lo = pivot_factor * (|F| + me) * eps and t_lo = max(pivot_factor * m * eps,
    /// 1e-10) * ||G||_inf, on unit-norm rows; eps = machine epsilon = 2u.
    double pivot_factor = 20.0;
    /// tau_hi = gap_ratio * tau_lo; a retained pivot in (tau_lo, tau_hi) is undecidable.
    double gap_ratio = 1e4;
    /// Largest accepted |C~| (equilibrated units) of a dropped row's reconstruction.
    /// COUPLED to lift_forward_tol: a projection through K carries a
    /// relative uncertainty of about ||C|| u, so near the cap (||C|| ~ 1e8) it is
    /// ~1e-8 and the projection refuses (EqualityBasis.T4). If any real problem refuses there,
    /// lower this to 1e6 as a declared change. The cap bounds C. With row units K is made of
    /// Ub C Ud^-1, which it does not bound.
    double coef_cap = 1e8;
    /// A lift or projection solve with K is accepted iff its inflated a-posteriori
    /// estimate is <= this * ||rhs||_2 (the header note). Coupled to coef_cap (above):
    /// the ratio lift_forward_tol / (coef_cap u) ~ 0.9 sets where projections refuse.
    double lift_forward_tol = 1e-8;
    /// The certificate factorizations' static pivot perturbation exponent
    /// (SymmetricFactor::Options::pivot_perturbation_exponent; Pardiso iparm[9]). Any perturbed
    /// or zero pivot refuses the split, so this sets only how small a pivot is refused.
    int gram_pivot_perturb_exp = 13;
};

enum class EqualityBasisVerdict {
    kNotComputed, ///< compute() has not run; the basis is the identity.
    kFullRank,    ///< Nothing dropped; every retained pivot clears the gap.
    kReduced,     ///< At least one row dropped.
    kUndecidable, ///< A check failed (see EqualityBasisRefusal); nothing dropped.
};

/// @brief Why a split is kUndecidable.
///
/// The values are the public report's own (SqpEqualityBasisReport::last_refusal). In detail:
/// - kSpectrum: no gap (the counts at the two shifts differ), the retained set failed its
///   certificate, or a reconstruction or coefficient-cap failure.
/// - kNonFinite: a norm, scaled entry, coefficient or Gram value was not finite.
/// - kLift: K (header) = [I Cs; Cs^T -I] failed to factor with inertia (|B|, |D|, 0) on clean
///   evidence, or a probe solve failed its forward-error estimate.
/// - kCertificate: a certificate factorization's evidence was not clean: a backend error, an
///   unobserved inertia, a zero or perturbed pivot, or a probe solve above its backward-error
///   bound.
/// - kSubspace: the null-basis iteration did not confirm the certified count, or its dense block
///   would exceed the size cap.
/// - kFill: the Gram matrix would be too dense to form.
using EqualityBasisRefusal = SqpEqualityBasisRefusal;

/// @brief Where a dropped row's combination gap sits.
enum class EqualityGapBand {
    kNoise,        ///< |g| <= 10 eps (|w_r| + sum |C| |w_k|).
    kFeasible,     ///< |g| <= feas_tol (1 + ||C(:,r)||_1).
    kInconsistent, ///< Neither: no point satisfies the group to feas_tol.
    kNonFinite,    ///< The gap is not finite; it is evidence of nothing.
};

class EqualityBasis {
  public:
    EqualityBasis();
    ~EqualityBasis();
    EqualityBasis(EqualityBasis &&) noexcept;
    EqualityBasis &operator=(EqualityBasis &&) noexcept;
    EqualityBasis(const EqualityBasis &) = delete;
    EqualityBasis &operator=(const EqualityBasis &) = delete;

    /// @brief Computes the split of Je's rows.
    /// @throws std::invalid_argument On a size mismatch among Je, lower and upper, or between
    ///         Je and the row units.
    /// @throws BackendError When the backend fails for another reason than the rows' numbers; the
    ///         split is then the one it was. Numbers it cannot factorize refuse the split instead.
    void compute(const SpMatRM &Je, const Vec &lower, const Vec &upper,
                 const EqualityBasisTolerances &tol = {});

    /// @brief Returns to the identity basis over `me` rows (verdict kNotComputed).
    void reset(Index me);

    /// @brief Sets the row units, min(1, r_i) of every row of Je, r_i the solve's row factors;
    ///        empty (the default): 1 for every row. They weight the share and the lift of every
    ///        later compute(), until reset() or refuse() empties them.
    void set_row_units(const Vec &units);

    /// @brief Refuses the split of @p Je for @p why without computing it: the identity basis over
    ///        its rows, verdict kUndecidable, jacobian_hash() that of @p Je.
    void refuse(const SpMatRM &Je, EqualityBasisRefusal why);

    EqualityBasisVerdict verdict() const;
    EqualityBasisRefusal refusal() const;
    /// True iff at least one row is dropped.
    bool reduces() const;
    Index me() const;
    const std::vector<Index> &retained() const;
    const std::vector<Index> &dropped() const;
    /// |B| x |D|, column-major.
    const Eigen::SparseMatrix<double> &coefficients() const;
    double tau_lo() const;
    double tau_hi() const;
    /// sqrt(t_hi), or sqrt(t_lo) when full rank was certified only at t_lo: the declared
    /// floor (to within eta, the header's contract) on sigma_min of the retained
    /// equilibrated rows (+inf when no certificate was reached).
    double min_retained_pivot() const;
    /// Numeric factorizations of the Gram matrix the last compute() ran (1 on the fast path).
    Index gram_factorizations() const;
    /// Perturbed pivots the backend reported, summed over those factorizations (any
    /// nonzero refuses the split with kCertificate).
    Index gram_perturbed_pivots() const;
    /// Those factorizations whose backend reported no perturbed-pivot count. One of order 1 is
    /// dense, perturbs no pivot and is not counted here.
    Index gram_perturbation_unobserved() const;
    /// n_neg(G - t_hi I) and n_neg(G - t_lo I) on clean evidence (-1 when not reached).
    Index deficiency_hi() const;
    Index deficiency_lo() const;
    /// The certificate's shifts t_lo and t_hi, eigenvalue units of G (NaN when not formed).
    double shift_lo() const;
    double shift_hi() const;
    /// Largest accepted backward residual, equilibrated units.
    double max_backward_residual() const;
    /// Largest |C~| over the dropped rows, equilibrated units.
    double max_coefficient() const;
    /// Hash of the pattern and values of the Je compute() read.
    std::uint64_t jacobian_hash() const;

    /// @brief FNV-1a over Je's shape, pattern and values.
    static std::uint64_t hash_jacobian(const SpMatRM &Je);

    /// @brief Whether every dropped row still reconstructs from B at Je's values
    ///        with the stored coefficients, to the compute-time tolerance.
    bool verify(const SpMatRM &Je) const;

    /// @brief The combination gaps g = N^T w, w = ce + Je d with d = (l - x) on S (l as
    ///        passed to compute()), and their bands at `feas_tol`. Both sized |D|.
    ///        On a scaled solve @p row_units holds min(1, r_i) of every row of Je, and row i may
    ///        then be off by feas_tol times its unit; null or empty: by feas_tol.
    void read_gaps(const Vec &ce, const SpMatRM &Je, const Vec &x, double feas_tol, Vec &gap,
                   std::vector<EqualityGapBand> &band, const Vec *row_units = nullptr) const;

    /// @brief The row indices, column indices and value bytes of Je on dropped row j
    ///        and its support rows in B; equal bytes mean identical values.
    std::vector<unsigned char> group_bytes(const SpMatRM &Je, Index j) const;
    /// @brief The free columns Je's dropped row j and its support rows touch, increasing.
    std::vector<Index> group_free_columns(const SpMatRM &Je, Index j) const;
    /// @brief FNV-1a of group_bytes(Je, j).
    std::uint64_t group_hash(const SpMatRM &Je, Index j) const;

    /// @brief Restricts qp's equality block to B with the projected rhs (header).
    /// @param forward_bound When non-null, receives the projection's inflated
    ///        forward-error estimate (0 when nothing is dropped).
    /// @return False, with qp untouched, when the projection solve fails its check.
    /// @throws std::invalid_argument When qp.me() or qp.n() disagree with the basis.
    bool reduce(QpProblem &qp, double *forward_bound = nullptr) const;

    /// @brief t = C (I + C^T C)^-1 gamma, |B|, through K (with row units: the header).
    /// @param forward_bound When non-null, receives the solve's inflated a-posteriori
    ///        forward-error estimate (the header note). It is the estimate for K's unknowns,
    ///        which carry the row units: `t` is rescaled from them, the estimate is not. In the
    ///        solver only the accept test of the solve reads it.
    /// @return False when the solve fails its estimate or is not finite; `t` is then the refused
    ///         answer, or zero (|B| entries, the estimate +inf) when `gamma` has no finite norm.
    bool project_rhs(const Vec &gamma, Vec &t, double *forward_bound = nullptr) const;
    /// @brief |B| -> me, minimum norm (header), through K; lambda(B) = lambda_B - C w.
    /// @param forward_bound When non-null, receives the K solve's inflated a-posteriori
    ///        forward-error estimate, for K's unknowns as in project_rhs(): `out` is rescaled
    ///        from them, the estimate is not.
    /// @return False when the solve fails its estimate; `out` is then the zero-scatter
    ///         lift (lambda_B on B, 0 on D), which satisfies the same identity.
    bool lift(const Vec &lambda_B, Vec &out, double *forward_bound = nullptr) const;
    /// @brief me -> |B| (header).
    Vec fold(const Vec &lambda) const;

    /// @brief be(B) + t for a full-size rhs `be` of the system Ae d = be whose fixed
    ///        columns sit at d = `lower` (the same map reduce() applies).
    /// @param forward_bound When non-null, receives project_rhs()'s estimate.
    /// @return False when project_rhs() does.
    bool reduce_rhs(const Vec &be, const SpMatRM &Ae, const Vec &lower, Vec &out,
                    double *forward_bound = nullptr) const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

/// @brief The wrapped model with its equality block restricted to `rows`
///        (increasing); multipliers of the omitted rows are zero in the Hessian.
///        Holds a reference: the wrapped model must outlive it.
class EqualityRowSubsetModel final : public NlpModel {
  public:
    /// @throws std::invalid_argument On a row outside [0, model.me()) or out of order.
    EqualityRowSubsetModel(const NlpModel &model, std::vector<Index> rows);

    Index n() const override;
    Index me() const override;
    Index mi() const override;
    double eval_f(const Vec &x) const override;
    Vec eval_grad(const Vec &x) const override;
    Vec eval_ce(const Vec &x) const override;
    Vec eval_ci(const Vec &x) const override;
    SpMatRM eval_hess(const Vec &x, double obj_scale, const Vec &lambda_e,
                      const Vec &lambda_i) const override;
    SpMatRM eval_jac_e(const Vec &x) const override;
    SpMatRM eval_jac_i(const Vec &x) const override;
    void eval_grad_in_place(const Vec &x, Vec &out) const override;
    void eval_ce_in_place(const Vec &x, Vec &out) const override;
    void eval_ci_in_place(const Vec &x, Vec &out) const override;
    void eval_jac_e_in_place(const Vec &x, SpMatRM &out) const override;
    void eval_jac_i_in_place(const Vec &x, SpMatRM &out) const override;
    void eval_hess_in_place(const Vec &x, double obj_scale, const Vec &lambda_e,
                            const Vec &lambda_i, SpMatRM &out) const override;
    bool has_hessian() const override { return model_.has_hessian(); }
    /// The model's patterns, the equality block restricted to the kept rows.
    bool declared_patterns(SpMatRM &jac_e, SpMatRM &jac_i, SpMatRM &hess) const override;
    const Vec &lower() const override;
    const Vec &upper() const override;
    Vec start_point() const override;

    /// @brief The rows of a full-size vector or matrix that this model keeps.
    Vec restrict(const Vec &full) const;
    SpMatRM restrict(const SpMatRM &full) const;
    /// @brief @p kept, one entry for each kept row, over every row of the model; 0 on the others.
    /// @throws std::invalid_argument On another size of @p kept.
    Vec over_every_row(const Vec &kept) const;
    /// @brief The values of EVERY equality row at @p x, which this model evaluates to keep some of
    ///        them, where they were evaluated at that very x since the last call; else none. Drops
    ///        what is held, so that only the evaluations between two calls are.
    std::optional<Vec> take_every_row_at(const Vec &x) const;

  private:
    struct Evaluated {
        Vec x, ce;
    };
    const NlpModel &model_;
    std::vector<Index> rows_;
    mutable std::vector<Evaluated> evaluated_;
};

/// A dropped row's gradient is NEGLIGIBLE when its linear reach over the scale of the motion is
/// at most this fraction of the row's own value (equality_row_is_negligible).
inline constexpr double kEqualityRowNegligibleReach = 1e-10;
/// The coordinate-scale floor of that reach: one unit of the engine's column metric.
inline constexpr double kEqualityRowCoordinateFloor = 1.0;

/// @brief NEGLIGIBLE ROWS ARE NOT EVIDENCE. Byte-identical Jacobian
/// values at two iterates suggest a group is affine only when the values say something: a row
/// whose gradient vanishes (FLETCHER's two zero rows, stationary on a manifold the step
/// preserves) or is negligible is the same at both readings whatever its curvature, so its
/// persistent gap says nothing about affinity. True iff
///
///     sum_{i in free_cols, i in row r} |dc_r/dx_i| (|x_i| + |x_i - x'_i| + 1)
///         <= kEqualityRowNegligibleReach |c_r(x)|,
///
/// x' = @p x_first, the evidence's first reading (a mis-sized x_first contributes no motion),
/// and the 1 the coordinate-scale floor (kEqualityRowCoordinateFloor, one unit of the engine's
/// column metric): the change the row's linearization can produce over steps the size of the
/// iterate, of the motion between the readings and of one column unit, against the row's own
/// value. WHAT IT CLAIMS: the row's gradient is negligible at the scale of the engine's columns
/// -- not merely "unexcited" by the observed motion: a coordinate at x_i = x'_i = 0 still counts
/// its derivative through the floor (review N11: c = 1 + x1 at x1 = 0 is not negligible).
/// Invariant under a scaling of the row (both sides scale); column scaling enters only through
/// the engine's column metric, which the floor is expressed in. An identically zero row is
/// negligible at any threshold; a row of value 0 is negligible only if its gradient is 0 too.
/// @param free_cols Sorted column indices the reach is taken over (the group's free columns).
/// @throws std::invalid_argument if r is not a row of @p Je, or @p ce / @p x mis-sized.
bool equality_row_is_negligible(const SpMatRM &Je, const Vec &ce, Index r, const Vec &x,
                                const Vec &x_first, const std::vector<Index> &free_cols);

} // namespace hven::detail
