// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// second_order_certificate_testing.h -- the restoration second-order check's test seam
// (ainf-fix v2; docs/testing.md, "A ninth seam"). Compiles to NOTHING unless HVEN_TESTING is
// defined, which only the hven_sqp_seam_tests executable does (it recompiles the library and
// does not link hven::hven). The knobs are read in src/sqp/globalization/
// second_order_certificate.cpp, an Apache-2.0 file this repository wrote: no deviation.

#ifdef HVEN_TESTING

namespace hven::detail::testing {

struct SecondOrderCheckSeam {
    /// Run the large (sparse) tier whatever n is.
    static inline bool force_large_tier = false;
    /// The large tier's hven::linear factorizations: 0 real; 1 report a backend failure;
    /// 2 report one perturbed pivot; 3 report no perturbation evidence (Accelerate's shape),
    /// leaving the residual check to decide; 4 make every projector solve return NaN; 5 report
    /// one perturbed pivot for a matrix with a zero on its diagonal, and only for such a one; 6
    /// report one negative pivot too few (and one positive one too many).
    static inline int sparse_fault = 0;
    /// The dense tier's LAPACK calls: 0 real; 1 the eigen-decomposition reports info 1 (no
    /// convergence); 2 its eigenvalues come back NaN; 3 the SVD reports info 1.
    static inline int dense_fault = 0;

    static void reset() {
        force_large_tier = false;
        sparse_fault = 0;
        dense_fault = 0;
    }
};

} // namespace hven::detail::testing

#endif
