// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// reduced_unit_seam.h -- test-only point in the run over the reduced Hessian
// (src/qp/kernel/reduced_hessian_run.cpp).
//
// WHAT. every_unit_is_one leaves every column as it was solved for, so that the bound is formed in
// the numbers of the problem. The test of a pivot before a label joins then compares mixed numbers:
// those of the labels in the factor have the unit 1, that of the new label its own. It is a
// forecast, and no bound rests on it; but the solve is not in every case the one that a kernel
// without units would make. compares forms the bound a second time without units, from the same
// solutions, and counts the runs in which only one of the two has a bound. It reads the runs that
// come to the test of the eigenvalue, and none that ends before it for want of a column's bound.
// Nothing reads the second one.
//
// WHY. What the units change, and what they must not change, is seen only beside a run without
// them. That a bound is not lost by them is not proved, so it is counted.
//
// It compiles to nothing without HVEN_TESTING.

#ifdef HVEN_TESTING

#include <cstdint>

namespace hven::detail::testing {

struct ReducedUnitSeam {
    static inline thread_local bool every_unit_is_one = false;
    static inline thread_local bool compares = false;
    static inline thread_local std::int64_t lost = 0; ///< a bound without units, none with them
    static inline thread_local std::int64_t won = 0;  ///< the other way round
    static void reset() {
        every_unit_is_one = false;
        compares = false;
        lost = won = 0;
    }
};

} // namespace hven::detail::testing

#endif // HVEN_TESTING
