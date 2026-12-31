// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The judge of feasible points for the length of one solve. The public handle makes it, has the
// engine read it and has the Problem show it every evaluation of its rows (FeasiblePointScope).
#pragma once

#include <hven/detail/model/feasible_point.h>
#include <hven/detail/model/problem_access.h>

namespace hven::detail {

/// @brief One solve's judge, given to @p engine and to @p problem for its scope and taken from
///        both on every exit, a throw included. After ProblemAccess::sqp_target or ipm_program,
///        which can build the problem's model or program anew.
template <class Engine> class FeasiblePointScope {
  public:
    FeasiblePointScope(Engine &engine, Problem &problem)
        : engine_(engine), problem_(problem),
          judge_(engine.options().common.feasibility_tol, engine.options().common.infinite_bound),
          before_(ProblemAccess::show_rows_to(problem, &judge_)) {
        engine_.set_feasible_point_judge(&judge_);
    }
    ~FeasiblePointScope() {
        ProblemAccess::show_rows_to(problem_, before_);
        engine_.set_feasible_point_judge(nullptr);
    }
    FeasiblePointScope(const FeasiblePointScope &) = delete;
    FeasiblePointScope &operator=(const FeasiblePointScope &) = delete;

  private:
    Engine &engine_;
    Problem &problem_;
    FeasiblePointJudge judge_;
    FeasiblePointJudge *before_;
};

} // namespace hven::detail
