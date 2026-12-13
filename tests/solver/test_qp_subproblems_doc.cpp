// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// docs/qp-subproblems.md states the SQP engine's acceptance rule for a kInexact QP answer with
// its constants written out (10, 100, 0.1). This test reads the constants from the code and
// fails when the page no longer states each bound with them, so the page cannot drift from the
// code silently.

#include <fstream>
#include <sstream>
#include <string>

#include <fmt/format.h>
#include <gtest/gtest.h>

#include <hven/detail/qp/walk/terminal_certificate.h>
#include <hven/detail/sqp/qp_inexact_acceptance.h>

namespace {

std::string read_page() {
    const std::string path = std::string(HVEN_SOURCE_DIR) + "/docs/qp-subproblems.md";
    std::ifstream in(path);
    EXPECT_TRUE(in.good()) << "cannot read " << path;
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

TEST(QpSubproblemsDoc, ConstantsMatch) {
    const std::string page = read_page();
    const double row = hven::detail::kCertificateRowFactor;
    const double stat = hven::detail::kCertificateStationarityFactor;
    const double compl_ = hven::detail::kCertificateComplementarityFactor;
    const double frac = hven::detail::kInexactAcceptanceFraction;
    const std::string bounds[] = {
        // the sign reading's bound
        fmt::format("at most {:g} × `qp.optimality_tol`", stat),
        fmt::format("row and bound violation ≤ max({:g} × `qp.feasibility_tol`, {:g} × "
                    "`common.feasibility_tol`)",
                    row, frac),
        fmt::format("stationarity ≤ max({:g} × `qp.optimality_tol`, {:g} × "
                    "`common.optimality_tol`)",
                    stat, frac),
        fmt::format("complementarity ≤ max({:g} × `qp.feasibility_tol`, {:g} × "
                    "`common.optimality_tol`)",
                    compl_, frac),
    };
    for (const std::string &b : bounds) {
        EXPECT_NE(page.find(b), std::string::npos)
            << "docs/qp-subproblems.md does not state: " << b;
    }
    // The defaults line: each residual bound at qp tolerances 1e-9 and SQP tolerances 1e-6.
    const hven::QpOptions qp;
    const hven::detail::QpInexactBounds d = hven::detail::qp_inexact_bounds(qp, 1e-6, 1e-6);
    EXPECT_DOUBLE_EQ(d.row, 1e-7);
    EXPECT_DOUBLE_EQ(d.stationarity, 1e-7);
    EXPECT_DOUBLE_EQ(d.complementarity, 1e-7);
    EXPECT_NE(page.find("the residual bounds are 1e-7 for rows"), std::string::npos);
}

} // namespace
