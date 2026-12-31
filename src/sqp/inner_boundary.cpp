// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The SQP driver's inner boundary; see inner_boundary.h.

#include <exception>
#include <limits>
#include <new>

#include <fmt/format.h>

#include <hven/core/errors.h>
#include <hven/detail/qp/qp_dump_writer.h>
#include <hven/detail/sqp/inner_boundary.h>
#include <hven/detail/sqp/qp_inexact_acceptance.h>

#include "../kkt/numeric_refusal.h"

namespace hven::detail {

const char *inner_place_name(InnerPlace place) noexcept {
    switch (place) {
    case InnerPlace::kWalk:
        return "the QP subproblem";
    case InnerPlace::kCapRetry:
        return "the QP subproblem's retry";
    case InnerPlace::kFallbackWithoutLadder:
    case InnerPlace::kFallbackAfterLadder:
        return "the QP subproblem after its interior-point solve";
    case InnerPlace::kElasticWalk:
    case InnerPlace::kElasticInterior:
        return "the relaxed QP subproblem";
    case InnerPlace::kCorrection:
        return "the second-order correction";
    case InnerPlace::kSemismooth:
        return "the QP subproblem's semismooth solve";
    case InnerPlace::kSemismoothWarmGrade:
        return "the QP subproblem's semismooth solve after its interior-point solve";
    case InnerPlace::kDeferredCertificate:
        return "the certificate of a semismooth solve";
    case InnerPlace::kFaceForCertificate:
    case InnerPlace::kFaceSemismooth:
    case InnerPlace::kFaceWarmGrade:
    case InnerPlace::kFaceInterior:
        return "the refinement of a QP answer";
    case InnerPlace::kInterior:
        return "the QP subproblem's interior-point solve";
    case InnerPlace::kBasis:
    case InnerPlace::kBasisWarmProbe:
        return "the check of the equality rows for redundancy";
    case InnerPlace::kKernel:
        return "the QP subproblem's active-set kernel solve";
    case InnerPlace::kElasticKernel:
        return "the relaxed QP subproblem's active-set kernel solve";
    case InnerPlace::kCorrectionKernel:
        return "the second-order correction's active-set kernel solve";
    case InnerPlace::kProjection:
    case InnerPlace::kProjectionMovedPoint:
    case InnerPlace::kProjectionWarmProbe:
    case InnerPlace::kProjectionCorrection:
        return "the removal of redundant equality rows from a QP subproblem";
    case InnerPlace::kLiftStep:
    case InnerPlace::kLiftCorrectionStep:
    case InnerPlace::kLiftRejectedPair:
    case InnerPlace::kLiftConvergence:
    case InnerPlace::kLiftProxCenter:
        return "the multipliers of redundant equality rows";
    case InnerPlace::kQuasiNewton:
    case InnerPlace::kQuasiNewtonElastic:
    case InnerPlace::kQuasiNewtonCorrection:
    case InnerPlace::kQuasiNewtonCapRetry:
        return "the quasi-Newton form of a QP subproblem";
    }
    return "an inner solve";
}

void InnerFailures::note(InnerPlace place, const std::string &text) {
    if (count == 0) {
        first = fmt::format("{}: {}", inner_place_name(place), text);
    }
    ++count;
}

void InnerFailures::fold(const InnerFailures &later) {
    if (count == 0) {
        first = later.first;
    }
    count += later.count;
    for (std::size_t p = 0; p < walks.size(); ++p) {
        walks_in_restoration[p] += later.walks[p] + later.walks_in_restoration[p];
    }
}

std::string InnerFailures::clause() const {
    if (count == 0) {
        return {};
    }
    return count == 1
               ? fmt::format("1 inner solve ended in an exception ({})", first)
               : fmt::format("{} inner solves ended in an exception (the first: {})", count, first);
}

std::string converted_text(bool thrown_by_sink) {
    if (thrown_by_sink) {
        throw; // the caller's own
    }
    try {
        throw;
    } catch (const NumericRefusal &e) { // first: it is a BackendError too
        return e.what();
    } catch (const BackendError &) {
        throw;
    } catch (const std::bad_alloc &) {
        throw;
    } catch (const QpDumpError &) {
        throw;
    } catch (const std::exception &e) {
        return e.what();
    }
    // Anything else is not caught here and passes: nothing in the library throws it.
}

namespace {

void drop_lifts(QnLiftBridge *qn) {
    if (qn != nullptr) {
        qn->invalidate();
    }
}

} // namespace

QpSolution failed_walk_answer(const QpEngine &engine, QnLiftBridge *qn, const QpProblem &qp) {
    engine.discard_state();
    drop_lifts(qn);
    QpSolution answer;
    refuse_broken_qp_answer(answer, qp.n(), qp.me(), qp.mi());
    answer.x = Vec::Zero(qp.n());
    answer.x_stands_in = true;
    return answer;
}

SsnResult failed_ssn_answer(SsnEngine &engine, QnLiftBridge *qn, std::string text) {
    engine.discard_state();
    drop_lifts(qn);
    SsnResult answer;
    SsnEngine::write_failed_answer(&answer, std::move(text));
    return answer;
}

IpqpResult failed_ipqp_answer(IpqpEngine &engine, QnLiftBridge *qn) {
    engine.discard_state();
    drop_lifts(qn);
    IpqpResult answer;
    answer.status = QpStatus::kNumericalError;
    answer.escape_reason = IpqpEscape::kNumerical;
    ++answer.counters.ipqp_escapes;
    ++answer.counters.ipqp_escape_numerical;
    // The stream's escape lines and the escape count agree. This line reaches the sink from here,
    // outside inner_call: what the sink throws passes.
    engine.trace_refused_exit(answer);
    return answer;
}

void inner_deferred_certificate(InnerFailures *failures, SsnEngine &engine, SsnResult &res) {
    if (std::optional<std::string> text =
            inner_call(InnerPlace::kDeferredCertificate, failures, nullptr,
                       [&] { (void)engine.finish_deferred_certification(&res); })) {
        engine.discard_state();
        SsnEngine::write_failed_answer(&res, std::move(*text));
        res.certification_deferred = false;
    }
}

void inner_basis(InnerPlace place, InnerFailures *failures, EqualityBasis &basis, const SpMatRM &Je,
                 const Vec &lower, const Vec &upper) {
    if (inner_call(place, failures, nullptr, [&] { basis.compute(Je, lower, upper); })) {
        basis.refuse(Je, EqualityBasisRefusal::kCertificate);
    }
}

bool inner_reduce(InnerPlace place, InnerFailures *failures, const EqualityBasis &basis,
                  QpProblem &qp, double *forward_bound) {
    bool ok = false;
    if (inner_call(place, failures, nullptr, [&] { ok = basis.reduce(qp, forward_bound); })) {
        ok = false;
        if (forward_bound != nullptr) {
            *forward_bound = std::numeric_limits<double>::infinity();
        }
    }
    return ok;
}

bool inner_reduce_rhs(InnerPlace place, InnerFailures *failures, const EqualityBasis &basis,
                      const Vec &be, const SpMatRM &Ae, const Vec &lower, Vec &out) {
    bool ok = false;
    if (inner_call(place, failures, nullptr, [&] { ok = basis.reduce_rhs(be, Ae, lower, out); })) {
        ok = false;
    }
    return ok;
}

bool inner_lift(InnerPlace place, InnerFailures *failures, const EqualityBasis &basis,
                const Vec &lambda_B, Vec &out, double *forward_bound) {
    bool ok = false;
    if (!inner_call(place, failures, nullptr,
                    [&] { ok = basis.lift(lambda_B, out, forward_bound); })) {
        return ok;
    }
    out = Vec::Zero(basis.me());
    const std::vector<Index> &rows = basis.retained();
    for (std::size_t k = 0; k < rows.size() && static_cast<Index>(k) < lambda_B.size(); ++k) {
        out(rows[k]) = lambda_B(static_cast<Index>(k));
    }
    if (forward_bound != nullptr) {
        *forward_bound = std::numeric_limits<double>::infinity();
    }
    return false;
}

const QpProblem *inner_lift_of(InnerPlace place, InnerFailures *failures, QnLiftBridge &qn,
                               const QpProblem &qp) {
    const QpProblem *lifted = nullptr;
    if (inner_call(place, failures, nullptr, [&] { lifted = &qn.lift_of(qp); })) {
        qn.invalidate();
        return nullptr;
    }
    return lifted;
}

} // namespace hven::detail
