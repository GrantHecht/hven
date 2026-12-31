// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// nlp_model.h — the driver-facing NLP:
//
//     min   f(x)
//     s.t.  cE(x)  = 0
//           cI(x) <= 0
//           l <= x <= u
//
// NlpModel is a pure interface.
//
// MULTIPLIER SIGN CONVENTION -- IDENTICAL to qp_problem.h's stationarity
// condition, with cE/cI/Je/Ji standing in for that header's be/bi/Ae/Ai:
//
//     grad(f)(x) + Je(x)^T lambda_e + Ji(x)^T lambda_i - z = 0,  lambda_i >= 0
//
// where Je = eval_jac_e(x), Ji = eval_jac_i(x), grad(f) = eval_grad(x). z is
// the bound multiplier: >= 0 when a variable sits at its active lower bound,
// <= 0 at an active upper bound, 0 when free -- again exactly qp_problem.h's
// convention.
//
// EXACT LAGRANGIAN HESSIAN. eval_hess(x, obj_scale, lambda_e, lambda_i)
// returns the upper triangle only (SpMatRM -- same storage convention as
// qp_problem.h::H) of
//
//     obj_scale * hess(f)(x)
//       + sum_i lambda_e(i) * hess(cE_i)(x) + sum_j lambda_i(j) * hess(cI_j)(x)
//
// i.e. the Hessian, with respect to x, of
// L(x, lambda) = obj_scale*f(x) + lambda_e^T cE(x) + lambda_i^T cI(x) -- the
// SAME Lagrangian sign convention as the stationarity condition above
// (+lambda_e^T cE, +lambda_i^T cI). obj_scale exists for driver-side scaling;
// callers that do not scale pass obj_scale = 1.0.
//
// STRUCTURAL PATTERN INVARIANCE -- A BINDING PRECONDITION ON EVERY
// IMPLEMENTER. eval_hess, eval_jac_e and eval_jac_i must each return the SAME
// SPARSITY PATTERN at every x: the set of (row, col) entries a model emits is
// a property of the MODEL, not of the point it is evaluated at -- AND, FOR
// eval_hess, NOT OF THE ARGUMENTS IT IS CALLED WITH: the pattern must be
// independent of `obj_scale` and of the `lambda_e`/`lambda_i` VALUES as well.
// Concretely, an implementation may NOT skip constraint j's Hessian block
// because `lambda_i(j) == 0.0`, nor drop the objective block at
// `obj_scale == 0.0` -- both must be emitted as structural zeros; an entry
// whose value happens to be 0.0 at some particular x must still be emitted,
// as a structural zero (Eigen's setFromTriplets preserves explicit zeros).
// The warm-start machinery keys its cached-factorization structural hash
// (sqp_warm_state.h's SqpWarmState::structure_hash, over walk_engine.h's
// detail::structural_hash) on these patterns alone, so a pattern that shifts
// with x or with the arguments silently forfeits hot starts or matches a hash
// whose symbolic factorization no longer describes the matrix -- neither
// failure detectable from inside the engine, which is why it is stated here
// as a requirement on the model instead.

#include <optional>

#include <Eigen/SparseCore>

#include <hven/core/compiler.h>
#include <hven/core/types.h>

namespace hven::detail {

// The driver-facing NLP. IMPLEMENTER PRECONDITION: eval_hess/eval_jac_e/
// eval_jac_i return an x-INDEPENDENT sparsity pattern, and eval_hess's is
// additionally independent of `obj_scale` and of the lambda_e/lambda_i
// VALUES it is called with -- see this header's STRUCTURAL PATTERN
// INVARIANCE note.
class NlpModel {
  public:
    virtual ~NlpModel() = default;

    /// @brief Number of variables.
    virtual Index n() const = 0;
    /// @brief Number of equality constraints.
    virtual Index me() const = 0;
    /// @brief Number of inequality constraints.
    virtual Index mi() const = 0;

    /// @brief Objective value at x.
    virtual double eval_f(const Vec &x) const = 0;
    /// @brief Objective gradient at x, size n().
    [[deprecated(
        "use eval_grad_in_place; deprecated in M6 W5; removal is a separate declared break")]]
    virtual Vec eval_grad(const Vec &x) const = 0;
    /// @brief Equality residuals at x, size me().
    [[deprecated(
        "use eval_ce_in_place; deprecated in M6 W5; removal is a separate declared break")]]
    virtual Vec eval_ce(const Vec &x) const = 0;
    /// @brief Inequality residuals at x, size mi().
    [[deprecated(
        "use eval_ci_in_place; deprecated in M6 W5; removal is a separate declared break")]]
    virtual Vec eval_ci(const Vec &x) const = 0;

    // The matrix returns below must be compressed: one contiguous value array
    // in canonical order, with sorted, duplicate-free inner indices -- what
    // makeCompressed() leaves, and what setFromTriplets() produces. A consumer
    // pairing stored value k with the kth entry of a pattern it recorded
    // earlier reads a different element in uncompressed storage. An
    // uncompressed return is refused by name at nlp_require_claimed_pattern
    // (detail/model/nlp_adapter.h).

    /// @brief Exact Lagrangian Hessian at x, upper triangle only (see this
    ///        header's EXACT LAGRANGIAN HESSIAN note).
    [[deprecated(
        "use eval_hess_in_place; deprecated in M6 W5; removal is a separate declared break")]]
    virtual SpMatRM eval_hess(const Vec &x, double obj_scale, const Vec &lambda_e,
                              const Vec &lambda_i) const = 0;

    /// @brief Equality Jacobian at x, me() by n().
    [[deprecated(
        "use eval_jac_e_in_place; deprecated in M6 W5; removal is a separate declared break")]]
    virtual Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &x) const = 0;
    /// @brief Inequality Jacobian at x, mi() by n().
    [[deprecated(
        "use eval_jac_i_in_place; deprecated in M6 W5; removal is a separate declared break")]]
    virtual Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &x) const = 0;

    // The in-place forms of the six evaluations above, under the same opt-in
    // contract eval_values carries: each has a default implementation that
    // calls the by-value counterpart and assigns into the caller's storage,
    // so no model has to write one and no existing model changes. An override
    // exists only to be cheaper than that baseline, never to return a
    // different number; it must leave the caller's destination holding exactly
    // what the by-value counterpart would have returned -- for the two matrix
    // forms, COMPRESSED per the note above. Callers own the destination and
    // may reuse it across calls.

    // THE DEFAULTS BELOW CALL THE DEPRECATED BY-VALUE FORMS BY DESIGN: the
    // mutual-default contract above is what lets an existing model keep
    // working unmodified, so the delegation is the feature, not a leftover.
    HVEN_SUPPRESS_DEPRECATED_BEGIN

    /// @brief eval_grad into caller-owned storage.
    /// @param x The iterate.
    /// @param out Receives the gradient, size n().
    /// An override returns exactly what the by-value counterpart returns; the
    /// default delegates to it.
    virtual void eval_grad_in_place(const Vec &x, Vec &out) const { out = this->eval_grad(x); }

    /// @brief eval_ce into caller-owned storage.
    /// @param x The iterate.
    /// @param out Receives the equality residuals, size me().
    /// An override returns exactly what the by-value counterpart returns; the
    /// default delegates to it.
    virtual void eval_ce_in_place(const Vec &x, Vec &out) const { out = this->eval_ce(x); }

    /// @brief eval_ci into caller-owned storage.
    /// @param x The iterate.
    /// @param out Receives the inequality residuals, size mi().
    /// An override returns exactly what the by-value counterpart returns; the
    /// default delegates to it.
    virtual void eval_ci_in_place(const Vec &x, Vec &out) const { out = this->eval_ci(x); }

    /// @brief eval_jac_e into caller-owned storage.
    /// @param x The iterate.
    /// @param out Receives the equality Jacobian, me() by n().
    /// An override returns exactly what the by-value counterpart returns; the
    /// default delegates to it.
    virtual void eval_jac_e_in_place(const Vec &x, SpMatRM &out) const {
        out = this->eval_jac_e(x);
    }

    /// @brief eval_jac_i into caller-owned storage.
    /// @param x The iterate.
    /// @param out Receives the inequality Jacobian, mi() by n().
    /// An override returns exactly what the by-value counterpart returns; the
    /// default delegates to it.
    virtual void eval_jac_i_in_place(const Vec &x, SpMatRM &out) const {
        out = this->eval_jac_i(x);
    }

    /// @brief eval_hess into caller-owned storage.
    /// @param x The iterate.
    /// @param obj_scale The objective scale.
    /// @param lambda_e Equality multipliers, size me().
    /// @param lambda_i Inequality multipliers, size mi().
    /// @param out Receives the Lagrangian Hessian, upper triangle, n() by n().
    /// An override returns exactly what the by-value counterpart returns; the
    /// default delegates to it.
    virtual void eval_hess_in_place(const Vec &x, double obj_scale, const Vec &lambda_e,
                                    const Vec &lambda_i, SpMatRM &out) const {
        out = this->eval_hess(x, obj_scale, lambda_e, lambda_i);
    }

    /// @brief Whether eval_hess may be called. False only for a model solved by a
    ///        quasi-Newton SQP, which then never calls it: the bridge lays an empty
    ///        Hessian pattern instead, and a restoration wrapper over the model
    ///        answers the same. Every exact-Hessian path refuses such a model first.
    virtual bool has_hessian() const { return true; }

    HVEN_SUPPRESS_DEPRECATED_END

    /// @brief The sparsity patterns of eval_jac_e, eval_jac_i and eval_hess WITHOUT an
    ///        evaluation, where the model knows them: an engine lays its transcription over
    ///        them before any point has been evaluated, at a point no caller chose.
    /// @param jac_e Receives a compressed me() by n() matrix.
    /// @param jac_i Receives a compressed mi() by n() matrix.
    /// @param hess Receives a compressed n() by n() upper triangle; not read where
    ///             has_hessian() is false.
    /// @return true iff the three were written. The stored coordinates must then be exactly
    ///         those the evaluations store (the binding precondition above); the stored
    ///         values mean nothing. false (the default) for a model that has no declared
    ///         structure: the engine then evaluates once at start_point() for the patterns. A
    ///         wrapper answers for the model it wraps.
    virtual bool declared_patterns(SpMatRM &jac_e, SpMatRM &jac_i, SpMatRM &hess) const {
        static_cast<void>(jac_e);
        static_cast<void>(jac_i);
        static_cast<void>(hess);
        return false;
    }

    /// @brief Variable lower bounds, size n(), as the model declares them.
    ///        Unboundedness on a side is written -inf / +inf, or as any value at
    ///        or beyond the solve's CommonOptions::infinite_bound: the engines
    ///        read a model's box through the absent-bound rule
    ///        (detail/model/absent_bound.h) where their transcription lays it
    ///        (NlpModelAssembly for the SQP, NonLinearProgram for the
    ///        interior-point engine), so at the default threshold a bound of
    ///        +/-1e20 is absent. The model-taking free helpers of
    ///        sqp_solver_impl.h (evaluate_kkt, build_subproblem) read this box
    ///        through the same rule, at the threshold they are passed (by
    ///        default CommonOptions{}.infinite_bound).
    virtual const Vec &lower() const = 0;
    /// @brief Variable upper bounds, size n(); same convention as lower().
    virtual const Vec &upper() const = 0;

    /// @brief How many finite declared bound values this model itself read as
    ///        absent (NlpProblemModel, which applies the rule to an Nlp's
    ///        variable and row bounds); 0 for a model that reports its box
    ///        verbatim.
    virtual Index absent_bounds() const { return 0; }

    /// @brief The absent-bound threshold this model itself read its declaration
    ///        under, or nullopt (the default) for a model that reports its box
    ///        verbatim. A model that answers a threshold has applied the rule to
    ///        bounds no engine re-reads -- NlpProblemModel's constraint-row bounds
    ///        decide its row split -- so a Problem wrapping it
    ///        (detail::problem_from_model) refuses by name a solve under any other
    ///        CommonOptions::infinite_bound, as it refuses a pre-laid program or
    ///        bridge.
    virtual std::optional<double> source_infinite_bound() const { return std::nullopt; }

    /// @brief The model's suggested starting point, size n().
    virtual Vec start_point() const = 0;

    /// @brief VALUES ONLY -- f(x), cE(x), cI(x): no gradient, no Jacobians,
    ///        for call sites that judge or hash a point without derivatives.
    ///
    /// THE DEFAULT IMPLEMENTATION IS THE OPT-IN CONTRACT: it calls this same
    /// model's own eval_f/eval_ce/eval_ci (respecting the me()==0/mi()==0
    /// skips) and nothing else, so every existing model keeps working,
    /// unmodified. A model override exists ONLY to go faster than that
    /// baseline -- e.g. by sharing sub-expressions across f/cE/cI, or by a
    /// cheaper closed form entirely -- never to return a DIFFERENT number:
    /// whatever this returns must be identical to calling
    /// eval_f(x)/eval_ce(x)/eval_ci(x) directly under value-preserving
    /// compilation. Where the compiler contracts a product and a sum (allowed
    /// in every HVEN_FP_MODE) or reassociates (SAFER_FAST), agreement is to the
    /// last bits, the same freedom it has within any one evaluation. eval_nlp rests its
    /// f/ce/ci fields on the same invariant. tests/model/support/scale_problems.h's
    /// F7CollocationChain is the one model in this tree that overrides rather
    /// than taking the default.
    virtual void eval_values(const Vec &x, double &f, Vec &cE, Vec &cI) const {
        f = eval_f(x);
        // Same design delegation as the in-place defaults above.
        HVEN_SUPPRESS_DEPRECATED_BEGIN
        cE = me() > 0 ? eval_ce(x) : Vec(0);
        cI = mi() > 0 ? eval_ci(x) : Vec(0);
        HVEN_SUPPRESS_DEPRECATED_END
    }
};

/// @brief A model carrying a PARAMETER VECTOR p alongside its variables x: the
///        same NLP, re-posed at a new p by set_parameters().
///
/// The parameters are MODEL STATE, not an argument threaded through every
/// eval_*: every NlpModel method reports the model AT THE CURRENT p, so a solve
/// sees one fixed p from start to finish. set_parameters is therefore non-const
/// and is the ONLY way p changes; a caller that must not disturb an in-flight
/// solve holds the model by const reference, which makes that statically true.
/// parameters() returns the current p, so a caller can save/restore it around
/// a probe.
///
/// PRECONDITIONS ON EVERY IMPLEMENTER, both binding:
///
///   1. STRUCTURAL PATTERN INVARIANCE IN p AS WELL AS IN x: set_parameters may
///      change the VALUES eval_hess/eval_jac_e/eval_jac_i report and must
///      never change their structure -- nor n()/me()/mi(), which are pattern
///      by another name. This is what lets a warm start taken at p be fed
///      into a solve at p + dp at all: the warm-start structural hash keys the
///      cached K0 factorization on pattern alone (see this header's STRUCTURAL
///      PATTERN INVARIANCE note).
///
///   2. set_parameters(p) with p.size() != parameter_dim() is a caller error
///      and must throw std::invalid_argument -- never a silent resize, never a
///      diagnostic that is not also the thrown message.
class ParametricNlpModel : public NlpModel {
  public:
    /// @brief Dimension of the parameter vector.
    virtual Index parameter_dim() const = 0;
    /// @brief Re-poses the NLP at @p p.
    /// @throws std::invalid_argument if p.size() != parameter_dim().
    virtual void set_parameters(const Vec &p) = 0;
    /// @brief The current parameter vector, size parameter_dim().
    virtual Vec parameters() const = 0;
};

} // namespace hven::detail
