// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// inner_boundary.h -- THE SQP DRIVER'S INNER BOUNDARY.
//
// The driver calls a QP engine, the split of the equality rows (the equality basis) with its
// projections and lifts, or the quasi-Newton lift of a subproblem, at the places InnerPlace names.
// No model evaluation and no iteration callback runs inside such a call.
// The one piece of the caller's code that can is the trace sink, and of the engines only the
// interior-point one writes to it. Any other exception out of such a call is a failure of the
// inner solve, and the driver answers it as one: the call yields the answer a numerical failure
// of that engine leaves, the engine's own state is discarded, and the driver's existing route for
// a failed answer decides what happens next. The exception's text goes into the result's message.
//
// WHAT PASSES UNTOUCHED, as the same object, is decided in ONE place, converted_text(): a
// BackendError, a std::bad_alloc, a dump file that could not be written, whatever the caller's
// trace sink threw, and anything not derived from std::exception. One BackendError does not pass: a
// matrix that a factorization refused for its numbers, which the library throws as a type of its
// own, is a failed inner solve.
//
// There is no such boundary around the solve, nor around any call that can run a model
// evaluation, a callback or the strategy factory: what the caller's code throws reaches the
// caller.

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <utility>

#include <hven/core/types.h>
#include <hven/detail/qp/ipqp/ipqp_engine.h>
#include <hven/detail/qp/qp_problem.h>
#include <hven/detail/qp/ssn/ssn_engine.h>
#include <hven/detail/qp/walk/walk_engine.h>
#include <hven/detail/sqp/equality_basis.h>
#include <hven/detail/sqp/inner_boundary_testing.h>
#include <hven/detail/sqp/kernel_qp_adapter.h>
#include <hven/detail/sqp/quasi_newton/qn_lift_bridge.h>

namespace hven::detail {

/// @brief The driver's calls into the QP engines, the equality basis and the quasi-Newton lift.
enum class InnerPlace : int {
    kWalk,                  ///< The subproblem's walk.
    kCapRetry,              ///< Its retry at twice the minor cap.
    kFallbackWithoutLadder, ///< The interior-point fallback's walk when no evidence fired.
    kFallbackAfterLadder,   ///< The same walk after an unusable elastic ladder.
    kElasticWalk,           ///< An elastic rung on the walk.
    kElasticInterior,       ///< An elastic rung on the interior-point engine.
    kCorrection,            ///< The second-order correction.
    kSemismooth,            ///< The semismooth engine as the subproblem's solver.
    kSemismoothWarmGrade,   ///< The semismooth engine after the interior-point engine.
    kDeferredCertificate,   ///< The semismooth engine's deferred certificate.
    kFaceForCertificate,    ///< The face refinement that may stand in for that certificate.
    kFaceSemismooth,        ///< The face refinement of a semismooth answer.
    kFaceWarmGrade,         ///< The face refinement of a warm-graded answer.
    kFaceInterior,          ///< The face refinement of an interior-point answer.
    kInterior,              ///< The interior-point engine as the subproblem's solver.
    kBasis,                 ///< The split of the equality rows.
    kBasisWarmProbe,        ///< The same split for the warm-start probe.
    kKernel,                ///< The active-set kernel, where it is switched on.
    kElasticKernel,         ///< An elastic rung on the active-set kernel.
    kCorrectionKernel,      ///< The second-order correction on the active-set kernel.
    // The equality basis in use: a refused projection or lift, as for its own failed estimate.
    kProjection,           ///< The subproblem's equality rows projected onto the retained ones.
    kProjectionMovedPoint, ///< The same, rebuilt at a point moved onto its bounds.
    kProjectionWarmProbe,  ///< The same for the warm-start probe.
    kProjectionCorrection, ///< The second-order correction's right-hand side.
    kLiftStep,             ///< The multipliers of an accepted step.
    kLiftCorrectionStep,   ///< The multipliers of an accepted second-order correction.
    kLiftRejectedPair,     ///< The multipliers a rejected trial's quasi-Newton pair is formed with.
    kLiftConvergence,      ///< The multipliers a convergence test of an answer reads.
    kLiftProxCenter,       ///< The multipliers of the semismooth engine's exported centre.
    // The quasi-Newton lift where it is built ahead of the solve that runs on it.
    kQuasiNewton,           ///< The subproblem's screen.
    kQuasiNewtonElastic,    ///< An elastic rung's screen.
    kQuasiNewtonCorrection, ///< The second-order correction's screen.
    kQuasiNewtonCapRetry,   ///< The minor cap that the cap retry doubles.
};
/// @brief The number of places above.
inline constexpr int kInnerPlaces = static_cast<int>(InnerPlace::kQuasiNewtonCapRetry) + 1;
#ifdef HVEN_TESTING
static_assert(testing::InnerThrowSeam::kPlaces == kInnerPlaces);
#endif

/// @brief The place's words in a result message.
const char *inner_place_name(InnerPlace place) noexcept;

/// @brief The exceptions one solve converted: how many, and the first one's place and text. They
///        have no counter of their own; the result's message is where they are reported.
struct InnerFailures {
    Index count = 0;
    std::string first;
    /// The walk's solves by place, whatever they gave, and those of restoration sub-solves. For
    /// reports: no decision reads them.
    std::array<Index, kInnerPlaces> walks{};
    std::array<Index, kInnerPlaces> walks_in_restoration{};

    void note(InnerPlace place, const std::string &text);
    /// Adds a restoration sub-solve's, which came after the ones held here.
    void fold(const InnerFailures &later);
    /// The clause of the result's message; empty when there were none.
    std::string clause() const;
};

/// @brief Called while an exception is being handled: returns its text when it is to be answered
///        as a failed inner solve, and rethrows it otherwise (the list at the top of this file).
/// @param thrown_by_sink Whether the caller's trace sink threw it (IpqpEngine::sink_threw()).
std::string converted_text(bool thrown_by_sink);

/// @brief Runs @p call, the one at @p place.
/// @param failures Where a converted exception is noted; null notes it nowhere.
/// @param traced The engine @p call runs when that engine writes to the trace sink; else null.
/// @return Nothing when @p call returned, the exception's text when it was converted.
template <class Call>
[[nodiscard]] std::optional<std::string> inner_call(InnerPlace place, InnerFailures *failures,
                                                    const IpqpEngine *traced, Call &&call) {
    if (traced != nullptr) {
        traced->forget_sink_exception();
    }
    try {
#ifdef HVEN_TESTING
        testing::InnerThrowSeam::visit(place, /*after=*/false);
#endif
        std::forward<Call>(call)();
#ifdef HVEN_TESTING
        testing::InnerThrowSeam::visit(place, /*after=*/true);
#endif
        return std::nullopt;
    } catch (...) {
        std::string text = converted_text(traced != nullptr && traced->sink_threw());
        if (failures != nullptr) {
            failures->note(place, text);
        }
        return text;
    }
}

/// @brief What a converted call leaves: the engine's state discarded, so its next solve is cold;
///        the quasi-Newton bridge's lifts dropped (@p qn may be null); and the answer a numerical
///        failure of that engine writes, at the subproblem's sizes. The work the call did before
///        the exception is not in that answer's counters. The walk's failed answer always has an
///        iterate, which the driver's retry ladder asks for, so a converted one has the zero step,
///        marked as standing in for the one the walk did not give (QpSolution::x_stands_in).
QpSolution failed_walk_answer(const QpEngine &engine, QnLiftBridge *qn, const QpProblem &qp);
SsnResult failed_ssn_answer(SsnEngine &engine, QnLiftBridge *qn, std::string text);
IpqpResult failed_ipqp_answer(IpqpEngine &engine, QnLiftBridge *qn);

#if defined(HVEN_HAS_QP_KERNEL)
/// @brief A solve of the active-set kernel; @p call returns the answer. A converted one is a
///        refusal, counted with those that have no field of their own, and what follows is what
///        follows every other refusal at that place.
template <class Call>
KernelQpAnswer inner_kernel(InnerPlace place, InnerFailures *failures, KernelQpAdapter &kernel,
                            Call &&call) {
    KernelQpAnswer answer;
    if (inner_call(place, failures, nullptr, [&] { answer = call(); })) {
        kernel.forget();
        answer = {};
        answer.refusal = KernelQpRefusal::kKernelDefect;
        answer.solution.status = QpStatus::kNumericalError;
    }
    return answer;
}
#endif

/// @brief A walk solve; @p call returns the answer.
template <class Call>
QpSolution inner_walk(InnerPlace place, InnerFailures *failures, const QpEngine &engine,
                      QnLiftBridge *qn, const QpProblem &qp, Call &&call) {
    QpSolution answer;
    if (failures != nullptr) {
        ++failures->walks[static_cast<std::size_t>(place)];
    }
    if (inner_call(place, failures, nullptr, [&] { answer = call(); })) {
        answer = failed_walk_answer(engine, qn, qp);
    }
    return answer;
}

/// @brief A face refinement; @p call returns the outcome and writes @p refined.
template <class Call>
QpStatus inner_face(InnerPlace place, InnerFailures *failures, const QpEngine &engine,
                    QnLiftBridge *qn, const QpProblem &qp, QpSolution &refined, Call &&call) {
    QpStatus outcome = QpStatus::kNumericalError;
    if (inner_call(place, failures, nullptr, [&] { outcome = call(); })) {
        refined = failed_walk_answer(engine, qn, qp);
        outcome = refined.status;
    }
    return outcome;
}

/// @brief A semismooth solve; @p call writes @p res.
template <class Call>
void inner_ssn(InnerPlace place, InnerFailures *failures, SsnEngine &engine, QnLiftBridge *qn,
               SsnResult &res, Call &&call) {
    if (std::optional<std::string> text =
            inner_call(place, failures, nullptr, std::forward<Call>(call))) {
        res = failed_ssn_answer(engine, qn, std::move(*text));
    }
}

/// @brief The deferred certificate of @p res is read (SsnEngine::finish_deferred_certification).
///        A read that threw is no evidence, so the certificate is WITHDRAWN, as the engine's own
///        failed factorization withdraws it: the answer is no longer kOptimal.
void inner_deferred_certificate(InnerFailures *failures, SsnEngine &engine, SsnResult &res);

/// @brief An interior-point solve; @p call returns the answer.
template <class Call>
IpqpResult inner_ipqp(InnerPlace place, InnerFailures *failures, IpqpEngine &engine,
                      QnLiftBridge *qn, Call &&call) {
    IpqpResult answer;
    if (inner_call(place, failures, &engine, [&] { answer = call(); })) {
        answer = failed_ipqp_answer(engine, qn);
    }
    return answer;
}

/// @brief The split of @p Je's rows into @p basis. A computation that threw decided nothing: the
///        basis is undecidable and drops no row.
void inner_basis(InnerPlace place, InnerFailures *failures, EqualityBasis &basis, const SpMatRM &Je,
                 const Vec &lower, const Vec &upper);

/// @brief EqualityBasis::reduce, reduce_rhs and lift. A converted call is a refused one: false, the
///        forward bound +inf, and what that member leaves when its own estimate refuses -- @p qp as
///        it was, @p out to be replaced by the caller, the zero-scatter lift in @p out. (reduce()
///        writes @p qp only after its last solve.)
bool inner_reduce(InnerPlace place, InnerFailures *failures, const EqualityBasis &basis,
                  QpProblem &qp, double *forward_bound = nullptr);
bool inner_reduce_rhs(InnerPlace place, InnerFailures *failures, const EqualityBasis &basis,
                      const Vec &be, const SpMatRM &Ae, const Vec &lower, Vec &out);
bool inner_lift(InnerPlace place, InnerFailures *failures, const EqualityBasis &basis,
                const Vec &lambda_B, Vec &out, double *forward_bound = nullptr);

/// @brief The quasi-Newton lift of @p qp, or null when building it threw: the bridge's lifts are
///        then dropped, and there is no lifted problem to solve.
const QpProblem *inner_lift_of(InnerPlace place, InnerFailures *failures, QnLiftBridge &qn,
                               const QpProblem &qp);

} // namespace hven::detail
