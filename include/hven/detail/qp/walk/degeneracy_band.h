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

#include <cstddef>
#include <vector>

#include <hven/core/solver_counters.h>
#include <hven/core/types.h>
#include <hven/detail/qp/qp_problem.h>

namespace hven::detail {

/// R1d: a Hessian-diagonal entry with |h_ii| <= kBandTauD * max|H_ij| is rounding noise next to
/// the Hessian's own scale and orders as exactly zero.
constexpr double kBandTauD = 1e-20;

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

} // namespace hven::detail
