// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// column_scaling.h — the SQP engine's VARIABLE (column) scaling.
// Which file is which: this header declares and describes the rule for the column factors; the
// code (compute_column_scaling, ColumnScaledModel) is in sqp/problem_scaling.cpp, which also
// holds the automatic scaling of the problem; the solve in scaled variables is
// sqp/driver/sqp_scaled_solve.cpp.
//
// WHAT IT IS. A diagonal change of variables x = D x~, D = diag(d) > 0, computed
// once per solve from the constraint Jacobian at the start point and held fixed.
// It is the half of problem scaling that problem_scaling.h declares a
// non-goal: that layer puts the OBJECTIVE and each ROW into units and leaves the
// variables alone; this one puts the VARIABLES into units. The two compose -- the
// engine solves the column-scaled problem below and, when the row layer is on,
// row-scales THAT.
//
// THE TRANSFORMATION, exact in floating point because every d_j is a power of two
// (the power-of-the-radix rule of LAPACK's xGEEQUB): multiplying or dividing by a
// d_j changes only an exponent, so, where nothing underflows or overflows,
// x = d*(x/d) bit for bit, the box maps without rounding, and the scaled problem is
// the caller's problem reparametrized, not an approximation of it.
//
//     f~(x~)  = f(D x~)            grad f~ = D grad f
//     c~(x~)  = c(D x~)            J~      = J D          (rows are NOT touched)
//     H~      = D H D              l~ = l / d,  u~ = u / d,  x~0 = x0 / d
//
// THE MULTIPLIER MAP. The rows are not scaled, so lambda~ = lambda exactly; a bound
// price is the gradient of the Lagrangian in a coordinate, so z~ = D z, z = z~ / d.
//
// THE RULE (compute_column_scaling): RUIZ'S EQUILIBRATION (D. Ruiz, "A scaling
// algorithm to equilibrate both rows and columns norms in matrices", RAL-TR-2001-034)
// of the stacked Jacobian [Je; Ji] at the start point, in the inf-norm; ONLY THE
// COLUMN FACTORS ARE KEPT. The row factors make the column factors independent of
// each row's units (a raw 1/max_i |J_ij| column is dominated by the badly-scaled
// row); the rows' own units are the row layer's (problem_scaling.h) to set.
//
// THE NO-DATA FLOOR (2026-12, docs/notes/2026-12-scaling-degenerate-column.md). An
// entry carries a unit for its column only when it is distinguishable from the
// rounding of the row it sits in: |J_ij| > kColumnNoDataFloor * max_k |J_ik| (the
// row's largest finite entry). Below that it is "no data", exactly as a stored zero
// is, so the rule is CONTINUOUS as an entry goes to zero: a column whose entries all
// sit under the floor keeps the factor 1 whether they are 1e-14 of their row, 1e-300
// or 0. The floor is relative to the ROW, so it is invariant under the row's units
// (the row layer's business) and under Ruiz's row half.
//
// THE CONFIRMATION READ (2026-12, docs/notes/2026-12-caller-stationarity-guard.md).
// One point can show a column as small because its variable sits near a zero of the
// column's derivatives (d(x^2)/dx = 2x at x ~ 1e-10), not because of its units: above
// the no-data floor that is real data, and one sample cannot tell it from a genuinely
// small unit. When the one-point rule would install factors, the driver reads the
// Jacobians once more at column_probe_point(x) and re-runs the rule on the entrywise
// max of the two reads (abs_max_merge). A unit is a property of the variable and
// survives the second read; a near-zero of the derivative does not. The read is a
// VETO on the gate, not a second rule: when the merged read does not fire, nothing is
// installed; when it does, the one-point factors are installed unchanged (a problem
// the gate fires on for real keeps the factors it always had). One extra Jacobian
// read (`evals_values`) on a solve the one-point rule fires, none otherwise.
// A CONFIRMATION THAT CANNOT BE MADE IS A VETO TOO: no finite probe point (every direction
// overflows), a probe read that throws EvaluationError, or a probe Jacobian with a
// non-finite stored entry leaves nothing to confirm with, so nothing is installed (the
// attempted read is still charged).
//
// THE GATE. A problem is column-scaled only when the spread max_j d_j / min_j d_j of
// the factors (over columns that carry data) is at least the threshold. Below it the
// solve is the unscaled solve plus the rule's one Jacobian probe (`evals_values`).
//
// OVERFLOW. A finite bound with |l_j| / d_j > DBL_MAX (|l_j| beyond about 1.8e308 /
// factor_limit) would map to an infinite one: dropped for a negative lower or a positive
// upper bound, and on the wrong side -- a bound no point satisfies -- for a positive lower
// or a negative upper one; a start point the same size would map to a non-finite one. The
// driver therefore installs no factor set under which a wrong-side bound or the start point
// leaves the double range (SqpSolver's solve_column_scaled): such a solve runs unscaled. A
// correct-side overflow is exactly a dropped bound and keeps scaling active; a warm-start point
// that overflows is not ingested and the solve starts from x0. ColumnScaledModel itself still
// divides as stated. In the other direction d * x~ can overflow: an evaluation there throws
// EvaluationError, as at a point where the model cannot be evaluated.
//
// WHAT IS SCALED IN UNITS OF WHAT -- the contract the driver keeps
// (sqp/sqp_solver.h, SqpSolver::solve_column_scaled):
//   * The convergence test, the trust region (an l-infinity box on the step in x~,
//     i.e. |dx_j| <= d_j * radius), the funnel, SOC and restoration all run on the
//     scaled problem; restoration builds its feasibility model around it.
//   * The caller receives x, z, lambda and every terminal residual in ITS units, the
//     residuals re-measured on its own model at the returned point.
//   * A kOptimal needs, beside the scaled test, the CALLER-unit feasibility
//     <= feas_tol (sqp/driver/sqp_termination.cpp, the convergence test).

#include <optional>

#include <hven/core/types.h>
#include <hven/detail/model/absent_bound.h>
#include <hven/detail/model/nlp_model.h>

namespace hven::detail {

/// @brief The column rule's no-data floor, relative to the entry's row: 2^-40.
///
/// One evaluation of a row in double precision fixes its entries only to about
/// gamma_k = k * 2^-53 of the row's largest one, k the rounding steps the evaluation
/// takes (Higham, Accuracy and Stability of Numerical Algorithms, s3.1), and one
/// sample point cannot tell such an entry from a structural zero. 2^-40 is gamma_k
/// at k = 2^13: a generous allowance, still ~18x under the smallest genuine column
/// datum measured on the TRAIN set (SAWPATH, 1.7e-11 of its row). It is also roughly
/// where the default clamp stops (scaling_factor_max = 1e12 allows 2^39), so a
/// column that far under its rows could not have been equilibrated by kAuto anyway.
/// A fixed constant, deliberately not an option.
inline constexpr double kColumnNoDataFloor = 0x1p-40;

/// @brief The column rule's parameters. Validated where SqpOptions is validated.
struct ColumnScalingRule {
    /// Ruiz sweeps, at most. The iteration stops early once every row and column
    /// inf-norm is within `tolerance` of 1.
    Index sweeps = 10;
    /// The early-stop band on the equilibrated norms.
    double tolerance = 1e-3;
    /// Symmetric clamp: every factor in [1/factor_limit, factor_limit]. >= 1.
    double factor_limit = 1e12;
    /// The gate: the factors are installed only when their spread is >= this. 1.0
    /// installs any factors that are not all equal to 1.
    double threshold = 1e3;
    /// The no-data floor relative to the entry's row (kColumnNoDataFloor). In [0, 1);
    /// 0 is the exact-zero rule. A rule parameter so a test can name it; the driver
    /// always passes the constant.
    double no_data_floor = kColumnNoDataFloor;
};

/// @brief One solve's column factors.
///
/// Default-constructed it is the IDENTITY and reports `active == false`.
struct ColumnScaling {
    /// True when the gate fired and `cols` is installed.
    bool active = false;
    /// d, one power-of-two factor per variable; empty when inactive.
    Vec cols;
    /// max d / min d over the columns that carry Jacobian data, of the factors the
    /// rule COMPUTED -- reported whether or not the gate fired. 1.0 when no column
    /// carries data.
    double spread = 1.0;
    /// The smallest / largest computed factor over the columns that carry data; 1.0
    /// when none does.
    double col_min = 1.0;
    double col_max = 1.0;
};

/// @brief Computes the column factors of THE RULE from the start point's Jacobians.
///
/// An entry is DATA when it is finite and |J_ij| > rule.no_data_floor times its
/// row's largest finite |entry| (the banner's NO-DATA FLOOR); a stored zero never is.
/// A column with no data entry in either block keeps the factor 1 (no unit) and is
/// left out of the spread. Rows with no data entry are skipped. Non-finite entries
/// are skipped, never propagated. Each factor is
/// rounded to the nearest power of two, then clamped.
///
/// @param n     the variable count.
/// @param Je    equality Jacobian at the start point, me x n (me may be 0).
/// @param Ji    inequality Jacobian at the start point, mi x n (mi may be 0).
/// @param rule  the parameters, already validated.
/// @return the factors; `active` iff spread >= rule.threshold and some factor != 1.
/// @throws std::invalid_argument if a block's column count is not n, a 0-row block
///         included.
ColumnScaling compute_column_scaling(Index n, const SpMatRM &Je, const SpMatRM &Ji,
                                     const ColumnScalingRule &rule);

/// @brief The confirmation read's offset, relative to max(1, |x_j|): 0.1, IPOPT's
///        `point_perturbation_radius` default (its equilibration-based scaling reads its
///        Jacobians around x0 for the same reason). The banner's CONFIRMATION READ.
inline constexpr double kColumnProbeRadius = 0.1;

/// @brief The confirmation read's point: x_j + r max(1, |x_j|), or x_j - r max(1, |x_j|)
///        when the upper bound is closer than that, then projected onto [lo, up] (a fixed
///        variable stays put); a coordinate already outside its box (an unprojected start)
///        is not projected. Deterministic. A step that would overflow is taken the other way.
/// @return The point, or nullopt when some coordinate has no finite probe (both directions
///         overflow); the confirmation then cannot be made and nothing is installed.
/// @throws std::invalid_argument if the sizes differ or a coordinate of x is not finite.
std::optional<Vec> column_probe_point(const Vec &x, const Vec &lo, const Vec &up,
                                      double radius = kColumnProbeRadius);

/// @brief The entrywise max of |a| and |b| over the union of their patterns; where one
///        side is non-finite the other's value is taken (both non-finite: kept, and the
///        rule skips it).
/// @throws std::invalid_argument if the shapes differ.
SpMatRM abs_max_merge(const SpMatRM &a, const SpMatRM &b);

/// @brief Which way map_columns applies the factors: v_j d_j or v_j / d_j.
enum class ColumnMap { kTimes, kOver };

/// @brief Maps @p v by the factors @p d in place.
/// @return Whether every component of the image is finite: the one test of whether a point or a
///         multiplier can be written in the other variables.
/// @throws std::invalid_argument if the sizes differ.
[[nodiscard]] bool map_columns(Vec &v, const Vec &d, ColumnMap map);

/// @brief What map_columns answers, where the image itself is not needed. Null @p d: a solve
///        without column factors, whose image is @p v.
[[nodiscard]] bool image_is_finite(Vec v, const Vec *d, ColumnMap map);

/// @brief The caller's model seen in the scaled variables x~ = x / d.
///
/// Borrows the model (which must outlive it) and keeps the factors. Every evaluation maps
/// x~ to x = d * x~ (see the banner), calls the model, and scales what comes
/// back: the gradient by d, each Jacobian column by its d, each Hessian entry (i, j)
/// by d_i d_j -- so every returned pattern is the model's own, values only rescaled.
/// Values (f, cE, cI) are the model's, untouched. Where d * x~ is not finite the model is
/// not asked: the evaluation throws EvaluationError, as that of a model does which cannot be
/// evaluated at a point.
class ColumnScaledModel final : public NlpModel {
  public:
    /// @throws std::invalid_argument if d's size is not model.n() or any d_j is not
    ///         finite and > 0.
    ///
    /// The box is the model's as the absent-bound rule reads it at @p infinite_bound
    /// (absent_bound.h), divided by d: an absent side is an infinity and stays one.
    ColumnScaledModel(const NlpModel &model, Vec d, double infinite_bound = kDefaultInfiniteBound);

    Index n() const override { return model_.n(); }
    Index me() const override { return model_.me(); }
    Index mi() const override { return model_.mi(); }

    double eval_f(const Vec &x) const override;
    HVEN_SUPPRESS_DEPRECATED_BEGIN
    Vec eval_grad(const Vec &x) const override;
    Vec eval_ce(const Vec &x) const override;
    Vec eval_ci(const Vec &x) const override;
    SpMatRM eval_hess(const Vec &x, double obj_scale, const Vec &lambda_e,
                      const Vec &lambda_i) const override;
    SpMatRM eval_jac_e(const Vec &x) const override;
    SpMatRM eval_jac_i(const Vec &x) const override;
    HVEN_SUPPRESS_DEPRECATED_END

    void eval_grad_in_place(const Vec &x, Vec &out) const override;
    void eval_ce_in_place(const Vec &x, Vec &out) const override;
    void eval_ci_in_place(const Vec &x, Vec &out) const override;
    void eval_jac_e_in_place(const Vec &x, SpMatRM &out) const override;
    void eval_jac_i_in_place(const Vec &x, SpMatRM &out) const override;
    void eval_hess_in_place(const Vec &x, double obj_scale, const Vec &lambda_e,
                            const Vec &lambda_i, SpMatRM &out) const override;
    bool has_hessian() const override { return model_.has_hessian(); }
    /// The model's own patterns: scaling moves no coordinate.
    bool declared_patterns(SpMatRM &jac_e, SpMatRM &jac_i, SpMatRM &hess) const override {
        return model_.declared_patterns(jac_e, jac_i, hess);
    }

    const Vec &lower() const override { return lower_; }
    const Vec &upper() const override { return upper_; }
    /// The model's own start point, mapped: start_point() / d.
    Vec start_point() const override;
    void eval_values(const Vec &x, double &f, Vec &cE, Vec &cI) const override;

    /// @brief The factors.
    const Vec &factors() const noexcept { return d_; }
    /// @brief x = d * x~, the caller's point of a scaled one.
    /// @throws EvaluationError if it is not finite.
    Vec to_caller(const Vec &x_scaled) const;
    /// @brief x~ = x / d, the scaled point of a caller's one.
    Vec to_scaled(const Vec &x) const;

  private:
    void scale_columns(SpMatRM &jac) const;
    void scale_symmetric(SpMatRM &hess) const;

    const NlpModel &model_;
    Vec d_;
    Vec lower_;
    Vec upper_;
};

} // namespace hven::detail
