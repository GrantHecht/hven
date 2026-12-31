// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// record.h -- the fixed rule of the QP recorder (record.cpp): which problems, which starts, which
// options and which subproblems of a solve are kept. README.md states the rule. The files are
// written by the library's QP dump (docs/qp-dump-format.md) and read back with qp_dump.h.
//
// NOTHING HERE CHOOSES BY OUTCOME: no status, count or time decides what is solved or kept.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <ostream>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <fmt/format.h>

#include <hven/detail/model/problem_access.h>
#include <hven/sqp/sqp_solver.h>

#include "model/support/elastic_rung_vehicle.h"
#include "model/support/hs_problems.h"
#include "model/support/parametric_families.h"
#include "model/support/scale_problems.h"
#include "qp/support/qp_dump.h"
#include "support/sqp_walk.h"

namespace hven::qp_record {

namespace fs = std::filesystem;

// ---- the problems -------------------------------------------------------------------------------

/// HS1, HS24, HS38 and HS76 are reserved for final evaluation, in any spelling: the pattern of
/// oracle_harness/reserved_names.py.
inline bool is_reserved(const std::string &name) {
    static const std::regex pattern("(^|[^A-Za-z])HS[-_. ]?0*(1|24|38|76)(?![0-9])",
                                    std::regex::icase);
    return std::regex_search(name, pattern);
}

struct Problem {
    std::string name;
    std::function<std::shared_ptr<const hven::detail::NlpModel>()> make;
    bool by_name_only = false; ///< not in the standing set; recorded only where it is named
};

/// The list, in its order: a problem's place in it seeds its starts, so append, never insert.
inline std::vector<Problem> problems() {
    using namespace hven::test_support;
    std::vector<Problem> out;
    for (const int k :
         {3, 5, 6, 7, 10, 11, 12, 14, 15, 22, 25, 26, 27, 28, 30, 33, 35, 39, 40, 43, 45, 77, 79}) {
        out.push_back({fmt::format("hs{}", k), [k] {
                           return std::shared_ptr<const hven::detail::NlpModel>(
                               std::move(make_hs(k).model));
                       }});
    }
    const auto add = [&out](const char *family, Index size, auto make) {
        out.push_back({fmt::format("{}-{}", family, size), [make, size] {
                           return std::shared_ptr<const hven::detail::NlpModel>(make(size));
                       }});
    };
    const auto chain = [](Index k) { return std::make_shared<F7CollocationChain>(k); };
    const auto infeasible = [](Index k) { return std::make_shared<F7InconsistentChain>(k); };
    const auto spring = [](Index k) { return std::make_shared<F3SpringChain>(k); };
    const auto path = [](Index k) {
        const Vec nodes = uniform_nodes(k);
        return std::make_shared<F6PathBoundQuadrature>(nodes, trapezoid_weights(nodes));
    };
    for (const Index k : {10, 40, 160}) {
        add("chain", k, chain);
    }
    for (const Index k : {10, 40}) {
        add("chaininfeasible", k, infeasible);
    }
    for (const Index k : {50, 200}) {
        add("spring", k, spring);
    }
    for (const Index k : {50, 200}) {
        add("pathbound", k, path);
    }
    add("chain", 320, chain);
    out.back().by_name_only = true; // its QPs take several times as long as the whole set
    return out;
}

// ---- the starts ---------------------------------------------------------------------------------

inline constexpr int kStarts = 4;

/// splitmix64: integer arithmetic only.
inline std::uint64_t next_random(std::uint64_t &state) {
    std::uint64_t z = (state += 0x9e3779b97f4a7c15U);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9U;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebU;
    return z ^ (z >> 31);
}

/// Start 0 is the model's own. Start s > 0 moves each x_j by 0.1 max(1, |x_j|) u_j with u_j in
/// [-1, 1) from the generator seeded with 1000 * place + s.
inline Vec start_of(const Vec &x0, Index place, int s) {
    Vec x = x0;
    std::uint64_t state = static_cast<std::uint64_t>(1000 * place + s);
    for (Index j = 0; s > 0 && j < x.size(); ++j) {
        const double u = static_cast<double>(next_random(state) >> 11) * 0x1p-52 - 1.0;
        // volatile: the product is rounded before the sum on every platform (no fused operation).
        const volatile double move = 0.1 * std::max(1.0, std::abs(x0(j))) * u;
        x(j) = x0(j) + move;
    }
    return x;
}

// ---- the options --------------------------------------------------------------------------------

inline constexpr const char *kEngine = "walk";

inline SqpOptions options_of(SqpHessianMode hessian, const std::string &dump_dir) {
    SqpOptions o = hven::test_support::with_sqp_walk();
    o.common.max_iterations = 200;
    o.common.threads = 1;
    o.qp_mode = QpMode::kWalk;
    o.hessian_mode = hessian;
    o.row_scaling = false;
    o.column_scaling = SqpColumnScaling::kAuto;
    o.advanced.qp_dump_directory = dump_dir;
    o.advanced.qp_dump_policy = QpDumpPolicy::kAll;
    return o;
}

// ---- the subproblems that are kept --------------------------------------------------------------

inline constexpr Index kHead = 30;
inline constexpr Index kStep = 10;

/// Of the QP solves of one SQP solve, numbered from 0: the first kHead, then every kStep-th. The
/// last one is kept too (Pruner).
inline bool keeps(Index index) { return index < kHead || (index - kHead) % kStep == 0; }

/// The dump files of one solve, thinned while it runs: prune() removes every file that the rule
/// does not keep, except the newest, which may turn out to be the last. So the folder holds the
/// kept files, the newest one and what was written since the call before.
class Pruner {
  public:
    struct File {
        fs::path path;
        Index depth = 0;
        Index major = 0;
        std::string site;
    };

    explicit Pruner(fs::path dir) : dir_(std::move(dir)) {}

    void prune() {
        static const std::regex name(R"(qp_p\d+_s\d+_(\d+)_d(\d+)_m(-?\d+)_(\w+)\.txt)");
        std::map<Index, File> found;
        for (const auto &entry : fs::directory_iterator(dir_)) {
            std::smatch m;
            const std::string file = entry.path().filename().string();
            if (std::regex_match(file, m, name)) {
                found[std::stol(m[1])] = {entry.path(), std::stol(m[2]), std::stol(m[3]), m[4]};
            }
        }
        if (found.empty()) {
            return;
        }
        // The writer numbers its files in the order of the solves, without gaps, and the first
        // one is always kept.
        const Index first = found.begin()->first;
        const Index last = found.rbegin()->first;
        solves_ = last - first + 1;
        files_.clear();
        for (const auto &[seq, f] : found) {
            if (keeps(seq - first) || seq == last) {
                files_.emplace_back(seq - first, f);
            } else {
                fs::remove(f.path);
            }
        }
    }

    /// Index in the solve and file, after the last prune().
    [[nodiscard]] const std::vector<std::pair<Index, File>> &files() const { return files_; }
    /// The QP solves seen.
    [[nodiscard]] Index solves() const { return solves_; }

  private:
    fs::path dir_;
    std::vector<std::pair<Index, File>> files_;
    Index solves_ = 0;
};

// ---- the set and its manifest -------------------------------------------------------------------

/// FNV-1a, 64 bits, of a file's bytes, and their number. Throws if the file cannot be read.
inline std::pair<std::uint64_t, std::size_t> checksum(const fs::path &path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("cannot read " + path.string());
    }
    std::uint64_t h = 0xcbf29ce484222325U;
    std::size_t bytes = 0;
    for (std::istreambuf_iterator<char> i(in), end; i != end; ++i, ++bytes) {
        h = (h ^ static_cast<unsigned char>(*i)) * 0x100000001b3U;
    }
    return {h, bytes};
}

inline constexpr const char *kManifest = "manifest.tsv";
inline constexpr const char *kHeader = "header.txt";

/// Records the problems named in @p only (the standing set if it is empty) into @p out, which must
/// be new or empty: the dump files, manifest.tsv and, last, header.txt, which is @p header followed
/// by the number of QPs and the manifest's checksum. One line for each SQP solve goes to @p log.
/// A solve that throws ends the recording with its exception.
inline void record(const fs::path &out, const std::vector<std::string> &only,
                   const std::string &header, std::ostream &log) {
    const std::vector<Problem> all = problems();
    for (const std::string &n : only) {
        if (std::none_of(all.begin(), all.end(), [&](const Problem &p) { return p.name == n; })) {
            throw std::invalid_argument("no problem " + n);
        }
    }
    fs::create_directories(out);
    if (!fs::is_empty(out)) {
        throw std::invalid_argument("the folder is not empty: " + out.string());
    }
    std::ofstream manifest(out / kManifest, std::ios::binary);
    manifest << "#file\tengine\tproblem\tstart\thessian\tindex\tdepth\tmajor\tsite\tn\tme\tmi"
                "\tbytes\tfnv1a64\n";
    std::size_t qps = 0;
    for (std::size_t place = 0; place < all.size(); ++place) {
        const Problem &p = all[place];
        if (only.empty() ? p.by_name_only
                         : std::find(only.begin(), only.end(), p.name) == only.end()) {
            continue;
        }
        const auto model = p.make();
        for (int s = 0; s < kStarts; ++s) {
            const Vec x0 = start_of(model->start_point(), static_cast<Index>(place), s);
            for (const SqpHessianMode mode :
                 {SqpHessianMode::kExact, SqpHessianMode::kLbfgsDamped}) {
                const char *hessian = mode == SqpHessianMode::kExact ? "exact" : "qn";
                const fs::path stage = out / "stage";
                fs::create_directory(stage);
                Pruner pruner(stage);
                SqpSolver solver(options_of(mode, stage.string()));
                solver.set_iteration_callback(
                    [&pruner](const IterationEvent &) {
                        pruner.prune();
                        return CallbackAction::kContinue;
                    },
                    kDefaultIterationPayload, CallbackScope::kIncludeRestoration);
                const SqpResult r = solver.solve(hven::detail::problem_ref(*model), x0);
                pruner.prune();
                for (const auto &[index, f] : pruner.files()) {
                    const std::string file =
                        fmt::format("{}_s{}_{}_{}_{:05d}_d{}_m{}_{}.txt", p.name, s, hessian,
                                    kEngine, index, f.depth, f.major, f.site);
                    fs::rename(f.path, out / file);
                    const auto qp = test_support::load_qp_dump((out / file).string()).qp;
                    const auto [sum, bytes] = checksum(out / file);
                    manifest << fmt::format(
                        "{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{:016x}\n", file,
                        kEngine, p.name, s, hessian, index, f.depth, f.major, f.site, qp.n(),
                        qp.me(), qp.mi(), bytes, sum);
                    ++qps;
                }
                fs::remove_all(stage);
                log << fmt::format("{}\ts{}\t{}\tqps {}\tkept {}\tstatus {} majors {}\n", p.name, s,
                                   hessian, pruner.solves(), pruner.files().size(),
                                   static_cast<int>(r.status), r.counters.major_iters);
            }
        }
    }
    manifest.close();
    if (!manifest) {
        throw std::runtime_error("cannot write the manifest");
    }
    std::ofstream last(out / kHeader, std::ios::binary);
    last << header
         << fmt::format("qps {}\nmanifest {:016x}\n", qps, checksum(out / kManifest).first);
    last.close();
    if (!last) {
        throw std::runtime_error("cannot write the header");
    }
}

/// What is wrong with a recorded folder, one line each; empty if header.txt names the manifest and
/// its number of QPs, every file of the manifest is there with its bytes and sizes, and there is no
/// other. @p qps gets the number of files the manifest lists.
inline std::vector<std::string> check(const fs::path &dir, std::size_t &qps) {
    qps = 0;
    std::ifstream manifest(dir / kManifest, std::ios::binary);
    if (!manifest) {
        return {"no manifest.tsv"};
    }
    std::ifstream header(dir / kHeader, std::ios::binary);
    if (!header) {
        return {"no header.txt: the recording did not finish"};
    }
    std::vector<std::string> wrong;
    std::set<std::string> listed{kManifest, kHeader};
    for (std::string line; std::getline(manifest, line);) {
        if (line.starts_with('#')) {
            continue;
        }
        std::vector<std::string> cell;
        std::istringstream in(line);
        for (std::string c; std::getline(in, c, '\t');) {
            cell.push_back(c);
        }
        if (cell.size() != 14) {
            wrong.push_back("not a manifest line: " + line);
            continue;
        }
        if (!listed.insert(cell[0]).second) {
            wrong.push_back("listed twice: " + cell[0]);
            continue;
        }
        ++qps;
        if (!fs::exists(dir / cell[0])) {
            wrong.push_back("missing: " + cell[0]);
            continue;
        }
        const auto [sum, bytes] = checksum(dir / cell[0]);
        if (cell[12] != fmt::format("{}", bytes) || cell[13] != fmt::format("{:016x}", sum)) {
            wrong.push_back("changed: " + cell[0]);
            continue;
        }
        const auto qp = test_support::load_qp_dump((dir / cell[0]).string()).qp;
        if (cell[9] != fmt::format("{}", qp.n()) || cell[10] != fmt::format("{}", qp.me()) ||
            cell[11] != fmt::format("{}", qp.mi())) {
            wrong.push_back("n, me, mi differ from the manifest: " + cell[0]);
        }
    }
    if (qps == 0) {
        wrong.push_back("the manifest lists no QP");
    }
    std::set<std::string> said;
    for (std::string line; std::getline(header, line);) {
        said.insert(line);
    }
    for (const std::string &want :
         {fmt::format("qps {}", qps),
          fmt::format("manifest {:016x}", checksum(dir / kManifest).first)}) {
        if (!said.contains(want)) {
            wrong.push_back("header.txt has no line '" + want + "': record the set again");
        }
    }
    for (const auto &entry : fs::directory_iterator(dir)) {
        if (!listed.contains(entry.path().filename().string())) {
            wrong.push_back("not in the manifest: " + entry.path().filename().string());
        }
    }
    return wrong;
}

} // namespace hven::qp_record
