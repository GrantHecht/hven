// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// witness_replay -- leg L4 of the stationarity-witness reading round (design v3 delta, section 7;
// settler C601 A12). A TEST-ONLY tool: it loads QPCSDUMP files (the p7 corpus: a QP, its exported
// point (x, lambda_e, lambda_i, z) and working set), runs the library's
// `detail::stationarity_witness_reading` on each, and prints one tab-separated line per dump for
// `compare_l4.py` to set against the offline reference (`witness_eval_aligned.py`). It is not
// linked into hven::hven and registers no ctest: L4 is a leg, run by hand under box-lane.
//
// usage: hven_witness_replay <out.tsv> <dump-file-or-dir>...
//        HVEN_REPLAY_PROBE=<column> in the environment also prints, on stderr, that column's
//        exported z and the reading's z* for each dump (a diagnostic for a flag difference; no
//        effect on the TSV).
//
// A directory contributes its qpcs_*.txt files in sorted order. Columns (see kHeader): the file,
// the failing-column count F, the component size C (columns) and U (rows), rho(lambda^), the tier
// and component-only bucket, the winning candidate, rho of the winning candidate, and the three
// witness flags, the cost, the snapped rows, the report-only exact/floor residual columns
// (see PassResidual), and the last column `exit_data_half_refusal` (AMENDMENT-QPCS-M8 section 3:
// the certificate's data half read on the exported point and multipliers, whatever the tier).
// Doubles are written %.17g so nothing is lost to the text.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <Eigen/SparseCore>

#include <hven/core/types.h>
#include <hven/detail/qp/qp_problem.h>
#include <hven/detail/qp/walk/stationarity_witness.h>
#include <hven/detail/qp/walk/walk_engine.h>
#include <hven/detail/qp/working_set.h>
#include <hven/qp/qp_types.h>

namespace {

using hven::Index;
using hven::Vec;
using SpRM = Eigen::SparseMatrix<double, Eigen::RowMajor>;

struct Dump {
    hven::detail::QpProblem qp;
    hven::detail::WorkingSet ws{0, 0};
    hven::QpOptions opts;
    Vec x, lambda_e, lambda_i, z;
    std::string why, meta;
};

double num(const std::string &s) { return std::strtod(s.c_str(), nullptr); }

// The QPCSDUMP 1 format (written by the frozen QPC dump hook): a header (why, meta, dims, an
// infinite_bound line, an opts line `delta mu ftol otol`), then named blocks. A matrix block is
// `<name> rows cols nnz` followed by nnz `row col value` lines (H holds its upper triangle); a
// vector block is `<name> k` followed by k values; bound_state and active_ineq are integer vectors.
Dump load_dump(const std::string &path) {
    std::ifstream f(path);
    if (!f) {
        throw std::runtime_error("cannot open " + path);
    }
    Dump d;
    std::string line;
    std::getline(f, line);
    if (line.rfind("QPCSDUMP", 0) != 0) {
        throw std::runtime_error("not a QPCSDUMP file: " + path);
    }
    Index n = -1, me = -1, mi = -1;
    std::map<std::string, Vec> vec;
    std::map<std::string, SpRM> mat;
    std::map<std::string, std::vector<long>> ivec;
    double delta = 0.0, mu = 0.0, ftol = 0.0, otol = 0.0;
    bool have_opts = false;
    while (std::getline(f, line)) {
        std::istringstream is(line);
        std::string key;
        is >> key;
        if (key.empty()) {
            continue;
        }
        if (key == "why") {
            d.why = line.size() > 4 ? line.substr(4) : "";
        } else if (key == "meta") {
            d.meta = line.size() > 5 ? line.substr(5) : "";
        } else if (key == "dims") {
            is >> n >> me >> mi;
        } else if (key == "infinite_bound") {
            std::string v;
            is >> v;
            d.qp.infinite_bound = num(v);
        } else if (key == "opts") {
            std::string a, b, c, e;
            is >> a >> b >> c >> e;
            delta = num(a);
            mu = num(b);
            ftol = num(c);
            otol = num(e);
            have_opts = true;
        } else if (key == "H" || key == "Ae" || key == "Ai") {
            long r = 0, c = 0, nnz = 0;
            is >> r >> c >> nnz;
            std::vector<Eigen::Triplet<double>> t;
            t.reserve(static_cast<std::size_t>(nnz));
            for (long k = 0; k < nnz; ++k) {
                std::getline(f, line);
                std::istringstream ls(line);
                long rr = 0, cc = 0;
                std::string sv;
                ls >> rr >> cc >> sv;
                t.emplace_back(static_cast<int>(rr), static_cast<int>(cc), num(sv));
            }
            SpRM A(r, c);
            A.setFromTriplets(t.begin(), t.end());
            mat[key] = std::move(A);
        } else if (key == "bound_state" || key == "active_ineq") {
            long k = 0;
            is >> k;
            std::vector<long> iv(static_cast<std::size_t>(k));
            for (long &v : iv) {
                std::getline(f, line);
                v = std::stol(line);
            }
            ivec[key] = std::move(iv);
        } else {
            long k = 0;
            is >> k;
            Vec v(k);
            for (long i = 0; i < k; ++i) {
                std::getline(f, line);
                v(i) = num(line);
            }
            vec[key] = std::move(v);
        }
    }
    if (n < 0 || !have_opts) {
        throw std::runtime_error("missing dims or opts in " + path);
    }
    (void)delta;
    (void)mu;
    d.qp.H = mat["H"];
    d.qp.g = vec["g"];
    d.qp.Ae = mat["Ae"];
    d.qp.be = vec["be"];
    d.qp.Ai = mat["Ai"];
    d.qp.bi = vec["bi"];
    d.qp.lower = vec["lower"];
    d.qp.upper = vec["upper"];
    if (d.qp.Ae.rows() != me) {
        d.qp.Ae.resize(me, n);
    }
    if (d.qp.Ai.rows() != mi) {
        d.qp.Ai.resize(mi, n);
    }
    d.x = vec["x"];
    d.lambda_e = vec["lambda_e"];
    d.lambda_i = vec["lambda_i"];
    d.z = vec["z"];
    d.qp.validate();
    if (d.x.size() != n || d.z.size() != n || d.lambda_e.size() != me || d.lambda_i.size() != mi ||
        static_cast<Index>(ivec["bound_state"].size()) != n) {
        throw std::runtime_error("inconsistent dimensions in " + path);
    }
    d.opts.feasibility_tol = ftol;
    d.opts.optimality_tol = otol;
    d.ws = hven::detail::WorkingSet(n, mi);
    for (Index i = 0; i < n; ++i) {
        d.ws.bound_state()[static_cast<std::size_t>(i)] =
            static_cast<hven::BoundState>(ivec["bound_state"][static_cast<std::size_t>(i)]);
    }
    std::vector<long> aw = ivec["active_ineq"];
    std::sort(aw.begin(), aw.end());
    for (long r : aw) {
        d.ws.add_ineq(r);
    }
    return d;
}

const char *tier_name(hven::detail::WitnessTier t) {
    using T = hven::detail::WitnessTier;
    switch (t) {
    case T::kColumnLocal:
        return "column_local";
    case T::kExact:
        return "exact";
    case T::kFloor:
        return "floor";
    case T::kComponentOnly:
        return "component_only";
    case T::kRowless:
        return "rowless";
    case T::kRefusal:
        return "refusal";
    case T::kSizeSkip:
        return "size_skip";
    case T::kNumericalSkip:
        return "numerical_skip";
    case T::kContractError:
        return "contract_error";
    }
    return "?";
}

constexpr const char *kHeader =
    "file\tF\tC\tU\trho_hat\ttier\tbucket\twinning_candidate\trho\tsign_refusal\t"
    "bound_sign_flip\tdata_half_refusal\tfactorizations\tfactor_threads\tsnapped_rows\t"
    "rho_loc\tdcol\tr_over_exact\tr_over_floor\trounding_excused\tmagnitude_dependent\tclean\t"
    "exit_data_half_refusal";

// The exact/floor sub-classification report (settler ruling on L4, option (a)): exact vs floor is a
// rounding-level split of PASS, reported and not asserted across builds, listed with the winning
// candidate's residual against BOTH allowances. The library exposes rho (beyond the exact allowance
// c u m*) but not rho_loc (beyond c u m* + kappa_w u mA*), so this recomputes both from scratch at
// (x, lambda*) with the reading's per-column formulas. It runs over every FREE column, not over C
// (the reading does not expose C): a free column outside C touches no row of U and passed the
// column-local test at lambda^, where lambda* agrees with lambda^, so its ratios are <= 1 and the
// recomputed values decide exact/floor exactly as the reading's own do. dcol is the free column
// with the largest exact-allowance excess ratio (ties: the larger |r|/(c u m)); r_over_exact =
// |r|/(c u m) and r_over_floor = |r|/(c u m + kappa_w u mA) at dcol. Report only: the TSV columns
// are never compared by compare_l4.py, and this TU's own contraction can move their last digits.
struct PassResidual {
    double rho = 0.0, rho_loc = 0.0, r_over_exact = 0.0, r_over_floor = 0.0;
    long dcol = -1;
};

PassResidual pass_residual(const Dump &d, const hven::detail::StationarityWitnessReading &rd) {
    PassResidual out;
    const auto &qp = d.qp;
    const Index n = qp.n();
    if (rd.lambda_e.size() != qp.me() || rd.lambda_i.size() != qp.mi()) {
        return out;
    }
    constexpr double u = 0.5 * std::numeric_limits<double>::epsilon();
    const double tau = hven::detail::kCertificateGateStationarityFactor * d.opts.optimality_tol;
    const Vec hx = qp.H.selfadjointView<Eigen::Upper>() * d.x;
    const SpRM h_abs = qp.H.cwiseAbs();
    const SpRM h_pat = h_abs.cwiseSign();
    const Vec mhg = h_abs.selfadjointView<Eigen::Upper>() * d.x.cwiseAbs() + qp.g.cwiseAbs();
    Vec c = h_pat.selfadjointView<Eigen::Upper>() * Vec::Ones(n) + Vec::Constant(n, 1.0);
    using SpCM = Eigen::SparseMatrix<double, Eigen::ColMajor>;
    SpCM ae_cm, ai_cm;
    if (qp.me() > 0) {
        c += SpRM(qp.Ae.cwiseAbs().cwiseSign()).transpose() * Vec::Ones(qp.me());
        ae_cm = SpCM(qp.Ae);
    }
    if (qp.mi() > 0) {
        c += SpRM(qp.Ai.cwiseAbs().cwiseSign()).transpose() * Vec::Ones(qp.mi());
        ai_cm = SpCM(qp.Ai);
    }
    auto ratio = [&](double e, double t) {
        return e == 0.0 ? 0.0 : (t > 0.0 ? e / (tau * t) : std::numeric_limits<double>::infinity());
    };
    double best_rho = -1.0, best_rx = -1.0;
    for (Index i = 0; i < n; ++i) {
        if (d.ws.bound_state()[static_cast<std::size_t>(i)] != hven::BoundState::kFree) {
            continue;
        }
        double atl = 0.0, mA = 0.0;
        if (qp.me() > 0) {
            for (SpCM::InnerIterator it(ae_cm, i); it; ++it) {
                atl += it.value() * rd.lambda_e(it.row());
                mA += std::abs(it.value()) * std::abs(rd.lambda_e(it.row()));
            }
        }
        if (qp.mi() > 0) {
            for (SpCM::InnerIterator it(ai_cm, i); it; ++it) {
                atl += it.value() * rd.lambda_i(it.row());
                mA += std::abs(it.value()) * std::abs(rd.lambda_i(it.row()));
            }
        }
        const double r = hx(i) + qp.g(i) + atl;
        const double m = mhg(i) + mA;
        const double t = std::max({std::abs(qp.g(i)), std::abs(hx(i)), std::abs(atl)});
        const double ex = c(i) * u * m, fl = ex + hven::detail::kWitnessFloorFactor * u * mA;
        const double rho_i = ratio(std::max(0.0, std::abs(r) - ex), t);
        const double rl_i = ratio(std::max(0.0, std::abs(r) - fl), t);
        const double rx = ex > 0.0 ? std::abs(r) / ex
                                   : (r == 0.0 ? 0.0 : std::numeric_limits<double>::infinity());
        out.rho = std::max(out.rho, rho_i);
        out.rho_loc = std::max(out.rho_loc, rl_i);
        if (rho_i > best_rho || (rho_i == best_rho && rx > best_rx)) {
            best_rho = rho_i;
            best_rx = rx;
            out.dcol = static_cast<long>(i);
            out.r_over_exact = rx;
            out.r_over_floor = fl > 0.0
                                   ? std::abs(r) / fl
                                   : (r == 0.0 ? 0.0 : std::numeric_limits<double>::infinity());
        }
    }
    return out;
}

} // namespace

int main(int argc, char **argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s <out.tsv> <dump-file-or-dir>...\n", argv[0]);
        return 2;
    }
    std::vector<std::string> files;
    for (int a = 2; a < argc; ++a) {
        const std::filesystem::path p(argv[a]);
        if (std::filesystem::is_directory(p)) {
            std::vector<std::string> in_dir;
            for (const auto &e : std::filesystem::directory_iterator(p)) {
                const std::string name = e.path().filename().string();
                if (name.rfind("qpcs_", 0) == 0 && e.path().extension() == ".txt") {
                    in_dir.push_back(e.path().string());
                }
            }
            std::sort(in_dir.begin(), in_dir.end());
            files.insert(files.end(), in_dir.begin(), in_dir.end());
        } else {
            files.push_back(p.string());
        }
    }
    std::ofstream out(argv[1]);
    if (!out) {
        std::fprintf(stderr, "cannot write %s\n", argv[1]);
        return 2;
    }
    out << kHeader << "\n";
    int loaded = 0, failed = 0;
    for (const std::string &path : files) {
        const std::string base = std::filesystem::path(path).filename().string();
        try {
            const Dump d = load_dump(path);
            const hven::detail::StationarityWitnessReading r =
                hven::detail::stationarity_witness_reading(d.qp, d.ws, d.x, d.lambda_e, d.lambda_i,
                                                           d.z, d.opts);
            const bool pass_tier = r.tier == hven::detail::WitnessTier::kExact ||
                                   r.tier == hven::detail::WitnessTier::kFloor;
            const PassResidual pr = pass_tier ? pass_residual(d, r) : PassResidual{};
            char buf[1024];
            std::snprintf(
                buf, sizeof(buf),
                "%s\t%ld\t%ld\t%ld\t%.17g\t%s\t%d\t%d\t%.17g\t%d\t%d\t%d\t%ld\t%d\t%ld"
                "\t%.17g\t%ld\t%.17g\t%.17g\t%d\t%d\t%d\t%d",
                base.c_str(), static_cast<long>(r.failing_columns),
                static_cast<long>(r.component_columns), static_cast<long>(r.component_rows),
                r.rho_hat, tier_name(r.tier), r.bucket, r.winning_candidate, r.rho,
                r.sign_refusal ? 1 : 0, r.bound_sign_flip ? 1 : 0, r.data_half_refusal ? 1 : 0,
                static_cast<long>(r.factorizations), r.factor_threads,
                static_cast<long>(r.snapped_rows), pr.rho_loc, pr.dcol, pr.r_over_exact,
                pr.r_over_floor, r.rounding_excused ? 1 : 0, r.magnitude_dependent ? 1 : 0,
                r.clean ? 1 : 0, r.exit_data_half_refusal ? 1 : 0);
            out << buf << "\n";
            if (const char *probe = std::getenv("HVEN_REPLAY_PROBE")) {
                const Index k = std::strtol(probe, nullptr, 10);
                if (k >= 0 && k < d.z.size() && k < r.z.size()) {
                    std::fprintf(stderr, "PROBE %s col %ld z_hat=%.17g z_star=%.17g\n",
                                 base.c_str(), static_cast<long>(k), d.z(k), r.z(k));
                }
            }
            ++loaded;
        } catch (const std::exception &ex) {
            // A dump the tool cannot read is reported on its own line, never skipped silently.
            out << base << "\tLOADERROR\t" << ex.what() << "\n";
            ++failed;
        }
    }
    std::fprintf(stderr, "witness_replay: %d dumps read, %d load errors\n", loaded, failed);
    return failed == 0 ? 0 : 1;
}
