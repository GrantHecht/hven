// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// A double of a second sparse solver, for tests of what hven asks the solver it holds. It answers
// otherwise than the build's solver, whichever that is: -3 is a refusal of the matrix's numbers
// (Pardiso and Accelerate: a failure of the solver), and what a failed factorization reads is the
// opposite of the build's rule. It factorizes nothing: every factorize() returns the code the
// session was built with.

#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>

#include <hven/detail/linear/factor_session.h>

namespace hven::test {

inline constexpr int kDoubleSolverFailed = -4;
inline constexpr int kDoubleNumbersRefused = -3;

inline const linear::detail::FactorBackend &double_backend() noexcept;

class DoubleSession final : public linear::detail::FactorSession {
  public:
    // A session analyzed for a matrix of `dimension` rows.
    DoubleSession(Index dimension, int code) : dimension_(dimension), code_(code) {}

    const linear::detail::FactorBackend &backend() const noexcept override {
        return double_backend();
    }
    void analyze(const SpMatRM &A) override { dimension_ = static_cast<Index>(A.rows()); }
    int factorize(const SpMatRM &) override { return code_; }
    linear::SolveInfo solve(const double *, double *, Index) const override {
        throw std::logic_error("the double solves nothing");
    }
    linear::SolveInfo solve_partial(linear::SymmetricFactor::SolvePhase, const double *,
                                    double *) const override {
        throw std::logic_error("the double solves nothing");
    }
    linear::InertiaEvidence inertia() const override { return {}; }
    linear::FactorEvidence factor_evidence() const override { return {}; }
    linear::SymmetricFactor::Options options() const override { return {}; }
    std::shared_ptr<linear::detail::FactorSession> fresh(std::uint64_t) const override {
        return std::make_shared<DoubleSession>(0, code_);
    }
    bool has_numerics() const noexcept override { return false; }
    std::uint64_t epoch() const noexcept override { return 0; }
    std::uint64_t session_id() const noexcept override { return 1; }
    Index dimension() const noexcept override { return dimension_; }

  private:
    Index dimension_;
    int code_;
};

inline linear::detail::FailureClass double_failure_class(int code) noexcept {
    return code == kDoubleNumbersRefused ? linear::detail::FailureClass::kNumericalRefusal
                                         : linear::detail::FailureClass::kBackendError;
}

// What its start-up saw.
inline int double_start_ups = 0;
inline int double_start_up_threads = 0;
inline std::once_flag double_start_up_once;

inline void double_start_up(int default_threads) {
    ++double_start_ups;
    double_start_up_threads = default_threads;
    std::this_thread::sleep_for(std::chrono::milliseconds(5)); // a time the caller can see
}

inline const linear::detail::FactorBackend &double_backend() noexcept {
    static const linear::detail::FactorBackend kDouble{
        /*validate=*/nullptr,
        /*make_session=*/nullptr,
        /*may_support_partial_solve=*/false,
        &double_failure_class,
        !linear::detail::platform_backend().failed_factorization_reads_zero,
        &double_start_up,
        double_start_up_once};
    return kDouble;
}

} // namespace hven::test
