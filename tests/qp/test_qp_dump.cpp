// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// QpDump.*: the QP dump readers by version (tests/qp/support/qp_dump.h, docs/qp-dump-format.md).
// Version 1 is frozen: every checked-in fixture parses under its grammar with nothing skipped, and
// yields what the reader before the version split yielded (a verbatim copy of that reader is kept
// below as the reference); anything outside the grammar refuses. Version 2 is read from
// hand-written text (no writer produces it yet). The cases that need a live QP-layer key or a
// tombstone are in seam/test_qp_dump_seams.cpp, on the HVEN_TESTING registry's probe rows.

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <hven/hven.h>

#include "qp/support/qp_dump.h"

namespace {

using hven::Index;
using hven::Vec;
using hven::test_support::QpDump;

// ---- the reference: the version-1 reader as it was before the version split, verbatim --------
QpDump legacy_load_qp_dump(const std::string &path) {
    using SpRM = Eigen::SparseMatrix<double, Eigen::RowMajor>;
    std::ifstream f(path);
    if (!f) {
        throw std::runtime_error("load_qp_dump: cannot open " + path);
    }
    QpDump d;
    Index n = 0, me = 0, mi = 0;
    std::map<std::string, Vec> vec;
    std::map<std::string, SpRM> mat;
    std::map<std::string, std::vector<long>> ivec;
    const auto num = [](const std::string &s) { return std::strtod(s.c_str(), nullptr); };
    std::string line;
    while (std::getline(f, line)) {
        std::istringstream is(line);
        std::string key;
        is >> key;
        if (key.empty() || key == "D4QP") {
            continue;
        }
        if (key == "dims") {
            is >> n >> me >> mi;
            continue;
        }
        if (key == "infinite_bound") {
            std::string v;
            is >> v;
            d.qp.infinite_bound = num(v);
            continue;
        }
        if (key == "opts") {
            std::vector<std::string> t;
            std::string w;
            while (is >> w) {
                t.push_back(w);
            }
            if (t.size() != 11) {
                throw std::runtime_error("load_qp_dump: bad opts line in " + path);
            }
            d.opts.primal_regularization = num(t[0]);
            d.opts.dual_regularization = num(t[1]);
            d.opts.feasibility_tol = num(t[2]);
            d.opts.optimality_tol = num(t[3]);
            // The dump records the derived cap as 0 (or less): that is "empty" now.
            if (const long cap = std::stol(t[4]); cap > 0) {
                d.opts.max_iterations = cap;
            }
            d.opts.max_schur_border_dimension = std::stol(t[5]);
            d.opts.schur_condition_max = num(t[6]);
            d.opts.working_set_algebra = std::stoi(t[7]) == 0
                                             ? hven::QpWorkingSetAlgebra::kRefactorize
                                             : hven::QpWorkingSetAlgebra::kSchurBorder;
            d.opts.trust_region_radius = num(t[8]);
            d.opts.independent_working_set = std::stoi(t[9]) != 0;
            d.threads = std::stoi(t[10]);
            continue;
        }
        if (key == "overrides") {
            std::string a, b, c;
            is >> a >> b >> c;
            d.overrides.trust_region_radius = num(a);
            d.overrides.primal_regularization = num(b);
            d.overrides.dual_regularization = num(c);
            // row-accuracy: the cap and its equality-row count, written only when set (absent:
            // no cap, the default overrides -- every dump written before the field loads so).
            std::string cap, rows;
            if (is >> cap >> rows) {
                d.overrides.row_accuracy_cap = num(cap);
                d.overrides.row_accuracy_eq_rows = std::stol(rows);
            }
            continue;
        }
        if (key == "warm") {
            int warm = 0, seed = 0;
            std::string tag;
            is >> warm >> tag >> seed;
            d.has_seed = seed != 0;
            continue;
        }
        if (key == "result") {
            d.result = line;
            // hkc = QpOptions::hessian_known_convex as the solve ran (absent: false).
            std::string tok;
            while (is >> tok) {
                if (tok.rfind("hkc=", 0) == 0) {
                    d.opts.hessian_known_convex = tok == "hkc=1";
                }
                // The QPD switches (rk, db, rb, eb, pt; absent: false).
                if (tok == "rk=1") {
                    d.opts.degeneracy_repair_key = true;
                } else if (tok == "db=1") {
                    d.opts.degeneracy_drop_band = true;
                } else if (tok == "rb=1") {
                    d.opts.degeneracy_ratio_band = true;
                } else if (tok == "eb=1") {
                    d.opts.degeneracy_exchange_band = true;
                } else if (tok == "pt=1") {
                    d.opts.degeneracy_perturbation = true;
                } else if (tok == "cr=1") { // walk-degen's experimental switches (absent: false)
                    d.experimental.converged_refinement = true;
                } else if (tok == "src=1") {
                    d.experimental.strict_row_certificate = true;
                }
            }
            continue;
        }
        std::vector<long> nums;
        long v = 0;
        while (is >> v) {
            nums.push_back(v);
        }
        const bool is_int = key.rfind("seed_bound", 0) == 0 || key.rfind("seed_ineq", 0) == 0 ||
                            key.rfind("final_", 0) == 0;
        if (nums.size() == 1 && is_int) {
            std::vector<long> iv(static_cast<std::size_t>(nums[0]));
            for (long &x : iv) {
                std::getline(f, line);
                x = std::stol(line);
            }
            ivec[key] = std::move(iv);
        } else if (nums.size() == 1) {
            Vec x(nums[0]);
            for (Index i = 0; i < nums[0]; ++i) {
                std::getline(f, line);
                x(i) = num(line);
            }
            vec[key] = std::move(x);
        } else if (nums.size() == 3) {
            std::vector<Eigen::Triplet<double>> t;
            t.reserve(static_cast<std::size_t>(nums[2]));
            for (long k = 0; k < nums[2]; ++k) {
                std::getline(f, line);
                std::istringstream ls(line);
                long r = 0, c = 0;
                std::string sv;
                ls >> r >> c >> sv;
                t.emplace_back(static_cast<int>(r), static_cast<int>(c), num(sv));
            }
            SpRM A(nums[0], nums[1]);
            A.setFromTriplets(t.begin(), t.end());
            mat[key] = std::move(A);
        } else {
            throw std::runtime_error("load_qp_dump: bad line '" + line + "' in " + path);
        }
    }
    d.qp.H = mat["H"];
    d.qp.g = vec["g"];
    d.qp.Ae = mat["Ae"];
    d.qp.be = vec["be"];
    d.qp.Ai = mat["Ai"];
    d.qp.bi = vec["bi"];
    d.qp.lower = vec["lower"];
    d.qp.upper = vec["upper"];
    d.x_final = vec["x_final"];
    if (d.qp.Ae.rows() != me) {
        d.qp.Ae.resize(me, n);
    }
    if (d.qp.Ai.rows() != mi) {
        d.qp.Ai.resize(mi, n);
    }
    if (d.qp.n() != n || d.qp.g.size() != n || d.qp.be.size() != me || d.qp.bi.size() != mi) {
        throw std::runtime_error("load_qp_dump: inconsistent dimensions in " + path);
    }
    if (d.has_seed) {
        d.seed.x = vec["seed_x"];
        for (const long b : ivec["seed_bound_state"]) {
            d.seed.bound_state.push_back(static_cast<hven::BoundState>(b));
        }
        for (const long a : ivec["seed_ineq_active"]) {
            d.seed.ineq_active.push_back(a != 0);
        }
    }
    return d;
}

// ---- helpers -----------------------------------------------------------------------------------

std::vector<std::filesystem::path> checked_in_fixtures() {
    std::vector<std::filesystem::path> out;
    for (const char *dir : {HVEN_QP_E2D4_FIXTURES, HVEN_QP_WALK_DEGEN_FIXTURES,
                            HVEN_QP_ROW_ACCURACY_FIXTURES, HVEN_QP_DEGEN_FIXTURES}) {
        for (const auto &e : std::filesystem::directory_iterator(dir)) {
            if (e.path().extension() == ".txt" && e.path().filename() != "FORMAT.txt") {
                out.push_back(e.path());
            }
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::string qp_options_text(const hven::QpOptions &q) {
    hven::SqpOptions s;
    s.qp = q;
    std::ostringstream os;
    hven::dump_options(s, os);
    return os.str();
}

bool same(const Eigen::SparseMatrix<double, Eigen::RowMajor> &a,
          const Eigen::SparseMatrix<double, Eigen::RowMajor> &b) {
    return a.rows() == b.rows() && a.cols() == b.cols() && a.nonZeros() == b.nonZeros() &&
           Eigen::MatrixXd(a).cwiseEqual(Eigen::MatrixXd(b)).all();
}

bool same(const hven::Vec &a, const hven::Vec &b) {
    if (a.size() != b.size())
        return false;
    for (hven::Index i = 0; i < a.size(); ++i)
        if (!(a(i) == b(i) || (std::isnan(a(i)) && std::isnan(b(i)))))
            return false;
    return true;
}

// A small well-formed dump: `result` and the lines after it are the caller's.
std::string dump_text(int version, const std::string &result, const std::string &after = "") {
    std::string t = "D4QP " + std::to_string(version) + "\ndims 2 0 0\ninfinite_bound 1e+20\n" +
                    "opts 1e-08 1e-08 1e-09 1e-09 0 128 1000000000 1 inf 1 1\n" +
                    "overrides inf -1 -1\nwarm 0 seed 0 hot 0 k0_reused 0\n" + result + "\n" +
                    after;
    t += "H 2 2 2\n0 0 1\n1 1 1\ng 2\n1\n-1\nAe 0 2 0\nbe 0\nAi 0 2 0\nbi 0\n"
         "lower 2\n-1\n-1\nupper 2\n1\n1\nx_final 2\n0\n0\n";
    return t;
}

QpDump parse(const std::string &text) {
    std::istringstream in(text);
    return hven::test_support::parse_qp_dump(in, "<test>", hven::detail::qp_dump_keys());
}

std::string refusal(const std::string &text) {
    try {
        (void)parse(text);
    } catch (const std::runtime_error &e) {
        return e.what();
    }
    return "<no refusal>";
}

bool has(const std::string &text, const std::string &part) {
    return text.find(part) != std::string::npos;
}

constexpr const char *kV1Result = "result status=0 minors=1 facts=1 hkc=0 maxiter=10";
constexpr const char *kV2Result = "result status=0 minors=1 facts=1 hkc=0 maxiter=10";

// ---- version 1 ---------------------------------------------------------------------------------

TEST(QpDump, EveryCheckedInFixtureParsesUnderVersionOneAsBefore) {
    const auto files = checked_in_fixtures();
    ASSERT_EQ(files.size(), 88U);
    for (const auto &f : files) {
        SCOPED_TRACE(f.string());
        QpDump d;
        ASSERT_NO_THROW(d = hven::test_support::load_qp_dump(f.string()));
        const QpDump r = legacy_load_qp_dump(f.string());
        EXPECT_EQ(d.version, 1);
        EXPECT_EQ(d.result, r.result);
        EXPECT_EQ(d.external, has(r.result, "src=external"));
        EXPECT_EQ(qp_options_text(d.opts), qp_options_text(r.opts));
        EXPECT_EQ(d.experimental, r.experimental);
        EXPECT_EQ(d.threads, r.threads);
        EXPECT_TRUE(d.overrides.trust_region_radius == r.overrides.trust_region_radius);
        EXPECT_TRUE(d.overrides.primal_regularization == r.overrides.primal_regularization);
        EXPECT_TRUE(d.overrides.dual_regularization == r.overrides.dual_regularization);
        EXPECT_TRUE(d.overrides.row_accuracy_cap == r.overrides.row_accuracy_cap);
        EXPECT_EQ(d.overrides.row_accuracy_eq_rows, r.overrides.row_accuracy_eq_rows);
        EXPECT_TRUE(d.qp.infinite_bound == r.qp.infinite_bound);
        EXPECT_TRUE(same(d.qp.H, r.qp.H));
        EXPECT_TRUE(same(d.qp.Ae, r.qp.Ae));
        EXPECT_TRUE(same(d.qp.Ai, r.qp.Ai));
        EXPECT_TRUE(same(d.qp.g, r.qp.g) && same(d.qp.be, r.qp.be) && same(d.qp.bi, r.qp.bi));
        EXPECT_TRUE(same(d.qp.lower, r.qp.lower) && same(d.qp.upper, r.qp.upper));
        EXPECT_TRUE(same(d.x_final, r.x_final));
        EXPECT_EQ(d.has_seed, r.has_seed);
        EXPECT_TRUE(same(d.seed.x, r.seed.x));
        EXPECT_EQ(d.seed.bound_state, r.seed.bound_state);
        EXPECT_EQ(d.seed.ineq_active, r.seed.ineq_active);
        // Version 1 predates the experimental line: every live QP-layer key at `absent`.
        EXPECT_EQ(d.experimental, hven::detail::QpExperimental{});
    }
}

TEST(QpDump, VersionOneReadsItsThreeResultForms) {
    EXPECT_EQ(parse(dump_text(1, kV1Result)).version, 1);
    EXPECT_NO_THROW(parse(dump_text(1, "result entry solve=9")));
    EXPECT_NO_THROW(parse(dump_text(1, hven::test_support::qp_dump_detail::kV1ProseResult)));
    const QpDump e = parse(dump_text(1, "result status=-1 minors=0 facts=0 hkc=0 maxiter=0 "
                                        "src=external mm=QSCFXM2"));
    EXPECT_TRUE(e.external);
    EXPECT_FALSE(e.experimental.strict_row_certificate);
    // The writer's switches, each only when set (absent: false), and its outcome token.
    const QpDump s =
        parse(dump_text(1, std::string(kV1Result) + " rk=1 db=1 rb=1 eb=1 pt=1 cr=1 src=1 tcr=6"));
    EXPECT_TRUE(s.opts.degeneracy_repair_key && s.opts.degeneracy_drop_band &&
                s.opts.degeneracy_ratio_band && s.opts.degeneracy_exchange_band &&
                s.opts.degeneracy_perturbation);
    EXPECT_TRUE(s.experimental.converged_refinement && s.experimental.strict_row_certificate);
    EXPECT_FALSE(s.external);
    EXPECT_TRUE(parse(dump_text(1, "result status=3 minors=48 facts=20 hkc=1 maxiter=500"))
                    .opts.hessian_known_convex);
}

TEST(QpDump, VersionOneRefusesOutsideItsFrozenGrammar) {
    // An unknown key, an extra bare word, altered prose.
    EXPECT_TRUE(has(refusal(dump_text(1, std::string(kV1Result) + " zz=1")),
                    "'zz' is not a version-1 key"));
    EXPECT_TRUE(has(refusal(dump_text(1, std::string(kV1Result) + " stray")),
                    "'stray' is not a key=value token"));
    std::string prose = hven::test_support::qp_dump_detail::kV1ProseResult;
    prose.replace(prose.find("pass 42"), 7, "pass 43");
    EXPECT_TRUE(has(refusal(dump_text(1, prose)), "is not a key=value token"));
    EXPECT_TRUE(has(refusal(dump_text(1, "result entry solve=x")), "is not a key=value token"));
    // A key twice, a value outside its spelling.
    EXPECT_TRUE(has(refusal(dump_text(1, std::string(kV1Result) + " hkc=1")), "appears twice"));
    EXPECT_TRUE(
        has(refusal(dump_text(1, std::string(kV1Result) + " rk=0")), "outside its spelling"));
    EXPECT_TRUE(has(refusal(dump_text(1, "result status=ok")), "outside its spelling"));
    // The other lines: an unknown section, a short or long header line, an unknown version.
    EXPECT_TRUE(has(refusal(dump_text(1, kV1Result, "notes 1\nx\n")),
                    "'notes' is not a version-1 section"));
    std::string t = dump_text(1, kV1Result);
    t.replace(t.find("warm 0 seed 0 hot 0 k0_reused 0"), 31, "warm 0 seed 0 hot 0");
    EXPECT_TRUE(has(refusal(t), "warm reads"));
    t = dump_text(1, kV1Result);
    t.replace(t.find("overrides inf -1 -1"), 19, "overrides inf -1 -1 7");
    EXPECT_TRUE(has(refusal(t), "overrides takes"));
    t = dump_text(1, kV1Result);
    t.replace(0, 6, "D4QP 3");
    EXPECT_TRUE(has(refusal(t), "is not 'D4QP 1' or 'D4QP 2'"));
    t = dump_text(1, kV1Result);
    t.replace(t.find("x_final 2\n0\n0\n"), 14, "x_final 2\n0\n");
    EXPECT_TRUE(has(refusal(t), "ends early"));
    t = dump_text(1, kV1Result);
    t.replace(t.find("g 2\n1\n"), 6, "g 2\n1x\n");
    EXPECT_TRUE(has(refusal(t), "'1x' is not a number"));
}

// ---- version 2 ---------------------------------------------------------------------------------

TEST(QpDump, VersionTwoReadsHandWrittenText) {
    // Every live QP-layer key named (none in this release) on the experimental line.
    std::string line = "experimental";
    for (const auto &k : hven::detail::qp_dump_keys())
        line += " " + k.name + "=" + (k.has_absent ? k.absent : "0");
    const QpDump d = parse(dump_text(2, std::string(kV2Result) + " tcr=6", line + "\n"));
    EXPECT_EQ(d.version, 2);
    EXPECT_FALSE(d.external);
    EXPECT_EQ(d.opts.max_schur_border_dimension, 128);
    EXPECT_EQ(d.qp.n(), 2);
    EXPECT_EQ(d.experimental, hven::detail::QpExperimental{});
    // An external dump carries no experimental line and runs on the defaults.
    const QpDump e = parse(dump_text(2, "result status=-1 minors=0 facts=0 hkc=0 maxiter=0 "
                                        "src=external mm=QSCFXM2"));
    EXPECT_TRUE(e.external);
}

TEST(QpDump, VersionTwoRefusesOutsideItsGrammar) {
    const std::string ok = "experimental\n";
    // The switches moved to the experimental line; the scratch keys never were version 2.
    for (const char *tok : {"rk=1", "db=1", "rb=1", "eb=1", "pt=1", "cr=1", "src=1", "blk_term=0",
                            "solve=3", "scaled=1"}) {
        const std::string r = refusal(dump_text(2, std::string(kV2Result) + " " + tok, ok));
        EXPECT_TRUE(has(r, "is not a version-2 key") || has(r, "outside its spelling")) << r;
    }
    EXPECT_TRUE(has(refusal(dump_text(2, "result entry solve=9", ok)), "not a key=value token"));
    // A recorded solve without the experimental line; an external dump with one.
    EXPECT_TRUE(has(refusal(dump_text(2, kV2Result)), "missing the 'experimental' line") ||
                has(refusal(dump_text(2, kV2Result)), "expected the 'experimental' line"));
    EXPECT_TRUE(has(refusal(dump_text(2,
                                      "result status=-1 minors=0 facts=0 hkc=0 maxiter=0 "
                                      "src=external",
                                      ok)),
                    "external dump carries no experimental line"));
    // An unknown name, a malformed token.
    const std::string u = refusal(dump_text(2, kV2Result, "experimental qp.no_such_key=true\n"));
    EXPECT_TRUE(has(u, "'qp.no_such_key' is not known to hven")) << u;
    EXPECT_TRUE(
        has(refusal(dump_text(2, kV2Result, "experimental qp.x\n")), "is not a name=value token"));
    // Version 1's scratch sections are not version 2's; infinite_bound is required.
    EXPECT_TRUE(has(refusal(dump_text(2, kV2Result, ok + "final_active_ineq 0\n")),
                    "'final_active_ineq' is not a version-2 section"));
    std::string t = dump_text(2, kV2Result, ok);
    t.erase(t.find("infinite_bound 1e+20\n"), 21);
    EXPECT_TRUE(has(refusal(t), "infinite_bound"));
}

// ---- the Python reader's key table mirrors this library's (tests/qp/oracle_harness/qpio.py) -----

std::map<std::string, std::string> qpio_block(const std::string &name) {
    std::ifstream f(HVEN_QPIO_PY);
    std::string line;
    bool in = false;
    std::map<std::string, std::string> out;
    const std::regex row(R"(^\s*'([^']+)':\s*(.*?),?\s*$)");
    while (std::getline(f, line)) {
        if (line == "# BEGIN " + name) {
            in = true;
            continue;
        }
        if (line == "# END " + name)
            return out;
        std::smatch m;
        if (in && std::regex_match(line, m, row))
            out[m[1]] = m[2];
    }
    ADD_FAILURE() << "qpio.py has no complete '" << name << "' block";
    return out;
}

TEST(QpDump, ThePythonReadersKeyTableMirrorsTheRegistry) {
    std::map<std::string, std::string> want;
    for (const hven::detail::QpDumpKey &k : hven::detail::qp_dump_keys()) {
        want[k.name] = k.has_absent ? "'" + k.absent + "'" : "None";
    }
    std::map<std::string, std::string> got;
    for (const auto &[n, v] : qpio_block("QP_EXPERIMENTAL_KEYS")) {
        // ('type', absent): only the absent column is compared here; the type spells the value.
        const std::size_t c = v.rfind(',');
        got[n] = c == std::string::npos ? v : v.substr(c + 1, v.size() - c - 2);
        while (!got[n].empty() && got[n].front() == ' ')
            got[n].erase(0, 1);
    }
    EXPECT_EQ(got, want);
    std::map<std::string, std::string> dead_want;
    for (const hven::RemovedExperimentalOption &r : hven::removed_experimental_options()) {
        if (r.name.rfind("qp.", 0) == 0 || r.name.rfind("ipqp.", 0) == 0 ||
            r.name.rfind("ssn.", 0) == 0)
            dead_want[r.name] = "'" + r.kind + " in " + r.removed_in + " (" + r.replacement + ")'";
    }
    EXPECT_EQ(qpio_block("QP_EXPERIMENTAL_REMOVED"), dead_want);
}

} // namespace
