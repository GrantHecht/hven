// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <cstdint>
#include <span>
#include <tuple>
#include <vector>

#include <hven/detail/qp/kernel/descent_certificate.h>
#include <hven/detail/qp/kernel/multiplier_bound.h>
#include <hven/detail/qp/kernel/reduced_factor.h>
#include <hven/detail/qp/kernel/reduced_hessian_run.h>

/// @file
/// @brief The directions of the QP kernel's optimality phase: the Newton direction on the labels of
/// the reduced factor, and that of ONE more label, the carried one, made conjugate to them.
///
/// A direction is by label (n + m): the entry of a slack is the rate of its row. It has entries at
/// the basic labels, at those of the factor and at the carried one, and 0 at every other. So an
/// exchange that is made afterwards does not touch it. With R = the labels of the factor, Z_R their
/// null-space columns, M = Z_R'H Z_R = the matrix that the factor stands for, without units:
///   Newton:     d = Z_R u,  M u = -(the multipliers of R);
///   released q: p = `entry` at q, B p_B = -entry a_q;  d = p + Z_R w,  M w = -Z_R'H p;
///   new side:   d' = d - (d_l / r_l) r,  r = Z_R M^-1 (Z_R)_l,  l the label that stops the step.
/// The basic part comes from one solve with the whole right side, but for d', which is formed entry
/// by entry: the rounding of (d_l / r_l) r stays in its basic part, so that its working rows can
/// have rates where they should have none. They are small beside that term, but need not be small
/// beside d'; direction_past_side() says when that is so.
///
/// NOTHING IS PROVED HERE, and nothing that is proved rests on these: a direction can be wrong by
/// any amount. The slope and the curvature that read_line() encloses are those of the direction as
/// it is stored, and whether a point keeps the rows is tested at resets and at the end.

namespace hven::detail::kernel {

enum class DirectionReason : std::uint8_t {
    kNone,         ///< there is a direction
    kNoFactor,     ///< R is not empty and its factor does not stand. The caller then forms the
                   ///< reduced Hessian anew first (run_reduced_hessian(), ReducedFactor::make())
                   ///< and asks again; if no factor comes of it there is no such direction
    kSolveFailed,  ///< BasisSolver::Answer::kFailed
    kBasisChanged, ///< a solve has changed the basic labels: nothing here belongs to them any more
    kNotFinite,    ///< an entry of the direction, or of a right side: that is not given to the
                   ///< solver
    kVanishes,     ///< new side: r_l is not beyond the noise of r (rate_beyond_noise)
};
[[nodiscard]] const char *to_string(DirectionReason reason);

/// Storage for the vectors that a direction is formed in, kept from call to call. What it holds is
/// written anew in each call before it is read.
struct DirectionWork {
    std::vector<double> next; // by label
    std::vector<double> rhs;  // by row
    std::vector<double> error;
    std::vector<double> product; // by label
    std::vector<double> price;   // by row
    std::vector<double> reduced; // by label of the factor
    [[nodiscard]] auto all() { return std::tie(next, rhs, error, product, price, reduced); }
};

/// Of one moment: the solver's basis, and the factor for that basis and its own labels. Before each
/// call the caller has taken over what earlier solves have done to the basis (LayerSolver::
/// outcome()): a repair before a call is not noticed here. With an empty factor there is no Newton
/// direction and none past a new side, and the caller does not ask for them.
struct DirectionSystem {
    cert::SparseColumns a;
    cert::SymCsrView h;
    const cert::ReducedFactor &factor;
    BasisSolver &solver;           ///< not used if there is no row
    DirectionWork *work = nullptr; ///< of its own in each call if there is none
};

/// The next four write `d` only if they return kNone; otherwise it is what it was. All throw
/// std::invalid_argument for sizes that do not fit and labels that do not belong where they stand.

/// `multiplier` by label, g_s - a_s'pi; read at the labels of the factor, which must not be empty.
/// One solve.
[[nodiscard]] DirectionReason
newton_direction(const DirectionSystem &s, std::span<const double> multiplier, std::span<double> d);
/// p for the superbasic label q, which is not in the factor; `entry` is not 0. One solve. The
/// factor is not read.
[[nodiscard]] DirectionReason released_direction(const DirectionSystem &s, Index q, double entry,
                                                 std::span<double> d);
/// In: a direction p of q. Out: the conjugate d, with the same double at q. Two solves and one
/// product with H; none if R is empty, d is p then.
[[nodiscard]] DirectionReason make_conjugate(const DirectionSystem &s, Index q,
                                             std::span<double> d);
/// Before the exchange, and before `l` leaves the factor. In: the conjugate d of q. Out: d',
/// conjugate to the directions of R that leave l where it is, 0 at l and with the same double at
/// q. One solve. R is not empty, and l is not q.
/// `l` is basic, then `row` is the solution of B'z = e at its position, by row, which the choice of
/// the entering column has formed; or it is in the factor, then `row` is empty.
/// `row`, d, the factor and the basis of the solver must be of the same factorization of the same
/// basic labels. If a repair came after any of them, this must not be called: the labels are
/// others, d and `row` are void, and nothing here can notice it as long as l is still basic.
/// `cancelled`, if it is given: whether the largest entry of (d_l / r_l) r is more than 2^20 times
/// that of d'. For the caller's counters; d' is given all the same. Written with d.
[[nodiscard]] DirectionReason direction_past_side(const DirectionSystem &s, Index q, Index l,
                                                  std::span<const double> row, std::span<double> d,
                                                  bool *cancelled = nullptr);

/// One correction of a direction d that is to be read to more digits than a solve gives
/// (ray_certificate.h): from the residuals `rho` by row and `omega` by label of ray_residuals(),
/// `omega` read at the basic labels and at those of the factor, the correction `e` of d by label
/// and `dy` of its multipliers by row. The system is solved as it is written there: two solves with
/// B, two with B' and two products with H. If R is empty it is one solve, `omega` is not read and
/// dy is 0. `e` is 0 at every label that is neither basic nor in the factor. Both are written only
/// if kNone is returned.
[[nodiscard]] DirectionReason ray_correction(const DirectionSystem &s, std::span<const double> rho,
                                             std::span<const double> omega, std::span<double> e,
                                             std::span<double> dy);

/// Slope g'd and curvature d'Hd of the objective along the structurals of d, as plain sums. The
/// step is chosen with them. A curvature below the rounding of its own sum, which is bounded by the
/// sizes of the terms, plus what the rounding in d can add, is 0. The second part is an estimate,
/// (k 2^-53 max |d_j|)^2 times the sum of |h_jk| over the j and k with d_j and d_k not 0, where k
/// is the longest row of H used plus the number of variables that move. The error of d grows with
/// the condition of the basis, which is not known here, so a curvature that rounding alone has made
/// can still be given. And a real one below the threshold is 0 too. An entry of H counts only where
/// d moves both of its variables, but then however little it moves them: one that is about 1e31
/// times as large as the curvature hides it for k = 3 and max |d_j| = 1, one 2e25 times as large
/// for k = 2000. The slope can be off by its rounding, in its sign too, and each can be not finite.
struct LineRates {
    double slope = 0.0;
    double curvature = 0.0;
};
/// `gradient` by structural, that at the present x.
/// @throws std::invalid_argument if sizes do not fit.
[[nodiscard]] LineRates line_rates(cert::SymCsrView h, std::span<const double> gradient,
                                   std::span<const double> d);
/// How far along d the minimizer of the line is, for a slope that is not above 0; +inf if there is
/// none: the curvature is not above 0, or the quotient is not finite.
[[nodiscard]] double way_to_minimizer(const LineRates &line);

/// Slope and curvature of the objective along the structurals of d, with H d and its error, turned
/// so that gamma_hat <= 0. To be read again whenever x has moved. Where gamma_hat = 0 both ways are
/// downhill or none is, and the caller chooses.
struct DirectionLine {
    cert::LineModel model{}; ///< not valid: a value is not finite
    bool turned = false;     ///< every entry of d has changed its sign, that at q too
    std::vector<double> product;
    std::vector<double> product_error;
};
void read_line(cert::SymCsrView h, std::span<const double> gradient,
               std::span<const double> gradient_error, std::span<double> d, DirectionLine &line);

} // namespace hven::detail::kernel
