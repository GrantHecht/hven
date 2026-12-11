// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief QP-INDEP SPIKE (D2 stage 1, 2026-12-11): a THROWAWAY, environment-gated measurement
/// prototype of the walk's exact linear-independence invariant. NOT FOR MERGE AS IS.
///
/// Every hook is gated on HVEN_QPINDEP; unset (or any value but the three below), the walk runs
/// the production code path and nothing here is called. Values:
///   shadow  the production trajectory; at the add site every candidate is also classified by the
///           exact test on a local mu = 0 factor of the pass's working set (and by the dense
///           oracle when HVEN_QPINDEP_ORACLE=1), and logged.
///   elim    control: the bound-eliminated path on every pass, nothing else changed.
///   on      the D2 prototype: eliminated path; each pass factored at mu = 0, falling back to the
///           pass's mu > 0 when the mu = 0 factor is refused (perturbed pivot, wrong inertia, refused
///           residual), with one rank reading (detail::rank_repair) before the fallback; at the add
///           site a candidate the production test does not decide dependent is admitted only when
///           the exact test certifies it independent; certified dependent goes to the exchange path
///           with the exact coefficients; undecided is refused (pass-over / refused-blocker exchange /
///           honest end), never admitted.
///   orc     the invariant decided metric-free by the dense oracle (d >= 1e-6 admitted, d <= 1e-9
///           exchanged with the pass factor's coefficients, between refused), production solves on the
///           eliminated path (mu unchanged). A measurement of the invariant alone, not a design.
///   bre     S1 prototype: the Schur-border path for solves, but every border-path candidate the
///           border test does not decide dependent is re-read on the bound-eliminated factor of the
///           same set at the same mu; that reading decides (dependent -> exchange path, undecidable
///           -> the existing border retreat, independent -> admitted). shadow also logs it (B lines).
///   s0      S0 of docs/notes/2026-12-qp-independence-test-design.md: the production trajectory,
///           unchanged; logs member identities per pass (E/M lines), the growth site of every
///           admission (A lines), and with HVEN_QPINDEP_ORACLE=1 per tested candidate the dense
///           reading of the metric-free rule (Q lines: rho, ||c||, s, the verdict the rule WOULD
///           give, the oracle sigma_min of the grown set) and per pass the oracle rank (P lines).
/// HVEN_QPINDEP_LOG=<path> appends one line per event (see docs/notes/2026-12-qp-phase2-degeneracy.md
/// section 10); HVEN_QPINDEP_TAU overrides tau_ind (default 1e-10).

#include <cstdint>
#include <vector>

#include <hven/core/types.h>
#include <hven/detail/qp/qp_problem.h>
#include <hven/detail/qp/walk/ws_independence.h>
#include <hven/detail/qp/working_set.h>
#include <hven/qp/qp_types.h>

namespace hven::detail::indep_spike {

enum class Mode : std::uint8_t { kOff, kShadow, kElim, kOn, kOrc, kBre, kS0 };

Mode mode();
bool oracle_enabled();
double tau_ind();
bool strict(); // HVEN_QPINDEP_STRICT=1: a perturbed pivot refuses the mu = 0 factor (5.2 as written)
void log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/// The metric-free dense reading: the working rows (Ae, then Ai on W), each over its own 2-norm,
/// restricted to the free columns, M_F; its numerical rank (singular values above kRankRel *
/// sigma_max) and a candidate's distance from its row space, ||(I - P) a_F|| / ||a||.
struct DenseOracle {
    static constexpr double kRankRel = 1e-9;
    static constexpr double kCostCap = 1e9; // m * nfree * min(m, nfree) flops, else skipped
    bool built = false;
    bool skipped = false;
    Index m = 0;
    Index nfree = 0;
    Index rank = 0;
    double smin_rel = 0.0;      // smallest singular value counted in the rank, over sigma_max
    double snext_rel = 0.0;     // largest one below the rank cut, over sigma_max (0 if none)
    Eigen::MatrixXd U;          // nfree x rank, orthonormal basis of the row space
    std::vector<Index> fpos;    // column -> free position, or -1
    Index jacobi_fallbacks = 0;
    void build(const QpProblem &qp, const WorkingSet &ws);
    /// NaN when skipped.
    double distance(const QpProblem &qp, bool is_ineq, Index idx) const;
};

/// 'D' d <= 1e-9, 'I' d >= 1e-6, 'N' between, '-' not computed.
char oracle_class(double d);

// ---- S0 logging (mode s0) -------------------------------------------------------------------
/// The growth site the next test_candidate call reads for ('a' add site, 'r' ride, 'p' repair pin).
extern thread_local char g_site;
/// A new walk (run start): the member snapshot is cleared, the next log_members writes an E line.
void reset_members();
/// E line (first pass of a walk: every member) or M line (the change since the previous call).
void log_members(const WorkingSet &ws, long long minor);
/// A line: an admission and its site ('a' ordinary add, 'x' exchange's entering blocker, 'r' ride,
/// 'p' repair pin, 's' shift add, 'u' undo of a vetoed drop, 'z' probe restore, 'e' seed entry).
void log_add(long long minor, char site, bool is_ineq, Index idx);
/// P line (oracle enabled): m, nfree, the dense rank (1e-9 relative) and the ABSOLUTE sigma_min.
void log_pass_rank(const QpProblem &qp, const WorkingSet &ws, long long minor);
/// Q line (oracle enabled only): the dense reading of the metric-free rule for a candidate on `ws`.
void log_candidate(const QpProblem &qp, const WorkingSet &ws, long long minor, bool is_ineq,
                   Index idx, char prod, double prod_rho);

/// The exact (mu = 0, refined) test of section 5.2 on a factor `f` taken at mu = 0 (opts carries
/// dual_regularization = 0). Verdict 'D' certified dependent (rho + floor <= kDepTol), 'I'
/// certified independent (shat = s ||H_F + delta I||_inf / ||a||^2 >= tau and the solve converged),
/// else 'U'. `test` carries the coefficients in dependency_test's convention (verdict kDependent
/// when 'D').
struct ExactTest {
    char verdict = 'U';
    double rho = 0.0;
    double floor = 0.0;
    double shat = 0.0;
    double res = 0.0;
    Index solves = 0;
    DepTest test;
};

ExactTest exact_dependency_test(const QpProblem &qp, const WorkingSet &ws, const DepFactorView &f,
                                const Vec &a, const QpOptions &opts, double tau);

} // namespace hven::detail::indep_spike
