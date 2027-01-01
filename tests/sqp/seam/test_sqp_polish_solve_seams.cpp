// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_sqp_polish_solve_seams.cpp -- the SQP multiplier polish
// (detail::polish_stationarity_multipliers) under a linear solve that THROWS
// (hven/detail/linear/fault_injection.h, SolveThrowInjector; docs/testing.md, "A tenth seam"). No
// input this repository can build makes a solve through a healthy factor throw, and the polish's
// contract is that a failure of its factorization OR any of its refinement solves is "no proposal"
// -- the caller's refusal stands -- never an exception out of the solve. The injector raises what a
// failing solve raises on each arm: the caller sees a BackendError.

#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/linear/fault_injection.h>
#include <hven/detail/sqp/sqp_solver_impl.h>

namespace hven {
namespace {

using Injector = hven::linear::detail::testing::SolveThrowInjector;

struct InjectorReset {
    InjectorReset() { Injector::reset(); }
    ~InjectorReset() { Injector::reset(); }
};

SpMatRM dense_to_sparse(Index rows, Index cols, const std::vector<double> &v) {
    SpMatRM S(rows, cols);
    for (Index r = 0; r < rows; ++r) {
        for (Index c = 0; c < cols; ++c) {
            const double a = v[static_cast<std::size_t>(r * cols + c)];
            if (a != 0.0) {
                S.insert(r, c) = a;
            }
        }
    }
    S.makeCompressed();
    return S;
}

// Two rows on two columns whose prices start at zero: the polish has a real least squares to
// solve (a factorization and kStationarityPolishRefinementSteps + 1 solves).
struct Fixture {
    detail::NlpEval ev;
    Vec x = Vec::Zero(2), lo = Vec::Constant(2, -1e20), up = Vec::Constant(2, 1e20);
    Vec lam = Vec::Zero(2);
    detail::SqpKkt kkt;
    Fixture() {
        ev.Je = dense_to_sparse(2, 2, {1.0, 1.0, 1.0, 1.01});
        ev.grad = -(Mat(ev.Je).transpose() * (Vec(2) << 1e3, -1e3).finished());
        ev.ce = Vec::Zero(2);
        ev.ci = Vec(0);
        ev.Ji = SpMatRM(0, 2);
        kkt = detail::evaluate_kkt_over(2, 2, 0, lo, up, ev, x, lam, Vec(0), 1e-9);
    }
    std::optional<std::pair<Vec, Vec>> polish(hven::linear::DensePolicy dense,
                                              Index *factorizations = nullptr) const {
        return detail::polish_stationarity_multipliers({x, lam, Vec(0), ev, kkt}, lo, up, 1e-9,
                                                       Vec(), 1.0, Vec::Ones(2), 1, dense,
                                                       factorizations);
    }
};

constexpr hven::linear::DensePolicy kPolicies[] = {hven::linear::DensePolicy::kNever,
                                                   hven::linear::DensePolicy::kAlways};

TEST(SqpPolishSolveSeam, AHealthyPolishProposesAndChargesOneFactorization) {
    const InjectorReset reset;
    const Fixture f;
    for (const auto dense : kPolicies) {
        Index facts = 0;
        ASSERT_TRUE(f.polish(dense, &facts).has_value());
        EXPECT_EQ(1, facts);
    }
}

TEST(SqpPolishSolveSeam, AThrowingSolveIsNoProposalNotAnEscapedException) {
    const InjectorReset reset;
    const Fixture f;
    // pass = 0: the first solve throws; 1 and 2: a refinement solve throws.
    for (const auto dense : kPolicies) {
        for (int pass = 0; pass <= detail::kStationarityPolishRefinementSteps; ++pass) {
            Injector::reset();
            Injector::active = true;
            Injector::pass = pass;
            Index facts = 0;
            std::optional<std::pair<Vec, Vec>> p;
            EXPECT_NO_THROW(p = f.polish(dense, &facts)) << pass;
            EXPECT_FALSE(p.has_value()) << pass;
            EXPECT_EQ(1, Injector::thrown) << pass;
            EXPECT_EQ(1, facts) << "the factorization was taken and is charged";
        }
    }
}

} // namespace
} // namespace hven
