// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The second-order report (S0 spec r6) on a route no fixture reaches: the semismooth-Newton
// engine's deferred certification whose finishing FACTORIZATION fails (T6e, P15). No real backend
// fails that factorization on a fixture here, so the linear layer's FactorizeFaultInjector
// (hven/detail/linear/fault_injection.h, docs/testing.md) fails it.
//
// FAITHFUL HERE: the injector is faithful only on a session that has never factorized
// successfully. H = diag(1, -1), g = 0 on [-1, 1]^2 passes the residual test at the start, so the
// solve factorizes nothing (asserted: factorizations == 0 before the finish) and the finish's
// factorization is the session's first. NOT a model of a factorization that fails after earlier
// successes (docs/testing.md: inspection-only).

#include <gtest/gtest.h>

#include <hven/core/qp_second_order.h>
#include <hven/detail/linear/fault_injection.h>
#include <hven/detail/qp/qp_problem.h>
#include <hven/detail/qp/second_order_report.h>
#include <hven/detail/qp/ssn/ssn_engine.h>
#include <hven/qp/qp_options.h>
#include <hven/qp/qp_types.h>

namespace {

using hven::QpFormulation;
using hven::QpSecondOrder;
using hven::detail::QpProblem;
using hven::detail::QpSecondOrderReport;

QpProblem saddle_box() {
    QpProblem qp;
    Eigen::MatrixXd H(2, 2);
    H << 1.0, 0.0, 0.0, -1.0;
    qp.H = H.sparseView();
    qp.g = Eigen::Vector2d(0.0, 0.0);
    qp.Ae.resize(0, 2);
    qp.Ai.resize(0, 2);
    qp.be.resize(0);
    qp.bi.resize(0);
    qp.lower = Eigen::Vector2d(-1.0, -1.0);
    qp.upper = Eigen::Vector2d(1.0, 1.0);
    return qp;
}

struct InjectorGuard {
    InjectorGuard() { hven::linear::detail::testing::FactorizeFaultInjector::active = true; }
    ~InjectorGuard() { hven::linear::detail::testing::FactorizeFaultInjector::active = false; }
    InjectorGuard(const InjectorGuard &) = delete;
    InjectorGuard &operator=(const InjectorGuard &) = delete;
};

TEST(QpSecondOrderSeam, AFinishWhoseFactorizationFailsLeavesTheDefaultReportAndTheFormulation) {
    hven::detail::SsnEngine engine(hven::QpOptions{}, 0, hven::linear::DensePolicy::kNever);
    hven::detail::SsnOptions sopts;
    sopts.defer_certification = true;
    hven::detail::SsnResult r;
    engine.solve(saddle_box(), hven::detail::SsnStart{}, sopts, &r);
    ASSERT_TRUE(r.certification_deferred);
    ASSERT_EQ(r.factorizations, 0) << "the injector is faithful only on a never-factorized session";
    // The quasi-Newton bridge marks the formulation before the finish; the finish keeps it.
    r.second_order.diagnostics.formulation = QpFormulation::kQuasiNewtonMixedLift;
    bool finished = true;
    {
        const InjectorGuard inject;
        finished = engine.finish_deferred_certification(&r);
    }
    EXPECT_FALSE(finished);
    EXPECT_EQ(r.status, hven::QpStatus::kNumericalError);
    EXPECT_EQ(r.escape_reason, hven::detail::SsnEscape::kSingular);
    QpSecondOrderReport expected;
    expected.diagnostics.formulation = QpFormulation::kQuasiNewtonMixedLift;
    EXPECT_EQ(r.second_order, expected);
    EXPECT_EQ(r.second_order.value, QpSecondOrder::kUnverified);
    EXPECT_TRUE(hven::detail::second_order_report_well_formed(r.second_order));
}

} // namespace
