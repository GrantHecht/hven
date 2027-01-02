// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// v0.2.1: the nested l1 restoration phase inside the solver (Waechter & Biegler 2006 Sec. 3.3;
// Ipopt's IpRestoConvCheck). The presets filter_l1, soc_recovery_l1 and merit_l1 configure it.
//
// The program is Waechter & Biegler's 2000 example ("Failure of global convergence for a class
// of interior point methods for nonlinear programming", Math. Program. 88): a line-search
// interior-point method without restoration can stall at an infeasible point; the solution is
// (1, 0, 0.5). The solver's acceptance strategy is wrapped (test access)
// so the tests read what the restoration phase hands it:
//   - (d) the current value of the phase's ladder is its tested function at alpha = 0, at the
//     barrier parameter the trials use (the iteration's evaluation mu, not the governor's
//     updated one);
//   - (e) the return test compares the ORIGINAL problem's measures -- the l1 violation and the
//     original objective -- with the entry reference, not the phase's own;
//   - (f) in free mode the filter is reset every phase iteration (Ipopt's adaptive mu update
//     resets the line search whenever it computes a new mu).

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/detail/barrier/barrier_math.h>
#include <hven/detail/ipm/barrier_governor.h>
#include <hven/detail/ipm/globalization/acceptance_mode.h>
#include <hven/detail/ipm/globalization/filter_acceptance.h>
#include <hven/detail/ipm/globalization/globalization_mechanism.h>
#include <hven/detail/ipm/globalization/l1_restoration.h>
#include <hven/detail/ipm/globalization/proximal_restoration.h>
#include <hven/detail/ipm/globalization/recovery_chain.h>
#include <hven/detail/ipm/globalization/restoration.h>
#include <hven/detail/ipm/globalization/switching_acceptance.h>
#include <hven/detail/ipm/ipm_solver_impl.h>
#include <hven/detail/ipm/kkt_vector.h>
#include <hven/detail/ipm/solver_context.h>
#include <hven/detail/model/make_nlp_program.h>
#include <hven/detail/model/nlp_adapter.h>
#include <hven/detail/model/problem_access.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>

#include "model/support/hs_problems.h"
#include "support/build_fp_mode.h"
#include "support/ipm_v020_search.h"

using hven::detail::AcceptanceStrategy;
using hven::detail::IpmSolverImpl;
using hven::detail::ProgressMeasures;

// min x0  s.t.  x0^2 - x1 - 1 = 0,  x0 - x2 - 1/2 = 0,  x1, x2 >= 0.
struct WaechterBieglerExample final : hven::Nlp {
    hven::NlpDimensions dimensions() const override { return {3, 2, 4, 1}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl << -inf, 0.0, 0.0;
        xu.setConstant(inf);
        gl << 1.0, 0.5;
        gu << 1.0, 0.5;
    }
    double eval_f(hven::ConstVecRef x) const override { return x[0]; }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef g) const override { g << 1.0, 0.0, 0.0; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g << x[0] * x[0] - x[1], x[0] - x[2];
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0, 1, 1;
        c << 0, 1, 0, 2;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
        v << 2.0 * x[0], -1.0, 1.0, -1.0;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef lambda,
                      hven::VecRef v) const override {
        v << 2.0 * lambda[0];
    }
    std::string name() const override { return "WaechterBieglerExample"; }
};

// The same program with x1, x2 >= 0 written as rows instead of variable bounds.
struct WaechterBieglerRows final : hven::Nlp {
    hven::NlpDimensions dimensions() const override { return {3, 4, 6, 1}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl.setConstant(-inf);
        xu.setConstant(inf);
        gl << 1.0, 0.5, 0.0, 0.0;
        gu << 1.0, 0.5, inf, inf;
    }
    double eval_f(hven::ConstVecRef x) const override { return x[0]; }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef g) const override { g << 1.0, 0.0, 0.0; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g << x[0] * x[0] - x[1], x[0] - x[2], x[1], x[2];
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0, 1, 1, 2, 3;
        c << 0, 1, 0, 2, 1, 2;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
        v << 2.0 * x[0], -1.0, 1.0, -1.0, 1.0, 1.0;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef lambda,
                      hven::VecRef v) const override {
        v << 2.0 * lambda[0];
    }
    std::string name() const override { return "WaechterBieglerRows"; }
};

// Locally infeasible equality row: x0^2 + x1^2 + 1 = 0 has no solution; the l1 violation
// x0^2 + x1^2 + 1 has its (global) minimizer at the origin, violation 1.
struct InfeasibleCircle final : hven::Nlp {
    hven::NlpDimensions dimensions() const override { return {2, 1, 2, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl.setConstant(-std::numeric_limits<double>::infinity());
        xu.setConstant(std::numeric_limits<double>::infinity());
        gl << -1.0;
        gu << -1.0;
    }
    double eval_f(hven::ConstVecRef x) const override { return x[0] + x[1]; }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef g) const override { g << 1.0, 1.0; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g << x[0] * x[0] + x[1] * x[1];
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
        v << 2.0 * x[0], 2.0 * x[1];
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef lambda,
                      hven::VecRef v) const override {
        v << 2.0 * lambda[0], 2.0 * lambda[0];
    }
    std::string name() const override { return "InfeasibleCircle"; }
};

// One infeasible equality: x0^2 + x1^2 = -1 (bounds -1, -1 on g0 = x0^2 + x1^2), residual
// x0^2 + x1^2 + 1; and one inequality that holds strictly by 2e-6 at every point:
// g1 = -2e-6 <= 0.
struct InfeasibleCircleWithSlackInequality final : hven::Nlp {
    hven::NlpDimensions dimensions() const override { return {2, 2, 3, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl.setConstant(-std::numeric_limits<double>::infinity());
        xu.setConstant(std::numeric_limits<double>::infinity());
        gl << -1.0, -std::numeric_limits<double>::infinity();
        gu << -1.0, 0.0;
    }
    double eval_f(hven::ConstVecRef x) const override { return x[0] + x[1]; }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef g) const override { g << 1.0, 1.0; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g << x[0] * x[0] + x[1] * x[1], -2.0e-6;
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0, 1;
        c << 0, 1, 0;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
        v << 2.0 * x[0], 2.0 * x[1], 0.0;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef lambda,
                      hven::VecRef v) const override {
        v << 2.0 * lambda[0], 2.0 * lambda[0];
    }
    std::string name() const override { return "InfeasibleCircleWithSlackInequality"; }
};

// Infeasible inequality row against the variable bounds: x0 + x1 >= 3 with x0, x1 in [0, 1]; the
// l1 violation 3 - x0 - x1 is minimized at the corner (1, 1), violation 1 (both bounds active).
struct InfeasibleBox final : hven::Nlp {
    hven::NlpDimensions dimensions() const override { return {2, 1, 2, 1}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl.setZero();
        xu.setOnes();
        gl << 3.0;
        gu << std::numeric_limits<double>::infinity();
    }
    double eval_f(hven::ConstVecRef x) const override { return x[0] * x[0] + x[1] * x[1]; }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g << 2.0 * x[0], 2.0 * x[1];
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g << x[0] + x[1]; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override { v << 1.0, 1.0; }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_hessian(hven::ConstVecRef, double sigma, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v << 2.0 * sigma;
    }
    std::string name() const override { return "InfeasibleBox"; }
};

// From (-0.5, 0.1, 0.1) each nested preset enters the phase, returns and solves. From the
// paper's start (-2, 1, 1) the phase settles at (-1, 0, 0), a local minimizer of the l1
// violation (1.5), and must end there as locally infeasible.
const Eigen::Vector3d kStart(-0.5, 0.1, 0.1);

// Test access to the solver's globalization members (befriended by IpmSolverImpl).
struct NestedRestorationProbe {
    // A proximal phase on `program` at a point where it read the inequality values `g`: what the
    // two checks behind kInfeasible read of the solver.
    static void enter_proximal(IpmSolverImpl &s, NonLinearProgram &program,
                               const hven::detail::BoundSet &bounds, const Eigen::VectorXd &g) {
        s.nlp_ = &program;
        s.primal_vars_ = program.primal_vars_;
        s.slack_vars_ = program.slack_vars_;
        s.equal_cons_ = program.equal_cons_;
        s.inequal_cons_ = program.inequal_cons_;
        s.bounds_ = &bounds;
        s.restoration_ = std::make_unique<hven::detail::ProximalSwitchRestoration>();
        s.resto_ig_scratch_ = g;
    }
    static double declared_violation(const IpmSolverImpl &s, const Eigen::VectorXd &xsl,
                                     const Eigen::VectorXd &rhs) {
        return s.declared_violation_in_restoration(view(s, xsl), view(s, rhs));
    }
    static bool confirms(IpmSolverImpl &s, const Eigen::VectorXd &xsl, const Eigen::VectorXd &rhs,
                         const hven::SpMatRM &kkt) {
        s.violation_reference_.record(kkt, view(s, xsl).primals(), true);
        return s.confirms_local_infeasibility(view(s, xsl), view(s, rhs), kkt);
    }
    static hven::detail::ConstKktVector view(const IpmSolverImpl &s, const Eigen::VectorXd &v) {
        return {v, s.primal_vars_, s.slack_vars_, s.equal_cons_, s.inequal_cons_};
    }
    static std::unique_ptr<AcceptanceStrategy> &acceptance(IpmSolverImpl &s) {
        return s.acceptance_;
    }
    static bool nested_active(const IpmSolverImpl &s) {
        return s.restoration_ && s.restoration_->is_active() && s.restoration_->is_nested();
    }
    static bool monotone(const IpmSolverImpl &s) { return s.governor_->in_monotone_mode(); }
    static double tolerance_factor(const IpmSolverImpl &s) { return s.resto_tol_factor_; }
    static double step_mu(const IpmSolverImpl &s) { return s.nested_step_mu_; }
    static const hven::detail::BoundDualState &bound_duals(const IpmSolverImpl &s) {
        return s.bound_duals_;
    }
    static hven::detail::BoundDualState &bound_duals_mut(IpmSolverImpl &s) {
        return s.bound_duals_;
    }
    static const Eigen::VectorXd &entry_primals(const IpmSolverImpl &s) {
        return s.resto_entry_primals_;
    }
    static const Eigen::VectorXd &entry_z_lower(const IpmSolverImpl &s) {
        return s.resto_entry_z_lower_;
    }
    // Lower bound k's multiplier and the distance of its variable (the same index) at the entry.
    static void set_entry_pair(IpmSolverImpl &s, int k, double z, double distance) {
        s.resto_entry_z_lower_[k] = z;
        const int i = s.bounds_->lower_idx_[k];
        s.resto_entry_primals_[i] = s.bounds_->lower_val_[k] + distance;
    }
    static void complementarity(const IpmSolverImpl &s, Eigen::VectorXd slacks, Eigen::VectorXd y,
                                double &avg, double &lo, double &hi) {
        Eigen::VectorXd x(0);
        s.complementarity(x, slacks, y, avg, lo, hi);
    }
    // The aggregates after the elastic pairs of a nested phase entered with the residuals `eq`.
    static void with_elastic_pairs(IpmSolverImpl &s, const Eigen::VectorXd &eq, double &avg,
                                   double &lo, double &hi, int before) {
        s.restoration_ = std::make_unique<hven::detail::NestedL1Restoration>();
        const Eigen::VectorXd none(0);
        s.restoration_->enter_nested(ProgressMeasures{}, none, eq, none, 1.0);
        s.augment_complementarity_nested(avg, lo, hi, before);
    }
    static double original_infeasibility(IpmSolverImpl &s, const Eigen::VectorXd &eq,
                                         const Eigen::VectorXd &iq) {
        s.equal_cons_ = static_cast<int>(eq.size());
        s.inequal_cons_ = static_cast<int>(iq.size());
        s.resto_ec_scratch_ = eq;
        s.resto_ic_scratch_ = iq;
        return s.original_infeasibility_inf();
    }
    static double stashed_mu(const IpmSolverImpl &s) { return s.stashed_mu_; }
    static const Eigen::VectorXd &entry_slacks(const IpmSolverImpl &s) {
        return s.resto_entry_slacks_;
    }
    static const Eigen::VectorXd &entry_iq_mults(const IpmSolverImpl &s) {
        return s.resto_entry_iq_mults_;
    }
    // The slacks at the phase's last evaluated point: (g + s) - g of its inequality rows.
    static Eigen::VectorXd phase_slacks(const IpmSolverImpl &s) {
        return s.resto_ic_scratch_ - s.resto_ig_scratch_;
    }
    static void seed_resto_ig_scratch(IpmSolverImpl &s, double v) {
        s.resto_ig_scratch_ = Eigen::VectorXd::Constant(1, v);
    }
    static double resto_ig_scratch(const IpmSolverImpl &s) {
        return s.resto_ig_scratch_.size() > 0 ? s.resto_ig_scratch_[0] : 0.0;
    }
    static double ic_delta_last(const IpmSolverImpl &s) { return s.ic_delta_last_; }
    static void set_ic_delta_last(IpmSolverImpl &s, double v) { s.ic_delta_last_ = v; }
    static bool dc_latched(const IpmSolverImpl &s) { return s.dc_latched_; }
    static const hven::detail::BoundSet *bounds(const IpmSolverImpl &s) { return s.bounds_; }
    static std::unique_ptr<hven::detail::GlobalizationMechanism> &mechanism(IpmSolverImpl &s) {
        return s.mechanism_;
    }
    static std::unique_ptr<hven::detail::RecoveryChain> &recovery(IpmSolverImpl &s) {
        return s.recovery_;
    }
    static bool restoration_active(const IpmSolverImpl &s) {
        return s.restoration_ && s.restoration_->is_active();
    }
};

namespace {

// `reject_nested_ladder` value: every return test of the nested phase is refused.
constexpr int kRefuseReturns = -1;
// `reject_nested_ladder` value: every trial of the original problem is refused.
constexpr int kRefuseOuterTrials = -2;
// `reject_nested_ladder` value: every trial of the original problem is accepted.
constexpr int kAcceptOuterTrials = -3;

// Delegates every call to the solver's own strategy and records what the nested phase hands it.
// `reject_nested_ladder`: every trial of that nested ladder (1-based) is refused, so the ladder
// runs down to its minimum step and the trials approach the current point.
class RecordingWrapper final : public AcceptanceStrategy {
  public:
    struct Trial {
        double alpha, phi, theta, slope;
    };
    struct Ladder {
        double phi0 = 0.0, theta0 = 0.0;
        std::vector<Trial> trials;
    };

    RecordingWrapper(std::unique_ptr<AcceptanceStrategy> inner, IpmSolverImpl &impl,
                     int reject_nested_ladder)
        : inner_(std::move(inner)), impl_(impl), reject_(reject_nested_ladder) {}

    bool is_iterate_acceptable(const ProgressMeasures &current, const ProgressMeasures &trial,
                               const ProgressMeasures &pred, double objective_multiplier,
                               double step_length) override {
        if (NestedRestorationProbe::nested_active(impl_)) {
            // The acceptance history a trial is tested against holds what the trials since the
            // last reset added: every one of them must be at this trial's mu.
            const double mu = NestedRestorationProbe::step_mu(impl_);
            for (const double m : history_mus_)
                if (m != mu)
                    ++mixed_mu_trials_;
            if (std::find(history_mus_.begin(), history_mus_.end(), mu) == history_mus_.end())
                history_mus_.push_back(mu);
            if (std::find(phase_mus_.begin(), phase_mus_.end(), mu) == phase_mus_.end())
                phase_mus_.push_back(mu);
            // A ladder is the trials against one current point (second-order corrections
            // included: they test against the same current values).
            const double phi0 = current.objective + current.auxiliary;
            if (ladders_.empty() || ladders_.back().phi0 != phi0 ||
                ladders_.back().theta0 != current.infeasibility)
                ladders_.push_back({phi0, current.infeasibility, {}});
            ladders_.back().trials.push_back({step_length, trial.objective + trial.auxiliary,
                                              trial.infeasibility, -pred.objective / step_length});
            if (static_cast<int>(ladders_.size()) == reject_)
                return false;
        }
        if (reject_ == kRefuseOuterTrials && !NestedRestorationProbe::nested_active(impl_))
            return false;
        if (reject_ == kAcceptOuterTrials && !NestedRestorationProbe::restoration_active(impl_))
            return true;
        const bool accepted =
            inner_->is_iterate_acceptable(current, trial, pred, objective_multiplier, step_length);
        if (!NestedRestorationProbe::nested_active(impl_))
            if (const auto *s =
                    dynamic_cast<const hven::detail::SwitchingAcceptance *>(inner_.get()))
                if (std::find(outer_theta_max_.begin(), outer_theta_max_.end(), s->theta_max()) ==
                    outer_theta_max_.end())
                    outer_theta_max_.push_back(s->theta_max());
        return accepted;
    }
    bool is_infeasibility_sufficiently_reduced(const ProgressMeasures &reference,
                                               const ProgressMeasures &trial) const override {
        if (NestedRestorationProbe::nested_active(impl_)) {
            exits_.push_back({reference, trial});
            if (reject_ == kRefuseReturns)
                return false;
        }
        return inner_->is_infeasibility_sufficiently_reduced(reference, trial);
    }
    void reset() override {
        history_mus_.clear();
        inner_->reset();
    }
    void reset_phase() override {
        history_mus_.clear();
        inner_->reset_phase();
    }
    bool reset_barrier_history() override {
        const bool cleared = inner_->reset_barrier_history();
        if (cleared)
            history_mus_.clear();
        return cleared;
    }
    bool drives_classic_path() const override { return inner_->drives_classic_path(); }
    void notify_switch_to_feasibility(const ProgressMeasures &c) override {
        history_mus_.clear();
        {
            const auto &z = NestedRestorationProbe::bound_duals(impl_);
            double m = 0.0;
            if (z.z_lower_.size() > 0)
                m = std::max(m, z.z_lower_.maxCoeff());
            if (z.z_upper_.size() > 0)
                m = std::max(m, z.z_upper_.maxCoeff());
            bound_z_max_at_entry_.push_back(m);
        }
        if (const auto *s = dynamic_cast<const hven::detail::SwitchingAcceptance *>(inner_.get()))
            theta_max_at_entry_.push_back(s->theta_max());
        if (inject_ic_delta_last_ > 0.0)
            NestedRestorationProbe::set_ic_delta_last(impl_, inject_ic_delta_last_);
        ic_memory_at_entry_.push_back({NestedRestorationProbe::ic_delta_last(impl_),
                                       NestedRestorationProbe::dc_latched(impl_)});
        inner_->notify_switch_to_feasibility(c);
    }
    void notify_switch_to_optimality(const ProgressMeasures &c) override {
        // The return's multiplier step has been taken: what it started from and where it went.
        returns_.push_back({NestedRestorationProbe::entry_primals(impl_),
                            NestedRestorationProbe::entry_z_lower(impl_),
                            NestedRestorationProbe::bound_duals(impl_).z_lower_,
                            NestedRestorationProbe::stashed_mu(impl_),
                            rows_ != nullptr ? rows_->size() : 0,
                            NestedRestorationProbe::entry_slacks(impl_),
                            NestedRestorationProbe::entry_iq_mults(impl_),
                            NestedRestorationProbe::phase_slacks(impl_)});
        if (const auto *s = dynamic_cast<const hven::detail::SwitchingAcceptance *>(inner_.get()))
            theta_max_in_phase_.push_back(s->theta_max());
        ic_memory_at_return_.push_back({NestedRestorationProbe::ic_delta_last(impl_),
                                        NestedRestorationProbe::dc_latched(impl_)});
        inner_->notify_switch_to_optimality(c);
        if (const auto *s = dynamic_cast<const hven::detail::SwitchingAcceptance *>(inner_.get()))
            theta_max_after_return_.push_back(s->theta_max());
    }
    void append_diagnostics(hven::IpmPhaseReport &r) const override {
        inner_->append_diagnostics(r);
    }
    void retract_last_acceptance() override { inner_->retract_last_acceptance(); }
    void notify_unchecked_step() override { inner_->notify_unchecked_step(); }
    void prepare_restoration_start(const ProgressMeasures &c) override {
        inner_->prepare_restoration_start(c);
    }
    void set_roundoff_relaxation(bool on) override { inner_->set_roundoff_relaxation(on); }
    void set_published_filter_augmentation(bool on) override {
        inner_->set_published_filter_augmentation(on);
    }
    double minimum_step_length(const ProgressMeasures &c, double slope) const override {
        // With a ladder to refuse, phase ladders run down to 2^-30 so their trials approach 0.
        if (reject_ > 0 && NestedRestorationProbe::nested_active(impl_))
            return 1e-9;
        return inner_->minimum_step_length(c, slope);
    }
    double classic_line_search(hven::IpmLineSearchMode lsmode, double obj_scale, double mu,
                               double prim_obj, double barr_obj, Eigen::VectorXd &XSL,
                               Eigen::VectorXd &DXSL, Eigen::VectorXd &XSL2, Eigen::VectorXd &RHS,
                               Eigen::VectorXd &RHS2, hven::IpmIterate &Citer,
                               const std::vector<hven::IpmIterate> &iters) override {
        return inner_->classic_line_search(lsmode, obj_scale, mu, prim_obj, barr_obj, XSL, DXSL,
                                           XSL2, RHS, RHS2, Citer, iters);
    }

    const AcceptanceStrategy &inner() const { return *inner_; }

    std::vector<Ladder> ladders_;
    struct Exit {
        ProgressMeasures reference, trial;
    };
    mutable std::vector<Exit> exits_;
    // Phase trials tested against a history that holds a trial at another mu; the distinct mus
    // of the phase's trials.
    int mixed_mu_trials_ = 0;
    std::vector<double> phase_mus_;
    // theta_max of a switching strategy at each restoration entry (the original problem's), at
    // the return before and after notify_switch_to_optimality.
    std::vector<double> theta_max_at_entry_, theta_max_in_phase_, theta_max_after_return_;
    // The distinct theta_max values the original problem's trials were tested under.
    std::vector<double> outer_theta_max_;
    std::vector<double> history_mus_;
    // The largest variable-bound multiplier at each restoration entry (after the entry init).
    std::vector<double> bound_z_max_at_entry_;
    // At each return: the entry primals and lower-bound multipliers, the returned lower-bound
    // multipliers, and the outer mu.
    // row: the index the next recorded row takes (the returned point's).
    // s_entry, y_entry, s_returned: the inequality rows' slacks and multipliers at the entry, and
    // the slacks at the returned point.
    struct Return {
        Eigen::VectorXd x_entry, z_entry, z_returned;
        double mu;
        std::size_t row;
        Eigen::VectorXd s_entry, y_entry, s_returned;
    };
    std::vector<Return> returns_;
    // The inertia-correction memory (delta_w^last, the degeneracy latch) at each entry, before the
    // phase starts, and at each return (or teardown).
    std::vector<std::pair<double, bool>> ic_memory_at_entry_, ic_memory_at_return_;
    // When positive: the original problem's delta_w^last is set to this at each entry, before the
    // solver keeps it (the solver calls notify_switch_to_feasibility first), so every entry
    // carries a memory of its own whatever the trajectory did.
    double inject_ic_delta_last_ = 0.0;
    // The rows recorded so far (set by run_with).
    const std::vector<Eigen::VectorXd> *rows_ = nullptr;

  private:
    std::unique_ptr<AcceptanceStrategy> inner_;
    IpmSolverImpl &impl_;
    int reject_;
};

struct SolveRecord {
    hven::IpmResult result;
    RecordingWrapper *wrapper = nullptr;
    std::vector<Eigen::VectorXd> xs;
    std::vector<Eigen::VectorXd> lambdas; // the row multipliers, beside xs
    std::vector<std::size_t> nested_free_filter_sizes;
    std::vector<double> nested_tolerance_factors;
    std::vector<bool> recovering;
    // The program outlives the solver (declared first, destroyed last): after the solve the
    // solver still points into it (NestedRestorationProbe::bounds reads its BoundSet).
    std::shared_ptr<hven::detail::NonLinearProgram> program;
    std::unique_ptr<hven::IpmSolver> solver;
};

// @p on_row: called after each row is recorded, with the solver and the number of rows so far.
using RowHook = std::function<void(IpmSolverImpl &, std::size_t)>;

SolveRecord run_with(hven::IpmOptions o, int reject_nested_ladder, const Eigen::VectorXd &start,
                     const std::shared_ptr<hven::Nlp> &nlp = nullptr,
                     const RowHook &on_row = nullptr);

SolveRecord run(const char *preset, int reject_nested_ladder = 0,
                const Eigen::Vector3d &start = kStart, bool alpha_min_ladder = false) {
    // The preset on the v0.2.0 keys, which these cases were written against (0.2.1 turned the keys
    // on by default); alpha_min_ladder adds the two keys of the earlier new-search arm.
    hven::IpmOptions o = hven::test_support::ipm_v020_keys(hven::ipm_preset(preset));
    if (alpha_min_ladder) {
        o.experimental.set("ipm.line_search_alpha_min", "true");
        o.experimental.set("ipm.barrier_model_slope", "true");
    }
    return run_with(o, reject_nested_ladder, start);
}

SolveRecord run_with(hven::IpmOptions o, int reject_nested_ladder, const Eigen::VectorXd &start,
                     const std::shared_ptr<hven::Nlp> &nlp, const RowHook &on_row) {
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.phases = {hven::IpmPhase::kOptimize};
    SolveRecord r;
    r.solver = std::make_unique<hven::IpmSolver>(o);
    IpmSolverImpl &impl = hven::detail::IpmSolverAccess::impl(*r.solver);
    r.solver->set_iteration_callback(
        [&](const hven::IterationEvent &e) {
            auto &acc = NestedRestorationProbe::acceptance(impl);
            if (r.wrapper == nullptr) {
                auto w =
                    std::make_unique<RecordingWrapper>(std::move(acc), impl, reject_nested_ladder);
                r.wrapper = w.get();
                r.wrapper->rows_ = &r.xs;
                acc = std::move(w);
            }
            r.xs.emplace_back(e.x);
            r.lambdas.emplace_back(e.lambda);
            r.recovering.push_back(e.recovering);
            if (on_row)
                on_row(impl, r.xs.size());
            if (NestedRestorationProbe::nested_active(impl))
                r.nested_tolerance_factors.push_back(
                    NestedRestorationProbe::tolerance_factor(impl));
            const auto *filter =
                dynamic_cast<const hven::detail::FilterAcceptance *>(&r.wrapper->inner());
            if (filter != nullptr && NestedRestorationProbe::nested_active(impl) &&
                !NestedRestorationProbe::monotone(impl))
                r.nested_free_filter_sizes.push_back(filter->filter_size());
            return hven::CallbackAction::kContinue;
        },
        hven::IterationPayload::kVectors);
    r.program = hven::detail::make_nlp_program(
        nlp ? nlp
            : std::static_pointer_cast<hven::Nlp>(std::make_shared<WaechterBieglerExample>()));
    r.result = r.solver->solve(hven::detail::problem_ref(*r.program), start);
    return r;
}

double l1_violation(const Eigen::VectorXd &x) {
    return std::abs(x[0] * x[0] - x[1] - 1.0) + std::abs(x[0] - x[2] - 0.5);
}

// v0.2.1: a nested return puts the original problem's theta_max back. The phase starts at its
// own theta_0 = 0 (theta_max 1e4); left in force, its ceiling would refuse every original trial
// above 1e4. Here the start is scaled so the original pair is not 1e4 itself.
TEST(NestedRestorationSolver, TheReturnRestoresTheOriginalProblemsThetaMax) {
    for (const bool key : {false, true}) {
        SCOPED_TRACE(key);
        const SolveRecord r = run("filter_l1", 0, kStart, key);
        ASSERT_NE(r.wrapper, nullptr);
        ASSERT_FALSE(r.wrapper->theta_max_after_return_.empty()) << "no nested return";
        for (std::size_t i = 0; i < r.wrapper->theta_max_after_return_.size(); ++i) {
            SCOPED_TRACE(i);
            EXPECT_EQ(r.wrapper->theta_max_after_return_[i], r.wrapper->theta_max_at_entry_[i]);
            EXPECT_NE(r.wrapper->theta_max_in_phase_[i], r.wrapper->theta_max_at_entry_[i])
                << "vacuous: the phase's pair equals the original one";
        }
    }
}

// v0.2.1: under ipm.line_search_alpha_min the original problem's theta_min/theta_max are fixed
// for the phase of the solve (W&B 2006: from x_0; Ipopt: once per acceptor): its trials see one
// theta_max through mu events and nested phases. Off the key every mu event re-derives it.
TEST(NestedRestorationSolver, UnderTheAlphaMinKeyTheOriginalThetaMaxIsFixedForTheSolve) {
    const SolveRecord off = run("filter_l1", 0, kStart, false);
    ASSERT_NE(off.wrapper, nullptr);
    EXPECT_GT(off.wrapper->outer_theta_max_.size(), 1u) << "vacuous: no re-derivation off the key";
    const SolveRecord on = run("filter_l1", 0, kStart, true);
    ASSERT_NE(on.wrapper, nullptr);
    EXPECT_EQ(on.wrapper->outer_theta_max_.size(), 1u);
}

// End to end: each nested preset enters the phase on this program, returns, and solves it.
TEST(NestedRestorationSolver, TheNestedPresetsSolveTheWaechterBieglerExample) {
    for (const char *preset : {"filter_l1", "soc_recovery_l1", "merit_l1"}) {
        SCOPED_TRACE(preset);
        const SolveRecord r = run(preset);
        EXPECT_EQ(r.result.status, hven::SolveStatus::kOptimal)
            << r.result.message << " entries " << r.result.counters.restoration_entries
            << " iterations " << r.result.iterations << " x " << r.result.x.transpose()
            << " nested ladders " << r.wrapper->ladders_.size() << " exits "
            << r.wrapper->exits_.size();
        EXPECT_GE(r.result.counters.restoration_entries, 1);
        EXPECT_NEAR(r.result.x[0], 1.0, 1e-5);
        EXPECT_NEAR(r.result.x[2], 0.5, 1e-5);
    }
}

// `ipm.slack_multiplier_clamp` inside the nested phase: the elastic step is committed before the
// clamp (not twice, not skipped) and the elastic clamp runs on the live strategy. On this program
// no product leaves the kappa_sigma band, so the key on is the key off iterate for iterate.
TEST(NestedRestorationSolver, TheSlackMultiplierClampKeepsANonBindingPhaseIdentical) {
    for (const char *preset : {"filter_l1", "soc_recovery_l1", "merit_l1"}) {
        SCOPED_TRACE(preset);
        hven::IpmOptions on = hven::test_support::ipm_v020_keys(hven::ipm_preset(preset));
        on.experimental.set("ipm.slack_multiplier_clamp", "true");
        const SolveRecord a = run(preset);
        const SolveRecord b = run_with(on, 0, kStart);
        EXPECT_GE(b.result.counters.restoration_entries, 1);
        EXPECT_EQ(b.result.status, a.result.status) << b.result.message;
        ASSERT_EQ(b.xs.size(), a.xs.size());
        for (std::size_t k = 0; k < a.xs.size(); k++)
            EXPECT_EQ(b.xs[k], a.xs[k]) << "event " << k;
    }
}

// (e) The return test reads the original problem: its infeasibility is the l1 violation of an
// iterate of the solve, its objective that iterate's objective (scale 1 on this program) -- not
// the infinity norm, and not the restoration objective rho sum(n + p) + proximal term.
TEST(NestedRestorationSolver, TheReturnTestComparesTheOriginalProblemsMeasures) {
    for (const char *preset : {"filter_l1", "merit_l1"}) {
        SCOPED_TRACE(preset);
        const SolveRecord r = run(preset);
        ASSERT_NE(r.wrapper, nullptr);
        ASSERT_FALSE(r.wrapper->exits_.empty()) << "the phase must reach its return test";
        for (const auto &ex : r.wrapper->exits_) {
            bool matched = false;
            for (const Eigen::VectorXd &x : r.xs) {
                if (std::abs(l1_violation(x) - ex.trial.infeasibility) <=
                        1e-12 * std::max(1.0, l1_violation(x)) &&
                    std::abs(x[0] - ex.trial.objective) <= 1e-12 * std::max(1.0, std::abs(x[0])))
                    matched = true;
            }
            EXPECT_TRUE(matched) << "theta " << ex.trial.infeasibility << " objective "
                                 << ex.trial.objective;
            // The reference is the entry point's, on the same measure.
            EXPECT_GT(ex.reference.infeasibility, 0.0);
        }
    }
}

// (f) Free mode inside the phase (the monitored governor of filter_l1): the filter is reset every
// iteration, so after an iteration it holds at most the one entry that iteration's step added.
// Every return is refused so the phase runs several iterations (from kStart, with the bound
// multipliers entering at min{rho, z}, it returns after one).
TEST(NestedRestorationSolver, FreeModeResetsTheFilterEveryPhaseIteration) {
    const SolveRecord r = run("filter_l1", kRefuseReturns);
    ASSERT_GE(r.nested_free_filter_sizes.size(), 2U) << "free-mode phase iterations must run";
    for (const std::size_t n : r.nested_free_filter_sizes)
        EXPECT_LE(n, 1U);
}

// (d) The ladder's current value is the tested function at alpha = 0 at the trials' mu: every
// trial of a phase ladder refused down to the minimum step, the trials extrapolate to it. Ladder
// 2 is the first after a free-mode mu update inside the phase; a current value taken at the
// updated mu is off by the mu change times the log-barrier sum.
TEST(NestedRestorationSolver, TheLadderCurrentValueIsTheTrialFunctionAtZero) {
    // The minimum-step ladder (ipm.line_search_alpha_min) runs a refused ladder down to the
    // acceptance test's minimum step, which the wrapper sets near 0.
    // The fixture needs a phase with a second ladder; which start gives one depends on the outer
    // path (the soft step's R-3 test moved kStart's: its phase now returns after one ladder), so
    // the first start of these that has one is tested -- and one must.
    SolveRecord r;
    bool found = false;
    for (const Eigen::Vector3d &start :
         {kStart, Eigen::Vector3d(-1.0, 0.1, 0.1), Eigen::Vector3d(-2.0, 0.1, 0.1),
          Eigen::Vector3d(-0.25, 0.1, 0.1), Eigen::Vector3d(-0.75, 0.1, 0.1)}) {
        r = run("filter_l1", 2, start, true);
        if (r.wrapper != nullptr && r.wrapper->ladders_.size() >= 2U &&
            r.wrapper->ladders_[1].trials.size() >= 20U) {
            found = true;
            break;
        }
    }
    ASSERT_TRUE(found) << "no start ran a second refused phase ladder";
    const auto &ladder = r.wrapper->ladders_[1];
    auto trials = ladder.trials;
    std::sort(trials.begin(), trials.end(),
              [](const auto &a, const auto &b) { return a.alpha < b.alpha; });
    const auto &t1 = trials[0];
    const auto &t2 = trials[1];
    ASSERT_LT(t1.alpha, t2.alpha);
    ASSERT_LT(t1.alpha, 1e-3);
    // Every term of the phase's tested function is convex along the step (linear elastic and
    // objective terms, the convex proximal term, log-barriers of affine arguments), so phi(0)
    // is bracketed: above the secant through the two smallest rungs extrapolated to 0, below
    // phi(alpha_1) - alpha_1 phi'(0), phi'(0) the barrier model slope the ladder was handed
    // (ipm.barrier_model_slope). A current value at another mu falls outside the bracket.
    const double secant = t1.phi - t1.alpha * (t2.phi - t1.phi) / (t2.alpha - t1.alpha);
    const double tangent = t1.phi - t1.alpha * t1.slope;
    const double tol = 1e-10 * std::max(1.0, std::abs(ladder.phi0));
    EXPECT_GE(ladder.phi0, secant - tol);
    EXPECT_LE(ladder.phi0, tangent + tol);
    // (b) on the same ladder: the infeasibility the trials approach is the current one.
    EXPECT_NEAR(t1.theta, ladder.theta0, 1e-6 * std::max(1.0, ladder.theta0));
}

// The configurations that run the nested phase: the three presets, and the new line search
// (ipm.line_search_alpha_min, barrier_model_slope, acceptance_reset_on_free_mu,
// perturbed_pivot_curvature_test) with restoration_mode = l1_nested over the filter and over the
// funnel.
std::vector<std::pair<std::string, hven::IpmOptions>> nested_configurations() {
    std::vector<std::pair<std::string, hven::IpmOptions>> out;
    // Each on the v0.2.0 keys (see run()); the two "new search" arms are the four-key arm of
    // v0.2.1, not the 0.2.1 default.
    for (const char *preset : {"filter_l1", "soc_recovery_l1", "merit_l1"})
        out.emplace_back(preset, hven::test_support::ipm_v020_keys(hven::ipm_preset(preset)));
    for (const bool funnel : {false, true}) {
        hven::IpmOptions o = hven::test_support::ipm_v020_keys(hven::IpmOptions{});
        o.advanced.restoration_mode = hven::IpmRestorationMode::kL1Nested;
        if (funnel)
            o.advanced.acceptance_mode = hven::IpmAcceptanceMode::kFunnel;
        for (const char *k :
             {"ipm.line_search_alpha_min", "ipm.barrier_model_slope",
              "ipm.acceptance_reset_on_free_mu", "ipm.perturbed_pivot_curvature_test"})
            o.experimental.set(k, "true");
        out.emplace_back(funnel ? "new search, funnel" : "new search, filter", o);
    }
    return out;
}

// v0.2.1, the experimental `ipm.primal_divergence_test`. With the unit multiplier start the new
// search diverges on the infeasible circle (filter: f-type steps through x ~ 0, where J = 2x
// vanishes, drive y past 1e15) and on the infeasible box (funnel: x pinned at (1, 1), full dual
// steps drive the multipliers past 1e15), in both cases on the stationarity threshold, before any
// restoration entry. Ipopt has no such test and reaches restoration and local infeasibility on
// the circle; on the key both end locally infeasible at the l1 minimiser (violation 1).
TEST(NestedRestorationSolver, UnderThePrimalDivergenceTestInfeasibleProgramsEndLocallyInfeasible) {
    const auto configurations = nested_configurations();
    for (const bool box : {false, true}) {
        SCOPED_TRACE(box ? "InfeasibleBox, funnel" : "InfeasibleCircle, filter");
        hven::IpmOptions o = configurations[box ? 4 : 3].second;
        o.experimental.set("ipm.unit_multiplier_start", "true");
        const auto solve = [&](const hven::IpmOptions &options) {
            return box ? run_with(options, 0, Eigen::Vector2d(0.5, 0.5),
                                  std::make_shared<InfeasibleBox>())
                       : run_with(options, 0, Eigen::Vector2d(1.0, 0.5),
                                  std::make_shared<InfeasibleCircle>());
        };
        const SolveRecord off = solve(o);
        EXPECT_EQ(off.result.status, hven::SolveStatus::kDiverging) << off.result.message;
        EXPECT_EQ(off.result.counters.restoration_entries, 0);
        o.experimental.set("ipm.primal_divergence_test", "true");
        const SolveRecord on = solve(o);
        EXPECT_EQ(on.result.status, hven::SolveStatus::kInfeasible) << on.result.message;
        EXPECT_GE(on.result.counters.restoration_entries, 1);
        EXPECT_NEAR(box ? 3.0 - on.result.x[0] - on.result.x[1] : on.result.x.squaredNorm() + 1.0,
                    1.0, 1e-6);
    }
}

// v0.2.1 H1, the experimental `ipm.undamped_bound_multiplier_step` inside the nested phase. On
// InfeasibleCircle (one equality row, no variable bounds, no inequality rows) the only multipliers
// the key moves are the phase's elastic ones (z_n, z_p): every iterate up to the first phase step
// the line search shortened is the same with and without the key, and the step after it differs
// (its direction reads the elastic multipliers the shortened step left).
TEST(NestedRestorationSolver, TheUndampedMultiplierStepMovesTheElasticMultipliersUndamped) {
    int differing = 0;
    for (const auto &[name, options] : nested_configurations()) {
        SCOPED_TRACE(name);
        hven::IpmOptions on = options;
        on.experimental.set("ipm.undamped_bound_multiplier_step", "true");
        const SolveRecord a =
            run_with(options, 0, Eigen::Vector2d(1.0, 0.5), std::make_shared<InfeasibleCircle>());
        const SolveRecord b =
            run_with(on, 0, Eigen::Vector2d(1.0, 0.5), std::make_shared<InfeasibleCircle>());
        if (a.result.counters.restoration_entries == 0)
            continue;
        std::size_t k = 0;
        while (k < a.xs.size() && k < b.xs.size() && a.xs[k] == b.xs[k])
            k++;
        if (k == a.xs.size() && k == b.xs.size())
            continue;
        differing++;
        // The first difference follows a step taken inside the phase.
        ASSERT_GT(k, 0u);
        EXPECT_TRUE(a.recovering[k - 1]) << "first difference at event " << k;
        EXPECT_TRUE(b.recovering[k - 1]) << "first difference at event " << k;
    }
    EXPECT_GE(differing, 1) << "vacuous: no configuration took a shortened phase step";
}

// v0.2.1 H5. The solve-equations phase's feasibility-stall entry is a restoration entry door like
// the others: an open watchdog window cancels to its reference point first (Ipopt: StopWatchDog
// before any restoration call) instead of entering from a relaxed trial point. The fixture is the
// stalling solve-equations stage of test_ipm_stop_reason.cpp (c(x) = 1 + 1e-4 x0 + x0^10 = 0, no
// real root; its first restoration entry is the stall door's), with the solver's recovery chain
// wrapped so a watchdog window is open from the first iteration until something cancels it (the
// reference point is the iterate the cancel is called at). Before: the door entered restoration
// with the window open and nothing cancelled it.
namespace {

// min x1  s.t.  1 + 1e-4 x0 + x0^10 = 0.
struct PowerSpike final : hven::Nlp {
    hven::NlpDimensions dimensions() const override { return {2, 1, 2, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl << -inf, -inf;
        xu << inf, inf;
        gl << 0.0;
        gu << 0.0;
    }
    double eval_f(hven::ConstVecRef x) const override { return x[1]; }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef g) const override { g << 0.0, 1.0; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g[0] = 1.0 + 1.0e-4 * x[0] + std::pow(x[0], 10);
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
        v << 1.0e-4 + 10.0 * std::pow(x[0], 9), 0.0;
    }
    void eval_hessian(hven::ConstVecRef x, double, hven::ConstVecRef lambda,
                      hven::VecRef v) const override {
        v << lambda[0] * 90.0 * std::pow(x[0], 8), 0.0;
    }
    std::string name() const override { return "PowerSpike"; }
};

// Delegates to the solver's chain; a watchdog window is open until the first cancel, which
// reverts to the point it is called at.
class OpenWindowRecovery final : public hven::detail::RecoveryChain {
  public:
    OpenWindowRecovery(std::unique_ptr<RecoveryChain> inner, const IpmSolverImpl &impl)
        : inner_(std::move(inner)), impl_(impl) {}
    Action on_step_rejected(hven::IpmIterate &Citer, const std::vector<hven::IpmIterate> &iters,
                            hven::detail::SolverContext &ctx, AcceptanceStrategy &acceptance,
                            hven::detail::GlobalizationMechanism &mechanism,
                            hven::IpmLineSearchMode lsmode, double obj_scale, double mu,
                            double prim_obj, double barr_obj, Eigen::VectorXd &XSL,
                            Eigen::VectorXd &DXSL, Eigen::VectorXd &XSL2, Eigen::VectorXd &RHS,
                            Eigen::VectorXd &RHS2, double &alpha, double &alphap, double &alphad,
                            hven::Index &soc_steps, int &resolved_depth,
                            hven::Index &watchdog_activations) override {
        return inner_->on_step_rejected(Citer, iters, ctx, acceptance, mechanism, lsmode, obj_scale,
                                        mu, prim_obj, barr_obj, XSL, DXSL, XSL2, RHS, RHS2, alpha,
                                        alphap, alphad, soc_steps, resolved_depth,
                                        watchdog_activations);
    }
    void notify_step_accepted() override { inner_->notify_step_accepted(); }
    void reset() override { inner_->reset(); }
    bool in_watchdog() const override { return open_ || inner_->in_watchdog(); }
    bool cancel_watchdog(Eigen::VectorXd &XSL, hven::detail::SolverContext &ctx) override {
        if (open_) {
            open_ = false;
            ++cancels_;
            cancelled_outside_restoration_ = !NestedRestorationProbe::restoration_active(impl_);
            return true;
        }
        return inner_->cancel_watchdog(XSL, ctx);
    }

    bool open_ = true;
    int cancels_ = 0;
    bool cancelled_outside_restoration_ = false;

  private:
    std::unique_ptr<RecoveryChain> inner_;
    const IpmSolverImpl &impl_;
};

} // namespace

TEST(NestedRestorationSolver, TheSolveEquationsStallEntryCancelsAnOpenWatchdogWindowFirst) {
    hven::IpmOptions o;
    o.phases = {hven::IpmPhase::kSolve};
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.advanced.acceptance_mode = hven::IpmAcceptanceMode::kClassicMerit;
    o.advanced.barrier_governor_mode = hven::IpmBarrierGovernorMode::kClassicAdaptive;
    o.common.max_iterations = 600;
    o.common.optimality_tol = 1.0e-8;
    o.common.feasibility_tol = 0.02;
    o.termination.complementarity_tol = 1.0e-8;
    o.termination.acceptable_stationarity_tol = 1.0e-6;
    o.termination.acceptable_equality_tol = 0.2;
    o.termination.acceptable_inequality_tol = 0.2;
    o.termination.acceptable_complementarity_tol = 1.0e-6;
    o.termination.divergence_stationarity_tol = 1.0e300;
    o.termination.divergence_equality_tol = 1.0e300;
    o.termination.divergence_inequality_tol = 1.0e300;
    o.termination.divergence_complementarity_tol = 1.0e300;
    o.advanced.restoration_mode = hven::IpmRestorationMode::kL1Nested;
    o.advanced.max_restoration_entries = 1;

    hven::IpmSolver solver(o);
    IpmSolverImpl &impl = hven::detail::IpmSolverAccess::impl(solver);
    OpenWindowRecovery *spy = nullptr;
    int cancels_at_first_entry = -1;
    solver.set_iteration_callback([&](const hven::IterationEvent &e) {
        if (spy == nullptr) {
            auto &chain = NestedRestorationProbe::recovery(impl);
            auto w = std::make_unique<OpenWindowRecovery>(std::move(chain), impl);
            spy = w.get();
            chain = std::move(w);
        }
        if (e.recovering && cancels_at_first_entry < 0)
            cancels_at_first_entry = spy->cancels_;
        return hven::CallbackAction::kContinue;
    });
    const auto program = hven::detail::make_nlp_program(std::make_shared<PowerSpike>());
    const hven::IpmResult r =
        solver.solve(hven::detail::problem_ref(*program), Eigen::Vector2d(0.0, 0.0));
    ASSERT_NE(spy, nullptr);
    EXPECT_GE(r.counters.restoration_entries, 1) << r.message;
    // The window was cancelled before the first entry, outside restoration, and the entry followed
    // (from the reference point, the window closed).
    EXPECT_EQ(cancels_at_first_entry, 1);
    EXPECT_EQ(spy->cancels_, 1);
    EXPECT_TRUE(spy->cancelled_outside_restoration_);
}

// The tiny-step rule's request (two consecutive tiny steps ask the next iteration to reduce the
// barrier parameter, or to stop when there is none left to reduce) does not act inside a
// restoration phase. A phase of the solve-equations stage can start between the two: the stall
// test runs at the top of the iteration, before the request is read.
//
// The program walks the start 94 to the entry. Its one row c(x) = 0 has the violation 1 at the
// start and 2 from the first step on, so the stall test fires at iteration 50, and its derivative
// sets the length of each Newton step -c/c':
//   iterations 0 to 44    x = 94 - 2k, steps of -2
//   iterations 45 to 47   from x = 4 to 2^-10, to 2^-34, to 0 (in stages, so that an error of 1e-8
//                         relative to each step leaves x far below the next steps)
//   iterations 48 and 49  x = 0 and -1e-15, steps of -1e-15: tiny (below 10 eps (1 + |x|))
//   the phase, from x = -2e-15: a step of -2, to a point with c = 0
// The solve must go through the phase to that point, a solution. With the request acting in the
// phase the solve ends kStalled at the phase's first iterate instead. The violation and the
// derivative are functions of x alone, as the callbacks must be: a program that changed them
// between iterations would be read at the old values wherever the iterate did not move (the
// evaluations are kept per iterate), and a tiny step can leave it where it was.
namespace {

struct StagedRow final : hven::Nlp {
    static constexpr double kStart = 94.0;
    static constexpr double kTinyStep = 1.0e-15;
    static double value(double x) { return x > kStart - 1.0 ? 1.0 : (x > -1.0 ? 2.0 : 0.0); }
    static double newton_step(double x) {
        if (x > 5.0)
            return -2.0;
        if (x > 2.0)
            return 0x1p-10 - x;
        if (x > 0x1p-20)
            return 0x1p-34 - x;
        if (x > 0x1p-40)
            return -x;
        if (x > -1.5 * kTinyStep)
            return -kTinyStep;
        return -2.0;
    }
    hven::NlpDimensions dimensions() const override { return {1, 1, 1, 1}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl << -inf;
        xu << inf;
        gl << 0.0;
        gu << 0.0;
    }
    double eval_f(hven::ConstVecRef) const override { return 0.0; }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef g) const override { g << 0.0; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g << value(x[0]); }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef a) const override {
        const double c = value(x[0]);
        a << (c > 0.0 ? -c / newton_step(x[0]) : 1.0);
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef, hven::VecRef h) const override {
        h << 1.0;
    }
    std::string name() const override { return "StagedRow"; }
};

} // namespace

TEST(ProximalRestorationSolver, ATinyStepRequestFromBeforeThePhaseDoesNotEndTheSolveInIt) {
    hven::IpmOptions o;
    o.phases = {hven::IpmPhase::kSolve};
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.common.max_iterations = 200;
    o.advanced.solve_line_search_mode = hven::IpmLineSearchMode::kAugmentedLagrangian;
    o.advanced.restoration_mode = hven::IpmRestorationMode::kProximalSwitch;
    o.advanced.max_restoration_entries = 1;
    // No barrier schedule without a barrier term, so the request is to stop, not to reduce mu.
    o.experimental.set("ipm.monotone_barrier", "false");
    // The multiplier of the earlier iterations times the 2e15 derivative is not divergence.
    o.termination.divergence_stationarity_tol = 1.0e300;

    hven::IpmSolver solver(o);
    IpmSolverImpl &impl = hven::detail::IpmSolverAccess::impl(solver);
    const auto nlp = std::make_shared<StagedRow>();
    bool wrapped = false;
    int outer_rows = 0, phase_rows = 0;
    solver.set_iteration_callback([&](const hven::IterationEvent &e) {
        if (!wrapped) {
            auto &acc = NestedRestorationProbe::acceptance(impl);
            acc = std::make_unique<RecordingWrapper>(std::move(acc), impl, kAcceptOuterTrials);
            wrapped = true;
        }
        if (e.recovering)
            ++phase_rows;
        else if (phase_rows == 0)
            ++outer_rows;
        return hven::CallbackAction::kContinue;
    });
    const auto program = hven::detail::make_nlp_program(nlp);
    const hven::IpmResult r = solver.solve(hven::detail::problem_ref(*program),
                                           Eigen::VectorXd::Constant(1, StagedRow::kStart));
    // The fixture's premise: the two tiny steps are the last two before the entry.
    ASSERT_EQ(r.counters.restoration_entries, 1) << r.message;
    ASSERT_EQ(outer_rows, 50);
    ASSERT_EQ(r.counters.diagnostics.experimental.get("ipm.line_search_tiny_steps"), 2);
    ASSERT_GE(phase_rows, 1);
    EXPECT_EQ(r.status, hven::SolveStatus::kOptimal) << r.message;
    EXPECT_EQ(StagedRow::value(r.x[0]), 0.0) << r.x[0];
}

// v0.2.1 H4. Under ipm.line_search_alpha_min with nested restoration a failed line search at an
// acceptable iterate ends the solve there (Ipopt BacktrackingLineSearch::FindAcceptableTrialPoint:
// CurrentIsAcceptable before the almost-feasible guard and PerformRestoration). Every original
// trial is refused and the acceptable tolerances admit every iterate (the soft steps take the
// stationarity residual to 6e14 on this fixture): the soft restoration steps run until one fails,
// then the solve stops at the acceptable point instead of entering the phase. Before: the
// acceptable test ran only when the entry was refused, so the phase was entered (at iteration 6).
TEST(NestedRestorationSolver, UnderTheAlphaMinKeyAnAcceptableIterateEndsTheSolveBeforeRestoration) {
    const auto configurations = nested_configurations();
    for (const std::size_t c : {std::size_t{3}, std::size_t{4}}) {
        SCOPED_TRACE(configurations[c].first);
        hven::IpmOptions o = configurations[c].second;
        o.termination.acceptable_stationarity_tol = 1.0e30;
        o.termination.acceptable_equality_tol = 1.0e30;
        o.termination.acceptable_inequality_tol = 1.0e30;
        o.termination.acceptable_complementarity_tol = 1.0e30;
        o.termination.divergence_stationarity_tol = 1.0e300;
        o.termination.divergence_equality_tol = 1.0e300;
        o.termination.divergence_inequality_tol = 1.0e300;
        o.termination.divergence_complementarity_tol = 1.0e300;
        const SolveRecord r = run_with(o, kRefuseOuterTrials, kStart);
        EXPECT_EQ(r.result.status, hven::SolveStatus::kAcceptable) << r.result.message;
        EXPECT_EQ(r.result.counters.restoration_entries, 0);
        EXPECT_NE(r.result.message.find("not entered from an acceptable point"), std::string::npos)
            << r.result.message;
    }
}

// W&B 2006 Sec. 3.3.1 starts the phase at z̄_0 = min{rho, z_k} (Ipopt RestoIterateInitializer: z_L,
// z_U, v_L, v_U alike), the variable-bound multipliers included. The bound multipliers of the
// start row are raised to 5e3 and every original trial is refused, so the phase is entered at
// the next iteration with z = 5e3 (a rejected step moves no multiplier). Before: only the
// inequality multipliers were clamped; the bound multipliers entered the phase at 5e3.
TEST(NestedRestorationSolver, ThePhaseStartsTheBoundMultipliersAtMostRho) {
    const RowHook raise = [](IpmSolverImpl &impl, std::size_t rows) {
        if (rows == 1)
            NestedRestorationProbe::bound_duals_mut(impl).z_lower_.setConstant(5.0e3);
    };
    const SolveRecord r =
        run_with(hven::ipm_preset("filter_l1"), kRefuseOuterTrials, kStart, nullptr, raise);
    ASSERT_NE(r.wrapper, nullptr);
    ASSERT_GE(r.result.counters.restoration_entries, 1);
    ASSERT_FALSE(r.wrapper->bound_z_max_at_entry_.empty());
    EXPECT_EQ(r.wrapper->bound_z_max_at_entry_.front(), hven::detail::kRestoPenaltyParameter);
}

// W&B 2006 Sec. 3.3.1: on the return "we pretend that the entire progress during the restoration
// phase was one single step", from the ENTRY iterate (Ipopt ComputeBoundMultiplierStep on the
// original problem's current iterate, frozen at the entry): every bound multiplier returns as
// z_entry + alpha dz, dz = [mu + z_entry (d_entry - d_trial)] / d_entry - z_entry, one alpha in
// (0, 1] for all. Before: dz = mu / d_trial - z_phase, from the phase's own multipliers.
TEST(NestedRestorationSolver, TheReturnsMultiplierStepIsOneStepFromTheEntryIterate) {
    // Returns whose multipliers were not reset to 1 (an entry iterate at the bounds carries
    // z ~ mu / d of 1e12, and any step from it leaves z above the reset threshold).
    int checked = 0;
    for (const double x0 : {-3.0, -2.5, -2.0, -1.5, -1.0, -0.5, 0.0})
        for (const double x12 : {0.1, 1.0, 3.0}) {
            SCOPED_TRACE("from x0 " + std::to_string(x0) + ", x1 = x2 = " + std::to_string(x12));
            const SolveRecord r =
                run_with(hven::test_support::ipm_v020_keys(hven::ipm_preset("filter_l1")), 0,
                         Eigen::Vector3d(x0, x12, x12));
            ASSERT_NE(r.wrapper, nullptr);
            const hven::detail::BoundSet *b =
                NestedRestorationProbe::bounds(hven::detail::IpmSolverAccess::impl(*r.solver));
            ASSERT_NE(b, nullptr);
            ASSERT_EQ(b, &r.program->variable_bound_set());
            ASSERT_GT(b->lower_idx_.size(), 0) << "the alpha loop below runs over these";
            for (std::size_t n = 0; n < r.wrapper->returns_.size(); ++n) {
                const auto &ret = r.wrapper->returns_[n];
                // The returned point is the next row recorded, an original-problem row (none, or a
                // phase row: the phase ended the solve, notify_switch_to_optimality was its
                // teardown, not a return).
                if ((ret.z_returned.array() == 1.0).all() || ret.row >= r.xs.size() ||
                    r.recovering[ret.row])
                    continue;
                ++checked;
                const Eigen::VectorXd &x_trial = r.xs[ret.row];
                double alpha = -1.0;
                for (std::size_t k = 0; k < b->lower_idx_.size(); ++k) {
                    const int i = b->lower_idx_[k];
                    const double l = b->lower_val_[k];
                    const double d_e = ret.x_entry[i] - l;
                    const double d_t = x_trial[i] - l;
                    const double z_e = ret.z_entry[k];
                    const double dz = (ret.mu + z_e * (d_e - d_t)) / d_e - z_e;
                    const double a = (ret.z_returned[k] - z_e) / dz;
                    if (alpha < 0.0)
                        alpha = a;
                    EXPECT_NEAR(a, alpha, 1e-9 * std::max(1.0, alpha))
                        << "return " << n << " k " << k;
                }
                EXPECT_GT(alpha, 0.0);
                EXPECT_LE(alpha, 1.0 + 1e-12);
            }
        }
    EXPECT_GT(checked, 0) << "vacuous: every return reset its multipliers";
}

// A returned multiplier that is NaN resets the multipliers to 1, as one above the threshold does.
// Here the entry distance is so small that the step overflows and its length is 0.
TEST(NestedRestorationSolver, AReturnedMultiplierThatIsNaNResetsTheMultipliers) {
    for (const int k : {0, 1}) {
        SCOPED_TRACE(k);
        const auto spoil = [k](IpmSolverImpl &s, std::size_t) {
            if (NestedRestorationProbe::nested_active(s))
                NestedRestorationProbe::set_entry_pair(s, k, 1e10, 1e-305);
        };
        const SolveRecord r =
            run_with(hven::test_support::ipm_v020_keys(hven::ipm_preset("filter_l1")), 0, kStart,
                     nullptr, spoil);
        ASSERT_NE(r.wrapper, nullptr);
        ASSERT_FALSE(r.wrapper->returns_.empty());
        ASSERT_EQ(r.wrapper->returns_[0].z_entry[k], 1e10) << "PREMISE";
        EXPECT_EQ(r.wrapper->returns_[0].z_returned, Eigen::Vector2d(1.0, 1.0));
        EXPECT_EQ(r.result.status, hven::SolveStatus::kOptimal);
    }
}

// The complementarity and the original problem's violation read NaN for a NaN at any place.
TEST(NestedRestorationSolver, AMeasureOfTheIterateKeepsANaN) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const Eigen::VectorXd none(0);
    for (int n = 1; n <= 9; ++n)
        for (int k = 0; k < n; ++k) {
            SCOPED_TRACE(testing::Message() << "n " << n << " k " << k);
            const Eigen::VectorXd clean = Eigen::VectorXd::LinSpaced(n, 1.0, 2.0);
            Eigen::VectorXd spoilt = clean;
            spoilt[k] = nan;
            IpmSolverImpl s;
            double avg = 0.0, lo = 0.0, hi = 0.0;
            NestedRestorationProbe::complementarity(s, clean, spoilt, avg, lo, hi);
            EXPECT_TRUE(std::isnan(lo));
            EXPECT_TRUE(std::isnan(hi));
            // An elastic pair, then one of the pairs before them.
            avg = lo = hi = 1.5;
            NestedRestorationProbe::with_elastic_pairs(s, spoilt, avg, lo, hi, 3);
            EXPECT_TRUE(std::isnan(lo));
            EXPECT_TRUE(std::isnan(hi));
            avg = lo = hi = nan;
            NestedRestorationProbe::with_elastic_pairs(s, clean, avg, lo, hi, 3);
            EXPECT_TRUE(std::isnan(lo));
            EXPECT_TRUE(std::isnan(hi));

            EXPECT_EQ(NestedRestorationProbe::original_infeasibility(s, clean, none), 2.0);
            EXPECT_TRUE(
                std::isnan(NestedRestorationProbe::original_infeasibility(s, spoilt, clean)));
            EXPECT_TRUE(
                std::isnan(NestedRestorationProbe::original_infeasibility(s, clean, spoilt)));
        }
}

// The equality multipliers of a nested phase are the restoration subproblem's: the original problem
// resumes with zero ones (Ipopt MinC_1NrmRestorationPhase: least_square_mults at the default reset
// threshold 0). Both rows of the program are equalities, so the first row after a return shows
// every one of them.
TEST(NestedRestorationSolver, TheReturnDoesNotKeepThePhasesEqualityMultipliers) {
    int checked = 0;
    for (const auto &[name, options] : nested_configurations())
        for (const double x0 : {-3.0, -2.0, -1.0, -0.5, 0.0}) {
            SCOPED_TRACE(name + " from x0 " + std::to_string(x0));
            const SolveRecord r = run_with(options, 0, Eigen::Vector3d(x0, 0.1, 0.1));
            for (std::size_t k = 1; k < r.recovering.size(); ++k) {
                if (!r.recovering[k - 1] || r.recovering[k])
                    continue;
                if (r.lambdas[k - 1].lpNorm<Eigen::Infinity>() > 0.0)
                    ++checked;
                EXPECT_EQ(r.lambdas[k].lpNorm<Eigen::Infinity>(), 0.0) << "row " << k;
            }
        }
    EXPECT_GT(checked, 0) << "vacuous: no return from a phase with nonzero multipliers";
}

// The one step from the entry iterate (TheReturnsMultiplierStepIsOneStepFromTheEntryIterate), for
// the inequality rows' multipliers, d the row's slack: neither the phase's multipliers nor the
// clamped ones it started from are kept.
TEST(NestedRestorationSolver, TheReturnsRowMultiplierStepIsOneStepFromTheEntryIterate) {
    int checked = 0;
    for (const auto &[name, options] : nested_configurations())
        for (const double x0 : {-3.0, -2.5, -2.0, -1.5, -1.0, -0.5, 0.0})
            for (const double x12 : {0.1, 1.0, 3.0}) {
                SCOPED_TRACE(name + " from x0 " + std::to_string(x0) +
                             ", x1 = x2 = " + std::to_string(x12));
                const SolveRecord r = run_with(options, 0, Eigen::Vector3d(x0, x12, x12),
                                               std::make_shared<WaechterBieglerRows>());
                ASSERT_NE(r.wrapper, nullptr);
                for (const auto &ret : r.wrapper->returns_) {
                    if (ret.row == 0 || ret.row >= r.xs.size() || r.recovering[ret.row])
                        continue; // the teardown of a phase that ended the solve
                    ASSERT_EQ(ret.y_entry.size(), 2);
                    const Eigen::Vector2d y = r.lambdas[ret.row].tail(2).cwiseAbs();
                    if ((y.array() == 1.0).all())
                        continue; // reset to 1 (above the threshold)
                    ++checked;
                    Eigen::Vector2d dy;
                    for (int i = 0; i < 2; ++i)
                        dy[i] = (ret.mu + ret.y_entry[i] * (ret.s_entry[i] - ret.s_returned[i])) /
                                    ret.s_entry[i] -
                                ret.y_entry[i];
                    // The shared step length, read from the row that moves more.
                    Eigen::Index m = 0;
                    const double dy_max = dy.cwiseAbs().maxCoeff(&m);
                    ASSERT_GT(dy_max, 0.0);
                    const double alpha = (y[m] - ret.y_entry[m]) / dy[m];
                    for (int i = 0; i < 2; ++i)
                        EXPECT_NEAR(y[i], ret.y_entry[i] + alpha * dy[i],
                                    1e-8 * std::max({1.0, y[i], ret.y_entry[i], dy_max}))
                            << "row " << i;
                    EXPECT_GT(alpha, 0.0);
                    EXPECT_LE(alpha, 1.0 + 1e-9);
                }
            }
    EXPECT_GT(checked, 0) << "vacuous: every return reset its multipliers";
}

// The phase keeps its own inertia-correction memory (Ipopt's restoration algorithm has its own
// PDPerturbationHandler, initialized at each call; the original problem's handler is untouched
// by the phase): under Algorithm IC (the experimental `ipm.published_inertia_correction`) the
// original problem's delta_w^last and degeneracy latch at every return equal those at the entry.
// Before: the phase inherited the entry's memory and the return inherited the phase's.
TEST(NestedRestorationSolver, ThePhaseKeepsItsOwnInertiaCorrectionMemory) {
    // Whether an entry carries a memory of its own (an inertia correction in the iteration that
    // entered) depends on the trajectory, which moves at rounding level between platforms and
    // builds. So each start runs twice: as it comes (the property on whatever episodes occur), and
    // with a delta_w^last of 1.2345e-5 -- a value no correction produces -- set on the original
    // problem at every entry, so every phase has an entry memory other than the fresh one it must
    // start from.
    constexpr double kInjected = 1.2345e-5;
    for (const bool inject : {false, true}) {
        SCOPED_TRACE(inject ? "entry memory injected" : "as the trajectory comes");
        int episodes = 0;
        // Episodes whose phase ran on a memory other than the entry's: the phase starts from none,
        // so every entry with a memory of its own counts; a phase that inherited the entry's
        // never does.
        int phase_moved = 0;
        for (const double x0 : {-3.0, -2.5, -2.0, -1.5, -1.0, -0.5, 0.0})
            for (const double x12 : {0.1, 1.0, 3.0}) {
                SCOPED_TRACE("from x0 " + std::to_string(x0) +
                             ", x1 = x2 = " + std::to_string(x12));
                hven::IpmOptions o = hven::ipm_preset("filter_l1");
                o.experimental.set("ipm.published_inertia_correction", "true");
                std::vector<std::pair<double, bool>> phase_last; // at each phase's last row
                bool was_active = false;
                const SolveRecord r = run_with(
                    o, 0, Eigen::Vector3d(x0, x12, x12), nullptr,
                    [&](IpmSolverImpl &impl, std::size_t) {
                        if (inject)
                            if (auto *w = dynamic_cast<RecordingWrapper *>(
                                    NestedRestorationProbe::acceptance(impl).get()))
                                w->inject_ic_delta_last_ = kInjected;
                        const bool active = NestedRestorationProbe::nested_active(impl);
                        const std::pair<double, bool> m{NestedRestorationProbe::ic_delta_last(impl),
                                                        NestedRestorationProbe::dc_latched(impl)};
                        if (active && !was_active)
                            phase_last.push_back(m);
                        else if (active)
                            phase_last.back() = m;
                        was_active = active;
                    });
                ASSERT_NE(r.wrapper, nullptr);
                const auto &in = r.wrapper->ic_memory_at_entry_;
                const auto &out = r.wrapper->ic_memory_at_return_;
                ASSERT_GE(in.size(), out.size());
                for (std::size_t n = 0; n < out.size(); ++n) {
                    ++episodes;
                    if (inject)
                        EXPECT_EQ(in[n].first, kInjected) << "episode " << n;
                    EXPECT_EQ(out[n].first, in[n].first) << "episode " << n;
                    EXPECT_EQ(out[n].second, in[n].second) << "episode " << n;
                    if (n < phase_last.size() && phase_last[n] != in[n])
                        ++phase_moved;
                }
            }
        EXPECT_GT(episodes, 0);
        if (inject)
            EXPECT_GT(phase_moved, 0) << "every phase ran on the original problem's memory";
    }
}

// At a locally infeasible point the phase converges to its own tolerance and the solve reports
// local infeasibility (Waechter & Biegler 2006 Sec. 3.3; Ipopt's RestoConvergenceCheck). Hand
// check of the point: at (-1, 0, 0) c = (0, -1.5); the l1 violation's subgradient
// t (2 x0, -1, 0) - (1, 0, -1), t in [-1, 1], equals the bound multipliers (0, z1, z2) >= 0 at
// t = -1/2, z = (1/2, 1): a strict KKT point of min ||c(x)||_1 s.t. x1, x2 >= 0 (the phase's
// multipliers are rho = 1e3 times these: y = (-500, -1000), z = (500, 1000)).
// Before the fix the phase's convergence test read the condensed right-hand side r~, whose
// second row (mu - n z_n)/z_n = n (1 - n z_n/mu) stays ~3e-2 at n = 1.5 for every mu: filter_l1
// ran the phase to the iteration limit. (merit_l1 from this start, its bound multipliers entering
// the phase at min{rho, z} (W&B 2006 Sec. 3.3.1), leaves the kink and solves the problem: the
// grid test below admits both verdicts.)
TEST(NestedRestorationSolver, APointOfLocalInfeasibilityEndsTheSolveAsLocallyInfeasible) {
    const SolveRecord r = run("filter_l1", 0, Eigen::Vector3d(-2.0, 1.0, 1.0));
    EXPECT_EQ(r.result.status, hven::SolveStatus::kInfeasible) << r.result.message;
    EXPECT_EQ(r.result.stop_reason, hven::StopReason::kRestorationLocallyInfeasible);
    EXPECT_LT(r.result.iterations, 100);
    EXPECT_NEAR(r.result.x[0], -1.0, 1e-6);
    EXPECT_NEAR(r.result.x[1], 0.0, 1e-6);
    EXPECT_NEAR(r.result.x[2], 0.0, 1e-6);
}

// The same over a grid of starts and every configuration: no solve runs to the iteration limit;
// a locally infeasible verdict is at (-1, 0, 0), an optimal one at the solution (1, 0, 0.5).
// (Other verdicts on this grid -- a diverging outer phase whose bound multipliers grow past
// 1e15 before restoration is entered, a stalled line search -- are not the phase's own and are
// not pinned here.)
TEST(NestedRestorationSolver, NoStartOfTheWaechterBieglerGridRunsToTheIterationLimit) {
    for (const auto &[name, options] : nested_configurations())
        for (const double x0 : {-3.0, -2.5, -2.0, -1.5, -1.0, -0.5, 0.0})
            for (const double x12 : {0.1, 1.0, 3.0}) {
                SCOPED_TRACE(name + " from x0 " + std::to_string(x0) +
                             ", x1 = x2 = " + std::to_string(x12));
                const SolveRecord r = run_with(options, 0, Eigen::Vector3d(x0, x12, x12));
                EXPECT_NE(r.result.status, hven::SolveStatus::kIterationLimit) << r.result.message;
                if (r.result.status == hven::SolveStatus::kInfeasible) {
                    EXPECT_NEAR(r.result.x[0], -1.0, 1e-5);
                    EXPECT_LT(l1_violation(r.result.x) - 1.5, 1e-5);
                }
                if (r.result.status == hven::SolveStatus::kOptimal) {
                    EXPECT_NEAR(r.result.x[0], 1.0, 1e-5);
                    EXPECT_NEAR(r.result.x[2], 0.5, 1e-5);
                }
            }
}

// Genuinely infeasible programs, an equality row and an inequality row against the bounds: every
// preset ends locally infeasible at the minimizer of the l1 violation (violation 1 on both).
// Under the new line search the outer phase can instead diverge before it ever enters
// restoration (InfeasibleCircle on the filter; InfeasibleBox on the funnel, its bound
// multipliers growing past 1e15 on accepted fraction-to-boundary-cut steps): not the phase's own
// verdict and not pinned here; those configurations must only not run to the iteration limit.
TEST(NestedRestorationSolver, InfeasibleProgramsEndLocallyInfeasible) {
    const auto circle_violation = [](const Eigen::VectorXd &x) { return x.squaredNorm() + 1.0; };
    const auto box_violation = [](const Eigen::VectorXd &x) { return 3.0 - x[0] - x[1]; };
    for (const auto &[name, options] : nested_configurations()) {
        SCOPED_TRACE(name);
        const bool preset = name.rfind("new search", 0) != 0;
        for (const bool box : {false, true}) {
            SCOPED_TRACE(box ? "InfeasibleBox" : "InfeasibleCircle");
            const SolveRecord r = box ? run_with(options, 0, Eigen::Vector2d(0.5, 0.5),
                                                 std::make_shared<InfeasibleBox>())
                                      : run_with(options, 0, Eigen::Vector2d(1.0, 0.5),
                                                 std::make_shared<InfeasibleCircle>());
            EXPECT_NE(r.result.status, hven::SolveStatus::kIterationLimit) << r.result.message;
            if (preset || r.result.status == hven::SolveStatus::kInfeasible) {
                EXPECT_EQ(r.result.status, hven::SolveStatus::kInfeasible) << r.result.message;
                EXPECT_NEAR(box ? box_violation(r.result.x) : circle_violation(r.result.x), 1.0,
                            1e-6);
            }
        }
    }
}

// The funnel under the new line search (KLV 2026: width update (13), switching condition (10)) on
// InfeasibleCircle, where h = x'x + 1 >= 1 everywhere. With W&B 2006's switching condition (19),
// gated on h <= theta_min = 1e-4 max(1, h_0), no step could be f-type: the width update closed the
// funnel on h, the ladder failed, restoration ran and the solve ended locally infeasible. KLV's
// (10), m_f(d) >= delta h^2, has no such gate, so steps whose model reduction exceeds 0.999 h^2
// are f-type here and the run ends as the filter's does on this problem (kDiverging, no
// restoration; measured at v0.2.1: x'x = 7.4e-5). KLV's analysis of an infeasible problem goes
// through restoration only when the funnel or the step length forces it; with f unbounded below
// on the circle neither does. Pinned: the run ends, not at the iteration limit, and a kInfeasible
// verdict would be at the l1 minimizer.
TEST(NestedRestorationSolver, TheNewSearchFunnelOnInfeasibleCircleEndsBeforeTheIterationLimit) {
    bool ran = false;
    for (const auto &[name, options] : nested_configurations()) {
        if (name != "new search, funnel")
            continue;
        ran = true;
        const SolveRecord r =
            run_with(options, 0, Eigen::Vector2d(1.0, 0.5), std::make_shared<InfeasibleCircle>());
        EXPECT_TRUE(r.result.status == hven::SolveStatus::kInfeasible ||
                    r.result.status == hven::SolveStatus::kDiverging)
            << r.result.message;
        if (r.result.status == hven::SolveStatus::kInfeasible)
            EXPECT_NEAR(r.result.x.squaredNorm() + 1.0, 1.0, 1e-6);
    }
    EXPECT_TRUE(ran);
}

// The phase's barrier problem carries the elastic pairs' log terms (WB06 Eq. (31a)) even when the
// program has neither an inequality nor a bound, and its mu-bar follows the regular algorithm's
// update (WB06 Sec. 3.3.1, A-3). InfeasibleCircle has no barrier term of its own. Before: the
// complementarity account and the barrier update were gated on the program's own slacks and
// bounds, so the phase held mu-bar at its entry value max(mu, |c|_inf) for its whole length and
// its convergence test read no complementarity at all.
TEST(NestedRestorationSolver, APhaseWithoutProgramBarrierTermsDrivesItsMuDown) {
    for (const bool new_search : {false, true}) {
        SCOPED_TRACE(new_search ? "new search, monotone" : "filter_l1");
        hven::IpmOptions o = nested_configurations()[new_search ? 3 : 0].second;
        if (new_search) {
            o.experimental.set("ipm.primal_divergence_test", "true");
            o.experimental.set("ipm.monotone_barrier", "true");
        }
        std::vector<double> phase_mu;
        o.common.verbosity = hven::Verbosity::kSilent;
        o.common.threads = 1;
        o.phases = {hven::IpmPhase::kOptimize};
        hven::IpmSolver solver(o);
        solver.set_iteration_callback([&](const hven::IterationEvent &e) {
            if (e.recovering && e.ipm.has_value())
                phase_mu.push_back(e.ipm->mu);
            return hven::CallbackAction::kContinue;
        });
        const auto program = hven::detail::make_nlp_program(std::make_shared<InfeasibleCircle>());
        const hven::IpmResult r =
            solver.solve(hven::detail::problem_ref(*program), Eigen::Vector2d(1.0, 0.5));
        EXPECT_EQ(r.status, hven::SolveStatus::kInfeasible) << r.message;
        EXPECT_NEAR(r.x.squaredNorm() + 1.0, 1.0, 1e-6);
        ASSERT_GE(phase_mu.size(), 2u);
        EXPECT_LT(*std::min_element(phase_mu.begin(), phase_mu.end()), 1e-2 * phase_mu.front());
    }
}

// The phase's acceptance history belongs to the mu its trials are tested at. Its line search runs
// at the evaluation mu (the governor's update takes effect at the next iteration); a mu_event
// resets the strategy at the iteration where the new mu takes effect, not before a line search
// still at the old one. Before: the reset ran at once, that iteration's old-mu trials went into
// the fresh history, and the next iteration's trials at the new mu were tested against them.
TEST(NestedRestorationSolver, ThePhasesAcceptanceHistoryHoldsOneMu) {
    int phases_with_two_mus = 0;
    for (const auto &[name, options] : nested_configurations()) {
        if (name.rfind("new search", 0) != 0)
            continue;
        for (const double x0 : {-3.0, -2.0, -1.0, 0.0})
            for (const double x12 : {0.1, 1.0, 3.0}) {
                SCOPED_TRACE(name + " from x0 " + std::to_string(x0) +
                             ", x1 = x2 = " + std::to_string(x12));
                const SolveRecord r = run_with(options, 0, Eigen::Vector3d(x0, x12, x12));
                ASSERT_NE(r.wrapper, nullptr);
                EXPECT_EQ(r.wrapper->mixed_mu_trials_, 0);
                if (r.wrapper->phase_mus_.size() >= 2)
                    ++phases_with_two_mus;
            }
        for (const bool box : {false, true}) {
            SCOPED_TRACE(name + (box ? " InfeasibleBox" : " InfeasibleCircle"));
            const SolveRecord r = box ? run_with(options, 0, Eigen::Vector2d(0.5, 0.5),
                                                 std::make_shared<InfeasibleBox>())
                                      : run_with(options, 0, Eigen::Vector2d(1.0, 0.5),
                                                 std::make_shared<InfeasibleCircle>());
            ASSERT_NE(r.wrapper, nullptr);
            EXPECT_EQ(r.wrapper->mixed_mu_trials_, 0);
            if (r.wrapper->phase_mus_.size() >= 2)
                ++phases_with_two_mus;
        }
    }
    EXPECT_GE(phases_with_two_mus, 2) << "phases whose mu moves must run";
}

// A converged phase whose point the return test refuses never resumes the original problem
// untested, also not within 1e2 * tol (Ipopt RestoConvergenceCheck). Every return test refused,
// the phase on this feasible program converges to a feasible point: it tightens its tolerances
// once (by 1e-2), converges again, and ends the solve kStalled (kStageStalled) -- Ipopt's
// RESTORATION_CONVERGED_TO_FEASIBLE_POINT. Before the change the point was returned to the
// original problem without the test, and the solve went on to kOptimal.
TEST(NestedRestorationSolver, ARefusedFeasiblePhasePointTightensOnceThenFails) {
    for (const auto &[name, options] : nested_configurations()) {
        SCOPED_TRACE(name);
        const SolveRecord r = run_with(options, kRefuseReturns, kStart);
        if (r.result.counters.restoration_entries == 0)
            continue; // this configuration never enters the phase from this start
        EXPECT_EQ(r.result.status, hven::SolveStatus::kStalled) << r.result.message;
        EXPECT_EQ(r.result.stop_reason, hven::StopReason::kStageStalled);
        // The phase's own classification, not the solve's teardown of a converged verdict that got
        // past the tightening, which reports the same status and reason.
        EXPECT_EQ(r.result.message.find("converged without returning to the original problem"),
                  std::string::npos)
            << r.result.message;
        EXPECT_FALSE(r.wrapper->exits_.empty());
        // Tightened exactly once, inside the phase, and only to 1e-2.
        ASSERT_FALSE(r.nested_tolerance_factors.empty());
        EXPECT_EQ(r.nested_tolerance_factors.front(), 1.0);
        EXPECT_EQ(r.nested_tolerance_factors.back(), 1e-2);
        for (const double f : r.nested_tolerance_factors)
            EXPECT_TRUE(f == 1.0 || f == 1e-2) << f;
        EXPECT_LE(l1_violation(r.result.x), 1e2 * 1e-6);
    }
}

// The first point of EVERY phase of a solve is held, not only of the first phase: the guard is
// armed at each entry. The program has no feasible point and every trial of the original problem is
// refused, so each return is followed by another entry. The optimality tolerance is above the
// phase's penalty parameter (1000), so the point a phase is entered at always passes the phase's
// own convergence test. The phase must still take a step before it may end the solve: with the
// guard armed only once per solve, the second phase ended it kInfeasible at its entry point, where
// a step still reduces the violation.
TEST(NestedRestorationSolver, EveryPhaseOfASolveTakesAStepBeforeItMayEndIt) {
    int later_phases = 0, ended_in_a_later_phase = 0;
    for (const auto &[name, options] : nested_configurations())
        for (const double x0 : {1.0, 2.0, 3.0}) {
            SCOPED_TRACE(name + " from x0 " + std::to_string(x0));
            hven::IpmOptions o = options;
            o.common.optimality_tol = 1.0e4;
            o.common.max_iterations = 100;
            o.advanced.max_restoration_entries = 100;
            const SolveRecord r = run_with(o, kRefuseOuterTrials, Eigen::Vector2d(x0, 0.5),
                                           std::make_shared<InfeasibleCircle>());
            // The rows of the last phase. A return drops the row it leaves from.
            std::size_t last = 0;
            int phases = 0;
            for (std::size_t k = 0; k < r.recovering.size(); ++k) {
                if (!r.recovering[k])
                    continue;
                if (k == 0 || !r.recovering[k - 1]) {
                    ++phases;
                    last = 0;
                }
                ++last;
            }
            if (phases < 2)
                continue;
            later_phases += phases - 1;
            if (r.result.status == hven::SolveStatus::kInfeasible && r.recovering.back()) {
                ++ended_in_a_later_phase;
                EXPECT_GE(last, 2U) << r.result.message;
            }
        }
    EXPECT_GT(later_phases, 0) << "vacuous: no solve entered twice";
    EXPECT_GT(ended_in_a_later_phase, 0) << "vacuous: no later phase ended a solve";
}

// The tightened tolerance belongs to the phase: a solve an exception ends inside a tightened phase
// (no exit runs) must not hand it to the next solve on the same object, also not to one without
// restoration (no restoration phase-boundary reset runs there). Before the repair the next solve's
// convergence test ran at 1e-2 times its tolerances.
TEST(NestedRestorationSolver, AnExceptionInsideATightenedPhaseLeavesTheNextSolveUntightened) {
    struct Thrown {};
    int tightened = 0;
    for (const auto &[name, options] : nested_configurations()) {
        SCOPED_TRACE(name);
        hven::IpmOptions o = options;
        o.common.verbosity = hven::Verbosity::kSilent;
        o.common.threads = 1;
        o.phases = {hven::IpmPhase::kOptimize};
        hven::IpmSolver solver(o);
        IpmSolverImpl &impl = hven::detail::IpmSolverAccess::impl(solver);
        RecordingWrapper *wrapper = nullptr;
        std::vector<Eigen::VectorXd> rows;
        solver.set_iteration_callback([&](const hven::IterationEvent &e) {
            auto &acc = NestedRestorationProbe::acceptance(impl);
            if (wrapper == nullptr) {
                auto w = std::make_unique<RecordingWrapper>(std::move(acc), impl, kRefuseReturns);
                wrapper = w.get();
                wrapper->rows_ = &rows;
                acc = std::move(w);
            }
            rows.emplace_back(e.x);
            if (NestedRestorationProbe::nested_active(impl) &&
                NestedRestorationProbe::tolerance_factor(impl) != 1.0)
                throw Thrown{};
            return hven::CallbackAction::kContinue;
        });
        const auto program =
            hven::detail::make_nlp_program(std::make_shared<WaechterBieglerExample>());
        bool thrown = false;
        try {
            (void)solver.solve(hven::detail::problem_ref(*program), kStart);
        } catch (const Thrown &) {
            thrown = true;
        }
        if (!thrown)
            continue; // this configuration never tightens from this start
        ++tightened;
        solver.clear_iteration_callback();
        hven::IpmOptions plain = o;
        plain.advanced.restoration_mode = hven::IpmRestorationMode::kOff;
        solver.set_options(plain);
        const hven::IpmResult again = solver.solve(hven::detail::problem_ref(*program), kStart);
        EXPECT_EQ(NestedRestorationProbe::tolerance_factor(impl), 1.0);
        hven::IpmSolver fresh(plain);
        const hven::IpmResult reference = fresh.solve(hven::detail::problem_ref(*program), kStart);
        EXPECT_EQ(again.status, reference.status);
        EXPECT_EQ(again.iterations, reference.iterations);
        EXPECT_EQ(again.x, reference.x);
    }
    EXPECT_GT(tightened, 0) << "non-vacuous: some configuration tightens its phase";
}

// The Waechter-Biegler example whose Hessian evaluation throws (a provider failure, not an
// EvaluationError): inside a nested phase, where the KKT assembly runs with the elastic pivots and
// the restoration diagonal installed on the program, or at the third outer evaluation, where the
// bound curvature is installed on the primal diagonal.
struct ThrowingWaechterBiegler final : hven::Nlp {
    const IpmSolverImpl *impl = nullptr;
    bool in_phase = true;
    mutable int outer_evals = 0;
    hven::NlpDimensions dimensions() const override { return {3, 2, 4, 1}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl << -inf, 0.0, 0.0;
        xu.setConstant(inf);
        gl << 1.0, 0.5;
        gu << 1.0, 0.5;
    }
    double eval_f(hven::ConstVecRef x) const override { return x[0]; }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef g) const override { g << 1.0, 0.0, 0.0; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g << x[0] * x[0] - x[1], x[0] - x[2];
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0, 1, 1;
        c << 0, 1, 0, 2;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
        v << 2.0 * x[0], -1.0, 1.0, -1.0;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef lambda,
                      hven::VecRef v) const override {
        if (impl != nullptr &&
            (in_phase ? NestedRestorationProbe::nested_active(*impl) : ++outer_evals == 3))
            throw std::runtime_error("the provider fails");
        v << 2.0 * lambda[0];
    }
    std::string name() const override { return "ThrowingWaechterBiegler"; }
};

// The solver coefficients an evaluation installs on the program (primal diagonal, slack diagonal,
// constraint-row pivots) are removed when a provider throws inside that evaluation. Before the
// repair a throw inside a nested phase left the negated elastic pivots and the restoration
// diagonal on the program, and the next solve on it -- by any solver, with restoration off --
// assembled its KKT systems on top of them (the optimality modes never write the pivots).
TEST(NestedRestorationSolver, AProviderThrowLeavesNoSolverCoefficientOnTheProgram) {
    int thrown_in_phase = 0;
    for (const auto &[name, options] : nested_configurations()) {
        for (const bool in_phase : {true, false}) {
            SCOPED_TRACE(name + (in_phase ? ", inside the phase" : ", outside a phase"));
            hven::IpmOptions o = options;
            o.common.verbosity = hven::Verbosity::kSilent;
            o.common.threads = 1;
            o.phases = {hven::IpmPhase::kOptimize};
            hven::IpmSolver solver(o);
            auto model = std::make_shared<ThrowingWaechterBiegler>();
            model->impl = &hven::detail::IpmSolverAccess::impl(solver);
            model->in_phase = in_phase;
            const auto program = hven::detail::make_nlp_program(model);
            bool thrown = false;
            try {
                (void)solver.solve(hven::detail::problem_ref(*program), kStart);
            } catch (const std::runtime_error &) {
                thrown = true;
            }
            if (!thrown)
                continue; // this configuration never enters the phase from this start
            if (in_phase)
                ++thrown_in_phase;
            model->impl = nullptr;
            EXPECT_TRUE((program->primal_diag_coeffs().array() == 0.0).all());
            EXPECT_TRUE((program->slack_diag_coeffs().array() == 0.0).all());
            EXPECT_TRUE((program->e_pivot_coeffs().array() == 0.0).all());
            EXPECT_TRUE((program->i_pivot_coeffs().array() == 0.0).all());
            // The next solve on the program is the solve on a fresh one.
            hven::IpmOptions plain = o;
            plain.advanced.restoration_mode = hven::IpmRestorationMode::kOff;
            hven::IpmSolver again(plain);
            const hven::IpmResult reused = again.solve(hven::detail::problem_ref(*program), kStart);
            const auto fresh_program =
                hven::detail::make_nlp_program(std::make_shared<ThrowingWaechterBiegler>());
            hven::IpmSolver fresh(plain);
            const hven::IpmResult reference =
                fresh.solve(hven::detail::problem_ref(*fresh_program), kStart);
            EXPECT_EQ(reused.status, reference.status);
            EXPECT_EQ(reused.iterations, reference.iterations);
            EXPECT_EQ(reused.x, reference.x);
        }
    }
    EXPECT_GT(thrown_in_phase, 0) << "non-vacuous: some configuration throws inside the phase";
}

// Delegates to the solver's mechanism; on every step computed inside the nested phase, records
// the worst violation of the slack rows' linearized complementarity
// lambda ds + s dlambda = mu - s lambda at the mu the step is computed with (the direction as the
// KKT solve returned it, before the fraction-to-boundary scaling).
class SlackStepRecorder final : public hven::detail::GlobalizationMechanism {
  public:
    explicit SlackStepRecorder(std::unique_ptr<hven::detail::GlobalizationMechanism> inner)
        : inner_(std::move(inner)) {}
    double compute_step(hven::IpmLineSearchMode lsmode, double obj_scale, double mu,
                        double prim_obj, double barr_obj, Eigen::VectorXd &XSL,
                        Eigen::VectorXd &DXSL, Eigen::VectorXd &XSL2, Eigen::VectorXd &RHS,
                        Eigen::VectorXd &RHS2, AcceptanceStrategy &acceptance, double &alphap,
                        double &alphad, hven::IpmIterate &Citer,
                        const std::vector<hven::IpmIterate> &iters,
                        hven::detail::SolverContext &ctx) override {
        if (ctx.restoration_ != nullptr && ctx.restoration_->is_active() &&
            ctx.restoration_->is_nested()) {
            const hven::detail::KktVector x(XSL, ctx.primal_vars_, ctx.slack_vars_, ctx.equal_cons_,
                                            ctx.inequal_cons_);
            const hven::detail::KktVector d(DXSL, ctx.primal_vars_, ctx.slack_vars_,
                                            ctx.equal_cons_, ctx.inequal_cons_);
            for (Eigen::Index i = 0; i < x.slacks().size(); ++i) {
                const double s = x.slacks()[i];
                const double l = x.iq_lmults()[i];
                const double r = l * d.slacks()[i] + s * d.iq_lmults()[i] - (mu - s * l);
                worst = std::max(worst, std::abs(r) / std::max({1.0, mu, s * l}));
            }
            ++steps;
        }
        return inner_->compute_step(lsmode, obj_scale, mu, prim_obj, barr_obj, XSL, DXSL, XSL2, RHS,
                                    RHS2, acceptance, alphap, alphad, Citer, iters, ctx);
    }
    void max_primal_dual_step(Eigen::VectorXd &XSL, Eigen::VectorXd &DXSL, double bfrac,
                              double &alphap, double &alphad,
                              const hven::detail::SolverContext &ctx) override {
        // Reached through the wrapper only from outside compute_step: a second-order correction
        // (or the capped step after a non-finite rollback).
        if (ctx.restoration_ != nullptr && ctx.restoration_->is_active() &&
            ctx.restoration_->is_nested())
            ++nested_corrections;
        else
            ++outer_corrections;
        inner_->max_primal_dual_step(XSL, DXSL, bfrac, alphap, alphad, ctx);
    }
    double run_acceptance_backtrack(hven::IpmLineSearchMode lsmode, double obj_scale, double mu,
                                    double prim_obj, double barr_obj, Eigen::VectorXd &XSL,
                                    Eigen::VectorXd &DXSL, Eigen::VectorXd &XSL2,
                                    Eigen::VectorXd &RHS, Eigen::VectorXd &RHS2,
                                    AcceptanceStrategy &acceptance, hven::IpmIterate &Citer,
                                    const std::vector<hven::IpmIterate> &iters,
                                    hven::detail::SolverContext &ctx) override {
        return inner_->run_acceptance_backtrack(lsmode, obj_scale, mu, prim_obj, barr_obj, XSL,
                                                DXSL, XSL2, RHS, RHS2, acceptance, Citer, iters,
                                                ctx);
    }
    void reset() override { inner_->reset(); }

    double worst = 0.0;
    int steps = 0;
    int nested_corrections = 0;
    int outer_corrections = 0;

  private:
    std::unique_ptr<hven::detail::GlobalizationMechanism> inner_;
};

// One mu per phase iteration: the direction's slack block is formed at the mu the elastic
// elimination and the phase's line search use (the iteration's evaluation mu), not at the mu the
// barrier governor has just moved to. Before the change the slack rows of the direction met
// lambda ds + s dlambda = mu_new - s lambda, off by the governor's mu change.
// Solves `nlp` from `start` with the solver's mechanism wrapped in a SlackStepRecorder.
SlackStepRecorder record_steps(hven::IpmOptions o, const std::shared_ptr<hven::Nlp> &nlp,
                               const Eigen::VectorXd &start, hven::IpmResult *result = nullptr) {
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.phases = {hven::IpmPhase::kOptimize};
    hven::IpmSolver solver(o);
    IpmSolverImpl &impl = hven::detail::IpmSolverAccess::impl(solver);
    SlackStepRecorder *rec = nullptr;
    solver.set_iteration_callback([&](const hven::IterationEvent &) {
        if (rec == nullptr) {
            auto &m = NestedRestorationProbe::mechanism(impl);
            auto w = std::make_unique<SlackStepRecorder>(std::move(m));
            rec = w.get();
            m = std::move(w);
        }
        return hven::CallbackAction::kContinue;
    });
    const auto program = hven::detail::make_nlp_program(nlp);
    hven::IpmResult r = solver.solve(hven::detail::problem_ref(*program), start);
    if (result != nullptr)
        *result = r;
    SlackStepRecorder out(nullptr);
    if (rec != nullptr) {
        out.worst = rec->worst;
        out.steps = rec->steps;
        out.nested_corrections = rec->nested_corrections;
        out.outer_corrections = rec->outer_corrections;
    }
    return out;
}

TEST(NestedRestorationSolver, ThePhaseDirectionsSlackBlockUsesTheStepMu) {
    for (const auto &[name, options] : nested_configurations()) {
        SCOPED_TRACE(name);
        const SlackStepRecorder rec_value =
            record_steps(options, std::make_shared<InfeasibleBox>(), Eigen::Vector2d(0.5, 0.5));
        const SlackStepRecorder *rec = &rec_value;
        if (rec->steps == 0)
            continue; // the configuration never computed a step inside the phase
        EXPECT_LE(rec->worst, 1e-9) << "over " << rec->steps << " phase steps";
    }
}

// No second-order correction inside a nested l1 restoration phase (Waechter & Biegler 2006
// Sec. 3.3.1). soc_recovery_l1 (SOC 4) on the paper's example: the phase computes steps and its
// line search rejects trials, yet no correction is attempted while the phase is active (before:
// 7 attempts over these four starts). A
// correction would have committed corrected x, y with the rejected direction's elastic step;
// without one the committed elastic pairs are the tested ones (the fractions the trials took).
TEST(NestedRestorationSolver, NoSecondOrderCorrectionInsideTheNestedPhase) {
    int phase_steps = 0;
    // The starts of the 7 x 3 grid where a correction was attempted inside the phase before.
    for (const auto &start : {Eigen::Vector3d(-2.5, 3.0, 3.0), Eigen::Vector3d(-1.0, 3.0, 3.0),
                              Eigen::Vector3d(-0.5, 1.0, 1.0), Eigen::Vector3d(0.0, 1.0, 1.0)}) {
        SCOPED_TRACE(start.transpose());
        const SlackStepRecorder rec = record_steps(
            hven::ipm_preset("soc_recovery_l1"), std::make_shared<WaechterBieglerExample>(), start);
        phase_steps += rec.steps;
        EXPECT_EQ(rec.nested_corrections, 0);
    }
    EXPECT_GT(phase_steps, 0);
}

// A second-order correction recomputes the native-bound multipliers' direction from its own
// unscaled corrected dx (at the step's mu) before the fraction-to-boundary rule reads it, and a
// correction that is not accepted leaves the rejected step's direction in place.
Eigen::VectorXd stacked_dz(const hven::detail::BoundDualState &z) {
    Eigen::VectorXd v(z.dz_lower_.size() + z.dz_upper_.size());
    v << z.dz_lower_, z.dz_upper_;
    return v;
}

class SocBoundDualProbe final : public hven::detail::GlobalizationMechanism {
  public:
    SocBoundDualProbe(std::unique_ptr<hven::detail::GlobalizationMechanism> inner, bool refuse)
        : inner_(std::move(inner)), refuse_(refuse) {}
    double compute_step(hven::IpmLineSearchMode lsmode, double obj_scale, double mu,
                        double prim_obj, double barr_obj, Eigen::VectorXd &XSL,
                        Eigen::VectorXd &DXSL, Eigen::VectorXd &XSL2, Eigen::VectorXd &RHS,
                        Eigen::VectorXd &RHS2, AcceptanceStrategy &acceptance, double &alphap,
                        double &alphad, hven::IpmIterate &Citer,
                        const std::vector<hven::IpmIterate> &iters,
                        hven::detail::SolverContext &ctx) override {
        mu_ = mu;
        in_soc_ = false;
        const double a =
            inner_->compute_step(lsmode, obj_scale, mu, prim_obj, barr_obj, XSL, DXSL, XSL2, RHS,
                                 RHS2, acceptance, alphap, alphad, Citer, iters, ctx);
        if (ctx.bound_duals_ != nullptr)
            dz_of_step = stacked_dz(*ctx.bound_duals_);
        return a;
    }
    void max_primal_dual_step(Eigen::VectorXd &XSL, Eigen::VectorXd &DXSL, double bfrac,
                              double &alphap, double &alphad,
                              const hven::detail::SolverContext &ctx) override {
        // Reached through the wrapper only from a correction (or a rollback's capped step):
        // DXSL is the corrected direction, still unscaled.
        if (ctx.bounds_ != nullptr && ctx.bound_duals_ != nullptr) {
            in_soc_ = true;
            ++corrections;
            hven::detail::BoundDualState expected = *ctx.bound_duals_;
            hven::detail::bound_dual_direction(XSL.head(ctx.primal_vars_),
                                               DXSL.head(ctx.primal_vars_), *ctx.bounds_, expected,
                                               mu_);
            const Eigen::VectorXd want = stacked_dz(expected);
            const Eigen::VectorXd have = stacked_dz(*ctx.bound_duals_);
            worst = std::max(worst, (have - want).lpNorm<Eigen::Infinity>() /
                                        std::max(1.0, want.lpNorm<Eigen::Infinity>()));
        }
        inner_->max_primal_dual_step(XSL, DXSL, bfrac, alphap, alphad, ctx);
    }
    double run_acceptance_backtrack(hven::IpmLineSearchMode lsmode, double obj_scale, double mu,
                                    double prim_obj, double barr_obj, Eigen::VectorXd &XSL,
                                    Eigen::VectorXd &DXSL, Eigen::VectorXd &XSL2,
                                    Eigen::VectorXd &RHS, Eigen::VectorXd &RHS2,
                                    AcceptanceStrategy &acceptance, hven::IpmIterate &Citer,
                                    const std::vector<hven::IpmIterate> &iters,
                                    hven::detail::SolverContext &ctx) override {
        if (refuse_ && in_soc_) {
            // The corrected trial refused without a reading: the correction loop stops there.
            Citer.accepted = false;
            Citer.theta_at_first_rejection = -1.0;
            return 0.0;
        }
        return inner_->run_acceptance_backtrack(lsmode, obj_scale, mu, prim_obj, barr_obj, XSL,
                                                DXSL, XSL2, RHS, RHS2, acceptance, Citer, iters,
                                                ctx);
    }
    void reset() override { inner_->reset(); }

    double worst = 0.0;
    int corrections = 0;
    bool in_soc() const { return in_soc_; }
    Eigen::VectorXd dz_of_step;

  private:
    std::unique_ptr<hven::detail::GlobalizationMechanism> inner_;
    bool refuse_;
    double mu_ = 0.0;
    bool in_soc_ = false;
};

TEST(SecondOrderCorrection, RecomputesTheBoundMultiplierDirectionAndRestoresItOnRejection) {
    for (const bool refuse : {false, true}) {
        SCOPED_TRACE(refuse ? "every correction refused" : "corrections tested");
        int corrections = 0;
        int refused_episodes = 0;
        int restore_mismatches = 0;
        for (const auto &start : {Eigen::Vector3d(-3.0, 0.1, 0.1), Eigen::Vector3d(-3.0, 3.0, 3.0),
                                  Eigen::Vector3d(-2.5, 0.1, 0.1), Eigen::Vector3d(0.0, 1.0, 1.0),
                                  Eigen::Vector3d(0.0, 3.0, 3.0)}) {
            // SOC alone (published setting 4) over the v0.2.0 filter search: no watchdog, no
            // extended backtracking and no restoration move the multipliers' direction besides it.
            hven::IpmOptions o = hven::test_support::ipm_v020_search();
            o.advanced.max_second_order_corrections = 4;
            o.common.verbosity = hven::Verbosity::kSilent;
            o.common.threads = 1;
            o.phases = {hven::IpmPhase::kOptimize};
            hven::IpmSolver solver(o);
            IpmSolverImpl &impl = hven::detail::IpmSolverAccess::impl(solver);
            SocBoundDualProbe *probe = nullptr;
            Eigen::VectorXd z_prev;
            solver.set_iteration_callback([&](const hven::IterationEvent &e) {
                if (probe == nullptr) {
                    auto &m = NestedRestorationProbe::mechanism(impl);
                    auto w = std::make_unique<SocBoundDualProbe>(std::move(m), refuse);
                    probe = w.get();
                    m = std::move(w);
                    return hven::CallbackAction::kContinue;
                }
                // The step the previous iteration committed to the bound multipliers (dz itself
                // is cleared at the commit): after a refused correction, along the rejected
                // step's own direction (WB's two lower bounds: z_new - z_old parallel to it).
                const Eigen::VectorXd z_now = NestedRestorationProbe::bound_duals(impl).z_lower_;
                if (refuse && !e.recovering && probe->in_soc() && probe->dz_of_step.size() == 2 &&
                    z_prev.size() == 2) {
                    ++refused_episodes;
                    const Eigen::VectorXd dz = z_now - z_prev;
                    const Eigen::VectorXd &d = probe->dz_of_step;
                    const double cross = dz[0] * d[1] - dz[1] * d[0];
                    if (std::abs(cross) > 1e-9 * dz.norm() * d.norm())
                        ++restore_mismatches;
                }
                z_prev = z_now;
                return hven::CallbackAction::kContinue;
            });
            const auto program =
                hven::detail::make_nlp_program(std::make_shared<WaechterBieglerExample>());
            solver.solve(hven::detail::problem_ref(*program), start);
            ASSERT_NE(probe, nullptr);
            corrections += probe->corrections;
            EXPECT_LE(probe->worst, 1e-12);
        }
        EXPECT_GT(corrections, 0);
        if (refuse) {
            EXPECT_GT(refused_episodes, 0);
            EXPECT_EQ(restore_mismatches, 0);
        }
    }
}

// The return test's reference is the restoration-ENTRY iterate's measures, the same for
// every return test of the phase (Ipopt RestoConvergenceCheck: the original problem's current
// iterate stays frozen at the entry point) -- not the previous phase iterate's, which a ratchet
// against the last iterate would hand it. Every return test refused, the phase tests many points
// against the one entry reference while the tested violation moves.
TEST(NestedRestorationSolver, TheReturnTestsReferenceIsTheEntryIterateThroughoutThePhase) {
    for (const char *preset : {"filter_l1", "merit_l1"}) {
        SCOPED_TRACE(preset);
        const SolveRecord r = run(preset, kRefuseReturns);
        ASSERT_NE(r.wrapper, nullptr);
        ASSERT_EQ(r.result.counters.restoration_entries, 1);
        const auto &exits = r.wrapper->exits_;
        ASSERT_GE(exits.size(), 3U);
        // The entry iterate: the last point before the first restoration row.
        std::size_t first_resto = 0;
        while (first_resto < r.recovering.size() && !r.recovering[first_resto])
            ++first_resto;
        ASSERT_GT(first_resto, 0U);
        ASSERT_LT(first_resto, r.recovering.size());
        const double entry_violation = l1_violation(r.xs[first_resto - 1]);
        double lo = exits.front().trial.infeasibility;
        double hi = lo;
        for (const auto &ex : exits) {
            EXPECT_EQ(ex.reference.infeasibility, exits.front().reference.infeasibility);
            EXPECT_EQ(ex.reference.objective, exits.front().reference.objective);
            EXPECT_EQ(ex.reference.auxiliary, exits.front().reference.auxiliary);
            lo = std::min(lo, ex.trial.infeasibility);
            hi = std::max(hi, ex.trial.infeasibility);
        }
        EXPECT_NEAR(exits.front().reference.infeasibility, entry_violation,
                    1e-12 * std::max(1.0, entry_violation));
        EXPECT_NEAR(exits.front().reference.objective, r.xs[first_resto - 1][0], 1e-12);
        // The tested points move: a reference following them would not be constant.
        EXPECT_GT(hi - lo, 1e-6);
    }
}

// Under ipm.line_search_alpha_min each corrected point is tested with the ORIGINAL direction's
// first trial step alpha_{k,0} and slope per unit step (W&B 2006 Sec. 2.4 after Eq. (28); Ipopt
// TrySecondOrderCorrection): the second-order correction hands the ladder the main ladder's own
// a_max and slope, with ipm.barrier_model_slope on and off.
class SocReferenceProbe final : public hven::detail::GlobalizationMechanism {
  public:
    explicit SocReferenceProbe(std::unique_ptr<hven::detail::GlobalizationMechanism> inner)
        : inner_(std::move(inner)) {}
    double compute_step(hven::IpmLineSearchMode lsmode, double obj_scale, double mu,
                        double prim_obj, double barr_obj, Eigen::VectorXd &XSL,
                        Eigen::VectorXd &DXSL, Eigen::VectorXd &XSL2, Eigen::VectorXd &RHS,
                        Eigen::VectorXd &RHS2, AcceptanceStrategy &acceptance, double &alphap,
                        double &alphad, hven::IpmIterate &Citer,
                        const std::vector<hven::IpmIterate> &iters,
                        hven::detail::SolverContext &ctx) override {
        const double a =
            inner_->compute_step(lsmode, obj_scale, mu, prim_obj, barr_obj, XSL, DXSL, XSL2, RHS,
                                 RHS2, acceptance, alphap, alphad, Citer, iters, ctx);
        // The corrections run inside the main ladder, right after its first trial: compared with
        // the main ladder's report once it is written.
        if (ctx.ladder_report_ != nullptr) {
            const double main_fraction = ctx.ladder_report_->primal_fraction;
            const double main_slope = ctx.ladder_report_->slope;
            for (const auto &[fraction, slope] : pending_) {
                ++corrections;
                if (main_fraction < 1.0)
                    ++below_one;
                if (fraction != main_fraction ||
                    std::abs(slope - main_slope) > 1e-12 * std::max(1.0, std::abs(main_slope)))
                    ++mismatches;
            }
        }
        pending_.clear();
        return a;
    }
    void max_primal_dual_step(Eigen::VectorXd &XSL, Eigen::VectorXd &DXSL, double bfrac,
                              double &alphap, double &alphad,
                              const hven::detail::SolverContext &ctx) override {
        inner_->max_primal_dual_step(XSL, DXSL, bfrac, alphap, alphad, ctx);
    }
    double run_acceptance_backtrack(hven::IpmLineSearchMode lsmode, double obj_scale, double mu,
                                    double prim_obj, double barr_obj, Eigen::VectorXd &XSL,
                                    Eigen::VectorXd &DXSL, Eigen::VectorXd &XSL2,
                                    Eigen::VectorXd &RHS, Eigen::VectorXd &RHS2,
                                    AcceptanceStrategy &acceptance, hven::IpmIterate &Citer,
                                    const std::vector<hven::IpmIterate> &iters,
                                    hven::detail::SolverContext &ctx) override {
        const double a =
            inner_->run_acceptance_backtrack(lsmode, obj_scale, mu, prim_obj, barr_obj, XSL, DXSL,
                                             XSL2, RHS, RHS2, acceptance, Citer, iters, ctx);
        if (ctx.single_trial_ && ctx.ladder_report_ != nullptr)
            pending_.emplace_back(ctx.ladder_report_->primal_fraction, ctx.ladder_report_->slope);
        return a;
    }
    void reset() override { inner_->reset(); }

    int corrections = 0;
    int below_one = 0;
    int mismatches = 0;

  private:
    std::unique_ptr<hven::detail::GlobalizationMechanism> inner_;
    std::vector<std::pair<double, double>> pending_;
};

// The Waechter-Biegler starts the second-order-correction tests search for corrections: the
// nested phase's grid, widened (with the phase started and left as W&B 2006 Sec. 3.3.1 states, no
// start of the narrower grid tries a correction). x1 = x2 = 0.25 was added with the unit
// multiplier start (0.2.1 default): from it x0 = -3, -2.5 and -2 correct a fraction-to-the-boundary
// scaled step, which no start of the grid did any more.
const double kSocGridX0[] = {-4.0,  -3.0, -2.5, -2.0, -1.5, -1.0, -0.5,
                             -0.25, 0.0,  0.25, 0.5,  1.0,  1.5,  3.0};
const double kSocGridX12[] = {0.001, 0.01, 0.1, 0.25, 0.5, 1.0, 2.0, 3.0};

TEST(SecondOrderCorrection, UnderTheAlphaMinKeyTestsWithTheOriginalStepAndSlope) {
    for (const bool model_slope : {false, true}) {
        SCOPED_TRACE(model_slope ? "barrier_model_slope on" : "barrier_model_slope off");
        int corrections = 0;
        int below_one = 0;
        int mismatches = 0;
        for (const double x0 : kSocGridX0)
            for (const double x12 : kSocGridX12) {
                hven::IpmOptions o;
                o.common.verbosity = hven::Verbosity::kSilent;
                o.common.threads = 1;
                o.phases = {hven::IpmPhase::kOptimize};
                o.advanced.restoration_mode = hven::IpmRestorationMode::kL1Nested;
                o.advanced.max_second_order_corrections = 4;
                o.experimental.set("ipm.line_search_alpha_min", "true");
                if (model_slope)
                    o.experimental.set("ipm.barrier_model_slope", "true");
                hven::IpmSolver solver(o);
                IpmSolverImpl &impl = hven::detail::IpmSolverAccess::impl(solver);
                SocReferenceProbe *probe = nullptr;
                solver.set_iteration_callback([&](const hven::IterationEvent &) {
                    if (probe == nullptr) {
                        auto &m = NestedRestorationProbe::mechanism(impl);
                        auto w = std::make_unique<SocReferenceProbe>(std::move(m));
                        probe = w.get();
                        m = std::move(w);
                    }
                    return hven::CallbackAction::kContinue;
                });
                const auto program =
                    hven::detail::make_nlp_program(std::make_shared<WaechterBieglerExample>());
                solver.solve(hven::detail::problem_ref(*program), Eigen::Vector3d(x0, x12, x12));
                ASSERT_NE(probe, nullptr);
                corrections += probe->corrections;
                below_one += probe->below_one;
                mismatches += probe->mismatches;
            }
        EXPECT_GT(corrections, 0);
        EXPECT_GT(below_one, 0) << "a correction of a fraction-to-boundary-scaled step";
        EXPECT_EQ(mismatches, 0);
    }
}

// The Maratos example (Nocedal & Wright, Example 15.4): min 2 (x0^2 + x1^2 - 1) - x0 s.t.
// x0^2 + x1^2 = 1, solution (1, 0). Near the solution the full Newton step increases the
// violation and is refused by the filter; a second-order correction recovers it.
struct MaratosExample final : hven::Nlp {
    hven::NlpDimensions dimensions() const override { return {2, 1, 2, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl.setConstant(-std::numeric_limits<double>::infinity());
        xu.setConstant(std::numeric_limits<double>::infinity());
        gl << 1.0;
        gu << 1.0;
    }
    double eval_f(hven::ConstVecRef x) const override {
        return 2.0 * (x[0] * x[0] + x[1] * x[1] - 1.0) - x[0];
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g << 4.0 * x[0] - 1.0, 4.0 * x[1];
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g << x[0] * x[0] + x[1] * x[1];
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
        v << 2.0 * x[0], 2.0 * x[1];
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(hven::ConstVecRef, double sigma, hven::ConstVecRef lambda,
                      hven::VecRef v) const override {
        v << 4.0 * sigma + 2.0 * lambda[0], 4.0 * sigma + 2.0 * lambda[0];
    }
    std::string name() const override { return "MaratosExample"; }
};

// Records the step of every trial the solver's acceptance strategy is asked about, per iteration.
class StepRecorder final : public AcceptanceStrategy {
  public:
    explicit StepRecorder(std::unique_ptr<AcceptanceStrategy> inner) : inner_(std::move(inner)) {}
    bool is_iterate_acceptable(const ProgressMeasures &current, const ProgressMeasures &trial,
                               const ProgressMeasures &pred, double objective_multiplier,
                               double step_length) override {
        const bool ok =
            inner_->is_iterate_acceptable(current, trial, pred, objective_multiplier, step_length);
        iterations_.back().push_back({step_length, ok});
        return ok;
    }
    bool is_infeasibility_sufficiently_reduced(const ProgressMeasures &reference,
                                               const ProgressMeasures &trial) const override {
        return inner_->is_infeasibility_sufficiently_reduced(reference, trial);
    }
    void reset() override { inner_->reset(); }
    bool reset_barrier_history() override { return inner_->reset_barrier_history(); }
    bool drives_classic_path() const override { return inner_->drives_classic_path(); }
    void notify_switch_to_feasibility(const ProgressMeasures &c) override {
        inner_->notify_switch_to_feasibility(c);
    }
    void notify_switch_to_optimality(const ProgressMeasures &c) override {
        inner_->notify_switch_to_optimality(c);
    }
    void append_diagnostics(hven::IpmPhaseReport &r) const override {
        inner_->append_diagnostics(r);
    }
    void retract_last_acceptance() override { inner_->retract_last_acceptance(); }
    void notify_unchecked_step() override { inner_->notify_unchecked_step(); }
    void prepare_restoration_start(const ProgressMeasures &c) override {
        inner_->prepare_restoration_start(c);
    }
    void set_roundoff_relaxation(bool on) override { inner_->set_roundoff_relaxation(on); }
    void set_published_filter_augmentation(bool on) override {
        inner_->set_published_filter_augmentation(on);
    }
    double minimum_step_length(const ProgressMeasures &c, double slope) const override {
        return inner_->minimum_step_length(c, slope);
    }
    double classic_line_search(hven::IpmLineSearchMode lsmode, double obj_scale, double mu,
                               double prim_obj, double barr_obj, Eigen::VectorXd &XSL,
                               Eigen::VectorXd &DXSL, Eigen::VectorXd &XSL2, Eigen::VectorXd &RHS,
                               Eigen::VectorXd &RHS2, hven::IpmIterate &Citer,
                               const std::vector<hven::IpmIterate> &iters) override {
        return inner_->classic_line_search(lsmode, obj_scale, mu, prim_obj, barr_obj, XSL, DXSL,
                                           XSL2, RHS, RHS2, Citer, iters);
    }
    struct Trial {
        double step;
        bool accepted;
    };
    std::vector<std::vector<Trial>> iterations_{1};

  private:
    std::unique_ptr<AcceptanceStrategy> inner_;
};

struct StepRun {
    hven::IpmResult result;
    std::vector<std::vector<StepRecorder::Trial>> trials;
    std::vector<Eigen::VectorXd> xs;
};

StepRun run_recording_steps(hven::IpmOptions o, const std::shared_ptr<hven::Nlp> &nlp,
                            const Eigen::VectorXd &start) {
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.phases = {hven::IpmPhase::kOptimize};
    hven::IpmSolver solver(o);
    IpmSolverImpl &impl = hven::detail::IpmSolverAccess::impl(solver);
    StepRecorder *recorder = nullptr;
    StepRun run;
    solver.set_iteration_callback(
        [&](const hven::IterationEvent &e) {
            auto &acc = NestedRestorationProbe::acceptance(impl);
            if (recorder == nullptr) {
                auto w = std::make_unique<StepRecorder>(std::move(acc));
                recorder = w.get();
                acc = std::move(w);
            } else {
                recorder->iterations_.emplace_back();
            }
            run.xs.emplace_back(e.x);
            return hven::CallbackAction::kContinue;
        },
        hven::IterationPayload::kVectors);
    const auto program = hven::detail::make_nlp_program(nlp);
    run.result = solver.solve(hven::detail::problem_ref(*program), start);
    if (recorder != nullptr)
        run.trials = recorder->iterations_;
    return run;
}

hven::IpmOptions alpha_min_filter(int max_soc) {
    hven::IpmOptions o;
    o.advanced.acceptance_mode = hven::IpmAcceptanceMode::kFilter;
    o.advanced.max_second_order_corrections = max_soc;
    o.experimental.set("ipm.line_search_alpha_min", "true");
    o.experimental.set("ipm.barrier_model_slope", "true");
    return o;
}

// W&B 2006 A-5.4 to A-5.10 (Ipopt DoBacktrackingLineSearch): a correction is tried as soon as the
// FIRST trial is rejected with theta(trial) >= theta(x_k), before any shorter trial. On the
// Maratos example the full step is refused near the solution and the correction is accepted: in
// every such iteration the strategy saw the first trial (refused) and the corrected point
// (accepted) at the same step alpha_{k,0}, and no shorter trial. Before, the ladder ran to its end
// (or accepted a shorter step) before any correction ran.
TEST(SecondOrderCorrection, UnderTheAlphaMinKeyACorrectionFollowsTheFirstRejectedTrial) {
    const StepRun r = run_recording_steps(alpha_min_filter(4), std::make_shared<MaratosExample>(),
                                          Eigen::Vector2d(std::cos(0.3), std::sin(0.3)));
    EXPECT_EQ(r.result.status, hven::SolveStatus::kOptimal) << r.result.message;
    const hven::Index accepted =
        r.result.counters.diagnostics.experimental.get("ipm.second_order_corrections_accepted");
    EXPECT_GE(accepted, 1);
    EXPECT_GE(r.result.counters.soc_steps, accepted);
    hven::Index seen = 0;
    for (const auto &it : r.trials) {
        if (it.size() == 2 && !it[0].accepted && it[1].accepted && it[1].step == it[0].step)
            ++seen;
        // A refused first trial is never followed by a shorter one that is then accepted after a
        // correction: when the iteration accepted a corrected point it tested nothing shorter.
        for (std::size_t i = 1; i < it.size(); ++i)
            if (it[i].accepted && it[i].step == it[0].step)
                for (std::size_t k = 1; k < i; ++k)
                    EXPECT_GE(it[k].step, it[0].step) << "a shorter trial before the correction";
    }
    EXPECT_EQ(seen, accepted);
}

// Refuses every corrected trial (under the key a correction's trial is a single trial) without a
// reading, before the acceptance strategy sees it: the correction loop stops there.
class SocRefusingProbe final : public hven::detail::GlobalizationMechanism {
  public:
    explicit SocRefusingProbe(std::unique_ptr<hven::detail::GlobalizationMechanism> inner)
        : inner_(std::move(inner)) {}
    double compute_step(hven::IpmLineSearchMode lsmode, double obj_scale, double mu,
                        double prim_obj, double barr_obj, Eigen::VectorXd &XSL,
                        Eigen::VectorXd &DXSL, Eigen::VectorXd &XSL2, Eigen::VectorXd &RHS,
                        Eigen::VectorXd &RHS2, AcceptanceStrategy &acceptance, double &alphap,
                        double &alphad, hven::IpmIterate &Citer,
                        const std::vector<hven::IpmIterate> &iters,
                        hven::detail::SolverContext &ctx) override {
        return inner_->compute_step(lsmode, obj_scale, mu, prim_obj, barr_obj, XSL, DXSL, XSL2, RHS,
                                    RHS2, acceptance, alphap, alphad, Citer, iters, ctx);
    }
    void max_primal_dual_step(Eigen::VectorXd &XSL, Eigen::VectorXd &DXSL, double bfrac,
                              double &alphap, double &alphad,
                              const hven::detail::SolverContext &ctx) override {
        inner_->max_primal_dual_step(XSL, DXSL, bfrac, alphap, alphad, ctx);
    }
    double run_acceptance_backtrack(hven::IpmLineSearchMode lsmode, double obj_scale, double mu,
                                    double prim_obj, double barr_obj, Eigen::VectorXd &XSL,
                                    Eigen::VectorXd &DXSL, Eigen::VectorXd &XSL2,
                                    Eigen::VectorXd &RHS, Eigen::VectorXd &RHS2,
                                    AcceptanceStrategy &acceptance, hven::IpmIterate &Citer,
                                    const std::vector<hven::IpmIterate> &iters,
                                    hven::detail::SolverContext &ctx) override {
        if (ctx.single_trial_) {
            ++refused;
            Citer.accepted = false;
            Citer.theta_at_first_rejection = -1.0;
            return 0.0;
        }
        return inner_->run_acceptance_backtrack(lsmode, obj_scale, mu, prim_obj, barr_obj, XSL,
                                                DXSL, XSL2, RHS, RHS2, acceptance, Citer, iters,
                                                ctx);
    }
    void reset() override { inner_->reset(); }
    int refused = 0;

  private:
    std::unique_ptr<hven::detail::GlobalizationMechanism> inner_;
};

// When every correction is refused, the iteration goes on with the original direction exactly as
// the run without corrections does: on the Maratos example, the corrected trials refused by a
// mechanism probe (before the acceptance strategy sees them), the solves with and without
// corrections take the same iterates.
TEST(SecondOrderCorrection, UnderTheAlphaMinKeyRefusedCorrectionsLeaveTheLadderAsItWas) {
    int corrected_runs = 0;
    int bounded_runs = 0;
    const auto check = [&](const std::shared_ptr<hven::Nlp> &nlp, const Eigen::VectorXd &start,
                           bool nested) {
        std::vector<Eigen::VectorXd> xs[2];
        hven::IpmResult res[2];
        int refused = 0;
        for (const int run : {0, 1}) {
            hven::IpmOptions o = alpha_min_filter(run == 0 ? 4 : 0);
            if (nested)
                o.advanced.restoration_mode = hven::IpmRestorationMode::kL1Nested;
            o.common.verbosity = hven::Verbosity::kSilent;
            o.common.threads = 1;
            o.phases = {hven::IpmPhase::kOptimize};
            hven::IpmSolver solver(o);
            IpmSolverImpl &impl = hven::detail::IpmSolverAccess::impl(solver);
            SocRefusingProbe *probe = nullptr;
            solver.set_iteration_callback(
                [&](const hven::IterationEvent &e) {
                    if (probe == nullptr) {
                        auto &m = NestedRestorationProbe::mechanism(impl);
                        auto w = std::make_unique<SocRefusingProbe>(std::move(m));
                        probe = w.get();
                        m = std::move(w);
                    }
                    xs[run].emplace_back(e.x);
                    return hven::CallbackAction::kContinue;
                },
                hven::IterationPayload::kVectors);
            const auto program = hven::detail::make_nlp_program(nlp);
            res[run] = solver.solve(hven::detail::problem_ref(*program), start);
            if (run == 0 && probe != nullptr)
                refused = probe->refused;
        }
        if (refused == 0)
            return;
        ++corrected_runs;
        bounded_runs += nested ? 1 : 0;
        EXPECT_EQ(
            res[0].counters.diagnostics.experimental.get("ipm.second_order_corrections_accepted"),
            0);
        EXPECT_GT(res[0].counters.soc_steps, 0);
        EXPECT_EQ(res[0].status, res[1].status);
        ASSERT_EQ(xs[0].size(), xs[1].size());
        for (std::size_t k = 0; k < xs[0].size(); ++k)
            EXPECT_EQ((xs[0][k] - xs[1][k]).cwiseAbs().maxCoeff(), 0.0) << "iterate " << k;
    };
    for (const double angle : {0.1, 0.3, 0.6, 1.0, 1.5, 2.5})
        for (const double radius : {1.0, 1.2}) {
            SCOPED_TRACE("Maratos from angle " + std::to_string(angle) + ", radius " +
                         std::to_string(radius));
            check(std::make_shared<MaratosExample>(),
                  Eigen::Vector2d(radius * std::cos(angle), radius * std::sin(angle)), false);
        }
    // Bounded: the corrections move the fraction-to-boundary lengths and the bound multipliers'
    // direction, which a refused correction must put back.
    for (const double x0 : kSocGridX0)
        for (const double x12 : kSocGridX12) {
            SCOPED_TRACE("Waechter-Biegler from x0 " + std::to_string(x0) +
                         ", x1 = x2 = " + std::to_string(x12));
            check(std::make_shared<WaechterBieglerExample>(), Eigen::Vector3d(x0, x12, x12), true);
        }
    EXPECT_GE(corrected_runs, 2) << "starts that try a correction must run";
    EXPECT_GE(bounded_runs, 1) << "a bounded start that tries a correction must run";
}

// v0.2.1: the experimental `ipm.monotone_barrier` (WB06's monotone Fiacco-McCormick schedule
// from the first iteration). A mechanism wrapper records, at every main step, the step's barrier
// parameter, whether a nested phase is active, and the primal fraction-to-the-boundary step the
// line search scaled the direction by, next to the steps the slack and bound blocks allow at
// WB06 (8)'s tau = max(0.99, 1 - mu) and at the constant 0.99. A second-order correction inside
// the step has a direction of its own and its own fraction to the boundary (WB06 (28)); each one
// tried is recorded, and a step that ends corrected carries the readings of the accepted one.
class MuTauRecorder final : public hven::detail::GlobalizationMechanism {
  public:
    struct Step {
        double mu;
        bool nested;
        double alphap, alpha_wb06, alpha_const;
        bool corrected = false;
    };
    explicit MuTauRecorder(std::unique_ptr<hven::detail::GlobalizationMechanism> inner)
        : inner_(std::move(inner)) {}
    double compute_step(hven::IpmLineSearchMode lsmode, double obj_scale, double mu,
                        double prim_obj, double barr_obj, Eigen::VectorXd &XSL,
                        Eigen::VectorXd &DXSL, Eigen::VectorXd &XSL2, Eigen::VectorXd &RHS,
                        Eigen::VectorXd &RHS2, AcceptanceStrategy &acceptance, double &alphap,
                        double &alphad, hven::IpmIterate &Citer,
                        const std::vector<hven::IpmIterate> &iters,
                        hven::detail::SolverContext &ctx) override {
        const bool nested = ctx.restoration_ != nullptr && ctx.restoration_->is_active() &&
                            ctx.restoration_->is_nested();
        double a_wb = primal_alpha(XSL, DXSL, std::max(0.99, 1.0 - mu), ctx);
        double a_c = primal_alpha(XSL, DXSL, 0.99, ctx);
        const std::size_t tried = corrections.size();
        step_mu_ = mu;
        const double r =
            inner_->compute_step(lsmode, obj_scale, mu, prim_obj, barr_obj, XSL, DXSL, XSL2, RHS,
                                 RHS2, acceptance, alphap, alphad, Citer, iters, ctx);
        step_mu_.reset();
        // The loop of corrections ends at the accepted one, so it is the last one scaled.
        const bool corrected = Citer.soc && corrections.size() > tried;
        if (corrected) {
            a_wb = corrections.back().alpha_wb06;
            a_c = corrections.back().alpha_const;
        }
        steps.push_back({mu, nested, alphap, a_wb, a_c, corrected});
        return r;
    }
    // Inside a step this is the entry every corrected direction is scaled through; the step's own
    // direction is scaled by the wrapped mechanism itself and does not pass here.
    void max_primal_dual_step(Eigen::VectorXd &XSL, Eigen::VectorXd &DXSL, double bfrac,
                              double &alphap, double &alphad,
                              const hven::detail::SolverContext &ctx) override {
        if (!step_mu_.has_value()) {
            inner_->max_primal_dual_step(XSL, DXSL, bfrac, alphap, alphad, ctx);
            return;
        }
        const double a_wb = primal_alpha(XSL, DXSL, std::max(0.99, 1.0 - *step_mu_), ctx);
        const double a_c = primal_alpha(XSL, DXSL, 0.99, ctx);
        inner_->max_primal_dual_step(XSL, DXSL, bfrac, alphap, alphad, ctx);
        corrections.push_back({*step_mu_, false, alphap, a_wb, a_c, true});
    }
    double run_acceptance_backtrack(hven::IpmLineSearchMode lsmode, double obj_scale, double mu,
                                    double prim_obj, double barr_obj, Eigen::VectorXd &XSL,
                                    Eigen::VectorXd &DXSL, Eigen::VectorXd &XSL2,
                                    Eigen::VectorXd &RHS, Eigen::VectorXd &RHS2,
                                    AcceptanceStrategy &acceptance, hven::IpmIterate &Citer,
                                    const std::vector<hven::IpmIterate> &iters,
                                    hven::detail::SolverContext &ctx) override {
        return inner_->run_acceptance_backtrack(lsmode, obj_scale, mu, prim_obj, barr_obj, XSL,
                                                DXSL, XSL2, RHS, RHS2, acceptance, Citer, iters,
                                                ctx);
    }
    void reset() override { inner_->reset(); }

    std::vector<Step> steps;
    std::vector<Step> corrections; // every corrected direction tried, accepted or not

  private:
    std::optional<double> step_mu_; // set while a step is being computed
    // The slack and variable-bound blocks' fraction-to-the-boundary step (the kernel the solver
    // runs), outside a nested phase.
    static double primal_alpha(const Eigen::VectorXd &XSL, const Eigen::VectorXd &DXSL, double tau,
                               const hven::detail::SolverContext &ctx) {
        Eigen::VectorXd xsl = XSL, dxsl = DXSL;
        const hven::detail::KktVector x(xsl, ctx.primal_vars_, ctx.slack_vars_, ctx.equal_cons_,
                                        ctx.inequal_cons_);
        const hven::detail::KktVector d(dxsl, ctx.primal_vars_, ctx.slack_vars_, ctx.equal_cons_,
                                        ctx.inequal_cons_);
        Eigen::VectorXd s = x.slacks(), ds = d.slacks();
        double a = hven::detail::max_step_to_boundary(s, ds, tau, ctx.inequal_cons_);
        if (ctx.bounds_ != nullptr) {
            const auto &b = *ctx.bounds_;
            const int nl = static_cast<int>(b.lower_idx_.size());
            const int nu = static_cast<int>(b.upper_idx_.size());
            Eigen::VectorXd dist(nl), dir(nl);
            for (int k = 0; k < nl; ++k) {
                dist[k] = x.primals()[b.lower_idx_[k]] - b.lower_val_[k];
                dir[k] = d.primals()[b.lower_idx_[k]];
            }
            a = std::min(a, hven::detail::max_step_to_boundary(dist, dir, tau, nl));
            dist.resize(nu);
            dir.resize(nu);
            for (int k = 0; k < nu; ++k) {
                dist[k] = b.upper_val_[k] - x.primals()[b.upper_idx_[k]];
                dir[k] = -d.primals()[b.upper_idx_[k]];
            }
            a = std::min(a, hven::detail::max_step_to_boundary(dist, dir, tau, nu));
        }
        return a;
    }

    std::unique_ptr<hven::detail::GlobalizationMechanism> inner_;
};

// The new search (nested l1 restoration, filter) with the key, starting at mu = 0.1 (WB06).
hven::IpmOptions monotone_new_search(bool key = true) {
    hven::IpmOptions o;
    o.advanced.restoration_mode = hven::IpmRestorationMode::kL1Nested;
    for (const char *k : {"ipm.line_search_alpha_min", "ipm.barrier_model_slope",
                          "ipm.acceptance_reset_on_free_mu", "ipm.perturbed_pivot_curvature_test"})
        o.experimental.set(k, "true");
    if (key)
        o.experimental.set("ipm.monotone_barrier", "true");
    o.barrier_initial = 0.1;
    return o;
}

std::vector<MuTauRecorder::Step>
record_mu_tau(hven::IpmOptions o, const std::shared_ptr<hven::Nlp> &nlp,
              const Eigen::VectorXd &start, hven::IpmResult *result = nullptr,
              std::vector<MuTauRecorder::Step> *corrections = nullptr) {
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.phases = {hven::IpmPhase::kOptimize};
    hven::IpmSolver solver(o);
    IpmSolverImpl &impl = hven::detail::IpmSolverAccess::impl(solver);
    MuTauRecorder *rec = nullptr;
    solver.set_iteration_callback([&](const hven::IterationEvent &) {
        if (rec == nullptr) {
            auto &m = NestedRestorationProbe::mechanism(impl);
            auto w = std::make_unique<MuTauRecorder>(std::move(m));
            rec = w.get();
            m = std::move(w);
        }
        return hven::CallbackAction::kContinue;
    });
    const auto program = hven::detail::make_nlp_program(nlp);
    const hven::IpmResult r = solver.solve(hven::detail::problem_ref(*program), start);
    if (result != nullptr)
        *result = r;
    if (corrections != nullptr && rec != nullptr)
        *corrections = rec->corrections;
    return rec != nullptr ? rec->steps : std::vector<MuTauRecorder::Step>{};
}

// WB06 A-1..A-3: the first barrier problem is barrier_initial's, and mu never rises outside a
// restoration phase (the return restores the outer mu). Off the key the monitored governor's free
// mode takes mu to barrier_min at the first iteration from this centred start.
// From x0 = -3 the soft step's WB06 R-3 test (1-norm, with the bound complementarity) refuses the
// iteration-3 trial (its bound complementarity rises 7x) and the third restoration phase ends at
// x = (-1, 0, 0), a local minimizer of the l1 infeasibility (theta_1 = 1.5): a stationary point of
// the phase's problem the published method may converge to (WB06 Sec. 3.3), recorded as such.
TEST(MonotoneBarrier, MuStartsAtBarrierInitialAndNeverRises) {
    for (const double x0 : {-3.0, -0.5, 1.5}) {
        SCOPED_TRACE(x0);
        hven::IpmResult res;
        const auto steps =
            record_mu_tau(monotone_new_search(), std::make_shared<WaechterBieglerExample>(),
                          Eigen::Vector3d(x0, 0.1, 0.1), &res);
        const bool l1_kink = x0 == -3.0;
        EXPECT_EQ(res.status,
                  l1_kink ? hven::SolveStatus::kInfeasible : hven::SolveStatus::kOptimal)
            << res.message;
        if (l1_kink)
            EXPECT_NEAR(res.x[0], -1.0, 1e-3);
        ASSERT_GE(steps.size(), 2u);
        ASSERT_FALSE(steps[0].nested);
        EXPECT_EQ(steps[0].mu, 0.1);
        double last = steps[0].mu;
        int decreases = 0;
        for (const auto &st : steps) {
            if (st.nested)
                continue;
            EXPECT_LE(st.mu, last);
            decreases += st.mu < last ? 1 : 0;
            last = st.mu;
        }
        if (!l1_kink)
            EXPECT_GE(decreases, 1);
    }
}

// Equalities only, no variable bound: x0^2 + x1^2 = 1, minimize x0 + x1 (solution -(1, 1)/sqrt 2).
struct EqualityCircle final : hven::Nlp {
    hven::NlpDimensions dimensions() const override { return {2, 1, 2, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl.setConstant(-std::numeric_limits<double>::infinity());
        xu.setConstant(std::numeric_limits<double>::infinity());
        gl << 1.0;
        gu << 1.0;
    }
    double eval_f(hven::ConstVecRef x) const override { return x[0] + x[1]; }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef g) const override { g << 1.0, 1.0; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g << x[0] * x[0] + x[1] * x[1];
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
        v << 2.0 * x[0], 2.0 * x[1];
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef lambda,
                      hven::VecRef v) const override {
        v << 2.0 * lambda[0], 2.0 * lambda[0];
    }
    std::string name() const override { return "EqualityCircle"; }
};

// WB06 A-3 with no barrier term: a problem with neither inequality nor variable bound still
// decreases mu once its barrier problem (the problem itself) is solved to kBarrierTolFactor mu
// (Ipopt's MonotoneMuUpdate runs whatever the bounds). Before, mu stayed at barrier_initial for
// the whole solve, which reached tau (8) and a nested phase's entry mu-bar.
TEST(MonotoneBarrier, MuDecreasesWithoutBarrierTerms) {
    for (const double x0 : {-2.0, 0.3, 1.5}) {
        SCOPED_TRACE(x0);
        hven::IpmResult res;
        const auto steps = record_mu_tau(monotone_new_search(), std::make_shared<EqualityCircle>(),
                                         Eigen::Vector2d(x0, 0.8), &res);
        EXPECT_EQ(res.status, hven::SolveStatus::kOptimal) << res.message;
        ASSERT_GE(steps.size(), 2u);
        EXPECT_LE(steps[0].mu, 0.1);
        double last = steps[0].mu;
        for (const auto &st : steps) {
            if (st.nested)
                continue;
            EXPECT_LE(st.mu, last);
            last = st.mu;
        }
        EXPECT_LT(last, 1e-3) << "mu stayed near barrier_initial";
    }
}

// WB06 (8): every step's primal fraction to the boundary is taken at tau = max(0.99, 1 - mu), on
// the direction the step takes: a second-order correction is cut on its own direction (WB06 (28)),
// so an accepted one can be far shorter than the uncorrected direction allowed. That is what the
// start (-0.5, 1, 1) does at its tenth step, where the correction is cut to 0.002 and the
// uncorrected direction could have been taken whole; which start accepts a correction, and
// whether one does, depends on the arithmetic of the build, so nothing here asks for it. Vacuity
// guards: a step where tau = 1 - mu differs from the constant 0.99, and a correction tried.
TEST(MonotoneBarrier, TheFractionToTheBoundaryIsOneMinusMu) {
    int distinct = 0;
    std::size_t tried = 0;
    for (const double x0 : {-3.0, -2.0, -1.0, -0.5, 0.5, 1.5, 3.0})
        for (const double x12 : {0.1, 1.0}) {
            SCOPED_TRACE("x0 " + std::to_string(x0) + " x12 " + std::to_string(x12));
            hven::IpmResult res;
            std::vector<MuTauRecorder::Step> corrections;
            const auto steps =
                record_mu_tau(monotone_new_search(), std::make_shared<WaechterBieglerExample>(),
                              Eigen::Vector3d(x0, x12, x12), &res, &corrections);
            for (const auto &st : steps) {
                if (st.nested)
                    continue;
                EXPECT_EQ(st.alphap, st.alpha_wb06)
                    << "mu " << st.mu << (st.corrected ? " corrected" : "");
                distinct += st.alpha_wb06 != st.alpha_const ? 1 : 0;
            }
            for (const auto &c : corrections)
                EXPECT_EQ(c.alphap, c.alpha_wb06) << "a correction tried at mu " << c.mu;
            EXPECT_EQ(corrections.size(), static_cast<std::size_t>(res.counters.soc_steps))
                << "the recorder saw every correction";
            tried += corrections.size();
        }
    EXPECT_GE(distinct, 1) << "vacuous: no step where tau = 1 - mu binds";
    // In SAFER_FAST a processor's route may try none; the next test forces one.
    if (!hven::test_support::kSaferFast)
        EXPECT_GE(tried, 1U) << "vacuous: no correction was tried";
}

// Built so that its first step tries a second-order correction that the bound cuts. From (0, 0, 1),
// with y >= 0: the objective asks x0 for a unit step, which the row x1 + kWall x0^2 = 0, flat in x0
// at the start, answers with a violation of order kWall, past the filter's ceiling (1e4 there); and
// it asks y for a step to about -2, past its bound. y and the pair (x0, x1) share no term, so every
// correction, which changes x1 alone, keeps y's direction and is cut at the same bound.
struct CurvedWallBesideABound final : hven::Nlp {
    static constexpr double kWall = 1e6;
    hven::NlpDimensions dimensions() const override { return {3, 1, 2, 3}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl << -inf, -inf, 0.0;
        xu.setConstant(inf);
        gl << 0.0;
        gu << 0.0;
    }
    double eval_f(hven::ConstVecRef x) const override {
        return 0.5 * ((x[0] - 1.0) * (x[0] - 1.0) + x[1] * x[1] + (x[2] + 2.0) * (x[2] + 2.0));
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g << x[0] - 1.0, x[1], x[2] + 2.0;
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g << x[1] + kWall * x[0] * x[0];
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
        v << 2.0 * kWall * x[0], 1.0;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1, 2;
        c << 0, 1, 2;
    }
    void eval_hessian(hven::ConstVecRef, double sigma, hven::ConstVecRef lambda,
                      hven::VecRef v) const override {
        v << sigma + 2.0 * kWall * lambda[0], sigma, sigma;
    }
    std::string name() const override { return "CurvedWallBesideABound"; }
};

// WB06 (28) uses (8)'s tau too. The grid above cannot show it: every correction there is tried at
// mu = 0.1, where max(0.99, 1 - mu) is 0.99, the constant a wrong implementation would use. Here
// the corrections are tried at mu = 1e-4, where the two differ, and the bound cuts them.
TEST(MonotoneBarrier, ACorrectionsFractionToTheBoundaryIsOneMinusMu) {
    hven::IpmOptions o = monotone_new_search();
    o.barrier_initial = 1e-4;
    o.common.max_iterations = 1;
    hven::IpmResult res;
    std::vector<MuTauRecorder::Step> corrections;
    const auto steps = record_mu_tau(o, std::make_shared<CurvedWallBesideABound>(),
                                     Eigen::Vector3d(0.0, 0.0, 1.0), &res, &corrections);
    ASSERT_GE(steps.size(), 1u);
    EXPECT_EQ(steps[0].mu, 1e-4);
    ASSERT_GE(corrections.size(), 1u) << "vacuous: no correction was tried";
    EXPECT_EQ(corrections.size(), static_cast<std::size_t>(res.counters.soc_steps));
    for (const auto &c : corrections) {
        EXPECT_EQ(c.mu, 1e-4);
        EXPECT_LT(c.alpha_const, c.alpha_wb06) << "vacuous: the bound does not cut this correction";
        EXPECT_LT(c.alpha_wb06, 1.0);
        EXPECT_EQ(c.alphap, c.alpha_wb06);
    }
}

// WB06 Sec. 3.3.1 with Ipopt's first-iteration rule: a nested phase starts at its entry mu-bar >=
// the outer mu and keeps it for its first iteration; inside the phase mu never rises.
TEST(MonotoneBarrier, TheNestedPhaseKeepsItsEntryMuForItsFirstIteration) {
    int episodes = 0;
    for (const auto &[name, options] : nested_configurations()) {
        SCOPED_TRACE(name);
        hven::IpmOptions o = options;
        o.experimental.set("ipm.monotone_barrier", "true");
        o.barrier_initial = 0.1;
        std::vector<std::pair<std::shared_ptr<hven::Nlp>, Eigen::VectorXd>> runs = {
            {std::make_shared<InfeasibleCircle>(), Eigen::Vector2d(1.0, 0.5)},
            {std::make_shared<InfeasibleBox>(), Eigen::Vector2d(0.5, 0.5)}};
        for (const double x0 : {-3.0, -2.0, -1.0, -0.5})
            for (const double x12 : {0.1, 1.0})
                runs.emplace_back(std::make_shared<WaechterBieglerExample>(),
                                  Eigen::Vector3d(x0, x12, x12));
        for (const auto &[nlp, start] : runs) {
            const auto steps = record_mu_tau(o, nlp, start);
            for (std::size_t i = 0; i < steps.size(); ++i) {
                if (!steps[i].nested || (i > 0 && steps[i - 1].nested))
                    continue;
                std::size_t j = i;
                while (j + 1 < steps.size() && steps[j + 1].nested)
                    ++j;
                if (j == i)
                    continue;
                ++episodes;
                if (i > 0)
                    EXPECT_GE(steps[i].mu, steps[i - 1].mu);
                EXPECT_EQ(steps[i + 1].mu, steps[i].mu) << "phase of " << (j - i + 1) << " steps";
                for (std::size_t k = i + 1; k <= j; ++k)
                    EXPECT_LE(steps[k].mu, steps[k - 1].mu);
            }
        }
    }
    EXPECT_GE(episodes, 1) << "vacuous: no phase of two steps";
}

// ===========================================================================
// The experimental ipm.filter_augment_above_theta_min inside the solver. The key clears the
// filter's published augmentation flag (W&B 2006 A-7), so every accept at theta_k > theta_min
// augments the filter; FilterAcceptance.TheStricterRuleDiffersFromA7ExactlyAboveThetaMinWhen...
// (test_filter_acceptance.cpp) proves the two rules differ in exactly that case.
// ===========================================================================

// Records, for every accepted trial of the filter, whether the filter was augmented and whether
// it should have been by the rule the flag selects -- (19) without the theta_min gate and (20)
// evaluated here from their formulas on the arguments of the acceptance test (the round-off
// relaxation of (20) is on: the solver sets it under ipm.line_search_alpha_min). Every virtual is
// forwarded, so the wrapped solve is the unwrapped one (checked below).
class AugmentationRecorder final : public AcceptanceStrategy {
  public:
    explicit AugmentationRecorder(std::unique_ptr<AcceptanceStrategy> inner)
        : inner_(std::move(inner)),
          filter_(dynamic_cast<hven::detail::FilterAcceptance *>(inner_.get())) {}
    bool is_iterate_acceptable(const ProgressMeasures &current, const ProgressMeasures &trial,
                               const ProgressMeasures &pred, double objective_multiplier,
                               double step_length) override {
        const std::vector<std::pair<double, double>> before = entries();
        const bool ok =
            inner_->is_iterate_acceptable(current, trial, pred, objective_multiplier, step_length);
        if (!ok || filter_ == nullptr)
            return ok;
        const std::vector<std::pair<double, double>> after = entries();
        const double phi_c = current.objective + current.auxiliary;
        const double theta_c = current.infeasibility;
        const std::pair<double, double> pair{phi_c - hven::detail::kFilterGammaPhi * theta_c,
                                             (1.0 - hven::detail::kFilterGammaTheta) * theta_c};
        const bool augmented = !after.empty() && after.back() == pair && after != before;
        const double m_f = pred.objective;
        const bool switching =
            m_f > 0.0 &&
            step_length * std::pow(m_f / step_length, hven::detail::kSwitchingSPhi) >
                hven::detail::kSwitchingDelta * std::pow(theta_c, hven::detail::kSwitchingSTheta);
        const double phi_t = trial.objective + trial.auxiliary;
        const bool armijo = (phi_t - phi_c) - (-hven::detail::kArmijoEtaPhi * m_f) <=
                            10.0 * std::numeric_limits<double>::epsilon() * std::abs(phi_c);
        const bool above = theta_c > filter_->theta_min();
        const bool expected = filter_->published_filter_augmentation()
                                  ? !(switching && armijo)
                                  : !(!above && switching && armijo);
        ++accepts_;
        if (above && switching && armijo)
            ++in_case_;
        if (augmented != expected)
            ++mismatches_;
        return ok;
    }
    bool is_infeasibility_sufficiently_reduced(const ProgressMeasures &reference,
                                               const ProgressMeasures &trial) const override {
        return inner_->is_infeasibility_sufficiently_reduced(reference, trial);
    }
    void reset() override { inner_->reset(); }
    void reset_phase() override { inner_->reset_phase(); }
    void set_fixed_switching_bounds(bool on) override { inner_->set_fixed_switching_bounds(on); }
    void set_restore_switching_bounds_on_return(bool on) override {
        inner_->set_restore_switching_bounds_on_return(on);
    }
    bool reset_barrier_history() override { return inner_->reset_barrier_history(); }
    bool drives_classic_path() const override { return inner_->drives_classic_path(); }
    void notify_switch_to_feasibility(const ProgressMeasures &c) override {
        inner_->notify_switch_to_feasibility(c);
    }
    void notify_switch_to_optimality(const ProgressMeasures &c) override {
        inner_->notify_switch_to_optimality(c);
    }
    void append_diagnostics(hven::IpmPhaseReport &r) const override {
        inner_->append_diagnostics(r);
    }
    void retract_last_acceptance() override { inner_->retract_last_acceptance(); }
    void notify_unchecked_step() override { inner_->notify_unchecked_step(); }
    void prepare_restoration_start(const ProgressMeasures &c) override {
        inner_->prepare_restoration_start(c);
    }
    void set_roundoff_relaxation(bool on) override { inner_->set_roundoff_relaxation(on); }
    void set_published_width_update(bool on) override { inner_->set_published_width_update(on); }
    void set_published_filter_augmentation(bool on) override {
        inner_->set_published_filter_augmentation(on);
    }
    double minimum_step_length(const ProgressMeasures &c, double slope) const override {
        return inner_->minimum_step_length(c, slope);
    }
    double classic_line_search(hven::IpmLineSearchMode lsmode, double obj_scale, double mu,
                               double prim_obj, double barr_obj, Eigen::VectorXd &XSL,
                               Eigen::VectorXd &DXSL, Eigen::VectorXd &XSL2, Eigen::VectorXd &RHS,
                               Eigen::VectorXd &RHS2, hven::IpmIterate &Citer,
                               const std::vector<hven::IpmIterate> &iters) override {
        return inner_->classic_line_search(lsmode, obj_scale, mu, prim_obj, barr_obj, XSL, DXSL,
                                           XSL2, RHS, RHS2, Citer, iters);
    }
    int accepts_ = 0;    ///< Accepted trials of the filter.
    int in_case_ = 0;    ///< Of those, at theta > theta_min with (19) and (20) holding.
    int mismatches_ = 0; ///< Accepts whose augmentation disagreed with the selected rule.

  private:
    std::vector<std::pair<double, double>> entries() const {
        std::vector<std::pair<double, double>> e;
        for (std::size_t i = 0; filter_ != nullptr && i < filter_->filter_size(); ++i)
            e.push_back(filter_->filter_entry(i));
        return e;
    }
    std::unique_ptr<AcceptanceStrategy> inner_;
    hven::detail::FilterAcceptance *filter_;
};

// How a solve of AugmentationRun meets the solver's acceptance strategy at its first iteration
// event, before any line search.
enum class AtStart { kRead, kRecord, kSelectStricterRule };

struct AugmentationRun {
    hven::IpmResult result;
    std::vector<Eigen::VectorXd> xs;
    bool filter = false;         ///< The strategy is a FilterAcceptance.
    bool switching = false;      ///< It is a SwitchingAcceptance (filter or funnel).
    bool published_rule = false; ///< Its published-augmentation flag, as the solver set it.
    AugmentationRecorder *recorder = nullptr;
    std::unique_ptr<hven::IpmSolver> solver;
};

// HS39 (min -x1 s.t. x2 = x1^3 + x3^2, x1^2 = x2 + x4^2; f* = -1) from a start 30 % off the
// published one, (2.63531, 1.97975, 1.89938, 1.76222) to five digits, formed by the same
// arithmetic the start search used. From it the stricter rule takes about a third of the
// published rule's iterations: its filter holds an iterate the published rule leaves out and
// rejects the trial that sends the published search on its long way -- the behaviour seen on
// HS100LNP (CHANGELOG.md).
Eigen::VectorXd hs39_shifted_start() {
    Eigen::VectorXd x0(4);
    int i = 0;
    for (const int m : {17059, 9775, 8882, 7358}) {
        const double u = (static_cast<double>(m) / 10000.0) - 1.0;
        x0[i++] = 2.0 * (1.0 + 0.3 * u) + 0.3 * u;
    }
    return x0;
}

AugmentationRun run_augmentation(hven::IpmOptions o, AtStart at_start, int hs = 39,
                                 const Eigen::VectorXd *start = nullptr) {
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    AugmentationRun r;
    r.solver = std::make_unique<hven::IpmSolver>(o);
    IpmSolverImpl &impl = hven::detail::IpmSolverAccess::impl(*r.solver);
    bool first = true;
    r.solver->set_iteration_callback(
        [&](const hven::IterationEvent &e) {
            if (first) {
                first = false;
                auto &acc = NestedRestorationProbe::acceptance(impl);
                auto *sw = dynamic_cast<hven::detail::SwitchingAcceptance *>(acc.get());
                r.switching = sw != nullptr;
                r.filter = dynamic_cast<hven::detail::FilterAcceptance *>(acc.get()) != nullptr;
                r.published_rule = sw != nullptr && sw->published_filter_augmentation();
                if (at_start == AtStart::kSelectStricterRule && sw != nullptr)
                    sw->set_published_filter_augmentation(false);
                if (at_start == AtStart::kRecord) {
                    auto w = std::make_unique<AugmentationRecorder>(std::move(acc));
                    r.recorder = w.get();
                    acc = std::move(w);
                }
            }
            r.xs.emplace_back(e.x);
            return hven::CallbackAction::kContinue;
        },
        hven::IterationPayload::kVectors);
    const hven::test_support::HsProblem p = hven::test_support::make_hs(hs);
    r.result = r.solver->solve(hven::detail::problem_ref(*p.model),
                               start != nullptr ? *start : p.model->start_point());
    return r;
}

hven::IpmOptions with_stricter_rule(hven::IpmOptions o = {}) {
    o.experimental.set("ipm.filter_augment_above_theta_min", "true");
    return o;
}

// Two runs are the same solve: every iterate bit for bit, and the outcome.
void expect_same_solve(const AugmentationRun &a, const AugmentationRun &b) {
    EXPECT_EQ(a.result.status, b.result.status);
    EXPECT_EQ(a.result.iterations, b.result.iterations);
    EXPECT_EQ(a.result.counters.factorizations, b.result.counters.factorizations);
    ASSERT_EQ(a.xs.size(), b.xs.size());
    for (std::size_t k = 0; k < a.xs.size(); ++k)
        EXPECT_TRUE(a.xs[k] == b.xs[k]) << "iterate " << k;
    EXPECT_TRUE(a.result.x == b.result.x);
}

// The key reaches the filter: off, the solver selects the published rule (A-7); on, the stricter
// one; with ipm.line_search_alpha_min off (the v0.2.0 search, where every H-type accept augments)
// the flag is off as before. The same under a free barrier strategy and the probe oracle.
TEST(FilterAugmentAboveThetaMin, TheKeySelectsTheRuleOnTheSolversFilter) {
    hven::IpmOptions adaptive;
    adaptive.advanced.barrier_governor_mode = hven::IpmBarrierGovernorMode::kClassicAdaptive;
    adaptive.advanced.never_monotone = true;
    hven::IpmOptions probe;
    probe.advanced.optimize_barrier_mode = hven::IpmBarrierMode::kProbe;
    for (const auto &[name, base] : std::vector<std::pair<const char *, hven::IpmOptions>>{
             {"default", {}},
             {"filter_l1", hven::ipm_preset("filter_l1")},
             {"adaptive", adaptive},
             {"probe", probe}}) {
        SCOPED_TRACE(name);
        const AugmentationRun off = run_augmentation(base, AtStart::kRead);
        ASSERT_TRUE(off.filter);
        EXPECT_TRUE(off.published_rule);
        const AugmentationRun on = run_augmentation(with_stricter_rule(base), AtStart::kRead);
        ASSERT_TRUE(on.filter);
        EXPECT_FALSE(on.published_rule);
    }
    const AugmentationRun v020 =
        run_augmentation(hven::test_support::ipm_v020_search(), AtStart::kRead);
    ASSERT_TRUE(v020.filter);
    EXPECT_FALSE(v020.published_rule);
}

// The key on IS the solver with the published flag cleared: on HS39 from the shifted start the
// run with the key and the run without it whose filter has the flag cleared before the first line
// search are the same solve, iterate for iterate. Without the key the solve differs (its filter
// differs), and both reach f* = -1; which takes fewer iterations depends on the trajectory and is
// not asserted. Every accept follows the rule its flag selects, in both runs, and each run has
// accepts in the one case where the rules differ.
TEST(FilterAugmentAboveThetaMin, TheKeyIsTheStricterRuleAndChangesTheSolve) {
    const Eigen::VectorXd x0 = hs39_shifted_start();
    const AugmentationRun on = run_augmentation(with_stricter_rule(), AtStart::kRead, 39, &x0);
    const AugmentationRun cleared = run_augmentation({}, AtStart::kSelectStricterRule, 39, &x0);
    expect_same_solve(on, cleared);

    const AugmentationRun off = run_augmentation({}, AtStart::kRead, 39, &x0);
    for (const AugmentationRun *r : {&on, &off}) {
        EXPECT_EQ(r->result.status, hven::SolveStatus::kOptimal) << r->result.message;
        EXPECT_NEAR(r->result.f, -1.0, 1e-6);
    }
    bool differ = on.xs.size() != off.xs.size();
    for (std::size_t k = 0; !differ && k < on.xs.size(); ++k)
        differ = !(on.xs[k] == off.xs[k]);
    EXPECT_TRUE(differ) << "the two rules' filters differ, and so do the solves";

    const AugmentationRun off_recorded = run_augmentation({}, AtStart::kRecord, 39, &x0);
    const AugmentationRun on_recorded =
        run_augmentation(with_stricter_rule(), AtStart::kRecord, 39, &x0);
    expect_same_solve(off_recorded, off); // The recorder is transparent.
    expect_same_solve(on_recorded, on);
    for (const AugmentationRun *r : {&off_recorded, &on_recorded}) {
        ASSERT_NE(r->recorder, nullptr);
        EXPECT_GT(r->recorder->accepts_, 0);
        EXPECT_EQ(r->recorder->mismatches_, 0);
    }
    EXPECT_GT(off_recorded.recorder->in_case_, 0) << "vacuous: no accept where the rules differ";
    EXPECT_GT(on_recorded.recorder->in_case_, 0)
        << "vacuous: the stricter rule's run has no accept where the rules differ";
}

// No effect without a filter: under the funnel and the merit test the key changes nothing.
TEST(FilterAugmentAboveThetaMin, TheFunnelAndTheMeritTestAreUnchanged) {
    const Eigen::VectorXd x0 = hs39_shifted_start();
    for (const auto mode : {hven::IpmAcceptanceMode::kFunnel, hven::IpmAcceptanceMode::kMerit}) {
        SCOPED_TRACE(static_cast<int>(mode));
        hven::IpmOptions o;
        o.advanced.acceptance_mode = mode;
        const AugmentationRun off = run_augmentation(o, AtStart::kRead, 39, &x0);
        const AugmentationRun on = run_augmentation(with_stricter_rule(o), AtStart::kRead, 39, &x0);
        EXPECT_FALSE(on.filter);
        expect_same_solve(on, off);
    }
}

} // namespace

namespace {

// 2e-6 - 1e-6 x = 0, x <= 3, and ten rows 0 <= 0.
struct SmallSlopeWithZeroRows final : hven::Nlp {
    static constexpr int kZeroRows = 10;
    hven::NlpDimensions dimensions() const override { return {1, 1 + kZeroRows, 1, 1}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl << -inf;
        xu << 3.0;
        gl.setConstant(-inf);
        gl[0] = 0.0;
        gu.setZero();
    }
    double eval_f(hven::ConstVecRef) const override { return 0.0; }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef g) const override { g.setZero(); }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g.setZero();
        g[0] = 2e-6 - 1e-6 * x[0];
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef a) const override { a << -1e-6; }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef, hven::VecRef h) const override {
        h << 0.0;
    }
    std::string name() const override { return "SmallSlopeWithZeroRows"; }
};

} // namespace

// Under `ipm.slack_reset_rule` 0 a row 0 <= 0 completes to max(s, negative_slack_reset), which less
// s is not the row's value. The proximal phase's two checks behind kInfeasible read the rows as
// evaluated. Read the other way, the ten rows are violated by 5e-5 each: the point counts as that
// far outside its constraints, and the test passes although x = 2 satisfies them all.
TEST(RestorationVerdict, TheProximalChecksReadTheRowsAsEvaluatedAfterTheSlackReset) {
    constexpr int rows = SmallSlopeWithZeroRows::kZeroRows;
    const auto program = hven::detail::make_nlp_program(std::make_shared<SmallSlopeWithZeroRows>());
    ASSERT_EQ(program->equal_cons_, 1);
    ASSERT_EQ(program->inequal_cons_, rows);
    const int dim = 1 + rows + 1 + rows; // primals, slacks, equalities, inequalities

    const Eigen::VectorXd g = Eigen::VectorXd::Zero(rows);
    Eigen::VectorXd xsl = Eigen::VectorXd::Zero(dim);
    xsl.segment(1, rows).setConstant(1e-9);
    Eigen::VectorXd slacks = xsl.segment(1, rows);
    Eigen::VectorXd completed = g;
    hven::detail::apply_reset_slacks(slacks, completed, rows, 5e-5);
    ASSERT_EQ(completed, Eigen::VectorXd::Constant(rows, 5e-5)) << "PREMISE";
    Eigen::VectorXd rhs = Eigen::VectorXd::Zero(dim);
    rhs[1 + rows] = 2e-6;
    rhs.tail(rows) = completed;

    hven::detail::BoundSet bounds;
    bounds.upper_idx_ = Eigen::VectorXi::Zero(1);
    bounds.upper_val_ = Eigen::VectorXd::Constant(1, 3.0);
    IpmSolverImpl solver;
    NestedRestorationProbe::enter_proximal(solver, *program, bounds, g);

    EXPECT_EQ(NestedRestorationProbe::declared_violation(solver, xsl, rhs), 2e-6);

    hven::SpMatRM kkt(dim, dim);
    kkt.insert(0, 1 + rows) = -1e-6; // the equality's derivative
    kkt.makeCompressed();
    EXPECT_FALSE(NestedRestorationProbe::confirms(solver, xsl, rhs, kkt));
    kkt.coeffRef(0, 1 + rows) = 0.0;
    EXPECT_TRUE(NestedRestorationProbe::confirms(solver, xsl, rhs, kkt)) << "without a slope";
}

// In an active proximal restoration iteration the evaluation keeps the inequality values for the
// violation test: seeded with 7 before the solve, the line resto_ig_scratch_ = v_rhs.iq_cons()
// leaves the constant -2e-6 there at the first active hook.
TEST(NestedRestorationSolver, TheActiveProximalEvaluationKeepsTheInequalityValues) {
    hven::IpmOptions o;
    o.phases = {hven::IpmPhase::kOptimize};
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.advanced.restoration_mode = hven::IpmRestorationMode::kProximalSwitch;
    o.advanced.max_restoration_entries = 1;
    hven::IpmSolver solver(o);
    IpmSolverImpl &impl = hven::detail::IpmSolverAccess::impl(solver);
    NestedRestorationProbe::seed_resto_ig_scratch(impl, 7.0);
    int active = 0;
    double first_value = std::numeric_limits<double>::quiet_NaN();
    using Vector = Eigen::Ref<const Eigen::VectorXd>;
    solver.set_kkt_hook(
        [&](int, double, const Vector &, double, const Vector &, const Vector &, hven::SpMatRM &) {
            if (NestedRestorationProbe::restoration_active(impl) && active++ == 0)
                first_value = NestedRestorationProbe::resto_ig_scratch(impl);
            return 0;
        });
    const auto program =
        hven::detail::make_nlp_program(std::make_shared<InfeasibleCircleWithSlackInequality>());
    const hven::IpmResult r =
        solver.solve(hven::detail::problem_ref(*program), Eigen::Vector2d(1.0, 0.5));
    EXPECT_GE(r.counters.restoration_entries, 1) << r.message;
    EXPECT_GT(active, 0) << "vacuous: no active restoration iteration was hooked";
    EXPECT_DOUBLE_EQ(first_value, -2.0e-6);
}
