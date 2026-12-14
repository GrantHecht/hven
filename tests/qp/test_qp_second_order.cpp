// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The QP second-order report (S0): reporting only.
//
// QpSecondOrderPins -- facts that hold BEFORE and AFTER the report exists (S0 spec r6, T12):
// the legacy decision inputs keep their defaults, an unread certificate is refused, and no
// inertia query is added. A change to any of these is a behaviour change, not a report.

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include <gtest/gtest.h>

#include <hven/detail/qp/terminal_certificate_types.h>
#include <hven/detail/sqp/qp_inexact_acceptance.h>
#include <hven/qp/qp_types.h>

#ifndef HVEN_SRC_ROOT
#error "HVEN_SRC_ROOT must be defined (tests/qp/CMakeLists.txt)"
#endif

namespace {

using hven::detail::QpInexactVerdict;
using hven::detail::TerminalCertificate;

// The source text of one TU with every `//` comment removed, so a call named in a comment is not
// counted as a call.
std::string code_of(const std::string &rel) {
    const std::filesystem::path p = std::filesystem::path(HVEN_SRC_ROOT) / rel;
    std::ifstream in(p);
    EXPECT_TRUE(in.good()) << p;
    std::string out, line;
    while (std::getline(in, line)) {
        const std::size_t c = line.find("//");
        out += (c == std::string::npos ? line : line.substr(0, c)) + '\n';
    }
    return out;
}

std::size_t occurrences(const std::string &text, const std::string &token) {
    std::size_t n = 0;
    for (std::size_t at = text.find(token); at != std::string::npos;
         at = text.find(token, at + token.size())) {
        ++n;
    }
    return n;
}

TEST(QpSecondOrderPins, TheDefaultTerminalCertificateIsUnchanged) {
    const TerminalCertificate c;
    EXPECT_TRUE(c.inertia_trusted);
    EXPECT_FALSE(c.nonconvex);
    EXPECT_FALSE(c.read);
}

TEST(QpSecondOrderPins, AnUnreadCertificateIsRefusedAsAReading) {
    const hven::detail::QpInexactBounds b =
        hven::detail::qp_inexact_bounds(hven::QpOptions{}, 1e-6, 1e-6);
    EXPECT_EQ(hven::detail::qp_inexact_verdict(TerminalCertificate{}, b),
              QpInexactVerdict::kRefusedReading);
}

// No inertia query is added by the report (each is a real, fallible backend query on Apple
// Accelerate). The counts are of the call token in code, comments excluded; `evidence_for_read(`
// counts its definition and its one call.
TEST(QpSecondOrderPins, TheInertiaQueryCallSitesAreUnchanged) {
    EXPECT_EQ(occurrences(code_of("qp/walk/walk_engine.cpp"), "kkt_inertia("), 7U);
    EXPECT_EQ(occurrences(code_of("qp/ssn/ssn_engine.cpp"), "kkt_inertia("), 2U);
    EXPECT_EQ(occurrences(code_of("qp/ipqp/ipqp_engine.cpp"), "kkt_inertia("), 0U);
    EXPECT_EQ(occurrences(code_of("qp/ipqp/ipqp_engine.cpp"), "evidence_for_read("), 2U);
}

} // namespace
