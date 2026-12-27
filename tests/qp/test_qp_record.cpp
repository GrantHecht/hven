// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The QP recorder (qp_record/record.h): two recordings of one small list are the same bytes, the
// check sees a changed or incomplete set, the thinning keeps what the rule says, and the reserved
// problems are refused.

#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <fmt/format.h>
#include <gtest/gtest.h>

#include "qp/qp_record/record.h"

#ifdef _WIN32
#include <process.h>
#define HVEN_TEST_GETPID _getpid
#else
#include <unistd.h>
#define HVEN_TEST_GETPID getpid
#endif

namespace {

using namespace hven::qp_record;

std::string bytes_of(const fs::path &p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// The process id keeps two builds tested at once apart.
struct Folder {
    fs::path path;
    explicit Folder(const char *name)
        : path(fs::path(::testing::TempDir()) / fmt::format("{}_{}", name, HVEN_TEST_GETPID())) {
        fs::remove_all(path);
    }
    ~Folder() { fs::remove_all(path); }
};

TEST(QpRecord, TwoRecordingsAreTheSameBytesAndTheCheckSeesAChange) {
    const Folder a("qp_record_a"), b("qp_record_b");
    std::ostringstream log;
    record(a.path, {"hs22", "chain-10"}, "test\n", log);
    record(b.path, {"hs22", "chain-10"}, "test\n", log);

    std::vector<std::string> files;
    for (const auto &e : fs::directory_iterator(a.path)) {
        const std::string name = e.path().filename().string();
        EXPECT_EQ(bytes_of(e.path()), bytes_of(b.path / name)) << name;
        if (name != kManifest && name != kHeader) {
            files.push_back(name);
        }
    }
    // At least one QP of each solve: 2 problems, 4 starts, 2 Hessians.
    ASSERT_GE(files.size(), 16U);
    std::size_t qps = 0;
    EXPECT_TRUE(check(a.path, qps).empty());
    EXPECT_EQ(qps, files.size());

    const std::string victim = files[0];
    std::string text = bytes_of(a.path / victim);
    text.back() = ' ';
    std::ofstream(a.path / victim, std::ios::binary) << text;
    EXPECT_EQ(check(a.path, qps), std::vector<std::string>{"changed: " + victim});
    fs::remove(a.path / victim);
    EXPECT_EQ(check(a.path, qps), std::vector<std::string>{"missing: " + victim});
    std::ofstream(b.path / "other.txt") << "x";
    EXPECT_EQ(check(b.path, qps), std::vector<std::string>{"not in the manifest: other.txt"});
    fs::remove(b.path / "other.txt");

    // A manifest that is not the one header.txt names: the first fault found, then the header's.
    const std::string manifest = bytes_of(b.path / kManifest);
    const std::size_t first = manifest.find('\n') + 1;
    const std::string line = manifest.substr(first, manifest.find('\n', first) + 1 - first);
    const std::string file = line.substr(0, line.find('\t'));
    const auto first_fault = [&](const std::string &changed) {
        std::ofstream(b.path / kManifest, std::ios::binary) << changed;
        return check(b.path, qps).at(0);
    };
    EXPECT_EQ(first_fault(manifest + line), "listed twice: " + file);
    std::string wrong_n = line;
    std::size_t tab = 0;
    for (int column = 0; column < 9; ++column) {
        tab = wrong_n.find('\t', tab) + 1;
    }
    wrong_n.insert(tab, "9");
    EXPECT_EQ(first_fault(std::string(manifest).replace(first, line.size(), wrong_n)),
              "n, me, mi differ from the manifest: " + file);

    // Cut short: the last line and its file are gone.
    const std::size_t cut = manifest.rfind('\n', manifest.size() - 2) + 1;
    fs::remove(b.path / manifest.substr(cut, manifest.find('\t', cut) - cut));
    EXPECT_TRUE(first_fault(manifest.substr(0, cut)).starts_with("header.txt has no line 'qps "));

    for (const std::string &f : files) {
        fs::remove(b.path / f);
    }
    EXPECT_EQ(first_fault(manifest.substr(0, first)), "the manifest lists no QP");
    fs::remove(b.path / kHeader);
    EXPECT_EQ(first_fault(manifest), "no header.txt: the recording did not finish");
}

// Files as the library's writer names them, numbered on from an earlier solve, pruned while they
// arrive: the first kHead, then every kStep-th, and the last.
TEST(QpRecord, TheThinningKeepsTheFirstOnesEveryStepAndTheLast) {
    const Folder dir("qp_record_prune");
    fs::create_directories(dir.path);
    Pruner pruner(dir.path);
    const hven::Index total = kHead + 3 * kStep + 4;
    for (hven::Index i = 0; i < total; ++i) {
        std::ofstream(dir.path / fmt::format("qp_p1_s1_{:05d}_d0_m-1_rung_algebra.txt", 700 + i))
            << i;
        if (i % 7 == 0) {
            pruner.prune();
        }
    }
    pruner.prune();
    std::vector<hven::Index> kept;
    for (const auto &[index, file] : pruner.files()) {
        kept.push_back(index);
        EXPECT_EQ(file.site, "rung_algebra");
        EXPECT_EQ(file.major, -1);
    }
    std::vector<hven::Index> expected;
    for (hven::Index i = 0; i < kHead; ++i) {
        expected.push_back(i);
    }
    for (const hven::Index i : {kHead, kHead + kStep, kHead + 2 * kStep, kHead + 3 * kStep}) {
        expected.push_back(i);
    }
    expected.push_back(total - 1);
    EXPECT_EQ(kept, expected);
    EXPECT_EQ(pruner.solves(), total);
    EXPECT_EQ(std::distance(fs::directory_iterator(dir.path), fs::directory_iterator{}),
              static_cast<std::ptrdiff_t>(expected.size()));
}

TEST(QpRecord, ReservedProblemsAreRefusedAndNotListed) {
    for (const char *name : {"hs1", "HS01", "Hs-24", "hs_38", "HS 76", "hs76i"}) {
        EXPECT_TRUE(is_reserved(name)) << name;
    }
    for (const char *name : {"hs10", "hs12", "HS240", "hs39", "chain-10"}) {
        EXPECT_FALSE(is_reserved(name)) << name;
    }
    for (const Problem &p : problems()) {
        EXPECT_FALSE(is_reserved(p.name)) << p.name;
        EXPECT_EQ(p.by_name_only, p.name == "chain-320") << p.name;
    }
}

TEST(QpRecord, ThePerturbedStartsAreFixedNumbers) {
    const hven::Vec x0 = (hven::Vec(2) << 0.0, -4.0).finished();
    EXPECT_EQ(start_of(x0, 0, 0), x0);
    // splitmix64 from state 0 gives 0xe220a8397b1dcdaf first: its published first value.
    std::uint64_t state = 0;
    EXPECT_EQ(next_random(state), 0xe220a8397b1dcdafU);
    const hven::Vec x = start_of(x0, 3, 1);
    EXPECT_NE(x, x0);
    EXPECT_LE(std::abs(x(0)), 0.1);
    EXPECT_LE(std::abs(x(1) + 4.0), 0.4);
}

} // namespace
