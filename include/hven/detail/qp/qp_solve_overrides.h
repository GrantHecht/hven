// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// QpSolveOverrides: the per-solve driver-to-QP plumbing (moved out of the public qp/qp_types.h at
// the M8 API round: no public entry point accepts it; only the engines and their drivers use it).

#include <limits>

#include <hven/core/types.h>

namespace hven::detail {

/// @brief Per-solve overrides for the three QpOptions fields a driver needs to
/// vary call-to-call on ONE QpEngine instance: the trust-region radius
/// (shrink-retry loops) and the primal/dual regularization (adaptive
/// regularization). Passed to QpEngine::solve()'s override-taking overloads;
/// the plain overloads forward a default-constructed QpSolveOverrides, which
/// resolves to every field's opts_ value — byte-identical to solving with no
/// override support at all.
///
/// SENTINEL CONVENTION: a field at its default means "no override — use the
/// owning QpEngine's opts_ value". trust_region_radius's sentinel is +inf;
/// primal_regularization/dual_regularization's sentinel is any negative value.
/// Consequence: a caller needing the radius genuinely disabled on an engine
/// whose opts_ carries a finite radius must construct those opts_ with
/// trust_region_radius = +inf —
/// there is no way to request "+inf, overriding finite opts_" through the
/// override, the same single-sentinel tradeoff QpOptions::trust_region_radius itself
/// makes.
///
/// REUSE-KEY CONSEQUENCE (see walk_engine.h's HOT-START REUSE note): the
/// EFFECTIVE (primal_regularization, dual_regularization) pair enters K0's values
/// (assemble_kkt_core bakes both onto the regularized diagonal), so it joins the hot-start reuse
/// key — a warm re-solve whose effective pair differs forces a K0 rebuild. The
/// effective trust_region_radius does NOT join that key: it only tightens bounds into
/// lo_eff/up_eff, and bounds never enter K0.
///
/// Validated at solve start (QpEngine::solve throws std::invalid_argument
/// otherwise, before anything else runs): trust_region_radius must be the +inf sentinel
/// or >= 0 — never a negative non-sentinel Delta, never NaN. A negative Delta
/// would silently cross lo_eff/up_eff behind a Release-compiled-out assert,
/// and this is checked explicitly because the radius is per-solve DRIVER INPUT.
/// primal_regularization/dual_regularization keep the negative-means-sentinel convention; NaN is
/// rejected for both, and the walk and the SSN engine also refuse a RESOLVED value (this field
/// when >= 0, else the stored QpOptions field) that is +inf. The interior-point tier validates
/// the two regularization fields for NaN and does not read them.
struct QpSolveOverrides {
    double trust_region_radius =
        std::numeric_limits<double>::infinity(); ///< +inf = use opts_.trust_region_radius.
    double primal_regularization = -1.0;         ///< <0 = use opts_.primal_regularization.
    double dual_regularization = -1.0;           ///< <0 = use opts_.dual_regularization.
    /// THE ROW-ACCURACY CAP (row-accuracy; walk_engine.h, THE ROW-ACCURACY CAP): a ceiling on
    /// the l1 residual of the mandatory rows at the walk's terminal point -- the equality rows
    /// (the leading `row_accuracy_eq_rows` of them) plus the working inequality rows' positive
    /// parts -- in the QP's own units. A terminal point past it opens the walk's unregularized
    /// terminal polish. The SQP driver sets it to kappa * h_k on its main-iteration solves (the
    /// inexact-SQP condition ||c + J p||_1 <= kappa ||c||_1). +inf (the default) is no cap; must be
    /// >= 0 or +inf, never NaN. Read only under qp.converged_refinement; inert otherwise.
    double row_accuracy_cap = std::numeric_limits<double>::infinity();
    /// How many LEADING equality rows the row-accuracy cap reads; -1 (the default) reads every
    /// equality row. A caller that appends rows of its own after the model's (the quasi-Newton
    /// mixed lift) names the model's count here so the cap reads the linearized constraints and
    /// not the appended model rows. Must be -1 or 0..me. Unread while row_accuracy_cap is +inf.
    Index row_accuracy_eq_rows = -1;
};

} // namespace hven::detail
