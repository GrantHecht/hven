// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The mark that a public solve() of a solver has not returned yet.
//
// The public handle takes it through the engine's enter_public_solve(), which
// refuses a second one, before it touches any state, and holds it until the call
// leaves. It covers the building of the problem's form (which re-reads the
// model's declaration), the iterations and the solve-end trace event, so every
// place where a solve runs user code. A change of the options or of the trace
// sink is refused under it too. The engines' own `solve_in_flight_` covers the iterations alone;
// it is also set for a solve that does not come through a handle, and it is what
// a change of the callback or the hook is deferred by.
#pragma once

namespace hven::detail {

/// @brief Sets @p flag for its scope and clears it on every exit, a throw included.
class PublicSolveScope {
  public:
    explicit PublicSolveScope(bool &flag) noexcept : flag_(flag) { flag_ = true; }
    ~PublicSolveScope() { flag_ = false; }
    PublicSolveScope(const PublicSolveScope &) = delete;
    PublicSolveScope &operator=(const PublicSolveScope &) = delete;

  private:
    bool &flag_;
};

} // namespace hven::detail
