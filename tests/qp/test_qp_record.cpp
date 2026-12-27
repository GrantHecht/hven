// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The QP recorder (qp_record/record.h): two recordings of one small list are the same bytes, the
// manifest check sees a changed byte and a missing file, the thinning keeps what the rule says, and
// the reserved problems are refused.

#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <fmt/format.h>
#include <gtest/gtest.h>

#include "qp/qp_record/record.h"

namespace {

using namespace hven::qp_record;

std::string bytes_of(const fs::path &p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

struct Folder {
    fs::path path;
    explicit Folder(const char *name) : path(fs::path(::testing::TempDir()) / name) {
        fs::remove_all(path);
    }
    ~Folder() { fs::remove_all(path); }
};

TEST(QpRecord, TwoRecordingsAreTheSameBytesAndTheCheckSeesAChange) {
    const Folder a("qp_record_a"), b("qp_record_b");
    const std::vector<hven::SqpHessianMode> both{hven::SqpHessianMode::kExact,
                                                 hven::SqpHessianMode::kLbfgsDamped};
    std::ostringstream log;
    record(a.path, {"hs22", "chain-10"}, both, log);
    record(b.path, {"hs22", "chain-10"}, both, log);

    const std::string manifest = bytes_of(a.path / kManifest);
    EXPECT_EQ(manifest, bytes_of(b.path / kManifest));
    std::vector<std::string> files;
    for (const auto &e : fs::directory_iterator(a.path)) {
        files.push_back(e.path().filename().string());
        EXPECT_EQ(bytes_of(e.path()), bytes_of(b.path / e.path().filename())) << files.back();
    }
    // At least one QP of each solve: 2 problems, 4 starts, 2 Hessians.
    ASSERT_GE(files.size(), 16U + 1U);
    EXPECT_TRUE(check(a.path).empty());

    const std::string victim = files[0] == kManifest ? files[1] : files[0];
    std::string text = bytes_of(a.path / victim);
    text.back() = ' ';
    std::ofstream(a.path / victim, std::ios::binary) << text;
    EXPECT_EQ(check(a.path), std::vector<std::string>{"changed: " + victim});
    fs::remove(a.path / victim);
    EXPECT_EQ(check(a.path), std::vector<std::string>{"missing: " + victim});
    std::ofstream(b.path / "other.txt") << "x";
    EXPECT_EQ(check(b.path), std::vector<std::string>{"not in the manifest: other.txt"});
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

// HS10 whose objective throws from its k-th evaluation after the first on.
class ThrowingHs10 : public hven::test_support::Hs10Model {
  public:
    explicit ThrowingHs10(int k) : left_(k) {}
    double eval_f(const hven::Vec &x) const override {
        if (--left_ < 0) {
            throw std::runtime_error("the model stops here");
        }
        return Hs10Model::eval_f(x);
    }

  private:
    mutable int left_;
};

// An exception leaves solve() between a QP solve and the next callback: the files written since
// the last callback are thinned after it, and the last one is kept though only that rule keeps it.
TEST(QpRecord, ASolveThatEndsByAnExceptionKeepsItsLastQp) {
    const Folder dir("qp_record_throw");
    bool met = false;
    for (int k = 1; k < 100 && !met; ++k) {
        fs::remove_all(dir.path);
        fs::create_directories(dir.path);
        const ThrowingHs10 model(k);
        Pruner pruner(dir.path);
        const std::string end = solve_and_thin(model, model.start_point(),
                                               hven::SqpHessianMode::kExact, dir.path, pruner);
        if (!end.starts_with("threw") || pruner.files().empty()) {
            continue;
        }
        // What is on disk is what the pruner lists, up to the newest file of the writer.
        std::set<std::string> on_disk, listed;
        for (const auto &e : fs::directory_iterator(dir.path)) {
            on_disk.insert(e.path().filename().string());
        }
        for (const auto &[index, file] : pruner.files()) {
            listed.insert(file.path.filename().string());
        }
        ASSERT_EQ(on_disk, listed) << "k = " << k;
        const hven::Index last = pruner.files().back().first;
        EXPECT_EQ(last, pruner.solves() - 1);
        met = last >= kHead && !keeps(last);
    }
    EXPECT_TRUE(met) << "no solve ended by the exception with a last QP that only that rule keeps";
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
