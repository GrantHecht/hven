// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// LAPACKE-compatible shim over Apple Accelerate's f77 LAPACK.
//
// Apple Accelerate does not ship LAPACKE: its LAPACK is the classic
// Fortran-ABI interface (trailing-underscore symbols, scalar arguments by
// pointer) with no automatic workspace sizing, so `dsytrf_` needs the
// caller-side workspace query (`lwork = -1`, read back `work[0]`) that
// `LAPACKE_dsytrf` performs internally on MKL. This header implements ONLY
// the entry points two call sites use, column-major layout only:
// `LAPACKE_dsytrf`/`LAPACKE_dsytrs_work` for `DenseSymmetricFactor`
// (dense_symmetric_factor.cpp; `LAPACKE_dsytrs` stays for the Accelerate
// probes, test_accelerate_probes.cpp), and the caller-workspace
// `LAPACKE_dsytrf_work`/`LAPACKE_dsytrs_work` and their rook forms
// `LAPACKE_dsytrf_rook_work`/`LAPACKE_dsytrs_rook_work`/
// `LAPACKE_dsycon_rook_work` for the dense arm (dense_session.cpp; LAPACKE has
// no dsycon_rook, so the MKL side wraps the Fortran entry there), and
// `LAPACKE_dsyev`/`LAPACKE_dgesvd` for the dense spectral helper (dense_spectral.cpp) and
// `LAPACKE_dpotrf` for dense_cholesky.cpp.
// No call site needs `#ifdef` branching in its factor/solve logic once these names
// resolve, whether to MKL's own LAPACKE header or to this shim.
//
// hven's build defines ACCELERATE_NEW_LAPACK project-wide on Apple, next to
// USE_ACCELERATE_SPARSE (cmake/hven_sparse_backend.cmake). It selects
// Apple's non-deprecated, const-correct f77 LAPACK declarations from
// <Accelerate/Accelerate.h> -- in particular, `dsytrs_`'s `a` parameter as
// `const double *` and the `__LAPACK_int` spelling `lapack_int` aliases
// below. Without it, Accelerate.h resolves to the legacy declarations
// instead, which are not const-correct and do not provide `__LAPACK_int`;
// the #ifndef guard immediately below turns that mismatch into a
// compile-time diagnostic here rather than a confusing error at the first
// call site.
//
// All of them follow LAPACKE's error-code contract (0 success, -i illegal
// argument i, +i exact zero pivot at i) and never print or throw; the two
// call sites fold nonzero info values into thrown exceptions or a reported
// fallback, which is where hven's error-handling rules are satisfied.

#ifndef ACCELERATE_NEW_LAPACK
#error "lapacke_shim.h requires ACCELERATE_NEW_LAPACK (see cmake/hven_sparse_backend.cmake)"
#endif

#include <algorithm>
#include <limits>
#include <type_traits>
#include <vector>

#include <Accelerate/Accelerate.h>

// LAPACKE's layout constants, guarded rather than assumed unowned: if a
// future Accelerate release ever ships its own LAPACKE (making this shim
// unnecessary), these would already be defined and the guard just keeps a
// same-named definition from producing a redefinition error in the
// meantime. LAPACK_ROW_MAJOR is defined for LAPACKE parity; this shim only
// ever calls with LAPACK_COL_MAJOR.
#ifndef LAPACK_ROW_MAJOR
#define LAPACK_ROW_MAJOR 101
#endif
#ifndef LAPACK_COL_MAJOR
#define LAPACK_COL_MAJOR 102
#endif

namespace hven::linear::detail {

using lapack_int = __LAPACK_int;

// dense_symmetric_factor.cpp passes ipiv_.data() (a std::vector<int>,
// mandated by DenseSymmetricFactor's frozen public surface) directly as a
// lapack_int* argument to LAPACKE_dsytrf/LAPACKE_dsytrs_work below -- a raw
// pointer conversion that is only well-formed when lapack_int IS int (not
// merely same-sized), since no implicit pointer conversion exists between
// distinct same-size types. The LP64 Accelerate LAPACK interface (the
// default; ACCELERATE_LAPACK_ILP64 not enabled) satisfies this on every
// macOS CI compile. This assert keeps a future interface change loud
// instead of allowing silent corruption.
static_assert(std::is_same_v<lapack_int, int>,
              "lapacke_shim.h requires the LP64 Accelerate LAPACK interface "
              "(__LAPACK_int == int); ACCELERATE_LAPACK_ILP64 is not supported here.");

inline lapack_int LAPACKE_dsytrf(int matrix_layout, char uplo, lapack_int n, double *a,
                                 lapack_int lda, lapack_int *ipiv) {
    if (matrix_layout != LAPACK_COL_MAJOR) {
        return -1; // LAPACKE convention: argument 1 (matrix_layout) is illegal
    }
    if (n == 0) {
        return 0;
    }
    lapack_int info = 0;
    // Workspace query: lwork = -1 asks dsytrf_ to report the optimal size in
    // work[0] without factorizing.
    double work_query = 0.0;
    lapack_int lwork = -1;
    dsytrf_(&uplo, &n, a, &lda, ipiv, &work_query, &lwork, &info);
    if (info != 0) {
        return info;
    }
    // Clamp before narrowing double -> lapack_int: a query beyond INT_MAX
    // would wrap. Unreachable at this component's small-matrix sizes,
    // guarded anyway.
    const double query_max = static_cast<double>(std::numeric_limits<lapack_int>::max());
    lwork = static_cast<lapack_int>(std::min(work_query, query_max));
    if (lwork < 1) {
        lwork = 1;
    }
    std::vector<double> work(static_cast<std::size_t>(lwork));
    dsytrf_(&uplo, &n, a, &lda, ipiv, work.data(), &lwork, &info);
    return info;
}

inline lapack_int LAPACKE_dsytrs(int matrix_layout, char uplo, lapack_int n, lapack_int nrhs,
                                 const double *a, lapack_int lda, const lapack_int *ipiv, double *b,
                                 lapack_int ldb) {
    if (matrix_layout != LAPACK_COL_MAJOR) {
        return -1; // LAPACKE convention: argument 1 (matrix_layout) is illegal
    }
    lapack_int info = 0;
    dsytrs_(&uplo, &n, &nrhs, a, &lda, ipiv, b, &ldb, &info);
    return info;
}

// The caller-workspace forms the dense arm (dense_session.cpp) uses, so its
// factorize() and solve() allocate nothing. The same names and signatures as
// MKL's LAPACKE: lwork == -1 is the workspace query (the optimal size in
// work[0]); column-major only.
inline lapack_int LAPACKE_dsytrf_work(int matrix_layout, char uplo, lapack_int n, double *a,
                                      lapack_int lda, lapack_int *ipiv, double *work,
                                      lapack_int lwork) {
    if (matrix_layout != LAPACK_COL_MAJOR) {
        return -1;
    }
    lapack_int info = 0;
    dsytrf_(&uplo, &n, a, &lda, ipiv, work, &lwork, &info);
    return info;
}

inline lapack_int LAPACKE_dsytrs_work(int matrix_layout, char uplo, lapack_int n, lapack_int nrhs,
                                      const double *a, lapack_int lda, const lapack_int *ipiv,
                                      double *b, lapack_int ldb) {
    if (matrix_layout != LAPACK_COL_MAJOR) {
        return -1;
    }
    lapack_int info = 0;
    dsytrs_(&uplo, &n, &nrhs, a, &lda, ipiv, b, &ldb, &info);
    return info;
}

// DenseSingularPolicy::kReport's rook factorization (dense_session.cpp).
inline lapack_int LAPACKE_dsytrf_rook_work(int matrix_layout, char uplo, lapack_int n, double *a,
                                           lapack_int lda, lapack_int *ipiv, double *work,
                                           lapack_int lwork) {
    if (matrix_layout != LAPACK_COL_MAJOR) {
        return -1;
    }
    lapack_int info = 0;
    dsytrf_rook_(&uplo, &n, a, &lda, ipiv, work, &lwork, &info);
    return info;
}

inline lapack_int LAPACKE_dsytrs_rook_work(int matrix_layout, char uplo, lapack_int n,
                                           lapack_int nrhs, const double *a, lapack_int lda,
                                           const lapack_int *ipiv, double *b, lapack_int ldb) {
    if (matrix_layout != LAPACK_COL_MAJOR) {
        return -1;
    }
    lapack_int info = 0;
    dsytrs_rook_(&uplo, &n, &nrhs, a, &lda, ipiv, b, &ldb, &info);
    return info;
}

inline lapack_int LAPACKE_dsycon_rook_work(int matrix_layout, char uplo, lapack_int n,
                                           const double *a, lapack_int lda, const lapack_int *ipiv,
                                           double anorm, double *rcond, double *work,
                                           lapack_int *iwork) {
    if (matrix_layout != LAPACK_COL_MAJOR) {
        return -1;
    }
    lapack_int info = 0;
    dsycon_rook_(&uplo, &n, a, &lda, ipiv, &anorm, rcond, work, iwork, &info);
    return info;
}

// The dense spectral helper's two entry points (dense_spectral.cpp, ainf-fix v2): the full
// symmetric eigen-decomposition and the singular value decomposition with right singular
// vectors, MKL LAPACKE's names and signatures, column-major only, workspace queried here as
// LAPACKE does internally. `superb` (dgesvd's unconverged superdiagonal) is not filled: the
// one caller reads only the info code.
inline lapack_int LAPACKE_dsyev(int matrix_layout, char jobz, char uplo, lapack_int n, double *a,
                                lapack_int lda, double *w) {
    if (matrix_layout != LAPACK_COL_MAJOR) {
        return -1;
    }
    if (n == 0) {
        return 0;
    }
    lapack_int info = 0;
    double work_query = 0.0;
    lapack_int lwork = -1;
    dsyev_(&jobz, &uplo, &n, a, &lda, w, &work_query, &lwork, &info);
    if (info != 0) {
        return info;
    }
    const double query_max = static_cast<double>(std::numeric_limits<lapack_int>::max());
    lwork = std::max<lapack_int>(1, static_cast<lapack_int>(std::min(work_query, query_max)));
    std::vector<double> work(static_cast<std::size_t>(lwork));
    dsyev_(&jobz, &uplo, &n, a, &lda, w, work.data(), &lwork, &info);
    return info;
}

inline lapack_int LAPACKE_dgesvd(int matrix_layout, char jobu, char jobvt, lapack_int m,
                                 lapack_int n, double *a, lapack_int lda, double *s, double *u,
                                 lapack_int ldu, double *vt, lapack_int ldvt, double *superb) {
    (void)superb;
    if (matrix_layout != LAPACK_COL_MAJOR) {
        return -1;
    }
    if (m == 0 || n == 0) {
        return 0;
    }
    lapack_int info = 0;
    double work_query = 0.0;
    lapack_int lwork = -1;
    dgesvd_(&jobu, &jobvt, &m, &n, a, &lda, s, u, &ldu, vt, &ldvt, &work_query, &lwork, &info);
    if (info != 0) {
        return info;
    }
    const double query_max = static_cast<double>(std::numeric_limits<lapack_int>::max());
    lwork = std::max<lapack_int>(1, static_cast<lapack_int>(std::min(work_query, query_max)));
    std::vector<double> work(static_cast<std::size_t>(lwork));
    dgesvd_(&jobu, &jobvt, &m, &n, a, &lda, s, u, &ldu, vt, &ldvt, work.data(), &lwork, &info);
    return info;
}

// The dense Cholesky helper's entry point (dense_cholesky.cpp): the upper triangular factor of a
// symmetric positive definite matrix, in place, MKL LAPACKE's name and signature, column-major
// only.
inline lapack_int LAPACKE_dpotrf(int matrix_layout, char uplo, lapack_int n, double *a,
                                 lapack_int lda) {
    if (matrix_layout != LAPACK_COL_MAJOR) {
        return -1;
    }
    if (n == 0) {
        return 0;
    }
    lapack_int info = 0;
    dpotrf_(&uplo, &n, a, &lda, &info);
    return info;
}

} // namespace hven::linear::detail
