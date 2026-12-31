// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <algorithm>
#include <cmath>
#include <limits>

#include <Eigen/Core>

#include <hven/detail/ipm/globalization/progress_measures.h>
#include <hven/detail/ipm/globalization/proximal_restoration.h>
#include <hven/detail/ipm/globalization/restoration.h>
#include <hven/detail/ipm/solver_context.h>

namespace hven::detail {

/// Penalty parameter rho of the elastic objective; Ipopt option
/// "resto_penalty_parameter" default 1e3.
inline constexpr double kRestoPenaltyParameter = 1.0e3;

/// The one tightening of a nested phase's convergence tolerances when its converged point is
/// refused by the return test within 1e2 times the tolerance (Ipopt RestoConvergenceCheck:
/// `IpData().Set_tol(1e-2 * IpData().tol())`, once, while the phase tolerance exceeds
/// 1e-1 times the solve's).
inline constexpr double kRestoToleranceTightening = 1.0e-2;

/// Threshold above which the re-entry bound-multiplier update resets all slack
/// multipliers to 1 (Ipopt option "bound_mult_reset_threshold" default 1e3).
/// Exposed here so the solver's exit step and the constant live at the same
/// literature default.
inline constexpr double kBoundMultResetThreshold = 1.0e3;

// kRestoProximityWeight, kNearFeasibleGuardFactor, and
// kRestoFailureFeasibilityFactor are shared with the proximal switch
// (proximal_restoration.h) — included above; not redefined here.

/// Result aggregate of the closed-form elastic slack initialization for one
/// constraint row.
struct ElasticSlackInit {
    double n;  ///< Positive slack, root of n² − 2 a n − b = 0 (a = k − c/2, b = c k).
    double p;  ///< Paired slack, p = c + n (formed as its own root, not by the subtraction).
    double zn; ///< Bound multiplier resto_mu / n.
    double zp; ///< Bound multiplier resto_mu / p.
};

/// @brief Closed-form elastic slack initialization for one constraint row;
/// exposed as a free function so it is directly unit-testable at a chosen
/// resto_mu independent of the entry max-rule. With k = resto_mu/(2 rho), the
/// pair solves n p = k (n + p), p - n = c (equivalently z_n + z_p = 2 rho at
/// z = resto_mu/slack): n and p are the positive roots
/// n = (k - c/2) + h, p = (k + c/2) + h, h = sqrt(k^2 + c^2/4) = hypot(k, c/2)
/// (Ipopt's a + sqrt(a^2 + b) with a = k - c/2, b = c k, since a^2 + b = h^2).
///
/// Each root is formed without cancellation: when its leading term is negative
/// it is taken as k * (|c| / (h - leading)), from (h + a)(h - a) = h^2 - a^2 = +-c k.
/// The direct form a + sqrt(a^2 + b) cancels to 0 for c >> k (mu = 1e-12,
/// rho = 1e3, c = 100: n = 0 and z_n = mu/n = inf), and the subtraction p = c + n
/// cancels for -c >> k in the same way. Both roots lie in [k, |c| + 2k], so they
/// are positive and finite whenever k is a positive normal number and c is
/// finite; k is floored at the smallest positive normal double (reached only for
/// resto_mu / rho below about 4.5e-308), where n z_n = p z_p = resto_mu still
/// hold and z_n + z_p = 2 rho holds no more. Achieved accuracy: n and p within a
/// few units in the last place (hypot, one add or one divide and one multiply on
/// operands of one sign); the unit test bounds it against a double-double
/// reference over mu, rho, c spanning 1e-300 to 1e300. The multipliers resto_mu / n and
/// resto_mu / p are finite and non-negative; one whose quotient falls below the smallest normal
/// double (resto_mu = 1e-300 over a slack 1e20) underflows, to 0 under a flush-to-zero
/// floating-point mode (-ffast-math's startup), which also reads a subnormal resto_mu as 0.
inline ElasticSlackInit l1_elastic_slack_init(double c, double resto_mu, double rho) {
#if defined(__clang__)
    // Strict IEEE in this body whatever the build's FP flags: under -ffast-math the compiler
    // reassociates k * (c / d) into (k * c) / d, whose product underflows to 0 for tiny k.
#pragma float_control(precise, on)
#endif
    const double k = std::max(resto_mu / (2.0 * rho), std::numeric_limits<double>::min());
    const double half_c = 0.5 * c;
    const double h = std::hypot(k, half_c);
    const double a_n = k - half_c;
    const double a_p = k + half_c;
    const double n = a_n >= 0.0 ? a_n + h : k * (c / (h - a_n));
    const double p = a_p >= 0.0 ? a_p + h : k * (-c / (h - a_p));
    return ElasticSlackInit{n, p, resto_mu / n, resto_mu / p};
}

/// @brief Condensed l1 elastic feasibility restoration: solves the elastic
/// feasibility reformulation as an in-place phase reusing the outer barrier
/// algorithm's KKT system rather than a separate nested solver instance.
///
/// Elastic reformulation, per constraint ROW with residual value c (equality:
/// c = h_j(x); inequality: c = g_j(x) + s_j):
///
///     row:       c + n - p = 0,   n, p >= 0
///     objective: rho*sum(n+p) + (eta(mu)/2)*|D_R (x - x_R)|^2
///
/// Rows are the entire reach of the relaxation: native primal variable bounds
/// are NOT rows and get no elastic pair — their barrier terms, condensed sigma
/// contribution and both fraction-to-boundary legs run in-phase exactly as out
/// of phase, so a bounded variable stays strictly interior on the phase's last
/// iterate as on its first. Deliberate and reference-faithful: a phase that let
/// a variable reach its bound would take the log of a non-positive number and
/// end the solve, restoration or not.
///
/// Ingredients (Ipopt-transcribed):
///  - rho = kRestoPenaltyParameter ("resto_penalty_parameter").
///  - eta(mu) = kRestoProximityWeight*sqrt(mu), recomputed LIVE on every
///    evaluation — unlike the proximal switch, which freezes zeta at entry.
///  - Reference scaling D_R = diag(1/max(1,|x_R_i|)); dr2_ caches d_i^2.
///  - Closed-form slack init at entry with
///    resto_mu = max(mu_outer, |h|_inf, |g+s|_inf), also the phase's starting
///    barrier parameter (entry_mu()).
///  - Per-iteration block condensation eliminates each (n,p,z_n,z_p) group
///    analytically: pivot = n/z_n + p/z_p (POSITIVE; the seam negates it into
///    the KKT (y,y) diagonal); condensed row RHS
///    r~ = (c+n-p) + mu/z_n - (n/z_n)(rho+y) - mu/z_p + (p/z_p)(rho-y);
///    step recovery dn/dz formulas per channel; n,p join the primal
///    fraction-to-boundary cap, z_n,z_p the dual cap under the standard tau rule.
///
/// Disclosed deviations from a literal nested solve:
///  (a) Condensed in-place: same per-step algebra by block-elimination
///      equivalence, but iteration trajectories differ from the enlarged-system
///      reference and there is no inner/outer iteration split. CONDITIONING
///      asymmetry: elimination concentrates the elastic barrier curvature into
///      one constraint-row pivot growing like 1/mu where the enlarged system
///      carries it in bounded diagonal blocks — the condensed KKT is more
///      sensitive to a barrier parameter running ahead of elastic
///      complementarity, which is why the phase feeds the elastic pairs to the
///      barrier oracle and runs the monotone safeguard.
///  (b) Constraint multipliers reset to ZERO on exit (and start at zero on
///      entry): the shipped-default behavior of the reference re-entry path;
///      its dormant least-squares branch is not implemented (no knob exposes it).
///  (c) Single-measure floors: one econ_tol_ stands in for the scaled/unscaled
///      tolerance pair in both the entry guard and stall classification;
///      boundary behavior can differ where two tolerances would diverge.
///  (d) No separate restoration iteration budget: the outer iteration limit
///      bounds this in-place phase. Entry is gated by the shared
///      entry_permitted(), which counts entries differently here by default.
///  (e) Second-level re-centering fallback (recenter_elastics): on in-phase
///      line-search failure the separable elastic subproblem is re-solved in
///      closed form holding x,s fixed. Two adaptations, disclosed: (i) z is
///      RE-CENTERED alongside n,p (z_n=mu/n, z_p=mu/p) because the condensation
///      pivots/recovery assume the fresh n*z=mu pairing — stale z would leave
///      the condensed KKT inconsistent (the enlarged-system reference leaves z
///      untouched only because there z are real variables the next Newton step
///      updates); (ii) the fallback is BOUNDED TO ONE SHOT per consecutive-
///      failure run (a second exhaustion falls through to accept-as-is; the
///      budget re-arms on any accepted step and at each entry) — this phase has
///      no inner solver guaranteeing forward progress, so an unbounded re-center
///      risks a no-progress loop.
///
/// Ownership: no SolverContext reference or NLP handle is retained across
/// calls — only the entry snapshot, live elastic state, recovered steps,
/// cached pivots, and per-phase counters below.
class NestedL1Restoration final : public RestorationStrategy {
  public:
    /// Guard-only entry: records the reference point and proximal center for
    /// the entry-permission counters/budget; the full elastic initialization
    /// runs in enter_nested().
    void enter_restoration(const ProgressMeasures &reference,
                           const Eigen::Ref<const Eigen::VectorXd> &primals, double mu) override;

    void exit_restoration() override { active_ = false; }

    bool is_active() const override { return active_; }

    void reset() override;

    /// The frozen-zeta proximal trio is not used by the nested mode (it has its
    /// own live-mu nested_* pieces); reaching these marks a wiring bug — they throw.
    double proximal_objective(const Eigen::Ref<const Eigen::VectorXd> &primals) const override;
    void add_proximal_gradient(const Eigen::Ref<const Eigen::VectorXd> &primals,
                               Eigen::Ref<Eigen::VectorXd> grad_out) const override;
    const Eigen::VectorXd &proximal_diagonal() const override;

    // entry_permitted() (virtual, shared default body) and append_diagnostics()
    // (non-virtual) are both inherited unoverridden from RestorationStrategy —
    // both read/write only entries_/iterations_in_mode_, which this class
    // shares with the base (see restoration.h).

    const ProgressMeasures &reference() const override { return reference_; }

    void note_iteration() override { ++iterations_in_mode_; }

    // --- Nested restoration surface (contract in restoration.h) ---

    bool is_nested() const override { return true; }

    void enter_nested(const ProgressMeasures &reference,
                      const Eigen::Ref<const Eigen::VectorXd> &primals,
                      const Eigen::Ref<const Eigen::VectorXd> &eq_residuals,
                      const Eigen::Ref<const Eigen::VectorXd> &iq_residuals,
                      double outer_mu) override;

    double entry_mu() const override { return resto_mu_; }

    const Eigen::VectorXd &e_pivots() const override { return e_pivots_; }
    const Eigen::VectorXd &i_pivots() const override { return i_pivots_; }

    void nested_complementarity(double &sum, double &min_comp, double &max_comp,
                                int &count) const override;
    void nested_multiplier_l1(double &l1, int &count) const override;

    void condensed_residuals(double mu, const Eigen::Ref<const Eigen::VectorXd> &eq_residuals,
                             const Eigen::Ref<const Eigen::VectorXd> &iq_residuals,
                             const Eigen::Ref<const Eigen::VectorXd> &eq_lmults,
                             const Eigen::Ref<const Eigen::VectorXd> &iq_lmults,
                             Eigen::Ref<Eigen::VectorXd> eq_rtilde_out,
                             Eigen::Ref<Eigen::VectorXd> iq_rtilde_out) const override;

    void elastic_kkt_residuals(const Eigen::Ref<const Eigen::VectorXd> &eq_residuals,
                               const Eigen::Ref<const Eigen::VectorXd> &iq_residuals,
                               const Eigen::Ref<const Eigen::VectorXd> &eq_lmults,
                               const Eigen::Ref<const Eigen::VectorXd> &iq_lmults,
                               double &eq_primal_inf, double &iq_primal_inf,
                               double &dual_inf) const override;

    void elastic_primal_inf_divided(const Eigen::Ref<const Eigen::VectorXd> &eq_residuals,
                                    const Eigen::Ref<const Eigen::VectorXd> &iq_residuals,
                                    const Eigen::VectorXd &eq_div, const Eigen::VectorXd &iq_div,
                                    double &eq_primal_inf, double &iq_primal_inf) const override;

    double nested_objective(double mu,
                            const Eigen::Ref<const Eigen::VectorXd> &primals) const override;
    void add_nested_gradient(double mu, const Eigen::Ref<const Eigen::VectorXd> &primals,
                             Eigen::Ref<Eigen::VectorXd> grad_out) const override;
    void nested_primal_diagonal(double mu, Eigen::Ref<Eigen::VectorXd> diag_out) const override;

    void recover_elastic_steps(double mu, const Eigen::Ref<const Eigen::VectorXd> &eq_lmults,
                               const Eigen::Ref<const Eigen::VectorXd> &iq_lmults,
                               const Eigen::Ref<const Eigen::VectorXd> &eq_dy,
                               const Eigen::Ref<const Eigen::VectorXd> &iq_dy) override;

    void recenter_elastics(double mu, const Eigen::Ref<const Eigen::VectorXd> &eq_residuals,
                           const Eigen::Ref<const Eigen::VectorXd> &iq_residuals) override;

    double primal_boundary_alpha(double tau) const override;
    double dual_boundary_alpha(double tau) const override;
    void apply_elastic_step(double alpha_primal, double alpha_dual) override;
    void clamp_elastic_multipliers(double mu_clip, double kappa_sigma) override;

    double trial_objective(double mu, double alpha,
                           const Eigen::Ref<const Eigen::VectorXd> &trial_primals) const override;
    void trial_residual_shift(double alpha, Eigen::Ref<Eigen::VectorXd> eq_shift_out,
                              Eigen::Ref<Eigen::VectorXd> iq_shift_out) const override;
    double trial_objective_elastic_slope() const override;
    double elastic_barrier(double mu, double alpha) const override;
    double elastic_barrier_slope(double mu) const override;

    /// Test/diagnostic observers.
    const Eigen::VectorXd &dr2() const { return dr2_; }
    const Eigen::VectorXd &snapshot() const { return x_r_; }
    double resto_mu() const { return resto_mu_; }
    int entries() const { return entries_; }
    int iterations_in_mode() const { return iterations_in_mode_; }
    int recenter_calls() const { return recenter_calls_; }

    /// Live elastic state readers: equality channel (ec_*) and inequality channel (ic_*),
    /// slacks/multipliers (n/p/zn/zp) and recovered steps (dn/dp/dzn/dzp).
    const Eigen::VectorXd &ec_n() const { return n_e_; }
    const Eigen::VectorXd &ec_p() const { return p_e_; }
    const Eigen::VectorXd &ec_zn() const { return z_ne_; }
    const Eigen::VectorXd &ec_zp() const { return z_pe_; }
    const Eigen::VectorXd &ic_n() const { return n_i_; }
    const Eigen::VectorXd &ic_p() const { return p_i_; }
    const Eigen::VectorXd &ic_zn() const { return z_ni_; }
    const Eigen::VectorXd &ic_zp() const { return z_pi_; }

    const Eigen::VectorXd &ec_dn() const { return dn_e_; }
    const Eigen::VectorXd &ec_dp() const { return dp_e_; }
    const Eigen::VectorXd &ec_dzn() const { return dzn_e_; }
    const Eigen::VectorXd &ec_dzp() const { return dzp_e_; }
    const Eigen::VectorXd &ic_dn() const { return dn_i_; }
    const Eigen::VectorXd &ic_dp() const { return dp_i_; }
    const Eigen::VectorXd &ic_dzn() const { return dzn_i_; }
    const Eigen::VectorXd &ic_dzp() const { return dzp_i_; }

  private:
    /// Initializes one channel's elastic state from residual values at the
    /// given barrier parameter (the closed-form positive-root solve). Single
    /// home of the quadratic solve — used both by the entry init (at resto_mu_)
    /// and the second-level re-center (at live mu); never duplicated.
    void init_channel(const Eigen::Ref<const Eigen::VectorXd> &residuals, double mu,
                      Eigen::VectorXd &n, Eigen::VectorXd &p, Eigen::VectorXd &zn,
                      Eigen::VectorXd &zp) const;

    /// Recomputes a channel's pivot vector from its live elastic state.
    static void update_pivots(const Eigen::VectorXd &n, const Eigen::VectorXd &p,
                              const Eigen::VectorXd &zn, const Eigen::VectorXd &zp,
                              Eigen::VectorXd &pivots);

    bool active_ = false;
    ProgressMeasures reference_;

    /// Entry snapshot (proximal center and cached D_R^2) and entry barrier.
    Eigen::VectorXd x_r_;
    Eigen::VectorXd dr2_;
    double resto_mu_ = 0.0;

    /// Live elastic state — equality channel (EC) and inequality channel (IC).
    Eigen::VectorXd n_e_, p_e_, z_ne_, z_pe_;
    Eigen::VectorXd n_i_, p_i_, z_ni_, z_pi_;

    /// Last recovered steps per channel (set by recover_elastic_steps).
    Eigen::VectorXd dn_e_, dp_e_, dzn_e_, dzp_e_;
    Eigen::VectorXd dn_i_, dp_i_, dzn_i_, dzp_i_;

    /// Cached pivot vectors (recomputed at entry and after apply_elastic_step).
    Eigen::VectorXd e_pivots_, i_pivots_;

    /// Count of second-level re-center invocations (test/diagnostic observer
    /// of the fallback; not folded into IpmResult).
    int recenter_calls_ = 0;
};

} // namespace hven::detail
