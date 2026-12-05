// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// kkt_assembly.h — builds the regularized, bound-eliminated KKT system for
// the CURRENT working set (WorkingSet, working_set.h):
//
//     K = [ H_FF + delta*I   Ae_F^T   Aw_F^T ;
//           Ae_F              -mu*I    0     ;
//           Aw_F              0        -mu*I ]
//
// where F is the set of "free" variables (WorkingSet::bound_state() ==
// BoundState::kFree) and Aw is the sub-matrix of Ai's ROWS currently in the
// working set (WorkingSet::active_ineq()). Variables that are NOT free are
// eliminated by substitution at their bound value (qp.lower(i) for
// kAtLower/kFixed, qp.upper(i) for kAtUpper) rather than appearing in K;
// their contribution moves to the right-hand side (see rhs_shift below).
//
// K is returned as the UPPER triangle only, with rows laid out as
// [free-variable Hessian rows | equality rows | working-inequality rows],
// sizes [n_free | me | n_working].
//
// THE UPPER-TRIANGLE CONVENTION IS NOT IN THE TYPE. `hven::SpMatRM` is a plain
// row-major double sparse matrix; nothing about it says which half of a
// symmetric matrix is stored. Every symmetric `SpMatRM` this layer builds or
// consumes -- the K assembled here, qp_problem.h's H, and what the KKT factor
// is handed -- holds the UPPER triangle only, and the sparse backends are
// driven on that assumption. A caller that fills both triangles, or the lower
// one, is silently wrong.
//
// --- rhs_shift semantics ---
//
// Eliminating the fixed variables by substitution moves known terms to the
// right-hand side of the stationarity/constraint equations. `rhs_shift` is
// exactly those terms, one entry per row of K, in the SAME row order as K:
//
//   - Hessian rows (indices [0, n_free)): for the free variable at full
//     index i = free_of_full[k],
//         rhs_shift(k) = sum over fixed j of H_full(i, j) * x_fixed(j)
//     where H_full is the SYMMETRIZED Hessian (qp.H stores only the upper
//     triangle with row <= col, so a stored entry H(p, q) with p <= q
//     contributes to this sum through whichever of p, q is the free index,
//     using the other as the fixed column/row by symmetry).
//   - Equality rows (indices [n_free, n_free + me)), one per row r of Ae:
//         rhs_shift(n_free + r) = sum over fixed j of Ae(r, j) * x_fixed(j)
//   - Working-inequality rows (indices [n_free + me, n_free + me +
//     n_working)), one per row of Ai in ws.active_ineq() (sorted order):
//         rhs_shift(...) = sum over fixed j of Ai(row, j) * x_fixed(j)
//
// rhs_shift is defined with a "+" sign, i.e. "the value the substituted
// variables contribute to the LHS of that row's equation" (Hx + ... for
// Hessian rows, Ax for constraint rows). The QP engine assembles the actual
// solve right-hand side from g, be, bi (and the working-set's bi-Ai*x terms)
// and SUBTRACTS rhs_shift from it before solving through the KKT factor,
// since the reduced system is K y = b - rhs_shift.
//
// --- assemble_kkt_full: the GMSW (Gill-Murray-Saunders-Wright) border form
// ---
//
// assemble_kkt_full builds the SAME kind of K, but eliminates NO variables:
// K0 spans ALL n variables (the full H + delta*I block, not just the free
// ones), all me equality rows, and the working inequality rows named by
// `ws`. free_of_full is the identity map [0, 1, ..., n-1] and rhs_shift is
// all-zeros -- there is no substitution to shift onto the right-hand side,
// because nothing was substituted out.
//
// This is deliberate: it keeps K0's sparsity pattern (and Pardiso's symbolic
// analysis of it) fixed as the working set changes. A variable that would
// have been eliminated in assemble_kkt's reduced form is instead PINNED by
// bordering K0 with a unit column e_i and diagonal -opts.dual_mu
// (SchurComplement::add_border), with the bound VALUE entering through that
// border's right-hand-side entry (not through rhs_shift, which stays zero).
// See tests/qp/test_walk_engine_border.cpp's BorderPinEquivalence for the
// pin-by-border vs. pin-by-elimination equivalence this relies on.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <vector>

#include <Eigen/SparseCore>
#include <fmt/format.h>

#include <hven/detail/qp/qp_problem.h>
#include <hven/detail/qp/working_set.h>
#include <hven/qp/qp_types.h>

namespace hven::detail {

struct KktAssembly {
    SpMatRM K;                       // (n_free + me + n_working) square, upper triangle stored
    std::vector<Index> free_of_full; // free-index -> full-variable-index map, increasing
    Vec rhs_shift;                   // see header comment above; same row layout as K
};

// --- THE ROW-SCALED DUAL REGULARIZATION, ON DEMAND (walk-rows, 2026-12) ---
//
// Every constraint row of K carries the uniform dual regularization -mu, EXCEPT the rows named in a
// DualMuRows set, which carry
//     mu_i = mu * clamp(s_i / kDualMuRowScale, kDualMuRowFloor, 1)    (0 < s_i < kDualMuRowScale)
//     mu_i = mu                                                         (otherwise)
// where s_i = sum_j a_ij^2 / max(|H_jj|, delta) over the row's FREE columns (all columns in the full
// assembly; a pin border's row is e_j) is the Jacobi estimate of the row's own Schur-complement
// scale a_i (H_FF + delta I)^-1 a_i' (exact for a diagonal H).
//
// WHY. Per row, the regularized solve resolves the row's constraint to s_i / (s_i + mu_i) and one
// mu-free refinement step leaves (mu_i / (s_i + mu_i))^2 of it unresolved. With one mu for every
// row, a row whose own scale s_i sits below mu -- small coefficients on the face, or a large
// curvature (SPANHYD sqp-qn: H = 8.6e7 I) -- is regularized AS IF IT WERE ABSENT, and the answer
// leaves it by the full motion (docs/notes/2026-12-walk-row-feasibility.md section 1). Scaling mu by
// the row's own scale is the same as equilibrating that row (a_i -> a_i / sqrt(s_i)) and
// regularizing the equilibrated system with one mu: the row is then resolved to the relative
// accuracy a unit-scaled row already gets.
//
// WHY ON DEMAND (the set). Applied to every row from the start, the same rule removed the uniform
// stabilization from rows whose regularized answer was fine -- rows the walk is still REACHING (a
// start off its equality rows, where the regularized step's partial approach is the homotopy the walk
// relies on: ACOPR118 default's major-2 QP then walked off its 236 rows to the minor cap), and the
// degenerate faces an SQP relies on (ALLINITC default) -- MEASURED (walk-rows round 3, the note's
// section 6). So the set holds only rows the walk has seen the regularization LOSE: a row the
// iterate already met whose answer then landed off it (walk_engine.h section 5, THE ROW-SCALED DUAL
// REGULARIZATION). With the set empty every K is the uniform-mu K, bit for bit.
//
// WHY ONLY DOWNWARD (the clamp at 1) AND A FLOOR. mu_i <= mu keeps every tolerance the walk derives
// from dual_mu an upper bound on the footprint mu_i |lambda_i| it absorbs (row_tolerance,
// kInfeasibilityAbsorbTol, the pass-over allowances). The floor keeps a row whose estimate is tiny
// for a reason the Jacobi estimate cannot see from losing more than eight decades of
// regularization; a row with no free column (s_i = 0) keeps mu.
//
// THE DUAL REGULARIZATION IS THE CONSTRAINT BLOCK'S DIAGONAL. The constraint-constraint block of
// every K this file assembles is diagonal and holds exactly -mu_i, so a consumer that backs the
// dual regularization out (the refinement residuals) reads it off K's diagonal
// (constraint_regularization below) rather than recomputing it.
constexpr double kDualMuRowScale = 1.0;
constexpr double kDualMuRowFloor = 1e-8;

/// The rows carrying the row-scaled dual regularization (section above): equality rows by index,
/// inequality rows by Ai row index, and pinned variables (a pin border's row e_j; the bordered
/// path only -- the eliminated path holds pins exactly). Empty: the uniform-mu system.
struct DualMuRows {
    std::vector<char> eq;
    std::vector<char> ineq;
    std::vector<char> var;
    Index count = 0;

    void reset(Index me, Index mi, Index n) {
        eq.assign(static_cast<std::size_t>(me), 0);
        ineq.assign(static_cast<std::size_t>(mi), 0);
        var.assign(static_cast<std::size_t>(n), 0);
        count = 0;
    }
    static bool in(const std::vector<char> &v, Index i) {
        return i >= 0 && static_cast<std::size_t>(i) < v.size() && v[static_cast<std::size_t>(i)] != 0;
    }
    /// Adds `i` to `v`; true when it was not there yet.
    bool add(std::vector<char> &v, Index i) {
        if (i < 0 || static_cast<std::size_t>(i) >= v.size() || v[static_cast<std::size_t>(i)] != 0) {
            return false;
        }
        v[static_cast<std::size_t>(i)] = 1;
        ++count;
        return true;
    }
};

/// mu_i from mu and the row's scale estimate (section above). NaN-safe: a NaN estimate keeps mu.
inline double scaled_dual_mu(double mu, double s_est) {
    if (!(mu > 0.0) || !(s_est > 0.0) || !(s_est < kDualMuRowScale)) {
        return mu;
    }
    return mu * std::max(s_est / kDualMuRowScale, kDualMuRowFloor);
}

/// |H_ii| (0 when H stores no diagonal entry for i).
inline double hessian_diag_abs(const QpProblem &qp, Index i) {
    for (SpMatRM::InnerIterator it(qp.H, i); it; ++it) {
        if (it.col() == i) {
            return std::abs(it.value());
        }
    }
    return 0.0;
}

/// The row's scale estimate s_i over its columns `free` admits (section above).
template <class FreeFn>
inline double row_scale_estimate(const QpProblem &qp, const SpMatRM &A, Index row,
                                 const QpOptions &opts, const FreeFn &free) {
    double s = 0.0;
    for (SpMatRM::InnerIterator it(A, row); it; ++it) {
        if (free(it.col())) {
            s += it.value() * it.value() /
                 std::max(hessian_diag_abs(qp, it.col()), opts.primal_regularization);
        }
    }
    return s;
}

/// The dual regularization of a pin border on variable j (its row is e_j): mu unless j is in `rows`.
inline double pin_dual_mu(const QpProblem &qp, Index j, const QpOptions &opts,
                          const DualMuRows *rows) {
    if (rows == nullptr || !DualMuRows::in(rows->var, j)) {
        return opts.dual_regularization;
    }
    return scaled_dual_mu(opts.dual_regularization,
                          1.0 / std::max(hessian_diag_abs(qp, j), opts.primal_regularization));
}

/// The dual regularization of inequality row `row` bordered over ALL columns: mu unless the row is
/// in `rows`.
inline double ineq_row_dual_mu(const QpProblem &qp, Index row, const QpOptions &opts,
                               const DualMuRows *rows) {
    if (rows == nullptr || !DualMuRows::in(rows->ineq, row)) {
        return opts.dual_regularization;
    }
    return scaled_dual_mu(opts.dual_regularization,
                          row_scale_estimate(qp, qp.Ai, row, opts, [](Index) { return true; }));
}

/// The dual regularization K carries, as the vector reg with reg(k) = K(k, k) on the constraint
/// rows k >= var_count and 0 on the variable rows: K0 = K - diag(reg) backs it out.
inline Vec constraint_regularization(const SpMatRM &K, Index var_count) {
    Vec reg = Vec::Zero(K.rows());
    for (Index k = var_count; k < K.rows(); ++k) {
        for (SpMatRM::InnerIterator it(K, k); it; ++it) {
            if (it.col() == k) {
                reg(k) = it.value();
                break;
            }
        }
    }
    return reg;
}

// Shared triplet-build core for assemble_kkt (eliminate_bounds = true) and
// assemble_kkt_full (eliminate_bounds = false). When eliminate_bounds is
// false, full_to_free is forced to the identity map (every variable is
// "free" for assembly purposes regardless of ws.bound_state()), which makes
// every Hessian/Ae/Ai column lookup below land in the "both sides free"
// branch -- so rhs_shift comes out all-zeros automatically, with no
// special-casing needed in the loops themselves.
inline KktAssembly assemble_kkt_core(const QpProblem &qp, const WorkingSet &ws,
                                     const QpOptions &opts, bool eliminate_bounds,
                                     const char *who, const DualMuRows *rows) {
    const Index n = qp.n();
    const Index me = qp.me();

    if (static_cast<Index>(ws.bound_state().size()) != n) {
        throw std::invalid_argument(
            fmt::format("{}: WorkingSet has {} variables, expected {} (= qp.n())", who,
                        ws.bound_state().size(), n));
    }
    if (ws.mi() != qp.mi()) {
        throw std::invalid_argument(
            fmt::format("{}: WorkingSet has {} inequality rows, expected {} (= qp.mi())", who,
                        ws.mi(), qp.mi()));
    }
    // THE BOX IS CHECKED TOO. The two checks above measure the WorkingSet
    // against the QP; these measure the QP against ITSELF, because the
    // bound-elimination path below reads qp.lower(i) / qp.upper(i) at every
    // variable the working set pins -- indices that come from
    // ws.bound_state(), whose size is n by the first check, and NOT from
    // lower/upper's own length. A QP carrying a short box is an assert-only
    // read past the end in Debug and an unguarded one in Release.
    //
    // TWO O(1) SIZE COMPARISONS, NOT qp.validate(): the full validation is
    // O(nnz) and this function runs once per working-set change on the hot
    // path. Every in-tree driver validates its QP upstream of this call;
    // these guards protect the direct user of this detail header, the same
    // class of caller the WorkingSet checks above are written for.
    if (qp.lower.size() != n) {
        throw std::invalid_argument(fmt::format("{}: qp.lower has size {}, expected {} (= qp.n())",
                                                who, qp.lower.size(), n));
    }
    if (qp.upper.size() != n) {
        throw std::invalid_argument(fmt::format("{}: qp.upper has size {}, expected {} (= qp.n())",
                                                who, qp.upper.size(), n));
    }

    const std::vector<BoundState> &bound_state = ws.bound_state();
    const std::vector<Index> &aw = ws.active_ineq();
    const Index n_working = static_cast<Index>(aw.size());

    // Free-variable index map (full index -> free position, or -1 if not
    // free) and its inverse (free position -> full index). Both are built
    // scanning i = 0..n-1 in order, so free_of_full is strictly increasing
    // and relative order among free variables matches their full-index
    // order -- this is relied on below when placing Hessian entries.
    std::vector<Index> full_to_free(static_cast<std::size_t>(n), -1);
    std::vector<Index> free_of_full;
    free_of_full.reserve(static_cast<std::size_t>(n));
    if (eliminate_bounds) {
        for (Index i = 0; i < n; ++i) {
            if (bound_state[static_cast<std::size_t>(i)] == BoundState::kFree) {
                full_to_free[static_cast<std::size_t>(i)] = static_cast<Index>(free_of_full.size());
                free_of_full.push_back(i);
            }
        }
    } else {
        for (Index i = 0; i < n; ++i) {
            full_to_free[static_cast<std::size_t>(i)] = i;
            free_of_full.push_back(i);
        }
    }
    const Index n_free = static_cast<Index>(free_of_full.size());

    // Substitution value for every non-free variable (unused for free ones,
    // and unused entirely when eliminate_bounds is false since every
    // variable is free).
    Vec x_fixed = Vec::Zero(n);
    if (eliminate_bounds) {
        for (Index i = 0; i < n; ++i) {
            switch (bound_state[static_cast<std::size_t>(i)]) {
            case BoundState::kFree:
                break;
            case BoundState::kAtUpper:
                x_fixed(i) = qp.upper(i);
                break;
            case BoundState::kAtLower:
            case BoundState::kFixed:
                x_fixed(i) = qp.lower(i);
                break;
            }
        }
    }

    const Index dim = n_free + me + n_working;
    const Index eq_off = n_free;
    const Index ineq_off = n_free + me;

    std::vector<Eigen::Triplet<double>> trips;
    Vec rhs_shift = Vec::Zero(dim);

    // Hessian block: H_FF into K's top-left block (delta added below);
    // couplings that touch a fixed variable go into rhs_shift's Hessian
    // rows instead. qp.H stores only entries with row <= col; symmetrizing
    // means a free row (p) with fixed col (q) contributes via H(p,q), and a
    // fixed row (p) with free col (q) contributes via the SAME stored
    // value H(p,q) but attributed to free row q (since H(q,p) == H(p,q)).
    // H is taken from the provider-laid arena here; the arena is ONE source of the engine's
    // current Hessian (M9 constraint: nothing assumes H's sparsity is fixed by the model;
    // heuristics read the handle, never the arena). A CONSTRAINT STATED, NOT A HANDLE BUILT:
    // the 2026-08-31 amendment retracted the seam it would have been reserved by (H-5).
    for (Index i = 0; i < n; ++i) {
        for (SpMatRM::InnerIterator it(qp.H, i); it; ++it) {
            const Index j = it.col();
            const double val = it.value();
            const Index fi = full_to_free[static_cast<std::size_t>(i)];
            const Index fj = full_to_free[static_cast<std::size_t>(j)];
            if (fi >= 0 && fj >= 0) {
                trips.emplace_back(fi, fj, val);
            } else if (fi >= 0) { // i free, j fixed
                rhs_shift(fi) += val * x_fixed(j);
            } else if (fj >= 0) { // j free, i fixed (i != j, else fi == fj)
                rhs_shift(fj) += val * x_fixed(i);
            }
            // both fixed: no free Hessian row to receive a contribution.
        }
    }
    for (Index k = 0; k < n_free; ++k) {
        trips.emplace_back(k, k, opts.primal_regularization);
    }

    // Equality rows: Ae_F^T into K's top-right block; fixed columns into
    // rhs_shift's equality rows; -mu*I on the equality diagonal.
    for (Index r = 0; r < me; ++r) {
        for (SpMatRM::InnerIterator it(qp.Ae, r); it; ++it) {
            const Index j = it.col();
            const double val = it.value();
            const Index fj = full_to_free[static_cast<std::size_t>(j)];
            if (fj >= 0) {
                trips.emplace_back(fj, eq_off + r, val);
            } else {
                rhs_shift(eq_off + r) += val * x_fixed(j);
            }
        }
        // THE ROW-SCALED DUAL REGULARIZATION (section above): the row's estimate over its free
        // columns, only for a row in `rows`.
        const double mu_r =
            rows != nullptr && DualMuRows::in(rows->eq, r)
                ? scaled_dual_mu(opts.dual_regularization,
                                 row_scale_estimate(qp, qp.Ae, r, opts,
                                                    [&](Index j) {
                                                        return full_to_free[static_cast<std::size_t>(
                                                                   j)] >= 0;
                                                    }))
                : opts.dual_regularization;
        trips.emplace_back(eq_off + r, eq_off + r, -mu_r);
    }

    // Working-inequality rows: same pattern as equality rows, over ws's
    // active rows in sorted order.
    for (Index k = 0; k < n_working; ++k) {
        const Index row = aw[static_cast<std::size_t>(k)];
        for (SpMatRM::InnerIterator it(qp.Ai, row); it; ++it) {
            const Index j = it.col();
            const double val = it.value();
            const Index fj = full_to_free[static_cast<std::size_t>(j)];
            if (fj >= 0) {
                trips.emplace_back(fj, ineq_off + k, val);
            } else {
                rhs_shift(ineq_off + k) += val * x_fixed(j);
            }
        }
        const double mu_k =
            rows != nullptr && DualMuRows::in(rows->ineq, row)
                ? scaled_dual_mu(opts.dual_regularization,
                                 row_scale_estimate(qp, qp.Ai, row, opts,
                                                    [&](Index j) {
                                                        return full_to_free[static_cast<std::size_t>(
                                                                   j)] >= 0;
                                                    }))
                : opts.dual_regularization;
        trips.emplace_back(ineq_off + k, ineq_off + k, -mu_k);
    }

    SpMatRM K(dim, dim);
    K.setFromTriplets(trips.begin(), trips.end());
    K.makeCompressed();

    return KktAssembly{std::move(K), std::move(free_of_full), std::move(rhs_shift)};
}

inline KktAssembly assemble_kkt(const QpProblem &qp, const WorkingSet &ws, const QpOptions &opts,
                                const DualMuRows *rows = nullptr) {
    return detail::assemble_kkt_core(qp, ws, opts, /*eliminate_bounds=*/true, "assemble_kkt", rows);
}

// Full-variable (GMSW border) assembly: see the header comment above for the
// K0/border layout this produces. `ws` still supplies the working
// inequality rows (Ai's rows to include, via ws.active_ineq()) and the me
// equality rows come from qp unconditionally, exactly as in assemble_kkt;
// only bound elimination is skipped. free_of_full is the identity map and
// rhs_shift is all-zeros.
inline KktAssembly assemble_kkt_full(const QpProblem &qp, const WorkingSet &ws,
                                     const QpOptions &opts, const DualMuRows *rows = nullptr) {
    return detail::assemble_kkt_core(qp, ws, opts, /*eliminate_bounds=*/false, "assemble_kkt_full",
                                     rows);
}

} // namespace hven::detail
