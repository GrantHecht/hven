// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// reduced_reuse_seam.h -- test-only point in the runs over the reduced Hessian
// (src/qp/kernel/reduced_hessian_run.cpp, reduced_start.cpp).
//
// WHAT. Whatever takes something from ReducedReuse is made a second time from nothing, with the
// same factors, and compared bit by bit; a difference throws std::logic_error. The solves of the
// second time are taken off the credit, so that no decision sees them; they do show in
// BasisCounters::solves. `off` makes every run as if nothing were kept.
//
// WHY. A kept number that belongs to other factors is as a rule a good one still, and no result
// need show it.
//
// It compiles to nothing without HVEN_TESTING. While a test gives the solves other answers
// (BasisFactorSeam::on_solve) nothing is compared: the second time would have others again.
// `start_entries`, when not 0, stands in start_limit() for its 13,500,000 entries.

#ifdef HVEN_TESTING

#include <cstddef>
#include <cstdint>

namespace hven::detail::testing {

struct ReducedReuseSeam {
    static inline thread_local bool off = false;
    static inline thread_local bool refuse_whole = false; ///< a factor formed at once counts as
                                                          ///< refused
    static inline thread_local bool compares = true;
    static inline thread_local std::int64_t compared = 0; ///< runs, and columns of a first choice
    static inline thread_local std::size_t start_entries = 0; ///< not 0: instead of 13,500,000 in
                                                              ///< start_limit()
    static void reset() {
        off = false;
        refuse_whole = false;
        compares = true;
        compared = 0;
        start_entries = 0;
    }
};

} // namespace hven::detail::testing

#endif // HVEN_TESTING
