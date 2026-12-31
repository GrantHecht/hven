// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// feasible_point.h -- whether a point that was evaluated meets every row and bound of a problem.
// It depends on no engine. Defined in src/model/feasible_point.cpp.
//
// THE JUDGE IS SHOWN THE VALUES WHERE THEY ARRIVE, once for each evaluation: by NlpProblemModel as
// an Nlp's eval_g returns; by NonLinearProgram, for a problem stated by pieces, as an assembly has
// formed the rows; and, for an internal NlpModel, whose two blocks of rows are asked for
// separately, by FeasiblePointWitness put round it. An engine holds no call of its own.

#include <optional>

#include <hven/core/compiler.h>
#include <hven/core/errors.h>
#include <hven/core/types.h>
#include <hven/detail/model/absent_bound.h>
#include <hven/detail/model/nlp_model.h>

namespace hven::detail {

/// @brief WHETHER SOME POINT THAT WAS SHOWN TO IT MEETS EVERY ROW AND EVERY BOUND within the
///        tolerance, everything in the caller's units. A value that is not finite fails. Once such
///        a point is held nothing is tested any more. One per solve; called by one thread.
class FeasiblePointJudge {
  public:
    explicit FeasiblePointJudge(double tol, double infinite_bound)
        : tol_(tol), infinite_bound_(infinite_bound) {}

    bool held() const noexcept { return held_; }
    /// @brief One whole evaluation: the rows at @p x, as c_E = 0 and c_I <= 0, and the bounds x
    ///        is to lie in.
    void read(ConstVecRef x, ConstVecRef lower, ConstVecRef upper, ConstVecRef ce, ConstVecRef ci);
    /// @brief The same for a caller that has tested the rows itself, one by one, and found every
    ///        one of them to hold at @p x: only the bounds are left.
    void rows_hold_at(ConstVecRef x, ConstVecRef lower, ConstVecRef upper);

    bool equality_holds(double c) const noexcept;
    bool inequality_holds(double c) const noexcept;
    // Each leaves at the first entry that fails.
    bool equalities_hold(ConstVecRef ce) const;
    bool inequalities_hold(ConstVecRef ci) const;
    bool bounds_hold(ConstVecRef x, ConstVecRef lower, ConstVecRef upper) const;

  private:
    double tol_;
    double infinite_bound_;
    bool held_ = false;
};

/// @brief AN INTERNAL MODEL WITH THE JUDGE'S EAR ON IT: it forwards the model unchanged and shows
///        the judge every point at which both blocks of rows were read and both held, in either
///        order; a block without rows counts as read. A point of which only one block was read
///        does not count. Holds references: the model must outlive it.
class FeasiblePointWitness final : public NlpModel {
  public:
    explicit FeasiblePointWitness(const NlpModel &model) : model_(model) {}

    /// @brief The judge every point is shown to from here on; null ends it. A new judge is told
    ///        nothing of what was read before. Returns the judge there was.
    FeasiblePointJudge *show_rows_to(FeasiblePointJudge *judge) const noexcept;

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
    void note_e(const Vec &x, const Vec &c) const;
    void note_i(const Vec &x, const Vec &c) const;

    const NlpModel &model_;
    mutable FeasiblePointJudge *judge_ = nullptr;
    mutable Vec e_at_, i_at_; // the last point at which that block held; empty: none
};

} // namespace hven::detail
