// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// QpDumpSeam.*: the version-2 `experimental` line read against the HVEN_TESTING registry's
// QP-layer probe rows (detail/core/experimental_registry.h): `qp.test_probe` (bool, default true,
// absent false), `qp.test_probe_counting` (bool, default false: the QP probe counter's owner) and
// the tombstone `qp.test_probe_removed`. Production has no live QP-layer key yet,
// so these cases need the probe. The `kNoAbsent` rule is reached by handing the reader the
// library's key list with the probe's absent value withdrawn (the reader's key-list parameter).

#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/qp_dump_writer.h>
#include <hven/hven.h>

#include "qp/support/qp_dump.h"

#ifndef HVEN_TESTING
#error "the QP dump seam cases need the HVEN_TESTING registry's probe rows"
#endif

namespace {

using hven::test_support::QpDump;

std::string dump_text(int version, const std::string &result, const std::string &after) {
    return "D4QP " + std::to_string(version) + "\ndims 1 0 0\ninfinite_bound 1e+20\n" +
           "opts 1e-08 1e-08 1e-09 1e-09 0 128 1000000000 1 inf 1 1\n" +
           "overrides inf -1 -1\nwarm 0 seed 0 hot 0 k0_reused 0\n" + result + "\n" + after +
           "H 1 1 1\n0 0 1\ng 1\n1\nAe 0 1 0\nbe 0\nAi 0 1 0\nbi 0\nlower 1\n-1\nupper 1\n1\n"
           "x_final 1\n0\n";
}

const std::string kResult = "result status=0 minors=1 facts=1 hkc=0 maxiter=10";

QpDump parse(const std::string &text,
             const std::vector<hven::detail::QpDumpKey> &keys = hven::detail::qp_dump_keys()) {
    std::istringstream in(text);
    return hven::test_support::parse_qp_dump(in, "<seam>", keys);
}

std::string
refusal(const std::string &text,
        const std::vector<hven::detail::QpDumpKey> &keys = hven::detail::qp_dump_keys()) {
    try {
        (void)parse(text, keys);
    } catch (const std::runtime_error &e) {
        return e.what();
    }
    return "<no refusal>";
}

bool has(const std::string &text, const std::string &part) {
    return text.find(part) != std::string::npos;
}

/// The test-only QP-layer keys among the live ones (the production keys precede them by id).
std::vector<hven::detail::QpDumpKey> probe_keys() {
    std::vector<hven::detail::QpDumpKey> out;
    for (const hven::detail::QpDumpKey &k : hven::detail::qp_dump_keys())
        if (k.name.rfind("qp.test_", 0) == 0)
            out.push_back(k);
    return out;
}

TEST(QpDumpSeam, TheProbeIsALiveQpLayerKeyWithAnAbsentValue) {
    const auto keys = probe_keys();
    ASSERT_EQ(keys.size(), 2U);
    EXPECT_EQ(keys[0].name, "qp.test_probe");
    EXPECT_TRUE(keys[0].has_absent);
    EXPECT_EQ(keys[0].absent, "false");
    EXPECT_TRUE(hven::detail::QpExperimental{}.test_probe); // the default differs from absent
    // The probe counter's owner: default false, absent false.
    EXPECT_EQ(keys[1].name, "qp.test_probe_counting");
    EXPECT_TRUE(keys[1].has_absent);
    EXPECT_EQ(keys[1].absent, "false");
    EXPECT_FALSE(hven::detail::QpExperimental{}.test_probe_counting);
}

TEST(QpDumpSeam, VersionTwoReadsALiveKeyByName) {
    EXPECT_TRUE(
        parse(dump_text(2, kResult, "experimental qp.test_probe=true\n")).experimental.test_probe);
    EXPECT_FALSE(
        parse(dump_text(2, kResult, "experimental qp.test_probe=false\n")).experimental.test_probe);
    EXPECT_TRUE(
        has(refusal(dump_text(2, kResult, "experimental qp.test_probe=yes\n")), "takes a bool"));
    EXPECT_TRUE(
        has(refusal(dump_text(2, kResult, "experimental qp.test_probe=true qp.test_probe=false\n")),
            "appears twice"));
}

TEST(QpDumpSeam, AMissingLiveKeyTakesItsAbsentValueNotItsDefault) {
    EXPECT_FALSE(parse(dump_text(2, kResult, "experimental\n")).experimental.test_probe);
    EXPECT_FALSE(parse(dump_text(1, kResult, "")).experimental.test_probe); // version 1 predates it
    // An external dump is a problem, not a recorded solve: the defaults.
    EXPECT_TRUE(parse(dump_text(2, kResult + " src=external", "")).experimental.test_probe);
}

TEST(QpDumpSeam, ATombstonedOrUnknownOrForeignNameRefuses) {
    const std::string removed =
        refusal(dump_text(2, kResult, "experimental qp.test_probe_removed=true\n"));
    EXPECT_TRUE(has(removed, "'qp.test_probe_removed' was removed in 0.2.1 (removed; the walk "
                             "always does this)"))
        << removed;
    EXPECT_TRUE(has(refusal(dump_text(2, kResult, "experimental qp.never_existed=true\n")),
                    "'qp.never_existed' is not known to hven"));
    // A live key of another layer is not the QP dump's to record.
    EXPECT_TRUE(has(refusal(dump_text(2, kResult, "experimental test.probe=true\n")),
                    "'test.probe' is not a QP-layer key"));
}

TEST(QpDumpSeam, AKeyWithoutAnAbsentValueRefusesADumpThatPredatesIt) {
    std::vector<hven::detail::QpDumpKey> keys = probe_keys();
    ASSERT_EQ(keys.size(), 2U);
    keys[0].has_absent = false; // the key as `kNoAbsent`
    const std::string why = "the dump predates experimental option 'qp.test_probe'";
    EXPECT_TRUE(has(refusal(dump_text(2, kResult, "experimental\n"), keys), why));
    EXPECT_TRUE(has(refusal(dump_text(1, kResult, ""), keys), why));
    EXPECT_TRUE(parse(dump_text(2, kResult, "experimental qp.test_probe=true\n"), keys)
                    .experimental.test_probe);
}

// The library's (version-1) writer, its dump rewritten to version 2 by the format's three changes,
// read back: the same problem, options, seed and point, and the recorded configuration.
TEST(QpDumpSeam, VersionTwoRoundTripsTheWritersDump) {
    namespace fs = std::filesystem;
    const fs::path dir =
        fs::temp_directory_path() / ("hven_qp_dump_seam_" + std::to_string(std::random_device{}()));
    fs::remove_all(dir);
    hven::detail::QpProblem qp;
    qp.H = Eigen::SparseMatrix<double, Eigen::RowMajor>(2, 2);
    qp.H.insert(0, 0) = 2.0;
    qp.H.insert(0, 1) = 0.5;
    qp.H.insert(1, 1) = 1.0;
    qp.g = hven::Vec::Constant(2, -1.0);
    qp.Ae.resize(1, 2);
    qp.Ae.insert(0, 1) = 1.0;
    qp.be = hven::Vec::Constant(1, 0.25);
    qp.Ai.resize(0, 2);
    qp.bi.resize(0);
    qp.lower = hven::Vec::Constant(2, -3.0);
    qp.upper = hven::Vec::Constant(2, 3.0);
    hven::QpOptions opts;
    opts.trust_region_radius = 0.75;
    hven::detail::QpExperimental xo;
    xo.converged_refinement = true; // a version-1 switch: dropped from the version-2 result line
    hven::detail::QpSolveOverrides ov;
    ov.row_accuracy_cap = 1e-7;
    ov.row_accuracy_eq_rows = 1;
    hven::detail::QpSolution seed;
    seed.x = hven::Vec::Constant(2, 0.5);
    seed.bound_state = {hven::BoundState::kFree, hven::BoundState::kAtUpper};
    const hven::QpCounters counters;
    const hven::Vec x = hven::Vec::Constant(2, 0.125);
    hven::detail::QpDumpConfig cfg;
    cfg.dir = dir.string();
    cfg.policy = hven::QpDumpPolicy::kAll;
    cfg.solver_id = 9191;
    hven::detail::QpDumpSolve s;
    s.qp = &qp;
    s.opts = &opts;
    s.experimental = &xo;
    s.threads = 1;
    s.overrides = &ov;
    s.warm = true;
    s.seed = &seed;
    s.counters = &counters;
    s.x_final = &x;
    const std::string path = hven::detail::write_qp_dump(cfg, hven::detail::QpDumpTag{}, s);
    std::ostringstream v2;
    {
        // Scoped: the stream is closed before remove_all (Windows refuses to delete an open file).
        std::ifstream f(path);
        for (std::string line; std::getline(f, line);) {
            if (line == "D4QP 1") {
                line = "D4QP 2";
            } else if (line.rfind("result ", 0) == 0) {
                line.erase(line.find(" cr=1"), 5);           // change 1: no switch tokens
                line += "\nexperimental qp.test_probe=true"; // change 2: the configuration by name
            }
            v2 << line << "\n";
        }
    }
    const QpDump one = hven::test_support::load_qp_dump(path);
    const QpDump two = parse(v2.str());
    fs::remove_all(dir);
    EXPECT_EQ(one.version, 1);
    EXPECT_EQ(two.version, 2);
    EXPECT_TRUE(one.experimental.converged_refinement);
    EXPECT_FALSE(two.experimental.converged_refinement);
    EXPECT_FALSE(one.experimental.test_probe); // version 1: absent
    EXPECT_TRUE(two.experimental.test_probe);  // version 2: as recorded
    EXPECT_EQ(two.threads, 1);
    EXPECT_EQ(two.opts.trust_region_radius, 0.75);
    EXPECT_EQ(two.overrides.row_accuracy_cap, 1e-7);
    EXPECT_EQ(two.overrides.row_accuracy_eq_rows, 1);
    EXPECT_TRUE(two.has_seed);
    EXPECT_EQ(two.seed.x, seed.x);
    EXPECT_EQ(two.seed.bound_state, seed.bound_state);
    EXPECT_EQ(Eigen::MatrixXd(two.qp.H), Eigen::MatrixXd(qp.H));
    EXPECT_EQ(Eigen::MatrixXd(two.qp.Ae), Eigen::MatrixXd(qp.Ae));
    EXPECT_EQ(two.qp.g, qp.g);
    EXPECT_EQ(two.qp.be, qp.be);
    EXPECT_EQ(two.qp.lower, qp.lower);
    EXPECT_EQ(two.qp.upper, qp.upper);
    EXPECT_EQ(two.x_final, x);
    EXPECT_EQ(two.result, one.result.substr(0, one.result.find(" cr=1")));
}

} // namespace
