// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// The fixed-variable vocabulary's internals: the bound-relaxation limits the
// interior-point options validation reads, and the treatments' snake-case names
// for diagnostics. The enum itself is public (ipm/ipm_options.h).

#include <hven/ipm/ipm_enums.h>

namespace hven::detail {

/// Snake-case name for a treatment, for diagnostics and error messages.
inline const char *fixed_variable_treatment_name(IpmFixedVariableTreatment treatment) {
    switch (treatment) {
    case IpmFixedVariableTreatment::kMakeParameter:
        return "make_parameter";
    case IpmFixedVariableTreatment::kMakeConstraint:
        return "make_constraint";
    case IpmFixedVariableTreatment::kRelaxBounds:
        return "relax_bounds";
    }
    return "unknown";
}

/// Default widening of every finite, non-fixing variable bound: b moves outward
/// by this factor times max(1, |b|), at most the cap configure_variable_treatment is given. Ipopt's
/// bound_relax_factor default. Equal to `IpmOptions{}.bound_relax_factor` (pinned in
/// src/ipm/ipm_options.cpp).
inline constexpr double kDefaultBoundRelaxFactor = 1.0e-8;

/// The most any bound is moved, whatever the factor: Ipopt caps the same move at its
/// constr_viol_tol, 1e-4 by default (OrigIpoptNLP::relax_bounds). hven's solver lowers it to its
/// own feasibility tolerance, so that a point inside the moved bounds is within that tolerance of
/// the declared ones.
inline constexpr double kMaxBoundShift = 1.0e-4;

/// Largest widening the options accept. The relaxed box is the one every barrier
/// term divides by; the move is capped (kMaxBoundShift), so a factor above the cap
/// has no further effect.
inline constexpr double kMaxBoundRelaxFactor = 1.0e-2;

} // namespace hven::detail
