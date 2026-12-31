// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// kkt_factorization.cpp -- IMPLEMENTS hven/detail/kkt/kkt_factorization.h (`KktFactorization`,
// the IPM/IPQP assembly buffer plus factor). Not kkt_factor.cpp, which implements `KktFactor`.

#include <stdexcept>

#include <fmt/format.h>

#include <hven/detail/kkt/kkt_factorization.h>
#include <hven/detail/linear/non_finite_values.h>

#ifdef USE_ACCELERATE_SPARSE
// For the backend's own status enumerators. The two backends' error codes
// overlap numerically and mean entirely different things -- precisely the
// confusion a raw comparison would introduce -- so the categorization below is
// written in terms of the names, never raw values.
#include <Accelerate/Accelerate.h>

#endif

namespace hven::detail {

// The status categories. The ladder's warnings depend on them, so each branch reproduces, verbatim,
// the categorization the engine has always recorded for that backend's outcome codes;
// numeric_refusal.h tells a refused matrix from a failed backend by them.
#ifdef USE_ACCELERATE_SPARSE
Eigen::ComputationInfo computation_info_of(int backend_code) {
    // The dense arm's exactly singular report (kReport) is a numeric outcome,
    // never a symbolic failure, on either backend.
    if (backend_code == hven::linear::kDenseSingular) {
        return Eigen::NumericalIssue;
    }
    // So is the refusal of a matrix with a NaN or an infinite entry.
    if (backend_code == hven::linear::detail::kNonFiniteValues) {
        return Eigen::NumericalIssue;
    }
    switch (static_cast<SparseStatus_t>(backend_code)) {
    case SparseStatusOK:
        return Eigen::Success;
    case SparseFactorizationFailed:
    case SparseMatrixIsSingular:
        // A numeric refusal -- normal while the ladder probes perturbations;
        // recorded, not printed.
        return Eigen::NumericalIssue;
    case SparseInternalError:
    case SparseParameterError:
    case SparseStatusReleased:
    default:
        return Eigen::InvalidInput;
    }
}
#else
Eigen::ComputationInfo computation_info_of(int backend_code) {
    if (backend_code == 0) {
        return Eigen::Success;
    }
    // The dense arm's exactly singular report (kReport) is a numeric outcome,
    // never a symbolic failure, on either backend.
    if (backend_code == hven::linear::kDenseSingular) {
        return Eigen::NumericalIssue;
    }
    // So is the refusal of a matrix with a NaN or an infinite entry.
    if (backend_code == hven::linear::detail::kNonFiniteValues) {
        return Eigen::NumericalIssue;
    }
    // Pardiso's -4 / -7 (zero or near-zero pivot) is the ordinary outcome of
    // probing a perturbation during inertia correction, so it is recorded
    // without printing; anything else is a hard error.
    return (backend_code == -4 || backend_code == -7) ? Eigen::NumericalIssue : Eigen::InvalidInput;
}
#endif

} // namespace hven::detail

using namespace hven::detail;

namespace hven {

KktFactorization::KktFactorization() : KktFactorization(Options{}) {}

KktFactorization::KktFactorization(const Options &opts) : opts_(opts), factor_(opts) {}

void KktFactorization::reconfigure(const Options &opts) {
    opts_ = opts;
    factor_ = hven::linear::SymmetricFactor(opts);
    clear_evidence();
}

void KktFactorization::set_num_threads(int num_threads) {
    // The factor validates first, so a rejected count leaves both this
    // object's options and the factor itself untouched. `opts_` is then kept
    // in step because release() and reconfigure() rebuild the factor from it.
    factor_.set_threads(num_threads);
    opts_.threads = num_threads;
}

void KktFactorization::release() {
    factor_ = hven::linear::SymmetricFactor(opts_);
    matrix_.resize(0, 0);
    matrix_.data().squeeze();
    clear_evidence();
}

void KktFactorization::compute() {
    try {
        factor_.analyze(matrix_);
    } catch (const std::runtime_error &) {
        // A BACKEND symbolic failure, and the engine's long-standing response
        // to one: record the status and return. The engine above is written
        // against that control flow, so the exception does not escape here;
        // the evidence is projected the way a failed numeric factorization's
        // is, since neither produced a factorization to describe.
        //
        // A caller error is NOT caught: the linear surface throws
        // std::invalid_argument (a logic error, not a runtime one) for a
        // matrix that is not compressed, not upper triangular, or missing a
        // structural diagonal -- a bug in the assembly above, not a numeric
        // outcome to absorb.
        //
        // NOT COVERED BY A FIXTURE, only by fault injection: no matrix this
        // engine can assemble makes either backend's symbolic phase fail.
        //
        // InvalidInput rather than a numeric category because the symbolic
        // phase is where a backend reports reordering and sizing problems.
        // The backend's own code is not available here -- the linear surface
        // reports a symbolic failure as a formatted exception, not a code --
        // and reading it back out of a message is not a thing this layer will
        // do.
        info_ = Eigen::InvalidInput;
        record_failed_factorization(hven::linear::FactorizeOutcome{});
        return;
    }
    // The analysis above captured this exact buffer's pattern hash a
    // statement ago, and nothing between the two touches the buffer, so
    // re-walking it here would compare a value against itself.
    record(factor_.factorize(matrix_, PatternCheck::kAssumeAnalyzed));
}

void KktFactorization::refactorize(PatternCheck check) {
    try {
        record(factor_.factorize(matrix_, check));
    } catch (const hven::linear::detail::OwedAnalysisFailure &) {
        // Recorded as compute() records a failed analysis; the next call performs it
        // again. Every other BackendError leaves, as it does from compute().
        info_ = Eigen::InvalidInput;
        record_failed_factorization(hven::linear::FactorizeOutcome{});
    }
}

void KktFactorization::solve(ConstVecRef rhs, VecRef x) const { factor_.solve(rhs, x); }

void KktFactorization::clear_evidence() {
    n_pos_ = 0;
    n_neg_ = 0;
    perturbed_pivots_ = 0;
    // Back to "nothing has been observed" -- kUnavailable with invalid counts
    // -- rather than to a zeroed evidence block that would read as an observed
    // empty inertia.
    inertia_ = hven::linear::InertiaEvidence{};
    info_ = Eigen::Success;
    factor_mem_ = 0;
    factor_flops_ = 0;
    arm_ = hven::linear::FactorArm::kSparse;
}

void KktFactorization::record(const hven::linear::FactorizeOutcome &outcome) {
    // The unprojected evidence, kept before the projection below runs and on
    // both of its branches: the accessor's contract is "the last outcome's
    // inertia, verbatim", which includes the outcomes the projection collapses.
    inertia_ = outcome.inertia;
    arm_ = outcome.arm;

    info_ = computation_info_of(outcome.backend_code);

    if (outcome.status != hven::linear::FactorizeOutcome::Status::kOk) {
        record_failed_factorization(outcome);
        return;
    }

    n_pos_ = static_cast<int>(outcome.inertia.positive);
    n_neg_ = static_cast<int>(outcome.inertia.negative);
    // An absent perturbed-pivot count reads as the 0 the engine saw on a
    // backend that keeps no such counter.
    perturbed_pivots_ = static_cast<int>(outcome.inertia.perturbed_pivots.value_or(0));

    // A factorization the dense arm took reports its size as n(n+1)/2 entries,
    // computed from the dimension, and no cost estimate.
    if (outcome.arm == hven::linear::FactorArm::kDense) {
        if (!outcome.factor.dense_factor_entries.has_value()) {
            throw std::logic_error(
                "KktFactorization: the dense arm's factorization reported no entry count");
        }
        factor_mem_ = *outcome.factor.dense_factor_entries;
        factor_flops_ = 0;
        return;
    }

    // Factor size. The backends report structurally different quantities --
    // an entry count on one, a byte size on the other -- and the linear layer
    // keeps them in separate fields rather than folding them under a shared
    // name. Each branch requires ITS OWN backend's field: a missing value is a
    // defect in this projection, not a quantity to substitute from elsewhere.
#ifdef USE_ACCELERATE_SPARSE
    if (!outcome.factor.factor_size_bytes.has_value()) {
        throw std::logic_error("KktFactorization: the factorization reported no factor byte size");
    }
    factor_mem_ = *outcome.factor.factor_size_bytes;
    // This backend reports no factorization-cost estimate at all; the
    // engine's own "> 0" print guard suppresses it.
    factor_flops_ = 0;
#else
    if (!outcome.factor.factor_nonzeros.has_value()) {
        throw std::logic_error(
            "KktFactorization: the factorization reported no factor entry count");
    }
    factor_mem_ = *outcome.factor.factor_nonzeros;

    // The cost estimate is reported only where it was requested; requesting it
    // and not getting it is a defect.
    if (opts_.collect_factor_mflops) {
        if (!outcome.factor.factor_mflops.has_value()) {
            throw std::logic_error(
                fmt::format("KktFactorization: the factorization cost estimate was requested but "
                            "not reported (factor size {} was)",
                            factor_mem_));
        }
        factor_flops_ = static_cast<int>(*outcome.factor.factor_mflops);
    } else {
        factor_flops_ = 0;
    }
#endif
}

void KktFactorization::record_failed_factorization(const hven::linear::FactorizeOutcome &outcome) {
    // Also stored here, not only in record(): compute() calls this directly,
    // with a default-constructed outcome, when the BACKEND SYMBOLIC phase
    // fails, and that path never passes through record().
    inertia_ = outcome.inertia;
    arm_ = outcome.arm;

#ifdef USE_ACCELERATE_SPARSE
    // This projection ZEROES the inertia counts and both factor metrics on a
    // failed factorization: the engine reads them as DEFINED values, so the zeros
    // are written here rather than passing through the linear layer's honest
    // invalid counts.
    n_pos_ = 0;
    n_neg_ = 0;
    perturbed_pivots_ = 0;
    factor_mem_ = 0;
    factor_flops_ = 0;
#else
    // The MKL side has no such defined values to preserve: the linear layer's
    // invalid counts pass through, and the ladder reads them as a system to
    // perturb -- the right response to a factorization that did not happen.
    // The factor metrics stay at their last reported values: there is no
    // defined previous behavior to match, and the engine only reads them after
    // a successful entry factorization.
    //
    // Unreachable in practice for a real symmetric indefinite matrix: with
    // static pivot perturbation on, this backend perturbs its way through
    // rather than refusing.
    n_pos_ = static_cast<int>(outcome.inertia.positive);
    n_neg_ = static_cast<int>(outcome.inertia.negative);
    perturbed_pivots_ = static_cast<int>(outcome.inertia.perturbed_pivots.value_or(0));
#endif
}

} // namespace hven
