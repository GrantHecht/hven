// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// inner_boundary.h -- THE SQP DRIVER'S INNER BOUNDARY.
//
// The driver calls a QP engine, or the factorization behind the equality basis, at the eighteen
// places InnerPlace names. No model evaluation and no iteration callback runs inside such a call.
// The one piece of the caller's code that can is the trace sink, and of the engines only the
// interior-point one writes to it. Any other exception out of such a call is a failure of the
// inner solve, and the driver answers it as one: the call yields the answer a numerical failure
// of that engine leaves, the engine's own state is discarded, and the driver's existing route for
// a failed answer decides what happens next. The exception's text goes into the result's message.
//
// WHAT PASSES UNTOUCHED, as the same object, is decided in ONE place, converted_text(): a
// BackendError, a std::bad_alloc, a dump file that could not be written, whatever the caller's
// trace sink threw, and anything not derived from std::exception.
//
// There is no such boundary around the solve, nor around any call that can run a model
// evaluation, a callback or the strategy factory: what the caller's code throws reaches the
// caller.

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

/// @brief The driver's calls into the QP engines and the equality basis.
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
};

/// @brief The place's words in a result message.
const char *inner_place_name(InnerPlace place) noexcept;

/// @brief The exceptions one solve converted: how many, and the first one's place and text. No
///        counter counts them; the result's message is where they are reported.
struct InnerFailures {
    Index count = 0;
    std::string first;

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

/// @brief Runs @p call, one of the eighteen.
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
///        failure of that engine writes, at the subproblem's sizes and without an iterate. The
///        work the call did before the exception is not in that answer's counters.
QpSolution failed_walk_answer(const QpEngine &engine, QnLiftBridge *qn, const QpProblem &qp);
SsnResult failed_ssn_answer(SsnEngine &engine, QnLiftBridge *qn, std::string text);
IpqpResult failed_ipqp_answer(IpqpEngine &engine, QnLiftBridge *qn);

#if defined(HVEN_HAS_QP_KERNEL)
/// @brief A solve of the active-set kernel; @p call returns the answer. A converted one is a
///        refusal, counted with those that have no field of their own, and the walk solves the
///        subproblem as after every other refusal.
template <class Call>
KernelQpAnswer inner_kernel(InnerFailures *failures, KernelQpAdapter &kernel, Call &&call) {
    KernelQpAnswer answer;
    if (inner_call(InnerPlace::kKernel, failures, nullptr, [&] { answer = call(); })) {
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

} // namespace hven::detail
