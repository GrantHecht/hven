// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief QPD-P: the walk's lazy data perturbation, armed by THE CYCLE-PROOF MEMORY's first cycle
///        event (walk_engine.h, section 4), with its frozen constants and the pure helpers the
///        engine and the tests share.
///
/// The perturbation reads the ratio test's near-tie set: the candidates within a bound-band width
/// of the step's minimum ratio. The constants are the pre-freeze G1 picks
/// (docs/notes/data/2026-11-m8-qpd/readings/G1.txt on branch qpd) and are not options. The QPD arms
/// R1a-R1d and the perturbation's own option were removed in 0.2.0 (docs/migration-0.2.md).

#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

#include <hven/core/solver_counters.h>
#include <hven/core/types.h>
#include <hven/detail/qp/qp_problem.h>
#include <hven/detail/qp/working_set.h>

namespace hven::detail {

/// The near-tie set's bound-band width, as a fraction of the feasibility tolerance times the row or
/// bound scale.
constexpr double kBandKappaH = 3.16e-4;

/// The near-tie set's per-solve inputs, set when the cycle-proof memory arms the perturbation.
struct BandState {
    std::vector<double> colcap;
    const Vec *ai_row_norm1 = nullptr;
    double ftol = 0.0;
};

/// QPD-P: a member of the near-tie set a ratio test reports to the perturbation.
struct PerturbMember {
    bool is_ineq = false;
    Index idx = -1;
    bool upper = false; ///< a bound: the upper side (else the lower)
};

/// QPD-P: shift scale, as a fraction of feasibility_tol times the constraint's scale at solve
/// start: eps = ftol * s0 * (kPerturbLo + kPerturbSpan * frac(phi_g * k)); a bound's is further
/// capped at kPerturbBoundCap * ftol * colcap.
constexpr double kPerturbLo = 1e-3;
constexpr double kPerturbSpan = 9e-3;
constexpr double kPerturbBoundCap = 1e-2;

/// frac(phi_g * k) for the golden ratio conjugate phi_g = (sqrt(5) - 1) / 2: the Weyl sequence.
double perturb_weyl(Index k);

/// QPD-P's per-solve state. `work` is the copy of the problem the walk reads (through its `qp`
/// reference); `exact` is the data it restores. Each constraint activates at most once.
struct PerturbState {
    bool enabled = false;
    bool disabled = false; ///< after a restoration: activation is off for the rest of the solve
    Index active = 0;      ///< shifts currently applied
    std::vector<unsigned char> row_on, upper_on, lower_on;
    std::vector<double> eps_row, eps_bound;
    QpProblem *work = nullptr;
    /// The exact data the shifts are relative to and a restore puts back (copied at init, so the
    /// work problem may be the walk's own effective problem).
    Vec exact_bi, exact_lower, exact_upper;
};

/// Sets the state up for a solve at `x0` (the shifts are fixed and deterministic per solve). The
/// shifts are applied to `work`; `exact`'s rows and bounds are copied (it may be `work` itself,
/// which then holds no shift yet).
void perturb_init(PerturbState &st, QpProblem &work, const QpProblem &exact, const Vec &x0,
                  const std::vector<double> &colcap, double ftol);

/// Relaxes every member not yet active outward (rows: b + eps; an upper bound up, a lower bound
/// down) on the work problem and returns how many were newly activated.
Index perturb_activate(PerturbState &st, const std::vector<PerturbMember> &members);

/// Restores the exact data, puts every pin at its exact bound in `x`, clears the active shifts and
/// disables activation for the rest of the solve.
void perturb_restore(PerturbState &st, const WorkingSet &ws, Vec &x);

/// Column cap, once per solve: min over rows k of Ae and Ai with a_ki != 0 of
/// max(1, |b_k|) / (|a_ki| nnz_k); +inf for an empty column.
std::vector<double> band_column_caps(const QpProblem &qp);

} // namespace hven::detail
