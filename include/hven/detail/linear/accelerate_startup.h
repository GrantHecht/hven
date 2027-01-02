// Derived from ASSET (AlabamaASRL/asset_asrl), https://github.com/AlabamaASRL/asset_asrl
// Copyright 2020-present The University of Alabama-Astrodynamics and Space Research Lab.
// Original developer: James B. Pezent. Licensed under the Apache License, Version 2.0
// (notices/asset-apache2.txt).
//
// Modified in hven. Copyright 2026-present Grant R. Hecht. Apache License, Version 2.0
// (see LICENSE).

#pragma once

// Apple Accelerate's one-time start-up work, done ahead of the first factorization
// (FactorBackend::start_up, factor_session.h).
//
// VECLIB_MAXIMUM_THREADS is read exactly once -- at the first BLAS call -- and setenv()
// after that point is a no-op. The thread count of the sparse factorization follows it; what
// a running process can still change is in detail/ipm/accelerate_threads.h.

#include <cstdlib>
#include <string>

#include <Accelerate/Accelerate.h>

// Warm up the Accelerate sparse solver subsystem by performing a trivial
// LDLT factorization with the serial METIS ordering (below: why not MT-METIS), so
// that the first real solve doesn't pay the cold-start penalty.
inline void warmup_sparse_solver() {
    // Tiny 2x2 SPD matrix (upper triangle of [[2,-1],[-1,2]])
    long columnStarts[] = {0, 1, 3};
    int rowIndices[] = {0, 0, 1};
    double values[] = {2.0, -1.0, 2.0};

    SparseMatrixStructure structure{};
    structure.rowCount = 2;
    structure.columnCount = 2;
    structure.columnStarts = columnStarts;
    structure.rowIndices = rowIndices;
    structure.attributes.kind = SparseSymmetric;
    structure.attributes.triangle = SparseUpperTriangle;
    structure.blockSize = 1;

    SparseMatrix_Double A{};
    A.structure = structure;
    A.data = values;

    SparseSymbolicFactorOptions fopts{};
    fopts.control = SparseDefaultControl;
    // Serial METIS, deliberately, on every OS version. This warmup used to
    // request SparseOrderMTMetis where available, but (a) libSparse's
    // MT-METIS path deadlocks inside dispatch_apply on constrained
    // virtualized hosts (observed and stack-sampled on a 3-core macOS 26.5
    // CI VM, at default QoS as well as degraded), hanging every first solve;
    // and (b) the solver's own default ordering on this platform is serial
    // METIS, so MT-METIS pool warm-up only ever benefited a caller who
    // explicitly selects the parallel ordering -- that caller now pays the
    // pool's cold start on first use instead of at startup. Numerics are
    // unaffected either way: this factors a throwaway 2x2.
    fopts.orderMethod = SparseOrderMetis;
    fopts.malloc = malloc;
    fopts.free = free;
    // Without a reportError callback, an Accelerate parameter-check failure
    // takes its null-callback branch: os_log_error followed by _SparseTrap(),
    // i.e. an abort on the startup path.
    fopts.reportError = [](const char *) {};

    auto sym = SparseFactor(SparseFactorizationLDLTTPP, structure, fopts);
    if (sym.status == SparseStatusOK) {
        auto num = SparseFactor(sym, A);
        // Apple requires SparseCleanup even for a FAILED factorization.
        SparseCleanup(num);
    }
    SparseCleanup(sym);
}

// Called once at startup (before any BLAS call) to set the Accelerate thread
// pool size and warm up the runtime (thread pool, CPU dispatch, memory
// allocators). VECLIB_MAXIMUM_THREADS must be set before the first BLAS call;
// it is cached at that point and setenv() is a no-op afterwards.
inline void ensure_accelerate_initialized(int num_threads) {
    // A pre-set value wins; num_threads is the default only when the variable is unset.
    setenv("VECLIB_MAXIMUM_THREADS", std::to_string(num_threads).c_str(), 0);
    // Trigger BLAS/vDSP runtime initialization.
    double x = 1.0, result = 0.0;
    vDSP_dotprD(&x, 1, &x, 1, &result, 1);
    // Warm up the sparse solver subsystem (not the MT-METIS pool: warmup_sparse_solver()).
    warmup_sparse_solver();
}
