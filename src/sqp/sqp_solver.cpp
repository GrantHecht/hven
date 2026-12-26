// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// sqp_solver.cpp — SqpSolver's major loop, and everything the loop
// orchestrates.
//
// This TU holds the DEFINITIONS of every SqpSolver member function except the
// two constructors, AND of the free functions sqp/sqp_solver.h declares
// alongside the class -- the evaluation, measurement, subproblem-construction
// and counter-folding helpers. The class, its data members, all of that
// documentation and the constructors stay in the header. The members the
// trust-region UPDATE logic consumes -- map_status, shrink_hits_floor,
// shrunk_radius, restoration_restart_radius, ssn_engine() -- are defined here
// too, so the inliner sees across those sites exactly the input it saw when
// solve_impl lived in the header; the free functions are here for the same
// reason, since solve_impl and its neighbours in this TU are the only
// in-library callers any of them have. FP
// arithmetic crosses this TU boundary under ONE uniform flag regime on both
// sides; every asserted counter must be bit-identical across the boundary, so
// a counter delta here is a FAILED CARVE, to be reverted or redrawn, never a
// re-derivation.

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <exception>
#include <limits>
#include <optional>
#include <stdexcept>

#include <Eigen/SparseCore>
#include <fmt/format.h>

#include <hven/core/errors.h>
#include <hven/detail/linear/analysis_tally.h>
#include <hven/detail/model/feasible_point.h>
#include <hven/detail/sqp/sqp_solver_impl.h>

// THE ONE TRANSLATION UNIT THAT COMPLETES THE SINK TYPES.
// `sqp_solver.h` forward-declares `ConsoleTraceSink` and
// `FanOutTraceSink` and holds them through `unique_ptr`s; this file builds
// them, resets them and defines `~SqpSolver`, so it is the file that needs them
// complete.
#include <hven/detail/core/finite_screen.h>
#include <hven/detail/kkt/kkt_factor.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/solver/callback_rows.h>
#include <hven/detail/solver/return_best.h>
#include <hven/detail/sqp/asked_subproblems.h>
#include <hven/detail/sqp/column_scaling.h>
#include <hven/detail/sqp/curvature_excess.h>
#include <hven/detail/sqp/equality_basis.h>
#include <hven/detail/sqp/equality_basis_testing.h>
#include <hven/detail/sqp/globalization/second_order_certificate.h>
#include <hven/detail/sqp/inner_boundary.h>
#include <hven/detail/sqp/kernel_qp_adapter.h>
#include <hven/detail/sqp/ladder_testing.h>
#include <hven/detail/sqp/qp_inexact_acceptance.h>
#include <hven/detail/sqp/qp_row_limit.h>
#include <hven/detail/warmstart/crossover.h>
#include <hven/detail/warmstart/sqp_warm_access.h>
#include <hven/detail/warmstart/sqp_warm_state.h>
#include <hven/detail/warmstart/warm_start_access.h>
#include <hven/linear/symmetric_factor.h>
#include <hven/trace/console_trace_sink.h>

using namespace hven::detail;

// THE ANSWER GUARD'S SOURCE SEAM (v0.2.1; detail/sqp/ladder_testing.h, docs/testing.md): each
// kernel call site names its route before the call, and the injector may break the answer between
// the kernel's return and the source guard. Nothing in a production build.
#ifdef HVEN_TESTING
#define HVEN_SQP_SEAM_ROUTE(r)                                                                     \
    (::hven::detail::testing::SqpLadderSeam::current_route =                                       \
         ::hven::detail::testing::SqpLadderSeam::Route::r)
#define HVEN_SQP_SEAM_SOURCE(answer)                                                               \
    ((void)::hven::detail::testing::SqpLadderSeam::corrupt_at_source(answer, false, -1))
#else
#define HVEN_SQP_SEAM_ROUTE(r) ((void)0)
#define HVEN_SQP_SEAM_SOURCE(answer) ((void)0)
#endif

namespace hven {

namespace {

// THE COLUMN FACTORS A CALLER-UNIT READING USES: the installed ones, or unit factors (held in
// @p storage) when only the row/objective layer is scaled.
const Vec &column_factors_or_ones(const Vec *installed, Index n, Vec &storage) {
    if (installed != nullptr) {
        return *installed;
    }
    storage = Vec::Ones(n);
    return storage;
}

// A face refinement's outcome as it enters the driver: THE ANSWER GUARD AT THE SOURCE
// (qp_inexact_acceptance.h), after the seam's injector.
QpStatus admitted_face(const QpProblem &qp, QpStatus outcome, QpSolution &out) {
    if (outcome == QpStatus::kOptimal || outcome == QpStatus::kInexact) { // out.status == outcome
        HVEN_SQP_SEAM_SOURCE(out);
    }
    return admit_face_answer(qp, outcome, out);
}

// A shared_ptr that OWNS NOTHING, aimed at a model the CALLER owns.
//
// shared_ptr's aliasing constructor over an EMPTY owner: the stored pointer is
// `&model`, there is no control block, and destruction does nothing at all.
// That is exactly the shape a bridge built for the duration of one solve()
// call needs. This class's model-taking overloads have always taken a
// `const NlpModel &` whose lifetime is the caller's business and which
// outlives the call by their own precondition; wrapping it in an OWNING handle
// would be a claim on that lifetime none of them is entitled to make, and
// copying the model is not on the table (NlpModel is an interface).
//
// The bridge's own null check reads the STORED pointer, not the owner, so a
// borrowed handle is a legal argument -- and `&model` is never null.
std::shared_ptr<const NlpModel> borrow_model(const NlpModel &model) {
    return std::shared_ptr<const NlpModel>(std::shared_ptr<const void>(), &model);
}

// One block of a laid bridge's structure as a matrix over the block's own rows: the pattern the
// model's evaluations return. The values mean nothing.
SpMatRM laid_pattern(const NlpModelAssembly &bridge, ClaimBlock block, Index row_offset,
                     Index rows) {
    std::vector<Eigen::Triplet<double>> t;
    t.reserve(static_cast<std::size_t>(block.count));
    for (int k = block.start; k < block.start + block.count; ++k) {
        t.emplace_back(bridge.kkt_claim_rows()(k) - row_offset, bridge.kkt_claim_cols()(k), 1.0);
    }
    SpMatRM m(rows, bridge.model().n());
    m.setFromTriplets(t.begin(), t.end());
    m.makeCompressed();
    return m;
}

// THE BOX IS THE MODEL'S OTHER SIZED RETURN, and it is checked ONCE, here,
// rather than at each of the several sites that index it. lower()/upper() are
// read coordinate-wise by evaluate_kkt's activity test and by the subproblem's
// l - x .. u - x window, both of which loop i = 0..n-1 with no size of their
// own to compare against; a model returning a short box therefore reads out of
// bounds in Release, where Eigen's own assert is compiled out. Two O(1)
// comparisons per solve, against the model's own n().
//
// AT THE MODEL BOUNDARY: the loop itself measures against the SEAM, whose box
// is materialized from the bridge's declaration and is n-sized by
// construction, so there is no model return left there to disagree with
// anything. What is being validated is what the MODEL returned, so it is
// validated where a model is handed in -- and BEFORE the bridge is built, so
// that this diagnostic (which names both blocks, both sizes and the driver
// entry the caller actually called) is the one that fires rather than the
// bridge's own single-block message.
void require_declared_box(const NlpModel &model) {
    const Index n = model.n();
    if (model.lower().size() != n || model.upper().size() != n) {
        throw std::invalid_argument(
            fmt::format("SqpSolver::solve: model.lower()/model.upper() are sized ({}, {}), "
                        "expected ({}, {}) (= model.n())",
                        model.lower().size(), model.upper().size(), n, n));
    }
}

// A VARIABLE FIXED AT AN INFINITY (lower == upper == +inf, or both -inf) describes no point. The
// model layer lets the pair through on purpose (it is neither inverted nor empty; see
// AssemblyDeclaration::validate), and the interior-point path refuses it when it configures its
// variable treatment. The SQP path refuses it at solve entry on the same terms: shifted by the
// iterate it would become a QP bound no QP engine accepts. The first such variable, or -1.
Index variable_fixed_at_infinity(const Vec &lower, const Vec &upper) {
    const Index n = std::min(lower.size(), upper.size());
    for (Index i = 0; i < n; ++i) {
        if (lower(i) == upper(i) && !std::isfinite(lower(i))) {
            return i;
        }
    }
    return -1;
}

// True when no bound of the bridge's box (read through its absent-bound threshold, as
// ColumnScaledModel reads it) and no entry of `x0` leaves the double range on the wrong side when
// divided by its column factor `d` (column_scaling.h, OVERFLOW). A negative lower or a positive
// upper bound that overflows becomes the infinity of its own side, which is exactly a dropped
// bound, so it is not a veto; a positive lower or a negative upper bound that overflows would
// describe no point. A warm-start point is not checked: one that overflows is non-finite after
// the division and the ingest gate then starts the solve from `x0` rather than throwing.
bool column_factors_representable(const NlpModelAssembly &bridge, const Vec &x0, const Vec &d) {
    const Vec &lower = bridge.model().lower();
    const Vec &upper = bridge.model().upper();
    const double threshold = bridge.infinite_bound();
    for (Index j = 0; j < d.size(); ++j) {
        const double lo = detail::normalize_bound(lower(j), threshold);
        const double up = detail::normalize_bound(upper(j), threshold);
        if ((std::isfinite(lo) && lo > 0.0 && !std::isfinite(lo / d(j))) ||
            (std::isfinite(up) && up < 0.0 && !std::isfinite(up / d(j))) ||
            !std::isfinite(x0(j) / d(j))) {
            return false;
        }
    }
    return true;
}

// --- WARM-START CURRENCY: THE STAGING-TIME CHECKS ---
// THE HAND-OVER CHECKS: the three questions a PAYLOAD can be asked BEFORE a
// problem exists to ask them against, run in the public entry's own frame
// (they once ran at a staging call, which is the same place in the caller's
// story). The block lengths and the stamp need a problem, so they
// are asked at solve entry, in consume_payload.

// The only structural question answerable without a problem: `primal_` and
// `bound_lmults_` are two readings of ONE space, the declared variables, so
// they are EITHER BOTH EMPTY OR ONE LENGTH. The row blocks have no such
// partner -- me and mi are independent of each other and of n -- so they wait
// for a problem.
//
// THE EMPTY CASE IS THE MULTIPLIERS-ONLY SEED: a payload that
// carries prices and no point, whose start is the call's own `x0`. It is
// admitted by the same equality the one-length rule is stated as (0 == 0), so
// this predicate did not have to widen to accept it -- what the multipliers-only seed adds is the
// NAME for that case and the guarantee that everything downstream honours it.
//
// AND THE HALF-EMPTY CASE IS STILL REFUSED, which is the point: an empty
// `primal_` beside a non-empty `bound_lmults_` claims bound prices at a point
// the payload does not name, and this is the one place that can be said before
// a problem exists to say it against.
void require_consistent_core(const WarmStart &data) {
    if (detail::WarmStartAccess::primal(data).size() !=
        detail::WarmStartAccess::bound(data).size()) {
        throw std::invalid_argument(fmt::format(
            "SqpSolver::solve: warm-start block primal_ holds {0} entries but "
            "bound_lmults_ holds {1}; both are stated over the DECLARED variables and must be "
            "EITHER BOTH EMPTY (the multipliers-only seed, whose start is this call's own x0) OR "
            "ONE LENGTH -- one bound price per variable",
            detail::WarmStartAccess::primal(data).size(),
            detail::WarmStartAccess::bound(data).size()));
    }
}

// FINITENESS, on every core block. A payload names the point and the
// prices this solve starts from; a NaN in any of them is not a start state,
// and the ingest gate would silently degrade it to a cold solve rather than say
// so. Refused here, where the caller is still standing.
void require_finite_core(const WarmStart &data) {
    const auto check = [](const char *block, const Vec &v) {
        if (!v.allFinite()) {
            throw std::invalid_argument(
                fmt::format("SqpSolver::solve: warm-start block {0} holds a non-finite "
                            "value; a warm start must name a point and multipliers the next solve "
                            "can start from",
                            block));
        }
    };
    check("primal_", detail::WarmStartAccess::primal(data));
    check("eq_lmults_", detail::WarmStartAccess::eq(data));
    check("iq_lmults_", detail::WarmStartAccess::iq(data));
    check("bound_lmults_", detail::WarmStartAccess::bound(data));
}

// THE KNOWN EXTENSION, if the value carries it. An unreadable payload is
// refused here for the same reason the finiteness above is. A value with no
// polish extension, or one carrying only tags this engine does not know,
// passes through untouched -- a capability downgrade, not an error.
//
// THE WIDTHS ARE CHECKED AGAINST THE CORE, not against a problem: the extension
// and the core describe one declared structure, so a disagreement BETWEEN them
// is internal to the value. Whether that structure is the one the next solve
// lays is the STAMP's question. to_sqp_warm_start re-checks both from its own
// side; this pass exists so the refusal names the staging call.
void validate_staged_polish(const WarmStart &data) {
    const WarmExtension *extension = nullptr;
    try {
        extension = find_ipm_polish(data);
    } catch (const std::invalid_argument &error) {
        // The inner message already names the tag and what it refused; the
        // entry the caller stood at is the only thing this wrapper adds.
        throw std::invalid_argument(
            fmt::format("SqpSolver::solve: the warm-start payload's extension list "
                        "could not be read -- {0}",
                        error.what()));
    }
    if (extension == nullptr) {
        return;
    }

    IpmPolishData polish;
    try {
        polish = deserialize_ipm_polish(extension->payload);
    } catch (const std::invalid_argument &error) {
        throw std::invalid_argument(
            fmt::format("SqpSolver::solve: the warm-start payload carries a \"{0}\" "
                        "extension whose payload could not be read -- {1}",
                        kIpmPolishTag, error.what()));
    }

    const auto check_size = [](const char *block, Index held, Index core) {
        if (held != core) {
            throw std::invalid_argument(fmt::format(
                "SqpSolver::solve: the warm-start payload's \"{0}\" extension holds {1} "
                "entries in {2} but the core block beside it holds {3} -- the extension is stated "
                "over the same DECLARED problem, at exactly its dimensions",
                kIpmPolishTag, held, block, core));
        }
    };
    // THE NAMED BYPASS FOR THE MULTIPLIERS-ONLY SEED. An empty
    // `primal_` is the seed form: the payload names prices and no point. The
    // two bound-dual blocks are stated over the DECLARED VARIABLES, so on a
    // seed there is no core block of that width to compare them against -- the
    // check below would refuse every real extension for the core's own
    // emptiness, which is not a defect in either. The extension is instead
    // IGNORED at ingest and COUNTED (`SqpCounters::polish_ignored`), because
    // its bound duals and inequality values are stated at the EXPORTER's point
    // and this solve stands at `x0`. Everything else about the payload is
    // still checked here: it is decoded, its values must be finite, and its two
    // price blocks must be non-negative -- a corrupt extension stays loud even
    // when it is about to be dropped.
    if (detail::WarmStartAccess::primal(data).size() != 0) {
        check_size("the lower-bound multiplier block", polish.z_lower.size(),
                   detail::WarmStartAccess::primal(data).size());
        check_size("the upper-bound multiplier block", polish.z_upper.size(),
                   detail::WarmStartAccess::primal(data).size());
    }
    check_size("the inequality-value block", polish.iq_values.size(),
               detail::WarmStartAccess::iq(data).size());

    const auto check_finite = [](const char *block, const Vec &v) {
        if (!v.allFinite()) {
            throw std::invalid_argument(fmt::format(
                "SqpSolver::solve: the warm-start payload's \"{0}\" extension holds a "
                "non-finite value in {1}; the crossover's activity rule compares these against "
                "each other and would certify nothing at all",
                kIpmPolishTag, block));
        }
    };
    check_finite("the lower-bound multiplier block", polish.z_lower);
    check_finite("the upper-bound multiplier block", polish.z_upper);
    check_finite("the inequality-value block", polish.iq_values);

    // COMPONENT-WISE NON-NEGATIVITY, on the two price blocks only, and in the
    // same terms the IPM's own staging check states them: the extension states
    // both blocks as prices (>= 0 at every coordinate), so a negative entry is
    // a CORRUPT SIGN and is refused here, naming the coordinate. The
    // inequality VALUES are signed by construction (cI(x) <= 0 at a feasible
    // point) and are not checked.
    //
    // WHY IT MATTERS ON THIS SIDE: to_sqp_warm_start hands both blocks to
    // from_interior_point, whose activity rule leaves a wrong-sign price FREE
    // rather than certifying it (detail/warmstart/crossover.h), and whose
    // z = z_lower - z_upper then carries the corruption into an object the
    // kSeeded clamp defends only within kSeededDualClampTol of zero. Refusing
    // at staging keeps the corruption class loud on both engines instead of
    // half-absorbed on each.
    //
    // AFTER the finiteness pass above, deliberately: a NaN is refused by its
    // own message rather than slipping past a comparison that answers false.
    const auto check_nonnegative = [](const char *block, const Vec &v) {
        for (Index i = 0; i < v.size(); i++) {
            if (v[i] < 0.0) {
                throw std::invalid_argument(fmt::format(
                    "SqpSolver::solve: the warm-start payload's \"{0}\" extension holds "
                    "a NEGATIVE value in {1} at index {2} ({3}); both bound-dual blocks are "
                    "prices, stated non-negative at every coordinate -- a negative entry is a "
                    "corrupt value, not a hand-off the crossover can infer activity from",
                    kIpmPolishTag, block, i, v[i]));
            }
        }
    };
    check_nonnegative("the lower-bound multiplier block", polish.z_lower);
    check_nonnegative("the upper-bound multiplier block", polish.z_upper);
}

// THE TERMINAL KKT MEASUREMENT, copied onto the solution from the SqpKkt
// measured at the point being returned. One body rather than two copies
// because there are two assembly sites -- finish() and the non-finite-iterate
// exit, which does not route through it -- and a field added to one and missed
// on the other would report a default as a measurement. Deliberately does NOT
// take kkt.z: the restoration exits replace that vector, and out.z is written
// by the caller for exactly that reason.
void record_terminal_kkt(SqpResult &out, const SqpKkt &kkt) {
    out.convergence.stationarity = kkt.stationarity;
    out.convergence.feasibility = kkt.feasibility;
    out.convergence.complementarity = kkt.complementarity;
    // residual() is std::max(stationarity, feasibility). With this order the usual implementation
    // returns a NaN stationarity, with the other it would drop it, and the standard promises
    // neither: the guard stays.
    out.convergence.kkt_residual =
        std::isnan(kkt.stationarity) ? std::numeric_limits<double>::quiet_NaN() : kkt.residual();
}

// THE CARRIED COLUMN DECISION (SqpWarmState::column_factors): usable
// when it is sized to this problem and every factor is a finite positive power of
// two inside [1/limit, limit] -- the only values the rule produces. A record that is
// not is ignored and the rule runs, so a hand-edited object can cost a probe and
// nothing else.
bool carried_column_factors_usable(const Vec &f, Index n, double limit) {
    if (f.size() != n || n == 0) {
        return false;
    }
    for (Index j = 0; j < n; ++j) {
        int e = 0;
        if (!(f(j) > 0.0) || !std::isfinite(f(j)) || std::frexp(f(j), &e) != 0.5 ||
            !(f(j) >= 1.0 / limit && f(j) <= limit)) {
            return false;
        }
    }
    return true;
}

// The carried factors as the rule's own value: active iff any factor is not 1, the
// extremes and spread read over every variable (the record does not say which
// columns carried data, so the identity entries are included).
detail::ColumnScaling carried_column_scaling(const Vec &f) {
    detail::ColumnScaling cs;
    cs.col_min = f.minCoeff();
    cs.col_max = f.maxCoeff();
    cs.spread = cs.col_max / cs.col_min;
    if ((f.array() != 1.0).any()) {
        cs.active = true;
        cs.cols = f;
    }
    return cs;
}

// THE ROW/OBJECTIVE SCALING REPORT, copied onto the solution from the factors the solve
// ran under. One body for the same reason record_terminal_kkt has one: there
// are two assembly sites -- finish() and the non-finite-iterate exit, which
// does not route through it -- and a report written at one and missed at the
// other would say `active == false` about a solve that ran scaled.
//
// @param kkt the measurement at the returned point, IN THE SPACE THE SOLVE RAN
//        IN, which is what `scaled_kkt_residual` is defined to carry.
void record_scaling_report(SqpResult &out, const detail::ProblemScaling &sc, const SqpKkt &kkt) {
    out.scaling.active = sc.active;
    out.scaling.objective = sc.obj;
    out.scaling.row_max = sc.row_max();
    out.scaling.row_min = sc.row_min();
    out.scaling.scaled_kkt_residual = kkt.finite && !std::isnan(kkt.stationarity)
                                          ? kkt.residual()
                                          : std::numeric_limits<double>::quiet_NaN();
}

// THE SCALED-SPACE STATE A SCALED SOLVE MAY NOT EXPORT, dropped to the
// sentinels sqp_warm_state.h already defines for "not carried".
//
// The export side of the refusal `solve_impl`'s `warm_state_ingest` makes, and
// for the same reason: a funnel width bounds max_j |s_j c_j|, which no scalar
// recovers from max_j |c_j|; the two regularization parameters are set in the
// scaled subproblem's units; a hot factorization is a factorization of a
// DIFFERENT KKT matrix; and the prox block lives in the scaled dual space. A
// consumer already handles their absence, so this degrades a hop rather than
// breaking one.
//
// ONE BODY, TWO CALL SITES -- `finish` and the non-finite-iterate exit, which
// builds its own object rather than routing through it. Written once so the two
// cannot drift: a field dropped at one and exported at the other would hand a
// consumer scaled-space state labelled as caller-scale.
//
// `tr_radius` SURVIVES, and is deliberately not touched here: it is an
// l-infinity radius in the variable space, and this layer scales no variable.
void drop_scaled_space_state(detail::SqpWarmState &warm) {
    warm.funnel_width = -1.0;
    warm.primal_delta = -1.0;
    warm.dual_mu = -1.0;
    warm.hot = nullptr;
    warm.prox_center_x = Vec();
    warm.prox_center_lambda = Vec();
    warm.prox_sigma = 0.0;
    warm.has_prox_center = false;
}

// The two history columns of a SCALED iterate that NO SCALAR RECOVERS, taken
// where the row vectors still exist.
//
// f, stationarity and complementarity are each homogeneous of degree one in the
// objective factor, so the export boundary divides them by `sf` and is done
// (problem_scaling.h's multiplier map). These two are not: `feasibility` is a
// maximum over ROW residuals -- each carrying its OWN factor -- and over BOUND
// violations, which carry none; `violation_l1` sums row residuals the same way.
// A single number computed from them therefore cannot be un-scaled after the
// fact, so both are recomputed here, at the measurement, and carried to the
// export boundary as two doubles.
//
// The arithmetic mirrors evaluate_kkt_over's feasibility fold and
// constraint_violation_l1 exactly, INCLUDING their NaN discipline, so that the
// caller-scale column and the engine-scale one differ only by the factors.
struct CallerScaleRowMeasures {
    double feasibility = 0.0;
    double violation_l1 = 0.0;
    /// The caller-unit stationarity on a column-scaled solve (caller_unit_stationarity,
    /// the ceiling's own measure); NaN when no column is scaled -- the row layer alone
    /// maps stationarity by dividing by the objective factor.
    double stationarity = std::numeric_limits<double>::quiet_NaN();
};

// THE COLUMN LAYER widens it to the variable space: under column
// scaling the box IS scaled (l~ = l / d), so a box violation in the caller's units
// is the engine's times d_j; `column_units` is d, or null when no variable is
// scaled. An INACTIVE row scaling divides by nothing, so the function also serves a
// solve that scales columns alone.
CallerScaleRowMeasures caller_scale_row_measures(const Vec &lo, const Vec &up, const NlpEval &ev,
                                                 const Vec &x, const detail::ProblemScaling &sc,
                                                 const Vec *column_units = nullptr) {
    CallerScaleRowMeasures m;
    for (Index i = 0; i < ev.ce.size(); ++i) {
        const double r = sc.active ? ev.ce(i) / sc.eq_rows(i) : ev.ce(i);
        m.feasibility = std::max(m.feasibility, std::abs(r));
        m.violation_l1 += std::abs(r);
    }
    for (Index j = 0; j < ev.ci.size(); ++j) {
        const double r = sc.active ? ev.ci(j) / sc.ineq_rows(j) : ev.ci(j);
        m.feasibility = std::max(m.feasibility, std::max(0.0, r));
        // NOT std::max(0.0, r) for the sum -- see constraint_violation_l1 on why
        // the NaN must survive rather than be quietly dropped.
        m.violation_l1 += (r > 0.0 || std::isnan(r)) ? r : 0.0;
    }
    // THE BOX IS IN THE VARIABLE SPACE, which the row layer does not scale, so
    // these two terms are the same in both spaces unless the column layer ran.
    for (Index i = 0; i < x.size(); ++i) {
        const double unit = column_units != nullptr ? (*column_units)(i) : 1.0;
        m.feasibility = std::max(m.feasibility, unit * std::max(0.0, lo(i) - x(i)));
        m.feasibility = std::max(m.feasibility, unit * std::max(0.0, x(i) - up(i)));
    }
    return m;
}

// I19-1, REPORT-ONLY (no decision reads these): the l1 violation of constraint values in the
// caller's row units, spelled exactly as detail::constraint_violation_l1 (so an unscaled solve's
// value is bit-equal to the engine's own h), and the same measure over the QP's linearized rows at
// the step p. `sc.active` divides by the row factor, as caller_scale_row_measures does.
double violation_l1_caller_units(const Vec &ce, const Vec &ci, const detail::ProblemScaling &sc) {
    double h = 0.0;
    for (Index i = 0; i < ce.size(); ++i) {
        h += std::abs(sc.active ? ce(i) / sc.eq_rows(i) : ce(i));
    }
    for (Index j = 0; j < ci.size(); ++j) {
        const double v = sc.active ? ci(j) / sc.ineq_rows(j) : ci(j);
        h += (v > 0.0 || std::isnan(v)) ? v : 0.0;
    }
    return h;
}

// h at the linearization: sum |Ae p - be| + sum max(0, Ai p - bi) over the QP's own rows. Null
// when the step is not finite or the QP's rows are not row-for-row the model's (an equality-basis
// reduction changes the row set), so it never reports a number of a different problem.
std::optional<double> linearized_violation_l1(const QpProblem &qp, const Vec &p, Index model_me,
                                              Index model_mi, const detail::ProblemScaling &sc) {
    if (p.size() != qp.n() || !p.allFinite() || qp.me() != model_me || qp.mi() != model_mi ||
        (sc.active && (sc.eq_rows.size() != model_me || sc.ineq_rows.size() != model_mi))) {
        return std::nullopt;
    }
    Vec ce = Vec::Zero(model_me);
    Vec ci = Vec::Zero(model_mi);
    if (model_me > 0) {
        ce = qp.Ae * p - qp.be;
    }
    if (model_mi > 0) {
        ci = qp.Ai * p - qp.bi;
    }
    return violation_l1_caller_units(ce, ci, sc);
}

// THE BOUND PRICES AT MOVED ROW PRICES, from grad L there: at every variable that had a price or
// counts as at a bound within `activity_tol` (evaluate_kkt's activity rule). One definition for
// what `finish` returns (through the stash) and for best_iterate's copy of the same point.
Vec reform_bound_prices(const Vec &z, const Vec &grad_lag, const Vec &x, const Vec &lo,
                        const Vec &up, std::optional<double> activity_tol) {
    Vec out = z;
    for (Index i = 0; i < out.size(); ++i) {
        if (z(i) != 0.0 ||
            (activity_tol && (x(i) - lo(i) <= *activity_tol || up(i) - x(i) <= *activity_tol))) {
            out(i) = grad_lag(i);
        }
    }
    return out;
}

} // namespace

std::optional<double> detail::linearized_violation_all_rows(const NlpEval &ev, const Vec &p,
                                                            const detail::ProblemScaling &sc) {
    if (p.size() != ev.grad.size() || !p.allFinite()) {
        return std::nullopt;
    }
    Vec ce = ev.ce;
    Vec ci = ev.ci;
    if (ce.size() > 0) {
        ce += ev.Je * p;
    }
    if (ci.size() > 0) {
        ci += ev.Ji * p;
    }
    return violation_l1_caller_units(ce, ci, sc);
}

Vec detail::warm_start_prices(const Vec &z) {
    return z.unaryExpr([](double v) { return detail::is_finite(v) ? v : 0.0; });
}

// THE SHARED DECLARED DIAGNOSTICS OF ONE POINT. Declared in
// sqp/sqp_solver.h, defined here with its free-function neighbours.
DeclaredDiagnosticsStash detail::stash_declared_diagnostics(
    const NlpEval &ev, const SqpKkt &kkt, const Vec &x, const Vec &lambda_i, const Vec &lo,
    const Vec &up, bool duals_describe_the_measurement, std::optional<double> bound_activity_tol) {
    DeclaredDiagnosticsStash out;
    if (!kkt.finite) {
        // Nothing was measured at this point, and a zero would read as a
        // converged residual. The stash says so and carries nothing.
        return out;
    }
    // FROM grad_lag, not from (grad, Je, Ji): the measurement in hand already
    // folded them, and folding them a second time is arithmetic with a chance
    // of disagreeing. No exclusions -- this engine eliminates no coordinate.
    out.d = detail::compute_declared_diagnostics_from_grad_lag(
        x, lambda_i, kkt.z, kkt.grad_lag, ev.ce, ev.ci, lo, up, {}, bound_activity_tol);
    out.ce = ev.ce;
    out.ci = ev.ci;
    out.measured = true;
    // A restored point whose objective gradient is missing: kkt.grad_lag was taken without it.
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const bool gradient_measured = ev.grad.allFinite();
    if (!gradient_measured) {
        out.d.stationarity = nan;
    }
    if (duals_describe_the_measurement) {
        // THE PRICES THIS MEASUREMENT WAS TAKEN AT, recorded so that `finish`
        // can check them against the ones it EXPORTS. Two
        // things move a price between here and there: the scaling layer's
        // engine->caller map and the sign sweep.
        out.duals_measured = true;
        out.lambda_i_at = lambda_i;
        out.z_at = kkt.z;
        // THE SWEPT PRICES (the struct's note): the vector sweep_negative_face_prices
        // will export, and the dual half at it. Only the inequality block moves, so
        // grad L moves by Ji^T (swept - lambda_i) and nothing else is re-read.
        Vec swept = lambda_i;
        SsnCounters discarded;
        sweep_negative_face_prices(swept, discarded);
        if (discarded.ssn_sign_swept > 0 && ev.Ji.rows() == swept.size() &&
            ev.Ji.cols() == kkt.grad_lag.size()) {
            const Vec grad_lag_swept = kkt.grad_lag + ev.Ji.transpose() * (swept - lambda_i);
            const detail::DeclaredDiagnostics ds =
                detail::compute_declared_diagnostics_from_grad_lag(
                    x, swept, kkt.z, grad_lag_swept, ev.ce, ev.ci, lo, up, {}, bound_activity_tol);
            // THE BOUND PRICES AT THE SWEPT PRICES: grad L there, at every variable that counts
            // as at a bound. Not formed without the objective's gradient.
            Vec z_reformed = gradient_measured ? reform_bound_prices(kkt.z, grad_lag_swept, x, lo,
                                                                     up, bound_activity_tol)
                                               : kkt.z;
            const detail::DeclaredDiagnostics dr =
                detail::compute_declared_diagnostics_from_grad_lag(x, swept, z_reformed,
                                                                   grad_lag_swept, ev.ce, ev.ci, lo,
                                                                   up, {}, bound_activity_tol);
            out.swept_measured = true;
            out.lambda_i_swept_at = std::move(swept);
            out.stationarity_swept = gradient_measured ? ds.stationarity : nan;
            out.complementarity_swept = ds.complementarity;
            out.z_reformed = std::move(z_reformed);
            out.stationarity_reformed = gradient_measured ? dr.stationarity : nan;
            out.complementarity_reformed = dr.complementarity;
        }
    } else {
        // The caller has already replaced the multipliers `kkt.grad_lag` was
        // measured at. The PRIMAL half above still describes this point -- ce,
        // ci, the box and x are what they were -- and is kept; the two
        // quantities that read a price are unmeasured and say so.
        out.d.stationarity = std::numeric_limits<double>::quiet_NaN();
        out.d.complementarity = std::numeric_limits<double>::quiet_NaN();
    }
    return out;
}

// --- THE DRIVER'S FREE FUNCTIONS ------------------------------------------
// The evaluation, measurement, subproblem-construction and counter-folding
// helpers declared in sqp/sqp_solver.h, defined here for the same reason
// the class's own members are: none of them depends on inlining through a
// template parameter, and every one of them is driver-tier orchestration or
// instrumentation, which CLAUDE.md §5 places in a .cpp TU. They land in THIS
// TU rather than one of their own so that every in-library caller of any of
// them -- solve_impl and its neighbours in this TU, including ssn_options'
// call to ssn_fb_tol_for and the sibling free functions that reach eval_nlp,
// build_subproblem and detail::evaluate_kkt_over -- still sees across the call
// exactly as it did when they were header siblings. Their DECLARATIONS, and every word of
// their documentation, stay in the header.
//
// Definition order below follows the header's declaration order.

NlpEval detail::eval_nlp(const NlpModel &model, const Vec &x) {
    const Index n = model.n();
    if (x.size() != n) {
        throw std::invalid_argument(
            fmt::format("eval_nlp: x has size {}, expected {} (= model.n())", x.size(), n));
    }
    NlpEval ev;
    ev.f = model.eval_f(x);
    model.eval_grad_in_place(x, ev.grad);
    if (ev.grad.size() != n) {
        throw std::invalid_argument(
            fmt::format("eval_nlp: model.eval_grad returned size {}, expected {} (= model.n())",
                        ev.grad.size(), n));
    }
    ev.all_finite = std::isfinite(ev.f) && ev.grad.allFinite();

    if (model.me() > 0) {
        model.eval_ce_in_place(x, ev.ce);
        if (ev.ce.size() != model.me()) {
            throw std::invalid_argument(
                fmt::format("eval_nlp: model.eval_ce returned size {}, expected {} (= model.me())",
                            ev.ce.size(), model.me()));
        }
        model.eval_jac_e_in_place(x, ev.Je);
        if (ev.Je.rows() != model.me() || ev.Je.cols() != n) {
            throw std::invalid_argument(
                fmt::format("eval_nlp: model.eval_jac_e returned a {}x{} matrix, expected {}x{} "
                            "(= model.me() x model.n())",
                            ev.Je.rows(), ev.Je.cols(), model.me(), n));
        }
        ev.all_finite = ev.all_finite && ev.ce.allFinite();
    } else {
        ev.ce = Vec(0);
        ev.Je = Eigen::SparseMatrix<double, Eigen::RowMajor>(0, n);
    }
    if (model.mi() > 0) {
        model.eval_ci_in_place(x, ev.ci);
        if (ev.ci.size() != model.mi()) {
            throw std::invalid_argument(
                fmt::format("eval_nlp: model.eval_ci returned size {}, expected {} (= model.mi())",
                            ev.ci.size(), model.mi()));
        }
        model.eval_jac_i_in_place(x, ev.Ji);
        if (ev.Ji.rows() != model.mi() || ev.Ji.cols() != n) {
            throw std::invalid_argument(
                fmt::format("eval_nlp: model.eval_jac_i returned a {}x{} matrix, expected {}x{} "
                            "(= model.mi() x model.n())",
                            ev.Ji.rows(), ev.Ji.cols(), model.mi(), n));
        }
        ev.all_finite = ev.all_finite && ev.ci.allFinite();
    } else {
        ev.ci = Vec(0);
        ev.Ji = Eigen::SparseMatrix<double, Eigen::RowMajor>(0, n);
    }
    return ev;
}

NlpEval detail::eval_nlp_values(const NlpModel &model, const Vec &x) {
    const Index n = model.n();
    if (x.size() != n) {
        throw std::invalid_argument(
            fmt::format("eval_nlp_values: x has size {}, expected {} (= model.n())", x.size(), n));
    }
    NlpEval ev;
    model.eval_values(x, ev.f, ev.ce, ev.ci);
    // Same return-shape checking as eval_nlp above: eval_values writes cE/cI
    // through out-parameters, so a model that sizes either one wrong hands
    // the same out-of-range read to every consumer of this bundle. Checked
    // unconditionally, because eval_values is a SINGLE call that must produce
    // both (a 0-row block must come back size 0, just as strictly as a
    // nonzero one must come back full).
    if (ev.ce.size() != model.me()) {
        throw std::invalid_argument(
            fmt::format("eval_nlp_values: model.eval_values returned cE of size {}, expected {} "
                        "(= model.me())",
                        ev.ce.size(), model.me()));
    }
    if (ev.ci.size() != model.mi()) {
        throw std::invalid_argument(
            fmt::format("eval_nlp_values: model.eval_values returned cI of size {}, expected {} "
                        "(= model.mi())",
                        ev.ci.size(), model.mi()));
    }
    ev.all_finite = std::isfinite(ev.f) && ev.ce.allFinite() && ev.ci.allFinite();
    ev.grad = Vec::Zero(n);
    ev.Je = Eigen::SparseMatrix<double, Eigen::RowMajor>(model.me(), n);
    ev.Ji = Eigen::SparseMatrix<double, Eigen::RowMajor>(model.mi(), n);
    return ev;
}

void detail::upgrade_to_full(const NlpModel &model, const Vec &x, NlpEval &ev) {
    const Index n = model.n();
    model.eval_grad_in_place(x, ev.grad);
    if (ev.grad.size() != n) {
        throw std::invalid_argument(fmt::format(
            "upgrade_to_full: model.eval_grad returned size {}, expected {} (= model.n())",
            ev.grad.size(), n));
    }
    if (model.me() > 0) {
        model.eval_jac_e_in_place(x, ev.Je);
        if (ev.Je.rows() != model.me() || ev.Je.cols() != n) {
            throw std::invalid_argument(fmt::format(
                "upgrade_to_full: model.eval_jac_e returned a {}x{} matrix, expected {}x{} "
                "(= model.me() x model.n())",
                ev.Je.rows(), ev.Je.cols(), model.me(), n));
        }
    }
    if (model.mi() > 0) {
        model.eval_jac_i_in_place(x, ev.Ji);
        if (ev.Ji.rows() != model.mi() || ev.Ji.cols() != n) {
            throw std::invalid_argument(fmt::format(
                "upgrade_to_full: model.eval_jac_i returned a {}x{} matrix, expected {}x{} "
                "(= model.mi() x model.n())",
                ev.Ji.rows(), ev.Ji.cols(), model.mi(), n));
        }
    }
    ev.all_finite = ev.all_finite && ev.grad.allFinite();
}

double detail::constraint_violation_l1(const NlpEval &ev) {
    double h = 0.0;
    for (Index i = 0; i < ev.ce.size(); ++i) {
        h += std::abs(ev.ce(i));
    }
    for (Index j = 0; j < ev.ci.size(); ++j) {
        // NOT std::max(0.0, v): std::max returns its FIRST argument when the
        // comparison is false, so max(0.0, NaN) is 0.0 and a NaN inequality row
        // would be silently dropped -- the exact swallowing this function is
        // documented not to do. Spelled out so the NaN survives to judge().
        const double v = ev.ci(j);
        h += (v > 0.0 || std::isnan(v)) ? v : 0.0;
    }
    return h;
}

double detail::box_violation_l1(const Vec &x, const Vec &lo, const Vec &up) {
    if (lo.size() != x.size() || up.size() != x.size()) {
        throw std::invalid_argument(
            fmt::format("box_violation_l1: x has size {}, the box {} / {}; all three must agree",
                        x.size(), lo.size(), up.size()));
    }
    double b = 0.0;
    for (Index i = 0; i < x.size(); ++i) {
        // Spelled out, not std::max(0.0, .), so a NaN coordinate survives (see
        // constraint_violation_l1).
        const double below = lo(i) - x(i);
        const double above = x(i) - up(i);
        b += (below > 0.0 || std::isnan(below)) ? below : 0.0;
        b += (above > 0.0) ? above : 0.0;
    }
    return b;
}

namespace detail {

namespace {

// The one body of both evaluate_kkt_over overloads; `tol_of(i)` is variable i's activity
// tolerance. The scalar overload's lambda returns its argument, so its arithmetic is the
// scalar-tolerance function's exactly.
template <typename TolOf>
SqpKkt evaluate_kkt_over_impl(Index n, Index me, Index mi, const Vec &lo, const Vec &up,
                              const NlpEval &ev, const Vec &x, const Vec &lambda_e,
                              const Vec &lambda_i, const TolOf &tol_of) {
    if (x.size() != n) {
        throw std::invalid_argument(
            fmt::format("evaluate_kkt: x has size {}, expected {} (= model.n())", x.size(), n));
    }
    if (lambda_e.size() != me || lambda_i.size() != mi) {
        throw std::invalid_argument(
            fmt::format("evaluate_kkt: multipliers sized ({}, {}), expected ({}, {})",
                        lambda_e.size(), lambda_i.size(), me, mi));
    }

    SqpKkt out;
    out.grad_lag = ev.grad;
    if (me > 0) {
        out.grad_lag += ev.Je.transpose() * lambda_e;
    }
    if (mi > 0) {
        out.grad_lag += ev.Ji.transpose() * lambda_i;
    }
    out.z = Vec::Zero(n);

    // The multipliers are folded in directly: a non-finite price on a row that is feasible or
    // has a zero Jacobian row would otherwise vanish in std::max or inf * 0 and read as converged.
    out.finite = ev.all_finite && x.allFinite() && out.grad_lag.allFinite() &&
                 lambda_e.allFinite() && lambda_i.allFinite();
    if (!out.finite) {
        const double nan = std::numeric_limits<double>::quiet_NaN();
        out.stationarity = nan;
        out.feasibility = nan;
        out.complementarity = nan;
        out.row_complementarity = nan;
        out.bound_complementarity = nan;
        out.dual_sign = nan;
        return out;
    }

    out.bound_products = Vec::Zero(n);
    for (Index i = 0; i < n; ++i) {
        const double bound_tol = tol_of(i);
        const bool at_lower = (x(i) - lo(i)) <= bound_tol;
        const bool at_upper = (up(i) - x(i)) <= bound_tol;
        const double g = out.grad_lag(i);
        double s = 0.0;
        if (at_lower && at_upper) {
            // A FIXED variable: both sides active at once, so there is no
            // direction to certify stationarity along and z absorbs the whole
            // gradient. This arm stays TOLERANT of a crossed box
            // (lower > upper), deliberately: the function is callable with a
            // raw NlpModel by callers measuring a single point, which never go
            // near the bridge that rejects a crossed box at entry.
            s = 0.0;
            out.z(i) = g;
        } else if (at_lower) {
            s = std::max(0.0, -g); // z(i) = g must be >= 0
            out.z(i) = g;
        } else if (at_upper) {
            s = std::max(0.0, g); // z(i) = g must be <= 0
            out.z(i) = g;
        } else {
            s = std::abs(g);
        }
        out.stationarity = std::max(out.stationarity, s);
        // THE BOUNDS' COMPLEMENTARITY: the activity test above reads a price for its sign only,
        // so price times distance is charged here, at both sides of a variable active on both.
        out.bound_products(i) = bound_price_product(g, x(i), lo(i), up(i), at_lower, at_upper);
        out.bound_complementarity = std::max(out.bound_complementarity, out.bound_products(i));
    }

    if (me > 0) {
        out.feasibility = std::max(out.feasibility, ev.ce.lpNorm<Eigen::Infinity>());
    }
    for (Index j = 0; j < mi; ++j) {
        out.feasibility = std::max(out.feasibility, std::max(0.0, ev.ci(j)));
        // THE COMPLEMENTARITY MEASURE IS ONE-SIDED (v0.2.2): a price is charged against its row's
        // slack on the FEASIBLE side only, |lambda_j| * max(0, -cI_j(x)), zero at or beyond the
        // row's bound. A violation is charged once, to feasibility (the line above), never again
        // multiplied by the price: the standard slack-product measure (SNOPT's c_i pi_i with
        // c_i >= -tol; Knitro's min(lambda g, lambda, g); the interior-point engines' s * lambda).
        // A two-sided (range) row is two of these rows, each measured against its own bound; an
        // equality row has no complementarity condition. A bound's price is the model-implied z:
        // its sign is the stationarity measure's, its product with the distance is taken above.
        const double feasible_slack = ev.ci(j) < 0.0 ? -ev.ci(j) : 0.0;
        out.row_complementarity =
            std::max(out.row_complementarity, std::abs(lambda_i(j)) * feasible_slack);
        // THE DUAL-SIGN READING: a wrong-signed inequality price in
        // the stationarity measure's own units -- the most it can move grad L, |lambda_j^-| x
        // ||grad cI_j||inf, never read below the price itself.
        if (lambda_i(j) < 0.0) {
            double row_inf = 0.0;
            for (Eigen::SparseMatrix<double, Eigen::RowMajor>::InnerIterator it(ev.Ji, j); it;
                 ++it) {
                row_inf = std::max(row_inf, std::abs(it.value()));
            }
            out.dual_sign = std::max(out.dual_sign, -lambda_i(j) * std::max(1.0, row_inf));
        }
    }
    for (Index i = 0; i < n; ++i) {
        out.feasibility = std::max(out.feasibility, std::max(0.0, lo(i) - x(i)));
        out.feasibility = std::max(out.feasibility, std::max(0.0, x(i) - up(i)));
    }
    out.complementarity = std::max(out.row_complementarity, out.bound_complementarity);
    return out;
}

} // namespace

bool may_leave_again(double f, const LeftIterate &left) {
    return f < left.f && f <= left.f - kFunnelSigma * left.fall;
}

bool new_end_is_returned(double f, bool certified, double moves, double kept_f, double kept_moves) {
    return f < kept_f || (certified && f - kept_f <= std::min(moves, kept_moves));
}

std::string end_clause(const EndCheckCounts &end, SolveStatus status) {
    std::string clause;
    if (status != SolveStatus::kOptimal) {
        if (end.f_left_behind) {
            clause = fmt::format(
                "the solve had an optimal end with the objective {:.10g}, went on from it because "
                "the quadratic subproblem there could still fall by negative curvature, and has "
                "reached feasible points with a lower objective since",
                *end.f_left_behind);
            if (end.still_falling) {
                clause += "; the objective was still falling";
            }
        }
        return clause;
    }
    switch (end.word) {
    case EndWord::kNotAsked:
    case EndWord::kCertified:
    case EndWord::kGoesOn:
        return clause;
    case EndWord::kNotVerified:
        clause = "second order not verified";
        break;
    case EndWord::kNotEvaluated:
        clause = "second order not verified: the Hessian could not be evaluated at the final point";
        break;
    case EndWord::kWayDownLeft:
        clause = "second order not verified: the quadratic subproblem at the final point can still "
                 "fall by negative curvature, so the point may be no local minimizer";
        break;
    }
    if (end.kept_end_returned) {
        clause += "; the solve went on from this point and found no better end, so the last row of "
                  "the history is another point";
    }
    return clause;
}

SqpKkt evaluate_kkt_over(Index n, Index me, Index mi, const Vec &lo, const Vec &up,
                         const NlpEval &ev, const Vec &x, const Vec &lambda_e, const Vec &lambda_i,
                         double bound_tol) {
    return evaluate_kkt_over_impl(n, me, mi, lo, up, ev, x, lambda_e, lambda_i,
                                  [bound_tol](Index) { return bound_tol; });
}

SqpKkt evaluate_kkt_over(Index n, Index me, Index mi, const Vec &lo, const Vec &up,
                         const NlpEval &ev, const Vec &x, const Vec &lambda_e, const Vec &lambda_i,
                         const Vec &bound_tol) {
    if (bound_tol.size() != n) {
        throw std::invalid_argument(fmt::format(
            "evaluate_kkt: bound_tol has size {}, expected {} (= model.n())", bound_tol.size(), n));
    }
    return evaluate_kkt_over_impl(n, me, mi, lo, up, ev, x, lambda_e, lambda_i,
                                  [&bound_tol](Index i) { return bound_tol(i); });
}

double caller_unit_stationarity(const SqpKkt &k, const Vec &x, const Vec &lo, const Vec &up,
                                double bound_tol, const Vec &per_var_tol, double obj,
                                const Vec &d) {
    if (!k.finite || k.grad_lag.size() != x.size() || d.size() != x.size() ||
        lo.size() != x.size() || up.size() != x.size()) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    double out = 0.0;
    for (Index i = 0; i < x.size(); ++i) {
        const double tol = engine_activity_tolerance(
            per_var_tol.size() == x.size() ? per_var_tol(i) : bound_tol, d(i));
        const bool at_lower = (x(i) - lo(i)) <= tol;
        const bool at_upper = (up(i) - x(i)) <= tol;
        const double g = k.grad_lag(i);
        double s = 0.0;
        if (at_lower && at_upper) {
            s = 0.0;
        } else if (at_lower) {
            s = std::max(0.0, -g);
        } else if (at_upper) {
            s = std::max(0.0, g);
        } else {
            s = std::abs(g);
        }
        out = std::max(out, s / (obj * d(i)));
    }
    return out;
}

CallerStationarityVerdict caller_stationarity_guard(const SqpKkt &kkt, const NlpEval &ev,
                                                    const Vec &lambda_e, const Vec &lambda_i,
                                                    const Vec &x, const Vec &lo, const Vec &up,
                                                    double bound_tol, const Vec &per_var_tol,
                                                    double obj, const Vec &d, double tol) {
    CallerStationarityVerdict out;
    const Index n = x.size();
    // THE INPUT CONTRACT: every block correctly sized and finite where it must be, or the
    // guard fails closed (never accepts a point it could not read). The tolerances are
    // finite and positive (a NaN or infinite one would accept anything), the column
    // factors finite and positive, the prices finite whether or not a row stores an
    // entry (a NaN price on a structurally empty row would otherwise escape the sum), and
    // the box NaN-free (an infinite bound is an absent one).
    if (!kkt.finite || kkt.grad_lag.size() != n || ev.grad.size() != n || d.size() != n ||
        lo.size() != n || up.size() != n || ev.Je.cols() != n || ev.Ji.cols() != n ||
        ev.Je.rows() != lambda_e.size() || ev.Ji.rows() != lambda_i.size() || !(obj > 0.0) ||
        !std::isfinite(obj) || !(tol > 0.0) || !std::isfinite(tol) || !(bound_tol > 0.0) ||
        !std::isfinite(bound_tol) || (per_var_tol.size() != 0 && per_var_tol.size() != n) ||
        !(per_var_tol.array() > 0.0).all() || !per_var_tol.allFinite() ||
        !(d.array() > 0.0).all() || !d.allFinite() || !lambda_e.allFinite() ||
        !lambda_i.allFinite() || !x.allFinite() || lo.hasNaN() || up.hasNaN() ||
        !kkt.grad_lag.allFinite()) {
        out.measure = std::numeric_limits<double>::quiet_NaN();
        out.bound_product = std::numeric_limits<double>::quiet_NaN();
        return out;
    }
    out.bound_products = Vec::Zero(n);
    for (Index j = 0; j < n; ++j) {
        const double act =
            engine_activity_tolerance(per_var_tol.size() == n ? per_var_tol(j) : bound_tol, d(j));
        out.bound_products(j) = bound_price_product(kkt.grad_lag(j), x(j), lo(j), up(j),
                                                    (x(j) - lo(j)) <= act, (up(j) - x(j)) <= act);
        out.bound_product = std::max(out.bound_product, out.bound_products(j));
    }
    bool accepted = true;
    for (Index j = 0; j < n; ++j) {
        // The activity tolerance is the caller's, in the caller's units: x - l = d_j (x~ - l~).
        const double act =
            engine_activity_tolerance(per_var_tol.size() == n ? per_var_tol(j) : bound_tol, d(j));
        const bool at_lower = (x(j) - lo(j)) <= act;
        const bool at_upper = (up(j) - x(j)) <= act;
        const double g = kkt.grad_lag(j);
        double s = 0.0;
        if (at_lower && at_upper) {
            s = 0.0;
        } else if (at_lower) {
            s = std::max(0.0, -g);
        } else if (at_upper) {
            s = std::max(0.0, g);
        } else {
            s = std::abs(g);
        }
        // obj * d_j maps a caller-unit residual to this component.
        const double unit = obj * d(j);
        if (!(unit > 0.0)) {
            out.measure = std::numeric_limits<double>::quiet_NaN();
            out.worst = j;
            out.accepted = false;
            return out;
        }
        if (s > tol * unit) {
            accepted = false;
        }
        const double m = s == 0.0 ? 0.0 : s / unit;
        if (out.worst < 0 || m > out.measure) {
            out.measure = m;
            out.worst = j;
        }
    }
    out.accepted = accepted;
    return out;
}

bool guard_x_stationary(const Vec &x, const Vec &x_prev) {
    if (x.size() != x_prev.size()) {
        return false;
    }
    for (Index j = 0; j < x.size(); ++j) {
        const double level = kGuardStasisRoundingFactor * std::numeric_limits<double>::epsilon() *
                             std::max(1.0, std::abs(x(j)));
        if (!(std::abs(x(j) - x_prev(j)) <= level)) {
            return false;
        }
    }
    return true;
}

std::optional<std::pair<Vec, Vec>>
polish_stationarity_multipliers(const SqpKkt &kkt, const NlpEval &ev, const Vec &lambda_e,
                                const Vec &lambda_i, const Vec &x, const Vec &lo, const Vec &up,
                                double bound_tol, const Vec &per_var_tol, double obj, const Vec &d,
                                int threads, hven::linear::DensePolicy dense, Index *factorizations,
                                bool sign_screen) {
    const Index n = x.size();
    const Index me = lambda_e.size();
    const Index mi = lambda_i.size();
    // The guard's input contract; a polish of a point the guard cannot read proposes nothing.
    if (!kkt.finite || kkt.grad_lag.size() != n || ev.grad.size() != n || d.size() != n ||
        lo.size() != n || up.size() != n || ev.Je.cols() != n || ev.Ji.cols() != n ||
        ev.Je.rows() != me || ev.Ji.rows() != mi || !(obj > 0.0) || !std::isfinite(obj) ||
        !(bound_tol > 0.0) || !std::isfinite(bound_tol) ||
        (per_var_tol.size() != 0 && per_var_tol.size() != n) ||
        !(per_var_tol.array() > 0.0).all() || !per_var_tol.allFinite() ||
        !(d.array() > 0.0).all() || !d.allFinite() || !lambda_e.allFinite() ||
        !lambda_i.allFinite() || !x.allFinite() || lo.hasNaN() || up.hasNaN() ||
        !kkt.grad_lag.allFinite() || !ev.grad.allFinite()) {
        return std::nullopt;
    }
    // THE FREE COMPONENTS and their weights. A bound-active component's residual is the bound
    // price's (sided arms); the polish leaves it to the re-measurement.
    std::vector<Index> free_pos(static_cast<std::size_t>(n), -1);
    std::vector<double> weight;
    std::vector<Index> free_cols;
    for (Index j = 0; j < n; ++j) {
        const double act =
            engine_activity_tolerance(per_var_tol.size() == n ? per_var_tol(j) : bound_tol, d(j));
        if ((x(j) - lo(j)) <= act || (up(j) - x(j)) <= act) {
            continue;
        }
        // 1 / min(1, obj d_j): the tighter of the engine test and the guard.
        const double scale = std::min(1.0, obj * d(j));
        if (!(scale > 0.0) || !std::isfinite(scale)) {
            return std::nullopt;
        }
        free_pos[static_cast<std::size_t>(j)] = static_cast<Index>(free_cols.size());
        free_cols.push_back(j);
        weight.push_back(1.0 / scale);
    }
    // THE ROWS TO MOVE: every equality row, every inequality row with a positive price.
    std::vector<Index> rows; // < me: equality row; >= me: inequality row (index - me)
    for (Index i = 0; i < me; ++i) {
        rows.push_back(i);
    }
    for (Index i = 0; i < mi; ++i) {
        if (lambda_i(i) > 0.0) {
            rows.push_back(me + i);
        }
    }
    const Index nf = static_cast<Index>(free_cols.size());
    const Index nu = static_cast<Index>(rows.size());
    if (nf == 0 || nu == 0) {
        return std::nullopt;
    }
    // M = W J~_U' on the free components, each column (row of U) normalized to unit 2-norm.
    std::vector<Eigen::Triplet<double>> mt;
    Vec dscale = Vec::Ones(nu);
    for (Index u = 0; u < nu; ++u) {
        const Index r = rows[static_cast<std::size_t>(u)];
        const SpMatRM &J = r < me ? ev.Je : ev.Ji;
        const Index row = r < me ? r : r - me;
        const std::size_t first = mt.size();
        double sq = 0.0;
        for (SpMatRM::InnerIterator it(J, row); it; ++it) {
            const Index f = free_pos[static_cast<std::size_t>(it.col())];
            if (f < 0) {
                continue;
            }
            const double v = weight[static_cast<std::size_t>(f)] * it.value();
            sq += v * v;
            mt.emplace_back(f, u, v);
        }
        const double nrm = std::sqrt(sq);
        if (nrm > 0.0 && std::isfinite(nrm)) {
            dscale(u) = 1.0 / nrm;
            for (std::size_t k = first; k < mt.size(); ++k) {
                mt[k] = Eigen::Triplet<double>(mt[k].row(), mt[k].col(), mt[k].value() / nrm);
            }
        } else if (!std::isfinite(nrm)) {
            return std::nullopt;
        }
    }
    Eigen::SparseMatrix<double> M(nf, nu);
    M.setFromTriplets(mt.begin(), mt.end());
    M.makeCompressed();
    Vec b(nf);
    for (Index f = 0; f < nf; ++f) {
        b(f) = -weight[static_cast<std::size_t>(f)] *
               kkt.grad_lag(free_cols[static_cast<std::size_t>(f)]);
    }
    if (!b.allFinite()) {
        return std::nullopt;
    }
    // K = [[I, M], [M', -delta^2 I]], upper triangle, every diagonal present.
    const Index N = nf + nu;
    std::vector<Eigen::Triplet<double>> kt;
    kt.reserve(mt.size() + static_cast<std::size_t>(N));
    for (Index f = 0; f < nf; ++f) {
        kt.emplace_back(f, f, 1.0);
    }
    for (const auto &t : mt) {
        kt.emplace_back(t.row(), nf + t.col(), t.value());
    }
    for (Index u = 0; u < nu; ++u) {
        kt.emplace_back(nf + u, nf + u, -kStationarityPolishDelta * kStationarityPolishDelta);
    }
    SpMatRM K(N, N);
    K.setFromTriplets(kt.begin(), kt.end());
    K.makeCompressed();
    hven::linear::SymmetricFactor factor(sqp_kkt_options(threads, dense));
    Vec sres = Vec::Zero(nf);
    Vec yhat = Vec::Zero(nu);
    Vec rhs(N);
    Vec sol(N);
    // The factorization and every refinement solve sit inside ONE guard: a failed
    // analysis or solve is a BackendError on either arm, a failed factorization usually a status.
    // Whatever the backend does, the polish only PROPOSES; a failure of any kind
    // is no proposal and the refusal stands -- never an exception out of the solve.
    try {
        factor.analyze(K);
        if (factorizations != nullptr) {
            ++*factorizations; // the attempt is charged whether or not the backend accepts it
        }
        if (factor.factorize(K).status != hven::linear::FactorizeOutcome::Status::kOk) {
            return std::nullopt;
        }
        for (int k = 0; k <= kStationarityPolishRefinementSteps; ++k) {
            rhs.head(nf) = b - sres - M * yhat;
            rhs.tail(nu) = -(M.transpose() * sres);
            // trace: qp.mode silent -- the multiplier polish's least squares, not a QP kernel.
            factor.solve(rhs, sol);
            if (!sol.allFinite()) {
                return std::nullopt;
            }
            sres += sol.head(nf);
            yhat += sol.tail(nu);
        }
    } catch (const std::exception &) {
        return std::nullopt;
    }
    Vec le = lambda_e;
    Vec li = lambda_i;
    for (Index u = 0; u < nu; ++u) {
        const Index r = rows[static_cast<std::size_t>(u)];
        const double step = dscale(u) * yhat(u);
        if (r < me) {
            le(r) += step;
        } else {
            li(r - me) += step;
        }
    }
    // A sign-infeasible inequality price is no candidate: the export would sweep it.
    if (!le.allFinite() || !li.allFinite() || (sign_screen && mi > 0 && (li.array() < 0.0).any())) {
        return std::nullopt;
    }
    return std::make_pair(std::move(le), std::move(li));
}

namespace {
// The largest |ce| and positive ci; NaN where an entry is NaN (a comparison would pass over it).
double largest_miss(const Vec &ce, const Vec &ci) {
    double worst = 0.0;
    for (Index i = 0; i < ce.size(); ++i) {
        worst = std::abs(ce(i)) <= worst ? worst : std::abs(ce(i));
    }
    for (Index i = 0; i < ci.size(); ++i) {
        worst = ci(i) <= worst ? worst : ci(i);
    }
    return ce.hasNaN() || ci.hasNaN() ? std::numeric_limits<double>::quiet_NaN() : worst;
}
} // namespace

InfeasibleExitFault infeasible_exit_fault(NlpEval rows, const Vec &x, const Vec &lo, const Vec &up,
                                          const Vec &lambda_e, const Vec &lambda_i, const Vec &z,
                                          double feasibility_tol, double optimality_tol,
                                          const Vec *column_factors, const Vec *column_units) {
    const Index n = x.size();
    const Index me = rows.ce.size();
    const Index mi = rows.ci.size();
    if (lo.size() != n || up.size() != n || z.size() != n || lambda_e.size() != me ||
        lambda_i.size() != mi || rows.Je.rows() != me || rows.Ji.rows() != mi ||
        (me > 0 && rows.Je.cols() != n) || (mi > 0 && rows.Ji.cols() != n) || !z.allFinite() ||
        !rows.ce.allFinite() || !rows.ci.allFinite()) {
        return InfeasibleExitFault::kNotMeasured;
    }
    // The violation has no objective term.
    rows.f = 0.0;
    rows.grad = Vec::Zero(n);
    rows.all_finite = true;
    SqpKkt slope = evaluate_kkt_over(n, me, mi, lo, up, rows, x, lambda_e, lambda_i,
                                     Vec(Vec::Constant(n, feasibility_tol)));
    if (!slope.finite) {
        return InfeasibleExitFault::kNotMeasured;
    }
    const double counts_as_zero = kCertificateViolationMargin * feasibility_tol;
    bool violated = false;
    for (Index i = 0; i < me; ++i) {
        const double c = rows.ce(i);
        const double price = lambda_e(i);
        if (!(std::abs(price) <= 1.0 + optimality_tol)) {
            return InfeasibleExitFault::kRowMultipliers;
        }
        if (std::abs(c) > counts_as_zero) {
            violated = true;
            if (!(std::abs(price - std::copysign(1.0, c)) <= optimality_tol)) {
                return InfeasibleExitFault::kRowMultipliers;
            }
        }
    }
    for (Index j = 0; j < mi; ++j) {
        const double price = lambda_i(j);
        if (!(price >= 0.0) || !(price <= 1.0 + optimality_tol)) {
            return InfeasibleExitFault::kRowMultipliers;
        }
        if (rows.ci(j) > counts_as_zero) {
            violated = true;
            if (!(std::abs(price - 1.0) <= optimality_tol)) {
                return InfeasibleExitFault::kRowMultipliers;
            }
        }
    }
    if (!(slope.row_complementarity <= optimality_tol)) { // max_j price * slack
        return InfeasibleExitFault::kRowMultipliers;
    }
    if (!violated) {
        return InfeasibleExitFault::kNoViolation;
    }
    const auto slope_passes = [&](const SqpKkt &k, const Vec &lower, const Vec &upper) {
        return column_factors == nullptr
                   ? stationarity_within(k, optimality_tol)
                   : caller_stationarity_guard(k, rows, lambda_e, lambda_i, x, lower, upper,
                                               feasibility_tol, Vec(), 1.0, *column_factors,
                                               optimality_tol)
                         .accepted;
    };
    if (!slope_passes(slope, lo, up)) {
        return InfeasibleExitFault::kSlope;
    }
    // A slope that a side absorbs is a price: times the distance from that side it is zero too,
    // over the engine's active set and, on a column-scaled solve, over the caller's.
    double bound_product = slope.bound_complementarity;
    if (column_factors != nullptr) {
        bound_product =
            std::max(bound_product, caller_stationarity_guard(slope, rows, lambda_e, lambda_i, x,
                                                              lo, up, feasibility_tol, Vec(), 1.0,
                                                              *column_factors, optimality_tol)
                                        .bound_product);
    }
    if (!(bound_product <= optimality_tol)) {
        return InfeasibleExitFault::kBoundPrices;
    }
    // What the bound prices leave of the slope, in every component: no side is open to it.
    SqpKkt left = slope;
    left.grad_lag -= z;
    left.stationarity = nan_sticky_inf_norm(left.grad_lag);
    if (!slope_passes(left, Vec::Constant(n, -std::numeric_limits<double>::infinity()),
                      Vec::Constant(n, std::numeric_limits<double>::infinity()))) {
        return InfeasibleExitFault::kBoundPrices;
    }
    if (!relative_end_test(rows.Je, rows.Ji, rows.ce, rows.ci, x, lo, up, lambda_e, lambda_i,
                           feasibility_tol, column_units)
             .passes()) {
        return InfeasibleExitFault::kSlopeOfRest;
    }
    return InfeasibleExitFault::kNone;
}

const char *infeasible_exit_fault_words(InfeasibleExitFault fault) {
    switch (fault) {
    case InfeasibleExitFault::kNone:
        return "";
    case InfeasibleExitFault::kNotMeasured:
        return "a constraint, a derivative or a multiplier is not finite there";
    case InfeasibleExitFault::kNoViolation:
        return "no constraint is violated by more than 2 * feasibility_tol in your units";
    case InfeasibleExitFault::kRowMultipliers:
        return "the multipliers found do not fit the violations of all constraints";
    case InfeasibleExitFault::kSlope:
        return "the slope of the total violation is not zero to optimality_tol";
    case InfeasibleExitFault::kSlopeOfRest:
        return "the slope of the total violation is small, but not against the violation left "
               "beyond feasibility_tol: a point that satisfies the constraints may lie farther "
               "away";
    case InfeasibleExitFault::kSlopeOfActive:
        return "with the multipliers found, the slope of the total violation is not zero to "
               "optimality_tol when only the constraints that are violated or active there to "
               "feasibility_tol are counted: these multipliers also rest on another constraint, or "
               "leave one out that is violated by one to two times feasibility_tol";
    case InfeasibleExitFault::kBoundPrices:
        return "the bound multipliers found do not fit the slope of the total violation";
    case InfeasibleExitFault::kRounding:
        return "the slope of the total violation is small, but too little violation is left beyond "
               "feasibility_tol and beyond what rounding in the values of the constraints can "
               "account for: the point may satisfy them";
    }
    return "";
}

std::optional<std::pair<Vec, Vec>>
hessian_free_multipliers(const NlpEval &ev, const Vec &x, const Vec &lo, const Vec &up,
                         double bound_tol, const Vec &per_var_tol, double obj, const Vec &d,
                         double near_active_tol, int threads, hven::linear::DensePolicy dense,
                         const std::function<SqpKkt(const Vec &, const Vec &)> &measure,
                         Index *factorizations) {
    const Index me = ev.ce.size();
    const Index mi = ev.ci.size();
    if (!ev.all_finite || !(near_active_tol >= 0.0)) {
        return std::nullopt;
    }
    // THE SEED: unit prices on the near-active rows, zero elsewhere. polish moves exactly the
    // equality rows and the positively priced inequality rows, and its candidate is the least-
    // squares price vector over them (the seed sets only the weights).
    const Vec seed_e = Vec::Zero(me);
    Vec seed_i = Vec::Zero(mi);
    for (Index j = 0; j < mi; ++j) {
        if (ev.ci(j) >= -near_active_tol) {
            seed_i(j) = 1.0;
        }
    }
    for (int pass = 0; pass <= kHessianFreeMultiplierPasses; ++pass) {
        // NO ROW TO PRICE: the prices are zero, and nothing is factorized.
        if (me == 0 && !(seed_i.array() > 0.0).any()) {
            return std::make_pair(Vec(Vec::Zero(me)), Vec(Vec::Zero(mi)));
        }
        const SqpKkt k = measure(seed_e, seed_i);
        auto cand =
            polish_stationarity_multipliers(k, ev, seed_e, seed_i, x, lo, up, bound_tol,
                                            per_var_tol, obj, d, threads, dense, factorizations,
                                            /*sign_screen=*/false);
        if (!cand) {
            return std::nullopt;
        }
        bool dropped = false;
        for (Index j = 0; j < mi; ++j) {
            if (cand->second(j) < 0.0) {
                seed_i(j) = 0.0; // a negative price: the row leaves the set
                dropped = true;
            }
        }
        if (!dropped) {
            return cand;
        }
    }
    return std::nullopt;
}

} // namespace detail

namespace {

// The model-taking helpers' threshold, validated at their boundary as the
// options validate common.infinite_bound.
void require_infinite_bound(double infinite_bound, const char *who) {
    if (!(infinite_bound > 0.0)) {
        throw std::invalid_argument(fmt::format(
            "{}: infinite_bound must be > 0 (kInfinity is legal), got {}", who, infinite_bound));
    }
}

} // namespace

SqpKkt detail::evaluate_kkt(const NlpModel &model, const NlpEval &ev, const Vec &x,
                            const Vec &lambda_e, const Vec &lambda_i, double bound_tol,
                            double infinite_bound) {
    require_infinite_bound(infinite_bound, "evaluate_kkt");
    Vec lower = model.lower();
    Vec upper = model.upper();
    detail::normalize_bounds(lower, infinite_bound);
    detail::normalize_bounds(upper, infinite_bound);
    return detail::evaluate_kkt_over(model.n(), model.me(), model.mi(), lower, upper, ev, x,
                                     lambda_e, lambda_i, bound_tol);
}

SqpKkt detail::evaluate_kkt(const NlpModel &model, const Vec &x, const Vec &lambda_e,
                            const Vec &lambda_i, double bound_tol, double infinite_bound) {
    require_infinite_bound(infinite_bound, "evaluate_kkt");
    return evaluate_kkt(model, eval_nlp(model, x), x, lambda_e, lambda_i, bound_tol,
                        infinite_bound);
}

QpProblem detail::build_subproblem(const NlpModel &model, const NlpEval &ev, const Vec &x,
                                   const Vec &lambda_e, const Vec &lambda_i, double obj_scale,
                                   double infinite_bound) {
    require_infinite_bound(infinite_bound, "build_subproblem");
    QpProblem qp;
    // H is taken from the provider-laid arena here; the arena is ONE source of the engine's
    // current Hessian (a standing constraint: nothing assumes H's sparsity is fixed by the model;
    // heuristics read the handle, never the arena). A CONSTRAINT STATED, NOT A HANDLE BUILT:
    // no seam is reserved for it.
    model.eval_hess_in_place(x, obj_scale, lambda_e, lambda_i, qp.H);
    qp.H.makeCompressed();
    qp.g = obj_scale * ev.grad;

    qp.Ae = ev.Je;
    qp.Ae.makeCompressed();
    qp.be = -ev.ce;

    qp.Ai = ev.Ji;
    qp.Ai.makeCompressed();
    qp.bi = -ev.ci;

    qp.lower = model.lower();
    qp.upper = model.upper();
    detail::normalize_bounds(qp.lower, infinite_bound);
    detail::normalize_bounds(qp.upper, infinite_bound);
    qp.lower -= x;
    qp.upper -= x;
    detail::clamp_shifted_box(qp.lower, qp.upper);
    qp.infinite_bound = std::numeric_limits<double>::infinity();
    return qp;
}

QpProblem detail::build_subproblem(const NlpModel &model, const Vec &x, const Vec &lambda_e,
                                   const Vec &lambda_i, double obj_scale, double infinite_bound) {
    require_infinite_bound(infinite_bound, "build_subproblem");
    return build_subproblem(model, eval_nlp(model, x), x, lambda_e, lambda_i, obj_scale,
                            infinite_bound);
}

double detail::predicted_decrease(const QpProblem &qp, const Vec &p) {
    if (p.size() != qp.n()) {
        throw std::invalid_argument(fmt::format(
            "predicted_decrease: p has size {}, expected {} (= qp.n())", p.size(), qp.n()));
    }
    const double linear = qp.g.dot(p);
    const double quadratic = p.dot(qp.H.template selfadjointView<Eigen::Upper>() * p);
    return -(linear + 0.5 * quadratic);
}

bool detail::crash_basis_seed(const QpProblem &qp, double feas_tol, QpSolution &seed, Index &rows,
                              Index &bounds) {
    const Index n = qp.n();
    const Index mi = qp.mi();
    rows = 0;
    bounds = 0;

    seed.x = Vec::Zero(n);
    seed.bound_state.assign(static_cast<std::size_t>(n), BoundState::kFree);
    seed.ineq_active.assign(static_cast<std::size_t>(mi), false);

    for (Index j = 0; j < mi; ++j) {
        if (qp.bi(j) <= feas_tol) { // cI_j(x0) >= -feas_tol
            seed.ineq_active[static_cast<std::size_t>(j)] = true;
            ++rows;
        }
    }
    for (Index i = 0; i < n; ++i) {
        // kAtLower wins a variable that satisfies both tests -- see
        // SqpOptions::crash_basis for why that choice is arbitrary and
        // recorded rather than derived.
        if (qp.lower(i) >= -feas_tol) { // x0(i) - l(i) <= feas_tol
            seed.bound_state[static_cast<std::size_t>(i)] = BoundState::kAtLower;
            ++bounds;
        } else if (qp.upper(i) <= feas_tol) { // u(i) - x0(i) <= feas_tol
            seed.bound_state[static_cast<std::size_t>(i)] = BoundState::kAtUpper;
            ++bounds;
        }
    }
    return rows > 0 || bounds > 0;
}

SqpKkt detail::evaluate_kkt(const AssemblyEvalSeam &seam, const NlpEval &ev, const Vec &x,
                            const Vec &lambda_e, const Vec &lambda_i, double bound_tol) {
    return detail::evaluate_kkt_over(seam.n(), seam.me(), seam.mi(), seam.lower(), seam.upper(), ev,
                                     x, lambda_e, lambda_i, bound_tol);
}

SqpKkt SqpSolverImpl::measure_kkt(const AssemblyEvalSeam &seam, const NlpEval &ev, const Vec &x,
                                  const Vec &lambda_e, const Vec &lambda_i) const {
    SqpKkt k =
        kkt_bound_tol_.size() == 0
            ? evaluate_kkt(seam, ev, x, lambda_e, lambda_i, opts_.common.feasibility_tol)
            : detail::evaluate_kkt_over(seam.n(), seam.me(), seam.mi(), seam.lower(), seam.upper(),
                                        ev, x, lambda_e, lambda_i, kkt_bound_tol_);
    // THE DUAL-SIGN CONJUNCT READS THE CALLER'S UNITS. On a
    // scaled solve the engine's J~ = R J D and lambda~ = obj lambda / r make |lambda~^-| ||J~_j||
    // differ from the caller's |lambda^-| ||J_j|| by r, obj and the column factors (column
    // scaling alone: ||J D|| for ||J||, so a price cancelling a shrunk column passes in engine
    // units and fails in the caller's). The reading is re-taken through those factors; an
    // unscaled solve's engine units are the caller's and are left alone.
    if (k.finite && (seam.scaling().active || column_units_ != nullptr)) {
        const detail::ProblemScaling &sc = seam.scaling();
        detail::DualSignUnits u;
        u.ji = &ev.Ji;
        u.ineq_rows = sc.active ? &sc.ineq_rows : nullptr;
        u.obj = sc.active ? sc.obj : 1.0;
        u.cols = column_units_;
        k.dual_sign = detail::caller_dual_sign(u, lambda_i, Vec(), {});
    }
    return k;
}

bool detail::qp_failure_is_retryable(const QpProblem &qp, const QpSolution &qs, double bound_tol) {
    switch (qs.status) {
    case QpStatus::kNumericalError:
    case QpStatus::kIterationLimit:
    case QpStatus::kInexact: // resolved before any consumer reads it; a failure if not
        break;
    case QpStatus::kOptimal:
    case QpStatus::kInfeasible:
        return false;
    }
    if (qs.x.size() != qp.n() || !qs.x.allFinite()) {
        return false;
    }
    for (Index i = 0; i < qp.n(); ++i) {
        if (qs.x(i) < qp.lower(i) - bound_tol || qs.x(i) > qp.upper(i) + bound_tol) {
            return false;
        }
    }
    return true;
}

double detail::retry_regularization(double primal_regularization) {
    return std::min(kRetryRegularizationCap, kRetryRegularizationFactor * primal_regularization);
}

detail::RetryRung detail::choose_retry_rung(const RetryRungInputs &in) {
    const auto unused = [&](RetryRung r) { return (in.used & static_cast<std::uint8_t>(r)) == 0; };
    // R1 only when the shrink CUTS the failed walk: its window was active, or its reach exceeds
    // the shrunk radius. Otherwise the retry would replay the failure.
    if (unused(RetryRung::kShrink) && (in.window_active || in.step_inf > in.shrunk_radius)) {
        return RetryRung::kShrink;
    }
    // R2 only after a warm start from a non-empty working set: else the cold start IS the seed.
    if (unused(RetryRung::kCold) && in.warm_nonempty) {
        return RetryRung::kCold;
    }
    // R3 and R4 change the walk's engine or override, so only a walk failure takes them.
    if (!in.walk_owned) {
        return RetryRung::kNone;
    }
    if (unused(RetryRung::kAlgebra)) {
        return RetryRung::kAlgebra;
    }
    // R4 only after a dependent-blocker or zero-motion termination, and only when the raised
    // value differs from the configured one.
    if (unused(RetryRung::kRegularization) && in.dependent_or_zero_motion &&
        retry_regularization(in.primal_regularization) != in.primal_regularization) {
        return RetryRung::kRegularization;
    }
    return RetryRung::kNone;
}

bool detail::SqpSolverImpl::feasible_point_held() const noexcept {
    return judge_ != nullptr && judge_->held();
}

bool detail::subproblem_failure_at_feasible_point_applies(QpStatus qp_status, bool feasible) {
    return (qp_status == QpStatus::kNumericalError || qp_status == QpStatus::kIterationLimit) &&
           feasible;
}

bool detail::trust_region_floor_exit_applies(bool feasible, double f, double pred) {
    // Negation-safe: a NaN pred refuses the exit (the gates' own comparisons are negation-safe).
    return feasible && pred <= kNoiseFloorFactor * std::numeric_limits<double>::epsilon() *
                                   std::max(1.0, std::abs(f));
}

bool detail::project_onto_subproblem_box(const QpProblem &qp, double window, Vec &x) {
    bool moved = false;
    for (Index i = 0; i < qp.n(); ++i) {
        double lo = qp.lower(i);
        double hi = qp.upper(i);
        // The window is centred on the clamped seed primal (every retry seeding zeroes it), as
        // the walk centres it; where it misses the box the box alone is used.
        const double c = std::clamp(0.0, std::min(lo, hi), std::max(lo, hi));
        const double wlo = std::max(lo, c - window);
        const double whi = std::min(hi, c + window);
        if (wlo <= whi) {
            lo = wlo;
            hi = whi;
        }
        const double xi = std::clamp(x(i), lo, hi);
        if (xi != x(i)) {
            x(i) = xi;
            moved = true;
        }
    }
    return moved;
}

detail::BoxProjectedStep detail::project_step_onto_box(const Vec &x, const Vec &lo, const Vec &up,
                                                       Vec &p, Vec &x_trial) {
    const Index n = x.size();
    if (lo.size() != n || up.size() != n || p.size() != n) {
        throw std::invalid_argument(
            fmt::format("project_step_onto_box: x has size {}, lo {}, up {}, p {}; all must match",
                        n, lo.size(), up.size(), p.size()));
    }
    BoxProjectedStep out;
    double p_inf = 0.0;
    double change_inf = 0.0;
    x_trial.resize(n);
    for (Index i = 0; i < n; ++i) {
        const double pi = p(i);
        p_inf = std::max(p_inf, std::abs(pi));
        // Comparisons, not std::clamp: an infinite bound gives an infinite room and clamps
        // nothing, and a NaN step compares false both ways and is left for the caller's guard.
        const double room_lo = lo(i) - x(i);
        const double room_up = up(i) - x(i);
        double q = pi;
        int clamped = 0;
        if (q < room_lo) {
            q = room_lo;
            clamped = -1;
        }
        if (q > room_up) {
            q = room_up;
            clamped = 1;
        }
        double xt = x(i) + q;
        if (clamped < 0 || xt < lo(i)) {
            xt = lo(i);
        }
        if (clamped > 0 || xt > up(i)) {
            xt = up(i);
        }
        if (clamped != 0) {
            out.step_changed = true;
            change_inf = std::max(change_inf, std::abs(pi - q));
            p(i) = q;
        }
        if (xt != x(i) + q && !std::isnan(q)) {
            out.point_changed = true;
        }
        x_trial(i) = xt;
    }
    out.point_changed = out.point_changed || out.step_changed;
    out.relative_change = out.step_changed && p_inf > 0.0 ? change_inf / p_inf : 0.0;
    return out;
}

namespace {

#if defined(HVEN_HAS_QP_KERNEL)
bool started_warm(const detail::KernelQpAnswer &a) {
    return a.solves > 0 && a.start == detail::kernel::StartKind::kWarm;
}

// One call of the active-set kernel: asked = optimal + inexact + infeasible + the refusals.
Index &kernel_refusal(detail::MainKernelCounts &count, detail::KernelQpRefusal why) {
    using Why = detail::KernelQpRefusal;
    switch (why) {
    case Why::kStopped:
        return count.refused_stopped;
    case Why::kIterationLimit:
    case Why::kSuperbasicLimit:
        return count.refused_limit;
    case Why::kInfeasibleUnproved:
    case Why::kProofRejected:
        return count.refused_unproved;
    case Why::kRankUndecided:
    case Why::kDescentUncertified:
    case Why::kSideOutOfReach:
    case Why::kFeasibilityUncertified:
        return count.refused_uncertified;
    case Why::kBasis:
        return count.refused_basis;
    case Why::kReading:
    case Why::kInexactRefused:
        return count.refused_inexact;
    case Why::kWorseThanZero:
        return count.refused_worse_than_zero;
    case Why::kWindowElsewhere:
    case Why::kCrossedBounds:
    case Why::kInvalidInput:
    case Why::kUnbounded:
    case Why::kKernelDefect:
    case Why::kNotFinite:
    case Why::kRepeatInfeasible:
    case Why::kNone:
    case Why::kCount:
        break;
    }
    return count.refused_other;
}

void count_kernel_call(detail::MainKernelCounts &count, const detail::KernelQpAnswer &a) {
    ++count.asked;
    count.warm += started_warm(a) ? 1 : 0;
    count.iterations += a.iterations;
    count.factorizations += a.factorizations;
    using detail::kernel::DescentSearch;
    count.descents_released += a.searched.released_held + a.searched.released_sides;
    // Also where the answer is taken: the test of an inexact answer does not ask for this.
    count.descent_left =
        a.search == DescentSearch::kSeenNotMade || a.search == DescentSearch::kGivenBack;
    count.descent_blocked = a.search == DescentSearch::kBlockedAtZero;
    count.descents_left += count.descent_left ? 1 : 0;
    count.descents_blocked += count.descent_blocked ? 1 : 0;
    if (!a.usable()) {
        ++kernel_refusal(count, a.refusal);
        return;
    }
    switch (a.solution.status) {
    case QpStatus::kOptimal:
        ++count.optimal;
        break;
    case QpStatus::kInfeasible:
        ++count.infeasible;
        if (a.window_cuts) {
            ++count.infeasible_in_window;
        }
        break;
    default:
        ++count.inexact;
        break;
    }
    if (a.against_zero == detail::ZeroComparison::kUnproved) {
        ++count.zero_unproved;
    }
}

#endif // HVEN_HAS_QP_KERNEL

// THE TRIAL'S BOX, COUNTED (sqp.box_projected_steps, sqp.box_projection_peak_change_eps).
void count_box_projection(ExperimentalCounters &xc, const detail::BoxProjectedStep &b) {
    if (!b.point_changed) {
        return;
    }
    ++detail::exp_slot(xc, detail::kExpSlotSqpBoxProjectedSteps);
    // In machine epsilons, rounded up; capped so the conversion cannot overflow (the change is
    // at most 1 from an iterate inside its box).
    const double units =
        std::ceil(std::min(b.relative_change, 1024.0) / std::numeric_limits<double>::epsilon());
    Index &peak = detail::exp_slot(xc, detail::kExpSlotSqpBoxProjectionPeakChangeEps);
    peak = std::max(peak, static_cast<Index>(units));
}

// A counter of kCounterLayerOnUse: it is written only once there is something to write.
Index &counter_on_use(ExperimentalCounters &xc, std::size_t slot) {
    detail::ExperimentalCounterAccess::mark_written(xc, slot);
    return detail::exp_slot(xc, slot);
}

} // namespace

// Under the stationarity: the variable, its residual s_j, the size S_j of the terms summed there,
// and rho_j = gamma_k S_j + 2u sum_k |H_jk x_k|, what double precision resolves of them (the second
// term with an exact Hessian only).
std::string detail::describe_failing_test(const FailingTest &in) {
    const SqpKkt &k = in.kkt;
    const ProblemScaling &sc = in.scaling;
    const double objf = sc.active ? sc.obj : 1.0;
    const Index n = in.x.size();
    const double tol = in.optimality_tol;

    if (!stationarity_within(k, tol)) {
        Index worst = -1;
        double s_worst = -1.0;
        for (Index j = 0; j < n; ++j) {
            const double bound_tol =
                in.bound_tol.size() == 0 ? in.feasibility_tol : in.bound_tol(j);
            const bool at_lower = in.x(j) - in.lower(j) <= bound_tol;
            const bool at_upper = in.upper(j) - in.x(j) <= bound_tol;
            const double g = k.grad_lag(j);
            const double s = at_lower && at_upper ? 0.0
                             : at_lower           ? std::max(0.0, -g)
                             : at_upper           ? std::max(0.0, g)
                                                  : std::abs(g);
            if (std::isfinite(s) && s > s_worst) {
                s_worst = s;
                worst = j;
            }
        }
        if (worst < 0) {
            return {};
        }
        double size = std::abs(in.ev.grad(worst));
        Index terms = 1;
        const auto add = [&](const SpMatRM &jac, const Vec &lambda) {
            for (Index i = 0; i < jac.outerSize(); ++i) {
                for (SpMatRM::InnerIterator it(jac, i); it; ++it) {
                    if (it.col() == worst && lambda(i) != 0.0) {
                        size += std::abs(it.value() * lambda(i));
                        ++terms;
                    }
                }
            }
        };
        add(in.ev.Je, in.lambda_e);
        add(in.ev.Ji, in.lambda_i);
        constexpr double u = 0x1p-53;
        const double ku = static_cast<double>(terms) * u;
        double rho = ku / (1.0 - ku) * size;
        if (in.hessian != nullptr) {
            double hx = 0.0; // the upper triangle
            for (Index i = 0; i < in.hessian->outerSize(); ++i) {
                for (SpMatRM::InnerIterator it(*in.hessian, i); it; ++it) {
                    if (it.row() == worst) {
                        hx += std::abs(it.value() * in.x(it.col()));
                    } else if (it.col() == worst) {
                        hx += std::abs(it.value() * in.x(it.row()));
                    }
                }
            }
            rho += 2.0 * u * hx;
        }
        const double unit = objf * in.d(worst);
        const double s = s_worst / unit;
        std::string out = fmt::format("the stationarity of variable {} is {:.3g} (optimality_tol "
                                      "{:.3g})",
                                      worst, s, tol);
        if (std::isfinite(size / unit)) {
            out += fmt::format(", a sum of terms of size {:.3g}", size / unit);
        }
        rho /= unit;
        if (std::isfinite(rho)) {
            out += fmt::format("; double precision resolves about {:.3g} there", rho);
            if (rho >= s) {
                out += ", so it cannot be decided at this scale: rescale the objective or raise "
                       "optimality_tol";
            }
        }
        return out;
    }

    // The rows and bounds, each violation in the caller's units.
    const auto row_factor = [&](const Vec &factors, Index i) {
        return sc.active ? factors(i) : 1.0;
    };
    double worst = 0.0;
    std::string what;
    // Of the named row, how much the rounding of the variables can change its value (row_rounding),
    // in the caller's units. Terms that the Jacobian does not show are not in it.
    double rho = 0.0;
    const auto offer = [&](double value, const char *kind, Index i) {
        if (std::isfinite(value) && value > worst) {
            worst = value;
            what = fmt::format("{} {}", kind, i);
            rho = 0.0;
            return true;
        }
        return false;
    };
    const Vec size = in.x.cwiseAbs();
    for (Index i = 0; i < in.ev.ce.size(); ++i) {
        const double r = row_factor(sc.eq_rows, i);
        if (offer(std::abs(in.ev.ce(i)) / r, "equality row", i)) {
            rho = detail::row_rounding(in.ev.Je, i, size) / r;
        }
    }
    for (Index i = 0; i < in.ev.ci.size(); ++i) {
        const double r = row_factor(sc.ineq_rows, i);
        if (offer(in.ev.ci(i) / r, "inequality row", i)) {
            rho = detail::row_rounding(in.ev.Ji, i, size) / r;
        }
    }
    for (Index j = 0; j < n; ++j) {
        offer(std::max(in.lower(j) - in.x(j), in.x(j) - in.upper(j)) * in.d(j),
              "the bounds of variable", j);
    }
    if (worst > in.feasibility_tol) {
        std::string out = fmt::format("{} is violated by {:.3g} (feasibility_tol {:.3g})", what,
                                      worst, in.feasibility_tol);
        if (rho > 0.0 && std::isfinite(rho)) {
            out += fmt::format(
                "; the rounding of the variables alone can change it by about {:.3g}", rho);
            if (rho >= worst) {
                out += ", so it cannot be decided at this scale: rescale the row or raise "
                       "feasibility_tol";
            }
        }
        return out;
    }
    worst = 0.0;
    what.clear();
    for (Index i = 0; i < in.ev.ci.size(); ++i) {
        offer(std::abs(in.lambda_i(i)) * std::max(0.0, -in.ev.ci(i)) / objf, "inequality row", i);
    }
    for (Index j = 0; j < k.bound_products.size(); ++j) {
        offer(k.bound_products(j) / objf, "a bound of variable", j);
    }
    if (!(k.complementarity <= tol)) {
        return what.empty() ? std::string()
                            : fmt::format("the price times the slack of {} is {:.3g} "
                                          "(optimality_tol {:.3g})",
                                          what, worst, tol);
    }
    worst = 0.0;
    what.clear();
    for (Index i = 0; i < in.ev.ci.size(); ++i) {
        offer(-in.lambda_i(i) * row_factor(sc.ineq_rows, i) / objf, "inequality row", i);
    }
    return what.empty()
               ? std::string()
               : fmt::format("the multiplier of {} has the wrong sign, {:.3g}", what, -worst);
}

bool detail::sqp_exit_is_labelable(SolveStatus status, StopReason reason) {
    if (status == SolveStatus::kNumericalError) {
        return reason == StopReason::kSubproblemFailure ||
               reason == StopReason::kRestorationRefused ||
               reason == StopReason::kRestorationFailed ||
               reason == StopReason::kRestorationNoClaim;
    }
    return status == SolveStatus::kStalled &&
           (reason == StopReason::kSubproblemIterationLimit ||
            reason == StopReason::kTrustRegionFloor || reason == StopReason::kRestorationStalled ||
            reason == StopReason::kCallerStationarityStalled);
}

SqpTerminationOptions detail::effective_acceptable_tolerances(const SqpOptions &opts) {
    SqpTerminationOptions t = opts.termination;
    t.acceptable_stationarity_tol =
        std::max(t.acceptable_stationarity_tol, opts.common.optimality_tol);
    t.acceptable_equality_tol = std::max(t.acceptable_equality_tol, opts.common.feasibility_tol);
    t.acceptable_inequality_tol =
        std::max(t.acceptable_inequality_tol, opts.common.feasibility_tol);
    t.acceptable_complementarity_tol =
        std::max(t.acceptable_complementarity_tol, opts.common.optimality_tol);
    return t;
}

bool detail::sqp_point_acceptable(const SqpKkt &kkt, double feasibility_e, double feasibility_i,
                                  const SqpTerminationOptions &t) {
    // Each comparison in the negation-safe form: a NaN reading fails it.
    return kkt.finite && kkt.stationarity <= t.acceptable_stationarity_tol &&
           kkt.complementarity <= t.acceptable_complementarity_tol &&
           dual_sign_within(kkt, t.acceptable_stationarity_tol) &&
           feasibility_e <= t.acceptable_equality_tol &&
           feasibility_i <= t.acceptable_inequality_tol;
}

bool detail::ssn_exit_is_a_usable_step(const SsnResult &res, double fb_tol) {
    if (res.escape_reason != SsnEscape::kNone || res.status != QpStatus::kOptimal) {
        return false;
    }
    if (res.x.size() == 0 || !res.x.allFinite()) {
        return false;
    }
    return res.tr_violation <= kSsnTrViolationFactor * fb_tol;
}

QpSolution detail::ssn_result_to_qp_solution(const SsnResult &res,
                                             const QpExperimental &experimental) {
    QpSolution qs;
    // The answer's experimental counters, activated as every QP solve's store is (the SSN tier
    // writes none of them: a written counter reads 0).
    activate_experimental_counters(qs.counters.diagnostics.experimental, experimental);
    qs.status = QpStatus::kOptimal;
    qs.x = res.x;
    qs.lambda_e = res.lambda_e;
    qs.lambda_i = res.lambda_i;
    qs.z = res.z;
    qs.bound_state = res.bound_state;
    qs.ineq_active = res.ineq_active;
    qs.tr_active = res.tr_active;
    qs.counters.factorizations = res.factorizations;
    qs.counters.symbolic_analyses = res.symbolic_analyses;
    qs.counters.diagnostics.symbolic_analysis_reuses = res.symbolic_analysis_reuses;
    qs.counters.diagnostics.dense_platform_retakes = res.dense_platform_retakes;
    qs.counters.diagnostics.dense_flagged_factorizations = res.dense_flagged_factorizations;
    qs.counters.dense_factorizations = res.dense_factorizations;
    qs.counters.diagnostics.dense_singular_refactors = res.dense_singular_refactors;
    qs.counters.diagnostics.dense_shifted_solve_refusals = res.dense_shifted_solve_refusals;
    qs.counters.diagnostics.dense_solve_residual_refusals = res.dense_solve_residual_refusals;
    qs.second_order = res.second_order; // the engine's report, verbatim
    return qs;
}

void detail::sweep_negative_face_prices(Vec &lambda_i, SsnCounters &counters) {
    for (Index j = 0; j < lambda_i.size(); ++j) {
        if (lambda_i(j) < 0.0) {
            counters.ssn_sign_sweep_max = std::max(counters.ssn_sign_sweep_max, -lambda_i(j));
            lambda_i(j) = 0.0;
            ++counters.ssn_sign_swept;
        }
    }
}

Vec detail::project_seeded_bound_prices(const Vec &z, const std::vector<BoundState> &bound_state,
                                        const QpProblem &qp) {
    // A price the downstream contract cannot carry -- wrong-signed for the side the
    // seed reports active, or pricing a side this QP has no row for -- is projected to
    // 0, the dual-feasible value nearest it.
    const Index n = qp.n();
    Vec out = z;
    if (out.size() != n) {
        return out; // the consumer's own size check refuses or cold-starts it
    }
    const bool hinted = static_cast<Index>(bound_state.size()) == n;
    for (Index j = 0; j < n; ++j) {
        const double zj = out(j);
        if (zj == 0.0) {
            continue;
        }
        const bool prices_lower = zj > 0.0;
        bool keep = prices_lower ? qp.has_lower(j) : qp.has_upper(j);
        if (hinted) {
            const BoundState bs = bound_state[static_cast<std::size_t>(j)];
            if ((bs == BoundState::kAtLower && !prices_lower) ||
                (bs == BoundState::kAtUpper && prices_lower)) {
                keep = false;
            }
        }
        if (!keep) {
            out(j) = 0.0;
        }
    }
    return out;
}

SsnStart detail::ssn_start_from_qp_seed(const QpSolution *seed, const QpProblem &qp) {
    SsnStart start;
    if (seed == nullptr) {
        return start;
    }
    // A BLOCK WITH A NON-FINITE ENTRY IS LEFT EMPTY -- a cold block, as a missized one is
    // cold at the engine (SsnEngine::solve refuses a non-finite start block): the seed can be a
    // failed answer, and a failure route may carry whatever its kernel left.
    const auto finite_or_cold = [](const Vec &v) { return v.allFinite() ? v : Vec(); };
    start.lambda_e = finite_or_cold(seed->lambda_e);
    start.lambda_i = finite_or_cold(seed->lambda_i);
    start.activity_hint.ineq = seed->ineq_active;
    start.activity_hint.bounds = seed->bound_state;
    // THE SIGN OF A SEEDED PRICE IS READ UNDER THE SEED'S OWN WORKING SET (see the
    // declaration's note); the rule is the one shared bound-price projection.
    start.z = finite_or_cold(project_seeded_bound_prices(seed->z, seed->bound_state, qp));
    return start;
}

// THE DISPROVED ENTRY'S SEED -- rung A's certified solution, in the
// tier's own currency. `certified` is `certified_feasibility_fallback`'s return on
// the DISPROVED arm, i.e. `elastic_project(..., carry_multipliers=true)`: already
// projected out of the elastic space (the `ns` slack columns dropped) and carrying
// the original subproblem's multipliers.
//
// THE DUAL BLOCKS ONLY (the same rule the engine's
// cross-major carry obeys at the seed selection below): a new major is a new
// linearization in a new step space and `IpqpBox` re-centres the window at every
// entry, so `x`, `s` and `zeta` are zeroed rather than carried.
//
// kBaseWarm is the grade a signed bound price alone buys -- `build_ipqp_staged_seed`
// assigns the same grade on the same evidence -- and `mu` is ABSENT (0.0): the walk
// has no barrier parameter to hand over, so the 5.3 clamp reads the measured floor.
IpqpSeed detail::build_ipqp_disproval_seed(const QpSolution &certified, const QpProblem &qp) {
    const Index n = qp.n();
    const Index me = qp.me();
    const Index mi = qp.mi();
    IpqpSeed seed;
    seed.x = Vec::Zero(n);
    seed.s = Vec::Zero(mi);
    seed.zeta = Vec::Zero(n);
    seed.lambda_e = certified.lambda_e;
    seed.lambda_i = certified.lambda_i;
    // The signed price split the base-warm grade is named for. `elastic_project`
    // has already forced a TR-pinned index's price to 0, which is what the next
    // major wants: that price belonged to THIS major's window.
    //
    // THE SPLIT READS THE SAME PROJECTION THE SSN START DOES: the walk keeps a
    // wrong-signed price on a bound still in its working set (within optimality_tol, or
    // of any size at a capped exit), and `elastic_project` carries z and bound_state
    // through, so a bare sign split would turn a kAtLower variable's z < 0 into an
    // upper-bound multiplier -- on a variable that may have no upper bound at all.
    if (certified.z.size() == n) {
        const Vec z = project_seeded_bound_prices(certified.z, certified.bound_state, qp);
        seed.zl = z.cwiseMax(0.0);
        seed.zu = (-z).cwiseMax(0.0);
    } else {
        seed.zl = Vec::Zero(n);
        seed.zu = Vec::Zero(n);
    }
    seed.lambda_est_e = Vec::Zero(me);
    seed.lambda_est_i = Vec::Zero(mi);
    seed.mu = 0.0;
    seed.grade = IpqpRestartGrade::kBaseWarm;
    return seed;
}

double detail::ssn_fb_tol_for(double kkt_tol, double feas_tol) {
    return ssn_fb_tol_from_kkt_tol(std::min(kkt_tol, feas_tol));
}

void detail::charge_ssn_subproblem_cost(SqpCounters &total, const SsnResult &res) {
    total.factorizations += res.factorizations;
    total.symbolic_analyses += res.symbolic_analyses;
    total.diagnostics.dense_platform_retakes += res.dense_platform_retakes;
    total.diagnostics.dense_flagged_factorizations += res.dense_flagged_factorizations;
    total.dense_factorizations += res.dense_factorizations;
    total.diagnostics.dense_singular_refactors += res.dense_singular_refactors;
    total.diagnostics.dense_shifted_solve_refusals += res.dense_shifted_solve_refusals;
    total.dense_solve_residual_refusals += res.dense_solve_residual_refusals;
}

void detail::charge_refused_face_refinement(SqpCounters &total, const QpSolution &refined,
                                            Index &ssn_budget_charge) {
    total.factorizations += refined.counters.factorizations;
    total.diagnostics.eqp_refine_steps += refined.counters.diagnostics.eqp_refine_steps;
    // THE EQP-REFINEMENT COUNTER GROUP a refine_on_face call can spend (solver_counters.h): the
    // EQP-site residual check's cost and verdict, and the unregularized polish's
    // steps. The terminal-polish fields are structurally 0 here -- no walk runs.
    total.diagnostics.eqp_refine_iters += refined.counters.diagnostics.eqp_refine_iters;
    total.diagnostics.eqp_residual_refusals += refined.counters.diagnostics.eqp_residual_refusals;
    total.diagnostics.eqp_row_drift_refusals += refined.counters.diagnostics.eqp_row_drift_refusals;
    total.diagnostics.optimal_row_gray_exits += refined.counters.diagnostics.optimal_row_gray_exits;
    total.diagnostics.sparse_scaled_retakes += refined.counters.diagnostics.sparse_scaled_retakes;
    total.diagnostics.sparse_matched_retakes += refined.counters.diagnostics.sparse_matched_retakes;
    total.diagnostics.sparse_retake_refusals += refined.counters.diagnostics.sparse_retake_refusals;
    total.diagnostics.eqp_polish_steps += refined.counters.diagnostics.eqp_polish_steps;
    total.diagnostics.dense_platform_retakes += refined.counters.diagnostics.dense_platform_retakes;
    total.diagnostics.dense_flagged_factorizations +=
        refined.counters.diagnostics.dense_flagged_factorizations;
    total.dense_factorizations += refined.counters.dense_factorizations;
    total.diagnostics.dense_singular_refactors +=
        refined.counters.diagnostics.dense_singular_refactors;
    total.diagnostics.dense_shifted_solve_refusals +=
        refined.counters.diagnostics.dense_shifted_solve_refusals;
    // The face's certificate reading, which no answer carries on this path.
    detail::accumulate_terminal_certificate_counters(total.diagnostics.terminal_certificate,
                                                     refined.counters);
    total.diagnostics.ssn.ssn_refine_factorizations += refined.counters.factorizations;
    ++total.diagnostics.ssn.ssn_refine_refused;
    ssn_budget_charge += refined.counters.factorizations;
}

// The six fields share their names on both sides of the fold, so a rename on either side fails
// to compile here.
#define HVEN_CYCLE_PROOF_FOLD(X)                                                                   \
    X(perturb_activations)                                                                         \
    X(perturb_resets)                                                                              \
    X(perturb_resumes)                                                                             \
    X(cycle_events)                                                                                \
    X(cycle_stops)                                                                                 \
    X(point_memory_holds)

void detail::accumulate_qp_counters(SqpCounters &total, const QpCounters &one) {
    total.qp_minor_iters += one.minor_iters;
    total.factorizations += one.factorizations;
    total.dense_factorizations += one.dense_factorizations;
    total.symbolic_analyses += one.symbolic_analyses;
    SqpDiagnosticCounters &sum = total.diagnostics;
    const QpDiagnosticCounters &d = one.diagnostics;
    total.dense_solve_residual_refusals += d.dense_solve_residual_refusals;
    sum.eqp_refine_steps += d.eqp_refine_steps;
    sum.border_refine_steps += d.border_refine_steps;
    sum.eqp_refine_iters += d.eqp_refine_iters;
    sum.eqp_residual_refusals += d.eqp_residual_refusals;
    sum.eqp_row_drift_refusals += d.eqp_row_drift_refusals;
    sum.converged_refinement_arms += d.converged_refinement_arms;
    sum.optimal_row_gray_exits += d.optimal_row_gray_exits;
    sum.sparse_scaled_retakes += d.sparse_scaled_retakes;
    sum.sparse_matched_retakes += d.sparse_matched_retakes;
    sum.sparse_retake_refusals += d.sparse_retake_refusals;
    sum.eqp_polish_steps += d.eqp_polish_steps;
    sum.dense_platform_retakes += d.dense_platform_retakes;
    sum.dense_flagged_factorizations += d.dense_flagged_factorizations;
    sum.dense_singular_refactors += d.dense_singular_refactors;
    sum.dense_shifted_solve_refusals += d.dense_shifted_solve_refusals;
    sum.dense_shifted_k0_fallbacks += d.dense_shifted_k0_fallbacks;
    sum.dense_shifted_terminations += d.dense_shifted_terminations;
    sum.terminal_polish_solves += d.terminal_polish_solves;
    sum.terminal_polish_rejected += d.terminal_polish_rejected;
    sum.terminal_polish_adopted += d.terminal_polish_adopted;
    sum.verdict_refine_steps += d.verdict_refine_steps;
    sum.suspect_escalations += d.suspect_escalations;
    sum.inertia_suspect_verdicts += d.inertia_suspect_verdicts;
    sum.inertia_wrong_verdicts += d.inertia_wrong_verdicts;
    sum.experimental += d.experimental;
    accumulate_cycle_proof_counters(sum, one);
    accumulate_terminal_certificate_counters(sum.terminal_certificate, one);
}

void detail::accumulate_cycle_proof_counters(SqpDiagnosticCounters &total, const QpCounters &one) {
#define HVEN_CYCLE_PROOF_SUM(f) total.f += one.diagnostics.f;
    HVEN_CYCLE_PROOF_FOLD(HVEN_CYCLE_PROOF_SUM)
#undef HVEN_CYCLE_PROOF_SUM
}

void detail::accumulate_cycle_proof_counters(SqpDiagnosticCounters &total,
                                             const SqpDiagnosticCounters &one) {
#define HVEN_CYCLE_PROOF_SUM(f) total.f += one.f;
    HVEN_CYCLE_PROOF_FOLD(HVEN_CYCLE_PROOF_SUM)
#undef HVEN_CYCLE_PROOF_SUM
}
#undef HVEN_CYCLE_PROOF_FOLD

void detail::accumulate_terminal_certificate_counters(TerminalCertificateCounters &total,
                                                      const QpCounters &one) {
#define HVEN_TERMINAL_CERTIFICATE_SUM(f, absent, doc)                                              \
    total.f += one.diagnostics.terminal_certificate.f;
    HVEN_TERMINAL_CERTIFICATE_COUNTERS_FIELDS(HVEN_TERMINAL_CERTIFICATE_SUM)
#undef HVEN_TERMINAL_CERTIFICATE_SUM
}

void detail::accumulate_terminal_certificate_counters(TerminalCertificateCounters &total,
                                                      const TerminalCertificateCounters &one) {
#define HVEN_TERMINAL_CERTIFICATE_SUM(f, absent, doc) total.f += one.f;
    HVEN_TERMINAL_CERTIFICATE_COUNTERS_FIELDS(HVEN_TERMINAL_CERTIFICATE_SUM)
#undef HVEN_TERMINAL_CERTIFICATE_SUM
}

void detail::fold_terminal_certificate_counters(QpCounters &dst, const QpCounters &one) {
#define HVEN_TERMINAL_CERTIFICATE_SUM(f, absent, doc)                                              \
    dst.diagnostics.terminal_certificate.f += one.diagnostics.terminal_certificate.f;
    HVEN_TERMINAL_CERTIFICATE_COUNTERS_FIELDS(HVEN_TERMINAL_CERTIFICATE_SUM)
#undef HVEN_TERMINAL_CERTIFICATE_SUM
}

void detail::accumulate_ssn_counters(SsnCounters &total, const SsnCounters &one) {
    total.ssn_iters += one.ssn_iters;
    total.ssn_bulk_flips += one.ssn_bulk_flips;
    total.ssn_backtracks += one.ssn_backtracks;
    total.ssn_prox_updates += one.ssn_prox_updates;
    total.ssn_escapes += one.ssn_escapes;
    total.ssn_refinements += one.ssn_refinements;
    total.ssn_refine_refused += one.ssn_refine_refused;
    // The two instrument-counter pairs are driver-scale for exactly the
    // reason the refinement pair is, and are folded here for the same reason:
    // no SsnResult ever carries a nonzero one, so these lines are inert on
    // the per-subproblem call and correct on the restoration fold.
    total.ssn_refine_factorizations += one.ssn_refine_factorizations;
    total.ssn_refine_neg_duals += one.ssn_refine_neg_duals;
    // The escape-reason census. Five of the six sum from the engine's own
    // writes; `ssn_escape_gate_refused` is driver-scale and is summed here for
    // the same reason the refinement pair above is.
    total.ssn_escape_budget += one.ssn_escape_budget;
    total.ssn_escape_singular += one.ssn_escape_singular;
    total.ssn_escape_no_contraction += one.ssn_escape_no_contraction;
    total.ssn_escape_infeasible_suspect += one.ssn_escape_infeasible_suspect;
    total.ssn_escape_indefinite += one.ssn_escape_indefinite;
    total.ssn_escape_gate_refused += one.ssn_escape_gate_refused;
    total.ssn_uncertain_peak = std::max(total.ssn_uncertain_peak, one.ssn_uncertain_peak);
    // THE SIGN SWEEP. The count SUMS like the instruments above it; the magnitude is a
    // PEAK and folds like `ssn_uncertain_peak` beside it.
    total.ssn_sign_swept += one.ssn_sign_swept;
    total.ssn_sign_sweep_max = std::max(total.ssn_sign_sweep_max, one.ssn_sign_sweep_max);
}

// ---------------------------------------------------------------------------
// THE INTERIOR-POINT TIER'S SEAM FUNCTIONS -- one for one with the SSN set
// above and in the same order (spec section 9).
// ---------------------------------------------------------------------------

// `ssn_exit_is_a_usable_step`'s counterpart. NO TRUST-REGION RE-CHECK: `IpqpBox` is a HARD
// box no iterate leaves. NEVER READS `status` -- a downgraded certificate reports
// kNumericalError at `escape_reason == kNone` and is usable (spec section 2.3 item 1).
bool detail::ipqp_exit_is_a_usable_step(const IpqpResult &res, const QpOptions &opts,
                                        const IpqpOptions &iopts) {
    // A refused exit (the answer guard, admit_ipqp_answer) is no step, whatever it escaped by.
    if (res.declined_pinned || res.answer_refused) {
        return false;
    }
    // TWO EXITS LEAVE A CONVERGED ITERATE: no escape (a DOWNGRADED certificate is not one),
    // and kBudget where the final inertia read was refused -- that one by `read == 3` AND
    // the residuals, never by the escape alone.
    const bool budget_refused_the_final_read =
        res.escape_reason == IpqpEscape::kBudget && res.counters.ipqp_final_inertia_read == 3 &&
        res.certificate_downgraded && ipqp_residuals_meet_target(res.residuals, opts, iopts);
    if (res.escape_reason != IpqpEscape::kNone && !budget_refused_the_final_read) {
        return false;
    }
    if (res.x.size() == 0 || !res.x.allFinite()) {
        return false;
    }
    return res.lambda_e.allFinite() && res.lambda_i.allFinite() && res.z.allFinite();
}

// THE TWO HAND-OFF GUARDS HAVE INTERNAL LINKAGE, and the reason is a defect this block
// carried silently until a sweep found it.
// Both had EXTERNAL linkage and NO declaration anywhere in the tree -- the header names
// `assert_ssn_warm_grade_window` only in a comment -- and nothing warned, because this project
// enables neither `-Wmissing-prototypes` nor `-Wmissing-declarations`. Each has exactly ONE
// caller, and both callers are in this TU.
//
// The rule cut (d) settles them under is ONE OWNING TU -> INTERNAL LINKAGE; A NECESSARY
// CROSS-TU DEPENDENCY -> A PRIVATE DECLARATION. These two are the first case, so they stay
// here and stop exporting a name no one may link against. They are deliberately NOT moved:
// cut (d) moves the elastic ladder and the certified fallback, and neither of these guards is
// reachable from either.
//
// This block lands as its OWN commit, ahead of the TU split, because the split's claim is that
// exactly ONE symbol changes linkage. Folding these two into it would make that claim false and
// would put a second linkage variable inside a veto-grade measurement.
namespace {

// THE SECOND HAND-OFF GUARD, AND THE ONE THAT CAN ACTUALLY FAIL: the SSN warm grade must
// run in the TIER'S window, and dropping `SsnStart::box_center` would silently recentre it
// on `start.x`. The radius is compared through the tier's own resolution, not the sentinel.
void assert_ssn_warm_grade_window(const IpqpResult &res, const SsnStart &start,
                                  const QpSolveOverrides &overrides, const QpOptions &opts) {
    const double radius = ipqp_effective_tr_radius(opts, overrides);
    const bool centre_held = start.box_center.has_value() &&
                             start.box_center->size() == res.box.centre.size() &&
                             (start.box_center->array() == res.box.centre.array()).all();
    if (!centre_held || radius != res.box.radius) {
        throw std::invalid_argument(fmt::format(
            "SqpSolver: the SSN warm grade would run in a different window than the IPQP tier "
            "did (centre supplied: {}, radius {} vs the tier's {}) -- section 2.3 item 4 grades "
            "SSN from the tier's (x, lambda) IN THE TIER'S OWN WINDOW, which is the clamp-centred "
            "one QpEngine::refine_on_face also gates against; without SsnStart::box_center the "
            "window would silently recentre on the iterate",
            start.box_center.has_value(), radius, res.box.radius));
    }
    // The tier's iterate, or a cold primal when that iterate is not finite (the SSN engine
    // refuses a non-finite start block; route_through_ssn_warm_grade leaves it empty then).
    const bool cold_for_nonfinite = start.x.size() == 0 && !res.x.allFinite();
    if (!cold_for_nonfinite &&
        (start.x.size() != res.x.size() || !(start.x.array() == res.x.array()).all())) {
        throw std::invalid_argument(
            "SqpSolver: the SSN warm grade's start is not the tier's iterate -- section 2.3 item "
            "4 grades SSN from (x, lambda), and the primal half is the acquisition the tier just "
            "paid for");
    }
}

// THE HAND-OFF ASSERTION: the tier's window must be the one
// `refine_on_face` gates against -- a warm iterate lives INSIDE `IpqpBox` and never redefines
// its centre. Inert while `out.box` is not seed-aware.
void assert_ipqp_hand_off_window(const IpqpBox &driver_box, const IpqpResult &res) {
    const bool same_shape = res.box.centre.size() == driver_box.centre.size() &&
                            res.box.lo_eff.size() == driver_box.lo_eff.size() &&
                            res.box.up_eff.size() == driver_box.up_eff.size();
    const bool same_window = same_shape && res.box.radius == driver_box.radius &&
                             (res.box.centre.array() == driver_box.centre.array()).all() &&
                             (res.box.lo_eff.array() == driver_box.lo_eff.array()).all() &&
                             (res.box.up_eff.array() == driver_box.up_eff.array()).all();
    if (!same_window) {
        throw std::invalid_argument(fmt::format(
            "SqpSolver: the IPQP tier's window is not the one refine_on_face will gate against "
            "(radius {} vs {}, centre length {} vs {}) -- IpqpBox's centre is clamp(0, l, u) and "
            "a warm iterate lives INSIDE that box, so IpqpSeed::x may never redefine it (see "
            "IpqpBox's contract and QpEngine::refine_on_face's public-API precondition)",
            res.box.radius, driver_box.radius, res.box.centre.size(), driver_box.centre.size()));
    }
}

} // namespace

// `ssn_result_to_qp_solution`'s counterpart, field for field. `status` IS FORCED TO kOptimal
// as the SSN mapping forces it: the caller has already judged the exit usable, and the
// routing reads `IpqpResult::certificate_downgraded`, never the tier's own `status`.
QpSolution detail::ipqp_result_to_qp_solution(const IpqpResult &res,
                                              const QpExperimental &experimental) {
    QpSolution qs;
    // As ssn_result_to_qp_solution: activated, never written by the IPQP tier.
    activate_experimental_counters(qs.counters.diagnostics.experimental, experimental);
    qs.status = QpStatus::kOptimal;
    qs.x = res.x;
    qs.lambda_e = res.lambda_e;
    qs.lambda_i = res.lambda_i;
    qs.z = res.z;
    qs.bound_state = res.bound_state;
    qs.ineq_active = res.ineq_active;
    qs.tr_active = res.tr_active;
    qs.counters.factorizations = res.counters.ipqp_factorizations;
    qs.counters.symbolic_analyses = res.counters.ipqp_symbolic_analyses;
    qs.counters.diagnostics.dense_platform_retakes = res.dense_platform_retakes;
    qs.counters.diagnostics.dense_flagged_factorizations = res.dense_flagged_factorizations;
    qs.counters.dense_factorizations = res.dense_factorizations;
    qs.counters.diagnostics.dense_singular_refactors = res.dense_singular_refactors;
    qs.counters.diagnostics.dense_solve_residual_refusals = res.dense_solve_residual_refusals;
    qs.second_order = res.second_order; // the engine's report, verbatim
    return qs;
}

// `charge_ssn_subproblem_cost`'s counterpart, for the path where the tier's own answer is
// ABANDONED and its costs would reach no accumulation site. On the adopted path the same two
// fields travel inside `ipqp_result_to_qp_solution`, so this charges once and never doubles.
void detail::charge_ipqp_subproblem_cost(SqpCounters &total, const IpqpResult &res) {
    total.factorizations += res.counters.ipqp_factorizations;
    total.symbolic_analyses += res.counters.ipqp_symbolic_analyses;
    total.diagnostics.dense_platform_retakes += res.dense_platform_retakes;
    total.diagnostics.dense_flagged_factorizations += res.dense_flagged_factorizations;
    total.dense_factorizations += res.dense_factorizations;
    total.diagnostics.dense_singular_refactors += res.dense_singular_refactors;
    total.dense_solve_residual_refusals += res.dense_solve_residual_refusals;
}

namespace {

// THE SUBPROBLEM SCREEN (defined beside subproblem_data_finite below): what a QP engine refuses
// at its entry, checked on the problem the kernel is actually handed, and the failed answer a
// refused problem takes instead of a kernel call.
bool subproblem_admissible(const QpProblem &qp, detail::QnLiftBridge *qn,
                           detail::InnerPlace lift_place, detail::InnerFailures *failures);
QpSolution screened_subproblem_failure(const QpProblem &qp);

// THE EVIDENCE-PLACED FIRST RUNG, WITH TWO CAPS: the FIRED block's multiplier norm places the
// first rung, FLOORED at today's start and capped by the escalation headroom and the
// dual-regularization safety margin -- sqp_solver.h's THE PLACEMENT BOUND has the rule.
double elastic_initial_rho(const ElasticSeedSource &seed, double dual_mu, Index headroom_rungs,
                           bool &ceiling_hit) {
    ceiling_hit = false;
    if (seed.evidence == nullptr || !seed.evidence->fired ||
        !std::isfinite(seed.evidence->dual_norm_start)) {
        return kElasticRhoInit;
    }
    const double priced = std::max(kElasticRhoInit, seed.evidence->dual_norm_start);
    double cap = kElasticRhoMax;
    for (Index k = 0; k < headroom_rungs; ++k) {
        cap /= kElasticRhoFactor;
    }
    // A dual_mu of zero or worse prices nothing -- the walk's misfire is proportional to the
    // product, so no product means no cap, and the headroom one still stands.
    if (std::isfinite(dual_mu) && dual_mu > 0.0) {
        cap = std::min(cap, kElasticRhoDualMuSafety / dual_mu);
    }
    // THE FLOOR OUTRANKS BOTH CAPS: a cap below kElasticRhoInit would enter the ladder cheaper
    // than the unseeded ladder's own start, which the floor exists to forbid.
    const double rho_0 = std::max(kElasticRhoInit, std::min(priced, cap));
    // CLAMPED IS READ OFF THE RESULT, NOT OFF THE CAP: at dual_mu >= 1e-4 the
    // margin's cap sits BELOW the floor, the floor wins, and `priced > cap` would report a clamp
    // on a placement that is exactly the unseeded ladder's own.
    ceiling_hit = rho_0 < priced;
    return rho_0;
}

// THE EVIDENCE ARM'S SEED: a WORKING SET, not a point. Which rows and bounds are TIGHT at the
// least-infeasible iterate by the RATIO rule on that iterate's own duals, and
// which slack columns start CLOSED because their row is no longer violated there.
QpSolution elastic_evidence_seed(const ElasticQp &e, const QpProblem &qp,
                                 const IpqpInfeasibilityEvidence &ev, const SqpOptions &opts) {
    const Index n = e.n_orig;
    const Index me = qp.me();
    const Index mi = qp.mi();
    QpSolution s;
    s.status = QpStatus::kOptimal;
    // THE PRIMAL IS ZEROED, exactly as in elastic_seed: it is the engine's window CENTRE, and in
    // step variables that centre is p = 0. Everything this function carries is the WORKING SET.
    s.x = Vec::Zero(e.qp.n());
    s.bound_state.assign(static_cast<std::size_t>(e.qp.n()), BoundState::kFree);
    s.ineq_active.assign(static_cast<std::size_t>(mi), false);
    // A BLOCK THAT NEVER FIRED IS NOT EVIDENCE, however its fields are sized: no hint at all,
    // which with elastic_initial_rho's own floor makes a non-fired arm the unseeded ladder exactly.
    if (!ev.fired || ev.least_infeasible_x.size() != n) {
        return s;
    }
    const Vec &x = ev.least_infeasible_x;
    // THE STATED FALLBACK, not a gap: without the duals the ratio rule cannot be applied, so
    // activity is GEOMETRIC -- distance against feas_tol. On a row that distance is the TRUE
    // residual, negative and so always active, where the ratio arm reads the barrier slack.
    const bool have_duals = ev.least_infeasible_s.size() == mi &&
                            ev.least_infeasible_lambda_i.size() == mi &&
                            ev.least_infeasible_zl.size() == n &&
                            ev.least_infeasible_zu.size() == n && ev.least_infeasible_mu > 0.0;
    const double kappa = opts.advanced.ipqp.face_ratio_threshold;
    const double mu = std::max(ev.least_infeasible_mu, 0.0);
    // Spec 2.3 item 2, three-way and never forced: a pair whose members are both tiny is
    // UNCERTAIN, and an uncertain index is simply left OUT of the seed's working set.
    auto tight = [&](double distance, double dual) {
        return have_duals ? (distance < kappa * dual && dual > mu)
                          : distance <= opts.common.feasibility_tol;
    };

    const Vec eq_resid = me > 0 ? Vec(qp.be - qp.Ae * x) : Vec(0);
    const Vec iq_slack = mi > 0 ? Vec(qp.bi - qp.Ai * x) : Vec(0);
    for (Index j = 0; j < mi; ++j) {
        const double distance = have_duals ? ev.least_infeasible_s(j) : iq_slack(j);
        const double dual = have_duals ? ev.least_infeasible_lambda_i(j) : 0.0;
        s.ineq_active[static_cast<std::size_t>(j)] = tight(distance, dual);
    }
    // THE EFFECTIVE BOX, never the original bounds: zl/zu are the multipliers of the
    // WINDOW-CLAMPED bounds the escaped solve actually carried, and `e.qp`'s own original block
    // IS that same clamp -- so a variable pressed on a trust-region face is seen, not skipped.
    for (Index i = 0; i < n; ++i) {
        const double lo_eff = e.qp.lower(i);
        const double up_eff = e.qp.upper(i);
        const bool at_lo = std::isfinite(lo_eff) &&
                           tight(x(i) - lo_eff, have_duals ? ev.least_infeasible_zl(i) : 0.0);
        const bool at_up = std::isfinite(up_eff) &&
                           tight(up_eff - x(i), have_duals ? ev.least_infeasible_zu(i) : 0.0);
        const auto u = static_cast<std::size_t>(i);
        if (at_lo && at_up) {
            s.bound_state[u] = BoundState::kFixed;
        } else if (at_lo) {
            s.bound_state[u] = BoundState::kAtLower;
        } else if (at_up) {
            s.bound_state[u] = BoundState::kAtUpper;
        }
    }

    // THE SLACK COLUMNS, the one thing no failed-solve seed can say: a row RELAXED at p_ref
    // (build_elastic_subproblem's own point) may be satisfied at THIS one, and its slack then
    // starts CLOSED at its lower bound instead of free. Geometric by nature -- there is no dual.
    for (Index k = 0; k < me; ++k) {
        if (e.eq_slack[static_cast<std::size_t>(k)] != kNoSlack &&
            std::abs(eq_resid(k)) <= opts.common.feasibility_tol) {
            s.bound_state[static_cast<std::size_t>(e.eq_slack[static_cast<std::size_t>(k)])] =
                BoundState::kAtLower;
        }
    }
    for (Index j = 0; j < mi; ++j) {
        if (e.ineq_slack[static_cast<std::size_t>(j)] != kNoSlack &&
            iq_slack(j) >= -opts.common.feasibility_tol) {
            s.bound_state[static_cast<std::size_t>(e.ineq_slack[static_cast<std::size_t>(j)])] =
                BoundState::kAtLower;
        }
    }
    return s;
}

/// @brief The WALK's own exit, in the trace's alphabet (the map is stated at
/// `QpModeTraceEvent`): the walk has no successor kernel, so every non-optimal
/// exit is an escape rather than a route.
QpTraceOutcome trace_outcome_of(QpStatus status) {
    return status == QpStatus::kOptimal ? QpTraceOutcome::kOptimal : QpTraceOutcome::kEscaped;
}

/// @brief THE FREE EMIT, for the two kernel call sites that live in
/// free functions and so have no `SqpSolver::emit_trace_qp_mode` to reach.
///
/// The null check is HERE, once, so a caller with no sink pays one predictable
/// branch and no event construction -- the same shape the driver's member has.
void emit_qp_mode_line(TraceSink *sink, QpTraceMode mode, QpTraceOutcome outcome,
                       QpTraceModeSite site, Index iters) {
    if (sink == nullptr) {
        return;
    }
    QpModeTraceEvent mev;
    mev.mode = mode;
    mev.outcome = outcome;
    mev.iters = iters;
    mev.site = site;
    sink->on_qp_mode(mev);
}

// THE TIER-SOLVED RUNG. One elastic rung, solved by the interior-point kernel
// instead of the walk, and mapped back into the `QpSolution` shape the ladder reads.
//
// THE STATUS IS DERIVED, NEVER FORCED. `ipqp_result_to_qp_solution` sets kOptimal
// unconditionally -- correct at its own two call sites, which have already judged the exit
// usable, and a SILENT FALSE CERTIFICATE here: the ladder breaks on `status != kOptimal`
// and its exhaustion verdict reads the same field, so a forced kOptimal would turn every
// tier escape into "this rung solved". The judgement is `ipqp_exit_is_a_usable_step`, the
// same predicate the kIpqp dispatch uses, and an unusable exit reports kIterationLimit -- NOT
// kInfeasible, which this kernel may never produce (spec section 6.3: the barrier tier
// yields a signature, never a certificate).
//
// THE COUNTERS ARE CHARGED WHERE A WALK RUNG'S ARE, and that is what preserves A9. The
// `IpqpCounters` group (`SqpCounters::diagnostics.ipqp`) is the PRIMARY tier's census -- the escape
// classification, the retirement tally, the routing partition, and A9's own
// `analyses + verifies == major_iters`. Folding a second engine's work into it would
// corrupt every one of those readings. So the rung's cost travels in the returned
// `QpCounters` instead, which `run_elastic_ladder` folds into the ENGINE-AGNOSTIC totals
// `SqpCounters::{qp_minor_iters, factorizations, symbolic_analyses}` exactly as it folds a
// walk rung's. A9 is preserved rather than re-stated: `ipqp_symbolic_analyses` still counts
// only primary-tier entries, and the elastic analysis is counted in
// `SqpCounters::symbolic_analyses`, where every kernel's analyses are counted.
//
// `minor_iters` CARRIES `ipqp_iters`, so the probe budget -- which trips on
// `qp_minor_iters` -- still reads something honest: one unit per subproblem-solver
// iteration, the same scale the walk's minors are on. It is a DIFFERENT iteration (an
// interior-point step, not an active-set exchange), and the budget's question is "is this
// probe spending iterations without converging?", which both answer.
QpSolution solve_elastic_rung_on_tier(IpqpEngine &tier, const ElasticQp &elastic,
                                      const SqpOptions &opts, bool chain_from_carry,
                                      detail::QnLiftBridge *qn, detail::InnerFailures *failures) {
    // THE OVERRIDE IS LEFT AT ITS SENTINEL AND THE ENGINE CARRIES `tr_radius = +inf`
    // (see SqpSolver::elastic_ipqp_engine): together those make the tier's window INERT
    // for this rung, which is the walk rung's own contract at this call site.
    const QpSolveOverrides elastic_overrides;
    // THE RUNG-TO-RUNG CHAIN, the tier's analogue of the walk's working-set chain: only
    // `g` moves between rungs, so the engine's own carry is exactly the right restart.
    // The FIRST rung is cold -- `nullptr` IS cold unconditionally (ipqp_engine.h).
    const IpqpSeed *seed = chain_from_carry ? tier.warm_carry() : nullptr;
    // `run_elastic_ladder` emits the rung's own line at site `elastic_rung` immediately after
    // this returns, naming `kIpqp` when this function ran the rung and `kWalk` when the walk
    // did -- so the stream carries exactly one line per rung either way, and a second emit here
    // would double-count a tier-solved ladder's rungs against the counters that price it
    // (`elastic_activations + elastic_escalations`).
    // trace: qp.mode silent -- the ladder emits this rung's line itself, naming this kernel
    IpqpResult ires =
        detail::inner_ipqp(detail::InnerPlace::kElasticInterior, failures, tier, qn, [&] {
            return qn != nullptr
                       ? qn->solve(tier, elastic.qp, seed, opts.advanced.ipqp, elastic_overrides)
                       : tier.solve(elastic.qp, seed, opts.advanced.ipqp, elastic_overrides);
        });
    HVEN_SQP_SEAM_SOURCE(ires);
    // THE ANSWER GUARD AT THE SOURCE (qp_inexact_acceptance.h): a broken exit is an escape.
    (void)admit_ipqp_answer(tier, elastic.qp.n(), elastic.qp.me(), elastic.qp.mi(), ires);

    QpSolution qs;
    qs.status = ipqp_exit_is_a_usable_step(ires, opts.qp, opts.advanced.ipqp)
                    ? QpStatus::kOptimal
                    : QpStatus::kIterationLimit;
    qs.x = ires.x;
    qs.lambda_e = ires.lambda_e;
    qs.lambda_i = ires.lambda_i;
    qs.z = ires.z;
    qs.bound_state = ires.bound_state;
    qs.ineq_active = ires.ineq_active;
    qs.tr_active = ires.tr_active;
    qs.counters.minor_iters = ires.counters.ipqp_iters;
    qs.counters.factorizations = ires.counters.ipqp_factorizations;
    qs.counters.symbolic_analyses = ires.counters.ipqp_symbolic_analyses;
    qs.counters.diagnostics.dense_platform_retakes = ires.dense_platform_retakes;
    qs.counters.diagnostics.dense_flagged_factorizations = ires.dense_flagged_factorizations;
    qs.counters.dense_factorizations = ires.dense_factorizations;
    qs.counters.diagnostics.dense_singular_refactors = ires.dense_singular_refactors;
    qs.counters.diagnostics.dense_solve_residual_refusals = ires.dense_solve_residual_refusals;
    qs.second_order = ires.second_order; // the engine's report, verbatim
    return qs;
}

// The rung's own row residual: the l1 gap between the augmented point and the rung's rows
// (the sum of its equality gaps and positive inequality gaps). 0 when the rung meets its rows.
double elastic_rung_row_residual_l1(const ElasticQp &elastic, const Vec &x_aug) {
    const QpProblem &eq = elastic.qp;
    double r = 0.0;
    if (eq.me() > 0) {
        r += (eq.Ae * x_aug - eq.be).lpNorm<1>();
    }
    if (eq.mi() > 0) {
        r += (eq.Ai * x_aug - eq.bi).cwiseMax(0.0).sum();
    }
    return r;
}

} // namespace

namespace {
// The acceptance bounds of a subproblem solved inside the two free ladder functions: the
// driver's, with the caller's dual-sign units on a scaled solve (null on an unscaled one).
detail::QpInexactBounds scaled_solve_bounds(const SqpOptions &opts,
                                            const detail::DualSignUnits *units) {
    detail::QpInexactBounds b =
        detail::qp_inexact_bounds(opts.qp, opts.common.feasibility_tol, opts.common.optimality_tol);
    if (units != nullptr) {
        b.caller_units = true;
        b.units = *units;
    }
    return b;
}

// THE OPTIMAL-ANSWER GUARD'S LAST DEFENCE (v0.2.1): detail::demote_unusable_optimal_answer
// (qp_inexact_acceptance.h). Every kernel's answer is checked where it enters the driver (THE
// ANSWER GUARD); that function re-reads a kOptimal answer once every producer of it has run
// (tiers, refinements, fallbacks, projections), where it is consumed as the major's, the
// correction's or the rung's answer.

#if defined(HVEN_HAS_QP_KERNEL)
struct SideAnswer {
    QpSolution solution;
    detail::KernelQpRefusal refusal = detail::KernelQpRefusal::kNone;
    bool taken_refused = false; // KernelQpAnswer::taken_refused
};

// A subproblem beside the main one -- a rung, a correction -- on the active-set kernel. Without an
// answer it is a failed one, whatever the reason, and x is the zero step.
SideAnswer solve_side_on_kernel(detail::InnerPlace place, detail::KernelQpAdapter &adapter,
                                const detail::KernelQpRequest &request,
                                detail::SideKernelCounts &count, bool infeasible_is_failure,
                                detail::InnerFailures *failures) {
    // trace: qp.mode silent -- QpTraceMode has no value for the kernel; `count` has its calls and
    // ends (elastic_kernel_counts(), correction_kernel_counts()).
    detail::KernelQpAnswer a =
        detail::inner_kernel(place, failures, adapter, [&] { return adapter.solve(request); });
    ++count.asked;
    count.warm += started_warm(a) ? 1 : 0;
    count.iterations += a.iterations;
    count.factorizations += a.factorizations;
    const QpStatus status = a.solution.status;
    const bool taken_refused = a.usable() && a.taken_refused;
    ++(!a.usable()                       ? count.refused[static_cast<std::size_t>(a.refusal)]
       : status == QpStatus::kOptimal    ? count.optimal
       : status == QpStatus::kInfeasible ? count.infeasible
                                         : count.inexact);
    if (!a.usable() || (infeasible_is_failure && status == QpStatus::kInfeasible)) {
        a.solution = {};
        detail::refuse_broken_qp_answer(a.solution, request.qp.n(), request.qp.me(),
                                        request.qp.mi());
        a.solution.x = Vec::Zero(request.qp.n());
        a.solution.counters.minor_iters = a.iterations;
        a.solution.counters.factorizations = a.factorizations;
    }
    return {std::move(a.solution), a.refusal, taken_refused};
}

// One rung. One that is called infeasible, which it cannot be, is a failed one
// (ElasticKernelCounts). The value of the model at 0 is no reference here: 0 misses the relaxed
// rows. A rung does not look for a way down where its second order is not verified: measured, that
// wins nothing.
QpSolution solve_elastic_rung_on_kernel(detail::ElasticRungKernel &kernel, const QpProblem &qp,
                                        const QpSolution &seed, const SqpOptions &opts,
                                        const detail::DualSignUnits *units,
                                        detail::InnerFailures *failures, bool &taken_refused) {
    const detail::QpInexactBounds bounds = scaled_solve_bounds(opts, units);
    SideAnswer a = solve_side_on_kernel(detail::InnerPlace::kElasticKernel, kernel.adapter,
                                        {.qp = qp,
                                         .seed = &seed,
                                         .stop = kernel.stop,
                                         .inexact = &bounds,
                                         .compare_with_zero = false,
                                         .nlp_feasibility_tol = opts.common.feasibility_tol,
                                         .take_lower_step = true,
                                         .leave_points = false,
                                         .row_limit = kernel.row_limit},
                                        kernel.counts, /*infeasible_is_failure=*/true, failures);
    taken_refused = a.taken_refused;
    kernel.counts.taken_refused += taken_refused ? 1 : 0;
    return std::move(a.solution);
}
#endif

#ifdef HVEN_TESTING
// THE OPTIMAL-ANSWER GUARD'S INJECTOR (SqpLadderSeam::corrupt_kind): a kOptimal answer broken the
// way the guard exists for, after the kernel returned it and before the guard reads it.
void corrupt_optimal_answer(QpSolution &qs) {
    using detail::testing::SqpLadderSeam;
    ++SqpLadderSeam::corrupted;
    switch (SqpLadderSeam::corrupt_kind) {
    case 1: // one NaN in the step, the rest as solved
        qs.x(0) = std::numeric_limits<double>::quiet_NaN();
        break;
    case 2: // the step one entry too long
        qs.x.conservativeResize(qs.x.size() + 1);
        qs.x(qs.x.size() - 1) = 0.0;
        break;
    case 3: // one NaN equality multiplier
        qs.lambda_e(0) = std::numeric_limits<double>::quiet_NaN();
        break;
    case 4: // the inequality multipliers one entry too long
        qs.lambda_i.conservativeResize(qs.lambda_i.size() + 1);
        qs.lambda_i(qs.lambda_i.size() - 1) = 0.0;
        break;
    case 5: // one NaN in the LAST entry of the step (an elastic rung's last slack)
        qs.x(qs.x.size() - 1) = std::numeric_limits<double>::quiet_NaN();
        break;
    default:
        break;
    }
}
#endif
} // namespace

ElasticLadderReport detail::run_elastic_ladder(
    QpEngine &engine, const QpProblem &qp, const ElasticSeedSource &seed, double window,
    const SqpOptions &opts, SqpCounters &out, std::optional<double> rho_0_override, TraceSink *sink,
    IpqpEngine *tier, detail::QnLiftBridge *qn, double row_accuracy_cap, Index row_accuracy_eq_rows,
    const detail::DualSignUnits *dual_sign_units, detail::InnerFailures *failures,
    detail::ElasticStopCounts *stop, detail::ElasticRungKernel *kernel,
    const detail::CallerRowUnits *row_units) {
    // VALIDATED AT THE BOUNDARY (CLAUDE.md section 4): a negative or NaN window crosses the
    // elastic box silently -- `build_elastic_subproblem` clamps lo/up against it with no check.
    if (!(window >= 0.0)) {
        throw std::invalid_argument(
            fmt::format("run_elastic_ladder: window is {}, expected >= 0 (+inf legal)", window));
    }
    // AND THE OVERRIDE ON THE SAME TERMS: it is CLAMPED rather than read, so a NaN
    // would resolve silently to the floor and a caller's mistake would look like a placement.
    if (rho_0_override.has_value() && !(*rho_0_override > 0.0)) {
        throw std::invalid_argument(
            fmt::format("run_elastic_ladder: rho_0_override is {}, expected > 0 (+inf legal, "
                        "clamped to kElasticRhoMax)",
                        *rho_0_override));
    }
    ++out.elastic_activations;
    Index rungs_climbed = 0;

    // BOTH HARD-WIRED SITES MOVE TOGETHER -- the construction's penalty and the ladder's own
    // `rho` -- or the ladder would start at one penalty and escalate from another.
    bool rho0_ceiling_hit = false;
    // AN OVERRIDDEN PLACEMENT IS THE CALLER'S OWN, not a reading of the evidence: it is clamped
    // into the ladder's own range and reported as UNCLAMPED, because no cap refused anything.
    const double rho_0 = rho_0_override.has_value()
                             ? std::min(kElasticRhoMax, std::max(kElasticRhoInit, *rho_0_override))
                             : elastic_initial_rho(seed, opts.qp.dual_regularization,
                                                   opts.advanced.elastic_rho_initial_headroom_rungs,
                                                   rho0_ceiling_hit);
    if (rho0_ceiling_hit) {
        ++out.diagnostics.elastic_rho0_ceiling_hits;
    }
    // A row that misses p_ref by no more than this tolerance gets no slack. The kernel holds its
    // rows to the QP's own tolerance and proves a rung infeasible that has neither the slack nor a
    // point, so for it the rows are relaxed from that tolerance on. The walk's rung is as it was.
    // On a scaled solve each row is read in the caller's units, and the kernel's tolerance is the
    // limit of this entry's rungs.
    const double kernel_limit = kernel == nullptr         ? std::numeric_limits<double>::infinity()
                                : kernel->row_limit > 0.0 ? kernel->row_limit
                                                          : opts.qp.feasibility_tol;
    ElasticQp elastic = build_elastic_subproblem(qp, window, rho_0, opts.common.feasibility_tol,
                                                 row_units, kernel_limit);
    // WHICH RULE A STEP THAT LEAVES ROWS OPEN IS READ BY (ElasticLadderReport::usable). Without the
    // stricter one no fall is asked for, and the multiplier stop has nothing to hide.
    const bool must_approach = seed.approach_from.has_value();
    if (!must_approach) {
        elastic.useful_fall = -std::numeric_limits<double>::infinity();
    }
    QpSolution seed_elastic =
        seed.evidence != nullptr
            ? elastic_evidence_seed(elastic, qp, *seed.evidence, opts)
            : elastic_seed(elastic, seed.failed != nullptr ? *seed.failed : QpSolution{});
    // THE WITNESS START (elastic.h): the walk rung starts feasible instead of at (0, 0). The
    // window is in the box and the solve's own radius is +inf, so x is no window centre here.
    if (opts.advanced.elastic_witness_start && tier == nullptr) {
        place_elastic_seed_at_witness(elastic, qp, seed_elastic);
    }

    QpSolution qs_e;
    // THE STALL EARLY-EXIT's own state: the PREVIOUS rung's
    // augmented solution, valid once has_prev_rung is true
    // (i.e. from the second solve on), so it can be compared
    // against the CURRENT rung's -- see THE STALL EARLY-EXIT
    // note above for the derivation.
    QpSolution qs_e_prev;
    bool has_prev_rung = false;
    double rho = rho_0;
    Index ladder_minor_total = 0; // I19-1, report-only
    Index ladder_fact_total = 0;
    // WHAT ElasticLadderReport::weight_exhausted READS: the violation bound of the previous rung,
    // and whether the loop ended on the proof of the multiplier stop, or at the cap on the evidence
    // that raising the weight no longer lowers it (the stall early-exit is neither).
    double prev_rung_bound = std::numeric_limits<double>::infinity();
    bool exhausted_exit = false;
    double prev_rho = 0.0;
    // A rung taken although the rule refuses it (KernelQpAnswer::taken_refused) is a step, not a
    // minimizer: the evidence at the cap does not read it, this one or the one before.
    bool taken = false;
    bool prev_taken = false;
    std::optional<detail::LeastViolationTest> least; // the multiplier stop, built at its first use
    for (;;) {
        // WHICH ENGINE SOLVES THIS RUNG. `tier` is non-null iff the
        // caller resolved `SqpOptions::elastic_rung_engine` to kTier; a caller
        // that passes nothing gets the walk, which is this function's whole
        // history and every existing test's expectation, byte for byte.
        //
        // DEFAULT OVERRIDES on the walk arm: the +inf tr_radius sentinel, because
        // the radius is already in the box above -- passing it
        // here would cap the SLACKS at Delta too. (The tier arm needs the same
        // thing and cannot get it from the sentinel, which it resolves to its own
        // radius; its engine is constructed with `tr_radius = +inf` instead.)
        // THE ROW-ACCURACY CAP (sqp_solver_impl.h) is the one lever a walk rung takes: the
        // caller's, or no cap.
        QpSolveOverrides elastic_overrides;
        elastic_overrides.row_accuracy_cap = row_accuracy_cap;
        elastic_overrides.row_accuracy_eq_rows = row_accuracy_eq_rows;
        if (engine.dump_enabled()) [[unlikely]] {
            engine.set_dump_site(fmt::format("rung{}", rungs_climbed));
        }
        // THE RUNG'S OWN SCREEN: the rung is built from the screened subproblem, but its slack
        // columns, its slack ceilings and its penalty gradient rho * max(1, |residual|) are new
        // data, and they overflow on a residual near the top of the double range. A rung the
        // screen refuses is not solved: it fails as a kernel's kNumericalError rung does, which
        // ends the ladder below.
        taken = false;
        if (!subproblem_admissible(elastic.qp, qn, detail::InnerPlace::kQuasiNewtonElastic,
                                   failures)) {
            qs_e = screened_subproblem_failure(elastic.qp);
#if defined(HVEN_HAS_QP_KERNEL) // nobody hands one over elsewhere
        } else if (kernel != nullptr) {
            qs_e = solve_elastic_rung_on_kernel(*kernel, elastic.qp, seed_elastic, opts,
                                                dual_sign_units, failures, taken);
            (void)admit_qp_answer(engine, elastic.qp, qs_e);
            if (taken && qs_e.status == QpStatus::kInexact) {
                detail::take_refused_qp_inexact(qs_e, detail::QpInexactSite::kElastic, out);
            }
#endif
        } else {
            HVEN_SQP_SEAM_ROUTE(kElastic);
            const auto walk = [&] {
                return qn != nullptr
                           ? qn->solve(engine, elastic.qp, seed_elastic, elastic_overrides)
                           : engine.solve(elastic.qp, seed_elastic, elastic_overrides);
            };
            qs_e = tier != nullptr ? solve_elastic_rung_on_tier(*tier, elastic, opts, has_prev_rung,
                                                                qn, failures)
                                   : detail::inner_walk(detail::InnerPlace::kElasticWalk, failures,
                                                        engine, qn, elastic.qp, walk);
            if (tier == nullptr) {
                HVEN_SQP_SEAM_SOURCE(qs_e);
            }
            // THE ANSWER GUARD AT THE SOURCE (qp_inexact_acceptance.h), before the inexact rule
            // reads the answer's multipliers.
            // A tier-solved rung was guarded at its source (admit_ipqp_answer, on the tier); its
            // conversion is re-read with no kernel state behind it.
            if (tier != nullptr) {
                (void)demote_unusable_optimal_answer(elastic.qp, qs_e);
            } else {
                (void)admit_qp_answer(engine, elastic.qp, qs_e);
            }
        }
        // A rung's inexact answer is decided by the driver's one rule; refused,
        // it ends the ladder as a non-optimal rung does.
        detail::resolve_qp_inexact(qs_e, scaled_solve_bounds(opts, dual_sign_units),
                                   detail::QpInexactSite::kElastic, out);
#ifdef HVEN_TESTING
        if (detail::testing::SqpLadderSeam::corrupt_elastic_rungs > 0 &&
            qs_e.status == QpStatus::kOptimal) {
            --detail::testing::SqpLadderSeam::corrupt_elastic_rungs;
            corrupt_optimal_answer(qs_e);
        }
#endif
        // THE OPTIMAL-ANSWER GUARD (v0.2.1): a rung whose answer is missized or not finite ends
        // the ladder as a non-optimal rung does (its step and slacks are read below, and a
        // missized step would project to a silent zero step).
        demote_unusable_optimal_answer(elastic.qp, qs_e);
        accumulate_qp_counters(out, qs_e.counters);
        ladder_minor_total += qs_e.counters.minor_iters;
        ladder_fact_total += qs_e.counters.factorizations;
        // ONE LINE PER RUNG, written where the rung has run and
        // BEFORE the four breaks below, so a climb stopping here still reports.
        //
        // The count over a solve is `elastic_activations + elastic_escalations`.
        // The kernel's rungs have none, as its main subproblems: QpTraceMode has no value for it.
        if (kernel == nullptr) {
            emit_qp_mode_line(sink, tier != nullptr ? QpTraceMode::kIpqp : QpTraceMode::kWalk,
                              trace_outcome_of(qs_e.status), QpTraceModeSite::kElasticRung,
                              qs_e.counters.minor_iters);
        }
        if (qs_e.status != QpStatus::kOptimal) {
            // THE LAST OPTIMAL RUNG (SqpOptions::elastic_last_optimal_rung): a rung failing
            // above a solved one hands back the solved rung -- an optimal l1-penalty step at
            // the lower rho -- instead of the failure. Its cost is already folded above.
            // Always so for the kernel, which refuses for a missing proof where the walk ends.
            if ((opts.advanced.elastic_last_optimal_rung || kernel != nullptr) && has_prev_rung) {
                qs_e = std::move(qs_e_prev);
                taken = prev_taken;
                ++out.diagnostics.elastic_last_rung_fallbacks;
            }
            if (kernel != nullptr) {
                ++(has_prev_rung ? kernel->counts.ended_by_last_answer
                                 : kernel->counts.ended_without_answer);
            }
            break;
        }
        // MATERIALLY NONZERO IS MEASURED ON THE VIOLATION, not on
        // the scaled variable: feas_tol is a tolerance on
        // constraint violation, and sigma_j is a change of units.
#ifdef HVEN_TESTING
        // THE WALK-CAP SEAM, mid-ladder (ladder_testing.h): this rung off its rows.
        if (detail::testing::SqpLadderSeam::off_rows_inloop_rungs > 0) {
            --detail::testing::SqpLadderSeam::off_rows_inloop_rungs;
            ++detail::testing::SqpLadderSeam::off_rows_forced;
            qs_e.x.head(elastic.n_orig) = elastic.p_ref;
            qs_e.x.segment(elastic.n_orig, elastic.ns).setZero();
        }
#endif
        const Vec v = elastic.slack_violations(qs_e.x);
        const double v_max = v.size() > 0 ? v.maxCoeff() : 0.0;
        // SHUT means the step's violation bound is within tolerance: the slacks AND the rung's
        // own rows, the bound `closed` reads below. A rung off its rows is not shut.
        const double rung_row_residual = elastic_rung_row_residual_l1(elastic, qs_e.x);
        const double rung_bound = v.size() > 0 ? v.lpNorm<1>() + rung_row_residual : 0.0;
        // THE MULTIPLIER STOP (LeastViolationTest): no higher weight can lower this open rung's
        // violation, and that is proved, so the next rungs would only trade model value for
        // nothing. Before the test of the cap, whose evidence proves nothing, and before the early
        // exit below, which does not either.
        const detail::ElasticQp::CallerViolation miss =
            elastic.caller_violation(qs_e.x).value_or(detail::ElasticQp::CallerViolation{
                v_max, v.size() > 0 ? v.lpNorm<1>() : 0.0, rung_row_residual});
        const bool open = !(miss.slack_max + miss.residual_sum <= opts.common.feasibility_tol);
        // The stop's proof speaks of the QP's rows. Where the model has more
        // (ElasticSeedSource::all_rows) it proves nothing about them: THE LIMIT, below.
        if (stop != nullptr && open) {
            if (!least) {
                least.emplace(elastic, kernel != nullptr ? kernel_limit : opts.qp.feasibility_tol);
            }
            if (least->proves_least(qs_e.x, qs_e.lambda_e, qs_e.lambda_i, rho, qs_e_prev.lambda_e,
                                    qs_e_prev.lambda_i, prev_rho,
                                    opts.common.feasibility_tol * elastic.largest_slack_unit(),
                                    *stop)) {
                exhausted_exit = true;
                break;
            }
        }
        if (!(rho < kElasticRhoMax)) {
            // At the cap: exhausted when the last increase left the bound flat -- |gain| <=
            // kElasticWeightGainRel of max(1, own bound), either sign (the two bounds agree to
            // rounding, and the sign of rounding is a property of the build) -- or when there was
            // no earlier rung to compare (a first rung placed at the cap). A real worsening or a
            // real gain is not exhaustion.
            exhausted_exit =
                !taken && !(has_prev_rung && prev_taken) &&
                elastic_weight_gain_exhausted(has_prev_rung, prev_rung_bound, rung_bound);
            break;
        }
        if (!open) {
            break;
        }
        // THE STALL EARLY-EXIT. This rung left the augmented
        // solution where the PREVIOUS one left it -- so, per THE
        // STALL EARLY-EXIT note above, escalating further only
        // re-solves the same reduced system at a larger rho it
        // never reads. Stop here instead of paying for rungs
        // whose answer is already in hand. Compared on the FULL
        // augmented x (original block AND slacks), not just the
        // slack violations `v` above: a stall is "this rung
        // changed nothing", and the slacks alone cannot rule out
        // a p that moved while s happened not to.
        if (opts.advanced.elastic_ladder_early_exit && has_prev_rung &&
            (qs_e.x - qs_e_prev.x).lpNorm<Eigen::Infinity>() <=
                kElasticStallScale * std::max(1.0, qs_e_prev.x.lpNorm<Eigen::Infinity>())) {
            break;
        }
        prev_rho = rho;
        rho = std::min(rho * kElasticRhoFactor, kElasticRhoMax);
        set_elastic_penalty(elastic, rho);
        ++out.diagnostics.elastic_escalations;
        ++rungs_climbed;
        qs_e_prev = qs_e;
        prev_taken = taken;
        prev_rung_bound = rung_bound;
        has_prev_rung = true;
        // CHAIN THE SEED. Only g changes between rungs, so
        // H/Ae/Ai's hashes and the effective (primal_delta,
        // dual_mu) pair are already unchanged -- but walk_engine.h's
        // HOT-START REUSE condition (b) needs the seed working set
        // to equal the IMMEDIATELY PRECEDING solve's exit working
        // set, and re-seeding every rung from the original
        // kInfeasible solve fails it on rung 2 and after.
        // Measured: one K0 rebuild per rung (7 factorizations for
        // the ladder) against 1 with the chain. seed.x is zeroed
        // for the standing reason (see WARM SEEDING): it is the
        // engine's window CENTER -- except under the witness start,
        // which keeps it: only g moves, so rung k's solution is
        // feasible for rung k+1, and the elastic solve has no window.
        // THE WALK'S CHAIN. The tier's own chain is its `warm_carry()`, taken
        // inside `solve_elastic_rung_on_tier` from the second rung on, so these
        // lines are the walk arm's and are simply inert on the tier arm --
        // `seed_elastic` is not read there.
        // The kernel goes on from the rung's own point, which stays feasible.
        seed_elastic = qs_e;
        if (!opts.advanced.elastic_witness_start && kernel == nullptr) {
            seed_elastic.x.setZero();
        }
    }

    // THE STEP OF A TAKEN RUNG is handed back only if it closes the rows or misses them by less
    // than p_ref does (beyond rounding, kElasticStallScale). One that lowers the model's value
    // alone is good for climbing on, but as a step it would keep a problem without a feasible point
    // from the restoration that finds this out.
    if (taken) {
        const Vec v = elastic.slack_violations(qs_e.x);
        const double bound =
            (v.size() > 0 ? v.lpNorm<1>() : 0.0) + elastic_rung_row_residual_l1(elastic, qs_e.x);
        const auto miss = elastic.caller_violation(qs_e.x);
        const double user_bound = miss ? miss->slack_sum + miss->residual_sum : bound;
        if (!(user_bound <= opts.common.feasibility_tol ||
              bound < elastic.violation_l1 * (1.0 - kElasticStallScale))) {
            // This also drops a proof by the multiplier stop: with an ordinary earlier rung its
            // step is handed back, as after a rung without an answer, and the driver judges that
            // step as any other.
            exhausted_exit = false;
            if (has_prev_rung && !prev_taken) {
                qs_e = std::move(qs_e_prev);
            } else {
                qs_e.status = QpStatus::kNumericalError;
            }
        }
    }

#ifdef HVEN_TESTING
    // THE WALK-CAP SEAM (ladder_testing.h): the rung the uncapped footprint excuse returned.
    if (detail::testing::SqpLadderSeam::off_rows_rungs > 0 && qs_e.status == QpStatus::kOptimal) {
        --detail::testing::SqpLadderSeam::off_rows_rungs;
        ++detail::testing::SqpLadderSeam::off_rows_forced;
        qs_e.x.head(elastic.n_orig) = elastic.p_ref;
        qs_e.x.segment(elastic.n_orig, elastic.ns).setZero();
    }
#endif
    // THE EXHAUSTION SIGNATURE (see the note): the ladder is
    // spent and the tier has nothing to offer -- the relaxation
    // is still materially open, no admissible step reduces the
    // LINEARIZED violation, and the model promises no objective
    // decrease either.
    const Vec s_final =
        qs_e.status == QpStatus::kOptimal ? elastic.slack_violations(qs_e.x) : Vec::Zero(0);
    const double slack_l1 = s_final.size() > 0 ? s_final.lpNorm<1>() : 0.0;
    const Vec p_elastic =
        qs_e.status == QpStatus::kOptimal ? Vec(qs_e.x.head(qp.n())) : Vec::Zero(qp.n());
    // THE RUNG'S OWN ROWS. The slacks measure the step's linearized
    // violation only if the rung meets its own rows: a^T p + sigma*s = b is what
    // makes sigma*s the residual of a^T p = b. A rung returned kOptimal OFF its rows
    // (the engine's footprint excuse, now capped, did exactly that at s = 0) would
    // read closed on a step that closes nothing. So the step's violation is bounded
    // above -- |a^T p - b| <= sigma*s + |a^T p + sigma*s - b| -- and both tests read
    // the bound; on a rung that meets its rows it is slack_l1 to within the rows'
    // rounding.
    const double rung_residual_l1 =
        qs_e.status == QpStatus::kOptimal ? elastic_rung_row_residual_l1(elastic, qs_e.x) : 0.0;
    double step_violation_bound = slack_l1 + rung_residual_l1;
#ifdef HVEN_TESTING
    if (detail::testing::SqpLadderSeam::report_reads_slacks_only) {
        step_violation_bound = slack_l1;
    }
#endif
    // GUARDED LIKE promises_f/usable: on a non-kOptimal rung s_final
    // is Zero(0), so an unguarded `closed` would read TRUE off a VACUOUS zero --
    // inert at today's call site, a landmine for any later consumer of the report.
    double user_violation_bound = step_violation_bound;
    if (const auto miss =
            qs_e.status == QpStatus::kOptimal ? elastic.caller_violation(qs_e.x) : std::nullopt) {
        user_violation_bound = miss->slack_sum + miss->residual_sum;
#ifdef HVEN_TESTING
        if (detail::testing::SqpLadderSeam::report_reads_slacks_only) {
            user_violation_bound = miss->slack_sum;
        }
#endif
    }
    const bool closed =
        qs_e.status == QpStatus::kOptimal && user_violation_bound <= opts.common.feasibility_tol;
    // WHERE THE QP CARRIES FEWER ROWS THAN THE MODEL (ElasticSeedSource::all_rows), an approach is
    // a fall over all of them: a step can lower the rows it carries and raise the sum of all.
    // THE LIMIT. The rung is least for the rows of the QP, not for those of the model. So where
    // rows are set aside, a refusal does not prove that no step in the region gains more than
    // kElasticUsefulShare * min(1, r) of h: another step may approach all rows. All that follows
    // from the refusal is what follows from any exhausted ladder: restoration is asked.
    bool reduced = false;
    if (qs_e.status == QpStatus::kOptimal) {
        if (must_approach && seed.all_rows != nullptr) {
            const std::optional<double> h0 =
                linearized_violation_all_rows(*seed.all_rows, elastic.p_ref);
            const std::optional<double> h =
                linearized_violation_all_rows(*seed.all_rows, p_elastic);
            reduced = h0 && h && *h0 - *h > kElasticUsefulShare * std::min(1.0, window) * *h0;
        } else {
            reduced =
                must_approach
                    ? elastic.violation_l1 - step_violation_bound > elastic.useful_fall
                    : step_violation_bound <= elastic.violation_l1 - opts.common.feasibility_tol;
        }
    }
    // EXACT ZERO, DELIBERATELY: see THE KNIFE-EDGE RULING above
    // for why a tolerance was considered and not added here.
    const bool promises_f = qs_e.status == QpStatus::kOptimal &&
                            (qn != nullptr ? qn->predicted_decrease(qp, p_elastic)
                                           : predicted_decrease(qp, p_elastic)) > 0.0;
    // WHERE A STEP MUST APPROACH, A PROMISE OF f COUNTS ONLY IF THE ROWS ARE MET, in the solver's
    // units: that is a merit, not a claim. The ladder ends on the LARGEST miss and `closed` reads
    // the SUM, so a rung at a feasible iterate can be open: restoration would have nothing to
    // restore there.
    const bool promise_counts =
        !must_approach || *seed.approach_from <= opts.common.feasibility_tol;
    const bool usable = closed || reduced || (promises_f && promise_counts);

    // ONE STRUCT-FILL, NO RE-DERIVATION: each field is the expression the driver
    // read in place. `elastic` and `qs_e` move out LAST, after p_elastic, the
    // flags and the three row fields have read them.
    ElasticLadderReport report;
    report.slack_l1 = slack_l1;
    report.rung_residual_l1 = rung_residual_l1;
    report.p_elastic = p_elastic;
    report.closed = closed;
    report.closed_in_solver_units =
        qs_e.status == QpStatus::kOptimal && step_violation_bound <= opts.common.feasibility_tol;
    report.reduced = reduced;
    report.promises_f = promises_f;
    report.usable = usable;
    report.weight_exhausted = qs_e.status == QpStatus::kOptimal && exhausted_exit;
    report.qp_status = qs_e.status;
    report.qp_minor_iters = qs_e.counters.minor_iters;
    report.qp_factorizations = qs_e.counters.factorizations;
    report.step_norm = p_elastic.size() > 0 ? p_elastic.lpNorm<Eigen::Infinity>() : 0.0;
    report.rho_0 = rho_0;
    report.rho0_ceiling_hit = rho0_ceiling_hit;
    report.total_minor_iters = ladder_minor_total;
    report.total_factorizations = ladder_fact_total;
    report.rungs_climbed = rungs_climbed;
    report.rho_final = rho;
    report.elastic = std::move(elastic);
    report.qs_e = std::move(qs_e);
    return report;
}

QpSolution detail::certified_feasibility_fallback(
    QpEngine &engine, const QpProblem &qp, const NlpEval &ev, const QpSolution *seed,
    const IpqpInfeasibilityEvidence &evidence, const QpSolveOverrides &overrides,
    const SqpOptions &opts, double window, SqpCounters &out, SqpMajorRow &row,
    std::optional<ElasticLadderReport> &fallback_report, SqpFallbackVerdictTraceEvent &verdict,
    TraceSink *sink, IpqpEngine *tier, detail::QnLiftBridge *qn,
    const detail::DualSignUnits *dual_sign_units, detail::InnerFailures *failures,
    detail::ElasticStopCounts *stop, const detail::CallerRowUnits *row_units) {
    // VALIDATED AT THE BOUNDARY, on the same terms as the ladder's own (CLAUDE.md section 4).
    // P6's "no evidence CONTENT throws" is untouched: this is the window, not the block.
    if (!(window >= 0.0)) {
        throw std::invalid_argument(fmt::format(
            "certified_feasibility_fallback: window is {}, expected >= 0 (+inf legal)", window));
    }
    // THE EVIDENCE IS RECORDED FROM THE PARAMETER, before anything runs and whichever rung
    // answers: these two are telemetry on this row, never an input to the verdict (pin P7).
    row.ipqp_least_infeasible_primal = evidence.least_infeasible_primal;
    row.ipqp_farkas_corroborated = evidence.farkas_corroborated;
    fallback_report.reset();
    // ONE EVENT PER ENTRY, RESET FIRST: an entry that returns early still describes itself, and
    // a stale event from the previous major would describe the wrong one.
    verdict = SqpFallbackVerdictTraceEvent{};
    (void)ev;
    (void)seed;
    // RUNG B DIRECTLY, WITHOUT ENTERING RUNG A AT ALL: a block that never FIRED is not
    // evidence, so a caller carrying none gets the unseeded ladder's body exactly -- one
    // cold walk, no activation charged and NO counter in the partition.
    if (!evidence.fired) {
        if (engine.dump_enabled()) [[unlikely]] {
            engine.set_dump_site("fallback");
        }
        HVEN_SQP_SEAM_ROUTE(kFallback);
        QpSolution cold = detail::inner_walk(
            detail::InnerPlace::kFallbackWithoutLadder, failures, engine, qn, qp, [&] {
                return qn != nullptr ? qn->solve(engine, qp, overrides)
                                     : engine.solve(qp, overrides);
            });
        HVEN_SQP_SEAM_SOURCE(cold);
        (void)admit_qp_answer(engine, qp, cold); // THE ANSWER GUARD AT THE SOURCE
        detail::resolve_qp_inexact(cold, scaled_solve_bounds(opts, dual_sign_units),
                                   detail::QpInexactSite::kMain, out);
        emit_qp_mode_line(sink, QpTraceMode::kWalk, trace_outcome_of(cold.status),
                          QpTraceModeSite::kFallbackRungB, cold.counters.minor_iters);
        return cold;
    }

    // RUNG A -- THE ELASTIC QP, ALWAYS. Feasible by construction, so the suspicion is answered
    // by SOLVING something rather than by accumulating symptoms (this header's ELASTIC TIER
    // note). The EVIDENCE arm: the tier escaped with no QpSolution to map a seed from.
    const ElasticSeedSource elastic_seed_source{nullptr, &evidence};
    // EVERY ACTIVATION THIS ROUTE RAISED, whatever the engine then did with it:
    // the counter is named for activations, so the first attempt is charged here and the retry
    // below charges its own -- `elastic_activations == walk-route + elastic_from_ipqp_escape`.
    ++out.diagnostics.elastic_from_ipqp_escape;
    ElasticLadderReport report =
        run_elastic_ladder(engine, qp, elastic_seed_source, window, opts, out, std::nullopt, sink,
                           tier, qn, overrides.row_accuracy_cap, overrides.row_accuracy_eq_rows,
                           dual_sign_units, failures, stop, nullptr, row_units);
    // THE ENTRY'S CLAMP, kept across the retry below: an OVERRIDE placement reads UNCLAMPED, and
    // a clamp the engine then declined is the most interesting row this telemetry has.
    const bool entry_ceiling_hit = report.rho0_ceiling_hit;
    // THE RETRY AT THE FLOOR: a price the engine declined is a failed hint, not a
    // verdict on the reformulation, so the unseeded ladder's own penalty gets one attempt
    // before rung B. It is
    // charged as the second activation it is, and the partition reads THIS ladder's outcome.
    // A STOP ended the ladder: the caller abandons the subproblem.
    if (detail::stop_flag_set(engine.stop_flag())) [[unlikely]] {
        return QpSolution{};
    }
    if (report.qp_status != QpStatus::kOptimal && report.rho_0 > kElasticRhoInit) {
        ++out.diagnostics.elastic_floor_retries;
        ++out.diagnostics.elastic_from_ipqp_escape;
        verdict.floor_retry = true;
        const Index first_minor = report.total_minor_iters; // I19-1, report-only
        const Index first_fact = report.total_factorizations;
        report = run_elastic_ladder(engine, qp, elastic_seed_source, window, opts, out,
                                    kElasticRhoInit, sink, tier, qn, overrides.row_accuracy_cap,
                                    overrides.row_accuracy_eq_rows, dual_sign_units, failures, stop,
                                    nullptr, row_units);
        report.total_minor_iters += first_minor;
        report.total_factorizations += first_fact;
    }
    // ONE BOOL ACROSS THE RETRY, so the row, the event and `elastic_rho0_ceiling_hits` all read
    // THIS ENTRY's placement rather than the surviving ladder's.
    report.rho0_ceiling_hit = entry_ceiling_hit || report.rho0_ceiling_hit;
    verdict.entered_rung_a = true;
    verdict.rho_0 = report.rho_0;
    verdict.rho0_ceiling_hit = report.rho0_ceiling_hit;
    verdict.qp_minor_iters = report.qp_minor_iters;
    verdict.qp_factorizations = report.qp_factorizations;
    // RUNG B -- THE COLD WALK, ON A RUNG A THE ENGINE DECLINED. The engine can still refuse a
    // feasible problem, and the unseeded ladder's body is what carries that refusal: the
    // walk's solution goes back UNCHANGED, with no report, so the routing chain behaves
    // exactly as it did.
    if (report.qp_status != QpStatus::kOptimal) {
        ++out.diagnostics.ipqp_fallback_rung_b;
        verdict.verdict = SqpTraceFallbackVerdict::kRungB;
        if (engine.dump_enabled()) [[unlikely]] {
            engine.set_dump_site("fallback");
        }
        HVEN_SQP_SEAM_ROUTE(kFallback);
        QpSolution cold = detail::inner_walk(
            detail::InnerPlace::kFallbackAfterLadder, failures, engine, qn, qp, [&] {
                return qn != nullptr ? qn->solve(engine, qp, overrides)
                                     : engine.solve(qp, overrides);
            });
        HVEN_SQP_SEAM_SOURCE(cold);
        (void)admit_qp_answer(engine, qp, cold); // THE ANSWER GUARD AT THE SOURCE
        detail::resolve_qp_inexact(cold, scaled_solve_bounds(opts, dual_sign_units),
                                   detail::QpInexactSite::kMain, out);
        emit_qp_mode_line(sink, QpTraceMode::kWalk, trace_outcome_of(cold.status),
                          QpTraceModeSite::kFallbackRungB, cold.counters.minor_iters);
        return cold;
    }
    // RUNG A OWNS THE ANSWER, whichever verdict it carries: the three arms below are the
    // rung-A-owned side of the ENTRY partition, whose fourth arm is the rung-B return above.
    QpSolution qs =
        elastic_project(report.elastic, qp, report.qs_e, /*carry_multipliers=*/report.closed);
    if (!report.usable) {
        // THE EXHAUSTION CERTIFICATE, and the only kInfeasible this function SYNTHESIZES (rung
        // B's own passes through verbatim): the relaxation is still open at the ladder's
        // ceiling. The projected block travels for SHAPE only -- the status forbids taking it.
        qs.status = QpStatus::kInfeasible;
        verdict.verdict = SqpTraceFallbackVerdict::kExhausted;
    } else if (report.closed) {
        // A FALSE SUSPICION, and the counter that grades section 6.3's detector: the relaxation
        // shut, so this answer IS the unrelaxed subproblem's.
        ++out.diagnostics.ipqp_suspicion_disproved;
        verdict.verdict = SqpTraceFallbackVerdict::kDisproved;
    } else {
        verdict.verdict = SqpTraceFallbackVerdict::kRelaxed;
    }
    // THE RUNGS' COUNTERS ARE ALREADY IN `out` -- run_elastic_ladder folds every one of them
    // there -- so the returned solution carries NONE: the driver accumulates whatever it is
    // handed, and a second copy would double-charge this major's minor iters and factorizations.
    qs.counters = QpCounters{};
    fallback_report = std::move(report);
    return qs;
}

namespace {

// The stop detail of a converged solve whose returned point was moved. It is kept where that
// verdict is then withdrawn. The distance is the activity test's: feasibility_tol in the solve's
// units or in the caller's, so in the caller's up to the column factor times it.
constexpr const char *kMovedOntoBoundsNote =
    "variables at a bound within the activity tolerance (feasibility_tol, in the solve's units or "
    "in yours) were moved onto it";

std::string keeping_the_move_note(std::string why, const std::string &held) {
    if (held.find(kMovedOntoBoundsNote) != std::string::npos) {
        why += std::string("; ") + kMovedOntoBoundsNote;
    }
    return why;
}

// The QP dump configuration the walk engines of a solve are given; `solver_id` names the driver
// (a restoration sub-driver carries its parent's).
QpDumpConfig qp_dump_config(const SqpOptions &o, std::uint64_t solver_id) {
    QpDumpConfig cfg;
    cfg.dir = o.advanced.qp_dump_directory;
    cfg.policy = o.advanced.qp_dump_policy;
    cfg.solver_id = solver_id;
    return cfg;
}

// The file-name tag of the next walk solve on `engine`; free when dumping is off.
void tag_qp_dump(const QpEngine &engine, bool sub_driver, Index major, const char *site) {
    if (!engine.dump_enabled()) {
        return;
    }
    QpDumpTag t;
    t.depth = sub_driver ? 1 : 0;
    t.major = major;
    t.site = site;
    engine.set_dump_tag(std::move(t));
}

// The QpOptions every engine of a solve is built with: the caller's, with the lifted QP's
// convexity asserted under kLbfgsDamped. A copy of `o.qp` under kExact.
QpOptions engine_qp_options(const SqpOptions &o) {
    QpOptions q = o.qp;
    if (o.hessian_mode == SqpHessianMode::kLbfgsDamped) {
        q.hessian_known_convex = true;
    }
    return q;
}

/// @brief The CONFIGURED mode, in the trace's own alphabet.
///
/// The sentinel maps to the walk, which is where the dispatch's own initializer
/// sends an unhandled mode.
QpTraceMode trace_mode_of(QpMode mode) {
    switch (mode) {
    case QpMode::kWalk:
        return QpTraceMode::kWalk;
    case QpMode::kSsn:
        return QpTraceMode::kSsn;
    case QpMode::kIpqp:
        return QpTraceMode::kIpqp;
    }
    return QpTraceMode::kWalk;
}

/// @brief The `sqp.solve.begin` payload for this solve.
///
/// Built ONLY when a sink is attached -- the O(n) census is nobody's cost
/// otherwise. The `end` payload is three fields and is built at its own site.
///
/// NOT AN RAII SCOPE: the pair is written by two
/// explicit statements in `solve_impl`, so the last write of a solve is not
/// inside a `noexcept` destructor.
SolveBeginTraceEvent make_solve_begin_event(const SqpOptions &opts, const AssemblyEvalSeam &seam,
                                            const ProblemStatistics &statistics) {
    SolveBeginTraceEvent ev;
    ev.engine = TraceEngine::kSqp;
    ev.statistics = statistics;
    ev.optimality_tol = opts.common.optimality_tol;
    ev.feasibility_tol = opts.common.feasibility_tol;
    ev.max_iterations = opts.common.max_iterations;
    SqpSolveBeginInfo info;
    info.equality_rows = seam.me();
    info.inequality_rows = seam.mi();
    info.qp_mode = trace_mode_of(opts.qp_mode);
    info.working_set_algebra = opts.qp.working_set_algebra;
    info.hessian_mode = opts.hessian_mode;
    info.row_scaling = opts.row_scaling;
    info.column_scaling = opts.column_scaling;
    ev.sqp = info;
    return ev;
}

/// The census used when no Problem supplied one (a direct engine call).
ProblemStatistics census_from_seam(const AssemblyEvalSeam &seam, Index absent_bounds) {
    ProblemStatistics st;
    const VariableBoundCensus box = census_variable_bounds(seam.lower(), seam.upper(), seam.n());
    st.variables = seam.n();
    st.free_variables = box.vars_free;
    st.lower_bounded_variables = box.vars_lower_only;
    st.upper_bounded_variables = box.vars_upper_only;
    st.boxed_variables = box.vars_ranged;
    st.fixed_variables = box.vars_fixed;
    st.constraints = seam.me() + seam.mi();
    st.equality_rows = seam.me();
    st.upper_bounded_rows = seam.mi(); // the split form's rows are c_I(x) <= 0
    st.absent_bounds = absent_bounds;
    return st;
}

// GL-0: one rejected step, by cause and by its position in the run at its iterate. The caller
// increments rejected_steps itself; `run_position` is the 1-based count of consecutive
// rejections at the iterate including this one.
void count_rejection(SqpCounters &c, detail::RejectCause cause, Index run_position) {
    switch (cause) {
    case detail::RejectCause::kFunnelCeiling:
        ++c.diagnostics.reject_funnel_ceiling;
        break;
    case detail::RejectCause::kArmijo:
        ++c.diagnostics.reject_f_armijo;
        break;
    case detail::RejectCause::kFunnelDecrease:
        ++c.diagnostics.reject_h_funnel;
        break;
    case detail::RejectCause::kNone: // the QP-failure routes pass kNone
        ++c.diagnostics.reject_qp_failed;
        break;
    case detail::RejectCause::kNonFinite:
    case detail::RejectCause::kUnclassified:
        ++c.diagnostics.reject_other;
        break;
    }
    const std::size_t last = c.diagnostics.rejection_run_histogram.size() - 1;
    ++c.diagnostics.rejection_run_histogram[std::min(
        static_cast<std::size_t>(std::max<Index>(run_position, 1)) - 1, last)];
}

// THE ONE RECORD BUILDER, including the step that reached the row. Every carrier -- the
// callback event, `history`, the trace `iter` line, the best-iterate snapshot and the console
// line -- takes its step members and its `sqp` block from this function's output, so they
// cannot disagree.
//
// A record is the STATE at its row's point plus the ATTEMPT that ended there: `r` is the row
// being pushed (its point is measured; its own attempt is the NEXT record's), `prev` is the row
// pushed before it at this depth (nullptr on a first record, whose step members are all absent)
// together with the tier that solved its QP, and `reached_norm` is ||x_r - x_prev||_inf measured
// by push_history between the two rows' points. `prev->restoration_entered` marks a record
// reached through a restoration phase (tier kRestoration), entered because the attempt whose QP
// facts and verdict are shown failed (kRestore: the funnel's request or an exhausted elastic
// ladder; kReject: the radius floor): the hand-back record (the phase resumed; step_norm spans the
// whole phase) or the terminal record of a phase that ended the solve (same point; step_norm 0).
IterationTier tier_of(QpTraceMode mode) {
    return mode == QpTraceMode::kIpqp  ? IterationTier::kIpqp
           : mode == QpTraceMode::kSsn ? IterationTier::kSsn
                                       : IterationTier::kWalk;
}

// The second-order report a row carries: the solution's own when its effective
// status is optimal or its raw status was kInexact (a refused inexact answer keeps its report),
// else none. Reporting only: read by nothing but the record builders.
std::optional<detail::QpSecondOrderReport> report_of(const QpSolution &qs) {
    if (qs.status == QpStatus::kOptimal || qs.inexact_reason.has_value()) {
        return qs.second_order;
    }
    return std::nullopt;
}

SqpIterationInfo sqp_iteration_info(const SqpMajorRow &r, const SqpMajorRow *prev, Index depth) {
    SqpIterationInfo info;
    info.depth = depth;
    info.trust_radius = r.tr_radius;
    info.violation_l1 = r.violation_l1;
    if (prev == nullptr) {
        return info;
    }
    const SqpMajorRow &p = *prev;
    info.qp_solved = p.qp_solved;
    if (p.qp_solved) {
        info.verdict = p.verdict;
        info.regularization_dual = p.mu;
        info.qp_status = p.qp_status;
        info.qp_inexact_reason = p.qp_inexact_reason;
        info.qp_inexact_disposition = p.qp_inexact_disposition;
        info.qp_minor_iterations = p.qp_minor_iters;
        info.qp_second_order =
            p.qp_second_order ? std::optional(p.qp_second_order->value) : std::nullopt;
        assert(detail::qp_inexact_row_identities_hold(p.qp_status, p.qp_inexact_reason,
                                                      p.qp_inexact_disposition));
    }
    assert(detail::qp_second_order_row_identities_hold(
        info.qp_solved, info.qp_inexact_reason, info.qp_second_order,
        p.qp_solved && p.qp_second_order ? std::optional(p.qp_second_order->diagnostics)
                                         : std::nullopt));
    info.active_set_size = p.active_rows + p.active_lower_sides + p.active_upper_sides;
    info.elastic = p.elastic_applied;
    info.trust_region_binding = p.radius_binding;
    info.step_limit_binding = p.cap_binding;
    return info;
}

IterationRecord make_sqp_iteration_record(const SqpMajorRow &r, const SqpMajorRow *prev,
                                          QpTraceMode prev_mode, std::optional<double> reached_norm,
                                          Index major, QpTraceMode configured_mode, Index depth) {
    IterationRecord rec;
    rec.iteration = major;
    rec.recovering = depth >= 1;
    const bool through_restoration = prev != nullptr && prev->restoration_entered;
    if (depth >= 1 || through_restoration) {
        rec.tier = IterationTier::kRestoration;
    } else if (prev == nullptr) {
        rec.tier = tier_of(configured_mode);
    } else if (prev->elastic_applied) {
        rec.tier = IterationTier::kElastic;
    } else {
        rec.tier = tier_of(prev_mode);
    }
    if (depth >= 1) {
        rec.f_recovery = r.f;
    } else {
        rec.f = r.f;
    }
    rec.stationarity_caller = r.stationarity;
    rec.feasibility_caller = r.feasibility;
    rec.complementarity_caller = r.complementarity;
    rec.stationarity = r.tested_stationarity;
    rec.feasibility = r.tested_feasibility;
    rec.complementarity = r.tested_complementarity;
    // STATE at the point: the watchdog's rebase, the rollback's restore, the count.
    rec.watchdog = r.watchdog_restored;
    rec.rolled_back = prev != nullptr && prev->rolled_back;
    rec.factorizations = r.factorizations_at_point;
    rec.sqp = sqp_iteration_info(r, prev, depth);
    SqpIterationDiagnostics row;
    row.mode = prev != nullptr ? prev_mode : configured_mode;
    row.elapsed_seconds = r.t_s;
    if (prev == nullptr) {
        rec.diagnostics.sqp = row;
        return rec;
    }
    const SqpMajorRow &p = *prev;
    rec.step_norm = reached_norm;
    if (p.qp_solved && p.qp_status == QpStatus::kOptimal && !through_restoration) {
        rec.accepted = p.verdict == StepVerdict::kAcceptObjectiveStep ||
                       p.verdict == StepVerdict::kAcceptFeasibilityStep;
    }
    rec.soc = p.soc_applied;
    if (p.qp_solved) {
        row.qp_factorizations = p.qp_factorizations;
        row.qp_second_order_diagnostics =
            p.qp_second_order ? std::optional(p.qp_second_order->diagnostics) : std::nullopt;
    }
    assert(detail::qp_second_order_row_identities_hold(
        rec.sqp->qp_solved, rec.sqp->qp_inexact_reason, rec.sqp->qp_second_order,
        row.qp_second_order_diagnostics));
    row.elastic_clamped = p.elastic_rho0_ceiling_hit;
    row.restoration_seed_used = p.restoration_seed_used;
    if (p.ipqp_least_infeasible_primal != 0.0 || p.ipqp_farkas_corroborated) {
        row.ipqp_least_infeasible_primal = p.ipqp_least_infeasible_primal;
        row.ipqp_farkas_corroborated = p.ipqp_farkas_corroborated;
    }
    row.active_set_delta = p.active_set_delta;
    row.weak_active_rows = p.weak_active_rows;
    row.near_active_rows = p.near_active_rows;
    row.active_rows = p.active_rows;
    row.active_lower_sides = p.active_lower_sides;
    row.active_upper_sides = p.active_upper_sides;
    row.switching_ratio = p.switching_ratio;
    row.ladder = p.ladder;
    row.predicted_decrease = p.pred_df;
    row.f_trial = p.f_trial;
    row.h_trial = p.h_trial;
    row.soc_f = p.soc_f;
    row.soc_h = p.soc_h;
    row.h_lin = p.h_lin;
    row.qp_minor_iterations_total = p.qp_minor_iterations_total;
    row.qp_factorizations_total = p.qp_factorizations_total;
    row.factorizations_delta = p.factorizations_delta;
    rec.diagnostics.sqp = row;
    return rec;
}

SolveEndTraceEvent make_sqp_solve_end_event(const SqpResult &r, bool declared) {
    SolveEndTraceEvent e;
    e.engine = TraceEngine::kSqp;
    e.status = r.status;
    e.iterations = r.counters.major_iters;
    e.returned_best_iterate = r.returned_best_iterate;
    e.infeasibility_certified = r.infeasibility_certified;
    e.f = r.f;
    e.wall_seconds = r.wall_seconds;
    if (declared) {
        e.stop_reason = r.stop_reason;
        e.message = std::string_view(r.message);
        e.iterations = r.iterations;
        e.diagnostics = DeclaredDiagnosticsTrace{r.stationarity, r.feasibility, r.complementarity};
        e.work = r.work;
    }
    SqpSolveEndInfo i;
    i.convergence = r.convergence;
    i.counters = &r.counters;
    i.scaling_active = r.scaling.active;
    i.objective_scale = r.scaling.objective;
    i.row_scale_min = r.scaling.row_min;
    i.row_scale_max = r.scaling.row_max;
    i.scaled_kkt_residual = r.scaling.scaled_kkt_residual;
    i.columns_active = r.scaling.columns_active;
    i.column_spread = r.scaling.column_spread;
    i.start_level_used = r.counters.start_level_used;
    e.sqp = i;
    return e;
}

std::optional<IpqpSeed> build_ipqp_staged_seed(const WarmStart &data, Index n, Index me, Index mi) {
    // Sizes: `primal_`, `iq_lmults_` and `bound_lmults_` were checked against
    // this problem by the caller's degrade gate, and the polish widths against
    // the core at staging; only the fixing-adjusted equality count is left.
    if (detail::WarmStartAccess::eq(data).size() != me) {
        return std::nullopt;
    }
    IpqpSeed seed;
    seed.x = Vec::Zero(n);
    seed.s = Vec::Zero(mi);
    seed.lambda_e = detail::WarmStartAccess::eq(data);
    seed.lambda_i = detail::WarmStartAccess::iq(data);
    seed.zeta = Vec::Zero(n);
    seed.lambda_est_e = Vec::Zero(me);
    seed.lambda_est_i = Vec::Zero(mi);

    const WarmExtension *extension = find_ipm_polish(data);
    if (extension == nullptr) {
        seed.grade = IpqpRestartGrade::kBaseWarm;
        seed.zl = detail::WarmStartAccess::bound(data).cwiseMax(0.0);
        seed.zu = (-detail::WarmStartAccess::bound(data)).cwiseMax(0.0);
        seed.mu = 0.0; // absent: the 5.3 clamp then reads the measured floor only.
        return seed;
    }
    // The find and the decode cannot fail here -- a duplicated tag and an
    // unreadable payload were refused at staging.
    const IpmPolishData polish = deserialize_ipm_polish(extension->payload);
    // PLAN SECTION 7 NOTE (f): a non-finite `mu_` marks the extension MALFORMED and the tier
    // degrades cold, mode-local -- staging finiteness-checks the polish VECTORS but not `mu_`
    // and the decode round-trips NaN/inf bit-exactly. The core staging throw is unchanged.
    if (!std::isfinite(polish.mu)) {
        return std::nullopt;
    }
    seed.grade = IpqpRestartGrade::kFullWarm;
    seed.zl = polish.z_lower;
    seed.zu = polish.z_upper;
    seed.mu = polish.mu;
    return seed;
}

// Every STORED value of a sparse matrix is finite (compressed or not).
bool stored_values_finite(const SpMatRM &m) {
    for (Eigen::Index r = 0; r < m.outerSize(); ++r) {
        for (SpMatRM::InnerIterator it(m, r); it; ++it) {
            if (!std::isfinite(it.value())) {
                return false;
            }
        }
    }
    return true;
}

// NlpEval::all_finite screens f/grad/cE/cI and NOT the Jacobians (sqp_solver.h's
// NlpEval), which RestorationModel reads for its slack sigmas -- so a restoration
// start candidate's STORED Je/Ji values are screened by this instead.
bool jacobian_values_finite(const NlpEval &ev) {
    return stored_values_finite(ev.Je) && stored_values_finite(ev.Ji);
}

// --- EVALUATION FAILURE AT A TRIAL POINT ----------------------------
//
// The model's EvaluationError at a trial point is the same fact as a non-finite
// value there, and this driver already has the machinery for that one: a
// non-finite trial is rejected and the radius shrunk, an accepted point whose
// derivatives are not finite is rolled back. So each trial evaluation below
// catches EvaluationError -- and nothing else: every other exception propagates
// unchanged -- and hands back a bundle that reads as un-evaluable everywhere the
// driver screens (all_finite false, NaN values), counting the failure in
// SolveResult::evaluation_errors. A non-finite trial is counted there too.

void note_evaluation_error(EvaluationErrors &log, std::string what) {
    ++log.count;
    log.last_message = std::move(what);
}

// The shape eval_nlp_values hands back, every value NaN.
NlpEval unevaluable_bundle(const AssemblyEvalSeam &seam) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    NlpEval ev;
    ev.f = nan;
    ev.grad = Vec::Constant(seam.n(), nan);
    ev.ce = Vec::Constant(seam.me(), nan);
    ev.ci = Vec::Constant(seam.mi(), nan);
    ev.Je = SpMatRM(seam.me(), seam.n());
    ev.Ji = SpMatRM(seam.mi(), seam.n());
    ev.all_finite = false;
    return ev;
}

const char *nonfinite_value_name(const NlpEval &ev) {
    if (!std::isfinite(ev.f)) {
        return "objective value";
    }
    if (!ev.ce.allFinite() || !ev.ci.allFinite()) {
        return "constraint value";
    }
    if (!ev.grad.allFinite()) {
        return "objective gradient";
    }
    if (!jacobian_values_finite(ev)) {
        return "constraint Jacobian entry";
    }
    return "multiplier-weighted constraint Jacobian";
}

// The model's own values, every one of them. NlpEval::all_finite differs both ways: it
// leaves the Jacobians out and screens J^T lambda, which can overflow over finite entries.
bool model_values_finite(const NlpEval &ev) {
    return std::isfinite(ev.f) && ev.ce.allFinite() && ev.ci.allFinite() && ev.grad.allFinite() &&
           jacobian_values_finite(ev);
}

// Counts a full evaluation one of whose values is not finite; `where` completes the message.
void note_nonfinite_values(EvaluationErrors &log, const NlpEval &ev, const char *where) {
    if (!model_values_finite(ev)) {
        note_evaluation_error(log,
                              fmt::format("non-finite {} {}", nonfinite_value_name(ev), where));
    }
}

// A values-only trial evaluation (the line-search trial, the SOC point, the
// failure step, the box projection).
NlpEval trial_values(AssemblyEvalSeam &seam, const Vec &x, EvaluationErrors &log) {
    try {
        NlpEval ev = seam.eval_nlp_values(x);
        if (!ev.all_finite) [[unlikely]] {
            note_evaluation_error(log, std::string("non-finite ") + nonfinite_value_name(ev) +
                                           " at a trial point");
            // THE JUDGE MUST SEE IT. The strategy rejects a non-finite StepContext
            // up front, but it reads f and the violation h, and a -Inf in an
            // inequality row (c_I <= 0) has a violation of exactly 0: without this
            // line a trial with a finite objective and such a row is judged on f
            // alone and can be accepted. A NaN objective makes the context
            // non-finite, so every such trial takes the rejection path.
            ev.f = std::numeric_limits<double>::quiet_NaN();
            // DEFENSIVE: no derivative was read, and the zeros of a values-only bundle are no data.
            // Every reader today tests all_finite or the KKT measurement's flag first, or reads the
            // gradient anew; this guards one that would take the zeros for a stationary point.
            ev.grad.setConstant(std::numeric_limits<double>::quiet_NaN());
        }
        return ev;
    } catch (const EvaluationError &e) {
        note_evaluation_error(log, e.what());
        return unevaluable_bundle(seam);
    }
}

// A full trial evaluation (a restoration start candidate, the acceptable label's read). A
// failure is one count, thrown or not finite.
NlpEval trial_full(AssemblyEvalSeam &seam, const Vec &x, const Vec &lambda_e, const Vec &lambda_i,
                   EvaluationErrors &log, const char *where) {
    try {
        NlpEval ev = seam.eval_nlp(x, lambda_e, lambda_i);
        note_nonfinite_values(log, ev, where);
        return ev;
    } catch (const EvaluationError &e) {
        note_evaluation_error(log, e.what());
        return unevaluable_bundle(seam);
    }
}

// Every diagnostic of the returned point back to unmeasured (NaN).
void clear_diagnostics(SqpResult &out) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    out.convergence = SqpConvergence{};
    out.stationarity = nan;
    out.feasibility = nan;
    out.complementarity = nan;
    detail::engine_rows(out).feasibility_e = nan;
    detail::engine_rows(out).feasibility_i = nan;
}

// THE READING OF ONE POINT, IN TWO PARTS: the constraint values with their Jacobians, and the
// objective with its gradient. A statement about the constraints alone -- a restoration's verdict,
// a violation -- needs the first part only, so the two failures are told apart.
struct PointReading {
    NlpEval ev;          // NaN where a quantity was not measured
    std::string failure; // the first quantity that failed here, in words; empty when none did
    bool thrown = false; // `failure` is the model's own words
};

bool rows_finite(const NlpEval &ev) {
    return ev.ce.allFinite() && ev.ci.allFinite() && jacobian_values_finite(ev);
}

bool objective_finite(const NlpEval &ev) { return std::isfinite(ev.f) && ev.grad.allFinite(); }

// The constraints first: an objective that throws then leaves them measured, and constraints that
// fail end the reading. Each part is asked for once, and `skip_*` names what is not asked for: it
// has failed at this point before.
PointReading read_rows_then_objective(AssemblyEvalSeam &seam, const Vec &x, bool skip_f,
                                      bool skip_gradient) {
    PointReading r;
    const auto note = [&r](std::string words, bool thrown) {
        if (r.failure.empty()) {
            r.failure = std::move(words);
            r.thrown = thrown;
        }
    };
    try {
        r.ev = seam.eval_constraints(x);
    } catch (const EvaluationError &e) {
        r.ev = unevaluable_bundle(seam);
        note(e.what(), true);
        return r;
    }
    if (!rows_finite(r.ev)) {
        note(r.ev.ce.allFinite() && r.ev.ci.allFinite() ? "constraint Jacobian entry"
                                                        : "constraint value",
             false);
        return r;
    }
    if (!skip_f) {
        try {
            seam.add_objective_value(r.ev, x);
            if (!std::isfinite(r.ev.f)) {
                r.ev.f = std::numeric_limits<double>::quiet_NaN();
                note("objective value", false);
            }
        } catch (const EvaluationError &e) {
            note(e.what(), true);
        }
    }
    if (!skip_gradient) {
        try {
            seam.add_objective_gradient(r.ev, x);
            if (!r.ev.grad.allFinite()) {
                note("objective gradient", false);
            }
        } catch (const EvaluationError &e) {
            note(e.what(), true);
        }
    }
    r.ev.all_finite = objective_finite(r.ev);
    return r;
}

// THE BOUNDS' PRODUCTS WITHOUT THEIR PRICES. A bound's price is a component of grad L. Where that
// could not be formed the largest product is still 0 if no variable is beside a side it counts as
// active at (evaluate_kkt's activity rule): on the side, or beyond it, the product is 0 at any
// price. Otherwise it is not known: NaN, never the value at some other price.
double bound_complementarity_without_prices(const AssemblyEvalSeam &seam, const Vec &x,
                                            double bound_tol) {
    for (Index i = 0; i < x.size(); ++i) {
        const double above_lower = x(i) - seam.lower()(i);
        const double below_upper = seam.upper()(i) - x(i);
        if ((above_lower > 0.0 && above_lower <= bound_tol) ||
            (below_upper > 0.0 && below_upper <= bound_tol)) {
            return std::numeric_limits<double>::quiet_NaN();
        }
    }
    return 0.0;
}

// THE KKT MEASUREMENT OF A POINT WHOSE OBJECTIVE MAY BE MISSING. `finite` is the constraints'
// flag: it is true when x, the rows, their Jacobians and the multipliers are finite and the sum
// grad f + J^T lambda, taken with 0 for a missing gradient, does not overflow. Feasibility and the
// rows' complementarity need no objective; stationarity and the bounds' prices need its gradient.
// Without one stationarity is NaN, and so is complementarity where it depends on such a price.
SqpKkt evaluate_kkt_without_objective(const AssemblyEvalSeam &seam, const NlpEval &ev, const Vec &x,
                                      const Vec &lambda_e, const Vec &lambda_i, double bound_tol) {
    if (ev.all_finite && jacobian_values_finite(ev)) {
        return evaluate_kkt(seam, ev, x, lambda_e, lambda_i, bound_tol);
    }
    const bool gradient_measured = ev.grad.allFinite();
    NlpEval parts = ev;
    parts.f = 0.0;
    if (!gradient_measured) {
        parts.grad.setZero();
    }
    parts.all_finite = rows_finite(ev);
    SqpKkt kkt = evaluate_kkt(seam, parts, x, lambda_e, lambda_i, bound_tol);
    if (!gradient_measured && kkt.finite) { // every residual is NaN where it is not
        kkt.stationarity = std::numeric_limits<double>::quiet_NaN();
        // AND NO BOUND HAS A PRICE: J^T lambda alone is not one.
        kkt.bound_products.setConstant(std::numeric_limits<double>::quiet_NaN());
        kkt.bound_complementarity = bound_complementarity_without_prices(seam, x, bound_tol);
        kkt.complementarity = std::isnan(kkt.bound_complementarity) ? kkt.bound_complementarity
                                                                    : kkt.row_complementarity;
    }
    return kkt;
}

// The measurement of the RETURNED point in the caller's units, which a scaled solve
// takes after it has ended. `failure` is left empty when nothing failed in it, and otherwise
// says why; the failure is counted here, once.
struct FinalMeasurement {
    NlpEval ev;
    SqpKkt kkt; // `finite`: the constraints' flag (evaluate_kkt_without_objective)
    std::string failure;
    // No quantity the verdict rests on failed: everything, or, where it rests on the constraints
    // alone (SqpSolverImpl::rests_on_rows), these and their Jacobians.
    bool verdict_measured = false;
    bool gradient_measured = false;
};
FinalMeasurement final_measurement(AssemblyEvalSeam &seam, bool rests_on_rows, const Vec &x,
                                   const Vec &lambda_e, const Vec &lambda_i, double bound_tol,
                                   bool skip_f, bool skip_gradient, EvaluationErrors &log) {
    static constexpr const char *kWhere = "in the final measurement of the returned point";
    FinalMeasurement m;
    if (rests_on_rows) {
        PointReading reading = read_rows_then_objective(seam, x, skip_f, skip_gradient);
        m.ev = std::move(reading.ev);
        if (!reading.failure.empty()) {
            m.failure = reading.thrown
                            ? fmt::format("EvaluationError {}: {}", kWhere, reading.failure)
                            : fmt::format("non-finite {} {}", reading.failure, kWhere);
        }
    } else {
        try {
            m.ev = seam.eval_nlp(x, lambda_e, lambda_i);
            if (!m.ev.all_finite || !jacobian_values_finite(m.ev)) {
                m.failure = fmt::format("non-finite {} {}", nonfinite_value_name(m.ev), kWhere);
            }
        } catch (const EvaluationError &e) {
            m.ev = unevaluable_bundle(seam);
            m.failure = fmt::format("EvaluationError {}: {}", kWhere, e.what());
        }
    }
    m.kkt = evaluate_kkt_without_objective(seam, m.ev, x, lambda_e, lambda_i, bound_tol);
    m.gradient_measured = m.ev.grad.allFinite();
    if (!std::isfinite(m.ev.f)) {
        m.ev.f = std::numeric_limits<double>::quiet_NaN();
    }
    if (m.failure.empty() && !m.kkt.finite) {
        // Every value is finite and their sum is not.
        m.failure = fmt::format("non-finite {} {}", nonfinite_value_name(m.ev), kWhere);
    }
    if (!m.failure.empty()) {
        note_evaluation_error(log, m.failure);
    }
    m.verdict_measured = m.kkt.finite && (rests_on_rows || objective_finite(m.ev));
    return m;
}

// THE SHARED DIAGNOSTICS FROM A FINAL MEASUREMENT whose constraints were read, at the returned x
// and prices. A price or a gradient that was not measured leaves NaN in what reads it, and in
// nothing else.
detail::DeclaredDiagnostics declared_diagnostics_of(const FinalMeasurement &m,
                                                    const AssemblyEvalSeam &seam, const Vec &x,
                                                    const Vec &lambda_e, const Vec &lambda_i,
                                                    const Vec &z, double bound_tol) {
    detail::DeclaredDiagnostics d = detail::compute_declared_diagnostics(
        x, lambda_e, lambda_i, detail::warm_start_prices(z),
        m.gradient_measured ? m.ev.grad : Vec(Vec::Zero(x.size())), m.ev.Je, m.ev.Ji, m.ev.ce,
        m.ev.ci, seam.lower(), seam.upper(), {}, bound_tol);
    const bool prices_measured = z.allFinite();
    if (!m.gradient_measured || !prices_measured) {
        d.stationarity = std::numeric_limits<double>::quiet_NaN();
    }
    if (!prices_measured) {
        d.complementarity = std::numeric_limits<double>::quiet_NaN();
    }
    return d;
}

// THE DIAGNOSTICS OF A RETURNED POINT WHOSE FINAL MEASUREMENT IS INCOMPLETE, from its row values
// alone: feasibility, and complementarity beside the returned prices. The convergence test's own
// complementarity takes a bound's price from grad L, which is not formed here
// (bound_complementarity_without_prices). The rest is NaN, and so is everything where the rows were
// not read.
void report_measured_parts(SqpResult &out, const AssemblyEvalSeam &seam, const Vec &ce,
                           const Vec &ci, double bound_tol) {
    clear_diagnostics(out);
    auto &rows = detail::engine_rows(out);
    if (ce.size() != seam.me() || ci.size() != seam.mi() || rows.lambda_i.size() != seam.mi() ||
        out.x.size() != seam.n() || out.z.size() != seam.n() || !ce.allFinite() ||
        !ci.allFinite()) {
        rows.ce.resize(0);
        rows.ci.resize(0);
        return;
    }
    // A price that is not measured takes no part, or it would undo the feasibility too.
    const detail::DeclaredDiagnostics d = detail::compute_declared_diagnostics_from_grad_lag(
        out.x, rows.lambda_i, detail::warm_start_prices(out.z), Vec::Zero(seam.n()), ce, ci,
        seam.lower(), seam.upper(), {}, bound_tol);
    rows.feasibility_e = d.feasibility_e;
    rows.feasibility_i = d.feasibility_i;
    rows.ce = ce;
    rows.ci = ci;
    out.feasibility = detail::combine_feasibility(d.feasibility_e, d.feasibility_i);
    out.convergence.feasibility = out.feasibility;
    double products = 0.0;
    for (Index j = 0; j < ci.size(); ++j) {
        products = std::max(products, std::abs(rows.lambda_i(j)) * std::max(0.0, -ci(j)));
    }
    const double bound_products = bound_complementarity_without_prices(seam, out.x, bound_tol);
    out.convergence.complementarity = std::isnan(bound_products) ? bound_products : products;
    if (out.z.allFinite()) {
        out.complementarity = d.complementarity;
    }
}

// The derivatives of an accepted (or about-to-be-judged) point. A failure is
// not counted here: the point becomes the iterate, the iterate measurement
// finds its gradient non-finite, and the rollback (or the exit) that follows
// counts and names it -- `failure` carries the model's own words there.
void refresh_derivatives_at(AssemblyEvalSeam &seam, NlpEval &ev, const Vec &x,
                            std::string &failure) {
    try {
        seam.refresh_derivatives(ev, x);
    } catch (const EvaluationError &e) {
        failure = std::string("EvaluationError in the derivatives: ") + e.what();
        ev.grad = Vec::Constant(seam.n(), std::numeric_limits<double>::quiet_NaN());
        ev.all_finite = false;
    }
}

// The count of a derivative refresh that no rollback or exit follows (refresh_derivatives_at).
void note_derivative_failure(EvaluationErrors &log, const NlpEval &ev, const std::string &failure,
                             const char *where) {
    if (!failure.empty()) {
        note_evaluation_error(log, fmt::format("{} {}", failure, where));
    } else {
        note_nonfinite_values(log, ev, where);
    }
}

// A restoration sub-solve's own reason, for the parent's message.
std::string describe_sub_solve_failure(StopReason reason, const std::string &detail) {
    if (!detail.empty()) {
        return detail;
    }
    switch (reason) {
    case StopReason::kRestorationRefused:
        return "a restoration request inside it could not be serviced";
    case StopReason::kSubproblemFailure:
        return "its QP subproblem failed";
    default:
        return to_string(reason);
    }
}

// Which block of a subproblem is not finite, for a message.
const char *nonfinite_subproblem_name(const QpProblem &qp) {
    if (!stored_values_finite(qp.H)) {
        return "Lagrangian Hessian entry";
    }
    if (!stored_values_finite(qp.Ae) || !stored_values_finite(qp.Ai)) {
        return "constraint Jacobian entry";
    }
    if (!qp.g.allFinite()) {
        return "objective gradient";
    }
    return "constraint value";
}

// THE SUBPROBLEM'S DATA, screened before any kernel sees it: H, g, the
// two Jacobian blocks and both right-hand sides. The box is subproblem_box_legal's.
// A model whose Hessian is infinite at a point where f and c are finite (a |t|^p term
// with 1 < p < 2 at t = 0) passes every value-level check the driver makes and would
// otherwise reach the walk's dense factor.
bool subproblem_data_finite(const QpProblem &qp) {
    return qp.g.allFinite() && qp.be.allFinite() && qp.bi.allFinite() &&
           stored_values_finite(qp.H) && stored_values_finite(qp.Ae) && stored_values_finite(qp.Ai);
}

// THE SUBPROBLEM'S BOX, as every QP engine accepts it (QpProblem::validate_values): no NaN
// bound, no lower bound at +inf, no upper bound at -inf. Absent sides and crossed finite bounds
// are legal. The model's box carries none of the three (the model layer refuses NaN bounds and
// a pair with no interval; the SQP entry refuses a variable fixed at an infinity), and the
// driver's operations on it keep it so: the shift by the iterate cannot make a NaN and its one
// overflow (an iterate outside the box by more than the double range) is clamped where the
// subproblem is built (clamp_shifted_box); a trust region, a step limit or an elastic window
// only intersects it with finite or same-sided limits; an elastic slack's ceiling is a finite
// violation over a finite scale, or +inf, once the rung's data pass. Checked all the same, in
// one pass, on every problem the screen reads.
bool subproblem_box_legal(const QpProblem &qp) {
    constexpr double kInf = std::numeric_limits<double>::infinity();
    for (Index i = 0; i < qp.lower.size(); ++i) {
        const double lo = qp.lower(i);
        const double up = qp.upper(i);
        if (std::isnan(lo) || std::isnan(up) || lo == kInf || up == -kInf) {
            return false;
        }
    }
    return true;
}

// THE SCREEN ON THE PROBLEM A KERNEL IS HANDED: its data and its box, and under the
// quasi-Newton lift (qn non-null) the lifted problem the bridge passes on, whose added terms
// come from the quasi-Newton model and are not the subproblem's own data. The lift is the
// bridge's cached one, so the solve that follows reuses it: no second lift is built. It is built
// here, ahead of the engine's call, so an exception out of it is answered here (inner_boundary.h):
// a problem that cannot be lifted is not admissible.
bool subproblem_admissible(const QpProblem &qp, detail::QnLiftBridge *qn,
                           detail::InnerPlace lift_place, detail::InnerFailures *failures) {
    if (!subproblem_data_finite(qp) || !subproblem_box_legal(qp)) {
        return false;
    }
    if (qn == nullptr) {
        return true;
    }
    const QpProblem *const lifted = detail::inner_lift_of(lift_place, failures, *qn, qp);
    return lifted != nullptr && subproblem_data_finite(*lifted) && subproblem_box_legal(*lifted);
}

// A DERIVED SUBPROBLEM THE SCREEN REFUSED (an elastic rung, a second-order correction): no
// kernel is called; the answer is a kernel's kNumericalError exit at the problem's sizes, with
// no iterate, so the caller takes the route such an exit takes there.
QpSolution screened_subproblem_failure(const QpProblem &qp) {
    QpSolution qs;
    detail::refuse_broken_qp_answer(qs, qp.n(), qp.me(), qp.mi());
    return qs;
}

// THE BOX-ROUNDING PROJECTION's test: at least one component outside
// [lo, up], and none by more than kBoxRoundingUlps * eps * max(1, |bound|, ||x||inf)
// -- the rounding of a step onto a bound, x + (lo - x) landing one ulp past lo. A
// larger violation is not rounding and is left to the guard.
constexpr double kBoxRoundingUlps = 16.0;
bool outside_box_by_rounding(const Vec &x, const Vec &lo, const Vec &up) {
    const double xmag = std::max(1.0, x.lpNorm<Eigen::Infinity>());
    bool outside = false;
    for (Index i = 0; i < x.size(); ++i) {
        const double below = lo(i) - x(i);
        const double above = x(i) - up(i);
        const double v = std::max(below, above);
        if (!(v > 0.0)) {
            continue;
        }
        const double bound = below > above ? lo(i) : up(i);
        if (v > kBoxRoundingUlps * std::numeric_limits<double>::epsilon() *
                    std::max(xmag, std::abs(bound))) {
            return false;
        }
        outside = true;
    }
    return outside;
}

} // namespace

// SIZE-GUARDED RATHER THAN ASSERTED, one predicate per half: an export whose
// activity vector does not match the problem contributes 0 to that half instead
// of indexing past its end. Cost O(n + mi + nnz(Ai)), no factorization.
void detail::census_major_activity(const QpProblem &qp, const QpSolution &qs,
                                   const std::vector<bool> &prev_ineq_active,
                                   const std::vector<BoundState> &prev_bound_state, Vec &slack,
                                   SqpMajorRow &row) {
    const Index n = qp.n();
    const Index mi = qp.mi();
    // TWO O(1) SIZE COMPARISONS, NOT qp.validate() -- kkt_assembly.h's rule and
    // its reason: Eigen's asserts are gone under NDEBUG, so `bi - Ai x` on an
    // inconsistent problem is an unguarded Release read.
    if (qp.bi.size() != mi) {
        throw std::invalid_argument(fmt::format(
            "census_major_activity: qp.bi has size {}, expected {} (= qp.mi())", qp.bi.size(), mi));
    }
    if (qp.Ai.cols() != n) {
        throw std::invalid_argument(
            fmt::format("census_major_activity: qp.Ai has {} columns, expected {} (= qp.n())",
                        qp.Ai.cols(), n));
    }
    const bool have_rows = static_cast<Index>(qs.ineq_active.size()) == mi;
    const bool have_bounds = static_cast<Index>(qs.bound_state.size()) == n;
    Index delta = 0;

    if (have_rows) {
        for (Index k = 0; k < mi; ++k) {
            const auto kk = static_cast<std::size_t>(k);
            const bool now = qs.ineq_active[kk];
            // A SHORT (or empty) previous vector IS the empty set, which is
            // exactly what the first reporting major must compare against.
            const bool before = kk < prev_ineq_active.size() && prev_ineq_active[kk];
            delta += (now != before) ? 1 : 0;
            row.active_rows += now ? 1 : 0;
        }
    }
    if (have_bounds) {
        for (Index j = 0; j < n; ++j) {
            const auto jj = static_cast<std::size_t>(j);
            const BoundState now = qs.bound_state[jj];
            const BoundState before =
                jj < prev_bound_state.size() ? prev_bound_state[jj] : BoundState::kFree;
            delta += (now != before) ? 1 : 0;
            row.active_lower_sides +=
                (now == BoundState::kAtLower || now == BoundState::kFixed) ? 1 : 0;
            row.active_upper_sides +=
                (now == BoundState::kAtUpper || now == BoundState::kFixed) ? 1 : 0;
        }
    }
    row.active_set_delta = delta;

    if (have_rows && mi > 0 && qs.lambda_i.size() == mi) {
        const double gate =
            kWeakActivityMargin * std::max(1.0, qs.lambda_i.lpNorm<Eigen::Infinity>());
        for (Index k = 0; k < mi; ++k) {
            if (qs.ineq_active[static_cast<std::size_t>(k)] && std::abs(qs.lambda_i(k)) <= gate) {
                ++row.weak_active_rows;
            }
        }
    }
    if (have_rows && mi > 0 && qs.x.size() == n && !qs.x_stands_in) {
        slack.noalias() = qp.Ai * qs.x;
        slack = qp.bi - slack;
        const double gate = kWeakActivityMargin * std::max(1.0, slack.lpNorm<Eigen::Infinity>());
        for (Index k = 0; k < mi; ++k) {
            if (!qs.ineq_active[static_cast<std::size_t>(k)] && slack(k) <= gate) {
                ++row.near_active_rows;
            }
        }
    }
}

void detail::accumulate_ipqp_counters(IpqpCounters &total, const IpqpCounters &one) {
    total.ipqp_iters += one.ipqp_iters;
    total.ipqp_factorizations += one.ipqp_factorizations;
    total.ipqp_symbolic_analyses += one.ipqp_symbolic_analyses;
    total.ipqp_solves += one.ipqp_solves;
    total.ipqp_pattern_verifies += one.ipqp_pattern_verifies;
    // Peak/last: rho_demanded_max folds by max, rho_demanded_last is a
    // per-subproblem status overwritten by the most recently folded value --
    // see IpqpCounters' own doc comment for why summing "last" is wrong.
    total.ipqp_rho_demanded_max = std::max(total.ipqp_rho_demanded_max, one.ipqp_rho_demanded_max);
    total.ipqp_rho_demanded_last = one.ipqp_rho_demanded_last;
    total.ipqp_inertia_retries += one.ipqp_inertia_retries;
    total.ipqp_iters_at_elevated_rho += one.ipqp_iters_at_elevated_rho;
    total.ipqp_ladder_reclimbs += one.ipqp_ladder_reclimbs;
    total.ipqp_iters_ladder_armed_no_advance += one.ipqp_iters_ladder_armed_no_advance;
    total.ipqp_pivot_reroute_primal += one.ipqp_pivot_reroute_primal;
    total.ipqp_pivot_reroute_dual_fallback += one.ipqp_pivot_reroute_dual_fallback;
    // Status, overwritten, not summed -- see IpqpCounters' own doc comment.
    total.ipqp_final_inertia_read = one.ipqp_final_inertia_read;
    total.ipqp_reg_decreases += one.ipqp_reg_decreases;
    total.ipqp_reg_increases += one.ipqp_reg_increases;
    total.ipqp_prox_center_updates += one.ipqp_prox_center_updates;
    total.ipqp_restart_repairs += one.ipqp_restart_repairs;
    total.ipqp_restart_shift_max =
        std::max(total.ipqp_restart_shift_max, one.ipqp_restart_shift_max);
    total.ipqp_mu_adopted += one.ipqp_mu_adopted;
    total.ipqp_warm_restart_abandoned += one.ipqp_warm_restart_abandoned;
    total.ipqp_declined_pinned += one.ipqp_declined_pinned;
    // MARKER, NOT A COUNT: max-folded, not summed -- a once-per-solve major index whose fold
    // identity is 0 (never retired). Summing two nonzero readings would report an impossible
    // major; see IpqpCounters' doc comment (docs/notes/2026-08-m6-w1-ipqp-spec.md:615-617).
    total.ipqp_tier_retired_after =
        std::max(total.ipqp_tier_retired_after, one.ipqp_tier_retired_after);
    total.ipqp_face_uncertain += one.ipqp_face_uncertain;
    total.ipqp_refine_accepted += one.ipqp_refine_accepted;
    total.ipqp_refine_refused += one.ipqp_refine_refused;
    total.ipqp_to_refine += one.ipqp_to_refine;
    total.ipqp_to_ssn += one.ipqp_to_ssn;
    total.ipqp_to_walk += one.ipqp_to_walk;
    total.ipqp_escapes += one.ipqp_escapes;
    // The five-way escape census. Each sums; the sum-to-ipqp_escapes
    // invariant is asserted by callers (see the reusable test helper), not
    // enforced here.
    total.ipqp_escape_budget += one.ipqp_escape_budget;
    total.ipqp_escape_stall += one.ipqp_escape_stall;
    total.ipqp_escape_indefinite += one.ipqp_escape_indefinite;
    total.ipqp_escape_numerical += one.ipqp_escape_numerical;
    total.ipqp_escape_infeasible_suspect += one.ipqp_escape_infeasible_suspect;
    total.ipqp_alpha_p_min = std::min(total.ipqp_alpha_p_min, one.ipqp_alpha_p_min);
    total.ipqp_alpha_d_min = std::min(total.ipqp_alpha_d_min, one.ipqp_alpha_d_min);
    // The read-disclosure instrument: SUMMED, the ordinary fold.
    total.ipqp_read_kept_tight_sides += one.ipqp_read_kept_tight_sides;
    total.ipqp_read_barrier_noise_sides += one.ipqp_read_barrier_noise_sides;
    // The mu0/mu-floor fire counters: SUMMED, the ordinary fold.
    total.ipqp_mu0_derived += one.ipqp_mu0_derived;
    total.ipqp_mu0_fallbacks += one.ipqp_mu0_fallbacks;
    total.ipqp_mu_floor_binds += one.ipqp_mu_floor_binds;
    // A3's fire counter: SUMMED, the ordinary fold.
    total.ipqp_ladder_zero_trial_skips += one.ipqp_ladder_zero_trial_skips;
}

SqpResult SqpSolverImpl::solve(const NlpModel &model) {
    // The shared clock on THIS overload too (the boundary is
    // stated per public entry). It has no argument refusal of its own, so the
    // clock starts first and the start_point() read it delegates through is
    // inside it.
    const auto entry = std::chrono::steady_clock::now();
    SqpResult out = solve(model, model.start_point());
    out.wall_seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - entry).count();
    return out;
}

void SqpSolverImpl::attach_ledger(Ledger *ledger, std::string label_prefix) {
    ledger_ = ledger;
    label_prefix_ = std::move(label_prefix);
    solve_counter_ = 0;
    engine_->attach_ledger(ledger, label_prefix_ + "_qp");
}

void SqpSolverImpl::set_options(SqpOptions o) {
    if (solve_in_flight_ || public_solve_in_flight_) {
        throw std::logic_error(
            "SqpSolver::set_options: a solve is in flight on this driver; options may only be "
            "replaced between calls");
    }
    // (1) VALIDATE FIRST. A throw here has touched nothing.
    validate(o);

    // (2) BUILD THE REPLACEMENT INTO A TEMPORARY. A throw here -- QpEngine's
    // constructor allocates a BorderState -- leaves the live engine and the live
    // options exactly as they were. The experimental configuration is resolved once, here,
    // right after validate(); nothing reads the container after that.
    SqpExperimental fresh_experimental = resolve_sqp_experimental(o.experimental);
    auto fresh = std::make_unique<QpEngine>(engine_qp_options(o), o.common.threads,
                                            o.linear.dense_policy, fresh_experimental.qp);
    fresh->set_dump(qp_dump_config(o, dump_solver_id_));
    if (ledger_ != nullptr) {
        fresh->attach_ledger(ledger_, label_prefix_ + "_qp");
        // The record labels are a per-DRIVER sequence. Carrying the counter is
        // what keeps them counting across the rebuild instead of restarting at
        // `<prefix>_qp_0` beside the one already in the ledger.
        fresh->adopt_solve_counter(engine_->solve_counter());
    }

    // (3) COMMIT. Nothing below can throw.
    engine_ = std::move(fresh);
    experimental_ = fresh_experimental; // a plain struct of scalars: cannot throw
    // All FOUR lazy engines below hold their own COPY of the QpOptions taken at
    // first use, so dropping them is both necessary (a stale copy would outlive
    // the replacement) and sufficient (there is no other cached option state on
    // them). The four are the two tier engines, the elastic ladder's own tier
    // instance and the cap retry's walk engine. `ipqp_trace_` stays on the driver and
    // re-applies at the next first-use construction.
    ssn_engine_.reset();
    ipqp_engine_.reset();
    elastic_ipqp_engine_.reset();
    // AND THE CAP-RETRY'S OWN WALK ENGINE, on exactly the same
    // terms: it holds a COPY of the QpOptions taken at first use, with one
    // field -- max_iter -- deliberately different, so a stale copy would
    // outlive the replacement and would retry at the OLD tolerances. The cap it
    // was built at is reset with it so the next first use re-derives one.
    cap_retry_engine_.reset();
    cap_retry_engine_cap_ = 0;
    algebra_retry_engine_.reset();
    kernel_engine_.reset();
    kernel_rung_engine_.reset();
    // NOEXCEPT BY CONSTRUCTION, which is why it is safe here AFTER the engine
    // swap rather than fused with it: SqpOptions is an
    // aggregate of scalars, enums, QpOptions and std::function/std::vector
    // members, every one of whose move assignments is itself noexcept, so this
    // cannot throw and leave the new engine standing beside the old options.
    // That is not a hope -- tests/solver/test_options.cpp static_asserts
    // std::is_nothrow_move_assignable_v<SqpOptions>, so a future field whose
    // move assignment CAN throw is a compile error there rather than a silent
    // hole here; when that day comes, move this assignment above the swap and
    // commit both together.
    opts_ = std::move(o);
}

void SqpSolverImpl::use_active_set_kernel(bool on, bool walk_behind) {
    if (solve_in_flight_) {
        throw std::logic_error("SqpSolverImpl::use_active_set_kernel: a solve is in flight");
    }
#if !defined(HVEN_HAS_QP_KERNEL)
    if (on) {
        throw std::invalid_argument("SqpSolverImpl::use_active_set_kernel: this build does "
                                    "not contain the kernel");
    }
#endif
    active_set_kernel_ = on;
    walk_behind_kernel_ = walk_behind;
}

void SqpSolverImpl::use_elastic_multiplier_stop(bool on) {
    if (solve_in_flight_) {
        throw std::logic_error("SqpSolverImpl::use_elastic_multiplier_stop: a solve is in flight");
    }
    elastic_stop_on_ = on;
}

// THE TWO CONSTRUCTORS AND THE DESTRUCTOR, ALL THREE OUT OF LINE.
// Each of them instantiates the two console `unique_ptr` members'
// deleters -- a constructor for its own unwind path, the destructor for the
// obvious reason -- and this is the translation unit where those types are
// complete.
// VALIDATION BEFORE CONSTRUCTION.
// Both constructors below take their options THROUGH this function, in the
// `opts_` mem-initializer, and `opts_` is declared before `engine_` -- so the
// whole SqpOptions value is accepted before the first engine exists. Before
// this round the call sat in the constructor BODY, which ran after
// `make_unique<QpEngine>(opts.qp, opts.common.threads)`; since that applies
// that count to a `SymmetricFactor`, a negative `common.threads` was refused by
// the FACTOR's validator ("SymmetricFactor: num_threads must be >= 0 ...")
// rather than by `validate` ("SqpSolver: common.threads (-1) must
// be >= 0 ..."). Same refusal, wrong message, and A10 asks for this one.
const SqpOptions &SqpSolverImpl::validated(const SqpOptions &opts) {
    validate(opts);
    return opts;
}

SqpSolverImpl::SqpSolverImpl(const SqpOptions &opts)
    : opts_(validated(opts)), experimental_(resolve_sqp_experimental(opts_.experimental)),
      engine_(std::make_unique<QpEngine>(engine_qp_options(opts), opts.common.threads,
                                         opts.linear.dense_policy, experimental_.qp)) {
    engine_->set_dump(qp_dump_config(opts_, dump_solver_id_));
}

SqpSolverImpl::SqpSolverImpl(const SqpOptions &opts, RestorationSubDriverTag)
    : opts_(validated(opts)), experimental_(resolve_sqp_experimental(opts_.experimental)),
      engine_(std::make_unique<QpEngine>(engine_qp_options(opts), opts.common.threads,
                                         opts.linear.dense_policy, experimental_.qp)),
      allow_restoration_(false), is_restoration_sub_driver_(true) {
    engine_->set_dump(qp_dump_config(opts_, dump_solver_id_));
}

// OUT OF LINE FOR THE FORWARD-DECLARED SINKS. Defaulted, and
// deliberately here rather than in the header: the two `unique_ptr` members'
// deleters are instantiated at this point, where both types are complete, so no
// consumer of `sqp/sqp_solver.h` has to see `trace/console_trace_sink.h`
// (or the `fmt/color.h` it pulls) to destroy a driver.
SqpSolverImpl::~SqpSolverImpl() = default;

// A second solve on this driver would run through the running one's QP engines,
// counters, clock and callback state.
PublicSolveScope SqpSolverImpl::enter_public_solve() {
    refuse_public_solve_in_flight();
    return PublicSolveScope(public_solve_in_flight_);
}

void SqpSolverImpl::refuse_public_solve_in_flight() const {
    if (public_solve_in_flight_) {
        throw std::logic_error("SqpSolver::solve: a solve is in flight on this driver; another may "
                               "only be started between calls");
    }
}

void SqpSolverImpl::attach_trace(TraceSink *sink) {
    // BETWEEN SOLVES ONLY, on `set_options`' rule: the effective
    // sink is composed at solve entry and fixed for the solve, so a change made
    // mid-solve -- from inside a callback -- could not take effect in it. This
    // says so rather than silently deferring.
    if (solve_in_flight_ || public_solve_in_flight_) {
        throw std::logic_error(
            "SqpSolver::attach_trace: a solve is in flight on this driver; the trace sink may "
            "only be replaced between calls");
    }
    user_trace_ = sink;
    // Kept coherent between solves as well, so a caller reading the effect of
    // this call before the next solve sees what it attached. Solve entry
    // recomposes.
    ipqp_trace_ = sink;
    if (ipqp_engine_ != nullptr) {
        ipqp_engine_->attach_trace(sink);
    }
}

void SqpSolverImpl::emit_trace_route(const IpqpRouteTraceEvent &event) const {
    if (ipqp_trace_ != nullptr) {
        ipqp_trace_->on_ipqp_route(event);
    }
}

void SqpSolverImpl::emit_trace_qp_mode(const QpModeTraceEvent &event) const {
    if (ipqp_trace_ != nullptr) {
        ipqp_trace_->on_qp_mode(event);
    }
}

void SqpSolverImpl::emit_trace_fallback_verdict(const SqpFallbackVerdictTraceEvent &event) const {
    if (ipqp_trace_ != nullptr) {
        ipqp_trace_->on_fallback_verdict(event);
    }
}

void SqpSolverImpl::emit_trace_iter(const IterationRecord &record) const {
    if (ipqp_trace_ != nullptr) {
        ipqp_trace_->on_iter(IterTraceEvent{record});
    }
}

namespace {

MessageTraceEvent make_sqp_message(MessageKind kind, std::optional<Index> iter) {
    MessageTraceEvent m;
    m.engine = TraceEngine::kSqp;
    m.kind = kind;
    m.severity = default_message_severity(kind);
    m.iteration = iter;
    return m;
}

} // namespace

template <class Build> void SqpSolverImpl::emit_message(Build &&build) const {
    if (ipqp_trace_ != nullptr) {
        ipqp_trace_->on_message(build());
    }
}

void SqpSolverImpl::emit_note(MessageKind kind, Index iter) const {
    emit_message([&] { return make_sqp_message(kind, iter); });
}

void SqpSolverImpl::publish_stop_at(Index iter, StopReason reason, std::string detail) {
    publish_stop(reason, std::move(detail));
    if (is_restoration_sub_driver_ ||
        (reason != StopReason::kCallbackStop && reason != StopReason::kStopRequested)) {
        return;
    }
    emit_message([&] {
        MessageTraceEvent m = make_sqp_message(MessageKind::kStopAtIteration, iter);
        m.s = reason == StopReason::kStopRequested ? "token" : "callback";
        return m;
    });
}

void SqpSolverImpl::emit_solve_end(const SqpResult &result) {
    if (ipqp_trace_ != nullptr) {
        ipqp_trace_->on_solve_end(make_sqp_solve_end_event(result, true));
    }
    trace_solve_open_ = false;
}

void SqpSolverImpl::abort_trace_solve() noexcept {
    if (trace_solve_open_) {
        trace_solve_open_ = false;
        if (ipqp_trace_ != nullptr) {
            ipqp_trace_->on_solve_abort();
        }
    }
}

// The two model-taking overloads are wrappers. Each validates the model's box,
// borrows it into a bridge that lives exactly as long as the call, and delegates
// to its bridge-taking twin: the same argument checks fire in the same order
// with the same messages, and the solve they run is the same solve.
//
// The bridge is built per call, deliberately. Laying it walks the model's three
// derivative patterns once (model/nlp_model_assembly.h) -- real work, outside
// the timed region below because it is setup, and paid per solve rather than
// per major. A caller who solves the same model repeatedly and does not want
// to pay it can hold its own NlpModelAssembly and call the bridge-taking
// overload directly, which is the whole reason that overload is public.
SqpResult SqpSolverImpl::solve(const NlpModel &model, const Vec &x0) {
    return solve(model, x0, SolveBudget{});
}

SqpResult SqpSolverImpl::solve(const NlpModel &model, const Vec &x0, SolveBudget budget) {
    require_declared_box(model);
    // THE SHARED CLOCK, at THIS public entry and immediately after the
    // argument check above. The bridge lay below is real
    // work -- it walks the model's three derivative patterns -- and it is work
    // this call takes on, so it belongs inside the boundary the shared
    // `wall_seconds` states. The bridge-taking overload sets the field too;
    // this assignment overwrites it with the wider, truer measurement, which
    // is the whole reason the boundary is stated per overload.
    const auto entry = std::chrono::steady_clock::now();
    NlpModelAssembly bridge{borrow_model(model), opts_.common.infinite_bound};
    // THE OUTER STAMP IS CARRIED DOWN: the
    // delegate used to take a stamp of its OWN, below the bridge lay, and
    // IterationEvent::elapsed_seconds then omitted the lay while
    // SqpResult::wall_seconds included it -- two boundaries for one call.
    SqpResult out = solve_from_entry(bridge, x0, budget, entry);
    out.wall_seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - entry).count();
    return out;
}

SqpResult SqpSolverImpl::solve(const NlpModel &model, const Vec &x0,
                               const detail::SqpWarmState &warm, SolveBudget budget) {
    require_declared_box(model);
    // The shared clock, on the same boundary as the cold model overload above
    // and for the same reason: the bridge lay is this call's work.
    const auto entry = std::chrono::steady_clock::now();
    NlpModelAssembly bridge{borrow_model(model), opts_.common.infinite_bound};
    // The outer stamp, carried down; see the cold model overload above.
    SqpResult out = solve_from_entry(bridge, x0, warm, budget, entry);
    out.wall_seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - entry).count();
    return out;
}

SqpResult SqpSolverImpl::solve(NlpModelAssembly &bridge, const Vec &x0) {
    return solve(bridge, x0, SolveBudget{});
}

SqpResult SqpSolverImpl::solve(NlpModelAssembly &bridge, const Vec &x0, SolveBudget budget) {
    return solve_from_entry(bridge, x0, budget, std::nullopt);
}

void SqpSolverImpl::adopt_bridge_threshold(const NlpModelAssembly &bridge) {
    if (bridge.infinite_bound() != opts_.common.infinite_bound) {
        throw std::invalid_argument(fmt::format(
            "SqpSolver::solve: the bridge was laid under infinite_bound = {}, and this solve's "
            "common.infinite_bound is {}. A bridge reads its box once, under its own threshold; "
            "lay it under {} (NlpModelAssembly(model, {})) or solve it under {}",
            bridge.infinite_bound(), opts_.common.infinite_bound, opts_.common.infinite_bound,
            opts_.common.infinite_bound, bridge.infinite_bound()));
    }
    solve_absent_bounds_ = bridge.absent_bounds() + bridge.model().absent_bounds();
}

SqpResult
SqpSolverImpl::solve_from_entry(NlpModelAssembly &bridge, const Vec &x0, SolveBudget budget,
                                std::optional<std::chrono::steady_clock::time_point> outer_entry) {
    // THE SHARED CLOCK'S START: the FIRST statement of the public entry, this overload having no
    // argument refusal of its own -- the bridge validated its box when it laid
    // its structures. An earlier placement started it AFTER the seam lay below, which left the
    // one piece of setup this entry does outside the boundary the field
    // claims. It brackets everything this call takes on -- the seam lay, the
    // warm ingest, solve_impl, the ledger record and the export snapshot --
    // and is a DIFFERENT boundary from `t0` below, which is this engine's
    // older measurement and survives as timing.engine_seconds.
    //
    // OR THE OUTER ENTRY'S OWN STAMP, when a model-taking
    // overload delegated here: that call's boundary opened before its bridge
    // lay, and one public call has one boundary.
    const auto entry = outer_entry.value_or(std::chrono::steady_clock::now());
    // THE SAME INSTANT, for IterationEvent::elapsed_seconds: one
    // stamp serves the shared wall clock and the per-iteration clock alike.
    entry_time_ = entry;
    event_count_ = 0;
    // A DEFERRAL LEFT STANDING BY A CALLBACK THAT THREW is applied here, before
    // anything reads the callable -- and so is one parked by
    // a SINK method during the previous solve.
    apply_pending_iteration_callback(/*at_solve_entry=*/true);
    // The seam is laid ONCE per solve, for the same reason the bridge is: it
    // is setup, not iteration. The seam binds the claim-stream interface the
    // bridge derives from; the bridge itself stays in this frame and rides
    // into solve_impl for the restoration phase's one Level 1 read.
    adopt_bridge_threshold(bridge);
    AssemblyEvalSeam seam{bridge};
    // A COLD SOLVE, unconditionally: staging is gone, so this
    // entry has no warm-start source to consult and runs the same solve it
    // always ran when nothing was staged -- a default-constructed SqpWarmState.
    // The tier seed is still cleared, for the reason the native overload below
    // states.
    ipqp_staged_seed_.reset();
    payload_polish_ignored_ = 0;
    const detail::SqpWarmState warm{};
    // Timed around solve_impl ALONE -- never around model construction,
    // x0/warm setup above, or record_solve's own ledger bookkeeping
    // below -- per ledger.h's SqpSolveRecord::wall_seconds note
    // (informational, never asserted).
    const auto t0 = std::chrono::steady_clock::now();
    SqpResult out = solve_column_scaled(seam, bridge, x0, warm, budget);
    const auto t1 = std::chrono::steady_clock::now();
    SqpResult done = record_solve(std::move(out), std::chrono::duration<double>(t1 - t0).count());
    // THE EXPORT'S ONE CAPTURE, last: "completed" is a public solve() that
    // returned, and everything that could still throw has run.
    capture_completed_warm_start(done, seam, bridge);
    done.wall_seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - entry).count();
    return done;
}

SqpResult SqpSolverImpl::solve(NlpModelAssembly &bridge, const Vec &x0,
                               const detail::SqpWarmState &warm, SolveBudget budget) {
    return solve_from_entry(bridge, x0, warm, budget, std::nullopt);
}

SqpResult
SqpSolverImpl::solve_from_entry(NlpModelAssembly &bridge, const Vec &x0,
                                const detail::SqpWarmState &warm, SolveBudget budget,
                                std::optional<std::chrono::steady_clock::time_point> outer_entry) {
    // THE NATIVE ROUTE BUILDS NO TIER SEED, so it must still CLEAR one: a
    // previous solve that armed one and never entered the tier would otherwise
    // seed this solve's first subproblem. Same reason the
    // payload route's own consume clears it first.
    ipqp_staged_seed_.reset();
    payload_polish_ignored_ = 0;
    // The shared clock, on the same boundary as the budgeted bridge overload
    // above: after this entry's own refusal, and BEFORE the seam lay -- or the
    // model-taking caller's own stamp, carried down.
    const auto entry = outer_entry.value_or(std::chrono::steady_clock::now());
    // THE SAME INSTANT, for IterationEvent::elapsed_seconds.
    entry_time_ = entry;
    event_count_ = 0;
    // Both parked kinds, as at the entry above.
    apply_pending_iteration_callback(/*at_solve_entry=*/true);
    adopt_bridge_threshold(bridge);
    AssemblyEvalSeam seam{bridge};
    // Same timing scope as the 2-arg overload above.
    const auto t0 = std::chrono::steady_clock::now();
    SqpResult out = solve_column_scaled(seam, bridge, x0, warm, budget);
    const auto t1 = std::chrono::steady_clock::now();
    SqpResult done = record_solve(std::move(out), std::chrono::duration<double>(t1 - t0).count());
    capture_completed_warm_start(done, seam, bridge);
    // THE SHARED CLOCK, a DIFFERENT boundary from the one above:
    // it runs from this public entry -- after the argument refusals -- to the
    // return, so the seam lay, the warm ingest, the ledger record and the
    // export snapshot are all inside it. The older measurement survives
    // unchanged as SqpResult::timing.engine_seconds.
    done.wall_seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - entry).count();
    return done;
}

// --- THE PAYLOAD OVERLOADS: the shared protocol ---------------
//
// The hand-over checks run HERE, in the caller's frame, for the reason the
// staging call ran them: they are the refusals a caller can act on without
// knowing which problem the value will meet, and a caller standing at this
// entry is the last frame that still holds the value it built. Everything that
// needs a PROBLEM -- the block lengths and the declaration stamp -- waits for
// consume_payload, below the seam lay.

SqpResult SqpSolverImpl::solve(const NlpModel &model, const Vec &x0, const WarmStart &warm,
                               SolveBudget budget) {
    // THE MODEL'S OWN DEFECT FIRST, before the payload is looked at and before
    // the bridge lay: a model that cannot describe a problem is not worth a
    // derivative-pattern walk, and its diagnostic is the more actionable one.
    require_declared_box(model);
    // The shared clock, on the same boundary as every other model-taking
    // overload: the bridge lay is this call's work.
    const auto entry = std::chrono::steady_clock::now();
    NlpModelAssembly bridge{borrow_model(model), opts_.common.infinite_bound};
    // The outer stamp, carried down; see the cold model overload above.
    SqpResult out = solve_from_entry(bridge, x0, warm, budget, entry);
    out.wall_seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - entry).count();
    return out;
}

SqpResult SqpSolverImpl::solve(NlpModelAssembly &bridge, const Vec &x0, const WarmStart &warm,
                               SolveBudget budget) {
    return solve_from_entry(bridge, x0, warm, budget, std::nullopt);
}

SqpResult
SqpSolverImpl::solve_from_entry(NlpModelAssembly &bridge, const Vec &x0, const WarmStart &warm,
                                SolveBudget budget,
                                std::optional<std::chrono::steady_clock::time_point> outer_entry) {
    // THE HAND-OVER CHECKS, in the order the staging call ran them and with
    // the same messages, less the entry name: the core's own consistency (with
    // the multipliers-only seed named), finiteness on every core block, and the
    // known extension decoded and checked against the core beside it. They run
    // HERE rather than in the public wrapper so that a model-taking caller
    // meets them in the order it always did -- after its own box refusal and
    // after the bridge lay.
    require_consistent_core(warm);
    require_finite_core(warm);
    validate_staged_polish(warm);

    // The shared clock, after this entry's own refusals and before the seam
    // lay -- or the model-taking caller's own stamp, carried down.
    const auto entry = outer_entry.value_or(std::chrono::steady_clock::now());
    // THE SAME INSTANT, for IterationEvent::elapsed_seconds.
    entry_time_ = entry;
    event_count_ = 0;
    // Both parked kinds, as at the entry above.
    apply_pending_iteration_callback(/*at_solve_entry=*/true);
    adopt_bridge_threshold(bridge);
    AssemblyEvalSeam seam{bridge};
    // THE PAYLOAD'S ONE INGEST, after the lay so the dimensions and the key are
    // this solve's. It also owns the tier-seed reset and the polish-ignored
    // count for this call.
    const detail::SqpWarmState native = consume_payload(seam, bridge, x0, warm);
    const auto t0 = std::chrono::steady_clock::now();
    SqpResult out = solve_column_scaled(seam, bridge, x0, native, budget);
    const auto t1 = std::chrono::steady_clock::now();
    SqpResult done = record_solve(std::move(out), std::chrono::duration<double>(t1 - t0).count());
    capture_completed_warm_start(done, seam, bridge);
    done.wall_seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - entry).count();
    return done;
}

SqpResult SqpSolverImpl::record_solve(SqpResult out, double wall_seconds) {
    // THE WALL TIME, REPORTED. Written here rather than at each of
    // solve_impl's exits for the same reason the proximal carry below is:
    // this function is the ONE point every public solve() overload funnels
    // through, and it is also the only frame that HOLDS the measurement --
    // the clock brackets solve_impl from outside, so no exit inside it can
    // see its own duration.
    out.timing.engine_seconds = wall_seconds;
    // THE SHARED ITERATION COUNT: the TOP-LEVEL major count.
    // Nested restoration majors are NOT added -- they are in `counters`, and
    // this field answers "how many majors did the solve I asked for take".
    // Written here rather than in finish() for the reason the wall time above
    // is: this is the ONE point every public overload funnels through, and it
    // is the only one the non-finite-start exit reaches too, which bypasses
    // finish() entirely.
    out.iterations = out.counters.major_iters;
    // THE POLISH-IGNORED COUNT, REPORTED. Written here for the
    // reason the two above are: consume_payload runs one frame ABOVE
    // solve_impl, so no exit inside the solve can see the number, and this is
    // the ONE point every public overload -- including the non-finite-start
    // exit that bypasses finish() -- funnels through.
    //
    // AND ALSO WRITTEN IN solve_impl, BEFORE THE TRACE EMISSION:
    // the `sqp.solve.end` event carries the whole counters object and is
    // emitted one frame BELOW this one, so this assignment alone left the
    // trace reporting 0 where the result and the ledger reported 1. Both
    // assignments read the same member, with nothing between them that can
    // move it, so the trace, the returned result and the ledger record agree
    // by construction. See solve_impl's note.
    out.counters.polish_ignored = payload_polish_ignored_;
    // THE PROXIMAL CARRY, EXPORTED. Stamped here rather than in
    // make_warm_start because make_warm_start is static (it is called from
    // a context with no `SqpSolver&`) while the accumulator is per-driver
    // state, and because this function is the ONE point every public
    // solve() overload funnels through -- solve_impl has a dozen exits and
    // stamping at each would be a dozen chances to miss one.
    //
    // GATED ON A NONZERO SIGMA, which is what makes the whole block free at
    // the shipped default: at `qp_mode == QpMode::kWalk` no SSN subproblem
    // runs, `ssn_prox_sigma_out_` is still 0.0, and the emitted SqpWarmState
    // is byte-for-byte the one this driver has always emitted -- the two
    // centre vectors stay empty and `has_prox_center` stays false. See
    // sqp_warm_state.h's THE COST GATE.
    //
    // THE GATE IS THE SIGMA, NOT THE CENTRE, and those are two different
    // high-water marks (see the members): a solve whose ladder armed only
    // on subproblems that ESCAPED exports a real sigma with BOTH centre
    // vectors empty. That is the honest reading, and sqp_warm_state.h's own
    // field note already admits the shape ("n, or empty").
    if (ssn_prox_sigma_out_ > 0.0) {
        detail::SqpWarmState &native = detail::SqpWarmAccess::mutable_state(out.sqp_warm_start);
        native.has_prox_center = true;
        native.prox_sigma = ssn_prox_sigma_out_;
        native.prox_center_x = ssn_prox_center_x_out_;
        native.prox_center_lambda = ssn_prox_center_lambda_out_;
    }
    if (ledger_ != nullptr) {
        SqpSolveRecord rec;
        rec.label = fmt::format("{}_{}", label_prefix_, solve_counter_);
        rec.status = out.status;
        rec.counters = out.counters;
        // Flat copies of a subset of `counters` above, for direct field
        // access -- see ledger.h's SqpSolveRecord note for why these
        // duplicate rather than replace `counters` (which remains the
        // complete, authoritative source every one of these is copied
        // from, here, in the same statement list, so the two can never
        // disagree).
        rec.start_level_used = out.counters.start_level_used;
        rec.full_step_majors = out.counters.diagnostics.full_step_majors;
        rec.watchdog_restores = out.counters.watchdog_restores;
        rec.soc_steps = out.counters.soc_steps;
        rec.soc_applied = out.counters.diagnostics.soc_applied;
        rec.border_refine_steps = out.counters.diagnostics.border_refine_steps;
        rec.eqp_refine_steps = out.counters.diagnostics.eqp_refine_steps;
        // FACTORIZATIONS_SAVED -- see ledger.h for the full definition and
        // why it is derived exactly this way rather than from
        // qp_factorizations directly.
        rec.factorizations_saved = out.counters.start_level_used == StartLevel::kHot ? 1 : 0;
        // The three SSN columns, copied from the same `out.counters` in
        // the same statement list as the seven above -- see ledger.h's
        // SqpSolveRecord for why they duplicate rather than replace
        // `counters.ssn`, which stays the authoritative source and carries
        // all six fields.
        rec.ssn_iters = out.counters.diagnostics.ssn.ssn_iters;
        rec.ssn_bulk_flips = out.counters.diagnostics.ssn.ssn_bulk_flips;
        rec.ssn_escapes = out.counters.diagnostics.ssn.ssn_escapes;
        rec.wall_seconds = wall_seconds;
        ledger_->record(rec);
        ++solve_counter_;
    }
    return out;
}

// --- WARM-START CURRENCY: THE TWO PUBLIC ENTRIES AND THEIR TWO HOOKS ---

detail::SqpWarmState SqpSolverImpl::consume_payload(const AssemblyEvalSeam &seam,
                                                    const NlpModelAssembly &bridge, const Vec &x0,
                                                    const WarmStart &data) {
    // The tier's seed is per solve and spent once; nothing may leak from the
    // previous one. Same for the polish-ignored count this call may raise.
    ipqp_staged_seed_.reset();
    payload_polish_ignored_ = 0;

    // THE MULTIPLIERS-ONLY SEED, decided once and read four times below.
    // An EMPTY `primal_` is the seed form: the payload carries prices
    // and no point, and this call's own `x0` is the start. `require_consistent
    // _core` has already refused the half-empty shapes at the hand-over, so an
    // empty `primal_` here implies an empty `bound_lmults_` beside it.
    const bool multipliers_only = detail::WarmStartAccess::primal(data).size() == 0;

    // THE DECLARATION THIS CALL BINDS, read ONCE and used by both checks below
    // -- the sizes and the stamp have to be answered against the same reading,
    // and on a provider whose declaration() does real work one reading is also
    // the cheaper shape.
    const AssemblyDeclaration &declaration = bridge.declaration();

    // THE SIZES, against that problem -- the check that had nowhere to stand at
    // staging time.
    //
    // THE EQUALITY COUNT IS FIXING-ADJUSTED, matching what the stamp hashes. A
    // fixed-variable treatment's internal rows are the TREATMENT's, not the
    // declaration's, and the currency does not carry them. The subtraction is
    // inert today -- NlpModelAssembly's fixing_rows_ is 0 by construction, so
    // seam.me() would give the same number -- and is written anyway because a
    // provider that did append fixing rows would pass the stamp check, which
    // subtracts them, and then be refused on eq_lmults_ size: two refusals
    // disagreeing about one declaration. The other three widths have no
    // treatment that moves them.
    const Index declared_eq = declaration.equality_rows - declaration.fixing_rows;

    // THE MODE-LOCAL COLD DEGRADE UNDER kIpqp IS GONE.
    // It stood here, and it returned a cold SqpWarmState
    // where kWalk and kSsn threw, so the SAME payload against the SAME problem
    // was refused or silently discarded depending on which QP kernel the
    // driver happened to be configured for -- an identity check whose answer
    // depended on something identity has nothing to do with. The mode-local
    // cold grade is RETIRED for this case: the block lengths and the stamp below now refuse
    // in EVERY mode. Two earlier tests pinned the old behaviour and were rewritten
    // as declared flips (test_sqp_warm_currency.cpp,
    // KIpmRefusesAWrongSizedPayloadLikeKWalk /
    // KIpmRefusesAStampMismatchLikeKWalk).

    const auto check_size = [](const char *block, Index held, Index declared) {
        if (held != declared) {
            throw std::invalid_argument(fmt::format(
                "SqpSolver::solve: warm-start payload block {0} holds {1} entries but the "
                "problem this solve binds declares {2} -- every block of the currency is stated "
                "over the DECLARED problem, at exactly its dimensions",
                block, held, declared));
        }
    };
    // THE ROW BLOCKS ARE CHECKED ON BOTH FORMS: they are what a seed carries,
    // so an omitted or mis-sized one is exactly the defect that matters there.
    check_size("eq_lmults_", detail::WarmStartAccess::eq(data).size(), declared_eq);
    check_size("iq_lmults_", detail::WarmStartAccess::iq(data).size(), seam.mi());
    // THE TWO PRIMAL-SPACE BLOCKS ARE SKIPPED ON THE SEED FORM, because their
    // emptiness IS the form -- checking them would refuse a multipliers-only
    // payload for being one. The half-empty shape they would otherwise catch
    // was already refused at the hand-over, by require_consistent_core.
    if (!multipliers_only) {
        check_size("primal_", detail::WarmStartAccess::primal(data).size(), seam.n());
        check_size("bound_lmults_", detail::WarmStartAccess::bound(data).size(), seam.n());
    }

    // AND THE STAMP, after the sizes and against the same problem. Sizes first,
    // deliberately: every size mismatch implies a stamp mismatch, and "block
    // eq_lmults_ holds 3, this problem declares 5" is the more actionable of the
    // two diagnostics when both are true.
    //
    // THE DECLARATION KEY, not the layout key: what this value claims is the
    // PROBLEM it was taken on, while the layout key would additionally claim an
    // engine's own claim order and partition count -- which would refuse every
    // cross-engine hand-off.
    const DeclarationKey live = declaration_key(declaration);
    if (!(detail::WarmStartAccess::key(data) == live)) {
        throw std::invalid_argument(fmt::format(
            "SqpSolver::solve: the warm-start payload was taken under declaration key {0:#x} but "
            "the problem this solve binds keys {1:#x} -- the value describes a different declared "
            "problem. The key covers the declared dimensions (with any fixed-variable treatment's "
            "own rows subtracted) and the declared bound STRUCTURE, so one of those moved. The "
            "payload is refused rather than silently dropped -- in EVERY qp_mode -- so re-export "
            "against the current declaration.",
            detail::WarmStartAccess::key(data).digest(), live.digest()));
    }

    // --- THE PRESERVED-SEED INGEST -----------------------------------------
    // Built HERE and never through `to_sqp_warm_start`, which collapses `zL`/`zU` into
    // `SqpWarmState`'s single SIGNED `z` -- lossy at a two-sided bound. Flow (a) is untouched in
    // every mode; this is flow (b)'s own input.
    //
    // THE SEED FORM YIELDS AN EMPTY STAGED SEED: every field
    // build_ipqp_staged_seed reads is either the primal block or the polish
    // extension's (zL, zU, mu), and a multipliers-only payload has neither a
    // point for those prices nor -- once the extension is ignored, below -- a
    // pair to read. The tier then starts from the multipliers alone, which is
    // what the payload actually carried.
    if (opts_.qp_mode == QpMode::kIpqp && !multipliers_only) {
        ipqp_staged_seed_ = build_ipqp_staged_seed(data, seam.n(), seam.me(), seam.mi());
    }

    // --- THE MULTIPLIERS-ONLY SEED ----------------------------
    //
    // TESTED BEFORE THE CROSSOVER BRANCH BELOW, and that order is the whole
    // point. `to_sqp_warm_start` installs bound duals inferred from the polish
    // extension's (z_lower, z_upper) pair AND from the inequality values --
    // every one of them a statement about the EXPORTER's point. This solve
    // stands at `x0`. Running that branch on a seed would attribute activity
    // nothing measured here, so the extension is DROPPED and COUNTED instead
    // (`SqpCounters::polish_ignored`, written through record_solve).
    //
    // `warm.x = x0` is what makes the level resolve at all: prepare_solve's
    // `warm_dims_plausible` requires `warm.x.size() == n`, so the earlier
    // shape -- which copied an EMPTY `primal_` into `warm.x` -- failed that
    // gate and resolved kCold with the multipliers silently DROPPED. This line is
    // the behaviour change that fixed it.
    //
    // The three vectors the ingest reads (`x`, `lambda_e`, `lambda_i`) are all
    // populated and finite -- the hand-over checked the two row blocks and the
    // caller's own `x0` is validated by solve_impl -- so the object resolves
    // kSeeded through the ORDINARY seeded gate. Nothing here special-cases the
    // level.
    if (multipliers_only) {
        if (find_ipm_polish(data) != nullptr) {
            ++payload_polish_ignored_;
        }
        detail::SqpWarmState warm;
        warm.x = x0;
        warm.lambda_e = detail::WarmStartAccess::eq(data);
        warm.lambda_i = detail::WarmStartAccess::iq(data);
        // SIZED AND ZERO, not the payload's empty block: `z` is never ingested
        // by this engine on any route, and a sized zero vector is what every
        // other producer here hands over for "no bound prices to offer".
        warm.z = Vec::Zero(seam.n());
        warm.ineq_active.assign(static_cast<std::size_t>(seam.mi()), 0);
        warm.bound_active.assign(static_cast<std::size_t>(seam.n()), 0);
        warm.qp_working_set = WorkingSet(seam.n(), seam.mi());
        warm.structure_hash = 0;
        warm.valid = true;
        return warm;
    }

    // THE CROSSOVER, when the value carries the interior-point engine's own
    // hand-off. to_sqp_warm_start is THE bridge and nothing here duplicates it:
    // it re-derives the activity hint from the (z_lower, z_upper) pair and the
    // inequality values against THIS problem's box -- which is what this call
    // adds and the hand-over could not, the box. Its find and decode cannot
    // fail here; a duplicated tag and a malformed payload were refused at the
    // hand-over.
    if (find_ipm_polish(data) != nullptr) {
        return detail::to_sqp_warm_state(data, seam.lower(), seam.upper(), live);
    }

    // CORE-ONLY -- the shape every producer that is not this project's
    // interior-point engine emits. The four blocks go across verbatim; NO
    // ACTIVITY IS ATTRIBUTED, because the currency's core carries none and
    // inventing one would hand the first subproblem a working set nothing
    // measured.
    //
    // The activity vectors are SIZED AND ZERO-FILLED rather than left empty --
    // a caller reads all-zero, never size 0, as "no activity" -- and the
    // working set is an all-free WorkingSet(n, mi), which the ingest's own
    // dimension gate requires and kSeeded reads as an empty hint.
    //
    // structure_hash STAYS 0: it fingerprints assembled matrices this value
    // never saw and could not carry, which is what caps the level at kSeeded.
    detail::SqpWarmState warm;
    warm.x = detail::WarmStartAccess::primal(data);
    warm.lambda_e = detail::WarmStartAccess::eq(data);
    warm.lambda_i = detail::WarmStartAccess::iq(data);
    warm.z = detail::WarmStartAccess::bound(data);
    warm.ineq_active.assign(static_cast<std::size_t>(seam.mi()), 0);
    warm.bound_active.assign(static_cast<std::size_t>(seam.n()), 0);
    warm.qp_working_set = WorkingSet(seam.n(), seam.mi());
    warm.structure_hash = 0;
    warm.valid = true;
    return warm;
}

void SqpSolverImpl::capture_completed_warm_start(SqpResult &out, const AssemblyEvalSeam &seam,
                                                 const NlpModelAssembly &bridge) {
    // A FAILED CHECK SKIPS THE CAPTURE rather than throwing: a throw here would
    // destroy a solved result the caller was about to receive, after
    // record_solve had already run, to report a defect in a side product.
    const auto skip_capture = [this] {
        completed_warm_ = WarmStart{};
        solve_completed_ = false;
    };

    // MODEL SPACE IS DECLARED SPACE HERE, so the blocks are the solution's own
    // vectors with no mapping in between. What is enforced is only that they are
    // at the widths the currency promises -- every exit of the loop writes all
    // four at those widths, so these are guards, not expectations, and CLAUDE.md
    // section 4 forbids leaning on Eigen's asserts, which Release compiles out.
    //
    // A ROW BLOCK REPORTED EMPTY exports as the declared-width zero vector: a
    // solve that priced no rows has no prices to carry, and the currency's
    // lengths are the declared ones unconditionally. `primal_` gets no such
    // rule -- a zero POINT is a real point, and inventing one would put a value
    // in the payload no solve ever stood at.
    const auto row_block = [](const Vec &reported, Index declared, Vec &dst) {
        if (reported.size() == 0) {
            dst = Vec::Zero(declared);
            return true;
        }
        if (reported.size() != declared) {
            return false;
        }
        dst = reported;
        return true;
    };

    if (out.x.size() != seam.n() || out.z.size() != seam.n()) {
        skip_capture();
        return;
    }
    WarmStart captured;
    detail::WarmStartAccess::primal(captured) = out.x;
    detail::WarmStartAccess::bound(captured) = detail::warm_start_prices(out.z);
    if (!row_block(detail::engine_rows(out).lambda_e, seam.me(),
                   detail::WarmStartAccess::eq(captured)) ||
        !row_block(detail::engine_rows(out).lambda_i, seam.mi(),
                   detail::WarmStartAccess::iq(captured))) {
        skip_capture();
        return;
    }

    // AS OF THIS SOLVE. Read here rather than at export so a re-lay between the
    // two cannot stamp these blocks with a key they were never taken under.
    // THE DECLARATION KEY -- see the consume side above for why it is that one
    // and not the bridge's layout key.
    //
    // UNDER THE SAME SKIP DISCIPLINE, because it is the one statement here that
    // CALLS OUT of this function: declaration_key can refuse (its fixing-row
    // split) and declaration() is a provider entry that may validate. Neither
    // is reachable through NlpModelAssembly today, but a promise with one
    // unguarded call at its head is not one.
    try {
        detail::WarmStartAccess::key(captured) = declaration_key(bridge.declaration());
    } catch (const std::exception &) {
        skip_capture();
        return;
    }

    // NO EXTENSIONS: this engine produces none.
    completed_warm_ = std::move(captured);
    solve_completed_ = true;
    // AND ONTO THE RESULT. The shared base carries the currency as
    // a SNAPSHOT taken here, at solve exit, while the seam and the bridge are
    // still valid -- so a caller reads it off the value it was returned rather
    // than off a driver that has gone on solving. This engine's export is NEVER
    // nullopt: every exit, the non-finite start included, returns a finite
    // point with zero multipliers and a valid stamp.
    out.warm_start = completed_warm_;
}

// ===========================================================================
// THE PROBLEM-SCALING LAYER'S DRIVER-SIDE HALF.
//
// detail/model/problem_scaling.h carries the transformation and its inverse;
// sqp/assembly_eval_seam.cpp applies it. What is here is the three things
// only the driver can do: decide the factors once per solve, keep the
// restoration phase out of the scaled space, and map everything back at the one
// export boundary this driver has.
// ===========================================================================

Index SqpSolverImpl::install_solve_scaling(AssemblyEvalSeam &seam, const Vec &x0) const {
    // `force_row_scaling_` is the column layer's kAuto engagement: a solve
    // its gate called badly scaled runs the row/objective layer too.
    if (!opts_.row_scaling && !force_row_scaling_) {
        // Not merely "install the identity": nothing is installed at all, so the
        // seam keeps the inactive value it was born with and every apply site in
        // it stays behind a false predicate. This is the shipped default.
        return 0;
    }
    // ONE evaluation, at the start point, and the factors it yields are FIXED
    // for the solve -- adaptive rescaling is a declared non-goal of this layer, not an
    // omission. eval_nlp is used rather than a narrower moment because the rule
    // reads the gradient AND both Jacobians, which is exactly that moment's
    // bill; the seam is still unscaled here, so what comes back is in the
    // caller's units, which is what the rule is defined over.
    const NlpEval at_x0 = seam.eval_nlp(x0, Vec(), Vec());
    detail::ScalingRule rule;
    rule.max_gradient = opts_.scaling_max_gradient;
    rule.factor_limit = opts_.scaling_factor_max;
    // kAuto's engagement alone (the caller did not ask for the row layer) takes the
    // one-sided objective rule: problem_scaling.h, `amplify_objective`.
    rule.amplify_objective = opts_.row_scaling;
    rule.power_of_two_rows = experimental_.row_scaling_power_of_two;
    seam.install_scaling(detail::compute_problem_scaling(at_x0.grad, at_x0.Je, at_x0.Ji, rule));
    return 1;
}

// ===========================================================================
// THE COLUMN LAYER'S DRIVER-SIDE HALF. detail/sqp/column_scaling.h
// carries the transformation, the rule and the scaled model; this is the one entry
// that decides the factors, runs solve_impl in the scaled variables, and maps the
// answer back. It sits OUTSIDE solve_impl so that everything inside -- the trust
// region, the funnel, SOC, the elastic ladder and restoration (whose feasibility
// model is built around `bridge.model()`, here the scaled one) -- runs on ONE
// consistent problem; the only inner reads of the layer are the two hand-off
// members (sqp_solver.h).
// ===========================================================================

SqpResult SqpSolverImpl::solve_column_scaled(AssemblyEvalSeam &seam, NlpModelAssembly &bridge,
                                             const Vec &x0, const detail::SqpWarmState &warm,
                                             SolveBudget budget) {
    if (opts_.column_scaling == SqpColumnScaling::kOff) {
        return solve_impl(seam, bridge, x0, warm, budget);
    }
    const Index n = seam.n();
    // solve_impl's own refusals, handed to it unscaled so they throw as they
    // always did and the rule never evaluates a point no solve would accept.
    if (&seam.aggregate() != &bridge || x0.size() != n || !x0.allFinite() ||
        variable_fixed_at_infinity(seam.lower(), seam.upper()) >= 0) {
        return solve_impl(seam, bridge, x0, warm, budget);
    }
    // THE POINT THE RULE READS: where the ingest gate admits the solve to stand
    // (sqp_solver.h: a seeded ingest the dual clamp later degrades stands on x0).
    // warm.x when solve_impl's ingest gate would take it (a ceiling above kCold,
    // plausible dimensions, finite vectors -- `ingest_allowed` there); else x0. Either is
    // projected onto the box iff project_start_point, as solve_impl projects it.
    const bool warm_point = opts_.common.start_level != StartLevel::kCold && warm.valid &&
                            warm.x.size() == n && warm.lambda_e.size() == seam.me() &&
                            warm.lambda_i.size() == seam.mi() && warm.qp_working_set.n() == n &&
                            warm.qp_working_set.mi() == seam.mi() && warm.x.allFinite() &&
                            warm.lambda_e.allFinite() && warm.lambda_i.allFinite();
    // THE CARRIED DECISION (SqpWarmState::column_factors): a warm start the ingest
    // gate admits and that records the factors its producer ran under hands them on
    // as they are -- no probe, no rule -- so a warm chain keeps its cold root's
    // variables. Anything else runs the rule.
    detail::ColumnScaling cs;
    Index probe_evals = 0;
    // The carried record is also refused when the scaled start point or scaled warm
    // vectors it would produce are not all finite: a warm start degrades to the rule,
    // it never throws.
    // THE POLICY THIS SOLVE WOULD RUN THE RULE UNDER, which a carried decision must match: the
    // mode, the gate and the factor limit as the rule receives them, the no-data floor. A record
    // made under any other policy (or under none: a hand-built one) is not taken -- the rule runs,
    // with its confirmation read -- so a decision never outlives the settings that justified it.
    detail::ColumnDecisionPolicy policy;
    policy.mode = static_cast<int>(opts_.column_scaling);
    policy.threshold =
        opts_.column_scaling == SqpColumnScaling::kAuto ? opts_.column_scaling_threshold : 1.0;
    policy.factor_limit = column_factor_limit();
    policy.no_data_floor = detail::kColumnNoDataFloor;
    bool use_carried = warm_point && warm.column_policy == policy &&
                       carried_column_factors_usable(warm.column_factors, n, column_factor_limit());
    if (use_carried) {
        const Vec &f = warm.column_factors;
        use_carried = x0.cwiseQuotient(f).allFinite() && warm.x.cwiseQuotient(f).allFinite() &&
                      (warm.z.size() != n || warm.z.cwiseProduct(f).allFinite());
    }
    if (use_carried) {
        cs = carried_column_scaling(warm.column_factors);
    } else {
        Vec x_rule = warm_point ? warm.x : x0;
        // Projected as solve_impl projects the point it stands on: x0, and since 0.2.2 warm.x.
        if (opts_.project_start_point) {
            x_rule = x_rule.cwiseMax(seam.lower()).cwiseMin(seam.upper());
        }
        // THE JACOBIANS ALONE -- the rule reads nothing else -- through the moment the
        // warm-start probe uses, and counted as that probe is: one `evals_values`,
        // charged by solve_impl before its emission (column_probe_evals_).
        NlpEval at;
        at.grad = Vec::Zero(n);
        at.ce = Vec::Zero(seam.me());
        at.ci = Vec::Zero(seam.mi());
        at.Je = SpMatRM(seam.me(), n);
        at.Ji = SpMatRM(seam.mi(), n);
        seam.jacobians_only(at, x_rule);
        detail::ColumnScalingRule rule;
        rule.factor_limit = column_factor_limit();
        rule.threshold =
            opts_.column_scaling == SqpColumnScaling::kAuto ? opts_.column_scaling_threshold : 1.0;
        cs = detail::compute_column_scaling(n, at.Je, at.Ji, rule);
        probe_evals = 1;
        // THE CONFIRMATION READ (column_scaling.h): a rule that would install factors is
        // re-run on the entrywise max of this read and one at column_probe_point. If that
        // does not fire, the spread was the start point's (a column small only because its
        // variable sits near a zero of its derivatives), not the problem's: nothing is
        // installed. If it does, the one-point factors stand unchanged. Charged as the
        // first probe is.
        if (cs.active) {
            // A confirmation that cannot be made is a veto: no finite probe point, a read
            // that throws EvaluationError (the model valid at the start but not here), or a
            // read with a non-finite stored Jacobian entry. Only the model's own
            // EvaluationError is caught; the attempted read is charged either way.
            const std::optional<Vec> probe =
                detail::column_probe_point(x_rule, seam.lower(), seam.upper());
            bool confirmed_usable = false;
            NlpEval at2;
            if (probe) {
                at2.grad = Vec::Zero(n);
                at2.ce = Vec::Zero(seam.me());
                at2.ci = Vec::Zero(seam.mi());
                at2.Je = SpMatRM(seam.me(), n);
                at2.Ji = SpMatRM(seam.mi(), n);
                probe_evals = 2;
                try {
                    seam.jacobians_only(at2, *probe);
                    confirmed_usable = jacobian_values_finite(at2);
                } catch (const EvaluationError &) {
                    confirmed_usable = false;
                }
            }
            if (!confirmed_usable) {
                cs.active = false;
                cs.cols = Vec();
            } else {
                const detail::ColumnScaling confirmed =
                    detail::compute_column_scaling(n, detail::abs_max_merge(at.Je, at2.Je),
                                                   detail::abs_max_merge(at.Ji, at2.Ji), rule);
                if (!confirmed.active) {
                    cs = confirmed;
                }
            }
        }
    }

    // THE SCALED PROBLEM MUST STAY REPRESENTABLE (column_scaling.h, OVERFLOW): a factor set
    // under which a positive lower or a negative upper bound, or x0, divided by its factor leaves
    // the double range is not installed, as a confirmation that cannot be made is not. Such a
    // bound would otherwise become an infinity on the wrong side, which describes no point, and
    // such an x0 a non-finite one (which the solve refuses).
    if (cs.active && !column_factors_representable(bridge, x0, cs.cols)) {
        cs.active = false;
        cs.cols = Vec();
    }

    // THE HAND-OFF, for exactly the length of the inner call, a throw included. The
    // SSN prox block record_solve attaches from the four members below holds
    // scaled-space vectors on a fired solve, so it is cleared here too.
    struct Handoff {
        SqpSolverImpl &self;
        bool fired;
        ~Handoff() {
            self.column_units_ = nullptr;
            self.column_caller_seam_ = nullptr;
            self.force_row_scaling_ = false;
            self.column_probe_evals_ = 0;
            self.column_report_set_ = false;
            self.column_report_spread_ = 1.0;
            self.column_report_min_ = 1.0;
            self.column_report_max_ = 1.0;
            if (fired) {
                self.ssn_prox_sigma_out_ = 0.0;
                self.ssn_prox_center_sigma_out_ = 0.0;
                self.ssn_prox_center_x_out_ = Vec();
                self.ssn_prox_center_lambda_out_ = Vec();
            }
        }
    };

    if (!cs.active) {
        // NOT SCALED: the kOff solve, plus the probe's count (0 on a carried
        // decision) and the spread the rule read; the decision rides the export.
        SqpResult out;
        {
            const Handoff handoff{*this, false};
            column_probe_evals_ = probe_evals;
            column_report_set_ = true;
            column_report_spread_ = cs.spread;
            out = solve_impl(seam, bridge, x0, warm, budget);
        }
        detail::SqpWarmState &carried = detail::SqpWarmAccess::mutable_state(out.sqp_warm_start);
        carried.column_factors = Vec::Ones(n);
        carried.column_policy = policy;
        return out;
    }

    const Vec &d = cs.cols;
    auto scaled_model = std::make_shared<const detail::ColumnScaledModel>(bridge.model(), d,
                                                                          bridge.infinite_bound());
    // THE SCALED BOX IS ALREADY READ: the scaled model divides the box as the
    // caller's threshold reads it, so an absent side is an infinity and stays one;
    // a finite scaled bound is a real one however large, and the scaled bridge
    // takes every finite value as real.
    NlpModelAssembly scaled_bridge{scaled_model, std::numeric_limits<double>::infinity()};
    AssemblyEvalSeam scaled_seam{scaled_bridge};

    // THE WARM START, IN: x~ = x / d and z~ = z * d (a bound price is a gradient
    // coordinate); the row prices are unchanged because no row is scaled here.
    // Everything that lives in the scaled space -- the radius, the funnel width,
    // the regularization pair, the hot factorization, the prox block -- is not
    // carried (the row layer's own ingest refusal, for the same reasons), and
    // neither is a payload's interior-point tier seed, which is built in the
    // caller's variables: the tier cold-starts.
    detail::SqpWarmState scaled_warm = warm;
    if (scaled_warm.x.size() == n) {
        scaled_warm.x.array() /= d.array();
    }
    if (scaled_warm.z.size() == n) {
        scaled_warm.z.array() *= d.array();
    }
    drop_scaled_space_state(scaled_warm);
    scaled_warm.tr_radius = -1.0;
    ipqp_staged_seed_.reset();
    const Vec scaled_x0 = x0.cwiseQuotient(d);

    SqpResult out;
    {
        const Handoff handoff{*this, true};
        column_units_ = &d;
        column_caller_seam_ = &seam;
        force_row_scaling_ = opts_.column_scaling == SqpColumnScaling::kAuto;
        column_probe_evals_ = probe_evals;
        column_report_set_ = true;
        column_report_spread_ = cs.spread;
        column_report_min_ = cs.col_min;
        column_report_max_ = cs.col_max;
        out = solve_impl(scaled_seam, scaled_bridge, scaled_x0, scaled_warm, budget);
    }
    detail::SqpWarmState &carried = detail::SqpWarmAccess::mutable_state(out.sqp_warm_start);
    carried.column_factors = d;
    carried.column_policy = policy;
    return out;
}

void SqpSolverImpl::map_column_scaled_answer(SqpResult &out) {
    AssemblyEvalSeam &seam = *column_caller_seam_;
    const Vec &d = *column_units_;
    const Index n = seam.n();
    const bool feasibility_price = finish_exported_feasibility_price_;
    if (out.x.size() == n) {
        out.x.array() *= d.array();
    }
    // The bound price, mapped; replaced below where it is re-measured.
    if (out.z.size() == n) {
        out.z.array() /= d.array();
    }
    const bool ask = missing_at_return_.measurable(rests_on_rows(out.status));
    if (!ask) {
        // A POINT THAT HAS JUST FAILED IS NOT EVALUATED AGAIN, and what was measured in the scaled
        // variables is not the caller's. The row values are: they are read in the caller's box.
        if (missing_at_return_.f) {
            out.f = std::numeric_limits<double>::quiet_NaN();
        }
        report_measured_parts(out, seam, Vec(detail::engine_rows(out).ce),
                              Vec(detail::engine_rows(out).ci), opts_.common.feasibility_tol);
    }
    const bool measurable = ask && out.x.size() == n && out.x.allFinite() &&
                            detail::engine_rows(out).lambda_e.size() == seam.me() &&
                            detail::engine_rows(out).lambda_i.size() == seam.mi();
    if (measurable) {
        // RE-MEASURED ON THE CALLER'S MODEL at the returned point and prices, so the
        // terminal residuals and the bound prices describe the problem the caller
        // posed rather than being mapped back through the factors.
        const FinalMeasurement measured = final_measurement(
            seam, rests_on_rows(out.status), out.x, detail::engine_rows(out).lambda_e,
            detail::engine_rows(out).lambda_i, opts_.common.feasibility_tol, missing_at_return_.f,
            missing_at_return_.gradient, out.evaluation_errors);
        ++out.counters.evals_full;
        const SqpKkt &k = measured.kkt;
        // The value read here, or NaN: the held one is the caller's to rounding only where the
        // solve scaled the objective.
        out.f = measured.ev.f;
        if (feasibility_price && out.status == SolveStatus::kInfeasible) {
            returned_rows_ = detail::linearized_rows(out.x, measured.ev);
        }
        // THE BOUND PRICE FOLLOWS WHAT finish EXPORTED: the feasibility problem's own
        // price (finish's note on the adopting restoration exits, every status) is
        // not a measurement of this model, so it stays the mapped one; grad L's is
        // re-measured, and stays the mapped one where the measurement had no gradient to
        // form it with.
        if (!feasibility_price && !finish_cleared_prices_ && k.finite &&
            measured.gradient_measured) {
            out.z = k.z;
        }
        if (k.finite) {
            record_terminal_kkt(out, k);
            const detail::DeclaredDiagnostics dd = declared_diagnostics_of(
                measured, seam, out.x, detail::engine_rows(out).lambda_e,
                detail::engine_rows(out).lambda_i, out.z, opts_.common.feasibility_tol);
            // Each shared diagnostic is replaced only where the inner solve MEASURED it:
            // a NaN there means unmeasured (sqp_solver_types.h) and stays NaN.
            if (!std::isnan(out.stationarity)) {
                out.stationarity = dd.stationarity;
            }
            auto &rows = detail::engine_rows(out);
            if (!std::isnan(rows.feasibility_e)) {
                rows.feasibility_e = dd.feasibility_e;
            }
            if (!std::isnan(rows.feasibility_i)) {
                rows.feasibility_i = dd.feasibility_i;
            }
            out.feasibility = detail::combine_feasibility(rows.feasibility_e, rows.feasibility_i);
            if (!std::isnan(out.complementarity)) {
                out.complementarity = dd.complementarity;
            }
        } else {
            report_measured_parts(out, seam, measured.ev.ce, measured.ev.ci,
                                  opts_.common.feasibility_tol);
        }
        if (!measured.failure.empty()) {
            settle_verdict(out, measured.verdict_measured, measured.failure);
        }
    }
    // THE EXPORTED WARM START, in the caller's variables, stripped of the
    // scaled-space state its ingest would refuse anyway.
    detail::SqpWarmState &w = detail::SqpWarmAccess::mutable_state(out.sqp_warm_start);
    if (w.x.size() == n) {
        w.x.array() *= d.array();
    }
    if (w.z.size() == n) {
        w.z = detail::warm_start_prices(out.z.size() == n ? out.z : Vec(w.z.cwiseQuotient(d)));
    }
    drop_scaled_space_state(w);
    w.tr_radius = -1.0;
}

void SqpSolverImpl::finish_columns(SqpResult &out) {
    if (column_caller_seam_ == nullptr || columns_finished_) {
        return;
    }
    // An exception of another type that this last evaluation throws still leaves
    // solve(); what the solve had reached is kept for last_result().
    try {
        map_column_scaled_answer(out);
    } catch (...) {
        keep_interrupted_answer(std::move(out));
        throw;
    }
    columns_finished_ = true;
}

// THE ONE PLACE `infeasibility_certified` IS SET (sqp_solver_impl.h has the conditions).
void SqpSolverImpl::prove_returned_infeasibility(const AssemblyEvalSeam &caller_seam,
                                                 SqpResult &out) {
    const std::optional<detail::LinearizedRows> rows = std::exchange(returned_rows_, std::nullopt);
    if (out.status != SolveStatus::kInfeasible || last_stop_reason_ != StopReason::kNone ||
        !finish_exported_feasibility_price_ || !rows) {
        return;
    }
    // The weights are the feasibility problem's prices. Any other source of weights can be tried in
    // the same way after this one: the check judges each by itself. It refuses rows of a point
    // other than the returned one: those of a restored point that was given up say nothing here.
    detail::LinearizedInfeasibility reading = detail::prove_linearized_infeasible(
        out.x, *rows, caller_seam.lower(), caller_seam.upper(), detail::engine_rows(out).lambda_e,
        detail::engine_rows(out).lambda_i, opts_.common.infinite_bound);
    out.infeasibility_certified = reading.proved;
    proved_distance_ = std::move(reading.distance);
}

SqpResult SqpSolverImpl::solve_impl(AssemblyEvalSeam &seam, NlpModelAssembly &bridge, const Vec &x0,
                                    const detail::SqpWarmState &warm, SolveBudget budget) {
    // THE IN-FLIGHT GUARD, AND THE ONE SITE IT IS SET FROM. The four public
    // solve() overloads NEST -- solve(model) -> solve(model, x0) -> solve(bridge,
    // x0) -> here -- so a flag set at each of them would double-set on the
    // outer chain and the inner set would throw against the outer. This
    // function is where every public path arrives exactly once. Cleared on
    // every exit, a throw included; read by set_options().
    //
    // IT IS A BOOL, NOT A DEPTH COUNT, and that rests on two invariants:
    // (1) solve_impl is the SINGLE site the flag is set from, and
    // (2) the restoration phase runs on a DISTINCT nested SqpSolver object
    // (see allow_restoration_), so it never re-enters this object's guard. A
    // bool is exact under both, and the public handle refuses a second solve on
    // the SAME driver (enter_public_solve). Should a path that does not come
    // through the handle ever re-enter solve_impl on it, the inner scope's exit
    // would clear the flag while the outer solve is still running -- at which
    // point this must become a depth counter, not a flag.
    struct SolveInFlightGuard {
        bool &flag_;
        explicit SolveInFlightGuard(bool &f) : flag_(f) { flag_ = true; }
        ~SolveInFlightGuard() { flag_ = false; }
    } solve_guard(solve_in_flight_);
    // THE STOP REASON AND THE INTERRUPTED RESULT ARE THIS CALL'S.
    last_stop_reason_ = StopReason::kNone;
    stop_detail_.clear();
    unmeasured_reason_.clear();
    inner_failures_ = {};
    interrupted_ready_ = false;
    caller_guard_acceptable_ = false;
    validate(budget);

    // THE ARGUMENT REFUSALS RUN FIRST, ahead of the `begin` line, and the
    // ordering is the contract rather than a preference.
    //
    // They are recoverable API refusals, so a refused call must write NOTHING.
    // Emitting first and throwing second left the sink's open-solve count
    // raised, and every later solve on it then reported `"depth":1`.
    //
    // `begin` now means "the arguments were accepted and the solve was
    // entered". The block below is the body's own validation, moved VERBATIM.
    const Index n = seam.n();
    // The seam and the bridge must name ONE provider. Restoration builds its
    // feasibility model from the bridge while every evaluation goes through the
    // seam, so two different providers here would solve one problem and
    // linearize another -- silently, with no crash and no bad status, surfacing
    // only as convergence that makes no sense. One pointer compare per solve.
    if (&seam.aggregate() != &bridge) {
        throw std::invalid_argument(
            "SqpSolver::solve: the evaluation seam and the bridge name different providers; "
            "restoration reads the bridge while every evaluation goes through the seam, so the "
            "two must be laid over one aggregate");
    }
    if (x0.size() != n) {
        throw std::invalid_argument(fmt::format(
            "SqpSolver::solve: x0 has size {}, expected {} (= model.n())", x0.size(), n));
    }
    // A NON-FINITE x0 IS CALLER INPUT, so it is rejected rather than
    // reported as a status -- the same treatment as a NaN trust_region_initial, and
    // for the same reason. Left unchecked it would be certified
    // kOptimal in zero majors: every model quantity at such a point is
    // NaN and the running-maximum residuals swallow NaN whole (see
    // evaluate_kkt's NON-FINITE ITERATES note). A NaN reached by the
    // ITERATION rather than supplied by the caller is a different thing
    // and is reported as kNumericalError below.
    if (!x0.allFinite()) {
        throw std::invalid_argument(
            "SqpSolver::solve: x0 contains a NaN or infinite entry; the start point must be "
            "finite in every coordinate");
    }
    if (const Index fixed = variable_fixed_at_infinity(seam.lower(), seam.upper()); fixed >= 0) {
        throw std::invalid_argument(fmt::format(
            "SqpSolver::solve: variable {0} has equal but non-finite bounds (lower={1}, "
            "upper={2}); a fixed variable needs a finite value",
            fixed, seam.lower()(fixed), seam.upper()(fixed)));
    }
    // The box is checked at the model boundary, not here. See
    // require_declared_box at the top of this file for why the check sits there:
    // the box this loop reads is `seam.lower()`/`seam.upper()`, materialized from
    // the bridge's declaration and n-sized by construction, so there is nothing
    // left to compare at this point. The model-taking solve() overloads validate
    // the model's own two returns before a bridge is built over them, and a
    // caller who supplies a bridge directly had its box validated when the
    // bridge laid.

    // THE OUT-OF-BOX START POINT, under
    // `SqpOptions::project_start_point` and nowhere else.
    //
    // WHY HERE. It is after the two argument refusals -- so a NaN `x0` is still
    // refused rather than projected, which it could not be anyway -- and above
    // the `begin` line, so the whole solve, its trace and its counters describe
    // ONE point: the one the loop below actually stands on. Below this block
    // `*x0_used` is that point and the caller's own vector is not read again.
    //
    // THE RULE is `min(max(x, l), u)` componentwise, which is the rule
    // `NlpProblemModel::start_point()` already applies to the origin
    // (src/model/nlp_problem_model.cpp) -- the same operation on a different
    // input, not a second notion of "inside the box". It is spelled here rather
    // than called there because that member projects a FIXED value (the origin),
    // takes no point and belongs to one model class, while the box this needs is
    // the seam's materialized `lower()`/`upper()` pair. A fixed variable
    // (l == u) lands exactly on its value by construction; an infinite bound is
    // a no-op, because max(x, -inf) and min(x, +inf) are x.
    //
    // OFF IS BYTE-IDENTICAL BY CONSTRUCTION: at false nothing below runs. At
    // true with every component already inside its box the count is 0 and the
    // ORIGINAL vector is what the body receives -- no copy is substituted -- so
    // an in-box solve cannot differ from the same solve with the toggle off,
    // not even by an allocation.
    Index start_point_clamps = 0;
    Vec x0_projected;
    const Vec *x0_used = &x0;
    if (opts_.project_start_point) {
        const Vec &lo = seam.lower();
        const Vec &up = seam.upper();
        if (lo.size() != n || up.size() != n) {
            throw std::logic_error(fmt::format(
                "SqpSolver::solve: the seam's materialized box is {} / {} rows against n = {}; the "
                "start-point projection reads the box the seam laid, and it is n-sized by "
                "construction",
                lo.size(), up.size(), n));
        }
        // THE COUNT IS A PROPERTY OF THE POINT, spelled as its own definition
        // rather than read off the repair: `SqpCounters::diagnostics.start_point_clamps` is
        // "components STRICTLY OUTSIDE the declared box", so that the IPM's
        // interior push -- which moves in-box coordinates too -- can carry a
        // twin that means the same thing. On THIS engine's clamp the two
        // readings coincide, because min(max(x, l), u) moves exactly the
        // outside components; `x0` is finite here, so neither comparison can be
        // a NaN ordering.
        for (Index i = 0; i < n; ++i) {
            if (x0[i] < lo[i] || x0[i] > up[i]) {
                ++start_point_clamps;
            }
        }
        if (start_point_clamps > 0) {
            x0_projected = x0.cwiseMax(lo).cwiseMin(up);
            x0_used = &x0_projected;
        }
    }

    // ONE strategy per solve() call, so funnel state never leaks between
    // solves and solve() stays repeatable. See SqpOptions::make_strategy.
    std::unique_ptr<GlobalizationStrategy> strategy = opts_.advanced.make_strategy
                                                          ? opts_.advanced.make_strategy()
                                                          : std::make_unique<FunnelStrategy>();
    if (strategy == nullptr) {
        throw std::invalid_argument(
            "SqpSolver::solve: SqpOptions::make_strategy returned a null strategy; leave it "
            "empty for the default funnel rather than returning nullptr");
    }

    // THE EFFECTIVE SINK FOR THIS CALL, composed HERE -- once per
    // call, after the argument refusals so a refused call builds nothing, and
    // above the `begin` line so the console's own table opens with it.
    //
    // WHAT READS `ipqp_trace_` AFTERWARDS: the fifteen emit sites in this file,
    // the LAZY IPQP engine's construction (which is why `set_options` may drop
    // that engine without losing the sink), and the restoration sub-driver.
    // Handing the sub-driver the FAN-OUT rather than the caller's half is what
    // keeps a caller's stream byte-identical with the console on: the sub-solve
    // is where the depth-1 lines come from.
    //
    // THE SUB-DRIVER BUILDS NO CONSOLE OF ITS OWN, so the parent's console sees
    // the nested pair, counts it as depth 1 and renders none of its rows --
    // which is the depth rule `format_iteration_table` is pinned against.
    //
    // KEYED ON THE SUB-DRIVER'S IDENTITY, NOT ON `allow_restoration_`.
    // Those are two different facts and this test
    // wants the second one: "am I the restoration phase's own driver", not "may
    // I restore". On the shipped surface they coincide -- the two-argument
    // constructor is private and the restoration phase is its only caller -- so
    // no caller could reach the wrong branch; keying on the predicate that
    // actually means it is what keeps that true if the surface ever widens, and
    // it says in the code which fact the console depends on.
    console_.reset();
    fanout_.reset();
    ipqp_trace_ = user_trace_;
    if (!is_restoration_sub_driver_ && opts_.common.verbosity != Verbosity::kSilent) {
        // `wide` is an interior-point layout option and is IGNORED by the SQP
        // renderings; the field is passed as it stands rather than invented.
        console_ = std::make_unique<ConsoleTraceSink>(
            ConsoleTraceSink::Format{.verbosity = opts_.common.verbosity});
        if (user_trace_ != nullptr) {
            fanout_ = std::make_unique<FanOutTraceSink>(user_trace_, console_.get());
            ipqp_trace_ = fanout_.get();
        } else {
            ipqp_trace_ = console_.get();
        }
    }
    if (ipqp_engine_ != nullptr) {
        ipqp_engine_->attach_trace(ipqp_trace_);
    }

    // THE SEQUENCING, EXPLICIT AND NOT RAII: `begin`, the
    // body, then `end` read off the RETURNED object while it is unambiguously
    // alive -- no destructor reads a local the return has begun to move from.
    //
    // An exception from the body skips `end` for free, with no
    // `std::uncaught_exceptions()` bookkeeping.
    //
    // Decisively, the write is no longer inside a destructor: a destructor is
    // implicitly `noexcept`, so under the armed mask, which must PROPAGATE, a
    // failure on this last line called `std::terminate` instead.
    if (ipqp_trace_ != nullptr) {
        if (!is_restoration_sub_driver_) {
            trace_statistics_ = callback_rows_ != nullptr
                                    ? callback_rows_->statistics()
                                    : census_from_seam(seam, solve_absent_bounds_);
        }
        // Opened BEFORE the call (a sink that throws out of `solve.begin` has opened its
        // level). The top-level solve's flag is the handle's to read; the restoration
        // sub-driver's `solve.end` is emitted in this frame, so its level is unwound by the
        // guard below.
        if (!is_restoration_sub_driver_) {
            trace_solve_open_ = true;
        }
        ipqp_trace_->on_solve_begin(make_solve_begin_event(opts_, seam, trace_statistics_));
    }
    if (start_point_clamps > 0 && !is_restoration_sub_driver_) {
        emit_message([&] {
            MessageTraceEvent m = make_sqp_message(MessageKind::kStartPointClamped, std::nullopt);
            m.k = start_point_clamps;
            return m;
        });
    }
    finish_exported_feasibility_price_ = false;
    finish_cleared_prices_ = false;
    columns_finished_ = false;
    missing_at_return_ = MissingValues{};
    before_label_.reset();
    withheld_best_.reset();
    returned_rows_.reset();
    proved_distance_.clear();
    struct SubDriverAbortGuard {
        TraceSink *sink;
        ~SubDriverAbortGuard() {
            if (sink != nullptr) {
                sink->on_solve_abort();
            }
        }
    } sub_guard{(ipqp_trace_ != nullptr && is_restoration_sub_driver_) ? ipqp_trace_ : nullptr};
    // THE ANALYSIS TALLY (PF-4): every platform symbolic analysis the body pays,
    // on any factor, the restoration sub-solve's included (its own tally nests
    // inside this one and both see its analyses; nothing is folded up).
    hven::linear::detail::AnalysisTally analysis_tally;
    hven::linear::detail::SolveTally solve_tally; // PF-2b: the backend solves, by issuing component
    // THE REUSE TALLY (PF-5), over the same scope: the analyses retained sessions
    // replaced, which the analysis tally above therefore no longer sees.
    const detail::AnalysisReuseTally reuse_tally;
    SqpResult out = solve_impl_body(seam, bridge, *x0_used, warm, budget, std::move(strategy));
    out.counters.diagnostics.backend_symbolic_analyses = analysis_tally.analyses();
    out.counters.diagnostics.backend_symbolic_repeats = analysis_tally.repeats();
    {
        using hven::linear::detail::SolveContext;
        const auto &t = solve_tally;
        auto &c = out.counters;
        c.diagnostics.backend_solves_ordinary = t.solves(SolveContext::kOrdinary);
        c.diagnostics.backend_solves_detector = t.solves(SolveContext::kDetector);
        c.diagnostics.backend_solves_polish = t.solves(SolveContext::kPolish);
        c.diagnostics.backend_solves_border_refine = t.solves(SolveContext::kBorderRefine);
        c.diagnostics.backend_solve_rhs_ordinary = t.rhs_columns(SolveContext::kOrdinary);
        c.diagnostics.backend_solve_rhs_detector = t.rhs_columns(SolveContext::kDetector);
        c.diagnostics.backend_solve_rhs_polish = t.rhs_columns(SolveContext::kPolish);
        c.diagnostics.backend_solve_rhs_border_refine = t.rhs_columns(SolveContext::kBorderRefine);
        c.diagnostics.backend_solve_refine_ordinary = t.refinement_steps(SolveContext::kOrdinary);
        c.diagnostics.backend_solve_refine_detector = t.refinement_steps(SolveContext::kDetector);
        c.diagnostics.backend_solve_refine_polish = t.refinement_steps(SolveContext::kPolish);
        c.diagnostics.backend_solve_refine_border_refine =
            t.refinement_steps(SolveContext::kBorderRefine);
    }
    out.counters.diagnostics.symbolic_analysis_reuses = reuse_tally.reuses();
    // THE POLISH-IGNORED COUNT, BEFORE THE TRACE READS IT.
    //
    // The count is `consume_payload`'s, taken one frame ABOVE this one, so no
    // exit inside `solve_impl_body` can write it -- and `record_solve`, which
    // is the funnel that reports it, runs one frame ABOVE the emission below.
    // The `sqp.solve.end` event carries the WHOLE counters object, so left to
    // record_solve alone the trace said `polish_ignored: 0` on exactly the
    // solves the returned result and the ledger both said 1: a
    // multipliers-only payload carrying a polish extension. Three consumers of
    // one number disagreeing is the defect; assigning here, before the read,
    // is the fix.
    //
    // record_solve STILL ASSIGNS IT, from the same member and with nothing in
    // between that can move it, so the two agree by construction and the
    // funnel's guarantee -- every public overload, the non-finite-start exit
    // included -- is unweakened.
    out.counters.polish_ignored = payload_polish_ignored_;
    // THE CLAMP COUNT, on this frame and above the emission, for the reason the
    // line above is. The number is this frame's local, so no exit
    // inside `solve_impl_body` can write it, and the `sqp.solve.end` event
    // below carries the WHOLE counters object -- assigning here is what makes
    // the returned result and the stream agree on it. Every exit of the body is
    // covered, the NON-FINITE ITERATE exit included, which is the one exit a
    // projected start point is most likely to have avoided.
    //
    // `record_solve`, one frame above, does not touch this field: unlike
    // `polish_ignored` it has no driver member to read, because the count is
    // made here and consumed here.
    out.counters.diagnostics.start_point_clamps = start_point_clamps;
    // THE COLUMN LAYER, above the emission for the same reason: the
    // rule's Jacobian probe (one `evals_values`, 0 unless the rule ran) and, on a
    // solve it scaled, the caller-unit answer with its re-measurement's
    // `evals_full`. Both are made one frame above; the hand-off carries them here.
    out.counters.diagnostics.evals_values += column_probe_evals_;
    if (column_report_set_) {
        out.scaling.column_spread = column_report_spread_;
        if (column_units_ != nullptr) {
            out.scaling.columns_active = true;
            out.scaling.column_min = column_report_min_;
            out.scaling.column_max = column_report_max_;
        }
    }
    finish_columns(out);
    if (!is_restoration_sub_driver_) {
        prove_returned_infeasibility(column_caller_seam_ != nullptr ? *column_caller_seam_ : seam,
                                     out);
    }
    if (ipqp_trace_ != nullptr) {
        // THE SCALING BLOCK rides the closing line, read off the
        // solution the caller is about to receive. It is the console trailer's
        // only source -- `format_iteration_table`'s `Scaling:` line reads
        // `sol.scaling`, and no event carried it before this task.
        if (is_restoration_sub_driver_) {
            ipqp_trace_->on_solve_end(make_sqp_solve_end_event(out, false));
            sub_guard.sink = nullptr; // the level closed normally
        }
    }
    return out;
}

namespace {

// SqpOptions::equality_basis's per-solve state. `basis` is always sized to the
// model's `me` (the identity when the option is off or nothing is dropped).
struct EqualityBasisState {
    struct Evidence {
        bool valid = false;
        std::uint64_t group = 0;
        std::vector<unsigned char> bytes; // the group's Jacobian values (hash = fast negative)
        Vec x;                            // the iterate it was read at
        Index major = -1;
    };
    bool on = false;
    bool suspect = false;        // the last refresh read a kInconsistent band
    bool refuse_pending = false; // a lift/projection solve failed; the next build carries every row
    detail::InnerFailures *failures = nullptr; // the driver's; where a converted exception is noted
    detail::EqualityBasis basis;
    Index streak = 0;
    Index last_recompute_major = -1;
    Vec row_units;                  // the solve's; every split of the solve is made in them
    std::vector<Evidence> evidence; // |D|, the inconsistency evidence per dropped row
    Vec gap;
    std::vector<detail::EqualityGapBand> band;
    // The split of the last dispatched QP that had one (detail::hold_row_split).
    std::shared_ptr<const detail::RowSplit> asked_split;
};

using EqualitySplit = detail::RowSplit;

EqualitySplit snapshot_split(const detail::EqualityBasis &b) {
    return {b.dropped(), b.coefficients()};
}

bool same_split(const EqualitySplit &a, const detail::EqualityBasis &b) {
    const Eigen::SparseMatrix<double> &cb = b.coefficients();
    if (a.dropped != b.dropped() || a.C.rows() != cb.rows() || a.C.cols() != cb.cols() ||
        a.C.nonZeros() != cb.nonZeros()) {
        return false;
    }
    const auto nnz = static_cast<std::size_t>(cb.nonZeros());
    const auto cols = static_cast<std::size_t>(cb.cols()) + 1;
    return std::equal(a.C.outerIndexPtr(), a.C.outerIndexPtr() + cols, cb.outerIndexPtr()) &&
           std::equal(a.C.innerIndexPtr(), a.C.innerIndexPtr() + nnz, cb.innerIndexPtr()) &&
           std::equal(a.C.valuePtr(), a.C.valuePtr() + nnz, cb.valuePtr());
}

// Whether two iterates differ (bytewise) on a column of `cols`.
bool differ_on(const Vec &a, const Vec &b, const std::vector<Index> &cols) {
    if (a.size() != b.size()) {
        return true;
    }
    for (Index c : cols) {
        if (std::memcmp(&a(c), &b(c), sizeof(double)) != 0) {
            return true;
        }
    }
    return false;
}

SqpEqualityBasisRefusal public_refusal(detail::EqualityBasisRefusal r) {
    switch (r) {
    case detail::EqualityBasisRefusal::kNone:
        return SqpEqualityBasisRefusal::kNone;
    case detail::EqualityBasisRefusal::kSpectrum:
        return SqpEqualityBasisRefusal::kSpectrum;
    case detail::EqualityBasisRefusal::kNonFinite:
        return SqpEqualityBasisRefusal::kNonFinite;
    case detail::EqualityBasisRefusal::kLift:
        return SqpEqualityBasisRefusal::kLift;
    case detail::EqualityBasisRefusal::kCertificate:
        return SqpEqualityBasisRefusal::kCertificate;
    case detail::EqualityBasisRefusal::kSubspace:
        return SqpEqualityBasisRefusal::kSubspace;
    case detail::EqualityBasisRefusal::kFill:
        return SqpEqualityBasisRefusal::kFill;
    }
    return SqpEqualityBasisRefusal::kNone;
}

// The certificate telemetry every computation feeds, the warm probe's included.
void record_computation(SqpEqualityBasisReport &rep, const detail::EqualityBasis &b) {
    rep.gram_factorizations += b.gram_factorizations();
    rep.gram_perturbed_pivots += b.gram_perturbed_pivots();
    rep.gram_perturbation_unobserved += b.gram_perturbation_unobserved();
    if (b.verdict() == detail::EqualityBasisVerdict::kUndecidable) {
        ++rep.undecidable_count;
        rep.last_refusal = public_refusal(b.refusal());
    }
}

// A fresh split at `Je`; the first one of a solve is not a recompute.
void recompute_equality_basis(EqualityBasisState &eb, SqpEqualityBasisReport &rep,
                              const SpMatRM &Je, const Vec &lower, const Vec &upper, Index major) {
    detail::EqualityBasis next;
    next.set_row_units(eb.row_units);
    detail::inner_basis(detail::InnerPlace::kBasis, eb.failures, next, Je, lower, upper);
    record_computation(rep, next);
    if (next.refusal() == detail::EqualityBasisRefusal::kNonFinite) {
        ++rep.nonfinite_refusals;
    } else if (next.refusal() == detail::EqualityBasisRefusal::kLift) {
        ++rep.lift_refusals;
        ++rep.lift_refusal_sites.compute;
    }
    if (!rep.computed) {
        rep.computed = true;
        rep.undecidable = next.verdict() == detail::EqualityBasisVerdict::kUndecidable;
    } else {
        ++rep.recomputes;
        eb.streak = eb.last_recompute_major == major - 1 ? eb.streak + 1 : 1;
        eb.last_recompute_major = major;
    }
    eb.basis = std::move(next);
    eb.evidence.assign(eb.basis.dropped().size(), EqualityBasisState::Evidence{});
    rep.dropped_rows = eb.basis.dropped();
    rep.dropped_peak = std::max(rep.dropped_peak, static_cast<Index>(rep.dropped_rows.size()));
    rep.split_dropped_count = static_cast<Index>(rep.dropped_rows.size());
    rep.split_dropped_rows.assign(
        rep.dropped_rows.begin(),
        rep.dropped_rows.begin() +
            std::min(rep.split_dropped_count, SqpEqualityBasisReport::kSplitDroppedRowsCap));
}

// Three consecutive majors with a recompute: the QPs carry every row thereafter.
void maybe_switch_off_equality_basis(EqualityBasisState &eb, SqpEqualityBasisReport &rep,
                                     Index me) {
    if (eb.streak < 3) {
        return;
    }
    eb.on = false;
    eb.basis.reset(me);
    eb.evidence.clear();
    rep.switched_off = true;
    rep.dropped_rows.clear();
}

// A zero step at a suspected inconsistency cannot reach a second, distinct
// iterate: every row returns to the QPs and the existing ladder decides.
void hand_off_equality_basis(EqualityBasisState &eb, SqpEqualityBasisReport &rep, Index me) {
    eb.on = false;
    eb.suspect = false;
    eb.basis.reset(me);
    eb.evidence.clear();
    rep.handed_off = true;
    rep.dropped_rows.clear();
}

// A lift or projection solve failed mid-solve (counted in lift_refusals where it
// failed): the QPs carry every row from here on.
void refuse_equality_basis(EqualityBasisState &eb, SqpEqualityBasisReport &rep, Index me) {
    eb.on = false;
    eb.refuse_pending = false;
    eb.basis.reset(me);
    eb.evidence.clear();
    rep.dropped_rows.clear();
}

struct EqualityRefresh {
    bool split_changed = false;   // the QP's equality block differs from the previous split's
    bool hand_off = false;        // two-iterate trigger fired: every row returns to the QPs
    bool affine_evidence = false; // ... on a row the report names (not a negligible one)
};

// The per-major check at a new iterate: re-verify a reducing split when Je's
// values moved, recompute when the check fails, then read the gaps and look for
// two-iterate evidence of an inconsistent redundant row: the kInconsistent band at
// two iterates that differ on a free column of the row's group, with the group's
// Jacobian values byte-identical at both. THE TRIGGER NEVER ENDS THE SOLVE:
// it hands every row back to the QPs, and the elastic ladder and the
// restoration certificate -- the solver's one infeasibility verdict -- decide. On a
// non-negligible row the report names the evidence; on a negligible row it does not.
EqualityRefresh refresh_equality_basis(EqualityBasisState &eb, SqpEqualityBasisReport &rep,
                                       const NlpEval &ev, const Vec &x, const Vec &lower,
                                       const Vec &upper, double feas_tol, Index major) {
    EqualityRefresh out;
    eb.suspect = false;
    if (!eb.on || !eb.basis.reduces() || !ev.all_finite || !jacobian_values_finite(ev)) {
        return out;
    }
    if (eb.last_recompute_major != major &&
        detail::EqualityBasis::hash_jacobian(ev.Je) != eb.basis.jacobian_hash() &&
        !eb.basis.verify(ev.Je)) {
        const EqualitySplit before = snapshot_split(eb.basis);
        recompute_equality_basis(eb, rep, ev.Je, lower, upper, major);
        maybe_switch_off_equality_basis(eb, rep, ev.Je.rows());
        out.split_changed = !same_split(before, eb.basis);
        if (!eb.basis.reduces()) {
            return out;
        }
    }
    eb.basis.read_gaps(ev.ce, ev.Je, x, feas_tol, eb.gap, eb.band, &eb.row_units);
    const std::vector<Index> &dropped = eb.basis.dropped();
    for (std::size_t j = 0; j < dropped.size(); ++j) {
        const double g = eb.gap(static_cast<Index>(j));
        rep.max_gap = std::max(rep.max_gap, std::abs(g));
        EqualityBasisState::Evidence &e = eb.evidence[j];
        if (eb.band[j] != detail::EqualityGapBand::kInconsistent) {
            e.valid = false;
            continue;
        }
        const std::uint64_t gh = eb.basis.group_hash(ev.Je, static_cast<Index>(j));
        eb.suspect = true;
        const bool same_group = e.valid && e.group == gh &&
                                e.bytes == eb.basis.group_bytes(ev.Je, static_cast<Index>(j));
        const std::vector<Index> free_cols =
            same_group ? eb.basis.group_free_columns(ev.Je, static_cast<Index>(j))
                       : std::vector<Index>();
        if (same_group && differ_on(e.x, x, free_cols)) {
            out.hand_off = true;
            if (detail::equality_row_is_negligible(ev.Je, ev.ce, dropped[j], x, e.x, free_cols)) {
                rep.negligible_row = dropped[j];
                return out;
            }
            out.affine_evidence = true;
            rep.inconsistent_row = dropped[j];
            rep.inconsistent_gap = g;
            rep.inconsistent_support.clear();
            const Eigen::SparseMatrix<double> &C = eb.basis.coefficients();
            for (Eigen::SparseMatrix<double>::InnerIterator it(C, static_cast<Index>(j)); it;
                 ++it) {
                rep.inconsistent_support.push_back(
                    eb.basis.retained()[static_cast<std::size_t>(it.row())]);
            }
            rep.evidence_major_first = e.major;
            rep.evidence_major_second = major;
            return out;
        }
        if (!same_group) {
            e = {true, gh, eb.basis.group_bytes(ev.Je, static_cast<Index>(j)), x, major};
        }
    }
    return out;
}

// After a retryable QP failure at an iterate whose Je moved since the split was
// taken: one fresh split. True when the QP's equality block changes.
bool recompute_after_qp_failure(EqualityBasisState &eb, SqpEqualityBasisReport &rep,
                                const NlpEval &ev, const Vec &lower, const Vec &upper,
                                Index major) {
    if (!eb.on || eb.last_recompute_major == major || !ev.all_finite ||
        !jacobian_values_finite(ev) ||
        detail::EqualityBasis::hash_jacobian(ev.Je) == eb.basis.jacobian_hash()) {
        return false;
    }
    const EqualitySplit before = snapshot_split(eb.basis);
    recompute_equality_basis(eb, rep, ev.Je, lower, upper, major);
    maybe_switch_off_equality_basis(eb, rep, ev.Je.rows());
    return !same_split(before, eb.basis);
}

// The SOC subproblem over the retained rows: build_soc_subproblem's formula on
// the full rows, then the same projection reduce() applies.
// `ok` is false when the rhs projection failed its solve check or threw; the rhs is then
// the retained rows' own (no projection).
QpProblem build_reduced_soc_subproblem(const detail::EqualityBasis &basis, const QpProblem &qp,
                                       const NlpEval &ev, const NlpEval &ev_trial, const Vec &p,
                                       const std::vector<bool> &ineq_active, bool &ok,
                                       detail::InnerFailures *failures) {
    NlpEval ev_b;
    NlpEval trial_b;
    ev_b.ce = Vec::Zero(qp.me());
    trial_b.ce = Vec::Zero(qp.me());
    ev_b.ci = ev.ci;
    trial_b.ci = ev_trial.ci;
    QpProblem soc = build_soc_subproblem(qp, ev_b, trial_b, p, ineq_active);
    const Vec residual_e = ev_trial.ce - ev.ce - ev.Je * p;
    const Vec be_full = -ev.ce - residual_e;
    ok = detail::inner_reduce_rhs(detail::InnerPlace::kProjectionCorrection, failures, basis,
                                  be_full, ev.Je, qp.lower, soc.be);
    if (!ok) {
        const std::vector<Index> &rows = basis.retained();
        soc.be.resize(static_cast<Index>(rows.size()));
        for (std::size_t k = 0; k < rows.size(); ++k) {
            soc.be(static_cast<Index>(k)) = be_full(rows[k]);
        }
    }
    return soc;
}

// [lambda_e lifted to me when the split reduces, lambda_i]. `lift_ok` is false when
// the lift's inflated a-posteriori estimate failed its check (the centre then
// carries the zero-scatter lift, an exact representative); the caller counts it and
// the driver refuses the basis.
Vec prox_center_lambda(const detail::EqualityBasis *basis, const Vec &lambda_e, const Vec &lambda_i,
                       bool &lift_ok, detail::InnerFailures *failures) {
    const bool lift = basis != nullptr && basis->reduces() &&
                      lambda_e.size() == static_cast<Index>(basis->retained().size());
    Vec le = lambda_e;
    lift_ok = true;
    if (lift) {
        double bound = 0.0;
        lift_ok = detail::inner_lift(detail::InnerPlace::kLiftProxCenter, failures, *basis,
                                     lambda_e, le, &bound);
#ifdef HVEN_TESTING
        const double seam_tol = detail::testing::EqualityBasisSeam::prox_lift_forward_tol;
        if (lift_ok && seam_tol > 0.0 && !(bound <= seam_tol * lambda_e.norm())) {
            lift_ok = false;
            le = Vec::Zero(basis->me());
            for (std::size_t k = 0; k < basis->retained().size(); ++k) {
                le(basis->retained()[k]) = lambda_e(static_cast<Index>(k));
            }
        }
#endif
    }
    Vec out(le.size() + lambda_i.size());
    out << le, lambda_i;
    return out;
}

// ---- SqpOptions::hessian_mode == kLbfgsDamped ---------------

// The instance's own counters moved by one call, folded into the solve's.
void fold_qn_delta(const detail::LbfgsDampedCounters &before,
                   const detail::LbfgsDampedCounters &after, SqpCounters &c) {
    using detail::ResetReason;
    using detail::SkipReason;
    const auto skip = [&](SkipReason r) {
        const auto k = static_cast<std::size_t>(r);
        return after.skipped[k] - before.skipped[k];
    };
    const auto reset = [&](ResetReason r) {
        const auto k = static_cast<std::size_t>(r);
        return after.resets[k] - before.resets[k];
    };
    c.qn_updates += after.updates - before.updates;
    c.diagnostics.qn_damped += after.damped - before.damped;
    c.diagnostics.qn_skipped_nonfinite += skip(SkipReason::kNonFinite);
    c.diagnostics.qn_skipped_zero_step += skip(SkipReason::kZeroStep);
    c.diagnostics.qn_skipped_curvature += skip(SkipReason::kCurvature);
    c.diagnostics.qn_skipped_conditioning += skip(SkipReason::kConditioning);
    c.diagnostics.qn_rank_dropped += after.rank_dropped - before.rank_dropped;
    c.diagnostics.qn_resets_consecutive_skips += reset(ResetReason::kConsecutiveSkips);
    c.diagnostics.qn_resets_radius_floor += reset(ResetReason::kRadiusFloor);
    c.diagnostics.qn_resets_restoration_resume += reset(ResetReason::kRestorationResume);
}

// Clears the window (counted by reason) and drops the cached lifts.
void qn_reset(detail::QnModel &qn, detail::QnLiftBridge &bridge, Index &skip_streak,
              detail::ResetReason reason, SqpCounters &c) {
    const detail::LbfgsDampedCounters before = qn.counters();
    qn.reset(reason);
    skip_streak = 0;
    bridge.invalidate();
    fold_qn_delta(before, qn.counters(), c);
}

// grad_x L(x, lambda) = grad f + Je^T lambda_e + Ji^T lambda_i, evaluate_kkt's convention.
Vec lagrangian_gradient(const NlpEval &ev, const Vec &lambda_e, const Vec &lambda_i) {
    Vec g = ev.grad;
    if (lambda_e.size() > 0) {
        g += ev.Je.transpose() * lambda_e;
    }
    if (lambda_i.size() > 0) {
        g += ev.Ji.transpose() * lambda_i;
    }
    return g;
}

// Offers the pair (s, y) on the structural block, applies the consecutive-skip reset and folds
// the bill. B moves (or may), so the cached lifts are dropped.
void qn_offer_pair(detail::QnModel &qn, detail::QnLiftBridge &bridge, Index &skip_streak,
                   const Vec &s, const Vec &y, double x_inf, SqpCounters &c) {
    const detail::LbfgsDampedCounters before = qn.counters();
    (void)detail::offer_pair_with_skip_reset(qn, skip_streak, s, y, x_inf);
    bridge.invalidate();
    fold_qn_delta(before, qn.counters(), c);
    c.diagnostics.qn_pairs_peak =
        std::max(c.diagnostics.qn_pairs_peak, static_cast<Index>(qn.pairs()));
}

// The lifted solves' tally, folded (peak with max).
void fold_qn_tally(detail::QnLiftBridge &bridge, SqpCounters &c) {
    const detail::QnLiftBridge::Tally t = bridge.take_tally();
    c.diagnostics.qn_lift_rank_peak = std::max(c.diagnostics.qn_lift_rank_peak, t.lift_rank_peak);
    c.diagnostics.qn_kwrong_seen += t.kwrong_seen;
    c.diagnostics.qn_nonpd_seen += t.nonpd_seen;
    c.diagnostics.qn_dimension = std::max(c.diagnostics.qn_dimension, t.dimension);
}

// A restoration sub-solve's curvature-source group, folded into its parent's: sums summed,
// peaks max-folded.
void fold_restoration_qn_counters(SqpCounters &into, const SqpCounters &from) {
    into.diagnostics.eval_hess_calls += from.diagnostics.eval_hess_calls;
    into.qn_updates += from.qn_updates;
    into.diagnostics.qn_damped += from.diagnostics.qn_damped;
    into.diagnostics.qn_skipped_nonfinite += from.diagnostics.qn_skipped_nonfinite;
    into.diagnostics.qn_skipped_zero_step += from.diagnostics.qn_skipped_zero_step;
    into.diagnostics.qn_skipped_curvature += from.diagnostics.qn_skipped_curvature;
    into.diagnostics.qn_skipped_conditioning += from.diagnostics.qn_skipped_conditioning;
    into.diagnostics.qn_rank_dropped += from.diagnostics.qn_rank_dropped;
    into.diagnostics.qn_resets_consecutive_skips += from.diagnostics.qn_resets_consecutive_skips;
    into.diagnostics.qn_resets_radius_floor += from.diagnostics.qn_resets_radius_floor;
    into.diagnostics.qn_resets_restoration_resume += from.diagnostics.qn_resets_restoration_resume;
    into.diagnostics.qn_pairs_peak =
        std::max(into.diagnostics.qn_pairs_peak, from.diagnostics.qn_pairs_peak);
    into.diagnostics.qn_lift_rank_peak =
        std::max(into.diagnostics.qn_lift_rank_peak, from.diagnostics.qn_lift_rank_peak);
    into.diagnostics.qn_kwrong_seen += from.diagnostics.qn_kwrong_seen;
    into.diagnostics.qn_nonpd_seen += from.diagnostics.qn_nonpd_seen;
    into.diagnostics.qn_dimension =
        std::max(into.diagnostics.qn_dimension, from.diagnostics.qn_dimension);
}

} // namespace

// ---------------------------------------------------------------------------
// THE SOLVE-SCOPE STATE. ONE instance, owned by
// `solve_impl_body`, initialised IN PLACE by `prepare_solve` -- never a
// returned object, because two of its members are pointers INTO it or into
// something it owns (`full_step_funnel` aims at `strategy`) and a returned
// aggregate would have to be re-pointed after the move.
//
// WHAT IS AND IS NOT IN HERE, from the ownership table
// (docs/notes/2026-09-m6-w5-t6-ownership.md section 2). IN: the ONE
// AUTHORITATIVE MUTABLE INSTANCE of everything that lives for the length of
// the solve. NOT IN, deliberately: the seam, the bridge, the caller input and
// the warm object (BORROWED -- they outlive the solve and are parameters);
// the driver's own engines, trace sink, staged IPQP seed and proximal export
// accumulators (members of SqpSolver, and `record_solve` READS the last of
// those after this body has returned); and every per-major object, which
// dies with its major and joins `MajorState`.
//
// The three NAMED SUB-BUNDLES below are the ownership table's groups L, M and
// N. They are types rather than a flat run because each is written as a unit
// by one piece of code and read as a unit by another.
// ---------------------------------------------------------------------------
namespace {

using detail::RetryRung;

// THE REPLAY GUARD'S FINGERPRINT of one failed attempt: two attempts with equal
// fingerprints are the same failure, whatever rung separated them.
struct RetryFingerprint {
    QpStatus status = QpStatus::kOptimal;
    Index minor_iters = 0;
    Index factorizations = 0;
    Index dep_blocker_terminations = 0;
    Index zero_motion_cap_hits = 0;
    Index stagnation_stops = 0;
    Index certificate_bound_refusals = 0;
    Index certificate_row_refusals = 0;
    Vec x;

    static RetryFingerprint of(const QpSolution &qs) {
        RetryFingerprint f;
        f.status = qs.status;
        f.minor_iters = qs.counters.minor_iters;
        f.factorizations = qs.counters.factorizations;
        f.dep_blocker_terminations = qs.counters.diagnostics.dep_blocker_terminations;
        f.zero_motion_cap_hits = qs.counters.diagnostics.zero_motion_cap_hits;
        f.stagnation_stops = qs.counters.diagnostics.stagnation_stops;
        f.certificate_bound_refusals = qs.counters.diagnostics.certificate_bound_refusals;
        f.certificate_row_refusals = qs.counters.diagnostics.certificate_row_refusals;
        f.x = qs.x;
        return f;
    }
    // Bitwise on the iterate: a NaN equals itself here, as a replay would reproduce it.
    bool operator==(const RetryFingerprint &o) const {
        return status == o.status && minor_iters == o.minor_iters &&
               factorizations == o.factorizations &&
               dep_blocker_terminations == o.dep_blocker_terminations &&
               zero_motion_cap_hits == o.zero_motion_cap_hits &&
               stagnation_stops == o.stagnation_stops &&
               certificate_bound_refusals == o.certificate_bound_refusals &&
               certificate_row_refusals == o.certificate_row_refusals && x.size() == o.x.size() &&
               (x.size() == 0 ||
                std::memcmp(x.data(), o.x.data(),
                            static_cast<std::size_t>(x.size()) * sizeof(double)) == 0);
    }
};

} // namespace

// An optimal end, with everything that its return reads.
struct SqpSolverImpl::KeptEnd {
    Vec x, lambda_e, lambda_i;
    NlpEval ev;
    SqpKkt kkt;
    SqpMajorRow row;
    QpSolution seed;
    bool have_seed = false;
    QpProblem qp; // the last subproblem before the check: the exported structure is read from it
    bool qp_built = false;
    double delta = 0.0;
    double last_dual_mu = 0.0;
    std::optional<FunnelStrategy> funnel;
    SecondOrderCheckState infeasibility_second_order = SecondOrderCheckState::kNotRun;
    bool moved_onto_bounds = false;
};

struct SqpSolverImpl::SolveState {
    explicit SolveState(const IpqpOptions &iopts) : ipqp_ladder(iopts) {}

    // THE CHECK AT AN OPTIMAL END (ask_at_end).
    struct EndCheck {
        std::optional<KeptEnd> here; // while the check is asked and has not decided
        std::optional<KeptEnd> kept; // the lowest end that the solve has left, or is leaving
        // The step by which it left that end: the objective there and the fall the step promised.
        std::optional<detail::LeftIterate> left;
        // x is the kept end: the check has a step, and none was accepted yet. A smaller region is
        // then asked, and nothing else may move the solve away from x.
        bool open = false;
        bool at_floor = false; // the region cannot be made smaller
        // What the solve has reached since it left the kept end, at the iterates it stood at.
        struct Since {
            bool lower_point = false; // feasible, and lower than the end as may_leave_again() asks
            double least_f = std::numeric_limits<double>::infinity();
            bool falling = false; // the last major took a step, to a lower f than all before
        };
        Since since;
    };
    EndCheck end;

    // Written where a step is accepted. A rejected step changes nothing here, so a smaller radius
    // may search again, and a rollback puts back what stood before the step. A restoration and the
    // watchdog move the iterate and leave this as it is.
    std::optional<detail::LeftIterate> left_downhill;
    // A SUBPROBLEM AT THIS x WENT DOWN FROM A FIRST-ORDER POINT, and its step was not taken. The
    // first-order test cannot see such a way down: where x passes it, the subproblem is asked
    // before the solve ends (MajorState::passed_before_asking). Until a step is committed or x is
    // another one, and it goes with x where a step is rolled back. A move onto the bounds
    // (try_move_onto_bounds) keeps it on purpose: x moves by no more than the tolerance there, and
    // the way down is still open.
    bool way_down_here = false;
    // Whether the main QP at this iterate asks the kernel to look for a further way down.
    [[nodiscard]] bool looks_for_descent() const {
        return !left_downhill || detail::may_leave_again(ev.f, *left_downhill);
    }

    // THE RESTORATION EXIT PAYLOAD, and the ONE authoritative copy of it:
    // `enter_restoration` writes these and the two tagged finish arms
    // (`kFinishRestorationSeed`, `kFinishRestorationQp`) read them.
    // `RestorationOutcome` is a TAG and carries no second copy.
    struct RestorationExit {
        // AT LEAST ONE RESTORATION PHASE HAS RUN in this solve.
        bool used = false;
        // THE PHASES SERVICED SO FAR, and the main loop's accepted-step count at the
        // last resume: a later request is serviced only below
        // `SqpOptions::max_restoration_entries` and only once the loop has accepted a
        // step since that resume (`enter_restoration`).
        Index entries = 0;
        Index accepted_at_resume = 0;
        // The second-order escapes the retained-rows attempt of the CURRENT entry spent,
        // carried to its all-rows attempt (both attempts are one entry, under
        // `max_restoration_escapes`). Written only on the way into the retry.
        Index escapes_carry = 0;
        // A `restoration_entered` has been emitted whose `restoration_exited` has not: set where
        // the entry is announced, cleared by whichever exit closes it (the all-rows continuation's
        // included), and read by the entry's unwind owner, which closes an entry an exception
        // leaves open.
        bool entry_open = false;
        // Written by `enter_restoration` on the exits it decides, and read
        // only by the caller's two tagged restoration finish arms.
        // The default claims nothing.
        SolveStatus status = SolveStatus::kNumericalError;
        SqpKkt kkt;
        double f = std::numeric_limits<double>::quiet_NaN();
        // TRUE ONLY ON THE EXIT THAT ADOPTS THE SUB-SOLVE'S OWN MULTIPLIERS.
        // The restoration sub-solve runs UNSCALED, on the raw model, so the
        // selectors and the bound prices it hands back are ALREADY in the caller's
        // units; applying the ENGINE->CALLER map to them at the export boundary
        // would divide by `sf` a second time. Passed to `finish`, which skips the
        // map for exactly those blocks. False on every other restoration exit,
        // where the multipliers are the loop's own (or are cleared).
        bool multipliers_are_caller_scale = false;
        // Which restoration exit set `status`, read by the two tagged
        // finish arms beside it, and its words where the exit has any.
        StopReason reason = StopReason::kRestorationNoClaim;
        std::string detail;
        bool moved_x = false;
        // TRUE ON THE ARM THAT CLEARS THE MULTIPLIERS AFTER THE LAST
        // MEASUREMENT: the restoration walked somewhere the
        // main model cannot be measured, so the requesting point is returned
        // with `lambda_e`/`lambda_i` ZEROED -- while `st.resto.kkt` is still
        // the major's own KKT, whose `grad_lag` was folded at the multipliers
        // that have just been discarded. The point's PRIMAL diagnostics are
        // still measured; its dual ones are not, and the stash built at the
        // exit is told so rather than reporting a residual at prices nobody
        // gets back.
        bool duals_cleared = false;
        // A STOP LANDED INSIDE THE RESTORATION PHASE: the exit
        // returns the point restoration was entered from (moved_x false), and the
        // two tagged finish arms say so in the message.
        bool stopped_in_recovery = false;
        // THE SHARED DECLARED DIAGNOSTICS AT THE RESTORED POINT, filled inside
        // `enter_restoration` on the moved_x path and read only there. It is
        // the ONLY place that evaluation exists: `ev_r` is a local of that
        // function, `st.ev` is NOT replaced on this path (only on kResumed),
        // and the two things copied onto this struct today -- `kkt` and `f` --
        // do not carry the constraint blocks the shared diagnostics report.
        DeclaredDiagnosticsStash diag;
    };

    // THE FULL-STEP WATCHDOG SNAPSHOT (ownership doc section 2.2 M). INDEPENDENT
    // copies -- see the members.
    struct FullStepWatchdog {
        // The best iterate seen under the mode, by max(stationarity,
        // feasibility, complementarity) -- the watchdog
        // restores exactly this. `best_ev` is a COPY of the NlpEval already
        // in hand, so a restore costs no model evaluation.
        Vec best_x, best_lambda_e, best_lambda_i;
        NlpEval best_ev;
        double best_residual = std::numeric_limits<double>::infinity();
        // Consecutive majors whose residual GREW, and majors since the last
        // new best -- the two watchdog signals. `prev_residual` is the
        // previous major's reading, +inf before the first (so the first can
        // never register as a growth).
        Index growth_in_a_row = 0;
        Index majors_since_best = 0;
        double prev_residual = std::numeric_limits<double>::infinity();
    };

    // THE BUDGETED-MODE BEST-ITERATE SNAPSHOT (ownership doc section 2.2 N).
    struct BudgetBest {
        // BUDGETED MODE's own best-iterate tracking -- see sqp_solver_types.h's
        // CommonOptions::return_best note for the ordering (feasibility-first:
        // min h, tie-break min f) and why it is a DIFFERENT ranking from
        // the watchdog snapshot just above (that one answers "closest to a KKT point";
        // this one answers "best to hand a continuation driver"). Only
        // maintained when opts_.common.return_best is set -- a
        // common.return_best == kNever solve touches none of this. `kkt` is a COPY of the
        // `kkt` already computed this pass, so tracking costs no extra model or KKT evaluation.
        Vec x, lambda_e, lambda_i;
        SqpKkt kkt;
        // The violation of the rows and bounds, in the caller's units.
        double h = std::numeric_limits<double>::infinity();
        double f = std::numeric_limits<double>::infinity();
        // THE SHARED DECLARED DIAGNOSTICS OF THIS POINT, taken here because
        // this is the last moment its evaluation is in hand: by the time the
        // budget-best exit runs, `st.ev` has moved on to a later iterate. Four
        // doubles and two vector copies, on the improving passes only.
        DeclaredDiagnosticsStash diag;
        // THE SAME POINT AS best_iterate WILL REPORT IT: the caller's
        // units and variables, mapped where it was captured, with the four row
        // blocks beside it for Problem's row-space map. `snap_row` is its index in
        // `history`, so the push of that row can add the step taken from it.
        IterationSnapshot snap;
        Vec rows_lambda_e, rows_lambda_i, rows_ce, rows_ci;
        Index snap_row = -1;
        bool snap_valid = false;
    };

    // ---- solve invariants, written once by prepare_solve ------------------
    Index n = 0;
    bool ssn_mode = false;
    // THE EFFECTIVE MAJOR CAP FOR THIS SOLVE:
    // min(SolveBudget::max_iterations, opts_.max_iter) when the caller named
    // one, opts_.max_iter otherwise. min() and not max(): a caller may tighten
    // this engine's own limit and never loosen it. Read at all THREE sites that
    // used to read opts_.max_iter -- the exit conjunction, the restoration
    // REFUSAL and the restoration sub-driver's budget -- so a capped solve
    // cannot enter restoration it has no budget for, and cannot spend past the
    // caller's ceiling once it is in one. Equal to opts_.max_iter on every call
    // that names no budget, which is what makes this trajectory-neutral by
    // construction on every existing path.
    Index eff_max_iter = 0;
    // THE WORK AND TIME LIMITS (CommonOptions::max_factorizations and
    // time_limit_seconds), read at the same exit conjunction as the cap. The
    // clock starts at solve entry; the factorization count is
    // `out.counters.factorizations`, restoration sub-solves folded in.
    std::chrono::steady_clock::time_point limit_clock_start{};
    // Which limit ended the solve, if one did; SolveStatus::kOptimal means none.
    SolveStatus limit_exit = SolveStatus::kOptimal;
    // THE CALLER-UNIT GUARD'S REFUSAL WINDOW (and its stasis rule):
    // detail::RefusalWindow, fed each refused major's guard measure and x. The
    // stall exit (`guard_stalled`) fires only on kRefusalStallWindow refusals that each left x
    // unchanged to rounding level with the measure not falling by kRefusalStallFactor; moving
    // x restarts the window, and so does the entry of an elastic/restoration phase
    // (enter_restoration).
    detail::RefusalWindow guard_window;
    bool guard_stalled = false;
    // Which caller-unit test refused the major the stall exit ended on (its stop detail).
    bool guard_stall_stationarity = false;
    bool guard_stall_complementarity = false;
    // THE MAIN QPs ASKED SINCE THE LAST JUDGED STEP (asked_subproblems.h), and whether the solve
    // ended because one came up again.
    detail::AskedSubproblems asked;
    bool repeated_qp = false;
    // Whether lambda_e and lambda_i are those of an answer taken without its second order
    // (detail::taken_without_second_order), or of a point the kernel left (take_left_end). False
    // once they are estimated anew.
    bool prices_without_second_order = false;
    // PRICES ESTIMATED AGAIN (fit_standing_prices): whether the last commit was an unjudged step
    // that left x as it was, and the points already tried.
    bool x_stood = false;
    std::vector<Vec> prices_fitted_at;
    // The same after a refusal in the caller's units: the last x and multipliers it was taken at.
    // The two never ask at the same point and multipliers: that one needs the engine's stationarity
    // to fail, this one needs it to pass.
    Vec polish_x, polish_lambda_e, polish_lambda_i;
    // THE MOVE ONTO THE BOUNDS (try_move_onto_bounds): the last x and multipliers it was tried
    // at, and whether the returned point is a moved one.
    Vec bound_move_x, bound_move_lambda_e, bound_move_lambda_i;
    bool moved_onto_bounds = false;
    // A COPY, taken once, and NOT a reference into the seam: `finish` puts the
    // seam back to the identity for the length of one evaluation, and a
    // reference would alias the member being overwritten. Empty and free when
    // the solve is unscaled -- both factor blocks are then empty vectors.
    detail::ProblemScaling solve_scaling;
    StartLevel resolved_level = StartLevel::kCold;
    bool warm_state_ingest = false;

    // ---- the output ------------------------------------------------------
    SqpResult out;

    // ---- the iterate, its multipliers and their evaluation ----------------
    Vec x, lambda_e, lambda_i;
    NlpEval ev;
    // `ev` is not `x`'s evaluation: the commit's derivative refresh is in flight,
    // or a restoration exit reported `x_r` without one. Read only by
    // record_interrupted_solve, which then leaves `z` unmeasured.
    bool ev_lags_x = false;

    // ---- evaluation failure and the stop reason --------------------
    // True until the first commit (or a restoration return) moves the iterate:
    // an evaluation failure while it holds is a failure AT THE START POINT. A
    // flag, not a comparison with the start point: a rollback that lands back
    // on x0 restores an iterate the solve has already stepped from.
    bool at_start = true;
    // The model's own words for a derivative failure of the bundle `ev` holds,
    // for the iterate measurement (or subproblem guard) that meets it; written
    // exactly where a bundle becomes `ev` and consumed by the rollback or the
    // exit that follows.
    std::string derivative_failure;
    // The reason and detail an exit inside run_major decided, for the caller's
    // switch to publish (kFinishManual, kFinishQpFailure).
    StopReason exit_reason = StopReason::kNone;
    std::string exit_detail;

    // ---- the globalization strategy, by POINTER IDENTITY ------------------
    // Moved in from the caller and never re-wrapped: `full_step_funnel` below
    // is a non-owning pointer AT this object, so replacing it would dangle.
    std::unique_ptr<GlobalizationStrategy> strategy;

    // ---- the subproblem and the seeds ------------------------------------
    QpProblem qp;
    // Per variable of `qp`: bit 1 / bit 2 set where the caller step limit, not the declared box,
    // is the lower / upper side. Empty while the limit is off.
    std::vector<std::uint8_t> step_limit_sides;
    bool subproblem_is_stale = true;
    // WARM-START POPULATION. Three pieces of state
    // `make_warm_start` (below) reads at every exit, none of which
    // otherwise has a home in this loop:
    //   qp_built        true once `qp` holds a REAL subproblem (false
    //                   only before the very first one is ever built --
    //                   an immediate convergence at iter 0, a zero
    //                   budget, or the non-finite-x0 exit). On the FIRST
    //                   TWO of those, make_warm_start hashes the laid
    //                   structure instead of `qp`, without a model call;
    //                   see AssemblyEvalSeam::subproblem_structure_hash
    //                   for why the two hashes agree. THE THIRD IS
    //                   THE EXCEPTION: the non-finite-x0 exit passes a
    //                   null probe and emits a COLD object (valid =
    //                   false, hash 0) -- it stands at a point the model
    //                   could not evaluate, which is not a hand-off any
    //                   later solve may be fed. See THE UNEVALUABLE EXIT,
    //                   in the same note.
    //   last_dual_mu    the EFFECTIVE dual_mu the most recently attempted
    //                   subproblem was solved with (row.mu's own value,
    //                   mirrored out here so every exit -- not only the
    //                   row that computed it -- can read it). Starts at
    //                   the engine's own default, which is exactly what
    //                   it would resolve to if no subproblem ever runs.
    //                   The value is the dual_regularization the subproblem
    //                   was DISPATCHED at: the walk may lower its effective
    //                   value within the solve (QpCounters::
    //                   ascent_footprint_rungs > 0), so the subproblem
    //                   exited at a smaller mu than recorded and the
    //                   warm-start stamp over-states the footprint, which is
    //                   the safe direction.
    //   resto.moved_x   true iff `enter_restoration` actually moved
    //                   `x` to a RESTORED point (the
    //                   "not feasible enough" outcome). On every other
    //                   restoration outcome x is untouched, so the
    //                   CURRENT trial's own QP solution still describes
    //                   the region around the x a restoration-related
    //                   exit is about to report; on this one outcome it
    //                   does not, and make_warm_start is told to fall
    //                   back to "no activity known" rather than attribute
    //                   a stale working set to a point it does not
    //                   describe. Reset at the top of every
    //                   enter_restoration() call, since one solve may
    //                   call it more than once (a resumed restoration
    //                   followed by a second request).
    bool qp_built = false;
    QpSolution seed;
    bool have_seed = false;
    bool crash_pending = false;
    // Armed by `crash_pending` above and read at the first subproblem.
    QpSolution crash_seed;

    // ---- radius, prices, budgets and retry counts -------------------------
    double delta = 0.0;
    // THE PROBE BUDGET'S SSN CHARGE.
    //
    // WHY IT EXISTS. The probe budget (the 4-argument solve()'s
    // own THE PROBE BUDGET note, clause 5) is denominated in
    // `qp_minor_iters`, and an SSN-solved subproblem contributes ZERO to
    // that counter by design (ssn_result_to_qp_solution's counter-mapping
    // note -- the currency every published figure in this repository is
    // quoted in must not be corrupted, and that separation stands
    // unchanged). Without this accumulator the budget could not
    // trip at all under kSsn: a failed warm probe could spend up to
    // `max_iter` subproblems times the SSN's own hard budget of 25
    // factorizations each and still report 0 against its budget, silently
    // voiding the failed-proposal detector in the one mode it matters.
    //
    // THE CURRENCY IS FACTORIZATIONS, the ONE quantity both kernels agree on --
    // ssn_result_to_qp_solution carries it across for exactly that reason.
    // What is charged is every factorization a kSsn subproblem paid that
    // the walk currency cannot see: the SSN kernel's own, plus the tier-3
    // refinement's. The walk's share of a HANDED-OFF subproblem is NOT
    // charged here -- it already lands in `qp_minor_iters`, and charging it
    // twice would make a hand-off cost more than the same subproblem solved
    // by the walk from the start.
    //
    // ONE MINOR IS NOT ONE FACTORIZATION and this does not claim it is. The
    // budget is a STOPPING RULE on a probe, not a published figure, so it
    // needs a currency that grows with work rather than one commensurable
    // across kernels. `SqpCounters::qp_minor_iters` is untouched by this
    // accumulator: it is a separate local, added only inside the budget
    // test.
    //
    // IDENTICALLY ZERO AT kWalk -- written only inside the `ssn_mode`
    // branch of the dispatch -- so the budget test below reduces to the
    // plain `qp_minor_iters` expression.
    Index ssn_budget_charge = 0;
    // THE SAME ACCUMULATOR FOR THE INTERIOR-POINT TIER, kept SEPARATE rather
    // than folded into the one above so a reader of either mode's budget stop
    // can see which kernel bought it. Both are identically zero at kWalk --
    // each is written only inside its own arm of the dispatch -- so the
    // budget test below still reduces to the plain `qp_minor_iters`
    // expression at the shipped default.
    Index ipqp_budget_charge = 0;
    Index rejections_at_iterate = 0;
    // GL-0: the run position the rejection histogram reads -- consecutive rejections at the
    // iterate that COUNT toward rejected_steps. rejections_at_iterate also advances on a
    // non-finite rollback (which is not a counted rejection) and feeds the strategy, so it
    // cannot serve the histogram.
    Index counted_run_at_iterate = 0;
    // CONSECUTIVE failed subproblems, reset by any solve that reaches
    // kOptimal. Caps the shrink-retry of SUBPROBLEM FAILURE ROUTING at one
    // attempt per failure, so a subproblem that fails the same way at the
    // shrunken radius propagates instead of halving forever.
    Index qp_failures_in_a_row = 0;
    // THE RETRY LADDER: the rungs used since a subproblem was last answered (a RetryRung bit set),
    // the rung the NEXT walk solve applies (R3/R4 change the engine or the override, once), and
    // the last routed attempt's fingerprint for the replay guard. Reset with
    // `qp_failures_in_a_row`, also where x stays.
    std::uint8_t retry_rungs_used = 0;
    RetryRung pending_rung = RetryRung::kNone;
    bool retry_fp_valid = false;
    RetryFingerprint retry_fp;
    // Whether this major's walk solve started from a seed with a non-empty working set (R2's
    // condition), recorded at the dispatch.
    bool last_solve_warm_nonempty = false;
    double last_dual_mu = 0.0;

    // ---- the interior-point tier's per-solve state ------------------------
    // THE SECTION 6.1 ESCAPE LADDER, ONE PER SQP SOLVE AND OWNED HERE: K = 3 consecutive
    // escapes retire the tier for the REMAINDER of this solve, a decision no single
    // subproblem's own solve can observe. Constructed unconditionally -- four integers.
    IpqpEscapeLadder ipqp_ladder;
    // THE SYMBOLIC HOIST'S KEY, A PER-SQP-SOLVE LOCAL and not a member: that is what makes
    // the "one symbolic analysis per SQP solve" rule true by construction. An OPTIMISATION
    // key only -- `IpqpKktLayout::sync` is the guard; cross-solve reuse is not attempted.
    std::optional<StructureEpoch> ipqp_analysis_epoch;

    // ---- the SSN proximal carry, spent once -------------------------------
    double ssn_prox_ingested = 0.0;

    // ---- funnel state ---------------------------------------------------------
    bool funnel_started = false;

    // ---- the non-finite step rollback --------------------------
    // THE ITERATE THE LAST COMMIT LEFT, kept until the first subproblem built at the
    // committed point passes the finiteness guard. A model can be finite in f, c and
    // the gradient at a trial point and still have a non-finite Hessian or Jacobian
    // there (a |t|^p term, 1 < p < 2, at t = 0 exactly: YORKNET's pipe flows); the
    // strategy judged the trial on values alone, so that is first seen here. Moved,
    // not copied, at the commit; `valid` only between that commit and the guard.
    struct NonfiniteRollback {
        bool valid = false;
        Vec x, lambda_e, lambda_i;
        NlpEval ev;
        // The radius the committed step was taken under, BEFORE any growth, and that
        // step's ||d||inf (the subproblem's step: MajorRow::step_norm), which
        // sqp.trust_region_shrink_to_step shrinks from.
        double delta = 0.0;
        double step_inf = std::numeric_limits<double>::quiet_NaN();
        Index rejections_at_iterate = 0;
        Index counted_run_at_iterate = 0;
        std::optional<detail::LeftIterate> left_downhill; // before the step
        bool way_down_here = false;                       // the same
        bool moved_onto_bounds = false;                   // the same
        bool prices_without_second_order = false;         // the same
        EndCheck::Since since_end;                        // before the step
    };
    NonfiniteRollback rollback;

    // ---- push accounting: the exactly-once invariant itself ----------------
    // THE PUSH INVARIANT, GUARDED. A later change moved the verdict
    // block's single push into its branches, so "exactly one row per major" is
    // no longer true by construction.
    //
    // `rows_pushed` counts what `push_history` pushed; `rows_at_major_entry`
    // is its value when the current major began.
    //
    // A branch added later that returns or continues without pushing trips the
    // check below.
    Index rows_pushed = 0;
    // I19-1, report-only: the solve's running QP counters as of the previous pushed row, so a row
    // reports the work charged since. `row_work_base_*` also advance past a restoration phase's
    // folded work (a depth-1 solve's own rows carry it); `row_delta_base_fact` does not.
    Index row_work_base_minor = 0;
    Index row_work_base_fact = 0;
    Index row_delta_base_fact = 0;
    Index rows_at_major_entry = 0;
    // REPORT-ONLY: the row pushed before the one being pushed (this solve, this depth),
    // the tier that solved its QP and the engine point it was measured at. The record builder
    // reads the attempt that ended at the new row's point from it, and push_history measures the
    // displacement between the two points. Nothing in the iteration reads it.
    struct PushedRow {
        SqpMajorRow row;
        QpTraceMode mode = QpTraceMode::kWalk;
        Vec point;
    };
    std::optional<PushedRow> prev_pushed;
    // Terminal records pushed (at most one, on the exit that ends this (sub-)solve): the
    // exactly-once check of the last major counts it beside the major's own row.
    Index terminal_rows = 0;

    // ---- the previous major's activity carry -------------------------------
    // THE PREVIOUS MAJOR'S QP ACTIVE SET, and the slack scratch.
    // EMPTY here, which IS the empty set `SqpMajorRow::active_set_delta` has the
    // first reporting major count against; a non-reporting major leaves them.
    std::vector<bool> prev_ineq_active;
    std::vector<BoundState> prev_bound_state;
    Vec activity_slack;

    // ---- the full-step mode's funnel, by POINTER IDENTITY -------------------
    // FULL-STEP-FIRST. See this header's FULL-STEP-FIRST WARM RULE note
    // for every decision below; only the state is here.
    //
    // NON-NULL IFF THE MODE IS ARMED, and it is the SAME object
    // `strategy` owns -- the loop's mirror of the strategy's own mode
    // flag. A POINTER rather than a bool because the watchdog needs the
    // funnel's WIDTH to clamp its re-base, and because one piece of
    // state that answers both "is the mode on" and "on which funnel"
    // cannot disagree with itself. Cleared exactly where the strategy's
    // own flag is (the watchdog exit and a restoration resume, both via
    // resume_from_restoration).
    FunnelStrategy *full_step_funnel = nullptr;

    // ---- the iteration callback's own state -------------------
    // THE LATCH. Set when the shared per-iteration callback returns kStop --
    // at this driver's own dispatch, or through the forwarder the restoration
    // sub-driver is handed -- and read at the exit conjunction, which is
    // already the one place a major decides to stop BEFORE building a
    // subproblem. So a stop never buys another QP, whichever push site the
    // event that carried it belonged to.
    bool interrupted = false;
    // THE CALL'S STOP TOKEN (SolveBudget::stop), kept on the solve
    // state so `enter_restoration` can forward it into the restoration sub-solve.
    StopToken stop_token;
    // THE LATCH WAS SET BY THE TOKEN, not by a callback: the restoration
    // sub-solve returned kInterrupted with no callback stop latched on this
    // driver. Always set together with `interrupted`; selects
    // StopReason::kStopRequested at the four restoration-return sites.
    bool token_interrupt = false;
    // THE LATCH CAME FROM A CALLBACK'S kStopReturnBest: the exit
    // returns the best iterate when the tracker holds one. Meaningful only with
    // `interrupted` and not `token_interrupt`; cleared where the latch is.
    bool stop_return_best = false;
    // THE BEST TRACKER IS ARMED, latched at the solve's entry: a
    // callback that uninstalls itself mid-solve does not stop the tracking.
    bool best_armed = false;
    // THE RESTORATION ORDER'S INCUMBENT, on the sub-driver only: the parent
    // violation of the last captured point, or of the phase's start before any capture. NaN
    // until the first measured pass sets it.
    double resto_best_parent_h = std::numeric_limits<double>::quiet_NaN();
    // THE RELATIVE END TEST'S REFUSALS, on the sub-driver only: how many in a row, and the original
    // violation at the last one that found a fall.
    int end_refusals = 0;
    double end_refusal_h = std::numeric_limits<double>::infinity();
    // A PHASE'S LAST STEP LEFT THE POINT AS IT WAS, in every digit, with the radius free; and the
    // multipliers it started from. Where the step's own are the same, the next subproblem is the
    // last one again. Where they are new, the Hessian of the Lagrangian is new too, and the phase
    // can still move; so it can after a step that moves the point and only counts as no motion.
    bool stepped_zero = false;
    Vec zero_step_lambda_e, zero_step_lambda_i;
    // THE PHASE'S STALL WINDOW FIRED at the last measured pass.
    bool resto_stalled = false;
    // EVENTS FIRED, beside `rows_pushed` and for the same reason: the identity
    // `events_fired == rows_pushed` is what proves nothing but `push_history`
    // fires the callback, exactly as `rows_pushed == history.size()` proves
    // nothing but `push_history` pushes. A LOCAL of the solve, deliberately NOT
    // a field on SqpCounters -- the callback is not a counted quantity, and a
    // new counter would move every trace golden file that carries the counters
    // object.
    Index events_fired = 0;

    // ---- SqpOptions::equality_basis ----------------------------------------
    EqualityBasisState eqb;

    // ---- the three named sub-bundles ----------------------------------------
    RestorationExit resto;
    FullStepWatchdog fs;
    BudgetBest mb;
    // THE BEST AS IT STOOD BEFORE THE PASS THAT IMPROVED IT.
    // `mb` and this swap on every improving pass, so a rollback of the point that
    // pass recorded (roll_back_nonfinite_step) puts the previous best back. Valid
    // only while the major's `mb_improved` flag (MajorState) is set.
    BudgetBest mb_before;

    // ---- SqpOptions::hessian_mode == kLbfgsDamped -------------
    // Both engaged at the first subproblem build and never under kExact; `qn_bridge`
    // borrows `qn`. `qn_skip_streak` counts consecutive non-zero-step skips.
    std::unique_ptr<detail::QnModel> qn;
    std::optional<detail::QnLiftBridge> qn_bridge;
    Index qn_skip_streak = 0;
};

// ---------------------------------------------------------------------------
// THE PER-MAJOR BUNDLE. One major's own state: the
// measurement of the iterate it starts from, the history row it will emit, the
// dispatch's answer and the two ownership flags that say which kernel produced
// it, and the trial and SOC objects the acceptance test judges. It dies with
// the major, nothing in `SolveState` references it, and no reference to it
// escapes.
//
// BUILT AT THE LOOP TOP AS OF CUT (c), which is what lets `run_major` return a
// `MajorOutcome` and leave the caller holding everything a terminal exit or an
// accepted commit still has to read. Cut (b) built it AT THE DISPATCH for the
// construction-timing reason the ownership table names
// (docs/notes/2026-09-m6-w5-t6-ownership.md section 10.2), and that reason is
// discharged rather than waived: NOTHING BELOW EVALUATES ANYTHING WHEN IT IS
// CONSTRUCTED. `ev_trial` is the one member a model call ever fills, and it is
// default-constructed here and ASSIGNED at the same point the call has always
// been made -- after the early exits -- so no evaluation moves earlier and no
// counter moves at all. The rest are empty vectors, empty optionals and
// scalars.
// ---------------------------------------------------------------------------
struct SqpSolverImpl::MajorState {
    // ---- THE FOUR ROUTING OUTPUTS, FIRST AND IN THEIR ORIGINAL ORDER --------
    // THE ORDER IS LOAD-BEARING, and it is the only thing about this struct
    // that is. `route_through_ssn_tier` does not change when members are added, and
    // it reaches `mj.qs` and `mj.walk_owns_this_qp` through member offsets: with
    // later additions placed FIRST, `qs` left offset 0, `mov %rbx,%rdi`
    // became `lea 0x118(%rbx),%rdi` at three sites, and an untouched function
    // gained two instructions for no reason anyone chose. Keeping these four
    // first keeps every offset they use identical and that
    // arm byte-identical. Later members are appended below.
    //
    // THE WALK IS THE LAST BRANCH, NEVER THE ORDINARY SUCCESSOR,
    // and `walk_owns_this_qp` is what says so. This initializer is SAFE rather
    // than convenient: an unhandled mode falls to the walk, not to a default
    // kOptimal `qs`.
    QpSolution qs;
    // RUNG A's REPORT, BESIDE `qs` BECAUSE IT IS PART OF THIS ANSWER: engaged
    // only when the certified fallback's elastic rung owns `qs`, and consumed by
    // the elastic branch after the dispatch.
    std::optional<ElasticLadderReport> fallback_report;
    // The interior-point tier's status at the escape that entered the fallback: the ladder row's
    // `main_status` on that route. Read only while `fallback_report` is engaged.
    QpStatus fallback_main_status = QpStatus::kOptimal;
    bool walk_owns_this_qp = true;
    // WHICH KERNEL PRODUCED THIS ROW'S STEP, for `SqpMajorRow::mu` alone: true iff
    // the IPQP tier's own answer, or the SSN warm grade's, is the step -- both
    // run at `opts_.qp.dual_regularization`. Every walk subproblem under kIpqp keeps
    // `row.mu`'s adaptive value.
    bool ipqp_chain_owns_the_step = false;
    // The kernel was asked for this subproblem and gave no answer: the walk's step is compared with
    // p = 0 before it is a trial.
    bool kernel_refused = false;
    // The same without the walk behind the kernel: `qs` is a failed subproblem with the kernel's
    // last point.
    bool kernel_failed = false;
    // The kernel's point was reached along negative curvature (KernelQpAnswer::fall_since_left).
    std::optional<double> fall_since_left;
    std::optional<QpSolution> left_end; // KernelQpAnswer's; see take_left_end
    // x has passed the first-order test, and the subproblem is asked first
    // (SolveState::way_down_here). `converged` is false meanwhile. Where this major gives no step
    // and does not go on, whatever the reason, the solve ends optimal at x (solve_impl's loop).
    bool passed_before_asking = false;
    // The subproblem of this major is that of ask_at_end().
    bool end_check = false;

    // ---- the iterate this major starts from ------------------------------
    // Re-taken by the full-step watchdog when it restores an earlier point, so
    // the row and the convergence test describe where the driver is standing.
    SqpKkt kkt;
    // THE ROW THIS MAJOR EMITS, measured in the space the solve runs in;
    // `push_history` maps a COPY of it into the caller's units.
    SqpMajorRow row;
    // THE ARM THAT OWNS THIS ROW'S QP, for `sqp.major` alone -- the configured
    // mode until the dispatch corrects it.
    QpTraceMode row_qp_mode = QpTraceMode::kWalk;
    // The two caller-unit measurements the export boundary cannot recompute
    // from a scalar. Untouched, and unread, on an unscaled solve.
    CallerScaleRowMeasures caller_row;
    // True once `caller_row` was measured (a row- or column-scaled solve): the caller-unit
    // feasibility gate of the convergence test is then active.
    bool caller_guard = false;
    // The convergence test's feasibility gates at this major's point (detail::FeasibilityGates).
    detail::FeasibilityGates feasibility_gates() const {
        return {kkt.feasibility, caller_row.feasibility, caller_guard};
    }
    // FeasibilityGates::off_rows at this major's point.
    bool off_rows(double h, double tol) const { return feasibility_gates().off_rows(h, tol); }
    // The violation over all rows and bounds in the caller's units, which the best-iterate order
    // compares and keeps. On an unscaled solve the engine's measure is that one.
    double caller_violation() const {
        return caller_guard ? caller_row.feasibility : kkt.feasibility;
    }
    // This major's step is within the no-motion tolerance and is committed unjudged.
    bool unjudged = false;
    // A caller-unit test of stationarity or complementarity refused a point the scaled test had
    // passed, on this major.
    bool caller_refused = false;
    // The caller-unit gate of rows and bounds refused this major's point; read by the message only.
    bool refused_by_row = false;
    // THE MAIN QP'S SCALAR INPUTS AND ROW SPLIT AS DISPATCHED, which the driver may change before
    // it has left the QP (remember_unjudged_subproblem), whether the kernel was asked for it, and
    // whether a step has been judged since.
    QpSolveOverrides asked_overrides;
    double asked_feasibility_limit = 0.0;
    double asked_optimality_limit = 0.0;
    std::shared_ptr<const detail::RowSplit> asked_split;
    int asked_rung = 0;
    bool kernel_asked = false;
    bool judged = false;
    // THE CONVERGENCE DECISION, preserved because the caller's ordinary
    // terminal exit reports kOptimal or kIterationLimit from it.
    bool converged = false;
    // THE INTERRUPT DECISION, beside it and read by the same arm.
    // Written from the latch AS IT STOOD BEFORE this row's own event fired,
    // which is what makes "a stop returned on the terminal row is a no-op"
    // true: that row's exit and verdict were already decided when the callback
    // saw it.
    //
    // WRITTEN AT FIVE SITES: the exit conjunction, and each of
    // the four push sites that follow an `enter_restoration`. The four are what
    // carry a stop taken INSIDE restoration -- through the forwarder, or as the
    // sub-solve's own kInterrupted -- onto the parent's own restoration-return
    // exit, so the parent reports kInterrupted at the point it holds when
    // restoration returns rather than reporting the restoration phase's verdict
    // as if nothing had stopped it. The `resumed` route needs no site of its
    // own: it goes round the loop and the NEXT major's exit conjunction reads
    // the same latch.
    bool interrupted_exit = false;
    // THIS MAJOR'S BUDGET BLOCK RECORDED ITS POINT as the new best, and swapped the
    // previous best into `SolveState::mb_before`. Per major, so
    // a rollback that fires before the block ran (the gradient route) sees false.
    bool mb_improved = false;
    // THE WHOLE OF WHAT THE EVENT REPORTS, snapshotted by `measure_iterate`
    // ONLY when a callback is installed (widened from the two
    // price blocks to the complete measurement).
    //
    // WHY A SNAPSHOT AND NOT A LIVE READ. Four of the ten push sites sit AFTER
    // an `enter_restoration` call, and that function REPLACES the driver's
    // point before it returns: `st.x = x_r` on both routes, and `st.ev` too on
    // the resumed one. An event that read `st.x`, `st.ev.ce` and `st.ev.ci`
    // live at the push therefore reported the RESTORED point's coordinates and
    // constraint residuals beside the stalled row's `f`, `step_norm`, `radius`,
    // `stationarity` and prices -- one event describing two points, measured on
    // both restoration routes in review. Everything the
    // event says is taken HERE instead, at the one statement where the row is
    // measured, and re-taken with the row when the watchdog restores an earlier
    // iterate.
    //
    // ALREADY IN CALLER UNITS. The engine->caller map (the one `finish` applies
    // to the multipliers it exports) is applied at the snapshot, so the push
    // maps nothing at all.
    //
    // Empty, never written and never read on a solve with no callback.
    Vec event_x;
    // REPORT-ONLY: the engine point the row was measured at (taken by measure_iterate on
    // every solve, re-taken with the row), for the next record's step_norm. Four push sites sit
    // after an enter_restoration that replaced st.x, so the push cannot read the point live.
    Vec row_point;
    Vec event_lambda_e, event_lambda_i, event_z;
    // kConstraints: the two constraint blocks, caller units.
    Vec event_ce, event_ci;
    // True when the kConstraints snapshot was taken at a measured point. The
    // blocks can be empty on a measured point (every row free), so their size
    // says nothing about whether the event should compose its row views.
    bool event_rows_measured = false;
    // The four shared diagnostics of this row, computed at measure time from
    // the measurement `mj.kkt` holds and the prices it was folded at. All four
    // NaN when nothing was measured at the point (the non-finite-start row),
    // which is DeclaredDiagnostics' own default -- a zero would read as a
    // converged residual.
    detail::DeclaredDiagnostics event_diag;
    // True when THIS pass's measure_iterate (the last re-take) computed `event_diag`
    // at a measured point. The best tracker then carries that stored value instead
    // of measuring the same point at the same prices a second time.
    bool event_diag_taken = false;

    // ---- the trial point, its judgement, and the SOC correction -----------
    // `ev_trial` is VALUES ONLY until an acceptance upgrades it in place; on a
    // promoted SOC correction it is never upgraded at all and `ev_soc` becomes
    // the next iterate's evaluation instead.
    Vec x_trial;
    NlpEval ev_trial;
    StepContext ctx;
    // The three SOC objects are filled iff `soc_applied`.
    bool soc_applied = false;
    NlpEval ev_soc;
    QpSolution qs_soc;
    Vec x_soc;
    // The model's own words when the promoted correction's derivatives threw;
    // it travels with `ev_soc` and becomes the iterate's at the commit.
    std::string soc_derivative_failure;

    // The step in hand is an elastic ladder's and still misses linearized rows.
    bool relaxed_step_open = false;

    // THE ACCEPTED TRIAL IS A FAILED SUBPROBLEM'S OWN STEP: the
    // commit keeps the multipliers and does not grow the radius.
    bool failure_step = false;

    // THE REJECTED TRIAL'S DERIVATIVES FAILED IN THE UPDATE-ON-REJECT READ and are in
    // evaluation_errors: the same trial offered to restoration is not a second rejection.
    bool trial_derivatives_counted = false;

    // THE STOP TOKEN, NOT THE CALLBACK, ENDED THIS MAJOR: set with
    // `interrupted_exit` at the exit conjunction, and at the post-push poll of
    // an accepted step, when `SolveBudget::stop` was found requested and no
    // callback stop was latched. Selects StopReason::kStopRequested over
    // kCallbackStop and nothing else.
    bool token_exit = false;
#ifdef HVEN_TESTING
    // The walk engine this major's walk ran on (solve_with_walk), for the ladder seam's stand-in
    // for that walk's own failed exit (SqpLadderSeam::fail_walk_qps), which invalidates its cache.
    const QpEngine *walk_engine = nullptr;
#endif
};

// ---------------------------------------------------------------------------
// THE PRE-LOOP SETUP, lifted OUT of `solve_impl_body` whole.
//
// It initialises the caller`s `SolveState` IN PLACE -- every write below lands
// in `st`, through the reference names this function knows the members by, and
// no copy of the state exists at any point. The order of the computation is
// unchanged from when it was inline, and it is load-bearing: the scaling is
// installed after every argument refusal and before every evaluation, the warm
// probe runs before the ingest it gates, the ingest runs before the first
// `eval_nlp`, and the seeded degrade-to-cold undoes the ingest by re-running
// that evaluation.
//
// The members it does NOT touch carry their initial values as default member
// initialisers on `SolveState` itself, where a reader can see them all at once
// rather than hunting them out of 650 lines of setup.
// ---------------------------------------------------------------------------
void SqpSolverImpl::prepare_solve(SolveState &st, AssemblyEvalSeam &seam, const Vec &x0,
                                  const detail::SqpWarmState &warm,
                                  std::unique_ptr<GlobalizationStrategy> strategy) {
    // POINTER IDENTITY, taken first: `full_step_funnel` will aim at this object.
    st.strategy = std::move(strategy);

    // The names this function knows the state by. ALIASES, not copies -- there
    // is one instance and it is `st`.
    SqpResult &out = st.out;
    // The experimental counters this solve's configuration owns (restoration's sub-driver solves
    // through the same body, so its store is activated by its own configuration).
    detail::activate_experimental_counters(out.counters.diagnostics.experimental, experimental_);
    kernel_counts_ = {};
    elastic_kernel_counts_ = {};
    correction_kernel_counts_ = {};
    restoration_kernel_counts_.clear();
    elastic_stop_counts_ = {};
#if defined(HVEN_HAS_QP_KERNEL)
    // The kernel's labels and basis layer go from major to major and not from solve to solve: a
    // second solve on this driver does what the first one did.
    for (const auto &kernel : {kernel_engine_, kernel_rung_engine_}) {
        if (kernel != nullptr) {
            kernel->forget();
        }
    }
#endif
#ifdef HVEN_TESTING
    // The SQP-layer probe counter (docs/testing.md, "the registry probe"): one count per solve
    // body under its owner `test.probe`, so a test sees an SQP-only counter a solve writes, and
    // the activation above is the only thing that marks it written.
    if (experimental_.probe) {
        ++detail::exp_slot(out.counters.diagnostics.experimental,
                           detail::experimental_counter_slot(4294967271u));
    }
#endif
    detail::ProblemScaling &solve_scaling = st.solve_scaling;
    StartLevel &resolved_level = st.resolved_level;
    Vec &x = st.x;
    Vec &lambda_e = st.lambda_e;
    Vec &lambda_i = st.lambda_i;
    NlpEval &ev = st.ev;
    QpSolution &seed = st.seed;
    bool &have_seed = st.have_seed;
    bool &crash_pending = st.crash_pending;
    double &delta = st.delta;
    double &last_dual_mu = st.last_dual_mu;
    double &ssn_prox_ingested = st.ssn_prox_ingested;

    const Index n = seam.n();
    st.n = n;

    // Read once, here, rather than at each of the three sites below
    // that branch on it -- the mode cannot change during a solve, and
    // one named bool keeps "is this an SSN solve" from being three
    // independently maintained expressions.
    st.ssn_mode = opts_.qp_mode == QpMode::kSsn;
    // ... and the same read for the interior-point tier. TWO NAMED BOOLS, not one mode
    // variable: `ssn_mode` also gates the adaptive-mu schedule below, and the dispatch itself
    // is an exhaustive `switch` over `opts_.qp_mode` rather than a chain of these.
    const bool ipm_mode = opts_.qp_mode == QpMode::kIpqp;
    // The cross-major carry is scoped to ONE SQP solve,
    // while the engine outlives the solve; dropped here so a second solve on
    // this driver never restarts from the first one's last iterate.
    if (ipm_mode && ipqp_engine_ != nullptr) {
        ipqp_engine_->reset_warm_carry();
    }
    // The proximal EXPORT accumulator, cleared per solve so nothing leaks
    // from a previous solve() call on this same driver. See the members.
    ssn_prox_sigma_out_ = 0.0;
    ssn_prox_center_sigma_out_ = 0.0;
    ssn_prox_center_x_out_ = Vec();
    ssn_prox_center_lambda_out_ = Vec();

    // WARM-START INGEST.
    //
    // Resolves the level `warm` actually earns and, on a kSeeded-or-above
    // resolution, computes the ingested x/duals/seed this solve starts
    // from. THE RULE:
    //
    //   warm.valid == false                -> kCold (nothing trusted).
    //   valid, DIMENSIONS INCOMPATIBLE      -> kCold. x against n,
    //                                         lambda_e/lambda_i against
    //                                         me()/mi(), and
    //                                         qp_working_set's own (n, mi)
    //                                         shape. Nothing in the object
    //                                         can be read at all, so there
    //                                         is nothing to seed with.
    //   valid, sized, NON-FINITE            -> kCold. Any NaN/Inf in the
    //                                         three ingested vectors. This
    //                                         is the caller-input rule x0
    //                                         itself is held to at the top
    //                                         of this function, applied to
    //                                         the other route the same
    //                                         values can arrive by -- with
    //                                         a DEGRADATION rather than a
    //                                         throw, because a `warm`
    //                                         object is documented as safe
    //                                         to feed back even when stale
    //                                         (start_level.h).
    //   valid, sized, finite, HASH USELESS  -> kSeeded
    //     (0 sentinel, or a mismatch)         ("trusts values,
    //                                         not provenance") --
    //                                         start_level.h's StartLevel
    //                                         note has the exact take/
    //                                         refuse list, and THE SEEDED
    //                                         LEVEL below has this
    //                                         function's half of it. The
    //                                         0 sentinel reaches here from
    //                                         mesh_transfer.h and
    //                                         from_interior_point, which
    //                                         have no model of THIS
    //                                         solve's to hash and say so
    //                                         by contract; no VALID exit
    //                                         of THIS driver emits one
    //                                         (make_warm_start hashes the
    //                                         laid structure when no
    //                                         subproblem was built), and the
    //                                         driver's one
    //                                         remaining 0, the unevaluable
    //                                         start point, is caught by
    //                                         the `warm.valid` line above
    //                                         and never gets here. Either
    //                                         way a stale or foreign `warm`
    //                                         still never throws, and still
    //                                         never authorizes reuse of a
    //                                         factorization built on
    //                                         another matrix -- it now
    //                                         contributes its values
    //                                         instead of nothing.
    //   valid, hash match, warm.hot == null  -> kWarm.
    //   valid, hash match, warm.hot != null  -> kHot, TENTATIVELY (see the
    //                                         note below this block).
    //   SqpOptions::common.start_level then CAPS the result (CommonOptions'
    //   note) -- it can only push the level DOWN, never up.
    //
    // THE SEEDED LEVEL, in this function's own terms. `warm_ingest`
    // (x/duals/activity hint) is true from kSeeded up; `warm_state_ingest`
    // (the trust-region radius, the funnel-width re-base, the
    // Kungurtsev-Diehl full-step window) is true only from kWarm up; the
    // hot handle is offered only at kHot. Those three predicates are the
    // whole of the level's behavioural difference, and each refusal has
    // the same one-line justification: a seeded object cannot justify a
    // quantity measured in another problem's units, or a factorization of
    // another problem's matrix, because it cannot say which problem it
    // came from. Its VALUES, by contrast, are exactly as good as whoever
    // produced them -- and the two producers this level exists for
    // (mesh_transfer.h, crossover.h's from_interior_point) produce good
    // ones.
    //
    // THE HASH IS CHECKED AGAINST THE LAID STRUCTURE, WITHOUT A MODEL CALL.
    // detail::structural_hash (walk_engine.h) hashes the SPARSITY PATTERNS of
    // H/Ae/Ai and never a value, and every subproblem publishes its blocks on
    // the patterns the seam laid from the model's declared structures (under
    // kLbfgsDamped H is instead the UNLIFTED diagonal those subproblems carry).
    //
    // ONE CASE NEEDS VALUES. Under the equality basis a solve's subproblems may
    // carry fewer equality rows than were declared, and which rows are retained
    // is read off the Jacobian's values. So where the declared structure does not
    // match and there are equality rows to split, the split is formed at the
    // point this warm solve stands on (warm.x, projected as below) and the
    // reduced structure is compared. That is the point the solve evaluates first
    // in any case: x0, which a warm solve ignores, is not evaluated here.
    //
    // THE PROBE IS SKIPPED ENTIRELY (no comparison and no model call)
    // unless warm.valid, structure_hash != 0, AND every warm field this
    // ingest would use is already dimensionally consistent with `model`
    // -- x against n, lambda_e/lambda_i against me()/mi(), and
    // qp_working_set's own (n, mi) shape. A dimension mismatch (e.g. a
    // stale object carrying a different me()/mi() entirely) is
    // therefore resolved at ZERO extra cost, and this check is
    // additionally the belt-and-braces net against a hash COLLISION on
    // a same-shape-different-structure pair, which the probe's own
    // comparison cannot rule out on dimensions alone.
    //
    // kHot IS TENTATIVE HERE, and corrected after the FIRST subproblem
    // actually runs. This function does not re-derive walk_engine.h's own
    // reuse-eligibility conditions (a)-(e) -- the engine remains the SOLE
    // gate on whether an offered `warm.hot` is actually usable
    // (structural/values hashes, the effective (primal_delta, dual_mu)
    // pair, the seed working set, and the shared object's own generation
    // counter). resolved_level is set to kHot here purely on the same
    // evidence kWarm already uses PLUS `warm.hot != nullptr`; the FIRST
    // major's own engine_->solve() call (below) is what actually offers
    // the handle, and out.counters.start_level_used is corrected down to
    // kWarm right there if that call's own `qs.counters.k0_reused` reads
    // false -- i.e. this field always ends up recording what was OBSERVED
    // to happen, never merely what was offered.
    // THE CEILING SHORT-CIRCUIT: a conjunct duplicating the ceiling block's
    // condition inline, placed first (cheapest -- a pure read, no model method
    // touched) so the probe never runs when the ceiling was always going
    // to discard its answer: opts_.common.start_level == kCold means
    // resolved_level is capped straight back to kCold a few lines below
    // NO MATTER WHAT the probe would have found -- SqpOptions::
    // start_level's own note says as much ("force EVERY solve on this
    // driver ... to behave exactly as the 2-arg one does"). Without this
    // conjunct that solve can pay the probe's model evaluation for a
    // resolved_level the very next statement is going to discard.
    //
    // The condition is split in two across `warm_dims_plausible` and
    // `probe_is_worth_running` below. `warm_dims_plausible` carries
    // `valid` plus the five size checks; the two conjuncts that are about
    // the PROBE rather than about the object (`structure_hash != 0`, and
    // the ceiling short-circuit) live in `probe_is_worth_running`,
    // because the dimension answer is also needed by the SEEDED gate and
    // the seeded gate cares about neither. The ceiling conjunct is
    // "the ceiling is below kWarm", so a driver capped at kSeeded skips the
    // probe for exactly the reason a kCold-capped one does -- the probe's
    // only possible product is a level the ceiling is about to discard.
    const bool warm_dims_plausible =
        warm.valid && warm.x.size() == n && warm.lambda_e.size() == seam.me() &&
        warm.lambda_i.size() == seam.mi() && warm.qp_working_set.n() == n &&
        warm.qp_working_set.mi() == seam.mi();
    // FINITENESS GATES EVERY INGEST ROUTE, not just the seeded one. SqpWarmState
    // is an aggregate with public fields: a hand-assembled or
    // foreign-solver object can carry warm.x(0) = NaN and a structure_hash
    // that matches, resolve kWarm, and be ingested -- which would contradict
    // solver_counters.h's documented contract that a non-finite ingested
    // vector resolves kCold unconditionally. The three conjuncts sit in
    // `ingest_allowed` so the seeded gate and the probe gate share one
    // answer, which is what that contract says. The three vectors tested are
    // exactly the three that are ingested; `z` is not (this ingest never
    // reads it), and `tr_radius`/`funnel_width` are guarded by their own
    // `>= 0.0` tests, which a NaN fails.
    const bool ingest_allowed = opts_.common.start_level != StartLevel::kCold &&
                                warm_dims_plausible && warm.x.allFinite() &&
                                warm.lambda_e.allFinite() && warm.lambda_i.allFinite();
    // THE SEEDED GATE: dimensions plus FINITENESS, and nothing else --
    // no hash, no probe, no model evaluation.
    if (ingest_allowed) {
        resolved_level = StartLevel::kSeeded;
    }
    const bool probe_is_worth_running =
        ingest_allowed && warm.structure_hash != 0 &&
        static_cast<int>(opts_.common.start_level) >= static_cast<int>(StartLevel::kWarm);
    // THE WARM POINT'S BOX (v0.2.2): under `project_start_point` the warm x is projected onto the
    // box exactly as x0 is (min(max(x, l), u), componentwise), before the first evaluation, so a
    // warm solve too evaluates nothing outside the bounds. Not counted in start_point_clamps,
    // which is stated against the x0 argument. A point inside its box is untouched.
    Vec warm_point;
    if (ingest_allowed) {
        warm_point = warm.x;
        if (opts_.project_start_point && warm_point.size() == seam.lower().size() &&
            warm_point.size() == seam.upper().size() &&
            ((warm_point - seam.lower()).minCoeff() < 0.0 ||
             (seam.upper() - warm_point).minCoeff() < 0.0)) {
            warm_point = warm_point.cwiseMax(seam.lower()).cwiseMin(seam.upper());
        }
    }
    // THE SCALING FACTORS, decided here: after every argument refusal this
    // function makes (so the layer never changes which message a bad call gets)
    // and before any evaluation the loop makes (so no moment is ever served at
    // a different scale from another). They are read at the point the solve
    // stands on -- the warm point of an ingested object, else x0 -- so a warm
    // solve does not evaluate the x0 it ignores. The one extra derivative
    // evaluation it may spend is charged like any other. Inert and free at the
    // shipped default, where it neither evaluates nor installs anything.
    out.counters.evals_full += this->install_solve_scaling(seam, ingest_allowed ? warm_point : x0);
    // A COPY, and NOT a reference into the seam: `finish` puts the seam back to
    // the identity for the length of one evaluation, and a reference would alias
    // the member being overwritten. Empty and free when the solve is unscaled --
    // both factor blocks are then empty vectors.
    solve_scaling = seam.scaling();
    if (probe_is_worth_running) {
        // THE CURVATURE BLOCK'S PATTERN: the laid Hessian's, or under kLbfgsDamped the
        // diagonal on the structural variables that the solve's subproblems carry.
        SpMatRM probe_hessian;
        if (opts_.hessian_mode == SqpHessianMode::kLbfgsDamped) {
            const Index n_struct = qn_probe_struct(n);
            std::vector<Eigen::Triplet<double>> diagonal;
            diagonal.reserve(static_cast<std::size_t>(n_struct));
            for (Index i = 0; i < n_struct; ++i) {
                diagonal.emplace_back(i, i, 1.0);
            }
            probe_hessian = SpMatRM(n, n);
            probe_hessian.setFromTriplets(diagonal.begin(), diagonal.end());
            probe_hessian.makeCompressed();
        } else {
            probe_hessian = seam.hessian_pattern();
        }
        bool matches = combined_pattern_hash(probe_hessian, seam.equality_pattern(),
                                             seam.inequality_pattern()) == warm.structure_hash;
        if (!matches && opts_.advanced.equality_basis && seam.me() > 0) {
            // THE VALUES AND THE JACOBIANS, and nothing else: the split reads Je and the
            // projection be, so no gradient and no Hessian is asked for.
            NlpEval probe_ev = seam.eval_nlp_values(warm_point);
            ++out.counters.diagnostics.evals_values;
            // The Jacobians-alone moment: the two Jacobian calls this block needs,
            // in one request that names exactly them (see the seam's
            // jacobians_only).
            seam.jacobians_only(probe_ev, warm_point);
            if (probe_ev.all_finite && jacobian_values_finite(probe_ev)) {
                QpProblem probe = seam.build_subproblem_without_hessian(probe_ev, warm_point, 1.0,
                                                                        /*n_struct=*/0, 1.0);
                probe.H = probe_hessian;
                detail::EqualityBasis probe_basis;
                probe_basis.set_row_units(detail::caller_row_units(solve_scaling, nullptr).eq);
                detail::inner_basis(detail::InnerPlace::kBasisWarmProbe, &inner_failures_,
                                    probe_basis, probe_ev.Je, seam.lower(), seam.upper());
                record_computation(out.equality_basis, probe_basis);
                // A refused split (kLift) or a refused projection leaves the probe
                // unreduced; its hash then degrades the level. Counted, never silent
                // (SqpEqualityBasisReport::warm_probe_refusals).
                bool probe_reduced = probe_basis.refusal() != detail::EqualityBasisRefusal::kLift;
                if (probe_reduced) {
#ifdef HVEN_TESTING
                    const QpProblem probe_unreduced = probe;
#endif
                    double probe_bound = 0.0;
                    probe_reduced =
                        detail::inner_reduce(detail::InnerPlace::kProjectionWarmProbe,
                                             &inner_failures_, probe_basis, probe, &probe_bound);
#ifdef HVEN_TESTING
                    const double seam_tol =
                        detail::testing::EqualityBasisSeam::warm_probe_forward_tol;
                    if (probe_reduced && probe_basis.reduces() && seam_tol > 0.0 &&
                        !(probe_bound <= seam_tol)) {
                        probe_reduced = false;
                        probe = probe_unreduced; // reduce()'s own failure contract: qp untouched
                    }
#endif
                }
                if (!probe_reduced) {
                    ++out.equality_basis.warm_probe_refusals;
                    ++out.equality_basis.lift_refusals;
                }
                matches = detail::structural_hash(probe) == warm.structure_hash;
            }
        }
        if (matches) {
            resolved_level = warm.hot != nullptr ? StartLevel::kHot : StartLevel::kWarm;
        }
    }
    // A CEILING, never a floor (SqpOptions::common.start_level's own note).
    if (static_cast<int>(opts_.common.start_level) < static_cast<int>(resolved_level)) {
        resolved_level = opts_.common.start_level;
    }
    out.counters.start_level_used = resolved_level;
    // IGNORED AND COUNTED, as the interior-point engine's kCold rung.
    out.counters.payload_ignored =
        (warm.valid && opts_.common.start_level == StartLevel::kCold) ? 1 : 0;
    // THE TWO INGEST PREDICATES. `warm_ingest` means "the values were taken"
    // and is true from kSeeded up. `warm_state_ingest` carries what a seeded
    // object may not claim: the globalization/regularization state gated at
    // kWarm and above. NOT const: THE SEEDED DUAL CLAMP below can degrade a
    // kSeeded resolution to kCold after the fact, and this predicate must
    // follow.
    bool warm_ingest = resolved_level != StartLevel::kCold;
    // THE STATE CARRY IS REFUSED ON A SCALED SOLVE. None of the four
    // things this predicate gates -- the funnel width, the two regularization
    // parameters, the hot factorization -- has a defined image under the layer's
    // map: a funnel width bounds max_j |s_j c_j|, which no scalar recovers from
    // max_j |c_j|, and a hot factorization is a factorization of a DIFFERENT KKT
    // matrix. A scaled solve therefore takes the values and declines the state.
    const bool warm_state_ingest =
        static_cast<int>(resolved_level) >= static_cast<int>(StartLevel::kWarm) &&
        !solve_scaling.active;
    st.warm_state_ingest = warm_state_ingest;
    out.counters.diagnostics.n_seeded = resolved_level == StartLevel::kSeeded ? 1 : 0;

    // The warm point is projected above; `warm_ingest` implies `ingest_allowed`.
    x = warm_ingest ? warm_point : x0;
    lambda_e = warm_ingest ? warm.lambda_e : Vec::Zero(seam.me());
    lambda_i = warm_ingest ? warm.lambda_i : Vec::Zero(seam.mi());
    // THE SCALING LAYER'S INGEST BOUNDARY, and it is exactly these two vectors. Every
    // SqpWarmState this driver emits carries CALLER-scale multipliers (see
    // `finish`), so a scaled solve must map them into its own units before
    // adopting them -- lambda~_j = sf * lambda_j / s_j, the CALLER->ENGINE
    // direction of problem_scaling.h's multiplier map. `x` is untouched because
    // no variable was scaled, and `warm.z` is not ingested on this path at all.
    //
    // NOTHING ABOVE THIS LINE NEEDED THE MAP: the dimension conjuncts, the
    // finiteness gates and the structural-hash probe are all scale-invariant --
    // the probe hashes a SPARSITY PATTERN, which a positive diagonal scaling
    // cannot change.
    if (warm_ingest && solve_scaling.active) {
        if (lambda_e.size() == solve_scaling.eq_rows.size()) {
            lambda_e =
                (lambda_e.array() * solve_scaling.obj / solve_scaling.eq_rows.array()).matrix();
        }
        if (lambda_i.size() == solve_scaling.ineq_rows.size()) {
            lambda_i =
                (lambda_i.array() * solve_scaling.obj / solve_scaling.ineq_rows.array()).matrix();
        }
    }

    // AN INGEST SEEDS THE ENGINE'S WORKING SET from warm.qp_working_set,
    // through the SAME seed path every other major uses
    // (engine_->solve(qp, seed, overrides), below) -- never a bespoke
    // ingestion. seed.x is ZEROED for exactly the reason the WARM
    // SEEDING note gives for every other seed: the trust region
    // centers on p = 0, not on a remembered primal point. A seeded
    // bound/row that no longer fits the FIRST subproblem's own window
    // is silently dropped by walk_engine.h's WINDOW-CONSISTENCY RULE --
    // this ingest leans on that rule rather than duplicating it.
    //
    // AT kSeeded AN EMPTY HINT IS NO HINT, BY RULE. sqp_warm_state.h's own field notes
    // say an ALL-ZERO ineq_active/bound_active means "no activity was
    // attributed", NOT "nothing is active" -- a solve that built no
    // subproblem has no QpSolution to read activity off, and a mesh
    // transfer of such an object propagates the same emptiness. At kWarm
    // and kHot that distinction has never mattered, because the object's
    // provenance is confirmed and an empty working set is still THAT
    // solve's answer; at kSeeded it does, because the seeded level is
    // precisely where objects with nothing to say about activity arrive.
    // So: a kSeeded object whose working set pins no row and no bound is
    // treated as carrying NO activity hint at all, and the first subproblem
    // is left unseeded -- which in turn re-arms SqpOptions::crash_basis
    // below, since a cold-quality activity guess derived from the real
    // first linearization is strictly better information than an empty
    // one. A kSeeded object that DOES carry a hint suppresses the crash
    // basis exactly as a kWarm one does. At every other resolution
    // `!have_seed` below equals `!warm_ingest`: at kWarm/kHot `have_seed`
    // is unconditionally true, at kCold unconditionally false.
    if (warm_ingest) {
        const bool hint_is_empty = resolved_level == StartLevel::kSeeded &&
                                   warm.qp_working_set.active_ineq().empty() &&
                                   warm.qp_working_set.num_free() == n;
        if (!hint_is_empty) {
            seed.x = Vec::Zero(n);
            seed.bound_state = warm.qp_working_set.bound_state();
            seed.ineq_active.assign(static_cast<std::size_t>(seam.mi()), false);
            for (Index row : warm.qp_working_set.active_ineq()) {
                seed.ineq_active[static_cast<std::size_t>(row)] = true;
            }
            have_seed = true;
            // The hint's own size, counted at kSeeded only
            // (SqpCounters::diagnostics.ip_activity_inferred says why, and why the
            // bound half is not folded in). Write-only: nothing below
            // reads it, so this line cannot move a trajectory.
            if (resolved_level == StartLevel::kSeeded) {
                out.counters.diagnostics.ip_activity_inferred =
                    static_cast<Index>(warm.qp_working_set.active_ineq().size());
            }
        }
    }

    // THE CRASH BASIS (SqpOptions::crash_basis). Armed here and consumed at
    // the FIRST subproblem below, where `qp` exists and the seed can be
    // read off it without a model evaluation (see crash_basis_seed's own
    // note). Armed ONLY when no working-set seed was ingested --
    // `!have_seed` is exactly that condition. It can never displace,
    // reorder or interact with an ingested working set (the two are
    // mutually exclusive by construction), nor with the B-1 clear or the
    // zero-major hand-off.
    crash_pending = opts_.advanced.crash_basis && !have_seed;

    // THE RADIUS, and the two pieces of loop state that go with it: the
    // consecutive-rejection count at the CURRENT iterate (the funnel's
    // kRestore gate reads it -- funnel.h conjunct (e)) and the
    // subproblem itself, which is rebuilt only when the iterate MOVES.
    // kWarm INGEST: warm.tr_radius clamped to [opts_.trust_region_min, opts_.trust_region_initial]
    // -- warm.tr_radius < 0 is sqp_warm_state.h's own "never populated"
    // sentinel and is treated as absent (opts_.trust_region_initial stands, exactly as
    // on a cold solve). `warm_state_ingest`, NOT `warm_ingest`: a radius is
    // a step scale on a SPECIFIC problem's variables, so a seeded object --
    // which cannot say which problem it came from -- may not set it. Note
    // mesh_transfer.h DOES carry a radius and argues correctly that a
    // radius is mesh-invariant; that argument is about the transfer, and
    // the refusal here is about provenance, so the two do not conflict.
    delta = opts_.trust_region_initial;
    if (warm_state_ingest && warm.tr_radius >= 0.0) {
        delta = std::clamp(warm.tr_radius, opts_.trust_region_min, opts_.trust_region_initial);
    }
    delta = start_of_iteration_radius(delta);
    // THE PROXIMAL CARRY, INGESTED. `warm_state_ingest`, NOT `warm_ingest`,
    // and for exactly the reason the radius immediately above uses it: a
    // proximal level is a statement about how hard ONE model's subproblems
    // were, so an object that cannot say which model it came from may not
    // set it. That puts this behind the same hash gate as every other state
    // field -- sqp_warm_state.h's `prox_sigma` note states the rule from the
    // other side.
    //
    // SPENT ONCE, at the first SSN subproblem (see its consumption site).
    // It is read even at `qp_mode == QpMode::kWalk` -- reading a double
    // costs nothing and nothing at kWalk ever consumes it -- so this line
    // needs no mode gate to be inert there.
    ssn_prox_ingested =
        (opts_.advanced.ssn_proximal_carry && warm_state_ingest && warm.has_prox_center)
            ? warm.prox_sigma
            : 0.0;

    last_dual_mu = opts_.qp.dual_regularization;

    // ONE model evaluation per ITERATE, shared by the convergence test and
    // the subproblem (see NlpEval). After the first, every iterate's
    // evaluation is the TRIAL evaluation of the step that reached it.
    //
    // FULL, NOT VALUES-ONLY: this `ev` feeds the B-1 gate's
    // stationarity computation below (which needs Je/Ji), the first
    // convergence test (same), and the first subproblem (H/Je/Ji).
    try {
        ev = seam.eval_nlp(x, lambda_e, lambda_i);
    } catch (const EvaluationError &e) {
        // THE START POINT OF A CALLER'S SOLVE propagates it (core/errors.h). A restoration
        // sub-solve's start is the engine's own choice: the sub-solve ends there as at a
        // non-finite value (kNonFiniteStart), and the solve that asked for it reads that exit.
        if (!is_restoration_sub_driver_) {
            throw;
        }
        st.derivative_failure = std::string("EvaluationError in the model evaluation: ") + e.what();
        ev = unevaluable_bundle(seam);
    }
    ++out.counters.evals_full;

    // B-1 REPAIR. Clear every ingested lambda_i whose row is not
    // GEOMETRICALLY ACTIVE at the ingested x, so that the convergence
    // test below -- which runs before this solve has any subproblem of
    // its own -- reads a set of multipliers that is complementary by
    // construction. See this header's THE INGESTED MULTIPLIERS ARE MADE
    // COMPLEMENTARY note for the defect, the choice among the repair
    // menu's four options, and the exact blast radius.
    //
    // The activity test is `cI_j(x) >= -feas_tol`, the same distance test
    // (and the same tolerance) evaluate_kkt already applies to bounds. A
    // NaN row compares false and is therefore NOT cleared, which leaves it
    // to the non-finite exit at the top of the loop rather than quietly
    // dropping it -- the same discipline constraint_violation_l1 states
    // for its own max().
    if (warm_ingest) {
        for (Index j = 0; j < seam.mi(); ++j) {
            if (ev.ci(j) < -opts_.common.feasibility_tol) {
                lambda_i(j) = 0.0;
            }
        }
    }

    // THE SEEDED DUAL CLAMP -- SECOND, BY CONTRACT. See this header's THE
    // SEEDED DUAL CLAMP note above for the value's derivation and for why
    // this order (B-1 clear FIRST, sign enforcement SECOND) is normative
    // rather than incidental. Scoped to kSeeded: every route to kWarm/kHot
    // is hash-gated and its producers are non-negative or bounded by 1e-9
    // relative, so extending it there would move pinned trajectories with
    // no reachable defect to show for it.
    //
    // A NaN lambda_i(j) cannot reach here -- the seeded gate above rejects
    // a non-finite lambda_i outright -- so the two comparisons below
    // partition every value this loop can see.
    if (resolved_level == StartLevel::kSeeded) {
        bool degrade_to_cold = false;
        for (Index j = 0; j < seam.mi(); ++j) {
            if (lambda_i(j) >= 0.0) {
                continue;
            }
            if (lambda_i(j) >= -kSeededDualClampTol) {
                lambda_i(j) = 0.0;
                ++out.counters.diagnostics.seeded_clamped;
            } else {
                degrade_to_cold = true;
                break;
            }
        }
        if (degrade_to_cold) {
            // THE DEGRADATION UNWINDS THE INGEST COMPLETELY, so that what
            // runs from here is a genuine cold solve of `x0` and not a
            // half-ingested hybrid. It costs ONE EXTRA FULL MODEL
            // EVALUATION (the `ev` computed above was taken at `warm.x`,
            // which this solve is no longer standing on) -- that is the
            // price of the contractual ordering, since the B-1 clear that
            // must run first needs cI at the ingested point, and it is paid
            // only on an object already established to be malformed.
            //
            // `delta` needs no unwinding: a seeded ingest never set it
            // (`warm_state_ingest` was false), so it is still opts_.trust_region_initial.
            // Nor do the funnel/full-step blocks, which have not run yet and
            // read `warm_state_ingest` rather than `warm_ingest`.
            resolved_level = StartLevel::kCold;
            out.counters.start_level_used = StartLevel::kCold;
            out.counters.diagnostics.n_seeded = 0;
            out.counters.diagnostics.seeded_clamped = 0;
            out.counters.diagnostics.ip_activity_inferred = 0;
            warm_ingest = false;
            x = x0;
            lambda_e = Vec::Zero(seam.me());
            lambda_i = Vec::Zero(seam.mi());
            have_seed = false;
            crash_pending = opts_.advanced.crash_basis;
            // The row and objective factors were read at the object's point, which this
            // solve has left: they are read again at x0, from the unscaled seam.
            seam.install_scaling(detail::ProblemScaling{});
            out.counters.evals_full += this->install_solve_scaling(seam, x);
            solve_scaling = seam.scaling();
            ev = seam.eval_nlp(x, lambda_e, lambda_i);
            ++out.counters.evals_full;
        }
    }

    st.eqb.basis.reset(seam.me());
    st.eqb.on = opts_.advanced.equality_basis && seam.me() > 0;
    st.eqb.failures = &inner_failures_;
    st.eqb.row_units = detail::caller_row_units(st.solve_scaling, nullptr).eq;
    if (st.eqb.on && ev.all_finite && jacobian_values_finite(ev)) {
        recompute_equality_basis(st.eqb, out.equality_basis, ev.Je, seam.lower(), seam.upper(), 0);
        if (st.eqb.basis.reduces() && ipqp_staged_seed_.has_value() &&
            ipqp_staged_seed_->lambda_e.size() == seam.me()) {
            ipqp_staged_seed_->lambda_e = st.eqb.basis.fold(ipqp_staged_seed_->lambda_e);
            ipqp_staged_seed_->lambda_est_e = Vec::Zero(ipqp_staged_seed_->lambda_e.size());
        }
    }
}

// ---------------------------------------------------------------------------
// THE kSsn DISPATCH ARM, lifted OUT of `solve_impl_body`
// whole. Every read and write crosses as a `SolveState` or `MajorState` member;
// this arm needs nothing else, which is why it takes no further parameter.
//
// IT EMITS BEFORE IT RETURNS. The arm's one `qp.mode` line reports the ARM's
// outcome and is written at the end of the body, exactly where it was, so the
// arm-emit -> successor-emit order is preserved by construction rather than by
// the caller's discipline (ownership doc section 7).
//
// THE DEFERRED FACE REFINEMENT (Gould's lemma, R5) has ONE producer and TWO
// MUTUALLY EXCLUSIVE consumers, and all three are inside this function: the
// hoisted `refine_on_face` below, the usable-result move, and the
// withdrawal/hand-off charge. They sit on opposite sides of the usability gate,
// so there is exactly one consumption per execution -- the property this cut may
// not break, and the property extracting the arm WHOLE is what preserves.
// ---------------------------------------------------------------------------
void SqpSolverImpl::route_through_ssn_tier(SolveState &st, MajorState &mj) {
    // The names this arm knows the state by. ALIASES, not copies.
    SqpResult &out = st.out;
    QpProblem &qp = st.qp;
    QpSolution &seed = st.seed;
    bool &have_seed = st.have_seed;
    double &delta = st.delta;
    Index &ssn_budget_charge = st.ssn_budget_charge;
    double &ssn_prox_ingested = st.ssn_prox_ingested;
    QpSolution &qs = mj.qs;
    bool &walk_owns_this_qp = mj.walk_owns_this_qp;
    walk_owns_this_qp = false;
    // THE PROXIMAL CARRY, spent HERE and only here -- first
    // subproblem of the solve, once. `ssn_prox_ingested` is
    // consumed (set to 0) whether or not the ladder used it, so a
    // first subproblem retried at a shrunken radius does not
    // re-apply it. Same one-shot discipline as the crash basis
    // above, and for the same reason.
    const SsnOptions sopts = ssn_options(ssn_prox_ingested);
    ssn_prox_ingested = 0.0;
    QpSolveOverrides ssn_overrides;
    ssn_overrides.trust_region_radius = delta;
    // primal_delta/dual_mu are LEFT AT THEIR SENTINELS, which
    // ssn_engine.h resolves to the engine's own opts_ pair -- i.e.
    // to exactly `opts_.qp`, the same pair the walk is constructed
    // with. The adaptive schedule is already off for this solve
    // (see `adaptive_mu_active` above), so `overrides.dual_mu` is
    // its sentinel too and the two kernels would agree even if this
    // line forwarded it.
    SsnResult sres;
    detail::QnLiftBridge *const qn = st.qn_bridge ? &*st.qn_bridge : nullptr;
    const SsnStart ssn_start = ssn_start_from_qp_seed(have_seed ? &seed : nullptr, qp);
    // THIS ARM'S `qp.mode` line is written at the END of the arm, not
    // here: it reports the ARM's outcome, which the branches below decide.
    HVEN_SQP_SEAM_ROUTE(kSsn);
    detail::inner_ssn(
        detail::InnerPlace::kSemismooth, &inner_failures_, ssn_engine(), qn, sres, [&] {
            qn != nullptr ? qn->solve(ssn_engine(), qp, ssn_start, sopts, ssn_overrides, &sres)
                          : ssn_engine().solve(qp, ssn_start, sopts, ssn_overrides, &sres);
        });
    HVEN_SQP_SEAM_SOURCE(sres);
    // THE ANSWER GUARD AT THE SOURCE (qp_inexact_acceptance.h): before the usability gate, the
    // proximal centre, the refinement and the counters read it. A broken exit is an escape.
    (void)admit_ssn_answer(ssn_engine(), qp.n(), qp.me(), qp.mi(), sres);
    // GOULD'S LEMMA (R5).
    //
    // INERT AND STRUCTURALLY SO at the shipped default:
    // `SqpOptions::ssn_certify_from_face` is false, so
    // `sopts.defer_certification` is false, so no SsnResult can
    // ever carry `certification_deferred` and this whole block is
    // one predictable false branch on a path that has already paid
    // a sparse factorization.
    //
    // WITH THE LEVER ON the tier-3 face solve is hoisted to HERE --
    // ahead of the usability gate's own consumers -- because it is
    // now the thing that decides whether the certificate stands:
    //   * accepted -> the face KKT's inertia gate inside
    //     refine_on_face IS the second-order evidence, and the
    //     deferred verification is never paid;
    //   * refused -> the deferred verification is paid, on the
    //     matrix ssn_engine.h left in place, at the shipped cost
    //     and for the shipped verdict. It may WITHDRAW the
    //     certificate (kIndefinite / kSingular), which rewrites
    //     `sres` into an escape that the gate below then routes to
    //     the walk exactly as an in-loop escape is routed;
    //   * the exit was not usable anyway (the trust-region gate) ->
    //     nothing is being certified, so the pending evidence is
    //     discarded unread and the subproblem hands off. This is
    //     the one path on which the lever saves a factorization
    //     WITHOUT a refinement behind it; it is structurally
    //     unreachable on the certifying path (see this header's
    //     kSsnTrViolationFactor note) and therefore contributes
    //     nothing on the shipped corpora.
    //
    // The face solve must be hoisted rather than duplicated: a
    // second refine_on_face call would pay a second factorization
    // and destroy the very saving being measured.
    QpSolution r5_refined;
    bool r5_have = false;
    bool r5_took = false;
    if (sres.certification_deferred) {
        if (ssn_exit_is_a_usable_step(sres, sopts.fb_tol)) {
            const QpSolution r5_face = ssn_result_to_qp_solution(sres, experimental_.qp);
            // An inexact face answer is taken iff the driver's rule accepts it.
            HVEN_SQP_SEAM_ROUTE(kFace);
            // trace: qp.mode silent -- the tier-3 face EQP on a face the SSN
            // already produced, not a kernel the dispatch chooses between.
            const auto refine = [&] {
                return qn != nullptr
                           ? qn->refine_on_face(*engine_, qp, r5_face, ssn_overrides, r5_refined)
                           : engine_->refine_on_face(qp, r5_face, ssn_overrides, r5_refined);
            };
            const QpStatus r5_outcome =
                detail::inner_face(detail::InnerPlace::kFaceForCertificate, &inner_failures_,
                                   *engine_, qn, qp, r5_refined, refine);
            r5_took = detail::face_refinement_taken(admitted_face(qp, r5_outcome, r5_refined),
                                                    r5_refined, inexact_bounds(), out.counters);
            r5_have = true;
            if (r5_took) {
                // GOULD'S LEMMA, SPENT. The face EQP's own KKT
                // system was factorized inside refine_on_face and
                // passed its inertia gate -- (n_f, m_f, 0), i.e.
                // the reduced Hessian on the identified face is
                // positive definite -- which IS the second-order
                // condition a certifying exit on that face wants.
                // The pending evidence is therefore SUPERSEDED,
                // not skipped, and dropping it unread is the whole
                // of the saving.
                ssn_engine().discard_deferred_certification();
            } else {
                detail::inner_deferred_certificate(&inner_failures_, ssn_engine(), sres);
            }
        } else {
            ssn_engine().discard_deferred_certification();
        }
    }
    accumulate_ssn_counters(out.counters.diagnostics.ssn, sres.counters);
    // THE PROBE BUDGET'S SSN CHARGE (see `ssn_budget_charge`'s own
    // declaration note for the rule). Paid whether this subproblem
    // certifies or hands off -- an escape's factorizations were
    // spent either way, and they are precisely the work the budget
    // could not previously see.
    ssn_budget_charge += sres.factorizations;
    // THE EXPORT SIDE OF THE PROXIMAL CARRY: the MAX over this
    // solve's SSN subproblems. sqp_warm_state.h's `prox_sigma` note
    // says why the max rather than the last. THE LEVEL IS
    // PROVENANCE-FREE and is taken over EVERY subproblem, escaped
    // ones included -- an exhausted ladder is exactly the evidence
    // "this solve needed damping" that the carry exists to
    // transmit. THE CENTRE IS NOT, and is stamped below, AFTER the
    // usability gate; see its own note there.
    ssn_prox_sigma_out_ = std::max(ssn_prox_sigma_out_, sres.prox_sigma);
    // A STOP: run_major abandons this subproblem; no walk is started. Its
    // factorizations are charged here, as a hand-off's are, since `qs` will not carry them.
    if (detail::stop_flag_set(qp_stop_)) [[unlikely]] {
        if (r5_have) {
            charge_refused_face_refinement(out.counters, r5_refined, ssn_budget_charge);
        }
        charge_ssn_subproblem_cost(out.counters, sres);
        return;
    }
    if (ssn_exit_is_a_usable_step(sres, sopts.fb_tol)) {
        // THE CENTRE IS STAMPED ONLY FROM A USABLE EXIT, not beside
        // the sigma above: the subproblem that sets the max sigma is
        // typically an EXHAUSTED LADDER, i.e. an ESCAPED solve, whose
        // x ssn_engine.h measures at 133x-160x the trust region and
        // whose export certifies nothing. The carried centre would
        // therefore, by construction, usually be a DIVERGED POINT --
        // shipped on the SqpWarmState interface under a field documented
        // as "the point it was reached at". No live defect (the
        // centres are unread today), but this gate keeps them
        // trustworthy for when a reader does. The centre carries its
        // OWN high-water mark, so it is the largest sigma among
        // CERTIFYING subproblems; when none certified, the sigma
        // carries alone and both vectors stay empty.
        if (sres.prox_sigma > ssn_prox_center_sigma_out_) {
            ssn_prox_center_sigma_out_ = sres.prox_sigma;
            ssn_prox_center_x_out_ = sres.x;
            bool lift_ok = true;
            ssn_prox_center_lambda_out_ = prox_center_lambda(
                eq_basis_view_, sres.lambda_e, sres.lambda_i, lift_ok, &inner_failures_);
            if (!lift_ok) {
                ++eq_prox_lift_failures_;
            }
        }
        qs = ssn_result_to_qp_solution(sres, experimental_.qp);
        // --- TIER 3: THE STABLE-FACE REFINEMENT ----------------
        // See this header's THE SEMISMOOTH-NEWTON TIER note and
        // QpEngine::refine_on_face's own contract for the design;
        // only the mechanics are here. ONE exact solve on the face
        // the SSN just identified, which is what restores the
        // walk-exact SUBPROBLEM complementarity identity (an FB kernel
        // stopping at |phi| <= fb_tol cannot supply that identity on its
        // own). The identity makes the NLP complementarity the convergence
        // test now gates small at a step's end; it is no longer the
        // reason the term goes ungated.
        //
        // ITS COST -- one factorization, paid whether or not the
        // result is used -- is folded into `qs.counters` BEFORE the
        // common accumulation below, so it lands in
        // SqpCounters::factorizations with every other
        // factorization and needs no accumulation site of its own.
        // `qs.counters` (the SSN's own cost) is preserved across
        // the swap: refine_on_face reports only what ITS call paid.
        // R5: `r5_have` says the face solve already ran, above, as
        // the certificate itself -- so it is CONSUMED here rather
        // than re-run. At the shipped default r5_have is false and
        // this is the same call in the same place it has always
        // been.
        QpSolution refined;
        bool took;
        if (r5_have) {
            took = r5_took;
            refined = std::move(r5_refined);
        } else {
            HVEN_SQP_SEAM_ROUTE(kFace);
            // trace: qp.mode silent -- the tier-3 face EQP on the certifying
            // SSN exit's face; excluded by kind (QpModeTraceEvent).
            const auto refine = [&] {
                return qn != nullptr ? qn->refine_on_face(*engine_, qp, qs, ssn_overrides, refined)
                                     : engine_->refine_on_face(qp, qs, ssn_overrides, refined);
            };
            const QpStatus refined_outcome =
                detail::inner_face(detail::InnerPlace::kFaceSemismooth, &inner_failures_, *engine_,
                                   qn, qp, refined, refine);
            took = detail::face_refinement_taken(admitted_face(qp, refined_outcome, refined),
                                                 refined, inexact_bounds(), out.counters);
        }
        const Index refine_facts = refined.counters.factorizations;
        const Index refine_steps = refined.counters.diagnostics.eqp_refine_steps;
        // The same read, for the EQP-refinement counter group this call can also have spent
        // (solver_counters.h): read BEFORE the swap below overwrites
        // `refined.counters`, charged after it, exactly as the two above.
        const Index refine_res_iters = refined.counters.diagnostics.eqp_refine_iters;
        const Index refine_refusals = refined.counters.diagnostics.eqp_residual_refusals;
        const Index refine_drift_refusals = refined.counters.diagnostics.eqp_row_drift_refusals;
        const Index refine_gray = refined.counters.diagnostics.optimal_row_gray_exits;
        const Index refine_scaled = refined.counters.diagnostics.sparse_scaled_retakes;
        const Index refine_matched = refined.counters.diagnostics.sparse_matched_retakes;
        const Index refine_retake_refused = refined.counters.diagnostics.sparse_retake_refusals;
        const Index refine_polish = refined.counters.diagnostics.eqp_polish_steps;
        const Index refine_cond = refined.counters.diagnostics.dense_platform_retakes;
        const Index refine_flagged = refined.counters.diagnostics.dense_flagged_factorizations;
        const Index refine_dense = refined.counters.dense_factorizations;
        const Index refine_refactors = refined.counters.diagnostics.dense_singular_refactors;
        const Index refine_shifted_refusals =
            refined.counters.diagnostics.dense_shifted_solve_refusals;
        // The face's certificate reading, carried across the swap below like
        // the EQP-refinement group: it travels with whichever answer this subproblem keeps.
        QpCounters refine_cert;
        detail::fold_terminal_certificate_counters(refine_cert, refined.counters);
        if (took) {
            // TASK-6 INSTRUMENT (re-review NF-1), and it is counted
            // HERE, before the move, because `refined` is the only
            // object that holds the ADOPTED face prices at this
            // point and it is about to be moved from. Strictly
            // negative only -- see the counter's own note in
            // sqp_solver_types.h for why no tolerance appears here.
            for (Index j = 0; j < refined.lambda_i.size(); ++j) {
                if (refined.lambda_i(j) < 0.0) {
                    ++out.counters.diagnostics.ssn.ssn_refine_neg_duals;
                }
            }
            refined.counters = qs.counters;
            qs = std::move(refined);
            ++out.counters.diagnostics.ssn.ssn_refinements;
        } else {
            ++out.counters.diagnostics.ssn.ssn_refine_refused;
        }
        // TASK-6 INSTRUMENT. The refinement's OWN cost, charged
        // alongside the fold into qs.counters.factorizations below
        // so the two can never disagree: this field is the numerator
        // of the "what does tier 3 cost at corpus scale" ratio, and
        // it is read against SqpCounters::factorizations, which the
        // very next line feeds.
        out.counters.diagnostics.ssn.ssn_refine_factorizations += refine_facts;
        qs.counters.factorizations += refine_facts;
        qs.counters.diagnostics.eqp_refine_steps += refine_steps;
        qs.counters.diagnostics.eqp_refine_iters += refine_res_iters;
        qs.counters.diagnostics.eqp_residual_refusals += refine_refusals;
        qs.counters.diagnostics.eqp_row_drift_refusals += refine_drift_refusals;
        qs.counters.diagnostics.optimal_row_gray_exits += refine_gray;
        qs.counters.diagnostics.sparse_scaled_retakes += refine_scaled;
        qs.counters.diagnostics.sparse_matched_retakes += refine_matched;
        qs.counters.diagnostics.sparse_retake_refusals += refine_retake_refused;
        qs.counters.diagnostics.eqp_polish_steps += refine_polish;
        qs.counters.diagnostics.dense_platform_retakes += refine_cond;
        qs.counters.diagnostics.dense_flagged_factorizations += refine_flagged;
        qs.counters.dense_factorizations += refine_dense;
        qs.counters.diagnostics.dense_singular_refactors += refine_refactors;
        qs.counters.diagnostics.dense_shifted_solve_refusals += refine_shifted_refusals;
        detail::fold_terminal_certificate_counters(qs.counters, refine_cert);
        ssn_budget_charge += refine_facts;
    } else {
        // THE HAND-OFF. Every escape, and the driver's own
        // trust-region refusal, land here identically: the SSN
        // iterates are DISCARDED (nothing below reads `sres` again)
        // and the walk re-solves this same subproblem from the same
        // seed it would have had at kWalk. One hand-off per QP --
        // there is no second SSN attempt on this subproblem, and
        // from here the walk owns it, elastic tier and all.
        walk_owns_this_qp = true;
        // THE HOISTED FACE SOLVE, CHARGED HERE WHEN THE EXIT IT
        // WAS PAID FOR IS ABANDONED. See
        // charge_refused_face_refinement's own note for the path
        // and for why the fields are these four.
        //
        // `r5_have` HERE IMPLIES `r5_took == false`, and that is a
        // structural fact rather than an observation: an ACCEPTED
        // refinement discards the deferral unread and leaves `sres`
        // untouched, and the usability gate is a pure function of
        // `sres` -- so it still reads the true it read at the
        // hoist, and control is in the certifying branch above, not
        // here. The only way to reach this line with a hoisted
        // solve behind it is refusal followed by WITHDRAWAL, which
        // is exactly the refusal this charges.
        if (r5_have) {
            charge_refused_face_refinement(out.counters, r5_refined, ssn_budget_charge);
        }
        // `ssn_escapes` at the driver scale counts SUBPROBLEMS
        // HANDED OFF (accumulate_ssn_counters' own note). The engine
        // already reported 1 for a genuine escape; this adds the one
        // case it cannot know about -- a certifying exit the
        // trust-region gate refused, where its own count was 0.
        if (sres.escape_reason == SsnEscape::kNone) {
            ++out.counters.diagnostics.ssn.ssn_escapes;
            // And it is the ONE census bucket with no SsnEscape
            // value behind it, written at the same site and under
            // the same condition as the total it partitions. See
            // SqpCounters::diagnostics.ssn's census note (sqp_solver_types.h) for why
            // the sixth bucket exists.
            ++out.counters.diagnostics.ssn.ssn_escape_gate_refused;
        }
        // AND ITS COST IS STILL PAID. `qs` below is the WALK's
        // solution, so the escaped attempt's own factorizations reach
        // no other accumulation site -- they were simply LOST, which
        // is the same "vanishing work" class as the restoration
        // fold's, and it breaks sqp_solver_types.h's documented `ssn_iters <=
        // factorizations` invariant outright. Charged HERE and only
        // here: on the CERTIFYING path the same two fields travel
        // across inside ssn_result_to_qp_solution, so this branch is
        // the one place they would otherwise disappear, and there is
        // no double count.
        charge_ssn_subproblem_cost(out.counters, sres);
    }
    // ONE LINE FOR THIS ARM'S INVOCATION, whichever branch above ran:
    // a hand-off is `kRouted` (the walk re-solves it and writes its own
    // line below), a usable certified exit is `kOptimal`.
    if (ipqp_trace_ != nullptr) {
        QpModeTraceEvent mev;
        mev.mode = QpTraceMode::kSsn;
        mev.outcome = walk_owns_this_qp ? QpTraceOutcome::kRouted : QpTraceOutcome::kOptimal;
        mev.iters = sres.counters.ssn_iters;
        mev.site = QpTraceModeSite::kDispatch;
        emit_trace_qp_mode(mev);
    }
}

// ---------------------------------------------------------------------------
// THE kIpqp DISPATCH ARM -- the routing chain --
// lifted OUT of `solve_impl_body` whole.
//
// WHAT CROSSES, AND WHY EXPLICITLY. Beyond the two state bundles this arm reads
// `seam.epoch()` (the symbolic hoist's key), the major index (the trace's
// `major` field and the escape ladder's own record), `tr_shrink_retry` (a
// shrink-retry neither re-centres the cross-major carry nor charges the ladder),
// the caller's own `overrides` (the walk levers the certified fallback runs
// with); this major's `row` and `row_qp_mode` are on the bundle
// (corrected to kSsn on the two warm-grade routes). Each is a parameter rather
// than a captured name, and each is the ownership table's section 6 crossing
// list, item for item.
//
// IT EMITS BEFORE IT RETURNS, and the order inside the arm is the contract: the
// fallback verdict precedes the route/mode pair, and `route_through_ssn_warm_grade`
// emits its own `ssn_warm_grade` line from inside itself, therefore ahead of the
// route/mode pair on the two routes that call it (ownership doc section 7).
//
// THE SECOND WALK SITE IS DELIBERATE AND STAYS HERE: the certified feasibility
// fallback runs the elastic ladder ON THE WALK ENGINE inside this arm and leaves
// `walk_owns_this_qp` false. It is not one of the four routes the shared
// successor serves and it is not folded into it (ownership doc section 6.2).
// ---------------------------------------------------------------------------
void SqpSolverImpl::route_through_ipqp_tier(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                            Index iter, bool tr_shrink_retry,
                                            const QpSolveOverrides &overrides) {
    // The names this arm knows the state by. ALIASES, not copies.
    SqpResult &out = st.out;
    QpProblem &qp = st.qp;
    NlpEval &ev = st.ev;
    QpSolution &seed = st.seed;
    bool &have_seed = st.have_seed;
    double &delta = st.delta;
    Index &ssn_budget_charge = st.ssn_budget_charge;
    Index &ipqp_budget_charge = st.ipqp_budget_charge;
    double &ssn_prox_ingested = st.ssn_prox_ingested;
    IpqpEscapeLadder &ipqp_ladder = st.ipqp_ladder;
    std::optional<StructureEpoch> &ipqp_analysis_epoch = st.ipqp_analysis_epoch;
    QpSolution &qs = mj.qs;
    std::optional<ElasticLadderReport> &fallback_report = mj.fallback_report;
    bool &walk_owns_this_qp = mj.walk_owns_this_qp;
    bool &ipqp_chain_owns_the_step = mj.ipqp_chain_owns_the_step;
    walk_owns_this_qp = false;
    // === THE INTERIOR-POINT TIER, SECTION 2.3 AS AMENDED ==========
    // The chain in order IS the contract, and the numbered banners below mark its
    // steps (spec section 2.3). THE DRIVER BRANCHES ON `escape_reason`, NEVER ON
    // `status`, which would let the routing promote a suspicion to a certificate.
    QpSolveOverrides ipqp_overrides;
    ipqp_overrides.trust_region_radius = delta;
    // primal_delta/dual_mu are LEFT AT THEIR SENTINELS as the SSN arm leaves them:
    // this tier validates and then does not read them (ipqp_engine.h's solve()
    // contract) -- it carries its own (rho, delta).

    // --- 0. RETIREMENT (section 6.1) -------------------------------
    // Checked FIRST, ahead of even the domain gate: "retired for the remainder of
    // that solve" means the rest go to the default engine unconsulted, and a decline
    // counted here would be a consultation.
    if (ipqp_ladder.retired()) {
        walk_owns_this_qp = true;
        return;
    }

    // --- 1. THE DOMAIN GATE, PRE-SOLVE -----------------------------
    // Re-derived HERE from the tier's own two free functions, so the decline happens
    // before the engine is entered at all. A DECLINE IS NOT AN ESCAPE: nothing is
    // charged to the K = 3 tally and the walk runs from its ORDINARY seed, not cold.
    const IpqpBox ipqp_box = make_ipqp_box(qp, ipqp_effective_tr_radius(opts_.qp, ipqp_overrides));
    if (!make_ipqp_bounds(ipqp_box).in_domain()) {
        ++out.counters.diagnostics.ipqp.ipqp_declined_pinned;
        ++out.counters.diagnostics.ipqp.ipqp_to_walk;
        walk_owns_this_qp = true;
        return;
    }

    // --- THE SOLVE -------------------------------------------------
    // THE SYMBOLIC HOIST'S EPOCH GATE: the
    // analysis is reused across majors OF THIS SOLVE only while the structure epoch
    // holds. Recorded unconditionally -- the engine's `analyzed_` is the authority.
    const bool structure_epoch_moved =
        !ipqp_analysis_epoch.has_value() || *ipqp_analysis_epoch != seam.epoch();
    const IpqpOptions iopts = ipqp_options(structure_epoch_moved);
    // THE SEED: the staged payload seeds the FIRST tier entry and
    // is spent there; every later entry restarts from the engine's own carry, dropped
    // rather than refused when a block's size does not match (degrade cold).
    // The staging slot has a SECOND writer -- a disproved entry's certified
    // solution, staged at route 5b below under `ipqp_reseed_after_disproval`. It
    // arrives here by the same path and is gated by the same size check.
    const IpqpSeed *ipqp_seed = nullptr;
    IpqpSeed ipqp_carry_across_majors;
    if (ipqp_staged_seed_.has_value()) {
        ipqp_seed = &*ipqp_staged_seed_;
    } else if (const IpqpSeed *carry = ipqp_engine().warm_carry(); carry != nullptr) {
        // ACROSS A MAJOR THE DUALS CARRY, THE PRIMAL BLOCK DOES NOT: a
        // shrink-retry re-solves the SAME subproblem, so the whole state carries there.
        ipqp_seed = carry;
        if (!tr_shrink_retry) {
            ipqp_carry_across_majors = *carry;
            ipqp_carry_across_majors.x.setZero();
            ipqp_carry_across_majors.s.setZero();
            ipqp_carry_across_majors.zeta.setZero();
            ipqp_seed = &ipqp_carry_across_majors;
        }
    }
    detail::QnLiftBridge *const qn = st.qn_bridge ? &*st.qn_bridge : nullptr;
    // Under the lift the tier's own carry is in an earlier lift's coordinates; the bridge
    // re-lifts it (qn_lift_bridge.h).
    if (ipqp_seed != nullptr &&
        (qn != nullptr ? !qn->ipqp_seed_usable(*ipqp_seed, qp)
                       : (ipqp_seed->x.size() != qp.n() || ipqp_seed->lambda_e.size() != qp.me() ||
                          ipqp_seed->lambda_i.size() != qp.mi()))) {
        ipqp_seed = nullptr;
    }
    // task 8: the trace `major` field -- the one fact the engine
    // cannot know on its own (no `major` parameter on solve()).
    ipqp_engine().set_trace_major(iter + 1);
    // THIS CHAIN'S `qp.mode` line comes from emit_ipqp_route_and_mode
    // below -- one per routing destination, which is what it decides.
    HVEN_SQP_SEAM_ROUTE(kIpqp);
    IpqpResult ires =
        detail::inner_ipqp(detail::InnerPlace::kInterior, &inner_failures_, ipqp_engine(), qn, [&] {
            return qn != nullptr ? qn->solve(ipqp_engine(), qp, ipqp_seed, iopts, ipqp_overrides)
                                 : ipqp_engine().solve(qp, ipqp_seed, iopts, ipqp_overrides);
        });
    HVEN_SQP_SEAM_SOURCE(ires);
    // THE ANSWER GUARD AT THE SOURCE (qp_inexact_acceptance.h): before the census, the ladder,
    // the trace and the routing read it. A broken exit is the tier's numerical escape.
    (void)admit_ipqp_answer(ipqp_engine(), qp.n(), qp.me(), qp.mi(), ires);
    ipqp_staged_seed_.reset();
    ipqp_analysis_epoch = seam.epoch();
    accumulate_ipqp_counters(out.counters.diagnostics.ipqp, ires.counters);
    // THE PROBE BUDGET'S TIER CHARGE, the `ssn_budget_charge` rule verbatim (spec
    // 3.4). Paid whether this subproblem is adopted or abandoned -- an escape's
    // factorizations were spent either way.
    ipqp_budget_charge += ires.counters.ipqp_factorizations;
    // A STOP: run_major abandons this subproblem; no fallback runs. Its
    // factorizations are charged here, as an escape's are.
    if (detail::stop_flag_set(qp_stop_)) [[unlikely]] {
        charge_ipqp_subproblem_cost(out.counters, ires);
        return;
    }
    const bool usable = ipqp_exit_is_a_usable_step(ires, opts_.qp, iopts);
    // THE ENGINE INVARIANT, CHECKED WHERE IT IS FIRST RELIED ON: `escape_reason ==
    // kNone` MEANS a converged, FINITE point, so a kNone
    // result carrying a non-finite export is an engine regression, not a routing row.
    if (!usable && ires.escape_reason == IpqpEscape::kNone && !ires.declined_pinned) {
        throw std::logic_error(fmt::format(
            "SqpSolver: the IPQP tier returned IpqpEscape::kNone with a point the routing "
            "chain cannot use (x size {}, all-finite {}) at major {} -- kNone means a "
            "converged FINITE point, and every non-finite iterate, residual or step "
            "escapes kNumerical inside the tier (spec 2.2, plan section 7 note h). This is "
            "an engine invariant violation, not a routing outcome",
            ires.x.size(), ires.x.size() > 0 && ires.x.allFinite(), iter + 1));
    }
    // THE SECTION 6.1 TALLY, FED THE ROUTING CHAIN'S CLASSIFICATION AND NOT THE
    // CENSUS'S: a converged `kBudget` exit is
    // `ipqp_escape_budget` to the census but a SUCCESS here -- and it RESETS the tally.
    const IpqpLadderOutcome ladder_outcome = ires.declined_pinned ? IpqpLadderOutcome::kDeclined
                                             : usable             ? IpqpLadderOutcome::kSuccess
                                                                  : IpqpLadderOutcome::kEscape;
    if (!tr_shrink_retry && ipqp_ladder.record(ladder_outcome, iter + 1)) {
        out.counters.diagnostics.ipqp.ipqp_tier_retired_after = ipqp_ladder.retired_after();
    }
    // THE CARRY DROPS ON EVERY GENUINE ESCAPE: a
    // point the tier could not certify does not seed the next major.
    if (ladder_outcome == IpqpLadderOutcome::kEscape) {
        ipqp_engine().reset_warm_carry();
    }

    // task 8: `ipqp.route`/`qp.mode`'s shared face facts, valid on
    // all three branches below (populated even on an escape).
    Index ipqp_trace_face_rows = 0;
    Index ipqp_trace_face_bounds = 0;
    if (ipqp_trace_ != nullptr) {
        for (bool active : ires.ineq_active) {
            ipqp_trace_face_rows += active ? 1 : 0;
        }
        for (BoundState bs : ires.bound_state) {
            ipqp_trace_face_bounds += (bs != BoundState::kFree) ? 1 : 0;
        }
    }
    const auto emit_ipqp_route_and_mode = [&](IpqpTraceRouteTarget to, QpTraceOutcome outcome) {
        if (ipqp_trace_ == nullptr) {
            return;
        }
        IpqpRouteTraceEvent rev;
        rev.to = to;
        rev.uncertain = ires.counters.ipqp_face_uncertain;
        rev.face_rows = ipqp_trace_face_rows;
        rev.face_bounds = ipqp_trace_face_bounds;
        emit_trace_route(rev);
        QpModeTraceEvent mev;
        mev.mode = QpTraceMode::kIpqp; // explicit -- this arm's only mode.
        mev.outcome = outcome;
        mev.iters = ires.counters.ipqp_iters;
        mev.site = QpTraceModeSite::kDispatch;
        emit_trace_qp_mode(mev);
    };

    // THE SSN WARM GRADE (items 3 and 4), unless a stop abandons the subproblem first or
    // during the grade: then nothing is routed, traced or handed to the walk.
    const auto route_to_warm_grade = [&]() {
        if (detail::stop_flag_set(qp_stop_)) [[unlikely]] {
            return;
        }
        walk_owns_this_qp = route_through_ssn_warm_grade(qp, ires, delta, ssn_prox_ingested,
                                                         ssn_budget_charge, out.counters, qs, qn);
        if (detail::stop_flag_set(qp_stop_)) [[unlikely]] {
            walk_owns_this_qp = false;
            return;
        }
        ipqp_chain_owns_the_step = !walk_owns_this_qp;
        mj.row_qp_mode = QpTraceMode::kSsn;
        emit_ipqp_route_and_mode(IpqpTraceRouteTarget::kSsn, QpTraceOutcome::kRouted);
    };

    if (usable) {
        // --- 2. THE TIER-3 REFINEMENT (section 2.3 item 3) ---------
        // THE SAME SHARED POLISH STEP THE SSN ARM RUNS, not a fourth engine.
        // Its accepted-path inertia gate (n_f, m_f, 0) is ALSO a
        // certificate, which is why a downgraded tier certificate routes here.
        QpSolution face = ipqp_result_to_qp_solution(ires, experimental_.qp);
        // THE HAND-OFF ASSERTION.
        assert_ipqp_hand_off_window(ipqp_box, ires);
        // THE REFINEMENT IS A ROUTING DESTINATION, and counting it is what closes the
        // partition -- see `ipqp_to_refine`'s own doc comment.
        ++out.counters.diagnostics.ipqp.ipqp_to_refine;
        QpSolution refined;
        HVEN_SQP_SEAM_ROUTE(kFace);
        // trace: qp.mode silent -- the tier-3 face EQP on the IPQP tier's own
        // face; excluded by kind, and it reports no minor count for `iters`.
        const auto refine = [&] {
            return qn != nullptr ? qn->refine_on_face(*engine_, qp, face, ipqp_overrides, refined)
                                 : engine_->refine_on_face(qp, face, ipqp_overrides, refined);
        };
        const QpStatus refined_outcome = detail::inner_face(
            detail::InnerPlace::kFaceInterior, &inner_failures_, *engine_, qn, qp, refined, refine);
        const bool took = detail::face_refinement_taken(admitted_face(qp, refined_outcome, refined),
                                                        refined, inexact_bounds(), out.counters);
        const Index refine_facts = refined.counters.factorizations;
        const Index refine_steps = refined.counters.diagnostics.eqp_refine_steps;
        // The same read, for the EQP-refinement counter group this call can also have spent
        // (solver_counters.h): read BEFORE the swap below overwrites
        // `refined.counters`, charged after it, exactly as the two above.
        const Index refine_res_iters = refined.counters.diagnostics.eqp_refine_iters;
        const Index refine_refusals = refined.counters.diagnostics.eqp_residual_refusals;
        const Index refine_drift_refusals = refined.counters.diagnostics.eqp_row_drift_refusals;
        const Index refine_gray = refined.counters.diagnostics.optimal_row_gray_exits;
        const Index refine_scaled = refined.counters.diagnostics.sparse_scaled_retakes;
        const Index refine_matched = refined.counters.diagnostics.sparse_matched_retakes;
        const Index refine_retake_refused = refined.counters.diagnostics.sparse_retake_refusals;
        const Index refine_polish = refined.counters.diagnostics.eqp_polish_steps;
        const Index refine_cond = refined.counters.diagnostics.dense_platform_retakes;
        const Index refine_flagged = refined.counters.diagnostics.dense_flagged_factorizations;
        const Index refine_dense = refined.counters.dense_factorizations;
        const Index refine_refactors = refined.counters.diagnostics.dense_singular_refactors;
        const Index refine_shifted_refusals =
            refined.counters.diagnostics.dense_shifted_solve_refusals;
        // The face's certificate reading, carried across the swap below like
        // the EQP-refinement group: it travels with whichever answer this subproblem keeps.
        QpCounters refine_cert;
        detail::fold_terminal_certificate_counters(refine_cert, refined.counters);
        if (took) {
            ++out.counters.diagnostics.ipqp.ipqp_refine_accepted;
            ipqp_chain_owns_the_step = true;
            // `face.counters` (the TIER's own cost) is preserved across
            // the swap for the reason the SSN arm preserves it:
            // refine_on_face reports only what ITS call paid.
            refined.counters = face.counters;
            qs = std::move(refined);
            qs.counters.factorizations += refine_facts;
            qs.counters.diagnostics.eqp_refine_steps += refine_steps;
            qs.counters.diagnostics.eqp_refine_iters += refine_res_iters;
            qs.counters.diagnostics.eqp_residual_refusals += refine_refusals;
            qs.counters.diagnostics.eqp_row_drift_refusals += refine_drift_refusals;
            qs.counters.diagnostics.optimal_row_gray_exits += refine_gray;
            qs.counters.diagnostics.sparse_scaled_retakes += refine_scaled;
            qs.counters.diagnostics.sparse_matched_retakes += refine_matched;
            qs.counters.diagnostics.sparse_retake_refusals += refine_retake_refused;
            qs.counters.diagnostics.eqp_polish_steps += refine_polish;
            qs.counters.diagnostics.dense_platform_retakes += refine_cond;
            qs.counters.diagnostics.dense_flagged_factorizations += refine_flagged;
            qs.counters.dense_factorizations += refine_dense;
            qs.counters.diagnostics.dense_singular_refactors += refine_refactors;
            qs.counters.diagnostics.dense_shifted_solve_refusals += refine_shifted_refusals;
            detail::fold_terminal_certificate_counters(qs.counters, refine_cert);
            ipqp_budget_charge += refine_facts;
            emit_ipqp_route_and_mode(IpqpTraceRouteTarget::kRefine, QpTraceOutcome::kOptimal);
        } else {
            // --- 3. REFUSED -> THE SSN WARM GRADE (item 4) --------
            ++out.counters.diagnostics.ipqp.ipqp_refine_refused;
            // The refusal's own cost, which no other site can see: on
            // the accepted path the same two fields travel across
            // inside `qs`, so this is charged exactly once.
            out.counters.factorizations += refine_facts;
            out.counters.diagnostics.eqp_refine_steps += refine_steps;
            out.counters.diagnostics.eqp_refine_iters += refine_res_iters;
            out.counters.diagnostics.eqp_residual_refusals += refine_refusals;
            out.counters.diagnostics.eqp_row_drift_refusals += refine_drift_refusals;
            out.counters.diagnostics.optimal_row_gray_exits += refine_gray;
            out.counters.diagnostics.sparse_scaled_retakes += refine_scaled;
            out.counters.diagnostics.sparse_matched_retakes += refine_matched;
            out.counters.diagnostics.sparse_retake_refusals += refine_retake_refused;
            out.counters.diagnostics.eqp_polish_steps += refine_polish;
            out.counters.diagnostics.dense_platform_retakes += refine_cond;
            out.counters.diagnostics.dense_flagged_factorizations += refine_flagged;
            out.counters.dense_factorizations += refine_dense;
            out.counters.diagnostics.dense_singular_refactors += refine_refactors;
            out.counters.diagnostics.dense_shifted_solve_refusals += refine_shifted_refusals;
            detail::accumulate_terminal_certificate_counters(
                out.counters.diagnostics.terminal_certificate, refine_cert);
            ipqp_budget_charge += refine_facts;
            charge_ipqp_subproblem_cost(out.counters, ires);
            route_to_warm_grade();
        }
    } else if (ires.escape_reason == IpqpEscape::kIndefinite) {
        // --- 4. SADDLE-SUSPECT -> THE SSN WARM GRADE (item 4) -----
        // A reading WAS taken and disagreed. SSN's uncertain
        // band absorbs the tie rows the ratio rule left UNCERTAIN and flips the whole
        // implied active set at once; the walk would only re-derive the same face.
        charge_ipqp_subproblem_cost(out.counters, ires);
        route_to_warm_grade();
    } else {
        // --- 5. A GENUINE ESCAPE -> THE WALK, COLD (item 5) -------
        // Numerical, infeasible-suspect, early stall, and iteration-cap budget. THE
        // ITERATE IS DISCARDED: nothing below reads `ires` again, and the walk starts
        // from zero rather than from a point the tier could not certify.
        //
        // THE WALK RUNS WITH THE CALLER'S OWN LEVERS (`overrides`, carrying the
        // adaptive-mu schedule when the caller left it on): only the subproblems the
        // TIER solves have the schedule suppressed.
        ++out.counters.diagnostics.ipqp.ipqp_to_walk;
        charge_ipqp_subproblem_cost(out.counters, ires);
        // The window is the elastic branch's own (see its note below): the radius THIS
        // solve was given, which is what rung A folds into its box.
        SqpFallbackVerdictTraceEvent fallback_verdict;
        const detail::CallerRowUnits row_units = detail::caller_row_units(
            st.solve_scaling, st.eqb.basis.reduces() ? &st.eqb.basis.retained() : nullptr);
        qs = certified_feasibility_fallback(
            *engine_, qp, ev, have_seed ? &seed : nullptr, ires.infeasibility_evidence, overrides,
            opts_, std::min(delta, opts_.qp.trust_region_radius), out.counters, mj.row,
            fallback_report, fallback_verdict, ipqp_trace_, elastic_rung_tier(), qn,
            dual_sign_units(), &inner_failures_, elastic_stop(), &row_units);
        mj.fallback_main_status = ires.status;
        emit_trace_fallback_verdict(fallback_verdict);
        // --- 5b. THE DISPROVED ENTRY'S RECOVERABLE STATE ---
        // The escape above dropped the carry; a DISPROVAL then says the relaxation
        // shut, so `qs` is a certified solution of THIS subproblem with carried
        // multipliers. Offered to the next entry through the SAME staged-seed slot
        // the warm currency uses -- no second entry point -- and subject to the same
        // size gate there ("degrade cold" when a block does not match).
        // The two other verdicts keep today's cold path: neither exhaustion nor a
        // relaxed answer is a solution of the subproblem the tier was asked about.
        if (opts_.advanced.ipqp_reseed_after_disproval &&
            fallback_verdict.verdict == SqpTraceFallbackVerdict::kDisproved) {
            ipqp_staged_seed_ = detail::build_ipqp_disproval_seed(qs, qp);
        }
        emit_ipqp_route_and_mode(IpqpTraceRouteTarget::kWalk, QpTraceOutcome::kEscaped);
    }
}

// ---------------------------------------------------------------------------
// THE WALK INVOCATION -- the ONE shared successor of the
// dispatch, lifted OUT of `solve_impl_body`.
//
// FOUR ROUTES REACH IT and it serves them identically: the kWalk arm's bare
// `break`, the kIpqp tier's retirement, the kIpqp domain decline, and the kSsn
// hand-off (directly, or through the IPQP chain's warm grade). Its caller is the
// single `if (mj.walk_owns_this_qp)` that follows the switch; a major routed
// here by a retirement or a decline shows only this line, which is today's
// behaviour and the reason those two arms emit nothing of their own.
//
// It is NOT the elastic ladder's walk: that one runs inside the kIpqp arm, on the
// same engine, with `walk_owns_this_qp` false, and is deliberately left there
// (ownership doc section 6.2).
// ---------------------------------------------------------------------------

// The inputs of this major's main QP that are not its own data. All but those kept in `mj` are
// still as dispatched wherever this is called.
detail::SubproblemKey SqpSolverImpl::subproblem_key(const SolveState &st,
                                                    const MajorState &mj) const {
    detail::SubproblemKey key;
    key.x = st.x;
    key.lambda_e = st.lambda_e;
    key.lambda_i = st.lambda_i;
    key.overrides = mj.asked_overrides;
    key.feasibility_limit = mj.asked_feasibility_limit;
    key.optimality_limit = mj.asked_optimality_limit;
    key.split = mj.asked_split;
    key.rung = mj.asked_rung;
    key.leave_points = st.looks_for_descent();
    key.seeded = st.have_seed;
    if (st.have_seed) {
        key.seed_x = st.seed.x;
        key.seed_bounds = st.seed.bound_state;
        key.seed_rows = st.seed.ineq_active;
#if defined(HVEN_HAS_QP_KERNEL)
        // Once the kernel was asked, its labels as that call found them.
        if (const auto *labels = kernel_engine_ == nullptr ? nullptr
                                 : mj.kernel_asked         ? kernel_engine_->offered_labels(st.seed)
                                                           : kernel_engine_->warm_labels(st.seed)) {
            for (const auto s : labels->state) {
                key.labels.push_back(static_cast<std::uint8_t>(s));
            }
            for (const auto s : labels->side) {
                key.labels.push_back(static_cast<std::uint8_t>(s));
            }
        }
#endif
    }
    if (st.qn) {
        key.lift = st.asked.hold(st.qn->mixed_lift());
    }
    return key;
}

// The QP this major is about to dispatch, against those left unjudged since the last judged step.
bool SqpSolverImpl::repeats_asked_subproblem(SolveState &st, const MajorState &mj, bool compare) {
    if (st.asked.size() == 0) {
        return false;
    }
    // A retry after a failed subproblem asks the same QP from another start on purpose.
    if (compare && st.retry_rungs_used == 0 && st.qp_failures_in_a_row == 0) {
        const detail::SubproblemKey key = subproblem_key(st, mj);
        if (st.asked.holds(detail::subproblem_checksum(st.qp, key), key)) {
            return true;
        }
    }
    Index &peak = counter_on_use(st.out.counters.diagnostics.experimental,
                                 detail::kExpSlotSqpUnjudgedQpListPeak);
    peak = std::max(peak, st.asked.size() + 1); // this one included
    return false;
}

// Only under QpMode::kWalk: the other tiers carry centres and escape state between majors that the
// key does not hold.
void SqpSolverImpl::remember_unjudged_subproblem(SolveState &st, const MajorState &mj) {
    // A check at the end (ask_at_end) never comes here unjudged: it goes on only with an answer
    // that is usable and a step that is not zero, and such a step is judged.
    if (mj.judged || opts_.qp_mode != QpMode::kWalk) {
        return;
    }
    detail::SubproblemKey key = subproblem_key(st, mj);
    const std::uint64_t checksum = detail::subproblem_checksum(st.qp, key);
    st.asked.remember(checksum, std::move(key));
}

// x STAYS, AND THE MULTIPLIERS CHANGE. The kernel's step went along negative curvature of the
// Lagrangian and is not taken. That curvature can come from the multipliers alone: a row that is
// not active at x, or not as strongly, still has the price of an earlier subproblem. Then the same
// Hessian asks for the same way down in every smaller region. The kernel had a first-order point
// before it went down, whose multipliers it tested. They replace those in hand, unless these
// already pass the first-order test at x; the Hessian is formed again, and the next subproblem
// starts from that point's labels. They are exact at x if that point is the zero step, and an
// estimate if it is not.
//
// THEY PROVE NOTHING HERE: the next major measures x with them before it reads any test. Where they
// pass it, a way down can still be there that comes from the objective or from the prices that x
// does need. So that major asks before the solve ends, and from there on the multipliers stay: each
// rejection only halves the region, until a step is accepted, the subproblem has none, or the
// region can shrink no further.
//
// IT ENDS BY THE REGION ALONE. New multipliers make a new subproblem, so neither the list of those
// asked nor the test for a repeated one ends such a run, and the multipliers need not settle at a
// fixed x. Hence only together with a region that shrinks: at a rejected step and at a rung after a
// failed subproblem. Each taking halves it at least, and none goes below trust_region_min: at one x
// and between two restorations that is at most log2(D / trust_region_min) times, D the radius of
// the first, and as often again from trust_region_initial once an optimal end is checked there; one
// more from an infinite radius. A rejection halves the region too. A zero step, or a cold start
// after a failed subproblem, keeps it, and nothing here bounds their number: an answer allows the
// next cold start, and a judged step, also a failed subproblem's own that is refused, empties the
// list of those asked. Then only a limit of the solve is sure to end the run, as it is with the
// experimental trust_region_reset, which lets a zero step widen the region.
bool SqpSolverImpl::take_left_end(SolveState &st, MajorState &mj) {
    if (!mj.left_end || mj.row.elastic_applied) { // the ladder's step is its own
        return false;
    }
    st.way_down_here = true;
    if (mj.passed_before_asking) { // those in hand pass the test at x
        return false;
    }
    Vec lambda_e;
    if (!detail::inner_lift(detail::InnerPlace::kLiftStep, &inner_failures_, st.eqb.basis,
                            mj.left_end->lambda_e, lambda_e)) {
        ++st.out.equality_basis.lift_refusals;
        ++st.out.equality_basis.lift_refusal_sites.commit_lift;
        st.eqb.refuse_pending = true;
        return false;
    }
    st.lambda_e = std::move(lambda_e);
    st.lambda_i = std::move(mj.left_end->lambda_i);
    // The kernel left the point, as the objective fell there. The mark says less for it: it
    // withholds "infeasible" and does not say that the word would be false.
    st.prices_without_second_order = true;
    st.seed = std::move(*mj.left_end);
    st.seed.x.setZero(); // never re-center the radius; see WARM SEEDING
    st.have_seed = true;
    st.subproblem_is_stale = true;
    return true;
}

void SqpSolverImpl::put_back_row_values(const SolveState &st) const {
    if (callback_rows_ != nullptr && st.ev.rows.size() > 0) {
        detail::ProblemAccess::put_back_row_values(*callback_rows_, st.x, st.ev.rows);
    }
}

#if defined(HVEN_HAS_QP_KERNEL)
bool SqpSolverAccess::rung_kernel_keeps_labels(const SqpSolver &solver) {
    const auto &engine = solver.impl().kernel_rung_engine_;
    return engine != nullptr && engine->keeps_labels();
}
#endif

void SqpSolverImpl::set_row_accuracy(const SolveState &st, QpSolveOverrides &o) const {
    // Off the exact-step path, and inside a restoration sub-solve, the pair stays at "no cap": the
    // overrides -- and the QP dump -- are exactly what they were before the cap existed.
    if (!experimental_.qp.converged_refinement || is_restoration_sub_driver_) {
        return;
    }
    o.row_accuracy_cap = detail::row_accuracy_cap_of(constraint_violation_l1(st.ev));
    o.row_accuracy_eq_rows = st.qp.me();
}

void SqpSolverImpl::solve_with_walk(SolveState &st, MajorState &mj,
                                    const detail::SqpWarmState &warm,
                                    const QpSolveOverrides &overrides, bool offer_hot,
                                    bool use_crash) {
    // The names this successor knows the state by. ALIASES, not copies.
    QpProblem &qp = st.qp;
    QpSolution &seed = st.seed;
    bool &have_seed = st.have_seed;
    QpSolution &crash_seed = st.crash_seed;
    QpSolution &qs = mj.qs;
    mj.row_qp_mode = QpTraceMode::kWalk;
    detail::QnLiftBridge *const qn = st.qn_bridge ? &*st.qn_bridge : nullptr;
    // R2's condition: did this solve start from a non-empty working set?
    const QpSolution *start = (offer_hot || have_seed) ? &seed : use_crash ? &crash_seed : nullptr;
    st.last_solve_warm_nonempty =
        start != nullptr && (std::any_of(start->bound_state.begin(), start->bound_state.end(),
                                         [](BoundState b) { return b != BoundState::kFree; }) ||
                             std::any_of(start->ineq_active.begin(), start->ineq_active.end(),
                                         [](bool b) { return b; }));
#if defined(HVEN_HAS_QP_KERNEL) // use_active_set_kernel() refuses elsewhere
    // A phase on the kernel always has a start (use_active_set_kernel): without a seed the activity
    // of the iterate, within the tolerance of the subproblem's rows, so that a held side hardly
    // moves the start off them. The cold rung after it would be the same solve again.
    if (is_restoration_sub_driver_ && kernel_alone(st) && !offer_hot && !have_seed) {
        if (start == nullptr) {
            Index rows = 0;
            Index bounds = 0;
            (void)detail::crash_basis_seed(qp, opts_.qp.feasibility_tol, crash_seed, rows, bounds);
            start = &crash_seed;
        }
        st.last_solve_warm_nonempty = false;
    }
    // Not where the walk stands in for a tier, and not with a hot handle, a retry rung or the exact
    // step on the active set: these are the walk's own. The last is counted. Without the walk
    // behind the kernel a hot handle is not used, and those two rungs are never taken (next_rung).
    if (active_set_kernel_ && opts_.qp_mode == QpMode::kWalk && qn == nullptr &&
        (!walk_behind_kernel_ || (!offer_hot && st.pending_rung == RetryRung::kNone))) {
        if (experimental_.qp.converged_refinement) {
            ++kernel_counts_.not_asked_refinement;
        } else if (solve_with_kernel(st, mj, start)) {
            return;
        }
    }
#endif
    // R3: a retry that takes the algebra rung runs on the other algebra.
    QpEngine &eng = st.pending_rung == RetryRung::kAlgebra ? algebra_retry_engine() : *engine_;
    if (&eng != engine_.get()) {
        tag_qp_dump(eng, is_restoration_sub_driver_, mj.row.trial, "rung_algebra");
    }
#ifdef HVEN_TESTING
    mj.walk_engine = &eng;
#endif
    HVEN_SQP_SEAM_ROUTE(kWalk);
    qs = detail::inner_walk(detail::InnerPlace::kWalk, &inner_failures_, eng, qn, qp, [&] {
        return qn != nullptr ? (offer_hot   ? qn->solve(eng, qp, seed, overrides, warm.hot)
                                : have_seed ? qn->solve(eng, qp, seed, overrides)
                                : use_crash ? qn->solve(eng, qp, crash_seed, overrides)
                                            : qn->solve(eng, qp, overrides))
               : offer_hot   ? eng.solve(qp, seed, overrides, warm.hot)
               : have_seed   ? eng.solve(qp, seed, overrides)
               : use_crash   ? eng.solve(qp, crash_seed, overrides)
                             : eng.solve(qp, overrides);
    });
    HVEN_SQP_SEAM_SOURCE(qs);
    // THE ANSWER GUARD AT THE SOURCE (qp_inexact_acceptance.h): before the inexact rule, the trace
    // line and every consumer below read it.
    (void)admit_qp_answer(eng, qp, qs);
    // An inexact answer is decided HERE, before any consumer reads the status
    // (qp_inexact_acceptance.h): accepted, it is the major's ordinary step; refused, it is the
    // failed subproblem it was before the contract.
    detail::resolve_qp_inexact(qs, inexact_bounds(), detail::QpInexactSite::kMain, st.out.counters);
    // THE WALK'S OWN LINE, at the invocation and not at the `kWalk`
    // dispatch arm: this is where the kernel has actually run, so the
    // status and the minor count are the ones it produced.
    if (ipqp_trace_ != nullptr) {
        QpModeTraceEvent mev;
        mev.mode = QpTraceMode::kWalk;
        mev.outcome = trace_outcome_of(qs.status);
        mev.iters = qs.counters.minor_iters;
        mev.site = QpTraceModeSite::kDispatch;
        emit_trace_qp_mode(mev);
    }
}

#if defined(HVEN_HAS_QP_KERNEL)
detail::KernelQpAdapter &SqpSolverImpl::main_kernel() {
    if (kernel_engine_ == nullptr) {
        kernel_engine_ = std::make_shared<detail::KernelQpAdapter>(kernel_options());
    }
    return *kernel_engine_;
}

bool SqpSolverImpl::solve_with_kernel(SolveState &st, MajorState &mj, const QpSolution *start) {
    detail::KernelQpAdapter &kernel = main_kernel();
    const detail::QpInexactBounds bounds = main_kernel_bounds();
    mj.kernel_asked = true;
    const bool search = st.looks_for_descent();
    kernel_counts_.descents_withheld += search ? 0 : 1;
    // trace: qp.mode silent -- QpTraceMode has no value for the kernel; kernel_counts() has its
    // calls and ends.
    detail::KernelQpAnswer a =
        detail::inner_kernel(detail::InnerPlace::kKernel, &inner_failures_, kernel, [&] {
            return kernel.solve({.qp = st.qp,
                                 .seed = start,
                                 // as the walk resolves it
                                 .radius = std::min(st.delta, opts_.qp.trust_region_radius),
                                 .stop = qp_stop_,
                                 .inexact = &bounds,
                                 .nlp_feasibility_tol = opts_.common.feasibility_tol,
                                 .give_last_point = !walk_behind_kernel_,
                                 .leave_points = search,
                                 .row_limit = mj.asked_feasibility_limit});
        });
    count_kernel_call(kernel_counts_, a);
    // After a refusal the walk's step is no step of the kernel; a last point without it is one.
    mj.fall_since_left =
        a.usable() || !walk_behind_kernel_ ? a.fall_since_left : std::optional<double>{};
    mj.left_end = mj.fall_since_left ? std::move(a.left_end) : std::nullopt;
    if (!a.usable() && !walk_behind_kernel_) {
        // A failed subproblem. Without a last point (an exception, a call that did not begin) the
        // zero step stands in, as for a walk that threw.
        if (a.last_point) {
            mj.qs = std::move(*a.last_point);
        } else {
            detail::refuse_broken_qp_answer(mj.qs, st.qp.n(), st.qp.me(), st.qp.mi());
            mj.qs.x = Vec::Zero(st.qp.n());
            mj.qs.x_stands_in = true;
        }
        kernel_counts_.last_points += mj.qs.x_stands_in ? 0 : 1;
        mj.qs.counters.minor_iters = a.iterations; // the caller adds them to the solve's
        mj.qs.counters.factorizations = a.factorizations;
        mj.kernel_failed = true;
        mj.row.kernel_step = true;
        mj.row.mu = 0.0;
        engine_->invalidate_hot_state();
        return true;
    }
    if (!a.usable()) {
        // The work was done, and the limits on it have to see it. kStopped: the walk reads the same
        // flag before its first iteration, and the solve ends there as it does today.
        st.out.counters.qp_minor_iters += a.iterations;
        st.out.counters.factorizations += a.factorizations;
        mj.kernel_refused = true;
        return false;
    }
    mj.qs = std::move(a.solution);
    mj.row.kernel_step = true;
    mj.row.mu = 0.0; // the kernel regularizes nothing; st.last_dual_mu stays the walk's
    // The state kept in the walk's engine is of an earlier subproblem.
    engine_->invalidate_hot_state();
    (void)admit_qp_answer(*engine_, st.qp, mj.qs);
    // The adapter has asked the same rule; here it is counted and the answer marked as accepted.
    detail::resolve_qp_inexact(mj.qs, bounds, detail::QpInexactSite::kMain, st.out.counters);
    return true;
}

QpSolution SqpSolverImpl::solve_correction_on_kernel(SolveState &st, const QpProblem &qp,
                                                     const QpSolution &seed) {
    const detail::QpInexactBounds bounds = main_kernel_bounds();
    // The value of the model at 0 is no reference: the correction has other sides than the
    // subproblem whose step it corrects, and 0 misses them. No stop flag, as for the walk's.
    // Only the main subproblem looks for a way down where its second order is not verified
    // (SolveState::looks_for_descent), so a correction does not.
    SideAnswer a = solve_side_on_kernel(
        detail::InnerPlace::kCorrectionKernel, main_kernel(),
        {.qp = qp,
         .seed = &seed,
         .radius = std::min(st.delta, opts_.qp.trust_region_radius), // as the walk resolves it
         .inexact = &bounds,
         .compare_with_zero = false,
         .nlp_feasibility_tol = opts_.common.feasibility_tol,
         .leave_points = false,
         .row_limit = detail::qp_row_limit(
             {qp, st.x, std::min(st.delta, opts_.qp.trust_region_radius), st.solve_scaling,
              opts_.common.feasibility_tol, opts_.qp.feasibility_tol})},
        correction_kernel_counts_, /*infeasible_is_failure=*/false, &inner_failures_);
    if (a.refusal == detail::KernelQpRefusal::kIterationLimit) {
        // Still a failed correction; soc_qp_iteration_limits reads the status.
        a.solution.status = QpStatus::kIterationLimit;
    }
    (void)admit_qp_answer(*engine_, qp, a.solution);
    // Decided here, by the bounds that the adapter has asked, as for a main subproblem.
    detail::resolve_qp_inexact(a.solution, bounds, detail::QpInexactSite::kSoc, st.out.counters);
    return std::move(a.solution);
}

static bool region_limited_after_pins(const QpSolution &qs, const std::vector<std::uint8_t> &sides);

// Whether a variable that can move has no cost here, no entry of H and none of a row, a stored 0
// being no entry. The subproblem is constant along it, and the kernel leaves it aside when it
// certifies a point. The problem itself need not be constant: -x^4 is empty at its maximum. One
// triangle of H is stored, so an entry of H counts for its row and for its column.
static bool has_empty_column(const QpProblem &qp) {
    std::vector<bool> used(static_cast<std::size_t>(qp.n()), false);
    for (const SpMatRM *m : {&qp.H, &qp.Ae, &qp.Ai}) {
        for (Index i = 0; i < m->outerSize(); ++i) {
            for (SpMatRM::InnerIterator it(*m, i); it; ++it) {
                if (it.value() != 0.0) {
                    used[static_cast<std::size_t>(it.col())] = true;
                    if (m == &qp.H) {
                        used[static_cast<std::size_t>(i)] = true;
                    }
                }
            }
        }
    }
    for (Index j = 0; j < qp.n(); ++j) {
        if (!used[static_cast<std::size_t>(j)] && qp.g(j) == 0.0 && qp.lower(j) != qp.upper(j)) {
            return true;
        }
    }
    return false;
}

detail::EndWord SqpSolverImpl::ask_at_end(SolveState &st, MajorState &mj,
                                          const AssemblyEvalSeam &seam) {
    using detail::EndWord;
    using detail::kernel::DescentSearch;
    detail::EndCheckCounts &count = kernel_counts_.end;
    // Without a negative d'Hd the excess below is never positive, and there is nothing to ask. This
    // is read from the entries of H, by the test that the walk decides with; the caller's
    // declaration does not count. H is finite: the major has refused any other subproblem. With a
    // negative row multiplier this is not taken for an answer: finish() sets it to zero, and the
    // Hessian for the multipliers that are returned would be another one.
    if ((st.lambda_i.array() >= 0.0).all() && detail::hessian_is_nonneg_diagonal(st.qp.H)) {
        ++count.convex;
        return EndWord::kCertified;
    }
    detail::KernelQpAdapter &kernel = main_kernel();
    const detail::QpInexactBounds bounds = main_kernel_bounds(); // the kernel alone, here
    const double radius = st.end.open ? st.delta : opts_.trust_region_initial;
    // Without a seed: the activity of the last answer can hide the way down. And without the
    // caller's declaration that H is convex, which would answer the question unasked.
    // trace: qp.mode silent -- QpTraceMode has no value for the kernel; kernel_counts().end has the
    // check's calls and work.
    detail::KernelQpAnswer a =
        detail::inner_kernel(detail::InnerPlace::kKernel, &inner_failures_, kernel, [&] {
            return kernel.solve(
                {.qp = st.qp,
                 .radius = std::min(radius, opts_.qp.trust_region_radius),
                 .stop = qp_stop_,
                 .inexact = &bounds,
                 .nlp_feasibility_tol = opts_.common.feasibility_tol,
                 .use_declaration = false,
                 .row_limit = detail::qp_row_limit(
                     {st.qp, st.x, std::min(radius, opts_.qp.trust_region_radius), st.solve_scaling,
                      opts_.common.feasibility_tol, opts_.qp.feasibility_tol})});
        });
    ++count.asked;
    count.iterations += a.iterations;
    count.factorizations += a.factorizations;
    const auto ends = [&](EndWord word) { // the step is not used, and its work is counted here
        st.out.counters.qp_minor_iters += a.iterations;
        st.out.counters.factorizations += a.factorizations;
        return word;
    };
    const EndWord unverified =
        a.search == DescentSearch::kSeenNotMade || a.search == DescentSearch::kGivenBack
            ? EndWord::kWayDownLeft
            : EndWord::kNotVerified;
    QpSolution &qs = a.solution;
    if (!a.usable() || admit_qp_answer(*engine_, st.qp, qs) ||
        (qs.status != QpStatus::kOptimal && qs.status != QpStatus::kInexact)) {
        return ends(unverified);
    }
    // The step that would be tried: inside the bounds. A zero step by the driver's test is none.
    Vec d = qs.x;
    Vec x_trial;
    (void)detail::project_step_onto_box(st.x, seam.lower(), seam.upper(), d, x_trial);
    const double length = d.size() > 0 ? d.lpNorm<Eigen::Infinity>() : 0.0;
    const bool zero = !region_limited_after_pins(qs, st.step_limit_sides) &&
                      length <= qp_no_motion_tol(opts_.qp.feasibility_tol, length);
    // All in the units of the solve; the model's Hessian was refused if it had an entry below the
    // diagonal.
    const double excess =
        zero ? 0.0
             : detail::curvature_excess({st.ev, st.qp.H, st.x, st.lambda_e, st.lambda_i, mj.kkt.z,
                                         seam.lower(), seam.upper(), d});
    if (!detail::falls_by_curvature(excess, st.ev.f)) {
        // A side whose price is not clearly above 0 was held all the same: it can close a way down.
        // And along a variable that the subproblem does not see, nothing is known.
        if (qs.status != QpStatus::kOptimal || std::isnan(excess) || qs.certificate.weakly_active ||
            has_empty_column(st.qp)) {
            return ends(unverified);
        }
        ++count.certified;
        count.certified_with_step += length > 0.0 ? 1 : 0;
        return ends(EndWord::kCertified);
    }
    if (!st.end.open && st.end.left && !detail::may_leave_again(st.ev.f, *st.end.left)) {
        ++count.withheld;
        return ends(EndWord::kWayDownLeft);
    }
    // From here on the answer is an ordinary one, and its work is counted with it.
    detail::resolve_qp_inexact(qs, bounds, detail::QpInexactSite::kMain, st.out.counters);
    ++count.trials;
    mj.qs = std::move(qs);
    mj.fall_since_left = a.fall_since_left;
    mj.row.kernel_step = true;
    mj.converged = false;
    engine_->invalidate_hot_state();
    if (!st.end.open) {
        st.end.kept = std::move(st.end.here);
        st.end.open = true;
        st.end.at_floor = false;
        st.end.since = {};
    }
    st.end.here.reset();
    st.delta = radius;
    mj.row.tr_radius = radius;
    if (st.full_step_funnel != nullptr) {
        // That mode takes every step unseen. It ends here as the watchdog ends it.
        st.strategy->resume_from_restoration(
            std::min(mj.row.violation_l1, st.full_step_funnel->width()));
        st.full_step_funnel = nullptr;
    }
    return EndWord::kGoesOn;
}

SqpSolverImpl::WalkStep SqpSolverImpl::compare_walk_step(SolveState &st, MajorState &mj,
                                                         const AssemblyEvalSeam &seam) {
    // A step without motion that the radius does not hold is the zero step of the rule below, with
    // its multipliers.
    if (!mj.row.region_limited &&
        mj.row.step_norm <= qp_no_motion_tol(opts_.qp.feasibility_tol, mj.row.step_norm)) {
        return WalkStep::kTake;
    }
    detail::MainKernelCounts &count = kernel_counts_;
    const detail::StepAgainstZero rule = detail::step_against_zero(st.qp, mj.qs);
    if (rule == detail::StepAgainstZero::kZeroOutsideBox) {
        ++count.walk_step_zero_outside_box;
        return WalkStep::kTake;
    }
    if (rule == detail::StepAgainstZero::kZeroMissesRow) {
        ++(detail::row_miss_at_zero(st.qp) <= opts_.qp.feasibility_tol
               ? count.walk_step_zero_misses_within_tol
               : count.walk_step_zero_misses_rows);
        return WalkStep::kTake;
    }
    ++count.walk_step_read;
    if (rule == detail::StepAgainstZero::kNotAbove) {
        return WalkStep::kTake;
    }
    // Full-step mode takes every finite step, and its path is not changed here: it is asked first.
    if (st.full_step_funnel != nullptr) {
        ++count.walk_step_marked;
        return WalkStep::kTake;
    }
    // Before a refused step costs radius: x itself can be the answer.
    if (test_answer(st, seam, mj.qs) == detail::TestReading::kPasses) {
        ++count.walk_step_converged;
        return WalkStep::kZeroStep;
    }
    // The rule can cost radius and never ends a solve: at the smallest radius the step is taken.
    if (radius_below_step(st.delta, mj.row.step_norm) < opts_.trust_region_min) {
        ++count.walk_step_marked;
        return WalkStep::kTake;
    }
    ++count.walk_step_refused;
    return WalkStep::kReject;
}
#endif // HVEN_HAS_QP_KERNEL

// SqpOptions::caller_step_limit, folded into the subproblem's variable box (a step p, so the box
// is centred on 0): |p_j| <= r * (1 + |x_j|) in caller units, i.e. divided by the column factor
// d_j in the engine's, for the first `block` variables (all when negative). Where the limit and
// the declared box do not intersect, both of that variable's bounds are left as declared.
// `sides` records which bounds the limit set (bit 1 lower, bit 2 upper).
static void apply_caller_step_limit(QpProblem &qp, const Vec &x, const Vec *d, double r,
                                    Index block, std::vector<std::uint8_t> &sides) {
    const Index n = qp.n();
    const Index nb = block < 0 ? n : std::min(block, n);
    sides.assign(static_cast<std::size_t>(n), 0);
    for (Index j = 0; j < nb; ++j) {
        const double dj = d != nullptr ? (*d)(j) : 1.0;
        const double lim = r * (1.0 + std::abs(x(j) * dj)) / dj;
        const double lo = std::max(qp.lower(j), -lim);
        const double hi = std::min(qp.upper(j), lim);
        if (lo <= hi) {
            const auto sj = static_cast<std::size_t>(j);
            sides[sj] = static_cast<std::uint8_t>((-lim > qp.lower(j) ? 1 : 0) |
                                                  (lim < qp.upper(j) ? 2 : 0));
            qp.lower(j) = lo;
            qp.upper(j) = hi;
        }
    }
}

// A side the caller step limit set is not a bound of the problem: a variable pinned there is
// exported as the trust region's pins are -- kFree, z == 0, tr_active set -- so the warm seed,
// the activity census and the next major never read it as bound activity, and `tr_binding`
// tells the strategy the step was region-limited.
//
// Returns whether any pin was released (I19-1: the row's report-only `cap_binding`); the fold into
// `tr_active` is unchanged and still what every decision reads.
static bool release_step_limit_pins(QpSolution &qs, const std::vector<std::uint8_t> &sides) {
    const std::size_t n = sides.size();
    if (n == 0 || qs.bound_state.size() != n || static_cast<std::size_t>(qs.z.size()) != n) {
        return false;
    }
    if (qs.tr_active.size() != n) {
        qs.tr_active.assign(n, false);
    }
    bool released = false;
    for (std::size_t j = 0; j < n; ++j) {
        const BoundState b = qs.bound_state[j];
        if ((b == BoundState::kAtLower && (sides[j] & 1) != 0) ||
            (b == BoundState::kAtUpper && (sides[j] & 2) != 0)) {
            qs.bound_state[j] = BoundState::kFree;
            qs.z(static_cast<Index>(j)) = 0.0;
            qs.tr_active[j] = true;
            released = true;
        }
    }
    return released;
}

// The merged region flag release_step_limit_pins leaves on `qs` (any tr_active after the fold),
// read without changing `qs`: `row.region_limited` before the fold has run.
static bool region_limited_after_pins(const QpSolution &qs,
                                      const std::vector<std::uint8_t> &sides) {
    const bool any_tr =
        std::any_of(qs.tr_active.begin(), qs.tr_active.end(), [](bool b) { return b; });
    const std::size_t n = sides.size();
    if (n == 0 || qs.bound_state.size() != n || static_cast<std::size_t>(qs.z.size()) != n) {
        return any_tr;
    }
    if (qs.tr_active.size() == n && any_tr) {
        return true;
    }
    for (std::size_t j = 0; j < n; ++j) {
        const BoundState b = qs.bound_state[j];
        if ((b == BoundState::kAtLower && (sides[j] & 1) != 0) ||
            (b == BoundState::kAtUpper && (sides[j] & 2) != 0)) {
            return true;
        }
    }
    return false;
}

// THE PROJECTED ZERO STEP (v0.2.2). True when the step of `qs` is NOT a zero step by the driver's
// test (KLV's ||d|| = 0 short-circuit in run_major: not region-limited, inf-norm within
// qp_no_motion_tol) and its projection onto the box around x IS one. Such a step's outward
// components sit at coordinates already on their bounds; what is left of it is not a stationary
// point of the subproblem with exact bounds, so it must not take the unjudged zero-step commit.
static bool projection_zeroes_step(const Vec &x, const Vec &lo, const Vec &up, const QpSolution &qs,
                                   bool region_limited, double qp_feasibility_tol) {
    if (region_limited || qs.x.size() != x.size() || !qs.x.allFinite()) {
        return false;
    }
    const double raw = qs.x.size() > 0 ? qs.x.lpNorm<Eigen::Infinity>() : 0.0;
    if (raw <= qp_no_motion_tol(qp_feasibility_tol, raw)) {
        return false;
    }
    Vec p = qs.x;
    Vec x_trial;
    if (!detail::project_step_onto_box(x, lo, up, p, x_trial).step_changed) {
        return false;
    }
    const double projected = p.lpNorm<Eigen::Infinity>();
    return projected <= qp_no_motion_tol(qp_feasibility_tol, projected);
}

// The caller step limit on this driver's subproblem: the primary driver's whole x in its own
// column units; a restoration sub-driver's x-block in the parent's.
void SqpSolverImpl::limit_subproblem_step(SolveState &st) const {
    if (opts_.caller_step_limit <= 0.0) {
        st.step_limit_sides.clear();
        return;
    }
    if (is_restoration_sub_driver_) {
        apply_caller_step_limit(st.qp, st.x, step_limit_factors_, opts_.caller_step_limit,
                                std::max<Index>(step_limit_block_, 0), st.step_limit_sides);
    } else {
        apply_caller_step_limit(st.qp, st.x, column_units_, opts_.caller_step_limit, -1,
                                st.step_limit_sides);
    }
}

QpProblem SqpSolverImpl::build_qn_subproblem(SolveState &st, const SqpKkt &kkt,
                                             AssemblyEvalSeam &seam) {
    if (!st.qn) {
        const Index ns = qn_struct_vars_ >= 0 ? std::min(qn_struct_vars_, st.n) : st.n;
        // sigma_0 in the space the solve runs in (design section 3): the gradient scale over
        // the first radius, never below 1. A +inf radius gives 1.
        const double g_inf = kkt.grad_lag.head(ns).lpNorm<Eigen::Infinity>();
        const double sigma0 = std::isfinite(st.delta) && st.delta > 0.0 && std::isfinite(g_inf)
                                  ? std::max(1.0, g_inf / st.delta)
                                  : 1.0;
        detail::LbfgsDampedOptions qo;
        qo.memory = static_cast<int>(opts_.lbfgs_memory);
        qo.zero_step_scale = kZeroStepScale;
        // THE MODEL. The variables B acts on: every structural one, or under
        // lbfgs_nonlinear_only those the laid Hessian pattern touches (the rest carry zero
        // curvature, as in every Lagrangian Hessian). The carrier: a full-memory damped BFGS
        // with self-scaling when that dimension is at most max_lbfgs_full_memory_dimension, else
        // the L-BFGS window through the mixed lift.
        std::vector<Eigen::Index> vars;
        if (opts_.advanced.lbfgs_nonlinear_only) {
            const std::vector<char> nl = seam.nonlinear_variables();
            for (Index i = 0; i < ns; ++i) {
                if (nl[static_cast<std::size_t>(i)] != 0) {
                    vars.push_back(i);
                }
            }
            if (static_cast<Index>(vars.size()) == ns) {
                vars.clear(); // every variable is nonlinear: no restriction
            }
        }
        const Index d = vars.empty() ? ns : static_cast<Index>(vars.size());
        std::unique_ptr<detail::QnModel> inner;
        if (d <= opts_.advanced.max_lbfgs_full_memory_dimension) {
            qo.self_scaling = true;
            inner = std::make_unique<detail::DenseDampedBfgs>(static_cast<int>(d), sigma0, qo);
        } else {
            inner = std::make_unique<detail::LbfgsDamped>(static_cast<int>(d), sigma0, qo);
        }
        if (vars.empty()) {
            st.qn = std::move(inner);
        } else {
            st.qn = std::make_unique<detail::MaskedQnModel>(static_cast<int>(ns), std::move(vars),
                                                            std::move(inner));
        }
        st.qn_bridge.emplace(*st.qn, ns);
    }
    return seam.build_subproblem_without_hessian(st.ev, st.x, 1.0, st.qn_bridge->n_struct(),
                                                 st.qn->sigma());
}

void SqpSolverImpl::qn_offer_committed_pair(SolveState &st, const Vec &x_old,
                                            const NlpEval &ev_old) {
    if (!st.qn) {
        return;
    }
    const Index ns = st.qn_bridge->n_struct();
    const Vec s = st.x - x_old;
    const Vec y = lagrangian_gradient(st.ev, st.lambda_e, st.lambda_i) -
                  lagrangian_gradient(ev_old, st.lambda_e, st.lambda_i);
    qn_offer_pair(*st.qn, *st.qn_bridge, st.qn_skip_streak, s, y,
                  x_old.head(ns).lpNorm<Eigen::Infinity>(), st.out.counters);
}

// ---------------------------------------------------------------------------
// THE RESTORATION PHASE, lifted out of `solve_impl_body` as a
// member function rather than the `[&]` closure it was. See this header's
// RESTORATION PHASE note for every design choice below; only the mechanics are
// here. Called from the FOUR request sites in `run_major` -- three SOURCES: the
// funnel's kRestore verdict, the elastic tier's exhaustion, and the radius
// floor, reached from a judged rejection and from a routed failure alike.
//
// THE OUTCOME IS A TAG AND CARRIES NO PAYLOAD (ownership doc section 5
// constraint 5). `kResumed` means the main loop is to RESUME, and every piece
// of solve state it touches (x, ev, the multipliers, the radius, the counts and
// the seed) has already been updated -- the caller's only job is to continue.
// `kRefused` is the two pre-run gates, which ran no sub-solve; `kExited` is
// every post-run terminal path, including the numerical-error one that adopts
// no point. On both of those it has written `st.resto.{status,kkt,f}` and,
// where the phase actually ran, x/lambda_e/lambda_i, for the caller's own
// `finish`. Certification, the caller-scale multiplier flag and
// `st.resto.moved_x` are carried EXPLICITLY on the bundle and are never
// inferred from the tag.
//
// THE REQUESTING ROW IS PUSHED BY THE CALLER, AFTER THIS RETURNS, at all four
// call sites: `row.restoration_seed_used` is set INSIDE and must be in the row
// that is emitted.
// ---------------------------------------------------------------------------

namespace {

// THE EXCURSION RECORD. Counters only: it is read by
// nothing in the engine and changes no trajectory.
//
// ONE CALL PER MEASURED ENTRY, at each of the two arms that measured the
// restored point on the caller's own model. The four absolutes are OVERWRITTEN
// and the count is incremented, on `ipqp_rho_demanded_last`'s precedent -- see
// SqpCounters for why the record is absolutes rather than ratios, which arm
// each field describes, and why the refusals and the non-finite exit write
// nothing here.
//
// THE SUB-SOLVE'S OWN STATUS RIDES WITH THEM. It is taken from the
// sub-driver's result at the SAME point the absolutes are -- before the parent
// decides how its own exit is spelled -- so the record describes what the
// phase DID rather than what the caller was told about it. See the field for
// why: the parent spells two different sub-solve outcomes `kInfeasible`
// identically, and M2b had to infer which arm each of its rows took.
//
// IT ARRIVES AS A `SolveStatus` AND IS STORED AS A `RestorationSubStatus`:
// the counter's enum is the sub-solve's vocabulary plus the `kNotRun`
// that is its default, and `to_restoration_sub_status` is the total map
// between them. The conversion is HERE, at the one write site, so that the
// counter cannot be set from anywhere that has not measured an entry -- the
// only way to spell a value other than `kNotRun` onto this field is to have a
// sub-solve's status in hand.
void record_restoration_excursion(SqpCounters &c, double h_in, double h_out, double f_in,
                                  double f_out, SolveStatus sub_status, double feas_out) {
    ++c.restoration_entries;
    c.diagnostics.restoration_feas_out = feas_out;
    c.diagnostics.restoration_h_in = h_in;
    c.diagnostics.restoration_h_out = h_out;
    c.diagnostics.restoration_f_in = f_in;
    c.diagnostics.restoration_f_out = f_out;
    c.diagnostics.restoration_sub_status = to_restoration_sub_status(sub_status);
}

// RUNS `f` WHEN THE SCOPE IS LEFT BY AN EXCEPTION, and only then (the count of in-flight exceptions
// at construction is compared at destruction, as the solve's InterruptedSolveRecorder does). `f`
// must not let an exception out: one that tries is swallowed, so the exception in flight
// propagates unchanged. Unarmed, it does nothing.
template <class F> class OnUnwind {
  public:
    OnUnwind(F f, bool armed)
        : f_(std::move(f)), armed_(armed), uncaught_(std::uncaught_exceptions()) {}
    OnUnwind(const OnUnwind &) = delete;
    OnUnwind &operator=(const OnUnwind &) = delete;
    ~OnUnwind() {
        if (armed_ && std::uncaught_exceptions() > uncaught_) {
            try {
                f_();
            } catch (...) {
            }
        }
    }

  private:
    F f_;
    bool armed_;
    int uncaught_;
};

} // namespace

SqpSolverImpl::RestorationOutcome
SqpSolverImpl::enter_restoration(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                 NlpModelAssembly &bridge, Index iter, RestorationCandidate cand,
                                 bool all_rows) {
    // Reset every call: a solve may enter restoration more than
    // once (a resumed restoration followed by a second request),
    // and this flag must describe only THIS call's outcome. See
    // its declaration above for what it is for.
    st.resto.moved_x = false;
    st.resto.duals_cleared = false;
    st.resto.stopped_in_recovery = false;
    if (mj.passed_before_asking) { // the solve ends at x, which has nothing to restore
        return RestorationOutcome::kRefused;
    }

    // Majors already spent, on both phases, at this point.
    const Index spent = iter + 1 + st.out.counters.restoration_iters;

    // THE ENTRY RULE (SqpOptions::max_restoration_entries). A first
    // request is serviced. A later one is serviced only below the cap AND only when
    // the main loop has accepted a step since the previous resume: a request from
    // the very point the last phase handed back, with nothing done there, would
    // restore a point the phase has just restored, so it is refused as the
    // once-per-solve rule refused every second request.
    const bool entry_admissible = detail::restoration_entry_admissible(
        st.resto.entries, opts_.advanced.max_restoration_entries, st.out.counters.steps_accepted,
        st.resto.accepted_at_resume);
    // THE ALL-ROWS ATTEMPT IS THE SAME ENTRY, NOT A SECOND ONE: it was
    // already admitted, counted and announced by the retained-rows attempt that called for it.
    const bool continuation = all_rows;
    if (!continuation && (!allow_restoration_ || !entry_admissible)) {
        emit_message([&] {
            MessageTraceEvent m = make_sqp_message(MessageKind::kRestorationRefused, iter);
            m.s = !allow_restoration_ ? "nested" : "entry_rule";
            return m;
        });
        // The nested case (a restoration solve raising its own
        // request) and the entry cap take the SAME exit,
        // for the same reason: there is a restoration request and
        // no admissible way to service it. counters.
        // restoration_iters tells the two apart (0 for the nested
        // case, nonzero for the cap).
        //
        // SPELLED kNumericalError, NEVER kInfeasible:
        // nothing was measured about the model, and the point may well be
        // feasible (DALLASM at h = 3.6e-13, SAWPATH at h = 0).
        // kInfeasible is the certified arm's alone. kStalled is not used:
        // the SQP engine reports it on no exit (solver_status.h).
        st.resto.status = SolveStatus::kNumericalError;
        st.resto.reason = StopReason::kRestorationRefused;
        st.resto.detail.clear();
        st.resto.kkt = mj.kkt;
        st.resto.f = st.ev.f;
        return RestorationOutcome::kRefused;
    }
    if (spent >= st.eff_max_iter) {
        emit_message([&] {
            MessageTraceEvent m = make_sqp_message(MessageKind::kRestorationRefused, iter);
            m.s = "budget";
            return m;
        });
        // No budget left to restore with. This is a BUDGET
        // outcome, not an infeasibility one, and is reported as
        // such rather than borrowing the verdict the phase never
        // got to render.
        st.resto.status = SolveStatus::kIterationLimit;
        st.resto.reason = StopReason::kNone;
        st.resto.detail.clear();
        st.resto.kkt = mj.kkt;
        st.resto.f = st.ev.f;
        return RestorationOutcome::kRefused;
    }
    st.resto.used = true;
    if (!continuation) {
        ++st.resto.entries;
        // A phase entry restarts the guard's stasis window (the phase moves x and the prices).
        // Once per ADMITTED entry, here beside the count: a refused request creates no entry and
        // moves nothing, and the all-rows retry is the same entry and has not
        // moved x. (A refusal ends the solve, so the window is never read after one; the reset
        // sits here because this is where the entry is created, not because a test could see it.)
        st.guard_window.reset();
        emit_message([&] {
            MessageTraceEvent m = make_sqp_message(MessageKind::kRestorationEntered, iter);
            m.a = constraint_violation_l1(st.ev);
            return m;
        });
        st.resto.entry_open = true;
    }
    const auto note_exit = [&](const char *exit_s, std::optional<double> violation) {
        st.resto.entry_open = false;
        emit_message([&] {
            MessageTraceEvent m = make_sqp_message(MessageKind::kRestorationExited, iter);
            m.s = exit_s;
            m.a = violation;
            m.b = opts_.common.feasibility_tol;
            m.severity = std::string_view(exit_s) == "resumed" ? MessageSeverity::kNotice
                                                               : MessageSeverity::kWarning;
            return m;
        });
    };

    // THE ENTRY'S OWNER ON AN EXCEPTION (resto-followup). An exception out of the phase -- a
    // callback's at a depth-1 event, a model's, an allocation's -- bypasses every `note_exit`
    // below, and would leave the trace with a `restoration_entered` that has no
    // `restoration_exited`. This frame owns the entry (the all-rows continuation is the same
    // entry, a deeper call, and does not arm its own): on an exception it closes the entry with
    // the declared exit value `interrupted`, `a` absent -- no restored point was measured, as on
    // the non-finite exit -- and the in-flight exception propagates unchanged. The excursion
    // counter is NOT moved: `restoration_entries` counts MEASURED excursions, and this one has no
    // outcome to record (docs/counters.md). The sub-solve's work is folded where it is caught
    // (`run_phase`).
    const OnUnwind close_entry_on_exception{[&] {
                                                if (st.resto.entry_open) {
                                                    note_exit("interrupted", std::nullopt);
                                                }
                                            },
                                            !continuation};

    // THE RESTORATION-ENTRY STASH: the point restoration was entered
    // from -- x, the multipliers and `at_start` -- copied only when something can
    // cut the phase short (a token that can fire, or a forwarder installing a
    // callback's stop into the sub-solve). Everything below this
    // function moves before it returns (`st.x`, the multipliers, and on a resume
    // `st.ev`), and a stop that landed inside the phase returns THIS point, whatever
    // the phase went on to do. Pure observation: an armed solve that never stops
    // never reads it.
    struct EntryStash {
        bool valid = false;
        Vec x, lambda_e, lambda_i;
        bool at_start = false;
    } entry_stash;
    if (st.stop_token.stop_possible() ||
        (iteration_callback_ && iteration_scope_ == CallbackScope::kIncludeRestoration)) {
        entry_stash.x = st.x;
        entry_stash.lambda_e = st.lambda_e;
        entry_stash.lambda_i = st.lambda_i;
        entry_stash.at_start = st.at_start;
        entry_stash.valid = true;
    }

    // THE ONE MODEL IDENTITY READ ON THIS PATH, and it is not an
    // evaluation. RestorationModel is a Level 1 WRAPPER in the
    // variables (x, sp, sm, si) built AROUND the problem being solved
    // -- a different NlpModel, with no aggregate form of its own -- so
    // it is constructed from the model behind the bridge, taken from
    // the caller's own handle rather than back out of the seam -- the
    // seam binds the claim-stream interface, which carries no model.
    // The nested sub-solve below then goes through the model-taking
    // solve() overload, which builds the wrapper its OWN bridge and
    // seam for the duration of that call, exactly as this solve's entry
    // point did. `feasibility` outlives that call: it is this scope's
    // local and the sub-solve returns before the scope ends.
    // THE SCALING LAYER'S UNIT BOUNDARY, and it is a real one rather than a
    // precaution. RestorationModel wraps the RAW model behind the
    // bridge while reading THIS bundle for its slack sigmas and its
    // start point -- so on a scaled solve the bundle must be mapped
    // back to the model's own units first, or the wrapper would size
    // its slacks in one space and evaluate its constraints in another.
    // A no-op, and a copy elided, when the solve is unscaled.
    NlpEval resto_ev = st.ev;
    seam.to_caller_scale(resto_ev);
    // THE EXCURSION RECORD'S ENTRY HALF, taken HERE --
    // before the seed guard below can replace `resto_ev`, and off `st.ev`
    // rather than off the mapped copy.
    //
    // OFF `st.ev`, i.e. in the ENGINE's units, because the record's other half
    // is `h_r`/`ev_r.f` at the restored point, which are engine-unit too, and a
    // record whose two halves were in different spaces would report an
    // excursion that is partly a scale factor. The two coincide unless
    // `row_scaling` is on, and SqpCounters says which units the record is in.
    //
    // AT THE REQUESTING ITERATE, not at the seed the phase may start from: the
    // excursion this record measures is the one the CALLER's iterate made. It
    // costs one O(me + mi) pass and no model query.
    const double excursion_h_in = constraint_violation_l1(st.ev);
    const double excursion_f_in = st.ev.f;
    // THE START, ADOPTED ONLY ON MEASURED EVIDENCE: the phase starts
    // at an offered candidate iff h THERE is below h at the entry, both read
    // off the CALLER-scale bundles the wrapper is built from (header note).
    const Vec *x_start = &st.x;
    if (cand.continue_from != nullptr) {
        x_start = cand.x;
        resto_ev = *cand.continue_from;
        seam.to_caller_scale(resto_ev);
    } else if (cand.x != nullptr && cand.x->size() == st.x.size() && cand.x->allFinite()) {
        const double h_entry = constraint_violation_l1(resto_ev);
        NlpEval ev_cand;
        bool take = false;
        if (cand.values_ev == nullptr) {
            // UNMEASURED (the elastic route): the evaluation that
            // supplies h is the one the wrapper needs anyway, so the
            // guard costs one full eval whether or not it passes.
            ev_cand = trial_full(seam, *cand.x, st.lambda_e, st.lambda_i, st.out.evaluation_errors,
                                 "at a restoration start candidate");
            ++st.out.counters.evals_full;
            seam.to_caller_scale(ev_cand);
            take = ev_cand.all_finite && jacobian_values_finite(ev_cand) &&
                   constraint_violation_l1(ev_cand) < h_entry;
        } else if (cand.values_ev->all_finite) {
            // MEASURED (a rejected trial): the guard reads a MAPPED COPY of
            // the trial's own values bundle -- no model query, so a refusal
            // HERE costs nothing at all.
            // THE FINITENESS SCREENS ARE TAKEN AT ENGINE SCALE HERE and after the map on
            // the arm above: `to_caller_scale` multiplies by POSITIVE FINITE factors, and
            // finiteness is invariant under those, so the two arms screen one predicate.
            NlpEval probe = *cand.values_ev;
            seam.to_caller_scale(probe);
            // AND THE MAP CANNOT MANUFACTURE A TAKE: the row factors are positive, so an
            // overflow there can only RAISE this probe's h, which the comparison refuses.
            if (constraint_violation_l1(probe) < h_entry) {
                // The values-only query already charged is UPGRADED in
                // place -- one query RECLASSIFIED, never a second one
                // charged (solver_counters.h's EVAL ECONOMICS exception).
                // A failure here leaves the bundle non-finite, which the screen
                // below refuses: counted here, for no rollback follows it -- once
                // per rejected trial, so not where the read for the quasi-Newton
                // pair has just failed at the same trial and was counted.
                std::string cand_failure;
                refresh_derivatives_at(seam, *cand.values_ev, *cand.x, cand_failure);
                if (!mj.trial_derivatives_counted) {
                    note_derivative_failure(st.out.evaluation_errors, *cand.values_ev, cand_failure,
                                            "at a restoration start candidate");
                }
                ++st.out.counters.evals_full;
                --st.out.counters.diagnostics.evals_values;
                // Charged even if the finiteness screen below then refuses:
                // the query really did fetch the derivatives.
                if (cand.values_ev->all_finite && jacobian_values_finite(*cand.values_ev)) {
                    ev_cand = std::move(*cand.values_ev);
                    seam.to_caller_scale(ev_cand);
                    take = true;
                }
            }
        }
        if (take) {
            x_start = cand.x;
            resto_ev = std::move(ev_cand);
            // THE FLAG IS WRITTEN ON THE ROW, NOT ON `history.back()`:
            // every request site now pushes AFTER
            // this call, so the row carries its final value.
            //
            // Writing it to the ALREADY-PUSHED row left the emitted
            // `sqp.major` line stale by one field.
            mj.row.restoration_seed_used = true;
        }
    }
    // THE WRAPPER, AND THE PROXIMITY TERM'S CENTRE. The term is
    // built at `sqp.restoration_proximity` -- 0 at the shipped default, where
    // this is the three-argument wrapper that has always shipped -- and it is
    // centred on `st.x`, THE REQUESTING ITERATE, which is not always
    // `*x_start`: the seed guard above may have pointed the wrapper's
    // construction point at an offered candidate. The excursion the term prices
    // is the CALLER's iterate's, the same one the excursion record's entry half was taken at a
    // few statements above, so those two read one point. The certificate's
    // residual is NOT a third reading of it: that is evaluated at the RESTORED
    // point, and `st.x` enters it only through this displacement. See
    // restoration.h's class note for what the centre costs when the guard does
    // fire.
    // UNDER A REDUCED EQUALITY BASIS the phase restores the retained rows only, so its pinned
    // end-game cannot re-create the dependence the split removed.
    const NlpModel &phase_model = bridge.model();
    std::optional<detail::EqualityRowSubsetModel> resto_rows;
    if (st.eqb.basis.reduces() && !all_rows) {
        resto_rows.emplace(phase_model, st.eqb.basis.retained());
        resto_ev.ce = resto_rows->restrict(resto_ev.ce);
        resto_ev.Je = resto_rows->restrict(resto_ev.Je);
    }
    const NlpModel &resto_base =
        resto_rows ? static_cast<const NlpModel &>(*resto_rows) : phase_model;
    // THE PHASE'S CURVATURE (SqpOptions::restoration_curvature): the phase's
    // first sub-solve always runs on the solve's own curvature; the regularized wrapper
    // is built only for the restart below (whole-phase kRegularized was removed in 0.2.0).
    // kModelThenRegularized: the phase runs on the solve's own curvature and,
    // at its first failed subproblem, is restarted from that point on the
    // regularized model (below). Under kLbfgsDamped the phase's QN model is convex by
    // construction, so the mode is kModel there.
    const bool regularize_on_failure =
        opts_.advanced.restoration_curvature == SqpRestorationCurvature::kModelThenRegularized &&
        opts_.hessian_mode == SqpHessianMode::kExact;
    // The wrapper reads the model's box under the bridge's threshold: its
    // centre and start clamps see what the engine sees.
    const RestorationModel feasibility(resto_base, *x_start, resto_ev, st.x,
                                       experimental_.restoration_proximity, false,
                                       bridge.infinite_bound());
    SqpOptions ropts = opts_;
    // THE PHASE READS ITS WRAPPER'S BOX UNDER THIS SOLVE'S BRIDGE THRESHOLD:
    // the wrapper repeats `bridge.model()`'s box, which the bridge read under its own
    // threshold -- the solve's common.infinite_bound, or +inf on a column-scaled
    // solve, whose model is already read -- so the sub-solve's bridge reads it the
    // same way.
    ropts.common.infinite_bound = bridge.infinite_bound();
    // AND THE SUB-SOLVE RUNS UNSCALED, alongside the return_best and
    // qp_mode forcings just below and for the same kind of reason: the
    // restoration problem is a DIFFERENT problem (a feasibility one, in
    // augmented variables), the factors computed for this solve do not
    // describe it, and re-deriving factors for it would put a second,
    // independently-scaled space inside one solve for no measured gain.
    ropts.row_scaling = false;
    // NOR DOES IT RE-SCALE ITS COLUMNS: on a column-scaled solve the
    // bridge it builds its feasibility model around is ALREADY the column-scaled
    // model, so its variables are the engine's; a second rule would scale them twice.
    ropts.column_scaling = SqpColumnScaling::kOff;
    // The caller's strategy factory is NOT carried; the radius is.
    // See the header note's WHAT IS CARRIED IN.
    ropts.advanced.make_strategy = {};
    // RETURN-BEST NEVER PROPAGATES TO THE RESTORATION SUB-SOLVE, even when the caller's own
    // solve has it on: the best point is the parent's, and the sub-solve exhausting its OWN
    // slice of the shared budget is deliberately still reported as kIterationLimit just below
    // (the "no budget left to restore with" exit, when spent >= opts_.max_iter, is the same
    // answer). Forcing this off keeps the sub-solve from returning its best iterate.
    //
    // THE PHASE REVERSES THIS: the phase hands back its best-h point on every non-optimal
    // exit (the shared order reads the wrapper's objective, the penalty h, the wrapper's own
    // feasibility being satisfied throughout), so the resume gates below read the best point
    // instead of wherever the phase stopped. The parent's best is still its own.
    ropts.common.return_best = ReturnBest::kOnAnyNonOptimal;
    ropts.advanced.equality_basis = false;
    // THE RESTORATION SUB-SOLVE RUNS THE WALK, WHATEVER THE CALLER'S
    // MODE IS, or the active-set kernel in the walk's place (use_active_set_kernel). Without this
    // line the copy above would carry `qp_mode`
    // in with everything else, so a kSsn caller would silently run
    // the semismooth kernel through the whole restoration phase --
    // flatly contradicting this header's own WHAT IS NOT ROUTED
    // THROUGH SSN note, which says the restoration sub-solve stays on
    // the walk UNCONDITIONALLY, and doing it on a wrapper model
    // (original plus slack variables, a subgradient-selector
    // objective) that no fixture in this repository has ever run that
    // kernel against. The note is the design; this is the
    // enforcement.
    //
    // MEASURED, not merely asserted: `rs.counters.ssn` is folded
    // below, so deleting this line MOVES a pinned number
    // (tests/sqp/test_sqp_solver.cpp's
    // RestorationStaysOnTheWalkUnderKSsn -- 131 SSN iterations and
    // 234 factorizations with the reset, 140 and 247 without it;
    // post-escaped-factorization-accumulation figures, matching the
    // test's pins).
    ropts.qp_mode = QpMode::kWalk;
    // AND THE ELASTIC RUNG'S ENGINE WITH IT. The line above keeps the
    // SUBPROBLEM kernel off the sub-solve; this one keeps the RUNG's off it, by the same
    // argument and on the same wrapper model. `ropts = opts_` above copies the whole options
    // value, and the sub-driver's own walk route reaches the elastic ladder through its
    // kInfeasible consumer -- so without this line a parent at kTier would put the
    // interior-point kernel on restoration's elastic rungs, which is exactly the "simple
    // machinery only, unconditionally" rule the note above enforces for the kernel.
    //
    // NO PINNED NUMBER MOVES: at the shipped default both sides are kWalk, so this line is
    // inert there. `SqpSolverSsnMode.RestorationStaysOnTheWalkUnderKSsn` pins the line ABOVE
    // and is untouched by this one.
    ropts.advanced.elastic_rung_engine = SqpElasticRungEngine::kWalk;
    // `ipqp_reseed_after_disproval` needs no such line: `ropts.qp_mode = kWalk`
    // above already makes its one site -- route 5b of the kIpqp arm -- unreachable here.
    // THE RADIUS IS CARRIED, BUT NOT BELOW THE RESTART VALUE.
    // Carrying it is the right default -- it is what the driver
    // currently trusts the model over. But when the request came
    // FROM the floor, the radius that arrives here is by
    // definition collapsed, and it is collapsed as evidence about
    // the OPTIMALITY model, which is not the model about to be
    // solved. Starting the feasibility problem there costs one
    // doubling per order of magnitude before it can move at all:
    // MEASURED on this file's own circle/line fixture in
    // refactorize mode, restoration entered at Delta = 1.16e-10
    // spent 35 majors where the same phase entered at Delta = 1
    // spends 4. The floor is the same one the resumed loop
    // restarts at, so the two rules agree.
    ropts.trust_region_initial = std::isfinite(st.delta)
                                     ? std::max(st.delta, restoration_restart_radius())
                                     : opts_.trust_region_max;
    ropts.trust_region_max = std::max(opts_.trust_region_max, ropts.trust_region_initial);
    const double phase_radius = ropts.trust_region_initial;
    ropts.trust_region_initial = std::min(phase_radius, cand.radius_limit);
    // FROM THE EFFECTIVE CAP: a caller's
    // max_iterations bounds the whole solve, restoration included, so the
    // sub-driver gets what is left of the CALLER's ceiling and not what is left
    // of this engine's own option.
    ropts.common.max_iterations = static_cast<int>(st.eff_max_iter - spent);
    // THE REGULARIZED CURVATURE IS SUPPLIED THROUGH eval_hess, so a restarted sub-solve
    // reads it on the exact-Hessian path, which is this solve's own: the restart is reached
    // only under kExact (`regularize_on_failure`).
    // ONE SUB-SOLVE OF THE PHASE, on `wrapper`, with `max_iter` majors of the budget. A
    // phase is one call, or two under kModelThenRegularized when the first one stops at a
    // failed subproblem (`stop_on_qp_failure`).
    // WHY THE LAST SUB-SOLVE ENDED, in its own words, for the message of
    // a parent exit that a failed sub-solve decides.
    StopReason sub_reason = StopReason::kNone;
    std::string sub_detail;
    // Whether the last sub-solve ended with multipliers of an answer taken without its second
    // order.
    bool end_without_second_order = false;
    Index phase_run = 0;
    // THE PHASE'S STALL WINDOW (in place of a fixed budget): the
    // phase is cut only when its best parent h has not fallen by at least 10% over the last
    // `advanced.restoration_stall_factorizations` factorizations (on the active-set kernel its
    // minor iterations, restoration_work) and at least five passes,
    // counted within the current run (a regularized restart starts a fresh window; the running
    // best is kept across runs).
    // The caller's `common.max_factorizations` stays the hard cap.
    const Index phase_work_entry = detail::restoration_work(st.out.counters, kernel_alone(st));
    detail::RestorationStallWindow phase_stall(opts_.advanced.restoration_stall_factorizations);
    bool phase_stalled = false;
    // The radius the last sub-solve of the phase ended with.
    double phase_end_radius = 0.0;
    const auto fold_phase = [&](const SqpResult &phase, const RestorationModel &wrapper) {
        // EVERY WORK counter the sub-solve moved is folded in: the
        // work was spent (the SOC/elastic convention, ported). Its
        // majors are the ONE work quantity that gets its own field
        // rather than joining major_iters -- see SqpCounters.
        //
        // steps_accepted AND rejected_steps ARE DELIBERATELY NOT
        // FOLDED, and that is not an omission: they do not measure
        // work, they describe WHAT HAPPENED TO THE CALLER'S ITERATE
        // (how many times it moved, how many times the radius shrank
        // under it). The sub-solve's acceptances move a point in the
        // WRAPPER's variables, on a different objective; adding them
        // would make steps_accepted stop being "the number of times
        // x moved" -- which is exactly what SqpCounters promises and
        // what the major_iters identity there is written against.
        st.out.counters.restoration_iters += phase.counters.major_iters;
        st.out.counters.qp_minor_iters += phase.counters.qp_minor_iters;
        st.out.counters.factorizations += phase.counters.factorizations;
        st.row_work_base_minor += phase.counters.qp_minor_iters; // I19-1: not this row's work
        st.row_work_base_fact += phase.counters.factorizations;
        st.out.counters.diagnostics.eqp_refine_steps += phase.counters.diagnostics.eqp_refine_steps;
        st.out.counters.diagnostics.border_refine_steps +=
            phase.counters.diagnostics.border_refine_steps;
        st.out.counters.diagnostics.eqp_refine_iters += phase.counters.diagnostics.eqp_refine_iters;
        st.out.counters.diagnostics.eqp_residual_refusals +=
            phase.counters.diagnostics.eqp_residual_refusals;
        st.out.counters.diagnostics.eqp_row_drift_refusals +=
            phase.counters.diagnostics.eqp_row_drift_refusals;
        st.out.counters.diagnostics.converged_refinement_arms +=
            phase.counters.diagnostics.converged_refinement_arms;
        detail::fold_qp_inexact_counters(st.out.counters, phase.counters);
        detail::fold_qp_second_order_counters(st.out.counters, phase.counters);
        detail::accumulate_cycle_proof_counters(st.out.counters.diagnostics,
                                                phase.counters.diagnostics);
        {
            // The peak is a maximum, not a sum: the store's fold adds slots.
            const Index list_peak = std::max(
                detail::exp_slot(st.out.counters.diagnostics.experimental,
                                 detail::kExpSlotSqpUnjudgedQpListPeak),
                detail::ExperimentalCounterAccess::slot(phase.counters.diagnostics.experimental,
                                                        detail::kExpSlotSqpUnjudgedQpListPeak));
            const Index peak =
                std::max(detail::exp_slot(st.out.counters.diagnostics.experimental,
                                          detail::kExpSlotSqpBoxProjectionPeakChangeEps),
                         detail::ExperimentalCounterAccess::slot(
                             phase.counters.diagnostics.experimental,
                             detail::kExpSlotSqpBoxProjectionPeakChangeEps));
            st.out.counters.diagnostics.experimental += phase.counters.diagnostics.experimental;
            detail::exp_slot(st.out.counters.diagnostics.experimental,
                             detail::kExpSlotSqpBoxProjectionPeakChangeEps) = peak;
            detail::exp_slot(st.out.counters.diagnostics.experimental,
                             detail::kExpSlotSqpUnjudgedQpListPeak) = list_peak;
        }
        detail::accumulate_terminal_certificate_counters(
            st.out.counters.diagnostics.terminal_certificate,
            phase.counters.diagnostics.terminal_certificate);
        st.out.counters.diagnostics.optimal_row_gray_exits +=
            phase.counters.diagnostics.optimal_row_gray_exits;
        st.out.counters.diagnostics.sparse_scaled_retakes +=
            phase.counters.diagnostics.sparse_scaled_retakes;
        st.out.counters.diagnostics.sparse_matched_retakes +=
            phase.counters.diagnostics.sparse_matched_retakes;
        st.out.counters.diagnostics.sparse_retake_refusals +=
            phase.counters.diagnostics.sparse_retake_refusals;
        st.out.counters.diagnostics.eqp_polish_steps += phase.counters.diagnostics.eqp_polish_steps;
        st.out.counters.diagnostics.dense_platform_retakes +=
            phase.counters.diagnostics.dense_platform_retakes;
        st.out.counters.diagnostics.dense_flagged_factorizations +=
            phase.counters.diagnostics.dense_flagged_factorizations;
        st.out.counters.dense_factorizations += phase.counters.dense_factorizations;
        st.out.counters.diagnostics.dense_singular_refactors +=
            phase.counters.diagnostics.dense_singular_refactors;
        st.out.counters.diagnostics.dense_shifted_solve_refusals +=
            phase.counters.diagnostics.dense_shifted_solve_refusals;
        st.out.counters.diagnostics.dense_shifted_k0_fallbacks +=
            phase.counters.diagnostics.dense_shifted_k0_fallbacks;
        st.out.counters.diagnostics.dense_shifted_terminations +=
            phase.counters.diagnostics.dense_shifted_terminations;
        st.out.counters.dense_solve_residual_refusals +=
            phase.counters.dense_solve_residual_refusals;
        st.out.counters.diagnostics.terminal_polish_solves +=
            phase.counters.diagnostics.terminal_polish_solves;
        st.out.counters.diagnostics.terminal_polish_rejected +=
            phase.counters.diagnostics.terminal_polish_rejected;
        st.out.counters.diagnostics.terminal_polish_adopted +=
            phase.counters.diagnostics.terminal_polish_adopted;
        st.out.counters.diagnostics.verdict_refine_steps +=
            phase.counters.diagnostics.verdict_refine_steps;
        st.out.counters.diagnostics.suspect_escalations +=
            phase.counters.diagnostics.suspect_escalations;
        st.out.counters.diagnostics.inertia_suspect_verdicts +=
            phase.counters.diagnostics.inertia_suspect_verdicts;
        st.out.counters.diagnostics.inertia_wrong_verdicts +=
            phase.counters.diagnostics.inertia_wrong_verdicts;
        st.out.counters.symbolic_analyses += phase.counters.symbolic_analyses;
        // THE SUBPROBLEM-EXIT GROUP'S WORK HALF FOLDS, on the
        // qp_minor_iters argument: all three count QP SOLVES, and the sub-solve's
        // subproblems are QP solves this solve caused. Its ROUTING half --
        // qp_failures_routed and qp_failures_in_a_row_peak -- does NOT fold, on
        // rejected_steps' argument two paragraphs above: those two describe what
        // happened to the CALLER's iterate, and a radius shrunk under the
        // feasibility wrapper's own point is not that.
        st.out.counters.diagnostics.qp_maxiter_exits += phase.counters.diagnostics.qp_maxiter_exits;
        st.out.counters.diagnostics.qp_numerical_exits +=
            phase.counters.diagnostics.qp_numerical_exits;
        st.out.counters.diagnostics.qp_cap_retries += phase.counters.diagnostics.qp_cap_retries;
        st.out.counters.diagnostics.qp_retry_rung_shrink +=
            phase.counters.diagnostics.qp_retry_rung_shrink;
        st.out.counters.diagnostics.qp_retry_rung_cold +=
            phase.counters.diagnostics.qp_retry_rung_cold;
        st.out.counters.diagnostics.qp_retry_rung_algebra +=
            phase.counters.diagnostics.qp_retry_rung_algebra;
        st.out.counters.diagnostics.qp_retry_rung_regularization +=
            phase.counters.diagnostics.qp_retry_rung_regularization;
        st.out.counters.diagnostics.qp_retry_replays += phase.counters.diagnostics.qp_retry_replays;
        st.out.counters.diagnostics.qp_failure_box_projections +=
            phase.counters.diagnostics.qp_failure_box_projections;
        st.out.counters.diagnostics.trust_region_floor_exits +=
            phase.counters.diagnostics.trust_region_floor_exits;
        st.out.counters.diagnostics.soc_qp_iteration_limits +=
            phase.counters.diagnostics.soc_qp_iteration_limits;
        st.out.counters.diagnostics.qp_failure_steps_judged +=
            phase.counters.diagnostics.qp_failure_steps_judged;
        st.out.counters.diagnostics.qp_failure_steps_accepted +=
            phase.counters.diagnostics.qp_failure_steps_accepted;
        st.out.counters.diagnostics.nonfinite_subproblems +=
            phase.counters.diagnostics.nonfinite_subproblems;
        st.out.counters.diagnostics.nonfinite_box_projections +=
            phase.counters.diagnostics.nonfinite_box_projections;
        st.out.counters.nonfinite_step_rollbacks += phase.counters.nonfinite_step_rollbacks;
        st.out.counters.diagnostics.elastic_last_rung_fallbacks +=
            phase.counters.diagnostics.elastic_last_rung_fallbacks;
        // THE EXCURSION RECORD DOES NOT FOLD AND CANNOT: this sub-solve
        // runs with `allow_restoration_` false, so its own `restoration_entries` is
        // structurally 0 and its four absolutes are untouched defaults. Folding a
        // guaranteed zero would only suggest it might not be one -- the
        // full-step-mode counters' argument, a few lines below.
        st.out.counters.soc_steps += phase.counters.soc_steps;
        st.out.counters.diagnostics.soc_applied += phase.counters.diagnostics.soc_applied;
        st.out.counters.diagnostics.soc_qp_infeasible +=
            phase.counters.diagnostics.soc_qp_infeasible;
        st.out.counters.diagnostics.soc_rejected += phase.counters.diagnostics.soc_rejected;
        st.out.counters.elastic_activations += phase.counters.elastic_activations;
        st.out.counters.diagnostics.elastic_escalations +=
            phase.counters.diagnostics.elastic_escalations;
        // The fallback partition folds exactly as the two above do, so the identities stay
        // stated over a WHOLE solve. Today the five are identically zero here: restoration
        // runs at kWalk (`ropts.qp_mode`), which never reaches the certified fallback.
        st.out.counters.diagnostics.elastic_from_ipqp_escape +=
            phase.counters.diagnostics.elastic_from_ipqp_escape;
        st.out.counters.diagnostics.ipqp_suspicion_disproved +=
            phase.counters.diagnostics.ipqp_suspicion_disproved;
        st.out.counters.diagnostics.ipqp_fallback_rung_b +=
            phase.counters.diagnostics.ipqp_fallback_rung_b;
        st.out.counters.diagnostics.elastic_rho0_ceiling_hits +=
            phase.counters.diagnostics.elastic_rho0_ceiling_hits;
        st.out.counters.diagnostics.elastic_floor_retries +=
            phase.counters.diagnostics.elastic_floor_retries;
        // The VALUES-only counters ARE folded, exactly like every other
        // WORK counter above (qp_minor_iters, factorizations, ...):
        // the sub-solve's own solve_impl runs through the SAME three
        // call sites the values/full split exists for, so its
        // split is real work spent evaluating `feasibility`, not a
        // property of the WRAPPER's variables the way steps_accepted/
        // rejected_steps are (see the note just below for that
        // distinction).
        st.out.counters.evals_full += phase.counters.evals_full;
        st.out.counters.diagnostics.evals_values += phase.counters.diagnostics.evals_values;
        // AND THE REGULARIZED CURVATURE'S OWN READS OF h: values-only model
        // queries the wrapper made for mu at a point whose rows it did not have in hand.
        st.out.counters.diagnostics.evals_values += wrapper.curvature_residual_evals();
        // The crash-basis counters ARE folded, for the same reason
        // the values counters are and NOT for the reason the
        // full-step pair below is omitted. The sub-solve inherits
        // `crash_basis` from `opts_` like every other lever in ropts,
        // it is COLD by construction (a fresh 2-arg solve()), and its
        // own first subproblem therefore gets a crash basis of its
        // own -- real seeding work, on the feasibility wrapper's
        // geometry, that this solve caused. It is NOT identically
        // zero and folding a live quantity is the only honest option:
        // the restoration wrapper's slack columns start AT their own
        // lower bound of 0, so a restoration entered with the lever
        // on seeds every one of them.
        st.out.counters.diagnostics.crash_seeded_rows +=
            phase.counters.diagnostics.crash_seeded_rows;
        st.out.counters.diagnostics.crash_seeded_bounds +=
            phase.counters.diagnostics.crash_seeded_bounds;
        // The SSN counters ARE folded, and for the exact OPPOSITE of the
        // "identically zero, so folding it would only suggest it might not
        // be" argument the next paragraph makes about the warm-start
        // pair's counters. They are identically zero too --
        // `ropts.qp_mode` is reset to kWalk above, so the sub-solve has no
        // SSN kernel to run -- and folding them is what makes that reset
        // OBSERVABLE FROM OUTSIDE. THE SIGN-SWEEP PAIR IS ZERO FOR A DIFFERENT
        // REASON, because the sign sweep is NOT conditioned on qp_mode and
        // does run on this sub-solve: it is zero because the sub-solve is a
        // WALK solve, and an active-set price is non-negative by the walk's
        // own drop rule, so there is nothing to clamp. With the fold in place a kSsn solve
        // that entered restoration reports its main loop's SSN work and
        // nothing else, and any future change that let the mode leak back
        // in shows up here as a number instead of as silence. The fold
        // also keeps the aggregate honest against the factorization fold
        // above, which does NOT discriminate by kernel: without it,
        // restoration-nested SSN work would contribute factorizations that
        // `ssn_iters` denied, breaking sqp_solver_types.h's `ssn_iters <=
        // factorizations` in the direction that hides work.
        //
        // DELETING THIS LINE IS AN EQUIVALENT MUTANT, AND SAYING SO IS
        // NOT A HOLE IN THE TESTING -- it is the same statement as
        // "the reset above works", read from the other side. Because
        // `ropts.qp_mode` is kWalk, `phase.counters.ssn` is all-zero, so
        // removing this fold changes no observable of the SHIPPED
        // code. What it removes is a MEASUREMENT: it is only with this
        // fold present that letting the mode leak back in moves
        // `ssn_iters` (131 -> 140). The two mutations are therefore
        // not independent, and the one that matters -- deleting the
        // reset -- dies on this fixture with or without this line,
        // since the folded FACTORIZATIONS move too (234 -> 247).
        accumulate_ssn_counters(st.out.counters.diagnostics.ssn, phase.counters.diagnostics.ssn);
        // AND THE IPQP TIER'S, folded for exactly the same reason and
        // subject to exactly the same argument: `ropts.qp_mode` is kWalk,
        // so `phase.counters.ipqp` is all-zero (bar the two min-folded alpha
        // fields, which fold their +inf identity), and this line changes
        // no observable of the shipped code. What it preserves is the
        // MEASUREMENT: it is only with the fold present that letting the
        // mode leak back in would move the tier's counters.
        accumulate_ipqp_counters(st.out.counters.diagnostics.ipqp, phase.counters.diagnostics.ipqp);
        // THE CURVATURE-SOURCE GROUP folds: eval_hess calls are work this solve
        // caused, and the QN events are the sub-solve's own instance's.
        fold_restoration_qn_counters(st.out.counters, phase.counters);
        // The full-step-mode counters are deliberately absent from this
        // fold, and they are absent because they are IDENTICALLY ZERO
        // on the sub-solve: it runs the 2-arg solve() on a fresh
        // driver, which is cold by construction, and the full-step
        // mode never engages on a cold solve. Folding a guaranteed
        // zero would only suggest it might not be one.
        // THE PHASE'S CURVATURE SWITCHES fold as work: each is a sub-solve
        // stopped at its first failed subproblem to be restarted on the regularized model.
        st.out.counters.diagnostics.restoration_curvature_switches +=
            phase.counters.diagnostics.restoration_curvature_switches;
        // THE SUB-SOLVE'S REJECTED EVALUATIONS are this solve's: the
        // feasibility wrapper evaluated the caller's model at them.
        st.out.evaluation_errors.count += phase.evaluation_errors.count;
        if (!phase.evaluation_errors.last_message.empty()) {
            st.out.evaluation_errors.last_message = phase.evaluation_errors.last_message;
        }
    };
    LeastPoint least_point; // over every run of this entry (a restart, an escape)
    const auto run_phase = [&](const RestorationModel &wrapper, int max_iter,
                               bool stop_on_qp_failure) -> SqpResult {
        SqpOptions phase_opts = ropts;
        phase_opts.common.max_iterations = max_iter;
        // THE WORK AND TIME LIMITS BOUND THE WHOLE SOLVE, restoration included, on
        // the iteration cap's terms: the sub-solve gets what is left of each.
        if (opts_.common.max_factorizations) {
            phase_opts.common.max_factorizations = std::max<Index>(
                0, *opts_.common.max_factorizations - st.out.counters.factorizations);
        }
        if (opts_.common.time_limit_seconds) {
            const double spent_s = std::chrono::duration<double>(std::chrono::steady_clock::now() -
                                                                 st.limit_clock_start)
                                       .count();
            phase_opts.common.time_limit_seconds = std::max(
                *opts_.common.time_limit_seconds - spent_s, std::numeric_limits<double>::min());
        }
        // WHICH JUDGE THE PHASE HAS (restoration.h). On the kernel alone the violation itself
        // judges, in place of the funnel, its width and its feasibility steps.
        const bool by_violation = kernel_alone(st);
        if (by_violation) {
            phase_opts.advanced.make_strategy = [] {
                return std::make_unique<detail::RestorationViolationStrategy>();
            };
        }
        SqpSolverImpl sub(phase_opts, SqpSolverImpl::RestorationSubDriverTag{});
        sub.phase_judged_by_violation_ = by_violation;
        sub.stop_phase_on_qp_failure_ = stop_on_qp_failure;
        sub.elastic_stop_on_ = elastic_stop_applies();
        // With the walk behind the kernel the phase is the walk's (use_active_set_kernel).
        sub.active_set_kernel_ = kernel_alone(st);
        sub.walk_behind_kernel_ = !sub.active_set_kernel_;
        sub.restoration_wrapper_ = &wrapper;
        sub.restoration_stall_ = &phase_stall;
        sub.restoration_stall_offset_ =
            detail::restoration_work(st.out.counters, kernel_alone(st)) - phase_work_entry;
        // THE PHASE'S QPs ARE LEDGERED: the prefix carries this solve's entry, the phase run within
        // it (a regularized restart is a second run) and this driver's lifetime run count, so
        // labels stay unique across runs, entries and solves.
        if (phase_run > 0) {
            phase_stall.new_run(); // a restart starts a fresh window; the best stays
        }
        ++phase_run;
        ++restoration_phase_runs_;
        if (ledger_ != nullptr) {
            sub.attach_ledger(ledger_, fmt::format("{}_resto{}_{}_{}", label_prefix_,
                                                   st.out.counters.restoration_entries, phase_run,
                                                   restoration_phase_runs_));
        }
        // THE PHASE'S QP DUMPS carry this driver's id.
        sub.dump_solver_id_ = dump_solver_id_;
        sub.engine_->set_dump(qp_dump_config(phase_opts, dump_solver_id_));
        // THE CALLER STEP LIMIT holds on the phase's x-block, in the parent's column units.
        sub.step_limit_block_ = resto_base.n();
        sub.step_limit_factors_ = column_units_;
        sub.phase_column_units_ = column_units_;
        // THE SUB-SOLVE'S OWN QN INSTANCE acts on the wrapper's x-block only:
        // its slack columns carry no curvature.
        if (ropts.hessian_mode == SqpHessianMode::kLbfgsDamped) {
            sub.qn_struct_vars_ = resto_base.n();
        }
        // A SLACK IS AT ITS BOUND ONLY WHILE ITS ROW IS INSIDE feas_tol. The sub-driver's
        // convergence test reads bound activity per variable: feas_tol on the x-block, feas_tol /
        // sigma on each slack column, whose units are violation / sigma. With the bare feas_tol a
        // row missing by up to sigma * feas_tol read as bound-active, `z` absorbed the slack's
        // objective coefficient, and the sub-solve converged at its major 0 with zero multipliers
        // -- a "stationary point of h" at which h's own descent direction was untouched (ACOPR57
        // under a QN arm, h_inf 7.3e-6, certified kInfeasible on a feasible problem). Now a row
        // violated beyond feas_tol keeps its slack free, so a converged sub-solve prices it with
        // the full subgradient selector (|lambda| = 1 to within kkt_tol / sigma). The x-block's
        // tolerance is unchanged, so a sub-solve whose slacks never sit in (feas_tol / sigma,
        // feas_tol] measures exactly what it measured before.
        sub.kkt_bound_tol_ = wrapper.bound_activity_tolerance(opts_.common.feasibility_tol);
        // THE ONE SINK, SHARED SEQUENTIALLY: the
        // sub-solve's own `sqp.solve` pair, rows and tier events land in the
        // same stream, told apart by the sink-owned `depth`.
        sub.trace_statistics_ = trace_statistics_;
        sub.attach_trace(ipqp_trace_);
        // THE CALLBACK IS FORWARDED, NOT COPIED. The sub-driver runs
        // its own history and its own `push_history`, so its rows reach the
        // caller's callback through this lambda, which does the two things a
        // nested solve's events need and the sub-driver cannot do for itself:
        //
        //   * it stamps the NESTING DEPTH -- one deeper than whatever arrived, so
        //     the rule composes if a nested solve ever nests again;
        //   * it re-reads the clock against THIS driver's public entry, so
        //     `elapsed_seconds` is one measurement across the whole solve rather
        //     than restarting at the sub-solve's own entry;
        //   * and it LATCHES a kStop on the PARENT as well as returning it, so a
        //     stop taken inside restoration ends the outer solve too -- whether
        //     that phase comes back kResumed (the loop's next major reads the
        //     latch at its exit conjunction) or kExited (the sub-solve's own
        //     kInterrupted arrives in the switch below).
        //
        // AND THE PAYLOAD MASK TRAVELS WITH IT, as the second argument
        // below: the sub-driver prepares a depth-1 event's payload for the SAME
        // consumer this driver has, so it must prepare exactly what that consumer
        // declared. Forwarding the callable alone would make a scalars-only
        // consumer pay the full payload on every restoration major.
        //
        // AND IT KEEPS TRAVELLING.
        // The argument below is ONE COPY, taken at entry, and a mask the consumer
        // CHANGES from inside a depth-1 callback would otherwise never reach the
        // sub-driver: the sub would go on preparing the old payload and handing it
        // to the new callable, which contradicts the next-event rule both setters
        // advertise. `restoration_sub_` below makes the parent's apply point push
        // the new mask down, so a widening or a narrowing made at depth 1 takes
        // effect at the NEXT depth-1 event, exactly as it does at depth 0.
        //
        // THE CALLABLE NEEDS NO SUCH PUSH, and that is why only the mask is
        // pushed: the forwarder dispatches through THIS driver's
        // `invoke_iteration_callback`, which reads `iteration_callback_` at the
        // moment of the call, so a replacement callable is already live at the
        // next depth-1 event.
        // UNDER CallbackScope::kTopLevel NO FORWARDER IS INSTALLED: the sub-driver
        // then has no callback at all and prepares no event snapshot, and since a
        // callback that only returns kContinue cannot move the trajectory, the
        // sub-solve is bitwise the one a forwarded run performs. (A kStop
        // returned at depth 0 latches on this driver, not through the sub-solve.)
        if (iteration_callback_ && iteration_scope_ == CallbackScope::kIncludeRestoration) {
            sub.set_iteration_callback(
                [this, &st](const IterationEvent &e) {
                    // THE COLUMN LAYER'S MAP: on a column-scaled solve the
                    // feasibility problem's first n variables are the engine's x~, so
                    // the sub-solve's own rows (its depth 0) go out with x = d x~ and
                    // z = z~ / d there -- caller units, as at depth 0. The slack
                    // entries and the multipliers carry no column factor.
                    const Vec *d = this->column_units_;
                    const Index sub_depth = e.sqp ? e.sqp->depth : 0;
                    const bool map = d != nullptr && sub_depth == 0;
                    const Index nd = map ? d->size() : 0;
                    // x = d x~ and the three bound-price views / d, first n entries.
                    auto mapped = [&](const Eigen::Ref<const Vec> &v, bool times, Vec &out) {
                        if (!map || v.size() < nd) {
                            return false;
                        }
                        out = v;
                        if (times) {
                            out.head(nd).array() *= d->array();
                        } else {
                            out.head(nd).array() /= d->array();
                        }
                        return true;
                    };
                    Vec x_caller, z_caller, zl_caller, zu_caller;
                    const bool map_x = mapped(e.x, true, x_caller);
                    const bool map_z = mapped(e.z, false, z_caller);
                    const bool map_zl = mapped(e.z_lower, false, zl_caller);
                    const bool map_zu = mapped(e.z_upper, false, zu_caller);
                    std::optional<SqpIterationInfo> info = e.sqp;
                    if (info) {
                        info->depth = sub_depth + 1;
                    }
                    const IterationEvent nested{
                        .iteration = e.iteration,
                        .event_index = this->event_count_++,
                        .recovering = true,
                        .f = e.f,
                        .stationarity = e.stationarity,
                        .feasibility = e.feasibility,
                        .complementarity = e.complementarity,
                        .step_norm = e.step_norm,
                        .elapsed_seconds = std::chrono::duration<double>(
                                               std::chrono::steady_clock::now() - this->entry_time_)
                                               .count(),
                        .x = map_x ? Eigen::Ref<const Vec>(x_caller) : e.x,
                        .lambda = e.lambda,
                        .z = map_z ? Eigen::Ref<const Vec>(z_caller) : e.z,
                        .g = e.g,
                        .row_violation = e.row_violation,
                        .z_lower = map_zl ? Eigen::Ref<const Vec>(zl_caller) : e.z_lower,
                        .z_upper = map_zu ? Eigen::Ref<const Vec>(zu_caller) : e.z_upper,
                        .ipm = e.ipm,
                        .sqp = info,
                    };
                    // THROUGH THE GUARDED ENTRY, so that a
                    // callback clearing itself from inside a DEPTH-1 event is deferred
                    // exactly as it is at depth 0.
                    const CallbackAction action = this->invoke_iteration_callback(nested);
                    if (action != CallbackAction::kContinue) {
                        st.interrupted = true;
                        st.stop_return_best = action == CallbackAction::kStopReturnBest;
                    }
                    return action;
                },
                iteration_payload_);
        }
        // THE ACTIVE SUB-DRIVER, PUBLISHED FOR EXACTLY THE DURATION OF ITS SOLVE.
        // Non-owning, and cleared by the guard's destructor on
        // every exit including a throw out of the sub-solve -- a callback that
        // throws out of a depth-1 event unwinds through here, and a dangling
        // pointer to a destroyed sub-driver would be read by the next apply point.
        struct ActiveSubGuard {
            SqpSolverImpl *parent;
            ~ActiveSubGuard() { parent->restoration_sub_ = nullptr; }
        };
        restoration_sub_ = &sub;
        const ActiveSubGuard active_sub_guard{this};
        // THE TOKEN TRAVELS INTO THE SUB-SOLVE: it polls it at its own
        // boundaries and returns kInterrupted, which the stop-in-recovery handling
        // below turns into this solve's stop at the restoration-entry point.
        SolveBudget sub_budget;
        sub_budget.stop = st.stop_token;
        SqpResult phase_result;
#ifdef HVEN_TESTING
        // The answer guard's source seam tells the sub-driver's answers apart (ladder_testing.h).
        struct SubDriverDepth {
            SubDriverDepth() { ++detail::testing::SqpLadderSeam::sub_driver_depth; }
            ~SubDriverDepth() { --detail::testing::SqpLadderSeam::sub_driver_depth; }
        } const seam_sub_driver_depth;
#endif
        // THE PHASE'S BRIDGE takes the patterns the wrapper declares. Over a model that declares
        // none it evaluates the wrapper at its own start point, a point this solve reached. A model
        // that throws there is no worse than one that returns NaN there: the patterns are the
        // parent's, extended, and the sub-solve's own evaluations meet the failure where it
        // matters.
        const auto phase_patterns = [&](SpMatRM &hess, SpMatRM &jac_e, SpMatRM &jac_i) {
            const Index nx = bridge.model().n();
            SpMatRM parent_jac_e =
                laid_pattern(bridge, bridge.equality_jacobian_claims(), nx, bridge.model().me());
            if (resto_rows) {
                parent_jac_e = resto_rows->restrict(parent_jac_e);
            }
            wrapper.augment_patterns(laid_pattern(bridge, bridge.hessian_claims(), 0, nx),
                                     parent_jac_e,
                                     laid_pattern(bridge, bridge.inequality_jacobian_claims(),
                                                  nx + bridge.model().me(), bridge.model().mi()),
                                     hess, jac_e, jac_i);
            if (!wrapper.has_hessian()) {
                hess.setZero();
            }
        };
        try {
            require_declared_box(wrapper);
            // The model-taking solve()'s clock: the lay is the phase's work.
            const auto phase_entry = std::chrono::steady_clock::now();
            NlpModelAssembly phase_bridge{borrow_model(wrapper), phase_opts.common.infinite_bound,
                                          phase_patterns};
            phase_result =
                sub.solve_from_entry(phase_bridge, wrapper.start_point(), sub_budget, phase_entry);
        } catch (...) {
            // THE WORK THE SUB-SOLVE HAD DONE WHEN IT THREW is this solve's, folded exactly as a
            // returned phase's is: the sub-solve's own unwinding kept its partial result
            // (record_interrupted_solve), and the entry's exception then closes the entry's
            // trace. Nothing here may throw over the exception in flight.
            try {
                inner_failures_.fold(sub.inner_failures());
                fold_elastic_stop_counts(sub);
                keep_kernel_counts(sub);
                fold_phase(sub.take_interrupted_result(), wrapper);
            } catch (...) {
            }
            throw;
        }
        sub_reason = sub.last_stop_reason();
        sub_detail = sub.last_stop_detail();
        end_without_second_order = sub.phase_prices_without_second_order_;
        phase_end_radius = sub.finished_radius_;
        inner_failures_.fold(sub.inner_failures());
        fold_elastic_stop_counts(sub);
        keep_kernel_counts(sub);
        phase_stalled =
            phase_result.status == SolveStatus::kWorkLimit && sub.restoration_stall_fired_;
        if (sub.least_point_.miss < least_point.miss) {
            least_point = std::move(sub.least_point_);
        }
        return phase_result;
    };
    SqpResult rs = run_phase(feasibility, ropts.common.max_iterations, regularize_on_failure);

    fold_phase(rs, feasibility);

    // THE REGULARIZED RESTART (kModelThenRegularized). The first sub-solve
    // stopped at its first failed subproblem: the phase continues FROM THAT POINT on
    // the regularized model -- a fresh wrapper built there (its sigmas and slacks read at
    // that point, so its start is again feasible with objective h), with what is left of
    // the phase's budget. One full evaluation, counted. A point the model cannot be
    // measured at keeps the first sub-solve's own exit, which the arms below read as they
    // read any numerical_error sub-solve. A consumer stop taken inside the first sub-solve
    // (its switch row included) is honoured here: no restart, the latch's exit below.
    std::optional<RestorationModel> regularized_restart;
    const RestorationModel *phase_wrapper = &feasibility;
    if (regularize_on_failure && !st.interrupted && rs.status != SolveStatus::kInterrupted &&
        rs.status != SolveStatus::kWorkLimit && rs.status != SolveStatus::kTimeLimit &&
        rs.counters.diagnostics.restoration_curvature_switches > 0) {
        const Vec x_switch = feasibility.original_x(rs.x);
        const int left = ropts.common.max_iterations - static_cast<int>(rs.counters.major_iters);
        if (x_switch.allFinite() && left > 0) {
            NlpEval ev_switch;
            try {
                ev_switch = eval_nlp(resto_base, x_switch);
                note_nonfinite_values(st.out.evaluation_errors, ev_switch,
                                      "where the restoration phase was to restart");
            } catch (const EvaluationError &e) {
                // Un-evaluable: the first sub-solve's own exit stands.
                note_evaluation_error(st.out.evaluation_errors, e.what());
                ev_switch.all_finite = false;
            }
            ++st.out.counters.evals_full;
            if (ev_switch.all_finite && jacobian_values_finite(ev_switch)) {
                regularized_restart.emplace(resto_base, x_switch, ev_switch, st.x,
                                            experimental_.restoration_proximity, true,
                                            bridge.infinite_bound());
                rs = run_phase(*regularized_restart, left, false);
                fold_phase(rs, *regularized_restart);
                phase_wrapper = &*regularized_restart;
            }
        }
    }
    // THE PHASE'S READING: its prices over every model row (zero on the rows it did not
    // carry, so J^T lambda and the certificate below are the phase's own), the restored point,
    // its evaluation and its KKT measurement. Taken once per phase run.
    //
    // IN TWO PARTS. The phase never evaluates the objective, so the point it hands back can be one
    // where the objective does not exist, and what it found out about the constraints is true
    // there all the same: `kkt.finite` is the constraints' flag, and `ev` tells whether the
    // objective was measured (objective_finite).
    struct PhaseReading {
        Vec lambda_e;
        Vec x;
        NlpEval ev;
        SqpKkt kkt;
        std::string failure; // what failed, in words; empty when nothing did
    };
    const auto read_phase = [&] {
        PhaseReading r;
        r.lambda_e = detail::engine_rows(rs).lambda_e;
        if (resto_rows && detail::engine_rows(rs).lambda_e.size() == resto_rows->me()) {
            r.lambda_e = Vec::Zero(seam.me());
            for (std::size_t k = 0; k < st.eqb.basis.retained().size(); ++k) {
                r.lambda_e(st.eqb.basis.retained()[k]) =
                    detail::engine_rows(rs).lambda_e(static_cast<Index>(k));
            }
        }
        r.x = phase_wrapper->original_x(rs.x);
        // THE HAND-BACK'S BOX (v0.2.2): the phase's x-block box is this solve's box, and every
        // point the sub-solve commits is inside it exactly (THE TRIAL'S BOX in run_major), so
        // this moves nothing; it is the guarantee at the point the solve resumes from, counted
        // in sqp.box_projected_steps if it ever does move a coordinate.
        if (r.x.size() == seam.n() && r.x.allFinite() &&
            box_violation_l1(r.x, seam.lower(), seam.upper()) > 0.0) {
            r.x = r.x.cwiseMax(seam.lower()).cwiseMin(seam.upper());
            ++detail::exp_slot(st.out.counters.diagnostics.experimental,
                               detail::kExpSlotSqpBoxProjectedSteps);
        }
        if (!r.x.allFinite()) {
            return r;
        }
        PointReading point = read_rows_then_objective(seam, r.x, false, false);
        ++st.out.counters.evals_full;
        r.ev = std::move(point.ev);
        if (!point.failure.empty()) {
            r.failure =
                point.thrown
                    ? fmt::format("EvaluationError at the restored point: {}", point.failure)
                    : fmt::format("non-finite {} at the restored point", point.failure);
            note_evaluation_error(st.out.evaluation_errors,
                                  point.thrown ? point.failure : r.failure);
        }
        r.kkt = evaluate_kkt_without_objective(seam, r.ev, r.x, r.lambda_e,
                                               detail::engine_rows(rs).lambda_i,
                                               opts_.common.feasibility_tol);
        return r;
    };
    const auto gates_at = [&](const Vec &x, const NlpEval &ev, const SqpKkt &kkt) {
        detail::FeasibilityGates g{kkt.feasibility, std::numeric_limits<double>::quiet_NaN(),
                                   mj.caller_guard};
        if (mj.caller_guard) {
            g.caller = caller_scale_row_measures(seam.lower(), seam.upper(), ev, x,
                                                 st.solve_scaling, column_units_)
                           .feasibility;
        }
        return g;
    };
    // A kOptimal SUB-SOLVE CLAIMS INFEASIBILITY ONLY BEYOND 2 * feas_tol (the
    // certificate-claim arm of the switch below has the argument), and ON THE ROWS THE PHASE
    // PRICED:
    // on a solve whose equality basis reduced the rows the phase restores the retained rows
    // only, so a violation left on a DROPPED row is one its multipliers never priced --
    // the phase converges once the retained rows are feasible, wherever the dropped rows stand.
    // YORKNET 054: kkt_r.feasibility 8.7e-6 on two dropped rows whose gradients had left the
    // retained rows' span (the split was stale), the retained rows at 1.8e-10, and the
    // linearized h fell by 100% within a 1e-2 step: certified on a feasible problem. The
    // claim's measure is the convergence test's with the dropped rows left out; without a
    // reduced basis it is `kkt.feasibility` itself, and on a scaled solve the larger of that
    // and the same rows read in the caller's units.
    const auto larger_reading = [&](const Vec &x, const NlpEval &ev, const SqpKkt &kkt) {
        const detail::FeasibilityGates g = gates_at(x, ev, kkt);
        return g.caller_guard ? std::max(g.caller, g.engine) : g.engine;
    };
    const auto priced_feasibility_of = [&](const Vec &lambda_e, const Vec &x, const NlpEval &ev,
                                           const SqpKkt &kkt) {
        if (!resto_rows) {
            return larger_reading(x, ev, kkt);
        }
        NlpEval ev_priced = ev;
        Vec retained_ce = Vec::Zero(ev_priced.ce.size());
        for (const Index i : st.eqb.basis.retained()) {
            retained_ce(i) = ev_priced.ce(i);
        }
        ev_priced.ce = std::move(retained_ce);
        return larger_reading(x, ev_priced,
                              evaluate_kkt_without_objective(seam, ev_priced, x, lambda_e,
                                                             detail::engine_rows(rs).lambda_i,
                                                             opts_.common.feasibility_tol));
    };

    // THE SECOND-ORDER CERTIFICATE
    // (detail/sqp/globalization/second_order_certificate.h, whose note and the design note
    // docs/notes/2026-12-ainf-second-order-certificate.md are the argument). kInfeasible
    // with StopReason::kNone says that the point is STATIONARY for the violation h, to the
    // tolerance, and that this check did not refute it; never that h has a local minimum there. The
    // first-order gate alone also passes saddles and maxima of h (FLETCHER, LOOTSMA, HS88, HS92
    // ended at such points). ORDER: the existing first-order certificate gate runs FIRST -- the
    // certificate-claim test and `feasibility_subsolve_certifies` -- and the check runs only at a
    // point that passes it, so never at a point stationary only for h + the proximity term.
    // Its outcomes: PASSED (exact second derivatives, exhaustive, to the stated tolerance; or a
    // critical cone {0} in either mode, a first-order fact) keeps the verdict; REFUTED (exact: a
    // lower h found by evaluation along a straight line or a curved path; differenced: a
    // strictly lower point verified within the local radius at three shrinking scales) restarts the
    // phase from the lower point, at most `advanced.max_restoration_escapes` times per entry, past
    // which (or when the lower point cannot be evaluated) the exit is that of a failed restoration,
    // kNumericalError, with StopReason::kRestorationSecondOrderRefuted; LIMITED keeps it as a
    // first-order one and says so (SolveResult::infeasibility_second_order, and the message's
    // detail), unless it is limited because the multipliers are not stationary over the rows
    // violated or active at the point: "infeasible" says that the point is stationary, so there is
    // no word (StopReason::kRestorationNoClaim). NO WORD WITHOUT THE CHECK: a work, time or stop
    // limit, in force when the check is due or arriving inside it, is that limit's exit; a check,
    // or the rounding test after it, that cannot evaluate the model ends the solve kNumericalError
    // with StopReason::kEvaluationFailure. Every factorization it performs is in `factorizations`
    // and counts against max_factorizations. A solve that never reaches the event moves not one
    // counter or evaluation. Asked before the verdict's other tests, the slope against the
    // violation left among them: at a point which those refuse, a lower one found here still leads
    // on.
    const auto passes_first_order_gate = [&](const PhaseReading &r) {
        return feasibility_subsolve_certifies(
            experimental_.restoration_proximity, opts_.common.optimality_tol, r.lambda_e,
            detail::engine_rows(rs).lambda_i, phase_wrapper->original_x(rs.z), [&r, &seam] {
                NlpEval certificate_ev = r.ev;
                seam.to_caller_scale(certificate_ev);
                return certificate_ev;
            });
    };
    bool model_unevaluated = false; // a test of the word could not evaluate the model
    bool not_stationary = false;    // the last second-order check: the multipliers are not
    // relative_end_test.h at a restored point, in the caller's row units.
    const auto slope_against_the_rest = [&](const Vec &x, const NlpEval &ev, const Vec &lambda_e,
                                            const Vec &lambda_i, const SpMatRM *W = nullptr) {
        NlpEval rows = ev;
        seam.to_caller_scale(rows);
        return detail::relative_end_test(rows.Je, rows.Ji, rows.ce, rows.ci, x, seam.lower(),
                                         seam.upper(), lambda_e, lambda_i,
                                         opts_.common.feasibility_tol, column_units_, W);
    };
    // The same with the priced rows' curvature, which only makes the test stricter: asked last, at
    // a point that passed everything else, since it costs one Hessian of the rows. Only the
    // caller's exact one is read; a quasi-Newton matrix says nothing about the rounding of a row's
    // value. One that throws or is not finite is counted as an evaluation error; the test has then
    // not run, and no verdict of infeasibility is given (model_unevaluated).
    const auto may_be_rounding = [&](const Vec &x, const NlpEval &ev, const Vec &lambda_e,
                                     const Vec &lambda_i) {
        if (opts_.hessian_mode != SqpHessianMode::kExact || !bridge.model().has_hessian()) {
            return false;
        }
        SpMatRM W;
        ++st.out.counters.diagnostics.eval_hess_calls;
        try {
            bridge.model().eval_hess_in_place(x, 0.0, lambda_e, Vec(lambda_i.cwiseMax(0.0)), W);
        } catch (const EvaluationError &e) {
            note_evaluation_error(st.out.evaluation_errors, e.what());
            model_unevaluated = true;
            return false;
        }
        if (!stored_values_finite(W)) {
            note_evaluation_error(st.out.evaluation_errors,
                                  "non-finite Hessian at the restored point");
            model_unevaluated = true;
            return false;
        }
        return !slope_against_the_rest(x, ev, lambda_e, lambda_i, &W).passes();
    };
    // The infeasible exit's own test at a restored point (detail::infeasible_exit_fault). The phase
    // ran on the caller's rows, so the prices are in their units; its x-block is the solve's.
    // It is the only test between a sub-solve that ran in scaled columns and the word.
    // solve_columns: the slope in the solve's own columns, on a column-scaled solve too.
    const auto exit_fault = [&](const Vec &x, const NlpEval &ev, const Vec &lambda_e,
                                const Vec &lambda_i, const Vec &z, bool solve_columns = false) {
        NlpEval rows = ev;
        seam.to_caller_scale(rows);
        Vec ones;
        const Vec *factors = !solve_columns && caller_units_differ(st)
                                 ? &column_factors_or_ones(column_units_, st.n, ones)
                                 : nullptr;
        return detail::infeasible_exit_fault(std::move(rows), x, seam.lower(), seam.upper(),
                                             lambda_e, lambda_i, z, opts_.common.feasibility_tol,
                                             opts_.common.optimality_tol, factors, column_units_);
    };
    PhaseReading reading = read_phase();
    std::optional<RestorationModel> escape_restart;
    Index escapes_this_entry = continuation ? st.resto.escapes_carry : 0;
    bool second_order_refuted = false;
    SecondOrderCheckState second_order_state = SecondOrderCheckState::kNotRun;
    std::string second_order_detail; // the last check's message detail (limited / refuted exits)
    // THE CLAIM IS ABOUT EVERY ROW. On a split solve the phase carried the retained rows only.
    // Where it would claim, a dropped row violated beyond the claim's margin (in the caller's
    // units) was never priced: there is no claim, and the phase goes on over every row from that
    // point. So it does from a lower point that the second-order check found over every row. One
    // that misses by one to two tolerances is counted by that check, after which the phase goes on
    // over every row too (below).
    const auto worst_dropped_row = [&](const NlpEval &ev) {
        double worst = 0.0;
        if (resto_rows) {
            NlpEval rows = ev;
            seam.to_caller_scale(rows);
            for (const Index i : st.eqb.basis.dropped()) {
                worst = std::max(worst, std::abs(rows.ce(i)));
            }
        }
        return worst;
    };
    bool go_on_over_every_row = false;
    std::optional<Vec> lower_x; // over every row, with its evaluation in engine units
    NlpEval lower_ev;
    // AFTER AN ESCAPE the phase starts again with half the distance, in the largest component, from
    // the refuted point to the lower one, so that its first step cannot reach the refuted point.
    // With the phase's own radius it can walk back up to that point and be refuted there until the
    // escapes are spent. This is a rule of experience and not a proof: the radius may grow, and
    // nothing keeps a later step from going back.
    const auto escape_radius = [&](const Vec &lower) {
        return std::max(0.5 * (lower - reading.x).lpNorm<Eigen::Infinity>(),
                        opts_.trust_region_min);
    };
    double lower_radius = std::numeric_limits<double>::infinity();
    while (rs.status == SolveStatus::kOptimal && reading.x.allFinite() && reading.kkt.finite &&
           !gates_at(reading.x, reading.ev, reading.kkt).within(opts_.common.feasibility_tol) &&
           priced_feasibility_of(reading.lambda_e, reading.x, reading.ev, reading.kkt) >
               kCertificateViolationMargin * opts_.common.feasibility_tol &&
           passes_first_order_gate(reading)) {
        SqpCounters &c = st.out.counters;
        const double dropped = worst_dropped_row(reading.ev);
        if (dropped > kCertificateViolationMargin * opts_.common.feasibility_tol) {
            go_on_over_every_row = true;
            break;
        }
        const bool exact_hessian =
            opts_.hessian_mode == SqpHessianMode::kExact && resto_base.has_hessian();
        const auto run_check = [&](bool every_row) {
            detail::SecondOrderCheckInput check;
            check.model = every_row ? &phase_model : &resto_base;
            check.x = reading.x;
            check.lambda_e = every_row ? reading.lambda_e : detail::engine_rows(rs).lambda_e;
            check.lambda_i = detail::engine_rows(rs).lambda_i;
            check.feas_tol = opts_.common.feasibility_tol;
            check.stationarity_tol = opts_.common.optimality_tol;
            check.column_units = column_units_;
            check.exact_hessian = exact_hessian;
            check.threads = opts_.common.threads;
            if (opts_.common.max_factorizations) {
                check.factorizations_left =
                    std::max<Index>(0, *opts_.common.max_factorizations - c.factorizations);
            }
            // LIMITS (no entry exemption): a stop, a deadline or an exhausted factorization budget
            // in force when the check is due ends the solve with it, as one arriving later does.
            // ONE RULE FOR EVERY STOP SOURCE: a token requested on the phase's converged terminal
            // row and a callback's kStop / kStopReturnBest returned on it (the latch
            // `st.interrupted`) are the same stop in force.
            check.poll = [&st, this] {
                if (st.interrupted || st.stop_token.stop_requested()) {
                    return detail::SecondOrderLimit::kStop;
                }
                if (opts_.common.time_limit_seconds &&
                    std::chrono::duration<double>(std::chrono::steady_clock::now() -
                                                  st.limit_clock_start)
                            .count() >= *opts_.common.time_limit_seconds) {
                    return detail::SecondOrderLimit::kTime;
                }
                return detail::SecondOrderLimit::kNone;
            };
            // The rows and Jacobians the reading already holds, on the checked rows and in
            // the caller's row units the phase ran in: no evaluation is spent on them.
            NlpEval at_x = reading.ev;
            seam.to_caller_scale(at_x);
            if (!every_row) {
                at_x.ce = resto_rows->restrict(at_x.ce);
                at_x.Je = resto_rows->restrict(at_x.Je);
            }
            check.at_x = &at_x;
            const auto check_start = std::chrono::steady_clock::now();
            detail::SecondOrderCheckResult so;
            const auto fold_check_work = [&] {
                st.out.timing.restoration_second_order_seconds +=
                    std::chrono::duration<double>(std::chrono::steady_clock::now() - check_start)
                        .count();
                c.factorizations += so.factorizations;
                c.diagnostics.restoration_second_order_factorizations += so.factorizations;
                c.diagnostics.restoration_second_order_jacobian_evals += so.jacobian_evals;
                c.evals_full += so.full_evals;
                c.diagnostics.evals_values += so.value_evals;
                c.diagnostics.eval_hess_calls += so.hessian_evals;
            };
            {
                // The work of a check an exception leaves is this solve's too; the check itself is
                // not counted, for it had no outcome.
                const OnUnwind fold_on_exception{fold_check_work, true};
                detail::check_restoration_second_order(check, so);
            }
            fold_check_work();
            return so;
        };
        // THE OUTCOME SPEAKS OF EVERY ROW. A pass over the retained rows does where every dropped
        // row holds to feasibility_tol: a satisfied row only narrows the critical cone and adds a
        // term >= 0 along it. A refutation does not carry over, for a dropped row can rise along
        // the direction. One check is counted, whatever it took.
        const bool every_row = !resto_rows || dropped > opts_.common.feasibility_tol;
        detail::SecondOrderCheckResult so = run_check(every_row);
        const int left = static_cast<int>(st.eff_max_iter - (iter + 1 + c.restoration_iters));
        const bool escape_left =
            escapes_this_entry < opts_.advanced.max_restoration_escapes && left > 0;
        // BUT A LOWER POINT IS KEPT: the point that refuted the retained rows can lie lower over
        // every row too, beyond a rise, where this one is a local minimum over every row. It is
        // kept if and only if the violation over every row, in the caller's units, is strictly
        // below the one here; a tie, or a value there that is not finite, is not. The phase then
        // goes on from it over every row, and what that ends with is tested like any other end. THE
        // END OF THE LOOP rests on the limits, not on the descent: a kept point is an escape, and
        // the run over every row has no retained rows, so an entry keeps one at most.
        const auto lower_over_every_row = [&] {
            NlpEval rows = reading.ev;
            seam.to_caller_scale(rows);
            const double h_here = constraint_violation_l1(rows);
            ++c.diagnostics.evals_values; // attempted
            const double h_there = detail::restoration_violation_l1(phase_model, so.x_escape);
            if (!(h_there < h_here)) {
                return false;
            }
            so.h0 = h_here;
            so.h_escape = h_there;
            return true;
        };
        if (!every_row && so.outcome == detail::SecondOrderOutcome::kRefuted &&
            !(escape_left && lower_over_every_row())) {
            so = run_check(true);
        }
        ++c.diagnostics.restoration_second_order_checks;
        const bool refuted = so.outcome == detail::SecondOrderOutcome::kRefuted;
        const bool can_escape = refuted && escape_left;
        NlpEval ev_escape;
        bool escape_evaluated = false;
        if (can_escape) {
            ++c.evals_full; // attempted
            const char *const where = "at the lower-violation point of the second-order check";
            if (resto_rows) {
                ev_escape = trial_full(seam, so.x_escape, st.lambda_e, st.lambda_i,
                                       st.out.evaluation_errors, where);
                escape_evaluated = ev_escape.all_finite && jacobian_values_finite(ev_escape);
            } else {
                try {
                    ev_escape = eval_nlp(resto_base, so.x_escape);
                    note_nonfinite_values(st.out.evaluation_errors, ev_escape, where);
                    escape_evaluated = ev_escape.all_finite && jacobian_values_finite(ev_escape);
                } catch (const EvaluationError &e) {
                    note_evaluation_error(st.out.evaluation_errors, e.what());
                }
            }
        }
        // THE MESSAGE'S DETAIL says exactly what was verified.
        second_order_detail.clear();
        if (so.outcome == detail::SecondOrderOutcome::kLimited) {
            if (so.limited_reason == detail::SecondOrderLimitedReason::kDifferencedNoProof) {
                second_order_detail =
                    "no negative curvature was found at the differencing resolution, which under "
                    "differenced second derivatives proves nothing";
            } else if (so.limited_reason ==
                       detail::SecondOrderLimitedReason::kSlopeAboveTolerance) {
                second_order_detail =
                    "the slope of the violation is above optimality_tol when only "
                    "the constraints that are violated or active there to "
                    "feasibility_tol are counted";
            }
        } else if (refuted && !escape_evaluated) {
            const char *claim =
                exact_hessian
                    ? "second-order evidence refuted the point -- a lower violation was found by "
                      "evaluation along a straight line or a curved path (exact second "
                      "derivatives)"
                    : "a strictly lower-violation point exists within the local radius of the "
                      "point, confirmed at three shrinking scales (differenced second derivatives)";
            const char *cause = can_escape
                                    ? "the lower-violation point could not be evaluated (a model "
                                      "evaluation threw or was not finite)"
                                : escapes_this_entry >= opts_.advanced.max_restoration_escapes
                                    ? "the restoration escape budget was spent"
                                    : "no iterations were left to restart restoration from it";
            second_order_detail = fmt::format("{} -- and {}", claim, cause);
        }
        const char *verdict_s = "passed";
        switch (so.outcome) {
        case detail::SecondOrderOutcome::kPassed:
            ++c.diagnostics.restoration_second_order_passed;
            second_order_state = SecondOrderCheckState::kPassed;
            break;
        case detail::SecondOrderOutcome::kLimited:
            ++c.diagnostics.restoration_second_order_limited;
            second_order_state = SecondOrderCheckState::kLimited;
            verdict_s = "limited";
            break;
        case detail::SecondOrderOutcome::kStopped:
            ++c.diagnostics.restoration_second_order_limit_stops;
            verdict_s = "stopped";
            break;
        case detail::SecondOrderOutcome::kRefuted:
            if (escape_evaluated) {
                ++c.diagnostics.restoration_second_order_escapes;
                verdict_s = "escaped";
            } else {
                ++c.diagnostics.restoration_second_order_refuted_stops;
                second_order_state = SecondOrderCheckState::kRefuted;
                verdict_s = "refuted";
            }
            break;
        }
        emit_message([&] {
            MessageTraceEvent m = make_sqp_message(MessageKind::kRestorationSecondOrder, iter);
            m.s = verdict_s;
            m.a = so.h0;
            if (refuted) {
                m.b = so.h_escape;
            }
            m.k = so.cone_dim;
            m.severity = refuted ? MessageSeverity::kWarning : MessageSeverity::kNotice;
            return m;
        });
        if (so.outcome == detail::SecondOrderOutcome::kStopped) {
            // A LIMIT INSIDE THE CHECK is that limit's exit, through the paths a sub-solve
            // stopped by the same limit takes (the restored point for work and time; the
            // restoration-entry point for a stop): no verdict was reached.
            phase_stalled = false;
            if (so.stopped_by == detail::SecondOrderLimit::kStop) {
                rs.status = SolveStatus::kInterrupted;
                sub_reason =
                    st.interrupted ? StopReason::kCallbackStop : StopReason::kStopRequested;
            } else {
                rs.status = so.stopped_by == detail::SecondOrderLimit::kWork
                                ? SolveStatus::kWorkLimit
                                : SolveStatus::kTimeLimit;
            }
            break;
        }
        model_unevaluated =
            so.limited_reason == detail::SecondOrderLimitedReason::kEvaluationFailed;
        not_stationary =
            so.limited_reason == detail::SecondOrderLimitedReason::kMultiplierInconsistent;
        if (!refuted) {
            break;
        }
        if (!escape_evaluated) {
            second_order_refuted = true;
            break;
        }
        ++escapes_this_entry;
        if (resto_rows) {
            go_on_over_every_row = true;
            lower_x = so.x_escape;
            lower_radius = escape_radius(so.x_escape);
            lower_ev = std::move(ev_escape);
            break;
        }
        // Read first: phase_wrapper may point to the object that reset() ends.
        const bool regularized = phase_wrapper->regularized_curvature();
        escape_restart.reset();
        escape_restart.emplace(resto_base, so.x_escape, ev_escape, st.x,
                               experimental_.restoration_proximity, regularized,
                               bridge.infinite_bound());
        phase_wrapper = &*escape_restart;
        ropts.trust_region_initial = std::min(phase_radius, escape_radius(so.x_escape));
        rs = run_phase(*escape_restart, left, false);
        fold_phase(rs, *escape_restart);
        reading = read_phase();
    }

    // A STOP CUT THE PHASE SHORT: the sub-solve itself ended
    // kInterrupted, from a callback's kStop forwarded into it or from the forwarded
    // token (an interrupt with no callback latch is the token's). This solve then
    // ends at the point restoration was entered from, never resumes, and the phase
    // earned no verdict. A stop that did NOT end the sub-solve -- one returned on its
    // converged terminal row -- leaves the phase's own convergence standing
    // (converged beats stop), but no verdict of infeasibility is given under it: the
    // second-order check is due, and ends the solve with the stop. On the other
    // exits below it is a no-op, and on a resume the latch ends the solve at the
    // restored point at the next boundary.
    //
    // THE SUB-SOLVE'S OWN LABEL DECIDES (G7, the depth-0 rule): when the token
    // ended it, an answer the callback gave on its token-stopped terminal row
    // (which latched this driver through the forwarder) relabels nothing, so no
    // best is returned either (the exits read `token_exit` first), exactly as
    // the same answer on this driver's own token-stopped row is a no-op.
    if (rs.status == SolveStatus::kInterrupted &&
        (!st.interrupted || sub_reason == StopReason::kStopRequested)) {
        st.interrupted = true;
        st.token_interrupt = true;
    }
    const bool stopped_in_recovery = rs.status == SolveStatus::kInterrupted && entry_stash.valid;
    // The latch a converged phase's own terminal row raised belongs to the phase.
    const bool latch_is_phase_terminal_stop = st.interrupted && rs.status == SolveStatus::kOptimal;
    // Puts the entry point back and marks the exit; called at both exits below.
    const auto return_entry_point = [&] {
        st.x = entry_stash.x;
        st.ev_lags_x = false;
        st.lambda_e = entry_stash.lambda_e;
        st.lambda_i = entry_stash.lambda_i;
        st.at_start = entry_stash.at_start;
        st.resto.moved_x = false;
        st.resto.duals_cleared = false;
        st.resto.multipliers_are_caller_scale = false;
        st.resto.kkt = mj.kkt;
        st.resto.f = st.ev.f;
        st.resto.stopped_in_recovery = true;
        st.out.returned_pre_restoration_point = true;
    };
    Vec rs_lambda_e = std::move(reading.lambda_e);
    Vec x_r = std::move(reading.x);
    NlpEval ev_r = std::move(reading.ev);
    SqpKkt kkt_r = std::move(reading.kkt);
    const detail::FeasibilityGates entry_gates = mj.feasibility_gates();

    // THE LEAST POINT, READ. The phase can end at a point worse than one of its iterates. That one
    // is resumed from where it is feasible, and else reported by an exit that claims nothing.
    // "Least" is in the feasibility that the solve reports and the convergence test reads: the
    // largest violation over every row, in the caller's units. The sum of the violations is the
    // phase's direction of search only. Empty where it is the phase's end or the entry point, which
    // have their own exits, and where a value is missing there.
    struct LeastReading {
        Vec x;
        NlpEval ev;
        SqpKkt kkt;
        detail::FeasibilityGates gates;
    };
    std::optional<LeastReading> least;
    const auto same = [](const Vec &a, const Vec &b) {
        return a.size() == b.size() && (a.array() == b.array()).all();
    };
    bool least_unread =
        least_point.x.size() == seam.n() && !same(least_point.x, x_r) && !same(least_point.x, st.x);
    const auto read_least = [&] {
        if (!std::exchange(least_unread, false)) {
            return;
        }
        // The phase's box is this solve's; this is read_phase's guarantee.
        Vec x = least_point.x.cwiseMax(seam.lower()).cwiseMin(seam.upper());
        PointReading point = read_rows_then_objective(seam, x, false, false);
        ++st.out.counters.evals_full;
        if (!point.failure.empty()) {
            note_evaluation_error(
                st.out.evaluation_errors,
                point.thrown
                    ? point.failure
                    : fmt::format("non-finite {} at the best point of restoration", point.failure));
            return;
        }
        if (resto_rows && least_point.lambda_e.size() == resto_rows->me()) {
            Vec over_every_row = Vec::Zero(seam.me());
            for (std::size_t k = 0; k < st.eqb.basis.retained().size(); ++k) {
                over_every_row(st.eqb.basis.retained()[k]) =
                    least_point.lambda_e(static_cast<Index>(k));
            }
            least_point.lambda_e = std::move(over_every_row);
        }
        SqpKkt kkt =
            evaluate_kkt_without_objective(seam, point.ev, x, least_point.lambda_e,
                                           least_point.lambda_i, opts_.common.feasibility_tol);
        if (kkt.finite) {
            const detail::FeasibilityGates gates = gates_at(x, point.ev, kkt);
            least.emplace(LeastReading{std::move(x), std::move(point.ev), std::move(kkt), gates});
        }
    };
    // FEASIBLE: it takes the end's place here, before the resume test, so that the solve goes on
    // from it, whatever the phase would have said about its end. Where it cannot (the objective,
    // its gradient or the Jacobian missing there, or the scaled measure), no infeasible verdict
    // follows either: a feasible point has then been held (judge_, on every solve that has one).
    if (!stopped_in_recovery && least_point.miss <= opts_.common.feasibility_tol &&
        !(x_r.allFinite() && kkt_r.finite &&
          gates_at(x_r, ev_r, kkt_r).within(opts_.common.feasibility_tol))) {
        read_least();
        if (least && least->gates.within(opts_.common.feasibility_tol)) {
            x_r = std::move(least->x);
            ev_r = std::move(least->ev);
            kkt_r = std::move(least->kkt);
            least.reset();
        }
    }
    // NOT FEASIBLE: it is what an exit without a verdict reports, with the phase's multipliers
    // there, if it is below the entry point and below @p miss, the point it would replace. False,
    // and nothing changed, if not; a NaN refuses it.
    double least_h = 0.0;
    const auto report_least = [&](double miss) {
        read_least();
        if (!least || !(least->gates.reported() < entry_gates.reported()) ||
            !(least->gates.reported() < miss)) {
            return false;
        }
        st.x = least->x;
        st.ev_lags_x = true;
        st.at_start = false;
        st.lambda_e = least_point.lambda_e;
        st.lambda_i = least_point.lambda_i;
        st.resto.moved_x = true;
        st.resto.duals_cleared = false;
        st.resto.multipliers_are_caller_scale = true;
        st.resto.kkt = least->kkt;
        st.resto.kkt.z = least_point.z;
        st.resto.f = least->ev.f;
        st.resto.diag =
            stash_declared_diagnostics(least->ev, st.resto.kkt, st.x, st.lambda_i, seam.lower(),
                                       seam.upper(), true, opts_.common.feasibility_tol);
        least_h = constraint_violation_l1(least->ev);
        return true;
    };
    // THE EXIT AT A POINT THAT CANNOT BE USED, called at both places below.
    const auto leave_unusable_point = [&] {
        // The restoration walked somewhere the main model cannot
        // be measured. The iterate is NOT moved there -- the
        // requesting point is returned instead, with the
        // multipliers cleared, exactly as the non-finite-iterate
        // exit above does and for the same reason: nothing was
        // measured, so nothing may be reported as evidence.
        st.lambda_e.setZero();
        st.lambda_i.setZero();
        st.resto.status = SolveStatus::kNumericalError;
        st.resto.reason = StopReason::kRestorationNonFinite;
        st.resto.detail.clear();
        st.resto.kkt = mj.kkt;
        st.resto.f = st.ev.f;
        // AND THE EXIT'S SHARED DIAGNOSTICS LOSE THEIR DUAL HALF WITH THEM.
        // `st.resto.kkt` above is the major's measurement
        // at the multipliers the two lines before this one just discarded, so
        // a declared stationarity read off it would be a residual at prices
        // this call does not return. See the flag's own note.
        st.resto.duals_cleared = true;
        note_exit("non_finite", std::nullopt);
        if (stopped_in_recovery) {
            return_entry_point();
            return RestorationOutcome::kExited;
        }
        // The entry point, unless the phase holds a measured one below it.
        report_least(std::numeric_limits<double>::infinity());
        if (latch_is_phase_terminal_stop) {
            st.interrupted = false;
            st.stop_return_best = false;
        }
        return RestorationOutcome::kExited;
    };
    if (!x_r.allFinite() || !kkt_r.finite) {
        return leave_unusable_point();
    }
    const double h_r = constraint_violation_l1(ev_r);
    // THE CONVERGENCE TEST'S FEASIBILITY GATES at the restored point and at the entry point:
    // the engine inf-norm and, on a scaled solve, the caller-unit one. The retained-rows
    // retry and the no-worse exit compare them gate by gate, in every active unit system.
    const detail::FeasibilityGates gates_r = gates_at(x_r, ev_r, kkt_r);

    // THE RETAINED ROWS ARE NOT THE PROBLEM. A reduced-basis phase restores the retained rows
    // only, and the dropped rows are dependent on them only to first order at the split point:
    // a phase that drives the retained rows to zero can leave the dropped ones worse than at
    // entry (LEWISPOL: 9 rows in 6 variables, the retained 6 restored exactly, the full l1
    // violation 27 -> 35, a no-claim exit at the worse point). Measured on every row -- the
    // convergence test's own inf-norm, `kkt_r` -- a restored point no better than the entry is
    // no restoration. Nor is one that leaves a DROPPED row off, however much the rest gained: the
    // phase never priced that row, so it has nothing to say about it, and the exits below would
    // end the solve there, or resume it on a reduced violation, with that row still violated
    // (LEWISPOL from a moved start: the retained rows met, dropped rows off by 2). In both cases
    // the phase is run once more over EVERY row, with what is left of the budget; the retry is the
    // same entry (not counted twice). Not after a stop or a limit, which end the phase on their
    // own terms.
    // ONCE, FROM ONE OF TWO POINTS: from the point the phase reached where it would have claimed
    // there (go_on_over_every_row) or where that point is better than the entry; else from the
    // entry.
    const bool iterations_left = iter + 1 + st.out.counters.restoration_iters < st.eff_max_iter;
    const bool better_than_entry = gates_r.improves_on(entry_gates, opts_.common.feasibility_tol);
    // In the caller's units; 0 where the phase carried every row.
    const bool dropped_row_violated = worst_dropped_row(ev_r) > opts_.common.feasibility_tol;
    if (resto_rows && !stopped_in_recovery && !latch_is_phase_terminal_stop &&
        rs.status != SolveStatus::kInterrupted && rs.status != SolveStatus::kTimeLimit &&
        !(rs.status == SolveStatus::kWorkLimit && !phase_stalled) &&
        !gates_r.within(opts_.common.feasibility_tol) &&
        (go_on_over_every_row || dropped_row_violated || !better_than_entry) && iterations_left) {
        // The entry stays open: no exit event, no entry count; the escapes spent so far carry.
        st.resto.escapes_carry = escapes_this_entry;
        if (go_on_over_every_row) {
            return enter_restoration(
                st, mj, seam, bridge, iter,
                lower_x ? RestorationCandidate{&*lower_x, nullptr, &lower_ev, lower_radius}
                        : RestorationCandidate{&x_r, nullptr, &ev_r},
                /*all_rows=*/true);
        }
        if (better_than_entry) {
            return enter_restoration(st, mj, seam, bridge, iter,
                                     RestorationCandidate{&x_r, nullptr, &ev_r},
                                     /*all_rows=*/true);
        }
        // From the requesting iterate: a measured candidate's bundle was consumed above.
        return enter_restoration(st, mj, seam, bridge, iter, RestorationCandidate{},
                                 /*all_rows=*/true);
    }

    // THE RESUME TEST READS THE CONVERGENCE TEST'S FEASIBILITY MEASURE:
    // `gates_r`, the inf-norm over rows AND box that `mj.converged` gates on,
    // at the same `feas_tol`, on a scaled solve in both unit systems. The phase resumes exactly
    // when the solve's own convergence test would call the restored point feasible. Earlier it read
    // the l1 sum `h_r + box`, which with many rows refused points that test calls feasible. `h_r`
    // stays the rows' l1 measure for the funnel and the excursion record; the box is read too, by
    // the inf-norm (SAWPATH at h = 0, 3.56 outside its box).
    //
    // THE SUFFICIENT-REDUCTION RESUME (SqpOptions::
    // restoration_resume_reduction): the phase also hands back a point whose
    // violation it cut to that fraction of the entry's -- the funnel/filter
    // restoration exit (KLV Sec. 3; Waechter-Biegler 2006 Sec. 3.3), not
    // feasibility. Only from a sub-solve that certifies nothing: a certifying
    // kOptimal keeps its certificate, and a stopped or budget-spent sub-solve
    // its own exit. The box must hold as it does for the feasible resume.
    const double box_r = box_violation_l1(x_r, seam.lower(), seam.upper());
    const bool feasible_resume = gates_r.within(opts_.common.feasibility_tol);
    // The claim's measure (priced_feasibility_of, above). Read here too, so "certifies nothing"
    // means one thing in both places.
    const double priced_feasibility = priced_feasibility_of(rs_lambda_e, x_r, ev_r, kkt_r);
    // Nor on the multipliers of an answer taken without its second order (main_kernel_bounds).
    const bool violation_left =
        priced_feasibility > kCertificateViolationMargin * opts_.common.feasibility_tol;
    const bool optimal_claims = violation_left && !end_without_second_order;
    const bool reduction_resume =
        opts_.advanced.restoration_resume_reduction > 0.0 && !feasible_resume &&
        box_r <= opts_.common.feasibility_tol &&
        h_r <= opts_.advanced.restoration_resume_reduction * excursion_h_in &&
        (rs.status == SolveStatus::kNumericalError || rs.status == SolveStatus::kStalled ||
         (rs.status == SolveStatus::kWorkLimit && phase_stalled) ||
         (rs.status == SolveStatus::kOptimal && !optimal_claims));
    // WITHOUT THE OBJECTIVE only an infeasible verdict, or the second-order check's refutation of
    // one, can use this point: both are statements about the constraints, which were measured.
    // (Where the infeasible word is withheld, the exit below reports the entry point.)
    // Every other outcome goes on from the point or reports it as an iterate, and takes the exit of
    // a point that cannot be measured.
    if (!objective_finite(ev_r) &&
        !(rs.status == SolveStatus::kOptimal && optimal_claims && !feasible_resume)) {
        return leave_unusable_point();
    }
    // A STOPPED PHASE NEVER RESUMES: the solve ends at the entry point
    // through the not-feasible-enough exit below, with the phase's verdict computed
    // as usual and the entry point put back before it returns.
    if ((feasible_resume || reduction_resume) && !stopped_in_recovery) {
        if (reduction_resume) {
            ++st.out.counters.diagnostics.restoration_reduction_resumes;
        }
        note_exit("resumed", h_r);
        // THE EXCURSION RECORD, WRITTEN BEFORE THE MOVE BELOW takes `ev_r`
        // apart. This is the RESUME arm, so `feas_out` is
        // inside `feas_tol` by the test above -- or the entry is counted in
        // `restoration_reduction_resumes` -- and `f_out` is the objective the
        // solve now carries forward.
        record_restoration_excursion(st.out.counters, excursion_h_in, h_r, excursion_f_in, ev_r.f,
                                     rs.status, kkt_r.feasibility);
        // RESUME. The order here is the header note's order.
        st.x = x_r;
        st.ev = std::move(ev_r);
        st.at_start = false;
        st.derivative_failure.clear();
        // The multipliers in hand price the WRAPPER's constraints
        // (they are subgradient selectors in [-1,1], not NLP
        // prices); the first main-loop QP re-estimates them.
        st.lambda_e.setZero();
        st.lambda_i.setZero();
        // KLV Algorithm 2's re-basing, NOT reset() -- see
        // funnel.h::resume_from_restoration. It also CLEARS
        // the full-step mode on the strategy, so the driver's own
        // mirror of that flag is cleared with it: a restoration is
        // definitive evidence against the mode's premise, and the
        // solve comes back out fully globalized.
        st.strategy->resume_from_restoration(h_r);
        st.asked.clear();
        st.x_stood = false;
        st.way_down_here = false;
        kernel_counts_.forget_way_down();
        // THE RESUME'S FLOOR (v0.2.2; FunnelStrategy::admit_restored_point): the resumed point
        // lies inside its funnel. Binds only when h_r is above the re-based width (a sufficient-
        // reduction resume can hand back h_r above feas_tol); here only, not at the warm ingest or
        // the watchdog's re-base, which keep the plain update.
        if (auto *funnel = dynamic_cast<FunnelStrategy *>(st.strategy.get())) {
            funnel->admit_restored_point(h_r);
        }
        // THE ENTRY RULE'S MARK: a later request needs a step accepted
        // after this point.
        st.resto.accepted_at_resume = st.out.counters.steps_accepted;
        st.full_step_funnel = nullptr;
        st.delta = restoration_restart_radius();
        // ON THE KERNEL ALONE the main loop goes on with the radius the phase ended with.
        if (kernel_alone(st) && phase_end_radius > 0.0) {
            st.delta = detail::resumed_radius(phase_end_radius, opts_.trust_region_min,
                                              opts_.trust_region_max);
        }
        st.rejections_at_iterate = 0;
        st.counted_run_at_iterate = 0;
        st.qp_failures_in_a_row = 0;
        st.retry_rungs_used = 0;
        st.pending_rung = RetryRung::kNone;
        st.retry_fp_valid = false;
        st.subproblem_is_stale = true;
        // The outer engine's seed describes an active set at the
        // ABANDONED iterate; the sub-solve ran on its own engine
        // and its working set is a different problem's.
        st.have_seed = false;
        // THE MAIN QN WINDOW RESTARTS: its pairs describe the curvature
        // around the abandoned iterate.
        if (st.qn) {
            qn_reset(*st.qn, *st.qn_bridge, st.qn_skip_streak,
                     detail::ResetReason::kRestorationResume, st.out.counters);
        }
        return RestorationOutcome::kResumed;
    }

    // NOT FEASIBLE ENOUGH: the phase's other outcome. The restored
    // point and the restoration's own multipliers are what is
    // returned -- on the kOptimal arm they are the SUBGRADIENT
    // CERTIFICATE (sqp_solver_types.h's SqpResult note); on the others
    // they are the best evidence available at that point and not a
    // certificate. The status does not encode which, deliberately:
    // a caller that needs the distinction checks the certificate
    // (four lines -- tests/sqp/test_sqp_restoration.cpp does exactly
    // that) rather than reading it off a bool bolted on
    // here.
    //
    // AND THE EXCURSION RECORD IS WRITTEN HERE TOO, on
    // the same terms as the resume arm's: this is the phase's other MEASURED
    // outcome, `feas_out` is above `feas_tol` by the test above, and `f_out` is
    // the objective of the phase's last point, whichever point this exit reports. Written before
    // the switch below, which decides only how the exit is SPELLED and not what was measured.
    record_restoration_excursion(st.out.counters, excursion_h_in, h_r, excursion_f_in, ev_r.f,
                                 rs.status, kkt_r.feasibility);
    // The entry point's own multipliers and start flag, for the no-worse exit below.
    Vec entry_x = st.x;
    Vec entry_lambda_e = st.lambda_e;
    Vec entry_lambda_i = st.lambda_i;
    const bool entry_at_start = st.at_start;
    st.x = x_r;
    st.ev_lags_x = true;
    st.at_start = false;
    // The point being reported is now the RESTORED point, which
    // no in-loop QpSolution (qs/seed) was ever solved at -- see
    // this flag's own declaration note.
    st.resto.moved_x = true;
    st.lambda_e = rs_lambda_e;
    st.lambda_i = detail::engine_rows(rs).lambda_i;
    // AND THEY ARRIVE ALREADY IN THE CALLER'S UNITS. The
    // sub-solve above ran with `ropts.row_scaling = false` over the
    // RAW model, so these selectors -- and `rs.z` below -- carry no
    // factor of this solve's. The export boundary is told so, and skips
    // the ENGINE->CALLER map for exactly these blocks; applying it
    // would divide a caller-scale price by `sf` a second time.
    st.resto.multipliers_are_caller_scale = true;
    st.resto.kkt = kkt_r;
    // THE BOUND PRICE MUST COME FROM THE RESTORATION PROBLEM, not
    // from kkt_r. evaluate_kkt reports z = grad L at an active
    // bound, and grad L carries grad f -- which is exactly the
    // term a subgradient certificate of h must NOT contain. The
    // sub-solve's own z is the price of the SAME box in the
    // feasibility problem, whose objective has no x-block, so its
    // x-part is precisely the normal-cone component of
    // Je^T lambda_e + Ji^T lambda_i. Without this the certificate
    // fails on every problem whose infeasible stationary point
    // sits on a bound -- MEASURED: the box-blocked equality
    // fixture reports z = 0 and a residual of 1 where the
    // certificate calls for z = -1 and 0.
    //
    // AND THIS SUBSTITUTION IS UNCHANGED AT A POSITIVE PROXIMITY
    // WEIGHT, which is the opposite of what the
    // design page's first draft proposed and is the point of its
    // section 3.4. `rs.z` is the price of the SAME box in the
    // sub-problem whatever that sub-problem's objective is, so it
    // is still a valid normal-cone element; what the added
    // x-block costs is the CLAIM that a wrapper-stationary point
    // is stationary for h, and that is taken out at the
    // certificate's gate below rather than by correcting `z`
    // here. Correcting it -- subtracting grad P -- would make the
    // residual identically zero at every wrapper-stationary
    // point, certifying everything and testing nothing.
    st.resto.kkt.z = phase_wrapper->original_x(rs.z);
    st.resto.f = ev_r.f;
    // THE SHARED DECLARED DIAGNOSTICS AT THE RESTORED POINT, taken HERE because
    // `ev_r` is a local of this function and dies at its end: nothing of it
    // reaches `finish` except `f` and the engine-unit `kkt_r`, and `st.ev` is
    // NOT replaced on this path -- it is still the PRE-restoration evaluation,
    // at a point this solve is no longer returning. Measured against
    // `st.resto.kkt`, whose `z` is the restoration problem's own bound price
    // (substituted just above, for the reason stated there), so the
    // stationarity read here is the one the certificate is stated in.
    st.resto.diag =
        stash_declared_diagnostics(ev_r, st.resto.kkt, x_r, detail::engine_rows(rs).lambda_i,
                                   seam.lower(), seam.upper(), true, opts_.common.feasibility_tol);
    switch (rs.status) {
    case SolveStatus::kOptimal:
        // THE LOCALLY INFEASIBLE EXIT: the feasibility
        // problem's own KKT test passed (residual <= kkt_tol)
        // while h > feas_tol. Byrd-Curtis-Nocedal rapid
        // detection. A FIRST-ORDER TEST TO A TOLERANCE, not a proof. The public flag
        // `infeasibility_certified` is not set here; prove_returned_infeasibility
        // decides it from the result, once, at the end of solve_impl.
        //
        // AND AT A POSITIVE PROXIMITY WEIGHT THE SUB-SOLVE'S OWN
        // kOptimal IS NO LONGER SUFFICIENT.
        // The wrapper's objective is then
        // `h + P`, so what its KKT test certified is stationarity
        // of `h + P`, and a verdict of INFEASIBILITY may not
        // be read off it: the substitution above -- z from the
        // restoration problem -- stays exactly as it is, and what
        // moves is THIS TEST. The residual re-checked there is the
        // UNCORRECTED one; correcting z by subtracting grad P
        // would make the residual identically zero at every
        // wrapper-stationary point and test nothing. A point that
        // it refuses is not reported infeasible: no claim. At
        // `sqp.restoration_proximity == 0` it returns true without
        // reading a bundle.
        //
        // AND THE CLAIM IS STATED IN THE CONVERGENCE TEST'S OWN FEASIBILITY
        // MEASURE: a point that test calls feasible is no
        // certificate of infeasibility. The claim test once met it here, when the resume test
        // read the l1 sum and refused points every row of which was inside
        // `feas_tol` (BRITGAS under the earlier guard, certified on a feasible
        // problem); now the resume test reads the convergence test's own gates, so this arm
        // sees only points off a row in the solver's units or in the caller's.
        //
        // AND NOT NEAR IT EITHER: the claim needs the larger of the two readings
        // above 2 * feas_tol. A converged sub-solve leaves each wrapper row within feas_tol and
        // reads a slack as bound-active while the violation it carries is within feas_tol
        // (`kkt_bound_tol_`), so a row whose slacks are both read active -- and whose
        // multiplier is therefore unconstrained, zero at a major-0 exit -- misses by at
        // most 2 * feas_tol. Beyond that margin at least one row's slack is free, and the
        // sub-solve's stationarity prices it with the full subgradient selector
        // (|lambda| = 1 to within kkt_tol / sigma): the certificate then rests on a
        // violation the phase actually priced. Inside it the exit is the claim test's no-claim
        // spelling. Exact in the raw frame the sub-solve ran in; on a scaled solve the
        // measure is the convergence test's own, as the claim test's is.
        if (!optimal_claims) {
            st.resto.status = SolveStatus::kNumericalError;
            st.resto.reason = StopReason::kRestorationNoClaim;
            st.resto.detail = violation_left && end_without_second_order
                                  ? "the multipliers at the end of the phase are of a subproblem "
                                    "answer whose second order was not verified"
                                  : "";
            break;
        }
        // A point the second-order check refuted, past the entry's escape budget (or whose
        // escape point could not be evaluated), is a failed restoration with its own reason, and
        // the point may be exchanged for the entry point below.
        if (!second_order_refuted) {
            // THE STATEMENT OF kInfeasible WITH kNone, TESTED ON EVERY ROW at the point and the
            // multipliers that are returned, whatever run produced them.
            detail::InfeasibleExitFault fault =
                exit_fault(x_r, ev_r, st.lambda_e, st.lambda_i, st.resto.kkt.z);
            // On a column-scaled solve the gate can refuse alone: it reads the slope in the
            // solve's columns. The words then come from the same reading.
            if (fault == detail::InfeasibleExitFault::kNone &&
                !feasibility_subsolve_certifies(
                    experimental_.restoration_proximity, opts_.common.optimality_tol, rs_lambda_e,
                    detail::engine_rows(rs).lambda_i, st.resto.kkt.z, [&ev_r, &seam] {
                        NlpEval certificate_ev = ev_r;
                        seam.to_caller_scale(certificate_ev);
                        return certificate_ev;
                    })) {
                fault = exit_fault(x_r, ev_r, st.lambda_e, st.lambda_i, st.resto.kkt.z, true) ==
                                detail::InfeasibleExitFault::kSlope
                            ? detail::InfeasibleExitFault::kSlope
                            : detail::InfeasibleExitFault::kBoundPrices;
            }
            // Where a feasible point was evaluated, the exit below says more.
            if (fault == detail::InfeasibleExitFault::kNone && not_stationary &&
                !feasible_point_held()) {
                fault = detail::InfeasibleExitFault::kSlopeOfActive;
            }
            if (fault == detail::InfeasibleExitFault::kNone &&
                may_be_rounding(x_r, ev_r, st.lambda_e, st.lambda_i)) {
                fault = detail::InfeasibleExitFault::kRounding;
            }
            if (fault != detail::InfeasibleExitFault::kNone) {
                st.resto.status = SolveStatus::kNumericalError;
                st.resto.reason = StopReason::kRestorationNoClaim;
                st.resto.detail =
                    dropped_row_violated && !iterations_left
                        ? "a constraint that was set aside as dependent is violated, and no "
                          "iterations were left to go on over all constraints"
                        : detail::infeasible_exit_fault_words(fault);
                break;
            }
        } else if (!slope_against_the_rest(x_r, ev_r, st.lambda_e, st.lambda_i).passes()) {
            st.resto.status = SolveStatus::kNumericalError;
            st.resto.reason = StopReason::kRestorationNoClaim;
            st.resto.detail =
                detail::infeasible_exit_fault_words(detail::InfeasibleExitFault::kSlopeOfRest);
            break;
        } else if (may_be_rounding(x_r, ev_r, st.lambda_e, st.lambda_i)) {
            st.resto.status = SolveStatus::kNumericalError;
            st.resto.reason = StopReason::kRestorationNoClaim;
            st.resto.detail =
                detail::infeasible_exit_fault_words(detail::InfeasibleExitFault::kRounding);
            break;
        }
        // NO "INFEASIBLE" ONCE A FEASIBLE POINT WAS EVALUATED (judge_). THE ONE PLACE the word is
        // given: map_status answers a subproblem's kInfeasible with kNumericalError. With the word
        // withheld there is no verdict for the second-order field to be about, and nothing for the
        // proof to certify.
        st.resto.status = second_order_refuted    ? SolveStatus::kNumericalError
                          : feasible_point_held() ? SolveStatus::kStalled
                          : model_unevaluated     ? SolveStatus::kNumericalError
                                                  : SolveStatus::kInfeasible;
        st.resto.detail.clear();
        st.resto.reason = st.resto.status == SolveStatus::kStalled ? StopReason::kNone
                          : second_order_refuted ? StopReason::kRestorationSecondOrderRefuted
                          : model_unevaluated    ? StopReason::kEvaluationFailure
                                                 : StopReason::kNone;
        st.out.infeasibility_second_order =
            st.resto.status == SolveStatus::kStalled ||
                    st.resto.reason == StopReason::kEvaluationFailure
                ? SecondOrderCheckState::kNotRun
                : second_order_state;
        // The second-order check's own words, read by the result message (limited / refuted).
        if (st.out.infeasibility_second_order == SecondOrderCheckState::kLimited ||
            st.out.infeasibility_second_order == SecondOrderCheckState::kRefuted) {
            st.resto.detail = second_order_detail;
        }
        if (st.resto.reason == StopReason::kEvaluationFailure) {
            st.resto.detail = "the model could not be evaluated where a test of infeasibility at "
                              "the end of feasibility restoration needed it (second derivatives, "
                              "or the constraints at a trial point); the point violates the "
                              "constraints, and no statement is made about them";
        }
        if (st.resto.status == SolveStatus::kStalled) {
            st.resto.detail = "feasibility restoration ended where the constraints are still "
                              "violated, but this solve had evaluated feasible points (constraint "
                              "violation within feasibility_tol), so no infeasibility is claimed; "
                              "the returned point need not be one of them";
        }
        // The rows at the restored point, for the proof. On a scaled solve they are taken from
        // the caller-unit evaluation that finish or the column layer makes.
        if (!second_order_refuted && !seam.scaling().active && column_caller_seam_ == nullptr) {
            returned_rows_ = detail::linearized_rows(x_r, ev_r);
        }
        break;
    case SolveStatus::kInfeasible:
        // No sub-solve exit spells this since the restoration ladder change (its refused nested
        // request is kNumericalError); kept for exhaustiveness. The
        // feasibility problem is stuck and NO CLAIM is made about the
        // model, so it is never passed on as kInfeasible.
        st.resto.status = SolveStatus::kNumericalError;
        st.resto.reason = StopReason::kRestorationNoClaim;
        st.resto.detail.clear();
        break;
    case SolveStatus::kIterationLimit:
        st.resto.status = SolveStatus::kIterationLimit;
        st.resto.reason = StopReason::kNone;
        st.resto.detail.clear();
        break;
    case SolveStatus::kWorkLimit:
        // THE PHASE'S STALL WINDOW is not the caller's limit: the phase
        // stalled, and the point it handed back did not pass the resume gates above.
        if (phase_stalled) {
            st.resto.status = SolveStatus::kStalled;
            st.resto.reason = StopReason::kRestorationStalled;
            st.resto.detail.clear();
            break;
        }
        [[fallthrough]];
    case SolveStatus::kTimeLimit:
        // A WORK OR TIME LIMIT STOPPED THE SUB-SOLVE. The sub-solve ran on what was
        // left of this solve's limits, so the limit is this solve's own: reported
        // with the restored point, as every non-certified restoration exit is.
        st.resto.status = rs.status;
        st.resto.reason = StopReason::kNone;
        st.resto.detail.clear();
        break;
    case SolveStatus::kInterrupted:
        // THE CALLER STOPPED THE SUB-SOLVE. The restored point is
        // reported exactly as every other non-certified restoration exit
        // reports one -- `x_r`, the sub-solve's own selectors, `moved_x` -- and
        // the verdict says which decision ended it. Without this arm the
        // sub-solve's kInterrupted would fall through a switch that has no
        // `default`, leaving `st.resto.status` at whatever the previous
        // restoration of this solve left there.
        st.resto.status = SolveStatus::kInterrupted;
        st.resto.reason = StopReason::kCallbackStop;
        st.resto.detail.clear();
        break;
    case SolveStatus::kStalled:
        // THE INNER SOLVE REACHED ONE OF ITS QPs AGAIN (no stop reason): this solve stalled.
        if (sub_reason == StopReason::kNone) {
            st.resto.status = SolveStatus::kStalled;
            st.resto.reason = StopReason::kNone;
            st.resto.detail = fmt::format("in restoration: {}", sub_detail);
            break;
        }
        [[fallthrough]];
    case SolveStatus::kNumericalError:
    // A SUB-SOLVE THAT STALLED (its trust-region floor exit) failed to restore as one that
    // ended kNumericalError does; the sub-driver never labels kAcceptable and never diverges.
    case SolveStatus::kAcceptable:
    case SolveStatus::kDiverging:
        st.resto.status = SolveStatus::kNumericalError;
        st.resto.reason = StopReason::kRestorationFailed;
        st.resto.detail = describe_sub_solve_failure(sub_reason, sub_detail);
        break;
    }
    // The least point in place of the last. Not on an infeasible verdict: it speaks of the point
    // the phase ended at. And not where a phase with a proximity term has converged: it has weighed
    // the violation against the distance, and its end is the answer.
    const bool weighed =
        experimental_.restoration_proximity > 0.0 && rs.status == SolveStatus::kOptimal;
    // Nor in a stopped phase, which returns the point it was entered from.
    const bool reports_least = st.resto.status != SolveStatus::kInfeasible && !weighed &&
                               !stopped_in_recovery && report_least(gates_r.reported());
    // THE NO-WORSE EXIT. A restoration that ends here has failed to restore, and
    // the point it reports must be no worse, in the feasibility that the solve reports (the
    // inf-norm over rows and box, in the caller's units), than the point it was entered from: the
    // phase minimizes an l1 measure under its own globalization, and may leave the inf-norm (or,
    // on a reduced equality basis, the dropped rows) worse than at entry. When it does, the entry
    // point is reported with its own multipliers and measurement, and the verdict stands. The
    // verdict kInfeasible with kNone keeps the restored point, whether or not its linearized
    // constraints are proved infeasible later: it is a statement about that point. A point that the
    // second-order check refuted is a failed restoration like any other and is held to the rule,
    // its verdict standing. IPOPT and Uno leave restoration only at a point that reduces the
    // violation (required_infeasibility_reduction; funnel/filter sufficient decrease).
    // A STALLED END HAS NO USE FOR A POINT WITHOUT AN OBJECTIVE: only a statement about the
    // constraints can rest on one. The entry point, whose objective was measured, is reported.
    const bool stalled_without_objective =
        st.resto.status == SolveStatus::kStalled && !objective_finite(ev_r);
    if (!(st.resto.status == SolveStatus::kInfeasible && st.resto.reason == StopReason::kNone) &&
        !stopped_in_recovery && !reports_least &&
        (stalled_without_objective || !gates_r.no_worse_than(entry_gates))) {
        st.x = std::move(entry_x);
        st.resto.moved_x = false;
        st.resto.multipliers_are_caller_scale = false;
        st.resto.kkt = mj.kkt;
        st.resto.f = st.ev.f;
        st.lambda_e = std::move(entry_lambda_e);
        st.lambda_i = std::move(entry_lambda_i);
        st.at_start = entry_at_start;
        st.ev_lags_x = false;
    }
    if (st.resto.moved_x && !reports_least && !objective_finite(ev_r)) {
        // Not asked for again by a scaled solve's final measurement.
        missing_at_return_.f = !std::isfinite(ev_r.f);
        missing_at_return_.gradient = !ev_r.grad.allFinite();
        unmeasured_reason_ = reading.failure;
    }
    note_exit(st.resto.status == SolveStatus::kInfeasible    ? "locally_infeasible"
              : st.resto.status == SolveStatus::kInterrupted ? "interrupted"
                                                             : "failed",
              st.resto.moved_x ? std::optional<double>(reports_least ? least_h : h_r)
                               : std::optional<double>(constraint_violation_l1(st.ev)));
    if (stopped_in_recovery) {
        return_entry_point();
    } else if (latch_is_phase_terminal_stop) {
        // The stop landed on the converged phase's own terminal row and no second-order check
        // was due (a due one ends with the stop, which leaves rs.status kInterrupted and the
        // branch above): no-op, so the verdict above, which claims no infeasibility, is the exit.
        st.interrupted = false;
        st.stop_return_best = false;
    }
    return RestorationOutcome::kExited;
}

// THE kInterrupted EXIT'S REASON: the stop token's when it, and
// not a latched callback stop, ended the major.
StopReason SqpSolverImpl::interrupt_reason(const MajorState &mj) noexcept {
    return mj.token_exit ? StopReason::kStopRequested : StopReason::kCallbackStop;
}

// THE kInterrupted EXIT'S WORDS: empty, except when the stop landed
// inside the restoration phase and the exit returned the point it was entered from.
std::string SqpSolverImpl::interrupt_detail(const SolveState &st) {
    return st.resto.stopped_in_recovery ? std::string("returned the point before feasibility "
                                                      "restoration")
                                        : std::string();
}

// ---------------------------------------------------------------------------
// ONE MAJOR, from the KKT measurement of the iterate it
// starts at to the history row it emits, returning the CONTROL DECISION its
// caller acts on. The ten push sites of the ownership table's section 8 are all
// here, and every one of them returns its `MajorOutcome` from inside THIS
// function, so no caller-side effect precedes the return. Sites 6 and 10 return
// IMMEDIATELY after their push; 1, 2, 5 and 8 finish their own work first. Site
// 10's is the pin's: its push is the accepted row that must precede the commit.
//
// WHAT THE OUTCOME DOES NOT CARRY IS EVERYTHING: it is a payload-free tag. The
// requesting measurements, the convergence decision, the dispatch's answer and
// the trial/SOC objects stay on `mj`, which the caller still owns; the
// restoration exit payload stays on `st.resto`; the budget-best snapshot stays
// on `st.mb`. See docs/notes/2026-09-m6-w5-t6-ownership.md section 10.3.1.
//
// THE TERMINAL EXACTLY-ONCE CHECK IS THE CALLER'S, run before every real return
// out of the solve. The two guards that live here are `push_history`'s own
// `rows_pushed == history.size()` identity and, at the caller, the loop-entry
// check -- all three unchanged.
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// ONE ITERATION EVENT, IN CALLER UNITS. Declared in
// sqp/sqp_solver.h, where the contract is.
//
// THIS FUNCTION COMPUTES NOTHING. Every vector and every diagnostic
// it hands out was snapshotted by `measure_iterate`, at the statement that
// measured the row, already mapped into the caller's units -- so the event
// cannot mix the row's measurement with a point `enter_restoration` moved the
// driver to afterwards. See MajorState::event_x.
// ---------------------------------------------------------------------------
void SqpSolverImpl::fire_iteration_event(SolveState &st, const SqpMajorRow &exported,
                                         const MajorState &mj, const IterationRecord &record) {
    if (!iteration_callback_) {
        return;
    }
    // The multipliers in the problem's row space, composed only for a consumer
    // that asked for vectors. A mask widened from inside a restoration event
    // reaches this row after its snapshot was taken under the narrower mask: the
    // snapshot is then empty and the event keeps the empty views (the new mask
    // takes effect at the next measured row).
    const bool want_vectors =
        payload_requests(iteration_payload_, IterationPayload::kVectors) && mj.event_x.size() != 0;
    if (want_vectors) {
        detail::compose_event_lambda(callback_rows_, mj.event_lambda_e, mj.event_lambda_i,
                                     event_lambda_scratch_);
    } else {
        event_lambda_scratch_.resize(0);
    }
    // The same rule for the G5 views: a snapshot taken under a narrower mask
    // leaves them empty.
    const bool want_rows = payload_requests(iteration_payload_, IterationPayload::kConstraints) &&
                           mj.event_rows_measured;
    if (want_rows) {
        detail::compose_event_rows(callback_rows_, mj.event_x, mj.event_ce, mj.event_ci,
                                   event_g_scratch_, event_violation_scratch_);
    } else {
        event_g_scratch_.resize(0);
        event_violation_scratch_.resize(0);
    }
    const bool want_sides =
        payload_requests(iteration_payload_, IterationPayload::kBoundMultipliers) &&
        mj.event_z.size() != 0;
    Vec z_lower, z_upper;
    if (want_sides) {
        detail::split_bound_multipliers(mj.event_z, z_lower, z_upper);
    }
    const Vec no_vector;
    IterationEvent event{
        .iteration = static_cast<Index>(st.out.history.size()),
        .event_index = event_count_++,
        .recovering = false,
        .f = exported.f,
        .stationarity = mj.event_diag.stationarity,
        .feasibility =
            detail::combine_feasibility(mj.event_diag.feasibility_e, mj.event_diag.feasibility_i),
        .complementarity = mj.event_diag.complementarity,
        .step_norm = record.step_norm,
        .elapsed_seconds =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - entry_time_).count(),
        .x = mj.event_x,
        .lambda = event_lambda_scratch_,
        .z = want_vectors ? mj.event_z : no_vector,
        .g = event_g_scratch_,
        .row_violation = event_violation_scratch_,
        .z_lower = z_lower,
        .z_upper = z_upper,
        .ipm = std::nullopt,
        .sqp = record.sqp,
    };
    event.sqp->depth = 0; // the restoration forwarder stamps the nesting depth
    ++st.events_fired;
    if (const CallbackAction action = invoke_iteration_callback(event);
        action != CallbackAction::kContinue) {
        st.interrupted = true;
        st.stop_return_best = action == CallbackAction::kStopReturnBest;
    }
}

// ---------------------------------------------------------------------------
// THE ONE PLACE THE CALLABLE IS CALLED.
//
// `clear_iteration_callback()` used to assign nullptr to the std::function
// while that very function was on the stack, which destroys the callable's
// storage -- and every capture in it -- during its own invocation. Benign only
// for a callable whose captures are trivially destructible and unread after the
// call; a use-after-free for any other. The guard below makes the setters DEFER
// instead, and this function applies the deferral at the one safe point: the
// statement after the invocation returns.
//
// ON A THROW the guard is dropped and the deferral is LEFT STANDING rather than
// applied -- the applying assignment can allocate, and this is an unwind path.
// Every public solve entry applies it before it reads the callable, which is
// where a throwing callback's deferral lands.
// ---------------------------------------------------------------------------
CallbackAction SqpSolverImpl::invoke_iteration_callback(const IterationEvent &event) {
    callback_in_flight_ = true;
    CallbackAction action = CallbackAction::kContinue;
    try {
        action = iteration_callback_(event);
    } catch (...) {
        callback_in_flight_ = false;
        throw;
    }
    callback_in_flight_ = false;
    apply_pending_iteration_callback();
    return action;
}

void SqpSolverImpl::apply_pending_iteration_callback(bool at_solve_entry) {
    if (!pending_callback_.has_value()) {
        return;
    }
    // NOT MINE TO APPLY: a value parked by a SINK method belongs
    // to the next solve's entry, not to the statement after a callback
    // invocation that happens to run first. The entry calls apply both kinds.
    if (pending_callback_at_entry_ && !at_solve_entry) {
        return;
    }
    iteration_callback_ = std::move(*pending_callback_);
    // THE MASK LANDS WITH THE CALLABLE. The two are parked at the
    // same statement in every setter, so applying one without the other would
    // hand the new consumer the previous one's payload.
    iteration_payload_ = pending_payload_;
    iteration_scope_ = pending_scope_;
    pending_callback_.reset();
    pending_payload_ = kDefaultIterationPayload;
    pending_scope_ = CallbackScope::kTopLevel;
    pending_callback_at_entry_ = false;
    // AND IT LANDS ON AN ACTIVE RESTORATION SUB-DRIVER TOO.
    // This is the apply point a depth-1 setter call reaches: the forwarder
    // runs inside the sub-driver's own invocation, the parent parks, and the
    // park is applied here, one statement after the parent's invocation
    // returns. Without this push the sub-driver would keep the mask it was
    // handed at `enter_restoration` for the rest of the phase.
    push_payload_to_restoration_sub();
}

// ---------------------------------------------------------------------------
// THE MASK, DOWN THE RESTORATION CHAIN.
//
// A DIRECT ASSIGNMENT AND NOT A PARK, deliberately. What is written is a plain
// enum, not the std::function the in-flight guard exists to protect, so there
// is nothing to destroy underneath a running callable -- and the sub-driver
// reads it at its NEXT `measure_iterate`, which is the next depth-1 event. The
// row being pushed when this runs was measured before the event fired, so this
// cannot retroactively change an event the consumer has already seen.
//
// RECURSIVE, so a nested restoration composes: each driver hands the mask to
// whatever sub-driver it currently has active, and a chain of any depth ends
// at the first null.
// ---------------------------------------------------------------------------
void SqpSolverImpl::push_payload_to_restoration_sub() {
    for (SqpSolverImpl *sub = restoration_sub_; sub != nullptr; sub = sub->restoration_sub_) {
        sub->iteration_payload_ = iteration_payload_;
    }
}

SqpSolverImpl::MajorOutcome SqpSolverImpl::run_major(SolveState &st, MajorState &mj,
                                                     AssemblyEvalSeam &seam,
                                                     NlpModelAssembly &bridge,
                                                     const detail::SqpWarmState &warm,
                                                     const SolveBudget &budget, Index iter) {
    // The QPs' equality rows changed (a new split, a refusal, a hand-off): every
    // warm state held in the previous rows' coordinates is dropped.
    auto drop_row_coordinate_carries = [this](SolveState &state) {
        state.have_seed = false;
        if (ipqp_engine_ != nullptr) {
            ipqp_engine_->reset_warm_carry();
        }
        ipqp_staged_seed_.reset();
        ++state.out.equality_basis.split_changes;
    };
    // RE-TAKEN, NOT FIXED: the full-step watchdog below may restore
    // an EARLIER iterate before this pass records or tests anything,
    // and the row and the convergence test must then describe the
    // point the driver is actually standing on. Re-measuring is free
    // -- this overload of evaluate_kkt reads an NlpEval already in
    // hand and calls the model not at all.
    mj.kkt = measure_kkt(seam, st.ev, st.x, st.lambda_e, st.lambda_i);

    mj.row.trial = iter;
    // THE ARM THAT OWNS THIS ROW'S QP, for `sqp.major` alone. Starts at the
    // CONFIGURED mode -- which is what a row with `qp_solved == false`
    // reports -- and is corrected at the dispatch, where the arm is known.
    mj.row_qp_mode = trace_mode_of(opts_.qp_mode);
    // THE ROW IS MEASURED IN THE SPACE THE SOLVE RUNS IN, and stays there
    // for as long as this function reads it -- `mj.row.violation_l1` seeds and
    // floors the funnel, `mj.row.f` and `mj.row.violation_l1` drive the
    // budgeted-mode best-iterate tracking, and every one of those
    // comparisons must be against the residuals the iteration itself is
    // gating on. It is `push_history` below that maps a COPY into the
    // caller's units on its way onto the solution, using the two
    // `mj.caller_row` measurements the export boundary cannot recompute from a
    // scalar -- see caller_scale_row_measures. Both are untouched, and unread,
    // on an unscaled solve.
    //
    // The fields describing THE ITERATE (as opposed to the subproblem
    // solved from it), factored out so the watchdog can re-take them
    // after a restore. Reads ev/kkt/delta, all by reference.
    // THE CURRENT POINT IN THE CALLER'S UNITS AND VARIABLES:
    // the point, its prices, its bound prices and the declared
    // constraint residuals, with the four shared diagnostics when asked and the
    // measurement is finite. The engine->caller map of `finish`: a row price picks
    // up its row factor and loses the objective factor, a bound price loses the
    // objective factor alone, a residual loses its row factor; then the column
    // layer's x = d x~, z = z~ / d. Evaluates nothing.
    //
    // THE DIAGNOSTICS ARE TAKEN AFTER BOTH MAPS, in the caller's variables and
    // against the caller's box: the Lagrangian gradient is the
    // engine's divided by obj * d_j (grad L~ = obj D grad L), so a column factor
    // never reaches a reported residual. Before this round they were taken
    // before the column map, so a column-scaled solve's events and best iterate
    // reported stationarity (and the box terms of feasibility and
    // complementarity) in the engine's variables.
    //
    // `swept` measures -- and returns -- the inequality prices AFTER the export's
    // sign repair (sweep_negative_face_prices), the prices a best iterate exports;
    // the Lagrangian gradient is re-folded by Ji^T (swept - lambda_i), no model
    // call. `carried`, when the sweep moved no price, is this point's measurement
    // at exactly these prices already in hand (the event's): it is carried, not
    // re-taken.
    struct CallerPoint {
        Vec x, lambda_e, lambda_i, z, ce, ci;
        detail::DeclaredDiagnostics diag;
    };
    auto caller_point = [&](bool want_diagnostics, bool want_rows = false, bool swept = false,
                            const detail::DeclaredDiagnostics *carried = nullptr) {
        CallerPoint cp;
        const detail::ProblemScaling &sc = st.solve_scaling;
        const bool scaled = sc.active;
        cp.x = st.x;
        cp.lambda_e = st.lambda_e;
        cp.lambda_i = st.lambda_i;
        cp.z = mj.kkt.z;
        if (scaled) {
            if (cp.lambda_e.size() == sc.eq_rows.size()) {
                cp.lambda_e = (cp.lambda_e.array() * sc.eq_rows.array() / sc.obj).matrix();
            }
            if (cp.lambda_i.size() == sc.ineq_rows.size()) {
                cp.lambda_i = (cp.lambda_i.array() * sc.ineq_rows.array() / sc.obj).matrix();
            }
            cp.z /= sc.obj;
        }
        // The swept prices, in the caller's units: the very vector attach_best_iterate
        // exports (the repair is idempotent there).
        Vec unswept_i;
        bool moved = false;
        if (swept) {
            unswept_i = cp.lambda_i;
            SsnCounters discarded;
            sweep_negative_face_prices(cp.lambda_i, discarded);
            moved = discarded.ssn_sign_swept > 0;
        }
        if ((want_diagnostics || want_rows) && mj.kkt.finite) {
            cp.ce = st.ev.ce;
            cp.ci = st.ev.ci;
            if (scaled) {
                if (cp.ce.size() == sc.eq_rows.size()) {
                    cp.ce.array() /= sc.eq_rows.array();
                }
                if (cp.ci.size() == sc.ineq_rows.size()) {
                    cp.ci.array() /= sc.ineq_rows.array();
                }
            }
        }
        // THE COLUMN LAYER'S MAP: the point and its bound prices go out
        // in the caller's units, x = d x~, z = z~ / d.
        const bool columns = column_units_ != nullptr && column_units_->size() == st.x.size();
        if (columns) {
            cp.x.array() *= column_units_->array();
            if (cp.z.size() == column_units_->size()) {
                cp.z.array() /= column_units_->array();
            }
        }
        const bool fold_diag = want_diagnostics && mj.kkt.finite && (carried == nullptr || moved);
        if (want_diagnostics && mj.kkt.finite && !fold_diag) {
            cp.diag = *carried;
        }
        if (mj.kkt.finite && (columns || fold_diag)) {
            // grad L in the caller's variables and units: / obj, then / d_j.
            Vec grad_lag_c = mj.kkt.grad_lag;
            if (scaled) {
                grad_lag_c /= sc.obj;
            }
            if (columns && grad_lag_c.size() == column_units_->size()) {
                grad_lag_c.array() /= column_units_->array();
            }
            bool refolded = true;
            if (moved) {
                // grad L moves by Ji_c^T (swept_c - lambda_c), and Ji_c^T w =
                // D^-1 Ji~^T (w / r) since Ji~ = R Ji_c D.
                if (st.ev.Ji.rows() == cp.lambda_i.size() && st.ev.Ji.cols() == grad_lag_c.size()) {
                    Vec w = cp.lambda_i - unswept_i;
                    if (scaled && w.size() == sc.ineq_rows.size()) {
                        w.array() /= sc.ineq_rows.array();
                    }
                    Vec dg = st.ev.Ji.transpose() * w;
                    if (columns) {
                        dg.array() /= column_units_->array();
                    }
                    grad_lag_c += dg;
                } else {
                    refolded = false;
                }
            }
            const AssemblyEvalSeam &box =
                columns && column_caller_seam_ != nullptr ? *column_caller_seam_ : seam;
            const double tol = opts_.common.feasibility_tol;
            const bool formable = refolded && st.ev.grad.allFinite();
            if (columns && cp.z.size() == cp.x.size()) {
                // UNDER COLUMN FACTORS THE BOUND PRICES FOLLOW THE CALLER'S ACTIVITY ALONE, as
                // the result's do. The engine's (its tolerance times the factor, in the caller's
                // units) can price a variable the caller holds to be off its bound.
                for (Index i = 0; i < cp.z.size(); ++i) {
                    if (cp.x(i) - box.lower()(i) <= tol || box.upper()(i) - cp.x(i) <= tol) {
                        if (formable) {
                            cp.z(i) = grad_lag_c(i);
                        }
                    } else {
                        cp.z(i) = 0.0;
                    }
                }
            } else if (moved && formable) {
                // THE BOUND PRICES BELONG TO THE EXPORTED ROW PRICES, as in `finish`: where one
                // was set to 0 they are formed again from grad L there.
                cp.z = reform_bound_prices(cp.z, grad_lag_c, cp.x, box.lower(), box.upper(), tol);
            }
            if (fold_diag) {
                cp.diag = detail::compute_declared_diagnostics_from_grad_lag(
                    cp.x, cp.lambda_i, cp.z, grad_lag_c, cp.ce, cp.ci, box.lower(), box.upper(), {},
                    tol);
                if (!refolded) {
                    // No Jacobian to re-fold with: the price-reading measure is unmeasured.
                    cp.diag.stationarity = std::numeric_limits<double>::quiet_NaN();
                }
            }
        }
        return cp;
    };
    auto measure_iterate = [&] {
        // THE WHOLE OF WHAT THIS ROW'S EVENT WILL REPORT (widened
        // from the two price blocks to the complete measurement),
        // snapshotted HERE rather than read live at the push. `mj.kkt` and
        // `st.ev` above describe THIS point and `mj.kkt.grad_lag` was folded at
        // exactly these prices; four of the ten push sites sit AFTER an
        // `enter_restoration` that has already replaced `st.x` and, on the
        // resumed route, `st.ev`, so a live read there mixed two points inside
        // one event. See MajorState::event_x for the measurement.
        //
        // THE ENGINE->CALLER MAP IS APPLIED HERE TOO, so the push maps nothing:
        // a row price picks up its own row factor and loses the objective
        // factor, a bound price loses the objective factor alone (no bound is
        // scaled), a constraint residual loses its row factor, and the
        // Lagrangian gradient -- homogeneous of degree one in the objective
        // factor once the row prices are mapped with it -- loses the objective
        // factor too. That is `finish`'s own map (problem_scaling.h); a no-op,
        // and a copy elided, on an unscaled solve.
        //
        // Copied only when a callback is installed, so a solve without one pays
        // nothing at all. Re-taken with the rest of the row when the watchdog
        // restores an earlier iterate, which is why it lives in this lambda.
        //
        // AND ONLY WHAT THE CONSUMER DECLARED. Each payload bit
        // selects its members of this snapshot; the diagnostics are computed
        // FROM the mapped point, so a mask without kVectors still takes it and
        // then EMPTIES what it did not ask for; a kScalars mask takes none of it.
        const bool want_vectors =
            iteration_callback_ && payload_requests(iteration_payload_, IterationPayload::kVectors);
        const bool want_diagnostics =
            iteration_callback_ &&
            payload_requests(iteration_payload_, IterationPayload::kDiagnostics);
        const bool want_constraints =
            iteration_callback_ &&
            payload_requests(iteration_payload_, IterationPayload::kConstraints);
        const bool want_sides =
            iteration_callback_ &&
            payload_requests(iteration_payload_, IterationPayload::kBoundMultipliers);
        auto snapshot_populated = [&mj] {
            return mj.event_x.size() != 0 || mj.event_lambda_e.size() != 0 ||
                   mj.event_lambda_i.size() != 0 || mj.event_z.size() != 0 ||
                   mj.event_ce.size() != 0 || mj.event_ci.size() != 0;
        };
        // The snapshot members, emptied. A mask NARROWED from inside a
        // callback takes effect at the next event, so a stale snapshot taken
        // under a wider mask must not survive into one taken under this.
        auto drop_snapshot = [&mj, &snapshot_populated] {
            if (snapshot_populated()) {
                mj.event_x.resize(0);
                mj.event_lambda_e.resize(0);
                mj.event_lambda_i.resize(0);
                mj.event_z.resize(0);
                mj.event_ce.resize(0);
                mj.event_ci.resize(0);
            }
        };
        if (iteration_callback_) {
            // Left at DeclaredDiagnostics' NaN default unless the mask asks for
            // them AND something was measured here -- the non-finite-start row
            // is the second case, and a zero would read as a converged
            // residual. Under a mask that omits them the same NaN means NOT
            // REQUESTED (solver/solve_result.h's IterationPayload).
            mj.event_diag = detail::DeclaredDiagnostics{};
            mj.event_rows_measured = false;
        }
        mj.event_diag_taken = false;
        if (want_vectors || want_diagnostics || want_constraints || want_sides) {
            // THE MAP, ONE DEFINITION (caller_point above): shared with the best
            // tracker, so an event and best_iterate describe a point in one arithmetic.
            CallerPoint cp = caller_point(want_diagnostics, want_constraints);
            drop_snapshot();
            if (want_vectors) {
                mj.event_x = std::move(cp.x);
                mj.event_lambda_e = std::move(cp.lambda_e);
                mj.event_lambda_i = std::move(cp.lambda_i);
            }
            if (want_vectors || want_sides) {
                mj.event_z = std::move(cp.z);
            }
            if (want_constraints) {
                mj.event_ce = std::move(cp.ce);
                mj.event_ci = std::move(cp.ci);
                mj.event_rows_measured = mj.kkt.finite;
            }
            if (want_diagnostics) {
                mj.event_diag = cp.diag;
                mj.event_diag_taken = mj.kkt.finite;
            }
        } else if (iteration_callback_) {
            // A SCALARS-ONLY CONSUMER. Nothing is snapshotted; the only work
            // here is the size check that keeps a wider mask's snapshot from
            // surviving a narrowing.
            drop_snapshot();
        } else if (snapshot_populated()) {
            // AND A SOLVE WITH NO CALLBACK COPIES NOTHING,
            // checked rather than asserted in prose. The snapshot members are
            // written at this one statement and nowhere else, so on a major
            // whose driver has no callback they must still be the empty vectors
            // MajorState default-constructed them as. Every no-callback push in
            // the whole suite runs this branch, which is what makes "a solve
            // without a callback pays nothing" a fact rather than a claim about
            // where an `if` happens to sit.
            throw std::logic_error(
                "SqpSolver::solve: the iteration event's measurement snapshot is populated on "
                "a solve with no callback installed");
        }
        mj.row.f = st.ev.f;
        mj.row.stationarity = mj.kkt.stationarity;
        mj.row.feasibility = mj.kkt.feasibility;
        mj.row.complementarity = mj.kkt.complementarity;
        mj.row.tested_stationarity = mj.kkt.stationarity;
        mj.row.tested_feasibility = mj.kkt.feasibility;
        mj.row.tested_complementarity = mj.kkt.complementarity;
        mj.row.kkt_residual = mj.kkt.residual();
        mj.row.violation_l1 = constraint_violation_l1(st.ev);
        mj.row.tr_radius = st.delta;
        mj.row.factorizations_at_point = st.out.counters.factorizations;
        mj.row_point = st.x;
        // ALSO ON A COLUMN-SCALED SOLVE: the convergence test's
        // caller-unit feasibility guard reads it, and push_history maps a history
        // row's caller-unit stationarity and feasibility from it under the column
        // layer (with or without the row layer).
        if (st.solve_scaling.active || column_units_ != nullptr) {
            mj.caller_row = caller_scale_row_measures(seam.lower(), seam.upper(), st.ev, st.x,
                                                      st.solve_scaling, column_units_);
            mj.caller_guard = true;
            if (column_units_ != nullptr) {
                mj.caller_row.stationarity = caller_unit_stationarity(
                    mj.kkt, st.x, seam.lower(), seam.upper(), opts_.common.feasibility_tol,
                    kkt_bound_tol_, st.solve_scaling.active ? st.solve_scaling.obj : 1.0,
                    *column_units_);
            }
            if (!mj.kkt.finite) {
                // The engine-scale columns are NaN here by construction
                // (evaluate_kkt's non-finite arm), and the caller-scale
                // ones say the same thing: nothing was measured at this
                // point, in either space.
                const double nan = std::numeric_limits<double>::quiet_NaN();
                mj.caller_row.feasibility = nan;
            }
        }
    };
    // THE EXPORT OF ONE HISTORY ROW, and the only way a row reaches
    // `out.history`. On a scaled solve the six scale-carrying columns are
    // mapped to the caller's units here, so that the iteration table
    // (sqp_print.cpp) and the terminal fields it sits under are ONE scale:
    // f, stationarity and complementarity divide by `sf` (each is
    // homogeneous of degree one in it -- problem_scaling.h's multiplier
    // map), the two row-aggregate columns come from the measurement, and
    // kkt_residual is re-folded from the mapped halves exactly as
    // SqpKkt::residual() folds the unmapped ones. A no-op when unscaled,
    // where it is a move onto the vector and nothing else.
    auto push_history = [&](SqpMajorRow exported) {
#ifdef HVEN_TESTING
        if (!is_restoration_sub_driver_) {
            detail::testing::SqpLadderSeam::kernel_steps.push_back(exported.kernel_step);
        }
#endif
        if (st.solve_scaling.active) {
            exported.f /= st.solve_scaling.obj;
            exported.stationarity /= st.solve_scaling.obj;
            exported.complementarity /= st.solve_scaling.obj;
            exported.feasibility = mj.caller_row.feasibility;
            exported.violation_l1 = mj.caller_row.violation_l1;
            exported.kkt_residual = std::max(exported.stationarity, exported.feasibility);
        }
        // THE COLUMN LAYER TOO (2026-12, false-opt (c)): stationarity is a per-variable
        // measure, so dividing the scaled maximum by the objective factor alone left a
        // column factor in it -- `stationarity_caller` on hs033's fired start read 0.5
        // (= d_3) where the caller's residual was 1. Each component is divided by its
        // own obj * d_j, the ceiling's measure; feasibility (rows and box) is the
        // caller-unit measure the guard reads. Complementarity stays as it is: no column
        // factor enters a row's value or a bound's price times its distance, and this export
        // reads the solve's own active set.
        if (column_units_ != nullptr) {
            exported.stationarity = mj.caller_row.stationarity;
            exported.feasibility = mj.caller_row.feasibility;
            exported.violation_l1 = mj.caller_row.violation_l1;
            exported.kkt_residual = std::max(exported.stationarity, exported.feasibility);
        }
        // I19-1, REPORT-ONLY: this row's work since the previous row, and the clock. Nothing
        // reads these back.
        exported.qp_minor_iterations_total =
            st.out.counters.qp_minor_iters - st.row_work_base_minor;
        exported.qp_factorizations_total = st.out.counters.factorizations - st.row_work_base_fact;
        exported.factorizations_delta = st.out.counters.factorizations - st.row_delta_base_fact;
        st.row_work_base_minor = st.out.counters.qp_minor_iters;
        st.row_work_base_fact = st.out.counters.factorizations;
        st.row_delta_base_fact = st.out.counters.factorizations;
        exported.t_s =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - entry_time_).count();
        // THE STREAM EQUALS `history`, IN CALLER UNITS: emitted here, after
        // the map and before the push, so `major` is this row's index in
        // the vector and all six push sites are covered by one site.
        // The record is built unconditionally: it IS `history`'s row (always on), and the
        // trace emits the same object.
        // THE RECORD IS THE POINT PLUS THE ATTEMPT THAT ENDED THERE: the attempt is the
        // previous pushed row's, and step_norm is the displacement between the two rows' points
        // over x in the caller's units (a restoration sub-solve: its x-block, in the parent's
        // column units) -- 0 after a rejected attempt, the whole phase after a hand-back.
        const SolveState::PushedRow *prev = st.prev_pushed ? &*st.prev_pushed : nullptr;
        std::optional<double> reached_norm;
        if (prev != nullptr && prev->point.size() == mj.row_point.size()) {
            const Vec *units = is_restoration_sub_driver_ ? step_limit_factors_ : column_units_;
            const Index block = is_restoration_sub_driver_ && step_limit_block_ >= 0
                                    ? std::min<Index>(step_limit_block_, mj.row_point.size())
                                    : mj.row_point.size();
            double moved = 0.0;
            for (Index j = 0; j < block; ++j) {
                double d = mj.row_point[j] - prev->point[j];
                if (units != nullptr && j < units->size()) {
                    d *= (*units)[j];
                }
                moved = std::max(moved, std::abs(d));
            }
            reached_norm = moved;
        }
        IterationRecord record = make_sqp_iteration_record(
            exported, prev != nullptr ? &prev->row : nullptr,
            prev != nullptr ? prev->mode : mj.row_qp_mode, reached_norm,
            static_cast<Index>(st.out.history.size()), trace_mode_of(opts_.qp_mode),
            is_restoration_sub_driver_ ? 1 : 0);
        if (ipqp_trace_ != nullptr) {
            emit_trace_iter(record);
        }
        // THE ITERATION EVENT, AT THE SAME SITE AND IN THE SAME UNITS:
        // after the trace emit and before the push, so the callback,
        // the `sqp.major` stream and `history` are one row, in one order, in
        // the caller's units -- and so the `rows_pushed` identity below covers
        // the callback too. `exported` is already mapped; everything else the
        // event carries was mapped at MEASURE TIME, from the point and the
        // prices this row was measured at.
        if (iteration_callback_) {
            fire_iteration_event(st, exported, mj, record);
        }
        if (st.mb.snap_row == static_cast<Index>(st.out.history.size())) {
            st.mb.snap.step_norm = record.step_norm;
            st.mb.snap.sqp = record.sqp;
            st.mb.snap.sqp->depth = 0;
        }
        // THE SECOND-ORDER COUNTERS: counted when the public record is pushed,
        // never when the row is built, so an attempt no record exposes is not counted.
        if (record.sqp && record.sqp->qp_second_order) {
            switch (*record.sqp->qp_second_order) {
            case QpSecondOrder::kCertified:
                ++st.out.counters.diagnostics.qp_second_order_certified;
                break;
            case QpSecondOrder::kConvex:
                ++st.out.counters.diagnostics.qp_second_order_convex;
                break;
            case QpSecondOrder::kIndicated:
                ++st.out.counters.diagnostics.qp_second_order_indicated;
                break;
            case QpSecondOrder::kUnverified:
                ++st.out.counters.diagnostics.qp_second_order_unverified;
                break;
            }
        }
        st.out.history.push_back(std::move(record));
        st.prev_pushed = SolveState::PushedRow{std::move(exported), mj.row_qp_mode, mj.row_point};
        ++st.rows_pushed;
        // AND NOTHING ELSE MAY PUSH: the identity is what makes
        // `rows_pushed` a reading of `history` rather than of this lambda.
        if (st.rows_pushed != static_cast<Index>(st.out.history.size())) {
            throw std::logic_error(fmt::format(
                "SqpSolver::solve: the history holds {} rows after {} pushes -- something "
                "other than push_history wrote to it, so the trace stream and the history "
                "no longer describe the same rows",
                st.out.history.size(), st.rows_pushed));
        }
        // AND NOTHING ELSE MAY FIRE THE CALLBACK, the same identity read from
        // the other side. Together with the one above it is what
        // makes "one event per history row" a checked fact rather than a claim
        // about where the call happens to sit.
        if (iteration_callback_ && st.events_fired != st.rows_pushed) {
            throw std::logic_error(fmt::format(
                "SqpSolver::solve: {} iteration events fired against {} history rows -- "
                "something other than push_history called the iteration callback",
                st.events_fired, st.rows_pushed));
        }
    };
    // THE TERMINAL RECORD: an attempt that ENDS the solve -- a subproblem failure,
    // the trust-region floor, a restoration phase that ended the solve or a refused one -- would
    // otherwise sit on no record, since a record carries the attempt that reached its point and
    // no point follows. One more record is pushed at the SAME point, exactly like a rejected
    // attempt's: state unchanged, step members = the terminating attempt (step_norm 0). Reporting
    // only: no counter moves, and the latch a callback could set on this record's event is put
    // back -- the exit and its status were decided before the record existed.
    auto end_with_attempt = [&](MajorOutcome outcome) {
        const bool interrupted = st.interrupted;
        const bool stop_return_best = st.stop_return_best;
        push_history(mj.row);
        ++st.terminal_rows;
        st.interrupted = interrupted;
        st.stop_return_best = stop_return_best;
        return outcome;
    };
    // THE NON-FINITE STEP ROLLBACK. The strategy judges a trial on f and
    // c alone, so a point whose gradient, Jacobian or Hessian is not finite can be
    // ACCEPTED and committed (YORKNET: free pipe flows landing on q = 0 exactly, where
    // the |q|^1.852 element's second derivative is infinite). Reached from the two
    // places that first see such a point -- the iterate measurement (a non-finite
    // gradient) and the subproblem guard (a non-finite H, A or g) -- and only in the
    // first major after the commit, while the snapshot it took is valid. The step is
    // then treated as REJECTED after the fact, the trust-region response to a trial the
    // model cannot be evaluated at: the previous iterate, its evaluation and its prices
    // are restored, so is the funnel width the acceptance moved, the radius the step was
    // taken under is shrunk, and the subproblem is rebuilt there. That iterate's own
    // subproblem was finite (it was solved), so nothing non-finite is ever stepped
    // from. The row this major pushes describes the abandoned point, with no subproblem
    // solved. BOUNDED: each rollback halves the radius and none is taken across the
    // floor; outside the full-step mode only. Otherwise -- no valid snapshot, the
    // floor, the mode -- the caller's exit stands.
    // `model_failed` is false where the model is finite and the solver's own code gave no
    // subproblem at the point: no evaluation error is noted.
    auto roll_back_nonfinite_step = [&](const std::string *cause = nullptr,
                                        bool model_failed = true) -> bool {
        if (!st.rollback.valid || st.full_step_funnel != nullptr ||
            rejection_hits_floor(st.rollback.delta, st.rollback.step_inf)) {
            st.rollback.valid = false;
            return false;
        }
        ++st.out.counters.nonfinite_step_rollbacks;
        // COUNTED AS A REJECTED EVALUATION, in the model's own words when
        // it threw.
        if (model_failed) {
            note_evaluation_error(st.out.evaluation_errors,
                                  (cause != nullptr ? *cause : describe_nonfinite_point(st, iter)) +
                                      "; the step to it was rolled back");
        }
        st.derivative_failure.clear();
        mj.row.qp_solved = false;
        mj.row.rolled_back = true;
        push_history(mj.row);
        st.x.swap(st.rollback.x);
        std::swap(st.ev, st.rollback.ev);
        st.lambda_e = st.rollback.lambda_e;
        st.lambda_i = st.rollback.lambda_i;
        st.prices_without_second_order = st.rollback.prices_without_second_order;
        st.delta = rejected_radius(st.rollback.delta, st.rollback.step_inf);
        st.rejections_at_iterate = st.rollback.rejections_at_iterate + 1;
        st.counted_run_at_iterate = st.rollback.counted_run_at_iterate;
        st.left_downhill = st.rollback.left_downhill;
        st.way_down_here = st.rollback.way_down_here;
        st.moved_onto_bounds = st.rollback.moved_onto_bounds;
        st.end.since = st.rollback.since_end;
        st.subproblem_is_stale = true;
        st.rollback.valid = false;
        // THE BUDGET-BEST THIS PASS RECORDED IS THE ABANDONED POINT (the budget block runs
        // before the subproblem guard): the best that stood before it is put back, so
        // kFinishBudgetBest can never hand back a point whose subproblem was refused.
        if (mj.mb_improved) {
            std::swap(st.mb, st.mb_before);
            mj.mb_improved = false;
        }
        // A REJECTED STEP NEVER MOVES THE FUNNEL: the width an h-type acceptance of the
        // abandoned step tightened is put back (no judge() has run since). A strategy
        // this driver cannot see into keeps whatever its acceptance did.
        if (auto *funnel = dynamic_cast<FunnelStrategy *>(st.strategy.get())) {
            funnel->retract_last_judgement();
        }
        // THE SEED IS KEPT: the commit made it the restored iterate's own subproblem
        // solution (x zeroed), exactly what a rejection at that iterate re-seeds from.
        return true;
    };
    measure_iterate();

    // NON-FINITE ITERATE. The model cannot be evaluated at x (or
    // returned NaN there); nothing at this point has been measured, so
    // it can be neither certified nor stepped from. Reported as
    // kNumericalError with the multipliers CLEARED -- unlike the
    // QP-failure exit below, which retains them, because there the
    // last successful subproblem's prices are still meaningful
    // evidence and here nothing is.
    //
    // THIS IS A START-POINT CONDITION, not something the iteration can
    // walk into: a trial point at which the model is non-finite
    // produces a non-finite StepContext, which funnel.h rejects
    // up front, so the driver shrinks the radius and stays where it is
    // instead of moving onto the NaN. Only an x0 the model cannot
    // evaluate (x0 itself is validated finite by the caller check
    // above) reaches here -- or an ACCEPTED trial whose GRADIENT is not
    // finite (judged on f and c alone), which the non-finite step
    // rollback above turns back into a rejection when it can.
    if (!mj.kkt.finite) {
        if (roll_back_nonfinite_step()) {
            return MajorOutcome::kContinue;
        }
        // THE STOP REASON: the start point, or an iterate no rollback
        // could turn back, with the quantity named.
        st.exit_reason =
            at_start_point(st) ? StopReason::kNonFiniteStart : StopReason::kNonFiniteIterate;
        st.exit_detail = describe_nonfinite_point(st, iter);
        st.derivative_failure.clear();
        push_history(mj.row);
        // Unless the caller's switch returns the best iterate. The objective held here was read at
        // this very point: where it exists it is reported, whatever scaling is on.
        missing_at_return_ = MissingValues{true, !std::isfinite(st.ev.f), true};
        st.out.status = SolveStatus::kNumericalError;
        st.out.x = st.x;
        detail::engine_rows(st.out).lambda_e = Vec::Zero(seam.me());
        detail::engine_rows(st.out).lambda_i = Vec::Zero(seam.mi());
        st.out.z = Vec::Zero(st.n);
        // THE ONE EXIT THAT DOES NOT ROUTE THROUGH `finish`, so the two
        // things that boundary does for a scaled solve are done here:
        // the objective is mapped back to the caller's units, and
        // the scaling report is written -- without which a scaled solve
        // would report `active == false` on this exit alone. The
        // multipliers need no map: they are cleared above, and the map of
        // zero is zero. `out.z` likewise.
        // An infinite objective is as unevaluated as a NaN one.
        st.out.f = missing_at_return_.f      ? std::numeric_limits<double>::quiet_NaN()
                   : st.solve_scaling.active ? st.ev.f / st.solve_scaling.obj
                                             : st.ev.f;
        record_scaling_report(st.out, st.solve_scaling, mj.kkt);
        // NaN, every one of them: this exit is reached exactly because
        // kkt.finite is false, and evaluate_kkt sets every residual to
        // NaN there rather than to the 0.0 a running maximum over NaN
        // entries would leave. The multipliers above are cleared for the
        // same reason this is not: a cleared multiplier is "no evidence",
        // and a zeroed residual would read as a converged one.
        record_terminal_kkt(st.out, mj.kkt);
        // No subproblem has ever been built here (this is a
        // start-point condition -- see the caller's own note above),
        // so there is no activity to attribute -- AND NO USABLE
        // HAND-OFF AT ALL. The null `probe_ev`/`probe_x` is this
        // exit's own signal to make_warm_start (its THE UNEVALUABLE
        // EXIT note): no structure probe is attempted at a point the
        // model has just reported it cannot evaluate, and the object
        // comes back COLD (valid = false, hash 0) so that a caller
        // retrying from a CORRECTED x0 gets its own point honoured
        // instead of being pinned back onto this one. The fields
        // overwritten below are still populated, for a caller that
        // wants to inspect what the failed solve stood on.
        st.out.sqp_warm_start = detail::SqpWarmAccess::wrap(make_warm_start(
            seam, /*activity=*/nullptr, st.qp,
            /*qp_built=*/st.qp_built, /*probe_ev=*/nullptr,
            /*probe_x=*/nullptr, st.delta, st.last_dual_mu, opts_.qp.primal_regularization,
            st.strategy.get(), engine_->hot_state()));
        detail::SqpWarmState &native = detail::SqpWarmAccess::mutable_state(st.out.sqp_warm_start);
        native.x = st.out.x;
        native.lambda_e = detail::engine_rows(st.out).lambda_e;
        native.lambda_i = detail::engine_rows(st.out).lambda_i;
        native.z = st.out.z;
        if (st.solve_scaling.active) {
            // THE SAME DROP `finish` APPLIES, so this exit's object is
            // symmetric with every other one a scaled solve emits.
            // Nothing downstream reads these fields off a
            // COLD object today -- `valid` is false here by construction --
            // but "benign because a consumer happens not to look" is not a
            // reason to leave scaled-space state sitting in a field whose
            // contract says caller-scale, and a future consumer that
            // inspects a failed solve's object would find it.
            drop_scaled_space_state(native);
        }
        // ASSEMBLED, AND THE CALLER TAKES IT FROM HERE: the terminal
        // exactly-once check and the move of `st.out` are the caller's, which
        // is what keeps this the one exit that bypasses `finish`.
        return MajorOutcome::kFinishManual;
    }

    // THE FUNNEL IS SEEDED FROM THE FIRST MEASURABLE ITERATE, i.e.
    // here rather than before the loop: reset() rejects a non-finite
    // h0 (funnel.h), and whether h(x0) is finite is exactly
    // what the check above has just decided.
    if (!st.funnel_started) {
        st.strategy->reset(mj.row.violation_l1);
        // kWarm INGEST: re-base the funnel from the PRIOR solve's own
        // width rather than leaving it at Eq. (9)'s absolute floor,
        // reusing the SAME Eq.-13-style blend resume_from_restoration
        // already implements for the restoration-resume case
        // (funnel.h; the restoration resume's floor, admit_restored_point,
        // is not applied here) -- warm. funnel_width stands in for "the
        // funnel's own remembered width" and this row's own h0
        // (violation_l1) stands in for "the point being re-entered at",
        // both being simultaneously the FIRST reading this solve ever
        // takes. warm.funnel_width is CLAMPED BELOW by kappa_bar * h0
        // first -- Eq. (9)'s own floor term, applied to the CURRENT
        // problem's own h0 -- so a stale or optimistic prior width can
        // never leave the funnel tighter than fresh evidence at this x
        // would justify. warm.funnel_width < 0 is sqp_warm_state.h's own
        // "never populated" sentinel and is skipped, exactly like an
        // absent qp_working_set is above. `warm_state_ingest`: a funnel
        // width is measured in the units of h(x) on the problem it was
        // recorded on -- mesh_transfer.h's section 4 declines to
        // transfer one for exactly that reason -- so a seeded object may
        // not re-base this solve's funnel and the Eq.-(9) seed at its
        // own first h0 stands, as on a cold solve.
        if (st.warm_state_ingest && warm.funnel_width >= 0.0) {
            if (auto *funnel = dynamic_cast<FunnelStrategy *>(st.strategy.get())) {
                const double floor = kFunnelKappaBar * mj.row.violation_l1;
                funnel->resume_from_restoration(std::max(warm.funnel_width, floor));
            }
        }
        // FULL-STEP-FIRST: the three engagement conditions, checked
        // exactly here because this is the first point at which the
        // funnel exists (begin_full_step requires it -- its exit
        // re-bases a width) and the first at which the iterate is known
        // measurable. AFTER the width re-basing above, so the mode is
        // armed over the width the ingest chose. See this header's
        // FULL-STEP-FIRST WARM RULE note. `warm_state_ingest`: the
        // Kungurtsev-Diehl full-step-first rule's justification is the
        // local convergence of a warm start ON THE SAME PROBLEM, which
        // is precisely the claim a seeded object cannot make, so the
        // window is never armed from kSeeded.
        if (st.warm_state_ingest && opts_.advanced.warm_full_step) {
            if (auto *funnel = dynamic_cast<FunnelStrategy *>(st.strategy.get())) {
                funnel->begin_full_step();
                st.full_step_funnel = funnel;
            }
        }
        st.funnel_started = true;
    }

    // THE FULL-STEP WATCHDOG. Placed BEFORE the convergence
    // test so that a restored iterate is the one this pass records,
    // tests and steps from -- and placed AFTER the non-finite exit so
    // `kkt` is known measurable (the mode never steps onto a
    // non-finite point: funnel.h's judge() still rejects such a
    // trial while the mode is armed). It runs on the ENGAGING pass
    // too, which is how the warm start point itself becomes the first
    // "best iterate".
    if (st.full_step_funnel != nullptr) {
        // THE RANKING IS max(stationarity, feasibility, complementarity):
        // the watchdog must rank iterates by exactly the quantities the
        // CONVERGENCE TEST gates on (just below), all three. A
        // ranking that left one out could prefer an iterate the convergence
        // test rates WORSE, i.e. restore away from the point this solve is
        // closest to certifying -- which is the one thing the restore exists
        // not to do.
        const double residual = std::max(mj.kkt.residual(), mj.kkt.complementarity);
        if (residual < st.fs.best_residual) {
            st.fs.best_residual = residual;
            st.fs.best_x = st.x;
            st.fs.best_lambda_e = st.lambda_e;
            st.fs.best_lambda_i = st.lambda_i;
            st.fs.best_ev = st.ev; // a COPY; no model evaluation
            st.fs.majors_since_best = 0;
            st.fs.growth_in_a_row = 0;
        } else {
            ++st.fs.majors_since_best;
            // STRICT growth only: a major that repeats the same
            // residual (the routed-QP-failure shape, where the iterate
            // did not move at all) is a STALL, not a divergence, and
            // is caught by the window instead.
            st.fs.growth_in_a_row = residual > st.fs.prev_residual ? st.fs.growth_in_a_row + 1 : 0;
        }
        st.fs.prev_residual = residual;

        if (st.fs.growth_in_a_row >= kWarmResidualGrowthMax ||
            st.fs.majors_since_best >= kWarmFullStepWindow) {
            // RESTORE THE BEST ITERATE, then hand the solve back to
            // ordinary funnel globalization AT THAT POINT. The order
            // is the restoration resume's order, and for the same
            // reasons -- see that path and the header note.
            st.x = std::move(st.fs.best_x);
            st.lambda_e = std::move(st.fs.best_lambda_e);
            st.lambda_i = std::move(st.fs.best_lambda_i);
            st.ev = std::move(st.fs.best_ev);
            st.derivative_failure.clear(); // a bundle that was the iterate's before
            st.rollback.valid = false;     // the iterate moved by other means than a commit
            st.way_down_here = false;
            mj.kkt = measure_kkt(seam, st.ev, st.x, st.lambda_e, st.lambda_i);
            measure_iterate();
            // KLV Eq. (13) re-basing, which ALSO clears the strategy's
            // own mode flag (funnel.h). Both flags fall
            // together; nothing re-enters the mode.
            //
            // CLAMPED FROM ABOVE BY THE CURRENT WIDTH. Eq. (13) gives
            // tau_+ = (1-kappa)h + kappa*tau,
            // which is <= tau IFF h <= tau -- so an UNCLAMPED re-base
            // at a restored point lying outside its own funnel would
            // WIDEN it, and the monotonically non-increasing width is
            // exactly what KLV Thm. 1 case 1 sums. Neither of the
            // other two callers of this hook does what is needed here:
            // the restoration resume does NOT keep the width from
            // growing -- it ends a restoration phase and deliberately
            // puts the resumed point inside its funnel, flooring the
            // width at h_restored afterwards (admit_restored_point),
            // which widens it whenever h_restored is above the
            // re-based width (its feasible resume hands back
            // h_restored <= (rows) * feas_tol, so any growth there is
            // to at most that; its sufficient-reduction resume can
            // hand back h_restored above feas_tol and above the
            // width); and the kWarm ingest clamps its argument from
            // BELOW because there the argument is a remembered WIDTH
            // rather than an h. The watchdog ends no restoration
            // phase, so its re-base must keep the width monotone.
            // THE CLAMP KEEPS THE WIDTH, NOT MEMBERSHIP: a restored
            // point with h above the width re-bases to the width
            // exactly and stays OUTSIDE the funnel; the next judged
            // step must bring h under it (no floor here: it would
            // widen, which is what this clamp refuses). The
            // watchdog's argument is a genuine h at a point chosen by
            // ||KKT||inf ALONE, and nothing about that choice bounds
            // its l1 violation -- residual() is an inf-norm measure,
            // so on a model with many rows an iterate can be the best
            // by residual and still carry h above the width.
            //
            // THE CLAMP LIVES HERE AND NOT IN THE HOOK, deliberately:
            // funnel.h states that Eq. (13) is transcribed
            // UNCONDITIONALLY there so that a caller resuming from
            // outside its own funnel is reported rather than hidden.
            // This is that caller taking responsibility for its own
            // argument.
            //
            // IT DOES BIND, RARELY, AND IS PINNED. A sweep of 3240
            // (problem, radius, dual poison, warm-x) combinations over
            // all 27 shipped HS problems produced 330 watchdog
            // restores, of which 6 -- on 3 distinct fixtures -- had
            // h_best above the width. Rare because after any warm
            // ingest tau >= kFunnelTauBar/2 = 50, so binding needs an
            // iterate that is simultaneously the BEST by inf-norm
            // residual and carrying an l1 violation above 50.
            // tests/warmstart/test_warm_start.cpp's WatchdogRebaseNeverWidens-
            // TheFunnel is one of the three, measured at h_best = 330
            // against a width of 65.6 (an unclamped re-base there
            // widens to 198).
            st.strategy->resume_from_restoration(
                std::min(mj.row.violation_l1, st.full_step_funnel->width()));
            st.full_step_funnel = nullptr;
            st.asked.clear();
            st.x_stood = false;
            st.rejections_at_iterate = 0;
            st.counted_run_at_iterate = 0;
            // The iterate moved (or, on the stall exit, may not have
            // -- either way the subproblem in hand was built at some
            // other point or at some other multipliers, so it is
            // stale).
            st.subproblem_is_stale = true;
            // THE SEED IS KEPT, unlike the restoration resume's (which
            // drops it because it belongs to a DIFFERENT engine and a
            // different problem). Here it is this engine's own, and it
            // carries an ACTIVE-SET GUESS and nothing else -- seed.x
            // is always zeroed (WARM SEEDING) -- so a guess taken at
            // the abandoned iterate is exactly as admissible as the
            // guess every accepted step passes forward. walk_engine.h's
            // WINDOW-CONSISTENCY RULE drops whatever no longer fits.
            //
            // `delta` IS ALSO KEPT, and this is the second deliberate
            // difference from the restoration resume (which sets it to
            // restoration_restart_radius()). That reset exists because
            // a restoration is ENTERED from a collapsed radius -- the
            // floor route arrives with Delta at trust_region_min by definition,
            // and that number is evidence about a model the phase is
            // no longer solving. NONE OF THAT APPLIES HERE: under the
            // mode the radius is never shrunk by a rejection (there are
            // none), so what the watchdog is holding is the ingested
            // warm radius, possibly grown -- [KD]'s carried-over
            // globalization state, which is the thing the rule exists
            // to keep rather than re-derive. It is also the radius the
            // BEST iterate's own subproblem was solved at whenever the
            // mode never grew it, which is the common case. The funnel
            // takes over from there and shrinks it on its own evidence,
            // as it does everywhere else.
            ++st.out.counters.watchdog_restores;
            // Label THIS row -- the one `measure_iterate()` just
            // re-took above, so `row` already describes the restored
            // point -- as the one the watchdog rebased. See
            // SqpMajorRow::watchdog_restored's own note for why the
            // history needs this at all.
            mj.row.watchdog_restored = true;
        }
    }

    // BUDGETED MODE's best-iterate tracking (see the declaration note
    // above for the ordering and sqp_solver_types.h's
    // CommonOptions::return_best for the full contract). Runs on EVERY
    // measured pass, AFTER the full-step watchdog above -- so if this
    // pass just restored an earlier point, the candidate considered
    // here is that restored point, exactly the one `row` now
    // describes and the one about to be pushed to history below,
    // never the abandoned pre-restore point (which leaves no row of
    // its own on that path -- see the watchdog block's own note).
    // ARMED by the option, an installed
    // callback or a stop token that can fire, on the caller's own solve only: a
    // restoration sub-solve never tracks, so the best is always a caller-space
    // iterate of the parent. Tracking copies; it never steers.
    // THE RESTORATION SUB-DRIVER HAS ITS OWN ORDER: the lowest PARENT
    // violation among the phase's feasible iterates, strictly below the phase start's. The
    // first measured pass is the start; it only sets the incumbent, so a phase that never
    // improves on it hands back its last point, never its entry. The incumbent is kept
    // whether or not the hand-back is armed: the stall window reads it too.
    bool resto_better = false;
    if (restoration_wrapper_ != nullptr) {
        const double parent_h =
            restoration_wrapper_->original_violation_l1(st.x, st.ev.ce, st.ev.ci);
        Vec ce, ci;
        restoration_wrapper_original_rows(st, ce, ci);
        const double miss = largest_miss(ce, ci); // NaN is never the least
        if (miss < least_point_.miss && st.x.allFinite()) {
            const Index nx = restoration_wrapper_->original_x(st.x).size();
            least_point_ = {miss, st.x.head(nx), st.lambda_e, st.lambda_i,
                            Vec(mj.kkt.z.head(std::min(nx, mj.kkt.z.size())))};
        }
        if (std::isnan(st.resto_best_parent_h)) {
            st.resto_best_parent_h = parent_h;
        } else if (detail::restoration_best_improves(mj.kkt.feasibility, parent_h,
                                                     st.resto_best_parent_h,
                                                     opts_.common.feasibility_tol)) {
            resto_better = true;
#ifdef HVEN_TESTING
            // THE CAPTURE LIMIT: past it the order keeps its incumbent,
            // so a later, lower iterate is the phase's last point but not its best.
            using detail::testing::SqpLadderSeam;
            if (SqpLadderSeam::restoration_capture_limit > 0 &&
                SqpLadderSeam::restoration_captures >= SqpLadderSeam::restoration_capture_limit) {
                resto_better = false;
            } else {
                ++SqpLadderSeam::restoration_captures;
            }
#endif
            if (resto_better) {
                st.resto_best_parent_h = parent_h;
            }
        }
        // THE STALL WINDOW reads this pass's parent h, phase-feasible or not:
        // it is the original rows' violation at x whatever the slacks carry, so a phase whose
        // walk-tolerance iterates are not yet capturable still shows its progress. The window
        // keeps the running minimum.
        if (restoration_stall_ != nullptr) {
            st.resto_stalled = restoration_stall_->observe(
                restoration_stall_offset_ +
                    detail::restoration_work(st.out.counters, kernel_alone(st)),
                parent_h);
        }
    }
    if (st.best_armed) {
        bool better = false;
        if (restoration_wrapper_ != nullptr) {
            better = resto_better;
        } else {
            better = detail::best_improves(mj.caller_violation(), mj.row.f, st.mb.h, st.mb.f,
                                           opts_.common.feasibility_tol);
        }
        if (better) {
            // The pre-update best is kept (swap), every field of `mb` is rewritten below.
            std::swap(st.mb, st.mb_before);
            mj.mb_improved = true;
            st.mb.h = mj.caller_violation();
            st.mb.f = mj.row.f;
            st.mb.x = st.x;
            st.mb.lambda_e = st.lambda_e;
            st.mb.lambda_i = st.lambda_i;
            st.mb.kkt = mj.kkt;
            // AT THE MOMENT OF THE CAPTURE, from the evaluation this pass
            // measured `mj.kkt` from -- which is `st.ev`, at `st.x`, the point
            // just recorded above. The budget-best exit returns this point
            // rather than the last one, so its diagnostics have to be taken
            // here or not at all. No model call.
            st.mb.diag =
                stash_declared_diagnostics(st.ev, mj.kkt, st.x, st.lambda_i, seam.lower(),
                                           seam.upper(), true, opts_.common.feasibility_tol);
            // best_iterate's own copy, in the caller's space. Its
            // step_norm is the step taken FROM the point, known when the row is
            // pushed; push_history fills it by `snap_row`. MEASURED AT THE PRICES IT
            // EXPORTS: the swept ones, as attach_best_iterate exports
            // them; where the sweep moves no price those are the event's prices and
            // the event's stored measurement of this point is carried.
            CallerPoint cp =
                caller_point(true, false, true, mj.event_diag_taken ? &mj.event_diag : nullptr);
            IterationSnapshot &snap = st.mb.snap;
            snap = IterationSnapshot{};
            snap.iteration = static_cast<Index>(st.out.history.size());
            snap.f = st.solve_scaling.active ? mj.row.f / st.solve_scaling.obj : mj.row.f;
            snap.stationarity = cp.diag.stationarity;
            snap.feasibility =
                detail::combine_feasibility(cp.diag.feasibility_e, cp.diag.feasibility_i);
            snap.complementarity = cp.diag.complementarity;
            // Completed from the row when it is pushed (sqp_iteration_info).
            snap.sqp = SqpIterationInfo{};
            snap.sqp->trust_radius = mj.row.tr_radius;
            snap.x = std::move(cp.x);
            snap.z = std::move(cp.z);
            snap.elapsed_seconds =
                std::chrono::duration<double>(std::chrono::steady_clock::now() - entry_time_)
                    .count();
            st.mb.rows_lambda_e = std::move(cp.lambda_e);
            st.mb.rows_lambda_i = std::move(cp.lambda_i);
            st.mb.rows_ce = std::move(cp.ce);
            st.mb.rows_ci = std::move(cp.ci);
            st.mb.snap_row = snap.iteration;
            st.mb.snap_valid = true;
        }
    }

    // THE BUDGET IS SHARED WITH THE RESTORATION PHASE (sqp_solver_types.h's
    // SqpOptions note): max_iter bounds subproblems solved across
    // BOTH, so majors already spent restoring are not available here.
    //
    // THE THIRD CONJUNCT, NLP COMPLEMENTARITY max_j |lambda_i(j)| max(0, -cI_j(x)) (one-sided
    // since v0.2.2: a violated row's price is not charged; the violation is feasibility's), IS
    // ARMED ON EVERY MAJOR. It used to be armed only while the
    // multipliers were the ingested ones or carried across a failed
    // subproblem's own step, on the argument that a QP-priced lambda_i makes
    // |lambda_i(j) cI_j| = O(||lambda_i|| ||p||). That argument presumes the
    // subproblem's own complementarity is exact, and the walk does not certify
    // it: its KKT-point test reads only the violated side of a working
    // inequality row, so a row STRICTLY SLACK at the iterate can carry a
    // positive price and a zero step (reproducer and measurements:
    // docs/notes/data/2026-10-m7-wx-r1/). Stationarity and feasibility are then
    // both met at a point that is
    // not a KKT point. The tolerance is kkt_tol, absolute, as for stationarity.
    const detail::FeasibilityGates feasibility_gates = mj.feasibility_gates();
    //
    // THE FOURTH CONJUNCT, DUAL FEASIBILITY (always on). Bound prices
    // are model-implied and their sign is already inside `stationarity`; an INEQUALITY price enters
    // grad L unsigned, so a wrong-signed lambda_i can cancel the objective gradient at an active
    // row and pass the three conjuncts above at a point that is not a KKT point. It is read in the
    // stationarity measure's units (SqpKkt::dual_sign) against the same optimality_tol.
    // (convergence_conjuncts: the four, shared with read_test.)
    mj.converged = convergence_conjuncts(mj.kkt, feasibility_gates);
    const bool stood_still = std::exchange(st.stepped_zero, false) &&
                             st.lambda_e == st.zero_step_lambda_e &&
                             st.lambda_i == st.zero_step_lambda_i;
    if (mj.converged && restoration_wrapper_ != nullptr && !stood_still &&
        !phase_may_end_here(st, seam)) {
        mj.converged = false;
    }
    // A PHASE JUDGED BY THE VIOLATION ENDS AT A FEASIBLE POINT (restoration.h): there is nothing
    // left to restore, whatever the multipliers in hand say.
    if (phase_judged_by_violation_ &&
        detail::restoration_phase_restored(
            restoration_wrapper_->original_violation_l1(st.x, st.ev.ce, st.ev.ci),
            opts_.common.feasibility_tol)) {
        mj.converged = true;
    }
    const auto see_lower_point = [&] {
        if (st.end.kept && !st.end.open) {
            st.end.since.lower_point =
                st.end.since.lower_point ||
                (mj.feasibility_gates().within(opts_.common.feasibility_tol) &&
                 detail::may_leave_again(st.ev.f, *st.end.left));
        }
    };
    see_lower_point();
    if (st.end.kept && !st.end.open) {
        SolveState::EndCheck::Since &since = st.end.since;
        since.falling = st.ev.f < since.least_f;
        since.least_f = std::min(since.least_f, st.ev.f);
    }
    // THE CALLER-UNIT FEASIBILITY GUARD. On a scaled solve the test
    // above reads the ENGINE's residuals: a row shrunk by its factor s_j < 1 passes
    // at |c_j| <= feas_tol / s_j, and a box violation is read in units of d_j. A
    // kOptimal must be feasible for the problem the CALLER posed, so the same
    // tolerance is required of the caller-unit measure too, and a refusal keeps the
    // solve iterating (it ends kOptimal at a point that passes both, or at the cap).
    // Stationarity and complementarity are held to it below.
    // Unscaled solves never enter: the identity is untouched.
    if (mj.converged && (st.solve_scaling.active || column_units_ != nullptr) &&
        !feasibility_gates.caller_within(opts_.common.feasibility_tol)) {
        mj.converged = false;
        mj.refused_by_row = true;
        ++st.out.counters.scaled_convergence_refusals;
        emit_note(MessageKind::kScaledConvergenceRefused, iter);
    }
    // THE CALLER-UNIT STATIONARITY GUARD
    // (docs/notes/2026-12-caller-stationarity-guard.md) AND COMPLEMENTARITY (v0.2.2), on every
    // scaled solve. The objective factor multiplies every stationarity and complementarity
    // reading and a column factor each stationarity component, so a small objective factor, or
    // a factor read where its column nearly vanishes, can pass the scaled test at a point whose
    // caller-unit grad L or complementarity is O(1). Each stationarity component must be
    // <= optimality_tol in the caller's units, as on an unscaled solve
    // (detail::caller_stationarity_guard, unit column factors when no column is scaled), and so
    // must the one-sided complementarity over the objective factor (caller_optimal_verdict).
    // Unscaled solves never enter.
    //
    // A REFUSAL MAKES PROGRESS OR ENDS. First the multiplier polish: the prices
    // re-estimated by least squares at the same x in the guard's own weights
    // (detail::polish_stationarity_multipliers), re-measured from scratch and adopted only
    // when the convergence test and both caller-unit tests pass at them -- the scaled iteration
    // resolves each engine component only to an absolute floor, so a price whose component
    // the scaling made small is left inaccurate by exactly what the guard reads. Otherwise
    // the major is refused and the solve iterates on; a window of refusals in which x has
    // stopped (to rounding level) and the refusing measure stops falling ends the solve
    // kStalled (kCallerStationarityStalled, its detail naming the measure; detail::RefusalWindow).
    // The polish factorizes, so it is polled against max_factorizations first and charged to
    // `factorizations`.
    if (mj.converged && caller_units_differ(st)) {
        const double objf = st.solve_scaling.active ? st.solve_scaling.obj : 1.0;
        Vec ones;
        const Vec &d = column_factors_or_ones(column_units_, st.n, ones);
        const detail::CallerOptimalVerdict verdict = caller_optimal_verdict(
            st, seam, st.ev, st.x, mj.kkt, st.lambda_e, st.lambda_i, opts_.common.optimality_tol);
        if (!verdict.accepted()) {
            bool adopted = false;
            // At or over CommonOptions::max_factorizations no polish is attempted and the refusal
            // stands (the exit below then ends the solve kWorkLimit).
            // A refusal by complementarity alone is not polished: the polish is a least-squares
            // fit on stationarity and cannot cure it, so it would only spend a factorization.
            // Nor is it taken again at the same x and prices, bit for bit: it would give the same.
            const bool polish_allowed =
                !verdict.stationarity.accepted &&
                (!opts_.common.max_factorizations ||
                 st.out.counters.factorizations < *opts_.common.max_factorizations) &&
                !(detail::same_bits(st.x, st.polish_x) &&
                  detail::same_bits(st.lambda_e, st.polish_lambda_e) &&
                  detail::same_bits(st.lambda_i, st.polish_lambda_i));
            std::optional<std::pair<Vec, Vec>> polished;
            if (polish_allowed) {
                st.polish_x = st.x;
                st.polish_lambda_e = st.lambda_e;
                st.polish_lambda_i = st.lambda_i;
                ++st.out.counters.diagnostics.stationarity_polishes;
                polished = estimate_prices(st, mj.kkt, seam);
            }
            if (polished) {
                const SqpKkt k = measure_kkt(seam, st.ev, st.x, polished->first, polished->second);
                // The shared convergence test at the polished prices; the gates object is built
                // from the re-measured engine feasibility and the major's own caller-unit gate,
                // so engine_within is the comparison k.feasibility <= feasibility_tol.
                const detail::FeasibilityGates polished_gates{
                    k.feasibility, mj.caller_row.feasibility, mj.caller_guard};
                if (convergence_conjuncts(k, polished_gates) &&
                    caller_optimal_verdict(st, seam, st.ev, st.x, k, polished->first,
                                           polished->second, opts_.common.optimality_tol)
                        .accepted()) {
                    st.lambda_e = polished->first;
                    st.lambda_i = polished->second;
                    st.prices_without_second_order = false;
                    mj.kkt = k;
                    measure_iterate();
                    ++st.out.counters.diagnostics.stationarity_polish_adoptions;
                    adopted = true;
                }
            }
            if (!adopted) {
                mj.converged = false;
                mj.caller_refused = true;
                ++st.out.counters.scaled_convergence_refusals;
                emit_note(MessageKind::kScaledConvergenceRefused, iter);
                // THE STASIS RULE (RefusalWindow): the stall exit fires only on a window of
                // refused majors that left x unchanged to rounding level AND whose refusing
                // measure has not fallen by kRefusalStallFactor. An iterate still moving is
                // making progress the measure may not show yet; it restarts the window.
                if (st.guard_window.refuse(verdict.refusal_measure(), st.x)) {
                    st.guard_stalled = true;
                    st.guard_stall_stationarity = !verdict.stationarity.accepted;
                    st.guard_stall_complementarity = !verdict.complementarity_accepted;
                    caller_guard_acceptable_ =
                        detail::caller_stationarity_guard(
                            mj.kkt, st.ev, st.lambda_e, st.lambda_i, st.x, seam.lower(),
                            seam.upper(), opts_.common.feasibility_tol, kkt_bound_tol_, objf, d,
                            detail::effective_acceptable_tolerances(opts_)
                                .acceptable_stationarity_tol)
                            .accepted;
                }
            }
        }
    }
    // THE CALLER'S PROBE BUDGET (the 4-argument solve()'s own note
    // has the contract). Evaluated HERE, beside the max_iter test and
    // after `converged` is already known, which is what gives the
    // budget its two defining properties: it never costs an answer
    // already found (converged wins in the disjunction below), and it
    // never buys another major (this pass has not built a subproblem
    // yet).
    const auto minors_spent = [&] {
        return budget.max_minor_iterations &&
               st.out.counters.qp_minor_iters + st.ssn_budget_charge + st.ipqp_budget_charge >=
                   *budget.max_minor_iterations;
    };
    const bool probe_exhausted = !mj.converged && minors_spent();
    // THE WORK AND TIME CEILINGS (CommonOptions), on the probe budget's terms:
    // never costing an answer already found, never buying another major. Both
    // are empty by default, and an empty limit reads nothing.
    const auto work_spent = [&] {
        return opts_.common.max_factorizations &&
               st.out.counters.factorizations >= *opts_.common.max_factorizations;
    };
    const bool work_exhausted = !mj.converged && work_spent();
    // THE RESTORATION PHASE'S STALL, on the sub-driver only: a work limit of
    // the phase's own, labelled for the parent by `restoration_stall_fired_`. The caller's
    // ceiling wins the label when both hold.
    const bool stall_exhausted = !mj.converged && !work_exhausted && st.resto_stalled;
    const auto time_spent = [&] {
        return opts_.common.time_limit_seconds &&
               std::chrono::duration<double>(std::chrono::steady_clock::now() -
                                             st.limit_clock_start)
                       .count() >= *opts_.common.time_limit_seconds;
    };
    const bool time_exhausted = !mj.converged && time_spent();
    // THE EFFECTIVE MAJOR CAP, not opts_.max_iter. One of the
    // THREE sites that must read it -- the other two are in enter_restoration,
    // and a sweep that reaches only some of them lets a capped solve enter
    // restoration it has no budget for.
    // THE LATCH JOINS THE CONJUNCTION, and this is the whole of
    // "the stop is honoured before the next build_subproblem": this test
    // already sits above the rebuild below, so an interrupt reaches the
    // ORDINARY terminal exit at the CURRENT iterate without a subproblem being
    // solved for it. `history.size() == major_iters + 1` therefore holds on an
    // interrupted solve exactly as it does on a capped one.
    // THE STOP TOKEN (SolveBudget::stop) joins it on the latch's
    // terms: never costing an answer already found, never buying another major.
    // A default token is a null test; a callback stop already latched wins the
    // label.
    const bool token_stop = !mj.converged && !st.interrupted && budget.stop.stop_requested();
    // THE STOP EXIT: the one exit of a major a stop ended, at the exit test
    // below or on an abandoned subproblem. `token` selects kStopRequested over
    // kCallbackStop. READ BEFORE THIS ROW'S OWN EVENT FIRES: a kStop returned on the
    // terminal row is a no-op, the exit and the verdict were already decided.
    const auto stop_exit = [&](bool token) {
        mj.interrupted_exit = true;
        mj.token_exit = token;
        push_history(mj.row);
        return MajorOutcome::kFinishCurrent;
    };
    // THE GUARD'S STALL ends the solve on the limits' terms: never costing an answer
    // already found, never buying another major.
    const bool guard_stall_exhausted = !mj.converged && st.guard_stalled;
    // THE MOVE ONTO THE BOUNDS, after the work limits are polled: where only the bounds' price
    // times distance keeps x from passing, the variables it charges are moved onto their sides
    // and the whole test decides there. It costs one evaluation and no major.
    if (!mj.converged && !st.interrupted && !token_stop && !probe_exhausted && !work_exhausted &&
        !stall_exhausted && !time_exhausted && !guard_stall_exhausted &&
        iter + st.out.counters.restoration_iters < st.eff_max_iter &&
        try_move_onto_bounds(st, mj, seam)) {
        measure_iterate();
        see_lower_point(); // x is another one
        mj.converged = true;
    }
    // x stands after an unjudged step: the prices are estimated again, once.
    if (!mj.converged && !st.interrupted && !token_stop && !probe_exhausted && !work_exhausted &&
        !stall_exhausted && !time_exhausted && !guard_stall_exhausted &&
        iter + st.out.counters.restoration_iters < st.eff_max_iter && st.x_stood &&
        fit_standing_prices(st, mj, seam)) {
        measure_iterate();
        mj.converged = true;
    }
    // THE CHECK AT THE END (ask_at_end) comes before the exit. It buys a subproblem, so a limit
    // that is reached and a stop that is pending are read although the test has passed, and the end
    // stands without it. As long as no step was accepted from the end the test passes here again.
    // Where no end is checked, a way down that is known is asked for all the same, in a smaller
    // region (SolveState::way_down_here); without that the solve ends here.
    const auto may_ask = [&] {
        return !st.interrupted && !budget.stop.stop_requested() && !minors_spent() &&
               !work_spent() && !time_spent() &&
               iter + st.out.counters.restoration_iters < st.eff_max_iter;
    };
    if (mj.converged && end_is_checked(st)) {
        kernel_counts_.end.word =
            st.end.open ? detail::EndWord::kWayDownLeft : detail::EndWord::kNotVerified;
        mj.end_check = !(st.end.open && st.end.at_floor) && may_ask();
    } else if (mj.converged && st.way_down_here && !shrink_hits_floor(st.delta) && may_ask()) {
        mj.converged = false;
        mj.passed_before_asking = true;
    }
    if ((mj.converged && !mj.end_check) || st.interrupted || token_stop || probe_exhausted ||
        work_exhausted || stall_exhausted || time_exhausted || guard_stall_exhausted ||
        iter + st.out.counters.restoration_iters >= st.eff_max_iter) {
        if ((st.interrupted || token_stop) && !mj.converged) {
            return stop_exit(token_stop);
        }
        mj.interrupted_exit = false;
        mj.token_exit = false;
        push_history(mj.row);
        if (probe_exhausted) {
            // The one field that tells this exit apart from an
            // ordinary max_iter one. Set BEFORE finish() so it
            // reaches the returned counters and the ledger record.
            st.out.counters.diagnostics.probe_budget_stops = 1;
        }
        // THE LIMIT LABEL. A probe-budget or factorization stop is a WORK limit,
        // a deadline stop a TIME limit; precedence converged > interrupted >
        // work > time > cap. The point returned is the current iterate either way.
        if (!mj.converged) {
            if (probe_exhausted || work_exhausted) {
                st.limit_exit = SolveStatus::kWorkLimit;
            } else if (stall_exhausted) {
                st.limit_exit = SolveStatus::kWorkLimit;
                restoration_stall_fired_ = true;
            } else if (time_exhausted) {
                st.limit_exit = SolveStatus::kTimeLimit;
            } else if (guard_stall_exhausted) {
                st.limit_exit = SolveStatus::kStalled;
            }
        }
        // `!probe_exhausted`: a probe-budget stop takes the ORDINARY
        // kIterationLimit exit below even under budgeted mode, because the
        // two budgets promise opposite things -- see the 4-argument
        // solve()'s note, part 4.
        // `!mj.interrupted_exit` joins the guard for the reason the probe
        // budget's `!probe_exhausted` is there: an interrupt is a stop at the
        // CURRENT point, and common.return_best's best-by-(h, f) substitution would
        // hand back a different iterate than the one the caller stopped on.
        // Design section 2.5's precedence, in one expression:
        // converged > interrupted > probe-exhausted > cap.
        // WIDENED from the iteration cap to the work and time limits: the limit
        // status decides, by the shared rule. A probe-budget stop is not one (above).
        // `st.mb.snap_valid`: the restoration order may have captured nothing,
        // and the phase then hands back its last point. The shared order captures the first
        // measured pass, so on every other driver the conjunct is true here.
        // `!guard_stall_exhausted`: the guard's stall reports the point the scaled test
        // passed at, the one its caller-unit verdict is about.
        if (!mj.converged && !probe_exhausted && !guard_stall_exhausted && st.mb.snap_valid &&
            detail::return_best_applies(opts_.common.return_best,
                                        st.limit_exit != SolveStatus::kOptimal
                                            ? st.limit_exit
                                            : SolveStatus::kIterationLimit)) {
            // BUDGETED MODE: the caller reports the best-by-(h, f) iterate
            // rather than the last one, and computes `best_is_current` from
            // `mj.row` and `st.mb` -- both of which this major has finished
            // writing -- before it runs the terminal check.
            return MajorOutcome::kFinishBudgetBest;
        }
        // The ORDINARY terminal exit; `mj.converged` is what tells the caller
        // whether it is kOptimal or kIterationLimit, and it is preserved on the
        // bundle for exactly that read.
        return MajorOutcome::kFinishCurrent;
    }
    // A SUBPROBLEM ABANDONED ON A STOP: the token was requested after the
    // exit test, while the subproblem was built or solved (main or elastic), before any
    // trial. The row the exit test above would have pushed for x_k is pushed (qp_solved
    // false, the configured mode's), its event fires, and the solve returns x_k. The
    // abandoned work stays in the aggregates; the major it did not complete is not counted
    // (`counted`: the fold below already counted it). Armed solves only.
    std::optional<SqpMajorRow> row_at_xk;
    if (qp_stop_ != nullptr) [[unlikely]] {
        row_at_xk = mj.row;
    }
    const auto abandon_stopped_qp = [&](bool counted) {
        st.out.counters.major_iters = iter;
        if (counted && st.full_step_funnel != nullptr) {
            --st.out.counters.diagnostics.full_step_majors;
        }
        mj.row = *row_at_xk;
        mj.row_qp_mode = trace_mode_of(opts_.qp_mode);
        return stop_exit(!st.interrupted);
    };
    // The end stands: the exit above, with what the check knows.
    const auto end_stands = [&](detail::EndWord word) {
        if (!st.end.open) {
            kernel_counts_.end.word = word;
            put_back_end(st, mj, std::move(*st.end.here));
            st.end.here.reset();
        }
        push_history(mj.row);
        return MajorOutcome::kFinishCurrent;
    };
    if (mj.end_check && !st.end.open) {
        keep_end(st, mj);
    }
    // REBUILT ONLY WHEN THE ITERATE MOVED. A rejection re-solves this
    // very object -- same H/g bytes, so the engine's hot-start reuse
    // key survives the retry (see WARM SEEDING) and no eval_hess is
    // paid for it.
    // A TRUST-REGION SHRINK-RETRY IS EXACTLY A PASS THAT DID NOT REBUILD:
    // same H/g bytes, smaller `delta`. The carry rule makes it a
    // warm restart rather than a fresh subproblem, so the tier re-enters
    // with the previous attempt's state and the retry charges nothing to
    // the section 6.1 ladder.
    const bool tr_shrink_retry = !st.subproblem_is_stale;
    if (st.subproblem_is_stale && st.eqb.on && st.eqb.refuse_pending) {
        refuse_equality_basis(st.eqb, st.out.equality_basis, seam.me());
        drop_row_coordinate_carries(st);
    }
    if (st.subproblem_is_stale && st.eqb.on) {
        const EqualityRefresh refresh =
            refresh_equality_basis(st.eqb, st.out.equality_basis, st.ev, st.x, seam.lower(),
                                   seam.upper(), opts_.common.feasibility_tol, iter);
        if (refresh.split_changed) {
            drop_row_coordinate_carries(st);
        }
        if (refresh.hand_off) {
            // Two-iterate evidence is not a certificate: every row goes
            // back to the QPs from this major on, and the ladder and the restoration
            // certificate decide. The notice is emitted on named evidence only.
            if (refresh.affine_evidence && !is_restoration_sub_driver_) {
                emit_note(MessageKind::kInconsistentEqualities, iter);
            }
            hand_off_equality_basis(st.eqb, st.out.equality_basis, seam.me());
            drop_row_coordinate_carries(st);
        }
    }
    // THE CURVATURE SOURCE: every subproblem build below is the model's
    // eval_hess under kExact and build_qn_subproblem under kLbfgsDamped.
    const bool qn_mode = opts_.hessian_mode == SqpHessianMode::kLbfgsDamped;
    if (st.subproblem_is_stale) {
        if (qn_mode) {
            st.qp = build_qn_subproblem(st, mj.kkt, seam);
        } else {
            st.qp = build_exact_subproblem(st, seam, mj.end_check || mj.passed_before_asking);
            ++st.out.counters.diagnostics.eval_hess_calls;
        }
        limit_subproblem_step(st);
        if (!detail::inner_reduce(detail::InnerPlace::kProjection, &inner_failures_, st.eqb.basis,
                                  st.qp)) {
            ++st.out.equality_basis.lift_refusals;
            ++st.out.equality_basis.lift_refusal_sites.qp_projection;
            refuse_equality_basis(st.eqb, st.out.equality_basis, seam.me());
            drop_row_coordinate_carries(st);
        }
        st.subproblem_is_stale = false;
        st.qp_built = true;
    }
    // x HAS PASSED THE TEST: a Hessian that is not finite, or that raised an EvaluationError, ends
    // the solve there, and neither another point nor other multipliers are looked for.
    if (mj.passed_before_asking &&
        !subproblem_admissible(st.qp, st.qn_bridge ? &*st.qn_bridge : nullptr,
                               detail::InnerPlace::kQuasiNewton, &inner_failures_)) {
        if (!st.derivative_failure.empty()) {
            note_evaluation_error(st.out.evaluation_errors,
                                  st.derivative_failure + " at the final point");
        }
        push_history(mj.row);
        return MajorOutcome::kFinishCurrent;
    }

    // AT AN END the Hessian that is not finite, or that raised an EvaluationError, ends the check
    // and not the solve: neither another point nor other multipliers are looked for.
    if (mj.end_check && !subproblem_admissible(st.qp, nullptr, detail::InnerPlace::kQuasiNewton,
                                               &inner_failures_)) {
        if (!st.derivative_failure.empty()) {
            note_evaluation_error(st.out.evaluation_errors,
                                  st.derivative_failure + " at the final point");
        }
        return end_stands(stored_values_finite(st.qp.H) ? detail::EndWord::kNotVerified
                                                        : detail::EndWord::kNotEvaluated);
    }

    // THE BOX-ROUNDING PROJECTION. A step onto a bound can land one ulp
    // outside it (x + (lo - x) rounding below lo), and a model whose Hessian/Jacobian is
    // infinite just past the bound (|t|^p with 1 < p < 2 at t = 0) is then non-finite
    // at a point the walk never chose. Only then -- a non-finite Hessian/Jacobian
    // subproblem at an iterate outside its box by rounding alone -- x is projected into
    // the box, re-evaluated and the subproblem rebuilt there; the guard below reads the
    // rebuilt data. An infinite gradient past the bound is caught earlier by the iterate
    // measurement and still ends numerical_error.
    if (!subproblem_data_finite(st.qp) &&
        outside_box_by_rounding(st.x, seam.lower(), seam.upper())) {
        ++st.out.counters.diagnostics.nonfinite_box_projections;
        const Vec xc = st.x.cwiseMax(seam.lower()).cwiseMin(seam.upper());
        NlpEval evc = trial_values(seam, xc, st.out.evaluation_errors);
        std::string evc_failure;
        if (evc.all_finite) {
            refresh_derivatives_at(seam, evc, xc, evc_failure);
            note_derivative_failure(st.out.evaluation_errors, evc, evc_failure,
                                    "at the point moved onto its bounds");
        }
        ++st.out.counters.evals_full;
        st.x = xc;
        st.ev = std::move(evc);
        st.derivative_failure = std::move(evc_failure);
        // EVERY READER BELOW DESCRIBES THE MOVED POINT: the certificate's feasibility gates, the
        // failure exits and the pushed row are read from this measurement. The move is of
        // rounding size and what the model returns past a bound need not be near its value on it.
        mj.kkt = measure_kkt(seam, st.ev, st.x, st.lambda_e, st.lambda_i);
        measure_iterate();
        if (row_at_xk) {
            row_at_xk = mj.row;
        }
        if (qn_mode) {
            st.qp = build_qn_subproblem(st, mj.kkt, seam);
        } else {
            st.qp = build_exact_subproblem(st, seam, mj.end_check || mj.passed_before_asking);
            ++st.out.counters.diagnostics.eval_hess_calls;
        }
        limit_subproblem_step(st);
        if (!detail::inner_reduce(detail::InnerPlace::kProjectionMovedPoint, &inner_failures_,
                                  st.eqb.basis, st.qp)) {
            ++st.out.equality_basis.lift_refusals;
            ++st.out.equality_basis.lift_refusal_sites.qp_projection;
            refuse_equality_basis(st.eqb, st.out.equality_basis, seam.me());
            drop_row_coordinate_carries(st);
        }
    }

    // A NON-FINITE SUBPROBLEM: no kernel is called on it. The model's
    // derivatives are not finite at this iterate, a smaller radius cannot change
    // that, and the walk's dense factor would refuse the data by throwing. The
    // solve ends kNumericalError here, at the last point it reached, through the
    // ordinary subproblem-failure exit -- its activity is the seed's.
    //
    // UNLESS the iterate is the one the last commit just made: the step
    // that led here is then rejected after the fact and the previous iterate, whose
    // own subproblem was finite, is restored at a shrunk radius (see
    // roll_back_nonfinite_step). The exit below is what is left when it cannot be.
    //
    // THE SAME SCREEN COVERS THE BOX AND THE LIFT (subproblem_admissible): an illegal box, and
    // under the quasi-Newton lift a lifted problem whose model terms are not finite, take this
    // exit too.
    //
    // SO DOES A POINT MOVED ONTO ITS BOUNDS that cannot be measured there: finite data whose
    // Lagrangian gradient overflows (anywhere else the iterate measurement above has caught it).
    const Index failures_before_screen = inner_failures_.count;
    if (!mj.kkt.finite ||
        !subproblem_admissible(st.qp, st.qn_bridge ? &*st.qn_bridge : nullptr,
                               detail::InnerPlace::kQuasiNewton, &inner_failures_)) {
        // THE FIRST-ORDER TEST NEEDS NO SECOND DERIVATIVES (qp-degen D2). Only the Hessian is not
        // finite here (a |t|^p term, 1 < p < 2, at t = 0; or eval_hess threw) while f, c, the
        // gradient and the Jacobian are: the iterate may already be a KKT point whose prices
        // only the subproblem would have supplied (a point resumed from restoration carries none).
        // Least-squares prices at x (detail::hessian_free_multipliers) are measured with the
        // convergence test above; when they pass it the solve ends kOptimal here, before the
        // rollback or the exit below. They only propose: the test certifies.
        {
            Vec le;
            Vec li;
            SqpKkt k;
            if (hessian_free_certificate(st, mj, seam, le, li, k)) {
                st.lambda_e = std::move(le);
                st.lambda_i = std::move(li);
                st.prices_without_second_order = false;
                mj.kkt = std::move(k);
                measure_iterate();
                mj.converged = true;
                if (end_is_checked(st)) {
                    kernel_counts_.end.word = detail::EndWord::kNotEvaluated;
                }
                push_history(mj.row);
                return MajorOutcome::kFinishCurrent;
            }
        }
        // The subproblem's own data and box pass when the screen refused the quasi-Newton lift;
        // the note a rollback records names that cause, not the Lagrangian gradient.
        //
        // AN EXCEPTION IN THE LIFT says nothing of the model, which is finite here: the solve
        // ends as on any failed subproblem, its multipliers kept.
        const bool lift_threw = inner_failures_.count > failures_before_screen;
        const std::string cause =
            mj.kkt.finite && subproblem_data_finite(st.qp) && subproblem_box_legal(st.qp)
                ? std::string(lift_threw ? "quasi-Newton model refused"
                                         : "non-finite quasi-Newton model entry") +
                      (at_start_point(st) ? std::string(" at the start point")
                                          : fmt::format(" at major {}", iter))
                : describe_nonfinite_point(st, iter);
        if (roll_back_nonfinite_step(&cause, !lift_threw)) {
            return MajorOutcome::kContinue;
        }
        st.exit_reason = lift_threw           ? StopReason::kSubproblemFailure
                         : at_start_point(st) ? StopReason::kNonFiniteStart
                                              : StopReason::kNonFiniteIterate;
        st.exit_detail = cause;
        st.derivative_failure.clear();
        ++(lift_threw ? st.out.counters.diagnostics.qp_numerical_exits
                      : st.out.counters.diagnostics.nonfinite_subproblems);
        emit_message([&] {
            MessageTraceEvent m = make_sqp_message(MessageKind::kSubproblemFailure, iter);
            m.s = lift_threw ? "numerical_error" : "non_finite";
            m.k = st.qp_failures_in_a_row;
            m.severity = MessageSeverity::kWarning;
            return m;
        });
        // FRESH, not a copy of the seed: only its activity is carried (its counters
        // were folded when it was solved).
        QpSolution failed;
        failed.status = QpStatus::kNumericalError;
        failed.x = Vec::Zero(st.n);
        failed.lambda_e = Vec::Zero(st.qp.me());
        failed.lambda_i = Vec::Zero(st.qp.mi());
        failed.z = Vec::Zero(st.n);
        const auto un = static_cast<std::size_t>(st.n);
        const auto umi = static_cast<std::size_t>(st.qp.mi());
        failed.bound_state = st.have_seed && st.seed.bound_state.size() == un
                                 ? st.seed.bound_state
                                 : std::vector<BoundState>(un, BoundState::kFree);
        failed.ineq_active = st.have_seed && st.seed.ineq_active.size() == umi
                                 ? st.seed.ineq_active
                                 : std::vector<bool>(umi, false);
        failed.tr_active.assign(un, false);
        mj.qs = std::move(failed);
        mj.row.qp_solved = false;
        push_history(mj.row);
        return end_with_attempt(MajorOutcome::kFinishQpFailure);
    }
    // The committed point's subproblem is finite: its snapshot is no longer needed.
    st.rollback.valid = false;
    // A STOP DURING THE BUILD: no kernel is set up for an abandoned major.
    if (detail::stop_flag_set(qp_stop_)) [[unlikely]] {
        // An end stands, and whole: the build may have changed the rows that its seed is for.
        return mj.end_check ? end_stands(detail::EndWord::kNotVerified) : abandon_stopped_qp(false);
    }
#if defined(HVEN_HAS_QP_KERNEL)
    if (mj.end_check) {
        const detail::EndWord word = ask_at_end(st, mj, seam);
        if (word != detail::EndWord::kGoesOn) {
            return end_stands(word);
        }
    }
#endif

    QpSolveOverrides overrides;
    overrides.trust_region_radius = st.delta;
    // THE ROW-ACCURACY CAP (sqp_solver_impl.h): main, retry, the tier's walk and the fallback's
    // cold walk read it from here.
    set_row_accuracy(st, overrides);
    // R4: one re-solve at a raised primal regularization.
    if (st.pending_rung == RetryRung::kRegularization) {
        overrides.primal_regularization =
            detail::retry_regularization(opts_.qp.primal_regularization);
    }
    // ADAPTIVE DUAL REGULARIZATION (see the header note above).
    // `kkt` is this loop pass's measurement of the CURRENT iterate,
    // taken before this subproblem is built -- exactly "the previous
    // major's" residual by the time this trial is solved.
    //
    // The second conjunct is a MODE gate: at `qp_mode == QpMode::kWalk`
    // -- the shipped default -- neither tier bool is set and this
    // expression is exactly `opts_.adaptive_mu`. Under kSsn the schedule
    // is off for the whole solve; see this header's WHY THE ADAPTIVE-mu
    // SCHEDULE IS OFF UNDER kSsn note for the derivation and for why the
    // scope is the solve rather than the SSN call alone.
    //
    // kIpqp DOES NOT INHERIT kSsn's SCOPE.
    // The kSsn note's ARGUMENT applies to the
    // tier itself -- `(rho, delta)` perturb the Newton system only, the
    // residual test is on the UNREGULARIZED problem, and
    // `QpSolveOverrides::dual_regularization` is a field the tier validates and
    // deliberately does not read, so the schedule would cost iterations
    // and buy nothing there. It does NOT apply to the walk, and under
    // kIpqp the walk can be the WHOLE SOLVE: every major can decline (a
    // model with a pinned variable), or the tier can retire at major 3.
    // Those walk subproblems carry exactly the `dual_mu * |lambda|`
    // footprint the schedule exists for, and `adaptive_mu` defaults ON --
    // silently disabling a lever the caller never touched is not
    // something a mode selection may do. So the schedule is off for the
    // subproblems the TIER solves (and for the SSN warm grade that
    // follows a tier exit, which leaves the pair at its sentinels exactly
    // as the kSsn arm does), and every walk subproblem under kIpqp runs
    // with the caller's own levers.
    const bool adaptive_mu_active = opts_.advanced.adaptive_dual_regularization && !st.ssn_mode;
    if (adaptive_mu_active) {
        const double mu_raw =
            (iter == 0)
                ? opts_.advanced.adaptive_dual_regularization_max
                : std::clamp(kAdaptiveMuKappa * std::pow(mj.kkt.residual(), 1.5), kAdaptiveMuMin,
                             opts_.advanced.adaptive_dual_regularization_max);
        overrides.dual_regularization = std::pow(10.0, std::round(std::log10(mu_raw)));
    }
    mj.asked_overrides = overrides;
    mj.asked_feasibility_limit = detail::qp_row_limit(
        {st.qp, st.x, std::min(st.delta, opts_.qp.trust_region_radius), st.solve_scaling,
         opts_.common.feasibility_tol, opts_.qp.feasibility_tol});
    mj.asked_optimality_limit = opts_.qp.optimality_tol;
    // Copied only where the split has changed since it was last held.
    if (st.eqb.basis.reduces()) {
        st.eqb.asked_split = detail::hold_row_split(
            std::move(st.eqb.asked_split), st.eqb.basis.dropped(), st.eqb.basis.coefficients());
        mj.asked_split = st.eqb.asked_split;
    } else {
        mj.asked_split = nullptr;
    }
    mj.asked_rung = static_cast<int>(st.pending_rung);
    if (!mj.end_check && repeats_asked_subproblem(st, mj, !mj.caller_refused)) {
        // Before the solve ends here: the prices, once, if this x has not been tried.
        if (fit_standing_prices(st, mj, seam)) {
            if (end_is_checked(st)) { // the next major finds the end, and asks at it
                push_history(mj.row);
                return MajorOutcome::kContinue;
            }
            measure_iterate();
            mj.converged = true;
            push_history(mj.row);
            return MajorOutcome::kFinishCurrent;
        }
        if (!st.asked.ask_afresh()) {
            // A phase that has converged here and only the relative end test kept going can get no
            // further: it ends as converged, and the parent asks its checks.
            if (restoration_wrapper_ != nullptr && st.end_refusals > 0 &&
                convergence_conjuncts(mj.kkt, mj.feasibility_gates())) {
                mj.converged = true;
                push_history(mj.row);
                return MajorOutcome::kFinishCurrent;
            }
            st.repeated_qp = true;
            st.exit_detail = "the same QP subproblem came up again with no step judged since, also "
                             "after one was solved with nothing kept from earlier subproblems";
            // The restoration's own problem has other variables, rows and units than the caller's.
            const std::string fails =
                is_restoration_sub_driver_ ? std::string() : describe_failing_test(st, mj, seam);
            if (!fails.empty()) {
                st.exit_detail += ": " + fails;
            }
            st.limit_exit = SolveStatus::kStalled;
            ++counter_on_use(st.out.counters.diagnostics.experimental,
                             detail::kExpSlotSqpRepeatedQpEnds);
            push_history(mj.row);
            return st.mb.snap_valid &&
                           detail::return_best_applies(opts_.common.return_best, st.limit_exit)
                       ? MajorOutcome::kFinishBudgetBest
                       : MajorOutcome::kFinishCurrent;
        }
        // ONCE MORE WITH NOTHING KEPT: at a point like this the answer can turn on the
        // factorizations, which the comparison does not hold, and on the kernel's labels. The walk
        // drops its factorizations; the kernel drops both and starts from the seed's activity.
        engine_->invalidate_hot_state();
        if (cap_retry_engine_ != nullptr) {
            cap_retry_engine_->invalidate_hot_state();
        }
        if (algebra_retry_engine_ != nullptr) {
            algebra_retry_engine_->invalidate_hot_state();
        }
#if defined(HVEN_HAS_QP_KERNEL)
        if (kernel_engine_ != nullptr) {
            kernel_engine_->forget();
        }
        if (kernel_rung_engine_ != nullptr) {
            kernel_rung_engine_->forget();
        }
#endif
    }
    mj.row.mu = adaptive_mu_active ? overrides.dual_regularization : opts_.qp.dual_regularization;
    st.last_dual_mu = mj.row.mu; // this trial's EFFECTIVE dual_mu; see the declaration note
    // ... and under kIpqp it is CORRECTED after the dispatch, once the kernel that solved
    // this row is known. `last_dual_mu` is deliberately NOT corrected -- it names the WALK
    // configuration the exported warm start was produced under, the hot-state reuse key.

    // The hot handle is offered ONLY on this solve's very FIRST
    // subproblem (iter == 0) -- every later major on this same
    // engine_ already benefits from its OWN instance-level border_
    // persistence (walk_engine.h's HOT-START REUSE note), so
    // re-offering `warm.hot` there would be a no-op at best. Whether
    // the engine actually reuses anything is entirely its own call
    // (conditions (a)-(e)); this driver never inspects the handle's
    // contents, only whether it is present.
    const bool offer_hot = iter == 0 && st.resolved_level == StartLevel::kHot;
    // THE CRASH BASIS, CONSUMED. One-shot, at the FIRST subproblem
    // this solve builds and nowhere else: from the second subproblem
    // on, `have_seed` is true and the seed is the previous QP's own
    // answer, which is strictly better information than any estimate
    // read off the geometry. `crash_pending` is cleared whether or not
    // the seed found anything, so a solve whose first subproblem is
    // retried at a shrunken radius does not re-derive it.
    bool use_crash = false;
    if (st.crash_pending && !mj.end_check) {
        st.crash_pending = false;
        // ACCUMULATED, not assigned: a restoration sub-solve's own
        // seed counts fold into these same two fields (see the fold
        // block above), so writing them would make this site's
        // ordering relative to that fold load-bearing. It is not,
        // today -- every enter_restoration() call site sits after this
        // solve -- and this keeps it from becoming so.
        Index seeded_rows = 0;
        Index seeded_bounds = 0;
        use_crash = !st.have_seed && crash_basis_seed(st.qp, opts_.common.feasibility_tol,
                                                      st.crash_seed, seeded_rows, seeded_bounds);
        st.out.counters.diagnostics.crash_seeded_rows += seeded_rows;
        st.out.counters.diagnostics.crash_seeded_bounds += seeded_bounds;
    }

    // THE QP KERNEL DISPATCH -- THE SECTION 2.3 ROUTING CHAIN, whose contract is
    // docs/notes/2026-08-m6-w1-ipqp-spec.md section 2.3 as amended. A `switch` with NO
    // `default:` label, so `-Wswitch` still sees a missing arm.
    //
    // THE WALK IS THE LAST BRANCH, NEVER THE ORDINARY SUCCESSOR, and
    // `mj.walk_owns_this_qp` is what says so. Its initializer, on `MajorState`, is
    // SAFE rather than convenient: an unhandled mode falls to the walk, not to a
    // default kOptimal `qs`.
    // A value outside the enumerators is refused by validate() at construction and
    // at set_options, and qp_mode cannot change during a solve.
    tag_qp_dump(*engine_, is_restoration_sub_driver_, iter, "main");
    switch (opts_.qp_mode) {
    case QpMode::kWalk:
        break;
    case QpMode::kSsn:
        route_through_ssn_tier(st, mj);
        break;
    case QpMode::kIpqp:
        route_through_ipqp_tier(st, mj, seam, iter, tr_shrink_retry, overrides);
        break;
    }
    // `SqpMajorRow::mu` REPORTS WHAT THE KERNEL THAT SOLVED THIS ROW USED. Under kIpqp the
    // schedule stays on for the walk subproblems and off for the tier's own, so the value
    // is a per-row fact; corrected here because the dispatch is where it becomes known.
    if (mj.ipqp_chain_owns_the_step) {
        mj.row.mu = opts_.qp.dual_regularization;
    }
    st.last_solve_warm_nonempty = false;
    if (mj.end_check) {
        mj.row.mu = 0.0; // the kernel has answered above
    } else if (mj.walk_owns_this_qp) {
        solve_with_walk(st, mj, warm, overrides, offer_hot, use_crash);
    }
    // A pending R3/R4 rung is one re-solve's change, consumed by this dispatch.
    st.pending_rung = RetryRung::kNone;
    if (offer_hot) {
        // start_level_used RECORDS WHAT WAS OBSERVED, not merely what was
        // offered (see the WARM-START INGEST note above). This reads
        // qs.counters.k0_reused -- walk_engine.h's OWN report of whether its
        // reuse gate (conditions (a)-(e)) actually judged the cache
        // trustworthy -- rather than inferring reuse from
        // `qp_factorizations == 0`, which can be zero for reasons that
        // have nothing to do with hot-start reuse at all (an empty reduced
        // system with nothing to factorize, or a crossed-bounds box
        // reported kInfeasible before the loop ever runs). Any OTHER
        // outcome -- a values-hash mismatch, a different effective
        // (primal_delta, dual_mu) pair, a seed working set the engine's
        // own border stack did not already match, or a stale generation --
        // silently degrades to kWarm here, never throws and never
        // mis-reports.
        //
        // A subproblem the SSN tier certified was never offered the
        // hot handle at all (SsnEngine has no hot-state seam), and
        // ssn_result_to_qp_solution leaves `k0_reused` at its default
        // false -- so such a solve degrades to kWarm right here, which
        // is precisely what was OBSERVED: no cached factorization was
        // reused, because none was consulted.
        st.out.counters.start_level_used =
            mj.qs.counters.diagnostics.k0_reused ? StartLevel::kHot : StartLevel::kWarm;
    }

    st.out.counters.major_iters = iter + 1;
    // full_step_majors: counted here, alongside major_iters and on exactly the
    // same event (a subproblem was solved), so full_step_majors <=
    // major_iters holds by construction -- see its own note in
    // sqp_solver_types.h for why a routed failure counts too.
    if (st.full_step_funnel != nullptr) {
        ++st.out.counters.diagnostics.full_step_majors;
    }
    detail::accumulate_qp_counters(st.out.counters, mj.qs.counters);
    if (detail::stop_flag_set(qp_stop_)) [[unlikely]] {
        return abandon_stopped_qp(true);
    }

    // THE CAP RETRY, BEHIND `SqpOptions::
    // qp_iteration_limit_retry` AND OFF BY DEFAULT. A `kIterationLimit` exit says the subproblem
    // ran out of MINORS, not that its arithmetic failed -- and the driver
    // reports both as SolveStatus::kNumericalError (see map_status). So before
    // a capped subproblem is treated as a failure at all, it is given the
    // escape hatch QpOptions::max_iterations's own header names: ONE re-solve of the
    // SAME subproblem at the SAME radius with twice the cap.
    //
    // HERE, AND NOT AT THE ROUTING SITE BELOW, because everything between the
    // two describes THIS MAJOR'S ANSWER -- the row's qp_status and minor
    // count, the activity census, the seed for the next major. Retrying after
    // those had been written would leave the row describing a solve the driver
    // then replaced. The capped attempt's own work is already folded in above,
    // so the two attempts' minors and factorizations both land in the
    // aggregates, which is what makes the retry's cost readable.
    //
    // THE FIVE CONJUNCTS, each one load-bearing:
    //   - the toggle, read first so that at the default nothing below it runs
    //     and `cap_retry_engine_` is never constructed;
    //   - `walk_owns_this_qp`: the retry is a WALK solve, so it fires only on a
    //     subproblem the walk itself answered. A tier exit carries its own
    //     budget (IpqpOptions::ipqp_max_iter, ipqp_hard_iter_cap) and
    //     re-solving it here would change the KERNEL that answered the major,
    //     not its budget;
    //   - the status, which is the whole subject: a kNumericalError exit is not
    //     a budget fact and is not retried at a raised budget;
    //   - `qp_failure_is_retryable`, the SAME test the routing gate below uses,
    //     so a capped solve whose iterate is unusable takes the ordinary exit it
    //     takes today rather than seeding a retry with it;
    //   - no stagnation stop: a walk the STAGNATION READING ended (walk_engine.h)
    //     stopped on a fixed point, not on its budget, and a doubled cap would
    //     only reach the same stop again.
    //
    // THE SEED IS THE WORKING SET, NOT THE POINT: `seed.x` is zeroed for the
    // reason every other seeding site in this driver zeroes it (see WARM
    // SEEDING, and walk_engine.h's own note that the window is centred on the
    // clamped seed primal) -- carrying the capped solve's step would re-centre
    // the trust region on it and hand the retry a larger feasible set than this
    // major was granted. What the retry inherits is the working set the capped
    // walk had to walk to, which is exactly what the cap denied it the minors
    // to exploit.
    //
    // ONCE, BY CONSTRUCTION: this is straight-line code, not a loop, so one
    // major can retry at most one subproblem. A doubled cap reached a second
    // time is an ordinary failure and is routed below exactly as today.
    if (opts_.advanced.qp_iteration_limit_retry && mj.walk_owns_this_qp &&
        mj.qs.status == QpStatus::kIterationLimit &&
        qp_failure_is_retryable(st.qp, mj.qs, opts_.common.feasibility_tol) &&
        mj.qs.counters.diagnostics.stagnation_stops == 0) {
        // The cap THIS subproblem was solved under, from the engine's own
        // derivation rather than a second copy of it: the sentinel resolves to
        // max(kQpMaxIterFloor, kQpMaxIterCoeff * (n + mi + #bounded)) and a
        // caller's engaged value wins outright, so doubling the resolved value
        // means "twice what this solve was actually given" under either.
        // Under the lift the cap is the LIFTED problem's, which is what the walk was given.
        // A lift that throws here is the retry's failure: without the lifted problem's size the
        // subproblem's own stands in, and the retry's solve, which lifts again, is what counts.
        const QpProblem *const capped =
            st.qn_bridge ? detail::inner_lift_of(detail::InnerPlace::kQuasiNewtonCapRetry,
                                                 &inner_failures_, *st.qn_bridge, st.qp)
                         : &st.qp;
        const Index cap = detail::effective_qp_max_iter(capped != nullptr ? *capped : st.qp,
                                                        opts_.qp.max_iterations);
        QpSolution retry_seed = mj.qs;
        retry_seed.x.setZero(); // never re-center the radius; see WARM SEEDING
        QpEngine &retry_engine = cap_retry_engine(2 * cap);
        tag_qp_dump(retry_engine, is_restoration_sub_driver_, iter, "retry");
        HVEN_SQP_SEAM_ROUTE(kCapRetry);
        QpSolution retried = detail::inner_walk(
            detail::InnerPlace::kCapRetry, &inner_failures_, retry_engine,
            st.qn_bridge ? &*st.qn_bridge : nullptr, st.qp, [&] {
                return st.qn_bridge
                           ? st.qn_bridge->solve(retry_engine, st.qp, retry_seed, overrides)
                           : retry_engine.solve(st.qp, retry_seed, overrides);
            });
        HVEN_SQP_SEAM_SOURCE(retried);
        (void)admit_qp_answer(retry_engine, st.qp, retried); // THE ANSWER GUARD AT THE SOURCE
        // The retry is the major's subproblem too.
        detail::resolve_qp_inexact(retried, inexact_bounds(), detail::QpInexactSite::kMain,
                                   st.out.counters);
        // THE RETRY ANNOUNCES ITSELF, like every other kernel invocation in
        // this driver (a contract held in place by the source scan in
        // tests/sqp/test_qp_mode_sites.cpp). Its own site, on `kSocResolve`'s
        // precedent -- that is also a walk RE-SOLVE with a site of its own --
        // so a reader can tell a retry's minors from the attempt's.
        if (ipqp_trace_ != nullptr) {
            QpModeTraceEvent mev;
            mev.mode = QpTraceMode::kWalk;
            mev.outcome = trace_outcome_of(retried.status);
            mev.iters = retried.counters.minor_iters;
            mev.site = QpTraceModeSite::kCapRetry;
            emit_trace_qp_mode(mev);
        }
        ++st.out.counters.diagnostics.qp_cap_retries;
        // The retry's work folds in exactly like the attempt's above. `k0_reused` is deliberately
        // NOT re-read: start_level_used describes what the FIRST subproblem of this solve observed
        // on the engine the caller's hot handle was offered to, and this is a different engine.
        detail::accumulate_qp_counters(st.out.counters, retried.counters);
        // THE RETRY IS THIS MAJOR'S ANSWER from here down, whatever it says:
        // the row, the census, the routing and map_status all read `mj.qs`.
        mj.qs = std::move(retried);
    }

    // THE ELASTIC TIER. See this header's ELASTIC TIER note
    // for every design choice below; only the mechanics are here.
    // This is the ONLY consumer of QpStatus::kInfeasible in the
    // driver.
    // A RUNG-A-OWNED MAJOR IS AN ELASTIC MAJOR TOO: the certified fallback's own ladder
    // answered, so the row marks it (SOC is gated on !elastic_applied) and reads the
    // ladder's counts below. `fallback_report` is engaged here iff that happened.
    bool elastic_applied = mj.fallback_report.has_value();
    // ElasticLadderReport::weight_exhausted of this major's own ladder. A step from the certified
    // fallback's ladder (mj.fallback_report) leaves this FALSE even when that ladder was
    // exhausted: conservative by design -- that route shrinks the radius as it always did.
    bool elastic_weight_exhausted = false;
    bool rho0_ceiling_hit = mj.fallback_report && mj.fallback_report->rho0_ceiling_hit;
    mj.relaxed_step_open = mj.fallback_report && !mj.fallback_report->closed_in_solver_units;
#ifdef HVEN_TESTING
    bool seam_exhaust_elastic = false;
    if (detail::testing::SqpLadderSeam::corrupt_optimal_qps > 0 && !is_restoration_sub_driver_ &&
        mj.qs.status == QpStatus::kOptimal && !mj.fallback_report) {
        --detail::testing::SqpLadderSeam::corrupt_optimal_qps;
        corrupt_optimal_answer(mj.qs);
    }
    {
        using detail::testing::SqpLadderSeam;
        const bool eligible = SqpLadderSeam::fail_walk_qps > 0 && !is_restoration_sub_driver_ &&
                              mj.walk_owns_this_qp && mj.qs.status == QpStatus::kOptimal &&
                              (!SqpLadderSeam::only_after_resume || st.resto.used);
        if (eligible && SqpLadderSeam::pass_walk_qps > 0) {
            --SqpLadderSeam::pass_walk_qps;
        } else if (eligible) {
            --SqpLadderSeam::fail_walk_qps;
            ++SqpLadderSeam::forced;
            const std::vector<double> &target = SqpLadderSeam::forced_point;
            if (!target.empty()) {
                mj.qs.x =
                    Eigen::Map<const Vec>(target.data(), static_cast<Index>(target.size())) - st.x;
            }
            mj.qs.status = SqpLadderSeam::as_iteration_limit ? QpStatus::kIterationLimit
                                                             : QpStatus::kNumericalError;
            // The walk's own failed exit leaves its border cache untrustworthy.
            if (mj.walk_engine != nullptr) {
                mj.walk_engine->invalidate_hot_state();
            }
            mj.qs.inexact_reason.reset();
            mj.qs.inexact_disposition.reset();
            mj.qs.lambda_e.setZero();
            mj.qs.lambda_i.setZero();
            mj.qs.z.setZero();
            if (SqpLadderSeam::as_e2_termination) {
                mj.qs.counters.diagnostics.dep_blocker_terminations = 1;
            }
            if (SqpLadderSeam::as_bound_refusal) {
                mj.qs.counters.diagnostics.certificate_bound_refusals = 1;
            }
            if (SqpLadderSeam::as_row_refusal) {
                mj.qs.counters.diagnostics.certificate_row_refusals = 1;
            }
            if (SqpLadderSeam::as_stagnation_stop) {
                mj.qs.counters.diagnostics.stagnation_stops = 1;
            }
            if (SqpLadderSeam::as_replay) {
                mj.qs.counters.minor_iters = 0;
                mj.qs.counters.factorizations = 0;
            }
        }
        // THE TRIAL'S BOX (v0.2.2): a chosen step in place of a solved one.
        if (SqpLadderSeam::replace_optimal_walk_steps > 0 && !is_restoration_sub_driver_ &&
            mj.walk_owns_this_qp && mj.qs.status == QpStatus::kOptimal &&
            static_cast<Index>(SqpLadderSeam::replacement_step.size()) == mj.qs.x.size()) {
            --SqpLadderSeam::replace_optimal_walk_steps;
            ++SqpLadderSeam::replaced_optimal_walk_steps;
            mj.qs.x =
                Eigen::Map<const Vec>(SqpLadderSeam::replacement_step.data(),
                                      static_cast<Index>(SqpLadderSeam::replacement_step.size()));
        }
        // ZERO-STEP AGREEMENT: a no-motion walk step of the restoration sub-driver carries
        // rounding noise below the walk's own tolerance (see SqpLadderSeam).
        if (SqpLadderSeam::perturb_restoration_walk_step > 0.0 && is_restoration_sub_driver_ &&
            mj.walk_owns_this_qp && mj.qs.status == QpStatus::kOptimal && mj.qs.x.size() > 0 &&
            mj.qs.x.lpNorm<Eigen::Infinity>() <=
                qp_no_motion_tol(opts_.qp.feasibility_tol, mj.qs.x.lpNorm<Eigen::Infinity>())) {
            const double v = SqpLadderSeam::perturb_restoration_walk_step;
            mj.qs.x(mj.qs.x.size() > 4 ? 2 : 0) += v;
            if (mj.qs.x.size() > 4) {
                mj.qs.x(4) -= v;
            }
            ++SqpLadderSeam::perturbed_restoration_steps;
        }
        // THE RESTORATION SUB-DRIVER'S OWN KNOB: a walk subproblem of the
        // phase that fails on the exact model, which is what kModelThenRegularized reads.
        if (SqpLadderSeam::fail_restoration_walk_qps > 0 && is_restoration_sub_driver_ &&
            mj.walk_owns_this_qp && mj.qs.status == QpStatus::kOptimal &&
            SqpLadderSeam::pass_restoration_walk_qps > 0) {
            --SqpLadderSeam::pass_restoration_walk_qps;
        } else if (SqpLadderSeam::fail_restoration_walk_qps > 0 && is_restoration_sub_driver_ &&
                   mj.walk_owns_this_qp && mj.qs.status == QpStatus::kOptimal) {
            --SqpLadderSeam::fail_restoration_walk_qps;
            ++SqpLadderSeam::forced_restoration;
            mj.qs.status = QpStatus::kNumericalError;
            mj.qs.inexact_reason.reset();
            mj.qs.inexact_disposition.reset();
            mj.qs.lambda_e.setZero();
            mj.qs.lambda_i.setZero();
            mj.qs.z.setZero();
            if (SqpLadderSeam::restoration_as_row_refusal) {
                mj.qs.counters.diagnostics.certificate_row_refusals = 1;
            }
            // ... or as an infeasible subproblem whose elastic ladder is exhausted.
            if (SqpLadderSeam::exhaust_restoration_elastic > 0) {
                --SqpLadderSeam::exhaust_restoration_elastic;
                mj.qs.status = QpStatus::kInfeasible;
                seam_exhaust_elastic = true;
            }
        }
    }
#endif
    // THE OPTIMAL-ANSWER GUARD (v0.2.1; see demote_unusable_optimal_answer). From here down a
    // kOptimal `mj.qs` is this major's answer, whichever kernel or tier produced it (the walk, the
    // cap retry, the SSN and interior-point tiers with their face refinements, the certified
    // fallback): its step is measured for the zero-step short-circuit, added to x and evaluated,
    // and its multipliers are committed. A missized or non-finite one is a failed subproblem and
    // takes the failure routing below, never the zero-step accept.
    (void)demote_unusable_optimal_answer(st.qp, mj.qs);
    // THE PROJECTED ZERO STEP (v0.2.2; projection_zeroes_step). A kOptimal step above the
    // no-motion tolerance whose projection onto the variable box is a zero step would be committed
    // unjudged by the zero-step short-circuit below, as x itself. The convergence test decides
    // first (test_answer): when x passes it with this answer's multipliers -- exactly
    // what the committed zero step presents to the next major's test -- the answer is committed
    // as that zero step (the trial is x; THE TRIAL'S BOX below), and the next major ends the solve
    // through the ordinary converged exit. Where only the bounds' price times distance keeps x
    // from passing and x plus the projected step passes (projected_step_passes), the projected
    // step is committed instead. Otherwise x is not shown to be stationary and the
    // answer is refused by the guard above's own route (refuse_broken_qp_answer: status
    // kNumericalError, multipliers cleared), its step replaced by the projected one, so every
    // later reader (qp_failure_is_retryable, the rungs, the floor exit) sees a step inside the box;
    // that step is a zero step, so the failure-step offer below does not offer it. It takes the
    // failure routing below as an unusable answer does. Counted in
    // sqp.box_projection_refused_steps. NOT ON THE CERTIFIED FALLBACK'S ANSWER ABOVE feas_tol: an
    // elastic answer, whose zero step there is the zero-elastic restoration request below, as for
    // the elastic tier's own answer.
    // AFTER A REFUSAL THE RETRY LADDER READS THE PROJECTED STEP (mj.qs.x above), not the raw one.
    // So next_rung never offers the shrink rung for such an answer: the answer is not
    // region-limited after its pins, and its projected step is within the zero-step tolerance.
    // That is right, not a gap: a shrunk region could only return an answer whose projected step
    // is still zero, so the rung would spend a solve and change nothing.
    bool projected_zero_commit = false;
    bool projected_zero_refused = false;
    // The projected step is committed as it is, not replaced by zero.
    bool keep_projected_step = false;
    if (mj.qs.status == QpStatus::kOptimal &&
        !(mj.fallback_report && mj.off_rows(mj.row.violation_l1, opts_.common.feasibility_tol)) &&
        projection_zeroes_step(st.x, seam.lower(), seam.upper(), mj.qs,
                               region_limited_after_pins(mj.qs, st.step_limit_sides),
                               opts_.qp.feasibility_tol)) {
        const detail::TestReading reading = test_answer(st, seam, mj.qs);
        if (reading == detail::TestReading::kPasses) {
            projected_zero_commit = true;
            ++detail::exp_slot(st.out.counters.diagnostics.experimental,
                               detail::kExpSlotSqpBoxProjectionConvergedSteps);
        } else if (reading == detail::TestReading::kBoundProductsOnly &&
                   projected_step_passes(st, seam, mj.qs)) {
            keep_projected_step = true;
        } else {
            Vec p_box = mj.qs.x;
            Vec x_box;
            (void)detail::project_step_onto_box(st.x, seam.lower(), seam.upper(), p_box, x_box);
            refuse_broken_qp_answer(mj.qs, st.qp.n(), st.qp.me(), st.qp.mi());
            mj.qs.x = std::move(p_box);
            projected_zero_refused = true;
            ++detail::exp_slot(st.out.counters.diagnostics.experimental,
                               detail::kExpSlotSqpBoxProjectionRefusedSteps);
        }
    }
    // THE STAGNATION ITERATE, PROJECTED ONTO ITS BOX. A walk the stagnation
    // reading ended can stop mid-step off its box, and qp_failure_is_retryable would then end
    // the solve on its first failure (YORKNET). Such an iterate is projected onto the
    // subproblem's box, trust-region window included, before any consumer reads it Only this
    // termination kind and only a finite iterate: elsewhere an off-box iterate is evidence of a
    // broken solve, which is what the retryable test exists to refuse.
    if (mj.walk_owns_this_qp && mj.qs.counters.diagnostics.stagnation_stops > 0 &&
        (mj.qs.status == QpStatus::kNumericalError || mj.qs.status == QpStatus::kIterationLimit) &&
        mj.qs.x.size() == st.qp.n() && mj.qs.x.allFinite()) {
        if (project_onto_subproblem_box(st.qp, std::min(st.delta, opts_.qp.trust_region_radius),
                                        mj.qs.x)) {
            ++st.out.counters.diagnostics.qp_failure_box_projections;
        }
    }

    // THE WORKING-SET TERMINATION ROUTE, WITH THE GUARD. A walk subproblem that ends
    // kNumericalError THROUGH a dependency-blocker termination is a QP the working set could not
    // finish, which at an infeasible linearization the shrink ladder cannot fix (a
    // smaller box is a subset). It opens the elastic tier -- but only where there
    // is violation for the slacks to carry: at h <= feas_tol the elastic QP has no
    // slacks and IS the failed QP (DALLASM major 1), so the shrink ladder
    // stays. h reads the box.
    const bool linearization_violated = mj.off_rows(
        constraint_violation_l1(st.ev) + box_violation_l1(st.x, seam.lower(), seam.upper()),
        opts_.common.feasibility_tol);
    const bool e2_termination_to_elastic =
        mj.walk_owns_this_qp && mj.qs.status == QpStatus::kNumericalError &&
        (mj.qs.counters.diagnostics.dep_blocker_terminations > 0 ||
         mj.qs.counters.diagnostics.zero_motion_cap_hits > 0 ||
         mj.qs.counters.diagnostics.dep_certificate_rejections > 0) &&
        linearization_violated;
    // A certificate BOUND-HALF refusal (formerly kInfeasible) is a QP the working set could not
    // finish, routed as a dependency-blocker termination -- and at any h when its iterate stands
    // too far off its box for the shrink ladder (qp_failure_is_retryable), which would otherwise
    // end the solve.
    // A retryable bound refusal is a trust-region-window-only leak (the model box met within
    // feas_tol): the certificate's box includes the window, the ladder's does not. A ROW-HALF
    // refusal (formerly kInfeasible without a verified certificate) goes to elastic AT ANY
    // h: at h <= feas_tol the shrink ladder replayed it (MSS2 sqp-qn).
    // NOT ON THE PHASE'S CURVATURE-SWITCH RUN, as the other failure routes are
    // not: there a failed subproblem is the switch's trigger, and a row refusal keeps the
    // bound refusal's rule. Routed to elastic at the phase's feasible start, it bypassed the
    // regularized restart (CRESC50: the phase went on, on the exact model, to another resume
    // point, and the solve later certified a local infeasibility of a feasible problem).
    const bool any_h_row_refusal =
        mj.qs.counters.diagnostics.certificate_row_refusals > 0 && !stop_phase_on_qp_failure_;
    const bool bound_refusal_to_elastic =
        mj.walk_owns_this_qp && mj.qs.status == QpStatus::kNumericalError &&
        (any_h_row_refusal ||
         ((mj.qs.counters.diagnostics.certificate_bound_refusals > 0 ||
           mj.qs.counters.diagnostics.certificate_row_refusals > 0) &&
          (linearization_violated ||
           !qp_failure_is_retryable(st.qp, mj.qs, opts_.common.feasibility_tol))));
    // THE RETRY LADDER'S NEXT RUNG, read and not taken: each rung is used at most once until a
    // subproblem is answered, and is skipped when it would not change the QP or its start.
    const auto next_rung = [&]() -> RetryRung {
        const QpSolution &q = mj.qs;
        detail::RetryRungInputs in;
        in.used = st.retry_rungs_used;
        in.window_active =
            std::any_of(q.tr_active.begin(), q.tr_active.end(), [](bool b) { return b; });
        // The length of a step that stands in for one the engine did not give is not known: a
        // smaller region is tried.
        in.step_inf = q.x_stands_in                       ? std::numeric_limits<double>::infinity()
                      : q.x.size() > 0 && q.x.allFinite() ? q.x.lpNorm<Eigen::Infinity>()
                                                          : 0.0;
        in.shrunk_radius = shrunk_radius(st.delta);
        in.warm_nonempty = st.last_solve_warm_nonempty;
        // R3 and R4 change the walk: they are no other question to the kernel.
        in.walk_owned = mj.walk_owns_this_qp && !kernel_alone(st);
        in.dependent_or_zero_motion = q.counters.diagnostics.dep_blocker_terminations > 0 ||
                                      q.counters.diagnostics.zero_motion_cap_hits > 0;
        in.primal_regularization = opts_.qp.primal_regularization;
        return detail::choose_retry_rung(in);
    };
    // THE RUNG, TAKEN: the change it makes to the next solve and the seed it
    // leaves. Shared by the routing gate and, inside a restoration sub-solve, by an exhausted
    // elastic ladder.
    const auto take_rung = [&](RetryRung rung) {
        remember_unjudged_subproblem(st, mj);
        st.retry_rungs_used |= static_cast<std::uint8_t>(rung);
        switch (rung) {
        case RetryRung::kShrink:
            ++st.out.counters.diagnostics.qp_retry_rung_shrink;
            st.delta = shrunk_radius(st.delta);
            break;
        case RetryRung::kCold:
            ++st.out.counters.diagnostics.qp_retry_rung_cold;
            break;
        case RetryRung::kAlgebra:
            ++st.out.counters.diagnostics.qp_retry_rung_algebra;
            st.pending_rung = rung;
            break;
        case RetryRung::kRegularization:
            ++st.out.counters.diagnostics.qp_retry_rung_regularization;
            st.pending_rung = rung;
            break;
        case RetryRung::kNone:
            break;
        }
        // Seeded from the FAILED solve's ACTIVE SET (but R2, which is the cold start). On
        // kNumericalError the engine clears the multipliers
        // (walk_engine.h's exit semantics), so the seed carries
        // activity only -- which is all warm seeding uses, and
        // which on this path is the point: the engine's own
        // start-of-solve inertia repair sees a working set the
        // failed solve had to walk to, and can act on it at
        // iter == 0 where it could not mid-solve.
        //
        // A point the kernel left on its way to the failure is the better start, also than none. It
        // is taken with a smaller region only (take_left_end), so R2 then shrinks it too.
        const bool shrinks = rung == RetryRung::kShrink;
        if ((shrinks || !shrink_hits_floor(st.delta)) && take_left_end(st, mj)) {
            if (!shrinks) {
                st.delta = shrunk_radius(st.delta);
            }
        } else if (rung == RetryRung::kCold) {
            st.have_seed = false;
        } else {
            st.seed = std::move(mj.qs);
            st.seed.x.setZero(); // never re-center the radius; see WARM SEEDING
            st.have_seed = true;
        }
        if (recompute_after_qp_failure(st.eqb, st.out.equality_basis, st.ev, seam.lower(),
                                       seam.upper(), iter)) {
            st.subproblem_is_stale = true; // the retry rebuilds over the new split
            drop_row_coordinate_carries(st);
        }
    };
    // AFTER THE RUNGS, AN INFEASIBLE LINEARIZATION GOES TO THE ELASTIC LADDER,
    // entered as a working-set termination: a walk failure the routing gate below would
    // refuse (budget spent, no rung left) at h > feas_tol. Decided here, ahead of the
    // failure-step trial, because the elastic tier runs here.
    const bool rungs_exhausted_to_elastic =
        mj.walk_owns_this_qp && !stop_phase_on_qp_failure_ && linearization_violated &&
        (mj.qs.status == QpStatus::kNumericalError || mj.qs.status == QpStatus::kIterationLimit) &&
        !e2_termination_to_elastic && !bound_refusal_to_elastic &&
        !(st.qp_failures_in_a_row < opts_.advanced.max_consecutive_qp_failures &&
          qp_failure_is_retryable(st.qp, mj.qs, opts_.common.feasibility_tol) &&
          next_rung() != RetryRung::kNone);
    // THE LADDER ROW, beside (never in place of) the main QP's status. On the certified
    // fallback's route the main QP is the interior-point tier's, whose status at the escape is
    // `fallback_main_status`; the kInfeasible the fallback synthesizes on exhaustion is not it.
    const auto make_ladder_row = [](const ElasticLadderReport &report, SqpElasticEntry entry,
                                    QpStatus main_status, bool usable) {
        SqpElasticLadderRow lr;
        lr.entry = entry;
        lr.main_status = main_status;
        lr.rung_status = report.qp_status;
        lr.rho = report.rho_final;
        lr.rungs = report.rungs_climbed;
        lr.closed = report.closed;
        lr.reduced = report.reduced;
        lr.promises_f = report.promises_f;
        lr.slack_l1 = report.slack_l1;
        lr.exhausted = !usable;
        lr.rho_0 = report.rho_0;
        lr.minor_iterations = report.total_minor_iters;
        lr.factorizations = report.total_factorizations;
        return lr;
    };
    // THE FAILED-SUBPROBLEM ACCOUNTING, ONE SPELLING: `map_status` folds
    // kIterationLimit and kNumericalError into one SolveStatus, so each failed subproblem that
    // ends an attempt is counted by what it was (`qp_maxiter_exits` / `qp_numerical_exits`) and
    // traced as one `subproblem_failure`. Every exit that returns on a failed main subproblem
    // goes through these two: the shared block below and the exhausted-elastic no-restoration
    // exit above it. `k` is the driver's run of failures after the exit was handled; a notice
    // while the solve goes on, a warning when it ends the solve.
    const auto count_qp_failure = [&]() -> const char * {
        switch (mj.qs.status) {
        case QpStatus::kIterationLimit:
            ++st.out.counters.diagnostics.qp_maxiter_exits;
            return "iteration_limit";
        case QpStatus::kNumericalError:
        case QpStatus::kInexact: // resolved at the solve site; a failure if not
            ++st.out.counters.diagnostics.qp_numerical_exits;
            return "numerical_error";
        case QpStatus::kOptimal:
        case QpStatus::kInfeasible:
            break;
        }
        return nullptr;
    };
    const auto note_qp_failure = [&](const char *failure_s, bool ends_solve) {
        if (failure_s == nullptr) {
            return;
        }
        emit_message([&] {
            MessageTraceEvent m = make_sqp_message(MessageKind::kSubproblemFailure, iter);
            m.s = failure_s;
            m.k = st.qp_failures_in_a_row;
            m.severity = ends_solve ? MessageSeverity::kWarning : MessageSeverity::kNotice;
            return m;
        });
    };
    std::optional<SqpElasticLadderRow> ladder_row;
    if (mj.fallback_report && mj.qs.status != QpStatus::kInfeasible) {
        ladder_row = make_ladder_row(*mj.fallback_report, SqpElasticEntry::kIpqpFallback,
                                     mj.fallback_main_status, !projected_zero_refused);
    }
    // THE ROW OF THE MAJOR'S ANSWER, `mj.qs`, whatever answered.
    const auto describe_answer = [&] {
        mj.row.qp_solved = true;
        mj.row.elastic_applied = elastic_applied;
        mj.row.elastic_rho0_ceiling_hit = rho0_ceiling_hit;
        mj.row.ladder = ladder_row;
        mj.row.qp_status = mj.qs.status;
        mj.row.qp_inexact_reason = mj.qs.inexact_reason;
        mj.row.qp_inexact_disposition = mj.qs.inexact_disposition;
        mj.row.qp_second_order = report_of(mj.qs);
        // THE LADDER'S OWN COUNTS ON A RUNG-A-OWNED MAJOR: the fallback clears `qs.counters` to
        // keep the totals exact, so the report is where this row's two diagnostics live.
        mj.row.qp_minor_iters =
            mj.fallback_report ? mj.fallback_report->qp_minor_iters : mj.qs.counters.minor_iters;
        mj.row.qp_factorizations = mj.fallback_report ? mj.fallback_report->qp_factorizations
                                                      : mj.qs.counters.factorizations;
        mj.row.step_norm = mj.qs.x.size() > 0 ? mj.qs.x.lpNorm<Eigen::Infinity>() : 0.0;
        // I19-1 (report-only): the radius's own pins, read BEFORE the cap's are folded in. The
        // merged flag below is what every decision reads, exactly as before.
        mj.row.radius_binding =
            std::any_of(mj.qs.tr_active.begin(), mj.qs.tr_active.end(), [](bool b) { return b; });
        mj.row.cap_binding = release_step_limit_pins(mj.qs, st.step_limit_sides);
        // Both region flags read the SUBPROBLEM's trust-region and cap pins, deliberately, also
        // when the step is later projected onto the variable box (THE TRIAL'S BOX below). For x
        // inside its box the clamp moves a component only by what it crossed its own variable bound
        // (the QP engine's tolerance), so which pins limited the subproblem's step is the
        // subproblem's fact, and a step the radius held is not read as a zero step (nor its radius
        // as free) because the clamp shortened it. (From a start point left outside its bounds,
        // project_start_point = false, the clamp also moves the point onto the box, by as much as
        // it stood outside.)
        mj.row.region_limited =
            std::any_of(mj.qs.tr_active.begin(), mj.qs.tr_active.end(), [](bool b) { return b; });
    };
    const auto census_answer = [&] {
        // THE MODE-SELECTION TELEMETRY, here because THIS is where
        // `qs` is this major's answer -- the same statement block that gives
        // `region_limited` its meaning, which is the rule the six fields carry.
        census_major_activity(st.qp, mj.qs, st.prev_ineq_active, st.prev_bound_state,
                              st.activity_slack, mj.row);
        st.prev_ineq_active = mj.qs.ineq_active;
        st.prev_bound_state = mj.qs.bound_state;
        st.out.counters.diagnostics.active_set_delta_total += mj.row.active_set_delta;
        st.out.counters.diagnostics.active_set_delta_peak =
            std::max(st.out.counters.diagnostics.active_set_delta_peak, mj.row.active_set_delta);
        st.out.counters.diagnostics.weak_active_peak =
            std::max(st.out.counters.diagnostics.weak_active_peak, mj.row.weak_active_rows);
        st.out.counters.diagnostics.near_active_peak =
            std::max(st.out.counters.diagnostics.near_active_peak, mj.row.near_active_rows);
    };
    // THE FAILED SUBPROBLEM'S OWN STEP (SqpOptions::qp_failure_step).
    // A walk that failed at a dead end, a zero-motion exhaustion or its minor
    // cap still stands on a point of the subproblem's box, and on the CUTEst
    // TRAIN census that point is often a good step (a first-order point of a
    // face the walk could not certify, or a capped walk well under way). It
    // is offered to the UNCHANGED strategy as a trial, on the published
    // practice of using an unfinished QP iterate as the search direction:
    //   - gate: a usable p != 0, outside the full-step mode, whose model
    //     predicts a decrease or whose trial at least halves an h above
    //     feas_tol -- a step with neither is not one an SQP major would
    //     propose;
    //   - accepted: x + p is committed through the ordinary accept arm with
    //     the multipliers KEPT (the failed solve's are not trusted) and
    //     still subject to the complementarity conjunct, no radius growth
    //     and no SOC;
    //   - rejected: an ordinary rejection, so the routing below shrinks and
    //     reseeds as before but does NOT charge `max_consecutive_qp_failures`, which
    //     bounds majors that produced no judgeable step. The radius floor
    //     bounds the rejections, as it bounds every other run of them.
    //     A kRestore verdict is DELIBERATELY a rejection here, not a
    //     restoration request: the step is the failed subproblem's, not a
    //     solved one, so a failed trial is no evidence the linearization is
    //     inconsistent; the routing (and its radius floor) decides instead.
    // A bound refusal (certificate_bound_refusals > 0) is never offered: its step is known
    // past the trust-region window, and a trial would not enforce it. A row refusal
    // (certificate_row_refusals > 0) is not a point of the subproblem's feasible set.
    // A refused projected zero step (THE PROJECTED ZERO STEP above) is not offered: its step,
    // already the projected one, is a zero step, which is no step to judge.
    // Nothing is certified here: the loop's KKT test is the only certificate.
    bool failure_step_offered = false;
    bool failure_step_rejected = false;
    const auto offer_failure_step = [&]() -> bool {
        failure_step_offered = true;
        if (opts_.advanced.qp_failure_step && mj.walk_owns_this_qp && !projected_zero_refused &&
            st.full_step_funnel == nullptr &&
            mj.qs.counters.diagnostics.certificate_bound_refusals == 0 &&
            mj.qs.counters.diagnostics.certificate_row_refusals == 0 &&
            qp_failure_is_retryable(st.qp, mj.qs, opts_.common.feasibility_tol) &&
            mj.qs.x.lpNorm<Eigen::Infinity>() > 0.0) {
            // THE TRIAL'S BOX (v0.2.2), as at the ordinary trial below: the step offered is the
            // projected one, priced as such. It replaces `qs.x` only if it is taken; a rejected
            // offer leaves the failed subproblem's own answer to the routing below.
            Vec p_failure = mj.qs.x;
            const detail::BoxProjectedStep b = detail::project_step_onto_box(
                st.x, seam.lower(), seam.upper(), p_failure, mj.x_trial);
            count_box_projection(st.out.counters.diagnostics.experimental, b);
            const double pred = st.qn_bridge ? st.qn_bridge->predicted_decrease(st.qp, p_failure)
                                             : predicted_decrease(st.qp, p_failure);
            mj.ev_trial = trial_values(seam, mj.x_trial, st.out.evaluation_errors);
            const double h_trial = constraint_violation_l1(mj.ev_trial);
            // The violation arm needs a violation to reduce: at h <= feas_tol it
            // would admit any step that stays feasible, an ascent step included.
            if (pred > 0.0 || (mj.off_rows(mj.row.violation_l1, opts_.common.feasibility_tol) &&
                               h_trial <= kFailureStepViolationFactor * mj.row.violation_l1)) {
                mj.ctx.f_old = st.ev.f;
                mj.ctx.f_new = mj.ev_trial.f;
                mj.ctx.h_old = mj.row.violation_l1;
                mj.ctx.h_new = h_trial;
                mj.ctx.pred_df = pred;
                mj.ctx.tr_active = mj.row.region_limited;
                mj.ctx.rejections_at_iterate = st.rejections_at_iterate;
                ++st.out.counters.diagnostics.qp_failure_steps_judged;
                kernel_counts_.last_points_judged += mj.kernel_failed ? 1 : 0;
                const StepVerdict verdict = judge_trial(st, seam, mj.ctx, mj.x_trial, mj.ev_trial);
                mj.judged = true;
                st.asked.clear();
                if (verdict == StepVerdict::kAcceptObjectiveStep ||
                    verdict == StepVerdict::kAcceptFeasibilityStep) {
                    ++st.out.counters.diagnostics.qp_failure_steps_accepted;
                    kernel_counts_.last_points_accepted += mj.kernel_failed ? 1 : 0;
                    if (b.step_changed) {
                        mj.qs.x = std::move(p_failure);
                        mj.row.step_norm = mj.qs.x.lpNorm<Eigen::Infinity>();
                    }
                    mj.row.verdict = verdict;
                    mj.failure_step = true;
                    st.qp_failures_in_a_row = 0;
                    st.retry_rungs_used = 0;
                    st.pending_rung = RetryRung::kNone;
                    st.retry_fp_valid = false;
                    return true;
                }
                failure_step_rejected = true;
            }
            ++st.out.counters.diagnostics.evals_values; // the trial was evaluated and not taken
        }
        return false;
    };
    // THE ORDER AFTER A REFUSAL OF THE KERNEL with no walk behind it (use_active_set_kernel): its
    // last point as a trial, at every refusal; then a smaller radius or a cold start, each once
    // until an answer (next_rung), where the kernel is asked again; then, off the rows, the elastic
    // ladder; then the end. So where no rung is left the point is offered here, ahead of the
    // ladder: it stands on rows that the ladder would relax. Not taken, it leaves this major to the
    // ladder. A subproblem that is proved infeasible has no such point and goes there at once.
    if (mj.kernel_failed && rungs_exhausted_to_elastic) {
        const SqpMajorRow untold = mj.row;
        describe_answer();
        if (offer_failure_step()) {
            census_answer();
            note_qp_failure(count_qp_failure(), false);
            push_history(mj.row);
            return MajorOutcome::kCommitAccepted;
        }
        mj.row = untold;
    }
    if (mj.qs.status == QpStatus::kInfeasible || e2_termination_to_elastic ||
        bound_refusal_to_elastic || rungs_exhausted_to_elastic) {
        const QpStatus main_qp_status = mj.fallback_report ? mj.fallback_main_status : mj.qs.status;
        mj.row.kernel_step = false; // from here on the step is the ladder's, if there is one
        const SqpElasticEntry entry =
            mj.fallback_report                      ? SqpElasticEntry::kIpqpFallback
            : mj.qs.status == QpStatus::kInfeasible ? SqpElasticEntry::kVerifiedInfeasible
            : bound_refusal_to_elastic              ? SqpElasticEntry::kRefusedCertificate
                                                    : SqpElasticEntry::kWorkingSetTermination;
        // The window the ORIGINAL solve was given, folded into the
        // elastic problem's own box: `delta` is what the driver
        // passed through QpSolveOverrides, and opts_.qp.trust_region_radius is
        // what the engine would have resolved the +inf sentinel to.
        // FINITE on the shipped path: `delta` starts at trust_region_initial.
        const double window = std::min(st.delta, opts_.qp.trust_region_radius);
        const ElasticSeedSource elastic_seed_source{
            &mj.qs, nullptr,
            kernel_alone(st) ? std::optional<double>(mj.kkt.feasibility) : std::nullopt,
            st.eqb.basis.reduces() ? &st.ev : nullptr};
        QpSolveOverrides rung_accuracy; // THE ROW-ACCURACY CAP (sqp_solver_impl.h)
        set_row_accuracy(st, rung_accuracy);
        // CONSUMED, NEVER RE-RUN: `++elastic_activations` lives inside the ladder, so a
        // second run on the fallback's own report would double-charge the activation.
        std::optional<detail::ElasticRungKernel> rung_kernel = elastic_rung_kernel(st);
        if (rung_kernel) {
            rung_kernel->row_limit =
                detail::qp_row_limit({st.qp, st.x, window, st.solve_scaling,
                                      opts_.common.feasibility_tol, opts_.qp.feasibility_tol,
                                      /*rung=*/true});
        }
        const detail::CallerRowUnits row_units = detail::caller_row_units(
            st.solve_scaling, st.eqb.basis.reduces() ? &st.eqb.basis.retained() : nullptr);
        const ElasticLadderReport report =
            mj.fallback_report
                ? std::move(*mj.fallback_report)
                : run_elastic_ladder(
                      *engine_, st.qp, elastic_seed_source, window, opts_, st.out.counters,
                      std::nullopt, ipqp_trace_, elastic_rung_tier(),
                      st.qn_bridge ? &*st.qn_bridge : nullptr, rung_accuracy.row_accuracy_cap,
                      rung_accuracy.row_accuracy_eq_rows, dual_sign_units(), &inner_failures_,
                      elastic_stop(), rung_kernel ? &*rung_kernel : nullptr, &row_units);
        if (detail::stop_flag_set(qp_stop_)) [[unlikely]] {
            return abandon_stopped_qp(true);
        }
        rho0_ceiling_hit = report.rho0_ceiling_hit;
        bool ladder_usable = report.usable;
#ifdef HVEN_TESTING
        if (seam_exhaust_elastic) {
            ladder_usable = false;
        }
        if (!is_restoration_sub_driver_ &&
            detail::testing::SqpLadderSeam::exhaust_main_elastic > 0) {
            --detail::testing::SqpLadderSeam::exhaust_main_elastic;
            ladder_usable = false;
        }
#endif
        // THE PROJECTED ZERO STEP ON THE ELASTIC TIER (v0.2.2; projection_zeroes_step). Above
        // feas_tol a zero elastic step is already exhaustion (zero_elastic_exhaustion below: a
        // restoration request with no candidate), so nothing is committed unjudged there and that
        // route is left as it is. At h <= feas_tol a zero elastic step is the ordinary unjudged
        // zero-step commit, so an elastic step above the no-motion tolerance that the box
        // projection turns into a zero step takes the main subproblem's two rules: committed as
        // that zero step when x passes the convergence test with the elastic answer's
        // multipliers (test_answer), the projected step committed on the main subproblem's
        // terms, else refused by this tier's own route for an
        // answer it cannot use, the exhausted ladder below, with its step replaced by the
        // projected one and no elastic candidate offered (that step is a zero step). Counted in
        // sqp.box_projection_refused_steps.
        std::optional<QpSolution> elastic_answer;
        bool elastic_projected_zero_refused = false;
        double elastic_projected_norm = 0.0;
#ifdef HVEN_TESTING
        // THE TRIAL'S BOX, ELASTIC (v0.2.2): a chosen step in place of the elastic answer's.
        const auto replace_elastic_step = [&](QpSolution &answer) {
            if (detail::testing::SqpLadderSeam::replace_elastic_answers > 0 &&
                !is_restoration_sub_driver_ &&
                static_cast<Index>(detail::testing::SqpLadderSeam::replacement_step.size()) ==
                    answer.x.size()) {
                --detail::testing::SqpLadderSeam::replace_elastic_answers;
                ++detail::testing::SqpLadderSeam::replaced_elastic_answers;
                answer.x = Eigen::Map<const Vec>(
                    detail::testing::SqpLadderSeam::replacement_step.data(),
                    static_cast<Index>(detail::testing::SqpLadderSeam::replacement_step.size()));
            }
        };
#endif
        if (ladder_usable && !mj.off_rows(mj.row.violation_l1, opts_.common.feasibility_tol)) {
            elastic_answer = elastic_project(report.elastic, st.qp, report.qs_e,
                                             /*carry_multipliers=*/report.closed);
#ifdef HVEN_TESTING
            replace_elastic_step(*elastic_answer);
#endif
            if (projection_zeroes_step(
                    st.x, seam.lower(), seam.upper(), *elastic_answer,
                    region_limited_after_pins(*elastic_answer, st.step_limit_sides),
                    opts_.qp.feasibility_tol)) {
                const detail::TestReading reading = test_answer(st, seam, *elastic_answer);
                if (reading == detail::TestReading::kPasses) {
                    projected_zero_commit = true;
                    ++detail::exp_slot(st.out.counters.diagnostics.experimental,
                                       detail::kExpSlotSqpBoxProjectionConvergedSteps);
                } else if (reading == detail::TestReading::kBoundProductsOnly &&
                           projected_step_passes(st, seam, *elastic_answer)) {
                    keep_projected_step = true;
                } else {
                    Vec x_box;
                    (void)detail::project_step_onto_box(st.x, seam.lower(), seam.upper(),
                                                        elastic_answer->x, x_box);
                    elastic_projected_norm = elastic_answer->x.lpNorm<Eigen::Infinity>();
                    ladder_usable = false;
                    elastic_projected_zero_refused = true;
                    ++detail::exp_slot(st.out.counters.diagnostics.experimental,
                                       detail::kExpSlotSqpBoxProjectionRefusedSteps);
                }
            }
        }

        const SqpElasticLadderRow lr =
            make_ladder_row(report, entry, main_qp_status, ladder_usable);
        ladder_row = lr;

        if (!ladder_usable) {
            emit_message([&] {
                MessageTraceEvent m = make_sqp_message(MessageKind::kElasticExhausted, iter);
                m.k = report.rungs_climbed;
                m.ladder = lr;
                return m;
            });
            mj.row.qp_solved = true;
            mj.row.elastic_applied = true;
            mj.row.elastic_rho0_ceiling_hit = rho0_ceiling_hit;
            mj.row.ladder = ladder_row;
            // The MAIN QP's status; the final rung's is in `ladder`. Its inexact reason and
            // disposition travel with it: the IPQP fallback's own status (`fallback_main_status`)
            // is never kInexact, so on that route both are absent.
            mj.row.qp_status = main_qp_status;
            mj.row.qp_inexact_reason = mj.fallback_report ? std::nullopt : mj.qs.inexact_reason;
            mj.row.qp_inexact_disposition =
                mj.fallback_report ? std::nullopt : mj.qs.inexact_disposition;
            mj.row.qp_second_order = mj.fallback_report ? std::nullopt : report_of(mj.qs);
            mj.row.qp_minor_iters = report.qp_minor_iters;
            mj.row.qp_factorizations = report.qp_factorizations;
            // DIAGNOSTIC ONLY, exactly as on a routed-failure row: no
            // step was taken from here. A refused projected zero step reports its projected step.
            mj.row.step_norm =
                elastic_projected_zero_refused ? elastic_projected_norm : report.step_norm;
            mj.row.verdict = StepVerdict::kRestore;
            // THE ELASTIC CANDIDATE: `p_elastic` is a STEP,
            // so the offer is x + p clamped into the wrapper's own box; a
            // ZERO step is no offer -- it IS x, and "taken" would be a lie. Nor is a refused
            // projected zero step (above): clamped, it is a zero step too.
            const bool have_p = !elastic_projected_zero_refused &&
                                report.p_elastic.size() == st.n &&
                                report.p_elastic.lpNorm<Eigen::Infinity>() > 0.0;
            const Vec x_elastic =
                have_p
                    ? Vec((st.x + report.p_elastic).cwiseMax(seam.lower()).cwiseMin(seam.upper()))
                    : Vec();
            RestorationCandidate elastic_cand;
            if (have_p && opts_.advanced.restoration_elastic_seed) {
                elastic_cand.x = &x_elastic;
            }
            // After a refusal that walked to kInfeasible, `report` is
            // the SECOND ladder's (floor rho), so this offer is its step.
            // KLV Algorithm 5's authoritative trigger.
            //
            // PUSHED AFTER THE CALL: the call decides
            // `row.restoration_seed_used`, and the row must reach both
            // `history` and the stream with its final value.
            // AN EXHAUSTED LADDER INSIDE THE PHASE IS A ROUTED FAILURE FIRST:
            // its nested restoration request is always refused, so a rung left at this
            // iterate is tried before it. The curvature switch still reads the refusal.
            //
            // THE SAME IN THE MAIN DRIVER WHEN NOTHING ELSE IS LEFT (qp-degen D3): the two exits
            // below that end the solve at once -- the no-restoration-at-a-feasible-point rule
            // (G2), and a restoration request the entry rule refuses (no step accepted since the
            // last resume, or the entry cap spent; or restoration not allowed) -- are taken only
            // after the rungs left at this iterate. Prior art: at a QP failure at a feasible point,
            // shrink, then a terminal exit (docs/notes/2026-12-restoration-invariant.md section 4).
            // A request restoration would service keeps its place (KLV's trigger).
            const bool ladder_exit_is_terminal =
                is_restoration_sub_driver_ || !allow_restoration_ ||
                (subproblem_failure_at_feasible_point(mj) && !mj.fallback_report) ||
                !detail::restoration_entry_admissible(
                    st.resto.entries, opts_.advanced.max_restoration_entries,
                    st.out.counters.steps_accepted, st.resto.accepted_at_resume);
            if (ladder_exit_is_terminal && !stop_phase_on_qp_failure_ && mj.walk_owns_this_qp &&
                st.qp_failures_in_a_row < opts_.advanced.max_consecutive_qp_failures &&
                mj.qs.x.size() == st.qp.n() && mj.qs.x.allFinite()) {
                const RetryRung rung = next_rung();
                if (rung != RetryRung::kNone &&
                    !(rung == RetryRung::kShrink && shrink_hits_floor(st.delta))) {
                    ++st.qp_failures_in_a_row;
                    ++st.out.counters.qp_failures_routed;
                    st.out.counters.diagnostics.qp_failures_in_a_row_peak =
                        std::max(st.out.counters.diagnostics.qp_failures_in_a_row_peak,
                                 st.qp_failures_in_a_row);
                    // THE FAILED-SUBPROBLEM ACCOUNTING, as at every exit on a failed main
                    // subproblem: counted by what it was, traced once, a notice (the solve goes
                    // on).
                    note_qp_failure(count_qp_failure(), false);
                    ++st.rejections_at_iterate;
                    ++st.counted_run_at_iterate;
                    ++st.out.counters.rejected_steps;
                    count_rejection(st.out.counters, detail::RejectCause::kNone,
                                    st.counted_run_at_iterate);
                    mj.row.verdict = StepVerdict::kReject;
                    push_history(mj.row);
                    take_rung(rung);
                    return MajorOutcome::kContinue;
                }
            }
            // NO RESTORATION FOR A SOLVER FAILURE AT A FEASIBLE POINT. The main QP
            // failed (a solver failure, not a verified-infeasible linearization) at a point the
            // convergence test already calls feasible, and the elastic tier could not finish it
            // either: restoration has nothing to restore there -- it resumes at once, resets the
            // radius and hands the same QP back, up to `max_restoration_entries` times. Ends as
            // the subproblem failure it is (IPOPT refuses restoration at an almost-feasible point;
            // Uno enters it only on an infeasible subproblem).
            if (subproblem_failure_at_feasible_point(mj) && !mj.fallback_report) {
                mj.row.verdict = StepVerdict::kReject;
                note_qp_failure(count_qp_failure(), true);
                push_history(mj.row);
                return end_with_attempt(MajorOutcome::kFinishQpFailure);
            }
            const RestorationOutcome elastic_outcome =
                enter_restoration(st, mj, seam, bridge, iter, elastic_cand);
            // THE PHASE'S CURVATURE SWITCH, SECOND TRIGGER. Inside a
            // restoration sub-solve told to switch, this request is the NESTED one, which is
            // always refused: the sub-solve would end numerical_error here. Counted as a switch
            // instead, so the parent restarts the phase from this unmoved iterate on the
            // regularized model. The sub-solve's own exit is unchanged (the refusal's
            // kNumericalError, this kRestore row), and so is the elastic tier's place ahead of
            // it: only a ladder that is exhausted reaches here.
            if (elastic_outcome == RestorationOutcome::kRefused && stop_phase_on_qp_failure_ &&
                !allow_restoration_) {
                ++st.out.counters.diagnostics.restoration_curvature_switches;
            }
            // THE PARENT'S LATCH, READ BEFORE THIS ROW'S OWN EVENT FIRES.
            // A stop taken INSIDE the restoration
            // sub-solve -- through the forwarder, or as the sub-solve's own
            // kInterrupted arriving in the status switch -- has already set it,
            // and the parent must then exit kInterrupted on EVERY
            // restoration-return arm (except that a stop on a
            // CONVERGED phase's terminal row is cleared by enter_restoration on the
            // exits, and the verdict it reached there is the exit). Read ABOVE the push for the
            // same reason the exit conjunction reads it above its own: a kStop returned on THIS
            // row, which is the public call's terminal row on the kExited routes, is a no-op.
            mj.interrupted_exit = st.interrupted;
            mj.token_exit = st.token_interrupt;
            mj.row.restoration_entered = elastic_outcome != RestorationOutcome::kRefused;
            push_history(mj.row);
            if (elastic_outcome == RestorationOutcome::kResumed) {
                return MajorOutcome::kContinue;
            }
            // qs_e (the elastic re-solve) is in the AUGMENTED
            // (original + slack) variable space, so it is never a
            // valid activity source here -- THE SEED IS THE FALLBACK, which
            // is why this exit's tag is kFinishRestorationSeed and not the
            // kFinishRestorationQp the other three restoration exits use.
            return end_with_attempt(MajorOutcome::kFinishRestorationSeed);
        }

        mj.qs = elastic_answer ? std::move(*elastic_answer)
                               : elastic_project(report.elastic, st.qp, report.qs_e,
                                                 /*carry_multipliers=*/report.closed);
#ifdef HVEN_TESTING
        if (mj.row.violation_l1 > opts_.common.feasibility_tol) {
            replace_elastic_step(mj.qs);
        }
#endif
        elastic_applied = true;
        elastic_weight_exhausted = report.weight_exhausted;
        mj.relaxed_step_open = !report.closed_in_solver_units;
    }

    describe_answer();
    census_answer();

    if (mj.qs.status != QpStatus::kOptimal) {
        // THE EXIT, COUNTED FOR WHAT IT IS. `map_status`
        // folds kIterationLimit and kNumericalError into one SolveStatus, and
        // `rejected_steps` conflates a routed failure with a strategy rejection
        // by design -- so without these two fields a subproblem that ran out of
        // minors and one whose factorization failed are the same number in
        // every column a consumer can see. Counted HERE, at the site
        // map_status' own verdict is read from, so the counters and the
        // returned status cannot disagree -- which also means an attempt the
        // cap retry above RESCUED is not counted here at all: the retry
        // replaced it as this major's answer before this block ran, and
        // `qp_cap_retries` is what records it. The pair is exact:
        // qp_maxiter_exits + qp_cap_retries is the number of capped subproblem
        // ATTEMPTS. kInfeasible reaches neither field: the elastic tier
        // consumed it one block above -- as it does a dependency-blocker-terminated
        // kNumericalError at h > feas_tol. A NON-FINITE subproblem
        // reaches neither either: it ends the solve numerical_error before any
        // kernel runs, counted by `nonfinite_subproblems` -- the THIRD source
        // of that status.
        // One `subproblem_failure` per counted exit; `k` is the driver's run of failures after the
        // exit was handled; a notice while the solve goes on, a warning when it ends the solve.
        const char *const failure_s = count_qp_failure();
        const auto note_failure = [&](bool ends_solve) { note_qp_failure(failure_s, ends_solve); };
        // THE PHASE'S CURVATURE SWITCH (SqpOptions::restoration_curvature ==
        // kModelThenRegularized). On a restoration sub-driver told to, the first walk
        // subproblem that fails on the exact model ends this sub-solve at its iterate, which
        // has not moved: the parent restarts the phase there on the regularized model, whose
        // subproblems are convex. Nothing is claimed; the row is a rejection.
        if (stop_phase_on_qp_failure_ && mj.walk_owns_this_qp) {
            ++st.out.counters.diagnostics.restoration_curvature_switches;
            ++st.out.counters.rejected_steps;
            count_rejection(st.out.counters, detail::RejectCause::kNone,
                            st.counted_run_at_iterate + 1);
            note_failure(false);
            push_history(mj.row);
            return end_with_attempt(MajorOutcome::kFinishQpFailure);
        }
        // THE FAILED SUBPROBLEM'S OWN STEP, unless it was offered ahead of the ladder.
        if (!failure_step_offered && offer_failure_step()) {
            note_failure(false);
            push_history(mj.row);
            return MajorOutcome::kCommitAccepted;
        }
        // SUBPROBLEM FAILURE ROUTING (see this header's note). A
        // failure that still handed back a usable iterate is a
        // property of THIS SUBPROBLEM AT THIS RADIUS, and the loop
        // already owns the instrument that changes it without moving
        // the iterate. Note what is NOT done: the returned step is
        // never taken and never judged -- the strategy is not
        // consulted at all, because there is no certified step to
        // judge -- so `row.verdict` keeps its kReject default, which
        // is the accurate description of what happened to this trial.
        //
        // THE BUDGET. `qp_failures_in_a_row <
        // opts_.max_consecutive_qp_failures` is the gate `== 0` used to be, and at a
        // budget of 1 it is that expression exactly: the first failure at an
        // iterate is routed, the second ends the solve. The SHIPPED budget is 3,
        // measured on the CUTEst TRAIN 23
        // (docs/notes/data/2026-09-m7-w2-m1-qp-cap/). A higher budget buys more
        // shrink-and-retry passes at ONE iterate and nothing else --
        // the radius floor below still converts a shrink that would cross
        // `trust_region_min` into a restoration request, at every budget.
        if (st.qp_failures_in_a_row < opts_.advanced.max_consecutive_qp_failures &&
            qp_failure_is_retryable(st.qp, mj.qs, opts_.common.feasibility_tol)) {
            // THE REPLAY GUARD: an attempt whose outcome equals the one before
            // it at this iterate is the same failure. Counted, not charged; the ladder moves on.
            // An attempt that ended in an exception has no outcome to compare.
            RetryFingerprint fp = RetryFingerprint::of(mj.qs);
            const bool replay = st.retry_fp_valid && !mj.qs.x_stands_in && fp == st.retry_fp;
            st.retry_fp = std::move(fp);
            st.retry_fp_valid = !mj.qs.x_stands_in;
            if (replay) {
                ++st.out.counters.diagnostics.qp_retry_replays;
            }
            if (!failure_step_rejected && !replay) {
                ++st.qp_failures_in_a_row;
            }
            // The two halves: the routed failures summed, and the longest
            // run of them this solve reached. The peak is folded with max like
            // active_set_delta_peak, and counts ADMITTED failures only -- the
            // one the gate refuses is the exit, not a run.
            ++st.out.counters.qp_failures_routed;
            st.out.counters.diagnostics.qp_failures_in_a_row_peak = std::max(
                st.out.counters.diagnostics.qp_failures_in_a_row_peak, st.qp_failures_in_a_row);
            note_failure(false);
            ++st.rejections_at_iterate;
            ++st.counted_run_at_iterate;
            ++st.out.counters.rejected_steps;
            count_rejection(st.out.counters, detail::RejectCause::kNone, st.counted_run_at_iterate);
            // THE RUNG, or none left at this iterate.
            const RetryRung rung = next_rung();
            // THE RADIUS FLOOR applies to a ROUTED failure
            // exactly as to a judged rejection: both are "the radius
            // was shrunk here and the iterate did not move", and the
            // floor is a statement about the radius, not about which
            // mechanism last lowered it. A failure with no rung left is
            // decided by the same rule: nothing below it
            // changes this QP.
            if (rung == RetryRung::kNone ||
                (rung == RetryRung::kShrink && shrink_hits_floor(st.delta))) {
                // THE TRUST-REGION FLOOR EXIT: at a feasible point
                // whose failed QP promised nothing above the rounding floor, restoration
                // is a no-op that resets the radius only to collapse it again.
                // Priced on the step projected onto the box around x (THE TRIAL'S BOX), as the
                // failure-step offer above prices it.
                // A step that stands in for one the engine did not give predicts nothing: `pred`
                // stays NaN, which refuses the exit. Nor does the point at which the kernel gave up
                // bound what the model promises.
                const bool usable_x = mj.qs.x.size() == st.qp.n() && mj.qs.x.allFinite() &&
                                      !mj.qs.x_stands_in && !mj.kernel_failed;
                double pred = std::numeric_limits<double>::quiet_NaN();
                if (usable_x) {
                    Vec p_floor = mj.qs.x;
                    Vec x_floor;
                    (void)detail::project_step_onto_box(st.x, seam.lower(), seam.upper(), p_floor,
                                                        x_floor);
                    pred = st.qn_bridge ? st.qn_bridge->predicted_decrease(st.qp, p_floor)
                                        : predicted_decrease(st.qp, p_floor);
                }
                if (trust_region_floor_exit(mj, st.ev.f, pred)) {
                    ++st.out.counters.diagnostics.trust_region_floor_exits;
                    st.exit_reason = StopReason::kTrustRegionFloor;
                    push_history(mj.row);
                    return end_with_attempt(MajorOutcome::kFinishQpFailure);
                }
                // NO RESTORATION FOR A SOLVER FAILURE AT A FEASIBLE POINT (the
                // elastic requester above states the rule): the retry ladder is spent, and the
                // exit is this failed subproblem's own.
                if (subproblem_failure_at_feasible_point(mj)) {
                    note_failure(true);
                    push_history(mj.row);
                    return end_with_attempt(MajorOutcome::kFinishQpFailure);
                }
                if (st.qn) {
                    qn_reset(*st.qn, *st.qn_bridge, st.qn_skip_streak,
                             detail::ResetReason::kRadiusFloor, st.out.counters);
                }
                // PUSHED AFTER THE CALL, as at every request site.
                const RestorationOutcome outcome = enter_restoration(st, mj, seam, bridge, iter);
                // The parent's latch, read before this row's own event fires;
                // see the elastic requester above.
                mj.interrupted_exit = st.interrupted;
                mj.token_exit = st.token_interrupt;
                mj.row.restoration_entered = outcome != RestorationOutcome::kRefused;
                push_history(mj.row);
                if (outcome == RestorationOutcome::kResumed) {
                    return MajorOutcome::kContinue;
                }
                // `mj.qs` is THIS failed solve's own activity, in the
                // ORIGINAL variable space, describing the region
                // around x -- see WARM SEEDING above for why that is
                // meaningful even though the solve failed. Not used
                // if restoration moved x away from it, which is exactly what
                // the caller's kFinishRestorationQp arm decides.
                return end_with_attempt(MajorOutcome::kFinishRestorationQp);
            }
            push_history(mj.row);
            take_rung(rung);
            // THE SHRINK AND THE SEED ARE THIS MAJOR'S OWN WORK and are done
            // BEFORE the outcome leaves: the caller only advances the loop.
            return MajorOutcome::kContinue;
        }
        note_failure(true);
        push_history(mj.row);
        // No restoration was consulted on this path -- x is still
        // the pre-trial iterate `mj.qs` was solved at, so its own
        // activity (bound_state/ineq_active) is exactly the region
        // around the point being returned. The caller finalizes this exit
        // from `mj.qs.status` and from that activity.
        return end_with_attempt(MajorOutcome::kFinishQpFailure);
    }
    st.qp_failures_in_a_row = 0;
    st.retry_rungs_used = 0;
    st.pending_rung = RetryRung::kNone;
    st.retry_fp_valid = false;

    // THE TRIAL POINT, VALUES ONLY FIRST (the eval-economics
    // rule). funnel.h's judge() reads StepContext, and every
    // field of it (f_old/f_new/h_old/h_new/pred_df/tr_active/
    // rejections_at_iterate -- confirmed against funnel.h's
    // own struct) comes from f/cE/cI or from the QP already solved,
    // NEVER from a gradient or a Jacobian; build_soc_subproblem below
    // reads only ev.ce/ev.ci and ev_trial.ce/ev_trial.ci for the same
    // reason. So the trial is evaluated through eval_nlp_values here,
    // and stays that way through every REJECTED outcome (including a
    // rejected-then-SOC-rejected one) -- on a rejection-heavy
    // fixture this is the entire saving, since the rejected majority
    // never pays for a gradient or a Jacobian it was always going to
    // throw away. ONE EXCEPTION IS AN ACCEPTANCE (a second, the
    // restoration seed, is at the request sites below): an accepted
    // trial's `ev_trial` becomes the next iterate's `ev` (see MODEL
    // EVALUATION), which the convergence test and the next
    // subproblem both need in full -- so the direct-accept branch
    // below (the ACCEPTED... section's `else`) upgrades it in place
    // (upgrade_to_full) the moment that is known, and a SOC-promoted
    // acceptance upgrades `ev_soc` instead, right where its own
    // promotion is decided -- `ev_trial` in that case is never
    // upgraded at all, because nothing downstream ever reads it
    // again.
    //
    // THE TRIAL'S BOX (v0.2.2; project_step_onto_box). The subproblem's step is off its box by
    // the QP engine's own tolerance, so x + p can leave the variable bounds, and a model that is
    // undefined outside them (sqrt or log at a bound) would be evaluated there. The step is
    // projected onto the box around x and the trial formed from it, so the trial is inside the
    // bounds exactly; `qs.x` holds the projected step from here on, and everything below reads
    // it: the step norm (the zero-step test, the radius updates), the predicted decrease, the
    // linearized violation and the second-order correction's right-hand side. The multipliers
    // stay the subproblem's. When nothing is clamped `qs.x` and the trial are bitwise what they
    // were, so a solve in which no projection fires is unchanged.
    //
    // A PROJECTED ZERO STEP IS x ITSELF. When the projection changed a step that was already a
    // zero step by the test below (not region-limited, within qp_no_motion_tol) and is one still,
    // what is left of it is the subproblem's rounding residue less the coordinates the clamp
    // removed, not a step the subproblem chose: the trial is x (p' := 0), KLV's d = 0. So is a
    // step above the tolerance that the projection turns into a zero step at a point the
    // convergence test passes with the answer's multipliers (projected_zero_commit, THE
    // PROJECTED ZERO STEP above); where that test fails such a step never reaches here on the
    // main subproblem or below feas_tol on the elastic tier (it is refused above). An elastic one
    // above feas_tol keeps its projected remainder; an elastic zero step above feas_tol is asked
    // after this block before it is routed as exhaustion. A zero step the projection did not change
    // is committed as it stands (x + p, p within the tolerance), with the subproblem's multipliers,
    // and the next major's convergence test asks exactly that pair, so nothing is asked of it here.
    // So is a projected step whose end passes the test where only the bounds' products keep x from
    // passing (keep_projected_step).
    {
        const double raw_norm = mj.row.step_norm;
        const detail::BoxProjectedStep b =
            detail::project_step_onto_box(st.x, seam.lower(), seam.upper(), mj.qs.x, mj.x_trial);
        count_box_projection(st.out.counters.diagnostics.experimental, b);
        if (b.step_changed) {
            mj.row.step_norm = mj.qs.x.size() > 0 ? mj.qs.x.lpNorm<Eigen::Infinity>() : 0.0;
            const bool raw_zero = raw_norm <= qp_no_motion_tol(opts_.qp.feasibility_tol, raw_norm);
            if (!mj.row.region_limited &&
                (projected_zero_commit || keep_projected_step || raw_zero) &&
                mj.row.step_norm <= qp_no_motion_tol(opts_.qp.feasibility_tol, mj.row.step_norm)) {
                // A STEP ONTO A BOUND, NOT REPLACED BY ZERO: where only the bounds' price times
                // distance keeps x from passing with these multipliers and the projected step's
                // end passes, zero would leave x refused at every major.
                if (!projected_zero_commit && !keep_projected_step && mj.row.step_norm > 0.0) {
                    keep_projected_step =
                        test_answer(st, seam, mj.qs) == detail::TestReading::kBoundProductsOnly &&
                        projected_step_passes(st, seam, mj.qs);
                }
                if (!keep_projected_step) {
                    mj.qs.x.setZero();
                    mj.x_trial = st.x;
                    mj.row.step_norm = 0.0;
                }
            }
        }
    }
    // AN ELASTIC ZERO STEP AT h > feas_tol IS ASKED BEFORE IT IS CALLED EXHAUSTED
    // (zero_elastic_exhaustion below), whether or not the projection changed it: h is the rows'
    // summed violation, the test reads each row's. Where only the bounds' products keep x from
    // passing and the end of the step passes, the step is kept. Where x passes the whole test
    // with these multipliers, the zero step is committed as x itself: such a point is not sent to
    // restoration, bounds or none.
    bool elastic_zero_passes = false;
    if (elastic_applied && !keep_projected_step && !projected_zero_commit &&
        !mj.row.region_limited && mj.off_rows(mj.row.violation_l1, opts_.common.feasibility_tol) &&
        mj.row.step_norm <= qp_no_motion_tol(opts_.qp.feasibility_tol, mj.row.step_norm)) {
        const detail::TestReading reading = test_answer(st, seam, mj.qs);
        if (reading == detail::TestReading::kBoundProductsOnly) {
            keep_projected_step = projected_step_passes(st, seam, mj.qs);
        } else if (reading == detail::TestReading::kPasses) {
            mj.qs.x.setZero();
            mj.x_trial = st.x;
            mj.row.step_norm = 0.0;
            elastic_zero_passes = true;
        }
    }
#if defined(HVEN_HAS_QP_KERNEL)
    // The kernel gave no answer, and the walk's step is above the model's value at p = 0, which
    // meets every linearized row, by more than its own errors cost: no trial is formed from
    // such a step. It is an ordinary rejection, with the radius below the step, and not a failed
    // subproblem.
    if (mj.kernel_refused && !elastic_applied) {
        switch (compare_walk_step(st, mj, seam)) {
        case WalkStep::kTake:
            break;
        case WalkStep::kZeroStep:
            // The step is thrown away, and with it its activity: the seed and the exported warm
            // start have that of 0.
            detail::make_zero_step(st.qp, mj.qs);
            mj.x_trial = st.x;
            mj.row.step_norm = 0.0;
            mj.row.region_limited = false;
            mj.row.radius_binding = false;
            mj.row.cap_binding = false;
            break;
        case WalkStep::kReject: {
            mj.row.verdict = StepVerdict::kReject;
            ++st.rejections_at_iterate;
            ++st.counted_run_at_iterate;
            ++st.out.counters.rejected_steps;
            count_rejection(st.out.counters, detail::RejectCause::kUnclassified,
                            st.counted_run_at_iterate);
            push_history(mj.row);
            st.delta = radius_below_step(st.delta, mj.row.step_norm);
            remember_unjudged_subproblem(st, mj);
            st.seed = std::move(mj.qs);
            st.seed.x.setZero(); // never re-center the radius
            st.have_seed = true;
            return MajorOutcome::kContinue;
        }
        }
    }
#endif
    mj.ev_trial = trial_values(seam, mj.x_trial, st.out.evaluation_errors);

    mj.ctx.f_old = st.ev.f;
    mj.ctx.f_new = mj.ev_trial.f;
    mj.ctx.h_old = mj.row.violation_l1;
    mj.ctx.h_new = constraint_violation_l1(mj.ev_trial);
    mj.ctx.pred_df = st.qn_bridge ? st.qn_bridge->predicted_decrease(st.qp, mj.qs.x)
                                  : predicted_decrease(st.qp, mj.qs.x);
    mj.ctx.tr_active = mj.row.region_limited;
    mj.ctx.rejections_at_iterate = st.rejections_at_iterate;
    mj.row.switching_ratio = detail::switching_ratio_value(
        mj.ctx.pred_df, detail::kFunnelDelta * mj.ctx.h_old * mj.ctx.h_old);
    // I19-1, REPORT-ONLY: what the judgement below sees, in the caller's units. Nothing in this
    // block is read back, and `mj.ctx` is untouched.
    {
        const detail::ProblemScaling &sc = st.solve_scaling;
        mj.row.pred_df = sc.active ? mj.ctx.pred_df / sc.obj : mj.ctx.pred_df;
        mj.row.f_trial = sc.active ? mj.ev_trial.f / sc.obj : mj.ev_trial.f;
        mj.row.h_trial = violation_l1_caller_units(mj.ev_trial.ce, mj.ev_trial.ci, sc);
        mj.row.h_lin = linearized_violation_l1(st.qp, mj.qs.x, seam.me(), seam.mi(), sc);
        if (!mj.row.h_lin) { // the subproblem carries fewer rows than the model
            mj.row.h_lin = detail::linearized_violation_all_rows(st.ev, mj.qs.x, sc);
        }
    }

    // KLV ALGORITHM 2'S ||d|| = 0 SHORT-CIRCUIT (docs/migration-0.2.md, "Zero-step
    // short-circuit", for why it is here and not left to the convergence test at the top
    // of the loop). ZERO IS THE QP KERNELS' NO-MOTION TEST, qp_no_motion_tol. The
    // trust-region conjunct is not decoration: a step held AT zero by a radius that has shrunk to
    // nothing is not evidence of a KKT point, and its z would be the
    // radius talking (qp_problem.h's STATIONARITY CAVEAT). A step
    // that is zero because the SUBPROBLEM's answer is zero has the
    // radius strictly inactive.
    const bool zero_step =
        !mj.row.region_limited &&
        mj.row.step_norm <= qp_no_motion_tol(opts_.qp.feasibility_tol, mj.row.step_norm);

    // x HAS PASSED THE TEST, and its subproblem has no step: x stands with the multipliers that
    // passed. An answer of the kernel's own says that it has found no way down.
    if (zero_step && mj.passed_before_asking) {
        st.way_down_here = !mj.row.kernel_step || mj.row.elastic_applied;
        push_history(mj.row);
        return MajorOutcome::kFinishCurrent;
    }

    // A ZERO STEP AT A SUSPECTED INCONSISTENCY (SqpOptions::equality_basis) would
    // leave x where it is, so the two-iterate evidence could never complete: the
    // dropped rows go back into the QPs and the existing elastic/restoration ladder
    // decides from this same iterate.
    bool hand_off_enabled = true;
#ifdef HVEN_TESTING
    hand_off_enabled = !detail::testing::EqualityBasisSeam::disable_hand_off;
#endif
    // A kept step is not discarded by the hand-off.
    if (zero_step && !keep_projected_step && !elastic_zero_passes && st.eqb.on && st.eqb.suspect &&
        hand_off_enabled) {
        remember_unjudged_subproblem(st, mj);
        hand_off_equality_basis(st.eqb, st.out.equality_basis, seam.me());
        drop_row_coordinate_carries(st);
        st.subproblem_is_stale = true;
        push_history(mj.row);
        return MajorOutcome::kContinue;
    }

    // A ZERO STEP FROM THE ELASTIC TIER WHILE h_old > feas_tol IS EXHAUSTION, not KLV's
    // ||d|| = 0 stationarity: the linearized violation is left where it was. Routed as the
    // ladder's own exhaustion: restoration with no candidate (a zero step IS x). See
    // docs/notes/data/2026-11-m8-walk-cap/.
    // NEITHER A KEPT STEP NOR A STEP AT A POINT THAT PASSES IS ONE: the end passes the whole test
    // (THE ELASTIC ZERO STEP above), whose feasibility is each row's violation, while h_old is
    // their sum.
    const bool zero_elastic_exhaustion = zero_step && elastic_applied && !keep_projected_step &&
                                         !elastic_zero_passes &&
                                         mj.off_rows(mj.ctx.h_old, opts_.common.feasibility_tol);
    StepVerdict verdict = zero_elastic_exhaustion ? StepVerdict::kRestore
                          : zero_step             ? StepVerdict::kAcceptObjectiveStep
                                      : judge_trial(st, seam, mj.ctx, mj.x_trial, mj.ev_trial);
    mj.unjudged = zero_step;
    if (!zero_step) {
        mj.judged = true;
        st.asked.clear(); // this step was judged
        st.x_stood = false;
    }
    // From an end that is being checked only an accepted step leads away.
    if (mj.end_check && verdict == StepVerdict::kRestore) {
        verdict = StepVerdict::kReject;
    }
    // GL-0: the first judgement's cause, read before a second-order correction judges again.
    const detail::RejectCause reject_cause = verdict == StepVerdict::kReject
                                                 ? st.strategy->last_reject_cause()
                                                 : detail::RejectCause::kNone;
    // THE ELASTIC STEP'S FUNNEL RESTORATION (SqpAdvancedOptions::elastic_funnel_restoration;
    // 2026-12 restoration speed). The elastic tier answers a subproblem whose linearization
    // cannot be met inside the radius. The argument for requesting restoration at once rests on
    // one fact: the LEAST linearized violation attainable inside the radius cannot fall as the
    // radius shrinks, so if the elastic step attains that least value and still exceeds
    // kFunnelBeta times the funnel width, no smaller radius lowers the linearized violation, and
    // the shrink loop would mostly only walk the radius to its floor (HS99EXP: 41 majors from 256
    // to 1e-10) before the floor requests restoration. (Eq. (12) reads the true violation, which a
    // smaller radius can still lower: the request can come early, and costs a restoration then.)
    // The step attains that least value only if the penalty was high enough -- a finite-penalty
    // elastic step trades objective against violation -- so the trigger reads, from the ladder
    // itself, that the weight is exhausted (ElasticLadderReport::weight_exhausted). With the
    // multiplier stop on that can be a proof, at any weight, and it holds for every smaller radius:
    // the box of a smaller radius lies in this one. Else it is the cap kElasticRhoMax reached with
    // the last increase leaving the bound flat within kElasticWeightGainRel, which is evidence for
    // "this step is the minimizer", not a proof: the l1 penalty is exact only beyond a threshold
    // the ladder does not compute, and a step pinned by the radius against a steep objective is
    // flat in the weight too (min 2e8 p s.t. p = 1e8, |p| <= 1e6 picks p = -1e6 at every rung); no
    // separate feasibility solve is made (it would cost a QP per refusal). BECAUSE it can be only
    // evidence, the trigger is an accelerator that may never produce an outcome the shrink route
    // would not: it fires only where the restoration ENTRY RULE would admit the request right now
    // (restoration_entry_admissible -- the one predicate `enter_restoration` also uses), else the
    // shrink loop runs exactly as with the lever off. It also fires only at an infeasible
    // iterate (h_old > feas_tol), where restoration has something to restore. Where the weight
    // could still be raised, the shrink loop runs as before. The rejected trial is the offer. Main
    // driver only (a phase never services a nested request).
    // ON A REDUCED EQUALITY BASIS the QP carries fewer rows than the funnel measures, so the
    // violation of the step is read over all rows of the model. There it is evidence, not proof,
    // also where the ladder has one: the step has the least violation of the kept rows, not of
    // all, and another step in the radius can have less over all rows.
    if (verdict == StepVerdict::kReject && reject_cause == detail::RejectCause::kFunnelDecrease &&
        opts_.advanced.elastic_funnel_restoration) {
        if (const auto *funnel = dynamic_cast<const FunnelStrategy *>(st.strategy.get())) {
            std::optional<double> h_lin = linearized_violation_l1(
                st.qp, mj.qs.x, seam.me(), seam.mi(), detail::ProblemScaling{});
            if (!h_lin) {
                h_lin = detail::linearized_violation_all_rows(st.ev, mj.qs.x);
            }
            const bool entry_ok = detail::restoration_entry_admissible(
                st.resto.entries, opts_.advanced.max_restoration_entries,
                st.out.counters.steps_accepted, st.resto.accepted_at_resume);
            if (detail::elastic_step_requests_restoration(
                    true, allow_restoration_, entry_ok, elastic_applied, elastic_weight_exhausted,
                    true, mj.off_rows(mj.ctx.h_old, opts_.common.feasibility_tol), h_lin,
                    funnel->width())) {
                verdict = StepVerdict::kRestore;
            }
        }
    }
    if (restoration_wrapper_ != nullptr && zero_step && !zero_elastic_exhaustion &&
        mj.x_trial == st.x) {
        st.stepped_zero = true;
        st.zero_step_lambda_e = st.lambda_e;
        st.zero_step_lambda_i = st.lambda_i;
    }
    // A ZERO-STEP COMMIT HAS NO JUDGEMENT: a non-finite step
    // rollback of this commit must not retract the funnel move of an EARLIER major.
    if (zero_step && !zero_elastic_exhaustion) {
        if (auto *funnel = dynamic_cast<FunnelStrategy *>(st.strategy.get())) {
            funnel->note_unjudged_commit();
        }
    }

    // SECOND-ORDER CORRECTION. See this header's note for
    // the derivation and every design choice below; only the
    // mechanics are here. Gated on the ORIGINAL verdict, never on a
    // routed QP failure (this code is unreached there -- see the
    // note).
    //
    // NOT ON A TRIAL THE MODEL COULD NOT EVALUATE: the correction's
    // right-hand side is built from that trial's constraint values, and an
    // infinite violation would hand the subproblem kernel non-finite data. Such a
    // trial is simply rejected.
    if (verdict == StepVerdict::kReject && opts_.advanced.second_order_correction &&
        !elastic_applied && mj.ctx.h_new > mj.ctx.h_old && mj.ev_trial.all_finite) {
        ++st.out.counters.soc_steps;

        // See build_soc_subproblem's own doc for the formula; ev.ce/
        // ev.ci (cE(x)/cI(x)) and ev_trial.ce/ev_trial.ci (cE(x+p)/
        // cI(x+p)) are both already in hand (see MODEL EVALUATION),
        // so constructing the rhs shift costs NO EXTRA MODEL
        // EVALUATION -- it is the RE-SOLVE below, on acceptance,
        // that costs one (see the header note's cost accounting).
        bool soc_projection_ok = true;
        const QpProblem soc_qp =
            st.eqb.basis.reduces()
                ? build_reduced_soc_subproblem(st.eqb.basis, st.qp, st.ev, mj.ev_trial, mj.qs.x,
                                               mj.qs.ineq_active, soc_projection_ok,
                                               &inner_failures_)
                : build_soc_subproblem(st.qp, st.ev, mj.ev_trial, mj.qs.x, mj.qs.ineq_active);
        if (!soc_projection_ok) {
            ++st.out.equality_basis.lift_refusals;
            ++st.out.equality_basis.lift_refusal_sites.soc_projection;
            st.eqb.refuse_pending = true;
        }

        // Warm-started from the REJECTED solve's own activity, at the
        // SAME radius -- see the note for why this is a hot start.
        QpSolution seed_soc = mj.qs; // COPY: `qs` is still needed below
        seed_soc.x.setZero();
        QpSolveOverrides soc_overrides;
        soc_overrides.trust_region_radius = st.delta;
        set_row_accuracy(st, soc_overrides); // THE ROW-ACCURACY CAP (sqp_solver_impl.h)
        // THE CORRECTION'S OWN SCREEN: its right-hand side -ce - (ce_trial - ce - Ae p) is new
        // data, formed from finite values that can overflow (a trial whose constraint values sit
        // near the top of the double range). A correction the screen refuses is not solved: it
        // is a failed re-solve, as a kernel's kNumericalError exit is (soc_qp_infeasible below).
        detail::QnLiftBridge *const soc_qn = st.qn_bridge ? &*st.qn_bridge : nullptr;
        bool soc_on_kernel = false;
        if (!subproblem_admissible(soc_qp, soc_qn, detail::InnerPlace::kQuasiNewtonCorrection,
                                   &inner_failures_)) {
            mj.qs_soc = screened_subproblem_failure(soc_qp);
#if defined(HVEN_HAS_QP_KERNEL)
        } else if (kernel_alone(st)) {
            soc_on_kernel = true;
            // The labels of the rejected step's subproblem: the next one, at the same iterate with
            // a smaller radius, starts from them unless the correction is taken. A correction
            // differs from that subproblem in its sides alone, and its labels say nothing about
            // the next one.
            main_kernel().set_labels_aside();
            mj.qs_soc = solve_correction_on_kernel(st, soc_qp, seed_soc);
#endif
        } else {
            // The SOC re-solve is not a safe point (G4); the flag is restored on every exit.
            struct StopFlagRestore {
                QpEngine &engine;
                const std::atomic<bool> *flag;
                ~StopFlagRestore() { engine.set_stop_flag(flag); }
            };
            engine_->set_stop_flag(nullptr);
            const StopFlagRestore restore{*engine_, qp_stop_};
            tag_qp_dump(*engine_, is_restoration_sub_driver_, iter, "soc");
            HVEN_SQP_SEAM_ROUTE(kSoc);
            mj.qs_soc = detail::inner_walk(
                detail::InnerPlace::kCorrection, &inner_failures_, *engine_,
                st.qn_bridge ? &*st.qn_bridge : nullptr, soc_qp, [&] {
                    return st.qn_bridge
                               ? st.qn_bridge->solve(*engine_, soc_qp, seed_soc, soc_overrides)
                               : engine_->solve(soc_qp, seed_soc, soc_overrides);
                });
            HVEN_SQP_SEAM_SOURCE(mj.qs_soc);
            (void)admit_qp_answer(*engine_, soc_qp, mj.qs_soc); // THE ANSWER GUARD AT THE SOURCE
        }
        // An accepted inexact correction is an ordinary one.
        detail::resolve_qp_inexact(mj.qs_soc, inexact_bounds(), detail::QpInexactSite::kSoc,
                                   st.out.counters);
#ifdef HVEN_TESTING
        if (detail::testing::SqpLadderSeam::corrupt_soc_qps > 0 && !is_restoration_sub_driver_ &&
            mj.qs_soc.status == QpStatus::kOptimal) {
            --detail::testing::SqpLadderSeam::corrupt_soc_qps;
            corrupt_optimal_answer(mj.qs_soc);
        }
#endif
        // THE OPTIMAL-ANSWER GUARD (v0.2.1): a missized or non-finite correction is a failed
        // re-solve (counted soc_qp_infeasible below), never a point to evaluate or commit.
        (void)demote_unusable_optimal_answer(soc_qp, mj.qs_soc);
        release_step_limit_pins(mj.qs_soc, st.step_limit_sides);
        // ONE LINE FOR THE CORRECTION'S OWN WALK, at `site`
        // `soc_resolve`: it runs INSIDE a major whose dispatch line is
        // already written, so it is priced by `soc_steps`, not by majors.
        if (ipqp_trace_ != nullptr && !soc_on_kernel) {
            QpModeTraceEvent mev;
            mev.mode = QpTraceMode::kWalk;
            mev.outcome = trace_outcome_of(mj.qs_soc.status);
            mev.iters = mj.qs_soc.counters.minor_iters;
            mev.site = QpTraceModeSite::kSocResolve;
            emit_trace_qp_mode(mev);
        }

        // Whether SOC re-solves end at their minor cap, observed.
        if (mj.qs_soc.status == QpStatus::kIterationLimit) {
            ++st.out.counters.diagnostics.soc_qp_iteration_limits;
        }
        detail::accumulate_qp_counters(st.out.counters, mj.qs_soc.counters);

        if (mj.qs_soc.status == QpStatus::kOptimal) {
            // NOT x_trial + qs_soc.x; see the note. The correction's step is projected onto the
            // box around x exactly as the ordinary step is (THE TRIAL'S BOX above).
            count_box_projection(st.out.counters.diagnostics.experimental,
                                 detail::project_step_onto_box(st.x, seam.lower(), seam.upper(),
                                                               mj.qs_soc.x, mj.x_soc));
            // VALUES ONLY FIRST, same reasoning as x_trial above:
            // soc_ctx below reads only f/h, so judge() never needs a
            // derivative at x_soc either.
            mj.ev_soc = trial_values(seam, mj.x_soc, st.out.evaluation_errors);
            // I19-1, REPORT-ONLY: the correction point's own objective and violation.
            mj.row.soc_f =
                st.solve_scaling.active ? mj.ev_soc.f / st.solve_scaling.obj : mj.ev_soc.f;
            mj.row.soc_h = violation_l1_caller_units(mj.ev_soc.ce, mj.ev_soc.ci, st.solve_scaling);

            StepContext soc_ctx;
            soc_ctx.f_old = st.ev.f;
            soc_ctx.f_new = mj.ev_soc.f;
            soc_ctx.h_old = mj.row.violation_l1;
            soc_ctx.h_new = constraint_violation_l1(mj.ev_soc);
            soc_ctx.pred_df = mj.ctx.pred_df; // UNCHANGED; see the note
            soc_ctx.tr_active = mj.row.region_limited;
            soc_ctx.rejections_at_iterate = st.rejections_at_iterate;

            const StepVerdict soc_verdict = judge_trial(st, seam, soc_ctx, mj.x_soc, mj.ev_soc);
            if (soc_verdict == StepVerdict::kAcceptObjectiveStep ||
                soc_verdict == StepVerdict::kAcceptFeasibilityStep) {
                mj.soc_applied = true;
                mj.row.kernel_step = soc_on_kernel; // the correction's step
                verdict = soc_verdict;
                mj.ctx = soc_ctx;
                ++st.out.counters.diagnostics.soc_applied;
                // UPGRADE TO FULL: promoted, so `ev_soc` becomes the
                // next iterate's `ev` below (the `soc_applied`
                // branch of ACCEPTED), which needs the derivatives
                // the values-only evaluation above skipped -- in
                // place, not a second eval_f/eval_ce/ eval_ci (see
                // upgrade_to_full's own note).
                refresh_derivatives_at(seam, mj.ev_soc, mj.x_soc, mj.soc_derivative_failure);
                ++st.out.counters.evals_full;
            } else {
                // The corrected point is ALSO not accepted (a
                // kReject, or -- not promoted -- a kRestore); fall
                // through with the ORIGINAL verdict below. `ev_soc`
                // is discarded values-only -- it never becomes
                // anyone's `ev`, so it never earns the upgrade
                // above.
                ++st.out.counters.diagnostics.soc_rejected;
                ++st.out.counters.diagnostics.evals_values;
            }
        } else {
            // The SOC re-solve itself failed (qs_soc.status !=
            // kOptimal); fall through with the ORIGINAL verdict
            // below. qs_soc/ev_soc/x_soc are unused.
            ++st.out.counters.diagnostics.soc_qp_infeasible;
        }
#if defined(HVEN_HAS_QP_KERNEL)
        if (soc_on_kernel && !mj.soc_applied) {
            main_kernel().put_back_labels();
        }
#endif
    }

    // THE SLACK RESET (sqp.restoration_slack_reset; 2026-12 restoration speed),
    // on the restoration phase's sub-driver only: a trial the phase funnel refused for its
    // CEILING (Eq. (8)) -- the wrapper's own rows left violated by the linearization error of
    // the rows the step moved -- is judged once more with its slacks set to their closed form
    // for its x, where those rows hold and the objective is the parent's l1 violation. The
    // ceiling is an absolute width (kFunnelTauBar = 100 in raw row units, the phase's h0 being
    // 0 by construction), so without this a phase restoring a violation of 1e4..1e6 is held to
    // steps whose curved rows move under 100 units (LAKES, HS99EXP, NET3). IPOPT's analogue is
    // its restoration-within-restoration, which resets p and n to their closed form when the
    // restoration line search fails (IpRestoRestoPhase.cpp). The reset trial is accepted only
    // if it lowers the parent violation: an h-type acceptance on the width alone that does not
    // would trade the one measure the phase exists for against an artificial one: the parent's
    // l1 violation at the reset trial must be strictly below its value at the current phase
    // iterate (read from the wrapper's rows, not from the wrapper objective). A trial accepted
    // this way is committed as the ordinary trial (no SOC point is involved).
    if (verdict == StepVerdict::kReject && reject_cause == detail::RejectCause::kFunnelCeiling &&
        !mj.soc_applied && is_restoration_sub_driver_ && restoration_wrapper_ != nullptr &&
        experimental_.restoration_slack_reset && mj.ev_trial.all_finite) {
        Vec x_reset = mj.x_trial;
        NlpEval ev_reset = mj.ev_trial;
        reset_restoration_trial(seam, x_reset, ev_reset, st.out.evaluation_errors);
        ++st.out.counters.diagnostics.evals_values;
        if (ev_reset.all_finite) {
            StepContext reset_ctx = mj.ctx;
            reset_ctx.f_new = ev_reset.f;
            reset_ctx.h_new = constraint_violation_l1(ev_reset);
#ifdef HVEN_TESTING
            const auto *seam_funnel = dynamic_cast<const FunnelStrategy *>(st.strategy.get());
            const double seam_width_before = seam_funnel ? seam_funnel->width() : 0.0;
            if (detail::testing::SqpLadderSeam::reset_judged_h_type) {
                reset_ctx.pred_df = -1.0;
            }
#endif
            const StepVerdict reset_verdict = st.strategy->judge(reset_ctx);
            // THE PARENT'S violation, read back out of the wrapper's own rows at the current
            // phase iterate and at the reset trial: the wrapper objective (`f_new`, `f_old`)
            // is the slack sum plus the proximal term, which at non-closed-form slacks is not
            // the parent violation, so it cannot say whether the phase's own purpose advanced.
            const double parent_h_old =
                restoration_wrapper_->original_violation_l1(st.x, st.ev.ce, st.ev.ci);
            const double parent_h_reset =
                restoration_wrapper_->original_violation_l1(x_reset, ev_reset.ce, ev_reset.ci);
            const bool accepted = reset_verdict == StepVerdict::kAcceptObjectiveStep ||
                                  reset_verdict == StepVerdict::kAcceptFeasibilityStep;
            bool admitted = detail::slack_reset_admits(accepted, parent_h_old, parent_h_reset);
#ifdef HVEN_TESTING
            if (detail::testing::SqpLadderSeam::refuse_slack_reset) {
                admitted = false;
            }
#endif
            if (admitted) {
                verdict = reset_verdict;
                mj.x_trial = std::move(x_reset);
                mj.ev_trial = std::move(ev_reset);
                mj.ctx = reset_ctx;
            } else if (accepted) {
                // Refused: the judgement moved the funnel; put it back.
                if (auto *funnel = dynamic_cast<FunnelStrategy *>(st.strategy.get())) {
#ifdef HVEN_TESTING
                    const double seam_width_judged = funnel->width();
#endif
                    funnel->retract_last_judgement();
#ifdef HVEN_TESTING
                    detail::testing::SqpLadderSeam::reset_refusals.push_back(
                        {seam_width_before, seam_width_judged, funnel->width()});
#endif
                }
            }
        }
    }

    // `ev_trial`'s OWN FATE is now decided -- verdict and
    // soc_applied are both final. It is UPGRADED (evals_full, at the
    // direct-accept branch further below) only when this trial is
    // accepted WITHOUT a promoted SOC correction; every other
    // outcome -- rejected, restored, or accepted THROUGH SOC (whose
    // OWN ev_soc, evaluated at a DIFFERENT point, becomes the next
    // `ev` instead) -- leaves `ev_trial` values-only, unless restoration
    // takes that trial as its seed and upgrades it there.
    if (mj.soc_applied || !(verdict == StepVerdict::kAcceptObjectiveStep ||
                            verdict == StepVerdict::kAcceptFeasibilityStep)) {
        ++st.out.counters.diagnostics.evals_values;
    }

    mj.row.verdict = verdict;
    mj.row.soc_applied = mj.soc_applied;
    // THE PUSH IS PER-BRANCH: the two branches that may request
    // restoration must call first, because the call decides
    // `row.restoration_seed_used` and a pushed row is already in the stream.
    if (verdict == StepVerdict::kReject) {
        // SHRINK AND RE-SOLVE THE SAME ITERATE. The multipliers this
        // subproblem priced are DISCARDED -- they belong to a step
        // that was not taken, and using them would move the Hessian
        // (and so the model) at an iterate that never moved. Those of a
        // point the kernel left on its way are not that step's: see take_left_end. ONE
        // rejection is charged for the pair even when SOC was
        // attempted above -- see the note.
        ++st.rejections_at_iterate;
        ++st.counted_run_at_iterate;
        ++st.out.counters.rejected_steps;
        count_rejection(st.out.counters,
                        reject_cause == detail::RejectCause::kNone
                            ? detail::RejectCause::kUnclassified
                            : reject_cause,
                        st.counted_run_at_iterate);
        // THE UPDATE-ON-REJECT ABLATION (SqpOptions::lbfgs_update_on_reject, off by default): the
        // rejected trial's pair, priced at this QP's own multipliers, for one derivative query.
        // The trial is not the iterate, so a derivative failure there is not the
        // iterate's to report: it is counted here (the pair offer screens the
        // NaN gradient it leaves, as it screens any other unusable pair).
        if (st.qn && opts_.advanced.lbfgs_update_on_reject && mj.ev_trial.all_finite) {
            NlpEval ev_t = mj.ev_trial;
            std::string ev_t_failure;
            refresh_derivatives_at(seam, ev_t, mj.x_trial, ev_t_failure);
            const Index counted = st.out.evaluation_errors.count;
            note_derivative_failure(st.out.evaluation_errors, ev_t, ev_t_failure,
                                    "at a rejected trial point");
            mj.trial_derivatives_counted = st.out.evaluation_errors.count > counted;
            ++st.out.counters.evals_full;
            Vec le_qp;
            (void)detail::inner_lift(detail::InnerPlace::kLiftRejectedPair, &inner_failures_,
                                     st.eqb.basis, mj.qs.lambda_e, le_qp);
            const Index ns = st.qn_bridge->n_struct();
            qn_offer_pair(*st.qn, *st.qn_bridge, st.qn_skip_streak, mj.x_trial - st.x,
                          lagrangian_gradient(ev_t, le_qp, mj.qs.lambda_i) -
                              lagrangian_gradient(st.ev, le_qp, mj.qs.lambda_i),
                          st.x.head(ns).lpNorm<Eigen::Infinity>(), st.out.counters);
        }
        // THE RADIUS FLOOR -- KLV Algorithm 4's alpha_min
        // trigger in trust-region form. The shrink is NOT taken and
        // NOT clamped: crossing the floor IS the request. See RADIUS
        // MANAGEMENT. Under sqp.trust_region_shrink_to_step the floor reads the radius
        // the shrink below ||d||inf would leave: for any Delta >= ||d|| the subproblem
        // returns the same d, so halving Delta alone would reach the same floor only
        // after re-solving it.
        if (rejection_hits_floor(st.delta, mj.row.step_norm)) {
            if (mj.passed_before_asking) { // no smaller region: x is the answer
                st.way_down_here = true;
                push_history(mj.row);
                return MajorOutcome::kFinishCurrent;
            }
            if (mj.end_check) { // the end stands; the next major finds that and leaves
                st.end.at_floor = true;
                push_history(mj.row);
                return MajorOutcome::kContinue;
            }
            // THE TRUST-REGION FLOOR EXIT, read off the rejected step's own
            // predicted decrease.
            if (trust_region_floor_exit(mj, st.ev.f, mj.ctx.pred_df)) {
                ++st.out.counters.diagnostics.trust_region_floor_exits;
                st.exit_reason = StopReason::kTrustRegionFloor;
                push_history(mj.row);
                return end_with_attempt(MajorOutcome::kFinishQpFailure);
            }
            if (st.qn) {
                qn_reset(*st.qn, *st.qn_bridge, st.qn_skip_streak,
                         detail::ResetReason::kRadiusFloor, st.out.counters);
            }
            // THE REJECTED TRIAL IS THE OFFER, and its own values bundle is the
            // measurement -- the ORIGINAL trial's, since a PROMOTED SOC
            // correction would have left `verdict` an accept.
            const RestorationOutcome outcome =
                enter_restoration(st, mj, seam, bridge, iter, {&mj.x_trial, &mj.ev_trial});
            // The parent's latch, read before this row's own event fires; see
            // the elastic requester above.
            mj.interrupted_exit = st.interrupted;
            mj.token_exit = st.token_interrupt;
            mj.row.restoration_entered = outcome != RestorationOutcome::kRefused;
            push_history(mj.row);
            if (outcome == RestorationOutcome::kResumed) {
                return MajorOutcome::kContinue;
            }
            // `mj.qs` is the REJECTED trial's own (kOptimal) solution,
            // still describing the region around x (x has not moved
            // -- unless restoration itself moved it; see
            // st.resto.moved_x's own note).
            return end_with_attempt(MajorOutcome::kFinishRestorationQp);
        }
        push_history(mj.row);
        // THE REJECTION SHRINK (KLV Sec. 2.3.1 under sqp.trust_region_shrink_to_step: below
        // min(Delta, ||d||inf), d = the subproblem step this trial was built from, the
        // ORIGINAL step when a SOC was tried -- the radius bounds that step, not the
        // correction).
        st.delta = rejected_radius(st.delta, mj.row.step_norm);
        if (!take_left_end(st, mj)) {
            st.seed = std::move(mj.qs);
            st.seed.x.setZero(); // never re-center the radius; see WARM SEEDING
            st.have_seed = true;
        }
        // As at the routed-failure shrink above: the updates are this major's,
        // and the caller only advances the loop.
        return MajorOutcome::kContinue;
    }

    if (verdict == StepVerdict::kRestore) {
        // The funnel's own restoration signature (funnel.h's
        // five conjuncts). Same offer as the floor site above, and SOC is
        // equally out of the picture here (it is gated on kReject). The
        // zero-step elastic exhaustion offers nothing: its trial IS x.
        const RestorationCandidate offer = zero_elastic_exhaustion
                                               ? RestorationCandidate{}
                                               : RestorationCandidate{&mj.x_trial, &mj.ev_trial};
        const RestorationOutcome outcome = enter_restoration(st, mj, seam, bridge, iter, offer);
        // The phase's curvature switch, as at the ladder-unusable site above: a nested
        // refusal inside a sub-solve told to switch is counted, so the parent restarts the
        // phase on the regularized model.
        if (zero_elastic_exhaustion && outcome == RestorationOutcome::kRefused &&
            stop_phase_on_qp_failure_ && !allow_restoration_) {
            ++st.out.counters.diagnostics.restoration_curvature_switches;
        }
        // The parent's latch, read before this row's own event fires; see the
        // elastic requester above.
        mj.interrupted_exit = st.interrupted;
        mj.token_exit = st.token_interrupt;
        mj.row.restoration_entered = outcome != RestorationOutcome::kRefused;
        push_history(mj.row);
        if (outcome == RestorationOutcome::kResumed) {
            return MajorOutcome::kContinue;
        }
        // Same reasoning as the kReject/floor exit just above: `mj.qs`
        // still describes x unless restoration moved it.
        return end_with_attempt(MajorOutcome::kFinishRestorationQp);
    }

    push_history(mj.row);
    // THE ROW IS IN THE STREAM AND IN `history` BEFORE ANY COMMIT RUNS, and
    // that is the whole reason the outcome leaves HERE rather than after the
    // updates: the caller performs the radius growth, the iterate/multiplier
    // commit and the derivative refresh, all of which follow this emit.
    return MajorOutcome::kCommitAccepted;
}

SqpResult SqpSolverImpl::solve_impl_body(AssemblyEvalSeam &seam, NlpModelAssembly &bridge,
                                         const Vec &x0, const detail::SqpWarmState &warm,
                                         SolveBudget budget,
                                         std::unique_ptr<GlobalizationStrategy> strategy_in) {
    // THE ARGUMENTS WERE VALIDATED BY `solve_impl`, the only caller, which
    // refuses before anything is written; `strategy_in` is the one it built.

    // THE SOLVE-SCOPE STATE, owned here and initialised IN PLACE. One instance,
    // for the length of this solve; `SolveState` says what is in it and what is
    // deliberately not.
    SolveState st(opts_.advanced.ipqp);
    // The dual-sign units' sources for this solve (dual_sign_units()), cleared on every exit.
    dual_sign_seam_ = &seam;
    seam.read_row_values_of(callback_rows_);
    dual_sign_ev_ = &st.ev;
    struct DualSignSourcesReset {
        SqpSolverImpl &self;
        ~DualSignSourcesReset() {
            self.dual_sign_seam_ = nullptr;
            self.dual_sign_ev_ = nullptr;
        }
    } dual_sign_sources_reset{*this};
    st.best_armed =
        opts_.common.return_best != ReturnBest::kNever ||
        (!is_restoration_sub_driver_ && (iteration_callback_ || budget.stop.stop_possible()));

    // THE SOLVE AN EXCEPTION INTERRUPTS. An exception that escapes this
    // body -- a user callback's own; an EvaluationError only from the start
    // point -- unwinds through here, and the recorder's destructor sees it in
    // flight while `st` and the seam are still alive: it keeps what the solve
    // reached (record_interrupted_solve) for the public handle to finish. No
    // work on the normal path: two exception counts are compared.
    struct InterruptedSolveRecorder {
        SqpSolverImpl &self;
        SolveState &state;
        const AssemblyEvalSeam &seam;
        int exceptions_at_entry = std::uncaught_exceptions();
        ~InterruptedSolveRecorder() {
            if (std::uncaught_exceptions() > exceptions_at_entry) {
                self.record_interrupted_solve(state, seam);
            }
        }
    } interrupted_solve_recorder{*this, st, seam};

    st.eff_max_iter = budget.max_iterations
                          ? std::min<Index>(*budget.max_iterations, opts_.common.max_iterations)
                          : opts_.common.max_iterations;
    st.stop_token = budget.stop;
    arm_qp_stop(detail::stop_flag(budget.stop));
    struct QpStopGuard {
        SqpSolverImpl *self;
        ~QpStopGuard() { self->arm_qp_stop(nullptr); }
    } const qp_stop_guard{this};
    st.limit_clock_start = std::chrono::steady_clock::now();
    prepare_solve(st, seam, x0, warm, std::move(strategy_in));
    struct BasisViewGuard {
        SqpSolverImpl *self;
        ~BasisViewGuard() { self->eq_basis_view_ = nullptr; }
    };
    eq_basis_view_ = &st.eqb.basis;
    eq_prox_lift_failures_ = 0;
    const BasisViewGuard basis_view_guard{this};
    struct FinishStateGuard {
        SqpSolverImpl *self;
        ~FinishStateGuard() { self->finish_state_ = nullptr; }
    };
    finish_state_ = &st;
    const FinishStateGuard finish_state_guard{this};

    for (Index iter = 0;; ++iter) {
        if (iter > 0 && st.rows_pushed != st.rows_at_major_entry + 1) {
            throw std::logic_error(fmt::format(
                "SqpSolver::solve: major {} pushed {} history rows, expected exactly 1 -- every "
                "path through a major records its iterate exactly once, and the branch that "
                "returned or continued here did not",
                iter - 1, st.rows_pushed - st.rows_at_major_entry));
        }
        st.rows_at_major_entry = st.rows_pushed;

        // THE PER-MAJOR BUNDLE, built HERE -- see `MajorState`'s
        // own note for why the loop top is now the right place and for why
        // constructing it costs no evaluation.
        MajorState mj;

        // THE LAST MAJOR'S OWN EXACTLY-ONCE CHECK. The entry check above
        // never sees the major the solve LEAVES from -- there is no next entry,
        // so every `return` out of this loop must call this one first.
        auto check_major_pushed_once = [&](Index at_major) {
            if (st.rows_pushed != st.rows_at_major_entry + 1 + st.terminal_rows) {
                throw std::logic_error(fmt::format(
                    "SqpSolver::solve: major {} pushed {} history rows before the solve returned, "
                    "expected exactly 1 -- every path through a major records its iterate exactly "
                    "once, and the exit taken here did not",
                    at_major, st.rows_pushed - st.rows_at_major_entry));
            }
        };

        // ONE MAJOR, AND THE CONTROL DECISION IT REACHED. The row is already in
        // `history` and in the stream by the time any tag below is acted on --
        // that is what `run_major` guarantees at each of its ten push sites.
        MajorOutcome outcome = run_major(st, mj, seam, bridge, warm, budget, iter);
        // x HAD PASSED THE TEST before this major asked, and no step came of it: x is the answer,
        // whatever ended the major.
        if (mj.passed_before_asking && outcome != MajorOutcome::kContinue &&
            outcome != MajorOutcome::kCommitAccepted) {
            mj.converged = true;
            outcome = MajorOutcome::kFinishCurrent;
        }
        // THE LIFTED SOLVES' TALLY, folded once per major, before any exit reads the counters.
        if (st.qn_bridge) {
            fold_qn_tally(*st.qn_bridge, st.out.counters);
        }
        // A PROX-CENTRE LIFT WHOSE INFLATED A-POSTERIORI ESTIMATE FAILED ITS CHECK during
        // this major's subproblem is counted here and takes the same pending-refusal
        // transition as a failed commit lift: the next subproblem build carries every row.
        if (eq_prox_lift_failures_ > 0) {
            st.out.equality_basis.lift_refusals += eq_prox_lift_failures_;
            st.out.equality_basis.lift_refusal_sites.prox_centre += eq_prox_lift_failures_;
            eq_prox_lift_failures_ = 0;
            if (st.eqb.on) {
                st.eqb.refuse_pending = true;
            }
        }
        // A CALLBACK'S kStopReturnBest: the exit returns the best
        // iterate the tracker holds, by the budgeted exit's own arguments. Without a
        // recorded best (the tracker is empty) the stop is kStop's. A token stop
        // never takes it.
        const bool stop_returns_best =
            st.interrupted && st.stop_return_best && !mj.token_exit && st.mb.snap_valid;
        const auto finish_best = [&](SolveStatus status, bool may_seed = true) {
            // Those were the current iterate's, not the best one's.
            missing_at_return_ = MissingValues{};
            const bool best_is_current =
                may_seed && mj.caller_violation() == st.mb.h && mj.row.f == st.mb.f;
            st.out.returned_best_iterate = true;
            st.out.returned_pre_restoration_point = false;
            return finish(seam, std::move(st.out), status, st.mb.x, st.mb.lambda_e, st.mb.lambda_i,
                          st.mb.kkt, st.mb.f,
                          make_warm_start(seam,
                                          (best_is_current && st.have_seed) ? &st.seed : nullptr,
                                          st.qp, st.qp_built, &st.ev, &st.x, st.delta,
                                          st.last_dual_mu, opts_.qp.primal_regularization,
                                          st.strategy.get(), engine_->hot_state()),
                          // THE BEST POINT'S OWN STASH, taken when it was captured.
                          st.mb.diag);
        };
        // THE EXITS THAT CLEAR THE ROW MULTIPLIERS clear the bound prices with them, in the
        // warm start too: z is grad L's at the discarded ones.
        const auto clear_prices = [&](SqpResult &finished) {
            finished.z.setZero();
            detail::SqpWarmAccess::mutable_state(finished.sqp_warm_start).z.setZero();
            finish_cleared_prices_ = true;
        };
        const auto finish_restoration = [&](SqpResult finished) {
            if (st.resto.duals_cleared) {
                clear_prices(finished);
            }
            return finished;
        };
        // THE NON-LIMIT NON-OPTIMAL EXITS (kOnAnyNonOptimal): the shared rule
        // decides, by the status the exit would report. kInfeasible and kInterrupted never
        // substitute; no recorded best falls back to the ordinary exit.
        //
        // THE CURVATURE-SWITCH RUN'S SWITCH EXIT HANDS BACK NO BEST POINT: a run
        // told to switch that took the switch ends at its switch point -- the iterate
        // the parent restarts the phase from on the regularized model. The best-h
        // hand-back is for the run whose result the resume gates read. Handed back from
        // the switch run, the best captured point (YORKNET 055-057: h 23136, the switch point
        // being a later, phase-infeasible iterate) started a restart that cost ~690 factorizations
        // a major, hit the stall window and ended the solve at major 1. A switch run that ends
        // otherwise (a limit, a stall) is the phase's only run and keeps the hand-back.
        const auto best_applies = [&](SolveStatus status) {
            if (stop_phase_on_qp_failure_ &&
                st.out.counters.diagnostics.restoration_curvature_switches > 0) {
                return false;
            }
            return st.mb.snap_valid &&
                   detail::return_best_applies(opts_.common.return_best, status);
        };
        // The point at hand, whose evaluation, prices and measurement are still `st.ev`,
        // `st.lambda_*` and `mj.kkt`.
        const auto finish_here = [&](SolveStatus status) {
            return finish(
                seam, std::move(st.out), status, st.x, st.lambda_e, st.lambda_i, mj.kkt, mj.row.f,
                make_warm_start(seam, st.have_seed ? &st.seed : nullptr, st.qp, st.qp_built, &st.ev,
                                &st.x, st.delta, st.last_dual_mu, opts_.qp.primal_regularization,
                                st.strategy.get(), engine_->hot_state()),
                stash_declared_diagnostics(st.ev, mj.kkt, st.x, st.lambda_i, seam.lower(),
                                           seam.upper(), true, opts_.common.feasibility_tol));
        };
        // THE KEPT END, where the solve went on from an optimal end (ask_at_end) and has not
        // reached a lower point, or has converged to an end that is no better.
        const auto finish_kept = [&] {
            kernel_counts_.end.word = detail::EndWord::kWayDownLeft;
            kernel_counts_.way_down_refused = false; // the check has said it
            kernel_counts_.end.kept_end_returned = st.x != st.end.kept->x;
            put_back_end(st, mj, std::move(*st.end.kept));
            engine_->invalidate_hot_state(); // of a later subproblem
            missing_at_return_ = MissingValues{};
            unmeasured_reason_.clear();
            st.out.returned_pre_restoration_point = false;
            publish_stop_at(iter, StopReason::kNone,
                            st.moved_onto_bounds ? kMovedOntoBoundsNote : std::string());
            check_major_pushed_once(iter);
            return finish_here(SolveStatus::kOptimal);
        };
        // Otherwise the status says how the rest ended, and the point is that status's own.
        const auto leave_kept_end_behind = [&] {
            const double f = st.end.kept->row.f;
            kernel_counts_.end.f_left_behind =
                st.solve_scaling.active ? f / st.solve_scaling.obj : f;
            kernel_counts_.end.still_falling = st.end.since.falling;
        };
        if (st.end.kept && outcome != MajorOutcome::kContinue &&
            outcome != MajorOutcome::kCommitAccepted) {
            const bool ended = outcome == MajorOutcome::kFinishCurrent && mj.converged;
            const KeptEnd &kept = *st.end.kept;
            const bool stands =
                ended ? !detail::new_end_is_returned(
                            mj.row.f, kernel_counts_.end.word == detail::EndWord::kCertified,
                            feasibility_moves_f(st, st.lambda_e, st.lambda_i, mj.kkt.z), kept.row.f,
                            feasibility_moves_f(st, kept.lambda_e, kept.lambda_i, kept.kkt.z))
                      : !st.end.since.lower_point;
            if (stands) {
                return finish_kept();
            }
            leave_kept_end_behind();
        }
        // NO `default:` LABEL, so `-Wswitch` sees a tag added without an arm;
        // every arm either continues the loop or returns the solution.
        switch (outcome) {
        case MajorOutcome::kContinue:
            continue;
        case MajorOutcome::kCommitAccepted: {
            // THE POST-PUSH STOP POLL. The accepted row is
            // already in `history` and its event has fired; the commit below would
            // move the iterate. A stop latched by that event's callback, or a
            // requested stop token, is honoured HERE instead, so it spends no
            // further step: the solve returns the point the row describes -- the
            // iterate this major started from, whose evaluation and prices are
            // still `st.ev`, `st.lambda_*` and `mj.kkt` -- with the arguments the
            // ordinary terminal exit uses at that point. The history ends on this
            // row (qp_solved true, history.size() == major_iters). Stop path only:
            // without a latched stop and with a default token this is one bool
            // read and one null test.
            if (st.interrupted || budget.stop.stop_requested()) {
                mj.interrupted_exit = true;
                mj.token_exit = !st.interrupted;
                check_major_pushed_once(iter);
                // THE STEP IS NOT TAKEN, so nothing of its acceptance stands: the
                // funnel width an h-type acceptance tightened goes back (the
                // warm start below must describe x_k, not the untaken step), and the
                // acceptance counters bumped on the way here are undone, consistent
                // with steps_accepted, which the commit below owns and never reaches.
                if (auto *funnel = dynamic_cast<FunnelStrategy *>(st.strategy.get())) {
                    funnel->retract_last_judgement();
                }
                if (mj.failure_step) {
                    --st.out.counters.diagnostics.qp_failure_steps_accepted;
                    kernel_counts_.last_points_accepted -= mj.kernel_failed ? 1 : 0;
                }
                if (mj.soc_applied) {
                    --st.out.counters.diagnostics.soc_applied;
                }
                if (st.end.kept) {
                    if (!st.end.since.lower_point) {
                        return finish_kept();
                    }
                    leave_kept_end_behind();
                }
                // Unless x had passed the test before this major asked: no stop costs an answer.
                const bool passed = mj.passed_before_asking;
                kernel_counts_.way_down_refused = passed && st.way_down_here;
                publish_stop_at(iter, passed ? StopReason::kNone : interrupt_reason(mj),
                                passed && st.moved_onto_bounds ? kMovedOntoBoundsNote
                                                               : std::string());
                if (!passed && st.interrupted && st.stop_return_best && !mj.token_exit &&
                    st.mb.snap_valid) {
                    return finish_best(SolveStatus::kInterrupted);
                }
                if (passed) {
                    put_back_row_values(st);
                }
                return finish_here(passed ? SolveStatus::kOptimal : SolveStatus::kInterrupted);
            }
            // A STEP COMMITTED UNJUDGED leaves its QP to be remembered, before x, the
            // multipliers, the seed and the model change.
            remember_unjudged_subproblem(st, mj);
            // THE NON-FINITE STEP ROLLBACK'S SNAPSHOT, taken before the
            // radius grows and before the commit below moves the iterate: the point,
            // its evaluation and prices, the radius the step was taken under and the
            // rejection count at it. The point and its evaluation are SWAPPED into the
            // snapshot further below rather than copied (the commit overwrites both).
            st.rollback.delta = st.delta;
            st.rollback.step_inf = mj.row.step_norm;
            st.rollback.rejections_at_iterate = st.rejections_at_iterate;
            st.rollback.counted_run_at_iterate = st.counted_run_at_iterate;
            st.rollback.lambda_e = st.lambda_e;
            st.rollback.lambda_i = st.lambda_i;
            st.rollback.prices_without_second_order = st.prices_without_second_order;
            st.rollback.left_downhill = st.left_downhill;
            st.rollback.way_down_here = std::exchange(st.way_down_here, false);
            st.rollback.moved_onto_bounds = std::exchange(st.moved_onto_bounds, false);
            st.rollback.since_end = st.end.since;

            // ACCEPTED (kAcceptObjectiveStep or kAcceptFeasibilityStep), possibly via SOC. The
            // radius grows only on the evidence described in RADIUS MANAGEMENT, and it is computed
            // BEFORE the move so `ev` is still the old iterate's. ctx.pred_df/row.region_limited
            // are ALWAYS the ORIGINAL QP's -- see the SECOND-ORDER CORRECTION note on why pred_df
            // is not recomputed from p_soc -- so this growth test is unaffected by whether SOC
            // fired; only ctx.f_new (hence actual_df) differs.
            //
            // std::isfinite(delta) is not decoration: at the +inf "no trust
            // region" setting min(+inf * 2, trust_region_max) is trust_region_max, so an unguarded
            // growth rule would SHRINK the radius the one time it is not
            // supposed to touch it (see the constructor's trust_region_max note).
            //
            // A FAILED SUBPROBLEM'S OWN STEP earns no growth: the
            // radius it was taken under is the one its subproblem failed at.
            const double actual_df = st.ev.f - mj.ctx.f_new;
            if (mj.end_check) {
                st.end.left = detail::LeftIterate{st.ev.f, mj.ctx.pred_df};
                st.end.open = false;
                ++kernel_counts_.end.left;
            }
            if (mj.fall_since_left && !mj.row.elastic_applied) { // the ladder's step is its own
                st.left_downhill = detail::LeftIterate{st.ev.f, *mj.fall_since_left};
            }
            // Said of the subproblem at x. A corrected step is not its step, also where the
            // correction was the kernel's.
            if (!mj.row.kernel_step || mj.soc_applied) {
                kernel_counts_.forget_way_down();
            }
            // ON THE KERNEL ALONE (kernel_alone) a feasibility step can earn the larger radius
            // without the ratio; see feasibility_step_widens. Not a corrected step, whose first
            // promise is not the step taken, and not a failed subproblem's own.
            const bool widens_for_feasibility =
                kernel_alone(st) && mj.row.verdict == StepVerdict::kAcceptFeasibilityStep &&
                !mj.soc_applied && !mj.failure_step && mj.row.region_limited &&
                std::isfinite(st.delta) &&
                detail::feasibility_step_widens(
                    mj.relaxed_step_open, mj.ctx.h_old,
                    mj.relaxed_step_open ? detail::linearized_violation_all_rows(st.ev, mj.qs.x)
                                               .value_or(std::numeric_limits<double>::infinity())
                                         : 0.0,
                    mj.ctx.h_new);
            if (widens_for_feasibility ||
                trust_region_grows(opts_.advanced.trust_region_growth, mj.failure_step,
                                   mj.row.region_limited, std::isfinite(st.delta), mj.ctx.pred_df,
                                   actual_df,
                                   mj.row.verdict == StepVerdict::kAcceptFeasibilityStep)) {
                st.delta = std::min(st.delta * kTrGrowFactor, opts_.trust_region_max);
            }
            // THE START-OF-ITERATION RESET (sqp.trust_region_reset): the next major's
            // first subproblem gets at least Delta0, after the growth rule.
            st.delta = start_of_iteration_radius(st.delta);
            // THE QN PAIR'S OLD HALF, taken before the commit moves the iterate.
            Vec qn_x_old;
            NlpEval qn_ev_old;
            if (st.qn) {
                qn_x_old = st.x;
                qn_ev_old = st.ev;
            }
            // Both branches below overwrite `st.x` and `st.ev` whole.
            st.rollback.x.swap(st.x);
            std::swap(st.rollback.ev, st.ev);
            st.rollback.valid = true;
            st.at_start = false;

            if (mj.soc_applied) {
                st.x = mj.x_soc;
                st.ev = std::move(mj.ev_soc); // already upgraded to full -- see the promotion above
                st.derivative_failure = std::move(mj.soc_derivative_failure);
                if (!detail::inner_lift(detail::InnerPlace::kLiftCorrectionStep, &inner_failures_,
                                        st.eqb.basis, mj.qs_soc.lambda_e, st.lambda_e)) {
                    ++st.out.equality_basis.lift_refusals;
                    ++st.out.equality_basis.lift_refusal_sites.commit_lift;
                    st.eqb.refuse_pending = true; // st.lambda_e is the zero-scatter lift
                }
                st.lambda_i = mj.qs_soc.lambda_i;
                st.prices_without_second_order = detail::taken_without_second_order(mj.qs_soc);
                st.seed = std::move(mj.qs_soc);
            } else {
                // UPGRADE TO FULL: a DIRECT acceptance (no SOC, or
                // SOC ran and was not promoted -- either way `verdict` is
                // kAcceptObjectiveStep/kAcceptFeasibilityStep and `ev_trial` is what becomes `ev`
                // below), so the values-only evaluation above is not enough
                // -- fill in its derivatives in place (upgrade_to_full;
                // f/cE/cI are NOT recomputed). This is the one place this
                // task's saving is given back: one eval_grad/eval_jac_e/
                // eval_jac_i on every ACCEPTED trial (never a rejected one,
                // which is the overwhelming majority on a rejection-heavy
                // fixture), because nlp_model.h deliberately adds no third
                // "derivatives only, values already known" entry point.
                st.x = mj.x_trial;
                st.ev_lags_x = true;
                st.derivative_failure.clear();
                refresh_derivatives_at(seam, mj.ev_trial, mj.x_trial, st.derivative_failure);
                ++st.out.counters.evals_full;
                st.ev = std::move(mj.ev_trial);
                st.ev_lags_x = false;
                // A FAILED SUBPROBLEM'S OWN STEP KEEPS the multipliers:
                // the failed solve's are not trusted, so there is no new price. The
                // kept ones were priced at the OLD x, so they are no certificate at
                // the new one -- which the convergence test's complementarity
                // conjunct, armed on every major, refuses to read as one.
                if (!mj.failure_step) {
                    if (!detail::inner_lift(detail::InnerPlace::kLiftStep, &inner_failures_,
                                            st.eqb.basis, mj.qs.lambda_e, st.lambda_e)) {
                        ++st.out.equality_basis.lift_refusals;
                        ++st.out.equality_basis.lift_refusal_sites.commit_lift;
                        st.eqb.refuse_pending = true; // st.lambda_e is the zero-scatter lift
                    }
                    st.lambda_i = mj.qs.lambda_i;
                    st.prices_without_second_order = detail::taken_without_second_order(mj.qs);
                }
                st.seed = std::move(mj.qs);
            }
            ++st.out.counters.steps_accepted;
            if (mj.row.verdict == StepVerdict::kAcceptObjectiveStep) {
                ++st.out.counters.diagnostics.accepted_f_type;
            } else {
                ++st.out.counters.diagnostics.accepted_h_type;
            }
            // THE ACCEPTED-ONLY UPDATE: the step just taken -- the SOC
            // correction when it was promoted -- priced at the committed multipliers.
            if (st.qn) {
                qn_offer_committed_pair(st, qn_x_old, qn_ev_old);
            }
            st.rejections_at_iterate = 0;
            st.counted_run_at_iterate = 0;
            st.subproblem_is_stale = true;
            // Active set only -- never the previous step. See this header's
            // WARM SEEDING note: seed.x is the engine's trust-region CENTER,
            // and in step variables that center must be p = 0.
            st.seed.x.setZero();
            st.have_seed = true;
            st.x_stood = mj.unjudged && detail::same_bits(st.x, st.rollback.x);
            continue;
        }
        case MajorOutcome::kFinishManual:
            publish_stop_at(iter, st.exit_reason, st.exit_detail);
            check_major_pushed_once(iter);
            if (best_applies(st.out.status)) {
                return finish_best(st.out.status, false);
            }
            attach_best_iterate(st, st.out.status, st.out);
            // `out` is a member of the solve state, not a local, so this is a
            // MOVE and not the copy the alias would otherwise make. Every other
            // exit already moves it into `finish`.
            return std::move(st.out);
        case MajorOutcome::kFinishCurrent:
            // No FRESH subproblem was solved at this exact iterate this
            // pass (the check runs before build_subproblem); `seed` (if
            // any) is the most recent QP solved AT this same x -- see
            // the WARM SEEDING note for why it always still describes
            // this x rather than some earlier one.
            check_major_pushed_once(iter);
            // A phase reads this where it converged, which is here: every writer of the
            // prices in the last pass is behind.
            phase_prices_without_second_order_ = st.prices_without_second_order;
            // A check that has found an answer has the later word on it.
            kernel_counts_.way_down_refused =
                mj.converged && st.way_down_here &&
                kernel_counts_.end.word != detail::EndWord::kCertified &&
                kernel_counts_.end.word != detail::EndWord::kWayDownLeft;
            if (mj.converged) {
                put_back_row_values(st);
            }
            {
                const bool guard_stall = !mj.converged && !mj.interrupted_exit && !st.repeated_qp &&
                                         st.limit_exit == SolveStatus::kStalled;
                // THE GUARD'S STALL NAMES THE MEASURE THAT REFUSED (v0.2.2): stationarity,
                // complementarity, or both, at the major that completed the window.
                std::string guard_detail;
                if (mj.converged && st.moved_onto_bounds) {
                    guard_detail = kMovedOntoBoundsNote;
                }
                if (st.repeated_qp && !mj.converged) {
                    guard_detail = st.exit_detail;
                }
                if (guard_stall) {
                    const char *stationarity = "a stationarity component stayed above "
                                               "optimality_tol";
                    const char *complementarity = "the complementarity stayed above optimality_tol";
                    guard_detail = st.guard_stall_stationarity && st.guard_stall_complementarity
                                       ? fmt::format("{}, and {}", stationarity, complementarity)
                                   : st.guard_stall_complementarity ? std::string(complementarity)
                                                                    : std::string(stationarity);
                }
                // At the iteration limit after a refusal by a row or bound: what fails.
                if (!mj.converged && !mj.interrupted_exit && !st.repeated_qp && mj.refused_by_row &&
                    st.limit_exit == SolveStatus::kOptimal && !is_restoration_sub_driver_) {
                    guard_detail = describe_failing_test(st, mj, seam);
                }
                publish_stop_at(iter,
                                !mj.converged && mj.interrupted_exit ? interrupt_reason(mj)
                                : guard_stall ? StopReason::kCallerStationarityStalled
                                              : StopReason::kNone,
                                std::move(guard_detail));
            }
            if (!mj.converged && mj.interrupted_exit && stop_returns_best) {
                return finish_best(SolveStatus::kInterrupted);
            }
            // AN END THAT IS NO LOWER POINT THAN THE KEPT ONE is returned only with its word.
            // finish and the last measurement can take that away, so both are done here, and the
            // kept end is then the answer as after any other rest that has reached nothing.
            if (mj.converged && st.end.kept && !st.end.since.lower_point) {
                SqpResult ended = finish_here(SolveStatus::kOptimal);
                finish_columns(ended);
                if (ended.status == SolveStatus::kOptimal) {
                    return ended;
                }
                columns_finished_ = false;
                st.out = std::move(ended);
                kernel_counts_.end.f_left_behind.reset();
                return finish_kept();
            }
            // THE EVALUATION IS LIVE HERE: `st.ev` is at `st.x`, which is the
            // point being returned, and `mj.kkt` was measured from it this
            // pass. No stash had to be carried.
            return finish_here(mj.converged          ? SolveStatus::kOptimal
                               : mj.interrupted_exit ? SolveStatus::kInterrupted
                               : st.limit_exit != SolveStatus::kOptimal
                                   ? st.limit_exit
                                   : SolveStatus::kIterationLimit);
        case MajorOutcome::kFinishBudgetBest: {
            // BUDGETED MODE: report the best-by-(h, f) iterate rather than the
            // last one. `seed` is only this best point's own activity when the
            // best iterate IS the current one -- otherwise it describes a point the
            // returned x has moved away from, exactly the st.resto.moved_x
            // reasoning elsewhere in this loop.
            check_major_pushed_once(iter);
            if (st.repeated_qp) {
                publish_stop_at(iter, StopReason::kNone, st.exit_detail);
            }
            return finish_best(st.limit_exit != SolveStatus::kOptimal
                                   ? st.limit_exit
                                   : SolveStatus::kIterationLimit);
        }
        case MajorOutcome::kFinishQpFailure: {
            // No restoration was consulted on this path -- x is still
            // the pre-trial iterate `mj.qs` was solved at, so its own
            // activity (bound_state/ineq_active) is exactly the region
            // around the point being returned.
            // THE MINOR-CAP EXIT IS NOT AN ARITHMETIC FAILURE: a last QP stopped by its
            // minor-iteration cap ends the solve kStalled beside kSubproblemIterationLimit. Read
            // AFTER the cap retry and the elastic routing had their say (`mj.qs` is the answer
            // they left). Top level only: a restoration sub-solve's status is read by the
            // parent's status switch, which this relabel must not move. Same return-best
            // applicability as kNumericalError (return_best.h), so the point is unchanged.
            const bool minor_cap_exit = !is_restoration_sub_driver_ &&
                                        st.exit_reason == StopReason::kNone &&
                                        mj.qs.status == QpStatus::kIterationLimit;
            // THE TRUST-REGION FLOOR EXIT is kStalled on every driver: the
            // parent's status switch reads a sub-solve's kStalled (the sufficient-reduction
            // resume).
            const bool floor_exit = st.exit_reason == StopReason::kTrustRegionFloor;
            const SolveStatus qp_exit_status =
                (minor_cap_exit || floor_exit) ? SolveStatus::kStalled : map_status(mj.qs.status);
            publish_stop_at(iter,
                            st.exit_reason != StopReason::kNone ? st.exit_reason
                            : minor_cap_exit ? StopReason::kSubproblemIterationLimit
                                             : StopReason::kSubproblemFailure,
                            st.exit_detail);
            check_major_pushed_once(iter);
            // THE NON-FINITE SUBPROBLEM EXIT CLEARS THE MULTIPLIERS,
            // as the non-finite evaluation exit does and as the interior-point
            // engine's non-finite exits do: the point's derivatives are not
            // finite, so no price at it is evidence. The residuals stay what was
            // measured at the point.
            if (best_applies(qp_exit_status)) {
                return finish_best(qp_exit_status, false);
            }
            const bool nonfinite_exit = st.exit_reason == StopReason::kNonFiniteStart ||
                                        st.exit_reason == StopReason::kNonFiniteIterate;
            // The Hessian alone may have failed: the point is then still measurable.
            if (!mj.kkt.finite || !jacobian_values_finite(st.ev)) {
                missing_at_return_ = MissingValues{true, !std::isfinite(st.ev.f), true};
            }
            if (nonfinite_exit) {
                st.lambda_e.setZero();
                st.lambda_i.setZero();
            }
            SqpResult finished =
                finish(seam, std::move(st.out), qp_exit_status, st.x, st.lambda_e, st.lambda_i,
                       mj.kkt, mj.row.f,
                       make_warm_start(seam, &mj.qs, st.qp, st.qp_built, &st.ev, &st.x, st.delta,
                                       st.last_dual_mu, opts_.qp.primal_regularization,
                                       st.strategy.get(), engine_->hot_state()),
                       // Live, like the current-iterate exit: no trial was
                       // taken, so `st.ev` is still at `st.x`.
                       // THE DUAL HALF IS UNMEASURED WHEN THE PRICES WERE CLEARED: `mj.kkt` was
                       // measured at the prices the lines above discarded, and the exported z is
                       // zeroed below, so a stationarity or complementarity read off it would
                       // describe prices the caller is not handed. The primal half stands.
                       stash_declared_diagnostics(st.ev, mj.kkt, st.x, st.lambda_i, seam.lower(),
                                                  seam.upper(), !nonfinite_exit,
                                                  opts_.common.feasibility_tol));
            if (nonfinite_exit) {
                // After the diagnostics, which no longer describe z on this exit (above).
                clear_prices(finished);
            }
            return finished;
        }
        case MajorOutcome::kFinishRestorationSeed:
            // THE ELASTIC REQUESTER'S ACTIVITY SOURCE IS `seed`, NOT `qs`: qs_e
            // (the elastic re-solve) is in the AUGMENTED (original + slack)
            // variable space, so it is never a valid activity source there.
            // This is the one restoration exit that falls back to the prior
            // seed, which is why it has a tag of its own (unless restoration
            // moved x away from what the seed describes; see
            // st.resto.moved_x's own note).
            if (mj.interrupted_exit && stop_returns_best) {
                publish_stop_at(iter, StopReason::kCallbackStop, std::string());
                check_major_pushed_once(iter);
                return finish_best(SolveStatus::kInterrupted);
            }
            publish_stop_at(iter, mj.interrupted_exit ? interrupt_reason(mj) : st.resto.reason,
                            mj.interrupted_exit ? interrupt_detail(st) : st.resto.detail);
            check_major_pushed_once(iter);
            if (!mj.interrupted_exit && best_applies(st.resto.status)) {
                return finish_best(st.resto.status, false);
            }
            return finish_restoration(finish(
                seam, std::move(st.out),
                // THE PARENT'S LATCH OUTRANKS THE PHASE'S VERDICT.
                // A stop taken inside restoration makes this
                // an INTERRUPTED exit of the caller's solve, at the point the
                // parent holds now that restoration has returned; what the
                // sub-solve itself reached is a fact about the SUB-SOLVE.
                // `infeasibility_certified` stays false: it is tried on a
                // kInfeasible result only. (A latch raised on a converged
                // phase's own terminal row never reaches here.)
                mj.interrupted_exit ? SolveStatus::kInterrupted : st.resto.status, st.x,
                st.lambda_e, st.lambda_i, st.resto.kkt, st.resto.f,
                make_warm_start(seam, (!st.resto.moved_x && st.have_seed) ? &st.seed : nullptr,
                                st.qp, st.qp_built, &st.ev, &st.x, st.delta, st.last_dual_mu,
                                opts_.qp.primal_regularization, st.strategy.get(),
                                engine_->hot_state()),
                // THE STASH FOLLOWS THE POINT, exactly as `moved_x` decides
                // everything else on this arm: restoration's own, taken at the
                // restored point inside enter_restoration, when it moved x;
                // this loop's live one at the unchanged `st.x` when it did not.
                st.resto.moved_x ? st.resto.diag
                                 : stash_declared_diagnostics(
                                       st.ev, mj.kkt, st.x, st.lambda_i, seam.lower(), seam.upper(),
                                       !st.resto.duals_cleared, opts_.common.feasibility_tol),
                st.resto.multipliers_are_caller_scale));
        case MajorOutcome::kFinishRestorationQp:
            // THE OTHER THREE REQUESTERS HAND BACK A QP IN THE ORIGINAL
            // VARIABLES -- a failed solve's activity at the floor, or the
            // rejected trial's own kOptimal solution -- and it still describes
            // the region around x unless restoration itself moved x; see
            // st.resto.moved_x's own note.
            if (mj.interrupted_exit && stop_returns_best) {
                publish_stop_at(iter, StopReason::kCallbackStop, std::string());
                check_major_pushed_once(iter);
                return finish_best(SolveStatus::kInterrupted);
            }
            publish_stop_at(iter, mj.interrupted_exit ? interrupt_reason(mj) : st.resto.reason,
                            mj.interrupted_exit ? interrupt_detail(st) : st.resto.detail);
            check_major_pushed_once(iter);
            if (!mj.interrupted_exit && best_applies(st.resto.status)) {
                return finish_best(st.resto.status, false);
            }
            return finish_restoration(finish(
                seam, std::move(st.out),
                // The parent's latch outranks the phase's verdict; see the seed
                // arm above.
                mj.interrupted_exit ? SolveStatus::kInterrupted : st.resto.status, st.x,
                st.lambda_e, st.lambda_i, st.resto.kkt, st.resto.f,
                make_warm_start(seam, st.resto.moved_x ? nullptr : &mj.qs, st.qp, st.qp_built,
                                &st.ev, &st.x, st.delta, st.last_dual_mu,
                                opts_.qp.primal_regularization, st.strategy.get(),
                                engine_->hot_state()),
                // Same rule as the seed arm: the stash follows the
                // point `moved_x` says is being returned.
                st.resto.moved_x ? st.resto.diag
                                 : stash_declared_diagnostics(
                                       st.ev, mj.kkt, st.x, st.lambda_i, seam.lower(), seam.upper(),
                                       !st.resto.duals_cleared, opts_.common.feasibility_tol),
                st.resto.multipliers_are_caller_scale));
        }
    }
}

SolveStatus SqpSolverImpl::map_status(QpStatus qp_status) {
    switch (qp_status) {
    // Not the word "infeasible": that is said of a point which passed the tests of the infeasible
    // exit (enter_restoration), and a subproblem's answer is not asked them. No solve gets here
    // with it: the elastic tier takes every infeasible subproblem.
    case QpStatus::kInfeasible:
    case QpStatus::kOptimal:
    case QpStatus::kIterationLimit:
    case QpStatus::kNumericalError:
    case QpStatus::kInexact:
        break;
    }
    return SolveStatus::kNumericalError;
}

bool SqpSolverImpl::subproblem_failure_at_feasible_point(const MajorState &mj) const {
    return !is_restoration_sub_driver_ &&
           detail::subproblem_failure_at_feasible_point_applies(
               mj.qs.status, mj.feasibility_gates().within(opts_.common.feasibility_tol));
}

bool SqpSolverImpl::trust_region_floor_exit(const MajorState &mj, double f, double pred) const {
    return detail::trust_region_floor_exit_applies(
        mj.feasibility_gates().within(opts_.common.feasibility_tol), f, pred);
}

bool SqpSolverImpl::shrink_hits_floor(double delta) const {
    return std::isfinite(delta) && delta * kTrShrinkFactor < opts_.trust_region_min;
}

double SqpSolverImpl::shrunk_radius(double delta) const {
    return std::isfinite(delta) ? delta * kTrShrinkFactor : opts_.trust_region_max;
}

double SqpSolverImpl::rejected_radius(double delta, double step_inf) const {
    // KLV Sec. 2.3.1: a rejected trial decreases the radius "to a value smaller than
    // min(Delta, ||d||inf)". Halving Delta alone leaves a radius that did not bind the
    // rejected step in force, and the next subproblem returns that step again.
    if (!experimental_.trust_region_shrink_to_step || !std::isfinite(delta)) {
        return shrunk_radius(delta);
    }
    return radius_below_step(delta, step_inf);
}

double SqpSolverImpl::radius_below_step(double delta, double step_inf) const {
    return std::isfinite(step_inf) ? std::min(delta, step_inf) * kTrShrinkFactor
                                   : shrunk_radius(delta);
}

bool SqpSolverImpl::rejection_hits_floor(double delta, double step_inf) const {
    return std::isfinite(delta) && rejected_radius(delta, step_inf) < opts_.trust_region_min;
}

double SqpSolverImpl::start_of_iteration_radius(double delta) const {
    // FLT02 Fig. 2 ("initialize rho >= rho0") and KLV Algorithm 3 ("ensure Delta >=
    // max(Delta0, Delta(k))"), with Delta0 the radius a restoration resumes at, so the
    // resume and every other outer iteration start from the same constant. FLT02
    // Theorem 7 does not need the reset: its f-type case needs the accepted radius
    // bounded below by a positive constant, which the reset gives as min(rho_bar/2,
    // rho0), and a carried radius already has one, because it never falls below
    // trust_region_min (a rejection that would cross the floor leaves the inner loop:
    // see THE RADIUS FLOOR), so the bound is min(rho_bar/2, trust_region_min). Off
    // the key: no change.
    return experimental_.trust_region_reset ? std::max(delta, restoration_restart_radius()) : delta;
}

double SqpSolverImpl::restoration_restart_radius() const {
    const double base = std::isfinite(opts_.trust_region_initial) ? opts_.trust_region_initial
                                                                  : opts_.trust_region_max;
    return std::max(opts_.trust_region_min, kRestoreRadiusFactor * base);
}

void SqpSolverImpl::arm_qp_stop(const std::atomic<bool> *flag) noexcept {
    qp_stop_ = flag;
    engine_->set_stop_flag(flag);
    if (ssn_engine_ != nullptr) {
        ssn_engine_->set_stop_flag(flag);
    }
    if (ipqp_engine_ != nullptr) {
        ipqp_engine_->set_stop_flag(flag);
    }
    if (elastic_ipqp_engine_ != nullptr) {
        elastic_ipqp_engine_->set_stop_flag(flag);
    }
    if (algebra_retry_engine_ != nullptr) {
        algebra_retry_engine_->set_stop_flag(flag);
    }
}

SsnEngine &SqpSolverImpl::ssn_engine() {
    if (ssn_engine_ == nullptr) {
        // THE THREAD COUNT REACHES THE LAZY TIER: the tier holds
        // one persistent factor, configured once at construction, and
        // set_options() drops both tiers so a changed count is picked up by the
        // next first use.
        ssn_engine_ = std::make_unique<SsnEngine>(engine_qp_options(opts_), opts_.common.threads,
                                                  opts_.linear.dense_policy);
        ssn_engine_->set_stop_flag(qp_stop_);
    }
    return *ssn_engine_;
}

SsnOptions SqpSolverImpl::ssn_options(double prox_sigma_init) const {
    SsnOptions sopts;
    sopts.fb_tol = ssn_fb_tol_for(opts_.common.optimality_tol, opts_.common.feasibility_tol);
    sopts.prox_sigma_init = prox_sigma_init;
    // The three research levers, each carried from its own SqpOptions
    // field and each at the value that reproduces the shipped kernel bit
    // for bit when the field is at its default.
    sopts.defer_certification = opts_.advanced.ssn_certify_from_face;
    sopts.sigma_rule = opts_.advanced.ssn_sigma_rule;
    sopts.infeasibility_rule = opts_.advanced.ssn_infeasibility_rule;
    sopts.farkas_residual_tol = opts_.advanced.ssn_farkas_residual_tol;
    sopts.uncertain_tol = opts_.advanced.ssn_uncertain_tol;
    sopts.lm_sigma_c = opts_.advanced.ssn_levenberg_marquardt_scale;
    sopts.lm_sigma_exponent = opts_.advanced.ssn_levenberg_marquardt_exponent;
    return sopts;
}

IpqpEngine &SqpSolverImpl::ipqp_engine() {
    if (ipqp_engine_ == nullptr) {
        // The thread count reaches this tier too; see ssn_engine() above.
        ipqp_engine_ = std::make_unique<IpqpEngine>(engine_qp_options(opts_), opts_.common.threads,
                                                    opts_.linear.dense_policy);
        // task 8: apply the standing trace attachment (a no-op when unset)
        // now that the engine exists -- `attach_trace` cannot reach an engine
        // that has not been constructed yet.
        ipqp_engine_->attach_trace(ipqp_trace_);
        ipqp_engine_->set_stop_flag(qp_stop_);
    }
    return *ipqp_engine_;
}

IpqpEngine &SqpSolverImpl::elastic_ipqp_engine() {
    if (elastic_ipqp_engine_ == nullptr) {
        // HAZARD 2's FIX, AND THE ONLY PLACE IT CAN LIVE. The
        // tier reads a trust-region radius where the walk ignores one: `ipqp_effective_tr_radius`
        // resolves the `+inf` QpSolveOverrides sentinel to THIS field, and `make_ipqp_box` then
        // windows every column around `clamp(0, l, u)` -- slack columns included. The driver has
        // already folded this major's radius into the elastic box (the ladder's caller), so a
        // second window would cap the slacks a second time and can cut off the relaxation's
        // feasible-by-construction witness, whose scaled slack is at most 1. `+inf` disables the
        // window EXACTLY (IpqpBox's own contract: `lo_eff == lower` bit for bit, no arithmetic),
        // which is precisely the walk rung's default-override behaviour.
        //
        // Every OTHER field is `opts_.qp` verbatim, so this tier reads the same tolerance pair
        // and the same regularization pair as the walk, the SSN tier and the primary IPQP tier.
        QpOptions elastic_qp = engine_qp_options(opts_);
        elastic_qp.trust_region_radius = std::numeric_limits<double>::infinity();
        elastic_ipqp_engine_ = std::make_unique<IpqpEngine>(elastic_qp, opts_.common.threads,
                                                            opts_.linear.dense_policy);
        elastic_ipqp_engine_->set_stop_flag(qp_stop_);
        // NO TRACE ATTACHMENT, deliberately. The elastic rungs announce themselves through the
        // ladder's own `qp.mode` line (site `elastic_rung`, mode `ipqp` under this toggle);
        // attaching the sink here would additionally interleave this engine's per-iteration
        // `ipqp.*` events with the PRIMARY tier's under the same schema, and the schema's
        // `solve` id is per-instance -- two engines would emit colliding ids into one stream.
    }
    return *elastic_ipqp_engine_;
}

QpEngine &SqpSolverImpl::cap_retry_engine(Index cap) {
    // REBUILT WHEN THE CAP MOVES, which within one solve it does not: the
    // derivation reads n, mi and the count of really-bounded columns, and none
    // of the three changes between the majors of a solve. Across solves on one
    // driver, or between a solve and its restoration sub-solve's own driver, it
    // can -- so the cap the instance was built at is remembered and compared
    // rather than assumed.
    if (cap_retry_engine_ == nullptr || cap_retry_engine_cap_ != cap) {
        // Every field is `opts_.qp` verbatim but `max_iter`, so the retry reads
        // the same tolerance pair and the same regularization pair as the solve
        // it is retrying -- the elastic rung tier's own construction, with one
        // field changed instead of that one's `tr_radius`. An ENGAGED value is
        // an explicit absolute cap by QpOptions::max_iterations's own rule, so it wins
        // outright over the size-derived default.
        QpOptions retry_qp = engine_qp_options(opts_);
        retry_qp.max_iterations = cap;
        cap_retry_engine_ = std::make_unique<QpEngine>(retry_qp, opts_.common.threads,
                                                       opts_.linear.dense_policy, experimental_.qp);
        cap_retry_engine_cap_ = cap;
        cap_retry_engine_->set_dump(qp_dump_config(opts_, dump_solver_id_));
        // NO LEDGER, deliberately, and on the lazy tiers' own precedent: the
        // record labels are a per-DRIVER sequence keyed off the PRIMARY
        // engine's solve counter, so a second QpEngine writing into the same
        // prefix would interleave a second `<prefix>_qp_N` series with it. The
        // retry's work is published where the rest of this task's evidence is
        // -- SqpCounters::diagnostics.qp_cap_retries, and the minors and factorizations it
        // folds into the aggregates.
    }
    return *cap_retry_engine_;
}

QpEngine &SqpSolverImpl::algebra_retry_engine() {
    if (algebra_retry_engine_ == nullptr) {
        // `opts_.qp` verbatim but the working-set algebra, as cap_retry_engine() changes only
        // the cap: the same tolerances, regularization and cap as the solve it retries.
        QpOptions retry_qp = engine_qp_options(opts_);
        retry_qp.working_set_algebra =
            retry_qp.working_set_algebra == QpWorkingSetAlgebra::kSchurBorder
                ? QpWorkingSetAlgebra::kRefactorize
                : QpWorkingSetAlgebra::kSchurBorder;
        algebra_retry_engine_ = std::make_unique<QpEngine>(
            retry_qp, opts_.common.threads, opts_.linear.dense_policy, experimental_.qp);
        algebra_retry_engine_->set_dump(qp_dump_config(opts_, dump_solver_id_));
        algebra_retry_engine_->set_stop_flag(qp_stop_);
    }
    return *algebra_retry_engine_;
}

bool SqpSolverImpl::kernel_alone([[maybe_unused]] const SolveState &st) const noexcept {
#if defined(HVEN_HAS_QP_KERNEL)
    return active_set_kernel_ && !walk_behind_kernel_ && opts_.qp_mode == QpMode::kWalk &&
           !st.qn_bridge && !experimental_.qp.converged_refinement;
#else
    return false;
#endif
}

bool SqpSolverImpl::end_is_checked(const SolveState &st) const noexcept {
    return kernel_alone(st) && !is_restoration_sub_driver_ &&
           opts_.hessian_mode == SqpHessianMode::kExact;
}

void SqpSolverImpl::keep_end(SolveState &st, const MajorState &mj) const {
    KeptEnd &end = st.end.here.emplace();
    end.x = st.x;
    end.lambda_e = st.lambda_e;
    end.lambda_i = st.lambda_i;
    end.ev = st.ev;
    end.kkt = mj.kkt;
    end.row = mj.row;
    end.seed = st.seed;
    end.have_seed = st.have_seed;
    end.qp = std::move(st.qp);
    st.subproblem_is_stale = true; // taken away, so it is built anew
    end.qp_built = st.qp_built;
    end.delta = st.delta;
    end.last_dual_mu = st.last_dual_mu;
    if (const auto *funnel = dynamic_cast<const FunnelStrategy *>(st.strategy.get())) {
        end.funnel = *funnel;
    }
    end.infeasibility_second_order = st.out.infeasibility_second_order;
    end.moved_onto_bounds = st.moved_onto_bounds;
}

void SqpSolverImpl::put_back_end(SolveState &st, MajorState &mj, KeptEnd &&end) {
    st.x = std::move(end.x);
    st.lambda_e = std::move(end.lambda_e);
    st.lambda_i = std::move(end.lambda_i);
    st.ev = std::move(end.ev);
    mj.kkt = std::move(end.kkt);
    mj.row = std::move(end.row);
    mj.converged = true;
    mj.interrupted_exit = false;
    mj.token_exit = false;
    st.seed = std::move(end.seed);
    st.have_seed = end.have_seed;
    st.qp = std::move(end.qp);
    st.qp_built = end.qp_built;
    st.delta = end.delta;
    st.last_dual_mu = end.last_dual_mu;
    if (auto *funnel = dynamic_cast<FunnelStrategy *>(st.strategy.get()); funnel && end.funnel) {
        *funnel = *end.funnel;
    }
    st.out.infeasibility_second_order = end.infeasibility_second_order;
    st.moved_onto_bounds = end.moved_onto_bounds;
    put_back_row_values(st);
}

double SqpSolverImpl::feasibility_moves_f(const SolveState &st, const Vec &lambda_e,
                                          const Vec &lambda_i, const Vec &z) const {
    const detail::ProblemScaling &sc = st.solve_scaling;
    const auto sum = [](const Vec &v, const Vec *factors) {
        return factors != nullptr ? v.cwiseAbs().dot(*factors) : v.lpNorm<1>();
    };
    const double rows = sum(lambda_e, sc.active ? &sc.eq_rows : nullptr) +
                        sum(lambda_i, sc.active ? &sc.ineq_rows : nullptr);
    const double bounds =
        column_units_ != nullptr ? z.cwiseAbs().cwiseQuotient(*column_units_).sum() : z.lpNorm<1>();
    return opts_.common.feasibility_tol * (rows + bounds);
}

std::optional<detail::ElasticRungKernel>
SqpSolverImpl::elastic_rung_kernel([[maybe_unused]] const SolveState &st) {
#if defined(HVEN_HAS_QP_KERNEL)
    if (kernel_alone(st) && opts_.advanced.elastic_rung_engine == SqpElasticRungEngine::kWalk) {
        if (kernel_rung_engine_ == nullptr) {
            kernel_rung_engine_ = std::make_shared<detail::KernelQpAdapter>(kernel_options());
        }
        return detail::ElasticRungKernel{*kernel_rung_engine_, qp_stop_, elastic_kernel_counts_};
    }
#endif
    return std::nullopt;
}

IpqpEngine *SqpSolverImpl::elastic_rung_tier() {
    // THE ONE PLACE THE TOGGLE IS READ, so both ladder call sites -- the kIpqp arm's certified
    // fallback and the walk route's own kInfeasible consumer -- resolve it identically. At the
    // shipped default this returns nullptr WITHOUT constructing anything, which is what makes
    // `kWalk` byte-for-byte the driver without this option: no second backend session, no
    // second engine.
    switch (opts_.advanced.elastic_rung_engine) {
    case SqpElasticRungEngine::kWalk:
        return nullptr;
    case SqpElasticRungEngine::kTier:
        return &elastic_ipqp_engine();
    }
    // UNREACHABLE: `validate()` refuses an out-of-range value at construction and at
    // `set_options`, so this is the dispatch's own defence-in-depth, not a routing outcome.
    throw std::invalid_argument(
        "SqpSolver: elastic_rung_engine is not an ElasticRungEngine enumerator at the elastic "
        "rung's "
        "dispatch -- SqpOptions validation should have refused it at construction");
}

IpqpOptions SqpSolverImpl::ipqp_options(bool structure_epoch_moved) const {
    IpqpOptions iopts = opts_.advanced.ipqp;
    // A NARROWING ONLY (see the declaration's own note): the caller's kill switch, ANDed with
    // "the analysis this engine holds was taken at the epoch we are still in". `&&` rather
    // than assignment -- a caller who turned hoisting off never gets it back on.
    iopts.hoist_symbolic_analysis = iopts.hoist_symbolic_analysis && !structure_epoch_moved;
    return iopts;
}

bool SqpSolverImpl::route_through_ssn_warm_grade(const QpProblem &qp, const IpqpResult &ires,
                                                 double delta, double &ssn_prox_ingested,
                                                 Index &ssn_budget_charge, SqpCounters &counters,
                                                 QpSolution &qs, detail::QnLiftBridge *qn) {
    // THE PROXIMAL CARRY PARTICIPATES: `sqp_warm_state.h`'s
    // `prox_sigma` is the maximum over ANY SSN subproblem of the solve, and one reached
    // through the kIpqp chain is one. Spent ONE-SHOT, exactly as the kSsn arm spends it.
    SsnOptions sopts = ssn_options(ssn_prox_ingested);
    ssn_prox_ingested = 0.0;
    // THE R5 LEVER, FORCED OFF ON THIS PATH: a deferred certification leaves pending evidence
    // some call site must then finish or discard, and the kSsn arm's hoisted face solve --
    // the thing that owns it -- is not on this route.
    sopts.defer_certification = false;
    QpSolveOverrides ssn_overrides;
    ssn_overrides.trust_region_radius = delta;
    // The warm grade, through the SAME seeding function the kSsn arm uses on a
    // previous major's QpSolution: duals, bound prices and the binary activity
    // both halves.
    const QpSolution grade = ipqp_result_to_qp_solution(ires, experimental_.qp);
    SsnStart start = ssn_start_from_qp_seed(&grade, qp);
    // THE IPQP TIER EXPORTS SIGN-CONSISTENT PRICES (ipqp_engine.cpp: zl at kAtLower, zu at
    // kAtUpper, each only on a side `qp` has), so the projection must leave them untouched
    // here. One that fires on this route would be masking an IPQP export regression.
    // The one exemption: a non-finite price block is left empty (cold) by ssn_start_from_qp_seed,
    // which is not the projection firing. lambda_e / lambda_i are not compared here.
    assert(((start.z.size() == 0 && !grade.z.allFinite()) ||
            (start.z.size() == grade.z.size() && (start.z.array() == grade.z.array()).all())) &&
           "the SSN start projection fired on an IPQP export");
    // ... AND THE PRIMAL, which section 2.3 item 4 asks for ("SSN from (x, lambda)") and
    // which the kSsn arm deliberately does NOT carry: its seed is the PREVIOUS major's answer
    // in a p = 0 window, while here it is THIS subproblem's own iterate.
    //
    // THE WINDOW IS THE TIER'S, NOT THE ITERATE'S: `SsnEngine` centres on `box_center` when
    // one is supplied and on `start.x` otherwise, so passing the iterate WITHOUT the centre
    // would silently recentre the window -- what refine_on_face's precondition warns about.
    // A non-finite iterate (an escaped tier can stop anywhere) is left empty, a cold primal, as
    // ssn_start_from_qp_seed leaves a non-finite dual block: the engine refuses non-finite data.
    start.x = ires.x.allFinite() ? ires.x : Vec();
    start.box_center = ires.box.centre;
    assert_ssn_warm_grade_window(ires, start, ssn_overrides, opts_.qp);
    SsnResult sres;
    // THE GRADE'S `qp.mode` line is written below, once its usability verdict is in.
    HVEN_SQP_SEAM_ROUTE(kSsn);
    detail::inner_ssn(
        detail::InnerPlace::kSemismoothWarmGrade, &inner_failures_, ssn_engine(), qn, sres, [&] {
            qn != nullptr ? qn->solve(ssn_engine(), qp, start, sopts, ssn_overrides, &sres)
                          : ssn_engine().solve(qp, start, sopts, ssn_overrides, &sres);
        });
    HVEN_SQP_SEAM_SOURCE(sres);
    (void)admit_ssn_answer(ssn_engine(), qp.n(), qp.me(), qp.mi(),
                           sres); // THE ANSWER GUARD AT THE SOURCE
    accumulate_ssn_counters(counters.diagnostics.ssn, sres.counters);
    ssn_budget_charge += sres.factorizations;
    // THE EXPORT SIDE OF THE CARRY, over EVERY subproblem including escaped ones, and the
    // CENTRE only from a usable exit. Both rules are the kSsn arm's own, and its notes there
    // carry the reasoning.
    ssn_prox_sigma_out_ = std::max(ssn_prox_sigma_out_, sres.prox_sigma);
    // A STOP abandons the subproblem: the grade's work is charged, and it is
    // neither counted as a route nor traced. The caller hands nothing to the walk.
    if (detail::stop_flag_set(qp_stop_)) [[unlikely]] {
        charge_ssn_subproblem_cost(counters, sres);
        return false;
    }
    ++counters.diagnostics.ipqp.ipqp_to_ssn;
    // HOISTED so the trace line below can read it once: the verdict
    // is what tells the grade's own `qp.mode` outcome apart, and computing it
    // twice would let the two readings drift.
    const bool grade_is_usable = ssn_exit_is_a_usable_step(sres, sopts.fb_tol);
    // ONE LINE FOR THE GRADE'S OWN SSN INVOCATION, at `site` `ssn_warm_grade`:
    // it runs INSIDE the kIpqp arm, whose `dispatch` line already reads `routed`,
    // so this is the second half of that hand-off, not a second dispatch.
    //
    // A grade the walk then re-solves is itself `routed`.
    if (ipqp_trace_ != nullptr) {
        QpModeTraceEvent mev;
        mev.mode = QpTraceMode::kSsn;
        mev.outcome = grade_is_usable ? QpTraceOutcome::kOptimal : QpTraceOutcome::kRouted;
        mev.iters = sres.counters.ssn_iters;
        mev.site = QpTraceModeSite::kSsnWarmGrade;
        emit_trace_qp_mode(mev);
    }
    if (!grade_is_usable) {
        // THE SSN TIER'S OWN HAND-OFF, counted in the SSN tier's own census and not in the
        // IPQP routing pair: `ipqp_to_ssn` records where the routing chain SENT this
        // subproblem; what the SSN tier then did is `ssn_escapes`' business, as under kSsn.
        if (sres.escape_reason == SsnEscape::kNone) {
            ++counters.diagnostics.ssn.ssn_escapes;
            ++counters.diagnostics.ssn.ssn_escape_gate_refused;
        }
        charge_ssn_subproblem_cost(counters, sres);
        return true;
    }
    if (sres.prox_sigma > ssn_prox_center_sigma_out_) {
        ssn_prox_center_sigma_out_ = sres.prox_sigma;
        ssn_prox_center_x_out_ = sres.x;
        bool lift_ok = true;
        ssn_prox_center_lambda_out_ = prox_center_lambda(eq_basis_view_, sres.lambda_e,
                                                         sres.lambda_i, lift_ok, &inner_failures_);
        if (!lift_ok) {
            ++eq_prox_lift_failures_;
        }
    }
    qs = ssn_result_to_qp_solution(sres, experimental_.qp);
    // --- TIER 3, ON THE SSN's OWN FACE -------------------------------------
    // PARITY WITH THE kSsn ARM IS THE RULE: that arm refines
    // EVERY certifying SSN exit, and reaching SSN through the IPQP chain does not stop
    // section 2.3 item 1 applying. THE COUNTERS ARE THE SSN TIER'S, not the IPQP pair's.
    QpSolution refined;
    HVEN_SQP_SEAM_ROUTE(kFace);
    // trace: qp.mode silent -- the tier-3 face EQP on the warm grade's face; excluded
    // by kind (QpModeTraceEvent), on the same terms as the kSsn arm's own.
    const auto refine = [&] {
        return qn != nullptr ? qn->refine_on_face(*engine_, qp, qs, ssn_overrides, refined)
                             : engine_->refine_on_face(qp, qs, ssn_overrides, refined);
    };
    const QpStatus refined_outcome = detail::inner_face(
        detail::InnerPlace::kFaceWarmGrade, &inner_failures_, *engine_, qn, qp, refined, refine);
    const bool took = detail::face_refinement_taken(admitted_face(qp, refined_outcome, refined),
                                                    refined, inexact_bounds(), counters);
    const Index refine_facts = refined.counters.factorizations;
    const Index refine_steps = refined.counters.diagnostics.eqp_refine_steps;
    // The same read, for the EQP-refinement counter group this call can also have spent
    // (solver_counters.h): read BEFORE the swap below overwrites
    // `refined.counters`, charged after it, exactly as the two above.
    const Index refine_res_iters = refined.counters.diagnostics.eqp_refine_iters;
    const Index refine_refusals = refined.counters.diagnostics.eqp_residual_refusals;
    const Index refine_drift_refusals = refined.counters.diagnostics.eqp_row_drift_refusals;
    const Index refine_gray = refined.counters.diagnostics.optimal_row_gray_exits;
    const Index refine_scaled = refined.counters.diagnostics.sparse_scaled_retakes;
    const Index refine_matched = refined.counters.diagnostics.sparse_matched_retakes;
    const Index refine_retake_refused = refined.counters.diagnostics.sparse_retake_refusals;
    const Index refine_polish = refined.counters.diagnostics.eqp_polish_steps;
    const Index refine_cond = refined.counters.diagnostics.dense_platform_retakes;
    const Index refine_flagged = refined.counters.diagnostics.dense_flagged_factorizations;
    const Index refine_dense = refined.counters.dense_factorizations;
    const Index refine_refactors = refined.counters.diagnostics.dense_singular_refactors;
    const Index refine_shifted_refusals = refined.counters.diagnostics.dense_shifted_solve_refusals;
    // The face's certificate reading, carried across the swap below like
    // the EQP-refinement group: it travels with whichever answer this subproblem keeps.
    QpCounters refine_cert;
    detail::fold_terminal_certificate_counters(refine_cert, refined.counters);
    if (took) {
        for (Index j = 0; j < refined.lambda_i.size(); ++j) {
            if (refined.lambda_i(j) < 0.0) {
                ++counters.diagnostics.ssn.ssn_refine_neg_duals;
            }
        }
        refined.counters = qs.counters;
        qs = std::move(refined);
        ++counters.diagnostics.ssn.ssn_refinements;
    } else {
        ++counters.diagnostics.ssn.ssn_refine_refused;
    }
    counters.diagnostics.ssn.ssn_refine_factorizations += refine_facts;
    qs.counters.factorizations += refine_facts;
    qs.counters.diagnostics.eqp_refine_steps += refine_steps;
    qs.counters.diagnostics.eqp_refine_iters += refine_res_iters;
    qs.counters.diagnostics.eqp_residual_refusals += refine_refusals;
    qs.counters.diagnostics.eqp_row_drift_refusals += refine_drift_refusals;
    qs.counters.diagnostics.optimal_row_gray_exits += refine_gray;
    qs.counters.diagnostics.sparse_scaled_retakes += refine_scaled;
    qs.counters.diagnostics.sparse_matched_retakes += refine_matched;
    qs.counters.diagnostics.sparse_retake_refusals += refine_retake_refused;
    qs.counters.diagnostics.eqp_polish_steps += refine_polish;
    qs.counters.diagnostics.dense_platform_retakes += refine_cond;
    qs.counters.diagnostics.dense_flagged_factorizations += refine_flagged;
    qs.counters.dense_factorizations += refine_dense;
    qs.counters.diagnostics.dense_singular_refactors += refine_refactors;
    qs.counters.diagnostics.dense_shifted_solve_refusals += refine_shifted_refusals;
    detail::fold_terminal_certificate_counters(qs.counters, refine_cert);
    ssn_budget_charge += refine_facts;
    return false;
}

detail::SqpWarmState SqpSolverImpl::make_warm_start(AssemblyEvalSeam &seam,
                                                    const QpSolution *activity, const QpProblem &qp,
                                                    bool qp_built, const NlpEval *probe_ev,
                                                    const Vec *probe_x, double delta,
                                                    double dual_mu_eff, double primal_delta_eff,
                                                    const GlobalizationStrategy *strategy,
                                                    std::shared_ptr<const HotState> hot) {
    detail::SqpWarmState w;
    // TRUE ON EVERY EXIT BUT ONE -- see THE UNEVALUABLE EXIT above, and
    // sqp_warm_state.h's `valid` note, which documents that exception as the
    // boundary of its "a failed solve's point is still safe evidence"
    // contract. A null `probe_ev` IS that exit.
    w.valid = probe_ev != nullptr;
    w.hot = std::move(hot);

    const Index n = seam.n();
    const Index mi = seam.mi();
    w.qp_working_set = WorkingSet(n, mi);
    w.ineq_active.assign(static_cast<std::size_t>(mi), 0);
    w.bound_active.assign(static_cast<std::size_t>(n), 0);
    if (activity != nullptr) {
        w.qp_working_set.bound_state() = activity->bound_state;
        for (std::size_t j = 0; j < activity->ineq_active.size(); ++j) {
            if (activity->ineq_active[j]) {
                w.qp_working_set.add_ineq(static_cast<Index>(j));
                w.ineq_active[j] = 1;
            }
        }
        for (std::size_t i = 0; i < activity->bound_state.size(); ++i) {
            switch (activity->bound_state[i]) {
            case BoundState::kAtLower:
                w.bound_active[i] = -1;
                break;
            case BoundState::kAtUpper:
            case BoundState::kFixed: // see sqp_warm_state.h's bound_active note
                w.bound_active[i] = 1;
                break;
            case BoundState::kFree:
                w.bound_active[i] = 0;
                break;
            }
        }
    }

    // Only a FunnelStrategy exposes a width to read (funnel.h's
    // GlobalizationStrategy has no such virtual); a caller-supplied
    // strategy of another type, or one not yet reset(), leaves the
    // "unset" sentinel.
    if (const auto *funnel = dynamic_cast<const FunnelStrategy *>(strategy)) {
        if (funnel->initialized()) {
            w.funnel_width = funnel->width();
        }
    }
    w.tr_radius = delta;
    w.primal_delta = primal_delta_eff;
    w.dual_mu = dual_mu_eff;
    // THE ZERO-MAJOR EXIT: no subproblem was built, and the middle branch hashes the
    // structure one would have (subproblem_structure_hash). It makes no model call.
    // The last branch is THE UNEVALUABLE EXIT: no probe, and the hash
    // stays at sqp_warm_state.h's sentinel on an object already marked cold.
    if (qp_built) {
        w.structure_hash = detail::structural_hash(qp);
    } else if (probe_ev != nullptr) {
        if (opts_.hessian_mode == SqpHessianMode::kLbfgsDamped) {
            w.structure_hash = detail::structural_hash(seam.build_subproblem_without_hessian(
                *probe_ev, *probe_x, 1.0, qn_probe_struct(n), 1.0));
        } else {
            w.structure_hash = seam.subproblem_structure_hash(*probe_ev);
        }
    }
    return w;
}

void SqpSolverImpl::attach_best_iterate(const SolveState &st, SolveStatus status,
                                        SqpResult &out) const {
    out.best_iterate.reset();
    if (!st.mb.snap_valid || status == SolveStatus::kOptimal ||
        status == SolveStatus::kAcceptable) {
        return;
    }
    out.best_iterate = st.mb.snap;
    IterationSnapshot &best = *out.best_iterate;
    // The same export-boundary sign repair the primary point's inequality prices
    // get, so a best iterate returned as the primary carries what it would
    // carry on any other exit. Its disclosure counters are the primary's, not
    // the snapshot's, so the sweep's own are discarded.
    Vec lambda_i = st.mb.rows_lambda_i;
    SsnCounters discarded;
    sweep_negative_face_prices(lambda_i, discarded);
    // Into the row space by the event's own maps.
    detail::compose_event_lambda(callback_rows_, st.mb.rows_lambda_e, lambda_i, best.lambda);
    detail::compose_event_rows(callback_rows_, best.x, st.mb.rows_ce, st.mb.rows_ci, best.g,
                               best.row_violation);
    detail::split_bound_multipliers(best.z, best.z_lower, best.z_upper);
}

SqpResult SqpSolverImpl::finish(AssemblyEvalSeam &seam, SqpResult out, SolveStatus status,
                                const Vec &x, const Vec &lambda_e, const Vec &lambda_i,
                                const SqpKkt &kkt, double f, detail::SqpWarmState warm,
                                const DeclaredDiagnosticsStash &stash,
                                bool multipliers_are_caller_scale) {
    // A VALUE, NOT A REFERENCE INTO THE SEAM, and the distinction is
    // load-bearing rather than stylistic. The caller-scale re-measurement below
    // puts the seam back to the identity for the length of one evaluation; a
    // reference here would ALIAS the member being overwritten, so every later
    // read of `sc` would see the identity and the restore would hand the
    // identity back instead of the factors. Free when inactive -- both factor
    // blocks are then empty.
    const detail::ProblemScaling sc = seam.scaling();
    finish_exported_feasibility_price_ = multipliers_are_caller_scale;
    finished_radius_ = warm.tr_radius;
    out.status = status;
    if (finish_state_ != nullptr) {
        attach_best_iterate(*finish_state_, status, out);
        if (status == SolveStatus::kOptimal && (sc.active || column_units_ != nullptr)) {
            // Set aside for a final measurement that fails (settle_verdict).
            attach_best_iterate(*finish_state_, SolveStatus::kNumericalError, out);
            withheld_best_ = std::move(out.best_iterate);
            out.best_iterate.reset();
        }
    }
    out.x = x;
    detail::engine_rows(out).lambda_e = lambda_e;
    detail::engine_rows(out).lambda_i = lambda_i;
    // ===================================================================
    // THE PROBLEM-SCALING UNSCALE, FIRST AT THIS BOUNDARY. Everything below
    // this block -- the sign sweep, the terminal-KKT record, the warm-start
    // capture -- then operates on CALLER-scale values, which is what makes
    // their contracts hold unchanged whether the solve was scaled or not.
    //
    // BEFORE THE SIGN SWEEP, DELIBERATELY, and it matters for the
    // disclosure rather than for the repair. A positive diagonal scaling cannot
    // change a multiplier's SIGN, so which entries the sweep clamps is the same
    // either way; but `ssn_sign_sweep_max` records a MAGNITUDE, and the sweep's
    // disclosure bounds the reported stationarity gap by that magnitude times
    // the largest column sum of |Ji| over the cut rows. Both halves of that product must be in one
    // space for the bound to mean anything, and the space the stationarity is reported in is the
    // caller's.
    // ===================================================================
    // NOT `multipliers_are_caller_scale`: at the restoration exit that adopts
    // the sub-solve's own selectors, these blocks never entered the scaled
    // space -- that sub-solve ran unscaled over the raw model -- so mapping
    // them would divide a caller-scale price by `sf` a second time. See the
    // parameter's own contract (sqp_solver.h).
    if (sc.active && !multipliers_are_caller_scale) {
        // lambda_j = s_j * lambda~_j / sf, z = z~ / sf -- the ENGINE->CALLER
        // direction of problem_scaling.h's multiplier map. The bound duals
        // carry only sf because no bound was scaled.
        if (detail::engine_rows(out).lambda_e.size() == sc.eq_rows.size()) {
            detail::engine_rows(out).lambda_e =
                (detail::engine_rows(out).lambda_e.array() * sc.eq_rows.array() / sc.obj).matrix();
        }
        if (detail::engine_rows(out).lambda_i.size() == sc.ineq_rows.size()) {
            detail::engine_rows(out).lambda_i =
                (detail::engine_rows(out).lambda_i.array() * sc.ineq_rows.array() / sc.obj)
                    .matrix();
        }
    }
    // THE SIGN SWEEP, AT THE ONE EXPORT BOUNDARY THIS DRIVER
    // HAS. See sweep_negative_face_prices' own contract (sqp_solver.h) for
    // the repair, for the measurement that ruled OUT sweeping at the adoption
    // site instead, and for what this placement leaves behind; only the
    // mechanics are here.
    //
    // THREE PRODUCERS, and
    // the registration is this line plus the placement it describes:
    //   1. `ssn_result_to_qp_solution` -- a certifying SSN exit's own prices;
    //   2. `QpEngine::refine_on_face`  -- the tier-3 face pricing, which is
    //      where the historic negative prices actually came from;
    //   3. the INTERIOR-POINT TIER -- a producer of the FACE, not of prices: it never
    //      exports its own barrier duals (every route replaces them), so the third-producer
    //      pin measures the refine-ACCEPTED path where its classification decides pricing.
    // ALL THREE PASS THROUGH THIS ONE CALL, and that is the whole of what
    // makes the disclosed caveat below ("terminal KKT is measured at PRE-sweep
    // multipliers") true with three producers rather than two: there is no
    // second export boundary for a third producer to have missed. The
    // executable guard is tests/sqp/test_sqp_solver.cpp's
    // SqpSolverSignSweep.ACorrectlySignedSolveSweepsNothingUnderEveryKernel,
    // which now runs all three modes, and the kIpqp arm of
    // test_ipqp_dispatch.cpp's export pins.
    //
    // BEFORE `record_terminal_kkt` in program order but NOT before the
    // measurement it records: `kkt` was computed by the caller, at the
    // multipliers the solve actually reached. That is deliberate and it is
    // the whole of the cost -- a solve with `ssn_sign_swept > 0` reports a
    // stationarity taken at prices its own `lambda_i` no longer holds, off by
    // at most `ssn_sign_sweep_max` times the largest column sum of |Ji| over the
    // cut rows. THE STATUS IS HELD AGAINST THE RETURNED PRICES at the end of this
    // function.
    // THE PRE-SWEEP CALLER-SCALE MULTIPLIERS, held for the re-measurement below
    // so that the four terminal columns mean the SAME thing whether the solve
    // was scaled or not. sqp_solver_types.h's sign-sweep qualification says they describe the
    // PRE-sweep multipliers; measuring the scaled path at the POST-sweep ones
    // would quietly make that text false for exactly the solves this layer
    // touches. Empty, and free, when the solve is unscaled.
    const Vec pre_sweep_lambda_e = sc.active ? detail::engine_rows(out).lambda_e : Vec();
    const Vec pre_sweep_lambda_i = sc.active ? detail::engine_rows(out).lambda_i : Vec();
    // Filled only on the scaled re-measurement arm below; the unscaled path --
    // the shipped default, and every path the U0 replay covers -- reports the
    // caller's stash unchanged, because the space the solve ran in IS the
    // caller's.
    DeclaredDiagnosticsStash caller_scale_declared;
    const Index cut_before = out.counters.diagnostics.ssn.ssn_sign_swept;
    sweep_negative_face_prices(detail::engine_rows(out).lambda_i, out.counters.diagnostics.ssn);
    const bool prices_cut = out.counters.diagnostics.ssn.ssn_sign_swept > cut_before;
    out.f = sc.active ? f / sc.obj : f;
    // THE REPORT, and the two residuals it reconciles. `kkt` was measured in
    // the space the solve ran in, so on a scaled solve it is the SCALED
    // residual -- the number the convergence test actually gated on, which is
    // recorded as such -- and the four terminal fields are then RE-MEASURED at
    // the caller's scale, because SqpOptions::row_scaling promises they
    // describe the problem the caller posed. One extra evaluation, on the
    // scaled path only.
    record_scaling_report(out, sc, kkt);
    bool bound_prices_reformed = false;
    if (sc.active && !missing_at_return_.measurable(rests_on_rows(status))) {
        // The solve ended because the model could not be evaluated here: not asked again, and
        // reported as a measurement that failed. What is held is in the engine's units.
        // DEFENSIVE: today such a point has no finite KKT measurement either, and the arms below
        // would not evaluate it; this guards against asking again should one be finite.
        // A missing objective is NaN in `f` already (trial_values, read_rows_then_objective).
        out.z = multipliers_are_caller_scale ? kkt.z : Vec(kkt.z / sc.obj);
        clear_diagnostics(out);
    } else if (sc.active && kkt.finite && x.allFinite()) {
        // THE EVALUATION IS TAKEN UNSCALED RATHER THAN SCALED-THEN-INVERTED.
        // Multiplying by a factor and dividing it back out is NOT the identity
        // in floating point, and these four columns are compared against
        // independent measurements of the caller's own model -- so the seam is
        // put back to the identity for the length of one evaluation and
        // restored, which makes the result bit-for-bit what an unscaled solve
        // would have measured. Restored unconditionally: `capture_completed_
        // warm_start` reads this seam after solve_impl returns.
        seam.install_scaling(detail::ProblemScaling{});
        const FinalMeasurement measured = final_measurement(
            seam, rests_on_rows(status), x, pre_sweep_lambda_e, pre_sweep_lambda_i,
            opts_.common.feasibility_tol, missing_at_return_.f, missing_at_return_.gradient,
            out.evaluation_errors);
        ++out.counters.evals_full;
        const NlpEval &caller_ev = measured.ev;
        const SqpKkt &caller_kkt = measured.kkt;
        // THE OBJECTIVE READ HERE, or NaN, for the reason just given: the held one is
        // (f * sc.obj) / sc.obj, which need not be the caller's in the last digit.
        out.f = caller_ev.f;
        if (multipliers_are_caller_scale && status == SolveStatus::kInfeasible &&
            column_caller_seam_ == nullptr) {
            returned_rows_ = detail::linearized_rows(x, caller_ev);
        }
        record_terminal_kkt(out, caller_kkt);
        // THE BOUND PRICES COME FROM THAT SAME MEASUREMENT, not from a
        // divide-back of the engine's. `z` is a coordinate of `grad_lag`, which
        // is precisely what was just re-measured on the caller's own model and
        // for exactly the reason stated above -- multiplying by a factor and
        // dividing it back is not the identity in floating point. Taking it
        // here puts `out.z` on the same footing as the four residuals beside
        // it, so the round trip holds to the same standard rather than to a
        // looser one.
        //
        // EXCEPT AT THE ADOPTING RESTORATION EXIT, where `kkt.z` is not a
        // measurement of this model at all: it is the feasibility problem's own
        // bound price, deliberately substituted for the subgradient certificate
        // (see that exit's note on why grad L's bound price would be wrong
        // there), and it is already in the caller's units.
        //
        // ASSIGNED BEFORE THE SHARED DIAGNOSTICS BELOW,
        // which read it: an earlier version computed them from `caller_kkt.z` and then
        // returned a DIFFERENT bound price on this one exit.
        //
        // AND A MEASUREMENT WITHOUT THE GRADIENT HAS NO PRICE TO GIVE: the engine's own,
        // formed with the gradient of the iterate's evaluation at this point, is mapped back
        // instead, as on the arm below. Never one formed without the gradient, which would be
        // finite and wrong.
        if (multipliers_are_caller_scale) {
            out.z = kkt.z;
        } else if (caller_kkt.finite && measured.gradient_measured) {
            // FORMED AT THE RETURNED PRICES where one was set to 0: the measurement was taken at
            // the prices before. The same evaluation; no model call.
            out.z = prices_cut ? evaluate_kkt_without_objective(seam, caller_ev, x,
                                                                detail::engine_rows(out).lambda_e,
                                                                detail::engine_rows(out).lambda_i,
                                                                opts_.common.feasibility_tol)
                                     .z
                               : caller_kkt.z;
        } else {
            out.z = kkt.z / sc.obj;
        }
        // AND THE SHARED DECLARED DIAGNOSTICS FROM THE SAME MEASUREMENT, not
        // from the stash. The stash was taken in the space the solve RAN in;
        // these four are contractually in the CALLER's units, and this arm is
        // the one place a caller-scale evaluation of the returned point exists.
        // The seam is at the identity here, so `lower()`/`upper()` are the
        // declared box either way -- the box is not scaled.
        //
        // AT THE RETURNED DUALS, which is where these four
        // part company with the terminal columns above. Those describe the
        // PRE-SWEEP multipliers by disclosure; the SHARED four are
        // contractually a statement about the values this call RETURNS, so
        // they are taken at `out.lambda_e`, `out.lambda_i` (POST-sweep) and
        // `out.z` (the price that leaves, certificate or measurement).
        //
        // Through the FULL-ARGUMENT door rather than through `grad_lag`: the
        // gradient inside `caller_kkt` was folded at the pre-sweep prices, so
        // it is the one part of this measurement that cannot be reused at the
        // exported ones. `caller_ev` carries grad, Je and Ji at `x`, none of
        // which depends on a multiplier, so the re-fold is exact and costs no
        // model call.
        if (caller_kkt.finite) {
            caller_scale_declared.d = declared_diagnostics_of(
                measured, seam, x, detail::engine_rows(out).lambda_e,
                detail::engine_rows(out).lambda_i, out.z, opts_.common.feasibility_tol);
            caller_scale_declared.ce = caller_ev.ce;
            caller_scale_declared.ci = caller_ev.ci;
            caller_scale_declared.measured = true;
            // An exit that cleared its multipliers has no dual measurement, scaled or not.
            caller_scale_declared.duals_measured = !(stash.measured && !stash.duals_measured);
            caller_scale_declared.lambda_i_at = detail::engine_rows(out).lambda_i;
            caller_scale_declared.z_at = out.z;
        } else {
            report_measured_parts(out, seam, caller_ev.ce, caller_ev.ci,
                                  opts_.common.feasibility_tol);
        }
        missing_at_return_ = MissingValues{!caller_kkt.finite, !std::isfinite(caller_ev.f),
                                           !measured.gradient_measured};
        if (!measured.failure.empty()) {
            settle_verdict(out, measured.verdict_measured, measured.failure);
        }
        seam.install_scaling(sc);
    } else {
        out.z = (sc.active && !multipliers_are_caller_scale) ? Vec(kkt.z / sc.obj) : kkt.z;
        // A NON-FINITE measurement is not re-measured: nothing was measured at
        // that point in either space, and the NaN row `record_terminal_kkt`
        // writes says exactly that. An unscaled solve takes this arm always,
        // and takes it having done no extra work at all.
        record_terminal_kkt(out, kkt);
        // THE BOUND PRICES BELONG TO THE RETURNED ROW PRICES: where the sweep set one to 0 they
        // are formed again, from the grad L the stash formed there. Not where the prices are
        // restoration's own, adopted as they stand.
        const auto &rows = detail::engine_rows(out);
        if (prices_cut && !sc.active && !multipliers_are_caller_scale && stash.swept_measured &&
            stash.lambda_i_swept_at.size() == rows.lambda_i.size() &&
            (stash.lambda_i_swept_at.array() == rows.lambda_i.array()).all() &&
            stash.z_at.size() == out.z.size() && (stash.z_at.array() == out.z.array()).all()) {
            out.z = stash.z_reformed;
            bound_prices_reformed = true;
        }
    }
    // The point/multipliers make_warm_start's caller reports are exactly
    // the ones being finished here -- see SqpWarmState's own note on why a
    // failed solve's point is still safe to carry.
    warm.x = x;
    // THE EXPORTED VECTORS, not the parameters. `out.lambda_e` is the parameter
    // mapped back to the caller's units and `out.lambda_i` is that AND
    // the sign sweep; on an unscaled solve both are the parameters unchanged,
    // which is why this reads identically at the shipped default.
    //
    // THE SWEPT VECTOR for the inequality block specifically: the warm start is
    // the half of this export that reaches the crossover currency
    // (`WarmStart::iq_lmults_`) and, through it, an interior-point
    // inequality seed. Reading the `lambda_i` PARAMETER here would leave exactly
    // the leak the sign sweep exists to close -- and, on a scaled solve, would additionally hand a
    // consumer engine-scale prices labelled as caller-scale ones.
    warm.lambda_e = detail::engine_rows(out).lambda_e;
    warm.lambda_i = detail::engine_rows(out).lambda_i;
    warm.z = detail::warm_start_prices(out.z);
    if (sc.active) {
        // THE EXPORTED CURRENCY IS CALLER-SCALE, values and hints only; the
        // scaled-space algorithmic state goes to its sentinels. See
        // drop_scaled_space_state, which the non-finite-iterate exit shares.
        drop_scaled_space_state(warm);
    }
    out.sqp_warm_start = detail::SqpWarmAccess::wrap(std::move(warm));

    // ===================================================================
    // THE SHARED BASE. Everything above filled this engine's own
    // fields; these are the ones a caller reads without knowing which engine
    // produced them.
    //
    // NO EVALUATION IS TAKEN HERE. The four diagnostics and the two constraint
    // blocks come from a stash taken where the returned point's evaluation was
    // live -- or, on a scaled solve, from the caller-scale re-measurement this
    // function was already taking. An exit that could not measure its point
    // leaves the defaults: NaN and empty, never zeros.
    // ===================================================================
    const DeclaredDiagnosticsStash &declared =
        caller_scale_declared.measured ? caller_scale_declared : stash;
    // NEVER THE STASH on a scaled solve: it is in the engine's units.
    if (declared.measured && (!sc.active || caller_scale_declared.measured)) {
        // THE PRIMAL HALF, unconditionally: `feasibility`
        // and the two blocks read ce, ci, x and the declared box, not one
        // price between them, so nothing that happens to a multiplier after
        // the stash was taken can make them describe a different point.
        detail::engine_rows(out).feasibility_e = declared.d.feasibility_e;
        detail::engine_rows(out).feasibility_i = declared.d.feasibility_i;
        out.feasibility =
            detail::combine_feasibility(declared.d.feasibility_e, declared.d.feasibility_i);
        detail::engine_rows(out).ce = declared.ce;
        detail::engine_rows(out).ci = declared.ci;
        // THE DUAL HALF ONLY WHEN IT DESCRIBES THE PRICES THIS CALL RETURNS.
        // Two things move a price between a stash and this
        // line -- the scaling layer's engine->caller map and the sign sweep -- and a
        // third clears the multipliers outright (the failed-restoration-
        // evaluation arm, which marks its stash `duals_measured == false`).
        // Where the prices moved and no measurement at the moved ones exists,
        // `stationarity` and `complementarity` are UNMEASURED at the returned duals
        // and say so; they are never reported at prices the caller is not being
        // handed. The sign sweep's move is measured in the stash (below). On the scaled arm the
        // re-measurement above was taken at the exported prices outright, so
        // this holds there by construction rather than by comparison.
        //
        // This is what retires an earlier caveat in sqp_solver_types.h. The old
        // ENGINE measurements (`sqp_stationarity` and friends) keep their own
        // pre-sweep disclosure, which is theirs to make; the shared contract
        // does not inherit it.
        const bool duals_are_the_returned_ones =
            declared.duals_measured &&
            declared.lambda_i_at.size() == detail::engine_rows(out).lambda_i.size() &&
            declared.z_at.size() == out.z.size() &&
            (declared.lambda_i_at.array() == detail::engine_rows(out).lambda_i.array()).all() &&
            (declared.z_at.array() == out.z.array()).all();
        // OR AT THE SWEPT PRICES the stash measured for exactly this case: the
        // sign sweep is the one thing that moves a price on the unscaled arm, and the stash
        // already holds the dual half at the vector it exports.
        const bool duals_are_the_swept_ones =
            !duals_are_the_returned_ones && declared.swept_measured &&
            declared.z_at.size() == out.z.size() &&
            declared.lambda_i_swept_at.size() == detail::engine_rows(out).lambda_i.size() &&
            (declared.lambda_i_swept_at.array() == detail::engine_rows(out).lambda_i.array())
                .all() &&
            (declared.z_at.array() == out.z.array()).all();
        if (bound_prices_reformed) {
            out.stationarity = declared.stationarity_reformed;
            out.complementarity = declared.complementarity_reformed;
        } else if (duals_are_the_returned_ones) {
            out.stationarity = declared.d.stationarity;
            out.complementarity = declared.d.complementarity;
        } else if (duals_are_the_swept_ones) {
            out.stationarity = declared.stationarity_swept;
            out.complementarity = declared.complementarity_swept;
        }
    }
    // A SUCCESS STATUS HOLDS AT THE MULTIPLIERS THAT ARE RETURNED. The cut moves grad L by
    // Ji^T (cut - lambda_i): each price was inside the dual-sign tolerance, their sum over a shared
    // column need not be. The cut can break two conjuncts, stationarity and a bound's price times
    // its distance (both read grad L); it lowers the rows' |lambda_j| max(0, -cI_j) and leaves no
    // wrong sign.
    // The engine's multipliers with the same cut (the row and objective factors are positive).
    const Vec cut_lambda_i = prices_cut ? Vec(lambda_i.cwiseMax(0.0)) : lambda_i;
    const bool caller_units = sc.active || column_units_ != nullptr;
    // THE ACCEPTABLE LABEL (SqpOptions::termination). A failure exit whose RETURNED point
    // passes the acceptable tier is reported kAcceptable, stop reason kNone, the exit it came
    // from named in the detail -- the IPM's shape (resolve_ipm_phase_status: a stall at an
    // acceptable iterate is kAcceptable). A label only: read here, after every field above is
    // final, it moves no iterate; on a scaled solve its caller-unit half (below) takes one
    // evaluation, counted in evals_full. Stationarity and complementarity are the
    // convergence test's own (engine) measure, and on an unscaled solve stationarity again at the
    // returned x, multipliers and z (a failed restoration can hand back the feasibility problem's
    // z with no price cut); the two feasibility halves are the declared,
    // caller-unit ones just written (NaN when unmeasured, which fails the test). Top level only:
    // a restoration sub-solve's status is read by the parent's switch. The best iterate is
    // dropped as attach_best_iterate drops it for any kAcceptable, unless it is the returned point
    // (returned_best_iterate implies best_iterate).
    // THE GUARD'S STALL EXIT is labelled on the caller-unit stationarity it stopped on
    // (caller_guard_acceptable_): the engine's passed the scaled test there and says nothing.
    // THE CALLER'S UNITS ON A SCALED SOLVE (v0.2.2): the engine's stationarity and
    // complementarity are the caller's times the objective factor (and, for stationarity, the
    // column factor), so a scaled solve's labelled point must also pass both tolerances in the
    // caller's units -- stationarity by the guard the convergence test applies at
    // optimality_tol on a scaled solve, here at acceptable_stationarity_tol.
    const SqpTerminationOptions tier = detail::effective_acceptable_tolerances(opts_);
    if (!is_restoration_sub_driver_ && !missing_at_return_.any() &&
        detail::sqp_exit_is_labelable(out.status, last_stop_reason_) &&
        (last_stop_reason_ != StopReason::kCallerStationarityStalled || caller_guard_acceptable_) &&
        detail::sqp_point_acceptable(kkt, detail::engine_rows(out).feasibility_e,
                                     detail::engine_rows(out).feasibility_i, tier) &&
        (caller_units || out.stationarity <= tier.acceptable_stationarity_tol) &&
        acceptable_in_caller_units(seam, out, x, lambda_e, cut_lambda_i,
                                   multipliers_are_caller_scale)) {
        std::string origin = fmt::format("exit {}", to_string(last_stop_reason_));
        if (!stop_detail_.empty()) {
            origin += fmt::format(" ({})", stop_detail_);
        }
        // A copy: the result keeps its own where the best iterate is the returned point.
        if (column_units_ != nullptr) {
            before_label_ =
                ExitBeforeLabel{out.status, last_stop_reason_, stop_detail_, out.best_iterate};
        }
        publish_stop(StopReason::kNone, std::move(origin));
        out.status = SolveStatus::kAcceptable;
        if (!out.returned_best_iterate) {
            out.best_iterate.reset();
        }
    } else if (!is_restoration_sub_driver_ && out.status == SolveStatus::kOptimal && prices_cut &&
               finish_state_ != nullptr) {
        // AND kOptimal, which was decided at the prices before the cut: where the returned ones
        // miss optimality_tol the point is kAcceptable if that tier holds at them, else kStalled.
        // On an unscaled solve that is `stationarity`, already measured at the returned
        // multipliers; on a scaled one the guard that decided kOptimal, read at the cut prices
        // from the evaluation in hand (a converged solve's is at the returned point). Nothing is
        // evaluated, and the point stays the converged one, whatever return_best says.
        const SqpKkt at_cut = measure_kkt(seam, finish_state_->ev, x, lambda_e, cut_lambda_i);
        const auto verdict_at = [&](double tol) {
            return caller_optimal_verdict(*finish_state_, seam, finish_state_->ev, finish_state_->x,
                                          at_cut, lambda_e, cut_lambda_i, tol);
        };
        const auto stationary_within = [&](double tol) {
            return caller_units ? verdict_at(tol).stationarity.accepted : out.stationarity <= tol;
        };
        const auto complementary_within = [&](double tol) {
            return caller_units ? verdict_at(tol).complementarity_accepted
                                : at_cut.complementarity <= tol;
        };
        const bool stationary = stationary_within(opts_.common.optimality_tol);
        if (!stationary || !complementary_within(opts_.common.optimality_tol)) {
            const bool acceptable =
                detail::sqp_point_acceptable(at_cut, detail::engine_rows(out).feasibility_e,
                                             detail::engine_rows(out).feasibility_i, tier) &&
                stationary_within(tier.acceptable_stationarity_tol) &&
                (!caller_units || complementary_within(tier.acceptable_complementarity_tol));
            publish_stop(StopReason::kNone,
                         keeping_the_move_note(
                             fmt::format("the {} exceeds optimality_tol at the returned inequality "
                                         "multipliers, whose negative entries were set to zero",
                                         stationary ? "complementarity" : "stationarity"),
                             stop_detail_));
            out.status = acceptable ? SolveStatus::kAcceptable : SolveStatus::kStalled;
            attach_best_iterate(*finish_state_, out.status, out);
        }
    }
    return out;
}

void SqpSolverImpl::settle_verdict(SqpResult &out, bool verdict_measured, const std::string &why) {
    if (out.status == SolveStatus::kAcceptable && before_label_) {
        // THE LABEL IS TAKEN BACK: the exit it was put on said why the iteration ended, and that
        // stays true.
        out.status = before_label_->status;
        publish_stop(before_label_->reason, std::move(before_label_->detail));
        out.best_iterate = std::move(before_label_->best_iterate);
        before_label_.reset();
    } else if (!verdict_measured &&
               (out.status == SolveStatus::kOptimal || out.status == SolveStatus::kAcceptable ||
                rests_on_rows(out.status))) {
        out.status = SolveStatus::kNumericalError;
        publish_stop(StopReason::kNonFiniteIterate, keeping_the_move_note(why, stop_detail_));
        out.infeasibility_certified = false;
        out.infeasibility_second_order = SecondOrderCheckState::kNotRun;
        if (!out.best_iterate) {
            out.best_iterate = std::move(withheld_best_);
        }
        withheld_best_.reset();
        unmeasured_reason_.clear(); // the stop detail says it
        return;
    }
    unmeasured_reason_ = why;
}

bool SqpSolverImpl::acceptable_in_caller_units(AssemblyEvalSeam &seam, SqpResult &out, const Vec &x,
                                               const Vec &lambda_e, const Vec &lambda_i,
                                               bool multipliers_are_caller_scale) {
    const detail::ProblemScaling &sc = seam.scaling();
    // An unscaled solve's engine units are the caller's: sqp_point_acceptable has read them.
    if (!sc.active && column_units_ == nullptr) {
        return true;
    }
    // The restoration exit that adopts the feasibility problem's own prices hands back caller-
    // scale multipliers of another problem: no engine-unit measurement of this one exists to map,
    // so the label fails closed there.
    if (multipliers_are_caller_scale || x.size() != seam.n() || lambda_e.size() != seam.me() ||
        lambda_i.size() != seam.mi() || !x.allFinite()) {
        return false;
    }
    // An EvaluationError here is a failed trial evaluation (trial_full: counted in
    // evaluation_errors, the read charged to evals_full either way): the label fails closed and
    // the exit keeps its failure status.
    const NlpEval ev =
        trial_full(seam, x, lambda_e, lambda_i, out.evaluation_errors, "at the returned point");
    ++out.counters.evals_full;
    if (column_units_ != nullptr && !model_values_finite(ev)) {
        // THIS WAS THE COLUMN LAYER'S MEASUREMENT of the point, then: it asks for nothing again.
        missing_at_return_ =
            MissingValues{!rows_finite(ev), !std::isfinite(ev.f), !ev.grad.allFinite()};
        // map_column_scaled_answer reads the mark and sets a missing `f` to NaN.
        unmeasured_reason_ = fmt::format("the final measurement of the returned point failed: {}",
                                         out.evaluation_errors.last_message);
    }
    if (!ev.all_finite) {
        return false;
    }
    const SqpKkt k = measure_kkt(seam, ev, x, lambda_e, lambda_i);
    if (!k.finite) {
        return false;
    }
    const double objf = sc.active ? sc.obj : 1.0;
    Vec ones;
    const Vec &d = column_factors_or_ones(column_units_, seam.n(), ones);
    const SqpTerminationOptions t = detail::effective_acceptable_tolerances(opts_);
    // The complementarity |lambda_j| max(0, -cI_j) is the caller's times the objective factor
    // (the row factors cancel; no column factor enters a row's value), and so is a bound's price
    // times its distance, over the engine's active set (`k`) and the caller's (the guard).
    const detail::CallerStationarityVerdict guard = detail::caller_stationarity_guard(
        k, ev, lambda_e, lambda_i, x, seam.lower(), seam.upper(), opts_.common.feasibility_tol,
        kkt_bound_tol_, objf, d, t.acceptable_stationarity_tol);
    return guard.accepted && std::max(k.complementarity, guard.bound_product) / objf <=
                                 t.acceptable_complementarity_tol;
}

// --- THE STOP REASON AND THE INTERRUPTED SOLVE ----------------------

bool SqpSolverImpl::at_start_point(const SolveState &st) const { return st.at_start; }

std::string SqpSolverImpl::describe_nonfinite_point(const SolveState &st, Index iter) const {
    const std::string where =
        at_start_point(st) ? std::string(" at the start point") : fmt::format(" at major {}", iter);
    if (!st.derivative_failure.empty()) {
        return st.derivative_failure + where;
    }
    if (!st.ev.all_finite || !jacobian_values_finite(st.ev)) {
        return std::string("non-finite ") + nonfinite_value_name(st.ev) + where;
    }
    if (st.qp_built && !subproblem_data_finite(st.qp)) {
        return std::string("non-finite ") + nonfinite_subproblem_name(st.qp) + where;
    }
    if (st.qp_built && !subproblem_box_legal(st.qp)) {
        return std::string("a variable bound shifted by the iterate overflows") + where;
    }
    return std::string("non-finite Lagrangian gradient") + where;
}

bool SqpSolverImpl::hessian_free_certificate(SolveState &st, const MajorState &mj,
                                             AssemblyEvalSeam &seam, Vec &lambda_e, Vec &lambda_i,
                                             SqpKkt &kkt) {
    // THE SCOPE: the main driver (the restoration sub-driver's convergence is the phase's own),
    // a measured iterate, and a subproblem whose only non-finite block is H.
    if (is_restoration_sub_driver_ || !mj.kkt.finite || !st.ev.all_finite ||
        !jacobian_values_finite(st.ev) || !st.qp_built || stored_values_finite(st.qp.H) ||
        !st.qp.g.allFinite() || !st.qp.be.allFinite() || !st.qp.bi.allFinite() ||
        !stored_values_finite(st.qp.Ae) || !stored_values_finite(st.qp.Ai)) {
        return false;
    }
    // THE FEASIBILITY HALF does not depend on the prices: the major's own gates decide it.
    const detail::FeasibilityGates gates = mj.feasibility_gates();
    if (!gates.within(opts_.common.feasibility_tol)) {
        return false;
    }
    // THE WORK CEILING polls before the estimate factorizes, as for the multiplier polish.
    if (opts_.common.max_factorizations &&
        st.out.counters.factorizations >= *opts_.common.max_factorizations) {
        return false;
    }
    ++st.out.counters.diagnostics.hessian_free_kkt_tests;
    const double objf = st.solve_scaling.active ? st.solve_scaling.obj : 1.0;
    Vec ones;
    const Vec &d = column_factors_or_ones(column_units_, st.n, ones);
    Index factorizations = 0;
    const auto measure = [&](const Vec &le, const Vec &li) {
        return measure_kkt(seam, st.ev, st.x, le, li);
    };
    auto cand = detail::hessian_free_multipliers(
        st.ev, st.x, seam.lower(), seam.upper(), opts_.common.feasibility_tol, kkt_bound_tol_, objf,
        d, opts_.common.feasibility_tol, opts_.common.threads, opts_.linear.dense_policy, measure,
        &factorizations);
    st.out.counters.factorizations += factorizations;
    if (!cand) {
        return false;
    }
    SqpKkt k = measure(cand->first, cand->second);
    // THE CONVERGENCE TEST ITSELF at the candidate (convergence_conjuncts, the one function every
    // reader of the four conjuncts calls), with the major's own feasibility gates (already within
    // feas_tol above; the candidate moves no primal quantity). Its dual-sign conjunct reads 0 by
    // construction (hessian_free_multipliers returns only sign-feasible prices). On a scaled
    // solve, the optimal tier's caller-unit half as well (caller_optimal_verdict).
    if (!k.finite || !convergence_conjuncts(k, gates)) {
        return false;
    }
    if (caller_units_differ(st) &&
        !caller_optimal_verdict(st, seam, st.ev, st.x, k, cand->first, cand->second,
                                opts_.common.optimality_tol)
             .accepted()) {
        return false;
    }
    ++st.out.counters.diagnostics.hessian_free_certifications;
    lambda_e = std::move(cand->first);
    lambda_i = std::move(cand->second);
    kkt = std::move(k);
    return true;
}

bool SqpSolverImpl::convergence_conjuncts(const SqpKkt &k,
                                          const detail::FeasibilityGates &gates) const {
    return detail::stationarity_within(k, opts_.common.optimality_tol) &&
           gates.engine_within(opts_.common.feasibility_tol) &&
           k.complementarity <= opts_.common.optimality_tol &&
           detail::dual_sign_within(k, opts_.common.optimality_tol);
}

// The original rows at a restoration sub-driver's iterate: the wrapper's without their slacks
// (RestorationModel::original_violation_l1's identities).
void SqpSolverImpl::restoration_wrapper_original_rows(const SolveState &st, Vec &ce,
                                                      Vec &ci) const {
    const RestorationModel &phase = *restoration_wrapper_;
    const Index me = st.ev.ce.size();
    const Index mi = st.ev.ci.size();
    const Index nx = st.x.size() - 2 * me - mi;
    ce = st.ev.ce -
         phase.slack_scale_e().cwiseProduct(Vec(st.x.segment(nx, me) - st.x.segment(nx + me, me)));
    ci = st.ev.ci + phase.slack_scale_i().cwiseProduct(st.x.segment(nx + 2 * me, mi));
}

bool SqpSolverImpl::phase_may_end_here(SolveState &st, const AssemblyEvalSeam &seam) const {
    const RestorationModel &phase = *restoration_wrapper_;
    const Vec x = phase.original_x(st.x);
    const Index nx = x.size();
    Vec ce, ci;
    restoration_wrapper_original_rows(st, ce, ci);
    if (!(largest_miss(ce, ci) > opts_.common.feasibility_tol)) {
        return true; // restored
    }
    // The wrapper's Jacobians have the slack columns behind the variables'.
    if (detail::relative_end_test(SpMatRM(st.ev.Je.leftCols(nx)), SpMatRM(st.ev.Ji.leftCols(nx)),
                                  ce, ci, x, seam.lower().head(nx), seam.upper().head(nx),
                                  st.lambda_e, st.lambda_i, opts_.common.feasibility_tol,
                                  phase_column_units_)
            .passes()) {
        return true;
    }
    const double h = phase.original_violation_l1(st.x, st.ev.ce, st.ev.ci);
    if (h < (1.0 - 1e-6) * st.end_refusal_h) {
        st.end_refusal_h = h;
        st.end_refusals = 0;
    }
    return ++st.end_refusals > detail::kRelativeEndTestRefusals;
}

detail::TestReading SqpSolverImpl::read_test(const SolveState &st, const AssemblyEvalSeam &seam,
                                             const NlpEval &ev, const Vec &x, const SqpKkt &k,
                                             const Vec &lambda_e, const Vec &lambda_i) const {
    detail::FeasibilityGates gates{k.feasibility, 0.0, false};
    if (caller_units_differ(st)) {
        gates.caller = caller_scale_row_measures(seam.lower(), seam.upper(), ev, x,
                                                 st.solve_scaling, column_units_)
                           .feasibility;
        gates.caller_guard = true;
    }
    // Every conjunct but the bounds' products first, then those.
    SqpKkt rows_only = k;
    rows_only.complementarity = k.row_complementarity;
    if (!k.finite || !convergence_conjuncts(rows_only, gates)) {
        return detail::TestReading::kFails;
    }
    bool bounds_pass = k.bound_complementarity <= opts_.common.optimality_tol;
    if (gates.caller_guard) {
        if (!gates.caller_within(opts_.common.feasibility_tol)) {
            return detail::TestReading::kFails;
        }
        const detail::CallerOptimalVerdict verdict = caller_optimal_verdict(
            st, seam, ev, x, k, lambda_e, lambda_i, opts_.common.optimality_tol);
        const double objf = st.solve_scaling.active ? st.solve_scaling.obj : 1.0;
        if (!verdict.stationarity.accepted ||
            !(k.row_complementarity / objf <= opts_.common.optimality_tol)) {
            return detail::TestReading::kFails;
        }
        bounds_pass = bounds_pass && verdict.complementarity_accepted;
    }
    return bounds_pass ? detail::TestReading::kPasses : detail::TestReading::kBoundProductsOnly;
}

detail::TestReading SqpSolverImpl::test_answer(const SolveState &st, const AssemblyEvalSeam &seam,
                                               const QpSolution &qs) const {
    // The prices a commit of this answer would carry: lambda_e lifted as the commit lifts it (a
    // refused lift is the zero-scatter one, which the commit carries too), lambda_i as given.
    Vec lambda_e;
    (void)detail::inner_lift(detail::InnerPlace::kLiftConvergence, st.eqb.failures, st.eqb.basis,
                             qs.lambda_e, lambda_e);
    if (lambda_e.size() != seam.me() || qs.lambda_i.size() != seam.mi()) {
        return detail::TestReading::kFails;
    }
    // Measured as the next major would measure it: the same x and evaluation (a zero-step commit
    // re-evaluates x itself), these prices.
    return read_test(st, seam, st.ev, st.x, measure_kkt(seam, st.ev, st.x, lambda_e, qs.lambda_i),
                     lambda_e, qs.lambda_i);
}

bool SqpSolverImpl::projected_step_passes(SolveState &st, AssemblyEvalSeam &seam,
                                          const QpSolution &qs) {
    Vec p = qs.x;
    Vec x_new;
    (void)detail::project_step_onto_box(st.x, seam.lower(), seam.upper(), p, x_new);
    if (!(p.lpNorm<Eigen::Infinity>() > 0.0)) {
        return false;
    }
    Vec lambda_e;
    (void)detail::inner_lift(detail::InnerPlace::kLiftConvergence, st.eqb.failures, st.eqb.basis,
                             qs.lambda_e, lambda_e);
    if (lambda_e.size() != seam.me() || qs.lambda_i.size() != seam.mi()) {
        return false;
    }
    const NlpEval ev = trial_full(seam, x_new, lambda_e, qs.lambda_i, st.out.evaluation_errors,
                                  "at the end of a step onto a bound");
    ++st.out.counters.evals_full;
    return ev.all_finite &&
           read_test(st, seam, ev, x_new, measure_kkt(seam, ev, x_new, lambda_e, qs.lambda_i),
                     lambda_e, qs.lambda_i) == detail::TestReading::kPasses;
}

bool SqpSolverImpl::try_move_onto_bounds(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam) {
    if (!mj.kkt.finite || read_test(st, seam, st.ev, st.x, mj.kkt, st.lambda_e, st.lambda_i) !=
                              detail::TestReading::kBoundProductsOnly) {
        return false;
    }
    // AT MOST ONE ATTEMPT PER POINT AND MULTIPLIERS: a dropped move is not tried again.
    const auto same = [](const Vec &a, const Vec &b) {
        return a.size() == b.size() && (a.array() == b.array()).all();
    };
    if (st.bound_move_x.size() > 0 && same(st.bound_move_x, st.x) &&
        same(st.bound_move_lambda_e, st.lambda_e) && same(st.bound_move_lambda_i, st.lambda_i)) {
        return false;
    }
    st.bound_move_x = st.x;
    st.bound_move_lambda_e = st.lambda_e;
    st.bound_move_lambda_i = st.lambda_i;

    // The variables whose own product exceeds the tolerance, over the solve's active set and, on
    // a scaled solve, over the caller's, in the caller's units too.
    const bool differ = caller_units_differ(st);
    const double objf = st.solve_scaling.active ? st.solve_scaling.obj : 1.0;
    const double tol = opts_.common.optimality_tol;
    Vec caller_products;
    if (differ) {
        caller_products =
            caller_optimal_verdict(st, seam, st.ev, st.x, mj.kkt, st.lambda_e, st.lambda_i, tol)
                .stationarity.bound_products;
    }
    Vec x_moved = st.x;
    for (Index j = 0; j < st.x.size(); ++j) {
        const double own = mj.kkt.bound_products(j);
        const bool in_caller_units =
            caller_products.size() == st.x.size() && std::max(own, caller_products(j)) / objf > tol;
        if (own > tol || in_caller_units) {
            x_moved(j) = mj.kkt.grad_lag(j) > 0.0 ? seam.lower()(j) : seam.upper()(j);
        }
    }
    NlpEval ev = trial_full(seam, x_moved, st.lambda_e, st.lambda_i, st.out.evaluation_errors,
                            "at the point moved onto its bounds");
    ++st.out.counters.evals_full;
    if (!ev.all_finite) {
        return false;
    }
    SqpKkt kkt = measure_kkt(seam, ev, x_moved, st.lambda_e, st.lambda_i);
    // A POINT THAT PASSES CAN STILL BE WORSE: a move within the feasibility tolerance at a large
    // row multiplier can raise both f and the violation. Such a point is dropped.
    const auto violation = [&](const NlpEval &e, const Vec &x, const SqpKkt &k) {
        return differ ? caller_scale_row_measures(seam.lower(), seam.upper(), e, x,
                                                  st.solve_scaling, column_units_)
                            .feasibility
                      : k.feasibility;
    };
    if (read_test(st, seam, ev, x_moved, kkt, st.lambda_e, st.lambda_i) !=
            detail::TestReading::kPasses ||
        (ev.f > st.ev.f && violation(ev, x_moved, kkt) > violation(st.ev, st.x, mj.kkt))) {
        return false;
    }
    st.x = std::move(x_moved);
    st.ev = std::move(ev);
    st.derivative_failure.clear();
    st.rollback.valid = false; // the iterate moved by other means than a commit
    st.subproblem_is_stale = true;
    st.moved_onto_bounds = true;
    // Not the caller's start point any more.
    st.at_start = false;
    mj.kkt = std::move(kkt);
    return true;
}

std::optional<std::pair<Vec, Vec>> SqpSolverImpl::estimate_prices(SolveState &st, const SqpKkt &kkt,
                                                                  const AssemblyEvalSeam &seam) {
    const double objf = st.solve_scaling.active ? st.solve_scaling.obj : 1.0;
    Vec ones;
    const Vec &d = column_factors_or_ones(column_units_, st.n, ones);
    Index factorizations = 0;
    std::optional<std::pair<Vec, Vec>> prices = detail::polish_stationarity_multipliers(
        kkt, st.ev, st.lambda_e, st.lambda_i, st.x, seam.lower(), seam.upper(),
        opts_.common.feasibility_tol, kkt_bound_tol_, objf, d, opts_.common.threads,
        opts_.linear.dense_policy, &factorizations);
    st.out.counters.factorizations += factorizations;
    return prices;
}

// Where only the stationarity fails, estimates the multipliers once per x by least squares: those
// of the equality rows and of the inequality rows that have one. They replace the solve's only if
// the whole test passes at them.
bool SqpSolverImpl::fit_standing_prices(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam) {
    const double tol = opts_.common.optimality_tol;
    const double feas_tol = opts_.common.feasibility_tol;
    detail::FeasibilityGates gates{mj.kkt.feasibility, 0.0, false};
    if (caller_units_differ(st)) {
        gates.caller = caller_scale_row_measures(seam.lower(), seam.upper(), st.ev, st.x,
                                                 st.solve_scaling, column_units_)
                           .feasibility;
        gates.caller_guard = true;
    }
    if (!mj.kkt.finite || detail::stationarity_within(mj.kkt, tol) || !gates.within(feas_tol) ||
        !(mj.kkt.complementarity <= tol) || !detail::dual_sign_within(mj.kkt, tol) ||
        (opts_.common.max_factorizations &&
         st.out.counters.factorizations >= *opts_.common.max_factorizations)) {
        return false;
    }
    for (const Vec &x : st.prices_fitted_at) {
        if (detail::same_bits(x, st.x)) {
            return false;
        }
    }
    st.prices_fitted_at.push_back(st.x);
    ExperimentalCounters &xc = st.out.counters.diagnostics.experimental;
    ++counter_on_use(xc, detail::kExpSlotSqpStandingPriceFits);

    std::optional<std::pair<Vec, Vec>> prices = estimate_prices(st, mj.kkt, seam);
    if (!prices) {
        return false;
    }
    SqpKkt kkt = measure_kkt(seam, st.ev, st.x, prices->first, prices->second);
    if (read_test(st, seam, st.ev, st.x, kkt, prices->first, prices->second) !=
        detail::TestReading::kPasses) {
        return false;
    }
    st.lambda_e = std::move(prices->first);
    st.lambda_i = std::move(prices->second);
    st.prices_without_second_order = false;
    st.subproblem_is_stale = true;
    mj.kkt = std::move(kkt);
    ++counter_on_use(xc, detail::kExpSlotSqpStandingPriceFitAdoptions);
    return true;
}

std::string SqpSolverImpl::describe_failing_test(const SolveState &st, const MajorState &mj,
                                                 const AssemblyEvalSeam &seam) const {
    Vec ones;
    return detail::describe_failing_test({.kkt = mj.kkt,
                                          .ev = st.ev,
                                          .x = st.x,
                                          .lambda_e = st.lambda_e,
                                          .lambda_i = st.lambda_i,
                                          .lower = seam.lower(),
                                          .upper = seam.upper(),
                                          .d = column_factors_or_ones(column_units_, st.n, ones),
                                          .bound_tol = kkt_bound_tol_,
                                          .scaling = st.solve_scaling,
                                          .hessian = st.qn ? nullptr : &st.qp.H,
                                          .optimality_tol = opts_.common.optimality_tol,
                                          .feasibility_tol = opts_.common.feasibility_tol});
}

bool SqpSolverImpl::caller_units_differ(const SolveState &st) const {
    return st.solve_scaling.active || column_units_ != nullptr;
}

detail::CallerOptimalVerdict
SqpSolverImpl::caller_optimal_verdict(const SolveState &st, const AssemblyEvalSeam &seam,
                                      const NlpEval &ev, const Vec &x, const SqpKkt &k,
                                      const Vec &lambda_e, const Vec &lambda_i, double tol) const {
    const double objf = st.solve_scaling.active ? st.solve_scaling.obj : 1.0;
    // Unit column factors when only the row/objective layer ran: the guard then reads grad L over
    // the objective factor.
    Vec ones;
    const Vec &d = column_factors_or_ones(column_units_, x.size(), ones);
    detail::CallerOptimalVerdict v;
    v.stationarity = detail::caller_stationarity_guard(k, ev, lambda_e, lambda_i, x, seam.lower(),
                                                       seam.upper(), opts_.common.feasibility_tol,
                                                       kkt_bound_tol_, objf, d, tol);
    // The bounds' products over the engine's active set (in `k`) and over the caller's (the
    // guard's). Where the guard could not read the point it has already refused it.
    v.complementarity = k.finite ? std::max(k.complementarity, v.stationarity.bound_product) / objf
                                 : std::numeric_limits<double>::quiet_NaN();
    v.complementarity_accepted = v.complementarity <= tol;
    return v;
}

QpProblem SqpSolverImpl::build_exact_subproblem(SolveState &st, AssemblyEvalSeam &seam,
                                                bool at_an_end) {
    try {
        return seam.build_subproblem(st.ev, st.x, st.lambda_e, st.lambda_i, 1.0);
    } catch (const EvaluationError &e) {
        // THE START POINT OF A CALLER'S SOLVE propagates it (core/errors.h); a
        // restoration sub-solve's start is the caller's own iterate, not a start. Nor does it leave
        // the solve AT AN END: x has passed the test, and the Hessian is for one more question.
        if (!at_an_end && !is_restoration_sub_driver_ && at_start_point(st)) {
            throw;
        }
        st.derivative_failure =
            std::string("EvaluationError in the Lagrangian Hessian: ") + e.what();
        return seam.build_subproblem_without_hessian(st.ev, st.x, 1.0, st.n,
                                                     std::numeric_limits<double>::quiet_NaN());
    }
}

void SqpSolverImpl::record_interrupted_solve(SolveState &st,
                                             const AssemblyEvalSeam &seam) noexcept {
    if (interrupted_ready_) {
        return; // keep_interrupted_answer has it, whole
    }
    try {
        const double nan = std::numeric_limits<double>::quiet_NaN();
        SqpResult out = std::move(st.out);
        out.status = SolveStatus::kInterrupted;
        out.returned_best_iterate = false;
        out.returned_pre_restoration_point = false;
        out.infeasibility_certified = false;
        out.infeasibility_second_order = SecondOrderCheckState::kNotRun;
        out.iterations = out.counters.major_iters;
        out.x = st.x.size() == seam.n() ? st.x : Vec();
        auto &rows = detail::engine_rows(out);
        rows.lambda_e = st.lambda_e.size() == seam.me() ? st.lambda_e : Vec();
        rows.lambda_i = st.lambda_i.size() == seam.mi() ? st.lambda_i : Vec();
        // UNMEASURED: the exception may have arrived mid-evaluation, so no
        // evaluation at this point is trusted.
        rows.ce.resize(0);
        rows.ci.resize(0);
        rows.feasibility_e = nan;
        rows.feasibility_i = nan;
        out.z.resize(0);
        // EXCEPT `z` (as the interior-point engine hands its bound duals back):
        // the bound part of grad L at the returned x and multipliers, read off the
        // iterate's own evaluation when that evaluation is the iterate's, complete
        // and finite. A model call is never made here.
        const Index n = seam.n();
        const NlpEval &ev = st.ev;
        if (!st.ev_lags_x && out.x.size() == n && rows.lambda_e.size() == seam.me() &&
            rows.lambda_i.size() == seam.mi() && ev.all_finite && ev.grad.size() == n &&
            ev.Je.rows() == seam.me() && ev.Je.cols() == n && ev.Ji.rows() == seam.mi() &&
            ev.Ji.cols() == n) {
            try {
                const SqpKkt k = measure_kkt(seam, ev, st.x, st.lambda_e, st.lambda_i);
                if (k.finite) {
                    out.z = k.z;
                }
            } catch (...) {
                out.z.resize(0); // the partial result stands without it
            }
        }
        out.f = nan;
        out.stationarity = nan;
        out.feasibility = nan;
        out.complementarity = nan;
        // INTO THE CALLER'S UNITS AND VARIABLES, as `finish` and the column
        // layer map an ordinary exit -- without its re-measurement.
        const detail::ProblemScaling &sc = st.solve_scaling;
        if (sc.active) {
            if (rows.lambda_e.size() == sc.eq_rows.size() && rows.lambda_e.size() > 0) {
                rows.lambda_e = (rows.lambda_e.array() * sc.eq_rows.array() / sc.obj).matrix();
            }
            if (rows.lambda_i.size() == sc.ineq_rows.size() && rows.lambda_i.size() > 0) {
                rows.lambda_i = (rows.lambda_i.array() * sc.ineq_rows.array() / sc.obj).matrix();
            }
        }
        if (sc.active && out.z.size() > 0) {
            out.z /= sc.obj;
        }
        if (column_units_ != nullptr && out.x.size() == column_units_->size()) {
            out.x.array() *= column_units_->array();
            if (out.z.size() == column_units_->size()) {
                out.z.array() /= column_units_->array();
            }
        }
        interrupted_result_ = std::move(out);
        interrupted_ready_ = true;
        last_stop_reason_ = StopReason::kException;
    } catch (...) {
        interrupted_ready_ = false;
    }
}

void SqpSolverImpl::keep_interrupted_answer(SqpResult out) noexcept {
    try {
        out.status = SolveStatus::kInterrupted;
        out.returned_best_iterate = false;
        out.returned_pre_restoration_point = false;
        out.infeasibility_certified = false;
        out.infeasibility_second_order = SecondOrderCheckState::kNotRun;
        out.best_iterate.reset();
        out.iterations = out.counters.major_iters;
        // UNMEASURED, as in record_interrupted_solve.
        auto &rows = detail::engine_rows(out);
        rows.ce.resize(0);
        rows.ci.resize(0);
        clear_diagnostics(out);
        out.f = std::numeric_limits<double>::quiet_NaN();
        // Still in the scaled variables, so not handed over.
        out.sqp_warm_start = detail::SqpWarmAccess::cold();
        interrupted_result_ = std::move(out);
        interrupted_ready_ = true;
        last_stop_reason_ = StopReason::kException;
    } catch (...) {
        interrupted_ready_ = false;
    }
}

SqpResult SqpSolverImpl::take_interrupted_result() {
    if (!interrupted_ready_) {
        return SqpResult{};
    }
    interrupted_ready_ = false;
    return std::move(interrupted_result_);
}

StepVerdict SqpSolverImpl::judge_trial(SolveState &st, AssemblyEvalSeam &seam, StepContext &ctx,
                                       Vec &x, NlpEval &ev) {
    if (!phase_judged_by_violation_) {
        return st.strategy->judge(ctx);
    }
    // A trial whose values are not finite has no slacks: it is rejected.
    ctx.f_new = std::numeric_limits<double>::quiet_NaN();
    if (!ev.all_finite) {
        return st.strategy->judge(ctx);
    }
    Vec x_closed = x;
    restoration_wrapper_->reset_slacks(x_closed, ev.ce, ev.ci);
    // Measured by the model, never patched by arithmetic.
    NlpEval ev_closed = trial_values(seam, x_closed, st.out.evaluation_errors);
    ++st.out.counters.diagnostics.evals_values;
    if (ev_closed.all_finite) {
        ctx.f_new = ev_closed.f;
    }
    const StepVerdict verdict = st.strategy->judge(ctx);
    if (verdict == StepVerdict::kAcceptObjectiveStep) {
        x = std::move(x_closed);
        ev = std::move(ev_closed);
    }
    return verdict;
}

// THE SLACK RESET (sqp.restoration_slack_reset; 2026-12 restoration speed).
// The phase's QP moves the slacks along their linearization, so at a trial where a curved row
// has moved away from its linearization the wrapper's own rows are violated by that error and
// its objective is the QP's slack sum rather than the parent's violation. Resetting the slacks
// to their closed form for the trial's x makes the wrapper's rows hold and its objective the
// parent's l1 violation there, so the phase judges the step by the actual violation reduction
// against the prediction (as an l1 trust-region method does), not by the linearization error
// against its own funnel's width. ONE MORE VALUES EVALUATION per measured trial: the second
// measurement is the model's own, so the judged values are never an arithmetic patch.
void SqpSolverImpl::reset_restoration_trial(AssemblyEvalSeam &seam, Vec &x, NlpEval &ev,
                                            EvaluationErrors &log) const {
    if (!is_restoration_sub_driver_ || restoration_wrapper_ == nullptr ||
        !experimental_.restoration_slack_reset || !ev.all_finite) {
        return;
    }
    restoration_wrapper_->reset_slacks(x, ev.ce, ev.ci);
    ev = trial_values(seam, x, log);
}

} // namespace hven
