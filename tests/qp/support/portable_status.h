// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#ifndef HVEN_TESTS_QP_SUPPORT_PORTABLE_STATUS_H
#define HVEN_TESTS_QP_SUPPORT_PORTABLE_STATUS_H

// The portable status contract for a QP solve on a delicate fixture, asserted OFF the reference
// route (support/route_reference.h; the shape of commit f5a55bc7e's QpRetainedAnalyses fix). The
// exact status stays pinned on the reference build; elsewhere the walk may end on its own honest
// answer, and what is asserted is that the verdict is never of the wrong class and never carries
// a label its certificate does not back.

#include <string>

#include <gtest/gtest.h>

#include <hven/detail/qp/qp_problem.h>
#include <hven/detail/qp/terminal_certificate_types.h>
#include <hven/detail/qp/walk/terminal_certificate.h>

#include "support/route_reference.h"

namespace hven::test_support {

/// @brief The observed status and certificate reason as a record string.
inline std::string qp_status_route_string(const hven::detail::QpSolution &s) {
    return "status=" + std::to_string(static_cast<int>(s.status)) +
           " reason=" + hven::detail::certificate_refusal_name(s.certificate.reason) +
           " minors=" + std::to_string(s.counters.minor_iters);
}

/// @brief Off-reference contract for a FEASIBLE fixture: records the route, never kInfeasible,
///        a kOptimal answer carries a held certificate, a kInexact answer names its refusal,
///        kNumericalError and kIterationLimit are honest exits. Returns true iff kOptimal (so
///        the caller may run its KKT battery / objective band).
inline bool expect_portable_feasible_status(const hven::detail::QpSolution &s,
                                            const std::string &key) {
    record_off_reference_route(key, qp_status_route_string(s));
    EXPECT_NE(static_cast<int>(s.status), static_cast<int>(hven::QpStatus::kInfeasible))
        << qp_status_route_string(s);
    if (s.status == hven::QpStatus::kOptimal) {
        EXPECT_TRUE(s.certificate.holds) << qp_status_route_string(s);
        EXPECT_FALSE(s.inexact_reason.has_value()) << qp_status_route_string(s);
        return true;
    }
    if (s.status == hven::QpStatus::kInexact) {
        EXPECT_FALSE(s.certificate.holds);
        EXPECT_NE(s.certificate.reason, hven::detail::QpCertificateRefusal::kNone);
        // The public reason is the certificate's failed conjunct, one to one (O1).
        EXPECT_TRUE(s.inexact_reason.has_value()) << qp_status_route_string(s);
        EXPECT_EQ(s.inexact_reason, hven::detail::public_inexact_reason(s.certificate.reason))
            << qp_status_route_string(s);
    } else {
        EXPECT_FALSE(s.inexact_reason.has_value()) << qp_status_route_string(s);
        EXPECT_TRUE(s.status == hven::QpStatus::kNumericalError ||
                    s.status == hven::QpStatus::kIterationLimit)
            << qp_status_route_string(s);
    }
    return false;
}

/// @brief Off-reference contract for an INFEASIBLE (or "never certified optimal") fixture:
///        records the route and asserts never kOptimal.
inline void expect_portable_not_optimal_status(const hven::detail::QpSolution &s,
                                               const std::string &key) {
    record_off_reference_route(key, qp_status_route_string(s));
    EXPECT_NE(static_cast<int>(s.status), static_cast<int>(hven::QpStatus::kOptimal))
        << qp_status_route_string(s);
}

} // namespace hven::test_support

#endif // HVEN_TESTS_QP_SUPPORT_PORTABLE_STATUS_H
