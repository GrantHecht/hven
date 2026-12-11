// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief QPD: the walk's degeneracy mechanisms R1a-R1d, their frozen constants and the pure
///        helpers the engine and the tests share.
///
/// Each mechanism is switched on by its own `QpOptions::degeneracy_*` field, all false by default
/// (production R); the primary arm sets R1a-R1d together. The constants are the pre-freeze G1
/// picks (docs/notes/data/2026-11-m8-qpd/readings/G1.txt on branch qpd) and are not options.

#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

#include <hven/core/solver_counters.h>
#include <hven/core/types.h>
#include <hven/detail/qp/qp_problem.h>
#include <hven/detail/qp/working_set.h>

namespace hven::detail {

/// R1d: a Hessian-diagonal entry with |h_ii| <= kBandTauD * max|H_ij| is rounding noise next to
/// the Hessian's own scale and orders as exactly zero.
constexpr double kBandTauD = 1e-20;

/// R1a: bound-band width, as a fraction of the feasibility tolerance times the row or bound scale.
constexpr double kBandKappaH = 3.16e-4;
/// R1a: pivot band, relative to the largest pivot among the near-tied candidates.
constexpr double kBandEta = 1.78e-6;

/// The rounding floor phi(u, v) = 16 eps (|u| + |v|) of the difference u - v.
inline double band_phi(double u, double v) {
    return 16.0 * std::numeric_limits<double>::epsilon() * (std::abs(u) + std::abs(v));
}

/// gamma_k = k u / (1 - k u), u = eps / 2: the standard bound on k accumulated roundings.
inline double band_gamma(double k) {
    const double u = 0.5 * std::numeric_limits<double>::epsilon();
    return k * u / (1.0 - k * u);
}

/// R1a's closing floor beyond phi (design amendment QPD-A1, section 1.2): a bound on the evaluation
/// error of a row residual rho = slack - alpha * rate that phi, the final subtraction's own
/// rounding, does not cover. nnz stored terms in a_j; abs_ax = sum |a_jk| |x_k|, abs_ap =
/// sum |a_jk| |p_k| and abs_a = sum |a_jk|, each as computed. Relative part (standard model, any
/// summation order, with or without FMA): the dot products Aix_j, Aip_j and the update x + alpha p
/// leave the computed rho within gamma_{nnz+2} (abs_ax + alpha abs_ap) of the exact residual of the
/// stored step; the factor (1 + gamma_{2 nnz + 10}) covers computing that magnitude and this
/// product in floating point. Absolute part (flush-to-zero and denormals-are-zero under Release's
/// -ffast-math; it also bounds gradual underflow): 2 (1 + alpha) (2 nnz + 4 abs_a + 3) DBL_MIN. A
/// re-pick is closing only when rho > phi + this. Premises: denormals-are-zero on the stored x_k
/// and p_k is covered (each such read loses at most |a_jk| DBL_MIN, carried by the 4 abs_a term); a
/// SUBNORMAL STORED COEFFICIENT a_jk is not (DAZ reads it as zero and loses |a_jk| |x_k|, bounded
/// by no count in nnz and abs_a), so the bound assumes no stored A coefficient is subnormal (design
/// amendment QPD-A1, premise P5; an input premise, not enforced).
inline double band_row_eval_error(Index nnz, double abs_ax, double alpha, double abs_ap,
                                  double abs_a) {
    const double kn = static_cast<double>(nnz);
    return band_gamma(kn + 2.0) * (abs_ax + alpha * abs_ap) * (1.0 + band_gamma(2.0 * kn + 10.0)) +
           2.0 * (1.0 + alpha) * (2.0 * kn + 4.0 * abs_a + 3.0) *
               std::numeric_limits<double>::min();
}

/// The same for a bound: slack = |bound - x_i| is one subtraction of stored values (inside phi);
/// what phi misses is the update's rounding of x_i + alpha p_i, at most gamma_2 (|bound| + slack)
/// (the factor (1 + gamma_8) covers computing it), plus 4 (4 + alpha) DBL_MIN for
/// flush-to-zero / denormals-are-zero.
inline double band_bound_eval_error(double bound, double slack, double alpha) {
    return band_gamma(2.0) * (std::abs(bound) + slack) * (1.0 + band_gamma(8.0)) +
           4.0 * (4.0 + alpha) * std::numeric_limits<double>::min();
}

/// R1c: a member whose multiplier would be left within kBandDeltaM * optimality_tol of zero by the
/// exchange's step is a near-tie for the leaver.
constexpr double kBandDeltaM = 3.16e-4;

/// R1b: a drop candidate whose angle is within this relative distance of the largest angle among
/// the tied-violation candidates is a near-tie in the pivot's angle.
constexpr double kBandEtaD = 1.78e-6;

/// R1d. `hdiag` is the Hessian diagonal the caller already holds. The order in which
/// `repair_temporary_vertex` tries to pin the free variables.
///
/// With `fixed_key` false this is production's order: ascending raw diagonal, ties by index
/// (stable_sort over an index-ordered list). With it true the sort key is (h~_i, i), h~_i = 0 if
/// |h_ii| <= kBandTauD * s_H else h_ii, s_H = max |H_ij| over the stored entries; s_H = 0 orders by
/// index. `snapped`, when given, receives the number of candidates whose nonzero diagonal was
/// snapped to zero (0 when `fixed_key` is false).
std::vector<Index> repair_pin_order(const QpProblem &qp, const Vec &hdiag,
                                    const std::vector<Index> &free_vars, bool fixed_key,
                                    Index *snapped = nullptr);

/// R1b. The index, within `angles` (the in-window drop candidates in the fixed key order: rows
/// before bounds, each ascending), of the first candidate whose angle is >= (1 - eta_d) * the
/// largest angle. With every angle exactly equal this is index 0, as production's first-of-ties.
/// `angles` must be nonempty and positive.
std::size_t drop_band_pick(const std::vector<double> &angles, double eta_d);

/// R1a: a candidate in the near-tie set T of the two-pass ratio test, in the fixed key order
/// (rows before bounds, each ascending) with its pivot size pi (rate / ||a||_2 for a row, |p_i| for
/// a bound).
struct BandTie {
    bool bound = false;
    Index idx = -1;
    double pivot = 0.0;
};

/// R1a, the pick. The index within `ties` of the first (minimum fixed key) member whose pivot is
/// >= (1 - eta) * the largest pivot among them. `ties` must be nonempty.
std::size_t band_pick_ties(const std::vector<BandTie> &ties, double eta);

/// A member the closing flag tracks: an inequality row, an equality row (always in W), or a bound
/// pin.
struct BandMember {
    enum class Kind { kIneq, kEq, kPin };
    Kind kind = Kind::kIneq;
    Index idx = -1;
};

/// R1a's per-solve state: the lifetime budget, the closing flag with its tracked members, and the
/// notes the ratio test and the pass-over scan leave about their picks (read by `band_commit`).
struct BandState {
    bool enabled = false; ///< R1a or R1c is on: the budget and the flag are live.
    bool pick_ratio =
        false; ///< QpOptions::degeneracy_ratio_band: the ratio test's second pass runs.
    bool exhausted = false; ///< the budget reached 0: R1a/R1c are production for the rest.
    Index budget = 0;       ///< units left (starts at kBandBudget(n, mi)).
    bool active = false;    ///< the closing flag.
    std::vector<BandMember> tracked;
    /// The number of leading `tracked` members that were tracked when the current pass began
    /// (members a closing commit appends during the pass follow them).
    std::size_t entry_count = 0;
    // Once per solve inputs of the band widths.
    std::vector<double> colcap;
    const Vec *ai_row_norm1 = nullptr;
    double ftol = 0.0;
    /// A note on one decision of the pass, matched by `band_commit` against the committed blocker
    /// by (kind, idx). `repicked` is pick != the first pass's; `rho`/`phi` the residual and its
    /// rounding floor.
    struct Last {
        bool repicked = false;
        bool is_ineq = false;
        Index idx = -1;
        double rho = 0.0;
        double phi = 0.0;
        double eval =
            0.0; ///< the evaluation-error term beyond phi (QPD-A1); 0 for an unchanged pick
    };
    /// The pass's notes, oldest first (cleared at the top of every pass). Keyed by (kind, idx) and
    /// not a single "latest" slot: the pass-over scan overwrites a latest slot with each later
    /// blocker, and the set-aside and refused-blocker restores commit an EARLIER blocker.
    std::vector<Last> notes;
};

/// R1c: one admissible member of the exchange, in the fixed key order (rows ascending, then pins
/// ascending): its coefficient v, its scaled coefficient v*||c|| (the pivot size), and its
/// multiplier m in the sign-constrained orientation.
struct ExchangeCand {
    bool row = false;
    Index member = -1;
    double v = 0.0;
    double scaled = 0.0;
    double m = 0.0;
};

/// R1c's parameters: delta_m = kBandDeltaM * optimality_tol.
struct ExchangeBand {
    double delta_m = 0.0;
};

/// R1c's decision: the leaver's position in the candidate list, the step sigma = sigma_min (the
/// minimum of max(m, 0) / v, bitwise production's), and the residual multiplier e the leaver is
/// dropped with with its rounding floor phi.
struct ExchangeBandPick {
    std::size_t pick = 0;
    double sigma = 0.0;
    double e = 0.0;
    double phi = 0.0;
};

/// R1c. sigma_min; e_k = max(0, max(m_k, 0) - sigma_min v_k); the band X = {e <= delta_m}; the
/// pivot band {scaled >= (1 - eta) max_X scaled}; the first (minimum fixed key) member of it
/// leaves, the step stays sigma_min. `cands` is nonempty and in the fixed key order.
ExchangeBandPick exchange_band_pick(const std::vector<ExchangeCand> &cands, double delta_m,
                                    double eta);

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

/// The lifetime budget, kBandBudget = 2 (n + mi).
inline Index band_budget(Index n, Index mi) { return 2 * (n + mi); }

/// R1a: what the ratio test is handed. `read_only` calls (probes) never re-pick and never write
/// the state.
struct BandCtx {
    BandState *state = nullptr;
    double x_inf = 0.0;
    bool read_only = false;
};

/// Column cap, once per solve: min over rows k of Ae and Ai with a_ki != 0 of
/// max(1, |b_k|) / (|a_ki| nnz_k); +inf for an empty column.
std::vector<double> band_column_caps(const QpProblem &qp);

/// Membership of a tracked member in the working set.
bool band_member_in_w(const BandMember &m, const WorkingSet &ws);

/// A committed blocker (kind, idx) is checked against the pass's note for it (the latest matching
/// note decides; every note of that blocker is consumed). A re-pick whose
/// residual exceeds phi + its evaluation-error term (QPD-A1) is CLOSING: it consumes one budget
/// unit and, if it has a tracked set, sets the flag (a bound pin tracks the working rows and
/// equalities with a nonzero in its column; with none, the unit is consumed and nothing is
/// flagged). The budget reaching 0 exhausts the state instead of flagging. Call before the pass's
/// pt_clear decision.
void band_commit(BandState &st, QpCounters &counters, const QpProblem &qp, const WorkingSet &ws,
                 bool is_ineq, Index idx);

/// R1c: an exchange whose leaver is dropped with residual e > phi is a closing re-pick tracking the
/// ENTERING member (the face the next EQP solves is the one it completes). Same budget, same flag.
void band_exchange_commit(BandState &st, QpCounters &counters, double e, double phi,
                          bool entering_is_ineq, Index entering_idx);

/// The top of every pass: the tracked members that left W are pruned (an equality row never
/// leaves) and a flag with none left clears; otherwise a flagged pass after the first consumes one
/// budget unit (band_flag_extra_passes), and the budget reaching 0 clears the flag and exhausts R1a
/// (band_budget_exhausted). The prune is a declared amendment to design v3.1 section 2.1.
void band_pass_top(BandState &st, QpCounters &counters, const WorkingSet &ws);

/// The end of a pass that took the ordinary step: members that left W are pruned and a flag with
/// none left clears; a pass that entered flagged (`was_flagged_in`) and completed a full step
/// (`full_step`: alpha >= 1 on the EQP step, never a ride's uncapped alpha) clears the members
/// tracked at its entry, keeping any its own closing commit added.
void band_pass_end(BandState &st, const WorkingSet &ws, bool was_flagged_in, bool full_step);

} // namespace hven::detail
