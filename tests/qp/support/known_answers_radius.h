// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// known_answers_radius.h -- what is known of a problem of known_answers.h when it is solved with a
// finite trust radius, and how an end is judged by that.
//
// The radius cuts the box, exactly as the kernel cuts it, and makes it bounded. So:
//
//   - A bounded problem whose known point lies in the cut box keeps its answer: the point is still
//     feasible, and the proven bound of the best value holds on every part of the feasible set. The
//     certificate is read once more, against the cut box.
//   - An infeasible problem stays infeasible, with the same multipliers.
//   - Everything else has no known answer. Nothing with a finite radius is unbounded. If the known
//     point lies in the cut box, a minimizer exists, because the feasible set is closed, bounded
//     and not empty; otherwise even that is not known.
//
// Without a known answer an "optimal" end is left to the exact check of its point and multipliers
// (exact_terminal.h), and an "infeasible" one to its own multipliers, which are read here.

#include <cstddef>
#include <stdexcept>
#include <string>
#include <vector>

#include <hven/detail/qp/kernel/feasibility_kernel.h>

#include "qp/support/exact_terminal.h"
#include "qp/support/known_answers.h"

namespace hven::known_answers {

struct WithinRadius {
    Problem problem;           ///< with the cut box; the certificate is that of the whole problem
    Known known;               ///< if `answered`
    bool answered = false;     ///< the known answer is that of the problem with the radius
    bool point_inside = false; ///< the known point, if there is one, lies in the cut box
};

/// The problem p, whose stored form is `input` with a finite trust radius.
/// @throws std::invalid_argument if the radius is not finite or a pair of bounds crosses
/// @throws std::logic_error if the certificate does not prove the answer with the cut box
inline WithinRadius within_radius(const Problem &p, const detail::kernel::KernelInput &input) {
    if (!is_finite(input.trust_radius)) {
        throw std::invalid_argument("known answers: the trust radius is not finite");
    }
    WithinRadius out;
    out.problem = p;
    for (std::size_t j = 0; j < p.n(); ++j) {
        if (p.box[j].lower > p.box[j].upper) {
            throw std::invalid_argument("known answers: bounds that cross");
        }
        const kernel_test::exact_terminal::Held b =
            kernel_test::exact_terminal::held_box(input, j, {});
        out.problem.box[j] = {b.lower, b.upper};
    }
    out.point_inside = p.truth != Truth::kInfeasible && in_box(out.problem, p.point);
    out.answered =
        p.truth == Truth::kInfeasible || (p.truth == Truth::kBounded && out.point_inside);
    if (out.answered) {
        out.known = check_certificate(out.problem);
        if (!out.known.defect.empty()) {
            throw std::logic_error("known answers: with a radius " + out.known.defect);
        }
    }
    return out;
}

/// Judges an end by its point x, its claim and, if it says "infeasible", its multipliers y of the
/// rows. With a known answer this is judge(). Without one:
///   kRight              "optimal", NOT CHECKED HERE and for the exact check alone to decide; or
///                       "infeasible", and y proves it for the cut box, in exact arithmetic
///   kOptimalLocally     "optimal", and the objective is not convex: x can be a local minimizer
///   kUnboundedWithout   "unbounded": impossible with a radius
///   kInfeasibleWithout  "infeasible", and the known point is feasible or y proves nothing
///   kOutsideBox, kReportIsWrong and kNoAnswer as in judge()
inline Verdict judge(const WithinRadius &w, Claim claim, const Values &x, const Values &y,
                     const Tolerances &tolerance = {},
                     SecondOrderReport report = SecondOrderReport::kNone) {
    if (w.answered) {
        return judge(w.problem, w.known, claim, x, tolerance, report);
    }
    Verdict out;
    if (!in_box(w.problem, x)) {
        out.what = Judgement::kOutsideBox;
        return out;
    }
    const bool convex =
        w.problem.family != Family::kIndefinite && !detail_check::shown_indefinite(w.problem);
    switch (claim) {
    case Claim::kNone:
        break;
    case Claim::kOptimal:
        out.what = convex ? Judgement::kRight : Judgement::kOptimalLocally;
        break;
    case Claim::kUnbounded:
        out.what = Judgement::kUnboundedWithout;
        return out;
    case Claim::kInfeasible: {
        Problem proof = w.problem;
        proof.y = y;
        out.what = !w.point_inside && detail_check::infeasible(proof).empty()
                       ? Judgement::kRight
                       : Judgement::kInfeasibleWithout;
        break;
    }
    }
    if (out.what != Judgement::kInfeasibleWithout &&
        detail_check::report_is_wrong(w.problem, claim, x, report)) {
        out.what = Judgement::kReportIsWrong;
    }
    return out;
}

} // namespace hven::known_answers
