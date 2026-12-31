// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// qp-cert-contract: the fold of the terminal certificate counters into
// `SqpCounters::diagnostics.terminal_certificate`.
//
// `QpCounters::diagnostics.terminal_certificate` carries one QP solve's readings;
// `SqpCounters::diagnostics.terminal_certificate` is their sum over every reading an SQP solve's
// subproblems took: the walk's (primary, retry, SOC, elastic rungs, restoration) and
// QpEngine::refine_on_face's at its SQP call sites. Before this fold the refine_on_face readings
// reached no SQP-visible counter: an adopted refinement's counters were overwritten by the tier's,
// a refused one's were dropped. The table HVEN_TERMINAL_CERTIFICATE_COUNTERS_FIELDS names each
// field in both structs, so a field added to one without the other fails to compile at the fold;
// these tests pin the arithmetic and that the refine_on_face readings now arrive.

#include <gtest/gtest.h>

#include <hven/core/ledger.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/sqp/sqp_solver_types.h>

#include "model/support/hs_problems.h"
#include "support/sqp_walk.h"

using hven::test_support::with_sqp_walk;

namespace hven {
namespace {

TEST(TerminalCertCounterFold, EveryFieldSumsFromQpCounters) {
    QpCounters one;
    Index next = 1;
#define HVEN_TC_STAMP(f, absent, doc) one.diagnostics.terminal_certificate.f = next++;
    HVEN_TERMINAL_CERTIFICATE_COUNTERS_FIELDS(HVEN_TC_STAMP)
#undef HVEN_TC_STAMP
    TerminalCertificateCounters total;
    detail::accumulate_terminal_certificate_counters(total, one);
    detail::accumulate_terminal_certificate_counters(total, one);
    QpCounters qp_scale;
    detail::fold_terminal_certificate_counters(qp_scale, one);
    detail::fold_terminal_certificate_counters(qp_scale, one);
    Index expect = 1;
#define HVEN_TC_CHECK(f, absent, doc)                                                              \
    EXPECT_EQ(total.f, 2 * expect) << #f;                                                          \
    EXPECT_EQ(qp_scale.diagnostics.terminal_certificate.f, 2 * expect) << #f;                      \
    ++expect;
    HVEN_TERMINAL_CERTIFICATE_COUNTERS_FIELDS(HVEN_TC_CHECK)
#undef HVEN_TC_CHECK
    EXPECT_EQ(static_cast<std::size_t>(expect - 1), kTerminalCertificateCountersFieldCount);
    // The QP-scale fold touches the nested terminal_certificate group only.
    EXPECT_EQ(qp_scale.factorizations, 0);
    EXPECT_EQ(qp_scale.minor_iters, 0);
}

TEST(TerminalCertCounterFold, NestedFoldSumsEveryField) {
    TerminalCertificateCounters a;
    TerminalCertificateCounters b;
    Index next = 1;
#define HVEN_TC_STAMP(f, absent, doc)                                                              \
    a.f = next;                                                                                    \
    b.f = 10 * next;                                                                               \
    ++next;
    HVEN_TERMINAL_CERTIFICATE_COUNTERS_FIELDS(HVEN_TC_STAMP)
#undef HVEN_TC_STAMP
    detail::accumulate_terminal_certificate_counters(a, b);
    Index k = 1;
#define HVEN_TC_CHECK(f, absent, doc)                                                              \
    EXPECT_EQ(a.f, 11 * k) << #f;                                                                  \
    ++k;
    HVEN_TERMINAL_CERTIFICATE_COUNTERS_FIELDS(HVEN_TC_CHECK)
#undef HVEN_TC_CHECK
}

// THE refine_on_face READINGS ARRIVE. Under kSsn every certifying SSN exit is refined on its face
// (tier 3), and refine_on_face reads the certificate on every face it solves; those readings are
// in no walk solve's QpCounters, so the primary engine's ledger (walk solves only) cannot see
// them. The folded total is at least the ledger's sum field by field, and on the battery it
// exceeds it in `reads`: the refinements' readings. Every ADOPTED refinement was
// read, so the reads also cover `ssn_refinements`.
TEST(TerminalCertCounterFold, RefineOnFaceReadingsReachTheSqpTotal) {
    Index rof_reads = 0;
    for (int number : hven::test_support::hs_numbers()) {
        const auto p = hven::test_support::make_hs(number);
        SqpOptions o;
        o.common.max_iterations = 200;
        o.qp_mode = QpMode::kSsn;
        SqpSolver solver(with_sqp_walk(o));
        Ledger ledger;
        solver.attach_ledger(&ledger, "tc");
        const SqpResult r =
            solver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
        TerminalCertificateCounters led;
        for (const SolveRecord &rec : ledger.records()) {
            detail::accumulate_terminal_certificate_counters(led, rec.counters);
        }
#define HVEN_TC_CMP(f, absent, doc)                                                                \
    EXPECT_GE(r.counters.diagnostics.terminal_certificate.f, led.f) << "HS" << number << " " #f;
        HVEN_TERMINAL_CERTIFICATE_COUNTERS_FIELDS(HVEN_TC_CMP)
#undef HVEN_TC_CMP
        EXPECT_GE(r.counters.diagnostics.terminal_certificate.reads - led.reads,
                  r.counters.diagnostics.ssn.ssn_refinements)
            << "HS" << number;
        rof_reads += r.counters.diagnostics.terminal_certificate.reads - led.reads;
    }
    EXPECT_GT(rof_reads, 0) << "no refine_on_face reading reached SqpCounters on the battery";
}

} // namespace
} // namespace hven
