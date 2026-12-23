// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// reduced_unit_seam.h -- test-only point in the run over the reduced Hessian
// (src/qp/kernel/reduced_hessian_run.cpp).
//
// WHAT. every_unit_is_one leaves every column as it was solved for, so that the bound is formed in
// the numbers of the problem. The test of a pivot before a label joins keeps its units: it is a
// forecast, and no bound rests on it.
//
// WHY. What the units change, and what they must not change, is seen only beside a run without
// them.
//
// It compiles to nothing without HVEN_TESTING.

#ifdef HVEN_TESTING

namespace hven::detail::testing {

struct ReducedUnitSeam {
    static inline thread_local bool every_unit_is_one = false;
    static void reset() { every_unit_is_one = false; }
};

} // namespace hven::detail::testing

#endif // HVEN_TESTING
