// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// feasible_point.h -- whether a point that was evaluated meets every row and bound of a model.
// It depends on nothing of the SQP engine. Defined in src/model/feasible_point.cpp.

#include <optional>

#include <hven/core/compiler.h>
#include <hven/core/errors.h>
#include <hven/core/types.h>
#include <hven/detail/model/nlp_model.h>

namespace hven::detail {

/// @brief WHETHER SOME POINT THAT WAS SHOWN TO IT MEETS EVERY ROW AND EVERY BOUND within the
///        tolerance. Rows in the caller's units; x and the bounds in the solver's, with the factor
///        of each variable. A value that is not finite fails. Once such a point is held nothing is
///        tested any more. Holds references: all arguments must outlive its use.
class FeasiblePointJudge {
  public:
    /// @param column_units The factor from a variable of the solve to the caller's, or null.
    FeasiblePointJudge(const Vec &lower, const Vec &upper, const Vec *column_units, double tol);

    bool held() const noexcept { return held_; }
    /// @brief One whole evaluation: the rows at @p x.
    void read(const Vec &x, const Vec &ce, const Vec &ci);
    /// @brief The rows at @p x are judged already: only the bounds are left.
    void note(const Vec &x, bool rows_hold);

    // Each leaves at the first entry that fails.
    bool equalities_hold(const Vec &ce) const;
    bool inequalities_hold(const Vec &ci) const;
    bool bounds_hold(const Vec &x) const;

  private:
    const Vec &lower_;
    const Vec &upper_;
    const Vec *column_units_;
    double tol_;
    bool held_ = false;
};

/// @brief THE ROWS A RESTORATION PHASE READ. The phase's sub-solve measures the wrapper, whose
///        rows carry slacks and, under a reduced equality basis, leave the dependent rows out.
///        This forwards the model to the phase unchanged and hands every point at which both
///        blocks of rows were evaluated to the judge, trial points included. It also notes whether
///        the rows were within the tolerance where the phase last evaluated them. Holds
///        references: all arguments must outlive it.
///
/// ONE POINT IS ENOUGH. Where a phase reads an iterate that it has just accepted, no rows were
/// evaluated at another point since: a trial, a corrected trial or a trial with reset slacks is
/// evaluated and then committed, and only derivatives follow. The answer does not depend on that
/// order: rows that were last evaluated elsewhere, or never, are evaluated once at the iterate. A
/// phase whose equality rows are all set aside needs it; a phase that kept to the order for every
/// other row costs nothing more. Nor does a step that is undone after the iterate it led to was
/// read: the answer before the last one is kept, and the phase is back at that point.
class FeasiblePointWitness final : public NlpModel {
  public:
    /// @param judge The judge of the solve, whose box is in the variables of @p model.
    FeasiblePointWitness(const NlpModel &model, FeasiblePointJudge &judge);

    /// @brief Whether every row and bound of the model holds at @p x within the tolerance, in the
    ///        caller's units. Asked again at the same point it gives the same answer.
    /// @param evaluations Goes up by one if the model had to be asked for rows at @p x.
    bool holds(const Vec &x, Index &evaluations) const;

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
    void eval_values(const Vec &x, double &f, Vec &cE, Vec &cI) const override;
    bool has_hessian() const override;
    bool declared_patterns(SpMatRM &jac_e, SpMatRM &jac_i, SpMatRM &hess) const override;
    const Vec &lower() const override;
    const Vec &upper() const override;
    Index absent_bounds() const override;
    std::optional<double> source_infinite_bound() const override;
    Vec start_point() const override;

  private:
    struct Reading {
        Vec at;
        bool within = false;
    };
    void note_e(const Vec &x, const Vec &c) const;
    void note_i(const Vec &x, const Vec &c) const;
    void judge_point(const Vec &x) const;

    const NlpModel &model_;
    FeasiblePointJudge &judge_;
    mutable Reading e_, i_;                // the last evaluation of each block
    mutable Reading asked_, asked_before_; // the last two answers of holds(), the last first
};

} // namespace hven::detail
